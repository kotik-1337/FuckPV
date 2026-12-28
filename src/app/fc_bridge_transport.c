/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_bridge_transport.c — T-019: TCP/serial транспорт MSP-моста.
 * Linux: POSIX sockets + termios; Windows: Winsock2 (ws2_32) + Win32 COM.
 */
#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#endif
#include "fc_bridge_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef SOCKET bridge_sock_t;
typedef int bridge_socklen_t;
#define BRIDGE_SOCK_INVALID INVALID_SOCKET
#define BRIDGE_SOCK_CLOSE(fd) closesocket(fd)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <termios.h>
#include <unistd.h>
typedef int bridge_sock_t;
typedef socklen_t bridge_socklen_t;
#define BRIDGE_SOCK_INVALID (-1)
#define BRIDGE_SOCK_CLOSE(fd) close(fd)
#endif

#define FC_TRANSPORT_TCP    0
#define FC_TRANSPORT_SERIAL 1

/* T-183: WebSocket (RFC6455) поверх того же TCP-порта 5761 — новая
 * Betaflight App (app.betaflight.com) не может использовать сырой TCP из
 * браузера («tcp is not allowed») и подключается через ws://127.0.0.1:5761.
 * Первый клиент автоопределяется: сырой MSP (десктопный Configurator 10.x,
 * TauriTcp) работает как раньше, HTTP GET + Upgrade переводится в WS. */
#define FC_WS_UNDECIDED 0
#define FC_WS_RAW       1
#define FC_WS_HANDSHAKE 2
#define FC_WS_OPEN      3

#define FC_WS_HS_CAP    4096u
#define FC_WS_RX_CAP    4096u
#define FC_WS_IN_CAP    16384u
#define FC_WS_OUT_CAP   131072u
#define FC_WS_CTRL_CAP  128u

struct fc_transport {
    int kind;
    int connected;
    bridge_sock_t listen_fd;
    bridge_sock_t client_fd;
#ifdef _WIN32
    HANDLE serial_handle;
#else
    int serial_fd;
#endif
    /* T-183: состояние WebSocket-режима текущего TCP-клиента. */
    int ws_mode;
    uint8_t ws_hs[FC_WS_HS_CAP];
    size_t ws_hs_len;
    uint8_t sock_rx[FC_WS_RX_CAP];
    size_t sock_rx_len;
    uint8_t ws_hdr[14];
    size_t ws_hdr_len;
    int ws_in_payload;
    uint64_t ws_payload_left;
    uint8_t ws_mask[4];
    uint32_t ws_mask_off;
    uint8_t ws_frame_opcode;
    int ws_frame_fin;
    int ws_cur_to_msp;
    int ws_frag_active;
    int ws_frag_to_msp;
    uint8_t ws_ctrl[FC_WS_CTRL_CAP];
    size_t ws_ctrl_len;
    uint8_t ws_in[FC_WS_IN_CAP];
    size_t ws_in_len;
    uint8_t ws_out[FC_WS_OUT_CAP];
    size_t ws_out_len;
    int ws_closing;
    int ws_peer_closed;
    int ws_reject;
};

static void tr_set_err(char* err, size_t err_cap, const char* msg) {
    if (!err || err_cap == 0u) return;
    size_t n = strlen(msg);
    if (n >= err_cap) n = err_cap - 1u;
    memcpy(err, msg, n);
    err[n] = '\0';
}

#ifdef _WIN32
static int g_wsa_ready = 0;

static int wsa_ensure(char* err, size_t err_cap) {
    if (g_wsa_ready) return 0;
    WSADATA wsa;
    const int rc = WSAStartup(MAKEWORD(2, 2), &wsa);
    if (rc != 0) {
        tr_set_err(err, err_cap, "WSAStartup failed");
        return -1;
    }
    g_wsa_ready = 1;
    return 0;
}

static int sock_would_block(void) {
    const int e = WSAGetLastError();
    return (e == WSAEWOULDBLOCK || e == WSAEINTR) ? 1 : 0;
}
#else
static int sock_would_block(void) {
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 1 : 0;
}
#endif

static int sock_set_nonblocking(bridge_sock_t fd) {
#ifdef _WIN32
    u_long mode = 1;
    return ioctlsocket(fd, FIONBIO, &mode) == 0 ? 0 : -1;
#else
    const int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0) return -1;
    return fcntl(fd, F_SETFL, fl | O_NONBLOCK) >= 0 ? 0 : -1;
#endif
}

/* T-102: MSP — малые запросы/ответы; отключаем алгоритм Нагла, иначе
 * разбитый на части кадр может задерживаться до ACK (Linux delayed ACK). */
static void sock_set_nodelay(bridge_sock_t fd) {
    const int one = 1;
#ifdef _WIN32
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY,
                     (const char*)&one, (bridge_socklen_t)sizeof(one));
#else
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY,
                     (const void*)&one, (bridge_socklen_t)sizeof(one));
#endif
}

/* ---- T-183: WebSocket (RFC6455) ------------------------------------------
 * SHA-1 + base64 нужны для Sec-WebSocket-Accept; новых зависимостей нет. */

static void tcp_close_client(fc_transport* t);

typedef struct {
    uint32_t h[5];
    uint64_t total;
    uint8_t block[64];
    size_t blen;
} ws_sha1_ctx;

static uint32_t ws_rol32(uint32_t v, unsigned n) {
    return (v << n) | (v >> (32u - n));
}

static void ws_sha1_block(ws_sha1_ctx* c, const uint8_t* p) {
    uint32_t w[80];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) |
               ((uint32_t)p[i * 4 + 2] << 8) | (uint32_t)p[i * 4 + 3];
    }
    for (int i = 16; i < 80; i++)
        w[i] = ws_rol32(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1u);
    uint32_t a = c->h[0];
    uint32_t b = c->h[1];
    uint32_t cc = c->h[2];
    uint32_t d = c->h[3];
    uint32_t e = c->h[4];
    for (int i = 0; i < 80; i++) {
        uint32_t f;
        uint32_t k;
        if (i < 20) {
            f = (b & cc) | ((~b) & d);
            k = 0x5A827999u;
        } else if (i < 40) {
            f = b ^ cc ^ d;
            k = 0x6ED9EBA1u;
        } else if (i < 60) {
            f = (b & cc) | (b & d) | (cc & d);
            k = 0x8F1BBCDCu;
        } else {
            f = b ^ cc ^ d;
            k = 0xCA62C1D6u;
        }
        const uint32_t tmp = ws_rol32(a, 5u) + f + e + k + w[i];
        e = d;
        d = cc;
        cc = ws_rol32(b, 30u);
        b = a;
        a = tmp;
    }
    c->h[0] += a;
    c->h[1] += b;
    c->h[2] += cc;
    c->h[3] += d;
    c->h[4] += e;
}

static void ws_sha1_init(ws_sha1_ctx* c) {
    c->h[0] = 0x67452301u;
    c->h[1] = 0xEFCDAB89u;
    c->h[2] = 0x98BADCFEu;
    c->h[3] = 0x10325476u;
    c->h[4] = 0xC3D2E1F0u;
    c->total = 0u;
    c->blen = 0u;
}

static void ws_sha1_update(ws_sha1_ctx* c, const uint8_t* data, size_t len) {
    c->total += (uint64_t)len;
    size_t i = 0u;
    if (c->blen > 0u) {
        size_t need = 64u - c->blen;
        size_t take = len < need ? len : need;
        memcpy(c->block + c->blen, data, take);
        c->blen += take;
        data += take;
        len -= take;
        if (c->blen == 64u) {
            ws_sha1_block(c, c->block);
            c->blen = 0u;
        }
    }
    while (len >= 64u) {
        ws_sha1_block(c, data);
        data += 64;
        len -= 64u;
    }
    if (len > 0u) {
        memcpy(c->block, data, len);
        c->blen = len;
    }
    (void)i;
}

static void ws_sha1_final(ws_sha1_ctx* c, uint8_t out[20]) {
    const uint64_t bits = c->total * 8u;
    const uint8_t pad = 0x80u;
    const uint8_t zero = 0u;
    ws_sha1_update(c, &pad, 1u);
    while (c->blen != 56u)
        ws_sha1_update(c, &zero, 1u);
    uint8_t lenb[8];
    for (int i = 0; i < 8; i++)
        lenb[i] = (uint8_t)((bits >> (56 - 8 * i)) & 0xFFu);
    ws_sha1_update(c, lenb, 8u);
    for (int i = 0; i < 5; i++) {
        out[i * 4] = (uint8_t)((c->h[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = (uint8_t)((c->h[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = (uint8_t)((c->h[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = (uint8_t)(c->h[i] & 0xFFu);
    }
}

static size_t ws_base64(const uint8_t* in, size_t len, char* out) {
    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t o = 0u;
    size_t i = 0u;
    while (i + 3u <= len) {
        const uint32_t v =
            ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8) | (uint32_t)in[i + 2];
        out[o++] = tbl[(v >> 18) & 63u];
        out[o++] = tbl[(v >> 12) & 63u];
        out[o++] = tbl[(v >> 6) & 63u];
        out[o++] = tbl[v & 63u];
        i += 3u;
    }
    if (len - i == 1u) {
        const uint32_t v = (uint32_t)in[i] << 16;
        out[o++] = tbl[(v >> 18) & 63u];
        out[o++] = tbl[(v >> 12) & 63u];
        out[o++] = '=';
        out[o++] = '=';
    } else if (len - i == 2u) {
        const uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8);
        out[o++] = tbl[(v >> 18) & 63u];
        out[o++] = tbl[(v >> 12) & 63u];
        out[o++] = tbl[(v >> 6) & 63u];
        out[o++] = '=';
    }
    out[o] = '\0';
    return o;
}

static int ws_ci_eq(const char* a, size_t alen, const char* b) {
    const size_t blen = strlen(b);
    if (alen != blen)
        return 0;
    for (size_t i = 0u; i < alen; i++) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z')
            ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
            cb = (char)(cb - 'A' + 'a');
        if (ca != cb)
            return 0;
    }
    return 1;
}

static int ws_has_token(const char* v, size_t len, const char* tok) {
    size_t i = 0u;
    while (i < len) {
        while (i < len && (v[i] == ' ' || v[i] == '\t' || v[i] == ','))
            i++;
        const size_t s = i;
        while (i < len && v[i] != ',')
            i++;
        size_t e = i;
        while (e > s && (v[e - 1] == ' ' || v[e - 1] == '\t'))
            e--;
        if (e > s && ws_ci_eq(v + s, e - s, tok))
            return 1;
    }
    return 0;
}

/* T-214: браузер (app.betaflight.com) запрашивает подпротокол binary и
 * отклоняет 101 без эха Sec-WebSocket-Protocol. Выбираем первый
 * поддерживаемый токен из списка клиента (в порядке предпочтения клиента). */
static size_t ws_select_subprotocol(const char* v, size_t len, char* out, size_t cap) {
    size_t i = 0u;
    while (i < len) {
        while (i < len && (v[i] == ' ' || v[i] == '\t' || v[i] == ','))
            i++;
        const size_t s = i;
        while (i < len && v[i] != ',')
            i++;
        size_t e = i;
        while (e > s && (v[e - 1] == ' ' || v[e - 1] == '\t'))
            e--;
        const size_t tl = e - s;
        if (tl > 0u && ws_ci_eq(v + s, tl, "binary") && tl < cap) {
            memcpy(out, v + s, tl);
            out[tl] = '\0';
            return tl;
        }
    }
    return 0u;
}

static void ws_reset(fc_transport* t) {
    t->ws_mode = FC_WS_UNDECIDED;
    t->ws_hs_len = 0u;
    t->sock_rx_len = 0u;
    t->ws_hdr_len = 0u;
    t->ws_in_payload = 0;
    t->ws_payload_left = 0u;
    t->ws_mask[0] = t->ws_mask[1] = t->ws_mask[2] = t->ws_mask[3] = 0u;
    t->ws_mask_off = 0u;
    t->ws_frame_opcode = 0u;
    t->ws_frame_fin = 0;
    t->ws_cur_to_msp = 0;
    t->ws_frag_active = 0;
    t->ws_frag_to_msp = 0;
    t->ws_ctrl_len = 0u;
    t->ws_in_len = 0u;
    t->ws_out_len = 0u;
    t->ws_closing = 0;
    t->ws_peer_closed = 0;
    t->ws_reject = 0;
}

static int ws_out_append(fc_transport* t, const uint8_t* data, size_t len) {
    if (len > FC_WS_OUT_CAP - t->ws_out_len)
        return 0;
    memcpy(t->ws_out + t->ws_out_len, data, len);
    t->ws_out_len += len;
    return 1;
}

/* Сервер→клиент: FIN=1, без маски (RFC6455 §5.1). */
static int ws_queue_frame(fc_transport* t, uint8_t opcode, const uint8_t* payload, size_t len) {
    uint8_t hdr[10];
    size_t hlen = 2u;
    hdr[0] = (uint8_t)(0x80u | (opcode & 0x0Fu));
    if (len <= 125u) {
        hdr[1] = (uint8_t)len;
    } else if (len <= 65535u) {
        hdr[1] = 126u;
        hdr[2] = (uint8_t)((len >> 8) & 0xFFu);
        hdr[3] = (uint8_t)(len & 0xFFu);
        hlen = 4u;
    } else {
        hdr[1] = 127u;
        const uint64_t l64 = (uint64_t)len;
        for (int i = 0; i < 8; i++)
            hdr[2 + i] = (uint8_t)((l64 >> (56 - 8 * i)) & 0xFFu);
        hlen = 10u;
    }
    if (FC_WS_OUT_CAP - t->ws_out_len < hlen + len)
        return 0;
    memcpy(t->ws_out + t->ws_out_len, hdr, hlen);
    t->ws_out_len += hlen;
    if (len > 0u) {
        memcpy(t->ws_out + t->ws_out_len, payload, len);
        t->ws_out_len += len;
    }
    return 1;
}

/* Отправляет накопленный ws_out (HTTP-ответ/фреймы). 1 — всё отправлено,
 * 0 — буфер занят/недописано, -1 — ошибка сокета. */
static int ws_flush(fc_transport* t) {
    if (t->ws_mode == FC_WS_RAW || t->ws_mode == FC_WS_UNDECIDED)
        return 1;
    while (t->ws_out_len > 0u) {
        size_t chunk = t->ws_out_len;
        if (chunk > 65536u)
            chunk = 65536u;
        const int n = send(t->client_fd, (const char*)t->ws_out, (int)chunk, 0);
        if (n > 0) {
            if ((size_t)n < t->ws_out_len)
                memmove(t->ws_out, t->ws_out + (size_t)n, t->ws_out_len - (size_t)n);
            t->ws_out_len -= (size_t)n;
            continue;
        }
        if (n < 0 && sock_would_block())
            break;
        return -1;
    }
    if (t->ws_out_len == 0u && (t->ws_closing || t->ws_reject))
        t->ws_peer_closed = 1;
    return t->ws_out_len == 0u ? 1 : 0;
}

static void ws_protocol_error(fc_transport* t) {
    static const uint8_t payload[2] = {0x03u, 0xEAu}; /* close code 1002 */
    if (!t->ws_closing && !t->ws_reject) {
        (void)ws_queue_frame(t, 0x8u, payload, 2u);
        t->ws_closing = 1;
    }
    t->ws_in_len = 0u;
    t->ws_in_payload = 0;
    t->ws_hdr_len = 0u;
    t->ws_payload_left = 0u;
    t->sock_rx_len = 0u;
}

static void ws_finish_frame(fc_transport* t) {
    const uint8_t op = t->ws_frame_opcode;
    t->ws_in_payload = 0;
    if (op >= 0x8u) {
        if (op == 0x9u) {
            /* ping -> pong с тем же payload */
            if (!ws_queue_frame(t, 0xAu, t->ws_ctrl, t->ws_ctrl_len))
                ws_protocol_error(t);
        } else if (op == 0x8u) {
            if (!t->ws_closing) {
                if (!ws_queue_frame(t, 0x8u, t->ws_ctrl, t->ws_ctrl_len))
                    ws_protocol_error(t);
                else
                    t->ws_closing = 1;
            }
        }
        t->ws_ctrl_len = 0u;
        return;
    }
    if (op == 0x1u || op == 0x2u) {
        if (!t->ws_frame_fin) {
            t->ws_frag_active = 1;
            t->ws_frag_to_msp = (op == 0x2u) ? 1 : 0;
        }
    } else { /* continuation 0x0 */
        if (t->ws_frame_fin)
            t->ws_frag_active = 0;
    }
}

/* Разбирает входящие WS-байты; payload бинарных фреймов (0x2/continuation)
 * кладёт в ws_in (MSP-поток), текст игнорирует, управляющие обрабатывает
 * сразу. Возвращает число потреблённых байт (0 — ws_in заполнен). */
static size_t ws_process(fc_transport* t, const uint8_t* data, size_t len) {
    size_t i = 0u;
    while (i < len) {
        if (t->ws_closing)
            return len;
        if (!t->ws_in_payload) {
            if (t->ws_hdr_len >= sizeof(t->ws_hdr)) {
                ws_protocol_error(t);
                return len;
            }
            t->ws_hdr[t->ws_hdr_len++] = data[i++];
            if (t->ws_hdr_len < 2u)
                continue;
            const uint8_t b0 = t->ws_hdr[0];
            const uint8_t b1 = t->ws_hdr[1];
            if ((b0 & 0x70u) != 0u || (b1 & 0x80u) == 0u) {
                /* RSV без расширений или немаркированный клиентский фрейм */
                ws_protocol_error(t);
                return len;
            }
            const uint8_t l7 = (uint8_t)(b1 & 0x7Fu);
            size_t need = 2u;
            if (l7 == 126u)
                need = 4u;
            else if (l7 == 127u)
                need = 10u;
            need += 4u; /* маска */
            if (t->ws_hdr_len < need)
                continue;
            uint64_t plen = l7;
            if (l7 == 126u) {
                plen = ((uint64_t)t->ws_hdr[2] << 8) | (uint64_t)t->ws_hdr[3];
            } else if (l7 == 127u) {
                if ((t->ws_hdr[2] & 0x80u) != 0u) {
                    ws_protocol_error(t);
                    return len;
                }
                plen = 0u;
                for (int k = 0; k < 8; k++)
                    plen = (plen << 8) | (uint64_t)t->ws_hdr[2 + k];
            }
            const uint8_t opcode = (uint8_t)(b0 & 0x0Fu);
            const int fin = (b0 & 0x80u) != 0u;
            if (opcode >= 0x8u) {
                if (!fin || plen > 125u) {
                    ws_protocol_error(t);
                    return len;
                }
            } else if (opcode == 0x0u) {
                if (!t->ws_frag_active) {
                    ws_protocol_error(t);
                    return len;
                }
            } else if (opcode == 0x1u || opcode == 0x2u) {
                if (t->ws_frag_active) {
                    ws_protocol_error(t);
                    return len;
                }
            } else {
                ws_protocol_error(t);
                return len;
            }
            memcpy(t->ws_mask, t->ws_hdr + need - 4u, 4u);
            t->ws_mask_off = 0u;
            t->ws_frame_opcode = opcode;
            t->ws_frame_fin = fin;
            t->ws_payload_left = plen;
            t->ws_hdr_len = 0u;
            t->ws_ctrl_len = 0u;
            if (opcode == 0x2u)
                t->ws_cur_to_msp = 1;
            else if (opcode == 0x0u)
                t->ws_cur_to_msp = t->ws_frag_to_msp;
            else
                t->ws_cur_to_msp = 0;
            if (plen == 0u) {
                ws_finish_frame(t);
                continue;
            }
            t->ws_in_payload = 1;
            continue;
        }
        /* payload текущего фрейма */
        const size_t avail = len - i;
        size_t take = avail;
        if ((uint64_t)take > t->ws_payload_left)
            take = (size_t)t->ws_payload_left;
        if (t->ws_cur_to_msp) {
            const size_t room = FC_WS_IN_CAP - t->ws_in_len;
            if (room == 0u)
                break; /* backpressure: ждём дренажа ws_in */
            if (take > room)
                take = room;
            for (size_t k = 0; k < take; k++)
                t->ws_in[t->ws_in_len + k] =
                    (uint8_t)(data[i + k] ^ t->ws_mask[(t->ws_mask_off + k) & 3u]);
            t->ws_in_len += take;
        } else if (t->ws_frame_opcode >= 0x8u) {
            for (size_t k = 0; k < take; k++) {
                if (t->ws_ctrl_len < FC_WS_CTRL_CAP)
                    t->ws_ctrl[t->ws_ctrl_len++] =
                        (uint8_t)(data[i + k] ^ t->ws_mask[(t->ws_mask_off + k) & 3u]);
            }
        }
        /* текстовые фреймы (0x1) не отдаём в MSP-парсер */
        i += take;
        t->ws_mask_off += (uint32_t)take;
        t->ws_payload_left -= (uint64_t)take;
        if (t->ws_payload_left == 0u) {
            ws_finish_frame(t);
            if (t->ws_closing)
                return len;
        }
    }
    return i;
}

static void ws_http_error(fc_transport* t, const char* status, const char* extra) {
    char resp[256];
    const int n = snprintf(resp, sizeof(resp),
                           "HTTP/1.1 %s\r\nConnection: close\r\nContent-Length: 0\r\n%s\r\n", status,
                           extra ? extra : "");
    if (n > 0) {
        size_t nlen = (size_t)n;
        if (nlen >= sizeof(resp))
            nlen = sizeof(resp) - 1u;
        (void)ws_out_append(t, (const uint8_t*)resp, nlen);
    }
    t->ws_reject = 1;
    t->ws_closing = 1;
    t->ws_hs_len = 0u;
}

static void ws_handshake(fc_transport* t, size_t hdr_len, size_t total_len) {
    char buf[FC_WS_HS_CAP + 1];
    /* Копируем блок заголовков вместе с завершающим CRLF последней строки
     * (hdr_len указывает на начало "\r\n\r\n", т.е. на CRLF последней
     * строки заголовка). Иначе последний заголовок терялся. */
    size_t copy_len = hdr_len + 2u;
    if (copy_len > FC_WS_HS_CAP)
        copy_len = FC_WS_HS_CAP;
    memcpy(buf, t->ws_hs, copy_len);
    buf[copy_len] = '\0';
    char* eol = strstr(buf, "\r\n");
    if (!eol) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    *eol = '\0';
    char* sp1 = strchr(buf, ' ');
    if (!sp1 || !ws_ci_eq(buf, (size_t)(sp1 - buf), "GET")) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    char* target = sp1 + 1;
    char* sp2 = strchr(target, ' ');
    if (!sp2) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    *sp2 = '\0';
    if (target[0] != '/' || strcmp(sp2 + 1, "HTTP/1.1") != 0) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    int have_up = 0;
    int have_conn = 0;
    int have_key = 0;
    int bad_ver = 0;
    int proto_requested = 0;
    int have_proto = 0;
    char proto[64];
    proto[0] = '\0';
    char key[200];
    size_t key_len = 0u;
    key[0] = '\0';
    char* p = eol + 2;
    while (*p) {
        char* le = strstr(p, "\r\n");
        if (!le || le == p)
            break;
        char* colon = (char*)memchr(p, ':', (size_t)(le - p));
        if (!colon) {
            ws_http_error(t, "400 Bad Request", NULL);
            return;
        }
        const char* name = p;
        size_t nlen = (size_t)(colon - p);
        while (nlen > 0u && (name[nlen - 1] == ' ' || name[nlen - 1] == '\t'))
            nlen--;
        const char* val = colon + 1;
        while (val < le && (*val == ' ' || *val == '\t'))
            val++;
        const char* vend = le;
        while (vend > val && (vend[-1] == ' ' || vend[-1] == '\t'))
            vend--;
        const size_t vlen = (size_t)(vend - val);
        if (ws_ci_eq(name, nlen, "upgrade")) {
            if (ws_has_token(val, vlen, "websocket"))
                have_up = 1;
        } else if (ws_ci_eq(name, nlen, "connection")) {
            if (ws_has_token(val, vlen, "upgrade"))
                have_conn = 1;
        } else if (ws_ci_eq(name, nlen, "sec-websocket-key")) {
            if (vlen > 0u && vlen < sizeof(key)) {
                memcpy(key, val, vlen);
                key[vlen] = '\0';
                key_len = vlen;
                have_key = 1;
            }
        } else if (ws_ci_eq(name, nlen, "sec-websocket-version")) {
            if (!(vlen == 2u && val[0] == '1' && val[1] == '3'))
                bad_ver = 1;
        } else if (ws_ci_eq(name, nlen, "sec-websocket-protocol")) {
            proto_requested = 1;
            if (!have_proto &&
                ws_select_subprotocol(val, vlen, proto, sizeof(proto)) > 0u)
                have_proto = 1;
        }
        p = le + 2;
    }
    if (bad_ver) {
        ws_http_error(t, "426 Upgrade Required", "Sec-WebSocket-Version: 13\r\n");
        return;
    }
    if (!have_up || !have_conn || !have_key) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    if (proto_requested && !have_proto) {
        /* Клиент перечислил подпротоколы, но ни один не поддерживается:
         * браузер всё равно отклонит 101 без совпадающего эха, поэтому
         * завершаем handshake по RFC6455 до апгрейда. */
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    ws_sha1_ctx sc;
    ws_sha1_init(&sc);
    ws_sha1_update(&sc, (const uint8_t*)key, key_len);
    ws_sha1_update(&sc, (const uint8_t*)"258EAFA5-E914-47DA-95CA-C5AB0DC85B11", 36u);
    uint8_t digest[20];
    ws_sha1_final(&sc, digest);
    char accept[32];
    ws_base64(digest, 20u, accept);
    char proto_hdr[96];
    proto_hdr[0] = '\0';
    if (have_proto) {
        (void)snprintf(proto_hdr, sizeof(proto_hdr),
                       "Sec-WebSocket-Protocol: %s\r\n", proto);
    }
    char resp[384];
    const int n = snprintf(resp, sizeof(resp),
                           "HTTP/1.1 101 Switching Protocols\r\n"
                           "Upgrade: websocket\r\n"
                           "Connection: Upgrade\r\n"
                           "Sec-WebSocket-Accept: %s\r\n"
                           "%s\r\n",
                           accept, proto_hdr);
    size_t rlen = 0u;
    if (n > 0) {
        rlen = (size_t)n;
        if (rlen >= sizeof(resp))
            rlen = sizeof(resp) - 1u;
    }
    if (rlen == 0u || !ws_out_append(t, (const uint8_t*)resp, rlen)) {
        ws_http_error(t, "400 Bad Request", NULL);
        return;
    }
    t->ws_mode = FC_WS_OPEN;
    const size_t after = hdr_len + 4u;
    size_t leftover = total_len > after ? total_len - after : 0u;
    if (leftover > FC_WS_RX_CAP)
        leftover = FC_WS_RX_CAP;
    if (leftover > 0u) {
        memcpy(t->sock_rx, t->ws_hs + after, leftover);
        t->sock_rx_len = leftover;
    }
    t->ws_hs_len = 0u;
}

/* Автоопределение первого клиента и приём HTTP-заголовков (в т.ч.
 * частичных): '$' — сырой MSP, 'GET ' — WebSocket Upgrade. */
static int ws_ingest_handshake(fc_transport* t) {
    if (t->ws_reject || t->ws_peer_closed)
        return 0;
    for (;;) {
        if (t->ws_mode == FC_WS_UNDECIDED && t->ws_hs_len >= 1u) {
            if (t->ws_hs[0] == '$') {
                t->ws_mode = FC_WS_RAW;
            } else if (t->ws_hs[0] == 'G') {
                const size_t n = t->ws_hs_len < 4u ? t->ws_hs_len : 4u;
                if (memcmp(t->ws_hs, "GET ", n) != 0)
                    t->ws_mode = FC_WS_RAW;
                else if (t->ws_hs_len >= 4u)
                    t->ws_mode = FC_WS_HANDSHAKE;
            } else {
                t->ws_mode = FC_WS_RAW;
            }
        }
        if (t->ws_mode == FC_WS_RAW) {
            if (t->ws_hs_len > 0u) {
                size_t n = t->ws_hs_len;
                if (n > FC_WS_IN_CAP)
                    n = FC_WS_IN_CAP;
                memcpy(t->ws_in, t->ws_hs, n);
                t->ws_in_len = n;
                t->ws_hs_len = 0u;
            }
            return 0;
        }
        if (t->ws_mode == FC_WS_HANDSHAKE && t->ws_hs_len >= 4u) {
            int found = -1;
            for (size_t i = 0u; i + 4u <= t->ws_hs_len; i++) {
                if (memcmp(t->ws_hs + i, "\r\n\r\n", 4u) == 0) {
                    found = (int)i;
                    break;
                }
            }
            if (found >= 0) {
                const size_t total = t->ws_hs_len;
                ws_handshake(t, (size_t)found, total);
                return 0;
            }
            if (t->ws_hs_len >= FC_WS_HS_CAP) {
                ws_http_error(t, "400 Bad Request", NULL);
                return 0;
            }
        }
        if (t->ws_mode == FC_WS_OPEN)
            return 0;
        if (t->ws_hs_len >= FC_WS_HS_CAP) {
            ws_http_error(t, "400 Bad Request", NULL);
            return 0;
        }
        const size_t room = FC_WS_HS_CAP - t->ws_hs_len;
        const int n = recv(t->client_fd, (char*)(t->ws_hs + t->ws_hs_len), (int)room, 0);
        if (n > 0) {
            t->ws_hs_len += (size_t)n;
            continue;
        }
        if (n == 0) {
            tcp_close_client(t);
            return -1;
        }
        if (sock_would_block())
            return 0;
        tcp_close_client(t);
        return -1;
    }
}

static void ws_process_rx(fc_transport* t) {
    if (t->sock_rx_len == 0u || t->ws_mode != FC_WS_OPEN)
        return;
    const size_t n = t->sock_rx_len;
    const size_t consumed = ws_process(t, t->sock_rx, n);
    if (t->ws_closing) {
        t->sock_rx_len = 0u;
        return;
    }
    if (consumed < n)
        memmove(t->sock_rx, t->sock_rx + consumed, n - consumed);
    t->sock_rx_len = n - consumed;
}

/* Перед серверным закрытием вычитываем остаток входящих байт, чтобы
 * closesocket/close не превратил закрытие в RST и не потерял отправленный
 * HTTP-ответ (например, 400 при переполненном заголовке). */
static void tcp_drain_client(fc_transport* t) {
    uint8_t tmp[512];
    if (t->client_fd == BRIDGE_SOCK_INVALID)
        return;
    for (int i = 0; i < 64; i++) {
        const int n = recv(t->client_fd, (char*)tmp, (int)sizeof(tmp), 0);
        if (n <= 0)
            break;
    }
}

static int ws_deliver_in(fc_transport* t, uint8_t* buf, size_t cap, size_t* got) {
    if (t->ws_in_len == 0u)
        return 0;
    size_t n = t->ws_in_len < cap ? t->ws_in_len : cap;
    memcpy(buf, t->ws_in, n);
    if (n < t->ws_in_len)
        memmove(t->ws_in, t->ws_in + n, t->ws_in_len - n);
    t->ws_in_len -= n;
    *got = n;
    return 1;
}

static int ws_read_open(fc_transport* t, uint8_t* buf, size_t cap, size_t* got) {
    *got = 0u;
    if (ws_flush(t) < 0)
        t->ws_peer_closed = 1;
    if (t->ws_peer_closed && t->ws_in_len == 0u) {
        tcp_drain_client(t);
        tcp_close_client(t);
        return -1;
    }
    if (ws_deliver_in(t, buf, cap, got))
        return 1;
    ws_process_rx(t);
    if (ws_flush(t) < 0)
        t->ws_peer_closed = 1;
    if (t->ws_peer_closed && t->ws_in_len == 0u) {
        tcp_drain_client(t);
        tcp_close_client(t);
        return -1;
    }
    if (ws_deliver_in(t, buf, cap, got))
        return 1;
    if (t->ws_closing)
        return 0;
    const size_t room = FC_WS_RX_CAP - t->sock_rx_len;
    if (room == 0u)
        return 0;
    const int n = recv(t->client_fd, (char*)(t->sock_rx + t->sock_rx_len), (int)room, 0);
    if (n > 0) {
        t->sock_rx_len += (size_t)n;
        ws_process_rx(t);
        if (ws_flush(t) < 0)
            t->ws_peer_closed = 1;
        if (ws_deliver_in(t, buf, cap, got))
            return 1;
        if (t->ws_peer_closed) {
            tcp_drain_client(t);
            tcp_close_client(t);
            return -1;
        }
        return 0;
    }
    if (n == 0) {
        tcp_close_client(t);
        return -1;
    }
    if (sock_would_block())
        return 0;
    tcp_close_client(t);
    return -1;
}

static void tcp_close_client(fc_transport* t) {
    if (t->client_fd != BRIDGE_SOCK_INVALID) {
        BRIDGE_SOCK_CLOSE(t->client_fd);
        t->client_fd = BRIDGE_SOCK_INVALID;
    }
    t->connected = 0;
    ws_reset(t);
}

fc_transport* fc_transport_tcp_server(const char* host, uint16_t port,
                                      uint16_t* bound_port,
                                      char* err, size_t err_cap) {
    if (bound_port) *bound_port = 0u;
    if (err && err_cap) err[0] = '\0';
    if (!host || host[0] == '\0') host = "127.0.0.1";
#ifdef _WIN32
    if (wsa_ensure(err, err_cap) != 0) return NULL;
#endif
    fc_transport* t = (fc_transport*)malloc(sizeof(*t));
    if (!t) {
        tr_set_err(err, err_cap, "out of memory");
        return NULL;
    }
    memset(t, 0, sizeof(*t));
    t->kind = FC_TRANSPORT_TCP;
    t->listen_fd = BRIDGE_SOCK_INVALID;
    t->client_fd = BRIDGE_SOCK_INVALID;
#ifdef _WIN32
    t->serial_handle = INVALID_HANDLE_VALUE;
#else
    t->serial_fd = -1;
#endif

    const bridge_sock_t fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (fd == BRIDGE_SOCK_INVALID) {
        tr_set_err(err, err_cap, "socket() failed");
        fc_transport_destroy(t);
        return NULL;
    }
    {
        const int one = 1;
#ifdef _WIN32
        /* T-102: на Windows SO_REUSEADDR позволяет второму сокету занять уже
         * занятый порт (конфликт не детектируется). SO_EXCLUSIVEADDRUSE даёт
         * bind fail при занятом порте и корректный перезапуск после close. */
        (void)setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                         (const char*)&one, (bridge_socklen_t)sizeof(one));
#else
        (void)setsockopt(fd, SOL_SOCKET, SO_REUSEADDR,
                         (const char*)&one, (bridge_socklen_t)sizeof(one));
#endif
    }
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
#ifdef _WIN32
    if (InetPtonA(AF_INET, host, &sa.sin_addr) != 1) {
        tr_set_err(err, err_cap, "invalid IPv4 bind address");
        BRIDGE_SOCK_CLOSE(fd);
        fc_transport_destroy(t);
        return NULL;
    }
#else
    if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
        tr_set_err(err, err_cap, "invalid IPv4 bind address");
        BRIDGE_SOCK_CLOSE(fd);
        fc_transport_destroy(t);
        return NULL;
    }
#endif
    if (bind(fd, (struct sockaddr*)&sa, (bridge_socklen_t)sizeof(sa)) != 0) {
        tr_set_err(err, err_cap, "bind() failed (port busy?)");
        BRIDGE_SOCK_CLOSE(fd);
        fc_transport_destroy(t);
        return NULL;
    }
    if (listen(fd, 4) != 0) {
        tr_set_err(err, err_cap, "listen() failed");
        BRIDGE_SOCK_CLOSE(fd);
        fc_transport_destroy(t);
        return NULL;
    }
    if (sock_set_nonblocking(fd) != 0) {
        tr_set_err(err, err_cap, "cannot set non-blocking mode");
        BRIDGE_SOCK_CLOSE(fd);
        fc_transport_destroy(t);
        return NULL;
    }
    {
        struct sockaddr_in actual;
        memset(&actual, 0, sizeof(actual));
        bridge_socklen_t alen = (bridge_socklen_t)sizeof(actual);
        if (getsockname(fd, (struct sockaddr*)&actual, &alen) == 0) {
            if (bound_port) *bound_port = ntohs(actual.sin_port);
        } else if (bound_port) {
            *bound_port = port;
        }
    }
    t->listen_fd = fd;
    return t;
}

#ifndef _WIN32
static speed_t serial_speed(uint32_t baud) {
    switch (baud) {
        case 9600u:   return B9600;
        case 19200u:  return B19200;
        case 38400u:  return B38400;
        case 57600u:  return B57600;
#ifdef B115200
        case 115200u: return B115200;
#endif
#ifdef B230400
        case 230400u: return B230400;
#endif
        default:      return (speed_t)0;
    }
}
#endif

fc_transport* fc_transport_serial(const char* device, uint32_t baud,
                                  char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (!device || device[0] == '\0') {
        tr_set_err(err, err_cap, "empty serial device");
        return NULL;
    }
    if (baud == 0u) baud = 115200u;
    fc_transport* t = (fc_transport*)malloc(sizeof(*t));
    if (!t) {
        tr_set_err(err, err_cap, "out of memory");
        return NULL;
    }
    memset(t, 0, sizeof(*t));
    t->kind = FC_TRANSPORT_SERIAL;
    t->listen_fd = BRIDGE_SOCK_INVALID;
    t->client_fd = BRIDGE_SOCK_INVALID;
#ifdef _WIN32
    t->serial_handle = INVALID_HANDLE_VALUE;
    char full[512];
    if (device[0] == '\\' && device[1] == '\\') {
        snprintf(full, sizeof(full), "%s", device);
    } else {
        snprintf(full, sizeof(full), "\\\\.\\%s", device);
    }
    HANDLE h = CreateFileA(full, GENERIC_READ | GENERIC_WRITE, 0u, NULL,
                           OPEN_EXISTING, 0u, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        tr_set_err(err, err_cap, "cannot open COM port");
        fc_transport_destroy(t);
        return NULL;
    }
    (void)SetupComm(h, 4096u, 4096u);
    DCB dcb;
    memset(&dcb, 0, sizeof(dcb));
    dcb.DCBlength = (DWORD)sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        tr_set_err(err, err_cap, "GetCommState failed");
        CloseHandle(h);
        fc_transport_destroy(t);
        return NULL;
    }
    dcb.BaudRate = (DWORD)baud;
    dcb.ByteSize = 8u;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_ENABLE;
    dcb.fRtsControl = RTS_CONTROL_ENABLE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    if (!SetCommState(h, &dcb)) {
        tr_set_err(err, err_cap, "SetCommState failed");
        CloseHandle(h);
        fc_transport_destroy(t);
        return NULL;
    }
    COMMTIMEOUTS ct;
    memset(&ct, 0, sizeof(ct));
    ct.ReadIntervalTimeout = MAXDWORD;
    ct.ReadTotalTimeoutMultiplier = 0u;
    ct.ReadTotalTimeoutConstant = 0u;
    ct.WriteTotalTimeoutMultiplier = 0u;
    ct.WriteTotalTimeoutConstant = 100u;
    (void)SetCommTimeouts(h, &ct);
    t->serial_handle = h;
    t->connected = 1;
    return t;
#else
    if (serial_speed(baud) == (speed_t)0) {
        tr_set_err(err, err_cap, "unsupported baud rate");
        fc_transport_destroy(t);
        return NULL;
    }
    const int fd = open(device, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) {
        tr_set_err(err, err_cap, "cannot open serial device");
        fc_transport_destroy(t);
        return NULL;
    }
    struct termios tio;
    memset(&tio, 0, sizeof(tio));
    if (tcgetattr(fd, &tio) != 0) {
        tr_set_err(err, err_cap, "tcgetattr failed");
        close(fd);
        fc_transport_destroy(t);
        return NULL;
    }
    tio.c_iflag &= (tcflag_t)~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR |
                               IGNCR | ICRNL | IXON | IXOFF | IXANY);
    tio.c_oflag &= (tcflag_t)~OPOST;
    tio.c_lflag &= (tcflag_t)~(ECHO | ECHONL | ICANON | ISIG | IEXTEN);
    tio.c_cflag &= (tcflag_t)~(CSIZE | PARENB | PARODD);
    tio.c_cflag |= (CS8 | CREAD | CLOCAL);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    const speed_t sp = serial_speed(baud);
    (void)cfsetispeed(&tio, sp);
    (void)cfsetospeed(&tio, sp);
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        tr_set_err(err, err_cap, "tcsetattr failed");
        close(fd);
        fc_transport_destroy(t);
        return NULL;
    }
    t->serial_fd = fd;
    t->connected = 1;
    return t;
#endif
}

void fc_transport_destroy(fc_transport* t) {
    if (!t) return;
    if (t->kind == FC_TRANSPORT_TCP) {
        tcp_close_client(t);
        if (t->listen_fd != BRIDGE_SOCK_INVALID) {
            BRIDGE_SOCK_CLOSE(t->listen_fd);
            t->listen_fd = BRIDGE_SOCK_INVALID;
        }
    } else {
#ifdef _WIN32
        if (t->serial_handle != INVALID_HANDLE_VALUE) {
            CloseHandle(t->serial_handle);
            t->serial_handle = INVALID_HANDLE_VALUE;
        }
#else
        if (t->serial_fd >= 0) {
            close(t->serial_fd);
            t->serial_fd = -1;
        }
#endif
    }
    free(t);
}

int fc_transport_connected(const fc_transport* t) {
    if (!t) return 0;
    return t->connected ? 1 : 0;
}

int fc_transport_wait(fc_transport* t, int timeout_ms) {
    if (!t) return FC_TRANSPORT_ERROR;
    if (timeout_ms < 0) timeout_ms = 0;
    if (t->kind == FC_TRANSPORT_TCP) {
        if (t->connected &&
            (t->ws_mode == FC_WS_HANDSHAKE || t->ws_mode == FC_WS_OPEN)) {
            if (ws_flush(t) < 0)
                t->ws_peer_closed = 1;
            if (t->ws_peer_closed)
                return FC_TRANSPORT_EVENT;
        }
        const bridge_sock_t target = t->connected ? t->client_fd : t->listen_fd;
        if (target == BRIDGE_SOCK_INVALID) return FC_TRANSPORT_ERROR;
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(target, &rfds);
        struct timeval tv;
        tv.tv_sec = timeout_ms / 1000;
        tv.tv_usec = (timeout_ms % 1000) * 1000;
#ifdef _WIN32
        const int n = select(0, &rfds, NULL, NULL, &tv);
#else
        const int n = select((int)(target + 1), &rfds, NULL, NULL, &tv);
#endif
        if (n < 0) {
#ifndef _WIN32
            if (errno == EINTR) return FC_TRANSPORT_TIMEOUT;
#endif
            return FC_TRANSPORT_ERROR;
        }
        if (n == 0 || !FD_ISSET(target, &rfds)) return FC_TRANSPORT_TIMEOUT;
        if (!t->connected) {
            struct sockaddr_in ca;
            memset(&ca, 0, sizeof(ca));
            bridge_socklen_t clen = (bridge_socklen_t)sizeof(ca);
            bridge_sock_t c = accept(t->listen_fd, (struct sockaddr*)&ca, &clen);
            if (c == BRIDGE_SOCK_INVALID) {
                if (sock_would_block()) return FC_TRANSPORT_TIMEOUT;
                return FC_TRANSPORT_ERROR;
            }
            if (sock_set_nonblocking(c) != 0) {
                BRIDGE_SOCK_CLOSE(c);
                return FC_TRANSPORT_ERROR;
            }
            sock_set_nodelay(c);
            tcp_close_client(t);
            t->client_fd = c;
            t->connected = 1;
            return FC_TRANSPORT_ACCEPTED;
        }
        return FC_TRANSPORT_EVENT;
    }
#ifdef _WIN32
    if (t->serial_handle == INVALID_HANDLE_VALUE) return FC_TRANSPORT_ERROR;
    Sleep((DWORD)(timeout_ms > 0 ? timeout_ms : 1));
    return FC_TRANSPORT_EVENT;
#else
    if (t->serial_fd < 0) return FC_TRANSPORT_ERROR;
    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(t->serial_fd, &rfds);
    struct timeval tv;
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    const int n = select(t->serial_fd + 1, &rfds, NULL, NULL, &tv);
    if (n < 0) {
        if (errno == EINTR) return FC_TRANSPORT_TIMEOUT;
        return FC_TRANSPORT_ERROR;
    }
    return (n > 0 && FD_ISSET(t->serial_fd, &rfds)) ? FC_TRANSPORT_EVENT
                                                    : FC_TRANSPORT_TIMEOUT;
#endif
}

int fc_transport_read(fc_transport* t, uint8_t* buf, size_t cap, size_t* got) {
    if (!t || !buf || !got) return FC_TRANSPORT_ERROR;
    *got = 0u;
    if (!t->connected) return 0;
    if (cap == 0u) return 0;
    if (t->kind == FC_TRANSPORT_TCP) {
        if (t->ws_mode == FC_WS_UNDECIDED || t->ws_mode == FC_WS_HANDSHAKE) {
            const int r = ws_ingest_handshake(t);
            if (r < 0)
                return -1;
            if (t->ws_reject) {
                if (ws_flush(t) < 0)
                    t->ws_peer_closed = 1;
                if (t->ws_peer_closed || t->ws_out_len == 0u) {
                    tcp_drain_client(t);
                    tcp_close_client(t);
                    return -1;
                }
                return 0;
            }
            if (t->ws_mode == FC_WS_OPEN)
                return ws_read_open(t, buf, cap, got);
            if (t->ws_mode == FC_WS_UNDECIDED)
                return 0;
            /* FC_WS_RAW: отдаём накопленные байты ниже */
        }
        if (t->ws_mode == FC_WS_RAW) {
            if (ws_deliver_in(t, buf, cap, got))
                return 1;
        } else if (t->ws_mode == FC_WS_OPEN) {
            return ws_read_open(t, buf, cap, got);
        }
        if (cap > 65536u) cap = 65536u;
        const int n = recv(t->client_fd, (char*)buf, (int)cap, 0);
        if (n > 0) {
            *got = (size_t)n;
            return 1;
        }
        if (n == 0) {
            tcp_close_client(t);
            return -1;
        }
        if (sock_would_block()) return 0;
        tcp_close_client(t);
        return -1;
    }
#ifdef _WIN32
    if (t->serial_handle == INVALID_HANDLE_VALUE) return -1;
    if (cap > 4096u) cap = 4096u;
    DWORD n = 0u;
    if (ReadFile(t->serial_handle, buf, (DWORD)cap, &n, NULL)) {
        if (n > 0u) {
            *got = (size_t)n;
            return 1;
        }
        return 0;
    }
    if (GetLastError() == ERROR_IO_PENDING) return 0;
    return -1;
#else
    if (t->serial_fd < 0) return -1;
    if (cap > 4096u) cap = 4096u;
    const ssize_t n = read(t->serial_fd, buf, cap);
    if (n > 0) {
        *got = (size_t)n;
        return 1;
    }
    if (n < 0 && sock_would_block()) return 0;
    if (n == 0) return 0;
    return -1;
#endif
}

int fc_transport_write(fc_transport* t, const uint8_t* buf, size_t len, size_t* sent) {
    if (!t || !buf || !sent) return FC_TRANSPORT_ERROR;
    *sent = 0u;
    if (!t->connected) return 0;
    if (len == 0u) return 0;
    if (t->kind == FC_TRANSPORT_TCP) {
        if (t->ws_mode == FC_WS_OPEN) {
            if (ws_flush(t) < 0)
                t->ws_peer_closed = 1;
            if (t->ws_peer_closed)
                return -1;
            if (t->ws_closing) {
                *sent = 0u;
                return 0;
            }
            if (len > 65536u)
                len = 65536u;
            size_t chunk = len;
            for (;;) {
                const size_t free_space = FC_WS_OUT_CAP - t->ws_out_len;
                const size_t hl = (chunk <= 125u) ? 2u : ((chunk <= 65535u) ? 4u : 10u);
                if (hl + chunk <= free_space)
                    break;
                if (free_space <= 10u) {
                    *sent = 0u;
                    return 0;
                }
                chunk = free_space - 10u;
            }
            if (!ws_queue_frame(t, 0x2u, buf, chunk)) {
                *sent = 0u;
                return 0;
            }
            *sent = chunk;
            if (ws_flush(t) < 0)
                t->ws_peer_closed = 1;
            return 1;
        }
        if (t->ws_mode != FC_WS_RAW) {
            /* автоопределение/HTTP-рукопожатие ещё не завершены */
            *sent = 0u;
            return 0;
        }
        if (len > 65536u) len = 65536u;
        const int n = send(t->client_fd, (const char*)buf, (int)len, 0);
        if (n > 0) {
            *sent = (size_t)n;
            return 1;
        }
        if (n == 0) return 0;
        if (sock_would_block()) return 0;
        tcp_close_client(t);
        return -1;
    }
#ifdef _WIN32
    if (t->serial_handle == INVALID_HANDLE_VALUE) return -1;
    DWORD n = 0u;
    if (WriteFile(t->serial_handle, buf, (DWORD)len, &n, NULL)) {
        if (n > 0u) {
            *sent = (size_t)n;
            return 1;
        }
        return 0;
    }
    if (GetLastError() == ERROR_IO_PENDING) return 0;
    return -1;
#else
    if (t->serial_fd < 0) return -1;
    const ssize_t n = write(t->serial_fd, buf, len);
    if (n > 0) {
        *sent = (size_t)n;
        return 1;
    }
    if (n < 0 && sock_would_block()) return 0;
    return (n == 0) ? 0 : -1;
#endif
}

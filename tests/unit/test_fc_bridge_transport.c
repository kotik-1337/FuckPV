/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_fc_bridge_transport.c — T-183: unit-тест транспорта MSP-моста:
 * сырой TCP без изменений и WebSocket (RFC6455) на том же порту —
 * handshake, входящие masked-фреймы, исходящие 16/64-битные фреймы без
 * маски, backpressure с частичной записью без потерь/дублей байт.
 */
#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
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
typedef SOCKET tsock_t;
typedef int tsocklen_t;
#define TSOCK_INVALID INVALID_SOCKET
static void tsock_close(tsock_t s) {
    closesocket(s);
}
static int tsock_wouldblock(void) {
    const int e = WSAGetLastError();
    return (e == WSAEWOULDBLOCK || e == WSAEINTR) ? 1 : 0;
}
static int tsock_init(void) {
    WSADATA w;
    return WSAStartup(MAKEWORD(2, 2), &w) == 0 ? 0 : -1;
}
static void tsock_sleep(int ms) {
    Sleep((DWORD)ms);
}
static void tsock_nonblock(tsock_t s) {
    u_long mode = 1;
    (void)ioctlsocket(s, FIONBIO, &mode);
}
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif
typedef int tsock_t;
typedef socklen_t tsocklen_t;
#define TSOCK_INVALID (-1)
static void tsock_close(tsock_t s) {
    close(s);
}
static int tsock_wouldblock(void) {
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 1 : 0;
}
static int tsock_init(void) {
    return 0;
}
static void tsock_sleep(int ms) {
#ifdef __EMSCRIPTEN__
    /* WASM/Node: отдать управление event loop (Asyncify + node:net). */
    emscripten_sleep((double)ms);
#else
    (void)usleep((useconds_t)ms * 1000u);
#endif
}
static void tsock_nonblock(tsock_t s) {
    const int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0)
        (void)fcntl(s, F_SETFL, fl | O_NONBLOCK);
}
#endif

static int fails = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                 \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

static tsock_t cli_open(uint16_t port) {
    tsock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == TSOCK_INVALID)
        return s;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, (tsocklen_t)sizeof(a)) != 0) {
        tsock_close(s);
        return TSOCK_INVALID;
    }
    const int one = 1;
#ifdef _WIN32
    (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, (tsocklen_t)sizeof(one));
#else
    (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const void *)&one, (tsocklen_t)sizeof(one));
#endif
    tsock_nonblock(s);
    return s;
}

static int cli_send_all(tsock_t s, const uint8_t *data, size_t len) {
    size_t off = 0u;
    for (int guard = 0; guard < 20000 && off < len; guard++) {
        const int n = send(s, (const char *)(data + off), (int)(len - off), 0);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && tsock_wouldblock()) {
            tsock_sleep(1);
            continue;
        }
        return -1;
    }
    return off == len ? 0 : -1;
}

/* Один шаг обслуживания сервера: wait + чтение (read также флашит ws_out). */
static void srv_pump(fc_transport *t) {
    uint8_t tmp[2048];
    (void)fc_transport_wait(t, 0);
    for (;;) {
        size_t got = 0u;
        if (fc_transport_read(t, tmp, sizeof(tmp), &got) <= 0)
            break;
    }
}

static int srv_wait_accept(fc_transport *t) {
    for (int i = 0; i < 1000; i++) {
        const int w = fc_transport_wait(t, 0);
        if (w == FC_TRANSPORT_ACCEPTED)
            return 1;
        if (w == FC_TRANSPORT_ERROR)
            return 0;
        tsock_sleep(1);
    }
    return 0;
}

static int srv_wait_disconnect(fc_transport *t) {
    uint8_t tmp[1024];
    for (int i = 0; i < 2000; i++) {
        (void)fc_transport_wait(t, 0);
        for (;;) {
            size_t got = 0u;
            const int r = fc_transport_read(t, tmp, sizeof(tmp), &got);
            if (r < 0)
                return 1;
            if (r == 0)
                break;
        }
        tsock_sleep(1);
    }
    return 0;
}

static size_t srv_read_need(fc_transport *t, uint8_t *out, size_t need, int timeout_ms) {
    size_t total = 0u;
    uint8_t tmp[2048];
    for (int ms = 0; ms < timeout_ms && total < need; ms++) {
        (void)fc_transport_wait(t, 0);
        for (;;) {
            size_t got = 0u;
            const int r = fc_transport_read(t, tmp, sizeof(tmp), &got);
            if (r <= 0)
                break;
            size_t copy = got;
            if (copy > need - total)
                copy = need - total;
            memcpy(out + total, tmp, copy);
            total += copy;
        }
        if (total < need)
            tsock_sleep(1);
    }
    return total;
}

/* Читает с клиента, подкачивая сервер, пока не накоплено need байт. */
static size_t cli_read_need(tsock_t s, uint8_t *out, size_t need, fc_transport *t, int timeout_ms) {
    size_t total = 0u;
    for (int ms = 0; ms < timeout_ms && total < need; ms++) {
        srv_pump(t);
        for (;;) {
            if (total >= need)
                break;
            const int n = recv(s, (char *)(out + total), (int)(need - total), 0);
            if (n > 0) {
                total += (size_t)n;
                continue;
            }
            if (n < 0 && tsock_wouldblock())
                break;
            if (n == 0)
                return total;
            break;
        }
        if (total < need)
            tsock_sleep(1);
    }
    return total;
}

static int cli_read_http(tsock_t s, char *out, size_t cap, fc_transport *t, int timeout_ms) {
    size_t total = 0u;
    for (int ms = 0; ms < timeout_ms; ms++) {
        srv_pump(t);
        for (;;) {
            if (total + 1u >= cap)
                break;
            const int n = recv(s, out + total, (int)(cap - 1u - total), 0);
            if (n > 0) {
                total += (size_t)n;
                out[total] = '\0';
                for (size_t i = 0u; i + 4u <= total; i++) {
                    if (memcmp(out + i, "\r\n\r\n", 4u) == 0)
                        return (int)(i + 4u);
                }
                continue;
            }
            if (n < 0 && tsock_wouldblock())
                break;
            if (n == 0)
                break;
            break;
        }
        tsock_sleep(1);
    }
    out[total < cap ? total : cap - 1u] = '\0';
    return 0;
}

static int count_substr(const char *hay, const char *needle) {
    const size_t nl = strlen(needle);
    if (nl == 0u)
        return 0;
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)) != NULL; p += nl)
        n++;
    return n;
}

/* Клиентский masked WS-фрейм (RFC6455). */
static size_t make_client_frame(uint8_t *out, size_t cap, uint8_t opcode, const uint8_t *payload,
                                size_t len) {
    static const uint8_t mask[4] = {0x11u, 0x22u, 0x33u, 0x44u};
    size_t h = 0u;
    if (cap < 14u + len)
        return 0u;
    out[h++] = (uint8_t)(0x80u | opcode);
    if (len <= 125u) {
        out[h++] = (uint8_t)(0x80u | len);
    } else if (len <= 65535u) {
        out[h++] = (uint8_t)(0x80u | 126u);
        out[h++] = (uint8_t)((len >> 8) & 0xFFu);
        out[h++] = (uint8_t)(len & 0xFFu);
    } else {
        out[h++] = (uint8_t)(0x80u | 127u);
        const uint64_t l64 = (uint64_t)len;
        for (int i = 0; i < 8; i++)
            out[h++] = (uint8_t)((l64 >> (56 - 8 * i)) & 0xFFu);
    }
    memcpy(out + h, mask, 4u);
    h += 4u;
    for (size_t k = 0u; k < len; k++)
        out[h + k] = (uint8_t)(payload[k] ^ mask[k & 3u]);
    return h + len;
}

static uint8_t g_big1[65536];
static uint8_t g_big2[65536];
static uint8_t g_rx[140000];

static void test_transport_raw_and_ws(void) {
    printf("-- fc_bridge_transport: raw TCP + WebSocket (T-183) --\n");
    CHECK(tsock_init() == 0, "sockets init");
    char err[128];
    uint16_t port = 0u;
    fc_transport *t = fc_transport_tcp_server("127.0.0.1", 0u, &port, err, sizeof(err));
    CHECK(t != NULL && port != 0u, "tcp server start");
    if (!t)
        return;

    /* 1) Сырой TCP — как T-019/T-102. */
    tsock_t c = cli_open(port);
    CHECK(c != TSOCK_INVALID, "raw client connect");
    CHECK(srv_wait_accept(t), "raw accept");
    if (c != TSOCK_INVALID) {
        const char *ping = "ping";
        CHECK(cli_send_all(c, (const uint8_t *)ping, 4u) == 0, "raw send");
        uint8_t in[16];
        CHECK(srv_read_need(t, in, 4u, 2000) == 4u && memcmp(in, "ping", 4u) == 0,
              "raw read exact");
        size_t sent = 0u;
        const char *pong = "pong";
        CHECK(fc_transport_write(t, (const uint8_t *)pong, 4u, &sent) == 1 && sent == 4u,
              "raw write");
        uint8_t out[16];
        CHECK(cli_read_need(c, out, 4u, t, 2000) == 4u && memcmp(out, "pong", 4u) == 0,
              "raw recv exact");
        tsock_close(c);
        CHECK(srv_wait_disconnect(t), "raw disconnect detected");
    }

    /* 2) WebSocket handshake + входящий masked-фрейм. */
    tsock_t w = cli_open(port);
    CHECK(w != TSOCK_INVALID, "ws client connect");
    CHECK(srv_wait_accept(t), "ws accept");
    if (w == TSOCK_INVALID) {
        fc_transport_destroy(t);
        return;
    }
    {
        static const char req[] = "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                                  "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                                  "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                                  "Sec-WebSocket-Version: 13\r\n\r\n";
        CHECK(cli_send_all(w, (const uint8_t *)req, sizeof(req) - 1u) == 0, "ws request send");
        char resp[512];
        CHECK(cli_read_http(w, resp, sizeof(resp), t, 2000) > 0 &&
                  strstr(resp, "HTTP/1.1 101 Switching Protocols") != NULL &&
                  strstr(resp, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != NULL,
              "ws 101 + accept");
        CHECK(strstr(resp, "Sec-WebSocket-Protocol") == NULL,
              "ws no subprotocol requested -> no protocol header");
    }
    {
        uint8_t pl[200];
        for (size_t i = 0u; i < sizeof(pl); i++)
            pl[i] = (uint8_t)(i * 7u + 3u);
        static uint8_t frame[256];
        const size_t fl = make_client_frame(frame, sizeof(frame), 0x2u, pl, sizeof(pl));
        CHECK(fl > 0u && cli_send_all(w, frame, fl) == 0, "ws send masked 16-bit frame");
        uint8_t got[200];
        CHECK(srv_read_need(t, got, sizeof(got), 3000) == sizeof(got) &&
                  memcmp(got, pl, sizeof(pl)) == 0,
              "ws decoded incoming payload exact");
    }

    /* 3) Исходящий 64-битный фрейм (payload 65536) без маски. */
    for (size_t i = 0u; i < sizeof(g_big1); i++) {
        g_big1[i] = (uint8_t)((i * 131u + 17u) & 0xFFu);
        g_big2[i] = (uint8_t)((i * 17u + 131u) & 0xFFu);
    }
    {
        size_t sent = 0u;
        CHECK(fc_transport_write(t, g_big1, sizeof(g_big1), &sent) == 1 && sent == 65536u,
              "ws write 65536 queued");
        const size_t need = 10u + 65536u;
        CHECK(cli_read_need(w, g_rx, need, t, 5000) == need, "ws recv 64-bit frame");
        CHECK(g_rx[0] == 0x82u, "ws server binary FIN=1");
        CHECK((g_rx[1] & 0x80u) == 0u, "ws server frame unmasked");
        CHECK((g_rx[1] & 0x7Fu) == 127u, "ws 64-bit length marker");
        uint64_t l = 0u;
        for (int i = 0; i < 8; i++)
            l = (l << 8) | (uint64_t)g_rx[2 + i];
        CHECK(l == 65536u, "ws 64-bit length = 65536");
        CHECK(memcmp(g_rx + 10u, g_big1, 65536u) == 0, "ws 64-bit payload exact");
    }

    /* 4) Исходящий 16-битный фрейм (payload 200). */
    {
        size_t sent = 0u;
        CHECK(fc_transport_write(t, g_big1, 200u, &sent) == 1 && sent == 200u,
              "ws write 200 queued");
        const size_t need = 4u + 200u;
        CHECK(cli_read_need(w, g_rx, need, t, 3000) == need, "ws recv 16-bit frame");
        CHECK(g_rx[0] == 0x82u && (g_rx[1] & 0x80u) == 0u, "ws 16-bit frame header");
        CHECK((g_rx[1] & 0x7Fu) == 126u && g_rx[2] == 0x00u && g_rx[3] == 0xC8u,
              "ws 16-bit length 200");
        CHECK(memcmp(g_rx + 4u, g_big1, 200u) == 0, "ws 16-bit payload exact");
    }

    /* 5) Backpressure: без чтения клиентом пишем крупный поток, пока мост не
     * вернёт 0/частичную запись; затем досылаем остаток при вычитке клиентом
     * и проверяем побайтно, что нет потерь/дублей. */
    {
        const size_t kTotalChunk = 65536u;
        uint8_t chunk[65536];
        size_t produced = 0u;
        int bp_seen = 0;
        for (int attempt = 0; attempt < 128; attempt++) {
            const size_t want = kTotalChunk;
            for (size_t k = 0u; k < want; k++)
                chunk[k] = (uint8_t)(((produced + k) * 131u + 17u) & 0xFFu);
            size_t s = 0u;
            const int r = fc_transport_write(t, chunk, want, &s);
            if (r == 1 && s > 0u) {
                produced += s;
                if (s < want) {
                    bp_seen = 1;
                    break;
                }
                continue;
            }
            bp_seen = (r == 0) ? 1 : 0;
            break;
        }
        CHECK(bp_seen, "bp: write backpressure (0/partial) observed");
        const size_t total = produced + 2u * kTotalChunk;
        size_t sent_total = produced;
        uint8_t hdr_buf[131072];
        size_t hlen = 0u;
        size_t decoded = 0u;
        int verify_ok = 1;
        int guard = 0;
        while (decoded < total && guard < 200000) {
            guard++;
            int progress = 0;
            while (sent_total < total) {
                const size_t want =
                    kTotalChunk < total - sent_total ? kTotalChunk : total - sent_total;
                for (size_t k = 0u; k < want; k++)
                    chunk[k] = (uint8_t)(((sent_total + k) * 131u + 17u) & 0xFFu);
                size_t s = 0u;
                const int r = fc_transport_write(t, chunk, want, &s);
                if (r == 1 && s > 0u) {
                    sent_total += s;
                    progress = 1;
                    if (s < want)
                        break;
                    continue;
                }
                break;
            }
            (void)fc_transport_wait(t, 0);
            for (;;) {
                if (hlen >= sizeof(hdr_buf))
                    break;
                const int n = recv(w, (char *)(hdr_buf + hlen), (int)(sizeof(hdr_buf) - hlen), 0);
                if (n > 0) {
                    hlen += (size_t)n;
                    progress = 1;
                    continue;
                }
                if (n < 0 && tsock_wouldblock())
                    break;
                if (n == 0)
                    break;
                break;
            }
            for (;;) {
                if (hlen < 2u)
                    break;
                const uint8_t b0 = hdr_buf[0];
                const uint8_t b1 = hdr_buf[1];
                if (b0 != 0x82u || (b1 & 0x80u) != 0u) {
                    verify_ok = 0;
                    break;
                }
                size_t hl = 2u;
                uint64_t plen = b1 & 0x7Fu;
                if (plen == 126u) {
                    if (hlen < 4u)
                        break;
                    plen = ((uint64_t)hdr_buf[2] << 8) | (uint64_t)hdr_buf[3];
                    hl = 4u;
                } else if (plen == 127u) {
                    if (hlen < 10u)
                        break;
                    plen = 0u;
                    for (int k = 0; k < 8; k++)
                        plen = (plen << 8) | (uint64_t)hdr_buf[2 + k];
                    hl = 10u;
                }
                if (hlen < hl + (size_t)plen)
                    break;
                for (size_t k = 0u; k < (size_t)plen; k++) {
                    const uint8_t want_byte = (uint8_t)(((decoded + k) * 131u + 17u) & 0xFFu);
                    if (hdr_buf[hl + k] != want_byte) {
                        verify_ok = 0;
                        break;
                    }
                }
                decoded += (size_t)plen;
                const size_t total_frame = hl + (size_t)plen;
                if (total_frame < hlen)
                    memmove(hdr_buf, hdr_buf + total_frame, hlen - total_frame);
                hlen -= total_frame;
                progress = 1;
                if (!verify_ok || decoded >= total)
                    break;
            }
            if (!verify_ok)
                break;
            if (!progress)
                tsock_sleep(1);
        }
        CHECK(verify_ok, "bp: ws frame headers valid/unmasked");
        CHECK(decoded == total && sent_total == total, "bp: all bytes delivered");
    }
    tsock_close(w);
    (void)srv_wait_disconnect(t);

    /* 6) T-214: браузерный handshake app.betaflight.com
     * (Origin + Sec-WebSocket-Protocol: binary) -> 101 с выбранным binary. */
    {
        tsock_t b = cli_open(port);
        CHECK(b != TSOCK_INVALID, "browser ws connect");
        CHECK(srv_wait_accept(t), "browser ws accept");
        if (b != TSOCK_INVALID) {
            static const char req[] =
                "GET / HTTP/1.1\r\n"
                "Host: 127.0.0.1:5761\r\n"
                "Origin: https://app.betaflight.com\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n"
                "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                "Sec-WebSocket-Version: 13\r\n"
                "Sec-WebSocket-Protocol: binary\r\n"
                "Sec-WebSocket-Extensions: permessage-deflate; client_max_window_bits\r\n\r\n";
            CHECK(cli_send_all(b, (const uint8_t *)req, sizeof(req) - 1u) == 0,
                  "browser ws request send");
            char resp[1024];
            CHECK(cli_read_http(b, resp, sizeof(resp), t, 2000) > 0 &&
                      strstr(resp, "HTTP/1.1 101 Switching Protocols") != NULL &&
                      strstr(resp, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != NULL,
                  "browser ws 101 + accept");
            CHECK(strstr(resp, "Sec-WebSocket-Protocol: binary\r\n") != NULL,
                  "browser ws selects binary");
            CHECK(count_substr(resp, "Sec-WebSocket-Protocol:") == 1,
                  "browser ws protocol header exactly once");
            uint8_t pl[4] = {'M', 'S', 'P', 1};
            static uint8_t frame[32];
            const size_t fl = make_client_frame(frame, sizeof(frame), 0x2u, pl, sizeof(pl));
            CHECK(fl > 0u && cli_send_all(b, frame, fl) == 0, "browser ws send binary frame");
            uint8_t got[4];
            CHECK(srv_read_need(t, got, sizeof(got), 2000) == sizeof(got) &&
                      memcmp(got, pl, sizeof(pl)) == 0,
                  "browser ws binary payload exact");
            tsock_close(b);
            (void)srv_wait_disconnect(t);
        }
    }

    /* 7) T-214: несколько токенов — выбираем binary. */
    {
        tsock_t b = cli_open(port);
        CHECK(b != TSOCK_INVALID, "multi-token ws connect");
        CHECK(srv_wait_accept(t), "multi-token ws accept");
        if (b != TSOCK_INVALID) {
            static const char req[] =
                "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                "Sec-WebSocket-Version: 13\r\n"
                "Sec-WebSocket-Protocol: foo, binary, bar\r\n\r\n";
            CHECK(cli_send_all(b, (const uint8_t *)req, sizeof(req) - 1u) == 0,
                  "multi-token ws request send");
            char resp[1024];
            CHECK(cli_read_http(b, resp, sizeof(resp), t, 2000) > 0 &&
                      strstr(resp, "HTTP/1.1 101 Switching Protocols") != NULL,
                  "multi-token ws 101");
            CHECK(strstr(resp, "Sec-WebSocket-Protocol: binary\r\n") != NULL &&
                      count_substr(resp, "Sec-WebSocket-Protocol:") == 1,
                  "multi-token ws selects binary once");
            tsock_close(b);
            (void)srv_wait_disconnect(t);
        }
    }

    /* 8) T-214: неизвестный subprotocol -> 400 до апгрейда. */
    {
        tsock_t b = cli_open(port);
        CHECK(b != TSOCK_INVALID, "unknown-proto ws connect");
        CHECK(srv_wait_accept(t), "unknown-proto ws accept");
        if (b != TSOCK_INVALID) {
            static const char req[] =
                "GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n"
                "Upgrade: websocket\r\nConnection: Upgrade\r\n"
                "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
                "Sec-WebSocket-Version: 13\r\n"
                "Sec-WebSocket-Protocol: foo\r\n\r\n";
            CHECK(cli_send_all(b, (const uint8_t *)req, sizeof(req) - 1u) == 0,
                  "unknown-proto ws request send");
            char resp[512];
            CHECK(cli_read_http(b, resp, sizeof(resp), t, 2000) > 0 &&
                      strstr(resp, "HTTP/1.1 400 Bad Request") != NULL,
                  "unknown-proto ws -> 400");
            tsock_close(b);
            (void)srv_wait_disconnect(t);
        }
    }

    fc_transport_destroy(t);
}

int main(void) {
    test_transport_raw_and_ws();
    if (fails != 0) {
        printf("test_fc_bridge_transport: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_fc_bridge_transport: OK (%d checks)\n", checks);
    return 0;
}

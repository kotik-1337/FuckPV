/* SPDX-License-Identifier: GPL-3.0-or-later */
/* app_esc_bridge.c — T-004-esc_simulation_bluejay: TCP-мост ESC (см.
 * app_esc_bridge.h). Реализация на существующем транспорте MSP-моста. */
#include "app_esc_bridge.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef __EMSCRIPTEN__
#include "fc_bridge_io.h"
#include "fc_bridge_transport.h"
#endif

#define ESC_BRIDGE_MSP_BUF_CAP 261u /* '$' 'M' '<' len cmd payload[255] crc */
#define ESC_BRIDGE_SESS_TX_CAP 2048u

struct app_esc_bridge {
    uint16_t configured_port;
    uint16_t bound_port;
#ifndef __EMSCRIPTEN__
    fc_transport *transport;
    fc_bridge_io *io;
#endif
    esc_4way_engine *engine;
    app_esc_bridge_state state;
    app_esc_bridge_err error;
    uint8_t client_connected;
    uint8_t session_4way;
    uint32_t starts;
    uint32_t stops;
    uint32_t errors;
    uint32_t clients;
    uint32_t msp_frames;
    uint32_t passthroughs;
    uint32_t interface_exits;
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    uint8_t msp_buf[ESC_BRIDGE_MSP_BUF_CAP];
    size_t msp_len;
    uint8_t sess_tx[ESC_BRIDGE_SESS_TX_CAP];
    size_t sess_tx_len;
    char last_event[64];
    char detail[128];
};

static void bridge_set_detail(app_esc_bridge *b, const char *msg) {
    if (!b)
        return;
    snprintf(b->detail, sizeof(b->detail), "%s", msg ? msg : "");
}

static void bridge_set_event(app_esc_bridge *b, const char *msg) {
    if (!b)
        return;
    snprintf(b->last_event, sizeof(b->last_event), "%s", msg ? msg : "");
}

#ifndef __EMSCRIPTEN__
static int sess_tx_push(app_esc_bridge *b, const uint8_t *data, size_t len) {
    if (len > ESC_BRIDGE_SESS_TX_CAP - b->sess_tx_len)
        return 0;
    memcpy(b->sess_tx + b->sess_tx_len, data, len);
    b->sess_tx_len += len;
    return 1;
}

/* MSP v1 ответ MSP_SET_PASSTHROUGH: '$' 'M' '>' len=1 cmd=0xF5 payload=count crc. */
static int msp_reply_passthrough(app_esc_bridge *b, uint8_t count) {
    uint8_t frame[7];
    frame[0] = (uint8_t)'$';
    frame[1] = (uint8_t)'M';
    frame[2] = (uint8_t)'>';
    frame[3] = 1u;
    frame[4] = (uint8_t)APP_ESC_BRIDGE_MSP_SET_PASSTHROUGH;
    frame[5] = count;
    frame[6] = (uint8_t)(frame[3] ^ frame[4] ^ frame[5]);
    return sess_tx_push(b, frame, sizeof(frame));
}

static void bridge_reset_session(app_esc_bridge *b) {
    if (!b)
        return;
    b->msp_len = 0u;
    b->sess_tx_len = 0u;
    b->session_4way = 0u;
    if (b->engine)
        esc_engine_reset_session(b->engine);
}

/* Переносит ответы движка в sess_tx, сохраняя хронологический порядок
 * (например, ответ InterfaceExit перед последующими MSP-ответами). */
static void bridge_flush_engine_to_sess(app_esc_bridge *b) {
    if (!b || !b->engine)
        return;
    uint8_t tmp[256];
    for (;;) {
        const size_t room = ESC_BRIDGE_SESS_TX_CAP - b->sess_tx_len;
        if (room == 0u)
            break;
        const size_t want = room < sizeof(tmp) ? room : sizeof(tmp);
        const size_t got = esc_engine_poll(b->engine, tmp, want);
        if (got == 0u)
            break;
        memcpy(b->sess_tx + b->sess_tx_len, tmp, got);
        b->sess_tx_len += got;
    }
}

/* Разбор MSP v1 запросов в ожидании MSP_SET_PASSTHROUGH. Возвращает число
 * обработанных байт (0 — backpressure по очереди ответов). */
static size_t bridge_consume_msp(app_esc_bridge *b, const uint8_t *data, size_t len) {
    size_t i = 0u;
    while (i < len) {
        if (b->sess_tx_len > ESC_BRIDGE_SESS_TX_CAP - 7u)
            break; /* запас под ответ MSP_SET_PASSTHROUGH */
        const uint8_t c = data[i];
        if (b->msp_len == 0u) {
            if (c == (uint8_t)'$')
                b->msp_buf[b->msp_len++] = c;
            i++;
            continue;
        }
        if (b->msp_len == 1u) {
            if (c == (uint8_t)'M') {
                b->msp_buf[b->msp_len++] = c;
            } else {
                b->msp_len = 0u;
                if (c == (uint8_t)'$')
                    b->msp_buf[b->msp_len++] = c;
            }
            i++;
            continue;
        }
        if (b->msp_len == 2u) {
            if (c == (uint8_t)'<') {
                b->msp_buf[b->msp_len++] = c;
            } else {
                b->msp_len = 0u;
                if (c == (uint8_t)'$')
                    b->msp_buf[b->msp_len++] = c;
            }
            i++;
            continue;
        }
        if (b->msp_len >= ESC_BRIDGE_MSP_BUF_CAP) {
            b->msp_len = 0u;
            i++;
            continue;
        }
        b->msp_buf[b->msp_len++] = c;
        i++;
        if (b->msp_len < 5u)
            continue;
        const size_t plen = (size_t)b->msp_buf[3];
        const size_t need = 6u + plen;
        if (b->msp_len < need)
            continue;
        uint8_t crc = 0u;
        for (size_t k = 3u; k < 5u + plen; k++)
            crc ^= b->msp_buf[k];
        if (crc == b->msp_buf[5u + plen]) {
            const uint8_t cmd = b->msp_buf[4];
            b->msp_frames++;
            if (cmd == (uint8_t)APP_ESC_BRIDGE_MSP_SET_PASSTHROUGH) {
                if (plen == 0u) {
                    const uint8_t count = b->engine ? esc_engine_esc_count(b->engine) : 0u;
                    (void)msp_reply_passthrough(b, count);
                    if (b->engine)
                        esc_engine_reset_session(b->engine);
                    b->session_4way = 1u;
                    b->passthroughs++;
                    snprintf(b->last_event, sizeof(b->last_event),
                             "ESC_BRIDGE_PASSTHROUGH count=%u", (unsigned)count);
                } else {
                    /* Ненулевой payload (mode/argument) не поддерживаем:
                     * отвечаем count=0 и остаёмся в ожидании MSP. */
                    (void)msp_reply_passthrough(b, 0u);
                    bridge_set_event(b, "ESC_BRIDGE_PASSTHROUGH_REJECTED");
                }
            }
        }
        b->msp_len = 0u;
        if (b->session_4way)
            break; /* остаток чанка пойдёт в 4-way движок */
    }
    return i;
}

static size_t bridge_recv_cb(void *user, const uint8_t *data, size_t len) {
    app_esc_bridge *b = (app_esc_bridge *)user;
    if (!b || !data || len == 0u)
        return 0u;
    size_t off = 0u;
    while (off < len) {
        if (!b->session_4way) {
            const size_t acc = bridge_consume_msp(b, data + off, len - off);
            if (acc == 0u)
                break;
            off += acc;
            continue;
        }
        if (!b->engine)
            break;
        const size_t acc = esc_engine_rx(b->engine, data + off, len - off);
        off += acc;
        if (esc_engine_take_exit(b->engine)) {
            b->interface_exits++;
            b->session_4way = 0u;
            b->msp_len = 0u;
            bridge_set_event(b, "ESC_BRIDGE_INTERFACE_EXIT");
            bridge_flush_engine_to_sess(b);
        }
        if (acc == 0u)
            break; /* backpressure движка/выход */
    }
    b->rx_bytes += (uint32_t)off;
    return off;
}

static size_t bridge_poll_cb(void *user, uint8_t *out, size_t cap) {
    app_esc_bridge *b = (app_esc_bridge *)user;
    if (!b || !out || cap == 0u)
        return 0u;
    size_t n = 0u;
    if (b->sess_tx_len > 0u) {
        const size_t take = b->sess_tx_len < cap ? b->sess_tx_len : cap;
        memcpy(out, b->sess_tx, take);
        if (take < b->sess_tx_len)
            memmove(b->sess_tx, b->sess_tx + take, b->sess_tx_len - take);
        b->sess_tx_len -= take;
        n += take;
    }
    if (b->engine && n < cap) {
        for (;;) {
            const size_t got = esc_engine_poll(b->engine, out + n, cap - n);
            if (got == 0u)
                break;
            n += got;
            if (n >= cap)
                break;
        }
    }
    if (n > 0u)
        b->tx_bytes += (uint32_t)n;
    return n;
}

static void bridge_connect_cb(void *user) {
    app_esc_bridge *b = (app_esc_bridge *)user;
    if (b)
        bridge_reset_session(b);
}

static void bridge_disconnect_cb(void *user) {
    app_esc_bridge *b = (app_esc_bridge *)user;
    if (b)
        bridge_reset_session(b);
}

static void bridge_close(app_esc_bridge *b) {
    if (!b)
        return;
    if (b->io) {
        fc_bridge_io_destroy(b->io);
        b->io = NULL;
    }
    if (b->transport) {
        fc_transport_destroy(b->transport);
        b->transport = NULL;
    }
    b->client_connected = 0u;
    b->session_4way = 0u;
}
#endif /* !__EMSCRIPTEN__ */

app_esc_bridge *app_esc_bridge_create(uint16_t port) {
    app_esc_bridge *b = (app_esc_bridge *)malloc(sizeof(*b));
    if (!b)
        return NULL;
    memset(b, 0, sizeof(*b));
    b->configured_port = port;
#ifdef __EMSCRIPTEN__
    b->state = APP_ESC_BRIDGE_UNAVAILABLE;
#else
    b->state = APP_ESC_BRIDGE_STOPPED;
#endif
    b->error = APP_ESC_BRIDGE_ERR_NONE;
    return b;
}

void app_esc_bridge_destroy(app_esc_bridge *b) {
    if (!b)
        return;
#ifndef __EMSCRIPTEN__
    if (b->io || b->transport) {
        bridge_reset_session(b);
        bridge_close(b);
    }
#endif
    free(b);
}

int app_esc_bridge_available(const app_esc_bridge *b) {
    (void)b;
#ifdef __EMSCRIPTEN__
    return 0;
#else
    return 1;
#endif
}

int app_esc_bridge_is_running(const app_esc_bridge *b) {
#ifdef __EMSCRIPTEN__
    (void)b;
    return 0;
#else
    return (b && b->io && b->state == APP_ESC_BRIDGE_RUNNING) ? 1 : 0;
#endif
}

int app_esc_bridge_start(app_esc_bridge *b, esc_4way_engine *engine, uint16_t *out_port) {
    if (out_port)
        *out_port = 0u;
    if (!b)
        return -1;
#ifdef __EMSCRIPTEN__
    (void)engine;
    b->state = APP_ESC_BRIDGE_ERROR;
    b->error = APP_ESC_BRIDGE_ERR_UNAVAILABLE;
    b->errors++;
    bridge_set_detail(b, "unavailable on wasm");
    bridge_set_event(b, "ESC_BRIDGE_UNAVAILABLE");
    return -3;
#else
    char err[128];
    uint16_t bound = 0u;
    if (b->io || b->state == APP_ESC_BRIDGE_RUNNING)
        return -2;
    if (!engine) {
        b->state = APP_ESC_BRIDGE_ERROR;
        b->error = APP_ESC_BRIDGE_ERR_START;
        b->errors++;
        bridge_set_detail(b, "esc engine is NULL");
        bridge_set_event(b, "ESC_BRIDGE_ERROR");
        return -3;
    }
    err[0] = '\0';
    fc_transport *t =
        fc_transport_tcp_server(APP_ESC_BRIDGE_HOST, b->configured_port, &bound, err, sizeof(err));
    if (!t) {
        b->state = APP_ESC_BRIDGE_ERROR;
        b->error =
            (strstr(err, "bind") != NULL) ? APP_ESC_BRIDGE_ERR_PORT_BUSY : APP_ESC_BRIDGE_ERR_START;
        b->errors++;
        b->bound_port = 0u;
        bridge_set_detail(b, err[0] ? err : "transport error");
        bridge_set_event(b, "ESC_BRIDGE_ERROR");
        return -3;
    }
    b->engine = engine;
    bridge_reset_session(b);
    fc_bridge_io *io = fc_bridge_io_create_cb(t, b, bridge_recv_cb, bridge_poll_cb,
                                              bridge_connect_cb, bridge_disconnect_cb);
    if (!io) {
        fc_transport_destroy(t);
        b->state = APP_ESC_BRIDGE_ERROR;
        b->error = APP_ESC_BRIDGE_ERR_START;
        b->errors++;
        bridge_set_detail(b, "out of memory");
        bridge_set_event(b, "ESC_BRIDGE_ERROR");
        return -3;
    }
    b->transport = t;
    b->io = io;
    b->bound_port = bound ? bound : b->configured_port;
    b->state = APP_ESC_BRIDGE_RUNNING;
    b->error = APP_ESC_BRIDGE_ERR_NONE;
    b->client_connected = 0u;
    b->session_4way = 0u;
    b->starts++;
    bridge_set_detail(b, "");
    bridge_set_event(b, "ESC_BRIDGE_START");
    if (out_port)
        *out_port = b->bound_port;
    return 0;
#endif
}

int app_esc_bridge_stop(app_esc_bridge *b) {
    if (!b)
        return -1;
#ifdef __EMSCRIPTEN__
    return -1;
#else
    if (!b->io && !b->transport)
        return -1;
    bridge_reset_session(b);
    bridge_close(b);
    b->bound_port = 0u;
    b->state = APP_ESC_BRIDGE_STOPPED;
    b->error = APP_ESC_BRIDGE_ERR_NONE;
    b->stops++;
    bridge_set_detail(b, "");
    bridge_set_event(b, "ESC_BRIDGE_STOP");
    return 0;
#endif
}

int app_esc_bridge_service(app_esc_bridge *b) {
#ifdef __EMSCRIPTEN__
    (void)b;
    return 0;
#else
    if (!b || !b->io)
        return 0;
    const int ev = fc_bridge_io_service(b->io, 0);
    int out = 0;
    if ((ev & FC_IO_EV_CONNECTED) != 0) {
        b->clients++;
        b->client_connected = 1u;
        bridge_set_event(b, "ESC_BRIDGE_CLIENT connected=1");
        out |= APP_ESC_BRIDGE_EV_CONNECTED;
    }
    if ((ev & FC_IO_EV_DISCONNECTED) != 0) {
        b->client_connected = 0u;
        b->session_4way = 0u;
        bridge_set_event(b, "ESC_BRIDGE_CLIENT connected=0");
        out |= APP_ESC_BRIDGE_EV_DISCONNECTED;
    }
    if ((ev & FC_IO_EV_DATA) != 0)
        out |= APP_ESC_BRIDGE_EV_DATA;
    if ((ev & FC_IO_EV_ERROR) != 0) {
        b->client_connected = 0u;
        bridge_close(b);
        b->bound_port = 0u;
        b->state = APP_ESC_BRIDGE_ERROR;
        b->error = APP_ESC_BRIDGE_ERR_TRANSPORT;
        b->errors++;
        bridge_set_detail(b, "transport error");
        bridge_set_event(b, "ESC_BRIDGE_ERROR");
        out |= APP_ESC_BRIDGE_EV_ERROR;
    }
    return out;
#endif
}

void app_esc_bridge_get_info(const app_esc_bridge *b, app_esc_bridge_info *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!b)
        return;
    out->state = (uint8_t)b->state;
#ifdef __EMSCRIPTEN__
    out->available = 0u;
#else
    out->available = 1u;
#endif
    out->running = app_esc_bridge_is_running(b) ? 1u : 0u;
    out->error = (uint8_t)b->error;
    out->client_connected = b->client_connected;
    out->session_4way = b->session_4way;
    out->configured_port = b->configured_port;
    out->bound_port = b->bound_port;
    out->starts = b->starts;
    out->stops = b->stops;
    out->errors = b->errors;
    out->clients = b->clients;
    out->msp_frames = b->msp_frames;
    out->passthroughs = b->passthroughs;
    out->interface_exits = b->interface_exits;
    if (b->engine) {
        out->frames_4way = b->engine->frames_ok;
        out->crc_errors = b->engine->frames_crc_errors;
    }
    out->rx_bytes = b->rx_bytes;
    out->tx_bytes = b->tx_bytes;
    snprintf(out->last_event, sizeof(out->last_event), "%s", b->last_event);
    snprintf(out->detail, sizeof(out->detail), "%s", b->detail);
}

const char *app_esc_bridge_state_name(app_esc_bridge_state s) {
    switch (s) {
    case APP_ESC_BRIDGE_UNAVAILABLE:
        return "unavailable";
    case APP_ESC_BRIDGE_STOPPED:
        return "stopped";
    case APP_ESC_BRIDGE_RUNNING:
        return "running";
    case APP_ESC_BRIDGE_ERROR:
        return "error";
    default:
        return "unknown";
    }
}

const char *app_esc_bridge_error_name(app_esc_bridge_err e) {
    switch (e) {
    case APP_ESC_BRIDGE_ERR_NONE:
        return "none";
    case APP_ESC_BRIDGE_ERR_UNAVAILABLE:
        return "unavailable";
    case APP_ESC_BRIDGE_ERR_ALREADY:
        return "already_running";
    case APP_ESC_BRIDGE_ERR_PORT_BUSY:
        return "port_busy";
    case APP_ESC_BRIDGE_ERR_START:
        return "start_failed";
    case APP_ESC_BRIDGE_ERR_TRANSPORT:
        return "transport_error";
    default:
        return "unknown";
    }
}

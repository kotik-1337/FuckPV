/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_app_bf_bridge.c — T-102: unit/e2e-тест горячего TCP/MSP-моста
 * Betaflight Configurator к живому fc_ctx приложения.
 *
 * Betaflight (ADR-045): реальный loopback TCP + MSP API/VARIANT, частичные
 * кадры, disconnect/reconnect, сброс VCP (on_fc_reset), stop/start,
 * «порт занят» и повторный запуск после освобождения порта, destroy при
 * активном мосте.
 */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_bf_bridge.h"

#include "mt_api/fc_sitl.h"
#include "mt_api/core_physics.h"
#include "fc_sitl_ext.h"
#include "mt_default_desc.h"
#include "mt_sim_fc.h"

#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET test_sock_t;
typedef int test_socklen_t;
#define TEST_SOCK_INVALID INVALID_SOCKET
static void test_sock_close(test_sock_t s) {
    closesocket(s);
}
static int test_sock_wouldblock(void) {
    const int e = WSAGetLastError();
    return (e == WSAEWOULDBLOCK || e == WSAEINTR) ? 1 : 0;
}
static int test_sock_init(void) {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0 ? 0 : -1;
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
typedef int test_sock_t;
typedef socklen_t test_socklen_t;
#define TEST_SOCK_INVALID (-1)
static void test_sock_close(test_sock_t s) {
    close(s);
}
static int test_sock_wouldblock(void) {
    return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? 1 : 0;
}
static int test_sock_init(void) {
    return 0;
}
#endif

#include <stdio.h>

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

typedef struct {
    cp_desc desc;
    cp_world *world;
    fc_ctx *fc;
    fc_config fcfg;
    fc_rc_input rc;
    fc_sensors fs;
    fc_outputs fout;
    uint8_t have_out;
    uint64_t tick;
} test_env;

static int env_init(test_env *e) {
    memset(e, 0, sizeof(*e));
    mt_default_desc(&e->desc);
    e->world = cp_create(&e->desc, NULL);
    if (!e->world)
        return -1;
    cp_reset(e->world, &e->desc, e->desc.master_seed);
    mt_sim_fc_default_config(&e->desc, e->desc.master_seed, &e->fcfg);
    e->fcfg.msp.enabled = 1u;
    e->fcfg.msp.tx_ring = 32768u;
    e->fc = fc_create(&e->fcfg, NULL);
    if (!e->fc) {
        cp_destroy(e->world);
        e->world = NULL;
        return -1;
    }
    for (int i = 0; i < 16; i++)
        e->rc.rc_us[i] = 1500u;
    e->rc.rc_us[2] = 1000u;
    e->rc.rc_us[4] = 1000u;
    e->rc.channel_count = 16u;
    fc_set_rc(e->fc, &e->rc);
    return 0;
}

static void env_free(test_env *e) {
    if (e->fc)
        fc_destroy(e->fc);
    if (e->world)
        cp_destroy(e->world);
    e->fc = NULL;
    e->world = NULL;
}

#ifdef __EMSCRIPTEN__
#define TEST_YIELD() emscripten_sleep(0)
#else
#define TEST_YIELD() ((void)0)
#endif

static void env_step(test_env *e, uint32_t ticks, app_bf_bridge *b, int *events) {
    for (uint32_t i = 0; i < ticks; i++) {
        fc_set_rc(e->fc, &e->rc);
        cp_esc_input in;
        memset(&in, 0, sizeof(in));
        if (e->have_out) {
            for (int k = 0; k < 4; k++)
                in.dshot[k] = e->fout.dshot[k];
            in.dshot_valid = 0x0Fu;
        }
        cp_state st;
        cp_step(e->world, &in, &st);
        mt_sim_fc_fill_sensors(&st, e->tick, &e->fs);
        fc_step(e->fc, &e->fs, &e->fout);
        e->have_out = 1u;
        e->tick++;
        if (b && events && (e->tick % 16u) == 0u)
            *events |= app_bf_bridge_service(b, e->fc);
    }
    TEST_YIELD();
}

static test_sock_t client_open(uint16_t port) {
    test_sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == TEST_SOCK_INVALID)
        return s;
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, (test_socklen_t)sizeof(a)) != 0) {
        test_sock_close(s);
        return TEST_SOCK_INVALID;
    }
    {
        const int one = 1;
#ifdef _WIN32
        (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
                         (const char *)&one, (test_socklen_t)sizeof(one));
#else
        (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY,
                         (const void *)&one, (test_socklen_t)sizeof(one));
#endif
    }
#ifdef _WIN32
    u_long mode = 1;
    (void)ioctlsocket(s, FIONBIO, &mode);
#else
    const int fl = fcntl(s, F_GETFL, 0);
    if (fl >= 0)
        (void)fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif
    return s;
}

static size_t msp_v1_request(uint8_t cmd, uint8_t *out) {
    out[0] = '$';
    out[1] = 'M';
    out[2] = '<';
    out[3] = 0u;
    out[4] = cmd;
    out[5] = (uint8_t)(0u ^ cmd);
    return 6u;
}

/* Ищет MSP v1 ответ ($M>) в буфере; возвращает 1 при валидном кадре. */
static int msp_find_reply(const uint8_t *buf, size_t len, uint8_t *cmd, uint8_t *payload,
                          size_t *plen) {
    for (size_t i = 0; i + 6u <= len; i++) {
        if (buf[i] == '$' && buf[i + 1] == 'M' && buf[i + 2] == '>') {
            const size_t n = buf[i + 3];
            if (i + 6u + n > len)
                return 0;
            uint8_t crc = 0u;
            for (size_t k = i + 3; k < i + 5u + n; k++)
                crc ^= buf[k];
            if (crc != buf[i + 5u + n])
                continue;
            if (cmd)
                *cmd = buf[i + 4];
            if (plen)
                *plen = n;
            if (payload)
                memcpy(payload, buf + i + 5u, n);
            return 1;
        }
    }
    return 0;
}

static int send_all(test_env *e, app_bf_bridge *b, int *events, test_sock_t s, const uint8_t *data,
                    size_t len) {
    size_t off = 0u;
    for (int guard = 0; guard < 20000 && off < len; guard++) {
        const int n = send(s, (const char *)(data + off), (int)(len - off), 0);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && test_sock_wouldblock()) {
            env_step(e, 16u, b, events);
            continue;
        }
        return -1;
    }
    return off == len ? 0 : -1;
}

static int read_reply(test_env *e, app_bf_bridge *b, int *events, test_sock_t s, uint8_t want_cmd,
                      uint8_t *payload, size_t *plen) {
    uint8_t buf[2048];
    size_t kept = 0u;
    *plen = 0u;
    for (int round = 0; round < 400; round++) {
        env_step(e, 16u, b, events);
        for (;;) {
            if (kept >= sizeof(buf))
                break;
            const int n = recv(s, (char *)(buf + kept), (int)(sizeof(buf) - kept), 0);
            if (n > 0) {
                kept += (size_t)n;
                continue;
            }
            if (n < 0 && test_sock_wouldblock())
                break;
            break;
        }
        uint8_t got_cmd = 0u;
        if (msp_find_reply(buf, kept, &got_cmd, payload, plen) && got_cmd == want_cmd)
            return 1;
    }
    return 0;
}

static int pump_for_event(test_env *e, app_bf_bridge *b, int *events, int wanted) {
    for (int i = 0; i < 600; i++) {
        env_step(e, 16u, b, events);
        if (*events & wanted)
            return 1;
    }
    return 0;
}

static void test_betaflight_bridge(void) {
    printf("-- app_bf_bridge: loopback TCP/MSP, reconnect/reset, stop/start, busy port --\n");
    CHECK(test_sock_init() == 0, "sockets init");
    test_env env;
    CHECK(env_init(&env) == 0, "fc env init");
    if (!env.fc || !env.world)
        return;

    app_bf_bridge *b = app_bf_bridge_create(0u);
    CHECK(b != NULL, "bridge create");
    if (!b) {
        env_free(&env);
        return;
    }
    app_bf_bridge_info info;
    app_bf_bridge_get_info(b, &info);
    CHECK(info.available == 1 && info.running == 0 && info.state == APP_BF_BRIDGE_STOPPED,
          "bridge created stopped/available");
    CHECK(!app_bf_bridge_is_running(b), "not running before start");

    uint16_t port = 0u;
    CHECK(app_bf_bridge_start(b, env.fc, &port) == 0, "start ok");
    CHECK(port != 0u, "ephemeral port bound");
    CHECK(app_bf_bridge_is_running(b), "running after start");
    app_bf_bridge_get_info(b, &info);
    CHECK(info.state == APP_BF_BRIDGE_RUNNING && info.bound_port == port && info.starts == 1,
          "info running/port/starts");
    {
        uint16_t port_again = 123u;
        CHECK(app_bf_bridge_start(b, env.fc, &port_again) == -2, "second start -> already running");
        CHECK(port_again == 0u, "already-running start zeroes out_port");
    }
    CHECK(app_bf_bridge_is_running(b), "still running after already");
    env_step(&env, 400u, b, NULL);

    int events = 0;
    test_sock_t c = client_open(port);
    CHECK(c != TEST_SOCK_INVALID, "client connects");
    CHECK(pump_for_event(&env, b, &events, APP_BF_BRIDGE_EV_CONNECTED), "server accepts client");
    app_bf_bridge_get_info(b, &info);
    CHECK(info.clients == 1u && info.client_connected == 1u, "client counted/connected");

    /* T-147: ответ моста через фоновый fc_msp_service без тика симмуляции. */
    {
        uint8_t breq[8];
        uint8_t bpayload[256];
        size_t bplen = 0u;
        const size_t brlen = msp_v1_request(1u, breq);
        int bg_ok = 0;
        uint8_t bg_buf[1024];
        size_t bg_kept = 0u;
        CHECK(send_all(&env, b, &events, c, breq, brlen) == 0, "bg: send API");
        for (int round = 0; round < 200 && !bg_ok; round++) {
            (void)fc_msp_service(env.fc);
            (void)app_bf_bridge_service(b, env.fc);
            while (bg_kept < sizeof(bg_buf)) {
                const int n =
                    recv(c, (char*)(bg_buf + bg_kept), (int)(sizeof(bg_buf) - bg_kept), 0);
                if (n > 0) {
                    bg_kept += (size_t)n;
                    continue;
                }
                break;
            }
            uint8_t got_cmd = 0u;
            if (msp_find_reply(bg_buf, bg_kept, &got_cmd, bpayload, &bplen) && got_cmd == 1u)
                bg_ok = (bplen == 3u && bpayload[1] == FC_SITL_API_MAJOR);
        }
        CHECK(bg_ok, "bg: reply via fc_msp_service without env_step");
    }

    uint8_t req[8];
    uint8_t payload[256];
    size_t plen = 0u;
    size_t rlen = msp_v1_request(1u, req);
    CHECK(send_all(&env, b, &events, c, req, rlen) == 0, "send MSP_API_VERSION");
    CHECK(read_reply(&env, b, &events, c, 1u, payload, &plen), "MSP_API_VERSION reply");
    CHECK(plen == 3u && payload[0] == 0u && payload[1] == FC_SITL_API_MAJOR &&
              payload[2] == FC_SITL_API_MINOR,
          "API 1.46 payload");
    rlen = msp_v1_request(2u, req);
    CHECK(send_all(&env, b, &events, c, req, rlen) == 0, "send MSP_FC_VARIANT");
    CHECK(read_reply(&env, b, &events, c, 2u, payload, &plen), "MSP_FC_VARIANT reply");
    CHECK(plen == 4u && memcmp(payload, "BTFL", 4) == 0, "variant BTFL");

    /* Частичный кадр: первые 3 байта, пауза, остаток. */
    rlen = msp_v1_request(1u, req);
    CHECK(send_all(&env, b, &events, c, req, 3u) == 0, "send partial MSP header");
    env_step(&env, 64u, b, &events);
    CHECK(send_all(&env, b, &events, c, req + 3u, rlen - 3u) == 0, "send MSP tail");
    CHECK(read_reply(&env, b, &events, c, 1u, payload, &plen), "reply after partial frame");
    CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "partial frame API ok");

    /* disconnect / reconnect */
    test_sock_close(c);
    events = 0;
    CHECK(pump_for_event(&env, b, &events, APP_BF_BRIDGE_EV_DISCONNECTED), "disconnect detected");
    app_bf_bridge_get_info(b, &info);
    CHECK(info.client_connected == 0u, "client_connected cleared");
    c = client_open(port);
    CHECK(c != TEST_SOCK_INVALID, "client reconnects");
    events = 0;
    CHECK(pump_for_event(&env, b, &events, APP_BF_BRIDGE_EV_CONNECTED), "reconnect accepted");
    app_bf_bridge_get_info(b, &info);
    CHECK(info.clients == 2u, "second client counted");

    /* Сброс VCP/очередей (reboot по CLI save/MSP) не ломает мост. */
    rlen = msp_v1_request(1u, req);
    CHECK(send_all(&env, b, &events, c, req, 3u) == 0, "send partial before fc reset");
    env_step(&env, 64u, b, &events); /* частичные байты дошли до парсера FC */
    app_bf_bridge_on_fc_reset(b, env.fc);
    rlen = msp_v1_request(1u, req);
    CHECK(send_all(&env, b, &events, c, req, rlen) == 0, "send MSP after fc reset");
    CHECK(read_reply(&env, b, &events, c, 1u, payload, &plen), "reply after fc reset");
    CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "API after fc reset");
    test_sock_close(c);
    env_step(&env, 160u, b, &events);

    CHECK(app_bf_bridge_stop(b, env.fc) == 0, "stop ok");
    CHECK(!app_bf_bridge_is_running(b), "not running after stop");
    app_bf_bridge_get_info(b, &info);
    CHECK(info.state == APP_BF_BRIDGE_STOPPED && info.stops == 1u && info.bound_port == 0u,
          "info stopped/stops/bound_port=0");
    CHECK(app_bf_bridge_stop(b, env.fc) == -1, "second stop -> -1");
    app_bf_bridge_destroy(b);

    /* Порт занят + повторный запуск после освобождения. */
    app_bf_bridge *a = app_bf_bridge_create(0u);
    uint16_t busy_port = 0u;
    CHECK(a != NULL && app_bf_bridge_start(a, env.fc, &busy_port) == 0, "bridge A start");
    app_bf_bridge *b2 = app_bf_bridge_create(busy_port);
    uint16_t p2 = 0u;
    CHECK(app_bf_bridge_start(b2, env.fc, &p2) == -3, "busy port -> start error");
    app_bf_bridge_get_info(b2, &info);
    CHECK(info.state == APP_BF_BRIDGE_ERROR && info.error == APP_BF_BRIDGE_ERR_PORT_BUSY &&
              info.errors == 1u && strstr(info.detail, "bind") != NULL,
          "busy port info (port_busy)");
    CHECK(app_bf_bridge_stop(a, env.fc) == 0, "bridge A stop frees port");
    CHECK(app_bf_bridge_start(b2, env.fc, &p2) == 0 && p2 == busy_port,
          "bridge B restarts on freed port");
    CHECK(app_bf_bridge_stop(b2, env.fc) == 0, "bridge B stop");
    app_bf_bridge_destroy(a);
    app_bf_bridge_destroy(b2);

    /* destroy при активном мосте закрывает порт и не падает. */
    app_bf_bridge *c1 = app_bf_bridge_create(0u);
    uint16_t p3 = 0u;
    CHECK(c1 != NULL && app_bf_bridge_start(c1, env.fc, &p3) == 0, "bridge C start");
    app_bf_bridge_destroy(c1);
    app_bf_bridge *c2 = app_bf_bridge_create(p3);
    uint16_t p4 = 0u;
    CHECK(app_bf_bridge_start(c2, env.fc, &p4) == 0 && p4 == p3,
          "port freed by destroy while running");
    app_bf_bridge_destroy(c2);

    env_free(&env);
}

/* ---- T-183: WebSocket (RFC6455) поверх TCP-порта моста ------------------ */

typedef struct {
    test_sock_t s;
    uint8_t buf[16384];
    size_t len;
    uint8_t msp[8192];
    size_t msp_len;
} ws_client;

typedef struct {
    uint8_t opcode;
    int fin;
    int masked;
    uint8_t payload[16384];
    size_t plen;
} ws_frame;

static int count_substr(const char *hay, const char *needle) {
    const size_t nl = strlen(needle);
    if (nl == 0u)
        return 0;
    int n = 0;
    for (const char *p = hay; (p = strstr(p, needle)) != NULL; p += nl)
        n++;
    return n;
}

static int ws_app(char *out, size_t cap, int pos, const char *s) {
    const size_t l = strlen(s);
    if (pos < 0 || (size_t)pos + l >= cap)
        return -1;
    memcpy(out + pos, s, l);
    out[pos + (int)l] = '\0';
    return pos + (int)l;
}

static int ws_make_request(char *out, size_t cap, const char *path, const char *key,
                           int with_upgrade, int with_conn, const char *version,
                           const char *extra) {
    if (cap == 0u)
        return -1;
    out[0] = '\0';
    int pos = 0;
    pos = ws_app(out, cap, pos, "GET ");
    pos = ws_app(out, cap, pos, path);
    pos = ws_app(out, cap, pos, " HTTP/1.1\r\nHost: 127.0.0.1\r\n");
    if (pos < 0)
        return -1;
    if (with_upgrade)
        pos = ws_app(out, cap, pos, "Upgrade: websocket\r\n");
    if (with_conn)
        pos = ws_app(out, cap, pos, "Connection: keep-alive, Upgrade\r\n");
    if (key) {
        pos = ws_app(out, cap, pos, "Sec-WebSocket-Key: ");
        pos = ws_app(out, cap, pos, key);
        pos = ws_app(out, cap, pos, "\r\n");
    }
    if (version) {
        pos = ws_app(out, cap, pos, "Sec-WebSocket-Version: ");
        pos = ws_app(out, cap, pos, version);
        pos = ws_app(out, cap, pos, "\r\n");
    }
    if (extra)
        pos = ws_app(out, cap, pos, extra);
    pos = ws_app(out, cap, pos, "\r\n");
    return pos;
}

static int ws_make_frame(uint8_t *out, size_t cap, int fin, uint8_t opcode, int masked,
                         const uint8_t *payload, size_t len, const uint8_t *mask) {
    static const uint8_t default_mask[4] = {0x37u, 0xFAu, 0x21u, 0x3Du};
    const uint8_t *m = masked ? (mask ? mask : default_mask) : NULL;
    size_t h = 0u;
    if (cap < 14u)
        return -1;
    out[h++] = (uint8_t)((fin ? 0x80u : 0u) | (opcode & 0x0Fu));
    const uint8_t mb = masked ? 0x80u : 0u;
    if (len <= 125u) {
        out[h++] = (uint8_t)(mb | len);
    } else if (len <= 65535u) {
        out[h++] = (uint8_t)(mb | 126u);
        out[h++] = (uint8_t)((len >> 8) & 0xFFu);
        out[h++] = (uint8_t)(len & 0xFFu);
    } else {
        out[h++] = (uint8_t)(mb | 127u);
        const uint64_t l64 = (uint64_t)len;
        for (int i = 0; i < 8; i++)
            out[h++] = (uint8_t)((l64 >> (56 - 8 * i)) & 0xFFu);
    }
    if (masked) {
        memcpy(out + h, m, 4u);
        h += 4u;
    }
    if (h + len > cap)
        return -1;
    for (size_t k = 0u; k < len; k++)
        out[h + k] = masked ? (uint8_t)(payload[k] ^ m[k & 3u]) : payload[k];
    return (int)(h + len);
}

static int ws_pump_socket(ws_client *c, test_env *e, app_bf_bridge *b, int *events) {
    int got = 0;
    for (;;) {
        if (c->len >= sizeof(c->buf))
            break;
        const int n = recv(c->s, (char *)(c->buf + c->len), (int)(sizeof(c->buf) - c->len), 0);
        if (n > 0) {
            c->len += (size_t)n;
            got = 1;
            continue;
        }
        if (n == 0)
            return got ? 1 : -2;
        if (test_sock_wouldblock())
            break;
        return got ? 1 : -1;
    }
    if (!got)
        env_step(e, 16u, b, events);
    return got;
}

static int ws_parse_frame(ws_client *c, ws_frame *f) {
    if (c->len < 2u)
        return 0;
    const size_t b0len = c->buf[1] & 0x7Fu;
    size_t hl = 2u;
    uint64_t plen = b0len;
    if (b0len == 126u) {
        if (c->len < 4u)
            return 0;
        plen = ((uint64_t)c->buf[2] << 8) | (uint64_t)c->buf[3];
        hl = 4u;
    } else if (b0len == 127u) {
        if (c->len < 10u)
            return 0;
        plen = 0u;
        for (int k = 0; k < 8; k++)
            plen = (plen << 8) | (uint64_t)c->buf[2 + k];
        hl = 10u;
    }
    const int masked = (c->buf[1] & 0x80u) != 0u;
    const size_t extra = masked ? 4u : 0u;
    if (plen > sizeof(f->payload))
        return -1;
    if (c->len < hl + extra + (size_t)plen)
        return 0;
    f->opcode = (uint8_t)(c->buf[0] & 0x0Fu);
    f->fin = (c->buf[0] & 0x80u) != 0u;
    f->masked = masked;
    f->plen = (size_t)plen;
    if (plen > 0u)
        memcpy(f->payload, c->buf + hl + extra, (size_t)plen);
    const size_t total = hl + extra + (size_t)plen;
    if (total < c->len)
        memmove(c->buf, c->buf + total, c->len - total);
    c->len -= total;
    return 1;
}

static int ws_read_http(ws_client *c, test_env *e, app_bf_bridge *b, int *events, char *out,
                        size_t cap) {
    for (int r = 0; r < 600; r++) {
        for (size_t i = 0u; i + 4u <= c->len; i++) {
            if (memcmp(c->buf + i, "\r\n\r\n", 4u) == 0) {
                const size_t total = i + 4u;
                size_t n = total < cap - 1u ? total : cap - 1u;
                memcpy(out, c->buf, n);
                out[n] = '\0';
                if (total < c->len)
                    memmove(c->buf, c->buf + total, c->len - total);
                c->len -= total;
                return (int)total;
            }
        }
        const int w = ws_pump_socket(c, e, b, events);
        if (w < 0)
            return -1;
    }
    return 0;
}

static int ws_wait_frame(ws_client *c, test_env *e, app_bf_bridge *b, int *events, ws_frame *f) {
    for (int r = 0; r < 600; r++) {
        const int p = ws_parse_frame(c, f);
        if (p != 0)
            return p;
        const int w = ws_pump_socket(c, e, b, events);
        if (w < 0)
            return -1;
    }
    return 0;
}

static int ws_send_bytes(test_env *e, app_bf_bridge *b, int *events, ws_client *c,
                         const uint8_t *data, size_t len) {
    return send_all(e, b, events, c->s, data, len);
}

static int ws_handshake_capture(test_env *e, app_bf_bridge *b, int *events, uint16_t port,
                                ws_client *c, const char *path, int split, const char *extra,
                                char *resp_out, size_t resp_cap) {
    static const char key[] = "dGhlIHNhbXBsZSBub25jZQ==";
    if (resp_out && resp_cap > 0u)
        resp_out[0] = '\0';
    memset(c, 0, sizeof(*c));
    c->s = client_open(port);
    if (c->s == TEST_SOCK_INVALID)
        return 0;
    int ev = 0;
    if (!pump_for_event(e, b, &ev, APP_BF_BRIDGE_EV_CONNECTED)) {
        test_sock_close(c->s);
        c->s = TEST_SOCK_INVALID;
        return 0;
    }
    if (events)
        *events |= ev;
    char req[1024];
    const int rlen = ws_make_request(req, sizeof(req), path, key, 1, 1, "13", extra);
    if (rlen <= 0) {
        test_sock_close(c->s);
        c->s = TEST_SOCK_INVALID;
        return 0;
    }
    if (split) {
        if (ws_send_bytes(e, b, events, c, (const uint8_t *)req, 11u) != 0) {
            test_sock_close(c->s);
            c->s = TEST_SOCK_INVALID;
            return 0;
        }
        env_step(e, 32u, b, events);
        if (ws_send_bytes(e, b, events, c, (const uint8_t *)(req + 11), (size_t)(rlen - 11)) != 0) {
            test_sock_close(c->s);
            c->s = TEST_SOCK_INVALID;
            return 0;
        }
    } else if (ws_send_bytes(e, b, events, c, (const uint8_t *)req, (size_t)rlen) != 0) {
        test_sock_close(c->s);
        c->s = TEST_SOCK_INVALID;
        return 0;
    }
    char resp[512];
    const int n = ws_read_http(c, e, b, events, resp, sizeof(resp));
    if (resp_out && resp_cap > 0u && n > 0)
        snprintf(resp_out, resp_cap, "%s", resp);
    if (n <= 0)
        return 0;
    return strstr(resp, "HTTP/1.1 101 Switching Protocols") != NULL &&
           strstr(resp, "Upgrade: websocket") != NULL &&
           strstr(resp, "Connection: Upgrade") != NULL &&
           strstr(resp, "Sec-WebSocket-Accept: s3pPLMBiTxaQ9kYGzzhZRbK+xOo=") != NULL;
}

static int ws_handshake(test_env *e, app_bf_bridge *b, int *events, uint16_t port, ws_client *c,
                        const char *path, int split) {
    return ws_handshake_capture(e, b, events, port, c, path, split, NULL, NULL, 0u);
}

static int ws_expect_eof(ws_client *c, test_env *e, app_bf_bridge *b, int *events) {
    uint8_t tmp[512];
    for (int r = 0; r < 600; r++) {
        const int n = recv(c->s, (char *)tmp, (int)sizeof(tmp), 0);
        if (n == 0)
            return 1;
        if (n > 0)
            continue;
        if (!test_sock_wouldblock())
            return 1;
        env_step(e, 16u, b, events);
    }
    return 0;
}

static void ws_close_client(ws_client *c, test_env *e, app_bf_bridge *b, int *events) {
    if (c->s != TEST_SOCK_INVALID)
        test_sock_close(c->s);
    c->s = TEST_SOCK_INVALID;
    c->len = 0u;
    env_step(e, 32u, b, events);
}

static int ws_conn_send_msp(test_env *e, app_bf_bridge *b, int *events, ws_client *c,
                            const uint8_t *frame, size_t flen) {
    return ws_send_bytes(e, b, events, c, frame, flen) == 0 ? 1 : 0;
}

/* Извлекает из потока MSP v1 ответ want_cmd (валидный CRC); удаляет
 * разобранные кадры из начала буфера. 1 — найден, 0 — нужны ещё байты. */
static int ws_msp_take(uint8_t *stream, size_t *slen, uint8_t want_cmd, uint8_t *payload,
                       size_t *plen) {
    size_t pos = 0u;
    for (;;) {
        while (pos < *slen) {
            if (stream[pos] == '$') {
                if (pos + 1u >= *slen || stream[pos + 1u] == 'M')
                    break;
            }
            pos++;
        }
        if (pos >= *slen) {
            *slen = 0u;
            return 0;
        }
        if (pos + 2u > *slen) {
            if (pos > 0u) {
                memmove(stream, stream + pos, *slen - pos);
                *slen -= pos;
            }
            return 0;
        }
        if (stream[pos + 1u] != 'M') {
            pos++;
            continue;
        }
        if (pos + 6u > *slen) {
            if (pos > 0u) {
                memmove(stream, stream + pos, *slen - pos);
                *slen -= pos;
            }
            return 0;
        }
        const uint8_t typ = stream[pos + 2u];
        if (typ != 0x3Eu && typ != 0x21u) {
            pos++;
            continue;
        }
        const size_t n = stream[pos + 3u];
        const size_t flen = 6u + n;
        if (pos + flen > *slen) {
            if (pos > 0u) {
                memmove(stream, stream + pos, *slen - pos);
                *slen -= pos;
            }
            return 0;
        }
        uint8_t crc = 0u;
        for (size_t k = pos + 3u; k < pos + 5u + n; k++)
            crc ^= stream[k];
        if (crc != stream[pos + 5u + n]) {
            pos++;
            continue;
        }
        const uint8_t cmd = stream[pos + 4u];
        if (plen)
            *plen = n;
        if (payload)
            memcpy(payload, stream + pos + 5u, n);
        const size_t end = pos + flen;
        if (end < *slen)
            memmove(stream, stream + end, *slen - end);
        *slen -= end;
        if (cmd == want_cmd)
            return 1;
        pos = 0u;
    }
}

static int ws_read_msp_reply(ws_client *c, test_env *e, app_bf_bridge *b, int *events,
                             uint8_t want_cmd, uint8_t *payload, size_t *plen) {
    for (int r = 0; r < 800; r++) {
        if (ws_msp_take(c->msp, &c->msp_len, want_cmd, payload, plen))
            return 1;
        ws_frame f;
        const int p = ws_parse_frame(c, &f);
        if (p == 0) {
            const int w = ws_pump_socket(c, e, b, events);
            if (w < 0)
                return 0;
            continue;
        }
        if (p < 0)
            return 0;
        CHECK(!f.masked, "ws server frame unmasked");
        CHECK(f.fin, "ws server frame FIN=1");
        if (f.opcode == 0x2u || f.opcode == 0x0u) {
            if (c->msp_len + f.plen <= sizeof(c->msp)) {
                memcpy(c->msp + c->msp_len, f.payload, f.plen);
                c->msp_len += f.plen;
            }
        }
    }
    return 0;
}

static int ws_http_error_case(test_env *e, app_bf_bridge *b, int *events, uint16_t port,
                              const char *req, size_t req_len, const char *expect) {
    ws_client c;
    memset(&c, 0, sizeof(c));
    c.s = client_open(port);
    if (c.s == TEST_SOCK_INVALID)
        return 0;
    int ev = 0;
    if (!pump_for_event(e, b, &ev, APP_BF_BRIDGE_EV_CONNECTED)) {
        test_sock_close(c.s);
        return 0;
    }
    if (events)
        *events |= ev;
    if (send_all(e, b, events, c.s, (const uint8_t *)req, req_len) != 0) {
        test_sock_close(c.s);
        return 0;
    }
    char resp[512];
    const int n = ws_read_http(&c, e, b, events, resp, sizeof(resp));
    const int ok = n > 0 && strstr(resp, expect) != NULL;
    const int closed = ws_expect_eof(&c, e, b, events);
    test_sock_close(c.s);
    env_step(e, 32u, b, events);
    return ok && closed;
}

static int ws_proto_error_case(test_env *e, app_bf_bridge *b, int *events, uint16_t port,
                               const uint8_t *frame, size_t flen) {
    ws_client c;
    if (!ws_handshake(e, b, events, port, &c, "/", 0))
        return 0;
    if (ws_send_bytes(e, b, events, &c, frame, flen) != 0) {
        test_sock_close(c.s);
        return 0;
    }
    ws_frame f;
    int ok = 0;
    if (ws_wait_frame(&c, e, b, events, &f) == 1 && f.opcode == 0x8u && f.fin && !f.masked &&
        f.plen >= 2u)
        ok = (f.payload[0] == 0x03u && f.payload[1] == 0xEAu) ? 1 : 0;
    const int closed = ws_expect_eof(&c, e, b, events);
    test_sock_close(c.s);
    env_step(e, 32u, b, events);
    return ok && closed;
}

static void test_betaflight_ws(void) {
    printf("-- app_bf_bridge: T-183 WebSocket / RFC6455 + MSP over WS --\n");
    CHECK(test_sock_init() == 0, "ws sockets init");
    test_env env;
    CHECK(env_init(&env) == 0, "ws fc env init");
    if (!env.fc || !env.world)
        return;
    app_bf_bridge *b = app_bf_bridge_create(0u);
    CHECK(b != NULL, "ws bridge create");
    if (!b) {
        env_free(&env);
        return;
    }
    uint16_t port = 0u;
    CHECK(app_bf_bridge_start(b, env.fc, &port) == 0 && port != 0u, "ws bridge start");
    int events = 0;
    uint8_t req[16];
    uint8_t payload[512];
    size_t plen = 0u;
    size_t rlen;

    /* 1) Handshake (RFC6455 пример ключа, частичный заголовок). */
    ws_client c;
    CHECK(ws_handshake(&env, b, &events, port, &c, "/", 1),
          "ws handshake partial headers -> 101 + RFC accept");
    app_bf_bridge_info info;
    app_bf_bridge_get_info(b, &info);
    CHECK(info.client_connected == 1u, "ws client_connected");

    /* 2) MSP_API_VERSION через бинарный WS-фрейм (7-битная длина). */
    uint8_t frame[512];
    rlen = msp_v1_request(1u, req);
    int flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
    CHECK(flen > 0 && ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen),
          "ws send MSP_API_VERSION");
    CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws API reply");
    CHECK(plen == 3u && payload[0] == 0u && payload[1] == FC_SITL_API_MAJOR &&
              payload[2] == FC_SITL_API_MINOR,
          "ws API 1.46 payload");

    /* 3) MSP_FC_VARIANT / MSP_FC_VERSION. */
    rlen = msp_v1_request(2u, req);
    flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
    CHECK(ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen), "ws send MSP_FC_VARIANT");
    CHECK(ws_read_msp_reply(&c, &env, b, &events, 2u, payload, &plen), "ws variant reply");
    CHECK(plen == 4u && memcmp(payload, "BTFL", 4) == 0, "ws variant BTFL");
    rlen = msp_v1_request(3u, req);
    flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
    CHECK(ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen), "ws send MSP_FC_VERSION");
    CHECK(ws_read_msp_reply(&c, &env, b, &events, 3u, payload, &plen), "ws version reply");
    CHECK(plen == 3u, "ws version payload len");

    /* 4) Частичный WS-фрейм (заголовок и payload частями TCP). */
    rlen = msp_v1_request(1u, req);
    flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
    CHECK(ws_send_bytes(&env, b, &events, &c, frame, 1u) == 0, "ws partial header byte 0");
    env_step(&env, 32u, b, &events);
    CHECK(ws_send_bytes(&env, b, &events, &c, frame + 1, 2u) == 0, "ws partial header bytes 1-2");
    env_step(&env, 32u, b, &events);
    CHECK(ws_send_bytes(&env, b, &events, &c, frame + 3, (size_t)flen - 3u) == 0,
          "ws partial frame tail");
    CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws partial frame reply");
    CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "ws partial frame API ok");

    /* 5) Несколько фреймов в одном TCP-сегменте. */
    {
        uint8_t both[512];
        uint8_t req2[8];
        const size_t r1 = msp_v1_request(1u, req);
        const size_t r2 = msp_v1_request(2u, req2);
        const int f1 = ws_make_frame(both, sizeof(both), 1, 0x2u, 1, req, r1, NULL);
        const int f2 = ws_make_frame(both + f1, sizeof(both) - (size_t)f1, 1, 0x2u, 1, req2, r2,
                                     NULL);
        CHECK(f1 > 0 && f2 > 0 &&
                  ws_send_bytes(&env, b, &events, &c, both, (size_t)(f1 + f2)) == 0,
              "ws send coalesced frames");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws coalesced API");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 2u, payload, &plen), "ws coalesced variant");
        CHECK(plen == 4u && memcmp(payload, "BTFL", 4) == 0, "ws coalesced variant BTFL");
    }

    /* 6) Несколько MSP-запросов в одном WS-фрейме. */
    {
        uint8_t msp2[16];
        const size_t r1 = msp_v1_request(1u, req);
        const size_t r2 = msp_v1_request(2u, req + 8);
        memcpy(msp2, req, r1);
        memcpy(msp2 + r1, req + 8, r2);
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, msp2, r1 + r2, NULL);
        CHECK(ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen), "ws send 2 MSP in frame");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws 2in1 API");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 2u, payload, &plen), "ws 2in1 variant");
    }

    /* 7) Фрагментация (continuation 0x0 + FIN) с ping между фрагментами. */
    {
        uint8_t frag[256];
        rlen = msp_v1_request(1u, req);
        int n1 = ws_make_frame(frag, sizeof(frag), 0, 0x2u, 1, req, 2u, NULL);
        uint8_t ping_pl[2] = {0xAAu, 0xBBu};
        int n2 = ws_make_frame(frag + n1, sizeof(frag) - (size_t)n1, 1, 0x9u, 1, ping_pl, 2u, NULL);
        int n3 = ws_make_frame(frag + n1 + n2, sizeof(frag) - (size_t)(n1 + n2), 0, 0x0u, 1,
                               req + 2, rlen - 4u, NULL);
        int n4 = ws_make_frame(frag + n1 + n2 + n3, sizeof(frag) - (size_t)(n1 + n2 + n3), 1,
                               0x0u, 1, req + rlen - 2u, 2u, NULL);
        CHECK(n1 > 0 && n2 > 0 && n3 > 0 && n4 > 0 &&
                  ws_send_bytes(&env, b, &events, &c, frag, (size_t)(n1 + n2 + n3 + n4)) == 0,
              "ws send fragmented message + interleaved ping");
        int got_pong = 0;
        int got_api = 0;
        uint8_t stream[256];
        size_t slen = 0u;
        for (int r = 0; r < 800 && !(got_pong && got_api); r++) {
            ws_frame f;
            const int p = ws_parse_frame(&c, &f);
            if (p == 0) {
                if (ws_pump_socket(&c, &env, b, &events) < 0)
                    break;
                continue;
            }
            if (p < 0)
                break;
            if (f.opcode == 0xAu) {
                got_pong = (f.fin && !f.masked && f.plen == 2u && f.payload[0] == 0xAAu &&
                            f.payload[1] == 0xBBu)
                               ? 1
                               : 0;
            } else if (f.opcode == 0x2u || f.opcode == 0x0u) {
                if (slen + f.plen <= sizeof(stream)) {
                    memcpy(stream + slen, f.payload, f.plen);
                    slen += f.plen;
                }
                uint8_t got = 0u;
                if (msp_find_reply(stream, slen, &got, payload, &plen) && got == 1u)
                    got_api = 1;
            }
        }
        CHECK(got_pong, "ws pong echo payload between fragments");
        CHECK(got_api && plen == 3u && payload[1] == FC_SITL_API_MAJOR, "ws fragmented MSP reply");
    }

    /* 8) Ping -> pong (7-битная длина, payload 4). */
    {
        const uint8_t pp[4] = {1u, 2u, 3u, 4u};
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x9u, 1, pp, 4u, NULL);
        CHECK(ws_send_bytes(&env, b, &events, &c, frame, (size_t)flen) == 0, "ws send ping");
        ws_frame f;
        int got = 0;
        for (int r = 0; r < 400 && !got; r++) {
            const int p = ws_wait_frame(&c, &env, b, &events, &f);
            if (p <= 0)
                break;
            if (f.opcode == 0xAu)
                got = (f.fin && !f.masked && f.plen == 4u && memcmp(f.payload, pp, 4u) == 0) ? 1
                                                                                            : 0;
        }
        CHECK(got, "ws ping -> pong same payload");
    }

    /* 9) Текстовый фрейм не ломает MSP-поток. */
    {
        const uint8_t txt[5] = {'h', 'e', 'l', 'l', 'o'};
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x1u, 1, txt, 5u, NULL);
        CHECK(ws_send_bytes(&env, b, &events, &c, frame, (size_t)flen) == 0, "ws send text frame");
        rlen = msp_v1_request(1u, req);
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
        CHECK(ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen), "ws MSP after text");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws reply after text");
        CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "ws API after text");
    }

    /* 10) 16-битная длина payload (126..65535). */
    {
        static uint8_t big[512];
        memset(big, 0, 130u);
        rlen = msp_v1_request(1u, req);
        memcpy(big + 130u, req, rlen);
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, big, 130u + rlen, NULL);
        CHECK(flen > 0 && (frame[1] & 0x7Fu) == 126u, "ws 16-bit length header");
        CHECK(ws_conn_send_msp(&env, b, &events, &c, frame, (size_t)flen), "ws send 16-bit frame");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws 16-bit reply");
        CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "ws 16-bit API ok");
    }

    /* 11) 64-битная длина payload (65536, masked). */
    {
        static uint8_t big[65536];
        static uint8_t bigframe[65536 + 32];
        memset(big, 0, sizeof(big));
        rlen = msp_v1_request(1u, req);
        memcpy(big + sizeof(big) - rlen, req, rlen);
        flen = ws_make_frame(bigframe, sizeof(bigframe), 1, 0x2u, 1, big, sizeof(big), NULL);
        CHECK(flen > 0 && (bigframe[1] & 0x7Fu) == 127u, "ws 64-bit length header");
        CHECK(ws_send_bytes(&env, b, &events, &c, bigframe, (size_t)flen) == 0,
              "ws send 64-bit frame");
        CHECK(ws_read_msp_reply(&c, &env, b, &events, 1u, payload, &plen), "ws 64-bit reply");
        CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "ws 64-bit API ok");
    }

    /* 12) Close-фрейм: сервер отвечает close с тем же payload и закрывает. */
    {
        const uint8_t cp[2] = {0x03u, 0xE8u};
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x8u, 1, cp, 2u, NULL);
        CHECK(ws_send_bytes(&env, b, &events, &c, frame, (size_t)flen) == 0, "ws send close");
        ws_frame f;
        int got_close = 0;
        for (int r = 0; r < 400 && !got_close; r++) {
            const int p = ws_wait_frame(&c, &env, b, &events, &f);
            if (p <= 0)
                break;
            if (f.opcode == 0x8u)
                got_close = (f.fin && !f.masked && f.plen == 2u && f.payload[0] == 0x03u &&
                             f.payload[1] == 0xE8u)
                                ? 1
                                : 0;
        }
        CHECK(got_close, "ws close echo payload");
        CHECK(ws_expect_eof(&c, &env, b, &events), "ws closed after close");
        test_sock_close(c.s);
        c.s = TEST_SOCK_INVALID;
        env_step(&env, 64u, b, &events);
        app_bf_bridge_get_info(b, &info);
        CHECK(info.client_connected == 0u, "ws client_connected cleared after close");
    }

    /* 13) Сырой TCP после WebSocket (регрессия десктопного Configurator). */
    {
        test_sock_t raw = client_open(port);
        CHECK(raw != TEST_SOCK_INVALID, "raw client after ws connects");
        if (raw != TEST_SOCK_INVALID) {
            events = 0;
            CHECK(pump_for_event(&env, b, &events, APP_BF_BRIDGE_EV_CONNECTED),
                  "raw accept after ws");
            rlen = msp_v1_request(1u, req);
            CHECK(send_all(&env, b, &events, raw, req, rlen) == 0, "raw send API after ws");
            CHECK(read_reply(&env, b, &events, raw, 1u, payload, &plen), "raw reply after ws");
            CHECK(plen == 3u && payload[1] == FC_SITL_API_MAJOR, "raw API after ws ok");
            test_sock_close(raw);
            env_step(&env, 64u, b, &events);
        }
    }

    /* 14) Неверные/особые HTTP-запросы. */
    {
        char reqbuf[1024];
        int n;
        /* Другой путь — 101 (Configurator может использовать не только "/"). */
        ws_client c2;
        CHECK(ws_handshake(&env, b, &events, port, &c2, "/ws/custom", 0), "ws other path -> 101");
        ws_close_client(&c2, &env, b, &events);

        n = ws_make_request(reqbuf, sizeof(reqbuf), "/", NULL, 1, 1, "13", NULL);
        CHECK(n > 0 && ws_http_error_case(&env, b, &events, port, reqbuf, (size_t)n,
                                          "HTTP/1.1 400 Bad Request"),
              "ws missing key -> 400");
        n = ws_make_request(reqbuf, sizeof(reqbuf), "/", "dGhlIHNhbXBsZSBub25jZQ==", 1, 1, "8",
                            NULL);
        CHECK(n > 0 && ws_http_error_case(&env, b, &events, port, reqbuf, (size_t)n,
                                          "HTTP/1.1 426 Upgrade Required"),
              "ws bad version -> 426");
        n = ws_make_request(reqbuf, sizeof(reqbuf), "/", "dGhlIHNhbXBsZSBub25jZQ==", 0, 1, "13",
                            NULL);
        CHECK(n > 0 && ws_http_error_case(&env, b, &events, port, reqbuf, (size_t)n,
                                          "HTTP/1.1 400 Bad Request"),
              "ws no Upgrade header -> 400");
        n = ws_make_request(reqbuf, sizeof(reqbuf), "/", "dGhlIHNhbXBsZSBub25jZQ==", 1, 0, "13",
                            NULL);
        CHECK(n > 0 && ws_http_error_case(&env, b, &events, port, reqbuf, (size_t)n,
                                          "HTTP/1.1 400 Bad Request"),
              "ws no Connection: Upgrade -> 400");
        {
            const char *http10 = "GET / HTTP/1.0\r\nUpgrade: websocket\r\n"
                                 "Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n\r\n";
            CHECK(ws_http_error_case(&env, b, &events, port, http10, strlen(http10),
                                     "HTTP/1.1 400 Bad Request"),
                  "ws HTTP/1.0 -> 400");
        }
        {
            const char *badpath = "GET nopath HTTP/1.1\r\nUpgrade: websocket\r\n"
                                  "Connection: Upgrade\r\nSec-WebSocket-Key: x\r\n\r\n";
            CHECK(ws_http_error_case(&env, b, &events, port, badpath, strlen(badpath),
                                     "HTTP/1.1 400 Bad Request"),
                  "ws path without '/' -> 400");
        }
        /* Переполнение заголовка (>4096) -> 400. */
        {
            static char huge[4360];
            int hp = ws_app(huge, sizeof(huge), 0, "GET / HTTP/1.1\r\nX: ");
            for (int k = 0; k < 4200; k++)
                huge[hp++] = 'A';
            CHECK(ws_http_error_case(&env, b, &events, port, huge, (size_t)hp,
                                     "HTTP/1.1 400 Bad Request"),
                  "ws oversized header -> 400");
        }
    }

    /* 15) Нарушения RFC6455 -> close 1002 + закрытие. */
    {
        rlen = msp_v1_request(1u, req);
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 0, req, rlen, NULL);
        CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
              "ws unmasked client frame -> close 1002");

        flen = ws_make_frame(frame, sizeof(frame), 1, 0x3u, 1, req, rlen, NULL);
        CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
              "ws unknown opcode 0x3 -> close 1002");

        flen = ws_make_frame(frame, sizeof(frame), 1, 0x0u, 1, req, rlen, NULL);
        CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
              "ws continuation without start -> close 1002");

        flen = ws_make_frame(frame, sizeof(frame), 0, 0x9u, 1, req, 4u, NULL);
        CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
              "ws fragmented control frame -> close 1002");

        {
            static uint8_t ctrl126[140];
            memset(ctrl126, 0, sizeof(ctrl126));
            flen = ws_make_frame(frame, sizeof(frame), 1, 0x9u, 1, ctrl126, 126u, NULL);
            CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
                  "ws control frame len>125 -> close 1002");
        }
        {
            /* RSV1 без согласованных расширений. */
            flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
            frame[0] |= 0x40u;
            CHECK(ws_proto_error_case(&env, b, &events, port, frame, (size_t)flen),
                  "ws RSV bit set -> close 1002");
        }
    }

    /* 16) T-214: браузер app.betaflight.com (Origin + Sec-WebSocket-Protocol: binary). */
    {
        ws_client bc;
        char bresp[512];
        CHECK(ws_handshake_capture(&env, b, &events, port, &bc, "/", 0,
                                   "Origin: https://app.betaflight.com\r\n"
                                   "Sec-WebSocket-Protocol: binary\r\n"
                                   "Sec-WebSocket-Extensions: permessage-deflate; client_max_window_bits\r\n",
                                   bresp, sizeof(bresp)),
              "browser ws handshake with binary -> 101");
        CHECK(strstr(bresp, "Sec-WebSocket-Protocol: binary\r\n") != NULL,
              "browser ws response selects binary");
        CHECK(count_substr(bresp, "Sec-WebSocket-Protocol:") == 1,
              "browser ws protocol header exactly once");
        rlen = msp_v1_request(1u, req);
        flen = ws_make_frame(frame, sizeof(frame), 1, 0x2u, 1, req, rlen, NULL);
        CHECK(flen > 0 && ws_conn_send_msp(&env, b, &events, &bc, frame, (size_t)flen),
              "browser ws send MSP_API_VERSION");
        CHECK(ws_read_msp_reply(&bc, &env, b, &events, 1u, payload, &plen),
              "browser ws MSP_API_VERSION reply");
        CHECK(plen == 3u && payload[0] == 0u && payload[1] == FC_SITL_API_MAJOR &&
                  payload[2] == FC_SITL_API_MINOR,
              "browser ws API 1.46 payload");
        ws_close_client(&bc, &env, b, &events);
    }

    /* 17) T-214: несколько subprotocol-токенов -> выбираем binary. */
    {
        ws_client mc;
        char mresp[512];
        CHECK(ws_handshake_capture(&env, b, &events, port, &mc, "/", 0,
                                   "Sec-WebSocket-Protocol: foo, binary, bar\r\n", mresp,
                                   sizeof(mresp)),
              "multi-subprotocol handshake -> 101");
        CHECK(strstr(mresp, "Sec-WebSocket-Protocol: binary\r\n") != NULL &&
                  count_substr(mresp, "Sec-WebSocket-Protocol:") == 1,
              "multi-subprotocol response selects binary once");
        ws_close_client(&mc, &env, b, &events);
    }

    /* 18) T-214: без subprotocol ответ не содержит protocol header. */
    {
        ws_client pc;
        char presp[512];
        CHECK(ws_handshake_capture(&env, b, &events, port, &pc, "/", 0, NULL, presp,
                                   sizeof(presp)),
              "no-subprotocol handshake -> 101");
        CHECK(strstr(presp, "Sec-WebSocket-Protocol") == NULL,
              "no-subprotocol response has no protocol header");
        ws_close_client(&pc, &env, b, &events);
    }

    /* 19) T-214: неизвестный subprotocol отклоняется до 101. */
    {
        char reqbuf[1024];
        const int n = ws_make_request(reqbuf, sizeof(reqbuf), "/", "dGhlIHNhbXBsZSBub25jZQ==",
                                      1, 1, "13", "Sec-WebSocket-Protocol: foo\r\n");
        CHECK(n > 0 && ws_http_error_case(&env, b, &events, port, reqbuf, (size_t)n,
                                          "HTTP/1.1 400 Bad Request"),
              "unknown subprotocol -> 400");
    }

    CHECK(app_bf_bridge_stop(b, env.fc) == 0, "ws bridge stop");
    app_bf_bridge_destroy(b);
    env_free(&env);
}

int main(void) {
    CHECK(strcmp(app_bf_bridge_state_name(APP_BF_BRIDGE_RUNNING), "running") == 0,
          "state name running");
    CHECK(strcmp(app_bf_bridge_state_name(APP_BF_BRIDGE_ERROR), "error") == 0, "state name error");
    CHECK(strcmp(app_bf_bridge_error_name(APP_BF_BRIDGE_ERR_PORT_BUSY), "port_busy") == 0,
          "error name port_busy");
    CHECK(strcmp(app_bf_bridge_error_name(APP_BF_BRIDGE_ERR_UNAVAILABLE), "unavailable") == 0,
          "error name unavailable");
    {
        app_bf_bridge *d = app_bf_bridge_create(APP_BF_BRIDGE_DEFAULT_PORT);
        CHECK(d != NULL, "create default");
        app_bf_bridge_destroy(d);
    }
    test_betaflight_bridge();
    test_betaflight_ws();
    if (fails != 0) {
        printf("test_app_bf_bridge: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_app_bf_bridge: OK (%d checks)\n", checks);
    return 0;
}

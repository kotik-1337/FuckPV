/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_app_esc_bridge.c — T-004-esc_simulation_bluejay: loopback-тест
 * TCP-моста ESC (127.0.0.1, порт 0) по образцу test_app_bf_bridge.c.
 *
 * Сценарий: connect → MSP_SET_PASSTHROUGH → count=4 → DeviceInitFlash(0) →
 * DeviceRead(0x1A00, 0xFF) (NAME/поля layout 208) → PageErase/DeviceWrite/
 * readback → битый CRC/частичные кадры/мусор → InterfaceExit → повторный MSP;
 * обрыв/переподключение со сбросом сеанса; порт занят; stop/start; destroy
 * при активном мосте; WASM: available()=0 и ошибка UNAVAILABLE.
 */
#ifndef _WIN32
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_esc_bridge.h"

#include <stdio.h>
#include <string.h>

#ifndef __EMSCRIPTEN__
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
#endif /* !__EMSCRIPTEN__ */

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

#ifndef __EMSCRIPTEN__

typedef struct {
    uint8_t cmd;
    uint8_t addr_h;
    uint8_t addr_l;
    uint8_t ack;
    uint8_t raw_len;
    size_t payload_len;
    uint8_t payload[256];
} frame_reply;

typedef struct {
    test_sock_t s;
    uint8_t buf[16384];
    size_t len;
} esc_client;

static const uint8_t k_default_melody[27] = {
    2,  58, 4,  32, 52,  66, 13, 0,  69,  45, 13, 0,  52, 66,
    13, 0,  78, 39, 211, 0,  69, 45, 208, 25, 52, 25, 0,
};

static size_t make_frame(uint8_t cmd, uint16_t addr, const uint8_t *params, size_t param_len,
                         uint8_t *out) {
    out[0] = 0x2Fu;
    out[1] = cmd;
    out[2] = (uint8_t)(addr >> 8);
    out[3] = (uint8_t)(addr & 0xFFu);
    out[4] = (param_len == 256u) ? 0u : (uint8_t)param_len;
    if (param_len > 0u && params)
        memcpy(out + 5, params, param_len);
    const uint16_t crc = esc_4way_crc16(out, 5u + param_len);
    out[5u + param_len] = (uint8_t)(crc >> 8);
    out[6u + param_len] = (uint8_t)(crc & 0xFFu);
    return 7u + param_len;
}

static size_t parse_reply(const uint8_t *buf, size_t len, frame_reply *r) {
    if (len < 9u || buf[0] != 0x2Eu)
        return 0u;
    const size_t plen = (buf[4] == 0u) ? 256u : (size_t)buf[4];
    const size_t total = 5u + plen + 1u + 2u;
    if (len < total)
        return 0u;
    const uint16_t crc_calc = esc_4way_crc16(buf, 5u + plen + 1u);
    const uint16_t crc_rx = (uint16_t)(((uint16_t)buf[6u + plen] << 8) | (uint16_t)buf[7u + plen]);
    if (crc_calc != crc_rx)
        return 0u;
    if (r) {
        memset(r, 0, sizeof(*r));
        r->cmd = buf[1];
        r->addr_h = buf[2];
        r->addr_l = buf[3];
        r->raw_len = buf[4];
        r->ack = buf[5u + plen];
        r->payload_len = plen;
        if (plen > 0u)
            memcpy(r->payload, buf + 5, plen);
    }
    return total;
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
        (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char *)&one,
                         (test_socklen_t)sizeof(one));
#else
        (void)setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const void *)&one,
                         (test_socklen_t)sizeof(one));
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

/* Забирает доступные байты клиента в c->buf; 1 — есть новые, 0 — нет, -1 — ошибка. */
static int client_try_recv(esc_client *c) {
    int got = 0;
    for (;;) {
        if (c->len >= sizeof(c->buf))
            return got ? 1 : 0;
        const int n = recv(c->s, (char *)(c->buf + c->len), (int)(sizeof(c->buf) - c->len), 0);
        if (n > 0) {
            c->len += (size_t)n;
            got = 1;
            continue;
        }
        if (n == 0)
            return got ? 1 : -1;
        if (test_sock_wouldblock())
            return got;
        return -1;
    }
}

/* Крутит сервис моста и читает сокет клиента; возвращает число новых байт. */
static int client_pump(esc_client *c, app_esc_bridge *b) {
    (void)app_esc_bridge_service(b);
    const size_t before = c->len;
    const int r = client_try_recv(c);
    if (r < 0)
        return -1;
    return (int)(c->len - before);
}

static int pump_event(app_esc_bridge *b, esc_client *c, int wanted, int *out_events) {
    int events = 0;
    for (int i = 0; i < 4000; i++) {
        events |= app_esc_bridge_service(b);
        if (c) {
            const int r = client_try_recv(c);
            if (r < 0)
                return 0;
        }
        if ((events & wanted) != 0) {
            if (out_events)
                *out_events |= events;
            return 1;
        }
    }
    return 0;
}

static int client_send_all(esc_client *c, app_esc_bridge *b, const uint8_t *data, size_t len) {
    size_t off = 0u;
    for (int guard = 0; guard < 20000 && off < len; guard++) {
        const int n = send(c->s, (const char *)(data + off), (int)(len - off), 0);
        if (n > 0) {
            off += (size_t)n;
            continue;
        }
        if (n < 0 && test_sock_wouldblock()) {
            (void)client_pump(c, b);
            continue;
        }
        return -1;
    }
    return off == len ? 0 : -1;
}

/* Ждёт N байт в буфере клиента (сервис + recv); 1 — набрано, 0 — таймаут. */
static int client_wait_bytes(esc_client *c, app_esc_bridge *b, size_t need) {
    for (int i = 0; i < 4000; i++) {
        if (c->len >= need)
            return 1;
        if (client_pump(c, b) < 0)
            return 0;
    }
    return c->len >= need ? 1 : 0;
}

static int client_read_reply(esc_client *c, app_esc_bridge *b, frame_reply *r) {
    for (int i = 0; i < 4000; i++) {
        const size_t used = parse_reply(c->buf, c->len, r);
        if (used > 0u) {
            if (used < c->len)
                memmove(c->buf, c->buf + used, c->len - used);
            c->len -= used;
            return 1;
        }
        if (client_pump(c, b) < 0)
            return 0;
    }
    return 0;
}

static int client_send_cmd(esc_client *c, app_esc_bridge *b, uint8_t cmd, uint16_t addr,
                           const uint8_t *params, size_t param_len) {
    uint8_t req[264];
    const size_t rlen = make_frame(cmd, addr, params, param_len, req);
    return client_send_all(c, b, req, rlen);
}

static int client_cmd(esc_client *c, app_esc_bridge *b, uint8_t cmd, uint16_t addr,
                      const uint8_t *params, size_t param_len, frame_reply *r) {
    if (client_send_cmd(c, b, cmd, addr, params, param_len) != 0)
        return 0;
    return client_read_reply(c, b, r);
}

static int msp_passthrough_reply(esc_client *c, app_esc_bridge *b) {
    static const uint8_t expect[7] = {0x24u, 0x4Du, 0x3Eu, 0x01u, 0xF5u, 0x04u, 0xF0u};
    if (!client_wait_bytes(c, b, 7u))
        return 0;
    const int ok = memcmp(c->buf, expect, 7u) == 0;
    if (7u < c->len)
        memmove(c->buf, c->buf + 7u, c->len - 7u);
    c->len -= 7u;
    return ok;
}

static void test_loopback(void) {
    printf("-- app_esc_bridge: loopback MSP passthrough -> 4-way -> exit/reconnect --\n");
    CHECK(test_sock_init() == 0, "sockets init");

    esc_4way_engine eng;
    esc_bluejay_settings sets[4];
    for (int i = 0; i < 4; i++)
        esc_bluejay_settings_defaults(&sets[i]);
    sets[1].direction = 2u;
    sets[1].startup_power_min = 30u;
    esc_engine_init(&eng, sets, 4u);

    /* start с NULL-движком — ошибка START. */
    {
        app_esc_bridge *bn = app_esc_bridge_create(0u);
        CHECK(bn != NULL, "bridge create (null engine test)");
        if (bn) {
            uint16_t p = 0u;
            app_esc_bridge_info in;
            CHECK(app_esc_bridge_start(bn, NULL, &p) == -3, "start NULL engine -> -3");
            app_esc_bridge_get_info(bn, &in);
            CHECK(in.state == APP_ESC_BRIDGE_ERROR && in.error == APP_ESC_BRIDGE_ERR_START &&
                      in.errors == 1u && strstr(in.detail, "NULL") != NULL && p == 0u,
                  "NULL engine info (start_failed)");
            app_esc_bridge_destroy(bn);
        }
    }

    app_esc_bridge *b = app_esc_bridge_create(0u);
    CHECK(b != NULL, "bridge create");
    if (!b)
        return;
    app_esc_bridge_info info;
    app_esc_bridge_get_info(b, &info);
    CHECK(info.available == 1u && info.running == 0u && info.state == APP_ESC_BRIDGE_STOPPED &&
              info.error == APP_ESC_BRIDGE_ERR_NONE && info.session_4way == 0u,
          "bridge created stopped/available");

    uint16_t port = 0u;
    CHECK(app_esc_bridge_start(b, &eng, &port) == 0, "start ok");
    CHECK(port != 0u, "ephemeral port bound");
    CHECK(app_esc_bridge_is_running(b), "running after start");
    app_esc_bridge_get_info(b, &info);
    CHECK(info.state == APP_ESC_BRIDGE_RUNNING && info.bound_port == port &&
              info.configured_port == 0u && info.starts == 1u &&
              strstr(info.last_event, "ESC_BRIDGE_START") != NULL,
          "info running/port/starts/event");
    {
        uint16_t again = 123u;
        CHECK(app_esc_bridge_start(b, &eng, &again) == -2, "second start -> already running");
        CHECK(again == 0u, "already-running start zeroes out_port");
    }

    esc_client c;
    memset(&c, 0, sizeof(c));
    c.s = client_open(port);
    CHECK(c.s != TEST_SOCK_INVALID, "client connects");
    int events = 0;
    CHECK(pump_event(b, &c, APP_ESC_BRIDGE_EV_CONNECTED, &events), "server accepts client");
    CHECK((events & APP_ESC_BRIDGE_EV_CONNECTED) != 0, "CONNECTED event returned");
    app_esc_bridge_get_info(b, &info);
    CHECK(info.clients == 1u && info.client_connected == 1u &&
              strstr(info.last_event, "CLIENT") != NULL,
          "client counted/connected");

    /* MSP_SET_PASSTHROUGH (частично: 3 байта + пауза + остаток). */
    {
        const uint8_t msp[6] = {0x24u, 0x4Du, 0x3Cu, 0x00u, 0xF5u, 0xF5u};
        CHECK(client_send_all(&c, b, msp, 3u) == 0, "send MSP passthrough head");
        for (int i = 0; i < 16; i++)
            (void)client_pump(&c, b);
        CHECK(c.len == 0u, "no reply before MSP frame complete");
        CHECK(client_send_all(&c, b, msp + 3, 3u) == 0, "send MSP passthrough tail");
        CHECK(msp_passthrough_reply(&c, b), "MSP_SET_PASSTHROUGH reply 24 4D 3E 01 F5 04 F0");
        app_esc_bridge_get_info(b, &info);
        CHECK(info.passthroughs == 1u && info.session_4way == 1u && info.msp_frames >= 1u,
              "info passthroughs/session_4way");
    }

    /* DeviceInitFlash(0) -> DeviceInfo [B2 E8 00 01]. */
    frame_reply r;
    {
        const uint8_t ch = 0u;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &ch, 1u, &r),
              "DeviceInitFlash(0) reply");
        CHECK(r.cmd == ESC_4WAY_CMD_DEVICE_INIT_FLASH && r.ack == ESC_4WAY_ACK_OK &&
                  r.payload_len == 4u && r.payload[0] == 0xB2u && r.payload[1] == 0xE8u &&
                  r.payload[2] == 0u && r.payload[3] == 1u,
              "DeviceInfo EFM8BB21 LE, input 0, mode 1");
    }

    /* DeviceRead(0x1A00, 0xFF) -> EEPROM Bluejay layout 208. */
    {
        const uint8_t len = 0xFFu;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, &r),
              "DeviceRead EEPROM reply");
        CHECK(r.cmd == ESC_4WAY_CMD_DEVICE_READ && r.ack == ESC_4WAY_ACK_OK &&
                  r.payload_len == 255u && r.raw_len == 0xFFu,
              "DeviceRead 255 ACK OK");
        CHECK(r.payload[ESC_BJ_OFF_MAIN_REVISION] == 0u &&
                  r.payload[ESC_BJ_OFF_SUB_REVISION] == 21u &&
                  r.payload[ESC_BJ_OFF_LAYOUT_REVISION] == 208u,
              "EEPROM fw 0.21 / layout 208");
        CHECK(memcmp(r.payload + ESC_BJ_OFF_NAME_TAG, "Bluejay", 7u) == 0,
              "EEPROM NAME starts Bluejay");
        CHECK(memcmp(r.payload + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8", 12u) == 0,
              "EEPROM MCU tag #BLHELI$EFM8...");
        CHECK(memcmp(r.payload + ESC_BJ_OFF_LAYOUT_TAG, "#G_H_30#", 8u) == 0,
              "EEPROM LAYOUT tag filled");
        CHECK(r.payload[ESC_BJ_OFF_STARTUP_POWER_MIN] == 21u &&
                  r.payload[ESC_BJ_OFF_STARTUP_POWER_MAX] == 5u &&
                  r.payload[ESC_BJ_OFF_COMMUTATION_TIMING] == 4u &&
                  r.payload[ESC_BJ_OFF_DEMAG_COMPENSATION] == 2u &&
                  r.payload[ESC_BJ_OFF_MOTOR_DIRECTION] == 1u &&
                  r.payload[ESC_BJ_OFF_RPM_POWER_SLOPE] == 9u &&
                  r.payload[ESC_BJ_OFF_BRAKING_STRENGTH] == 255u &&
                  r.payload[ESC_BJ_OFF_BEEP_STRENGTH] == 40u &&
                  r.payload[ESC_BJ_OFF_BEACON_STRENGTH] == 80u &&
                  r.payload[ESC_BJ_OFF_BEACON_DELAY] == 4u &&
                  r.payload[ESC_BJ_OFF_POWER_RATING] == 2u &&
                  r.payload[ESC_BJ_OFF_TEMPERATURE_PROTECTION] == 0u &&
                  r.payload[ESC_BJ_OFF_BRAKE_ON_STOP] == 0u &&
                  r.payload[ESC_BJ_OFF_SAFETY_ARM_EDT] == 0u,
              "EEPROM Bluejay v0.21 defaults");
        CHECK(memcmp(r.payload + ESC_BJ_OFF_STARTUP_MELODY, k_default_melody,
                     sizeof(k_default_melody)) == 0,
              "EEPROM default startup melody");
    }

    /* Мусор в 4-way потоке + несколько кадров в одном TCP-сегменте. */
    {
        uint8_t buf[128];
        const uint8_t garbage[3] = {0x00u, 0x11u, 0x55u};
        uint8_t p0 = 0u;
        memcpy(buf, garbage, sizeof(garbage));
        size_t off = sizeof(garbage);
        off += make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, buf + off);
        off += make_frame(ESC_4WAY_CMD_PROTOCOL_GET_VERSION, 0u, &p0, 1u, buf + off);
        CHECK(client_send_all(&c, b, buf, off) == 0, "send garbage + two 4-way frames");
        frame_reply r1, r2;
        CHECK(client_read_reply(&c, b, &r1), "first coalesced reply");
        CHECK(client_read_reply(&c, b, &r2), "second coalesced reply");
        CHECK(r1.cmd == ESC_4WAY_CMD_TEST_ALIVE && r1.ack == ESC_4WAY_ACK_OK,
              "coalesced TestAlive OK after garbage");
        CHECK(r2.cmd == ESC_4WAY_CMD_PROTOCOL_GET_VERSION && r2.ack == ESC_4WAY_ACK_OK &&
                  r2.payload[0] == 108u,
              "coalesced ProtocolGetVersion = 108");
    }

    /* Битый CRC -> ACK 0x03; затем поток жив. */
    {
        uint8_t req[32];
        const uint8_t len = 0xFFu;
        const size_t rlen =
            make_frame(ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, req);
        req[rlen - 1u] ^= 0x55u;
        CHECK(client_send_all(&c, b, req, rlen) == 0, "send frame with bad CRC");
        CHECK(client_read_reply(&c, b, &r), "bad CRC reply");
        CHECK(r.cmd == ESC_4WAY_CMD_DEVICE_READ && r.ack == ESC_4WAY_ACK_INVALID_CRC &&
                  r.payload_len == 1u,
              "bad CRC -> ACK 0x03");
        app_esc_bridge_get_info(b, &info);
        CHECK(info.crc_errors >= 1u, "info crc_errors counted");
        const uint8_t p0 = 0u;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK,
              "stream alive after CRC error");
    }

    /* PageErase + DeviceWrite + readback (новые настройки). */
    uint8_t new_eep[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_settings custom;
    {
        esc_bluejay_settings_defaults(&custom);
        custom.startup_power_min = 44u;
        custom.startup_power_max = 9u;
        custom.direction = 2u;
        custom.braking_strength = 120u;
        custom.beacon_strength = 90u;
        custom.temperature_protection = 3u;
        custom.startup_melody[0] = 11u;
        custom.startup_melody[1] = 22u;
        custom.startup_melody_wait_ms = 321u;
        esc_bluejay_build_eeprom(&custom, new_eep);
        const uint8_t page = ESC_4WAY_EEPROM_PAGE;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_PAGE_ERASE, 0u, &page, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK,
              "PageErase(0x0D) OK");
        CHECK(
            client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_WRITE, ESC_4WAY_EEPROM_BASE, new_eep, 255u, &r) &&
                r.ack == ESC_4WAY_ACK_OK,
            "DeviceWrite 255 bytes OK");
        const uint8_t len = 0xFFu;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK && memcmp(r.payload, new_eep, 255u) == 0,
              "DeviceWrite readback byte-exact");
        esc_bluejay_settings got;
        CHECK(esc_engine_get_settings(&eng, 0u, &got) == 1 && got.startup_power_min == 44u &&
                  got.direction == 2u && got.braking_strength == 120u &&
                  got.temperature_protection == 3u && got.startup_melody_wait_ms == 321u,
              "engine settings updated after DeviceWrite");
        CHECK(esc_engine_get_settings(&eng, 1u, &got) == 1 && got.startup_power_min == 30u &&
                  got.direction == 2u,
              "ESC1 initial custom settings intact");
    }

    /* Частичный кадр 4-way (хвост отдельно). */
    {
        uint8_t req[32];
        const uint8_t len = 0xFFu;
        const size_t rlen =
            make_frame(ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, req);
        CHECK(client_send_all(&c, b, req, rlen - 4u) == 0, "send partial 4-way frame");
        for (int i = 0; i < 32; i++)
            (void)client_pump(&c, b);
        CHECK(c.len == 0u, "no reply before 4-way frame complete");
        CHECK(client_send_all(&c, b, req + rlen - 4u, 4u) == 0, "send 4-way frame tail");
        CHECK(client_read_reply(&c, b, &r), "reply after 4-way partial frame");
        CHECK(r.ack == ESC_4WAY_ACK_OK && memcmp(r.payload, new_eep, 255u) == 0,
              "partial 4-way frame content OK");
    }

    /* InterfaceExit -> ответ и возврат к ожиданию MSP. */
    {
        const uint8_t p0 = 0u;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_INTERFACE_EXIT, 0u, &p0, 1u, &r),
              "InterfaceExit reply");
        CHECK(r.cmd == ESC_4WAY_CMD_INTERFACE_EXIT && r.ack == ESC_4WAY_ACK_OK,
              "InterfaceExit ACK OK");
        for (int i = 0; i < 32; i++)
            (void)client_pump(&c, b);
        app_esc_bridge_get_info(b, &info);
        CHECK(info.session_4way == 0u && info.interface_exits == 1u &&
                  strstr(info.last_event, "INTERFACE_EXIT") != NULL,
              "InterfaceExit returns bridge to MSP wait");
    }

    /* Повторный MSP_SET_PASSTHROUGH (одной посылкой) -> initFlash(1). */
    {
        const uint8_t msp[6] = {0x24u, 0x4Du, 0x3Cu, 0x00u, 0xF5u, 0xF5u};
        CHECK(client_send_all(&c, b, msp, 6u) == 0, "send second MSP passthrough");
        CHECK(msp_passthrough_reply(&c, b), "second passthrough reply count=4");
        app_esc_bridge_get_info(b, &info);
        CHECK(info.passthroughs == 2u && info.session_4way == 1u, "second passthrough counted");
        const uint8_t ch = 1u;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &ch, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK && r.payload[0] == 0xB2u && r.payload[1] == 0xE8u &&
                  r.payload[3] == 1u,
              "DeviceInitFlash(1) after second passthrough");
        const uint8_t len = 0xFFu;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK && r.payload[ESC_BJ_OFF_STARTUP_POWER_MIN] == 30u &&
                  r.payload[ESC_BJ_OFF_MOTOR_DIRECTION] == 2u,
              "ESC1 EEPROM read from initial custom settings");
    }

    /* Обрыв -> сброс сеанса -> переподключение. */
    test_sock_close(c.s);
    c.s = TEST_SOCK_INVALID;
    c.len = 0u;
    CHECK(pump_event(b, NULL, APP_ESC_BRIDGE_EV_DISCONNECTED, &events), "disconnect detected");
    app_esc_bridge_get_info(b, &info);
    CHECK(info.client_connected == 0u && info.session_4way == 0u &&
              strstr(info.last_event, "connected=0") != NULL,
          "disconnect resets session/client_connected");

    memset(&c, 0, sizeof(c));
    c.s = client_open(port);
    CHECK(c.s != TEST_SOCK_INVALID, "client reconnects");
    CHECK(pump_event(b, &c, APP_ESC_BRIDGE_EV_CONNECTED, &events), "reconnect accepted");
    app_esc_bridge_get_info(b, &info);
    CHECK(info.clients == 2u && info.client_connected == 1u, "second client counted");

    /* После reconnect мост ждёт MSP: 4-way кадр игнорируется. */
    {
        uint8_t req[32];
        const uint8_t p0 = 0u;
        const size_t rlen = make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, req);
        CHECK(client_send_all(&c, b, req, rlen) == 0, "send raw 4-way after reconnect");
        for (int i = 0; i < 200; i++)
            (void)client_pump(&c, b);
        CHECK(c.len == 0u, "raw 4-way ignored while waiting MSP");
    }

    /* MSP passthrough с ненулевым payload -> count=0, остаёмся в MSP. */
    {
        uint8_t bad[16];
        size_t n = 0u;
        bad[n++] = 0x24u;
        bad[n++] = 0x4Du;
        bad[n++] = 0x3Cu;
        bad[n++] = 2u;
        bad[n++] = 0xF5u;
        bad[n++] = 0xFFu;
        bad[n++] = 0x00u;
        bad[n++] = (uint8_t)(bad[3] ^ bad[4] ^ bad[5] ^ bad[6]);
        CHECK(client_send_all(&c, b, bad, n) == 0, "send MSP passthrough with payload");
        static const uint8_t expect[7] = {0x24u, 0x4Du, 0x3Eu, 0x01u, 0xF5u, 0x00u, 0xF4u};
        CHECK(client_wait_bytes(&c, b, 7u) && memcmp(c.buf, expect, 7u) == 0,
              "non-empty passthrough -> count=0 reply");
        if (c.len >= 7u) {
            if (c.len > 7u)
                memmove(c.buf, c.buf + 7u, c.len - 7u);
            c.len -= 7u;
        }
        app_esc_bridge_get_info(b, &info);
        CHECK(info.session_4way == 0u, "still waiting MSP after rejected passthrough");
    }

    /* Битый MSP (неверная контрольная сумма) игнорируется, затем валидный. */
    {
        const uint8_t badmsp[6] = {0x24u, 0x4Du, 0x3Cu, 0x00u, 0xF5u, 0x00u};
        CHECK(client_send_all(&c, b, badmsp, sizeof(badmsp)) == 0, "send MSP with bad checksum");
        for (int i = 0; i < 32; i++)
            (void)client_pump(&c, b);
        CHECK(c.len == 0u, "bad MSP checksum ignored");
        const uint8_t msp[6] = {0x24u, 0x4Du, 0x3Cu, 0x00u, 0xF5u, 0xF5u};
        CHECK(client_send_all(&c, b, msp, 6u) == 0, "send valid MSP passthrough");
        CHECK(msp_passthrough_reply(&c, b), "passthrough after bad MSP works");
    }

    /* После reset сеанса DeviceRead без DeviceInitFlash -> GENERAL_ERROR. */
    {
        const uint8_t len = 0xFFu;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len, 1u, &r),
              "read without init after reconnect reply");
        CHECK(r.ack == ESC_4WAY_ACK_GENERAL_ERROR, "session reset requires DeviceInitFlash");
        const uint8_t ch = 2u;
        CHECK(client_cmd(&c, b, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &ch, 1u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK && r.payload[0] == 0xB2u,
              "DeviceInitFlash(2) after reconnect passthrough");
    }

    test_sock_close(c.s);
    c.s = TEST_SOCK_INVALID;
    CHECK(pump_event(b, NULL, APP_ESC_BRIDGE_EV_DISCONNECTED, &events),
          "second disconnect detected");

    /* stop/start. */
    CHECK(app_esc_bridge_stop(b) == 0, "stop ok");
    CHECK(!app_esc_bridge_is_running(b), "not running after stop");
    app_esc_bridge_get_info(b, &info);
    CHECK(info.state == APP_ESC_BRIDGE_STOPPED && info.stops == 1u && info.bound_port == 0u &&
              info.client_connected == 0u,
          "info stopped/stops/bound_port=0");
    CHECK(app_esc_bridge_stop(b) == -1, "second stop -> -1");
    {
        uint16_t p2 = 0u;
        CHECK(app_esc_bridge_start(b, &eng, &p2) == 0 && p2 != 0u, "restart after stop");
        CHECK(app_esc_bridge_stop(b) == 0, "second stop ok");
    }
    app_esc_bridge_destroy(b);

    /* Порт занят + повторный запуск после освобождения. */
    {
        app_esc_bridge *a = app_esc_bridge_create(0u);
        uint16_t busy_port = 0u;
        CHECK(a != NULL && app_esc_bridge_start(a, &eng, &busy_port) == 0, "bridge A start");
        app_esc_bridge *b2 = app_esc_bridge_create(busy_port);
        uint16_t p2 = 0u;
        CHECK(app_esc_bridge_start(b2, &eng, &p2) == -3, "busy port -> start error");
        app_esc_bridge_get_info(b2, &info);
        CHECK(info.state == APP_ESC_BRIDGE_ERROR && info.error == APP_ESC_BRIDGE_ERR_PORT_BUSY &&
                  info.errors == 1u && strstr(info.detail, "bind") != NULL,
              "busy port info (port_busy/bind)");
        CHECK(app_esc_bridge_stop(a) == 0, "bridge A stop frees port");
        CHECK(app_esc_bridge_start(b2, &eng, &p2) == 0 && p2 == busy_port,
              "bridge B restarts on freed port");
        CHECK(app_esc_bridge_stop(b2) == 0, "bridge B stop");
        app_esc_bridge_destroy(a);
        app_esc_bridge_destroy(b2);
    }

    /* destroy при активном мосте закрывает порт и не падает. */
    {
        app_esc_bridge *c1 = app_esc_bridge_create(0u);
        uint16_t p3 = 0u;
        CHECK(c1 != NULL && app_esc_bridge_start(c1, &eng, &p3) == 0, "bridge C start");
        app_esc_bridge_destroy(c1);
        app_esc_bridge *c2 = app_esc_bridge_create(p3);
        uint16_t p4 = 0u;
        CHECK(app_esc_bridge_start(c2, &eng, &p4) == 0 && p4 == p3,
              "port freed by destroy while running");
        app_esc_bridge_destroy(c2);
    }
}

#endif /* !__EMSCRIPTEN__ */

int main(void) {
    CHECK(strcmp(app_esc_bridge_state_name(APP_ESC_BRIDGE_RUNNING), "running") == 0,
          "state name running");
    CHECK(strcmp(app_esc_bridge_state_name(APP_ESC_BRIDGE_STOPPED), "stopped") == 0,
          "state name stopped");
    CHECK(strcmp(app_esc_bridge_state_name(APP_ESC_BRIDGE_UNAVAILABLE), "unavailable") == 0,
          "state name unavailable");
    CHECK(strcmp(app_esc_bridge_state_name(APP_ESC_BRIDGE_ERROR), "error") == 0,
          "state name error");
    CHECK(strcmp(app_esc_bridge_error_name(APP_ESC_BRIDGE_ERR_PORT_BUSY), "port_busy") == 0,
          "error name port_busy");
    CHECK(strcmp(app_esc_bridge_error_name(APP_ESC_BRIDGE_ERR_UNAVAILABLE), "unavailable") == 0,
          "error name unavailable");
    CHECK(strcmp(app_esc_bridge_error_name(APP_ESC_BRIDGE_ERR_START), "start_failed") == 0,
          "error name start_failed");
    CHECK(strcmp(app_esc_bridge_error_name(APP_ESC_BRIDGE_ERR_TRANSPORT), "transport_error") == 0,
          "error name transport_error");
    CHECK(APP_ESC_BRIDGE_DEFAULT_PORT == 5762u, "default port 5762");
    CHECK(app_esc_bridge_state_name(APP_ESC_BRIDGE_RUNNING) != NULL &&
              app_esc_bridge_error_name(APP_ESC_BRIDGE_ERR_NONE) != NULL,
          "names non-NULL");
    {
        app_esc_bridge *d = app_esc_bridge_create(APP_ESC_BRIDGE_DEFAULT_PORT);
        CHECK(d != NULL, "create default port");
        if (d) {
            app_esc_bridge_info in;
            app_esc_bridge_get_info(d, &in);
#ifdef __EMSCRIPTEN__
            CHECK(in.available == 0u && in.state == APP_ESC_BRIDGE_UNAVAILABLE &&
                      app_esc_bridge_available(d) == 0,
                  "WASM: unavailable");
#else
            CHECK(in.available == 1u && in.state == APP_ESC_BRIDGE_STOPPED &&
                      app_esc_bridge_available(d) == 1,
                  "desktop: available/stopped");
#endif
            app_esc_bridge_destroy(d);
        }
    }
#ifdef __EMSCRIPTEN__
    /* WASM: start() возвращает ошибку UNAVAILABLE, мост не поднимается. */
    {
        esc_4way_engine eng;
        esc_engine_init(&eng, NULL, 4u);
        app_esc_bridge *b = app_esc_bridge_create(0u);
        CHECK(b != NULL, "WASM bridge create");
        if (b) {
            uint16_t port = 99u;
            app_esc_bridge_info in;
            CHECK(app_esc_bridge_start(b, &eng, &port) == -3, "WASM start -> -3 unavailable");
            CHECK(port == 0u, "WASM start zeroes out_port");
            app_esc_bridge_get_info(b, &in);
            CHECK(in.available == 0u && in.error == APP_ESC_BRIDGE_ERR_UNAVAILABLE &&
                      in.errors == 1u && in.running == 0u && in.state == APP_ESC_BRIDGE_ERROR &&
                      strstr(in.detail, "wasm") != NULL,
                  "WASM info unavailable/error");
            CHECK(app_esc_bridge_service(b) == 0, "WASM service no-op");
            CHECK(app_esc_bridge_stop(b) == -1, "WASM stop -> -1");
            app_esc_bridge_destroy(b);
        }
    }
#else
    test_loopback();
#endif
    if (fails != 0) {
        printf("test_app_esc_bridge: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_app_esc_bridge: OK (%d checks)\n", checks);
    return 0;
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* test_esc_4way.c — T-004-esc_simulation_bluejay: unit-тест движка
 * виртуальных ESC Bluejay (4-way, EEPROM layout 208, CRC-16/XMODEM).
 *
 * Покрывает: CRC-векторы, сборку/разбор кадров 0x2F/0x2E, LEN=0/256,
 * ACK/ошибки CRC/неверный канал, 4 канала и независимость, команды
 * 0x30-0x40, чтение/запись/стирание страницы/сброс/выход, round-trip
 * настроек ↔ EEPROM (дефолты Bluejay v0.21, клампы, NAME/Layout/MCU),
 * неизвестную ревизию/мусор, backpressure и детерминизм (два прогона
 * байт-в-байт).
 */
#include "esc_4way_engine.h"

#include <stdio.h>
#include <string.h>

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
    uint8_t cmd;
    uint8_t addr_h;
    uint8_t addr_l;
    uint8_t ack;
    uint8_t raw_len;
    size_t payload_len;
    uint8_t payload[256];
} frame_reply;

static const uint8_t k_default_melody[27] = {
    2,  58, 4,  32, 52,  66, 13, 0,  69,  45, 13, 0,  52, 66,
    13, 0,  78, 39, 211, 0,  69, 45, 208, 25, 52, 25, 0,
};

/* Собирает запрос 4-way: 0x2F CMD ADDR_H ADDR_L LEN PAYLOAD[LEN] CRC_Hi CRC_Lo.
 * param_len = 256 кодируется LEN=0. */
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

/* Разбирает ответ 0x2E; возвращает длину кадра (0 — неполный/битый). */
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

static int do_cmd(esc_4way_engine *e, uint8_t cmd, uint16_t addr, const uint8_t *params,
                  size_t param_len, frame_reply *rep) {
    uint8_t req[264];
    uint8_t out[1024];
    const size_t rlen = make_frame(cmd, addr, params, param_len, req);
    const size_t olen = esc_engine_exchange(e, req, rlen, out, sizeof(out));
    if (olen == 0u || olen > sizeof(out))
        return 0;
    frame_reply tmp;
    const size_t used = parse_reply(out, olen, &tmp);
    if (used != olen)
        return 0;
    if (rep)
        *rep = tmp;
    return 1;
}

static int do_param1(esc_4way_engine *e, uint8_t cmd, uint16_t addr, uint8_t p0, frame_reply *rep) {
    return do_cmd(e, cmd, addr, &p0, 1u, rep);
}

static int settings_equal(const esc_bluejay_settings *a, const esc_bluejay_settings *b) {
    return a->pwm_khz_variant == b->pwm_khz_variant &&
           a->startup_power_min == b->startup_power_min &&
           a->startup_power_max == b->startup_power_max &&
           a->commutation_timing == b->commutation_timing &&
           a->demag_compensation == b->demag_compensation && a->direction == b->direction &&
           a->rpm_power_slope == b->rpm_power_slope && a->braking_strength == b->braking_strength &&
           a->brake_on_stop == b->brake_on_stop &&
           a->temperature_protection == b->temperature_protection &&
           a->beep_strength == b->beep_strength && a->beacon_strength == b->beacon_strength &&
           a->beacon_delay == b->beacon_delay && a->power_rating == b->power_rating &&
           a->safety_arm_edt == b->safety_arm_edt && a->led_control == b->led_control &&
           a->startup_beep == b->startup_beep &&
           a->startup_melody_wait_ms == b->startup_melody_wait_ms &&
           memcmp(a->startup_melody, b->startup_melody, ESC_BLUEJAY_MELODY_SIZE) == 0;
}

static void test_crc(void) {
    printf("-- CRC-16/XMODEM vectors --\n");
    CHECK(esc_4way_crc16(NULL, 0u) == 0x0000u, "CRC empty buffer = 0x0000");
    {
        const uint8_t empty[1] = {0};
        CHECK(esc_4way_crc16(empty, 0u) == 0x0000u, "CRC len 0 = 0x0000");
    }
    {
        const char *s = "123456789";
        const uint8_t *b = (const uint8_t *)s;
        CHECK(esc_4way_crc16(b, 9u) == 0x31C3u, "CRC('123456789') = 0x31C3");
        uint16_t c = 0u;
        for (size_t i = 0u; i < 9u; i++)
            c = esc_4way_crc16_update(c, b[i]);
        CHECK(c == 0x31C3u, "CRC incremental update matches");
    }
    {
        const uint8_t f31[6] = {0x2F, 0x31, 0x00, 0x00, 0x01, 0x00};
        CHECK(esc_4way_crc16(f31, sizeof(f31)) == 0x6585u, "CRC frame ProtocolGetVersion = 0x6585");
    }
    {
        const uint8_t f30[6] = {0x2F, 0x30, 0x00, 0x00, 0x01, 0x00};
        CHECK(esc_4way_crc16(f30, sizeof(f30)) == 0xCFD4u, "CRC frame TestAlive = 0xCFD4");
    }
    {
        const uint8_t f37[6] = {0x2F, 0x37, 0x00, 0x00, 0x01, 0x00};
        CHECK(esc_4way_crc16(f37, sizeof(f37)) == 0xA800u, "CRC frame DeviceInitFlash = 0xA800");
    }
    {
        const uint8_t f34[6] = {0x2F, 0x34, 0x00, 0x00, 0x01, 0x00};
        CHECK(esc_4way_crc16(f34, sizeof(f34)) == 0x46D2u, "CRC frame InterfaceExit = 0x46D2");
    }
}

static void test_settings_and_eeprom(void) {
    printf("-- Bluejay settings <-> EEPROM layout 208 --\n");
    esc_bluejay_settings def;
    esc_bluejay_settings_defaults(&def);
    CHECK(def.pwm_khz_variant == 48u, "default pwm variant 48");
    CHECK(def.startup_power_min == 21u, "default startup_power_min 21");
    CHECK(def.startup_power_max == 5u, "default startup_power_max 5");
    CHECK(def.commutation_timing == 4u, "default timing 4");
    CHECK(def.demag_compensation == 2u, "default demag 2");
    CHECK(def.direction == 1u, "default direction 1");
    CHECK(def.rpm_power_slope == 9u, "default rpm slope 9");
    CHECK(def.braking_strength == 255u, "default braking 255");
    CHECK(def.brake_on_stop == 0u, "default brake_on_stop 0");
    CHECK(def.temperature_protection == 0u, "default temp prot 0");
    CHECK(def.beep_strength == 40u, "default beep 40");
    CHECK(def.beacon_strength == 80u, "default beacon 80");
    CHECK(def.beacon_delay == 4u, "default beacon delay 4");
    CHECK(def.power_rating == 2u, "default power rating 2");
    CHECK(def.safety_arm_edt == 0u, "default safety arm 0");
    CHECK(def.led_control == 0u, "default led control 0");
    CHECK(def.startup_beep == 1u, "default startup beep 1");
    CHECK(def.startup_melody_wait_ms == 0u, "default melody wait 0");
    CHECK(memcmp(def.startup_melody, k_default_melody, sizeof(k_default_melody)) == 0,
          "default melody 7 notes");
    CHECK(def.startup_melody[sizeof(k_default_melody)] == 0xFFu, "melody padded 0xFF");
    CHECK(def.startup_melody[ESC_BLUEJAY_MELODY_SIZE - 1u] == 0xFFu, "melody tail 0xFF");

    uint8_t eep[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(&def, eep);
    CHECK(eep[ESC_BJ_OFF_MAIN_REVISION] == 0u, "eeprom main rev 0");
    CHECK(eep[ESC_BJ_OFF_SUB_REVISION] == 21u, "eeprom sub rev 21");
    CHECK(eep[ESC_BJ_OFF_LAYOUT_REVISION] == 208u, "eeprom layout 208");
    CHECK(eep[ESC_BJ_OFF_P_GAIN] == 0xFFu, "eeprom legacy 0x03 = 0xFF");
    CHECK(eep[ESC_BJ_OFF_STARTUP_POWER_MIN] == 21u, "eeprom startup min 21");
    CHECK(eep[ESC_BJ_OFF_STARTUP_BEEP] == 1u, "eeprom startup beep 1");
    CHECK(eep[ESC_BJ_OFF_DITHERING] == 0xFFu, "eeprom dithering 0xFF");
    CHECK(eep[ESC_BJ_OFF_STARTUP_POWER_MAX] == 5u, "eeprom startup max 5");
    CHECK(eep[ESC_BJ_OFF_RPM_POWER_SLOPE] == 9u, "eeprom slope 9");
    CHECK(eep[ESC_BJ_OFF_PWM_FREQUENCY] == 48u, "eeprom pwm freq 48");
    CHECK(eep[ESC_BJ_OFF_MOTOR_DIRECTION] == 1u, "eeprom direction 1");
    CHECK(eep[ESC_BJ_OFF_MODE] == 0x55u && eep[ESC_BJ_OFF_MODE + 1u] == 0xAAu,
          "eeprom initialized signature 55 AA");
    CHECK(eep[ESC_BJ_OFF_BRAKING_STRENGTH] == 255u, "eeprom braking 255");
    CHECK(eep[ESC_BJ_OFF_COMMUTATION_TIMING] == 4u, "eeprom timing 4");
    CHECK(eep[ESC_BJ_OFF_BEEP_STRENGTH] == 40u, "eeprom beep 40");
    CHECK(eep[ESC_BJ_OFF_BEACON_STRENGTH] == 80u, "eeprom beacon 80");
    CHECK(eep[ESC_BJ_OFF_BEACON_DELAY] == 4u, "eeprom beacon delay 4");
    CHECK(eep[ESC_BJ_OFF_DEMAG_COMPENSATION] == 2u, "eeprom demag 2");
    CHECK(eep[ESC_BJ_OFF_TEMPERATURE_PROTECTION] == 0u, "eeprom temp 0");
    CHECK(eep[ESC_BJ_OFF_BRAKE_ON_STOP] == 0u, "eeprom brake_on_stop 0");
    CHECK(eep[ESC_BJ_OFF_LED_CONTROL] == 0u, "eeprom led 0");
    CHECK(eep[ESC_BJ_OFF_POWER_RATING] == 2u, "eeprom power rating 2");
    CHECK(eep[ESC_BJ_OFF_SAFETY_ARM_EDT] == 0u, "eeprom safety arm 0");
    CHECK(memcmp(eep + ESC_BJ_OFF_LAYOUT_TAG, "#G_H_30#        ", 16u) == 0,
          "eeprom layout tag #G_H_30#");
    CHECK(memcmp(eep + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8B21#", 16u) == 0,
          "eeprom MCU tag #BLHELI$EFM8B21#");
    CHECK(memcmp(eep + ESC_BJ_OFF_NAME_TAG, "Bluejay", 7u) == 0, "eeprom NAME starts Bluejay");
    CHECK(memcmp(eep + ESC_BJ_OFF_NAME_TAG, "Bluejay (.1 RC1)", 16u) == 0,
          "eeprom NAME tag 16 bytes");
    CHECK(memcmp(eep + ESC_BJ_OFF_STARTUP_MELODY, k_default_melody, sizeof(k_default_melody)) == 0,
          "eeprom melody default");
    CHECK(eep[ESC_BJ_OFF_STARTUP_MELODY + sizeof(k_default_melody)] == 0xFFu,
          "eeprom melody padded 0xFF");
    CHECK(eep[ESC_BJ_OFF_MELODY_WAIT_MS] == 0u && eep[ESC_BJ_OFF_MELODY_WAIT_MS + 1u] == 0u,
          "eeprom melody wait 0");
    CHECK(eep[0xF2u] == 0xFFu && eep[0xFEu] == 0xFFu, "eeprom reserved tail 0xFF");

    esc_bluejay_settings parsed;
    memset(&parsed, 0xAA, sizeof(parsed));
    CHECK(esc_bluejay_parse_eeprom(eep, &parsed) == 1, "parse defaults returns 1");
    CHECK(settings_equal(&parsed, &def), "parse defaults round-trip equal");
    uint8_t eep2[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(&parsed, eep2);
    CHECK(memcmp(eep, eep2, sizeof(eep)) == 0, "build(parse(eeprom)) == eeprom");

    /* Ненулевые значения всех полей. */
    esc_bluejay_settings custom = def;
    custom.pwm_khz_variant = 96u;
    custom.startup_power_min = 200u;
    custom.startup_power_max = 80u;
    custom.commutation_timing = 5u;
    custom.demag_compensation = 3u;
    custom.direction = 4u;
    custom.rpm_power_slope = 13u;
    custom.braking_strength = 123u;
    custom.brake_on_stop = 1u;
    custom.temperature_protection = 7u;
    custom.beep_strength = 12u;
    custom.beacon_strength = 34u;
    custom.beacon_delay = 5u;
    custom.power_rating = 1u;
    custom.safety_arm_edt = 1u;
    custom.led_control = 63u;
    custom.startup_beep = 0u;
    for (size_t i = 0u; i < ESC_BLUEJAY_MELODY_SIZE; i++)
        custom.startup_melody[i] = (uint8_t)(i * 3u + 1u);
    custom.startup_melody_wait_ms = 1234u;
    esc_bluejay_build_eeprom(&custom, eep2);
    CHECK(eep2[ESC_BJ_OFF_PWM_FREQUENCY] == 96u, "custom pwm 96");
    CHECK(eep2[ESC_BJ_OFF_STARTUP_POWER_MIN] == 200u, "custom startup min 200");
    CHECK(eep2[ESC_BJ_OFF_STARTUP_POWER_MAX] == 80u, "custom startup max 80");
    CHECK(eep2[ESC_BJ_OFF_COMMUTATION_TIMING] == 5u, "custom timing 5");
    CHECK(eep2[ESC_BJ_OFF_DEMAG_COMPENSATION] == 3u, "custom demag 3");
    CHECK(eep2[ESC_BJ_OFF_MOTOR_DIRECTION] == 4u, "custom direction 4");
    CHECK(eep2[ESC_BJ_OFF_RPM_POWER_SLOPE] == 13u, "custom slope 13");
    CHECK(eep2[ESC_BJ_OFF_BRAKING_STRENGTH] == 123u, "custom braking 123");
    CHECK(eep2[ESC_BJ_OFF_BRAKE_ON_STOP] == 1u, "custom brake_on_stop 1");
    CHECK(eep2[ESC_BJ_OFF_TEMPERATURE_PROTECTION] == 7u, "custom temp 7");
    CHECK(eep2[ESC_BJ_OFF_BEEP_STRENGTH] == 12u, "custom beep 12");
    CHECK(eep2[ESC_BJ_OFF_BEACON_STRENGTH] == 34u, "custom beacon 34");
    CHECK(eep2[ESC_BJ_OFF_BEACON_DELAY] == 5u, "custom beacon delay 5");
    CHECK(eep2[ESC_BJ_OFF_POWER_RATING] == 1u, "custom power rating 1");
    CHECK(eep2[ESC_BJ_OFF_SAFETY_ARM_EDT] == 1u, "custom safety arm 1");
    CHECK(eep2[ESC_BJ_OFF_LED_CONTROL] == 63u, "custom led 63");
    CHECK(eep2[ESC_BJ_OFF_STARTUP_BEEP] == 0u, "custom startup beep 0");
    CHECK(eep2[ESC_BJ_OFF_MELODY_WAIT_MS] == (uint8_t)(1234u & 0xFFu) &&
              eep2[ESC_BJ_OFF_MELODY_WAIT_MS + 1u] == (uint8_t)(1234u >> 8),
          "custom melody wait LE 1234");
    CHECK(esc_bluejay_parse_eeprom(eep2, &parsed) == 1, "parse custom returns 1");
    CHECK(settings_equal(&parsed, &custom), "custom settings round-trip equal");
    uint8_t eep3[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(&parsed, eep3);
    CHECK(memcmp(eep2, eep3, sizeof(eep2)) == 0, "custom build(parse(eeprom)) == eeprom");

    /* Клампы. */
    esc_bluejay_settings bad;
    esc_bluejay_settings_defaults(&bad);
    bad.pwm_khz_variant = 33u;
    bad.startup_power_max = 200u;
    bad.commutation_timing = 0u;
    bad.demag_compensation = 9u;
    bad.direction = 0u;
    bad.rpm_power_slope = 99u;
    bad.beacon_delay = 0u;
    bad.temperature_protection = 11u;
    bad.power_rating = 0u;
    bad.led_control = 200u;
    bad.brake_on_stop = 7u;
    bad.safety_arm_edt = 5u;
    bad.startup_beep = 9u;
    const int clamped = esc_bluejay_clamp_settings(&bad);
    CHECK(clamped > 0, "clamp reports changed fields");
    CHECK(bad.pwm_khz_variant == 48u, "clamp pwm invalid -> 48");
    CHECK(bad.startup_power_max == 80u, "clamp startup max <= 80");
    CHECK(bad.commutation_timing == 1u, "clamp timing 1..5");
    CHECK(bad.demag_compensation == 3u, "clamp demag 1..3");
    CHECK(bad.direction == 1u, "clamp direction 1..4");
    CHECK(bad.rpm_power_slope == 13u, "clamp slope <= 13");
    CHECK(bad.beacon_delay == 1u, "clamp beacon delay 1..5");
    CHECK(bad.temperature_protection == 7u, "clamp temp <= 7");
    CHECK(bad.power_rating == 1u, "clamp power rating 1..2");
    CHECK(bad.led_control == 63u, "clamp led <= 63");
    CHECK(bad.brake_on_stop == 1u && bad.safety_arm_edt == 1u && bad.startup_beep == 1u,
          "normalize bool fields");
    CHECK(esc_bluejay_clamp_settings(&def) == 0, "clamp defaults reports no changes");
    uint8_t eep_clamped[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(&bad, eep_clamped);
    CHECK(eep_clamped[ESC_BJ_OFF_STARTUP_POWER_MAX] <= 80u, "build clamps startup max");
    CHECK(eep_clamped[ESC_BJ_OFF_RPM_POWER_SLOPE] <= 13u, "build clamps slope");

    /* NULL settings -> дефолты. */
    uint8_t eep_null[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(NULL, eep_null);
    CHECK(memcmp(eep_null, eep, sizeof(eep)) == 0, "build(NULL) == defaults");

    /* Неизвестная ревизия / мусор. */
    uint8_t unknown[ESC_BLUEJAY_EEPROM_SIZE];
    memcpy(unknown, eep, sizeof(unknown));
    unknown[ESC_BJ_OFF_LAYOUT_REVISION] = 207u;
    esc_bluejay_settings up;
    memset(&up, 0x55, sizeof(up));
    CHECK(esc_bluejay_parse_eeprom(unknown, &up) == 0, "unknown layout 207 -> 0");
    CHECK(settings_equal(&up, &def), "unknown layout -> defaults");
    memset(unknown, 0xFF, sizeof(unknown));
    CHECK(esc_bluejay_parse_eeprom(unknown, &up) == 0, "0xFF garbage -> 0/defaults");
    CHECK(settings_equal(&up, &def), "garbage -> defaults");
    CHECK(esc_bluejay_parse_eeprom(NULL, &up) == -1, "parse NULL bytes -> -1");
    CHECK(esc_bluejay_parse_eeprom(eep, NULL) == -1, "parse NULL out -> -1");
}

static void test_protocol_basic(void) {
    printf("-- 4-way framing, commands, CRC/ACK, garbage, partial, backpressure --\n");
    esc_4way_engine eng;
    esc_engine_init(&eng, NULL, 4u);
    CHECK(esc_engine_esc_count(&eng) == 4u, "engine init 4 ESCs");
    CHECK(eng.interface_mode == ESC_4WAY_INTERFACE_MODE_SILBLB, "interface mode 1 (SiLBLB)");

    frame_reply r;
    uint8_t p0 = 0u;
    CHECK(do_param1(&eng, ESC_4WAY_CMD_TEST_ALIVE, 0x1234u, p0, &r), "TestAlive reply valid");
    CHECK(r.cmd == ESC_4WAY_CMD_TEST_ALIVE && r.ack == ESC_4WAY_ACK_OK && r.payload_len == 1u &&
              r.payload[0] == 0u && r.addr_h == 0x12u && r.addr_l == 0x34u,
          "TestAlive echo cmd/addr + dummy payload");

    CHECK(do_param1(&eng, ESC_4WAY_CMD_PROTOCOL_GET_VERSION, 0u, p0, &r), "GetVersion reply");
    CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 1u && r.payload[0] == 108u,
          "ProtocolGetVersion = 108");

    CHECK(do_param1(&eng, ESC_4WAY_CMD_INTERFACE_GET_NAME, 0u, p0, &r), "GetName reply");
    CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 10u &&
              memcmp(r.payload, "m4wFCIntf", 10u) == 0,
          "InterfaceGetName = m4wFCIntf");

    CHECK(do_param1(&eng, ESC_4WAY_CMD_INTERFACE_GET_VERSION, 0u, p0, &r), "IfaceGetVersion reply");
    CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 2u && r.payload[0] == 0xC8u &&
              r.payload[1] == 0x06u,
          "InterfaceGetVersion = 20006 (C8 06)");

    CHECK(do_param1(&eng, ESC_4WAY_CMD_INTERFACE_SET_MODE, 0u, 1u, &r), "SetMode(1) reply");
    CHECK(r.ack == ESC_4WAY_ACK_OK, "SetMode(1) OK");
    CHECK(do_param1(&eng, ESC_4WAY_CMD_INTERFACE_SET_MODE, 0u, 2u, &r), "SetMode(2) reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_PARAM, "SetMode(2) INVALID_PARAM");

    CHECK(do_param1(&eng, 0x36u, 0u, 0u, &r), "unknown cmd 0x36 reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD && r.payload_len == 1u, "0x36 INVALID_CMD");
    CHECK(do_param1(&eng, 0x41u, 0u, 0u, &r), "unknown cmd 0x41 reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD, "0x41 INVALID_CMD");
    CHECK(eng.frames_other >= 2u, "frames_other counted");

    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_ERASE_ALL, 0u, 0u, &r), "EraseAll reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD, "EraseAll INVALID_CMD (SiLabs)");
    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_READ_EEPROM, 0u, 0u, &r), "ReadEEprom reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD, "ReadEEprom INVALID_CMD (SiLabs)");
    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_WRITE_EEPROM, 0u, 0u, &r), "WriteEEprom reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD, "WriteEEprom INVALID_CMD (SiLabs)");
    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_VERIFY, 0u, 0u, &r), "DeviceVerify reply");
    CHECK(r.ack == ESC_4WAY_ACK_INVALID_CMD, "DeviceVerify INVALID_CMD");
    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_C2CK_LOW, 0u, 0u, &r), "C2CK_LOW reply");
    CHECK(r.ack == ESC_4WAY_ACK_OK, "C2CK_LOW OK");

    /* Битый CRC -> ACK 0x03, затем парсер восстанавливается. */
    {
        uint8_t req[16];
        uint8_t out[128];
        const size_t rlen = make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0x0102u, &p0, 1u, req);
        req[rlen - 1u] ^= 0xFFu;
        const size_t olen = esc_engine_exchange(&eng, req, rlen, out, sizeof(out));
        frame_reply bad;
        CHECK(olen > 0u && parse_reply(out, olen, &bad) == olen, "invalid CRC reply parses");
        CHECK(bad.cmd == ESC_4WAY_CMD_TEST_ALIVE && bad.ack == ESC_4WAY_ACK_INVALID_CRC &&
                  bad.payload_len == 1u && bad.payload[0] == 0u && bad.addr_h == 0x01u &&
                  bad.addr_l == 0x02u,
              "invalid CRC -> ACK 0x03 echo cmd/addr");
        CHECK(eng.frames_crc_errors == 1u, "crc error counter");
    }
    CHECK(do_param1(&eng, ESC_4WAY_CMD_TEST_ALIVE, 0u, p0, &r) && r.ack == ESC_4WAY_ACK_OK,
          "valid frame after CRC error");

    /* Мусор до кадра игнорируется. */
    {
        uint8_t buf[64];
        uint8_t out[128];
        const uint8_t garbage[4] = {0x00u, 0x11u, 0x55u, 0xFFu};
        memcpy(buf, garbage, sizeof(garbage));
        const size_t rlen =
            make_frame(ESC_4WAY_CMD_PROTOCOL_GET_VERSION, 0u, &p0, 1u, buf + sizeof(garbage));
        const size_t olen =
            esc_engine_exchange(&eng, buf, sizeof(garbage) + rlen, out, sizeof(out));
        frame_reply gr;
        CHECK(olen > 0u && parse_reply(out, olen, &gr) == olen, "garbage skipped, reply parses");
        CHECK(gr.cmd == ESC_4WAY_CMD_PROTOCOL_GET_VERSION && gr.ack == ESC_4WAY_ACK_OK &&
                  gr.payload[0] == 108u,
              "garbage skipped, valid reply");
    }

    /* Частичный кадр побайтово. */
    {
        uint8_t req[16];
        uint8_t out[128];
        uint8_t single[16];
        const size_t rlen = make_frame(ESC_4WAY_CMD_INTERFACE_GET_VERSION, 0u, &p0, 1u, req);
        size_t got = 0u;
        for (size_t i = 0u; i < rlen; i++) {
            const size_t n = esc_engine_exchange(&eng, &req[i], 1u, single, sizeof(single));
            if (i + 1u < rlen)
                CHECK(n == 0u, "no reply before frame complete");
            got += n;
            if (n > 0u)
                memcpy(out + got - n, single, n);
        }
        frame_reply pr;
        CHECK(got > 0u && parse_reply(out, got, &pr) == got, "partial frame reply parses");
        CHECK(pr.cmd == ESC_4WAY_CMD_INTERFACE_GET_VERSION && pr.payload[0] == 0xC8u &&
                  pr.payload[1] == 0x06u,
              "partial byte-by-byte reply correct");
    }

    /* Два кадра в одном чанке. */
    {
        uint8_t buf[64];
        uint8_t out[256];
        size_t off = make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, buf);
        off += make_frame(ESC_4WAY_CMD_PROTOCOL_GET_VERSION, 0u, &p0, 1u, buf + off);
        const size_t olen = esc_engine_exchange(&eng, buf, off, out, sizeof(out));
        frame_reply r1, r2;
        const size_t u1 = parse_reply(out, olen, &r1);
        const size_t u2 = u1 > 0u ? parse_reply(out + u1, olen - u1, &r2) : 0u;
        CHECK(u1 > 0u && u2 > 0u && u1 + u2 == olen, "two replies in one chunk parse");
        CHECK(r1.cmd == ESC_4WAY_CMD_TEST_ALIVE && r2.cmd == ESC_4WAY_CMD_PROTOCOL_GET_VERSION &&
                  r2.payload[0] == 108u,
              "two replies order/content");
    }

    /* InterfaceExit: ответ + флаг выхода + сброс ожидания следующего кадра. */
    {
        uint8_t req[16];
        uint8_t out[128];
        const size_t rlen = make_frame(ESC_4WAY_CMD_INTERFACE_EXIT, 0u, &p0, 1u, req);
        const size_t olen = esc_engine_exchange(&eng, req, rlen, out, sizeof(out));
        frame_reply er;
        CHECK(olen > 0u && parse_reply(out, olen, &er) == olen, "InterfaceExit reply parses");
        CHECK(er.cmd == ESC_4WAY_CMD_INTERFACE_EXIT && er.ack == ESC_4WAY_ACK_OK &&
                  er.payload_len == 1u,
              "InterfaceExit ACK OK");
        CHECK(esc_engine_take_exit(&eng) == 1, "InterfaceExit sets exit flag");
        CHECK(esc_engine_take_exit(&eng) == 0, "exit flag consumed once");
        CHECK(eng.exits == 1u, "exits counter");
        CHECK(eng.selected_esc == 0u && eng.device_connected == 0u, "InterfaceExit resets session");
    }

    /* InterfaceExit посреди чанка: остаток не потребляется движком. */
    {
        uint8_t buf[64];
        uint8_t out[128];
        size_t off = make_frame(ESC_4WAY_CMD_INTERFACE_EXIT, 0u, &p0, 1u, buf);
        const uint8_t tail[3] = {0x24u, 0x4Du, 0x3Cu};
        memcpy(buf + off, tail, sizeof(tail));
        off += sizeof(tail);
        const size_t olen = esc_engine_exchange(&eng, buf, off, out, sizeof(out));
        CHECK(olen > 0u && parse_reply(out, olen, &r) == olen, "exit mid-chunk reply parses");
        CHECK(esc_engine_take_exit(&eng) == 1, "exit flag set mid-chunk");
    }

    /* Backpressure: без poll очередь заполняется, rx возвращает < len. */
    {
        esc_4way_engine bp;
        esc_engine_init(&bp, NULL, 4u);
        enum { NREQ = 200 };
        uint8_t reqs[NREQ * 8];
        for (int i = 0; i < NREQ; i++)
            (void)make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, reqs + (size_t)i * 8u);
        size_t off = 0u;
        size_t total_out = 0u;
        int saw_backpressure = 0;
        uint8_t out[2048];
        for (int guard = 0; guard < 2000 && (off < sizeof(reqs) || bp.tx_len > 0u); guard++) {
            if (off < sizeof(reqs)) {
                const size_t remaining = sizeof(reqs) - off;
                const size_t acc = esc_engine_rx(&bp, reqs + off, remaining);
                off += acc;
                if (acc < remaining)
                    saw_backpressure = 1;
            }
            total_out += esc_engine_poll(&bp, out, sizeof(out));
        }
        CHECK(saw_backpressure, "rx backpressure when tx queue full");
        CHECK(bp.tx_len <= ESC_4WAY_ENGINE_TX_CAP, "tx queue bounded");
        CHECK(off == sizeof(reqs), "all requests consumed after polling");
        CHECK(bp.frames_ok == (uint32_t)NREQ, "all requests processed");
        CHECK(total_out == (size_t)NREQ * 9u, "all replies emitted (200 x 9 bytes)");
    }
}

static void test_channels_and_memory(void) {
    printf("-- 4 channels, DeviceInfo, EEPROM read/write/page erase/reset --\n");
    esc_4way_engine eng;
    esc_engine_init(&eng, NULL, 4u);
    esc_bluejay_settings def;
    esc_bluejay_settings_defaults(&def);
    uint8_t baseline[ESC_BLUEJAY_EEPROM_SIZE];
    uint8_t baseline_esc1[ESC_BLUEJAY_EEPROM_SIZE];
    CHECK(esc_engine_get_eeprom(&eng, 0u, baseline) == 1, "get_eeprom ESC0");
    memcpy(baseline_esc1, baseline, sizeof(baseline_esc1));
    for (uint8_t i = 1u; i < 4u; i++) {
        uint8_t other[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, i, other) == 1 &&
                  memcmp(other, baseline, sizeof(other)) == 0,
              "all ESC EEPROM identical initially");
    }
    CHECK(esc_engine_get_eeprom(&eng, 4u, baseline) == -1, "get_eeprom bad index -1");
    CHECK(esc_engine_get_settings(&eng, 4u, &(esc_bluejay_settings){0}) == -1,
          "get_settings bad index -1");

    /* DeviceRead до DeviceInitFlash -> ошибка. */
    frame_reply r;
    CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, 0xFFu, &r),
          "read before init reply parses");
    CHECK(r.ack == ESC_4WAY_ACK_GENERAL_ERROR, "read before init -> GENERAL_ERROR");

    /* DeviceInitFlash для каналов 0..3. */
    for (uint8_t ch = 0u; ch < 4u; ch++) {
        uint8_t p = ch;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 4u && r.payload[0] == 0xB2u &&
                  r.payload[1] == 0xE8u && r.payload[2] == 0u && r.payload[3] == 1u,
              "DeviceInfo EFM8BB21 LE + input 0 + mode 1");
        CHECK(eng.selected_esc == ch, "selected_esc updated by initFlash");
    }
    {
        uint8_t p = 4u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash ch4 reply");
        CHECK(r.ack == ESC_4WAY_ACK_INVALID_CHANNEL && r.payload_len == 1u,
              "initFlash ch4 INVALID_CHANNEL");
        p = 0xFFu;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r),
              "initFlash ch255 reply");
        CHECK(r.ack == ESC_4WAY_ACK_INVALID_CHANNEL, "initFlash ch255 INVALID_CHANNEL");
    }

    /* BB1-сигнатура по индексу. */
    CHECK(esc_engine_set_signature(&eng, 1u, ESC_4WAY_SIGNATURE_EFM8BB1) == 1, "set sig BB1 ESC1");
    CHECK(esc_engine_signature(&eng, 1u) == ESC_4WAY_SIGNATURE_EFM8BB1, "get sig BB1 ESC1");
    CHECK(esc_engine_signature(&eng, 2u) == ESC_4WAY_SIGNATURE_EFM8BB2, "ESC2 still BB2");
    {
        uint8_t p = 1u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash BB1 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload[0] == 0xB1u && r.payload[1] == 0xE8u &&
                  r.payload[3] == 1u,
              "BB1 DeviceInfo sig E8B1 LE");
        uint8_t eep1[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 1u, eep1) == 1, "get eeprom ESC1");
        CHECK(memcmp(eep1 + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8B11#", 16u) == 0,
              "BB1 MCU tag EFM8B11");
        CHECK(memcmp(eep1 + ESC_BJ_OFF_NAME_TAG, "Bluejay", 7u) == 0, "BB1 NAME still Bluejay");
        uint8_t eep0[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, eep0) == 1 &&
                  memcmp(eep0 + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8B21#", 16u) == 0,
              "ESC0 MCU tag still BB2");
        memcpy(baseline_esc1, baseline, sizeof(baseline_esc1));
        memcpy(baseline_esc1 + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8B11#", 16u);
    }

    /* DeviceRead EEPROM 255 Б и 256 Б (LEN=0). */
    {
        uint8_t p = 0u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash ESC0 again");
        const uint8_t len255 = 0xFFu;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len255, 1u, &r),
              "read 255 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 255u && r.raw_len == 0xFFu,
              "read 255: ACK OK, len 255");
        uint8_t eep0[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, eep0) == 1, "get eeprom ESC0");
        CHECK(memcmp(r.payload, eep0, 255u) == 0, "read 255 payload == EEPROM");
        CHECK(r.payload[ESC_BJ_OFF_LAYOUT_REVISION] == 208u, "read EEPROM layout 208");
        CHECK(memcmp(r.payload + ESC_BJ_OFF_NAME_TAG, "Bluejay", 7u) == 0,
              "read EEPROM NAME starts Bluejay");
        CHECK(r.payload[ESC_BJ_OFF_STARTUP_POWER_MIN] == 21u &&
                  r.payload[ESC_BJ_OFF_STARTUP_POWER_MAX] == 5u,
              "read EEPROM defaults min/max");

        const uint8_t len0 = 0u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len0, 1u, &r),
              "read 256 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 256u && r.raw_len == 0u,
              "read 256: LEN=0 in response, 256 payload");
        CHECK(memcmp(r.payload, eep0, 255u) == 0 && r.payload[255] == 0xFFu,
              "read 256 includes EEPROM + 0xFF past end");
    }

    /* Чтение вне EEPROM-области -> 0xFF. */
    {
        const uint8_t len16 = 16u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, 0x0000u, &len16, 1u, &r), "read 0x0000 reply");
        uint8_t allff = 1u;
        for (size_t i = 0u; i < r.payload_len; i++)
            if (r.payload[i] != 0xFFu)
                allff = 0u;
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 16u && allff,
              "read flash 0x0000 -> 0xFF-filled");
        const uint8_t len32 = 32u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, 0x1AF0u, &len32, 1u, &r),
              "read span 0x1AF0 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 32u, "read span len 32");
        uint8_t eep0[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, eep0) == 1, "get eeprom ESC0 span");
        CHECK(memcmp(r.payload, eep0 + 0xF0u, 15u) == 0, "span 0x1AF0..0x1AFE from EEPROM");
        CHECK(r.payload[15] == 0xFFu && r.payload[31] == 0xFFu, "span past 0x1AFF = 0xFF");
    }

    /* PageErase 0x0D -> 512 Б 0xFF (виртуальный EEPROM полностью 0xFF). */
    {
        uint8_t p = ESC_4WAY_EEPROM_PAGE;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_PAGE_ERASE, 0u, &p, 1u, &r), "PageErase reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK, "PageErase 0x0D OK");
        CHECK(r.addr_h == 0x1Au && r.addr_l == 0x00u, "PageErase response addr = page<<1");
        uint8_t erased[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, erased) == 1, "get erased eeprom");
        uint8_t allff = 1u;
        for (size_t i = 0u; i < ESC_BLUEJAY_EEPROM_SIZE; i++)
            if (erased[i] != 0xFFu)
                allff = 0u;
        CHECK(allff, "PageErase 0x0D fills EEPROM 0xFF");
        esc_bluejay_settings s;
        CHECK(esc_engine_get_settings(&eng, 0u, &s) == 0, "erased EEPROM -> unknown layout (0)");
        esc_bluejay_settings def;
        esc_bluejay_settings_defaults(&def);
        CHECK(settings_equal(&s, &def), "erased -> defaults");
    }
    {
        uint8_t p = 0x20u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_PAGE_ERASE, 0u, &p, 1u, &r), "PageErase bad reply");
        CHECK(r.ack == ESC_4WAY_ACK_INVALID_PARAM, "PageErase page>=16 INVALID_PARAM");
        p = 0x00u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_PAGE_ERASE, 0u, &p, 1u, &r),
              "PageErase page0 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK, "PageErase page0 OK (no firmware stored)");
    }

    /* Запись новых настроек в ESC0 через DeviceWrite + readback. */
    esc_bluejay_settings custom;
    esc_bluejay_settings_defaults(&custom);
    custom.startup_power_min = 33u;
    custom.startup_power_max = 7u;
    custom.direction = 2u;
    custom.braking_strength = 100u;
    custom.temperature_protection = 5u;
    custom.beep_strength = 55u;
    custom.startup_melody[0] = 9u;
    custom.startup_melody_wait_ms = 777u;
    uint8_t custom_eep[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(&custom, custom_eep);
    {
        uint8_t p = 0u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash ESC0 write");
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_WRITE, ESC_4WAY_EEPROM_BASE, custom_eep, 255u, &r),
              "DeviceWrite 255 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && r.payload_len == 1u, "DeviceWrite 255 ACK OK");
        const uint8_t len255 = 0xFFu;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len255, 1u, &r),
              "DeviceRead readback reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && memcmp(r.payload, custom_eep, 255u) == 0,
              "DeviceWrite/readback byte-exact");
        esc_bluejay_settings got;
        CHECK(esc_engine_get_settings(&eng, 0u, &got) == 1, "get_settings after DeviceWrite");
        CHECK(settings_equal(&got, &custom), "get_settings reflects DeviceWrite");
        esc_bluejay_settings other;
        CHECK(esc_engine_get_settings(&eng, 1u, &other) == 1 && settings_equal(&other, &def) &&
                  other.startup_power_min == 21u,
              "ESC1 unaffected by ESC0 write");
    }

    /* Ошибки записи: 256 Б (LEN=0) за пределы 255, вне области, частичное. */
    {
        uint8_t big[256];
        memset(big, 0x11, sizeof(big));
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_WRITE, ESC_4WAY_EEPROM_BASE, big, 256u, &r),
              "DeviceWrite 256 reply");
        CHECK(r.ack == ESC_4WAY_ACK_GENERAL_ERROR, "DeviceWrite 256 at 0x1A00 -> GENERAL_ERROR");
        uint8_t small[4] = {1u, 2u, 3u, 4u};
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_WRITE, 0x1000u, small, 4u, &r),
              "DeviceWrite 0x1000 reply");
        CHECK(r.ack == ESC_4WAY_ACK_GENERAL_ERROR, "DeviceWrite outside EEPROM -> GENERAL_ERROR");
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_WRITE, 0x1AF0u, small, 32u, &r),
              "DeviceWrite overflow reply");
        CHECK(r.ack == ESC_4WAY_ACK_GENERAL_ERROR, "DeviceWrite crossing end -> GENERAL_ERROR");
        const uint8_t len255 = 0xFFu;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len255, 1u, &r),
              "readback after failed writes");
        CHECK(memcmp(r.payload, custom_eep, 255u) == 0, "EEPROM unchanged by failed writes");
    }

    /* Запись в ESC2 не меняет ESC0/ESC1/ESC3; DeviceReset. */
    {
        uint8_t p = 2u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &p, 1u, &r), "initFlash ESC2");
        uint8_t eep2[ESC_BLUEJAY_EEPROM_SIZE];
        esc_bluejay_build_eeprom(&custom, eep2);
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_WRITE, ESC_4WAY_EEPROM_BASE, eep2, 255u, &r) &&
                  r.ack == ESC_4WAY_ACK_OK,
              "write ESC2");
        uint8_t tmp[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, tmp) == 1 &&
                  memcmp(tmp, custom_eep, sizeof(tmp)) == 0,
              "ESC0 unchanged by ESC2 write");
        CHECK(esc_engine_get_eeprom(&eng, 1u, tmp) == 1 &&
                  memcmp(tmp, baseline_esc1, sizeof(tmp)) == 0,
              "ESC1 unchanged by ESC2 write");
        CHECK(esc_engine_get_eeprom(&eng, 3u, tmp) == 1 && memcmp(tmp, baseline, sizeof(tmp)) == 0,
              "ESC3 unchanged by ESC2 write");

        p = 2u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_RESET, 0u, &p, 1u, &r), "DeviceReset ch2 reply");
        CHECK(r.ack == ESC_4WAY_ACK_OK && eng.selected_esc == 2u && eng.device_connected == 0u &&
                  eng.initialized[2] == 0u,
              "DeviceReset selects channel, clears connected/initialized");
        p = 4u;
        CHECK(do_cmd(&eng, ESC_4WAY_CMD_DEVICE_RESET, 0u, &p, 1u, &r), "DeviceReset ch4 reply");
        CHECK(r.ack == ESC_4WAY_ACK_INVALID_CHANNEL, "DeviceReset ch4 INVALID_CHANNEL");
        CHECK(do_param1(&eng, ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, 0xFFu, &r) &&
                  r.ack == ESC_4WAY_ACK_GENERAL_ERROR,
              "read after DeviceReset requires InitFlash");
    }

    /* Настройки через set_settings / get_settings и кламп при записи. */
    {
        esc_bluejay_settings s;
        esc_bluejay_settings_defaults(&s);
        s.startup_power_max = 200u;
        s.rpm_power_slope = 99u;
        CHECK(esc_engine_set_settings(&eng, 3u, &s) == 1, "set_settings ESC3");
        esc_bluejay_settings g;
        CHECK(esc_engine_get_settings(&eng, 3u, &g) == 1, "get_settings ESC3");
        CHECK(g.startup_power_max == 80u && g.rpm_power_slope == 13u,
              "set_settings clamps before EEPROM");
        CHECK(esc_engine_set_settings(&eng, 4u, &s) == -1, "set_settings bad index -1");
    }
}

static size_t run_script(esc_4way_engine *e, const uint8_t *script, size_t slen, uint8_t *out,
                         size_t out_cap) {
    size_t off = 0u;
    size_t got = 0u;
    for (int guard = 0; guard < 2000 && (off < slen || e->tx_len > 0u); guard++) {
        if (off < slen) {
            const size_t acc = esc_engine_rx(e, script + off, slen - off);
            off += acc;
        }
        if (got < out_cap)
            got += esc_engine_poll(e, out + got, out_cap - got);
    }
    return got;
}

static void test_len0_and_determinism(void) {
    printf("-- LEN=0 request, reset_session, determinism --\n");
    esc_4way_engine eng;
    esc_engine_init(&eng, NULL, 4u);
    /* Запрос с LEN=0 (256 байт payload), например TestAlive с 256 Б. */
    {
        uint8_t params[256];
        uint8_t req[264];
        uint8_t out[1024];
        memset(params, 0, sizeof(params));
        const size_t rlen = make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0x2222u, params, 256u, req);
        CHECK(req[4] == 0u && rlen == 263u, "request LEN=0 encodes 256-byte payload");
        /* Неполный кадр LEN=0 не отвечает. */
        size_t got = esc_engine_exchange(&eng, req, 100u, out, sizeof(out));
        CHECK(got == 0u, "partial LEN=0 frame no reply");
        got = esc_engine_exchange(&eng, req + 100u, rlen - 100u, out, sizeof(out));
        frame_reply r;
        CHECK(got > 0u && parse_reply(out, got, &r) == got, "LEN=0 frame reply parses after rest");
        CHECK(r.cmd == ESC_4WAY_CMD_TEST_ALIVE && r.ack == ESC_4WAY_ACK_OK && r.addr_h == 0x22u &&
                  r.addr_l == 0x22u,
              "LEN=0 256-byte payload request processed");
    }
    /* reset_session очищает парсер/сеанс и очередь, EEPROM сохраняет. */
    {
        uint8_t eep_before[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, eep_before) == 1, "eeprom before reset_session");
        uint8_t partial[3] = {0x2Fu, 0x30u, 0x00u};
        (void)esc_engine_rx(&eng, partial, sizeof(partial));
        CHECK(eng.rx_len == 3u, "partial rx buffered");
        uint8_t p = 0u;
        (void)esc_engine_rx(&eng, (const uint8_t *)&p, 0u);
        esc_engine_reset_session(&eng);
        CHECK(eng.rx_len == 0u && eng.tx_len == 0u && eng.selected_esc == 0u &&
                  eng.device_connected == 0u,
              "reset_session clears buffers/session");
        uint8_t eep_after[ESC_BLUEJAY_EEPROM_SIZE];
        CHECK(esc_engine_get_eeprom(&eng, 0u, eep_after) == 1 &&
                  memcmp(eep_before, eep_after, sizeof(eep_before)) == 0,
              "reset_session keeps EEPROM");
        CHECK(esc_engine_rx(NULL, partial, sizeof(partial)) == 0u, "rx NULL engine = 0");
        CHECK(esc_engine_poll(&eng, NULL, 10u) == 0u, "poll NULL out = 0");
        CHECK(esc_engine_poll(&eng, eep_after, 0u) == 0u, "poll cap 0 = 0");
    }

    /* Детерминизм: два независимых прогона байт-в-байт. */
    {
        esc_4way_engine a, b;
        esc_bluejay_settings sets[4];
        esc_bluejay_settings_defaults(&sets[0]);
        esc_bluejay_settings_defaults(&sets[1]);
        sets[1].direction = 3u;
        sets[1].startup_power_max = 12u;
        esc_bluejay_settings_defaults(&sets[2]);
        sets[2].startup_melody_wait_ms = 500u;
        esc_bluejay_settings_defaults(&sets[3]);
        sets[3].rpm_power_slope = 0u;
        esc_engine_init(&a, sets, 4u);
        esc_engine_init(&b, sets, 4u);

        uint8_t script[4096];
        size_t slen = 0u;
        size_t n;
        uint8_t p0 = 0u;
        n = make_frame(ESC_4WAY_CMD_TEST_ALIVE, 0u, &p0, 1u, script + slen);
        slen += n;
        n = make_frame(ESC_4WAY_CMD_PROTOCOL_GET_VERSION, 0u, &p0, 1u, script + slen);
        slen += n;
        uint8_t ch = 1u;
        n = make_frame(ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &ch, 1u, script + slen);
        slen += n;
        const uint8_t len255 = 0xFFu;
        n = make_frame(ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len255, 1u, script + slen);
        slen += n;
        uint8_t page = ESC_4WAY_EEPROM_PAGE;
        n = make_frame(ESC_4WAY_CMD_DEVICE_PAGE_ERASE, 0u, &page, 1u, script + slen);
        slen += n;
        esc_bluejay_settings custom;
        esc_bluejay_settings_defaults(&custom);
        custom.beep_strength = 77u;
        custom.direction = 4u;
        uint8_t custom_eep[ESC_BLUEJAY_EEPROM_SIZE];
        esc_bluejay_build_eeprom(&custom, custom_eep);
        n = make_frame(ESC_4WAY_CMD_DEVICE_WRITE, ESC_4WAY_EEPROM_BASE, custom_eep, 255u,
                       script + slen);
        slen += n;
        n = make_frame(ESC_4WAY_CMD_DEVICE_READ, ESC_4WAY_EEPROM_BASE, &len255, 1u, script + slen);
        slen += n;
        /* Битый кадр посреди сценария. */
        n = make_frame(ESC_4WAY_CMD_INTERFACE_GET_NAME, 0u, &p0, 1u, script + slen);
        script[slen + n - 1u] ^= 0x01u;
        slen += n;
        n = make_frame(ESC_4WAY_CMD_INTERFACE_EXIT, 0u, &p0, 1u, script + slen);
        slen += n;
        uint8_t ch2 = 2u;
        n = make_frame(ESC_4WAY_CMD_DEVICE_INIT_FLASH, 0u, &ch2, 1u, script + slen);
        slen += n;
        n = make_frame(ESC_4WAY_CMD_DEVICE_RESET, 0u, &ch2, 1u, script + slen);
        slen += n;

        uint8_t out_a[1024];
        uint8_t out_b[1024];
        const size_t got_a = run_script(&a, script, slen, out_a, sizeof(out_a));
        const size_t got_b = run_script(&b, script, slen, out_b, sizeof(out_b));
        CHECK(got_a > 0u && a.rx_len == 0u && a.tx_len == 0u,
              "determinism: script fully processed");
        CHECK(got_a == got_b, "determinism: same output length");
        CHECK(memcmp(out_a, out_b, got_a) == 0, "determinism: output byte-for-byte equal");
        CHECK(memcmp(&a, &b, sizeof(a)) == 0, "determinism: engine state byte-for-byte equal");
    }
}

int main(void) {
    test_crc();
    test_settings_and_eeprom();
    test_protocol_basic();
    test_channels_and_memory();
    test_len0_and_determinism();
    if (fails != 0) {
        printf("test_esc_4way: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_esc_4way: OK (%d checks)\n", checks);
    return 0;
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* esc_4way_engine.c — T-004-esc_simulation_bluejay: реализация движка
 * виртуальных ESC Bluejay (см. esc_4way_engine.h). Спецификация формата
 * EEPROM/протокола — RESEARCH-002 §4.4-4.6, §5, §6; код независимый,
 * без копирования AGPL/Bluejay. */
#include "esc_4way_engine.h"

#include <string.h>

#define ESC_BJ_MODE_INIT_L 0x55u
#define ESC_BJ_MODE_INIT_H 0xAAu

static const uint8_t k_default_melody[27] = {
    2,  58, 4,  32, 52,  66, 13, 0,  69,  45, 13, 0,  52, 66,
    13, 0,  78, 39, 211, 0,  69, 45, 208, 25, 52, 25, 0,
};

static const char k_layout_tag[] = "#G_H_30#        ";
static const char k_mcu_tag_bb2[] = "#BLHELI$EFM8B21#";
static const char k_mcu_tag_bb1[] = "#BLHELI$EFM8B11#";
static const char k_name_tag[] = "Bluejay (.1 RC1)";

static uint8_t clamp_u8(uint8_t v, uint8_t lo, uint8_t hi) {
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static uint8_t normalize_bool(uint8_t v) {
    return v != 0u ? 1u : 0u;
}

static uint8_t normalize_pwm_khz(uint8_t v) {
    if (v == 24u || v == 48u || v == 96u)
        return v;
    return 48u;
}

uint16_t esc_4way_crc16_update(uint16_t crc, uint8_t byte) {
    crc ^= (uint16_t)((uint16_t)byte << 8);
    for (int i = 0; i < 8; i++) {
        if ((crc & 0x8000u) != 0u)
            crc = (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u);
        else
            crc = (uint16_t)(crc << 1);
    }
    return crc;
}

uint16_t esc_4way_crc16(const uint8_t *data, size_t len) {
    uint16_t crc = 0u;
    if (!data)
        return crc;
    for (size_t i = 0u; i < len; i++)
        crc = esc_4way_crc16_update(crc, data[i]);
    return crc;
}

void esc_bluejay_settings_defaults(esc_bluejay_settings *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->pwm_khz_variant = 48u;
    out->startup_power_min = 21u;
    out->startup_power_max = 5u;
    out->commutation_timing = 4u;
    out->demag_compensation = 2u;
    out->direction = 1u;
    out->rpm_power_slope = 9u;
    out->braking_strength = 255u;
    out->brake_on_stop = 0u;
    out->temperature_protection = 0u;
    out->beep_strength = 40u;
    out->beacon_strength = 80u;
    out->beacon_delay = 4u;
    out->power_rating = 2u;
    out->safety_arm_edt = 0u;
    out->led_control = 0u;
    out->startup_beep = 1u;
    memset(out->startup_melody, 0xFF, sizeof(out->startup_melody));
    memcpy(out->startup_melody, k_default_melody, sizeof(k_default_melody));
    out->startup_melody_wait_ms = 0u;
}

int esc_bluejay_clamp_settings(esc_bluejay_settings *s) {
    if (!s)
        return 0;
    int changed = 0;
#define CLAMP_FIELD(field, lo, hi)                                                                 \
    do {                                                                                           \
        const uint8_t clamped_ = clamp_u8((s)->field, (uint8_t)(lo), (uint8_t)(hi));               \
        if ((s)->field != clamped_) {                                                              \
            (s)->field = clamped_;                                                                 \
            changed++;                                                                             \
        }                                                                                          \
    } while (0)
#define NORMALIZE_FIELD(field, fn)                                                                 \
    do {                                                                                           \
        const uint8_t normalized_ = (fn)((s)->field);                                              \
        if ((s)->field != normalized_) {                                                           \
            (s)->field = normalized_;                                                              \
            changed++;                                                                             \
        }                                                                                          \
    } while (0)
    NORMALIZE_FIELD(pwm_khz_variant, normalize_pwm_khz);
    CLAMP_FIELD(startup_power_min, 0u, 255u);
    CLAMP_FIELD(startup_power_max, 0u, 80u);
    CLAMP_FIELD(commutation_timing, 1u, 5u);
    CLAMP_FIELD(demag_compensation, 1u, 3u);
    CLAMP_FIELD(direction, 1u, 4u);
    CLAMP_FIELD(rpm_power_slope, 0u, 13u);
    CLAMP_FIELD(braking_strength, 0u, 255u);
    NORMALIZE_FIELD(brake_on_stop, normalize_bool);
    CLAMP_FIELD(temperature_protection, 0u, 7u);
    CLAMP_FIELD(beep_strength, 0u, 255u);
    CLAMP_FIELD(beacon_strength, 0u, 255u);
    CLAMP_FIELD(beacon_delay, 1u, 5u);
    CLAMP_FIELD(power_rating, 1u, 2u);
    NORMALIZE_FIELD(safety_arm_edt, normalize_bool);
    CLAMP_FIELD(led_control, 0u, 63u);
    NORMALIZE_FIELD(startup_beep, normalize_bool);
#undef CLAMP_FIELD
#undef NORMALIZE_FIELD
    return changed;
}

static void write_tag(uint8_t *out, size_t off, const char *tag) {
    memcpy(out + off, tag, ESC_BJ_TAG_SIZE);
}

static void write_mcu_tag(uint8_t *out, uint16_t signature) {
    if (signature == ESC_4WAY_SIGNATURE_EFM8BB1)
        write_tag(out, ESC_BJ_OFF_MCU_TAG, k_mcu_tag_bb1);
    else
        write_tag(out, ESC_BJ_OFF_MCU_TAG, k_mcu_tag_bb2);
}

void esc_bluejay_build_eeprom(const esc_bluejay_settings *s, uint8_t out[ESC_BLUEJAY_EEPROM_SIZE]) {
    if (!out)
        return;
    esc_bluejay_settings tmp;
    if (s)
        tmp = *s;
    else
        esc_bluejay_settings_defaults(&tmp);
    (void)esc_bluejay_clamp_settings(&tmp);

    /* Резерв и неиспользуемые legacy-поля Bluejay v0.21 — 0xFF. */
    memset(out, 0xFF, ESC_BLUEJAY_EEPROM_SIZE);
    out[ESC_BJ_OFF_MAIN_REVISION] = ESC_BLUEJAY_FW_MAIN_REVISION;
    out[ESC_BJ_OFF_SUB_REVISION] = ESC_BLUEJAY_FW_SUB_REVISION;
    out[ESC_BJ_OFF_LAYOUT_REVISION] = ESC_BLUEJAY_LAYOUT_REVISION;
    out[ESC_BJ_OFF_STARTUP_POWER_MIN] = tmp.startup_power_min;
    out[ESC_BJ_OFF_STARTUP_BEEP] = tmp.startup_beep;
    out[ESC_BJ_OFF_STARTUP_POWER_MAX] = tmp.startup_power_max;
    out[ESC_BJ_OFF_RPM_POWER_SLOPE] = tmp.rpm_power_slope;
    out[ESC_BJ_OFF_PWM_FREQUENCY] = tmp.pwm_khz_variant;
    out[ESC_BJ_OFF_MOTOR_DIRECTION] = tmp.direction;
    out[ESC_BJ_OFF_MODE] = ESC_BJ_MODE_INIT_L;
    out[ESC_BJ_OFF_MODE + 1u] = ESC_BJ_MODE_INIT_H;
    out[ESC_BJ_OFF_BRAKING_STRENGTH] = tmp.braking_strength;
    out[ESC_BJ_OFF_COMMUTATION_TIMING] = tmp.commutation_timing;
    out[ESC_BJ_OFF_BEEP_STRENGTH] = tmp.beep_strength;
    out[ESC_BJ_OFF_BEACON_STRENGTH] = tmp.beacon_strength;
    out[ESC_BJ_OFF_BEACON_DELAY] = tmp.beacon_delay;
    out[ESC_BJ_OFF_DEMAG_COMPENSATION] = tmp.demag_compensation;
    out[ESC_BJ_OFF_TEMPERATURE_PROTECTION] = tmp.temperature_protection;
    out[ESC_BJ_OFF_BRAKE_ON_STOP] = tmp.brake_on_stop;
    out[ESC_BJ_OFF_LED_CONTROL] = tmp.led_control;
    out[ESC_BJ_OFF_POWER_RATING] = tmp.power_rating;
    out[ESC_BJ_OFF_SAFETY_ARM_EDT] = tmp.safety_arm_edt;

    write_tag(out, ESC_BJ_OFF_LAYOUT_TAG, k_layout_tag);
    write_mcu_tag(out, ESC_4WAY_SIGNATURE_EFM8BB2);
    write_tag(out, ESC_BJ_OFF_NAME_TAG, k_name_tag);
    memcpy(out + ESC_BJ_OFF_STARTUP_MELODY, tmp.startup_melody, ESC_BLUEJAY_MELODY_SIZE);
    out[ESC_BJ_OFF_MELODY_WAIT_MS] = (uint8_t)(tmp.startup_melody_wait_ms & 0xFFu);
    out[ESC_BJ_OFF_MELODY_WAIT_MS + 1u] = (uint8_t)((tmp.startup_melody_wait_ms >> 8) & 0xFFu);
}

int esc_bluejay_parse_eeprom(const uint8_t bytes[ESC_BLUEJAY_EEPROM_SIZE],
                             esc_bluejay_settings *out) {
    if (!bytes || !out)
        return -1;
    if (bytes[ESC_BJ_OFF_LAYOUT_REVISION] != ESC_BLUEJAY_LAYOUT_REVISION) {
        esc_bluejay_settings_defaults(out);
        return 0;
    }
    memset(out, 0, sizeof(*out));
    out->startup_power_min = bytes[ESC_BJ_OFF_STARTUP_POWER_MIN];
    out->startup_beep = bytes[ESC_BJ_OFF_STARTUP_BEEP];
    out->startup_power_max = bytes[ESC_BJ_OFF_STARTUP_POWER_MAX];
    out->rpm_power_slope = bytes[ESC_BJ_OFF_RPM_POWER_SLOPE];
    out->pwm_khz_variant = bytes[ESC_BJ_OFF_PWM_FREQUENCY];
    out->direction = bytes[ESC_BJ_OFF_MOTOR_DIRECTION];
    out->braking_strength = bytes[ESC_BJ_OFF_BRAKING_STRENGTH];
    out->commutation_timing = bytes[ESC_BJ_OFF_COMMUTATION_TIMING];
    out->beep_strength = bytes[ESC_BJ_OFF_BEEP_STRENGTH];
    out->beacon_strength = bytes[ESC_BJ_OFF_BEACON_STRENGTH];
    out->beacon_delay = bytes[ESC_BJ_OFF_BEACON_DELAY];
    out->demag_compensation = bytes[ESC_BJ_OFF_DEMAG_COMPENSATION];
    out->temperature_protection = bytes[ESC_BJ_OFF_TEMPERATURE_PROTECTION];
    out->brake_on_stop = bytes[ESC_BJ_OFF_BRAKE_ON_STOP];
    out->led_control = bytes[ESC_BJ_OFF_LED_CONTROL];
    out->power_rating = bytes[ESC_BJ_OFF_POWER_RATING];
    out->safety_arm_edt = bytes[ESC_BJ_OFF_SAFETY_ARM_EDT];
    memcpy(out->startup_melody, bytes + ESC_BJ_OFF_STARTUP_MELODY, ESC_BLUEJAY_MELODY_SIZE);
    out->startup_melody_wait_ms =
        (uint16_t)((uint16_t)bytes[ESC_BJ_OFF_MELODY_WAIT_MS] |
                   (uint16_t)((uint16_t)bytes[ESC_BJ_OFF_MELODY_WAIT_MS + 1u] << 8));
    (void)esc_bluejay_clamp_settings(out);
    return 1;
}

void esc_engine_init(esc_4way_engine *e, const esc_bluejay_settings *sets, uint8_t esc_count) {
    if (!e)
        return;
    memset(e, 0, sizeof(*e));
    if (esc_count > (uint8_t)ESC_BLUEJAY_ESC_COUNT)
        esc_count = (uint8_t)ESC_BLUEJAY_ESC_COUNT;
    e->esc_count = esc_count;
    e->interface_mode = ESC_4WAY_INTERFACE_MODE_SILBLB;
    for (uint8_t i = 0u; i < (uint8_t)ESC_BLUEJAY_ESC_COUNT; i++) {
        e->signature[i] = ESC_4WAY_SIGNATURE_EFM8BB2;
        esc_bluejay_settings tmp;
        if (sets && i < esc_count)
            tmp = sets[i];
        else
            esc_bluejay_settings_defaults(&tmp);
        esc_bluejay_build_eeprom(&tmp, e->eeprom[i]);
    }
}

void esc_engine_reset_session(esc_4way_engine *e) {
    if (!e)
        return;
    e->selected_esc = 0u;
    e->device_connected = 0u;
    memset(e->initialized, 0, sizeof(e->initialized));
    e->exit_pending = 0u;
    e->rx_len = 0u;
    e->tx_len = 0u;
}

uint8_t esc_engine_esc_count(const esc_4way_engine *e) {
    if (!e)
        return 0u;
    return e->esc_count;
}

static int valid_esc_index(const esc_4way_engine *e, uint8_t index) {
    return (e && index < ESC_BLUEJAY_ESC_COUNT) ? 1 : 0;
}

int esc_engine_set_signature(esc_4way_engine *e, uint8_t index, uint16_t signature) {
    if (!valid_esc_index(e, index))
        return -1;
    e->signature[index] = signature;
    write_mcu_tag(e->eeprom[index], signature);
    return 1;
}

uint16_t esc_engine_signature(const esc_4way_engine *e, uint8_t index) {
    if (!valid_esc_index(e, index))
        return 0u;
    return e->signature[index];
}

int esc_engine_set_settings(esc_4way_engine *e, uint8_t index,
                            const esc_bluejay_settings *settings) {
    if (!valid_esc_index(e, index) || !settings)
        return -1;
    uint8_t tmp[ESC_BLUEJAY_EEPROM_SIZE];
    esc_bluejay_build_eeprom(settings, tmp);
    write_mcu_tag(tmp, e->signature[index]);
    memcpy(e->eeprom[index], tmp, sizeof(tmp));
    return 1;
}

int esc_engine_get_settings(const esc_4way_engine *e, uint8_t index, esc_bluejay_settings *out) {
    if (!valid_esc_index(e, index) || !out)
        return -1;
    return esc_bluejay_parse_eeprom(e->eeprom[index], out);
}

int esc_engine_set_eeprom(esc_4way_engine *e, uint8_t index,
                          const uint8_t bytes[ESC_BLUEJAY_EEPROM_SIZE]) {
    if (!valid_esc_index(e, index) || !bytes)
        return -1;
    memcpy(e->eeprom[index], bytes, ESC_BLUEJAY_EEPROM_SIZE);
    return 1;
}

int esc_engine_get_eeprom(const esc_4way_engine *e, uint8_t index,
                          uint8_t out[ESC_BLUEJAY_EEPROM_SIZE]) {
    if (!valid_esc_index(e, index) || !out)
        return -1;
    memcpy(out, e->eeprom[index], ESC_BLUEJAY_EEPROM_SIZE);
    return 1;
}

static void send_reply(esc_4way_engine *e, uint8_t cmd, uint8_t addr_h, uint8_t addr_l,
                       const uint8_t *payload, size_t payload_len, uint8_t ack) {
    if (payload_len > 256u)
        payload_len = 256u;
    const size_t total = 5u + payload_len + 1u + 2u;
    if (e->tx_len + total > ESC_4WAY_ENGINE_TX_CAP)
        return; /* зарезервировано в rx; защита от переполнения */
    uint8_t *dst = e->tx_buf + e->tx_len;
    size_t n = 0u;
    dst[n++] = ESC_4WAY_FRAME_REMOTE_ESCAPE;
    dst[n++] = cmd;
    dst[n++] = addr_h;
    dst[n++] = addr_l;
    dst[n++] = (payload_len == 256u) ? 0u : (uint8_t)payload_len;
    if (payload_len > 0u) {
        memcpy(dst + n, payload, payload_len);
        n += payload_len;
    }
    dst[n++] = ack;
    const uint16_t crc = esc_4way_crc16(dst, n);
    dst[n++] = (uint8_t)(crc >> 8);
    dst[n++] = (uint8_t)(crc & 0xFFu);
    e->tx_len += n;
}

/* Обрабатывает собранный кадр; возвращает 1, если это был InterfaceExit. */
static int handle_frame(esc_4way_engine *e) {
    const uint8_t *f = e->rx_buf;
    const uint8_t cmd = f[1];
    const uint8_t addr_h = f[2];
    const uint8_t addr_l = f[3];
    const size_t payload_len = (f[4] == 0u) ? 256u : (size_t)f[4];
    const size_t body_len = 5u + payload_len;
    const uint16_t crc_rx = (uint16_t)(((uint16_t)f[body_len] << 8) | (uint16_t)f[body_len + 1u]);
    const uint16_t crc_calc = esc_4way_crc16(f, body_len);
    uint8_t dummy = 0u;
    if (crc_rx != crc_calc) {
        e->frames_crc_errors++;
        send_reply(e, cmd, addr_h, addr_l, &dummy, 1u, ESC_4WAY_ACK_INVALID_CRC);
        return 0;
    }
    e->frames_ok++;

    const uint8_t *params = f + 5;
    const uint8_t p0 = (payload_len > 0u) ? params[0] : 0u;
    uint8_t out[256];
    size_t out_len = 1u;
    out[0] = 0u;
    uint8_t ack = ESC_4WAY_ACK_OK;
    uint8_t rsp_addr_h = addr_h;
    uint8_t rsp_addr_l = addr_l;
    int is_exit = 0;

    switch (cmd) {
    case ESC_4WAY_CMD_TEST_ALIVE:
        break;
    case ESC_4WAY_CMD_PROTOCOL_GET_VERSION:
        out[0] = ESC_4WAY_PROTOCOL_VERSION;
        break;
    case ESC_4WAY_CMD_INTERFACE_GET_NAME:
        memcpy(out, ESC_4WAY_INTERFACE_NAME, 10u);
        out_len = 10u;
        break;
    case ESC_4WAY_CMD_INTERFACE_GET_VERSION:
        out[0] = ESC_4WAY_INTERFACE_VERSION_HI;
        out[1] = ESC_4WAY_INTERFACE_VERSION_LO;
        out_len = 2u;
        break;
    case ESC_4WAY_CMD_INTERFACE_EXIT:
        is_exit = 1;
        e->exits++;
        e->exit_pending = 1u;
        e->device_connected = 0u;
        e->selected_esc = 0u;
        memset(e->initialized, 0, sizeof(e->initialized));
        break;
    case ESC_4WAY_CMD_DEVICE_RESET:
        if (p0 < e->esc_count) {
            e->selected_esc = p0;
            e->device_connected = 0u;
            e->initialized[p0] = 0u;
        } else {
            ack = ESC_4WAY_ACK_INVALID_CHANNEL;
        }
        break;
    case ESC_4WAY_CMD_DEVICE_INIT_FLASH:
        if (p0 < e->esc_count) {
            e->selected_esc = p0;
            e->initialized[p0] = 1u;
            e->device_connected = 1u;
            const uint16_t sig = e->signature[p0];
            out[0] = (uint8_t)(sig & 0xFFu);
            out[1] = (uint8_t)(sig >> 8);
            out[2] = 0u;
            out[3] = e->interface_mode;
            out_len = 4u;
        } else {
            ack = ESC_4WAY_ACK_INVALID_CHANNEL;
        }
        break;
    case ESC_4WAY_CMD_DEVICE_ERASE_ALL:
        ack = ESC_4WAY_ACK_INVALID_CMD;
        break;
    case ESC_4WAY_CMD_DEVICE_PAGE_ERASE:
        /* BF для SiLabs возвращает в ответе адрес страницы (page << 1 в H). */
        rsp_addr_h = (uint8_t)(p0 << 1);
        rsp_addr_l = 0u;
        if (p0 == ESC_4WAY_EEPROM_PAGE) {
            memset(e->eeprom[e->selected_esc], 0xFF, ESC_BLUEJAY_EEPROM_SIZE);
        } else if (p0 < ESC_4WAY_FLASH_PAGES) {
            /* Флеш прошивки не эмулируется — страница остаётся 0xFF. */
        } else {
            ack = ESC_4WAY_ACK_INVALID_PARAM;
        }
        break;
    case ESC_4WAY_CMD_DEVICE_READ: {
        if (!e->device_connected) {
            ack = ESC_4WAY_ACK_GENERAL_ERROR;
            break;
        }
        const size_t req_len = (p0 == 0u) ? 256u : (size_t)p0;
        const uint32_t base = ((uint32_t)addr_h << 8) | (uint32_t)addr_l;
        for (size_t k = 0u; k < req_len; k++) {
            const uint32_t addr = base + (uint32_t)k;
            uint8_t v = 0xFFu;
            if (addr >= ESC_4WAY_EEPROM_BASE &&
                addr < ESC_4WAY_EEPROM_BASE + ESC_BLUEJAY_EEPROM_SIZE)
                v = e->eeprom[e->selected_esc][addr - ESC_4WAY_EEPROM_BASE];
            out[k] = v;
        }
        out_len = req_len;
        break;
    }
    case ESC_4WAY_CMD_DEVICE_WRITE: {
        if (!e->device_connected) {
            ack = ESC_4WAY_ACK_GENERAL_ERROR;
            break;
        }
        const uint32_t base = ((uint32_t)addr_h << 8) | (uint32_t)addr_l;
        const uint32_t wlen = (uint32_t)payload_len;
        if (base < ESC_4WAY_EEPROM_BASE ||
            base + wlen > ESC_4WAY_EEPROM_BASE + ESC_BLUEJAY_EEPROM_SIZE) {
            ack = ESC_4WAY_ACK_GENERAL_ERROR;
            break;
        }
        memcpy(e->eeprom[e->selected_esc] + (base - ESC_4WAY_EEPROM_BASE), params, payload_len);
        break;
    }
    case ESC_4WAY_CMD_DEVICE_C2CK_LOW:
        break;
    case ESC_4WAY_CMD_DEVICE_READ_EEPROM:
        ack = ESC_4WAY_ACK_INVALID_CMD;
        break;
    case ESC_4WAY_CMD_DEVICE_WRITE_EEPROM:
        ack = ESC_4WAY_ACK_INVALID_CMD;
        break;
    case ESC_4WAY_CMD_INTERFACE_SET_MODE:
        if (p0 == ESC_4WAY_INTERFACE_MODE_SILBLB)
            e->interface_mode = p0;
        else
            ack = ESC_4WAY_ACK_INVALID_PARAM;
        break;
    case ESC_4WAY_CMD_DEVICE_VERIFY:
        ack = ESC_4WAY_ACK_INVALID_CMD;
        break;
    default:
        ack = ESC_4WAY_ACK_INVALID_CMD;
        e->frames_other++;
        break;
    }

    send_reply(e, cmd, rsp_addr_h, rsp_addr_l, out, out_len, ack);
    return is_exit;
}

size_t esc_engine_rx(esc_4way_engine *e, const uint8_t *data, size_t len) {
    if (!e || (!data && len > 0u))
        return 0u;
    size_t i = 0u;
    while (i < len) {
        if (e->tx_len > ESC_4WAY_ENGINE_TX_CAP - ESC_4WAY_ENGINE_MAX_REPLY)
            break; /* backpressure: очередь ответов почти заполнена */
        const uint8_t b = data[i];
        if (e->rx_len == 0u) {
            if (b == ESC_4WAY_FRAME_LOCAL_ESCAPE) {
                e->rx_buf[0] = b;
                e->rx_len = 1u;
            }
            i++;
            continue;
        }
        if (e->rx_len >= ESC_4WAY_ENGINE_RX_CAP) {
            e->rx_len = 0u; /* защита от переполнения (не должно случаться) */
            i++;
            continue;
        }
        e->rx_buf[e->rx_len++] = b;
        i++;
        if (e->rx_len < 5u)
            continue;
        const size_t payload_len = (e->rx_buf[4] == 0u) ? 256u : (size_t)e->rx_buf[4];
        const size_t need = 5u + payload_len + 2u;
        if (e->rx_len < need)
            continue;
        const int is_exit = handle_frame(e);
        e->rx_len = 0u;
        if (is_exit)
            break; /* остаток буфера отдаётся вызывающему (возврат к MSP) */
    }
    return i;
}

size_t esc_engine_poll(esc_4way_engine *e, uint8_t *out, size_t cap) {
    if (!e || !out || cap == 0u || e->tx_len == 0u)
        return 0u;
    size_t n = e->tx_len < cap ? e->tx_len : cap;
    memcpy(out, e->tx_buf, n);
    if (n < e->tx_len)
        memmove(e->tx_buf, e->tx_buf + n, e->tx_len - n);
    e->tx_len -= n;
    return n;
}

int esc_engine_take_exit(esc_4way_engine *e) {
    if (!e || e->exit_pending == 0u)
        return 0;
    e->exit_pending = 0u;
    return 1;
}

size_t esc_engine_exchange(esc_4way_engine *e, const uint8_t *data, size_t len, uint8_t *out,
                           size_t out_cap) {
    if (!e || (!data && len > 0u))
        return 0u;
    size_t consumed = 0u;
    size_t written = 0u;
    for (;;) {
        if (out && written < out_cap)
            written += esc_engine_poll(e, out + written, out_cap - written);
        if (consumed >= len)
            break;
        if (!out || written >= out_cap)
            break;
        const size_t acc = esc_engine_rx(e, data + consumed, len - consumed);
        if (acc == 0u)
            break;
        consumed += acc;
    }
    if (out && written < out_cap)
        written += esc_engine_poll(e, out + written, out_cap - written);
    return written;
}

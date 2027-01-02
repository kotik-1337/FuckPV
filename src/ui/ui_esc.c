/* ui_esc.c — T-005-esc_simulation_bluejay: встроенный редактор настроек
 * 4 виртуальных ESC Bluejay v0.21 (SETTINGS → Дрон/VTX → строка 9) и
 * состояние TCP-моста 4-way (127.0.0.1:5762). Приватный модуль UI: публичный
 * include/mt_api/ui_layer.h не меняется; персистентность и применение —
 * app_esc_settings / app_esc_bridge / esc_4way_engine в mt_app.
 *
 * UI-local модель (ctx->esc_fields/melody_*) не входит в ui_state_hash;
 * эффективные значения и статус settings_esc.json приходят из приложения
 * через ui_esc_settings_set_state(); правки уходят приватными событиями
 * UI_ESC_EVT_* (UI_EVT_VALUE_CHANGED, id 0x1309/0x1320..0x1353). */
#include "ui_internal.h"
#include "ui_ext.h"

#include <stdio.h>
#include <string.h>

static const char *const g_esc_field_keys[UI_ESC_FIELD_COUNT] = {
    "esc.f_pwm",          "esc.f_startup_min",  "esc.f_startup_max", "esc.f_timing",
    "esc.f_demag",        "esc.f_direction",    "esc.f_rpm_slope",   "esc.f_braking",
    "esc.f_brake_stop",   "esc.f_temp",         "esc.f_beep",        "esc.f_beacon",
    "esc.f_beacon_delay", "esc.f_power_rating", "esc.f_safety_edt",  "esc.f_led",
    "esc.f_startup_beep", "esc.f_melody",       "esc.f_melody_wait", "esc.f_mcu"};

static const char *const g_esc_motor_keys[4] = {"esc.motor_fr", "esc.motor_rl", "esc.motor_fl",
                                                "esc.motor_rr"};

static uint32_t esc_clamp_u32w(int v, int lo, int hi) {
    if (v < lo)
        v = lo;
    if (v > hi)
        v = hi;
    return (uint32_t)v;
}

void ui_esc_init(struct ui_ctx *ctx) {
    static const uint32_t def_fields[UI_ESC_FIELD_COUNT] = {
        48u,  /* 0 PWM kHz variant */
        21u,  /* 1 startup power min */
        5u,   /* 2 startup power max */
        4u,   /* 3 commutation timing */
        2u,   /* 4 demag compensation */
        1u,   /* 5 direction */
        9u,   /* 6 rpm power slope */
        255u, /* 7 braking strength */
        0u,   /* 8 brake on stop */
        0u,   /* 9 temperature protection */
        40u,  /* 10 beep strength */
        80u,  /* 11 beacon strength */
        4u,   /* 12 beacon delay */
        2u,   /* 13 power rating */
        0u,   /* 14 safety arm EDT */
        0u,   /* 15 LED control */
        1u,   /* 16 startup beep */
        0u,   /* 17 startup melody (length/on via esc_melody_*) */
        0u,   /* 18 startup melody wait ms */
        0u    /* 19 MCU class */
    };
    if (!ctx)
        return;
    memcpy(ctx->esc_fields, def_fields, sizeof(def_fields));
    ctx->esc_bridge_port = 5762u;
    ctx->esc_bridge_available = 0u;
    ctx->esc_bridge_running = 0u;
    ctx->esc_bridge_error = UI_ESC_ERR_NONE;
    ctx->esc_bridge_notice = UI_ESC_NOTICE_NONE;
    ctx->esc_editor = 0u;
    ctx->esc_return_focus = 9u;
    ctx->esc_motor = 0u;
    ctx->esc_confirm_reset = 0u;
    ctx->esc_dirty = 0u;
    ctx->esc_corrupt = 0u;
    ctx->esc_saved = 0u;
    ctx->esc_loaded = 0u;
    ctx->esc_active = 0u;
    ctx->esc_disabled = 0u;
    ctx->esc_saves = 0u;
    ctx->esc_melody_len = 27u;
    ctx->esc_melody_on = 1u;
    memset(ctx->esc_melody, 0, sizeof(ctx->esc_melody));
}

void ui_esc_bridge_set_state(struct ui_ctx *ctx, uint8_t available, uint8_t running,
                             uint8_t error_code, uint16_t port, uint8_t notice) {
    if (!ctx)
        return;
    ctx->esc_bridge_available = available ? 1u : 0u;
    ctx->esc_bridge_running = running ? 1u : 0u;
    ctx->esc_bridge_error = error_code;
    /* Порт по умолчанию 5762 (APP_ESC_BRIDGE_DEFAULT_PORT); 0 сохраняет прежний. */
    if (port != 0u)
        ctx->esc_bridge_port = port;
    else if (ctx->esc_bridge_port == 0u)
        ctx->esc_bridge_port = 5762u;
    if (notice != (uint8_t)UI_ESC_NOTICE_NONE) {
        ctx->esc_bridge_notice = notice;
        ctx->esc_bridge_notice_until = ctx->now_tick + (mt_tick_t)UI_TOAST_TICKS;
    }
    ctx->esc_bridge_state_rev++;
}

void ui_esc_settings_set_state(struct ui_ctx *ctx, uint8_t dirty, uint8_t corrupt, uint8_t saved,
                               uint8_t loaded, uint8_t active, uint8_t disabled, uint32_t saves,
                               const uint32_t *fields, uint8_t melody_len, uint8_t melody_on) {
    if (!ctx)
        return;
    ctx->esc_dirty = dirty ? 1u : 0u;
    ctx->esc_corrupt = corrupt ? 1u : 0u;
    ctx->esc_saved = saved ? 1u : 0u;
    ctx->esc_loaded = loaded ? 1u : 0u;
    ctx->esc_active = active ? 1u : 0u;
    ctx->esc_disabled = disabled ? 1u : 0u;
    ctx->esc_saves = saves;
    if (fields)
        memcpy(ctx->esc_fields, fields, sizeof(ctx->esc_fields));
    ctx->esc_melody_len = melody_len;
    ctx->esc_melody_on = melody_on ? 1u : 0u;
    ctx->esc_fields[17] = ctx->esc_melody_on ? 1u : 0u;
}

uint8_t ui_esc_selected_motor(const struct ui_ctx *ctx) {
    return ctx ? ctx->esc_motor : 0u;
}

int ui_esc_editor_active(const struct ui_ctx *ctx) {
    return ctx && ctx->esc_editor ? 1 : 0;
}

void ui_esc_editor_open(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st || st->screen != UI_SCREEN_SETTINGS || st->tab != 3u)
        return;
    if (ctx->post_screen || ctx->control_screen || ctx->audio_screen)
        return;
    ctx->esc_editor = 1u;
    ctx->esc_return_focus = st->focus;
    ctx->esc_confirm_reset = 0u;
    st->focus = 0u;
    st->scroll = 0u;
    st->state_rev++;
    st->last_input_tick = tick;
    ui_state_sync_meta(ctx, st);
    ui_tip_hide(ctx, 0u);
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_OPEN, 0u, tick);
}

void ui_esc_editor_close(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    ctx->esc_editor = 0u;
    ctx->esc_confirm_reset = 0u;
    st->focus = ctx->esc_return_focus < 13u ? ctx->esc_return_focus : 9u;
    st->scroll = 0u;
    st->state_rev++;
    st->last_input_tick = tick;
    ui_state_sync_meta(ctx, st);
    ui_tip_hide(ctx, 0u);
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_CLOSE, ctx->esc_dirty ? 1u : 0u, tick);
}

const char *ui_esc_row_title_key(uint16_t row) {
    if (row == 0u)
        return "esc.motor";
    if (row == 1u)
        return "esc.bridge";
    if (row == 2u)
        return "esc.save";
    if (row == 3u)
        return "esc.reset";
    if (row < UI_ESC_ROW_COUNT)
        return g_esc_field_keys[row - 4u];
    return "";
}

static void esc_fmt_deg(char *buf, size_t cap, uint32_t timing) {
    static const char *const deg[5] = {"0°", "7.5°", "15°", "22.5°", "30°"};
    const char *d = timing >= 1u && timing <= 5u ? deg[timing - 1u] : "-";
    snprintf(buf, cap, "%u · %s", (unsigned)timing, d);
}

static void esc_fmt_temp(char *buf, size_t cap, uint32_t v) {
    if (v == 0u) {
        snprintf(buf, cap, "%s", "OFF");
        return;
    }
    snprintf(buf, cap, "%u · %u °C", (unsigned)v, (unsigned)(70u + v * 10u));
}

static void ui_esc_field_value(const struct ui_ctx *ctx, uint16_t field, char *buf, size_t cap) {
    uint32_t v = field < UI_ESC_FIELD_COUNT ? ctx->esc_fields[field] : 0u;
    buf[0] = '\0';
    switch (field) {
    case 0u:
        snprintf(buf, cap, "%u kHz", (unsigned)v);
        break;
    case 1u:
    case 2u:
    case 6u:
    case 10u:
    case 11u:
    case 12u:
    case 15u:
        snprintf(buf, cap, "%u", (unsigned)v);
        break;
    case 3u:
        esc_fmt_deg(buf, cap, v);
        break;
    case 4u: {
        const char *k = v == 1u ? "esc.demag_off" : (v == 2u ? "esc.demag_low" : "esc.demag_high");
        snprintf(buf, cap, "%u · %s", (unsigned)v, ui_tr(ctx, k));
        break;
    }
    case 5u: {
        const char *k = "esc.dir_normal";
        if (v == 2u)
            k = "esc.dir_reversed";
        else if (v == 3u)
            k = "esc.dir_bidir";
        else if (v == 4u)
            k = "esc.dir_bidir_rev";
        snprintf(buf, cap, "%u · %s", (unsigned)v, ui_tr(ctx, k));
        break;
    }
    case 7u: {
        unsigned pct = (v * 100u + 127u) / 255u;
        snprintf(buf, cap, "%u (%u %%)", (unsigned)v, pct);
        break;
    }
    case 8u:
    case 14u:
    case 16u:
        snprintf(buf, cap, "%s", ui_tr(ctx, v ? "set.on" : "set.off"));
        break;
    case 9u:
        if (v == 0u)
            snprintf(buf, cap, "%s", ui_tr(ctx, "set.off"));
        else
            esc_fmt_temp(buf, cap, v);
        break;
    case 13u:
        snprintf(buf, cap, "%u · %s", (unsigned)v, v == 1u ? "1S" : "2S+");
        break;
    case 17u:
        if (!ctx->esc_melody_on || ctx->esc_melody_len == 0u)
            snprintf(buf, cap, "%s", ui_tr(ctx, "set.off"));
        else
            snprintf(buf, cap, "%s · %u", ui_tr(ctx, "set.on"), (unsigned)ctx->esc_melody_len);
        break;
    case 18u:
        snprintf(buf, cap, "%u ms", (unsigned)v);
        break;
    case 19u:
        snprintf(buf, cap, "%s", v == 1u ? "BB1 · EFM8BB11" : "BB2 · EFM8BB21");
        break;
    default:
        break;
    }
}

void ui_esc_row_get(const struct ui_ctx *ctx, const ui_state *st, uint16_t row, char *buf,
                    size_t cap, ui_row_meta *meta) {
    (void)st;
    if (buf && cap > 0u)
        buf[0] = '\0';
    if (!meta)
        return;
    meta->arrows = 0;
    meta->action = 0;
    meta->disabled = 0;
    meta->tip_key = NULL;
    if (!ctx || !buf || cap == 0u || row >= UI_ESC_ROW_COUNT)
        return;
    if (row == 0u) {
        meta->arrows = 1;
        meta->tip_key = "esc.motor_tip";
        if (ctx->esc_motor == 0u) {
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.scope_all"));
        } else {
            unsigned idx = (unsigned)(ctx->esc_motor - 1u);
            snprintf(buf, cap, "ESC %u · %s", (unsigned)ctx->esc_motor,
                     ui_tr(ctx, g_esc_motor_keys[idx & 3u]));
        }
        return;
    }
    if (row == 1u) {
        meta->tip_key = "esc.bridge_tip";
        if (!ctx->esc_bridge_available) {
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.unavailable"));
            meta->disabled = 1;
        } else {
            meta->action = 1;
            snprintf(buf, cap, "%s",
                     ui_tr(ctx, ctx->esc_bridge_running ? "esc.bridge_stop" : "esc.bridge_start"));
        }
        return;
    }
    if (row == 2u) {
        meta->action = 1;
        meta->tip_key = "esc.save_tip";
        if (ctx->esc_disabled)
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.st_disabled"));
        else if (ctx->esc_dirty)
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.st_dirty"));
        else if (ctx->esc_corrupt)
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.st_corrupt"));
        else if (ctx->esc_saved)
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.st_saved"));
        else
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.st_clean"));
        return;
    }
    if (row == 3u) {
        meta->action = 1;
        meta->tip_key = "esc.reset_tip";
        if (ctx->esc_confirm_reset)
            snprintf(buf, cap, "%s", ui_tr(ctx, "esc.reset_confirm_val"));
        return;
    }
    meta->arrows = 1;
    ui_esc_field_value(ctx, (uint16_t)(row - 4u), buf, cap);
}

static void esc_edit_commit(struct ui_ctx *ctx, ui_state *st, uint16_t row, uint32_t ev,
                            uint32_t value, mt_tick_t tick) {
    ctx->esc_fields[row - 4u] = value;
    ctx->esc_dirty = 1u;
    ctx->esc_confirm_reset = 0u;
    st->dirty = 1u;
    st->flags |= UI_STATE_FLAG_DIRTY;
    st->state_rev++;
    st->last_input_tick = tick;
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, ev, value, tick);
}

void ui_esc_editor_step(struct ui_ctx *ctx, ui_state *st, uint16_t row, int dir, mt_tick_t tick) {
    uint16_t field;
    uint32_t cur;
    uint32_t next = 0u;
    int changed = 0;
    if (!ctx || !st || !ctx->esc_editor || dir == 0 || row >= UI_ESC_ROW_COUNT)
        return;
    ctx->esc_confirm_reset = 0u;
    if (row == 0u) {
        int m = (int)ctx->esc_motor + (dir > 0 ? 1 : 4);
        m %= 5;
        if (m != (int)ctx->esc_motor) {
            ctx->esc_motor = (uint8_t)m;
            st->state_rev++;
            st->last_input_tick = tick;
            ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_MOTOR, (uint32_t)m, tick);
        }
        return;
    }
    if (row <= 3u)
        return;
    field = (uint16_t)(row - 4u);
    cur = ctx->esc_fields[field];
    if (field == 17u) {
        next = ctx->esc_melody_on ? 0u : 1u;
        ctx->esc_melody_on = (uint8_t)next;
        esc_edit_commit(ctx, st, row, UI_ESC_EVT_MELODY, next, tick);
        return;
    }
    switch (field) {
    case 0u: { /* 24 / 48 / 96 kHz */
        int idx = cur == 24u ? 0 : (cur == 96u ? 2 : 1);
        idx = (idx + (dir > 0 ? 1 : 2)) % 3;
        next = idx == 0 ? 24u : (idx == 2 ? 96u : 48u);
        changed = next != cur;
        break;
    }
    case 1u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 0, 255);
        changed = next != cur;
        break;
    case 2u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 0, 80);
        changed = next != cur;
        break;
    case 3u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 1, 5);
        changed = next != cur;
        break;
    case 4u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 1, 3);
        changed = next != cur;
        break;
    case 5u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 1, 4);
        changed = next != cur;
        break;
    case 6u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 0, 13);
        changed = next != cur;
        break;
    case 7u:
    case 10u:
    case 11u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 5 : -5), 0, 255);
        changed = next != cur;
        break;
    case 8u:
    case 14u:
    case 16u:
        next = cur ? 0u : 1u;
        changed = 1;
        break;
    case 9u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 0, 7);
        changed = next != cur;
        break;
    case 12u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 1, 5);
        changed = next != cur;
        break;
    case 13u:
        next = cur == 1u ? 2u : 1u;
        changed = 1;
        break;
    case 15u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 1 : -1), 0, 63);
        changed = next != cur;
        break;
    case 18u:
        next = esc_clamp_u32w((int)cur + (dir > 0 ? 10 : -10), 0, 65535);
        changed = next != cur;
        break;
    case 19u:
        next = cur ? 0u : 1u;
        changed = 1;
        break;
    default:
        break;
    }
    if (!changed)
        return;
    esc_edit_commit(ctx, st, row, UI_ESC_EVT_FIELD_BASE + (uint32_t)field, next, tick);
}

void ui_esc_editor_activate(struct ui_ctx *ctx, ui_state *st, uint16_t row, mt_tick_t tick) {
    if (!ctx || !st || !ctx->esc_editor || row >= UI_ESC_ROW_COUNT)
        return;
    if (row == 1u) {
        if (!ctx->esc_bridge_available)
            return;
        st->state_rev++;
        st->last_input_tick = tick;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_BRIDGE_TOGGLE,
                      ctx->esc_bridge_running ? 1u : 0u, tick);
        return;
    }
    if (row == 2u) {
        st->state_rev++;
        st->last_input_tick = tick;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_SAVE, 0u, tick);
        return;
    }
    if (row == 3u) {
        if (!ctx->esc_confirm_reset) {
            ctx->esc_confirm_reset = 1u;
            st->state_rev++;
            st->last_input_tick = tick;
            return;
        }
        ctx->esc_confirm_reset = 0u;
        st->state_rev++;
        st->last_input_tick = tick;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_ESC_EVT_RESET, 0u, tick);
        return;
    }
    ui_esc_editor_step(ctx, st, row, 1, tick);
}

/* ui_control.c — T-219: подэкран «Профиль управления» (ADR-047) и подтверждение
 * несохранённых правок контура при смене дрона/выходе. Приватный модуль UI:
 * публичный include/mt_api/ui_layer.h не меняется; значения/состояние приходят
 * из приложения через ui_control_info_set(), действия уходят событиями
 * UI_EVT_VALUE_CHANGED (0x1400+field .. 0x1435). */
#include "ui_internal.h"
#include "ui_gfx.h"

#include <stdio.h>
#include <string.h>

void ui_control_info_set(struct ui_ctx *ctx, const ui_control_info *in) {
    if (!ctx || !in)
        return;
    ctx->control = *in;
    ctx->control_screen = ctx->control_screen ? 1u : 0u;
}

void ui_control_info_get(const struct ui_ctx *ctx, ui_control_info *out) {
    if (!ctx || !out)
        return;
    *out = ctx->control;
}

int ui_control_screen_active(const struct ui_ctx *ctx) {
    return ctx && ctx->control_screen ? 1 : 0;
}

int ui_control_screen_get(const struct ui_ctx *ctx) {
    return ui_control_screen_active(ctx);
}

int ui_control_confirm_active(const struct ui_ctx *ctx) {
    return ctx && ctx->ctrl_confirm ? 1 : 0;
}

void ui_control_screen_open(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    ctx->control_screen = 1u;
    ctx->hit_count = 0u;
    st->focus = 0u;
    st->scroll = 0u;
    ui_state_sync_meta(ctx, st);
    st->state_rev++;
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_OPEN, 0u, tick);
}

void ui_control_screen_close(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    (void)tick;
    ctx->control_screen = 0u;
    st->focus = 6u;
    ctx->hit_count = 0u;
    ui_state_sync_meta(ctx, st);
    st->state_rev++;
}

static const char *field_title_key(int field) {
    /* T-250: понятные имена с осью (ROLL/PITCH/YAW), без сокращений R/P/Y. */
    static const char *pid_keys[5] = {
        "set.ctrl.roll_p", "set.ctrl.roll_i", "set.ctrl.roll_d", "set.ctrl.roll_f",
        "set.ctrl.roll_d_min"};
    static const char *pid_pitch[5] = {
        "set.ctrl.pitch_p", "set.ctrl.pitch_i", "set.ctrl.pitch_d", "set.ctrl.pitch_f",
        "set.ctrl.pitch_d_min"};
    static const char *pid_yaw[5] = {
        "set.ctrl.yaw_p", "set.ctrl.yaw_i", "set.ctrl.yaw_d", "set.ctrl.yaw_f",
        "set.ctrl.yaw_d_min"};
    static const char *rate_keys[3][3] = {
        {"set.ctrl.roll_rc_rate", "set.ctrl.pitch_rc_rate", "set.ctrl.yaw_rc_rate"},
        {"set.ctrl.roll_rate", "set.ctrl.pitch_rate", "set.ctrl.yaw_rate"},
        {"set.ctrl.roll_expo", "set.ctrl.pitch_expo", "set.ctrl.yaw_expo"}};
    if (field >= 0 && field < 15) {
        int g = field / 3;
        int ax = field % 3;
        if (ax == 0)
            return pid_keys[g];
        if (ax == 1)
            return pid_pitch[g];
        return pid_yaw[g];
    }
    if (field >= 15 && field < 24) {
        int g = (field - 15) / 3;
        int ax = field % 3;
        return rate_keys[g][ax];
    }
    switch (field) {
    case 24: return "set.ctrl.tpa_rate";
    case 25: return "set.ctrl.tpa_bp";
    case 26: return "set.ctrl.ag_gain";
    case 27: return "set.ctrl.ff_boost";
    case 28: return "set.ctrl.gyro_lpf_min";
    case 29: return "set.ctrl.gyro_lpf_max";
    case 30: return "set.ctrl.dterm_lpf_min";
    case 31: return "set.ctrl.dterm_lpf_max";
    case 32: return "set.ctrl.minthrottle";
    case 33: return "set.ctrl.maxthrottle";
    case 34: return "set.ctrl.mincommand";
    default: return "";
    }
}

/* Редактируемое подмножество allowlist (PID P/I/D/F и рейты rc_rate/rate) —
 * 18 полей; остальные allowlist-параметры (d_min, TPA, AG, FF, фильтры,
 * моторные концы) читаются/применяются сервисом T-218 и редактируются вне
 * минимального UI-потока; общие/скрытые параметры ADR-046 §5 не входят. */
/* T-250: понятные имена строк сохраняем, но порядок полей оставляем как в
 * T-219: сценарий drone-control и привычная навигация завязаны на field=1
 * (P pitch) в строке 5 и field=0 в строке 4. Группировка по параметрам
 * (P roll/pitch/yaw, I ..., D ..., F ..., затем рейты) остаётся читаемой. */
static const int g_ctrl_fields[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 15, 16, 17, 18, 19, 20};
#define UI_CTRL_FIELD_ROWS ((int)(sizeof(g_ctrl_fields) / sizeof(g_ctrl_fields[0])))

static int ctrl_field_for_row(uint16_t row) {
    int idx = (int)row - 4;
    if (idx < 0 || idx >= UI_CTRL_FIELD_ROWS)
        return -1;
    return g_ctrl_fields[idx];
}

const char *ui_control_row_title_key(uint16_t row) {
    if (row == 0u)
        return "set.ctrl.apply";
    if (row == 1u)
        return "set.ctrl.discard";
    if (row == 2u)
        return "set.ctrl.reset";
    if (row == 3u)
        return "set.ctrl.refresh";
    if (ctrl_field_for_row(row) >= 0)
        return field_title_key(ctrl_field_for_row(row));
    return "";
}

/* Заголовок строки с осью для PID/рейтов (ROLL/PITCH/YAW). */
void ui_control_row_title(const struct ui_ctx *ctx, uint16_t row, char *buf, size_t cap) {
    const char *base;
    int field;
    if (!buf || cap == 0u)
        return;
    buf[0] = '\0';
    base = ui_control_row_title_key(row);
    if (!base || !base[0])
        return;
    (void)field;
    snprintf(buf, cap, "%s", ui_tr(ctx, base));
}

void ui_control_row_get(const struct ui_ctx *ctx, const ui_state *st, uint16_t row, char *buf,
                        size_t cap, ui_row_meta *meta) {
    if (buf && cap > 0u)
        buf[0] = '\0';
    if (!meta)
        return;
    meta->arrows = 0;
    meta->action = 0;
    meta->disabled = 0;
    meta->tip_key = NULL;
    if (!ctx || !buf || cap == 0u)
        return;
    switch (row) {
    case 0:
        meta->action = 1;
        meta->disabled = (st && st->dirty && ctx->control.dirty) ? 0 : (ctx->control.dirty ? 0 : 1);
        snprintf(buf, cap, "%s", ui_tr(ctx, ctx->control.dirty ? "set.ctrl.dirty" : "set.ctrl.clean"));
        break;
    case 1:
        meta->action = 1;
        meta->disabled = ctx->control.dirty ? 0 : 1;
        snprintf(buf, cap, "%s", ui_tr(ctx, "set.run"));
        break;
    case 2:
        meta->action = 1;
        snprintf(buf, cap, "%s", ui_tr(ctx, "set.run"));
        break;
    case 3:
        meta->action = 1;
        snprintf(buf, cap, "%s", ui_tr(ctx, "set.run"));
        break;
    default: {
        int field = ctrl_field_for_row(row);
        if (field >= 0 && field < UI_CONTROL_FIELDS) {
            meta->arrows = 1;
            snprintf(buf, cap, "%d", ctx->control.field[field]);
        }
        break;
    }
    }
}

void ui_control_step(struct ui_ctx *ctx, ui_state *st, uint16_t row, int dir, mt_tick_t tick) {
    int field;
    if (!ctx || !st || dir == 0)
        return;
    field = ctrl_field_for_row(row);
    if (field < 0)
        return;
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_FIELD_BASE + (uint32_t)field,
                  (uint32_t)(int32_t)dir, tick);
    st->state_rev++;
}

void ui_control_activate(struct ui_ctx *ctx, ui_state *st, uint16_t row, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    if (row == 0u) {
        if (!ctx->control.dirty)
            return;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_APPLY, 0u, tick);
    } else if (row == 1u) {
        if (!ctx->control.dirty)
            return;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_DISCARD, 0u, tick);
    } else if (row == 2u) {
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_RESET, 0u, tick);
    } else if (row == 3u) {
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_REFRESH, 0u, tick);
    } else if (ctrl_field_for_row(row) >= 0) {
        ui_control_step(ctx, st, row, 1, tick);
    }
    st->state_rev++;
}

void ui_control_settings_exit(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    if (!(ctx->cfg.flags & UI_CFG_NO_SAVE)) {
        ui_request(ctx, st, UI_REQ_SAVE_SETTINGS, tick);
        if (ctx->cal_profile_dirty)
            ui_request(ctx, st, UI_REQ_SAVE_HID_PROFILE, tick);
    }
    ctx->cal_profile_dirty = 0u;
    ctx->control_screen = 0u;
    ctx->ctrl_confirm = 0u;
    st->dirty = 0u;
    st->flags &= ~UI_STATE_FLAG_DIRTY;
    st->state_rev++;
    {
        ui_screen target = st->prev_screen;
        if (target == st->screen || (int)target < 0 || (int)target >= (int)UI_SCREEN_COUNT)
            target = UI_SCREEN_MAIN;
        (void)ui_go(ctx, st, target, tick);
    }
}

void ui_control_confirm_begin(struct ui_ctx *ctx, ui_state *st, uint8_t kind, uint32_t preset,
                              ui_screen ret, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    ctx->ctrl_confirm = (uint8_t)(kind ? kind : 1u);
    ctx->ctrl_confirm_choice = 0u;
    ctx->ctrl_confirm_preset = preset;
    ctx->ctrl_confirm_return = ret;
    st->state_rev++;
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_CONFIRM_OPEN, (uint32_t)kind, tick);
}

static void ui_control_confirm_resolve(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick,
                                       uint8_t confirm) {
    uint8_t kind = ctx->ctrl_confirm;
    uint32_t preset = ctx->ctrl_confirm_preset;
    ctx->ctrl_confirm = 0u;
    ctx->ctrl_confirm_choice = 0u;
    if (confirm) {
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_DISCARD_CONFIRMED, (uint32_t)kind,
                      tick);
        if (kind == 1u) {
            st->drone_preset_id = preset;
            st->dirty = 1u;
            st->flags |= UI_STATE_FLAG_DIRTY;
            st->state_rev++;
            ui_request(ctx, st, UI_REQ_APPLY_PRESET, tick);
            ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, 0x1300u, preset, tick);
        } else if (kind == 2u) {
            ui_control_settings_exit(ctx, st, tick);
        } else if (kind == 3u) {
            (void)ui_open_modal(ctx, st, UI_MODAL_CONFIRM_QUIT_APP, tick);
        }
    } else {
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_CTRL_EVT_CONFIRM_CANCEL, (uint32_t)kind, tick);
    }
    st->state_rev++;
}

int ui_control_confirm_key(struct ui_ctx *ctx, ui_state *st, ui_key key, mt_tick_t tick) {
    if (!ctx || !st || !ctx->ctrl_confirm)
        return 0;
    if (key == UI_KEY_LEFT || key == UI_KEY_RIGHT || key == UI_KEY_UP || key == UI_KEY_DOWN ||
        key == UI_KEY_TAB_PREV || key == UI_KEY_TAB_NEXT) {
        ctx->ctrl_confirm_choice = ctx->ctrl_confirm_choice ? 0u : 1u;
        st->state_rev++;
        return 1;
    }
    if (key == UI_KEY_CONFIRM) {
        uint8_t choice = ctx->ctrl_confirm_choice;
        ui_control_confirm_resolve(ctx, st, tick, choice);
        return 1;
    }
    if (key == UI_KEY_BACK || key == UI_KEY_PAUSE) {
        ui_control_confirm_resolve(ctx, st, tick, 0u);
        return 1;
    }
    return 1;
}

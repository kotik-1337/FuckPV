/* ui_audio.c — T-255/ADR-048 §5: модель настроек звука и подэкран «Звук»
 * (SETTINGS tab 5, action-строка set.audio). Приватный модуль UI: публичный
 * include/mt_api/ui_layer.h не меняется; персистентность — app_audio.c
 * (settings_audio.json / fuckpv.audio.v1). */
#include "ui_internal.h"
#include "ui_gfx.h"

#include <stdio.h>
#include <string.h>

static uint8_t audio_pct_clamp(int v) {
    if (v < (int)UI_AUDIO_PCT_MIN)
        v = (int)UI_AUDIO_PCT_MIN;
    if (v > (int)UI_AUDIO_PCT_MAX)
        v = (int)UI_AUDIO_PCT_MAX;
    /* шаг 5 %: округление к ближайшему кратному (half-up) */
    v = ((v + (int)(UI_AUDIO_PCT_STEP / 2u)) / (int)UI_AUDIO_PCT_STEP) * (int)UI_AUDIO_PCT_STEP;
    if (v > (int)UI_AUDIO_PCT_MAX)
        v = (int)UI_AUDIO_PCT_MAX;
    return (uint8_t)v;
}

void ui_audio_defaults(ui_audio_settings *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->enabled = 1u;
    out->master = (uint8_t)UI_AUDIO_MASTER_DEFAULT;
    out->motors = (uint8_t)UI_AUDIO_MOTORS_DEFAULT;
    out->props = (uint8_t)UI_AUDIO_PROPS_DEFAULT;
    out->wind = (uint8_t)UI_AUDIO_WIND_DEFAULT;
    out->beeps = (uint8_t)UI_AUDIO_BEEPS_DEFAULT;
    out->beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    out->quality = (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    out->mute_unfocused = 1u;
    out->oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
}

void ui_audio_clamp(ui_audio_settings *io) {
    if (!io)
        return;
    io->enabled = io->enabled ? 1u : 0u;
    io->master = audio_pct_clamp((int)io->master);
    io->motors = audio_pct_clamp((int)io->motors);
    io->props = audio_pct_clamp((int)io->props);
    io->wind = audio_pct_clamp((int)io->wind);
    io->beeps = audio_pct_clamp((int)io->beeps);
    if (io->beep_profile >= (uint8_t)UI_AUDIO_BEEP_PROFILE_COUNT)
        io->beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    if (io->quality >= (uint8_t)UI_AUDIO_QUALITY_COUNT)
        io->quality = (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    if (io->oversampling >= (uint8_t)UI_AUDIO_OVERSAMPLING_COUNT)
        io->oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
    io->mute_unfocused = io->mute_unfocused ? 1u : 0u;
}

int ui_audio_step_value(ui_audio_settings *io, uint8_t field, int dir) {
    ui_audio_settings before;
    if (!io || dir == 0 || field >= (uint8_t)UI_AUDIO_FIELD_COUNT)
        return 0;
    ui_audio_clamp(io);
    before = *io;
    switch (field) {
    case UI_AUDIO_FIELD_ENABLED:
        io->enabled = io->enabled ? 0u : 1u;
        break;
    case UI_AUDIO_FIELD_MASTER:
    case UI_AUDIO_FIELD_MOTORS:
    case UI_AUDIO_FIELD_PROPS:
    case UI_AUDIO_FIELD_WIND:
    case UI_AUDIO_FIELD_BEEPS: {
        int cur;
        if (field == UI_AUDIO_FIELD_MASTER)
            cur = (int)io->master;
        else if (field == UI_AUDIO_FIELD_MOTORS)
            cur = (int)io->motors;
        else if (field == UI_AUDIO_FIELD_PROPS)
            cur = (int)io->props;
        else if (field == UI_AUDIO_FIELD_WIND)
            cur = (int)io->wind;
        else
            cur = (int)io->beeps;
        cur += (dir > 0 ? 1 : -1) * (int)UI_AUDIO_PCT_STEP;
        if (cur < (int)UI_AUDIO_PCT_MIN)
            cur = (int)UI_AUDIO_PCT_MIN;
        if (cur > (int)UI_AUDIO_PCT_MAX)
            cur = (int)UI_AUDIO_PCT_MAX;
        if (field == UI_AUDIO_FIELD_MASTER)
            io->master = (uint8_t)cur;
        else if (field == UI_AUDIO_FIELD_MOTORS)
            io->motors = (uint8_t)cur;
        else if (field == UI_AUDIO_FIELD_PROPS)
            io->props = (uint8_t)cur;
        else if (field == UI_AUDIO_FIELD_WIND)
            io->wind = (uint8_t)cur;
        else
            io->beeps = (uint8_t)cur;
        break;
    }
    case UI_AUDIO_FIELD_BEEP_PROFILE:
        if (dir > 0)
            io->beep_profile = (uint8_t)((io->beep_profile + 1u) % UI_AUDIO_BEEP_PROFILE_COUNT);
        else
            io->beep_profile =
                (uint8_t)((io->beep_profile + UI_AUDIO_BEEP_PROFILE_COUNT - 1u) %
                          UI_AUDIO_BEEP_PROFILE_COUNT);
        break;
    case UI_AUDIO_FIELD_QUALITY:
        if (dir > 0)
            io->quality = (uint8_t)((io->quality + 1u) % UI_AUDIO_QUALITY_COUNT);
        else
            io->quality =
                (uint8_t)((io->quality + UI_AUDIO_QUALITY_COUNT - 1u) % UI_AUDIO_QUALITY_COUNT);
        break;
    case UI_AUDIO_FIELD_OVERSAMPLING:
        if (dir > 0)
            io->oversampling = (uint8_t)((io->oversampling + 1u) % UI_AUDIO_OVERSAMPLING_COUNT);
        else
            io->oversampling = (uint8_t)((io->oversampling + UI_AUDIO_OVERSAMPLING_COUNT - 1u) %
                                         UI_AUDIO_OVERSAMPLING_COUNT);
        break;
    case UI_AUDIO_FIELD_MUTE_UNFOCUSED:
        io->mute_unfocused = io->mute_unfocused ? 0u : 1u;
        break;
    default:
        break;
    }
    return memcmp(&before, io, sizeof(before)) != 0 ? 1 : 0;
}

const char *ui_audio_beep_profile_key(uint8_t profile) {
    switch (profile % UI_AUDIO_BEEP_PROFILE_COUNT) {
    case UI_AUDIO_BEEP_PROFILE_OFF:
        return "audio.profile_off";
    case UI_AUDIO_BEEP_PROFILE_BLHELI_S:
        return "audio.profile_blheli_s";
    default:
        return "audio.profile_bluejay";
    }
}

const char *ui_audio_quality_key(uint8_t quality) {
    switch (quality % UI_AUDIO_QUALITY_COUNT) {
    case UI_AUDIO_QUALITY_LOW:
        return "audio.quality_low";
    case UI_AUDIO_QUALITY_MEDIUM:
        return "audio.quality_medium";
    case UI_AUDIO_QUALITY_HIGH:
        return "audio.quality_high";
    default:
        return "audio.quality_auto";
    }
}

const char *ui_audio_oversampling_key(uint8_t ov) {
    switch (ov % UI_AUDIO_OVERSAMPLING_COUNT) {
    case UI_AUDIO_OVERSAMPLING_X2:
        return "audio.os_x2";
    case UI_AUDIO_OVERSAMPLING_X4:
        return "audio.os_x4";
    case UI_AUDIO_OVERSAMPLING_X8:
        return "audio.os_x8";
    default:
        return "audio.os_auto";
    }
}

void ui_audio_get(const ui_ctx *ctx, ui_audio_settings *out) {
    if (!out)
        return;
    if (!ctx) {
        ui_audio_defaults(out);
        return;
    }
    *out = ctx->audio;
    ui_audio_clamp(out);
}

void ui_audio_set(ui_ctx *ctx, const ui_audio_settings *in) {
    if (!ctx)
        return;
    if (!in) {
        ui_audio_defaults(&ctx->audio);
        return;
    }
    ctx->audio = *in;
    ui_audio_clamp(&ctx->audio);
}

int ui_audio_screen_active(const struct ui_ctx *ctx) {
    return ctx && ctx->audio_screen ? 1 : 0;
}

void ui_audio_screen_open(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st || st->screen != UI_SCREEN_SETTINGS || st->tab != 5u)
        return;
    if (ctx->post_screen || ctx->control_screen)
        return;
    ctx->audio_screen = 1u;
    ctx->audio_return_focus = st->focus;
    st->focus = 0u;
    st->scroll = 0u;
    st->state_rev++;
    st->last_input_tick = tick;
    ui_state_sync_meta(ctx, st);
    ui_tip_hide(ctx, 0u);
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_AUDIO_EVT_OPEN, 0u, tick);
}

void ui_audio_screen_close(struct ui_ctx *ctx, ui_state *st, mt_tick_t tick) {
    if (!ctx || !st)
        return;
    ctx->audio_screen = 0u;
    st->focus = ctx->audio_return_focus < (uint16_t)UI_AUDIO_ROW_COUNT ? ctx->audio_return_focus
                                                                        : 3u;
    st->scroll = 0u;
    st->state_rev++;
    st->last_input_tick = tick;
    ui_state_sync_meta(ctx, st);
    ui_tip_hide(ctx, 0u);
    if (!(ctx->cfg.flags & UI_CFG_NO_SAVE))
        ui_request(ctx, st, UI_REQ_SAVE_SETTINGS, tick);
    ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_AUDIO_EVT_CLOSE, 1u, tick);
}

const char *ui_audio_row_title_key(uint16_t row) {
    static const char *keys[UI_AUDIO_ROW_COUNT] = {
        "audio.enabled",       "audio.master",       "audio.motors",      "audio.props",
        "audio.wind",          "audio.beeps",        "audio.beep_profile", "audio.quality",
        "audio.oversampling",  "audio.mute_unfocused"};
    return row < (uint16_t)UI_AUDIO_ROW_COUNT ? keys[row] : "";
}

static const char *audio_tip_key(uint16_t row) {
    static const char *keys[UI_AUDIO_ROW_COUNT] = {
        "audio.enabled_tip",       "audio.master_tip",       "audio.motors_tip",
        "audio.props_tip",         "audio.wind_tip",         "audio.beeps_tip",
        "audio.beep_profile_tip",  "audio.quality_tip",      "audio.oversampling_tip",
        "audio.mute_unfocused_tip"};
    return row < (uint16_t)UI_AUDIO_ROW_COUNT ? keys[row] : NULL;
}

void ui_audio_row_get(const struct ui_ctx *ctx, const ui_state *st, uint16_t row, char *buf,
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
    if (!ctx || !buf || cap == 0u || row >= (uint16_t)UI_AUDIO_ROW_COUNT)
        return;
    meta->arrows = 1;
    meta->tip_key = audio_tip_key(row);
    if (row != 0u && !ctx->audio.enabled)
        meta->disabled = 1u;
    switch (row) {
    case UI_AUDIO_FIELD_ENABLED:
        snprintf(buf, cap, "%s", ui_tr(ctx, ctx->audio.enabled ? "set.on" : "set.off"));
        break;
    case UI_AUDIO_FIELD_MASTER:
        snprintf(buf, cap, "%u %%", (unsigned)ctx->audio.master);
        break;
    case UI_AUDIO_FIELD_MOTORS:
        snprintf(buf, cap, "%u %%", (unsigned)ctx->audio.motors);
        break;
    case UI_AUDIO_FIELD_PROPS:
        snprintf(buf, cap, "%u %%", (unsigned)ctx->audio.props);
        break;
    case UI_AUDIO_FIELD_WIND:
        snprintf(buf, cap, "%u %%", (unsigned)ctx->audio.wind);
        break;
    case UI_AUDIO_FIELD_BEEPS:
        snprintf(buf, cap, "%u %%", (unsigned)ctx->audio.beeps);
        break;
    case UI_AUDIO_FIELD_BEEP_PROFILE:
        snprintf(buf, cap, "%s", ui_tr(ctx, ui_audio_beep_profile_key(ctx->audio.beep_profile)));
        break;
    case UI_AUDIO_FIELD_QUALITY:
        snprintf(buf, cap, "%s", ui_tr(ctx, ui_audio_quality_key(ctx->audio.quality)));
        break;
    case UI_AUDIO_FIELD_OVERSAMPLING:
        snprintf(buf, cap, "%s", ui_tr(ctx, ui_audio_oversampling_key(ctx->audio.oversampling)));
        break;
    case UI_AUDIO_FIELD_MUTE_UNFOCUSED:
        snprintf(buf, cap, "%s", ui_tr(ctx, ctx->audio.mute_unfocused ? "set.on" : "set.off"));
        break;
    default:
        meta->arrows = 0;
        break;
    }
}

void ui_audio_step(struct ui_ctx *ctx, ui_state *st, uint16_t row, int dir, mt_tick_t tick) {
    if (!ctx || !st || !ctx->audio_screen || dir == 0 || row >= (uint16_t)UI_AUDIO_ROW_COUNT)
        return;
    if (row != 0u && !ctx->audio.enabled)
        return;
    if (ui_audio_step_value(&ctx->audio, (uint8_t)row, dir)) {
        ui_audio_clamp(&ctx->audio);
        st->dirty = 1u;
        st->flags |= UI_STATE_FLAG_DIRTY;
        st->state_rev++;
        st->last_input_tick = tick;
        ui_emit_event(ctx, UI_EVT_VALUE_CHANGED, UI_AUDIO_EVT_FIELD_BASE + (uint32_t)row,
                      (uint32_t)(int32_t)dir, tick);
    }
}

void ui_audio_activate(struct ui_ctx *ctx, ui_state *st, uint16_t row, mt_tick_t tick) {
    if (!ctx || !st || !ctx->audio_screen || row >= (uint16_t)UI_AUDIO_ROW_COUNT)
        return;
    if (row != 0u && !ctx->audio.enabled)
        return;
    ui_audio_step(ctx, st, row, 1, tick);
}

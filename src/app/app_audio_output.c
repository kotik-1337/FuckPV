/* app_audio_output.c — T-258: интеграция audio_synth с mt_app (desktop).
 *
 * Маппинг настроек (ui_audio_settings) -> as_config/as_drone_desc, телеметрии
 * cp_state -> as_telemetry, событий приложения -> as_push_event/as_push_impact/
 * as_trigger_beeper, управление mute/паузой/фокусом и выводом через
 * mt_audio_device (SDL3 Audio в окне, null-sink в headless).
 *
 * Потоки: main пишет (as_push_telemetry/as_push_event/as_push_impact,
 * as_set_*), аудио-поток (SDL get-callback или headless-насос кадра) только
 * вызывает as_render. Обратных вызовов в симуляцию нет.
 */
#include "app_audio_output.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "mt_api/core_math.h"
#include "mt_api/fc_sitl.h"

/* Причины mute (для логов/счётчиков). */
enum {
    AAO_REASON_ACTIVE = 0,
    AAO_REASON_DISABLED,
    AAO_REASON_MENU,
    AAO_REASON_MINIMIZED,
    AAO_REASON_IDLE,
    AAO_REASON_FOCUS
};

static const char *aao_reason_name(int reason) {
    switch (reason) {
    case AAO_REASON_DISABLED:
        return "disabled";
    case AAO_REASON_MENU:
        return "menu";
    case AAO_REASON_MINIMIZED:
        return "minimized";
    case AAO_REASON_IDLE:
        return "idle";
    case AAO_REASON_FOCUS:
        return "focus";
    case AAO_REASON_ACTIVE:
    default:
        return "active";
    }
}

static ui_audio_settings aao_defaults(void) {
    ui_audio_settings s;
    s.enabled = 1u;
    s.master = (uint8_t)UI_AUDIO_MASTER_DEFAULT;
    s.motors = (uint8_t)UI_AUDIO_MOTORS_DEFAULT;
    s.props = (uint8_t)UI_AUDIO_PROPS_DEFAULT;
    s.wind = (uint8_t)UI_AUDIO_WIND_DEFAULT;
    s.beeps = (uint8_t)UI_AUDIO_BEEPS_DEFAULT;
    s.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    s.quality = (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    s.mute_unfocused = 1u;
    s.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
    return s;
}

static int aao_f32_ok(float v) {
    return (v == v) && (v <= 1.0e30f) && (v >= -1.0e30f);
}

static float aao_clampf(float v, float lo, float hi) {
    if (!(v == v))
        return lo;
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

static uint8_t aao_clamp_pct(uint8_t v) {
    return (v > 100u) ? 100u : v;
}

/* ------------------------------------------------------------------ mapping */

uint8_t app_audio_map_profile(uint8_t quality) {
    switch (quality) {
    case UI_AUDIO_QUALITY_LOW:
        return (uint8_t)AS_PROFILE_LOW;
    case UI_AUDIO_QUALITY_MEDIUM:
        return (uint8_t)AS_PROFILE_MEDIUM;
    case UI_AUDIO_QUALITY_HIGH:
        return (uint8_t)AS_PROFILE_HIGH;
    case UI_AUDIO_QUALITY_AUTO:
    default:
        return (uint8_t)AS_PROFILE_AUTO;
    }
}

uint16_t app_audio_effective_block_frames(uint8_t profile) {
    return (profile == (uint8_t)AS_PROFILE_LOW) ? (uint16_t)APP_AUDIO_OUTPUT_BLOCK_LOW
                                                : (uint16_t)APP_AUDIO_OUTPUT_BLOCK_MEDIUM;
}

uint8_t app_audio_map_beep_firmware(uint8_t beep_profile) {
    switch (beep_profile) {
    case UI_AUDIO_BEEP_PROFILE_BLUEJAY:
        return (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY;
    case UI_AUDIO_BEEP_PROFILE_BLHELI_S:
        return (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S;
    case UI_AUDIO_BEEP_PROFILE_OFF:
    default:
        return (uint8_t)AS_BEEP_FIRMWARE_NONE;
    }
}

uint32_t app_audio_map_oversampling(uint8_t oversampling) {
    switch (oversampling) {
    case UI_AUDIO_OVERSAMPLING_X2:
        return AS_OVERSAMPLING_X2;
    case UI_AUDIO_OVERSAMPLING_X4:
        return AS_OVERSAMPLING_X4;
    case UI_AUDIO_OVERSAMPLING_X8:
        return AS_OVERSAMPLING_X8;
    case UI_AUDIO_OVERSAMPLING_AUTO:
    default:
        return AS_OVERSAMPLING_AUTO;
    }
}

void app_audio_mapping_from_settings(const ui_audio_settings *s, app_audio_mapping *out) {
    ui_audio_settings d;
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!s) {
        d = aao_defaults();
        s = &d;
    }
    out->enabled = s->enabled ? 1u : 0u;
    out->quality = (s->quality < (uint8_t)UI_AUDIO_QUALITY_COUNT)
                       ? s->quality
                       : (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    out->oversampling = (s->oversampling < (uint8_t)UI_AUDIO_OVERSAMPLING_COUNT)
                            ? s->oversampling
                            : (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
    out->os_factor = app_audio_map_oversampling(out->oversampling);
    out->beep_profile = (s->beep_profile < (uint8_t)UI_AUDIO_BEEP_PROFILE_COUNT)
                            ? s->beep_profile
                            : (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    out->master = aao_clamp_pct(s->master);
    out->motors = aao_clamp_pct(s->motors);
    out->props = aao_clamp_pct(s->props);
    out->wind = aao_clamp_pct(s->wind);
    out->beeps = aao_clamp_pct(s->beeps);
    out->mute_unfocused = s->mute_unfocused ? 1u : 0u;
    out->profile = app_audio_map_profile(out->quality);
    out->block_frames = app_audio_effective_block_frames(out->profile);
    out->beep_firmware = app_audio_map_beep_firmware(out->beep_profile);
    out->startup_beep_enable =
        (out->beeps > 0u && out->beep_profile != (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF) ? 1u : 0u;
    out->beacon_enable = out->startup_beep_enable;
    /* beeps=0 % глушит все ESC-события (startup/arm/disarm/beacon), как в web. */
    if (out->beeps == 0u)
        out->beep_firmware = (uint8_t)AS_BEEP_FIRMWARE_NONE;
    {
        uint32_t bs = ((uint32_t)out->beeps * 40u + 40u) / 80u;
        if (bs < 1u)
            bs = 1u;
        if (bs > 255u)
            bs = 255u;
        out->beep_strength = (uint8_t)bs;
    }
    out->master_gain = (float)out->master / 100.0f;
    out->motor_gain =
        (out->motors > 0u) ? ((float)out->motors / 100.0f) : APP_AUDIO_OUTPUT_MIN_GAIN;
    out->prop_gain =
        (out->props > 0u) ? ((float)out->props / 100.0f) : APP_AUDIO_OUTPUT_MIN_GAIN;
    out->wind_gain_coeff =
        ((out->wind > 0u) ? ((float)out->wind / 100.0f) : APP_AUDIO_OUTPUT_MIN_GAIN) / 900.0f;
}

int app_audio_build_config(const ui_audio_settings *s, as_config *out) {
    app_audio_mapping m;
    if (!out)
        return -1;
    app_audio_mapping_from_settings(s, &m);
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(as_config);
    out->sample_rate = APP_AUDIO_OUTPUT_RATE;
    out->max_voices = AS_MAX_VOICES_DEFAULT;
    out->master_gain = m.master_gain;
    out->profile = m.profile;
    out->channels = APP_AUDIO_OUTPUT_CHANNELS;
    out->block_frames = m.block_frames;
    out->flags = 0u;
    out->limiter_ceiling = 0.0f; /* 0 => 0.89 по контракту */
    return 0;
}

/* ------------------------------------------------------------------ desc */

typedef struct {
    uint8_t pole_pairs[AS_MOTORS];
    uint8_t blades[AS_MOTORS];
    uint8_t spin_dir[AS_MOTORS];
    float pos[AS_MOTORS][3];
    float prop_dia;
    float prop_pitch;
    float rpm_max[AS_MOTORS];
} aao_preset;

static float aao_pitch_fallback(float dia) {
    if (!aao_f32_ok(dia) || dia <= 0.0f)
        return 0.11684f;
    if (dia <= 0.09f) /* 3" */
        return 0.075f;
    if (dia >= 0.15f) /* 7" */
        return 0.127f;
    return 0.114f; /* 5" */
}

static void aao_preset_defaults(aao_preset *p) {
    static const float def_pos[4][3] = {
        {0.105f, 0.105f, 0.0f},
        {-0.105f, -0.105f, 0.0f},
        {0.105f, -0.105f, 0.0f},
        {-0.105f, 0.105f, 0.0f},
    };
    uint32_t i;
    memset(p, 0, sizeof(*p));
    for (i = 0u; i < AS_MOTORS; i++) {
        p->pole_pairs[i] = 7u;
        p->blades[i] = 3u;
        p->spin_dir[i] = (i < 2u) ? 0u : 1u;
        p->pos[i][0] = def_pos[i][0];
        p->pos[i][1] = def_pos[i][1];
        p->pos[i][2] = def_pos[i][2];
    }
    p->prop_dia = 0.127f;
    p->prop_pitch = aao_pitch_fallback(p->prop_dia);
    for (i = 0u; i < AS_MOTORS; i++) p->rpm_max[i] = 40000.0f;
}

static void aao_extract_preset(const cp_desc *preset, aao_preset *p) {
    uint32_t i;
    int k;
    aao_preset_defaults(p);
    if (!preset)
        return;
    for (i = 0u; i < AS_MOTORS; i++) {
        float kv = preset->powertrain.motor[i].kv;
        uint32_t cells = preset->powertrain.battery.cells_series;
        float rpm_max;
        if (!(kv > 0.0f) || !aao_f32_ok(kv)) kv = 1750.0f;
        if (cells < 1u || cells > 12u) cells = 6u;
        rpm_max = kv * (float)cells * 4.2f * 0.70f;
        if (!aao_f32_ok(rpm_max) || rpm_max < 5000.0f) rpm_max = 5000.0f;
        if (rpm_max > 80000.0f) rpm_max = 80000.0f;
        p->rpm_max[i] = rpm_max;
        uint8_t pp = preset->powertrain.motor[i].pole_pairs;
        uint8_t bl = preset->powertrain.prop[i].blades;
        float sd = preset->body.spin_dir[i];
        if (pp >= 1u && pp <= 32u)
            p->pole_pairs[i] = pp;
        if (bl >= 2u && bl <= 8u)
            p->blades[i] = bl;
        if (aao_f32_ok(sd) && sd != 0.0f)
            p->spin_dir[i] = (sd > 0.0f) ? 0u : 1u;
        for (k = 0; k < 3; k++) {
            float v = preset->body.arm_pos_m[i][k];
            if (aao_f32_ok(v))
                p->pos[i][k] = v;
        }
    }
    {
        float dia = preset->powertrain.prop[0].diameter_m;
        float pitch = preset->powertrain.prop[0].pitch_m;
        if (aao_f32_ok(dia) && dia >= 0.01f && dia <= 1.0f)
            p->prop_dia = dia;
        if (aao_f32_ok(pitch) && pitch >= 0.001f && pitch <= 1.0f)
            p->prop_pitch = pitch;
        else
            p->prop_pitch = aao_pitch_fallback(p->prop_dia);
    }
}

static void aao_fill_desc(const aao_preset *p, const ui_audio_settings *s, as_drone_desc *out) {
    app_audio_mapping m;
    uint32_t i;
    app_audio_mapping_from_settings(s, &m);
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(as_drone_desc);
    for (i = 0u; i < AS_MOTORS; i++) {
        out->pole_pairs[i] = p->pole_pairs[i];
        out->blades[i] = p->blades[i];
        out->pwm_khz[i] = (uint8_t)APP_AUDIO_OUTPUT_PWM_KHZ;
        out->spin_dir[i] = p->spin_dir[i];
        out->rotor_pos_frd[i][0] = p->pos[i][0];
        out->rotor_pos_frd[i][1] = p->pos[i][1];
        out->rotor_pos_frd[i][2] = p->pos[i][2];
        out->rpm_max[i] = p->rpm_max[i];
    }
    out->prop_dia_m = p->prop_dia;
    out->prop_pitch_m = p->prop_pitch;
    out->frame_mode_count = 0u; /* 0 => 6 мод по умолчанию */
    out->motor_gain = m.motor_gain;
    out->prop_gain = m.prop_gain;
    out->wind_gain_coeff = m.wind_gain_coeff;
    out->beep_firmware = m.beep_firmware;
    out->beep_strength = m.beep_strength;
    out->startup_beep_enable = m.startup_beep_enable;
    out->beacon_enable = m.beacon_enable;
    out->beacon_delay_s = 0.0f; /* 0 => 600 с */
    out->beep_source = AS_BEEP_SOURCE_SYNTH; /* v1.2: встроенный синтез писков T-261 */
    /* melody[] и _reserved[] — нули (встроенная мелодия/дефолты). */
}

int app_audio_build_desc(const cp_desc *preset, const ui_audio_settings *s,
                         as_drone_desc *out) {
    aao_preset p;
    if (!out)
        return -1;
    aao_extract_preset(preset, &p);
    aao_fill_desc(&p, s, out);
    return 0;
}

/* ------------------------------------------------------------------ telemetry */

void app_audio_build_telemetry(const cp_state *st, mt_tick_t tick, as_telemetry *out) {
    uint32_t i;
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->tick = tick;
    if (!st)
        return;
    for (i = 0u; i < AS_MOTORS; i++) {
        float va = st->v_i_m_s[i];
        out->rpm[i] = aao_clampf(st->rpm[i], -40000.0f, 40000.0f);
        out->cmd[i] = aao_clampf(st->motor_cmd_applied[i], 0.0f, 1.0f);
        out->thrust_n[i] = aao_clampf(st->thrust_n[i], 0.0f, 50.0f);
        if (!aao_f32_ok(va) || va <= 0.0f)
            va = st->airspeed_m_s;
        out->v_ax_m_s[i] = aao_clampf(va, 0.0f, 80.0f);
    }
    out->airspeed_m_s = aao_clampf(st->airspeed_m_s, 0.0f, 80.0f);
    out->vbat_v = aao_clampf(st->vbat_v, 0.0f, 30.0f);
    out->ibat_a = aao_clampf(st->ibat_a, 0.0f, 200.0f);
    {
        float wx = aao_f32_ok(st->wind_world.x) ? st->wind_world.x : 0.0f;
        float wy = aao_f32_ok(st->wind_world.y) ? st->wind_world.y : 0.0f;
        float wz = aao_f32_ok(st->wind_world.z) ? st->wind_world.z : 0.0f;
        float mag = sqrtf(wx * wx + wy * wy + wz * wz);
        if (!aao_f32_ok(mag))
            mag = 0.0f;
        /* Базовый множитель ветра 1.0; порывы окружения добавляют до +1.0. */
        out->wind_gain = aao_clampf(1.0f + mag / 6.0f, 0.0f, 2.0f);
    }
    out->contact = ((st->flags & CP_STATE_FLAG_CONTACT) != 0u || st->contact_flags != 0u) ? 1.0f
                                                                                         : 0.0f;
    out->gyro_body[0] = aao_f32_ok(st->gyro_body.x) ? st->gyro_body.x : 0.0f;
    out->gyro_body[1] = aao_f32_ok(st->gyro_body.y) ? st->gyro_body.y : 0.0f;
    out->gyro_body[2] = aao_f32_ok(st->gyro_body.z) ? st->gyro_body.z : 0.0f;
    out->contact_flags = st->contact_flags;
    out->ambient = 0.0f;
}

/* ------------------------------------------------------------------ events */

const char *app_audio_event_name(uint32_t type) {
    switch (type) {
    case AS_EVENT_STARTUP:
        return "startup";
    case AS_EVENT_ARM:
        return "arm";
    case AS_EVENT_DISARM:
        return "disarm";
    case AS_EVENT_BEACON:
        return "beacon";
    case AS_EVENT_RESPAWN:
        return "respawn";
    case AS_EVENT_BEEP_1:
        return "beep1";
    case AS_EVENT_BEEP_2:
        return "beep2";
    case AS_EVENT_BEEP_3:
        return "beep3";
    case AS_EVENT_BEEP_4:
        return "beep4";
    case AS_EVENT_BEEP_5:
        return "beep5";
    case AS_EVENT_SIGNAL_LOST:
        return "signal_lost";
    case AS_EVENT_MOTOR_STALLED:
        return "motor_stalled";
    default:
        return "unknown";
    }
}

void app_audio_make_event(mt_tick_t tick, uint32_t type, float strength, as_event *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->tick = tick;
    out->type = type;
    out->flags = 0u;
    if (!(strength == strength))
        strength = 1.0f;
    if (strength <= 0.0f)
        strength = 1.0f;
    if (strength > 1.0f)
        strength = 1.0f;
    out->strength = strength;
}

void app_audio_make_impact(mt_tick_t tick, float strength, const float pos_frd[3],
                           uint8_t surface, as_impact *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    out->tick = tick;
    if (!(strength == strength))
        strength = 0.5f;
    if (strength < 0.0f)
        strength = 0.0f;
    if (strength > 1.0f)
        strength = 1.0f;
    out->strength = strength;
    if (pos_frd) {
        out->pos_frd[0] = aao_f32_ok(pos_frd[0]) ? pos_frd[0] : 0.0f;
        out->pos_frd[1] = aao_f32_ok(pos_frd[1]) ? pos_frd[1] : 0.0f;
        out->pos_frd[2] = aao_f32_ok(pos_frd[2]) ? pos_frd[2] : 0.0f;
    }
    out->surface = surface;
}

/* ------------------------------------------------------------------ runtime */

static void aao_render_bridge(void *user, float *out, uint32_t frames, uint32_t channels) {
    (void)user;
    as_render(out, frames, channels);
}

static void aao_apply_preset_fields(app_audio_output *ao, const cp_desc *preset) {
    aao_preset p;
    uint32_t i;
    int k;
    aao_extract_preset(preset, &p);
    ao->has_preset = preset ? 1 : 0;
    for (i = 0u; i < AS_MOTORS; i++) {
        ao->preset_pole_pairs[i] = p.pole_pairs[i];
        ao->preset_blades[i] = p.blades[i];
        ao->preset_spin_dir[i] = p.spin_dir[i];
        for (k = 0; k < 3; k++)
            ao->preset_pos[i][k] = p.pos[i][k];
    }
    ao->preset_prop_dia = p.prop_dia;
    ao->preset_prop_pitch = p.prop_pitch;
}

static void aao_build_ao_desc(const app_audio_output *ao, as_drone_desc *out) {
    aao_preset p;
    uint32_t i;
    int k;
    memset(&p, 0, sizeof(p));
    for (i = 0u; i < AS_MOTORS; i++) {
        p.pole_pairs[i] = ao->preset_pole_pairs[i];
        p.blades[i] = ao->preset_blades[i];
        p.spin_dir[i] = ao->preset_spin_dir[i];
        for (k = 0; k < 3; k++)
            p.pos[i][k] = ao->preset_pos[i][k];
    }
    p.prop_dia = ao->preset_prop_dia;
    p.prop_pitch = ao->preset_prop_pitch;
    aao_fill_desc(&p, &ao->settings, out);
    /* T-006: реальная мелодия/startup_beep из settings_esc.json (Bluejay v0.21). */
    if (ao->esc_melody_set && ao->esc_melody_len > 0u) {
        uint8_t n = ao->esc_melody_len;
        if (n > (uint8_t)AS_BEEP_MELODY_BYTES) n = (uint8_t)AS_BEEP_MELODY_BYTES;
        memcpy(out->melody, ao->esc_melody, n);
    }
    if (ao->esc_cfg_known && ao->esc_startup_beep == 0u)
        out->startup_beep_enable = 0u;
}

static void aao_log_desc(const as_drone_desc *d, const app_audio_mapping *m) {
    printf("mt_app: AUDIO_DESC prop_dia=%.5f prop_pitch=%.5f blades=%u pole_pairs=%u "
           "pwm_khz=%u beep_fw=%u beep_strength=%u beep_source=%u startup=%u beacon=%u "
           "motor_gain=%.4f prop_gain=%.4f wind_coeff=%.8f oversampling=%u os_factor=%u\n",
           (double)d->prop_dia_m, (double)d->prop_pitch_m, (unsigned)d->blades[0],
           (unsigned)d->pole_pairs[0], (unsigned)d->pwm_khz[0], (unsigned)d->beep_firmware,
           (unsigned)d->beep_strength, (unsigned)d->beep_source,
           (unsigned)d->startup_beep_enable, (unsigned)d->beacon_enable,
           (double)d->motor_gain, (double)d->prop_gain, (double)d->wind_gain_coeff,
           (unsigned)m->oversampling, (unsigned)m->os_factor);
}

static int aao_rebuild_desc(app_audio_output *ao) {
    as_drone_desc d;
    int rc;
    app_audio_mapping m;
    if (!ao || !ao->initialized)
        return 0;
    aao_build_ao_desc(ao, &d);
    app_audio_mapping_from_settings(&ao->settings, &m);
    ao->last_block_frames = m.block_frames;
    rc = as_set_drone_desc(&d);
    if (rc == MT_OK)
        ao->stat_desc_updates++;
    aao_log_desc(&d, &m);
    return rc;
}

static void aao_try_device(app_audio_output *ao) {
    mt_audio_device_desc dd;
    app_audio_mapping m;
    if (!ao || ao->dev || ao->device_attempted || ao->device_failed)
        return;
    if (!ao->allow_device || ao->cli_off || !ao->settings.enabled)
        return;
    ao->device_attempted = 1;
    app_audio_mapping_from_settings(&ao->settings, &m);
    memset(&dd, 0, sizeof(dd));
    dd.sample_rate = APP_AUDIO_OUTPUT_RATE;
    dd.channels = APP_AUDIO_OUTPUT_CHANNELS;
    dd.block_frames = m.block_frames;
    dd.render = aao_render_bridge;
    dd.user = ao;
    ao->dev = mt_audio_device_create(&dd);
    if (ao->dev) {
        ao->device_resumed = 0;
        printf("mt_app: AUDIO_DEVICE state=ok backend=%s rate=%u channels=%u block_frames=%u\n",
               mt_audio_device_backend_name(), (unsigned)APP_AUDIO_OUTPUT_RATE,
               (unsigned)APP_AUDIO_OUTPUT_CHANNELS, (unsigned)m.block_frames);
    } else {
        ao->device_failed = 1;
        printf("mt_app: AUDIO_DEVICE state=unavailable backend=%s reason=%s\n",
               mt_audio_device_backend_name(), mt_audio_device_last_error());
    }
}

static void aao_push_event_ex(app_audio_output *ao, mt_tick_t tick, uint32_t type, float strength,
                              const char *source, const char *kind, uint8_t tone) {
    as_event ev;
    if (!ao || !ao->initialized || ao->cli_off)
        return;
    app_audio_make_event(tick, type, strength, &ev);
    as_push_event(&ev);
    if (type < 16u)
        ao->stat_events[type]++;
    if (type == AS_EVENT_STARTUP)
        ao->stat_startups++;
    printf("mt_app: AUDIO_EVENT type=%s tick=%llu source=%s", app_audio_event_name(type),
           (unsigned long long)tick, source ? source : "app");
    if (kind && kind[0])
        printf(" kind=%s", kind);
    if (tone != 0u)
        printf(" tone=%u", (unsigned)tone);
    printf("\n");
}

static void aao_push_event(app_audio_output *ao, mt_tick_t tick, uint32_t type, float strength) {
    aao_push_event_ex(ao, tick, type, strength, "app", NULL, 0u);
}

static void aao_push_impact(app_audio_output *ao, mt_tick_t tick, float strength,
                            const float pos_frd[3], uint8_t surface) {
    as_impact imp;
    if (!ao || !ao->initialized || ao->cli_off)
        return;
    app_audio_make_impact(tick, strength, pos_frd, surface, &imp);
    as_push_impact(&imp);
    ao->stat_impacts++;
    printf("mt_app: AUDIO_IMPACT strength=%.2f surface=%u tick=%llu\n", (double)imp.strength,
           (unsigned)imp.surface, (unsigned long long)tick);
}

static void aao_push_beeper(app_audio_output *ao, uint16_t freq, uint16_t dur_ms,
                            const char *reason) {
    app_audio_mapping m;
    if (!ao || !ao->initialized || ao->cli_off || !ao->settings.enabled)
        return;
    app_audio_mapping_from_settings(&ao->settings, &m);
    if (m.beeps == 0u || m.beep_profile == (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF)
        return;
    as_trigger_beeper(freq, dur_ms);
    ao->stat_beepers++;
    printf("mt_app: AUDIO_BEEPER reason=%s freq=%u duration_ms=%u source=bf\n",
           reason ? reason : "-", (unsigned)freq, (unsigned)dur_ms);
}

void app_audio_output_set_esc_config(app_audio_output *ao, const uint8_t *melody,
                                     uint8_t melody_len, int startup_beep) {
    if (!ao)
        return;
    memset(ao->esc_melody, 0, sizeof(ao->esc_melody));
    if (melody && melody_len > 0u) {
        uint8_t n = melody_len;
        if (n > (uint8_t)sizeof(ao->esc_melody)) n = (uint8_t)sizeof(ao->esc_melody);
        memcpy(ao->esc_melody, melody, n);
        ao->esc_melody_len = n;
        ao->esc_melody_set = 1u;
    } else {
        ao->esc_melody_len = 0u;
        ao->esc_melody_set = 0u;
    }
    ao->esc_startup_beep = startup_beep ? 1u : 0u;
    ao->esc_cfg_known = 1u;
    if (ao->initialized && !ao->cli_off)
        (void)aao_rebuild_desc(ao);
}

void app_audio_output_push_esc_event(app_audio_output *ao, mt_tick_t tick, uint8_t kind,
                                     uint8_t tone_id, float freq_hz, float duration_ms,
                                     uint8_t strength) {
    (void)freq_hz;
    (void)duration_ms;
    (void)strength;
    if (!ao || ao->cli_off)
        return;
    ao->stat_esc_events++;
    /* События 4 ESC приходят одним тиком (ALL_MOTORS/стартовая мелодия): один звук. */
    if (ao->esc_dedup_valid && ao->esc_dedup_tick == tick && ao->esc_dedup_kind == kind &&
        ao->esc_dedup_tone == tone_id)
        return;
    ao->esc_dedup_valid = 1;
    ao->esc_dedup_tick = tick;
    ao->esc_dedup_kind = kind;
    ao->esc_dedup_tone = tone_id;
    switch (kind) {
    case 1u: /* CP_ESC_EV_BEEP (CMD_BEEP1..5) */
        if (tone_id >= 1u && tone_id <= 5u)
            aao_push_event_ex(ao, tick, (uint32_t)AS_EVENT_BEEP_1 + (uint32_t)(tone_id - 1u),
                              1.0f, "esc", "beep", tone_id);
        break;
    case 2u: /* STARTUP_MELODY */
        aao_push_event_ex(ao, tick, AS_EVENT_STARTUP, 1.0f, "esc", "startup_melody", 0u);
        break;
    case 3u: /* F1_SHORT */
        aao_push_event_ex(ao, tick, AS_EVENT_DISARM, 1.0f, "esc", "f1_short", tone_id);
        break;
    case 4u: /* F2_SHORT */
        aao_push_event_ex(ao, tick, AS_EVENT_ARM, 1.0f, "esc", "f2_short", tone_id);
        break;
    case 5u: /* BEACON */
        aao_push_event_ex(ao, tick, AS_EVENT_BEACON, 1.0f, "esc", "beacon", tone_id);
        break;
    case 6u: /* SIGNAL_LOST */
        aao_push_event_ex(ao, tick, AS_EVENT_SIGNAL_LOST, 1.0f, "esc", "signal_lost", tone_id);
        break;
    case 7u: /* MOTOR_STALLED */
        aao_push_event_ex(ao, tick, AS_EVENT_MOTOR_STALLED, 1.0f, "esc", "motor_stalled", tone_id);
        break;
    case 8u: /* SAVE_SETTINGS — обрабатывается app_esc_settings_on_event */
        ao->stat_esc_save_events++;
        break;
    default:
        break;
    }
}

void app_audio_output_push_beeper_edge(app_audio_output *ao, mt_tick_t tick, uint32_t time_us,
                                       int on, uint16_t freq_hz, const char *reason) {
    (void)tick;
    if (!ao || ao->cli_off)
        return;
    if (on) {
        if (!ao->beeper_on) {
            ao->beeper_on = 1;
            ao->beeper_on_time_us = time_us;
            ao->beeper_freq_hz = freq_hz ? freq_hz : 2700u;
        }
        return;
    }
    if (!ao->beeper_on)
        return;
    ao->beeper_on = 0;
    uint32_t dur_us = (time_us >= ao->beeper_on_time_us)
                          ? (time_us - ao->beeper_on_time_us)
                          : 0u;
    /* BF beeperSilence может дать on/off в одном тике (0 мкс) — не озвучиваем. */
    if (dur_us < 1000u)
        return;
    uint32_t dur_ms = (dur_us + 500u) / 1000u;
    if (dur_ms == 0u)
        dur_ms = 1u;
    if (dur_ms > 2000u)
        dur_ms = 2000u;
    uint16_t f = ao->beeper_freq_hz ? ao->beeper_freq_hz : (freq_hz ? freq_hz : 2700u);
    aao_push_beeper(ao, f, (uint16_t)dur_ms, reason ? reason : "bf");
}

static void aao_contact_pos_frd(const cp_state *st, float out[3]) {
    mt_vec3 delta;
    mt_vec3 frd;
    out[0] = 0.0f;
    out[1] = 0.0f;
    out[2] = 0.0f;
    if (!st)
        return;
    if (!aao_f32_ok(st->last_contact_point.x) || !aao_f32_ok(st->last_contact_point.y) ||
        !aao_f32_ok(st->last_contact_point.z) || !aao_f32_ok(st->pose.pos.x) ||
        !aao_f32_ok(st->pose.pos.y) || !aao_f32_ok(st->pose.pos.z))
        return;
    delta.x = st->last_contact_point.x - st->pose.pos.x;
    delta.y = st->last_contact_point.y - st->pose.pos.y;
    delta.z = st->last_contact_point.z - st->pose.pos.z;
    memset(&frd, 0, sizeof(frd));
    mt_quat_unrotate_vec3(&frd, st->pose.rot, delta);
    if (aao_f32_ok(frd.x) && aao_f32_ok(frd.y) && aao_f32_ok(frd.z)) {
        out[0] = frd.x;
        out[1] = frd.y;
        out[2] = frd.z;
    }
}

static uint8_t aao_contact_surface(const cp_state *st) {
    if (!st || st->contact_flags == 0u)
        return 0u;
    if (aao_f32_ok(st->last_contact_normal.y) && st->last_contact_normal.y > 0.5f)
        return 0u;
    return 1u;
}

void app_audio_output_init(app_audio_output *ao) {
    if (!ao)
        return;
    memset(ao, 0, sizeof(*ao));
    ao->settings = aao_defaults();
    ao->settings_valid = 1;
    ao->last_muted = -1;
    ao->last_reason = -1;
}

int app_audio_output_start(app_audio_output *ao, const ui_audio_settings *s,
                           const cp_desc *preset, int cli_off, int allow_device, int headless) {
    as_config cfg;
    app_audio_mapping m;
    int rc;
    if (!ao)
        return -1;
    app_audio_output_init(ao);
    ao->cli_off = cli_off ? 1 : 0;
    ao->allow_device = allow_device ? 1 : 0;
    ao->headless = headless ? 1 : 0;
    ao->settings = s ? *s : aao_defaults();
    ao->settings_valid = 1;
    aao_apply_preset_fields(ao, preset);
    if (ao->cli_off) {
        printf("mt_app: AUDIO_INIT ok=0 reason=no-audio\n");
        return 0;
    }
    if (app_audio_build_config(&ao->settings, &cfg) != 0) {
        printf("mt_app: AUDIO_INIT ok=0 reason=config\n");
        return -1;
    }
    rc = as_init(&cfg, APP_AUDIO_OUTPUT_RATE, 0u);
    if (rc != MT_OK) {
        printf("mt_app: AUDIO_INIT ok=0 reason=as_init rc=%d\n", rc);
        return -1;
    }
    ao->initialized = 1;
    ao->started = 1;
    app_audio_mapping_from_settings(&ao->settings, &m);
    ao->last_block_frames = m.block_frames;
    as_set_master_gain(m.master_gain);
    (void)as_set_oversampling(m.os_factor);
    as_set_muted(1u);
    ao->last_muted = -1; /* первый update_state залогирует фактическое состояние */
    (void)aao_rebuild_desc(ao);
    printf("mt_app: AUDIO_INIT ok=1 profile=%u block_frames=%u master_gain=%.2f enabled=%u "
           "beep_fw=%u beeps=%u quality=%u oversampling=%u os_factor=%u\n",
           (unsigned)m.profile, (unsigned)m.block_frames, (double)m.master_gain,
           (unsigned)m.enabled, (unsigned)m.beep_firmware, (unsigned)m.beeps,
           (unsigned)m.quality, (unsigned)m.oversampling, (unsigned)m.os_factor);
    if (ao->headless)
        printf("mt_app: AUDIO_DEVICE state=null headless=1\n");
    return 0;
}

void app_audio_output_shutdown(app_audio_output *ao) {
    if (!ao)
        return;
    if (ao->dev) {
        mt_audio_device_destroy(ao->dev);
        ao->dev = NULL;
        ao->device_resumed = 0;
    }
    if (ao->initialized) {
        as_shutdown();
        ao->initialized = 0;
    }
    if (ao->started)
        printf("mt_app: AUDIO_SHUTDOWN\n");
    ao->started = 0;
}

void app_audio_output_set_preset(app_audio_output *ao, const cp_desc *preset) {
    if (!ao)
        return;
    aao_apply_preset_fields(ao, preset);
    if (ao->initialized && !ao->cli_off)
        (void)aao_rebuild_desc(ao);
}

void app_audio_output_apply_settings(app_audio_output *ao, const ui_audio_settings *s) {
    ui_audio_settings next;
    app_audio_mapping m;
    app_audio_mapping oldm;
    int had;
    int enabled_changed = 0;
    if (!ao || !s)
        return;
    next = *s;
    had = ao->settings_valid;
    if (had && memcmp(&ao->settings, &next, sizeof(next)) == 0)
        return;
    if (had)
        app_audio_mapping_from_settings(&ao->settings, &oldm);
    ao->settings = next;
    ao->settings_valid = 1;
    app_audio_mapping_from_settings(&ao->settings, &m);
    if (had)
        enabled_changed = (oldm.enabled != m.enabled) ? 1 : 0;
    else
        oldm = m;
    ao->stat_settings_applied++;
    printf("mt_app: AUDIO_APPLY enabled=%u master=%u motors=%u props=%u wind=%u beeps=%u "
           "beep_profile=%u quality=%u oversampling=%u mute_unfocused=%u profile=%u "
           "master_gain=%.2f motor_gain=%.4f prop_gain=%.4f beep_fw=%u os_factor=%u\n",
           (unsigned)m.enabled, (unsigned)m.master, (unsigned)m.motors, (unsigned)m.props,
           (unsigned)m.wind, (unsigned)m.beeps, (unsigned)m.beep_profile, (unsigned)m.quality,
           (unsigned)m.oversampling, (unsigned)m.mute_unfocused, (unsigned)m.profile,
           (double)m.master_gain, (double)m.motor_gain, (double)m.prop_gain,
           (unsigned)m.beep_firmware, (unsigned)m.os_factor);
    if (!ao->started || !ao->initialized || ao->cli_off)
        return;
    as_set_master_gain(m.master_gain);
    if (oldm.profile != m.profile)
        (void)as_set_profile((as_profile)m.profile);
    if (oldm.os_factor != m.os_factor) (void)as_set_oversampling(m.os_factor);
    (void)aao_rebuild_desc(ao);
    if (enabled_changed) {
        ao->prev_armed_valid = 0;
        ao->prev_armed = 0;
    }
}

void app_audio_output_mark_flight_start(app_audio_output *ao) {
    if (!ao || !ao->initialized || ao->cli_off)
        return;
    as_reset();
    ao->pending_startup = 0; /* T-006: STARTUP — только реальное событие ESC */
    ao->pending_respawn = 0;
    ao->esc_dedup_valid = 0;
    ao->beeper_on = 0;
    ao->prev_armed_valid = 0;
    ao->prev_armed = 0;
    ao->prev_crashed = 0;
    ao->prev_respawned = 0;
    ao->prev_failsafe = 0;
    ao->prev_bat_cutoff = 0;
    ao->prev_impact_energy = 0.0f;
    ao->impact_cooldown_until = 0;
}

void app_audio_output_restart(app_audio_output *ao) {
    if (!ao || !ao->initialized || ao->cli_off)
        return;
    as_reset();
    ao->pending_respawn = 1;
    ao->pending_startup = 0; /* T-006: STARTUP — только реальное событие ESC */
    ao->esc_dedup_valid = 0;
    ao->beeper_on = 0;
    ao->prev_armed_valid = 0;
    ao->prev_armed = 0;
    ao->prev_crashed = 0;
    ao->prev_respawned = 0;
    ao->prev_failsafe = 0;
    ao->prev_bat_cutoff = 0;
    ao->prev_impact_energy = 0.0f;
    ao->impact_cooldown_until = 0;
}

void app_audio_output_push_tick(app_audio_output *ao, const cp_state *st, mt_tick_t tick,
                                int armed, uint32_t fc_status_flags, float crash_energy_j) {
    as_telemetry t;
    int crashed;
    int respawned;
    float energy;
    (void)armed;
    (void)fc_status_flags;
    if (!ao || !st || !ao->initialized || ao->cli_off || !ao->settings.enabled)
        return;
    ao->last_tick = tick;
    app_audio_build_telemetry(st, tick, &t);
    as_push_telemetry(&t);
    ao->stat_telemetry++;

    /* T-006: синтетические ARM/DISARM по FC_STATUS_ARMED удалены — реальные
     * источники: BF-бипер (BEEPER_ARMING/DISARMING) и ESC f1/f2_short. */

    /* Удар/краш: энергия последнего удара из cp_state, сила — доля crash_energy_j. */
    crashed = (st->flags & CP_STATE_FLAG_CRASHED) != 0u;
    if (crashed && !ao->prev_crashed && tick >= ao->impact_cooldown_until) {
        float strength = 0.6f;
        float pos[3];
        uint8_t surface;
        energy = aao_f32_ok(st->impact_energy_j) ? st->impact_energy_j : 0.0f;
        if (aao_f32_ok(crash_energy_j) && crash_energy_j > 0.0f && energy > 0.0f)
            strength = energy / crash_energy_j;
        aao_contact_pos_frd(st, pos);
        surface = aao_contact_surface(st);
        aao_push_impact(ao, tick, aao_clampf(strength, 0.25f, 1.0f), pos, surface);
        ao->impact_cooldown_until = tick + 800u; /* 100 мс при 8 кГц */
    }
    ao->prev_crashed = crashed;

    /* Новый удар по энергии (касания/препятствия), без дубля краша. */
    energy = aao_f32_ok(st->impact_energy_j) ? st->impact_energy_j : 0.0f;
    if (!crashed && energy > ao->prev_impact_energy + 0.25f &&
        tick >= ao->impact_cooldown_until) {
        float strength = 0.3f;
        float pos[3];
        uint8_t surface;
        if (aao_f32_ok(crash_energy_j) && crash_energy_j > 0.0f)
            strength = energy / crash_energy_j;
        aao_contact_pos_frd(st, pos);
        surface = aao_contact_surface(st);
        aao_push_impact(ao, tick, aao_clampf(strength, 0.1f, 1.0f), pos, surface);
        ao->impact_cooldown_until = tick + 400u;
    }
    ao->prev_impact_energy = energy;

    /* Респавн (CP_STATE_FLAG_RESPAWNED на тике) -> AS_EVENT_RESPAWN. */
    respawned = (st->flags & CP_STATE_FLAG_RESPAWNED) != 0u;
    if (respawned && !ao->prev_respawned)
        aao_push_event(ao, tick, AS_EVENT_RESPAWN, 1.0f);
    ao->prev_respawned = respawned;

    /* T-006: синтетические failsafe/bat_cutoff биперы удалены — BF-бипер
     * выдаёт реальные последовательности через push_beeper_edge(). */
}

void app_audio_output_update_state(app_audio_output *ao, int in_menu, int focus_lost,
                                   int minimized, int flight_active) {
    int active;
    int reason;
    int muted;
    int want_resumed;
    int log_change;
    if (!ao || !ao->started || !ao->initialized)
        return;
    active = (!in_menu && !minimized && flight_active) ? 1 : 0;
    if (!ao->settings.enabled || ao->cli_off)
        reason = AAO_REASON_DISABLED;
    else if (in_menu)
        reason = AAO_REASON_MENU;
    else if (minimized)
        reason = AAO_REASON_MINIMIZED;
    else if (!flight_active)
        reason = AAO_REASON_IDLE;
    else if (focus_lost && ao->settings.mute_unfocused)
        reason = AAO_REASON_FOCUS;
    else
        reason = AAO_REASON_ACTIVE;
    muted = (reason != AAO_REASON_ACTIVE) ? 1 : 0;
    log_change = 0;
    if (muted != ao->last_muted) {
        as_set_muted(muted ? 1u : 0u);
        ao->last_muted = muted;
        ao->stat_mutes++;
        log_change = 1;
    }
    if (reason != ao->last_reason) {
        ao->last_reason = reason;
        log_change = 1;
    }
    if (log_change) {
        printf("mt_app: AUDIO_MUTE muted=%d reason=%s menu=%d focus=%d minimized=%d flight=%d\n",
               muted, aao_reason_name(reason), in_menu ? 1 : 0, focus_lost ? 1 : 0,
               minimized ? 1 : 0, flight_active ? 1 : 0);
    }
    aao_try_device(ao);
    want_resumed = (active && ao->settings.enabled && !ao->cli_off) ? 1 : 0;
    if (ao->dev) {
        if (want_resumed && !ao->device_resumed) {
            if (mt_audio_device_resume(ao->dev) == 0) {
                ao->device_resumed = 1;
                printf("mt_app: AUDIO_DEVICE state=resumed\n");
            }
        } else if (!want_resumed && ao->device_resumed) {
            if (mt_audio_device_pause(ao->dev) == 0) {
                ao->device_resumed = 0;
                printf("mt_app: AUDIO_DEVICE state=paused\n");
            }
        }
    }
    ao->last_active = (active && ao->settings.enabled && !ao->cli_off) ? 1 : 0;
    if (ao->last_active && !muted) {
        if (ao->pending_respawn) {
            ao->pending_respawn = 0;
            aao_push_event(ao, ao->last_tick, AS_EVENT_RESPAWN, 1.0f);
        }
        /* T-006: pending_startup больше не выставляется — startup приходит
         * реальным событием CP_ESC_EV_STARTUP_MELODY. */
        ao->pending_startup = 0;
    }
}

void app_audio_output_frame(app_audio_output *ao) {
    float buf[MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES * APP_AUDIO_OUTPUT_CHANNELS];
    uint32_t done = 0u;
    uint32_t bf;
    app_audio_mapping m;
    if (!ao || !ao->initialized || ao->cli_off || !ao->settings.enabled)
        return;
    if (!ao->headless || ao->dev != NULL || !ao->last_active || ao->last_muted)
        return;
    app_audio_mapping_from_settings(&ao->settings, &m);
    bf = m.block_frames ? (uint32_t)m.block_frames : APP_AUDIO_OUTPUT_BLOCK_MEDIUM;
    if (bf > MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES)
        bf = MT_AUDIO_DEVICE_MAX_BLOCK_FRAMES;
    while (done < APP_AUDIO_OUTPUT_NULL_FRAMES_PER_FRAME) {
        uint32_t frames = APP_AUDIO_OUTPUT_NULL_FRAMES_PER_FRAME - done;
        if (frames > bf)
            frames = bf;
        as_render(buf, frames, APP_AUDIO_OUTPUT_CHANNELS);
        done += frames;
        ao->stat_blocks_pumped++;
    }
    ao->stat_pumps++;
}

const char *app_audio_output_device_name(const app_audio_output *ao) {
    if (!ao || ao->cli_off || !ao->started)
        return "off";
    if (!ao->settings_valid)
        return "off";
    if (!ao->settings.enabled)
        return "disabled";
    if (ao->dev)
        return "sdl3";
    if (ao->headless)
        return "null";
    if (ao->device_failed)
        return "unavailable";
    if (!mt_audio_device_available())
        return "stub";
    return "idle";
}

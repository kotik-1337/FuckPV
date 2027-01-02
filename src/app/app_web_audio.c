/* app_web_audio.c — T-259: чистые преобразования web-аудио (без GL/JS). */
#include "app_web_audio.h"

#include <string.h>

#include "mt_api/core_math.h"
#include "cp_world_esc.h"

int app_web_audio_map_esc_event(uint8_t kind, uint8_t tone_id, uint32_t *type_out) {
    uint32_t t = 0u;
    switch (kind) {
    case CP_ESC_EV_BEEP:
        if (tone_id >= 1u && tone_id <= 5u)
            t = (uint32_t)AS_EVENT_BEEP_1 + (uint32_t)(tone_id - 1u);
        break;
    case CP_ESC_EV_STARTUP_MELODY:
        t = AS_EVENT_STARTUP;
        break;
    case CP_ESC_EV_F1_SHORT:
        t = AS_EVENT_DISARM;
        break;
    case CP_ESC_EV_F2_SHORT:
        t = AS_EVENT_ARM;
        break;
    case CP_ESC_EV_BEACON:
        t = AS_EVENT_BEACON;
        break;
    case CP_ESC_EV_SIGNAL_LOST:
        t = AS_EVENT_SIGNAL_LOST;
        break;
    case CP_ESC_EV_MOTOR_STALLED:
        t = AS_EVENT_MOTOR_STALLED;
        break;
    default:
        break;
    }
    if (type_out)
        *type_out = t;
    return t != 0u ? 1 : 0;
}

void app_web_audio_apply_esc_config(as_drone_desc *d, const uint8_t *melody,
                                    uint8_t melody_len, int startup_beep) {
    if (!d)
        return;
    if (melody && melody_len > 0u) {
        uint8_t n = melody_len;
        if (n > (uint8_t)AS_BEEP_MELODY_BYTES)
            n = (uint8_t)AS_BEEP_MELODY_BYTES;
        memset(d->melody, 0, sizeof(d->melody));
        memcpy(d->melody, melody, n);
    }
    if (!startup_beep)
        d->startup_beep_enable = 0u;
}

static float clampf_local(float v, float lo, float hi) {
    if (!mt_is_finite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void app_web_audio_map_quality(uint8_t quality, uint32_t *profile, uint32_t *resolved,
                               uint32_t *block_frames) {
    uint32_t p;
    uint32_t res;
    switch (quality) {
    case UI_AUDIO_QUALITY_LOW:
        p = (uint32_t)AS_PROFILE_LOW;
        res = (uint32_t)AS_PROFILE_LOW;
        break;
    case UI_AUDIO_QUALITY_MEDIUM:
        p = (uint32_t)AS_PROFILE_MEDIUM;
        res = (uint32_t)AS_PROFILE_MEDIUM;
        break;
    case UI_AUDIO_QUALITY_HIGH:
        p = (uint32_t)AS_PROFILE_HIGH;
        res = (uint32_t)AS_PROFILE_HIGH;
        break;
    case UI_AUDIO_QUALITY_AUTO:
    default:
        p = (uint32_t)AS_PROFILE_AUTO;
#if defined(__EMSCRIPTEN__)
        res = (uint32_t)AS_PROFILE_LOW;
#else
        res = (uint32_t)AS_PROFILE_MEDIUM;
#endif
        break;
    }
    if (profile) *profile = p;
    if (resolved) *resolved = res;
    if (block_frames)
        *block_frames = (res == (uint32_t)AS_PROFILE_LOW) ? APP_WEB_AUDIO_BLOCK_LOW
                                                          : APP_WEB_AUDIO_BLOCK_MED;
}

float app_web_audio_master_gain(uint8_t master_pct) {
    if (master_pct > 100u) master_pct = 100u;
    return (float)master_pct / 100.0f;
}

uint32_t app_web_audio_map_oversampling(uint8_t oversampling) {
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

uint8_t app_web_audio_map_beep_firmware(uint8_t beep_profile, uint8_t beeps_pct,
                                        uint8_t *beep_strength) {
    uint8_t fw = (uint8_t)AS_BEEP_FIRMWARE_NONE;
    uint32_t strength;
    if (beeps_pct > 0u) {
        switch (beep_profile) {
        case UI_AUDIO_BEEP_PROFILE_BLUEJAY:
            fw = (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY;
            break;
        case UI_AUDIO_BEEP_PROFILE_BLHELI_S:
            fw = (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S;
            break;
        case UI_AUDIO_BEEP_PROFILE_OFF:
        default:
            fw = (uint8_t)AS_BEEP_FIRMWARE_NONE;
            break;
        }
    }
    /* 80 % (дефолт) -> Beep_Strength=40; 100 % -> 50; 0/off -> 1 (не 0,
     * т.к. 0 в as_drone_desc трактуется как дефолт 40; при NONE не слышно). */
    strength = ((uint32_t)beeps_pct + 1u) / 2u;
    if (strength < 1u) strength = 1u;
    if (strength > 255u) strength = 255u;
    if (beep_strength) *beep_strength = (uint8_t)strength;
    return fw;
}

int app_web_audio_build_mix(const ui_audio_settings *s, app_web_audio_mix *out) {
    ui_audio_settings c;
    if (!s || !out) return 0;
    c = *s;
    ui_audio_clamp(&c);
    memset(out, 0, sizeof(*out));
    app_web_audio_map_quality(c.quality, &out->profile, &out->profile_resolved,
                              &out->block_frames);
    out->api_block_frames = (c.quality == UI_AUDIO_QUALITY_AUTO) ? 0u : out->block_frames;
    out->oversampling = c.oversampling;
    out->os_factor = app_web_audio_map_oversampling(c.oversampling);
    out->master_gain = app_web_audio_master_gain(c.master);
    out->beep_firmware = app_web_audio_map_beep_firmware(c.beep_profile, c.beeps,
                                                         &out->beep_strength);
    return 1;
}

int app_web_audio_build_desc(const cp_desc *drone, const ui_audio_settings *ua,
                             as_drone_desc *out, app_web_audio_desc_diag *diag) {
    ui_audio_settings c;
    as_drone_desc d;
    float prop_dia = 0.127f;
    float prop_pitch = 0.11684f;
    uint32_t i;
    if (!drone || !ua || !out) return 0;
    c = *ua;
    ui_audio_clamp(&c);
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    for (i = 0; i < AS_MOTORS; i++) {
        const pt_motor_desc *m = &drone->powertrain.motor[i];
        const pt_prop_desc *p = &drone->powertrain.prop[i];
        const pt_esc_desc *e = &drone->powertrain.esc[i];
        float kv = (mt_is_finite(m->kv) && m->kv > 0.0f) ? m->kv : 1750.0f;
        uint32_t cells = drone->powertrain.battery.cells_series;
        float rpm_max;
        if (cells < 1u || cells > 12u) cells = 6u;
        rpm_max = kv * (float)cells * 4.2f * 0.70f;
        if (!mt_is_finite(rpm_max) || rpm_max < 5000.0f) rpm_max = 5000.0f;
        if (rpm_max > 80000.0f) rpm_max = 80000.0f;
        d.pole_pairs[i] = (m->pole_pairs >= 1u && m->pole_pairs <= 32u) ? m->pole_pairs : 7u;
        d.blades[i] = (p->blades >= 2u && p->blades <= 8u) ? p->blades : 3u;
        d.pwm_khz[i] = (e->pwm_khz == 24u || e->pwm_khz == 48u || e->pwm_khz == 96u)
                           ? e->pwm_khz
                           : 48u;
        d.spin_dir[i] = (drone->body.spin_dir[i] < 0.0f) ? 1u : 0u;
        for (uint32_t k = 0; k < 3u; k++) {
            float v = drone->body.arm_pos_m[i][k];
            if (mt_is_finite(v) && mt_fabsf(v) <= 10.0f)
                d.rotor_pos_frd[i][k] = v;
            else
                d.rotor_pos_frd[i][k] = 0.0f;
        }
        if (!mt_is_finite(d.rotor_pos_frd[i][0]) || !mt_is_finite(d.rotor_pos_frd[i][1]) ||
            (d.rotor_pos_frd[i][0] == 0.0f && d.rotor_pos_frd[i][1] == 0.0f)) {
            d.rotor_pos_frd[i][0] = (i == 0u || i == 2u) ? 0.0813f : -0.0813f;
            d.rotor_pos_frd[i][1] = (i == 0u || i == 3u) ? 0.0813f : -0.0813f;
            d.rotor_pos_frd[i][2] = 0.0f;
        }
        d.rpm_max[i] = rpm_max;
        if (mt_is_finite(p->diameter_m) && p->diameter_m >= 0.01f && p->diameter_m <= 1.0f) {
            if (i == 0u || prop_dia == 0.127f) prop_dia = p->diameter_m;
        }
        if (mt_is_finite(p->pitch_m) && p->pitch_m >= 0.001f && p->pitch_m <= 1.0f) {
            if (i == 0u || prop_pitch == 0.11684f) prop_pitch = p->pitch_m;
        }
    }
    d.prop_dia_m = clampf_local(prop_dia, 0.01f, 1.0f);
    d.prop_pitch_m = clampf_local(prop_pitch, 0.001f, 1.0f);
    /* frame_mode_count=0 -> as_set_drone_desc подставит 6 мод по умолчанию. */
    d.frame_mode_count = 0u;
    /* T-262/ADR-049 §4: motors/props раздельно; 0 % нельзя передать нулём
     * (as__norm_ranged 0 => 1.0) — минимальный ненулевой 1e-4. */
    d.motor_gain = (c.motors == 0u) ? 1.0e-4f : (float)c.motors / 100.0f;
    d.prop_gain = (c.props == 0u) ? 1.0e-4f : (float)c.props / 100.0f;
    /* wind: 0 % -> минимальный допустимый коэффициент (1e-6/900 > 1e-9). */
    d.wind_gain_coeff = ((c.wind == 0u) ? 1.0e-6f : (float)c.wind / 100.0f) / 900.0f;
    if (d.wind_gain_coeff < 1.0e-9f) d.wind_gain_coeff = 1.0e-9f;
    d.whistle_hz_ratio = 2.0f;
    d.whistle_q = 18.0f;
    d.whistle_gain = 0.10f;
    d.esc_gain = 0.05f;
    d.beep_firmware = app_web_audio_map_beep_firmware(c.beep_profile, c.beeps,
                                                      &d.beep_strength);
    if (d.beep_strength == 0u) d.beep_strength = 40u;
    d.beep_source = AS_BEEP_SOURCE_SYNTH; /* v1.2: встроенный синтез писков T-261 */
    d.startup_beep_enable = 1u;
    d.beacon_enable = 1u;
    d.beacon_delay_s = 600.0f;
    if (d.struct_size != (uint32_t)sizeof(d)) return 0;
    *out = d;
    if (diag) {
        memset(diag, 0, sizeof(*diag));
        diag->beep_firmware = (uint32_t)d.beep_firmware;
        diag->beep_strength = (uint32_t)d.beep_strength;
        diag->beep_source = (uint32_t)d.beep_source;
        diag->startup_beep_enable = (uint32_t)d.startup_beep_enable;
        diag->beacon_enable = (uint32_t)d.beacon_enable;
        diag->blades0 = (uint32_t)d.blades[0];
        diag->pole_pairs0 = (uint32_t)d.pole_pairs[0];
        diag->pwm_khz0 = (uint32_t)d.pwm_khz[0];
        diag->spin_dir0 = (uint32_t)d.spin_dir[0];
        diag->rpm_max0 = (uint32_t)(d.rpm_max[0] + 0.5f);
        diag->prop_dia_mm = (uint32_t)(d.prop_dia_m * 1000.0f + 0.5f);
        diag->prop_pitch_mm = (uint32_t)(d.prop_pitch_m * 1000.0f + 0.5f);
        diag->motor_gain_permille = (uint32_t)(d.motor_gain * 1000.0f + 0.5f);
        diag->prop_gain_permille = (uint32_t)(d.prop_gain * 1000.0f + 0.5f);
        diag->wind_gain_coeff_micro = (uint32_t)(d.wind_gain_coeff * 1000000.0f + 0.5f);
    }
    return 1;
}

int app_web_audio_output_wanted(const ui_audio_settings *ua, int flight_ok,
                                int screen_flight, int modal_none, int loading,
                                int focus, int visible, int paused) {
    if (!ua || !ua->enabled) return 0;
    if (!flight_ok || !screen_flight || !modal_none || loading) return 0;
    if (!visible || paused) return 0;
    if (ua->mute_unfocused && !focus) return 0;
    return 1;
}

void app_web_audio_fill_telemetry(const cp_state *st, as_telemetry *out) {
    mt_vec3 v_body;
    uint32_t i;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!st) return;
    /* Скорость в связанных осях FRD (mt_world_to_frd: world -> body). */
    v_body = mt_world_to_frd(st->pose.rot, st->pose.vel);
    for (i = 0; i < AS_MOTORS; i++) {
        out->rpm[i] = mt_is_finite(st->rpm[i]) ? st->rpm[i] : 0.0f;
        out->cmd[i] = clampf_local(st->motor_cmd_applied[i], 0.0f, 1.0f);
        out->thrust_n[i] = clampf_local(st->thrust_n[i], 0.0f, 50.0f);
        /* Осевая скорость потока на диске: + входит сверху (вниз в FRD). */
        out->v_ax_m_s[i] = clampf_local(-v_body.z, -80.0f, 80.0f);
    }
    out->airspeed_m_s = clampf_local(st->airspeed_m_s, 0.0f, 80.0f);
    out->vbat_v = clampf_local(st->vbat_v, 0.0f, 30.0f);
    out->ibat_a = clampf_local(st->ibat_a, 0.0f, 200.0f);
    out->wind_gain = 1.0f;
    out->contact = (st->contact_flags != 0u) ? 1.0f : 0.0f;
    out->_pad0 = 0u;
    out->tick = st->tick;
    out->gyro_body[0] = mt_is_finite(st->gyro_body.x) ? st->gyro_body.x : 0.0f;
    out->gyro_body[1] = mt_is_finite(st->gyro_body.y) ? st->gyro_body.y : 0.0f;
    out->gyro_body[2] = mt_is_finite(st->gyro_body.z) ? st->gyro_body.z : 0.0f;
    out->contact_flags = st->contact_flags;
    out->ambient = 0.0f;
    out->_reserved[0] = 0.0f;
    out->_reserved[1] = 0.0f;
    out->_reserved[2] = 0.0f;
}

int app_web_audio_impact_event(const cp_state *st, uint32_t prev_contact, int was_crashed,
                               as_impact *out) {
    uint32_t phys_prev;
    uint32_t phys_cur;
    uint32_t new_bits;
    int crash_now;
    int crash_edge;
    int contact_edge;
    float energy;
    float strength;
    if (!st || !out) return 0;
    phys_prev = prev_contact & 0x0Fu; /* BODY|PROP|GROUND|OBB; TRIGGER не удар */
    phys_cur = st->contact_flags & 0x0Fu;
    new_bits = phys_cur & ~phys_prev;
    crash_now = (st->flags & CP_STATE_FLAG_CRASHED) != 0u ? 1 : 0;
    crash_edge = crash_now && !was_crashed;
    contact_edge = (phys_cur != 0u) && (phys_prev == 0u || new_bits != 0u);
    if (!crash_edge && !contact_edge) return 0;
    energy = mt_is_finite(st->impact_energy_j) ? st->impact_energy_j : 0.0f;
    if (crash_edge) {
        strength = clampf_local(energy / 6.0f, 0.5f, 1.0f);
    } else {
        strength = clampf_local((energy > 0.0f) ? energy / 6.0f : 0.15f, 0.05f, 1.0f);
    }
    memset(out, 0, sizeof(*out));
    out->tick = st->tick;
    out->strength = strength;
    out->surface = (phys_cur & CB_CONTACT_PROP) ? 2u
                   : ((phys_cur & CB_CONTACT_GROUND) ? 0u : 1u);
    {
        mt_vec3 rel;
        mt_vec3 pos;
        rel = st->last_contact_point;
        rel.x -= st->pose.pos.x;
        rel.y -= st->pose.pos.y;
        rel.z -= st->pose.pos.z;
        pos = mt_world_to_frd(st->pose.rot, rel);
        out->pos_frd[0] = mt_is_finite(pos.x) ? pos.x : 0.0f;
        out->pos_frd[1] = mt_is_finite(pos.y) ? pos.y : 0.0f;
        out->pos_frd[2] = mt_is_finite(pos.z) ? pos.z : 0.0f;
    }
    return 1;
}

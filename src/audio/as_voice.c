/* as_voice.c — процедурная модель слоёв audio_synth (T-256).
 *
 * Слои (на блоке считаются частоты/амплитуды/коэффициенты, на фрейме — генерация):
 *   1) роторы (4): BPF-гармоники f_bp = B*rpm/60 с весами для B=2/3/4+ и зависимостью
 *      от диаметра/шага/нагрузки; широкополосный аэро-шум (xorshift32 на ротор, полоса
 *      0.15–3.2 кГц, амплитуда от cmd/RPM/числа лопастей/tip Mach/нагрузки, турбулентное
 *      AM, boost по Δcmd); BLDC/ESC-партиалы f_e, 2f_e, 3f_e, 6f_e, 84f_m, f_m и ШИМ-алиас
 *      f_esc = |N*f_e - f_pwm|; equal-power панорама по rotor_pos_frd;
 *   2) общие слои: ветер/порывы (airspeed_m_s/wind_gain), prop-wash (cmd^2.5), резонансы
 *      рамы (моды из as_drone_desc.frame_modes_*, возбуждение rotor bus/gyro_body/удары),
 *      свист (SVF BPF 2*f_bp_mean), касание/скрейп (contact), удары (тон+шум+моды+декей),
 *      респавн fade-in;
 *   3) событийный голос: стартовые последовательности BLHeli_S (835.6/972.0/1107.5/1220.9 Гц)
 *      и Bluejay (мелодия 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц из блоба melody[128] или
 *      встроенной таблицы), arm/disarm/beacon (в т.ч. авто-маяк по beacon_delay_s), 4 ESC с
 *      расстройкой ±0.4–0.6 % и стартом +0/+4/+8/+12 мс; FC buzzer (as_trigger_beeper).
 *
 * Детерминизм: фиксированные PRNG-сиды xorshift32, целочисленные фазовые аккумуляторы,
 * коэффициенты фильтров/амплитуды — на границе блока (mt_sin/mt_cos/mt_exp/mt_sqrt),
 * в горячем цикле только float32 + таблица синусов; 0 malloc/libm/wall-clock.
 * Профили: LOW — 2 гармоники BPF, общий моно-шум, 3 моды, без свиста/порыв/6f_e/84f_m и
 * компонент >10 кГц; MEDIUM — 4 гармоники, 4 шумовых голоса роторов, 6 мод, свист,
 * 4 ESC, порывы; HIGH — 6 гармоник, дополнительный «горб» 0.9–1.8 кГц, доп. партиалы
 * 3f_e/f_m, 8 гармоник событий, лёгкая ширина событий. */
#include "audio_internal.h"

#define AS_BB_COEFF       0.30f /* базовая амплитуда широкополосного аэро-шума (калибр. по тону) */
#define AS_BPF_HARM_NORM  1.0f
#define AS_MODE_MIX       0.600f
#define AS_MODE_IMP_SCALE 0.500f
#define AS_EVENT_BASE_AMP 0.160f
#define AS_EVENT_BEACON_X 1.40f
#define AS_BEACON_REPEAT_S 3u
#define AS_EV_ATK         192u /* 4 мс */
#define AS_EV_REL         384u /* 8 мс */
#define AS_ESC_START_STEP 192u /* 4 мс */

static const float AS_BPF_W2[AS_MAX_BPF_HARM] = {1.0f, 0.34f, 0.16f, 0.08f, 0.04f, 0.02f};
static const float AS_BPF_W3[AS_MAX_BPF_HARM] = {1.0f, 0.45f, 0.24f, 0.13f, 0.07f, 0.04f};
static const float AS_BPF_W4[AS_MAX_BPF_HARM] = {1.0f, 0.55f, 0.31f, 0.18f, 0.10f, 0.06f};
static const float AS_EV_HW[AS_MAX_EV_HARM] = {1.0f, 0.5f, 0.33f, 0.25f, 0.2f, 0.16f, 0.12f, 0.10f};
static const float AS_EV_HNORM = 1.0f / 2.66f;
static const uint32_t AS_ROTOR_SEEDS[AS_MOTORS] = {0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u,
                                                   0x27D4EB2Fu};
static const float AS_ESC_DETUNE[AS_EV_VOICES] = {1.0f, 0.994f, 1.005f, 0.996f};
static const float AS_ESC_GAIN[AS_EV_VOICES] = {1.0f, 0.90f, 0.95f, 0.88f};
static const float AS_ESC_PAN[AS_EV_VOICES] = {-0.35f, 0.35f, -0.15f, 0.15f};

/* Встроенная мелодия Bluejay по умолчанию (128-байтный блоб: 4 метаданных + пары
 * Temp4/Temp3; 13,0 — пауза 13 мс; 211,0 — пауза 211 мс; ноты B4/E5/B4/F#5/E5/B5/B5). */
static const uint8_t AS_DEF_MELODY[AS_BEEP_MELODY_BYTES] = {
    2u, 58u, 4u, 32u,
    52u, 66u, 13u, 0u, 69u, 45u, 13u, 0u, 52u, 66u, 13u, 0u, 78u, 39u,
    211u, 0u, 69u, 45u, 208u, 25u, 52u, 25u, 0u};

/* ------------------------------------------------------------------------- */
/* Мелкие детерминированные хелперы                                           */
/* ------------------------------------------------------------------------- */

static float as_soft_gate(uint32_t pos, uint32_t dur, uint32_t atk, uint32_t rel) {
    if (dur < 2u) return 1.0f;
    uint32_t half = dur / 2u;
    if (atk > half) atk = half;
    if (rel > half) rel = half;
    if (atk < 1u) atk = 1u;
    if (rel < 1u) rel = 1u;
    float e = 1.0f;
    if (pos < atk) e = (float)(pos + 1u) / (float)atk;
    uint32_t rem = dur - pos;
    if (rem <= rel) {
        float rv = (float)rem / (float)rel;
        if (rv < e) e = rv;
    }
    return e;
}

/* Гармонический тон события: h_k = {1,0.5,0.33,0.25,0.2,0.16,0.12,0.10}, фазы 0.17k;
 * партиалы >= 0.45*Fs пропускаются (без алиасинга). phase — база (f), k-я гармоника
 * читает phase*k + offset[k-1]. */
static float as_harm_tone(const float* tbl, uint32_t phase, float freq_hz, int harm_max,
                          const uint32_t* offs) {
    const float fmax = 0.45f * (float)AS_FS;
    float v = 0.0f;
    if (!(freq_hz > 0.0f) || harm_max <= 0) return 0.0f;
    for (int k = 1; k <= harm_max; ++k) {
        float fk = (float)k * freq_hz;
        if (!(fk > 0.0f) || fk >= fmax) break;
        uint32_t ph = phase * (uint32_t)k + offs[k - 1];
        v += AS_EV_HW[k - 1] * as_sine_lookup(tbl, ph);
    }
    return v * AS_EV_HNORM;
}

static void as_bpf_weights(uint32_t blades, float bright, float* out) {
    const float* base;
    if (blades == 3u) base = AS_BPF_W3;
    else if (blades >= 4u) base = AS_BPF_W4;
    else base = AS_BPF_W2;
    float decay = (blades > 4u) ? (4.0f / (float)blades) : 1.0f;
    float bpow = 1.0f;
    float dpow = 1.0f;
    for (uint32_t k = 0; k < AS_MAX_BPF_HARM; ++k) {
        if (k > 0u) {
            bpow *= bright;
            dpow *= decay;
        }
        out[k] = base[k] * bpow * dpow;
    }
}

static int as_partial_allowed(float f, int is_low) {
    if (!(f > 0.0f) || !mt_is_finite(f)) return 0;
    if (f >= 0.45f * (float)AS_FS) return 0;
    if (is_low && f >= 10000.0f) return 0;
    return 1;
}

static void as_set_partial(as_rotor* r, uint32_t idx, float f, float amp, int is_low) {
    if (idx >= AS_MAX_BLDC_PART) return;
    if (amp > 0.0f && as_partial_allowed(f, is_low)) {
        r->e_inc[idx] = as_freq_to_inc(f);
        r->e_amp[idx] = amp;
    } else {
        r->e_inc[idx] = 0u;
        r->e_amp[idx] = 0.0f;
    }
}

/* ------------------------------------------------------------------------- */
/* Сборка событийных последовательностей                                      */
/* ------------------------------------------------------------------------- */

static void as_ev_add_seg(as_state* s, int* count, float freq_hz, float dur_ms) {
    if (count == NULL || *count >= (int)AS_EV_MAX_SEG) return;
    if (!(dur_ms > 0.0f) || !mt_is_finite(dur_ms)) return;
    uint32_t dur = (uint32_t)(dur_ms * 48.0f + 0.5f);
    if (dur == 0u) dur = 1u;
    if (freq_hz < 0.0f || !mt_is_finite(freq_hz)) freq_hz = 0.0f;
    s->ev_seg[*count].freq_hz = freq_hz;
    s->ev_seg[*count].dur = dur;
    (*count)++;
}

/* Разбор Bluejay-блоба: 4 метаданных + до 62 пар (Temp4, Temp3). Temp4=0 — конец;
 * Temp3=0 — пауза Temp4 мс; иначе f = 1e6/(24.72*Temp3+399.3) Гц, длительность
 * Temp4*period. Возвращает число добавленных сегментов. */
static int as_ev_parse_blob(as_state* s, const uint8_t* m, int* count) {
    int built = 0;
    for (uint32_t p = 0; p < 62u; ++p) {
        uint32_t idx = 4u + p * 2u;
        uint32_t t4 = (uint32_t)m[idx];
        uint32_t t3 = (uint32_t)m[idx + 1u];
        if (t4 == 0u) break;
        if (t3 == 0u) {
            as_ev_add_seg(s, count, 0.0f, (float)t4);
            built++;
        } else {
            float period_us = 24.72f * (float)t3 + 399.3f;
            float freq = 1000000.0f / period_us;
            float dur_ms = (float)t4 * period_us * 0.001f;
            as_ev_add_seg(s, count, freq, dur_ms);
            built++;
        }
    }
    return built;
}

static void as_ev_build_melody(as_state* s, const uint8_t* blob, int* count) {
    int any = 0;
    for (uint32_t i = 0; i < AS_BEEP_MELODY_BYTES; ++i) {
        if (blob[i] != 0u) {
            any = 1;
            break;
        }
    }
    int built = 0;
    if (any) built = as_ev_parse_blob(s, blob, count);
    if (built == 0) built = as_ev_parse_blob(s, AS_DEF_MELODY, count);
    (void)built;
}

static void as_ev_build_blheli_s(as_state* s, int* count) {
    /* §5.4: 0.20 с -> f1 -> 30 -> f2 -> 30 -> f3 -> 30 -> 350 мс -> 3×f1 -> 200 мс ->
     * 3×f4 -> 150 мс; итого ≈2.3624 с. */
    as_ev_add_seg(s, count, 0.0f, 200.0f);
    as_ev_add_seg(s, count, 835.6f, 143.6f);
    as_ev_add_seg(s, count, 0.0f, 30.0f);
    as_ev_add_seg(s, count, 972.0f, 144.0f);
    as_ev_add_seg(s, count, 0.0f, 30.0f);
    as_ev_add_seg(s, count, 1107.5f, 162.5f);
    as_ev_add_seg(s, count, 0.0f, 30.0f);
    as_ev_add_seg(s, count, 0.0f, 350.0f);
    for (int r = 0; r < 3; ++r) as_ev_add_seg(s, count, 835.6f, 143.6f);
    as_ev_add_seg(s, count, 0.0f, 200.0f);
    for (int r = 0; r < 3; ++r) as_ev_add_seg(s, count, 1220.9f, 163.8f);
    as_ev_add_seg(s, count, 0.0f, 150.0f);
}

static void as_ev_build_bluejay_startup(as_state* s, const uint8_t* melody, int* count) {
    as_ev_add_seg(s, count, 0.0f, 100.0f);
    as_ev_build_melody(s, melody, count);
    as_ev_add_seg(s, count, 0.0f, 150.0f);
}

static void as_ev_short_tone(float fw, uint32_t type, float* freq, float* dur) {
    int blue = (fw == AS_BEEP_FIRMWARE_BLUEJAY || fw == AS_BEEP_FIRMWARE_CUSTOM);
    if (type == AS_EVENT_ARM) {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 1220.9f; *dur = 163.8f; }
        else if (blue) { *freq = 661.5f; *dur = 66.3f; } /* beep_f2_short */
        else { *freq = 700.0f; *dur = 80.0f; }            /* AM32 placeholder */
    } else if (type == AS_EVENT_DISARM) {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 835.6f; *dur = 143.6f; }
        else if (blue) { *freq = 492.4f; *dur = 60.9f; }  /* beep_f1_short */
        else { *freq = 600.0f; *dur = 80.0f; }
    } else { /* BEACON */
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 1220.9f; *dur = 163.8f; }
        else if (blue) { *freq = 983.0f; *dur = 211.6f; } /* f4 (Temp3=25) */
        else { *freq = 1000.0f; *dur = 150.0f; }
    }
}

/* ------------------------------------------------------------------------- */
/* Reset                                                                      */
/* ------------------------------------------------------------------------- */

void as__voice_reset(as_state* s) {
    if (s == NULL) return;
    static const float AS_SQRT_HALF = 0.70710678f;
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        as_rotor* r = &s->rotor[i];
        memset(r, 0, sizeof(*r));
        for (uint32_t k = 0; k < AS_MAX_BPF_HARM; ++k)
            r->bp_phase[k] = 0x9E3779B9u * (i * 7u + k + 1u);
        for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p)
            r->e_phase[p] = 0x85EBCA6Bu * (i * 13u + p + 3u);
        r->rng = AS_ROTOR_SEEDS[i];
        r->lfo_phase[0] = 0x1234567u * (i + 1u);
        r->lfo_phase[1] = 0x7654321u * (i + 1u);
        r->pan_l = AS_SQRT_HALF;
        r->pan_r = AS_SQRT_HALF;
    }
    s->low_rng = 0x7F4A7C15u;
    s->low_hp_x = s->low_hp_y = s->low_lp = 0.0f;
    s->low_noise_amp = 0.0f;

    s->noise_hp_a = s->noise_lp_a = s->noise_turb_a = 0.0f;
    s->hump_a1 = s->hump_a2 = s->hump_a3 = 0.0f;
    s->hump_on = 0;
    s->lp4k_a = 0.0f;
    s->bus_sq_lp = 0.0f;

    for (uint32_t m = 0; m < AS_FRAME_MODES_MAX; ++m) {
        s->mode_b0[m] = 0.0f;
        s->mode_a1[m] = 0.0f;
        s->mode_a2[m] = 0.0f;
        s->mode_z1[m] = 0.0f;
        s->mode_z2[m] = 0.0f;
        s->mode_imp[m] = 0.0f;
        s->mode_gain[m] = 0.0f;
    }
    s->mode_active_count = 0;
    s->gyro_mod = 1.0f;
    s->gyro_term = 0.0f;

    for (uint32_t c = 0; c < 2u; ++c) {
        s->wind_rng[c] = (c == 0u) ? 0x9E3779B9u : 0x85EBCA6Bu;
        s->wind_z1[c] = 0.0f;
        s->wind_z2[c] = 0.0f;
        s->gust_phase[c] = 0u;
        s->gust_inc[c] = 0u;
        s->gust_lp[c] = 0.0f;
    }
    s->wind_lp_a = 0.0f;
    s->wind_gain_cur = 0.0f;
    s->wind_ambient_cur = 0.0f;
    s->gust_lp_a = 0.0f;

    s->wh_rng = 0xC2B2AE35u;
    s->wh_ic1 = s->wh_ic2 = 0.0f;
    s->wh_a1 = s->wh_a2 = s->wh_a3 = 0.0f;
    s->wh_gain = 0.0f;

    s->pw_rng = 0x27D4EB2Fu;
    s->pw_hp_x = s->pw_hp_y = s->pw_lp = 0.0f;
    s->pw_lp2 = s->pw_lp3 = s->pw_lp4 = 0.0f;
    s->pw_gain = 0.0f;
    s->pw_hp_a = s->pw_lp_a = 0.0f;

    s->ct_rng = 0x165667B1u;
    s->ct_hp_x = s->ct_hp_y = s->ct_lp = s->ct_am = 0.0f;
    s->ct_gain = 0.0f;
    s->ct_hp_a = s->ct_lp_a = s->ct_am_a = 0.0f;

    s->impact_env = 0.0f;
    s->impact_noise_env = 0.0f;
    s->impact_decay = mt_exp(-1.0f / (0.08f * (float)AS_FS));
    s->impact_noise_decay = mt_exp(-1.0f / (0.02f * (float)AS_FS));
    s->impact_phase = 0u;
    s->impact_inc = as_freq_to_inc(90.0f);
    s->impact_rng = 0x165667B1u;
    s->impact_lp = 0.0f;
    s->impact_lp_a = 0.0f;
    s->impact_extra_strength = 0.0f;
    s->impact_surface = 0;

    s->respawn_gain = 1.0f;
    s->respawn_step = 0.0f;
    s->respawn_left = 0u;

    s->beep_active = 0;
    s->beep_phase = 0u;
    s->beep_inc = 0u;
    s->beep_pos = 0u;
    s->beep_total = 0u;
    s->beep_atk = 0u;
    s->beep_rel = 0u;
    s->beep_amp = 0.0f;
    s->beep_freq_hz = 0.0f;

    s->ev_seg_count = 0;
    for (uint32_t sg = 0; sg < AS_EV_MAX_SEG; ++sg) {
        s->ev_seg[sg].freq_hz = 0.0f;
        s->ev_seg[sg].dur = 0u;
    }
    for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
        s->ev_voice[v].seg_idx = 0u;
        s->ev_voice[v].seg_pos = 0u;
        s->ev_voice[v].delay_left = 0u;
        s->ev_voice[v].phase = 0u;
        s->ev_voice[v].inc = 0u;
        s->ev_voice[v].cur_seg = -1;
        s->ev_voice[v].freq_hz = 0.0f;
        s->ev_voice[v].detune = AS_ESC_DETUNE[v];
        s->ev_voice[v].gain = AS_ESC_GAIN[v];
        s->ev_voice[v].pan_l = AS_SQRT_HALF;
        s->ev_voice[v].pan_r = AS_SQRT_HALF;
    }
    s->ev_active = 0;
    s->ev_is_beacon = 0;
    s->ev_amp = 0.0f;
    s->disarmed = 0;
    s->beacon_timer_left = 0u;
    for (uint32_t k = 0; k < AS_MAX_EV_HARM; ++k) {
        float ang = 0.17f * (float)(k + 1u);
        float ph = ang * (4294967296.0f / MT_TWO_PI);
        s->ev_harm_off[k] = (uint32_t)ph;
    }

    s->block_active_voices = 0u;
}

/* ------------------------------------------------------------------------- */
/* FC buzzer (as_trigger_beeper)                                              */
/* ------------------------------------------------------------------------- */

void as__voice_start_beep(as_state* s, float freq_hz, float duration_ms, float amp_scale) {
    if (s == NULL || (s->flags & AS_FLAG_DISABLE_BEEP) != 0u) return;
    if (!mt_is_finite(freq_hz) || !mt_is_finite(duration_ms)) return;
    float f = mt_clampf(freq_hz, 20.0f, 0.45f * (float)AS_FS);
    float d = mt_clampf(duration_ms, 10.0f, 2000.0f);
    uint32_t total = (uint32_t)(d * 48.0f + 0.5f);
    if (total < 480u) total = 480u;
    if (total > 96000u) total = 96000u;
    uint32_t atk = total / 4u;
    if (atk > 192u) atk = 192u;
    if (atk < 1u) atk = 1u;
    uint32_t rel = total / 4u;
    if (rel > 384u) rel = 384u;
    if (rel < 1u) rel = 1u;

    float bs = (float)s->desc_cur.beep_strength;
    float scale = mt_clampf(bs / 40.0f, 0.0f, 2.0f);
    float amp = amp_scale * scale;
    if (!mt_is_finite(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 1.0f) amp = 1.0f;

    s->beep_freq_hz = f;
    s->beep_inc = as_freq_to_inc(f);
    s->beep_phase = 0u;
    s->beep_pos = 0u;
    s->beep_total = total;
    s->beep_atk = atk;
    s->beep_rel = rel;
    s->beep_amp = amp;
    s->beep_active = 1;
}

/* ------------------------------------------------------------------------- */
/* Удар/респавн                                                              */
/* ------------------------------------------------------------------------- */

void as__voice_trigger_impact(as_state* s, float strength, uint8_t surface,
                              const float pos_frd[3]) {
    if (s == NULL) return;
    float add = mt_is_finite(strength) ? mt_clampf(strength, 0.0f, 1.0f) : 0.0f;
    if (add <= 0.0f) return;
    if (surface > 2u) surface = 0u;
    if (surface == 1u) add *= 1.15f;
    else if (surface == 2u) add *= 0.6f;
    s->impact_env += add;
    if (s->impact_env > 1.5f) s->impact_env = 1.5f;
    s->impact_noise_env += add;
    if (s->impact_noise_env > 1.5f) s->impact_noise_env = 1.5f;
    s->impact_extra_strength = add;
    s->impact_surface = (int)surface;
    if (surface != 2u) {
        float px = (pos_frd != NULL) ? pos_frd[0] : 0.0f;
        float py = (pos_frd != NULL) ? pos_frd[1] : 0.0f;
        if (!mt_is_finite(px)) px = 0.0f;
        if (!mt_is_finite(py)) py = 0.0f;
        float sdir = mt_clampf(0.5f + 0.25f * (px + py), 0.1f, 1.0f);
        float surf_m = (surface == 1u) ? 1.2f : 1.0f;
        uint32_t mc = s->desc_cur.frame_mode_count;
        if (mc > AS_FRAME_MODES_MAX) mc = AS_FRAME_MODES_MAX;
        for (uint32_t m = 0; m < mc; ++m) {
            /* Целевая начальная амплитуда моды; делится на b0 в update_block. */
            float imp = add * s->desc_cur.frame_modes_gain[m] * sdir * surf_m *
                        AS_MODE_IMP_SCALE;
            s->mode_imp[m] += imp;
            if (s->mode_imp[m] > 4.0f) s->mode_imp[m] = 4.0f;
        }
    }
}

void as__voice_trigger_respawn(as_state* s) {
    if (s == NULL) return;
    as__voice_reset(s);
    /* T-257: сброс состояния постобработки (фильтры/компрессор/DC), чтобы
     * respawn fade-in стартовал с чистой цепи без остаточного хвоста. */
    as__post_reset(s);
    s->respawn_gain = 0.0f;
    s->respawn_left = (uint32_t)(0.100f * (float)AS_FS + 0.5f);
    if (s->respawn_left == 0u) s->respawn_left = 1u;
    s->respawn_step = 1.0f / (float)s->respawn_left;
}

/* ------------------------------------------------------------------------- */
/* События ESC (startup/arm/disarm/beacon)                                    */
/* ------------------------------------------------------------------------- */

void as__voice_trigger_event(as_state* s, uint32_t type, float strength) {
    if (s == NULL) return;
    if (type == AS_EVENT_RESPAWN) {
        as__voice_trigger_respawn(s);
        return;
    }
    if ((s->flags & AS_FLAG_DISABLE_BEEP) != 0u) return;

    uint8_t fw = s->desc_cur.beep_firmware;
    const as_drone_desc* d = &s->desc_cur;

    if (type == AS_EVENT_ARM) {
        s->disarmed = 0;
        s->beacon_timer_left = 0u;
    } else if (type == AS_EVENT_STARTUP) {
        s->disarmed = 1;
        s->beacon_timer_left = 0u;
    } else if (type == AS_EVENT_DISARM) {
        s->disarmed = 1;
        if (d->beacon_enable != 0u && d->beacon_delay_s > 0.0f && fw != AS_BEEP_FIRMWARE_NONE) {
            float ds = mt_clampf(d->beacon_delay_s, 0.0f, 86400.0f);
            float samples = ds * (float)AS_FS;
            s->beacon_timer_left = (samples >= 4.0e9f) ? 0xFFFFFFFFu : (uint32_t)(samples + 0.5f);
            if (s->beacon_timer_left == 0u) s->beacon_timer_left = 1u;
        } else {
            s->beacon_timer_left = 0u;
        }
    } else if (type == AS_EVENT_BEACON) {
        if (d->beacon_enable == 0u) return;
    } else {
        return;
    }

    if (fw == AS_BEEP_FIRMWARE_NONE) return;
    if (type == AS_EVENT_STARTUP && d->startup_beep_enable == 0u) return;

    int count = 0;
    s->ev_is_beacon = 0;

    if (type == AS_EVENT_STARTUP) {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) {
            as_ev_build_blheli_s(s, &count);
        } else if (fw == AS_BEEP_FIRMWARE_BLUEJAY || fw == AS_BEEP_FIRMWARE_CUSTOM) {
            as_ev_build_bluejay_startup(s, d->melody, &count);
        } else {
            as_ev_add_seg(s, &count, 700.0f, 100.0f);
        }
    } else {
        float freq = 0.0f, dur = 0.0f;
        as_ev_short_tone(fw, type, &freq, &dur);
        as_ev_add_seg(s, &count, freq, dur);
        if (type == AS_EVENT_BEACON) s->ev_is_beacon = 1;
    }

    if (count <= 0) return;
    s->ev_seg_count = count;

    if (strength <= 0.0f) strength = 1.0f;
    strength = mt_clampf(strength, 0.0f, 1.0f);
    float bscale = mt_clampf((float)d->beep_strength / 40.0f, 0.0f, 2.0f);
    float amp = AS_EVENT_BASE_AMP * strength * bscale;
    if (s->ev_is_beacon != 0) amp *= AS_EVENT_BEACON_X;
    if (!mt_is_finite(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 0.8f) amp = 0.8f;
    s->ev_amp = amp;
    s->ev_active = (amp > 0.0f) ? 1 : 0;

    for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
        s->ev_voice[v].seg_idx = 0u;
        s->ev_voice[v].seg_pos = 0u;
        s->ev_voice[v].delay_left = v * AS_ESC_START_STEP; /* +0/+4/+8/+12 мс */
        s->ev_voice[v].phase = 0u;
        s->ev_voice[v].inc = 0u;
        s->ev_voice[v].cur_seg = -1;
        s->ev_voice[v].freq_hz = 0.0f;
        s->ev_voice[v].detune = AS_ESC_DETUNE[v];
        s->ev_voice[v].gain = AS_ESC_GAIN[v];
        s->ev_voice[v].pan_l = 0.70710678f;
        s->ev_voice[v].pan_r = 0.70710678f;
    }
}

/* ------------------------------------------------------------------------- */
/* Расчёт параметров на блоке (control rate)                                  */
/* ------------------------------------------------------------------------- */

void as__voice_update_block(as_state* s, uint32_t frames) {
    if (s == NULL) return;
    const as_drone_desc* d = &s->desc_cur;
    int prof = (int)s->profile_cur;
    int is_low = (prof == (int)AS_PROFILE_LOW);
    int is_high = (prof == (int)AS_PROFILE_HIGH);
    int bp_harm = is_low ? 2 : (is_high ? 6 : 4);
    float fmax = 0.45f * (float)AS_FS;
    float block_dur = (frames > 0u) ? ((float)frames / (float)AS_FS) : (1.0f / (float)AS_FS);

    int disable_noise = (s->flags & AS_FLAG_DISABLE_NOISE) != 0u;
    int disable_wind = (s->flags & AS_FLAG_DISABLE_WIND) != 0u;
    int disable_whistle = (s->flags & AS_FLAG_DISABLE_WHISTLE) != 0u;
    int disable_modal = (s->flags & AS_FLAG_DISABLE_MODAL) != 0u;
    int noise_on = !disable_noise;
    int wind_on = !disable_wind && noise_on;
    int whistle_on = !disable_whistle && noise_on && !is_low;
    int prop_on = noise_on && !is_low;

    /* Авто-маяк: отсчёт по сэмплам (без wall-clock) после disarm. */
    if (s->disarmed != 0 && d->beacon_enable != 0u && d->beep_firmware != AS_BEEP_FIRMWARE_NONE &&
        s->beacon_timer_left > 0u) {
        if (s->beacon_timer_left > frames) {
            s->beacon_timer_left -= frames;
        } else {
            s->beacon_timer_left = 0u;
            as__voice_trigger_event(s, AS_EVENT_BEACON, 1.0f);
            s->beacon_timer_left = AS_BEACON_REPEAT_S * AS_FS;
        }
    }

    /* Коэффициенты шумовых фильтров (на блоке). */
    s->noise_hp_a = 1.0f / (1.0f + MT_TWO_PI * 150.0f / (float)AS_FS);
    s->noise_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 3200.0f / (float)AS_FS));
    s->noise_turb_a = 1.0f - mt_exp(-(MT_TWO_PI * 30.0f / (float)AS_FS));
    s->lp4k_a = 1.0f - mt_exp(-(MT_TWO_PI * 4000.0f / (float)AS_FS));

    float pitch = (d->prop_pitch_m > 0.0f) ? d->prop_pitch_m : 0.11684f;
    float dia = (d->prop_dia_m > 0.0f) ? d->prop_dia_m : 0.127f;
    float pitch_ratio = pitch / dia;
    float hump_hz = mt_clampf(900.0f * (pitch_ratio / 0.9f), 700.0f, 1800.0f);
    s->hump_on = is_high ? 1 : 0;
    if (is_high) {
        float ww = MT_PI_F * hump_hz / (float)AS_FS;
        float cw = mt_cos(ww);
        float sw = mt_sin(ww);
        float g = (cw > 1.0e-3f) ? (sw / cw) : 0.1f;
        if (g > 1.5f) g = 1.5f;
        float k = 1.0f / 0.9f; /* Q≈0.9 — широкий «горб» */
        float a1 = 1.0f / (1.0f + g * (g + k));
        s->hump_a1 = a1;
        s->hump_a2 = g * a1;
        s->hump_a3 = g * s->hump_a2;
    } else {
        s->hump_a1 = s->hump_a2 = s->hump_a3 = 0.0f;
    }

    /* Моды рамы: Low 3, Medium/High 6; коэффициенты BPF (constant peak gain). */
    int mode_count = is_low ? 3 : (int)d->frame_mode_count;
    if (mode_count > (int)AS_FRAME_MODES_MAX) mode_count = (int)AS_FRAME_MODES_MAX;
    if (disable_modal) mode_count = 0;
    for (int m = 0; m < (int)AS_FRAME_MODES_MAX; ++m) {
        if (m < mode_count) {
            float f = d->frame_modes_hz[m];
            float q = d->frame_modes_q[m];
            if (!mt_is_finite(f) || f <= 0.0f || f >= fmax) f = 100.0f;
            if (!mt_is_finite(q) || q < 1.0f) q = 1.0f;
            float w0 = MT_TWO_PI * f / (float)AS_FS;
            float sw = mt_sin(w0);
            float cw = mt_cos(w0);
            float alpha = sw / (2.0f * q);
            float a0 = 1.0f + alpha;
            float b0 = alpha / a0;
            s->mode_b0[m] = b0;
            s->mode_a1[m] = (-2.0f * cw) / a0;
            s->mode_a2[m] = (1.0f - alpha) / a0;
            s->mode_gain[m] = d->frame_modes_gain[m];
            /* Импульс удара хранит целевую амплитуду отклика y[0]; переводим в x[0]=y[0]/b0. */
            if (s->mode_imp[m] != 0.0f) {
                if (b0 > 1.0e-7f) {
                    s->mode_imp[m] /= b0;
                    if (s->mode_imp[m] > 20000.0f) s->mode_imp[m] = 20000.0f;
                } else {
                    s->mode_imp[m] = 0.0f;
                }
            }
        } else {
            s->mode_b0[m] = 0.0f;
            s->mode_a1[m] = 0.0f;
            s->mode_a2[m] = 0.0f;
            s->mode_gain[m] = 0.0f;
            s->mode_z1[m] = 0.0f;
            s->mode_z2[m] = 0.0f;
            s->mode_imp[m] = 0.0f;
        }
    }
    s->mode_active_count = mode_count;

    /* gyro_body: лёгкая AM-модуляция и возбуждение модов. */
    {
        float gx = mt_clampf(s->sm.gyro_body[0], -100.0f, 100.0f);
        float gy = mt_clampf(s->sm.gyro_body[1], -100.0f, 100.0f);
        float gz = mt_clampf(s->sm.gyro_body[2], -100.0f, 100.0f);
        float gmag = mt_sqrt(gx * gx + gy * gy + gz * gz);
        if (!mt_is_finite(gmag)) gmag = 0.0f;
        s->gyro_mod = 1.0f + 0.10f * mt_clampf(gmag / 20.0f, 0.0f, 1.0f);
        s->gyro_term = 0.01f * mt_clampf((gx + gy + gz) * (1.0f / 40.0f), -1.0f, 1.0f);
    }

    /* Ветер/порывы/фон. */
    {
        float v = mt_clampf(s->sm.airspeed_m_s, 0.0f, 80.0f);
        float wg = mt_clampf(s->sm.wind_gain, 0.0f, 2.0f);
        float wc = (d->wind_gain_coeff > 0.0f) ? d->wind_gain_coeff : (1.0f / 900.0f);
        float v2 = v * v * wc;
        if (v2 > 1.0f) v2 = 1.0f;
        float g = wg * v2;
        if (!wind_on) {
            g = 0.0f;
        }
        s->wind_gain_cur = mt_is_finite(g) ? g : 0.0f;
        float amb = mt_clampf(s->sm.ambient, 0.0f, 1.0f) * 0.12f;
        s->wind_ambient_cur = (wind_on && mt_is_finite(amb)) ? amb : 0.0f;
        float min_hz = (d->wind_lp_hz_min > 0.0f) ? d->wind_lp_hz_min : 250.0f;
        float per_ms = (d->wind_lp_hz_per_ms > 0.0f) ? d->wind_lp_hz_per_ms : 16.0f;
        float fc = mt_clampf(min_hz + per_ms * v, min_hz, 2500.0f);
        s->wind_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * fc / (float)AS_FS));
        s->gust_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 2.0f / (float)AS_FS));
        s->gust_inc[0] = as_freq_to_inc(0.11f);
        s->gust_inc[1] = as_freq_to_inc(0.23f);
    }

    /* Prop-wash / касание: коэффициенты и усиления. */
    {
        float pw_sum = 0.0f;
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            float c = mt_clampf(s->sm.cmd[i], 0.0f, 1.0f);
            pw_sum += c * c * mt_sqrt(c);
        }
        float pwg = prop_on ? (0.05f * pw_sum) : 0.0f;
        s->pw_gain = mt_is_finite(pwg) ? pwg : 0.0f;
        s->pw_hp_a = 1.0f / (1.0f + MT_TWO_PI * 300.0f / (float)AS_FS);
        s->pw_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 2500.0f / (float)AS_FS));

        float ct = mt_clampf(s->sm.contact, 0.0f, 1.0f);
        float vn = mt_clampf(s->sm.airspeed_m_s / 15.0f, 0.0f, 1.0f);
        float ctg = noise_on ? (ct * (0.15f + 0.25f * vn)) : 0.0f;
        s->ct_gain = mt_is_finite(ctg) ? ctg : 0.0f;
        s->ct_hp_a = 1.0f / (1.0f + MT_TWO_PI * 400.0f / (float)AS_FS);
        s->ct_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 1600.0f / (float)AS_FS));
        s->ct_am_a = 1.0f - mt_exp(-(MT_TWO_PI * 60.0f / (float)AS_FS));
    }

    /* Impact: коэффициенты/частота тона. */
    {
        float cf = (s->impact_surface == 2) ? 2200.0f : 600.0f;
        s->impact_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * cf / (float)AS_FS));
        s->impact_decay = mt_exp(-1.0f / (0.08f * (float)AS_FS));
        s->impact_noise_decay = mt_exp(-1.0f / (0.020f * (float)AS_FS));
        float ifreq = 70.0f + 45.0f * mt_clampf(s->impact_env, 0.0f, 1.0f);
        s->impact_inc = as_freq_to_inc(ifreq);
    }

    /* Роторы. */
    uint32_t n_active = 0u;
    float fbp_sum = 0.0f;
    float vtip_sum = 0.0f;
    float cmd_sum = 0.0f;
    float low_amp_sum = 0.0f;
    float ibat = mt_clampf(s->sm.ibat_a, 0.0f, 200.0f);
    float ibat_n = ibat / 60.0f;

    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        as_rotor* r = &s->rotor[i];
        float arpm = s->sm.rpm[i];
        if (!mt_is_finite(arpm)) arpm = 0.0f;
        arpm = mt_clampf(mt_fabsf(arpm), 0.0f, 100000.0f);
        float rpm_max = d->rpm_max[i];
        if (!(rpm_max > 0.0f)) rpm_max = 40000.0f;
        float norm = mt_clampf(arpm / rpm_max, 0.0f, 1.0f);
        float cmd = mt_clampf(s->sm.cmd[i], 0.0f, 1.0f);
        int active = (arpm > 500.0f || cmd > 0.01f) ? 1 : 0;
        float fm = arpm / 60.0f;
        float s_cmd = mt_sqrt(cmd);
        uint32_t blades = (uint32_t)d->blades[i];
        if (blades == 0u) blades = 3u;
        float v_tip = MT_PI_F * dia * fm;
        float mach = v_tip / 343.0f;
        float bright = mt_clampf(0.65f + 0.35f * (pitch_ratio / 0.92f), 0.55f, 1.5f) *
                       (0.9f + 0.1f * mt_clampf(mach / 0.55f, 0.0f, 1.5f));

        float thrust = s->sm.thrust_n[i];
        if (!mt_is_finite(thrust)) thrust = 0.0f;
        float load_est;
        if (thrust > 0.0f) load_est = thrust / 15.0f;
        else load_est = 0.65f * cmd + 0.35f * mt_clampf(ibat_n, 0.0f, 2.0f);
        load_est = mt_clampf(load_est, 0.0f, 2.0f);

        float vax = s->sm.v_ax_m_s[i];
        if (!mt_is_finite(vax)) vax = 0.0f;
        if (mt_fabsf(vax) < 1.0e-6f) vax = mt_clampf(s->sm.airspeed_m_s, 0.0f, 80.0f);
        float adv = 0.0f;
        float denom = fm * dia;
        if (denom > 1.0e-6f) adv = mt_clampf(vax / denom, -2.0f, 3.0f);
        float jmod = 1.0f + 0.10f * mt_clampf(mt_fabsf(adv), 0.0f, 1.0f);

        float rise = cmd - r->cmd_prev;
        if (rise < 0.0f) rise = 0.0f;
        float rate = rise / block_dur;
        float boost_target = mt_clampf((rate - 0.5f) * 0.25f, 0.0f, 1.0f);
        r->boost *= mt_exp(-block_dur / 0.080f);
        if (boost_target > r->boost) r->boost = boost_target;
        r->cmd_prev = cmd;
        float boost_mod = 1.0f + 0.10f * r->boost;

        float load_mod = 1.0f + 0.12f * load_est + 0.06f * mt_clampf(mach / 0.55f, 0.0f, 1.5f);
        float amp = 0.0f;
        if (active) {
            float base = 0.28f * cmd * (0.3f + 0.7f * norm) + 0.02f * cmd;
            if (arpm > 500.0f) base += 0.02f;
            amp = d->motor_gain * base * load_mod * boost_mod;
        }
        if (!mt_is_finite(amp) || amp < 0.0f) amp = 0.0f;
        r->tone_amp = amp;
        r->active = (amp > 0.0f) ? 1 : 0;

        /* BPF-гармоники. */
        float bw[AS_MAX_BPF_HARM];
        as_bpf_weights(blades, bright, bw);
        int nb = 0;
        if (r->active) {
            float fbp = (float)blades * fm;
            for (int k = 0; k < bp_harm && k < (int)AS_MAX_BPF_HARM; ++k) {
                float fk = fbp * (float)(k + 1);
                if (fk > 0.0f && fk < fmax) {
                    r->bp_inc[nb] = as_freq_to_inc(fk);
                    r->bp_weight[nb] = bw[k] * AS_BPF_HARM_NORM;
                    nb++;
                } else {
                    break;
                }
            }
        }
        for (int k = nb; k < (int)AS_MAX_BPF_HARM; ++k) {
            r->bp_inc[k] = 0u;
            r->bp_weight[k] = 0.0f;
        }
        r->bp_count = nb;

        /* BLDC/ESC-партиалы: 0 f_e, 1 2f_e, 2 3f_e, 3 6f_e, 4 84f_m, 5 f_m, 6 f_esc. */
        for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p) {
            r->e_inc[p] = 0u;
            r->e_amp[p] = 0.0f;
        }
        if (r->active) {
            float c075 = s_cmd * mt_sqrt(s_cmd);
            float load_bldc = 1.0f + 0.15f * mt_clampf(load_est, 0.0f, 2.0f);
            float base_e = d->motor_gain * 0.075f * c075 * load_bldc;
            float fe = (float)d->pole_pairs[i] * fm;
            float mg = d->motor_gain;
            as_set_partial(r, 0u, fe, base_e, is_low);
            if (!is_low) as_set_partial(r, 1u, 2.0f * fe, base_e * 0.35f, is_low);
            if (is_high) as_set_partial(r, 2u, 3.0f * fe, base_e * 0.18f, is_low);
            if (!is_low) as_set_partial(r, 3u, 6.0f * fe, mg * 0.045f * c075 * load_bldc, is_low);
            if (!is_low) as_set_partial(r, 4u, 84.0f * fm, mg * 0.010f * s_cmd, is_low);
            if (is_high) as_set_partial(r, 5u, fm, base_e * 0.15f, is_low);

            uint32_t pwm_khz = d->pwm_khz[i];
            float fpwm = (float)pwm_khz * 1000.0f;
            float fe_safe = (fe > 200.0f) ? fe : 200.0f;
            int nn = (int)(fpwm / fe_safe + 0.5f);
            if (nn < 1) nn = 1;
            float fesc = mt_fabsf((float)nn * fe - fpwm);
            float w_pwm = (pwm_khz == 24u) ? 1.0f : ((pwm_khz == 48u) ? 0.6f : 0.3f);
            float amp_esc = d->esc_gain * w_pwm * cmd * cmd * mg * load_bldc;
            if (cmd <= 0.01f) amp_esc = 0.0f;
            if (amp_esc > 0.0f && fesc >= 60.0f && fesc < fmax &&
                !(is_low && fesc >= 10000.0f)) {
                r->e_inc[6] = as_freq_to_inc(fesc);
                r->e_amp[6] = amp_esc;
            }
        }

        /* Широкополосный аэро-шум. */
        float bb = 0.0f;
        if (r->active && noise_on) {
            float bb_weight;
            if (blades <= 2u) bb_weight = 0.80f;
            else if (blades == 3u) bb_weight = 1.00f;
            else if (blades == 4u) bb_weight = 1.20f;
            else bb_weight = mt_clampf(1.20f + 0.08f * (float)(blades - 4u), 1.20f, 1.60f);
            float cmd_noise = cmd * (0.5f + 0.5f * s_cmd);
            float mach_mod = 0.6f + 0.4f * mt_clampf(mach / 0.55f, 0.0f, 1.5f);
            float load_noise = 1.0f + 0.15f * mt_clampf(ibat_n, 0.0f, 2.0f) + 0.05f * load_est;
            bb = AS_BB_COEFF * bb_weight * cmd_noise * (0.3f + 0.7f * norm) * mach_mod *
                 load_noise * jmod * boost_mod;
            if (!mt_is_finite(bb) || bb < 0.0f) bb = 0.0f;
        }
        r->noise_amp = bb;
        low_amp_sum += bb;

        /* Панорама equal-power по rotor_pos_frd.y. */
        float pan = mt_clampf(d->rotor_pos_frd[i][1] / 0.30f, -0.6f, 0.6f);
        float ang = (pan + 1.0f) * (MT_PI_F * 0.25f);
        r->pan_l = mt_cos(ang);
        r->pan_r = mt_sin(ang);

        if (r->active) {
            n_active++;
            fbp_sum += (float)blades * fm;
            vtip_sum += v_tip;
            cmd_sum += cmd;
        }
    }

    if (is_low && noise_on) {
        s->low_noise_amp = low_amp_sum * 0.75f;
        if (!mt_is_finite(s->low_noise_amp) || s->low_noise_amp < 0.0f) s->low_noise_amp = 0.0f;
    } else {
        s->low_noise_amp = 0.0f;
    }

    /* Свист (Medium/High): fc = ratio*mean(f_bp), Q из дескриптора; w от v_tip. */
    if (whistle_on && n_active > 0u) {
        float inv_n = 1.0f / (float)n_active;
        float fbp_mean = fbp_sum * inv_n;
        float vtip_mean = vtip_sum * inv_n;
        float cmd_mean = cmd_sum * inv_n;
        float w = mt_clampf((vtip_mean - 90.0f) / 160.0f, 0.0f, 1.0f);
        float ratio = (d->whistle_hz_ratio > 0.0f) ? d->whistle_hz_ratio : 2.0f;
        float fc = mt_clampf(ratio * fbp_mean, 1200.0f, 8000.0f);
        float q = (d->whistle_q > 0.5f) ? d->whistle_q : 18.0f;
        float ww = MT_PI_F * fc / (float)AS_FS;
        float cw = mt_cos(ww);
        float sw = mt_sin(ww);
        float g = (cw > 1.0e-3f) ? (sw / cw) : 0.2f;
        if (g > 2.0f) g = 2.0f;
        float k = 1.0f / q;
        float a1 = 1.0f / (1.0f + g * (g + k));
        float gain = d->whistle_gain * w * w * (0.5f + 0.5f * cmd_mean);
        if (fc >= fmax || !mt_is_finite(gain) || gain < 0.0f) gain = 0.0f;
        s->wh_a1 = a1;
        s->wh_a2 = g * a1;
        s->wh_a3 = g * s->wh_a2;
        s->wh_gain = gain;
    } else {
        s->wh_gain = 0.0f;
        s->wh_a1 = s->wh_a2 = s->wh_a3 = 0.0f;
    }

    /* Панорама событийных ESC (ширина только High). */
    for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
        if (is_high) {
            float ang = (AS_ESC_PAN[v] + 1.0f) * (MT_PI_F * 0.25f);
            s->ev_voice[v].pan_l = mt_cos(ang);
            s->ev_voice[v].pan_r = mt_sin(ang);
        } else {
            s->ev_voice[v].pan_l = 0.70710678f;
            s->ev_voice[v].pan_r = 0.70710678f;
        }
    }

    /* Активные голоса: 4 ротора + событийный голос + FC-бипер + удар. */
    uint32_t active_count = 0u;
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        if (s->rotor[i].tone_amp > 0.0f) active_count++;
    }
    if (s->ev_active != 0) {
        int esc_sound = 0;
        for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
            if (s->ev_voice[v].delay_left != 0u) continue;
            uint32_t si = s->ev_voice[v].seg_idx;
            if (si < (uint32_t)s->ev_seg_count) {
                if (s->ev_seg[si].freq_hz > 0.0f && s->ev_voice[v].seg_pos < s->ev_seg[si].dur) {
                    esc_sound = 1;
                    break;
                }
            }
        }
        if (esc_sound) active_count++;
    }
    if (s->beep_active) active_count++;
    if (s->impact_env > 1.0e-4f || s->impact_noise_env > 1.0e-4f) active_count++;
    if (active_count > s->max_voices) active_count = s->max_voices;
    s->block_active_voices = active_count;
    as_atomic_store_u32(&s->active_voices, active_count);
}

/* ------------------------------------------------------------------------- */
/* Пофреймовый рендер                                                         */
/* ------------------------------------------------------------------------- */

void as__voice_render_buses(as_state* s, float* rotor_l, float* rotor_r, float* event_l,
                            float* event_r, float* impact_l, float* impact_r, uint32_t n) {
    if (s == NULL || rotor_l == NULL || rotor_r == NULL || event_l == NULL || event_r == NULL ||
        impact_l == NULL || impact_r == NULL)
        return;
    const float* tbl = s->sine;
    int prof = (int)s->profile_cur;
    int is_low = (prof == (int)AS_PROFILE_LOW);
    int is_high = (prof == (int)AS_PROFILE_HIGH);
    int ev_harm = is_low ? 4 : (is_high ? 8 : 6);
    int beep_on = (s->flags & AS_FLAG_DISABLE_BEEP) == 0u;
    int mode_count = s->mode_active_count;

    float mode_imp_local[AS_FRAME_MODES_MAX];
    for (uint32_t m = 0; m < AS_FRAME_MODES_MAX; ++m) {
        mode_imp_local[m] = s->mode_imp[m];
        s->mode_imp[m] = 0.0f;
    }

    int wind_active = (s->wind_gain_cur > 0.0f || s->wind_ambient_cur > 0.0f);
    int low_noise_active = (s->low_noise_amp > 0.0f);

    for (uint32_t j = 0; j < n; ++j) {
        float l = 0.0f; /* rotor bus */
        float r = 0.0f;
        float evl = 0.0f; /* event bus */
        float evr = 0.0f;
        float iml = 0.0f; /* impact bus */
        float imr = 0.0f;
        float bus = 0.0f;

        /* --- 4 ротора: BPF + BLDC/ESC + аэро-шум + панорама --- */
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            as_rotor* ro = &s->rotor[i];
            if (ro->tone_amp <= 0.0f && ro->noise_amp <= 0.0f) continue;
            float v = 0.0f;
            if (ro->tone_amp > 0.0f) {
                float tone = 0.0f;
                for (int k = 0; k < ro->bp_count; ++k) {
                    tone += ro->bp_weight[k] * as_sine_lookup(tbl, ro->bp_phase[k]);
                    ro->bp_phase[k] += ro->bp_inc[k];
                }
                v += tone * ro->tone_amp;
                for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p) {
                    if (ro->e_amp[p] != 0.0f) {
                        v += ro->e_amp[p] * as_sine_lookup(tbl, ro->e_phase[p]);
                        ro->e_phase[p] += ro->e_inc[p];
                    }
                }
            }
            if (!is_low && ro->noise_amp > 0.0f) {
                float white = as_white_from_u32(as_xorshift32(&ro->rng));
                float hp = s->noise_hp_a * (ro->n_hp_y + white - ro->n_hp_x);
                ro->n_hp_x = white;
                ro->n_hp_y = mt_flushf(hp);
                ro->n_lp1 += (hp - ro->n_lp1) * s->noise_lp_a;
                ro->n_lp2 += (ro->n_lp1 - ro->n_lp2) * s->noise_lp_a;
                ro->n_lp3 += (ro->n_lp2 - ro->n_lp3) * s->noise_lp_a;
                ro->n_lp4 += (ro->n_lp3 - ro->n_lp4) * s->noise_lp_a;
                float nz = ro->n_lp4;
                if (is_high && s->hump_on != 0) {
                    float v3 = nz - ro->n_hump_ic2;
                    float v1 = s->hump_a1 * ro->n_hump_ic1 + s->hump_a2 * v3;
                    float v2 = ro->n_hump_ic2 + s->hump_a2 * ro->n_hump_ic1 + s->hump_a3 * v3;
                    ro->n_hump_ic1 = 2.0f * v1 - ro->n_hump_ic1;
                    ro->n_hump_ic2 = 2.0f * v2 - ro->n_hump_ic2;
                    nz = nz * 0.75f + v1 * 0.45f;
                }
                ro->n_turb += (white - ro->n_turb) * s->noise_turb_a;
                float tmod = 1.0f + 0.15f * ro->n_turb;
                v += nz * ro->noise_amp * tmod;
            }
            v *= s->gyro_mod;
            bus += v;
            l += v * ro->pan_l;
            r += v * ro->pan_r;
        }

        /* --- LOW: общий моно-шум вместо 4 шумовых голосов --- */
        if (is_low && low_noise_active) {
            float white = as_white_from_u32(as_xorshift32(&s->low_rng));
            float hp = s->noise_hp_a * (s->low_hp_y + white - s->low_hp_x);
            s->low_hp_x = white;
            s->low_hp_y = mt_flushf(hp);
            s->low_lp += (hp - s->low_lp) * s->noise_lp_a;
            float nz = s->low_lp * s->low_noise_amp;
            bus += nz;
            l += nz * 0.70710678f;
            r += nz * 0.70710678f;
        }

        /* --- prop-wash --- */
        if (s->pw_gain > 0.0f) {
            float white = as_white_from_u32(as_xorshift32(&s->pw_rng));
            float hp = s->pw_hp_a * (s->pw_hp_y + white - s->pw_hp_x);
            s->pw_hp_x = white;
            s->pw_hp_y = mt_flushf(hp);
            s->pw_lp += (hp - s->pw_lp) * s->pw_lp_a;
            s->pw_lp2 += (s->pw_lp - s->pw_lp2) * s->pw_lp_a;
            s->pw_lp3 += (s->pw_lp2 - s->pw_lp3) * s->pw_lp_a;
            s->pw_lp4 += (s->pw_lp3 - s->pw_lp4) * s->pw_lp_a;
            float v = s->pw_lp4 * s->pw_gain * 1.6f;
            l += v;
            r += v;
        }

        /* --- касание/скрейп --- */
        if (s->ct_gain > 0.0f) {
            float white = as_white_from_u32(as_xorshift32(&s->ct_rng));
            float hp = s->ct_hp_a * (s->ct_hp_y + white - s->ct_hp_x);
            s->ct_hp_x = white;
            s->ct_hp_y = mt_flushf(hp);
            s->ct_lp += (hp - s->ct_lp) * s->ct_lp_a;
            s->ct_am += (white - s->ct_am) * s->ct_am_a;
            float am = 1.0f + 0.6f * s->ct_am;
            float v = s->ct_lp * am * s->ct_gain * 1.5f;
            iml += v;
            imr += v;
        }

        /* --- ветер/порывы/фон --- */
        if (wind_active) {
            float gust = 1.0f;
            if (!is_low) {
                uint32_t gw = as_xorshift32(&s->wind_rng[0]);
                s->gust_lp[0] += (as_white_from_u32(gw) - s->gust_lp[0]) * s->gust_lp_a;
                gust = 1.0f + 0.15f * as_sine_lookup(tbl, s->gust_phase[0]) +
                       0.10f * as_sine_lookup(tbl, s->gust_phase[1]) + 0.25f * s->gust_lp[0];
                gust = mt_clampf(gust, 0.4f, 1.8f);
                s->gust_phase[0] += s->gust_inc[0];
                s->gust_phase[1] += s->gust_inc[1];
            }
            float gain = s->wind_gain_cur * gust + s->wind_ambient_cur;
            if (is_low) {
                float white = as_white_from_u32(as_xorshift32(&s->wind_rng[0]));
                s->wind_z1[0] += (white - s->wind_z1[0]) * s->wind_lp_a;
                s->wind_z2[0] += (s->wind_z1[0] - s->wind_z2[0]) * s->wind_lp_a;
                float v = s->wind_z2[0] * gain * 0.9f;
                l += v * 0.70710678f;
                r += v * 0.70710678f;
            } else {
                for (uint32_t ch = 0; ch < 2u; ++ch) {
                    float white = as_white_from_u32(as_xorshift32(&s->wind_rng[ch]));
                    s->wind_z1[ch] += (white - s->wind_z1[ch]) * s->wind_lp_a;
                    s->wind_z2[ch] += (s->wind_z1[ch] - s->wind_z2[ch]) * s->wind_lp_a;
                    float v = s->wind_z2[ch] * gain * 0.9f;
                    if (ch == 0u) l += v;
                    else r += v;
                }
            }
        }

        /* --- свист --- */
        if (s->wh_gain > 0.0f) {
            float white = as_white_from_u32(as_xorshift32(&s->wh_rng));
            float v3 = white - s->wh_ic2;
            float v1 = s->wh_a1 * s->wh_ic1 + s->wh_a2 * v3;
            float v2 = s->wh_ic2 + s->wh_a2 * s->wh_ic1 + s->wh_a3 * v3;
            s->wh_ic1 = 2.0f * v1 - s->wh_ic1;
            s->wh_ic2 = 2.0f * v2 - s->wh_ic2;
            float v = v1 * s->wh_gain * 2.0f;
            l += v;
            r += v;
        }

        /* --- моды рамы + интермодуляция + gyro/удар --- */
        s->bus_sq_lp += (bus * bus - s->bus_sq_lp) * s->lp4k_a;
        float m_in = bus + 0.25f * s->bus_sq_lp + s->gyro_term;
        if (mode_count > 0) {
            float mout = 0.0f;
            for (int m = 0; m < mode_count; ++m) {
                float x = m_in;
                if (j == 0u) x += mode_imp_local[m];
                float y = s->mode_b0[m] * x + s->mode_z1[m];
                s->mode_z1[m] = -s->mode_a1[m] * y + s->mode_z2[m];
                s->mode_z2[m] = -s->mode_b0[m] * x - s->mode_a2[m] * y;
                mout += y * s->mode_gain[m];
            }
            mout *= AS_MODE_MIX;
            l += mout;
            r += mout;
        }

        /* --- удары: тон с падением тона + шумовой импульс + декей --- */
        if (s->impact_env > 0.0f || s->impact_noise_env > 0.0f) {
            float white = as_white_from_u32(as_xorshift32(&s->impact_rng));
            s->impact_lp += (white - s->impact_lp) * s->impact_lp_a;
            float iv = 0.0f;
            if (s->impact_env > 0.0f) {
                s->impact_phase += s->impact_inc;
                float osc = as_sine_lookup(tbl, s->impact_phase);
                iv += s->impact_env * (0.45f * osc + 0.30f * s->impact_lp);
                s->impact_env *= s->impact_decay;
                if (s->impact_env < 1.0e-4f) s->impact_env = 0.0f;
            }
            if (s->impact_noise_env > 0.0f) {
                iv += s->impact_noise_env * 0.9f * s->impact_lp;
                s->impact_noise_env *= s->impact_noise_decay;
                if (s->impact_noise_env < 1.0e-4f) s->impact_noise_env = 0.0f;
            }
            iml += iv;
            imr += iv;
        }

        /* --- событийный голос ESC (4 голоса, гейт attack/release) --- */
        if (s->ev_active != 0 && s->ev_seg_count > 0) {
            float ev_l = 0.0f;
            float ev_r = 0.0f;
            for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
                if (s->ev_voice[v].delay_left > 0u) {
                    s->ev_voice[v].delay_left--;
                    continue;
                }
                while (s->ev_voice[v].seg_idx < (uint32_t)s->ev_seg_count) {
                    uint32_t si = s->ev_voice[v].seg_idx;
                    if (s->ev_voice[v].seg_pos >= s->ev_seg[si].dur) {
                        s->ev_voice[v].seg_idx = si + 1u;
                        s->ev_voice[v].seg_pos = 0u;
                        s->ev_voice[v].cur_seg = -1;
                        continue;
                    }
                    break;
                }
                if (s->ev_voice[v].seg_idx >= (uint32_t)s->ev_seg_count) continue;
                uint32_t si = s->ev_voice[v].seg_idx;
                if (s->ev_voice[v].cur_seg != (int32_t)si) {
                    s->ev_voice[v].cur_seg = (int32_t)si;
                    float f = s->ev_seg[si].freq_hz;
                    if (f > 0.0f) {
                        float df = f * s->ev_voice[v].detune;
                        s->ev_voice[v].freq_hz = df;
                        s->ev_voice[v].inc = as_freq_to_inc(df);
                        s->ev_voice[v].phase = 0u;
                    } else {
                        s->ev_voice[v].freq_hz = 0.0f;
                        s->ev_voice[v].inc = 0u;
                    }
                }
                if (s->ev_voice[v].freq_hz > 0.0f && s->ev_voice[v].inc != 0u) {
                    uint32_t dur = s->ev_seg[si].dur;
                    uint32_t pos = s->ev_voice[v].seg_pos;
                    float tone = as_harm_tone(tbl, s->ev_voice[v].phase, s->ev_voice[v].freq_hz,
                                              ev_harm, s->ev_harm_off);
                    float env = as_soft_gate(pos, dur, AS_EV_ATK, AS_EV_REL);
                    float smp = tone * env * s->ev_amp * s->ev_voice[v].gain;
                    ev_l += smp * s->ev_voice[v].pan_l;
                    ev_r += smp * s->ev_voice[v].pan_r;
                    s->ev_voice[v].phase += s->ev_voice[v].inc;
                }
                s->ev_voice[v].seg_pos++;
            }
            evl += ev_l;
            evr += ev_r;
        }

        /* --- FC buzzer (as_trigger_beeper): гармонический тон + огибающая --- */
        if (beep_on && s->beep_active) {
            float env = 1.0f;
            if (s->beep_pos < s->beep_atk) {
                env = (float)(s->beep_pos + 1u) / (float)s->beep_atk;
            }
            uint32_t rem = s->beep_total - s->beep_pos;
            if (rem <= s->beep_rel) {
                float rv = (float)rem / (float)s->beep_rel;
                if (rv < env) env = rv;
            }
            float tone = as_harm_tone(tbl, s->beep_phase, s->beep_freq_hz, ev_harm,
                                      s->ev_harm_off);
            float v = tone * s->beep_amp * env;
            evl += v;
            evr += v;
            s->beep_phase += s->beep_inc;
            s->beep_pos++;
            if (s->beep_pos >= s->beep_total) s->beep_active = 0;
        }

        /* --- respawn fade-in --- */
        if (s->respawn_left > 0u) {
            s->respawn_gain += s->respawn_step;
            if (s->respawn_gain > 1.0f) s->respawn_gain = 1.0f;
            s->respawn_left--;
        }
        float fade = s->respawn_gain;
        if (!mt_is_finite(fade)) fade = 1.0f;
        rotor_l[j] = l * fade;
        rotor_r[j] = r * fade;
        event_l[j] = evl * fade;
        event_r[j] = evr * fade;
        impact_l[j] = iml * fade;
        impact_r[j] = imr * fade;
    }

    /* Завершение событийной последовательности. */
    if (s->ev_active != 0) {
        int all_done = 1;
        for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
            while (s->ev_voice[v].seg_idx < (uint32_t)s->ev_seg_count) {
                uint32_t si = s->ev_voice[v].seg_idx;
                if (s->ev_voice[v].seg_pos >= s->ev_seg[si].dur) {
                    s->ev_voice[v].seg_idx = si + 1u;
                    s->ev_voice[v].seg_pos = 0u;
                    s->ev_voice[v].cur_seg = -1;
                    continue;
                }
                break;
            }
            if (s->ev_voice[v].seg_idx < (uint32_t)s->ev_seg_count ||
                s->ev_voice[v].delay_left > 0u) {
                all_done = 0;
                break;
            }
        }
        if (all_done != 0) s->ev_active = 0;
    }
}

/* Legacy-обёртка суммы шин (для внутренних вызовов/совместимости). */
void as__voice_render(as_state* s, float* out_l, float* out_r, uint32_t n) {
    if (s == NULL || out_l == NULL || out_r == NULL || n == 0u) return;
    if (n > AS_MAX_BLOCK_FRAMES) n = AS_MAX_BLOCK_FRAMES;
    float rl[AS_MAX_BLOCK_FRAMES], rr[AS_MAX_BLOCK_FRAMES];
    float el[AS_MAX_BLOCK_FRAMES], er[AS_MAX_BLOCK_FRAMES];
    float il[AS_MAX_BLOCK_FRAMES], ir[AS_MAX_BLOCK_FRAMES];
    as__voice_render_buses(s, rl, rr, el, er, il, ir, n);
    for (uint32_t j = 0; j < n; ++j) {
        out_l[j] = rl[j] + el[j] + il[j];
        out_r[j] = rr[j] + er[j] + ir[j];
    }
}

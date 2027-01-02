/* as_voice.c — процедурная модель слоёв audio_synth (T-256, T-261/ADR-049).
 *
 * Слои:
 *   1) МОТОРНЫЙ слой (громкость motor_gain): BLDC/ESC-партиалы f_e, 2f_e, 3f_e, 6f_e,
 *      84f_m, f_m, ШИМ-алиас f_esc + gyro-модуляция; НЕ масштабируется prop_gain;
 *   2) ПРОПЕЛЛЕРНЫЙ слой (громкость prop_gain): BPF-гармоники f_bp = B*f_m, умеренный
 *      supersaw-банк (3/5/7 слегка расстроенных band-limited saw-голосов вокруг f_bp,
 *      гармоники ограничены профилем K=2/4/6), широкополосный аэро-шум, whistle и
 *      prop-wash; motor_gain его не масштабирует;
 *   3) ВЕТЕР/ambient — отдельный слой wind_gain_coeff (линейный шум 48 кГц);
 *   4) моды рамы (вход — только prop-слой, gyro и удары; при prop_gain=0 вклад
 *      роторного возбуждения отсутствует), касание/удары, событийный голос ESC/бузер.
 *
 * T-261: каждые синтезные слои (моторы, пропеллеры/supersaw, события/писки, удары/
 * касание, моды) генерируются на Fs*OSF (Low x2 / Medium x4 / High x8) и проходят
 * собственный anti-alias ФНЧ-дециматор (6-й порядок Баттерворта, 20 кГц) перед
 * суммированием в шины/postfx. Ветер/ambient — линейный шумовой слой без алиасинга
 * (оптимизация зафиксирована в docs/perf/audio.md) на 48 кГц.
 *
 * T-261: disarm/STARTUP плавно гасят непрерывные слои (arm_gate, tau 50 мс); события/
 * писки/beacon и FC buzzer независимы. Статическое касание (airspeed=0, gyro=0) не
 * шумит; ambient гейтится движением. При beep_source=FIRMWARE встроенные ESC-события не
 * синтезируются (состояние disarm/auto-beacon обновляется), PCM идёт в event-шину.
 * T-263: per-rotor RPM-гейт (smoothstep 3000..6500 об/мин, attack/release 40/120 мс)
 * масштабирует motor+prop слои (БПФ/суперпила/BLDC/аэро-шум/свист/prop-wash); ветер,
 * события/писки, касание/удары и gyro-моды RPM-гейтом не затрагиваются.
 *
 * Детерминизм: фиксированные PRNG-сиды xorshift32, целочисленные фазы, только float32
 * + таблица синусов/saw; коэффициенты на границе блока (mt_sin/mt_cos/mt_exp/mt_sqrt).
 * 0 malloc/libm/wall-clock в as_render. */
#include "audio_internal.h"

#define AS_BB_COEFF       0.36f /* базовая амплитуда широкополосного аэро-шума */
#define AS_MODE_MIX       0.600f
#define AS_MODE_IMP_SCALE 0.500f
#define AS_EVENT_BASE_AMP 0.160f
#define AS_EVENT_BEACON_X 1.40f
#define AS_BEACON_REPEAT_S 3u
#define AS_EV_ATK         192u  /* 4 мс в базовых сэмплах 48 кГц */
#define AS_EV_REL         384u  /* 8 мс */
#define AS_ESC_START_STEP 192u  /* 4 мс */
#define AS_ARM_TAU_S      0.050f
#define AS_SAW_MIX        0.80f /* уровень supersaw-банка относительно BPF tone */
/* T-266: throttle-зависимый LP тембра supersaw (на низком газе темнее/мягче,
 * на высоком ярче; cutoff = fbp * (base + span * cmd), Гц). */
#define AS_SAW_LP_BASE    4.0f
#define AS_SAW_LP_SPAN    26.0f
#define AS_SAW_LP_MIN_HZ  180.0f
#define AS_SAW_LP_MAX_HZ  18000.0f
/* T-266: низкий газ — до hover; выше 0.33 газа тембр максимально яркий
 * (T-263 hover/full метрики сохраняются, низкий газ остаётся темнее). */
#define AS_GAS_DARK_LO    0.08f
#define AS_GAS_DARK_HI    0.33f
/* T-263: RPM-гейт громкости motor/prop слоёв (абсолютные об/мин, smoothstep). */
#define AS_RPM_GATE_LO     3000.0f
#define AS_RPM_GATE_HI     6500.0f
#define AS_RPM_GATE_TAU_ATT 0.040f
#define AS_RPM_GATE_TAU_REL 0.120f
/* T-264/T-266: armed idle — калиброванный по спектру/HPF уровень.
 * Порог определяется RPM-профилем rpm_max (idle ~7.15% rpm_max), cmd около idle;
 * idle_gain рассчитывается из спектральной мощности BPF+supersaw после
 * профильного HPF (120/180/210 Гц) так, чтобы пост-HPF RMS до мастера был
 * одинаковым по пресетам (~AS_IDLE_TARGET_RMS, до мастера; master 70 % => ~-36 dBFS). */
#define AS_IDLE_CMD_MAX     0.12f
#define AS_IDLE_RPM_FRAC    0.0715f
#define AS_IDLE_RAMP_LO     0.85f
#define AS_IDLE_TARGET_RMS  0.0175f
#define AS_IDLE_NOISE_RMS   0.137f /* RMS uniform white через HP150+4xLP3200 (без HPF) */
#define AS_IDLE_NOISE_HZ    500.0f /* центроид шумовой полосы для оценки HPF */

/* V1.2: более яркий спектр писков (более пологий спад 1/k^0.7, до 12 гармоник,
 * сумма весов 4.3334; нормировка сохраняет суммарный пик ~1 как у прежней таблицы). */
static const float AS_EV_HW[AS_MAX_EV_HARM] = {
    1.0000f, 0.6156f, 0.4635f, 0.3789f, 0.3241f, 0.2853f,
    0.2561f, 0.2333f, 0.2148f, 0.1995f, 0.1867f, 0.1756f};
static const float AS_EV_HNORM = 0.23077f;
static const float AS_BPF_W2[AS_MAX_BPF_HARM] = {1.0f, 0.34f, 0.16f, 0.08f, 0.04f, 0.02f};
static const float AS_BPF_W3[AS_MAX_BPF_HARM] = {1.0f, 0.45f, 0.24f, 0.13f, 0.07f, 0.04f};
static const float AS_BPF_W4[AS_MAX_BPF_HARM] = {1.0f, 0.55f, 0.31f, 0.18f, 0.10f, 0.06f};
static const uint32_t AS_ROTOR_SEEDS[AS_MOTORS] = {0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u,
                                                   0x27D4EB2Fu};
static const float AS_ESC_DETUNE[AS_EV_VOICES] = {1.0f, 0.994f, 1.005f, 0.996f};
static const float AS_ESC_GAIN[AS_EV_VOICES] = {1.0f, 0.90f, 0.95f, 0.88f};
static const float AS_ESC_PAN[AS_EV_VOICES] = {-0.35f, 0.35f, -0.15f, 0.15f};

/* T-266: supersaw-банк с более выраженными sidebands (PO: низкий газ звучал
 * синусоидно/органом). Центральный голос остаётся ведущим, но боковые веса и
 * расстройка заметно усилены; число голосов: Low/Medium 3, High 5. */
static const float AS_SAW_OFF3[3] = {-0.010f, 0.0f, 0.010f};
static const float AS_SAW_W3[3] = {0.42f, 1.0f, 0.42f};
static const float AS_SAW_OFF5[5] = {-0.016f, -0.008f, 0.0f, 0.008f, 0.016f};
static const float AS_SAW_W5[5] = {0.28f, 0.42f, 1.0f, 0.42f, 0.28f};
static const float AS_SAW_OFF7[7] = {-0.020f, -0.014f, -0.007f, 0.0f, 0.007f, 0.014f, 0.020f};
static const float AS_SAW_W7[7] = {0.14f, 0.20f, 0.30f, 1.0f, 0.30f, 0.20f, 0.14f};
static const int AS_SAW_K[AS_SAW_TABLES] = {2, 4, 6, 8, 12};

/* Встроенная мелодия Bluejay по умолчанию (128-байтный блоб: 4 метаданных + пары
 * Temp4/Temp3; 13,0 — пауза 13 мс; 211,0 — пауза 211 мс; ноты B4/E5/B4/F#5/E5/B5/B5). */
static const uint8_t AS_DEF_MELODY[AS_BEEP_MELODY_BYTES] = {
    2u, 58u, 4u, 32u,
    52u, 66u, 13u, 0u, 69u, 45u, 13u, 0u, 52u, 66u, 13u, 0u, 78u, 39u,
    211u, 0u, 69u, 45u, 208u, 25u, 52u, 25u, 0u};

static const float AS_DECIM_Q[AS_OS_BIQUADS] = {0.54119610f, 1.30656296f};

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

/* Гармонический тон события: до 12 гармоник (профиль задаёт 6/9/12), фазы 0.17k;
 * партиалы >= 0.45*Fs (базового 48 кГц) пропускаются. */
static float as_harm_tone(const float* tbl, uint32_t phase, float freq_hz, int harm_max,
                          const uint32_t* offs) {
    const float fmax = 0.45f * (float)AS_FS;
    float v = 0.0f;
    if (!(freq_hz > 0.0f) || harm_max <= 0) return 0.0f;
    if (harm_max > (int)AS_MAX_EV_HARM) harm_max = (int)AS_MAX_EV_HARM;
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

/* T-266: магнитуда RBJ HPF 2-го порядка Q=0.7071 (как в as_post.c/T-263). */
static float as_hpf_mag(float f_hz, float hpf_hz) {
    if (!(f_hz > 0.0f) || !(hpf_hz > 0.0f)) return 0.0f;
    float r = f_hz / hpf_hz;
    float rr = r * r;
    return rr / mt_sqrt(1.0f + rr * rr);
}

/* T-266: комплексная передача банка мод рамы на частоте f (коэффициенты
 * mode_b0/a1/a2 рассчитаны на fs_os; H = b0(1-z^-2)/(1+a1 z^-1+a2 z^-2)). */
static void as_mode_transfer(const as_state* s, int mode_count, float f_hz, float fs_os,
                             float* out_r, float* out_i) {
    float tr = 0.0f, ti = 0.0f;
    if (f_hz > 0.0f) {
        float w = MT_TWO_PI * f_hz / fs_os;
        float c = mt_cos(w);
        float sn = mt_sin(w);
        float c2 = c * c - sn * sn;
        float s2 = 2.0f * sn * c;
        for (int m = 0; m < mode_count && m < (int)AS_FRAME_MODES_MAX; ++m) {
            float nr = s->mode_b0[m] * (1.0f - c2);
            float ni = s->mode_b0[m] * s2;
            float dr = 1.0f + s->mode_a1[m] * c + s->mode_a2[m] * c2;
            float di = -s->mode_a1[m] * sn - s->mode_a2[m] * s2;
            float d2 = dr * dr + di * di;
            if (d2 <= 1.0e-20f) continue;
            float hr = (nr * dr + ni * di) / d2;
            float hi = (ni * dr - nr * di) / d2;
            float g = s->mode_gain[m] * AS_MODE_MIX;
            tr += g * hr;
            ti += g * hi;
        }
    }
    if (out_r) *out_r = tr;
    if (out_i) *out_i = ti;
}

/* T-266: фаза из 32-битного аккумулятора (0x9E3779B9 * mult, turns) в радианах. */
static float as_phase_rad(uint32_t mult) {
    uint32_t ph = 0x9E3779B9u * mult;
    return MT_TWO_PI * ((float)ph * (1.0f / 4294967296.0f));
}

static int as_partial_allowed(float f, int is_low) {
    if (!(f > 0.0f) || !mt_is_finite(f)) return 0;
    if (f >= 0.45f * (float)AS_FS) return 0;
    if (is_low && f >= 10000.0f) return 0;
    return 1;
}

static void as_set_partial(as_rotor* r, uint32_t idx, float f, float amp, int is_low,
                           uint32_t osf) {
    if (idx >= AS_MAX_BLDC_PART) return;
    if (amp > 0.0f && as_partial_allowed(f, is_low)) {
        r->e_inc[idx] = as_freq_to_inc_os(f, osf);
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
    uint32_t osf = s->os_factor_cur;
    if (osf != 1u && osf != 2u && osf != 4u && osf != 8u) osf = 1u;
    float dur_f = dur_ms * 48.0f * (float)osf + 0.5f;
    uint32_t dur = (dur_f > 0.0f) ? (uint32_t)dur_f : 1u;
    if (dur == 0u) dur = 1u;
    if (freq_hz < 0.0f || !mt_is_finite(freq_hz)) freq_hz = 0.0f;
    s->ev_seg[*count].freq_hz = freq_hz;
    s->ev_seg[*count].dur = dur;
    (*count)++;
}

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
    if (built == 0) (void)as_ev_parse_blob(s, AS_DEF_MELODY, count);
}

static void as_ev_build_blheli_s(as_state* s, int* count) {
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

/* T-006: тоны f1..f5 Bluejay (Fx.asm/формула RESEARCH-16 §5.4) и BLHeli_S. */
static void as_ev_tone_id(float fw, uint32_t tone_id, float* freq, float* dur) {
    static const float bj_f[5] = {492.4f, 661.5f, 746.8f, 983.0f, 1118.9f};
    static const float bj_d[5] = {107.6f, 116.4f, 123.2f, 142.4f, 156.4f};
    static const float bs_f[5] = {835.6f, 972.0f, 1107.5f, 1220.9f, 1220.9f};
    static const float bs_d[5] = {143.6f, 144.0f, 162.5f, 163.8f, 163.8f};
    if (tone_id < 1u) tone_id = 1u;
    if (tone_id > 5u) tone_id = 5u;
    uint32_t idx = tone_id - 1u;
    if (fw == AS_BEEP_FIRMWARE_BLHELI_S) {
        *freq = bs_f[idx];
        *dur = bs_d[idx];
    } else if (fw == AS_BEEP_FIRMWARE_NONE) {
        *freq = 0.0f;
        *dur = 0.0f;
    } else {
        *freq = bj_f[idx];
        *dur = bj_d[idx];
    }
}

static void as_ev_short_tone(float fw, uint32_t type, float* freq, float* dur) {
    int blue = (fw == AS_BEEP_FIRMWARE_BLUEJAY || fw == AS_BEEP_FIRMWARE_CUSTOM);
    if (type == AS_EVENT_ARM) {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 1220.9f; *dur = 163.8f; }
        else if (blue) { *freq = 661.5f; *dur = 66.3f; }
        else { *freq = 700.0f; *dur = 80.0f; }
    } else if (type == AS_EVENT_DISARM) {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 835.6f; *dur = 143.6f; }
        else if (blue) { *freq = 492.4f; *dur = 60.9f; }
        else { *freq = 600.0f; *dur = 80.0f; }
    } else {
        if (fw == AS_BEEP_FIRMWARE_BLHELI_S) { *freq = 1220.9f; *dur = 163.8f; }
        else if (blue) { *freq = 983.0f; *dur = 211.6f; }
        else { *freq = 1000.0f; *dur = 150.0f; }
    }
}

/* ------------------------------------------------------------------------- */
/* Reset и коэффициенты дециматоров                                           */
/* ------------------------------------------------------------------------- */

void as__voice_reset(as_state* s) {
    if (s == NULL) return;
    static const float AS_SQRT_HALF = 0.70710678f;
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        as_rotor* r = &s->rotor[i];
        memset(r, 0, sizeof(*r));
        for (uint32_t k = 0; k < AS_MAX_BPF_HARM; ++k)
            r->bp_phase[k] = 0x9E3779B9u * (i * 7u + k + 1u);
        for (uint32_t v = 0; v < AS_MAX_SAW_VOICES; ++v)
            r->saw_phase[v] = 0x9E3779B9u * (i * 17u + v + 5u);
        for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p)
            r->e_phase[p] = 0x85EBCA6Bu * (i * 13u + p + 3u);
        r->rng = AS_ROTOR_SEEDS[i];
        r->lfo_phase[0] = 0x1234567u * (i + 1u);
        r->lfo_phase[1] = 0x7654321u * (i + 1u);
        r->pan_l = AS_SQRT_HALF;
        r->pan_r = AS_SQRT_HALF;
        r->saw_tbl_idx = 0;
        r->saw_lp = 0.0f;
        r->saw_lp_a = 0.0f;
    }
    s->low_rng = 0x7F4A7C15u;
    s->low_hp_x = s->low_hp_y = 0.0f;
    s->low_lp1 = s->low_lp2 = s->low_lp3 = s->low_lp4 = 0.0f;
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
        s->mode_imp_z1[m] = 0.0f;
        s->mode_imp_z2[m] = 0.0f;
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
    s->impact_decay = 1.0f;
    s->impact_noise_decay = 1.0f;
    s->impact_phase = 0u;
    s->impact_inc = 0u;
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

    s->arm_gate = 1.0f;
    s->arm_target = 1.0f;

    for (uint32_t c = 0; c < 2u; ++c) {
        as_decim_reset(&s->decim_motor[c]);
        as_decim_reset(&s->decim_prop[c]);
        as_decim_reset(&s->decim_event[c]);
    }
    as_decim_reset(&s->decim_impact);
    as_decim_reset(&s->decim_modal);

    as_atomic_store_u32(&s->pcm_head, 0u);
    as_atomic_store_u32(&s->pcm_tail, 0u);

    s->block_active_voices = 0u;
}

/* T-266: смена per-layer OS на границе блока — детерминированно масштабируем
 * длительности/позиции активных event/beep-голосов и пересчитываем inc. */
void as__voice_rescale_os(as_state* s, uint32_t old_osf, uint32_t new_osf) {
    if (s == NULL || old_osf == 0u || new_osf == 0u || old_osf == new_osf) return;
    float ratio = (float)new_osf / (float)old_osf;
    for (int i = 0; i < s->ev_seg_count && i < (int)AS_EV_MAX_SEG; ++i) {
        float d = (float)s->ev_seg[i].dur * ratio + 0.5f;
        if (d < 1.0f) d = 1.0f;
        s->ev_seg[i].dur = (uint32_t)d;
    }
    if (s->beep_total > 0u) {
        float tot = (float)s->beep_total * ratio + 0.5f;
        float pos = (float)s->beep_pos * ratio + 0.5f;
        float atk = (float)s->beep_atk * ratio + 0.5f;
        float rel = (float)s->beep_rel * ratio + 0.5f;
        s->beep_total = (tot > 1.0f) ? (uint32_t)tot : 1u;
        s->beep_pos = (pos > 0.0f) ? (uint32_t)pos : 0u;
        if (s->beep_pos > s->beep_total) s->beep_pos = s->beep_total;
        s->beep_atk = (atk > 1.0f) ? (uint32_t)atk : 1u;
        s->beep_rel = (rel > 1.0f) ? (uint32_t)rel : 1u;
        if (s->beep_freq_hz > 0.0f) s->beep_inc = as_freq_to_inc_os(s->beep_freq_hz, new_osf);
    }
    for (uint32_t v = 0; v < AS_EV_VOICES; ++v) {
        float dl = (float)s->ev_voice[v].delay_left * ratio + 0.5f;
        float sp = (float)s->ev_voice[v].seg_pos * ratio + 0.5f;
        s->ev_voice[v].delay_left = (dl > 0.0f) ? (uint32_t)dl : 0u;
        s->ev_voice[v].seg_pos = (sp > 0.0f) ? (uint32_t)sp : 0u;
        if (s->ev_voice[v].freq_hz > 0.0f)
            s->ev_voice[v].inc = as_freq_to_inc_os(s->ev_voice[v].freq_hz, new_osf);
    }
}

void as__voice_design_decimators(as_state* s) {
    if (s == NULL) return;
    uint32_t osf = s->os_factor_cur;
    int identity = !(osf == 2u || osf == 4u || osf == 8u);
    memset(&s->decim_coef, 0, sizeof(s->decim_coef));
    if (identity) {
        for (uint32_t b = 0; b < AS_OS_BIQUADS; ++b) s->decim_coef.b0[b] = 1.0f;
    } else {
        float fs_os = (float)AS_FS * (float)osf;
        float w0 = MT_TWO_PI * AS_OS_DECIM_HZ / fs_os;
        float cw = mt_cos(w0);
        float sw = mt_sin(w0);
        for (uint32_t b = 0; b < AS_OS_BIQUADS; ++b) {
            float alpha = sw / (2.0f * AS_DECIM_Q[b]);
            float a0 = 1.0f + alpha;
            float inv = 1.0f / a0;
            s->decim_coef.b0[b] = (1.0f - cw) * 0.5f * inv;
            s->decim_coef.b1[b] = (1.0f - cw) * inv;
            s->decim_coef.b2[b] = s->decim_coef.b0[b];
            s->decim_coef.a1[b] = (-2.0f * cw) * inv;
            s->decim_coef.a2[b] = (1.0f - alpha) * inv;
        }
    }
    for (uint32_t c = 0; c < 2u; ++c) {
        as_decim_reset(&s->decim_motor[c]);
        as_decim_reset(&s->decim_prop[c]);
        as_decim_reset(&s->decim_event[c]);
    }
    as_decim_reset(&s->decim_impact);
    as_decim_reset(&s->decim_modal);
}

/* ------------------------------------------------------------------------- */
/* FC buzzer (as_trigger_beeper)                                              */
/* ------------------------------------------------------------------------- */

void as__voice_start_beep(as_state* s, float freq_hz, float duration_ms, float amp_scale) {
    if (s == NULL || (s->flags & AS_FLAG_DISABLE_BEEP) != 0u) return;
    if (!mt_is_finite(freq_hz) || !mt_is_finite(duration_ms)) return;
    uint32_t osf = s->os_factor_cur;
    if (!(osf == 1u || osf == 2u || osf == 4u || osf == 8u)) osf = 1u;
    float f = mt_clampf(freq_hz, 20.0f, 0.45f * (float)AS_FS);
    float d = mt_clampf(duration_ms, 10.0f, 2000.0f);
    float total_f = d * 48.0f * (float)osf + 0.5f;
    uint32_t total = (total_f > 0.0f) ? (uint32_t)total_f : 480u;
    if (total < 480u * osf) total = 480u * osf;
    if (total > 96000u * osf) total = 96000u * osf;
    uint32_t atk = total / 4u;
    uint32_t atk_cap = 192u * osf;
    if (atk > atk_cap) atk = atk_cap;
    if (atk < 1u) atk = 1u;
    uint32_t rel = total / 4u;
    uint32_t rel_cap = 384u * osf;
    if (rel > rel_cap) rel = rel_cap;
    if (rel < 1u) rel = 1u;

    float bs = (float)s->desc_cur.beep_strength;
    float scale = mt_clampf(bs / 40.0f, 0.0f, 2.0f);
    float amp = amp_scale * scale;
    if (!mt_is_finite(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 1.0f) amp = 1.0f;

    s->beep_freq_hz = f;
    s->beep_inc = as_freq_to_inc_os(f, osf);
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
    const as_drone_desc* d = &s->desc_cur;
    uint8_t fw = d->beep_firmware;

    /* Состояние disarm/auto-beacon обновляется всегда (в т.ч. FIRMWARE/DISABLE_BEEP). */
    if (type == AS_EVENT_ARM) {
        s->disarmed = 0;
        s->arm_target = 1.0f;
        s->beacon_timer_left = 0u;
    } else if (type == AS_EVENT_STARTUP) {
        s->disarmed = 1;
        s->arm_target = 0.0f;
        s->beacon_timer_left = 0u;
    } else if (type == AS_EVENT_DISARM) {
        s->disarmed = 1;
        s->arm_target = 0.0f;
        s->beacon_timer_left = 0u; /* T-006: маяк — только реальное событие ESC */
    } else if (type == AS_EVENT_BEACON) {
        if (d->beacon_enable == 0u) return;
    } else if (type >= AS_EVENT_BEEP_1 && type <= AS_EVENT_BEEP_5) {
        /* CMD_BEEP1..5: тон f1..f5 без изменения состояния arming. */
    } else if (type == AS_EVENT_SIGNAL_LOST || type == AS_EVENT_MOTOR_STALLED) {
        /* Реальные последовательности потери сигнала/застревания. */
    } else {
        return;
    }

    if ((s->flags & AS_FLAG_DISABLE_BEEP) != 0u) return;
    if (fw == AS_BEEP_FIRMWARE_NONE) return;
    /* T-261: при beep_source=FIRMWARE встроенные ESC-события не синтезируются. */
    if (d->beep_source == AS_BEEP_SOURCE_FIRMWARE) return;
    if (type == AS_EVENT_STARTUP && d->startup_beep_enable == 0u) return;

    uint32_t osf = s->os_factor_cur;
    if (!(osf == 1u || osf == 2u || osf == 4u || osf == 8u)) osf = 1u;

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
    } else if (type >= AS_EVENT_BEEP_1 && type <= AS_EVENT_BEEP_5) {
        float freq = 0.0f, dur = 0.0f;
        as_ev_tone_id(fw, type - AS_EVENT_BEEP_1 + 1u, &freq, &dur);
        as_ev_add_seg(s, &count, freq, dur);
        s->ev_is_beacon = 1;
    } else if (type == AS_EVENT_SIGNAL_LOST || type == AS_EVENT_MOTOR_STALLED) {
        static const uint32_t seq_sig[3] = {1u, 2u, 3u};
        static const uint32_t seq_stall[3] = {3u, 2u, 1u};
        const uint32_t* seq = (type == AS_EVENT_SIGNAL_LOST) ? seq_sig : seq_stall;
        for (int k = 0; k < 3; k++) {
            float freq = 0.0f, dur = 0.0f;
            as_ev_tone_id(fw, seq[k], &freq, &dur);
            as_ev_add_seg(s, &count, freq, dur);
            if (k < 2) as_ev_add_seg(s, &count, 0.0f, 30.0f);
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
        s->ev_voice[v].delay_left = v * AS_ESC_START_STEP * osf;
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

    uint32_t osf = s->os_factor_cur;
    if (!(osf == 1u || osf == 2u || osf == 4u || osf == 8u)) osf = 1u;
    float fs_os = (float)AS_FS * (float)osf;

    int disable_noise = (s->flags & AS_FLAG_DISABLE_NOISE) != 0u;
    int disable_wind = (s->flags & AS_FLAG_DISABLE_WIND) != 0u;
    int disable_whistle = (s->flags & AS_FLAG_DISABLE_WHISTLE) != 0u;
    int disable_modal = (s->flags & AS_FLAG_DISABLE_MODAL) != 0u;
    int noise_on = !disable_noise;
    int wind_on = !disable_wind && noise_on;
    int whistle_on = !disable_whistle && noise_on && !is_low;
    int prop_on = noise_on && !is_low;

    /* Firmware PCM / выключенные писки: встроенный ESC-голос молчит. */
    if (d->beep_source == AS_BEEP_SOURCE_FIRMWARE || (s->flags & AS_FLAG_DISABLE_BEEP) != 0u) {
        s->ev_active = 0;
        s->ev_seg_count = 0;
    }
    if ((s->flags & AS_FLAG_DISABLE_BEEP) != 0u) s->beep_active = 0;

    /* T-006: внутренний авто-маяк удалён — BEACON приходит реальным событием ESC
     * (CP_ESC_EV_BEACON от FSM Bluejay). Поле beacon_timer_left сохранено для
     * совместимости сброса состояния и всегда 0. */

    /* T-261: disarm-гейт непрерывных слоёв (плавное затухание к тишине). */
    {
        float alpha = 1.0f - mt_exp(-block_dur / AS_ARM_TAU_S);
        if (!(alpha > 0.0f) || alpha > 1.0f) alpha = 1.0f;
        s->arm_gate += (s->arm_target - s->arm_gate) * alpha;
        if (mt_fabsf(s->arm_gate - s->arm_target) < 1.0e-4f) s->arm_gate = s->arm_target;
        if (!mt_is_finite(s->arm_gate)) s->arm_gate = 0.0f;
        s->arm_gate = mt_clampf(s->arm_gate, 0.0f, 1.0f);
    }
    float g_arm = s->arm_gate;

    /* Коэффициенты шумовых фильтров: аэро-шум/prop-wash/whistle — линейные
     * под-слои, генерируются на базовой 48 кГц (алиасинга не создают; оптимизация
     * стоимости зафиксирована в handoff/perf); lp4k_a для bus^2 — на fs_os. */
    s->noise_hp_a = 1.0f / (1.0f + MT_TWO_PI * 150.0f / (float)AS_FS);
    s->noise_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 3200.0f / (float)AS_FS));
    s->noise_turb_a = 1.0f - mt_exp(-(MT_TWO_PI * 30.0f / (float)AS_FS));
    s->lp4k_a = 1.0f - mt_exp(-(MT_TWO_PI * 4000.0f / fs_os));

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
        float k = 1.0f / 0.9f;
        float a1 = 1.0f / (1.0f + g * (g + k));
        s->hump_a1 = a1;
        s->hump_a2 = g * a1;
        s->hump_a3 = g * s->hump_a2;
    } else {
        s->hump_a1 = s->hump_a2 = s->hump_a3 = 0.0f;
    }

    /* Моды рамы: Low 3, Medium/High 6; BPF на fs_os. */
    int mode_count = is_low ? 3 : (int)d->frame_mode_count;
    if (mode_count > (int)AS_FRAME_MODES_MAX) mode_count = (int)AS_FRAME_MODES_MAX;
    if (disable_modal) mode_count = 0;
    for (int m = 0; m < (int)AS_FRAME_MODES_MAX; ++m) {
        if (m < mode_count) {
            float f = d->frame_modes_hz[m];
            float q = d->frame_modes_q[m];
            if (!mt_is_finite(f) || f <= 0.0f || f >= fmax) f = 100.0f;
            if (!mt_is_finite(q) || q < 1.0f) q = 1.0f;
            float w0 = MT_TWO_PI * f / fs_os;
            float sw = mt_sin(w0);
            float cw = mt_cos(w0);
            float alpha = sw / (2.0f * q);
            float a0 = 1.0f + alpha;
            float b0 = alpha / a0;
            s->mode_b0[m] = b0;
            s->mode_a1[m] = (-2.0f * cw) / a0;
            s->mode_a2[m] = (1.0f - alpha) / a0;
            s->mode_gain[m] = d->frame_modes_gain[m];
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
            s->mode_imp_z1[m] = 0.0f;
            s->mode_imp_z2[m] = 0.0f;
        }
    }
    s->mode_active_count = mode_count;

    /* gyro_body: AM-модуляция motor-слоя и независимое возбуждение модов. */
    float gyro_mag = 0.0f;
    {
        float gx = mt_clampf(s->sm.gyro_body[0], -100.0f, 100.0f);
        float gy = mt_clampf(s->sm.gyro_body[1], -100.0f, 100.0f);
        float gz = mt_clampf(s->sm.gyro_body[2], -100.0f, 100.0f);
        gyro_mag = mt_sqrt(gx * gx + gy * gy + gz * gz);
        if (!mt_is_finite(gyro_mag)) gyro_mag = 0.0f;
        s->gyro_mod = 1.0f + 0.10f * mt_clampf(gyro_mag / 20.0f, 0.0f, 1.0f);
        s->gyro_term =
            0.01f * mt_clampf((gx + gy + gz) * (1.0f / 40.0f), -1.0f, 1.0f) * g_arm;
    }

    /* Ветер/порывы/фон (отдельный слой, 48 кГц, линейный шум). */
    float airspeed = mt_clampf(s->sm.airspeed_m_s, 0.0f, 80.0f);
    {
        float wg = mt_clampf(s->sm.wind_gain, 0.0f, 2.0f);
        float wc = (d->wind_gain_coeff > 0.0f) ? d->wind_gain_coeff : (1.0f / 900.0f);
        float v2 = airspeed * airspeed * wc;
        if (v2 > 1.0f) v2 = 1.0f;
        float g = wg * v2 * g_arm;
        if (!wind_on) g = 0.0f;
        s->wind_gain_cur = mt_is_finite(g) ? g : 0.0f;
        /* ambient гейтится движением: стоянка/static contact не даёт белого шума. */
        float motion = mt_clampf(airspeed / 3.0f, 0.0f, 1.0f);
        float amb = mt_clampf(s->sm.ambient, 0.0f, 1.0f) * 0.12f * motion * g_arm;
        s->wind_ambient_cur = (wind_on && mt_is_finite(amb)) ? amb : 0.0f;
        float min_hz = (d->wind_lp_hz_min > 0.0f) ? d->wind_lp_hz_min : 250.0f;
        float per_ms = (d->wind_lp_hz_per_ms > 0.0f) ? d->wind_lp_hz_per_ms : 16.0f;
        float fc = mt_clampf(min_hz + per_ms * airspeed, min_hz, 2500.0f);
        s->wind_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * fc / (float)AS_FS));
        s->gust_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 2.0f / (float)AS_FS));
        s->gust_inc[0] = as_freq_to_inc(0.11f);
        s->gust_inc[1] = as_freq_to_inc(0.23f);
    }

    /* Prop-wash / касание: коэффициенты на fs_os; контакт гейтится движением. */
    float pg = mt_clampf(d->prop_gain, 0.0f, 10.0f);
    float mg = mt_clampf(d->motor_gain, 0.0f, 10.0f);
    float prop_gate_base = pg * g_arm;
    float motor_gate_base = mg * g_arm;
    {
        s->pw_hp_a = 1.0f / (1.0f + MT_TWO_PI * 300.0f / (float)AS_FS);
        s->pw_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 2500.0f / (float)AS_FS));

        float ct = mt_clampf(s->sm.contact, 0.0f, 1.0f);
        float vn = mt_clampf(airspeed / 15.0f, 0.0f, 1.0f);
        float slide = mt_clampf(airspeed / 3.0f, 0.0f, 1.0f);
        float rot = mt_clampf(gyro_mag / 3.0f, 0.0f, 1.0f);
        float move = (slide > 0.65f * rot) ? slide : 0.65f * rot;
        if (move < 1.0e-5f) move = 0.0f;
        /* Контакт генерируется на fs_os: белый шум на повышенной частоте имеет
         * меньшую PSD — компенсируем sqrt(OSF) для сохранения уровня. */
        float os_sqrt = mt_sqrt((float)osf);
        float ctg = (noise_on && move > 0.0f)
                        ? (g_arm * ct * move * (0.15f + 0.25f * vn) * os_sqrt)
                        : 0.0f;
        s->ct_gain = mt_is_finite(ctg) ? ctg : 0.0f;
        s->ct_hp_a = 1.0f / (1.0f + MT_TWO_PI * 400.0f / fs_os);
        s->ct_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * 1600.0f / fs_os));
        s->ct_am_a = 1.0f - mt_exp(-(MT_TWO_PI * 60.0f / fs_os));
    }

    /* Impact: коэффициенты/частота тона на fs_os. */
    {
        float cf = (s->impact_surface == 2) ? 2200.0f : 600.0f;
        s->impact_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * cf / fs_os));
        s->impact_decay = mt_exp(-1.0f / (0.08f * fs_os));
        s->impact_noise_decay = mt_exp(-1.0f / (0.020f * fs_os));
        float ifreq = 70.0f + 45.0f * mt_clampf(s->impact_env, 0.0f, 1.0f);
        s->impact_inc = as_freq_to_inc_os(ifreq, osf);
    }

    /* Supersaw-банк: число голосов/весов и harmonics по профилю. */
    int saw_n = is_high ? 5 : 3;
    const float* saw_off = is_high ? AS_SAW_OFF5 : AS_SAW_OFF3;
    const float* saw_w = is_high ? AS_SAW_W5 : AS_SAW_W3;
    (void)AS_SAW_OFF7;
    (void)AS_SAW_W7;
    float saw_wsq = 0.0f;
    for (int v = 0; v < saw_n; ++v) saw_wsq += saw_w[v] * saw_w[v];
    float saw_wnorm = (saw_wsq > 1.0e-8f) ? (1.0f / mt_sqrt(saw_wsq)) : 1.0f;

    /* Роторы. */
    uint32_t n_active = 0u;
    float fbp_sum = 0.0f;
    float vtip_sum = 0.0f;
    float cmd_sum = 0.0f;
    float low_amp_sq = 0.0f;
    float gate_sum = 0.0f;
    float pw_sum = 0.0f;
    float ibat = mt_clampf(s->sm.ibat_a, 0.0f, 200.0f);
    float ibat_n = ibat / 60.0f;
    int saw_prof_max = is_low ? 1 : (is_high ? 4 : 3); /* K=4 / 8 / 12 */
    float hpf_idle_hz = is_low ? 120.0f : (is_high ? 210.0f : 180.0f);
    /* T-266: коэффициенты панорамы для idle-калибровки (4 ротора, синхронные
     * тоны складываются когерентно, шум — некогерентно). */
    float pan_l_sq_sum = 0.0f;
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        float p = mt_clampf(d->rotor_pos_frd[i][1] / 0.30f, -0.6f, 0.6f);
        float a = (p + 1.0f) * (MT_PI_F * 0.25f);
        float pl = mt_cos(a);
        pan_l_sq_sum += pl * pl;
    }

    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        as_rotor* r = &s->rotor[i];
        float arpm = s->sm.rpm[i];
        if (!mt_is_finite(arpm)) arpm = 0.0f;
        arpm = mt_clampf(mt_fabsf(arpm), 0.0f, 100000.0f);
        /* T-263: per-rotor RPM-гейт: smoothstep 3000..6500 об/мин; stale/0 => 0. */
        float gt = mt_clampf((arpm - AS_RPM_GATE_LO) / (AS_RPM_GATE_HI - AS_RPM_GATE_LO),
                             0.0f, 1.0f);
        float gate_target = gt * gt * (3.0f - 2.0f * gt);
        float cmd = mt_clampf(s->sm.cmd[i], 0.0f, 1.0f);
        float rpm_max = d->rpm_max[i];
        if (!(rpm_max > 0.0f)) rpm_max = 40000.0f;
        float norm = mt_clampf(arpm / rpm_max, 0.0f, 1.0f);
        /* T-264/T-266: armed idle — cmd в околозайдловой зоне и обороты около
         * 7.15% rpm_max. Ниже 0.85*idle idle_gain=0 (не гудит); 0/дизарм => 0. */
        int idle_zone = (cmd > 0.01f && cmd <= AS_IDLE_CMD_MAX && arpm > 0.0f) ? 1 : 0;
        float idle_it = 0.0f;
        if (idle_zone) {
            float idle_lo = AS_IDLE_RPM_FRAC * AS_IDLE_RAMP_LO;
            float idle_rpm = AS_IDLE_RPM_FRAC;
            idle_it = mt_clampf((norm - idle_lo) / (idle_rpm - idle_lo), 0.0f, 1.0f);
            idle_it = idle_it * idle_it * (3.0f - 2.0f * idle_it);
        }
        int base_active = (arpm > 500.0f || cmd > 0.01f) ? 1 : 0;
        float fm = arpm / 60.0f;
        float s_cmd = mt_sqrt(cmd);
        uint32_t blades = (uint32_t)d->blades[i];
        if (blades == 0u) blades = 3u;
        float v_tip = MT_PI_F * dia * fm;
        float mach = v_tip / 343.0f;
        /* T-266: яркость BPF-гармоник зависит от газа (низкий газ темнее,
         * высокий ярче) — не постоянный яркий хор. */
        float gas_bright = mt_clampf((cmd - AS_GAS_DARK_LO) / (AS_GAS_DARK_HI - AS_GAS_DARK_LO),
                                     0.0f, 1.0f);
        float bright = mt_clampf(0.65f + 0.35f * (pitch_ratio / 0.92f), 0.55f, 1.5f) *
                       (0.9f + 0.1f * mt_clampf(mach / 0.55f, 0.0f, 1.5f)) *
                       (0.85f + 0.15f * gas_bright);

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

        float load_mod = 1.0f + 0.16f * load_est + 0.06f * mt_clampf(mach / 0.55f, 0.0f, 1.5f);
        float base = 0.0f;
        if (base_active) {
            base = 0.28f * cmd * (0.3f + 0.7f * norm) + 0.02f * cmd;
            if (arpm > 500.0f) base += 0.02f;
        }

        float fbp = (float)blades * fm;
        float bw[AS_MAX_BPF_HARM];
        as_bpf_weights(blades, bright, bw);

        /* T-266: выбор band-limited saw-таблицы с учётом профиля и fmax
         * (гармоники таблицы не должны превышать 0.45*Fs). */
        int saw_sel = -1;
        if (fbp > 0.0f) {
            for (int t = saw_prof_max; t >= 0; --t) {
                if ((float)AS_SAW_K[t] * fbp < fmax) {
                    saw_sel = t;
                    break;
                }
            }
        }
        float saw_fc = fbp * (AS_SAW_LP_BASE + AS_SAW_LP_SPAN * gas_bright);
        saw_fc = mt_clampf(saw_fc, AS_SAW_LP_MIN_HZ, AS_SAW_LP_MAX_HZ);
        float saw_lp_a = 1.0f - mt_exp(-(MT_TWO_PI * saw_fc / fs_os));

        /* Широкополосный аэро-шум: амплитуда на единицу gate (без g_arm/gate). */
        float bb_u = 0.0f;
        if (base_active && noise_on) {
            float bb_weight;
            if (blades <= 2u) bb_weight = 0.80f;
            else if (blades == 3u) bb_weight = 1.00f;
            else if (blades == 4u) bb_weight = 1.20f;
            else bb_weight = mt_clampf(1.20f + 0.08f * (float)(blades - 4u), 1.20f, 1.60f);
            float cmd_noise = cmd * (0.5f + 0.5f * s_cmd);
            float mach_mod = 0.6f + 0.4f * mt_clampf(mach / 0.55f, 0.0f, 1.5f);
            float load_noise = 1.0f + 0.18f * mt_clampf(ibat_n, 0.0f, 2.0f) + 0.05f * load_est;
            bb_u = AS_BB_COEFF * bb_weight * cmd_noise * (0.3f + 0.7f * norm) * mach_mod *
                   load_noise * jmod * boost_mod * pg;
            if (!mt_is_finite(bb_u) || bb_u < 0.0f) bb_u = 0.0f;
        }

        /* T-266: калиброванный idle gain по спектральной мощности после HPF.
         * Оцениваем пост-HPF RMS роторной шины на единицу gate:
         *  - BPF-гармоники + центральный saw-голос когерентны (с фазой LP);
         *  - боковые saw-голоса — некогерентная мощность;
         *  - 4 синхронных ротора складываются когерентно (pan_sum), шум — нет;
         *  - моды рамы возбуждаются p_bus (4 ротора) и проходят HPF;
         *  - broadband шум — HP150+4xLP3200 (RMS 0.137 белого uniform) + HPF.
         * Масштабируем к AS_IDLE_TARGET_RMS: громкость равна на всех пресетах
         * (BPF 65..187 Гц) без переусиления баса на полёте (T-263 не меняется). */
        if (idle_zone && base_active && idle_it > 0.0f && pg > 0.0f) {
            float tone_u = pg * base * load_mod * boost_mod;
            float saw_u = tone_u * AS_SAW_MIX;
            int K = (saw_sel >= 0) ? AS_SAW_K[saw_sel] : 0;
            int harm_lim = bp_harm;
            if (K > harm_lim) harm_lim = K;
            if (harm_lim > 16) harm_lim = 16;
            float inv_sum = 0.0f;
            if (K > 0) {
                for (int h = 1; h <= K; ++h) inv_sum += 1.0f / ((float)h * (float)h);
            }
            int vc = saw_n / 2;
            float wc = saw_w[vc] * saw_wnorm;
            float side_frac = 1.0f - wc * wc;
            if (side_frac < 0.0f) side_frac = 0.0f;
            float power = 0.0f;
            for (int h = 1; h <= harm_lim; ++h) {
                float fh = fbp * (float)h;
                if (!(fh > 0.0f) || fh >= fmax) break;
                float hm = as_hpf_mag(fh, hpf_idle_hz);
                float bpf_amp = (h <= bp_harm && h <= (int)AS_MAX_BPF_HARM)
                                    ? (tone_u * bw[h - 1])
                                    : 0.0f;
                float saw_amp = 0.0f;
                float saw_lp = 0.0f;
                float saw_lpr = 0.0f;
                float side_pow_peak = 0.0f;
                if (K > 0 && saw_u > 0.0f && inv_sum > 0.0f && h <= K) {
                    saw_lpr = fh / saw_fc;
                    saw_lp = 1.0f / mt_sqrt(1.0f + saw_lpr * saw_lpr);
                    float coef = (1.0f / (float)h) / mt_sqrt(inv_sum);
                    saw_amp = saw_u * wc * coef;
                    side_pow_peak = saw_u * saw_u * side_frac * coef * coef * saw_lp * saw_lp;
                }
                float hr = 0.0f, hi = 0.0f;
                as_mode_transfer(s, mode_count, fh, fs_os, &hr, &hi);
                float mode_pow = hr * hr + hi * hi;
                float dir_r = 0.0f, dir_i = 0.0f;
                float bus_r = 0.0f, bus_i = 0.0f;
                for (uint32_t ri = 0; ri < AS_MOTORS; ++ri) {
                    float phb = as_phase_rad(ri * 7u + (uint32_t)h);
                    float cb = mt_cos(phb);
                    float sb = mt_sin(phb);
                    float br = bpf_amp * cb;
                    float bi = bpf_amp * sb;
                    if (saw_amp > 0.0f) {
                        uint32_t mult = (uint32_t)h * (ri * 17u + (uint32_t)vc + 5u);
                        float phs = as_phase_rad(mult);
                        float cs = mt_cos(phs);
                        float ss = mt_sin(phs);
                        /* H_lp(f)=1/(1+j f/fc): Re=lp^2, Im=-lp^2*(f/fc). */
                        float hlr = saw_lp * saw_lp;
                        float hli = -hlr * saw_lpr;
                        float sr = saw_amp * (cs * hlr - ss * hli);
                        float si = saw_amp * (cs * hli + ss * hlr);
                        br += sr;
                        bi += si;
                    }
                    float pl = s->rotor[ri].pan_l;
                    dir_r += br * pl;
                    dir_i += bi * pl;
                    bus_r += br;
                    bus_i += bi;
                }
                /* Моды добавляются в обе шины; учитываем когерентность с тоном. */
                float mr = bus_r * hr - bus_i * hi;
                float mi = bus_r * hi + bus_i * hr;
                float tot_r = dir_r + mr;
                float tot_i = dir_i + mi;
                float harm_p = 0.5f * (tot_r * tot_r + tot_i * tot_i);
                /* Боковые расстроенные голоса ортогональны во времени:
                 * мощность (pan + моды) без кросс-члена с тоном. */
                if (side_pow_peak > 0.0f) {
                    harm_p += 0.5f * side_pow_peak *
                              (pan_l_sq_sum + (float)AS_MOTORS * mode_pow);
                }
                power += harm_p * hm * hm;
            }
            float noise_power = 0.0f;
            if (bb_u > 0.0f) {
                float hn = as_hpf_mag(AS_IDLE_NOISE_HZ, hpf_idle_hz);
                float n = AS_IDLE_NOISE_RMS * bb_u * hn;
                noise_power = n * n * pan_l_sq_sum;
            }
            power += noise_power;
            float rms_u = (power > 0.0f) ? mt_sqrt(power) : 0.0f;
            if (rms_u > 1.0e-7f) {
                float idle_gate = (AS_IDLE_TARGET_RMS / rms_u) * idle_it;
                if (idle_gate > AS_IDLE_GAIN_MAX) idle_gate = AS_IDLE_GAIN_MAX;
                if (idle_gate > gate_target) gate_target = idle_gate;
            }
        }

        float gate_cur = r->rpm_gate;
        if ((s->flags & AS_FLAG_NO_SMOOTHING) != 0u) {
            gate_cur = gate_target;
        } else if (gate_target != gate_cur) {
            float tau = (gate_target > gate_cur) ? AS_RPM_GATE_TAU_ATT : AS_RPM_GATE_TAU_REL;
            float ga = 1.0f - mt_exp(-block_dur / tau);
            if (!(ga > 0.0f) || ga > 1.0f) ga = 1.0f;
            gate_cur += (gate_target - gate_cur) * ga;
            if (mt_fabsf(gate_cur - gate_target) < 1.0e-4f) gate_cur = gate_target;
        }
        if (!mt_is_finite(gate_cur)) gate_cur = gate_target;
        gate_cur = mt_clampf(gate_cur, 0.0f, AS_IDLE_GAIN_MAX);
        r->rpm_gate = gate_cur;
        float g_rpm = gate_cur;
        float prop_gate_i = prop_gate_base * g_rpm;
        float motor_gate_i = motor_gate_base * g_rpm;
        pw_sum += cmd * cmd * mt_sqrt(cmd) * g_rpm;
        float amp_prop = prop_gate_i * base * load_mod * boost_mod;
        if (!mt_is_finite(amp_prop) || amp_prop < 0.0f) amp_prop = 0.0f;
        r->tone_amp = amp_prop;
        r->saw_amp = amp_prop * AS_SAW_MIX;
        r->saw_tbl_idx = saw_sel;
        r->saw_lp_a = saw_lp_a;
        if (saw_sel < 0 || !base_active || amp_prop <= 0.0f) r->saw_lp = 0.0f;

        /* BPF-гармоники (prop-слой). */
        int nb = 0;
        if (base_active && amp_prop > 0.0f) {
            for (int k = 0; k < bp_harm && k < (int)AS_MAX_BPF_HARM; ++k) {
                float fk = fbp * (float)(k + 1);
                if (fk > 0.0f && fk < fmax) {
                    r->bp_inc[nb] = as_freq_to_inc_os(fk, osf);
                    r->bp_weight[nb] = bw[k];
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

        /* Supersaw-банк (prop-слой): band-limited saw-голоса вокруг f_bp. */
        int nsaw = 0;
        if (base_active && amp_prop > 0.0f && fbp > 0.0f && saw_sel >= 0) {
            for (int v = 0; v < saw_n && v < (int)AS_MAX_SAW_VOICES; ++v) {
                float fv = fbp * (1.0f + saw_off[v]);
                if (fv > 0.0f && fv < fmax) {
                    r->saw_inc[nsaw] = as_freq_to_inc_os(fv, osf);
                    r->saw_w[nsaw] = saw_w[v] * saw_wnorm;
                    nsaw++;
                }
            }
        }
        for (int v = nsaw; v < (int)AS_MAX_SAW_VOICES; ++v) {
            r->saw_inc[v] = 0u;
            r->saw_w[v] = 0.0f;
        }
        r->saw_count = nsaw;

        /* BLDC/ESC-партиалы (motor-слой; только motor_gain). */
        for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p) {
            r->e_inc[p] = 0u;
            r->e_amp[p] = 0.0f;
        }
        int motor_active = 0;
        if (base_active && motor_gate_i > 0.0f) {
            float c075 = s_cmd * mt_sqrt(s_cmd);
            float load_bldc = 1.0f + 0.15f * mt_clampf(load_est, 0.0f, 2.0f);
            float base_e = motor_gate_i * 0.075f * c075 * load_bldc;
            float fe = (float)d->pole_pairs[i] * fm;
            float gm = motor_gate_i;
            /* T-261 оптимизация: моторный слой — аддитивные синусы < 0.45*Fs;
             * алиасинга не создаёт, поэтому генерируется на базовой 48 кГц. */
            as_set_partial(r, 0u, fe, base_e, is_low, 1u);
            if (!is_low) as_set_partial(r, 1u, 2.0f * fe, base_e * 0.35f, is_low, 1u);
            if (is_high) as_set_partial(r, 2u, 3.0f * fe, base_e * 0.18f, is_low, 1u);
            if (!is_low)
                as_set_partial(r, 3u, 6.0f * fe, gm * 0.045f * c075 * load_bldc, is_low, 1u);
            if (!is_low) as_set_partial(r, 4u, 84.0f * fm, gm * 0.010f * s_cmd, is_low, 1u);
            if (is_high) as_set_partial(r, 5u, fm, base_e * 0.15f, is_low, 1u);

            uint32_t pwm_khz = d->pwm_khz[i];
            float fpwm = (float)pwm_khz * 1000.0f;
            float fe_safe = (fe > 200.0f) ? fe : 200.0f;
            int nn = (int)(fpwm / fe_safe + 0.5f);
            if (nn < 1) nn = 1;
            float fesc = mt_fabsf((float)nn * fe - fpwm);
            float w_pwm = (pwm_khz == 24u) ? 1.0f : ((pwm_khz == 48u) ? 0.6f : 0.3f);
            float amp_esc = d->esc_gain * w_pwm * cmd * cmd * gm * load_bldc;
            if (cmd <= 0.01f) amp_esc = 0.0f;
            if (amp_esc > 0.0f && fesc >= 60.0f && fesc < fmax &&
                !(is_low && fesc >= 10000.0f)) {
                r->e_inc[6] = as_freq_to_inc(fesc);
                r->e_amp[6] = amp_esc;
            }
            for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p) {
                if (r->e_amp[p] > 0.0f) motor_active = 1;
            }
        }

        /* Широкополосный аэро-шум (prop-слой): bb_u * g_arm * gate. */
        float bb = (base_active && noise_on && prop_gate_i > 0.0f)
                       ? (bb_u * g_arm * g_rpm)
                       : 0.0f;
        if (!mt_is_finite(bb) || bb < 0.0f) bb = 0.0f;
        r->noise_amp = bb;
        low_amp_sq += bb * bb;

        /* Панорама equal-power по rotor_pos_frd.y. */
        float pan = mt_clampf(d->rotor_pos_frd[i][1] / 0.30f, -0.6f, 0.6f);
        float ang = (pan + 1.0f) * (MT_PI_F * 0.25f);
        r->pan_l = mt_cos(ang);
        r->pan_r = mt_sin(ang);

        int prop_active = (amp_prop > 0.0f || r->saw_amp > 0.0f || bb > 0.0f) ? 1 : 0;
        r->motor_active = motor_active;
        r->prop_active = prop_active;
        r->active = (motor_active || prop_active) ? 1 : 0;

        if (base_active) {
            n_active++;
            gate_sum += g_rpm;
            fbp_sum += fbp;
            vtip_sum += v_tip;
            cmd_sum += cmd;
        }
    }

    /* T-263: prop-wash (BPF-шум) использует cmd-взвешенный RPM-гейт. */
    {
        float pwg = prop_on ? (0.05f * pw_sum * prop_gate_base) : 0.0f;
        s->pw_gain = mt_is_finite(pwg) ? pwg : 0.0f;
    }

    if (is_low && noise_on) {
        /* T-266: эквивалент некогерентной суммы 4 роторов Medium/High;
         * общий шум Low проходит тот же HP150 + 4-полюсный LP3200. */
        float amp = (low_amp_sq > 0.0f) ? mt_sqrt(low_amp_sq) : 0.0f;
        s->low_noise_amp = mt_is_finite(amp) ? amp : 0.0f;
    } else {
        s->low_noise_amp = 0.0f;
    }

    /* Свист (Medium/High, prop-слой, линейный шум — базовая 48 кГц). */
    if (whistle_on && n_active > 0u && prop_gate_base > 0.0f && gate_sum > 0.0f) {
        float inv_n = 1.0f / (float)n_active;
        float gate_mean = gate_sum * inv_n;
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
        float gain =
            prop_gate_base * gate_mean * d->whistle_gain * w * w * (0.5f + 0.5f * cmd_mean);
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
        if (s->rotor[i].active != 0) active_count++;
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
/* Пофреймовый рендер (OSF субсэмплов на базовый фрейм + дециматоры)          */
/* ------------------------------------------------------------------------- */

static float as_events_render_os(as_state* s, const float* tbl, int is_low, int is_high,
                                 int beep_on, float* out_l, float* out_r) {
    /* Возвращает 1, если событийный слой активен; ev_l/ev_r — приращение за OS-сэмпл. */
    float ev_l = 0.0f;
    float ev_r = 0.0f;
    int ev_harm = is_low ? 6 : (is_high ? 12 : 9);
    uint32_t osf = s->os_factor_cur;
    if (!(osf == 1u || osf == 2u || osf == 4u || osf == 8u)) osf = 1u;
    uint32_t atk = AS_EV_ATK * osf;
    uint32_t rel = AS_EV_REL * osf;

    if (s->ev_active != 0 && s->ev_seg_count > 0 && s->desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH &&
        (s->flags & AS_FLAG_DISABLE_BEEP) == 0u) {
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
                    s->ev_voice[v].inc = as_freq_to_inc_os(df, osf);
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
                float env = as_soft_gate(pos, dur, atk, rel);
                float smp = tone * env * s->ev_amp * s->ev_voice[v].gain;
                ev_l += smp * s->ev_voice[v].pan_l;
                ev_r += smp * s->ev_voice[v].pan_r;
                s->ev_voice[v].phase += s->ev_voice[v].inc;
            }
            s->ev_voice[v].seg_pos++;
        }
    }

    if (beep_on && s->beep_active && (s->flags & AS_FLAG_DISABLE_BEEP) == 0u) {
        float env = 1.0f;
        if (s->beep_pos < s->beep_atk) {
            env = (float)(s->beep_pos + 1u) / (float)s->beep_atk;
        }
        uint32_t rem = s->beep_total - s->beep_pos;
        if (rem <= s->beep_rel) {
            float rv = (float)rem / (float)s->beep_rel;
            if (rv < env) env = rv;
        }
        float tone = as_harm_tone(tbl, s->beep_phase, s->beep_freq_hz, ev_harm, s->ev_harm_off);
        float v = tone * s->beep_amp * env;
        ev_l += v;
        ev_r += v;
        s->beep_phase += s->beep_inc;
        s->beep_pos++;
        if (s->beep_pos >= s->beep_total) s->beep_active = 0;
    }

    *out_l = ev_l;
    *out_r = ev_r;
    return (ev_l != 0.0f || ev_r != 0.0f) ? 1.0f : 0.0f;
}

void as__voice_render_buses(as_state* s, float* rotor_l, float* rotor_r, float* event_l,
                            float* event_r, float* impact_l, float* impact_r, uint32_t n) {
    if (s == NULL || rotor_l == NULL || rotor_r == NULL || event_l == NULL || event_r == NULL ||
        impact_l == NULL || impact_r == NULL)
        return;
    const float* tbl = s->sine;
    int prof = (int)s->profile_cur;
    int is_low = (prof == (int)AS_PROFILE_LOW);
    int is_high = (prof == (int)AS_PROFILE_HIGH);
    int beep_on = (s->flags & AS_FLAG_DISABLE_BEEP) == 0u;
    int mode_count = s->mode_active_count;

    uint32_t osf = s->os_factor_cur;
    if (!(osf == 1u || osf == 2u || osf == 4u || osf == 8u)) osf = 1u;

    float mode_imp_local[AS_FRAME_MODES_MAX];
    for (uint32_t m = 0; m < AS_FRAME_MODES_MAX; ++m) {
        mode_imp_local[m] = s->mode_imp[m];
        s->mode_imp[m] = 0.0f;
    }

    int wind_active = (s->wind_gain_cur > 0.0f || s->wind_ambient_cur > 0.0f);
    int low_noise_active = (s->low_noise_amp > 0.0f);

    /* PCM-путь FIRMWARE: читаем кольцо на блок (SPSC: один производитель). */
    uint32_t pcm_head_b = 0u;
    uint32_t pcm_tail_b = 0u;
    uint32_t pcm_avail = 0u;
    int pcm_on = (s->desc_cur.beep_source == AS_BEEP_SOURCE_FIRMWARE) &&
                 ((s->flags & AS_FLAG_DISABLE_BEEP) == 0u);
    if (pcm_on) {
        pcm_head_b = as_atomic_load_u32(&s->pcm_head);
        pcm_tail_b = as_atomic_load_relaxed_u32(&s->pcm_tail);
        pcm_avail = pcm_head_b - pcm_tail_b;
        if (pcm_avail > n) pcm_avail = n;
    }
    float pcm_gain = mt_clampf((float)s->desc_cur.beep_strength / 40.0f, 0.0f, 2.0f);
    uint32_t pcm_taken = 0u;
    const uint32_t pcm_mask = AS_BEEP_PCM_RING_FRAMES - 1u;

    /* T-261: событийный слой/дециматор не считаем, когда он молчит и хвост затух. */
    as_decim_clear_tiny(&s->decim_event[0]);
    as_decim_clear_tiny(&s->decim_event[1]);
    int event_synth_active = (s->ev_active != 0 || s->beep_active ||
                              !as_decim_is_zero(&s->decim_event[0]) ||
                              !as_decim_is_zero(&s->decim_event[1]))
                                 ? 1
                                 : 0;

    for (uint32_t j = 0; j < n; ++j) {
        float out_p_l = 0.0f, out_p_r = 0.0f;
        float out_e_l = 0.0f, out_e_r = 0.0f;
        float out_i = 0.0f;
        float out_mod = 0.0f;
        float mot_l = 0.0f, mot_r = 0.0f;

        /* --- Моторный слой (base 48 кГц, аддитивные синусы <0.45*Fs, без алиасинга) --- */
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            as_rotor* ro = &s->rotor[i];
            if (ro->motor_active == 0) continue;
            float mv = 0.0f;
            for (uint32_t p = 0; p < AS_MAX_BLDC_PART; ++p) {
                if (ro->e_amp[p] != 0.0f) {
                    mv += ro->e_amp[p] * as_sine_lookup(tbl, ro->e_phase[p]);
                    ro->e_phase[p] += ro->e_inc[p];
                }
            }
            mv *= s->gyro_mod;
            mot_l += mv * ro->pan_l;
            mot_r += mv * ro->pan_r;
        }

        for (uint32_t os = 0; os < osf; ++os) {
            float p_l = 0.0f, p_r = 0.0f, p_bus = 0.0f;
            float im = 0.0f;
            float mod = 0.0f;

            /* --- Пропеллерный слой: BPF + supersaw --- */
            for (uint32_t i = 0; i < AS_MOTORS; ++i) {
                as_rotor* ro = &s->rotor[i];
                if (ro->prop_active == 0) continue;
                float pv = 0.0f;
                if (ro->tone_amp > 0.0f) {
                    float tone = 0.0f;
                    for (int k = 0; k < ro->bp_count; ++k) {
                        tone += ro->bp_weight[k] * as_sine_lookup(tbl, ro->bp_phase[k]);
                        ro->bp_phase[k] += ro->bp_inc[k];
                    }
                    pv += tone * ro->tone_amp;
                }
                if (ro->saw_amp > 0.0f && ro->saw_count > 0 && ro->saw_tbl_idx >= 0 &&
                    ro->saw_tbl_idx < (int)AS_SAW_TABLES) {
                    const float* saw_tbl = s->saw_tbl[ro->saw_tbl_idx];
                    float sw = 0.0f;
                    for (int v = 0; v < ro->saw_count; ++v) {
                        sw += ro->saw_w[v] * as_sine_lookup(saw_tbl, ro->saw_phase[v]);
                        ro->saw_phase[v] += ro->saw_inc[v];
                    }
                    ro->saw_lp += (sw - ro->saw_lp) * ro->saw_lp_a;
                    pv += ro->saw_lp * ro->saw_amp;
                }
                p_bus += pv;
                p_l += pv * ro->pan_l;
                p_r += pv * ro->pan_r;
            }

            /* --- моды рамы: роторное возбуждение (prop bus + nonlinear + gyro)
             * идёт в rotor-шину; impact-возбуждение mode_imp — в отдельный банк
             * и impact-шину (T-263: без rotor HPF/EQ). --- */
            s->bus_sq_lp += (p_bus * p_bus - s->bus_sq_lp) * s->lp4k_a;
            float m_in = p_bus + 0.25f * s->bus_sq_lp + s->gyro_term;
            if (mode_count > 0) {
                float mout = 0.0f;
                float mimp = 0.0f;
                const int imp_now = (j == 0u && os == 0u);
                for (int m = 0; m < mode_count; ++m) {
                    float x = m_in;
                    float y = s->mode_b0[m] * x + s->mode_z1[m];
                    s->mode_z1[m] = -s->mode_a1[m] * y + s->mode_z2[m];
                    s->mode_z2[m] = -s->mode_b0[m] * x - s->mode_a2[m] * y;
                    mout += y * s->mode_gain[m];

                    float xi = imp_now ? mode_imp_local[m] : 0.0f;
                    float yi = s->mode_b0[m] * xi + s->mode_imp_z1[m];
                    s->mode_imp_z1[m] = -s->mode_a1[m] * yi + s->mode_imp_z2[m];
                    s->mode_imp_z2[m] = -s->mode_b0[m] * xi - s->mode_a2[m] * yi;
                    mimp += yi * s->mode_gain[m];
                }
                mod = mout * AS_MODE_MIX;
                if (mimp != 0.0f) im += mimp * AS_MODE_MIX;
            }

            /* --- касание/скрейп (impact-шина, гейт по движению/arm) --- */
            if (s->ct_gain > 0.0f) {
                float white = as_white_from_u32(as_xorshift32(&s->ct_rng));
                float hp = s->ct_hp_a * (s->ct_hp_y + white - s->ct_hp_x);
                s->ct_hp_x = white;
                s->ct_hp_y = mt_flushf(hp);
                s->ct_lp += (hp - s->ct_lp) * s->ct_lp_a;
                s->ct_am += (white - s->ct_am) * s->ct_am_a;
                float am = 1.0f + 0.6f * s->ct_am;
                im += s->ct_lp * am * s->ct_gain * 1.5f;
            }

            /* --- удары: тон с падением частоты + шумовой импульс + декей --- */
            if (s->impact_env > 0.0f || s->impact_noise_env > 0.0f) {
                float white = as_white_from_u32(as_xorshift32(&s->impact_rng));
                s->impact_lp += (white - s->impact_lp) * s->impact_lp_a;
                if (s->impact_env > 0.0f) {
                    s->impact_phase += s->impact_inc;
                    float osc = as_sine_lookup(tbl, s->impact_phase);
                    im += s->impact_env * (0.45f * osc + 0.30f * s->impact_lp);
                    s->impact_env *= s->impact_decay;
                    if (s->impact_env < 1.0e-4f) s->impact_env = 0.0f;
                }
                if (s->impact_noise_env > 0.0f) {
                    im += s->impact_noise_env * 0.9f * s->impact_lp;
                    s->impact_noise_env *= s->impact_noise_decay;
                    if (s->impact_noise_env < 1.0e-4f) s->impact_noise_env = 0.0f;
                }
            }

            /* --- событийный голос ESC/FC buzzer (event-шина, OS) --- */
            float evl = 0.0f, evr = 0.0f;
            if (event_synth_active) {
                (void)as_events_render_os(s, tbl, is_low, is_high, beep_on, &evl, &evr);
            }

            /* --- anti-alias дециматоры слоёв (Fs*OSF -> Fs) --- */
            out_p_l = as_decim_step(&s->decim_prop[0], &s->decim_coef, p_l);
            out_p_r = as_decim_step(&s->decim_prop[1], &s->decim_coef, p_r);
            if (event_synth_active) {
                out_e_l = as_decim_step(&s->decim_event[0], &s->decim_coef, evl);
                out_e_r = as_decim_step(&s->decim_event[1], &s->decim_coef, evr);
            } else {
                out_e_l = 0.0f;
                out_e_r = 0.0f;
            }
            out_i = as_decim_step(&s->decim_impact, &s->decim_coef, im);
            out_mod = as_decim_step(&s->decim_modal, &s->decim_coef, mod);
        }

        /* --- линейные шумовые под-слои prop-слоя (базовая 48 кГц, без алиасинга;
         * оптимизация стоимости: PSD/уровень совпадают с 48 кГц-генерацией) --- */
        float extra_l = 0.0f, extra_r = 0.0f;
        if (!is_low) {
            for (uint32_t i = 0; i < AS_MOTORS; ++i) {
                as_rotor* ro = &s->rotor[i];
                if (ro->noise_amp <= 0.0f) continue;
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
                    float v2 =
                        ro->n_hump_ic2 + s->hump_a2 * ro->n_hump_ic1 + s->hump_a3 * v3;
                    ro->n_hump_ic1 = 2.0f * v1 - ro->n_hump_ic1;
                    ro->n_hump_ic2 = 2.0f * v2 - ro->n_hump_ic2;
                    nz = nz * 0.75f + v1 * 0.45f;
                }
                ro->n_turb += (white - ro->n_turb) * s->noise_turb_a;
                float v = nz * ro->noise_amp * (1.0f + 0.15f * ro->n_turb);
                extra_l += v * ro->pan_l;
                extra_r += v * ro->pan_r;
            }
        } else if (low_noise_active) {
            float white = as_white_from_u32(as_xorshift32(&s->low_rng));
            float hp = s->noise_hp_a * (s->low_hp_y + white - s->low_hp_x);
            s->low_hp_x = white;
            s->low_hp_y = mt_flushf(hp);
            s->low_lp1 += (hp - s->low_lp1) * s->noise_lp_a;
            s->low_lp2 += (s->low_lp1 - s->low_lp2) * s->noise_lp_a;
            s->low_lp3 += (s->low_lp2 - s->low_lp3) * s->noise_lp_a;
            s->low_lp4 += (s->low_lp3 - s->low_lp4) * s->noise_lp_a;
            float nz = s->low_lp4 * s->low_noise_amp;
            extra_l += nz * 0.70710678f;
            extra_r += nz * 0.70710678f;
        }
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
            extra_l += v;
            extra_r += v;
        }
        if (s->wh_gain > 0.0f) {
            float white = as_white_from_u32(as_xorshift32(&s->wh_rng));
            float v3 = white - s->wh_ic2;
            float v1 = s->wh_a1 * s->wh_ic1 + s->wh_a2 * v3;
            float v2 = s->wh_ic2 + s->wh_a2 * s->wh_ic1 + s->wh_a3 * v3;
            s->wh_ic1 = 2.0f * v1 - s->wh_ic1;
            s->wh_ic2 = 2.0f * v2 - s->wh_ic2;
            float v = v1 * s->wh_gain * 2.0f;
            extra_l += v;
            extra_r += v;
        }

        /* --- ветер/ambient (отдельный слой, 48 кГц) --- */
        float wl = 0.0f, wr = 0.0f;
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
                wl += v * 0.70710678f;
                wr += v * 0.70710678f;
            } else {
                for (uint32_t ch = 0; ch < 2u; ++ch) {
                    float white = as_white_from_u32(as_xorshift32(&s->wind_rng[ch]));
                    s->wind_z1[ch] += (white - s->wind_z1[ch]) * s->wind_lp_a;
                    s->wind_z2[ch] += (s->wind_z1[ch] - s->wind_z2[ch]) * s->wind_lp_a;
                    float v = s->wind_z2[ch] * gain * 0.9f;
                    if (ch == 0u) wl += v;
                    else wr += v;
                }
            }
        }

        float bus_l = mot_l + out_p_l + extra_l + out_mod + wl;
        float bus_r = mot_r + out_p_r + extra_r + out_mod + wr;

        /* PCM прошивки (моно 48 кГц) в event-шину с gain clamp(beep_strength/40,0..2). */
        float ev_l = out_e_l;
        float ev_r = out_e_r;
        if (pcm_on && pcm_taken < pcm_avail) {
            uint32_t slot = (pcm_tail_b + pcm_taken) & pcm_mask;
            float pcm = s->pcm_buf[slot] * pcm_gain;
            ev_l += pcm;
            ev_r += pcm;
            pcm_taken++;
        }

        /* --- respawn fade-in (базовые сэмплы) --- */
        if (s->respawn_left > 0u) {
            s->respawn_gain += s->respawn_step;
            if (s->respawn_gain > 1.0f) s->respawn_gain = 1.0f;
            s->respawn_left--;
        }
        float fade = s->respawn_gain;
        if (!mt_is_finite(fade)) fade = 1.0f;
        rotor_l[j] = bus_l * fade;
        rotor_r[j] = bus_r * fade;
        event_l[j] = ev_l * fade;
        event_r[j] = ev_r * fade;
        impact_l[j] = out_i * fade;
        impact_r[j] = out_i * fade;
    }

    if (pcm_on && pcm_taken > 0u) {
        as_atomic_store_u32(&s->pcm_tail, pcm_tail_b + pcm_taken);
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

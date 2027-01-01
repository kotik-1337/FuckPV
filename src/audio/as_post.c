/* as_post.c — постобработка audio_synth (T-257, ADR-048 §4, RESEARCH-16 §8.1).
 *
 * Лёгкая детерминированная цепочка для шины роторов:
 *   HPF 25 Гц (RBJ biquad) -> low shelf +2 дБ @120 Гц -> peaking +1.5 дБ @1.2 кГц
 *   -> high shelf -3 дБ @6 кГц -> tanh-сатурация drive 1.15 -> linked-компрессор
 *   (-18 dBFS, 2:1, 5/80 мс) -> sidechain ducking роторов (Medium/High)
 *   -> примешивание шин событий/ударов (после компрессора, с приоритетом)
 *   -> DC-block -> soft limiter (tanh, ceiling профиля) -> мастер-громкость
 *   (сглаживание) -> финальный clamp к as_config.limiter_ceiling.
 * DC-block выполнен до soft limiter: однополюсный HPF после лимитера даёт до ~2x
 * перерегулирования на резких перепадах и нарушал бы гарантию математического ceiling.
 *
 * Профили Low/Medium/High: см. as_post_profile_params_get().
 * AS_FLAG_DISABLE_POSTFX обходит всю цепочку (только мастер и финальный clamp ceiling).
 * Все коэффициенты/огибающие обновляются на границе блока (mt_exp/mt_sincos/mt_sqrt);
 * пофреймовая обработка — только float32-арифметика, без libm/аллокаций/блокировок.
 */
#include "audio_internal.h"

#include <string.h>

/* ------------------------------------------------------------------------- */
/* Константы                                                                 */
/* ------------------------------------------------------------------------- */
#define AS_POST_PI 3.141592653589793f
#define AS_POST_LN10 2.302585092994046f
#define AS_POST_LN10_DIV20 0.1151292546497023f
#define AS_POST_LN10_DIV40 0.05756462732485115f
#define AS_POST_DB_PER_OCT 6.020599913279624f
#define AS_POST_INV_DB_PER_OCT 0.1660964047443681f
#define AS_POST_LOG2_THRESH (-18.0f * AS_POST_INV_DB_PER_OCT) /* -2.9897351 */
#define AS_POST_CEILING_MINUS_1DB 0.89125094f /* 10^(-1.0/20) */
#define AS_POST_CEILING_MINUS_08DB 0.91201084f /* 10^(-0.8/20) */

/* ------------------------------------------------------------------------- */
/* Профили постобработки                                                     */
/* ------------------------------------------------------------------------- */
void as_post_profile_params_get(uint8_t profile, as_post_profile_params* out) {
    if (out == NULL) return;
    as_post_profile_params p;
    memset(&p, 0, sizeof(p));
    switch (profile) {
    case (uint8_t)AS_PROFILE_LOW:
        /* Low (WASM/слабый CPU): HPF + high shelf -2 дБ @6 кГц + tanh limiter;
         * без компрессора/сатурации/sidechain. */
        p.low_shelf_db = 0.0f;
        p.peak_db = 0.0f;
        p.high_shelf_db = -2.0f;
        p.sat_drive = 1.0f;
        p.sat_amount = 0.0f;
        p.comp_ratio = 1.0f;
        p.comp_attack_ms = 5.0f;
        p.comp_release_ms = 80.0f;
        p.duck_db = 0.0f;
        p.duck_hold_ms = 0.0f;
        p.ceiling = AS_POST_CEILING_MINUS_1DB;
        break;
    case (uint8_t)AS_PROFILE_HIGH:
        /* High: расширенные параметры — 2.5:1, 4/100 мс, -0.8 dBFS, sidechain -6 дБ/100 мс,
         * сатурация drive 1.2. */
        p.low_shelf_db = 2.0f;
        p.peak_db = 1.5f;
        p.high_shelf_db = -3.0f;
        p.sat_drive = 1.2f;
        p.sat_amount = 1.0f;
        p.comp_ratio = 2.5f;
        p.comp_attack_ms = 4.0f;
        p.comp_release_ms = 100.0f;
        p.duck_db = 6.0f;
        p.duck_hold_ms = 100.0f;
        p.ceiling = AS_POST_CEILING_MINUS_08DB;
        break;
    case (uint8_t)AS_PROFILE_MEDIUM:
    default:
        /* Medium (desktop default): полная цепочка §8.1. */
        p.low_shelf_db = 2.0f;
        p.peak_db = 1.5f;
        p.high_shelf_db = -3.0f;
        p.sat_drive = 1.15f;
        p.sat_amount = 1.0f;
        p.comp_ratio = 2.0f;
        p.comp_attack_ms = 5.0f;
        p.comp_release_ms = 80.0f;
        p.duck_db = 3.0f;
        p.duck_hold_ms = 80.0f;
        p.ceiling = AS_POST_CEILING_MINUS_1DB;
        break;
    }
    *out = p;
}

/* ------------------------------------------------------------------------- */
/* Расчётные функции (граница блока): RBJ biquad + tanh + кривая компрессора  */
/* ------------------------------------------------------------------------- */
static void as__bq_norm(as_post_bq_coef* c, float b0, float b1, float b2, float a0,
                        float a1, float a2) {
    float inv = 1.0f / a0;
    c->b0 = b0 * inv;
    c->b1 = b1 * inv;
    c->b2 = b2 * inv;
    c->a1 = a1 * inv;
    c->a2 = a2 * inv;
}

void as_post_design_hpf(as_post_bq_coef* c, float f_hz, float q, float fs) {
    if (c == NULL) return;
    float w0 = (2.0f * AS_POST_PI) * f_hz / fs;
    float cw;
    float sw = mt_sincos(w0, &cw);
    float alpha = sw / (2.0f * q);
    float b0 = (1.0f + cw) * 0.5f;
    float b1 = -(1.0f + cw);
    float b2 = (1.0f + cw) * 0.5f;
    float a0 = 1.0f + alpha;
    float a1 = -2.0f * cw;
    float a2 = 1.0f - alpha;
    as__bq_norm(c, b0, b1, b2, a0, a1, a2);
}

void as_post_design_lowshelf(as_post_bq_coef* c, float f_hz, float db, float q, float fs) {
    if (c == NULL) return;
    float A = mt_exp(db * AS_POST_LN10_DIV40);
    float sqrtA = mt_sqrt(A);
    float w0 = (2.0f * AS_POST_PI) * f_hz / fs;
    float cw;
    float sw = mt_sincos(w0, &cw);
    float alpha = sw / (2.0f * q);
    float b0 = A * ((A + 1.0f) - (A - 1.0f) * cw + 2.0f * sqrtA * alpha);
    float b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cw);
    float b2 = A * ((A + 1.0f) - (A - 1.0f) * cw - 2.0f * sqrtA * alpha);
    float a0 = (A + 1.0f) + (A - 1.0f) * cw + 2.0f * sqrtA * alpha;
    float a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cw);
    float a2 = (A + 1.0f) + (A - 1.0f) * cw - 2.0f * sqrtA * alpha;
    as__bq_norm(c, b0, b1, b2, a0, a1, a2);
}

void as_post_design_highshelf(as_post_bq_coef* c, float f_hz, float db, float q, float fs) {
    if (c == NULL) return;
    float A = mt_exp(db * AS_POST_LN10_DIV40);
    float sqrtA = mt_sqrt(A);
    float w0 = (2.0f * AS_POST_PI) * f_hz / fs;
    float cw;
    float sw = mt_sincos(w0, &cw);
    float alpha = sw / (2.0f * q);
    float b0 = A * ((A + 1.0f) + (A - 1.0f) * cw + 2.0f * sqrtA * alpha);
    float b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cw);
    float b2 = A * ((A + 1.0f) + (A - 1.0f) * cw - 2.0f * sqrtA * alpha);
    float a0 = (A + 1.0f) - (A - 1.0f) * cw + 2.0f * sqrtA * alpha;
    float a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cw);
    float a2 = (A + 1.0f) - (A - 1.0f) * cw - 2.0f * sqrtA * alpha;
    as__bq_norm(c, b0, b1, b2, a0, a1, a2);
}

void as_post_design_peak(as_post_bq_coef* c, float f_hz, float db, float q, float fs) {
    if (c == NULL) return;
    float A = mt_exp(db * AS_POST_LN10_DIV40);
    float w0 = (2.0f * AS_POST_PI) * f_hz / fs;
    float cw;
    float sw = mt_sincos(w0, &cw);
    float alpha = sw / (2.0f * q);
    float b0 = 1.0f + alpha * A;
    float b1 = -2.0f * cw;
    float b2 = 1.0f - alpha * A;
    float a0 = 1.0f + alpha / A;
    float a1 = -2.0f * cw;
    float a2 = 1.0f - alpha / A;
    as__bq_norm(c, b0, b1, b2, a0, a1, a2);
}

float as_post_biquad_mag(const as_post_bq_coef* c, float f_hz, float fs) {
    if (c == NULL) return 0.0f;
    float w = (2.0f * AS_POST_PI) * f_hz / fs;
    float cw = mt_cos(w);
    float sw = mt_sin(w);
    float c2 = cw * cw - sw * sw;
    float s2 = 2.0f * sw * cw;
    /* z^-1 = cw - j sw, z^-2 = c2 - j s2 */
    float nr = c->b0 + c->b1 * cw + c->b2 * c2;
    float ni = -(c->b1 * sw + c->b2 * s2);
    float dr = 1.0f + c->a1 * cw + c->a2 * c2;
    float di = -(c->a1 * sw + c->a2 * s2);
    float num = mt_sqrt(nr * nr + ni * ni);
    float den = mt_sqrt(dr * dr + di * di);
    if (!(den > 0.0f)) return 0.0f;
    return num / den;
}

float as_post_tanh_fast(float x) {
    if (!mt_is_finite(x)) {
        if (x > 0.0f) return 1.0f;
        if (x < 0.0f) return -1.0f;
        return 0.0f;
    }
    /* Padé [7/6] для tanh(x), аргумент клампится к [-4,4] (|tanh(4)|=0.999329);
     * только float32-арифметика и деление, без libm. */
    float xc = mt_clampf(x, -4.0f, 4.0f);
    float x2 = xc * xc;
    float num = xc * (135135.0f + x2 * (17325.0f + x2 * (378.0f + x2)));
    float den = 135135.0f + x2 * (62370.0f + x2 * (3150.0f + 28.0f * x2));
    float y = num / den;
    return mt_clampf(y, -1.0f, 1.0f);
}

static float as__log2_fast(float x) {
    /* x > 0 конечен: разложение по мантиссе, ln(m) через y=(m-1)/(m+1), y in [0,1/3). */
    uint32_t bits = as_f32_bits(x);
    int e = (int)((bits >> 23) & 0xFFu) - 127;
    uint32_t mb = (bits & 0x007FFFFFu) | 0x3F800000u;
    float m = as_bits_f32(mb);
    float y = (m - 1.0f) / (m + 1.0f);
    float y2 = y * y;
    float ln = 2.0f * y *
               (1.0f + y2 * (0.333333343f +
                             y2 * (0.200000003f +
                                   y2 * (0.142857149f + y2 * 0.111111112f))));
    return (float)e + ln * 1.442695041f;
}

static float as__exp2_fast(float x) {
    /* 2^x для x <= ~60; целая часть через усечение с поправкой к floor (без libm). */
    if (!(x > -60.0f)) return 0.0f;
    if (x > 60.0f) x = 60.0f;
    int ei = (int)x;
    if ((float)ei > x) ei -= 1;
    float f = x - (float)ei; /* [0,1) */
    float p = 1.0f + f * (0.693147181f +
                          f * (0.240226507f +
                               f * (0.0555041087f +
                                    f * (0.00961812911f +
                                         f * (0.00133335581f + f * 0.000154035304f)))));
    int ex = ei + 127;
    if (ex <= 0) return 0.0f;
    if (ex >= 255) return 3.402823466e38f;
    float scale = as_bits_f32((uint32_t)ex << 23);
    return p * scale;
}

static float as__comp_gain_ratio(float ratio, float env) {
    if (!(ratio > 1.0001f)) return 1.0f;
    if (!mt_is_finite(env)) return 0.001f;
    if (!(env > AS_POST_COMP_THRESH_LIN)) return 1.0f;
    float l2 = as__log2_fast(env) - AS_POST_LOG2_THRESH;
    if (!(l2 > 0.0f)) return 1.0f;
    float over_db = l2 * AS_POST_DB_PER_OCT;
    float slope = 1.0f - 1.0f / ratio;
    float gr_db = over_db * slope;
    float g = as__exp2_fast(-gr_db * AS_POST_INV_DB_PER_OCT);
    return mt_clampf(g, 0.001f, 1.0f);
}

float as_post_comp_gain_for_env(const as_post_state* p, float env) {
    if (p == NULL) return 1.0f;
    return as__comp_gain_ratio(p->comp_ratio, env);
}

/* ------------------------------------------------------------------------- */
/* Сброс состояния                                                            */
/* ------------------------------------------------------------------------- */
void as__post_reset(as_state* s) {
    if (s == NULL) return;
    memset(&s->post, 0, sizeof(s->post));
    s->post.duck_gain = 1.0f;
    s->post.duck_target = 1.0f;
    s->post.last_duck_gain = 1.0f;
    s->post.last_comp_gain = 1.0f;
    s->post.master_start = 1.0f;
    s->post.master_end = 1.0f;
    s->post.master_applied = 1.0f;
    s->post.last_master_gain = 1.0f;
    s->post.lim_ceiling = AS_POST_CEILING_MINUS_1DB;
    s->post.lim_effective = AS_POST_CEILING_MINUS_1DB;
    s->peak_abs_local = 0.0f;
}

/* ------------------------------------------------------------------------- */
/* Подготовка блока: сглаживание параметров профиля, коэффициенты, ramp      */
/* ------------------------------------------------------------------------- */
static float as__bq_run(const as_post_bq_coef* c, as_post_bq_state* st, float x) {
    float y = c->b0 * x + st->z1;
    float z1 = c->b1 * x - c->a1 * y + st->z2;
    float z2 = c->b2 * x - c->a2 * y;
    st->z1 = mt_flushf(z1);
    st->z2 = mt_flushf(z2);
    return mt_flushf(y);
}

/* Soft limiter (Паде-tanh): ниже 0.75*ceiling — линейно, выше — плавно к ceiling,
 * результат математически <= ceiling. */
static float as__soft_limit(float x, float ceiling, int* limited) {
    float ax = mt_fabsf(x);
    float t = 0.75f * ceiling;
    if (ax <= t) return x;
    *limited = 1;
    float span = ceiling - t;
    if (!(span > 0.0f)) span = 1.0e-6f;
    float u = (ax - t) / span;
    if (u > 1.0f) u = 1.0f;
    float u2 = u * u;
    float shape = u * (27.0f + u2) / (27.0f + 9.0f * u2);
    float y = t + span * shape;
    if (y > ceiling) y = ceiling;
    return (x < 0.0f) ? -y : y;
}

static float as__smooth_param(float cur, float target, float alpha) {
    float v = cur + (target - cur) * alpha;
    if (mt_fabsf(v - target) < 1.0e-4f) v = target;
    return v;
}

static void as__post_prepare_block(as_state* s, uint32_t n) {
    as_post_state* p = &s->post;
    as_post_profile_params tgt;
    uint32_t prof = (uint32_t)s->profile_cur;
    if (prof > (uint32_t)AS_PROFILE_HIGH) prof = (uint32_t)AS_PROFILE_HIGH;
    as_post_profile_params_get((uint8_t)prof, &tgt);

    const int first = !p->params_ready;
    const float old_sat_drive = p->sat_drive;
    const float old_sat_amount = p->sat_amount;
    const float old_comp_ratio = p->comp_ratio;
    const float old_lim_eff = p->lim_effective;

    int snap = first || ((s->flags & AS_FLAG_NO_SMOOTHING) != 0u);
    float alpha = 1.0f;
    if (!snap) {
        /* Сглаживание параметров профиля на блоке: tau = 15 мс (10..30 мс). */
        float block_s = (float)n * (1.0f / (float)AS_FS);
        alpha = 1.0f - mt_exp(-block_s / 0.015f);
    }
    p->low_shelf_db = as__smooth_param(p->low_shelf_db, tgt.low_shelf_db, alpha);
    p->peak_db = as__smooth_param(p->peak_db, tgt.peak_db, alpha);
    p->high_shelf_db = as__smooth_param(p->high_shelf_db, tgt.high_shelf_db, alpha);
    p->sat_drive = as__smooth_param(p->sat_drive, tgt.sat_drive, alpha);
    p->sat_amount = as__smooth_param(p->sat_amount, tgt.sat_amount, alpha);
    p->comp_ratio = as__smooth_param(p->comp_ratio, tgt.comp_ratio, alpha);
    p->comp_attack_ms = as__smooth_param(p->comp_attack_ms, tgt.comp_attack_ms, alpha);
    p->comp_release_ms = as__smooth_param(p->comp_release_ms, tgt.comp_release_ms, alpha);
    p->duck_db = as__smooth_param(p->duck_db, tgt.duck_db, alpha);
    p->duck_hold_ms = as__smooth_param(p->duck_hold_ms, tgt.duck_hold_ms, alpha);
    p->profile_ceiling = as__smooth_param(p->profile_ceiling, tgt.ceiling, alpha);
    p->params_ready = 1;

    /* Коэффициенты биквадов пересчитываются только при изменении полочных/пиковых dB. */
    if (!p->hpf_ready || p->c_low_db != p->low_shelf_db || p->c_peak_db != p->peak_db ||
        p->c_high_db != p->high_shelf_db) {
        as_post_bq_coef old_coef[AS_POST_BANDS];
        int had_coef = p->hpf_ready;
        if (had_coef) memcpy(old_coef, p->coef, sizeof(old_coef));
        as_post_design_hpf(&p->coef[AS_POST_HPF], AS_POST_HPF_HZ, AS_POST_Q_BUTTER,
                           (float)AS_FS);
        as_post_design_lowshelf(&p->coef[AS_POST_LOWSHELF], AS_POST_LOW_SHELF_HZ,
                                p->low_shelf_db, AS_POST_Q_BUTTER, (float)AS_FS);
        as_post_design_peak(&p->coef[AS_POST_PEAK], AS_POST_PEAK_HZ, p->peak_db,
                            AS_POST_PEAK_Q, (float)AS_FS);
        as_post_design_highshelf(&p->coef[AS_POST_HIGHSHELF], AS_POST_HIGH_SHELF_HZ,
                                 p->high_shelf_db, AS_POST_Q_BUTTER, (float)AS_FS);
        if (had_coef) {
            memcpy(p->coef_prev, old_coef, sizeof(old_coef));
            p->coef_transition = 1;
        } else {
            memcpy(p->coef_prev, p->coef, sizeof(old_coef));
            p->coef_transition = 0;
        }
        p->c_low_db = p->low_shelf_db;
        p->c_peak_db = p->peak_db;
        p->c_high_db = p->high_shelf_db;
        p->hpf_ready = 1;
    } else {
        p->coef_transition = 0;
    }

    /* Коэффициенты атаки/релиза компрессора (на отсчёт). */
    float atk_s = mt_clampf(p->comp_attack_ms * 0.001f, 0.0005f, 1.0f);
    float rel_s = mt_clampf(p->comp_release_ms * 0.001f, 0.002f, 2.0f);
    p->comp_atk_coef = 1.0f - mt_exp(-1.0f / (atk_s * (float)AS_FS));
    p->comp_rel_coef = 1.0f - mt_exp(-1.0f / (rel_s * (float)AS_FS));

    /* Sidechain ducking. */
    if (p->duck_db <= 0.0001f) {
        p->duck_target = 1.0f;
    } else {
        p->duck_target = mt_exp(-p->duck_db * AS_POST_LN10_DIV20);
        if (p->duck_target > 0.9999f) p->duck_target = 1.0f;
        if (p->duck_target < 0.01f) p->duck_target = 0.01f;
    }
    float hold_ms = mt_clampf(p->duck_hold_ms, 0.0f, 1000.0f);
    p->duck_hold_samples = (uint32_t)(hold_ms * 48.0f + 0.5f);
    p->sc_atk_coef = 1.0f - mt_exp(-1.0f / (0.003f * (float)AS_FS));
    p->sc_rel_coef = 1.0f - mt_exp(-1.0f / (0.015f * (float)AS_FS));

    /* Лимитер: потолок профиля, но не выше as_config.limiter_ceiling. */
    p->lim_ceiling = mt_clampf(p->profile_ceiling, 0.1f, 1.0f);
    float cfg_ceil = mt_clampf(s->limiter_ceiling, 0.1f, 1.0f);
    p->lim_effective = (cfg_ceil < p->lim_ceiling) ? cfg_ceil : p->lim_ceiling;
    if (!(p->lim_effective > 0.0f)) p->lim_effective = 0.1f;

    /* Предыдущие значения для по-отсчётной интерполяции внутри блока (anti-zipper). */
    p->prev_sat_drive = first ? p->sat_drive : old_sat_drive;
    p->prev_sat_amount = first ? p->sat_amount : old_sat_amount;
    p->prev_comp_ratio = first ? p->comp_ratio : old_comp_ratio;
    p->prev_lim_effective = first ? p->lim_effective : old_lim_eff;

    /* Мастер-громкость: линейный ramp внутри блока к сглаженному out_gain_cur. */
    float end_gain = s->out_gain_cur;
    if (!mt_is_finite(end_gain)) end_gain = 0.0f;
    end_gain = mt_clampf(end_gain, 0.0f, 1.5f);
    if (!p->master_synced) {
        p->master_start = end_gain;
        p->master_applied = end_gain;
        p->master_synced = 1;
    } else {
        p->master_start = p->master_applied;
    }
    p->master_end = end_gain;
}

/* ------------------------------------------------------------------------- */
/* Обработка блока                                                            */
/* ------------------------------------------------------------------------- */
static float as__sanitize(float x) {
    return mt_is_finite(x) ? x : 0.0f;
}

void as__post_process_mix(as_state* s, const as_post_mix_in* mix, uint32_t n, uint32_t channels,
                          float* interleaved_out) {
    if (s == NULL || mix == NULL || interleaved_out == NULL || n == 0u) return;
    if (mix->rotor_l == NULL) return;
    if (channels != 1u && channels != 2u) return;

    as_post_state* p = &s->post;
    as__post_prepare_block(s, n);

    const int postfx = (s->flags & AS_FLAG_DISABLE_POSTFX) == 0u;
    const float cfg_ceiling = mt_clampf(s->limiter_ceiling, 0.1f, 1.0f);
    const int stereo = (channels == 2u);
    const float inv_n = 1.0f / (float)n;
    const float m_start = p->master_start;
    const float m_delta = p->master_end - p->master_start;
    const float duck_target = p->duck_target;
    const int duck_on = duck_target < 0.9999f;
    int block_limited = 0;
    float block_peak = 0.0f;

    for (uint32_t i = 0; i < n; ++i) {
        float t = (float)(i + 1u) * inv_n;
        float g = m_start + m_delta * t;
        if (!mt_is_finite(g)) g = 0.0f;
        p->last_master_gain = g;

        float rl = as__sanitize(mix->rotor_l[i]);
        float rr = (stereo && mix->rotor_r != NULL) ? as__sanitize(mix->rotor_r[i]) : 0.0f;

        if (!postfx) {
            /* Bypass: сумма шин без EQ/сатурации/компрессора/sidechain/лимитера/DC-block,
             * мастер и финальный clamp к ceiling остаются. */
            float xl = rl;
            float xr = rr;
            if (mix->event_l != NULL) xl += as__sanitize(mix->event_l[i]);
            if (mix->impact_l != NULL) xl += as__sanitize(mix->impact_l[i]);
            if (stereo) {
                if (mix->event_r != NULL) xr += as__sanitize(mix->event_r[i]);
                if (mix->impact_r != NULL) xr += as__sanitize(mix->impact_r[i]);
            }
            xl = as__sanitize(xl);
            xr = as__sanitize(xr);
            float axl = mt_fabsf(xl);
            float axr = stereo ? mt_fabsf(xr) : 0.0f;
            float pk = (axr > axl) ? axr : axl;
            if (pk > block_peak) block_peak = pk;

            float zl = xl * g;
            if (zl > cfg_ceiling) zl = cfg_ceiling;
            if (zl < -cfg_ceiling) zl = -cfg_ceiling;
            zl = as__sanitize(zl);
            interleaved_out[(size_t)i * channels] = mt_flushf(zl);
            if (stereo) {
                float zr = xr * g;
                if (zr > cfg_ceiling) zr = cfg_ceiling;
                if (zr < -cfg_ceiling) zr = -cfg_ceiling;
                zr = as__sanitize(zr);
                interleaved_out[(size_t)i * channels + 1u] = mt_flushf(zr);
            }
            p->last_comp_gain = 1.0f;
            p->last_duck_gain = 1.0f;
            continue;
        }

        /* --- Шина роторов: 4 биквада (коэффициенты интерполируются при смене профиля) --- */
        as_post_bq_coef cf[AS_POST_BANDS];
        const as_post_bq_coef* cptr = p->coef;
        if (p->coef_transition) {
            for (uint32_t b = 0; b < AS_POST_BANDS; ++b) {
                const as_post_bq_coef* a = &p->coef_prev[b];
                const as_post_bq_coef* d = &p->coef[b];
                cf[b].b0 = a->b0 + (d->b0 - a->b0) * t;
                cf[b].b1 = a->b1 + (d->b1 - a->b1) * t;
                cf[b].b2 = a->b2 + (d->b2 - a->b2) * t;
                cf[b].a1 = a->a1 + (d->a1 - a->a1) * t;
                cf[b].a2 = a->a2 + (d->a2 - a->a2) * t;
            }
            cptr = cf;
        }
        float xl = rl;
        for (uint32_t b = 0; b < AS_POST_BANDS; ++b) {
            xl = as__bq_run(&cptr[b], &p->bq[b][0], xl);
        }
        float xr = 0.0f;
        if (stereo) {
            xr = rr;
            for (uint32_t b = 0; b < AS_POST_BANDS; ++b) {
                xr = as__bq_run(&cptr[b], &p->bq[b][1], xr);
            }
        }

        /* --- Мягкая tanh-сатурация (drive, dry/wet по sat_amount) --- */
        float sat_amt = p->prev_sat_amount + (p->sat_amount - p->prev_sat_amount) * t;
        float sat_drv = p->prev_sat_drive + (p->sat_drive - p->prev_sat_drive) * t;
        float sl = xl;
        float sr = xr;
        if (sat_amt > 0.0f) {
            float drive = (sat_drv > 1.0e-3f) ? sat_drv : 1.0f;
            float inv_drive = 1.0f / drive;
            float wet_l = as_post_tanh_fast(drive * xl) * inv_drive;
            sl = xl + (wet_l - xl) * sat_amt;
            if (stereo) {
                float wet_r = as_post_tanh_fast(drive * xr) * inv_drive;
                sr = xr + (wet_r - xr) * sat_amt;
            }
        }

        /* --- Компрессор: linked-детектор max(|L|,|R|), attack/release --- */
        float axl = mt_fabsf(sl);
        float axr = stereo ? mt_fabsf(sr) : 0.0f;
        float det = (axr > axl) ? axr : axl;
        float env = p->comp_env;
        if (det > env) {
            env += (det - env) * p->comp_atk_coef;
        } else {
            env += (det - env) * p->comp_rel_coef;
        }
        env = mt_flushf(as__sanitize(env));
        p->comp_env = env;
        float ratio_t = p->prev_comp_ratio + (p->comp_ratio - p->prev_comp_ratio) * t;
        float cgain = as__comp_gain_ratio(ratio_t, env);
        p->last_comp_gain = cgain;
        float cl = sl * cgain;
        float cr = sr * cgain;

        /* --- Шины событий/ударов (после компрессора) и sidechain-ducking --- */
        float evl = (mix->event_l != NULL) ? as__sanitize(mix->event_l[i]) : 0.0f;
        float evr = (stereo && mix->event_r != NULL) ? as__sanitize(mix->event_r[i]) : 0.0f;
        float iml = (mix->impact_l != NULL) ? as__sanitize(mix->impact_l[i]) : 0.0f;
        float imr = (stereo && mix->impact_r != NULL) ? as__sanitize(mix->impact_r[i]) : 0.0f;
        float act = mt_fabsf(evl);
        float a = mt_fabsf(evr);
        if (a > act) act = a;
        a = mt_fabsf(iml);
        if (a > act) act = a;
        a = mt_fabsf(imr);
        if (a > act) act = a;
        if (duck_on && act > 1.0e-5f && p->duck_hold_samples > 0u) {
            p->duck_hold_left = p->duck_hold_samples;
        }
        float dg = p->duck_gain;
        if (duck_on) {
            float dtarget = 1.0f;
            if (p->duck_hold_left > 0u) {
                p->duck_hold_left--;
                dtarget = duck_target;
            }
            float coef = (dtarget < dg) ? p->sc_atk_coef : p->sc_rel_coef;
            dg += (dtarget - dg) * coef;
            if (mt_fabsf(dg - 1.0f) < 1.0e-4f) dg = 1.0f;
            if (!mt_is_finite(dg)) dg = 1.0f;
            p->duck_gain = dg;
        } else {
            dg = 1.0f;
            p->duck_gain = 1.0f;
            p->duck_hold_left = 0u;
        }
        p->last_duck_gain = dg;

        float ml = as__sanitize(cl * dg + evl + iml);
        float mr = as__sanitize(cr * dg + evr + imr);

        /* --- DC-block (до soft limiter: one-pole HPF после лимитера даёт до ~2x
         * перерегулирования на резких перепадах и ломает гарантию ceiling). --- */
        float dcl = ml - p->dc_xprev[0] + 0.998f * p->dc_yprev[0];
        p->dc_xprev[0] = ml;
        p->dc_yprev[0] = mt_flushf(as__sanitize(dcl));
        float dl = p->dc_yprev[0];
        float dr = 0.0f;
        if (stereo) {
            float dcr = mr - p->dc_xprev[1] + 0.998f * p->dc_yprev[1];
            p->dc_xprev[1] = mr;
            p->dc_yprev[1] = mt_flushf(as__sanitize(dcr));
            dr = p->dc_yprev[1];
        }

        /* --- Soft limiter (ceil_eff <= as_config.limiter_ceiling) --- */
        float ceil_eff = p->prev_lim_effective + (p->lim_effective - p->prev_lim_effective) * t;
        if (ceil_eff > cfg_ceiling) ceil_eff = cfg_ceiling;
        if (ceil_eff < 0.1f) ceil_eff = 0.1f;
        float ll = as__soft_limit(dl, ceil_eff, &block_limited);
        float lr = stereo ? as__soft_limit(dr, ceil_eff, &block_limited) : 0.0f;

        /* Peak после лимитера, до мастера (как в T-254). */
        float pk = mt_fabsf(ll);
        a = stereo ? mt_fabsf(lr) : 0.0f;
        if (a > pk) pk = a;
        if (pk > block_peak) block_peak = pk;

        /* --- Мастер-громкость (ramp внутри блока) и финальный clamp --- */
        float zl = ll * g;
        if (zl > cfg_ceiling) zl = cfg_ceiling;
        if (zl < -cfg_ceiling) zl = -cfg_ceiling;
        interleaved_out[(size_t)i * channels] = mt_flushf(as__sanitize(zl));
        if (stereo) {
            float zr = lr * g;
            if (zr > cfg_ceiling) zr = cfg_ceiling;
            if (zr < -cfg_ceiling) zr = -cfg_ceiling;
            interleaved_out[(size_t)i * channels + 1u] = mt_flushf(as__sanitize(zr));
        }
    }

    if (block_peak > s->peak_abs_local) {
        s->peak_abs_local = block_peak;
        as_atomic_store_u32(&s->peak_bits, as_f32_bits(block_peak));
    }
    if (postfx && block_limited) {
        as_atomic_fetch_add_u32(&s->limiter_blocks, 1u);
    }
    p->master_applied = p->master_end;
}

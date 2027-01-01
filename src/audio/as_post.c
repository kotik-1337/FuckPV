/* as_post.c — постобработка audio_synth (T-257, ADR-048 §4, RESEARCH-16 §8.1).
 *
 * Лёгкая детерминированная цепочка для шины роторов:
 *   HPF профильный (T-263: Low 120 / Medium 180 / High 210 Гц, RBJ biquad Q=0.7071)
 *   -> low shelf 0 дБ (T-263; ранее +2 дБ @120 Гц в Medium/High) ->
 *   peaking +1.5 дБ @1.2 кГц -> high shelf -3 дБ @6 кГц -> tanh-сатурация drive 1.15
 *   -> linked-компрессор (-18 dBFS, 2:1, 5/80 мс) -> sidechain ducking роторов
 *   (Medium/High) -> примешивание шин событий/ударов (после компрессора, с приоритетом)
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
        /* Low (WASM/слабый CPU): HPF 120 Гц + high shelf -2 дБ @6 кГц + tanh limiter;
         * без компрессора/сатурации/sidechain. */
        p.hpf_hz = 120.0f;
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
        /* High: HPF 210 Гц, low shelf 0 дБ (T-263), 2.5:1, 4/100 мс, -0.8 dBFS,
         * sidechain -6 дБ/100 мс, сатурация drive 1.2. */
        p.hpf_hz = 210.0f;
        p.low_shelf_db = 0.0f;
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
        /* Medium (desktop default): HPF 180 Гц, low shelf 0 дБ (T-263), полная цепочка. */
        p.hpf_hz = 180.0f;
        p.low_shelf_db = 0.0f;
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
/* T-261: polyphase FIR для x4 oversampling нелинейной цепи (fc=21.5 кГц)     */
/* ------------------------------------------------------------------------- */
static void as__post_build_os_coefs(as_post_state* p) {
    const int N = 48;
    const int M = N - 1;
    const float fs_post = (float)AS_FS * 2.0f;
    const float fc = 21500.0f;
    const float k = 2.0f * fc / fs_post;
    float h[48];
    float sum = 0.0f;
    for (int n = 0; n < N; ++n) {
        float x = (float)n - 0.5f * (float)M;
        float arg = k * x;
        float s;
        if (mt_fabsf(arg) < 1.0e-7f) {
            s = 1.0f;
        } else {
            float pa = AS_POST_PI * arg;
            s = mt_sin(pa) / pa;
        }
        float w = 0.42f - 0.5f * mt_cos(2.0f * AS_POST_PI * (float)n / (float)M) +
                  0.08f * mt_cos(4.0f * AS_POST_PI * (float)n / (float)M);
        h[n] = k * s * w;
        sum += h[n];
    }
    if (!(mt_fabsf(sum) > 1.0e-9f)) sum = 1.0f;
    float inv = 1.0f / sum;
    for (int n = 0; n < N; ++n) {
        float v = h[n] * inv;
        p->down_coef[n] = v;
        p->up_coef[n & 1][n >> 1] = 2.0f * v;
    }
    for (int ch = 0; ch < 6; ++ch)
        for (int t = 0; t < 24; ++t) p->up_hist[ch][t] = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int t = 0; t < 48; ++t) p->down_hist[ch][t] = 0.0f;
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
    s->post.dc_pole = 0.998f;
    s->post.os_factor = 2u;
    as__post_build_os_coefs(&s->post);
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
    uint32_t osf = s->post_os_cur;
    if (osf != 1u) osf = AS_POST_OS_DEFAULT;
    float fs_post = (float)AS_FS * (float)osf;
    if (p->os_factor != osf) {
        p->os_factor = osf;
        p->hpf_ready = 0;
        p->coef_transition = 0;
        for (int ch = 0; ch < 6; ++ch)
            for (int t = 0; t < 24; ++t) p->up_hist[ch][t] = 0.0f;
        for (int ch = 0; ch < 2; ++ch)
            for (int t = 0; t < 48; ++t) p->down_hist[ch][t] = 0.0f;
    }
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
    p->hpf_hz = as__smooth_param(p->hpf_hz, tgt.hpf_hz, alpha);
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

    /* Коэффициенты биквадов пересчитываются при изменении hpf_hz/полочных/пиковых dB. */
    if (!p->hpf_ready || p->c_hpf_hz != p->hpf_hz || p->c_low_db != p->low_shelf_db ||
        p->c_peak_db != p->peak_db || p->c_high_db != p->high_shelf_db) {
        as_post_bq_coef old_coef[AS_POST_BANDS];
        int had_coef = p->hpf_ready;
        if (had_coef) memcpy(old_coef, p->coef, sizeof(old_coef));
        as_post_design_hpf(&p->coef[AS_POST_HPF], p->hpf_hz, AS_POST_Q_BUTTER, fs_post);
        as_post_design_lowshelf(&p->coef[AS_POST_LOWSHELF], AS_POST_LOW_SHELF_HZ,
                                p->low_shelf_db, AS_POST_Q_BUTTER, fs_post);
        as_post_design_peak(&p->coef[AS_POST_PEAK], AS_POST_PEAK_HZ, p->peak_db,
                            AS_POST_PEAK_Q, fs_post);
        as_post_design_highshelf(&p->coef[AS_POST_HIGHSHELF], AS_POST_HIGH_SHELF_HZ,
                                 p->high_shelf_db, AS_POST_Q_BUTTER, fs_post);
        if (had_coef) {
            memcpy(p->coef_prev, old_coef, sizeof(old_coef));
            p->coef_transition = 1;
        } else {
            memcpy(p->coef_prev, p->coef, sizeof(old_coef));
            p->coef_transition = 0;
        }
        p->c_hpf_hz = p->hpf_hz;
        p->c_low_db = p->low_shelf_db;
        p->c_peak_db = p->peak_db;
        p->c_high_db = p->high_shelf_db;
        p->hpf_ready = 1;
    } else {
        p->coef_transition = 0;
    }

    /* Коэффициенты атаки/релиза компрессора (на отсчёт fs_post). */
    float atk_s = mt_clampf(p->comp_attack_ms * 0.001f, 0.0005f, 1.0f);
    float rel_s = mt_clampf(p->comp_release_ms * 0.001f, 0.002f, 2.0f);
    p->comp_atk_coef = 1.0f - mt_exp(-1.0f / (atk_s * fs_post));
    p->comp_rel_coef = 1.0f - mt_exp(-1.0f / (rel_s * fs_post));

    /* Sidechain ducking. */
    if (p->duck_db <= 0.0001f) {
        p->duck_target = 1.0f;
    } else {
        p->duck_target = mt_exp(-p->duck_db * AS_POST_LN10_DIV20);
        if (p->duck_target > 0.9999f) p->duck_target = 1.0f;
        if (p->duck_target < 0.01f) p->duck_target = 0.01f;
    }
    float hold_ms = mt_clampf(p->duck_hold_ms, 0.0f, 1000.0f);
    p->duck_hold_samples = (uint32_t)(hold_ms * fs_post * 0.001f + 0.5f);
    p->sc_atk_coef = 1.0f - mt_exp(-1.0f / (0.003f * fs_post));
    p->sc_rel_coef = 1.0f - mt_exp(-1.0f / (0.015f * fs_post));
    p->dc_pole = 1.0f - 0.002f * ((float)AS_FS / fs_post);
    if (!(p->dc_pole > 0.9f) || p->dc_pole > 1.0f) p->dc_pole = 0.998f;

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

/* Полифазная интерполяция x2: один базовый отсчёт -> 2 отсчёта на 2*Fs. */
static void as__os_up_channel(float hist[24], const float coef[2][24], float x, float out[2]) {
    for (int t = 23; t > 0; --t) hist[t] = hist[t - 1];
    hist[0] = x;
    for (int r = 0; r < 2; ++r) {
        float s = 0.0f;
        for (int t = 0; t < 24; ++t) s += coef[r][t] * hist[t];
        out[r] = s;
    }
}

static int as__up_active(const float hist[24], const float* buf, uint32_t n) {
    for (int t = 0; t < 24; ++t) {
        if (mt_fabsf(hist[t]) > 1.0e-9f) return 1;
    }
    if (buf != NULL) {
        for (uint32_t j = 0; j < n; ++j) {
            if (buf[j] != 0.0f) return 1;
        }
    }
    return 0;
}

/* Полифазная децимация x2: 2 высокочастотных отсчёта -> 1 базовый (FIR 48 taps). */
static float as__os_down_channel(float hist[48], const float coef[48], const float in[2]) {
    for (int t = 47; t >= 2; --t) hist[t] = hist[t - 2];
    hist[0] = in[1];
    hist[1] = in[0];
    float s = 0.0f;
    for (int k = 0; k < 48; ++k) s += coef[k] * hist[k];
    return s;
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

    if (!postfx) {
        /* Bypass: сумма шин без EQ/сатурации/компрессора/sidechain/DC-block/лимитера;
         * мастер и финальный clamp к ceiling остаются (точный проходной тракт 48 кГц). */
        for (uint32_t i = 0; i < n; ++i) {
            float t = (float)(i + 1u) * inv_n;
            float g = m_start + m_delta * t;
            if (!mt_is_finite(g)) g = 0.0f;
            p->last_master_gain = g;
            float rl = as__sanitize(mix->rotor_l[i]);
            float rr = (stereo && mix->rotor_r != NULL) ? as__sanitize(mix->rotor_r[i]) : 0.0f;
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
            interleaved_out[(size_t)i * channels] = mt_flushf(as__sanitize(zl));
            if (stereo) {
                float zr = xr * g;
                if (zr > cfg_ceiling) zr = cfg_ceiling;
                if (zr < -cfg_ceiling) zr = -cfg_ceiling;
                interleaved_out[(size_t)i * channels + 1u] = mt_flushf(as__sanitize(zr));
            }
            p->last_comp_gain = 1.0f;
            p->last_duck_gain = 1.0f;
        }
        if (block_peak > s->peak_abs_local) {
            s->peak_abs_local = block_peak;
            as_atomic_store_u32(&s->peak_bits, as_f32_bits(block_peak));
        }
        p->master_applied = p->master_end;
        return;
    }

    /* T-261: нелинейная цепь (EQ/сатурация/компрессор/sidechain/DC/лимитер/мастер)
     * выполняется на 2*Fs = 96 кГц с polyphase FIR входом/выходом; alias-продукты
     * сатурации и лимитера подавляются до децимации. os_factor=1 — тестовый x1. */
    const uint32_t P = (p->os_factor == 2u) ? 2u : 1u;
    const uint32_t n_os = n * P;
    const float inv_n_os = 1.0f / (float)n_os;
    float out_ceil = p->lim_effective;
    if (out_ceil > cfg_ceiling) out_ceil = cfg_ceiling;
    if (!(out_ceil > 0.0f)) out_ceil = cfg_ceiling;

    /* Активные шины: не тратим polyphase FIR на заведомо нулевые event/impact. */
    int ev_active = 1, im_active = 1, im_same = 0;
    if (P == 2u) {
        ev_active = 0;
        im_active = 0;
        ev_active = (as__up_active(p->up_hist[2], mix->event_l, n) ||
                     (stereo && as__up_active(p->up_hist[3], mix->event_r, n)))
                        ? 1
                        : 0;
        im_active = (as__up_active(p->up_hist[4], mix->impact_l, n) ||
                     (stereo && as__up_active(p->up_hist[5], mix->impact_r, n)))
                        ? 1
                        : 0;
        if (im_active && stereo && mix->impact_l != NULL && mix->impact_r != NULL) {
            im_same = 1;
            for (uint32_t j = 0; j < n; ++j) {
                if (mix->impact_l[j] != mix->impact_r[j]) {
                    im_same = 0;
                    break;
                }
            }
        }
        if (!ev_active) {
            memset(p->up_hist[2], 0, sizeof(p->up_hist[2]));
            memset(p->up_hist[3], 0, sizeof(p->up_hist[3]));
        }
        if (!im_active) {
            memset(p->up_hist[4], 0, sizeof(p->up_hist[4]));
            memset(p->up_hist[5], 0, sizeof(p->up_hist[5]));
        }
    }

    for (uint32_t j = 0; j < n; ++j) {
        float rl0 = as__sanitize(mix->rotor_l[j]);
        float rr0 = (stereo && mix->rotor_r != NULL) ? as__sanitize(mix->rotor_r[j]) : 0.0f;
        float el0 = (ev_active && mix->event_l != NULL) ? as__sanitize(mix->event_l[j]) : 0.0f;
        float er0 = (ev_active && stereo && mix->event_r != NULL) ? as__sanitize(mix->event_r[j])
                                                                 : 0.0f;
        float il0 = (im_active && mix->impact_l != NULL) ? as__sanitize(mix->impact_l[j]) : 0.0f;
        float ir0 = (im_active && stereo && mix->impact_r != NULL)
                        ? as__sanitize(mix->impact_r[j])
                        : 0.0f;

        float rl_h[2] = {0.0f, 0.0f};
        float rr_h[2] = {0.0f, 0.0f};
        float el_h[2] = {0.0f, 0.0f};
        float er_h[2] = {0.0f, 0.0f};
        float il_h[2] = {0.0f, 0.0f};
        float ir_h[2] = {0.0f, 0.0f};
        if (P == 2u) {
            as__os_up_channel(p->up_hist[0], p->up_coef, rl0, rl_h);
            as__os_up_channel(p->up_hist[1], p->up_coef, rr0, rr_h);
            if (ev_active) {
                as__os_up_channel(p->up_hist[2], p->up_coef, el0, el_h);
                as__os_up_channel(p->up_hist[3], p->up_coef, er0, er_h);
            }
            if (im_active) {
                as__os_up_channel(p->up_hist[4], p->up_coef, il0, il_h);
                if (im_same) {
                    ir_h[0] = il_h[0];
                    ir_h[1] = il_h[1];
                } else {
                    as__os_up_channel(p->up_hist[5], p->up_coef, ir0, ir_h);
                }
            }
        } else {
            rl_h[0] = rl0;
            rr_h[0] = rr0;
            el_h[0] = el0;
            er_h[0] = er0;
            il_h[0] = il0;
            ir_h[0] = ir0;
        }

        float os_l[2] = {0.0f, 0.0f};
        float os_r[2] = {0.0f, 0.0f};
        for (uint32_t r = 0; r < P; ++r) {
            const float t = (float)(j * P + r + 1u) * inv_n_os;
            float g = m_start + m_delta * t;
            if (!mt_is_finite(g)) g = 0.0f;
            p->last_master_gain = g;

            float rl = as__sanitize(rl_h[r]);
            float rr = as__sanitize(rr_h[r]);
            float evl = as__sanitize(el_h[r]);
            float evr = as__sanitize(er_h[r]);
            float iml = as__sanitize(il_h[r]);
            float imr = as__sanitize(ir_h[r]);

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

            /* --- DC-block (до soft limiter) --- */
            float dcl = ml - p->dc_xprev[0] + p->dc_pole * p->dc_yprev[0];
            p->dc_xprev[0] = ml;
            p->dc_yprev[0] = mt_flushf(as__sanitize(dcl));
            float dl = p->dc_yprev[0];
            float dr = 0.0f;
            if (stereo) {
                float dcr = mr - p->dc_xprev[1] + p->dc_pole * p->dc_yprev[1];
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

            /* Peak после лимитера, до мастера (как в T-257). */
            float pk = mt_fabsf(ll);
            a = stereo ? mt_fabsf(lr) : 0.0f;
            if (a > pk) pk = a;
            if (pk > block_peak) block_peak = pk;

            /* --- Мастер-громкость (ramp внутри блока) --- */
            float ol = ll * g;
            if (ol > cfg_ceiling) ol = cfg_ceiling;
            if (ol < -cfg_ceiling) ol = -cfg_ceiling;
            ol = as__sanitize(ol);
            float orr = 0.0f;
            if (stereo) {
                orr = lr * g;
                if (orr > cfg_ceiling) orr = cfg_ceiling;
                if (orr < -cfg_ceiling) orr = -cfg_ceiling;
                orr = as__sanitize(orr);
            }
            if (P == 2u) {
                os_l[r] = ol;
                os_r[r] = orr;
            } else {
                interleaved_out[(size_t)j * channels] = mt_flushf(ol);
                if (stereo) interleaved_out[(size_t)j * channels + 1u] = mt_flushf(orr);
            }
        }

        if (P == 2u) {
            float zl = as__os_down_channel(p->down_hist[0], p->down_coef, os_l);
            if (zl > out_ceil) zl = out_ceil;
            if (zl < -out_ceil) zl = -out_ceil;
            interleaved_out[(size_t)j * channels] = mt_flushf(as__sanitize(zl));
            if (stereo) {
                float zr = as__os_down_channel(p->down_hist[1], p->down_coef, os_r);
                if (zr > out_ceil) zr = out_ceil;
                if (zr < -out_ceil) zr = -out_ceil;
                interleaved_out[(size_t)j * channels + 1u] = mt_flushf(as__sanitize(zr));
            }
        }
    }

    if (block_peak > s->peak_abs_local) {
        s->peak_abs_local = block_peak;
        as_atomic_store_u32(&s->peak_bits, as_f32_bits(block_peak));
    }
    if (block_limited) {
        as_atomic_fetch_add_u32(&s->limiter_blocks, 1u);
    }
    p->master_applied = p->master_end;
}

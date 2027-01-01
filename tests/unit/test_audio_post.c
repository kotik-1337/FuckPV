/* test_audio_post.c — unit/поведенческие тесты постобработки audio_synth (T-257,
 * ADR-048 §4, RESEARCH-16 §8.1): АЧХ фильтров, сатурация, компрессор (статика/
 * attack/release), linked stereo, sidechain-приоритет событий, peak ceiling в худшем
 * случае, THD Medium/High, профили Low/Medium/High, bypass-флаг, детерминизм,
 * anti-zipper, моно/стерео, граничные gain/ceiling и CPU-bench.
 *
 * Тесты вызывают как публичный as_render (интеграция), так и приватную
 * as__post_process_mix() с синтетическими шинами rotor/event/impact (цепочка
 * полностью проверяется напрямую, независимо от T-256).
 */
#include "audio_internal.h"
#include "as_post_internal.h"
#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define TEST_PI 3.14159265358979323846
#define TEST_FS 48000.0
#define TEST_MAX_FRAMES 48000u

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                              \
    do {                                                                              \
        checks++;                                                                     \
        if (!(cond)) {                                                                \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                    \
            fails++;                                                                  \
        }                                                                             \
    } while (0)

static float s_rl[TEST_MAX_FRAMES];
static float s_rr[TEST_MAX_FRAMES];
static float s_el[TEST_MAX_FRAMES];
static float s_er[TEST_MAX_FRAMES];
static float s_il[TEST_MAX_FRAMES];
static float s_ir[TEST_MAX_FRAMES];
static float s_out[TEST_MAX_FRAMES * 2u];

static double db_ratio(double r) {
    if (!(r > 0.0)) return -200.0;
    return 20.0 * log10(r);
}

static int nearf(float a, float b, float tol) { return fabsf(a - b) <= tol; }

static int all_finite(const float* buf, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (!mt_is_finite(buf[i])) return 0;
    }
    return 1;
}

static float max_abs_range(const float* buf, size_t start, size_t n) {
    float m = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        float a = fabsf(buf[start + i]);
        if (a > m) m = a;
    }
    return m;
}

static float max_abs(const float* buf, size_t n) { return max_abs_range(buf, 0, n); }

static int all_zero(const float* buf, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (buf[i] != 0.0f) return 0;
    }
    return 1;
}

static uint64_t fnv_bytes(uint64_t h, const void* data, size_t len) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ull;
    }
    return h;
}

static void gen_tone(float* buf, size_t n, double freq, double amp) {
    for (size_t i = 0; i < n; ++i) {
        double ph = 2.0 * TEST_PI * freq * ((double)i / TEST_FS);
        buf[i] = (float)(amp * sin(ph));
    }
}

static void zero_buf(float* buf, size_t n) {
    if (n > 0u) memset(buf, 0, n * sizeof(float));
}

/* Амплитуда синусоиды на частоте freq в окне [start, start+n) (DFT, double). */
static double tone_amp(const float* x, size_t start, size_t n, double freq) {
    double re = 0.0;
    double im = 0.0;
    double w = 2.0 * TEST_PI * freq / TEST_FS;
    for (size_t i = 0; i < n; ++i) {
        double ph = w * (double)i;
        double v = (double)x[start + i];
        re += v * cos(ph);
        im += v * sin(ph);
    }
    return 2.0 * sqrt(re * re + im * im) / (double)n;
}

/* Амплитуда синусоиды в interleaved-буфере (channels 1/2), канал ch. */
static double tone_amp_ch(const float* x, uint32_t channels, uint32_t ch, size_t start,
                          size_t n, double freq) {
    double re = 0.0;
    double im = 0.0;
    double w = 2.0 * TEST_PI * freq / TEST_FS;
    for (size_t i = 0; i < n; ++i) {
        double ph = w * (double)i;
        double v = (double)x[(start + i) * (size_t)channels + (size_t)ch];
        re += v * cos(ph);
        im += v * sin(ph);
    }
    return 2.0 * sqrt(re * re + im * im) / (double)n;
}

static int init_cfg(uint8_t profile, uint32_t flags, float master, float ceiling,
                    uint8_t channels) {
    as_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.sample_rate = 48000u;
    c.max_voices = 64u;
    c.master_gain = master;
    c.profile = profile;
    c.channels = channels;
    c.block_frames = 256u;
    c.flags = flags;
    c.limiter_ceiling = ceiling;
    return as_init(&c, 0u, 0u);
}

/* Прямой прогон цепочки постобработки по синтетическим шинам (без голосов). */
static void post_buses(const float* rl, const float* rr, const float* el, const float* er,
                       const float* il, const float* ir, uint32_t frames, uint32_t channels,
                       uint32_t block, float* out) {
    uint32_t done = 0u;
    if (block == 0u || block > 512u) block = 256u;
    while (done < frames) {
        uint32_t n = frames - done;
        if (n > block) n = block;
        as_post_mix_in m;
        m.rotor_l = rl ? rl + done : NULL;
        m.rotor_r = rr ? rr + done : NULL;
        m.event_l = el ? el + done : NULL;
        m.event_r = er ? er + done : NULL;
        m.impact_l = il ? il + done : NULL;
        m.impact_r = ir ? ir + done : NULL;
        as__post_process_mix(&as__g, &m, n, channels, out + (size_t)done * channels);
        done += n;
    }
}

/* ------------------------------------------------------------------ filters */
static void test_filter_design_response(void) {
    as_post_bq_coef hpf120, hpf180, hpf210, low, peak, high, high_low, zero, identity;
    const float fs = (float)TEST_FS;
    as_post_design_hpf(&hpf120, 120.0f, 0.70710678f, fs);
    as_post_design_hpf(&hpf180, 180.0f, 0.70710678f, fs);
    as_post_design_hpf(&hpf210, 210.0f, 0.70710678f, fs);
    as_post_design_lowshelf(&low, 120.0f, 2.0f, 0.70710678f, fs);
    as_post_design_peak(&peak, 1200.0f, 1.5f, 0.9f, fs);
    as_post_design_highshelf(&high, 6000.0f, -3.0f, 0.70710678f, fs);
    as_post_design_highshelf(&high_low, 6000.0f, -2.0f, 0.70710678f, fs);
    as_post_design_lowshelf(&zero, 120.0f, 0.0f, 0.70710678f, fs);
    as_post_design_peak(&identity, 1200.0f, 0.0f, 0.9f, fs);

    /* T-263: профильный HPF Low/Medium/High = 120/180/210 Гц, 2-й порядок Баттерворта. */
    double g = db_ratio((double)as_post_biquad_mag(&hpf120, 120.0f, fs));
    CHECK(fabs(g + 3.01) < 0.2, "HPF 120 -3 dB at 120 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf120, 80.0f, fs));
    CHECK(fabs(g + 7.8) < 0.5, "HPF 120 -7.8 dB at 80 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf120, 20.0f, fs));
    CHECK(g <= -30.0, "HPF 120 <= -30 dB at 20 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf120, 2.5f, fs));
    CHECK(g < -60.0, "HPF 120 deep attenuation at 2.5 Hz");

    g = db_ratio((double)as_post_biquad_mag(&hpf180, 180.0f, fs));
    CHECK(fabs(g + 3.01) < 0.2, "HPF 180 -3 dB at 180 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf180, 120.0f, fs));
    CHECK(fabs(g + 7.8) < 0.4, "HPF 180 -7.8 dB at 120 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf180, 250.0f, fs));
    CHECK(fabs(g + 1.0) < 0.4, "HPF 180 -1.0 dB at 250 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf180, 537.0f, fs));
    CHECK(fabs(g + 0.05) < 0.15, "HPF 180 ~0 dB at 537 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf180, 1000.0f, fs));
    CHECK(fabs(g) < 0.1, "HPF 180 0 dB at 1 kHz");
    g = db_ratio((double)as_post_biquad_mag(&hpf180, 20.0f, fs));
    CHECK(g <= -30.0, "HPF 180 <= -30 dB at 20 Hz");

    g = db_ratio((double)as_post_biquad_mag(&hpf210, 210.0f, fs));
    CHECK(fabs(g + 3.01) < 0.2, "HPF 210 -3 dB at 210 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf210, 121.75f, fs));
    CHECK(g <= -9.5, "HPF 210 <= -9.5 dB at 121.75 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf210, 365.25f, fs));
    CHECK(fabs(g + 0.45) < 0.15, "HPF 210 ~-0.45 dB at 365 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf210, 700.0f, fs));
    CHECK(fabs(g) < 0.1, "HPF 210 ~0 dB at 700 Hz");
    g = db_ratio((double)as_post_biquad_mag(&hpf210, 20.0f, fs));
    CHECK(g <= -30.0, "HPF 210 <= -30 dB at 20 Hz");

    g = db_ratio((double)as_post_biquad_mag(&low, 10.0f, fs));
    CHECK(fabs(g - 2.0) < 0.2, "low shelf +2 dB at 10 Hz");
    g = db_ratio((double)as_post_biquad_mag(&low, 120.0f, fs));
    CHECK(fabs(g - 1.0) < 0.2, "low shelf +1 dB midpoint at 120 Hz");
    g = db_ratio((double)as_post_biquad_mag(&low, 2000.0f, fs));
    CHECK(fabs(g) < 0.15, "low shelf 0 dB at 2 kHz");

    /* T-263: low shelf в профилях Medium/High снят (0 дБ = identity). */
    g = db_ratio((double)as_post_biquad_mag(&zero, 10.0f, fs));
    CHECK(fabs(g) < 0.05, "0 dB low shelf identity at 10 Hz");
    g = db_ratio((double)as_post_biquad_mag(&zero, 120.0f, fs));
    CHECK(fabs(g) < 0.05, "0 dB low shelf identity at 120 Hz");

    g = db_ratio((double)as_post_biquad_mag(&peak, 1200.0f, fs));
    CHECK(fabs(g - 1.5) < 0.1, "peak +1.5 dB at 1.2 kHz");
    g = db_ratio((double)as_post_biquad_mag(&peak, 150.0f, fs));
    CHECK(fabs(g) < 0.25, "peak ~0 dB at 150 Hz");
    g = db_ratio((double)as_post_biquad_mag(&peak, 8000.0f, fs));
    CHECK(fabs(g) < 0.25, "peak ~0 dB at 8 kHz");

    g = db_ratio((double)as_post_biquad_mag(&high, 6000.0f, fs));
    CHECK(fabs(g + 1.5) < 0.2, "high shelf -1.5 dB midpoint at 6 kHz");
    g = db_ratio((double)as_post_biquad_mag(&high, 16000.0f, fs));
    CHECK(fabs(g + 3.0) < 0.35, "high shelf ~-3 dB at 16 kHz");
    g = db_ratio((double)as_post_biquad_mag(&high, 200.0f, fs));
    CHECK(fabs(g) < 0.15, "high shelf 0 dB at 200 Hz");

    g = db_ratio((double)as_post_biquad_mag(&high_low, 16000.0f, fs));
    CHECK(fabs(g + 2.0) < 0.35, "low profile high shelf ~-2 dB at 16 kHz");

    g = db_ratio((double)as_post_biquad_mag(&identity, 1200.0f, fs));
    CHECK(fabs(g) < 1.0e-3, "0 dB shelf/peak identity response");
}

static void test_tanh_fast(void) {
    CHECK(as_post_tanh_fast(0.0f) == 0.0f, "tanh(0) == 0");
    CHECK(fabsf(as_post_tanh_fast(1.0f) - 0.761594f) < 1.0e-4f, "tanh(1) ~ 0.7616");
    CHECK(fabsf(as_post_tanh_fast(-1.0f) + 0.761594f) < 1.0e-4f, "tanh(-1) ~ -0.7616");
    CHECK(fabsf(as_post_tanh_fast(100.0f) - 1.0f) < 0.01f, "tanh large saturates");
    CHECK(fabsf(as_post_tanh_fast(-100.0f) + 1.0f) < 0.01f, "tanh large negative saturates");
    CHECK(mt_is_finite(as_post_tanh_fast(MT_NAN)) && mt_is_finite(as_post_tanh_fast(MT_INF)),
          "tanh non-finite handled");
    float prev = -1.0f;
    int mono = 1;
    for (int i = -40; i <= 40; ++i) {
        float x = (float)i * 0.1f;
        float y = as_post_tanh_fast(x);
        if (y < prev - 1.0e-6f) mono = 0;
        if (fabsf(y + as_post_tanh_fast(-x)) > 1.0e-5f) mono = 0;
        prev = y;
    }
    CHECK(mono == 1, "tanh fast monotonic and odd");
}

/* ---------------------------------------------------------------- compressor */
static void test_compressor_static_curve(void) {
    static float z[4];
    static float o[8];
    float thr = AS_POST_COMP_THRESH_LIN;
    zero_buf(z, 4u);

    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init Medium compressor");
    post_buses(z, NULL, NULL, NULL, NULL, NULL, 4u, 1u, 4u, o);
    CHECK(nearf(as__g.post.comp_ratio, 2.0f, 1.0e-4f), "Medium comp_ratio 2.0");
    CHECK(nearf(as__g.post.comp_attack_ms, 5.0f, 1.0e-3f), "Medium attack 5 ms");
    CHECK(nearf(as__g.post.comp_release_ms, 80.0f, 1.0e-3f), "Medium release 80 ms");
    CHECK(fabsf(as_post_comp_gain_for_env(&as__g.post, thr * 0.5f) - 1.0f) < 1.0e-5f,
          "below threshold unity gain");
    CHECK(fabsf(as_post_comp_gain_for_env(&as__g.post, thr) - 1.0f) < 1.0e-5f,
          "at threshold unity gain");
    float g2 = as_post_comp_gain_for_env(&as__g.post, thr * 2.0f);
    CHECK(fabsf(g2 - 0.70710678f) < 0.004f, "2:1 at +6 dB env -> -3 dB gain");
    float g4 = as_post_comp_gain_for_env(&as__g.post, thr * 4.0f);
    CHECK(fabsf(g4 - 0.5f) < 0.004f, "2:1 at +12 dB env -> -6 dB gain");

    CHECK(init_cfg((uint8_t)AS_PROFILE_HIGH, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init High compressor");
    post_buses(z, NULL, NULL, NULL, NULL, NULL, 4u, 1u, 4u, o);
    CHECK(nearf(as__g.post.comp_ratio, 2.5f, 1.0e-4f), "High comp_ratio 2.5");
    CHECK(nearf(as__g.post.comp_attack_ms, 4.0f, 1.0e-3f), "High attack 4 ms");
    CHECK(nearf(as__g.post.comp_release_ms, 100.0f, 1.0e-3f), "High release 100 ms");
    float h2 = as_post_comp_gain_for_env(&as__g.post, thr * 2.0f);
    float h2_exp = (float)pow(0.5, 0.6);
    CHECK(fabsf(h2 - h2_exp) < 0.004f, "2.5:1 at +6 dB env -> 0.5^0.6");
    float h4 = as_post_comp_gain_for_env(&as__g.post, thr * 4.0f);
    float h4_exp = (float)pow(0.25, 0.6);
    CHECK(fabsf(h4 - h4_exp) < 0.004f, "2.5:1 at +12 dB env -> 0.25^0.6");

    CHECK(init_cfg((uint8_t)AS_PROFILE_LOW, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init Low compressor");
    post_buses(z, NULL, NULL, NULL, NULL, NULL, 4u, 1u, 4u, o);
    CHECK(nearf(as__g.post.comp_ratio, 1.0f, 1.0e-4f), "Low comp_ratio 1.0");
    CHECK(fabsf(as_post_comp_gain_for_env(&as__g.post, 10.0f) - 1.0f) < 1.0e-6f,
          "Low compressor is unity even at high env");

    /* Интегральная проверка: Medium заметно снижает уровень громкого тона против Low. */
    static const uint32_t frames = 12000u;
    gen_tone(s_rl, frames, 1000.41, 0.4);
    CHECK(init_cfg((uint8_t)AS_PROFILE_LOW, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init Low level test");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    float low_peak = max_abs_range(s_out, 6000u, 6000u);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init Medium level test");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    float med_peak = max_abs_range(s_out, 6000u, 6000u);
    printf("INFO compressor level: Low peak %.4f, Medium peak %.4f\n", low_peak, med_peak);
    CHECK(low_peak > 0.25f && med_peak > 0.05f, "compressor integration nonzero");
    CHECK(med_peak < low_peak * 0.8f, "Medium compresses loud tone vs Low");
}

static void test_compressor_attack_release(void) {
    static const uint32_t block = 48u; /* 1 мс */
    static const uint32_t frames = 24000u; /* 500 мс */
    static float env_log[600];
    static float gain_log[600];
    static float peak_log[600];
    memset(s_rl, 0, frames * sizeof(float));
    gen_tone(s_rl + 960u, 9600u, 1000.0, 0.5); /* тон 20..220 мс */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init Medium attack/release");
    zero_buf(s_out, (size_t)frames);
    uint32_t done = 0u;
    uint32_t bi = 0u;
    while (done < frames && bi < 600u) {
        as_post_mix_in m;
        m.rotor_l = s_rl + done;
        m.rotor_r = NULL;
        m.event_l = NULL;
        m.event_r = NULL;
        m.impact_l = NULL;
        m.impact_r = NULL;
        as__post_process_mix(&as__g, &m, block, 1u, s_out + done);
        env_log[bi] = as__g.post.comp_env;
        gain_log[bi] = as__g.post.last_comp_gain;
        peak_log[bi] = max_abs_range(s_out, done, block);
        done += block;
        bi++;
    }
    CHECK(bi == 500u, "attack/release 500 blocks logged");
    CHECK(env_log[19] < 1.0e-3f, "env near zero before tone");
    float env_steady = env_log[170]; /* ~150 мс тона */
    CHECK(env_steady > 0.2f, "env rises during tone");
    CHECK(env_log[21] > env_log[20] && env_log[24] > env_log[21],
          "attack env increases over first ms");
    float attack_ratio = env_log[25] / env_steady; /* 5 мс после начала тона (20 мс + 5) */
    printf("INFO attack env: +5ms ratio %.3f (steady %.4f), gain first %.3f steady %.3f\n",
           attack_ratio, env_steady, gain_log[20], gain_log[150]);
    CHECK(attack_ratio > 0.25f && attack_ratio < 0.98f, "attack reaches partial env by ~5 ms");
    CHECK(gain_log[20] > gain_log[150] + 0.1f, "compressor gain starts high and falls");
    CHECK(gain_log[150] < 0.85f, "compressor steady gain < 1");
    float p_early = peak_log[21];
    float p_steady = peak_log[120];
    CHECK(p_steady < p_early, "output peak decreases as compressor attacks");

    /* Релиз: тон кончился на блоке 220 (220 мс); 80 мс спустя — блок 300. */
    float env_end = env_log[220];
    float rel80 = env_log[300] / env_end;
    float rel200 = env_log[420] / env_end;
    printf("INFO release env: +80ms ratio %.3f, +200ms ratio %.3f\n", rel80, rel200);
    CHECK(rel80 > 0.20f && rel80 < 0.60f, "release ratio ~exp(-1) at 80 ms");
    CHECK(rel200 < 0.15f, "release decays further by 200 ms");
    CHECK(env_log[499] < 0.02f, "env nearly zero at end");
    CHECK(gain_log[499] > 0.98f, "compressor gain recovers to unity");
    CHECK(all_finite(s_out, (size_t)frames), "attack/release output finite");
}

/* -------------------------------------------------------------- linked stereo */
static void test_linked_stereo(void) {
    static const uint32_t frames = 24000u;
    double r_alone;
    double r_with_l;
    gen_tone(s_rr, frames, 1300.0, 0.04);
    zero_buf(s_rl, frames);

    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 2u) == MT_OK,
          "init linked stereo ref");
    post_buses(s_rl, s_rr, NULL, NULL, NULL, NULL, frames, 2u, 256u, s_out);
    r_alone = tone_amp_ch(s_out, 2u, 1u, 12000u, 12000u, 1300.0);

    gen_tone(s_rl, frames, 300.0, 0.5);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 2u) == MT_OK,
          "init linked stereo L+R");
    post_buses(s_rl, s_rr, NULL, NULL, NULL, NULL, frames, 2u, 256u, s_out);
    r_with_l = tone_amp_ch(s_out, 2u, 1u, 12000u, 12000u, 1300.0);
    double duck_db = db_ratio(r_with_l / r_alone);
    printf("INFO linked stereo: R alone %.5f, R with loud L %.5f (%.2f dB)\n", r_alone,
           r_with_l, duck_db);
    CHECK(r_alone > 0.02, "quiet R audible alone");
    CHECK(duck_db < -3.0, "linked detector attenuates quiet R when L is loud");
    CHECK(duck_db > -14.0, "linked attenuation bounded");
}

/* ------------------------------------------------------- worst-case peak/ceiling */
static void fill_worst_case(uint32_t frames) {
    static const double rfreq[4] = {400.0, 530.0, 670.0, 810.0};
    static const double efreq[4] = {835.6, 972.0, 1107.5, 1220.9};
    for (uint32_t i = 0; i < frames; ++i) {
        double t = (double)i / TEST_FS;
        double r = 0.0;
        for (int k = 0; k < 4; ++k) r += 0.45 * sin(2.0 * TEST_PI * rfreq[k] * t);
        double e = 0.0;
        for (int k = 0; k < 4; ++k) {
            e += 0.35 * sin(2.0 * TEST_PI * efreq[k] * t) +
                 0.12 * sin(2.0 * TEST_PI * 2.0 * efreq[k] * t) +
                 0.06 * sin(2.0 * TEST_PI * 3.0 * efreq[k] * t);
        }
        double imp = 1.2 * exp(-t / 0.08) * sin(2.0 * TEST_PI * 90.0 * t);
        s_rl[i] = (float)r;
        s_rr[i] = (float)(0.8 * r);
        s_el[i] = (float)e;
        s_er[i] = (float)(0.9 * e);
        s_il[i] = (float)imp;
        s_ir[i] = (float)(0.7 * imp);
    }
}

static as_telemetry make_hot_tele(void) {
    as_telemetry t;
    memset(&t, 0, sizeof(t));
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 40000.0f;
        t.cmd[i] = 1.0f;
        t.thrust_n[i] = 10.0f;
        t.v_ax_m_s[i] = 30.0f;
    }
    t.airspeed_m_s = 60.0f;
    t.vbat_v = 25.0f;
    t.ibat_a = 120.0f;
    t.wind_gain = 2.0f;
    return t;
}

static void test_worst_case_ceiling(void) {
    static const uint32_t frames = 4800u; /* 100 мс */
    const uint8_t profiles[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                                 (uint8_t)AS_PROFILE_HIGH};
    const float ceilings[3] = {0.5f, 0.89f, 1.0f};
    fill_worst_case(frames);
    for (uint32_t p = 0; p < 3u; ++p) {
        float ceil_cfg = ceilings[p];
        CHECK(init_cfg(profiles[p], AS_FLAG_NO_SMOOTHING, 1.0f, ceil_cfg, 2u) == MT_OK,
              "init worst-case profile");
        post_buses(s_rl, s_rr, s_el, s_er, s_il, s_ir, frames, 2u, 256u, s_out);
        float peak = max_abs(s_out, (size_t)frames * 2u);
        float expected_ceil = ceil_cfg;
        if (profiles[p] == (uint8_t)AS_PROFILE_HIGH && ceil_cfg > 0.912f) {
            expected_ceil = 0.91202f;
        }
        printf("INFO worst-case profile %u ceil_cfg %.2f -> peak %.5f (profile cap %.5f)\n",
               (unsigned)profiles[p], ceil_cfg, peak, expected_ceil);
        CHECK(all_finite(s_out, (size_t)frames * 2u), "worst-case output finite");
        CHECK(peak <= expected_ceil + 1.5e-5f, "worst-case peak <= effective ceiling");
        CHECK(peak <= ceil_cfg + 1.5e-5f, "worst-case peak <= config ceiling");
        CHECK(peak > 0.2f, "worst-case output audible");
        as_stats st;
        memset(&st, 0, sizeof(st));
        st.struct_size = (uint32_t)sizeof(st);
        as_get_stats(&st);
        CHECK(st.limiter_blocks > 0u, "limiter engaged in worst-case");
        CHECK(st.peak_abs <= ceil_cfg + 1.5e-5f && st.peak_abs > 0.1f,
              "stats peak_abs plausible");
    }

    /* Моно-худший случай: тот же вход через моно-цепочку. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init worst-case mono");
    post_buses(s_rl, NULL, s_el, NULL, s_il, NULL, frames, 1u, 256u, s_out);
    float mono_peak = max_abs(s_out, frames);
    CHECK(all_finite(s_out, frames), "mono worst-case finite");
    CHECK(mono_peak <= 0.89f + 1.5e-5f, "mono worst-case <= ceiling");
    CHECK(mono_peak > 0.2f, "mono worst-case audible");

    /* Публичный as_render: горячая телеметрия + impact + startup/arm для всех профилей. */
    as_telemetry hot = make_hot_tele();
    for (uint32_t p = 0; p < 3u; ++p) {
        CHECK(init_cfg(profiles[p], 0u, 0.8f, 0.5f, 2u) == MT_OK, "init render worst-case");
        as_impact imp;
        memset(&imp, 0, sizeof(imp));
        imp.strength = 1.0f;
        imp.surface = 1u;
        as_event ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = AS_EVENT_STARTUP;
        ev.strength = 1.0f;
        as_push_impact(&imp);
        as_push_event(&ev);
        float worst_peak = 0.0f;
        int ok = 1;
        static float out[256 * 2];
        for (uint32_t b = 0; b < 8u; ++b) {
            as_push_telemetry(&hot);
            as_render(out, 256u, 2u);
            if (!all_finite(out, 256u * 2u)) ok = 0;
            float m = max_abs(out, 256u * 2u);
            if (m > worst_peak) worst_peak = m;
            if (m > 0.5f + 1.0e-5f) ok = 0;
        }
        CHECK(ok == 1, "as_render worst-case finite <= ceiling 0.5");
        CHECK(worst_peak > 0.1f, "as_render worst-case audible");
    }
}

/* ------------------------------------------------------------- profiles/THD */
static void test_profiles_low_medium_high(void) {
    as_post_profile_params lp, mp, hp;
    as_post_profile_params_get((uint8_t)AS_PROFILE_LOW, &lp);
    as_post_profile_params_get((uint8_t)AS_PROFILE_MEDIUM, &mp);
    as_post_profile_params_get((uint8_t)AS_PROFILE_HIGH, &hp);
    CHECK(nearf(lp.hpf_hz, 120.0f, 1e-6f) && nearf(lp.low_shelf_db, 0.0f, 1e-6f) &&
              nearf(lp.peak_db, 0.0f, 1e-6f) && nearf(lp.high_shelf_db, -2.0f, 1e-6f),
          "Low profile EQ params (HPF 120, low shelf 0)");
    CHECK(nearf(lp.sat_amount, 0.0f, 1e-6f) && nearf(lp.comp_ratio, 1.0f, 1e-6f) &&
              nearf(lp.duck_db, 0.0f, 1e-6f),
          "Low profile no sat/comp/sidechain");
    CHECK(nearf(lp.ceiling, 0.89125094f, 1e-5f), "Low profile ceiling -1 dBFS");
    CHECK(nearf(mp.hpf_hz, 180.0f, 1e-6f) && nearf(mp.low_shelf_db, 0.0f, 1e-6f) &&
              nearf(mp.peak_db, 1.5f, 1e-6f) && nearf(mp.high_shelf_db, -3.0f, 1e-6f),
          "Medium profile EQ params (HPF 180, low shelf 0)");
    CHECK(nearf(hp.hpf_hz, 210.0f, 1e-6f) && nearf(hp.low_shelf_db, 0.0f, 1e-6f) &&
              nearf(hp.peak_db, 1.5f, 1e-6f) && nearf(hp.high_shelf_db, -3.0f, 1e-6f),
          "High profile EQ params (HPF 210, low shelf 0)");
    CHECK(nearf(mp.sat_drive, 1.15f, 1e-6f) && nearf(mp.sat_amount, 1.0f, 1e-6f),
          "Medium profile saturation drive 1.15");
    CHECK(nearf(mp.comp_ratio, 2.0f, 1e-6f) && nearf(mp.comp_attack_ms, 5.0f, 1e-6f) &&
              nearf(mp.comp_release_ms, 80.0f, 1e-6f),
          "Medium profile compressor 2:1 5/80");
    CHECK(nearf(mp.duck_db, 3.0f, 1e-6f) && nearf(mp.duck_hold_ms, 80.0f, 1e-6f),
          "Medium sidechain -3 dB / 80 ms");
    CHECK(nearf(hp.sat_drive, 1.2f, 1e-6f) && nearf(hp.comp_ratio, 2.5f, 1e-6f) &&
              nearf(hp.comp_attack_ms, 4.0f, 1e-6f) &&
              nearf(hp.comp_release_ms, 100.0f, 1e-6f),
          "High profile extended comp/sat params");
    CHECK(nearf(hp.duck_db, 6.0f, 1e-6f) && nearf(hp.duck_hold_ms, 100.0f, 1e-6f),
          "High sidechain -6 dB / 100 ms");
    CHECK(nearf(hp.ceiling, 0.91201084f, 1e-5f), "High profile ceiling -0.8 dBFS");

    /* Различия АЧХ на низком уровне (линейный режим): 120 Гц, 1.2 кГц, 10 кГц. */
    static const uint32_t frames = 12000u;
    const uint8_t profiles[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                                 (uint8_t)AS_PROFILE_HIGH};
    const double freqs[3] = {120.0, 1200.0, 10000.0};
    double amp[3][3];
    for (uint32_t fi = 0; fi < 3u; ++fi) {
        gen_tone(s_rl, frames, freqs[fi], 0.01);
        for (uint32_t p = 0; p < 3u; ++p) {
            CHECK(init_cfg(profiles[p], AS_FLAG_NO_SMOOTHING, 1.0f, 0.95f, 1u) == MT_OK,
                  "init profile response");
            post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
            amp[p][fi] = tone_amp(s_out, 6000u, 6000u, freqs[fi]);
        }
    }
    double d_low = db_ratio(amp[1][0] / amp[0][0]);
    double d_peak = db_ratio(amp[1][1] / amp[0][1]);
    double d_high = db_ratio(amp[1][2] / amp[0][2]);
    printf("INFO profile response Low->Medium: 120Hz %+.2f dB, 1.2kHz %+.2f dB, 10kHz %+.2f dB\n",
           d_low, d_peak, d_high);
    /* T-263: Medium (HPF 180, shelf 0) vs Low (HPF 120, shelf 0): на 120 Гц
     * разница от HPF ~ -5.5 дБ (полка +2 дБ снята). */
    CHECK(fabs(d_low + 4.8) < 0.8, "Medium vs Low ~-4.8 dB at 120 Hz (HPF 180 vs 120)");
    CHECK(fabs(d_peak - 1.5) < 0.6, "Medium peak ~+1.5 dB vs Low at 1.2 kHz");
    CHECK(fabs(d_high + 1.0) < 0.7, "Medium high shelf ~1 dB lower than Low at 10 kHz");
    CHECK(amp[0][0] > 0.002 && amp[1][0] > 0.002 && amp[2][0] > 0.002,
          "profile response measurable");

    /* Разные профили дают разные байты выхода на одном и том же сигнале. */
    uint64_t hashes[3] = {0u, 0u, 0u};
    gen_tone(s_rl, frames, 700.0, 0.15);
    for (uint32_t p = 0; p < 3u; ++p) {
        CHECK(init_cfg(profiles[p], AS_FLAG_NO_SMOOTHING, 0.8f, 0.89f, 1u) == MT_OK,
              "init profile hash");
        post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
        hashes[p] = fnv_bytes(1469598103934665603ull, s_out, (size_t)frames * sizeof(float));
    }
    CHECK(hashes[0] != hashes[1], "Low vs Medium output differs");
    CHECK(hashes[1] != hashes[2], "Medium vs High output differs");
    CHECK(hashes[0] != hashes[2], "Low vs High output differs");
}

static double measure_thd(uint8_t profile, double* out_thd_db, double* out_a1) {
    static const uint32_t frames = 36000u; /* 0.75 с */
    static float tone[TEST_MAX_FRAMES];
    gen_tone(tone, frames, 1000.0, 0.25);
    if (init_cfg(profile, 0u, 1.0f, 1.0f, 1u) != MT_OK) return 1.0;
    post_buses(tone, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    const size_t start = 12000u;
    const size_t n = 24000u; /* 0.5 с = 500 периодов 1 кГц */
    double a1 = tone_amp(s_out, start, n, 1000.0);
    double sum2 = 0.0;
    for (int h = 2; h <= 10; ++h) {
        double ah = tone_amp(s_out, start, n, 1000.0 * (double)h);
        sum2 += ah * ah;
    }
    double thd = sqrt(sum2) / (a1 > 0.0 ? a1 : 1.0);
    *out_thd_db = db_ratio(thd);
    *out_a1 = a1;
    return thd;
}

static void test_thd_medium_high(void) {
    const double limit = pow(10.0, -35.0 / 20.0);
    double thd_db, a1;
    double thd_low = measure_thd((uint8_t)AS_PROFILE_LOW, &thd_db, &a1);
    printf("INFO THD Low: %.2f dB (A1 %.4f)\n", thd_db, a1);
    CHECK(a1 > 0.1, "Low THD fundamental present");
    CHECK(thd_low < 1.0e-2, "Low THD low (no saturation)");

    double thd_med = measure_thd((uint8_t)AS_PROFILE_MEDIUM, &thd_db, &a1);
    printf("INFO THD Medium: %.2f dB (A1 %.4f)\n", thd_db, a1);
    CHECK(a1 > 0.05, "Medium THD fundamental present");
    CHECK(thd_med < limit, "Medium THD <= -35 dB");

    double thd_high = measure_thd((uint8_t)AS_PROFILE_HIGH, &thd_db, &a1);
    printf("INFO THD High: %.2f dB (A1 %.4f)\n", thd_db, a1);
    CHECK(a1 > 0.05, "High THD fundamental present");
    CHECK(thd_high < limit, "High THD <= -35 dB");

    /* Спектр: компонента на 20 кГц (вне гармоник 1 кГц до 1/3 Fs) мала. */
    if (init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 1.0f, 1u) == MT_OK) {
        static float tone[TEST_MAX_FRAMES];
        gen_tone(tone, 24000u, 1000.0, 0.25);
        post_buses(tone, NULL, NULL, NULL, NULL, NULL, 24000u, 1u, 256u, s_out);
        double a20k = tone_amp(s_out, 4800u, 19200u, 20000.0);
        double a1k = tone_amp(s_out, 4800u, 19200u, 1000.0);
        printf("INFO spectrum 20 kHz / 1 kHz: %.2f dB\n", db_ratio(a20k / a1k));
        CHECK(a20k < a1k * 0.01, "no significant energy at 20 kHz");
    }
}

/* -------------------------------------------------------------- bypass flag */
static void test_bypass_flag(void) {
    static const uint32_t frames = 4096u;
    gen_tone(s_rl, frames, 120.0, 0.1);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_DISABLE_POSTFX | AS_FLAG_NO_SMOOTHING, 1.0f,
                   0.89f, 1u) == MT_OK,
          "init bypass master 1");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    float max_diff = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        float d = fabsf(s_out[i] - s_rl[i]);
        if (d > max_diff) max_diff = d;
    }
    CHECK(max_diff < 1.0e-6f, "bypass passes input unchanged (master 1)");
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.limiter_blocks == 0u, "bypass does not count limiter blocks");
    CHECK(all_finite(s_out, frames), "bypass output finite");

    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_DISABLE_POSTFX | AS_FLAG_NO_SMOOTHING, 0.5f,
                   0.89f, 1u) == MT_OK,
          "init bypass master 0.5");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    max_diff = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        float d = fabsf(s_out[i] - s_rl[i] * 0.5f);
        if (d > max_diff) max_diff = d;
    }
    CHECK(max_diff < 1.0e-6f, "bypass applies master 0.5 linearly");

    /* Финальный clamp к ceiling сохраняется даже при bypass. */
    gen_tone(s_rl, frames, 120.0, 2.0);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_DISABLE_POSTFX | AS_FLAG_NO_SMOOTHING, 1.0f,
                   0.5f, 1u) == MT_OK,
          "init bypass clamp");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    float peak = max_abs(s_out, frames);
    CHECK(peak <= 0.5f + 1.0e-6f && peak > 0.49f, "bypass final clamp to ceiling 0.5");
    as_get_stats(&st);
    CHECK(st.limiter_blocks == 0u, "bypass clamp not counted as limiter");
    CHECK(all_finite(s_out, frames), "bypass clamp finite");

    /* Включённая цепочка на том же входе меняет сигнал (EQ/сатурация/DC). */
    gen_tone(s_rl, frames, 120.0, 0.1);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 1u) == MT_OK,
          "init enabled compare");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    max_diff = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        float d = fabsf(s_out[i] - s_rl[i]);
        if (d > max_diff) max_diff = d;
    }
    CHECK(max_diff > 1.0e-3f, "enabled postfx differs from input (EQ active)");
}

/* ------------------------------------------------------------------ sidechain */
static void run_sidechain_case(uint8_t profile, uint32_t frames, double* rotor_during,
                               double* event_during, double* rotor_after_hold,
                               double* rotor_recovered) {
    static float event_buf[TEST_MAX_FRAMES];
    const uint32_t ev_start = 4800u;
    const uint32_t ev_len = 4800u; /* 100 мс: 100..200 мс */
    gen_tone(s_rl, frames, 500.0, 0.03);
    zero_buf(event_buf, frames);
    gen_tone(event_buf + ev_start, ev_len, 1000.0, 0.3);

    /* Эталон: только ротор. */
    CHECK(init_cfg(profile, 0u, 1.0f, 0.89f, 1u) == MT_OK, "init sidechain ref");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    double rotor_ref = tone_amp(s_out, 5760u, 1920u, 500.0);

    /* Ротор + событие. */
    CHECK(init_cfg(profile, 0u, 1.0f, 0.89f, 1u) == MT_OK, "init sidechain run");
    post_buses(s_rl, NULL, event_buf, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    double rotor_ev = tone_amp(s_out, 5760u, 1920u, 500.0);
    double ev_amp = tone_amp(s_out, 5760u, 1920u, 1000.0);
    double rotor_hold = tone_amp(s_out, 10080u, 1920u, 500.0); /* +10..30 мс после конца */
    double rotor_rec = tone_amp(s_out, 16320u, 1920u, 500.0);  /* +140..160 мс после конца */
    *rotor_during = rotor_ev / rotor_ref;
    *event_during = ev_amp;
    *rotor_after_hold = rotor_hold / rotor_ref;
    *rotor_recovered = rotor_rec / rotor_ref;
}

static void test_sidechain_priority(void) {
    static const uint32_t frames = 24000u;
    double rd, ed, rh, rr;

    run_sidechain_case((uint8_t)AS_PROFILE_MEDIUM, frames, &rd, &ed, &rh, &rr);
    printf("INFO sidechain Medium: rotor during %.2f dB, event %.3f, hold %.2f dB, recover "
           "%.2f dB\n",
           db_ratio(rd), ed, db_ratio(rh), db_ratio(rr));
    CHECK(fabs(db_ratio(rd) + 3.0) < 0.7, "Medium sidechain ducks rotor ~3 dB");
    CHECK(ed > 0.12, "Medium event audible after compressor");
    CHECK(rh < 0.85, "Medium duck holds after event end");
    CHECK(rr > 0.93, "Medium rotor recovers after hold");

    run_sidechain_case((uint8_t)AS_PROFILE_HIGH, frames, &rd, &ed, &rh, &rr);
    printf("INFO sidechain High: rotor during %.2f dB, event %.3f, hold %.2f dB, recover "
           "%.2f dB\n",
           db_ratio(rd), ed, db_ratio(rh), db_ratio(rr));
    CHECK(fabs(db_ratio(rd) + 6.0) < 0.9, "High sidechain ducks rotor ~6 dB");
    CHECK(ed > 0.12, "High event audible after compressor");
    CHECK(rh < 0.75, "High duck holds after event end");
    CHECK(rr > 0.85, "High rotor recovers after hold");

    run_sidechain_case((uint8_t)AS_PROFILE_LOW, frames, &rd, &ed, &rh, &rr);
    printf("INFO sidechain Low: rotor during %.2f dB, event %.3f\n", db_ratio(rd), ed);
    CHECK(fabs(db_ratio(rd)) < 0.3, "Low has no sidechain ducking");
    CHECK(ed > 0.12, "Low event audible");

    /* Impact-шина тоже триггерит ducking (Medium). */
    static float imp_buf[TEST_MAX_FRAMES];
    gen_tone(s_rl, frames, 500.0, 0.03);
    zero_buf(imp_buf, frames);
    for (uint32_t i = 0; i < 2400u; ++i) {
        double t = (double)i / TEST_FS;
        imp_buf[i] = (float)(0.5 * exp(-t / 0.03) * sin(2.0 * TEST_PI * 90.0 * t));
    }
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init sidechain impact ref");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    double ref = tone_amp(s_out, 1200u, 1920u, 500.0);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init sidechain impact run");
    post_buses(s_rl, NULL, NULL, NULL, imp_buf, NULL, frames, 1u, 256u, s_out);
    double ducked = tone_amp(s_out, 1200u, 1920u, 500.0);
    printf("INFO sidechain impact: rotor %.2f dB\n", db_ratio(ducked / ref));
    CHECK(db_ratio(ducked / ref) < -2.0, "impact bus triggers rotor ducking");

    /* Без событий/ударов sidechain не срабатывает. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init sidechain idle");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, frames, 1u, 256u, s_out);
    CHECK(nearf(as__g.post.last_duck_gain, 1.0f, 1.0e-4f), "sidechain idle when buses empty");
}

/* --------------------------------------------------------------- determinism */
static float det_buf1[20u * 256u * 2u];
static float det_buf2[20u * 256u * 2u];

static as_telemetry make_tele(uint32_t k) {
    as_telemetry t;
    memset(&t, 0, sizeof(t));
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 12000.0f + 150.0f * (float)i + 40.0f * (float)(k % 7u);
        t.cmd[i] = 0.45f + 0.02f * (float)(k % 5u);
        t.thrust_n[i] = 3.0f + 0.1f * (float)i;
        t.v_ax_m_s[i] = 5.0f + 0.2f * (float)(k % 3u);
    }
    t.airspeed_m_s = 12.0f;
    t.vbat_v = 24.0f;
    t.ibat_a = 25.0f;
    t.wind_gain = 0.7f;
    t.contact = 0.05f;
    t.ambient = 0.03f;
    t.tick = (mt_tick_t)k;
    return t;
}

static void run_det_script(float* buf, uint32_t blocks, uint64_t* out_hash) {
    uint64_t h = 1469598103934665603ull;
    for (uint32_t k = 0; k < blocks; ++k) {
        as_telemetry t = make_tele(k);
        as_push_telemetry(&t);
        if (k == 3u) {
            as_impact imp;
            memset(&imp, 0, sizeof(imp));
            imp.strength = 0.8f;
            imp.surface = 1u;
            as_push_impact(&imp);
        }
        if (k == 7u) {
            as_event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = AS_EVENT_ARM;
            ev.strength = 1.0f;
            as_push_event(&ev);
        }
        if (k == 11u) {
            as_event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = AS_EVENT_STARTUP;
            ev.strength = 1.0f;
            as_push_event(&ev);
        }
        as_render(buf + (size_t)k * 256u * 2u, 256u, 2u);
        h = fnv_bytes(h, buf + (size_t)k * 256u * 2u, 256u * 2u * sizeof(float));
    }
    *out_hash = h;
}

static void test_determinism(void) {
    const uint8_t profiles[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                                 (uint8_t)AS_PROFILE_HIGH};
    for (uint32_t p = 0; p < 3u; ++p) {
        CHECK(init_cfg(profiles[p], 0u, 0.8f, 0.89f, 2u) == MT_OK, "init determinism");
        uint64_t h1 = 0u;
        run_det_script(det_buf1, 20u, &h1);
        as_reset();
        uint64_t h2 = 0u;
        run_det_script(det_buf2, 20u, &h2);
        CHECK(h1 == h2, "as_reset + same input => same postfx hash");
        CHECK(memcmp(det_buf1, det_buf2, sizeof(det_buf1)) == 0,
              "as_reset + same input => identical postfx bytes");
        CHECK(all_finite(det_buf1, 20u * 256u * 2u), "determinism run finite");
        CHECK(init_cfg(profiles[p], 0u, 0.8f, 0.89f, 2u) == MT_OK, "reinit determinism");
        uint64_t h3 = 0u;
        run_det_script(det_buf2, 20u, &h3);
        CHECK(h1 == h3, "fresh init same postfx hash");
        CHECK(memcmp(det_buf1, det_buf2, sizeof(det_buf1)) == 0,
              "fresh init identical postfx bytes");
    }

    /* Прямая цепочка (шины rotor/event/impact) тоже детерминирована побайтово. */
    static const uint32_t frames = 12000u;
    gen_tone(s_rl, frames, 800.0, 0.25);
    gen_tone(s_el, frames, 492.4, 0.2);
    zero_buf(s_il, frames);
    for (uint32_t i = 0; i < 960u; ++i) s_il[i] = (float)(0.3 * sin(2.0 * TEST_PI * 90.0 * i / TEST_FS));
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 0.8f, 0.89f, 2u) == MT_OK,
          "init direct determinism 1");
    post_buses(s_rl, s_rl, s_el, s_el, s_il, s_il, frames, 2u, 256u, s_out);
    uint64_t dh1 = fnv_bytes(1469598103934665603ull, s_out, (size_t)frames * 2u * sizeof(float));
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 0.8f, 0.89f, 2u) == MT_OK,
          "init direct determinism 2");
    static float out2[TEST_MAX_FRAMES * 2u];
    post_buses(s_rl, s_rl, s_el, s_el, s_il, s_il, frames, 2u, 256u, out2);
    uint64_t dh2 = fnv_bytes(1469598103934665603ull, out2, (size_t)frames * 2u * sizeof(float));
    CHECK(dh1 == dh2, "direct chain determinism hash");
    CHECK(memcmp(s_out, out2, (size_t)frames * 2u * sizeof(float)) == 0,
          "direct chain determinism bytes");
}

/* ------------------------------------------------------------- anti-zipper */
static void test_anti_zipper(void) {
    static const uint32_t block = 256u;
    static const uint32_t total = 16u * 256u;
    /* Профиль переключается на границе блока; параметры постобработки сглаживаются. */
    gen_tone(s_rl, total, 100.0, 0.3);
    CHECK(init_cfg((uint8_t)AS_PROFILE_LOW, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init anti-zipper profile");
    as_post_mix_in m;
    m.rotor_r = NULL;
    m.event_l = NULL;
    m.event_r = NULL;
    m.impact_l = NULL;
    m.impact_r = NULL;
    uint32_t switch_at = 8u * block;
    for (uint32_t done = 0u; done < switch_at; done += block) {
        m.rotor_l = s_rl + done;
        as__post_process_mix(&as__g, &m, block, 1u, s_out + done);
    }
    float max_interior_before = 0.0f;
    for (uint32_t i = switch_at - block + 1u; i < switch_at; ++i) {
        float d = fabsf(s_out[i] - s_out[i - 1u]);
        if (d > max_interior_before) max_interior_before = d;
    }
    /* Следующий вызов — с профилем Medium (как после as_set_profile на границе блока). */
    as__g.profile_cur = (uint8_t)AS_PROFILE_MEDIUM;
    m.rotor_l = s_rl + switch_at;
    as__post_process_mix(&as__g, &m, block, 1u, s_out + switch_at);
    float boundary_delta = fabsf(s_out[switch_at] - s_out[switch_at - 1u]);
    float max_interior_after = 0.0f;
    for (uint32_t i = switch_at + 1u; i < switch_at + block; ++i) {
        float d = fabsf(s_out[i] - s_out[i - 1u]);
        if (d > max_interior_after) max_interior_after = d;
    }
    /* Досчитываем остаток блоков Medium. */
    uint32_t done = switch_at + block;
    while (done < total) {
        m.rotor_l = s_rl + done;
        as__post_process_mix(&as__g, &m, block, 1u, s_out + done);
        done += block;
    }
    float ref = max_interior_before > max_interior_after ? max_interior_before : max_interior_after;
    printf("INFO anti-zipper profile: boundary %.5f, interior max %.5f\n", boundary_delta, ref);
    CHECK(boundary_delta <= ref * 1.5f + 1.0e-4f, "profile switch has no sample step");
    CHECK(boundary_delta < 0.01f, "profile switch boundary delta below -40 dBFS");
    CHECK(all_finite(s_out, total), "profile switch output finite");

    /* Смена master gain в публичном as_render: плавный ramp без ступеньки на границе. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init anti-zipper master");
    as_telemetry t = make_tele(0u);
    static float out_a[256 * 2];
    static float out_b[256 * 2];
    for (uint32_t b = 0; b < 4u; ++b) {
        as_push_telemetry(&t);
        as_render(out_a, 256u, 2u);
    }
    float prev_block_peak = max_abs(out_a, 256u * 2u);
    float prev_interior = 0.0f;
    for (uint32_t i = 1; i < 256u * 2u; ++i) {
        float d = fabsf(out_a[i] - out_a[i - 1u]);
        if (d > prev_interior) prev_interior = d;
    }
    as_set_master_gain(0.25f);
    as_push_telemetry(&t);
    as_render(out_b, 256u, 2u);
    float boundary = fabsf(out_b[0] - out_a[255u * 2u + 1u]);
    float next_interior = 0.0f;
    for (uint32_t i = 1; i < 256u * 2u; ++i) {
        float d = fabsf(out_b[i] - out_b[i - 1u]);
        if (d > next_interior) next_interior = d;
    }
    float ref2 = prev_interior > next_interior ? prev_interior : next_interior;
    printf("INFO anti-zipper master: boundary %.5f, interior max %.5f, prev peak %.4f\n", boundary,
           ref2, prev_block_peak);
    /* Слои T-256 добавляют широкополосный шум, поэтому natural delta соседних отсчётов
     * может быть заметной; критерий anti-zipper — относительный (нет ступеньки сверх
     * естественного шага сигнала) плюс отсутствие скачка больше пика блока. */
    CHECK(boundary <= ref2 * 1.5f + 1.0e-4f, "master gain change has no boundary step");
    CHECK(boundary < prev_block_peak + 0.01f, "master gain boundary delta bounded by signal peak");
    CHECK(all_finite(out_b, 256u * 2u), "master gain change finite");
    float changed_peak = 0.0f;
    for (uint32_t b = 0; b < 12u; ++b) {
        as_push_telemetry(&t);
        as_render(out_a, 256u, 2u);
        float pk = max_abs(out_a, 256u * 2u);
        if (pk > changed_peak) changed_peak = pk;
    }
    CHECK(changed_peak < prev_block_peak, "master gain change takes effect smoothly");
}

/* --------------------------------------------------------------- mono/stereo */
static void test_mono_stereo(void) {
    static const uint32_t frames = 12000u;
    gen_tone(s_rl, frames, 700.0, 0.2);
    gen_tone(s_el, frames, 492.4, 0.15);

    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 2u) == MT_OK,
          "init stereo");
    post_buses(s_rl, s_rl, s_el, s_el, NULL, NULL, frames, 2u, 256u, s_out);

    /* Панорама: только L ненулевой -> R строго нулевой. */
    zero_buf(s_rr, frames);
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 2u) == MT_OK,
          "init pan isolation");
    post_buses(s_rl, s_rr, NULL, NULL, NULL, NULL, frames, 2u, 256u, s_out);
    int right_silent = 1;
    for (uint32_t i = 0; i < frames; ++i) {
        if (s_out[(size_t)i * 2u + 1u] != 0.0f) right_silent = 0;
    }
    CHECK(right_silent == 1, "stereo has no channel crosstalk");

    /* Моно-выход равен L-каналу стерео при L == R входах. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 2u) == MT_OK,
          "init stereo equal");
    post_buses(s_rl, s_rl, s_el, s_el, NULL, NULL, frames, 2u, 256u, s_out);
    static float stereo_l[TEST_MAX_FRAMES];
    for (uint32_t i = 0; i < frames; ++i) stereo_l[i] = s_out[(size_t)i * 2u];

    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init mono");
    static float sentinel_out[TEST_MAX_FRAMES + 4u];
    memset(sentinel_out, 0x5A, sizeof(sentinel_out));
    sentinel_out[frames] = 12345.0f;
    sentinel_out[frames + 1u] = 12345.0f;
    post_buses(s_rl, NULL, s_el, NULL, NULL, NULL, frames, 1u, 256u, sentinel_out);
    float max_diff = 0.0f;
    for (uint32_t i = 0; i < frames; ++i) {
        float d = fabsf(sentinel_out[i] - stereo_l[i]);
        if (d > max_diff) max_diff = d;
    }
    /* Разница возможна лишь из-за порядка операций max(|L|,|R|) при L==R (должна быть 0). */
    CHECK(max_diff < 1.0e-5f, "mono output equals stereo L with L==R");
    CHECK(max_abs(sentinel_out, frames) > 0.05f, "mono output nonzero");
    CHECK(sentinel_out[frames] == 12345.0f && sentinel_out[frames + 1u] == 12345.0f,
          "mono write does not touch canary");
    /* Прямой вызов с channels=1 не пишет за пределы frames. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
          "init mono bounds");
    static float bound_out[600];
    for (uint32_t i = 0; i < 600u; ++i) bound_out[i] = 12345.0f;
    as_post_mix_in m;
    m.rotor_l = s_rl;
    m.rotor_r = NULL;
    m.event_l = NULL;
    m.event_r = NULL;
    m.impact_l = NULL;
    m.impact_r = NULL;
    as__post_process_mix(&as__g, &m, 256u, 1u, bound_out);
    CHECK(bound_out[256] == 12345.0f && bound_out[599] == 12345.0f,
          "mono write stays within frames");
}

/* --------------------------------------------------------- gain/ceiling edges */
static void test_gain_ceiling_edges(void) {
    static float out1[256];
    zero_buf(s_rl, 256u);
    gen_tone(s_rl, 256u, 500.0, 0.3);

    /* ceiling 0 => 0.89 по умолчанию. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.0f, 1u) == MT_OK,
          "init ceiling 0 -> default");
    CHECK(nearf(as__g.limiter_ceiling, 0.89f, 1e-6f), "ceiling 0 resolves to 0.89");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, 256u, 1u, 256u, out1);
    CHECK(max_abs(out1, 256u) <= 0.89f + 1e-6f, "default ceiling respected");

    /* Минимальный ceiling 0.1 + master 1.5: финальный clamp гарантирует bound. */
    gen_tone(s_rl, 2048u, 400.0, 1.5);
    CHECK(init_cfg((uint8_t)AS_PROFILE_HIGH, AS_FLAG_NO_SMOOTHING, 1.5f, 0.1f, 2u) == MT_OK,
          "init ceiling 0.1 master 1.5");
    post_buses(s_rl, s_rl, NULL, NULL, NULL, NULL, 2048u, 2u, 256u, s_out);
    float peak = max_abs(s_out, 2048u * 2u);
    printf("INFO edge ceiling 0.1 master 1.5: peak %.5f\n", peak);
    CHECK(peak <= 0.1f + 1e-5f, "edge ceiling 0.1 respected");
    CHECK(mt_is_finite(peak) && peak > 0.05f, "edge peak finite and nonzero");

    /* ceiling 1.0 High: лимитер профиля -0.8 dBFS (0.91201), ниже 1.0. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_HIGH, AS_FLAG_NO_SMOOTHING, 1.0f, 1.0f, 1u) == MT_OK,
          "init High ceiling 1.0");
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, 256u, 1u, 256u, out1);
    CHECK(nearf(as__g.post.lim_effective, 0.91201084f, 2e-4f), "High effective ceiling -0.8 dBFS");
    float hot_peak = 0.0f;
    fill_worst_case(2048u);
    CHECK(init_cfg((uint8_t)AS_PROFILE_HIGH, AS_FLAG_NO_SMOOTHING, 1.0f, 1.0f, 2u) == MT_OK,
          "init High worst-case 1.0");
    post_buses(s_rl, s_rr, s_el, s_er, s_il, s_ir, 2048u, 2u, 256u, s_out);
    hot_peak = max_abs(s_out, 2048u * 2u);
    printf("INFO edge High ceiling 1.0: peak %.5f (cap %.5f)\n", hot_peak, 0.91201084f);
    CHECK(hot_peak <= 0.91201084f + 2e-5f, "High worst-case <= -0.8 dBFS cap");
    CHECK(hot_peak > 0.3f, "High worst-case audible");

    /* ceiling 0.89 High: конфиг ограничивает потолок профиля. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_HIGH, AS_FLAG_NO_SMOOTHING, 1.0f, 0.89f, 2u) == MT_OK,
          "init High ceiling 0.89");
    post_buses(s_rl, s_rr, s_el, s_er, s_il, s_ir, 2048u, 2u, 256u, s_out);
    hot_peak = max_abs(s_out, 2048u * 2u);
    CHECK(hot_peak <= 0.89f + 1e-5f, "High honors config ceiling 0.89");
    CHECK(nearf(as__g.post.lim_effective, 0.89f, 1e-4f), "High effective=min(config, profile)");

    /* Master 0 => точная тишина. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 0.0f, 0.89f, 2u) == MT_OK,
          "init master 0");
    gen_tone(s_rl, 512u, 500.0, 0.5);
    post_buses(s_rl, s_rl, s_rl, s_rl, NULL, NULL, 512u, 2u, 256u, s_out);
    CHECK(all_zero(s_out, 512u * 2u), "master 0 gives exact silence");
    CHECK(all_finite(s_out, 512u * 2u), "master 0 finite");

    /* Master 1.5 с ceiling 0.89: выход не превышает ceiling. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING, 1.5f, 0.89f, 1u) == MT_OK,
          "init master 1.5");
    gen_tone(s_rl, 2048u, 500.0, 0.8);
    post_buses(s_rl, NULL, NULL, NULL, NULL, NULL, 2048u, 1u, 256u, s_out);
    peak = max_abs(s_out, 2048u);
    CHECK(peak <= 0.89f + 1e-5f, "master 1.5 still clamped to ceiling");
    CHECK(all_finite(s_out, 2048u), "master 1.5 finite");

    /* Невалидные значения как и раньше отвергаются/санитизируются публичным API. */
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 0.8f, 0.05f, 1u) == MT_ERR_INVALID,
          "ceiling below 0.1 rejected");
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 0.8f, 1.1f, 1u) == MT_ERR_INVALID,
          "ceiling above 1.0 rejected");
}

/* ---------------------------------------------- интеграция шин в as_render */
static void render_tele_blocks(float* out, uint32_t blocks, as_telemetry* t, uint32_t tick0) {
    for (uint32_t b = 0; b < blocks; ++b) {
        t->tick = (mt_tick_t)(tick0 + b + 1u);
        as_push_telemetry(t);
        as_render(out + (size_t)b * 256u, 256u, 1u);
    }
}

static void test_render_bus_integration(void) {
    /* Реальные шины T-256 в as_render: ротор 10000 rpm, B=3 => f_bp=500 Гц (Medium);
     * AS_EVENT_ARM (Bluejay 661.5 Гц) и as_trigger_beeper(2700 Гц) идут в event-шину,
     * удар — в impact-шину; sidechain Medium дует ротор на ~3 дБ. */
    static float pre[40u * 256u];
    static float post[40u * 256u];
    static float discard[64u * 256u];
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL;
    CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, flags, 0.8f, 0.89f, 1u) == MT_OK,
          "init as_render bus integration");
    as_telemetry t;
    memset(&t, 0, sizeof(t));
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 10000.0f;
        t.cmd[i] = 0.4f;
        t.thrust_n[i] = 2.0f;
        t.v_ax_m_s[i] = 5.0f;
    }
    t.airspeed_m_s = 5.0f;
    t.vbat_v = 24.0f;
    t.ibat_a = 20.0f;
    t.wind_gain = 0.2f;

    render_tele_blocks(discard, 40u, &t, 0u);
    render_tele_blocks(pre, 40u, &t, 40u);
    double ref = tone_amp(pre, 40u * 256u - 1920u, 1920u, 500.0);
    CHECK(ref > 0.002, "as_render rotor bus audible at 500 Hz");

    /* ARM-событие (event-шина): ducking ротора + тон события 661.5 Гц. */
    as_event arm;
    memset(&arm, 0, sizeof(arm));
    arm.type = AS_EVENT_ARM;
    arm.strength = 1.0f;
    arm.tick = 100u;
    as_push_event(&arm);
    render_tele_blocks(post, 40u, &t, 80u);
    double rotor_arm = tone_amp(post, 960u, 1920u, 500.0);
    double ev_arm = tone_amp(post, 960u, 1920u, 661.5);
    double arm_db = db_ratio(rotor_arm / ref);
    printf("INFO as_render ARM: rotor %.2f dB, event %.4f (ref %.4f)\n", arm_db, ev_arm, ref);
    CHECK(arm_db < -1.8 && arm_db > -5.0, "as_render ARM event ducks rotor ~3 dB");
    CHECK(ev_arm > 0.003, "as_render ARM event audible on event bus");

    /* Восстановление после hold (событие ~66 мс + hold 80 мс + release). */
    render_tele_blocks(discard, 60u, &t, 120u); /* ещё 320 мс */
    render_tele_blocks(pre, 40u, &t, 180u);
    double ref2 = tone_amp(pre, 40u * 256u - 1920u, 1920u, 500.0);
    CHECK(fabs(db_ratio(ref2 / ref)) < 2.0, "as_render rotor recovers after event hold");

    /* FC buzzer (as_trigger_beeper -> event-шина). */
    as_trigger_beeper(2700u, 150u);
    render_tele_blocks(post, 40u, &t, 240u);
    double rotor_buzz = tone_amp(post, 960u, 1920u, 500.0);
    double buzz_amp = tone_amp(post, 960u, 1920u, 2700.0);
    double buzz_db = db_ratio(rotor_buzz / ref2);
    printf("INFO as_render buzzer: rotor %.2f dB, buzzer %.4f\n", buzz_db, buzz_amp);
    CHECK(buzz_db < -1.8 && buzz_db > -5.0, "as_render buzzer ducks rotor ~3 dB");
    CHECK(buzz_amp > 0.01, "as_render buzzer audible on event bus");

    /* Удар (as_push_impact -> impact-шина): ducking ротора. */
    render_tele_blocks(discard, 60u, &t, 280u);
    render_tele_blocks(pre, 40u, &t, 340u);
    double ref3 = tone_amp(pre, 40u * 256u - 1920u, 1920u, 500.0);
    as_impact imp;
    memset(&imp, 0, sizeof(imp));
    imp.strength = 0.8f;
    imp.surface = 0u;
    imp.pos_frd[0] = 0.1f;
    imp.pos_frd[1] = 0.1f;
    imp.pos_frd[2] = 0.0f;
    as_push_impact(&imp);
    render_tele_blocks(post, 40u, &t, 400u);
    double rotor_imp = tone_amp(post, 960u, 1920u, 500.0);
    float imp_peak = max_abs_range(post, 0u, 9600u);
    double imp_db = db_ratio(rotor_imp / ref3);
    printf("INFO as_render impact: rotor %.2f dB, impact peak %.4f\n", imp_db, imp_peak);
    CHECK(imp_db < -1.5 && imp_db > -5.5, "as_render impact bus ducks rotor");
    CHECK(imp_peak > 0.005f, "as_render impact audible on impact bus");
}

/* ------------------------------------------------- T-261: alias sweep postfx */
static double post_alias_sweep_energy(uint32_t single_rate) {
    static const double freqs[4] = {11000.0, 13000.0, 15000.0, 17000.0};
    static float in[12000];
    static float out[12000];
    double sum = 0.0;
    for (uint32_t k = 0; k < 4u; ++k) {
        CHECK(init_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u, 1.0f, 0.89f, 1u) == MT_OK,
              "init post alias sweep");
        if (single_rate) as__g.post_os_cur = 1u;
        gen_tone(in, 12000u, freqs[k], 0.35);
        zero_buf(out, 12000u);
        post_buses(in, NULL, NULL, NULL, NULL, NULL, 12000u, 1u, 256u, out);
        CHECK(all_finite(out, 12000u), "post alias sweep finite");
        double f3 = 3.0 * freqs[k];
        if (f3 > 24000.0) f3 = fabs(48000.0 - f3);
        double a = tone_amp(out, 4096u, 4800u, f3);
        printf("  post sweep %s f=%.0f alias=%.0f amp=%.6g\n", single_rate ? "x1" : "x2",
               freqs[k], f3, a);
        sum += a * a;
    }
    return sum;
}

static void test_post_nonlinear_alias_sweep(void) {
    double e1 = post_alias_sweep_energy(1u);
    double e2 = post_alias_sweep_energy(0u);
    printf("Postfx alias sweep: x1=%.3g x2=%.3g ratio=%.4f\n", e1, e2,
           (e1 > 0.0) ? e2 / e1 : 0.0);
    CHECK(e1 > 1.0e-10, "postfx single-rate alias measurable");
    CHECK(e2 < e1 * 0.2, "postfx x2 oversampling suppresses nonlinear alias");
}

/* ------------------------------------------------------------------ CPU bench */
static void test_bench(void) {
    static const uint32_t blocks = 2000u;
    const uint8_t profiles[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                                 (uint8_t)AS_PROFILE_HIGH};
    const char* names[3] = {"Low", "Medium", "High"};
    static float in_l[256];
    static float in_r[256];
    static float out[256 * 2];
    gen_tone(in_l, 256u, 1000.0, 0.2);
    gen_tone(in_r, 256u, 800.0, 0.2);
    for (uint32_t p = 0; p < 3u; ++p) {
        CHECK(init_cfg(profiles[p], 0u, 0.8f, 0.89f, 2u) == MT_OK, "init bench");
        as_post_mix_in m;
        m.rotor_l = in_l;
        m.rotor_r = in_r;
        m.event_l = NULL;
        m.event_r = NULL;
        m.impact_l = NULL;
        m.impact_r = NULL;
        clock_t t0 = clock();
        for (uint32_t b = 0; b < blocks; ++b) {
            as__post_process_mix(&as__g, &m, 256u, 2u, out);
        }
        clock_t t1 = clock();
        double sec = (double)(t1 - t0) / (double)CLOCKS_PER_SEC;
        double us_block = (sec * 1.0e6) / (double)blocks;
        double us_frame = us_block / 256.0;
        double budget = 256.0 / 48.0; /* 5.333 мс */
        printf("BENCH audio_post %s: %.2f us/block, %.4f us/frame, %.2f%% of block budget "
               "(2000 blocks x 256, stereo)\n",
               names[p], us_block, us_frame, 100.0 * (us_block * 1.0e-6 * 1.0e3) / budget);
        CHECK(sec >= 0.0, "bench time non-negative");
        CHECK(all_finite(out, 256u * 2u), "bench output finite");
    }
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    CHECK(st.cpu_load == 0.0f && st.max_block_us == 0.0f,
          "cpu_load/max_block_us remain 0 (no wall-clock in render)");
}

int main(void) {
    test_filter_design_response();
    test_tanh_fast();
    test_compressor_static_curve();
    test_compressor_attack_release();
    test_linked_stereo();
    test_worst_case_ceiling();
    test_profiles_low_medium_high();
    test_thd_medium_high();
    test_bypass_flag();
    test_sidechain_priority();
    test_determinism();
    test_anti_zipper();
    test_mono_stereo();
    test_gain_ceiling_edges();
    test_render_bus_integration();
    test_post_nonlinear_alias_sweep();
    test_bench();
    as_shutdown();
    if (fails != 0) {
        printf("test_audio_post: %d FAIL, %d checks\n", fails, checks);
        return 1;
    }
    printf("test_audio_post: OK (%d checks)\n", checks);
    return 0;
}

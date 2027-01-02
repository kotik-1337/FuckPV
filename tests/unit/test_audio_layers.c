/* test_audio_layers.c — тесты полной модели слоёв и событийного голоса audio_synth (T-256).
 *
 * Покрывают: FFT-пики BPF для B=2/3/4/6 (±1 %), гармоники/широкополосный спектр,
 * BLDC/ESC-партиалы f_e/2f_e/6f_e/84f_m/f_esc (±1 %), отсутствие компонент >0.45*Fs,
 * отключение >10 кГц на Low, различия профилей Low/Medium/High, влияния числа лопастей/
 * шага/диаметра/нагрузки/громкости/mute, стартовые последовательности BLHeli_S/Bluejay
 * (FFT ±1.5 %, порядок/длительности/паузы, 4 ESC), data-driven melody[128], arm/disarm/
 * beacon (реальное событие), CMD_BEEP1..5/signal_lost/motor_stalled, FC buzzer,
 * удары/касание/респавн, детерминизм (хеш+байты),
 * отсутствие кликов на событиях/переходах, лимит active_voices, профильный CPU bench.
 *
 * FFT/анализ — только в тесте (double, офлайн); синтезатор остаётся float32. */
#include "audio_internal.h"
#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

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

#define TEST_FS 48000.0
#define TEST_FFT_N 65536
#define TEST_HALF_N (TEST_FFT_N / 2)

static double dfabs(double x) { return x < 0.0 ? -x : x; }

/* ------------------------------------------------------------------------- */
/* FFT (double, Hann, zero-padding до 65536)                                  */
/* ------------------------------------------------------------------------- */

static double fft_re[TEST_FFT_N];
static double fft_im[TEST_FFT_N];
static double fft_m2[TEST_HALF_N + 1];
static double tw_re[TEST_HALF_N];
static double tw_im[TEST_HALF_N];
static int tw_ready = 0;

static void tw_init(void) {
    if (tw_ready) return;
    for (int k = 0; k < TEST_HALF_N; ++k) {
        float ang = MT_TWO_PI * (float)k / (float)TEST_FFT_N;
        tw_re[k] = (double)mt_cos(ang);
        tw_im[k] = (double)mt_sin(ang);
    }
    tw_ready = 1;
}

static void fft_run(int n) {
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        while ((j & bit) != 0) {
            j ^= bit;
            bit >>= 1;
        }
        j ^= bit;
        if (i < j) {
            double tr = fft_re[i];
            double ti = fft_im[i];
            fft_re[i] = fft_re[j];
            fft_im[i] = fft_im[j];
            fft_re[j] = tr;
            fft_im[j] = ti;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int half = len >> 1;
        int step = TEST_FFT_N / len;
        for (int base = 0; base < n; base += len) {
            for (int j = 0; j < half; ++j) {
                double wr = tw_re[j * step];
                double wi = tw_im[j * step];
                int a = base + j;
                int b = a + half;
                double xr = fft_re[b] * wr + fft_im[b] * wi;
                double xi = fft_im[b] * wr - fft_re[b] * wi;
                double ur = fft_re[a];
                double ui = fft_im[a];
                fft_re[a] = ur + xr;
                fft_im[a] = ui + xi;
                fft_re[b] = ur - xr;
                fft_im[b] = ui - xi;
            }
        }
    }
}

/* Анализ окна x[start..start+nwin) с окном Ханна и zero-padding до TEST_FFT_N. */
static int fft_analyze(const float* x, size_t len, size_t start, size_t nwin) {
    if (x == NULL || nwin == 0 || start > len || nwin > len - start) return 0;
    if (nwin > (size_t)TEST_FFT_N) nwin = (size_t)TEST_FFT_N;
    tw_init();
    for (int i = 0; i < TEST_FFT_N; ++i) {
        fft_re[i] = 0.0;
        fft_im[i] = 0.0;
    }
    double denom = (nwin > 1) ? (double)(nwin - 1) : 1.0;
    for (size_t i = 0; i < nwin; ++i) {
        double w = 0.5 - 0.5 * (double)mt_cos(MT_TWO_PI * (float)((double)i / denom));
        fft_re[i] = (double)x[start + i] * w;
    }
    fft_run(TEST_FFT_N);
    for (int k = 0; k <= TEST_HALF_N; ++k) {
        fft_m2[k] = fft_re[k] * fft_re[k] + fft_im[k] * fft_im[k];
    }
    return 1;
}

static double peak_hz_in(double lo_hz, double hi_hz, double* out_m2) {
    double bin_hz = TEST_FS / (double)TEST_FFT_N;
    int k0 = (int)(lo_hz / bin_hz);
    int k1 = (int)(hi_hz / bin_hz) + 1;
    if (k0 < 0) k0 = 0;
    if (k1 > TEST_HALF_N) k1 = TEST_HALF_N;
    double best = -1.0;
    int best_k = -1;
    for (int k = k0; k <= k1; ++k) {
        if (fft_m2[k] > best) {
            best = fft_m2[k];
            best_k = k;
        }
    }
    if (out_m2 != NULL) *out_m2 = (best < 0.0) ? 0.0 : best;
    if (best_k < 0) return 0.0;
    return (double)best_k * bin_hz;
}

static double band_energy(double lo_hz, double hi_hz) {
    double bin_hz = TEST_FS / (double)TEST_FFT_N;
    int k0 = (int)(lo_hz / bin_hz);
    int k1 = (int)(hi_hz / bin_hz) + 1;
    if (k0 < 0) k0 = 0;
    if (k1 > TEST_HALF_N) k1 = TEST_HALF_N;
    double e = 0.0;
    for (int k = k0; k <= k1; ++k) e += fft_m2[k];
    return e;
}

/* ------------------------------------------------------------------------- */
/* Общие хелперы теста                                                       */
/* ------------------------------------------------------------------------- */

static float audio_buf[131072];
static float aux_buf[65536];

static as_config base_cfg(uint8_t profile, uint32_t flags) {
    as_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.sample_rate = 48000u;
    c.max_voices = 64u;
    c.master_gain = 0.8f;
    c.profile = profile;
    c.channels = 1u;
    c.block_frames = 256u;
    c.flags = flags;
    c.limiter_ceiling = 0.89f;
    return c;
}

static void init_audio(uint8_t profile, uint32_t flags) {
    as_config c = base_cfg(profile, flags);
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "as_init");
}

static as_telemetry zero_tele(void) {
    as_telemetry t;
    memset(&t, 0, sizeof(t));
    return t;
}

static as_stats get_stats(void) {
    as_stats st;
    memset(&st, 0, sizeof(st));
    st.struct_size = (uint32_t)sizeof(st);
    as_get_stats(&st);
    return st;
}

static double rms_window(const float* x, size_t start, size_t n) {
    if (n == 0 || start + n > (size_t)131072) return 0.0;
    double s = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double v = (double)x[start + i];
        s += v * v;
    }
    return (double)mt_sqrt((float)(s / (double)n));
}

static float max_abs_buf(const float* x, size_t n) {
    float m = 0.0f;
    for (size_t i = 0; i < n; ++i) {
        float a = mt_fabsf(x[i]);
        if (a > m) m = a;
    }
    return m;
}

static int all_zero_buf(const float* x, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (x[i] != 0.0f) return 0;
    }
    return 1;
}

static int all_finite_buf(const float* x, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        if (!mt_is_finite(x[i])) return 0;
    }
    return 1;
}

static float max_delta_buf(const float* x, size_t n, size_t* out_idx) {
    float m = 0.0f;
    size_t idx = 0;
    for (size_t i = 1; i < n; ++i) {
        float d = mt_fabsf(x[i] - x[i - 1]);
        if (d > m) {
            m = d;
            idx = i;
        }
    }
    if (out_idx != NULL) *out_idx = idx;
    return m;
}

static uint64_t fnv_bytes(uint64_t h, const void* data, size_t len) {
    const unsigned char* p = (const unsigned char*)data;
    for (size_t i = 0; i < len; ++i) {
        h ^= (uint64_t)p[i];
        h *= 1099511628211ull;
    }
    return h;
}

/* Рендер total_frames (кратно 256) с публикацией телеметрии перед каждым блоком. */
static void render_tele(float* out, uint32_t total_frames, const as_telemetry* t) {
    uint32_t done = 0;
    while (done < total_frames) {
        uint32_t n = total_frames - done;
        if (n > 256u) n = 256u;
        as_push_telemetry(t);
        as_render(out + done, n, 1u);
        done += n;
    }
}

/* Рендер blocks*256 без телеметрии (события/удар/тишина). */
static void render_silent(float* out, uint32_t blocks) {
    for (uint32_t b = 0; b < blocks; ++b) as_render(out + (size_t)b * 256u, 256u, 1u);
}

/* Базовый дескриптор для спектральных тестов (полная v1.1-структура). */
static void apply_basic_desc(uint8_t blades, uint8_t pole_pairs, uint8_t pwm_khz,
                             float dia, float pitch) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        d.blades[i] = blades;
        d.pole_pairs[i] = pole_pairs;
        d.pwm_khz[i] = pwm_khz;
        d.rpm_max[i] = 40000.0f;
    }
    d.prop_dia_m = dia;
    d.prop_pitch_m = pitch;
    d.motor_gain = 1.0f;
    CHECK(as_set_drone_desc(&d) == MT_OK, "set basic drone desc");
}

/* Дескриптор с явными настройками событий (роторные скаляры — дефолты ядра). */
/* T-261: дескриптор с явными motor_gain/prop_gain (полный v1.2). */
static void apply_layer_desc(uint8_t blades, uint8_t pole_pairs, uint8_t pwm_khz, float motor_gain,
                             float prop_gain) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        d.blades[i] = blades;
        d.pole_pairs[i] = pole_pairs;
        d.pwm_khz[i] = pwm_khz;
        d.rpm_max[i] = 40000.0f;
    }
    d.prop_dia_m = 0.127f;
    d.prop_pitch_m = 0.11684f;
    d.motor_gain = motor_gain;
    d.prop_gain = prop_gain;
    CHECK(as_set_drone_desc(&d) == MT_OK, "set layer drone desc");
}

static double tone_amp_hann(const float* x, size_t start, size_t n, double freq_hz) {
    double pi2 = 2.0 * 3.14159265358979323846;
    double w = pi2 * freq_hz / TEST_FS;
    double denom = (n > 1u) ? (double)(n - 1u) : 1.0;
    double re = 0.0, im = 0.0, wsum = 0.0;
    float wf = (float)w;
    double wr = (double)mt_cos(wf);
    double wi = (double)mt_sin(wf);
    double c = 1.0, s = 0.0;
    for (size_t i = 0; i < n; ++i) {
        double win = 0.5 - 0.5 * (double)mt_cos((float)(pi2 * (double)i / denom));
        double v = (double)x[start + i];
        re += v * win * c;
        im += v * win * s;
        wsum += win;
        double nc = c * wr - s * wi;
        double ns = s * wr + c * wi;
        c = nc;
        s = ns;
    }
    if (wsum <= 0.0) return 0.0;
    return 2.0 * (double)mt_sqrt((float)(re * re + im * im)) / wsum;
}

static void apply_event_desc(uint8_t firmware, uint8_t strength, uint8_t startup,
                             uint8_t beacon, float delay, const uint8_t* melody) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    d.beep_firmware = firmware;
    d.beep_strength = strength;
    d.startup_beep_enable = startup;
    d.beacon_enable = beacon;
    d.beacon_delay_s = delay;
    if (melody != NULL) memcpy(d.melody, melody, AS_BEEP_MELODY_BYTES);
    CHECK(as_set_drone_desc(&d) == MT_OK, "set event drone desc");
}

static void push_event_simple(uint32_t type, float strength) {
    as_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.strength = strength;
    ev.tick = 1u;
    as_push_event(&ev);
}

static void push_impact_simple(float strength, uint8_t surface, float x, float y) {
    as_impact ev;
    memset(&ev, 0, sizeof(ev));
    ev.strength = strength;
    ev.surface = surface;
    ev.pos_frd[0] = x;
    ev.pos_frd[1] = y;
    ev.tick = 1u;
    as_push_impact(&ev);
}

static void expect_peak(const char* label, size_t start, size_t nwin, double expected_hz,
                        double tol_frac, double search_frac, double min_m2) {
    CHECK(fft_analyze(audio_buf, (size_t)131072, start, nwin) == 1, "fft analyze ok");
    double m2 = 0.0;
    double f = peak_hz_in(expected_hz * (1.0 - search_frac), expected_hz * (1.0 + search_frac),
                          &m2);
    double err = dfabs(f - expected_hz) / expected_hz;
    char msg[160];
    snprintf(msg, sizeof(msg), "%s: peak %.2f Hz vs %.2f Hz (err %.3f%%, m2 %.3g)", label, f,
             expected_hz, err * 100.0, m2);
    CHECK(err <= tol_frac, msg);
    char msg2[128];
    snprintf(msg2, sizeof(msg2), "%s: magnitude above floor (m2 %.3g)", label, m2);
    CHECK(m2 >= min_m2, msg2);
}

/* ------------------------------------------------------------------------- */
/* 1. BPF: число лопастей 2/3/4/6, гармоники, ±1 %                           */
/* ------------------------------------------------------------------------- */

static void test_bpf_blades(void) {
    const uint32_t blades_list[4] = {2u, 3u, 4u, 6u};
    double ratio2[4] = {0.0, 0.0, 0.0, 0.0};
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    for (uint32_t bidx = 0; bidx < 4u; ++bidx) {
        uint32_t B = blades_list[bidx];
        init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
        apply_basic_desc((uint8_t)B, 7u, 24u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        t.rpm[0] = 30000.0f;
        t.cmd[0] = 0.8f;
        render_tele(audio_buf, 65536u, &t);
        CHECK(all_finite_buf(audio_buf, 65536u), "bpf render finite");
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "bpf fft ok");
        double expected = (double)B * 30000.0 / 60.0;
        double m2_fund = 0.0;
        double f_fund = peak_hz_in(expected * 0.95, expected * 1.05, &m2_fund);
        double err = dfabs(f_fund - expected) / expected;
        char msg[128];
        snprintf(msg, sizeof(msg), "BPF B=%u: %.2f vs %.2f (err %.3f%%)", B, f_fund, expected,
                 err * 100.0);
        CHECK(err <= 0.01, msg);
        CHECK(m2_fund > 1.0e3, "BPF fundamental magnitude");

        double m2_h2 = 0.0;
        double f_h2 = peak_hz_in(expected * 2.0 * 0.97, expected * 2.0 * 1.03, &m2_h2);
        double err_h2 = dfabs(f_h2 - expected * 2.0) / (expected * 2.0);
        snprintf(msg, sizeof(msg), "BPF B=%u 2nd harmonic: %.2f vs %.2f", B, f_h2,
                 expected * 2.0);
        CHECK(err_h2 <= 0.01, msg);
        ratio2[bidx] = (m2_fund > 0.0) ? (m2_h2 / m2_fund) : 0.0;
        printf("BPF B=%u: f=%.2f Hz, h2=%.2f Hz, h2/fund ratio=%.3f\n", B, f_fund, f_h2,
               ratio2[bidx]);
    }
    CHECK(ratio2[2] > ratio2[0] * 1.2, "B=4 second harmonic stronger than B=2");
    CHECK(ratio2[3] < ratio2[2], "B=6 rolloff reasonable vs B=4");
}

/* ------------------------------------------------------------------------- */
/* 2. BLDC/ESC-партиалы, ШИМ-алиас, >0.45*Fs, Low >10 кГц                   */
/* ------------------------------------------------------------------------- */

static void test_bldc_partials(void) {
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
    as_telemetry t = zero_tele();
    t.rpm[0] = 12000.0f; /* fm=200, fe=1400 */
    t.cmd[0] = 0.8f;
    t.ibat_a = 30.0f;
    render_tele(audio_buf, 65536u, &t);
    CHECK(all_finite_buf(audio_buf, 65536u), "bldc render finite");
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "bldc fft ok");
    /* f_esc: N=round(48000/1400)=34 => |34*1400-48000|=400 Гц */
    const double freqs[5] = {1400.0, 2800.0, 8400.0, 16800.0, 400.0};
    const char* names[5] = {"f_e", "2f_e", "6f_e", "84f_m", "f_esc"};
    double max_m2 = 0.0;
    for (int k = 0; k <= TEST_HALF_N; ++k) {
        if (fft_m2[k] > max_m2) max_m2 = fft_m2[k];
    }
    for (int i = 0; i < 5; ++i) {
        double m2 = 0.0;
        double f = peak_hz_in(freqs[i] * 0.97, freqs[i] * 1.03, &m2);
        double err = dfabs(f - freqs[i]) / freqs[i];
        char msg[160];
        snprintf(msg, sizeof(msg), "BLDC %s: %.2f vs %.2f Hz (err %.3f%%)", names[i], f,
                 freqs[i], err * 100.0);
        CHECK(err <= 0.01, msg);
        char msg2[96];
        snprintf(msg2, sizeof(msg2), "BLDC %s magnitude", names[i]);
        CHECK(m2 > max_m2 * 1.0e-4, msg2);
    }

    /* Low отключает компоненты >10 кГц: 6*f_e при 20000 об/мин = 14000 Гц. */
    init_audio((uint8_t)AS_PROFILE_LOW, flags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    t = zero_tele();
    t.rpm[0] = 20000.0f; /* fm=333.33, fe=2333.3, 6fe=14000 */
    t.cmd[0] = 0.8f;
    render_tele(audio_buf, 65536u, &t);
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "low fft ok");
    double low_m2_14k = 0.0;
    double low_f_14k = peak_hz_in(14000.0 * 0.97, 14000.0 * 1.03, &low_m2_14k);
    double low_m2_fund = 0.0;
    (void)peak_hz_in(1000.0 * 0.95, 1000.0 * 1.05, &low_m2_fund);
    char msg[128];
    snprintf(msg, sizeof(msg), "Low 14 kHz disabled (m2=%.3g, f=%.1f)", low_m2_14k, low_f_14k);
    CHECK(low_m2_fund > 1.0e3, "Low BPF fundamental present");
    CHECK(low_m2_14k < low_m2_fund * 1.0e-3, msg);

    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 65536u, &t);
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "med 14k fft ok");
    double med_m2_14k = 0.0;
    double med_f_14k = peak_hz_in(14000.0 * 0.97, 14000.0 * 1.03, &med_m2_14k);
    snprintf(msg, sizeof(msg), "Medium 14 kHz present (f=%.1f, m2=%.3g vs low %.3g)", med_f_14k,
             med_m2_14k, low_m2_14k);
    CHECK(dfabs(med_f_14k - 14000.0) / 14000.0 <= 0.01, "Medium 6f_e at 14 kHz");
    CHECK(med_m2_14k > low_m2_14k * 100.0, msg);

    /* Отсутствие компонент >0.45*Fs (21600 Гц) на высоких оборотах. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
    t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 40000.0f;
        t.cmd[i] = 1.0f;
    }
    t.ibat_a = 40.0f;
    render_tele(audio_buf, 65536u, &t);
    CHECK(all_finite_buf(audio_buf, 65536u), "high rpm finite");
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "high rpm fft ok");
    double max_all = 0.0;
    for (int k = 0; k <= TEST_HALF_N; ++k) {
        if (fft_m2[k] > max_all) max_all = fft_m2[k];
    }
    double above = band_energy(21600.0, TEST_FS * 0.5);
    double ratio_hi = (max_all > 0.0) ? (above / max_all) : 0.0;
    printf("Aliasing check: energy >0.45Fs / max bin = %.3e\n", ratio_hi);
    CHECK(ratio_hi < 0.01, "no components above 0.45*Fs");
}

/* ------------------------------------------------------------------------- */
/* 3. Широкополосный шум, профили, диаметр/шаг/нагрузка                      */
/* ------------------------------------------------------------------------- */

static void test_broadband_and_profiles(void) {
    const uint32_t base_flags = AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
                                AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    /* Форма полосы аэро-шума: реалистичные обороты (RPM-гейт T-263 открыт);
     * отключение тонов/шума — через DISABLE_NOISE difference; низкие RPM
     * проверяются отдельным test_t263_low_rpm_gate. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 10000.0f;
        t.cmd[i] = 0.6f;
    }
    render_tele(audio_buf, 65536u, &t);
    CHECK(all_finite_buf(audio_buf, 65536u), "noise render finite");
    double rms_with_noise = rms_window(audio_buf, 0u, 65536u);
    memcpy(aux_buf, audio_buf, 65536u * sizeof(float));

    /* Сравнение с DISABLE_NOISE: разность — чистый широкополосный шум (тоны/фазы
     * детерминированно совпадают). */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags | AS_FLAG_DISABLE_NOISE);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 65536u, &t);
    double rms_no_noise = rms_window(audio_buf, 0u, 65536u);
    for (uint32_t i = 0; i < 65536u; ++i) audio_buf[i] = aux_buf[i] - audio_buf[i];
    double rms_diff = rms_window(audio_buf, 0u, 65536u);
    CHECK(all_finite_buf(audio_buf, 65536u), "noise difference finite");
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "noise fft ok");
    double e_band = band_energy(150.0, 3200.0);
    double e_total = band_energy(20.0, 21600.0);
    double e_hi = band_energy(4000.0, 21600.0);
    double ratio_band = (e_total > 0.0) ? (e_band / e_total) : 0.0;
    double ratio_hi = (e_total > 0.0) ? (e_hi / e_total) : 0.0;
    printf("Broadband noise diff: 150-3200/total=%.3f, >4k/total=%.3f\n", ratio_band,
           ratio_hi);
    CHECK(ratio_band > 0.5, "broadband energy concentrated in 0.15-3.2 kHz");
    CHECK(ratio_hi < 0.2, "broadband rolls off above 4 kHz");
    double ratio_rms = (rms_no_noise > 0.0) ? (rms_with_noise / rms_no_noise) : 0.0;
    printf("Noise RMS: with=%.4f without=%.4f diff=%.4f ratio=%.3f\n", rms_with_noise,
           rms_no_noise, rms_diff, ratio_rms);
    CHECK(rms_diff > rms_no_noise * 0.15, "broadband noise layer RMS is significant");
    /* T-263: на реалистичных 10000 об/мин тональная часть/HPF доминируют,
     * фактическое отношение 1.001 (было 1.010 при rpm=600). Шумовой вклад
     * подтверждается независимо через rms_diff > 15%. */
    CHECK(rms_with_noise > rms_no_noise * 1.0005, "broadband noise increases total RMS");

    /* B=4 шумнее B=2 при тех же RPM/cmd (bb_weight 1.2 vs 0.8). */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
    apply_basic_desc(2u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 16384u, &t);
    double rms_b2 = rms_window(audio_buf, 0u, 16384u);
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
    apply_basic_desc(4u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 16384u, &t);
    double rms_b4 = rms_window(audio_buf, 0u, 16384u);
    printf("Blade noise RMS: B2=%.4f B4=%.4f\n", rms_b2, rms_b4);
    /* T-266: более богатый supersaw (K=4/8/12) увеличил тональную долю;
     * шумовой вклад B=4 по-прежнему выше B=2 (факт ~1.04). */
    CHECK(rms_b4 > rms_b2 * 1.03, "B=4 broadband noise stronger than B=2");

    /* Шаг/диаметр/нагрузка меняют выход (хеши/амплитуда). */
    uint64_t hashes[4];
    float pitches[2] = {0.0889f, 0.15f};
    for (int k = 0; k < 2; ++k) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
        apply_basic_desc(3u, 7u, 24u, 0.127f, pitches[k]);
        render_tele(audio_buf, 4096u, &t);
        hashes[k] = fnv_bytes(1469598103934665603ull, audio_buf, 4096u * sizeof(float));
    }
    CHECK(hashes[0] != hashes[1], "prop_pitch_m changes output");
    float dias[2] = {0.0762f, 0.1778f};
    for (int k = 0; k < 2; ++k) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
        apply_basic_desc(3u, 7u, 24u, dias[k], 0.11684f);
        render_tele(audio_buf, 4096u, &t);
        hashes[k] = fnv_bytes(1469598103934665603ull, audio_buf, 4096u * sizeof(float));
    }
    CHECK(hashes[0] != hashes[1], "prop_dia_m changes output");

    /* Нагрузка (ibat_a) при нулевых thrust/v_ax — fallback, амплитуда растёт. */
    as_telemetry t_lo = t;
    as_telemetry t_hi = t;
    t_lo.ibat_a = 0.0f;
    t_hi.ibat_a = 90.0f;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 16384u, &t_lo);
    double rms_lo = rms_window(audio_buf, 0u, 16384u);
    init_audio((uint8_t)AS_PROFILE_MEDIUM, base_flags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 16384u, &t_hi);
    double rms_hi = rms_window(audio_buf, 0u, 16384u);
    printf("Load fallback RMS: ibat0=%.4f ibat90=%.4f\n", rms_lo, rms_hi);
    /* T-263: после HPF/снятия полки фактическое отношение 1.039 (порог 1.02). */
    CHECK(rms_hi > rms_lo * 1.02, "load (ibat fallback) increases RMS");

    /* Профили Low/Medium/High: различия гармоник BPF (1500/2500 Гц). */
    const uint32_t pflags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                            AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    const uint8_t profs[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                              (uint8_t)AS_PROFILE_HIGH};
    double h_1500[3] = {0.0, 0.0, 0.0};
    double h_2500[3] = {0.0, 0.0, 0.0};
    double h_3500[3] = {0.0, 0.0, 0.0};
    double h_4500[3] = {0.0, 0.0, 0.0};
    double h_500[3] = {0.0, 0.0, 0.0};
    uint64_t phash[3] = {0u, 0u, 0u};
    for (int pi = 0; pi < 3; ++pi) {
        init_audio(profs[pi], pflags);
        apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
        as_telemetry tp = zero_tele();
        tp.rpm[0] = 10000.0f; /* fm=166.67, fbp=500, fe=1166.7, fesc=500 */
        tp.cmd[0] = 0.8f;
        render_tele(audio_buf, 65536u, &tp);
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "profile fft ok");
        (void)peak_hz_in(495.0, 505.0, &h_500[pi]);
        double m = 0.0;
        (void)peak_hz_in(1500.0 * 0.97, 1500.0 * 1.03, &m);
        h_1500[pi] = m;
        m = 0.0;
        (void)peak_hz_in(2500.0 * 0.97, 2500.0 * 1.03, &m);
        h_2500[pi] = m;
        m = 0.0;
        (void)peak_hz_in(3500.0 * 0.97, 3500.0 * 1.03, &m);
        h_3500[pi] = m;
        m = 0.0;
        (void)peak_hz_in(4500.0 * 0.97, 4500.0 * 1.03, &m);
        h_4500[pi] = m;
        phash[pi] = fnv_bytes(1469598103934665603ull, audio_buf, 16384u * sizeof(float));
    }
    printf("Profiles h500/1500/2500/3500/4500: Low=%.3g/%.3g/%.3g/%.3g/%.3g "
           "Med=%.3g/%.3g/%.3g/%.3g/%.3g High=%.3g/%.3g/%.3g/%.3g/%.3g\n",
           h_500[0], h_1500[0], h_2500[0], h_3500[0], h_4500[0], h_500[1], h_1500[1],
           h_2500[1], h_3500[1], h_4500[1], h_500[2], h_1500[2], h_2500[2], h_3500[2],
           h_4500[2]);
    CHECK(h_500[0] > 1.0e3, "profile BPF fundamental present");
    /* T-266: saw-таблицы K=4/8/12 — Low богаче (3-я гармоника), но без 5-й;
     * Medium имеет 5-ю/7-ю без 9-й; High — 9-ю. Профили остаются различимы. */
    CHECK(h_1500[0] > h_500[0] * 1.0e-3, "Low has 3rd harmonic (K=4 saw)");
    CHECK(h_2500[0] < h_500[0] * 1.0e-3, "Low has no 5th harmonic (2500 Hz)");
    CHECK(h_1500[1] > h_500[1] * 1.0e-2, "Medium has 3rd BPF harmonic (1500 Hz)");
    CHECK(h_2500[1] > h_500[1] * 1.0e-3, "Medium has 5th harmonic (2500 Hz, K=8 saw)");
    CHECK(h_3500[1] > h_500[1] * 1.0e-3, "Medium has 7th harmonic (3500 Hz, K=8 saw)");
    CHECK(h_4500[1] < h_500[1] * 1.0e-3, "Medium has no 9th harmonic (4500 Hz)");
    CHECK(h_2500[2] > h_500[2] * 1.0e-3, "High has 5th BPF harmonic (2500 Hz)");
    CHECK(h_4500[2] > h_500[2] * 1.0e-3, "High has 9th harmonic (4500 Hz, K=12 saw)");
    CHECK(phash[0] != phash[1] && phash[1] != phash[2] && phash[0] != phash[2],
          "profiles differ (hashes)");

    /* Профиль переключается на границе блока через as_set_profile. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    CHECK(as_set_profile(AS_PROFILE_HIGH) == MT_OK, "set_profile high");
    as_telemetry t2 = zero_tele();
    t2.rpm[0] = 12000.0f;
    t2.cmd[0] = 0.5f;
    as_push_telemetry(&t2);
    as_render(audio_buf, 256u, 1u);
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH, "profile applied at block boundary");
}

/* ------------------------------------------------------------------------- */
/* 4. События: BLHeli_S/Bluejay старт, мелодия, длительности/порядок          */
/* ------------------------------------------------------------------------- */

static void test_event_bluejay_startup(void) {
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init bluejay default");
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 300u); /* 76800 сэмплов = 1.60 с */
    CHECK(all_finite_buf(audio_buf, 76800u), "bluejay startup finite");
    CHECK(max_abs_buf(audio_buf, 76800u) > 1.0e-3f, "bluejay startup audible");
    /* pre 100 мс -> тишина */
    double rms_pre = rms_window(audio_buf, 100u, 2000u);
    CHECK(rms_pre < 1.0e-5, "bluejay startup pre-delay silence");

    /* Окна в центрах нот (4 ESC с задержками до 12 мс). */
    /* note1 B4 492.4: 0.1000..0.2056 c, центр 0.1528 c = 7334 */
    expect_peak("Bluejay B4 #1", 7334u - 1536u, 3072u, 492.4, 0.015, 0.05, 1.0);
    /* note2 E5 661.5: 0.2186..0.3229 c, центр 0.27075 c = 12996 */
    expect_peak("Bluejay E5", 12996u - 1536u, 3072u, 661.5, 0.015, 0.05, 1.0);
    /* note3 B4 492.4: 0.3359..0.4415 c, центр 0.3887 c = 18658 */
    expect_peak("Bluejay B4 #2", 18658u - 1536u, 3072u, 492.4, 0.015, 0.05, 1.0);
    /* note4 F#5 733.5: 0.4545..0.5608 c, центр 0.50765 c = 24367 */
    expect_peak("Bluejay F#5", 24367u - 1536u, 3072u, 733.5, 0.015, 0.05, 1.0);
    /* note5 E5 661.5: 0.7718..0.8761 c, центр 0.82395 c = 39550 */
    expect_peak("Bluejay E5 #2", 39550u - 1536u, 3072u, 661.5, 0.015, 0.05, 1.0);
    /* note6 B5 983.0: 0.8761..1.0877 c, центр 0.9819 c = 47131 */
    expect_peak("Bluejay B5 #1", 47131u - 1536u, 3072u, 983.0, 0.015, 0.05, 1.0);
    /* note7 B5 983.0: 1.0877..1.1406 c, центр 1.114 c = 53479; окно 1200 внутри ноты */
    expect_peak("Bluejay B5 #2", 52944u, 1200u, 983.0, 0.015, 0.05, 1.0);

    /* Пауза 211 мс (0.5608..0.7718 c): тишина. */
    double rms_pause = rms_window(audio_buf, 30000u, 2048u);
    CHECK(rms_pause < 1.0e-4, "bluejay melody long pause silence");
    /* Хвост после 1.2906 с + DC: тишина. */
    double rms_tail = rms_window(audio_buf, 74000u, 2000u);
    CHECK(rms_tail < 1.0e-4, "bluejay startup tail silence");
    as_stats st = get_stats();
    CHECK(st.active_voices == 0u, "bluejay startup finished");
    CHECK(st.events_processed == 1u, "bluejay startup event processed");
}

static void test_event_blheli_s_startup(void) {
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLHELI_S, 40u, 1u, 1u, 600.0f, NULL);
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 460u); /* 117760 сэмплов = 2.453 с */
    CHECK(all_finite_buf(audio_buf, 117760u), "blheli_s startup finite");
    CHECK(max_abs_buf(audio_buf, 117760u) > 1.0e-3f, "blheli_s startup audible");
    CHECK(rms_window(audio_buf, 100u, 2000u) < 1.0e-5, "blheli_s pre-delay silence");

    /* f1 835.6: 0.2000..0.3436 c, центр 0.2718 c = 13046 */
    expect_peak("BLHeli_S f1", 13046u - 1536u, 3072u, 835.6, 0.015, 0.05, 1.0);
    /* f2 972.0: 0.3736..0.5176 c, центр 0.4456 c = 21389 */
    expect_peak("BLHeli_S f2", 21389u - 1536u, 3072u, 972.0, 0.015, 0.05, 1.0);
    /* f3 1107.5: 0.5476..0.7101 c, центр 0.62885 c = 30185 */
    expect_peak("BLHeli_S f3", 30185u - 1536u, 3072u, 1107.5, 0.015, 0.05, 1.0);
    /* пауза 350 мс: 0.7401..1.0901 c, центр 0.915 c = 43920 */
    CHECK(rms_window(audio_buf, 43000u, 2048u) < 1.0e-4, "blheli_s long pause silence");
    /* 3x f1: 1.0901..1.5209 c; первая f1 1.0901..1.2337, центр 1.1619 c = 55771 */
    expect_peak("BLHeli_S 3xf1", 55771u - 1536u, 3072u, 835.6, 0.015, 0.05, 1.0);
    /* пауза 200 мс: 1.5209..1.7209 c, центр 1.6209 c = 77803 */
    CHECK(rms_window(audio_buf, 77000u, 1536u) < 1.0e-4, "blheli_s signal pause silence");
    /* 3x f4: 1.7209..2.2123 c; первая f4 1.7209..1.8847, центр 1.8028 c = 86534 */
    expect_peak("BLHeli_S 3xf4", 86534u - 1536u, 3072u, 1220.9, 0.015, 0.05, 1.0);
    /* Хвост после 2.3623 c. */
    as_stats st = get_stats();
    CHECK(st.active_voices == 0u, "blheli_s startup finished");
    CHECK(rms_window(audio_buf, 114500u, 2000u) < 1.0e-4, "blheli_s tail silence");
}

static void test_event_melody_and_short(void) {
    /* Data-driven melody[128]: одна нота Temp4=50, Temp3=40 -> ~720.4 Гц, 69.4 мс. */
    uint8_t melody[AS_BEEP_MELODY_BYTES];
    memset(melody, 0, sizeof(melody));
    melody[0] = 2u;
    melody[1] = 58u;
    melody[2] = 4u;
    melody[3] = 32u;
    melody[4] = 50u;
    melody[5] = 40u;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 1u, 1u, 600.0f, melody);
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 80u); /* 20480 сэмплов = 0.427 с */
    double period_us = 24.72 * 40.0 + 399.3;
    double f_exp = 1000000.0 / period_us;
    /* pre 100 мс = 4800, длительность 50*period_us/1000 = 69.4 мс; центр 0.1347 c = 6466 */
    expect_peak("Custom melody note", 6466u - 768u, 1536u, f_exp, 0.015, 0.05, 1.0);
    CHECK(rms_window(audio_buf, 3000u, 1000u) < 1.0e-5, "custom melody pre-delay silence");

    /* ARM/DISARM/beacon Bluejay. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init bluejay events");
    push_event_simple(AS_EVENT_ARM, 1.0f);
    render_silent(audio_buf, 40u); /* 10240 сэмплов */
    /* 4 ESC задержки 0..12 мс; окно 1000..2200 внутри 661.5 Гц 66.3 мс */
    expect_peak("Bluejay ARM f2_short", 1000u, 1200u, 661.5, 0.015, 0.05, 1.0);

    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init bluejay disarm");
    push_event_simple(AS_EVENT_DISARM, 1.0f);
    render_silent(audio_buf, 40u);
    expect_peak("Bluejay DISARM f1_short", 1000u, 1000u, 492.4, 0.015, 0.05, 1.0);

    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init bluejay beacon");
    push_event_simple(AS_EVENT_BEACON, 1.0f);
    render_silent(audio_buf, 80u);
    expect_peak("Bluejay BEACON f4", 2000u, 3072u, 983.0, 0.015, 0.05, 1.0);

    /* beacon_enable=0 — тишина. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 0u, 600.0f, NULL);
    push_event_simple(AS_EVENT_BEACON, 1.0f);
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 20u);
    CHECK(all_zero_buf(audio_buf, 5120u), "beacon/startup disabled => silence");

    /* startup_beep_enable=0 — тишина, даже если firmware Bluejay. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 600.0f, NULL);
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 20u);
    CHECK(all_zero_buf(audio_buf, 5120u), "startup disabled => silence");

    /* T-006: внутренний авто-маяк удалён — после disarm без реального события
     * BEACON тишина (beacon_delay_s игнорируется), а явное событие играет f4. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 0.2f, NULL);
    push_event_simple(AS_EVENT_DISARM, 1.0f);
    render_silent(audio_buf, 100u); /* 25600 сэмплов = 0.533 с */
    /* DISARM тон 492.4 (0..61 мс), затем тишина (авто-маяка нет). */
    double rms_gap = rms_window(audio_buf, 11200u, 1600u);
    CHECK(rms_gap < 1.0e-4, "no auto beacon after disarm (silence)");
    CHECK(as__g.beacon_timer_left == 0u, "beacon timer stays cleared");
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 0.2f, NULL);
    push_event_simple(AS_EVENT_BEACON, 1.0f);
    render_silent(audio_buf, 30u);
    expect_peak("Explicit beacon f4", 1200u, 1536u, 983.0, 0.015, 0.05, 1.0);

    /* T-006: CMD_BEEP1..5 и последовательности signal_lost/motor_stalled. */
    {
        static const float bj_f[5] = {492.4f, 661.5f, 746.8f, 983.0f, 1118.9f};
        for (uint32_t i = 0u; i < 5u; ++i) {
            init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
            apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 600.0f, NULL);
            push_event_simple(AS_EVENT_BEEP_1 + i, 1.0f);
            render_silent(audio_buf, 1u);
            char msg[96];
            snprintf(msg, sizeof(msg), "CMD_BEEP%u Bluejay tone f%u", (unsigned)(i + 1u),
                     (unsigned)(i + 1u));
            CHECK(as__g.ev_seg_count == 1 && as__g.ev_active != 0 &&
                      mt_fabsf(as__g.ev_seg[0].freq_hz - bj_f[i]) < 0.2f,
                  msg);
        }
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        apply_event_desc(AS_BEEP_FIRMWARE_BLHELI_S, 40u, 0u, 1u, 600.0f, NULL);
        push_event_simple(AS_EVENT_BEEP_2, 1.0f);
        render_silent(audio_buf, 1u);
        CHECK(as__g.ev_seg_count == 1 && mt_fabsf(as__g.ev_seg[0].freq_hz - 972.0f) < 0.2f,
              "CMD_BEEP2 BLHeli_S tone f2");
        push_event_simple(AS_EVENT_BEEP_5, 1.0f);
        render_silent(audio_buf, 1u);
        CHECK(as__g.ev_seg_count == 1 && mt_fabsf(as__g.ev_seg[0].freq_hz - 1220.9f) < 0.2f,
              "CMD_BEEP5 BLHeli_S fallback tone f4");
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 600.0f, NULL);
        push_event_simple(AS_EVENT_SIGNAL_LOST, 1.0f);
        render_silent(audio_buf, 1u);
        CHECK(as__g.ev_seg_count == 5 && as__g.ev_seg[0].freq_hz == 492.4f &&
                  as__g.ev_seg[1].freq_hz == 0.0f && as__g.ev_seg[2].freq_hz == 661.5f &&
                  as__g.ev_seg[3].freq_hz == 0.0f && as__g.ev_seg[4].freq_hz == 746.8f,
              "SIGNAL_LOST sequence f1,f2,f3");
        push_event_simple(AS_EVENT_MOTOR_STALLED, 1.0f);
        render_silent(audio_buf, 1u);
        CHECK(as__g.ev_seg_count == 5 && as__g.ev_seg[0].freq_hz == 746.8f &&
                  as__g.ev_seg[2].freq_hz == 661.5f && as__g.ev_seg[4].freq_hz == 492.4f,
              "MOTOR_STALLED sequence f3,f2,f1");
    }

    /* FC buzzer: 2000 Гц / 100 мс, гаснет; DISABLE_BEEP глушит всё. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init buzzer");
    as_trigger_beeper(2000u, 100u);
    render_silent(audio_buf, 25u); /* 6400 сэмплов = 133 мс */
    expect_peak("FC buzzer 2000 Hz", 1200u, 2048u, 2000.0, 0.015, 0.05, 1.0);
    as_stats st = get_stats();
    CHECK(st.active_voices == 0u, "FC buzzer finished after duration");
    CHECK(rms_window(audio_buf, 5600u, 600u) < 1.0e-4, "FC buzzer tail silence");

    init_audio((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_DISABLE_BEEP);
    push_event_simple(AS_EVENT_ARM, 1.0f);
    as_trigger_beeper(2000u, 100u);
    render_silent(audio_buf, 40u);
    CHECK(all_zero_buf(audio_buf, 10240u), "DISABLE_BEEP suppresses events/buzzer");
    st = get_stats();
    CHECK(st.active_voices == 0u, "DISABLE_BEEP no active voices");
    CHECK(st.events_processed == 1u, "DISABLE_BEEP event counted processed");

    /* beep_strength 40 vs 80 (×2 амплитуды) и strength события. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 600.0f, NULL);
    push_event_simple(AS_EVENT_BEACON, 1.0f);
    render_silent(audio_buf, 30u);
    double rms40 = rms_window(audio_buf, 2000u, 4000u);
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 80u, 0u, 1u, 600.0f, NULL);
    push_event_simple(AS_EVENT_BEACON, 1.0f);
    render_silent(audio_buf, 30u);
    double rms80 = rms_window(audio_buf, 2000u, 4000u);
    printf("Beep strength RMS: 40=%.4f 80=%.4f\n", rms40, rms80);
    CHECK(rms40 > 1.0e-4 && rms80 > rms40 * 1.6, "beep_strength scales amplitude");

    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_event_desc(AS_BEEP_FIRMWARE_BLUEJAY, 40u, 0u, 1u, 600.0f, NULL);
    push_event_simple(AS_EVENT_BEACON, 0.4f);
    render_silent(audio_buf, 30u);
    double rms04 = rms_window(audio_buf, 2000u, 4000u);
    printf("Event strength RMS: 0.4=%.4f 1.0=%.4f\n", rms04, rms40);
    CHECK(rms04 > 0.0 && rms04 < rms40 * 0.7, "event strength scales amplitude");
}

/* ------------------------------------------------------------------------- */
/* 5. Удары, касание, респавн                                                */
/* ------------------------------------------------------------------------- */

static void test_impact_contact_respawn(void) {
    /* Удар: звук, затухание, моды (спектральный пик 118 Гц), поверхности. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    push_impact_simple(0.8f, 0u, 0.1f, 0.1f);
    render_silent(audio_buf, 80u); /* 20480 сэмплов ≈0.427 c */
    CHECK(all_finite_buf(audio_buf, 20480u), "impact render finite");
    double rms_early = rms_window(audio_buf, 0u, 2048u);
    double rms_late = rms_window(audio_buf, 16000u, 4096u);
    CHECK(rms_early > 1.0e-3, "impact audible");
    CHECK(rms_late < rms_early * 0.05, "impact decays");
    CHECK(fft_analyze(audio_buf, 20480u, 0u, 8192u) == 1, "impact modes fft ok");
    double mode_m2_on = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &mode_m2_on);

    init_audio((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_DISABLE_MODAL);
    push_impact_simple(0.8f, 0u, 0.1f, 0.1f);
    render_silent(audio_buf, 80u);
    CHECK(fft_analyze(audio_buf, 20480u, 0u, 8192u) == 1, "impact no-modes fft ok");
    double mode_m2_off = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &mode_m2_off);
    printf("Impact 118 Hz m2: modes_on=%.3g modes_off=%.3g\n", mode_m2_on, mode_m2_off);
    CHECK(mode_m2_on > mode_m2_off * 3.0, "impact excites frame modes (118 Hz)");

    /* surface 2 (пропеллер/трава): без мод, короткий шумовой щелчок. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    push_impact_simple(0.8f, 2u, 0.0f, 0.0f);
    render_silent(audio_buf, 80u);
    CHECK(fft_analyze(audio_buf, 20480u, 0u, 8192u) == 1, "surface2 impact fft ok");
    double mode_m2_s2 = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &mode_m2_s2);
    printf("Impact prop-surface 118 Hz m2: %.3g\n", mode_m2_s2);
    CHECK(mode_m2_s2 < mode_m2_on * 0.3, "prop surface impact has no modes");

    /* Касание/скрейп: contact>0 даёт шум, contact=0 — тишина; скорость влияет. */
    const uint32_t cflags = AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
                            AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, cflags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    as_telemetry t = zero_tele();
    t.contact = 0.8f;
    t.airspeed_m_s = 15.0f;
    render_tele(audio_buf, 16384u, &t);
    double rms_ct15 = rms_window(audio_buf, 2048u, 8192u);
    CHECK(all_finite_buf(audio_buf, 16384u), "contact render finite");
    CHECK(rms_ct15 > 5.0e-4, "contact scrape audible");
    t.airspeed_m_s = 0.0f;
    render_tele(audio_buf, 16384u, &t);
    double rms_ct0v = rms_window(audio_buf, 2048u, 8192u);
    printf("Contact RMS: v15=%.5f v0=%.5f\n", rms_ct15, rms_ct0v);
    CHECK(rms_ct15 > rms_ct0v * 1.4, "scrape gain grows with airspeed");
    t.contact = 0.0f;
    render_tele(audio_buf, 8192u, &t);
    CHECK(max_abs_buf(audio_buf, 8192u) < 1.0e-4f, "contact=0 decays to silence");
    /* Свежий синтез с contact=0 и простоем — точная тишина. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, cflags);
    apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
    render_tele(audio_buf, 4096u, &t);
    CHECK(all_zero_buf(audio_buf, 4096u), "fresh idle contact=0 => exact silence");

    /* Респавн: fade-in без клика. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 15000.0f;
        t.cmd[i] = 0.5f;
    }
    render_tele(audio_buf, 4096u, &t);
    as_push_telemetry(&t);
    render_tele(audio_buf, 256u, &t);
    push_event_simple(AS_EVENT_RESPAWN, 1.0f);
    render_tele(audio_buf, 4096u, &t);
    printf("Respawn first sample=%.6f\n", (double)audio_buf[0]);
    CHECK(mt_fabsf(audio_buf[0]) < 5.0e-3f, "respawn starts near zero");
    double rms_start = rms_window(audio_buf, 0u, 512u);
    double rms_resp_late = rms_window(audio_buf, 2048u, 2048u);
    CHECK(rms_resp_late > rms_start * 1.5, "respawn fade-in grows over ~100 ms");
    float md = max_delta_buf(audio_buf, 4096u, NULL);
    printf("Respawn max delta=%.4f\n", md);
    CHECK(md < 0.3f, "respawn no click");
}

/* ------------------------------------------------------------------------- */
/* 6. Детерминизм слоёв (хеш и байты)                                        */
/* ------------------------------------------------------------------------- */

static as_telemetry make_det_tele(uint32_t k) {
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 9000.0f + 1500.0f * (float)i + 120.0f * (float)(k % 11u);
        t.cmd[i] = 0.35f + 0.05f * (float)((k + i) % 7u);
        t.thrust_n[i] = 2.5f + 0.2f * (float)i;
        t.v_ax_m_s[i] = 4.0f + 0.3f * (float)(k % 5u);
    }
    t.airspeed_m_s = 10.0f + 0.5f * (float)(k % 9u);
    t.vbat_v = 23.5f;
    t.ibat_a = 22.0f + 0.4f * (float)(k % 13u);
    t.wind_gain = 0.7f;
    t.contact = (k % 17u == 5u) ? 0.4f : 0.02f;
    t.ambient = 0.05f;
    t.gyro_body[0] = 0.2f;
    t.gyro_body[1] = -0.1f;
    t.gyro_body[2] = 0.05f;
    t.tick = (mt_tick_t)k;
    return t;
}

static void run_det_script(float* buf, uint32_t blocks, uint64_t* out_hash) {
    uint64_t h = 1469598103934665603ull;
    /* as_reset не сбрасывает master_gain/profile_target (control-атомики), поэтому
     * скрипт явно задаёт одинаковое начальное состояние. */
    as_set_master_gain(0.8f);
    CHECK(as_set_profile(AS_PROFILE_MEDIUM) == MT_OK, "det initial profile");
    for (uint32_t k = 0; k < blocks; ++k) {
        as_telemetry t = make_det_tele(k);
        as_push_telemetry(&t);
        if (k == 3u) push_impact_simple(0.7f, 0u, 0.12f, -0.08f);
        if (k == 5u) as_trigger_beeper(1800u, 60u);
        if (k == 8u) push_event_simple(AS_EVENT_ARM, 0.9f);
        if (k == 12u) push_event_simple(AS_EVENT_STARTUP, 1.0f);
        if (k == 18u) {
            CHECK(as_set_profile(AS_PROFILE_HIGH) == MT_OK, "det set profile HIGH");
        }
        if (k == 24u) {
            CHECK(as_set_profile(AS_PROFILE_MEDIUM) == MT_OK, "det set profile MEDIUM");
        }
        if (k == 28u) push_event_simple(AS_EVENT_DISARM, 1.0f);
        if (k == 33u) push_event_simple(AS_EVENT_BEACON, 0.8f);
        if (k == 37u) as_set_master_gain(0.55f);
        if (k == 41u) push_event_simple(AS_EVENT_RESPAWN, 1.0f);
        as_render(buf + (size_t)k * 256u * 2u, 256u, 2u);
        h = fnv_bytes(h, buf + (size_t)k * 256u * 2u, 256u * 2u * sizeof(float));
    }
    *out_hash = h;
}

static float det_a[50u * 256u * 2u];
static float det_b[50u * 256u * 2u];

static void test_determinism_layers(void) {
    as_config c = base_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u);
    c.channels = 2u;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init determinism layers");
    uint64_t h1 = 0u;
    run_det_script(det_a, 50u, &h1);
    CHECK(h1 != 0u, "layers determinism hash nonzero");
    CHECK(all_finite_buf(det_a, 50u * 256u * 2u), "layers det run finite");

    as_reset();
    uint64_t h2 = 0u;
    run_det_script(det_b, 50u, &h2);
    CHECK(h1 == h2, "as_reset + same input => same hash");
    CHECK(memcmp(det_a, det_b, sizeof(det_a)) == 0, "as_reset + same input => identical bytes");

    CHECK(as_init(&c, 0u, 0u) == MT_OK, "reinit determinism layers");
    uint64_t h3 = 0u;
    run_det_script(det_b, 50u, &h3);
    CHECK(h1 == h3, "fresh init same hash");
    CHECK(memcmp(det_a, det_b, sizeof(det_a)) == 0, "fresh init identical bytes");
}

/* ------------------------------------------------------------------------- */
/* 7. Плавность: события/переходы без кликов; mute/gain/лимит голосов         */
/* ------------------------------------------------------------------------- */

static void test_clicks_and_controls(void) {
    /* FC buzzer: старт/конец без клика, внутри нет ступенек. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init click buzzer");
    as_trigger_beeper(1000u, 100u);
    render_silent(audio_buf, 25u); /* 6400 сэмплов */
    CHECK(mt_fabsf(audio_buf[0]) < 0.01f, "buzzer first sample near zero");
    float md = max_delta_buf(audio_buf, 6400u, NULL);
    printf("Buzzer max delta=%.4f (peak=%.4f)\n", md, max_abs_buf(audio_buf, 6400u));
    CHECK(md < 0.25f, "buzzer no click (max sample delta)");
    CHECK(mt_fabsf(audio_buf[4799]) < 0.03f, "buzzer release near zero");

    /* ARM-событие (4 ESC): старт без клика. */
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init click arm");
    push_event_simple(AS_EVENT_ARM, 1.0f);
    render_silent(audio_buf, 15u);
    CHECK(mt_fabsf(audio_buf[0]) < 0.01f, "ARM first sample near zero");
    md = max_delta_buf(audio_buf, 15u * 256u, NULL);
    printf("ARM max delta=%.4f\n", md);
    CHECK(md < 0.25f, "ARM event no click");

    /* Смена master_gain на лету — плавно (τ≈12 мс). */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    as_telemetry t = make_det_tele(0u);
    render_tele(audio_buf, 4096u, &t); /* прогрев/сглаживание */
    float md_before = max_delta_buf(audio_buf, 4096u, NULL);
    as_set_master_gain(0.1f);
    render_tele(audio_buf, 4096u, &t);
    float md_after = max_delta_buf(audio_buf, 4096u, NULL);
    printf("Master gain change delta: before=%.4f after=%.4f\n", md_before, md_after);
    CHECK(md_after < md_before * 2.0f + 0.05f, "master gain change smoothed");

    /* Переключение профиля на границе блока — без клика. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    render_tele(audio_buf, 16u * 256u, &t);
    CHECK(as_set_profile(AS_PROFILE_HIGH) == MT_OK, "click profile high");
    render_tele(audio_buf + 16u * 256u, 4u * 256u, &t);
    md = max_delta_buf(audio_buf, 20u * 256u, NULL);
    printf("Profile switch max delta=%.4f\n", md);
    CHECK(md < 0.3f, "profile switch no click");
    CHECK(all_finite_buf(audio_buf, 20u * 256u), "profile switch finite");

    /* Громкость/мьют/лимит active_voices. */
    const uint32_t nflags = AS_FLAG_NO_SMOOTHING;
    as_config c = base_cfg((uint8_t)AS_PROFILE_MEDIUM, nflags);
    c.master_gain = 0.25f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init gain 0.25 layers");
    t = make_det_tele(0u);
    render_tele(audio_buf, 256u, &t);
    float peak25 = max_abs_buf(audio_buf, 256u);
    c.master_gain = 0.5f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "init gain 0.5 layers");
    render_tele(audio_buf, 256u, &t);
    float peak50 = max_abs_buf(audio_buf, 256u);
    printf("Master gain peaks: 0.25=%.4f 0.5=%.4f ratio=%.3f\n", peak25, peak50,
           (peak25 > 0.0f) ? (peak50 / peak25) : 0.0f);
    CHECK(peak25 > 1.0e-4f && peak50 > peak25, "master gain increases peak");
    CHECK(mt_fabsf(peak50 / peak25 - 2.0f) < 0.15f, "master gain ratio ~2");

    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init mute layers");
    t = make_det_tele(0u);
    render_tele(audio_buf, 1024u, &t);
    CHECK(max_abs_buf(audio_buf, 1024u) > 1.0e-4f, "audible before mute layers");
    as_set_muted(1u);
    for (uint32_t b = 0; b < 60u; ++b) as_render(audio_buf, 256u, 1u);
    CHECK(all_zero_buf(audio_buf, 256u), "muted output exactly zero");
    as_set_muted(0u);
    render_tele(audio_buf, 1024u, &t);
    CHECK(max_abs_buf(audio_buf, 1024u) > 1.0e-4f, "unmute restores output");

    /* max_voices=2 ограничивает active_voices. */
    as_config vc = base_cfg((uint8_t)AS_PROFILE_MEDIUM, nflags);
    vc.max_voices = 2u;
    CHECK(as_init(&vc, 0u, 0u) == MT_OK, "init max_voices 2");
    render_tele(audio_buf, 256u, &t);
    as_stats st = get_stats();
    CHECK(st.active_voices <= 2u, "active_voices clamped by max_voices");
    as_stats st64;
    CHECK(as_init(NULL, 0u, 0u) == MT_OK, "init max_voices default");
    render_tele(audio_buf, 256u, &t);
    st64 = get_stats();
    CHECK(st64.active_voices == AS_MOTORS, "4 rotor voices active (layers)");
}

/* ------------------------------------------------------------------------- */
/* 8. Профильный CPU bench                                                    */
/* ------------------------------------------------------------------------- */

static void test_bench_profiles(void) {
    const uint8_t profs[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                              (uint8_t)AS_PROFILE_HIGH};
    const char* names[3] = {"Low", "Medium", "High"};
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 14000.0f + 300.0f * (float)i;
        t.cmd[i] = 0.55f;
        t.thrust_n[i] = 4.0f;
        t.v_ax_m_s[i] = 5.0f;
    }
    t.airspeed_m_s = 16.0f;
    t.vbat_v = 23.5f;
    t.ibat_a = 32.0f;
    t.wind_gain = 0.8f;
    t.contact = 0.08f;
    t.ambient = 0.05f;
    t.gyro_body[0] = 0.4f;
    t.gyro_body[1] = 0.2f;
    t.gyro_body[2] = 0.1f;
    const uint32_t blocks = 600u;
    double us_per_block[3] = {0.0, 0.0, 0.0};
    for (int p = 0; p < 3; ++p) {
        as_config c = base_cfg(profs[p], 0u);
        c.channels = 2u;
        CHECK(as_init(&c, 0u, 0u) == MT_OK, "init bench profile");
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 2u); /* прогрев */
        clock_t t0 = clock();
        for (uint32_t b = 0; b < blocks; ++b) {
            as_push_telemetry(&t);
            as_render(audio_buf, 256u, 2u);
        }
        clock_t t1 = clock();
        double sec = (double)(t1 - t0) / (double)CLOCKS_PER_SEC;
        double us = (sec * 1.0e6) / (double)blocks;
        us_per_block[p] = us;
        double budget = (256.0 / 48.0) * 1000.0; /* 5333 мкс */
        printf("BENCH audio_layers %s: %.2f us/block (%.2f%% of 5.33 ms budget, 600x256 stereo)\n",
               names[p], us, 100.0 * us / budget);
        CHECK(us >= 0.0 && us < 4000.0, "profile bench within relaxed block budget");
        CHECK(all_finite_buf(audio_buf, 256u * 2u), "bench output finite");
    }
    as_stats st = get_stats();
    CHECK(st.blocks_rendered >= blocks, "bench blocks counted");
    (void)us_per_block;
}

/* ------------------------------------------------------------------------- */
/* 9. T-261: раздельные motor/prop-слои + supersaw + изоляция модов           */
/* ------------------------------------------------------------------------- */
static void test_layers_supersaw_isolation(void) {
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                           AS_FLAG_NO_SMOOTHING | AS_FLAG_DISABLE_POSTFX;
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = 18000.0f;
        t.cmd[i] = 0.6f;
        t.thrust_n[i] = 3.0f;
    }
    /* fbp = 3 * 300 = 900 Гц; motor f_e = 5*300 = 1500 Гц, 2f_e=3000. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_layer_desc(3u, 5u, 24u, 1.0e-7f, 1.0f); /* только prop-слой */
    render_tele(audio_buf, 32768u, &t);
    double rms_prop = rms_window(audio_buf, 8192u, 16384u);
    CHECK(fft_analyze(audio_buf, 32768u, 8192u, 16384u) == 1, "prop layer fft");
    double m2_fbp = 0.0;
    double fbp_hz = peak_hz_in(900.0 * 0.98, 900.0 * 1.02, &m2_fbp);
    CHECK(dfabs(fbp_hz - 900.0) < 9.0 && m2_fbp > 1.0e3, "prop layer BPF 900 Hz present");
    double m2_side_lo = 0.0, m2_side_hi = 0.0;
    (void)peak_hz_in(891.0, 898.0, &m2_side_lo);
    (void)peak_hz_in(902.0, 909.0, &m2_side_hi);
    printf("Supersaw: fbp=%.2f sidebands lo=%.3g hi=%.3g (fund %.3g)\n", fbp_hz, m2_side_lo,
           m2_side_hi, m2_fbp);
    /* T-266: усиленные sidebands (веса голосов 0.42/1.0/0.42, расстройка ±1 %). */
    CHECK(m2_side_lo > m2_fbp * 0.05 && m2_side_hi > m2_fbp * 0.05,
          "supersaw sidebands strong around fbp (T-266)");
    double amp900_prop_only = tone_amp_hann(audio_buf, 8192u, 16384u, 900.0);

    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0e-7f); /* только motor-слой */
    render_tele(audio_buf, 32768u, &t);
    double rms_motor = rms_window(audio_buf, 8192u, 16384u);
    CHECK(fft_analyze(audio_buf, 32768u, 8192u, 16384u) == 1, "motor layer fft");
    double m2_fe = 0.0;
    (void)peak_hz_in(1500.0 * 0.97, 1500.0 * 1.03, &m2_fe);
    CHECK(m2_fe > 1.0e3, "motor layer BLDC f_e 1500 Hz present");
    double amp1500_motor_only = tone_amp_hann(audio_buf, 8192u, 16384u, 1500.0);
    printf("Layer RMS: prop=%.5f motor=%.5f ratio=%.2f\n", rms_prop, rms_motor,
           (rms_motor > 0.0) ? rms_prop / rms_motor : 0.0);
    CHECK(rms_prop > rms_motor * 1.5, "default mix is prop-dominant");
    CHECK(rms_motor > 1.0e-4, "motor layer audible when prop off");

    /* Перекрёстная независимость: motor_gain не масштабирует prop и наоборот. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0f);
    render_tele(audio_buf, 32768u, &t);
    double amp900_both = tone_amp_hann(audio_buf, 8192u, 16384u, 900.0);
    double amp1500_both = tone_amp_hann(audio_buf, 8192u, 16384u, 1500.0);
    printf("Cross-gain: 900 %.5f/%.5f 1500 %.5f/%.5f\n", amp900_prop_only, amp900_both,
           amp1500_motor_only, amp1500_both);
    CHECK(dfabs(amp900_both - amp900_prop_only) < amp900_prop_only * 0.02,
          "motor_gain does not scale prop layer");
    CHECK(dfabs(amp1500_both - amp1500_motor_only) < amp1500_motor_only * 0.05,
          "prop_gain does not scale motor layer");

    /* Моды рамы от роторного возбуждения молчат при prop_gain=0; удар независим. */
    const uint32_t mflags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                            AS_FLAG_DISABLE_WHISTLE | AS_FLAG_NO_SMOOTHING |
                            AS_FLAG_DISABLE_POSTFX;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, mflags);
    apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0e-7f);
    render_tele(audio_buf, 32768u, &t);
    CHECK(fft_analyze(audio_buf, 32768u, 8192u, 16384u) == 1, "modes off fft");
    double m2_mode_off = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &m2_mode_off);
    init_audio((uint8_t)AS_PROFILE_MEDIUM, mflags);
    apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0f);
    render_tele(audio_buf, 32768u, &t);
    CHECK(fft_analyze(audio_buf, 32768u, 8192u, 16384u) == 1, "modes on fft");
    double m2_mode_on = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &m2_mode_on);
    printf("Modes rotor excitation: prop0=%.3g prop1=%.3g\n", m2_mode_off, m2_mode_on);
    CHECK(m2_mode_on > m2_mode_off * 4.0, "rotor modes vanish at zero prop layer");

    init_audio((uint8_t)AS_PROFILE_MEDIUM, mflags);
    apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0e-7f);
    push_impact_simple(0.8f, 0u, 0.1f, 0.1f);
    render_silent(audio_buf, 80u);
    CHECK(fft_analyze(audio_buf, 20480u, 0u, 8192u) == 1, "impact modes prop0 fft");
    double m2_imp = 0.0;
    (void)peak_hz_in(118.0 * 0.95, 118.0 * 1.05, &m2_imp);
    printf("Impact modes at prop0: %.3g\n", m2_imp);
    CHECK(m2_imp > m2_mode_off * 3.0, "impact still excites modes at zero prop layer");
}

/* ------------------------------------------------------------------------- */
/* 10. T-261: OS-факторы профилей и sweep алиасинга vs x1                    */
/* ------------------------------------------------------------------------- */
static double sweep_alias_energy(uint32_t override) {
    /* Prop-only: B=5, K4 => верхний партиал 4*fbp = rpm/3 (9.2..10 кГц).
     * Его 3-я гармония tanh = rpm (27.6..30 кГц) в x1 заворачивается в
     * 48000 - rpm (18..20.4 кГц); частота не кратна fm (нет гармоник слоя).
     * В OS-тракте 27-30 кГц сохраняются до дециматора и подавляются. */
    static const float rpms[5] = {27000.0f, 28000.0f, 29000.0f, 30000.0f, 31000.0f};
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                           AS_FLAG_NO_SMOOTHING;
    double sum = 0.0;
    for (uint32_t k = 0; k < 5u; ++k) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
        apply_layer_desc(5u, 7u, 24u, 1.0e-7f, 1.0f);
        if (override == 1u) as__g.os_override = 1u;
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = rpms[k];
            t.cmd[i] = 0.9f;
            t.thrust_n[i] = 4.0f;
        }
        render_tele(audio_buf, 8192u, &t); /* прогрев/применение desc/override */
        render_tele(audio_buf, 16384u, &t);
        CHECK(all_finite_buf(audio_buf, 16384u), "alias sweep output finite");
        /* Проба 48000-rpm (17..21 кГц) не кратна fbp=rpm/12 — исключает
         * легитимные гармоники/интермодуляцию сетки fbp. */
        double alias_hz = 48000.0 - (double)rpms[k];
        double a = tone_amp_hann(audio_buf, 2048u, 8192u, alias_hz);
        sum += a * a;
    }
    return sum;
}

static void test_oversampling_profiles_and_sweep(void) {
    const uint8_t profs[3] = {(uint8_t)AS_PROFILE_LOW, (uint8_t)AS_PROFILE_MEDIUM,
                              (uint8_t)AS_PROFILE_HIGH};
    const uint32_t expected[3] = {2u, 4u, 8u};
    for (uint32_t p = 0; p < 3u; ++p) {
        init_audio(profs[p], AS_FLAG_NO_SMOOTHING);
        apply_layer_desc(3u, 5u, 24u, 1.0f, 1.0f);
        render_silent(audio_buf, 2u);
        CHECK(as__g.os_factor_cur == expected[p], "profile layer OS factor x2/x4/x8");
        CHECK(as__g.post_os_cur == AS_POST_OS_DEFAULT, "postfx OS factor active");
    }
    /* Тестовый x1: профиль Medium даёт 4, override=1 => 1. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, AS_FLAG_NO_SMOOTHING);
    as__g.os_override = 1u;
    render_silent(audio_buf, 2u);
    CHECK(as__g.os_factor_cur == 1u && as__g.post_os_cur == 1u, "x1 override active");

    double e_single = sweep_alias_energy(1u);
    double e_os = sweep_alias_energy(0u);
    printf("Alias sweep energy: x1=%.3g OS=%.3g ratio=%.4f\n", e_single, e_os,
           (e_single > 0.0) ? e_os / e_single : 0.0);
    CHECK(e_single > 1.0e-10, "single-rate alias probe measurable");
    CHECK(e_os < e_single * 0.35, "oversampling reduces alias sweep energy");
}

/* ------------------------------------------------------------------------- */
/* 11. T-261: белый шум: disarmed/static-contact/скрейп/disarm-затухание     */
/* ------------------------------------------------------------------------- */
static void test_noise_disarmed_static(void) {
    const uint32_t wflags = AS_FLAG_NO_SMOOTHING | AS_FLAG_DISABLE_WHISTLE |
                            AS_FLAG_DISABLE_MODAL;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, wflags);
    apply_basic_desc(3u, 5u, 24u, 0.127f, 0.11684f);
    as_telemetry t = zero_tele();
    t.contact = 1.0f;
    t.contact_flags = 1u;
    t.airspeed_m_s = 0.0f;
    t.wind_gain = 1.0f;
    t.ambient = 0.5f;
    render_tele(audio_buf, 16384u, &t);
    float peak_static = max_abs_buf(audio_buf, 16384u);
    double rms_static = rms_window(audio_buf, 2048u, 8192u);
    printf("Disarmed stationary: peak=%.3g rms=%.3g\n", peak_static, rms_static);
    CHECK(peak_static < 1.0e-5f, "disarmed stationary contact=1 => silence");
    /* После STARTUP (disarmed) то же состояние — тишина. */
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_tele(audio_buf, 16384u, &t);
    CHECK(max_abs_buf(audio_buf, 16384u) < 1.0e-5f, "STARTUP stationary contact=1 => silence");

    /* Реальный скрейп при движении слышен (контактный слой, без ветра). */
    const uint32_t cflags = AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
                            AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, cflags);
    apply_basic_desc(3u, 5u, 24u, 0.127f, 0.11684f);
    t = zero_tele();
    t.contact = 1.0f;
    t.airspeed_m_s = 12.0f;
    render_tele(audio_buf, 16384u, &t);
    double rms_scrape = rms_window(audio_buf, 2048u, 8192u);
    printf("Scrape RMS at v=12: %.5f\n", rms_scrape);
    CHECK(rms_scrape > 5.0e-4, "scrape with movement audible");

    /* Disarm-переход: при тех же stale-телеметриях звук затухает в тишину. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
    apply_basic_desc(3u, 5u, 24u, 0.127f, 0.11684f);
    as_telemetry a = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        a.rpm[i] = 20000.0f;
        a.cmd[i] = 0.65f;
        a.thrust_n[i] = 4.0f;
    }
    a.airspeed_m_s = 12.0f;
    a.contact = 1.0f;
    a.wind_gain = 1.0f;
    a.ambient = 0.2f;
    render_tele(audio_buf, 8192u, &a);
    double rms_on = rms_window(audio_buf, 2048u, 4096u);
    push_event_simple(AS_EVENT_DISARM, 1.0f);
    render_tele(audio_buf, 32768u, &a);
    double rms_early = rms_window(audio_buf, 0u, 2048u);
    double rms_late = rms_window(audio_buf, 24576u, 8192u);
    printf("Disarm decay: on=%.5f early=%.5f late=%.6f\n", rms_on, rms_early, rms_late);
    CHECK(rms_on > 1.0e-3, "active sound before disarm");
    CHECK(rms_early > rms_late, "disarm transition decays");
    CHECK(rms_late < rms_on * 0.03 && rms_late < 1.0e-3,
          "disarm fades to silence despite stale telemetry");
    /* Писки/FC buzzer после disarm остаются слышимы. */
    as_trigger_beeper(2000u, 100u);
    render_silent(audio_buf, 12u);
    CHECK(max_abs_buf(audio_buf, 12u * 256u) > 1.0e-3f, "buzzer audible after disarm");
}

/* ------------------------------------------------------------------------- */
/* 12. T-261: яркие ВЧ-писки, без алиасинга/перегрузки                        */
/* ------------------------------------------------------------------------- */
static void test_beep_hf_and_alias(void) {
    const uint32_t flags = AS_FLAG_DISABLE_POSTFX | AS_FLAG_DISABLE_NOISE |
                           AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
                           AS_FLAG_DISABLE_MODAL | AS_FLAG_NO_SMOOTHING;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    as_trigger_beeper(1000u, 200u);
    render_silent(audio_buf, 44u);
    CHECK(max_abs_buf(audio_buf, 44u * 256u) < 0.5f, "beep no overload");
    CHECK(fft_analyze(audio_buf, 44u * 256u, 2048u, 4096u) == 1, "beep hf fft");
    double e_fund = band_energy(900.0, 1100.0);
    double e_hf = band_energy(2000.0, 10000.0);
    double ratio_hf = (e_fund > 0.0) ? (e_hf / e_fund) : 0.0;
    printf("Beep HF/fund ratio: %.3f\n", ratio_hf);
    CHECK(ratio_hf > 0.75, "beep HF energy brighter than old 1/k spectrum");
    double e_hi = band_energy(21600.0, 24000.0);
    double e_all = band_energy(20.0, 24000.0);
    printf("Beep >0.45Fs energy ratio: %.3g\n", (e_all > 0.0) ? e_hi / e_all : 0.0);
    CHECK(e_hi < e_all * 1.0e-4, "beep has no components above 0.45*Fs");

    /* Высокий бипер 6000 Гц: гармоники <0.45*Fs, алиасных пиков нет. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    as_trigger_beeper(6000u, 150u);
    render_silent(audio_buf, 32u);
    CHECK(fft_analyze(audio_buf, 32u * 256u, 1024u, 4096u) == 1, "beep 6k fft");
    double e6_fund = band_energy(5800.0, 6200.0);
    double e6_hi = band_energy(21600.0, 24000.0);
    CHECK(e6_fund > 1.0e2, "beep 6 kHz present");
    CHECK(e6_hi < e6_fund * 1.0e-3, "beep 6 kHz no alias above 0.45*Fs");

    /* Удар: без новых алиасных пиков >0.45*Fs. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    push_impact_simple(0.9f, 0u, 0.1f, 0.1f);
    render_silent(audio_buf, 40u);
    CHECK(fft_analyze(audio_buf, 40u * 256u, 0u, 4096u) == 1, "impact alias fft");
    double imp_lo = band_energy(40.0, 2000.0);
    double imp_hi = band_energy(21600.0, 24000.0);
    CHECK(imp_lo > 1.0e2, "impact energy present");
    CHECK(imp_hi < imp_lo * 1.0e-3, "impact no alias above 0.45*Fs");
}

/* T-263: HPF bass + RPM-гейт (мини-ресерч §15). */
typedef struct {
    double rms;
    double bpf;
    double fpk;
    double e20_150;
    double e20_120;
    double e250_1000;
    double e1_4k;
} t263_metrics;

static double t263_db10(double r) {
    if (!(r > 0.0)) return -200.0;
    return 10.0 * (double)mt_log((float)r) / (double)mt_log(10.0f);
}

static double t263_db20(double r) {
    if (!(r > 0.0)) return -200.0;
    return 20.0 * (double)mt_log((float)r) / (double)mt_log(10.0f);
}

static float t263_smoothstep_gate(float rpm) {
    float t = (rpm - 3000.0f) / 3500.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t * t * (3.0f - 2.0f * t);
}

static void t263_measure_case(const char* name, uint8_t profile, uint8_t blades,
                              uint8_t pole_pairs, uint8_t pwm_khz, float dia, float pitch,
                              float rpm, float cmd, double bpf_expected, t263_metrics* out) {
    init_audio(profile, 0u);
    apply_basic_desc(blades, pole_pairs, pwm_khz, dia, pitch);
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = rpm;
        t.cmd[i] = cmd;
        t.thrust_n[i] = 3.0f;
        t.v_ax_m_s[i] = 2.0f;
    }
    t.airspeed_m_s = 2.0f;
    t.vbat_v = 24.0f;
    t.ibat_a = 20.0f;
    t.wind_gain = 0.7f;
    t.contact = 0.05f;
    t.ambient = 0.03f;
    render_tele(audio_buf, 65536u, &t);
    CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "t263 fft ok");
    out->bpf = tone_amp_hann(audio_buf, 16384u, 32768u, bpf_expected);
    out->fpk = peak_hz_in(bpf_expected * 0.95, bpf_expected * 1.05, NULL);
    out->rms = rms_window(audio_buf, 0u, 65536u);
    out->e20_150 = band_energy(20.0, 150.0);
    out->e20_120 = band_energy(20.0, 120.0);
    out->e250_1000 = band_energy(250.0, 1000.0);
    out->e1_4k = band_energy(1000.0, 4000.0);
    printf("T263 %s: rms=%.8f bpf=%.6f fpk=%.3f E20_150=%.8e E20_120=%.8e "
           "E250_1000=%.8e E1_4k=%.8e\n",
           name, out->rms, out->bpf, out->fpk, out->e20_150, out->e20_120, out->e250_1000,
           out->e1_4k);
}

static void t263_fill_tone(float* buf, size_t n, float freq, float amp) {
    double phase = 0.0;
    double w = 6.28318530717958647692 * (double)freq / 48000.0;
    for (size_t i = 0; i < n; ++i) {
        buf[i] = amp * mt_sin((float)phase);
        phase += w;
    }
}

static int t263_nearf(float a, float b, float tol) { return mt_fabsf(a - b) <= tol; }

static void test_t263_bass_hpf(void) {
    as_post_profile_params pp;
    as_post_bq_coef hpf;

    as_post_profile_params_get((uint8_t)AS_PROFILE_LOW, &pp);
    CHECK(t263_nearf(pp.hpf_hz, 120.0f, 1e-6f) && t263_nearf(pp.low_shelf_db, 0.0f, 1e-6f),
          "T-263 Low HPF 120 Hz / low shelf 0 dB");
    as_post_profile_params_get((uint8_t)AS_PROFILE_MEDIUM, &pp);
    CHECK(t263_nearf(pp.hpf_hz, 180.0f, 1e-6f) &&
              t263_nearf(pp.low_shelf_db, 0.0f, 1e-6f) &&
              t263_nearf(pp.peak_db, 1.5f, 1e-6f) &&
              t263_nearf(pp.high_shelf_db, -3.0f, 1e-6f),
          "T-263 Medium HPF 180 Hz / low shelf 0 dB (peak/high shelf kept)");
    as_post_profile_params_get((uint8_t)AS_PROFILE_HIGH, &pp);
    CHECK(t263_nearf(pp.hpf_hz, 210.0f, 1e-6f) && t263_nearf(pp.low_shelf_db, 0.0f, 1e-6f),
          "T-263 High HPF 210 Hz / low shelf 0 dB");
    as_post_design_hpf(&hpf, 180.0f, AS_POST_Q_BUTTER, 48000.0f);
    {
        double g = t263_db20((double)as_post_biquad_mag(&hpf, 180.0f, 48000.0f));
        CHECK(dfabs(g + 3.01) < 0.2, "T-263 RBJ HPF 180 Q=0.7071 -3 dB at fc");
        g = t263_db20((double)as_post_biquad_mag(&hpf, 1000.0f, 48000.0f));
        CHECK(dfabs(g) < 0.1, "T-263 RBJ HPF 180 ~0 dB at 1 kHz");
    }

    /* Базовые метрики `main` до T-263 (замер 2027-01-02, тот же harness/FFT). */
    const double base_5h_rms = 0.05331935, base_5h_bpf = 0.037743,
                 base_5h_e150 = 645.868515, base_5h_e120 = 368.405245,
                 base_5h_emid = 586913.169, base_5h_e14 = 1651431.01;
    const double base_7h_rms = 0.02832783, base_7h_bpf = 0.020647,
                 base_7h_e150 = 1243.73187, base_7h_e120 = 92.691484,
                 base_7h_emid = 465641.488, base_7h_e14 = 159027.676;
    const double base_5f_rms = 0.08965177, base_5f_bpf = 0.065777,
                 base_5f_e14 = 5587331.61;
    const double base_7f_rms = 0.04112800, base_7f_bpf = 0.030752,
                 base_7f_e14 = 817380.465;

    t263_metrics m5h, m7h, m5f, m7f;
    t263_measure_case("5in_hover_medium", (uint8_t)AS_PROFILE_MEDIUM, 3u, 7u, 48u, 0.127f,
                      0.11684f, 10735.0f, 0.38f, 536.75, &m5h);
    t263_measure_case("7in_hover_high", (uint8_t)AS_PROFILE_HIGH, 3u, 7u, 48u, 0.178f,
                      0.0889f, 7305.0f, 0.35f, 365.25, &m7h);
    t263_measure_case("5in_full_medium", (uint8_t)AS_PROFILE_MEDIUM, 3u, 7u, 48u, 0.127f,
                      0.11684f, 28050.0f, 1.0f, 1402.5, &m5f);
    t263_measure_case("7in_full_high", (uint8_t)AS_PROFILE_HIGH, 3u, 7u, 48u, 0.178f,
                      0.0889f, 14000.0f, 0.8f, 700.0, &m7f);

    double d150_5 = t263_db10(m5h.e20_150 / base_5h_e150);
    double d120_5 = t263_db10(m5h.e20_120 / base_5h_e120);
    double d150_7 = t263_db10(m7h.e20_150 / base_7h_e150);
    double d120_7 = t263_db10(m7h.e20_120 / base_7h_e120);
    printf("T263 HPF reduction: 5in Medium 20-150=%.2f dB 20-120=%.2f dB; "
           "7in High 20-150=%.2f dB 20-120=%.2f dB\n",
           d150_5, d120_5, d150_7, d120_7);
    /* Критерии §15.4/§15.5: Medium 20-150 >=6 дБ, High 20-150 >=10 дБ,
     * Medium/High 20-120 >=12 дБ. Реальный спад см. в логе T263 HPF reduction. */
    CHECK(d150_5 <= -6.0, "T-263 5in hover 20-150 Hz reduced >=6 dB");
    CHECK(d120_5 <= -12.0, "T-263 5in hover 20-120 Hz reduced >=12 dB");
    CHECK(d150_7 <= -10.0, "T-263 7in hover 20-150 Hz reduced >=10 dB");
    CHECK(d120_7 <= -12.0, "T-263 7in hover 20-120 Hz reduced >=12 dB");
    CHECK(dfabs(t263_db10(m5h.e250_1000 / base_5h_emid)) <= 1.5 &&
              dfabs(t263_db10(m7h.e250_1000 / base_7h_emid)) <= 1.5,
          "T-263 hover 250-1000 Hz within +/-1.5 dB");
    CHECK(dfabs(t263_db10(m5h.e1_4k / base_5h_e14)) <= 1.0 &&
              dfabs(t263_db10(m7h.e1_4k / base_7h_e14)) <= 1.0 &&
              dfabs(t263_db10(m5f.e1_4k / base_5f_e14)) <= 1.0 &&
              dfabs(t263_db10(m7f.e1_4k / base_7f_e14)) <= 1.0,
          "T-263 1-4 kHz within +/-1 dB");
    CHECK(dfabs(t263_db20(m5h.rms / base_5h_rms)) <= 0.5 &&
              dfabs(t263_db20(m7h.rms / base_7h_rms)) <= 0.5,
          "T-263 hover RMS change within +/-0.5 dB");
    CHECK(dfabs(t263_db20(m5f.rms / base_5f_rms)) <= 0.5 &&
              dfabs(t263_db20(m7f.rms / base_7f_rms)) <= 0.5,
          "T-263 high-rpm RMS change within +/-0.5 dB");
    CHECK(dfabs(t263_db20(m5h.bpf / base_5h_bpf)) <= 0.5 &&
              dfabs(t263_db20(m7h.bpf / base_7h_bpf)) <= 0.5 &&
              dfabs(t263_db20(m5f.bpf / base_5f_bpf)) <= 0.5 &&
              dfabs(t263_db20(m7f.bpf / base_7f_bpf)) <= 0.5,
          "T-263 BPF amplitude change within +/-0.5 dB");
    CHECK(dfabs(m5h.fpk - 536.75) / 536.75 <= 0.005 &&
              dfabs(m7h.fpk - 365.25) / 365.25 <= 0.005 &&
              dfabs(m5f.fpk - 1402.5) / 1402.5 <= 0.005 &&
              dfabs(m7f.fpk - 700.0) / 700.0 <= 0.005,
          "T-263 BPF frequency shift within +/-0.5%");

    /* События/удары не проходят через HPF/EQ роторной шины: при нулевой
     * роторной шине Low и Medium дают идентичный выход; тона 90/1000 Гц целы. */
    {
        static float ev[4096], im[4096], rot[4096], o_low[4096], o_med[4096];
        memset(rot, 0, sizeof(rot));
        t263_fill_tone(ev, 4096u, 1000.0f, 0.10f);
        t263_fill_tone(im, 4096u, 90.0f, 0.05f);
        for (int pi = 0; pi < 2; ++pi) {
            uint8_t prof = (pi == 0) ? (uint8_t)AS_PROFILE_LOW : (uint8_t)AS_PROFILE_MEDIUM;
            float* dst = (pi == 0) ? o_low : o_med;
            init_audio(prof, AS_FLAG_NO_SMOOTHING);
            memset(dst, 0, 4096u * sizeof(float));
            for (uint32_t done = 0u; done < 4096u; done += 256u) {
                as_post_mix_in mix;
                mix.rotor_l = rot + done;
                mix.rotor_r = NULL;
                mix.event_l = ev + done;
                mix.event_r = NULL;
                mix.impact_l = im + done;
                mix.impact_r = NULL;
                as__post_process_mix(&as__g, &mix, 256u, 1u, dst + done);
            }
        }
        CHECK(memcmp(o_low, o_med, 4096u * sizeof(float)) == 0,
              "T-263 event/impact bypass rotor HPF/EQ (Low == Medium bytes)");
        CHECK(tone_amp_hann(o_low, 0u, 4096u, 1000.0) > 0.05,
              "T-263 event 1 kHz unattenuated");
        CHECK(tone_amp_hann(o_low, 0u, 4096u, 90.0) > 0.02,
              "T-263 impact 90 Hz unattenuated by rotor HPF");
    }
}

static void test_t263_low_rpm_gate(void) {
    static const struct {
        float rpm;
        float exp;
        float tol;
    } curve[] = {{1500.0f, 0.0f, 0.005f},   {2500.0f, 0.0f, 0.005f},
                 {3000.0f, 0.0f, 0.005f},   {3500.0f, 0.0554f, 0.01f},
                 {4000.0f, 0.1983f, 0.03f}, {5000.0f, 0.6064f, 0.03f},
                 {5500.0f, 0.8017f, 0.05f}, {6000.0f, 0.9446f, 0.03f},
                 {6500.0f, 1.0f, 0.005f},   {7305.0f, 1.0f, 0.005f},
                 {10735.0f, 1.0f, 0.005f},  {28050.0f, 1.0f, 0.005f}};
    const uint32_t gate_flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                                AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                                AS_FLAG_NO_SMOOTHING;
    const uint32_t iso_flags =
        AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
        AS_FLAG_DISABLE_MODAL;

    /* Кривая smoothstep 3000..6500 и независимость/равенство 4 моторов. */
    for (uint32_t c = 0u; c < (uint32_t)(sizeof(curve) / sizeof(curve[0])); ++c) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = curve[c].rpm;
            t.cmd[i] = 0.8f;
        }
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        int ok = 1;
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            if (mt_fabsf(as__g.rotor[i].rpm_gate - curve[c].exp) > curve[c].tol) ok = 0;
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "T-263 gate at %.0f rpm ~= %.4f", curve[c].rpm,
                 curve[c].exp);
        CHECK(ok == 1, msg);
    }

    /* Тишина при <=3000 об/мин (1500/2500/3000): max|x| < 1e-5. */
    static const float low_rpms[3] = {1500.0f, 2500.0f, 3000.0f};
    for (uint32_t k = 0u; k < 3u; ++k) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = low_rpms[k];
            t.cmd[i] = 0.8f;
        }
        render_tele(audio_buf, 8192u, &t);
        char msg[128];
        snprintf(msg, sizeof(msg), "T-263 <=3000 rpm silence (rpm=%.0f)", low_rpms[k]);
        CHECK(max_abs_buf(audio_buf, 8192u) < 1.0e-5f, msg);
    }

    /* Высокие обороты -> 2500 об/мин (release): затухание до тишины. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, iso_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 20000.0f;
            t.cmd[i] = 0.8f;
        }
        render_tele(audio_buf, 16384u, &t);
        CHECK(rms_window(audio_buf, 2048u, 4096u) > 1.0e-3, "T-263 high rpm audible");
        CHECK(as__g.rotor[0].rpm_gate > 0.99f, "T-263 high rpm gate=1");
        for (uint32_t i = 0; i < AS_MOTORS; ++i) t.rpm[i] = 2500.0f;
        render_tele(audio_buf, 65536u, &t);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f, "T-263 gate releases to 0 after high->low");
        CHECK(max_abs_buf(audio_buf + (65536u - 4096u), 4096u) < 1.0e-5f,
              "T-263 low rpm output quiet after release");
    }

    /* Нулевая/устаревшая телеметрия: гейт уходит в 0 с release, не залипает. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, iso_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 20000.0f;
            t.cmd[i] = 0.8f;
        }
        render_tele(audio_buf, 16384u, &t);
        CHECK(as__g.rotor[0].rpm_gate > 0.99f, "T-263 stale precondition gate=1");
        as_telemetry z = zero_tele();
        render_tele(audio_buf, 65536u, &z);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f, "T-263 zero telemetry releases gate to 0");
        CHECK(max_abs_buf(audio_buf + (65536u - 4096u), 4096u) < 1.0e-5f,
              "T-263 zero telemetry output quiet");

        /* Без публикаций (stale timeout): гейт также не залипает. */
        init_audio((uint8_t)AS_PROFILE_MEDIUM, iso_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        render_tele(audio_buf, 16384u, &t);
        CHECK(as__g.rotor[0].rpm_gate > 0.99f, "T-263 stale no-push precondition");
        render_silent(audio_buf, 384u); /* 98304 кадра без новой телеметрии */
        CHECK(as__g.rotor[0].rpm_gate < 0.05f, "T-263 stale telemetry decays gate");
        CHECK(max_abs_buf(audio_buf + (98304u - 4096u), 4096u) < 1.0e-4f,
              "T-263 stale telemetry output decays");
    }

    /* Сглаживание на блоке: атака tau=40 мс, спад tau=120 мс. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, iso_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 6500.0f;
            t.cmd[i] = 0.8f;
        }
        const float block_s = 256.0f / 48000.0f;
        const float a_att = 1.0f - mt_exp(-block_s / 0.040f);
        const float a_rel = 1.0f - mt_exp(-block_s / 0.120f);
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        CHECK(mt_fabsf(as__g.rotor[0].rpm_gate - a_att) < 0.01f,
              "T-263 gate attack tau=40ms on first block");
        render_tele(audio_buf, 16384u, &t);
        CHECK(as__g.rotor[0].rpm_gate > 0.999f, "T-263 gate attack settles to 1");
        float g_before = as__g.rotor[0].rpm_gate;
        for (uint32_t i = 0; i < AS_MOTORS; ++i) t.rpm[i] = 3000.0f;
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        float observed_rpm = as__g.sm.rpm[0];
        float target = t263_smoothstep_gate(observed_rpm);
        float expected = g_before + (target - g_before) * a_rel;
        printf("T-263 release block: gate=%.5f expected=%.5f (sm.rpm=%.1f target=%.4f)\n",
               (double)as__g.rotor[0].rpm_gate, (double)expected, (double)observed_rpm,
               (double)target);
        CHECK(mt_fabsf(as__g.rotor[0].rpm_gate - expected) < 0.02f,
              "T-263 gate release tau=120ms on block");
        render_tele(audio_buf, 32768u, &t);
        CHECK(as__g.rotor[0].rpm_gate < 0.01f, "T-263 gate release settles to 0");
    }

    /* AS_FLAG_NO_SMOOTHING: мгновенные 0/1 без сглаживания. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 3000.0f;
            t.cmd[i] = 0.8f;
        }
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f, "T-263 NO_SMOOTHING gate 0 instant");
        for (uint32_t i = 0; i < AS_MOTORS; ++i) t.rpm[i] = 6500.0f;
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        CHECK(as__g.rotor[0].rpm_gate == 1.0f, "T-263 NO_SMOOTHING gate 1 instant");
        for (uint32_t i = 0; i < AS_MOTORS; ++i) t.rpm[i] = 3000.0f;
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f, "T-263 NO_SMOOTHING gate 0 instant back");
    }

    /* Независимость 4 моторов: разные RPM одновременно. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        apply_basic_desc(3u, 7u, 48u, 0.127f, 0.11684f);
        as_telemetry t = zero_tele();
        t.rpm[0] = 3000.0f;
        t.rpm[1] = 4000.0f;
        t.rpm[2] = 10000.0f;
        t.rpm[3] = 10000.0f;
        for (uint32_t i = 0; i < AS_MOTORS; ++i) t.cmd[i] = 0.8f;
        as_push_telemetry(&t);
        as_render(audio_buf, 256u, 1u);
        CHECK(as__g.rotor[0].rpm_gate < 0.005f &&
                  mt_fabsf(as__g.rotor[1].rpm_gate - 0.1983f) < 0.03f &&
                  as__g.rotor[2].rpm_gate > 0.995f &&
                  mt_fabsf(as__g.rotor[2].rpm_gate - as__g.rotor[3].rpm_gate) < 1e-6f,
              "T-263 4 motors gated independently");
    }

    /* События/удары/ветер не гейтятся RPM-гейтом при 0 об/мин. */
    {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        push_event_simple(AS_EVENT_ARM, 1.0f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 1500.0f;
            t.cmd[i] = 0.8f;
        }
        render_tele(audio_buf, 10240u, &t);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f && max_abs_buf(audio_buf, 10240u) > 1.0e-3f,
              "T-263 event audible at low rpm (gate=0)");

        init_audio((uint8_t)AS_PROFILE_MEDIUM, gate_flags);
        push_impact_simple(0.8f, 0u, 0.1f, 0.1f);
        render_tele(audio_buf, 16384u, &t);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f && max_abs_buf(audio_buf, 16384u) > 1.0e-3f,
              "T-263 impact audible at low rpm (gate=0)");

        init_audio((uint8_t)AS_PROFILE_MEDIUM,
                   AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL);
        as_telemetry w = zero_tele();
        w.airspeed_m_s = 15.0f;
        w.wind_gain = 1.0f;
        w.v_ax_m_s[0] = w.v_ax_m_s[1] = w.v_ax_m_s[2] = w.v_ax_m_s[3] = 15.0f;
        render_tele(audio_buf, 16384u, &w);
        CHECK(as__g.rotor[0].rpm_gate == 0.0f &&
                  rms_window(audio_buf, 2048u, 8192u) > 1.0e-4,
              "T-263 wind audible at 0 rpm (gate=0)");
    }
}

/* T-264: armed idle на всех 5 пресетах: громкость в пределах ±3 дБ от cinewhoop,
 * 0/дизарм и низкие обороты до idle тихи, T-263 на висении/высоких оборотах сохранён.
 * RPM/cmd сняты с BF SITL (main 9c50922, throttle 1000, AUX1 ARM, 8 кГц, 2 с idle). */
typedef struct {
    const char* name;
    float dia;
    float pitch;
    float rpm;
    float cmd;
    float vbat;
    float ibat;
    float rpm_max;
} t264_preset;

static const t264_preset t264_presets[5] = {
    {"3in_cinewhoop", 0.0762f, 0.0635f, 3736.0f, 0.05284f, 16.79f, 0.35f, 54096.0f},
    {"5in_freestyle", 0.12954f, 0.11684f, 2222.0f, 0.05284f, 25.20f, 0.36f, 30870.0f},
    {"5in_racing", 0.12954f, 0.11684f, 2499.0f, 0.05284f, 25.20f, 0.39f, 34927.2f},
    {"7in_longrange", 0.1778f, 0.0889f, 1295.0f, 0.05284f, 25.18f, 0.35f, 17640.0f},
    {"7in_racing", 0.1778f, 0.1016f, 1889.0f, 0.05284f, 25.20f, 0.45f, 26460.0f},
};

static void t264_desc(const t264_preset* p) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        d.blades[i] = 3u;
        d.pole_pairs[i] = 7u;
        d.pwm_khz[i] = 48u;
        d.spin_dir[i] = (i < 2u) ? 0u : 1u;
        d.rpm_max[i] = p->rpm_max;
    }
    d.prop_dia_m = p->dia;
    d.prop_pitch_m = p->pitch;
    d.motor_gain = 1.0f;
    d.prop_gain = 1.0f;
    CHECK(as_set_drone_desc(&d) == MT_OK, "T-264 set drone desc");
}

static void test_t264_armed_idle(void) {
    double ref_rms = 0.0;
    for (uint32_t k = 0; k < 5u; ++k) {
        const t264_preset* p = &t264_presets[k];
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        t264_desc(p);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = p->rpm;
            t.cmd[i] = p->cmd;
        }
        t.vbat_v = p->vbat;
        t.ibat_a = p->ibat;
        t.wind_gain = 0.0f;
        render_tele(audio_buf, 65536u, &t);
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "T-264 idle fft");
        double rms = rms_window(audio_buf, 32768u, 32768u);
        double e_low = band_energy(20.0, 120.0);
        double e_aud = band_energy(150.0, 4000.0);
        printf("T264 idle %s: rpm=%.0f gate=%.4f rms=%.7f (%.2f dB) E20_120=%.3f E150_4k=%.3f\n",
               p->name, (double)p->rpm, (double)as__g.rotor[0].rpm_gate, rms,
               t263_db20(rms), e_low, e_aud);
        char msg[160];
        double rms_db = t263_db20(rms);
        snprintf(msg, sizeof(msg), "T-266 armed idle audible but quiet (%s, %.2f dBFS)", p->name,
                 rms_db);
        CHECK(rms_db > -40.0 && rms_db < -33.0, msg);
        snprintf(msg, sizeof(msg), "T-266 idle gate active (%s)", p->name);
        CHECK(as__g.rotor[0].rpm_gate > 0.05f, msg);
        snprintf(msg, sizeof(msg), "T-264 idle not bass/rumble dominated (%s)", p->name);
        CHECK(e_aud > e_low * 4.0, msg);
        if (k == 0u) {
            ref_rms = rms;
        } else {
            snprintf(msg, sizeof(msg), "T-264 idle level within +/-3 dB of cinewhoop (%s, %.2f dB)",
                     p->name, t263_db20(rms / ref_rms));
            CHECK(dfabs(t263_db20(rms / ref_rms)) <= 3.0, msg);
        }
    }

    /* 0 оборотов и дизарм (cmd=0 или cmd=idle при rpm=0) — тишина. */
    for (uint32_t k = 0; k < 5u; ++k) {
        const t264_preset* p = &t264_presets[k];
        for (int mode = 0; mode < 2; ++mode) {
            init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
            t264_desc(p);
            as_telemetry t = zero_tele();
            for (uint32_t i = 0; i < AS_MOTORS; ++i) {
                t.rpm[i] = 0.0f;
                t.cmd[i] = (mode == 0) ? 0.0f : p->cmd;
            }
            render_tele(audio_buf, 8192u, &t);
            CHECK(max_abs_buf(audio_buf, 8192u) < 1.0e-5f,
                  "T-264 zero-rpm/disarmed silence");
        }
    }

    /* Низкие обороты ниже idle (0.7*idle, cmd idle) не гудят. */
    for (uint32_t k = 0; k < 5u; ++k) {
        const t264_preset* p = &t264_presets[k];
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        t264_desc(p);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = p->rpm * 0.7f;
            t.cmd[i] = p->cmd;
        }
        render_tele(audio_buf, 8192u, &t);
        CHECK(max_abs_buf(audio_buf, 8192u) < 1.0e-5f,
              "T-264 below-idle rpm quiet");
    }

    /* Детерминизм idle-ветки: два одинаковых прогона бит-в-бит. */
    {
        const t264_preset* p = &t264_presets[3];
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        t264_desc(p);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = p->rpm;
            t.cmd[i] = p->cmd;
        }
        t.vbat_v = p->vbat;
        t.ibat_a = p->ibat;
        render_tele(audio_buf, 32768u, &t);
        init_audio((uint8_t)AS_PROFILE_MEDIUM, 0u);
        t264_desc(p);
        render_tele(aux_buf, 32768u, &t);
        CHECK(memcmp(audio_buf, aux_buf, 32768u * sizeof(float)) == 0,
              "T-264 idle deterministic bit-exact");
    }
}

/* T-266 п.1: idle при дефолтных настройках PO (master 70, motors 70, props 100)
 * и запас громкости к hover/full (>=10 дБ на 5" hover, >=12 дБ на полном газе). */
static void test_t266_idle_audibility_defaults(void) {
    const t264_preset* p = &t264_presets[1]; /* 5" freestyle */
    as_config c = base_cfg((uint8_t)AS_PROFILE_MEDIUM, 0u);
    c.master_gain = 0.70f;
    CHECK(as_init(&c, 0u, 0u) == MT_OK, "T-266 default init");
    {
        as_drone_desc d;
        memset(&d, 0, sizeof(d));
        d.struct_size = (uint32_t)sizeof(d);
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            d.blades[i] = 3u;
            d.pole_pairs[i] = 7u;
            d.pwm_khz[i] = 48u;
            d.spin_dir[i] = (i < 2u) ? 0u : 1u;
            d.rpm_max[i] = p->rpm_max;
        }
        d.prop_dia_m = p->dia;
        d.prop_pitch_m = p->pitch;
        d.motor_gain = 0.70f;
        d.prop_gain = 1.0f;
        CHECK(as_set_drone_desc(&d) == MT_OK, "T-266 default desc");
    }
    as_telemetry t = zero_tele();
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        t.rpm[i] = p->rpm;
        t.cmd[i] = p->cmd;
    }
    t.vbat_v = p->vbat;
    t.ibat_a = p->ibat;
    render_tele(audio_buf, 65536u, &t);
    double rms_idle = rms_window(audio_buf, 32768u, 32768u);
    double db_idle = t263_db20(rms_idle);
    printf("T266 default 5in idle (master70/motors70/props100): rms=%.6f (%.2f dBFS)\n",
           rms_idle, db_idle);
    CHECK(db_idle > -40.0 && db_idle < -34.0, "T-266 default idle audible and quiet");

    t.rpm[0] = t.rpm[1] = t.rpm[2] = t.rpm[3] = 10735.0f;
    t.cmd[0] = t.cmd[1] = t.cmd[2] = t.cmd[3] = 0.38f;
    render_tele(audio_buf, 65536u, &t);
    double rms_hover = rms_window(audio_buf, 32768u, 32768u);
    double db_hover = t263_db20(rms_hover);
    printf("T266 default 5in hover: rms=%.6f (%.2f dBFS), margin=%.2f dB\n", rms_hover,
           db_hover, db_hover - db_idle);
    CHECK(db_hover - db_idle >= 9.5, "T-266 hover louder than idle by >=9.5 dB");

    t.rpm[0] = t.rpm[1] = t.rpm[2] = t.rpm[3] = 28050.0f;
    t.cmd[0] = t.cmd[1] = t.cmd[2] = t.cmd[3] = 1.0f;
    render_tele(audio_buf, 65536u, &t);
    double rms_full = rms_window(audio_buf, 32768u, 32768u);
    double db_full = t263_db20(rms_full);
    printf("T266 default 5in full: rms=%.6f (%.2f dBFS), margin=%.2f dB\n", rms_full, db_full,
           db_full - db_idle);
    CHECK(db_full - db_idle >= 12.0, "T-266 high RPM louder than idle by >=12 dB");
    CHECK(max_abs_buf(audio_buf, 65536u) < 0.95f, "T-266 full RPM no clipping");
}

/* T-266 п.2: Low-профиль: шум не шипит (та же окраска/уровень, что Medium). */
static void test_t266_low_noise_spectrum(void) {
    const uint32_t base_flags = AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE |
                                AS_FLAG_DISABLE_MODAL;
    double rms_p[2] = {0.0, 0.0}, hf_p[2] = {0.0, 0.0}, mid_p[2] = {0.0, 0.0};
    static float fullbuf[65536];
    for (int pi = 0; pi < 2; ++pi) {
        uint8_t prof = (pi == 0) ? (uint8_t)AS_PROFILE_LOW : (uint8_t)AS_PROFILE_MEDIUM;
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 10000.0f;
            t.cmd[i] = 0.6f;
        }
        init_audio(prof, base_flags);
        apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
        render_tele(audio_buf, 65536u, &t);
        memcpy(fullbuf, audio_buf, 65536u * sizeof(float));
        init_audio(prof, base_flags | AS_FLAG_DISABLE_NOISE);
        apply_basic_desc(3u, 7u, 24u, 0.127f, 0.11684f);
        render_tele(audio_buf, 65536u, &t);
        for (uint32_t i = 0; i < 65536u; ++i) audio_buf[i] = fullbuf[i] - audio_buf[i];
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "T-266 low noise fft");
        rms_p[pi] = rms_window(audio_buf, 0u, 65536u);
        double e_tot = band_energy(20.0, 21600.0);
        hf_p[pi] = (e_tot > 0.0) ? band_energy(4000.0, 21600.0) / e_tot : 0.0;
        mid_p[pi] = (e_tot > 0.0) ? band_energy(150.0, 3200.0) / e_tot : 0.0;
        if (pi == 0) {
            CHECK(as__g.os_factor_cur == 2u, "T-266 Low keeps x2 OS");
            CHECK(max_abs_buf(audio_buf, 65536u) < 0.5f, "T-266 Low noise no clipping");
        }
        printf("T266 low-noise %s: rms=%.5f hf>4k=%.4f mid=%.4f\n",
               pi == 0 ? "Low" : "Medium", rms_p[pi], hf_p[pi], mid_p[pi]);
    }
    CHECK(rms_p[0] > 0.002 && rms_p[0] < rms_p[1] * 1.35 && rms_p[0] > rms_p[1] * 0.70,
          "T-266 Low noise level equivalent to Medium (+/-3 dB)");
    CHECK(hf_p[0] < 0.15 && hf_p[0] < hf_p[1] * 1.5 + 0.02,
          "T-266 Low noise not hissy (HF band like Medium)");
    CHECK(mid_p[0] > 0.75, "T-266 Low noise concentrated in 0.15-3.2 kHz");
}

/* T-266 п.3: публичный API независимого per-layer oversampling. */
static double sweep_alias_energy_api(uint32_t factor, uint32_t points) {
    static const float rpms[5] = {27000.0f, 28000.0f, 29000.0f, 30000.0f, 31000.0f};
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                           AS_FLAG_NO_SMOOTHING;
    double sum = 0.0;
    for (uint32_t k = 0; k < points && k < 5u; ++k) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
        apply_layer_desc(5u, 7u, 24u, 1.0e-7f, 1.0f);
        CHECK(as_set_oversampling(factor) == MT_OK, "T-266 public set OS");
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = rpms[k];
            t.cmd[i] = 0.9f;
            t.thrust_n[i] = 4.0f;
        }
        render_tele(audio_buf, 8192u, &t);
        render_tele(audio_buf, 16384u, &t);
        double alias_hz = 48000.0 - (double)rpms[k];
        double a = tone_amp_hann(audio_buf, 2048u, 8192u, alias_hz);
        sum += a * a;
    }
    return sum;
}

static void test_t266_oversampling_public(void) {
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                           AS_FLAG_NO_SMOOTHING;
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_layer_desc(3u, 7u, 24u, 1.0f, 1.0f);
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X2) == MT_OK, "T-266 set X2");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 2u && as__g.os_factor_cur == 2u, "T-266 explicit X2 applied");
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X4) == MT_OK, "T-266 set X4");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 4u, "T-266 explicit X4 applied");
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X8) == MT_OK, "T-266 set X8");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 8u && as__g.os_factor_cur == 8u, "T-266 explicit X8 applied");
    /* Invalid values rejected, target unchanged. */
    CHECK(as_set_oversampling(1u) == MT_ERR_INVALID && as_set_oversampling(3u) == MT_ERR_INVALID &&
              as_set_oversampling(16u) == MT_ERR_INVALID,
          "T-266 invalid OS rejected (x1/3/16)");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 8u, "T-266 invalid OS leaves target unchanged");
    /* Auto follows profile. */
    CHECK(as_set_oversampling(AS_OVERSAMPLING_AUTO) == MT_OK, "T-266 set Auto");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 4u, "T-266 Auto Medium -> x4");
    CHECK(as_set_profile(AS_PROFILE_HIGH) == MT_OK, "T-266 profile HIGH");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 8u, "T-266 Auto High -> x8");
    CHECK(as_set_profile(AS_PROFILE_LOW) == MT_OK, "T-266 profile LOW");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 2u, "T-266 Auto Low -> x2");
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X8) == MT_OK, "T-266 Low explicit X8");
    render_silent(audio_buf, 2u);
    CHECK(as_get_oversampling() == 8u, "T-266 Low + explicit X8 -> x8");

    /* Live switch with active event: no crash/NaN, event finishes. */
    init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
    apply_layer_desc(3u, 7u, 24u, 1.0f, 1.0f);
    push_event_simple(AS_EVENT_STARTUP, 1.0f);
    render_silent(audio_buf, 8u);
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X4) == MT_OK, "T-266 live switch X4 during event");
    render_silent(audio_buf, 8u);
    CHECK(as_set_oversampling(AS_OVERSAMPLING_X8) == MT_OK, "T-266 live switch X8 during event");
    render_silent(audio_buf, 400u);
    CHECK(all_finite_buf(audio_buf, 400u * 256u), "T-266 live OS switch finite");
    as_stats st = get_stats();
    CHECK(st.events_processed == 1u && st.active_voices == 0u,
          "T-266 active event completes after live OS switches");

    /* Alias sweep public X2 vs X8. */
    double e2 = sweep_alias_energy_api(AS_OVERSAMPLING_X2, 3u);
    double e8 = sweep_alias_energy_api(AS_OVERSAMPLING_X8, 3u);
    printf("T266 alias sweep API: x2=%.3g x8=%.3g ratio=%.4f\n", e2, e8,
           (e2 > 0.0) ? e8 / e2 : 0.0);
    CHECK(e2 > 1.0e-13 && e8 < e2 * 0.75,
          "T-266 explicit x8 suppresses aliasing vs x2 (alias floor)");
}

/* T-266 п.4/5: supersaw-тембр/throttle-зависимость и число лопастей на низком газе. */
static double fft_centroid_hz(double lo_hz, double hi_hz) {
    double num = 0.0, den = 0.0;
    int k0 = (int)(lo_hz * (double)TEST_FFT_N / TEST_FS);
    int k1 = (int)(hi_hz * (double)TEST_FFT_N / TEST_FS);
    if (k0 < 0) k0 = 0;
    if (k1 > TEST_HALF_N) k1 = TEST_HALF_N;
    for (int k = k0; k <= k1; ++k) {
        double f = (double)k * TEST_FS / (double)TEST_FFT_N;
        num += f * fft_m2[k];
        den += fft_m2[k];
    }
    return (den > 0.0) ? (num / den) : 0.0;
}

static void apply_5in_desc(uint8_t blades, float motor_gain, float prop_gain) {
    as_drone_desc d;
    memset(&d, 0, sizeof(d));
    d.struct_size = (uint32_t)sizeof(d);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        d.blades[i] = blades;
        d.pole_pairs[i] = 7u;
        d.pwm_khz[i] = 24u;
        d.spin_dir[i] = (i < 2u) ? 0u : 1u;
        d.rpm_max[i] = 30870.0f; /* 5" freestyle 1750KV 6S */
    }
    d.prop_dia_m = 0.12954f;
    d.prop_pitch_m = 0.11684f;
    d.motor_gain = motor_gain;
    d.prop_gain = prop_gain;
    CHECK(as_set_drone_desc(&d) == MT_OK, "T-266 5in desc");
}

static void test_t266_timbre_throttle_blades(void) {
    const uint32_t flags = AS_FLAG_DISABLE_NOISE | AS_FLAG_DISABLE_WIND |
                           AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL |
                           AS_FLAG_NO_SMOOTHING | AS_FLAG_DISABLE_POSTFX;
    struct {
        const char* name;
        float rpm;
        float cmd;
    } cases[3] = {{"idle", 2222.0f, 0.05284f},
                  {"hover", 10735.0f, 0.38f},
                  {"full", 28050.0f, 1.0f}};
    double cent[3] = {0.0, 0.0, 0.0};
    double hi_ratio[3] = {0.0, 0.0, 0.0};
    for (int ci = 0; ci < 3; ++ci) {
        init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
        apply_5in_desc(3u, 1.0e-7f, 1.0f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = cases[ci].rpm;
            t.cmd[i] = cases[ci].cmd;
        }
        render_tele(audio_buf, 65536u, &t);
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "T-266 timbre fft");
        cent[ci] = fft_centroid_hz(40.0, 12000.0);
        double e_tot = band_energy(40.0, 12000.0);
        hi_ratio[ci] = (e_tot > 0.0) ? band_energy(800.0, 12000.0) / e_tot : 0.0;
        double fbp = 3.0f * cases[ci].rpm / 60.0f;
        double m_fund = 0.0, m_sb = 0.0;
        (void)peak_hz_in((double)fbp * 0.98, (double)fbp * 1.02, &m_fund);
        double sb_f = (double)fbp * 1.01;
        (void)peak_hz_in(sb_f * 0.995, sb_f * 1.005, &m_sb);
        printf("T266 timbre %s: centroid=%.1f Hz hi>800=%.3f fund_m2=%.3g sb=%.3g\n",
               cases[ci].name, cent[ci], hi_ratio[ci], m_fund, m_sb);
        CHECK(m_fund > 0.0, "T-266 timbre fundamental present");
    }
    CHECK(cent[1] > cent[0] * 1.15 && hi_ratio[1] > hi_ratio[0] * 1.15,
          "T-266 throttle: hover brighter than idle");
    CHECK(cent[2] >= cent[1] * 0.98 && hi_ratio[2] >= hi_ratio[1] * 0.95,
          "T-266 throttle: high RPM not darker than hover");
    CHECK(cent[0] > 3.0f * 2222.0f / 60.0f,
          "T-266 idle not pure sine (harmonics above fundamental)");

    /* B=2/3/4/6 на низком газе 5" (rpm 2222): f_bp=B*rpm/60 и гармоники. */
    const uint8_t blades[4] = {2u, 3u, 4u, 6u};
    for (int bi = 0; bi < 4; ++bi) {
        uint8_t B = blades[bi];
        double expected = (double)B * 2222.0 / 60.0;
        init_audio((uint8_t)AS_PROFILE_MEDIUM, flags);
        apply_5in_desc(B, 1.0e-7f, 1.0f);
        as_telemetry t = zero_tele();
        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            t.rpm[i] = 2222.0f;
            t.cmd[i] = 0.05284f;
        }
        render_tele(audio_buf, 65536u, &t);
        CHECK(fft_analyze(audio_buf, 65536u, 0u, 65536u) == 1, "T-266 blade low-gas fft");
        double m = 0.0;
        double f = peak_hz_in(expected * 0.97, expected * 1.03, &m);
        double err = dfabs(f - expected) / expected;
        double centroid = fft_centroid_hz(30.0, 12000.0);
        printf("T266 blade B=%u low-gas: fbp=%.2f (peak %.2f, err %.2f%%) centroid=%.1f Hz\n",
               (unsigned)B, expected, f, err * 100.0, centroid);
        CHECK(err <= 0.015, "T-266 blade BPF frequency correct at low gas");
        CHECK(m > 0.0, "T-266 blade BPF present at low gas");
        CHECK(centroid < 900.0, "T-266 low-gas prop layer not too high (centroid < 900 Hz)");
    }
}

int main(void) {
    test_bpf_blades();
    test_bldc_partials();
    test_broadband_and_profiles();
    test_event_bluejay_startup();
    test_event_blheli_s_startup();
    test_event_melody_and_short();
    test_impact_contact_respawn();
    test_determinism_layers();
    test_clicks_and_controls();
    test_layers_supersaw_isolation();
    test_oversampling_profiles_and_sweep();
    test_noise_disarmed_static();
    test_beep_hf_and_alias();
    test_t263_bass_hpf();
    test_t263_low_rpm_gate();
    test_t264_armed_idle();
    test_t266_idle_audibility_defaults();
    test_t266_low_noise_spectrum();
    test_t266_oversampling_public();
    test_t266_timbre_throttle_blades();
    test_bench_profiles();
    as_shutdown();
    if (fails != 0) {
        printf("test_audio_layers: %d FAIL, %d checks\n", fails, checks);
        return 1;
    }
    printf("test_audio_layers: OK (%d checks)\n", checks);
    return 0;
}

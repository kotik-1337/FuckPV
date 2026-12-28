/* SPDX-License-Identifier: MIT */
/* test_t212_parity.c — T-212: unit-тесты паритета RC-тайминга и IMU-конвейера
 * CR<->BF. Собирается для обоих бэкендов (cleanroom/betaflight); проверяет
 * инварианты, которые обязаны совпадать в обоих трактах:
 *  - измеренный RX-интервал 4000 мкс -> 250 Гц, auto-cutoff 93 Гц, фаза
 *    rx_new = кадр + 3 тика (375 мкс), последний rx_new кратен 375 по модулю
 *    интервала;
 *  - моторный фронт на скачок стика конечный и в допуске;
 *  - gyroUnfilt совпадает с эталоном общей imu_model.c (тот же seed/входы),
 *    overflow latch срабатывает по устойчивому сырому >0.98*FSR и сбрасывается
 *    после >50 мс ниже 0.925*FSR.
 */
#include "mt_api/fc_sitl.h"
#include "mt_api/core_math.h"
#include "fc_parity_test_hooks.h"
#include "imu_model.h"

#include <stdio.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
            fails++;                                                           \
        }                                                                      \
    } while (0)

static fc_config make_cfg(void) {
    fc_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.abi_version = FC_SITL_ABI_VERSION;
    c.master_seed = 12345u;
    c.profile = (uint8_t)FC_PROFILE_HIGH;
    c.gyro_model = (uint8_t)FC_GYRO_ICM42688P;
    c.imu_mode = (uint8_t)FC_IMU_INTERNAL;
    c.loop_rate_hz = (uint16_t)FC_LOOP_8K;
    c.imu.odr_hz = 8000u;
    c.imu.gyro_fsr_dps = 2000.0f;
    c.imu.accel_fsr_g = 16.0f;
    c.imu.temperature_c = 25.0f;
    c.imu.gyro_arw_dps_sqrthz = 0.0028f;
    c.imu.gyro_bias_instability_dps = 0.01f;
    c.imu.gyro_bias_tau_s = 300.0f;
    c.imu.gyro_bias0_dps = 0.05f;
    c.imu.gyro_scale_error_ppm = 400.0f;
    c.imu.accel_noise_density_mps2_sqrthz = 0.0007f;
    c.imu.accel_bias_mps2 = 0.02f;
    c.imu.accel_scale_error_ppm = 200.0f;
    c.imu.aaf_cutoff_hz = 258u;
    c.imu.ui_filter_bw = 15u;
    c.imu.quantize = 0u;
    c.imu.clamp_enable = 1u;
    for (int m = 0; m < 4; m++) {
        c.vib.motor_harmonic_dps[m][0] = 1.2f;
        c.vib.motor_harmonic_dps[m][1] = 0.5f;
        c.vib.motor_harmonic_dps[m][2] = 0.8f;
        c.vib.blade_count[m] = 3.0f;
        c.vib.imbalance[m] = 0.2f;
    }
    c.vib.frame_resonance_hz[0] = 120.0f;
    c.vib.frame_resonance_hz[1] = 175.0f;
    c.vib.frame_resonance_hz[2] = 240.0f;
    c.vib.frame_q[0] = 10.0f;
    c.vib.frame_q[1] = 10.0f;
    c.vib.frame_q[2] = 10.0f;
    c.vib.frame_coupling_dps = 0.5f;
    c.vib.broadband_dps = 0.15f;
    c.vib.accel_vibration_mps2 = 1.5f;
    c.vib.rotor_min_hz = 100.0f;
    c.vib.rotor_max_hz = 400.0f;
    c.osd.mode = (uint8_t)FC_OSD_MODE_NONE;
    c.osd.cols = (uint8_t)FC_OSD_COLS;
    c.osd.rows = (uint8_t)FC_OSD_ROWS;
    c.osd.framerate_hz = 12u;
    c.rx.proto = (uint8_t)FC_RX_CRSF;
    c.rx.rate_hz = 250u;
    c.rx.channel_count = 16u;
    c.board.cell_count = 6u;
    c.board.motor_pole_pairs = 7u;
    c.board.gyro_spi_bus = 1u;
    c.board.flash_size_mb = 16u;
    return c;
}

static fc_rc_input make_rc(uint16_t thr, uint16_t roll, uint16_t aux) {
    fc_rc_input r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 16; i++) r.rc_us[i] = 1500u;
    r.rc_us[0] = roll;
    r.rc_us[2] = thr;
    r.rc_us[4] = aux;
    r.channel_count = 16u;
    return r;
}

static fc_sensors make_sensors(uint64_t tick, float gx, float gy, float gz) {
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.tick = (mt_tick_t)tick;
    s.gyro_rad_s.x = gx;
    s.gyro_rad_s.y = gy;
    s.gyro_rad_s.z = gz;
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 5.0f;
    s.motor_cmd[0] = 0.30f;
    s.motor_cmd[1] = 0.25f;
    s.motor_cmd[2] = 0.35f;
    s.motor_cmd[3] = 0.28f;
    s.esc_erpm[0] = 10000.0f;
    s.esc_erpm[1] = 9000.0f;
    s.esc_erpm[2] = 11000.0f;
    s.esc_erpm[3] = 10500.0f;
    s.temperature_c = 35.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL |
                   FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT | FC_SENSOR_VALID_TEMP;
    return s;
}

static int16_t round_i16(float x) {
    if (!(x == x)) return 0;
    if (x > 32767.0f) x = 32767.0f;
    if (x < -32768.0f) x = -32768.0f;
    float r = x >= 0.0f ? x + 0.5f : x - 0.5f;
    int32_t v = (int32_t)r;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

static void test_rc_timing_and_phase(void) {
    fc_config cfg = make_cfg();
    cfg.gyro_model = (uint8_t)FC_GYRO_IDEAL;
    cfg.imu_mode = (uint8_t)FC_IMU_EXTERNAL;
    cfg.vib.broadband_dps = 0.0f;
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "create rc timing ctx");
    if (!c) return;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    float motor_at_step = 0.0f;
    for (uint64_t t = 0; t < 24000u; t++) {
        /* BF разрешает ARM только при низком газе; после ARM поднимаем газ. */
        const uint16_t thr = t < 5600u ? 1000u : 1253u;
        fc_rc_input rc = make_rc(thr, 1500u, t < 5200u ? 1000u : 2000u);
        if (t >= 16000u) rc.rc_us[0] = 1600u; /* фронт стика */
        fc_set_rc(c, &rc);
        fc_sensors s = make_sensors(t, 0.0f, 0.0f, 0.0f);
        fc_step(c, &s, &out);
        if (t == 16200u)
            motor_at_step = (out.motor_cmd[0] + out.motor_cmd[1] + out.motor_cmd[2] +
                             out.motor_cmd[3]) * 0.25f;
        for (int i = 0; i < 4; i++)
            CHECK(mt_is_finite(out.motor_cmd[i]), "motor finite");
    }
    fc_parity_diag d;
    memset(&d, 0, sizeof(d));
    CHECK(fc_parity_diag_get(c, &d) == 0, "diag get");
    CHECK(d.rx_interval_us == 4000u, "rx_interval_us 4000");
    CHECK(d.rx_interval_valid == 1u, "rx interval valid");
    CHECK(mt_fabsf(d.rx_rate_hz - 250.0f) < 0.01f, "rx_rate_hz 250");
    CHECK(mt_fabsf(d.smoothed_rx_rate_hz - 250.0f) < 1.0f, "smoothed rx rate 250");
    CHECK(d.cutoff_sp == 93u && d.cutoff_thr == 93u && d.cutoff_ff == 93u,
          "auto cutoffs 93 Hz at 250 Hz");
    CHECK((d.rx_last_new_us % 4000u) == 375u,
          "rx_new phase = frame + 3 ticks (375 us)");
    CHECK(mt_is_finite(motor_at_step) && motor_at_step > 0.05f && motor_at_step < 1.0f,
          "motor front after roll step within range");
    fc_destroy(c);
}

static void test_imu_pipeline_parity(void) {
    fc_config cfg = make_cfg();
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "create imu ctx");
    if (!c) return;

    fc_imu_model_params mp;
    fc_imu_model_params_from_fc_config(&mp, &cfg);
    fc_imu_model ref;
    fc_imu_model_configure(&ref, &mp);
    const float scale_rad = 2000.0f * MT_DEG_TO_RAD / 32768.0f;
    float cal_sum[3] = {0.0f, 0.0f, 0.0f};
    float cal_bias[3] = {0.0f, 0.0f, 0.0f};
    int calib_count = 0;
    int calib_done = 0;
    const int calib_total = 4000;

    fc_outputs out;
    memset(&out, 0, sizeof(out));
    float max_diff = 0.0f;
    for (uint64_t t = 0; t < 6000u; t++) {
        fc_rc_input rc = make_rc(1253u, 1500u, t < 5200u ? 1000u : 2000u);
        fc_set_rc(c, &rc);
        const float gx = 0.15f + 0.05f * (float)((t / 125u) & 1u);
        const float gy = -0.08f;
        const float gz = 0.03f;
        fc_sensors s = make_sensors(t, gx, gy, gz);
        fc_step(c, &s, &out);

        float gs[3] = {gx, -gy, -gz}; /* FRD -> BF sensor frame default */
        float as[3] = {s.accel_m_s2.x, -s.accel_m_s2.y, s.accel_m_s2.z};
        fc_imu_model_set_drive(&ref, s.motor_cmd, s.esc_erpm, cfg.board.motor_pole_pairs,
                               s.temperature_c, 1u);
        fc_imu_model_step(&ref, gs, as);
        float counts[3];
        for (int i = 0; i < 3; i++)
            counts[i] = (float)round_i16(gs[i] / scale_rad);
        float ref_out[3] = {0.0f, 0.0f, 0.0f};
        if (calib_count < calib_total) {
            for (int i = 0; i < 3; i++) cal_sum[i] += counts[i];
            calib_count++;
            if (calib_count >= calib_total) {
                for (int i = 0; i < 3; i++) cal_bias[i] = cal_sum[i] / (float)calib_total;
                calib_done = 1;
            }
        } else if (calib_done) {
            for (int i = 0; i < 3; i++)
                ref_out[i] = (counts[i] - cal_bias[i]) * scale_rad * MT_RAD_TO_DEG;
        }
        if (t >= 4500u && (t % 17u) == 0u) {
            fc_parity_diag d;
            memset(&d, 0, sizeof(d));
            CHECK(fc_parity_diag_get(c, &d) == 0, "diag get imu");
            for (int i = 0; i < 3; i++) {
                float diff = mt_fabsf(d.gyro_unfilt_dps[i] - ref_out[i]);
                if (diff > max_diff) max_diff = diff;
            }
        }
    }
    printf("   T-212 IMU unfilt max |CR/BF - ref| = %.6f dps\n", (double)max_diff);
    CHECK(max_diff < 0.05f, "gyroUnfilt matches shared imu_model reference");
    fc_parity_diag d;
    memset(&d, 0, sizeof(d));
    CHECK(fc_parity_diag_get(c, &d) == 0, "diag final");
    for (int i = 0; i < 3; i++)
        CHECK(mt_is_finite(d.gyro_adc_dps[i]), "gyroADC finite");
    fc_destroy(c);
}

static void test_overflow_parity(void) {
    fc_config cfg = make_cfg();
    cfg.gyro_model = (uint8_t)FC_GYRO_IDEAL;
    cfg.imu_mode = (uint8_t)FC_IMU_EXTERNAL;
    cfg.vib.broadband_dps = 0.0f;
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "create overflow ctx");
    if (!c) return;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    uint64_t t = 0;
    for (; t < 5200u; t++) {
        fc_rc_input rc = make_rc(1253u, 1500u, 1000u);
        fc_set_rc(c, &rc);
        fc_sensors s = make_sensors(t, 0.0f, 0.0f, 0.0f);
        fc_step(c, &s, &out);
    }
    fc_rc_input rc = make_rc(1253u, 1500u, 2000u);
    fc_set_rc(c, &rc);
    int latch_seen = 0;
    int latch_tick = -1;
    for (int k = 0; k < 60; k++, t++) {
        fc_sensors s = make_sensors(t, 45.0f, 0.0f, 0.0f); /* > 0.98*FSR (34.2 rad/s) */
        fc_step(c, &s, &out);
        fc_parity_diag d;
        memset(&d, 0, sizeof(d));
        (void)fc_parity_diag_get(c, &d);
        if (d.gyro_overflow) {
            if (!latch_seen) latch_tick = k;
            latch_seen = 1;
        }
    }
    CHECK(latch_seen == 1, "overflow latch triggered by raw >0.98*FSR");
    CHECK(latch_tick >= 12 && latch_tick <= 20, "overflow sustain ~13 ticks");
    int reset_seen = 0;
    for (int k = 0; k < 800; k++, t++) {
        fc_sensors s = make_sensors(t, 0.0f, 0.0f, 0.0f);
        fc_step(c, &s, &out);
        fc_parity_diag d;
        memset(&d, 0, sizeof(d));
        (void)fc_parity_diag_get(c, &d);
        if (!d.gyro_overflow) {
            reset_seen = 1;
            break;
        }
    }
    CHECK(reset_seen == 1, "overflow latch resets after >50 ms below 92.5% FSR");
    fc_destroy(c);
}

int main(void) {
    printf("== T-212 RC/IMU parity unit ==\n");
    test_rc_timing_and_phase();
    test_imu_pipeline_parity();
    test_overflow_parity();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0)
        printf("ALL TESTS PASSED\n");
    return fails == 0 ? 0 : 1;
}

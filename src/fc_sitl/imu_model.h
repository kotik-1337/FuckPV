/* SPDX-License-Identifier: GPL-3.0-or-later */
/* imu_model.h — общая чистая модель шума/вибраций IMU для cleanroom и Betaflight
 * (T-015/ADR, T-212 parity).
 *
 * Один и тот же код (imu_model.c) используется обоими бэкендами: cleanroom
 * применяет его к физическому гироскопу/акселерометру в сенсорной рамке BF,
 * Betaflight host-HAL — в fc_vspi.c перед квантованием в int16-регистры.
 * Модуль без malloc/time/rand/libm (только core_math), состояние — в экземпляре
 * fc_imu_model (cleanroom хранит его в fc_state, BF — статически в host-HAL).
 *
 * // thread: any; // deterministic: yes; // owns: nothing
 */
#ifndef FC_SITL_IMU_MODEL_H
#define FC_SITL_IMU_MODEL_H

#include <stddef.h>
#include <stdint.h>

#include "mt_api/core_math.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Входные параметры модели (копия полей fc_config/bf_host_init_cfg). */
typedef struct {
    uint8_t imu_mode;
    uint8_t gyro_model;
    uint8_t quantize;
    uint8_t clamp_enable;
    uint8_t motor_pole_pairs;
    uint16_t aaf_cutoff_hz;
    uint8_t ui_filter_bw;
    uint32_t odr_hz;
    uint64_t master_seed;

    float gyro_fsr_dps;
    float accel_fsr_g;
    float gyro_arw_dps_sqrthz;
    float gyro_bias_instability_dps;
    float gyro_bias_tau_s;
    float gyro_bias0_dps;
    float gyro_temp_coeff_dps_per_c;
    float temperature_c;
    float gyro_scale_error_ppm;
    float gyro_misalignment_mrad;
    float accel_noise_density_mps2_sqrthz;
    float accel_bias_mps2;
    float accel_scale_error_ppm;
    float broadband_dps;
    float accel_vibration_mps2;
    float frame_coupling_dps;
    float rotor_min_hz;
    float rotor_max_hz;
    float motor_harmonic_dps[4][3];
    float blade_count[4];
    float imbalance[4];
    float frame_resonance_hz[3];
    float frame_q[3];
} fc_imu_model_params;

/* Вычисленные коэффициенты модели (внутреннее состояние, не сериализуется). */
typedef struct {
    uint8_t enabled;
    uint8_t configured;
    uint8_t quantize;
    uint8_t clamp_enable;
    uint8_t aaf_on;
    uint8_t ui_on;
    uint8_t res_on[3];
    uint8_t bi_on;
    uint8_t pole_pairs;
    uint8_t reserved0;
    uint32_t odr_hz;

    float gyro_fsr_dps;
    float accel_fsr_g;
    float gyro_fsr_rad;
    float accel_fsr_mps2;
    float gyro_q_rad;
    float accel_q_mps2;

    float arw_sigma_rad;
    float bi_a;
    float bi_coeff;
    float bias0_dps;
    float temp_coeff;
    float config_temp_c;
    float gyro_scale;
    float accel_scale;

    float accel_noise_sigma;
    float accel_bias;
    float broadband_rad;
    float accel_vib;

    float harmonic[4][3];
    float blade_count[4];
    float imbalance[4];
    float frame_coupling;
    float rotor_min_hz;
    float rotor_max_hz;

    float aaf_b0;
    float aaf_b1;
    float aaf_b2;
    float aaf_a1;
    float aaf_a2;
    float ui_alpha;
    float res_b0[3];
    float res_b1[3];
    float res_b2[3];
    float res_a1[3];
    float res_a2[3];
} fc_imu_model_cfg;

/* Динамическое состояние модели (сериализуется в fc_state_hash). */
typedef struct {
    mt_rng rng_arw;
    mt_rng rng_bi;
    mt_rng rng_acc;
    mt_rng rng_vib;
    mt_rng rng_misalign;
    mt_rng rng_psi;
    mt_rng rng_bus;

    float ou_bias[3];
    float psi2[4];
    float psi3[4];
    uint32_t phase[4];
    float misalign[9];

    float g_aaf[3][2];
    float a_aaf[3][2];
    float g_ui[3];
    float res_z[3][2];

    float inp_cmd[4];
    float inp_erpm[4];
    float temp_c;
    uint8_t temp_valid;
    uint8_t reserved0[3];

    uint32_t status;
    uint32_t overflow_count;
    uint32_t ticks;
    uint32_t overflow_above_ticks;
} fc_imu_model_state;

typedef struct {
    fc_imu_model_cfg cfg;
    fc_imu_model_state st;
} fc_imu_model;

/* Заполняет параметры из публичного fc_config (одинаково для CR и BF). */
void fc_imu_model_params_from_fc_config(fc_imu_model_params *out, const void *fc_config_ptr);

void fc_imu_model_configure(fc_imu_model *m, const fc_imu_model_params *p);
void fc_imu_model_set_drive(fc_imu_model *m, const float motor_cmd[4],
                            const float esc_erpm[4], uint8_t pole_pairs,
                            float temperature_c, uint8_t temp_valid);
float fc_imu_model_bus_jitter(fc_imu_model *m, float jitter_us);
uint32_t fc_imu_model_status(const fc_imu_model *m);
void fc_imu_model_step(fc_imu_model *m, float gyro_rad_s[3], float accel_m_s2[3]);
size_t fc_imu_model_serialize(const fc_imu_model *m, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_IMU_MODEL_H */

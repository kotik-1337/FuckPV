/* SPDX-License-Identifier: GPL-3.0-or-later */
/* bf_imu_model.c — адаптер host-HAL Betaflight к общей модели imu_model.c.
 *
 * Реализация модели вынесена в src/fc_sitl/imu_model.c (T-212 parity):
 * тот же код использует cleanroom с собственным экземпляром fc_imu_model,
 * а host-HAL — статический экземпляр ниже. API bf_host_imu_model_*
 * сохранён без изменений.
 */
#include "bf_host.h"
#include "imu_model.h"

#include <string.h>

static fc_imu_model g_imu_model;

static void bf_imu_params_from_init_cfg(fc_imu_model_params *p, const bf_host_init_cfg *cfg) {
    memset(p, 0, sizeof(*p));
    if (!cfg) return;
    p->imu_mode = cfg->imu_mode;
    p->gyro_model = cfg->gyro_model;
    p->quantize = cfg->quantize;
    p->clamp_enable = cfg->clamp_enable;
    p->motor_pole_pairs = cfg->motor_pole_pairs;
    p->aaf_cutoff_hz = cfg->aaf_cutoff_hz;
    p->ui_filter_bw = cfg->ui_filter_bw;
    p->odr_hz = cfg->odr_hz;
    p->master_seed = cfg->master_seed;

    p->gyro_fsr_dps = cfg->gyro_fsr_dps;
    p->accel_fsr_g = cfg->accel_fsr_g;
    p->gyro_arw_dps_sqrthz = cfg->gyro_arw_dps_sqrthz;
    p->gyro_bias_instability_dps = cfg->gyro_bias_instability_dps;
    p->gyro_bias_tau_s = cfg->gyro_bias_tau_s;
    p->gyro_bias0_dps = cfg->gyro_bias0_dps;
    p->gyro_temp_coeff_dps_per_c = cfg->gyro_temp_coeff_dps_per_c;
    p->temperature_c = cfg->temperature_c;
    p->gyro_scale_error_ppm = cfg->gyro_scale_error_ppm;
    p->gyro_misalignment_mrad = cfg->gyro_misalignment_mrad;
    p->accel_noise_density_mps2_sqrthz = cfg->accel_noise_density_mps2_sqrthz;
    p->accel_bias_mps2 = cfg->accel_bias_mps2;
    p->accel_scale_error_ppm = cfg->accel_scale_error_ppm;
    p->broadband_dps = cfg->broadband_dps;
    p->accel_vibration_mps2 = cfg->accel_vibration_mps2;
    p->frame_coupling_dps = cfg->frame_coupling_dps;
    p->rotor_min_hz = cfg->rotor_min_hz;
    p->rotor_max_hz = cfg->rotor_max_hz;
    for (int mm = 0; mm < 4; mm++) {
        for (int k = 0; k < 3; k++) {
            p->motor_harmonic_dps[mm][k] = cfg->motor_harmonic_dps[mm][k];
        }
        p->blade_count[mm] = cfg->blade_count[mm];
        p->imbalance[mm] = cfg->imbalance[mm];
    }
    for (int k = 0; k < 3; k++) {
        p->frame_resonance_hz[k] = cfg->frame_resonance_hz[k];
        p->frame_q[k] = cfg->frame_q[k];
    }
}

void bf_host_imu_model_configure(const bf_host_init_cfg *cfg) {
    fc_imu_model_params p;
    bf_imu_params_from_init_cfg(&p, cfg);
    fc_imu_model_configure(&g_imu_model, &p);
}

void bf_host_imu_set_drive(const float motor_cmd[4], const float esc_erpm[4],
                           uint8_t pole_pairs, float temperature_c,
                           uint8_t temp_valid) {
    fc_imu_model_set_drive(&g_imu_model, motor_cmd, esc_erpm, pole_pairs, temperature_c,
                           temp_valid);
}

float bf_host_imu_bus_jitter(float jitter_us) {
    return fc_imu_model_bus_jitter(&g_imu_model, jitter_us);
}

uint32_t bf_host_imu_status(void) {
    return fc_imu_model_status(&g_imu_model);
}

void bf_host_imu_model_step(float gyro_rad_s[3], float accel_m_s2[3]) {
    fc_imu_model_step(&g_imu_model, gyro_rad_s, accel_m_s2);
}

size_t bf_host_imu_model_state(uint8_t *out, size_t cap) {
    return fc_imu_model_serialize(&g_imu_model, out, cap);
}

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_parity_bf_defaults.h — дефолты ADR-040 для betaflight-бэкенда (T-131).
 *
 * Приватный заголовок src/fc_sitl/bf_host/: не входит в include/mt_api/.
 * Betaflight-сборка не линкует src/fc_sitl/fc_parity.c (только cleanroom и
 * отдельный test_fc_parity), поэтому fc_parity_default() здесь недоступен.
 * Значения — в точности дефолты fc_parity_default() / Betaflight 4.5.1;
 * синхронизация с fc_parity.c обязательна при изменении профиля v1.
 *
 * // thread: any; // deterministic: yes; // owns: nothing
 */
#ifndef FC_SITL_BF_PARITY_DEFAULTS_H
#define FC_SITL_BF_PARITY_DEFAULTS_H

#include <string.h>

#include "bf_host.h"
#include "fc_parity_class.h"

/* static inline: не требует отдельного объектного файла/изменения CMake. */
static inline bf_host_parity_cfg bf_host_parity_default_for_class(int class_id) {
    bf_host_parity_cfg p;
    memset(&p, 0, sizeof(p));
    p.struct_size = (uint32_t)sizeof(p);
    p.version = BF_HOST_PARITY_VERSION;
    p.rates_type = 0u; /* ACTUAL */
    for (int i = 0; i < 3; i++) {
        p.rc_rate[i] = 7.0f;
        p.rate[i] = 67.0f;
        p.expo[i] = 0.0f;
        /* T-189: синхронно с fc_parity.c — BF CLI/PG cap 1998 dps. */
        p.rate_limit[i] = 1998.0f;
    }
    p.pid_p[0] = 41.0f; /* T-212: 5" anti-bounce tuning (было 45) */
    p.pid_p[1] = 43.0f; /* T-212: было 47 */
    p.pid_p[2] = 56.0f; /* T-210: 5" overshoot tuning (было 50) */
    p.pid_i[0] = 76.0f; /* T-212: было 80 */
    p.pid_i[1] = 80.0f; /* T-212: было 84 (BF 4.5.1 PID_PITCH_DEFAULT.I) */
    /* T-146: yaw I 20 вместо BF-дефолта 80 — синхронно с fc_parity.c для
     * устойчивости при исправленном демпфировании yaw 2 1/с (cb_integrator.c).
     * T-210: yaw I 18 (синхронно с fc_parity.c; рекомендация 15 скорректирована
     * по e2e-критерию затухания после release на full-stick yaw). */
    p.pid_i[2] = 18.0f;
    p.pid_d[0] = 42.0f; /* T-212: 5" anti-bounce D 40 -> 42 */
    p.pid_d[1] = 48.0f; /* T-212: 46 -> 48 */
    p.pid_d[2] = 35.0f; /* T-210: 5" yaw D 12 -> 35 (демпфирование отскока) */
    p.pid_ff[0] = 120.0f;
    p.pid_ff[1] = 125.0f;
    p.pid_ff[2] = 120.0f;
    p.d_min[0] = 32.0f; /* T-212: 30 -> 32 */
    p.d_min[1] = 36.0f; /* T-212: 34 -> 36 */
    p.d_min[2] = 0.0f;
    p.iterm_relax = 1u; /* RP */
    p.iterm_relax_type = 0u;
    p.iterm_relax_cutoff_hz = 15.0f;
    p.tpa_mode = 0u;
    p.tpa_rate_pct = 45.0f; /* T-212: 65 -> 45 (эффективный D на полном газе выше) */
    p.tpa_breakpoint_us = 1350.0f;
    p.tpa_low_rate_pct = 20.0f;
    p.tpa_low_breakpoint_us = 1050.0f;
    p.tpa_low_always = 0u;
    p.anti_gravity = BF_PARITY_FLAG_DEFAULT;
    p.anti_gravity_gain = 80.0f;
    p.anti_gravity_cutoff_hz = 5.0f;
    p.anti_gravity_p_gain = 100.0f;
    p.airmode_off_mix_scaling = BF_PARITY_FLAG_DEFAULT;
    p.gyro_lpf_min_hz = 250.0f;
    p.gyro_lpf_max_hz = 500.0f;
    p.gyro_lpf_expo = 5.0f;
    p.gyro_lpf2_hz = 500.0f;
    p.dterm_lpf_min_hz = 75.0f;
    p.dterm_lpf_max_hz = 150.0f;
    p.dterm_lpf_expo = 5.0f;
    p.dterm_lpf2_hz = 150.0f;
    p.d_min_gain = 37.0f;
    p.d_min_advance = 20.0f;
    p.dyn_lpf = BF_PARITY_FLAG_DEFAULT;
    p.use_d_min = BF_PARITY_FLAG_DEFAULT;
    p.rc_smoothing_mode = BF_PARITY_FLAG_DEFAULT;
    p.rc_smoothing_auto_factor = 30.0f;
    /* T-212: 5" feedforward smooth/jitter/boost возвращены 25/7/15, yaw LPF 140. */
    p.feedforward_smooth_pct = 25.0f;
    p.feedforward_jitter = 7.0f;
    p.feedforward_boost = 15.0f;
    p.feedforward_max_rate_pct = 90.0f;
    p.yaw_lpf_hz = 140.0f;
    p.pid_sum_limit = 500.0f;
    p.pid_sum_limit_yaw = 400.0f;
    p.iterm_limit = 400.0f;
    p.iterm_windup_pct = 85.0f;
    p.throttle_boost = BF_PARITY_FLAG_DEFAULT;
    p.throttle_boost_pct = 5.0f;
    p.throttle_boost_cutoff_hz = 15.0f;
    p.mincheck_us = 1050.0f;
    p.minthrottle_us = 1070.0f;
    p.maxthrottle_us = 2000.0f;
    p.mincommand_us = 1000.0f;
    p.motor_idle = 0.070f;
    p.motor_range = 0.930f;
    p.sag_compensation = 0.0f;
    p.rc_center_us = 1500.0f;
    p.rc_deadband_us = 2.0f;
    p.rx_rate_hz = 250u;
    /* T-191: per-class раскладка, синхронно с fc_parity_default_for_class().
     * 5" — канонический профиль ADR-040 без изменений. */
    if (class_id == FC_DRONE_CLASS_3IN) {
        /* T-210: синхронно с fc_parity.c — 3" rates 60/60/55, PID/FF/D_MIN,
         * TPA 60/1350, yaw 150, gyro 250/500/500, dterm 75/145/145, FF 35/9/10.
         * T-212: P 40/42/68, I 78/82/16, D_MIN 32/36/0, TPA 40/1350. */
        p.rate[0] = 60.0f;
        p.rate[1] = 60.0f;
        p.rate[2] = 55.0f;
        p.pid_p[0] = 40.0f;
        p.pid_p[1] = 42.0f;
        p.pid_p[2] = 68.0f;
        p.pid_i[0] = 78.0f;
        p.pid_i[1] = 82.0f;
        p.pid_i[2] = 16.0f;
        p.pid_d[0] = 46.0f;
        p.pid_d[1] = 52.0f;
        p.pid_d[2] = 45.0f;
        p.pid_ff[0] = 100.0f;
        p.pid_ff[1] = 105.0f;
        p.pid_ff[2] = 125.0f;
        p.d_min[0] = 32.0f;
        p.d_min[1] = 36.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 40.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.yaw_lpf_hz = 150.0f;
        p.gyro_lpf_min_hz = 250.0f;
        p.gyro_lpf_max_hz = 500.0f;
        p.gyro_lpf2_hz = 500.0f;
        p.dterm_lpf_min_hz = 75.0f;
        p.dterm_lpf_max_hz = 145.0f;
        p.dterm_lpf2_hz = 145.0f;
        p.feedforward_smooth_pct = 35.0f;
        p.feedforward_jitter = 9.0f;
        p.feedforward_boost = 10.0f;
    } else if (class_id == FC_DRONE_CLASS_7IN) {
        /* T-210: синхронно с fc_parity.c — 7" PID yaw 72/18/45, FF 30/8/12.
         * T-212: только TPA 60/1350 -> 50/1350. */
        for (int i = 0; i < 3; i++)
            p.rate[i] = 55.0f;
        p.pid_p[0] = 50.0f;
        p.pid_p[1] = 52.0f;
        p.pid_p[2] = 72.0f;
        p.pid_i[0] = 90.0f;
        p.pid_i[1] = 95.0f;
        p.pid_i[2] = 18.0f;
        p.pid_d[0] = 45.0f;
        p.pid_d[1] = 50.0f;
        p.pid_d[2] = 45.0f;
        p.pid_ff[0] = 130.0f;
        p.pid_ff[1] = 135.0f;
        p.pid_ff[2] = 130.0f;
        p.d_min[0] = 35.0f;
        p.d_min[1] = 40.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 50.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.yaw_lpf_hz = 150.0f;
        p.gyro_lpf_min_hz = 200.0f;
        p.gyro_lpf_max_hz = 400.0f;
        p.gyro_lpf2_hz = 400.0f;
        p.dterm_lpf_min_hz = 70.0f;
        p.dterm_lpf_max_hz = 140.0f;
        p.dterm_lpf2_hz = 140.0f;
        p.feedforward_smooth_pct = 30.0f;
        p.feedforward_jitter = 8.0f;
        p.feedforward_boost = 12.0f;
    }
    return p;
}

static inline bf_host_parity_cfg bf_host_parity_default(void) {
    return bf_host_parity_default_for_class(FC_DRONE_CLASS_DEFAULT);
}

#endif /* FC_SITL_BF_PARITY_DEFAULTS_H */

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
    /* T-212 round3 (5" 5F+5R): P 38/40/60, I 68/72/16, D 48/54/48,
     * D_MIN 38/42/0, TPA 26%, yaw не менялся, FF 108/112/125, smooth 32 /
     * jitter 8 / boost 8, AG 65/65, throttle_boost 2%. */
    p.pid_p[0] = 38.0f;
    p.pid_p[1] = 40.0f;
    p.pid_p[2] = 60.0f;
    p.pid_i[0] = 68.0f;
    p.pid_i[1] = 72.0f;
    p.pid_i[2] = 16.0f;
    p.pid_d[0] = 48.0f;
    p.pid_d[1] = 54.0f;
    p.pid_d[2] = 48.0f;
    p.pid_ff[0] = 108.0f;
    p.pid_ff[1] = 112.0f;
    p.pid_ff[2] = 125.0f;
    p.d_min[0] = 38.0f;
    p.d_min[1] = 42.0f;
    p.d_min[2] = 0.0f;
    p.iterm_relax = 1u; /* RP */
    p.iterm_relax_type = 0u;
    p.iterm_relax_cutoff_hz = 16.0f;
    p.tpa_mode = 0u;
    p.tpa_rate_pct = 26.0f;
    p.tpa_breakpoint_us = 1350.0f;
    p.tpa_low_rate_pct = 20.0f;
    p.tpa_low_breakpoint_us = 1050.0f;
    p.tpa_low_always = 0u;
    p.anti_gravity = BF_PARITY_FLAG_DEFAULT;
    p.anti_gravity_gain = 65.0f;
    p.anti_gravity_cutoff_hz = 5.0f;
    p.anti_gravity_p_gain = 65.0f;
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
    /* T-212 round3: 5" FF smooth 32 / jitter 8 / boost 8. */
    p.feedforward_smooth_pct = 32.0f;
    p.feedforward_jitter = 8.0f;
    p.feedforward_boost = 8.0f;
    p.feedforward_max_rate_pct = 90.0f;
    p.yaw_lpf_hz = 160.0f;
    p.pid_sum_limit = 500.0f;
    p.pid_sum_limit_yaw = 450.0f; /* T-212 round2: 400 -> 450 */
    p.iterm_limit = 400.0f;
    p.iterm_windup_pct = 85.0f;
    p.throttle_boost = BF_PARITY_FLAG_DEFAULT;
    p.throttle_boost_pct = 2.0f; /* T-212 round3: 5 -> 2 */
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
    /* T-191: per-class раскладка, синхронно с fc_parity_default_for_class(). */
    p.rate[2] = 70.0f; /* T-212 phys: 5" yaw rate 70 */
    if (class_id == FC_DRONE_CLASS_3IN) {
        /* T-212 round3 3": P 49/52/70, I 64/68/14, D 72/78/66,
         * D_MIN 61/65/0, FF 88/93/110, smooth 42/jitter 6/boost 1,
         * TPA 18%, AG 40/45, yaw LPF 180, dterm 80/150/150, relax 16. */
        p.rate[0] = 60.0f;
        p.rate[1] = 60.0f;
        p.rate[2] = 62.0f;
        p.pid_p[0] = 49.0f;
        p.pid_p[1] = 52.0f;
        p.pid_p[2] = 70.0f;
        p.pid_i[0] = 64.0f;
        p.pid_i[1] = 68.0f;
        p.pid_i[2] = 14.0f;
        p.pid_d[0] = 72.0f;
        p.pid_d[1] = 78.0f;
        p.pid_d[2] = 66.0f;
        p.pid_ff[0] = 88.0f;
        p.pid_ff[1] = 93.0f;
        p.pid_ff[2] = 110.0f;
        p.d_min[0] = 61.0f;
        p.d_min[1] = 65.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 18.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.anti_gravity_gain = 40.0f;
        p.anti_gravity_p_gain = 45.0f;
        p.yaw_lpf_hz = 180.0f;
        p.gyro_lpf_min_hz = 250.0f;
        p.gyro_lpf_max_hz = 500.0f;
        p.gyro_lpf2_hz = 500.0f;
        p.dterm_lpf_min_hz = 80.0f;
        p.dterm_lpf_max_hz = 150.0f;
        p.dterm_lpf2_hz = 150.0f;
        p.feedforward_smooth_pct = 42.0f;
        p.feedforward_jitter = 6.0f;
        p.feedforward_boost = 1.0f;
        p.iterm_relax_cutoff_hz = 16.0f;
    } else if (class_id == FC_DRONE_CLASS_7IN || class_id == FC_DRONE_CLASS_7IN_RACING) {
        /* T-212 round3 baseline 7" (7LR): TPA 32%, AG 65/65, D_MIN 37/42/0,
         * FF boost 10, PID/FF/фильтры/rates без изменений. */
        p.rate[0] = 55.0f;
        p.rate[1] = 55.0f;
        p.rate[2] = 65.0f;
        p.pid_p[0] = 50.0f;
        p.pid_p[1] = 52.0f;
        p.pid_p[2] = 77.0f;
        p.pid_i[0] = 90.0f;
        p.pid_i[1] = 95.0f;
        p.pid_i[2] = 20.0f;
        p.pid_d[0] = 48.0f;
        p.pid_d[1] = 52.0f;
        p.pid_d[2] = 50.0f;
        p.pid_ff[0] = 130.0f;
        p.pid_ff[1] = 135.0f;
        p.pid_ff[2] = 142.0f;
        p.d_min[0] = 37.0f;
        p.d_min[1] = 42.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 32.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.anti_gravity_gain = 65.0f;
        p.anti_gravity_p_gain = 65.0f;
        p.yaw_lpf_hz = 170.0f;
        p.gyro_lpf_min_hz = 200.0f;
        p.gyro_lpf_max_hz = 400.0f;
        p.gyro_lpf2_hz = 400.0f;
        p.dterm_lpf_min_hz = 70.0f;
        p.dterm_lpf_max_hz = 140.0f;
        p.dterm_lpf2_hz = 140.0f;
        p.feedforward_smooth_pct = 30.0f;
        p.feedforward_jitter = 8.0f;
        p.feedforward_boost = 10.0f;
        p.iterm_relax_cutoff_hz = 20.0f;
        if (class_id == FC_DRONE_CLASS_7IN_RACING) {
            /* T-212 round3 per-preset override 7" Racing: P 47/49, I 82/86,
             * D 52/56, D_MIN 42/46, FF 116/120, smooth 32/jitter 9/boost 6 (35→32 по full parity,
             * TPA 26%, AG 55/55; yaw/rates/LPF без изменений; smooth 32 — Level A). */
            p.pid_p[0] = 47.0f;
            p.pid_p[1] = 49.0f;
            p.pid_i[0] = 82.0f;
            p.pid_i[1] = 86.0f;
            p.pid_d[0] = 52.0f;
            p.pid_d[1] = 56.0f;
            p.pid_ff[0] = 116.0f;
            p.pid_ff[1] = 120.0f;
            p.d_min[0] = 42.0f;
            p.d_min[1] = 46.0f;
            p.tpa_rate_pct = 26.0f;
            p.anti_gravity_gain = 55.0f;
            p.anti_gravity_p_gain = 55.0f;
            p.feedforward_smooth_pct = 32.0f;
            p.feedforward_jitter = 9.0f;
            p.feedforward_boost = 6.0f;
        }
    }
    return p;
}

static inline bf_host_parity_cfg bf_host_parity_default(void) {
    return bf_host_parity_default_for_class(FC_DRONE_CLASS_DEFAULT);
}

#endif /* FC_SITL_BF_PARITY_DEFAULTS_H */

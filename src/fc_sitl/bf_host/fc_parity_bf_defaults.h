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
    /* T-212 round2 final: 5" P 41/43/60, I 76/80/16, D 46/52/48,
     * D_MIN 32/36/0, TPA 38%, yaw P60/D48/125, yaw rates 70, yaw LPF 160,
     * iterm_relax_cutoff 16 (паритет post-release). */
    p.pid_p[0] = 41.0f;
    p.pid_p[1] = 43.0f;
    p.pid_p[2] = 60.0f;
    p.pid_i[0] = 76.0f;
    p.pid_i[1] = 80.0f;
    p.pid_i[2] = 16.0f;
    p.pid_d[0] = 46.0f;
    p.pid_d[1] = 52.0f;
    p.pid_d[2] = 48.0f;
    p.pid_ff[0] = 120.0f;
    p.pid_ff[1] = 125.0f;
    p.pid_ff[2] = 125.0f;
    p.d_min[0] = 32.0f; /* T-212 round2 iter1: 30 -> 32 */
    p.d_min[1] = 36.0f; /* T-212 round2 iter1: 34 -> 36 */
    p.d_min[2] = 0.0f;
    p.iterm_relax = 1u; /* RP */
    p.iterm_relax_type = 0u;
    p.iterm_relax_cutoff_hz = 16.0f; /* T-212 round2: 15 -> 16 (паритет post-release) */
    p.tpa_mode = 0u;
    p.tpa_rate_pct = 38.0f; /* T-212 round2: 45 -> 38 */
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
    p.yaw_lpf_hz = 160.0f; /* T-212 round2: 140 -> 160 */
    p.pid_sum_limit = 500.0f;
    p.pid_sum_limit_yaw = 450.0f; /* T-212 round2: 400 -> 450 */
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
    /* T-191: per-class раскладка, синхронно с fc_parity_default_for_class(). */
    p.rate[2] = 70.0f; /* T-212 phys: 5" yaw rate 70 */
    if (class_id == FC_DRONE_CLASS_3IN) {
        /* T-212 физика: 3" rates 60/60/64, P 52/54/70, I 70/74/10,
         * D 70/76/60, D_MIN 52/56/0, FF 100/105/110, FF smooth 38 / boost 2,
         * TPA 25%, AG gain/p_gain 50/50, yaw LPF 180, dterm 80/150/150,
         * iterm_relax 16 — синхронно с fc_parity.c. */
        p.rate[0] = 60.0f;
        p.rate[1] = 60.0f;
        p.rate[2] = 62.0f;
        p.pid_p[0] = 52.0f;
        p.pid_p[1] = 54.0f;
        p.pid_p[2] = 70.0f;
        p.pid_i[0] = 70.0f;
        p.pid_i[1] = 74.0f;
        p.pid_i[2] = 10.0f;
        p.pid_d[0] = 70.0f;
        p.pid_d[1] = 76.0f;
        p.pid_d[2] = 62.0f;
        p.pid_ff[0] = 100.0f;
        p.pid_ff[1] = 105.0f;
        p.pid_ff[2] = 110.0f;
        p.d_min[0] = 52.0f;
        p.d_min[1] = 56.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 25.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.anti_gravity_gain = 50.0f;
        p.anti_gravity_p_gain = 50.0f;
        p.yaw_lpf_hz = 180.0f;
        p.gyro_lpf_min_hz = 250.0f;
        p.gyro_lpf_max_hz = 500.0f;
        p.gyro_lpf2_hz = 500.0f;
        p.dterm_lpf_min_hz = 80.0f;
        p.dterm_lpf_max_hz = 150.0f;
        p.dterm_lpf2_hz = 150.0f;
        p.feedforward_smooth_pct = 38.0f;
        p.feedforward_jitter = 5.0f;
        p.feedforward_boost = 2.0f;
        p.iterm_relax_cutoff_hz = 16.0f;
    } else if (class_id == FC_DRONE_CLASS_7IN) {
        /* T-212 физика: 7" rates 55/55/65, P 50/52/77, I 90/95/20,
         * D 48/52/50, D_MIN 35/40/0, FF 130/135/142, TPA 42%, yaw LPF 170,
         * iterm_relax 20 — синхронно с fc_parity.c. */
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
        p.d_min[0] = 35.0f;
        p.d_min[1] = 40.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 42.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.yaw_lpf_hz = 170.0f;
        p.gyro_lpf_min_hz = 200.0f;
        p.gyro_lpf_max_hz = 400.0f;
        p.gyro_lpf2_hz = 400.0f;
        p.dterm_lpf_min_hz = 70.0f;
        p.dterm_lpf_max_hz = 140.0f;
        p.dterm_lpf2_hz = 140.0f;
        p.feedforward_smooth_pct = 30.0f;
        p.feedforward_jitter = 8.0f;
        p.feedforward_boost = 12.0f;
        p.iterm_relax_cutoff_hz = 20.0f;
    }
    return p;
}

static inline bf_host_parity_cfg bf_host_parity_default(void) {
    return bf_host_parity_default_for_class(FC_DRONE_CLASS_DEFAULT);
}

#endif /* FC_SITL_BF_PARITY_DEFAULTS_H */

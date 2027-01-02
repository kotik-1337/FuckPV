/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_parity_bf_defaults.h — дефолты ADR-040 для betaflight-бэкенда (T-131).
 *
 * Приватный заголовок src/fc_sitl/bf_host/: не входит в include/mt_api/.
 * Betaflight-сборка не линкует src/fc_sitl/fc_parity.c (его использует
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
    /* T-212 round4 + T-008-pid-fix (5" 5F baseline): P 36/38/58,
     * I 56/60/16 (i_down15 roll/pitch 66/70→56/60; yaw I оставлен 16 — при 14
     * e2e high-yaw post-release 0.3006 > 0.25, при 16 — 0.2357),
     * D 50/56/54, D_MIN 42/46/0, TPA 25% (tpa_up1: 24→25),
     * FF 104/108/120, smooth 32 / jitter 8 / boost 6,
     * AG 60/60, throttle_boost 2%. */
    p.pid_p[0] = 36.0f;
    p.pid_p[1] = 38.0f;
    p.pid_p[2] = 58.0f;
    p.pid_i[0] = 56.0f;
    p.pid_i[1] = 60.0f;
    p.pid_i[2] = 16.0f;
    p.pid_d[0] = 50.0f;
    p.pid_d[1] = 56.0f;
    p.pid_d[2] = 54.0f;
    p.pid_ff[0] = 104.0f;
    p.pid_ff[1] = 108.0f;
    p.pid_ff[2] = 120.0f;
    p.d_min[0] = 42.0f;
    p.d_min[1] = 46.0f;
    p.d_min[2] = 0.0f;
    p.iterm_relax = 1u; /* RP */
    p.iterm_relax_type = 0u;
    p.iterm_relax_cutoff_hz = 16.0f;
    p.tpa_mode = 0u;
    p.tpa_rate_pct = 25.0f; /* T-008-pid-fix: 5F TPA 24 -> 25 */
    p.tpa_breakpoint_us = 1350.0f;
    p.tpa_low_rate_pct = 20.0f;
    p.tpa_low_breakpoint_us = 1050.0f;
    p.tpa_low_always = 0u;
    p.anti_gravity = BF_PARITY_FLAG_DEFAULT;
    p.anti_gravity_gain = 60.0f;
    p.anti_gravity_cutoff_hz = 5.0f;
    p.anti_gravity_p_gain = 60.0f;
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
    /* T-212 round4: 5" FF smooth 32 / jitter 8 / boost 6. */
    p.feedforward_smooth_pct = 32.0f;
    p.feedforward_jitter = 8.0f;
    p.feedforward_boost = 6.0f;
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
        /* T-212 round4 + T-008-pid-fix 3" + T-008-frames-fix yaw tuning:
         * P 45/48/74, I 60/64/8 (yaw I 14→8), D 64/70/60,
         * D_MIN 54/58/0, FF 82/86/108, smooth 42/jitter 6/boost 1,
         * TPA 30% (tpa_up2_dterm_down7p5: 28→30; dterm 150→139), AG 36/36,
         * yaw LPF 180, dterm 80/139/150, relax 16, throttle_boost 1%;
         * синхронно с fc_parity.c и presets/control/drone_3_cinewhoop.json. */
        p.rate[0] = 60.0f;
        p.rate[1] = 60.0f;
        p.rate[2] = 62.0f;
        p.pid_p[0] = 45.0f;
        p.pid_p[1] = 48.0f;
        p.pid_p[2] = 74.0f;
        p.pid_i[0] = 60.0f;
        p.pid_i[1] = 64.0f;
        p.pid_i[2] = 8.0f;
        p.pid_d[0] = 64.0f;
        p.pid_d[1] = 70.0f;
        p.pid_d[2] = 60.0f;
        p.pid_ff[0] = 82.0f;
        p.pid_ff[1] = 86.0f;
        p.pid_ff[2] = 108.0f;
        p.d_min[0] = 54.0f;
        p.d_min[1] = 58.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 30.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.anti_gravity_gain = 36.0f;
        p.anti_gravity_p_gain = 36.0f;
        p.yaw_lpf_hz = 180.0f;
        p.gyro_lpf_min_hz = 250.0f;
        p.gyro_lpf_max_hz = 500.0f;
        p.gyro_lpf2_hz = 500.0f;
        p.dterm_lpf_min_hz = 80.0f;
        p.dterm_lpf_max_hz = 139.0f;
        p.dterm_lpf2_hz = 150.0f;
        p.feedforward_smooth_pct = 42.0f;
        p.feedforward_jitter = 6.0f;
        p.feedforward_boost = 1.0f;
        p.iterm_relax_cutoff_hz = 16.0f;
        p.throttle_boost_pct = 1.0f;
    } else if (class_id == FC_DRONE_CLASS_TINYWHOOP) {
        /* T-007-frames-fix: класс 75 мм tinywhoop (ФГДР), синхронно с
         * fc_parity.c и presets/control/drone_tinywhoop_75.json:
         * P 42/44/66, I 58/62/12, D 54/60/52, D_MIN 44/48/0, FF 88/92/108,
         * rates 65/65/67, TPA 28%, AG 32/32, yaw LPF 175, dterm 75/125/140,
         * FF 44/6/1, throttle_boost 1%. */
        p.rate[0] = 65.0f;
        p.rate[1] = 65.0f;
        p.rate[2] = 67.0f;
        p.pid_p[0] = 42.0f;
        p.pid_p[1] = 44.0f;
        p.pid_p[2] = 66.0f;
        p.pid_i[0] = 58.0f;
        p.pid_i[1] = 62.0f;
        p.pid_i[2] = 12.0f;
        p.pid_d[0] = 54.0f;
        p.pid_d[1] = 60.0f;
        p.pid_d[2] = 52.0f;
        p.pid_ff[0] = 88.0f;
        p.pid_ff[1] = 92.0f;
        p.pid_ff[2] = 108.0f;
        p.d_min[0] = 44.0f;
        p.d_min[1] = 48.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 28.0f;
        p.tpa_breakpoint_us = 1350.0f;
        p.anti_gravity_gain = 32.0f;
        p.anti_gravity_p_gain = 32.0f;
        p.yaw_lpf_hz = 175.0f;
        p.gyro_lpf_min_hz = 250.0f;
        p.gyro_lpf_max_hz = 500.0f;
        p.gyro_lpf2_hz = 500.0f;
        p.dterm_lpf_min_hz = 75.0f;
        p.dterm_lpf_max_hz = 125.0f;
        p.dterm_lpf2_hz = 140.0f;
        p.feedforward_smooth_pct = 44.0f;
        p.feedforward_jitter = 6.0f;
        p.feedforward_boost = 1.0f;
        p.iterm_relax_cutoff_hz = 16.0f;
        p.throttle_boost_pct = 1.0f;
    } else if (class_id == FC_DRONE_CLASS_5IN_RACING) {
        /* T-212 round4 + T-008-pid-fix private 5" Racing override:
         * P 34/36/60 (yaw P 56→60), I 62/66/16 (yaw I 14→16 — A-001:
         * r5_step_yaw_0.4 settle 592.5→544.1 мс при пороге 560 мс,
         * overshoot 18.5→20.7%, rms 0.0361→0.0234, r5_yaw_high_1.0 settle
         * 734.3→685.8 мс), D 56/62/58, D_MIN 48/52/0,
         * FF 100/104/116, smooth 32/jitter 8/boost 4, TPA 24%,
         * dterm LPF max 135 (tpa_up2_dterm_down10: 22→24, 150→135),
         * AG 55/55, throttle_boost 1%; rates/relax как у 5". */
        p.pid_p[0] = 34.0f;
        p.pid_p[1] = 36.0f;
        p.pid_p[2] = 60.0f;
        p.pid_i[0] = 62.0f;
        p.pid_i[1] = 66.0f;
        p.pid_i[2] = 16.0f;
        p.pid_d[0] = 56.0f;
        p.pid_d[1] = 62.0f;
        p.pid_d[2] = 58.0f;
        p.pid_ff[0] = 100.0f;
        p.pid_ff[1] = 104.0f;
        p.pid_ff[2] = 116.0f;
        p.d_min[0] = 48.0f;
        p.d_min[1] = 52.0f;
        p.d_min[2] = 0.0f;
        p.tpa_rate_pct = 24.0f;
        p.dterm_lpf_max_hz = 135.0f;
        p.anti_gravity_gain = 55.0f;
        p.anti_gravity_p_gain = 55.0f;
        p.feedforward_boost = 4.0f;
        p.throttle_boost_pct = 1.0f;
    } else if (class_id == FC_DRONE_CLASS_7IN || class_id == FC_DRONE_CLASS_7IN_RACING) {
        /* T-212 round4 + T-008-pid-fix baseline 7" (7LR): I 89/94/17 (i_down1:
         * 90/95/18→89/94/17); TPA 32%, AG 65/65, D_MIN 37/42/0, FF boost 10;
         * roll/pitch/rates/фильтры без изменений, yaw 78/17/54/136. */
        p.rate[0] = 55.0f;
        p.rate[1] = 55.0f;
        p.rate[2] = 65.0f;
        p.pid_p[0] = 50.0f;
        p.pid_p[1] = 52.0f;
        p.pid_p[2] = 78.0f;
        p.pid_i[0] = 89.0f;
        p.pid_i[1] = 94.0f;
        p.pid_i[2] = 17.0f;
        p.pid_d[0] = 48.0f;
        p.pid_d[1] = 52.0f;
        p.pid_d[2] = 54.0f;
        p.pid_ff[0] = 130.0f;
        p.pid_ff[1] = 135.0f;
        p.pid_ff[2] = 136.0f;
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
            /* T-212 round4 per-preset override 7" Racing (итог; T-008-pid-fix
             * baseline без изменений): P 47/49 и D_MIN 42/46 (компромисс по
             * Level A full comparator r7_sine, цель P 45/47 и D_MIN 48/52
             * отклонена), I 78/82/18 (yaw I 18 — baseline 7R, не наследует
             * 7LR i_down1), D 56/60, FF 108/112, smooth 32/jitter 9/boost 4,
             * TPA 20%, AG 45/45; yaw/rates/LPF без изменений. */
            p.pid_p[0] = 47.0f;
            p.pid_p[1] = 49.0f;
            p.pid_i[0] = 78.0f;
            p.pid_i[1] = 82.0f;
            p.pid_i[2] = 18.0f;
            p.pid_d[0] = 56.0f;
            p.pid_d[1] = 60.0f;
            p.pid_ff[0] = 108.0f;
            p.pid_ff[1] = 112.0f;
            p.d_min[0] = 42.0f;
            p.d_min[1] = 46.0f;
            p.tpa_rate_pct = 20.0f;
            p.anti_gravity_gain = 45.0f;
            p.anti_gravity_p_gain = 45.0f;
            p.feedforward_smooth_pct = 32.0f;
            p.feedforward_jitter = 9.0f;
            p.feedforward_boost = 4.0f;
        }
    }
    return p;
}

static inline bf_host_parity_cfg bf_host_parity_default(void) {
    return bf_host_parity_default_for_class(FC_DRONE_CLASS_DEFAULT);
}

#endif /* FC_SITL_BF_PARITY_DEFAULTS_H */

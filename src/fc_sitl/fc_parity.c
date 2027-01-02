/* fc_parity.c — чистые функции профиля ADR-040 (Betaflight 4.5.1).
 *
 * Все вычисления float32 и детерминированы. Никаких вызовов time/rand/getenv,
 * malloc и libm. Источники формул: bf451-src fc/rc.c, flight/pid.c,
 * flight/pid_init.c, flight/mixer.c, sensors/gyro.c, common/filter.c.
 */
#include "fc_parity.h"

#include <string.h>

#define FC_PI 3.14159265358979323846f
#define FC_PID_FREQ_SCALE 0.032029f
#define FC_PID_I_SCALE 0.244381f
#define FC_PID_D_SCALE 0.000529f
#define FC_PID_FF_SCALE 0.013754f
#define FC_ITERM_AG_KI 0.34f
#define FC_ITERM_AG_KP 0.0034f
#define FC_ITERM_RELAX_THRESHOLD 40.0f
#define FC_DMIN_GAIN_FACTOR 0.00008f
#define FC_DMIN_LOWPASS_HZ 35.0f
#define FC_DMIN_RANGE_HZ 85.0f
#define FC_DYN_LPF_STEPS 100
#define FC_DYN_LPF_DELAY_MS 5u
#define FC_RC_SMOOTH_MIN_HZ 15.0f
#define FC_RC_SMOOTH_FACTOR 0.375f /* 1.5/(1+30/10) */

static int fc_flag_on(uint8_t flag, int default_on) {
    if (flag == FC_PARITY_FLAG_ON)
        return 1;
    if (flag == FC_PARITY_FLAG_OFF)
        return 0;
    return default_on;
}

static float fc_fmax(float a, float b) {
    return a > b ? a : b;
}
static float fc_fmin(float a, float b) {
    return a < b ? a : b;
}

fc_parity_profile fc_parity_default(void) {
    return fc_parity_default_for_class(FC_DRONE_CLASS_DEFAULT);
}

fc_parity_profile fc_parity_default_for_class(int class_id) {
    fc_parity_profile p;
    memset(&p, 0, sizeof(p));
    p.struct_size = (uint32_t)sizeof(p);
    p.version = FC_PARITY_PROFILE_VERSION;
    p.rates_type = 0u; /* ACTUAL */
    for (int i = 0; i < 3; i++) {
        p.rc_rate[i] = 7.0f;
        p.rate[i] = 67.0f;
        p.expo[i] = 0.0f;
        /* T-189: BF CLI/PG cap CONTROL_RATE_CONFIG_RATE_LIMIT_MAX = 1998. */
        p.rate_limit[i] = 1998.0f;
    }
    /* T-212 round4 + T-008-pid-fix (5" 5F baseline): P 36/38/58,
     * I 56/60/16 (i_down15 roll/pitch 66/70→56/60; yaw I оставлен 16 — при 14
     * e2e high-yaw post-release 0.3006 > 0.25, при 16 — 0.2357),
     * D 50/56/54, D_MIN 42/46/0, TPA 25% (tpa_up1: 24→25),
     * FF 104/108/120 smooth 32 / jitter 8 / boost 6,
     * AG 60/60, throttle_boost 2%; yaw P58/I16/D54/FF120/rate70/LPF160,
     * iterm_relax_cutoff 16. */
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
    p.iterm_relax = 1u;      /* RP */
    p.iterm_relax_type = 0u; /* SETPOINT */
    p.iterm_relax_cutoff_hz = 16.0f;
    p.tpa_mode = 0u; /* D */
    p.tpa_rate_pct = 25.0f; /* T-008-pid-fix: 5F TPA 24 -> 25 */
    p.tpa_breakpoint_us = 1350.0f;
    p.tpa_low_rate_pct = 20.0f;
    p.tpa_low_breakpoint_us = 1050.0f;
    p.tpa_low_always = 0u;
    p.anti_gravity = FC_PARITY_FLAG_DEFAULT;
    p.anti_gravity_gain = 60.0f;
    p.anti_gravity_cutoff_hz = 5.0f;
    p.anti_gravity_p_gain = 60.0f;
    p.airmode_off_mix_scaling = FC_PARITY_FLAG_DEFAULT;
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
    p.dyn_lpf = FC_PARITY_FLAG_DEFAULT;
    p.use_d_min = FC_PARITY_FLAG_DEFAULT;
    p.rc_smoothing_mode = FC_PARITY_FLAG_DEFAULT;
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
    p.throttle_boost = FC_PARITY_FLAG_DEFAULT;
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
    p.rc_deadband_us = 2.0f; /* T-128: ±2 мкс подавление CRSF-кванта */
    p.rx_rate_hz = 250u;
    /* T-191: per-class раскладка; 5" — baseline (здесь T-212 round2). */
    p.rate[2] = 70.0f; /* T-212 phys: 5" yaw rate 70 (диапазон 70..72) */
    if (class_id == FC_DRONE_CLASS_3IN) {
        /* T-212 round4 + T-008-pid-fix (3") + T-008-frames-fix yaw tuning:
         * P 45/48/74, I 60/64/8 (yaw I 14→8), D 64/70/60,
         * D_MIN 54/58/0, FF 82/86/108, smooth 42 / jitter 6 / boost 1,
         * TPA 30% (tpa_up2_dterm_down7p5: 28→30; dterm 150→139),
         * AG gain/p_gain 36/36, rates 60/60/62, yaw LPF 180,
         * dterm 80/139/150, iterm_relax 16, throttle_boost 1%.
         * После T-005 Izz 3" = 7.0e-4: снижение yaw I убирает
         * перерегулирование/звон yaw (r3_step_yaw_0.4 ov 25.4→13.6 %,
         * settle 512→470.6 мс; r3_yaw_high_0.8 settle 993.6→751.6 мс). */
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
        /* T-007-frames-fix: класс 75 мм tinywhoop (ФГДР). База — 3" профиль,
         * адаптирован под малую инерцию (Ixx 2.0e-5, Izz 3.5e-5) и шумные
         * 40-мм пропы: умеренные P/D/FF, yaw I 12 (не перекачанный), AG 32/32,
         * TPA 28%, rates 65/65/67, dterm LPF 75/125/140 (ниже 3"), FF 44/6/1,
         * throttle_boost 1%; синхронно с presets/control/drone_tinywhoop_75.json
         * и fc_parity_bf_defaults.h. */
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
        /* T-212 round4 + T-008-pid-fix private per-preset override 5" Racing
         * (класс 9): P 34/36/60 (yaw P 56→60), I 62/66/16 (yaw I 14→16 —
         * A-001: r5_step_yaw_0.4 settle 592.5→544.1 мс при пороге 560 мс,
         * overshoot 18.5→20.7%, rms 0.0361→0.0234, r5_yaw_high_1.0 settle
         * 734.3→685.8 мс), D 56/62/58, D_MIN 48/52/0,
         * FF 100/104/116, smooth 32 / jitter 8 / boost 4, TPA 24%,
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
        /* T-212 round4 + T-008-pid-fix baseline 7" (7LR): roll/pitch/TPA/AG/
         * rates/фильтры не менялись; I 89/94/17 (i_down1: 90/95/18→89/94/17);
         * медленный yaw P78/I17/D54/FF136; TPA 32%, AG 65/65, D_MIN 37/42/0,
         * FF boost 10, throttle_boost 2%. */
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
             * baseline без изменений): P 47/49 (цель 45/47 — компромисс по
             * Level A full comparator r7_sine), I 78/82/18 (yaw I 18 — baseline
             * 7R, не наследует 7LR i_down1), D 56/60, D_MIN 42/46 (цель 48/52 —
             * тот же компромисс), FF 108/112, smooth 32/jitter 9/boost 4,
             * TPA 20%, AG 45/45; yaw (78/18/54/136) и rates/LPF как у 7". */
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

#define FC_COPY_FIELD(field)                                                                       \
    do {                                                                                           \
        if (src->field != 0)                                                                       \
            dst->field = src->field;                                                               \
    } while (0)
#define FC_COPY_ARR(field)                                                                         \
    do {                                                                                           \
        for (int i_ = 0; i_ < 3; i_++) {                                                           \
            if (src->field[i_] != 0.0f)                                                            \
                dst->field[i_] = src->field[i_];                                                   \
        }                                                                                          \
    } while (0)

int fc_parity_normalize(const fc_parity_profile *src, fc_parity_profile *dst) {
    if (!src || !dst)
        return -1;
    if (src->version != 0u && src->version != FC_PARITY_PROFILE_VERSION)
        return -1;
    *dst = fc_parity_default();
    FC_COPY_FIELD(rates_type);
    FC_COPY_FIELD(iterm_relax);
    FC_COPY_FIELD(iterm_relax_type);
    FC_COPY_FIELD(tpa_mode);
    FC_COPY_FIELD(tpa_low_always);
    FC_COPY_FIELD(anti_gravity);
    FC_COPY_FIELD(airmode_off_mix_scaling);
    FC_COPY_FIELD(dyn_lpf);
    FC_COPY_FIELD(use_d_min);
    FC_COPY_FIELD(rc_smoothing_mode);
    FC_COPY_FIELD(throttle_boost);
    FC_COPY_FIELD(rx_rate_hz);
    FC_COPY_FIELD(rc_rate[0]);
    FC_COPY_FIELD(rc_rate[1]);
    FC_COPY_FIELD(rc_rate[2]);
    FC_COPY_FIELD(rate[0]);
    FC_COPY_FIELD(rate[1]);
    FC_COPY_FIELD(rate[2]);
    FC_COPY_FIELD(rate_limit[0]);
    FC_COPY_FIELD(rate_limit[1]);
    FC_COPY_FIELD(rate_limit[2]);
    FC_COPY_FIELD(rc_center_us);
    FC_COPY_FIELD(rc_deadband_us);
    FC_COPY_ARR(rc_trim_us);
    FC_COPY_FIELD(mincheck_us);
    FC_COPY_FIELD(minthrottle_us);
    FC_COPY_FIELD(maxthrottle_us);
    FC_COPY_FIELD(mincommand_us);
    FC_COPY_FIELD(motor_idle);
    FC_COPY_FIELD(motor_range);
    FC_COPY_FIELD(sag_compensation);
    FC_COPY_FIELD(iterm_relax_cutoff_hz);
    FC_COPY_FIELD(tpa_rate_pct);
    FC_COPY_FIELD(tpa_breakpoint_us);
    FC_COPY_FIELD(tpa_low_rate_pct);
    FC_COPY_FIELD(tpa_low_breakpoint_us);
    FC_COPY_FIELD(anti_gravity_gain);
    FC_COPY_FIELD(anti_gravity_cutoff_hz);
    FC_COPY_FIELD(anti_gravity_p_gain);
    FC_COPY_FIELD(gyro_lpf_min_hz);
    FC_COPY_FIELD(gyro_lpf_max_hz);
    FC_COPY_FIELD(gyro_lpf_expo);
    FC_COPY_FIELD(gyro_lpf2_hz);
    FC_COPY_FIELD(dterm_lpf_min_hz);
    FC_COPY_FIELD(dterm_lpf_max_hz);
    FC_COPY_FIELD(dterm_lpf_expo);
    FC_COPY_FIELD(dterm_lpf2_hz);
    FC_COPY_FIELD(d_min_gain);
    FC_COPY_FIELD(d_min_advance);
    FC_COPY_FIELD(rc_smoothing_auto_factor);
    FC_COPY_FIELD(rc_smoothing_setpoint_cutoff_hz);
    FC_COPY_FIELD(rc_smoothing_throttle_cutoff_hz);
    FC_COPY_FIELD(rc_smoothing_feedforward_cutoff_hz);
    FC_COPY_FIELD(feedforward_smooth_pct);
    FC_COPY_FIELD(feedforward_jitter);
    FC_COPY_FIELD(feedforward_boost);
    FC_COPY_FIELD(feedforward_max_rate_pct);
    FC_COPY_FIELD(yaw_lpf_hz);
    FC_COPY_FIELD(pid_sum_limit);
    FC_COPY_FIELD(pid_sum_limit_yaw);
    FC_COPY_FIELD(iterm_limit);
    FC_COPY_FIELD(iterm_windup_pct);
    FC_COPY_FIELD(throttle_boost_pct);
    FC_COPY_FIELD(throttle_boost_cutoff_hz);
    FC_COPY_ARR(pid_p);
    FC_COPY_ARR(pid_i);
    FC_COPY_ARR(pid_d);
    FC_COPY_ARR(pid_ff);
    FC_COPY_ARR(d_min);
    dst->struct_size = (uint32_t)sizeof(*dst);
    dst->version = FC_PARITY_PROFILE_VERSION;
    return 0;
}

static int fc_bad(const char *msg, char *err, size_t err_cap) {
    if (err && err_cap) {
        strncpy(err, msg, err_cap - 1u);
        err[err_cap - 1u] = '\0';
    }
    return -1;
}

static int fc_finite_range(float v, float lo, float hi, const char *msg, char *err,
                           size_t err_cap) {
    if (!mt_is_finite(v) || v < lo || v > hi)
        return fc_bad(msg, err, err_cap);
    return 0;
}

int fc_parity_validate(const fc_parity_profile *p, char *err, size_t err_cap) {
    if (!p)
        return fc_bad("parity profile is NULL", err, err_cap);
    if (err && err_cap)
        err[0] = '\0';
    if (p->struct_size != (uint32_t)sizeof(*p))
        return fc_bad("parity struct_size mismatch", err, err_cap);
    if (p->version != FC_PARITY_PROFILE_VERSION)
        return fc_bad("parity version mismatch", err, err_cap);
    if (p->rates_type != 0u)
        return fc_bad("rates_type must be ACTUAL", err, err_cap);
    /* T-189: перечисления профиля — как в ADR-040 v1 (расширено RPY_INC=4
     * для iterm_relax); значения вне допустимых отвергаются до apply/PG. */
    if (p->iterm_relax > 4u)
        return fc_bad("iterm_relax out of range", err, err_cap);
    if (p->iterm_relax_type > 1u)
        return fc_bad("iterm_relax_type out of range", err, err_cap);
    if (p->tpa_mode > 1u)
        return fc_bad("tpa_mode out of range", err, err_cap);
    if (p->tpa_low_always > 1u)
        return fc_bad("tpa_low_always out of range", err, err_cap);
    if (p->anti_gravity > FC_PARITY_FLAG_OFF || p->airmode_off_mix_scaling > FC_PARITY_FLAG_OFF ||
        p->dyn_lpf > FC_PARITY_FLAG_OFF || p->use_d_min > FC_PARITY_FLAG_OFF ||
        p->rc_smoothing_mode > FC_PARITY_FLAG_OFF || p->throttle_boost > FC_PARITY_FLAG_OFF)
        return fc_bad("parity flag value out of range", err, err_cap);
    for (int i = 0; i < 3; i++) {
        if (fc_finite_range(p->rc_rate[i], 0.1f, 100.0f, "rc_rate out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->rate[i], 0.0f, 500.0f, "rate out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->expo[i], 0.0f, 100.0f, "expo out of range", err, err_cap) != 0)
            return -1;
        /* T-189: BF CLI range CONTROL_RATE_CONFIG_RATE_LIMIT_MIN..MAX. */
        if (fc_finite_range(p->rate_limit[i], 200.0f, 1998.0f, "rate_limit out of range", err,
                            err_cap) != 0)
            return -1;
        if (fc_finite_range(p->pid_p[i], 0.0f, 500.0f, "pid_p out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->pid_i[i], 0.0f, 500.0f, "pid_i out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->pid_d[i], 0.0f, 1000.0f, "pid_d out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->pid_ff[i], 0.0f, 1000.0f, "pid_ff out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->d_min[i], 0.0f, 200.0f, "d_min out of range", err, err_cap) != 0)
            return -1;
        if (fc_finite_range(p->rc_trim_us[i], -200.0f, 200.0f, "rc_trim out of range", err,
                            err_cap) != 0)
            return -1;
    }
    if (fc_finite_range(p->gyro_lpf_min_hz, 10.0f, 2000.0f, "gyro_lpf_min_hz out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->gyro_lpf_max_hz, p->gyro_lpf_min_hz, 3000.0f,
                        "gyro_lpf_max_hz out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->gyro_lpf2_hz, 10.0f, 3000.0f, "gyro_lpf2_hz out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->dterm_lpf_min_hz, 10.0f, 2000.0f, "dterm_lpf_min_hz out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->dterm_lpf_max_hz, p->dterm_lpf_min_hz, 3000.0f,
                        "dterm_lpf_max_hz out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->dterm_lpf2_hz, 10.0f, 3000.0f, "dterm_lpf2_hz out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->iterm_relax_cutoff_hz, 1.0f, 500.0f,
                        "iterm_relax_cutoff_hz out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->yaw_lpf_hz, 10.0f, 1000.0f, "yaw_lpf_hz out of range", err, err_cap) !=
        0)
        return -1;
    if (fc_finite_range(p->pid_sum_limit, 1.0f, 2000.0f, "pid_sum_limit out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->pid_sum_limit_yaw, 1.0f, 2000.0f, "pid_sum_limit_yaw out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->iterm_limit, 1.0f, 2000.0f, "iterm_limit out of range", err, err_cap) !=
        0)
        return -1;
    if (fc_finite_range(p->iterm_windup_pct, 0.0f, 99.0f, "iterm_windup_pct out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->throttle_boost_pct, 0.0f, 100.0f, "throttle_boost_pct out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->throttle_boost_cutoff_hz, 1.0f, 500.0f,
                        "throttle_boost_cutoff_hz out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->rc_center_us, 1400.0f, 1600.0f, "rc_center_us out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->rc_deadband_us, 0.0f, 100.0f, "rc_deadband_us out of range", err,
                        err_cap) != 0)
        return -1;
    if (!mt_is_finite(p->mincommand_us) || !mt_is_finite(p->mincheck_us) ||
        !mt_is_finite(p->minthrottle_us) || !mt_is_finite(p->maxthrottle_us) ||
        p->mincommand_us > p->mincheck_us || p->mincheck_us >= p->maxthrottle_us ||
        p->minthrottle_us > p->maxthrottle_us || p->minthrottle_us < p->mincommand_us)
        return fc_bad("throttle endpoints out of order", err, err_cap);
    if (fc_finite_range(p->motor_idle, 0.0f, 0.5f, "motor_idle out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->motor_range, 0.0f, 1.0f, "motor_range out of range", err, err_cap) != 0)
        return -1;
    if (p->motor_idle + p->motor_range > 1.0f)
        return fc_bad("motor_idle + motor_range > 1", err, err_cap);
    if (!mt_is_finite(p->sag_compensation) || p->sag_compensation < 0.0f ||
        p->sag_compensation > 10.0f)
        return fc_bad("sag_compensation out of range", err, err_cap);
    if (p->rx_rate_hz < 50u || p->rx_rate_hz > 1000u)
        return fc_bad("rx_rate_hz out of range", err, err_cap);
    /* T-189: BF TPA_MAX = 100 (pid.h); PG-поле uint8_t с тем же диапазоном. */
    if (fc_finite_range(p->tpa_rate_pct, 0.0f, 100.0f, "tpa_rate_pct out of range", err, err_cap) !=
        0)
        return -1;
    if (fc_finite_range(p->tpa_low_rate_pct, 0.0f, 100.0f, "tpa_low_rate_pct out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->tpa_breakpoint_us, 1000.0f, 2000.0f, "tpa_breakpoint_us out of range",
                        err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->tpa_low_breakpoint_us, 1000.0f, 2000.0f,
                        "tpa_low_breakpoint_us out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->anti_gravity_gain, 0.0f, 1000.0f, "anti_gravity_gain out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->anti_gravity_cutoff_hz, 1.0f, 500.0f,
                        "anti_gravity_cutoff_hz out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->anti_gravity_p_gain, 0.0f, 1000.0f, "anti_gravity_p_gain out of range",
                        err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->d_min_gain, 0.0f, 250.0f, "d_min_gain out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->d_min_advance, 0.0f, 200.0f, "d_min_advance out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->feedforward_smooth_pct, 0.0f, 100.0f,
                        "feedforward_smooth_pct out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->feedforward_jitter, 0.0f, 100.0f, "feedforward_jitter out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->feedforward_boost, 0.0f, 100.0f, "feedforward_boost out of range", err,
                        err_cap) != 0)
        return -1;
    if (fc_finite_range(p->feedforward_max_rate_pct, 0.0f, 100.0f,
                        "feedforward_max_rate_pct out of range", err, err_cap) != 0)
        return -1;
    /* T-189: те же 0..200, что пишет/читает parity PG (patch 0031, BF uint8). */
    if (fc_finite_range(p->rc_smoothing_setpoint_cutoff_hz, 0.0f, 200.0f,
                        "rc_smoothing cutoff out of range", err, err_cap) != 0 ||
        fc_finite_range(p->rc_smoothing_throttle_cutoff_hz, 0.0f, 200.0f,
                        "rc_smoothing cutoff out of range", err, err_cap) != 0 ||
        fc_finite_range(p->rc_smoothing_feedforward_cutoff_hz, 0.0f, 200.0f,
                        "rc_smoothing cutoff out of range", err, err_cap) != 0)
        return -1;
    if (fc_finite_range(p->rc_smoothing_auto_factor, 1.0f, 100.0f,
                        "rc_smoothing_auto_factor out of range", err, err_cap) != 0)
        return -1;
    return 0;
}

/* ============================ фильтры =================================== */

float fc_parity_pt1_gain(float cutoff_hz, float dT) {
    float omega = FC_PI * 2.0f * cutoff_hz * dT;
    return omega / (omega + 1.0f);
}

float fc_parity_pt2_gain(float cutoff_hz, float dT) {
    return fc_parity_pt1_gain(cutoff_hz * 1.553773974f, dT);
}

float fc_parity_pt3_gain(float cutoff_hz, float dT) {
    return fc_parity_pt1_gain(cutoff_hz * 1.961459177f, dT);
}

void fc_parity_pt1_init(fc_parity_pt1 *f, float cutoff_hz, float dT) {
    f->state = 0.0f;
    f->gain = fc_parity_pt1_gain(cutoff_hz, dT);
}

void fc_parity_pt2_init(fc_parity_pt2 *f, float cutoff_hz, float dT) {
    f->state = 0.0f;
    f->state1 = 0.0f;
    f->gain = fc_parity_pt2_gain(cutoff_hz, dT);
}

void fc_parity_pt3_init(fc_parity_pt3 *f, float cutoff_hz, float dT) {
    f->state = 0.0f;
    f->state1 = 0.0f;
    f->state2 = 0.0f;
    f->gain = fc_parity_pt3_gain(cutoff_hz, dT);
}

void fc_parity_pt1_update(fc_parity_pt1 *f, float cutoff_hz, float dT) {
    f->gain = fc_parity_pt1_gain(cutoff_hz, dT);
}

void fc_parity_pt2_update(fc_parity_pt2 *f, float cutoff_hz, float dT) {
    f->gain = fc_parity_pt2_gain(cutoff_hz, dT);
}

void fc_parity_pt3_update(fc_parity_pt3 *f, float cutoff_hz, float dT) {
    f->gain = fc_parity_pt3_gain(cutoff_hz, dT);
}

float fc_parity_pt1_apply(fc_parity_pt1 *f, float x) {
    f->state += f->gain * (x - f->state);
    return f->state;
}

float fc_parity_pt2_apply(fc_parity_pt2 *f, float x) {
    f->state1 += f->gain * (x - f->state1);
    f->state += f->gain * (f->state1 - f->state);
    return f->state;
}

float fc_parity_pt3_apply(fc_parity_pt3 *f, float x) {
    f->state1 += f->gain * (x - f->state1);
    f->state2 += f->gain * (f->state1 - f->state2);
    f->state += f->gain * (f->state2 - f->state);
    return f->state;
}

void fc_parity_pt3_seed(fc_parity_pt3 *f, float x) {
    f->state = x;
    f->state1 = x;
    f->state2 = x;
}

float fc_parity_dyn_lpf_cutoff(float throttle, float min_hz, float max_hz, float expo) {
    float t = mt_clampf(throttle, 0.0f, 1.0f);
    return (max_hz - min_hz) * (t * (1.0f - t) * (expo * 0.1f) + t) + min_hz;
}

/* ============================ рейты и газ ================================ */

float fc_parity_rates_actual_dps(int axis, float stick, const fc_parity_profile *p) {
    int a = (axis >= 0 && axis < 3) ? axis : 0;
    float expo = p->expo[a] * 0.01f;
    float abs_c = mt_fabsf(stick);
    float c2 = stick * stick;
    float c5 = c2 * c2 * stick;
    float expof = abs_c * (c5 * expo + stick * (1.0f - expo));
    float center = p->rc_rate[a] * 10.0f;
    float movement = fc_fmax(0.0f, p->rate[a] * 10.0f - center);
    float rate = stick * center + movement * expof;
    /* Канонический нуль: знак нуля входит в fc_state_hash, а его выбор
     * зависит от компиляторной обработки промежуточных результатов. */
    return rate == 0.0f ? 0.0f : rate;
}

float fc_parity_max_rate_dps(int axis, const fc_parity_profile *p) {
    int a = (axis >= 0 && axis < 3) ? axis : 0;
    float v = fc_parity_rates_actual_dps(a, 1.0f, p);
    return mt_clampf(v, -p->rate_limit[a], p->rate_limit[a]);
}

float fc_parity_throttle_boost_factor(float throttle_boost_pct) {
    /* BF pid_init.c:315-317 — throttleBoost = pidProfile->throttle_boost * 0.1f;
     * mixer.c:661-663 — throttle += throttleBoost * throttleHpf. */
    return 0.1f * throttle_boost_pct;
}

float fc_parity_throttle_norm(uint16_t us, const fc_parity_profile *p) {
    float d = (float)us - p->mincheck_us;
    float span = p->maxthrottle_us - p->mincheck_us;
    float t = mt_clampf(d / span, 0.0f, 1.0f);
    return p->motor_idle + p->motor_range * t;
}

/* ==================== состояние контура ================================= */

#define FC_RX_INTERVAL_MIN_US 950u
#define FC_RX_INTERVAL_MAX_US 65500u

uint16_t fc_parity_rx_interval_clamp(uint32_t frame_delta_us) {
    if (frame_delta_us < FC_RX_INTERVAL_MIN_US)
        return (uint16_t)FC_RX_INTERVAL_MIN_US;
    if (frame_delta_us > FC_RX_INTERVAL_MAX_US)
        return (uint16_t)FC_RX_INTERVAL_MAX_US;
    return (uint16_t)frame_delta_us;
}

void fc_parity_ctrl_rx_note_frame(fc_parity_ctrl *c, uint32_t frame_time_us) {
    if (!c)
        return;
    if (c->rx_have_frame_time) {
        const uint32_t delta = frame_time_us - c->rx_last_frame_time_us;
        c->rx_interval_valid = (delta >= FC_RX_INTERVAL_MIN_US &&
                                delta <= FC_RX_INTERVAL_MAX_US) ? 1u : 0u;
        c->rx_interval_us = fc_parity_rx_interval_clamp(delta);
        c->rx_rate_hz = 1000000.0f / (float)c->rx_interval_us;
    }
    c->rx_last_frame_time_us = frame_time_us;
    c->rx_have_frame_time = 1u;
}

void fc_parity_ctrl_set_rx_interval_us(fc_parity_ctrl *c, uint16_t interval_us) {
    if (!c)
        return;
    c->rx_interval_valid = 1u;
    c->rx_interval_us = fc_parity_rx_interval_clamp((uint32_t)interval_us);
    c->rx_rate_hz = 1000000.0f / (float)c->rx_interval_us;
}

void fc_parity_ctrl_init(fc_parity_ctrl *c, const fc_parity_profile *p, float dT) {
    memset(c, 0, sizeof(*c));
    c->rx_rate_hz = (float)p->rx_rate_hz;
    c->rx_interval_us = fc_parity_rx_interval_clamp(
        (uint32_t)(1000000.0f / (float)p->rx_rate_hz + 0.5f));
    c->rx_interval_valid = 1u;
    c->prev_rx_interval_us = 0.0f;
    c->gyro_lpf1_cutoff = p->gyro_lpf_min_hz;
    c->dterm_lpf1_cutoff = p->dterm_lpf_min_hz;
    for (int i = 0; i < 3; i++) {
        fc_parity_pt1_init(&c->gyro_lpf1[i], c->gyro_lpf1_cutoff, dT);
        fc_parity_pt1_init(&c->gyro_lpf2[i], p->gyro_lpf2_hz, dT);
        fc_parity_pt1_init(&c->d_lpf1[i], c->dterm_lpf1_cutoff, dT);
        fc_parity_pt1_init(&c->d_lpf2[i], p->dterm_lpf2_hz, dT);
        fc_parity_pt2_init(&c->dmin_range[i], FC_DMIN_RANGE_HZ, dT);
        fc_parity_pt2_init(&c->dmin_lowpass[i], FC_DMIN_LOWPASS_HZ, dT);
        fc_parity_pt1_init(&c->iterm_lpf_state[i], p->iterm_relax_cutoff_hz, dT);
        c->d_min_percent[i] = 0.0f;
    }
    fc_parity_pt1_init(&c->pterm_yaw_lpf, p->yaw_lpf_hz, dT);
    fc_parity_pt2_init(&c->ag_lpf, p->anti_gravity_cutoff_hz, dT);
    fc_parity_pt1_init(&c->throttle_lpf, p->throttle_boost_cutoff_hz, dT);
    c->prev_throttle = 0.0f;
    c->throttle = 0.0f;
    c->prev_q_throttle = -1;
    c->last_dyn_update_ms = 0u;
    c->first_tick = 1u;
}

void fc_parity_ctrl_reset_pid(fc_parity_ctrl *c) {
    for (int i = 0; i < 3; i++) {
        c->i_term[i] = 0.0f;
        c->prev_pid_setpoint[i] = 0.0f;
        c->pid_sum[i] = 0.0f;
        c->setpoint_rate[i] = 0.0f;
        c->raw_setpoint[i] = 0.0f;
        c->ff_raw[i] = 0.0f;
        c->ff_smoothed[i] = 0.0f;
        c->ff_prev_rc[i] = 0.0f;
        c->ff_prev_delta[i] = 0.0f;
        c->ff_prev_setpoint[i] = 0.0f;
        c->ff_prev_speed[i] = 0.0f;
        c->ff_prev_accel[i] = 0.0f;
        c->ff_prev_dup[i] = 0u;
        c->d_out[i] = 0.0f;
        c->prev_gyro_d[i] = 0.0f;
    }
    c->throttle_cmd = 1000.0f;
    c->first_tick = 1u;
}

void fc_parity_ctrl_reset_iterm(fc_parity_ctrl *c) {
    if (!c)
        return;
    for (int i = 0; i < 3; i++)
        c->i_term[i] = 0.0f;
}

/* T-202: сброс переходного состояния контура при физическом автореспавне —
 * та же семантика, что pidResetRespawnTransient() + gyroInitFilters() в
 * Betaflight host-HAL (T-202): обнуляются I-term и P/I/D/F/Sum, предыдущий
 * отфильтрованный гироскоп D-терма, фильтры гироскопа/D-терма/d_min/iterm
 * relax/pterm-yaw. RC-smoothing, feedforward, throttle-LPF/boost, anti-gravity
 * LPF, throttle-история и TPA-гистерезис сохраняются — они зависят только от RC. */
void fc_parity_ctrl_reset_respawn(fc_parity_ctrl *c) {
    if (!c)
        return;
    for (int i = 0; i < 3; i++) {
        c->i_term[i] = 0.0f;
        c->prev_pid_setpoint[i] = 0.0f;
        c->pid_sum[i] = 0.0f;
        c->gyro_lpf1[i].state = 0.0f;
        c->gyro_lpf2[i].state = 0.0f;
        c->gyro_out[i] = 0.0f;
        c->prev_gyro_d[i] = 0.0f;
        c->d_lpf1[i].state = 0.0f;
        c->d_lpf2[i].state = 0.0f;
        c->d_out[i] = 0.0f;
        c->iterm_lpf_state[i].state = 0.0f;
        c->dmin_range[i].state = 0.0f;
        c->dmin_range[i].state1 = 0.0f;
        c->dmin_lowpass[i].state = 0.0f;
        c->dmin_lowpass[i].state1 = 0.0f;
        c->d_min_percent[i] = 0.0f;
    }
    c->pterm_yaw_lpf.state = 0.0f;
}

/* T-212: force disarm — снять все переходные состояния контура (PID, FF,
 * RC-smoothing, фильтры приёма, throttle/AG/TPA) до нового ARM. Профиль и
 * коэффициенты не меняются; при новом ARM фильтры пересеиваются по стикам. */
void fc_parity_ctrl_reset_force_disarm(fc_parity_ctrl *c) {
    if (!c)
        return;
    fc_parity_ctrl_reset_pid(c);
    fc_parity_ctrl_reset_filters(c);
    for (int i = 0; i < 3; i++) {
        c->setpoint_rate[i] = 0.0f;
        c->pid_sum[i] = 0.0f;
    }
    for (int i = 0; i < 4; i++)
        c->motor_cmd[i] = 0.0f;
    c->ff_prev_rx_interval = 0.0f;
    c->throttle_cmd = 1000.0f;
    c->first_tick = 1u;
}

void fc_parity_ctrl_reset_filters(fc_parity_ctrl *c) {
    if (!c)
        return;
    for (int i = 0; i < 3; i++) {
        c->gyro_lpf1[i].state = 0.0f;
        c->gyro_lpf2[i].state = 0.0f;
        c->gyro_out[i] = 0.0f;
        c->prev_gyro_d[i] = 0.0f;
        c->d_lpf1[i].state = 0.0f;
        c->d_lpf2[i].state = 0.0f;
        c->d_out[i] = 0.0f;
        c->iterm_lpf_state[i].state = 0.0f;
        c->dmin_range[i].state = 0.0f;
        c->dmin_range[i].state1 = 0.0f;
        c->dmin_lowpass[i].state = 0.0f;
        c->dmin_lowpass[i].state1 = 0.0f;
        c->d_min_percent[i] = 0.0f;
        c->sm_ff[i].state = 0.0f;
        c->sm_ff[i].state1 = 0.0f;
        c->sm_ff[i].state2 = 0.0f;
        c->ff_smoothed[i] = 0.0f;
        c->raw_setpoint[i] = 0.0f;
        c->ff_raw[i] = 0.0f;
    }
    for (int i = 0; i < 4; i++) {
        c->sm_setpoint[i].state = 0.0f;
        c->sm_setpoint[i].state1 = 0.0f;
        c->sm_setpoint[i].state2 = 0.0f;
        c->rx_data[i] = 0.0f;
        c->rc_command[i] = 0.0f;
    }
    c->pterm_yaw_lpf.state = 0.0f;
    c->ag_lpf.state = 0.0f;
    c->ag_lpf.state1 = 0.0f;
    c->ag_throttle_d = 0.0f;
    c->iterm_accelerator = 0.0f;
    c->throttle_lpf.state = 0.0f;
    c->throttle = 0.0f;
    c->motor_mix_range = 0.0f;
    for (int i = 0; i < 4; i++)
        c->motor_cmd[i] = 0.0f;
    c->prev_throttle = 0.0f;
    c->prev_q_throttle = -1;
    c->last_dyn_update_ms = 0u;
    c->tpa_factor = 0.0f;
    c->tpa_low_faded = 0u;
    c->smoothed_rx_rate_hz = 0.0f;
    c->prev_rx_rate_hz = 0.0f;
    c->prev_rx_interval_us = 0.0f;
    c->sample_count = 0u;
    c->smoothing_seeded = 0u;
    c->filter_initialized = 0u;
    c->sm_initialized = 0u;
    c->first_tick = 1u;
}

/* Массив ровно из 4 каналов BF: ROLL, PITCH, YAW, THROTTLE. */
static void fc_update_rc_command(fc_parity_ctrl *c, const fc_parity_profile *p,
                                 const uint16_t rc_us[4]) {
    const float center = p->rc_center_us;
    const float deadband = p->rc_deadband_us;
    for (int i = 0; i < 3; i++) {
        float us = (float)rc_us[i] + p->rc_trim_us[i];
        float diff = us - center;
        float tmp = mt_fabsf(diff);
        if (tmp > 500.0f)
            tmp = 500.0f;
        /* ADR-040/T-128: deadband подавляет только квантование центра
         * CRSF (±2 мкс -> 0); за пределами deadband стик идёт без сдвига,
         * как в host-HAL BF (там BF deadband = 0). */
        if (!(tmp > deadband))
            tmp = 0.0f;
        if (i == 2)
            tmp = -tmp; /* yaw_control_reversed = false */
        if (diff < 0.0f)
            tmp = -tmp;
        c->rc_command[i] = tmp;
    }
    float tmp = (float)rc_us[3]; /* BF THROTTLE */
    if (tmp < p->mincheck_us)
        tmp = p->mincheck_us;
    if (tmp > p->maxthrottle_us)
        tmp = p->maxthrottle_us;
    c->rc_command[3] =
        1000.0f + (tmp - p->mincheck_us) * 1000.0f / (p->maxthrottle_us - p->mincheck_us);
}

static void fc_calc_feedforward(fc_parity_ctrl *c, const fc_parity_profile *p, int axis,
                                float rx_interval_s, float rx_rate_hz) {
    const float delta = mt_fabsf(c->rc_command[axis] - c->ff_prev_rc[axis]);
    c->ff_prev_rc[axis] = c->rc_command[axis];
    float attenuator = 1.0f;
    if (p->feedforward_jitter > 0.0f && delta < p->feedforward_jitter) {
        float inv = 1.0f / (2.0f * p->feedforward_jitter);
        attenuator = fc_fmax(1.0f - (delta + c->ff_prev_delta[axis]) * inv, 0.0f);
        attenuator = 1.0f - attenuator * attenuator;
    }
    c->ff_prev_delta[axis] = delta;
    float setpoint = c->raw_setpoint[axis];
    float speed = setpoint - c->ff_prev_setpoint[axis];
    c->ff_prev_setpoint[axis] = setpoint;
    float zero_accel = 1.0f;
    float rate = rx_rate_hz;
    if (delta != 0.0f) {
        if (c->ff_prev_dup[axis]) {
            float sum = rx_interval_s + c->ff_prev_rx_interval;
            rate = sum > 0.0f ? 1.0f / sum : 0.0f;
            zero_accel = 0.0f;
        }
        speed *= rate;
        c->ff_prev_dup[axis] = 0u;
    } else {
        if (!c->ff_prev_dup[axis]) {
            speed = c->ff_prev_speed[axis];
            if (mt_fabsf(setpoint) < 0.95f * fc_parity_max_rate_dps(axis, p))
                speed += c->ff_prev_accel[axis];
            zero_accel = 0.0f;
        } else {
            speed = 0.0f;
            c->ff_prev_speed[axis] = 0.0f;
            zero_accel = 0.0f;
        }
        c->ff_prev_dup[axis] = 1u;
    }
    c->ff_prev_rx_interval = rx_interval_s;
    float smooth = 1.0f - 0.01f * p->feedforward_smooth_pct;
    speed = c->ff_prev_speed[axis] + smooth * (speed - c->ff_prev_speed[axis]);
    float accel = (speed - c->ff_prev_speed[axis]) * rate * 0.01f;
    c->ff_prev_speed[axis] = speed;
    accel = c->ff_prev_accel[axis] + smooth * (accel - c->ff_prev_accel[axis]);
    c->ff_prev_accel[axis] = accel * zero_accel;
    accel *= (0.1f * p->feedforward_boost) * attenuator * zero_accel;
    float ff = (speed + accel) * attenuator;
    if (p->feedforward_max_rate_pct > 0.0f && axis < 2 && ff * setpoint > 0.0f) {
        /* BF 4.5.1: limit = (maxRcRate - |setpoint|) * feedforwardMaxRateLimit,
         * где feedforwardMaxRateLimit = pidProfile->feedforward_max_rate_limit
         * (хранится как целое без /100 — как в pid_init.c строки 424). */
        float limit =
            (fc_parity_max_rate_dps(axis, p) - mt_fabsf(setpoint)) * p->feedforward_max_rate_pct;
        ff = limit > 0.0f ? mt_clampf(ff, -limit, limit) : 0.0f;
    }
    c->ff_raw[axis] = ff;
}

static void fc_smoothing_cutoffs(fc_parity_ctrl *c, const fc_parity_profile *p, float dT) {
    float factor = 1.5f / (1.0f + p->rc_smoothing_auto_factor * 0.1f);
    float auto_cutoff =
        fc_fmax(FC_RC_SMOOTH_MIN_HZ, (float)(uint16_t)(c->smoothed_rx_rate_hz * factor));
    float cutoff_sp = p->rc_smoothing_setpoint_cutoff_hz > 0.0f ? p->rc_smoothing_setpoint_cutoff_hz
                                                                : auto_cutoff;
    float cutoff_thr = p->rc_smoothing_throttle_cutoff_hz > 0.0f
                           ? p->rc_smoothing_throttle_cutoff_hz
                           : auto_cutoff;
    float cutoff_ff = p->rc_smoothing_feedforward_cutoff_hz > 0.0f
                          ? p->rc_smoothing_feedforward_cutoff_hz
                          : auto_cutoff;
    if (c->sm_cutoff_sp != cutoff_sp) {
        for (int i = 0; i < 3; i++)
            fc_parity_pt3_update(&c->sm_setpoint[i], cutoff_sp, dT);
        c->sm_cutoff_sp = cutoff_sp;
    }
    if (c->sm_cutoff_thr != cutoff_thr) {
        fc_parity_pt3_update(&c->sm_setpoint[3], cutoff_thr, dT);
        c->sm_cutoff_thr = cutoff_thr;
    }
    if (c->sm_cutoff_ff != cutoff_ff) {
        for (int i = 0; i < 3; i++)
            fc_parity_pt3_update(&c->sm_ff[i], cutoff_ff, dT);
        c->sm_cutoff_ff = cutoff_ff;
    }
    c->filter_initialized = 1u;
}

/* BF processRcSmoothingFilter(): авто-кадастр RX-интервала и PT3-фильтры. */
static void fc_process_smoothing(fc_parity_ctrl *c, const fc_parity_profile *p, uint8_t rx_new,
                                 uint32_t time_ms, float dT) {
    if (!c->sm_initialized) {
        c->sm_initialized = 1u;
        c->smoothed_rx_rate_hz = 0.0f;
        c->sample_count = 0u;
        /* Первое включение авто-фильтров: состояния PT3 и gain пока нулевые. */
        for (int i = 0; i < 3; i++) {
            fc_parity_pt3_init(&c->sm_setpoint[i], 0.0f, dT);
            fc_parity_pt3_init(&c->sm_ff[i], 0.0f, dT);
        }
        fc_parity_pt3_init(&c->sm_setpoint[3], 0.0f, dT);
    }
    if (fc_flag_on(p->rc_smoothing_mode, 1) && rx_new && time_ms > 1000u) {
        float cur = (float)c->rx_interval_us;
        float prev = c->prev_rx_interval_us;
        if (c->rx_interval_valid && mt_fabsf(cur - prev) < prev - prev * 0.125f) {
            float rate = c->prev_rx_rate_hz + 0.1f * (c->rx_rate_hz - c->prev_rx_rate_hz);
            c->prev_rx_rate_hz = rate;
            if (c->sample_count != 0u) {
                c->sample_count--;
            } else {
                c->smoothed_rx_rate_hz = rate;
                fc_smoothing_cutoffs(c, p, dT);
                c->sample_count = 3u;
            }
        } else if (!c->rx_interval_valid) {
            c->sample_count = 0u;
        }
        c->prev_rx_interval_us = cur;
    }
    if (rx_new) {
        for (int i = 0; i < 4; i++)
            c->rx_data[i] = (i == 3) ? c->rc_command[3] : c->raw_setpoint[i];
    }
    /* T-127/SITL: засеять состояния PT3 текущими входами в первом кадре
     * после активации, иначе газ проваливается на ~170 тиков. */
    if (c->filter_initialized && rx_new && !c->smoothing_seeded) {
        for (int i = 0; i < 4; i++)
            fc_parity_pt3_seed(&c->sm_setpoint[i], c->rx_data[i]);
        for (int i = 0; i < 3; i++)
            fc_parity_pt3_seed(&c->sm_ff[i], c->ff_raw[i]);
        c->smoothing_seeded = 1u;
    }
    if (c->filter_initialized) {
        for (int i = 0; i < 3; i++)
            c->setpoint_rate[i] = fc_parity_pt3_apply(&c->sm_setpoint[i], c->rx_data[i]);
        c->throttle_cmd = fc_parity_pt3_apply(&c->sm_setpoint[3], c->rc_command[3]);
        for (int i = 0; i < 3; i++)
            c->ff_smoothed[i] = fc_parity_pt3_apply(&c->sm_ff[i], c->ff_raw[i]);
    } else {
        for (int i = 0; i < 3; i++)
            c->setpoint_rate[i] = c->rx_data[i];
        c->throttle_cmd = c->rx_data[3];
        for (int i = 0; i < 3; i++)
            c->ff_smoothed[i] = 0.0f;
    }
}

static void fc_update_dyn_lpf(fc_parity_ctrl *c, const fc_parity_profile *p, float throttle,
                              uint32_t time_ms, float dT) {
    if (!fc_flag_on(p->dyn_lpf, 1))
        return;
    if (time_ms - c->last_dyn_update_ms < FC_DYN_LPF_DELAY_MS)
        return;
    int q = (int)(throttle * (float)FC_DYN_LPF_STEPS + 0.5f);
    if (q == c->prev_q_throttle)
        return;
    float t = (float)q / (float)FC_DYN_LPF_STEPS;
    float gyro_cut =
        fc_parity_dyn_lpf_cutoff(t, p->gyro_lpf_min_hz, p->gyro_lpf_max_hz, p->gyro_lpf_expo);
    float d_cut =
        fc_parity_dyn_lpf_cutoff(t, p->dterm_lpf_min_hz, p->dterm_lpf_max_hz, p->dterm_lpf_expo);
    for (int i = 0; i < 3; i++) {
        fc_parity_pt1_update(&c->gyro_lpf1[i], gyro_cut, dT);
        fc_parity_pt1_update(&c->d_lpf1[i], d_cut, dT);
    }
    c->gyro_lpf1_cutoff = gyro_cut;
    c->dterm_lpf1_cutoff = d_cut;
    c->prev_q_throttle = (int16_t)q;
    c->last_dyn_update_ms = time_ms;
}

static void fc_update_tpa(fc_parity_ctrl *c, const fc_parity_profile *p, float throttle) {
    float tb = mt_clampf((p->tpa_breakpoint_us - 1000.0f) / 1000.0f, 0.0f, 0.99f);
    float mult = (0.01f * p->tpa_rate_pct) / (1.0f - tb);
    float tlb = mt_clampf((p->tpa_low_breakpoint_us - 1000.0f) / 1000.0f, 0.01f, 1.0f);
    tlb = fc_fmin(tlb, tb);
    float lowmult = p->tpa_low_rate_pct / (100.0f * tlb);
    int past = !(throttle < tlb && tlb > 0.01f);
    float rate;
    if (past || c->tpa_low_faded) {
        rate = mult * fc_fmax(throttle - tb, 0.0f);
        if (!p->tpa_low_always && !c->tpa_low_faded)
            c->tpa_low_faded = 1u;
    } else {
        rate = lowmult * (tlb - throttle);
    }
    c->tpa_factor = 1.0f - rate;
}

static void fc_update_anti_gravity(fc_parity_ctrl *c, const fc_parity_profile *p, float throttle,
                                   float dT) {
    if (!fc_flag_on(p->anti_gravity, 1)) {
        c->ag_throttle_d = 0.0f;
        c->iterm_accelerator = 0.0f;
        return;
    }
    float inv = 1.0f - throttle;
    float deriv = mt_fabsf(throttle - c->prev_throttle) / dT;
    deriv *= inv * inv;
    if (throttle > c->prev_throttle)
        deriv *= inv * 0.5f;
    c->prev_throttle = throttle;
    deriv = fc_parity_pt2_apply(&c->ag_lpf, deriv);
    c->ag_throttle_d = deriv * p->anti_gravity_gain;
    c->iterm_accelerator = c->ag_throttle_d * FC_ITERM_AG_KI;
}

void fc_parity_ctrl_step(fc_parity_ctrl *c, const fc_parity_profile *p, const uint16_t rc_us[16],
                         uint8_t rx_new, const float gyro_bf_dps[3], uint32_t time_ms, float dT,
                         float motor_cmd[4], float pid_sum[3], float setpoint_rate[3],
                         uint8_t gyro_overflow) {
    if (!c || !p || !gyro_bf_dps)
        return;
    const float pid_freq = 1.0f / dT;
    float gyro_filtered[3];
    float gyro_dterm[3];

    /* 1. RC -> rcCommand, rawSetpoint и feedforward (только новые кадры).
     * Контракт fc_rc_input использует AETR (0 roll, 1 pitch, 2 throttle,
     * 3 yaw); BF arrays — ROLL, PITCH, YAW, THROTTLE. */
    if (rx_new) {
        uint16_t rc_bf[4];
        rc_bf[0] = rc_us[0];
        rc_bf[1] = rc_us[1];
        rc_bf[2] = rc_us[3];
        rc_bf[3] = rc_us[2];
        fc_update_rc_command(c, p, rc_bf);
        float rx_interval_s = (float)c->rx_interval_us * 1.0e-6f;
        float rx_rate = c->rx_rate_hz;
        for (int axis = 0; axis < 3; axis++) {
            /* BF: rcCommandDivider = 500 - deadband, но deadband в PG BF
             * остаётся 0 (снап центра делает host-HAL), поэтому делитель 500. */
            float cf = c->rc_command[axis] / 500.0f;
            float rate = fc_parity_rates_actual_dps(axis, cf, p);
            c->raw_setpoint[axis] = mt_clampf(rate, -p->rate_limit[axis], p->rate_limit[axis]);
            fc_calc_feedforward(c, p, axis, rx_interval_s, rx_rate);
        }
    }
    /* 2. RC smoothing (каждый PID-цикл). */
    fc_process_smoothing(c, p, rx_new, time_ms, dT);

    /* 3. Фильтры гироскопа BF: LPF2 (downsample) -> LPF1 dyn. */
    for (int i = 0; i < 3; i++) {
        float g2 = fc_parity_pt1_apply(&c->gyro_lpf2[i], gyro_bf_dps[i]);
        gyro_filtered[i] = fc_parity_pt1_apply(&c->gyro_lpf1[i], g2);
        c->gyro_out[i] = gyro_filtered[i];
    }
    for (int i = 0; i < 3; i++) {
        float gd = fc_parity_pt1_apply(&c->d_lpf1[i], gyro_filtered[i]);
        gyro_dterm[i] = fc_parity_pt1_apply(&c->d_lpf2[i], gd);
    }

    /* 4. Windup и фильтры anti-gravity/TPA в BF обновляются в mixTable
     * (конец тика) по сглаженному throttle до микшера: PID текущего тика
     * использует значения прошлого тика. Повторный вызов с c->throttle
     * (clamp микшера) давал скачки производной на 0.15 за тик при насыщении
     * микшера и взрыв anti-gravity P-boost (звон ~10 Гц). */
    float dyn_ci = 1.0f;
    if (p->iterm_windup_pct > 0.0f) {
        float inv = 1.0f / (1.0f - 0.01f * p->iterm_windup_pct);
        dyn_ci = mt_clampf((1.0f - c->motor_mix_range) * inv, 0.0f, 1.0f);
    }
    float ag_p_gain = (p->anti_gravity_p_gain * 0.01f) * FC_ITERM_AG_KP;

    /* 5. PID-контроллер BF (Acro). T-190: при активном gyro overflow BF
     * обнуляет P/I/D/F и Sum (pid.c:1137-1150); микшер и газ продолжают
     * работать, моторы идут по карте газа без стабилизации. */
    for (int axis = 0; axis < 3; axis++) {
        if (gyro_overflow) {
            c->i_term[axis] = 0.0f;
            c->pid_sum[axis] = 0.0f;
            c->prev_gyro_d[axis] = gyro_dterm[axis];
            c->prev_pid_setpoint[axis] = c->setpoint_rate[axis];
            continue;
        }
        float sp = c->setpoint_rate[axis];
        float gyro = gyro_filtered[axis];
        float error = sp - gyro;
        float iterm_error = error;
        float iterm = c->i_term[axis];
        if (p->iterm_relax != 0u && (axis < 2 || p->iterm_relax >= 3u)) {
            float lpf = fc_parity_pt1_apply(&c->iterm_lpf_state[axis], sp);
            float hpf = mt_fabsf(sp - lpf);
            float factor = fc_fmax(0.0f, 1.0f - hpf / FC_ITERM_RELAX_THRESHOLD);
            int decreasing =
                ((iterm > 0.0f && iterm_error < 0.0f) || (iterm < 0.0f && iterm_error > 0.0f));
            /* T-189: BF пропускает relax только для RP_INC/RPY_INC
             * (пиковый нарастающий I); RPY (ADR 3) релаксируется всегда. */
            if ((p->iterm_relax == 2u || p->iterm_relax == 4u) && decreasing) {
                /* nothing: keep itermErrorRate */
            } else if (p->iterm_relax_type == 0u) {
                iterm_error *= factor;
            } else if (p->iterm_relax_type == 1u) {
                float db = mt_fabsf(lpf - gyro) - hpf;
                iterm_error = db > 0.0f ? (lpf - gyro > 0.0f ? db : -db) : 0.0f;
            } else {
                iterm_error = 0.0f;
            }
        }
        error = sp - gyro;
        float kp = FC_PID_FREQ_SCALE * p->pid_p[axis];
        float ki = FC_PID_I_SCALE * p->pid_i[axis] * (axis == 2 ? 2.5f : 1.0f);
        float kd = FC_PID_D_SCALE * p->pid_d[axis];
        float kf = FC_PID_FF_SCALE * p->pid_ff[axis] * 0.01f;

        float p_term = kp * error;
        if (axis == 2)
            p_term = fc_parity_pt1_apply(&c->pterm_yaw_lpf, p_term);
        float acc = axis == 2 ? 0.0f : c->iterm_accelerator;
        c->i_term[axis] = mt_clampf(iterm + (ki + acc) * dyn_ci * dT * iterm_error, -p->iterm_limit,
                                    p->iterm_limit);

        float ff = c->ff_smoothed[axis];
        c->prev_pid_setpoint[axis] = sp;
        float d_term = 0.0f;
        if (kd > 0.0f) {
            float delta = -(gyro_dterm[axis] - c->prev_gyro_d[axis]) * pid_freq;
            float pre_tpa = kd * delta;
            float d_min_factor = 1.0f;
            float d_min = p->d_min[axis];
            if (fc_flag_on(p->use_d_min, 1) && d_min > 0.0f && d_min < p->pid_d[axis]) {
                float percent = d_min / p->pid_d[axis];
                float gyro_gain = FC_DMIN_GAIN_FACTOR * p->d_min_gain / FC_DMIN_LOWPASS_HZ;
                float set_gain = FC_DMIN_GAIN_FACTOR * p->d_min_gain * p->d_min_advance * 0.01f /
                                 FC_DMIN_LOWPASS_HZ;
                float gyro_factor =
                    mt_fabsf(fc_parity_pt2_apply(&c->dmin_range[axis], delta)) * gyro_gain;
                float set_factor = mt_fabsf(ff) * set_gain;
                d_min_factor = fc_fmax(gyro_factor, set_factor);
                d_min_factor = percent + (1.0f - percent) * d_min_factor;
                d_min_factor = fc_parity_pt2_apply(&c->dmin_lowpass[axis], d_min_factor);
                d_min_factor = fc_fmin(d_min_factor, 1.0f);
                c->d_min_percent[axis] = d_min_factor;
            }
            d_term = pre_tpa * d_min_factor * c->tpa_factor;
            c->prev_gyro_d[axis] = gyro_dterm[axis];
        }
        float f_term = kf * ff;
        if (axis != 2) {
            float attenuator = fc_fmax(mt_fabsf(sp) / 50.0f, 1.0f);
            p_term *= 1.0f + (c->ag_throttle_d / attenuator) * ag_p_gain;
        }
        float sum = p_term + c->i_term[axis] + d_term + f_term;
        c->pid_sum[axis] = mt_clampf(sum, -p->pid_sum_limit, p->pid_sum_limit);
    }

    /* 6. mixTable: throttle boost, dyn LPF, airmode-off масштаб, моторы. */
    float throttle = mt_clampf((c->throttle_cmd - 1000.0f) / 1000.0f, 0.0f, 1.0f);
    fc_update_anti_gravity(c, p, throttle, dT);
    fc_update_tpa(c, p, throttle);
    fc_update_dyn_lpf(c, p, throttle, time_ms, dT);
    if (fc_flag_on(p->throttle_boost, 1) && p->throttle_boost_pct > 0.0f) {
        float hpf = throttle - fc_parity_pt1_apply(&c->throttle_lpf, throttle);
        /* T-189: точная BF-семантика (0.1 * pct, а не 0.01 * pct). */
        throttle = mt_clampf(
            throttle + fc_parity_throttle_boost_factor(p->throttle_boost_pct) * hpf, 0.0f, 1.0f);
    }
    float scaled[3];
    scaled[0] = mt_clampf(c->pid_sum[0], -p->pid_sum_limit, p->pid_sum_limit) / 1000.0f;
    scaled[1] = mt_clampf(c->pid_sum[1], -p->pid_sum_limit, p->pid_sum_limit) / 1000.0f;
    scaled[2] = -mt_clampf(c->pid_sum[2], -p->pid_sum_limit_yaw, p->pid_sum_limit_yaw) / 1000.0f;
    static const float rows[3][4] = {
        {-1.0f, 1.0f, 1.0f, -1.0f}, /* roll, моторы FR,RL,FL,RR */
        {-1.0f, 1.0f, -1.0f, 1.0f}, /* pitch (BF +pitch = нос вниз) */
        {1.0f, 1.0f, -1.0f, -1.0f}  /* yaw (знак уже в scaled[2]) */
    };
    float mix[4];
    float mx = 0.0f, mn = 0.0f;
    for (int i = 0; i < 4; i++) {
        float v = scaled[0] * rows[0][i] + scaled[1] * rows[1][i] + scaled[2] * rows[2][i];
        mix[i] = v;
        if (v > mx)
            mx = v;
        if (v < mn)
            mn = v;
    }
    float range = mx - mn;
    c->motor_mix_range = range;
    float factor = 1.0f;
    if (fc_flag_on(p->airmode_off_mix_scaling, 1) && throttle < 0.5f)
        factor = 0.5f + throttle;
    if (range > 1.0f)
        factor /= range;
    for (int i = 0; i < 4; i++)
        mix[i] *= factor;
    float nmin = mn * factor;
    float nmax = mx * factor;
    throttle = mt_clampf(throttle, -nmin, 1.0f - nmax);
    c->throttle = throttle;
    for (int i = 0; i < 4; i++) {
        float v = p->motor_idle + p->motor_range * (throttle + mix[i]);
        motor_cmd[i] = mt_clampf(v, p->motor_idle, p->motor_idle + p->motor_range);
    }
    if (pid_sum) {
        for (int i = 0; i < 3; i++)
            pid_sum[i] = c->pid_sum[i];
    }
    if (setpoint_rate) {
        for (int i = 0; i < 3; i++)
            setpoint_rate[i] = c->setpoint_rate[i];
    }
}

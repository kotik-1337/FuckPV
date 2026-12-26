/* test_fc_parity.c — T-130/ADR-040: чистые функции приватного профиля BF 4.5.1.
 *
 * Проверяются дефолты, нормализация нулевых полей, валидация (границы и
 * конечность), формулы рейтов ACTUAL и динамического LPF, а также один
 * детерминированный шаг контроллера (моторный выход в [idle, 1]).
 */
#include "fc_parity.h"
#include "bf_host/fc_parity_bf_defaults.h"

#include <stdio.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s\n", msg);                                                             \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

static void test_defaults(void) {
    fc_parity_profile p = fc_parity_default();
    CHECK(p.struct_size == (uint32_t)sizeof(p), "default struct_size");
    CHECK(p.version == FC_PARITY_PROFILE_VERSION, "default version");
    CHECK(p.rates_type == 0u, "rates ACTUAL");
    CHECK(p.rc_rate[0] == 7.0f && p.rate[0] == 67.0f, "rate defaults");
    CHECK(p.rate_limit[0] == 1998.0f && p.rate_limit[1] == 1998.0f && p.rate_limit[2] == 1998.0f,
          "rate_limit defaults 1998 (BF CLI/PG cap, T-189)");
    /* BF 4.5.1 pid.h: ROLL 45/80/40/120, PITCH 47/84/46/125, YAW 45/80/0/120.
     * T-146 (ADR-040): yaw I = 20 (вместо BF-дефолта 80) — при исправленном
     * демпфировании yaw 2 1/с обеспечивает устойчивое слежение до 670 dps. */
    CHECK(p.pid_p[0] == 45.0f && p.pid_p[1] == 47.0f && p.pid_p[2] == 45.0f,
          "pid P defaults all axes");
    CHECK(p.pid_i[0] == 80.0f && p.pid_i[1] == 84.0f && p.pid_i[2] == 20.0f,
          "pid I defaults all axes (pitch 84, yaw 20 T-146)");
    CHECK(p.pid_d[0] == 40.0f && p.pid_d[1] == 46.0f && p.pid_d[2] == 0.0f,
          "pid D defaults all axes");
    CHECK(p.pid_ff[0] == 120.0f && p.pid_ff[1] == 125.0f && p.pid_ff[2] == 120.0f,
          "pid FF defaults all axes");
    CHECK(p.d_min[0] == 30.0f && p.d_min[1] == 34.0f && p.d_min[2] == 0.0f,
          "D_MIN defaults all axes");
    CHECK(p.gyro_lpf_min_hz == 250.0f && p.gyro_lpf_max_hz == 500.0f, "gyro dyn LPF");
    CHECK(p.dterm_lpf_min_hz == 75.0f && p.dterm_lpf2_hz == 150.0f, "dterm LPF");
    CHECK(p.pid_sum_limit == 500.0f && p.pid_sum_limit_yaw == 400.0f, "pidSum limits");
    CHECK(p.iterm_limit == 400.0f && p.iterm_windup_pct == 85.0f, "iterm limits");
    CHECK(p.mincheck_us == 1050.0f && p.minthrottle_us == 1070.0f, "throttle endpoints");
    CHECK(p.rc_center_us == 1500.0f && p.rc_deadband_us == 2.0f, "RC center/deadband");
    CHECK(p.rx_rate_hz == 250u, "default RX rate");
}

static void test_normalize_and_validate(void) {
    char err[128] = {0};
    fc_parity_profile p = fc_parity_default();
    CHECK(fc_parity_validate(&p, err, sizeof(err)) == 0, "default profile valid");
    CHECK(err[0] == '\0', "valid profile leaves no error text");

    fc_parity_profile zero;
    memset(&zero, 0, sizeof(zero));
    fc_parity_profile n;
    CHECK(fc_parity_normalize(&zero, &n) == 0, "zero profile normalises");
    CHECK(fc_parity_validate(&n, err, sizeof(err)) == 0, "normalised profile valid");
    CHECK(n.gyro_lpf_max_hz == p.gyro_lpf_max_hz, "zero gyro cutoff -> default");
    CHECK(n.pid_p[0] == p.pid_p[0], "zero PID -> default");
    CHECK(n.rc_rate[0] == p.rc_rate[0], "zero rate -> default");
    CHECK(n.rates_type == 0u && n.version == FC_PARITY_PROFILE_VERSION, "zero enums");

    fc_parity_profile bad = p;
    bad.struct_size = (uint32_t)sizeof(bad) - 4u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1 && err[0] != '\0',
          "struct_size mismatch rejected");
    bad = p;
    bad.version = FC_PARITY_PROFILE_VERSION + 1u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "version mismatch rejected");
    bad = p;
    bad.gyro_lpf_min_hz = MT_NAN;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "NaN cutoff rejected");
    bad = p;
    bad.gyro_lpf_min_hz = -1.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "negative cutoff rejected");
    bad = p;
    bad.gyro_lpf_max_hz = 0.0f;
    CHECK(fc_parity_normalize(&bad, &n) == 0 && n.gyro_lpf_max_hz == p.gyro_lpf_max_hz,
          "zero field -> default before validation");
    bad = p;
    bad.rate_limit[0] = MT_INF;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "Inf rate limit rejected");
    bad = p;
    bad.minthrottle_us = 3000.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "throttle order rejected");
    bad = p;
    bad.motor_idle = 0.9f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "motor idle+range rejected");
    bad = p;
    bad.rx_rate_hz = 1u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "RX rate rejected");
    /* T-189: границы приведены к BF (rate_limit 200..1998, TPA 0..100,
     * rc_smoothing cutoff 0..200, enum iterm_relax 0..4). */
    bad = p;
    bad.rate_limit[0] = 1999.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 rate_limit >1998 rejected");
    bad = p;
    bad.rate_limit[0] = 199.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 rate_limit <200 rejected");
    bad = p;
    bad.rate_limit[0] = 200.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == 0, "T-189 rate_limit min 200 accepted");
    bad = p;
    bad.tpa_rate_pct = 100.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == 0, "T-189 TPA rate max 100 accepted");
    bad = p;
    bad.tpa_rate_pct = 101.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 TPA rate >100 rejected");
    bad = p;
    bad.tpa_low_rate_pct = 101.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 TPA low rate >100 rejected");
    bad = p;
    bad.rc_smoothing_setpoint_cutoff_hz = 200.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == 0,
          "T-189 rc_smoothing cutoff max 200 accepted");
    bad = p;
    bad.rc_smoothing_setpoint_cutoff_hz = 201.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1,
          "T-189 rc_smoothing setpoint cutoff >200 rejected");
    bad = p;
    bad.rc_smoothing_throttle_cutoff_hz = -1.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1,
          "T-189 rc_smoothing throttle cutoff <0 rejected");
    bad = p;
    bad.rc_smoothing_feedforward_cutoff_hz = 201.0f;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1,
          "T-189 rc_smoothing feedforward cutoff >200 rejected");
    bad = p;
    bad.iterm_relax = 4u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == 0, "T-189 iterm_relax RPY_INC valid");
    bad = p;
    bad.iterm_relax = 5u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 iterm_relax >4 rejected");
    bad = p;
    bad.iterm_relax_type = 2u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 iterm_relax_type >1 rejected");
    bad = p;
    bad.tpa_mode = 2u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 tpa_mode >1 rejected");
    bad = p;
    bad.tpa_low_always = 2u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 tpa_low_always >1 rejected");
    bad = p;
    bad.throttle_boost = 3u;
    CHECK(fc_parity_validate(&bad, err, sizeof(err)) == -1, "T-189 flag >2 rejected");
    CHECK(fc_parity_validate(NULL, err, sizeof(err)) == -1, "NULL profile rejected");
    CHECK(fc_parity_normalize(NULL, &n) == -1, "NULL source rejected");

    fc_parity_profile custom = p;
    custom.pid_p[0] = 60.0f;
    custom.rc_deadband_us = 5.0f;
    CHECK(fc_parity_normalize(&custom, &n) == 0, "custom profile normalises");
    CHECK(n.pid_p[0] == 60.0f && n.rc_deadband_us == 5.0f, "custom fields preserved");
}

/* T-188: полная матрица дефолтов профиля паритета (CR↔BF).
 * Значения сверяются с fc_parity_default() и bf_host_parity_default();
 * расхождения с BF CLI/производительностью фиксируются диагностикой. */
static void test_default_matrix(void) {
    fc_parity_profile p = fc_parity_default();
    CHECK(p.struct_size == (uint32_t)sizeof(p), "matrix: struct_size");
    CHECK(p.version == FC_PARITY_PROFILE_VERSION, "matrix: version v1");
    CHECK(p.rates_type == 0u, "matrix: rates ACTUAL");
    for (int i = 0; i < 3; i++) {
        CHECK(p.rc_rate[i] == 7.0f, "matrix: rc_rate 7");
        CHECK(p.rate[i] == 67.0f, "matrix: rate 67");
        CHECK(p.expo[i] == 0.0f, "matrix: expo 0");
        CHECK(p.rate_limit[i] == 1998.0f, "matrix: profile rate_limit 1998 (T-189)");
        CHECK(p.rc_trim_us[i] == 0.0f, "matrix: rc_trim 0");
    }
    CHECK(p.pid_p[0] == 45.0f && p.pid_p[1] == 47.0f && p.pid_p[2] == 45.0f,
          "matrix: PID P 45/47/45");
    CHECK(p.pid_i[0] == 80.0f && p.pid_i[1] == 84.0f && p.pid_i[2] == 20.0f,
          "matrix: PID I 80/84/20 (yaw 20 T-146)");
    CHECK(p.pid_d[0] == 40.0f && p.pid_d[1] == 46.0f && p.pid_d[2] == 0.0f,
          "matrix: PID D 40/46/0");
    CHECK(p.pid_ff[0] == 120.0f && p.pid_ff[1] == 125.0f && p.pid_ff[2] == 120.0f,
          "matrix: PID FF 120/125/120");
    CHECK(p.d_min[0] == 30.0f && p.d_min[1] == 34.0f && p.d_min[2] == 0.0f,
          "matrix: D_MIN 30/34/0");
    CHECK(p.iterm_relax == 1u, "matrix: iterm_relax RP");
    CHECK(p.iterm_relax_type == 0u, "matrix: iterm_relax_type SETPOINT (ADR encoding)");
    CHECK(p.iterm_relax_cutoff_hz == 15.0f, "matrix: iterm_relax_cutoff 15 Hz");
    CHECK(p.tpa_mode == 0u, "matrix: tpa_mode D (ADR encoding)");
    CHECK(p.tpa_rate_pct == 65.0f && p.tpa_breakpoint_us == 1350.0f,
          "matrix: TPA 65% @1350");
    CHECK(p.tpa_low_rate_pct == 20.0f && p.tpa_low_breakpoint_us == 1050.0f &&
              p.tpa_low_always == 0u,
          "matrix: TPA low 20% @1050, fade");
    CHECK(p.anti_gravity == FC_PARITY_FLAG_DEFAULT, "matrix: anti-gravity default on");
    CHECK(p.anti_gravity_gain == 80.0f && p.anti_gravity_cutoff_hz == 5.0f &&
              p.anti_gravity_p_gain == 100.0f,
          "matrix: anti-gravity 80/5/100");
    CHECK(p.airmode_off_mix_scaling == FC_PARITY_FLAG_DEFAULT,
          "matrix: airmode-off mix scaling default on");
    CHECK(p.gyro_lpf_min_hz == 250.0f && p.gyro_lpf_max_hz == 500.0f &&
              p.gyro_lpf_expo == 5.0f && p.gyro_lpf2_hz == 500.0f,
          "matrix: gyro LPF 250/500/5 + LPF2 500");
    CHECK(p.dterm_lpf_min_hz == 75.0f && p.dterm_lpf_max_hz == 150.0f &&
              p.dterm_lpf_expo == 5.0f && p.dterm_lpf2_hz == 150.0f,
          "matrix: dterm LPF 75/150/5 + LPF2 150");
    CHECK(p.d_min_gain == 37.0f && p.d_min_advance == 20.0f, "matrix: D_MIN gain/advance");
    CHECK(p.dyn_lpf == FC_PARITY_FLAG_DEFAULT && p.use_d_min == FC_PARITY_FLAG_DEFAULT,
          "matrix: dyn_lpf/use_d_min default on");
    CHECK(p.rc_smoothing_mode == FC_PARITY_FLAG_DEFAULT,
          "matrix: rc_smoothing default on");
    CHECK(p.rc_smoothing_auto_factor == 30.0f, "matrix: rc_smoothing auto 30");
    CHECK(p.rc_smoothing_setpoint_cutoff_hz == 0.0f &&
              p.rc_smoothing_throttle_cutoff_hz == 0.0f &&
              p.rc_smoothing_feedforward_cutoff_hz == 0.0f,
          "matrix: rc_smoothing cutoffs auto 0");
    CHECK(p.feedforward_smooth_pct == 25.0f && p.feedforward_jitter == 7.0f &&
              p.feedforward_boost == 15.0f && p.feedforward_max_rate_pct == 90.0f,
          "matrix: feedforward 25/7/15/90");
    CHECK(p.yaw_lpf_hz == 100.0f, "matrix: yaw LPF 100");
    CHECK(p.pid_sum_limit == 500.0f && p.pid_sum_limit_yaw == 400.0f,
          "matrix: pidSum limits 500/400");
    CHECK(p.iterm_limit == 400.0f && p.iterm_windup_pct == 85.0f,
          "matrix: iterm limit/windup 400/85");
    CHECK(p.throttle_boost == FC_PARITY_FLAG_DEFAULT && p.throttle_boost_pct == 5.0f &&
              p.throttle_boost_cutoff_hz == 15.0f,
          "matrix: throttle boost default/5/15");
    CHECK(p.mincheck_us == 1050.0f && p.minthrottle_us == 1070.0f &&
              p.maxthrottle_us == 2000.0f && p.mincommand_us == 1000.0f,
          "matrix: throttle endpoints 1050/1070/2000/1000");
    CHECK(p.motor_idle == 0.070f && p.motor_range == 0.930f,
          "matrix: motor idle/range 0.070/0.930");
    CHECK(p.sag_compensation == 0.0f, "matrix: sag compensation 0");
    CHECK(p.rc_center_us == 1500.0f && p.rc_deadband_us == 2.0f,
          "matrix: RC center/deadband 1500/2");
    CHECK(p.rx_rate_hz == 250u, "matrix: RX rate 250 Hz");

    /* Критический инвариант: плоская копия для Betaflight host-HAL
     * (fc_parity_bf_defaults.h) не должна расходиться с fc_parity_default(). */
    bf_host_parity_cfg b = bf_host_parity_default();
    CHECK(b.struct_size == (uint32_t)sizeof(b), "sync: BF defaults struct_size");
    CHECK(b.version == FC_PARITY_PROFILE_VERSION, "sync: BF defaults version");
#define SYNC_SCALAR(field) CHECK(p.field == b.field, "sync: " #field)
#define SYNC_FLAG(field) CHECK(p.field == b.field, "sync flag: " #field)
    SYNC_FLAG(rates_type);
    for (int i = 0; i < 3; i++) {
        CHECK(p.rc_rate[i] == b.rc_rate[i], "sync rc_rate");
        CHECK(p.rate[i] == b.rate[i], "sync rate");
        CHECK(p.expo[i] == b.expo[i], "sync expo");
        CHECK(p.rate_limit[i] == b.rate_limit[i], "sync rate_limit");
        CHECK(p.pid_p[i] == b.pid_p[i], "sync pid_p");
        CHECK(p.pid_i[i] == b.pid_i[i], "sync pid_i");
        CHECK(p.pid_d[i] == b.pid_d[i], "sync pid_d");
        CHECK(p.pid_ff[i] == b.pid_ff[i], "sync pid_ff");
        CHECK(p.d_min[i] == b.d_min[i], "sync d_min");
        CHECK(p.rc_trim_us[i] == b.rc_trim_us[i], "sync rc_trim");
    }
    SYNC_FLAG(iterm_relax);
    SYNC_FLAG(iterm_relax_type);
    SYNC_SCALAR(iterm_relax_cutoff_hz);
    SYNC_FLAG(tpa_mode);
    SYNC_SCALAR(tpa_rate_pct);
    SYNC_SCALAR(tpa_breakpoint_us);
    SYNC_SCALAR(tpa_low_rate_pct);
    SYNC_SCALAR(tpa_low_breakpoint_us);
    SYNC_FLAG(tpa_low_always);
    SYNC_FLAG(anti_gravity);
    SYNC_SCALAR(anti_gravity_gain);
    SYNC_SCALAR(anti_gravity_cutoff_hz);
    SYNC_SCALAR(anti_gravity_p_gain);
    SYNC_FLAG(airmode_off_mix_scaling);
    SYNC_SCALAR(gyro_lpf_min_hz);
    SYNC_SCALAR(gyro_lpf_max_hz);
    SYNC_SCALAR(gyro_lpf_expo);
    SYNC_SCALAR(gyro_lpf2_hz);
    SYNC_SCALAR(dterm_lpf_min_hz);
    SYNC_SCALAR(dterm_lpf_max_hz);
    SYNC_SCALAR(dterm_lpf_expo);
    SYNC_SCALAR(dterm_lpf2_hz);
    SYNC_SCALAR(d_min_gain);
    SYNC_SCALAR(d_min_advance);
    SYNC_FLAG(dyn_lpf);
    SYNC_FLAG(use_d_min);
    SYNC_FLAG(rc_smoothing_mode);
    SYNC_SCALAR(rc_smoothing_auto_factor);
    SYNC_SCALAR(rc_smoothing_setpoint_cutoff_hz);
    SYNC_SCALAR(rc_smoothing_throttle_cutoff_hz);
    SYNC_SCALAR(rc_smoothing_feedforward_cutoff_hz);
    SYNC_SCALAR(feedforward_smooth_pct);
    SYNC_SCALAR(feedforward_jitter);
    SYNC_SCALAR(feedforward_boost);
    SYNC_SCALAR(feedforward_max_rate_pct);
    SYNC_SCALAR(yaw_lpf_hz);
    SYNC_SCALAR(pid_sum_limit);
    SYNC_SCALAR(pid_sum_limit_yaw);
    SYNC_SCALAR(iterm_limit);
    SYNC_SCALAR(iterm_windup_pct);
    SYNC_FLAG(throttle_boost);
    SYNC_SCALAR(throttle_boost_pct);
    SYNC_SCALAR(throttle_boost_cutoff_hz);
    SYNC_SCALAR(mincheck_us);
    SYNC_SCALAR(minthrottle_us);
    SYNC_SCALAR(maxthrottle_us);
    SYNC_SCALAR(mincommand_us);
    SYNC_SCALAR(motor_idle);
    SYNC_SCALAR(motor_range);
    SYNC_SCALAR(sag_compensation);
    SYNC_SCALAR(rc_center_us);
    SYNC_SCALAR(rc_deadband_us);
    SYNC_SCALAR(rx_rate_hz);
#undef SYNC_SCALAR
#undef SYNC_FLAG
}

/* T-189: исправления профиля управления — точный BF-коэффициент throttle
 * boost, rate_limit 1998, без потерь enum iterm_relax (RPY_INC=4), границы
 * TPA/RC smoothing как в BF. Остаточные расхождения T-190 остаются
 * зафиксированными диагностикой (не маскируются). */
static void test_t189_control_profile_fixes(void) {
    fc_parity_profile p = fc_parity_default();

    /* P0 throttle boost: BF pid_init.c:317 / mixer.c:663 -> 0.1 * pct. */
    CHECK(fc_parity_throttle_boost_factor(0.0f) == 0.0f, "T-189 boost factor pct=0 -> 0");
    CHECK(fc_parity_throttle_boost_factor(5.0f) == 0.5f, "T-189 boost factor pct=5 -> 0.5");
    CHECK(fc_parity_throttle_boost_factor(100.0f) == 10.0f, "T-189 boost factor pct=100 -> 10");
    CHECK(fc_parity_throttle_boost_factor(5.0f) != 0.05f,
          "T-189 boost factor is not old 0.01*pct (0.05)");
    CHECK(p.throttle_boost_pct == 5.0f && p.throttle_boost_cutoff_hz == 15.0f &&
              p.throttle_boost == FC_PARITY_FLAG_DEFAULT,
          "T-189 default boost params 5 % / 15 Hz");
    {
        bf_host_parity_cfg b = bf_host_parity_default();
        CHECK(fc_parity_throttle_boost_factor(b.throttle_boost_pct) ==
                  fc_parity_throttle_boost_factor(p.throttle_boost_pct),
              "T-189 CR<->BF default boost pct identical");
        CHECK(b.rate_limit[0] == 1998.0f && b.rate_limit[1] == 1998.0f &&
                  b.rate_limit[2] == 1998.0f,
              "T-189 BF defaults rate_limit 1998");
    }

    /* P1 rate_limit: профиль и CR-кламп = BF cap 1998. */
    CHECK(p.rate_limit[0] == 1998.0f && p.rate_limit[1] == 1998.0f && p.rate_limit[2] == 1998.0f,
          "T-189 CR profile rate_limit 1998");
    fc_parity_profile fast = p;
    fast.rc_rate[0] = 100.0f;
    fast.rate[0] = 300.0f;
    CHECK(fc_parity_max_rate_dps(0, &fast) == 1998.0f,
          "T-189 CR max rate clamped to profile/BF 1998");
    CHECK(fc_parity_max_rate_dps(0, &p) == fc_parity_rates_actual_dps(0, 1.0f, &p),
          "T-189 default 670 dps below rate_limit unchanged");

    /* P2 enum iterm_relax: ADR 4 = RPY_INC не теряется, валидируется. */
    char err[128] = {0};
    fc_parity_profile rpy_inc = p;
    rpy_inc.iterm_relax = 4u;
    CHECK(fc_parity_validate(&rpy_inc, err, sizeof(err)) == 0, "T-189 iterm_relax RPY_INC=4 valid");
    fc_parity_profile n;
    CHECK(fc_parity_normalize(&rpy_inc, &n) == 0 && n.iterm_relax == 4u,
          "T-189 iterm_relax RPY_INC=4 preserved by normalize");
    fc_parity_profile rp_inc = p;
    rp_inc.iterm_relax = 2u;
    CHECK(fc_parity_normalize(&rp_inc, &n) == 0 && n.iterm_relax == 2u,
          "T-189 iterm_relax RP_INC=2 preserved by normalize");

    /* Подтверждение ложных подозрений T-188: маппинг enum не сломан. */
    CHECK(p.iterm_relax == 1u, "T-189 iterm_relax default RP");
    CHECK(p.iterm_relax_type == 0u, "T-189 iterm_relax_type default SETPOINT (ADR 0)");
    CHECK(p.tpa_mode == 0u, "T-189 tpa_mode default D (ADR 0)");

    printf("DIAG T-189 fixed: throttle_boost factor=0.1*pct (5 -> 0.5); rate_limit=1998; "
           "iterm_relax RPY_INC roundtrip; tpa/rc_smoothing ranges BF-aligned\n");
    printf("DIAG T-190 fixed: GYRO_OVERFLOW/0x95 latch 0.98*FSR/0.925*FSR 50ms (CR+BF), "
           "dshot/motor_rpm contract, RC trim AETR/deadband/CRSF, "
           "mixer LEGACY/QUADX + airmode-off scaling apply/readback\n");
}

/* T-188/T-190: остаточные расхождения вне T-189 фиксируются явно,
 * без маскирования. */
static void test_known_parity_diagnostics(void) {
    fc_parity_profile p = fc_parity_default();
    printf("DIAG T-190 gyro_overflow: CR and BF share latch 0.98*FSR trigger / "
           "0.925*FSR 50ms reset; FC_STATUS_GYRO_OVERFLOW bit 7\n");
    printf("DIAG T-190 dshot/rpm: motor_cmd tolerance <=1 us PWM quantization (BF int16), "
           "dshot=round(cmd*2047), motor_rpm=0 telemetry off / eRPM/pole_pairs on\n");
    printf("DIAG T-190 remaining for T-191: per-class PID/rates/tune (cfg.tune), "
           "custom feedforward_transition/averaging not in profile v1\n");
    CHECK(p.throttle_boost_pct == 5.0f, "diag: profile throttle_boost_pct documented as 5");
    CHECK(p.iterm_relax == 1u && p.iterm_relax_type == 0u && p.tpa_mode == 0u,
          "diag: documented iterm_relax/tpa ADR values");
}

static void test_formulas(void) {
    const fc_parity_profile p = fc_parity_default();
    float r1 = fc_parity_rates_actual_dps(0, 1.0f, &p);
    float r04 = fc_parity_rates_actual_dps(0, 0.4f, &p);
    CHECK(r1 > 669.9f && r1 < 670.1f, "ACTUAL full stick = 670 dps");
    CHECK(r04 > 123.9f && r04 < 124.1f, "ACTUAL 0.4 stick = 124 dps");
    /* T-146: рейты yaw не изменены — полный стик 670 dps (11.694 рад/с). */
    float ryaw = fc_parity_rates_actual_dps(2, 1.0f, &p);
    CHECK(ryaw > 669.9f && ryaw < 670.1f, "ACTUAL yaw full stick = 670 dps");
    CHECK(fc_parity_rates_actual_dps(0, -1.0f, &p) == -r1, "rates symmetric");
    CHECK(fc_parity_max_rate_dps(0, &p) == r1, "max rate = full stick");
    CHECK(fc_parity_dyn_lpf_cutoff(0.0f, 250.0f, 500.0f, 5.0f) == 250.0f,
          "dyn LPF at zero throttle");
    float mid = fc_parity_dyn_lpf_cutoff(0.5f, 250.0f, 500.0f, 5.0f);
    CHECK(mid > 250.0f && mid < 500.0f, "dyn LPF mid throttle");

    fc_parity_pt1 f1;
    fc_parity_pt1_init(&f1, 100.0f, 1.0f / 8000.0f);
    CHECK(f1.gain > 0.0f && f1.gain < 1.0f, "PT1 gain in (0,1)");
    float y = fc_parity_pt1_apply(&f1, 10.0f);
    CHECK(y > 0.0f && y < 10.0f, "PT1 approaches input");
    fc_parity_pt2 f2;
    fc_parity_pt2_init(&f2, 100.0f, 1.0f / 8000.0f);
    CHECK(fc_parity_pt2_apply(&f2, 10.0f) > 0.0f, "PT2 finite");
    fc_parity_pt3 f3;
    fc_parity_pt3_init(&f3, 100.0f, 1.0f / 8000.0f);
    fc_parity_pt3_seed(&f3, 7.0f);
    CHECK(fc_parity_pt3_apply(&f3, 7.0f) == 7.0f, "PT3 seed returns input");
    float thr = fc_parity_throttle_norm(1253u, &p);
    CHECK(thr > 0.26f && thr < 0.28f, "hover throttle in expected range");
}

static void test_ctrl_step(void) {
    fc_parity_profile p = fc_parity_default();
    fc_parity_ctrl c;
    fc_parity_ctrl_init(&c, &p, 1.0f / 8000.0f);
    uint16_t rc[16];
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1253u;
    rc[4] = 2000u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];
    for (uint32_t t = 0; t < 16000u; t++) {
        if (t == 8000u)
            rc[0] = 1700u;
        fc_parity_ctrl_step(&c, &p, rc, (t % 32u) == 0u, gyro, t / 8u, 1.0f / 8000.0f, cmd, sum,
                            sp, 0u);
        for (int i = 0; i < 4; i++) {
            CHECK(mt_is_finite(cmd[i]), "motor command finite");
            CHECK(cmd[i] >= p.motor_idle && cmd[i] <= 1.0f, "motor command bounded");
        }
        if (t == 15999u) {
            CHECK(c.filter_initialized && c.smoothing_seeded, "RC smoothing activated and seeded");
            CHECK(c.pid_sum[0] > 0.0f, "positive roll stick -> positive roll PID");
        }
    }
}

/* T-190: RC trim/deadband (AETR, yaw trim[2]), manual RC cutoffs, mixer
 * airmode-off scaling, and GYRO_OVERFLOW PID-zero semantics. */
static void test_t190_rc_trim_deadband(void) {
    fc_parity_profile p = fc_parity_default();
    fc_parity_ctrl c;
    uint16_t rc[16];
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1253u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];

    /* Deadband boundaries: +/-2 us -> zero, +/-3 us -> nonzero. */
    fc_parity_ctrl_init(&c, &p, 1.0f / 8000.0f);
    rc[0] = 1502u;
    rc[1] = 1498u;
    rc[3] = 1502u;
    fc_parity_ctrl_step(&c, &p, rc, 1u, gyro, 0u, 1.0f / 8000.0f, cmd, sum, sp, 0u);
    CHECK(c.rc_command[0] == 0.0f && c.rc_command[1] == 0.0f && c.rc_command[2] == 0.0f,
          "T-190 deadband +/-2us -> zero rc_command");
    rc[0] = 1503u;
    rc[1] = 1497u;
    rc[3] = 1503u;
    fc_parity_ctrl_step(&c, &p, rc, 1u, gyro, 0u, 1.0f / 8000.0f, cmd, sum, sp, 0u);
    CHECK(c.rc_command[0] == 3.0f && c.rc_command[1] == -3.0f && c.rc_command[2] == -3.0f,
          "T-190 deadband +/-3us -> nonzero (yaw sign inverted)");

    /* Nonzero trim: roll +20, pitch -20, yaw (AETR ch3) +15 -> trim[2].
     * Throttle trim is not applied (rc[2] stays throttle). */
    fc_parity_profile t = fc_parity_default();
    t.rc_trim_us[0] = 20.0f;
    t.rc_trim_us[1] = -20.0f;
    t.rc_trim_us[2] = 15.0f;
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1253u;
    fc_parity_ctrl_init(&c, &t, 1.0f / 8000.0f);
    fc_parity_ctrl_step(&c, &t, rc, 1u, gyro, 0u, 1.0f / 8000.0f, cmd, sum, sp, 0u);
    CHECK(c.rc_command[0] == 20.0f && c.rc_command[1] == -20.0f && c.rc_command[2] == -15.0f,
          "T-190 nonzero trim applied per BF axis (roll/pitch/yaw)");
    CHECK(c.rc_command[3] > 1100.0f,
          "T-190 throttle channel unaffected by stick trim");

    /* Trim enters deadband: +2 us after trim snaps to center. */
    t.rc_trim_us[0] = 2.0f;
    t.rc_trim_us[1] = 0.0f;
    t.rc_trim_us[2] = 0.0f;
    rc[0] = 1500u;
    fc_parity_ctrl_init(&c, &t, 1.0f / 8000.0f);
    fc_parity_ctrl_step(&c, &t, rc, 1u, gyro, 0u, 1.0f / 8000.0f, cmd, sum, sp, 0u);
    CHECK(c.rc_command[0] == 0.0f, "T-190 trim+2us stays inside deadband");
}

static void test_t190_manual_rc_cutoffs(void) {
    fc_parity_profile p = fc_parity_default();
    p.rc_smoothing_setpoint_cutoff_hz = 40.0f;
    p.rc_smoothing_throttle_cutoff_hz = 50.0f;
    p.rc_smoothing_feedforward_cutoff_hz = 60.0f;
    fc_parity_ctrl c;
    fc_parity_ctrl_init(&c, &p, 1.0f / 8000.0f);
    uint16_t rc[16];
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1253u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];
    for (uint32_t tk = 0; tk < 20000u; tk++) {
        fc_parity_ctrl_step(&c, &p, rc, (tk % 32u) == 0u, gyro, tk / 8u, 1.0f / 8000.0f, cmd,
                            sum, sp, 0u);
    }
    CHECK(c.filter_initialized && c.smoothing_seeded, "T-190 smoothing initialized/seeded");
    CHECK(c.sm_cutoff_sp == 40.0f && c.sm_cutoff_thr == 50.0f && c.sm_cutoff_ff == 60.0f,
          "T-190 manual RC smoothing cutoffs applied (40/50/60)");
}

static void run_low_throttle_mix(const fc_parity_profile *p, float *spread_out) {
    fc_parity_ctrl c;
    fc_parity_ctrl_init(&c, p, 1.0f / 8000.0f);
    uint16_t rc[16];
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1000u; /* low throttle: airmode-off factor 0.5 */
    rc[0] = 1600u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];
    for (uint32_t tk = 0; tk < 12000u; tk++) {
        fc_parity_ctrl_step(&c, p, rc, (tk % 32u) == 0u, gyro, tk / 8u, 1.0f / 8000.0f, cmd, sum,
                            sp, 0u);
    }
    float mx = cmd[0], mn = cmd[0];
    for (int i = 1; i < 4; i++) {
        if (cmd[i] > mx) mx = cmd[i];
        if (cmd[i] < mn) mn = cmd[i];
    }
    *spread_out = mx - mn;
}

static void test_t190_mixer_airmode_off(void) {
    fc_parity_profile on = fc_parity_default();
    on.airmode_off_mix_scaling = FC_PARITY_FLAG_ON;
    fc_parity_profile off = fc_parity_default();
    off.airmode_off_mix_scaling = FC_PARITY_FLAG_OFF;
    float s_on = 0.0f, s_off = 0.0f;
    run_low_throttle_mix(&on, &s_on);
    run_low_throttle_mix(&off, &s_off);
    printf("T-190 airmode-off low-throttle spread on=%.5f off=%.5f ratio=%.2f\n", s_on, s_off,
           s_on > 0.0f ? s_off / s_on : 0.0f);
    CHECK(s_off > 0.002f && s_on > 0.0f, "T-190 low-throttle stick produces mix");
    CHECK(s_off / s_on > 1.7f && s_off / s_on < 2.3f,
          "T-190 airmode-off scaling ~0.5 at zero throttle");
}

static void test_t190_overflow_pid_zero(void) {
    fc_parity_profile p = fc_parity_default();
    fc_parity_ctrl c;
    fc_parity_ctrl_init(&c, &p, 1.0f / 8000.0f);
    uint16_t rc[16];
    for (int i = 0; i < 16; i++)
        rc[i] = 1500u;
    rc[2] = 1253u;
    rc[0] = 1600u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];
    fc_parity_ctrl_step(&c, &p, rc, 1u, gyro, 0u, 1.0f / 8000.0f, cmd, sum, sp, 1u);
    CHECK(sum[0] == 0.0f && sum[1] == 0.0f && sum[2] == 0.0f,
          "T-190 gyro overflow zeroes PID sums");
    CHECK(c.i_term[0] == 0.0f && c.i_term[1] == 0.0f && c.i_term[2] == 0.0f,
          "T-190 gyro overflow resets I terms");
    float mx = cmd[0], mn = cmd[0];
    for (int i = 1; i < 4; i++) {
        if (cmd[i] > mx) mx = cmd[i];
        if (cmd[i] < mn) mn = cmd[i];
    }
    CHECK(mx - mn < 1.0e-6f, "T-190 gyro overflow -> motors equal throttle map");
}

int main(void) {
    test_defaults();
    test_default_matrix();
    test_t189_control_profile_fixes();
    test_known_parity_diagnostics();
    test_normalize_and_validate();
    test_formulas();
    test_ctrl_step();
    test_t190_rc_trim_deadband();
    test_t190_manual_rc_cutoffs();
    test_t190_mixer_airmode_off();
    test_t190_overflow_pid_zero();
    printf("== fc_parity checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0)
        printf("ALL TESTS PASSED\n");
    return fails == 0 ? 0 : 1;
}

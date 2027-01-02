/* test_fc_parity.c — T-130/ADR-040: чистые функции приватного профиля BF 4.5.1.
 *
 * Проверяются дефолты, нормализация нулевых полей, валидация (границы и
 * конечность), формулы рейтов ACTUAL и динамического LPF, а также один
 * детерминированный шаг контроллера (моторный выход в [idle, 1]).
 */
#include "fc_parity.h"
#include "fc_parity_tune.h"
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
    CHECK(p.pid_p[0] == 36.0f && p.pid_p[1] == 38.0f && p.pid_p[2] == 58.0f,
          "pid P defaults all axes (T-212 round4 5in)");
    CHECK(p.pid_i[0] == 56.0f && p.pid_i[1] == 60.0f && p.pid_i[2] == 16.0f,
          "pid I defaults all axes (T-008 5F i_down15: 56/60/16, yaw I retained)");
    CHECK(p.pid_d[0] == 50.0f && p.pid_d[1] == 56.0f && p.pid_d[2] == 54.0f,
          "pid D defaults all axes (T-212 round4 5in)");
    CHECK(p.pid_ff[0] == 104.0f && p.pid_ff[1] == 108.0f && p.pid_ff[2] == 120.0f,
          "pid FF defaults all axes (T-212 round4 5in)");
    CHECK(p.d_min[0] == 42.0f && p.d_min[1] == 46.0f && p.d_min[2] == 0.0f,
          "D_MIN defaults all axes (T-212 round4 5in)");
    CHECK(p.gyro_lpf_min_hz == 250.0f && p.gyro_lpf_max_hz == 500.0f, "gyro dyn LPF");
    CHECK(p.dterm_lpf_min_hz == 75.0f && p.dterm_lpf2_hz == 150.0f, "dterm LPF");
    CHECK(p.pid_sum_limit == 500.0f && p.pid_sum_limit_yaw == 450.0f,
          "pidSum limits (yaw 450 T-212 round2)");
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
        if (i < 2)
            CHECK(p.rate[i] == 67.0f, "matrix: rate 67");
        else
            CHECK(p.rate[i] == 70.0f, "matrix: yaw rate 70 (T-212 phys)");
        CHECK(p.expo[i] == 0.0f, "matrix: expo 0");
        CHECK(p.rate_limit[i] == 1998.0f, "matrix: profile rate_limit 1998 (T-189)");
        CHECK(p.rc_trim_us[i] == 0.0f, "matrix: rc_trim 0");
    }
    CHECK(p.pid_p[0] == 36.0f && p.pid_p[1] == 38.0f && p.pid_p[2] == 58.0f,
          "matrix: PID P 36/38/58 (T-212 round4)");
    CHECK(p.pid_i[0] == 56.0f && p.pid_i[1] == 60.0f && p.pid_i[2] == 16.0f,
          "matrix: PID I 56/60/16 (T-008 5F i_down15, yaw I retained)");
    CHECK(p.pid_d[0] == 50.0f && p.pid_d[1] == 56.0f && p.pid_d[2] == 54.0f,
          "matrix: PID D 50/56/54 (T-212 round4)");
    CHECK(p.pid_ff[0] == 104.0f && p.pid_ff[1] == 108.0f && p.pid_ff[2] == 120.0f,
          "matrix: PID FF 104/108/120 (T-212 round4)");
    CHECK(p.d_min[0] == 42.0f && p.d_min[1] == 46.0f && p.d_min[2] == 0.0f,
          "matrix: D_MIN 42/46/0 (T-212 round4)");
    CHECK(p.iterm_relax == 1u, "matrix: iterm_relax RP");
    CHECK(p.iterm_relax_type == 0u, "matrix: iterm_relax_type SETPOINT (ADR encoding)");
    CHECK(p.iterm_relax_cutoff_hz == 16.0f,
          "matrix: iterm_relax_cutoff 16 Hz (T-212 round2 parity-safe)");
    CHECK(p.tpa_mode == 0u, "matrix: tpa_mode D (ADR encoding)");
    CHECK(p.tpa_rate_pct == 25.0f && p.tpa_breakpoint_us == 1350.0f,
          "matrix: TPA 25% @1350 (T-008 5F tpa_up1)");
    CHECK(p.tpa_low_rate_pct == 20.0f && p.tpa_low_breakpoint_us == 1050.0f &&
              p.tpa_low_always == 0u,
          "matrix: TPA low 20% @1050, fade");
    CHECK(p.anti_gravity == FC_PARITY_FLAG_DEFAULT, "matrix: anti-gravity default on");
    CHECK(p.anti_gravity_gain == 60.0f && p.anti_gravity_cutoff_hz == 5.0f &&
              p.anti_gravity_p_gain == 60.0f,
          "matrix: anti-gravity 60/5/60 (T-212 round4)");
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
    CHECK(p.feedforward_smooth_pct == 32.0f && p.feedforward_jitter == 8.0f &&
              p.feedforward_boost == 6.0f && p.feedforward_max_rate_pct == 90.0f,
          "matrix: feedforward 32/8/6/90 (T-212 round4)");
    CHECK(p.yaw_lpf_hz == 160.0f, "matrix: yaw LPF 160 (T-212 round2)");
    CHECK(p.pid_sum_limit == 500.0f && p.pid_sum_limit_yaw == 450.0f,
          "matrix: pidSum limits 500/450 (T-212 round2)");
    CHECK(p.iterm_limit == 400.0f && p.iterm_windup_pct == 85.0f,
          "matrix: iterm limit/windup 400/85");
    CHECK(p.throttle_boost == FC_PARITY_FLAG_DEFAULT && p.throttle_boost_pct == 2.0f &&
              p.throttle_boost_cutoff_hz == 15.0f,
          "matrix: throttle boost default/2/15 (T-212 round4 5F)");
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
    CHECK(p.throttle_boost_pct == 2.0f && p.throttle_boost_cutoff_hz == 15.0f &&
              p.throttle_boost == FC_PARITY_FLAG_DEFAULT,
          "T-189 default boost params 2 % / 15 Hz (T-212 round4 5F)");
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

/* T-191: per-class профиль 3"/5"/7" (PID/rates/FF/D_MIN/TPA/фильтры) и
 * единое применение legacy cfg.tune в CR и BF. */
static void check_class_sync(const fc_parity_profile *p, const bf_host_parity_cfg *b,
                             int class_id) {
    char m[96];
#define SYNC_M(cond, what)                                                                         \
    do {                                                                                           \
        snprintf(m, sizeof(m), "T-191 class %d sync %s", class_id, what);                          \
        CHECK(cond, m);                                                                            \
    } while (0)
    SYNC_M(p->struct_size == (uint32_t)sizeof(*p) &&
               b->struct_size == (uint32_t)sizeof(*b) && p->version == b->version,
           "struct/version");
    SYNC_M(p->rates_type == b->rates_type, "rates_type");
    for (int i = 0; i < 3; i++) {
        SYNC_M(p->rc_rate[i] == b->rc_rate[i], "rc_rate");
        SYNC_M(p->rate[i] == b->rate[i], "rate");
        SYNC_M(p->expo[i] == b->expo[i], "expo");
        SYNC_M(p->rate_limit[i] == b->rate_limit[i], "rate_limit");
        SYNC_M(p->pid_p[i] == b->pid_p[i], "pid_p");
        SYNC_M(p->pid_i[i] == b->pid_i[i], "pid_i");
        SYNC_M(p->pid_d[i] == b->pid_d[i], "pid_d");
        SYNC_M(p->pid_ff[i] == b->pid_ff[i], "pid_ff");
        SYNC_M(p->d_min[i] == b->d_min[i], "d_min");
        SYNC_M(p->rc_trim_us[i] == b->rc_trim_us[i], "rc_trim_us");
    }
    SYNC_M(p->iterm_relax == b->iterm_relax && p->iterm_relax_type == b->iterm_relax_type &&
               p->iterm_relax_cutoff_hz == b->iterm_relax_cutoff_hz,
           "iterm_relax");
    SYNC_M(p->tpa_mode == b->tpa_mode && p->tpa_rate_pct == b->tpa_rate_pct &&
               p->tpa_breakpoint_us == b->tpa_breakpoint_us &&
               p->tpa_low_rate_pct == b->tpa_low_rate_pct &&
               p->tpa_low_breakpoint_us == b->tpa_low_breakpoint_us &&
               p->tpa_low_always == b->tpa_low_always,
           "tpa");
    SYNC_M(p->anti_gravity == b->anti_gravity && p->anti_gravity_gain == b->anti_gravity_gain &&
               p->anti_gravity_cutoff_hz == b->anti_gravity_cutoff_hz &&
               p->anti_gravity_p_gain == b->anti_gravity_p_gain,
           "anti_gravity");
    SYNC_M(p->airmode_off_mix_scaling == b->airmode_off_mix_scaling, "airmode_off_mix_scaling");
    SYNC_M(p->gyro_lpf_min_hz == b->gyro_lpf_min_hz && p->gyro_lpf_max_hz == b->gyro_lpf_max_hz &&
               p->gyro_lpf_expo == b->gyro_lpf_expo && p->gyro_lpf2_hz == b->gyro_lpf2_hz,
           "gyro filters");
    SYNC_M(p->dterm_lpf_min_hz == b->dterm_lpf_min_hz &&
               p->dterm_lpf_max_hz == b->dterm_lpf_max_hz &&
               p->dterm_lpf_expo == b->dterm_lpf_expo && p->dterm_lpf2_hz == b->dterm_lpf2_hz,
           "dterm filters");
    SYNC_M(p->d_min_gain == b->d_min_gain && p->d_min_advance == b->d_min_advance &&
               p->dyn_lpf == b->dyn_lpf && p->use_d_min == b->use_d_min,
           "d_min/flags");
    SYNC_M(p->rc_smoothing_mode == b->rc_smoothing_mode &&
               p->rc_smoothing_auto_factor == b->rc_smoothing_auto_factor &&
               p->rc_smoothing_setpoint_cutoff_hz == b->rc_smoothing_setpoint_cutoff_hz &&
               p->rc_smoothing_throttle_cutoff_hz == b->rc_smoothing_throttle_cutoff_hz &&
               p->rc_smoothing_feedforward_cutoff_hz == b->rc_smoothing_feedforward_cutoff_hz,
           "rc_smoothing");
    SYNC_M(p->feedforward_smooth_pct == b->feedforward_smooth_pct &&
               p->feedforward_jitter == b->feedforward_jitter &&
               p->feedforward_boost == b->feedforward_boost &&
               p->feedforward_max_rate_pct == b->feedforward_max_rate_pct,
           "feedforward");
    SYNC_M(p->yaw_lpf_hz == b->yaw_lpf_hz && p->pid_sum_limit == b->pid_sum_limit &&
               p->pid_sum_limit_yaw == b->pid_sum_limit_yaw && p->iterm_limit == b->iterm_limit &&
               p->iterm_windup_pct == b->iterm_windup_pct,
           "limits");
    SYNC_M(p->throttle_boost == b->throttle_boost &&
               p->throttle_boost_pct == b->throttle_boost_pct &&
               p->throttle_boost_cutoff_hz == b->throttle_boost_cutoff_hz,
           "throttle boost");
    SYNC_M(p->mincheck_us == b->mincheck_us && p->minthrottle_us == b->minthrottle_us &&
               p->maxthrottle_us == b->maxthrottle_us && p->mincommand_us == b->mincommand_us &&
               p->motor_idle == b->motor_idle && p->motor_range == b->motor_range &&
               p->sag_compensation == b->sag_compensation && p->rc_center_us == b->rc_center_us &&
               p->rc_deadband_us == b->rc_deadband_us && p->rx_rate_hz == b->rx_rate_hz,
           "rc/throttle/motor");
#undef SYNC_M
}

static void test_t191_class_profiles(void) {
    char err[128] = {0};
    CHECK(fc_parity_class_from_craft_name("FuckPV 3in") == FC_DRONE_CLASS_3IN,
          "T-191 craft_name 3in -> class 3");
    CHECK(fc_parity_class_from_craft_name("FuckPV 5in") == FC_DRONE_CLASS_5IN,
          "T-191 craft_name 5in -> class 5");
    CHECK(fc_parity_class_from_craft_name("FuckPV 7in") == FC_DRONE_CLASS_7IN,
          "T-191 craft_name 7in -> class 7");
    CHECK(fc_parity_class_from_craft_name("FuckPV 75mm") == FC_DRONE_CLASS_TINYWHOOP,
          "T-007 craft_name 75mm -> tinywhoop class 10");
    CHECK(fc_parity_class_from_craft_name("custom") == FC_DRONE_CLASS_5IN,
          "T-191 unknown craft_name -> baseline 5in");
    CHECK(fc_parity_class_from_craft_name(NULL) == FC_DRONE_CLASS_5IN,
          "T-191 NULL craft_name -> baseline 5in");
    CHECK(strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_3IN), "FuckPV 3in") == 0 &&
              strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_5IN), "FuckPV 5in") == 0 &&
              strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_7IN), "FuckPV 7in") == 0 &&
              strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_TINYWHOOP), "FuckPV 75mm") == 0,
          "T-191/T-007 canonical craft names");
    CHECK(fc_parity_class_from_prop_diameter_m(0.0762f) == FC_DRONE_CLASS_3IN &&
              fc_parity_class_from_prop_diameter_m(0.12954f) == FC_DRONE_CLASS_5IN &&
              fc_parity_class_from_prop_diameter_m(0.1778f) == FC_DRONE_CLASS_7IN &&
              fc_parity_class_from_prop_diameter_m(0.040f) == FC_DRONE_CLASS_TINYWHOOP &&
              fc_parity_class_from_prop_diameter_m(0.0f) == FC_DRONE_CLASS_5IN,
          "T-191/T-007 class from preset prop diameter");

    fc_parity_profile p5 = fc_parity_default();
    fc_parity_profile p5b = fc_parity_default_for_class(FC_DRONE_CLASS_5IN);
    fc_parity_profile p3 = fc_parity_default_for_class(FC_DRONE_CLASS_3IN);
    fc_parity_profile p7 = fc_parity_default_for_class(FC_DRONE_CLASS_7IN);
    fc_parity_profile p_unknown = fc_parity_default_for_class(99);
    CHECK(memcmp(&p5, &p5b, sizeof(p5)) == 0, "T-191 5in baseline == fc_parity_default");
    CHECK(memcmp(&p5, &p_unknown, sizeof(p5)) == 0, "T-191 unknown class -> baseline 5in");
    CHECK(fc_parity_validate(&p3, err, sizeof(err)) == 0, "T-191 3in profile valid");
    CHECK(fc_parity_validate(&p7, err, sizeof(err)) == 0, "T-191 7in profile valid");

    /* 3": T-212 round4 + T-008 (tpa_up2_dterm_down7p5) + T-008-frames-fix yaw
     * tuning: rates 60/60/62, P 45/48/74, I 60/64/8 (yaw I 14→8),
     * D 64/70/60, D_MIN 54/58/0, FF 82/86/108,
     * TPA 30%, AG 36/36, yaw LPF 180, gyro 250/500/500, D-term 80/139/150,
     * FF smooth 42 / jitter 6 / boost 1, relax 16. */
    CHECK(p3.rate[0] == 60.0f && p3.rate[1] == 60.0f && p3.rate[2] == 62.0f &&
              p3.rc_rate[0] == 7.0f && p3.rate_limit[0] == 1998.0f,
          "T-212 phys 3in rates 7/60/7/62, limit 1998");
    CHECK(fc_parity_rates_actual_dps(0, 1.0f, &p3) > 599.9f &&
              fc_parity_rates_actual_dps(0, 1.0f, &p3) < 600.1f &&
              fc_parity_rates_actual_dps(2, 1.0f, &p3) > 619.9f &&
              fc_parity_rates_actual_dps(2, 1.0f, &p3) < 620.1f,
          "T-212 phys 3in full stick roll 600 / yaw 620 dps");
    CHECK(p3.pid_p[0] == 45.0f && p3.pid_p[1] == 48.0f && p3.pid_p[2] == 74.0f &&
              p3.pid_i[0] == 60.0f && p3.pid_i[1] == 64.0f && p3.pid_i[2] == 8.0f &&
              p3.pid_d[0] == 64.0f && p3.pid_d[1] == 70.0f && p3.pid_d[2] == 60.0f &&
              p3.pid_ff[0] == 82.0f && p3.pid_ff[1] == 86.0f && p3.pid_ff[2] == 108.0f &&
              p3.d_min[0] == 54.0f && p3.d_min[1] == 58.0f && p3.d_min[2] == 0.0f,
          "T-212 round4 3in PID/FF/D_MIN");
    CHECK(p3.tpa_rate_pct == 30.0f && p3.tpa_breakpoint_us == 1350.0f &&
              p3.yaw_lpf_hz == 180.0f && p3.gyro_lpf_min_hz == 250.0f &&
              p3.gyro_lpf_max_hz == 500.0f && p3.gyro_lpf2_hz == 500.0f &&
              p3.dterm_lpf_min_hz == 80.0f && p3.dterm_lpf_max_hz == 139.0f &&
              p3.dterm_lpf2_hz == 150.0f && p3.iterm_relax_cutoff_hz == 16.0f &&
              p3.anti_gravity_gain == 36.0f && p3.anti_gravity_p_gain == 36.0f,
          "T-008 3in TPA30/dterm139/yaw/gyro/iterm_relax/AG");
    CHECK(p3.feedforward_smooth_pct == 42.0f && p3.feedforward_jitter == 6.0f &&
              p3.feedforward_boost == 1.0f && p3.feedforward_max_rate_pct == 90.0f &&
              p3.throttle_boost_pct == 1.0f,
          "T-212 round4 3in feedforward 42/6/1/90 throttle_boost 1");
    CHECK(p3.pid_sum_limit == 500.0f && p3.pid_sum_limit_yaw == 450.0f,
          "T-212 phys 3in pidSum limits 500/450");

    /* 7": T-212 round4 + T-008 i_down1 (7LR): rates 55/55/65, P 50/52/78,
     * I 89/94/17, D 48/52/54, FF 130/135/136, D_MIN 37/42/0, TPA 32%/1350,
     * AG 65/65, yaw LPF 170, gyro 200/400/400, D-term 70/140/140,
     * FF 30/8/10, relax 20. */
    CHECK(p7.rate[0] == 55.0f && p7.rate[1] == 55.0f && p7.rate[2] == 65.0f &&
              p7.rc_rate[0] == 7.0f && p7.rate_limit[0] == 1998.0f,
          "T-212 phys 7in rates 7/55/7/65, limit 1998");
    CHECK(fc_parity_rates_actual_dps(0, 1.0f, &p7) > 549.9f &&
              fc_parity_rates_actual_dps(0, 1.0f, &p7) < 550.1f &&
              fc_parity_rates_actual_dps(2, 1.0f, &p7) > 649.9f &&
              fc_parity_rates_actual_dps(2, 1.0f, &p7) < 650.1f,
          "T-212 phys 7in full stick roll 550 / yaw 650 dps");
    CHECK(p7.pid_p[0] == 50.0f && p7.pid_p[1] == 52.0f && p7.pid_p[2] == 78.0f &&
              p7.pid_i[0] == 89.0f && p7.pid_i[1] == 94.0f && p7.pid_i[2] == 17.0f &&
              p7.pid_d[0] == 48.0f && p7.pid_d[1] == 52.0f && p7.pid_d[2] == 54.0f &&
              p7.pid_ff[0] == 130.0f && p7.pid_ff[1] == 135.0f && p7.pid_ff[2] == 136.0f &&
              p7.d_min[0] == 37.0f && p7.d_min[1] == 42.0f && p7.d_min[2] == 0.0f,
          "T-212 round4 7in baseline PID/FF/D_MIN");
    CHECK(p7.tpa_rate_pct == 32.0f && p7.tpa_breakpoint_us == 1350.0f &&
              p7.yaw_lpf_hz == 170.0f && p7.gyro_lpf_min_hz == 200.0f &&
              p7.gyro_lpf_max_hz == 400.0f && p7.gyro_lpf2_hz == 400.0f &&
              p7.dterm_lpf_min_hz == 70.0f && p7.dterm_lpf_max_hz == 140.0f &&
              p7.dterm_lpf2_hz == 140.0f && p7.iterm_relax_cutoff_hz == 20.0f &&
              p7.anti_gravity_gain == 65.0f && p7.anti_gravity_p_gain == 65.0f,
          "T-212 round4 7in baseline TPA/yaw/gyro/D-term/iterm_relax/AG filters");
    CHECK(p7.feedforward_smooth_pct == 30.0f && p7.feedforward_jitter == 8.0f &&
              p7.feedforward_boost == 10.0f && p7.feedforward_max_rate_pct == 90.0f,
          "T-212 round4 7in baseline feedforward 30/8/10/90");
    CHECK(p7.pid_sum_limit == 500.0f && p7.pid_sum_limit_yaw == 450.0f,
          "T-212 phys 7in pidSum limits 500/450");
    CHECK(p5.rate[0] == 67.0f && p5.rate[1] == 67.0f && p5.rate[2] == 70.0f &&
              p5.pid_p[0] == 36.0f && p5.pid_p[1] == 38.0f && p5.pid_p[2] == 58.0f &&
              p5.pid_i[0] == 56.0f && p5.pid_i[1] == 60.0f && p5.pid_i[2] == 16.0f &&
              p5.pid_d[0] == 50.0f && p5.pid_d[1] == 56.0f && p5.pid_d[2] == 54.0f &&
              p5.pid_ff[0] == 104.0f && p5.pid_ff[1] == 108.0f && p5.pid_ff[2] == 120.0f &&
              p5.d_min[0] == 42.0f && p5.d_min[1] == 46.0f && p5.d_min[2] == 0.0f &&
              p5.tpa_rate_pct == 25.0f && p5.yaw_lpf_hz == 160.0f &&
              p5.iterm_relax_cutoff_hz == 16.0f &&
              p5.feedforward_smooth_pct == 32.0f && p5.feedforward_jitter == 8.0f &&
              p5.feedforward_boost == 6.0f && p5.pid_sum_limit_yaw == 450.0f &&
              p5.anti_gravity_gain == 60.0f && p5.anti_gravity_p_gain == 60.0f &&
              p5.throttle_boost_pct == 2.0f,
          "T-008 5in baseline (P36/38/58 I56/60/16 D50/56/54 D_MIN42/46 TPA25 LPF160 FF32/8/6 AG60/60)");

    /* T-212 round4: per-preset 7" Racing override (класс 8); P 47/49 и
     * D_MIN 42/46 — компромисс по Level A full comparator r7_sine_roll_2.0_0.50. */
    fc_parity_profile p7r = fc_parity_default_for_class(FC_DRONE_CLASS_7IN_RACING);
    CHECK(fc_parity_validate(&p7r, err, sizeof(err)) == 0, "T-212 round4 7inR profile valid");
    CHECK(p7r.rate[0] == 55.0f && p7r.rate[1] == 55.0f && p7r.rate[2] == 65.0f &&
              p7r.pid_p[0] == 47.0f && p7r.pid_p[1] == 49.0f && p7r.pid_p[2] == 78.0f &&
              p7r.pid_i[0] == 78.0f && p7r.pid_i[1] == 82.0f && p7r.pid_i[2] == 18.0f &&
              p7r.pid_d[0] == 56.0f && p7r.pid_d[1] == 60.0f && p7r.pid_d[2] == 54.0f &&
              p7r.pid_ff[0] == 108.0f && p7r.pid_ff[1] == 112.0f && p7r.pid_ff[2] == 136.0f &&
              p7r.d_min[0] == 42.0f && p7r.d_min[1] == 46.0f && p7r.d_min[2] == 0.0f,
          "T-212 round4 7inR PID/FF/D_MIN/rates (P47/49 D_MIN42/46 compromise)");
    CHECK(p7r.tpa_rate_pct == 20.0f && p7r.tpa_breakpoint_us == 1350.0f &&
              p7r.anti_gravity_gain == 45.0f && p7r.anti_gravity_p_gain == 45.0f &&
              p7r.yaw_lpf_hz == 170.0f && p7r.gyro_lpf_min_hz == 200.0f &&
              p7r.gyro_lpf_max_hz == 400.0f && p7r.dterm_lpf_min_hz == 70.0f &&
              p7r.dterm_lpf_max_hz == 140.0f && p7r.iterm_relax_cutoff_hz == 20.0f,
          "T-212 round4 7inR TPA/AG/yaw/filters");
    CHECK(p7r.feedforward_smooth_pct == 32.0f && p7r.feedforward_jitter == 9.0f &&
              p7r.feedforward_boost == 4.0f && p7r.throttle_boost_pct == 2.0f,
          "T-212 round4 7inR FF 32/9/4 throttle_boost 2");
    CHECK(fc_parity_class_from_craft_name("FuckPV 7inR") == FC_DRONE_CLASS_7IN_RACING &&
              strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_7IN_RACING), "FuckPV 7inR") == 0,
          "T-212 round3 7inR canonical craft_name");

    /* T-212 round4: per-preset 5" Racing override (класс 9). */
    fc_parity_profile p5r = fc_parity_default_for_class(FC_DRONE_CLASS_5IN_RACING);
    CHECK(fc_parity_validate(&p5r, err, sizeof(err)) == 0, "T-212 round4 5inR profile valid");
    CHECK(p5r.rate[0] == 67.0f && p5r.rate[1] == 67.0f && p5r.rate[2] == 70.0f &&
              p5r.pid_p[0] == 34.0f && p5r.pid_p[1] == 36.0f && p5r.pid_p[2] == 60.0f &&
              p5r.pid_i[0] == 62.0f && p5r.pid_i[1] == 66.0f && p5r.pid_i[2] == 16.0f &&
              p5r.pid_d[0] == 56.0f && p5r.pid_d[1] == 62.0f && p5r.pid_d[2] == 58.0f &&
              p5r.pid_ff[0] == 100.0f && p5r.pid_ff[1] == 104.0f && p5r.pid_ff[2] == 116.0f &&
              p5r.d_min[0] == 48.0f && p5r.d_min[1] == 52.0f && p5r.d_min[2] == 0.0f,
          "T-008 5inR PID/FF/D_MIN/rates (A-001 yaw P60/I16)");
    CHECK(p5r.tpa_rate_pct == 24.0f && p5r.tpa_breakpoint_us == 1350.0f &&
              p5r.anti_gravity_gain == 55.0f && p5r.anti_gravity_p_gain == 55.0f &&
              p5r.yaw_lpf_hz == 160.0f && p5r.dterm_lpf_min_hz == 75.0f &&
              p5r.dterm_lpf_max_hz == 135.0f && p5r.iterm_relax_cutoff_hz == 16.0f &&
              p5r.pid_sum_limit == 500.0f && p5r.pid_sum_limit_yaw == 450.0f,
          "T-008 5inR TPA24/dterm135/AG/yaw/filters/limits");
    CHECK(p5r.feedforward_smooth_pct == 32.0f && p5r.feedforward_jitter == 8.0f &&
              p5r.feedforward_boost == 4.0f && p5r.throttle_boost_pct == 1.0f,
          "T-212 round4 5inR FF 32/8/4 throttle_boost 1");
    CHECK(fc_parity_class_from_craft_name("FuckPV 5inR") == FC_DRONE_CLASS_5IN_RACING &&
              strcmp(fc_parity_class_craft_name(FC_DRONE_CLASS_5IN_RACING), "FuckPV 5inR") == 0,
          "T-212 round4 5inR canonical craft_name");
    CHECK(memcmp(&p3, &p7, sizeof(p3)) != 0 && memcmp(&p3, &p5, sizeof(p3)) != 0 &&
              memcmp(&p7, &p5, sizeof(p7)) != 0,
          "T-191 class profiles differ 3/5/7");

    /* T-007-frames-fix: класс 75 мм tinywhoop (10): rates 65/65/67, P 42/44/66,
     * I 58/62/12, D 54/60/52, D_MIN 44/48/0, FF 88/92/108, TPA 28%, AG 32/32,
     * yaw LPF 175, dterm 75/125/140, FF 44/6/1, throttle_boost 1%. */
    fc_parity_profile p75 = fc_parity_default_for_class(FC_DRONE_CLASS_TINYWHOOP);
    CHECK(fc_parity_validate(&p75, err, sizeof(err)) == 0, "T-007 75mm profile valid");
    CHECK(p75.rate[0] == 65.0f && p75.rate[1] == 65.0f && p75.rate[2] == 67.0f &&
              p75.rc_rate[0] == 7.0f && p75.rate_limit[0] == 1998.0f,
          "T-007 75mm rates 7/65/7/67, limit 1998");
    CHECK(p75.pid_p[0] == 42.0f && p75.pid_p[1] == 44.0f && p75.pid_p[2] == 66.0f &&
              p75.pid_i[0] == 58.0f && p75.pid_i[1] == 62.0f && p75.pid_i[2] == 12.0f &&
              p75.pid_d[0] == 54.0f && p75.pid_d[1] == 60.0f && p75.pid_d[2] == 52.0f &&
              p75.pid_ff[0] == 88.0f && p75.pid_ff[1] == 92.0f && p75.pid_ff[2] == 108.0f &&
              p75.d_min[0] == 44.0f && p75.d_min[1] == 48.0f && p75.d_min[2] == 0.0f,
          "T-007 75mm PID/FF/D_MIN");
    CHECK(p75.tpa_rate_pct == 28.0f && p75.tpa_breakpoint_us == 1350.0f &&
              p75.yaw_lpf_hz == 175.0f && p75.dterm_lpf_min_hz == 75.0f &&
              p75.dterm_lpf_max_hz == 125.0f && p75.dterm_lpf2_hz == 140.0f &&
              p75.anti_gravity_gain == 32.0f && p75.anti_gravity_p_gain == 32.0f &&
              p75.feedforward_smooth_pct == 44.0f && p75.feedforward_jitter == 6.0f &&
              p75.feedforward_boost == 1.0f && p75.throttle_boost_pct == 1.0f &&
              p75.iterm_relax_cutoff_hz == 16.0f,
          "T-007 75mm TPA/AG/yaw/dterm/FF/boost");
    CHECK(memcmp(&p75, &p3, sizeof(p75)) != 0 && memcmp(&p75, &p5, sizeof(p75)) != 0 &&
              memcmp(&p75, &p7, sizeof(p75)) != 0,
          "T-007 75mm profile distinct from 3/5/7");
    CHECK(p5b.rate[0] == 67.0f && p5b.pid_p[0] == 36.0f,
          "T-007 baseline 5in unchanged");

    /* Синхронизация per-class дефолтов CR <-> BF поле-в-поле. */
    const int classes[6] = {FC_DRONE_CLASS_3IN, FC_DRONE_CLASS_5IN, FC_DRONE_CLASS_5IN_RACING,
                            FC_DRONE_CLASS_7IN, FC_DRONE_CLASS_7IN_RACING,
                            FC_DRONE_CLASS_TINYWHOOP};
    for (int k = 0; k < 6; k++) {
        fc_parity_profile pc = fc_parity_default_for_class(classes[k]);
        bf_host_parity_cfg bc = bf_host_parity_default_for_class(classes[k]);
        check_class_sync(&pc, &bc, classes[k]);
    }

    /* T-191: legacy cfg.tune одинаково масштабирует профиль класса в CR и BF:
     * pid_kp = 0.10 (legacy 0.08) -> x1.25; gyro 100 Гц -> x0.5;
     * dterm 50 Гц -> x0.5. */
    fc_tune_params t;
    memset(&t, 0, sizeof(t));
    t.pid_kp[0] = 0.10f;
    t.gyro_lpf_hz = 100.0f;
    t.dterm_lpf_hz = 50.0f;
    CHECK(fc_parity_tune_valid(&t) == 1, "T-191 valid tune accepted by shared helper");
    fc_tune_params tbad;
    memset(&tbad, 0, sizeof(tbad));
    tbad.pid_kp[0] = -0.1f;
    CHECK(fc_parity_tune_valid(&tbad) == 0, "T-191 invalid tune rejected by shared helper");

    fc_parity_profile p3t = p3;
    bf_host_parity_cfg b3 = bf_host_parity_default_for_class(FC_DRONE_CLASS_3IN);
    fc_parity_apply_legacy_tune(&t, p3t.pid_p, p3t.pid_i, p3t.pid_d, p3t.pid_ff,
                                &p3t.gyro_lpf_min_hz, &p3t.gyro_lpf_max_hz, &p3t.dterm_lpf_min_hz,
                                &p3t.dterm_lpf_max_hz);
    fc_parity_apply_legacy_tune(&t, b3.pid_p, b3.pid_i, b3.pid_d, b3.pid_ff, &b3.gyro_lpf_min_hz,
                                &b3.gyro_lpf_max_hz, &b3.dterm_lpf_min_hz, &b3.dterm_lpf_max_hz);
    CHECK(p3t.pid_p[0] == 56.25f && p3t.pid_p[1] == 48.0f && p3t.pid_i[0] == 60.0f,
          "T-191 tune scales 3in pid_p[0] x1.25 only (T-212 round4 base 45)");
    CHECK(p3t.gyro_lpf_min_hz == 125.0f && p3t.gyro_lpf_max_hz == 250.0f,
          "T-191 tune scales 3in gyro LPF x0.5");
    CHECK(p3t.dterm_lpf_min_hz == 40.0f && p3t.dterm_lpf_max_hz == 69.5f,
          "T-191 tune scales 3in dterm LPF x0.5 (T-008 base 80/139)");
    CHECK(b3.pid_p[0] == p3t.pid_p[0] && b3.pid_p[1] == p3t.pid_p[1] &&
              b3.pid_i[0] == p3t.pid_i[0] && b3.pid_d[0] == p3t.pid_d[0] &&
              b3.pid_ff[0] == p3t.pid_ff[0] &&
              b3.gyro_lpf_min_hz == p3t.gyro_lpf_min_hz &&
              b3.gyro_lpf_max_hz == p3t.gyro_lpf_max_hz &&
              b3.dterm_lpf_min_hz == p3t.dterm_lpf_min_hz &&
              b3.dterm_lpf_max_hz == p3t.dterm_lpf_max_hz,
          "T-191 tuned class profile identical CR<->BF");
}

/* T-188/T-190/T-191: остаточные расхождения фиксируются явно, без маскирования. */
static void test_known_parity_diagnostics(void) {
    fc_parity_profile p = fc_parity_default();
    printf("DIAG T-190 gyro_overflow: CR and BF share latch 0.98*FSR trigger / "
           "0.925*FSR 50ms reset; FC_STATUS_GYRO_OVERFLOW bit 7\n");
    printf("DIAG T-190 dshot/rpm: motor_cmd tolerance <=1 us PWM quantization (BF int16), "
           "dshot=round(cmd*2047), motor_rpm=0 telemetry off / eRPM/pole_pairs on\n");
    printf("DIAG T-191 fixed: per-class profiles 3\"/5\"/7\" (canonical craft_name) and "
           "shared legacy cfg.tune apply in CR+BF; baseline 5in unchanged\n");
    printf("DIAG T-212 round4 + T-008-pid-fix PID/FF/TPA/AG/boost 3\"/5F/5R/7LR/7R: "
           "5F P36/38/58 I56/60/16 D50/56/54 D_MIN42/46 TPA25 FF104/108/120 32/8/6 AG60/60 TB2, "
           "5R P34/36/60 I62/66/16 D56/62/58 D_MIN48/52 TPA24 dterm135 FF100/104/116 32/8/4 AG55/55 TB1, "
           "3in P45/48/74 I60/64/8 D64/70/60 D_MIN54/58 TPA30 dterm139 FF82/86/108 42/6/1 AG36/36 TB1, "
           "7LR P50/52/78 I89/94/17 D48/52/54 FF130/135/136 TPA32 AG65/65 TB2, "
           "7R P47/49/78 I78/82/18 D56/60/54 D_MIN42/46 TPA20 FF108/112/136 32/9/4 AG45/45 TB2 "
           "(P/D_MIN compromise for Level A full comparator); "
           "rates/LPF/relax/sums/D-gain/advance without changes; "
           "custom feedforward_transition/averaging not in profile v1\n");
    CHECK(p.throttle_boost_pct == 2.0f, "diag: profile throttle_boost_pct documented as 2 (T-212 round4 5F)");
    CHECK(p.iterm_relax == 1u && p.iterm_relax_type == 0u && p.tpa_mode == 0u,
          "diag: documented iterm_relax/tpa ADR values");
}

static void test_formulas(void) {
    const fc_parity_profile p = fc_parity_default();
    float r1 = fc_parity_rates_actual_dps(0, 1.0f, &p);
    float r04 = fc_parity_rates_actual_dps(0, 0.4f, &p);
    CHECK(r1 > 669.9f && r1 < 670.1f, "ACTUAL full stick = 670 dps");
    CHECK(r04 > 123.9f && r04 < 124.1f, "ACTUAL 0.4 stick = 124 dps");
    /* T-212 физика: yaw rate 70 — полный стик 700 dps (12.217 рад/с). */
    float ryaw = fc_parity_rates_actual_dps(2, 1.0f, &p);
    CHECK(ryaw > 699.9f && ryaw < 700.1f, "ACTUAL yaw full stick = 700 dps");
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

/* T-212: RC timing parity — измеренный интервал 4000/4200 мкс даёт те же
 * rx_interval/rate, auto-cutoff и масштаб FF, что и BF (формулы rc.c). */
static void run_rc_timing_case(uint16_t interval_us, float *cutoff_out, float *rate_out,
                               float *ff_out, float *motor_out) {
    fc_parity_profile p = fc_parity_default();
    fc_parity_ctrl c;
    fc_parity_ctrl_init(&c, &p, 1.0f / 8000.0f);
    fc_parity_ctrl_set_rx_interval_us(&c, interval_us);
    uint16_t rc[16];
    for (int i = 0; i < 16; i++) rc[i] = 1500u;
    rc[2] = 1253u;
    float gyro[3] = {0.0f, 0.0f, 0.0f};
    float cmd[4], sum[3], sp[3];
    for (uint32_t tk = 0; tk < 20032u; tk++) {
        if (tk == 20000u) rc[0] = 1600u;
        uint8_t rx_new = (tk % 32u) == 0u ? 1u : 0u;
        if (rx_new) fc_parity_ctrl_set_rx_interval_us(&c, interval_us);
        fc_parity_ctrl_step(&c, &p, rc, rx_new, gyro, tk / 8u, 1.0f / 8000.0f, cmd, sum, sp, 0u);
        if (tk == 20000u) {
            *cutoff_out = c.sm_cutoff_sp;
            *rate_out = c.rx_rate_hz;
            *ff_out = c.ff_raw[0];
            *motor_out = (cmd[0] + cmd[1] + cmd[2] + cmd[3]) * 0.25f;
        }
    }
    CHECK(c.smoothed_rx_rate_hz > 0.0f, "T-212 smoothed rx rate measured");
}

static void test_t212_rc_timing_parity(void) {
    float cut4000, rate4000, ff4000, mot4000;
    float cut4200, rate4200, ff4200, mot4200;
    run_rc_timing_case(4000u, &cut4000, &rate4000, &ff4000, &mot4000);
    run_rc_timing_case(4200u, &cut4200, &rate4200, &ff4200, &mot4200);
    CHECK(mt_fabsf(rate4000 - 250.0f) < 0.05f, "T-212 4000us -> 250 Hz");
    CHECK(mt_fabsf(rate4200 - 238.095f) < 0.1f, "T-212 4200us -> 238.1 Hz");
    CHECK(cut4000 == 93.0f, "T-212 250Hz auto cutoff 93 Hz (BF rc.c)");
    CHECK(cut4200 == 89.0f, "T-212 238Hz auto cutoff 89 Hz (BF rc.c)");
    CHECK(ff4000 > 0.0f && ff4200 > 0.0f, "T-212 feedforward nonzero for both intervals");
    float ratio = ff4200 / ff4000;
    CHECK(ratio > 0.90f && ratio < 1.0f, "T-212 FF scales ~4200/4000 (4095 ~ -5%)");
    CHECK(mt_is_finite(mot4000) && mt_is_finite(mot4200), "T-212 motor fronts finite");
    CHECK(mt_fabsf(mot4200 - mot4000) < 0.15f, "T-212 motor front within tolerance");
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
    test_t191_class_profiles();
    test_known_parity_diagnostics();
    test_normalize_and_validate();
    test_formulas();
    test_ctrl_step();
    test_t190_rc_trim_deadband();
    test_t190_manual_rc_cutoffs();
    test_t190_mixer_airmode_off();
    test_t212_rc_timing_parity();
    test_t190_overflow_pid_zero();
    printf("== fc_parity checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0)
        printf("ALL TESTS PASSED\n");
    return fails == 0 ? 0 : 1;
}

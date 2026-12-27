/* test_rc_center_throttle.c — T-128: единый центр RC и карта газ->мотор
 * для обеих сборок fc_sitl (cleanroom и Betaflight host-HAL).
 *
 * Проверки:
 *  - 1500 мкс и +-2 мкс deadband дают нулевой rc_command/нулевой момент
 *    (в BF — через bf_host_state.rc_command, в CR — по симметрии моторов);
 *  - +-5/+-10 мкс дают команду с ожидаемым знаком в обеих сборках;
 *  - таблица газ->motor_cmd совпадает с общим профилем fc_rc_parity.h;
 *  - hover при 1253 мкс и нейтральных стиках не создаёт вращения.
 *
 * Тест использует только публичный fc_sitl.h и приватный (внутри fc_sitl)
 * fc_rc_parity.h; include/mt_api не изменяется. На выходах сравниваются
 *motor_cmd (0..1), т.е. моторный выход после bf_to_contract-перестановки.
 */
#include "mt_api/fc_sitl.h"
#include "fc_rc_parity.h"
#include "fc_sitl_ext.h" /* T-204: fc_on_respawn */

#if defined(MT_FC_BACKEND_BETAFLIGHT)
#include "bf_host.h"
#endif

#include <stdio.h>
#include <string.h>

static int fails = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                 \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

#define NEAR(a, b, tol) (((a) - (b) <= (tol)) && ((b) - (a) <= (tol)))

#if defined(MT_FC_BACKEND_BETAFLIGHT)
#define BACKEND_NAME "betaflight"
#elif defined(MT_FC_BACKEND_CLEANROOM)
#define BACKEND_NAME "cleanroom"
#else
#define BACKEND_NAME "unknown"
#endif

static fc_config make_cfg(void) {
    fc_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.abi_version = FC_SITL_ABI_VERSION;
    c.master_seed = 1u;
    c.profile = (uint8_t)FC_PROFILE_HIGH;
    c.gyro_model = (uint8_t)FC_GYRO_IDEAL;
    c.imu_mode = (uint8_t)FC_IMU_EXTERNAL; /* чистый сенсор в обеих сборках */
    c.loop_rate_hz = (uint16_t)FC_LOOP_8K;
    c.imu.odr_hz = 8000u;
    c.imu.gyro_fsr_dps = 2000.0f;
    c.imu.accel_fsr_g = 16.0f;
    c.imu.temperature_c = 25.0f;
    c.osd.mode = (uint8_t)FC_OSD_MODE_NONE;
    c.osd.cols = (uint8_t)FC_OSD_COLS;
    c.osd.rows = (uint8_t)FC_OSD_ROWS;
    c.osd.framerate_hz = 12u;
    c.bb.enabled = 0u;
    c.bb.device = (uint8_t)FC_BB_DEVICE_NONE;
    c.bb.flash_kb = 16384u;
    c.msp.rx_ring = (uint16_t)FC_MSP_RX_RING_DEFAULT;
    c.msp.tx_ring = (uint16_t)FC_MSP_TX_RING_DEFAULT;
    c.rx.proto = (uint8_t)FC_RX_CRSF;
    c.rx.rate_hz = 250u;
    c.rx.channel_count = 16u;
    c.board.cell_count = 6u;
    c.board.motor_pole_pairs = 7u;
    c.board.flash_size_mb = 16u;
    return c;
}

/* Один тик с нулевым гироскопом и заданными каналами. */
static void run_rc(fc_ctx *c, uint64_t *tick, uint16_t thr, uint16_t roll, uint16_t pitch,
                   uint16_t yaw, uint64_t n, fc_outputs *out) {
    fc_rc_input rc;
    memset(&rc, 0, sizeof(rc));
    for (int i = 0; i < 16; i++)
        rc.rc_us[i] = FC_PARITY_RC_CENTER_US;
    rc.rc_us[0] = roll;
    rc.rc_us[1] = pitch;
    rc.rc_us[2] = thr;
    rc.rc_us[3] = yaw;
    rc.rc_us[4] = 2000u; /* AUX1 ARM */
    rc.channel_count = 16u;
    fc_set_rc(c, &rc);
    for (uint64_t i = 0; i < n; i++) {
        fc_sensors s;
        memset(&s, 0, sizeof(s));
        s.tick = *tick;
        s.accel_m_s2.z = 9.80665f;
        s.vbat_v = 22.2f;
        s.ibat_a = 1.0f;
        s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                       FC_SENSOR_VALID_IBAT;
        fc_step(c, &s, out);
        (*tick)++;
    }
}

/* Общая процедура ARM: BF требует ~0.5 с RXLOSS-recovery + калибровку
 * гироскопа и низкий газ на момент взвода; CR просто ждёт AUX1 high. */
static void arm(fc_ctx *c, uint64_t *tick) {
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_rc_input rc;
    memset(&rc, 0, sizeof(rc));
    for (int i = 0; i < 16; i++)
        rc.rc_us[i] = FC_PARITY_RC_CENTER_US;
    rc.rc_us[2] = 1000u;
    rc.rc_us[4] = 1000u;
    rc.channel_count = 16u;
    fc_set_rc(c, &rc);
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.valid_mask =
        FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;
    for (uint64_t i = 0; i < 5000u; i++) {
        s.tick = *tick;
        fc_step(c, &s, &out);
        (*tick)++;
    }
    rc.rc_us[4] = 2000u;
    fc_set_rc(c, &rc);
    for (uint64_t i = 0; i < 700u; i++) {
        s.tick = *tick;
        fc_step(c, &s, &out);
        (*tick)++;
    }
}

static float motor_moment(const fc_outputs *o, int axis) {
    const float m[4] = {o->motor_cmd[0], o->motor_cmd[1], o->motor_cmd[2], o->motor_cmd[3]};
    if (axis == 0)
        return (m[1] + m[2]) - (m[0] + m[3]); /* roll  */
    if (axis == 1)
        return (m[0] + m[2]) - (m[1] + m[3]); /* pitch */
    return (m[0] + m[1]) - (m[2] + m[3]);     /* yaw   */
}

/* Таблица газ->мотор: обе сборки обязаны попадать в общий профиль. */
static void test_throttle_table(void) {
    static const uint16_t us_table[] = {1000u, 1050u, 1100u, 1200u, 1239u,
                                        1253u, 1500u, 1800u, 2000u};
    for (unsigned i = 0; i < sizeof(us_table) / sizeof(us_table[0]); i++) {
        fc_config cfg = make_cfg();
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "throttle table create");
        if (!c)
            continue;
        uint64_t t = 0u;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        arm(c, &t);
        /* T-189: таблица проверяется в установившемся режиме. После шага газа
         * throttle-boost HPF (15 Гц, 0.5× при boost 5 %) затухает ~exp(-t/10.6мс);
         * 300 тиков (37.5 мс) оставляли остаток ~0.006 motor_cmd на шаге 50 %. */
        run_rc(c, &t, us_table[i], FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
               FC_PARITY_RC_CENTER_US, 1000u, &out);
        float sum = 0.0f;
        const uint64_t n = 64u;
        for (uint64_t k = 0; k < n; k++) {
            run_rc(c, &t, us_table[i], FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
                   FC_PARITY_RC_CENTER_US, 1u, &out);
            sum += out.motor_cmd[0] + out.motor_cmd[1] + out.motor_cmd[2] + out.motor_cmd[3];
        }
        const float got = sum / (4.0f * (float)n);
        const float want = fc_parity_throttle_unit(us_table[i]);
        /* CR точно следует профилю; BF host-HAL добавляет 1 мкс PWM-квантование,
         * dyn-idle и sag-компенсацию (Level A допуск PO 2..5%, здесь ≤1.1%). */
        printf("TABLE backend=%s us=%u motor_cmd=%.5f profile=%.5f\n", BACKEND_NAME,
               (unsigned)us_table[i], got, want);
#if defined(MT_FC_BACKEND_BETAFLIGHT)
        const float tol = 0.012f;
#else
        const float tol = 0.006f;
#endif
        CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED, "throttle table armed");
        CHECK(NEAR(got, want, tol), "throttle table matches common profile");
        for (int j = 1; j < 4; j++) {
            CHECK(NEAR(out.motor_cmd[j], out.motor_cmd[0], 0.006f),
                  "throttle table motors symmetric at center");
        }
        fc_destroy(c);
    }
}

/* Центры 1500 +-0/2/3/5/10 мкс по каждой из осей. */
static void test_centers(void) {
    static const int16_t offsets[] = {-10, -5, -3, -2, 0, 2, 3, 5, 10};
    for (int axis = 0; axis < 3; axis++) {
        for (unsigned k = 0; k < sizeof(offsets) / sizeof(offsets[0]); k++) {
            fc_config cfg = make_cfg();
            fc_ctx *c = fc_create(&cfg, NULL);
            CHECK(c != NULL, "center create");
            if (!c)
                continue;
            uint64_t t = 0u;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            arm(c, &t);
            uint16_t stick[3] = {FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
                                 FC_PARITY_RC_CENTER_US};
            const int16_t off = offsets[k];
            stick[axis] = (uint16_t)((int)FC_PARITY_RC_CENTER_US + off);
            /* Низкий газ здесь убирает зависимость от RC-smoothing (T-127):
             * проверяется только момент от стика. */
            run_rc(c, &t, 1000u, stick[0], stick[1], stick[2], 200u, &out);
            const float mom = motor_moment(&out, axis);
#if defined(MT_FC_BACKEND_BETAFLIGHT)
            float exact_bf[4];
            bf_host_motor_float_get(exact_bf);
            fc_outputs exact_out;
            memset(&exact_out, 0, sizeof(exact_out));
            /* BF order RR,FR,RL,FL -> контракт FR,RL,FL,RR (как в fc_betaflight.c). */
            exact_out.motor_cmd[0] = exact_bf[1] * 0.001f;
            exact_out.motor_cmd[1] = exact_bf[2] * 0.001f;
            exact_out.motor_cmd[2] = exact_bf[3] * 0.001f;
            exact_out.motor_cmd[3] = exact_bf[0] * 0.001f;
            const float mom_exact = motor_moment(&exact_out, axis);
#else
            const float mom_exact = mom;
#endif
            const int inside =
                off >= -(int)FC_PARITY_RC_DEADBAND_US && off <= (int)FC_PARITY_RC_DEADBAND_US;
            /* T-092: высокий канал pitch (положительное смещение) => нос вниз. */
            const int want_sign = (axis == 1) ? -((off > 0) - (off < 0)) : ((off > 0) - (off < 0));
            printf("CENTER backend=%s axis=%d off=%+d moment=%+.5f exact=%+.5f inside=%d\n",
                   BACKEND_NAME, axis, (int)off, mom, mom_exact, inside);
            if (inside) {
                CHECK(mom < 0.006f && mom > -0.006f, "center deadband -> zero moment");
            } else {
                /* T-189: BF motor_cmd квантуется в int16 µs (усечение); при ±5 мкс
                 * на idle разница <1 мкс может обнулиться. Знак момента проверяем по
                 * точному float-выходу BF (bf_host_motor_float_get), а квантованный
                 * motor_cmd — в пределах 1 мкс/мотор от точного (порог 4.5e-3). */
                const float sign_mom = mom_exact;
                CHECK(want_sign != 0 && ((sign_mom > 0.0005f && want_sign > 0) ||
                                         (sign_mom < -0.0005f && want_sign < 0)),
                      "center offset -> signed moment");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
                CHECK(NEAR(mom, mom_exact, 0.0045f),
                      "BF quantized motor moment matches exact float within 1 us/motor");
                CHECK(mom == 0.0f || ((mom > 0.0f) == (want_sign > 0)) ||
                          (mom < 0.0f) == (want_sign < 0),
                      "BF quantized motor moment sign agrees or quantizes to zero");
#endif
            }
#if defined(MT_FC_BACKEND_BETAFLIGHT)
            bf_host_state hs;
            memset(&hs, 0, sizeof(hs));
            bf_host_get_state(&hs);
            printf("CENTER_BF axis=%d off=%+d rc_command=%+.5f\n", axis, (int)off,
                   hs.rc_command[axis]);
            /* Sign rcCommand в BF: ROLL/PITCH по каналу, YAW инвертирован. */
            const int rc_sign = (axis == 2) ? -((off > 0) - (off < 0)) : ((off > 0) - (off < 0));
            if (inside) {
                CHECK(hs.rc_command[axis] == 0.0f, "BF rc_command exactly zero at center");
            } else {
                CHECK(((hs.rc_command[axis] > 0.0f) == (rc_sign > 0)) &&
                          (hs.rc_command[axis] < 0.0f) == (rc_sign < 0),
                      "BF rc_command sign follows stick");
            }
#endif
            fc_destroy(c);
        }
    }
}

/* Говер с нейтральными стиками: все моторы равны, вращения нет. */
static void test_hover_no_rotation(void) {
    fc_config cfg = make_cfg();
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "hover create");
    if (!c)
        return;
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    arm(c, &t);
    run_rc(c, &t, 1253u, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
           400u, &out);
    CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED, "hover armed");
    for (int j = 1; j < 4; j++) {
        CHECK(NEAR(out.motor_cmd[j], out.motor_cmd[0], 0.006f),
              "hover motors symmetric (no rotation)");
    }
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    bf_host_state hs;
    memset(&hs, 0, sizeof(hs));
    bf_host_get_state(&hs);
    CHECK(hs.rc_command[0] == 0.0f && hs.rc_command[1] == 0.0f && hs.rc_command[2] == 0.0f,
          "hover BF rc_command roll/pitch/yaw exactly zero");
#endif
    fc_destroy(c);
}

/* T-190: прогон с заданными DShot telemetry eRPM (contract order). */
static void run_rc_esc(fc_ctx *c, uint64_t *tick, uint16_t thr, const float erpm[4], uint64_t n,
                       fc_outputs *out) {
    fc_rc_input rc;
    memset(&rc, 0, sizeof(rc));
    for (int i = 0; i < 16; i++)
        rc.rc_us[i] = FC_PARITY_RC_CENTER_US;
    rc.rc_us[2] = thr;
    rc.rc_us[4] = 2000u;
    rc.channel_count = 16u;
    fc_set_rc(c, &rc);
    for (uint64_t i = 0; i < n; i++) {
        fc_sensors s;
        memset(&s, 0, sizeof(s));
        s.tick = *tick;
        s.accel_m_s2.z = 9.80665f;
        s.vbat_v = 22.2f;
        s.ibat_a = 1.0f;
        s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                       FC_SENSOR_VALID_IBAT;
        for (int m = 0; m < 4; m++)
            s.esc_erpm[m] = erpm ? erpm[m] : 0.0f;
        fc_step(c, &s, out);
        (*tick)++;
    }
}

/* T-190: единый контракт motor_cmd/dshot/motor_rpm (граничные значения).
 * telemetry off -> motor_rpm == 0 у обоих; on -> eRPM / pole_pairs. */
static void test_dshot_motor_contract(void) {
    static const uint16_t us_table[] = {1000u, 1050u, 1051u, 1239u, 1253u, 1500u, 2000u};
    const float erpm[4] = {35000.0f, 42000.0f, 0.0f, 49000.0f};
    const float pp = 7.0f;
    for (unsigned k = 0; k < sizeof(us_table) / sizeof(us_table[0]); k++) {
        const uint16_t us = us_table[k];
        fc_config cfg = make_cfg();
        cfg.enable_dshot_telemetry = 0u;
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "T-190 dshot create");
        if (!c)
            continue;
        uint64_t t = 0u;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        arm(c, &t);
        run_rc_esc(c, &t, us, erpm, 600u, &out);
        for (int m = 0; m < 4; m++) {
            CHECK(out.motor_cmd[m] >= 0.0f && out.motor_cmd[m] <= 1.0f,
                  "T-190 motor_cmd in [0,1]");
            CHECK(out.motor_rpm[m] == 0.0f, "T-190 telemetry off -> motor_rpm == 0");
            uint16_t expect =
                out.motor_cmd[m] > 0.0f ? (uint16_t)(out.motor_cmd[m] * 2047.0f + 0.5f) : 0u;
            if (expect > 2047u)
                expect = 2047u;
            CHECK(out.dshot[m] == expect, "T-190 dshot == round(motor_cmd*2047)");
        }
        CHECK(NEAR(out.motor_cmd[0], fc_parity_throttle_unit(us), 0.012f),
              "T-190 motor_cmd matches common throttle map");
        /* Границы: idle ~0.070 (dshot 143), полный газ ~1.0 (dshot 2047). */
        if (us == 1000u) {
            CHECK(NEAR(out.motor_cmd[0], 0.070f, 0.004f), "T-190 idle boundary 0.070");
            CHECK(out.dshot[0] >= 141u && out.dshot[0] <= 146u, "T-190 idle dshot ~143");
        }
        if (us == 2000u) {
            CHECK(NEAR(out.motor_cmd[0], 1.0f, 0.003f), "T-190 full throttle boundary 1.0");
            CHECK(out.dshot[0] >= 2040u && out.dshot[0] <= 2047u,
                  "T-190 full throttle dshot boundary (BF int16 PWM tolerance)");
        }
        fc_destroy(c);
    }

    /* DShot telemetry включена: motor_rpm = eRPM / pole_pairs (у обоих). */
    {
        fc_config cfg = make_cfg();
        cfg.enable_dshot_telemetry = 1u;
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "T-190 dshot telemetry create");
        if (c) {
            uint64_t t = 0u;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            arm(c, &t);
            run_rc_esc(c, &t, 1253u, erpm, 1200u, &out);
            for (int m = 0; m < 4; m++) {
                const float want = erpm[m] / pp;
                const float tol = 120.0f + 0.03f * want;
                const float diff = out.motor_rpm[m] - want;
                CHECK(diff <= tol && -diff <= tol,
                      "T-190 telemetry on -> motor_rpm ~ eRPM / pole_pairs");
                CHECK(out.motor_rpm[m] == 0.0f || out.motor_rpm[m] > 0.0f,
                      "T-190 motor_rpm non-negative");
            }
            fc_destroy(c);
        }
    }
}

/* T-190: GYRO_OVERFLOW / статус 0x95: насыщение FSR > 0.98 -> флаг,
 * latch ~50 мс, отсутствие ложного флага в обычном полёте. */
static void test_gyro_overflow(void) {
    const float deg_to_rad = 0.017453292519943295f;
    const float over = 1980.0f * deg_to_rad; /* > 0.98*2000 dps = 1960 dps */
    fc_config cfg = make_cfg();
    cfg.imu.gyro_fsr_dps = 2000.0f;
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "T-190 overflow create");
    if (!c)
        return;
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    arm(c, &t);
    fc_rc_input rc;
    memset(&rc, 0, sizeof(rc));
    for (int i = 0; i < 16; i++)
        rc.rc_us[i] = FC_PARITY_RC_CENTER_US;
    rc.rc_us[2] = 1253u;
    rc.rc_us[4] = 2000u;
    rc.channel_count = 16u;
    fc_set_rc(c, &rc);
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.valid_mask =
        FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;

    /* Обычный полёт (100 dps): флага overflow быть не должно. */
    for (int i = 0; i < 800; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = 100.0f * deg_to_rad;
        fc_step(c, &s, &out);
    }
    CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) == 0u,
          "T-190 normal flight has no GYRO_OVERFLOW");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    CHECK(bf_host_gyro_overflow_detected() == 0, "T-190 BF internal overflow clear in normal flight");
#endif

    /* T-204: короткий контактный пик крэша на клампе max_rate_rad_s=40 рад/с
     * (2291.8 dps > 0.98*FSR) длительностью 1/2/9 тиков (125..1125 мкс),
     * затем спад до 338 dps (как в логах acro_7/axes_7), не должен ставить
     * latch ни в одной сборке; пик на границе respawn — тоже. */
    {
        const float crash_peak = 40.0f;
        const float post_spike = 5.9f;
        static const int short_ticks[3] = {1, 2, 9};
        for (int k = 0; k < 3; k++) {
            s.gyro_rad_s.x = 0.0f;
            s.gyro_rad_s.y = 0.0f;
            s.gyro_rad_s.z = 0.0f;
            for (int i = 0; i < short_ticks[k]; i++) {
                s.tick = t++;
                s.gyro_rad_s.x = crash_peak;
                s.gyro_rad_s.y = crash_peak;
                fc_step(c, &s, &out);
            }
            for (int i = 0; i < 160; i++) {
                s.tick = t++;
                s.gyro_rad_s.x = post_spike;
                s.gyro_rad_s.y = 0.0f;
                s.gyro_rad_s.z = 0.0f;
                fc_step(c, &s, &out);
            }
            CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) == 0u,
                  "T-204 short crash/clamp spike does not set GYRO_OVERFLOW");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
            CHECK(bf_host_gyro_overflow_detected() == 0,
                  "T-204 BF internal overflow clear after short crash spike");
#endif
        }
        /* Граница respawn: fc_on_respawn + короткий пик сразу после него. */
        CHECK(fc_on_respawn(c) == 1, "T-204 fc_on_respawn returns 1");
        for (int i = 0; i < 2; i++) {
            s.tick = t++;
            s.gyro_rad_s.x = crash_peak;
            s.gyro_rad_s.y = 0.0f;
            s.gyro_rad_s.z = 0.0f;
            fc_step(c, &s, &out);
        }
        for (int i = 0; i < 160; i++) {
            s.tick = t++;
            s.gyro_rad_s.x = 0.0f;
            s.gyro_rad_s.y = 0.0f;
            s.gyro_rad_s.z = 0.0f;
            fc_step(c, &s, &out);
        }
        CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) == 0u,
              "T-204 respawn-boundary short spike does not set GYRO_OVERFLOW");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
        CHECK(bf_host_gyro_overflow_detected() == 0,
              "T-204 BF internal overflow clear after respawn-boundary spike");
#endif
    }

    /* Насыщение: флаг статуса и внутренний BF latch. */
    for (int i = 0; i < 120; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = over;
        s.gyro_rad_s.y = 0.0f;
        s.gyro_rad_s.z = 0.0f;
        fc_step(c, &s, &out);
    }
    CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) != 0u,
          "T-190 saturated gyro sets FC_STATUS_GYRO_OVERFLOW (0x95 bit7)");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    CHECK(bf_host_gyro_overflow_detected() == 1,
          "T-190 BF internal gyroOverflowDetected synced with status");
#endif

    /* Возврат в норму: latch живёт 50 мс, затем снимается. */
    for (int i = 0; i < 280; i++) { /* 35 мс < 50 мс */
        s.tick = t++;
        s.gyro_rad_s.x = 0.0f;
        fc_step(c, &s, &out);
    }
    CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) != 0u,
          "T-190 overflow latch holds before 50 ms");
    for (int i = 0; i < 360; i++) { /* ещё 45 мс, суммарно 80 мс */
        s.tick = t++;
        s.gyro_rad_s.x = 0.0f;
        fc_step(c, &s, &out);
    }
    CHECK((out.status_flags & FC_STATUS_GYRO_OVERFLOW) == 0u,
          "T-190 overflow latch clears after >50 ms below reset");
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    CHECK(bf_host_gyro_overflow_detected() == 0,
          "T-190 BF internal overflow clears after 50 ms");
#endif
    fc_destroy(c);
}

#if defined(MT_FC_BACKEND_BETAFLIGHT)
/* T-190: trim AETR-маппинг (roll/pitch/yaw, throttle без trim) и deadband. */
static void test_bf_trim_and_crsf(void) {
    bf_host_parity_cfg def;
    memset(&def, 0, sizeof(def));
    bf_host_parity_readback(&def);
    fc_config cfg = make_cfg();
    fc_ctx *c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "T-190 trim create");
    if (!c)
        return;
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    arm(c, &t);

    bf_host_parity_cfg tr = def;
    tr.rc_trim_us[0] = 10.0f;
    tr.rc_trim_us[1] = -10.0f;
    tr.rc_trim_us[2] = 10.0f;
    bf_host_parity_apply(&tr);
    run_rc(c, &t, 1000u, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
           400u, &out);
    bf_host_state hs;
    memset(&hs, 0, sizeof(hs));
    bf_host_get_state(&hs);
    printf("T-190 BF trim rc_command roll=%+.4f pitch=%+.4f yaw=%+.4f\n", hs.rc_command[0],
           hs.rc_command[1], hs.rc_command[2]);
    CHECK(hs.rc_command[0] > 0.0f, "T-190 trim roll +10 us -> positive roll command");
    CHECK(hs.rc_command[1] < 0.0f, "T-190 trim pitch -10 us -> negative pitch command");
    CHECK(hs.rc_command[2] < 0.0f, "T-190 trim yaw (ch3) +10 us -> yaw trim[2] (inverted)");

    /* trim[0] не должен протекать в yaw (старый индекс ch<3?ch:0). */
    bf_host_parity_cfg tr2 = def;
    tr2.rc_trim_us[0] = 20.0f;
    bf_host_parity_apply(&tr2);
    run_rc(c, &t, 1000u, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
           400u, &out);
    memset(&hs, 0, sizeof(hs));
    bf_host_get_state(&hs);
    CHECK(hs.rc_command[0] > 0.0f, "T-190 roll trim only -> roll nonzero");
    CHECK(hs.rc_command[2] == 0.0f, "T-190 roll trim does not leak into yaw");
    CHECK(hs.rc_data[3] >= 995u && hs.rc_data[3] <= 1005u,
          "T-190 roll trim does not affect throttle channel");

    /* Trim +2 мкс попадает в deadband -> нулевая команда. */
    bf_host_parity_cfg tr3 = def;
    tr3.rc_trim_us[0] = 2.0f;
    bf_host_parity_apply(&tr3);
    run_rc(c, &t, 1000u, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US, FC_PARITY_RC_CENTER_US,
           400u, &out);
    memset(&hs, 0, sizeof(hs));
    bf_host_get_state(&hs);
    CHECK(hs.rc_command[0] == 0.0f, "T-190 trim+2 us inside deadband -> zero");

    /* CRSF 11-bit: roundtrip 1000..2000 мкс в пределах 1 мкс. */
    int max_err = 0;
    for (unsigned us = 1000u; us <= 2000u; us++) {
        const uint16_t raw = bf_host_crsf_encode_us((uint16_t)us);
        const uint16_t dec = bf_host_crsf_decode_us(raw);
        CHECK(raw < 2048u, "T-190 CRSF raw 11-bit");
        const int err = (int)dec - (int)us;
        const int aerr = err < 0 ? -err : err;
        if (aerr > max_err)
            max_err = aerr;
    }
    printf("T-190 CRSF 11-bit roundtrip max error = %d us (quantum ~0.625 us)\n", max_err);
    CHECK(max_err <= 1, "T-190 CRSF 11-bit quantization error <= 1 us");

    bf_host_parity_apply(&def);
    fc_destroy(c);
}
#endif

int main(void) {
    test_throttle_table();
    test_centers();
    test_hover_no_rotation();
    test_dshot_motor_contract();
    test_gyro_overflow();
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    test_bf_trim_and_crsf();
#endif
    printf("rc_center_throttle backend=%s checks=%d fails=%d\n", BACKEND_NAME, checks, fails);
    return fails ? 1 : 0;
}

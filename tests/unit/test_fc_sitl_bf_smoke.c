/* SPDX-License-Identifier: MIT */
/* test_fc_sitl_bf_smoke.c — тесты desktop-бэкенда Betaflight 4.5.1
 * (MT_FC_BACKEND=betaflight, ADR-025 / T-008, срез 2).
 *
 * Проверяется реальный цикл управления Betaflight в fc_step (8 кГц):
 *  - ABI/version/validate_config, lifecycle, 0 аллокаций в тике;
 *  - ARM по AUX1 (реальные arming-проверки Betaflight: RXLOSS/Boot grace,
 *    порог BOXARM 1700 мкс, latch ARM_SWITCH) и DISARM;
 *  - реакция моторов на газ (dshot/motor_cmd > 0, рост с газом);
 *  - порядок моторов FR,RL,FL,RR и знаки осей ADR-024 (стики roll/pitch/
 *    yaw и гироскоп — обратная связь);
 *  - детерминизм: два независимых прогона 2×8000 тиков дают одинаковый
 *    fc_state_hash;
 *  - безопасный DISARM при рассинхроне тика;
 *  - заглушки MSP/CLI/Blackbox/OSD (T-010+).
 */
#include "mt_api/fc_sitl.h"
#include "imu_semantics.h"
/* T-131: приватные заголовки host-HAL (публичный контракт не меняется). */
#include "../../src/fc_sitl/bf_host/bf_host.h"
#include "../../src/fc_sitl/bf_host/fc_parity_bf_defaults.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* T-017: asm-метка lrintf обходит UCRT dllimport (__imp_lrintf) и адресует
 * шим fc_sitl_bf (bf_libm_shim.c). */
#if defined(_MSC_VER) && defined(_WIN32)
#if defined(_M_IX86)
/* T-178: в COFF x86 C-имена получают ведущее подчёркивание (_lrintf),
 * поэтому asm-метка на 32-разрядной сборке должна совпадать с ним. */
long bf_lrintf_shim(float) __asm__("_lrintf");
#else
long bf_lrintf_shim(float) __asm__("lrintf");
#endif
#endif

/* host-HAL шимы (bf_libm_shim.c / bf_host_clock.c), A-006. */
extern uint64_t bf_host_tick(void);
extern uint32_t bf_host_time_us(void);
extern uint32_t micros(void);
extern uint32_t millis(void);
extern uint32_t getCycleCounter(void);
extern uint32_t clockMicrosToCycles(uint32_t us);
extern int32_t clockCyclesToMicros(int32_t clockCycles);
extern float clockCyclesToMicrosf(int32_t clockCycles);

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

static fc_config make_cfg(void) {
    fc_config c;
    memset(&c, 0, sizeof(c));
    c.struct_size = (uint32_t)sizeof(c);
    c.abi_version = FC_SITL_ABI_VERSION;
    c.master_seed = 12345u;
    c.profile = (uint8_t)FC_PROFILE_HIGH;
    c.gyro_model = (uint8_t)FC_GYRO_IDEAL;
    c.imu_mode = (uint8_t)FC_IMU_EXTERNAL;
    c.loop_rate_hz = (uint16_t)FC_LOOP_8K;
    c.imu.odr_hz = 8000u;
    c.imu.gyro_fsr_dps = 2000.0f;
    c.imu.accel_fsr_g = 16.0f;
    c.imu.temperature_c = 25.0f;
    c.osd.mode = (uint8_t)FC_OSD_MODE_MAX7456;
    c.osd.cols = (uint8_t)FC_OSD_COLS;
    c.osd.rows = (uint8_t)FC_OSD_ROWS;
    c.osd.video_system = (uint8_t)FC_VIDEO_PAL;
    c.osd.framerate_hz = 12u;
    c.bb.enabled = 1u;
    c.bb.device = (uint8_t)FC_BB_DEVICE_FLASH;
    c.bb.flash_kb = 16384u;
    c.msp.rx_ring = (uint16_t)FC_MSP_RX_RING_DEFAULT;
    c.msp.tx_ring = (uint16_t)FC_MSP_TX_RING_DEFAULT;
    c.rx.proto = (uint8_t)FC_RX_CRSF;
    c.rx.channel_count = 16u;
    c.board.cell_count = 6u;
    c.board.motor_pole_pairs = 7u;
    c.board.flash_size_mb = 16u;
    return c;
}

static fc_rc_input make_rc(uint16_t thr, uint16_t roll, uint16_t pitch, uint16_t yaw,
                           uint16_t aux) {
    fc_rc_input r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 16; i++)
        r.rc_us[i] = 1500u;
    r.rc_us[0] = roll;
    r.rc_us[1] = pitch;
    r.rc_us[2] = thr;
    r.rc_us[3] = yaw;
    r.rc_us[4] = aux;
    r.channel_count = 16u;
    return r;
}

static fc_sensors make_sensors(uint64_t tick, float gx, float gy, float gz) {
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.tick = tick;
    s.gyro_rad_s.x = gx;
    s.gyro_rad_s.y = gy;
    s.gyro_rad_s.z = gz;
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 5.0f;
    s.valid_mask =
        FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;
    return s;
}

static void run_ticks(fc_ctx *c, uint64_t *t, const fc_rc_input *rc, float gx, float gy, float gz,
                      uint64_t n, fc_outputs *out) {
    if (rc)
        fc_set_rc(c, rc);
    for (uint64_t i = 0; i < n; i++) {
        fc_sensors s = make_sensors(*t, gx, gy, gz);
        fc_step(c, &s, out);
        (*t)++;
    }
}

static float moment_roll(const fc_outputs *o) {
    return (o->motor_cmd[1] + o->motor_cmd[2]) - (o->motor_cmd[0] + o->motor_cmd[3]);
}

static float moment_pitch(const fc_outputs *o) {
    return (o->motor_cmd[0] + o->motor_cmd[2]) - (o->motor_cmd[1] + o->motor_cmd[3]);
}

static float moment_yaw(const fc_outputs *o) {
    return (o->motor_cmd[0] + o->motor_cmd[1]) - (o->motor_cmd[2] + o->motor_cmd[3]);
}

static int outputs_finite(const fc_outputs *o) {
    for (int i = 0; i < 4; i++) {
        if (!isfinite(o->motor_cmd[i]) || !isfinite(o->motor_rpm[i]))
            return 0;
        if (o->motor_cmd[i] < 0.0f || o->motor_cmd[i] > 1.0f)
            return 0;
        if (o->dshot[i] > 2047u)
            return 0;
    }
    return isfinite(o->vbat_v) && isfinite(o->ibat_a);
}

/* ARM: 5000 тиков ожидания сброса RXLOSS (recovery ~0.5 c) + AUX1 высокий,
 * затем газ. Возвращает 1, если Betaflight реально вооружился. */
static int arm_and_throttle(fc_ctx *c, uint64_t *t, uint16_t thr, fc_outputs *out) {
    fc_outputs tmp;
    memset(&tmp, 0, sizeof(tmp));
    fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
    run_ticks(c, t, &rc, 0.0f, 0.0f, 0.0f, 5000u, &tmp);
    rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
    run_ticks(c, t, &rc, 0.0f, 0.0f, 0.0f, 500u, &tmp);
    int armed = (tmp.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED);
    rc = make_rc(thr, 1500u, 1500u, 1500u, 2000u);
    run_ticks(c, t, &rc, 0.0f, 0.0f, 0.0f, 500u, &tmp);
    if (out)
        *out = tmp;
    return armed && (tmp.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED);
}

/* Сценарий детерминизма: 8000 тиков с реалистичным ARM/газом/гироскопом. */
static uint64_t run_det_sequence(int *armed_seen, int *motor_nonzero_seen) {
    fc_config cfg = make_cfg();
    fc_ctx *c = fc_create(&cfg, NULL);
    if (!c) {
        *armed_seen = 0;
        *motor_nonzero_seen = 0;
        return 0u;
    }
    uint64_t t = 0;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    *armed_seen = 0;
    *motor_nonzero_seen = 0;

    fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
    run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 5000u, &out);
    rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
    run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
    if (out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED)
        *armed_seen = 1;
    rc = make_rc(1600u, 1500u, 1500u, 1500u, 2000u);
    run_ticks(c, &t, &rc, 0.2f, -0.1f, 0.15f, 1000u, &out);
    if (out.motor_cmd[0] > 0.0f)
        *motor_nonzero_seen = 1;
    rc = make_rc(1600u, 1650u, 1400u, 1650u, 2000u);
    run_ticks(c, &t, &rc, 0.0f, 0.2f, -0.2f, 1500u, &out);
    if (!outputs_finite(&out)) {
        *armed_seen = 0;
    }

    uint64_t h = fc_state_hash(c);
    fc_destroy(c);
    return h;
}

static int g_alloc_calls = 0;
static int g_free_calls = 0;
static int g_alloc_in_tick = 0;
static int g_in_tick = 0;

static void *smoke_alloc(void *ctx, size_t size, size_t align) {
    (void)ctx;
    (void)align;
    g_alloc_calls++;
    if (g_in_tick)
        g_alloc_in_tick++;
    return malloc(size);
}

static void smoke_free(void *ctx, void *ptr) {
    (void)ctx;
    g_free_calls++;
    if (g_in_tick)
        g_alloc_in_tick++;
    free(ptr);
}

/* T-003-esc_simulation_bluejay: enable_dshot_telemetry + enable_rpm_filter на
 * уровне фасада FC (игровые app/web включают их по умолчанию): eRPM доходит до
 * bidir DShot telemetry, RPM/фильтр активны, порядок моторов BF↔контракт верен. */
static void test_dshot_telemetry_flags(void) {
    printf("-- T-003: enable_dshot_telemetry + enable_rpm_filter (poles 7/6) --\n");
    static const float erpm[4] = { 35000.0f, 42000.0f, 28000.0f, 49000.0f };
    static const uint8_t pairs[2] = { 7u, 6u };
    for (int k = 0; k < 2; k++) {
        fc_config c2 = make_cfg();
        c2.osd.mode = (uint8_t)FC_OSD_MODE_NONE;
        c2.bb.enabled = 0u;
        c2.enable_dshot_telemetry = 1u;
        c2.enable_rpm_filter = 1u;
        c2.board.motor_pole_pairs = pairs[k];
        fc_ctx *c = fc_create(&c2, NULL);
        CHECK(c != NULL, "dshot flags: create");
        if (!c)
            continue;
        uint64_t t = 0;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
        for (int phase = 0; phase < 3; phase++) {
            if (phase == 1)
                rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
            if (phase == 2)
                rc = make_rc(1500u, 1500u, 1500u, 1500u, 2000u);
            fc_set_rc(c, &rc);
            const uint64_t n = phase == 0 ? 5000u : 500u;
            for (uint64_t i = 0; i < n; i++) {
                fc_sensors s = make_sensors(t, 0.0f, 0.0f, 0.0f);
                for (int m = 0; m < 4; m++)
                    s.esc_erpm[m] = erpm[m];
                s.valid_mask |= FC_SENSOR_VALID_RPM;
                fc_step(c, &s, &out);
                t++;
            }
        }
        CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED, "dshot flags: armed");
        bf_host_state hs;
        memset(&hs, 0, sizeof(hs));
        bf_host_get_state(&hs);
        CHECK(hs.dshot_telemetry_active == 1u, "dshot flags: isDshotTelemetryActive");
        CHECK(hs.rpm_filter_enabled == 1u, "dshot flags: RPM filter enabled");
        for (int i = 0; i < 4; i++) {
            /* esc_erpm[i] контракта -> BF-мотор bf_to_contract[i] -> обратно
             * в out.motor_rpm[i] (тот же контрактный индекс). */
            const float want = erpm[i] / (float)pairs[k];
            CHECK(fabsf(out.motor_rpm[i] - want) <= 30.0f + 0.015f * want,
                  "dshot flags: motor_rpm[i] = eRPM/pairs in contract order");
        }
        fc_destroy(c);
    }
}

int main(void) {
    printf("== fc_sitl_bf loop test (Betaflight 4.5.1 desktop host-HAL, T-008) ==\n");

    CHECK(fc_abi_version() == FC_SITL_ABI_VERSION, "abi_version == FC_SITL_ABI_VERSION");
    const char *ver = fc_version_string();
    CHECK(ver != NULL, "version string non-null");
    if (ver) {
        CHECK(strstr(ver, "Betaflight 4.5.1") != NULL, "version mentions Betaflight 4.5.1");
        CHECK(strstr(ver, "desktop host-HAL") != NULL, "version mentions desktop host-HAL");
    }

    /* ---- host-HAL lrintf-шим (A-006): half-to-even, отрицательные, границы ---- */
    {
#if defined(_MSC_VER) && defined(_WIN32)
        long (*volatile lr)(float) = bf_lrintf_shim;
#else
        long (*volatile lr)(float) = lrintf;
#endif
        CHECK(lr(0.0f) == 0L, "lrintf 0 -> 0");
        CHECK(lr(0.4f) == 0L, "lrintf 0.4 -> 0");
        CHECK(lr(0.5f) == 0L, "lrintf 0.5 half-to-even -> 0");
        CHECK(lr(1.5f) == 2L, "lrintf 1.5 half-to-even -> 2");
        CHECK(lr(2.5f) == 2L, "lrintf 2.5 half-to-even -> 2");
        CHECK(lr(3.5f) == 4L, "lrintf 3.5 half-to-even -> 4");
        CHECK(lr(1.4f) == 1L, "lrintf 1.4 -> 1");
        CHECK(lr(1.6f) == 2L, "lrintf 1.6 -> 2");
        CHECK(lr(-0.4f) == 0L, "lrintf -0.4 -> 0");
        CHECK(lr(-0.5f) == 0L, "lrintf -0.5 half-to-even -> 0");
        CHECK(lr(-1.5f) == -2L, "lrintf -1.5 half-to-even -> -2");
        CHECK(lr(-2.5f) == -2L, "lrintf -2.5 half-to-even -> -2");
        CHECK(lr(-3.5f) == -4L, "lrintf -3.5 half-to-even -> -4");
        CHECK(lr(-1.6f) == -2L, "lrintf -1.6 -> -2");
        CHECK(lr(2147483520.0f) == 2147483520L, "lrintf max float32 <= INT32_MAX");
        CHECK(lr(-2147483520.0f) == -2147483520L, "lrintf min float32 >= INT32_MIN");
        CHECK(lr(3.0e9f) == 0L, "lrintf out of int32 range (+) -> 0");
        CHECK(lr(-3.0e9f) == 0L, "lrintf out of int32 range (-) -> 0");
        CHECK(lr(NAN) == 0L, "lrintf NaN -> 0");
    }

    char err[128];
    fc_config cfg = make_cfg();
    CHECK(fc_validate_config(&cfg, err, sizeof(err)) == 0, "validate valid cfg");
    CHECK(err[0] == '\0', "valid cfg no error text");
    CHECK(fc_validate_config(NULL, err, sizeof(err)) == -1, "validate NULL cfg");
    fc_config bad = cfg;
    bad.struct_size = (uint32_t)sizeof(bad) - 4u;
    CHECK(fc_validate_config(&bad, err, sizeof(err)) == -1, "validate bad struct_size");
    bad = cfg;
    bad.abi_version = FC_SITL_ABI_VERSION + 1u;
    CHECK(fc_validate_config(&bad, err, sizeof(err)) == -1, "validate bad abi_version");
    bad = cfg;
    bad.loop_rate_hz = 3000u;
    CHECK(fc_validate_config(&bad, err, sizeof(err)) == -1, "validate bad loop_rate_hz");
    CHECK(fc_create(&bad, NULL) == NULL, "create rejects invalid cfg");

    /* ---- lifecycle + allocator + заглушки ---- */
    {
        mt_alloc al;
        memset(&al, 0, sizeof(al));
        al.alloc = smoke_alloc;
        al.free = smoke_free;
        g_alloc_calls = 0;
        g_free_calls = 0;
        fc_ctx *c = fc_create(&cfg, &al);
        CHECK(c != NULL, "fc_create");
        if (c) {
            CHECK(g_alloc_calls == 1, "alloc called once in create");
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            g_in_tick = 1;
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 100u, &out);
            g_in_tick = 0;
            /* Виртуальные часы: getCycleCounter/clock* — намеренные 1-мкс псевдо-циклы (A-006). */
            CHECK(getCycleCounter() == (uint32_t)(bf_host_tick() * 125u),
                  "getCycleCounter = tick*125 (1-us pseudo-cycles)");
            CHECK(micros() == bf_host_time_us(), "micros == bf_host_time_us");
            CHECK(micros() == getCycleCounter(), "micros == getCycleCounter");
            CHECK(millis() == (uint32_t)((bf_host_tick() * 125u) / 1000u), "millis = micros/1000");
            CHECK(clockMicrosToCycles(1234u) == 1234u, "clockMicrosToCycles 1:1 us");
            CHECK(clockCyclesToMicros(1234) == 1234, "clockCyclesToMicros 1:1 us");
            CHECK(clockCyclesToMicrosf(-1234) == -1234.0f, "clockCyclesToMicrosf 1:1 us");
            CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_DISARMED, "disarmed initially");
            for (int i = 0; i < 4; i++) {
                CHECK(out.motor_cmd[i] == 0.0f, "disarmed motor_cmd == 0");
                CHECK(out.dshot[i] == 0u, "disarmed dshot == 0");
            }
            CHECK(outputs_finite(&out), "outputs finite disarmed");
            CHECK(fc_blackbox_size(c) == 0u, "blackbox_size == 0");
            CHECK(fc_blackbox_capacity(c) == 16384u * 1024u, "blackbox_capacity from flash_kb");
            CHECK(fc_blackbox_read(c, NULL, 0) == 0u, "blackbox_read == 0");
            CHECK(fc_msp_rx(c, NULL, 0) == 0u, "msp_rx == 0");
            CHECK(fc_msp_tx_pending(c) == 0u, "msp_tx_pending == 0");
            const fc_osd_frame *osd = fc_osd_get(c);
            CHECK(osd != NULL, "osd frame present when mode != NONE");
            size_t fsz = 0;
            const uint8_t *font = fc_osd_font(c, &fsz);
            CHECK(font != NULL && fsz == FC_OSD_FONT_BYTES, "osd font size");
            fc_stats st;
            fc_get_stats(c, &st);
            CHECK(st.loop_rate_hz == 8000u, "stats loop_rate_hz");
            g_in_tick = 1;
            fc_reset(c, &cfg);
            g_in_tick = 0;
            CHECK(g_alloc_in_tick == 0, "zero allocations inside fc_step/fc_reset");
            fc_destroy(c);
            CHECK(g_free_calls == 1, "free called once in destroy");
        }
    }

    /* ---- ARM/DISARM, газ, motor order/dshot ---- */
    {
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "arm loop create");
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            int armed = arm_and_throttle(c, &t, 1500u, &out);
            CHECK(armed, "armed by AUX1 after RXLOSS recovery");
            CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED, "flight_mode ARMED");
            CHECK((out.status_flags & FC_STATUS_ARMED) != 0u, "status ARMED set");
            CHECK(out.loop_rate_hz == 8u, "loop_rate_hz == 8 kHz");
            CHECK(out.arming_flags == 0u, "arming disable flags cleared");
            float avg = 0.0f;
            for (int i = 0; i < 4; i++) {
                avg += out.motor_cmd[i];
                CHECK(out.motor_cmd[i] > 0.0f, "armed motor_cmd > 0");
                CHECK((float)out.dshot[i] > 0.0f, "armed dshot > 0");
            }
            avg *= 0.25f;
            CHECK(avg > 0.3f && avg < 0.7f, "armed throttle ~0.5 at 1500 us");

            /* рост газа -> рост моторов */
            fc_rc_input rc = make_rc(1800u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
            float avg_hi =
                0.25f * (out.motor_cmd[0] + out.motor_cmd[1] + out.motor_cmd[2] + out.motor_cmd[3]);
            CHECK(avg_hi > avg + 0.15f, "motor_cmd grows with throttle");
            for (int i = 0; i < 4; i++) {
                uint16_t expect = (uint16_t)((int)(out.motor_cmd[i] * 2047.0f + 0.5f));
                CHECK(out.dshot[i] == expect, "dshot matches motor_cmd mapping");
            }
            CHECK(outputs_finite(&out), "armed outputs finite");

            /* DISARM по AUX1 низкому: моторы 0 */
            rc = make_rc(1800u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 200u, &out);
            CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_DISARMED, "disarmed after AUX low");
            for (int i = 0; i < 4; i++) {
                CHECK(out.motor_cmd[i] == 0.0f, "disarm motor_cmd == 0");
                CHECK(out.dshot[i] == 0u, "disarm dshot == 0");
            }

            /* Рассинхрон тика: безопасный DISARM + arm_lock до AUX low */
            armed = arm_and_throttle(c, &t, 1500u, &out);
            CHECK(armed, "re-armed after disarm");
            fc_sensors jump = make_sensors(t + 1000u, 0.0f, 0.0f, 0.0f);
            fc_outputs outj;
            memset(&outj, 0, sizeof(outj));
            fc_step(c, &jump, &outj);
            CHECK(outj.flight_mode == (uint8_t)FC_FLIGHT_MODE_DISARMED, "resync -> DISARMED");
            for (int i = 0; i < 4; i++)
                CHECK(outj.motor_cmd[i] == 0.0f, "resync motors 0");
            t = t + 1001u;
            rc = make_rc(1500u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 100u, &outj);
            CHECK(outj.flight_mode == (uint8_t)FC_FLIGHT_MODE_DISARMED,
                  "arm_lock blocks rearm while AUX high");
            /* T-250: свежий старт/новый полёт — fc_reset инициализирует
             * arm_lock=0 (как fc_create/web rt_build_scene), поэтому ARM по
             * AUX1 high на старте работает без ручного low->high. */
            fc_reset(c, &cfg);
            t = 0;
            rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 6000u, &outj);
            CHECK(outj.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED,
                  "fresh flight: AUX1 high at start arms after fc_reset");
            fc_destroy(c);
        }
    }

    /* ---- физические знаки осей (ADR-024) ---- */
    {
        /* roll: стик вправо (A=1700) -> левые моторы больше (moment_roll > 0) */
        fc_ctx *c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "axis roll arm");
            fc_rc_input rc = make_rc(1500u, 1700u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
            CHECK(moment_roll(&out) > 0.10f, "roll stick right -> left motors higher");
            CHECK(outputs_finite(&out), "roll stick finite");
            fc_destroy(c);
        }
        /* pitch: стик (E=1700) -> нос вниз, задняя пара больше (moment_pitch < 0);
         * T-092/1b: канал PITCH без инверсии, как нативный Betaflight/пульт. */
        c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "axis pitch arm");
            fc_rc_input rc = make_rc(1500u, 1500u, 1700u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
            CHECK(moment_pitch(&out) < -0.10f,
                  "pitch stick high -> rear motors higher (nose down)");
            CHECK(outputs_finite(&out), "pitch stick finite");
            fc_destroy(c);
        }
        /* yaw: стик (R=1700) -> FR+RL больше (spin_dir +1,+1,-1,-1) */
        c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "axis yaw arm");
            fc_rc_input rc = make_rc(1500u, 1500u, 1500u, 1700u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
            CHECK(moment_yaw(&out) > 0.05f, "yaw stick right -> FR+RL higher");
            CHECK(outputs_finite(&out), "yaw stick finite");
            fc_destroy(c);
        }
        /* gyro roll +1 рад/с (FRD: правый борт вниз) -> коррекция -roll */
        c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "gyro roll arm");
            fc_rc_input rc = make_rc(1500u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 1.0f, 0.0f, 0.0f, 400u, &out);
            CHECK(moment_roll(&out) < -0.05f, "gyro roll + -> negative roll correction");
            CHECK(outputs_finite(&out), "gyro roll finite");
            fc_destroy(c);
        }
        /* gyro pitch +1 (FRD: нос вверх) -> коррекция -pitch */
        c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "gyro pitch arm");
            fc_rc_input rc = make_rc(1500u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 1.0f, 0.0f, 400u, &out);
            CHECK(moment_pitch(&out) < -0.05f, "gyro pitch + -> negative pitch correction");
            CHECK(outputs_finite(&out), "gyro pitch finite");
            fc_destroy(c);
        }
        /* gyro yaw +1 (FRD: по часовой сверху) -> коррекция -yaw */
        c = fc_create(&cfg, NULL);
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            CHECK(arm_and_throttle(c, &t, 1500u, &out), "gyro yaw arm");
            fc_rc_input rc = make_rc(1500u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 1.0f, 400u, &out);
            CHECK(moment_yaw(&out) < -0.02f, "gyro yaw + -> negative yaw correction");
            CHECK(outputs_finite(&out), "gyro yaw finite");
            fc_destroy(c);
        }
    }

    /* ---- профили 2/4 кГц создаются и шагают ---- */
    {
        fc_config c4 = make_cfg();
        c4.loop_rate_hz = (uint16_t)FC_LOOP_4K;
        unsigned hz4;
        fc_ctx *c = fc_create(&c4, NULL);
        CHECK(c != NULL, "create 4k profile");
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 1000u, &out);
            hz4 = out.loop_rate_hz;
            CHECK(hz4 == 4u, "loop_rate_hz 4 kHz output");
            CHECK(outputs_finite(&out), "4k outputs finite");
            fc_destroy(c);
        }
        fc_config c2 = make_cfg();
        c2.loop_rate_hz = (uint16_t)FC_LOOP_2K;
        c = fc_create(&c2, NULL);
        CHECK(c != NULL, "create 2k profile");
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 1000u, &out);
            CHECK(out.loop_rate_hz == 2u, "loop_rate_hz 2 kHz output");
            CHECK(outputs_finite(&out), "2k outputs finite");
            fc_destroy(c);
        }
    }

    /* ---- детерминизм: 2×8000 тиков -> одинаковый fc_state_hash ---- */
    {
        int armed1 = 0, mot1 = 0, armed2 = 0, mot2 = 0;
        uint64_t h1 = run_det_sequence(&armed1, &mot1);
        uint64_t h2 = run_det_sequence(&armed2, &mot2);
        CHECK(h1 != 0u, "det hash nonzero");
        CHECK(h1 == h2, "determinism: two 8000-tick runs give identical fc_state_hash");
        CHECK(armed1 && armed2, "det run armed in both");
        CHECK(mot1 && mot2, "det run motors nonzero in both");
    }

    /* ---- hash зависит от входов контура ---- */
    {
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "hash sensitivity create");
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 200u, &out);
            uint64_t h_a = fc_state_hash(c);
            run_ticks(c, &t, &rc, 0.5f, 0.0f, 0.0f, 100u, &out);
            uint64_t h_b = fc_state_hash(c);
            CHECK(h_a != h_b, "state hash depends on loop state");
            fc_destroy(c);
        }
    }

    /* ---- T-131/ADR-040: readback «профиль -> PG» ------------------------ */
    {
        bf_host_parity_cfg got;
        memset(&got, 0, sizeof(got));
        bf_host_parity_readback(&got);
        bf_host_parity_cfg default_snapshot = got;
        CHECK(got.struct_size == (uint32_t)sizeof(bf_host_parity_cfg),
              "parity readback struct_size");
        CHECK(got.version == BF_HOST_PARITY_VERSION, "parity readback version v1");
        CHECK(got.rates_type == 0u, "PG rates_type == ACTUAL");
        CHECK(got.rc_rate[0] == 7.0f && got.rc_rate[1] == 7.0f && got.rc_rate[2] == 7.0f,
              "PG rcRate == 7");
        CHECK(got.rate[0] == 67.0f && got.rate[1] == 67.0f && got.rate[2] == 70.0f,
              "PG rate roll/pitch 67, yaw 70 (T-212 round2)");
        CHECK(got.expo[0] == 0.0f && got.expo[1] == 0.0f && got.expo[2] == 0.0f, "PG expo == 0");
        /* T-189: профиль и BF PG используют один предел 1998 dps. */
        CHECK(got.rate_limit[0] == 1998.0f && got.rate_limit[1] == 1998.0f &&
                  got.rate_limit[2] == 1998.0f,
              "T-189 PG rate_limit == profile 1998 (BF cap)");
        /* T-189: simplified tuning выключен в PG -> фильтры профиля не
         * перезаписываются CLI/MSP simplified_tuning apply. */
        {
            uint8_t sg = 1u, sd = 1u;
            bf_host_parity_simplified_get(&sg, &sd);
            CHECK(sg == 0u && sd == 0u,
                  "T-189 parity apply disables simplified gyro/dterm tuning in PG");
        }
        CHECK(got.pid_p[0] == 36.0f && got.pid_p[1] == 38.0f && got.pid_p[2] == 58.0f,
              "PG PID P defaults 36/38/58 (T-212 round4)");
        CHECK(got.pid_i[0] == 56.0f && got.pid_i[1] == 60.0f && got.pid_i[2] == 16.0f,
              "PG PID I defaults 56/60/16 (T-008 5F i_down15, yaw I retained)");
        CHECK(got.pid_d[0] == 50.0f && got.pid_d[1] == 56.0f && got.pid_d[2] == 54.0f,
              "PG PID D defaults 50/56/54 (T-212 round4)");
        CHECK(got.pid_ff[0] == 104.0f && got.pid_ff[1] == 108.0f && got.pid_ff[2] == 120.0f,
              "PG PID FF defaults 104/108/120 (T-212 round4)");
        CHECK(got.d_min[0] == 42.0f && got.d_min[1] == 46.0f && got.d_min[2] == 0.0f,
              "PG D_MIN defaults 42/46/0 (T-212 round4)");
        CHECK(got.iterm_relax == 1u && got.iterm_relax_type == 0u &&
                  got.iterm_relax_cutoff_hz == 16.0f,
              "PG iterm relax RP/SETPOINT/16");
        CHECK(got.tpa_rate_pct == 25.0f && got.tpa_breakpoint_us == 1350.0f &&
                  got.tpa_low_rate_pct == 20.0f && got.tpa_low_breakpoint_us == 1050.0f,
              "PG TPA defaults 25 (T-008 5F tpa_up1)");
        CHECK(got.anti_gravity_gain == 60.0f && got.anti_gravity_cutoff_hz == 5.0f &&
                  got.anti_gravity_p_gain == 60.0f,
              "PG anti-gravity defaults 60/60 (T-212 round4)");
        CHECK(got.gyro_lpf_min_hz == 250.0f && got.gyro_lpf_max_hz == 500.0f &&
                  got.gyro_lpf_expo == 5.0f && got.gyro_lpf2_hz == 500.0f,
              "PG gyro LPF defaults 250/500/5/500");
        CHECK(got.dterm_lpf_min_hz == 75.0f && got.dterm_lpf_max_hz == 150.0f &&
                  got.dterm_lpf_expo == 5.0f && got.dterm_lpf2_hz == 150.0f,
              "PG dterm LPF defaults 75/150/5/150");
        CHECK(got.mincheck_us == 1050.0f && got.minthrottle_us == 1070.0f &&
                  got.maxthrottle_us == 2000.0f && got.mincommand_us == 1000.0f,
              "PG throttle endpoints 1050/1070/2000/1000");
        CHECK(got.motor_idle == 0.070f && got.motor_range == 0.930f,
              "PG motor idle/range 0.070/0.930");
        CHECK(got.rc_center_us == 1500.0f && got.pid_sum_limit == 500.0f &&
                  got.pid_sum_limit_yaw == 450.0f && got.iterm_limit == 400.0f,
              "PG center/pidSum/iterm limits");
        CHECK(got.rc_smoothing_mode != 0u && got.rc_smoothing_auto_factor == 30.0f,
              "PG RC smoothing on, auto 30");
        /* T-190: mixer_type/mixerMode, airmode-off flag, FF transition/averaging. */
        CHECK(got.airmode_off_mix_scaling == BF_PARITY_FLAG_ON,
              "T-190 PG airmode-off mix scaling ON (air mode disabled)");
        {
            uint8_t mt = 0xFFu, mm = 0xFFu;
            bf_host_parity_mixer_get(&mt, &mm);
            CHECK(mt == 0u && mm == 3u, "T-190 PG mixer_type LEGACY=0 / mixerMode QUADX=3");
            uint8_t ft = 0xFFu, fa = 0xFFu;
            bf_host_parity_feedforward_get(&ft, &fa);
            CHECK(ft == 0u && fa == 0u,
                  "T-190 PG feedforward transition/averaging forced defaults 0/OFF");
        }
        /* T-188: остальные поля матрицы паритета из PG/readback. */
        CHECK(got.iterm_windup_pct == 85.0f && got.iterm_limit == 400.0f &&
                  got.pid_sum_limit == 500.0f && got.pid_sum_limit_yaw == 450.0f &&
                  got.yaw_lpf_hz == 160.0f,
              "PG iterm/pidSum/yaw LPF defaults (yaw LPF 160 T-212 round2)");
        CHECK(got.tpa_mode == 0u && got.tpa_low_always == 0u,
              "PG TPA mode D (BF numeric 1) / low fade");
        CHECK(got.rc_deadband_us == 2.0f && got.rc_trim_us[0] == 0.0f &&
                  got.rc_trim_us[1] == 0.0f && got.rc_trim_us[2] == 0.0f &&
                  got.rx_rate_hz == 250u,
              "PG RC deadband/trim/RX rate defaults");
        CHECK(got.feedforward_smooth_pct == 32.0f && got.feedforward_jitter == 8.0f &&
                  got.feedforward_boost == 6.0f && got.feedforward_max_rate_pct == 90.0f,
              "PG feedforward defaults 32/8/6/90 (T-212 round4)");
        CHECK(got.throttle_boost_pct == 2.0f && got.throttle_boost_cutoff_hz == 15.0f &&
                  got.sag_compensation == 0.0f && got.d_min_gain == 37.0f &&
                  got.d_min_advance == 20.0f,
              "PG throttle boost 2%/sag/D_MIN params (T-212 round4 5F)");
        CHECK(got.dyn_lpf == BF_PARITY_FLAG_ON && got.use_d_min == BF_PARITY_FLAG_ON &&
                  got.anti_gravity == BF_PARITY_FLAG_ON &&
                  got.throttle_boost == BF_PARITY_FLAG_ON,
              "PG effective feature flags on (normalised readback)");
        printf("DIAG T-188/T-189 PG enum mapping: iterm_relax=RP(1), "
               "iterm_relax_type=SETPOINT(1), tpa_mode=D(1) -> ADR 1/0/0: OK "
               "(enum numbering differs)\n");
        printf("DIAG T-189 PG rate_limit=%.0f == profile 1998, simplified flags off: FIXED\n",
               (double)got.rate_limit[0]);

        /* Не-дефолтный профиль: полный round-trip «профиль -> PG -> readback». */
        bf_host_parity_cfg custom = got;
        custom.rc_rate[0] = 8.0f;
        custom.rate[0] = 50.0f;
        custom.expo[0] = 10.0f;
        custom.rate_limit[0] = 1200.0f;
        custom.pid_p[0] = 60.0f;
        custom.pid_i[0] = 90.0f;
        custom.pid_d[0] = 50.0f;
        custom.pid_ff[0] = 200.0f;
        custom.d_min[0] = 20.0f;
        custom.iterm_relax = 3u;
        custom.iterm_relax_type = 1u;
        custom.iterm_relax_cutoff_hz = 20.0f;
        custom.tpa_mode = 1u;
        custom.tpa_rate_pct = 50.0f;
        custom.tpa_breakpoint_us = 1400.0f;
        custom.tpa_low_rate_pct = 30.0f;
        custom.tpa_low_breakpoint_us = 1100.0f;
        custom.tpa_low_always = 1u;
        custom.anti_gravity = BF_PARITY_FLAG_ON;
        custom.anti_gravity_gain = 90.0f;
        custom.anti_gravity_cutoff_hz = 6.0f;
        custom.anti_gravity_p_gain = 110.0f;
        custom.gyro_lpf_min_hz = 300.0f;
        custom.gyro_lpf_max_hz = 600.0f;
        custom.gyro_lpf_expo = 4.0f;
        custom.gyro_lpf2_hz = 450.0f;
        custom.dterm_lpf_min_hz = 80.0f;
        custom.dterm_lpf_max_hz = 160.0f;
        custom.dterm_lpf_expo = 4.0f;
        custom.dterm_lpf2_hz = 140.0f;
        custom.d_min_gain = 40.0f;
        custom.d_min_advance = 25.0f;
        custom.rc_smoothing_mode = BF_PARITY_FLAG_OFF;
        custom.rc_smoothing_auto_factor = 40.0f;
        custom.rc_smoothing_setpoint_cutoff_hz = 35.0f;
        custom.rc_smoothing_throttle_cutoff_hz = 45.0f;
        custom.rc_smoothing_feedforward_cutoff_hz = 55.0f;
        custom.airmode_off_mix_scaling = BF_PARITY_FLAG_OFF;
        custom.feedforward_smooth_pct = 30.0f;
        custom.feedforward_jitter = 8.0f;
        custom.feedforward_boost = 20.0f;
        custom.feedforward_max_rate_pct = 80.0f;
        custom.yaw_lpf_hz = 110.0f;
        custom.pid_sum_limit = 600.0f;
        custom.pid_sum_limit_yaw = 470.0f;
        custom.iterm_limit = 500.0f;
        custom.iterm_windup_pct = 80.0f;
        custom.throttle_boost_pct = 7.0f;
        custom.throttle_boost_cutoff_hz = 20.0f;
        custom.mincheck_us = 1060.0f;
        custom.minthrottle_us = 1080.0f;
        custom.maxthrottle_us = 1900.0f;
        custom.mincommand_us = 1000.0f;
        custom.rc_center_us = 1510.0f;
        custom.rc_deadband_us = 3.0f;
        custom.rc_trim_us[0] = 5.0f;
        custom.sag_compensation = 5.0f;
        bf_host_parity_apply(&custom);
        bf_host_parity_readback(&got);
        CHECK(got.rc_rate[0] == 8.0f && got.rate[0] == 50.0f && got.expo[0] == 10.0f &&
                  got.rate_limit[0] == 1200.0f,
              "custom rates round-trip");
        CHECK(got.pid_p[0] == 60.0f && got.pid_i[0] == 90.0f && got.pid_d[0] == 50.0f &&
                  got.pid_ff[0] == 200.0f && got.d_min[0] == 20.0f,
              "custom PID/FF/D_MIN round-trip");
        CHECK(got.iterm_relax == 3u && got.iterm_relax_type == 1u &&
                  got.iterm_relax_cutoff_hz == 20.0f,
              "custom iterm relax round-trip");
        CHECK(got.tpa_mode == 1u && got.tpa_rate_pct == 50.0f && got.tpa_breakpoint_us == 1400.0f &&
                  got.tpa_low_rate_pct == 30.0f && got.tpa_low_breakpoint_us == 1100.0f &&
                  got.tpa_low_always == 1u,
              "custom TPA mode/rate/breakpoints round-trip");
        CHECK(got.anti_gravity_gain == 90.0f && got.anti_gravity_cutoff_hz == 6.0f &&
                  got.anti_gravity_p_gain == 110.0f,
              "custom anti-gravity round-trip");
        CHECK(got.gyro_lpf_min_hz == 300.0f && got.gyro_lpf_max_hz == 600.0f &&
                  got.gyro_lpf_expo == 4.0f && got.gyro_lpf2_hz == 450.0f &&
                  got.dterm_lpf_min_hz == 80.0f && got.dterm_lpf_max_hz == 160.0f &&
                  got.dterm_lpf_expo == 4.0f && got.dterm_lpf2_hz == 140.0f,
              "custom gyro/dterm filters round-trip");
        CHECK(got.d_min_gain == 40.0f && got.d_min_advance == 25.0f && got.yaw_lpf_hz == 110.0f &&
                  got.pid_sum_limit == 600.0f && got.pid_sum_limit_yaw == 470.0f &&
                  got.iterm_limit == 500.0f && got.iterm_windup_pct == 80.0f,
              "custom d_min/limits round-trip");
        CHECK(got.rc_smoothing_mode == BF_PARITY_FLAG_OFF &&
                  got.rc_smoothing_auto_factor == 40.0f &&
                  got.rc_smoothing_setpoint_cutoff_hz == 35.0f &&
                  got.rc_smoothing_throttle_cutoff_hz == 45.0f &&
                  got.rc_smoothing_feedforward_cutoff_hz == 55.0f &&
                  got.feedforward_smooth_pct == 30.0f &&
                  got.feedforward_jitter == 8.0f && got.feedforward_boost == 20.0f &&
                  got.feedforward_max_rate_pct == 80.0f,
              "T-190 custom RC smoothing cutoffs/feedforward round-trip");
        CHECK(got.airmode_off_mix_scaling == BF_PARITY_FLAG_OFF &&
                  bf_host_airmode_enabled() == 1,
              "T-190 airmode_off_mix_scaling OFF pins air mode ON (readback)");
        CHECK(got.throttle_boost_pct == 7.0f && got.throttle_boost_cutoff_hz == 20.0f &&
                  got.mincheck_us == 1060.0f && got.minthrottle_us == 1080.0f &&
                  got.maxthrottle_us == 1900.0f && got.mincommand_us == 1000.0f &&
                  got.rc_center_us == 1510.0f && got.sag_compensation == 5.0f,
              "custom throttle/center/sag round-trip");
        CHECK(got.rc_deadband_us == 3.0f && got.rc_trim_us[0] == 5.0f,
              "custom RC deadband/trim stored");
        /* T-189: enum iterm_relax без потерь для RP_INC (2) и RPY_INC (4). */
        custom.iterm_relax = 2u;
        bf_host_parity_apply(&custom);
        bf_host_parity_readback(&got);
        CHECK(got.iterm_relax == 2u, "T-189 PG iterm_relax RP_INC round-trip");
        custom.iterm_relax = 4u;
        bf_host_parity_apply(&custom);
        bf_host_parity_readback(&got);
        CHECK(got.iterm_relax == 4u, "T-189 PG iterm_relax RPY_INC round-trip");
        CHECK(got.iterm_relax_type == 1u && got.tpa_mode == 1u,
              "T-189 PG enum mapping type/mode round-trip intact");
        {
            uint8_t sg = 1u, sd = 1u;
            bf_host_parity_simplified_get(&sg, &sd);
            CHECK(sg == 0u && sd == 0u,
                  "T-189 simplified tuning stays off after custom apply");
        }
        CHECK(got.gyro_lpf_min_hz == 300.0f && got.gyro_lpf_max_hz == 600.0f &&
                  got.dterm_lpf_min_hz == 80.0f && got.dterm_lpf_max_hz == 160.0f,
              "T-189 filters unchanged by iterm_relax enum round-trip");
        /* T-191: per-class профиль 3"/7" -> PG -> readback (полный round-trip). */
        {
            bf_host_parity_cfg c3 = bf_host_parity_default_for_class(FC_DRONE_CLASS_3IN);
            bf_host_parity_apply(&c3);
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 60.0f && got.rate[1] == 60.0f && got.rate[2] == 62.0f &&
                      got.rc_rate[0] == 7.0f && got.rate_limit[0] == 1998.0f,
                  "T-212 phys BF 3in rates PG round-trip (7/60/7/62)");
            CHECK(got.pid_p[0] == 45.0f && got.pid_p[1] == 48.0f && got.pid_p[2] == 74.0f &&
                      got.pid_i[0] == 60.0f && got.pid_i[1] == 64.0f && got.pid_i[2] == 8.0f &&
                      got.pid_d[0] == 64.0f && got.pid_d[1] == 70.0f && got.pid_d[2] == 60.0f &&
                      got.pid_ff[0] == 82.0f && got.pid_ff[1] == 86.0f &&
                      got.pid_ff[2] == 108.0f && got.d_min[0] == 54.0f && got.d_min[1] == 58.0f,
                  "T-008-frames-fix BF 3in PID/FF/D_MIN PG round-trip");
            CHECK(got.tpa_rate_pct == 30.0f && got.tpa_breakpoint_us == 1350.0f &&
                      got.yaw_lpf_hz == 180.0f && got.gyro_lpf_min_hz == 250.0f &&
                      got.gyro_lpf_max_hz == 500.0f && got.gyro_lpf2_hz == 500.0f &&
                      got.dterm_lpf_min_hz == 80.0f && got.dterm_lpf_max_hz == 139.0f &&
                      got.dterm_lpf2_hz == 150.0f && got.iterm_relax_cutoff_hz == 16.0f &&
                      got.pid_sum_limit_yaw == 450.0f &&
                      got.feedforward_smooth_pct == 42.0f && got.feedforward_jitter == 6.0f &&
                      got.feedforward_boost == 1.0f && got.anti_gravity_gain == 36.0f &&
                      got.anti_gravity_p_gain == 36.0f && got.throttle_boost_pct == 1.0f,
                  "T-008 BF 3in TPA30/dterm139/yaw/gyro/FF filters PG round-trip");

            bf_host_parity_cfg c7 = bf_host_parity_default_for_class(FC_DRONE_CLASS_7IN);
            bf_host_parity_apply(&c7);
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 55.0f && got.rate[1] == 55.0f && got.rate[2] == 65.0f &&
                      got.rc_rate[0] == 7.0f,
                  "T-212 phys BF 7in rates PG round-trip (7/55/7/65)");
            CHECK(got.pid_p[0] == 50.0f && got.pid_p[1] == 52.0f && got.pid_p[2] == 78.0f &&
                      got.pid_i[0] == 89.0f && got.pid_i[1] == 94.0f && got.pid_i[2] == 17.0f &&
                      got.pid_d[0] == 48.0f && got.pid_d[1] == 52.0f && got.pid_d[2] == 54.0f &&
                      got.pid_ff[0] == 130.0f && got.pid_ff[1] == 135.0f &&
                      got.pid_ff[2] == 136.0f && got.d_min[0] == 37.0f && got.d_min[1] == 42.0f,
                  "T-212 round4 BF 7in baseline PID/FF/D_MIN PG round-trip");
            CHECK(got.tpa_rate_pct == 32.0f && got.yaw_lpf_hz == 170.0f &&
                      got.gyro_lpf_min_hz == 200.0f && got.gyro_lpf_max_hz == 400.0f &&
                      got.gyro_lpf2_hz == 400.0f && got.dterm_lpf_min_hz == 70.0f &&
                      got.dterm_lpf_max_hz == 140.0f && got.dterm_lpf2_hz == 140.0f &&
                      got.iterm_relax_cutoff_hz == 20.0f && got.pid_sum_limit_yaw == 450.0f &&
                      got.feedforward_smooth_pct == 30.0f && got.feedforward_jitter == 8.0f &&
                      got.feedforward_boost == 10.0f && got.anti_gravity_gain == 65.0f &&
                      got.anti_gravity_p_gain == 65.0f,
                  "T-212 round4 BF 7in baseline TPA/yaw/gyro/D-term/FF filters PG round-trip");

            bf_host_parity_cfg c5 = bf_host_parity_default_for_class(FC_DRONE_CLASS_5IN);
            bf_host_parity_apply(&c5);
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 67.0f && got.rate[2] == 70.0f && got.pid_p[0] == 36.0f &&
                      got.pid_i[0] == 56.0f && got.pid_i[2] == 16.0f &&
                      got.pid_p[2] == 58.0f && got.pid_d[0] == 50.0f && got.pid_d[2] == 54.0f &&
                      got.d_min[0] == 42.0f && got.tpa_rate_pct == 25.0f &&
                      got.yaw_lpf_hz == 160.0f && got.pid_ff[1] == 108.0f &&
                      got.pid_ff[2] == 120.0f &&
                      got.iterm_relax_cutoff_hz == 16.0f && got.pid_sum_limit_yaw == 450.0f &&
                      got.feedforward_smooth_pct == 32.0f && got.feedforward_jitter == 8.0f &&
                      got.feedforward_boost == 6.0f && got.anti_gravity_gain == 60.0f &&
                      got.anti_gravity_p_gain == 60.0f &&
                      got.dterm_lpf_max_hz == 150.0f,
                  "T-008 BF 5in baseline PG round-trip");

            bf_host_parity_cfg c5r = bf_host_parity_default_for_class(FC_DRONE_CLASS_5IN_RACING);
            bf_host_parity_apply(&c5r);
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 67.0f && got.rate[2] == 70.0f && got.pid_p[0] == 34.0f &&
                      got.pid_i[0] == 62.0f && got.pid_i[2] == 16.0f &&
                      got.pid_p[2] == 60.0f && got.pid_d[0] == 56.0f && got.pid_d[2] == 58.0f &&
                      got.d_min[0] == 48.0f && got.tpa_rate_pct == 24.0f &&
                      got.dterm_lpf_max_hz == 135.0f &&
                      got.yaw_lpf_hz == 160.0f && got.pid_ff[1] == 104.0f &&
                      got.pid_ff[2] == 116.0f &&
                      got.iterm_relax_cutoff_hz == 16.0f && got.pid_sum_limit_yaw == 450.0f &&
                      got.feedforward_smooth_pct == 32.0f && got.feedforward_jitter == 8.0f &&
                      got.feedforward_boost == 4.0f && got.anti_gravity_gain == 55.0f &&
                      got.anti_gravity_p_gain == 55.0f && got.throttle_boost_pct == 1.0f,
                  "T-008 BF 5inR override TPA24/dterm135/yaw P60/I16 PG round-trip");

            /* T-007-frames-fix: класс 75 мм tinywhoop -> PG -> readback. */
            bf_host_parity_cfg c75 = bf_host_parity_default_for_class(FC_DRONE_CLASS_TINYWHOOP);
            bf_host_parity_apply(&c75);
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 65.0f && got.rate[1] == 65.0f && got.rate[2] == 67.0f &&
                      got.rc_rate[0] == 7.0f && got.rate_limit[0] == 1998.0f,
                  "T-007 BF 75mm rates PG round-trip (7/65/7/67)");
            CHECK(got.pid_p[0] == 42.0f && got.pid_p[1] == 44.0f && got.pid_p[2] == 66.0f &&
                      got.pid_i[0] == 58.0f && got.pid_i[1] == 62.0f && got.pid_i[2] == 12.0f &&
                      got.pid_d[0] == 54.0f && got.pid_d[1] == 60.0f && got.pid_d[2] == 52.0f &&
                      got.pid_ff[0] == 88.0f && got.pid_ff[1] == 92.0f &&
                      got.pid_ff[2] == 108.0f && got.d_min[0] == 44.0f && got.d_min[1] == 48.0f &&
                      got.d_min[2] == 0.0f,
                  "T-007 BF 75mm PID/FF/D_MIN PG round-trip");
            CHECK(got.tpa_rate_pct == 28.0f && got.tpa_breakpoint_us == 1350.0f &&
                      got.yaw_lpf_hz == 175.0f && got.dterm_lpf_min_hz == 75.0f &&
                      got.dterm_lpf_max_hz == 125.0f && got.dterm_lpf2_hz == 140.0f &&
                      got.feedforward_smooth_pct == 44.0f && got.feedforward_jitter == 6.0f &&
                      got.feedforward_boost == 1.0f && got.anti_gravity_gain == 32.0f &&
                      got.anti_gravity_p_gain == 32.0f && got.throttle_boost_pct == 1.0f &&
                      got.iterm_relax_cutoff_hz == 16.0f && got.pid_sum_limit_yaw == 450.0f,
                  "T-007 BF 75mm TPA28/dterm125/yaw/FF/AG PG round-trip");
        }
        /* Вернуть дефолтный профиль: последующие тесты создают свежий ctx, но
         * PG обязаны остаться в каноническом состоянии. */
        bf_host_parity_apply(&default_snapshot);
    }

    /* T-191: фасад выбирает профиль класса по board.craft_name и применяет
     * legacy cfg.tune (ADR-031). */
    {
        bf_host_parity_cfg got;
        fc_config c3 = cfg;
        strncpy(c3.board.craft_name, "FuckPV 3in", sizeof(c3.board.craft_name) - 1u);
        c3.tune.pid_kp[0] = 0.16f; /* 0.08 * 2 -> 3in pid_p[0] 45*2 = 90 (T-212 round4) */
        fc_ctx *fc3 = fc_create(&c3, NULL);
        CHECK(fc3 != NULL, "T-191 BF create with 3in craft_name+tune");
        if (fc3) {
            memset(&got, 0, sizeof(got));
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 60.0f && got.rate[2] == 62.0f && got.pid_p[0] == 90.0f &&
                      got.pid_p[1] == 48.0f && got.pid_i[0] == 60.0f,
                  "T-212 round4 BF facade applies 3in class profile and legacy tune x2");
            fc_destroy(fc3);
        }
        fc_config c75 = cfg;
        strncpy(c75.board.craft_name, "FuckPV 75mm", sizeof(c75.board.craft_name) - 1u);
        fc_ctx *fc75 = fc_create(&c75, NULL);
        CHECK(fc75 != NULL, "T-007 BF create with 75mm whoop craft_name");
        if (fc75) {
            memset(&got, 0, sizeof(got));
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 65.0f && got.rate[2] == 67.0f && got.pid_p[0] == 42.0f &&
                      got.pid_i[2] == 12.0f && got.d_min[0] == 44.0f &&
                      got.dterm_lpf_max_hz == 125.0f && got.yaw_lpf_hz == 175.0f &&
                      got.tpa_rate_pct == 28.0f && got.anti_gravity_gain == 32.0f,
                  "T-007 BF facade applies 75mm tinywhoop class profile");
            fc_destroy(fc75);
        }
        fc_config c7 = cfg;
        strncpy(c7.board.craft_name, "FuckPV 7in", sizeof(c7.board.craft_name) - 1u);
        fc_ctx *fc7 = fc_create(&c7, NULL);
        CHECK(fc7 != NULL, "T-191 BF create with 7in craft_name");
        if (fc7) {
            memset(&got, 0, sizeof(got));
            bf_host_parity_readback(&got);
            CHECK(got.rate[0] == 55.0f && got.rate[2] == 65.0f && got.pid_p[2] == 78.0f &&
                      got.pid_d[2] == 54.0f && got.pid_i[0] == 89.0f &&
                      got.pid_i[1] == 94.0f && got.pid_i[2] == 17.0f &&
                      got.yaw_lpf_hz == 170.0f && got.gyro_lpf_max_hz == 400.0f,
                  "T-008 BF facade applies 7in class profile");
            fc_destroy(fc7);
        }
        fc_config cbad = cfg;
        cbad.tune.pid_kp[0] = -1.0f;
        CHECK(fc_validate_config(&cbad, NULL, 0u) != 0,
              "T-191 BF validate_config rejects invalid tune");
    }

    /* ---- T-131: ARM/газ и таблица газ -> мотор -------------------------- */
    {
        fc_ctx *c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "parity throttle create");
        CHECK(bf_host_airmode_enabled() == 0,
              "T-188: BF parity init disables air mode (airmode-off profile)");
        if (c) {
            uint64_t t = 0;
            fc_outputs out;
            memset(&out, 0, sizeof(out));
            /* BF не армится при газе выше mincheck до тумблера ARM. */
            fc_rc_input rc = make_rc(1800u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 5000u, &out);
            rc = make_rc(1800u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 500u, &out);
            CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_DISARMED,
                  "BF refuses ARM with throttle > mincheck");
            /* ARM_SWITCH latch: после отказа нужно снять тумблер в low. */
            rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 200u, &out);
            /* ARM при низком газе, затем таблица. */
            rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
            run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 1000u, &out);
            CHECK(out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED,
                  "BF arms after throttle returns low");

            static const uint16_t thr_table[] = {1000u, 1050u, 1100u, 1200u, 1239u,
                                                 1253u, 1500u, 1800u, 2000u};
            for (unsigned k = 0; k < sizeof(thr_table) / sizeof(thr_table[0]); k++) {
                uint16_t us = thr_table[k];
                rc = make_rc(us, 1500u, 1500u, 1500u, 2000u);
                run_ticks(c, &t, &rc, 0.0f, 0.0f, 0.0f, 600u, &out);
                float exact[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                bf_host_motor_float_get(exact);
                float x = (float)us - 1050.0f;
                if (x < 0.0f)
                    x = 0.0f;
                if (x > 950.0f)
                    x = 950.0f;
                float want = 0.070f + 0.930f * (x / 950.0f);
                float got_cmd = 0.25f * (out.motor_cmd[0] + out.motor_cmd[1] + out.motor_cmd[2] +
                                         out.motor_cmd[3]);
                printf("thr=%u exact=%.3f want=%.3f cmd=%.6f want_cmd=%.6f\n", us, exact[0],
                       want * 1000.0f, got_cmd, want);
                /* Допуск 2 мкс = 1 мкс целочисленной карты газа BF
                 * ((us-mincheck)*1000/950 в int) + 1 мкс усечения PWM. */
                CHECK(fabsf(exact[0] - want * 1000.0f) <= 2.0f,
                      "exact motor output matches parity throttle map (<=2 us)");
                CHECK(fabsf(got_cmd - want) <= 0.003f,
                      "motor_cmd matches parity throttle map (<=3 us)");
                CHECK(fabsf(exact[0] - out.motor_cmd[0] * 1000.0f) <= 1.0f,
                      "int16 PWM truncation <= 1 us");
                uint16_t expect_dshot = (uint16_t)(out.motor_cmd[0] * 2047.0f + 0.5f);
                CHECK(out.dshot[0] == expect_dshot, "dshot == round(motor_cmd*2047)");
            }
            fc_destroy(c);
        }
    }

    /* T-003-esc_simulation_bluejay: флаги DShot telemetry/RPM filter. */
    test_dshot_telemetry_flags();

    /* T-126: контракт IMU (imu_semantics.h). */
    imu_semantics_run("betaflight", &checks, &fails, 0);

    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0)
        printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

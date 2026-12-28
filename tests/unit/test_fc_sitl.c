/* test_fc_sitl.c — общие ABI/lifecycle-проверки контракта fc_sitl.
 *
 * ADR-045: Betaflight — единственный поддерживаемый backend; специфичные для
 * Betaflight проверки находятся в test_fc_sitl_bf_*.
 */
#include "mt_api/fc_sitl.h"
#include "mt_api/core_math.h"

#include <stdio.h>
#include <string.h>

static int fails = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
            fails++;                                                           \
        }                                                                      \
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
    c.vib.broadband_dps = 0.0f;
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
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL |
                   FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;
    return s;
}

static fc_rc_input make_rc(uint16_t thr, uint16_t roll, uint16_t pitch, uint16_t yaw,
                           uint16_t aux) {
    fc_rc_input r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 16; i++) r.rc_us[i] = 1500u;
    r.rc_us[0] = roll;
    r.rc_us[1] = pitch;
    r.rc_us[2] = thr;
    r.rc_us[3] = yaw;
    r.rc_us[4] = aux;
    r.channel_count = 16u;
    return r;
}

static void test_common(void) {
    fc_config cfg = make_cfg();
    CHECK(fc_abi_version() == FC_SITL_ABI_VERSION, "abi_version == FC_SITL_ABI_VERSION");
    const char* ver = fc_version_string();
    CHECK(ver != NULL && ver[0] != '\0', "version_string non-empty");

    fc_ctx* c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "create valid cfg");
    if (c) {
        fc_rc_input rc = make_rc(1500u, 1500u, 1500u, 1500u, 1000u);
        fc_set_rc(c, &rc);
        fc_sensors s = make_sensors(0u, 0.0f, 0.0f, 0.0f);
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        fc_step(c, &s, &out);
        uint64_t h = fc_state_hash(c);
        (void)h;
        fc_stats st;
        fc_get_stats(c, &st);
        CHECK(fc_blackbox_size(c) == 0u, "blackbox_size is 0");
        fc_destroy(c);
    }
}

int main(void) {
    mt_fp_env_init();
    printf("== fc_sitl tests ==\n");
    test_common();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0) printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

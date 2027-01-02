/* SPDX-License-Identifier: MIT */
/* test_fc_sitl_bf_beeper_dshot.c — T-006-esc_simulation_bluejay:
 * реальный host-бипер Betaflight (USE_BEEPER: очередь фронтов {time_us, on,
 * freq, mode}) и DShot-команды BF (beacon 1..5 / повторы) -> приватный мост
 * fc_sitl_events.h; детерминизм и независимость очередей от fc_state_hash. */
#include "mt_api/fc_sitl.h"
#include "fc_sitl_ext.h"
#include "fc_sitl_events.h"

#include <math.h>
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
    c.osd.mode = (uint8_t)FC_OSD_MODE_NONE;
    c.osd.cols = (uint8_t)FC_OSD_COLS;
    c.osd.rows = (uint8_t)FC_OSD_ROWS;
    c.osd.video_system = (uint8_t)FC_VIDEO_PAL;
    c.osd.framerate_hz = 12u;
    c.bb.enabled = 0u;
    c.bb.device = (uint8_t)FC_BB_DEVICE_NONE;
    c.bb.flash_kb = 16384u;
    c.msp.enabled = 0u;
    c.msp.rx_ring = (uint16_t)FC_MSP_RX_RING_DEFAULT;
    c.msp.tx_ring = (uint16_t)FC_MSP_TX_RING_DEFAULT;
    c.rx.proto = (uint8_t)FC_RX_CRSF;
    c.rx.rate_hz = 250u;
    c.rx.baud = 420000u;
    c.rx.channel_count = 16u;
    c.board.cell_count = 6u;
    c.board.motor_pole_pairs = 7u;
    c.board.flash_size_mb = 16u;
    c.board.vbat_scale = 110.0f;
    c.board.amperage_scale = 400.0f;
    c.enable_dshot_telemetry = 0u;
    c.enable_rpm_filter = 0u;
    return c;
}

static fc_rc_input make_rc(uint16_t thr, uint16_t aux) {
    fc_rc_input r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 16; i++) r.rc_us[i] = 1500u;
    r.rc_us[2] = thr;
    r.rc_us[4] = aux;
    r.channel_count = 16u;
    return r;
}

static fc_sensors make_sensors(uint64_t tick) {
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.tick = tick;
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 5.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL |
                   FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;
    return s;
}

static void run_ticks(fc_ctx* c, uint64_t* t, const fc_rc_input* rc, uint64_t n,
                      fc_outputs* out) {
    if (rc) fc_set_rc(c, rc);
    for (uint64_t i = 0; i < n; i++) {
        fc_sensors s = make_sensors(*t);
        fc_step(c, &s, out);
        (*t)++;
    }
}

typedef struct {
    int pairs;
    int edges;
    int on;
    int off;
    uint32_t dur_ms[8];
    uint16_t freq[8];
    uint8_t mode[8];
} beeper_capture;

static void capture_beeper(beeper_capture* cap) {
    fc_sitl_beeper_event ev;
    int n = 0;
    int have_on = 0;
    uint32_t on_time = 0u;
    while (fc_sitl_beeper_pop(&ev)) {
        cap->edges++;
        if (ev.on) {
            cap->on++;
            have_on = 1;
            on_time = ev.time_us;
            if (n < 8) cap->freq[n] = ev.freq_hz;
        } else {
            cap->off++;
            if (have_on) {
                have_on = 0;
                if (n < 8) {
                    cap->dur_ms[n] = (ev.time_us - on_time + 500u) / 1000u;
                    cap->mode[n] = ev.mode;
                    n++;
                }
            }
        }
    }
    cap->pairs = n;
}

/* BEEPER_ARMING (mode 5): таблица BF {30,5,5,5} -> пары on/off 300 и 50 мс. */
static void test_beeper_arming_sequence(void) {
    printf("-- beeper queue: BEEPER_ARMING sequence --\n");
    fc_config cfg = make_cfg();
    fc_ctx* c = fc_create(&cfg, NULL);
    CHECK(c != NULL, "beeper: fc_create");
    if (!c) return;
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_rc_input rc = make_rc(1000u, 1000u);
    run_ticks(c, &t, &rc, 500u, &out);
    /* drain init events */
    beeper_capture cap;
    memset(&cap, 0, sizeof(cap));
    capture_beeper(&cap);
    CHECK(cap.pairs == 0 && cap.edges == 0 && cap.on == 0 && cap.off == 0, "beeper: idle has no edges");
    CHECK(strcmp(fc_sitl_beeper_mode_name(5u), "arming") == 0, "beeper: mode name arming");
    bf_host_test_beeper_mode(5u); /* BEEPER_ARMING */
    run_ticks(c, &t, &rc, 8000u, &out); /* 1 c: вся последовательность 450 мс */
    memset(&cap, 0, sizeof(cap));
    capture_beeper(&cap);
    /* BF добавляет короткий завершающий фронт STOP (on/off в одном тике) —
     * проверяем две реальные пульсации 300/50 мс и проглатываем glitch. */
    CHECK(cap.pairs >= 2 && cap.edges >= 4 && cap.freq[0] == 2700u && cap.freq[1] == 2700u,
          "beeper: arming edges on/off freq 2700");
    CHECK(cap.dur_ms[0] >= 290u && cap.dur_ms[0] <= 310u, "beeper: arming pulse 300 ms");
    CHECK(cap.dur_ms[1] >= 40u && cap.dur_ms[1] <= 60u, "beeper: arming pulse 50 ms");
    CHECK(cap.mode[0] == 5u && cap.mode[1] == 5u, "beeper: edges carry mode=ARMING");
    if (cap.pairs > 2)
        CHECK(cap.dur_ms[2] <= 5u, "beeper: trailing STOP glitch is near-zero");
    CHECK(fc_sitl_beeper_dropped() == 0u && fc_sitl_beeper_edges_total() >= 4u,
          "beeper: edges counted, no drops");
    fc_destroy(c);
}

/* DShot-команды BF: beacon 1..5 (1 кадр), SAVE_SETTINGS (10 повторов),
 * маска целевых моторов переводится в контрактный порядок FR,RL,FL,RR. */
static void test_dshot_commands(void) {
    printf("-- dshot commands: beacon 1..5 / repeats / motor mask --\n");
    for (uint8_t cmd_id = 1u; cmd_id <= 5u; cmd_id++) {
        fc_config cfg = make_cfg();
        fc_ctx* c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "dshot: fc_create");
        if (!c) return;
        uint64_t t = 0u;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        fc_rc_input rc = make_rc(1000u, 1000u);
        bf_host_test_dshot_command(1u, 4u, cmd_id, 0u); /* BF motor 1 = FR (контракт 0) */
        run_ticks(c, &t, &rc, 200u, &out);
        fc_sitl_dshot_cmd cmd;
        int n = 0;
        int ok = 1;
        while (fc_sitl_dshot_cmd_pop(&cmd)) {
            n++;
            if (cmd.command != cmd_id || cmd.motor_mask != 0x01u) ok = 0;
        }
        char msg[96];
        snprintf(msg, sizeof(msg), "dshot: command %u -> 1 frame motor FR mask 0x01",
                 (unsigned)cmd_id);
        CHECK(n == 1 && ok, msg);
        fc_destroy(c);
    }
    {
        fc_config cfg = make_cfg();
        fc_ctx* c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "dshot repeat: fc_create");
        if (!c) return;
        uint64_t t = 0u;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        fc_rc_input rc = make_rc(1000u, 1000u);
        bf_host_test_dshot_command(2u, 4u, 12u, 1u); /* SAVE_SETTINGS: 10 повторов */
        run_ticks(c, &t, &rc, 400u, &out);
        fc_sitl_dshot_cmd cmd;
        int n = 0;
        uint32_t first_us = 0u, last_us = 0u;
        int ok = 1;
        while (fc_sitl_dshot_cmd_pop(&cmd)) {
            if (n == 0) first_us = cmd.time_us;
            last_us = cmd.time_us;
            n++;
            if (cmd.command != 12u || cmd.motor_mask != 0x02u) ok = 0;
        }
        CHECK(n == 10 && ok, "dshot: SAVE_SETTINGS repeats 10 frames (BF2=RL mask 0x02)");
        CHECK(last_us - first_us >= 8000u && last_us - first_us <= 10000u,
              "dshot: repeats spaced ~1 ms");
        bf_host_test_dshot_command(0u, 4u, 99u, 0u); /* > DSHOT_MAX_COMMAND */
        bf_host_test_dshot_command(7u, 4u, 2u, 0u);  /* индекс вне motorCount */
        run_ticks(c, &t, &rc, 200u, &out);
        CHECK(fc_sitl_dshot_cmd_total() == 10u, "dshot: invalid cmd/index ignored");
        fc_destroy(c);
    }
    {
        fc_config cfg = make_cfg();
        fc_ctx* c = fc_create(&cfg, NULL);
        CHECK(c != NULL, "dshot all: fc_create");
        if (!c) return;
        uint64_t t = 0u;
        fc_outputs out;
        memset(&out, 0, sizeof(out));
        fc_rc_input rc = make_rc(1000u, 1000u);
        bf_host_test_dshot_command(0xFFu, 4u, 4u, 0u); /* ALL_MOTORS */
        run_ticks(c, &t, &rc, 200u, &out);
        fc_sitl_dshot_cmd cmd;
        int n = 0;
        while (fc_sitl_dshot_cmd_pop(&cmd)) {
            n++;
            CHECK(cmd.command == 4u && cmd.motor_mask == 0x0Fu,
                  "dshot: ALL_MOTORS -> contract mask 0x0F");
        }
        CHECK(n == 1, "dshot: ALL_MOTORS single frame");
        fc_destroy(c);
    }
}

/* Очереди событий не входят в fc_state_hash: одинаковый прогон с вычерпанной
 * очередью и без вычерпывания даёт одинаковый хеш; двойной прогон детерминирован. */
static uint64_t run_beeper_dshot_scenario(int drain) {
    fc_config cfg = make_cfg();
    fc_ctx* c = fc_create(&cfg, NULL);
    if (!c) return 0u;
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_rc_input rc = make_rc(1000u, 1000u);
    run_ticks(c, &t, &rc, 2000u, &out);
    bf_host_test_beeper_mode(5u);
    bf_host_test_dshot_command(0xFFu, 4u, 3u, 0u);
    for (int i = 0; i < 20; i++) {
        run_ticks(c, &t, &rc, 500u, &out);
        if (drain) {
            fc_sitl_beeper_event bev;
            fc_sitl_dshot_cmd cmd;
            while (fc_sitl_beeper_pop(&bev)) {
            }
            while (fc_sitl_dshot_cmd_pop(&cmd)) {
            }
        }
    }
    uint64_t h = fc_state_hash(c);
    fc_destroy(c);
    return h;
}

static void test_queues_outside_hash_and_determinism(void) {
    printf("-- queues outside fc_state_hash / double-run determinism --\n");
    uint64_t h1 = run_beeper_dshot_scenario(1);
    uint64_t h2 = run_beeper_dshot_scenario(0);
    uint64_t h3 = run_beeper_dshot_scenario(1);
    CHECK(h1 != 0u && h1 == h2, "hash: draining beeper/dshot queues does not change hash");
    CHECK(h1 == h3, "hash: double run deterministic");
}

int main(void) {
    printf("== fc_sitl_bf beeper/DShot test (T-006) ==\n");
    test_beeper_arming_sequence();
    test_dshot_commands();
    test_queues_outside_hash_and_determinism();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails) {
        printf("FAILED\n");
        return 1;
    }
    printf("ALL TESTS PASSED\n");
    return 0;
}

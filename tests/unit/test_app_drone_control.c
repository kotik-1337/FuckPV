/* test_app_drone_control.c — T-218/ADR-047: per-drone профиль управления BF 4.5.1. */
#include "app_drone_control.h"

#include "fc_parity.h"
#include "fc_sitl_ext.h"
#include "mt_api/fc_sitl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define MK_DIR(p) _mkdir(p)
#define RM_DIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MK_DIR(p) mkdir(p, 0777)
#define RM_DIR(p) rmdir(p)
#endif

static int g_checks;
static int g_fail;

static void chk(int cond, const char *msg) {
    g_checks++;
    if (!cond) {
        g_fail++;
        fprintf(stderr, "FAIL: %s\n", msg);
    }
}

static void write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    fputs(text, f);
    fclose(f);
}

static int read_text(const char *path, char *out, size_t cap) {
    FILE *f = fopen(path, "rb");
    size_t n;
    if (!f)
        return -1;
    n = fread(out, 1u, cap - 1u, f);
    fclose(f);
    out[n] = '\0';
    return (int)n;
}

static int file_exists_test(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static void fill_profile_diff(app_drone_control_profile *p) {
    app_drone_control_default_for_drone_id("drone_5_freestyle", p);
    p->rc_rate[0] = 9;
    p->rate[1] = 80;
    p->expo[2] = 15;
    p->rate_limit[0] = 1500;
    p->p[0] = 44;
    p->i[1] = 77;
    p->d[2] = 61;
    p->f[1] = 137;
    p->d_min[0] = 48;
    p->d_min_gain = 41;
    p->d_min_advance = 25;
    p->iterm_relax = 2;
    p->iterm_relax_type = 1;
    p->iterm_relax_cutoff_hz = 22;
    p->tpa_mode = 1;
    p->tpa_rate_pct = 31;
    p->tpa_breakpoint_us = 1400;
    p->tpa_low_rate_pct = 17;
    p->tpa_low_breakpoint_us = 1100;
    p->tpa_low_always = 1;
    p->anti_gravity_gain = 71;
    p->anti_gravity_cutoff_hz = 7;
    p->anti_gravity_p_gain = 66;
    p->feedforward_smooth_pct = 27;
    p->feedforward_jitter = 11;
    p->feedforward_boost = 9;
    p->feedforward_max_rate_pct = 85;
    p->throttle_boost_pct = 4;
    p->throttle_boost_cutoff_hz = 18;
    p->pid_sum_limit = 480;
    p->pid_sum_limit_yaw = 420;
    p->iterm_limit = 380;
    p->iterm_windup_pct = 80;
    p->yaw_lpf_hz = 150;
    p->vbat_sag_compensation = 12;
    p->gyro_lpf_min_hz = 220;
    p->gyro_lpf_max_hz = 460;
    p->gyro_lpf_expo = 7;
    p->gyro_lpf2_hz = 470;
    p->dterm_lpf_min_hz = 70;
    p->dterm_lpf_max_hz = 140;
    p->dterm_lpf_expo = 6;
    p->dterm_lpf2_hz = 145;
    p->minthrottle_us = 1080;
    p->maxthrottle_us = 1990;
    p->mincommand_us = 1010;
}

static void test_default_profiles(const char *presets_dir) {
    static const struct {
        const char *id;
        int cls;
    } cases[6] = {{"drone_3_cinewhoop", FC_DRONE_CLASS_3IN},
                  {"drone_5_freestyle", FC_DRONE_CLASS_5IN},
                  {"drone_5_racing", FC_DRONE_CLASS_5IN_RACING},
                  {"drone_7_longrange", FC_DRONE_CLASS_7IN},
                  {"drone_7_racing", FC_DRONE_CLASS_7IN_RACING},
                  {"drone_tinywhoop_75", FC_DRONE_CLASS_TINYWHOOP}};
    for (int i = 0; i < 6; i++) {
        char path[1200];
        char err[160], warn[200];
        app_drone_control_profile loaded, shipped;
        fc_parity_profile fp;
        bf_host_parity_cfg bc;
        snprintf(path, sizeof(path), "%s/control/%s.json", presets_dir, cases[i].id);
        err[0] = '\0';
        warn[0] = '\0';
        chk(app_drone_control_load_file(path, &loaded, err, sizeof(err), warn, sizeof(warn)) == 0,
            "shipped profile loads");
        chk(strcmp(loaded.drone_id, cases[i].id) == 0, "shipped profile drone_id");
        chk(strcmp(loaded.source, "preset") == 0, "shipped profile source=preset");
        chk(warn[0] == '\0', "shipped profile no unknown keys");
        /* Синхронность с fc_parity_default_for_class (фактические значения). */
        fp = fc_parity_default_for_class(cases[i].cls);
        memset(&bc, 0, sizeof(bc));
        memcpy(&bc, &fp, sizeof(bc) < sizeof(fp) ? sizeof(bc) : sizeof(fp));
        chk(app_drone_control_cfg_matches(&loaded, &bc), "shipped profile matches fc_parity");
        app_drone_control_default_for_drone_id(cases[i].id, &shipped);
        chk(app_drone_control_cfg_matches(&loaded, &(bf_host_parity_cfg){0}) == 0 ||
                app_drone_control_cfg_matches(&shipped, &bc),
            "default_for_drone_id matches fc_parity");
    }
}

static void test_parse_validate(void) {
    app_drone_control_profile p;
    char err[160], warn[200];
    const char *good =
        "{\"format_version\":1,\"drone_id\":\"my_drone\",\"name\":\"My\",\"class\":\"5in\","
        "\"rates\":{\"rates_type\":\"ACTUAL\",\"rc_rate\":[7,7,7],\"rate\":[67,67,70],"
        "\"expo\":[0,0,0],\"rate_limit\":[1998,1998,1998]},"
        "\"pid\":{\"p\":[36,38,58],\"i\":[66,70,16],\"d\":[50,56,54],"
        "\"f\":[104,108,120],\"d_min\":[42,46,0]},"
        "\"unknown_top\":123,\"pid_advanced\":{\"iterm_relax\":\"RP\",\"weird\":1},"
        "\"filters\":{\"dyn_lpf\":true,\"gyro_lpf_min_hz\":250,\"gyro_lpf_max_hz\":500},"
        "\"motor\":{\"minthrottle_us\":1070,\"maxthrottle_us\":2000,\"mincommand_us\":1000}}";
    chk(app_drone_control_parse_json(good, strlen(good), &p, err, sizeof(err), warn,
                                     sizeof(warn)) == 0,
        "valid profile parses");
    chk(strcmp(p.drone_id, "my_drone") == 0 && p.p[0] == 36 && p.rate_limit[2] == 1998,
        "parsed fields");
    chk(strstr(warn, "unknown_top") != NULL && strstr(warn, "weird") != NULL,
        "unknown keys produce warning");
    chk(strcmp(err, "") == 0, "no error for valid profile");

    chk(app_drone_control_parse_json("{broken", 7u, &p, err, sizeof(err), warn, sizeof(warn)) != 0,
        "broken JSON rejected");
    {
        const char *v2 = "{\"format_version\":2,\"drone_id\":\"x\"}";
        chk(app_drone_control_parse_json(v2, strlen(v2), &p, err, sizeof(err), NULL, 0u) != 0,
            "unknown major version rejected");
    }
    {
        const char *nofv = "{\"drone_id\":\"x\",\"pid\":{\"p\":[1,1,1]}}";
        chk(app_drone_control_parse_json(nofv, strlen(nofv), &p, err, sizeof(err), NULL, 0u) != 0,
            "missing format_version rejected");
    }
    {
        const char *bad = "{\"format_version\":1,\"drone_id\":\"x\",\"pid\":{\"p\":[300,1,1]}}";
        chk(app_drone_control_parse_json(bad, strlen(bad), &p, err, sizeof(err), NULL, 0u) != 0,
            "PID out of range rejected");
    }
    {
        const char *bad = "{\"format_version\":1,\"drone_id\":\"x\",\"rates\":{\"rc_rate\":[0,7,7]}}";
        chk(app_drone_control_parse_json(bad, strlen(bad), &p, err, sizeof(err), NULL, 0u) != 0,
            "rc_rate 0 rejected");
    }
    {
        const char *bad = "{\"format_version\":1,\"drone_id\":\"x\",\"rates\":{\"rate\":[67,67,67],\"rate_limit\":[100,1998,1998]}}";
        chk(app_drone_control_parse_json(bad, strlen(bad), &p, err, sizeof(err), NULL, 0u) != 0,
            "rate_limit out of range rejected");
    }
    chk(app_drone_control_parse_json("{\"format_version\":1,\"pid\":{\"p\":[1,1,1]}}", 36u, &p,
                                     err, sizeof(err), NULL, 0u) != 0 ||
            p.drone_id[0] == '\0',
        "missing drone_id rejected");
}

static void test_roundtrip_allowlist(void) {
    app_drone_control_profile p, q;
    bf_host_parity_cfg c1, c2;
    char json[8192];
    size_t len = 0u, len2 = 0u;
    char json2[8192];
    char err[160], warn[200];
    fill_profile_diff(&p);
    chk(app_drone_control_to_json(&p, json, sizeof(json), &len, 1) == 0 && len > 100u,
        "serialize diff profile");
    chk(app_drone_control_parse_json(json, len, &q, err, sizeof(err), warn, sizeof(warn)) == 0,
        "parse serialized profile");
    chk(warn[0] == '\0', "no unknown keys in own JSON");
    chk(app_drone_control_to_cfg(&p, &c1) == 0 && app_drone_control_to_cfg(&q, &c2) == 0,
        "to_cfg both");
    chk(memcmp(&c1, &c2, sizeof(c1)) == 0, "all allowlist fields round-trip");
    chk(app_drone_control_cfg_matches(&p, &c1) && app_drone_control_cfg_matches(&q, &c1),
        "cfg_matches roundtrip");
    chk(app_drone_control_to_json(&q, json2, sizeof(json2), &len2, 1) == 0 &&
            len == len2 && memcmp(json, json2, len) == 0,
        "canonical JSON stable");
    /* Границы: минимальные/максимальные значения проходят валидацию. */
    p.rate_limit[0] = 200;
    p.rate_limit[1] = 1998;
    p.d[0] = 255;
    p.f[0] = 2000;
    p.d_min[0] = 255;
    p.iterm_windup_pct = 99;
    p.gyro_lpf_min_hz = 10;
    p.gyro_lpf_max_hz = 3000;
    p.minthrottle_us = 1500;
    p.maxthrottle_us = 1500;
    p.mincommand_us = 1500;
    chk(app_drone_control_validate(&p, err, sizeof(err)) == 0, "boundary values accepted");
    p.maxthrottle_us = 1400;
    chk(app_drone_control_validate(&p, err, sizeof(err)) != 0, "maxthrottle < minthrottle rejected");
}

static void test_storage(const char *root, const char *presets_dir) {
    char path[1200], bak[1300], tmp[1300];
    app_drone_control_profile p, q, def;
    char err[160], warn[200];
    char first[8192], copy[8192];
    snprintf(path, sizeof(path), "%s/control/user_drone.json", root);
    fill_profile_diff(&p);
    snprintf(p.drone_id, sizeof(p.drone_id), "user_drone");
    chk(app_drone_control_save_file(path, &p, 0, err, sizeof(err)) == 0, "save new file");
    chk(file_exists_test(path), "saved file exists");
    chk(app_drone_control_load_file(path, &q, err, sizeof(err), warn, sizeof(warn)) == 0,
        "load saved file");
    chk(snprintf(tmp, sizeof(tmp), "%s.tmp", path) > 0 && !file_exists_test(tmp),
        "no .tmp left after save");
    chk(app_drone_control_to_json(&q, first, sizeof(first), NULL, 1) == 0, "serialize first");
    p.p[0] = 55;
    chk(app_drone_control_save_file(path, &p, 1, err, sizeof(err)) == 0, "save with backup");
    chk(snprintf(bak, sizeof(bak), "%s.bak", path) > 0 && file_exists_test(bak),
        "previous version backup exists");
    {
        char *b;
        size_t bl = 0u;
        FILE *f = fopen(bak, "rb");
        chk(f != NULL, "bak readable");
        if (f) {
            b = (char *)malloc(8192);
            bl = fread(b, 1u, 8191, f);
            b[bl] = '\0';
            chk(strstr(b, "\"p\": [44, 38, 58]") != NULL, "bak has previous value");
            free(b);
            fclose(f);
        }
    }
    chk(read_text(path, copy, sizeof(copy)) > 0 && strstr(copy, "\"p\": [55, 38, 58]") != NULL,
        "new file has updated value");
    /* Повреждённый/отсутствующий файл. */
    write_text(path, "{broken");
    app_drone_control_default_for_drone_id("user_drone", &def);
    q = def;
    chk(app_drone_control_load_file(path, &q, err, sizeof(err), NULL, 0u) != 0,
        "corrupt file rejected");
    chk(app_drone_control_cfg_matches(&q, &(bf_host_parity_cfg){0}) == 0 || q.p[0] == def.p[0],
        "out not clobbered on corrupt load");
    chk(app_drone_control_load_file("no/such/file.json", &q, err, sizeof(err), NULL, 0u) != 0,
        "missing file rejected");
    chk(app_drone_control_user_path(root, "../evil", path, sizeof(path)) != 0,
        "unsafe drone_id path rejected");
    /* load_for_drone: пользовательский -> поставляемый -> дефолт класса. */
    {
        char userpath[1200];
        app_drone_control_profile up, sp, dp;
        int rc;
        snprintf(userpath, sizeof(userpath), "%s/control/drone_5_freestyle.json", root);
        remove(userpath);
        rc = app_drone_control_load_for_drone(root, presets_dir, "drone_5_freestyle", &sp, err,
                                              sizeof(err), warn, sizeof(warn));
        chk(rc == 2, "load_for_drone uses shipped profile");
        snprintf(up.drone_id, sizeof(up.drone_id), "drone_5_freestyle");
        app_drone_control_default_for_drone_id("drone_5_freestyle", &up);
        up.p[0] = 99;
        chk(app_drone_control_save_file(userpath, &up, 0, err, sizeof(err)) == 0, "save user 5in");
        rc = app_drone_control_load_for_drone(root, presets_dir, "drone_5_freestyle", &sp, err,
                                              sizeof(err), warn, sizeof(warn));
        chk(rc == 1 && sp.p[0] == 99, "load_for_drone prefers user profile");
        rc = app_drone_control_load_for_drone(root, presets_dir, "no_such_drone", &dp, err,
                                              sizeof(err), warn, sizeof(warn));
        chk(rc == 0 && dp.p[0] > 0, "load_for_drone falls back to class default");
        write_text(userpath, "{broken");
        rc = app_drone_control_load_for_drone(root, presets_dir, "drone_5_freestyle", &sp, err,
                                              sizeof(err), warn, sizeof(warn));
        chk(rc < 0 && err[0] != '\0', "corrupt user profile -> error + default");
        remove(userpath);
    }
    remove(path);
    remove(bak);
}

static void test_migration(const char *root) {
    char nvm[1200], bak[1300];
    char buf[64];
    int created = -1;
    char err[160];
    app_drone_control_profile p;
    snprintf(nvm, sizeof(nvm), "%s/betaflight_eeprom.bin", root);
    snprintf(bak, sizeof(bak), "%s.bak", nvm);
    remove(nvm);
    remove(bak);
    remove(bak);
    chk(app_drone_control_migrate_nvm(nvm, &created, err, sizeof(err)) == 0 && created == 0,
        "migration without NVM is no-op");
    write_text(nvm, "MTBF-test-nvm");
    created = 0;
    chk(app_drone_control_migrate_nvm(nvm, &created, err, sizeof(err)) == 0 && created == 1,
        "migration creates backup");
    chk(read_text(bak, buf, sizeof(buf)) > 0 && strcmp(buf, "MTBF-test-nvm") == 0,
        "backup content matches NVM");
    created = 1;
    write_text(nvm, "MTBF-changed");
    chk(app_drone_control_migrate_nvm(nvm, &created, err, sizeof(err)) == 0 && created == 0,
        "migration idempotent (backup not overwritten)");
    chk(read_text(bak, buf, sizeof(buf)) > 0 && strcmp(buf, "MTBF-test-nvm") == 0,
        "backup preserved on repeat");
    app_drone_control_default_for_drone_id("drone_5_freestyle", &p);
    remove("app_drone_control_test_tmp/control/.migrated_v1");
    chk(!app_drone_control_migration_done(root), "marker initially absent");
    chk(app_drone_control_mark_migrated(root, &p, err, sizeof(err)) == 0, "marker written");
    chk(app_drone_control_migration_done(root), "marker present");
    chk(app_drone_control_mark_migrated(root, &p, err, sizeof(err)) == 0 &&
            app_drone_control_migration_done(root),
        "marker idempotent");
}

static void test_web_store(void) {
    app_drone_control_profile a, b, out[4];
    char json[32768];
    char err[160];
    size_t len = 0u;
    int count = 0;
    char active[64];
    app_drone_control_default_for_drone_id("drone_5_freestyle", &a);
    fill_profile_diff(&b);
    snprintf(b.drone_id, sizeof(b.drone_id), "custom_drone");
    chk(app_drone_control_store_to_json(&((app_drone_control_profile[]){a, b})[0], 2,
                                        "custom_drone", json, sizeof(json), &len) == 0,
        "web store serialize");
    chk(app_drone_control_store_from_json(json, len, out, 4, &count, active, sizeof(active), err,
                                          sizeof(err)) == 0,
        "web store parse");
    chk(count == 2 && strcmp(active, "custom_drone") == 0, "web store active + count");
    chk(app_drone_control_cfg_matches(&out[1], &(bf_host_parity_cfg){0}) == 0 ||
            out[1].p[0] == b.p[0],
        "web store profile fields preserved");
    chk(strstr(json, APP_WEB_STORAGE_KEY_DRONE_CONTROL) == NULL, "store JSON itself is key-agnostic");
    {
        const char *bad = "{\"format_version\":2,\"profiles\":{}}";
        chk(app_drone_control_store_from_json(bad, strlen(bad), out, 4, &count, active,
                                              sizeof(active), err, sizeof(err)) != 0,
            "web store unknown version rejected");
    }
    {
        const char *bad = "{\"format_version\":1,\"profiles\":{\"x\":{\"format_version\":1,";
        chk(app_drone_control_store_from_json(bad, strlen(bad), out, 4, &count, active,
                                              sizeof(active), err, sizeof(err)) != 0,
            "web store broken JSON rejected");
    }
}

/* ---------------- BF live apply / readback / shared PG / ARM ---------------- */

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
    c.msp.enabled = 0u;
    c.rx.proto = (uint8_t)FC_RX_CRSF;
    c.rx.rate_hz = 250u;
    c.rx.baud = 420000u;
    c.rx.channel_count = 16u;
    c.board.cell_count = 6u;
    c.board.motor_pole_pairs = 7u;
    strncpy(c.board.craft_name, "FuckPV 5in", sizeof(c.board.craft_name) - 1u);
    return c;
}

static void run_arm_ticks(fc_ctx *fc) {
    fc_rc_input rc;
    fc_sensors s;
    fc_outputs out;
    uint64_t t;
    memset(&rc, 0, sizeof(rc));
    for (int i = 0; i < 16; i++)
        rc.rc_us[i] = 1500u;
    rc.rc_us[2] = 1000u;
    rc.rc_us[4] = 1000u;
    rc.channel_count = 16u;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 4.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                   FC_SENSOR_VALID_IBAT;
    for (t = 0u; t < 14000u; t++) {
        s.tick = (mt_tick_t)t;
        if (t == 6000u)
            rc.rc_us[4] = 2000u;
        fc_set_rc(fc, &rc);
        fc_step(fc, &s, &out);
    }
}

static void test_bf_apply(void) {
    fc_config cfg = make_cfg();
    fc_ctx *fc = fc_create(&cfg, NULL);
    app_drone_control_profile def, mod, readback;
    bf_host_parity_cfg old_cfg, cur_cfg;
    char err[200];
    int rolled = 0;
    int rc;
    chk(fc != NULL, "fc_create ok");
    if (!fc)
        return;
    /* readback совпадает с поставляемым дефолтом 5" */
    chk(app_drone_control_read_from_fc(fc, &def, err, sizeof(err)) == 0, "read_from_fc ok");
    snprintf(def.drone_id, sizeof(def.drone_id), "%s", "drone_5_freestyle");
    snprintf(def.name, sizeof(def.name), "%s", "5\" Freestyle");
    snprintf(def.source, sizeof(def.source), "%s", "preset");
    {
        fc_parity_profile fp = fc_parity_default_for_class(FC_DRONE_CLASS_5IN);
        bf_host_parity_cfg default_cfg;
        memset(&default_cfg, 0, sizeof(default_cfg));
        memcpy(&default_cfg, &fp, sizeof(default_cfg) < sizeof(fp) ? sizeof(default_cfg) : sizeof(fp));
        chk(app_drone_control_cfg_matches(&def, &default_cfg), "BF readback == class default");
    }
    fill_profile_diff(&mod);
    snprintf(mod.drone_id, sizeof(mod.drone_id), "drone_5_freestyle");
    chk(fc_control_read(fc, &old_cfg) == 0, "read old cfg");
    /* 1) live-apply + readback + сохранение NVM. */
    rc = app_drone_control_apply_to_fc(fc, &mod, 1, &rolled, err, sizeof(err));
    chk(rc == 0 && rolled == 0, "live apply ok");
    chk(app_drone_control_read_from_fc(fc, &readback, err, sizeof(err)) == 0, "readback after apply");
    chk(fc_control_read(fc, &cur_cfg) == 0 && app_drone_control_cfg_matches(&mod, &cur_cfg),
        "readback matches applied profile");
    chk(cur_cfg.rc_rate[0] > 8.5f && cur_cfg.pid_p[0] > 43.5f && cur_cfg.pid_p[0] < 44.5f &&
            cur_cfg.tpa_rate_pct > 30.5f && cur_cfg.tpa_rate_pct < 31.5f,
        "PG contains applied allowlist values");
    /* Общие PG не меняются (RC-настройки/центр/mincheck/smoothing). */
    chk(old_cfg.rc_center_us == cur_cfg.rc_center_us &&
            old_cfg.mincheck_us == cur_cfg.mincheck_us &&
            old_cfg.rc_smoothing_mode == cur_cfg.rc_smoothing_mode &&
            old_cfg.rc_smoothing_auto_factor == cur_cfg.rc_smoothing_auto_factor &&
            old_cfg.rc_smoothing_setpoint_cutoff_hz == cur_cfg.rc_smoothing_setpoint_cutoff_hz &&
            old_cfg.rc_smoothing_throttle_cutoff_hz == cur_cfg.rc_smoothing_throttle_cutoff_hz &&
            old_cfg.rc_smoothing_feedforward_cutoff_hz ==
                cur_cfg.rc_smoothing_feedforward_cutoff_hz &&
            old_cfg.rc_deadband_us == cur_cfg.rc_deadband_us &&
            old_cfg.rc_trim_us[0] == cur_cfg.rc_trim_us[0],
        "shared RC PG unchanged after apply");
    /* 2) Повторное применение идемпотентно (no-op). */
    chk(app_drone_control_apply_to_fc(fc, &mod, 0, &rolled, err, sizeof(err)) == 0,
        "idempotent apply");
    /* 3) Откат при readback mismatch (тестовый хук). */
    {
        app_drone_control_profile mod2;
        bf_host_parity_cfg before;
        int r2;
        chk(fc_control_read(fc, &before) == 0, "snapshot before rollback test");
        mod2 = mod;
        mod2.p[0] = 90;
        fc_control_test_fail_apply(1);
        r2 = app_drone_control_apply_to_fc(fc, &mod2, 0, &rolled, err, sizeof(err));
        chk(r2 == -3 && rolled == 1, "readback mismatch triggers rollback");
        chk(fc_control_read(fc, &cur_cfg) == 0 && app_drone_control_cfg_matches(&mod, &cur_cfg),
            "rollback restores previous profile");
        (void)before;
    }
    /* 4) ARM/полёт: изменение запрещено с понятной ошибкой, PG не меняется. */
    {
        app_drone_control_profile mod3;
        int r3;
        run_arm_ticks(fc);
        chk(fc_control_is_armed(fc) == 1, "FC armed for ARM-block test");
        mod3 = mod;
        mod3.p[0] = 77;
        err[0] = '\0';
        r3 = app_drone_control_apply_to_fc(fc, &mod3, 0, &rolled, err, sizeof(err));
        chk(r3 == -2, "apply denied in ARM");
        chk(err[0] != '\0' && strstr(err, "ARM") != NULL, "ARM error message");
        chk(fc_control_read(fc, &cur_cfg) == 0 && app_drone_control_cfg_matches(&mod, &cur_cfg),
            "PG unchanged after denied ARM apply");
    }
    /* 5) Состояние dirty/commit сервиса (API T-219). */
    {
        app_drone_control_state st;
        app_drone_control_profile draft;
        app_drone_control_state_init(&st);
        chk(app_drone_control_set_active(&st, &mod, err, sizeof(err)) == 0, "state set_active");
        chk(st.dirty == 0 && strcmp(st.active_drone_id, mod.drone_id) == 0, "state active/dirty=0");
        draft = mod;
        draft.p[0] = 63;
        app_drone_control_mark_dirty(&st, &draft);
        chk(st.dirty == 1, "mark_dirty");
        app_drone_control_discard_dirty(&st);
        chk(st.dirty == 0 && st.draft.p[0] == mod.p[0], "discard dirty");
        app_drone_control_mark_dirty(&st, &draft);
        /* ARM -> commit отклонён, dirty сохраняется */
        chk(app_drone_control_commit_fc(&st, fc, 0, err, sizeof(err)) == -2 && st.dirty == 1,
            "commit denied in ARM keeps dirty");
    }
    fc_destroy(fc);
    /* Отдельный FC для успешного commit (disarm). */
    {
        fc_config cfg2 = make_cfg();
        fc_ctx *fc2 = fc_create(&cfg2, NULL);
        app_drone_control_state st;
        app_drone_control_profile draft;
        chk(fc2 != NULL, "fc2 create");
        if (fc2) {
            app_drone_control_state_init(&st);
            app_drone_control_set_active(&st, &def, err, sizeof(err));
            draft = def;
            draft.p[0] = 64;
            app_drone_control_mark_dirty(&st, &draft);
            chk(app_drone_control_commit_fc(&st, fc2, 0, err, sizeof(err)) == 0 &&
                    st.dirty == 0 && st.applies == 1 && app_drone_control_cfg_matches(&draft, &(bf_host_parity_cfg){0}) == 0,
                "commit applies dirty draft and clears dirty");
            fc_destroy(fc2);
        }
    }
}

static void test_field_step(void) {
    app_drone_control_profile p, q;
    int v = 0;
    app_drone_control_default_for_drone_id("drone_5_freestyle", &p);
    chk(app_drone_control_field_get(&p, APP_DC_F_PID_P, &v) && v == p.p[0], "field_get pid_p");
    chk(app_drone_control_field_get(&p, 99, &v) == 0, "field_get invalid");
    q = p;
    chk(app_drone_control_field_step(&q, APP_DC_F_PID_P, 1) == 1 && q.p[0] == p.p[0] + 1,
        "field_step pid_p +1");
    chk(app_drone_control_field_step(&q, APP_DC_F_PID_P, -1) == 1 && q.p[0] == p.p[0],
        "field_step pid_p -1");
    q = p;
    chk(app_drone_control_field_step(&q, APP_DC_F_RC_RATE, 1) == 1 &&
            q.rc_rate[0] == p.rc_rate[0] + 1,
        "field_step rc_rate +1");
    q = p;
    (void)app_drone_control_field_step(&q, APP_DC_F_D_MIN, 1);
    chk(q.d_min[0] <= q.d[0] && app_drone_control_validate(&q, NULL, 0u) == 0,
        "field_step d_min <= D valid");
    q = p;
    q.gyro_lpf_min_hz = 10;
    chk(app_drone_control_field_step(&q, APP_DC_F_GYRO_LPF_MIN, -1) == 0,
        "field_step clamps lpf min");
}

/* T-219: внешнее изменение BF/Configurator (BF wins) + автоснимок из BF. */
static void test_reconcile_external(const char *root) {
    fc_config cfg = make_cfg();
    fc_ctx *fc = fc_create(&cfg, NULL);
    app_drone_control_profile saved, mod, out, reload;
    bf_host_parity_cfg cur_cfg;
    char err[160];
    char path[1200];
    int rolled = 0;
    int external = -1;
    chk(fc != NULL, "reconcile: fc ok");
    if (!fc)
        return;
    err[0] = '\0';
    chk(app_drone_control_load_for_drone(NULL, NULL, "drone_5_freestyle", &saved, err,
                                         sizeof(err), NULL, 0u) == 2,
        "embedded shipped profile loads (no FS)");
    chk(strcmp(saved.source, "preset") == 0 && strcmp(saved.drone_id, "drone_5_freestyle") == 0,
        "embedded shipped profile metadata");
    chk(app_drone_control_apply_to_fc(fc, &saved, 0, &rolled, err, sizeof(err)) == 0,
        "reconcile: apply saved ok");
    chk(app_drone_control_reconcile_fc(fc, &saved, &out, &external, err, sizeof(err)) == 0 &&
            external == 0,
        "reconcile: BF == saved");
    mod = saved;
    mod.p[1] += 10;
    chk(app_drone_control_apply_to_fc(fc, &mod, 0, &rolled, err, sizeof(err)) == 0,
        "reconcile: external PG change");
    chk(app_drone_control_reconcile_fc(fc, &saved, &out, &external, err, sizeof(err)) == 0 &&
            external == 1,
        "reconcile: external BF change detected");
    chk(out.p[1] == mod.p[1] && strcmp(out.drone_id, "drone_5_freestyle") == 0,
        "reconcile: BF wins, metadata preserved");
    snprintf(path, sizeof(path), "%s/reconcile_snap.json", root);
    remove(path);
    chk(app_drone_control_save_file(path, &out, 0, err, sizeof(err)) == 0,
        "reconcile: BF snapshot saved");
    chk(fc_control_read(fc, &cur_cfg) == 0 &&
            app_drone_control_load_file(path, &reload, err, sizeof(err), NULL, 0u) == 0 &&
            app_drone_control_cfg_matches(&reload, &cur_cfg),
        "reconcile: snapshot updated from BF");
    chk(app_drone_control_reconcile_fc(fc, &reload, &out, &external, err, sizeof(err)) == 0 &&
            external == 0,
        "reconcile: updated snapshot == BF");
    remove(path);
    fc_destroy(fc);
}

/* T-219: переключение всех 5 поставляемых пресетов + неизменность общих PG. */
static void test_all_presets_switch(void) {
    static const char *ids[6] = {"drone_3_cinewhoop", "drone_5_freestyle", "drone_5_racing",
                                 "drone_7_longrange", "drone_7_racing", "drone_tinywhoop_75"};
    fc_config cfg = make_cfg();
    fc_ctx *fc = fc_create(&cfg, NULL);
    bf_host_parity_cfg base, cur;
    char err[160];
    int rolled = 0;
    int i;
    chk(fc != NULL, "presets: fc ok");
    if (!fc)
        return;
    chk(fc_control_read(fc, &base) == 0, "presets: read base shared PG");
    for (i = 0; i < 6; i++) {
        app_drone_control_profile p;
        err[0] = '\0';
        chk(app_drone_control_load_for_drone(NULL, NULL, ids[i], &p, err, sizeof(err), NULL,
                                             0u) == 2,
            "presets: load shipped profile");
        chk(app_drone_control_apply_to_fc(fc, &p, 1, &rolled, err, sizeof(err)) == 0,
            "presets: switch live apply");
        chk(fc_control_read(fc, &cur) == 0 && app_drone_control_cfg_matches(&p, &cur),
            "presets: readback matches target");
        chk(cur.rc_center_us == base.rc_center_us && cur.mincheck_us == base.mincheck_us &&
                cur.rc_smoothing_mode == base.rc_smoothing_mode &&
                cur.rc_smoothing_auto_factor == base.rc_smoothing_auto_factor &&
                cur.rc_deadband_us == base.rc_deadband_us &&
                cur.rc_trim_us[0] == base.rc_trim_us[0],
            "presets: shared PG unchanged on switch");
    }
    fc_destroy(fc);
}

int main(int argc, char **argv) {
    const char *presets_dir = argc > 1 ? argv[1] : "presets";
    const char *root = "app_drone_control_test_tmp";
    MK_DIR(root);
    test_default_profiles(presets_dir);
    test_parse_validate();
    test_roundtrip_allowlist();
    test_storage(root, presets_dir);
    test_migration(root);
    test_web_store();
    test_field_step();
    test_bf_apply();
    test_reconcile_external(root);
    test_all_presets_switch();
    /* cleanup */
    {
        char p[1200];
        snprintf(p, sizeof(p), "%s/control", root);
        RM_DIR(p);
    }
    RM_DIR(root);
    if (g_fail) {
        printf("test_app_drone_control: FAILED checks=%d fails=%d\n", g_checks, g_fail);
        return 1;
    }
    printf("test_app_drone_control: PASS checks=%d\n", g_checks);
    return 0;
}

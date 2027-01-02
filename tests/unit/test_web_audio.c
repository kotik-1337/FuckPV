/* test_web_audio.c — T-259: unit-тесты web-аудио (маппинг настроек ->
 * as_config/as_drone_desc, телеметрия/события, контракт mt_web_audio_info).
 */
#include "app_web_audio.h"
#include "audio_internal.h" /* T-262: profile_cur/os_factor_cur */
#include "cp_world_esc.h"
#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"
#include "mt_web.h"
#include "ui_gfx.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

static int g_checks;
static int g_fails;

static void check(int cond, const char *msg) {
    g_checks++;
    if (!cond) {
        g_fails++;
        fprintf(stderr, "FAIL: %s\n", msg);
    }
}

static void test_info_contract(void) {
    mt_web_audio_info info;
    check(MT_WEB_AUDIO_INFO_WORDS == 65u && MT_WEB_AUDIO_INFO_SIZE == 388u,
          "T-266: info contract words 65 / bytes 388");
    check(sizeof(mt_web_audio_info) == (size_t)MT_WEB_AUDIO_INFO_SIZE,
          "sizeof(mt_web_audio_info) == 388");
    check(offsetof(mt_web_audio_info, last_error) == MT_WEB_AUDIO_INFO_WORDS * 4u,
          "last_error offset == 260");
    check(offsetof(mt_web_audio_info, motors_pct) == 17u * 4u &&
              offsetof(mt_web_audio_info, props_pct) == 18u * 4u &&
              offsetof(mt_web_audio_info, desc_prop_gain_permille) == 59u * 4u &&
              offsetof(mt_web_audio_info, os_factor) == 63u * 4u &&
              offsetof(mt_web_audio_info, os_setting) == 64u * 4u,
          "T-266: motors/props/prop_gain/os_factor/os_setting word offsets");
    memset(&info, 0, sizeof(info));
    check(mt_web_get_audio_info(NULL) == MT_WEB_ERR_INVALID, "audio_info: NULL -> invalid");
    check(mt_web_get_audio_info(&info) == MT_WEB_ERR_INVALID,
          "audio_info: struct_size=0 -> invalid");
    info.struct_size = (uint32_t)sizeof(info);
    check(mt_web_get_audio_info(&info) == MT_WEB_ERR_STATE,
          "audio_info: до runtime_init -> state");
    check(mt_web_audio_render(0) == NULL && mt_web_audio_render(512) == NULL,
          "audio_render: до runtime_init -> NULL");
    check(mt_web_audio_set_page_state(1, 0) == MT_WEB_ERR_STATE,
          "audio page_state: до runtime_init -> state");
    check(mt_web_audio_sync() == MT_WEB_ERR_STATE, "audio_sync: до runtime_init -> state");
}

static void test_mix_mapping(void) {
    ui_audio_settings s;
    app_web_audio_mix m;
    uint32_t p = 0, res = 0, bf = 0;
    ui_audio_defaults(&s);
    check(app_web_audio_build_mix(&s, &m) == 1, "mix: defaults ok");
    check(m.profile == (uint32_t)AS_PROFILE_AUTO && m.api_block_frames == 0u, "mix: auto profile");
    check(m.oversampling == UI_AUDIO_OVERSAMPLING_AUTO && m.os_factor == 0u,
          "mix: default oversampling auto / os_factor 0");
    check(app_web_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_AUTO) == AS_OVERSAMPLING_AUTO &&
              app_web_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X2) == AS_OVERSAMPLING_X2 &&
              app_web_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X4) == AS_OVERSAMPLING_X4 &&
              app_web_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X8) == AS_OVERSAMPLING_X8 &&
              app_web_audio_map_oversampling(99) == AS_OVERSAMPLING_AUTO,
          "mix: oversampling UI -> factor mapping");
    check(m.master_gain > 0.699f && m.master_gain < 0.701f, "mix: master 70% -> 0.70");
    check(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY && m.beep_strength == 40u,
          "mix: default Bluejay/40");
    check(m.block_frames == ((m.profile_resolved == (uint32_t)AS_PROFILE_LOW) ? 512u : 256u),
          "mix: block_frames by profile");
    app_web_audio_map_quality(UI_AUDIO_QUALITY_LOW, &p, &res, &bf);
    check(p == (uint32_t)AS_PROFILE_LOW && res == (uint32_t)AS_PROFILE_LOW && bf == 512u,
          "quality low -> LOW/512");
    app_web_audio_map_quality(UI_AUDIO_QUALITY_MEDIUM, &p, &res, &bf);
    check(p == (uint32_t)AS_PROFILE_MEDIUM && bf == 256u, "quality medium -> MEDIUM/256");
    app_web_audio_map_quality(UI_AUDIO_QUALITY_HIGH, &p, &res, &bf);
    check(p == (uint32_t)AS_PROFILE_HIGH && bf == 256u, "quality high -> HIGH/256");
    app_web_audio_map_quality(UI_AUDIO_QUALITY_AUTO, &p, &res, &bf);
    check(p == (uint32_t)AS_PROFILE_AUTO, "quality auto -> AUTO");
    s.quality = UI_AUDIO_QUALITY_LOW;
    s.oversampling = UI_AUDIO_OVERSAMPLING_X8;
    s.master = 45u;
    s.motors = 0u;
    s.props = 0u;
    s.wind = 0u;
    s.beeps = 100u;
    s.beep_profile = UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    check(app_web_audio_build_mix(&s, &m) == 1, "mix: custom ok");
    check(m.profile == (uint32_t)AS_PROFILE_LOW && m.block_frames == 512u &&
              m.api_block_frames == 512u && m.master_gain > 0.449f &&
              m.master_gain < 0.451f && m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S &&
              m.beep_strength == 50u && m.oversampling == UI_AUDIO_OVERSAMPLING_X8 &&
              m.os_factor == AS_OVERSAMPLING_X8,
          "mix: custom values low/45%/BLHeli_S/50/oversampling x8");
    s.beeps = 0u;
    app_web_audio_build_mix(&s, &m);
    check(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE, "mix: beeps=0 -> NONE");
    s.beeps = 80u;
    s.beep_profile = UI_AUDIO_BEEP_PROFILE_OFF;
    app_web_audio_build_mix(&s, &m);
    check(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE, "mix: beep profile off -> NONE");
    s.beep_profile = UI_AUDIO_BEEP_PROFILE_BLUEJAY;
    s.beeps = 5u;
    app_web_audio_build_mix(&s, &m);
    check(m.beep_strength == 3u, "mix: 5% -> strength 3");
}

/* T-262: quality UI -> profile + per-layer OS factor x2/x4/x8 в ядре (web-путь). */
static void test_quality_profile_osf(void) {
    ui_audio_settings s;
    app_web_audio_mix m;
    as_config cfg;
    float buf[512u * 2u];
    uint32_t auto_resolved = (uint32_t)AS_PROFILE_MEDIUM;
#if defined(__EMSCRIPTEN__)
    auto_resolved = (uint32_t)AS_PROFILE_LOW;
#endif
    ui_audio_defaults(&s);
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.sample_rate = 48000u;
    cfg.channels = 2u;
    cfg.profile = (uint8_t)AS_PROFILE_AUTO;
    cfg.block_frames = 0u;
    check(as_init(&cfg, 48000u, 0u) == MT_OK, "osf: as_init AUTO ok");
    /* AUTO (дефолт): Low на WASM / Medium на desktop. */
    check(app_web_audio_build_mix(&s, &m) == 1 && m.profile == (uint32_t)AS_PROFILE_AUTO,
          "osf: default AUTO mix");
    as_set_profile((as_profile)m.profile);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)auto_resolved &&
              as__g.os_factor_cur == ((auto_resolved == (uint32_t)AS_PROFILE_LOW) ? 2u : 4u),
          "osf: AUTO resolves x2 (WASM Low) / x4 (desktop Medium)");
    s.quality = UI_AUDIO_QUALITY_LOW;
    check(app_web_audio_build_mix(&s, &m) == 1 && m.profile == (uint32_t)AS_PROFILE_LOW &&
              m.block_frames == 512u,
          "osf: Low mix -> profile LOW block 512");
    as_set_profile((as_profile)m.profile);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)AS_PROFILE_LOW && as__g.os_factor_cur == 2u,
          "osf: Low applies x2");
    s.quality = UI_AUDIO_QUALITY_MEDIUM;
    check(app_web_audio_build_mix(&s, &m) == 1 && m.profile == (uint32_t)AS_PROFILE_MEDIUM,
          "osf: Medium mix");
    as_set_profile((as_profile)m.profile);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)AS_PROFILE_MEDIUM && as__g.os_factor_cur == 4u,
          "osf: Medium applies x4");
    s.quality = UI_AUDIO_QUALITY_HIGH;
    check(app_web_audio_build_mix(&s, &m) == 1 && m.profile == (uint32_t)AS_PROFILE_HIGH,
          "osf: High mix");
    as_set_profile((as_profile)m.profile);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH && as__g.os_factor_cur == 8u,
          "osf: High applies x8");
    /* T-266: независимая настройка oversampling переопределяет профиль. */
    s.oversampling = UI_AUDIO_OVERSAMPLING_X2;
    check(app_web_audio_build_mix(&s, &m) == 1 && m.profile == (uint32_t)AS_PROFILE_HIGH &&
              m.os_factor == AS_OVERSAMPLING_X2,
          "osf: High + explicit x2 mix");
    as_set_oversampling(m.os_factor);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH && as__g.os_factor_cur == 2u &&
              as_get_oversampling() == 2u,
          "osf: quality High + explicit x2 -> x2");
    s.oversampling = UI_AUDIO_OVERSAMPLING_AUTO;
    app_web_audio_build_mix(&s, &m);
    as_set_oversampling(m.os_factor);
    as_render(buf, 256u, 2u);
    check(as__g.os_factor_cur == 8u, "osf: explicit auto returns High x8");
    as_shutdown();
}

static int web_near(float a, float b, float tol) {
    float d = a - b;
    if (d < 0.0f) d = -d;
    return d <= tol;
}

static void make_web_drone(cp_desc *drone) {
    int i;
    memset(drone, 0, sizeof(*drone));
    for (i = 0; i < 4; i++) {
        drone->powertrain.motor[i].kv = 4600.0f;
        drone->powertrain.motor[i].pole_pairs = 7u;
        drone->powertrain.prop[i].diameter_m = 0.0762f;
        drone->powertrain.prop[i].pitch_m = 0.0635f;
        drone->powertrain.prop[i].blades = 3u;
        drone->powertrain.esc[i].pwm_khz = 48u;
        drone->body.spin_dir[i] = (i < 2) ? 1.0f : -1.0f;
        drone->body.arm_pos_m[i][0] = (i == 0 || i == 2) ? 0.0495f : -0.0495f;
        drone->body.arm_pos_m[i][1] = (i == 0 || i == 3) ? 0.0495f : -0.0495f;
    }
    drone->powertrain.battery.cells_series = 4u;
}

/* T-263: имитация не-reinit ветки rt_audio_sync_from_settings + rt_audio_apply_desc
 * (master/profile/desc без сброса фаз). */
static int web_apply_live(const cp_desc *drone, const ui_audio_settings *s) {
    app_web_audio_mix m;
    app_web_audio_desc_diag diag;
    as_drone_desc d;
    if (app_web_audio_build_mix(s, &m) != 1) return 0;
    as_set_master_gain(m.master_gain);
    as_set_profile((as_profile)m.profile);
    (void)as_set_oversampling(m.os_factor);
    if (app_web_audio_build_desc(drone, s, &d, &diag) != 1) return 0;
    return as_set_drone_desc(&d) == MT_OK ? 1 : 0;
}

static void test_live_settings_core(void) {
    cp_desc drone;
    ui_audio_settings base, s1, s2, final, sh;
    app_web_audio_mix mix, mix_h;
    app_web_audio_desc_diag diag;
    as_config cfg;
    as_drone_desc d;
    as_stats stats;
    float buf[512u * 2u];
    uint32_t expected_osf;
    int i;

    make_web_drone(&drone);
    ui_audio_defaults(&base);
    check(app_web_audio_build_mix(&base, &mix) == 1, "live web: initial mix");
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.sample_rate = 48000u;
    cfg.master_gain = mix.master_gain;
    cfg.profile = (uint8_t)mix.profile;
    cfg.channels = 2u;
    cfg.block_frames = (uint16_t)mix.api_block_frames;
    check(as_init(&cfg, 48000u, 0u) == MT_OK, "live web: core init");
    as_set_master_gain(mix.master_gain);
    as_set_muted(1u); /* gate закрыт: меню/blur/скрытая вкладка */
    check(app_web_audio_build_desc(&drone, &base, &d, &diag) == 1 &&
              as_set_drone_desc(&d) == MT_OK,
          "live web: initial desc queued");
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = (uint32_t)sizeof(stats);
    as_get_stats(&stats);
    check(stats.blocks_rendered == 0u, "live web: no render while gate closed");

    /* 3 изменения подряд без рендера (нечётное число desc-сетов после старта:
     * при старом parity последний desc терялся). */
    s1 = base;
    s1.master = 20u;
    s1.motors = 20u;
    s1.props = 20u;
    s1.wind = 20u;
    s1.beeps = 20u;
    s1.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF;
    s1.mute_unfocused = 0u;
    check(web_apply_live(&drone, &s1) == 1, "live web: update #1 queued");
    s2 = s1;
    s2.master = 35u;
    s2.motors = 40u;
    s2.props = 30u;
    s2.wind = 40u;
    s2.beeps = 100u;
    s2.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLUEJAY;
    s2.mute_unfocused = 1u;
    s2.oversampling = UI_AUDIO_OVERSAMPLING_X2;
    check(web_apply_live(&drone, &s2) == 1, "live web: update #2 queued");
    final = s2;
    final.master = 65u;
    final.motors = 50u;
    final.props = 40u;
    final.wind = 30u;
    final.beeps = 60u;
    final.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    final.mute_unfocused = 0u;
    final.oversampling = UI_AUDIO_OVERSAMPLING_X8;
    check(web_apply_live(&drone, &final) == 1, "live web: update #3 queued");
    check(web_near(as_get_master_gain(), 0.65f, 1e-6f) &&
              as_atomic_load_u32(&as__g.muted) == 1u,
          "live web: master updated atomically, output still muted");
    as_get_stats(&stats);
    check(stats.blocks_rendered == 0u, "live web: still no render before gate opens");
    check(app_web_audio_output_wanted(&final, 1, 1, 1, 0, 0, 1, 0) == 1,
          "live web: final mute_unfocused=0 allows audio on focus loss");
    check(app_web_audio_output_wanted(&final, 1, 1, 1, 0, 1, 1, 0) == 1,
          "live web: final enabled=1 gate open");
    {
        ui_audio_settings off = final;
        off.enabled = 0u;
        check(app_web_audio_output_wanted(&off, 1, 1, 1, 0, 1, 1, 0) == 0,
              "live web: enabled=0 closes gate");
    }

    /* Открываем gate и рендерим: первый же блок применяет последние настройки. */
    as_set_muted(0u);
    as_render(buf, 256u, 2u);
    check(app_web_audio_build_mix(&final, &mix) == 1 &&
              app_web_audio_build_desc(&drone, &final, &d, &diag) == 1,
          "live web: expected final mapping");
    expected_osf = mix.os_factor ? mix.os_factor
                                 : ((mix.profile_resolved == (uint32_t)AS_PROFILE_LOW) ? 2u : 4u);
    check(expected_osf == 8u, "live web: explicit oversampling x8 in mix");
    as_get_stats(&stats);
    check(stats.blocks_rendered >= 1u, "live web: render processed after gate opens");
    check(web_near(as_get_master_gain(), mix.master_gain, 1e-6f) &&
              web_near(as__g.out_gain_cur, mix.master_gain, 1e-4f),
          "live web: master 65% applied on first resumed block");
    check(as__g.profile_cur == (uint8_t)mix.profile_resolved &&
              as__g.os_factor_cur == expected_osf,
          "live web: AUTO profile resolved / explicit OS x8 applied");
    check(as__g.desc_cur.struct_size == (uint32_t)sizeof(as_drone_desc) &&
              web_near(as__g.desc_cur.motor_gain, 0.50f, 1e-6f) &&
              web_near(as__g.desc_cur.prop_gain, 0.40f, 1e-6f) &&
              web_near(as__g.desc_cur.wind_gain_coeff, 0.30f / 900.0f, 1e-8f),
          "live web: final desc motor/prop/wind applied after 3 updates");
    check(as__g.desc_cur.beep_firmware == d.beep_firmware &&
              as__g.desc_cur.beep_strength == d.beep_strength &&
              as__g.desc_cur.startup_beep_enable == d.startup_beep_enable &&
              as__g.desc_cur.beacon_enable == d.beacon_enable &&
              as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH,
          "live web: final beep profile/strength/events/source applied");
    check(as_atomic_load_u32(&as__g.muted) == 0u, "live web: core unmuted");
    {
        as_drone_desc saved = as__g.desc_cur;
        as_render(buf, 256u, 2u);
        check(memcmp(&as__g.desc_cur, &saved, sizeof(saved)) == 0,
              "live web: repeated render keeps final desc stable");
        for (i = 0; i < 256 * 2; i++) {
            if (!(buf[i] > -1.0e6f && buf[i] < 1.0e6f)) break;
        }
        check(i == 256 * 2, "live web: repeated render finite");
    }

    /* quality HIGH: как rt_audio_sync_from_settings при смене resolved-профиля
     * переинициализирует синтезатор и сразу применяет master/desc; без нового полёта. */
    sh = final;
    sh.master = 45u;
    sh.motors = 65u;
    sh.props = 75u;
    sh.wind = 55u;
    sh.beeps = 90u;
    sh.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLUEJAY;
    sh.quality = (uint8_t)UI_AUDIO_QUALITY_HIGH;
    sh.mute_unfocused = 1u;
    sh.oversampling = UI_AUDIO_OVERSAMPLING_X2;
    check(app_web_audio_build_mix(&sh, &mix_h) == 1 &&
              mix_h.profile == (uint32_t)AS_PROFILE_HIGH && mix_h.block_frames == 256u &&
              mix_h.os_factor == AS_OVERSAMPLING_X2,
          "live web: HIGH mix profile/block 256 + explicit x2");
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.sample_rate = 48000u;
    cfg.master_gain = mix_h.master_gain;
    cfg.profile = (uint8_t)mix_h.profile;
    cfg.channels = 2u;
    cfg.block_frames = (uint16_t)mix_h.api_block_frames;
    check(as_init(&cfg, 48000u, 0u) == MT_OK, "live web: HIGH reinit ok");
    as_set_master_gain(mix_h.master_gain);
    (void)as_set_oversampling(mix_h.os_factor);
    as_set_muted(1u);
    check(app_web_audio_build_desc(&drone, &sh, &d, &diag) == 1 &&
              as_set_drone_desc(&d) == MT_OK,
          "live web: HIGH desc queued");
    check(app_web_audio_output_wanted(&sh, 1, 1, 1, 0, 0, 1, 0) == 0,
          "live web: mute_unfocused=1 closes gate on focus loss");
    as_set_muted(0u);
    as_render(buf, 256u, 2u);
    check(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH && as__g.os_factor_cur == 2u,
          "live web: quality HIGH + explicit x2 applied (profile HIGH / x2)");
    check(web_near(as_get_master_gain(), 0.45f, 1e-6f) &&
              web_near(as__g.out_gain_cur, 0.45f, 1e-4f),
          "live web: master 45% applied after quality change");
    check(web_near(as__g.desc_cur.motor_gain, 0.65f, 1e-6f) &&
              web_near(as__g.desc_cur.prop_gain, 0.75f, 1e-6f) &&
              web_near(as__g.desc_cur.wind_gain_coeff, 0.55f / 900.0f, 1e-8f) &&
              as__g.desc_cur.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY &&
              as__g.desc_cur.beep_strength == 45u,
          "live web: latest desc + beep applied with quality change");
    as_shutdown();
}

static void test_desc_and_validate(void) {
    cp_desc drone;
    ui_audio_settings ua;
    as_drone_desc d;
    app_web_audio_desc_diag diag;
    as_config cfg;
    int i;

    memset(&drone, 0, sizeof(drone));
    for (i = 0; i < 4; i++) {
        drone.powertrain.motor[i].kv = 4600.0f;
        drone.powertrain.motor[i].pole_pairs = 7u;
        drone.powertrain.prop[i].diameter_m = 0.0762f;
        drone.powertrain.prop[i].pitch_m = 0.0635f;
        drone.powertrain.prop[i].blades = 3u;
        drone.powertrain.esc[i].pwm_khz = 48u;
        drone.body.spin_dir[i] = (i < 2) ? 1.0f : -1.0f;
        drone.body.arm_pos_m[i][0] = (i == 0 || i == 2) ? 0.0495f : -0.0495f;
        drone.body.arm_pos_m[i][1] = (i == 0 || i == 3) ? 0.0495f : -0.0495f;
    }
    drone.powertrain.battery.cells_series = 4u;
    ui_audio_defaults(&ua);
    ua.motors = 85u;
    ua.props = 55u;
    ua.wind = 35u;
    ua.beeps = 80u;
    ua.beep_profile = UI_AUDIO_BEEP_PROFILE_BLUEJAY;
    check(app_web_audio_build_desc(&drone, &ua, &d, &diag) == 1, "desc: build ok");
    check(d.struct_size == (uint32_t)sizeof(as_drone_desc) && sizeof(as_drone_desc) == 356u,
          "desc: struct_size v1.2 (356)");
    check(d.blades[0] == 3u && d.pole_pairs[0] == 7u && d.pwm_khz[0] == 48u,
          "desc: blades/poles/pwm from preset");
    check(d.spin_dir[0] == 0u && d.spin_dir[2] == 1u, "desc: spin_dir sign mapping");
    check(d.prop_dia_m > 0.076f && d.prop_dia_m < 0.077f && d.prop_pitch_m > 0.063f &&
              d.prop_pitch_m < 0.064f, "desc: prop dia/pitch");
    check(d.rpm_max[0] > 50000.0f && d.rpm_max[0] < 56000.0f, "desc: rpm_max estimate 4S 4600KV");
    check(d.motor_gain > 0.849f && d.motor_gain < 0.851f, "desc: motor_gain 0.85");
    check(d.prop_gain > 0.549f && d.prop_gain < 0.551f, "desc: prop_gain 0.55");
    check(d.wind_gain_coeff > 0.000385f && d.wind_gain_coeff < 0.000392f,
          "desc: wind_gain_coeff 0.35/900");
    check(d.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY && d.beep_strength == 40u &&
              d.beep_source == AS_BEEP_SOURCE_SYNTH,
          "desc: beep Bluejay/40/SYNTH");
    check(diag.prop_dia_mm == 76u && diag.prop_pitch_mm == 64u && diag.blades0 == 3u &&
              diag.motor_gain_permille == 850u && diag.prop_gain_permille == 550u &&
              diag.beep_source == AS_BEEP_SOURCE_SYNTH,
          "desc: diag mm/fields/motors/props/beep_source");
    /* Проверка, что заполненный desc принимается API v1.2. */
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.sample_rate = 48000u;
    cfg.channels = 2u;
    cfg.profile = (uint8_t)AS_PROFILE_LOW;
    check(as_init(&cfg, 48000u, 0u) == MT_OK, "desc: as_init low ok");
    check(as_set_drone_desc(&d) == MT_OK, "desc: as_set_drone_desc accepts mapped desc");

    /* 0 % motors/props/wind -> ненулевые эпсилоны (иначе API трактует 0 как дефолт). */
    ua.motors = 0u;
    ua.props = 0u;
    ua.wind = 0u;
    check(app_web_audio_build_desc(&drone, &ua, &d, &diag) == 1, "desc: zero build ok");
    check(d.motor_gain > 0.0f && d.motor_gain <= 0.001f, "desc: motors 0 -> epsilon");
    check(d.prop_gain > 0.0f && d.prop_gain <= 0.001f, "desc: props 0 -> epsilon");
    check(d.wind_gain_coeff >= 1.0e-9f && d.wind_gain_coeff < 2.0e-9f,
          "desc: wind 0 -> minimal epsilon");
    check(as_set_drone_desc(&d) == MT_OK, "desc: zero settings accepted by API");
    /* cross-gain: motors не меняет prop_gain и наоборот. */
    ua.motors = 100u;
    ua.props = 20u;
    check(app_web_audio_build_desc(&drone, &ua, &d, &diag) == 1 &&
              d.motor_gain > 0.999f && d.prop_gain > 0.199f && d.prop_gain < 0.201f,
          "desc: motors/props independent");
    ua.motors = 20u;
    ua.props = 100u;
    check(app_web_audio_build_desc(&drone, &ua, &d, &diag) == 1 &&
              d.motor_gain > 0.199f && d.motor_gain < 0.201f && d.prop_gain > 0.999f,
          "desc: props/motors independent");
    /* beeps=0 -> события выключены (firmware NONE), профиль Off -> NONE. */
    ua.beeps = 0u;
    ua.beep_profile = UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    check(app_web_audio_build_desc(&drone, &ua, &d, &diag) == 1 &&
              d.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE,
          "desc: beeps=0 -> firmware NONE");
    as_shutdown();
}

static void test_gate_telemetry_impact(void) {
    ui_audio_settings ua;
    cp_state st;
    as_telemetry t;
    as_impact imp;
    check(app_web_audio_output_wanted(NULL, 1, 1, 1, 0, 1, 1, 0) == 0, "gate: NULL settings");
    ui_audio_defaults(&ua);
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 1, 1, 0) == 1, "gate: all ok -> 1");
    check(app_web_audio_output_wanted(&ua, 0, 1, 1, 0, 1, 1, 0) == 0, "gate: no flight -> 0");
    check(app_web_audio_output_wanted(&ua, 1, 0, 1, 0, 1, 1, 0) == 0, "gate: menu -> 0");
    check(app_web_audio_output_wanted(&ua, 1, 1, 0, 0, 1, 1, 0) == 0, "gate: modal -> 0");
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 1, 1, 1, 0) == 0, "gate: loading -> 0");
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 0, 1, 0) == 0,
          "gate: blur + mute_unfocused -> 0");
    ua.mute_unfocused = 0u;
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 0, 1, 0) == 1,
          "gate: blur без mute_unfocused -> 1");
    ua.enabled = 0u;
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 1, 1, 0) == 0, "gate: disabled -> 0");
    ui_audio_defaults(&ua);
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 1, 0, 0) == 0, "gate: hidden -> 0");
    check(app_web_audio_output_wanted(&ua, 1, 1, 1, 0, 1, 1, 1) == 0, "gate: paused -> 0");

    memset(&st, 0, sizeof(st));
    st.tick = 12345u;
    for (int i = 0; i < 4; i++) {
        st.rpm[i] = 10000.0f + (float)i * 100.0f;
        st.motor_cmd_applied[i] = 0.25f + (float)i * 0.1f;
        st.thrust_n[i] = 2.0f + (float)i;
        st.v_i_m_s[i] = 1.0f;
    }
    st.pose.rot.w = 1.0f;
    st.pose.vel.x = 1.0f;
    st.pose.vel.y = 0.0f;
    st.pose.vel.z = -2.0f;
    st.airspeed_m_s = 5.0f;
    st.vbat_v = 22.2f;
    st.ibat_a = 35.0f;
    st.contact_flags = 0u;
    st.gyro_body.x = 0.1f;
    st.gyro_body.y = -0.2f;
    st.gyro_body.z = 0.3f;
    app_web_audio_fill_telemetry(&st, &t);
    check(t.rpm[0] == 10000.0f && t.rpm[3] == 10300.0f, "telemetry: rpm");
    check(t.cmd[0] == 0.25f && t.cmd[3] > 0.549f && t.cmd[3] < 0.551f, "telemetry: cmd");
    check(t.thrust_n[2] == 4.0f, "telemetry: thrust_n");
    check(t.v_ax_m_s[0] > 1.999f && t.v_ax_m_s[0] < 2.001f, "telemetry: v_ax = -vz FRD");
    check(t.airspeed_m_s == 5.0f && t.vbat_v == 22.2f && t.ibat_a == 35.0f,
          "telemetry: airspeed/vbat/ibat");
    check(t.wind_gain == 1.0f && t.contact == 0.0f && t.gyro_body[1] == -0.2f,
          "telemetry: wind/contact/gyro");
    check(t.tick == 12345u && t.contact_flags == 0u, "telemetry: tick/flags");

    memset(&imp, 0, sizeof(imp));
    check(app_web_audio_impact_event(&st, 0u, 0, &imp) == 0, "impact: нет контакта -> 0");
    st.contact_flags = CB_CONTACT_GROUND | CB_CONTACT_BODY;
    st.impact_energy_j = 3.0f;
    st.last_contact_point.x = 1.0f;
    check(app_web_audio_impact_event(&st, 0u, 0, &imp) == 1, "impact: фронт контакта -> 1");
    check(imp.strength > 0.499f && imp.strength < 0.501f && imp.surface == 0u &&
              imp.tick == 12345u, "impact: strength/surface/tick");
    check(app_web_audio_impact_event(&st, CB_CONTACT_GROUND | CB_CONTACT_BODY, 0, &imp) == 0,
          "impact: повтор без смены флага -> 0");
    st.contact_flags = CB_CONTACT_GROUND | CB_CONTACT_PROP;
    st.impact_energy_j = 1.0f;
    check(app_web_audio_impact_event(&st, CB_CONTACT_GROUND, 0, &imp) == 1 &&
              imp.surface == 2u, "impact: новый бит PROP -> surface 2");
    st.contact_flags = CB_CONTACT_TRIGGER;
    check(app_web_audio_impact_event(&st, 0u, 0, &imp) == 0,
          "impact: trigger-флаг не удар");
    st.contact_flags = 0u;
    st.impact_energy_j = 10.0f;
    st.flags = CP_STATE_FLAG_CRASHED;
    check(app_web_audio_impact_event(&st, 0u, 0, &imp) == 1 &&
              imp.strength > 0.999f && imp.surface == 1u, "impact: crash -> strength 1");
    check(app_web_audio_impact_event(&st, 0u, 1, &imp) == 0,
          "impact: crash без фронта -> 0");
}

static void test_esc_events_and_melody(void) {
    cp_desc drone;
    ui_audio_settings ua;
    as_drone_desc d;
    uint32_t type = 0u;
    static const uint8_t mel[8] = {0x00u, 0x00u, 0x00u, 0x01u, 0x10u, 0x02u, 0x00u, 0x00u};
    check(app_web_audio_map_esc_event(CP_ESC_EV_BEEP, 1u, &type) == 1 &&
              type == AS_EVENT_BEEP_1,
          "esc: BEEP1 -> AS_EVENT_BEEP_1");
    check(app_web_audio_map_esc_event(CP_ESC_EV_BEEP, 5u, &type) == 1 &&
              type == AS_EVENT_BEEP_5,
          "esc: BEEP5 -> AS_EVENT_BEEP_5");
    check(app_web_audio_map_esc_event(CP_ESC_EV_BEEP, 6u, &type) == 0,
          "esc: BEEP tone out of range ignored");
    check(app_web_audio_map_esc_event(CP_ESC_EV_STARTUP_MELODY, 0u, &type) == 1 &&
              type == AS_EVENT_STARTUP,
          "esc: STARTUP_MELODY -> AS_EVENT_STARTUP");
    check(app_web_audio_map_esc_event(CP_ESC_EV_F1_SHORT, 1u, &type) == 1 &&
              type == AS_EVENT_DISARM,
          "esc: F1_SHORT -> AS_EVENT_DISARM");
    check(app_web_audio_map_esc_event(CP_ESC_EV_F2_SHORT, 2u, &type) == 1 &&
              type == AS_EVENT_ARM,
          "esc: F2_SHORT -> AS_EVENT_ARM");
    check(app_web_audio_map_esc_event(CP_ESC_EV_BEACON, 4u, &type) == 1 &&
              type == AS_EVENT_BEACON,
          "esc: BEACON -> AS_EVENT_BEACON");
    check(app_web_audio_map_esc_event(CP_ESC_EV_SIGNAL_LOST, 0u, &type) == 1 &&
              type == AS_EVENT_SIGNAL_LOST,
          "esc: SIGNAL_LOST -> AS_EVENT_SIGNAL_LOST");
    check(app_web_audio_map_esc_event(CP_ESC_EV_MOTOR_STALLED, 0u, &type) == 1 &&
              type == AS_EVENT_MOTOR_STALLED,
          "esc: MOTOR_STALLED -> AS_EVENT_MOTOR_STALLED");
    check(app_web_audio_map_esc_event(CP_ESC_EV_SAVE_SETTINGS, 2u, &type) == 0,
          "esc: SAVE_SETTINGS is not audio");

    make_web_drone(&drone);
    ui_audio_defaults(&ua);
    check(app_web_audio_build_desc(&drone, &ua, &d, NULL) == 1, "melody: desc build");
    app_web_audio_apply_esc_config(&d, mel, (uint8_t)sizeof(mel), 1);
    check(memcmp(d.melody, mel, sizeof(mel)) == 0 && d.startup_beep_enable == 1u,
          "melody: real ESC blob copied, startup stays enabled");
    app_web_audio_apply_esc_config(&d, mel, (uint8_t)sizeof(mel), 0);
    check(d.startup_beep_enable == 0u, "melody: startup_beep=0 disables startup");
    check(app_web_audio_build_desc(&drone, &ua, &d, NULL) == 1, "melody: rebuild default");
    app_web_audio_apply_esc_config(&d, NULL, 0u, 1);
    for (uint32_t i = 0u; i < AS_BEEP_MELODY_BYTES; ++i)
        check(d.melody[i] == 0u, "melody: NULL keeps default (zero) blob");
}

int main(void) {
    test_info_contract();
    test_mix_mapping();
    test_quality_profile_osf();
    test_live_settings_core();
    test_desc_and_validate();
    test_gate_telemetry_impact();
    test_esc_events_and_melody();
    if (g_fails) {
        printf("test_web_audio: FAILED checks=%d fails=%d\n", g_checks, g_fails);
        return 1;
    }
    printf("test_web_audio: PASS checks=%d\n", g_checks);
    return 0;
}

/* test_web_audio.c — T-259: unit-тесты web-аудио (маппинг настроек ->
 * as_config/as_drone_desc, телеметрия/события, контракт mt_web_audio_info).
 */
#include "app_web_audio.h"
#include "audio_internal.h" /* T-262: profile_cur/os_factor_cur */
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
    check(MT_WEB_AUDIO_INFO_WORDS == 64u && MT_WEB_AUDIO_INFO_SIZE == 384u,
          "T-262: info contract words 64 / bytes 384");
    check(sizeof(mt_web_audio_info) == (size_t)MT_WEB_AUDIO_INFO_SIZE,
          "sizeof(mt_web_audio_info) == 384");
    check(offsetof(mt_web_audio_info, last_error) == MT_WEB_AUDIO_INFO_WORDS * 4u,
          "last_error offset == 256");
    check(offsetof(mt_web_audio_info, motors_pct) == 17u * 4u &&
              offsetof(mt_web_audio_info, props_pct) == 18u * 4u &&
              offsetof(mt_web_audio_info, desc_prop_gain_permille) == 59u * 4u &&
              offsetof(mt_web_audio_info, os_factor) == 63u * 4u,
          "T-262: motors/props/prop_gain/os_factor word offsets");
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
              m.beep_strength == 50u,
          "mix: custom values low/45%/BLHeli_S/50");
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

int main(void) {
    test_info_contract();
    test_mix_mapping();
    test_quality_profile_osf();
    test_desc_and_validate();
    test_gate_telemetry_impact();
    if (g_fails) {
        printf("test_web_audio: FAILED checks=%d fails=%d\n", g_checks, g_fails);
        return 1;
    }
    printf("test_web_audio: PASS checks=%d\n", g_checks);
    return 0;
}

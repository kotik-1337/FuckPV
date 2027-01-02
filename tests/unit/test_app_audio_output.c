/* test_app_audio_output.c — T-258: unit-тесты маппинга/логики app_audio_output
 * (настройки -> as_config/as_drone_desc, cp_state -> as_telemetry, события,
 * mute/фокус/пауза, headless null-sink) без реального аудиоустройства.
 * mt_audio_device собирается с MT_AUDIO_SDL=0 (stub). */
#include "app_audio_output.h"

#include "audio_internal.h" /* T-262: проверка os_factor_cur/profile_cur/desc_cur */
#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"
#include "mt_api/core_physics.h"
#include "mt_api/fc_sitl.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        checks++;                                                                                  \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                 \
            fails++;                                                                               \
        }                                                                                          \
    } while (0)

static ui_audio_settings make_defaults(void) {
    ui_audio_settings s;
    memset(&s, 0, sizeof(s));
    s.enabled = 1u;
    s.master = (uint8_t)UI_AUDIO_MASTER_DEFAULT;
    s.motors = (uint8_t)UI_AUDIO_MOTORS_DEFAULT;
    s.props = (uint8_t)UI_AUDIO_PROPS_DEFAULT;
    s.wind = (uint8_t)UI_AUDIO_WIND_DEFAULT;
    s.beeps = (uint8_t)UI_AUDIO_BEEPS_DEFAULT;
    s.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    s.quality = (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    s.mute_unfocused = 1u;
    return s;
}

static void make_preset5(cp_desc *d) {
    uint32_t i;
    memset(d, 0, sizeof(*d));
    d->struct_size = (uint32_t)sizeof(*d);
    d->abi_version = CP_API_VERSION;
    for (i = 0u; i < 4u; i++) {
        d->powertrain.motor[i].pole_pairs = 7u;
        d->powertrain.prop[i].blades = 3u;
        d->powertrain.prop[i].diameter_m = 0.12954f;
        d->powertrain.prop[i].pitch_m = 0.11684f;
        d->powertrain.esc[i].pwm_khz = 48u;
    }
    d->body.spin_dir[0] = 1.0f;
    d->body.spin_dir[1] = 1.0f;
    d->body.spin_dir[2] = -1.0f;
    d->body.spin_dir[3] = -1.0f;
    d->body.arm_pos_m[0][0] = 0.0813f;
    d->body.arm_pos_m[0][1] = 0.0813f;
    d->body.arm_pos_m[1][0] = -0.0813f;
    d->body.arm_pos_m[1][1] = -0.0813f;
    d->body.arm_pos_m[2][0] = 0.0813f;
    d->body.arm_pos_m[2][1] = -0.0813f;
    d->body.arm_pos_m[3][0] = -0.0813f;
    d->body.arm_pos_m[3][1] = 0.0813f;
}

static void test_mapping(void) {
    ui_audio_settings s = make_defaults();
    app_audio_mapping m;
    app_audio_mapping_from_settings(&s, &m);
    CHECK(m.enabled == 1u && m.master == 70u && m.motors == 70u && m.props == 100u &&
              m.wind == 60u && m.beeps == 80u && m.mute_unfocused == 1u &&
              m.oversampling == (uint8_t)UI_AUDIO_OVERSAMPLING_AUTO && m.os_factor == 0u,
          "mapping defaults percentages + oversampling auto (ADR-049/050)");
    CHECK(m.profile == (uint8_t)AS_PROFILE_AUTO && m.block_frames == 256u,
          "mapping default profile=AUTO desktop block=256");
    CHECK(app_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_AUTO) == AS_OVERSAMPLING_AUTO &&
              app_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X2) == AS_OVERSAMPLING_X2 &&
              app_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X4) == AS_OVERSAMPLING_X4 &&
              app_audio_map_oversampling(UI_AUDIO_OVERSAMPLING_X8) == AS_OVERSAMPLING_X8 &&
              app_audio_map_oversampling(99u) == AS_OVERSAMPLING_AUTO,
          "mapping oversampling UI -> AS_OVERSAMPLING_*");
    CHECK(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY && m.startup_beep_enable == 1u &&
              m.beacon_enable == 1u && m.beep_strength == 40u,
          "mapping default beep firmware Bluejay/strength 40/enabled");
    CHECK(fabsf(m.master_gain - 0.70f) < 1e-6f, "mapping master_gain 0.70");
    CHECK(fabsf(m.motor_gain - 0.70f) < 1e-6f, "mapping motor_gain 0.70 at motors 70%");
    CHECK(fabsf(m.prop_gain - 1.0f) < 1e-6f, "mapping prop_gain 1.0 at props 100%");
    CHECK(fabsf(m.wind_gain_coeff - (0.6f / 900.0f)) < 1e-8f, "mapping wind coeff 0.6/900");

    CHECK(app_audio_map_profile(UI_AUDIO_QUALITY_AUTO) == (uint8_t)AS_PROFILE_AUTO,
          "quality Auto -> AUTO");
    CHECK(app_audio_map_profile(UI_AUDIO_QUALITY_LOW) == (uint8_t)AS_PROFILE_LOW,
          "quality Low -> LOW");
    CHECK(app_audio_map_profile(UI_AUDIO_QUALITY_MEDIUM) == (uint8_t)AS_PROFILE_MEDIUM,
          "quality Medium -> MEDIUM");
    CHECK(app_audio_map_profile(UI_AUDIO_QUALITY_HIGH) == (uint8_t)AS_PROFILE_HIGH,
          "quality High -> HIGH");
    CHECK(app_audio_effective_block_frames((uint8_t)AS_PROFILE_LOW) == 512u &&
              app_audio_effective_block_frames((uint8_t)AS_PROFILE_AUTO) == 256u &&
              app_audio_effective_block_frames((uint8_t)AS_PROFILE_MEDIUM) == 256u &&
              app_audio_effective_block_frames((uint8_t)AS_PROFILE_HIGH) == 256u,
          "effective block frames Low 512 / others 256");
    CHECK(app_audio_map_beep_firmware(UI_AUDIO_BEEP_PROFILE_BLUEJAY) ==
              (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY,
          "beep profile Bluejay -> Bluejay");
    CHECK(app_audio_map_beep_firmware(UI_AUDIO_BEEP_PROFILE_BLHELI_S) ==
              (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S,
          "beep profile BLHeli_S -> BLHELI_S");
    CHECK(app_audio_map_beep_firmware(UI_AUDIO_BEEP_PROFILE_OFF) ==
              (uint8_t)AS_BEEP_FIRMWARE_NONE,
          "beep profile Off -> NONE");

    s.quality = (uint8_t)UI_AUDIO_QUALITY_LOW;
    s.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    s.master = 0u;
    s.motors = 0u;
    s.props = 0u;
    s.wind = 0u;
    s.beeps = 0u;
    app_audio_mapping_from_settings(&s, &m);
    CHECK(m.profile == (uint8_t)AS_PROFILE_LOW && m.block_frames == 512u, "Low -> block 512");
    CHECK(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE,
          "beeps=0 -> firmware NONE (silences startup/arm/disarm/beacon)");
    CHECK(m.startup_beep_enable == 0u && m.beacon_enable == 0u && m.beep_strength == 1u,
          "beeps=0 disables startup/beacon, strength min 1");
    CHECK(m.master_gain == 0.0f, "master 0% -> gain 0");
    CHECK(m.motor_gain == APP_AUDIO_OUTPUT_MIN_GAIN && m.motor_gain > 0.0f,
          "motors 0% -> minimum nonzero motor_gain");
    CHECK(m.prop_gain == APP_AUDIO_OUTPUT_MIN_GAIN && m.prop_gain > 0.0f,
          "props 0% -> minimum nonzero prop_gain");
    CHECK(fabsf(m.wind_gain_coeff - (APP_AUDIO_OUTPUT_MIN_GAIN / 900.0f)) < 1e-9f,
          "wind 0% -> minimum nonzero wind coeff");

    s = make_defaults();
    s.beeps = 100u;
    s.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF;
    app_audio_mapping_from_settings(&s, &m);
    CHECK(m.beep_strength == 50u, "beeps 100% -> strength 50");
    CHECK(m.startup_beep_enable == 0u && m.beacon_enable == 0u, "profile Off disables beeps");
    CHECK(m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE, "profile Off -> firmware NONE");

    /* Валидация enum/диапазонов. */
    s = make_defaults();
    s.quality = 99u;
    s.beep_profile = 77u;
    s.master = 150u;
    s.oversampling = 77u;
    app_audio_mapping_from_settings(&s, &m);
    CHECK(m.quality == (uint8_t)UI_AUDIO_QUALITY_DEFAULT, "invalid quality -> default Auto");
    CHECK(m.beep_profile == (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT, "invalid profile -> Bluejay");
    CHECK(m.oversampling == (uint8_t)UI_AUDIO_OVERSAMPLING_AUTO && m.os_factor == 0u,
          "invalid oversampling -> default Auto");
    CHECK(m.master == 100u && fabsf(m.master_gain - 1.0f) < 1e-6f, "master clamped to 100%");
    s = make_defaults();
    s.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_X4;
    app_audio_mapping_from_settings(&s, &m);
    CHECK(m.oversampling == (uint8_t)UI_AUDIO_OVERSAMPLING_X4 && m.os_factor == AS_OVERSAMPLING_X4,
          "explicit oversampling x4 -> os_factor 4");

    /* NULL settings -> defaults. */
    app_audio_mapping_from_settings(NULL, &m);
    CHECK(m.master == 70u && m.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY,
          "NULL settings -> defaults");
}

static void test_config(void) {
    ui_audio_settings s = make_defaults();
    as_config cfg;
    CHECK(app_audio_build_config(&s, &cfg) == 0, "build_config ok");
    CHECK(cfg.struct_size == (uint32_t)sizeof(as_config), "config struct_size");
    CHECK(cfg.sample_rate == 48000u && cfg.max_voices == AS_MAX_VOICES_DEFAULT,
          "config 48000/64 voices");
    CHECK(fabsf(cfg.master_gain - 0.70f) < 1e-6f, "config master_gain from settings");
    CHECK(cfg.profile == (uint8_t)AS_PROFILE_AUTO && cfg.channels == 2u &&
              cfg.block_frames == 256u && cfg.flags == 0u && cfg.limiter_ceiling == 0.0f,
          "config AUTO/2ch/256/flags0/ceiling default");
    CHECK(cfg._reserved[0] == 0.0f && cfg._reserved[1] == 0.0f && cfg._reserved[2] == 0.0f,
          "config reserved zero");
    CHECK(as_init(&cfg, 0u, 0u) == MT_OK, "as_init accepts mapped config (AUTO)");
    as_shutdown();

    s.quality = (uint8_t)UI_AUDIO_QUALITY_LOW;
    s.master = 0u;
    CHECK(app_audio_build_config(&s, &cfg) == 0 && cfg.profile == (uint8_t)AS_PROFILE_LOW &&
              cfg.block_frames == 512u && cfg.master_gain == 0.0f,
          "config Low block 512/master 0");
    CHECK(as_init(&cfg, 0u, 0u) == MT_OK, "as_init accepts Low/master 0");
    as_shutdown();

    s.quality = (uint8_t)UI_AUDIO_QUALITY_HIGH;
    CHECK(app_audio_build_config(&s, &cfg) == 0 && cfg.profile == (uint8_t)AS_PROFILE_HIGH &&
              cfg.block_frames == 256u,
          "config High block 256");
    CHECK(as_init(&cfg, 0u, 0u) == MT_OK, "as_init accepts High");
    as_shutdown();

    CHECK(app_audio_build_config(&s, NULL) == -1, "build_config NULL rejected");
}

static void test_desc(void) {
    cp_desc preset;
    ui_audio_settings s = make_defaults();
    as_drone_desc d;
    uint32_t i;

    make_preset5(&preset);
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0, "build_desc 5\" ok");
    CHECK(d.struct_size == (uint32_t)sizeof(as_drone_desc) && sizeof(as_drone_desc) == 356u,
          "desc struct_size 356 (v1.2)");
    for (i = 0u; i < AS_MOTORS; i++) {
        CHECK(d.pole_pairs[i] == 7u, "desc pole_pairs 7");
        CHECK(d.blades[i] == 3u, "desc blades 3 from preset");
        CHECK(d.pwm_khz[i] == 24u, "desc pwm 24 kHz (Bluejay)");
        CHECK(fabsf(d.rpm_max[i] - 30870.0f) < 0.05f,
              "desc rpm_max from fallback KV 1750 * 6S * 4.2 * 0.70");
    }
    CHECK(d.spin_dir[0] == 0u && d.spin_dir[1] == 0u && d.spin_dir[2] == 1u &&
              d.spin_dir[3] == 1u,
          "desc spin_dir CW/CW/CCW/CCW from preset +1/-1");
    CHECK(fabsf(d.prop_dia_m - 0.12954f) < 1e-6f, "desc prop_dia from 5\" preset");
    CHECK(fabsf(d.prop_pitch_m - 0.11684f) < 1e-6f, "desc prop_pitch from 5\" preset");
    CHECK(fabsf(d.motor_gain - 0.7f) < 1e-6f, "desc motor_gain 0.7 default (motors 70%)");
    CHECK(fabsf(d.prop_gain - 1.0f) < 1e-6f, "desc prop_gain 1.0 default (props 100%)");
    CHECK(d.beep_source == AS_BEEP_SOURCE_SYNTH, "desc beep_source SYNTH (v1.2)");
    CHECK(fabsf(d.wind_gain_coeff - (0.6f / 900.0f)) < 1e-8f, "desc wind coeff 0.6/900");
    CHECK(d.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLUEJAY && d.beep_strength == 40u &&
              d.startup_beep_enable == 1u && d.beacon_enable == 1u,
          "desc beep fields default");
    CHECK(d.beacon_delay_s == 0.0f, "desc beacon_delay 0 => 600 default");
    CHECK(d.frame_mode_count == 0u, "desc frame modes default");
    CHECK(d._reserved[0] == 0.0f && d._reserved[1] == 0.0f && d._reserved[2] == 0.0f,
          "desc reserved zero");
    CHECK(fabsf(d.rotor_pos_frd[0][0] - 0.0813f) < 1e-6f &&
              fabsf(d.rotor_pos_frd[1][1] + 0.0813f) < 1e-6f,
          "desc rotor_pos_frd from arm_pos_m");

    /* Контракт synth принимает дескриптор (валидация диапазонов). */
    {
        as_config cfg;
        (void)app_audio_build_config(&s, &cfg);
        CHECK(as_init(&cfg, 0u, 0u) == MT_OK, "as_init for desc validation");
        CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts 5\" desc");
    }

    /* 3" cinewhoop и 7" long range из пресетов. */
    for (i = 0u; i < 4u; i++) {
        preset.powertrain.prop[i].diameter_m = 0.0762f;
        preset.powertrain.prop[i].pitch_m = 0.0635f;
    }
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              fabsf(d.prop_dia_m - 0.0762f) < 1e-6f &&
              fabsf(d.prop_pitch_m - 0.0635f) < 1e-6f,
          "desc 3\" diameter/pitch from preset");
    CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts 3\" desc");

    for (i = 0u; i < 4u; i++) {
        preset.powertrain.prop[i].diameter_m = 0.1778f;
        preset.powertrain.prop[i].pitch_m = 0.1016f;
    }
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              fabsf(d.prop_dia_m - 0.1778f) < 1e-6f &&
              fabsf(d.prop_pitch_m - 0.1016f) < 1e-6f,
          "desc 7\" diameter/pitch from preset");
    CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts 7\" desc");

    /* Fallback шага при отсутствии pitch: 3" 0.075 / 5" 0.114 / 7" 0.127. */
    for (i = 0u; i < 4u; i++) {
        preset.powertrain.prop[i].pitch_m = 0.0f;
        preset.powertrain.prop[i].diameter_m = 0.0762f;
    }
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              fabsf(d.prop_pitch_m - 0.075f) < 1e-6f,
          "fallback pitch 3\" = 0.075");
    for (i = 0u; i < 4u; i++)
        preset.powertrain.prop[i].diameter_m = 0.12954f;
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              fabsf(d.prop_pitch_m - 0.114f) < 1e-6f,
          "fallback pitch 5\" = 0.114");
    for (i = 0u; i < 4u; i++)
        preset.powertrain.prop[i].diameter_m = 0.1778f;
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              fabsf(d.prop_pitch_m - 0.127f) < 1e-6f,
          "fallback pitch 7\" = 0.127");

    /* Настройки: motors/props/wind/beeps/beep_profile (раздельно). */
    s.motors = 50u;
    s.props = 30u;
    s.wind = 30u;
    s.beeps = 0u;
    s.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0, "build_desc with custom settings");
    CHECK(fabsf(d.motor_gain - 0.5f) < 1e-6f, "desc motor_gain scales motors 50%");
    CHECK(fabsf(d.prop_gain - 0.3f) < 1e-6f, "desc prop_gain scales props 30%");
    CHECK(fabsf(d.wind_gain_coeff - (0.3f / 900.0f)) < 1e-8f,
          "desc wind_gain_coeff scales wind 30%");
    CHECK(d.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_NONE,
          "desc beeps=0 -> firmware NONE");
    CHECK(d.beep_strength == 1u && d.startup_beep_enable == 0u && d.beacon_enable == 0u,
          "desc beeps=0 -> min strength/disabled");
    CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts scaled desc");

    s = make_defaults();
    s.motors = 0u;
    s.props = 0u;
    s.wind = 0u;
    CHECK(app_audio_build_desc(&preset, &s, &d) == 0 &&
              d.motor_gain == APP_AUDIO_OUTPUT_MIN_GAIN &&
              d.prop_gain == APP_AUDIO_OUTPUT_MIN_GAIN &&
              fabsf(d.wind_gain_coeff - (APP_AUDIO_OUTPUT_MIN_GAIN / 900.0f)) < 1e-9f,
          "desc 0% motors/props/wind uses minimum nonzero gain");
    CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts min gains");

    /* NULL preset -> дефолты класса. */
    CHECK(app_audio_build_desc(NULL, &s, &d) == 0, "build_desc NULL preset defaults");
    CHECK(d.pole_pairs[0] == 7u && d.blades[0] == 3u && fabsf(d.prop_dia_m - 0.127f) < 1e-6f &&
              d.pwm_khz[0] == 24u,
          "desc NULL preset -> 7/3/0.127/24");
    CHECK(as_set_drone_desc(&d) == MT_OK, "as_set_drone_desc accepts NULL-preset defaults");
    as_shutdown();

    CHECK(app_audio_build_desc(&preset, &s, NULL) == -1, "build_desc NULL out rejected");
}

static void test_telemetry(void) {
    cp_state st;
    as_telemetry t;
    uint32_t i;

    memset(&st, 0, sizeof(st));
    app_audio_build_telemetry(&st, (mt_tick_t)4242u, &t);
    CHECK(t.tick == (mt_tick_t)4242u, "telemetry tick copied");
    CHECK(t.airspeed_m_s == 0.0f && t.vbat_v == 0.0f && t.ibat_a == 0.0f && t.contact == 0.0f,
          "telemetry zero state");
    CHECK(fabsf(t.wind_gain - 1.0f) < 1e-6f, "telemetry wind_gain baseline 1.0");
    for (i = 0u; i < AS_MOTORS; i++) {
        CHECK(t.rpm[i] == 0.0f && t.cmd[i] == 0.0f && t.thrust_n[i] == 0.0f &&
                  t.v_ax_m_s[i] == 0.0f,
              "telemetry zero motors");
    }
    CHECK(t._reserved[0] == 0.0f && t._reserved[1] == 0.0f && t._reserved[2] == 0.0f,
          "telemetry reserved zero");

    st.rpm[0] = 12000.0f;
    st.rpm[1] = 25000.0f;
    st.rpm[2] = -3000.0f;
    st.rpm[3] = 40000.5f;
    st.motor_cmd_applied[0] = 0.2f;
    st.motor_cmd_applied[1] = 1.2f;
    st.motor_cmd_applied[2] = -0.1f;
    st.motor_cmd_applied[3] = NAN;
    st.airspeed_m_s = 12.0f;
    st.vbat_v = 22.2f;
    st.ibat_a = 30.5f;
    st.wind_world.x = 3.0f;
    st.wind_world.y = 4.0f;
    st.wind_world.z = 0.0f;
    st.gyro_body.x = 1.5f;
    st.gyro_body.y = -2.0f;
    st.gyro_body.z = 0.25f;
    st.contact_flags = 3u;
    st.flags = CP_STATE_FLAG_CONTACT;
    st.thrust_n[0] = 1.0f;
    st.thrust_n[1] = 2.0f;
    st.thrust_n[2] = 3.0f;
    st.thrust_n[3] = 60.0f;
    st.v_i_m_s[0] = 5.0f;
    st.v_i_m_s[1] = 0.0f;
    st.v_i_m_s[2] = NAN;
    st.v_i_m_s[3] = -2.0f;
    app_audio_build_telemetry(&st, (mt_tick_t)99u, &t);
    CHECK(t.rpm[0] == 12000.0f && t.rpm[1] == 25000.0f && t.rpm[2] == -3000.0f &&
              t.rpm[3] == 40000.0f,
          "telemetry rpm mapped/clamped");
    CHECK(fabsf(t.cmd[0] - 0.2f) < 1e-6f && t.cmd[1] == 1.0f && t.cmd[2] == 0.0f &&
              t.cmd[3] == 0.0f,
          "telemetry cmd mapped/clamped/NaN->0");
    CHECK(t.airspeed_m_s == 12.0f && t.vbat_v == 22.2f && t.ibat_a == 30.5f,
          "telemetry airspeed/vbat/ibat");
    CHECK(fabsf(t.wind_gain - (1.0f + 5.0f / 6.0f)) < 1e-5f, "telemetry wind_gain from wind env");
    CHECK(fabsf(t.gyro_body[0] - 1.5f) < 1e-6f && fabsf(t.gyro_body[1] + 2.0f) < 1e-6f &&
              fabsf(t.gyro_body[2] - 0.25f) < 1e-6f,
          "telemetry gyro_body");
    CHECK(t.contact == 1.0f && t.contact_flags == 3u, "telemetry contact/flags");
    CHECK(t.thrust_n[0] == 1.0f && t.thrust_n[1] == 2.0f && t.thrust_n[2] == 3.0f &&
              t.thrust_n[3] == 50.0f,
          "telemetry thrust_n mapped/clamped");
    CHECK(t.v_ax_m_s[0] == 5.0f && t.v_ax_m_s[1] == 12.0f && t.v_ax_m_s[2] == 12.0f &&
              t.v_ax_m_s[3] == 12.0f,
          "telemetry v_ax from v_i_m_s, fallback airspeed");

    memset(&st, 0, sizeof(st));
    st.flags = CP_STATE_FLAG_CONTACT;
    st.gyro_body.x = NAN;
    st.wind_world.x = NAN;
    st.vbat_v = NAN;
    st.airspeed_m_s = NAN;
    app_audio_build_telemetry(&st, (mt_tick_t)1u, &t);
    CHECK(t.contact == 1.0f && t.contact_flags == 0u, "telemetry CONTACT flag -> contact 1");
    CHECK(t.gyro_body[0] == 0.0f && fabsf(t.wind_gain - 1.0f) < 1e-6f && t.vbat_v == 0.0f &&
              t.airspeed_m_s == 0.0f,
          "telemetry NaN sanitized");
    app_audio_build_telemetry(NULL, (mt_tick_t)7u, &t);
    CHECK(t.tick == (mt_tick_t)7u && t.vbat_v == 0.0f, "telemetry NULL state safe");
}

static void test_event_builders(void) {
    as_event ev;
    as_impact imp;
    float pos[3];
    app_audio_make_event((mt_tick_t)55u, AS_EVENT_STARTUP, 0.0f, &ev);
    CHECK(ev.tick == (mt_tick_t)55u && ev.type == AS_EVENT_STARTUP && ev.flags == 0u &&
              ev.strength == 1.0f && ev._reserved[0] == 0.0f && ev._reserved[1] == 0.0f,
          "event startup builder strength 0->1");
    app_audio_make_event((mt_tick_t)56u, AS_EVENT_ARM, 2.0f, &ev);
    CHECK(ev.type == AS_EVENT_ARM && ev.strength == 1.0f, "event strength clamped high");
    app_audio_make_event((mt_tick_t)57u, AS_EVENT_BEACON, NAN, &ev);
    CHECK(ev.strength == 1.0f, "event NaN strength -> 1");
    app_audio_make_event((mt_tick_t)58u, AS_EVENT_DISARM, 0.4f, &ev);
    CHECK(fabsf(ev.strength - 0.4f) < 1e-6f, "event strength preserved");
    CHECK(strcmp(app_audio_event_name(AS_EVENT_STARTUP), "startup") == 0 &&
              strcmp(app_audio_event_name(AS_EVENT_ARM), "arm") == 0 &&
              strcmp(app_audio_event_name(AS_EVENT_DISARM), "disarm") == 0 &&
              strcmp(app_audio_event_name(AS_EVENT_BEACON), "beacon") == 0 &&
              strcmp(app_audio_event_name(AS_EVENT_RESPAWN), "respawn") == 0,
          "event names");

    pos[0] = 0.1f;
    pos[1] = -0.2f;
    pos[2] = 0.3f;
    app_audio_make_impact((mt_tick_t)60u, 1.5f, pos, 2u, &imp);
    CHECK(imp.tick == (mt_tick_t)60u && imp.strength == 1.0f && imp.surface == 2u &&
              fabsf(imp.pos_frd[0] - 0.1f) < 1e-6f && fabsf(imp.pos_frd[1] + 0.2f) < 1e-6f &&
              fabsf(imp.pos_frd[2] - 0.3f) < 1e-6f,
          "impact builder");
    pos[0] = NAN;
    app_audio_make_impact((mt_tick_t)61u, -1.0f, pos, 0u, &imp);
    CHECK(imp.strength == 0.0f && imp.pos_frd[0] == 0.0f, "impact clamp/NaN sanitize");
    app_audio_make_impact((mt_tick_t)62u, 0.5f, NULL, 1u, &imp);
    CHECK(imp.strength == 0.5f && imp.pos_frd[0] == 0.0f && imp.surface == 1u,
          "impact NULL pos safe");
}

static void test_stateful(void) {
    app_audio_output ao;
    ui_audio_settings s = make_defaults();
    cp_desc preset5;
    cp_state st;
    as_telemetry t;
    as_stats stats;
    uint32_t ev_before;
    uint32_t desc_before;
    uint32_t tele_before;

    make_preset5(&preset5);
    CHECK(mt_audio_device_available() == 0, "stub audio device available()==0");
    CHECK(strcmp(mt_audio_device_backend_name(), "stub") == 0, "stub backend name");
    CHECK(mt_audio_device_create(NULL) == NULL && mt_audio_device_last_error()[0] != '\0',
          "stub create NULL + error text");
    CHECK(mt_audio_device_resume(NULL) == -1 && mt_audio_device_pause(NULL) == -1 &&
              mt_audio_device_is_resumed(NULL) == 0,
          "stub resume/pause NULL safe");
    mt_audio_device_destroy(NULL);

    app_audio_output_init(&ao);
    CHECK(ao.started == 0 && ao.initialized == 0 && ao.last_muted == -1, "output init state");

    /* --no-audio: всё выключено, без as_init и событий. */
    CHECK(app_audio_output_start(&ao, &s, &preset5, 1, 0, 1) == 0, "start cli_off ok");
    CHECK(ao.initialized == 0 && ao.started == 0, "cli_off no init");
    CHECK(strcmp(app_audio_output_device_name(&ao), "off") == 0, "cli_off device off");
    memset(&st, 0, sizeof(st));
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    app_audio_output_push_tick(&ao, &st, 1u, 1, 0u, 6.0f);
    CHECK(ao.stat_telemetry == 0u && ao.stat_events[0] == 0u, "cli_off no telemetry/events");
    app_audio_output_shutdown(&ao);
    app_audio_output_shutdown(&ao);

    /* Headless null-sink. */
    CHECK(app_audio_output_start(&ao, &s, &preset5, 0, 0, 1) == 0, "start headless ok");
    CHECK(ao.initialized == 1 && ao.started == 1, "start initializes synth");
    CHECK(strcmp(app_audio_output_device_name(&ao), "null") == 0, "headless device null");
    CHECK(ao.stat_desc_updates == 1u, "start builds drone desc once");
    CHECK(fabsf(ao.preset_prop_dia - 0.12954f) < 1e-6f, "start extracts preset dia");
    CHECK(fabsf(ao.preset_prop_pitch - 0.11684f) < 1e-6f, "start extracts preset pitch");

    /* Старт в меню: mute=1 reason=menu, без событий/рендера. */
    app_audio_output_update_state(&ao, 1, 0, 0, 0);
    CHECK(ao.last_muted == 1 && ao.last_active == 0, "menu -> muted/inactive");
    app_audio_output_frame(&ao);
    CHECK(ao.stat_pumps == 0u && ao.stat_blocks_pumped == 0u, "no pump in menu");

    /* Старт полёта: T-006 — синтетического STARTUP нет; реальное событие ESC
     * (4 ESC одним тиком) даёт один AS_EVENT_STARTUP. */
    app_audio_output_mark_flight_start(&ao);
    CHECK(ao.pending_startup == 0 && ao.stat_startups == 0u,
          "mark_flight_start no synthetic startup (T-006)");
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0 && ao.last_active == 1, "flight -> unmuted/active");
    app_audio_output_push_esc_event(&ao, 50u, 2u, 0u, 492.4f, 1041.0f, 40u);
    app_audio_output_push_esc_event(&ao, 50u, 2u, 0u, 492.4f, 1041.0f, 40u);
    CHECK(ao.stat_events[AS_EVENT_STARTUP] == 1u && ao.stat_startups == 1u,
          "ESC STARTUP_MELODY burst -> one AS_EVENT_STARTUP");
    app_audio_output_frame(&ao);
    CHECK(ao.stat_pumps == 1u && ao.stat_blocks_pumped == 3u,
          "null-sink pumps 3x256 frames per frame");
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = (uint32_t)sizeof(stats);
    as_get_stats(&stats);
    CHECK(stats.blocks_rendered >= 3u, "as_render processed pumped blocks");
    CHECK(stats.events_processed >= 1u && stats.dropped_events == 0u,
          "STARTUP event consumed by as_render");

    /* Телеметрия и фронты ARM/DISARM. */
    memset(&st, 0, sizeof(st));
    st.rpm[0] = 11000.0f;
    st.motor_cmd_applied[0] = 0.4f;
    st.vbat_v = 22.0f;
    st.airspeed_m_s = 5.0f;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)100u, 0, 0u, 6.0f);
    CHECK(ao.stat_telemetry == 1u, "push_tick telemetry count");
    memset(&t, 0, sizeof(t));
    CHECK(as_peek_telemetry(&t) == 1 && fabsf(t.rpm[0] - 11000.0f) < 1e-3f &&
              fabsf(t.cmd[0] - 0.4f) < 1e-6f && fabsf(t.vbat_v - 22.0f) < 1e-6f &&
              fabsf(t.airspeed_m_s - 5.0f) < 1e-6f,
          "as_peek_telemetry sees pushed state");
    CHECK(ao.stat_events[AS_EVENT_ARM] == 0u && ao.prev_armed_valid == 0,
          "push_tick emits no synthetic ARM (T-006)");
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)101u, 1, 0u, 6.0f);
    CHECK(ao.stat_events[AS_EVENT_ARM] == 0u, "FC armed flag does not fake AS_EVENT_ARM");
    app_audio_output_push_esc_event(&ao, 101u, 4u, 2u, 661.5f, 66.3f, 40u);
    app_audio_output_push_esc_event(&ao, 101u, 4u, 2u, 661.5f, 66.3f, 40u);
    CHECK(ao.stat_events[AS_EVENT_ARM] == 1u,
          "ESC F2_SHORT pushes AS_EVENT_ARM once per burst/tick");
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)102u, 1, 0u, 6.0f);
    CHECK(ao.stat_events[AS_EVENT_ARM] == 1u, "held ARM does not repeat event");
    st.flags = CP_STATE_FLAG_CRASHED;
    st.impact_energy_j = 3.0f;
    st.contact_flags = 1u;
    st.pose.rot.w = 1.0f;
    st.last_contact_normal.y = 1.0f;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)103u, 1, 0u, 6.0f);
    CHECK(ao.stat_impacts == 1u && ao.impact_cooldown_until >= (mt_tick_t)903u,
          "crash pushes impact and sets 100ms cooldown");
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)104u, 1, 0u, 6.0f);
    CHECK(ao.stat_impacts == 1u, "held CRASHED does not repeat impact");
    st.flags = 0;
    st.contact_flags = 0;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)105u, 0, 0u, 6.0f);
    CHECK(ao.stat_events[AS_EVENT_DISARM] == 0u, "FC disarm flag does not fake AS_EVENT_DISARM");
    app_audio_output_push_esc_event(&ao, 105u, 3u, 1u, 492.4f, 60.9f, 40u);
    CHECK(ao.stat_events[AS_EVENT_DISARM] == 1u, "ESC F1_SHORT pushes AS_EVENT_DISARM");
    st.flags = CP_STATE_FLAG_RESPAWNED;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)106u, 0, 0u, 6.0f);
    CHECK(ao.stat_events[AS_EVENT_RESPAWN] == 1u, "RESPAWNED pushes AS_EVENT_RESPAWN");
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)107u, 0, 0u, 6.0f);
    CHECK(ao.stat_events[AS_EVENT_RESPAWN] == 1u, "held RESPAWNED does not repeat event");
    st.flags = 0;
    /* T-006: синтетических failsafe/bat_cutoff биперов нет; BF-бипер идёт
     * реальными фронтами on/off -> длительность и частота. */
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)108u, 0, FC_STATUS_FAILSAFE, 6.0f);
    CHECK(ao.stat_beepers == 0u, "no synthetic failsafe beeper (T-006)");
    st.flags = CP_STATE_FLAG_BAT_CUTOFF;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)109u, 0, 0u, 6.0f);
    CHECK(ao.stat_beepers == 0u, "no synthetic bat_cutoff beeper (T-006)");
    st.flags = 0;
    app_audio_output_push_beeper_edge(&ao, 108u, 5000000u, 1, 2700u, "failsafe");
    CHECK(ao.stat_beepers == 0u, "beeper on without off does not trigger yet");
    app_audio_output_push_beeper_edge(&ao, 108u, 5020000u, 0, 2700u, "failsafe");
    CHECK(ao.stat_beepers == 1u && ao.beeper_on == 0, "BF beeper on/off edge -> trigger");
    app_audio_output_push_beeper_edge(&ao, 108u, 5030000u, 0, 2700u, "failsafe");
    CHECK(ao.stat_beepers == 1u, "duplicate off edge ignored");
    app_audio_output_push_beeper_edge(&ao, 110u, 5100000u, 1, 2800u, "bat_low");
    app_audio_output_push_beeper_edge(&ao, 110u, 5115000u, 0, 2800u, "bat_low");
    CHECK(ao.stat_beepers == 2u, "second BF beeper pulse triggers");
    /* Насос переваривает накопленные события без потерь. */
    ev_before = (uint32_t)stats.events_processed;
    app_audio_output_frame(&ao);
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = (uint32_t)sizeof(stats);
    as_get_stats(&stats);
    CHECK(stats.events_processed > (uint64_t)ev_before && stats.dropped_events == 0u,
          "drained events processed without drops");
    CHECK(stats.dropped_impacts == 0u, "no dropped impacts");

    /* Настройки: master/profile/desc применяются сразу и доходят до ядра. */
    {
        ui_audio_settings s2 = s;
        float buf[APP_AUDIO_OUTPUT_BLOCK_MEDIUM * APP_AUDIO_OUTPUT_CHANNELS];
        uint32_t auto_profile = (uint32_t)AS_PROFILE_MEDIUM;
#if defined(__EMSCRIPTEN__)
        auto_profile = (uint32_t)AS_PROFILE_LOW;
#endif
        s2.master = 50u;
        app_audio_output_apply_settings(&ao, &s2);
        CHECK(ao.stat_settings_applied == 1u, "apply_settings counted");
        CHECK(fabsf(as_get_master_gain() - 0.5f) < 1e-6f, "master 50% -> 0.5 applied");
        s2.quality = (uint8_t)UI_AUDIO_QUALITY_HIGH;
        desc_before = ao.stat_desc_updates;
        app_audio_output_apply_settings(&ao, &s2);
        CHECK(ao.stat_desc_updates == desc_before + 1u, "settings change rebuilds desc");
        CHECK(ao.last_block_frames == 256u, "HIGH keeps block 256");
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH &&
                  as__g.os_factor_cur == 8u,
              "quality HIGH applies profile HIGH / oversampling x8 (auto)");
        /* T-266: независимый oversampling: High + x2 -> x2, не x8. */
        s2.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_X2;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH &&
                  as__g.os_factor_cur == 2u && as_get_oversampling() == 2u,
              "explicit oversampling x2 overrides High x8 while profile stays HIGH");
        s2.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_AUTO;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH &&
                  as__g.os_factor_cur == 8u,
              "oversampling auto restores High x8");
        app_audio_output_apply_settings(&ao, &s2);
        CHECK(ao.stat_settings_applied == 4u, "same settings no-op");
        s2.quality = (uint8_t)UI_AUDIO_QUALITY_LOW;
        app_audio_output_apply_settings(&ao, &s2);
        CHECK(ao.last_block_frames == 512u, "LOW uses block 512");
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_LOW && as__g.os_factor_cur == 2u,
              "quality LOW applies profile LOW / oversampling x2");
        s2.quality = (uint8_t)UI_AUDIO_QUALITY_MEDIUM;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_MEDIUM && as__g.os_factor_cur == 4u,
              "quality MEDIUM applies profile MEDIUM / oversampling x4");
        s2.quality = (uint8_t)UI_AUDIO_QUALITY_AUTO;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.profile_cur == (uint8_t)auto_profile &&
                  as__g.os_factor_cur ==
                      ((auto_profile == (uint32_t)AS_PROFILE_LOW) ? 2u : 4u),
              "quality AUTO resolves desktop Medium x4 / WASM Low x2");
        uint32_t applied_before = ao.stat_settings_applied;
        s2.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
        s2.motors = 50u;
        s2.props = 30u;
        s2.wind = 30u;
        s2.beeps = 0u;
        app_audio_output_apply_settings(&ao, &s2);
        CHECK(ao.stat_settings_applied == applied_before + 1u,
              "beep/motors/props/wind settings applied");
        (void)applied_before;
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(fabsf(as__g.desc_cur.motor_gain - 0.5f) < 1e-6f &&
                  fabsf(as__g.desc_cur.prop_gain - 0.3f) < 1e-6f,
              "motors/props reach core desc separately (0.5 / 0.3)");
        CHECK(fabsf(as__g.desc_cur.wind_gain_coeff - (0.3f / 900.0f)) < 1e-8f,
              "wind reaches core desc (0.3/900)");
        CHECK(as__g.desc_cur.beep_firmware == AS_BEEP_FIRMWARE_NONE &&
                  as__g.desc_cur.beep_strength == 1u &&
                  as__g.desc_cur.startup_beep_enable == 0u &&
                  as__g.desc_cur.beacon_enable == 0u,
              "beeps=0 silences ESC events in core desc");
        CHECK(as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH &&
                  as__g.desc_cur.struct_size == (uint32_t)sizeof(as_drone_desc),
              "core desc v1.2: beep_source SYNTH / struct_size 356");
        /* Раздельность: изменение motors не трогает prop_gain и наоборот. */
        s2.motors = 40u;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(fabsf(as__g.desc_cur.motor_gain - 0.4f) < 1e-6f &&
                  fabsf(as__g.desc_cur.prop_gain - 0.3f) < 1e-6f,
              "motors change leaves prop_gain intact (cross-gain)");
        s2.props = 80u;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(fabsf(as__g.desc_cur.motor_gain - 0.4f) < 1e-6f &&
                  fabsf(as__g.desc_cur.prop_gain - 0.8f) < 1e-6f,
              "props change leaves motor_gain intact (cross-gain)");
        /* 0 % -> минимальный ненулевой gain в ядре (не дефолт 1.0). */
        s2.motors = 0u;
        s2.props = 0u;
        app_audio_output_apply_settings(&ao, &s2);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.desc_cur.motor_gain == APP_AUDIO_OUTPUT_MIN_GAIN &&
                  as__g.desc_cur.prop_gain == APP_AUDIO_OUTPUT_MIN_GAIN,
              "0% motors/props -> min nonzero gains in core desc");
        /* beeps=0 -> BF-бипер и ESC-события подавлены через beep_profile/beeps. */
        uint32_t beepers_before = ao.stat_beepers;
        app_audio_output_push_beeper_edge(&ao, 120u, 6000000u, 1, 2700u, "bat_low");
        app_audio_output_push_beeper_edge(&ao, 120u, 6020000u, 0, 2700u, "bat_low");
        CHECK(ao.stat_beepers == beepers_before, "beeps=0 suppresses BF beeper");
        s2.beeps = 80u;
        s2.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF;
        app_audio_output_apply_settings(&ao, &s2);
        app_audio_output_push_beeper_edge(&ao, 121u, 6100000u, 1, 2700u, "bat_low");
        app_audio_output_push_beeper_edge(&ao, 121u, 6120000u, 0, 2700u, "bat_low");
        CHECK(ao.stat_beepers == beepers_before, "beep profile Off suppresses BF beeper");
        s2.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLUEJAY;
        s2.beeps = 0u;
        app_audio_output_apply_settings(&ao, &s2);
    }

    /* focus/mute_unfocused, menu/pause, disabled. */
    s = make_defaults();
    app_audio_output_apply_settings(&ao, &s);
    app_audio_output_update_state(&ao, 0, 1, 0, 1); /* focus lost, mute_unfocused=1 */
    CHECK(ao.last_muted == 1, "focus lost + mute_unfocused -> muted");
    app_audio_output_update_state(&ao, 0, 1, 0, 1);
    CHECK(ao.last_muted == 1, "focus lost stays muted");
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0, "focus gained -> unmuted");
    s.mute_unfocused = 0u;
    app_audio_output_apply_settings(&ao, &s);
    app_audio_output_update_state(&ao, 0, 1, 0, 1);
    CHECK(ao.last_muted == 0, "mute_unfocused=0 keeps sound on focus loss");
    app_audio_output_update_state(&ao, 1, 0, 0, 1);
    CHECK(ao.last_muted == 1, "menu/pause -> muted");
    app_audio_output_update_state(&ao, 0, 0, 1, 1);
    CHECK(ao.last_muted == 1, "minimized -> muted");
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0, "resume flight -> unmuted");
    s.enabled = 0u;
    app_audio_output_apply_settings(&ao, &s);
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 1 && strcmp(app_audio_output_device_name(&ao), "disabled") == 0,
          "audio.enabled off -> muted + device disabled");
    tele_before = ao.stat_telemetry;
    app_audio_output_push_tick(&ao, &st, (mt_tick_t)130u, 1, 0u, 6.0f);
    CHECK(ao.stat_telemetry == tele_before, "disabled audio skips telemetry pushes");
    s.enabled = 1u;
    app_audio_output_apply_settings(&ao, &s);
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0, "re-enable -> unmuted");
    {
        uint32_t arm_before = ao.stat_events[AS_EVENT_ARM];
        app_audio_output_push_tick(&ao, &st, (mt_tick_t)131u, 1, 0u, 6.0f);
        CHECK(ao.stat_events[AS_EVENT_ARM] == arm_before,
              "push_tick armed state does not emit synthetic ARM");
    }

    /* Рестарт: только RESPAWN (фазовая перезагрузка); STARTUP — реальное ESC-событие. */
    {
        uint32_t startups = ao.stat_startups;
        uint32_t respawns = ao.stat_events[AS_EVENT_RESPAWN];
        app_audio_output_restart(&ao);
        CHECK(ao.pending_respawn == 1 && ao.pending_startup == 0,
              "restart pending respawn only (no synthetic startup)");
        app_audio_output_update_state(&ao, 0, 0, 0, 1);
        CHECK(ao.pending_respawn == 0 && ao.pending_startup == 0, "restart pending flushed");
        CHECK(ao.stat_startups == startups &&
                  ao.stat_events[AS_EVENT_RESPAWN] == respawns + 1u,
              "restart pushes RESPAWN; STARTUP awaits real ESC event");
    }

    /* T-006: CMD_BEEP1..5, BEACON, SIGNAL_LOST, MOTOR_STALLED, SAVE_SETTINGS. */
    {
        uint32_t saves_before = ao.stat_esc_save_events;
        uint32_t beacon_before = ao.stat_events[AS_EVENT_BEACON];
        for (uint32_t i = 1u; i <= 5u; i++) {
            app_audio_output_push_esc_event(&ao, 200u + i, 1u, (uint8_t)i, 0.0f, 0.0f, 40u);
        }
        CHECK(ao.stat_events[AS_EVENT_BEEP_1] == 1u &&
                  ao.stat_events[AS_EVENT_BEEP_2] == 1u &&
                  ao.stat_events[AS_EVENT_BEEP_3] == 1u &&
                  ao.stat_events[AS_EVENT_BEEP_4] == 1u &&
                  ao.stat_events[AS_EVENT_BEEP_5] == 1u,
              "CMD_BEEP1..5 -> AS_EVENT_BEEP_1..5");
        app_audio_output_push_esc_event(&ao, 205u, 1u, 5u, 0.0f, 0.0f, 40u);
        CHECK(ao.stat_events[AS_EVENT_BEEP_5] == 1u, "same tick/tone ESC beep deduped");
        app_audio_output_push_esc_event(&ao, 210u, 5u, 4u, 983.0f, 142.4f, 80u);
        CHECK(ao.stat_events[AS_EVENT_BEACON] == beacon_before + 1u,
              "CP_ESC_EV_BEACON -> AS_EVENT_BEACON");
        app_audio_output_push_esc_event(&ao, 211u, 6u, 0u, 492.4f, 107.6f, 40u);
        CHECK(ao.stat_events[AS_EVENT_SIGNAL_LOST] == 1u,
              "CP_ESC_EV_SIGNAL_LOST -> AS_EVENT_SIGNAL_LOST");
        app_audio_output_push_esc_event(&ao, 212u, 7u, 0u, 746.8f, 123.2f, 40u);
        CHECK(ao.stat_events[AS_EVENT_MOTOR_STALLED] == 1u,
              "CP_ESC_EV_MOTOR_STALLED -> AS_EVENT_MOTOR_STALLED");
        app_audio_output_push_esc_event(&ao, 213u, 8u, 2u, 0.0f, 0.0f, 0u);
        CHECK(ao.stat_esc_save_events == saves_before + 1u,
              "SAVE_SETTINGS counted, not an audio event");
    }

    /* T-006: реальная мелодия/startup_beep ESC -> desc ядра. */
    {
        static const uint8_t mel[8] = {0x00u, 0x00u, 0x00u, 0x01u, 0x10u, 0x02u, 0x00u, 0x00u};
        float buf[APP_AUDIO_OUTPUT_BLOCK_MEDIUM * APP_AUDIO_OUTPUT_CHANNELS];
        app_audio_output_set_esc_config(&ao, mel, (uint8_t)sizeof(mel), 1);
        CHECK(ao.esc_melody_set == 1u && ao.esc_melody_len == sizeof(mel) &&
                  ao.stat_desc_updates > 0u,
              "set_esc_config stores melody and rebuilds desc");
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(memcmp(as__g.desc_cur.melody, mel, sizeof(mel)) == 0,
              "real ESC melody reaches core desc");
        app_audio_output_set_esc_config(&ao, mel, (uint8_t)sizeof(mel), 0);
        as_render(buf, APP_AUDIO_OUTPUT_BLOCK_MEDIUM, APP_AUDIO_OUTPUT_CHANNELS);
        CHECK(as__g.desc_cur.startup_beep_enable == 0u,
              "ESC startup_beep=0 disables startup melody");
        app_audio_output_set_esc_config(&ao, mel, (uint8_t)sizeof(mel), 1);
    }

    /* Смена пресета: дескриптор обновляется (3" cinewhoop). */
    {
        cp_desc preset3;
        make_preset5(&preset3);
        for (uint32_t i = 0; i < 4u; i++) {
            preset3.powertrain.prop[i].diameter_m = 0.0762f;
            preset3.powertrain.prop[i].pitch_m = 0.0635f;
        }
        desc_before = ao.stat_desc_updates;
        app_audio_output_set_preset(&ao, &preset3);
        CHECK(ao.stat_desc_updates == desc_before + 1u, "set_preset rebuilds desc");
        CHECK(fabsf(ao.preset_prop_dia - 0.0762f) < 1e-6f &&
                  fabsf(ao.preset_prop_pitch - 0.0635f) < 1e-6f,
              "set_preset stores 3\" prop");
    }

    /* Ошибка/недоступность устройства не роняет: stub create в окне -> unavailable. */
    app_audio_output_shutdown(&ao);
    CHECK(ao.initialized == 0 && ao.started == 0, "shutdown resets state");
    CHECK(strcmp(app_audio_output_device_name(&ao), "off") == 0, "shutdown device off");
    CHECK(app_audio_output_start(&ao, &s, &preset5, 0, 1, 0) == 0,
          "start window stub still ok");
    app_audio_output_update_state(&ao, 1, 0, 0, 0);
    CHECK(ao.dev == NULL && ao.device_failed == 1 &&
              strcmp(app_audio_output_device_name(&ao), "unavailable") == 0,
          "window without SDL audio -> device unavailable, no crash");
    app_audio_output_shutdown(&ao);
}

/* T-263: серия изменений настроек при остановленном/приглушённом в меню выводе
 * должна примениться на первом же рендер-блоке после возобновления полёта
 * (включая as_reset на старте полёта и set_preset). */
static void test_live_settings_paused_menu(void) {
    app_audio_output ao;
    ui_audio_settings base = make_defaults();
    ui_audio_settings s1, s2, final;
    cp_desc preset5, preset3;
    app_audio_mapping m;
    as_stats stats;
    uint32_t desc_before;

    make_preset5(&preset5);
    app_audio_output_init(&ao);
    CHECK(app_audio_output_start(&ao, &base, &preset5, 0, 0, 1) == 0,
          "live: start headless ok");
    app_audio_output_update_state(&ao, 1, 0, 0, 0); /* меню: muted/pause, рендера нет */
    CHECK(ao.last_muted == 1 && ao.last_active == 0, "live: menu muted/paused");
    memset(&stats, 0, sizeof(stats));
    stats.struct_size = (uint32_t)sizeof(stats);
    as_get_stats(&stats);
    CHECK(stats.blocks_rendered == 0u, "live: no render blocks while paused in menu");

    /* 3 изменения подряд без рендера: нечётное число desc-обновлений после
     * старта (при старом parity последний desc терялся). Меняем все 9 полей. */
    s1 = base;
    s1.enabled = 0u;
    s1.master = 20u;
    s1.motors = 20u;
    s1.props = 20u;
    s1.wind = 20u;
    s1.beeps = 20u;
    s1.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF;
    s1.quality = (uint8_t)UI_AUDIO_QUALITY_LOW;
    s1.mute_unfocused = 0u;
    desc_before = ao.stat_desc_updates;
    app_audio_output_apply_settings(&ao, &s1);
    CHECK(ao.stat_settings_applied == 1u && ao.stat_desc_updates == desc_before + 1u &&
              ao.last_block_frames == 512u,
          "live: settings #1 applied while menu paused");

    s2 = s1;
    s2.enabled = 1u;
    s2.master = 35u;
    s2.motors = 40u;
    s2.props = 30u;
    s2.wind = 40u;
    s2.beeps = 100u;
    s2.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLUEJAY;
    s2.quality = (uint8_t)UI_AUDIO_QUALITY_MEDIUM;
    s2.mute_unfocused = 1u;
    app_audio_output_apply_settings(&ao, &s2);
    CHECK(ao.stat_settings_applied == 2u && ao.stat_desc_updates == desc_before + 2u &&
              ao.last_block_frames == 256u,
          "live: settings #2 applied while menu paused");

    final = s2;
    final.enabled = 1u;
    final.master = 65u;
    final.motors = 50u;
    final.props = 40u;
    final.wind = 30u;
    final.beeps = 60u;
    final.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    final.quality = (uint8_t)UI_AUDIO_QUALITY_HIGH;
    final.mute_unfocused = 0u;
    final.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_X2;
    app_audio_output_apply_settings(&ao, &final);
    CHECK(ao.stat_settings_applied == 3u && ao.stat_desc_updates == desc_before + 3u &&
              ao.last_block_frames == 256u && ao.last_muted == 1,
          "live: settings #3 applied while menu paused (no unmute/no render)");
    CHECK(ao.stat_pumps == 0u, "live: no pump while menu paused");
    as_get_stats(&stats);
    CHECK(stats.blocks_rendered == 0u, "live: still no render before resume");

    /* Старт полёта: as_reset + снятие mute/pause; первый же рендер-блок должен
     * применить последние master/profile/desc (а не потерять из-за parity). */
    app_audio_output_mark_flight_start(&ao); /* as_reset(), pending STARTUP */
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0 && ao.last_active == 1, "live: flight resume unmuted");
    app_audio_output_frame(&ao);
    CHECK(ao.stat_pumps == 1u && ao.stat_blocks_pumped == 3u, "live: resumed frame pumped");
    app_audio_mapping_from_settings(&final, &m);
    as_get_stats(&stats);
    CHECK(stats.blocks_rendered >= 3u, "live: render blocks processed after resume");
    CHECK(fabsf(as_get_master_gain() - m.master_gain) < 1e-6f &&
              fabsf(as__g.out_gain_cur - m.master_gain) < 1e-4f,
          "live: master gain applied on first resumed block (65%)");
    CHECK(as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH && as__g.os_factor_cur == 2u &&
              as_get_oversampling() == 2u,
          "live: quality HIGH + explicit oversampling x2 applied on resume (x2)");
    CHECK(as__g.desc_cur.struct_size == (uint32_t)sizeof(as_drone_desc) &&
              fabsf(as__g.desc_cur.motor_gain - 0.50f) < 1e-6f &&
              fabsf(as__g.desc_cur.prop_gain - 0.40f) < 1e-6f &&
              fabsf(as__g.desc_cur.wind_gain_coeff - (0.30f / 900.0f)) < 1e-8f,
          "live: final desc motor/prop/wind applied on resume (0.50/0.40/0.30)");
    CHECK(as__g.desc_cur.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S &&
              as__g.desc_cur.beep_strength == m.beep_strength &&
              as__g.desc_cur.startup_beep_enable == m.startup_beep_enable &&
              as__g.desc_cur.beacon_enable == m.beacon_enable &&
              as__g.desc_cur.beep_source == AS_BEEP_SOURCE_SYNTH,
          "live: final desc beep profile/strength/events/source applied");
    CHECK(as_atomic_load_u32(&as__g.muted) == 0u, "live: core unmuted after resume");
    CHECK(ao.pending_startup == 0 && ao.stat_events[AS_EVENT_STARTUP] == 0u,
          "live: no synthetic STARTUP at flight resume (T-006)");
    app_audio_output_push_esc_event(&ao, 200u, 2u, 0u, 492.4f, 1041.0f, 40u);
    CHECK(ao.stat_events[AS_EVENT_STARTUP] == 1u,
          "live: real ESC startup melody produces AS_EVENT_STARTUP");

    /* mute_unfocused (0 в финале): потеря фокуса не глушит; переключение в 1
     * приоритетно на следующем update_state. */
    app_audio_output_update_state(&ao, 0, 1, 0, 1);
    CHECK(ao.last_muted == 0 && as_atomic_load_u32(&as__g.muted) == 0u,
          "live: mute_unfocused=0 keeps sound on focus loss");
    final.mute_unfocused = 1u;
    app_audio_output_apply_settings(&ao, &final);
    app_audio_output_update_state(&ao, 0, 1, 0, 1);
    CHECK(ao.last_muted == 1 && as_atomic_load_u32(&as__g.muted) == 1u,
          "live: mute_unfocused=1 mutes on focus loss next update");
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    CHECK(ao.last_muted == 0, "live: focus regain unmutes");
    app_audio_output_shutdown(&ao);

    /* set_preset в паузе меню + несколько изменений настроек подряд (3 desc-сета
     * без рендера): после возобновления применяются финальные настройки и пресет. */
    base = make_defaults();
    app_audio_output_init(&ao);
    CHECK(app_audio_output_start(&ao, &base, &preset5, 0, 0, 1) == 0,
          "live preset: start headless ok");
    app_audio_output_update_state(&ao, 1, 0, 0, 0);
    s1 = base;
    s1.master = 40u;
    s1.motors = 60u;
    s1.props = 70u;
    s1.beeps = 50u;
    s1.beep_profile = (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
    app_audio_output_apply_settings(&ao, &s1);
    s2 = s1;
    s2.master = 75u;
    s2.motors = 35u;
    s2.props = 55u;
    s2.quality = (uint8_t)UI_AUDIO_QUALITY_HIGH;
    s2.oversampling = (uint8_t)UI_AUDIO_OVERSAMPLING_X4;
    app_audio_output_apply_settings(&ao, &s2);
    make_preset5(&preset3);
    for (uint32_t i = 0u; i < 4u; i++) {
        preset3.powertrain.prop[i].diameter_m = 0.0762f;
        preset3.powertrain.prop[i].pitch_m = 0.0635f;
    }
    desc_before = ao.stat_desc_updates;
    app_audio_output_set_preset(&ao, &preset3);
    CHECK(ao.stat_desc_updates == desc_before + 1u && ao.last_muted == 1,
          "live preset: set_preset rebuilds desc while paused");
    as_get_stats(&stats);
    CHECK(stats.blocks_rendered == 0u, "live preset: still no render while paused");
    app_audio_output_update_state(&ao, 0, 0, 0, 1);
    app_audio_output_frame(&ao);
    CHECK(fabsf(as_get_master_gain() - 0.75f) < 1e-6f &&
              as__g.profile_cur == (uint8_t)AS_PROFILE_HIGH && as__g.os_factor_cur == 4u &&
              as_get_oversampling() == 4u,
          "live preset: master 75%/HIGH + explicit x4 applied on resume");
    CHECK(fabsf(as__g.desc_cur.prop_dia_m - 0.0762f) < 1e-6f &&
              fabsf(as__g.desc_cur.prop_pitch_m - 0.0635f) < 1e-6f &&
              fabsf(as__g.desc_cur.motor_gain - 0.35f) < 1e-6f &&
              fabsf(as__g.desc_cur.prop_gain - 0.55f) < 1e-6f &&
              as__g.desc_cur.beep_firmware == (uint8_t)AS_BEEP_FIRMWARE_BLHELI_S,
          "live preset: final 3\" preset + latest settings applied on resume");
    app_audio_output_shutdown(&ao);
}

int main(void) {
    test_mapping();
    test_config();
    test_desc();
    test_telemetry();
    test_event_builders();
    test_stateful();
    test_live_settings_paused_menu();
    if (fails != 0) {
        printf("test_app_audio_output: %d failure(s) of %d checks\n", fails, checks);
        return 1;
    }
    printf("test_app_audio_output: OK (%d checks)\n", checks);
    return 0;
}

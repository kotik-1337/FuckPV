/* test_app_esc_settings.c — T-001-esc_simulation_bluejay: unit-тесты
 * settings_esc.json v1 (defaults/by_drone/by_motor), валидация/клампы,
 * приоритет override, применение к cp_world/esc_4way_engine, конвертеры. */
#include "app_esc_settings.h"
#include "mt_api/core_physics.h"
#include "mt_default_desc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                                           \
  do {                                                                                             \
    checks++;                                                                                      \
    if (!(cond)) {                                                                                 \
      printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);                                       \
      fails++;                                                                                     \
    }                                                                                              \
  } while (0)

static int write_file_raw(const char *path, const char *data) {
  FILE *f = fopen(path, "wb");
  size_t n = strlen(data);
  if (!f)
    return -1;
  if (fwrite(data, 1u, n, f) != n) {
    fclose(f);
    return -1;
  }
  fclose(f);
  return 0;
}

static char *read_file_raw(const char *path) {
  FILE *f = fopen(path, "rb");
  long sz;
  char *buf;
  size_t rd;
  if (!f)
    return NULL;
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return NULL;
  }
  sz = ftell(f);
  if (sz < 0 || fseek(f, 0, SEEK_SET) != 0) {
    fclose(f);
    return NULL;
  }
  buf = (char *)malloc((size_t)sz + 1u);
  if (!buf) {
    fclose(f);
    return NULL;
  }
  rd = fread(buf, 1u, (size_t)sz, f);
  fclose(f);
  if (rd != (size_t)sz) {
    free(buf);
    return NULL;
  }
  buf[sz] = '\0';
  return buf;
}

static int file_exists(const char *path) {
  FILE *f = fopen(path, "rb");
  if (!f)
    return 0;
  fclose(f);
  return 1;
}

static int cfg_eq(const cp_esc_cfg *a, const cp_esc_cfg *b) {
  if (a->startup_power_min != b->startup_power_min ||
      a->startup_power_max != b->startup_power_max ||
      a->commutation_timing != b->commutation_timing ||
      a->demag_compensation != b->demag_compensation || a->direction != b->direction ||
      a->pwm_khz != b->pwm_khz || a->rpm_power_slope != b->rpm_power_slope ||
      a->braking_strength != b->braking_strength || a->brake_on_stop != b->brake_on_stop ||
      a->temperature_protection != b->temperature_protection ||
      a->beep_strength != b->beep_strength || a->beacon_strength != b->beacon_strength ||
      a->beacon_delay != b->beacon_delay || a->power_rating != b->power_rating ||
      a->safety_arm_edt != b->safety_arm_edt || a->led_control != b->led_control ||
      a->startup_beep != b->startup_beep || a->mcu_class != b->mcu_class ||
      a->startup_melody_wait_ms != b->startup_melody_wait_ms ||
      a->startup_melody_len != b->startup_melody_len)
    return 0;
  return memcmp(a->startup_melody, b->startup_melody, APP_ESC_MELODY_SIZE) == 0;
}

static void test_defaults_clamp_converters(void) {
  app_esc_settings s;
  cp_esc_cfg dcfg;
  cp_esc_cfg eff;
  esc_bluejay_settings es;
  app_esc_override ov;
  int changed;

  app_esc_settings_defaults(&s);
  cp_world_esc_cfg_default(&dcfg);
  esc_bluejay_settings_defaults(&es);
  CHECK(s.defaults.mask == APP_ESC_MASK_ALL, "defaults mask ALL");
  CHECK(s.by_drone_count == 0, "defaults by_drone empty");
  CHECK(s.by_motor[0].mask == 0u && s.by_motor[3].mask == 0u, "defaults by_motor empty");
  CHECK(s.defaults.pwm_khz_variant == 48u && s.defaults.startup_power_min == 21u &&
            s.defaults.startup_power_max == 5u && s.defaults.commutation_timing == 4u &&
            s.defaults.demag_compensation == 2u && s.defaults.direction == 1u &&
            s.defaults.rpm_power_slope == 9u && s.defaults.braking_strength == 255u &&
            s.defaults.brake_on_stop == 0u && s.defaults.temperature_protection == 0u &&
            s.defaults.beep_strength == 40u && s.defaults.beacon_strength == 80u &&
            s.defaults.beacon_delay == 4u && s.defaults.power_rating == 2u &&
            s.defaults.safety_arm_edt == 0u && s.defaults.led_control == 0u &&
            s.defaults.startup_beep == 1u && s.defaults.mcu_class == 0u &&
            s.defaults.startup_melody_wait_ms == 0u &&
            s.defaults.startup_melody_len == dcfg.startup_melody_len,
        "Bluejay v0.21 defaults");
  esc_bluejay_settings_defaults(&es);
  CHECK(s.defaults.pwm_khz_variant == es.pwm_khz_variant && s.defaults.direction == es.direction &&
            s.defaults.startup_power_min == es.startup_power_min &&
            s.defaults.startup_melody_len == 27u &&
            memcmp(s.defaults.startup_melody, es.startup_melody, 27u) == 0,
        "defaults match esc_bluejay_settings_defaults");
  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 0, &eff) == 0, "effective defaults");
  CHECK(cfg_eq(&eff, &dcfg), "effective defaults == cp_world_esc_cfg_default");

  /* Клампы всех диапазонов. */
  app_esc_override_clear(&ov);
  ov.mask = APP_ESC_MASK_ALL;
  ov.pwm_khz_variant = 50u;
  ov.startup_power_max = 200u;
  ov.commutation_timing = 0u;
  ov.demag_compensation = 9u;
  ov.direction = 9u;
  ov.rpm_power_slope = 20u;
  ov.temperature_protection = 9u;
  ov.beacon_delay = 0u;
  ov.power_rating = 0u;
  ov.led_control = 100u;
  ov.brake_on_stop = 5u;
  ov.safety_arm_edt = 5u;
  ov.startup_beep = 9u;
  ov.mcu_class = 9u;
  ov.startup_melody_len = 200u;
  changed = app_esc_override_clamp(&ov);
  CHECK(changed >= 14, "clamp counts changed fields");
  CHECK(ov.pwm_khz_variant == 48u && ov.startup_power_max == 80u && ov.commutation_timing == 1u &&
            ov.demag_compensation == 3u && ov.direction == 4u && ov.rpm_power_slope == 13u &&
            ov.temperature_protection == 7u && ov.beacon_delay == 1u && ov.power_rating == 1u &&
            ov.led_control == 63u && ov.brake_on_stop == 1u && ov.safety_arm_edt == 1u &&
            ov.startup_beep == 1u && ov.mcu_class == 1u &&
            ov.startup_melody_len == APP_ESC_MELODY_SIZE,
        "clamp ranges/enums/bools/melody");
  {
    cp_esc_cfg c;
    cp_world_esc_cfg_default(&c);
    c.pwm_khz = 17u;
    c.startup_power_max = 90u;
    c.commutation_timing = 0u;
    c.demag_compensation = 0u;
    c.direction = 0u;
    c.rpm_power_slope = 14u;
    c.brake_on_stop = 2u;
    c.temperature_protection = 8u;
    c.beacon_delay = 6u;
    c.power_rating = 3u;
    c.safety_arm_edt = 2u;
    c.led_control = 64u;
    c.startup_beep = 2u;
    c.mcu_class = 2u;
    c.startup_melody_len = 200u;
    CHECK(app_esc_cfg_clamp(&c) >= 14, "cfg clamp counts");
    CHECK(c.pwm_khz == 48u && c.startup_power_max == 80u && c.commutation_timing == 1u &&
              c.demag_compensation == 1u && c.direction == 1u && c.rpm_power_slope == 13u &&
              c.brake_on_stop == 1u && c.temperature_protection == 7u && c.beacon_delay == 5u &&
              c.power_rating == 2u && c.safety_arm_edt == 1u && c.led_control == 63u &&
              c.startup_beep == 1u && c.mcu_class == 1u &&
              c.startup_melody_len == APP_ESC_MELODY_SIZE,
          "cfg clamp results");
  }

  /* Конвертеры cp_esc_cfg <-> esc_bluejay_settings (явный маппинг полей). */
  {
    cp_esc_cfg c;
    cp_esc_cfg back;
    esc_bluejay_settings e;
    uint8_t mel[3] = {2u, 60u, 4u};
    cp_world_esc_cfg_default(&c);
    c.pwm_khz = 96u;
    c.direction = 3u;
    c.mcu_class = 1u;
    c.startup_melody_len = 3u;
    memset(c.startup_melody, 0xFF, sizeof(c.startup_melody));
    memcpy(c.startup_melody, mel, 3u);
    app_esc_settings_cfg_to_engine(&c, &e);
    CHECK(e.pwm_khz_variant == 96u && e.direction == 3u && e.startup_melody[0] == 2u &&
              e.startup_melody[2] == 4u && e.startup_melody[3] == 0xFFu,
          "cfg_to_engine maps pwm/melody");
    app_esc_settings_engine_to_cfg(&e, &back);
    CHECK(back.pwm_khz == 96u && back.direction == 3u && back.mcu_class == 0u &&
              back.startup_melody_len == 3u && memcmp(back.startup_melody, mel, 3u) == 0,
          "engine_to_cfg maps back (melody len, mcu_class model ext)");
    app_esc_settings_cfg_to_engine(&dcfg, &e);
    app_esc_settings_engine_to_cfg(&e, &back);
    CHECK(cfg_eq(&back, &dcfg), "default cfg round-trip via engine struct");
  }
}

static void test_json_roundtrip_and_errors(void) {
  app_esc_settings_state st;
  app_esc_settings parsed;
  app_esc_settings keep;
  char buf[32768];
  char buf2[32768];
  char err[256];
  char warn[256];
  size_t len = 0u;
  size_t len2 = 0u;
  uint32_t v = 0u;
  uint8_t mel[3] = {2u, 60u, 4u};
  uint8_t outmel[APP_ESC_MELODY_SIZE];
  uint8_t outlen = 0u;
  cp_esc_cfg cfg;

  app_esc_settings_init(&st, "unused.json", 1);
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 30u) == 1,
        "set defaults field");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_PWM_KHZ,
                                   96u) == 1,
        "set defaults pwm");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DRONE, "drone_5_freestyle", -1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 40u) == 1,
        "set drone override");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DRONE, "drone_3_cinewhoop", -1,
                                   APP_ESC_FIELD_DIRECTION, 2u) == 1,
        "set drone direction");
  CHECK(app_esc_settings_set_melody(&st, APP_ESC_SCOPE_DRONE, "drone_3_cinewhoop", -1, mel, 3u) ==
            1,
        "set drone melody");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 50u) == 1,
        "set motor override");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1, APP_ESC_FIELD_DIRECTION,
                                   4u) == 1,
        "set motor direction");
  CHECK(app_esc_settings_build_json(app_esc_settings_get(&st), buf, sizeof(buf), &len) == 0 &&
            len > 100u,
        "build json");
  CHECK(strstr(buf, "\"$schema\": \"urn:fuckpv:schema:settings_esc:v1\"") != NULL &&
            strstr(buf, "\"format_version\": 1") != NULL &&
            strstr(buf, "\"firmware\": \"bluejay\"") != NULL &&
            strstr(buf, "\"fw_revision\": \"0.21\"") != NULL &&
            strstr(buf, "\"layout_revision\": 208") != NULL &&
            strstr(buf, "\"defaults\"") != NULL && strstr(buf, "\"pwm_khz_variant\": 96") != NULL &&
            strstr(buf, "\"startup_power_min\": 30") != NULL &&
            strstr(buf, "\"by_drone\"") != NULL && strstr(buf, "\"drone_5_freestyle\"") != NULL &&
            strstr(buf, "\"by_motor\"") != NULL &&
            strstr(buf, "\"startup_melody\": [2, 60, 4]") != NULL,
        "json contents");
  err[0] = '\0';
  warn[0] = '\0';
  CHECK(app_esc_settings_parse_json(buf, &parsed, warn, sizeof(warn), err, sizeof(err)) == 0,
        "parse roundtrip");
  CHECK(warn[0] == '\0' && err[0] == '\0', "no warnings on canonical json");
  CHECK(app_esc_settings_build_json(&parsed, buf2, sizeof(buf2), &len2) == 0 && len2 == len &&
            strcmp(buf, buf2) == 0,
        "json roundtrip canonical");
  CHECK(app_esc_settings_get_field(&parsed, "drone_5_freestyle", 0, APP_ESC_FIELD_STARTUP_POWER_MIN,
                                   &v) &&
            v == 40u && parsed.by_drone_count == 2,
        "parsed by_drone");
  CHECK(app_esc_settings_get_field(&parsed, "drone_5_freestyle", 1, APP_ESC_FIELD_STARTUP_POWER_MIN,
                                   &v) &&
            v == 50u,
        "parsed by_motor wins");
  CHECK(app_esc_settings_get_field(&parsed, "drone_3_cinewhoop", 0, APP_ESC_FIELD_DIRECTION, &v) &&
            v == 2u,
        "parsed drone direction");
  CHECK(app_esc_settings_get_melody(&parsed, "drone_3_cinewhoop", 0, outmel, sizeof(outmel),
                                    &outlen) == 0 &&
            outlen == 3u && outmel[0] == 2u && outmel[2] == 4u,
        "parsed melody override");
  CHECK(app_esc_settings_get_field(&parsed, NULL, 0, APP_ESC_FIELD_PWM_KHZ, &v) && v == 96u,
        "parsed defaults pwm");

  /* Частичный JSON + алиас pwm_khz + клампы + неизвестные ключи. */
  {
    const char *js = "{\"format_version\":1,\"$schema\":\"urn:fuckpv:schema:settings_esc:v1\","
                     "\"firmware\":\"bluejay\",\"fw_revision\":\"0.21\",\"layout_revision\":208,"
                     "\"defaults\":{\"pwm_khz\":24,\"startup_power_max\":999,"
                     "\"commutation_timing\":0,\"future_key\":123,"
                     "\"startup_melody\":[1,300,3]},"
                     "\"by_drone\":{\"drone_5_freestyle\":{\"startup_power_min\":40,"
                     "\"demag_compensation\":3}},"
                     "\"by_motor\":[{},{\"direction\":2,\"startup_power_min\":50},{}]}";
    warn[0] = '\0';
    err[0] = '\0';
    CHECK(app_esc_settings_parse_json(js, &parsed, warn, sizeof(warn), err, sizeof(err)) == 0,
          "parse partial/alias/unknown");
    CHECK(strstr(warn, "unknown_keys=1") != NULL && strstr(warn, "clamped_fields=") != NULL,
          "warnings unknown/clamped");
    CHECK(app_esc_settings_effective(&parsed, "drone_5_freestyle", 1, &cfg) == 0,
          "effective parsed");
    CHECK(cfg.pwm_khz == 24u && cfg.startup_power_max == 80u && cfg.commutation_timing == 1u &&
              cfg.startup_power_min == 50u && cfg.direction == 2u && cfg.demag_compensation == 3u &&
              cfg.startup_melody_len == 3u && cfg.startup_melody[0] == 1u &&
              cfg.startup_melody[1] == 255u && cfg.startup_melody[2] == 3u,
          "parsed clamps/priority/melody");
    CHECK(app_esc_settings_effective(&parsed, "other_drone", 0, &cfg) == 0 &&
              cfg.startup_power_min == 21u && cfg.direction == 1u,
          "other drone uses defaults");
    CHECK(app_esc_settings_effective(&parsed, "drone_5_freestyle", 0, &cfg) == 0 &&
              cfg.startup_power_min == 40u && cfg.direction == 1u,
          "drone override / motor 0 independent");
  }

  /* Ошибки формата/версии/типа не меняют out. */
  app_esc_settings_defaults(&keep);
  (void)app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_DIRECTION,
                                   3u);
  keep = st.settings;
  {
    struct {
      const char *js;
      const char *label;
    } bad[] = {
        {"{\"defaults\":{}}", "missing format_version"},
        {"{\"format_version\":2,\"defaults\":{}}", "unsupported version"},
        {"{\"format_version\":\"1\",\"defaults\":{}}", "string version"},
        {"{\"format_version\":1}", "missing defaults"},
        {"{\"format_version\":1,\"defaults\":{\"direction\":\"two\"}}", "wrong field type"},
        {"{\"format_version\":1,\"defaults\":{\"startup_melody\":\"abc\"}}", "melody wrong type"},
        {"{\"format_version\":1,\"firmware\":\"blheli\",\"defaults\":{}}", "wrong firmware"},
        {"{\"format_version\":1,\"layout_revision\":207,\"defaults\":{}}", "wrong layout"},
        {"{\"format_version\":1,\"defaults\":{\"direction\":2}", "malformed json"},
        {"{\"format_version\":1,\"defaults\":{}} trailing", "trailing garbage"},
    };
    int i;
    for (i = 0; i < (int)(sizeof(bad) / sizeof(bad[0])); i++) {
      parsed = keep;
      err[0] = '\0';
      CHECK(app_esc_settings_parse_json(bad[i].js, &parsed, NULL, 0u, err, sizeof(err)) == -1 &&
                err[0] != '\0',
            bad[i].label);
      CHECK(app_esc_settings_get_field(&parsed, NULL, 0, APP_ESC_FIELD_DIRECTION, &v) && v == 3u,
            "parse error leaves out unchanged");
    }
    parsed = keep;
    CHECK(app_esc_settings_parse_json(
              "{\"format_version\":1,\"defaults\":{\"startup_melody\":[256,-1,2]}}", &parsed, NULL,
              0u, err, sizeof(err)) == 0 &&
              parsed.defaults.startup_melody_len == 3u &&
              parsed.defaults.startup_melody[0] == 255u && parsed.defaults.startup_melody[1] == 0u,
          "melody bytes clamped");
  }
  {
    char longmel[2048];
    size_t pos = 0u;
    int i;
    pos += (size_t)snprintf(longmel + pos, sizeof(longmel) - pos,
                            "{\"format_version\":1,\"defaults\":{\"startup_melody\":[");
    for (i = 0; i < 129; i++)
      pos += (size_t)snprintf(longmel + pos, sizeof(longmel) - pos, "%s0", i ? "," : "");
    snprintf(longmel + pos, sizeof(longmel) - pos, "]}}");
    CHECK(app_esc_settings_parse_json(longmel, &parsed, NULL, 0u, err, sizeof(err)) == -1,
          "melody > 128 rejected");
  }
  {
    char mot[1024];
    size_t pos = 0u;
    pos += (size_t)snprintf(mot + pos, sizeof(mot) - pos,
                            "{\"format_version\":1,\"defaults\":{},\"by_motor\":[");
    for (int i = 0; i < 5; i++)
      pos += (size_t)snprintf(mot + pos, sizeof(mot) - pos, "%s{}", i ? "," : "");
    snprintf(mot + pos, sizeof(mot) - pos, "]}");
    CHECK(app_esc_settings_parse_json(mot, &parsed, NULL, 0u, err, sizeof(err)) == -1,
          "by_motor > 4 rejected");
  }
}

static void test_merge_priority_independence(void) {
  app_esc_settings_state st;
  app_esc_settings s;
  cp_esc_cfg c;
  cp_desc desc;
  cp_world *w;
  cp_world *w1;
  cp_world *w2;
  cp_world *w3;
  cp_esc_cfg g0, g1, g2, g3;
  cp_esc_input in;
  cp_state state;
  uint64_t h1, h2, h3;

  app_esc_settings_init(&st, "unused2.json", 1);
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 30u) == 1,
        "base defaults min=30");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_DIRECTION,
                                   1u) == 0,
        "same defaults direction no change");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DRONE, "drone_5_freestyle", -1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 40u) == 1 &&
            app_esc_settings_set_field(&st, APP_ESC_SCOPE_DRONE, "drone_5_freestyle", -1,
                                       APP_ESC_FIELD_DIRECTION, 2u) == 1,
        "drone overrides");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 50u) == 1 &&
            app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1, APP_ESC_FIELD_DIRECTION,
                                       4u) == 1 &&
            app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 3, APP_ESC_FIELD_LED_CONTROL,
                                       7u) == 1,
        "motor overrides");
  s = st.settings;

  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 0, &c) == 0 &&
            c.startup_power_min == 40u && c.direction == 2u && c.led_control == 0u,
        "effective drone/esc0");
  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 1, &c) == 0 &&
            c.startup_power_min == 50u && c.direction == 4u,
        "effective motor1 overrides drone");
  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 2, &c) == 0 &&
            c.startup_power_min == 40u && c.direction == 2u,
        "effective esc2 independent");
  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 3, &c) == 0 &&
            c.startup_power_min == 40u && c.direction == 2u && c.led_control == 7u,
        "effective esc3 led only");
  CHECK(app_esc_settings_effective(&s, "drone_3_cinewhoop", 2, &c) == 0 &&
            c.startup_power_min == 30u && c.direction == 1u && c.led_control == 0u,
        "other drone defaults; motor2 not overridden");
  CHECK(app_esc_settings_effective(&s, "drone_3_cinewhoop", 1, &c) == 0 &&
            c.startup_power_min == 50u && c.direction == 4u,
        "top-level by_motor applies to all drones");
  CHECK(app_esc_settings_effective(&s, "drone_3_cinewhoop", 3, &c) == 0 && c.led_control == 7u,
        "top-level by_motor3 applies to all drones");
  CHECK(app_esc_settings_effective(&s, NULL, 0, &c) == 0 && c.startup_power_min == 30u,
        "NULL drone -> defaults+motor only");

  /* Применение к cp_world и 4 независимым ESC. */
  mt_default_desc(&desc);
  w = cp_create(&desc, NULL);
  CHECK(w != NULL, "cp_create");
  if (!w)
    return;
  cp_reset(w, &desc, desc.master_seed);
  CHECK(app_esc_settings_apply_to_world(&s, w, "drone_5_freestyle") == 0, "apply world");
  CHECK(cp_world_get_esc_cfg(w, 0, &g0) == 0 && cp_world_get_esc_cfg(w, 1, &g1) == 0 &&
            cp_world_get_esc_cfg(w, 2, &g2) == 0 && cp_world_get_esc_cfg(w, 3, &g3) == 0,
        "get esc cfg 0..3");
  CHECK(g0.startup_power_min == 40u && g0.direction == 2u && g0.led_control == 0u,
        "world esc0 override");
  CHECK(g1.startup_power_min == 50u && g1.direction == 4u && g1.led_control == 0u,
        "world esc1 override independent");
  CHECK(g2.startup_power_min == 40u && g2.direction == 2u && g2.led_control == 0u,
        "world esc2 not changed by motor1");
  CHECK(g3.startup_power_min == 40u && g3.direction == 2u && g3.led_control == 7u,
        "world esc3 motor3 led");
  CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", 1, &c) == 0 && cfg_eq(&g1, &c),
        "world esc1 equals effective");
  cp_destroy(w);

  /* Детерминизм: два мира с одинаковыми настройками дают одинаковый хеш;
   * другие настройки меняют хеш состояния. */
  w1 = cp_create(&desc, NULL);
  w2 = cp_create(&desc, NULL);
  w3 = cp_create(&desc, NULL);
  CHECK(w1 && w2 && w3, "cp_create x3");
  if (!w1 || !w2 || !w3) {
    if (w1)
      cp_destroy(w1);
    if (w2)
      cp_destroy(w2);
    if (w3)
      cp_destroy(w3);
    return;
  }
  cp_reset(w1, &desc, desc.master_seed);
  cp_reset(w2, &desc, desc.master_seed);
  cp_reset(w3, &desc, desc.master_seed);
  CHECK(app_esc_settings_apply_to_world(&s, w1, "drone_5_freestyle") == 0 &&
            app_esc_settings_apply_to_world(&s, w2, "drone_5_freestyle") == 0 &&
            app_esc_settings_apply_to_world(&s, w3, "drone_3_cinewhoop") == 0,
        "apply world determinism");
  memset(&in, 0, sizeof(in));
  for (int i = 0; i < 64; i++) {
    cp_step(w1, &in, &state);
    cp_step(w2, &in, &state);
    cp_step(w3, &in, &state);
  }
  h1 = cp_state_hash(w1);
  h2 = cp_state_hash(w2);
  h3 = cp_state_hash(w3);
  CHECK(h1 == h2 && h1 != 0u, "world determinism same settings");
  CHECK(h1 != h3, "different effective settings change state hash");
  cp_destroy(w1);
  cp_destroy(w2);
  cp_destroy(w3);
}

static void test_engine_apply(void) {
  app_esc_settings_state st;
  app_esc_settings s;
  esc_4way_engine eng;
  esc_4way_engine eng2;
  uint8_t ee[ESC_BLUEJAY_EEPROM_SIZE];
  uint8_t ee2[ESC_BLUEJAY_EEPROM_SIZE];
  uint8_t expected[ESC_BLUEJAY_EEPROM_SIZE];

  app_esc_settings_init(&st, "unused3.json", 1);
  (void)app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_DIRECTION,
                                   2u);
  (void)app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 50u);
  (void)app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 2, APP_ESC_FIELD_MCU_CLASS, 1u);
  s = st.settings;
  esc_engine_init(&eng, NULL, 4);
  esc_engine_init(&eng2, NULL, 4);
  CHECK(app_esc_settings_apply_to_engine(&s, &eng, "drone_5_freestyle") == 0, "apply to engine");
  CHECK(app_esc_settings_apply_to_engine(&s, &eng2, "drone_5_freestyle") == 0,
        "apply to engine second");
  CHECK(esc_engine_signature(&eng, 2) == ESC_4WAY_SIGNATURE_EFM8BB1 &&
            esc_engine_signature(&eng, 0) == ESC_4WAY_SIGNATURE_EFM8BB2,
        "mcu_class 1 -> BB1 signature");
  for (int i = 0; i < 4; i++) {
    cp_esc_cfg eff;
    esc_bluejay_settings es;
    esc_bluejay_settings got;
    cp_esc_cfg back;
    CHECK(esc_engine_get_eeprom(&eng, (uint8_t)i, ee) == 1 &&
              esc_engine_get_eeprom(&eng2, (uint8_t)i, ee2) == 1 &&
              memcmp(ee, ee2, sizeof(ee)) == 0,
          "engine eeprom determinism");
    CHECK(app_esc_settings_effective(&s, "drone_5_freestyle", i, &eff) == 0, "engine effective");
    app_esc_settings_cfg_to_engine(&eff, &es);
    esc_bluejay_build_eeprom(&es, expected);
    if (i == 2) {
      /* mcu_class=1: движок пишет MCU-тег BB1 по сигнатуре ESC. */
      CHECK(memcmp(ee + ESC_BJ_OFF_MCU_TAG, "#BLHELI$EFM8B11#", ESC_BJ_TAG_SIZE) == 0 &&
                memcmp(ee, expected, ESC_BJ_OFF_MCU_TAG) == 0 &&
                memcmp(ee + ESC_BJ_OFF_MCU_TAG + ESC_BJ_TAG_SIZE,
                       expected + ESC_BJ_OFF_MCU_TAG + ESC_BJ_TAG_SIZE,
                       sizeof(ee) - ESC_BJ_OFF_MCU_TAG - ESC_BJ_TAG_SIZE) == 0,
            "engine eeprom BB1 (mcu_class=1)");
    } else {
      CHECK(memcmp(ee, expected, sizeof(ee)) == 0, "engine eeprom == build_eeprom");
    }
    CHECK(esc_engine_get_settings(&eng, (uint8_t)i, &got) == 1, "engine get settings");
    app_esc_settings_engine_to_cfg(&got, &back);
    CHECK(back.direction == eff.direction && back.startup_power_min == eff.startup_power_min &&
              back.pwm_khz == eff.pwm_khz && back.mcu_class == 0u &&
              back.startup_melody_len == eff.startup_melody_len,
          "engine settings match effective");
    if (i == 1)
      CHECK(back.startup_power_min == 50u, "engine motor1 min=50");
  }
}

static void test_files_state_events(void) {
  const char *path = "test_app_esc_tmp_settings_esc.json";
  const char *disabled_path = "test_app_esc_tmp_settings_esc_disabled.json";
  const char *missing_path = "test_app_esc_tmp_no_dir_xyz/settings_esc.json";
  char tmp[256];
  char bak[256];
  char err[256];
  char warn[256];
  app_esc_settings s;
  app_esc_settings out;
  app_esc_settings_state st;
  app_esc_settings_info info;
  uint32_t v = 0u;
  int rc;

  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  snprintf(bak, sizeof(bak), "%s.bak", path);
  remove(path);
  remove(tmp);
  remove(bak);
  remove(disabled_path);

  app_esc_settings_defaults(&out);
  out.defaults.direction = 3u;
  CHECK(app_esc_settings_load_file(&out, path, warn, sizeof(warn)) == 0 &&
            out.defaults.direction == 1u,
        "missing file -> defaults");

  app_esc_settings_init(&st, path, 0);
  CHECK(app_esc_settings_load(&st, err, sizeof(err)) == 0 && st.loaded == 0 && st.corrupt == 0 &&
            st.active == 0,
        "state missing load");
  CHECK(strcmp(app_esc_settings_source_name(&st), "default") == 0, "source default");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1,
                                   APP_ESC_FIELD_STARTUP_POWER_MIN, 42u) == 1 &&
            st.dirty == 1 && st.active == 1,
        "state set marks dirty/active");
  CHECK(app_esc_settings_save(&st, err, sizeof(err)) == 0 && st.saves == 1u && st.loaded == 1 &&
            st.dirty == 0 && st.corrupt == 0,
        "state save creates file");
  CHECK(file_exists(path) && !file_exists(tmp) && !file_exists(bak),
        "atomic write leaves no tmp/bak");
  {
    char *txt = read_file_raw(path);
    CHECK(txt != NULL && strstr(txt, "\"startup_power_min\": 42") != NULL &&
              strstr(txt, "\"format_version\": 1") != NULL,
          "saved file contents");
    free(txt);
  }
  app_esc_settings_init(&st, path, 0);
  rc = app_esc_settings_load(&st, err, sizeof(err));
  CHECK(rc == 1 && st.loaded == 1 && st.corrupt == 0 && st.active == 1 &&
            st.settings.defaults.startup_power_min == 42u,
        "state reload");
  CHECK(strcmp(app_esc_settings_source_name(&st), "loaded") == 0, "source loaded");
  app_esc_settings_info_get(&st, &info);
  CHECK(info.loaded == 1 && info.corrupt == 0 && info.dirty == 0 && info.active == 1 &&
            info.by_motor_count == 0u && strcmp(info.source, "loaded") == 0,
        "info loaded");

  /* Коррупт: дефолты в памяти, файл не перезаписывается. */
  CHECK(write_file_raw(path, "{broken json") == 0, "write corrupt file");
  app_esc_settings_init(&st, path, 0);
  rc = app_esc_settings_load(&st, err, sizeof(err));
  CHECK(rc == -1 && st.corrupt == 1 && st.loaded == 0 && st.active == 0 && st.warn[0] != '\0',
        "corrupt detected");
  CHECK(st.settings.defaults.startup_power_min == 21u, "corrupt -> defaults in memory");
  CHECK(strcmp(app_esc_settings_source_name(&st), "corrupt") == 0, "source corrupt");
  CHECK(app_esc_settings_save(&st, err, sizeof(err)) == 0 && st.saves == 0u,
        "corrupt save skipped without dirty");
  {
    char *txt = read_file_raw(path);
    CHECK(txt != NULL && strcmp(txt, "{broken json") == 0, "corrupt file kept untouched");
    free(txt);
  }
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_DIRECTION,
                                   4u) == 1 &&
            st.dirty == 1 && st.active == 1,
        "explicit change over corrupt");
  CHECK(app_esc_settings_save(&st, err, sizeof(err)) == 0 && st.saves == 1u && st.corrupt == 0 &&
            st.loaded == 1,
        "explicit save overwrites corrupt with valid JSON");
  {
    char *txt = read_file_raw(path);
    CHECK(txt != NULL && strstr(txt, "\"direction\": 4") != NULL, "new valid esc file");
    free(txt);
  }

  /* Неверная версия — ошибка без перезаписи. */
  CHECK(write_file_raw(path, "{\"format_version\": 2, \"defaults\": {}}") == 0, "write version 2");
  app_esc_settings_init(&st, path, 0);
  CHECK(app_esc_settings_load(&st, err, sizeof(err)) == -1 && st.corrupt == 1 && err[0] != '\0',
        "unsupported version corrupt");
  {
    char *txt = read_file_raw(path);
    CHECK(txt != NULL && strcmp(txt, "{\"format_version\": 2, \"defaults\": {}}") == 0,
          "version 2 file kept untouched");
    free(txt);
  }

  /* Атомарное сохранение поверх существующего + ошибка пути. */
  app_esc_settings_defaults(&s);
  s.defaults.beacon_delay = 5u;
  CHECK(app_esc_settings_save_file(&s, path, err, sizeof(err)) == 0 && !file_exists(tmp) &&
            !file_exists(bak),
        "save over version2 file");
  CHECK(app_esc_settings_load_file(&out, path, warn, sizeof(warn)) == 1 &&
            out.defaults.beacon_delay == 5u,
        "load new atomic file");
  CHECK(app_esc_settings_save_file(&s, missing_path, err, sizeof(err)) == -1 && err[0] != '\0',
        "save bad path error");
  CHECK(app_esc_settings_save_file(NULL, path, err, sizeof(err)) == -1, "save null error");

  /* disabled / --no-save: без чтения/записи. */
  app_esc_settings_init(&st, disabled_path, 1);
  CHECK(app_esc_settings_load(&st, err, sizeof(err)) == 0 && st.loaded == 0 && st.disabled == 1 &&
            st.active == 0,
        "disabled load -> defaults no read");
  CHECK(strcmp(app_esc_settings_source_name(&st), "disabled") == 0, "source disabled");
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DEFAULTS, NULL, -1, APP_ESC_FIELD_DIRECTION,
                                   2u) == 1,
        "disabled set in memory");
  CHECK(app_esc_settings_save(&st, err, sizeof(err)) == 0 && st.saves == 0u &&
            !file_exists(disabled_path),
        "disabled save noop/no file");

  /* Событие CMD_SAVE_SETTINGS + очистка override + reset. */
  app_esc_settings_init(&st, "unused4.json", 1);
  CHECK(app_esc_settings_handle_save_event(&st, 2u, 3u) == 1 &&
            app_esc_settings_get_field(&st.settings, "drone_5_freestyle", 2,
                                       APP_ESC_FIELD_DIRECTION, &v) &&
            v == 3u,
        "save event sets by_motor[2].direction");
  CHECK(app_esc_settings_handle_save_event(&st, 2u, 3u) == 0, "save event same value no-op");
  CHECK(app_esc_settings_get_field(&st.settings, "drone_5_freestyle", 0, APP_ESC_FIELD_DIRECTION,
                                   &v) &&
            v == 1u,
        "save event motor 2 does not affect esc0");
  CHECK(app_esc_settings_handle_save_event(&st, 5u, 3u) == 0 &&
            app_esc_settings_handle_save_event(&st, 0u, 0u) == 0,
        "save event invalid args ignored");
  {
    cp_esc_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = (uint8_t)CP_ESC_EV_SAVE_SETTINGS;
    ev.esc_index = 0u;
    ev.tone_id = 4u;
    CHECK(app_esc_settings_on_event(&st, &ev) == 1 &&
              app_esc_settings_get_field(&st.settings, "drone_5_freestyle", 0,
                                         APP_ESC_FIELD_DIRECTION, &v) &&
              v == 4u,
          "on_event save settings");
    ev.kind = (uint8_t)CP_ESC_EV_BEEP;
    CHECK(app_esc_settings_on_event(&st, &ev) == 0, "on_event ignores other kinds");
  }
  CHECK(app_esc_settings_set_field(&st, APP_ESC_SCOPE_DRONE, "drone_5_freestyle", -1,
                                   APP_ESC_FIELD_BEEP_STRENGTH, 50u) == 1 &&
            app_esc_settings_set_field(&st, APP_ESC_SCOPE_MOTOR, NULL, 1,
                                       APP_ESC_FIELD_BEEP_STRENGTH, 60u) == 1,
        "set drone/motor for clear test");
  CHECK(app_esc_settings_clear_motor_override(&st, 1) == 1 &&
            app_esc_settings_clear_motor_override(&st, 1) == 0,
        "clear motor override");
  CHECK(app_esc_settings_clear_drone_override(&st, "drone_5_freestyle") == 1 &&
            app_esc_settings_clear_drone_override(&st, "drone_5_freestyle") == 0,
        "clear drone override");
  CHECK(app_esc_settings_reset_to_defaults(&st) == 1 &&
            app_esc_settings_reset_to_defaults(&st) == 0,
        "reset to defaults");
  CHECK(app_esc_settings_get_field(&st.settings, "drone_5_freestyle", 0, APP_ESC_FIELD_DIRECTION,
                                   &v) &&
            v == 1u && st.settings.defaults.startup_power_min == 21u,
        "reset effective defaults");

  remove(path);
  remove(tmp);
  remove(bak);
  remove(disabled_path);
}

int main(void) {
  test_defaults_clamp_converters();
  test_json_roundtrip_and_errors();
  test_merge_priority_independence();
  test_engine_apply();
  test_files_state_events();
  if (fails != 0) {
    printf("test_app_esc_settings: %d failure(s) of %d checks\n", fails, checks);
    return 1;
  }
  printf("test_app_esc_settings: OK (%d checks)\n", checks);
  return 0;
}

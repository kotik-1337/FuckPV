/* app_esc_settings.c — T-001-esc_simulation_bluejay: settings_esc.json v1,
 * слияние/валидация/применение настроек Bluejay v0.21. */
#include "app_esc_settings.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define APP_ESC_JSON_MAX 65536u

static void esc_err(char *err, size_t cap, const char *msg) {
  if (!err || cap == 0u)
    return;
  snprintf(err, cap, "%s", msg ? msg : "");
}

static void esc_copy(char *dst, size_t cap, const char *src) {
  size_t n;
  if (!dst || cap == 0u)
    return;
  if (!src) {
    dst[0] = '\0';
    return;
  }
  n = strlen(src);
  if (n >= cap)
    n = cap - 1u;
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static uint8_t esc_clamp_u8_ll(long long v, int lo, int hi, int *clamped) {
  if (v < lo) {
    if (clamped)
      (*clamped)++;
    return (uint8_t)lo;
  }
  if (v > hi) {
    if (clamped)
      (*clamped)++;
    return (uint8_t)hi;
  }
  return (uint8_t)v;
}

static uint8_t esc_norm_bool_u8(uint8_t v, int *changed) {
  uint8_t n = v != 0u ? 1u : 0u;
  if (n != v && changed)
    (*changed)++;
  return n;
}

static uint8_t esc_norm_pwm_u8(uint8_t v, int *changed) {
  if (v == 24u || v == 48u || v == 96u)
    return v;
  if (changed)
    (*changed)++;
  return 48u;
}

static uint8_t esc_norm_bool_ll(long long v, int *clamped) {
  if (v < 0) {
    if (clamped)
      (*clamped)++;
    return 0u;
  }
  if (v > 1) {
    if (clamped)
      (*clamped)++;
    return 1u;
  }
  return (uint8_t)v;
}

static uint16_t esc_clamp_u16_ll(long long v, int *clamped) {
  if (v < 0) {
    if (clamped)
      (*clamped)++;
    return 0u;
  }
  if (v > 65535) {
    if (clamped)
      (*clamped)++;
    return 65535u;
  }
  return (uint16_t)v;
}

/* ------------------------------ defaults ------------------------------- */

void app_esc_override_clear(app_esc_override *ov) {
  if (!ov)
    return;
  memset(ov, 0, sizeof(*ov));
  memset(ov->startup_melody, 0xFF, sizeof(ov->startup_melody));
}

void app_esc_override_from_cfg(app_esc_override *ov, const cp_esc_cfg *cfg) {
  if (!ov)
    return;
  app_esc_override_clear(ov);
  if (!cfg)
    return;
  ov->mask = APP_ESC_MASK_ALL;
  ov->pwm_khz_variant = cfg->pwm_khz;
  ov->startup_power_min = cfg->startup_power_min;
  ov->startup_power_max = cfg->startup_power_max;
  ov->commutation_timing = cfg->commutation_timing;
  ov->demag_compensation = cfg->demag_compensation;
  ov->direction = cfg->direction;
  ov->rpm_power_slope = cfg->rpm_power_slope;
  ov->braking_strength = cfg->braking_strength;
  ov->brake_on_stop = cfg->brake_on_stop;
  ov->temperature_protection = cfg->temperature_protection;
  ov->beep_strength = cfg->beep_strength;
  ov->beacon_strength = cfg->beacon_strength;
  ov->beacon_delay = cfg->beacon_delay;
  ov->power_rating = cfg->power_rating;
  ov->safety_arm_edt = cfg->safety_arm_edt;
  ov->led_control = cfg->led_control;
  ov->startup_beep = cfg->startup_beep;
  ov->mcu_class = cfg->mcu_class;
  ov->startup_melody_wait_ms = cfg->startup_melody_wait_ms;
  ov->startup_melody_len = cfg->startup_melody_len <= APP_ESC_MELODY_SIZE
                               ? cfg->startup_melody_len
                               : (uint8_t)APP_ESC_MELODY_SIZE;
  memcpy(ov->startup_melody, cfg->startup_melody, APP_ESC_MELODY_SIZE);
}

void app_esc_override_defaults(app_esc_override *ov) {
  cp_esc_cfg cfg;
  if (!ov)
    return;
  cp_world_esc_cfg_default(&cfg);
  app_esc_override_from_cfg(ov, &cfg);
}

void app_esc_settings_defaults(app_esc_settings *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  app_esc_override_defaults(&out->defaults);
  out->by_drone_count = 0;
}

int app_esc_cfg_clamp(cp_esc_cfg *cfg) {
  int changed = 0;
  if (!cfg)
    return 0;
  cfg->pwm_khz = esc_norm_pwm_u8(cfg->pwm_khz, &changed);
  cfg->startup_power_min = (uint8_t)cfg->startup_power_min; /* 0..255 */
  if (cfg->startup_power_max > 80u) {
    cfg->startup_power_max = 80u;
    changed++;
  }
  if (cfg->commutation_timing < 1u) {
    cfg->commutation_timing = 1u;
    changed++;
  } else if (cfg->commutation_timing > 5u) {
    cfg->commutation_timing = 5u;
    changed++;
  }
  if (cfg->demag_compensation < 1u) {
    cfg->demag_compensation = 1u;
    changed++;
  } else if (cfg->demag_compensation > 3u) {
    cfg->demag_compensation = 3u;
    changed++;
  }
  if (cfg->direction < 1u) {
    cfg->direction = 1u;
    changed++;
  } else if (cfg->direction > 4u) {
    cfg->direction = 4u;
    changed++;
  }
  if (cfg->rpm_power_slope > 13u) {
    cfg->rpm_power_slope = 13u;
    changed++;
  }
  cfg->brake_on_stop = esc_norm_bool_u8(cfg->brake_on_stop, &changed);
  if (cfg->temperature_protection > 7u) {
    cfg->temperature_protection = 7u;
    changed++;
  }
  if (cfg->beacon_delay < 1u) {
    cfg->beacon_delay = 1u;
    changed++;
  } else if (cfg->beacon_delay > 5u) {
    cfg->beacon_delay = 5u;
    changed++;
  }
  if (cfg->power_rating < 1u) {
    cfg->power_rating = 1u;
    changed++;
  } else if (cfg->power_rating > 2u) {
    cfg->power_rating = 2u;
    changed++;
  }
  cfg->safety_arm_edt = esc_norm_bool_u8(cfg->safety_arm_edt, &changed);
  if (cfg->led_control > 63u) {
    cfg->led_control = 63u;
    changed++;
  }
  cfg->startup_beep = esc_norm_bool_u8(cfg->startup_beep, &changed);
  if (cfg->mcu_class > 1u) {
    cfg->mcu_class = 1u;
    changed++;
  }
  if (cfg->startup_melody_len > APP_ESC_MELODY_SIZE) {
    cfg->startup_melody_len = (uint8_t)APP_ESC_MELODY_SIZE;
    changed++;
  }
  if (cfg->startup_melody_len < APP_ESC_MELODY_SIZE) {
    memset(cfg->startup_melody + cfg->startup_melody_len, 0xFF,
           (size_t)(APP_ESC_MELODY_SIZE - cfg->startup_melody_len));
  }
  return changed;
}

static uint32_t esc_clamp_u32_field(app_esc_field f, uint32_t v, int *clamped) {
  uint32_t out = v;
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    if (v != 24u && v != 48u && v != 96u) {
      out = 48u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
  case APP_ESC_FIELD_BRAKING_STRENGTH:
  case APP_ESC_FIELD_BEEP_STRENGTH:
  case APP_ESC_FIELD_BEACON_STRENGTH:
    if (v > 255u) {
      out = 255u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    if (v > 80u) {
      out = 80u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    if (v < 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    } else if (v > 5u) {
      out = 5u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    if (v < 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    } else if (v > 3u) {
      out = 3u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_DIRECTION:
    if (v < 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    } else if (v > 4u) {
      out = 4u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    if (v > 13u) {
      out = 13u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
  case APP_ESC_FIELD_STARTUP_BEEP:
  case APP_ESC_FIELD_MCU_CLASS:
    if (v > 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    if (v > 7u) {
      out = 7u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_BEACON_DELAY:
    if (v < 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    } else if (v > 5u) {
      out = 5u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_POWER_RATING:
    if (v < 1u) {
      out = 1u;
      if (clamped)
        (*clamped)++;
    } else if (v > 2u) {
      out = 2u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_LED_CONTROL:
    if (v > 63u) {
      out = 63u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    if (v > 65535u) {
      out = 65535u;
      if (clamped)
        (*clamped)++;
    }
    break;
  default:
    break;
  }
  return out;
}

static void esc_override_set_scalar_raw(app_esc_override *ov, app_esc_field f, uint32_t v) {
  uint32_t bit = 1u << (unsigned)f;
  ov->mask |= bit;
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    ov->pwm_khz_variant = (uint8_t)v;
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
    ov->startup_power_min = (uint8_t)v;
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    ov->startup_power_max = (uint8_t)v;
    break;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    ov->commutation_timing = (uint8_t)v;
    break;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    ov->demag_compensation = (uint8_t)v;
    break;
  case APP_ESC_FIELD_DIRECTION:
    ov->direction = (uint8_t)v;
    break;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    ov->rpm_power_slope = (uint8_t)v;
    break;
  case APP_ESC_FIELD_BRAKING_STRENGTH:
    ov->braking_strength = (uint8_t)v;
    break;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
    ov->brake_on_stop = (uint8_t)v;
    break;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    ov->temperature_protection = (uint8_t)v;
    break;
  case APP_ESC_FIELD_BEEP_STRENGTH:
    ov->beep_strength = (uint8_t)v;
    break;
  case APP_ESC_FIELD_BEACON_STRENGTH:
    ov->beacon_strength = (uint8_t)v;
    break;
  case APP_ESC_FIELD_BEACON_DELAY:
    ov->beacon_delay = (uint8_t)v;
    break;
  case APP_ESC_FIELD_POWER_RATING:
    ov->power_rating = (uint8_t)v;
    break;
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
    ov->safety_arm_edt = (uint8_t)v;
    break;
  case APP_ESC_FIELD_LED_CONTROL:
    ov->led_control = (uint8_t)v;
    break;
  case APP_ESC_FIELD_STARTUP_BEEP:
    ov->startup_beep = (uint8_t)v;
    break;
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    ov->startup_melody_wait_ms = (uint16_t)v;
    break;
  case APP_ESC_FIELD_MCU_CLASS:
    ov->mcu_class = (uint8_t)v;
    break;
  default:
    break;
  }
}

static uint32_t esc_override_get_scalar_raw(const app_esc_override *ov, app_esc_field f) {
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    return ov->pwm_khz_variant;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
    return ov->startup_power_min;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    return ov->startup_power_max;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    return ov->commutation_timing;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    return ov->demag_compensation;
  case APP_ESC_FIELD_DIRECTION:
    return ov->direction;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    return ov->rpm_power_slope;
  case APP_ESC_FIELD_BRAKING_STRENGTH:
    return ov->braking_strength;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
    return ov->brake_on_stop;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    return ov->temperature_protection;
  case APP_ESC_FIELD_BEEP_STRENGTH:
    return ov->beep_strength;
  case APP_ESC_FIELD_BEACON_STRENGTH:
    return ov->beacon_strength;
  case APP_ESC_FIELD_BEACON_DELAY:
    return ov->beacon_delay;
  case APP_ESC_FIELD_POWER_RATING:
    return ov->power_rating;
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
    return ov->safety_arm_edt;
  case APP_ESC_FIELD_LED_CONTROL:
    return ov->led_control;
  case APP_ESC_FIELD_STARTUP_BEEP:
    return ov->startup_beep;
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    return ov->startup_melody_wait_ms;
  case APP_ESC_FIELD_MCU_CLASS:
    return ov->mcu_class;
  default:
    return 0u;
  }
}

int app_esc_override_clamp(app_esc_override *ov) {
  int changed = 0;
  if (!ov)
    return 0;
  for (unsigned f = 0u; f < APP_ESC_FIELD_COUNT; f++) {
    uint32_t bit = 1u << f;
    if ((ov->mask & bit) == 0u)
      continue;
    if ((app_esc_field)f == APP_ESC_FIELD_STARTUP_MELODY) {
      if (ov->startup_melody_len > APP_ESC_MELODY_SIZE) {
        ov->startup_melody_len = (uint8_t)APP_ESC_MELODY_SIZE;
        changed++;
      }
      if (ov->startup_melody_len < APP_ESC_MELODY_SIZE) {
        memset(ov->startup_melody + ov->startup_melody_len, 0xFF,
               (size_t)(APP_ESC_MELODY_SIZE - ov->startup_melody_len));
      }
      continue;
    }
    uint32_t cur = esc_override_get_scalar_raw(ov, (app_esc_field)f);
    uint32_t norm = esc_clamp_u32_field((app_esc_field)f, cur, &changed);
    if (norm != cur)
      esc_override_set_scalar_raw(ov, (app_esc_field)f, norm);
  }
  return changed;
}

int app_esc_settings_clamp(app_esc_settings *s) {
  int changed = 0;
  app_esc_override base;
  if (!s)
    return 0;
  if (s->by_drone_count < 0) {
    s->by_drone_count = 0;
    changed++;
  }
  if (s->by_drone_count > APP_ESC_MAX_DRONES) {
    s->by_drone_count = APP_ESC_MAX_DRONES;
    changed++;
  }
  app_esc_override_defaults(&base);
  for (unsigned f = 0u; f < APP_ESC_FIELD_COUNT; f++) {
    uint32_t bit = 1u << f;
    if ((s->defaults.mask & bit) != 0u)
      continue;
    if ((app_esc_field)f == APP_ESC_FIELD_STARTUP_MELODY) {
      s->defaults.startup_melody_len = base.startup_melody_len;
      memcpy(s->defaults.startup_melody, base.startup_melody, APP_ESC_MELODY_SIZE);
    } else {
      esc_override_set_scalar_raw(&s->defaults, (app_esc_field)f,
                                  esc_override_get_scalar_raw(&base, (app_esc_field)f));
    }
    s->defaults.mask |= bit;
    changed++;
  }
  changed += app_esc_override_clamp(&s->defaults);
  for (int i = 0; i < s->by_drone_count; i++) {
    s->by_drone[i].drone_id[APP_ESC_DRONE_ID_MAX - 1] = '\0';
    changed += app_esc_override_clamp(&s->by_drone[i].ov);
  }
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++)
    changed += app_esc_override_clamp(&s->by_motor[i]);
  return changed;
}

/* ---------------------- merge / effective / apply ---------------------- */

void app_esc_override_apply(cp_esc_cfg *cfg, const app_esc_override *ov) {
  if (!cfg || !ov)
    return;
  for (unsigned f = 0u; f < APP_ESC_FIELD_COUNT; f++) {
    uint32_t bit = 1u << f;
    if ((ov->mask & bit) == 0u)
      continue;
    if ((app_esc_field)f == APP_ESC_FIELD_STARTUP_MELODY) {
      uint8_t len = ov->startup_melody_len <= APP_ESC_MELODY_SIZE ? ov->startup_melody_len
                                                                  : (uint8_t)APP_ESC_MELODY_SIZE;
      memset(cfg->startup_melody, 0xFF, APP_ESC_MELODY_SIZE);
      if (len > 0u)
        memcpy(cfg->startup_melody, ov->startup_melody, len);
      cfg->startup_melody_len = len;
      continue;
    }
    uint32_t v = esc_override_get_scalar_raw(ov, (app_esc_field)f);
    switch ((app_esc_field)f) {
    case APP_ESC_FIELD_PWM_KHZ:
      cfg->pwm_khz = (uint8_t)v;
      break;
    case APP_ESC_FIELD_STARTUP_POWER_MIN:
      cfg->startup_power_min = (uint8_t)v;
      break;
    case APP_ESC_FIELD_STARTUP_POWER_MAX:
      cfg->startup_power_max = (uint8_t)v;
      break;
    case APP_ESC_FIELD_COMMUTATION_TIMING:
      cfg->commutation_timing = (uint8_t)v;
      break;
    case APP_ESC_FIELD_DEMAG_COMPENSATION:
      cfg->demag_compensation = (uint8_t)v;
      break;
    case APP_ESC_FIELD_DIRECTION:
      cfg->direction = (uint8_t)v;
      break;
    case APP_ESC_FIELD_RPM_POWER_SLOPE:
      cfg->rpm_power_slope = (uint8_t)v;
      break;
    case APP_ESC_FIELD_BRAKING_STRENGTH:
      cfg->braking_strength = (uint8_t)v;
      break;
    case APP_ESC_FIELD_BRAKE_ON_STOP:
      cfg->brake_on_stop = (uint8_t)v;
      break;
    case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
      cfg->temperature_protection = (uint8_t)v;
      break;
    case APP_ESC_FIELD_BEEP_STRENGTH:
      cfg->beep_strength = (uint8_t)v;
      break;
    case APP_ESC_FIELD_BEACON_STRENGTH:
      cfg->beacon_strength = (uint8_t)v;
      break;
    case APP_ESC_FIELD_BEACON_DELAY:
      cfg->beacon_delay = (uint8_t)v;
      break;
    case APP_ESC_FIELD_POWER_RATING:
      cfg->power_rating = (uint8_t)v;
      break;
    case APP_ESC_FIELD_SAFETY_ARM_EDT:
      cfg->safety_arm_edt = (uint8_t)v;
      break;
    case APP_ESC_FIELD_LED_CONTROL:
      cfg->led_control = (uint8_t)v;
      break;
    case APP_ESC_FIELD_STARTUP_BEEP:
      cfg->startup_beep = (uint8_t)v;
      break;
    case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
      cfg->startup_melody_wait_ms = (uint16_t)v;
      break;
    case APP_ESC_FIELD_MCU_CLASS:
      cfg->mcu_class = (uint8_t)v;
      break;
    default:
      break;
    }
  }
}

static int esc_find_drone_override(const app_esc_settings *s, const char *drone_id) {
  int i;
  if (!s || !drone_id || !drone_id[0])
    return -1;
  for (i = 0; i < s->by_drone_count; i++) {
    if (strcmp(s->by_drone[i].drone_id, drone_id) == 0)
      return i;
  }
  return -1;
}

int app_esc_settings_merge_override(const app_esc_settings *s, const char *drone_id, int esc_index,
                                    const app_esc_override *extra, cp_esc_cfg *out) {
  cp_esc_cfg cfg;
  int di;
  if (!s || !out || esc_index < 0 || esc_index >= APP_ESC_MAX_MOTORS)
    return -1;
  cp_world_esc_cfg_default(&cfg);
  app_esc_override_apply(&cfg, &s->defaults);
  di = esc_find_drone_override(s, drone_id);
  if (di >= 0)
    app_esc_override_apply(&cfg, &s->by_drone[di].ov);
  app_esc_override_apply(&cfg, &s->by_motor[esc_index]);
  if (extra)
    app_esc_override_apply(&cfg, extra);
  (void)app_esc_cfg_clamp(&cfg);
  *out = cfg;
  return 0;
}

int app_esc_settings_effective(const app_esc_settings *s, const char *drone_id, int esc_index,
                               cp_esc_cfg *out) {
  return app_esc_settings_merge_override(s, drone_id, esc_index, NULL, out);
}

void app_esc_settings_cfg_to_engine(const cp_esc_cfg *cfg, esc_bluejay_settings *out) {
  esc_bluejay_settings s;
  cp_esc_cfg c;
  uint8_t len;
  if (!out)
    return;
  esc_bluejay_settings_defaults(&s);
  if (cfg) {
    c = *cfg;
    (void)app_esc_cfg_clamp(&c);
    s.pwm_khz_variant = c.pwm_khz;
    s.startup_power_min = c.startup_power_min;
    s.startup_power_max = c.startup_power_max;
    s.commutation_timing = c.commutation_timing;
    s.demag_compensation = c.demag_compensation;
    s.direction = c.direction;
    s.rpm_power_slope = c.rpm_power_slope;
    s.braking_strength = c.braking_strength;
    s.brake_on_stop = c.brake_on_stop;
    s.temperature_protection = c.temperature_protection;
    s.beep_strength = c.beep_strength;
    s.beacon_strength = c.beacon_strength;
    s.beacon_delay = c.beacon_delay;
    s.power_rating = c.power_rating;
    s.safety_arm_edt = c.safety_arm_edt;
    s.led_control = c.led_control;
    s.startup_beep = c.startup_beep;
    s.startup_melody_wait_ms = c.startup_melody_wait_ms;
    memset(s.startup_melody, 0xFF, sizeof(s.startup_melody));
    len = c.startup_melody_len <= APP_ESC_MELODY_SIZE ? c.startup_melody_len
                                                      : (uint8_t)APP_ESC_MELODY_SIZE;
    if (len > 0u)
      memcpy(s.startup_melody, c.startup_melody, len);
  }
  *out = s;
}

void app_esc_settings_engine_to_cfg(const esc_bluejay_settings *in, cp_esc_cfg *out) {
  cp_esc_cfg c;
  int len = (int)APP_ESC_MELODY_SIZE;
  if (!out)
    return;
  cp_world_esc_cfg_default(&c);
  if (in) {
    c.pwm_khz = in->pwm_khz_variant;
    c.startup_power_min = in->startup_power_min;
    c.startup_power_max = in->startup_power_max;
    c.commutation_timing = in->commutation_timing;
    c.demag_compensation = in->demag_compensation;
    c.direction = in->direction;
    c.rpm_power_slope = in->rpm_power_slope;
    c.braking_strength = in->braking_strength;
    c.brake_on_stop = in->brake_on_stop;
    c.temperature_protection = in->temperature_protection;
    c.beep_strength = in->beep_strength;
    c.beacon_strength = in->beacon_strength;
    c.beacon_delay = in->beacon_delay;
    c.power_rating = in->power_rating;
    c.safety_arm_edt = in->safety_arm_edt;
    c.led_control = in->led_control;
    c.startup_beep = in->startup_beep;
    c.mcu_class = 0u;
    c.startup_melody_wait_ms = in->startup_melody_wait_ms;
    memcpy(c.startup_melody, in->startup_melody, APP_ESC_MELODY_SIZE);
    for (int i = 0; i < (int)APP_ESC_MELODY_SIZE; i++) {
      if (in->startup_melody[i] == 0xFFu) {
        len = i;
        break;
      }
    }
    c.startup_melody_len = (uint8_t)len;
  }
  (void)app_esc_cfg_clamp(&c);
  *out = c;
}

int app_esc_settings_apply_to_world(const app_esc_settings *s, cp_world *w, const char *drone_id) {
  int applied = 0;
  if (!s || !w)
    return -1;
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
    cp_esc_cfg cfg;
    if (app_esc_settings_effective(s, drone_id, i, &cfg) != 0)
      return -1;
    if (cp_world_set_esc_cfg(w, i, &cfg) != 0) {
      if (applied == 0)
        return -1;
      break;
    }
    applied++;
  }
  return applied > 0 ? 0 : -1;
}

int app_esc_settings_apply_to_engine(const app_esc_settings *s, esc_4way_engine *e,
                                     const char *drone_id) {
  if (!s || !e)
    return -1;
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
    cp_esc_cfg cfg;
    esc_bluejay_settings es;
    uint16_t sig;
    if (app_esc_settings_effective(s, drone_id, i, &cfg) != 0)
      return -1;
    sig = cfg.mcu_class == 1u ? (uint16_t)ESC_4WAY_SIGNATURE_EFM8BB1
                              : (uint16_t)ESC_4WAY_SIGNATURE_EFM8BB2;
    if (esc_engine_set_signature(e, (uint8_t)i, sig) != 1)
      return -1;
    app_esc_settings_cfg_to_engine(&cfg, &es);
    if (esc_engine_set_settings(e, (uint8_t)i, &es) != 1)
      return -1;
  }
  return 0;
}

/* ------------------------------ JSON build ------------------------------ */

typedef struct {
  char *buf;
  size_t cap;
  size_t pos;
  int err;
} esc_sb;

static void sb_init(esc_sb *sb, char *buf, size_t cap) {
  sb->buf = buf;
  sb->cap = cap;
  sb->pos = 0u;
  sb->err = 0;
  if (buf && cap > 0u)
    buf[0] = '\0';
}

static void sb_puts(esc_sb *sb, const char *s) {
  size_t n;
  if (!sb || sb->err || !sb->buf)
    return;
  if (!s)
    return;
  n = strlen(s);
  if (sb->pos + n + 1u > sb->cap) {
    sb->err = 1;
    return;
  }
  memcpy(sb->buf + sb->pos, s, n);
  sb->pos += n;
  sb->buf[sb->pos] = '\0';
}

static void sb_printf(esc_sb *sb, const char *fmt, ...) {
  va_list ap;
  int n;
  size_t rem;
  if (!sb || sb->err || !sb->buf)
    return;
  if (sb->pos >= sb->cap) {
    sb->err = 1;
    return;
  }
  rem = sb->cap - sb->pos;
  va_start(ap, fmt);
  n = vsnprintf(sb->buf + sb->pos, rem, fmt, ap);
  va_end(ap);
  if (n < 0 || (size_t)n >= rem) {
    sb->err = 1;
    return;
  }
  sb->pos += (size_t)n;
}

static void sb_put_escaped(esc_sb *sb, const char *s) {
  sb_puts(sb, "\"");
  if (s) {
    for (; *s; s++) {
      unsigned char c = (unsigned char)*s;
      if (c == '"' || c == '\\') {
        char esc[3] = {'\\', (char)c, '\0'};
        sb_puts(sb, esc);
      } else if (c < 0x20u) {
        sb_printf(sb, "\\u%04x", (unsigned)c);
      } else {
        char one[2] = {(char)c, '\0'};
        sb_puts(sb, one);
      }
    }
  }
  sb_puts(sb, "\"");
}

static void esc_write_field(esc_sb *sb, const app_esc_override *ov, app_esc_field f) {
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    sb_printf(sb, "\"pwm_khz_variant\": %u", (unsigned)ov->pwm_khz_variant);
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
    sb_printf(sb, "\"startup_power_min\": %u", (unsigned)ov->startup_power_min);
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    sb_printf(sb, "\"startup_power_max\": %u", (unsigned)ov->startup_power_max);
    break;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    sb_printf(sb, "\"commutation_timing\": %u", (unsigned)ov->commutation_timing);
    break;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    sb_printf(sb, "\"demag_compensation\": %u", (unsigned)ov->demag_compensation);
    break;
  case APP_ESC_FIELD_DIRECTION:
    sb_printf(sb, "\"direction\": %u", (unsigned)ov->direction);
    break;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    sb_printf(sb, "\"rpm_power_slope\": %u", (unsigned)ov->rpm_power_slope);
    break;
  case APP_ESC_FIELD_BRAKING_STRENGTH:
    sb_printf(sb, "\"braking_strength\": %u", (unsigned)ov->braking_strength);
    break;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
    sb_printf(sb, "\"brake_on_stop\": %u", (unsigned)ov->brake_on_stop);
    break;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    sb_printf(sb, "\"temperature_protection\": %u", (unsigned)ov->temperature_protection);
    break;
  case APP_ESC_FIELD_BEEP_STRENGTH:
    sb_printf(sb, "\"beep_strength\": %u", (unsigned)ov->beep_strength);
    break;
  case APP_ESC_FIELD_BEACON_STRENGTH:
    sb_printf(sb, "\"beacon_strength\": %u", (unsigned)ov->beacon_strength);
    break;
  case APP_ESC_FIELD_BEACON_DELAY:
    sb_printf(sb, "\"beacon_delay\": %u", (unsigned)ov->beacon_delay);
    break;
  case APP_ESC_FIELD_POWER_RATING:
    sb_printf(sb, "\"power_rating\": %u", (unsigned)ov->power_rating);
    break;
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
    sb_printf(sb, "\"safety_arm_edt\": %u", (unsigned)ov->safety_arm_edt);
    break;
  case APP_ESC_FIELD_LED_CONTROL:
    sb_printf(sb, "\"led_control\": %u", (unsigned)ov->led_control);
    break;
  case APP_ESC_FIELD_STARTUP_BEEP:
    sb_printf(sb, "\"startup_beep\": %u", (unsigned)ov->startup_beep);
    break;
  case APP_ESC_FIELD_STARTUP_MELODY: {
    uint8_t len = ov->startup_melody_len <= APP_ESC_MELODY_SIZE ? ov->startup_melody_len
                                                                : (uint8_t)APP_ESC_MELODY_SIZE;
    sb_puts(sb, "\"startup_melody\": [");
    for (unsigned i = 0u; i < (unsigned)len; i++)
      sb_printf(sb, "%s%u", i > 0u ? ", " : "", (unsigned)ov->startup_melody[i]);
    sb_puts(sb, "]");
    break;
  }
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    sb_printf(sb, "\"startup_melody_wait_ms\": %u", (unsigned)ov->startup_melody_wait_ms);
    break;
  case APP_ESC_FIELD_MCU_CLASS:
    sb_printf(sb, "\"mcu_class\": %u", (unsigned)ov->mcu_class);
    break;
  default:
    break;
  }
}

static void esc_write_override(esc_sb *sb, const app_esc_override *ov, int full,
                               const char *field_indent, const char *close_indent) {
  int first = 1;
  sb_puts(sb, "{");
  for (unsigned f = 0u; f < APP_ESC_FIELD_COUNT; f++) {
    if (!full && (ov->mask & (1u << f)) == 0u)
      continue;
    sb_puts(sb, first ? "\n" : ",\n");
    sb_puts(sb, field_indent);
    esc_write_field(sb, ov, (app_esc_field)f);
    first = 0;
  }
  if (!first) {
    sb_puts(sb, "\n");
    sb_puts(sb, close_indent);
  }
  sb_puts(sb, "}");
}

int app_esc_settings_build_json(const app_esc_settings *s, char *buf, size_t cap, size_t *out_len) {
  app_esc_settings tmp;
  esc_sb sb;
  int any_motor = 0;
  if (!s || !buf || cap == 0u)
    return -1;
  memset(&tmp, 0, sizeof(tmp));
  tmp = *s;
  (void)app_esc_settings_clamp(&tmp);
  sb_init(&sb, buf, cap);
  sb_puts(&sb, "{\n");
  sb_puts(&sb, "  \"$schema\": \"urn:fuckpv:schema:settings_esc:v1\",\n");
  sb_puts(&sb, "  \"format_version\": 1,\n");
  sb_puts(&sb, "  \"firmware\": \"bluejay\",\n");
  sb_puts(&sb, "  \"fw_revision\": \"0.21\",\n");
  sb_puts(&sb, "  \"layout_revision\": 208,\n");
  sb_puts(&sb, "  \"defaults\": ");
  esc_write_override(&sb, &tmp.defaults, 1, "    ", "  ");
  if (tmp.by_drone_count > 0) {
    sb_puts(&sb, ",\n  \"by_drone\": {\n");
    for (int i = 0; i < tmp.by_drone_count; i++) {
      if (i > 0)
        sb_puts(&sb, ",\n");
      sb_puts(&sb, "    ");
      sb_put_escaped(&sb, tmp.by_drone[i].drone_id);
      sb_puts(&sb, ": ");
      esc_write_override(&sb, &tmp.by_drone[i].ov, 0, "      ", "    ");
    }
    sb_puts(&sb, "\n  }");
  }
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
    if (tmp.by_motor[i].mask != 0u)
      any_motor = 1;
  }
  if (any_motor) {
    sb_puts(&sb, ",\n  \"by_motor\": [\n");
    for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
      if (i > 0)
        sb_puts(&sb, ",\n");
      sb_puts(&sb, "    ");
      esc_write_override(&sb, &tmp.by_motor[i], 0, "      ", "    ");
    }
    sb_puts(&sb, "\n  ]");
  }
  sb_puts(&sb, "\n}\n");
  if (sb.err)
    return -1;
  if (out_len)
    *out_len = sb.pos;
  return 0;
}

/* ------------------------------ JSON parse ------------------------------ */

typedef struct {
  const char *p;
  const char *end;
} esc_jp;

static void jp_ws(esc_jp *j) {
  while (j->p < j->end && (*j->p == ' ' || *j->p == '\t' || *j->p == '\r' || *j->p == '\n'))
    j->p++;
}

static int jp_hex4(esc_jp *j, unsigned *out) {
  unsigned v = 0u;
  for (int i = 0; i < 4; i++) {
    char c;
    if (j->p >= j->end)
      return -1;
    c = *j->p++;
    v <<= 4;
    if (c >= '0' && c <= '9')
      v |= (unsigned)(c - '0');
    else if (c >= 'a' && c <= 'f')
      v |= (unsigned)(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F')
      v |= (unsigned)(c - 'A' + 10);
    else
      return -1;
  }
  if (out)
    *out = v;
  return 0;
}

static int jp_skip_string(esc_jp *j) {
  if (j->p >= j->end || *j->p != '"')
    return -1;
  j->p++;
  while (j->p < j->end) {
    unsigned char c = (unsigned char)*j->p++;
    if (c == '"')
      return 0;
    if (c < 0x20u)
      return -1;
    if (c == '\\') {
      char e;
      if (j->p >= j->end)
        return -1;
      e = *j->p++;
      if (e == '"' || e == '\\' || e == '/' || e == 'b' || e == 'f' || e == 'n' || e == 'r' ||
          e == 't') {
        /* ok */
      } else if (e == 'u') {
        if (jp_hex4(j, NULL) != 0)
          return -1;
      } else {
        return -1;
      }
    }
  }
  return -1;
}

/* Читает строку JSON (с escapes) в out; total — полная длина в байтах. */
static int jp_read_string(esc_jp *j, char *out, size_t cap, size_t *total) {
  size_t n = 0u;
  if (!j || j->p >= j->end || *j->p != '"')
    return -1;
  if (out && cap > 0u)
    out[0] = '\0';
  j->p++;
  while (j->p < j->end) {
    unsigned char c = (unsigned char)*j->p++;
    if (c == '"') {
      if (out && cap > 0u)
        out[n < cap ? n : cap - 1u] = '\0';
      if (total)
        *total = n;
      return 0;
    }
    if (c < 0x20u)
      return -1;
    if (c == '\\') {
      char e;
      unsigned cp = 0u;
      char buf[4];
      size_t blen = 1u;
      if (j->p >= j->end)
        return -1;
      e = *j->p++;
      switch (e) {
      case '"':
        buf[0] = '"';
        break;
      case '\\':
        buf[0] = '\\';
        break;
      case '/':
        buf[0] = '/';
        break;
      case 'b':
        buf[0] = '\b';
        break;
      case 'f':
        buf[0] = '\f';
        break;
      case 'n':
        buf[0] = '\n';
        break;
      case 'r':
        buf[0] = '\r';
        break;
      case 't':
        buf[0] = '\t';
        break;
      case 'u':
        if (jp_hex4(j, &cp) != 0)
          return -1;
        if (cp <= 0x7Fu) {
          buf[0] = (char)cp;
        } else if (cp <= 0x7FFu) {
          buf[0] = (char)(0xC0u | (cp >> 6));
          buf[1] = (char)(0x80u | (cp & 0x3Fu));
          blen = 2u;
        } else {
          buf[0] = (char)(0xE0u | (cp >> 12));
          buf[1] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
          buf[2] = (char)(0x80u | (cp & 0x3Fu));
          blen = 3u;
        }
        break;
      default:
        return -1;
      }
      for (size_t k = 0u; k < blen; k++) {
        if (out && n + 1u < cap)
          out[n] = buf[k];
        n++;
      }
    } else {
      if (out && n + 1u < cap)
        out[n] = (char)c;
      n++;
    }
  }
  return -1;
}

static int jp_scan_number(esc_jp *j, int *is_int, long long *val) {
  int neg = 0;
  int integer = 1;
  long long acc = 0;
  int ovf = 0;
  int digits = 0;
  if (j->p < j->end && *j->p == '-') {
    neg = 1;
    j->p++;
  }
  while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
    int d = (int)(*j->p - '0');
    if (acc > (922337203685477580LL - d) / 10) {
      ovf = 1;
    } else if (!ovf) {
      acc = acc * 10 + (long long)d;
    }
    digits++;
    j->p++;
  }
  if (digits == 0)
    return -1;
  if (j->p < j->end && *j->p == '.') {
    integer = 0;
    j->p++;
    digits = 0;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
      digits++;
      j->p++;
    }
    if (digits == 0)
      return -1;
  }
  if (j->p < j->end && (*j->p == 'e' || *j->p == 'E')) {
    integer = 0;
    j->p++;
    if (j->p < j->end && (*j->p == '+' || *j->p == '-'))
      j->p++;
    digits = 0;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
      digits++;
      j->p++;
    }
    if (digits == 0)
      return -1;
  }
  if (is_int)
    *is_int = integer;
  if (val) {
    if (ovf)
      *val = neg ? -1000000000000LL : 1000000000000LL;
    else
      *val = neg ? -acc : acc;
  }
  return 0;
}

static int jp_skip_value(esc_jp *j, int depth) {
  if (depth > 32)
    return -1;
  jp_ws(j);
  if (j->p >= j->end)
    return -1;
  switch (*j->p) {
  case '"':
    return jp_skip_string(j);
  case '{':
    j->p++;
    jp_ws(j);
    if (j->p < j->end && *j->p == '}') {
      j->p++;
      return 0;
    }
    for (;;) {
      jp_ws(j);
      if (jp_skip_string(j) != 0)
        return -1;
      jp_ws(j);
      if (j->p >= j->end || *j->p != ':')
        return -1;
      j->p++;
      if (jp_skip_value(j, depth + 1) != 0)
        return -1;
      jp_ws(j);
      if (j->p >= j->end)
        return -1;
      if (*j->p == ',') {
        j->p++;
        continue;
      }
      if (*j->p == '}') {
        j->p++;
        return 0;
      }
      return -1;
    }
  case '[':
    j->p++;
    jp_ws(j);
    if (j->p < j->end && *j->p == ']') {
      j->p++;
      return 0;
    }
    for (;;) {
      if (jp_skip_value(j, depth + 1) != 0)
        return -1;
      jp_ws(j);
      if (j->p >= j->end)
        return -1;
      if (*j->p == ',') {
        j->p++;
        continue;
      }
      if (*j->p == ']') {
        j->p++;
        return 0;
      }
      return -1;
    }
  case 't':
    if ((size_t)(j->end - j->p) >= 4u && memcmp(j->p, "true", 4u) == 0) {
      j->p += 4;
      return 0;
    }
    return -1;
  case 'f':
    if ((size_t)(j->end - j->p) >= 5u && memcmp(j->p, "false", 5u) == 0) {
      j->p += 5;
      return 0;
    }
    return -1;
  case 'n':
    if ((size_t)(j->end - j->p) >= 4u && memcmp(j->p, "null", 4u) == 0) {
      j->p += 4;
      return 0;
    }
    return -1;
  default:
    if (*j->p == '-' || (*j->p >= '0' && *j->p <= '9'))
      return jp_scan_number(j, NULL, NULL);
    return -1;
  }
}

static int jp_read_int_field(esc_jp *j, long long *out, char *err, size_t err_cap) {
  int is_int = 0;
  long long v = 0;
  jp_ws(j);
  if (j->p >= j->end) {
    esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
    return -1;
  }
  if (!(*j->p == '-' || (*j->p >= '0' && *j->p <= '9'))) {
    esc_err(err, err_cap, "settings_esc: invalid field type (expected integer)");
    return -1;
  }
  if (jp_scan_number(j, &is_int, &v) != 0) {
    esc_err(err, err_cap, "settings_esc: invalid number");
    return -1;
  }
  if (!is_int) {
    esc_err(err, err_cap, "settings_esc: invalid field type (expected integer)");
    return -1;
  }
  *out = v;
  return 0;
}

static int jp_read_expected_string(esc_jp *j, const char *expected, char *err, size_t err_cap) {
  char tmp[64];
  size_t n = 0u;
  jp_ws(j);
  if (j->p >= j->end || *j->p != '"') {
    esc_err(err, err_cap, "settings_esc: invalid field type (expected string)");
    return -1;
  }
  if (jp_read_string(j, tmp, sizeof(tmp), &n) != 0) {
    esc_err(err, err_cap, "settings_esc: malformed JSON string");
    return -1;
  }
  if (n >= sizeof(tmp) || strcmp(tmp, expected) != 0) {
    esc_err(err, err_cap, "settings_esc: unsupported format/version value");
    return -1;
  }
  return 0;
}

static void esc_set_parsed_scalar(app_esc_override *ov, app_esc_field f, long long v,
                                  int *clamped) {
  uint8_t out8;
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    if (v == 24 || v == 48 || v == 96) {
      out8 = (uint8_t)v;
    } else {
      out8 = 48u;
      if (clamped)
        (*clamped)++;
    }
    break;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
  case APP_ESC_FIELD_STARTUP_BEEP:
  case APP_ESC_FIELD_MCU_CLASS:
    out8 = esc_norm_bool_ll(v, clamped);
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
  case APP_ESC_FIELD_BRAKING_STRENGTH:
  case APP_ESC_FIELD_BEEP_STRENGTH:
  case APP_ESC_FIELD_BEACON_STRENGTH:
    out8 = esc_clamp_u8_ll(v, 0, 255, clamped);
    break;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    out8 = esc_clamp_u8_ll(v, 0, 80, clamped);
    break;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    out8 = esc_clamp_u8_ll(v, 1, 5, clamped);
    break;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    out8 = esc_clamp_u8_ll(v, 1, 3, clamped);
    break;
  case APP_ESC_FIELD_DIRECTION:
    out8 = esc_clamp_u8_ll(v, 1, 4, clamped);
    break;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    out8 = esc_clamp_u8_ll(v, 0, 13, clamped);
    break;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    out8 = esc_clamp_u8_ll(v, 0, 7, clamped);
    break;
  case APP_ESC_FIELD_BEACON_DELAY:
    out8 = esc_clamp_u8_ll(v, 1, 5, clamped);
    break;
  case APP_ESC_FIELD_POWER_RATING:
    out8 = esc_clamp_u8_ll(v, 1, 2, clamped);
    break;
  case APP_ESC_FIELD_LED_CONTROL:
    out8 = esc_clamp_u8_ll(v, 0, 63, clamped);
    break;
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    esc_override_set_scalar_raw(ov, f, esc_clamp_u16_ll(v, clamped));
    return;
  default:
    return;
  }
  esc_override_set_scalar_raw(ov, f, out8);
}

static int parse_melody_array(esc_jp *j, app_esc_override *ov, int *clamped, char *err,
                              size_t err_cap) {
  int len = 0;
  jp_ws(j);
  if (j->p >= j->end || *j->p != '[') {
    esc_err(err, err_cap, "settings_esc: startup_melody must be an array");
    return -1;
  }
  j->p++;
  memset(ov->startup_melody, 0xFF, sizeof(ov->startup_melody));
  jp_ws(j);
  if (j->p < j->end && *j->p == ']') {
    j->p++;
    ov->startup_melody_len = 0u;
    ov->mask |= 1u << (unsigned)APP_ESC_FIELD_STARTUP_MELODY;
    return 0;
  }
  for (;;) {
    long long v = 0;
    int cl = 0;
    if (jp_read_int_field(j, &v, err, err_cap) != 0)
      return -1;
    if (len >= (int)APP_ESC_MELODY_SIZE) {
      esc_err(err, err_cap, "settings_esc: startup_melody too long (max 128)");
      return -1;
    }
    ov->startup_melody[len++] = esc_clamp_u8_ll(v, 0, 255, &cl);
    if (cl && clamped)
      (*clamped)++;
    jp_ws(j);
    if (j->p >= j->end) {
      esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
      return -1;
    }
    if (*j->p == ',') {
      j->p++;
      continue;
    }
    if (*j->p == ']') {
      j->p++;
      break;
    }
    esc_err(err, err_cap, "settings_esc: invalid startup_melody array");
    return -1;
  }
  ov->startup_melody_len = (uint8_t)len;
  ov->mask |= 1u << (unsigned)APP_ESC_FIELD_STARTUP_MELODY;
  return 0;
}

static int parse_override_obj(esc_jp *j, app_esc_override *ov, int preserve, int *unknown,
                              int *clamped, char *err, size_t err_cap) {
  if (!preserve)
    app_esc_override_clear(ov);
  jp_ws(j);
  if (j->p >= j->end || *j->p != '{') {
    esc_err(err, err_cap, "settings_esc: expected object");
    return -1;
  }
  j->p++;
  jp_ws(j);
  if (j->p < j->end && *j->p == '}') {
    j->p++;
    return 0;
  }
  for (;;) {
    char key[64];
    size_t klen = 0u;
    const char *kp;
    app_esc_field field = (app_esc_field)-1;
    int is_melody = 0;
    jp_ws(j);
    if (jp_read_string(j, key, sizeof(key), &klen) != 0) {
      esc_err(err, err_cap, "settings_esc: malformed JSON key");
      return -1;
    }
    kp = klen < sizeof(key) ? key : "";
    jp_ws(j);
    if (j->p >= j->end || *j->p != ':') {
      esc_err(err, err_cap, "settings_esc: expected ':'");
      return -1;
    }
    j->p++;
    jp_ws(j);
    if (strcmp(kp, "pwm_khz_variant") == 0 || strcmp(kp, "pwm_khz") == 0)
      field = APP_ESC_FIELD_PWM_KHZ;
    else if (strcmp(kp, "startup_power_min") == 0)
      field = APP_ESC_FIELD_STARTUP_POWER_MIN;
    else if (strcmp(kp, "startup_power_max") == 0)
      field = APP_ESC_FIELD_STARTUP_POWER_MAX;
    else if (strcmp(kp, "commutation_timing") == 0)
      field = APP_ESC_FIELD_COMMUTATION_TIMING;
    else if (strcmp(kp, "demag_compensation") == 0)
      field = APP_ESC_FIELD_DEMAG_COMPENSATION;
    else if (strcmp(kp, "direction") == 0)
      field = APP_ESC_FIELD_DIRECTION;
    else if (strcmp(kp, "rpm_power_slope") == 0)
      field = APP_ESC_FIELD_RPM_POWER_SLOPE;
    else if (strcmp(kp, "braking_strength") == 0)
      field = APP_ESC_FIELD_BRAKING_STRENGTH;
    else if (strcmp(kp, "brake_on_stop") == 0)
      field = APP_ESC_FIELD_BRAKE_ON_STOP;
    else if (strcmp(kp, "temperature_protection") == 0)
      field = APP_ESC_FIELD_TEMPERATURE_PROTECTION;
    else if (strcmp(kp, "beep_strength") == 0)
      field = APP_ESC_FIELD_BEEP_STRENGTH;
    else if (strcmp(kp, "beacon_strength") == 0)
      field = APP_ESC_FIELD_BEACON_STRENGTH;
    else if (strcmp(kp, "beacon_delay") == 0)
      field = APP_ESC_FIELD_BEACON_DELAY;
    else if (strcmp(kp, "power_rating") == 0)
      field = APP_ESC_FIELD_POWER_RATING;
    else if (strcmp(kp, "safety_arm_edt") == 0)
      field = APP_ESC_FIELD_SAFETY_ARM_EDT;
    else if (strcmp(kp, "led_control") == 0)
      field = APP_ESC_FIELD_LED_CONTROL;
    else if (strcmp(kp, "startup_beep") == 0)
      field = APP_ESC_FIELD_STARTUP_BEEP;
    else if (strcmp(kp, "startup_melody") == 0) {
      field = APP_ESC_FIELD_STARTUP_MELODY;
      is_melody = 1;
    } else if (strcmp(kp, "startup_melody_wait_ms") == 0)
      field = APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS;
    else if (strcmp(kp, "mcu_class") == 0)
      field = APP_ESC_FIELD_MCU_CLASS;

    if ((int)field < 0) {
      if (jp_skip_value(j, 0) != 0) {
        esc_err(err, err_cap, "settings_esc: malformed JSON value");
        return -1;
      }
      if (unknown)
        (*unknown)++;
    } else if (is_melody) {
      if (parse_melody_array(j, ov, clamped, err, err_cap) != 0)
        return -1;
    } else {
      long long v = 0;
      if (jp_read_int_field(j, &v, err, err_cap) != 0)
        return -1;
      esc_set_parsed_scalar(ov, field, v, clamped);
    }
    jp_ws(j);
    if (j->p >= j->end) {
      esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
      return -1;
    }
    if (*j->p == ',') {
      j->p++;
      continue;
    }
    if (*j->p == '}') {
      j->p++;
      return 0;
    }
    esc_err(err, err_cap, "settings_esc: expected ',' or '}'");
    return -1;
  }
}

static int parse_drone_map(esc_jp *j, app_esc_settings *s, int *unknown, int *clamped, char *err,
                           size_t err_cap) {
  jp_ws(j);
  if (j->p >= j->end || *j->p != '{') {
    esc_err(err, err_cap, "settings_esc: by_drone must be an object");
    return -1;
  }
  j->p++;
  jp_ws(j);
  if (j->p < j->end && *j->p == '}') {
    j->p++;
    return 0;
  }
  for (;;) {
    char id[APP_ESC_DRONE_ID_MAX];
    size_t idlen = 0u;
    app_esc_drone_override *e;
    jp_ws(j);
    if (jp_read_string(j, id, sizeof(id), &idlen) != 0) {
      esc_err(err, err_cap, "settings_esc: invalid by_drone key");
      return -1;
    }
    if (idlen == 0u || idlen >= sizeof(id)) {
      esc_err(err, err_cap, "settings_esc: invalid drone id");
      return -1;
    }
    if (esc_find_drone_override(s, id) >= 0) {
      esc_err(err, err_cap, "settings_esc: duplicate drone id");
      return -1;
    }
    if (s->by_drone_count >= APP_ESC_MAX_DRONES) {
      esc_err(err, err_cap, "settings_esc: too many by_drone entries");
      return -1;
    }
    jp_ws(j);
    if (j->p >= j->end || *j->p != ':') {
      esc_err(err, err_cap, "settings_esc: expected ':'");
      return -1;
    }
    j->p++;
    jp_ws(j);
    if (j->p >= j->end || *j->p != '{') {
      esc_err(err, err_cap, "settings_esc: by_drone entry must be an object");
      return -1;
    }
    e = &s->by_drone[s->by_drone_count];
    memset(e, 0, sizeof(*e));
    esc_copy(e->drone_id, sizeof(e->drone_id), id);
    if (parse_override_obj(j, &e->ov, 0, unknown, clamped, err, err_cap) != 0)
      return -1;
    s->by_drone_count++;
    jp_ws(j);
    if (j->p >= j->end) {
      esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
      return -1;
    }
    if (*j->p == ',') {
      j->p++;
      continue;
    }
    if (*j->p == '}') {
      j->p++;
      return 0;
    }
    esc_err(err, err_cap, "settings_esc: expected ',' or '}'");
    return -1;
  }
}

static int parse_motor_array(esc_jp *j, app_esc_settings *s, int *unknown, int *clamped, char *err,
                             size_t err_cap) {
  int idx = 0;
  jp_ws(j);
  if (j->p >= j->end || *j->p != '[') {
    esc_err(err, err_cap, "settings_esc: by_motor must be an array");
    return -1;
  }
  j->p++;
  jp_ws(j);
  if (j->p < j->end && *j->p == ']') {
    j->p++;
    return 0;
  }
  for (;;) {
    jp_ws(j);
    if (idx >= APP_ESC_MAX_MOTORS) {
      esc_err(err, err_cap, "settings_esc: too many by_motor entries (max 4)");
      return -1;
    }
    if (j->p >= j->end || *j->p != '{') {
      esc_err(err, err_cap, "settings_esc: by_motor entry must be an object");
      return -1;
    }
    memset(&s->by_motor[idx], 0, sizeof(s->by_motor[idx]));
    if (parse_override_obj(j, &s->by_motor[idx], 0, unknown, clamped, err, err_cap) != 0)
      return -1;
    idx++;
    jp_ws(j);
    if (j->p >= j->end) {
      esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
      return -1;
    }
    if (*j->p == ',') {
      j->p++;
      continue;
    }
    if (*j->p == ']') {
      j->p++;
      return 0;
    }
    esc_err(err, err_cap, "settings_esc: expected ',' or ']'");
    return -1;
  }
}

int app_esc_settings_parse_json(const char *json, app_esc_settings *out, char *warn,
                                size_t warn_cap, char *err, size_t err_cap) {
  esc_jp j;
  app_esc_settings tmp;
  int unknown = 0;
  int clamped = 0;
  int seen_format = 0;
  int seen_defaults = 0;
  if (err && err_cap > 0u)
    err[0] = '\0';
  if (warn && warn_cap > 0u)
    warn[0] = '\0';
  if (!json || !out) {
    esc_err(err, err_cap, "settings_esc: null argument");
    return -1;
  }
  memset(&tmp, 0, sizeof(tmp));
  app_esc_settings_defaults(&tmp);
  j.p = json;
  j.end = json + strlen(json);
  jp_ws(&j);
  if (j.p >= j.end || *j.p != '{') {
    esc_err(err, err_cap, "settings_esc: malformed JSON (root must be object)");
    return -1;
  }
  j.p++;
  jp_ws(&j);
  if (j.p < j.end && *j.p == '}') {
    j.p++;
  } else {
    for (;;) {
      char key[64];
      size_t klen = 0u;
      const char *kp;
      jp_ws(&j);
      if (jp_read_string(&j, key, sizeof(key), &klen) != 0) {
        esc_err(err, err_cap, "settings_esc: malformed JSON key");
        return -1;
      }
      kp = klen < sizeof(key) ? key : "";
      jp_ws(&j);
      if (j.p >= j.end || *j.p != ':') {
        esc_err(err, err_cap, "settings_esc: expected ':'");
        return -1;
      }
      j.p++;
      jp_ws(&j);
      if (strcmp(kp, "$schema") == 0) {
        if (jp_read_expected_string(&j, APP_ESC_SCHEMA, err, err_cap) != 0)
          return -1;
      } else if (strcmp(kp, "format_version") == 0) {
        long long v = 0;
        if (jp_read_int_field(&j, &v, err, err_cap) != 0)
          return -1;
        if (v != APP_ESC_FORMAT_VERSION) {
          esc_err(err, err_cap, "settings_esc: unsupported format_version");
          return -1;
        }
        seen_format = 1;
      } else if (strcmp(kp, "firmware") == 0) {
        if (jp_read_expected_string(&j, APP_ESC_FIRMWARE, err, err_cap) != 0)
          return -1;
      } else if (strcmp(kp, "fw_revision") == 0) {
        if (jp_read_expected_string(&j, APP_ESC_FW_REVISION, err, err_cap) != 0)
          return -1;
      } else if (strcmp(kp, "layout_revision") == 0) {
        long long v = 0;
        if (jp_read_int_field(&j, &v, err, err_cap) != 0)
          return -1;
        if (v != APP_ESC_LAYOUT_REVISION) {
          esc_err(err, err_cap, "settings_esc: unsupported layout_revision");
          return -1;
        }
      } else if (strcmp(kp, "defaults") == 0) {
        if (parse_override_obj(&j, &tmp.defaults, 1, &unknown, &clamped, err, err_cap) != 0)
          return -1;
        seen_defaults = 1;
      } else if (strcmp(kp, "by_drone") == 0) {
        if (parse_drone_map(&j, &tmp, &unknown, &clamped, err, err_cap) != 0)
          return -1;
      } else if (strcmp(kp, "by_motor") == 0) {
        if (parse_motor_array(&j, &tmp, &unknown, &clamped, err, err_cap) != 0)
          return -1;
      } else {
        if (jp_skip_value(&j, 0) != 0) {
          esc_err(err, err_cap, "settings_esc: malformed JSON value");
          return -1;
        }
        unknown++;
      }
      jp_ws(&j);
      if (j.p >= j.end) {
        esc_err(err, err_cap, "settings_esc: unexpected end of JSON");
        return -1;
      }
      if (*j.p == ',') {
        j.p++;
        continue;
      }
      if (*j.p == '}') {
        j.p++;
        break;
      }
      esc_err(err, err_cap, "settings_esc: expected ',' or '}'");
      return -1;
    }
  }
  jp_ws(&j);
  if (j.p != j.end) {
    esc_err(err, err_cap, "settings_esc: trailing garbage after JSON");
    return -1;
  }
  if (!seen_format) {
    esc_err(err, err_cap, "settings_esc: missing format_version");
    return -1;
  }
  if (!seen_defaults) {
    esc_err(err, err_cap, "settings_esc: missing defaults");
    return -1;
  }
  (void)app_esc_settings_clamp(&tmp);
  *out = tmp;
  if (warn && warn_cap > 0u && (unknown > 0 || clamped > 0)) {
    snprintf(warn, warn_cap, "settings_esc.json: warnings: unknown_keys=%d clamped_fields=%d",
             unknown, clamped);
  }
  return 0;
}

/* ------------------------------- file IO ------------------------------- */

static int esc_aux_path(char *dst, size_t cap, const char *path, const char *suffix) {
  size_t lp, ls;
  if (!dst || !cap || !path || !suffix)
    return -1;
  lp = strlen(path);
  ls = strlen(suffix);
  if (lp + ls + 1u > cap)
    return -1;
  memcpy(dst, path, lp);
  memcpy(dst + lp, suffix, ls);
  dst[lp + ls] = '\0';
  return 0;
}

/* 1 — прочитано (buf нужно free), 0 — файла нет, -1 — ошибка/слишком большой. */
static int esc_read_text(const char *path, char **out, int *missing) {
  FILE *f;
  long sz;
  char *buf;
  size_t rd;
  if (out)
    *out = NULL;
  if (missing)
    *missing = 0;
  if (!path || !path[0]) {
    if (missing)
      *missing = 1;
    return 0;
  }
  errno = 0;
  f = fopen(path, "rb");
  if (!f) {
    if (missing && errno == ENOENT)
      *missing = 1;
    return (errno == ENOENT) ? 0 : -1;
  }
  if (fseek(f, 0, SEEK_END) != 0) {
    fclose(f);
    return -1;
  }
  sz = ftell(f);
  if (sz < 0 || (unsigned long)sz > APP_ESC_JSON_MAX) {
    fclose(f);
    return -1;
  }
  if (fseek(f, 0, SEEK_SET) != 0) {
    fclose(f);
    return -1;
  }
  buf = (char *)malloc((size_t)sz + 1u);
  if (!buf) {
    fclose(f);
    return -1;
  }
  rd = fread(buf, 1u, (size_t)sz, f);
  fclose(f);
  if (rd != (size_t)sz) {
    free(buf);
    return -1;
  }
  buf[sz] = '\0';
  if (out)
    *out = buf;
  else
    free(buf);
  return 1;
}

int app_esc_settings_load_file(app_esc_settings *out, const char *path, char *warn, size_t cap) {
  char *txt = NULL;
  char werr[256];
  char pwarn[256];
  int missing = 0;
  int rc;
  int pr;
  if (warn && cap > 0u)
    warn[0] = '\0';
  if (!out)
    return -1;
  app_esc_settings_defaults(out);
  if (!path || !path[0])
    return 0;
  rc = esc_read_text(path, &txt, &missing);
  if (rc == 0)
    return 0;
  if (rc < 0) {
    if (warn && cap > 0u)
      esc_copy(warn, cap, "settings_esc.json: read error; defaults used (file kept)");
    return -1;
  }
  werr[0] = '\0';
  pwarn[0] = '\0';
  pr = app_esc_settings_parse_json(txt, out, pwarn, sizeof(pwarn), werr, sizeof(werr));
  free(txt);
  if (pr != 0) {
    app_esc_settings_defaults(out);
    if (warn && cap > 0u)
      esc_copy(warn, cap, werr[0] ? werr : "settings_esc.json: corrupt; defaults used (file kept)");
    return -1;
  }
  if (warn && cap > 0u && pwarn[0])
    esc_copy(warn, cap, pwarn);
  return 1;
}

int app_esc_settings_save_file(const app_esc_settings *s, const char *path, char *err, size_t cap) {
  char *buf;
  size_t len = 0u;
  char tmp[1200];
  char bak[1200];
  FILE *f;
  int wr_ok = 1;
  int had_old = 0;
  if (err && cap > 0u)
    err[0] = '\0';
  if (!s || !path || !path[0]) {
    esc_err(err, cap, "esc settings: invalid path");
    return -1;
  }
  buf = (char *)malloc(APP_ESC_JSON_MAX);
  if (!buf) {
    esc_err(err, cap, "esc settings: out of memory");
    return -1;
  }
  if (app_esc_settings_build_json(s, buf, APP_ESC_JSON_MAX, &len) != 0 || len == 0u) {
    free(buf);
    esc_err(err, cap, "esc settings: serialize failed");
    return -1;
  }
  if (esc_aux_path(tmp, sizeof(tmp), path, ".tmp") != 0 ||
      esc_aux_path(bak, sizeof(bak), path, ".bak") != 0) {
    free(buf);
    esc_err(err, cap, "esc settings: path too long");
    return -1;
  }
  f = fopen(tmp, "wb");
  if (!f) {
    free(buf);
    esc_err(err, cap, "esc settings: cannot create temporary file");
    return -1;
  }
  if (fwrite(buf, 1u, len, f) != len)
    wr_ok = 0;
  if (fclose(f) != 0)
    wr_ok = 0;
  free(buf);
  if (!wr_ok) {
    remove(tmp);
    esc_err(err, cap, "esc settings: write failed");
    return -1;
  }
  {
    FILE *old = fopen(path, "rb");
    had_old = old != NULL;
    if (old)
      fclose(old);
  }
  if (had_old) {
    remove(bak);
    if (rename(path, bak) != 0) {
      remove(tmp);
      esc_err(err, cap, "esc settings: backup failed");
      return -1;
    }
  }
  if (rename(tmp, path) != 0) {
    if (had_old)
      (void)rename(bak, path);
    remove(tmp);
    esc_err(err, cap, "esc settings: atomic rename failed");
    return -1;
  }
  if (had_old)
    remove(bak);
  return 0;
}

/* ---------------------------- state / mirror --------------------------- */

static int esc_override_equal(const app_esc_override *a, const app_esc_override *b) {
  if (a->mask != b->mask)
    return 0;
  for (unsigned f = 0u; f < APP_ESC_FIELD_COUNT; f++) {
    uint32_t bit = 1u << f;
    if ((a->mask & bit) == 0u)
      continue;
    if ((app_esc_field)f == APP_ESC_FIELD_STARTUP_MELODY) {
      if (a->startup_melody_len != b->startup_melody_len)
        return 0;
      if (a->startup_melody_len > 0u &&
          memcmp(a->startup_melody, b->startup_melody, a->startup_melody_len) != 0)
        return 0;
      continue;
    }
    if (esc_override_get_scalar_raw(a, (app_esc_field)f) !=
        esc_override_get_scalar_raw(b, (app_esc_field)f))
      return 0;
  }
  return 1;
}

static int esc_settings_equal(const app_esc_settings *a, const app_esc_settings *b) {
  if (!esc_override_equal(&a->defaults, &b->defaults))
    return 0;
  if (a->by_drone_count != b->by_drone_count)
    return 0;
  for (int i = 0; i < a->by_drone_count; i++) {
    if (strcmp(a->by_drone[i].drone_id, b->by_drone[i].drone_id) != 0)
      return 0;
    if (!esc_override_equal(&a->by_drone[i].ov, &b->by_drone[i].ov))
      return 0;
  }
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
    if (!esc_override_equal(&a->by_motor[i], &b->by_motor[i]))
      return 0;
  }
  return 1;
}

void app_esc_settings_init(app_esc_settings_state *st, const char *path, int disabled) {
  if (!st)
    return;
  memset(st, 0, sizeof(*st));
  app_esc_settings_defaults(&st->settings);
  esc_copy(st->path, sizeof(st->path), path);
  st->disabled = disabled ? 1 : 0;
  st->active = 0;
}

const app_esc_settings *app_esc_settings_get(const app_esc_settings_state *st) {
  return st ? &st->settings : NULL;
}

const char *app_esc_settings_source_name(const app_esc_settings_state *st) {
  if (!st)
    return "none";
  if (st->disabled)
    return "disabled";
  if (st->corrupt)
    return "corrupt";
  if (st->loaded)
    return "loaded";
  return "default";
}

int app_esc_settings_is_dirty(const app_esc_settings_state *st) { return st && st->dirty ? 1 : 0; }

int app_esc_settings_is_active(const app_esc_settings_state *st) {
  return st && st->active ? 1 : 0;
}

void app_esc_settings_info_get(const app_esc_settings_state *st, app_esc_settings_info *out) {
  if (!out)
    return;
  memset(out, 0, sizeof(*out));
  if (!st)
    return;
  out->loaded = st->loaded;
  out->corrupt = st->corrupt;
  out->dirty = st->dirty;
  out->disabled = st->disabled;
  out->active = st->active;
  out->saves = st->saves;
  out->rev = st->rev;
  out->by_drone_count =
      (uint32_t)(st->settings.by_drone_count < 0 ? 0 : st->settings.by_drone_count);
  for (int i = 0; i < APP_ESC_MAX_MOTORS; i++) {
    if (st->settings.by_motor[i].mask != 0u)
      out->by_motor_count++;
  }
  esc_copy(out->path, sizeof(out->path), st->path);
  esc_copy(out->warn, sizeof(out->warn), st->warn);
  esc_copy(out->source, sizeof(out->source), app_esc_settings_source_name(st));
}

int app_esc_settings_load(app_esc_settings_state *st, char *err, size_t cap) {
  char warn[256];
  app_esc_settings tmp;
  int rc;
  if (err && cap > 0u)
    err[0] = '\0';
  if (!st)
    return -1;
  st->dirty = 0;
  st->warn[0] = '\0';
  st->rev++;
  if (st->disabled) {
    app_esc_settings_defaults(&st->settings);
    st->loaded = 0;
    st->corrupt = 0;
    st->active = 0;
    return 0;
  }
  warn[0] = '\0';
  rc = app_esc_settings_load_file(&tmp, st->path, warn, sizeof(warn));
  if (rc > 0) {
    st->settings = tmp;
    st->loaded = 1;
    st->corrupt = 0;
    st->active = 1;
    esc_copy(st->warn, sizeof(st->warn), warn);
    return 1;
  }
  app_esc_settings_defaults(&st->settings);
  st->loaded = 0;
  st->active = 0;
  if (rc < 0) {
    st->corrupt = 1;
    esc_copy(st->warn, sizeof(st->warn), warn[0] ? warn : "settings_esc.json: corrupt");
    if (err && cap > 0u)
      esc_err(err, cap, st->warn);
    return -1;
  }
  st->corrupt = 0;
  return 0;
}

int app_esc_settings_save(app_esc_settings_state *st, char *err, size_t cap) {
  if (!st)
    return -1;
  if (st->disabled)
    return 0;
  if (!st->path[0]) {
    esc_err(err, cap, "esc settings: empty path");
    return -1;
  }
  if (st->corrupt && !st->dirty)
    return 0; /* битый файл не перезаписываем без явного изменения */
  if (app_esc_settings_save_file(&st->settings, st->path, err, cap) != 0)
    return -1;
  st->saves++;
  st->loaded = 1;
  st->corrupt = 0;
  st->dirty = 0;
  st->active = 1;
  return 0;
}

int app_esc_settings_set(app_esc_settings_state *st, const app_esc_settings *in) {
  app_esc_settings next;
  if (!st || !in)
    return 0;
  memset(&next, 0, sizeof(next));
  next = *in;
  (void)app_esc_settings_clamp(&next);
  if (esc_settings_equal(&st->settings, &next))
    return 0;
  st->settings = next;
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

int app_esc_settings_reset_to_defaults(app_esc_settings_state *st) {
  app_esc_settings next;
  if (!st)
    return 0;
  memset(&next, 0, sizeof(next));
  app_esc_settings_defaults(&next);
  if (esc_settings_equal(&st->settings, &next)) {
    st->active = 1;
    return 0;
  }
  st->settings = next;
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

/* ------------------------- field API for T-005 ------------------------- */

static int esc_cfg_get_scalar(const cp_esc_cfg *cfg, app_esc_field f, uint32_t *out) {
  if (!cfg || !out)
    return 0;
  switch (f) {
  case APP_ESC_FIELD_PWM_KHZ:
    *out = cfg->pwm_khz;
    return 1;
  case APP_ESC_FIELD_STARTUP_POWER_MIN:
    *out = cfg->startup_power_min;
    return 1;
  case APP_ESC_FIELD_STARTUP_POWER_MAX:
    *out = cfg->startup_power_max;
    return 1;
  case APP_ESC_FIELD_COMMUTATION_TIMING:
    *out = cfg->commutation_timing;
    return 1;
  case APP_ESC_FIELD_DEMAG_COMPENSATION:
    *out = cfg->demag_compensation;
    return 1;
  case APP_ESC_FIELD_DIRECTION:
    *out = cfg->direction;
    return 1;
  case APP_ESC_FIELD_RPM_POWER_SLOPE:
    *out = cfg->rpm_power_slope;
    return 1;
  case APP_ESC_FIELD_BRAKING_STRENGTH:
    *out = cfg->braking_strength;
    return 1;
  case APP_ESC_FIELD_BRAKE_ON_STOP:
    *out = cfg->brake_on_stop;
    return 1;
  case APP_ESC_FIELD_TEMPERATURE_PROTECTION:
    *out = cfg->temperature_protection;
    return 1;
  case APP_ESC_FIELD_BEEP_STRENGTH:
    *out = cfg->beep_strength;
    return 1;
  case APP_ESC_FIELD_BEACON_STRENGTH:
    *out = cfg->beacon_strength;
    return 1;
  case APP_ESC_FIELD_BEACON_DELAY:
    *out = cfg->beacon_delay;
    return 1;
  case APP_ESC_FIELD_POWER_RATING:
    *out = cfg->power_rating;
    return 1;
  case APP_ESC_FIELD_SAFETY_ARM_EDT:
    *out = cfg->safety_arm_edt;
    return 1;
  case APP_ESC_FIELD_LED_CONTROL:
    *out = cfg->led_control;
    return 1;
  case APP_ESC_FIELD_STARTUP_BEEP:
    *out = cfg->startup_beep;
    return 1;
  case APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS:
    *out = cfg->startup_melody_wait_ms;
    return 1;
  case APP_ESC_FIELD_MCU_CLASS:
    *out = cfg->mcu_class;
    return 1;
  default:
    return 0;
  }
}

static app_esc_override *esc_drone_target(app_esc_settings *s, const char *drone_id, int create) {
  int di;
  if (!s || !drone_id || !drone_id[0])
    return NULL;
  di = esc_find_drone_override(s, drone_id);
  if (di >= 0)
    return &s->by_drone[di].ov;
  if (!create || s->by_drone_count >= APP_ESC_MAX_DRONES)
    return NULL;
  di = s->by_drone_count;
  memset(&s->by_drone[di], 0, sizeof(s->by_drone[di]));
  esc_copy(s->by_drone[di].drone_id, sizeof(s->by_drone[di].drone_id), drone_id);
  if (!s->by_drone[di].drone_id[0])
    return NULL;
  s->by_drone_count++;
  return &s->by_drone[di].ov;
}

int app_esc_settings_get_field(const app_esc_settings *s, const char *drone_id, int esc_index,
                               app_esc_field field, uint32_t *out) {
  cp_esc_cfg cfg;
  if (!s || !out || field == APP_ESC_FIELD_STARTUP_MELODY)
    return 0;
  if (app_esc_settings_effective(s, drone_id, esc_index, &cfg) != 0)
    return 0;
  return esc_cfg_get_scalar(&cfg, field, out);
}

int app_esc_settings_get_melody(const app_esc_settings *s, const char *drone_id, int esc_index,
                                uint8_t *out, size_t cap, uint8_t *out_len) {
  cp_esc_cfg cfg;
  size_t n;
  if (!s || !out_len)
    return -1;
  if (app_esc_settings_effective(s, drone_id, esc_index, &cfg) != 0)
    return -1;
  n = cfg.startup_melody_len <= APP_ESC_MELODY_SIZE ? cfg.startup_melody_len : APP_ESC_MELODY_SIZE;
  if (out && cap > 0u)
    memcpy(out, cfg.startup_melody, n < cap ? n : cap);
  *out_len = (uint8_t)n;
  return 0;
}

int app_esc_settings_set_field(app_esc_settings_state *st, app_esc_scope scope,
                               const char *drone_id, int esc_index, app_esc_field field,
                               uint32_t value) {
  app_esc_settings before;
  app_esc_override *ov = NULL;
  uint32_t norm;
  if (!st || (int)field < 0 || (int)field >= (int)APP_ESC_FIELD_COUNT)
    return -1;
  if (field == APP_ESC_FIELD_STARTUP_MELODY)
    return -1;
  norm = esc_clamp_u32_field(field, value, NULL);
  before = st->settings;
  switch (scope) {
  case APP_ESC_SCOPE_DEFAULTS:
    ov = &st->settings.defaults;
    break;
  case APP_ESC_SCOPE_DRONE:
    ov = esc_drone_target(&st->settings, drone_id, 1);
    if (!ov)
      return -1;
    break;
  case APP_ESC_SCOPE_MOTOR:
    if (esc_index < 0 || esc_index >= APP_ESC_MAX_MOTORS)
      return -1;
    ov = &st->settings.by_motor[esc_index];
    break;
  default:
    return -1;
  }
  esc_override_set_scalar_raw(ov, field, norm);
  (void)app_esc_settings_clamp(&st->settings);
  if (esc_settings_equal(&before, &st->settings))
    return 0;
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

int app_esc_settings_set_melody(app_esc_settings_state *st, app_esc_scope scope,
                                const char *drone_id, int esc_index, const uint8_t *bytes,
                                size_t len) {
  app_esc_settings before;
  app_esc_override *ov = NULL;
  if (!st || len > APP_ESC_MELODY_SIZE || (len > 0u && !bytes))
    return -1;
  before = st->settings;
  switch (scope) {
  case APP_ESC_SCOPE_DEFAULTS:
    ov = &st->settings.defaults;
    break;
  case APP_ESC_SCOPE_DRONE:
    ov = esc_drone_target(&st->settings, drone_id, 1);
    if (!ov)
      return -1;
    break;
  case APP_ESC_SCOPE_MOTOR:
    if (esc_index < 0 || esc_index >= APP_ESC_MAX_MOTORS)
      return -1;
    ov = &st->settings.by_motor[esc_index];
    break;
  default:
    return -1;
  }
  ov->mask |= 1u << (unsigned)APP_ESC_FIELD_STARTUP_MELODY;
  ov->startup_melody_len = (uint8_t)len;
  memset(ov->startup_melody, 0xFF, sizeof(ov->startup_melody));
  if (len > 0u)
    memcpy(ov->startup_melody, bytes, len);
  (void)app_esc_settings_clamp(&st->settings);
  if (esc_settings_equal(&before, &st->settings))
    return 0;
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

int app_esc_settings_clear_drone_override(app_esc_settings_state *st, const char *drone_id) {
  int di;
  if (!st)
    return -1;
  di = esc_find_drone_override(&st->settings, drone_id);
  if (di < 0)
    return 0;
  for (int i = di; i + 1 < st->settings.by_drone_count; i++)
    st->settings.by_drone[i] = st->settings.by_drone[i + 1];
  st->settings.by_drone_count--;
  memset(&st->settings.by_drone[st->settings.by_drone_count], 0,
         sizeof(st->settings.by_drone[st->settings.by_drone_count]));
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

int app_esc_settings_clear_motor_override(app_esc_settings_state *st, int esc_index) {
  if (!st || esc_index < 0 || esc_index >= APP_ESC_MAX_MOTORS)
    return -1;
  if (st->settings.by_motor[esc_index].mask == 0u)
    return 0;
  app_esc_override_clear(&st->settings.by_motor[esc_index]);
  st->dirty = 1;
  st->active = 1;
  st->rev++;
  return 1;
}

int app_esc_settings_handle_save_event(app_esc_settings_state *st, uint8_t esc_index,
                                       uint8_t direction) {
  int rc;
  if (!st || esc_index >= APP_ESC_MAX_MOTORS || direction < 1u || direction > 4u)
    return 0;
  rc = app_esc_settings_set_field(st, APP_ESC_SCOPE_MOTOR, NULL, (int)esc_index,
                                  APP_ESC_FIELD_DIRECTION, (uint32_t)direction);
  return rc > 0 ? 1 : 0;
}

int app_esc_settings_on_event(app_esc_settings_state *st, const cp_esc_event *ev) {
  if (!st || !ev || ev->kind != (uint8_t)CP_ESC_EV_SAVE_SETTINGS)
    return 0;
  return app_esc_settings_handle_save_event(st, ev->esc_index, ev->tone_id);
}

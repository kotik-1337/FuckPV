/* app_web_storage.c — T-231: изолированный адаптер браузерных настроек. */
#include "app_web_storage.h"

#include "app_audio.h"
#include "app_graphics.h"
#include "platform_hid_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void parse_ui_extras(const char *json, app_web_storage_state *st);

static void set_err(char *err, size_t cap, const char *msg) {
    if (!err || cap == 0u)
        return;
    snprintf(err, cap, "%s", msg ? msg : "");
}

/* Безопасное копирование строки с обрезкой (без -Wformat-truncation). */
static void copy_str_trunc(char *dst, size_t cap, const char *src) {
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

/* ---------------- minimal JSON key reader (ui_settings flat object) ------- */

static const char *json_find_key(const char *json, const char *key) {
    char pat[64];
    const char *p;
    if (!json || !key)
        return NULL;
    if (snprintf(pat, sizeof(pat), "\"%s\"", key) >= (int)sizeof(pat))
        return NULL;
    p = strstr(json, pat);
    if (!p)
        return NULL;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != ':')
        return NULL;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    return p;
}

static int json_read_int(const char *json, const char *key, int *out) {
    const char *p = json_find_key(json, key);
    char *end = NULL;
    long v;
    if (!p || !out)
        return 0;
    v = strtol(p, &end, 10);
    if (end == p)
        return 0;
    *out = (int)v;
    return 1;
}

static int json_read_lang(const char *json, uint8_t *out) {
    const char *p = json_find_key(json, "lang");
    if (!p || !out)
        return 0;
    if (*p == '"') {
        const char *s = p + 1;
        if (strncmp(s, "en", 2) == 0) {
            *out = (uint8_t)UI_LANG_EN;
            return 1;
        }
        if (strncmp(s, "ru", 2) == 0) {
            *out = (uint8_t)UI_LANG_RU;
            return 1;
        }
    } else {
        char *end = NULL;
        long v = strtol(p, &end, 10);
        if (end != p && (v == (long)UI_LANG_RU || v == (long)UI_LANG_EN)) {
            *out = (uint8_t)v;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------- init ---------------------------------- */

void app_web_storage_init(app_web_storage_state *st) {
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    (void)ui_settings_defaults(&st->ui);
    ui_gfx_defaults(&st->gfx);
    ui_audio_defaults(&st->audio);
    app_esc_settings_defaults(&st->esc);
    hid__default_profile(&st->hid);
    st->a11y_flicker_reduce = 1u;
    st->a11y_flashes = 1u;
    st->flight_log = 0u;
    ui_vtx_defaults(&st->vtx);
    st->warn[0] = '\0';
}

/* ------------------------------ ui JSON -------------------------------- */

int app_web_storage_ui_to_json(const ui_settings *s, char *out, size_t cap, size_t *out_len) {
    ui_result r;
    if (!s || !out || cap == 0u)
        return -1;
    r = ui_settings_export(s, out, cap, out_len);
    return r == UI_OK ? 0 : -1;
}

int app_web_storage_ui_from_json(const char *json, size_t len, ui_settings *out) {
    char buf[4096];
    ui_settings s;
    int v;
    if (!json || !out || len == 0u || len >= sizeof(buf))
        return -1;
    memcpy(buf, json, len);
    buf[len] = '\0';
    if (!json_find_key(buf, "format_version"))
        return -1;
    (void)ui_settings_defaults(&s);
    if (json_read_int(buf, "format_version", &v) && v != 1)
        return -1;
    if (json_read_lang(buf, &s.lang)) {
        /* ok */
    }
    if (json_read_int(buf, "units", &v) && (v == 0 || v == 1))
        s.units = (uint8_t)v;
    if (json_read_int(buf, "hud_scale_pct", &v))
        s.hud_scale_pct = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
    if (json_read_int(buf, "osd_alpha_pct", &v))
        s.osd_alpha_pct = (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
    if (json_read_int(buf, "show_hints", &v))
        s.show_hints = (uint8_t)(v ? 1 : 0);
    if (json_read_int(buf, "show_fps", &v))
        s.show_fps = (uint8_t)(v ? 1 : 0);
    if (json_read_int(buf, "invert_stick_y", &v))
        s.invert_stick_y = (uint8_t)(v ? 1 : 0);
    if (json_read_int(buf, "deadzone_permille", &v) && v >= 0 && v <= 255)
        s.deadzone_permille = (uint8_t)v;
    if (json_read_int(buf, "repeat_delay_ms", &v))
        s.repeat_delay_ms = (uint16_t)(v < 0 ? 0 : v);
    if (json_read_int(buf, "repeat_rate_ms", &v))
        s.repeat_rate_ms = (uint16_t)(v < 0 ? 0 : v);
    if (json_read_int(buf, "flags", &v))
        s.flags = (uint32_t)v;
    if (json_read_int(buf, "stick_mode", &v) && v >= 0 && v <= 3)
        s.stick_mode = (uint8_t)v;
    if (json_read_int(buf, "show_stick_indicators", &v))
        s.show_stick_indicators = (uint8_t)(v ? 1 : 0);
    if (ui_settings_clamp(&s) != UI_OK)
        return -1;
    *out = s;
    return 0;
}

/* ---------------------------- graphics JSON --------------------------- */

int app_web_storage_gfx_to_json(const ui_gfx_settings *s, char *out, size_t cap, size_t *out_len) {
    if (!s || !out || cap == 0u)
        return -1;
    return app_graphics_build_json(s, out, cap, out_len);
}

int app_web_storage_gfx_from_json(const char *json, size_t len, ui_gfx_settings *out,
                                   char *err, size_t err_cap) {
    char *buf;
    int rc;
    if (!json || !out || len == 0u) {
        set_err(err, err_cap, "graphics: empty input");
        return -1;
    }
    buf = (char *)malloc(len + 1u);
    if (!buf) {
        set_err(err, err_cap, "graphics: out of memory");
        return -1;
    }
    memcpy(buf, json, len);
    buf[len] = '\0';
    rc = app_graphics_parse_json(buf, out, err, err_cap);
    free(buf);
    return rc;
}

/* ------------------------------ audio JSON (T-255) --------------------- */

int app_web_storage_audio_to_json(const ui_audio_settings *s, char *out, size_t cap,
                                  size_t *out_len) {
    if (!s || !out || cap == 0u)
        return -1;
    return app_audio_build_json(s, out, cap, out_len);
}

int app_web_storage_audio_from_json(const char *json, size_t len, ui_audio_settings *out,
                                    char *err, size_t err_cap) {
    char *buf;
    int rc;
    if (!json || !out || len == 0u) {
        set_err(err, err_cap, "audio: empty input");
        return -1;
    }
    buf = (char *)malloc(len + 1u);
    if (!buf) {
        set_err(err, err_cap, "audio: out of memory");
        return -1;
    }
    memcpy(buf, json, len);
    buf[len] = '\0';
    rc = app_audio_parse_json(buf, out, err, err_cap);
    free(buf);
    return rc;
}

/* T-001: fuckpv.esc.v1 — идентичен settings_esc.json v1 (тот же build/parse). */
int app_web_storage_esc_to_json(const app_esc_settings *s, char *out, size_t cap,
                                size_t *out_len) {
    if (!s || !out || cap == 0u)
        return -1;
    return app_esc_settings_build_json(s, out, cap, out_len);
}

int app_web_storage_esc_from_json(const char *json, size_t len, app_esc_settings *out,
                                  char *err, size_t err_cap) {
    char *buf;
    int rc;
    if (!json || !out || len == 0u) {
        set_err(err, err_cap, "esc: empty input");
        return -1;
    }
    buf = (char *)malloc(len + 1u);
    if (!buf) {
        set_err(err, err_cap, "esc: out of memory");
        return -1;
    }
    memcpy(buf, json, len);
    buf[len] = '\0';
    rc = app_esc_settings_parse_json(buf, out, NULL, 0u, err, err_cap);
    free(buf);
    return rc;
}

/* ------------------------ calibration / HID profile -------------------- */

static int append_str(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    va_list ap;
    int n;
    size_t rem;
    if (*pos >= cap)
        return -1;
    rem = cap - *pos;
    va_start(ap, fmt);
    n = vsnprintf(buf + *pos, rem, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= rem)
        return -1;
    *pos += (size_t)n;
    return 0;
}

int app_web_storage_cal_to_json(const hid_profile *p, char *out, size_t cap, size_t *out_len) {
    size_t pos = 0u;
    int i;
    int written;
    if (!p || !out || cap == 0u)
        return -1;
    if (append_str(out, cap, &pos,
                   "{\n  \"$schema\": \"urn:fuckpv:schema:input_profile:v1\",\n"
                   "  \"format_version\": 1,\n  \"profile\": {\n"
                   "    \"name\": \"%s\",\n    \"backend\": \"auto\",\n"
                   "    \"match\": {\"vendor_id\": %u, \"product_id\": %u, \"usage_page\": %u, "
                   "\"usage\": %u, \"report_id\": %u, \"report_size\": %u},\n"
                   "    \"report\": {\"report_id\": %u, \"report_size\": %u, "
                   "\"prefer_descriptor\": true",
                   p->name[0] ? p->name : "web-profile", (unsigned)p->vendor_id,
                   (unsigned)p->product_id, (unsigned)p->usage_page, (unsigned)p->usage,
                   (unsigned)p->report_id, (unsigned)p->report_size, (unsigned)p->report_id,
                   (unsigned)p->report_size) != 0)
        return -1;
    if (p->layout.axis_count > 0u) {
        if (append_str(out, cap, &pos,
                       ",\n      \"layout_override\": {\n        \"button_offset\": %u,\n"
                       "        \"button_count\": %u,\n        \"axes\": [\n",
                       (unsigned)p->layout.button_offset,
                       (unsigned)p->layout.button_count) != 0)
            return -1;
        for (i = 0; i < (int)p->layout.axis_count; i++) {
            const hid_axis_field *a = &p->layout.axis[i];
            if (append_str(out, cap, &pos,
                           "          {\"usage\": %u, \"bit_offset\": %u, \"bit_size\": %u, "
                           "\"logical_min\": %d, \"logical_max\": %d, \"flags\": %u}%s\n",
                           (unsigned)a->usage, (unsigned)a->bit_offset,
                           (unsigned)a->bit_size, (int)a->logical_min, (int)a->logical_max,
                           (unsigned)a->flags,
                           (i + 1 < (int)p->layout.axis_count) ? "," : "") != 0)
                return -1;
        }
        if (append_str(out, cap, &pos, "        ]\n      }") != 0)
            return -1;
    }
    if (append_str(out, cap, &pos, "},\n") != 0)
        return -1;
    if (append_str(out, cap, &pos,
                   "    \"poll_hz\": %u,\n    \"channel_map\": \"AETR\",\n"
                   "    \"channel_count\": %u,\n    \"switch_count\": %u,\n"
                   "    \"failsafe_timeout_ms\": %u,\n"
                   "    \"failsafe_hold_aux\": %s,\n"
                   "    \"failsafe_throttle\": %u,\n    \"channels\": [\n",
                   (unsigned)(p->poll_hz ? p->poll_hz : 1000u),
                   (unsigned)(p->channel_count ? p->channel_count : 1u),
                   (unsigned)p->switch_count,
                   (unsigned)(p->failsafe_timeout_ms ? p->failsafe_timeout_ms : 50u),
                   p->failsafe_hold_aux ? "true" : "false",
                   (unsigned)(p->failsafe_throttle ? 1u : 0u)) != 0)
        return -1;
    written = 0;
    for (i = 0; i < (int)p->channel_count && i < (int)HID_MAX_CHANNELS; i++) {
        int src = p->src_axis[i];
        const char *role = (i == 0) ? "roll" : (i == 1) ? "pitch" : (i == 2) ? "throttle"
                                            : (i == 3) ? "yaw" : "aux";
        int32_t lmin = 0, lmax = 2047;
        int raw_min, raw_center, raw_max;
        if (src == 0xFF)
            continue;
        if (src >= 0 && src < (int)p->layout.axis_count) {
            lmin = p->layout.axis[src].logical_min;
            lmax = p->layout.axis[src].logical_max;
        }
        if (lmax <= lmin) {
            lmin = 0;
            lmax = 2047;
        }
        raw_min = (int)((p->min[i] * 0.5f + 0.5f) * (float)(lmax - lmin) + (float)lmin);
        raw_center = (int)((p->center[i] * 0.5f + 0.5f) * (float)(lmax - lmin) + (float)lmin);
        raw_max = (int)((p->max[i] * 0.5f + 0.5f) * (float)(lmax - lmin) + (float)lmin);
        if (p->min[i] == 0.0f && p->max[i] == 0.0f) {
            raw_min = (int)lmin;
            raw_max = (int)lmax;
        }
        if (append_str(out, cap, &pos,
                       "%s      {\"channel\": %d, \"role\": \"%s\", \"src_axis\": %d, "
                       "\"min\": %d, \"center\": %d, \"max\": %d, \"invert\": %s, "
                       "\"deadband\": %.4f, \"expo\": %.4f, \"rate\": %.4f, \"trim\": %.4f}",
                       written ? ",\n" : "", i, role, src, raw_min, raw_center, raw_max,
                       p->invert[i] ? "true" : "false", (double)p->deadband[i],
                       (double)p->expo[i], (double)(p->rate[i] > 0.0f ? p->rate[i] : 1.0f),
                       (double)p->trim[i]) != 0)
            return -1;
        written++;
    }
    if (append_str(out, cap, &pos, "\n    ],\n    \"switches\": [\n") != 0)
        return -1;
    written = 0;
    for (i = 0; i < (int)p->switch_count && i < (int)HID_MAX_SWITCHES; i++) {
        const hid_switch_cfg *sw = &p->switches[i];
        if (append_str(out, cap, &pos,
                       "%s      {\"name\": \"%s\", \"source\": \"%s\", \"index\": %u, "
                       "\"positions\": %u, \"threshold_milli\": [%d, %d], \"aux_channel\": %d, "
                       "\"flags\": %u}",
                       written ? ",\n" : "", sw->name[0] ? sw->name : "sw",
                       sw->source == 1u ? "button" : "axis", (unsigned)sw->index,
                       (unsigned)sw->positions, (int)sw->threshold_milli[0],
                       (int)sw->threshold_milli[1],
                       (int)(sw->aux_channel == 0xFFu ? -1 : (int)sw->aux_channel),
                       (unsigned)sw->flags) != 0)
            return -1;
        written++;
    }
    if (append_str(out, cap, &pos, "\n    ]\n  }\n}\n") != 0)
        return -1;
    if (out_len)
        *out_len = pos;
    return 0;
}

int app_web_storage_cal_from_json(const char *json, size_t len, hid_profile *out,
                                  char *err, size_t err_cap) {
    if (!json || !out || len == 0u) {
        set_err(err, err_cap, "calibration: empty input");
        return -1;
    }
    return hid_profile_from_json(json, len, out, err, err_cap) == 0 ? 0 : -1;
}

/* ------------------------------ load/save ------------------------------ */

static int load_one(const app_web_storage_io *io, const char *key, char *buf, size_t cap,
                    char *err, size_t err_cap) {
    int n;
    if (!io || !io->get)
        return 0;
    if (!buf || cap < 2u) {
        set_err(err, err_cap, "storage: buffer too small");
        return -1;
    }
    n = io->get(io->user, key, buf, cap - 1u);
    if (n < 0) {
        set_err(err, err_cap, "storage: read failed");
        return -1;
    }
    if (n == 0)
        return 0;
    if ((size_t)n >= cap)
        n = (int)(cap - 1u);
    buf[n] = '\0';
    return n;
}

int app_web_storage_load(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap) {
    char *buf;
    int n;
    int ok = 0;
    if (!st || !io || !io->get) {
        set_err(err, err_cap, "storage: bad io");
        return -1;
    }
    buf = (char *)malloc(32768u);
    if (!buf) {
        set_err(err, err_cap, "storage: out of memory");
        return -1;
    }
    n = load_one(io, APP_WEB_STORAGE_KEY_UI, buf, 32768u, err, err_cap);
    if (n < 0) {
        st->errors++;
    } else if (n > 0) {
        ui_settings s;
        if (app_web_storage_ui_from_json(buf, (size_t)n, &s) == 0) {
            st->ui = s;
            parse_ui_extras(buf, st);
            st->have_ui = 1u;
            ok++;
        } else {
            st->corrupt_ui = 1u;
            st->errors++;
        }
    }
    n = load_one(io, APP_WEB_STORAGE_KEY_GFX, buf, 32768u, err, err_cap);
    if (n < 0) {
        st->errors++;
    } else if (n > 0) {
        ui_gfx_settings g;
        char gerr[128];
        ui_gfx_defaults(&g);
        if (app_web_storage_gfx_from_json(buf, (size_t)n, &g, gerr, sizeof(gerr)) == 0) {
            st->gfx = g;
            st->have_gfx = 1u;
            ok++;
        } else {
            st->corrupt_gfx = 1u;
            st->errors++;
            if (st->warn[0] == '\0')
                snprintf(st->warn, sizeof(st->warn), "%s", gerr);
        }
    }
    n = load_one(io, APP_WEB_STORAGE_KEY_CAL, buf, 32768u, err, err_cap);
    if (n < 0) {
        st->errors++;
    } else if (n > 0) {
        hid_profile hp;
        char herr[128];
        if (app_web_storage_cal_from_json(buf, (size_t)n, &hp, herr, sizeof(herr)) == 0) {
            st->hid = hp;
            st->have_hid = 1u;
            ok++;
        } else {
            st->corrupt_hid = 1u;
            st->errors++;
        }
    }
    /* T-255: fuckpv.audio.v1 — тот же JSON/валидация, что settings_audio.json. */
    n = load_one(io, APP_WEB_STORAGE_KEY_AUDIO, buf, 32768u, err, err_cap);
    if (n < 0) {
        st->errors++;
    } else if (n > 0) {
        ui_audio_settings au;
        char aerr[128];
        ui_audio_defaults(&au);
        if (app_web_storage_audio_from_json(buf, (size_t)n, &au, aerr, sizeof(aerr)) == 0) {
            st->audio = au;
            st->have_audio = 1u;
            ok++;
        } else {
            st->corrupt_audio = 1u;
            st->errors++;
            if (st->warn[0] == '\0')
                snprintf(st->warn, sizeof(st->warn), "%s", aerr);
        }
    }
    /* T-001: fuckpv.esc.v1 — тот же JSON/валидация, что settings_esc.json v1. */
    n = load_one(io, APP_WEB_STORAGE_KEY_ESC, buf, 32768u, err, err_cap);
    if (n < 0) {
        st->errors++;
    } else if (n > 0) {
        app_esc_settings es;
        char eerr[128];
        app_esc_settings_defaults(&es);
        if (app_web_storage_esc_from_json(buf, (size_t)n, &es, eerr, sizeof(eerr)) == 0) {
            st->esc = es;
            st->have_esc = 1u;
            ok++;
        } else {
            st->corrupt_esc = 1u;
            st->errors++;
            if (st->warn[0] == '\0')
                snprintf(st->warn, sizeof(st->warn), "%s", eerr);
        }
    }
    free(buf);
    st->loads++;
    return ok;
}

/* T-250: сериализация ui_settings + UI-local полей в один JSON-объект.
 * Базовые поля — через ui_settings_export (тот же формат, что desktop). */
static int ui_to_json_extended(const app_web_storage_state *st, char *out, size_t cap,
                               size_t *out_len) {
    char core[4096];
    size_t len = 0u;
    size_t cut;
    ui_result r;
    int n;
    if (!st || !out || cap == 0u)
        return -1;
    r = ui_settings_export(&st->ui, core, sizeof(core), &len);
    if (r != UI_OK)
        return -1;
    cut = len;
    while (cut > 0u && (core[cut - 1u] == '\n' || core[cut - 1u] == '\r' ||
                        core[cut - 1u] == ' ' || core[cut - 1u] == '\t'))
        cut--;
    if (cut == 0u || core[cut - 1u] != '}')
        return -1;
    cut--;
    n = snprintf(out, cap,
                 "%.*s,\n  \"a11y_flicker_reduce\": %u,\n  \"a11y_flashes\": %u,\n"
                 "  \"flight_log\": %u,\n  \"vtx_power_override\": %u,\n"
                 "  \"vtx_power_dbm\": %u,\n  \"vtx_snr_db\": %d\n}\n",
                 (int)cut, core, (unsigned)(st->a11y_flicker_reduce ? 1u : 0u),
                 (unsigned)(st->a11y_flashes ? 1u : 0u),
                 (unsigned)(st->flight_log ? 1u : 0u),
                 (unsigned)(st->vtx.vtx_power_override ? 1u : 0u),
                 (unsigned)st->vtx.vtx_power_dbm, (int)st->vtx.vtx_snr_db);
    if (n < 0 || (size_t)n >= cap)
        return -1;
    if (out_len)
        *out_len = (size_t)n;
    return 0;
}

static void parse_ui_extras(const char *json, app_web_storage_state *st) {
    int v;
    if (!json || !st)
        return;
    if (json_read_int(json, "a11y_flicker_reduce", &v))
        st->a11y_flicker_reduce = (uint8_t)(v ? 1 : 0);
    if (json_read_int(json, "a11y_flashes", &v))
        st->a11y_flashes = (uint8_t)(v ? 1 : 0);
    if (json_read_int(json, "flight_log", &v))
        st->flight_log = (uint8_t)(v ? 1 : 0);
    if (json_read_int(json, "vtx_power_override", &v))
        st->vtx.vtx_power_override = (uint8_t)(v ? 1 : 0);
    if (json_read_int(json, "vtx_power_dbm", &v) && v >= 20 && v <= 40)
        st->vtx.vtx_power_dbm = (uint8_t)v;
    if (json_read_int(json, "vtx_snr_db", &v)) {
        if (v < UI_VTX_SNR_MIN)
            v = UI_VTX_SNR_MIN;
        if (v > UI_VTX_SNR_MAX)
            v = UI_VTX_SNR_MAX;
        st->vtx.vtx_snr_db = (int8_t)v;
    }
    if (st->vtx.vtx_power_override != 1u)
        st->vtx.vtx_power_override = 0u;
}

/* T-218: fuckpv.drone_control.v1 — карта профилей управления + активный id.
 * Существующие ключи fuckpv.ui/graphics/calibration.v1 не затрагиваются. */
static void drone_control_defaults(app_web_storage_state *st) {
    char err[160];
    if (!st)
        return;
    err[0] = '\0';
    /* T-219: поставляемый профиль из встроенного источника (без ФС). */
    if (app_drone_control_load_for_drone(NULL, NULL, "drone_5_freestyle", &st->drones[0],
                                         err, sizeof(err), NULL, 0u) < 0)
        app_drone_control_default_for_drone_id("drone_5_freestyle", &st->drones[0]);
    st->drone_count = 1;
    snprintf(st->active_drone_id, sizeof(st->active_drone_id), "%s", "drone_5_freestyle");
    st->have_drone_control = 0u;
}

int app_web_storage_load_drone_control(app_web_storage_state *st,
                                       const app_web_storage_io *io, char *err, size_t err_cap) {
    char *buf;
    int n;
    int loaded = 0;
    if (!st || !io || !io->get) {
        set_err(err, err_cap, "storage: bad io");
        return -1;
    }
    st->corrupt_drone_control = 0u;
    st->have_drone_control = 0u;
    st->drone_warn[0] = '\0';
    st->drone_count = 0;
    st->active_drone_id[0] = '\0';
    buf = (char *)malloc(65536u);
    if (!buf) {
        set_err(err, err_cap, "storage: out of memory");
        return -1;
    }
    n = load_one(io, APP_WEB_STORAGE_KEY_DRONE_CONTROL, buf, 65536u, err, err_cap);
    if (n < 0) {
        st->errors++;
        st->drone_warn[0] = '\0';
        snprintf(st->drone_warn, sizeof(st->drone_warn), "drone_control read failed");
    } else if (n > 0) {
        char derr[128];
        int count = 0;
        char active[APP_DRONE_CONTROL_ID_MAX];
        active[0] = '\0';
        if (app_drone_control_store_from_json(buf, (size_t)n, st->drones,
                                              APP_DRONE_CONTROL_STORE_MAX, &count, active,
                                              sizeof(active), derr, sizeof(derr)) == 0) {
            st->drone_count = count;
            copy_str_trunc(st->active_drone_id, sizeof(st->active_drone_id),
                           active[0] ? active : st->drones[0].drone_id);
            st->have_drone_control = 1u;
            loaded = 1;
        } else {
            st->corrupt_drone_control = 1u;
            st->errors++;
            snprintf(st->drone_warn, sizeof(st->drone_warn),
                     "drone_control corrupt (%s): defaults used", derr);
        }
    }
    free(buf);
    if (!loaded) {
        drone_control_defaults(st);
        if (n == 0) {
            st->drone_warn[0] = '\0';
            /* отсутствие ключа — штатный дефолт без предупреждения */
        } else if (st->drone_warn[0] == '\0') {
            snprintf(st->drone_warn, sizeof(st->drone_warn),
                     "drone_control unavailable: defaults used");
        }
        if (st->warn[0] == '\0' && st->drone_warn[0] != '\0')
            copy_str_trunc(st->warn, sizeof(st->warn), st->drone_warn);
    }
    return loaded;
}

int app_web_storage_save_drone_control(app_web_storage_state *st,
                                       const app_web_storage_io *io, char *err, size_t err_cap) {
    char *buf;
    size_t len = 0u;
    int rc = 0;
    if (!st || !io || !io->set) {
        set_err(err, err_cap, "storage: bad io");
        return -1;
    }
    if (st->drone_count <= 0) {
        if (st->corrupt_drone_control)
            return 0; /* повреждённый ключ не перезаписывается */
        drone_control_defaults(st);
    }
    if (st->corrupt_drone_control)
        return 0;
    buf = (char *)malloc(65536u);
    if (!buf) {
        set_err(err, err_cap, "storage: out of memory");
        return -1;
    }
    if (app_drone_control_store_to_json(st->drones, st->drone_count, st->active_drone_id, buf,
                                        65536u, &len) != 0) {
        set_err(err, err_cap, "storage: drone_control serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_DRONE_CONTROL, buf, len) == 0) {
        st->saves++;
        st->have_drone_control = 1u;
    } else {
        set_err(err, err_cap, "storage: drone_control write failed (quota?)");
        st->errors++;
        rc = -1;
    }
    free(buf);
    return rc;
}

int app_web_storage_save(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap) {
    char *buf;
    size_t len = 0u;
    int rc = 0;
    if (!st || !io || !io->set) {
        set_err(err, err_cap, "storage: bad io");
        return -1;
    }
    buf = (char *)malloc(65536u);
    if (!buf) {
        set_err(err, err_cap, "storage: out of memory");
        return -1;
    }
    /* T-250: повреждённый ключ не перезаписывается (дефолты в памяти). */
    if (st->corrupt_ui) {
        /* skip: preserve corrupt ui */
    } else if (ui_to_json_extended(st, buf, 65536u, &len) != 0) {
        set_err(err, err_cap, "storage: ui serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_UI, buf, len) == 0) {
        st->saves++;
    } else {
        set_err(err, err_cap, "storage: ui write failed");
        st->errors++;
        rc = -1;
    }
    if (st->corrupt_gfx) {
        /* skip: preserve corrupt graphics */
    } else if (app_web_storage_gfx_to_json(&st->gfx, buf, 65536u, &len) != 0) {
        set_err(err, err_cap, "storage: graphics serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_GFX, buf, len) == 0) {
        st->saves++;
    } else {
        set_err(err, err_cap, "storage: graphics write failed");
        st->errors++;
        rc = -1;
    }
    if (st->corrupt_hid) {
        /* skip: preserve corrupt calibration */
    } else if (app_web_storage_cal_to_json(&st->hid, buf, 65536u, &len) != 0) {
        set_err(err, err_cap, "storage: calibration serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_CAL, buf, len) == 0) {
        st->saves++;
    } else {
        set_err(err, err_cap, "storage: calibration write failed");
        st->errors++;
        rc = -1;
    }
    /* T-255: fuckpv.audio.v1 — повреждённый ключ не перезаписывается. */
    if (st->corrupt_audio) {
        /* skip: preserve corrupt audio */
    } else if (app_web_storage_audio_to_json(&st->audio, buf, 65536u, &len) != 0) {
        set_err(err, err_cap, "storage: audio serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_AUDIO, buf, len) == 0) {
        st->saves++;
        st->have_audio = 1u;
    } else {
        set_err(err, err_cap, "storage: audio write failed");
        st->errors++;
        rc = -1;
    }
    /* T-001: fuckpv.esc.v1 — повреждённый ключ не перезаписывается. */
    if (st->corrupt_esc) {
        /* skip: preserve corrupt esc */
    } else if (app_web_storage_esc_to_json(&st->esc, buf, 65536u, &len) != 0) {
        set_err(err, err_cap, "storage: esc serialize failed");
        st->errors++;
        rc = -1;
    } else if (io->set(io->user, APP_WEB_STORAGE_KEY_ESC, buf, len) == 0) {
        st->saves++;
        st->have_esc = 1u;
    } else {
        set_err(err, err_cap, "storage: esc write failed");
        st->errors++;
        rc = -1;
    }
    free(buf);
    return rc;
}

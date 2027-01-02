/* app_audio.c — T-255/ADR-048 §5: settings_audio.json (format_version 1),
 * валидация/клампы, атомарная запись и зеркало настроек звука. */
#include "app_audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void aa_err(char *err, size_t cap, const char *msg) {
    if (!err || cap == 0u)
        return;
    snprintf(err, cap, "%s", msg ? msg : "");
}

static void aa_copy(char *dst, size_t cap, const char *src) {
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

/* ------------------------------------------------------------- JSON helpers */

static int aa_json_valid(const char *json, size_t len) {
    size_t i;
    int depth = 0;
    int instr = 0;
    int esc = 0;
    int first = 1;
    int last = 0;
    char firstc = 0;
    if (!json || len == 0u)
        return 0;
    for (i = 0u; i < len; i++) {
        char c = json[i];
        if (instr) {
            if (esc)
                esc = 0;
            else if (c == '\\')
                esc = 1;
            else if (c == '"')
                instr = 0;
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
            continue;
        if (first) {
            first = 0;
            firstc = c;
        }
        last = c;
        if (c == '"') {
            instr = 1;
        } else if (c == '{' || c == '[') {
            depth++;
        } else if (c == '}' || c == ']') {
            depth--;
            if (depth < 0)
                return 0;
        }
    }
    return depth == 0 && !instr && firstc == '{' && last == '}';
}

static const char *aa_find_key(const char *json, const char *key) {
    char pat[64];
    const char *p;
    if (!json || !key || snprintf(pat, sizeof(pat), "\"%s\"", key) >= (int)sizeof(pat))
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

static int aa_get_int(const char *json, const char *key, int *out) {
    const char *p = aa_find_key(json, key);
    char *end = NULL;
    long v;
    if (!p || !out || *p == '"' || *p == '{' || *p == '[')
        return 0;
    v = strtol(p, &end, 10);
    if (end == p)
        return 0;
    if (v > 100000 || v < -100000)
        return 0;
    *out = (int)v;
    return 1;
}

static int aa_get_bool(const char *json, const char *key, int *out) {
    const char *p = aa_find_key(json, key);
    char *end = NULL;
    long v;
    if (!p || !out)
        return 0;
    if (strncmp(p, "true", 4) == 0) {
        *out = 1;
        return 1;
    }
    if (strncmp(p, "false", 5) == 0) {
        *out = 0;
        return 1;
    }
    if (*p == '"')
        return 0;
    v = strtol(p, &end, 10);
    if (end == p)
        return 0;
    *out = (v != 0) ? 1 : 0;
    return 1;
}

static int aa_get_str(const char *json, const char *key, char *out, size_t cap) {
    const char *p = aa_find_key(json, key);
    size_t n = 0u;
    if (!p || !out || cap == 0u || *p != '"')
        return 0;
    p++;
    while (*p && *p != '"') {
        char c = *p++;
        if (c == '\\' && *p) {
            char e = *p++;
            c = (e == 'n') ? '\n' : (e == 'r') ? '\r' : (e == 't') ? '\t' : e;
        }
        if (n + 1u < cap)
            out[n++] = c;
    }
    if (*p != '"')
        return 0;
    out[n] = '\0';
    return 1;
}

static int aa_get_object(const char *json, const char *key, char *out, size_t cap) {
    char pat[64];
    const char *p;
    const char *start;
    int depth = 0;
    int instr = 0;
    int esc = 0;
    size_t n;
    if (!json || !key || !out || cap < 2u)
        return 0;
    if (snprintf(pat, sizeof(pat), "\"%s\"", key) >= (int)sizeof(pat))
        return 0;
    p = strstr(json, pat);
    if (!p)
        return 0;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != ':')
        return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p != '{')
        return 0;
    start = p;
    for (; *p; p++) {
        if (instr) {
            if (esc)
                esc = 0;
            else if (*p == '\\')
                esc = 1;
            else if (*p == '"')
                instr = 0;
            continue;
        }
        if (*p == '"') {
            instr = 1;
        } else if (*p == '{') {
            depth++;
        } else if (*p == '}') {
            depth--;
            if (depth == 0) {
                p++;
                break;
            }
        }
    }
    if (depth != 0)
        return 0;
    n = (size_t)(p - start);
    if (n + 1u > cap)
        return 0;
    memcpy(out, start, n);
    out[n] = '\0';
    return 1;
}

/* ------------------------------------------------------------- JSON build */

static const char *aa_profile_name(uint8_t profile) {
    switch (profile) {
    case UI_AUDIO_BEEP_PROFILE_OFF:
        return "off";
    case UI_AUDIO_BEEP_PROFILE_BLHELI_S:
        return "blheli_s";
    default:
        return "bluejay";
    }
}

static const char *aa_quality_name(uint8_t quality) {
    switch (quality) {
    case UI_AUDIO_QUALITY_LOW:
        return "low";
    case UI_AUDIO_QUALITY_MEDIUM:
        return "medium";
    case UI_AUDIO_QUALITY_HIGH:
        return "high";
    default:
        return "auto";
    }
}

static const char *aa_oversampling_name(uint8_t ov) {
    switch (ov) {
    case UI_AUDIO_OVERSAMPLING_X2:
        return "x2";
    case UI_AUDIO_OVERSAMPLING_X4:
        return "x4";
    case UI_AUDIO_OVERSAMPLING_X8:
        return "x8";
    default:
        return "auto";
    }
}

int app_audio_build_json(const ui_audio_settings *s, char *buf, size_t cap, size_t *out_len) {
    ui_audio_settings c;
    int n;
    if (!s || !buf || cap == 0u)
        return -1;
    c = *s;
    ui_audio_clamp(&c);
    n = snprintf(buf, cap,
                 "{\n"
                 "  \"$schema\": \"%s\",\n"
                 "  \"format_version\": %d,\n"
                 "  \"audio\": {\n"
                 "    \"enabled\": %s,\n"
                 "    \"master\": %u,\n"
                 "    \"motors\": %u,\n"
                 "    \"props\": %u,\n"
                 "    \"wind\": %u,\n"
                 "    \"beeps\": %u,\n"
                 "    \"beep_profile\": \"%s\",\n"
                 "    \"quality\": \"%s\",\n"
                 "    \"oversampling\": \"%s\",\n"
                 "    \"mute_unfocused\": %s\n"
                 "  }\n"
                 "}\n",
                 APP_AUDIO_SCHEMA, APP_AUDIO_FORMAT_VERSION, c.enabled ? "true" : "false",
                 (unsigned)c.master, (unsigned)c.motors, (unsigned)c.props, (unsigned)c.wind,
                 (unsigned)c.beeps, aa_profile_name(c.beep_profile), aa_quality_name(c.quality),
                 aa_oversampling_name(c.oversampling), c.mute_unfocused ? "true" : "false");
    if (n < 0 || (size_t)n >= cap)
        return -1;
    if (out_len)
        *out_len = (size_t)n;
    return 0;
}

/* ------------------------------------------------------------- JSON parse */

static uint8_t aa_parse_pct(int v) {
    if (v < 0)
        return 0u;
    if (v > 255)
        return 255u;
    return (uint8_t)v;
}

static uint8_t aa_parse_profile(const char *src) {
    char str[32];
    int v;
    if (aa_get_str(src, "beep_profile", str, sizeof(str))) {
        if (strcmp(str, "bluejay") == 0 || strcmp(str, "bluejay_melody") == 0 ||
            strcmp(str, "melody") == 0)
            return (uint8_t)UI_AUDIO_BEEP_PROFILE_BLUEJAY;
        if (strcmp(str, "blheli_s") == 0 || strcmp(str, "blheli-s") == 0 ||
            strcmp(str, "blheli_s_classic") == 0 || strcmp(str, "classic") == 0)
            return (uint8_t)UI_AUDIO_BEEP_PROFILE_BLHELI_S;
        if (strcmp(str, "off") == 0 || strcmp(str, "none") == 0)
            return (uint8_t)UI_AUDIO_BEEP_PROFILE_OFF;
        return (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
    }
    if (aa_get_int(src, "beep_profile", &v) && v >= 0 && v < (int)UI_AUDIO_BEEP_PROFILE_COUNT)
        return (uint8_t)v;
    return (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT;
}

static uint8_t aa_parse_quality(const char *src) {
    char str[32];
    int v;
    if (aa_get_str(src, "quality", str, sizeof(str))) {
        if (strcmp(str, "auto") == 0)
            return (uint8_t)UI_AUDIO_QUALITY_AUTO;
        if (strcmp(str, "low") == 0)
            return (uint8_t)UI_AUDIO_QUALITY_LOW;
        if (strcmp(str, "medium") == 0 || strcmp(str, "med") == 0)
            return (uint8_t)UI_AUDIO_QUALITY_MEDIUM;
        if (strcmp(str, "high") == 0)
            return (uint8_t)UI_AUDIO_QUALITY_HIGH;
        return (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
    }
    if (aa_get_int(src, "quality", &v) && v >= 0 && v < (int)UI_AUDIO_QUALITY_COUNT)
        return (uint8_t)v;
    return (uint8_t)UI_AUDIO_QUALITY_DEFAULT;
}

static uint8_t aa_parse_oversampling(const char *src) {
    char str[32];
    int v;
    if (aa_get_str(src, "oversampling", str, sizeof(str))) {
        if (strcmp(str, "auto") == 0)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_AUTO;
        if (strcmp(str, "x2") == 0 || strcmp(str, "2") == 0 ||
            strcmp(str, "2x") == 0)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X2;
        if (strcmp(str, "x4") == 0 || strcmp(str, "4") == 0 ||
            strcmp(str, "4x") == 0)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X4;
        if (strcmp(str, "x8") == 0 || strcmp(str, "8") == 0 ||
            strcmp(str, "8x") == 0)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X8;
        return (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
    }
    /* Legacy/external numeric form: 0 auto, 2/4/8 factor, 1/2/3 UI-индексы
     * неоднозначны — принимаем только 0/2/4/8 как факторы и 1..3 как индексы
     * (кроме 2 = X2 по фактору совпадает с индексом X4? нет: 2 = x2, 4 = x4,
     * 8 = x8; 1/3 => auto как неизвестное). */
    if (aa_get_int(src, "oversampling", &v)) {
        if (v == 0)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_AUTO;
        if (v == 2)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X2;
        if (v == 4)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X4;
        if (v == 8)
            return (uint8_t)UI_AUDIO_OVERSAMPLING_X8;
        return (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
    }
    return (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT;
}

int app_audio_parse_json(const char *json, ui_audio_settings *out, char *err, size_t cap) {
    ui_audio_settings s;
    char obj[4096];
    const char *src;
    size_t len;
    int v;
    if (!json || !out) {
        aa_err(err, cap, "invalid arguments");
        return -1;
    }
    len = strlen(json);
    if (len == 0u || len > 256u * 1024u || !aa_json_valid(json, len)) {
        aa_err(err, cap, "malformed JSON");
        return -1;
    }
    if (aa_get_int(json, "format_version", &v) && v != APP_AUDIO_FORMAT_VERSION) {
        aa_err(err, cap, "unsupported format_version");
        return -1;
    }
    ui_audio_defaults(&s);
    src = json;
    if (strstr(json, "\"audio\"") != NULL) {
        if (!aa_get_object(json, "audio", obj, sizeof(obj))) {
            aa_err(err, cap, "malformed audio object");
            return -1;
        }
        src = obj;
    }
    if (aa_get_bool(src, "enabled", &v))
        s.enabled = (uint8_t)(v ? 1 : 0);
    if (aa_get_int(src, "master", &v))
        s.master = aa_parse_pct(v);
    {
        /* T-262/ADR-049 §4: motors/props; старый ключ rotors — fallback для
         * обоих, если новых ключей нет (или отсутствует один из них). */
        int v_rotors = 0;
        int has_rotors = aa_get_int(src, "rotors", &v_rotors);
        if (aa_get_int(src, "motors", &v))
            s.motors = aa_parse_pct(v);
        else if (has_rotors)
            s.motors = aa_parse_pct(v_rotors);
        if (aa_get_int(src, "props", &v))
            s.props = aa_parse_pct(v);
        else if (has_rotors)
            s.props = aa_parse_pct(v_rotors);
    }
    if (aa_get_int(src, "wind", &v))
        s.wind = aa_parse_pct(v);
    if (aa_get_int(src, "beeps", &v))
        s.beeps = aa_parse_pct(v);
    if (aa_find_key(src, "beep_profile") != NULL)
        s.beep_profile = aa_parse_profile(src);
    if (aa_find_key(src, "quality") != NULL)
        s.quality = aa_parse_quality(src);
    if (aa_find_key(src, "oversampling") != NULL)
        s.oversampling = aa_parse_oversampling(src);
    if (aa_get_bool(src, "mute_unfocused", &v))
        s.mute_unfocused = (uint8_t)(v ? 1 : 0);
    ui_audio_clamp(&s);
    *out = s;
    return 0;
}

/* ------------------------------------------------------------------- file */

static uint8_t *aa_read_file(const char *path, size_t *out_len) {
    FILE *f;
    long sz;
    uint8_t *buf;
    size_t rd;
    if (!path || !path[0])
        return NULL;
    f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz < 0 || sz > 256 * 1024 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)sz + 1u);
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
    buf[sz] = 0u;
    if (out_len)
        *out_len = (size_t)sz;
    return buf;
}

static int aa_write_atomic(const char *path, const char *data, size_t len) {
    char tmp[1100];
    FILE *f;
    if (!path || !path[0] || strlen(path) + 5u >= sizeof(tmp))
        return -1;
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f)
        return -1;
    if (fwrite(data, 1u, len, f) != len) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    remove(path);
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

int app_audio_save_file(const ui_audio_settings *s, const char *path, char *err, size_t cap) {
    char buf[2048];
    size_t len = 0u;
    if (!s || !path || !path[0]) {
        aa_err(err, cap, "audio: empty path");
        return -1;
    }
    if (app_audio_build_json(s, buf, sizeof(buf), &len) != 0) {
        aa_err(err, cap, "audio: JSON too large");
        return -1;
    }
    if (aa_write_atomic(path, buf, len) != 0) {
        aa_err(err, cap, "cannot write settings_audio.json");
        return -1;
    }
    return 0;
}

int app_audio_load_file(ui_audio_settings *out, const char *path, char *warn, size_t cap) {
    uint8_t *buf;
    size_t len = 0u;
    ui_audio_settings tmp;
    char err[128];
    if (!out)
        return -1;
    ui_audio_defaults(out);
    buf = aa_read_file(path, &len);
    if (!buf)
        return 0;
    err[0] = '\0';
    if (app_audio_parse_json((const char *)buf, &tmp, err, sizeof(err)) != 0) {
        if (warn && cap > 0u)
            snprintf(warn, cap, "settings_audio.json: %s; defaults in memory (file kept)", err);
        free(buf);
        return -1;
    }
    free(buf);
    *out = tmp;
    if (warn && cap > 0u)
        warn[0] = '\0';
    return 1;
}

/* ------------------------------------------------------------------ state */

void app_audio_init(app_audio_state *as, const char *path, int disabled) {
    if (!as)
        return;
    memset(as, 0, sizeof(*as));
    ui_audio_defaults(&as->s);
    if (path)
        aa_copy(as->path, sizeof(as->path), path);
    as->disabled = disabled ? 1 : 0;
}

void app_audio_set_callback(app_audio_state *as, app_audio_change_fn fn, void *user) {
    if (!as)
        return;
    as->on_change = fn;
    as->user = user;
}

const ui_audio_settings *app_audio_get(const app_audio_state *as) {
    static const ui_audio_settings def = {1u, (uint8_t)UI_AUDIO_MASTER_DEFAULT,
                                          (uint8_t)UI_AUDIO_MOTORS_DEFAULT,
                                          (uint8_t)UI_AUDIO_PROPS_DEFAULT,
                                          (uint8_t)UI_AUDIO_WIND_DEFAULT,
                                          (uint8_t)UI_AUDIO_BEEPS_DEFAULT,
                                          (uint8_t)UI_AUDIO_BEEP_PROFILE_DEFAULT,
                                          (uint8_t)UI_AUDIO_QUALITY_DEFAULT, 1u,
                                          (uint8_t)UI_AUDIO_OVERSAMPLING_DEFAULT};
    return as ? &as->s : &def;
}

int app_audio_set(app_audio_state *as, const ui_audio_settings *in) {
    ui_audio_settings next;
    if (!as || !in)
        return 0;
    next = *in;
    ui_audio_clamp(&next);
    if (memcmp(&as->s, &next, sizeof(next)) == 0)
        return 0;
    as->s = next;
    as->dirty = 1;
    as->rev++;
    if (as->on_change)
        as->on_change(as->user, &as->s);
    return 1;
}

int app_audio_step_field(app_audio_state *as, uint8_t field, int dir) {
    ui_audio_settings next;
    if (!as || field >= (uint8_t)UI_AUDIO_FIELD_COUNT || dir == 0)
        return 0;
    next = as->s;
    if (!ui_audio_step_value(&next, field, dir))
        return 0;
    return app_audio_set(as, &next);
}

int app_audio_load(app_audio_state *as, char *err, size_t cap) {
    ui_audio_settings tmp;
    char warn[256];
    int rc;
    if (!as)
        return -1;
    if (err && cap > 0u)
        err[0] = '\0';
    as->warn[0] = '\0';
    as->dirty = 0;
    if (as->disabled) {
        ui_audio_defaults(&as->s);
        as->loaded = 0;
        as->corrupt = 0;
        as->rev++;
        return 0;
    }
    warn[0] = '\0';
    rc = app_audio_load_file(&tmp, as->path, warn, sizeof(warn));
    if (rc > 0) {
        as->s = tmp;
        as->loaded = 1;
        as->corrupt = 0;
        as->rev++;
        if (as->on_change)
            as->on_change(as->user, &as->s);
        return 1;
    }
    ui_audio_defaults(&as->s);
    as->loaded = 0;
    as->rev++;
    if (rc < 0) {
        as->corrupt = 1;
        aa_copy(as->warn, sizeof(as->warn), warn[0] ? warn : "settings_audio.json: corrupt");
        if (err && cap > 0u)
            aa_copy(err, cap, as->warn);
        return -1;
    }
    as->corrupt = 0;
    return 0;
}

int app_audio_save(app_audio_state *as, char *err, size_t cap) {
    if (!as)
        return -1;
    if (as->disabled)
        return 0;
    if (!as->path[0]) {
        aa_err(err, cap, "audio: empty path");
        return -1;
    }
    if (as->corrupt && !as->dirty)
        return 0; /* битый файл не перезаписываем без явного изменения */
    if (app_audio_save_file(&as->s, as->path, err, cap) != 0)
        return -1;
    as->saves++;
    as->loaded = 1;
    as->corrupt = 0;
    as->dirty = 0;
    return 0;
}

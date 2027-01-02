/* app_drone_control.c — T-218/ADR-047: per-drone профиль управления BF 4.5.1. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_drone_control.h"

#include "fc_sitl_ext.h"
#include "fc_parity_bf_defaults.h"
#include "drone_control_shipped_data.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <direct.h>
#include <windows.h>
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#endif

/* ============================== helpers ================================== */

static void set_err(char *err, size_t cap, const char *msg) {
    if (!err || cap == 0u)
        return;
    snprintf(err, cap, "%s", msg ? msg : "");
}

/* Безопасно копирует prefix + detail с обрезкой по размеру dst (без
 * -Wformat-truncation при известном размере detail). */
static void copy_err_prefix(char *dst, size_t cap, const char *prefix, const char *detail) {
    size_t pn;
    size_t dn;
    if (!dst || cap == 0u)
        return;
    if (!prefix)
        prefix = "";
    if (!detail)
        detail = "";
    pn = strlen(prefix);
    if (pn >= cap)
        pn = cap - 1u;
    memcpy(dst, prefix, pn);
    dn = strlen(detail);
    if (dn > cap - 1u - pn)
        dn = cap - 1u - pn;
    memcpy(dst + pn, detail, dn);
    dst[pn + dn] = '\0';
}

static int appendf(char *buf, size_t cap, size_t *pos, const char *fmt, ...) {
    va_list ap;
    int n;
    if (!buf || !pos || *pos >= cap)
        return -1;
    va_start(ap, fmt);
    n = vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos)
        return -1;
    *pos += (size_t)n;
    return 0;
}

static int append_json_str(char *buf, size_t cap, size_t *pos, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    if (appendf(buf, cap, pos, "\"") != 0)
        return -1;
    while (*p) {
        unsigned char c = *p++;
        if (c == '"' || c == '\\') {
            if (appendf(buf, cap, pos, "\\%c", (char)c) != 0)
                return -1;
        } else if (c == '\n') {
            if (appendf(buf, cap, pos, "\\n") != 0)
                return -1;
        } else if (c == '\r') {
            if (appendf(buf, cap, pos, "\\r") != 0)
                return -1;
        } else if (c == '\t') {
            if (appendf(buf, cap, pos, "\\t") != 0)
                return -1;
        } else if (c < 0x20u) {
            if (appendf(buf, cap, pos, "\\u%04x", (unsigned)c) != 0)
                return -1;
        } else if (appendf(buf, cap, pos, "%c", (char)c) != 0) {
            return -1;
        }
    }
    return appendf(buf, cap, pos, "\"");
}

static int iround(float v) {
    return (int)(v >= 0.0f ? v + 0.5f : v - 0.5f);
}

/* ============================== JSON scan ================================ */

static const char *js_skip_ws(const char *p, const char *end) {
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static const char *js_skip_string(const char *p, const char *end) {
    if (p >= end || *p != '"')
        return NULL;
    p++;
    while (p < end) {
        if (*p == '\\') {
            p += 2;
            if (p > end)
                return NULL;
        } else if (*p == '"') {
            return p + 1;
        } else if ((unsigned char)*p < 0x20u) {
            return NULL;
        } else {
            p++;
        }
    }
    return NULL;
}

static const char *js_skip_number(const char *p, const char *end) {
    const char *s = p;
    if (p < end && *p == '-')
        p++;
    if (p >= end || !isdigit((unsigned char)*p))
        return NULL;
    if (*p == '0') {
        p++;
    } else {
        while (p < end && isdigit((unsigned char)*p))
            p++;
    }
    if (p < end && *p == '.') {
        p++;
        if (p >= end || !isdigit((unsigned char)*p))
            return NULL;
        while (p < end && isdigit((unsigned char)*p))
            p++;
    }
    if (p < end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < end && (*p == '+' || *p == '-'))
            p++;
        if (p >= end || !isdigit((unsigned char)*p))
            return NULL;
        while (p < end && isdigit((unsigned char)*p))
            p++;
    }
    return p > s ? p : NULL;
}

static const char *js_skip_value(const char *p, const char *end, int depth) {
    p = js_skip_ws(p, end);
    if (p >= end || depth > 32)
        return NULL;
    if (*p == '"')
        return js_skip_string(p, end);
    if (*p == '{' || *p == '[') {
        const char open = *p;
        const char close = open == '{' ? '}' : ']';
        p++;
        p = js_skip_ws(p, end);
        if (p < end && *p == close)
            return p + 1;
        for (;;) {
            if (open == '{') {
                p = js_skip_ws(p, end);
                p = js_skip_string(p, end);
                if (!p)
                    return NULL;
                p = js_skip_ws(p, end);
                if (p >= end || *p != ':')
                    return NULL;
                p++;
            }
            p = js_skip_value(p, end, depth + 1);
            if (!p)
                return NULL;
            p = js_skip_ws(p, end);
            if (p >= end)
                return NULL;
            if (*p == ',') {
                p++;
                continue;
            }
            if (*p == close)
                return p + 1;
            return NULL;
        }
    }
    if (*p == 't' && (size_t)(end - p) >= 4u && memcmp(p, "true", 4u) == 0)
        return p + 4;
    if (*p == 'f' && (size_t)(end - p) >= 5u && memcmp(p, "false", 5u) == 0)
        return p + 5;
    if (*p == 'n' && (size_t)(end - p) >= 4u && memcmp(p, "null", 4u) == 0)
        return p + 4;
    return js_skip_number(p, end);
}

static int js_parse_string_dec(const char **pp, const char *end, char *out, size_t cap) {
    const char *p = *pp;
    size_t n = 0u;
    if (!p || p >= end || *p != '"')
        return 0;
    p++;
    while (p < end && *p != '"') {
        char c = *p++;
        if (c == '\\') {
            if (p >= end)
                return 0;
            char e = *p++;
            switch (e) {
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case 'u':
                if (p + 4 > end)
                    return 0;
                p += 4;
                c = '?';
                break;
            default:
                return 0;
            }
        }
        if (out && cap > 0u && n + 1u < cap)
            out[n++] = c;
    }
    if (p >= end || *p != '"')
        return 0;
    if (out && cap > 0u)
        out[n] = '\0';
    *pp = p + 1;
    return 1;
}

typedef struct {
    const char *p;
    const char *end;
} jobj_it;

static int jobj_begin(const char *obj, const char *end, jobj_it *it) {
    const char *p = js_skip_ws(obj, end);
    if (p >= end || *p != '{')
        return -1;
    it->p = p + 1;
    it->end = end;
    return 0;
}

/* 1 — member, 0 — конец объекта, -1 — ошибка. */
static int jobj_next(jobj_it *it, char *key, size_t keycap, const char **vs, const char **ve) {
    const char *p = js_skip_ws(it->p, it->end);
    if (p >= it->end)
        return 0;
    if (*p == '}') {
        it->p = p + 1;
        return 0;
    }
    if (*p != '"')
        return -1;
    if (!js_parse_string_dec(&p, it->end, key, keycap))
        return -1;
    p = js_skip_ws(p, it->end);
    if (p >= it->end || *p != ':')
        return -1;
    p++;
    p = js_skip_ws(p, it->end);
    {
        const char *e = js_skip_value(p, it->end, 0);
        if (!e)
            return -1;
        if (vs)
            *vs = p;
        if (ve)
            *ve = e;
        p = js_skip_ws(e, it->end);
        if (p < it->end && *p == ',') {
            it->p = p + 1;
            return 1;
        }
        if (p < it->end && *p == '}') {
            it->p = p + 1;
            return 1;
        }
        return -1;
    }
}

static int span_int(const char *s, const char *e, int *out) {
    char buf[32];
    size_t n;
    char *endp = NULL;
    long v;
    s = js_skip_ws(s, e);
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n'))
        e--;
    n = (size_t)(e - s);
    if (n == 0u || n >= sizeof(buf))
        return 0;
    if (s[0] == '"')
        return 0;
    memcpy(buf, s, n);
    buf[n] = '\0';
    v = strtol(buf, &endp, 10);
    if (!endp || *endp != '\0')
        return 0;
    if (v < -1000000L || v > 1000000L)
        return 0;
    *out = (int)v;
    return 1;
}

static int span_bool(const char *s, const char *e, int *out) {
    s = js_skip_ws(s, e);
    if ((size_t)(e - s) >= 4u && memcmp(s, "true", 4u) == 0) {
        *out = 1;
        return 1;
    }
    if ((size_t)(e - s) >= 5u && memcmp(s, "false", 5u) == 0) {
        *out = 0;
        return 1;
    }
    return span_int(s, e, out) && (*out == 0 || *out == 1);
}

static int span_str(const char *s, const char *e, char *out, size_t cap) {
    s = js_skip_ws(s, e);
    if (!js_parse_string_dec(&s, e, out, cap))
        return 0;
    return 1;
}

static int span_int_array3(const char *s, const char *e, int out[3]) {
    const char *p = js_skip_ws(s, e);
    int i;
    if (p >= e || *p != '[')
        return 0;
    p++;
    for (i = 0; i < 3; i++) {
        const char *v = js_skip_ws(p, e);
        const char *ve = js_skip_value(v, e, 0);
        if (!ve || !span_int(v, ve, &out[i]))
            return 0;
        p = js_skip_ws(ve, e);
        if (i < 2) {
            if (p >= e || *p != ',')
                return 0;
            p++;
        }
    }
    p = js_skip_ws(p, e);
    if (p >= e || *p != ']')
        return 0;
    p++;
    p = js_skip_ws(p, e);
    return p == e;
}

static int warn_add(char *warn, size_t cap, const char *key) {
    size_t n;
    if (!warn || cap == 0u)
        return 0;
    n = strlen(warn);
    if (n + 1u < cap)
        snprintf(warn + n, cap - n, "%sunknown key: %s", n ? "; " : "", key);
    return 1;
}

static int find_member_in(const char *obj_start, const char *obj_end, const char *key,
                          const char **vs, const char **ve) {
    jobj_it it;
    char k[96];
    if (jobj_begin(obj_start, obj_end, &it) != 0)
        return 0;
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), vs, ve);
        if (r <= 0)
            return 0;
        if (strcmp(k, key) == 0)
            return 1;
    }
}

static int parse_enum_relax(const char *s, int *out) {
    if (strcmp(s, "OFF") == 0) *out = 0;
    else if (strcmp(s, "RP") == 0) *out = 1;
    else if (strcmp(s, "RP_INC") == 0) *out = 2;
    else if (strcmp(s, "RPY") == 0) *out = 3;
    else if (strcmp(s, "RPY_INC") == 0) *out = 4;
    else return 0;
    return 1;
}

static const char *relax_name(int v) {
    static const char *names[5] = {"OFF", "RP", "RP_INC", "RPY", "RPY_INC"};
    return (v >= 0 && v < 5) ? names[v] : "RP";
}

/* ============================== schema =================================== */

int app_drone_control_class_for_drone_id(const char *drone_id, const char *class_name) {
    const char *s = drone_id ? drone_id : "";
    const char *cls = class_name ? class_name : "";
    if (strstr(s, "tinywhoop") || strstr(cls, "tinywhoop") || strstr(cls, "75mm"))
        return FC_DRONE_CLASS_TINYWHOOP;
    if (strstr(s, "drone_3") || strstr(cls, "3in"))
        return FC_DRONE_CLASS_3IN;
    if (strstr(s, "5_racing") || strstr(s, "5racing") || strstr(cls, "5in_racing") ||
        strstr(cls, "5in racing"))
        return FC_DRONE_CLASS_5IN_RACING;
    if (strstr(s, "7_racing") || strstr(s, "7racing") || strstr(cls, "7in_racing") ||
        strstr(cls, "7in racing"))
        return FC_DRONE_CLASS_7IN_RACING;
    if (strstr(s, "drone_7") || strstr(cls, "7in"))
        return FC_DRONE_CLASS_7IN;
    return FC_DRONE_CLASS_5IN;
}

void app_drone_control_from_cfg(const bf_host_parity_cfg *cfg, app_drone_control_profile *out) {
    app_drone_control_profile p;
    if (!out)
        return;
    memset(&p, 0, sizeof(p));
    p.profile_version = APP_DRONE_CONTROL_FORMAT_VERSION;
    if (!cfg) {
        *out = p;
        return;
    }
    p.rates_type = cfg->rates_type;
    for (int i = 0; i < 3; i++) {
        p.rc_rate[i] = iround(cfg->rc_rate[i]);
        p.rate[i] = iround(cfg->rate[i]);
        p.expo[i] = iround(cfg->expo[i]);
        p.rate_limit[i] = iround(cfg->rate_limit[i]);
        p.p[i] = iround(cfg->pid_p[i]);
        p.i[i] = iround(cfg->pid_i[i]);
        p.d[i] = iround(cfg->pid_d[i]);
        p.f[i] = iround(cfg->pid_ff[i]);
        p.d_min[i] = iround(cfg->d_min[i]);
    }
    p.d_min_gain = iround(cfg->d_min_gain);
    p.d_min_advance = iround(cfg->d_min_advance);
    p.iterm_relax = cfg->iterm_relax;
    p.iterm_relax_type = cfg->iterm_relax_type;
    p.iterm_relax_cutoff_hz = iround(cfg->iterm_relax_cutoff_hz);
    p.tpa_mode = cfg->tpa_mode;
    p.tpa_rate_pct = iround(cfg->tpa_rate_pct);
    p.tpa_breakpoint_us = iround(cfg->tpa_breakpoint_us);
    p.tpa_low_rate_pct = iround(cfg->tpa_low_rate_pct);
    p.tpa_low_breakpoint_us = iround(cfg->tpa_low_breakpoint_us);
    p.tpa_low_always = cfg->tpa_low_always ? 1 : 0;
    p.anti_gravity = (cfg->anti_gravity == BF_PARITY_FLAG_OFF) ? 0 : 1;
    p.anti_gravity_gain = iround(cfg->anti_gravity_gain);
    p.anti_gravity_cutoff_hz = iround(cfg->anti_gravity_cutoff_hz);
    p.anti_gravity_p_gain = iround(cfg->anti_gravity_p_gain);
    p.feedforward_smooth_pct = iround(cfg->feedforward_smooth_pct);
    p.feedforward_jitter = iround(cfg->feedforward_jitter);
    p.feedforward_boost = iround(cfg->feedforward_boost);
    p.feedforward_max_rate_pct = iround(cfg->feedforward_max_rate_pct);
    p.throttle_boost = (cfg->throttle_boost == BF_PARITY_FLAG_OFF) ? 0 : 1;
    p.throttle_boost_pct = iround(cfg->throttle_boost_pct);
    p.throttle_boost_cutoff_hz = iround(cfg->throttle_boost_cutoff_hz);
    p.pid_sum_limit = iround(cfg->pid_sum_limit);
    p.pid_sum_limit_yaw = iround(cfg->pid_sum_limit_yaw);
    p.iterm_limit = iround(cfg->iterm_limit);
    p.iterm_windup_pct = iround(cfg->iterm_windup_pct);
    p.yaw_lpf_hz = iround(cfg->yaw_lpf_hz);
    p.vbat_sag_compensation = iround(cfg->sag_compensation);
    p.dyn_lpf = (cfg->dyn_lpf == BF_PARITY_FLAG_OFF) ? 0 : 1;
    p.gyro_lpf_min_hz = iround(cfg->gyro_lpf_min_hz);
    p.gyro_lpf_max_hz = iround(cfg->gyro_lpf_max_hz);
    p.gyro_lpf_expo = iround(cfg->gyro_lpf_expo);
    p.gyro_lpf2_hz = iround(cfg->gyro_lpf2_hz);
    p.dterm_lpf_min_hz = iround(cfg->dterm_lpf_min_hz);
    p.dterm_lpf_max_hz = iround(cfg->dterm_lpf_max_hz);
    p.dterm_lpf_expo = iround(cfg->dterm_lpf_expo);
    p.dterm_lpf2_hz = iround(cfg->dterm_lpf2_hz);
    p.use_d_min = (cfg->use_d_min == BF_PARITY_FLAG_OFF) ? 0 : 1;
    p.minthrottle_us = iround(cfg->minthrottle_us);
    p.maxthrottle_us = iround(cfg->maxthrottle_us);
    p.mincommand_us = iround(cfg->mincommand_us);
    *out = p;
}

void app_drone_control_default_for_class(int class_id, const char *drone_id, const char *name,
                                         app_drone_control_profile *out) {
    bf_host_parity_cfg cfg = bf_host_parity_default_for_class(class_id);
    app_drone_control_profile p;
    if (!out)
        return;
    app_drone_control_from_cfg(&cfg, &p);
    p.profile_version = APP_DRONE_CONTROL_FORMAT_VERSION;
    p.rates_type = 0;
    if (drone_id)
        snprintf(p.drone_id, sizeof(p.drone_id), "%s", drone_id);
    if (name)
        snprintf(p.name, sizeof(p.name), "%s", name);
    const char *cls = class_id == FC_DRONE_CLASS_TINYWHOOP   ? "tinywhoop_75"
                      : class_id == FC_DRONE_CLASS_3IN        ? "3in"
                      : class_id == FC_DRONE_CLASS_5IN_RACING ? "5in_racing"
                      : class_id == FC_DRONE_CLASS_7IN_RACING ? "7in_racing"
                      : class_id == FC_DRONE_CLASS_7IN        ? "7in"
                                                              : "5in_freestyle";
    snprintf(p.class_name, sizeof(p.class_name), "%s", cls);
    snprintf(p.source, sizeof(p.source), "%s", "preset");
    *out = p;
}

void app_drone_control_default_for_drone_id(const char *drone_id, app_drone_control_profile *out) {
    int cls = app_drone_control_class_for_drone_id(drone_id, NULL);
    const char *name = drone_id ? drone_id : "drone_5_freestyle";
    if (drone_id && strcmp(drone_id, "drone_3_cinewhoop") == 0) name = "3\" Cinewhoop";
    else if (drone_id && strcmp(drone_id, "drone_5_freestyle") == 0) name = "5\" Freestyle";
    else if (drone_id && strcmp(drone_id, "drone_5_racing") == 0) name = "5\" Racing";
    else if (drone_id && strcmp(drone_id, "drone_7_longrange") == 0) name = "7\" Long-Range";
    else if (drone_id && strcmp(drone_id, "drone_7_racing") == 0) name = "7\" Racing";
    else if (drone_id && strcmp(drone_id, "drone_tinywhoop_75") == 0) name = "Tinywhoop 75";
    app_drone_control_default_for_class(cls, drone_id, name, out);
}

int app_drone_control_validate(const app_drone_control_profile *p, char *err, size_t err_cap) {
    int i;
    if (err && err_cap)
        err[0] = '\0';
    if (!p) {
        set_err(err, err_cap, "profile is NULL");
        return -1;
    }
#define CHK(c, m) do { if (!(c)) { set_err(err, err_cap, m); return -1; } } while (0)
#define RNG(v, lo, hi, m) CHK((v) >= (lo) && (v) <= (hi), m)
    CHK(p->drone_id[0] != '\0', "drone_id is required");
    for (size_t k = 0; p->drone_id[k]; k++) {
        unsigned char c = (unsigned char)p->drone_id[k];
        CHK(((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) || c == '_' || c == '-' || c == '.', "drone_id has invalid characters");
    }
    CHK(p->rates_type == 0, "rates_type must be ACTUAL");
    for (i = 0; i < 3; i++) {
        RNG(p->rc_rate[i], 1, 100, "rc_rate out of range (1..100)");
        RNG(p->rate[i], 0, 200, "rate out of range (0..200)");
        RNG(p->expo[i], 0, 100, "expo out of range (0..100)");
        RNG(p->rate_limit[i], 200, 1998, "rate_limit out of range (200..1998)");
        RNG(p->p[i], 0, 255, "pid P out of range (0..255)");
        RNG(p->i[i], 0, 255, "pid I out of range (0..255)");
        RNG(p->d[i], 0, 255, "pid D out of range (0..255)");
        RNG(p->f[i], 0, 2000, "pid F out of range (0..2000)");
        RNG(p->d_min[i], 0, 255, "d_min out of range (0..255)");
        if (p->d_min[i] > p->d[i]) {
            set_err(err, err_cap, "d_min must be <= pid D (BF resets d_min>D to 0)");
            return -1;
        }
    }
    RNG(p->d_min_gain, 0, 255, "d_min_gain out of range");
    RNG(p->d_min_advance, 0, 200, "d_min_advance out of range");
    RNG(p->iterm_relax, 0, 4, "iterm_relax out of range");
    RNG(p->iterm_relax_type, 0, 1, "iterm_relax_type out of range");
    RNG(p->iterm_relax_cutoff_hz, 1, 200, "iterm_relax_cutoff_hz out of range");
    RNG(p->tpa_mode, 0, 1, "tpa_mode out of range");
    RNG(p->tpa_rate_pct, 0, 100, "tpa_rate_pct out of range");
    RNG(p->tpa_breakpoint_us, 1000, 2000, "tpa_breakpoint_us out of range");
    RNG(p->tpa_low_rate_pct, 0, 100, "tpa_low_rate_pct out of range");
    RNG(p->tpa_low_breakpoint_us, 1000, 2000, "tpa_low_breakpoint_us out of range");
    RNG(p->tpa_low_always, 0, 1, "tpa_low_always out of range");
    RNG(p->anti_gravity, 0, 1, "anti_gravity out of range");
    RNG(p->anti_gravity_gain, 0, 255, "anti_gravity_gain out of range");
    RNG(p->anti_gravity_cutoff_hz, 1, 200, "anti_gravity_cutoff_hz out of range");
    RNG(p->anti_gravity_p_gain, 0, 255, "anti_gravity_p_gain out of range");
    RNG(p->feedforward_smooth_pct, 0, 100, "feedforward_smooth_pct out of range");
    RNG(p->feedforward_jitter, 0, 100, "feedforward_jitter out of range");
    RNG(p->feedforward_boost, 0, 100, "feedforward_boost out of range");
    RNG(p->feedforward_max_rate_pct, 0, 100, "feedforward_max_rate_pct out of range");
    RNG(p->throttle_boost, 0, 1, "throttle_boost out of range");
    RNG(p->throttle_boost_pct, 0, 100, "throttle_boost_pct out of range");
    RNG(p->throttle_boost_cutoff_hz, 1, 200, "throttle_boost_cutoff_hz out of range");
    RNG(p->pid_sum_limit, 1, 2000, "pid_sum_limit out of range");
    RNG(p->pid_sum_limit_yaw, 1, 2000, "pid_sum_limit_yaw out of range");
    RNG(p->iterm_limit, 0, 2000, "iterm_limit out of range");
    RNG(p->iterm_windup_pct, 0, 99, "iterm_windup_pct out of range");
    RNG(p->yaw_lpf_hz, 0, 1000, "yaw_lpf_hz out of range");
    RNG(p->vbat_sag_compensation, 0, 100, "vbat_sag_compensation out of range");
    RNG(p->dyn_lpf, 0, 1, "dyn_lpf out of range");
    RNG(p->gyro_lpf_min_hz, p->dyn_lpf ? 10 : 0, 2000, "gyro_lpf_min_hz out of range");
    RNG(p->gyro_lpf_max_hz, p->dyn_lpf ? p->gyro_lpf_min_hz : 0, 3000,
        "gyro_lpf_max_hz out of range");
    RNG(p->gyro_lpf_expo, 0, 100, "gyro_lpf_expo out of range");
    RNG(p->gyro_lpf2_hz, 0, 3000, "gyro_lpf2_hz out of range");
    RNG(p->dterm_lpf_min_hz, p->dyn_lpf ? 10 : 0, 2000, "dterm_lpf_min_hz out of range");
    RNG(p->dterm_lpf_max_hz, p->dyn_lpf ? p->dterm_lpf_min_hz : 0, 3000,
        "dterm_lpf_max_hz out of range");
    RNG(p->dterm_lpf_expo, 0, 100, "dterm_lpf_expo out of range");
    RNG(p->dterm_lpf2_hz, 0, 3000, "dterm_lpf2_hz out of range");
    RNG(p->use_d_min, 0, 1, "use_d_min out of range");
    RNG(p->minthrottle_us, 1000, 2000, "minthrottle_us out of range");
    RNG(p->maxthrottle_us, p->minthrottle_us, 2000, "maxthrottle_us out of range");
    RNG(p->mincommand_us, 900, p->minthrottle_us, "mincommand_us out of range");
#undef RNG
#undef CHK
    return 0;
}

int app_drone_control_to_cfg(const app_drone_control_profile *p, bf_host_parity_cfg *out) {
    bf_host_parity_cfg c;
    int cls;
    if (!p || !out)
        return -1;
    cls = app_drone_control_class_for_drone_id(p->drone_id, p->class_name);
    c = bf_host_parity_default_for_class(cls);
    c.struct_size = (uint32_t)sizeof(c);
    c.version = BF_HOST_PARITY_VERSION;
    c.rates_type = 0u;
    for (int i = 0; i < 3; i++) {
        c.rc_rate[i] = (float)p->rc_rate[i];
        c.rate[i] = (float)p->rate[i];
        c.expo[i] = (float)p->expo[i];
        c.rate_limit[i] = (float)p->rate_limit[i];
        c.pid_p[i] = (float)p->p[i];
        c.pid_i[i] = (float)p->i[i];
        c.pid_d[i] = (float)p->d[i];
        c.pid_ff[i] = (float)p->f[i];
        c.d_min[i] = (float)p->d_min[i];
    }
    c.d_min_gain = (float)p->d_min_gain;
    c.d_min_advance = (float)p->d_min_advance;
    c.iterm_relax = (uint8_t)p->iterm_relax;
    c.iterm_relax_type = (uint8_t)p->iterm_relax_type;
    c.iterm_relax_cutoff_hz = (float)p->iterm_relax_cutoff_hz;
    c.tpa_mode = (uint8_t)p->tpa_mode;
    c.tpa_rate_pct = (float)p->tpa_rate_pct;
    c.tpa_breakpoint_us = (float)p->tpa_breakpoint_us;
    c.tpa_low_rate_pct = (float)p->tpa_low_rate_pct;
    c.tpa_low_breakpoint_us = (float)p->tpa_low_breakpoint_us;
    c.tpa_low_always = (uint8_t)(p->tpa_low_always ? 1 : 0);
    c.anti_gravity = p->anti_gravity ? BF_PARITY_FLAG_ON : BF_PARITY_FLAG_OFF;
    c.anti_gravity_gain = (float)p->anti_gravity_gain;
    c.anti_gravity_cutoff_hz = (float)p->anti_gravity_cutoff_hz;
    c.anti_gravity_p_gain = (float)p->anti_gravity_p_gain;
    c.feedforward_smooth_pct = (float)p->feedforward_smooth_pct;
    c.feedforward_jitter = (float)p->feedforward_jitter;
    c.feedforward_boost = (float)p->feedforward_boost;
    c.feedforward_max_rate_pct = (float)p->feedforward_max_rate_pct;
    c.throttle_boost = p->throttle_boost ? BF_PARITY_FLAG_ON : BF_PARITY_FLAG_OFF;
    c.throttle_boost_pct = (float)p->throttle_boost_pct;
    c.throttle_boost_cutoff_hz = (float)p->throttle_boost_cutoff_hz;
    c.pid_sum_limit = (float)p->pid_sum_limit;
    c.pid_sum_limit_yaw = (float)p->pid_sum_limit_yaw;
    c.iterm_limit = (float)p->iterm_limit;
    c.iterm_windup_pct = (float)p->iterm_windup_pct;
    c.yaw_lpf_hz = (float)p->yaw_lpf_hz;
    c.sag_compensation = (float)p->vbat_sag_compensation;
    c.dyn_lpf = p->dyn_lpf ? BF_PARITY_FLAG_ON : BF_PARITY_FLAG_OFF;
    c.gyro_lpf_min_hz = (float)p->gyro_lpf_min_hz;
    c.gyro_lpf_max_hz = (float)p->gyro_lpf_max_hz;
    c.gyro_lpf_expo = (float)p->gyro_lpf_expo;
    c.gyro_lpf2_hz = (float)p->gyro_lpf2_hz;
    c.dterm_lpf_min_hz = (float)p->dterm_lpf_min_hz;
    c.dterm_lpf_max_hz = (float)p->dterm_lpf_max_hz;
    c.dterm_lpf_expo = (float)p->dterm_lpf_expo;
    c.dterm_lpf2_hz = (float)p->dterm_lpf2_hz;
    c.use_d_min = p->use_d_min ? BF_PARITY_FLAG_ON : BF_PARITY_FLAG_OFF;
    c.minthrottle_us = (float)p->minthrottle_us;
    c.maxthrottle_us = (float)p->maxthrottle_us;
    c.mincommand_us = (float)p->mincommand_us;
    *out = c;
    return 0;
}

static void effective_profile(const app_drone_control_profile *in, app_drone_control_profile *out) {
    *out = *in;
    if (!out->use_d_min)
        out->d_min[0] = out->d_min[1] = out->d_min[2] = 0;
    if (!out->anti_gravity)
        out->anti_gravity_gain = 0;
    if (!out->throttle_boost)
        out->throttle_boost_pct = 0;
}

static int profile_allowlist_equal(const app_drone_control_profile *a,
                                   const app_drone_control_profile *b) {
    app_drone_control_profile x, y;
    effective_profile(a, &x);
    effective_profile(b, &y);
    if (x.rates_type != y.rates_type)
        return 0;
    for (int i = 0; i < 3; i++) {
        if (x.rc_rate[i] != y.rc_rate[i] || x.rate[i] != y.rate[i] ||
            x.expo[i] != y.expo[i] || x.rate_limit[i] != y.rate_limit[i] ||
            x.p[i] != y.p[i] || x.i[i] != y.i[i] || x.d[i] != y.d[i] ||
            x.f[i] != y.f[i] || x.d_min[i] != y.d_min[i])
            return 0;
    }
    if (x.d_min_gain != y.d_min_gain || x.d_min_advance != y.d_min_advance ||
        x.iterm_relax != y.iterm_relax || x.iterm_relax_type != y.iterm_relax_type ||
        x.iterm_relax_cutoff_hz != y.iterm_relax_cutoff_hz || x.tpa_mode != y.tpa_mode ||
        x.tpa_rate_pct != y.tpa_rate_pct || x.tpa_breakpoint_us != y.tpa_breakpoint_us ||
        x.tpa_low_rate_pct != y.tpa_low_rate_pct ||
        x.tpa_low_breakpoint_us != y.tpa_low_breakpoint_us ||
        x.tpa_low_always != y.tpa_low_always || x.anti_gravity != y.anti_gravity ||
        x.anti_gravity_gain != y.anti_gravity_gain ||
        x.anti_gravity_cutoff_hz != y.anti_gravity_cutoff_hz ||
        x.anti_gravity_p_gain != y.anti_gravity_p_gain ||
        x.feedforward_smooth_pct != y.feedforward_smooth_pct ||
        x.feedforward_jitter != y.feedforward_jitter ||
        x.feedforward_boost != y.feedforward_boost ||
        x.feedforward_max_rate_pct != y.feedforward_max_rate_pct ||
        x.throttle_boost != y.throttle_boost ||
        x.throttle_boost_pct != y.throttle_boost_pct ||
        x.throttle_boost_cutoff_hz != y.throttle_boost_cutoff_hz ||
        x.pid_sum_limit != y.pid_sum_limit || x.pid_sum_limit_yaw != y.pid_sum_limit_yaw ||
        x.iterm_limit != y.iterm_limit || x.iterm_windup_pct != y.iterm_windup_pct ||
        x.yaw_lpf_hz != y.yaw_lpf_hz || x.vbat_sag_compensation != y.vbat_sag_compensation ||
        x.dyn_lpf != y.dyn_lpf || x.gyro_lpf_min_hz != y.gyro_lpf_min_hz ||
        x.gyro_lpf_max_hz != y.gyro_lpf_max_hz || x.gyro_lpf_expo != y.gyro_lpf_expo ||
        x.gyro_lpf2_hz != y.gyro_lpf2_hz || x.dterm_lpf_min_hz != y.dterm_lpf_min_hz ||
        x.dterm_lpf_max_hz != y.dterm_lpf_max_hz || x.dterm_lpf_expo != y.dterm_lpf_expo ||
        x.dterm_lpf2_hz != y.dterm_lpf2_hz || x.use_d_min != y.use_d_min ||
        x.minthrottle_us != y.minthrottle_us || x.maxthrottle_us != y.maxthrottle_us ||
        x.mincommand_us != y.mincommand_us)
        return 0;
    return 1;
}

int app_drone_control_cfg_matches(const app_drone_control_profile *p,
                                  const bf_host_parity_cfg *cfg) {
    app_drone_control_profile q;
    if (!p || !cfg)
        return 0;
    app_drone_control_from_cfg(cfg, &q);
    return profile_allowlist_equal(p, &q);
}

/* ============================== parse ==================================== */

static int parse_rates(const char *vs, const char *ve, app_drone_control_profile *p, char *warn,
                       size_t warn_cap, char *err, size_t err_cap) {
    jobj_it it;
    char k[64];
    const char *a, *b;
    if (jobj_begin(vs, ve, &it) != 0) {
        set_err(err, err_cap, "rates must be an object");
        return -1;
    }
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), &a, &b);
        if (r < 0) {
            set_err(err, err_cap, "broken rates object");
            return -1;
        }
        if (r == 0)
            break;
        if (strcmp(k, "rates_type") == 0) {
            char s[24];
            if (!span_str(a, b, s, sizeof(s)) || strcmp(s, "ACTUAL") != 0) {
                set_err(err, err_cap, "rates_type must be ACTUAL");
                return -1;
            }
            p->rates_type = 0;
        } else if (strcmp(k, "rc_rate") == 0) {
            if (!span_int_array3(a, b, p->rc_rate)) goto bad_arr;
        } else if (strcmp(k, "rate") == 0) {
            if (!span_int_array3(a, b, p->rate)) goto bad_arr;
        } else if (strcmp(k, "expo") == 0) {
            if (!span_int_array3(a, b, p->expo)) goto bad_arr;
        } else if (strcmp(k, "rate_limit") == 0) {
            if (!span_int_array3(a, b, p->rate_limit)) goto bad_arr;
        } else {
            warn_add(warn, warn_cap, k);
        }
        continue;
    bad_arr:
        set_err(err, err_cap, "rates array must be 3 integers");
        return -1;
    }
    return 0;
}

static int parse_pid(const char *vs, const char *ve, app_drone_control_profile *p, char *warn,
                     size_t warn_cap, char *err, size_t err_cap) {
    jobj_it it;
    char k[64];
    const char *a, *b;
    if (jobj_begin(vs, ve, &it) != 0) {
        set_err(err, err_cap, "pid must be an object");
        return -1;
    }
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), &a, &b);
        if (r < 0) {
            set_err(err, err_cap, "broken pid object");
            return -1;
        }
        if (r == 0)
            break;
        if (strcmp(k, "p") == 0) {
            if (!span_int_array3(a, b, p->p)) goto bad;
        } else if (strcmp(k, "i") == 0) {
            if (!span_int_array3(a, b, p->i)) goto bad;
        } else if (strcmp(k, "d") == 0) {
            if (!span_int_array3(a, b, p->d)) goto bad;
        } else if (strcmp(k, "f") == 0) {
            if (!span_int_array3(a, b, p->f)) goto bad;
        } else if (strcmp(k, "d_min") == 0) {
            if (!span_int_array3(a, b, p->d_min)) goto bad;
        } else {
            warn_add(warn, warn_cap, k);
        }
        continue;
    bad:
        set_err(err, err_cap, "pid array must be 3 integers");
        return -1;
    }
    return 0;
}

static int parse_pid_advanced(const char *vs, const char *ve, app_drone_control_profile *p,
                              char *warn, size_t warn_cap, char *err, size_t err_cap) {
    jobj_it it;
    char k[64];
    const char *a, *b;
    if (jobj_begin(vs, ve, &it) != 0) {
        set_err(err, err_cap, "pid_advanced must be an object");
        return -1;
    }
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), &a, &b);
        int v = 0;
        char s[24];
        if (r < 0) {
            set_err(err, err_cap, "broken pid_advanced object");
            return -1;
        }
        if (r == 0)
            break;
#define I(field)                                                                                   \
    do {                                                                                           \
        if (!span_int(a, b, &v)) {                                                                 \
            char _e[128];                                                                          \
            snprintf(_e, sizeof(_e), "pid_advanced: integer expected for %s", k);                  \
            set_err(err, err_cap, _e);                                                             \
            return -1;                                                                             \
        }                                                                                          \
        p->field = v;                                                                              \
    } while (0)
        if (strcmp(k, "d_min_gain") == 0) I(d_min_gain);
        else if (strcmp(k, "d_min_advance") == 0) I(d_min_advance);
        else if (strcmp(k, "iterm_relax") == 0) {
            if (!span_str(a, b, s, sizeof(s)) || !parse_enum_relax(s, &p->iterm_relax)) {
                set_err(err, err_cap, "iterm_relax: invalid enum");
                return -1;
            }
        } else if (strcmp(k, "iterm_relax_type") == 0) {
            if (!span_str(a, b, s, sizeof(s))) {
                set_err(err, err_cap, "iterm_relax_type: expected SETPOINT/GYRO");
                return -1;
            }
            if (strcmp(s, "SETPOINT") == 0) p->iterm_relax_type = 0;
            else if (strcmp(s, "GYRO") == 0) p->iterm_relax_type = 1;
            else { set_err(err, err_cap, "iterm_relax_type: expected SETPOINT/GYRO"); return -1; }
        } else if (strcmp(k, "iterm_relax_cutoff_hz") == 0) I(iterm_relax_cutoff_hz);
        else if (strcmp(k, "tpa_mode") == 0) {
            if (!span_str(a, b, s, sizeof(s))) {
                set_err(err, err_cap, "tpa_mode: expected D/PD");
                return -1;
            }
            if (strcmp(s, "D") == 0) p->tpa_mode = 0;
            else if (strcmp(s, "PD") == 0) p->tpa_mode = 1;
            else { set_err(err, err_cap, "tpa_mode: expected D/PD"); return -1; }
        } else if (strcmp(k, "tpa_rate_pct") == 0) I(tpa_rate_pct);
        else if (strcmp(k, "tpa_breakpoint_us") == 0) I(tpa_breakpoint_us);
        else if (strcmp(k, "tpa_low_rate_pct") == 0) I(tpa_low_rate_pct);
        else if (strcmp(k, "tpa_low_breakpoint_us") == 0) I(tpa_low_breakpoint_us);
        else if (strcmp(k, "tpa_low_always") == 0) {
            if (!span_bool(a, b, &v)) { set_err(err, err_cap, "tpa_low_always: bool expected"); return -1; }
            p->tpa_low_always = v;
        } else if (strcmp(k, "anti_gravity") == 0) {
            if (!span_bool(a, b, &v)) { set_err(err, err_cap, "anti_gravity: bool expected"); return -1; }
            p->anti_gravity = v;
        } else if (strcmp(k, "anti_gravity_gain") == 0) I(anti_gravity_gain);
        else if (strcmp(k, "anti_gravity_cutoff_hz") == 0) I(anti_gravity_cutoff_hz);
        else if (strcmp(k, "anti_gravity_p_gain") == 0) I(anti_gravity_p_gain);
        else if (strcmp(k, "feedforward_smooth_pct") == 0) I(feedforward_smooth_pct);
        else if (strcmp(k, "feedforward_jitter") == 0) I(feedforward_jitter);
        else if (strcmp(k, "feedforward_boost") == 0) I(feedforward_boost);
        else if (strcmp(k, "feedforward_max_rate_pct") == 0) I(feedforward_max_rate_pct);
        else if (strcmp(k, "throttle_boost") == 0) {
            if (!span_bool(a, b, &v)) { set_err(err, err_cap, "throttle_boost: bool expected"); return -1; }
            p->throttle_boost = v;
        } else if (strcmp(k, "throttle_boost_pct") == 0) I(throttle_boost_pct);
        else if (strcmp(k, "throttle_boost_cutoff_hz") == 0) I(throttle_boost_cutoff_hz);
        else if (strcmp(k, "pid_sum_limit") == 0) I(pid_sum_limit);
        else if (strcmp(k, "pid_sum_limit_yaw") == 0) I(pid_sum_limit_yaw);
        else if (strcmp(k, "iterm_limit") == 0) I(iterm_limit);
        else if (strcmp(k, "iterm_windup_pct") == 0) I(iterm_windup_pct);
        else if (strcmp(k, "yaw_lpf_hz") == 0) I(yaw_lpf_hz);
        else if (strcmp(k, "vbat_sag_compensation") == 0) I(vbat_sag_compensation);
        else warn_add(warn, warn_cap, k);
#undef I
    }
    return 0;
}

static int parse_filters(const char *vs, const char *ve, app_drone_control_profile *p, char *warn,
                         size_t warn_cap, char *err, size_t err_cap) {
    jobj_it it;
    char k[64];
    const char *a, *b;
    if (jobj_begin(vs, ve, &it) != 0) {
        set_err(err, err_cap, "filters must be an object");
        return -1;
    }
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), &a, &b);
        int v = 0;
        if (r < 0) {
            set_err(err, err_cap, "broken filters object");
            return -1;
        }
        if (r == 0)
            break;
#define I(field)                                                                                   \
    do {                                                                                           \
        if (!span_int(a, b, &v)) {                                                                 \
            char _e[128];                                                                          \
            snprintf(_e, sizeof(_e), "filters: integer expected for %s", k);                       \
            set_err(err, err_cap, _e);                                                             \
            return -1;                                                                             \
        }                                                                                          \
        p->field = v;                                                                              \
    } while (0)
#define B(field)                                                                                   \
    do {                                                                                           \
        if (span_bool(a, b, &v)) p->field = v;                                                     \
        else {                                                                                     \
            char _e[128];                                                                          \
            snprintf(_e, sizeof(_e), "filters: bool expected for %s", k);                          \
            set_err(err, err_cap, _e);                                                             \
            return -1;                                                                             \
        }                                                                                          \
    } while (0)
        if (strcmp(k, "dyn_lpf") == 0) B(dyn_lpf);
        else if (strcmp(k, "gyro_lpf_min_hz") == 0) I(gyro_lpf_min_hz);
        else if (strcmp(k, "gyro_lpf_max_hz") == 0) I(gyro_lpf_max_hz);
        else if (strcmp(k, "gyro_lpf_expo") == 0) I(gyro_lpf_expo);
        else if (strcmp(k, "gyro_lpf2_hz") == 0) I(gyro_lpf2_hz);
        else if (strcmp(k, "dterm_lpf_min_hz") == 0) I(dterm_lpf_min_hz);
        else if (strcmp(k, "dterm_lpf_max_hz") == 0) I(dterm_lpf_max_hz);
        else if (strcmp(k, "dterm_lpf_expo") == 0) I(dterm_lpf_expo);
        else if (strcmp(k, "dterm_lpf2_hz") == 0) I(dterm_lpf2_hz);
        else if (strcmp(k, "use_d_min") == 0) B(use_d_min);
        else warn_add(warn, warn_cap, k);
#undef I
#undef B
    }
    return 0;
}

static int parse_motor(const char *vs, const char *ve, app_drone_control_profile *p, char *warn,
                       size_t warn_cap, char *err, size_t err_cap) {
    jobj_it it;
    char k[64];
    const char *a, *b;
    if (jobj_begin(vs, ve, &it) != 0) {
        set_err(err, err_cap, "motor must be an object");
        return -1;
    }
    for (;;) {
        int r = jobj_next(&it, k, sizeof(k), &a, &b);
        int v = 0;
        if (r < 0) {
            set_err(err, err_cap, "broken motor object");
            return -1;
        }
        if (r == 0)
            break;
        if (strcmp(k, "minthrottle_us") == 0) {
            if (!span_int(a, b, &v)) { set_err(err, err_cap, "motor: integer expected"); return -1; }
            p->minthrottle_us = v;
        } else if (strcmp(k, "maxthrottle_us") == 0) {
            if (!span_int(a, b, &v)) { set_err(err, err_cap, "motor: integer expected"); return -1; }
            p->maxthrottle_us = v;
        } else if (strcmp(k, "mincommand_us") == 0) {
            if (!span_int(a, b, &v)) { set_err(err, err_cap, "motor: integer expected"); return -1; }
            p->mincommand_us = v;
        } else {
            warn_add(warn, warn_cap, k);
        }
    }
    return 0;
}

int app_drone_control_parse_json(const char *json, size_t len, app_drone_control_profile *out,
                                 char *err, size_t err_cap, char *warn, size_t warn_cap) {
    const char *end;
    const char *top = NULL;
    const char *top_end = NULL;
    const char *vs, *ve;
    char s[APP_DRONE_CONTROL_NAME_MAX];
    int have_fv = 0;
    int fv = 0;
    app_drone_control_profile p;
    if (err && err_cap)
        err[0] = '\0';
    if (warn && warn_cap)
        warn[0] = '\0';
    if (!json || len == 0u || !out) {
        set_err(err, err_cap, "empty profile JSON");
        return -1;
    }
    if (len > 65536u) {
        set_err(err, err_cap, "profile JSON too large");
        return -1;
    }
    end = json + len;
    top = js_skip_ws(json, end);
    if (top >= end || *top != '{') {
        set_err(err, err_cap, "profile JSON: root object expected");
        return -1;
    }
    top_end = js_skip_value(top, end, 0);
    if (!top_end || js_skip_ws(top_end, end) != end) {
        set_err(err, err_cap, "profile JSON: syntax error");
        return -1;
    }
    /* format_version обязателен и должен быть 1 (неизвестная мажорная -> отказ). */
    if (!find_member_in(top, top_end, "format_version", &vs, &ve) ||
        !span_int(vs, ve, &fv)) {
        set_err(err, err_cap, "profile JSON: format_version required");
        return -1;
    }
    have_fv = 1;
    if (fv != APP_DRONE_CONTROL_FORMAT_VERSION) {
        set_err(err, err_cap, "profile JSON: unsupported format_version (expected 1)");
        return -1;
    }
    (void)have_fv;
    /* Метаданные + класс для дефолтов отсутствующих полей. */
    memset(&p, 0, sizeof(p));
    {
        char did[APP_DRONE_CONTROL_ID_MAX] = "";
        char cls[APP_DRONE_CONTROL_CLASS_MAX] = "";
        char nm[APP_DRONE_CONTROL_NAME_MAX] = "";
        if (find_member_in(top, top_end, "drone_id", &vs, &ve))
            (void)span_str(vs, ve, did, sizeof(did));
        if (find_member_in(top, top_end, "class", &vs, &ve))
            (void)span_str(vs, ve, cls, sizeof(cls));
        if (find_member_in(top, top_end, "name", &vs, &ve))
            (void)span_str(vs, ve, nm, sizeof(nm));
        app_drone_control_default_for_class(
            app_drone_control_class_for_drone_id(did, cls), did[0] ? did : NULL, nm[0] ? nm : NULL,
            &p);
        if (!did[0]) {
            /* допускаем отсутствие drone_id только если он задан метаданными выше */
        }
    }
    if (find_member_in(top, top_end, "drone_id", &vs, &ve)) {
        if (!span_str(vs, ve, p.drone_id, sizeof(p.drone_id))) {
            set_err(err, err_cap, "profile JSON: invalid drone_id");
            return -1;
        }
    }
    if (find_member_in(top, top_end, "name", &vs, &ve))
        (void)span_str(vs, ve, p.name, sizeof(p.name));
    if (find_member_in(top, top_end, "class", &vs, &ve))
        (void)span_str(vs, ve, p.class_name, sizeof(p.class_name));
    if (find_member_in(top, top_end, "source", &vs, &ve))
        (void)span_str(vs, ve, p.source, sizeof(p.source));
    if (find_member_in(top, top_end, "notes", &vs, &ve))
        (void)span_str(vs, ve, p.notes, sizeof(p.notes));
    if (find_member_in(top, top_end, "profile_version", &vs, &ve)) {
        int pv = 1;
        if (span_int(vs, ve, &pv) && pv >= 1)
            p.profile_version = pv;
    }
    if (find_member_in(top, top_end, "$schema", &vs, &ve)) {
        if (span_str(vs, ve, s, sizeof(s)) && strncmp(s, "urn:fuckpv:schema:drone_control:", 32u) != 0) {
            set_err(err, err_cap, "profile JSON: unsupported $schema");
            return -1;
        }
    }
    if (find_member_in(top, top_end, "rates", &vs, &ve) &&
        parse_rates(vs, ve, &p, warn, warn_cap, err, err_cap) != 0)
        return -1;
    if (find_member_in(top, top_end, "pid", &vs, &ve) &&
        parse_pid(vs, ve, &p, warn, warn_cap, err, err_cap) != 0)
        return -1;
    if (find_member_in(top, top_end, "pid_advanced", &vs, &ve) &&
        parse_pid_advanced(vs, ve, &p, warn, warn_cap, err, err_cap) != 0)
        return -1;
    if (find_member_in(top, top_end, "filters", &vs, &ve) &&
        parse_filters(vs, ve, &p, warn, warn_cap, err, err_cap) != 0)
        return -1;
    if (find_member_in(top, top_end, "motor", &vs, &ve) &&
        parse_motor(vs, ve, &p, warn, warn_cap, err, err_cap) != 0)
        return -1;
    /* Неизвестные ключи верхнего уровня -> предупреждение. */
    {
        static const char *known[] = {"$schema", "format_version", "drone_id", "name",
                                      "class", "source", "profile_version", "notes",
                                      "rates", "pid", "pid_advanced", "filters", "motor"};
        jobj_it it;
        char k[96];
        if (jobj_begin(top, top_end, &it) == 0) {
            for (;;) {
                int r = jobj_next(&it, k, sizeof(k), NULL, NULL);
                int kn = 0;
                if (r <= 0)
                    break;
                for (size_t ki = 0; ki < sizeof(known) / sizeof(known[0]); ki++) {
                    if (strcmp(k, known[ki]) == 0) {
                        kn = 1;
                        break;
                    }
                }
                if (!kn)
                    warn_add(warn, warn_cap, k);
            }
        }
    }
    if (app_drone_control_validate(&p, err, err_cap) != 0)
        return -1;
    *out = p;
    return 0;
}

/* ============================== serialize ================================ */

int app_drone_control_to_json(const app_drone_control_profile *p, char *out, size_t cap,
                              size_t *out_len, int pretty) {
    size_t pos = 0u;
    if (!p || !out || cap == 0u)
        return -1;
    if (appendf(out, cap, &pos, "{\n  \"$schema\": \"%s\",\n", APP_DRONE_CONTROL_SCHEMA) != 0 ||
        appendf(out, cap, &pos, "  \"format_version\": %d,\n", APP_DRONE_CONTROL_FORMAT_VERSION) != 0 ||
        appendf(out, cap, &pos, "  \"drone_id\": ") != 0 ||
        append_json_str(out, cap, &pos, p->drone_id) != 0 ||
        appendf(out, cap, &pos, ",\n  \"name\": ") != 0 ||
        append_json_str(out, cap, &pos, p->name) != 0 ||
        appendf(out, cap, &pos, ",\n  \"class\": ") != 0 ||
        append_json_str(out, cap, &pos, p->class_name) != 0 ||
        appendf(out, cap, &pos, ",\n  \"source\": ") != 0 ||
        append_json_str(out, cap, &pos, p->source) != 0 ||
        appendf(out, cap, &pos, ",\n  \"profile_version\": %d,\n", p->profile_version > 0 ? p->profile_version : 1) != 0)
        return -1;
    (void)pretty;
    /* rates */
    if (appendf(out, cap, &pos, "  \"rates\": {\n    \"rates_type\": \"ACTUAL\"") != 0)
        return -1;
#define MA(name, arr)                                                                              \
    do {                                                                                           \
        if (appendf(out, cap, &pos, ",\n    \"%s\": [%d, %d, %d]", name, (arr)[0], (arr)[1],       \
                    (arr)[2]) != 0)                                                                \
            return -1;                                                                             \
    } while (0)
    MA("rc_rate", p->rc_rate);
    MA("rate", p->rate);
    MA("expo", p->expo);
    MA("rate_limit", p->rate_limit);
    if (appendf(out, cap, &pos, "\n  },\n  \"pid\": {\n") != 0)
        return -1;
    if (appendf(out, cap, &pos, "    \"p\": [%d, %d, %d]", p->p[0], p->p[1], p->p[2]) != 0 ||
        appendf(out, cap, &pos, ",\n    \"i\": [%d, %d, %d]", p->i[0], p->i[1], p->i[2]) != 0 ||
        appendf(out, cap, &pos, ",\n    \"d\": [%d, %d, %d]", p->d[0], p->d[1], p->d[2]) != 0 ||
        appendf(out, cap, &pos, ",\n    \"f\": [%d, %d, %d]", p->f[0], p->f[1], p->f[2]) != 0 ||
        appendf(out, cap, &pos, ",\n    \"d_min\": [%d, %d, %d]\n  },\n", p->d_min[0],
                p->d_min[1], p->d_min[2]) != 0)
        return -1;
#undef MA
    if (appendf(out, cap, &pos,
                "  \"pid_advanced\": {\n"
                "    \"d_min_gain\": %d,\n"
                "    \"d_min_advance\": %d,\n"
                "    \"iterm_relax\": \"%s\",\n"
                "    \"iterm_relax_type\": \"%s\",\n"
                "    \"iterm_relax_cutoff_hz\": %d,\n"
                "    \"tpa_mode\": \"%s\",\n"
                "    \"tpa_rate_pct\": %d,\n"
                "    \"tpa_breakpoint_us\": %d,\n"
                "    \"tpa_low_rate_pct\": %d,\n"
                "    \"tpa_low_breakpoint_us\": %d,\n"
                "    \"tpa_low_always\": %s,\n"
                "    \"anti_gravity\": %s,\n"
                "    \"anti_gravity_gain\": %d,\n"
                "    \"anti_gravity_cutoff_hz\": %d,\n"
                "    \"anti_gravity_p_gain\": %d,\n"
                "    \"feedforward_smooth_pct\": %d,\n"
                "    \"feedforward_jitter\": %d,\n"
                "    \"feedforward_boost\": %d,\n"
                "    \"feedforward_max_rate_pct\": %d,\n"
                "    \"throttle_boost\": %s,\n"
                "    \"throttle_boost_pct\": %d,\n"
                "    \"throttle_boost_cutoff_hz\": %d,\n"
                "    \"pid_sum_limit\": %d,\n"
                "    \"pid_sum_limit_yaw\": %d,\n"
                "    \"iterm_limit\": %d,\n"
                "    \"iterm_windup_pct\": %d,\n"
                "    \"yaw_lpf_hz\": %d,\n"
                "    \"vbat_sag_compensation\": %d\n"
                "  },\n",
                p->d_min_gain, p->d_min_advance, relax_name(p->iterm_relax),
                p->iterm_relax_type ? "GYRO" : "SETPOINT", p->iterm_relax_cutoff_hz,
                p->tpa_mode ? "PD" : "D", p->tpa_rate_pct, p->tpa_breakpoint_us,
                p->tpa_low_rate_pct, p->tpa_low_breakpoint_us, p->tpa_low_always ? "true" : "false",
                p->anti_gravity ? "true" : "false", p->anti_gravity_gain,
                p->anti_gravity_cutoff_hz, p->anti_gravity_p_gain, p->feedforward_smooth_pct,
                p->feedforward_jitter, p->feedforward_boost, p->feedforward_max_rate_pct,
                p->throttle_boost ? "true" : "false", p->throttle_boost_pct,
                p->throttle_boost_cutoff_hz, p->pid_sum_limit, p->pid_sum_limit_yaw,
                p->iterm_limit, p->iterm_windup_pct, p->yaw_lpf_hz, p->vbat_sag_compensation) != 0)
        return -1;
    if (appendf(out, cap, &pos,
                "  \"filters\": {\n"
                "    \"dyn_lpf\": %s,\n"
                "    \"gyro_lpf_min_hz\": %d,\n"
                "    \"gyro_lpf_max_hz\": %d,\n"
                "    \"gyro_lpf_expo\": %d,\n"
                "    \"gyro_lpf2_hz\": %d,\n"
                "    \"dterm_lpf_min_hz\": %d,\n"
                "    \"dterm_lpf_max_hz\": %d,\n"
                "    \"dterm_lpf_expo\": %d,\n"
                "    \"dterm_lpf2_hz\": %d,\n"
                "    \"use_d_min\": %s\n"
                "  },\n",
                p->dyn_lpf ? "true" : "false", p->gyro_lpf_min_hz, p->gyro_lpf_max_hz,
                p->gyro_lpf_expo, p->gyro_lpf2_hz, p->dterm_lpf_min_hz, p->dterm_lpf_max_hz,
                p->dterm_lpf_expo, p->dterm_lpf2_hz, p->use_d_min ? "true" : "false") != 0)
        return -1;
    if (appendf(out, cap, &pos,
                "  \"motor\": {\n"
                "    \"minthrottle_us\": %d,\n"
                "    \"maxthrottle_us\": %d,\n"
                "    \"mincommand_us\": %d\n"
                "  },\n",
                p->minthrottle_us, p->maxthrottle_us, p->mincommand_us) != 0)
        return -1;
    if (p->notes[0]) {
        if (appendf(out, cap, &pos, "  \"notes\": ") != 0 ||
            append_json_str(out, cap, &pos, p->notes) != 0 ||
            appendf(out, cap, &pos, "\n}\n") != 0)
            return -1;
    } else {
        if (appendf(out, cap, &pos, "  \"notes\": \"\"\n}\n") != 0)
            return -1;
    }
    if (out_len)
        *out_len = pos;
    return 0;
}

/* ============================== file IO ================================== */

static int file_exists(const char *path) {
    FILE *f;
    if (!path || !path[0])
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static int mkdir_one(const char *dir) {
    if (!dir || !dir[0])
        return 0;
#ifdef _WIN32
    if (_mkdir(dir) == 0)
        return 0;
    {
        DWORD a = GetFileAttributesA(dir);
        return (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) ? 0 : -1;
    }
#else
    if (mkdir(dir, 0777) == 0)
        return 0;
    {
        struct stat st;
        return (stat(dir, &st) == 0 && S_ISDIR(st.st_mode)) ? 0 : -1;
    }
#endif
}

static int ensure_parent_dirs(const char *path) {
    char tmp[1200];
    size_t n;
    if (!path)
        return -1;
    snprintf(tmp, sizeof(tmp), "%s", path);
    n = strlen(tmp);
    for (size_t i = 1u; i < n; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char c = tmp[i];
            tmp[i] = '\0';
            if (tmp[0] && !(strlen(tmp) == 2u && tmp[1] == ':')) {
                if (mkdir_one(tmp) != 0)
                    return -1;
            }
            tmp[i] = c;
        }
    }
    return 0;
}

static char *read_all(const char *path, size_t *out_len) {
    FILE *f;
    long sz;
    char *buf;
    size_t rd;
    if (!path)
        return NULL;
    f = fopen(path, "rb");
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz < 0 || sz > 65536 || fseek(f, 0, SEEK_SET) != 0) {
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
    if (out_len)
        *out_len = (size_t)sz;
    return buf;
}

static int write_atomic(const char *path, const char *data, size_t len) {
    char tmp[1300];
    FILE *f;
    int ok = 0;
    if (!path || !data || snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp))
        return -1;
    if (ensure_parent_dirs(path) != 0)
        return -1;
    f = fopen(tmp, "wb");
    if (!f)
        return -1;
    if (fwrite(data, 1u, len, f) == len && fflush(f) == 0 && fclose(f) == 0) {
#ifdef _WIN32
        ok = MoveFileExA(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 1 : 0;
#else
        ok = (rename(tmp, path) == 0) ? 1 : 0;
#endif
    } else {
        (void)fclose(f);
    }
    if (!ok)
        (void)remove(tmp);
    return ok ? 0 : -1;
}

static int copy_file_bytes(const char *src, const char *dst) {
    FILE *in;
    FILE *outf;
    uint8_t buf[4096];
    size_t n;
    if (ensure_parent_dirs(dst) != 0)
        return -1;
    in = fopen(src, "rb");
    if (!in)
        return -1;
    outf = fopen(dst, "wb");
    if (!outf) {
        fclose(in);
        return -1;
    }
    while ((n = fread(buf, 1u, sizeof(buf), in)) > 0u) {
        if (fwrite(buf, 1u, n, outf) != n) {
            fclose(in);
            fclose(outf);
            (void)remove(dst);
            return -1;
        }
    }
    fclose(in);
    if (fclose(outf) != 0) {
        (void)remove(dst);
        return -1;
    }
    return 0;
}

static int path_join2(char *out, size_t cap, const char *a, const char *b) {
    if (!out || cap == 0u || !a || !b)
        return -1;
    if (a[0] == '\0')
        return snprintf(out, cap, "%s", b) < (int)cap ? 0 : -1;
    return snprintf(out, cap, "%s/%s", a, b) < (int)cap ? 0 : -1;
}

int app_drone_control_user_path(const char *data_dir, const char *drone_id, char *out,
                                size_t cap) {
    char rel[APP_DRONE_CONTROL_ID_MAX + 16];
    char dir[1100];
    if (!data_dir || !drone_id || !drone_id[0] || !out || cap == 0u)
        return -1;
    for (const char *p = drone_id; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (!(((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) || c == '_' || c == '-' || c == '.'))
            return -1;
    }
    if (path_join2(dir, sizeof(dir), data_dir, "control") != 0)
        return -1;
    snprintf(rel, sizeof(rel), "%s.json", drone_id);
    return path_join2(out, cap, dir, rel);
}

int app_drone_control_shipped_path(const char *presets_dir, const char *drone_id, char *out,
                                   size_t cap) {
    char rel[APP_DRONE_CONTROL_ID_MAX + 16];
    char dir[1100];
    if (!presets_dir || !drone_id || !drone_id[0] || !out || cap == 0u)
        return -1;
    if (path_join2(dir, sizeof(dir), presets_dir, "control") != 0)
        return -1;
    snprintf(rel, sizeof(rel), "%s.json", drone_id);
    return path_join2(out, cap, dir, rel);
}

int app_drone_control_load_file(const char *path, app_drone_control_profile *out, char *err,
                                size_t err_cap, char *warn, size_t warn_cap) {
    size_t len = 0u;
    char *buf;
    int rc;
    if (!path || !out) {
        set_err(err, err_cap, "profile: NULL path/out");
        return -1;
    }
    buf = read_all(path, &len);
    if (!buf) {
        set_err(err, err_cap, "profile: cannot read file");
        return -1;
    }
    rc = app_drone_control_parse_json(buf, len, out, err, err_cap, warn, warn_cap);
    free(buf);
    return rc;
}

int app_drone_control_save_file(const char *path, const app_drone_control_profile *p,
                                int backup, char *err, size_t err_cap) {
    char json[8192];
    size_t len = 0u;
    if (!path || !p) {
        set_err(err, err_cap, "profile: NULL path");
        return -1;
    }
    if (app_drone_control_validate(p, err, err_cap) != 0)
        return -1;
    if (app_drone_control_to_json(p, json, sizeof(json), &len, 1) != 0) {
        set_err(err, err_cap, "profile: JSON too large");
        return -1;
    }
    if (backup && file_exists(path)) {
        char bak[1300];
        if (snprintf(bak, sizeof(bak), "%s.bak", path) >= (int)sizeof(bak) ||
            copy_file_bytes(path, bak) != 0) {
            set_err(err, err_cap, "profile: backup copy failed");
            return -1;
        }
    }
    if (write_atomic(path, json, len) != 0) {
        set_err(err, err_cap, "profile: cannot write file");
        return -1;
    }
    return 0;
}

int app_drone_control_load_for_drone(const char *data_dir, const char *presets_dir,
                                     const char *drone_id, app_drone_control_profile *out,
                                     char *err, size_t err_cap, char *warn, size_t warn_cap) {
    char path[1300];
    char lerr[160];
    if (err && err_cap)
        err[0] = '\0';
    if (warn && warn_cap)
        warn[0] = '\0';
    if (!drone_id || !drone_id[0] || !out)
        return -1;
    if (data_dir && app_drone_control_user_path(data_dir, drone_id, path, sizeof(path)) == 0 &&
        file_exists(path)) {
        if (app_drone_control_load_file(path, out, err, err_cap, warn, warn_cap) == 0) {
            if (!out->drone_id[0])
                snprintf(out->drone_id, sizeof(out->drone_id), "%s", drone_id);
            return 1;
        }
        copy_err_prefix(lerr, sizeof(lerr), "user profile corrupt: ",
                        (err && err[0]) ? err : "parse error");
        set_err(err, err_cap, lerr);
        app_drone_control_default_for_drone_id(drone_id, out);
        return -1;
    }
    if (presets_dir &&
        app_drone_control_shipped_path(presets_dir, drone_id, path, sizeof(path)) == 0 &&
        file_exists(path)) {
        if (app_drone_control_load_file(path, out, err, err_cap, warn, warn_cap) == 0) {
            if (!out->drone_id[0])
                snprintf(out->drone_id, sizeof(out->drone_id), "%s", drone_id);
            return 2;
        }
        copy_err_prefix(lerr, sizeof(lerr), "shipped profile corrupt: ",
                        (err && err[0]) ? err : "parse error");
        set_err(err, err_cap, lerr);
        app_drone_control_default_for_drone_id(drone_id, out);
        return -1;
    }
    /* T-219: встроенные поставляемые профили (WASM/web без файловой системы,
     * единый источник с presets/control/<id>.json). */
    {
        const unsigned char *blob = NULL;
        size_t blen = 0u;
        if (app_drone_control_shipped_embedded(drone_id, &blob, &blen) == 0 && blob &&
            blen > 0u && blen <= 65536u) {
            char eerr[160];
            if (app_drone_control_parse_json((const char *)blob, blen, out, eerr, sizeof(eerr),
                                             warn, warn_cap) == 0) {
                if (!out->drone_id[0])
                    snprintf(out->drone_id, sizeof(out->drone_id), "%s", drone_id);
                return 2;
            }
            copy_err_prefix(lerr, sizeof(lerr), "embedded shipped profile corrupt: ",
                            eerr[0] ? eerr : "parse error");
            set_err(err, err_cap, lerr);
            app_drone_control_default_for_drone_id(drone_id, out);
            return -1;
        }
    }
    app_drone_control_default_for_drone_id(drone_id, out);
    return 0;
}

int app_drone_control_migrate_nvm(const char *nvm_path, int *created, char *err,
                                  size_t err_cap) {
    char bak[1300];
    if (created)
        *created = 0;
    if (!nvm_path || !nvm_path[0])
        return 0;
    if (snprintf(bak, sizeof(bak), "%s.bak", nvm_path) >= (int)sizeof(bak)) {
        set_err(err, err_cap, "migration: path too long");
        return -1;
    }
    if (!file_exists(nvm_path))
        return 0;
    if (file_exists(bak))
        return 0;
    if (copy_file_bytes(nvm_path, bak) != 0) {
        set_err(err, err_cap, "migration: cannot back up NVM");
        return -1;
    }
    if (created)
        *created = 1;
    return 0;
}

static int migration_marker_path(const char *data_dir, char *out, size_t cap) {
    char dir[1100];
    if (!data_dir || path_join2(dir, sizeof(dir), data_dir, "control") != 0 ||
        path_join2(out, cap, dir, ".migrated_v1") != 0)
        return -1;
    return 0;
}

int app_drone_control_migration_done(const char *data_dir) {
    char path[1300];
    if (migration_marker_path(data_dir, path, sizeof(path)) != 0)
        return 0;
    return file_exists(path) ? 1 : 0;
}

int app_drone_control_mark_migrated(const char *data_dir, const app_drone_control_profile *p,
                                    char *err, size_t err_cap) {
    char path[1300];
    char buf[256];
    int n;
    if (migration_marker_path(data_dir, path, sizeof(path)) != 0) {
        set_err(err, err_cap, "migration: bad data dir");
        return -1;
    }
    n = snprintf(buf, sizeof(buf), "{\"format_version\":1,\"active_drone_id\":\"%s\"}\n",
                 (p && p->drone_id[0]) ? p->drone_id : "");
    if (n < 0 || (size_t)n >= sizeof(buf)) {
        set_err(err, err_cap, "migration: marker too large");
        return -1;
    }
    if (ensure_parent_dirs(path) != 0 || write_atomic(path, buf, (size_t)n) != 0) {
        set_err(err, err_cap, "migration: cannot write marker");
        return -1;
    }
    return 0;
}

/* ============================== apply/read =============================== */

int app_drone_control_read_from_fc(struct fc_ctx *fc, app_drone_control_profile *out,
                                   char *err, size_t err_cap) {
    bf_host_parity_cfg cfg;
    if (!fc || !out) {
        set_err(err, err_cap, "apply: NULL fc/out");
        return -1;
    }
    if (fc_control_read(fc, &cfg) != 0) {
        set_err(err, err_cap, "apply: FC readback failed");
        return -1;
    }
    memset(out, 0, sizeof(*out));
    app_drone_control_from_cfg(&cfg, out);
    return 0;
}

int app_drone_control_apply_to_fc(struct fc_ctx *fc, const app_drone_control_profile *p,
                                  int save_nvm, int *rolled_back, char *err, size_t err_cap) {
    bf_host_parity_cfg old_cfg, new_cfg, cur_cfg;
    int rc;
    int rrc;
    if (rolled_back)
        *rolled_back = 0;
    if (err && err_cap)
        err[0] = '\0';
    if (!fc || !p) {
        set_err(err, err_cap, "apply: NULL fc/profile");
        return -1;
    }
    if (app_drone_control_validate(p, err, err_cap) != 0)
        return -1;
    if (fc_control_is_armed(fc)) {
        set_err(err, err_cap, "ARM/flight: изменение PID/рейтов/фильтров запрещено");
        return -2;
    }
    if (fc_control_read(fc, &old_cfg) != 0 || app_drone_control_to_cfg(p, &new_cfg) != 0) {
        set_err(err, err_cap, "apply: cannot read old PG");
        return -1;
    }
    if (app_drone_control_cfg_matches(p, &old_cfg))
        return 0;
    rc = fc_control_apply(fc, &new_cfg);
    if (rc == -2) {
        set_err(err, err_cap, "ARM/flight: изменение PID/рейтов/фильтров запрещено");
        return -2;
    }
    if (rc != 0) {
        set_err(err, err_cap, "apply: host apply rejected");
        return -1;
    }
    if (fc_control_read(fc, &cur_cfg) != 0 || !app_drone_control_cfg_matches(p, &cur_cfg)) {
        rrc = fc_control_apply(fc, &old_cfg);
        if (rolled_back)
            *rolled_back = (rrc == 0) ? 1 : 0;
        set_err(err, err_cap, "apply: readback mismatch");
        return (rrc == 0) ? -3 : -4;
    }
    if (save_nvm) {
        if (fc_control_save_nvm(fc) != 0) {
            rrc = fc_control_apply(fc, &old_cfg);
            if (rolled_back)
                *rolled_back = (rrc == 0) ? 1 : 0;
            set_err(err, err_cap, "apply: NVM save failed");
            return (rrc == 0) ? -5 : -4;
        }
    }
    return 0;
}

/* ============================== T-219 field edit ========================== */

static int field_clamp(int v, int lo, int hi) {
    if (v < lo)
        return lo;
    if (v > hi)
        return hi;
    return v;
}

int app_drone_control_field_get(const app_drone_control_profile *p, int field, int *out) {
    if (!p || !out || field < 0 || field >= APP_DRONE_CONTROL_FIELD_COUNT)
        return 0;
    if (field < 15) {
        int axis = field % 3;
        switch (field / 3) {
        case 0: *out = p->p[axis]; break;
        case 1: *out = p->i[axis]; break;
        case 2: *out = p->d[axis]; break;
        case 3: *out = p->f[axis]; break;
        default: *out = p->d_min[axis]; break;
        }
        return 1;
    }
    if (field < 24) {
        int axis = (field - 15) % 3;
        switch ((field - 15) / 3) {
        case 0: *out = p->rc_rate[axis]; break;
        case 1: *out = p->rate[axis]; break;
        default: *out = p->expo[axis]; break;
        }
        return 1;
    }
    switch (field) {
    case APP_DC_F_TPA_RATE: *out = p->tpa_rate_pct; break;
    case APP_DC_F_TPA_BP: *out = p->tpa_breakpoint_us; break;
    case APP_DC_F_AG_GAIN: *out = p->anti_gravity_gain; break;
    case APP_DC_F_FF_BOOST: *out = p->feedforward_boost; break;
    case APP_DC_F_GYRO_LPF_MIN: *out = p->gyro_lpf_min_hz; break;
    case APP_DC_F_GYRO_LPF_MAX: *out = p->gyro_lpf_max_hz; break;
    case APP_DC_F_DTERM_LPF_MIN: *out = p->dterm_lpf_min_hz; break;
    case APP_DC_F_DTERM_LPF_MAX: *out = p->dterm_lpf_max_hz; break;
    case APP_DC_F_MINTHROTTLE: *out = p->minthrottle_us; break;
    case APP_DC_F_MAXTHROTTLE: *out = p->maxthrottle_us; break;
    case APP_DC_F_MINCOMMAND: *out = p->mincommand_us; break;
    default: return 0;
    }
    return 1;
}

int app_drone_control_field_step(app_drone_control_profile *p, int field, int delta) {
    app_drone_control_profile old;
    int v = 0;
    int step = 1;
    if (!p || delta == 0 || !app_drone_control_field_get(p, field, &v))
        return 0;
    old = *p;
    if (field >= APP_DC_F_GYRO_LPF_MIN && field <= APP_DC_F_DTERM_LPF_MAX)
        step = 10;
    else if (field >= APP_DC_F_TPA_BP && field <= APP_DC_F_TPA_BP)
        step = 25;
    else if (field >= APP_DC_F_MINTHROTTLE)
        step = 5;
    v += delta > 0 ? step : -step;
    if (field < 15) {
        int axis = field % 3;
        int lo = 0, hi = 255;
        switch (field / 3) {
        case 3: hi = 2000; break; /* F */
        case 4: hi = p->d[axis] < 255 ? p->d[axis] : 255; break;
        default: break;
        }
        v = field_clamp(v, lo, hi);
        switch (field / 3) {
        case 0: p->p[axis] = v; break;
        case 1: p->i[axis] = v; break;
        case 2: p->d[axis] = v; break;
        case 3: p->f[axis] = v; break;
        default: p->d_min[axis] = v; break;
        }
    } else if (field < 24) {
        int axis = (field - 15) % 3;
        switch ((field - 15) / 3) {
        case 0: p->rc_rate[axis] = field_clamp(v, 1, 100); break;
        case 1: p->rate[axis] = field_clamp(v, 0, 200); break;
        default: p->expo[axis] = field_clamp(v, 0, 100); break;
        }
    } else {
        switch (field) {
        case APP_DC_F_TPA_RATE: p->tpa_rate_pct = field_clamp(v, 0, 100); break;
        case APP_DC_F_TPA_BP: p->tpa_breakpoint_us = field_clamp(v, 1000, 2000); break;
        case APP_DC_F_AG_GAIN: p->anti_gravity_gain = field_clamp(v, 0, 255); break;
        case APP_DC_F_FF_BOOST: p->feedforward_boost = field_clamp(v, 0, 100); break;
        case APP_DC_F_GYRO_LPF_MIN: p->gyro_lpf_min_hz = field_clamp(v, p->dyn_lpf ? 10 : 0, 2000); break;
        case APP_DC_F_GYRO_LPF_MAX:
            p->gyro_lpf_max_hz = field_clamp(v, p->gyro_lpf_min_hz, 3000);
            break;
        case APP_DC_F_DTERM_LPF_MIN:
            p->dterm_lpf_min_hz = field_clamp(v, p->dyn_lpf ? 10 : 0, 2000);
            break;
        case APP_DC_F_DTERM_LPF_MAX:
            p->dterm_lpf_max_hz = field_clamp(v, p->dterm_lpf_min_hz, 3000);
            break;
        case APP_DC_F_MINTHROTTLE:
            p->minthrottle_us = field_clamp(v, 1000, 2000);
            if (p->maxthrottle_us < p->minthrottle_us)
                p->maxthrottle_us = p->minthrottle_us;
            if (p->mincommand_us > p->minthrottle_us)
                p->mincommand_us = p->minthrottle_us;
            break;
        case APP_DC_F_MAXTHROTTLE:
            p->maxthrottle_us = field_clamp(v, p->minthrottle_us, 2000);
            break;
        case APP_DC_F_MINCOMMAND:
            p->mincommand_us = field_clamp(v, 900, p->minthrottle_us);
            break;
        default: break;
        }
    }
    if (app_drone_control_validate(p, NULL, 0u) != 0) {
        *p = old;
        return 0;
    }
    return memcmp(&old, p, sizeof(old)) != 0 ? 1 : 0;
}

/* ============================== T-219 reconcile =========================== */

int app_drone_control_reconcile_fc(struct fc_ctx *fc, const app_drone_control_profile *saved,
                                   app_drone_control_profile *out, int *external_changed,
                                   char *err, size_t err_cap) {
    bf_host_parity_cfg cfg;
    app_drone_control_profile bf;
    if (external_changed)
        *external_changed = 0;
    if (!fc || !out) {
        set_err(err, err_cap, "reconcile: NULL fc/out");
        return -1;
    }
    if (fc_control_read(fc, &cfg) != 0) {
        set_err(err, err_cap, "reconcile: FC read failed");
        return -1;
    }
    memset(&bf, 0, sizeof(bf));
    app_drone_control_from_cfg(&cfg, &bf);
    bf.profile_version = APP_DRONE_CONTROL_FORMAT_VERSION;
    if (saved) {
        snprintf(bf.drone_id, sizeof(bf.drone_id), "%s", saved->drone_id);
        snprintf(bf.name, sizeof(bf.name), "%s", saved->name);
        snprintf(bf.class_name, sizeof(bf.class_name), "%s", saved->class_name);
        snprintf(bf.source, sizeof(bf.source), "%s", saved->source);
        snprintf(bf.notes, sizeof(bf.notes), "%s", saved->notes);
        if (saved->profile_version > 0)
            bf.profile_version = saved->profile_version;
        if (external_changed)
            *external_changed = app_drone_control_cfg_matches(saved, &cfg) ? 0 : 1;
    }
    *out = bf;
    return 0;
}

/* ============================== service state ============================ */

void app_drone_control_state_init(app_drone_control_state *st) {
    if (!st)
        return;
    memset(st, 0, sizeof(*st));
    app_drone_control_default_for_drone_id("drone_5_freestyle", &st->draft);
    app_drone_control_default_for_drone_id("drone_5_freestyle", &st->committed);
}

int app_drone_control_set_active(app_drone_control_state *st,
                                 const app_drone_control_profile *p, char *err, size_t err_cap) {
    if (!st || !p) {
        set_err(err, err_cap, "state: NULL");
        return -1;
    }
    if (app_drone_control_validate(p, err, err_cap) != 0)
        return -1;
    snprintf(st->active_drone_id, sizeof(st->active_drone_id), "%s", p->drone_id);
    st->committed = *p;
    st->draft = *p;
    st->dirty = 0;
    return 0;
}

void app_drone_control_mark_dirty(app_drone_control_state *st,
                                  const app_drone_control_profile *draft) {
    if (!st)
        return;
    if (draft)
        st->draft = *draft;
    st->dirty = 1;
}

void app_drone_control_discard_dirty(app_drone_control_state *st) {
    if (!st)
        return;
    st->draft = st->committed;
    st->dirty = 0;
}

int app_drone_control_commit_fc(app_drone_control_state *st, struct fc_ctx *fc, int save_nvm,
                                char *err, size_t err_cap) {
    int rolled = 0;
    int rc;
    if (!st || !fc) {
        set_err(err, err_cap, "state: NULL fc");
        return -1;
    }
    if (!st->dirty)
        return 0;
    rc = app_drone_control_apply_to_fc(fc, &st->draft, save_nvm, &rolled, err, err_cap);
    st->last_error_code = rc;
    if (rc != 0) {
        snprintf(st->last_error, sizeof(st->last_error), "%s", (err && err[0]) ? err : "apply failed");
        if (rolled)
            st->rollbacks++;
        return rc;
    }
    st->committed = st->draft;
    st->dirty = 0;
    st->applies++;
    st->last_error[0] = '\0';
    return 0;
}

/* ============================== web store ================================ */

int app_drone_control_store_to_json(const app_drone_control_profile *profiles, int count,
                                    const char *active_id, char *out, size_t cap,
                                    size_t *out_len) {
    size_t pos = 0u;
    char tmp[8192];
    size_t tlen = 0u;
    if (!out || cap == 0u || count < 0 || (count > 0 && !profiles))
        return -1;
    if (appendf(out, cap, &pos,
                "{\"format_version\":1,\"$schema\":\"urn:fuckpv:schema:drone_control_store:v1\","
                "\"active_drone_id\":") != 0 ||
        append_json_str(out, cap, &pos, active_id ? active_id : "") != 0 ||
        appendf(out, cap, &pos, ",\"profiles\":{") != 0)
        return -1;
    for (int i = 0; i < count; i++) {
        if (app_drone_control_to_json(&profiles[i], tmp, sizeof(tmp), &tlen, 0) != 0)
            return -1;
        if (appendf(out, cap, &pos, "%s\"%s\":", i ? "," : "", profiles[i].drone_id) != 0 ||
            appendf(out, cap, &pos, "%.*s", (int)tlen, tmp) != 0)
            return -1;
    }
    if (appendf(out, cap, &pos, "}}") != 0)
        return -1;
    if (out_len)
        *out_len = pos;
    return 0;
}

int app_drone_control_store_from_json(const char *json, size_t len,
                                      app_drone_control_profile *profiles, int max_profiles,
                                      int *count, char *active_id, size_t active_cap,
                                      char *err, size_t err_cap) {
    const char *end;
    const char *top;
    const char *top_end;
    const char *vs, *ve;
    const char *pv, *pv_end;
    int fv = 0;
    if (err && err_cap)
        err[0] = '\0';
    if (count)
        *count = 0;
    if (active_id && active_cap)
        active_id[0] = '\0';
    if (!json || len == 0u || !profiles || !count) {
        set_err(err, err_cap, "store: invalid arguments");
        return -1;
    }
    end = json + len;
    top = js_skip_ws(json, end);
    if (top >= end || *top != '{' || !(top_end = js_skip_value(top, end, 0)) ||
        js_skip_ws(top_end, end) != end) {
        set_err(err, err_cap, "store: broken JSON");
        return -1;
    }
    if (!find_member_in(top, top_end, "format_version", &vs, &ve) || !span_int(vs, ve, &fv) ||
        fv != 1) {
        set_err(err, err_cap, "store: unsupported format_version");
        return -1;
    }
    if (find_member_in(top, top_end, "active_drone_id", &vs, &ve)) {
        if (!span_str(vs, ve, active_id, active_cap)) {
            set_err(err, err_cap, "store: invalid active_drone_id");
            return -1;
        }
    }
    if (!find_member_in(top, top_end, "profiles", &pv, &pv_end)) {
        set_err(err, err_cap, "store: profiles missing");
        return -1;
    }
    {
        jobj_it it;
        char k[APP_DRONE_CONTROL_ID_MAX];
        if (jobj_begin(pv, pv_end, &it) != 0) {
            set_err(err, err_cap, "store: profiles must be an object");
            return -1;
        }
        for (;;) {
            int r = jobj_next(&it, k, sizeof(k), &vs, &ve);
            if (r < 0) {
                set_err(err, err_cap, "store: broken profiles object");
                return -1;
            }
            if (r == 0)
                break;
            if (*count >= max_profiles)
                break;
            if (ve - vs >= 8192) {
                set_err(err, err_cap, "store: profile too large");
                return -1;
            }
            {
                char tmp[8192];
                size_t n = (size_t)(ve - vs);
                char perr[128];
                memcpy(tmp, vs, n);
                tmp[n] = '\0';
                if (app_drone_control_parse_json(tmp, n, &profiles[*count], perr, sizeof(perr),
                                                 NULL, 0u) == 0) {
                    if (!profiles[*count].drone_id[0])
                        snprintf(profiles[*count].drone_id,
                                 sizeof(profiles[*count].drone_id), "%s", k);
                    (*count)++;
                } else {
                    set_err(err, err_cap, "store: corrupt profile skipped");
                    return -1;
                }
            }
        }
    }
    if (*count == 0) {
        set_err(err, err_cap, "store: no profiles");
        return -1;
    }
    return 0;
}

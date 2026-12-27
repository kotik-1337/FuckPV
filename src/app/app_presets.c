/* app_presets.c — T-206: сканирование presets/ и метаданных пресетов дрона. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_presets.h"
#include "app_paths.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#include <sys/types.h>
#endif

static void copy_str(char *dst, size_t cap, const char *src) {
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

static int ends_with(const char *s, const char *suffix) {
    size_t ls;
    size_t lx;
    if (!s || !suffix)
        return 0;
    ls = strlen(s);
    lx = strlen(suffix);
    return ls >= lx && strcmp(s + ls - lx, suffix) == 0;
}

static int starts_with(const char *s, const char *prefix) {
    size_t lp;
    if (!s || !prefix)
        return 0;
    lp = strlen(prefix);
    return strncmp(s, prefix, lp) == 0;
}

static char *read_text(const char *path, size_t max_len) {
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
    if (sz < 0 || (size_t)sz > max_len || fseek(f, 0, SEEK_SET) != 0) {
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

static int is_dir_path(const char *path) {
#ifdef _WIN32
    DWORD a = GetFileAttributesA(path);
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

/* ------------------------------------------------------------ JSON helpers */

static const char *json_skip_ws(const char *p) {
    while (*p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

static const char *json_skip_string(const char *p) {
    if (!p || *p != '"')
        return NULL;
    p++;
    while (*p) {
        if (*p == '\\' && p[1]) {
            p += 2;
        } else if (*p == '"') {
            return p + 1;
        } else {
            p++;
        }
    }
    return NULL;
}

static const char *json_skip_value(const char *p) {
    p = json_skip_ws(p);
    if (*p == '"')
        return json_skip_string(p);
    if (*p == '{' || *p == '[') {
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                p = json_skip_string(p);
                if (!p)
                    return NULL;
                continue;
            }
            if (*p == '{' || *p == '[')
                depth++;
            else if (*p == '}' || *p == ']') {
                depth--;
                if (depth == 0)
                    return p + 1;
            }
            p++;
        }
        return NULL;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ' && *p != '\t' && *p != '\r' &&
           *p != '\n')
        p++;
    return p;
}

static int hexval(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static size_t utf8_put(char *out, size_t cap, size_t n, uint32_t cp) {
    if (cp < 0x80u) {
        if (n + 1u < cap)
            out[n++] = (char)cp;
    } else if (cp < 0x800u) {
        if (n + 2u < cap) {
            out[n++] = (char)(0xC0u | (cp >> 6));
            out[n++] = (char)(0x80u | (cp & 0x3Fu));
        }
    } else {
        if (n + 3u < cap) {
            out[n++] = (char)(0xE0u | (cp >> 12));
            out[n++] = (char)(0x80u | ((cp >> 6) & 0x3Fu));
            out[n++] = (char)(0x80u | (cp & 0x3Fu));
        }
    }
    return n;
}

static void json_parse_str(const char **pp, char *out, size_t cap) {
    const char *p = *pp;
    size_t n = 0u;
    if (!p || *p != '"') {
        if (out && cap)
            out[0] = '\0';
        return;
    }
    p++;
    while (*p && *p != '"') {
        unsigned char c = (unsigned char)*p++;
        if (c == '\\' && *p) {
            char e = *p++;
            switch (e) {
            case 'n':
                c = '\n';
                break;
            case 'r':
                c = '\r';
                break;
            case 't':
                c = '\t';
                break;
            case 'u': {
                int h0 = hexval(p[0]);
                int h1 = p[0] ? hexval(p[1]) : -1;
                int h2 = p[1] ? hexval(p[2]) : -1;
                int h3 = p[2] ? hexval(p[3]) : -1;
                if (h0 >= 0 && h1 >= 0 && h2 >= 0 && h3 >= 0) {
                    uint32_t cp = (uint32_t)((h0 << 12) | (h1 << 8) | (h2 << 4) | h3);
                    p += 4;
                    if (out && cap && n < cap - 1u)
                        n = utf8_put(out, cap, n, cp);
                    continue;
                }
                c = 'u';
                break;
            }
            default:
                c = (unsigned char)e;
                break;
            }
        }
        if (out && cap > 0u && n + 1u < cap)
            out[n++] = (char)c;
    }
    if (out && cap > 0u)
        out[n] = '\0';
    if (*p == '"')
        p++;
    *pp = p;
}

static int json_find_key(const char *obj, const char *end, const char *key, const char **val) {
    const char *p = obj;
    if (!obj || !key || !val)
        return 0;
    if (*p == '{')
        p++;
    while (p && *p && (!end || p < end)) {
        const char *keystart;
        char kbuf[64];
        p = json_skip_ws(p);
        if (*p == '}' || *p == '\0')
            return 0;
        if (*p == ',') {
            p++;
            continue;
        }
        if (*p != '"')
            return 0;
        keystart = p;
        p = json_skip_string(p);
        if (!p)
            return 0;
        {
            const char *kp = keystart;
            json_parse_str(&kp, kbuf, sizeof(kbuf));
        }
        p = json_skip_ws(p);
        if (*p != ':')
            return 0;
        p = json_skip_ws(p + 1);
        if (strcmp(kbuf, key) == 0) {
            *val = p;
            return 1;
        }
        p = json_skip_value(p);
        if (!p)
            return 0;
    }
    return 0;
}

static int json_get_str(const char *obj, const char *end, const char *key, char *out,
                        size_t cap) {
    const char *v = NULL;
    const char *p;
    if (!json_find_key(obj, end, key, &v) || !v || *v != '"')
        return 0;
    p = v;
    json_parse_str(&p, out, cap);
    return 1;
}

static int json_get_num(const char *obj, const char *end, const char *key, double *out) {
    const char *v = NULL;
    char *ep = NULL;
    double x;
    if (!json_find_key(obj, end, key, &v) || !v)
        return 0;
    x = strtod(v, &ep);
    if (ep == v)
        return 0;
    if (out)
        *out = x;
    return 1;
}

static int json_get_int(const char *obj, const char *end, const char *key, int *out) {
    double d;
    if (!json_get_num(obj, end, key, &d))
        return 0;
    if (out)
        *out = (int)(d >= 0.0 ? d + 0.5 : d - 0.5);
    return 1;
}

static int json_get_obj(const char *obj, const char *end, const char *key, const char **ds,
                        const char **de) {
    const char *v = NULL;
    const char *e;
    if (!json_find_key(obj, end, key, &v) || !v || *v != '{')
        return 0;
    e = json_skip_value(v);
    if (!e)
        return 0;
    if (ds)
        *ds = v;
    if (de)
        *de = e;
    return 1;
}

/* Первый объект массива по ключу: возвращает границы '{'..'}' без '}'. */
static int json_get_first_array_obj(const char *obj, const char *end, const char *key,
                                    const char **ds, const char **de) {
    const char *v = NULL;
    v = NULL;
    if (!json_find_key(obj, end, key, &v) || !v || *v != '[')
        return 0;
    v = json_skip_ws(v + 1);
    if (*v != '{')
        return 0;
    {
        const char *e = json_skip_value(v);
        if (!e)
            return 0;
        if (ds)
            *ds = v;
        if (de)
            *de = e;
    }
    return 1;
}

/* ------------------------------------------------------------ fs helpers */

static int list_dir(const char *dir, char names[][128], int max) {
    int n = 0;
#ifdef _WIN32
    char pat[1100];
    WIN32_FIND_DATAA fd;
    HANDLE h;
    if (snprintf(pat, sizeof(pat), "%s/*", dir) >= (int)sizeof(pat))
        return 0;
    h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return 0;
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0)
            continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
            continue;
        if (n >= max)
            break;
        copy_str(names[n], 128u, fd.cFileName);
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
#else
    DIR *d = opendir(dir);
    struct dirent *e;
    if (!d)
        return 0;
    while ((e = readdir(d)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
            continue;
        if (n >= max)
            break;
        copy_str(names[n], 128u, e->d_name);
        n++;
    }
    closedir(d);
#endif
    return n;
}

static void append_warn(char *warn, size_t cap, const char *msg) {
    size_t n;
    if (!warn || cap == 0u)
        return;
    n = strlen(warn);
    if (n + 1u >= cap)
        return;
    snprintf(warn + n, cap - n, "%s%s", n ? "; " : "", msg);
}

static void stem_of(const char *filename, char *out, size_t cap) {
    size_t n = strlen(filename);
    if (n >= 5u && strcmp(filename + n - 5u, ".json") == 0)
        n -= 5u;
    if (n >= cap)
        n = cap - 1u;
    memcpy(out, filename, n);
    out[n] = '\0';
}

static int fmt_inch(char *out, size_t cap, double meters) {
    double inch = meters / 0.0254;
    double r = (double)((int)(inch * 10.0 + (inch >= 0.0 ? 0.5 : -0.5))) / 10.0;
    if (r <= 0.0)
        return 0;
    if (r == (double)(int)r)
        snprintf(out, cap, "%.0f", r);
    else
        snprintf(out, cap, "%.1f", r);
    return 1;
}

static int parse_preset_file(const char *path, const char *filename, app_preset_info *it) {
    char *text = read_text(path, 4u * 1024u * 1024u);
    const char *body_s;
    const char *body_e;
    const char *pt_s;
    const char *pt_e;
    const char *bat_s;
    const char *bat_e;
    const char *vl_s;
    const char *vl_e;
    const char *mot_s;
    const char *mot_e;
    const char *prop_s;
    const char *prop_e;
    double dry_mass = 0.0;
    double bat_mass = 0.0;
    double cap_ah = 0.0;
    double prop_d = 0.0;
    double prop_p = 0.0;
    int motor_count = 0;
    int cells = 0;
    int blades = 0;
    int kv = 0;
    int tx = 0;
    int have_dry;
    int have_bat_mass;
    int have_auw = 0;
    int have_tx = 0;
    char chemistry[24];
    char name[160];
    char cls[64];
    char prop_txt[64];
    char battery_txt[96];
    char sub[192];
    int fmt_ver = 0;
    int kind_ok = 0;
    size_t cap;

    if (!text)
        return 0;
    if (!json_get_int(text, NULL, "format_version", &fmt_ver) || fmt_ver != 2) {
        free(text);
        return 0;
    }
    {
        char kind[32];
        if (!json_get_str(text, NULL, "kind", kind, sizeof(kind)) ||
            strcmp(kind, "pt_drone") != 0) {
            free(text);
            return 0;
        }
        kind_ok = 1;
    }
    if (!json_get_str(text, NULL, "name", name, sizeof(name)) || !name[0]) {
        free(text);
        return 0;
    }
    if (!json_get_obj(text, NULL, "body", &body_s, &body_e)) {
        free(text);
        return 0;
    }
    if (!json_get_obj(text, NULL, "powertrain", &pt_s, &pt_e)) {
        free(text);
        return 0;
    }
    cls[0] = '\0';
    (void)json_get_str(text, NULL, "class", cls, sizeof(cls));

    have_dry = json_get_num(body_s, body_e, "dry_mass_kg", &dry_mass) && dry_mass > 0.0;
    have_bat_mass = json_get_num(body_s, body_e, "battery_mass_kg", &bat_mass) && bat_mass > 0.0;
    if (have_dry || have_bat_mass) {
        double auw = (have_dry ? dry_mass : 0.0) + (have_bat_mass ? bat_mass : 0.0);
        if (auw > 0.0 && auw < 100.0) {
            it->auw_g = (uint16_t)(auw * 1000.0 + 0.5);
            have_auw = 1;
        }
    }
    if (json_get_obj(pt_s, pt_e, "battery", &bat_s, &bat_e)) {
        (void)json_get_int(bat_s, bat_e, "cells_series", &cells);
        if (json_get_num(bat_s, bat_e, "cap_ah_cell", &cap_ah) && cap_ah > 0.0)
            it->cap_mah = (uint16_t)(cap_ah * 1000.0 + 0.5);
        chemistry[0] = '\0';
        (void)json_get_str(bat_s, bat_e, "chemistry", chemistry, sizeof(chemistry));
    } else {
        chemistry[0] = '\0';
    }
    if (json_get_first_array_obj(pt_s, pt_e, "motor", &mot_s, &mot_e)) {
        (void)json_get_int(mot_s, mot_e, "kv", &kv);
        (void)json_get_int(pt_s, pt_e, "motor_count", &motor_count);
        if (motor_count <= 0)
            motor_count = 4;
    }
    if (json_get_first_array_obj(pt_s, pt_e, "prop", &prop_s, &prop_e)) {
        (void)json_get_num(prop_s, prop_e, "diameter_m", &prop_d);
        (void)json_get_num(prop_s, prop_e, "pitch_m", &prop_p);
        (void)json_get_int(prop_s, prop_e, "blades", &blades);
    }
    if (json_get_obj(text, NULL, "video_link", &vl_s, &vl_e)) {
        double dbm = 0.0;
        if (json_get_num(vl_s, vl_e, "tx_power_dbm", &dbm)) {
            tx = (int)(dbm + 0.5);
            if (tx >= 0 && tx <= 40) {
                it->tx_power_dbm = (uint8_t)tx;
                have_tx = 1;
            }
        }
    }
    free(text);
    if (!kind_ok)
        return 0;
    it->cells_series = (uint8_t)(cells > 0 && cells < 256 ? cells : 0);
    it->motor_kv = (uint16_t)(kv > 0 && kv < 65536 ? kv : 0);

    stem_of(filename, it->id, sizeof(it->id));
    copy_str(it->filename, sizeof(it->filename), filename);
    copy_str(it->name, sizeof(it->name), name);
    copy_str(it->class_name, sizeof(it->class_name), cls);

    battery_txt[0] = '\0';
    if (cells > 0)
        snprintf(battery_txt, sizeof(battery_txt), "%dS %umAh %s", cells, (unsigned)it->cap_mah,
                 chemistry[0] ? chemistry : "LiPo");
    else if (chemistry[0])
        copy_str(battery_txt, sizeof(battery_txt), chemistry);
    prop_txt[0] = '\0';
    {
        char ds[16];
        char ps[16];
        if (prop_d > 0.0 && fmt_inch(ds, sizeof(ds), prop_d)) {
            if (prop_p > 0.0 && fmt_inch(ps, sizeof(ps), prop_p))
                snprintf(prop_txt, sizeof(prop_txt), "%s\xC3\x97%s\xC3\x97%d", ds, ps,
                         blades > 0 ? blades : 3);
            else
                snprintf(prop_txt, sizeof(prop_txt), "%s\"", ds);
        }
    }
    sub[0] = '\0';
    if (motor_count > 0 && kv > 0)
        snprintf(sub, sizeof(sub), "%d\xC3\x97%dKV", motor_count, kv);
    if (battery_txt[0]) {
        size_t n = strlen(sub);
        if (n + 2u < sizeof(sub))
            snprintf(sub + n, sizeof(sub) - n, "%s%s", n ? " \xC2\xB7 " : "", battery_txt);
    }
    if (prop_txt[0]) {
        size_t n = strlen(sub);
        if (n + 2u < sizeof(sub))
            snprintf(sub + n, sizeof(sub) - n, "%s%s", n ? " \xC2\xB7 " : "", prop_txt);
    }
    if (!sub[0] && cls[0])
        copy_str(sub, sizeof(sub), cls);
    copy_str(it->subtitle, sizeof(it->subtitle), sub);

    it->meta_ru[0] = '\0';
    it->meta_en[0] = '\0';
    if (have_auw && have_tx) {
        snprintf(it->meta_ru, sizeof(it->meta_ru), "AUW %u \xD0\xB3 \xC2\xB7 VTX %u \xD0\xB4\xD0\x91\xD0\xBC",
                 (unsigned)it->auw_g, (unsigned)it->tx_power_dbm);
        snprintf(it->meta_en, sizeof(it->meta_en), "AUW %u g \xC2\xB7 VTX %u dBm",
                 (unsigned)it->auw_g, (unsigned)it->tx_power_dbm);
    } else if (have_auw) {
        snprintf(it->meta_ru, sizeof(it->meta_ru), "AUW %u \xD0\xB3", (unsigned)it->auw_g);
        snprintf(it->meta_en, sizeof(it->meta_en), "AUW %u g", (unsigned)it->auw_g);
    } else if (have_tx) {
        snprintf(it->meta_ru, sizeof(it->meta_ru), "VTX %u \xD0\xB4\xD0\x91\xD0\xBC",
                 (unsigned)it->tx_power_dbm);
        snprintf(it->meta_en, sizeof(it->meta_en), "VTX %u dBm",
                 (unsigned)it->tx_power_dbm);
    }
    cap = strlen(path);
    if (cap + 1u > sizeof(it->path))
        return 0;
    memcpy(it->path, path, cap + 1u);
    return 1;
}

static int canonical_rank(const char *id) {
    if (strcmp(id, "drone_3_cinewhoop") == 0)
        return 0;
    if (strcmp(id, "drone_5_freestyle") == 0)
        return 1;
    if (strcmp(id, "drone_7_longrange") == 0)
        return 2;
    return 3;
}

static int cmp_presets(const void *a, const void *b) {
    const app_preset_info *x = (const app_preset_info *)a;
    const app_preset_info *y = (const app_preset_info *)b;
    int rx = canonical_rank(x->id);
    int ry = canonical_rank(y->id);
    if (rx != ry)
        return (rx < ry) ? -1 : 1;
    return strcmp(x->filename, y->filename);
}

int app_presets_scan(const char *presets_dir, app_presets_list *out, char *warn,
                     size_t warn_cap) {
    char names[256][128];
    int n;
    int i;
    if (warn && warn_cap)
        warn[0] = '\0';
    if (!presets_dir || !out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (!is_dir_path(presets_dir)) {
        append_warn(warn, warn_cap, "presets dir not found");
        return 0;
    }
    n = list_dir(presets_dir, names, 256);
    for (i = 0; i < n; i++) {
        char path[1200];
        app_preset_info it;
        if (!starts_with(names[i], "drone_") || !ends_with(names[i], ".json"))
            continue;
        if (!app_paths_join(path, sizeof(path), presets_dir, names[i]))
            continue;
        if (out->count >= APP_PRESETS_MAX) {
            out->skipped++;
            continue;
        }
        memset(&it, 0, sizeof(it));
        if (!parse_preset_file(path, names[i], &it)) {
            char msg[220];
            snprintf(msg, sizeof(msg), "preset '%s': invalid or incomplete JSON", names[i]);
            append_warn(warn, warn_cap, msg);
            out->skipped++;
            continue;
        }
        out->items[out->count++] = it;
    }
    if (out->count > 1)
        qsort(out->items, (size_t)out->count, sizeof(out->items[0]), cmp_presets);
    return out->count;
}

int app_presets_find_id(const app_presets_list *list, const char *id) {
    int i;
    if (!list || !id || !id[0])
        return -1;
    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].id, id) == 0)
            return i;
    }
    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].filename, id) == 0)
            return i;
    }
    return -1;
}

int app_presets_find_path(const app_presets_list *list, const char *path) {
    int i;
    char norm[1100];
    size_t n;
    if (!list || !path || !path[0])
        return -1;
    copy_str(norm, sizeof(norm), path);
    for (n = 0u; norm[n]; n++) {
        if (norm[n] == '\\')
            norm[n] = '/';
    }
    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].path, norm) == 0)
            return i;
    }
    for (i = 0; i < list->count; i++) {
        size_t fnlen = strlen(list->items[i].filename);
        size_t plen = strlen(norm);
        if (plen >= fnlen && strcmp(norm + plen - fnlen, list->items[i].filename) == 0) {
            if (plen == fnlen || norm[plen - fnlen - 1u] == '/')
                return i;
        }
        if (strcmp(norm, list->items[i].id) == 0)
            return i;
    }
    return -1;
}

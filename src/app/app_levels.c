/* app_levels.c — T-174: сканирование levels/ и чтение метаданных уровней. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_levels.h"
#include "app_paths.h"

#include <ctype.h>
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
                    if (out && cap)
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

static int json_get_str(const char *obj, const char *end, const char *key, char *out, size_t cap) {
    const char *v = NULL;
    const char *p;
    if (!json_find_key(obj, end, key, &v) || !v || *v != '"')
        return 0;
    p = v;
    json_parse_str(&p, out, cap);
    return 1;
}

static int json_get_int(const char *obj, const char *end, const char *key, int *out) {
    const char *v = NULL;
    char *ep = NULL;
    long x;
    if (!json_find_key(obj, end, key, &v) || !v)
        return 0;
    x = strtol(v, &ep, 10);
    if (ep == v)
        return 0;
    *out = (int)x;
    return 1;
}

/* Извлекает объект "meta" из level.json: start/end указывают на '{'..'}'. */
static int json_find_meta(const char *json, const char **obj_start, const char **obj_end) {
    const char *v = NULL;
    const char *e;
    if (!json_find_key(json, NULL, "meta", &v) || !v || *v != '{')
        return 0;
    e = json_skip_value(v);
    if (!e)
        return 0;
    *obj_start = v;
    *obj_end = e;
    return 1;
}

/* ------------------------------------------------------------ YAML helpers */

static void yaml_unquote(char *s) {
    size_t n;
    char q;
    if (!s || !s[0])
        return;
    q = s[0];
    if (q != '\'' && q != '"')
        return;
    n = strlen(s);
    if (n >= 2u && s[n - 1u] == q) {
        memmove(s, s + 1, n - 2u);
        s[n - 2u] = '\0';
    }
}

static void yaml_parse(const char *text, app_level_info *it) {
    const char *line = text;
    int in_meta = 0;
    while (line && *line) {
        const char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        const char *p = line;
        const char *lend = line + len;
        while (lend > p && (lend[-1] == '\r' || lend[-1] == ' ' || lend[-1] == '\t'))
            lend--;
        if ((size_t)(lend - p) > 0u && p[0] != '#' && p[0] != ' ' && p[0] != '\t') {
            in_meta = ((size_t)(lend - p) >= 5u && strncmp(p, "meta:", 5) == 0);
        } else if (in_meta && (size_t)(lend - p) > 2u && p[0] == ' ' && p[1] == ' ') {
            const char *colon;
            char key[64];
            char val[512];
            size_t klen;
            size_t vlen;
            p += 2;
            colon = memchr(p, ':', (size_t)(lend - p));
            if (!colon)
                goto next;
            klen = (size_t)(colon - p);
            if (klen == 0u || klen >= sizeof(key))
                goto next;
            memcpy(key, p, klen);
            key[klen] = '\0';
            p = colon + 1;
            while (p < lend && (*p == ' ' || *p == '\t'))
                p++;
            vlen = (size_t)(lend - p);
            if (vlen >= sizeof(val))
                vlen = sizeof(val) - 1u;
            memcpy(val, p, vlen);
            val[vlen] = '\0';
            if (strcmp(key, "id") == 0) {
                yaml_unquote(val);
                copy_str(it->id, sizeof(it->id), val);
            } else if (strcmp(key, "name") == 0) {
                yaml_unquote(val);
                copy_str(it->name, sizeof(it->name), val);
            } else if (strcmp(key, "name_ru") == 0) {
                yaml_unquote(val);
                copy_str(it->name_ru, sizeof(it->name_ru), val);
            } else if (strcmp(key, "name_en") == 0) {
                yaml_unquote(val);
                copy_str(it->name_en, sizeof(it->name_en), val);
            } else if (strcmp(key, "description") == 0) {
                yaml_unquote(val);
                copy_str(it->description, sizeof(it->description), val);
            } else if (strcmp(key, "description_ru") == 0) {
                yaml_unquote(val);
                copy_str(it->description_ru, sizeof(it->description_ru), val);
            } else if (strcmp(key, "description_en") == 0) {
                yaml_unquote(val);
                copy_str(it->description_en, sizeof(it->description_en), val);
            } else if (strcmp(key, "mode") == 0) {
                yaml_unquote(val);
                copy_str(it->mode, sizeof(it->mode), val);
            } else if (strcmp(key, "difficulty") == 0) {
                int d = atoi(val);
                if (d < 0)
                    d = 0;
                if (d > 5)
                    d = 5;
                it->difficulty = d;
            } else if (strcmp(key, "tags") == 0) {
                char *b = val;
                char *e;
                yaml_unquote(val);
                b = val;
                while (*b == '[' || *b == ' ' || *b == '\'')
                    b++;
                e = b + strlen(b);
                while (e > b && (e[-1] == ']' || e[-1] == ' ' || e[-1] == '\'' || e[-1] == ',' ||
                                 e[-1] == '\n'))
                    e--;
                *e = '\0';
                copy_str(it->tags, sizeof(it->tags), b);
            }
        }
    next:
        if (!nl)
            break;
        line = nl + 1;
    }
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

static int find_mtlvl(const char *level_dir, const char *id, const char *dirname, char *out,
                      size_t cap) {
    char p[1200];
    char names[64][128];
    int n;
    int i;
    char want[160];
    if (id && id[0]) {
        snprintf(want, sizeof(want), "%s.mtlvl", id);
        if (app_paths_join(p, sizeof(p), level_dir, want) && file_exists(p)) {
            copy_str(out, cap, p);
            return 1;
        }
    }
    if (dirname && dirname[0]) {
        snprintf(want, sizeof(want), "%s.mtlvl", dirname);
        if (app_paths_join(p, sizeof(p), level_dir, want) && file_exists(p)) {
            copy_str(out, cap, p);
            return 1;
        }
    }
    n = list_dir(level_dir, names, 64);
    for (i = 0; i < n; i++) {
        if (!ends_with(names[i], ".mtlvl"))
            continue;
        if (app_paths_join(p, sizeof(p), level_dir, names[i]) && file_exists(p)) {
            copy_str(out, cap, p);
            return 1;
        }
    }
    return 0;
}

/* T-206: локализация из sidecar level.i18n.json (не меняет source_hash
 * level.json/.mtlvl). Ключи: name_ru/name_en/description_ru/description_en
 * (в корне или в объекте meta). */
static void fill_i18n_sidecar(const char *level_dir, app_level_info *it) {
    char p[1200];
    char *text;
    const char *ms = NULL;
    const char *me = NULL;
    if (!app_paths_join(p, sizeof(p), level_dir, "level.i18n.json"))
        return;
    text = read_text(p, 256u * 1024u);
    if (!text)
        return;
    if (json_find_meta(text, &ms, &me)) {
        if (!it->name_ru[0])
            (void)json_get_str(ms, me, "name_ru", it->name_ru, sizeof(it->name_ru));
        if (!it->name_en[0])
            (void)json_get_str(ms, me, "name_en", it->name_en, sizeof(it->name_en));
        if (!it->description_ru[0])
            (void)json_get_str(ms, me, "description_ru", it->description_ru,
                               sizeof(it->description_ru));
        if (!it->description_en[0])
            (void)json_get_str(ms, me, "description_en", it->description_en,
                               sizeof(it->description_en));
    } else {
        if (!it->name_ru[0])
            (void)json_get_str(text, NULL, "name_ru", it->name_ru, sizeof(it->name_ru));
        if (!it->name_en[0])
            (void)json_get_str(text, NULL, "name_en", it->name_en, sizeof(it->name_en));
        if (!it->description_ru[0])
            (void)json_get_str(text, NULL, "description_ru", it->description_ru,
                               sizeof(it->description_ru));
        if (!it->description_en[0])
            (void)json_get_str(text, NULL, "description_en", it->description_en,
                               sizeof(it->description_en));
    }
    free(text);
}

static void fill_meta(const char *level_dir, const char *dirname, app_level_info *it) {
    char p[1200];
    char *text = NULL;
    int got = 0;
    it->id[0] = '\0';
    it->name[0] = '\0';
    it->description[0] = '\0';
    it->name_ru[0] = '\0';
    it->name_en[0] = '\0';
    it->description_ru[0] = '\0';
    it->description_en[0] = '\0';
    it->mode[0] = '\0';
    it->tags[0] = '\0';
    it->difficulty = 0;
    /* 1) level.json (основной источник метаданных) */
    if (app_paths_join(p, sizeof(p), level_dir, "level.json") &&
        (text = read_text(p, 512u * 1024u)) != NULL) {
        const char *ms = NULL;
        const char *me = NULL;
        if (json_find_meta(text, &ms, &me)) {
            got = 1;
            (void)json_get_str(ms, me, "id", it->id, sizeof(it->id));
            (void)json_get_str(ms, me, "name", it->name, sizeof(it->name));
            (void)json_get_str(ms, me, "description", it->description,
                               sizeof(it->description));
            (void)json_get_str(ms, me, "name_ru", it->name_ru, sizeof(it->name_ru));
            (void)json_get_str(ms, me, "name_en", it->name_en, sizeof(it->name_en));
            (void)json_get_str(ms, me, "description_ru", it->description_ru,
                               sizeof(it->description_ru));
            (void)json_get_str(ms, me, "description_en", it->description_en,
                               sizeof(it->description_en));
            (void)json_get_str(ms, me, "mode", it->mode, sizeof(it->mode));
            (void)json_get_int(ms, me, "difficulty", &it->difficulty);
            if (it->difficulty < 0)
                it->difficulty = 0;
            if (it->difficulty > 5)
                it->difficulty = 5;
        }
        free(text);
        text = NULL;
    }
    /* 2) level.yaml (авторский формат; fallback и дополнение) */
    if (app_paths_join(p, sizeof(p), level_dir, "level.yaml") &&
        (text = read_text(p, 512u * 1024u)) != NULL) {
        app_level_info y;
        memset(&y, 0, sizeof(y));
        yaml_parse(text, &y);
        free(text);
        text = NULL;
        if (y.id[0] && (!got || !it->id[0])) {
            copy_str(it->id, sizeof(it->id), y.id);
            got = 1;
        }
        if (y.name[0] && !it->name[0])
            copy_str(it->name, sizeof(it->name), y.name);
        if (y.description[0] && !it->description[0])
            copy_str(it->description, sizeof(it->description), y.description);
        if (y.name_ru[0] && !it->name_ru[0])
            copy_str(it->name_ru, sizeof(it->name_ru), y.name_ru);
        if (y.name_en[0] && !it->name_en[0])
            copy_str(it->name_en, sizeof(it->name_en), y.name_en);
        if (y.description_ru[0] && !it->description_ru[0])
            copy_str(it->description_ru, sizeof(it->description_ru), y.description_ru);
        if (y.description_en[0] && !it->description_en[0])
            copy_str(it->description_en, sizeof(it->description_en), y.description_en);
        if (y.mode[0] && !it->mode[0])
            copy_str(it->mode, sizeof(it->mode), y.mode);
        if (y.tags[0] && !it->tags[0])
            copy_str(it->tags, sizeof(it->tags), y.tags);
        if (y.difficulty > 0 && it->difficulty == 0)
            it->difficulty = y.difficulty;
    }
    fill_i18n_sidecar(level_dir, it);
    if (!it->id[0])
        copy_str(it->id, sizeof(it->id), dirname);
    if (!it->name[0])
        copy_str(it->name, sizeof(it->name), it->id);
    if (!it->mode[0])
        copy_str(it->mode, sizeof(it->mode), "freestyle");
}

const char *app_levels_name_lang(const app_level_info *it, int lang_en) {
    if (!it)
        return "";
    if (lang_en) {
        if (it->name_en[0])
            return it->name_en;
        if (it->name[0])
            return it->name;
    } else {
        if (it->name_ru[0])
            return it->name_ru;
        if (it->name[0])
            return it->name;
    }
    return it->id;
}

const char *app_levels_desc_lang(const app_level_info *it, int lang_en) {
    if (!it)
        return "";
    if (lang_en) {
        if (it->description_en[0])
            return it->description_en;
        if (it->description[0])
            return it->description;
    } else {
        if (it->description_ru[0])
            return it->description_ru;
        if (it->description[0])
            return it->description;
    }
    return "";
}

static int cmp_levels(const void *a, const void *b) {
    const app_level_info *x = (const app_level_info *)a;
    const app_level_info *y = (const app_level_info *)b;
    if (x->difficulty != y->difficulty)
        return (x->difficulty < y->difficulty) ? -1 : 1;
    return strcmp(x->id, y->id);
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

int app_levels_scan(const char *levels_dir, app_levels_list *out, char *warn, size_t warn_cap) {
    char names[128][128];
    int n;
    int i;
    if (warn && warn_cap)
        warn[0] = '\0';
    if (!levels_dir || !out)
        return 0;
    memset(out, 0, sizeof(*out));
    if (!is_dir_path(levels_dir)) {
        append_warn(warn, warn_cap, "levels dir not found");
        return 0;
    }
    n = list_dir(levels_dir, names, 128);
    for (i = 0; i < n; i++) {
        char level_dir[1200];
        app_level_info it;
        if (!app_paths_join(level_dir, sizeof(level_dir), levels_dir, names[i]))
            continue;
        if (!is_dir_path(level_dir))
            continue;
        if (out->count >= APP_LEVELS_MAX) {
            out->skipped++;
            continue;
        }
        memset(&it, 0, sizeof(it));
        copy_str(it.dirname, sizeof(it.dirname), names[i]);
        fill_meta(level_dir, names[i], &it);
        if (!find_mtlvl(level_dir, it.id, names[i], it.path, sizeof(it.path))) {
            char msg[200];
            snprintf(msg, sizeof(msg), "level '%s': no .mtlvl", names[i]);
            append_warn(warn, warn_cap, msg);
            out->skipped++;
            continue;
        }
        out->items[out->count++] = it;
    }
    if (out->count > 1)
        qsort(out->items, (size_t)out->count, sizeof(out->items[0]), cmp_levels);
    return out->count;
}

int app_levels_find_id(const app_levels_list *list, const char *id) {
    int i;
    if (!list || !id || !id[0])
        return -1;
    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].id, id) == 0)
            return i;
    }
    for (i = 0; i < list->count; i++) {
        if (strcmp(list->items[i].dirname, id) == 0)
            return i;
    }
    return -1;
}

int app_levels_find_path(const app_levels_list *list, const char *path) {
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
    /* Сравнение по хвосту пути (dir/id.mtlvl) для относительных CLI-путей. */
    for (i = 0; i < list->count; i++) {
        char tail[300];
        const char *base;
        size_t tlen;
        snprintf(tail, sizeof(tail), "/%s/", list->items[i].dirname);
        base = strstr(norm, tail);
        if (base)
            return i;
        snprintf(tail, sizeof(tail), "%s.mtlvl", list->items[i].id);
        tlen = strlen(tail);
        if (strlen(norm) >= tlen && strcmp(norm + strlen(norm) - tlen, tail) == 0)
            return i;
    }
    return -1;
}

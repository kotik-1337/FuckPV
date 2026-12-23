/* app_paths.c — T-174: runtime-пути относительно каталога mt_app. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "app_paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#else
#include <unistd.h>
#endif

static char g_data_dir[1024];
static int g_data_dir_set;

static int file_readable(const char *path) {
    FILE *f;
    if (!path || !path[0])
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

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

int app_paths_is_abs(const char *path) {
    if (!path || !path[0])
        return 0;
#ifdef _WIN32
    if (path[0] == '/' || path[0] == '\\')
        return 1;
    if (path[1] == ':' && (path[2] == '/' || path[2] == '\\'))
        return 1;
    return 0;
#else
    return path[0] == '/';
#endif
}

static void normalize_slashes(char *s) {
    char *p;
    if (!s)
        return;
    for (p = s; *p; p++) {
        if (*p == '\\')
            *p = '/';
    }
}

int app_paths_exe_dir(char *out, size_t cap) {
    char buf[1024];
    char *s1;
    char *s2;
    char *sep;
    size_t len;
    if (!out || cap == 0u)
        return 0;
#ifdef _WIN32
    {
        DWORD n = GetModuleFileNameA(NULL, buf, (DWORD)sizeof(buf));
        if (n == 0u || n >= (DWORD)sizeof(buf))
            return 0;
        buf[n] = '\0';
    }
#elif defined(__APPLE__)
    {
        uint32_t sz = (uint32_t)sizeof(buf);
        if (_NSGetExecutablePath(buf, &sz) != 0 || sz == 0u)
            return 0;
        buf[sizeof(buf) - 1u] = '\0';
    }
#elif defined(__EMSCRIPTEN__)
    copy_str(buf, sizeof(buf), ".");
#else
    {
        ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1u);
        if (n <= 0 || (size_t)n >= sizeof(buf))
            return 0;
        buf[n] = '\0';
    }
#endif
    normalize_slashes(buf);
    s1 = strrchr(buf, '/');
    s2 = strrchr(buf, '\\');
    sep = (s1 && (!s2 || s1 > s2)) ? s1 : s2;
    if (sep) {
        if (sep == buf)
            sep[1] = '\0'; /* корень */
        else
            *sep = '\0';
    } else {
        copy_str(buf, sizeof(buf), ".");
    }
    len = strlen(buf);
    if (len == 0u || len + 1u > cap)
        return 0;
    memcpy(out, buf, len + 1u);
    return 1;
}

int app_paths_data_dir(char *out, size_t cap) {
    if (!out || cap == 0u)
        return 0;
    if (g_data_dir_set && g_data_dir[0]) {
        copy_str(out, cap, g_data_dir);
        normalize_slashes(out);
        return 1;
    }
    return app_paths_exe_dir(out, cap);
}

void app_paths_set_data_dir(const char *dir) {
    if (!dir || !dir[0]) {
        g_data_dir[0] = '\0';
        g_data_dir_set = 0;
        return;
    }
    copy_str(g_data_dir, sizeof(g_data_dir), dir);
    normalize_slashes(g_data_dir);
    g_data_dir_set = 1;
}

int app_paths_join(char *out, size_t cap, const char *dir, const char *rel) {
    size_t dlen;
    size_t rlen;
    int need_sep;
    if (!out || cap == 0u)
        return 0;
    if (!rel || !rel[0]) {
        if (!dir) {
            out[0] = '\0';
            return 1;
        }
        dlen = strlen(dir);
        if (dlen + 1u > cap)
            return 0;
        memcpy(out, dir, dlen + 1u);
        return 1;
    }
    if (!dir || !dir[0]) {
        rlen = strlen(rel);
        if (rlen + 1u > cap)
            return 0;
        memcpy(out, rel, rlen + 1u);
        normalize_slashes(out);
        return 1;
    }
    if (app_paths_is_abs(rel)) {
        rlen = strlen(rel);
        if (rlen + 1u > cap)
            return 0;
        memcpy(out, rel, rlen + 1u);
        normalize_slashes(out);
        return 1;
    }
    dlen = strlen(dir);
    rlen = strlen(rel);
    need_sep = (dir[dlen - 1u] != '/' && dir[dlen - 1u] != '\\' && rel[0] != '/');
    if (dlen + (size_t)need_sep + rlen + 1u > cap)
        return 0;
    memcpy(out, dir, dlen);
    if (need_sep)
        out[dlen++] = '/';
    memcpy(out + dlen, rel, rlen + 1u);
    normalize_slashes(out);
    return 1;
}

int app_paths_dirname(const char *path, char *out, size_t cap) {
    const char *s1;
    const char *s2;
    const char *sep;
    size_t n;
    if (!path || !out || cap == 0u)
        return 0;
    s1 = strrchr(path, '/');
    s2 = strrchr(path, '\\');
    sep = (s1 && (!s2 || s1 > s2)) ? s1 : s2;
    if (!sep) {
        out[0] = '\0';
        return 1;
    }
    n = (size_t)(sep - path);
    if (n == 0u) {
        if (cap < 2u)
            return 0;
        out[0] = '/';
        out[1] = '\0';
        return 1;
    }
    if (n + 1u > cap)
        return 0;
    memcpy(out, path, n);
    out[n] = '\0';
    normalize_slashes(out);
    return 1;
}

int app_paths_resolve(char *out, size_t cap, const char *rel) {
    char base[1000];
    if (!out || cap == 0u || !rel)
        return 0;
    if (app_paths_is_abs(rel)) {
        size_t n = strlen(rel);
        if (n + 1u > cap)
            return 0;
        memcpy(out, rel, n + 1u);
        normalize_slashes(out);
        return 1;
    }
    if (!app_paths_data_dir(base, sizeof(base)))
        return 0;
    return app_paths_join(out, cap, base, rel);
}

int app_paths_resolve_existing(char *out, size_t cap, const char *rel) {
    char cand[1100];
    if (!out || cap == 0u || !rel)
        return 0;
    if (app_paths_is_abs(rel))
        return app_paths_resolve(out, cap, rel);
    if (app_paths_resolve(cand, sizeof(cand), rel) && file_readable(cand)) {
        size_t n = strlen(cand);
        if (n + 1u > cap)
            return 0;
        memcpy(out, cand, n + 1u);
        return 1;
    }
    {
        size_t n = strlen(rel);
        if (n + 1u > cap)
            return 0;
        memcpy(out, rel, n + 1u);
        normalize_slashes(out);
        return 1;
    }
}

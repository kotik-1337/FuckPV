/* app_flight_replay.c — T-200: разбор BF flight.csv/meta.json для replay в CR. */
#include "app_flight_replay.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <sys/stat.h>
#define RP_STAT _stat
#define RP_ISDIR(m) (((m) & _S_IFDIR) != 0)
typedef struct _stat64i32 rp_stat_t;
#else
#include <sys/stat.h>
#define RP_STAT stat
#define RP_ISDIR(m) S_ISDIR(m)
typedef struct stat rp_stat_t;
#endif

/* ------------------------------------------------------------- helpers */

static void rp_copy(char *dst, size_t cap, const char *src) {
    size_t n;
    if (!dst || cap == 0u)
        return;
    if (!src)
        src = "";
    n = strlen(src);
    if (n >= cap)
        n = cap - 1u;
    if (n > 0u)
        memcpy(dst, src, n);
    dst[n] = '\0';
}

static void rp_norm_slashes(char *s) {
    if (!s)
        return;
    for (; *s; s++) {
        if (*s == '\\')
            *s = '/';
    }
}

static int rp_file_exists(const char *path) {
    FILE *f;
    if (!path || !*path)
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

static int rp_is_dir(const char *path) {
    rp_stat_t st;
    if (!path || !*path)
        return 0;
    return RP_STAT(path, &st) == 0 && RP_ISDIR(st.st_mode);
}

static const char *rp_basename(const char *path) {
    const char *s1;
    const char *s2;
    const char *sep;
    if (!path)
        return "";
    s1 = strrchr(path, '/');
    s2 = strrchr(path, '\\');
    sep = (s1 && (!s2 || s1 > s2)) ? s1 : s2;
    return sep ? sep + 1 : path;
}

static void rp_dirname(const char *path, char *out, size_t cap) {
    const char *s1;
    const char *s2;
    const char *sep;
    size_t n;
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!path)
        return;
    s1 = strrchr(path, '/');
    s2 = strrchr(path, '\\');
    sep = (s1 && (!s2 || s1 > s2)) ? s1 : s2;
    if (!sep)
        return;
    n = (size_t)(sep - path);
    if (n == 0u) {
        if (cap >= 2u) {
            out[0] = path[0];
            out[1] = '\0';
        }
        return;
    }
    if (n + 1u > cap)
        n = cap - 1u;
    memcpy(out, path, n);
    out[n] = '\0';
    rp_norm_slashes(out);
}

static void rp_strip_trailing_sep(char *s) {
    size_t n;
    if (!s)
        return;
    n = strlen(s);
    while (n > 1u && (s[n - 1u] == '/' || s[n - 1u] == '\\')) {
        s[n - 1u] = '\0';
        n--;
    }
}

static char *rp_trim(char *s) {
    size_t n;
    if (!s)
        return s;
    while (*s && (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n'))
        s++;
    n = strlen(s);
    while (n > 0u && (s[n - 1u] == ' ' || s[n - 1u] == '\t' || s[n - 1u] == '\r' ||
                      s[n - 1u] == '\n')) {
        s[n - 1u] = '\0';
        n--;
    }
    return s;
}

static char rp_ascii_lower(char c) {
    if (c >= 'A' && c <= 'Z')
        return (char)(c - 'A' + 'a');
    return c;
}

static int rp_ci_prefix(const char *s, const char *prefix) {
    while (*prefix) {
        if (rp_ascii_lower(*s) != rp_ascii_lower(*prefix))
            return 0;
        s++;
        prefix++;
    }
    return 1;
}

/* ------------------------------------------------------------- SHA-256 */

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t data[64];
    size_t datalen;
} rp_sha256_ctx;

static const uint32_t RP_SHA256_K[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u,
    0x923f82a4u, 0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u,
    0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u,
    0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au,
    0x5b9cca4fu, 0x682e6ff3u, 0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u};

#define RP_ROTR32(x, n) (((x) >> (n)) | ((x) << (32u - (n))))

static void rp_sha256_transform(rp_sha256_ctx *ctx, const uint8_t data[64]) {
    uint32_t m[64];
    uint32_t a, b, c, d, e, f, g, h;
    int i;
    for (i = 0; i < 16; i++) {
        m[i] = ((uint32_t)data[i * 4] << 24) | ((uint32_t)data[i * 4 + 1] << 16) |
               ((uint32_t)data[i * 4 + 2] << 8) | (uint32_t)data[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        uint32_t s0 =
            RP_ROTR32(m[i - 15], 7) ^ RP_ROTR32(m[i - 15], 18) ^ (m[i - 15] >> 3);
        uint32_t s1 =
            RP_ROTR32(m[i - 2], 17) ^ RP_ROTR32(m[i - 2], 19) ^ (m[i - 2] >> 10);
        m[i] = m[i - 16] + s0 + m[i - 7] + s1;
    }
    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];
    for (i = 0; i < 64; i++) {
        uint32_t s1 = RP_ROTR32(e, 6) ^ RP_ROTR32(e, 11) ^ RP_ROTR32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + s1 + ch + RP_SHA256_K[i] + m[i];
        uint32_t s0 = RP_ROTR32(a, 2) ^ RP_ROTR32(a, 13) ^ RP_ROTR32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

static void rp_sha256_init(rp_sha256_ctx *ctx) {
    ctx->datalen = 0u;
    ctx->bitlen = 0u;
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
}

static void rp_sha256_update(rp_sha256_ctx *ctx, const uint8_t *data, size_t len) {
    size_t i;
    for (i = 0u; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64u) {
            rp_sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512u;
            ctx->datalen = 0u;
        }
    }
}

static void rp_sha256_final(rp_sha256_ctx *ctx, uint8_t hash[32]) {
    static const uint8_t padding[64] = {0x80u};
    size_t i = ctx->datalen;
    uint64_t bitlen = ctx->bitlen + (uint64_t)ctx->datalen * 8u;
    if (i < 56u) {
        rp_sha256_update(ctx, padding, 56u - i);
    } else {
        rp_sha256_update(ctx, padding, 64u - i);
        {
            uint8_t zeros[64];
            memset(zeros, 0, sizeof(zeros));
            rp_sha256_update(ctx, zeros, 56u);
        }
    }
    {
        uint8_t len_be[8];
        int k;
        for (k = 0; k < 8; k++)
            len_be[k] = (uint8_t)(bitlen >> (56 - k * 8));
        rp_sha256_update(ctx, len_be, 8u);
    }
    for (i = 0u; i < 8u; i++) {
        hash[i * 4u + 0u] = (uint8_t)(ctx->state[i] >> 24);
        hash[i * 4u + 1u] = (uint8_t)(ctx->state[i] >> 16);
        hash[i * 4u + 2u] = (uint8_t)(ctx->state[i] >> 8);
        hash[i * 4u + 3u] = (uint8_t)(ctx->state[i]);
    }
}

static void rp_hex(const uint8_t *digest, size_t n, char out[65]) {
    static const char hex[] = "0123456789abcdef";
    size_t i;
    for (i = 0u; i < n; i++) {
        out[i * 2u] = hex[(digest[i] >> 4) & 0x0fu];
        out[i * 2u + 1u] = hex[digest[i] & 0x0fu];
    }
    out[n * 2u] = '\0';
}

int app_flight_replay_sha256_buf(const void *data, size_t len, char out_hex[65]) {
    rp_sha256_ctx ctx;
    uint8_t digest[32];
    if (!out_hex || (!data && len > 0u))
        return -1;
    rp_sha256_init(&ctx);
    if (len > 0u)
        rp_sha256_update(&ctx, (const uint8_t *)data, len);
    rp_sha256_final(&ctx, digest);
    rp_hex(digest, 32u, out_hex);
    return 0;
}

int app_flight_replay_sha256_file(const char *path, char out_hex[65]) {
    FILE *f;
    uint8_t buf[8192];
    rp_sha256_ctx ctx;
    uint8_t digest[32];
    size_t n;
    if (!path || !out_hex)
        return -1;
    f = fopen(path, "rb");
    if (!f)
        return -1;
    rp_sha256_init(&ctx);
    while ((n = fread(buf, 1u, sizeof(buf), f)) > 0u)
        rp_sha256_update(&ctx, buf, n);
    if (ferror(f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    rp_sha256_final(&ctx, digest);
    rp_hex(digest, 32u, out_hex);
    return 0;
}

/* ------------------------------------------------------------- JSON */

static const char *rp_json_skip_ws(const char *p) {
    while (p && *p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        p++;
    return p;
}

/* Находит ключ верхнего/вложенного уровня: "key" : value. Возвращает указатель
 * на начало значения или NULL. Строковые токены сканируются с учётом \". */
static const char *rp_json_find(const char *json, const char *key) {
    const char *p;
    size_t klen;
    if (!json || !key)
        return NULL;
    klen = strlen(key);
    p = json;
    while (*p) {
        if (*p == '"') {
            const char *s = p + 1;
            const char *q = s;
            const char *after;
            size_t len;
            while (*q && *q != '"') {
                if (*q == '\\' && q[1])
                    q += 2;
                else
                    q++;
            }
            if (*q != '"')
                return NULL;
            after = rp_json_skip_ws(q + 1);
            len = (size_t)(q - s);
            if (*after == ':' && len == klen && memcmp(s, key, klen) == 0)
                return rp_json_skip_ws(after + 1);
            p = q + 1;
        } else {
            p++;
        }
    }
    return NULL;
}

static int rp_json_get_string(const char *json, const char *key, char *out, size_t cap) {
    const char *v = rp_json_find(json, key);
    size_t n = 0u;
    if (!v || *v != '"' || !out || cap == 0u)
        return 0;
    v++;
    while (*v && *v != '"') {
        char c = *v++;
        if (c == '\\' && *v) {
            char e = *v++;
            switch (e) {
            case 'n': c = '\n'; break;
            case 'r': c = '\r'; break;
            case 't': c = '\t'; break;
            case 'b': c = '\b'; break;
            case 'f': c = '\f'; break;
            case '"': c = '"'; break;
            case '\\': c = '\\'; break;
            case '/': c = '/'; break;
            default: c = e; break;
            }
        }
        if (n + 1u < cap)
            out[n++] = c;
    }
    out[n] = '\0';
    return 1;
}

static int rp_parse_u64_str(const char *s, uint64_t *out) {
    char *end = NULL;
    unsigned long long v;
    if (!s || !*s || !out)
        return 0;
    while (*s == ' ' || *s == '\t')
        s++;
    errno = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        v = strtoull(s, &end, 16);
    else
        v = strtoull(s, &end, 10);
    if (end == s || errno != 0)
        return 0;
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
        end++;
    if (*end != '\0')
        return 0;
    *out = (uint64_t)v;
    return 1;
}

static int rp_json_get_u64(const char *json, const char *key, uint64_t *out) {
    const char *v = rp_json_find(json, key);
    char buf[64];
    size_t n = 0u;
    if (!v || !out)
        return 0;
    if (*v == '"') {
        if (rp_json_get_string(json, key, buf, sizeof(buf)))
            return rp_parse_u64_str(buf, out);
        return 0;
    }
    while (*v && *v != ',' && *v != '}' && *v != ' ' && *v != '\t' && *v != '\r' &&
           *v != '\n') {
        if (n + 1u < sizeof(buf))
            buf[n++] = *v;
        v++;
    }
    buf[n] = '\0';
    if (strncmp(buf, "0x", 2) == 0 || strncmp(buf, "0X", 2) == 0) {
        char *end = NULL;
        unsigned long long u = strtoull(buf, &end, 16);
        if (end == buf || *end != '\0')
            return 0;
        *out = (uint64_t)u;
        return 1;
    }
    return rp_parse_u64_str(buf, out);
}

static int rp_json_get_bool(const char *json, const char *key, int *out) {
    const char *v = rp_json_find(json, key);
    if (!v || !out)
        return 0;
    if (strncmp(v, "true", 4) == 0) {
        *out = 1;
        return 1;
    }
    if (strncmp(v, "false", 5) == 0) {
        *out = 0;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------- CSV */

static int rp_csv_split(char *line, char **tok, int max_tok) {
    int n = 0;
    char *p = line;
    if (!line || !tok || max_tok <= 0)
        return 0;
    for (;;) {
        if (n >= max_tok)
            break;
        tok[n++] = p;
        while (*p && *p != ',')
            p++;
        if (!*p)
            break;
        *p++ = '\0';
    }
    {
        int i;
        for (i = 0; i < n; i++)
            tok[i] = rp_trim(tok[i]);
    }
    return n;
}

static int rp_parse_double(const char *s, double *out) {
    char *end = NULL;
    double v;
    if (!s || !out)
        return 0;
    while (*s == ' ' || *s == '\t')
        s++;
    if (!*s)
        return 0;
    errno = 0;
    v = strtod(s, &end);
    if (end == s || errno != 0)
        return 0;
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n')
        end++;
    if (*end != '\0')
        return 0;
    if (!(v == v) || v > 1.0e12 || v < -1.0e12)
        return 0;
    *out = v;
    return 1;
}

static uint16_t rp_rc_us(double v) {
    long x = (long)(v + (v >= 0.0 ? 0.5 : -0.5));
    if (x < 1000)
        x = 1000;
    if (x > 2000)
        x = 2000;
    return (uint16_t)x;
}

static int rp_push_sample_to(app_flight_replay_segment *seg, const app_flight_replay_sample *smp,
                             char *err, size_t err_cap) {
    if (seg->sample_count > 0u) {
        app_flight_replay_sample *last = &seg->samples[seg->sample_count - 1u];
        if (smp->t_ms < last->t_ms) {
            if (err && err_cap)
                snprintf(err, err_cap, "non-monotonic t_ms: %u after %u", (unsigned)smp->t_ms,
                         (unsigned)last->t_ms);
            return -1;
        }
        if (smp->t_ms == last->t_ms) {
            *last = *smp;
            return 0;
        }
    }
    if (seg->sample_count >= seg->sample_cap) {
        size_t ncap = seg->sample_cap ? seg->sample_cap * 2u : 4096u;
        app_flight_replay_sample *ns =
            (app_flight_replay_sample *)realloc(seg->samples, ncap * sizeof(*ns));
        if (!ns) {
            if (err && err_cap)
                snprintf(err, err_cap, "out of memory (rows)");
            return -1;
        }
        seg->samples = ns;
        seg->sample_cap = ncap;
    }
    seg->samples[seg->sample_count++] = *smp;
    return 0;
}

static void rp_segment_path_for(const char *dir, int index, char *out, size_t cap) {
    if (index <= 1)
        snprintf(out, cap, "%s/flight.csv", dir);
    else
        snprintf(out, cap, "%s/flight_%d.csv", dir, index);
}

/* T-212: число последовательных сегментов flight.csv / flight_2.csv / ... */
static int rp_discover_segment_count(const char *dir) {
    char p[APP_FLIGHT_REPLAY_PATH_MAX];
    int count = 0;
    int idx;
    if (!dir || !*dir)
        return 0;
    rp_segment_path_for(dir, 1, p, sizeof(p));
    if (!rp_file_exists(p))
        return 0;
    count = 1;
    for (idx = 2; idx <= APP_FLIGHT_REPLAY_MAX_SEGMENTS; idx++) {
        rp_segment_path_for(dir, idx, p, sizeof(p));
        if (!rp_file_exists(p))
            break;
        count = idx;
    }
    return count;
}

static int rp_path_matches_discovered(const char *dir, const char *in, int count) {
    char p[APP_FLIGHT_REPLAY_PATH_MAX];
    int idx;
    for (idx = 1; idx <= count; idx++) {
        rp_segment_path_for(dir, idx, p, sizeof(p));
        if (strcmp(p, in) == 0)
            return 1;
    }
    return 0;
}

/* ------------------------------------------------------------- public */

int app_flight_replay_load(app_flight_replay *rp, const char *path, char *err, size_t err_cap) {
    char in[APP_FLIGHT_REPLAY_PATH_MAX];
    char single_path[APP_FLIGHT_REPLAY_PATH_MAX] = "";
    char meta_buf[65536];
    char c_preset[APP_FLIGHT_REPLAY_COL_MAX] = "";
    char c_level[APP_FLIGHT_REPLAY_COL_MAX] = "";
    char c_backend[32] = "";
    char c_git[64] = "";
    char c_session[64] = "";
    char c_seed[64] = "";
    char c_rate[32] = "";
    char meta_preset[APP_FLIGHT_REPLAY_COL_MAX] = "";
    char meta_level[APP_FLIGHT_REPLAY_COL_MAX] = "";
    char meta_backend[32] = "";
    char meta_git[64] = "";
    char meta_session[64] = "";
    char meta_end[32] = "";
    uint64_t meta_seed = 0u;
    uint64_t meta_rate = 0u;
    int have_meta_seed = 0;
    int have_meta_rate = 0;
    int meta_autotest = 0;
    int csv_autotest = 0;
    int have_csv_rate = 0;
    int have_csv_seed = 0;
    FILE *f = NULL;
    char line[8192];
    size_t meta_len = 0u;
    size_t meta_n = 0u;
    int seg_index;
    int seg_count = 0;
    int single_custom = 0;

    if (!rp || !path || !*path) {
        if (err && err_cap)
            snprintf(err, err_cap, "empty replay path");
        return -1;
    }
    memset(rp, 0, sizeof(*rp));
    rp->seed = 1u;
    rp->sample_rate_hz = 1000;
    rp_copy(in, sizeof(in), path);
    rp_norm_slashes(in);
    rp_strip_trailing_sep(in);

    if (rp_is_dir(in)) {
        rp_copy(rp->source_dir, sizeof(rp->source_dir), in);
        seg_count = rp_discover_segment_count(in);
        if (seg_count <= 0) {
            if (err && err_cap)
                snprintf(err, err_cap, "source flight.csv not found: %s/flight.csv", in);
            return -1;
        }
    } else {
        rp_dirname(in, rp->source_dir, sizeof(rp->source_dir));
        seg_count = rp_discover_segment_count(rp->source_dir);
        if (seg_count <= 0 || !rp_path_matches_discovered(rp->source_dir, in, seg_count)) {
            if (!rp_file_exists(in)) {
                if (err && err_cap)
                    snprintf(err, err_cap, "source flight.csv not found: %s", in);
                return -1;
            }
            seg_count = 1;
            single_custom = 1;
            rp_copy(single_path, sizeof(single_path), in);
        }
    }
    rp->segments = (app_flight_replay_segment *)calloc((size_t)seg_count, sizeof(*rp->segments));
    if (!rp->segments) {
        if (err && err_cap)
            snprintf(err, err_cap, "out of memory (segments)");
        return -1;
    }
    rp->segment_count = seg_count;
    for (seg_index = 0; seg_index < seg_count; seg_index++) {
        app_flight_replay_segment *seg = &rp->segments[seg_index];
        if (single_custom)
            rp_copy(seg->csv_path, sizeof(seg->csv_path), single_path);
        else
            rp_segment_path_for(rp->source_dir, seg_index + 1, seg->csv_path,
                                sizeof(seg->csv_path));
        rp_copy(seg->csv_name, sizeof(seg->csv_name), rp_basename(seg->csv_path));
    }
    rp_copy(rp->source_csv, sizeof(rp->source_csv), rp->segments[0].csv_path);
    if (rp->source_dir[0]) {
        if (snprintf(rp->meta_path, sizeof(rp->meta_path), "%s/meta.json", rp->source_dir) >=
            (int)sizeof(rp->meta_path))
            rp->meta_path[0] = '\0';
    }

    /* meta.json (опционально; при наличии — читаем и хэшируем). */
    if (rp->meta_path[0] && rp_file_exists(rp->meta_path)) {
        FILE *mf = fopen(rp->meta_path, "rb");
        if (mf) {
            meta_n = fread(meta_buf, 1u, sizeof(meta_buf) - 1u, mf);
            meta_buf[meta_n] = '\0';
            fclose(mf);
            meta_len = meta_n;
            rp->have_meta = 1;
            (void)app_flight_replay_sha256_file(rp->meta_path, rp->source_meta_sha256);
            (void)meta_len;
            (void)rp_json_get_string(meta_buf, "preset", meta_preset, sizeof(meta_preset));
            (void)rp_json_get_string(meta_buf, "level", meta_level, sizeof(meta_level));
            (void)rp_json_get_string(meta_buf, "backend", meta_backend, sizeof(meta_backend));
            (void)rp_json_get_string(meta_buf, "git_commit", meta_git, sizeof(meta_git));
            (void)rp_json_get_string(meta_buf, "session_local", meta_session,
                                     sizeof(meta_session));
            (void)rp_json_get_string(meta_buf, "end_reason", meta_end, sizeof(meta_end));
            if (rp_json_get_u64(meta_buf, "seed", &meta_seed))
                have_meta_seed = 1;
            if (rp_json_get_u64(meta_buf, "sample_rate_hz", &meta_rate)) {
                have_meta_rate = 1;
            }
            (void)rp_json_get_bool(meta_buf, "autotest", &meta_autotest);
        }
    }

    for (seg_index = 0; seg_index < seg_count; seg_index++) {
        app_flight_replay_segment *seg = &rp->segments[seg_index];
        int idx_t = -1, idx_a = -1, idx_e = -1, idx_t_thr = -1, idx_r = -1, idx_armed = -1;
        int idx_vbat = -1, idx_ibat = -1, idx_cell = -1, idx_soc = -1;
        int battery_captured = 0;
        int header_seen = 0;
        int seg_pause = 0;
        char s_end[32] = "";
        char *body;
        char *tok[64];
        int nt;
        int i;

        if (app_flight_replay_sha256_file(seg->csv_path, seg->sha256) != 0) {
            if (err && err_cap)
                snprintf(err, err_cap, "cannot hash %s", seg->csv_path);
            goto fail;
        }
        f = fopen(seg->csv_path, "rb");
        if (!f) {
            if (err && err_cap)
                snprintf(err, err_cap, "cannot open %s", seg->csv_path);
            goto fail;
        }
        while (fgets(line, sizeof(line), f)) {
            char *ln = rp_trim(line);
            if (!header_seen) {
                if (!*ln)
                    continue;
                if (*ln == '#') {
                    body = rp_trim(ln + 1);
                    if (strncmp(body, "event=", 6) == 0) {
                        if (strstr(body, "event=pause") != NULL)
                            seg_pause = 1;
                        if (strncmp(body, "event=end", 9) == 0 && !s_end[0]) {
                            const char *r = strstr(body, "reason=");
                            if (r) {
                                r += 7;
                                for (i = 0; r[i] && r[i] != ' ' && r[i] != '\t' &&
                                            i + 1 < (int)sizeof(s_end);
                                     i++)
                                    s_end[i] = r[i];
                                s_end[i] = '\0';
                            }
                        }
                    } else if (seg_index == 0) {
                        char *eq = strchr(body, '=');
                        if (eq) {
                            *eq = '\0';
                            {
                                char *k = rp_trim(body);
                                char *v = rp_trim(eq + 1);
                                if (strcmp(k, "preset") == 0)
                                    rp_copy(c_preset, sizeof(c_preset), v);
                                else if (strcmp(k, "level") == 0)
                                    rp_copy(c_level, sizeof(c_level), v);
                                else if (strcmp(k, "backend") == 0)
                                    rp_copy(c_backend, sizeof(c_backend), v);
                                else if (strcmp(k, "git_commit") == 0)
                                    rp_copy(c_git, sizeof(c_git), v);
                                else if (strcmp(k, "session_local") == 0)
                                    rp_copy(c_session, sizeof(c_session), v);
                                else if (strcmp(k, "seed") == 0) {
                                    rp_copy(c_seed, sizeof(c_seed), v);
                                    have_csv_seed = 1;
                                } else if (strcmp(k, "sample_rate_hz") == 0) {
                                    rp_copy(c_rate, sizeof(c_rate), v);
                                    have_csv_rate = 1;
                                } else if (strcmp(k, "autotest") == 0) {
                                    uint64_t av = 0u;
                                    if (rp_parse_u64_str(v, &av) && av != 0u)
                                        csv_autotest = 1;
                                }
                            }
                        }
                    }
                    continue;
                }
                nt = rp_csv_split(ln, tok, (int)(sizeof(tok) / sizeof(tok[0])));
                for (i = 0; i < nt; i++) {
                    if (strcmp(tok[i], "t_ms") == 0)
                        idx_t = i;
                    else if (strcmp(tok[i], "rc_a") == 0)
                        idx_a = i;
                    else if (strcmp(tok[i], "rc_e") == 0)
                        idx_e = i;
                    else if (strcmp(tok[i], "rc_t") == 0)
                        idx_t_thr = i;
                    else if (strcmp(tok[i], "rc_r") == 0)
                        idx_r = i;
                    else if (strcmp(tok[i], "armed") == 0)
                        idx_armed = i;
                    else if (strcmp(tok[i], "vbat") == 0)
                        idx_vbat = i;
                    else if (strcmp(tok[i], "ibat") == 0)
                        idx_ibat = i;
                    else if (strcmp(tok[i], "cell_v_min") == 0)
                        idx_cell = i;
                    else if (strcmp(tok[i], "soc") == 0)
                        idx_soc = i;
                }
                if (idx_t < 0 || idx_a < 0 || idx_e < 0 || idx_t_thr < 0 || idx_r < 0) {
                    if (err && err_cap)
                        snprintf(err, err_cap,
                                 "CSV missing required columns (t_ms/rc_a/rc_e/rc_t/rc_r): %s",
                                 seg->csv_path);
                    goto fail;
                }
                header_seen = 1;
                continue;
            }
            if (!*ln)
                continue;
            if (*ln == '#') {
                body = rp_trim(ln + 1);
                if (strstr(body, "event=pause") != NULL)
                    seg_pause = 1;
                if (strncmp(body, "event=end", 9) == 0 && !s_end[0]) {
                    const char *r = strstr(body, "reason=");
                    if (r) {
                        r += 7;
                        for (i = 0; r[i] && r[i] != ' ' && r[i] != '\t' &&
                                    i + 1 < (int)sizeof(s_end);
                             i++)
                            s_end[i] = r[i];
                        s_end[i] = '\0';
                    }
                }
                continue;
            }
            nt = rp_csv_split(ln, tok, (int)(sizeof(tok) / sizeof(tok[0])));
            {
                int need = idx_t;
                if (idx_a > need) need = idx_a;
                if (idx_e > need) need = idx_e;
                if (idx_t_thr > need) need = idx_t_thr;
                if (idx_r > need) need = idx_r;
                if (idx_armed > need) need = idx_armed;
                if (nt <= need)
                    continue;
            }
            {
                app_flight_replay_sample smp;
                double va, ve, vt, vr, varmed = 1.0;
                uint64_t tv = 0u;
                memset(&smp, 0, sizeof(smp));
                if (!rp_parse_u64_str(tok[idx_t], &tv))
                    continue;
                /* T-207/T-212: начальное состояние АКБ — из первой строки каждого сегмента. */
                if (!battery_captured) {
                    double bv;
                    battery_captured = 1;
                    if (idx_vbat >= 0 && nt > idx_vbat && rp_parse_double(tok[idx_vbat], &bv) &&
                        bv > 0.0) {
                        seg->has_initial_vbat = 1;
                        seg->initial_vbat_v = (float)bv;
                    }
                    if (idx_ibat >= 0 && nt > idx_ibat && rp_parse_double(tok[idx_ibat], &bv) &&
                        bv >= 0.0) {
                        seg->has_initial_ibat = 1;
                        seg->initial_ibat_a = (float)bv;
                    }
                    if (idx_cell >= 0 && nt > idx_cell && rp_parse_double(tok[idx_cell], &bv) &&
                        bv > 0.0) {
                        seg->has_initial_cell_v_min = 1;
                        seg->initial_cell_v_min_v = (float)bv;
                    }
                    if (idx_soc >= 0 && nt > idx_soc && rp_parse_double(tok[idx_soc], &bv) &&
                        bv >= 0.0 && bv <= 1.0) {
                        seg->has_initial_soc = 1;
                        seg->initial_soc = (float)bv;
                    }
                }
                if (!rp_parse_double(tok[idx_a], &va) || !rp_parse_double(tok[idx_e], &ve) ||
                    !rp_parse_double(tok[idx_t_thr], &vt) || !rp_parse_double(tok[idx_r], &vr))
                    continue;
                if (idx_armed >= 0 && !rp_parse_double(tok[idx_armed], &varmed))
                    varmed = 1.0;
                if (tv > 0xFFFFFFFFull)
                    tv = 0xFFFFFFFFull;
                smp.t_ms = (uint32_t)tv;
                smp.rc_a = rp_rc_us(va);
                smp.rc_e = rp_rc_us(ve);
                smp.rc_t = rp_rc_us(vt);
                smp.rc_r = rp_rc_us(vr);
                smp.armed = (varmed >= 0.5) ? 1u : 0u;
                if (rp_push_sample_to(seg, &smp, err, err_cap) != 0)
                    goto fail;
            }
        }
        fclose(f);
        f = NULL;

        if (!header_seen) {
            if (err && err_cap)
                snprintf(err, err_cap, "no CSV header in %s", seg->csv_path);
            goto fail;
        }
        if (seg->sample_count == 0u) {
            if (err && err_cap)
                snprintf(err, err_cap, "no RC rows in %s", seg->csv_path);
            goto fail;
        }
        seg->rows = (uint64_t)seg->sample_count;
        seg->base_ms = (uint64_t)seg->samples[0].t_ms;
        seg->last_ms = (uint64_t)seg->samples[seg->sample_count - 1u].t_ms;
        seg->duration_ms = seg->last_ms > seg->base_ms ? seg->last_ms - seg->base_ms : 0u;
        if (seg_index == seg_count - 1 && meta_end[0])
            rp_copy(seg->end_reason, sizeof(seg->end_reason), meta_end);
        else if (s_end[0])
            rp_copy(seg->end_reason, sizeof(seg->end_reason), s_end);
        else if (seg_index < seg_count - 1)
            rp_copy(seg->end_reason, sizeof(seg->end_reason), "restart");
        else
            rp_copy(seg->end_reason, sizeof(seg->end_reason), "disarm");
        seg->has_pause = seg_pause;
    }

    /* Совместимость single-segment: верхнеуровневые агрегаты и алиас samples[0]. */
    rp->samples = rp->segments[0].samples;
    rp->sample_count = rp->segments[0].sample_count;
    rp->sample_cap = rp->segments[0].sample_cap;
    {
        uint64_t total_rows = 0u;
        uint64_t total_dur = 0u;
        uint64_t last_ms = 0u;
        int any_pause = 0;
        int si;
        for (si = 0; si < seg_count; si++) {
            total_rows += rp->segments[si].rows;
            total_dur += rp->segments[si].duration_ms;
            last_ms = rp->segments[si].last_ms;
            if (rp->segments[si].has_pause)
                any_pause = 1;
        }
        rp->rows = total_rows;
        rp->last_ms = last_ms;
        rp->duration_ms_total = total_dur;
        rp->duration_ms = total_dur;
        rp->has_pause = any_pause;
    }
    rp_copy(rp->source_sha256, sizeof(rp->source_sha256), rp->segments[0].sha256);
    rp->has_initial_soc = rp->segments[0].has_initial_soc;
    rp->initial_soc = rp->segments[0].initial_soc;
    rp->has_initial_vbat = rp->segments[0].has_initial_vbat;
    rp->initial_vbat_v = rp->segments[0].initial_vbat_v;
    rp->has_initial_ibat = rp->segments[0].has_initial_ibat;
    rp->initial_ibat_a = rp->segments[0].initial_ibat_a;
    rp->has_initial_cell_v_min = rp->segments[0].has_initial_cell_v_min;
    rp->initial_cell_v_min_v = rp->segments[0].initial_cell_v_min_v;

    /* Приоритет meta > CSV-комментарии > значения по умолчанию. */
    rp_copy(rp->backend, sizeof(rp->backend),
            meta_backend[0] ? meta_backend : (c_backend[0] ? c_backend : "unknown"));
    rp_copy(rp->source_preset, sizeof(rp->source_preset),
            meta_preset[0] ? meta_preset : c_preset);
    rp_copy(rp->source_level, sizeof(rp->source_level),
            meta_level[0] ? meta_level : c_level);
    rp_copy(rp->source_git_commit, sizeof(rp->source_git_commit),
            meta_git[0] ? meta_git : c_git);
    rp_copy(rp->session_local, sizeof(rp->session_local),
            meta_session[0] ? meta_session
                            : (c_session[0] ? c_session : rp_basename(rp->source_dir)));
    rp_copy(rp->source_end_reason, sizeof(rp->source_end_reason),
            meta_end[0] ? meta_end
                        : (rp->segments[seg_count - 1].end_reason[0]
                               ? rp->segments[seg_count - 1].end_reason
                               : "disarm"));
    rp->source_autotest = (meta_autotest != 0 || csv_autotest != 0) ? 1 : 0;
    if (have_meta_seed && meta_seed != 0u) {
        rp->seed = meta_seed;
    } else if (have_csv_seed) {
        uint64_t sv = 0u;
        if (rp_parse_u64_str(c_seed, &sv))
            rp->seed = sv;
    }
    if (have_meta_rate && meta_rate >= 1u && meta_rate <= 1000u) {
        rp->sample_rate_hz = (int)meta_rate;
    } else if (have_csv_rate) {
        uint64_t rv = 0u;
        if (rp_parse_u64_str(c_rate, &rv) && rv >= 1u && rv <= 1000u)
            rp->sample_rate_hz = (int)rv;
    }

    if (err && err_cap)
        err[0] = '\0';
    return 0;

fail:
    if (f)
        fclose(f);
    app_flight_replay_free(rp);
    return -1;
}

void app_flight_replay_free(app_flight_replay *rp) {
    int i;
    if (!rp)
        return;
    if (rp->segments) {
        for (i = 0; i < rp->segment_count; i++) {
            if (rp->segments[i].samples)
                free(rp->segments[i].samples);
        }
        free(rp->segments);
    } else if (rp->samples) {
        free(rp->samples);
    }
    memset(rp, 0, sizeof(*rp));
}

const app_flight_replay_segment *app_flight_replay_segment_at(const app_flight_replay *rp,
                                                              int segment_index) {
    if (!rp || !rp->segments || segment_index < 0 || segment_index >= rp->segment_count)
        return NULL;
    return &rp->segments[segment_index];
}

const app_flight_replay_sample *app_flight_replay_at_segment(const app_flight_replay *rp,
                                                             int segment_index, uint64_t t_ms) {
    const app_flight_replay_segment *seg = app_flight_replay_segment_at(rp, segment_index);
    size_t lo = 0u;
    size_t hi;
    if (!seg || !seg->samples || seg->sample_count == 0u)
        return NULL;
    if (t_ms < (uint64_t)seg->samples[0].t_ms)
        return NULL;
    if (t_ms >= (uint64_t)seg->samples[seg->sample_count - 1u].t_ms)
        return &seg->samples[seg->sample_count - 1u];
    hi = seg->sample_count;
    while (lo + 1u < hi) {
        size_t mid = lo + (hi - lo) / 2u;
        if ((uint64_t)seg->samples[mid].t_ms <= t_ms)
            lo = mid;
        else
            hi = mid;
    }
    return &seg->samples[lo];
}

const app_flight_replay_sample *app_flight_replay_at(const app_flight_replay *rp, uint64_t t_ms) {
    return app_flight_replay_at_segment(rp, 0, t_ms);
}

uint32_t app_flight_replay_status_normalize(uint32_t status_flags) {
    return status_flags & APP_FLIGHT_REPLAY_STATUS_NORMALIZED_MASK;
}

int app_flight_replay_status_has_overflow(uint32_t status_flags) {
    return (status_flags & 0x80u) != 0u ? 1 : 0;
}

int app_flight_replay_status_equivalent(uint32_t a, uint32_t b) {
    return app_flight_replay_status_normalize(a) == app_flight_replay_status_normalize(b) ? 1 : 0;
}

int app_flight_replay_resolve_asset(const char *source_path, const char *asset_dir, char *out,
                                    size_t cap) {
    char norm[APP_FLIGHT_REPLAY_COL_MAX];
    char needle[128];
    const char *p;
    if (!source_path || !*source_path || !asset_dir || !*asset_dir || !out || cap == 0u)
        return 0;
    rp_copy(norm, sizeof(norm), source_path);
    if (strlen(source_path) >= sizeof(norm) && cap < 2u)
        return 0;
    rp_norm_slashes(norm);
    if (snprintf(needle, sizeof(needle), "/%s/", asset_dir) >= (int)sizeof(needle))
        return 0;
    /* Ищем сегмент "/<asset_dir>/" (без учёта регистра). */
    for (p = norm; *p; p++) {
        if (*p == '/' && rp_ci_prefix(p, needle)) {
            const char *rel = p + 1;
            if (snprintf(out, cap, "%s", rel) >= (int)cap)
                return 0;
            return 1;
        }
    }
    /* Ресурс уже относительный ("presets/..." / "levels/..."). */
    if (rp_ci_prefix(norm, asset_dir) && norm[strlen(asset_dir)] == '/') {
        if (snprintf(out, cap, "%s", norm) >= (int)cap)
            return 0;
        return 1;
    }
    {
        const char *base = rp_basename(norm);
        if (snprintf(out, cap, "%s/%s", asset_dir, base) >= (int)cap)
            return 0;
    }
    return 1;
}

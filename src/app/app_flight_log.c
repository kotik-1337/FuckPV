/* app_flight_log.c — T-151: CSV-лог полёта (см. app_flight_log.h). */
#include "app_flight_log.h"

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(_WIN32)
#include <direct.h>
#include <sys/stat.h>
#define FL_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#include <sys/types.h>
#define FL_MKDIR(p) mkdir(p, 0777)
#endif

#define FL_IOBUF_BYTES (64u * 1024u)

void app_flight_log_cfg_init(app_flight_log_cfg *cfg) {
    if (!cfg)
        return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->root = APP_FLIGHT_LOG_DEFAULT_ROOT;
    cfg->rate_hz = APP_FLIGHT_LOG_DEFAULT_RATE_HZ;
    cfg->max_rows = APP_FLIGHT_LOG_DEFAULT_MAX_ROWS;
}

int app_flight_log_rate_valid(int rate_hz) {
    if (rate_hz < 1 || rate_hz > 1000)
        return 0;
    if ((int)APP_FLIGHT_LOG_TICK_HZ % rate_hz != 0)
        return 0;
    if (1000 % rate_hz != 0)
        return 0;
    return 1;
}

uint64_t app_flight_log_now_epoch_ms(void) {
    struct timespec ts;
    if (timespec_get(&ts, TIME_UTC) != TIME_UTC)
        return 0u;
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)(ts.tv_nsec / 1000000L);
}

void app_flight_log_format_utc(uint64_t epoch_ms, char *out, size_t cap) {
    time_t secs = (time_t)(epoch_ms / 1000ull);
    unsigned ms = (unsigned)(epoch_ms % 1000ull);
    struct tm tmv;
    struct tm *p = gmtime(&secs);
    if (!out || cap == 0u)
        return;
    if (!p) {
        snprintf(out, cap, "1970-01-01T00:00:00.000Z");
        return;
    }
    tmv = *p;
    {
        size_t n = strftime(out, cap, "%Y-%m-%dT%H:%M:%S", &tmv);
        if (n == 0u || n + 1u >= cap) {
            snprintf(out, cap, "1970-01-01T00:00:00");
            n = strlen(out);
        }
        snprintf(out + n, cap - n, ".%03uZ", ms);
    }
}

static void fl_compute_tz(int *offset_min, char *local_name, size_t local_cap) {
    time_t now = time(NULL);
    struct tm lt;
    struct tm gt;
    struct tm *pl = localtime(&now);
    struct tm *pg = gmtime(&now);
    int off = 0;
    if (pl) {
        lt = *pl;
        snprintf(local_name, local_cap, "%04d%02d%02d-%02d%02d%02d", lt.tm_year + 1900,
                 lt.tm_mon + 1, lt.tm_mday, lt.tm_hour, lt.tm_min, lt.tm_sec);
    } else if (local_name && local_cap > 0u) {
        snprintf(local_name, local_cap, "19700101-000000");
    }
    if (pl && pg) {
        gt = *pg;
        time_t utc_as_local = mktime(&gt);
        if (utc_as_local != (time_t)-1)
            off = (int)((now - utc_as_local) / 60);
    }
    if (offset_min)
        *offset_min = off;
}

static int fl_is_dir(const char *path) {
#if defined(_WIN32)
    struct _stat st;
    if (!path || !*path)
        return 0;
    return _stat(path, &st) == 0 && (st.st_mode & _S_IFDIR) != 0;
#else
    struct stat st;
    if (!path || !*path)
        return 0;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static int fl_mkdir_p(const char *path) {
    char tmp[1200];
    size_t len;
    size_t i;
    if (!path || !*path)
        return -1;
    len = strlen(path);
    if (len >= sizeof(tmp))
        return -1;
    memcpy(tmp, path, len + 1u);
    for (i = 1u; i < len; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char saved = tmp[i];
            tmp[i] = '\0';
            if (tmp[0] != '\0' && !(i == 2u && tmp[1] == ':')) {
                if (!fl_is_dir(tmp) && FL_MKDIR(tmp) != 0 && errno != EEXIST)
                    return -1;
            }
            tmp[i] = saved;
        }
    }
    if (!fl_is_dir(tmp) && FL_MKDIR(tmp) != 0 && errno != EEXIST)
        return -1;
    return fl_is_dir(tmp) ? 0 : -1;
}

static void fl_copy(char *dst, size_t cap, const char *src) {
    if (!dst || cap == 0u)
        return;
    if (!src)
        src = "";
    snprintf(dst, cap, "%s", src);
}

static void fl_json_str(FILE *f, const char *s) {
    const unsigned char *p = (const unsigned char *)(s ? s : "");
    fputc('"', f);
    while (*p) {
        unsigned char c = *p++;
        if (c == '"' || c == '\\') {
            fputc('\\', f);
            fputc((int)c, f);
        } else if (c < 0x20u) {
            fprintf(f, "\\u%04x", (unsigned)c);
        } else {
            fputc((int)c, f);
        }
    }
    fputc('"', f);
}

void app_flight_log_init(app_flight_log *fl, const app_flight_log_cfg *cfg) {
    if (!fl)
        return;
    memset(fl, 0, sizeof(*fl));
    app_flight_log_cfg_init(&fl->cfg);
    if (cfg) {
        fl->cfg = *cfg;
        if (!fl->cfg.root || !fl->cfg.root[0])
            fl->cfg.root = APP_FLIGHT_LOG_DEFAULT_ROOT;
        if (!app_flight_log_rate_valid(fl->cfg.rate_hz))
            fl->cfg.rate_hz = APP_FLIGHT_LOG_DEFAULT_RATE_HZ;
        if (fl->cfg.max_rows == 0u)
            fl->cfg.max_rows = APP_FLIGHT_LOG_DEFAULT_MAX_ROWS;
    }
}

static void fl_write_meta(app_flight_log *fl, int closed) {
    FILE *f;
    if (!fl || !fl->session_open)
        return;
    f = fopen(fl->meta_path, "wb");
    if (!f)
        return;
    fprintf(f, "{\n  \"format_version\": %d,\n", APP_FLIGHT_LOG_FORMAT_VERSION);
    fprintf(f, "  \"kind\": \"flight_log_csv\",\n");
    fprintf(f, "  \"created_utc\": ");
    fl_json_str(f, fl->created_utc);
    fprintf(f, ",\n  \"timezone\": \"UTC\",\n");
    fprintf(f, "  \"local_timezone_offset_min\": %d,\n", fl->tz_offset_min);
    fprintf(f, "  \"session_local\": ");
    fl_json_str(f, fl->session_name);
    fprintf(f, ",\n  \"sample_rate_hz\": %d,\n", fl->cfg.rate_hz);
    fprintf(f, "  \"tick_rate_hz\": %u,\n", (unsigned)APP_FLIGHT_LOG_TICK_HZ);
    fprintf(f, "  \"columns\": ");
    fl_json_str(f, APP_FLIGHT_LOG_COLUMNS);
    fprintf(f, ",\n  \"units\": {\"t_ms\": \"ms_sim\", \"wall_time\": \"ISO-8601-UTC-ms\", "
               "\"wall_ms\": \"epoch_ms_UTC\", \"rc_a/e/t/r\": \"us_AETR_to_FC\", "
               "\"roll/pitch/yaw\": \"rad/s_FRD_gyro\", \"armed\": \"0/1\", "
               "\"status\": \"fc_status_flags_hex\", \"m0..m3\": \"motor_cmd_0..1\", "
               "\"dshot0..3\": \"dshot_0..2047\"},\n");
    fprintf(f, "  \"backend\": ");
    fl_json_str(f, fl->backend);
    fprintf(f, ",\n  \"preset\": ");
    fl_json_str(f, fl->preset);
    fprintf(f, ",\n  \"level\": ");
    fl_json_str(f, fl->level);
    fprintf(f, ",\n  \"seed\": \"0x%016llx\",\n", (unsigned long long)fl->seed);
    fprintf(f, "  \"app_version\": ");
    fl_json_str(f, fl->app_version);
    fprintf(f, ",\n  \"git_commit\": ");
    fl_json_str(f, fl->git_commit);
    fprintf(f, ",\n  \"blackbox_enabled\": %s,\n", fl->cfg.blackbox_enabled ? "true" : "false");
    fprintf(f, "  \"blackbox_file\": ");
    if (fl->cfg.blackbox_enabled)
        fl_json_str(f, "flight.bbl");
    else
        fprintf(f, "null");
    fprintf(f, ",\n  \"max_rows\": %llu,\n", (unsigned long long)fl->cfg.max_rows);
    fprintf(f, "  \"segments\": %d,\n", fl->segment_index);
    fprintf(f, "  \"rows_total\": %llu,\n", (unsigned long long)fl->rows_total);
    fprintf(f, "  \"limit_reached\": %s,\n", fl->limit_reached ? "true" : "false");
    fprintf(f, "  \"closed\": %s,\n", closed ? "true" : "false");
    fprintf(f, "  \"closed_utc\": ");
    if (closed) {
        char iso[32];
        app_flight_log_format_utc(app_flight_log_now_epoch_ms(), iso, sizeof(iso));
        fl_json_str(f, iso);
    } else {
        fprintf(f, "null");
    }
    fprintf(f, "\n}\n");
    fclose(f);
}

int app_flight_log_session_begin(app_flight_log *fl, const app_flight_log_info *info) {
    int attempt;
    uint64_t now_ms;
    if (!fl || !fl->cfg.enabled)
        return 0;
    if (fl->session_open)
        return 1;
    now_ms = app_flight_log_now_epoch_ms();
    fl->wall_start_ms = now_ms;
    app_flight_log_format_utc(now_ms, fl->created_utc, sizeof(fl->created_utc));
    fl_compute_tz(&fl->tz_offset_min, fl->session_name, sizeof(fl->session_name));
    if (info) {
        fl_copy(fl->backend, sizeof(fl->backend), info->backend);
        fl_copy(fl->preset, sizeof(fl->preset), info->preset);
        fl_copy(fl->level, sizeof(fl->level), info->level);
        fl->seed = info->seed;
        fl_copy(fl->app_version, sizeof(fl->app_version), info->app_version);
        fl_copy(fl->git_commit, sizeof(fl->git_commit), info->git_commit);
    }
    for (attempt = 0; attempt < 100; attempt++) {
        if (attempt == 0)
            snprintf(fl->session_dir, sizeof(fl->session_dir), "%s/%s", fl->cfg.root,
                     fl->session_name);
        else
            snprintf(fl->session_dir, sizeof(fl->session_dir), "%s/%s-%d", fl->cfg.root,
                     fl->session_name, attempt + 1);
        if (!fl_is_dir(fl->session_dir)) {
            if (fl_mkdir_p(fl->session_dir) != 0) {
                printf("mt_app: FLIGHT_LOG_OPEN_FAILED dir=%s\n", fl->session_dir);
                fl->open_failed = 1;
                snprintf(fl->session_dir, sizeof(fl->session_dir), "%s", "");
                return 0;
            }
            break;
        }
    }
    snprintf(fl->meta_path, sizeof(fl->meta_path), "%s/meta.json", fl->session_dir);
    fl->session_open = 1;
    fl->segment_index = 0;
    fl->rows_total = 0u;
    fl->limit_reached = 0;
    fl->limit_warned = 0;
    fl_write_meta(fl, 0);
    printf("mt_app: FLIGHT_LOG_SESSION dir=%s rate_hz=%d max_rows=%llu\n", fl->session_dir,
           fl->cfg.rate_hz, (unsigned long long)fl->cfg.max_rows);
    return 1;
}

int app_flight_log_segment_begin(app_flight_log *fl, const app_flight_log_row *initial_row) {
    char seg_name[64];
    if (!fl || !fl->cfg.enabled || !fl->cfg.csv_enabled)
        return 0;
    if (!fl->session_open)
        return 0;
    if (fl->fp)
        app_flight_log_segment_end(fl, "reopen");
    fl->segment_index++;
    fl->rows_segment = 0u;
    fl->limit_reached = 0;
    if (fl->segment_index == 1)
        snprintf(seg_name, sizeof(seg_name), "flight.csv");
    else
        snprintf(seg_name, sizeof(seg_name), "flight_%d.csv", fl->segment_index);
    snprintf(fl->csv_path, sizeof(fl->csv_path), "%s/%s", fl->session_dir, seg_name);
    fl->fp = fopen(fl->csv_path, "wb");
    if (!fl->fp) {
        printf("mt_app: FLIGHT_LOG_OPEN_FAILED file=%s\n", fl->csv_path);
        fl->open_failed = 1;
        return 0;
    }
    if (!fl->iobuf)
        fl->iobuf = (char *)malloc(FL_IOBUF_BYTES);
    if (fl->iobuf)
        setvbuf(fl->fp, fl->iobuf, _IOFBF, FL_IOBUF_BYTES);
    fprintf(fl->fp, "# format_version=%d\n", APP_FLIGHT_LOG_FORMAT_VERSION);
    fprintf(fl->fp, "# kind=flight_log_csv\n");
    fprintf(fl->fp, "# backend=%s\n", fl->backend[0] ? fl->backend : "unknown");
    fprintf(fl->fp, "# app_version=%s\n", fl->app_version[0] ? fl->app_version : "unknown");
    fprintf(fl->fp, "# git_commit=%s\n", fl->git_commit[0] ? fl->git_commit : "unknown");
    fprintf(fl->fp, "# preset=%s\n", fl->preset[0] ? fl->preset : "-");
    fprintf(fl->fp, "# level=%s\n", fl->level[0] ? fl->level : "-");
    fprintf(fl->fp, "# seed=0x%016llx\n", (unsigned long long)fl->seed);
    fprintf(fl->fp, "# sample_rate_hz=%d\n", fl->cfg.rate_hz);
    fprintf(fl->fp, "# tick_rate_hz=%u\n", (unsigned)APP_FLIGHT_LOG_TICK_HZ);
    fprintf(fl->fp, "# timezone=UTC\n# local_timezone_offset_min=%d\n", fl->tz_offset_min);
    fprintf(fl->fp, "# wall_start_utc=%s\n", fl->created_utc);
    fprintf(fl->fp, "# session_local=%s\n", fl->session_name);
    fprintf(fl->fp, "# columns=%s\n", APP_FLIGHT_LOG_COLUMNS);
    fprintf(fl->fp, "# units=rc:us_AETR; gyro:rad/s_FRD; t_ms:ms_sim(step=1000/rate); "
                    "wall_time:ISO-8601-UTC-ms; wall_ms:epoch_ms_UTC; motor:0..1; dshot:0..2047\n");
    fprintf(fl->fp, "# event=start segment=%d\n", fl->segment_index);
    fprintf(fl->fp, "%s\n", APP_FLIGHT_LOG_COLUMNS);
    fl->segment_open = 1;
    if (initial_row)
        (void)app_flight_log_sample(fl, initial_row);
    return 1;
}

int app_flight_log_segment_is_open(const app_flight_log *fl) {
    return fl && fl->segment_open && fl->fp != NULL;
}

int app_flight_log_get_session_dir(const app_flight_log *fl, char *out, size_t cap) {
    if (!fl || !fl->session_open || !fl->session_dir[0])
        return 0;
    if (out && cap > 0u)
        snprintf(out, cap, "%s", fl->session_dir);
    return 1;
}

int app_flight_log_sample(app_flight_log *fl, const app_flight_log_row *row) {
    uint64_t wall_ms;
    char iso[32];
    if (!fl || !row || !fl->fp || !fl->segment_open)
        return 0;
    if (fl->limit_reached)
        return 0;
    if (fl->rows_segment >= fl->cfg.max_rows) {
        fprintf(fl->fp, "# event=limit rows=%llu max_rows=%llu\n",
                (unsigned long long)fl->rows_segment, (unsigned long long)fl->cfg.max_rows);
        fprintf(fl->fp, "# event=end reason=limit rows=%llu\n",
                (unsigned long long)fl->rows_segment);
        fclose(fl->fp);
        fl->fp = NULL;
        fl->segment_open = 0;
        fl->limit_reached = 1;
        if (!fl->limit_warned) {
            printf("mt_app: FLIGHT_LOG_LIMIT path=%s rows=%llu max_rows=%llu\n", fl->csv_path,
                   (unsigned long long)fl->rows_segment, (unsigned long long)fl->cfg.max_rows);
            fl->limit_warned = 1;
        }
        return 0;
    }
    wall_ms = app_flight_log_now_epoch_ms();
    app_flight_log_format_utc(wall_ms, iso, sizeof(iso));
    fprintf(fl->fp,
            "%llu,%s,%llu,%u,%u,%u,%u,%.5f,%.5f,%.5f,%u,0x%08x,%.3f,%.3f,%.3f,%.3f,%u,%u,%u,%u\n",
            (unsigned long long)row->t_ms, iso, (unsigned long long)wall_ms, (unsigned)row->rc_a,
            (unsigned)row->rc_e, (unsigned)row->rc_t, (unsigned)row->rc_r, (double)row->roll,
            (double)row->pitch, (double)row->yaw, (unsigned)row->armed, (unsigned)row->status,
            (double)row->motor[0], (double)row->motor[1], (double)row->motor[2],
            (double)row->motor[3], (unsigned)row->dshot[0], (unsigned)row->dshot[1],
            (unsigned)row->dshot[2], (unsigned)row->dshot[3]);
    fl->rows_segment++;
    fl->rows_total++;
    return 1;
}

void app_flight_log_event(app_flight_log *fl, const char *name, const char *detail) {
    if (!fl || !fl->fp || !fl->segment_open || !name || !name[0])
        return;
    if (detail && detail[0])
        fprintf(fl->fp, "# event=%s %s\n", name, detail);
    else
        fprintf(fl->fp, "# event=%s\n", name);
}

void app_flight_log_segment_end(app_flight_log *fl, const char *reason) {
    if (!fl)
        return;
    if (fl->fp) {
        fprintf(fl->fp, "# event=end reason=%s rows=%llu\n", reason ? reason : "end",
                (unsigned long long)fl->rows_segment);
        fclose(fl->fp);
        fl->fp = NULL;
    }
    fl->segment_open = 0;
}

void app_flight_log_close(app_flight_log *fl) {
    if (!fl)
        return;
    if (fl->cfg.enabled) {
        app_flight_log_segment_end(fl, "exit");
        if (fl->session_open) {
            fl_write_meta(fl, 1);
            if (fl->cfg.csv_enabled)
                printf("mt_app: FLIGHT_LOG path=%s rows=%llu segments=%d limit_reached=%d\n",
                       fl->csv_path[0] ? fl->csv_path : "-", (unsigned long long)fl->rows_total,
                       fl->segment_index, fl->limit_reached ? 1 : 0);
            else
                printf("mt_app: FLIGHT_LOG dir=%s csv=0 rows=0 segments=%d\n", fl->session_dir,
                       fl->segment_index);
        }
    }
    if (fl->iobuf) {
        free(fl->iobuf);
        fl->iobuf = NULL;
    }
    fl->session_open = 0;
    fl->segment_open = 0;
}

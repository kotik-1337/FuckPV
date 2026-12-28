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
    cfg->min_flight_ms = APP_FLIGHT_LOG_MIN_FLIGHT_MS;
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

/* T-212: имя CSV/BBI сегмента по 1-based индексу. */
static void fl_segment_csv_name(int index, char *out, size_t cap) {
    if (!out || cap == 0u)
        return;
    if (index <= 1)
        snprintf(out, cap, "flight.csv");
    else
        snprintf(out, cap, "flight_%d.csv", index);
}

static void fl_segment_bbl_name(const app_flight_log *fl, int index, char *out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!fl || !fl->cfg.blackbox_enabled)
        return;
    if (index <= 1)
        snprintf(out, cap, "flight.bbl");
    else
        snprintf(out, cap, "flight_%d.bbl", index);
}

/* T-212: фиксируем факт завершения сегмента (строки/длительность/причина/BBL/SHA). */
static void fl_segment_record(app_flight_log *fl, const char *reason, uint64_t duration_ms) {
    app_flight_log_segment_info *seg;
    int idx;
    if (!fl || !fl->session_open)
        return;
    idx = fl->segment_index;
    if (idx < 1 || idx > APP_FLIGHT_LOG_MAX_SEGMENTS)
        return;
    seg = &fl->segments_detail[idx - 1];
    memset(seg, 0, sizeof(*seg));
    seg->valid = 1;
    seg->index = idx;
    fl_segment_csv_name(idx, seg->csv_file, sizeof(seg->csv_file));
    fl_segment_bbl_name(fl, idx, seg->bbl_file, sizeof(seg->bbl_file));
    seg->rows = fl->rows_segment;
    seg->duration_ms = duration_ms;
    snprintf(seg->end_reason, sizeof(seg->end_reason), "%s", reason ? reason : "end");
    if (fl->replay_source_segment_sha256[idx - 1][0]) {
        const char *src = fl->replay_source_segment_sha256[idx - 1];
        size_t n = strlen(src);
        if (n >= sizeof(seg->replay_source_sha256))
            n = sizeof(seg->replay_source_sha256) - 1u;
        memmove(seg->replay_source_sha256, src, n);
        seg->replay_source_sha256[n] = '\0';
    }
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
        if (fl->cfg.min_flight_ms == 0u)
            fl->cfg.min_flight_ms = APP_FLIGHT_LOG_MIN_FLIGHT_MS;
    }
    fl->min_flight_ms = fl->cfg.min_flight_ms;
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
    fprintf(f, "  \"autotest\": %s,\n", fl->cfg.autotest ? "true" : "false");
    if (fl->replay) {
        fprintf(f, "  \"replay\": true,\n");
        fprintf(f, "  \"replay_of\": ");
        fl_json_str(f, fl->replay_of);
        fprintf(f, ",\n  \"replay_session\": ");
        fl_json_str(f, fl->replay_session);
        fprintf(f, ",\n  \"replay_backend\": ");
        fl_json_str(f, fl->replay_backend);
        fprintf(f, ",\n  \"replay_source_git_commit\": ");
        fl_json_str(f, fl->replay_source_commit);
        fprintf(f, ",\n  \"replay_source_sha256\": ");
        fl_json_str(f, fl->replay_source_sha256);
        fprintf(f, ",\n  \"replay_source_meta_sha256\": ");
        fl_json_str(f, fl->replay_source_meta_sha256);
        fprintf(f, ",\n  \"replay_source_preset\": ");
        fl_json_str(f, fl->replay_source_preset);
        fprintf(f, ",\n  \"replay_source_level\": ");
        fl_json_str(f, fl->replay_source_level);
        fprintf(f, ",\n  \"replay_end_reason\": ");
        fl_json_str(f, fl->replay_end_reason);
        fprintf(f, ",\n  \"replay_duration_ms\": %llu",
                (unsigned long long)fl->replay_duration_ms);
        fprintf(f, ",\n  \"replay_source_autotest\": %s",
                fl->replay_source_autotest ? "true" : "false");
        if (fl->replay_source_segments > 0) {
            int si;
            fprintf(f, ",\n  \"replay_source_segments\": %d", fl->replay_source_segments);
            fprintf(f, ",\n  \"replay_source_sha256_segments\": [");
            for (si = 0; si < fl->replay_source_segments; si++) {
                if (si > 0)
                    fprintf(f, ", ");
                fl_json_str(f, fl->replay_source_segment_sha256[si]);
            }
            fprintf(f, "]");
        }
        fprintf(f, ",\n");
    }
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
    fprintf(f, ",\n  \"t_ms_origin\": \"ARM\",\n");
    fprintf(f, "  \"min_flight_ms\": %u,\n", (unsigned)fl->min_flight_ms);
    fprintf(f, "  \"duration_ms\": %llu,\n", (unsigned long long)fl->flight_duration_ms);
    fprintf(f, "  \"end_reason\": ");
    fl_json_str(f, fl->end_reason[0] ? fl->end_reason : "-");
    fprintf(f, ",\n  \"units\": {\"t_ms\": \"ms_sim_since_ARM_or_log_start\", "
               "\"wall_time\": \"ISO-8601-UTC-ms\", "
               "\"wall_ms\": \"epoch_ms_UTC\", \"rc_a/e/t/r\": \"us_AETR_to_FC\", "
               "\"roll/pitch/yaw\": \"rad/s_FRD_gyro\", \"armed\": \"0/1\", "
               "\"status\": \"fc_status_flags_hex\", \"m0..m3\": \"motor_cmd_0..1\", "
               "\"dshot0..3\": \"dshot_0..2047\", \"vbat\": \"V_pack_terminal\", "
               "\"ibat\": \"A_discharge\", \"cell_v_min\": \"V_per_cell_min\", "
               "\"soc\": \"0..1\"},\n");
    fprintf(f, "  \"vbat\": ");
    if (fl->telemetry_seen)
        fprintf(f, "%.2f", (double)fl->last_vbat_v);
    else
        fprintf(f, "null");
    fprintf(f, ",\n  \"ibat\": ");
    if (fl->telemetry_seen)
        fprintf(f, "%.2f", (double)fl->last_ibat_a);
    else
        fprintf(f, "null");
    fprintf(f, ",\n  \"cell_v_min\": ");
    if (fl->telemetry_seen)
        fprintf(f, "%.3f", (double)fl->min_cell_v);
    else
        fprintf(f, "null");
    fprintf(f, ",\n  \"soc\": ");
    if (fl->telemetry_seen)
        fprintf(f, "%.3f", (double)fl->last_soc);
    else
        fprintf(f, "null");
    fprintf(f, ",\n  \"backend\": ");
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
    {
        uint64_t dur_total = 0u;
        int si;
        int nseg = fl->segment_index;
        if (nseg > APP_FLIGHT_LOG_MAX_SEGMENTS)
            nseg = APP_FLIGHT_LOG_MAX_SEGMENTS;
        for (si = 0; si < nseg; si++) {
            if (fl->segments_detail[si].valid)
                dur_total += fl->segments_detail[si].duration_ms;
        }
        int first_seg = 1;
        fprintf(f, "  \"duration_ms_total\": %llu,\n", (unsigned long long)dur_total);
        fprintf(f, "  \"segments_detail\": [");
        for (si = 0; si < nseg; si++) {
            const app_flight_log_segment_info *seg = &fl->segments_detail[si];
            if (!seg->valid)
                continue;
            if (!first_seg)
                fprintf(f, ", ");
            first_seg = 0;
            fprintf(f, "\n    {\"index\": %d, \"csv_file\": ", seg->index);
            fl_json_str(f, seg->csv_file);
            fprintf(f, ", \"bbl_file\": ");
            if (seg->bbl_file[0])
                fl_json_str(f, seg->bbl_file);
            else
                fprintf(f, "null");
            fprintf(f, ", \"rows\": %llu, \"duration_ms\": %llu, \"end_reason\": ",
                    (unsigned long long)seg->rows, (unsigned long long)seg->duration_ms);
            fl_json_str(f, seg->end_reason);
            fprintf(f, ", \"closed\": true");
            if (seg->replay_source_sha256[0]) {
                fprintf(f, ", \"replay_source_sha256\": ");
                fl_json_str(f, seg->replay_source_sha256);
            }
            fprintf(f, "}");
        }
        if (!first_seg)
            fprintf(f, "\n  ");
        fprintf(f, "],\n");
    }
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
    {
        char local_now[32];
        fl_compute_tz(&fl->tz_offset_min, local_now, sizeof(local_now));
        if (fl->forced_session[0])
            snprintf(fl->session_name, sizeof(fl->session_name), "%s", fl->forced_session);
        else
            snprintf(fl->session_name, sizeof(fl->session_name), "%s", local_now);
    }
    if (info) {
        fl_copy(fl->backend, sizeof(fl->backend), info->backend);
        fl_copy(fl->preset, sizeof(fl->preset), info->preset);
        fl_copy(fl->level, sizeof(fl->level), info->level);
        fl->seed = info->seed;
        fl_copy(fl->app_version, sizeof(fl->app_version), info->app_version);
        fl_copy(fl->git_commit, sizeof(fl->git_commit), info->git_commit);
        fl->replay = info->replay ? 1 : 0;
        fl_copy(fl->replay_of, sizeof(fl->replay_of), info->replay_of);
        fl_copy(fl->replay_session, sizeof(fl->replay_session), info->replay_session);
        fl_copy(fl->replay_backend, sizeof(fl->replay_backend), info->replay_backend);
        fl_copy(fl->replay_source_commit, sizeof(fl->replay_source_commit),
                info->replay_source_commit);
        fl_copy(fl->replay_source_sha256, sizeof(fl->replay_source_sha256),
                info->replay_source_sha256);
        fl_copy(fl->replay_source_meta_sha256, sizeof(fl->replay_source_meta_sha256),
                info->replay_source_meta_sha256);
        fl_copy(fl->replay_source_preset, sizeof(fl->replay_source_preset),
                info->replay_source_preset);
        fl_copy(fl->replay_source_level, sizeof(fl->replay_source_level),
                info->replay_source_level);
        fl_copy(fl->replay_end_reason, sizeof(fl->replay_end_reason), info->replay_end_reason);
        fl->replay_duration_ms = info->replay_duration_ms;
        fl->replay_source_autotest = info->replay_source_autotest ? 1 : 0;
        fl->replay_source_segments = info->replay_source_segments;
        if (fl->replay_source_segments < 0)
            fl->replay_source_segments = 0;
        if (fl->replay_source_segments > APP_FLIGHT_LOG_MAX_SEGMENTS)
            fl->replay_source_segments = APP_FLIGHT_LOG_MAX_SEGMENTS;
        {
            int si;
            for (si = 0; si < APP_FLIGHT_LOG_MAX_SEGMENTS; si++)
                fl->replay_source_segment_sha256[si][0] = '\0';
            for (si = 0; si < fl->replay_source_segments; si++) {
                if (info->replay_source_segment_sha256[si] &&
                    info->replay_source_segment_sha256[si][0])
                    fl_copy(fl->replay_source_segment_sha256[si],
                            sizeof(fl->replay_source_segment_sha256[si]),
                            info->replay_source_segment_sha256[si]);
            }
        }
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
    fl->rows_segment = 0u;
    fl->segment_first_t_ms = 0u;
    fl->segment_last_t_ms = 0u;
    memset(fl->segments_detail, 0, sizeof(fl->segments_detail));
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
    fl->segment_first_t_ms = 0u;
    fl->segment_last_t_ms = 0u;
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
    if (fl->cfg.autotest)
        fprintf(fl->fp, "# autotest=1\n");
    if (fl->replay) {
        fprintf(fl->fp, "# replay=true\n");
        fprintf(fl->fp, "# replay_of=%s\n",
                fl->replay_of[0] ? fl->replay_of : "-");
        fprintf(fl->fp, "# replay_session=%s\n",
                fl->replay_session[0] ? fl->replay_session : "-");
        fprintf(fl->fp, "# replay_backend=%s\n",
                fl->replay_backend[0] ? fl->replay_backend : "unknown");
        fprintf(fl->fp, "# replay_source_git_commit=%s\n",
                fl->replay_source_commit[0] ? fl->replay_source_commit : "unknown");
        fprintf(fl->fp, "# replay_source_sha256=%s\n", fl->replay_source_sha256);
        fprintf(fl->fp, "# replay_source_meta_sha256=%s\n",
                fl->replay_source_meta_sha256);
        fprintf(fl->fp, "# replay_source_preset=%s\n",
                fl->replay_source_preset[0] ? fl->replay_source_preset : "-");
        fprintf(fl->fp, "# replay_source_level=%s\n",
                fl->replay_source_level[0] ? fl->replay_source_level : "-");
        fprintf(fl->fp, "# replay_end_reason=%s\n",
                fl->replay_end_reason[0] ? fl->replay_end_reason : "-");
        fprintf(fl->fp, "# replay_duration_ms=%llu\n",
                (unsigned long long)fl->replay_duration_ms);
        fprintf(fl->fp, "# replay_source_autotest=%d\n",
                fl->replay_source_autotest ? 1 : 0);
        if (fl->replay_source_segments > 0)
            fprintf(fl->fp, "# replay_source_segments=%d\n", fl->replay_source_segments);
        fprintf(fl->fp, "# replay_segment=%d\n", fl->segment_index);
        if (fl->segment_index >= 1 &&
            fl->segment_index <= APP_FLIGHT_LOG_MAX_SEGMENTS &&
            fl->replay_source_segment_sha256[fl->segment_index - 1][0])
            fprintf(fl->fp, "# replay_source_segment_sha256=%s\n",
                    fl->replay_source_segment_sha256[fl->segment_index - 1]);
    }
    fprintf(fl->fp, "# t_ms_origin=ARM\n");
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
    fprintf(fl->fp, "# units=rc:us_AETR; gyro:rad/s_FRD; "
                    "t_ms:ms_sim_since_ARM_or_log_start(step=1000/rate); "
                    "wall_time:ISO-8601-UTC-ms; wall_ms:epoch_ms_UTC; motor:0..1; dshot:0..2047; "
                    "vbat:V; ibat:A; cell_v_min:V; soc:0..1\n");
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

static void fl_pending_free(app_flight_log *fl) {
    if (!fl)
        return;
    if (fl->pending) {
        free(fl->pending);
        fl->pending = NULL;
    }
    fl->pending_count = 0u;
    fl->pending_cap = 0u;
    if (fl->pending_events) {
        free(fl->pending_events);
        fl->pending_events = NULL;
    }
    fl->pending_event_count = 0u;
    fl->pending_event_cap = 0u;
}

/* T-205: буферизация события до материализации сессии (fp ещё не открыт). */
static int fl_pending_event_push(app_flight_log *fl, const char *name, const char *detail) {
    app_flight_log_pending_event *ev;
    if (!fl || !name || !name[0])
        return 0;
    if (fl->pending_event_count >= fl->pending_event_cap) {
        size_t ncap = fl->pending_event_cap ? fl->pending_event_cap * 2u : 16u;
        app_flight_log_pending_event *np =
            (app_flight_log_pending_event *)realloc(fl->pending_events, ncap * sizeof(*np));
        if (!np)
            return 0;
        fl->pending_events = np;
        fl->pending_event_cap = ncap;
    }
    ev = &fl->pending_events[fl->pending_event_count++];
    memset(ev, 0, sizeof(*ev));
    ev->after_row = (uint32_t)fl->pending_count;
    snprintf(ev->name, sizeof(ev->name), "%s", name);
    snprintf(ev->detail, sizeof(ev->detail), "%s", detail ? detail : "");
    return 1;
}

static void fl_write_event_line(FILE *fp, const char *name, const char *detail) {
    if (!fp || !name || !name[0])
        return;
    if (detail && detail[0])
        fprintf(fp, "# event=%s %s\n", name, detail);
    else
        fprintf(fp, "# event=%s\n", name);
}

static int fl_pending_push(app_flight_log *fl, const app_flight_log_row *row) {
    if (!fl || !row)
        return 0;
    if (fl->pending_count >= fl->pending_cap) {
        size_t ncap = fl->pending_cap ? fl->pending_cap * 2u : 1024u;
        app_flight_log_row *np =
            (app_flight_log_row *)realloc(fl->pending, ncap * sizeof(*np));
        if (!np)
            return 0;
        fl->pending = np;
        fl->pending_cap = ncap;
    }
    fl->pending[fl->pending_count++] = *row;
    return 1;
}

static void fl_limit_close(app_flight_log *fl) {
    if (!fl || !fl->fp)
        return;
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
}

int app_flight_log_sample(app_flight_log *fl, const app_flight_log_row *row) {
    uint64_t wall_ms;
    char iso[32];
    if (!fl || !row || !fl->fp || !fl->segment_open)
        return 0;
    if (fl->limit_reached)
        return 0;
    if (fl->rows_segment >= fl->cfg.max_rows) {
        fl_limit_close(fl);
        return 0;
    }
    wall_ms = app_flight_log_now_epoch_ms();
    app_flight_log_format_utc(wall_ms, iso, sizeof(iso));
    fprintf(fl->fp,
            "%llu,%s,%llu,%u,%u,%u,%u,%.5f,%.5f,%.5f,%u,0x%08x,%.3f,%.3f,%.3f,%.3f,%u,%u,%u,%u,"
            "%.2f,%.2f,%.3f,%.3f\n",
            (unsigned long long)row->t_ms, iso, (unsigned long long)wall_ms, (unsigned)row->rc_a,
            (unsigned)row->rc_e, (unsigned)row->rc_t, (unsigned)row->rc_r, (double)row->roll,
            (double)row->pitch, (double)row->yaw, (unsigned)row->armed, (unsigned)row->status,
            (double)row->motor[0], (double)row->motor[1], (double)row->motor[2],
            (double)row->motor[3], (unsigned)row->dshot[0], (unsigned)row->dshot[1],
            (unsigned)row->dshot[2], (unsigned)row->dshot[3], (double)row->vbat,
            (double)row->ibat, (double)row->cell_v_min, (double)row->soc);
    /* T-192: сводка телеметрии для meta.json. */
    fl->telemetry_seen = 1;
    fl->last_vbat_v = row->vbat;
    fl->last_ibat_a = row->ibat;
    if (fl->min_cell_v <= 0.0f || row->cell_v_min < fl->min_cell_v)
        fl->min_cell_v = row->cell_v_min;
    fl->last_soc = row->soc;
    if (fl->rows_segment == 0u)
        fl->segment_first_t_ms = row->t_ms;
    fl->segment_last_t_ms = row->t_ms;
    fl->rows_segment++;
    fl->rows_total++;
    return 1;
}

void app_flight_log_event(app_flight_log *fl, const char *name, const char *detail) {
    if (!fl || !name || !name[0])
        return;
    if (!fl->cfg.csv_enabled)
        return;
    /* T-205: до материализации сессии (fp=NULL) события копим в pending-буфере,
     * чтобы crash/respawn/restart первых <3 с попали в итоговый CSV. */
    if (fl->flight_open && !fl->flight_saved) {
        (void)fl_pending_event_push(fl, name, detail);
        return;
    }
    if (!fl->fp || !fl->segment_open)
        return;
    fl_write_event_line(fl->fp, name, detail);
}

void app_flight_log_segment_end(app_flight_log *fl, const char *reason) {
    if (!fl)
        return;
    if (fl->fp) {
        fprintf(fl->fp, "# event=end reason=%s rows=%llu\n", reason ? reason : "end",
                (unsigned long long)fl->rows_segment);
        fclose(fl->fp);
        fl->fp = NULL;
        fl_segment_record(fl, reason, fl->segment_last_t_ms >= fl->segment_first_t_ms
                                          ? fl->segment_last_t_ms - fl->segment_first_t_ms
                                          : 0u);
    }
    fl->segment_open = 0;
}

/* T-182: создание папки/meta/CSV при достижении порога min_flight_ms и
 * сброс буферизованных строк первых (до)port 3 с. */
static int fl_materialize(app_flight_log *fl) {
    size_t i;
    if (!fl || !fl->cfg.enabled)
        return 0;
    if (fl->flight_saved && fl->session_open)
        return 1;
    if (!fl->session_open) {
        app_flight_log_info info;
        memset(&info, 0, sizeof(info));
        info.backend = fl->p_backend;
        info.preset = fl->p_preset;
        info.level = fl->p_level;
        info.seed = fl->p_seed;
        info.app_version = fl->p_app_version;
        info.git_commit = fl->p_git_commit;
        info.replay = fl->p_replay;
        info.replay_of = fl->p_replay_of;
        info.replay_session = fl->p_replay_session;
        info.replay_backend = fl->p_replay_backend;
        info.replay_source_commit = fl->p_replay_source_commit;
        info.replay_source_sha256 = fl->p_replay_source_sha256;
        info.replay_source_meta_sha256 = fl->p_replay_source_meta_sha256;
        info.replay_source_preset = fl->p_replay_source_preset;
        info.replay_source_level = fl->p_replay_source_level;
        info.replay_end_reason = fl->p_replay_end_reason;
        info.replay_duration_ms = fl->p_replay_duration_ms;
        info.replay_source_autotest = fl->p_replay_source_autotest;
        info.replay_source_segments = fl->p_replay_source_segments;
        {
            int si;
            for (si = 0; si < APP_FLIGHT_LOG_MAX_SEGMENTS; si++) {
                info.replay_source_segment_sha256[si] =
                    fl->p_replay_source_segment_sha256[si][0]
                        ? fl->p_replay_source_segment_sha256[si]
                        : NULL;
            }
        }
        if (!app_flight_log_session_begin(fl, &info))
            return 0;
    }
    if (fl->cfg.csv_enabled && !fl->fp) {
        size_t ev = 0u;
        if (!app_flight_log_segment_begin(fl, NULL))
            return 0;
        /* T-205: строки и события первых <3 с выводим в исходном порядке
         * (событие пишется после after_row строк, накопленных к его моменту). */
        for (i = 0u; i < fl->pending_count; i++) {
            while (ev < fl->pending_event_count &&
                   fl->pending_events[ev].after_row <= (uint32_t)i) {
                if (fl->fp && fl->segment_open)
                    fl_write_event_line(fl->fp, fl->pending_events[ev].name,
                                        fl->pending_events[ev].detail);
                ev++;
            }
            if (fl->limit_reached)
                break;
            if (fl->rows_segment >= fl->cfg.max_rows) {
                fl_limit_close(fl);
                break;
            }
            (void)app_flight_log_sample(fl, &fl->pending[i]);
        }
        while (ev < fl->pending_event_count) {
            if (fl->fp && fl->segment_open)
                fl_write_event_line(fl->fp, fl->pending_events[ev].name,
                                    fl->pending_events[ev].detail);
            ev++;
        }
        if (fl->fp)
            fflush(fl->fp);
        fl_pending_free(fl);
        if (fl->flight_pending_limit && fl->fp) {
            fl_limit_close(fl);
            fl->flight_pending_limit = 0;
        }
    } else {
        fl_pending_free(fl);
    }
    fl->flight_saved = 1;
    return 1;
}

int app_flight_log_flight_begin(app_flight_log *fl, const app_flight_log_info *info,
                                const app_flight_log_row *first_row) {
    uint64_t t0 = 0u;
    if (!fl || !fl->cfg.enabled)
        return 0;
    if (fl->flight_open)
        app_flight_log_flight_end(fl, fl->flight_last_ms, "rebegin");
    fl->flight_open = 1;
    fl->flight_saved = 0;
    fl->flight_pending_limit = 0;
    fl->pending_count = 0u;
    fl->pending_event_count = 0u;
    fl->limit_reached = 0;
    fl->limit_warned = 0;
    fl->flight_duration_ms = 0u;
    fl->end_reason[0] = '\0';
    fl->telemetry_seen = 0;
    fl->last_vbat_v = 0.0f;
    fl->last_ibat_a = 0.0f;
    fl->min_cell_v = 0.0f;
    fl->last_soc = 0.0f;
    if (info) {
        fl_copy(fl->p_backend, sizeof(fl->p_backend), info->backend);
        fl_copy(fl->p_preset, sizeof(fl->p_preset), info->preset);
        fl_copy(fl->p_level, sizeof(fl->p_level), info->level);
        fl->p_seed = info->seed;
        fl_copy(fl->p_app_version, sizeof(fl->p_app_version), info->app_version);
        fl_copy(fl->p_git_commit, sizeof(fl->p_git_commit), info->git_commit);
        fl->p_replay = info->replay ? 1 : 0;
        fl_copy(fl->p_replay_of, sizeof(fl->p_replay_of), info->replay_of);
        fl_copy(fl->p_replay_session, sizeof(fl->p_replay_session), info->replay_session);
        fl_copy(fl->p_replay_backend, sizeof(fl->p_replay_backend), info->replay_backend);
        fl_copy(fl->p_replay_source_commit, sizeof(fl->p_replay_source_commit),
                info->replay_source_commit);
        fl_copy(fl->p_replay_source_sha256, sizeof(fl->p_replay_source_sha256),
                info->replay_source_sha256);
        fl_copy(fl->p_replay_source_meta_sha256, sizeof(fl->p_replay_source_meta_sha256),
                info->replay_source_meta_sha256);
        fl_copy(fl->p_replay_source_preset, sizeof(fl->p_replay_source_preset),
                info->replay_source_preset);
        fl_copy(fl->p_replay_source_level, sizeof(fl->p_replay_source_level),
                info->replay_source_level);
        fl_copy(fl->p_replay_end_reason, sizeof(fl->p_replay_end_reason),
                info->replay_end_reason);
        fl->p_replay_duration_ms = info->replay_duration_ms;
        fl->p_replay_source_autotest = info->replay_source_autotest ? 1 : 0;
        fl->p_replay_source_segments = info->replay_source_segments;
        if (fl->p_replay_source_segments < 0)
            fl->p_replay_source_segments = 0;
        if (fl->p_replay_source_segments > APP_FLIGHT_LOG_MAX_SEGMENTS)
            fl->p_replay_source_segments = APP_FLIGHT_LOG_MAX_SEGMENTS;
        {
            int si;
            for (si = 0; si < APP_FLIGHT_LOG_MAX_SEGMENTS; si++)
                fl->p_replay_source_segment_sha256[si][0] = '\0';
            for (si = 0; si < fl->p_replay_source_segments; si++) {
                if (info->replay_source_segment_sha256[si] &&
                    info->replay_source_segment_sha256[si][0])
                    fl_copy(fl->p_replay_source_segment_sha256[si],
                            sizeof(fl->p_replay_source_segment_sha256[si]),
                            info->replay_source_segment_sha256[si]);
            }
        }
    }
    if (fl->restart_pending && fl->session_open) {
        fl->pending_use_session = 1;
        fl->forced_session[0] = '\0';
    } else {
        fl->pending_use_session = 0;
        if (fl->session_open) {
            fl->session_open = 0;
            fl->segment_open = 0;
        }
        fl_compute_tz(&fl->tz_offset_min, fl->forced_session, sizeof(fl->forced_session));
    }
    fl->restart_pending = 0;
    t0 = first_row ? first_row->t_ms : 0u;
    fl->flight_start_ms = t0;
    fl->flight_last_ms = t0;
    if (first_row && fl->cfg.csv_enabled) {
        if (fl->cfg.max_rows == 0u || fl->pending_count < fl->cfg.max_rows)
            (void)fl_pending_push(fl, first_row);
        else
            fl->flight_pending_limit = 1;
    }
    if (fl->min_flight_ms == 0u ||
        (first_row && first_row->t_ms - fl->flight_start_ms >= fl->min_flight_ms))
        (void)fl_materialize(fl);
    printf("mt_app: FLIGHT_LOG_ARM t_ms=0 csv=%d blackbox=%d min_ms=%u\n",
           fl->cfg.csv_enabled, fl->cfg.blackbox_enabled, (unsigned)fl->min_flight_ms);
    return 1;
}

int app_flight_log_flight_sample(app_flight_log *fl, const app_flight_log_row *row) {
    if (!fl || !row || !fl->flight_open)
        return 0;
    if (row->t_ms < fl->flight_start_ms)
        return 0;
    fl->flight_last_ms = row->t_ms;
    if (!fl->cfg.csv_enabled) {
        if (!fl->flight_saved &&
            row->t_ms - fl->flight_start_ms >= fl->min_flight_ms)
            (void)fl_materialize(fl);
        return 1;
    }
    if (!fl->flight_saved) {
        if (fl->pending_count >= fl->cfg.max_rows)
            fl->flight_pending_limit = 1;
        else
            (void)fl_pending_push(fl, row);
        if (row->t_ms - fl->flight_start_ms >= fl->min_flight_ms)
            (void)fl_materialize(fl);
        return 1;
    }
    if (fl->limit_reached)
        return 0;
    if (fl->rows_segment >= fl->cfg.max_rows) {
        fl_limit_close(fl);
        return 0;
    }
    return app_flight_log_sample(fl, row);
}

int app_flight_log_flight_end(app_flight_log *fl, uint64_t end_ms, const char *reason) {
    int saved = 0;
    if (!fl || !fl->flight_open)
        return 0;
    if (end_ms < fl->flight_start_ms)
        end_ms = fl->flight_start_ms;
    fl->flight_last_ms = end_ms;
    fl->flight_duration_ms = end_ms - fl->flight_start_ms;
    snprintf(fl->end_reason, sizeof(fl->end_reason), "%s", reason ? reason : "disarm");
    if (!fl->flight_saved && fl->flight_duration_ms >= fl->min_flight_ms)
        (void)fl_materialize(fl);
    if (fl->flight_saved) {
        if (fl->cfg.csv_enabled)
            app_flight_log_segment_end(fl, reason ? reason : "disarm");
        if (fl->session_open) {
            fl_segment_record(fl, fl->end_reason, fl->flight_duration_ms);
            fl_write_meta(fl, 1);
            if (fl->cfg.csv_enabled)
                printf("mt_app: FLIGHT_LOG path=%s rows=%llu segments=%d limit_reached=%d "
                       "duration_ms=%llu reason=%s\n",
                       fl->csv_path[0] ? fl->csv_path : "-", (unsigned long long)fl->rows_total,
                       fl->segment_index, fl->limit_reached ? 1 : 0,
                       (unsigned long long)fl->flight_duration_ms, fl->end_reason);
            else
                printf("mt_app: FLIGHT_LOG dir=%s csv=0 rows=0 segments=%d duration_ms=%llu "
                       "reason=%s\n",
                       fl->session_dir, fl->segment_index,
                       (unsigned long long)fl->flight_duration_ms, fl->end_reason);
        }
        saved = 1;
        fl->session_open = 0;
        fl->segment_open = 0;
        fl->restart_pending = 0;
    } else {
        printf("mt_app: FLIGHT_LOG_DISCARD duration_ms=%llu min_ms=%u reason=short\n",
               (unsigned long long)fl->flight_duration_ms, (unsigned)fl->min_flight_ms);
        fl_pending_free(fl);
        if (fl->pending_use_session && fl->session_open)
            fl->restart_pending = 1; /* папка предыдущего сегмента остаётся */
        else
            fl->restart_pending = 0;
    }
    fl->flight_open = 0;
    fl->flight_saved = 0;
    fl->pending_use_session = 0;
    return saved;
}

int app_flight_log_flight_restart(app_flight_log *fl, uint64_t end_ms) {
    int saved = 0;
    if (!fl || !fl->flight_open)
        return 0;
    if (end_ms < fl->flight_start_ms)
        end_ms = fl->flight_start_ms;
    fl->flight_last_ms = end_ms;
    fl->flight_duration_ms = end_ms - fl->flight_start_ms;
    snprintf(fl->end_reason, sizeof(fl->end_reason), "restart");
    if (!fl->flight_saved && fl->flight_duration_ms >= fl->min_flight_ms)
        (void)fl_materialize(fl);
    if (fl->flight_saved) {
        if (fl->cfg.csv_enabled) {
            app_flight_log_event(fl, "restart", NULL);
            app_flight_log_segment_end(fl, "restart");
        }
        if (fl->session_open) {
            fl_segment_record(fl, "restart", fl->flight_duration_ms);
            fl_write_meta(fl, 0);
        }
        fl->restart_pending = 1;
        saved = 1;
    } else {
        printf("mt_app: FLIGHT_LOG_DISCARD duration_ms=%llu min_ms=%u reason=restart_short\n",
               (unsigned long long)fl->flight_duration_ms, (unsigned)fl->min_flight_ms);
        fl_pending_free(fl);
        if (fl->pending_use_session && fl->session_open)
            fl->restart_pending = 1;
    }
    fl->flight_open = 0;
    fl->flight_saved = 0;
    fl->pending_use_session = 0;
    return saved;
}

void app_flight_log_flight_discard(app_flight_log *fl, const char *reason) {
    if (!fl || !fl->flight_open)
        return;
    fl->flight_duration_ms = fl->flight_last_ms - fl->flight_start_ms;
    snprintf(fl->end_reason, sizeof(fl->end_reason), "%s", reason ? reason : "discard");
    if (fl->flight_saved) {
        if (fl->cfg.csv_enabled)
            app_flight_log_segment_end(fl, reason ? reason : "discard");
        if (fl->session_open) {
            fl_segment_record(fl, fl->end_reason, fl->flight_duration_ms);
            fl_write_meta(fl, 1);
        }
    } else {
        fl_pending_free(fl);
        printf("mt_app: FLIGHT_LOG_DISCARD duration_ms=%llu min_ms=%u reason=%s\n",
               (unsigned long long)fl->flight_duration_ms, (unsigned)fl->min_flight_ms,
               fl->end_reason);
    }
    fl->flight_open = 0;
    fl->flight_saved = 0;
    fl->restart_pending = 0;
    fl->pending_use_session = 0;
    if (fl->flight_duration_ms >= fl->min_flight_ms)
        fl->session_open = 0;
}

int app_flight_log_flight_is_open(const app_flight_log *fl) {
    return fl && fl->flight_open;
}

int app_flight_log_flight_is_saved(const app_flight_log *fl) {
    return fl && fl->flight_saved;
}

void app_flight_log_close(app_flight_log *fl) {
    if (!fl)
        return;
    if (fl->cfg.enabled) {
        if (fl->flight_open)
            (void)app_flight_log_flight_end(fl, fl->flight_last_ms, "exit");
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
            fl->session_open = 0;
        }
    }
    fl_pending_free(fl);
    if (fl->iobuf) {
        free(fl->iobuf);
        fl->iobuf = NULL;
    }
    fl->session_open = 0;
    fl->segment_open = 0;
    fl->flight_open = 0;
    fl->flight_saved = 0;
}

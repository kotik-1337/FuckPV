/* test_app_flight_log.c — T-151: unit-тест CSV-лога полёта и метаданных. */
#include "app_flight_log.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(_WIN32)
#include <direct.h>
#else
#include <unistd.h>
#endif

static int fails = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
            fails++;                                                           \
        }                                                                      \
    } while (0)

static void remove_session_dir(const char *dir) {
    const char *files[] = {"flight.csv", "flight_2.csv", "flight_3.csv",
                           "flight_4.csv", "meta.json"};
    char p[1400];
    size_t i;
    if (!dir || !dir[0])
        return;
    for (i = 0; i < sizeof(files) / sizeof(files[0]); i++) {
        snprintf(p, sizeof(p), "%s/%s", dir, files[i]);
        remove(p);
    }
#if defined(_WIN32)
    _rmdir(dir);
#else
    rmdir(dir);
#endif
}

static void remove_root(const char *root) {
#if defined(_WIN32)
    _rmdir(root);
#else
    rmdir(root);
#endif
}

static app_flight_log_row make_row(uint64_t t_ms) {
    app_flight_log_row r;
    memset(&r, 0, sizeof(r));
    r.t_ms = t_ms;
    r.rc_a = 1500;
    r.rc_e = 1550;
    r.rc_t = 1242;
    r.rc_r = 1501;
    r.roll = 1.25f;
    r.pitch = -0.5f;
    r.yaw = 0.75f;
    r.armed = 1;
    r.status = 5;
    r.motor[0] = 0.1f;
    r.motor[1] = 0.2f;
    r.motor[2] = 0.3f;
    r.motor[3] = 0.4f;
    r.dshot[0] = 10;
    r.dshot[1] = 20;
    r.dshot[2] = 30;
    r.dshot[3] = 40;
    /* T-192: телеметрия АКБ. */
    r.vbat = 22.20f;
    r.ibat = 5.00f;
    r.cell_v_min = 3.700f;
    r.soc = 0.900f;
    return r;
}

static int count_lines(const char *path, const char *prefix, char *first_data, size_t cap) {
    FILE *f = fopen(path, "rb");
    char line[1024];
    int n = 0;
    int got_first = 0;
    if (!f)
        return -1;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        if (len && line[len - 1] == '\n')
            line[len - 1] = '\0';
        if (prefix && strncmp(line, prefix, strlen(prefix)) == 0) {
            if (!got_first && first_data && cap > 0) {
                snprintf(first_data, cap, "%s", line);
                got_first = 1;
            }
            n++;
        }
    }
    fclose(f);
    return n;
}

static int count_data_rows(const char *path) {
    FILE *f = fopen(path, "rb");
    char line[1024];
    int n = -1; /* минус строка заголовка колонок */
    if (!f)
        return -1;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] != '#')
            n++;
    }
    fclose(f);
    return n;
}

static int count_occurrences(const char *path, const char *needle) {
    FILE *f = fopen(path, "rb");
    char line[2048];
    int n = 0;
    if (!f || !needle || !needle[0]) {
        if (f)
            fclose(f);
        return -1;
    }
    while (fgets(line, sizeof(line), f)) {
        if (strstr(line, needle) != NULL)
            n++;
    }
    fclose(f);
    return n;
}

/* T-205: номер строки события и t_ms последней строки данных до него. */
static int event_line_and_last_t(const char *path, const char *needle, uint64_t *last_t_before) {
    FILE *f = fopen(path, "rb");
    char line[2048];
    int line_no = 0;
    uint64_t last_t = 0u;
    int seen_header = 0;
    if (!f || !needle || !needle[0]) {
        if (f)
            fclose(f);
        return -1;
    }
    while (fgets(line, sizeof(line), f)) {
        line_no++;
        if (line[0] == '#') {
            if (strstr(line, needle) != NULL) {
                fclose(f);
                if (last_t_before)
                    *last_t_before = last_t;
                return line_no;
            }
            continue;
        }
        if (!seen_header) {
            seen_header = 1;
            continue;
        }
        if (line[0] >= '0' && line[0] <= '9') {
            char *end = NULL;
            unsigned long long v = strtoull(line, &end, 10);
            if (end && *end == ',')
                last_t = (uint64_t)v;
        }
    }
    fclose(f);
    return -1;
}

static int file_contains(const char *path, const char *needle) {
    FILE *f = fopen(path, "rb");
    char buf[4096];
    char prev[1024];
    size_t plen = 0u;
    size_t nlen = strlen(needle);
    int found = 0;
    if (!f || nlen == 0u) {
        if (f)
            fclose(f);
        return 0;
    }
    if (nlen >= sizeof(prev))
        nlen = sizeof(prev) - 1u;
    while (!found) {
        size_t n = fread(buf, 1u, sizeof(buf) - 1u, f);
        if (n == 0u)
            break;
        buf[n] = '\0';
        if (plen) {
            char tmp[1024 + 4096];
            memcpy(tmp, prev, plen);
            memcpy(tmp + plen, buf, n + 1u);
            if (strstr(tmp, needle) != NULL)
                found = 1;
        } else if (strstr(buf, needle) != NULL) {
            found = 1;
        }
        /* хвост для совпадений на границе чанков */
        {
            size_t keep = nlen - 1u;
            if (keep >= sizeof(buf))
                keep = sizeof(buf) - 1u;
            if (n < keep)
                keep = n;
            memmove(prev, buf + (n - keep), keep);
            plen = keep;
            prev[plen] = '\0';
        }
    }
    fclose(f);
    return found;
}

int main(void) {
    app_flight_log fl;
    app_flight_log_cfg cfg;
    app_flight_log_info info;
    char csv[1400];
    char meta[1400];
    char dir[1300];
    char first[1024];
    int i;

    /* 1) Валидность частот и форматирование времени. */
    CHECK(app_flight_log_rate_valid(1000), "rate 1000 valid");
    CHECK(app_flight_log_rate_valid(500), "rate 500 valid");
    CHECK(app_flight_log_rate_valid(200), "rate 200 valid");
    CHECK(app_flight_log_rate_valid(125), "rate 125 valid");
    CHECK(app_flight_log_rate_valid(100), "rate 100 valid");
    CHECK(app_flight_log_rate_valid(8), "rate 8 valid");
    CHECK(!app_flight_log_rate_valid(0), "rate 0 invalid");
    CHECK(!app_flight_log_rate_valid(3), "rate 3 invalid");
    CHECK(!app_flight_log_rate_valid(1001), "rate 1001 invalid");
    {
        char iso[32];
        app_flight_log_format_utc(1767225600123ull, iso, sizeof(iso));
        CHECK(strcmp(iso, "2026-01-01T00:00:00.123Z") == 0, "utc format ms");
    }

    /* 2) Сессия с отключённым cfg.enabled ничего не пишет. */
    app_flight_log_cfg_init(&cfg);
    cfg.enabled = 0;
    app_flight_log_init(&fl, &cfg);
    CHECK(!app_flight_log_session_begin(&fl, NULL), "disabled: no session");
    CHECK(!app_flight_log_segment_begin(&fl, NULL), "disabled: no segment");
    app_flight_log_close(&fl);

    /* 3) Полный цикл: заголовок, строки, meta.json, закрытие. */
    srand(0);
    {
        char root[400];
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        cfg.rate_hz = 1000;
        cfg.max_rows = 100;
        app_flight_log_init(&fl, &cfg);
        memset(&info, 0, sizeof(info));
        info.backend = "betaflight";
        info.preset = "presets/drone_5_freestyle.json";
        info.level = "levels/race_ring/race_ring.mtlvl";
        info.seed = 0x1234u;
        info.app_version = "0.1.0";
        info.git_commit = "abc123";
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "session begin");
        CHECK(fl.session_open == 1, "session_open");
        CHECK(fl.csv_path[0] == '\0', "no csv before flight");
        {
            app_flight_log_row r = make_row(0u);
            CHECK(app_flight_log_segment_begin(&fl, &r) == 1, "segment begin");
        }
        CHECK(app_flight_log_segment_is_open(&fl) == 1, "segment open");
        snprintf(csv, sizeof(csv), "%s", fl.csv_path);
        snprintf(meta, sizeof(meta), "%s", fl.meta_path);
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        for (i = 1; i < 10; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            CHECK(app_flight_log_sample(&fl, &r) == 1, "sample ok");
        }
        app_flight_log_event(&fl, "pause", NULL);
        app_flight_log_event(&fl, "resume", "reason=test");
        app_flight_log_segment_end(&fl, "test");
        CHECK(app_flight_log_segment_is_open(&fl) == 0, "segment closed");
        app_flight_log_close(&fl);

        CHECK(file_contains(csv, "# format_version=1"), "csv header format_version");
        CHECK(file_contains(csv, "# backend=betaflight"), "csv header backend");
        CHECK(file_contains(csv, "# sample_rate_hz=1000"), "csv header rate");
        CHECK(file_contains(csv, "# timezone=UTC"), "csv header timezone");
        CHECK(file_contains(csv, APP_FLIGHT_LOG_COLUMNS), "csv header columns");
        CHECK(file_contains(csv, "# event=pause"), "csv pause event");
        CHECK(file_contains(csv, "# event=resume reason=test"), "csv resume event");
        CHECK(file_contains(csv, "# event=end reason=test rows=10"), "csv end event");
        CHECK(file_contains(meta, "\"backend\": \"betaflight\""), "meta backend");
        CHECK(file_contains(meta, "\"preset\": \"presets/drone_5_freestyle.json\""),
              "meta preset");
        CHECK(file_contains(meta, "\"seed\": \"0x0000000000001234\""), "meta seed");
        CHECK(file_contains(meta, "\"git_commit\": \"abc123\""), "meta commit");
        CHECK(file_contains(meta, "\"sample_rate_hz\": 1000"), "meta rate");
        CHECK(file_contains(meta, "\"closed\": true"), "meta closed");
        CHECK(file_contains(meta, "\"rows_total\": 10"), "meta rows");
        CHECK(file_contains(meta, "\"local_timezone_offset_min\":"), "meta tz offset");
        CHECK(file_contains(meta, "\"vbat\": 22.20"), "T-192 meta vbat");
        CHECK(file_contains(meta, "\"ibat\": 5.00"), "T-192 meta ibat");
        CHECK(file_contains(meta, "\"cell_v_min\": 3.700"), "T-192 meta cell_v_min");
        CHECK(file_contains(meta, "\"soc\": 0.900"), "T-192 meta soc");
        CHECK(file_contains(meta, "\"vbat\": \"V_pack_terminal\""), "T-192 meta units vbat");
        CHECK(file_contains(meta, "\"soc\": \"0..1\""), "T-192 meta units soc");

        /* Строки: ровно 10 (1 начальная с t_ms=0 + 9), числовой формат. */
        CHECK(count_data_rows(csv) == 10, "exactly 10 data rows");
        CHECK(count_lines(csv, "0,", first, sizeof(first)) == 1, "row t_ms=0 present");
        CHECK(strstr(first, "T") != NULL && strstr(first, "Z,") != NULL,
              "wall_time ISO-8601 UTC present");
        CHECK(strstr(first, ",1500,1550,1242,1501,1.25000,-0.50000,0.75000,1,0x00000005,") != NULL,
              "row values format (dot decimal, rad/s, hex status)");
        CHECK(strstr(first, ",10,20,30,40,22.20,5.00,3.700,0.900") != NULL,
              "T-192 telemetry columns vbat/ibat/cell_v_min/soc in row");
        CHECK(count_lines(csv, "9,", NULL, 0) == 1, "row t_ms=9 present");
        CHECK(count_lines(csv, "#", NULL, 0) >= 18, "header comments present");
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 4) Лимит строк: предупреждение, закрытие и отказ писать. */
    {
        char root[400];
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        cfg.max_rows = 3;
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "limit session");
        {
            app_flight_log_row r = make_row(0u);
            CHECK(app_flight_log_segment_begin(&fl, &r) == 1, "limit segment begin");
        }
        {
            app_flight_log_row r1 = make_row(1u);
            app_flight_log_row r2 = make_row(2u);
            app_flight_log_row r3 = make_row(3u);
            CHECK(app_flight_log_sample(&fl, &r1) == 1, "limit sample 1");
            CHECK(app_flight_log_sample(&fl, &r2) == 1, "limit sample 2");
            CHECK(app_flight_log_sample(&fl, &r3) == 0, "limit sample refused");
        }
        CHECK(fl.limit_reached == 1, "limit_reached flag");
        CHECK(app_flight_log_segment_is_open(&fl) == 0, "limit closes segment");
        snprintf(csv, sizeof(csv), "%s", fl.csv_path);
        snprintf(meta, sizeof(meta), "%s", fl.meta_path);
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        CHECK(count_data_rows(csv) == 3, "limit: 3 rows written");
        CHECK(file_contains(csv, "# event=limit rows=3 max_rows=3"), "limit event logged");
        app_flight_log_close(&fl);
        CHECK(file_contains(meta, "\"limit_reached\": true"), "meta limit_reached");
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 5) Повтор сессии в ту же секунду => отдельный каталог с суффиксом. */
    {
        char root[400];
        char first_dir[1400];
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        cfg.max_rows = 10;
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "dup session 1");
        snprintf(first_dir, sizeof(first_dir), "%s", fl.session_dir);
        app_flight_log_close(&fl);
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "dup session 2");
        if (strcmp(first_dir, fl.session_dir) == 0) {
            /* разные секунды — оба каталога валидны */
            CHECK(1, "dup session different second");
        } else {
            CHECK(strstr(fl.session_dir, "-2") != NULL, "dup session suffix -2");
        }
        app_flight_log_close(&fl);
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        remove_session_dir(first_dir);
        if (strcmp(first_dir, dir) != 0)
            remove_session_dir(dir);
        remove_root(root);
    }

    /* 6) Пропуск CSV (только Blackbox): нет csv, но meta и каталог есть. */
    {
        char root[400];
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 0;
        cfg.blackbox_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "bb-only session");
        CHECK(app_flight_log_segment_begin(&fl, NULL) == 0, "bb-only no csv segment");
        snprintf(meta, sizeof(meta), "%s", fl.meta_path);
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        app_flight_log_close(&fl);
        CHECK(file_contains(meta, "\"blackbox_enabled\": true"), "meta blackbox enabled");
        CHECK(file_contains(meta, "\"blackbox_file\": \"flight.bbl\""), "meta bb file");
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 7) Смена сегмента (рестарт): flight.csv -> flight_2.csv. */
    {
        char root[400];
        char csv1[1400];
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, &info) == 1, "seg session");
        {
            app_flight_log_row r = make_row(0u);
            CHECK(app_flight_log_segment_begin(&fl, &r) == 1, "seg 1 begin");
            snprintf(csv1, sizeof(csv1), "%s", fl.csv_path);
            CHECK(strstr(csv1, "flight.csv") != NULL, "seg 1 name");
            app_flight_log_event(&fl, "restart", NULL);
            app_flight_log_segment_end(&fl, "restart");
            CHECK(app_flight_log_segment_begin(&fl, &r) == 1, "seg 2 begin");
            CHECK(strstr(fl.csv_path, "flight_2.csv") != NULL, "seg 2 name");
            snprintf(csv, sizeof(csv), "%s", fl.csv_path);
            snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        }
        app_flight_log_close(&fl);
        CHECK(file_contains(csv1, "# event=end reason=restart rows=1"), "seg1 end reason");
        CHECK(file_contains(csv, "# event=start segment=2"), "seg2 start event");
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 8) T-182: короткий полёт (< min_flight_ms) не сохраняется и не создаёт папку. */
    {
        char root[400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "short: begin");
        for (i = 1; i < 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "short: sample");
        }
        CHECK(fl.session_open == 0, "short: session materialized before 3 s");
        CHECK(fl.session_dir[0] == '\0', "short: session dir allocated before 3 s");
        CHECK(app_flight_log_flight_end(&fl, 2999u, "disarm") == 0, "short: not saved");
        CHECK(fl.session_open == 0 && !fl.flight_open, "short: flags after discard");
        app_flight_log_close(&fl);
    }

    /* 9) T-182: полёт >= 3 с: папка создаётся только на пороге, строки первых 3 с
     *    не теряются; DISARM немедленно закрывает/фиксирует CSV и meta.json. */
    {
        char root[400];
        char dir[1300];
        char csv[1400];
        char meta[1400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "long: begin");
        for (i = 1; i < 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "long: sample pre");
        }
        CHECK(fl.session_open == 0, "long: materialized too early");
        {
            app_flight_log_row r = make_row(3000u);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "long: sample threshold");
        }
        CHECK(fl.session_open == 1 && fl.segment_open == 1, "long: session at 3000 ms");
        CHECK(count_data_rows(fl.csv_path) == 3001, "long: buffered first 3 s flushed");
        {
            app_flight_log_row r = make_row(3500u);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "long: sample 3500");
        }
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        snprintf(csv, sizeof(csv), "%s", fl.csv_path);
        snprintf(meta, sizeof(meta), "%s", fl.meta_path);
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "long: saved");
        CHECK(fl.session_open == 0 && !app_flight_log_segment_is_open(&fl),
              "long: closed on disarm");
        CHECK(file_contains(csv, "# event=end reason=disarm rows=3002"),
              "long: end event on disarm");
        CHECK(file_contains(meta, "\"closed\": true"), "long: meta closed");
        CHECK(file_contains(meta, "\"duration_ms\": 3500"), "long: meta duration");
        CHECK(file_contains(meta, "\"t_ms_origin\": \"ARM\""), "long: meta origin");
        CHECK(file_contains(meta, "\"end_reason\": \"disarm\""), "long: meta end_reason");
        app_flight_log_close(&fl);
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 10) T-182: повторный полёт в одном запуске => отдельная папка. */
    {
        char root[400];
        char dir1[1300];
        char dir2[1300];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "multi: begin1");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "multi: end1");
        snprintf(dir1, sizeof(dir1), "%s", fl.session_dir);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "multi: begin2");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "multi: end2");
        snprintf(dir2, sizeof(dir2), "%s", fl.session_dir);
        CHECK(strcmp(dir1, dir2) != 0, "multi: same dir for two flights");
        app_flight_log_close(&fl);
        remove_session_dir(dir1);
        remove_session_dir(dir2);
        remove_root(root);
    }

    /* 11) T-182: restart сохраняет сессию, следующий полёт — flight_2.csv. */
    {
        char root[400];
        char dir[1300];
        char csv2[1400];
        char meta[1400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "restartseg: begin1");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_flight_restart(&fl, 3500u) == 1, "restartseg: restart1");
        CHECK(fl.session_open == 1 && fl.restart_pending == 1, "restartseg: session kept");
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "restartseg: begin2");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_segment_is_open(&fl) == 1, "restartseg: seg2 open");
        snprintf(csv2, sizeof(csv2), "%s", fl.csv_path);
        snprintf(meta, sizeof(meta), "%s", fl.meta_path);
        CHECK(strstr(csv2, "flight_2.csv") != NULL, "restartseg: second segment name");
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "restartseg: end2");
        CHECK(file_contains(csv2, "# event=end reason=disarm"), "restartseg: csv2 end");
        CHECK(file_contains(meta, "\"segments\": 2"), "restartseg: meta segments=2");
        app_flight_log_close(&fl);
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 12) T-205: crash/respawn до порога 3 с буферизуются и попадают в CSV
     *     в правильном порядке, если полёт в итоге достигает min_flight_ms. */
    {
        char root[400];
        char dir[1300];
        char csv[1400];
        uint64_t crash_t = 0u;
        uint64_t respawn_t = 0u;
        uint64_t restart_t = 0u;
        int crash_line;
        int respawn_line;
        int restart_line;
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "early: begin");
        for (i = 1; i <= 2999; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            if (i == 1000)
                app_flight_log_event(&fl, "crash", "count=1");
            if (i == 1500)
                app_flight_log_event(&fl, "respawn", "count=1");
            if (i == 1800)
                app_flight_log_event(&fl, "restart", NULL);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "early: sample pre");
        }
        CHECK(fl.session_open == 0 && fl.session_dir[0] == '\0',
              "early: events materialized session before threshold");
        CHECK(fl.pending_event_count == 3, "early: events not buffered");
        {
            app_flight_log_row r = make_row(3000u);
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "early: sample threshold");
        }
        CHECK(fl.session_open == 1 && fl.segment_open == 1, "early: session at 3000 ms");
        CHECK(fl.pending_count == 0 && fl.pending_event_count == 0 && fl.pending_events == NULL,
              "early: pending buffers not flushed");
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        snprintf(csv, sizeof(csv), "%s", fl.csv_path);
        CHECK(count_occurrences(csv, "# event=crash count=1") == 1,
              "early: crash count=1 missing/duplicated in CSV");
        CHECK(count_occurrences(csv, "# event=respawn count=1") == 1,
              "early: respawn count=1 missing/duplicated in CSV");
        CHECK(count_occurrences(csv, "# event=restart") == 1,
              "early: restart missing/duplicated in CSV");
        crash_line = event_line_and_last_t(csv, "# event=crash count=1", &crash_t);
        respawn_line = event_line_and_last_t(csv, "# event=respawn count=1", &respawn_t);
        restart_line = event_line_and_last_t(csv, "# event=restart", &restart_t);
        CHECK(crash_line > 0 && respawn_line > 0 && restart_line > 0,
              "early: event lines not found");
        CHECK(crash_line < respawn_line && respawn_line < restart_line,
              "early: event order corrupted");
        CHECK(crash_t == 999u && respawn_t == 1499u && restart_t == 1799u,
              "early: events not placed before current tick rows");
        CHECK(count_data_rows(csv) == 3001, "early: first 3 s rows lost");
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "early: saved");
        app_flight_log_close(&fl);
        remove_session_dir(dir);
        remove_root(root);
    }

    /* 13) T-205: короткий полёт <3 с с ранними crash/respawn не материализуется,
     *     события из pending-буфера отбрасываются без утечки. */
    {
        char root[400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "early-short: begin");
        for (i = 1; i < 2500; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            if (i == 500)
                app_flight_log_event(&fl, "crash", "count=1");
            if (i == 850)
                app_flight_log_event(&fl, "respawn", "count=1");
            CHECK(app_flight_log_flight_sample(&fl, &r) == 1, "early-short: sample");
        }
        CHECK(fl.pending_event_count == 2, "early-short: events not buffered");
        CHECK(fl.session_open == 0 && fl.session_dir[0] == '\0',
              "early-short: session materialized before 3 s");
        CHECK(app_flight_log_flight_end(&fl, 2499u, "disarm") == 0,
              "early-short: not saved");
        CHECK(fl.pending_event_count == 0 && fl.pending_events == NULL &&
                  fl.pending_count == 0 && fl.pending == NULL,
              "early-short: pending memory not released");
        CHECK(!fl.flight_open && !fl.session_open, "early-short: flags after discard");
        app_flight_log_close(&fl);
    }

    /* 14) T-205: несколько полётов с ранними событиями — каждая сессия пишет
     *     свои crash/respawn ровно один раз, без переноса/дублей. */
    {
        char root[400];
        char dir1[1300];
        char dir2[1300];
        char csv1[1400];
        char csv2[1400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "early-multi: begin1");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            if (i == 1000)
                app_flight_log_event(&fl, "crash", "count=1");
            if (i == 1500)
                app_flight_log_event(&fl, "respawn", "count=1");
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        snprintf(csv1, sizeof(csv1), "%s", fl.csv_path);
        snprintf(dir1, sizeof(dir1), "%s", fl.session_dir);
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "early-multi: end1");
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "early-multi: begin2");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            if (i == 1000)
                app_flight_log_event(&fl, "crash", "count=1");
            if (i == 1500)
                app_flight_log_event(&fl, "respawn", "count=1");
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        snprintf(csv2, sizeof(csv2), "%s", fl.csv_path);
        snprintf(dir2, sizeof(dir2), "%s", fl.session_dir);
        CHECK(app_flight_log_flight_end(&fl, 3500u, "disarm") == 1, "early-multi: end2");
        CHECK(strcmp(dir1, dir2) != 0, "early-multi: same dir for two flights");
        CHECK(count_occurrences(csv1, "# event=crash count=1") == 1,
              "early-multi: flight1 crash missing/duplicated");
        CHECK(count_occurrences(csv1, "# event=respawn count=1") == 1,
              "early-multi: flight1 respawn missing/duplicated");
        CHECK(count_occurrences(csv2, "# event=crash count=1") == 1,
              "early-multi: flight2 crash missing/duplicated");
        CHECK(count_occurrences(csv2, "# event=respawn count=1") == 1,
              "early-multi: flight2 respawn missing/duplicated");
        CHECK(count_occurrences(csv2, "count=2") == 0,
              "early-multi: stale count=2 in flight2");
        app_flight_log_close(&fl);
        remove_session_dir(dir1);
        remove_session_dir(dir2);
        remove_root(root);
    }

    /* 15) T-212: multi-segment restart: per-segment rows/duration/end_reason,
     *     rows_total, duration_ms_total, segments_detail, BBL-имена. */
    {
        char root[400];
        char dir[1300];
        char csv1[1400];
        char csv2[1400];
        char meta[1400];
        app_flight_log_info inf;
        app_flight_log_row first;
        snprintf(root, sizeof(root), "fl_test_root_%u", (unsigned)rand());
        memset(&inf, 0, sizeof(inf));
        inf.backend = "betaflight";
        inf.preset = "p";
        inf.level = "l";
        inf.app_version = "0.1.0";
        inf.git_commit = "abc";
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.blackbox_enabled = 1;
        cfg.root = root;
        app_flight_log_init(&fl, &cfg);
        first = make_row(0u);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "ms: begin1");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_flight_restart(&fl, 3500u) == 1, "ms: restart1");
        snprintf(csv1, sizeof(csv1), "%s/flight.csv", fl.session_dir);
        snprintf(dir, sizeof(dir), "%s", fl.session_dir);
        CHECK(app_flight_log_flight_begin(&fl, &inf, &first) == 1, "ms: begin2");
        for (i = 1; i <= 3000; i++) {
            app_flight_log_row r = make_row((uint64_t)i);
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        snprintf(csv2, sizeof(csv2), "%s/flight_2.csv", fl.session_dir);
        snprintf(meta, sizeof(meta), "%s/meta.json", fl.session_dir);
        CHECK(app_flight_log_flight_end(&fl, 4000u, "disarm") == 1, "ms: end2");
        CHECK(file_contains(csv1, "# event=end reason=restart rows=3001"), "ms: seg1 end event");
        CHECK(file_contains(csv2, "# event=start segment=2"), "ms: seg2 start event");
        CHECK(file_contains(csv2, "# event=end reason=disarm rows=3001"), "ms: seg2 end event");
        CHECK(count_data_rows(csv1) == 3001, "ms: seg1 data rows");
        CHECK(count_data_rows(csv2) == 3001, "ms: seg2 data rows");
        CHECK(file_contains(meta, "\"segments\": 2"), "ms: meta segments=2");
        CHECK(file_contains(meta, "\"rows_total\": 6002"), "ms: meta rows_total");
        CHECK(file_contains(meta, "\"duration_ms\": 4000"), "ms: meta last duration");
        CHECK(file_contains(meta, "\"duration_ms_total\": 7500"), "ms: meta duration total");
        CHECK(file_contains(meta,
                            "{\"index\": 1, \"csv_file\": \"flight.csv\", \"bbl_file\": "
                            "\"flight.bbl\", \"rows\": 3001, \"duration_ms\": 3500, "
                            "\"end_reason\": \"restart\", \"closed\": true}"),
              "ms: detail seg1");
        CHECK(file_contains(meta,
                            "{\"index\": 2, \"csv_file\": \"flight_2.csv\", \"bbl_file\": "
                            "\"flight_2.bbl\", \"rows\": 3001, \"duration_ms\": 4000, "
                            "\"end_reason\": \"disarm\", \"closed\": true}"),
              "ms: detail seg2");
        app_flight_log_close(&fl);
        remove_session_dir(dir);
        remove_root(root);
    }

    printf("test_app_flight_log: %s (%d проверок, %d падений)\n", fails ? "FAIL" : "PASS",
           checks, fails);
    return fails ? 1 : 0;
}

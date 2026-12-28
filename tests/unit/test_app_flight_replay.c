/* test_app_flight_replay.c — T-200: unit-тест разбора BF-лога, timeline RC,
 * SHA-256, resolve путей preset/level и replay-маркировки CR-лога. */
#include "app_flight_log.h"
#include "app_flight_replay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define T_MKDIR(p) _mkdir(p)
#define T_RMDIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define T_MKDIR(p) mkdir(p, 0777)
#define T_RMDIR(p) rmdir(p)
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

static int write_text(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f)
        return 0;
    fputs(text, f);
    fclose(f);
    return 1;
}

static int file_contains(const char *path, const char *needle) {
    FILE *f = fopen(path, "rb");
    char buf[8192];
    char prev[1024];
    size_t plen = 0u;
    size_t nlen = strlen(needle);
    int found = 0;
    if (!f || nlen == 0u || nlen >= sizeof(prev)) {
        if (f)
            fclose(f);
        return 0;
    }
    while (!found) {
        size_t n = fread(buf, 1u, sizeof(buf) - 1u, f);
        if (n == 0u)
            break;
        buf[n] = '\0';
        if (plen) {
            char tmp[1024 + 8192];
            memcpy(tmp, prev, plen);
            memcpy(tmp + plen, buf, n + 1u);
            if (strstr(tmp, needle) != NULL)
                found = 1;
        } else if (strstr(buf, needle) != NULL) {
            found = 1;
        }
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

static void remove_file(const char *path) { remove(path); }

static const char *BF_CSV =
    "# format_version=1\n"
    "# kind=flight_log_csv\n"
    "# backend=betaflight\n"
    "# preset=C:/Users/test/FuckPV/output/build/win/betaflight/presets/drone_5_racing.json\n"
    "# level=C:/Users/test/FuckPV/output/build/win/betaflight/levels/bando/bando.mtlvl\n"
    "# seed=0x000000000000002a\n"
    "# sample_rate_hz=1000\n"
    "# tick_rate_hz=8000\n"
    "# columns=t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,roll,pitch,yaw,armed,status,"
    "m0,m1,m2,m3,dshot0,dshot1,dshot2,dshot3,vbat,ibat,cell_v_min,soc\n"
    "# event=start segment=1\n"
    "t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,roll,pitch,yaw,armed,status,"
    "m0,m1,m2,m3,dshot0,dshot1,dshot2,dshot3,vbat,ibat,cell_v_min,soc\n"
    "0,2026-01-01T00:00:00.000Z,0,1500,1500,1000,1500,0.1,0.2,0.3,1,0x15,"
    "0.1,0.1,0.1,0.1,100,100,100,100,25.00,1.0,4.1,1.0\n"
    "1,2026-01-01T00:00:00.001Z,1,1501,1499,1100,1500,0.2,0.3,0.4,1,0x15,"
    "0.2,0.2,0.2,0.2,200,200,200,200,24.90,2.0,4.0,0.99\n"
    "2,2026-01-01T00:00:00.002Z,2,1600,1400,1200,1500,0.3,0.4,0.5,1,0x15,"
    "0.3,0.3,0.3,0.3,300,300,300,300,24.80,3.0,3.9,0.98\n"
    "3,2026-01-01T00:00:00.003Z,3,1700,1300,1300,1400,0.4,0.5,0.6,1,0x15,"
    "0.4,0.4,0.4,0.4,400,400,400,400,24.70,4.0,3.8,0.97\n"
    "# event=pause\n"
    "# event=end reason=exit_flight rows=4\n";

static const char *BF_META =
    "{\n"
    "  \"format_version\": 1,\n"
    "  \"kind\": \"flight_log_csv\",\n"
    "  \"autotest\": false,\n"
    "  \"session_local\": \"20260101-000000\",\n"
    "  \"sample_rate_hz\": 1000,\n"
    "  \"duration_ms\": 3,\n"
    "  \"end_reason\": \"exit_flight\",\n"
    "  \"backend\": \"betaflight\",\n"
    "  \"preset\": \"C:/Users/test/FuckPV/output/build/win/betaflight/presets/drone_5_racing.json\",\n"
    "  \"level\": \"C:/Users/test/FuckPV/output/build/win/betaflight/levels/bando/bando.mtlvl\",\n"
    "  \"seed\": \"0x000000000000002a\",\n"
    "  \"git_commit\": \"abcdef123456\",\n"
    "  \"rows_total\": 4,\n"
    "  \"closed\": true\n"
    "}\n";

int main(void) {
    char root[256];
    char sess[320];
    char csv[400];
    char meta_path[400];
    char sha[65];
    char out[512];
    app_flight_replay rp;
    char err[256];

    srand(12345);
    snprintf(root, sizeof(root), "replay_test_%u", (unsigned)rand());
    T_MKDIR(root);

    /* 1) SHA-256 известный вектор. */
    CHECK(app_flight_replay_sha256_buf("abc", 3u, sha) == 0, "sha256 buf");
    CHECK(strcmp(sha, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0,
          "sha256 abc vector");

    /* T-208: контракт статуса BF<->CR (ARMED|GYRO_OVERFLOW, overflow — бит 0x80). */
    {
        CHECK(app_flight_replay_status_normalize(0x00000015u) == 0x01u,
              "status normalize BF base 0x15 -> ARMED");
        CHECK(app_flight_replay_status_normalize(0x00000001u) == 0x01u,
              "status normalize CR base 0x01 -> ARMED");
        CHECK(app_flight_replay_status_normalize(0x00000095u) == 0x81u,
              "status normalize BF overflow 0x95 -> 0x81");
        CHECK(app_flight_replay_status_normalize(0x00000081u) == 0x81u,
              "status normalize CR overflow 0x81 -> 0x81");
        CHECK(app_flight_replay_status_normalize(0x00000010u) == 0x00u,
              "status normalize MSP-only -> 0");
        CHECK(app_flight_replay_status_normalize(0x00000000u) == 0x00u,
              "status normalize 0x00 -> 0");
        CHECK(app_flight_replay_status_normalize(0x00000090u) == 0x80u,
              "status normalize new BF disarmed overflow 0x90 -> 0x80");
        CHECK(app_flight_replay_status_normalize(0x00000080u) == 0x80u,
              "status normalize new CR disarmed overflow 0x80 -> 0x80");
        CHECK(app_flight_replay_status_has_overflow(0x95u) == 1,
              "status overflow bit 0x80 in BF 0x95");
        CHECK(app_flight_replay_status_has_overflow(0x81u) == 1,
              "status overflow bit 0x80 in CR 0x81");
        CHECK(app_flight_replay_status_has_overflow(0x90u) == 1,
              "status overflow bit 0x80 in new BF 0x90");
        CHECK(app_flight_replay_status_has_overflow(0x80u) == 1,
              "status overflow bit 0x80 in new CR 0x80");
        CHECK(app_flight_replay_status_has_overflow(0x15u) == 0,
              "status no overflow in BF 0x15");
        CHECK(app_flight_replay_status_has_overflow(0x01u) == 0,
              "status no overflow in CR 0x01");
        CHECK(app_flight_replay_status_has_overflow(0x10u) == 0,
              "status no overflow in new BF 0x10");
        CHECK(app_flight_replay_status_has_overflow(0x00u) == 0,
              "status no overflow in 0x00");
        CHECK(app_flight_replay_status_equivalent(0x95u, 0x81u) == 1,
              "BF 0x95 equivalent to CR 0x81");
        CHECK(app_flight_replay_status_equivalent(0x15u, 0x01u) == 1,
              "BF base 0x15 equivalent to CR base 0x01");
        CHECK(app_flight_replay_status_equivalent(0x90u, 0x80u) == 1,
              "new BF 0x90 equivalent to CR 0x80");
        CHECK(app_flight_replay_status_equivalent(0x10u, 0x00u) == 1,
              "new BF disarmed 0x10 equivalent to CR 0x00");
        CHECK(app_flight_replay_status_equivalent(0x95u, 0x15u) == 0,
              "BF overflow 0x95 NOT equivalent to BF base 0x15 (no masking)");
        CHECK(app_flight_replay_status_equivalent(0x81u, 0x01u) == 0,
              "CR overflow 0x81 NOT equivalent to CR base 0x01 (no masking)");
        CHECK(app_flight_replay_status_equivalent(0x90u, 0x10u) == 0,
              "new BF overflow 0x90 NOT equivalent to disarmed 0x10 (no masking)");
        CHECK(app_flight_replay_status_equivalent(0x04u, 0x10u) == 1,
              "capability bits ignored in parity equivalence");
    }

    /* 2) Подготовка синтетической BF-сессии. */
    snprintf(sess, sizeof(sess), "%s/session_a", root);
    T_MKDIR(sess);
    snprintf(csv, sizeof(csv), "%s/flight.csv", sess);
    snprintf(meta_path, sizeof(meta_path), "%s/meta.json", sess);
    CHECK(write_text(csv, BF_CSV), "write synthetic csv");
    CHECK(write_text(meta_path, BF_META), "write synthetic meta");
    CHECK(app_flight_replay_sha256_file(csv, sha) == 0, "sha256 file");
    {
        char csv_sha_before[65];
        char meta_sha_before[65];
        snprintf(csv_sha_before, sizeof(csv_sha_before), "%s", sha);
        CHECK(app_flight_replay_sha256_file(meta_path, meta_sha_before) == 0, "sha meta file");

        /* 3) Загрузка каталога сессии. */
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, sess, err, sizeof(err)) == 0, "load session dir");
        CHECK(strcmp(rp.session_local, "20260101-000000") == 0, "session_local");
        CHECK(strcmp(rp.backend, "betaflight") == 0, "backend");
        CHECK(rp.seed == 0x2au, "seed");
        CHECK(rp.duration_ms == 3u, "duration_ms");
        CHECK(rp.last_ms == 3u, "last_ms");
        CHECK(rp.rows == 4u, "rows");
        CHECK(rp.sample_rate_hz == 1000, "sample_rate_hz");
        CHECK(strcmp(rp.source_end_reason, "exit_flight") == 0, "end_reason");
        CHECK(rp.has_pause == 1, "pause event parsed");
        CHECK(rp.source_autotest == 0, "source autotest false");
        CHECK(strcmp(rp.source_sha256, csv_sha_before) == 0, "source sha256");
        CHECK(strcmp(rp.source_meta_sha256, meta_sha_before) == 0, "source meta sha256");
        CHECK(strcmp(rp.source_git_commit, "abcdef123456") == 0, "source git commit");
        CHECK(strstr(rp.source_preset, "drone_5_racing.json") != NULL, "source preset");
        CHECK(strstr(rp.source_level, "bando.mtlvl") != NULL, "source level");
        /* T-207: начальное состояние АКБ — из первой строки CSV. */
        CHECK(rp.has_initial_soc == 1 && rp.initial_soc > 0.999f &&
                  rp.initial_soc < 1.001f,
              "initial soc from first row");
        CHECK(rp.has_initial_vbat == 1 && rp.initial_vbat_v > 24.99f &&
                  rp.initial_vbat_v < 25.01f,
              "initial vbat from first row");
        CHECK(rp.has_initial_ibat == 1 && rp.initial_ibat_a > 0.99f &&
                  rp.initial_ibat_a < 1.01f,
              "initial ibat from first row");
        CHECK(rp.has_initial_cell_v_min == 1 && rp.initial_cell_v_min_v > 4.09f &&
                  rp.initial_cell_v_min_v < 4.11f,
              "initial cell_v_min from first row");

        /* 4) Таймлайн RC: точные/промежуточные/после последней. */
        {
            const app_flight_replay_sample *s;
            s = app_flight_replay_at(&rp, 0u);
            CHECK(s != NULL && s->rc_a == 1500 && s->rc_e == 1500 && s->rc_t == 1000 &&
                      s->rc_r == 1500 && s->armed == 1,
                  "sample t=0");
            s = app_flight_replay_at(&rp, 1u);
            CHECK(s != NULL && s->rc_a == 1501 && s->rc_e == 1499 && s->rc_t == 1100,
                  "sample t=1");
            s = app_flight_replay_at(&rp, 2u);
            CHECK(s != NULL && s->rc_a == 1600 && s->rc_e == 1400 && s->rc_t == 1200,
                  "sample t=2");
            s = app_flight_replay_at(&rp, 3u);
            CHECK(s != NULL && s->rc_a == 1700 && s->rc_e == 1300 && s->rc_t == 1300 &&
                      s->rc_r == 1400,
                  "sample t=3");
            s = app_flight_replay_at(&rp, 99u);
            CHECK(s != NULL && s->rc_a == 1700, "sample after last clamps to last");
        }

        /* 5) Сопоставление путей ресурсов BF -> CR. */
        CHECK(app_flight_replay_resolve_asset(rp.source_preset, "presets", out, sizeof(out)) == 1 &&
                  strcmp(out, "presets/drone_5_racing.json") == 0,
              "resolve BF preset path");
        CHECK(app_flight_replay_resolve_asset(rp.source_level, "levels", out, sizeof(out)) == 1 &&
                  strcmp(out, "levels/bando/bando.mtlvl") == 0,
              "resolve BF level path");
        CHECK(app_flight_replay_resolve_asset("presets/drone_5_freestyle.json", "presets", out,
                                              sizeof(out)) == 1 &&
                  strcmp(out, "presets/drone_5_freestyle.json") == 0,
              "resolve relative preset");
        CHECK(app_flight_replay_resolve_asset("C:/foo/bar/custom.json", "presets", out,
                                              sizeof(out)) == 1 &&
                  strcmp(out, "presets/custom.json") == 0,
              "resolve fallback basename");

        /* 6) Источник не изменён; повторная загрузка детерминирована. */
        CHECK(app_flight_replay_sha256_file(csv, out) == 0 && strcmp(out, csv_sha_before) == 0,
              "source csv unchanged after load");
        CHECK(app_flight_replay_sha256_file(meta_path, out) == 0 &&
                  strcmp(out, meta_sha_before) == 0,
              "source meta unchanged after load");
        app_flight_replay_free(&rp);

        memset(&rp, 0, sizeof(rp));
        CHECK(app_flight_replay_load(&rp, csv, err, sizeof(err)) == 0,
              "load direct flight.csv path");
        CHECK(rp.rows == 4u && strcmp(rp.source_sha256, csv_sha_before) == 0,
              "repeat load same rows/hash");
        CHECK(app_flight_replay_at(&rp, 1u) != NULL &&
                  app_flight_replay_at(&rp, 1u)->rc_a == 1501,
              "repeat load timeline");
    }

    /* 6b) T-207: начальное состояние АКБ берётся из первой строки, а не meta
     * (meta.json содержит последние значения сессии). */
    {
        char low_dir[320];
        char low_csv[400];
        char low_meta[400];
        const char *LOW_CSV =
            "# format_version=1\n"
            "# backend=betaflight\n"
            "# columns=t_ms,rc_a,rc_e,rc_t,rc_r,armed,vbat,ibat,cell_v_min,soc\n"
            "t_ms,rc_a,rc_e,rc_t,rc_r,armed,vbat,ibat,cell_v_min,soc\n"
            "0,1500,1500,1000,1500,1,19.68,0.30,3.279,0.050\n"
            "1,1500,1500,1000,1500,1,19.60,5.00,3.260,0.049\n"
            "# event=end reason=disarm rows=2\n";
        const char *LOW_META =
            "{\n"
            "  \"session_local\": \"20261227-063101\",\n"
            "  \"backend\": \"betaflight\",\n"
            "  \"preset\": \"C:/bf/presets/drone_7_racing.json\",\n"
            "  \"level\": \"C:/bf/levels/bando/bando.mtlvl\",\n"
            "  \"duration_ms\": 1,\n"
            "  \"end_reason\": \"disarm\",\n"
            "  \"vbat\": 19.24,\n"
            "  \"ibat\": 0.00,\n"
            "  \"cell_v_min\": 2.772,\n"
            "  \"soc\": 0.039\n"
            "}\n";
        snprintf(low_dir, sizeof(low_dir), "%s/session_low", root);
        T_MKDIR(low_dir);
        snprintf(low_csv, sizeof(low_csv), "%s/flight.csv", low_dir);
        snprintf(low_meta, sizeof(low_meta), "%s/meta.json", low_dir);
        CHECK(write_text(low_csv, LOW_CSV), "write low-soc csv");
        CHECK(write_text(low_meta, LOW_META), "write low-soc meta");
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, low_dir, err, sizeof(err)) == 0,
              "load low-soc session");
        CHECK(rp.has_initial_soc == 1 && rp.initial_soc > 0.049f && rp.initial_soc < 0.051f,
              "low initial soc=0.050 (not meta 0.039)");
        CHECK(rp.has_initial_vbat == 1 && rp.initial_vbat_v > 19.67f &&
                  rp.initial_vbat_v < 19.69f,
              "low initial vbat=19.68");
        CHECK(rp.has_initial_ibat == 1 && rp.initial_ibat_a > 0.29f &&
                  rp.initial_ibat_a < 0.31f,
              "low initial ibat=0.30");
        CHECK(rp.has_initial_cell_v_min == 1 && rp.initial_cell_v_min_v > 3.27f &&
                  rp.initial_cell_v_min_v < 3.29f,
              "low initial cell_v_min=3.279");
        app_flight_replay_free(&rp);
        remove_file(low_csv);
        remove_file(low_meta);
        T_RMDIR(low_dir);
    }

    /* 6c) T-212: новый BF-лог с промежуточным armed=0 (crash/respawn/rearm),
     * статусами 0x00/0x80/0x01/... без legacy 0x15/0x95. */
    {
        char new_dir[320];
        char new_csv[400];
        const char *NEW_CSV =
            "# format_version=1\n"
            "# backend=betaflight\n"
            "# columns=t_ms,rc_a,rc_e,rc_t,rc_r,armed,status\n"
            "# event=start segment=1\n"
            "t_ms,rc_a,rc_e,rc_t,rc_r,armed,status\n"
            "0,1500,1500,1000,1500,1,0x00000015\n"
            "1,1500,1500,1100,1500,1,0x00000015\n"
            "# event=crash count=1\n"
            "2,1500,1500,1100,1500,0,0x00000010\n"
            "3,1500,1500,1000,1500,0,0x00000090\n"
            "# event=respawn count=1\n"
            "# event=rearm\n"
            "4,1500,1500,1000,1500,0,0x00000010\n"
            "5,1500,1500,1000,1500,1,0x00000015\n"
            "# event=end reason=exit_flight rows=6\n";
        const app_flight_replay_sample *s;
        snprintf(new_dir, sizeof(new_dir), "%s/session_new_sem", root);
        T_MKDIR(new_dir);
        snprintf(new_csv, sizeof(new_csv), "%s/flight.csv", new_dir);
        CHECK(write_text(new_csv, NEW_CSV), "write new-semantics csv");
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, new_dir, err, sizeof(err)) == 0,
              "load new-semantics session");
        CHECK(rp.rows == 6u && rp.last_ms == 5u, "new-semantics rows/last_ms");
        CHECK(strcmp(rp.source_end_reason, "exit_flight") == 0,
              "new-semantics end reason");
        s = app_flight_replay_at(&rp, 0u);
        CHECK(s != NULL && s->armed == 1, "new-semantics t=0 armed");
        s = app_flight_replay_at(&rp, 2u);
        CHECK(s != NULL && s->armed == 0, "new-semantics crash armed=0");
        s = app_flight_replay_at(&rp, 3u);
        CHECK(s != NULL && s->armed == 0 && s->rc_t == 1000,
              "new-semantics respawn armed=0 low throttle");
        s = app_flight_replay_at(&rp, 4u);
        CHECK(s != NULL && s->armed == 0, "new-semantics rearm row still low");
        s = app_flight_replay_at(&rp, 5u);
        CHECK(s != NULL && s->armed == 1, "new-semantics rearm raises armed");
        app_flight_replay_free(&rp);
        remove_file(new_csv);
        T_RMDIR(new_dir);
    }

    /* 7) Ошибки парсинга/отсутствия файла. */
    {
        char bad_dir[320];
        char bad_csv[400];
        snprintf(bad_dir, sizeof(bad_dir), "%s/session_bad", root);
        T_MKDIR(bad_dir);
        snprintf(bad_csv, sizeof(bad_csv), "%s/flight.csv", bad_dir);
        CHECK(write_text(bad_csv, "# backend=betaflight\nt_ms,rc_a,rc_e,rc_r\n0,1500,1500,1500\n"),
              "write bad csv");
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, bad_dir, err, sizeof(err)) != 0,
              "bad csv missing rc_t rejected");
        CHECK(err[0] != '\0', "bad csv error text");
        app_flight_replay_free(&rp);
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, "nonexistent_t200_replay_path", err, sizeof(err)) != 0,
              "missing source rejected");
        CHECK(err[0] != '\0', "missing source error text");
        app_flight_replay_free(&rp);
        remove_file(bad_csv);
        T_RMDIR(bad_dir);
    }

    /* 7b) T-207: CSV без колонок АКБ загружается, флаги начального состояния 0. */
    {
        char nvb_dir[320];
        char nvb_csv[400];
        const char *NOBAT_CSV =
            "# backend=betaflight\n"
            "t_ms,rc_a,rc_e,rc_t,rc_r,armed\n"
            "0,1500,1500,1000,1500,1\n"
            "1,1500,1500,1100,1500,1\n"
            "# event=end reason=disarm rows=2\n";
        snprintf(nvb_dir, sizeof(nvb_dir), "%s/session_nobat", root);
        T_MKDIR(nvb_dir);
        snprintf(nvb_csv, sizeof(nvb_csv), "%s/flight.csv", nvb_dir);
        CHECK(write_text(nvb_csv, NOBAT_CSV), "write nobat csv");
        memset(&rp, 0, sizeof(rp));
        err[0] = '\0';
        CHECK(app_flight_replay_load(&rp, nvb_dir, err, sizeof(err)) == 0,
              "load csv without battery columns");
        CHECK(rp.has_initial_soc == 0 && rp.has_initial_vbat == 0 &&
                  rp.has_initial_ibat == 0 && rp.has_initial_cell_v_min == 0,
              "no battery columns -> initial flags 0");
        CHECK(rp.rows == 2u, "nobat rows");
        app_flight_replay_free(&rp);
        remove_file(nvb_csv);
        T_RMDIR(nvb_dir);
    }

    /* 8) Маркировка replay в app_flight_log (CSV + meta.json). */
    {
        char lroot[256];
        char ldir[1300];
        char lcsv[1400];
        char lmeta[1400];
        app_flight_log fl;
        app_flight_log_cfg cfg;
        app_flight_log_info info;
        app_flight_log_row row;
        int i;
        snprintf(lroot, sizeof(lroot), "replay_log_%u", (unsigned)rand());
        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = lroot;
        cfg.autotest = 0;
        app_flight_log_init(&fl, &cfg);
        CHECK(app_flight_log_session_begin(&fl, NULL) == 1, "log session begin");
        snprintf(ldir, sizeof(ldir), "%s", fl.session_dir);
        snprintf(lcsv, sizeof(lcsv), "%s/flight.csv", ldir);
        snprintf(lmeta, sizeof(lmeta), "%s/meta.json", ldir);
        app_flight_log_close(&fl);
        {
            /* Пересоздаём сессию с info/replay — удаляем только что созданный пустой каталог. */
            remove_file(lmeta);
            T_RMDIR(ldir);
            char cdir[400];
            snprintf(cdir, sizeof(cdir), "%s", lroot);
            T_RMDIR(cdir);
        }

        memset(&info, 0, sizeof(info));
        info.backend = "cleanroom";
        info.preset = "presets/drone_5_racing.json";
        info.level = "levels/bando/bando.mtlvl";
        info.seed = 0x2au;
        info.app_version = "0.1.0";
        info.git_commit = "cleanroomcommit";
        info.replay = 1;
        info.replay_of = "betaflight/logs/20260101-000000";
        info.replay_session = "20260101-000000";
        info.replay_backend = "betaflight";
        info.replay_source_commit = "abcdef123456";
        info.replay_source_sha256 = "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef";
        info.replay_source_meta_sha256 = "fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210";
        info.replay_source_preset = "C:/bf/presets/drone_5_racing.json";
        info.replay_source_level = "C:/bf/levels/bando/bando.mtlvl";
        info.replay_end_reason = "exit_flight";
        info.replay_duration_ms = 3000u;
        info.replay_source_autotest = 0;

        app_flight_log_cfg_init(&cfg);
        cfg.enabled = 1;
        cfg.csv_enabled = 1;
        cfg.root = lroot;
        cfg.autotest = 0;
        app_flight_log_init(&fl, &cfg);
        memset(&row, 0, sizeof(row));
        row.rc_a = 1500;
        row.rc_e = 1500;
        row.rc_t = 1000;
        row.rc_r = 1500;
        row.armed = 1;
        row.vbat = 25.0f;
        row.cell_v_min = 4.1f;
        row.soc = 1.0f;
        CHECK(app_flight_log_flight_begin(&fl, &info, &row) == 1, "replay flight begin");
        for (i = 1; i <= 3005; i++) {
            app_flight_log_row r = row;
            r.t_ms = (uint64_t)i;
            (void)app_flight_log_flight_sample(&fl, &r);
        }
        CHECK(app_flight_log_flight_end(&fl, 3005u, "exit_flight") == 1, "replay flight end");
        snprintf(ldir, sizeof(ldir), "%s", fl.session_dir);
        snprintf(lcsv, sizeof(lcsv), "%s/flight.csv", ldir);
        snprintf(lmeta, sizeof(lmeta), "%s/meta.json", ldir);
        app_flight_log_close(&fl);

        CHECK(file_contains(lcsv, "# replay=true"), "CSV replay=true");
        CHECK(file_contains(lcsv, "# replay_of=betaflight/logs/20260101-000000"), "CSV replay_of");
        CHECK(file_contains(lcsv, "# replay_session=20260101-000000"), "CSV replay_session");
        CHECK(file_contains(lcsv, "# replay_backend=betaflight"), "CSV replay_backend");
        CHECK(file_contains(lcsv, "# replay_source_git_commit=abcdef123456"),
              "CSV replay_source_commit");
        CHECK(file_contains(lcsv,
                            "# replay_source_sha256=0123456789abcdef0123456789abcdef"
                            "0123456789abcdef0123456789abcdef"),
              "CSV replay_source_sha256");
        CHECK(file_contains(lcsv, "# replay_end_reason=exit_flight"), "CSV replay_end_reason");
        CHECK(file_contains(lcsv, "# replay_source_autotest=0"), "CSV replay_source_autotest");
        CHECK(!file_contains(lcsv, "# autotest=1"), "CSV not autotest");
        CHECK(file_contains(lmeta, "\"replay\": true"), "meta replay true");
        CHECK(file_contains(lmeta, "\"autotest\": false"), "meta autotest false");
        CHECK(file_contains(lmeta, "\"replay_of\": \"betaflight/logs/20260101-000000\""),
              "meta replay_of");
        CHECK(file_contains(lmeta, "\"replay_session\": \"20260101-000000\""),
              "meta replay_session");
        CHECK(file_contains(lmeta, "\"replay_backend\": \"betaflight\""), "meta replay_backend");
        CHECK(file_contains(lmeta, "\"replay_source_git_commit\": \"abcdef123456\""),
              "meta replay_source_commit");
        CHECK(file_contains(lmeta,
                            "\"replay_source_sha256\": \"0123456789abcdef0123456789abcdef"
                            "0123456789abcdef0123456789abcdef\""),
              "meta replay_source_sha256");
        CHECK(file_contains(lmeta, "\"replay_duration_ms\": 3000"), "meta replay_duration_ms");
        CHECK(file_contains(lmeta, "\"replay_end_reason\": \"exit_flight\""),
              "meta replay_end_reason");
        CHECK(file_contains(lmeta, "\"replay_source_autotest\": false"),
              "meta replay_source_autotest");
        CHECK(file_contains(lmeta, "\"closed\": true"), "meta closed");
        CHECK(file_contains(lmeta, "\"end_reason\": \"exit_flight\""), "meta end_reason");

        remove_file(lcsv);
        remove_file(lmeta);
        T_RMDIR(ldir);
        T_RMDIR(lroot);
    }

    remove_file(csv);
    remove_file(meta_path);
    T_RMDIR(sess);
    T_RMDIR(root);

    printf("test_app_flight_replay: %s (%d проверок, %d падений)\n", fails ? "FAIL" : "PASS",
           checks, fails);
    return fails ? 1 : 0;
}

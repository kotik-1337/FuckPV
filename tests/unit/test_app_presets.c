/* test_app_presets.c — T-206: динамическое обнаружение пресетов и их метаданных. */
#include "app_presets.h"
#include "app_paths.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define MK_DIR(p) _mkdir(p)
#define RM_DIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define MK_DIR(p) mkdir(p, 0777)
#define RM_DIR(p) rmdir(p)
#endif

static int g_checks;
static int g_fail;

static void chk(int cond, const char *msg) {
    g_checks++;
    if (!cond) {
        g_fail++;
        fprintf(stderr, "FAIL: %s\n", msg);
    }
}

static void write_file(const char *path, const char *text) {
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    fputs(text, f);
    fclose(f);
}

static const char *k_preset_5 =
    "{\"format_version\":2,\"kind\":\"pt_drone\",\"name\":\"5 Test\",\"class\":\"5in_freestyle_6s\","
    "\"video_link\":{\"tx_power_dbm\":27.0},"
    "\"body\":{\"dry_mass_kg\":0.385,\"battery_mass_kg\":0.215},"
    "\"powertrain\":{\"motor_count\":4,\"battery\":{\"chemistry\":\"lipo\",\"cells_series\":6,"
    "\"cap_ah_cell\":1.3},\"motor\":[{\"kv\":1750.0}],"
    "\"prop\":[{\"diameter_m\":0.12954,\"pitch_m\":0.11684,\"blades\":3}]}}\n";

static const char *k_preset_3 =
    "{\"format_version\":2,\"kind\":\"pt_drone\",\"name\":\"3 Test\",\"class\":\"3in_cinewhoop_4s\","
    "\"video_link\":{\"tx_power_dbm\":23.0},"
    "\"body\":{\"dry_mass_kg\":0.180,\"battery_mass_kg\":0.095},"
    "\"powertrain\":{\"motor_count\":4,\"battery\":{\"chemistry\":\"lipo\",\"cells_series\":4,"
    "\"cap_ah_cell\":0.85},\"motor\":[{\"kv\":4600.0}],"
    "\"prop\":[{\"diameter_m\":0.0762,\"pitch_m\":0.0635,\"blades\":3}]}}\n";

static const char *k_preset_7 =
    "{\"format_version\":2,\"kind\":\"pt_drone\",\"name\":\"7 Test\",\"class\":\"7in_longrange_6s_liion\","
    "\"video_link\":{\"tx_power_dbm\":30.0},"
    "\"body\":{\"dry_mass_kg\":0.520,\"battery_mass_kg\":0.420},"
    "\"powertrain\":{\"motor_count\":4,\"battery\":{\"chemistry\":\"liion\",\"cells_series\":6,"
    "\"cap_ah_cell\":4.5},\"motor\":[{\"kv\":1300.0}],"
    "\"prop\":[{\"diameter_m\":0.1778,\"pitch_m\":0.1016,\"blades\":3}]}}\n";

static const char *k_preset_75 =
    "{\"format_version\":2,\"kind\":\"pt_drone\",\"name\":\"75 Test\",\"class\":\"tinywhoop_75_1s_lihv\","
    "\"video_link\":{\"tx_power_dbm\":14.0},"
    "\"body\":{\"dry_mass_kg\":0.025,\"battery_mass_kg\":0.014},"
    "\"powertrain\":{\"motor_count\":4,\"battery\":{\"chemistry\":\"lihv\",\"cells_series\":1,"
    "\"cap_ah_cell\":0.55},\"motor\":[{\"kv\":25000.0}],"
    "\"prop\":[{\"diameter_m\":0.040,\"pitch_m\":0.0356,\"blades\":3}]}}\n";

int main(void) {
    char root[1024];
    char presets[1100];
    char p[1200];
    app_presets_list list;
    char warn[512];
    int n;
    int idx;

    snprintf(root, sizeof(root), "app_presets_test_tmp");
    MK_DIR(root);
    snprintf(presets, sizeof(presets), "%s/presets", root);
    MK_DIR(presets);

    /* Канонические 3/5/7 + дополнительный racing/tinywhoop + не-drone + битый. */
    snprintf(p, sizeof(p), "%s/drone_7_longrange.json", presets);
    write_file(p, k_preset_7);
    snprintf(p, sizeof(p), "%s/drone_5_racing.json", presets);
    write_file(p, k_preset_5);
    snprintf(p, sizeof(p), "%s/drone_5_freestyle.json", presets);
    write_file(p, k_preset_5);
    snprintf(p, sizeof(p), "%s/drone_3_cinewhoop.json", presets);
    write_file(p, k_preset_3);
    snprintf(p, sizeof(p), "%s/drone_tinywhoop_75.json", presets);
    write_file(p, k_preset_75);
    snprintf(p, sizeof(p), "%s/input_profile_elrs.json", presets);
    write_file(p, "{\"format_version\":2,\"kind\":\"input_profile\"}\n");
    snprintf(p, sizeof(p), "%s/drone_bad.json", presets);
    write_file(p, "{not json\n");

    memset(&list, 0, sizeof(list));
    n = app_presets_scan(presets, &list, warn, sizeof(warn));
    chk(n == 5, "scan count == 5 (3 canonical + racing + tinywhoop)");
    chk(list.skipped == 1, "bad preset skipped");
    chk(list.count >= 3 && strcmp(list.items[0].id, "drone_3_cinewhoop") == 0,
        "canonical 3in first");
    if (list.count >= 5) {
        chk(strcmp(list.items[1].id, "drone_5_freestyle") == 0, "canonical 5in second");
        chk(strcmp(list.items[2].id, "drone_7_longrange") == 0, "canonical 7in third");
        chk(strcmp(list.items[3].id, "drone_5_racing") == 0, "extra racing fourth");
        chk(strcmp(list.items[4].id, "drone_tinywhoop_75") == 0, "extra tinywhoop fifth");
        chk(list.items[4].auw_g == 39u && list.items[4].tx_power_dbm == 14u,
            "tinywhoop AUW 39 g / VTX 14 dBm parsed");
        chk(strstr(list.items[4].meta_ru, "39") != NULL &&
                strstr(list.items[4].meta_ru, "14") != NULL,
            "tinywhoop meta_ru AUW/VTX");
        chk(list.items[0].auw_g == 275u && list.items[0].tx_power_dbm == 23u,
            "3in AUW/VTX parsed");
        chk(list.items[1].auw_g == 600u && list.items[1].tx_power_dbm == 27u,
            "5in AUW/VTX parsed");
        chk(list.items[2].auw_g == 940u && list.items[2].tx_power_dbm == 30u,
            "7in AUW/VTX parsed");
        chk(strstr(list.items[2].subtitle, "6S 4500mAh liion") != NULL,
            "7in subtitle parsed from powertrain");
        chk(strstr(list.items[0].meta_en, "275 g") != NULL &&
                strstr(list.items[0].meta_en, "23 dBm") != NULL,
            "3in meta_en");
        chk(strstr(list.items[0].meta_ru, "275") != NULL &&
                strstr(list.items[0].meta_ru, "23") != NULL,
            "3in meta_ru");
    }
    idx = app_presets_find_id(&list, "drone_7_longrange");
    chk(idx == 2, "find_id 7in == 2");
    idx = app_presets_find_id(&list, "drone_missing");
    chk(idx < 0, "find_id missing == -1");
    idx = app_presets_find_path(&list, list.items[1].path);
    chk(idx == 1, "find_path full");
    idx = app_presets_find_path(&list, "presets/drone_5_freestyle.json");
    chk(idx == 1, "find_path relative tail");

    /* отсутствие каталога -> 0 и warning, без падения */
    memset(&list, 0, sizeof(list));
    n = app_presets_scan("app_presets_test_tmp/no_such_dir", &list, warn, sizeof(warn));
    chk(n == 0 && list.count == 0, "missing dir -> 0");
    chk(strstr(warn, "not found") != NULL, "missing dir warning");

    /* cleanup */
    snprintf(p, sizeof(p), "%s/drone_7_longrange.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/drone_5_racing.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/drone_5_freestyle.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/drone_3_cinewhoop.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/drone_tinywhoop_75.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/input_profile_elrs.json", presets);
    remove(p);
    snprintf(p, sizeof(p), "%s/drone_bad.json", presets);
    remove(p);
    RM_DIR(presets);
    RM_DIR(root);

    printf("test_app_presets: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}

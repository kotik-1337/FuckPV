/* test_app_levels.c — T-174: динамическое обнаружение уровней и метаданных. */
#include "app_levels.h"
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

int main(void) {
    char root[1024];
    char levels[1100];
    char p[1200];
    char p2[1400];
    app_levels_list list;
    char warn[512];
    int n;
    int idx;

    snprintf(root, sizeof(root), "app_levels_test_tmp");
    MK_DIR(root);
    snprintf(levels, sizeof(levels), "%s/levels", root);
    MK_DIR(levels);

    /* alpha: level.json + alpha.mtlvl */
    snprintf(p, sizeof(p), "%s/alpha", levels);
    MK_DIR(p);
    snprintf(p2, sizeof(p2), "%s/level.json", p);
    write_file(p2,
               "{\"format_version\":\"1.1\",\"meta\":{\"id\":\"alpha\",\"name\":\"Alpha Zone\","
               "\"name_ru\":\"Альфа\",\"name_en\":\"Alpha EN\","
               "\"description\":\"Test description A\","
               "\"description_ru\":\"Описание А\",\"description_en\":\"Desc A EN\","
               "\"mode\":\"freestyle\",\"difficulty\":1,\"tags\":[\"test\"]}}\n");
    snprintf(p2, sizeof(p2), "%s/alpha.mtlvl", p);
    write_file(p2, "dummy");

    /* beta: только level.yaml (fallback) + sidecar level.i18n.json + beta.mtlvl */
    snprintf(p, sizeof(p), "%s/beta", levels);
    MK_DIR(p);
    snprintf(p2, sizeof(p2), "%s/level.yaml", p);
    write_file(p2,
               "format_version: '1.1'\nmeta:\n  id: beta\n  name: 'Beta Yard'\n"
               "  description: 'Beta description'\n  mode: freestyle\n  difficulty: 3\n");
    snprintf(p2, sizeof(p2), "%s/level.i18n.json", p);
    write_file(p2,
               "{\"format_version\":\"1.0\",\"name_ru\":\"Бета\",\"name_en\":\"Beta EN\","
               "\"description_ru\":\"Описание Беты\",\"description_en\":\"Beta EN desc\"}\n");
    snprintf(p2, sizeof(p2), "%s/beta.mtlvl", p);
    write_file(p2, "dummy");

    /* broken: нет .mtlvl -> пропуск без падения */
    snprintf(p, sizeof(p), "%s/broken", levels);
    MK_DIR(p);
    snprintf(p2, sizeof(p2), "%s/level.json", p);
    write_file(p2, "{\"meta\":{\"id\":\"broken\",\"name\":\"Broken\"}}\n");

    /* corrupt: битый JSON + файл уровня -> fallback id/name = папка */
    snprintf(p, sizeof(p), "%s/corrupt", levels);
    MK_DIR(p);
    snprintf(p2, sizeof(p2), "%s/level.json", p);
    write_file(p2, "{not json");
    snprintf(p2, sizeof(p2), "%s/corrupt.mtlvl", p);
    write_file(p2, "dummy");

    n = app_levels_scan(levels, &list, warn, sizeof(warn));
    chk(n == 3, "scan count == 3 (alpha, corrupt, beta sorted by difficulty)");
    chk(list.skipped == 1, "broken level skipped");
    chk(list.count >= 2 && strcmp(list.items[0].id, "corrupt") == 0,
        "difficulty 0 level first deterministically");
    idx = app_levels_find_id(&list, "alpha");
    chk(idx >= 0, "find_id alpha");
    if (idx >= 0) {
        chk(strcmp(list.items[idx].name, "Alpha Zone") == 0, "alpha name from json");
        chk(strcmp(list.items[idx].description, "Test description A") == 0,
            "alpha description from json");
        chk(strcmp(list.items[idx].name_ru, "Альфа") == 0, "alpha name_ru from json");
        chk(strcmp(list.items[idx].name_en, "Alpha EN") == 0, "alpha name_en from json");
        chk(strcmp(list.items[idx].description_ru, "Описание А") == 0,
            "alpha description_ru from json");
        chk(strcmp(list.items[idx].description_en, "Desc A EN") == 0,
            "alpha description_en from json");
        chk(strcmp(app_levels_name_lang(&list.items[idx], 0), "Альфа") == 0 &&
                strcmp(app_levels_name_lang(&list.items[idx], 1), "Alpha EN") == 0,
            "alpha localized name helper");
        chk(strcmp(app_levels_desc_lang(&list.items[idx], 0), "Описание А") == 0 &&
                strcmp(app_levels_desc_lang(&list.items[idx], 1), "Desc A EN") == 0,
            "alpha localized desc helper");
        chk(list.items[idx].difficulty == 1, "alpha difficulty from json");
        chk(strcmp(list.items[idx].mode, "freestyle") == 0, "alpha mode from json");
        chk(app_levels_find_path(&list, list.items[idx].path) == idx, "find_path alpha");
    }
    idx = app_levels_find_id(&list, "beta");
    chk(idx >= 0, "find_id beta");
    if (idx >= 0) {
        chk(strcmp(list.items[idx].name, "Beta Yard") == 0, "beta name from yaml fallback");
        chk(strcmp(list.items[idx].description, "Beta description") == 0,
            "beta description from yaml fallback");
        chk(strcmp(list.items[idx].name_ru, "Бета") == 0, "beta name_ru from sidecar");
        chk(strcmp(list.items[idx].name_en, "Beta EN") == 0, "beta name_en from sidecar");
        chk(strcmp(list.items[idx].description_ru, "Описание Беты") == 0,
            "beta description_ru from sidecar");
        chk(strcmp(list.items[idx].description_en, "Beta EN desc") == 0,
            "beta description_en from sidecar");
        chk(list.items[idx].difficulty == 3, "beta difficulty from yaml fallback");
    }
    idx = app_levels_find_id(&list, "corrupt");
    if (idx >= 0) {
        chk(strcmp(app_levels_name_lang(&list.items[idx], 0), "corrupt") == 0 &&
                strcmp(app_levels_name_lang(&list.items[idx], 1), "corrupt") == 0,
            "corrupt fallback name for both langs");
    }
    chk(app_levels_find_id(&list, "missing") < 0, "missing id returns -1");
    chk(app_levels_find_id(&list, "broken") < 0, "broken level not listed");

    /* пути: join/resolve относительные, без абсолютных compile-time */
    {
        char out[256];
#ifdef _WIN32
        const char *abs_path = "C:/abs/x";
#else
        const char *abs_path = "/abs/x";
#endif
        chk(app_paths_is_abs("levels/x") == 0, "relative path not abs");
        chk(app_paths_join(out, sizeof(out), "base/dir", "levels/x") == 1 &&
                strcmp(out, "base/dir/levels/x") == 0,
            "join relative");
        chk(app_paths_is_abs(abs_path) == 1, "abs path detected");
        chk(app_paths_join(out, sizeof(out), "base", abs_path) == 1 &&
                strcmp(out, abs_path) == 0,
            "abs path kept");
#ifdef _WIN32
        chk(app_paths_is_abs("C:\\abs\\x") == 1, "win drive backslash abs detected");
        chk(app_paths_is_abs("levels\\x") == 0, "win relative path not abs");
#endif
    }

    /* cleanup */
    snprintf(p2, sizeof(p2), "%s/alpha/level.json", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/alpha/alpha.mtlvl", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/alpha", levels);
    RM_DIR(p2);
    snprintf(p2, sizeof(p2), "%s/beta/level.yaml", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/beta/level.i18n.json", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/beta/beta.mtlvl", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/beta", levels);
    RM_DIR(p2);
    snprintf(p2, sizeof(p2), "%s/broken/level.json", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/broken", levels);
    RM_DIR(p2);
    snprintf(p2, sizeof(p2), "%s/corrupt/level.json", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/corrupt/corrupt.mtlvl", levels);
    remove(p2);
    snprintf(p2, sizeof(p2), "%s/corrupt", levels);
    RM_DIR(p2);
    RM_DIR(levels);
    RM_DIR(root);

    printf("test_app_levels: %d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}

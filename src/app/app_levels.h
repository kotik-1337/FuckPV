/* app_levels.h — T-174: динамическое обнаружение уровней и их метаданных.
 * Список уровней не зашит в программу: сканируется каталог levels/ рядом с
 * mt_app, метаданные читаются из папки уровня (level.json / level.yaml). */
#ifndef APP_LEVELS_H
#define APP_LEVELS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_LEVELS_MAX 64

typedef struct {
    char id[64];
    char dirname[96];
    char name[160];
    char description[512];
    char name_ru[160];
    char name_en[160];
    char description_ru[512];
    char description_en[512];
    char mode[40];
    char tags[160];
    char path[1024]; /* полный путь к .mtlvl */
    int difficulty;
} app_level_info;

typedef struct {
    app_level_info items[APP_LEVELS_MAX];
    int count;
    int skipped;
} app_levels_list;

/* Сканирует levels_dir (подпапки уровней). Уровень с отсутствующим/битым
 * .mtlvl или без метаданных пропускается (skipped++), не роняя приложение.
 * Возвращает число найденных уровней (0 при ошибке/пустом каталоге). */
int app_levels_scan(const char *levels_dir, app_levels_list *out, char *warn, size_t warn_cap);

/* Индекс по id метаданных (-1 если нет). */
int app_levels_find_id(const app_levels_list *list, const char *id);

/* Индекс по пути к .mtlvl (сравнение по канонизированному пути и по id/имени
 * файла). Возвращает -1, если путь не соответствует найденному уровню. */
int app_levels_find_path(const app_levels_list *list, const char *path);

/* T-206: локализованное имя/описание с fallback на общее name/description. */
const char *app_levels_name_lang(const app_level_info *it, int lang_en);
const char *app_levels_desc_lang(const app_level_info *it, int lang_en);

#ifdef __cplusplus
}
#endif

#endif /* APP_LEVELS_H */

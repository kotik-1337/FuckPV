/* app_presets.h — T-206: динамическое обнаружение пресетов дрона в presets/.
 * Список пресетов не хранится в UI/коде: каталог presets/ сканируется на
 * drone_*.json (kind="pt_drone"), метаданные читаются из файла. Битые или
 * неполные файлы пропускаются (skipped++), не роняя приложение. */
#ifndef APP_PRESETS_H
#define APP_PRESETS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_PRESETS_MAX 32

typedef struct {
    char id[64];       /* stem имени файла: drone_5_freestyle */
    char filename[128]; /* basename: drone_5_freestyle.json */
    char name[160];    /* JSON "name" */
    char class_name[64];
    char subtitle[192]; /* мотор/АКБ/винт одной строкой (для карточки UI) */
    char meta_ru[160];  /* AUW/VTX по-русски */
    char meta_en[160];  /* AUW/VTX по-английски */
    char path[1024];
    uint16_t auw_g;
    uint16_t motor_kv;
    uint16_t cap_mah;
    uint8_t cells_series;
    uint8_t tx_power_dbm;
} app_preset_info;

typedef struct {
    app_preset_info items[APP_PRESETS_MAX];
    int count;
    int skipped;
} app_presets_list;

/* Сканирует presets_dir на drone_*.json. Валидные пресеты сортируются
 * детерминированно: сначала канонические 3"/5" freestyle/7" longrange
 * (стабильные id 0/1/2), затем остальные по имени файла. */
int app_presets_scan(const char *presets_dir, app_presets_list *out, char *warn,
                     size_t warn_cap);

/* Индекс по id (stem файла) / basename; -1 если нет. */
int app_presets_find_id(const app_presets_list *list, const char *id);

/* Индекс по пути к JSON (полный путь или хвост/имя файла); -1 если нет. */
int app_presets_find_path(const app_presets_list *list, const char *path);

#ifdef __cplusplus
}
#endif

#endif /* APP_PRESETS_H */

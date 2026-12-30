/* mt_web.h — T-229: приватный C ABI браузерной WASM-точки входа FuckPV.
 * Не входит в замороженный include/mt_api/ (T-231 расширяет эту точку входа).
 *
 * Контракт загрузки .mtlvl (web, FILESYSTEM=0):
 *   JS (fetch) -> ArrayBuffer -> HEAPU8 -> mt_web_level_submit(ptr, size)
 *   -> rr_level_load() -> rr_level_info_get().
 * Байты не удерживаются вызывающим после возврата: rr_level_load копирует образ.
 *
 * // thread: main (JS-поток)
 * // deterministic: yes (разбор/валидация без времени/рандома/среды)
 */
#ifndef MT_WEB_H
#define MT_WEB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MT_WEB_ABI_VERSION 2u /* T-231: runtime/render/input/storage ABI */
/* Лимит размера .mtlvl для fetch-загрузки (защита памяти браузера). */
#define MT_WEB_MAX_LEVEL_BYTES (64u * 1024u * 1024u)

/* Коды результата mt_web_level_submit (0 — успех; отрицательные — ошибки). */
enum {
    MT_WEB_OK = 0,
    MT_WEB_ERR_INVALID = -1,
    MT_WEB_ERR_TOO_LARGE = -2,
    MT_WEB_ERR_FORMAT = -3,
    MT_WEB_ERR_NOMEM = -4,
    MT_WEB_ERR_BUDGET = -5,
    MT_WEB_ERR_STATE = -6,
    MT_WEB_ERR_GL = -7,
    MT_WEB_ERR_CONFIG = -8,
    MT_WEB_ERR_STORAGE = -9
};

/* T-231: статус web-рантайма для HTML-оболочки (заполняется mt_web_get_status). */
typedef struct mt_web_status {
    uint32_t struct_size;
    int32_t  width, height;
    uint32_t frames;
    uint32_t triangles;
    uint32_t ticks;
    int32_t  input_source;   /* hid_backend активного источника */
    int32_t  osd_cells;
    int32_t  ui_cmds;
    int32_t  assets_loaded;
    uint32_t storage_loads, storage_saves;
    int32_t  flight_active;
    int32_t  level_ready;
    float    fps;
} mt_web_status;

typedef struct mt_web_info {
    uint32_t struct_size;
    uint32_t abi_version;
    uint32_t loaded;
    uint32_t level_id;
    uint32_t format_version;
    uint32_t build_tool_version;
    uint32_t flags;
    uint32_t tri_count;
    uint32_t vertex_count;
    uint32_t draw_calls_est;
    uint32_t image_bytes;
    uint64_t content_hash;
    uint64_t source_hash;
    char name[64];
} mt_web_info;

/* Сброс состояния/выгрузка уровня; идемпотентно. Возвращает MT_WEB_OK. */
int mt_web_init(void);

/* Разобрать и принять .mtlvl из памяти WASM (ptr — адрес в HEAPU8).
 * Предыдущий уровень выгружается перед разбором. */
int mt_web_level_submit(const void *data, size_t size);

/* Выгрузить текущий уровень (идемпотентно). */
void mt_web_level_unload(void);

/* Выгрузить уровень и сбросить состояние точки входа. */
void mt_web_shutdown(void);

/* Заполнить info (struct_size должен быть sizeof(mt_web_info)).
 * Возвращает MT_WEB_OK или MT_WEB_ERR_STATE, если уровень не загружен. */
int mt_web_level_get_info(mt_web_info *out);

int mt_web_level_loaded(void);
uint32_t mt_web_level_id(void);
uint32_t mt_web_level_tri_count(void);
uint32_t mt_web_level_vertex_count(void);
uint32_t mt_web_level_image_bytes(void);
uint64_t mt_web_level_content_hash(void);
/* Копирует имя уровня (0-terminated) в out; возвращает длину без 0 или -1. */
int mt_web_level_name(char *out, size_t cap);

uint32_t mt_web_max_level_bytes(void);
uint32_t mt_web_abi_version(void);
uint32_t mt_web_api_version(void);
/* Проба FC backend в browser-бандле: ABI fc_sitl (>=1) или 0. */
int mt_web_fc_abi(void);

/* --- T-231: браузерный рантайм (WebGL1/ES100, сцена, UI/OSD, ввод, storage) --- */
int mt_web_runtime_init(int width, int height, int quality_low);
int mt_web_runtime_resize(int width, int height);
int mt_web_preset_submit(const void *json, size_t len);
int mt_web_runtime_start(void);
int mt_web_frame(float dt_s);
int mt_web_asset_submit(int kind, const void *data, size_t len);
int mt_web_assets_apply(void);
int mt_web_request_hid(void);
int mt_web_settings_load(void);
int mt_web_settings_save(void);
int mt_web_get_status(mt_web_status *out);
int mt_web_last_error(char *out, size_t cap);
uint32_t mt_web_frame_count(void);
uint64_t mt_web_tick_count(void);

#ifdef __cplusplus
}
#endif

#endif /* MT_WEB_H */

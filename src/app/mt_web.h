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

/* T-250: состояние UI для HTML-оболочки/e2e (паритет desktop-экранов). */
typedef struct mt_web_ui_info {
    uint32_t struct_size;
    int32_t screen, modal, focus, focus_count, tab, tab_count;
    uint32_t level_id, drone_preset_id, level_cursor, preset_cursor;
    int32_t dirty, flags, loading, window_focus, pointer_connected;
    int32_t flight_active, quit_requested;
    int32_t level_count, preset_count;
    int32_t window_visible;
    char screen_id[24];
    char error[256];
    int32_t armed;
    /* T-250: состояние экрана PID/рейтов (подэкран SETTINGS tab 3). */
    int32_t control_screen;
    int32_t control_dirty;
    int32_t control_has_profile;
    int32_t control_field0;
} mt_web_ui_info;

/* T-250: отложенное действие загрузки (fetch в JS, синхронный C-рантайм). */
typedef struct mt_web_action {
    uint32_t struct_size;
    int32_t op; /* 0 нет, 1 уровень (+пресет, start=0/1), 2 применить пресет */
    int32_t level_index, preset_index, start;
    char level_path[256];
    char preset_path[256];
} mt_web_action;

/* T-250: диагностика HID (реальный путь WebHID/Gamepad/Keyboard → RC/FC). */
typedef struct mt_web_hid_info {
    uint32_t struct_size;
    int32_t backend, connected, device_open, has_sample, input_source, keyboard_fallback;
    uint32_t samples_produced, samples_consumed, timeouts;
    float ch[4];
    uint16_t rc_us[4];
    uint16_t vid, pid;
    char product[128];
    char path[256];
    /* T-250: все 16 RC-каналов на входе FC (AETR + Aux1..12) после
     * stick_mode/профиля — для проверки AUX/ARM в полёте. */
    uint16_t fc_rc_us[16];
} mt_web_hid_info;

/* T-250: диагностика применённых настроек графики/дисплея (паритет desktop). */
typedef struct mt_web_gfx_info {
    uint32_t struct_size;
    int32_t preset, base_preset;
    int32_t internal_scale_pct, quality;
    int32_t post_enabled, post_passes, post_effects;
    int32_t vis_mode;
    int32_t camera_profile, camera_fov_deg, camera_tilt_deg;
    int32_t osd, osd_readable, osd_alpha_pct, hud, hud_scale_pct;
    int32_t resolution_idx, window_mode, vsync;
    int32_t runtime_w, runtime_h;
    int32_t fullscreen_actual;
    int32_t render_loop; /* 0=rAF (vsync), 1=timeout (vsync off), 2=hidden/paused */
    int32_t apply_rev;
    int32_t apply_error;
    /* T-250: силы эффектов 0..300 % (UI_GFX_FX_*_IDX), включая motion blur и
     * rolling shutter — для проверки, что web-путь их не теряет. */
    int32_t fx_pct[15];
    float vis_contrast, vis_presharp;
    float lens_vignette_scale;
    int32_t crosshair_mode; /* T-252: UI_GFX_CROSSHAIR_* (0/1/2) */
    char last_error[192];
} mt_web_gfx_info;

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
int mt_web_runtime_menu_start(void);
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

/* T-250: каталог уровней/пресетов из web-bundle (manifest + i18n). */
int mt_web_catalog_reset(void);
int mt_web_level_add(const char *id, const char *name_ru, const char *name_en,
                     const char *desc_ru, const char *desc_en, const char *path);
int mt_web_preset_add(const char *id, const char *name, const char *subtitle,
                      const char *meta_ru, const char *meta_en, const char *path);
/* T-250: синхронизация выбранного уровня каталога и тестовый рендер вида. */
int mt_web_select_level_path(const char *path);
int mt_web_parity_render_cam(float x, float y, float z, float yaw_deg,
                             float pitch_deg, float fov_deg);
/* T-250: выбор уровня/пресета в UI при прямом запуске по URL (-1 — не менять). */
int mt_web_ui_select(int level_idx, int preset_idx);
/* Ввод UI (клавиатура/указатель) и фокус окна/канваса. */
int mt_web_ui_key(int key, int pressed, int repeat);
int mt_web_ui_pointer(int x, int y, int buttons, int wheel, int connected);
int mt_web_set_focus(int focused);
int mt_web_get_ui_info(mt_web_ui_info *out);
int mt_web_get_action(mt_web_action *out);
int mt_web_action_finish(int ok, const char *msg);
int mt_web_get_hid_info(mt_web_hid_info *out);
/* T-250: графика/дисплей — диагностика и синхронизация fullscreen/цикла. */
int mt_web_get_gfx_info(mt_web_gfx_info *out);
int mt_web_display_sync(int fullscreen_actual);
int mt_web_set_loop_mode(int mode);
int mt_web_ui_flush_pointer(void);

#ifdef __cplusplus
}
#endif

#endif /* MT_WEB_H */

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

/* T-259/T-262: диагностика web-аудио (as_render/настройки/события/телеметрия).
 * Все числовые поля — 32-битные (int32/uint32/float-в-виде-целых), поэтому JS
 * читает их Int32Array[64] от начала структуры; last_error[128] идёт после
 * (смещение 256 байт, sizeof == 384). T-262: motors_pct/props_pct (вместо
 * rotors_pct), desc_prop_gain_permille, desc_beep_source, os_factor (x2/x4/x8). */
#define MT_WEB_AUDIO_INFO_WORDS 65u
#define MT_WEB_AUDIO_INFO_SIZE 388u
typedef struct mt_web_audio_info {
    uint32_t struct_size;
    int32_t  initialized;
    int32_t  enabled;
    int32_t  output_active;
    int32_t  muted;
    int32_t  paused;
    int32_t  visible;
    int32_t  window_focus;
    int32_t  mute_unfocused;
    int32_t  flight_active;
    int32_t  profile;          /* resolved AS_PROFILE_* (0/1/2) */
    int32_t  profile_target;   /* as_profile target (0..2, 255 auto) */
    int32_t  quality_ui;       /* UI_AUDIO_QUALITY_* */
    int32_t  channels;
    int32_t  block_frames;
    int32_t  sample_rate;
    int32_t  master_pct;
    int32_t  motors_pct;
    int32_t  props_pct;
    int32_t  wind_pct;
    int32_t  beeps_pct;
    int32_t  beep_profile_ui;
    int32_t  beep_firmware;
    int32_t  beep_strength;
    int32_t  desc_blades0;
    int32_t  desc_pole_pairs0;
    int32_t  desc_pwm_khz0;
    int32_t  desc_spin_dir0;
    int32_t  desc_startup_enable;
    int32_t  desc_beacon_enable;
    int32_t  desc_sets;
    int32_t  config_rev;
    int32_t  last_error_code;
    uint32_t render_calls;
    uint32_t render_frames;
    uint32_t telemetry_pushes;
    uint32_t event_pushes;
    uint32_t impact_pushes;
    uint32_t beeper_triggers;
    uint32_t events_startup;
    uint32_t events_arm;
    uint32_t events_disarm;
    uint32_t events_respawn;
    uint32_t events_beacon;
    uint32_t as_blocks_rendered;
    uint32_t as_events_processed;
    uint32_t as_dropped_events;
    uint32_t as_dropped_impacts;
    uint32_t as_underruns;
    uint32_t as_active_voices;
    uint32_t as_limiter_blocks;
    int32_t  armed;
    int32_t  startup_sent;
    int32_t  last_event_type;
    int32_t  last_impact_milli;
    int32_t  desc_prop_dia_mm;
    int32_t  desc_prop_pitch_mm;
    int32_t  desc_rpm_max0;
    int32_t  desc_motor_gain_permille;
    int32_t  desc_prop_gain_permille;
    int32_t  desc_wind_gain_coeff_micro;
    int32_t  master_gain_permille;
    int32_t  desc_beep_source;
    int32_t  os_factor;        /* per-layer oversampling factor x2/x4/x8 (0 до init) */
    int32_t  os_setting;       /* T-266: UI_AUDIO_OVERSAMPLING_* (0 auto..3 x8) */
    char     last_error[128];
} mt_web_audio_info;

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

/* T-259: web-аудио (as_render 48 кГц stereo, настройки/события/телеметрия). */
int mt_web_get_audio_info(mt_web_audio_info *out);
/* Состояние страницы из JS: visible (document.visibilityState) и paused
 * (прикладная пауза/скрытый цикл). Влияет на mute_unfocused/вывод. */
int mt_web_audio_set_page_state(int visible, int paused);
/* Перечитать настройки звука из UI и применить к синтезатору (также
 * вызывается автоматически при изменениях UI/storage/пресета). */
int mt_web_audio_sync(void);
/* Рендер до frames стереофреймов (frames <= 2048) в статический буфер WASM;
 * возвращает указатель на interleaved float32 [frames][2] или NULL. */
const float *mt_web_audio_render(uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* MT_WEB_H */

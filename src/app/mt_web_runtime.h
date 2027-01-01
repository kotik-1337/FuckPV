/* mt_web_runtime.h — T-231: браузерный рантайм FuckPV (WebGL1/ES100).
 *
 * Один экземпляр на страницу: WebGL1-контекст через mt_platform, render_retro
 * (диалект ES100, шейдеры/постобработка WebGL1), сцена (уровень .mtlvl +
 * пресет + core_physics + Betaflight SITL FC), камера/video_link, OSD/UI,
 * ввод platform_hid (WebHID → Gamepad → клавиатура) и браузерное хранилище
 * настроек (app_web_storage). Компилируется и на desktop (без GL-инициализации
 * в тестах), и под Emscripten.
 *
 * // thread: main (JS-поток)  // owns: scene/UI/GL  // deterministic: sim yes
 */
#ifndef MT_WEB_RUNTIME_H
#define MT_WEB_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#include "mt_api/render_retro.h"

#ifdef __cplusplus
extern "C" {
#endif

enum {
    MT_WEB_RT_OK = 0,
    MT_WEB_RT_ERR_INVALID = -1,
    MT_WEB_RT_ERR_STATE = -2,
    MT_WEB_RT_ERR_GL = -3,
    MT_WEB_RT_ERR_CONFIG = -4,
    MT_WEB_RT_ERR_NOMEM = -5,
    MT_WEB_RT_ERR_RENDER = -6,
    MT_WEB_RT_ERR_STORAGE = -7
};

/* Инициализация GL/WebGL1 + render_retro + UI/HID/хранилище. 0 ok. */
int mt_web_rt_init(int width, int height, int quality_low);
void mt_web_rt_shutdown(void);
int mt_web_rt_resize(int width, int height);
int mt_web_rt_active(void);
int mt_web_rt_ready(void);

/* Пресет дрона (JSON, preset v2) из fetch-моста; можно до загрузки уровня. */
int mt_web_rt_set_preset(const char *json, size_t len);
/* Уровень после rr_level_load: GPU upload + подготовка сцены/спавна. */
int mt_web_rt_set_level(rr_level_gpu *lvl, const void *bytes, size_t size, uint32_t level_id);
/* Запуск уровня (сборка физики/FC/камеры/видео, экран FLIGHT). */
int mt_web_rt_start(void);
int mt_web_rt_level_ready(void);
int mt_web_rt_flight_active(void);

/* UI-ассеты из fetch-моста: kind 0..8 — R8-страйки, 9 — panels, 10 — icons.
 * После submit вызывается apply (автоматически при полноте набора). */
int mt_web_rt_asset_submit(int kind, const void *data, size_t len);
int mt_web_rt_assets_apply(void);

/* Кадр: dt_s — шаг JS (rAF), внутренний аккумулятор 8 кГц тиков. 0 ok. */
int mt_web_rt_frame(float dt_s);

/* Ввод из JS (WebHID/Gamepad): готовый отчёт 19 Б EdgeTX Classic. */
int mt_web_rt_input_report(const void *data, size_t len);
int mt_web_rt_request_hid(void);

/* Браузерное хранилище: загрузка/сохранение (localStorage через JS-мост). */
int mt_web_rt_settings_load(void);
int mt_web_rt_settings_save(void);

/* Диагностика/статус для HTML-оболочки. */
int mt_web_rt_info(int *width, int *height, uint32_t *frames, uint32_t *triangles,
                   float *fps, int *input_source, int *osd_cells, int *ui_cmds,
                   int *assets_loaded, uint32_t *storage_loads, uint32_t *storage_saves);
const char *mt_web_rt_last_error(void);
/* Число тиков/кадров/ошибок для тестов/логов. */
uint64_t mt_web_rt_ticks(void);
uint32_t mt_web_rt_frame_count(void);
int mt_web_rt_last_input_source(void);

/* T-250: паритет desktop UI в браузере (меню/экраны/настройки/калибровка),
 * каталог уровней/пресетов, ввод клавиатуры/указателя и отложенные fetch-действия. */
struct mt_web_ui_info;
struct mt_web_action;
struct mt_web_hid_info;
int mt_web_rt_menu_start(void);
int mt_web_rt_catalog_reset(void);
int mt_web_rt_level_add(const char *id, const char *name_ru, const char *name_en,
                        const char *desc_ru, const char *desc_en, const char *path);
int mt_web_rt_preset_add(const char *id, const char *name, const char *subtitle,
                         const char *meta_ru, const char *meta_en, const char *path);
/* T-250: выбрать уровень каталога по пути (direct ?level=) — синхронизирует
 * uist.level_id/level_cursor, чтобы HUD/меню показывали загруженный уровень. */
int mt_web_rt_select_level_path(const char *path);
/* T-250: тестовый детерминированный рендер вида (камера как mt_test_frames):
 * medium-качество, 100 % RT, clean-аналог, без OSD/UI; для парити-тестов. */
int mt_web_rt_parity_render_cam(float x, float y, float z, float yaw_deg,
                                float pitch_deg, float fov_deg);
/* T-250: синхронизация выбранного уровня/пресета UI при прямом запуске по URL
 * (?level=...&preset=...) — паритет HUD/паузы с desktop. -1 — не менять. */
int mt_web_rt_ui_select(int level_idx, int preset_idx);
int mt_web_rt_ui_key(int key, int pressed, int repeat);
int mt_web_rt_ui_pointer(int x, int y, int buttons, int wheel, int connected);
int mt_web_rt_set_focus(int focused);
int mt_web_rt_ui_info(struct mt_web_ui_info *out);
int mt_web_rt_get_action(struct mt_web_action *out);
int mt_web_rt_action_finish(int ok, const char *msg);
int mt_web_rt_hid_info(struct mt_web_hid_info *out);
/* T-250: диагностика графики/дисплея и синхронизация fullscreen/цикла кадров. */
struct mt_web_gfx_info;
int mt_web_rt_gfx_info(struct mt_web_gfx_info *out);
int mt_web_rt_display_sync(int fullscreen_actual);
int mt_web_rt_set_loop_mode(int mode);
int mt_web_rt_ui_flush_pointer(void);

/* T-259: web-аудио (as_render 48 кГц stereo, настройки/события/телеметрия). */
struct mt_web_audio_info;
int mt_web_rt_audio_info(struct mt_web_audio_info *out);
int mt_web_rt_audio_set_page_state(int visible, int paused);
int mt_web_rt_audio_sync(void);
const float *mt_web_rt_audio_render(uint32_t frames);

#ifdef __cplusplus
}
#endif

#endif /* MT_WEB_RUNTIME_H */

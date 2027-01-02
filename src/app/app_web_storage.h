/* app_web_storage.h — T-231: браузерный storage-адаптер существующих JSON-настроек.
 *
 * Изолированный адаптер (не меняет desktop-формат settings_ui.json /
 * settings_graphics.json / input_profile v1): сериализация/разбор
 * ui_settings (ui_settings_export + разбор ключей), ui_gfx_settings
 * (app_graphics_build_json/parse_json) и HID-профиля (input_profile v1,
 * hid_profile_from_json). IO абстрагирован колбэками, поэтому адаптер
 * тестируется на desktop без localStorage; в браузере колбэки привязаны к
 * web/mt_web_storage.js (localStorage, ключи fuckpv.*.v1).
 *
 * Ограничение/открытый вопрос: финальная модель настроек дронов (T-218) и
 * мульти-устройственная калибровка (settings_calibration v2, T-144) ещё не
 * приняты для web; адаптер хранит один активный hid_profile (ключ
 * fuckpv.calibration.v1) и не заменяет их. См. docs/handoff/mt_app.md.
 */
#ifndef APP_WEB_STORAGE_H
#define APP_WEB_STORAGE_H

#include <stddef.h>
#include <stdint.h>

#include "mt_api/platform_hid.h"
#include "mt_api/ui_layer.h"
#include "ui_gfx.h"
#include "app_drone_control.h"
#include "app_esc_settings.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WEB_STORAGE_KEY_UI "fuckpv.ui.v1"
#define APP_WEB_STORAGE_KEY_GFX "fuckpv.graphics.v1"
#define APP_WEB_STORAGE_KEY_CAL "fuckpv.calibration.v1"
#define APP_WEB_STORAGE_KEY_AUDIO "fuckpv.audio.v1"
#define APP_WEB_STORAGE_KEY_ESC "fuckpv.esc.v1"

typedef struct {
    void *user;
    /* get: длина в out (>0), 0 — нет ключа, <0 — ошибка. */
    int (*get)(void *user, const char *key, char *out, size_t cap);
    /* set: 0 — успех, <0 — ошибка (квота/недоступно). */
    int (*set)(void *user, const char *key, const char *data, size_t len);
} app_web_storage_io;

typedef struct {
    ui_settings ui;
    ui_gfx_settings gfx;
    ui_audio_settings audio; /* T-255: fuckpv.audio.v1 (независим от graphics/ui) */
    app_esc_settings esc;    /* T-001: fuckpv.esc.v1 (settings_esc.json v1) */
    hid_profile hid;
    /* T-250: UI-local поля (как в settings_ui.json desktop): доступность, лог
     * полёта, VTX/SNR. Хранятся в ключе fuckpv.ui.v1 (обратно совместимо). */
    uint8_t a11y_flicker_reduce, a11y_flashes, flight_log;
    ui_vtx_settings vtx;
    uint8_t have_ui, have_gfx, have_hid;
    uint8_t corrupt_ui, corrupt_gfx, corrupt_hid;
    uint8_t have_audio, corrupt_audio;
    uint8_t have_esc, corrupt_esc;
    /* T-218: карта per-drone профилей управления (fuckpv.drone_control.v1) + активный id. */
    app_drone_control_profile drones[APP_DRONE_CONTROL_STORE_MAX];
    int drone_count;
    char active_drone_id[APP_DRONE_CONTROL_ID_MAX];
    uint8_t have_drone_control, corrupt_drone_control;
    char drone_warn[192];
    char warn[160];
    uint32_t loads, saves, errors;
} app_web_storage_state;

void app_web_storage_init(app_web_storage_state *st);

/* Разбор/сериализация (чистые функции, без IO). 0 успех, <0 ошибка. */
int app_web_storage_ui_to_json(const ui_settings *s, char *out, size_t cap, size_t *out_len);
int app_web_storage_ui_from_json(const char *json, size_t len, ui_settings *out);
int app_web_storage_gfx_to_json(const ui_gfx_settings *s, char *out, size_t cap, size_t *out_len);
int app_web_storage_gfx_from_json(const char *json, size_t len, ui_gfx_settings *out,
                                   char *err, size_t err_cap);
int app_web_storage_cal_to_json(const hid_profile *p, char *out, size_t cap, size_t *out_len);
int app_web_storage_cal_from_json(const char *json, size_t len, hid_profile *out,
                                  char *err, size_t err_cap);
/* T-255: ключ fuckpv.audio.v1 — тот же JSON/валидация, что settings_audio.json. */
int app_web_storage_audio_to_json(const ui_audio_settings *s, char *out, size_t cap,
                                  size_t *out_len);
int app_web_storage_audio_from_json(const char *json, size_t len, ui_audio_settings *out,
                                    char *err, size_t err_cap);
/* T-001: ключ fuckpv.esc.v1 — тот же JSON/валидация, что settings_esc.json v1. */
int app_web_storage_esc_to_json(const app_esc_settings *s, char *out, size_t cap,
                                size_t *out_len);
int app_web_storage_esc_from_json(const char *json, size_t len, app_esc_settings *out,
                                  char *err, size_t err_cap);

/* Загрузка всех ключей: отсутствующие/битые оставляют дефолты (битый ключ не
 * перезаписывается). Возвращает число успешно загруженных ключей (>=0). */
int app_web_storage_load(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap);
/* Сохранение: 0 — все ключи записаны, <0 — ошибка хотя бы одного (остальные
 * попытки выполнены; счётчик saves отражает фактические записи). */
int app_web_storage_save(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap);

/* T-218: ключ fuckpv.drone_control.v1 (карта профилей + активный id).
 * load: отсутствие/повреждение -> дефолтный профиль 5" + предупреждение, повреждённый
 * ключ не перезаписывается (corrupt_drone_control=1). Возвращает 1 если ключ загружен. */
int app_web_storage_load_drone_control(app_web_storage_state *st,
                                       const app_web_storage_io *io, char *err, size_t err_cap);
/* save: 0 — запись успешна, <0 — ошибка/квота (ошибка в err, счётчики обновлены). */
int app_web_storage_save_drone_control(app_web_storage_state *st,
                                       const app_web_storage_io *io, char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_WEB_STORAGE_H */

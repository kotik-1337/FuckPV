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

#ifdef __cplusplus
extern "C" {
#endif

#define APP_WEB_STORAGE_KEY_UI "fuckpv.ui.v1"
#define APP_WEB_STORAGE_KEY_GFX "fuckpv.graphics.v1"
#define APP_WEB_STORAGE_KEY_CAL "fuckpv.calibration.v1"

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
    hid_profile hid;
    /* T-250: UI-local поля (как в settings_ui.json desktop): доступность, лог
     * полёта, VTX/SNR. Хранятся в ключе fuckpv.ui.v1 (обратно совместимо). */
    uint8_t a11y_flicker_reduce, a11y_flashes, flight_log;
    ui_vtx_settings vtx;
    uint8_t have_ui, have_gfx, have_hid;
    uint8_t corrupt_ui, corrupt_gfx, corrupt_hid;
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

/* Загрузка всех ключей: отсутствующие/битые оставляют дефолты (битый ключ не
 * перезаписывается). Возвращает число успешно загруженных ключей (>=0). */
int app_web_storage_load(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap);
/* Сохранение: 0 — все ключи записаны, <0 — ошибка хотя бы одного (остальные
 * попытки выполнены; счётчик saves отражает фактические записи). */
int app_web_storage_save(app_web_storage_state *st, const app_web_storage_io *io,
                         char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_WEB_STORAGE_H */

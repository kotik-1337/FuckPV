/* app_audio.h — T-255/ADR-048 §5: хранение и зеркало настроек звука.
 * Отдельный settings_audio.json (format_version 1) рядом с settings_ui.json /
 * settings_graphics.json; web — ключ fuckpv.audio.v1. Приватный слой
 * приложения: дефолты/клампы/валидация/сериализация, геттеры/сеттеры и
 * событие изменения (колбэк). Синтезатор/вывод звука — T-254/T-258/T-259;
 * они получают эффективные параметры через app_audio_get(). */
#ifndef APP_AUDIO_H
#define APP_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#include "ui_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_AUDIO_FILE "settings_audio.json"
#define APP_AUDIO_SCHEMA "urn:fuckpv:schema:settings_audio:v1"
#define APP_AUDIO_FORMAT_VERSION 1

typedef void (*app_audio_change_fn)(void *user, const ui_audio_settings *s);

typedef struct {
    ui_audio_settings s;
    char path[1024];
    int disabled; /* --no-save / headless без --settings: не читать/не писать диск */
    int loaded;   /* файл успешно прочитан */
    int corrupt;  /* битый/неподдерживаемая версия: дефолты в памяти, файл не перезаписан */
    int dirty;    /* изменения после загрузки (разрешают запись поверх битого) */
    char warn[256];
    uint32_t saves;
    uint32_t rev;
    app_audio_change_fn on_change;
    void *user;
} app_audio_state;

/* Чистые функции (без IO): JSON format_version 1, объект "audio".
 * build: 0 ok, -1 ошибка/переполнение; пишутся ключи motors и props (T-262).
 * parse: 0 ok, -1 битый JSON/версия (out не изменяется); отсутствующие поля
 * получают дефолты, старый ключ rotors используется как fallback для motors и
 * props, если новых ключей нет (или отсутствует один из них); лишние поля
 * игнорируются, числа клампятся. */
int app_audio_build_json(const ui_audio_settings *s, char *buf, size_t cap, size_t *out_len);
int app_audio_parse_json(const char *json, ui_audio_settings *out, char *err, size_t cap);
/* Атомарная запись (tmp+rename). 0 ok, -1 ошибка. */
int app_audio_save_file(const ui_audio_settings *s, const char *path, char *err, size_t cap);
/* Загрузка: 1 — прочитан, 0 — файла нет (дефолты в памяти), -1 — битый/ошибка
 * чтения (дефолты в памяти, файл НЕ перезаписывается; warn заполняется). */
int app_audio_load_file(ui_audio_settings *out, const char *path, char *warn, size_t cap);

/* Состояние/зеркало. init сохраняет path/disabled и ставит дефолты. */
void app_audio_init(app_audio_state *as, const char *path, int disabled);
void app_audio_set_callback(app_audio_state *as, app_audio_change_fn fn, void *user);
const ui_audio_settings *app_audio_get(const app_audio_state *as);
/* Установить/заклампить настройки; возвращает 1 при изменении (rev++,
 * dirty=1, вызов on_change). */
int app_audio_set(app_audio_state *as, const ui_audio_settings *in);
/* Шаг поля 0..8 (BOOL/ENUM/SLIDER); возвращает 1 при изменении. */
int app_audio_step_field(app_audio_state *as, uint8_t field, int dir);
/* Загрузка из settings_audio.json в состояние: 1/0/-1 как app_audio_load_file;
 * disabled -> дефолты без чтения; битый -> дефолты + corrupt=1 (файл цел). */
int app_audio_load(app_audio_state *as, char *err, size_t cap);
/* Сохранение: 0 ok, -1 ошибка; disabled -> 0 (без записи); corrupt без явных
 * изменений (dirty=0) -> 0 (битый файл не перезаписывается). */
int app_audio_save(app_audio_state *as, char *err, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_AUDIO_H */

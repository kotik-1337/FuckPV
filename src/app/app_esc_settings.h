/* app_esc_settings.h — T-001-esc_simulation_bluejay: хранение общих настроек
 * регуляторов Bluejay v0.21 (settings_esc.json v1, web — fuckpv.esc.v1).
 *
 * Канон — JSON рядом с settings_ui.json/settings_audio.json:
 *   $schema "urn:fuckpv:schema:settings_esc:v1", format_version 1,
 *   firmware "bluejay", fw_revision "0.21", layout_revision 208,
 *   обязательные defaults (общие для всех дронов), опциональные
 *   by_drone { "<drone_id>": { ... } } и by_motor [ { ... }, ... ] (0..3).
 * Поля — raw-значения Bluejay v0.21 (EEPROM layout 208); отсутствующие в
 * override поля берутся из нижнего уровня:
 *   defaults -> by_drone[drone_id] -> by_motor[esc_index].
 * startup_melody — JSON-массив байтов 0..255 (0..128 элементов), отсутствие
 * ключа = дефолтная мелодия v0.21; пустой массив = без мелодии.
 * Приватный слой приложения: без malloc/time/rand в горячем пути; IO и
 * применение к миру — только между тиками в детерминированной точке.
 */
#ifndef APP_ESC_SETTINGS_H
#define APP_ESC_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

#include "cp_world_esc.h"
#include "esc_4way_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_ESC_FILE "settings_esc.json"
#define APP_ESC_SCHEMA "urn:fuckpv:schema:settings_esc:v1"
#define APP_ESC_FORMAT_VERSION 1
#define APP_ESC_FIRMWARE "bluejay"
#define APP_ESC_FW_REVISION "0.21"
#define APP_ESC_LAYOUT_REVISION 208
#define APP_ESC_MELODY_SIZE 128u
#define APP_ESC_MAX_DRONES 16
#define APP_ESC_MAX_MOTORS 4
#define APP_ESC_DRONE_ID_MAX 64
#define APP_ESC_FIELD_COUNT 20u
#define APP_ESC_MASK_ALL ((1u << APP_ESC_FIELD_COUNT) - 1u)

/* Поля настроек Bluejay v0.21 (порядок = маска override). */
typedef enum app_esc_field_e {
  APP_ESC_FIELD_PWM_KHZ = 0, /* pwm_khz_variant (алиас pwm_khz при чтении) */
  APP_ESC_FIELD_STARTUP_POWER_MIN,
  APP_ESC_FIELD_STARTUP_POWER_MAX,
  APP_ESC_FIELD_COMMUTATION_TIMING,
  APP_ESC_FIELD_DEMAG_COMPENSATION,
  APP_ESC_FIELD_DIRECTION,
  APP_ESC_FIELD_RPM_POWER_SLOPE,
  APP_ESC_FIELD_BRAKING_STRENGTH,
  APP_ESC_FIELD_BRAKE_ON_STOP,
  APP_ESC_FIELD_TEMPERATURE_PROTECTION,
  APP_ESC_FIELD_BEEP_STRENGTH,
  APP_ESC_FIELD_BEACON_STRENGTH,
  APP_ESC_FIELD_BEACON_DELAY,
  APP_ESC_FIELD_POWER_RATING,
  APP_ESC_FIELD_SAFETY_ARM_EDT,
  APP_ESC_FIELD_LED_CONTROL,
  APP_ESC_FIELD_STARTUP_BEEP,
  APP_ESC_FIELD_STARTUP_MELODY,
  APP_ESC_FIELD_STARTUP_MELODY_WAIT_MS,
  APP_ESC_FIELD_MCU_CLASS
} app_esc_field;

typedef enum app_esc_scope_e {
  APP_ESC_SCOPE_DEFAULTS = 0,
  APP_ESC_SCOPE_DRONE = 1,
  APP_ESC_SCOPE_MOTOR = 2
} app_esc_scope;

/* Частичный override: поле действует, только если выставлен бит в mask. */
typedef struct app_esc_override_s {
  uint32_t mask;
  uint8_t pwm_khz_variant;
  uint8_t startup_power_min;
  uint8_t startup_power_max;
  uint8_t commutation_timing;
  uint8_t demag_compensation;
  uint8_t direction;
  uint8_t rpm_power_slope;
  uint8_t braking_strength;
  uint8_t brake_on_stop;
  uint8_t temperature_protection;
  uint8_t beep_strength;
  uint8_t beacon_strength;
  uint8_t beacon_delay;
  uint8_t power_rating;
  uint8_t safety_arm_edt;
  uint8_t led_control;
  uint8_t startup_beep;
  uint8_t mcu_class;
  uint16_t startup_melody_wait_ms;
  uint8_t startup_melody_len;
  uint8_t startup_melody[APP_ESC_MELODY_SIZE];
} app_esc_override;

typedef struct app_esc_drone_override_s {
  char drone_id[APP_ESC_DRONE_ID_MAX];
  app_esc_override ov;
} app_esc_drone_override;

typedef struct app_esc_settings_s {
  app_esc_override defaults; /* всегда полный набор полей (маска ALL) */
  app_esc_drone_override by_drone[APP_ESC_MAX_DRONES];
  int by_drone_count;
  app_esc_override by_motor[APP_ESC_MAX_MOTORS];
} app_esc_settings;

typedef struct app_esc_settings_state_s {
  app_esc_settings settings;
  char path[1024];
  int disabled; /* --no-save / headless без --settings: не читать/не писать диск */
  int loaded;   /* файл успешно прочитан */
  int corrupt;  /* битый/неподдерживаемая версия: дефолты в памяти, файл не перезаписан */
  int dirty;    /* изменения после загрузки (разрешают запись поверх битого) */
  int active;   /* применять настройки к симуляции (loaded или явное изменение/сохранение) */
  uint32_t saves;
  uint32_t rev;
  char warn[256];
} app_esc_settings_state;

typedef struct app_esc_settings_info_s {
  int loaded, corrupt, dirty, disabled, active;
  uint32_t saves, rev;
  uint32_t by_drone_count, by_motor_count;
  char path[1024];
  char warn[256];
  char source[16];
} app_esc_settings_info;

/* ---- значения по умолчанию и чистые преобразования (без IO) ---- */

/* Дефолты Bluejay v0.21 (совпадают с cp_world_esc_cfg_default /
 * esc_bluejay_settings_defaults): defaults заполнен полностью. */
void app_esc_settings_defaults(app_esc_settings *out);
void app_esc_override_clear(app_esc_override *ov);
void app_esc_override_defaults(app_esc_override *ov);
void app_esc_override_from_cfg(app_esc_override *ov, const cp_esc_cfg *cfg);
/* Клампы/нормализация cfg (диапазоны Bluejay v0.21, pwm 24/48/96, bool 0/1,
 * мелодия 0..128 Б, хвост 0xFF). Возвращает число исправленных полей. */
int app_esc_cfg_clamp(cp_esc_cfg *cfg);
/* Клампы/нормализация override и settings (defaults дополняется дефолтами до
 * полной маски). Возвращает число исправленных полей. */
int app_esc_override_clamp(app_esc_override *ov);
int app_esc_settings_clamp(app_esc_settings *s);

/* Сериализация/разбор формата settings_esc.json (format_version 1).
 * build: 0 ok, -1 ошибка/переполнение.
 * parse: 0 ok; -1 ошибка (битый JSON, версия/формат/тип поля; out не
 * изменяется). Отсутствующие поля получают дефолты; числовые значения
 * клампятся; неизвестные ключи игнорируются и попадают в warn (если задан). */
int app_esc_settings_build_json(const app_esc_settings *s, char *buf, size_t cap, size_t *out_len);
int app_esc_settings_parse_json(const char *json, app_esc_settings *out, char *warn,
                                size_t warn_cap, char *err, size_t err_cap);

/* Атомарная запись (tmp + backup + rename с откатом). 0 ok, -1 ошибка. */
int app_esc_settings_save_file(const app_esc_settings *s, const char *path, char *err, size_t cap);
/* Загрузка: 1 — прочитан, 0 — файла нет (дефолты в памяти), -1 — битый/
 * нечитаемый файл (дефолты в памяти, файл НЕ перезаписывается; warn заполнен). */
int app_esc_settings_load_file(app_esc_settings *out, const char *path, char *warn, size_t cap);

/* ---- слияние/эффективные настройки ---- */

/* Применить частичный override к cfg (поля с выставленными битами). */
void app_esc_override_apply(cp_esc_cfg *cfg, const app_esc_override *ov);
/* defaults -> by_drone[drone_id] -> by_motor[esc_index] -> extra (если не NULL),
 * клампы. esc_index 0..3; drone_id NULL/"" — без by_drone. 0 ok, -1 ошибка. */
int app_esc_settings_merge_override(const app_esc_settings *s, const char *drone_id, int esc_index,
                                    const app_esc_override *extra, cp_esc_cfg *out);
int app_esc_settings_effective(const app_esc_settings *s, const char *drone_id, int esc_index,
                               cp_esc_cfg *out);

/* Явные конвертеры cp_esc_cfg <-> esc_bluejay_settings (имена полей:
 * pwm_khz <-> pwm_khz_variant; mcu_class и startup_melody_len живут только в
 * cp_esc_cfg; мелодия 128 Б дополняется/обрезается по 0xFF). */
void app_esc_settings_cfg_to_engine(const cp_esc_cfg *cfg, esc_bluejay_settings *out);
void app_esc_settings_engine_to_cfg(const esc_bluejay_settings *in, cp_esc_cfg *out);

/* Применение ко всем ESC 0..3. Только между тиками (детерминированная точка):
 * create/reset/scene commit/respawn. 0 ok, -1 ошибка аргументов/первого ESC. */
int app_esc_settings_apply_to_world(const app_esc_settings *s, cp_world *w, const char *drone_id);
int app_esc_settings_apply_to_engine(const app_esc_settings *s, esc_4way_engine *e,
                                     const char *drone_id);

/* ---- состояние/зеркало (аналог app_audio) ---- */

void app_esc_settings_init(app_esc_settings_state *st, const char *path, int disabled);
const app_esc_settings *app_esc_settings_get(const app_esc_settings_state *st);
const char *app_esc_settings_source_name(const app_esc_settings_state *st);
int app_esc_settings_is_dirty(const app_esc_settings_state *st);
int app_esc_settings_is_active(const app_esc_settings_state *st);
void app_esc_settings_info_get(const app_esc_settings_state *st, app_esc_settings_info *out);
/* Загрузка: 1/0/-1 как load_file; disabled -> дефолты без чтения;
 * битый -> дефолты + corrupt=1 (файл цел). */
int app_esc_settings_load(app_esc_settings_state *st, char *err, size_t cap);
/* Сохранение: 0 ok, -1 ошибка; disabled -> 0 (без записи); corrupt без явных
 * изменений (dirty=0) -> 0 (битый файл не перезаписывается). */
int app_esc_settings_save(app_esc_settings_state *st, char *err, size_t cap);
/* Заменить настройки целиком (клампы); 1 — изменено (dirty/rev/active). */
int app_esc_settings_set(app_esc_settings_state *st, const app_esc_settings *in);
/* Сброс к дефолтам Bluejay v0.21 (by_drone/by_motor очищаются), dirty=1. */
int app_esc_settings_reset_to_defaults(app_esc_settings_state *st);

/* Полевые get/set для будущего UI (T-005). get_field читает эффективное
 * значение скалярного поля (melody — через get_melody/effective cfg). */
int app_esc_settings_get_field(const app_esc_settings *s, const char *drone_id, int esc_index,
                               app_esc_field field, uint32_t *out);
int app_esc_settings_get_melody(const app_esc_settings *s, const char *drone_id, int esc_index,
                                uint8_t *out, size_t cap, uint8_t *out_len);
/* set_field/set_melody пишут override в выбранном scope: defaults (глобально),
 * drone (by_drone[drone_id]), motor (by_motor[esc_index]); значение клампится.
 * Возвращает 1 при изменении настроек, 0 без изменений, -1 ошибка. */
int app_esc_settings_set_field(app_esc_settings_state *st, app_esc_scope scope,
                               const char *drone_id, int esc_index, app_esc_field field,
                               uint32_t value);
int app_esc_settings_set_melody(app_esc_settings_state *st, app_esc_scope scope,
                                const char *drone_id, int esc_index, const uint8_t *bytes,
                                size_t len);
/* Очистка override дрона/мотора (возврат к нижнему уровню). */
int app_esc_settings_clear_drone_override(app_esc_settings_state *st, const char *drone_id);
int app_esc_settings_clear_motor_override(app_esc_settings_state *st, int esc_index);

/* CMD_SAVE_SETTINGS=12 (CP_ESC_EV_SAVE_SETTINGS): зафиксировать direction
 * (1..4) из EEPROM-события в by_motor[esc_index]; 1 — изменено. Обработчик для
 * T-005/T-006 (сам аудио-канал не реализуется). */
int app_esc_settings_handle_save_event(app_esc_settings_state *st, uint8_t esc_index,
                                       uint8_t direction);
int app_esc_settings_on_event(app_esc_settings_state *st, const cp_esc_event *ev);

#ifdef __cplusplus
}
#endif

#endif /* APP_ESC_SETTINGS_H */

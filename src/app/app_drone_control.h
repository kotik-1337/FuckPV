/* app_drone_control.h — T-218/ADR-047: per-drone профиль управления Betaflight 4.5.1.
 *
 * Приватный модуль приложения (не публичный include/mt_api): схема/валидатор
 * `drone_control` v1 ($schema urn:fuckpv:schema:drone_control:v1, format_version 1),
 * хранение (поставляемые presets/control/<id>.json + пользовательские в каталоге данных),
 * атомарная запись .tmp->rename с бэкапом предыдущей версии, миграция общего NVM,
 * живое применение allowlist-полей в PG BF без reboot (через fc_sitl_ext/bf_host),
 * readback/откат, состояние dirty для UI (T-219), web-хранилище (карта профилей).
 *
 * Per-drone allowlist (решение PO 2026-12-31): PID, PID advanced (TPA/AG/FF/
 * iterm relax/лимиты), рейты, фильтры, моторные концы. Общие привязки/AUX/
 * RC-маппинг/OSD/Blackbox/Serial/Features и RC-настройки (rc_smoothing, midrc,
 * mincheck, deadband/trim, craft_name) в профиль не входят.
 *
 * // thread: app thread only
 * // deterministic: yes (no time/rand in apply/validate)
 */
#ifndef APP_DRONE_CONTROL_H
#define APP_DRONE_CONTROL_H

#include <stddef.h>
#include <stdint.h>

#include "bf_host.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_DRONE_CONTROL_SCHEMA "urn:fuckpv:schema:drone_control:v1"
#define APP_DRONE_CONTROL_FORMAT_VERSION 1
#define APP_DRONE_CONTROL_ID_MAX 64
#define APP_DRONE_CONTROL_NAME_MAX 128
#define APP_DRONE_CONTROL_CLASS_MAX 48
#define APP_DRONE_CONTROL_SOURCE_MAX 24
#define APP_DRONE_CONTROL_NOTES_MAX 256
#define APP_DRONE_CONTROL_STORE_MAX 16

typedef struct {
    char drone_id[APP_DRONE_CONTROL_ID_MAX];
    char name[APP_DRONE_CONTROL_NAME_MAX];
    char class_name[APP_DRONE_CONTROL_CLASS_MAX];
    char source[APP_DRONE_CONTROL_SOURCE_MAX];
    char notes[APP_DRONE_CONTROL_NOTES_MAX];
    int profile_version;

    /* rates (BF controlRateProfile, RATES_TYPE_ACTUAL) */
    int rates_type; /* 0 = ACTUAL */
    int rc_rate[3];
    int rate[3];
    int expo[3];
    int rate_limit[3];

    /* PID + D_MIN */
    int p[3];
    int i[3];
    int d[3];
    int f[3];
    int d_min[3];

    /* PID advanced */
    int d_min_gain;
    int d_min_advance;
    int iterm_relax;      /* 0 off, 1 RP, 2 RP_INC, 3 RPY, 4 RPY_INC */
    int iterm_relax_type; /* 0 SETPOINT, 1 GYRO */
    int iterm_relax_cutoff_hz;
    int tpa_mode; /* 0 D, 1 PD */
    int tpa_rate_pct;
    int tpa_breakpoint_us;
    int tpa_low_rate_pct;
    int tpa_low_breakpoint_us;
    int tpa_low_always;
    int anti_gravity; /* 0/1 */
    int anti_gravity_gain;
    int anti_gravity_cutoff_hz;
    int anti_gravity_p_gain;
    int feedforward_smooth_pct;
    int feedforward_jitter;
    int feedforward_boost;
    int feedforward_max_rate_pct;
    int throttle_boost; /* 0/1 */
    int throttle_boost_pct;
    int throttle_boost_cutoff_hz;
    int pid_sum_limit;
    int pid_sum_limit_yaw;
    int iterm_limit;
    int iterm_windup_pct;
    int yaw_lpf_hz;
    int vbat_sag_compensation;

    /* filters */
    int dyn_lpf; /* 0/1 */
    int gyro_lpf_min_hz;
    int gyro_lpf_max_hz;
    int gyro_lpf_expo;
    int gyro_lpf2_hz;
    int dterm_lpf_min_hz;
    int dterm_lpf_max_hz;
    int dterm_lpf_expo;
    int dterm_lpf2_hz;
    int use_d_min; /* 0/1 */

    /* motor endpoints */
    int minthrottle_us;
    int maxthrottle_us;
    int mincommand_us;
} app_drone_control_profile;

typedef struct {
    int dirty; /* есть несохранённые правки черновика контура (T-219) */
    int applies;
    int rollbacks;
    int last_error_code;
    char active_drone_id[APP_DRONE_CONTROL_ID_MAX];
    char last_error[160];
    char warn[192];
    app_drone_control_profile draft;
    app_drone_control_profile committed;
} app_drone_control_state;

/* ---------------- schema / validation / conversion ---------------- */

/* Класс из подсказок id/class (метки, не основа вычислений): 3/5/5R/7/7R. */
int app_drone_control_class_for_drone_id(const char *drone_id, const char *class_name);

/* Дефолтный профиль класса (синхронизирован с fc_parity_bf_defaults.h). */
void app_drone_control_default_for_class(int class_id, const char *drone_id, const char *name,
                                         app_drone_control_profile *out);
void app_drone_control_default_for_drone_id(const char *drone_id, app_drone_control_profile *out);

/* Валидация диапазонов BF 4.5.1/ADR-040: 0 ok, -1 ошибка (err). */
int app_drone_control_validate(const app_drone_control_profile *p, char *err, size_t err_cap);

/* Парсинг JSON: 0 ok; -1 ошибка (битый JSON, неизвестная мажорная версия, диапазоны);
 * неизвестные ключи игнорируются с предупреждением в warn. */
int app_drone_control_parse_json(const char *json, size_t len, app_drone_control_profile *out,
                                 char *err, size_t err_cap, char *warn, size_t warn_cap);

/* Канонический JSON (pretty=1) профиля: 0 ok, -1 нет места/ошибка. */
int app_drone_control_to_json(const app_drone_control_profile *p, char *out, size_t cap,
                              size_t *out_len, int pretty);

/* Конвертация allowlist <-> bf_host_parity_cfg (общие поля cfg игнорируются). */
int app_drone_control_to_cfg(const app_drone_control_profile *p, bf_host_parity_cfg *out);
void app_drone_control_from_cfg(const bf_host_parity_cfg *cfg, app_drone_control_profile *out);
/* Сравнение только allowlist-полей профиля с фактическим readback BF. */
int app_drone_control_cfg_matches(const app_drone_control_profile *p,
                                  const bf_host_parity_cfg *cfg);

/* ---------------- storage (desktop) ---------------- */

/* Пути: пользовательский (каталог данных) и поставляемый (presets/control). */
int app_drone_control_user_path(const char *data_dir, const char *drone_id, char *out,
                                size_t cap);
int app_drone_control_shipped_path(const char *presets_dir, const char *drone_id, char *out,
                                   size_t cap);

/* Чтение файла; при ошибке/повреждении возвращает <0 и не меняет out. */
int app_drone_control_load_file(const char *path, app_drone_control_profile *out, char *err,
                                size_t err_cap, char *warn, size_t warn_cap);
/* Атомарная запись .tmp -> rename; backup=1 сохраняет предыдущую версию в <path>.bak.
 * Безопасно для отсутствующего каталога (создаёт). 0 ok, <0 ошибка. */
int app_drone_control_save_file(const char *path, const app_drone_control_profile *p,
                                int backup, char *err, size_t err_cap);
/* Загрузить профиль дрона: пользовательский -> поставляемый -> дефолт класса.
 * 1 — пользовательский, 2 — поставляемый, 0 — дефолт класса, <0 — ошибка чтения
 * (использован дефолт класса; err заполнен). */
int app_drone_control_load_for_drone(const char *data_dir, const char *presets_dir,
                                     const char *drone_id, app_drone_control_profile *out,
                                     char *err, size_t err_cap, char *warn, size_t warn_cap);

/* Миграция: резервная копия betaflight_eeprom.bin -> .bak (идемпотентно).
 * 0 ok; created=1 если бэкап создан сейчас. */
int app_drone_control_migrate_nvm(const char *nvm_path, int *created, char *err,
                                  size_t err_cap);
int app_drone_control_migration_done(const char *data_dir);
int app_drone_control_mark_migrated(const char *data_dir, const app_drone_control_profile *p,
                                    char *err, size_t err_cap);

/* T-219: редактируемые поля профиля контура (порядок строк UI-экрана
 * «Профиль управления»: PID P/I/D/F/d_min по roll/pitch/yaw, рейты
 * rc_rate/rate/expo, TPA, AG gain, FF boost, gyro/dterm LPF min/max, моторные
 * концы). Только allowlist ADR-047; скрытые/общие параметры ADR-046 §5 не
 * входят. */
#define APP_DRONE_CONTROL_FIELD_COUNT 35
enum {
    APP_DC_F_PID_P = 0,
    APP_DC_F_PID_I = 3,
    APP_DC_F_PID_D = 6,
    APP_DC_F_PID_F = 9,
    APP_DC_F_D_MIN = 12,
    APP_DC_F_RC_RATE = 15,
    APP_DC_F_RATE = 18,
    APP_DC_F_EXPO = 21,
    APP_DC_F_TPA_RATE = 24,
    APP_DC_F_TPA_BP = 25,
    APP_DC_F_AG_GAIN = 26,
    APP_DC_F_FF_BOOST = 27,
    APP_DC_F_GYRO_LPF_MIN = 28,
    APP_DC_F_GYRO_LPF_MAX = 29,
    APP_DC_F_DTERM_LPF_MIN = 30,
    APP_DC_F_DTERM_LPF_MAX = 31,
    APP_DC_F_MINTHROTTLE = 32,
    APP_DC_F_MAXTHROTTLE = 33,
    APP_DC_F_MINCOMMAND = 34
};
/* Значение поля (0..COUNT-1) или 0 при ошибке. */
int app_drone_control_field_get(const app_drone_control_profile *p, int field, int *out);
/* Шаг поля на delta (клампится диапазонами BF/валидатором). Возвращает 1,
 * если значение изменено и профиль остаётся валидным, иначе 0. */
int app_drone_control_field_step(app_drone_control_profile *p, int field, int delta);

/* ---------------- apply / readback / rollback (BF) ---------------- */

struct fc_ctx;

/* Снять текущие allowlist-значения реальных PG BF в профиль (метаданные пустые). */
int app_drone_control_read_from_fc(struct fc_ctx *fc, app_drone_control_profile *out,
                                   char *err, size_t err_cap);

/* Применить профиль к PG BF без reboot: validation, запрет ARM/полёт,
 * запись allowlist + переинициализация, readback-проверка, откат при ошибке,
 * опциональное сохранение в общий NVM штатным путём.
 * Коды: 0 ok; -1 invalid; -2 armed/flight; -3 readback mismatch (откат выполнен);
 * -4 rollback failed; -5 NVM save failed (откат выполнен). */
int app_drone_control_apply_to_fc(struct fc_ctx *fc, const app_drone_control_profile *p,
                                  int save_nvm, int *rolled_back, char *err, size_t err_cap);

/* T-219: BF wins — прочитать фактический allowlist из BF и сверить со снимком
 * JSON. out = фактические значения BF с метаданными saved (если есть);
 * external_changed=1, если BF отличается от saved (внешнее изменение
 * Configurator/CLI): вызывающий обновляет JSON-снимок из BF. Устаревший JSON
 * не перетирает BF. 0 ok, <0 ошибка. */
int app_drone_control_reconcile_fc(struct fc_ctx *fc, const app_drone_control_profile *saved,
                                   app_drone_control_profile *out, int *external_changed,
                                   char *err, size_t err_cap);

/* ---------------- service state (dirty, активный дрон) ---------------- */

void app_drone_control_state_init(app_drone_control_state *st);
int app_drone_control_set_active(app_drone_control_state *st,
                                 const app_drone_control_profile *p, char *err, size_t err_cap);
void app_drone_control_mark_dirty(app_drone_control_state *st,
                                  const app_drone_control_profile *draft);
void app_drone_control_discard_dirty(app_drone_control_state *st);
int app_drone_control_commit_fc(app_drone_control_state *st, struct fc_ctx *fc, int save_nvm,
                                char *err, size_t err_cap);

/* ---------------- web storage map (fuckpv.drone_control.v1) ---------------- */

#define APP_WEB_STORAGE_KEY_DRONE_CONTROL "fuckpv.drone_control.v1"

/* {"format_version":1,"$schema":"urn:fuckpv:schema:drone_control_store:v1",
 *  "active_drone_id":"...","profiles":{"<id>":{...}}} */
int app_drone_control_store_to_json(const app_drone_control_profile *profiles, int count,
                                    const char *active_id, char *out, size_t cap,
                                    size_t *out_len);
int app_drone_control_store_from_json(const char *json, size_t len,
                                      app_drone_control_profile *profiles, int max_profiles,
                                      int *count, char *active_id, size_t active_cap,
                                      char *err, size_t err_cap);

#ifdef __cplusplus
}
#endif

#endif /* APP_DRONE_CONTROL_H */

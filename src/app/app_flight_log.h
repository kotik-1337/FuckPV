/* app_flight_log.h — T-151: диагностический CSV-лог полёта и метаданные.
 *
 * Лёгкий детерминированный лог для расследования раскачки roll: t_ms (сим-время
 * с начала полёта), wall_time/wall_ms (реальное время UTC), стики AETR в мкс,
 * угловые скорости/гироскоп roll/pitch/yaw в рад/с (FRD), armed/status,
 * выходы моторов и DShot. Файл — output/logs/<YYYYMMDD-HHMMSS>/flight.csv
 * (первый сегмент flight.csv, при рестарте — flight_2.csv и т.д.), рядом
 * meta.json. Формат — обычный CSV с '#'-комментариями в заголовке; числа с
 * точкой (C locale), читается stdlib csv/pandas (comment='#').
 *
 * // thread: sim thread only (вызывается из mt_app).
 * // deterministic: sim-поля (t_ms, каналы) детерминированы; wall_time/wall_ms —
 * //   фактическое реальное время сэмпла (вне симуляции/хешей).
 */
#ifndef APP_FLIGHT_LOG_H
#define APP_FLIGHT_LOG_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_FLIGHT_LOG_FORMAT_VERSION 1
#define APP_FLIGHT_LOG_DEFAULT_ROOT "output/logs"
#define APP_FLIGHT_LOG_DEFAULT_RATE_HZ 1000
#define APP_FLIGHT_LOG_DEFAULT_MAX_ROWS 600000u /* ~10 мин на 1 кГц, ~50 МБ */
#define APP_FLIGHT_LOG_TICK_HZ 8000u
/* T-182: полёт короче 3 с симуляционного времени (ARM -> DISARM) не сохраняется. */
#define APP_FLIGHT_LOG_MIN_FLIGHT_MS 3000u
/* T-212: сегменты multi-segment сессии (flight.csv, flight_2.csv, ...). */
#define APP_FLIGHT_LOG_MAX_SEGMENTS 64
#define APP_FLIGHT_LOG_COLUMNS                                                                     \
    "t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,roll,pitch,yaw,armed,status,m0,m1,m2,m3,"          \
    "dshot0,dshot1,dshot2,dshot3,vbat,ibat,cell_v_min,soc"

typedef struct {
    int enabled;              /* 1 — сессия включена (каталог/meta/CSV/BB) */
    int csv_enabled;          /* 1 — писать CSV-сегменты */
    int blackbox_enabled;     /* 1 — Blackbox разрешён (BF-бэкенд) */
    const char *root;         /* корневой каталог (output/logs) */
    int rate_hz;              /* частота сэмплирования, Гц (1..1000, делит 1000 и 8000) */
    uint64_t max_rows;        /* лимит строк на сегмент (0 => дефолт) */
    uint32_t min_flight_ms;   /* T-182: минимальная длительность полёта для сохранения */
    const char *blackbox_out; /* явный путь .bbl (опционально) */
    int autotest;             /* 1 — лог снят автоматическим тестом (--autotest) */
} app_flight_log_cfg;

typedef struct {
    const char *backend;   /* cleanroom | betaflight | stub */
    const char *preset;    /* путь пресета */
    const char *level;     /* путь уровня */
    uint64_t seed;         /* master_seed */
    const char *app_version;
    const char *git_commit;
    /* T-200: маркеры replay ручного BF-лога (CR-лог не является autotest,
     * если не передан --autotest). */
    int replay;
    const char *replay_of;             /* каталог/путь исходной сессии BF */
    const char *replay_session;        /* session_local источника */
    const char *replay_backend;        /* backend источника */
    const char *replay_source_commit;  /* git_commit источника */
    const char *replay_source_sha256;  /* SHA-256 flight.csv источника */
    const char *replay_source_meta_sha256; /* SHA-256 meta.json источника */
    const char *replay_source_preset;  /* preset источника */
    const char *replay_source_level;   /* level источника */
    const char *replay_end_reason;     /* end_reason источника */
    uint64_t replay_duration_ms;       /* duration_ms источника (сумма сегментов) */
    int replay_source_autotest;        /* autotest-флаг источника */
    /* T-212: multi-segment источник — число сегментов и SHA-256 каждого CSV. */
    int replay_source_segments;
    const char *replay_source_segment_sha256[APP_FLIGHT_LOG_MAX_SEGMENTS];
} app_flight_log_info;

/* T-212: запись о сегменте для meta.json (segments_detail). */
typedef struct {
    int valid;
    int index;                 /* 1-based номер сегмента */
    char csv_file[32];         /* flight.csv / flight_2.csv ... */
    char bbl_file[32];         /* flight.bbl / flight_2.bbl ... ("" если нет) */
    uint64_t rows;             /* строк данных в сегменте */
    uint64_t duration_ms;      /* длительность сегмента (end - start, мс) */
    char end_reason[32];
    char replay_source_sha256[65]; /* SHA-256 source-сегмента при replay */
} app_flight_log_segment_info;

typedef struct {
    uint64_t t_ms;          /* сим-время с начала полёта, мс */
    uint16_t rc_a;          /* Roll, мкс */
    uint16_t rc_e;          /* Pitch, мкс */
    uint16_t rc_t;          /* Throttle, мкс */
    uint16_t rc_r;          /* Yaw, мкс */
    float roll;             /* рад/с, FRD */
    float pitch;
    float yaw;
    uint8_t armed;          /* 0/1 */
    uint32_t status;        /* fc_outputs.status_flags */
    float motor[4];         /* motor_cmd 0..1 */
    uint16_t dshot[4];      /* 0..2047 */
    /* T-192: телеметрия АКБ/питания. */
    float vbat;             /* напряжение АКБ (сборка), В */
    float ibat;             /* ток разряда АКБ, А */
    float cell_v_min;       /* мин. напряжение ячейки под нагрузкой, В */
    float soc;              /* заряд 0..1 */
} app_flight_log_row;

/* T-205: событие, буферизованное до материализации сессии лога. after_row —
 * число pending-строк, уже накопленных к моменту события (порядок в CSV). */
typedef struct {
    uint32_t after_row;
    char name[32];
    char detail[128];
} app_flight_log_pending_event;

typedef struct {
    app_flight_log_cfg cfg;
    int session_open;
    int segment_open;
    int segment_index;
    int limit_reached;
    int limit_warned;
    int open_failed;
    uint64_t rows_total;
    uint64_t rows_segment;
    uint64_t segment_first_t_ms;
    uint64_t segment_last_t_ms;
    app_flight_log_segment_info segments_detail[APP_FLIGHT_LOG_MAX_SEGMENTS];
    int tz_offset_min;
    uint64_t wall_start_ms;
    char created_utc[32];
    char session_name[32];
    char session_dir[1200];
    char csv_path[1300];
    char meta_path[1300];
    char preset[1024];
    char level[1024];
    char backend[32];
    char app_version[32];
    char git_commit[64];
    uint64_t seed;
    FILE *fp;
    char *iobuf; /* 64 КБ буфер буферизованной записи */

    /* T-182: жизненный цикл полёта ARM -> DISARM с отложенным созданием папки. */
    int flight_open;          /* идёт запись полёта (строки буферизуются/пишутся) */
    int flight_saved;         /* папка/файлы уже созданы (порог min_flight_ms пройден) */
    int flight_pending_limit; /* лимит max_rows достигнут до материализации */
    int pending_use_session;  /* продолжение после restart: сессия уже существует */
    int restart_pending;      /* после restart ждём следующий ARM в ту же сессию */
    uint32_t min_flight_ms;   /* действующий порог (cfg.min_flight_ms или дефолт) */
    uint64_t flight_start_ms; /* t_ms первого сэмпла (обычно 0) */
    uint64_t flight_last_ms;  /* последний t_ms */
    uint64_t flight_duration_ms; /* итоговая длительность полёта (для meta) */
    char end_reason[24];
    char forced_session[32];  /* имя папки, вычисленное на ARM */
    char p_backend[32];
    char p_preset[1024];
    char p_level[1024];
    char p_app_version[32];
    char p_git_commit[64];
    uint64_t p_seed;
    app_flight_log_row *pending; /* буфер строк до достижения min_flight_ms */
    size_t pending_count;
    size_t pending_cap;
    /* T-205: буфер событий crash/respawn/restart до материализации сессии. */
    app_flight_log_pending_event *pending_events;
    size_t pending_event_count;
    size_t pending_event_cap;
    /* T-192: сводка телеметрии АКБ для meta.json. */
    int telemetry_seen;
    float last_vbat_v;
    float last_ibat_a;
    float min_cell_v;
    float last_soc;
    /* T-200: маркеры replay источника (CSV-комментарии и meta.json). */
    int replay;
    char replay_of[1300];
    char replay_session[64];
    char replay_backend[32];
    char replay_source_commit[64];
    char replay_source_sha256[65];
    char replay_source_meta_sha256[65];
    char replay_source_preset[1024];
    char replay_source_level[1024];
    char replay_end_reason[32];
    uint64_t replay_duration_ms;
    int replay_source_autotest;
    int replay_source_segments;
    char replay_source_segment_sha256[APP_FLIGHT_LOG_MAX_SEGMENTS][65];
    int p_replay;
    char p_replay_of[1300];
    char p_replay_session[64];
    char p_replay_backend[32];
    char p_replay_source_commit[64];
    char p_replay_source_sha256[65];
    char p_replay_source_meta_sha256[65];
    char p_replay_source_preset[1024];
    char p_replay_source_level[1024];
    char p_replay_end_reason[32];
    uint64_t p_replay_duration_ms;
    int p_replay_source_autotest;
    int p_replay_source_segments;
    char p_replay_source_segment_sha256[APP_FLIGHT_LOG_MAX_SEGMENTS][65];
} app_flight_log;

void app_flight_log_cfg_init(app_flight_log_cfg *cfg);
void app_flight_log_init(app_flight_log *fl, const app_flight_log_cfg *cfg);

int app_flight_log_session_begin(app_flight_log *fl, const app_flight_log_info *info);
int app_flight_log_segment_begin(app_flight_log *fl, const app_flight_log_row *initial_row);
int app_flight_log_sample(app_flight_log *fl, const app_flight_log_row *row);
void app_flight_log_event(app_flight_log *fl, const char *name, const char *detail);
void app_flight_log_segment_end(app_flight_log *fl, const char *reason);
void app_flight_log_close(app_flight_log *fl);

/* T-182: полёт = ARM -> DISARM; папка YYYYMMDD-hhmmss на полёт, порог min_flight_ms. */
int app_flight_log_flight_begin(app_flight_log *fl, const app_flight_log_info *info,
                                const app_flight_log_row *first_row);
int app_flight_log_flight_sample(app_flight_log *fl, const app_flight_log_row *row);
int app_flight_log_flight_end(app_flight_log *fl, uint64_t end_ms, const char *reason);
int app_flight_log_flight_restart(app_flight_log *fl, uint64_t end_ms);
void app_flight_log_flight_discard(app_flight_log *fl, const char *reason);
int app_flight_log_flight_is_open(const app_flight_log *fl);
int app_flight_log_flight_is_saved(const app_flight_log *fl);

int app_flight_log_segment_is_open(const app_flight_log *fl);
int app_flight_log_get_session_dir(const app_flight_log *fl, char *out, size_t cap);
uint64_t app_flight_log_now_epoch_ms(void);
void app_flight_log_format_utc(uint64_t epoch_ms, char *out, size_t cap);
int app_flight_log_rate_valid(int rate_hz);

#ifdef __cplusplus
}
#endif

#endif /* APP_FLIGHT_LOG_H */

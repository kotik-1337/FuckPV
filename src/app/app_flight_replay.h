/* app_flight_replay.h — T-200: разбор ручного BF-лога (flight.csv + meta.json)
 * для автоматического replay RC-каналов AETR в cleanroom.
 *
 * Модуль только читает исходный лог (read-only): разбирает метаданные,
 * комментарии/колонки CSV, хранит таймлайн RC (t_ms -> rc_a/e/t/r + armed) и
 * считает SHA-256 исходного flight.csv/meta.json для маркировки CR-лога как
 * replay. Гироскоп/моторы/статус исходного лога не используются как входы.
 *
 * // thread: main/init (не тик физики)  // deterministic: read-only
 */
#ifndef APP_FLIGHT_REPLAY_H
#define APP_FLIGHT_REPLAY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define APP_FLIGHT_REPLAY_PATH_MAX 1200
#define APP_FLIGHT_REPLAY_COL_MAX 1024
#define APP_FLIGHT_REPLAY_MAX_SEGMENTS 64

typedef struct {
    uint32_t t_ms;
    uint16_t rc_a;
    uint16_t rc_e;
    uint16_t rc_t;
    uint16_t rc_r;
    uint8_t armed;
} app_flight_replay_sample;

/* T-212: один сегмент multi-segment сессии (flight.csv, flight_2.csv, ...). */
typedef struct {
    char csv_path[APP_FLIGHT_REPLAY_PATH_MAX];
    char csv_name[32];
    char sha256[65];
    uint64_t rows;
    uint64_t base_ms;     /* t_ms первой строки сегмента */
    uint64_t last_ms;     /* t_ms последней строки сегмента */
    uint64_t duration_ms; /* last_ms - base_ms (фактический span данных) */
    char end_reason[32];  /* reason из event=end сегмента (или meta для последнего) */
    int has_pause;
    int has_initial_soc;
    int has_initial_vbat;
    int has_initial_ibat;
    int has_initial_cell_v_min;
    float initial_soc;
    float initial_vbat_v;
    float initial_ibat_a;
    float initial_cell_v_min_v;
    app_flight_replay_sample *samples;
    size_t sample_count;
    size_t sample_cap;
} app_flight_replay_segment;

typedef struct {
    char source_dir[APP_FLIGHT_REPLAY_PATH_MAX];
    char source_csv[APP_FLIGHT_REPLAY_PATH_MAX];
    char meta_path[APP_FLIGHT_REPLAY_PATH_MAX];
    char session_local[64];
    char backend[32];
    char source_preset[APP_FLIGHT_REPLAY_COL_MAX];
    char source_level[APP_FLIGHT_REPLAY_COL_MAX];
    char source_git_commit[64];
    char source_end_reason[32];
    char source_sha256[65];
    char source_meta_sha256[65];
    uint64_t seed;
    uint64_t duration_ms;   /* T-212: сумма duration_ms сегментов (совместимо для 1 сегмента) */
    uint64_t duration_ms_total;
    uint64_t last_ms;       /* последний t_ms последнего сегмента */
    uint64_t rows;          /* суммаренное число RC-строк всех сегментов */
    int sample_rate_hz;
    int source_autotest;
    int has_pause;
    int have_meta;
    /* T-207: начальное состояние АКБ из первой строки flight.csv (t=0/ARM).
     * meta.json хранит ПОСЛЕДНИЕ значения сессии, поэтому источник старта —
     * только первая строка данных. Флаги показывают, какие колонки валидны. */
    int has_initial_soc;
    int has_initial_vbat;
    int has_initial_ibat;
    int has_initial_cell_v_min;
    float initial_soc;          /* 0..1 */
    float initial_vbat_v;       /* В, сборка */
    float initial_ibat_a;       /* А, ток разряда */
    float initial_cell_v_min_v; /* В, ячейка */
    /* T-212: сегменты в порядке flight.csv, flight_2.csv, ... */
    int segment_count;
    app_flight_replay_segment *segments;
    /* Совместимость single-segment: алиас samples сегмента 0 (не освобождать отдельно). */
    app_flight_replay_sample *samples;
    size_t sample_count;
    size_t sample_cap;
} app_flight_replay;

/* Загрузить источник replay: путь к flight.csv или к каталогу сессии
 * (внутри — flight.csv и, если есть, meta.json). Возвращает 0 при успехе;
 * при ошибке — -1 и текст в err. Исходные файлы не изменяются. */
int app_flight_replay_load(app_flight_replay *rp, const char *path, char *err, size_t err_cap);
void app_flight_replay_free(app_flight_replay *rp);

/* Последняя RC-строка с t_ms <= запрошенного (NULL до первой строки).
 * Совместимость: для multi-segment это таймлайн первого сегмента; для воспроизведения
 * сегмента используйте app_flight_replay_at_segment(). */
const app_flight_replay_sample *app_flight_replay_at(const app_flight_replay *rp, uint64_t t_ms);

/* T-212: доступ к сегментам multi-segment сессии. */
const app_flight_replay_segment *app_flight_replay_segment_at(const app_flight_replay *rp,
                                                              int segment_index);
const app_flight_replay_sample *app_flight_replay_at_segment(const app_flight_replay *rp,
                                                             int segment_index, uint64_t t_ms);

/* Сопоставить путь ресурса из BF-лога (например
 * ".../betaflight/presets/drone_5_racing.json" или ".../levels/bando/bando.mtlvl")
 * с ресурсом в каталоге данных CR: "presets/<basename>" либо относительный
 * хвост после "presets/"/"levels/" (levels/bando/bando.mtlvl). Возвращает 1. */
int app_flight_replay_resolve_asset(const char *source_path, const char *asset_dir, char *out,
                                    size_t cap);

/* SHA-256 файла/буфера в hex (64 символа + NUL). Возвращает 0 при успехе. */
int app_flight_replay_sha256_file(const char *path, char out_hex[65]);
int app_flight_replay_sha256_buf(const void *data, size_t len, char out_hex[65]);

/* T-208/T-212: контракт сравнения статуса FC в логах BF<->CR.
 * В CSV-колонке status пишутся сырые fc_status_flags:
 *   0x01 ARMED, 0x04 BLACKBOX_ACTIVE, 0x08 BLACKBOX_FULL,
 *   0x10 MSP_CONNECTED, 0x80 GYRO_OVERFLOW (см. include/mt_api/fc_sitl.h).
 * BF-бэкенд может выставлять capability-биты 0x04/0x10 (legacy база 0x15,
 * overflow 0x95), cleanroom — нет (база 0x01); новые BF-логи после T-212
 * пишут и 0x00/0x01/0x80/0x81 (disarmed+overflow 0x80/0x90) без legacy
 * 0x15/0x95. Поэтому для паритета сравниваются только общие биты
 * ARMED|GYRO_OVERFLOW (normalize = status & 0x81), а overflow определяется
 * битом 0x80 (literal 0x95 у legacy BF и 0x81/0x80 у CR эквивалентны и НЕ
 * маскируют реальное переполнение); literal 0x95 не требуется. */
#define APP_FLIGHT_REPLAY_STATUS_NORMALIZED_MASK 0x81u
uint32_t app_flight_replay_status_normalize(uint32_t status_flags);
int app_flight_replay_status_has_overflow(uint32_t status_flags);
/* 1, если нормализованные статусы эквивалентны (ARMED и GYRO_OVERFLOW совпали);
 * capability-биты BLACKBOX/MSP игнорируются. */
int app_flight_replay_status_equivalent(uint32_t a, uint32_t b);

#ifdef __cplusplus
}
#endif

#endif /* APP_FLIGHT_REPLAY_H */

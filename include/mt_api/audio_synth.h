/* mt_api/audio_synth.h — процедурный аудио-синтезатор (Agent 07).
 *
 * Финальный путь в дереве: include/mt_api/audio_synth.h.
 * Расширяет INTERFACES_BASELINE.md §8 (append-only): имена и семантика as_init,
 * as_shutdown, as_push_telemetry, as_render сохранены. as_config/as_stats расширены
 * полями из api_contracts.md Agent 01 (§13) и добавленными в конец.
 *
 * Версия заголовка: AS_API_VERSION 0x0140 (v1.4, T-006-esc_simulation_bluejay) —
 * append-only расширения поверх v1.3 (T-266, ADR-050): новые типы as_event.type
 * AS_EVENT_BEEP_1..5, AS_EVENT_SIGNAL_LOST, AS_EVENT_MOTOR_STALLED (значения
 * 1..5 и размеры/валидация структур не изменены).
 *   - v1.3: независимый от профиля качества пользовательский per-layer oversampling;
 *   - v1.2: as_drone_desc.prop_gain (0 => 1.0, 0..10) и beep_source;
 *   - v1.1: as_telemetry.thrust_n[4]/v_ax_m_s[4], as_drone_desc (melody[128] и др.),
 *     as_event + as_push_event, as_config.flags, as_stats dropped_events/events_processed;
 * Детали v1.1..v1.3 (T-254/T-261/T-266, ADR-049/050):
 *   - v1.1: as_telemetry.thrust_n[4]/v_ax_m_s[4] (96 -> 128 байт); as_drone_desc
 *     (prop_pitch_m, beep_firmware, beep_strength, startup_beep_enable,
 *     beacon_enable, beacon_delay_s, melody[128]; 208 -> 348 байт); as_event +
 *     as_push_event; as_config.flags DISABLE_BEEP/DISABLE_POSTFX; as_set_profile;
 *     as_stats dropped_events/events_processed (56 -> 72 байт);
 *   - v1.2: as_drone_desc.prop_gain (0 => 1.0, 0..10) и beep_source
 *     (AS_BEEP_SOURCE_SYNTH=0 / AS_BEEP_SOURCE_FIRMWARE=1) в конец после melody[128]
 *     (348 -> 356 байт; legacy 208/348 принимаются с дефолтами);
 *     AS_BEEP_PCM_RING_FRAMES 32768u и as_push_beep_pcm() — SPSC-кольцо моно PCM
 *     48 кГц статической памяти для прошивки моторов (без аллокаций);
 *   - v1.3: независимый от профиля качества пользовательский per-layer
 *     oversampling: AS_OVERSAMPLING_* и as_set_oversampling()/as_get_oversampling()
 *     (глобальный MT_API_VERSION не меняется; размеры структур не меняются).
 * Глобальный MT_API_VERSION (mt_types.h) не меняется (0x0120); версии заголовка
 * v1.1/v1.2/v1.3 — append-only расширения конкретного заголовка, совместимые с
 * прежними полями/именами/порядком.
 *
 * Инварианты:
 *  - Симуляция (sim-поток) только ПИШЕТ: as_push_telemetry() (seqlock-снапшот последнего
 *    значения), as_push_impact() и as_push_event() (SPSC-кольца). Аудио-поток только ЧИТАЕТ.
 *    Обратных вызовов в симуляцию нет.
 *  - В as_render() запрещены: аллокации, блокировки, syscall, libm (sinf/cosf/expf/...).
 *    Разрешены только float32 (+,-,*,/), sqrtf, таблица синусов (генерируется в as_init
 *    через mt_sin из core_math), mt_sin/mt_cos/mt_exp из core_math на границе блока.
 *  - Все параметры синтеза (частоты, коэффициенты) обновляются на блок (control rate
 *    48000/block_frames ≈ 187.5 Гц), генераторы используют целочисленные фазовые
 *    аккумуляторы (uint32) — бит-в-бит одинаковый выход при одинаковой входной
 *    последовательности телеметрии/ударов/событий и одинаковом as_drone_desc.
 *  - as_telemetry: только float32 (и uint64 tick как диагностический ярлык; в синтезе
 *    не участвует). Все поля — POD, без указателей.
 *  - Память: статический синглтон (без кучи); инициализируется в as_init(), состояние
 *    сбрасывается в as_shutdown(). 0 аллокаций в as_init/as_render/тике.
 *  - struct_size: для структур с этим полем валидируется явно (см. каждую функцию);
 *    поддерживаемые legacy-размеры перечислены в комментариях к полям/функциям.
 *    Атомарные операции инкапсулированы в реализации (публичный заголовок не требует
 *    <stdatomic.h>).
 */
#ifndef MT_API_AUDIO_SYNTH_H
#define MT_API_AUDIO_SYNTH_H

#include "mt_api/mt_types.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------- */
/* Константы                                                                  */
/* ------------------------------------------------------------------------- */
#define AS_API_VERSION          0x0140u /* v1.4: append-only ESC event types T-006 */
#define AS_SAMPLE_RATE_DEFAULT  48000u
#define AS_BLOCK_FRAMES_DEFAULT 256u   /* 5.33 мс; допустимо 256..512 (512 = 10.67 мс) */
#define AS_MOTORS               4u
#define AS_FRAME_MODES_MAX      6u
#define AS_MAX_VOICES_DEFAULT   64u
#define AS_IMPACT_QUEUE_CAP     16u    /*SPSC-кольцо событий удара, степень двойки */
#define AS_EVENT_QUEUE_CAP      16u    /* v1.1: SPSC-очередь событий, степень двойки */
#define AS_BEEP_QUEUE_CAP       8u     /* SPSC-очередь/почтовый ящик бипера; последняя команда
                                          перекрывает предыдущую (монофонический голос) */
#define AS_BEEP_MELODY_BYTES    128u   /* v1.1: Bluejay-блоб мелодии (4 метаданных + 62 пары) */
#define AS_BEEP_PCM_RING_FRAMES 32768u /* v1.2: SPSC-кольцо моно PCM 48 кГц (~683 мс) */
#define AS_MIC_RING_FRAMES      65536u /*~1.37 с стерео 48 кГц для виртуального микрофона */
#define AS_TELEMETRY_TIMEOUT_MS 500u   /*старше => плавное затухание (underrun) */

typedef enum {
    AS_PROFILE_LOW    = 0, /* WASM/слабый CPU: 2 партиала, без свиста, 3 моды, блок 512 */
    AS_PROFILE_MEDIUM = 1, /* desktop default: 3 партиала, свист, 6 мод, блок 256 */
    AS_PROFILE_HIGH   = 2, /* 5 партиалов, 6 мод, доп. тембровые фильтры */
    AS_PROFILE_AUTO   = 0xFF /* v1.1: авто — MEDIUM на desktop, LOW в WASM (__EMSCRIPTEN__) */
} as_profile;

/* v1.3 (append-only, ADR-050): независимый от качества per-layer oversampling
 * синтезных слоёв. 0 = Auto (как раньше: Low x2 / Medium x4 / High x8; профиль
 * разрешается ядром), 2/4/8 — явный фиксированный фактор. x1 остаётся только
 * внутренним тестовым hook (алиасинг), поэтому в публичный API не входит. */
#define AS_OVERSAMPLING_AUTO 0u
#define AS_OVERSAMPLING_X2   2u
#define AS_OVERSAMPLING_X4   4u
#define AS_OVERSAMPLING_X8   8u

/* as_config.flags */
#define AS_FLAG_MUTED           0x0001u /* полная тишина (reset без шума) */
#define AS_FLAG_DISABLE_WIND    0x0002u /* тесты спектра: отключить ветер */
#define AS_FLAG_DISABLE_WHISTLE 0x0004u /* тесты: отключить свист */
#define AS_FLAG_DISABLE_MODAL   0x0008u /* тесты: отключить моды рамы */
#define AS_FLAG_DISABLE_NOISE   0x0010u /* тесты: отключить все шумовые голоса */
#define AS_FLAG_NO_SMOOTHING    0x0020u /* тесты: без сглаживания параметров на блоке */
#define AS_FLAG_FORCE_MONO      0x0040u /* рендер в 1 канал, даже если запрошено 2 */
#define AS_FLAG_DISABLE_BEEP    0x0080u /* v1.1: отключить событийные писки и бипер */
#define AS_FLAG_DISABLE_POSTFX  0x0100u /* v1.1: тесты/отладка: обойти постобработку
                                           (в T-254 — DC-block и мягкий лимитер) */

/* as_drone_desc.beep_firmware (v1.1) */
#define AS_BEEP_FIRMWARE_NONE     0u /* без писков ESC */
#define AS_BEEP_FIRMWARE_BLHELI_S 1u /* BLHeli_S: f1..f4 = 835.6/972.0/1107.5/1220.9 Гц */
#define AS_BEEP_FIRMWARE_BLUEJAY  2u /* Bluejay: мелодия по умолчанию 492.4..983.0 Гц */
#define AS_BEEP_FIRMWARE_AM32     3u /* AM32 (данные; синтез — T-256) */
#define AS_BEEP_FIRMWARE_CUSTOM   4u /* пользовательский блоб melody[128] */

/* as_drone_desc.beep_source (v1.2) */
#define AS_BEEP_SOURCE_SYNTH     0u /* встроенный синтез ESC-событий (дефолт) */
#define AS_BEEP_SOURCE_FIRMWARE  1u /* внешние PCM-сэмплы через as_push_beep_pcm() */

/* as_event.type (v1.1) */
#define AS_EVENT_STARTUP 1u /* подключение аккумулятора / старт сцены: стартовые писки ESC */
#define AS_EVENT_ARM     2u /* арм: короткие писки arm */
#define AS_EVENT_DISARM  3u /* disarm: короткие писки disarm */
#define AS_EVENT_BEACON  4u /* маяк (по событию/таймеру тиков) */
#define AS_EVENT_RESPAWN 5u /* респавн: сброс фаз и fade-in без клика */
/* v1.4 (T-006-esc_simulation_bluejay, append-only): реальные события ESC Bluejay.
 * Старые значения 1..5 не изменены; as_event/struct_size прежние. */
#define AS_EVENT_BEEP_1       6u  /* CMD_BEEP1 (DShot 1): тон f1 Bluejay/BLHeli_S */
#define AS_EVENT_BEEP_2       7u  /* CMD_BEEP2: тон f2 */
#define AS_EVENT_BEEP_3       8u  /* CMD_BEEP3: тон f3 */
#define AS_EVENT_BEEP_4       9u  /* CMD_BEEP4: тон f4 */
#define AS_EVENT_BEEP_5       10u /* CMD_BEEP5: тон f5 */
#define AS_EVENT_SIGNAL_LOST  11u /* потеря DShot-сигнала: f1,f2,f3 */
#define AS_EVENT_MOTOR_STALLED 12u /* мотор заглох: f3,f2,f1 */
#define AS_EVENT_TYPE_LAST    12u /* последний допустимый as_event.type */

/* as_mic_config.source */
#define AS_MIC_SOURCE_POST_LIMITER 0u /* после мастера/лимитера (то, что слышно) */

/* ------------------------------------------------------------------------- */
/* Телеметрия и события                                                       */
/* ------------------------------------------------------------------------- */

/* Префикс полей — INTERFACES_BASELINE §8; расширения — после. 128 байт (v1.1).
 * Примечание: у as_telemetry нет struct_size (базовый POD-контракт); приложение и
 * синтезатор компилируются с одной версией заголовка (AS_API_VERSION). Поля
 * thrust_n/v_ax_m_s добавлены строго в конец (смещение 96). */
typedef struct {
    float rpm[AS_MOTORS];    /* механические об/мин, 0..40000 (знак допустим, модуль) */
    float cmd[AS_MOTORS];    /* 0..1 команда на мотор */
    float airspeed_m_s;      /* 0..80 м/с */
    float vbat_v, ibat_a;    /* напряжение 0..30 В, ток 0..200 А (для тембра просадки) */
    float wind_gain;         /* 0..2 множитель ветра (0 — безветрие) */
    float contact;           /* 0..1: 1 = устойчивое касание/скрейп */
    /* --- extensions v1 (append-only) --- */
    uint32_t _pad0;          /* явный padding для выравнивания tick до 8 */
    mt_tick_t tick;          /* диагностический ярлык; в синтезе НЕ используется */
    float gyro_body[3];      /* rad/s FRD; для лёгкой модуляции свиста/ветра */
    uint32_t contact_flags;  /* биты касаний (cp_state.contact_flags), справочно */
    float ambient;           /* 0..1 уровень фонового шума (0 => выкл) */
    float _reserved[3];      /* 0; зарезервировано */
    /* --- extensions v1.1 (append-only, ADR-048, T-254) --- */
    float thrust_n[AS_MOTORS];  /* тяга i-го мотора, Н (0..50); 0 => неизвестно */
    float v_ax_m_s[AS_MOTORS];  /* осевая скорость потока на диске, м/с (0 => неизвестно) */
} as_telemetry;

/* Событие удара/касания (одноразовый импульс). 32 байта. */
typedef struct {
    mt_tick_t tick;          /* тик симуляции, когда произошёл удар */
    float strength;          /* 0..1 сила удара (нормированная скорость сближения) */
    float pos_frd[3];        /* x=forward, y=right, z=down, м — точка удара */
    uint8_t surface;         /* 0 земля, 1 препятствие, 2 пропеллер/трава */
    uint8_t _pad[3];
    uint32_t _pad2;
} as_impact;

/* Событие синтезатора (v1.1, append-only, ADR-048): одноразовое событие
 * startup/arm/disarm/beacon/respawn. 32 байта; _reserved/flags должны быть 0. */
typedef struct {
    mt_tick_t tick;          /* тик симуляции, когда произошло событие */
    uint32_t type;           /* AS_EVENT_* (1..5); 0/неизвестный тип отклоняется */
    uint32_t flags;          /* зарезервировано; 0 */
    float strength;          /* 0..1 (для respawn/beacon: 0 => 1); вне диапазона/NaN
                                санитизируется */
    float _reserved[2];      /* 0; зарезервировано */
    uint32_t _pad;           /* явный padding до 32 байт */
} as_event;

/* Параметры конкретного дрона (константы на полёт). Префикс полей — v1 (208 байт),
 * v1.1 — 348 байт (append-only, ADR-048), v1.2 — 356 байт (append-only, ADR-049).
 * struct_size валидируется явно:
 *   sizeof(as_drone_desc) (356) — полная v1.2-структура;
 *   348 — legacy-префикс v1.1: prop_gain=1.0, beep_source=SYNTH;
 *   208 — legacy-префикс v1: дополнительно дефолты v1.1 (prop_pitch_m=0.11684,
 *         beep_firmware=BLUEJAY, beep_strength=40, startup_beep_enable=1,
 *         beacon_enable=1, beacon_delay_s=600, melody=0/встроенная);
 *   иное — MT_ERR_INVALID. _reserved[3] сохраняет семантику «0» (ненулевое => ошибка).
 * Нулевые значения скалярных полей трактуются как дефолт (см. комментарии), кроме
 * явных выключателей (beep_firmware=0 NONE, startup_beep_enable=0, beacon_enable=0,
 * beep_source=0 SYNTH). */
typedef struct {
    uint32_t struct_size;
    uint8_t  pole_pairs[AS_MOTORS]; /* 7 для 14P (12N14P); 0 => 7 */
    uint8_t  blades[AS_MOTORS];     /* лопастей пропеллера: 3 для 5" триблейд; 0 => 3 */
    uint8_t  pwm_khz[AS_MOTORS];    /* 24 | 48 | 96 (Bluejay); 0 => 24 */
    uint8_t  spin_dir[AS_MOTORS];   /* 0 = CW, 1 = CCW (фаза «гребня» турбулентности) */
    float    rotor_pos_frd[AS_MOTORS][3]; /* FRD, м; по умолчанию (±0.105, ±0.105, 0) */
    float    rpm_max[AS_MOTORS];    /* 40000; 0 => 40000 */
    float    prop_dia_m;            /* 0.127 (5"); 0 => 0.127 */
    uint32_t frame_mode_count;      /* 0..6; 0 => 6 мод по умолчанию */
    float    frame_modes_hz[AS_FRAME_MODES_MAX];   /* {118, 214, 342, 520, 760, 1040} */
    float    frame_modes_q[AS_FRAME_MODES_MAX];    /* {12, 14, 16, 18, 16, 14} */
    float    frame_modes_gain[AS_FRAME_MODES_MAX]; /* {1.0, 0.75, 0.6, 0.45, 0.3, 0.2} */
    float    motor_gain;            /* 1.0 (громкость моторного слоя BLDC/ESC); 0 => 1.0;
                                       диапазон 0..10 (v1.2: не масштабирует пропеллеры) */
    float    wind_gain_coeff;       /* 1/900: g = wind_gain * min(v^2 / 900, 1); 0 => 1/900 */
    float    wind_lp_hz_min;        /* 250 Гц; 0 => 250 */
    float    wind_lp_hz_per_ms;     /* 16 Гц на м/с; 0 => 16 */
    float    whistle_hz_ratio;      /* 2.0 × f_bp_mean; 0 => 2.0 */
    float    whistle_q;             /* 18.0; 0 => 18.0 */
    float    whistle_gain;          /* 0.10; 0 => 0.10 */
    float    esc_gain;              /* 0.05 (амплитуда тона PWM-алиасинга); 0 => 0.05 */
    float    _reserved[3];          /* 0; зарезервировано (не менять семантику) */
    /* --- extensions v1.1 (append-only, ADR-048, T-254) --- */
    float    prop_pitch_m;          /* шаг винта, м (0.0635/0.11684/0.0889/0.1016 —
                                       пресеты 3"/5"/7"); 0 => 0.11684 (5" freestyle) */
    uint8_t  beep_firmware;         /* AS_BEEP_FIRMWARE_* (0 none, 1 BLHeli_S, 2 Bluejay,
                                       3 AM32, 4 custom); legacy-префикс => BLUEJAY */
    uint8_t  beep_strength;         /* 0..255 (Beep_Strength); 0 => 40 */
    uint8_t  startup_beep_enable;   /* 0/1; стартовые писки ESC при AS_EVENT_STARTUP */
    uint8_t  beacon_enable;         /* 0/1; маяк при AS_EVENT_BEACON */
    float    beacon_delay_s;        /* задержка маяка, с (по умолчанию 600 = 10 мин);
                                       0 => 600; отрицательное => ошибка */
    uint8_t  melody[AS_BEEP_MELODY_BYTES]; /* Bluejay-блоб (4 метаданных + 62 пары
                                       Temp4/Temp3); все 0 => встроенная мелодия;
                                       применяется для BLUEJAY/CUSTOM (T-256) */
    /* --- extensions v1.2 (append-only, ADR-049, T-261) --- */
    float    prop_gain;             /* громкость пропеллерного слоя (BPF/supersaw/аэро-шум/
                                       whistle/prop-wash); 0 => 1.0; диапазон 0..10 (как
                                       motor_gain); НЕ масштабирует моторный слой/ветер */
    uint32_t beep_source;           /* AS_BEEP_SOURCE_SYNTH (0, дефолт) или
                                       AS_BEEP_SOURCE_FIRMWARE (1); иное => MT_ERR_INVALID */
} as_drone_desc;

/* Префикс полей — api_contracts.md Agent 01 §13; расширения — после.
 * struct_size должен быть равен sizeof(as_config) (40 байт). */
typedef struct {
    uint32_t struct_size;
    uint32_t sample_rate;    /* 48000; аргумент as_init перекрывает, если != 0 */
    uint32_t max_voices;     /* 64 (0 => 64; допустимо 1..64) */
    float    master_gain;    /* 0.8 (0..1.5) */
    /* --- extensions v1 --- */
    uint8_t  profile;        /* as_profile; AS_PROFILE_AUTO (0xFF) => MEDIUM (WASM: LOW) */
    uint8_t  channels;       /* 1 или 2 (по умолчанию 2) */
    uint16_t block_frames;   /* 256 (допустимо 256..512, кратно 32); 0 => по профилю
                                (LOW 512, MEDIUM/HIGH 256) */
    uint32_t flags;          /* AS_FLAG_* (неизвестные биты => ошибка) */
    float    limiter_ceiling;/* 0.89 (~ -1 dBFS); 0 => 0.89; допустимо 0.1..1.0 */
    float    _reserved[3];   /* 0; зарезервировано (ненулевое => ошибка) */
} as_config;

/* as_stats: struct_size = sizeof(as_stats) (72, v1.1) или legacy 56 (v1). В as_get_stats
 * additionally допускается struct_size == 0 (считается текущим, заполняется 72).
 * Неизвестный размер => out не изменяется. */
typedef struct {
    uint32_t struct_size;
    uint32_t active_voices;  /* голосов активно на последнем блоке */
    float    cpu_load;       /* 0..1: EMA времени as_render / бюджета блока (T-254: 0.0,
                                замер wall-clock — внешним harness до T-258) */
    uint32_t underruns;      /* блоков, где seq снапшота не менялся > 500 мс (по счёту
                                блоков, без часов) => выход плавно затухает в 0 */
    /* --- extensions v1 --- */
    uint64_t blocks_rendered;
    uint64_t seqlock_retries;
    uint64_t dropped_impacts;
    float    peak_abs;       /* максимальный |sample| после лимитера */
    float    max_block_us;   /* максимальное время рендера блока, мкс (T-254: 0.0) */
    uint32_t limiter_blocks; /* блоков со срабатыванием мягкого лимитера */
    uint32_t _pad;
    /* --- extensions v1.1 (append-only, ADR-048, T-254) --- */
    uint64_t dropped_events;   /* события, отклонённые очередью (переполнение/невалидные) */
    uint64_t events_processed; /* события, обработанные аудио-потоком */
} as_stats;

/* as_mic_config (12 байт). struct_size должен быть sizeof(as_mic_config); sample_rate
 * должен совпадать с активным (48000); channels 1|2; source POST_LIMITER; _pad = 0. */
typedef struct {
    uint32_t struct_size;
    uint32_t sample_rate;    /* должен совпадать с as_init */
    uint8_t  channels;       /* 1 или 2 */
    uint8_t  source;         /* AS_MIC_SOURCE_POST_LIMITER */
    uint16_t _pad;
} as_mic_config;

/* ------------------------------------------------------------------------- */
/* API                                                                        */
/* ------------------------------------------------------------------------- */

/* Инициализация синглтона синтезатора. cfg == NULL => дефолты (AS_PROFILE_AUTO,
 * 48000, 64, master_gain 0.8, channels 2, block_frames по профилю, limiter 0.89,
 * дескриптор дрона по умолчанию с Bluejay-писками). Повторный вызов переинициализирует
 * состояние детерминированно (как после as_shutdown + as_init).
 * sample_rate != 0 перекрывает cfg->sample_rate; max_voices != 0 перекрывает cfg.
 * Контракт: только 48000 Гц (иное => MT_ERR_INVALID), block_frames 256..512 кратно 32,
 * channels 1|2, profile LOW|MEDIUM|HIGH|AUTO, flags только известные биты, _reserved = 0,
 * struct_size == sizeof(as_config) (40). Создаёт таблицу синусов (1024 + 1 запись,
 * mt_sin), инициализирует статический синглтон (куча не используется) и фиксированные
 * PRNG-сиды.
 * thread: main (до старта аудио-потока). owns: внутренний синглтон.
 * deterministic: да (таблица и коэффициенты одинаковы на всех платформах; AUTO зависит
 * от платформы: MEDIUM на desktop, LOW в WASM/__EMSCRIPTEN__).
 * Возвращает MT_OK (0) при успехе, MT_ERR_* (>0, mt_status) при ошибке. 0 аллокаций. */
int as_init(const as_config* cfg, uint32_t sample_rate, uint32_t max_voices);

/* Останавливает синтезатор и сбрасывает статическое состояние (вызывать после остановки
 * аудио-устройства). thread: main. deterministic: n/a. */
void as_shutdown(void);

/* Устанавливает описание дрона (копируется в двойной буфер; применяется на границе
 * следующего блока). Валидирует struct_size (sizeof(as_drone_desc)=356, legacy 348 или
 * legacy 208), _reserved=0, диапазоны (частоты мод 0 < f < 0.45*Fs, Q 1..64, конечность
 * значений, pwm 24|48|96, spin_dir 0|1, beep_firmware 0..4, beep_source 0|1, булевы 0|1,
 * prop_pitch/beacon_delay >= 0, motor_gain/prop_gain 0..10 и т.п.). Нулевые скаляры
 * получают дефолты (см. as_drone_desc); legacy 348 заполняет prop_gain=1.0 и
 * beep_source=SYNTH; legacy 208 дополнительно заполняет поля v1.1 дефолтами (Bluejay,
 * сила 40, старт/маяк вкл, задержка 600 с).
 * thread: main. deterministic: да (входит в конфиг).
 * Возвращает MT_OK (0) или MT_ERR_INVALID/MT_ERR_CONFIG (>0). */
int as_set_drone_desc(const as_drone_desc* d);

/* v1.1 (append-only, ADR-048): атомарная смена профиля сложности; применяется на
 * границе следующего блока. Допустимо AS_PROFILE_LOW|MEDIUM|HIGH|AUTO (0xFF).
 * thread: any. deterministic: да. Возвращает MT_OK (0) или MT_ERR_INVALID (>0). */
int as_set_profile(as_profile profile);

/* v1.3 (append-only, ADR-050): независимый от профиля per-layer oversampling.
 * factor: AS_OVERSAMPLING_AUTO (0 — по профилю как раньше), X2/X4/X8 (2/4/8).
 * Иное значение (включая x1) => MT_ERR_INVALID. Применяется на границе
 * следующего блока; active event/beep-голоса масштабируются детерминированно.
 * thread: any. deterministic: да. Возвращает MT_OK (0) или MT_ERR_INVALID. */
int as_set_oversampling(uint32_t factor);

/* v1.3 (append-only, ADR-050): фактически применённый (на последнем блоке)
 * фактор per-layer oversampling: 2/4/8 (0 до init). thread: any. */
uint32_t as_get_oversampling(void);

/* Публикация последнего снапшота телеметрии (seqlock: нечётный seq = запись).
 * Вызывается из тика симуляции (или реже); не блокирует, не аллоцирует, ~40 нс.
 * Промежуточные значения НЕ буферизуются: аудио читает последнее (устойчиво к
 * пропускам, т.к. аудио-поток всё равно читает 187.5 раз/с). Копируется весь
 * as_telemetry (128 байт, v1.1).
 * thread: sim-поток (единственный писатель). deterministic: да (вход для тестов).
 * 0 аллокаций. */
void as_push_telemetry(const as_telemetry* t);

/* Публикация события удара/касания в SPSC-кольцо (16 записей). Не блокирует;
 * при полном кольце теряет НОВОЕ событие и инкрементит dropped_impacts.
 * thread: sim-поток. deterministic: да (порядок событий = порядок вызовов).
 * 0 аллокаций. */
void as_push_impact(const as_impact* ev);

/* v1.1 (append-only, ADR-048): публикация события startup/arm/disarm/beacon/respawn в
 * SPSC-очередь (AS_EVENT_QUEUE_CAP = 16). Не блокирует; при полном кольце или
 * невалидном событии (тип не 1..5, flags != 0, _reserved != 0, strength не конечен)
 * новое событие отклоняется и инкрементится dropped_events (в as_stats). Strength
 * санитизируется в [0,1] (0 => 1 для respawn/beacon).
 * thread: sim-поток (единственный писатель). deterministic: да (порядок = порядок
 * вызовов). 0 аллокаций. */
void as_push_event(const as_event* ev);

/* Рендер звука: interleaved float32 [frames][channels], channels 1 или 2.
 * Только 48 кГц. Вызывается аудио-потоком (mt_audio_device render-callback) блоками
 * 256..512; поддерживает любые frames (внутренняя нарезка по block_frames; frames=0
 * или channels вне 1..2 — безопасный no-op). AS_FLAG_FORCE_MONO или as_config.channels=1
 * дают моно-выход.
 * В начале каждого блока: seqlock-чтение снапшота (до 4 попыток; при неудаче —
 * предыдущий), применение as_reset/profile/desc на границе блока, drain кольца ударов,
 * очереди событий (до 4 записей) и последней команды бипера, обновление параметров
 * голосов и коэффициентов фильтров, сглаживание (одно-полюсное, alpha=0.35 на блок;
 * AS_FLAG_NO_SMOOTHING => alpha=1) rpm/cmd/airspeed/contact/wind_gain/...; при
 * устаревании телеметрии > AS_TELEMETRY_TIMEOUT_MS (по счёту блоков, без часов) —
 * underruns++ и плавное затухание к 0 (alpha=0.1). Далее — пофреймовый рендер голосов,
 * сумма, DC-block, мягкий лимитер (пик <= limiter_ceiling), master_gain/mute (плавно,
 * ~10–15 мс), clamp к ceiling, запись в выход и (если включён микрофон) в кольцо
 * микрофона. AS_FLAG_DISABLE_POSTFX обходит DC-block и лимитер (тесты голосов).
 * T-254: базовая детерминированная генерация (4 ротора: BPF-гармоники по профилю +
 * f_e + шум, beep-голос, impact-огухание, respawn fade-in); полная модель слоёв и
 * стартовых последовательностей — T-256/T-257.
 * thread: audio (единственный потребитель). owns: пишет out; out не должен алиасить
 * внутренние буферы. deterministic: да для одинаковой последовательности вызовов
 * as_push_telemetry/as_push_impact/as_push_event с одинаковыми границами блоков и
 * одинаковых параметров. 0 аллокаций, без блокировок и libm. */
void as_render(float* interleaved_out, uint32_t frames, uint32_t channels);

/* Управление громкостью/паузой/сбросом. Потокобезопасны (атомарные переменные,
 * применяются на границе блока). thread: any.
 * as_set_muted(1) — плавное затухание (~10–15 мс) и тишина; as_reset() сбрасывает
 * состояние голосов/фаз/PRNG/фильтров/счётчиков к детерминированному началу
 * (вызывать при остановленном рендере или из main при as_set_muted(1), иначе —
 * применяется на границе следующего блока по флагу; снапшот телеметрии сохраняется). */
void  as_set_master_gain(float gain);       /* 0..1.5 (клампится/санитизируется), атомарно */
float as_get_master_gain(void);             /* последнее установленное значение */
void  as_set_muted(uint8_t muted);          /* 0/1; ненулевое => mute */
void  as_reset(void);                       /* сброс состояния к начальному (детерм.) */

/* Короткий звуковой сигнал (бипер: arm, low battery, menu). Очередь/почтовый ящик SPSC
 * (AS_BEEP_QUEUE_CAP = 8, последняя команда перекрывает предыдущую; монофонический
 * голос). freq_hz: 500..6000; duration_ms: 10..2000 (клампятся в диапазон).
 * v1.2: FC buzzer остаётся встроенным при любом beep_source.
 * thread: sim/main. 0 аллокаций. */
void as_trigger_beeper(uint16_t freq_hz, uint16_t duration_ms);

/* v1.2 (append-only, ADR-049, T-261): публикация моно PCM-сэмплов прошивки моторов
 * (48 кГц) в статическое SPSC-кольцо AS_BEEP_PCM_RING_FRAMES фреймов (~683 мс).
 * Единственный производитель — sim/any-поток; потребитель — аудио-поток в as_render.
 * Не блокирует и не аллоцирует. Значения санитизируются (NaN/±Inf => 0) и клампятся
 * в [-1, 1]. Возвращает число принятых фреймов; при переполнении новые фреймы
 * теряются (принимается столько, сколько помещается). Звучание PCM — только при
 * as_drone_desc.beep_source == AS_BEEP_SOURCE_FIRMWARE: сэмплы подаются в event-шину
 * с gain clamp(beep_strength/40, 0..2) и с учётом AS_FLAG_DISABLE_BEEP; встроенные
 * ESC-события при этом не синтезируются (состояние disarm/auto-beacon обновляется),
 * FC buzzer as_trigger_beeper остаётся встроенным. При SYNTH кольцо не звучит.
 * as_init/as_reset/respawn очищают кольцо детерминированно.
 * thread: sim/any (единственный производитель). deterministic: да.
 * 0 аллокаций. */
uint32_t as_push_beep_pcm(const float* samples, uint32_t frames);

/* Неблокирующая согласованная копия последнего снапшота телеметрии (для UI/тестов).
 * thread: any. 1 = скопировано, 0 = не удалось за 4 попытки (out не изменён). */
int as_peek_telemetry(as_telemetry* out);

/* Снимок статистики (атомарные поля + консистентные значения последнего блока).
 * struct_size: 0 (заполняется 72), sizeof(as_stats) (72) или legacy 56 (заполняются
 * только поля v1, размер остаётся 56); иной размер => out не изменяется.
 * thread: any. 0 аллокаций. */
void as_get_stats(as_stats* out);

/* --- Виртуальный «микрофон» для записи -------------------------------------
 * Включает ответвление выхода (post-limiter, после master/mute — то, что слышно) в
 * SPSC-кольцо AS_MIC_RING_FRAMES фреймов. Потребитель (WAV-писатель/тест) вызывает
 * as_mic_read() из своего потока. Один производитель (audio) — один потребитель.
 * as_mic_enable: thread main, до старта рендера (или при muted). Проверяет
 * struct_size == sizeof(as_mic_config), sample_rate == 48000, channels 1|2,
 * source == AS_MIC_SOURCE_POST_LIMITER, _pad == 0; возвращает MT_OK или MT_ERR_*.
 * as_mic_disable: any; после вызова as_mic_read() вернёт 0.
 * as_mic_read: any (единственный потребитель), неблокирующий; возвращает число
 * прочитанных фреймов (0..max_frames), out_channels — фактическое число каналов
 * (0, если микрофон выключен). При переполнении кольца отбрасываются новые фреймы. */
mt_status as_mic_enable(const as_mic_config* cfg);
void      as_mic_disable(void);
uint32_t  as_mic_read(float* out, uint32_t max_frames, uint32_t* out_channels);

#ifdef __cplusplus
}
#endif

#endif /* MT_API_AUDIO_SYNTH_H */

/* app_audio_output.h — T-258: интеграция audio_synth с приложением (desktop).
 * Приватный слой приложения (не include/mt_api): маппинг настроек звука
 * (app_audio_get/UI «Звук») в as_config/as_drone_desc, телеметрии cp_state ->
 * as_telemetry, событий (startup/arm/disarm/respawn/impact/beeper), управление
 * mute/паузой/фокусом и выводом через mt_audio_device (SDL3 Audio / null-sink
 * в headless). Не меняет контракт include/mt_api/audio_synth.h (v1.1).
 */
#ifndef APP_AUDIO_OUTPUT_H
#define APP_AUDIO_OUTPUT_H

#include <stdint.h>

#include "mt_api/audio_synth.h"
#include "mt_api/core_physics.h"
#include "mt_audio_device.h"
#include "ui_gfx.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_AUDIO_OUTPUT_RATE 48000u
#define APP_AUDIO_OUTPUT_CHANNELS 2u
#define APP_AUDIO_OUTPUT_BLOCK_MEDIUM 256u
#define APP_AUDIO_OUTPUT_BLOCK_LOW 512u
#define APP_AUDIO_OUTPUT_PWM_KHZ 24u
/* motor_gain/prop_gain/wind_gain_coeff == 0 в as_drone_desc означают дефолт
 * (1.0 / 1.0 / 1/900), поэтому нулевой регулятор передаём минимальным
 * ненулевым значением. */
#define APP_AUDIO_OUTPUT_MIN_GAIN 0.0001f
/* Headless null-sink: 768 фреймов/кадр = 16 мс при 48 кГц и 60 FPS (3x256). */
#define APP_AUDIO_OUTPUT_NULL_FRAMES_PER_FRAME 768u

/* Результат маппинга ui_audio_settings -> параметры синтезатора/дескриптора. */
typedef struct {
    uint8_t enabled;           /* 0/1 */
    uint8_t quality;           /* UI_AUDIO_QUALITY_* */
    uint8_t oversampling;      /* T-266: UI_AUDIO_OVERSAMPLING_* */
    uint32_t os_factor;        /* T-266: AS_OVERSAMPLING_* (0/2/4/8) */
    uint8_t beep_profile;      /* UI_AUDIO_BEEP_PROFILE_* */
    uint8_t master;            /* 0..100 % */
    uint8_t motors;            /* 0..100 % (моторный слой) */
    uint8_t props;             /* 0..100 % (пропеллерный слой) */
    uint8_t wind;              /* 0..100 % */
    uint8_t beeps;             /* 0..100 % */
    uint8_t mute_unfocused;    /* 0/1 */
    uint8_t profile;           /* as_profile (LOW/MEDIUM/HIGH/AUTO) */
    uint16_t block_frames;     /* эффективный блок 256 (MEDIUM/High/Auto) / 512 (Low) */
    uint8_t beep_firmware;     /* AS_BEEP_FIRMWARE_* */
    uint8_t startup_beep_enable; /* 0/1 */
    uint8_t beacon_enable;     /* 0/1 */
    uint8_t beep_strength;     /* 1..255 (40 при 80 %) */
    float master_gain;         /* master/100 (0..1) */
    float motor_gain;          /* motors/100, min APP_AUDIO_OUTPUT_MIN_GAIN */
    float prop_gain;           /* props/100, min APP_AUDIO_OUTPUT_MIN_GAIN */
    float wind_gain_coeff;     /* (wind/100)/900, min APP_AUDIO_OUTPUT_MIN_GAIN/900 */
} app_audio_mapping;

/* Состояние/счётчики интеграции (встраивается в app_ctx). */
typedef struct app_audio_output {
    ui_audio_settings settings;
    int settings_valid;
    int started;
    int initialized;   /* as_init успешен */
    int cli_off;       /* --no-audio */
    int allow_device;  /* desktop-окно с SDL audio */
    int headless;      /* null-sink (без SDL-устройства) */

    mt_audio_device *dev;
    int device_attempted;
    int device_failed;
    int device_resumed;

    /* Параметры активного пресета (из cp_desc). */
    int has_preset;
    uint8_t preset_pole_pairs[AS_MOTORS];
    uint8_t preset_blades[AS_MOTORS];
    uint8_t preset_spin_dir[AS_MOTORS];
    float preset_pos[AS_MOTORS][3];
    float preset_prop_dia;
    float preset_prop_pitch;

    /* Управление mute/паузой. */
    int last_muted; /* -1 — ещё не применялось */
    int last_reason;
    int last_active;
    uint32_t last_block_frames;

    /* Фронты состояния симуляции. */
    int prev_armed_valid;
    int prev_armed;
    int prev_crashed;
    int prev_respawned;
    int prev_failsafe;
    int prev_bat_cutoff;
    float prev_impact_energy;
    mt_tick_t impact_cooldown_until;
    mt_tick_t last_tick;

    /* Отложенные события до момента, когда звук не приглушён. */
    int pending_startup;
    int pending_respawn;

    /* T-006: реальные источники писков (BF beeper + ESC Bluejay). */
    int         beeper_on;
    uint32_t    beeper_on_time_us;
    uint16_t    beeper_freq_hz;
    int         esc_dedup_valid;
    mt_tick_t   esc_dedup_tick;
    uint8_t     esc_dedup_kind;
    uint8_t     esc_dedup_tone;
    uint8_t     esc_melody[128];
    uint8_t     esc_melody_len;
    uint8_t     esc_melody_set;
    uint8_t     esc_startup_beep;
    uint8_t     esc_cfg_known;

    /* Счётчики для сводки/e2e. */
    uint32_t stat_telemetry;
    uint32_t stat_events[16]; /* по индексу AS_EVENT_* (1..12) */
    uint32_t stat_impacts;
    uint32_t stat_beepers;
    uint32_t stat_esc_events;
    uint32_t stat_esc_save_events;
    uint32_t stat_settings_applied;
    uint32_t stat_desc_updates;
    uint32_t stat_mutes;
    uint32_t stat_pumps;
    uint32_t stat_blocks_pumped;
    uint32_t stat_startups;
} app_audio_output;

/* --- чистые функции (тестируются без устройства) ------------------------- */

/* quality -> as_profile (Auto->AUTO, Low/Medium/High). */
uint8_t app_audio_map_profile(uint8_t quality);
/* Эффективный block_frames для профиля (LOW 512, MEDIUM/HIGH/AUTO 256 desktop). */
uint16_t app_audio_effective_block_frames(uint8_t profile);
/* beep_profile -> AS_BEEP_FIRMWARE_* (Off->NONE, Bluejay, BLHeli_S). */
uint8_t app_audio_map_beep_firmware(uint8_t beep_profile);
/* T-266: oversampling UI (auto/x2/x4/x8) -> AS_OVERSAMPLING_* (0/2/4/8). */
uint32_t app_audio_map_oversampling(uint8_t oversampling);

void app_audio_mapping_from_settings(const ui_audio_settings *s, app_audio_mapping *out);
int app_audio_build_config(const ui_audio_settings *s, as_config *out);
int app_audio_build_desc(const cp_desc *preset, const ui_audio_settings *s,
                         as_drone_desc *out);
void app_audio_build_telemetry(const cp_state *st, mt_tick_t tick, as_telemetry *out);
void app_audio_make_event(mt_tick_t tick, uint32_t type, float strength, as_event *out);
void app_audio_make_impact(mt_tick_t tick, float strength, const float pos_frd[3],
                           uint8_t surface, as_impact *out);
const char *app_audio_event_name(uint32_t type);

/* --- жизненный цикл/интеграция ------------------------------------------- */

void app_audio_output_init(app_audio_output *ao);
/* Инициализация синтезатора (as_init + as_set_drone_desc) и (при allow_device)
 * попытка открыть SDL3 Audio. cli_off=1 — звук полностью выключен (--no-audio).
 * Возвращает 0 при успехе (в т.ч. если устройство недоступно — звук остаётся
 * без вывода, но синтез/события работают), -1 при ошибке as_init. */
int app_audio_output_start(app_audio_output *ao, const ui_audio_settings *s,
                           const cp_desc *preset, int cli_off, int allow_device, int headless);
void app_audio_output_shutdown(app_audio_output *ao);
/* Смена пресета/дрона (scene_rebind/app_scene_commit): пересобрать дескриптор
 * (prop_dia/pitch/blades/pole_pairs/spin_dir/позиции) и применить на границе блока. */
void app_audio_output_set_preset(app_audio_output *ao, const cp_desc *preset);
/* Изменение настроек из UI/app_audio (master/profile/desc — сразу, сглаженно
 * внутри синтезатора). */
void app_audio_output_apply_settings(app_audio_output *ao, const ui_audio_settings *s);
/* Новый полёт (загрузка уровня завершена): сброс фаз + отложенный STARTUP. */
void app_audio_output_mark_flight_start(app_audio_output *ao);
/* Быстрый рестарт (R/restart): сброс фаз + RESPAWN + STARTUP. */
void app_audio_output_restart(app_audio_output *ao);
/* Тик симуляции (8 кГц): телеметрия as_push_telemetry + CRASHED/RESPAWNED
 * (impact/event). ARM/DISARM/BEACON/STARTUP идут только реальными событиями
 * BF/ESC (push_esc_event / push_beeper_edge), синтетических дублей нет. */
void app_audio_output_push_tick(app_audio_output *ao, const cp_state *st, mt_tick_t tick,
                                int armed, uint32_t fc_status_flags, float crash_energy_j);
/* T-006: мелодия/настройка startup-BEEP из settings_esc.json (блоб Bluejay). */
void app_audio_output_set_esc_config(app_audio_output *ao, const uint8_t *melody,
                                     uint8_t melody_len, int startup_beep);
/* T-006: реальное событие ESC Bluejay (cp_esc_event): startup/arm/disarm/beacon/
 * beep 1..5/signal_lost/motor_stalled; SAVE_SETTINGS не озвучивается. */
void app_audio_output_push_esc_event(app_audio_output *ao, mt_tick_t tick, uint8_t kind,
                                     uint8_t tone_id, float freq_hz, float duration_ms,
                                     uint8_t strength);
/* T-006: фронт BF-бипера (fc_sitl_beeper_event): on/off pairing -> as_trigger_beeper. */
void app_audio_output_push_beeper_edge(app_audio_output *ao, mt_tick_t tick, uint32_t time_us,
                                       int on, uint16_t freq_hz, const char *reason);
/* Состояние кадра: mute (menu/pause/focus/disabled), пауза/возобновление
 * устройства, отложенные события при активном полёте. */
void app_audio_output_update_state(app_audio_output *ao, int in_menu, int focus_lost,
                                   int minimized, int flight_active);
/* Кадровый насос headless null-sink (768 фреймов/кадр при активном полёте). */
void app_audio_output_frame(app_audio_output *ao);
/* Имя состояния вывода для логов/сводки: off|null|sdl3|unavailable|stub|idle. */
const char *app_audio_output_device_name(const app_audio_output *ao);

#ifdef __cplusplus
}
#endif

#endif /* APP_AUDIO_OUTPUT_H */

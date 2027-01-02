/* cp_world_esc.h — приватное расширение фасада core_physics (не публичный ABI).
 *
 * T-002-esc_simulation_bluejay: приложение (T-001 — settings_esc.json/UI) и
 * аудио-события (T-006) работают с настройками Bluejay v0.21 и событиями
 * писков через этот приватный мост:
 *   - cp_esc_cfg — POD настроек Bluejay v0.21 (EEPROM layout 208, raw-значения,
 *     побитово совпадает с приватной pt_esc_cfg из core_powertrain);
 *   - cp_world_esc_cfg_default() — дефолты v0.21.0;
 *   - cp_world_set_esc_cfg(world, esc_index, cfg) — применить настройки к одному
 *     ESC (0..3) или ко всем (esc_index = -1). Вызывать ТОЛЬКО в детерминированной
 *     точке между тиками (после cp_create/cp_reset или когда дрон на земле в
 *     disarmed): горячий путь cp_step не меняется, функция не делает шаг и не
 *     создаёт аллокаций; невалидные значения отклоняются (возврат -1) без
 *     частичного применения. Обновляет последний снапшот cp_get_state.
 *   - cp_world_get_esc_cfg — чтение текущих настроек (например, после
 *     CMD_SAVE_SETTINGS=12: direction в cfg и событие CP_ESC_EV_SAVE_SETTINGS).
 *   - cp_world_poll_esc_event — вычерпывание детерминированной очереди событий
 *     (fixed-size, FIFO): 1 — событие записано, 0 — очередь пуста, -1 — ошибка.
 *     События не влияют на физику и не входят в хеш состояния; очередь
 *     заполняется в тиках/ресете (включая стартовую мелодию при сбросе мира).
 *     cp_world_clear_esc_events очищает очередь.
 */
#ifndef CP_WORLD_ESC_H
#define CP_WORLD_ESC_H

#include "mt_api/core_physics.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CP_ESC_MELODY_SIZE 128u

/* POD настроек Bluejay v0.21 (layout 208); порядок полей = pt_esc_cfg. */
typedef struct cp_esc_cfg_s {
    uint8_t startup_power_min;       /* 0..255, default 21 */
    uint8_t startup_power_max;       /* 0..80, default 5 */
    uint8_t commutation_timing;      /* 1..5, default 4 */
    uint8_t demag_compensation;      /* 1..3 (Off/Low/High), default 2 */
    uint8_t direction;               /* 1..4, default 1 */
    uint8_t pwm_khz;                 /* variant 24/48/96, default 48 */
    uint8_t rpm_power_slope;         /* 0..13, default 9 */
    uint8_t braking_strength;        /* 0..255, default 255 */
    uint8_t brake_on_stop;           /* 0/1, default 0 */
    uint8_t temperature_protection;  /* 0..7, default 0 (off) */
    uint8_t beep_strength;           /* 0..255, default 40 */
    uint8_t beacon_strength;         /* 0..255, default 80 */
    uint8_t beacon_delay;            /* 1..5, default 4 */
    uint8_t power_rating;            /* 1/2, default 2 */
    uint8_t safety_arm_edt;          /* 0/1, default 0 */
    uint8_t led_control;             /* 0..63, default 0 */
    uint8_t startup_beep;            /* 0/1, default 1 */
    uint8_t mcu_class;               /* 0=BB2/BB51, 1=BB1 (model ext) */
    uint16_t startup_melody_wait_ms; /* default 0 */
    uint8_t startup_melody_len;      /* 0..128 */
    uint8_t _pad[3];
    uint8_t startup_melody[CP_ESC_MELODY_SIZE];
} cp_esc_cfg;

typedef enum cp_esc_event_kind_e {
    CP_ESC_EV_NONE = 0,
    CP_ESC_EV_BEEP = 1,
    CP_ESC_EV_STARTUP_MELODY = 2,
    CP_ESC_EV_F1_SHORT = 3,
    CP_ESC_EV_F2_SHORT = 4,
    CP_ESC_EV_BEACON = 5,
    CP_ESC_EV_SIGNAL_LOST = 6,
    CP_ESC_EV_MOTOR_STALLED = 7,
    CP_ESC_EV_SAVE_SETTINGS = 8
} cp_esc_event_kind;

typedef struct cp_esc_event_s {
    uint32_t tick;
    uint8_t esc_index;
    uint8_t kind;
    uint8_t tone_id;
    uint8_t strength;
    float freq_hz;
    float duration_ms;
} cp_esc_event;

void cp_world_esc_cfg_default(cp_esc_cfg *out);
int cp_world_set_esc_cfg(cp_world *w, int esc_index, const cp_esc_cfg *cfg);
int cp_world_get_esc_cfg(const cp_world *w, int esc_index, cp_esc_cfg *out);
int cp_world_poll_esc_event(cp_world *w, cp_esc_event *out);
int cp_world_clear_esc_events(cp_world *w);

#ifdef __cplusplus
}
#endif

#endif /* CP_WORLD_ESC_H */

/* pt_internal.h — приватные помощники модуля core_powertrain.
 * Не входит в публичный include-граф (публичные заголовки не меняются).
 */
#ifndef PT_INTERNAL_H
#define PT_INTERNAL_H

#include "mt_api/core_powertrain.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Общие константы, не вынесенные в публичный заголовок. */
#define PT_PI_F              3.141592653589793f
#define PT_TWO_PI_F          6.283185307179586f
#define PT_AMB_C             25.0f   /* температура среды по умолчанию (тепловые модели) */
#define PT_RHO_DEFAULT       MT_RHO_AIR_KG_M3
#define PT_VEL_CLAMP         60.0f          /* м/с, кламп inflow (отчёт §4.1) */
#define PT_RATE_CLAMP        35.0f          /* рад/с, кламп body_rate */
#define PT_OMEGA_MAX         62831.853f     /* 2π·600000/60 рад/с (предел eRPM) */
#define PT_R_GAS             8.314f         /* Дж/(моль·К) */
#define PT_T_REF_K           298.15f        /* 25 °C */

/* 1 - exp(-x) с рядом при малых x (battery_model.md §4, U-NUM-02). */
static inline float pt_1mexp(float x) {
    if (!(x > 0.0f)) return 0.0f;
    if (x < 1.0e-3f) {
        float x2 = x * x;
        return x - x2 * 0.5f + x2 * x * (1.0f / 6.0f);
    }
    return 1.0f - mt_exp(-x);
}

/* Замена NaN -> 0 (R14). Возвращает 1, если был NaN. */
static inline int pt_sanitize_f(float* v) {
    if (mt_is_nan(*v)) { *v = 0.0f; return 1; }
    return 0;
}

/* Клампинг с обнулением денормалей (R7). */
static inline float pt_flush(float x) {
    return mt_flushf(x);
}

/* Обновление одного теплового узла: T -> T_eq + (t - t_eq)*exp(-dt/tau). */
static inline float pt_thermal_node(float t, float t_eq, float x) {
    return t_eq + (t - t_eq) * mt_exp(-x);
}

/* T-192: внутренний флаг длительной перегрузки по c_rate_max. Публичный
 * pt_bat_flag (include/mt_api/core_powertrain.h) не расширяется без ADR;
 * бит 4 зарезервирован в pt_battery_out.flags для диагностики. */
#define PT_BAT_FLAG_OVERCONTINUOUS (1u << 4)

/* T-209: энергетический конверт токового предела (приватные параметры модели,
 * без изменения публичного ABI).
 *  - Предел ESC: 60 А на ESC (паспорт 4-в-1 ESC 60 А у Racing-пресетов; для
 *    классов 3"/5" freestyle ток ниже предела, 7LR ограничен АКБ).
 *  - Бюджет burst АКБ: допускается работа между c_rate_max и c_rate_burst;
 *    при длительной перегрузке предел линейно снижается от c_rate_burst к
 *    c_rate_max за PT_BAT_BURST_WINDOW_S (нормированное время перегрева).
 *    Восстановление (охлаждение) — медленнее в PT_BAT_RECOVER_DIV раз. */
#define PT_ESC_CURRENT_LIMIT_A  60.0f
#define PT_BAT_BURST_WINDOW_S   3.0f
#define PT_BAT_RECOVER_DIV      4.0f

/* T-209: приватная диагностика токового предела pt_world (не входит в
 * публичный pt_out/ABI; доступна тестам и логам приложения через
 * pt_world_get_diag). */
typedef struct pt_world_diag_s {
    float ibat_req_a;         /* запрошенный ток АКБ до ограничений на последнем тике, А */
    float ibat_req_max_a;     /* максимум ibat_req_a за прогон, А */
    float bat_limit_a;        /* действующий предел тока АКБ (cont..burst) на тике, А */
    float bat_burst_used_s;   /* израсходованный burst-бюджет, с (0..window) */
    float esc_limit_a;        /* предел тока ESC (PT_ESC_CURRENT_LIMIT_A), А */
    float esc_current_max_a;  /* максимум фактического тока одного ESC за прогон, А */
    uint32_t bat_limit_ticks; /* тиков, где ограничение АКБ снизило ток */
    uint32_t esc_limit_ticks; /* тиков, где ограничение ESC снизило ток хотя бы одного мотора */
    float bat_limit_time_s;   /* суммарное время ограничения АКБ, с */
    float esc_limit_time_s;   /* суммарное время ограничения ESC, с */
} pt_world_diag;

/* R0 сборки с поправкой T/SoC/деградацию (для алгебры шины). */
float pt_battery_r0_pack(const pt_battery* b, float soc, float temp_c);
/* T-209: эффективная ёмкость сборки с учётом деградации, А·ч. */
float pt_battery_q_eff(const pt_battery* b);
/* T-209: предсказание тока мотора на тике (та же формула, что в pt_motor_step;
 * нужно для согласованного токового предела шины/ESC без скрытых клэмпов). */
float pt_motor_predict_current(const pt_motor* m, float v_bus, float esc_duty,
                               float omega, float dt);
void pt_world_get_diag(const pt_world* w, pt_world_diag* out);
/* T-209: упакованная диагностика для приватного моста core_physics/app
 * (без включения pt_internal.h в другие модули):
 * out_f[0..7] = ibat_req_a, ibat_req_max_a, bat_limit_a, bat_burst_used_s,
 *               esc_limit_a, esc_current_max_a, bat_limit_time_s, esc_limit_time_s;
 * out_u[0..1] = bat_limit_ticks, esc_limit_ticks. */
void pt_world_get_diag_raw(const pt_world* w, float out_f[8], uint32_t out_u[2]);

/* T-212: per-preset токовые пределы (приватно; публичный pt_desc/ABI не
 * меняется). Применяются через приватный мост core_physics/приложение.
 * 0/отрицательные значения оставляют дефолт T-209 (60 А / 3 с / 4x). */
void pt_world_set_limits(pt_world* w, float esc_limit_a, float bat_burst_window_s);
float pt_world_get_esc_limit(const pt_world* w);

/* A-010: температурный де-рейт потока магнитов (общий для pt_motor и pt_world):
 * выше 100 °C kt и ke масштабируются одинаково (motor_prop_model.md §3.1). */
static inline float pt_motor_derate(const pt_motor_desc* d, float t_bell_c) {
    float over = t_bell_c > 100.0f ? (t_bell_c - 100.0f) : 0.0f;
    float derate = 1.0f - d->magnet_derate_per_k * over;
    return mt_clampf(derate, 0.5f, 1.0f);
}

/* A-009: шаг мотора в режиме coast (шина обесточена отсечкой АКБ): ток
 * обмоток 0, электрического момента нет, потери — железо + механические;
 * механику (omega) по-прежнему интегрирует pt_world. */
void pt_motor_coast_step(pt_motor* m, float omega, float dt, pt_motor_out* out);

/* T-207: приватное восстановление начального состояния АКБ (SoC + остаточная
 * поляризация RC-ветвей) для replay BF-лога. Не входит в публичный mt_api;
 * вызывается только через приватное расширение core_physics
 * (cp_world_restore_battery_state). have_vbat/have_ibat — валидны ли первые
 * значения из лога (vbat и ibat). pre_idle_s — сколько секунд idle-тока
 * (0.3 А) пройдёт до первой строки лога (ARM): состояние и RC-ветви
 * предкомпенсируются так, чтобы к ARM совпасть с первой строкой.
 * Для полного заряда (soc=1.0 без остаточной поляризации) результат совпадает
 * с pt_reset до 0.65 с idle — прежняя траектория полных сессий сохраняется. */
void pt_world_battery_restore(pt_world* w, float soc, float vbat_v, float ibat_a,
                              int have_vbat, int have_ibat, float pre_idle_s);

/* =====================================================================
 * T-002-esc_simulation_bluejay: приватная модель Bluejay v0.21 (layout 208).
 * Публичный pt_esc_desc/pt_esc/include/mt_api не расширяются (ABI заморожен):
 * настройки Bluejay и дополнительное состояние 4 ESC живут в pt_esc_ext
 * (sidecar в pt_world) и приватной структуре pt_esc_cfg. Публичные
 * pt_esc_* оставлены для совместимости (упрощённый автономный путь);
 * pt_world использует полный приватный путь pt_esc_ext_*.
 * ===================================================================== */
#define PT_ESC_MELODY_SIZE 128u
#define PT_ESC_EVQ_CAP     8u
#define PT_WORLD_EVQ_CAP   64u

/* Raw settings Bluejay v0.21 (EEPROM layout 208). Дефолты — v0.21.0. */
typedef struct pt_esc_cfg_s {
    uint8_t startup_power_min;       /* 0..255 raw, default 21 */
    uint8_t startup_power_max;       /* 0..80 raw (fw clamp), default 5 */
    uint8_t commutation_timing;      /* 1..5 (Low..High), default 4 */
    uint8_t demag_compensation;      /* 1..3 (Off/Low/High), default 2 */
    uint8_t direction;               /* 1..4 (Normal/Rev/Bidir/Bidir rev), default 1 */
    uint8_t pwm_khz;                 /* build variant 24/48/96, default 48 */
    uint8_t rpm_power_slope;         /* 0..13 (0=off), default 9 */
    uint8_t braking_strength;        /* 0..255, default 255 */
    uint8_t brake_on_stop;           /* 0/1, default 0 */
    uint8_t temperature_protection;  /* 0..7 (0=off, 1=80..7=140 C), default 0 */
    uint8_t beep_strength;           /* 0..255, default 40 */
    uint8_t beacon_strength;         /* 0..255, default 80 */
    uint8_t beacon_delay;            /* 1..5 (1/2/5/10 min/inf), default 4 */
    uint8_t power_rating;            /* 1=1S, 2=2S+, default 2 */
    uint8_t safety_arm_edt;          /* 0/1, default 0 */
    uint8_t led_control;             /* 0..63, default 0 */
    uint8_t startup_beep;            /* 0/1 legacy layout 0x05, default 1 */
    uint8_t mcu_class;               /* 0=BB2/BB51 (target 160), 1=BB1 (228) */
    uint16_t startup_melody_wait_ms; /* default 0 */
    uint8_t startup_melody_len;      /* 0..128 significant bytes */
    uint8_t _pad[3];
    uint8_t startup_melody[PT_ESC_MELODY_SIZE];
} pt_esc_cfg;

typedef enum pt_esc_event_kind_e {
    PT_ESC_EV_NONE = 0,
    PT_ESC_EV_BEEP = 1,           /* DShot beep 1..5 (f1..f5, beacon_strength) */
    PT_ESC_EV_STARTUP_MELODY = 2, /* power-on/reset melody (beep_strength) */
    PT_ESC_EV_F1_SHORT = 3,       /* 492.4 Hz / 60.9 ms */
    PT_ESC_EV_F2_SHORT = 4,       /* 661.5 Hz / 66.3 ms */
    PT_ESC_EV_BEACON = 5,         /* f4 983.0 Hz, beacon_strength */
    PT_ESC_EV_SIGNAL_LOST = 6,    /* f1,f2,f3 sequence (3 events, tone_id 1..3) */
    PT_ESC_EV_MOTOR_STALLED = 7,  /* f3,f2,f1 sequence (3 events, tone_id 3..1) */
    PT_ESC_EV_SAVE_SETTINGS = 8   /* DShot 12; tone_id = saved direction 1..4 */
} pt_esc_event_kind;

/* Событие писков/состояний ESC (выходной канал для audio_synth/T-006).
 * Не влияет на физику и не входит в pt_hash (очередь — выход, а не состояние). */
typedef struct pt_esc_event_s {
    uint32_t tick;      /* тик мира, на котором возникло событие */
    uint8_t esc_index;  /* 0..3 */
    uint8_t kind;       /* pt_esc_event_kind */
    uint8_t tone_id;    /* 0=нет, 1..5=f1..f5, для SAVE — сохранённое направление */
    uint8_t strength;   /* beep/beacon strength 0..255 */
    float freq_hz;      /* основная частота тона (0 для последовательности/сохранения) */
    float duration_ms;  /* длительность тона/мелодии, мс */
} pt_esc_event;

/* Дополнительное состояние Bluejay v0.21 на один ESC (sidecar в pt_world). */
typedef struct pt_esc_ext_s {
    pt_esc_cfg cfg;
    uint8_t pole_pairs;
    /* runtime-флаги прошивки */
    uint8_t flag_pgm_dir_rev;
    uint8_t flag_pgm_bidir;
    uint8_t flag_ext_tele;
    uint8_t flag_user_reverse;
    uint8_t flag_startup_phase;
    uint8_t flag_initial_run_phase;
    uint8_t flag_motor_started;
    uint8_t flag_motor_running;
    uint8_t flag_demag_notify;
    uint8_t flag_desync_notify;
    uint8_t flag_stall_notify;
    uint8_t flag_high_rpm;
    uint8_t signal_seen;
    uint8_t glitch_blocked;
    uint8_t startup_stall_cnt;
    uint8_t initial_rot_req;
    uint8_t temp_setpoint;
    uint8_t pwm_limit_beg;
    uint8_t pwm_limit_by_rpm;
    uint8_t pwm_limit;
    uint8_t demag_metric_u8;
    uint8_t demag_metric_max_u8;
    uint8_t demag_cut_pending;
    uint8_t brake_active;
    uint8_t brake_dir_change;
    uint8_t ext_tele_h;
    uint8_t ext_tele_l;
    uint8_t ext_tele_pending_valid;
    uint8_t _pad0;
    float startup_comm_acc;
    float initial_rot_acc;
    float retry_wait_s;
    float glitch_s;
    float demag_comm_acc;
    float brake_timer_s;
    float sched_tick_acc_s;
    uint32_t sched_counter;
    float beacon_tick_acc_s;
    uint16_t beacon_timer_x;
    uint16_t _pad1;
    uint32_t beacon_delay_cnt;
    /* очередь событий данного ESC */
    pt_esc_event evq[PT_ESC_EVQ_CAP];
    uint8_t evq_head, evq_tail, evq_count;
    uint8_t _pad2;
    uint32_t tick;
} pt_esc_ext;

/* Полное определение приватного контура (нужно тестам модуля для проверки
 * чувствительности pt_hash; в публичный ABI не входит). */
struct pt_world_s {
    uint32_t magic;
    pt_desc desc;
    pt_battery bat;
    pt_motor motor[PT_MAX_MOTORS];
    pt_esc esc[PT_MAX_MOTORS];
    /* T-002-esc_simulation_bluejay: приватное состояние Bluejay v0.21 и
     * детерминированная очередь событий писков (выход, в pt_hash не входит). */
    pt_esc_ext esc_ext[PT_MAX_MOTORS];
    pt_esc_event evq[PT_WORLD_EVQ_CAP];
    uint32_t evq_head;
    uint32_t evq_tail;
    uint32_t evq_count;
    uint32_t evq_dropped;
    pt_in in;
    pt_out out;
    float v_bus_v;
    float ibat_a;
    float dt_s;
    mt_tick_t tick;
    uint32_t err_count;
    uint64_t seed;
    mt_alloc alloc;
    int use_alloc;
    /* T-209: приватное состояние/диагностика токового предела (не в pt_hash,
     * как состояние отсечки T-203; физика отражается через моторы/АКБ). */
    float bat_burst_used_s;   /* 0..PT_BAT_BURST_WINDOW_S */
    float ibat_req_a;
    float ibat_req_max_a;
    float bat_limit_a;
    float esc_current_max_a;
    uint32_t bat_limit_ticks;
    uint32_t esc_limit_ticks;
    float bat_limit_time_s;
    float esc_limit_time_s;
    /* T-212: per-preset пределы (приватно, без публичного ABI). По умолчанию
     * совпадают с прежними константами T-209 (60 А / 3 с / 4x). */
    float esc_limit_a;
    float bat_burst_window_s;
    float bat_recover_div;
};

/* Дефолты / валидация / маппинг настроек. */
void pt_esc_cfg_default(pt_esc_cfg* cfg);
int pt_esc_cfg_valid(const pt_esc_cfg* cfg);
void pt_esc_cfg_from_desc(pt_esc_cfg* cfg, const pt_esc_desc* d);
void pt_esc_cfg_sync_desc(const pt_esc_cfg* cfg, pt_esc_desc* d);

/* Полный приватный путь (используется pt_world). */
void pt_esc_ext_init(pt_esc_ext* x, const pt_esc_desc* d, uint8_t pole_pairs,
                     uint8_t esc_index);
void pt_esc_ext_apply_cfg(pt_esc* e, pt_esc_ext* x, const pt_esc_cfg* cfg);
void pt_esc_ext_reset_runtime(pt_esc* e, pt_esc_ext* x);
void pt_esc_ext_dshot_rx(pt_esc* e, pt_esc_ext* x, uint16_t frame);
void pt_esc_ext_step(pt_esc* e, pt_esc_ext* x, float dt, pt_esc_out* out);
int pt_esc_ext_poll_event(pt_esc_ext* x, pt_esc_event* out);
void pt_esc_ext_drain_events(pt_world* w); /* переносит события ESC в очередь мира */

/* Приватный API применения настроек и событий через pt_world (мост core_physics/app). */
int pt_world_apply_esc_cfg(pt_world* w, int esc_index, const pt_esc_cfg* cfg);
int pt_world_get_esc_cfg(const pt_world* w, int esc_index, pt_esc_cfg* cfg);
int pt_world_set_esc_cfg_raw(pt_world* w, int esc_index, const void* cfg, size_t sz);
int pt_world_get_esc_cfg_raw(const pt_world* w, int esc_index, void* cfg, size_t sz);
int pt_world_poll_esc_event(pt_world* w, pt_esc_event* out);
int pt_world_poll_esc_event_raw(pt_world* w, void* ev, size_t sz);
int pt_world_esc_cfg_default_raw(void* cfg, size_t sz);
void pt_world_clear_esc_events(pt_world* w);

/* A-010: приватный шаг торможения (damped brake с долей braking_strength). */
void pt_motor_brake_step(pt_motor* m, float omega, float brake_frac, float dt,
                         pt_motor_out* out);

/* T-002: ADC-шкала температуры Bluejay (2S+ база 49, 1S база 92; 9 отсч./10°C). */
float pt_esc_temp_adc(const pt_esc_cfg* cfg, float temp_c);

#endif /* PT_INTERNAL_H */

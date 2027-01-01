/* as_post_internal.h — приватный интерфейс постобработки audio_synth (T-257, ADR-048 §4,
 * RESEARCH-16 §8.1).
 *
 * Цепочка (профили Low/Medium/High):
 *   шина роторов: HPF профильный 120/180/210 Гц (T-263, RBJ biquad Q=0.7071) ->
 *   low shelf (T-263: 0 дБ, снят в Medium/High)/peaking/high shelf ->
 *   tanh-сатурация -> linked-компрессор -> sidechain ducking (Medium/High) ->
 *   + шина событий/ударов (после компрессора, с приоритетом) -> DC-block ->
 *   soft limiter (tanh, ceiling профиля) -> мастер-громкость (сглаживание) ->
 *   финальный clamp к as_config.limiter_ceiling. DC-block стоит до лимитера, чтобы
 *   перерегулирование HPF не нарушало ceiling.
 *
 * Всё детерминированно: коэффициенты/огибающие обновляются на границе блока
 * (mt_exp/mt_sincos/mt_sqrt допустимы на блоке), пофреймовая обработка — только
 * float32-арифметика/деление/битовые операции, без libm/аллокаций/блокировок.
 * AS_FLAG_DISABLE_POSTFX обходит цепочку, оставляя только финальный clamp ceiling.
 *
 * Интеграция с T-256: as__voice_render_buses отдаёт раздельные шины rotor (роторы,
 * аэро/BLDC, ветер, свист, моды), event (ESC-события/FC-бузер) и impact (удары/касание);
 * as_render заполняет ими as_post_mix_in, поэтому sidechain/приоритет событий и ударов
 * работают в реальном рендере. AS_EVENT_RESPAWN — управляющее событие (reset/fade-in),
 * не аудио-шина.
 */
#ifndef MT_AUDIO_POST_INTERNAL_H
#define MT_AUDIO_POST_INTERNAL_H

#include "mt_api/core_math.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Полосы фильтров цепочки (коэффициенты общие для каналов, состояние — на канал). */
#define AS_POST_BANDS 4u
#define AS_POST_HPF 0u
#define AS_POST_LOWSHELF 1u
#define AS_POST_PEAK 2u
#define AS_POST_HIGHSHELF 3u

/* Нормированный RBJ biquad (a0 = 1): H(z) = (b0 + b1 z^-1 + b2 z^-2)/(1 + a1 z^-1 + a2 z^-2). */
typedef struct {
    float b0, b1, b2, a1, a2;
} as_post_bq_coef;

/* Состояние biquad в прямом каноническом виде (Direct Form II Transposed). */
typedef struct {
    float z1, z2;
} as_post_bq_state;

/* Вход модуля постобработки: готовые шины блока одинаковой длины n.
 * rotor_* — обязательная шина роторов/моторов (аэро+BLDC+ветер и т.п.);
 * event_* — шина событий (писки/arm/disarm/beacon/FC-буфер), после компрессора;
 * impact_* — шина ударов/крашей, после компрессора.
 * Указатели event_* и impact_* могут быть NULL (нулевая шина). Для моно (channels == 1)
 * используются только *_l (rotor_r/event_r/impact_r игнорируются). */
typedef struct {
    const float* rotor_l;
    const float* rotor_r;
    const float* event_l;
    const float* event_r;
    const float* impact_l;
    const float* impact_r;
} as_post_mix_in;

/* Целевые параметры профиля постобработки. */
typedef struct {
    float hpf_hz;         /* T-263: HPF роторной шины (Low 120 / Medium 180 / High 210 Гц) */
    float low_shelf_db;   /* low shelf @120 Гц (0 => выкл) */
    float peak_db;        /* peaking @1.2 кГц Q0.9 (0 => выкл) */
    float high_shelf_db;  /* high shelf @6 кГц */
    float sat_drive;      /* drive tanh-сатурации */
    float sat_amount;     /* 0 = сатурация выключена (Low), 1 = включена */
    float comp_ratio;     /* 1.0 = компрессор выключен */
    float comp_attack_ms;
    float comp_release_ms;
    float duck_db;        /* 0 = sidechain выключен; 3/6 дБ */
    float duck_hold_ms;   /* удержание ducking после последней активности */
    float ceiling;        /* потолок soft limiter профиля (доля Fs, < 1) */
} as_post_profile_params;

/* Состояние постобработки (часть статического синглтона as_state). */
typedef struct {
    /* Коэффициенты полос (общие для каналов) и состояния (на канал). При смене
     * профиля коэффициенты линейно интерполируются внутри блока от coef_prev к coef
     * (область устойчивости 2-го порядка выпукла; без libm в пофреймовом цикле). */
    as_post_bq_coef coef[AS_POST_BANDS];
    as_post_bq_coef coef_prev[AS_POST_BANDS];
    int coef_transition;
    as_post_bq_state bq[AS_POST_BANDS][2];

    /* Сглаженные на границе блока параметры профиля. */
    float hpf_hz;
    float low_shelf_db;
    float peak_db;
    float high_shelf_db;
    float sat_drive;
    float sat_amount;
    float comp_ratio;
    float comp_attack_ms;
    float comp_release_ms;
    float duck_db;
    float duck_hold_ms;
    float profile_ceiling;
    int params_ready;

    /* Кэш последних рассчитанных коэффициентов (чтобы не звать mt_* каждый блок). */
    float c_hpf_hz;
    float c_low_db;
    float c_peak_db;
    float c_high_db;
    int hpf_ready;

    /* Компрессор (linked stereo: детектор max(|L|,|R|)). */
    float comp_env;        /* линейная огибающая детектора */
    float comp_atk_coef;   /* 1 - exp(-1/(attack*Fs)) */
    float comp_rel_coef;   /* 1 - exp(-1/(release*Fs)) */
    float last_comp_gain;  /* применённый линейный gain (диагностика/тесты) */

    /* Sidechain-ducking шины роторов от событий/ударов. */
    float duck_gain;       /* текущий линейный gain (1 .. target) */
    float duck_target;     /* целевой линейный gain (10^(-duck_db/20)) */
    float sc_atk_coef;     /* сглаживание ducking при появлении события */
    float sc_rel_coef;     /* сглаживание восстановления после hold */
    uint32_t duck_hold_samples;
    uint32_t duck_hold_left;
    float last_duck_gain;

    /* Soft limiter: эффективный потолок = min(config ceiling, profile ceiling). */
    float lim_ceiling;     /* сглаженный ceiling профиля */
    float lim_effective;   /* min(s->limiter_ceiling, lim_ceiling) на блоке */

    /* Значения предыдущего блока для по-отсчётной интерполяции параметров (anti-zipper). */
    float prev_sat_drive;
    float prev_sat_amount;
    float prev_comp_ratio;
    float prev_lim_effective;

    /* Мастер-громкость: линейный ramp внутри блока между значениями out_gain_cur. */
    float master_start;
    float master_end;
    float master_applied;
    float last_master_gain;
    int master_synced;

    /* DC-block (одно-полюсный). */
    float dc_xprev[2];
    float dc_yprev[2];
    float dc_pole;

    /* T-261: anti-aliased нелинейная цепь — x2 oversampling с polyphase FIR
     * интерполяцией/децимацией (prototype 48 taps, fc=21.5 кГц @96 кГц).
     * os_factor = 2 (рабочий) или 1 (тестовый x1 override). */
    uint32_t os_factor;
    float up_coef[2][24];   /* [phase][tap] (DC-нормировка с множителем 2) */
    float up_hist[6][24];   /* 6 шин/каналов: rotor L/R, event L/R, impact L/R */
    float down_coef[48];    /* prototype, DC gain 1 */
    float down_hist[2][48]; /* [channel][0=current high-rate .. 47=past] */
} as_post_state;

/* Значения по умолчанию для профиля (AS_PROFILE_LOW/MEDIUM/HIGH, 0..2). */
void as_post_profile_params_get(uint8_t profile, as_post_profile_params* out);

/* Чистые расчётные функции (граница блока, используют core_math): RBJ-биквады. */
void as_post_design_hpf(as_post_bq_coef* c, float f_hz, float q, float fs);
void as_post_design_lowshelf(as_post_bq_coef* c, float f_hz, float db, float q, float fs);
void as_post_design_highshelf(as_post_bq_coef* c, float f_hz, float db, float q, float fs);
void as_post_design_peak(as_post_bq_coef* c, float f_hz, float db, float q, float fs);
/* Амплитудная характеристика биквада на частоте f_hz (линейный gain). */
float as_post_biquad_mag(const as_post_bq_coef* c, float f_hz, float fs);

/* Быстрый детерминированный tanh (Padé [7/6], только арифметика) и статическая
 * кривая компрессора (env -> линейный gain; 1.0 ниже порога/при ratio <= 1). */
float as_post_tanh_fast(float x);
float as_post_comp_gain_for_env(const as_post_state* p, float env);

/* Константы порога компрессора: -18 dBFS. */
#define AS_POST_COMP_THRESH_DB (-18.0f)
#define AS_POST_COMP_THRESH_LIN 0.12589254f /* 10^(-18/20) */

/* Постоянные частоты/добротности фильтров цепочки. */
#define AS_POST_Q_BUTTER 0.70710678f /* Q = 1/sqrt(2) (~0.707), RBJ S=1 shelf */
#define AS_POST_LOW_SHELF_HZ 120.0f
#define AS_POST_PEAK_HZ 1200.0f
#define AS_POST_PEAK_Q 0.9f
#define AS_POST_HIGH_SHELF_HZ 6000.0f

#ifdef __cplusplus
}
#endif

#endif /* MT_AUDIO_POST_INTERNAL_H */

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

/* R0 сборки с поправкой T/SoC/деградацию (для алгебры шины). */
float pt_battery_r0_pack(const pt_battery* b, float soc, float temp_c);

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

#endif /* PT_INTERNAL_H */

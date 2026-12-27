/* cp_world_battery.h — приватное расширение фасада core_physics (не публичный ABI).
 *
 * T-207: приложению (mt_app, replay BF-лога) нужно выставить начальное
 * состояние АКБ (SoC/vbat/inst. ток первой строки лога) до начала полёта.
 * Публичный include/mt_api/core_physics.h заморожен (изменение — только через
 * ADR), поэтому расширение объявлено здесь и используется только интеграционным
 * слоем (src/app). Детерминизм/тик не затрагиваются: состояние выставляется до
 * первого шага, хеш состояния остаётся согласованным.
 */
#ifndef CP_WORLD_BATTERY_H
#define CP_WORLD_BATTERY_H

#include "mt_api/core_physics.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Восстановить состояние АКБ мира: soc (0..1) и, если have_vbat, остаточную
 * поляризацию RC-ветвей по первой строке лога (vbat_v, ibat_a). pre_idle_s —
 * время idle-тока до ARM (первой строки лога), на которое предкомпенсируется
 * состояние. Обновляет последний снапшот cp_get_state без шага. Возвращает 0
 * при успехе, -1 при некорректных аргументах. */
int cp_world_restore_battery_state(cp_world *w, float soc, float vbat_v, float ibat_a,
                                   int have_vbat, int have_ibat, float pre_idle_s);

/* T-209: приватная диагностика токового предела powertrain для логов
 * приложения (не публичный ABI). Возвращает 0 при успехе, -1 при ошибке. */
typedef struct cp_powertrain_diag_s {
    float ibat_req_a;
    float ibat_req_max_a;
    float bat_limit_a;
    float bat_burst_used_s;
    float esc_limit_a;
    float esc_current_max_a;
    float bat_limit_time_s;
    float esc_limit_time_s;
    unsigned int bat_limit_ticks;
    unsigned int esc_limit_ticks;
} cp_powertrain_diag;

int cp_world_get_powertrain_diag(const cp_world *w, cp_powertrain_diag *out);

/* T-212: per-preset пределы ESC/burst (приватно, без публичного ABI).
 * 0/неположительные аргументы оставляют дефолт T-209 (60 А / 3 с). */
int cp_world_set_powertrain_limits(cp_world *w, float esc_limit_a,
                                   float bat_burst_window_s);

#ifdef __cplusplus
}
#endif

#endif /* CP_WORLD_BATTERY_H */

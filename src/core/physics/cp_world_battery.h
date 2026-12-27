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

#ifdef __cplusplus
}
#endif

#endif /* CP_WORLD_BATTERY_H */

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_parity_test_hooks.h — T-133: приватные хуки паритетного набора
 * `flight_control_parity` (НЕ публичный ABI; include/mt_api/ заморожен).
 *
 * Реализация — только в betaflight-бэкенде (fc_betaflight.c). Cleanroom
 * всегда работает в airmode-off семантике профиля ADR-040
 * (fc_parity_profile.airmode_off_mix_scaling по умолчанию включён), поэтому
 * для него отдельный переключатель не нужен.
 *
 * // thread: sim thread only (до fc_create/fc_reset); // deterministic: yes.
 */
#ifndef FC_SITL_FC_PARITY_TEST_HOOKS_H
#define FC_SITL_FC_PARITY_TEST_HOOKS_H

#include "mt_api/fc_sitl.h"
#include "fc_parity.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Явно включить/выключить air mode в Betaflight host-HAL для последующих
 * fc_create/fc_reset (по умолчанию — штатное поведение BF, air mode включён). */
void fc_parity_bf_set_airmode(int enabled);

/* Фактическое состояние air mode в BF (1 = включён, 0 = выключен). */
int fc_parity_bf_airmode_enabled(void);

/* T-191: фактический профиль, применённый бэкендом (CR — собранный профиль
 * класса+tune; BF — readback из PG после bf_host_parity_apply). Возвращают
 * 0/-1. Реализуются только в соответствующей сборке fc_sitl. */
int fc_parity_cr_profile_get(const fc_ctx *c, fc_parity_profile *out);
int fc_parity_bf_profile_get(fc_parity_profile *out);

/* T-212: нейтральная диагностика RC-тайминга/IMU (реализуется обоими
 * бэкендами; только для unit-тестов, не публичный ABI). */
typedef struct {
    uint16_t rx_interval_us;
    uint8_t rx_interval_valid;
    float rx_rate_hz;
    float smoothed_rx_rate_hz;
    uint16_t cutoff_sp;
    uint16_t cutoff_thr;
    uint16_t cutoff_ff;
    uint32_t rx_last_new_us;
    float gyro_unfilt_dps[3];
    float gyro_adc_dps[3];
    uint8_t gyro_overflow;
} fc_parity_diag;

int fc_parity_diag_get(const fc_ctx *c, fc_parity_diag *out);

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_FC_PARITY_TEST_HOOKS_H */

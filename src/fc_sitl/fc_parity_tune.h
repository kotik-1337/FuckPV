/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_parity_tune.h — T-191: единое применение legacy cfg.tune (ADR-031) к
 * профилю ADR-040 в cleanroom и Betaflight-бэкенде.
 *
 * До T-191 Betaflight игнорировал cfg->tune, а cleanroom масштабировал PID/FF
 * и фильтры относительно дефолтов 5" (legacy-множители). Теперь обе сборки
 * применяют tune одинаково к выбранному per-class профилю: ненулевое поле —
 * относительный множитель v/legacy_default; нулевое поле — без изменений.
 * Для нулевого tune (штатное приложение/сценарии) профиль класса не меняется.
 *
 * // thread: any; // deterministic: yes; // owns: nothing
 */
#ifndef FC_SITL_FC_PARITY_TUNE_H
#define FC_SITL_FC_PARITY_TUNE_H

#include "mt_api/fc_sitl.h"
#include "mt_api/core_math.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Валидация tune по тем же границам, что в fc_cleanroom.c (ADR-031).
 * Возвращает 1, если поля допустимы (0 => дефолт), иначе 0.
 * tune.reserved не проверяется (T-062). */
static inline int fc_parity_tune_valid(const fc_tune_params *t) {
    if (!t)
        return 1;
    const float *gains[4] = {t->pid_kp, t->pid_ki, t->pid_kd, t->pid_kff};
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 3; i++) {
            float v = gains[k][i];
            if (!mt_is_finite(v))
                return 0;
            if (v != 0.0f && !(v > 0.0f && v <= 100.0f))
                return 0;
        }
    }
    if (!mt_is_finite(t->gyro_lpf_hz) ||
        (t->gyro_lpf_hz != 0.0f && !(t->gyro_lpf_hz > 0.0f && t->gyro_lpf_hz <= 4000.0f)))
        return 0;
    if (!mt_is_finite(t->gyro_lpf_q) ||
        (t->gyro_lpf_q != 0.0f && !(t->gyro_lpf_q > 0.0f && t->gyro_lpf_q <= 10.0f)))
        return 0;
    if (!mt_is_finite(t->dterm_lpf_hz) ||
        (t->dterm_lpf_hz != 0.0f && !(t->dterm_lpf_hz > 0.0f && t->dterm_lpf_hz <= 2000.0f)))
        return 0;
    return 1;
}

static inline float fc_parity_tune_clampf(float v, float lo, float hi) {
    if (!(v >= lo))
        return lo;
    return v > hi ? hi : v;
}

/* Применить legacy-мультипликаторы cfg.tune к массивам профиля и фильтрам.
 * Ожидает уже валидированный tune (fc_parity_tune_valid). */
static inline void fc_parity_apply_legacy_tune(const fc_tune_params *t, float pid_p[3],
                                               float pid_i[3], float pid_d[3], float pid_ff[3],
                                               float *gyro_lpf_min_hz, float *gyro_lpf_max_hz,
                                               float *dterm_lpf_min_hz, float *dterm_lpf_max_hz) {
    if (!t)
        return;
    static const float def[4][3] = {{0.08f, 0.08f, 0.12f},
                                    {0.20f, 0.20f, 0.30f},
                                    {0.0008f, 0.0008f, 0.0005f},
                                    {0.02f, 0.02f, 0.02f}};
    const float *values[4] = {t->pid_kp, t->pid_ki, t->pid_kd, t->pid_kff};
    float *targets[4] = {pid_p, pid_i, pid_d, pid_ff};
    static const float limits[4] = {500.0f, 500.0f, 1000.0f, 1000.0f};
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 3; i++) {
            float v = values[k][i];
            if (v > 0.0f) {
                targets[k][i] *= v / def[k][i];
                if (targets[k][i] > limits[k])
                    targets[k][i] = limits[k];
            }
        }
    }
    float gyro_factor = (t->gyro_lpf_hz > 0.0f ? t->gyro_lpf_hz : 200.0f) / 200.0f;
    if (t->gyro_lpf_q > 0.0f)
        gyro_factor *= t->gyro_lpf_q / 0.70710678f;
    *gyro_lpf_min_hz = fc_parity_tune_clampf(*gyro_lpf_min_hz * gyro_factor, 10.0f, 2000.0f);
    *gyro_lpf_max_hz =
        fc_parity_tune_clampf(*gyro_lpf_max_hz * gyro_factor, *gyro_lpf_min_hz, 3000.0f);
    float dterm_factor = (t->dterm_lpf_hz > 0.0f ? t->dterm_lpf_hz : 100.0f) / 100.0f;
    *dterm_lpf_min_hz = fc_parity_tune_clampf(*dterm_lpf_min_hz * dterm_factor, 10.0f, 2000.0f);
    *dterm_lpf_max_hz =
        fc_parity_tune_clampf(*dterm_lpf_max_hz * dterm_factor, *dterm_lpf_min_hz, 3000.0f);
}

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_FC_PARITY_TUNE_H */

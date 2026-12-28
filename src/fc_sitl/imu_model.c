/* SPDX-License-Identifier: GPL-3.0-or-later */
/* imu_model.c — общая детерминированная модель шума и вибраций IMU для
 * cleanroom и desktop-бэкенда Betaflight 4.5.1 (T-015, research/02_fc_sitl/imu_model.md;
 * T-212: один экземпляр на контур, общий для CR и BF).
 *
 * Уравнение измерения (imu_model §2/§5.5):
 *   gyro:  M_g*x -> +bias(0,T)+OU -> +ARW -> +v_rot -> +v_frame -> +broadband
 *          -> *S_g -> AAF(biquad) -> UI(first-order) -> quantize/clamp
 *   accel: x -> +bias -> +noise -> +motor vibration -> *S_a -> AAF
 *          -> quantize/clamp
 *
 * Только float32/int, strict-FP флаги, без libm (core_math: mt_sin/mt_exp/
 * mt_roundf/mt_rng_*), без time/rand/malloc/getenv, 0 аллокаций в тике.
 */

#include "imu_model.h"

#include "mt_api/fc_sitl.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define IMU_DT            0.000125f /* 1/8000 c */
#define IMU_DPS_TO_RAD    (MT_PI_F / 180.0f)
#define IMU_G             9.80665f
#define IMU_PHASE_TO_RAD  (MT_TWO_PI / 4294967296.0f)
#define IMU_PHASE_INC     (4294967296.0f * IMU_DT)
#define IMU_FSR_MAX_DPS   2000.0f
#define IMU_AAF_FC_MAX    3600.0f   /* < 0.45*8000 */
#define IMU_RES_Q_MAX     50.0f
#define IMU_BLADE_MAX     64.0f
#define IMU_OVERFLOW_SUSTAIN_TICKS 13u

enum {
    STREAM_ARW = 1,
    STREAM_BI = 2,
    STREAM_ACC = 3,
    STREAM_VIB = 4,
    STREAM_MISALIGN = 5,
    STREAM_PSI = 6,
    STREAM_BUS = 7
};

static float imu_sanitize(float x) {
    return mt_is_finite(x) ? mt_flushf(x) : 0.0f;
}

static float imu_clamp(float x, float lo, float hi) {
    if (!(x == x)) return lo;
    if (x < lo) return lo;
    if (x > hi) return hi;
    return x;
}

static float imu_pos(float x, float def) {
    float v = imu_sanitize(x);
    return v > 0.0f ? v : def;
}

static float imu_copysign(float mag, float sgn) {
    return mt_copysignf(mag, sgn);
}

void fc_imu_model_params_from_fc_config(fc_imu_model_params *out, const void *fc_config_ptr) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!fc_config_ptr) return;
    const fc_config *c = (const fc_config *)fc_config_ptr;
    out->imu_mode = c->imu_mode;
    out->gyro_model = c->gyro_model;
    out->quantize = c->imu.quantize;
    out->clamp_enable = c->imu.clamp_enable;
    out->motor_pole_pairs = c->board.motor_pole_pairs;
    out->aaf_cutoff_hz = c->imu.aaf_cutoff_hz;
    out->ui_filter_bw = c->imu.ui_filter_bw;
    out->odr_hz = c->imu.odr_hz;
    out->master_seed = c->master_seed;

    out->gyro_fsr_dps = c->imu.gyro_fsr_dps;
    out->accel_fsr_g = c->imu.accel_fsr_g;
    out->gyro_arw_dps_sqrthz = c->imu.gyro_arw_dps_sqrthz;
    out->gyro_bias_instability_dps = c->imu.gyro_bias_instability_dps;
    out->gyro_bias_tau_s = c->imu.gyro_bias_tau_s;
    out->gyro_bias0_dps = c->imu.gyro_bias0_dps;
    out->gyro_temp_coeff_dps_per_c = c->imu.temp_coeff_dps_per_c;
    out->temperature_c = c->imu.temperature_c;
    out->gyro_scale_error_ppm = c->imu.gyro_scale_error_ppm;
    out->gyro_misalignment_mrad = c->imu.gyro_misalignment_mrad;
    out->accel_noise_density_mps2_sqrthz = c->imu.accel_noise_density_mps2_sqrthz;
    out->accel_bias_mps2 = c->imu.accel_bias_mps2;
    out->accel_scale_error_ppm = c->imu.accel_scale_error_ppm;
    out->broadband_dps = c->vib.broadband_dps;
    out->accel_vibration_mps2 = c->vib.accel_vibration_mps2;
    out->frame_coupling_dps = c->vib.frame_coupling_dps;
    out->rotor_min_hz = c->vib.rotor_min_hz;
    out->rotor_max_hz = c->vib.rotor_max_hz;
    for (int m = 0; m < 4; m++) {
        for (int h = 0; h < 3; h++) {
            out->motor_harmonic_dps[m][h] = c->vib.motor_harmonic_dps[m][h];
        }
        out->blade_count[m] = c->vib.blade_count[m];
        out->imbalance[m] = c->vib.imbalance[m];
    }
    for (int k = 0; k < 3; k++) {
        out->frame_resonance_hz[k] = c->vib.frame_resonance_hz[k];
        out->frame_q[k] = c->vib.frame_q[k];
    }
}

static void imu_rng_seed_all(fc_imu_model *m, uint64_t seed) {
    mt_rng_seed(&m->st.rng_arw, seed, (uint64_t)STREAM_ARW);
    mt_rng_seed(&m->st.rng_bi, seed, (uint64_t)STREAM_BI);
    mt_rng_seed(&m->st.rng_acc, seed, (uint64_t)STREAM_ACC);
    mt_rng_seed(&m->st.rng_vib, seed, (uint64_t)STREAM_VIB);
    mt_rng_seed(&m->st.rng_misalign, seed, (uint64_t)STREAM_MISALIGN);
    mt_rng_seed(&m->st.rng_psi, seed, (uint64_t)STREAM_PSI);
    mt_rng_seed(&m->st.rng_bus, seed, (uint64_t)STREAM_BUS);
}

void fc_imu_model_configure(fc_imu_model *m, const fc_imu_model_params *p) {
    if (!m) return;
    memset(&m->cfg, 0, sizeof(m->cfg));
    memset(&m->st, 0, sizeof(m->st));
    m->st.temp_valid = 0u;
    if (!p) return;

    const uint64_t seed = p->master_seed;
    imu_rng_seed_all(m, seed);

    m->cfg.configured = 1u;
    /* FC_GYRO_IDEAL — без шума; FC_IMU_EXTERNAL — значения fc_sensors как есть. */
    m->cfg.enabled = (p->imu_mode == 1u && p->gyro_model != 0u) ? 1u : 0u;
    m->cfg.quantize = p->quantize ? 1u : 0u;
    m->cfg.clamp_enable = p->clamp_enable ? 1u : 0u;
    m->cfg.pole_pairs = p->motor_pole_pairs ? p->motor_pole_pairs : 7u;

    uint32_t odr = (uint32_t)p->odr_hz;
    if (odr < 1000u || odr > 8000u) odr = 8000u;
    m->cfg.odr_hz = odr;

    m->cfg.gyro_fsr_dps = imu_pos(p->gyro_fsr_dps, IMU_FSR_MAX_DPS);
    m->cfg.accel_fsr_g = imu_pos(p->accel_fsr_g, 16.0f);
    m->cfg.gyro_fsr_rad = m->cfg.gyro_fsr_dps * IMU_DPS_TO_RAD;
    m->cfg.accel_fsr_mps2 = m->cfg.accel_fsr_g * IMU_G;
    m->cfg.gyro_q_rad = m->cfg.gyro_fsr_rad / 32768.0f;
    m->cfg.accel_q_mps2 = m->cfg.accel_fsr_mps2 / 32768.0f;

    const float sqrt_bw = mt_sqrt((float)odr * 0.5f);
    const float arw_dps = imu_sanitize(p->gyro_arw_dps_sqrthz);
    m->cfg.arw_sigma_rad = arw_dps * sqrt_bw * IMU_DPS_TO_RAD;
    const float acc_dens = imu_sanitize(p->accel_noise_density_mps2_sqrthz);
    m->cfg.accel_noise_sigma = acc_dens * sqrt_bw;

    /* Bias instability: точная дискретизация OU (imu_model §3.2). */
    {
        const float sigma = imu_sanitize(p->gyro_bias_instability_dps);
        const float tau = imu_sanitize(p->gyro_bias_tau_s);
        if (sigma > 0.0f && tau > 0.0f) {
            float a = mt_exp(-IMU_DT / tau);
            if (!(a > 0.0f) || a > 1.0f) a = 1.0f;
            float one_minus = 1.0f - a * a;
            if (one_minus < 0.0f) one_minus = 0.0f;
            m->cfg.bi_on = 1u;
            m->cfg.bi_a = a;
            m->cfg.bi_coeff = sigma * IMU_DPS_TO_RAD * mt_sqrt(one_minus);
        }
    }

    m->cfg.bias0_dps = imu_sanitize(p->gyro_bias0_dps);
    m->cfg.temp_coeff = imu_sanitize(p->gyro_temp_coeff_dps_per_c);
    m->cfg.config_temp_c = mt_is_finite(p->temperature_c) ? p->temperature_c : 25.0f;
    m->st.temp_c = m->cfg.config_temp_c;

    {
        const float ppm = imu_sanitize(p->gyro_scale_error_ppm);
        m->cfg.gyro_scale = 1.0f + ppm * 1.0e-6f;
        const float appm = imu_sanitize(p->accel_scale_error_ppm);
        m->cfg.accel_scale = 1.0f + appm * 1.0e-6f;
        if (!(m->cfg.gyro_scale > 0.0f)) m->cfg.gyro_scale = 1.0f;
        if (!(m->cfg.accel_scale > 0.0f)) m->cfg.accel_scale = 1.0f;
    }
    m->cfg.accel_bias = imu_sanitize(p->accel_bias_mps2);
    m->cfg.broadband_rad = imu_pos(p->broadband_dps, 0.0f) * IMU_DPS_TO_RAD;
    m->cfg.accel_vib = imu_pos(p->accel_vibration_mps2, 0.0f);
    m->cfg.frame_coupling = imu_pos(p->frame_coupling_dps, 0.0f);
    m->cfg.rotor_min_hz = imu_pos(p->rotor_min_hz, 0.0f);
    m->cfg.rotor_max_hz = imu_pos(p->rotor_max_hz, 0.0f);

    for (int mc = 0; mc < 4; mc++) {
        for (int h = 0; h < 3; h++) {
            m->cfg.harmonic[mc][h] = imu_pos(p->motor_harmonic_dps[mc][h], 0.0f);
        }
        m->cfg.blade_count[mc] = imu_clamp(imu_sanitize(p->blade_count[mc]),
                                           0.0f, IMU_BLADE_MAX);
        m->cfg.imbalance[mc] = imu_clamp(imu_sanitize(p->imbalance[mc]), 0.0f, 1.0f);
    }

    /* Misalignment: M = I + E, E_ij ~ N(0, (mrad)^2), i != j (imu_model §3.4). */
    {
        const float mrad = imu_pos(p->gyro_misalignment_mrad, 0.0f);
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                m->st.misalign[i * 3 + j] = (i == j) ? 1.0f : 0.0f;
            }
        }
        if (mrad > 0.0f) {
            const float sigma = mrad * 1.0e-3f;
            for (int i = 0; i < 3; i++) {
                for (int j = 0; j < 3; j++) {
                    if (i == j) continue;
                    m->st.misalign[i * 3 + j] = mt_rng_gauss(&m->st.rng_misalign) * sigma;
                }
            }
        }
    }

    /* Фиксированные фазовые сдвиги гармоник (psi2/psi3) из потока PSI. */
    for (int mc = 0; mc < 4; mc++) {
        m->st.psi2[mc] = mt_rng_f32(&m->st.rng_psi) * MT_TWO_PI;
        m->st.psi3[mc] = mt_rng_f32(&m->st.rng_psi) * MT_TWO_PI;
    }

    /* AAF: Butterworth 2-го порядка (imu_model §5.1). */
    if (p->aaf_cutoff_hz != 0u) {
        float fc = (float)p->aaf_cutoff_hz;
        if (fc > IMU_AAF_FC_MAX) fc = IMU_AAF_FC_MAX;
        if (fc > 10.0f) {
            const float w = MT_PI_F * fc * IMU_DT;
            const float cw = mt_cos(w);
            const float k = mt_sin(w) / (cw > 1.0e-4f ? cw : 1.0e-4f);
            const float q = 0.70710678f;
            const float kk = k * k;
            const float den = 1.0f + k / q + kk;
            m->cfg.aaf_b0 = kk / den;
            m->cfg.aaf_b1 = 2.0f * m->cfg.aaf_b0;
            m->cfg.aaf_b2 = m->cfg.aaf_b0;
            m->cfg.aaf_a1 = 2.0f * (kk - 1.0f) / den;
            m->cfg.aaf_a2 = (1.0f - k / q + kk) / den;
            m->cfg.aaf_on = 1u;
        }
    }

    /* UI-фильтр: 1-й порядок, fc = 0.25*ODR*(bw/15); bw=0 — выключен. */
    {
        uint32_t bw = p->ui_filter_bw;
        if (bw > 15u) bw = 15u;
        if (bw > 0u) {
            const float fc_ui = 0.25f * (float)odr * ((float)bw / 15.0f);
            const float alpha = 1.0f - mt_exp(-MT_TWO_PI * fc_ui * IMU_DT);
            if (alpha > 0.0f) {
                if (alpha > 1.0f) m->cfg.ui_alpha = 1.0f;
                else m->cfg.ui_alpha = alpha;
                m->cfg.ui_on = 1u;
            }
        }
    }

    /* Резонансы рамы: RBJ bandpass (constant 0 dB peak), imu_model §4.2. */
    for (int k = 0; k < 3; k++) {
        float f0 = imu_pos(p->frame_resonance_hz[k], 0.0f);
        float q = imu_pos(p->frame_q[k], 0.0f);
        if (f0 <= 0.0f || q <= 0.0f || f0 >= IMU_AAF_FC_MAX) continue;
        if (q > IMU_RES_Q_MAX) q = IMU_RES_Q_MAX;
        const float w0 = MT_TWO_PI * f0 * IMU_DT;
        const float sn = mt_sin(w0);
        const float cs = mt_cos(w0);
        const float alpha = sn / (2.0f * q);
        const float a0 = 1.0f + alpha;
        if (!(a0 > 0.0f)) continue;
        m->cfg.res_b0[k] = alpha / a0;
        m->cfg.res_b1[k] = 0.0f;
        m->cfg.res_b2[k] = -alpha / a0;
        m->cfg.res_a1[k] = -2.0f * cs / a0;
        m->cfg.res_a2[k] = (1.0f - alpha) / a0;
        m->cfg.res_on[k] = 1u;
    }
}

void fc_imu_model_set_drive(fc_imu_model *m, const float motor_cmd[4],
                            const float esc_erpm[4], uint8_t pole_pairs,
                            float temperature_c, uint8_t temp_valid) {
    if (!m) return;
    for (int i = 0; i < 4; i++) {
        const float c = motor_cmd ? motor_cmd[i] : 0.0f;
        m->st.inp_cmd[i] = imu_clamp(imu_sanitize(c), 0.0f, 1.0f);
        const float e = esc_erpm ? esc_erpm[i] : 0.0f;
        m->st.inp_erpm[i] = imu_pos(e, 0.0f);
    }
    if (pole_pairs != 0u) m->cfg.pole_pairs = pole_pairs;
    if (temp_valid && mt_is_finite(temperature_c)) {
        m->st.temp_valid = 1u;
        m->st.temp_c = mt_flushf(temperature_c);
    } else {
        m->st.temp_valid = 0u;
        m->st.temp_c = m->cfg.config_temp_c;
    }
}

float fc_imu_model_bus_jitter(fc_imu_model *m, float jitter_us) {
    if (!m || !(jitter_us > 0.0f) || !mt_is_finite(jitter_us)) return 0.0f;
    const float u = mt_rng_f32(&m->st.rng_bus);
    return (u * 2.0f - 1.0f) * jitter_us;
}

uint32_t fc_imu_model_status(const fc_imu_model *m) {
    return m ? m->st.status : 0u;
}

/* T-204: устойчивый FSR-триггер по сырому входу гироскопа (до AAF/UI/шума):
 * одиночный 8-кГц контактный пик крэша (кламп max_rate_rad_s) не должен
 * поднимать latch; порог 13 отсчётов = 1625 мкс синхронен с CR. */
static uint32_t imu_update_gyro_overflow(fc_imu_model *m, const float gyro_rad_s[3]) {
    const float trigger = 0.98f * m->cfg.gyro_fsr_rad;
    int above = 0;
    for (int i = 0; i < 3; i++) {
        const float g = imu_sanitize(gyro_rad_s[i]);
        if (mt_fabsf(g) > trigger) above = 1;
    }
    if (above) {
        if (m->st.overflow_above_ticks < IMU_OVERFLOW_SUSTAIN_TICKS)
            m->st.overflow_above_ticks++;
        return (m->st.overflow_above_ticks >= IMU_OVERFLOW_SUSTAIN_TICKS) ? 1u : 0u;
    }
    m->st.overflow_above_ticks = 0u;
    return 0u;
}

/* Biquad DF2T (общие коэффициенты AAF); состояние — 2 float. */
static float imu_biquad(float x, float b0, float b1, float b2, float a1, float a2,
                        float *z1, float *z2) {
    float y = b0 * x + *z1;
    float n1 = b1 * x - a1 * y + *z2;
    float n2 = b2 * x - a2 * y;
    *z1 = mt_flushf(n1);
    *z2 = mt_flushf(n2);
    return mt_flushf(y);
}

static uint32_t imu_phase_inc(float f_hz) {
    if (!(f_hz > 0.0f)) return 0u;
    if (f_hz > 4000.0f) f_hz = 4000.0f;
    const float v = f_hz * IMU_PHASE_INC + 0.5f;
    if (!(v >= 1.0f)) return 0u;
    if (v > 4294967040.0f) return 4294967040u;
    return (uint32_t)v;
}

void fc_imu_model_step(fc_imu_model *m, float gyro_rad_s[3], float accel_m_s2[3]) {
    if (!m || !gyro_rad_s || !accel_m_s2) return;
    m->st.status = 0u;
    if (!m->cfg.configured) return;
    if (!m->cfg.enabled) {
        /* FC_IMU_EXTERNAL/FC_GYRO_IDEAL — модель шума выключена, но FSR-статус
         * переполнения считается по тем же порогам; выходы не меняются. */
        const float alim = m->cfg.accel_fsr_mps2;
        for (int i = 0; i < 3; i++) {
            const float g = imu_sanitize(gyro_rad_s[i]);
            const float a = imu_sanitize(accel_m_s2[i]);
            gyro_rad_s[i] = mt_flushf(g);
            accel_m_s2[i] = mt_flushf(a);
            if (mt_fabsf(a) > 0.98f * alim) m->st.status |= 2u;
        }
        if (imu_update_gyro_overflow(m, gyro_rad_s)) m->st.status |= 1u;
        if (m->st.status) m->st.overflow_count++;
        return;
    }

    m->st.ticks++;

    float g[3], a[3];
    for (int i = 0; i < 3; i++) {
        g[i] = imu_sanitize(gyro_rad_s[i]);
        a[i] = imu_sanitize(accel_m_s2[i]);
    }
    if (imu_update_gyro_overflow(m, g)) m->st.status |= 1u;

    /* ---- Гироскоп: порядок операций imu_model §5.5 ---- */
    float gm[3];
    for (int i = 0; i < 3; i++) {
        const float *row = &m->st.misalign[i * 3];
        gm[i] = row[0] * g[0] + row[1] * g[1] + row[2] * g[2];
    }

    const float temp = m->st.temp_c;
    const float bias_rad = (m->cfg.bias0_dps + m->cfg.temp_coeff * (temp - 25.0f)) *
                           IMU_DPS_TO_RAD;
    if (m->cfg.bi_on) {
        for (int i = 0; i < 3; i++) {
            const float xi = mt_rng_gauss(&m->st.rng_bi);
            m->st.ou_bias[i] = mt_flushf(m->cfg.bi_a * m->st.ou_bias[i] +
                                         m->cfg.bi_coeff * xi);
        }
    }
    for (int i = 0; i < 3; i++) {
        gm[i] = gm[i] + bias_rad + (m->cfg.bi_on ? m->st.ou_bias[i] : 0.0f);
    }

    if (m->cfg.arw_sigma_rad > 0.0f) {
        for (int i = 0; i < 3; i++) {
            gm[i] = gm[i] + m->cfg.arw_sigma_rad * mt_rng_gauss(&m->st.rng_arw);
        }
    }

    float total_dps = 0.0f;
    float cmd_sum = 0.0f;
    for (int mc = 0; mc < 4; mc++) {
        const float cmd = m->st.inp_cmd[mc];
        cmd_sum += cmd;
        if (cmd <= 0.0f) continue;
        const float imb = m->cfg.imbalance[mc];
        float f_hz = 0.0f;
        if (m->st.inp_erpm[mc] > 0.0f && m->cfg.pole_pairs > 0u) {
            f_hz = m->st.inp_erpm[mc] / ((float)m->cfg.pole_pairs * 60.0f);
        } else if (m->cfg.rotor_max_hz > m->cfg.rotor_min_hz) {
            f_hz = m->cfg.rotor_min_hz +
                   cmd * (m->cfg.rotor_max_hz - m->cfg.rotor_min_hz);
        } else if (m->cfg.rotor_max_hz > 0.0f) {
            f_hz = cmd * m->cfg.rotor_max_hz;
        }
        const uint32_t inc = imu_phase_inc(f_hz);
        m->st.phase[mc] += inc;
        const float phi = (float)m->st.phase[mc] * IMU_PHASE_TO_RAD;
        const float s1 = mt_sin(phi);
        const float s2 = mt_sin(2.0f * phi + m->st.psi2[mc]);
        const float s3 = mt_sin(m->cfg.blade_count[mc] * phi + m->st.psi3[mc]);
        const float h1 = m->cfg.harmonic[mc][0];
        const float h2 = m->cfg.harmonic[mc][1];
        const float h3 = m->cfg.harmonic[mc][2];
        const float a1_amp = h1 * (0.2f + 0.8f * cmd * cmd) * (1.0f + 0.5f * imb);
        const float a2_amp = h2 * (0.1f + 0.9f * cmd * cmd) * (1.0f + imb);
        const float a3_amp = h3 * cmd * mt_sqrt(cmd);
        const float v = a1_amp * s1 + a2_amp * s2 + a3_amp * s3;
        total_dps = total_dps + v;
    }
    float v_frame_dps = 0.0f;
    if (total_dps != 0.0f && m->cfg.frame_coupling > 0.0f) {
        const float x = m->cfg.frame_coupling * total_dps;
        for (int k = 0; k < 3; k++) {
            if (!m->cfg.res_on[k]) continue;
            const float y = imu_biquad(x, m->cfg.res_b0[k], m->cfg.res_b1[k],
                                       m->cfg.res_b2[k], m->cfg.res_a1[k],
                                       m->cfg.res_a2[k],
                                       &m->st.res_z[k][0], &m->st.res_z[k][1]);
            v_frame_dps = v_frame_dps + y;
        }
    }
    const float v_rot_rad = total_dps * IMU_DPS_TO_RAD;
    const float v_frame_rad = v_frame_dps * IMU_DPS_TO_RAD;
    for (int i = 0; i < 3; i++) {
        gm[i] = gm[i] + v_rot_rad + v_frame_rad;
    }

    if (m->cfg.broadband_rad > 0.0f) {
        for (int i = 0; i < 3; i++) {
            gm[i] = gm[i] + m->cfg.broadband_rad * mt_rng_gauss(&m->st.rng_vib);
        }
    }

    if (m->cfg.gyro_scale != 1.0f) {
        for (int i = 0; i < 3; i++) gm[i] = gm[i] * m->cfg.gyro_scale;
    }

    if (m->cfg.aaf_on) {
        for (int i = 0; i < 3; i++) {
            gm[i] = imu_biquad(gm[i], m->cfg.aaf_b0, m->cfg.aaf_b1, m->cfg.aaf_b2,
                               m->cfg.aaf_a1, m->cfg.aaf_a2,
                               &m->st.g_aaf[i][0], &m->st.g_aaf[i][1]);
        }
    }

    if (m->cfg.ui_on) {
        for (int i = 0; i < 3; i++) {
            const float y = mt_flushf(m->st.g_ui[i] +
                                      m->cfg.ui_alpha * (gm[i] - m->st.g_ui[i]));
            m->st.g_ui[i] = y;
            gm[i] = y;
        }
    }

    const float gyro_lim = m->cfg.gyro_fsr_rad;
    for (int i = 0; i < 3; i++) {
        if (m->cfg.quantize && m->cfg.gyro_q_rad > 0.0f) {
            gm[i] = mt_roundf(gm[i] / m->cfg.gyro_q_rad) * m->cfg.gyro_q_rad;
        }
        const float ab = mt_fabsf(gm[i]);
        if (m->cfg.clamp_enable && ab > gyro_lim) {
            gm[i] = imu_copysign(gyro_lim, gm[i]);
        }
        gyro_rad_s[i] = mt_flushf(gm[i]);
    }

    /* ---- Акселерометр ---- */
    float am[3];
    for (int i = 0; i < 3; i++) am[i] = a[i] + m->cfg.accel_bias;
    if (m->cfg.accel_noise_sigma > 0.0f) {
        for (int i = 0; i < 3; i++) {
            am[i] = am[i] + m->cfg.accel_noise_sigma * mt_rng_gauss(&m->st.rng_acc);
        }
    }
    const float cmd_mean = cmd_sum * 0.25f;
    if (m->cfg.accel_vib > 0.0f && cmd_mean > 0.0f) {
        for (int i = 0; i < 3; i++) {
            am[i] = am[i] + m->cfg.accel_vib * cmd_mean * mt_rng_gauss(&m->st.rng_vib);
        }
    }
    if (m->cfg.accel_scale != 1.0f) {
        for (int i = 0; i < 3; i++) am[i] = am[i] * m->cfg.accel_scale;
    }
    if (m->cfg.aaf_on) {
        for (int i = 0; i < 3; i++) {
            am[i] = imu_biquad(am[i], m->cfg.aaf_b0, m->cfg.aaf_b1, m->cfg.aaf_b2,
                               m->cfg.aaf_a1, m->cfg.aaf_a2,
                               &m->st.a_aaf[i][0], &m->st.a_aaf[i][1]);
        }
    }
    const float acc_lim = m->cfg.accel_fsr_mps2;
    for (int i = 0; i < 3; i++) {
        if (m->cfg.quantize && m->cfg.accel_q_mps2 > 0.0f) {
            am[i] = mt_roundf(am[i] / m->cfg.accel_q_mps2) * m->cfg.accel_q_mps2;
        }
        const float ab = mt_fabsf(am[i]);
        if (ab > 0.98f * acc_lim) m->st.status |= 2u;
        if (m->cfg.clamp_enable && ab > acc_lim) {
            am[i] = imu_copysign(acc_lim, am[i]);
        }
        accel_m_s2[i] = mt_flushf(am[i]);
    }
    if (m->st.status) m->st.overflow_count++;
}

typedef struct {
    uint8_t *p;
    size_t n;
    size_t cap;
    int overflow;
} imu_sbuf;

static void sb_u32(imu_sbuf *b, uint32_t v) {
    if (b->n + 4u > b->cap) { b->overflow = 1; return; }
    b->p[b->n++] = (uint8_t)(v & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 8) & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 16) & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 24) & 0xFFu);
}

static void sb_u64(imu_sbuf *b, uint64_t v) {
    sb_u32(b, (uint32_t)(v & 0xFFFFFFFFu));
    sb_u32(b, (uint32_t)(v >> 32));
}

static void sb_f32(imu_sbuf *b, float v) {
    sb_u32(b, mt_f32_bits(v));
}

static void sb_rng(imu_sbuf *b, const mt_rng *r) {
    for (int i = 0; i < 4; i++) sb_u64(b, r->s[i]);
}

size_t fc_imu_model_serialize(const fc_imu_model *m, uint8_t *out, size_t cap) {
    if (!m || !out) return 0u;
    if (!m->cfg.configured || !m->cfg.enabled) return 0u;
    imu_sbuf b;
    b.p = out;
    b.n = 0u;
    b.cap = cap;
    b.overflow = 0;

    sb_rng(&b, &m->st.rng_arw);
    sb_rng(&b, &m->st.rng_bi);
    sb_rng(&b, &m->st.rng_acc);
    sb_rng(&b, &m->st.rng_vib);
    sb_rng(&b, &m->st.rng_misalign);
    sb_rng(&b, &m->st.rng_psi);
    sb_rng(&b, &m->st.rng_bus);
    for (int i = 0; i < 3; i++) sb_f32(&b, m->st.ou_bias[i]);
    for (int i = 0; i < 4; i++) sb_f32(&b, m->st.psi2[i]);
    for (int i = 0; i < 4; i++) sb_f32(&b, m->st.psi3[i]);
    for (int i = 0; i < 4; i++) sb_u32(&b, m->st.phase[i]);
    for (int i = 0; i < 9; i++) sb_f32(&b, m->st.misalign[i]);
    for (int i = 0; i < 3; i++) {
        sb_f32(&b, m->st.g_aaf[i][0]);
        sb_f32(&b, m->st.g_aaf[i][1]);
        sb_f32(&b, m->st.a_aaf[i][0]);
        sb_f32(&b, m->st.a_aaf[i][1]);
        sb_f32(&b, m->st.g_ui[i]);
    }
    for (int k = 0; k < 3; k++) {
        sb_f32(&b, m->st.res_z[k][0]);
        sb_f32(&b, m->st.res_z[k][1]);
    }
    sb_u32(&b, m->st.status);
    sb_u32(&b, m->st.overflow_count);
    sb_u32(&b, m->st.ticks);
    return b.overflow ? 0u : b.n;
}

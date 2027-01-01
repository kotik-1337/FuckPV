/* as_voice.c — базовая детерминированная генерация audio_synth (T-254): 4 ротора
 * (BPF-гармоники по профилю + f_e + широкополосный шум), beep-голос, impact-огухание,
 * respawn fade-in. Полная модель слоёв и стартовых последовательностей — T-256. */
#include "audio_internal.h"

static const uint32_t AS_ROTOR_SEEDS[AS_MOTORS] = {0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u,
                                                   0x27D4EB2Fu};
static const float AS_HARM_WEIGHTS[3] = {1.0f, 0.45f, 0.25f};

void as__voice_reset(as_state* s) {
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        s->phase_e[i] = 0x85EBCA6Bu * (i + 1u);
        for (uint32_t k = 0; k < 3u; ++k) {
            s->phase_bp[i][k] = 0x9E3779B9u * (i * 7u + k + 1u);
            s->inc_bp[i][k] = 0u;
            s->harm_w[i][k] = 0.0f;
        }
        s->inc_e[i] = 0u;
        s->rotor_harm_count[i] = 0;
        s->rotor_amp[i] = 0.0f;
        s->pan_l[i] = 0.70710678f;
        s->pan_r[i] = 0.70710678f;
        s->rng_rotor[i] = AS_ROTOR_SEEDS[i];
        s->noise_lp[i] = 0.0f;
    }
    s->impact_env = 0.0f;
    s->impact_decay = mt_exp(-1.0f / (0.08f * (float)AS_FS));
    s->impact_phase = 0u;
    s->impact_inc = as_freq_to_inc(90.0f);
    s->impact_rng = 0x165667B1u;
    s->impact_lp = 0.0f;
    s->impact_extra_strength = 0.0f;

    s->respawn_gain = 1.0f;
    s->respawn_step = 0.0f;
    s->respawn_left = 0u;

    s->beep_active = 0;
    s->beep_phase = 0u;
    s->beep_inc = 0u;
    s->beep_pos = 0u;
    s->beep_total = 0u;
    s->beep_atk = 0u;
    s->beep_rel = 0u;
    s->beep_amp = 0.0f;
    s->beep_freq_hz = 0.0f;
    s->block_active_voices = 0u;
}

void as__voice_start_beep(as_state* s, float freq_hz, float duration_ms, float amp_scale) {
    if (s == NULL || (s->flags & AS_FLAG_DISABLE_BEEP) != 0u) return;
    if (!mt_is_finite(freq_hz) || !mt_is_finite(duration_ms)) return;
    float f = mt_clampf(freq_hz, 20.0f, 0.45f * (float)AS_FS);
    float d = mt_clampf(duration_ms, 10.0f, 2000.0f);
    uint32_t total = (uint32_t)(d * 48.0f + 0.5f);
    if (total < 480u) total = 480u;
    if (total > 96000u) total = 96000u;
    uint32_t atk = total / 4u;
    if (atk > 192u) atk = 192u;
    if (atk < 1u) atk = 1u;
    uint32_t rel = total / 4u;
    if (rel > 384u) rel = 384u;
    if (rel < 1u) rel = 1u;

    float bs = (float)s->desc_cur.beep_strength;
    float scale = mt_clampf(bs / 40.0f, 0.0f, 2.0f);
    float amp = amp_scale * scale;
    if (!mt_is_finite(amp) || amp < 0.0f) amp = 0.0f;
    if (amp > 1.0f) amp = 1.0f;

    s->beep_freq_hz = f;
    s->beep_inc = as_freq_to_inc(f);
    s->beep_phase = 0u;
    s->beep_pos = 0u;
    s->beep_total = total;
    s->beep_atk = atk;
    s->beep_rel = rel;
    s->beep_amp = amp;
    s->beep_active = 1;
}

void as__voice_trigger_impact(as_state* s, float strength, uint8_t surface) {
    if (s == NULL) return;
    float add = mt_is_finite(strength) ? mt_clampf(strength, 0.0f, 1.0f) : 0.0f;
    if (surface == 1u) add *= 1.1f;
    else if (surface == 2u) add *= 0.6f;
    s->impact_env += add;
    if (s->impact_env > 1.5f) s->impact_env = 1.5f;
    s->impact_extra_strength = add;
}

void as__voice_trigger_respawn(as_state* s) {
    if (s == NULL) return;
    as__voice_reset(s);
    s->respawn_gain = 0.0f;
    s->respawn_left = (uint32_t)(0.100f * (float)AS_FS + 0.5f);
    if (s->respawn_left == 0u) s->respawn_left = 1u;
    s->respawn_step = 1.0f / (float)s->respawn_left;
}

void as__voice_update_block(as_state* s, uint32_t frames) {
    (void)frames;
    const as_drone_desc* d = &s->desc_cur;
    int prof = (int)s->profile_cur;
    int max_h = (prof == (int)AS_PROFILE_LOW) ? 1 :
                ((prof == (int)AS_PROFILE_MEDIUM) ? 2 : 3);
    const float fmax = 0.45f * (float)AS_FS;
    uint32_t active = 0u;

    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        float arpm = mt_fabsf(s->sm.rpm[i]);
        float rpm_max = d->rpm_max[i];
        if (!(rpm_max > 0.0f)) rpm_max = 40000.0f;
        float norm = mt_clampf(arpm / rpm_max, 0.0f, 1.0f);
        float cmd = mt_clampf(s->sm.cmd[i], 0.0f, 1.0f);
        int active_rotor = (arpm > 500.0f || cmd > 0.01f);
        float amp = 0.0f;
        if (active_rotor) {
            float cmd_term = 0.28f * cmd * (0.3f + 0.7f * norm) + 0.02f * cmd;
            float idle = (arpm > 500.0f) ? 0.02f : 0.0f;
            amp = d->motor_gain * (cmd_term + idle);
            if (!(amp > 0.0f) || !mt_is_finite(amp)) amp = 0.0f;
        }
        s->rotor_amp[i] = amp;
        if (amp > 0.0f) active++;

        float fm = arpm / 60.0f;
        float fbp = (float)d->blades[i] * fm;
        int nh = 0;
        for (int k = 0; k < 3; ++k) {
            if (k < max_h) {
                float fk = fbp * (float)(k + 1);
                if (fk > 0.0f && fk < fmax) {
                    s->inc_bp[i][k] = as_freq_to_inc(fk);
                    s->harm_w[i][k] = AS_HARM_WEIGHTS[k];
                    nh++;
                } else {
                    s->inc_bp[i][k] = 0u;
                    s->harm_w[i][k] = 0.0f;
                }
            } else {
                s->inc_bp[i][k] = 0u;
                s->harm_w[i][k] = 0.0f;
            }
        }
        s->rotor_harm_count[i] = nh;

        float fe = (float)d->pole_pairs[i] * fm;
        s->inc_e[i] = (fe > 0.0f && fe < fmax) ? as_freq_to_inc(fe) : 0u;

        float pan = mt_clampf(d->rotor_pos_frd[i][1] / 0.30f, -0.6f, 0.6f);
        float ang = (pan + 1.0f) * (MT_PI_F * 0.25f);
        s->pan_l[i] = mt_cos(ang);
        s->pan_r[i] = mt_sin(ang);
    }

    if (s->beep_active) s->beep_inc = as_freq_to_inc(s->beep_freq_hz);
    if (s->beep_active) active++;
    if (s->impact_env > 1.0e-4f) active++;
    if (active > s->max_voices) active = s->max_voices;
    s->block_active_voices = active;
    as_atomic_store_u32(&s->active_voices, active);
    s->impact_decay = mt_exp(-1.0f / (0.08f * (float)AS_FS));
}

void as__voice_render(as_state* s, float* out_l, float* out_r, uint32_t n) {
    const float* tbl = s->sine;
    const int disable_noise = (s->flags & AS_FLAG_DISABLE_NOISE) != 0u;
    for (uint32_t j = 0; j < n; ++j) {
        float l = 0.0f;
        float r = 0.0f;

        for (uint32_t i = 0; i < AS_MOTORS; ++i) {
            float amp = s->rotor_amp[i];
            int nh = s->rotor_harm_count[i];
            if (amp <= 0.0f && nh <= 0 && s->inc_e[i] == 0u) continue;
            float v = 0.0f;
            for (int k = 0; k < nh; ++k) {
                v += s->harm_w[i][k] * as_sine_lookup(tbl, s->phase_bp[i][k]);
                s->phase_bp[i][k] += s->inc_bp[i][k];
            }
            if (s->inc_e[i] != 0u) {
                v += 0.25f * as_sine_lookup(tbl, s->phase_e[i]);
                s->phase_e[i] += s->inc_e[i];
            }
            if (!disable_noise && amp > 0.0f) {
                float white = as_white_from_u32(as_xorshift32(&s->rng_rotor[i]));
                s->noise_lp[i] += (white - s->noise_lp[i]) * 0.25f;
                v += 0.18f * s->noise_lp[i];
            }
            v *= amp;
            l += v * s->pan_l[i];
            r += v * s->pan_r[i];
        }

        if (s->beep_active) {
            float env = 1.0f;
            if (s->beep_pos < s->beep_atk)
                env = (float)(s->beep_pos + 1u) / (float)s->beep_atk;
            uint32_t rem = s->beep_total - s->beep_pos;
            if (rem <= s->beep_rel) {
                float rv = (float)rem / (float)s->beep_rel;
                if (rv < env) env = rv;
            }
            float v = as_sine_lookup(tbl, s->beep_phase) * s->beep_amp * env;
            l += v;
            r += v;
            s->beep_phase += s->beep_inc;
            s->beep_pos++;
            if (s->beep_pos >= s->beep_total) s->beep_active = 0;
        }

        if (s->impact_env > 0.0f) {
            s->impact_phase += s->impact_inc;
            float osc = as_sine_lookup(tbl, s->impact_phase);
            float white = as_white_from_u32(as_xorshift32(&s->impact_rng));
            s->impact_lp += (white - s->impact_lp) * 0.1f;
            float v = s->impact_env * (0.5f * osc + 0.6f * s->impact_lp);
            l += v;
            r += v;
            s->impact_env *= s->impact_decay;
            if (s->impact_env < 1.0e-4f) s->impact_env = 0.0f;
        }

        if (s->respawn_left > 0u) {
            s->respawn_gain += s->respawn_step;
            if (s->respawn_gain > 1.0f) s->respawn_gain = 1.0f;
            s->respawn_left--;
        }
        float fade = s->respawn_gain;
        if (!mt_is_finite(fade)) fade = 1.0f;
        out_l[j] = l * fade;
        out_r[j] = r * fade;
    }
}

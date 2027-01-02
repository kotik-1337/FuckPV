/* as_core.c — ядро audio_synth (T-254): синглтон, конфигурация, seqlock-телеметрия,
 * статистика, кольцо микрофона и блок-цикл as_render. */
#include "audio_internal.h"

#include <stdint.h>
#include <string.h>

as_state as__g;

static const float AS_DEF_MODES_HZ[AS_FRAME_MODES_MAX] = {118.0f, 214.0f, 342.0f,
                                                          520.0f, 760.0f, 1040.0f};
static const float AS_DEF_MODES_Q[AS_FRAME_MODES_MAX] = {12.0f, 14.0f, 16.0f, 18.0f, 16.0f, 14.0f};
static const float AS_DEF_MODES_GAIN[AS_FRAME_MODES_MAX] = {1.0f, 0.75f, 0.6f, 0.45f, 0.3f, 0.2f};
static const float AS_DEF_ROTOR_POS[AS_MOTORS][3] = {
    {0.105f, 0.105f, 0.0f},
    {-0.105f, -0.105f, 0.0f},
    {0.105f, -0.105f, 0.0f},
    {-0.105f, 0.105f, 0.0f}};

#define AS_ALLOWED_FLAGS                                                                    \
    (AS_FLAG_MUTED | AS_FLAG_DISABLE_WIND | AS_FLAG_DISABLE_WHISTLE | AS_FLAG_DISABLE_MODAL | \
     AS_FLAG_DISABLE_NOISE | AS_FLAG_NO_SMOOTHING | AS_FLAG_FORCE_MONO |                    \
     AS_FLAG_DISABLE_BEEP | AS_FLAG_DISABLE_POSTFX)

static uint32_t as__resolve_profile(uint32_t p) {
#if defined(__EMSCRIPTEN__)
    const uint32_t auto_profile = (uint32_t)AS_PROFILE_LOW;
#else
    const uint32_t auto_profile = (uint32_t)AS_PROFILE_MEDIUM;
#endif
    return (p == (uint32_t)AS_PROFILE_AUTO) ? auto_profile : p;
}

static void as__default_desc(as_drone_desc* d) {
    memset(d, 0, sizeof(*d));
    d->struct_size = (uint32_t)sizeof(as_drone_desc);
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        d->pole_pairs[i] = 7u;
        d->blades[i] = 3u;
        d->pwm_khz[i] = 24u;
        d->spin_dir[i] = 0u;
        d->rotor_pos_frd[i][0] = AS_DEF_ROTOR_POS[i][0];
        d->rotor_pos_frd[i][1] = AS_DEF_ROTOR_POS[i][1];
        d->rotor_pos_frd[i][2] = AS_DEF_ROTOR_POS[i][2];
        d->rpm_max[i] = 40000.0f;
    }
    d->prop_dia_m = 0.127f;
    d->frame_mode_count = AS_FRAME_MODES_MAX;
    for (uint32_t k = 0; k < AS_FRAME_MODES_MAX; ++k) {
        d->frame_modes_hz[k] = AS_DEF_MODES_HZ[k];
        d->frame_modes_q[k] = AS_DEF_MODES_Q[k];
        d->frame_modes_gain[k] = AS_DEF_MODES_GAIN[k];
    }
    d->motor_gain = 1.0f;
    d->wind_gain_coeff = 1.0f / 900.0f;
    d->wind_lp_hz_min = 250.0f;
    d->wind_lp_hz_per_ms = 16.0f;
    d->whistle_hz_ratio = 2.0f;
    d->whistle_q = 18.0f;
    d->whistle_gain = 0.10f;
    d->esc_gain = 0.05f;
    d->_reserved[0] = 0.0f;
    d->_reserved[1] = 0.0f;
    d->_reserved[2] = 0.0f;
    /* v1.1 */
    d->prop_pitch_m = 0.11684f;
    d->beep_firmware = AS_BEEP_FIRMWARE_BLUEJAY;
    d->beep_strength = 40u;
    d->startup_beep_enable = 1u;
    d->beacon_enable = 1u;
    d->beacon_delay_s = 600.0f;
    /* v1.2 */
    d->prop_gain = 1.0f;
    d->beep_source = AS_BEEP_SOURCE_SYNTH;
}

static int as__norm_ranged(float* v, float def, float lo, float hi) {
    float x = *v;
    if (x == 0.0f) x = def;
    if (!mt_is_finite(x) || x < lo || x > hi) return MT_ERR_INVALID;
    *v = x;
    return MT_OK;
}

/* Валидация и нормализация as_drone_desc (legacy 208, legacy 348 и полный 356). */
static int as__normalize_desc(const as_drone_desc* in, as_drone_desc* out) {
    if (in == NULL || out == NULL) return MT_ERR_INVALID;
    if (in->struct_size == AS_LEGACY_DRONE_DESC_SIZE) {
        as_drone_desc def;
        as__default_desc(&def);
        memset(out, 0, sizeof(*out));
        memcpy(out, in, AS_LEGACY_DRONE_DESC_SIZE);
        out->struct_size = (uint32_t)sizeof(as_drone_desc);
        out->prop_pitch_m = def.prop_pitch_m;
        out->beep_firmware = def.beep_firmware;
        out->beep_strength = def.beep_strength;
        out->startup_beep_enable = def.startup_beep_enable;
        out->beacon_enable = def.beacon_enable;
        out->beacon_delay_s = def.beacon_delay_s;
        memcpy(out->melody, def.melody, AS_BEEP_MELODY_BYTES);
        out->prop_gain = def.prop_gain;
        out->beep_source = def.beep_source;
    } else if (in->struct_size == AS_LEGACY_V11_DRONE_DESC_SIZE) {
        as_drone_desc def;
        as__default_desc(&def);
        memset(out, 0, sizeof(*out));
        memcpy(out, in, AS_LEGACY_V11_DRONE_DESC_SIZE);
        out->struct_size = (uint32_t)sizeof(as_drone_desc);
        out->prop_gain = def.prop_gain;
        out->beep_source = def.beep_source;
    } else if (in->struct_size == (uint32_t)sizeof(as_drone_desc)) {
        *out = *in;
    } else {
        return MT_ERR_INVALID;
    }

    for (uint32_t r = 0; r < 3u; ++r) {
        if (out->_reserved[r] != 0.0f) return MT_ERR_INVALID;
    }

    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        if (out->pole_pairs[i] == 0u) out->pole_pairs[i] = 7u;
        if (out->pole_pairs[i] > 32u) return MT_ERR_INVALID;
        if (out->blades[i] == 0u) out->blades[i] = 3u;
        if (out->blades[i] > 8u) return MT_ERR_INVALID;
        if (out->pwm_khz[i] == 0u) out->pwm_khz[i] = 24u;
        if (out->pwm_khz[i] != 24u && out->pwm_khz[i] != 48u && out->pwm_khz[i] != 96u)
            return MT_ERR_INVALID;
        if (out->spin_dir[i] > 1u) return MT_ERR_INVALID;
        for (uint32_t c = 0; c < 3u; ++c) {
            float v = out->rotor_pos_frd[i][c];
            if (!mt_is_finite(v) || mt_fabsf(v) > 10.0f) return MT_ERR_INVALID;
        }
        if (out->rpm_max[i] == 0.0f) out->rpm_max[i] = 40000.0f;
        if (!mt_is_finite(out->rpm_max[i]) || out->rpm_max[i] < 100.0f ||
            out->rpm_max[i] > 200000.0f)
            return MT_ERR_INVALID;
    }

    if (as__norm_ranged(&out->prop_dia_m, 0.127f, 0.01f, 1.0f) != MT_OK) return MT_ERR_INVALID;

    if (out->frame_mode_count == 0u) {
        out->frame_mode_count = AS_FRAME_MODES_MAX;
        for (uint32_t k = 0; k < AS_FRAME_MODES_MAX; ++k) {
            out->frame_modes_hz[k] = AS_DEF_MODES_HZ[k];
            out->frame_modes_q[k] = AS_DEF_MODES_Q[k];
            out->frame_modes_gain[k] = AS_DEF_MODES_GAIN[k];
        }
    } else if (out->frame_mode_count > AS_FRAME_MODES_MAX) {
        return MT_ERR_INVALID;
    }
    for (uint32_t k = 0; k < out->frame_mode_count; ++k) {
        float f = out->frame_modes_hz[k];
        float q = out->frame_modes_q[k];
        float g = out->frame_modes_gain[k];
        if (!mt_is_finite(f) || f <= 0.0f || f >= 0.45f * (float)AS_FS) return MT_ERR_INVALID;
        if (!mt_is_finite(q) || q < 1.0f || q > 64.0f) return MT_ERR_INVALID;
        if (!mt_is_finite(g) || g < 0.0f || g > 100.0f) return MT_ERR_INVALID;
    }

    if (as__norm_ranged(&out->motor_gain, 1.0f, 0.0f, 10.0f) != MT_OK) return MT_ERR_INVALID;
    if (as__norm_ranged(&out->wind_gain_coeff, 1.0f / 900.0f, 1.0e-9f, 10.0f) != MT_OK)
        return MT_ERR_INVALID;
    if (as__norm_ranged(&out->wind_lp_hz_min, 250.0f, 1.0f, 20000.0f) != MT_OK)
        return MT_ERR_INVALID;
    if (as__norm_ranged(&out->wind_lp_hz_per_ms, 16.0f, 0.001f, 1000.0f) != MT_OK)
        return MT_ERR_INVALID;
    if (as__norm_ranged(&out->whistle_hz_ratio, 2.0f, 0.1f, 16.0f) != MT_OK) return MT_ERR_INVALID;
    if (as__norm_ranged(&out->whistle_q, 18.0f, 0.5f, 100.0f) != MT_OK) return MT_ERR_INVALID;
    if (as__norm_ranged(&out->whistle_gain, 0.10f, 0.0f, 10.0f) != MT_OK) return MT_ERR_INVALID;
    if (as__norm_ranged(&out->esc_gain, 0.05f, 0.0f, 10.0f) != MT_OK) return MT_ERR_INVALID;

    /* v1.1 поля */
    if (as__norm_ranged(&out->prop_pitch_m, 0.11684f, 0.001f, 1.0f) != MT_OK)
        return MT_ERR_INVALID;
    if (out->beep_firmware > AS_BEEP_FIRMWARE_CUSTOM) return MT_ERR_INVALID;
    if (out->beep_strength == 0u) out->beep_strength = 40u;
    if (out->startup_beep_enable > 1u) return MT_ERR_INVALID;
    if (out->beacon_enable > 1u) return MT_ERR_INVALID;
    if (as__norm_ranged(&out->beacon_delay_s, 600.0f, 0.0f, 86400.0f) != MT_OK)
        return MT_ERR_INVALID;

    /* v1.2 поля */
    if (as__norm_ranged(&out->prop_gain, 1.0f, 0.0f, 10.0f) != MT_OK) return MT_ERR_INVALID;
    if (out->beep_source > AS_BEEP_SOURCE_FIRMWARE) return MT_ERR_INVALID;
    return MT_OK;
}

static void as__stats_clear(as_state* s) {
    as_atomic_store_u64(&s->blocks_rendered, 0u);
    as_atomic_store_u64(&s->seqlock_retries, 0u);
    as_atomic_store_u64(&s->dropped_impacts, 0u);
    as_atomic_store_u64(&s->dropped_events, 0u);
    as_atomic_store_u64(&s->events_processed, 0u);
    as_atomic_store_u32(&s->active_voices, 0u);
    as_atomic_store_u32(&s->underruns, 0u);
    as_atomic_store_u32(&s->limiter_blocks, 0u);
    as_atomic_store_u32(&s->peak_bits, 0u);
    s->peak_abs_local = 0.0f;
    s->block_active_voices = 0u;
}

int as_init(const as_config* cfg, uint32_t sample_rate, uint32_t max_voices) {
    uint32_t sr = AS_SAMPLE_RATE_DEFAULT;
    uint32_t voices = AS_MAX_VOICES_DEFAULT;
    float master_gain = 0.8f;
    uint32_t profile = (uint32_t)AS_PROFILE_AUTO;
    uint32_t channels = 2u;
    uint32_t block_frames = 0u;
    uint32_t flags = 0u;
    float ceiling = 0.89f;

    if (cfg != NULL) {
        if (cfg->struct_size != (uint32_t)sizeof(as_config)) return MT_ERR_INVALID;
        for (uint32_t r = 0; r < 3u; ++r) {
            if (cfg->_reserved[r] != 0.0f) return MT_ERR_INVALID;
        }
        sr = cfg->sample_rate;
        voices = cfg->max_voices;
        master_gain = cfg->master_gain;
        profile = cfg->profile;
        channels = cfg->channels;
        block_frames = cfg->block_frames;
        flags = cfg->flags;
        ceiling = cfg->limiter_ceiling;
        if (!mt_is_finite(master_gain) || master_gain < 0.0f || master_gain > 1.5f)
            return MT_ERR_INVALID;
        if (profile != (uint32_t)AS_PROFILE_LOW && profile != (uint32_t)AS_PROFILE_MEDIUM &&
            profile != (uint32_t)AS_PROFILE_HIGH && profile != (uint32_t)AS_PROFILE_AUTO)
            return MT_ERR_INVALID;
        if (channels != 1u && channels != 2u) return MT_ERR_INVALID;
        if (block_frames != 0u) {
            if (block_frames < 256u || block_frames > 512u || (block_frames % 32u) != 0u)
                return MT_ERR_INVALID;
        }
        if ((flags & ~((uint32_t)AS_ALLOWED_FLAGS)) != 0u) return MT_ERR_INVALID;
        if (ceiling == 0.0f) {
            ceiling = 0.89f;
        } else if (!mt_is_finite(ceiling) || ceiling < 0.1f || ceiling > 1.0f) {
            return MT_ERR_INVALID;
        }
    }
    if (sample_rate != 0u) sr = sample_rate;
    if (sr == 0u) sr = AS_SAMPLE_RATE_DEFAULT;
    if (sr != AS_SAMPLE_RATE_DEFAULT) return MT_ERR_INVALID;
    if (max_voices != 0u) voices = max_voices;
    if (voices == 0u) voices = AS_MAX_VOICES_DEFAULT;
    if (voices > AS_MAX_VOICES_DEFAULT) return MT_ERR_INVALID;

    uint32_t prof_cur = as__resolve_profile(profile);
    if (block_frames == 0u) {
        block_frames = (prof_cur == (uint32_t)AS_PROFILE_LOW) ? 512u :
                       (uint32_t)AS_BLOCK_FRAMES_DEFAULT;
    }
    if (block_frames < 256u || block_frames > 512u || (block_frames % 32u) != 0u)
        return MT_ERR_INVALID;

    as_state* s = &as__g;
    memset(s, 0, sizeof(*s));
    s->sample_rate = AS_FS;
    s->max_voices = voices;
    s->base_channels = (uint8_t)channels;
    s->block_frames = (uint16_t)block_frames;
    s->flags = flags;
    s->limiter_ceiling = ceiling;
    {
        uint64_t num = (uint64_t)AS_TELEMETRY_TIMEOUT_MS * (uint64_t)AS_FS;
        uint64_t den = (uint64_t)s->block_frames * 1000ull;
        uint64_t blocks = (num + den - 1ull) / den;
        if (blocks == 0ull) blocks = 1ull;
        s->timeout_blocks = (uint32_t)blocks;
    }
    as_atomic_store_u32(&s->master_gain_bits, as_f32_bits(master_gain));
    as_atomic_store_u32(&s->muted, 0u);
    as_atomic_store_u32(&s->profile_target, profile);
    as_atomic_store_u32(&s->os_target, 0u); /* T-266: Auto по умолчанию */
    s->profile_cur = (uint8_t)prof_cur;

    as__default_desc(&s->desc_cur);
    s->desc_buf = s->desc_cur;
    s->desc_seq = 0u;
    s->desc_applied = 0u;

    for (uint32_t k = 0; k < AS_SINE_SIZE; ++k) {
        float angle = MT_TWO_PI * ((float)k / (float)AS_SINE_SIZE);
        s->sine[k] = mt_sin(angle);
    }
    s->sine[AS_SINE_SIZE] = s->sine[0];

    /* T-261/T-266: band-limited saw-таблицы supersaw для K=2/4/6/8/12
     * (RMS-нормировка 1/sqrt(sum_{h<=K} 1/h^2); h-я гармоника с весом 1/h). */
    {
        static const int k_harm[AS_SAW_TABLES] = {2, 4, 6, 8, 12};
        for (uint32_t t = 0; t < AS_SAW_TABLES; ++t) {
            int K = k_harm[t];
            float sum = 0.0f;
            for (int h = 1; h <= K; ++h) sum += 1.0f / ((float)h * (float)h);
            float norm = 1.0f / mt_sqrt(sum);
            for (uint32_t k = 0; k < AS_SINE_SIZE; ++k) {
                float angle = MT_TWO_PI * ((float)k / (float)AS_SINE_SIZE);
                float acc = 0.0f;
                for (int h = 1; h <= K; ++h)
                    acc += mt_sin(angle * (float)h) / (float)h;
                s->saw_tbl[t][k] = acc * norm;
            }
            s->saw_tbl[t][AS_SINE_SIZE] = s->saw_tbl[t][0];
        }
    }

    s->os_override = 0u;
    s->os_factor_cur = as_profile_os_factor((uint32_t)s->profile_cur);
    s->post_os_cur = AS_POST_OS_DEFAULT;
    as__voice_reset(s);
    as__voice_design_decimators(s);
    as__post_reset(s);
    as__events_reset(s);
    as__stats_clear(s);
    s->out_gain_cur = master_gain;
    s->sync_smooth = 1;
    s->snap.seq = 0u;
    s->snap._pad = 0u;
    memset(&s->snap.t, 0, sizeof(s->snap.t));
    memset(&s->last_snap, 0, sizeof(s->last_snap));
    s->last_seq = 0u;
    s->stale_blocks = 0u;
    s->initialized = 1;
    return MT_OK;
}

void as_shutdown(void) {
    if (!as__g.initialized) return;
    memset(&as__g, 0, sizeof(as__g));
}

static int as__snap_read(as_state* s, as_telemetry* out, uint32_t* out_seq, int count_retry) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        uint32_t s0 = as_atomic_load_u32(&s->snap.seq);
        if ((s0 & 1u) != 0u) {
            if (count_retry) as_atomic_fetch_add_u64(&s->seqlock_retries, 1u);
            continue;
        }
        as_telemetry tmp;
        memcpy(&tmp, &s->snap.t, sizeof(tmp));
        as_atomic_fence_acquire();
        if (as_atomic_load_relaxed_u32(&s->snap.seq) == s0) {
            *out = tmp;
            if (out_seq != NULL) *out_seq = s0;
            return 1;
        }
        if (count_retry) as_atomic_fetch_add_u64(&s->seqlock_retries, 1u);
    }
    return 0;
}

void as_push_telemetry(const as_telemetry* t) {
    as_state* s = &as__g;
    if (!s->initialized || t == NULL) return;
    uint32_t seq = as_atomic_load_relaxed_u32(&s->snap.seq);
    as_atomic_store_relaxed_u32(&s->snap.seq, seq + 1u);
    as_atomic_fence_release();
    memcpy(&s->snap.t, t, sizeof(as_telemetry));
    as_atomic_fence_release();
    as_atomic_store_relaxed_u32(&s->snap.seq, seq + 2u);
}

int as_peek_telemetry(as_telemetry* out) {
    as_state* s = &as__g;
    if (!s->initialized || out == NULL) return 0;
    as_telemetry tmp;
    if (!as__snap_read(s, &tmp, NULL, 0)) return 0;
    *out = tmp;
    return 1;
}

int as_set_drone_desc(const as_drone_desc* d) {
    as_state* s = &as__g;
    if (!s->initialized || d == NULL) return MT_ERR_INVALID;
    as_drone_desc norm;
    int rc = as__normalize_desc(d, &norm);
    if (rc != MT_OK) return rc;
    /* T-263: seqlock-публикация с монотонной генерацией (без ABA parity).
     * Серия обновлений без рендера всегда оставляет в desc_buf последний desc. */
    uint64_t seq = as_atomic_load_u64(&s->desc_seq);
    as_atomic_store_u64(&s->desc_seq, seq + 1ull);
    as_atomic_fence_release();
    s->desc_buf = norm;
    as_atomic_fence_release();
    as_atomic_store_u64(&s->desc_seq, seq + 2ull);
    return MT_OK;
}

int as_set_profile(as_profile profile) {
    as_state* s = &as__g;
    if (!s->initialized) return MT_ERR_INVALID;
    uint32_t p = (uint32_t)profile;
    if (p != (uint32_t)AS_PROFILE_LOW && p != (uint32_t)AS_PROFILE_MEDIUM &&
        p != (uint32_t)AS_PROFILE_HIGH && p != (uint32_t)AS_PROFILE_AUTO)
        return MT_ERR_INVALID;
    as_atomic_store_u32(&s->profile_target, p);
    return MT_OK;
}

/* T-266/ADR-050: независимый per-layer oversampling (0 auto / 2 / 4 / 8). */
int as_set_oversampling(uint32_t factor) {
    as_state* s = &as__g;
    if (!s->initialized) return MT_ERR_INVALID;
    if (factor != AS_OVERSAMPLING_AUTO && factor != AS_OVERSAMPLING_X2 &&
        factor != AS_OVERSAMPLING_X4 && factor != AS_OVERSAMPLING_X8)
        return MT_ERR_INVALID;
    as_atomic_store_u32(&s->os_target, factor);
    return MT_OK;
}

uint32_t as_get_oversampling(void) {
    as_state* s = &as__g;
    if (!s->initialized) return 0u;
    return s->os_factor_cur;
}

void as_set_master_gain(float gain) {
    as_state* s = &as__g;
    if (!s->initialized) return;
    if (!mt_is_finite(gain)) gain = 0.0f;
    gain = mt_clampf(gain, 0.0f, 1.5f);
    as_atomic_store_u32(&s->master_gain_bits, as_f32_bits(gain));
}

float as_get_master_gain(void) {
    as_state* s = &as__g;
    return as_bits_f32(as_atomic_load_u32(&s->master_gain_bits));
}

void as_set_muted(uint8_t muted) {
    as_state* s = &as__g;
    if (!s->initialized) return;
    as_atomic_store_u32(&s->muted, muted != 0u ? 1u : 0u);
}

void as_reset(void) {
    as_state* s = &as__g;
    if (!s->initialized) return;
    as_atomic_store_u32(&s->reset_pending, 1u);
}

void as_get_stats(as_stats* out) {
    if (out == NULL) return;
    uint32_t sz = out->struct_size;
    if (sz == 0u) sz = (uint32_t)sizeof(as_stats);
    if (sz != (uint32_t)sizeof(as_stats) && sz != AS_LEGACY_STATS_SIZE) return;
    as_state* s = &as__g;
    out->struct_size = sz;
    out->active_voices = as_atomic_load_u32(&s->active_voices);
    out->cpu_load = 0.0f;
    out->underruns = as_atomic_load_u32(&s->underruns);
    out->blocks_rendered = as_atomic_load_u64(&s->blocks_rendered);
    out->seqlock_retries = as_atomic_load_u64(&s->seqlock_retries);
    out->dropped_impacts = as_atomic_load_u64(&s->dropped_impacts);
    out->peak_abs = as_bits_f32(as_atomic_load_u32(&s->peak_bits));
    out->max_block_us = 0.0f;
    out->limiter_blocks = as_atomic_load_u32(&s->limiter_blocks);
    out->_pad = 0u;
    if (sz == (uint32_t)sizeof(as_stats)) {
        out->dropped_events = as_atomic_load_u64(&s->dropped_events);
        out->events_processed = as_atomic_load_u64(&s->events_processed);
    }
}

static float as__clean_tele(float v, float lo, float hi) {
    if (!mt_is_finite(v)) return 0.0f;
    return mt_clampf(v, lo, hi);
}

static float as__flush_tiny(float v) {
    return mt_flushf(v);
}

static void as__apply_reset(as_state* s) {
    as__voice_reset(s);
    as__post_reset(s);
    /* SPSC-очереди impact/event не очищаем (потокобезопасность: писатель мог уже
     * поставить события после as_reset); старую команду бипера считаем применённой. */
    s->beep_applied_seq = as_atomic_load_u32(&s->beep_seq);
    as_atomic_store_u32(&s->pcm_head, 0u);
    as_atomic_store_u32(&s->pcm_tail, 0u);
    as__stats_clear(s);
    as_atomic_store_u32(&s->mic_head, 0u);
    as_atomic_store_u32(&s->mic_tail, 0u);
    s->stale_blocks = 0u;
    s->last_seq = 0u;
    s->sync_smooth = 1;
}

static void as__update_controls(as_state* s, uint32_t n) {
    int had_sync = s->sync_smooth;
    uint32_t seq = 0u;
    as_telemetry t;
    if (as__snap_read(s, &t, &seq, 1)) {
        s->last_snap = t;
        if (seq != s->last_seq) {
            s->last_seq = seq;
            s->stale_blocks = 0u;
        } else if (s->stale_blocks < 0xFFFFFFFFu) {
            s->stale_blocks++;
        }
    } else if (s->stale_blocks < 0xFFFFFFFFu) {
        s->stale_blocks++;
    }
    int stale = (s->stale_blocks >= s->timeout_blocks);
    if (stale) as_atomic_fetch_add_u32(&s->underruns, 1u);

    float alpha = stale ? 0.1f : (((s->flags & AS_FLAG_NO_SMOOTHING) != 0u) ? 1.0f : 0.35f);
    if (had_sync) alpha = 1.0f;

    const as_drone_desc* d = &s->desc_cur;
    const as_telemetry* src = &s->last_snap;
    for (uint32_t i = 0; i < AS_MOTORS; ++i) {
        float tr = stale ? 0.0f : as__clean_tele(src->rpm[i], -100000.0f, 100000.0f);
        s->sm.rpm[i] = as__flush_tiny(s->sm.rpm[i] + (tr - s->sm.rpm[i]) * alpha);
        float tc = stale ? 0.0f : as__clean_tele(src->cmd[i], 0.0f, 1.0f);
        s->sm.cmd[i] = as__flush_tiny(s->sm.cmd[i] + (tc - s->sm.cmd[i]) * alpha);
        float tt = stale ? 0.0f : as__clean_tele(src->thrust_n[i], 0.0f, 50.0f);
        s->sm.thrust_n[i] = as__flush_tiny(s->sm.thrust_n[i] + (tt - s->sm.thrust_n[i]) * alpha);
        float tv = stale ? 0.0f : as__clean_tele(src->v_ax_m_s[i], -80.0f, 80.0f);
        s->sm.v_ax_m_s[i] = as__flush_tiny(s->sm.v_ax_m_s[i] + (tv - s->sm.v_ax_m_s[i]) * alpha);
        (void)d;
    }
    {
        float t_air = stale ? 0.0f : as__clean_tele(src->airspeed_m_s, 0.0f, 80.0f);
        s->sm.airspeed_m_s += (t_air - s->sm.airspeed_m_s) * alpha;
        float t_vb = stale ? 0.0f : as__clean_tele(src->vbat_v, 0.0f, 30.0f);
        s->sm.vbat_v += (t_vb - s->sm.vbat_v) * alpha;
        float t_ib = stale ? 0.0f : as__clean_tele(src->ibat_a, 0.0f, 200.0f);
        s->sm.ibat_a += (t_ib - s->sm.ibat_a) * alpha;
        float t_wg = stale ? 0.0f : as__clean_tele(src->wind_gain, 0.0f, 2.0f);
        s->sm.wind_gain += (t_wg - s->sm.wind_gain) * alpha;
        float t_ct = stale ? 0.0f : as__clean_tele(src->contact, 0.0f, 1.0f);
        s->sm.contact += (t_ct - s->sm.contact) * alpha;
        float t_am = stale ? 0.0f : as__clean_tele(src->ambient, 0.0f, 1.0f);
        s->sm.ambient += (t_am - s->sm.ambient) * alpha;
        for (uint32_t c = 0; c < 3u; ++c) {
            float tg = stale ? 0.0f : as__clean_tele(src->gyro_body[c], -100.0f, 100.0f);
            s->sm.gyro_body[c] += (tg - s->sm.gyro_body[c]) * alpha;
        }
    }

    /* Профиль и дескриптор применяются на границе блока. */
    uint32_t pt = as_atomic_load_u32(&s->profile_target);
    uint32_t resolved = as__resolve_profile(pt);
    if (resolved != (uint32_t)s->profile_cur) s->profile_cur = (uint8_t)resolved;
    /* T-263: читаем консистентный снимок desc по seqlock (ретраи без блокировок);
     * применяем на границе блока, если генерация отличается от применённой. */
    for (int attempt = 0; attempt < 4; ++attempt) {
        uint64_t seq0 = as_atomic_load_u64(&s->desc_seq);
        if ((seq0 & 1ull) != 0ull) continue;
        if (seq0 == s->desc_applied) break;
        as_drone_desc next;
        memcpy(&next, &s->desc_buf, sizeof(next));
        as_atomic_fence_acquire();
        if (as_atomic_load_u64(&s->desc_seq) == seq0) {
            s->desc_cur = next;
            s->desc_applied = seq0;
            break;
        }
    }

    /* T-261/T-266: факторы per-layer OS: тестовый override 1/2/4/8 приоритетен,
     * иначе пользовательская настройка X2/X4/X8, иначе Auto по профилю. */
    {
        uint32_t ov = s->os_override;
        uint32_t target = as_atomic_load_u32(&s->os_target);
        uint32_t osf;
        if (ov == 1u || ov == 2u || ov == 4u || ov == 8u)
            osf = ov;
        else if (target == AS_OVERSAMPLING_X2 || target == AS_OVERSAMPLING_X4 ||
                 target == AS_OVERSAMPLING_X8)
            osf = target;
        else
            osf = as_profile_os_factor((uint32_t)s->profile_cur);
        uint32_t posf = (ov == 1u) ? 1u : AS_POST_OS_DEFAULT;
        if (osf != s->os_factor_cur) {
            uint32_t old_osf = s->os_factor_cur;
            s->os_factor_cur = osf;
            as__voice_rescale_os(s, old_osf, osf);
            as__voice_design_decimators(s);
        }
        s->post_os_cur = posf;
    }

    /* Master/mute: одно-полюсное сглаживание на блоке (~12 мс). */
    float mg = as_bits_f32(as_atomic_load_u32(&s->master_gain_bits));
    if (!mt_is_finite(mg)) mg = 0.0f;
    mg = mt_clampf(mg, 0.0f, 1.5f);
    int muted = as_atomic_load_u32(&s->muted) != 0u || (s->flags & AS_FLAG_MUTED) != 0u;
    float target = muted ? 0.0f : mg;
    float gain_alpha = ((s->flags & AS_FLAG_NO_SMOOTHING) != 0u || had_sync) ?
                           1.0f :
                           1.0f - mt_exp(-((float)n) / (0.012f * (float)AS_FS));
    s->out_gain_cur += (target - s->out_gain_cur) * gain_alpha;
    if (target == 0.0f && s->out_gain_cur < 1.0e-4f) s->out_gain_cur = 0.0f;
    if (!mt_is_finite(s->out_gain_cur)) s->out_gain_cur = 0.0f;

    s->sync_smooth = 0;
    s->sm.airspeed_m_s = as__flush_tiny(s->sm.airspeed_m_s);
}

static void as__block_begin(as_state* s, uint32_t n) {
    if (as_atomic_exchange_u32(&s->reset_pending, 0u) != 0u) as__apply_reset(s);
    as__update_controls(s, n);
    as__events_begin_block(s);
    as__voice_update_block(s, n);
}

static void as__mic_push_block(as_state* s, const float* out, uint32_t n, uint32_t out_ch) {
    if (as_atomic_load_u32(&s->mic_enabled) == 0u) return;
    uint32_t mch = (uint32_t)s->mic_channels;
    if (mch != 1u && mch != 2u) return;
    uint32_t tail = as_atomic_load_relaxed_u32(&s->mic_tail);
    uint32_t head = as_atomic_load_u32(&s->mic_head);
    uint32_t used = tail - head;
    if (used >= AS_MIC_RING_FRAMES) return;
    uint32_t space = AS_MIC_RING_FRAMES - used;
    uint32_t to_write = n < space ? n : space;
    const uint32_t mask = AS_MIC_RING_FRAMES - 1u;
    for (uint32_t i = 0; i < to_write; ++i) {
        float l = out[(size_t)i * out_ch];
        float r = (out_ch == 2u) ? out[(size_t)i * out_ch + 1u] : l;
        uint32_t slot = (tail + i) & mask;
        if (mch == 1u) {
            float m = (out_ch == 1u) ? l : 0.5f * (l + r);
            s->mic_buf[(size_t)slot] = m;
        } else {
            s->mic_buf[(size_t)slot * 2u] = l;
            s->mic_buf[(size_t)slot * 2u + 1u] = r;
        }
    }
    as_atomic_store_u32(&s->mic_tail, tail + to_write);
}

void as_render(float* interleaved_out, uint32_t frames, uint32_t channels) {
    as_state* s = &as__g;
    if (!s->initialized || interleaved_out == NULL || frames == 0u) return;
    if (channels != 1u && channels != 2u) return;
    uint32_t nch = channels;
    if (s->base_channels == 1u || (s->flags & AS_FLAG_FORCE_MONO) != 0u) nch = 1u;

    float rotor_l[AS_MAX_BLOCK_FRAMES];
    float rotor_r[AS_MAX_BLOCK_FRAMES];
    float event_l[AS_MAX_BLOCK_FRAMES];
    float event_r[AS_MAX_BLOCK_FRAMES];
    float impact_l[AS_MAX_BLOCK_FRAMES];
    float impact_r[AS_MAX_BLOCK_FRAMES];
    uint32_t done = 0u;
    while (done < frames) {
        uint32_t n = frames - done;
        if (n > (uint32_t)s->block_frames) n = (uint32_t)s->block_frames;
        as__block_begin(s, n);
        /* T-257: раздельные шины T-256 — rotor (роторы/аэро/BLDC/ветер/моды),
         * event (ESC-события/FC-бузер), impact (удары/касание). */
        as__voice_render_buses(s, rotor_l, rotor_r, event_l, event_r, impact_l, impact_r, n);
        if (nch == 1u) {
            for (uint32_t i = 0; i < n; ++i) {
                rotor_l[i] = 0.5f * (rotor_l[i] + rotor_r[i]);
                event_l[i] = 0.5f * (event_l[i] + event_r[i]);
                impact_l[i] = 0.5f * (impact_l[i] + impact_r[i]);
            }
        }
        float* dst = interleaved_out + (size_t)done * (size_t)nch;
        as_post_mix_in mix;
        mix.rotor_l = rotor_l;
        mix.rotor_r = rotor_r;
        mix.event_l = event_l;
        mix.event_r = event_r;
        mix.impact_l = impact_l;
        mix.impact_r = impact_r;
        as__post_process_mix(s, &mix, n, nch, dst);
        as__mic_push_block(s, dst, n, nch);
        as_atomic_fetch_add_u64(&s->blocks_rendered, 1u);
        done += n;
    }
}

mt_status as_mic_enable(const as_mic_config* cfg) {
    as_state* s = &as__g;
    if (!s->initialized || cfg == NULL) return MT_ERR_INVALID;
    if (cfg->struct_size != (uint32_t)sizeof(as_mic_config)) return MT_ERR_INVALID;
    if (cfg->_pad != 0u) return MT_ERR_INVALID;
    if (cfg->channels != 1u && cfg->channels != 2u) return MT_ERR_INVALID;
    if (cfg->source != AS_MIC_SOURCE_POST_LIMITER) return MT_ERR_INVALID;
    if (cfg->sample_rate != AS_FS) return MT_ERR_INVALID;
    s->mic_channels = cfg->channels;
    s->mic_pad = 0u;
    as_atomic_store_u32(&s->mic_head, 0u);
    as_atomic_store_u32(&s->mic_tail, 0u);
    as_atomic_store_u32(&s->mic_enabled, 1u);
    return MT_OK;
}

void as_mic_disable(void) {
    as_state* s = &as__g;
    if (!s->initialized) return;
    as_atomic_store_u32(&s->mic_enabled, 0u);
}

uint32_t as_mic_read(float* out, uint32_t max_frames, uint32_t* out_channels) {
    as_state* s = &as__g;
    if (out_channels != NULL) *out_channels = 0u;
    if (!s->initialized || as_atomic_load_u32(&s->mic_enabled) == 0u) return 0u;
    uint32_t mch = (uint32_t)s->mic_channels;
    if (mch != 1u && mch != 2u) return 0u;
    if (out_channels != NULL) *out_channels = mch;
    if (out == NULL || max_frames == 0u) return 0u;
    uint32_t head = as_atomic_load_relaxed_u32(&s->mic_head);
    uint32_t tail = as_atomic_load_u32(&s->mic_tail);
    uint32_t avail = tail - head;
    if (avail == 0u) return 0u;
    uint32_t frames = max_frames < avail ? max_frames : avail;
    const uint32_t mask = AS_MIC_RING_FRAMES - 1u;
    for (uint32_t i = 0; i < frames; ++i) {
        uint32_t slot = (head + i) & mask;
        for (uint32_t c = 0; c < mch; ++c) {
            out[(size_t)i * mch + c] = s->mic_buf[(size_t)slot * mch + c];
        }
    }
    as_atomic_store_u32(&s->mic_head, head + frames);
    return frames;
}

/* as_post.c — постобработка audio_synth (T-254): DC-block, мягкий лимитер (Паде-tanh),
 * master/mute gain, финальный clamp и запись interleaved-выхода. Полная цепочка EQ/
 * сатурации/компрессора/шины событий — T-257. */
#include "audio_internal.h"

void as__post_reset(as_state* s) {
    for (uint32_t c = 0; c < AS_MAX_CHANNELS; ++c) {
        s->dc_xprev[c] = 0.0f;
        s->dc_yprev[c] = 0.0f;
    }
    s->peak_abs_local = 0.0f;
}

static float as__soft_limit(float x, float ceiling, int* limited) {
    float ax = mt_fabsf(x);
    float t = 0.75f * ceiling;
    if (ax <= t) return x;
    *limited = 1;
    float span = ceiling - t;
    if (!(span > 0.0f)) span = 1.0e-6f;
    float u = (ax - t) / span;
    if (u > 1.0f) u = 1.0f;
    float u2 = u * u;
    float shape = u * (27.0f + u2) / (27.0f + 9.0f * u2);
    float y = t + span * shape;
    if (y > ceiling) y = ceiling;
    return (x < 0.0f) ? -y : y;
}

void as__post_process(as_state* s, const float* mix_l, const float* mix_r, uint32_t n,
                      uint32_t channels, float* interleaved_out) {
    const int postfx = (s->flags & AS_FLAG_DISABLE_POSTFX) == 0u;
    const float ceiling = s->limiter_ceiling;
    float gain = s->out_gain_cur;
    if (!mt_is_finite(gain)) gain = 0.0f;
    int block_limited = 0;
    float block_peak = 0.0f;

    for (uint32_t i = 0; i < n; ++i) {
        for (uint32_t c = 0; c < channels; ++c) {
            float x = (c == 0u) ? mix_l[i] : mix_r[i];
            if (!mt_is_finite(x)) x = 0.0f;
            float y = x;
            if (postfx) {
                float dc = x - s->dc_xprev[c] + 0.998f * s->dc_yprev[c];
                s->dc_xprev[c] = x;
                s->dc_yprev[c] = mt_flushf(dc);
                y = as__soft_limit(dc, ceiling, &block_limited);
                float ay = mt_fabsf(y);
                if (ay > block_peak) block_peak = ay;
            } else {
                float ay = mt_fabsf(y);
                if (ay > block_peak) block_peak = ay;
            }
            float z = y * gain;
            if (z > ceiling) z = ceiling;
            if (z < -ceiling) z = -ceiling;
            if (!mt_is_finite(z)) z = 0.0f;
            interleaved_out[(size_t)i * channels + c] = mt_flushf(z);
        }
    }

    if (block_peak > s->peak_abs_local) {
        s->peak_abs_local = block_peak;
        as_atomic_store_u32(&s->peak_bits, as_f32_bits(block_peak));
    }
    if (block_limited) as_atomic_fetch_add_u32(&s->limiter_blocks, 1u);
}

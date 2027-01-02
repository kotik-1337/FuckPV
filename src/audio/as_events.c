/* as_events.c — SPSC-очереди audio_synth (impact/event), beep mailbox и drain на
 * границе блока (T-254). */
#include "audio_internal.h"

void as_push_impact(const as_impact* ev) {
    as_state* s = &as__g;
    if (!s->initialized || ev == NULL) return;
    uint32_t head = as_atomic_load_relaxed_u32(&s->impact_head);
    uint32_t tail = as_atomic_load_u32(&s->impact_tail);
    if ((uint32_t)(head - tail) >= AS_IMPACT_QUEUE_CAP) {
        as_atomic_fetch_add_u64(&s->dropped_impacts, 1u);
        return;
    }
    s->impacts[head & (AS_IMPACT_QUEUE_CAP - 1u)] = *ev;
    as_atomic_store_u32(&s->impact_head, head + 1u);
}

void as_push_event(const as_event* ev) {
    as_state* s = &as__g;
    if (!s->initialized || ev == NULL) return;
    int valid = (ev->type >= AS_EVENT_STARTUP && ev->type <= AS_EVENT_TYPE_LAST);
    if (ev->flags != 0u) valid = 0;
    if (ev->_reserved[0] != 0.0f || ev->_reserved[1] != 0.0f || ev->_pad != 0u) valid = 0;
    if (!mt_is_finite(ev->strength)) valid = 0;
    if (!valid) {
        as_atomic_fetch_add_u64(&s->dropped_events, 1u);
        return;
    }
    uint32_t head = as_atomic_load_relaxed_u32(&s->event_head);
    uint32_t tail = as_atomic_load_u32(&s->event_tail);
    if ((uint32_t)(head - tail) >= AS_EVENT_QUEUE_CAP) {
        as_atomic_fetch_add_u64(&s->dropped_events, 1u);
        return;
    }
    as_event stored;
    memset(&stored, 0, sizeof(stored));
    stored.tick = ev->tick;
    stored.type = ev->type;
    stored.strength = mt_clampf(ev->strength, 0.0f, 1.0f);
    if (stored.strength == 0.0f && (stored.type == AS_EVENT_BEACON || stored.type == AS_EVENT_RESPAWN))
        stored.strength = 1.0f;
    s->events[head & (AS_EVENT_QUEUE_CAP - 1u)] = stored;
    as_atomic_store_u32(&s->event_head, head + 1u);
}

void as_trigger_beeper(uint16_t freq_hz, uint16_t duration_ms) {
    as_state* s = &as__g;
    if (!s->initialized) return;
    uint32_t f = (uint32_t)freq_hz;
    if (f < 500u) f = 500u;
    if (f > 6000u) f = 6000u;
    uint32_t dur = (uint32_t)duration_ms;
    if (dur < 10u) dur = 10u;
    if (dur > 2000u) dur = 2000u;
    uint32_t cmd = (f & 0xFFFFu) | ((dur & 0xFFFFu) << 16);
    uint32_t seq = as_atomic_load_relaxed_u32(&s->beep_seq);
    as_atomic_store_relaxed_u32(&s->beep_seq, seq + 1u);
    as_atomic_fence_release();
    as_atomic_store_relaxed_u32(&s->beep_cmd, cmd);
    as_atomic_fence_release();
    as_atomic_store_relaxed_u32(&s->beep_seq, seq + 2u);
}

static int as__beep_read(as_state* s, uint32_t* cmd_out, uint32_t* seq_out) {
    for (int attempt = 0; attempt < 4; ++attempt) {
        uint32_t s0 = as_atomic_load_u32(&s->beep_seq);
        if ((s0 & 1u) != 0u) continue;
        uint32_t cmd = as_atomic_load_relaxed_u32(&s->beep_cmd);
        as_atomic_fence_acquire();
        if (as_atomic_load_relaxed_u32(&s->beep_seq) == s0) {
            *cmd_out = cmd;
            *seq_out = s0;
            return 1;
        }
    }
    return 0;
}

void as__events_reset(as_state* s) {
    as_atomic_store_u32(&s->impact_head, 0u);
    as_atomic_store_u32(&s->impact_tail, 0u);
    as_atomic_store_u32(&s->event_head, 0u);
    as_atomic_store_u32(&s->event_tail, 0u);
    as_atomic_store_u32(&s->pcm_head, 0u);
    as_atomic_store_u32(&s->pcm_tail, 0u);
    s->beep_applied_seq = as_atomic_load_u32(&s->beep_seq);
}

uint32_t as_push_beep_pcm(const float* samples, uint32_t frames) {
    as_state* s = &as__g;
    if (!s->initialized || samples == NULL || frames == 0u) return 0u;
    uint32_t head = as_atomic_load_relaxed_u32(&s->pcm_head);
    uint32_t tail = as_atomic_load_u32(&s->pcm_tail);
    uint32_t used = head - tail;
    uint32_t space = (used < AS_BEEP_PCM_RING_FRAMES) ? (AS_BEEP_PCM_RING_FRAMES - used) : 0u;
    if (space == 0u) return 0u;
    uint32_t take = (frames < space) ? frames : space;
    const uint32_t mask = AS_BEEP_PCM_RING_FRAMES - 1u;
    for (uint32_t i = 0; i < take; ++i) {
        float v = samples[i];
        if (!mt_is_finite(v)) v = 0.0f;
        v = mt_clampf(v, -1.0f, 1.0f);
        s->pcm_buf[(head + i) & mask] = v;
    }
    as_atomic_store_u32(&s->pcm_head, head + take);
    return take;
}

static void as__handle_event(as_state* s, uint32_t type, float strength) {
    if (strength <= 0.0f) strength = 1.0f;
    strength = mt_clampf(strength, 0.0f, 1.0f);
    if (type == AS_EVENT_RESPAWN) {
        as__voice_trigger_respawn(s);
        return;
    }
    /* T-261: состояние disarm/auto-beacon обновляется даже при DISABLE_BEEP или
     * beep_source=FIRMWARE; подавление встроенного синтеза — в as_voice.c. */
    as__voice_trigger_event(s, type, strength);
}

void as__events_begin_block(as_state* s) {
    /* Удары: до 4 записей за блок. */
    uint32_t tail = as_atomic_load_relaxed_u32(&s->impact_tail);
    uint32_t head = as_atomic_load_u32(&s->impact_head);
    uint32_t taken = 0u;
    while ((uint32_t)(head - tail) > 0u && taken < 4u) {
        as_impact ev = s->impacts[tail & (AS_IMPACT_QUEUE_CAP - 1u)];
        tail++;
        taken++;
        float st = mt_is_finite(ev.strength) ? mt_clampf(ev.strength, 0.0f, 1.0f) : 0.0f;
        uint8_t surf = ev.surface <= 2u ? ev.surface : 0u;
        if (st > 0.0f) as__voice_trigger_impact(s, st, surf, ev.pos_frd);
    }
    if (taken > 0u) as_atomic_store_u32(&s->impact_tail, tail);

    /* События: до 4 записей за блок; каждая учтена в events_processed. */
    tail = as_atomic_load_relaxed_u32(&s->event_tail);
    head = as_atomic_load_u32(&s->event_head);
    taken = 0u;
    while ((uint32_t)(head - tail) > 0u && taken < 4u) {
        as_event ev = s->events[tail & (AS_EVENT_QUEUE_CAP - 1u)];
        tail++;
        taken++;
        as_atomic_fetch_add_u64(&s->events_processed, 1u);
        float st = ev.strength;
        if (ev.type == AS_EVENT_BEACON || ev.type == AS_EVENT_RESPAWN) {
            if (st <= 0.0f) st = 1.0f;
        }
        as__handle_event(s, ev.type, st);
    }
    if (taken > 0u) as_atomic_store_u32(&s->event_tail, tail);

    /* Бипер: последняя команда перекрывает предыдущую. */
    uint32_t cmd = 0u;
    uint32_t seq = 0u;
    if (as__beep_read(s, &cmd, &seq) && seq != s->beep_applied_seq) {
        s->beep_applied_seq = seq;
        if ((s->flags & AS_FLAG_DISABLE_BEEP) == 0u) {
            uint32_t f = cmd & 0xFFFFu;
            uint32_t dur = (cmd >> 16) & 0xFFFFu;
            as__voice_start_beep(s, (float)f, (float)dur, 0.35f);
        }
    }
}

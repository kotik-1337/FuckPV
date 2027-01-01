/* audio_internal.h — приватное состояние и внутренние интерфейсы audio_synth (T-254).
 *
 * Модуль audio_synth: один статический синглтон (без кучи), seqlock-снапшот телеметрии,
 * SPSC-кольца impact/event, почтовый ящик бипера, кольцо микрофона и каркас рендера.
 * Разбиение файлов:
 *   as_core.c   — init/shutdown/config/profile/desc, seqlock, статистика, mic ring,
 *                 блок-цикл as_render;
 *   as_events.c — SPSC-очереди impact/event, beep mailbox, drain на границе блока;
 *   as_voice.c  — базовая детерминированная генерация (4 ротора, шум, beep, impact,
 *                 respawn fade-in); сюда дописываются слои T-256;
 *   as_post.c   — постобработка T-257 (HPF/EQ/сатурация/компрессор/шины событий/
 *                 sidechain/лимитер/мастер/DC-block); приватный интерфейс —
 *                 as_post_internal.h.
 *
 * Атомарные операции инкапсулированы здесь (публичный заголовок не тянет <stdatomic.h>).
 * Все операции — lock-free для 32/64-битных целых; на WASM без потоков вырождаются
 * в обычные load/store. C17, только float32, без libm/malloc в горячем пути.
 */
#ifndef MT_AUDIO_INTERNAL_H
#define MT_AUDIO_INTERNAL_H

#include "mt_api/audio_synth.h"
#include "mt_api/core_math.h"
#include "as_post_internal.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define AS_FS               AS_SAMPLE_RATE_DEFAULT /* 48000 */
#define AS_SINE_SIZE        1024u
#define AS_SINE_ENTRIES     (AS_SINE_SIZE + 1u)
#define AS_MAX_BLOCK_FRAMES 512u
#define AS_MAX_CHANNELS     2u

/* T-256: границы слоёв/событийного голоса. */
#define AS_MAX_BPF_HARM     6u  /* гармоник BPF: Low 2 / Medium 4 / High 6 */
#define AS_MAX_BLDC_PART    7u  /* f_e, 2f_e, 3f_e, 6f_e, 84f_m, f_m, f_esc */
#define AS_MAX_EV_HARM      8u  /* гармоник событийного тона (1..8) */
#define AS_EV_MAX_SEG       64u /* сегментов в очереди (62 пары мелодии + pre/post) */
#define AS_EV_VOICES        4u  /* 4 ESC с расстройкой/задержкой старта */

/* Legacy-размеры публичных структур (v1 до T-254) для явной валидации struct_size. */
#define AS_LEGACY_DRONE_DESC_SIZE 208u
#define AS_LEGACY_STATS_SIZE      56u

/* ------------------------------------------------------------------------- */
/* Атомарные примитивы (без публичного <stdatomic.h>)                        */
/* ------------------------------------------------------------------------- */
#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
static inline uint32_t as_atomic_load_u32(const uint32_t* p) {
    return (uint32_t)_InterlockedCompareExchange((volatile long*)(uintptr_t)p, 0, 0);
}
static inline uint32_t as_atomic_load_relaxed_u32(const uint32_t* p) {
    return *(volatile const uint32_t*)p;
}
static inline void as_atomic_store_u32(uint32_t* p, uint32_t v) {
    _InterlockedExchange((volatile long*)(uintptr_t)p, (long)v);
}
static inline void as_atomic_store_relaxed_u32(uint32_t* p, uint32_t v) {
    *(volatile uint32_t*)p = v;
}
static inline uint32_t as_atomic_exchange_u32(uint32_t* p, uint32_t v) {
    return (uint32_t)_InterlockedExchange((volatile long*)(uintptr_t)p, (long)v);
}
static inline uint32_t as_atomic_fetch_add_u32(uint32_t* p, uint32_t v) {
    return (uint32_t)_InterlockedExchangeAdd((volatile long*)(uintptr_t)p, (long)v);
}
static inline uint64_t as_atomic_load_u64(const uint64_t* p) {
    return (uint64_t)_InterlockedCompareExchange64((volatile __int64*)(uintptr_t)p, 0, 0);
}
static inline void as_atomic_store_u64(uint64_t* p, uint64_t v) {
    _InterlockedExchange64((volatile __int64*)(uintptr_t)p, (__int64)v);
}
static inline void as_atomic_fetch_add_u64(uint64_t* p, uint64_t v) {
    _InterlockedExchangeAdd64((volatile __int64*)(uintptr_t)p, (__int64)v);
}
static inline void as_atomic_fence_release(void) { _ReadWriteBarrier(); }
static inline void as_atomic_fence_acquire(void) { _ReadWriteBarrier(); }
#else
static inline uint32_t as_atomic_load_u32(const uint32_t* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static inline uint32_t as_atomic_load_relaxed_u32(const uint32_t* p) {
    return __atomic_load_n(p, __ATOMIC_RELAXED);
}
static inline void as_atomic_store_u32(uint32_t* p, uint32_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}
static inline void as_atomic_store_relaxed_u32(uint32_t* p, uint32_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELAXED);
}
static inline uint32_t as_atomic_exchange_u32(uint32_t* p, uint32_t v) {
    return __atomic_exchange_n(p, v, __ATOMIC_ACQ_REL);
}
static inline uint32_t as_atomic_fetch_add_u32(uint32_t* p, uint32_t v) {
    return __atomic_fetch_add(p, v, __ATOMIC_RELAXED);
}
static inline uint64_t as_atomic_load_u64(const uint64_t* p) {
    return __atomic_load_n(p, __ATOMIC_ACQUIRE);
}
static inline void as_atomic_store_u64(uint64_t* p, uint64_t v) {
    __atomic_store_n(p, v, __ATOMIC_RELEASE);
}
static inline void as_atomic_fetch_add_u64(uint64_t* p, uint64_t v) {
    __atomic_fetch_add(p, v, __ATOMIC_RELAXED);
}
static inline void as_atomic_fence_release(void) { __atomic_thread_fence(__ATOMIC_RELEASE); }
static inline void as_atomic_fence_acquire(void) { __atomic_thread_fence(__ATOMIC_ACQUIRE); }
#endif

static inline uint32_t as_f32_bits(float f) {
    uint32_t b;
    memcpy(&b, &f, sizeof b);
    return b;
}
static inline float as_bits_f32(uint32_t b) {
    float f;
    memcpy(&f, &b, sizeof f);
    return f;
}

/* ------------------------------------------------------------------------- */
/* Состояние синглтона                                                        */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint32_t seq; /* нечётный во время записи (seqlock) */
    uint32_t _pad;
    as_telemetry t;
} as_snap;

/* Сегмент событийной последовательности ESC (T-256). freq_hz == 0 — пауза. */
typedef struct {
    float freq_hz;
    uint32_t dur; /* сэмплов */
} as_ev_seg;

/* Состояние одного ротора (T-256): BPF-гармоники, BLDC/ESC, широкополосный шум. */
typedef struct {
    uint32_t bp_phase[AS_MAX_BPF_HARM];
    uint32_t bp_inc[AS_MAX_BPF_HARM];
    float bp_weight[AS_MAX_BPF_HARM];
    int bp_count;

    uint32_t e_phase[AS_MAX_BLDC_PART];
    uint32_t e_inc[AS_MAX_BLDC_PART];
    float e_amp[AS_MAX_BLDC_PART];

    uint32_t rng;
    float n_hp_x, n_hp_y;
    float n_lp1, n_lp2, n_lp3, n_lp4;
    float n_hump_ic1, n_hump_ic2;
    float n_turb;
    float noise_amp;
    float lfo_phase[2];
    uint32_t lfo_inc[2];

    float tone_amp;
    float pan_l, pan_r;
    float cmd_prev;
    float boost;
    int active;
} as_rotor;

typedef struct {
    float rpm[AS_MOTORS];
    float cmd[AS_MOTORS];
    float airspeed_m_s;
    float vbat_v;
    float ibat_a;
    float wind_gain;
    float contact;
    float ambient;
    float gyro_body[3];
    float thrust_n[AS_MOTORS];
    float v_ax_m_s[AS_MOTORS];
} as_smooth;

typedef struct {
    int initialized;

    /* Конфигурация (неизменна после as_init, кроме атомарных целей). */
    uint32_t sample_rate;
    uint32_t max_voices;
    uint8_t base_channels;
    uint16_t block_frames;
    uint32_t flags;
    float limiter_ceiling;
    uint32_t timeout_blocks;

    /* Атомарные цели управления (thread: any). */
    uint32_t master_gain_bits;
    uint32_t muted;
    uint32_t profile_target;
    uint32_t reset_pending;
    uint8_t profile_cur;

    /* Двойной буфер дескриптора дрона (main пишет, audio применяет на границе блока). */
    as_drone_desc desc_buf[2];
    as_drone_desc desc_cur;
    uint32_t desc_requested;
    uint32_t desc_applied;

    /* Seqlock-снапшот телеметрии и последнее прочитанное состояние. */
    as_snap snap;
    as_telemetry last_snap;
    uint32_t last_seq;
    uint32_t stale_blocks;
    int sync_smooth;
    as_smooth sm;

    /* Таблица синусов 1024+1 (генерируется в as_init через mt_sin). */
    float sine[AS_SINE_ENTRIES];

    /* SPSC-кольца impact/event (индексы свободного хода, степень двойки). */
    as_impact impacts[AS_IMPACT_QUEUE_CAP];
    uint32_t impact_head; /* producer */
    uint32_t impact_tail; /* consumer */
    as_event events[AS_EVENT_QUEUE_CAP];
    uint32_t event_head;
    uint32_t event_tail;

    /* Бипер: SPSC-почтовый ящик «последняя команда перекрывает» (seqlock-версия). */
    uint32_t beep_seq;
    uint32_t beep_cmd; /* freq_hz | (duration_ms << 16) */
    uint32_t beep_applied_seq;

    /* Голос бипера (монофонический). */
    int beep_active;
    uint32_t beep_phase;
    uint32_t beep_inc;
    uint32_t beep_pos;
    uint32_t beep_total;
    uint32_t beep_atk;
    uint32_t beep_rel;
    float beep_amp;
    float beep_freq_hz;

    /* Голоса роторов (T-256: полная модель слоёв). */
    as_rotor rotor[AS_MOTORS];

    /* Общий широкополосный шум профиля LOW. */
    uint32_t low_rng;
    float low_hp_x, low_hp_y, low_lp;
    float low_noise_amp;

    /* Коэффициенты фильтров шума/модов (пересчёт на границе блока). */
    float noise_hp_a;
    float noise_lp_a;
    float noise_turb_a;
    float hump_a1, hump_a2, hump_a3;
    int hump_on;
    float lp4k_a;
    float bus_sq_lp;

    /* Моды рамы (биквады BPF). */
    float mode_b0[AS_FRAME_MODES_MAX];
    float mode_a1[AS_FRAME_MODES_MAX];
    float mode_a2[AS_FRAME_MODES_MAX];
    float mode_z1[AS_FRAME_MODES_MAX];
    float mode_z2[AS_FRAME_MODES_MAX];
    float mode_imp[AS_FRAME_MODES_MAX];
    float mode_gain[AS_FRAME_MODES_MAX];
    int mode_active_count;
    float gyro_mod;
    float gyro_term;

    /* Ветер/порывы/фоновый шум. */
    uint32_t wind_rng[2];
    float wind_z1[2];
    float wind_z2[2];
    float wind_lp_a;
    float wind_gain_cur;
    float wind_ambient_cur;
    uint32_t gust_phase[2];
    uint32_t gust_inc[2];
    float gust_lp[2];
    float gust_lp_a;

    /* Свист (SVF BPF). */
    uint32_t wh_rng;
    float wh_ic1, wh_ic2;
    float wh_a1, wh_a2, wh_a3;
    float wh_gain;

    /* Prop-wash (BPF-шум: HP 300 + 4-полюсный LP 2500). */
    uint32_t pw_rng;
    float pw_hp_x, pw_hp_y, pw_lp, pw_lp2, pw_lp3, pw_lp4;
    float pw_gain;
    float pw_hp_a, pw_lp_a;

    /* Касание/скрейп. */
    uint32_t ct_rng;
    float ct_hp_x, ct_hp_y, ct_lp, ct_am;
    float ct_gain;
    float ct_hp_a, ct_lp_a, ct_am_a;

    /* Impact: тон + шумовой импульс + моды. */
    float impact_env;
    float impact_noise_env;
    float impact_decay;
    float impact_noise_decay;
    uint32_t impact_phase;
    uint32_t impact_inc;
    uint32_t impact_rng;
    float impact_lp;
    float impact_lp_a;
    float impact_extra_strength;
    int impact_surface;

    /* Respawn fade-in. */
    float respawn_gain;
    float respawn_step;
    uint32_t respawn_left;

    /* Событийный голос ESC (T-256): последовательность + 4 ESC голоса. */
    as_ev_seg ev_seg[AS_EV_MAX_SEG];
    int ev_seg_count;
    struct {
        uint32_t seg_idx;
        uint32_t seg_pos;
        uint32_t delay_left;
        uint32_t phase;
        uint32_t inc;
        int32_t cur_seg;
        float freq_hz;
        float detune;
        float gain;
        float pan_l, pan_r;
    } ev_voice[AS_EV_VOICES];
    int ev_active;
    int ev_is_beacon;
    float ev_amp;
    int disarmed;
    uint32_t beacon_timer_left;
    uint32_t ev_harm_off[AS_MAX_EV_HARM];

    /* Постобработка (T-257): EQ/сатурация/компрессор/sidechain/лимитер/мастер/DC-block. */
    as_post_state post;
    float out_gain_cur;
    float peak_abs_local;
    uint32_t block_active_voices;

    /* Статистика (атомарная для thread: any). */
    uint64_t blocks_rendered;
    uint64_t seqlock_retries;
    uint64_t dropped_impacts;
    uint64_t dropped_events;
    uint64_t events_processed;
    uint32_t active_voices;
    uint32_t underruns;
    uint32_t limiter_blocks;
    uint32_t peak_bits;

    /* Микрофон: SPSC-кольцо (audio пишет, любой один потребитель читает). */
    uint32_t mic_enabled;
    uint8_t mic_channels;
    uint8_t mic_pad;
    uint32_t mic_head;
    uint32_t mic_tail;
    float mic_buf[AS_MIC_RING_FRAMES * AS_MAX_CHANNELS];
} as_state;

/* Единственный экземпляр (BSS; тесты модуля могут инспектировать приватное состояние). */
extern as_state as__g;

/* ------------------------------------------------------------------------- */
/* Внутренние интерфейсы между as_*.c                                        */
/* ------------------------------------------------------------------------- */

/* as_events.c */
void as__events_reset(as_state* s);
void as__events_begin_block(as_state* s);

/* as_voice.c */
void as__voice_reset(as_state* s);
void as__voice_update_block(as_state* s, uint32_t frames);
/* Раздельный рендер шин (T-257): rotor (роторы/аэро/BLDC/ветер/моды), event
 * (ESC-события/FC-бузер), impact (удары/касание). as__voice_render — legacy-обёртка
 * суммы шин. */
void as__voice_render_buses(as_state* s, float* rotor_l, float* rotor_r, float* event_l,
                            float* event_r, float* impact_l, float* impact_r, uint32_t n);
void as__voice_render(as_state* s, float* out_l, float* out_r, uint32_t n);
void as__voice_start_beep(as_state* s, float freq_hz, float duration_ms, float amp_scale);
void as__voice_trigger_impact(as_state* s, float strength, uint8_t surface,
                              const float pos_frd[3]);
void as__voice_trigger_event(as_state* s, uint32_t type, float strength);
void as__voice_trigger_respawn(as_state* s);

/* as_post.c */
void as__post_reset(as_state* s);
void as__post_process_mix(as_state* s, const as_post_mix_in* mix, uint32_t n,
                          uint32_t channels, float* interleaved_out);

/* Мелкие детерминированные хелперы (общие для as_voice/as_post/as_core). */
static inline float as_sine_lookup(const float* tbl, uint32_t phase) {
    uint32_t idx = phase >> 22; /* 10 бит: 0..1023 */
    uint32_t frac = (phase >> 6) & 0xFFFFu;
    float a = tbl[idx];
    float b = tbl[idx + 1u];
    float t = (float)frac * (1.0f / 65536.0f);
    return a + (b - a) * t;
}

static inline uint32_t as_freq_to_inc(float f_hz) {
    /* inc = f/Fs * 2^32; вызывать только для 0 < f < 0.45*Fs. */
    if (!(f_hz > 0.0f)) return 0u;
    float x = f_hz * (4294967296.0f / (float)AS_FS);
    if (x >= 2147483648.0f) return 2147483647u;
    return (uint32_t)(x + 0.5f);
}

static inline uint32_t as_xorshift32(uint32_t* state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

static inline float as_white_from_u32(uint32_t x) {
    /* [−1, 1) детерминированно, только float32. */
    return (float)x * (2.0f / 4294967296.0f) - 1.0f;
}

#endif /* MT_AUDIO_INTERNAL_H */

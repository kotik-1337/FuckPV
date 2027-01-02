/* pt_esc.c — поведенческая модель Bluejay v0.21 (BLHeli_S rev 16.7):
 * приём DShot/команды, FSM старта/арминга, RPM Power Protection,
 * демодуляция (firmware-метрика 0..255), температура, brake/3D, EDT,
 * события писков. Публичный pt_esc_* оставлен как упрощённый автономный
 * путь (совместимость ABI); pt_world использует pt_esc_ext_* с полным
 * состоянием Bluejay (sidecar в pt_world, т.к. include/mt_api заморожен).
 * Источник: RESEARCH-001-fw v0.21 (§4.2–4.6, §5, приложения A/B), исходники
 * Bluejay v0.21.0 (Power.asm, Settings.asm, DShot.asm, Scheduler.asm,
 * Isrs.asm, Bluejay.asm, Timing.asm, Fx.asm) — только как референс.
 */
#include "pt_internal.h"

/* Тайминги прошивки (Timer2: 32.1 мс @24.5 МГц idle / 16.05 мс @49 МГц run). */
#define ESC_T2_IDLE_S          0.0321f
#define ESC_T2_RUN_S           0.01605f
#define ESC_TIMEOUT_IDLE_S     (10.0f * ESC_T2_IDLE_S)  /* ~0.321 с */
#define ESC_TIMEOUT_RUN_S      (10.0f * ESC_T2_RUN_S)   /* ~0.1605 с */
#define ESC_ARM_ZERO_S         (10.0f * ESC_T2_IDLE_S)  /* 10 тиков T2 */
#define ESC_GLITCH_S           0.100f
#define ESC_RETRY_WAIT_S       0.100f
#define ESC_STARTUP_STALL_S    0.250f
#define ESC_BRAKE_ON_STOP_S    0.100f
#define ESC_DESYNC_TIME_S      0.060f
#define ESC_FAULT_RETRY_S      1.000f
#define ESC_SCHED_TICK_S       0.01605f
#define ESC_BEACON_TICK_S      0.0321f
#define ESC_BEACON_TICKS       94u
#define ESC_MIN_ERPM_BIDIR_BRAKE 5000.0f
#define ESC_COMM_PERIOD_MAX    65535u

/* ------------------------------------------------------------------ */
/* Тоны Bluejay (Fx.asm: Temp3/Temp4, калиброванная формула RESEARCH-16) */
/* ------------------------------------------------------------------ */
static void esc_tone_freq_dur(uint8_t tone_id, int short_beep, float* freq,
                              float* dur_ms) {
    static const float t3[5] = { 66.0f, 45.0f, 38.0f, 25.0f, 20.0f };
    static const float t4[5] = { 53.0f, 77.0f, 92.0f, 140.0f, 175.0f };
    if (!freq || !dur_ms) return;
    if (tone_id < 1u || tone_id > 5u) {
        *freq = 0.0f;
        *dur_ms = 0.0f;
        return;
    }
    uint8_t idx = (uint8_t)(tone_id - 1u);
    float pulses = t4[idx];
    if (short_beep) {
        if (tone_id == 1u) pulses = 30.0f;      /* beep_f1_short: 2000/66 */
        else if (tone_id == 2u) pulses = 44.0f; /* beep_f2_short: 2000/45 */
    }
    float period_us = 24.72f * t3[idx] + 399.3f;
    *freq = 1000000.0f / period_us;
    *dur_ms = pulses * period_us / 1000.0f;
}

/* ------------------------------------------------------------------ */
/* Настройки Bluejay v0.21 (layout 208)                                */
/* ------------------------------------------------------------------ */
static float esc_clampf(float x, float lo, float hi) {
    if (!(x >= lo)) return lo;
    if (!(x <= hi)) return hi;
    return x;
}

void pt_esc_cfg_default(pt_esc_cfg* cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->startup_power_min = 21u;
    cfg->startup_power_max = 5u;
    cfg->commutation_timing = 4u;
    cfg->demag_compensation = 2u;
    cfg->direction = 1u;
    cfg->pwm_khz = 48u;
    cfg->rpm_power_slope = 9u;
    cfg->braking_strength = 255u;
    cfg->brake_on_stop = 0u;
    cfg->temperature_protection = 0u;
    cfg->beep_strength = 40u;
    cfg->beacon_strength = 80u;
    cfg->beacon_delay = 4u;
    cfg->power_rating = 2u;
    cfg->safety_arm_edt = 0u;
    cfg->led_control = 0u;
    cfg->startup_beep = 1u;
    cfg->mcu_class = 0u;
    cfg->startup_melody_wait_ms = 0u;
    /* Eep_Pgm_Beep_Melody по умолчанию (Bluejay.asm:407), 27 байт. */
    static const uint8_t melody[27] = {
        2u, 58u, 4u, 32u, 52u, 66u, 13u, 0u, 69u, 45u, 13u, 0u, 52u, 66u,
        13u, 0u, 78u, 39u, 211u, 0u, 69u, 45u, 208u, 25u, 52u, 25u, 0u
    };
    memset(cfg->startup_melody, 0xFF, sizeof(cfg->startup_melody));
    memcpy(cfg->startup_melody, melody, sizeof(melody));
    cfg->startup_melody_len = (uint8_t)sizeof(melody);
}

int pt_esc_cfg_valid(const pt_esc_cfg* c) {
    if (!c) return 0;
    if (c->startup_power_max > 80u) return 0;
    if (c->commutation_timing < 1u || c->commutation_timing > 5u) return 0;
    if (c->demag_compensation < 1u || c->demag_compensation > 3u) return 0;
    if (c->direction < 1u || c->direction > 4u) return 0;
    if (c->pwm_khz != 24u && c->pwm_khz != 48u && c->pwm_khz != 96u) return 0;
    if (c->rpm_power_slope > 13u) return 0;
    if (c->brake_on_stop > 1u) return 0;
    if (c->temperature_protection > 7u) return 0;
    if (c->beacon_delay < 1u || c->beacon_delay > 5u) return 0;
    if (c->power_rating != 1u && c->power_rating != 2u) return 0;
    if (c->safety_arm_edt > 1u) return 0;
    if (c->led_control > 63u) return 0;
    if (c->startup_beep > 1u) return 0;
    if (c->mcu_class > 1u) return 0;
    if (c->startup_melody_len > PT_ESC_MELODY_SIZE) return 0;
    return 1;
}

static uint8_t esc_round_u8(float x, float lo, float hi) {
    float r = mt_roundf(x);
    if (!(r >= lo)) r = lo;
    if (!(r <= hi)) r = hi;
    return (uint8_t)r;
}

void pt_esc_cfg_from_desc(pt_esc_cfg* cfg, const pt_esc_desc* d) {
    if (!cfg) return;
    pt_esc_cfg_default(cfg);
    if (!d) return;
    if (d->pwm_khz == 24u || d->pwm_khz == 48u || d->pwm_khz == 96u)
        cfg->pwm_khz = d->pwm_khz;
    uint32_t timing = (uint32_t)d->timing + 1u;
    if (timing > 5u) timing = 5u;
    cfg->commutation_timing = (uint8_t)timing;
    uint32_t demag = (uint32_t)d->demag + 1u;
    if (demag > 3u) demag = 3u;
    cfg->demag_compensation = (uint8_t)demag;
    uint32_t dir = (uint32_t)d->direction + 1u;
    if (dir < 1u) dir = 1u;
    if (dir > 4u) dir = 4u;
    cfg->direction = (uint8_t)dir;
    if (d->rpm_power_slope > 0.0f)
        cfg->rpm_power_slope = esc_round_u8(d->rpm_power_slope, 0.0f, 13.0f);
    else
        cfg->rpm_power_slope = 0u;
    cfg->braking_strength = esc_round_u8(d->brake_strength * 255.0f, 0.0f, 255.0f);
    cfg->brake_on_stop = d->brake_on_stop ? 1u : 0u;
    if (d->temp_prot_c > 0.0f) {
        float n = mt_roundf((d->temp_prot_c - 80.0f) / 10.0f) + 1.0f;
        cfg->temperature_protection = esc_round_u8(n, 1.0f, 7.0f);
    } else {
        cfg->temperature_protection = 0u;
    }
    if (d->startup_duty_min > 0.0f)
        cfg->startup_power_min =
            esc_round_u8(d->startup_duty_min * 255.0f, 0.0f, 255.0f);
    if (d->startup_duty_max > 0.0f)
        cfg->startup_power_max =
            esc_round_u8(d->startup_duty_max * 255.0f, 0.0f, 80.0f);
}

void pt_esc_cfg_sync_desc(const pt_esc_cfg* cfg, pt_esc_desc* d) {
    if (!cfg || !d) return;
    d->pwm_khz = cfg->pwm_khz;
    d->timing = (uint8_t)(cfg->commutation_timing - 1u);
    d->demag = (uint8_t)(cfg->demag_compensation - 1u);
    d->direction = (uint8_t)(cfg->direction - 1u);
    d->brake_on_stop = cfg->brake_on_stop;
    d->rpm_power_slope = (float)cfg->rpm_power_slope;
    d->brake_strength = (float)cfg->braking_strength / 255.0f;
    d->temp_prot_c =
        cfg->temperature_protection ? 80.0f + 10.0f * (float)(cfg->temperature_protection - 1u)
                                    : 0.0f;
    d->startup_duty_min = (float)cfg->startup_power_min / 255.0f;
    d->startup_duty_max = (float)cfg->startup_power_max / 255.0f;
}

/* ------------------------------------------------------------------ */
/* Очередь событий ESC                                                 */
/* ------------------------------------------------------------------ */
static void esc_ev_push(pt_esc_ext* x, uint8_t kind, uint8_t tone_id,
                        uint8_t strength, float freq_hz, float duration_ms) {
    if (!x) return;
    pt_esc_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.tick = x->tick;
    ev.esc_index = 0u; /* подставляется pt_world при переносе в очередь мира */
    ev.kind = kind;
    ev.tone_id = tone_id;
    ev.strength = strength;
    ev.freq_hz = freq_hz;
    ev.duration_ms = duration_ms;
    if (x->evq_count >= PT_ESC_EVQ_CAP) {
        x->evq_head = (uint8_t)((x->evq_head + 1u) % PT_ESC_EVQ_CAP);
        x->evq_count--;
    }
    x->evq[x->evq_tail] = ev;
    x->evq_tail = (uint8_t)((x->evq_tail + 1u) % PT_ESC_EVQ_CAP);
    x->evq_count++;
}

static void esc_em_tone(pt_esc_ext* x, uint8_t kind, uint8_t tone_id,
                        uint8_t strength, int short_beep) {
    float f = 0.0f, d = 0.0f;
    esc_tone_freq_dur(tone_id, short_beep, &f, &d);
    esc_ev_push(x, kind, tone_id, strength, f, d);
}

static void esc_em_beep(pt_esc_ext* x, uint8_t tone_id, uint8_t strength) {
    esc_em_tone(x, (uint8_t)PT_ESC_EV_BEEP, tone_id, strength, 0);
}

static void esc_em_short(pt_esc_ext* x, uint8_t tone_id) {
    uint8_t kind = tone_id == 1u ? (uint8_t)PT_ESC_EV_F1_SHORT
                                 : (uint8_t)PT_ESC_EV_F2_SHORT;
    esc_em_tone(x, kind, tone_id, x->cfg.beep_strength, 1);
}

static void esc_em_signal_lost(pt_esc_ext* x) {
    for (uint8_t t = 1u; t <= 3u; t++)
        esc_em_tone(x, (uint8_t)PT_ESC_EV_SIGNAL_LOST, t, x->cfg.beep_strength, 0);
}

static void esc_em_stalled(pt_esc_ext* x) {
    static const uint8_t seq[3] = { 3u, 2u, 1u };
    for (int i = 0; i < 3; i++)
        esc_em_tone(x, (uint8_t)PT_ESC_EV_MOTOR_STALLED, seq[i], x->cfg.beep_strength, 0);
}

static void esc_em_safety_no_arm(pt_esc_ext* x) {
    esc_em_tone(x, (uint8_t)PT_ESC_EV_F2_SHORT, 2u, x->cfg.beep_strength, 1);
    esc_em_tone(x, (uint8_t)PT_ESC_EV_F1_SHORT, 1u, x->cfg.beep_strength, 1);
}

int pt_esc_ext_poll_event(pt_esc_ext* x, pt_esc_event* out) {
    if (!x || !out || x->evq_count == 0u) return 0;
    *out = x->evq[x->evq_head];
    x->evq_head = (uint8_t)((x->evq_head + 1u) % PT_ESC_EVQ_CAP);
    x->evq_count--;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Полный приватный путь (pt_world)                                    */
/* ------------------------------------------------------------------ */
static void esc_sync_reverse(pt_esc* e, pt_esc_ext* x) {
    if (!x->flag_pgm_bidir) {
        e->reverse = x->flag_pgm_dir_rev;
    } else if (e->state == PT_ESC_ST_DISARMED || e->state == PT_ESC_ST_IDLE) {
        e->reverse = x->flag_pgm_dir_rev;
    }
}

void pt_esc_ext_reset_runtime(pt_esc* e, pt_esc_ext* x) {
    if (!x) return;
    x->flag_startup_phase = 0u;
    x->flag_initial_run_phase = 0u;
    x->flag_motor_started = 0u;
    x->flag_motor_running = 0u;
    x->flag_demag_notify = 0u;
    x->flag_desync_notify = 0u;
    x->flag_stall_notify = 0u;
    x->flag_high_rpm = 0u;
    x->signal_seen = 0u;
    x->glitch_blocked = 0u;
    x->startup_stall_cnt = 0u;
    x->initial_rot_req = 12u;
    x->temp_setpoint = 255u;
    x->pwm_limit_beg =
        x->cfg.startup_power_max > 80u ? 80u : x->cfg.startup_power_max;
    x->pwm_limit_by_rpm = 255u;
    x->pwm_limit = 255u;
    x->demag_metric_u8 = 120u;
    x->demag_metric_max_u8 = 120u;
    x->brake_active = 0u;
    x->brake_dir_change = 0u;
    x->ext_tele_h = 0u;
    x->ext_tele_l = 0u;
    x->ext_tele_pending_valid = 0u;
    x->startup_comm_acc = 0.0f;
    x->initial_rot_acc = 0.0f;
    x->retry_wait_s = 0.0f;
    x->glitch_s = 0.0f;
    x->demag_comm_acc = 0.0f;
    x->brake_timer_s = 0.0f;
    x->sched_tick_acc_s = 0.0f;
    x->sched_counter = 0u;
    x->beacon_tick_acc_s = 0.0f;
    x->beacon_timer_x = 0u;
    x->beacon_delay_cnt = 0u;
    x->evq_head = 0u;
    x->evq_tail = 0u;
    x->evq_count = 0u;
    (void)e;
}

void pt_esc_ext_init(pt_esc_ext* x, const pt_esc_desc* d, uint8_t pole_pairs,
                     uint8_t esc_index) {
    (void)esc_index;
    if (!x) return;
    memset(x, 0, sizeof(*x));
    pt_esc_cfg_from_desc(&x->cfg, d);
    x->pole_pairs = pole_pairs ? pole_pairs : (uint8_t)PT_DEFAULT_POLE_PAIRS;
    x->flag_pgm_dir_rev = (uint8_t)((x->cfg.direction - 1u) & 1u);
    x->flag_pgm_bidir = (uint8_t)(((x->cfg.direction - 1u) >> 1) & 1u);
    x->flag_ext_tele = (d && d->edt_enable) ? 1u : 0u;
    x->flag_user_reverse = 0u;
    pt_esc_ext_reset_runtime((pt_esc*)0, x);
    x->pwm_limit_beg =
        x->cfg.startup_power_max > 80u ? 80u : x->cfg.startup_power_max;
    x->tick = 0u;
    /* Startup melody при включении питания/сбросе (Bluejay.asm:498-499). */
    if (x->cfg.startup_beep && x->cfg.startup_melody_len > 0u &&
        x->cfg.startup_melody[0] != 0xFFu) {
        float f = 0.0f, d0 = 0.0f;
        esc_tone_freq_dur(1u, 0, &f, &d0);
        esc_ev_push(x, (uint8_t)PT_ESC_EV_STARTUP_MELODY, 0u, x->cfg.beep_strength,
                    f, 1041.0f);
    }
}

void pt_esc_ext_apply_cfg(pt_esc* e, pt_esc_ext* x, const pt_esc_cfg* cfg) {
    if (!e || !x || !cfg || !pt_esc_cfg_valid(cfg)) return;
    x->cfg = *cfg;
    x->flag_pgm_dir_rev = (uint8_t)((cfg->direction - 1u) & 1u);
    x->flag_pgm_bidir = (uint8_t)(((cfg->direction - 1u) >> 1) & 1u);
    x->pwm_limit_beg = cfg->startup_power_max > 80u ? 80u : cfg->startup_power_max;
    if (x->flag_startup_phase) x->pwm_limit_by_rpm = x->pwm_limit_beg;
    pt_esc_cfg_sync_desc(cfg, &e->desc);
    esc_sync_reverse(e, x);
}

/* Приведение физического demag-сигнала к firmware-метрике 0..255. */
static void esc_update_demag(pt_esc* e, pt_esc_ext* x, float omega, float dt) {
    float pp = (float)(x->pole_pairs ? x->pole_pairs : 1u);
    float comm_rate = mt_fabsf(omega) * pp * 6.0f / PT_TWO_PI_F;
    int demag_event = (!x->flag_initial_run_phase && !x->flag_startup_phase &&
                       e->demag_metric > 0.85f)
                          ? 1
                          : 0;
    x->demag_comm_acc += comm_rate * dt;
    int guard = 0;
    while (x->demag_comm_acc >= 1.0f && guard < 64) {
        x->demag_comm_acc -= 1.0f;
        uint32_t m = (7u * (uint32_t)x->demag_metric_u8 +
                      (demag_event ? 256u : 0u)) >>
                     3;
        if (m > 255u) m = 255u;
        if (m < 120u) m = 120u;
        x->demag_metric_u8 = (uint8_t)m;
        if (demag_event) x->flag_demag_notify = 1u;
        if (x->demag_metric_u8 > x->demag_metric_max_u8)
            x->demag_metric_max_u8 = x->demag_metric_u8;
        uint8_t thr = 255u;
        if (x->cfg.demag_compensation == 2u) thr = 160u;
        else if (x->cfg.demag_compensation == 3u) thr = 130u;
        if (x->demag_metric_u8 >= thr && thr < 255u) {
            x->flag_desync_notify = 1u;
            x->demag_cut_pending = 1u;
        }
        guard++;
    }
    if (e->demag_metric > 0.85f && !x->flag_initial_run_phase &&
        !x->flag_startup_phase) {
        uint8_t thr = 255u;
        if (x->cfg.demag_compensation == 2u) thr = 160u;
        else if (x->cfg.demag_compensation == 3u) thr = 130u;
        if (x->demag_metric_u8 >= thr && thr < 255u) {
            x->flag_desync_notify = 1u;
            x->demag_cut_pending = 1u;
        }
    }
}

/* Вычисление Comm_Period4x (0.5 мкс тики) и H = high byte. */
static uint32_t esc_comm_period4x(const pt_esc* e, const pt_esc_ext* x,
                                  uint32_t* h_out) {
    float pp = (float)(x->pole_pairs ? x->pole_pairs : 1u);
    float f_e = mt_fabsf(e->omega_rad_s) * pp / PT_TWO_PI_F;
    uint32_t cp = ESC_COMM_PERIOD_MAX;
    if (f_e > 1.0e-3f) {
        float v = 4.0e6f / (3.0f * f_e);
        if (!(v >= 0.0f)) v = 0.0f;
        if (v > (float)ESC_COMM_PERIOD_MAX) v = (float)ESC_COMM_PERIOD_MAX;
        cp = (uint32_t)v;
    }
    if (h_out) *h_out = cp >> 8;
    return cp;
}

static void esc_update_rpm_limit(pt_esc* e, pt_esc_ext* x) {
    uint32_t H = 0u;
    uint32_t cp = esc_comm_period4x(e, x, &H);
    x->flag_high_rpm = (H < 2u) ? 1u : 0u;
    if (x->flag_high_rpm) {
        uint32_t target = x->cfg.mcu_class == 1u ? 228u : 160u;
        uint32_t lim = x->pwm_limit_by_rpm;
        if (cp < target) {
            if (lim > 1u) lim--;
        } else {
            if (lim < 255u) lim++;
        }
        x->pwm_limit_by_rpm = (uint8_t)lim;
        return;
    }
    /* set_pwm_limit_low_rpm (Power.asm:50-107). */
    if (x->flag_startup_phase) {
        x->pwm_limit_by_rpm = x->pwm_limit_beg;
        return;
    }
    uint32_t slope = x->cfg.rpm_power_slope;
    if (slope == 0u) {
        x->pwm_limit_by_rpm = 255u;
        return;
    }
    if (H == 0u) {
        x->pwm_limit_by_rpm = 255u;
        return;
    }
    uint32_t c = x->flag_initial_run_phase ? 127u : 255u;
    uint32_t quot = c / H;
    uint32_t prod = quot * slope;
    if (prod > 255u) {
        x->pwm_limit_by_rpm = 255u;
        return;
    }
    if (prod < x->pwm_limit_beg) prod = x->pwm_limit_beg;
    x->pwm_limit_by_rpm = (uint8_t)prod;
}

/* ADC-шкала Bluejay: 2S+ база 49, 1S база 92 (TEMP_LIMIT_*), шаг 9/10°C. */
float pt_esc_temp_adc(const pt_esc_cfg* c, float temp_c) {
    float base = c->power_rating == 1u ? 92.0f : 49.0f;
    return esc_clampf(base + (temp_c - 80.0f) * 0.9f, 0.0f, 255.0f);
}

static float esc_temp_to_adc(const pt_esc_cfg* c, float temp_c) {
    return pt_esc_temp_adc(c, temp_c);
}

static uint16_t esc_temp_limit_adc(const pt_esc_cfg* c) {
    uint32_t base = c->power_rating == 1u ? 92u : 49u;
    uint32_t n = c->temperature_protection;
    if (n == 0u) return 0u;
    return (uint16_t)(base + 9u * (n - 1u));
}

static void esc_scheduler_step(pt_esc* e, pt_esc_ext* x, uint32_t step) {
    e->edt_phase = (uint8_t)(step & 7u);
    if ((step & 1u) == 0u) {
        if (x->cfg.temperature_protection != 0u) {
            float adc = esc_temp_to_adc(&x->cfg, e->temp_c);
            float lim = (float)esc_temp_limit_adc(&x->cfg);
            uint8_t sp = 255u;
            if (adc >= lim + 12.0f) sp = 50u;
            else if (adc >= lim + 8.0f) sp = 100u;
            else if (adc >= lim + 4.0f) sp = 150u;
            else if (adc >= lim) sp = 200u;
            x->temp_setpoint = sp;
        } else {
            x->temp_setpoint = 255u;
        }
        if (x->flag_ext_tele) {
            x->ext_tele_l = x->demag_metric_u8;
            x->ext_tele_h = 0x0Cu;
            x->ext_tele_pending_valid = 1u;
        }
    } else {
        if (x->cfg.temperature_protection != 0u) {
            if (x->pwm_limit < x->temp_setpoint) x->pwm_limit++;
            else if (x->pwm_limit > x->temp_setpoint) x->pwm_limit--;
        }
        if (x->flag_ext_tele) {
            if (step == 1u) {
                uint32_t mm = x->demag_metric_max_u8 >= 120u
                                  ? (uint32_t)(x->demag_metric_max_u8 - 120u) / 9u
                                  : 0u;
                if (mm > 15u) mm = 15u;
                uint8_t st = (uint8_t)mm;
                if (x->flag_demag_notify) st |= 0x80u;
                if (x->flag_desync_notify) st |= 0x40u;
                if (x->flag_stall_notify) st |= 0x20u;
                x->flag_demag_notify = 0u;
                x->flag_desync_notify = 0u;
                x->flag_stall_notify = 0u;
                x->ext_tele_l = st;
                x->ext_tele_h = 0x0Eu;
            } else if (step == 3u) {
                x->ext_tele_l = 0x88u;
                x->ext_tele_h = 0x08u;
            } else if (step == 5u) {
                x->ext_tele_l = 0xAAu;
                x->ext_tele_h = 0x0Au;
            } else {
                float tc = mt_roundf(e->temp_c);
                if (tc < 0.0f) tc = 0.0f;
                if (tc > 255.0f) tc = 255.0f;
                x->ext_tele_l = (uint8_t)tc;
                x->ext_tele_h = 0x02u;
            }
            x->ext_tele_pending_valid = 1u;
        }
    }
}

static void esc_update_scheduler(pt_esc* e, pt_esc_ext* x, float dt) {
    x->sched_tick_acc_s += dt;
    int guard = 0;
    while (x->sched_tick_acc_s >= ESC_SCHED_TICK_S && guard < 4096) {
        x->sched_tick_acc_s -= ESC_SCHED_TICK_S;
        x->sched_counter++;
        if ((x->sched_counter & 7u) == 0u) {
            uint32_t step = (x->sched_counter >> 3) & 7u;
            esc_scheduler_step(e, x, step);
            if (x->flag_initial_run_phase && x->pwm_limit > x->pwm_limit_beg)
                x->pwm_limit = x->pwm_limit_beg;
        }
        guard++;
    }
}

static void esc_update_beacon(pt_esc* e, pt_esc_ext* x, float dt) {
    if (!e->armed || e->state != PT_ESC_ST_IDLE || e->throttle_cmd >= PT_DSHOT_MIN_THROTTLE)
        return;
    if (e->t_since_frame_s > ESC_TIMEOUT_IDLE_S) return;
    x->beacon_tick_acc_s += dt;
    int guard = 0;
    while (x->beacon_tick_acc_s >= ESC_BEACON_TICK_S && guard < 4096) {
        x->beacon_tick_acc_s -= ESC_BEACON_TICK_S;
        x->beacon_timer_x++;
        if (x->beacon_timer_x >= ESC_BEACON_TICKS) {
            x->beacon_timer_x = 0u;
            x->beacon_delay_cnt++;
            uint32_t threshold = 200u;
            uint8_t dly = x->cfg.beacon_delay;
            if (dly == 1u) threshold = 20u;
            else if (dly == 2u) threshold = 40u;
            else if (dly == 3u) threshold = 100u;
            else if (dly == 4u) threshold = 200u;
            else {
                x->beacon_delay_cnt = 0u;
                threshold = 0xFFFFFFFFu;
            }
            if (x->beacon_delay_cnt >= threshold && threshold != 0xFFFFFFFFu) {
                x->beacon_delay_cnt--;
                esc_em_tone(x, (uint8_t)PT_ESC_EV_BEACON, 4u, x->cfg.beacon_strength, 0);
            }
        }
        guard++;
    }
}

static void esc_prepare_telemetry(pt_esc* e, pt_esc_ext* x) {
    if (!e->desc.bidirectional_telemetry) {
        e->telemetry_field12 = 0u;
        e->telemetry_frame16 = 0u;
        return;
    }
    uint16_t field;
    if (x->ext_tele_pending_valid) {
        field = pt_telemetry_edt_field(x->ext_tele_h, x->ext_tele_l);
        x->ext_tele_pending_valid = 0u;
        x->ext_tele_h = 0u;
    } else {
        uint32_t erpm = (uint32_t)mt_fabsf(e->erpm_meas);
        field = pt_telemetry_encode_erpm(erpm);
    }
    e->telemetry_field12 = field;
    e->telemetry_frame16 = pt_telemetry_frame16(field);
}

/* Обработка DShot-команды (6× или beep) в wait_for_start. */
static void esc_exec_cmd_bluejay(pt_esc* e, pt_esc_ext* x, uint16_t cmd) {
    switch (cmd) {
        case 7u:
            x->flag_pgm_dir_rev = 0u;
            esc_sync_reverse(e, x);
            break;
        case 8u:
            x->flag_pgm_dir_rev = 1u;
            esc_sync_reverse(e, x);
            break;
        case 9u:
            x->flag_pgm_bidir = 0u;
            esc_sync_reverse(e, x);
            break;
        case 10u:
            x->flag_pgm_bidir = 1u;
            break;
        case 12u: {
            uint8_t dir = (uint8_t)(1u + (x->flag_pgm_dir_rev ? 1u : 0u) +
                                    (x->flag_pgm_bidir ? 2u : 0u));
            x->cfg.direction = dir;
            e->desc.direction = (uint8_t)(dir - 1u);
            esc_ev_push(x, (uint8_t)PT_ESC_EV_SAVE_SETTINGS, dir, 0u, 0.0f, 0.0f);
            break;
        }
        case 13u:
            x->ext_tele_l = 0x00u;
            x->ext_tele_h = 0x0Eu;
            x->ext_tele_pending_valid = 1u;
            x->flag_ext_tele = 1u;
            e->desc.edt_enable = 1u;
            break;
        case 14u:
            x->ext_tele_l = 0xFFu;
            x->ext_tele_h = 0x0Eu;
            x->ext_tele_pending_valid = 1u;
            x->flag_ext_tele = 0u;
            e->desc.edt_enable = 0u;
            break;
        case 20u:
            x->flag_pgm_dir_rev = (uint8_t)((x->cfg.direction - 1u) & 1u);
            x->flag_user_reverse = 0u;
            esc_sync_reverse(e, x);
            break;
        case 21u:
            x->flag_pgm_dir_rev = (uint8_t)(!((x->cfg.direction - 1u) & 1u));
            x->flag_user_reverse = 1u;
            esc_sync_reverse(e, x);
            break;
        default:
            break; /* 6 не реализована; 32/33 в 0.21 отсутствуют */
    }
}

void pt_esc_ext_dshot_rx(pt_esc* e, pt_esc_ext* x, uint16_t frame) {
    if (!e || !x || e->magic != PT_ESC_MAGIC) return;
    uint16_t value12 = 0u;
    uint8_t telem = 0u;
    if (pt_dshot_decode(frame, e->desc.bidirectional_telemetry, &value12, &telem) !=
        MT_OK) {
        e->crc_errors++;
        return;
    }
    e->frames_ok++;
    e->last_frame = frame;
    e->telem_req = telem;
    e->t_since_frame_s = 0.0f;
    if (e->state == PT_ESC_ST_SIGNAL_LOST) {
        e->state = PT_ESC_ST_DISARMED;
        e->t_state_s = 0.0f;
    }
    if (!x->signal_seen) {
        x->signal_seen = 1u;
        esc_em_short(x, 1u);
    }
    /* Телеметрический пакет готовится до обработки команды текущего кадра
     * (Bluejay.asm: wait_for_start_no_beep -> dshot_tlm_create_packet, затем
     * dshot_cmd_check): ответ 0x0E00/0x0EFF уходит на следующий запрос. */
    if (e->desc.bidirectional_telemetry && telem) esc_prepare_telemetry(e, x);
    uint16_t cmd = value12;
    int wait_loop = (e->armed && e->state == PT_ESC_ST_IDLE) ? 1 : 0;
    if (cmd < PT_DSHOT_MIN_THROTTLE) {
        if (telem && wait_loop) {
            if (cmd >= 1u && cmd <= 5u) {
                esc_em_beep(x, (uint8_t)cmd, x->cfg.beacon_strength);
                e->cmd_repeat = 0u;
                e->last_cmd = 0u;
            } else if (cmd >= 7u && cmd <= 21u) {
                if (cmd == e->last_cmd) {
                    if (e->cmd_repeat < 1000u) e->cmd_repeat++;
                } else {
                    e->last_cmd = cmd;
                    e->cmd_repeat = 1u;
                }
                if (e->cmd_repeat >= PT_CMD_REPEAT_COUNT_6) {
                    esc_exec_cmd_bluejay(e, x, cmd);
                    e->cmd_repeat = 0u;
                    e->last_cmd = 0u;
                }
            } else {
                e->cmd_repeat = 0u;
                e->last_cmd = cmd;
            }
        } else {
            e->cmd_repeat = 0u;
            e->last_cmd = cmd;
        }
    } else {
        e->cmd_repeat = 0u;
        e->last_cmd = 0u;
    }
    e->throttle_cmd = cmd;
}

static void esc_update_throttle_norm_ext(pt_esc* e, pt_esc_ext* x) {
    uint16_t cmd = e->throttle_cmd;
    if (x->flag_pgm_bidir) {
        float norm;
        if (cmd >= PT_DSHOT_3D_FORWARD_MIN) {
            norm = (float)(cmd - PT_DSHOT_3D_FORWARD_MIN) /
                   (float)(PT_DSHOT_MAX_THROTTLE - PT_DSHOT_3D_FORWARD_MIN);
        } else if (cmd >= PT_DSHOT_MIN_THROTTLE) {
            norm = -(float)(PT_DSHOT_3D_REVERSE_MAX - cmd) /
                   (float)(PT_DSHOT_3D_REVERSE_MAX - PT_DSHOT_MIN_THROTTLE);
        } else {
            norm = 0.0f;
        }
        if (x->flag_pgm_dir_rev) norm = -norm;
        e->throttle_norm = norm;
    } else {
        float norm = 0.0f;
        if (cmd >= PT_DSHOT_MIN_THROTTLE) {
            norm = (float)(cmd - PT_DSHOT_MIN_THROTTLE) / (float)PT_DSHOT_RANGE;
        }
        e->throttle_norm = mt_saturate(norm);
        e->reverse = x->flag_pgm_dir_rev;
    }
}

static uint32_t esc_gas11_ext(const pt_esc* e, const pt_esc_ext* x) {
    float mag = mt_saturate(mt_fabsf(e->throttle_norm));
    uint32_t gas = (uint32_t)mt_roundf(mag * 2047.0f);
    if (gas > 2047u) gas = 2047u;
    if (!x->flag_motor_started && x->flag_initial_run_phase) {
        if (gas < 256u) {
            uint32_t lo = gas & 0xFFu;
            if (lo < x->cfg.startup_power_min) gas = x->cfg.startup_power_min;
        }
        if (x->startup_stall_cnt > 0u) {
            gas += (uint32_t)x->startup_stall_cnt * 40u;
            if (gas > 2047u) gas = 2047u;
        }
    }
    return gas;
}

static float esc_apply_duty_ext(pt_esc* e, const pt_esc_ext* x, float duty) {
    int nbits = 10;
    uint8_t khz = x->cfg.pwm_khz;
    if (khz >= 96u) nbits = 8;
    else if (khz >= 48u) nbits = 9;
    if (x->cfg.mcu_class == 1u && nbits > 8) nbits--;
    uint32_t maxcode = (1u << nbits) - 1u;
    float dd = mt_saturate(duty);
    /* Пишем в ШИМ-регистр целую часть кода (округление вверх давало
     * фактическую скважность выше лимита тока ESC/АКБ). Dithering в v0.21 нет. */
    float scaled = dd * (float)maxcode;
    uint32_t code = scaled > 0.0f ? (uint32_t)scaled : 0u;
    if (code > maxcode) code = maxcode;
    e->dither_acc = 0u;
    return (float)code / (float)maxcode;
}

static void esc_exit_run_stop(pt_esc* e, pt_esc_ext* x, int brake_hold) {
    x->flag_startup_phase = 0u;
    x->flag_initial_run_phase = 0u;
    x->flag_motor_started = 0u;
    x->flag_motor_running = 0u;
    x->brake_dir_change = 0u;
    x->startup_comm_acc = 0.0f;
    x->initial_rot_acc = 0.0f;
    x->retry_wait_s = 0.0f;
    e->duty_target = 0.0f;
    e->duty_applied = 0.0f;
    if (!x->flag_user_reverse) {
        x->flag_ext_tele = 0u;
        x->ext_tele_pending_valid = 0u;
    }
    if (x->cfg.brake_on_stop && brake_hold && e->armed) {
        x->brake_active = 1u;
    } else {
        x->brake_active = 0u;
    }
    x->brake_timer_s = 0.0f;
    e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
    e->t_state_s = 0.0f;
    x->beacon_delay_cnt = 0u;
    x->beacon_timer_x = 0u;
    x->beacon_tick_acc_s = 0.0f;
}

static void esc_stall_or_fault(pt_esc* e, pt_esc_ext* x, int running_ok) {
    if (running_ok) {
        x->startup_stall_cnt = 0u;
        e->startup_attempts = 0u;
        esc_exit_run_stop(e, x, 1);
        return;
    }
    if (x->startup_stall_cnt < 250u) x->startup_stall_cnt++;
    e->startup_attempts = x->startup_stall_cnt;
    x->flag_stall_notify = 1u;
    if (x->startup_stall_cnt >= 3u) {
        esc_em_stalled(x);
        if (!x->flag_user_reverse) {
            x->flag_ext_tele = 0u;
            x->ext_tele_pending_valid = 0u;
        }
        x->flag_startup_phase = 0u;
        x->flag_initial_run_phase = 0u;
        x->flag_motor_started = 0u;
        x->flag_motor_running = 0u;
        x->retry_wait_s = 0.0f;
        e->armed = 0u;
        e->t_arm_zero_s = 0.0f;
        e->state = PT_ESC_ST_DISARMED;
        e->fault = PT_FAULT_STALL;
        e->t_state_s = 0.0f;
        x->signal_seen = 1u;
        esc_em_short(x, 1u);
    } else {
        x->flag_startup_phase = 1u;
        x->flag_initial_run_phase = 1u;
        x->flag_motor_started = 0u;
        x->flag_motor_running = 0u;
        x->startup_comm_acc = 0.0f;
        x->initial_rot_acc = 0.0f;
        x->retry_wait_s = ESC_RETRY_WAIT_S;
        e->t_state_s = 0.0f;
        x->pwm_limit_beg =
            x->cfg.startup_power_max > 80u ? 80u : x->cfg.startup_power_max;
        x->pwm_limit_by_rpm = x->pwm_limit_beg;
        x->pwm_limit = x->pwm_limit_beg;
        x->temp_setpoint = x->pwm_limit_beg;
    }
}

static void esc_finish_initial_run(pt_esc* e, pt_esc_ext* x) {
    (void)e;
    x->flag_initial_run_phase = 0u;
    x->flag_motor_started = 1u;
    x->flag_motor_running = 1u;
    x->pwm_limit = 255u;
    x->temp_setpoint = 255u;
    x->startup_stall_cnt = 0u;
}

void pt_esc_ext_step(pt_esc* e, pt_esc_ext* x, float dt, pt_esc_out* out) {
    if (!e || !x || !out || e->magic != PT_ESC_MAGIC) {
        if (out) memset(out, 0, sizeof(*out));
        return;
    }
    pt_sanitize_f(&dt);
    if (!(dt > 0.0f)) dt = PT_DT_S;
    pt_sanitize_f(&e->v_bus_v);
    pt_sanitize_f(&e->omega_rad_s);
    float omega = e->omega_rad_s;
    int frame_rx = (!(e->t_since_frame_s > 0.0f) && e->frames_ok > 0u) ? 1 : 0;

    e->t_state_s += dt;
    e->t_since_frame_s += dt;

    /* --- таймаут DShot: 0.16 с в run-режиме, 0.32 с в idle --- */
    int run_mode = (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN ||
                    e->state == PT_ESC_ST_BRAKE)
                       ? 1
                       : 0;
    float timeout = run_mode ? ESC_TIMEOUT_RUN_S : ESC_TIMEOUT_IDLE_S;
    if (e->t_since_frame_s > timeout && e->state != PT_ESC_ST_SIGNAL_LOST) {
        if (run_mode) {
            esc_exit_run_stop(e, x, 1);
        } else {
            if (x->signal_seen) esc_em_signal_lost(x);
            if (!x->flag_user_reverse) {
                x->flag_ext_tele = 0u;
                x->ext_tele_pending_valid = 0u;
            }
            e->armed = 0u;
            e->t_arm_zero_s = 0.0f;
            e->state = PT_ESC_ST_SIGNAL_LOST;
            e->fault = PT_FAULT_NONE;
            e->t_state_s = 0.0f;
            x->flag_startup_phase = 0u;
            x->flag_initial_run_phase = 0u;
            x->flag_motor_started = 0u;
            x->flag_motor_running = 0u;
            x->signal_seen = 0u;
            x->brake_active = 0u;
            x->brake_dir_change = 0u;
        }
    }

    esc_update_throttle_norm_ext(e, x);
    int cmd_zero = (e->throttle_cmd < PT_DSHOT_MIN_THROTTLE);

    /* --- arming: 10 тиков T2 (0.321 с) валидных нулевых кадров --- */
    if (cmd_zero) {
        if (frame_rx) e->t_arm_zero_s += dt;
    } else {
        e->t_arm_zero_s = 0.0f;
    }
    if (!e->armed && e->t_arm_zero_s >= ESC_ARM_ZERO_S) {
        e->armed = 1u;
        e->fault = PT_FAULT_NONE;
        esc_em_short(x, 2u);
        x->beacon_delay_cnt = 0u;
        x->beacon_timer_x = 0u;
        x->beacon_tick_acc_s = 0.0f;
    }
    if (!e->armed && e->state != PT_ESC_ST_SIGNAL_LOST && e->state != PT_ESC_ST_FAULT)
        e->state = PT_ESC_ST_DISARMED;

    /* --- brownout --- */
    if (e->v_bus_v < e->desc.v_brownout_v && e->state != PT_ESC_ST_SIGNAL_LOST &&
        e->state != PT_ESC_ST_DISARMED) {
        if (e->state == PT_ESC_ST_RUN || e->state == PT_ESC_ST_STARTUP ||
            e->state == PT_ESC_ST_BRAKE || e->state == PT_ESC_ST_IDLE) {
            e->state = PT_ESC_ST_FAULT;
            e->fault = PT_FAULT_BROWNOUT;
            e->t_state_s = 0.0f;
            x->flag_motor_running = 0u;
            x->flag_startup_phase = 0u;
            x->flag_initial_run_phase = 0u;
            x->brake_active = 0u;
            x->brake_dir_change = 0u;
        }
    }

    /* --- фазы старта/начального прогона по оборотам --- */
    float pp = (float)(x->pole_pairs ? x->pole_pairs : 1u);
    float rev_rate = mt_fabsf(omega) * pp / PT_TWO_PI_F;
    if (e->state == PT_ESC_ST_STARTUP) {
        if (x->flag_startup_phase) {
            x->startup_comm_acc += rev_rate * 6.0f * dt;
            if (x->startup_comm_acc >= 24.0f) {
                x->flag_startup_phase = 0u;
                x->startup_comm_acc = 0.0f;
            }
        } else if (x->flag_initial_run_phase) {
            x->initial_rot_acc += rev_rate * dt;
            if (x->initial_rot_acc >= (float)x->initial_rot_req) {
                esc_finish_initial_run(e, x);
                e->state = PT_ESC_ST_RUN;
                e->t_state_s = 0.0f;
            }
        }
    } else if (e->state == PT_ESC_ST_RUN && x->flag_initial_run_phase &&
               !x->flag_startup_phase) {
        x->initial_rot_acc += rev_rate * dt;
        if (x->initial_rot_acc >= (float)x->initial_rot_req) {
            esc_finish_initial_run(e, x);
        }
    }

    /* --- демодуляция / RPM / температура / маяк --- */
    esc_update_demag(e, x, omega, dt);
    esc_update_rpm_limit(e, x);
    esc_update_scheduler(e, x, dt);
    if (x->flag_initial_run_phase && x->pwm_limit > x->pwm_limit_beg)
        x->pwm_limit = x->pwm_limit_beg;
    esc_update_beacon(e, x, dt);

    int demag_cut_now = x->demag_cut_pending;
    x->demag_cut_pending = 0u;

    /* --- FSM --- */
    switch (e->state) {
        case PT_ESC_ST_DISARMED:
            e->duty_target = 0.0f;
            x->brake_active = 0u;
            if (e->armed) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                x->beacon_delay_cnt = 0u;
                x->beacon_timer_x = 0u;
                x->beacon_tick_acc_s = 0.0f;
            }
            break;

        case PT_ESC_ST_IDLE:
            e->duty_target = 0.0f;
            if (!e->armed) {
                e->state = PT_ESC_ST_DISARMED;
                e->t_state_s = 0.0f;
                break;
            }
            if (cmd_zero) {
                x->glitch_s = 0.0f;
                x->glitch_blocked = 0u;
                /* Brake_On_Stop: удержание COM FET после остановки. */
                if (x->brake_active) {
                    /* уже активен */
                } else if (x->cfg.brake_on_stop && x->brake_timer_s > 0.0f) {
                    x->brake_timer_s += dt;
                    if (x->brake_timer_s >= ESC_BRAKE_ON_STOP_S) x->brake_active = 1u;
                }
            } else {
                x->brake_active = 0u;
                x->brake_timer_s = 0.0f;
                if (!x->glitch_blocked) {
                    x->glitch_s += dt;
                    if (x->glitch_s >= ESC_GLITCH_S) {
                        if (x->cfg.safety_arm_edt && !x->flag_ext_tele) {
                            esc_em_safety_no_arm(x);
                            x->glitch_s = 0.0f;
                            x->glitch_blocked = 1u;
                        } else {
                            x->glitch_s = 0.0f;
                            x->startup_stall_cnt = 0u;
                            e->startup_attempts = 0u;
                            x->flag_startup_phase = 1u;
                            x->flag_initial_run_phase = 1u;
                            x->flag_motor_started = 0u;
                            x->flag_motor_running = 0u;
                            x->startup_comm_acc = 0.0f;
                            x->initial_rot_acc = 0.0f;
                            x->initial_rot_req = 12u;
                            x->retry_wait_s = 0.0f;
                            x->pwm_limit_beg = x->cfg.startup_power_max > 80u
                                                   ? 80u
                                                   : x->cfg.startup_power_max;
                            x->pwm_limit_by_rpm = x->pwm_limit_beg;
                            x->pwm_limit = x->pwm_limit_beg;
                            x->temp_setpoint = x->pwm_limit_beg;
                            x->demag_metric_u8 = 120u;
                            x->demag_metric_max_u8 = 120u;
                            x->demag_comm_acc = 0.0f;
                            x->ext_tele_h = 0u;
                            x->ext_tele_pending_valid = 0u;
                            if (x->flag_pgm_bidir) {
                                e->reverse = (e->throttle_norm < 0.0f) ? 1u : 0u;
                            } else {
                                e->reverse = x->flag_pgm_dir_rev;
                            }
                            e->state = PT_ESC_ST_STARTUP;
                            e->t_state_s = 0.0f;
                            e->fault = PT_FAULT_NONE;
                        }
                    }
                }
            }
            break;

        case PT_ESC_ST_STARTUP: {
            if (!e->armed || cmd_zero) {
                esc_exit_run_stop(e, x, cmd_zero ? 1 : 0);
                break;
            }
            if (x->retry_wait_s > 0.0f) {
                x->retry_wait_s -= dt;
                e->duty_target = 0.0f;
                break;
            }
            /* Старт не удался (нет 24 коммутаций за отведённое время). */
            if ((x->flag_startup_phase && e->t_state_s > ESC_STARTUP_STALL_S &&
                 x->startup_comm_acc < 24.0f) ||
                (!x->flag_startup_phase && x->flag_initial_run_phase &&
                 e->t_state_s > 1.0f && x->initial_rot_acc < 1.0f)) {
                esc_stall_or_fault(e, x, 0);
                break;
            }
            if (!x->flag_startup_phase && !x->flag_initial_run_phase) {
                e->state = PT_ESC_ST_RUN;
                e->t_state_s = 0.0f;
            }
            break;
        }

        case PT_ESC_ST_RUN: {
            if (!e->armed) {
                esc_exit_run_stop(e, x, 0);
                break;
            }
            if (cmd_zero) {
                if (x->cfg.brake_on_stop) {
                    x->brake_timer_s += dt;
                    if (x->brake_timer_s >= ESC_BRAKE_ON_STOP_S) {
                        esc_exit_run_stop(e, x, 1);
                        x->brake_active = 1u;
                    }
                } else {
                    esc_exit_run_stop(e, x, 0);
                }
                break;
            }
            x->brake_timer_s = 0.0f;
            if (x->flag_pgm_bidir) {
                uint8_t want_rev = (e->throttle_norm < 0.0f) ? 1u : 0u;
                if (want_rev != e->reverse) {
                    x->brake_dir_change = 1u;
                    x->brake_active = 1u;
                    x->pwm_limit_by_rpm = x->pwm_limit_beg;
                    e->state = PT_ESC_ST_BRAKE;
                    e->t_state_s = 0.0f;
                    e->duty_target = 0.0f;
                    break;
                }
            }
            if (!x->flag_motor_started && !x->flag_initial_run_phase) {
                /* начальный прогон завершён по счётчику выше */
                esc_finish_initial_run(e, x);
            }
            break;
        }

        case PT_ESC_ST_BRAKE: {
            e->duty_target = 0.0f;
            if (!e->armed) {
                esc_exit_run_stop(e, x, 0);
                break;
            }
            if (!x->brake_dir_change) {
                if (cmd_zero && x->cfg.brake_on_stop) {
                    x->brake_timer_s += dt;
                    if (x->brake_timer_s >= ESC_BRAKE_ON_STOP_S) {
                        esc_exit_run_stop(e, x, 1);
                        x->brake_active = 1u;
                    }
                } else if (cmd_zero) {
                    esc_exit_run_stop(e, x, 0);
                }
                break;
            }
            x->pwm_limit_by_rpm = x->pwm_limit_beg;
            x->brake_active = 1u;
            if (cmd_zero) {
                esc_exit_run_stop(e, x, 0);
                break;
            }
            uint32_t H = 0u;
            (void)esc_comm_period4x(e, x, &H);
            if (H >= 0x40u) {
                uint8_t want_rev = (e->throttle_norm < 0.0f) ? 1u : 0u;
                e->reverse = want_rev;
                x->brake_dir_change = 0u;
                x->brake_active = 0u;
                x->flag_initial_run_phase = 1u;
                x->flag_startup_phase = 0u;
                x->flag_motor_started = 0u;
                x->flag_motor_running = 0u;
                x->initial_rot_acc = 0.0f;
                x->initial_rot_req = 18u;
                e->state = PT_ESC_ST_RUN;
                e->t_state_s = 0.0f;
            }
            break;
        }

        case PT_ESC_ST_DESYNC:
            e->duty_target = 0.0f;
            if (e->t_state_s >= ESC_DESYNC_TIME_S) {
                e->state = e->armed ? PT_ESC_ST_STARTUP : PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                e->fault = PT_FAULT_NONE;
            }
            break;

        case PT_ESC_ST_FAULT:
            e->duty_target = 0.0f;
            x->brake_active = 0u;
            if (e->v_bus_v < e->desc.v_brownout_v) {
                e->fault = PT_FAULT_BROWNOUT;
                e->t_state_s = 0.0f;
                break;
            }
            if (e->t_state_s >= ESC_FAULT_RETRY_S) {
                e->fault = PT_FAULT_NONE;
                e->t_state_s = 0.0f;
                x->startup_stall_cnt = 0u;
                e->startup_attempts = 0u;
                e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
            }
            break;

        case PT_ESC_ST_SIGNAL_LOST:
        default:
            e->duty_target = 0.0f;
            x->brake_active = 0u;
            break;
    }

    /* --- цель скважности (газ + Bluejay limits) --- */
    if (e->state == PT_ESC_ST_RUN || e->state == PT_ESC_ST_STARTUP) {
        if (!(e->state == PT_ESC_ST_STARTUP && x->retry_wait_s > 0.0f)) {
            uint32_t gas = esc_gas11_ext(e, x);
            uint32_t pwm_gas = gas >> 3;
            uint32_t lim = pwm_gas;
            if (x->pwm_limit_by_rpm < lim) lim = x->pwm_limit_by_rpm;
            if (x->pwm_limit < lim) lim = x->pwm_limit;
            if (!x->flag_initial_run_phase && !x->flag_startup_phase)
                e->startup_attempts = 0u;
            float target = (float)lim / 255.0f;
            if (demag_cut_now) target = 0.0f;
            if (e->desc.max_erpm > 0.0f) {
                float ae = mt_fabsf(e->erpm_meas);
                if (ae > e->desc.max_erpm) {
                    float fold = e->desc.max_erpm / ae;
                    float cap = e->duty_applied * fold;
                    if (cap < 0.0f) cap = 0.0f;
                    if (target > cap) target = cap;
                }
            }
            e->duty_target = mt_saturate(target);
        } else {
            e->duty_target = 0.0f;
        }
    } else if (e->state == PT_ESC_ST_BRAKE) {
        e->duty_target = 0.0f;
    } else {
        e->duty_target = 0.0f;
    }

    e->demag_cut = demag_cut_now ? 1u : 0u;
    e->demag_metric_max = (float)x->demag_metric_max_u8;
    e->duty_applied = esc_apply_duty_ext(e, x, e->duty_target);

    memset(out, 0, sizeof(*out));
    out->duty = e->duty_applied;
    out->throttle_norm = e->throttle_norm;
    out->erpm = e->erpm_meas;
    out->period_us = (mt_fabsf(e->erpm_meas) > 1.0f)
                         ? (60000000.0f / mt_fabsf(e->erpm_meas))
                         : 0.0f;
    out->temp_c = e->temp_c;
    out->loss_w = e->loss_w;
    out->demag_metric = e->demag_metric;
    out->state = e->state;
    out->fault = e->fault;
    out->armed = e->armed;
    out->reverse = e->reverse;
    out->telemetry_field12 = e->telemetry_field12;
    out->telemetry_frame16 = e->telemetry_frame16;
    uint32_t flags = 0u;
    if (e->armed) flags |= PT_ESC_OUT_ARMED;
    if (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN)
        flags |= PT_ESC_OUT_RUNNING;
    if (e->state == PT_ESC_ST_BRAKE || x->brake_active) flags |= PT_ESC_OUT_BRAKING;
    if (e->state == PT_ESC_ST_DESYNC) flags |= PT_ESC_OUT_DESYNC;
    if (e->state == PT_ESC_ST_SIGNAL_LOST) flags |= PT_ESC_OUT_SIGNAL_LOST;
    if (e->demag_cut) flags |= PT_ESC_OUT_DEMAG_CUT;
    out->flags = flags;
}

/* ------------------------------------------------------------------ */
/* Перенос событий ESC -> очередь мира                                  */
/* ------------------------------------------------------------------ */
static void w_ev_push(pt_world* w, const pt_esc_event* ev) {
    if (!w || !ev) return;
    if (w->evq_count >= PT_WORLD_EVQ_CAP) {
        w->evq_head = (w->evq_head + 1u) % PT_WORLD_EVQ_CAP;
        w->evq_count--;
        w->evq_dropped++;
    }
    w->evq[w->evq_tail] = *ev;
    w->evq_tail = (w->evq_tail + 1u) % PT_WORLD_EVQ_CAP;
    w->evq_count++;
}

void pt_esc_ext_drain_events(pt_world* w) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    uint32_t n = w->desc.motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    for (uint32_t i = 0; i < n; i++) {
        pt_esc_ext* x = &w->esc_ext[i];
        pt_esc_event ev;
        while (pt_esc_ext_poll_event(x, &ev)) {
            ev.esc_index = (uint8_t)i;
            w_ev_push(w, &ev);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Упрощённый автономный публичный путь (совместимость ABI)            */
/* ------------------------------------------------------------------ */
static void esc_standalone_cmd(pt_esc* e, uint16_t cmd) {
    switch (cmd) {
        case 7u:
        case 20u:
            if (e->desc.direction < PT_DIR_BIDIR) e->desc.direction = PT_DIR_NORMAL;
            break;
        case 8u:
        case 21u:
            if (e->desc.direction < PT_DIR_BIDIR) e->desc.direction = PT_DIR_REVERSED;
            break;
        case 9u:
            if (e->desc.direction >= PT_DIR_BIDIR)
                e->desc.direction = e->reverse ? PT_DIR_REVERSED : PT_DIR_NORMAL;
            break;
        case 10u:
            if (e->desc.direction < PT_DIR_BIDIR) e->desc.direction = PT_DIR_BIDIR;
            break;
        case 13u:
            e->desc.edt_enable = 1u;
            break;
        case 14u:
            e->desc.edt_enable = 0u;
            break;
        default:
            break; /* 1..5 beep no-op, 12 save no-op, 32/33 отсутствуют */
    }
}

void pt_esc_dshot_rx(pt_esc* e, uint16_t dshot_frame) {
    if (!e || e->magic != PT_ESC_MAGIC) return;
    uint16_t value12 = 0u;
    uint8_t telem = 0u;
    if (pt_dshot_decode(dshot_frame, e->desc.bidirectional_telemetry, &value12,
                        &telem) != MT_OK) {
        e->crc_errors++;
        return;
    }
    e->frames_ok++;
    e->last_frame = dshot_frame;
    e->telem_req = telem;
    e->t_since_frame_s = 0.0f;
    if (e->state == PT_ESC_ST_SIGNAL_LOST) {
        e->state = PT_ESC_ST_DISARMED;
        e->t_state_s = 0.0f;
    }
    uint16_t cmd = value12;
    if (e->desc.bidirectional_telemetry && telem) {
        uint16_t field;
        if (e->desc.edt_enable) {
            int tc = (int)mt_roundf(e->temp_c);
            if (tc < 0) tc = 0;
            if (tc > 255) tc = 255;
            field = pt_telemetry_edt_field(PT_EDT_TYPE_TEMPERATURE, (uint8_t)tc);
        } else {
            uint32_t erpm = (uint32_t)mt_fabsf(e->erpm_meas);
            field = pt_telemetry_encode_erpm(erpm);
        }
        e->telemetry_field12 = field;
        e->telemetry_frame16 = pt_telemetry_frame16(field);
    }
    int wait_loop = (e->armed && e->state == PT_ESC_ST_IDLE) ? 1 : 0;
    if (cmd < PT_DSHOT_MIN_THROTTLE) {
        if (telem && wait_loop) {
            if (cmd >= 1u && cmd <= 5u) {
                e->cmd_repeat = 0u;
                e->last_cmd = 0u;
            } else if (cmd >= 7u && cmd <= 21u) {
                if (cmd == e->last_cmd) {
                    if (e->cmd_repeat < 1000u) e->cmd_repeat++;
                } else {
                    e->last_cmd = cmd;
                    e->cmd_repeat = 1u;
                }
                if (e->cmd_repeat >= PT_CMD_REPEAT_COUNT_6) {
                    esc_standalone_cmd(e, cmd);
                    e->cmd_repeat = 0u;
                    e->last_cmd = 0u;
                }
            } else {
                e->cmd_repeat = 0u;
                e->last_cmd = cmd;
            }
        } else {
            e->cmd_repeat = 0u;
            e->last_cmd = cmd;
        }
    } else {
        e->cmd_repeat = 0u;
        e->last_cmd = 0u;
    }
    e->throttle_cmd = cmd;
}

void pt_esc_init(pt_esc* e, const pt_esc_desc* d) {
    if (!e || !d) return;
    memset(e, 0, sizeof(*e));
    e->magic = PT_ESC_MAGIC;
    e->desc = *d;
    e->state = PT_ESC_ST_DISARMED;
    e->fault = PT_FAULT_NONE;
    e->temp_c = d->temp_init_c;
    if (d->direction == PT_DIR_REVERSED || d->direction == PT_DIR_BIDIR_REVERSED)
        e->reverse = 1u;
}

void pt_esc_set_operating_point(pt_esc* e, float v_bus, float omega_rad_s) {
    if (!e || e->magic != PT_ESC_MAGIC) return;
    e->v_bus_v = v_bus;
    e->omega_rad_s = omega_rad_s;
    e->erpm_meas = omega_rad_s * (float)PT_DEFAULT_POLE_PAIRS * 60.0f / PT_TWO_PI_F;
}

void pt_esc_step_ex(pt_esc* e, float v_bus, float omega_rad_s, float dt, pt_esc_out* out) {
    if (!e || e->magic != PT_ESC_MAGIC) {
        if (out) memset(out, 0, sizeof(*out));
        return;
    }
    pt_esc_set_operating_point(e, v_bus, omega_rad_s);
    pt_esc_step(e, dt, out);
}

void pt_esc_step(pt_esc* e, float dt, pt_esc_out* out) {
    if (!e || !out || e->magic != PT_ESC_MAGIC) {
        if (out) memset(out, 0, sizeof(*out));
        return;
    }
    pt_sanitize_f(&dt);
    if (!(dt > 0.0f)) dt = PT_DT_S;
    pt_sanitize_f(&e->v_bus_v);
    pt_sanitize_f(&e->omega_rad_s);
    float omega = e->omega_rad_s;
    int frame_rx = (!(e->t_since_frame_s > 0.0f) && e->frames_ok > 0u) ? 1 : 0;

    pt_esc_cfg cfg;
    pt_esc_cfg_from_desc(&cfg, &e->desc);
    int bidir = (e->desc.direction == PT_DIR_BIDIR ||
                 e->desc.direction == PT_DIR_BIDIR_REVERSED)
                    ? 1
                    : 0;
    int dir_rev = (e->desc.direction == PT_DIR_REVERSED ||
                   e->desc.direction == PT_DIR_BIDIR_REVERSED)
                      ? 1
                      : 0;

    e->t_state_s += dt;
    e->t_since_frame_s += dt;

    int run_mode = (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN ||
                    e->state == PT_ESC_ST_BRAKE)
                       ? 1
                       : 0;
    float timeout = run_mode ? ESC_TIMEOUT_RUN_S : ESC_TIMEOUT_IDLE_S;
    if (e->t_since_frame_s > timeout && e->state != PT_ESC_ST_SIGNAL_LOST) {
        if (run_mode) {
            e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
            e->duty_target = 0.0f;
            e->duty_applied = 0.0f;
            e->t_state_s = 0.0f;
            e->startup_attempts = 0u;
        } else {
            e->armed = 0u;
            e->t_arm_zero_s = 0.0f;
            e->state = PT_ESC_ST_SIGNAL_LOST;
            e->fault = PT_FAULT_NONE;
            e->t_state_s = 0.0f;
        }
    }

    if (bidir) {
        uint16_t cmd = e->throttle_cmd;
        float norm;
        if (cmd >= PT_DSHOT_3D_FORWARD_MIN) {
            norm = (float)(cmd - PT_DSHOT_3D_FORWARD_MIN) /
                   (float)(PT_DSHOT_MAX_THROTTLE - PT_DSHOT_3D_FORWARD_MIN);
        } else if (cmd >= PT_DSHOT_MIN_THROTTLE) {
            norm = -(float)(PT_DSHOT_3D_REVERSE_MAX - cmd) /
                   (float)(PT_DSHOT_3D_REVERSE_MAX - PT_DSHOT_MIN_THROTTLE);
        } else {
            norm = 0.0f;
        }
        if (dir_rev) norm = -norm;
        e->throttle_norm = norm;
    } else {
        float norm = 0.0f;
        if (e->throttle_cmd >= PT_DSHOT_MIN_THROTTLE) {
            norm = (float)(e->throttle_cmd - PT_DSHOT_MIN_THROTTLE) /
                   (float)PT_DSHOT_RANGE;
        }
        e->throttle_norm = mt_saturate(norm);
        e->reverse = (uint8_t)dir_rev;
    }
    int cmd_zero = (e->throttle_cmd < PT_DSHOT_MIN_THROTTLE);

    if (cmd_zero) {
        if (frame_rx) e->t_arm_zero_s += dt;
    } else {
        e->t_arm_zero_s = 0.0f;
    }
    if (!e->armed && e->t_arm_zero_s >= ESC_ARM_ZERO_S) {
        e->armed = 1u;
        e->fault = PT_FAULT_NONE;
    }
    if (!e->armed && e->state != PT_ESC_ST_SIGNAL_LOST && e->state != PT_ESC_ST_FAULT)
        e->state = PT_ESC_ST_DISARMED;

    if (e->v_bus_v < e->desc.v_brownout_v) {
        if (e->state == PT_ESC_ST_RUN || e->state == PT_ESC_ST_STARTUP) {
            e->state = PT_ESC_ST_FAULT;
            e->fault = PT_FAULT_BROWNOUT;
            e->t_state_s = 0.0f;
        }
    }

    /* физическая демодуляция: срез только как упрощённый сигнал */
    if (e->demag_metric > e->demag_metric_max) e->demag_metric_max = e->demag_metric;
    int demag_cut_now = 0;
    if ((e->state == PT_ESC_ST_RUN || e->state == PT_ESC_ST_STARTUP) &&
        e->demag_metric > 0.85f && e->desc.demag > 0u) {
        demag_cut_now = 1;
    }

    /* оценка RPM-лимита (упрощённо, без сохранения между вызовами) */
    float pp = (float)PT_DEFAULT_POLE_PAIRS;
    uint32_t cp = ESC_COMM_PERIOD_MAX;
    float f_e = mt_fabsf(omega) * pp / PT_TWO_PI_F;
    if (f_e > 1.0e-3f) {
        float v = 4.0e6f / (3.0f * f_e);
        if (!(v >= 0.0f)) v = 0.0f;
        if (v > (float)ESC_COMM_PERIOD_MAX) v = (float)ESC_COMM_PERIOD_MAX;
        cp = (uint32_t)v;
    }
    uint32_t H = cp >> 8;
    uint8_t limit_rpm = 255u;
    uint8_t beg = cfg.startup_power_max > 80u ? 80u : cfg.startup_power_max;
    if (e->state == PT_ESC_ST_STARTUP || (e->state == PT_ESC_ST_RUN && e->t_state_s < 0.15f)) {
        limit_rpm = beg;
    } else if (H < 2u) {
        uint32_t target = cfg.mcu_class == 1u ? 228u : 160u;
        limit_rpm = cp < target ? 200u : 255u;
    } else if (cfg.rpm_power_slope != 0u && H != 0u) {
        uint32_t quot = 255u / H;
        uint32_t prod = quot * (uint32_t)cfg.rpm_power_slope;
        if (prod > 255u) limit_rpm = 255u;
        else limit_rpm = (uint8_t)(prod < beg ? beg : prod);
    }
    uint8_t limit_temp = 255u;
    if (cfg.temperature_protection != 0u) {
        float adc = esc_temp_to_adc(&cfg, e->temp_c);
        float lim = (float)esc_temp_limit_adc(&cfg);
        if (adc >= lim + 12.0f) limit_temp = 50u;
        else if (adc >= lim + 8.0f) limit_temp = 100u;
        else if (adc >= lim + 4.0f) limit_temp = 150u;
        else if (adc >= lim) limit_temp = 200u;
    }

    switch (e->state) {
        case PT_ESC_ST_DISARMED:
            e->duty_target = 0.0f;
            if (e->armed) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
            }
            break;
        case PT_ESC_ST_IDLE:
            e->duty_target = 0.0f;
            if (!e->armed) {
                e->state = PT_ESC_ST_DISARMED;
                e->t_state_s = 0.0f;
            } else if (cmd_zero) {
                e->t_state_s = 0.0f;
            } else {
                /* t_state_s накапливается на верхнем уровне (глитч-фильтр 100 мс) */
                if (!(cfg.safety_arm_edt && !e->desc.edt_enable) &&
                    e->t_state_s >= ESC_GLITCH_S) {
                    if (bidir) e->reverse = (e->throttle_norm < 0.0f) ? 1u : 0u;
                    e->state = PT_ESC_ST_STARTUP;
                    e->t_state_s = 0.0f;
                    e->startup_attempts = 0u;
                } else if (cfg.safety_arm_edt && !e->desc.edt_enable &&
                           e->t_state_s >= ESC_GLITCH_S) {
                    e->t_state_s = 0.0f;
                }
            }
            break;
        case PT_ESC_ST_STARTUP: {
            if (!e->armed || cmd_zero) {
                e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
                e->t_state_s = 0.0f;
                e->duty_target = 0.0f;
                break;
            }
            if (e->t_state_s > ESC_STARTUP_STALL_S) {
                e->startup_attempts++;
                e->t_state_s = 0.0f;
                if (e->startup_attempts > 3u) {
                    e->state = PT_ESC_ST_DISARMED;
                    e->fault = PT_FAULT_STALL;
                    e->armed = 0u;
                    e->t_arm_zero_s = 0.0f;
                }
            } else if (f_e > 1.0f && e->t_state_s > 0.02f) {
                e->state = PT_ESC_ST_RUN;
                e->t_state_s = 0.0f;
            }
            break;
        }
        case PT_ESC_ST_RUN: {
            if (!e->armed) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                e->duty_target = 0.0f;
                break;
            }
            if (cmd_zero) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                e->duty_target = 0.0f;
                break;
            }
            if (bidir) {
                uint8_t want_rev = (e->throttle_norm < 0.0f) ? 1u : 0u;
                if (want_rev != e->reverse) {
                    e->state = PT_ESC_ST_BRAKE;
                    e->t_state_s = 0.0f;
                    e->duty_target = 0.0f;
                    break;
                }
            }
            break;
        }
        case PT_ESC_ST_BRAKE: {
            e->duty_target = 0.0f;
            if (!e->armed) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                break;
            }
            if (cmd_zero) {
                e->state = PT_ESC_ST_IDLE;
                e->t_state_s = 0.0f;
                break;
            }
            uint8_t want_rev = (e->throttle_norm < 0.0f) ? 1u : 0u;
            float erpm = mt_fabsf(e->erpm_meas);
            if (erpm <= ESC_MIN_ERPM_BIDIR_BRAKE) {
                if (bidir) e->reverse = want_rev;
                e->state = PT_ESC_ST_RUN;
                e->t_state_s = 0.0f;
            }
            break;
        }
        case PT_ESC_ST_DESYNC:
            e->duty_target = 0.0f;
            if (e->t_state_s >= ESC_DESYNC_TIME_S) {
                e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
                e->t_state_s = 0.0f;
                e->fault = PT_FAULT_NONE;
            }
            break;
        case PT_ESC_ST_FAULT:
            e->duty_target = 0.0f;
            if (e->t_state_s >= ESC_FAULT_RETRY_S) {
                e->fault = PT_FAULT_NONE;
                e->t_state_s = 0.0f;
                e->startup_attempts = 0u;
                e->state = e->armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
            }
            break;
        case PT_ESC_ST_SIGNAL_LOST:
        default:
            e->duty_target = 0.0f;
            break;
    }

    if (e->state == PT_ESC_ST_RUN || e->state == PT_ESC_ST_STARTUP) {
        float mag = mt_saturate(mt_fabsf(e->throttle_norm));
        uint32_t gas = (uint32_t)mt_roundf(mag * 2047.0f);
        if (gas > 2047u) gas = 2047u;
        uint32_t pwm_gas = gas >> 3;
        uint32_t lim = pwm_gas;
        if (limit_rpm < lim) lim = limit_rpm;
        if (limit_temp < lim) lim = limit_temp;
        float target = (float)lim / 255.0f;
        if (demag_cut_now) target = 0.0f;
        if (e->desc.max_erpm > 0.0f) {
            float ae = mt_fabsf(e->erpm_meas);
            if (ae > e->desc.max_erpm) {
                float cap = e->duty_applied * (e->desc.max_erpm / ae);
                if (cap < 0.0f) cap = 0.0f;
                if (target > cap) target = cap;
            }
        }
        e->duty_target = mt_saturate(target);
    } else {
        e->duty_target = 0.0f;
    }
    e->demag_cut = demag_cut_now ? 1u : 0u;

    int nbits = 10;
    if (cfg.pwm_khz >= 96u) nbits = 8;
    else if (cfg.pwm_khz >= 48u) nbits = 9;
    if (cfg.mcu_class == 1u && nbits > 8) nbits--;
    uint32_t maxcode = (1u << nbits) - 1u;
    float dd = mt_saturate(e->duty_target);
    float scaled = dd * (float)maxcode;
    uint32_t code = scaled > 0.0f ? (uint32_t)scaled : 0u;
    if (code > maxcode) code = maxcode;
    e->dither_acc = 0u;
    e->duty_applied = (float)code / (float)maxcode;

    memset(out, 0, sizeof(*out));
    out->duty = e->duty_applied;
    out->throttle_norm = e->throttle_norm;
    out->erpm = e->erpm_meas;
    out->period_us = (mt_fabsf(e->erpm_meas) > 1.0f)
                         ? (60000000.0f / mt_fabsf(e->erpm_meas))
                         : 0.0f;
    out->temp_c = e->temp_c;
    out->loss_w = e->loss_w;
    out->demag_metric = e->demag_metric;
    out->state = e->state;
    out->fault = e->fault;
    out->armed = e->armed;
    out->reverse = e->reverse;
    out->telemetry_field12 = e->telemetry_field12;
    out->telemetry_frame16 = e->telemetry_frame16;
    uint32_t flags = 0u;
    if (e->armed) flags |= PT_ESC_OUT_ARMED;
    if (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN)
        flags |= PT_ESC_OUT_RUNNING;
    if (e->state == PT_ESC_ST_BRAKE) flags |= PT_ESC_OUT_BRAKING;
    if (e->state == PT_ESC_ST_DESYNC) flags |= PT_ESC_OUT_DESYNC;
    if (e->state == PT_ESC_ST_SIGNAL_LOST) flags |= PT_ESC_OUT_SIGNAL_LOST;
    if (e->demag_cut) flags |= PT_ESC_OUT_DEMAG_CUT;
    out->flags = flags;
}

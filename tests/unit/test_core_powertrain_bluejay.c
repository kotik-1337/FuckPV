/* test_core_powertrain_bluejay.c — unit-тесты T-002-esc_simulation_bluejay:
 * настройки/дефолты, 4 независимых ESC и per-motor pole_pairs, DShot-команды
 * Bluejay v0.21, EDT, RPM Power Protection/high-RPM лимитер, демодуляция 0..255,
 * arming/таймаут/глитч/stall, температура, brake/3D, события писков, pt_hash
 * и детерминизм двойного прогона. */
#include "mt_api/core_powertrain.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"
#include "../../src/core/powertrain/pt_internal.h"
#include <stdio.h>
#include <string.h>

static int checks = 0;
static int fails = 0;

#define CHECK(cond, msg)                                                        \
    do {                                                                        \
        checks++;                                                               \
        if (!(cond)) {                                                          \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);              \
            fails++;                                                            \
        }                                                                       \
    } while (0)

#define CHECK_NEAR(a, b, eps, msg)                                              \
    do {                                                                        \
        checks++;                                                               \
        double _a = (double)(a), _b = (double)(b), _e = (double)(eps);          \
        double _d = _a - _b;                                                    \
        if (_d < 0) _d = -_d;                                                   \
        if (!(_d <= _e)) {                                                      \
            printf("FAIL: %s got=%g want=%g tol=%g (%s:%d)\n", msg, _a, _b, _e, \
                   __FILE__, __LINE__);                                         \
            fails++;                                                            \
        }                                                                       \
    } while (0)

static float f_abs(float x) { return x < 0.0f ? -x : x; }

/* ---------------- descriptor helpers ---------------- */
static void make_motor(pt_motor_desc* m) {
    memset(m, 0, sizeof(*m));
    m->kv = 1750.0f;
    m->r_phase_ohm = 0.075f;
    m->l_phase_h = 15.0e-6f;
    m->rotor_inertia_kgm2 = 2.2e-6f;
    m->kt = 60.0f / (6.283185307f * 1750.0f);
    m->viscous_nm_s = 0.0f;
    m->friction_nm = 0.001f;
    m->cogging_nm = 0.0f;
    m->pole_pairs = 7;
    m->k_hyst_w_per_hz = 1.5e-3f;
    m->k_eddy_w_per_hz2 = 5.0e-7f;
    m->k_arm = 4.0e-4f;
    m->c_winding_j_k = 4.5f;
    m->c_bell_j_k = 7.0f;
    m->r_winding_bell_k_w = 0.8f;
    m->r_bell_amb_k_w = 1.4f;
    m->r_bell_amb_static_k_w = 3.2f;
    m->temp_max_c = 130.0f;
    m->temp_init_c = 25.0f;
    m->magnet_derate_per_k = 0.0015f;
    m->copper_alpha_per_k = 0.00393f;
}

static void make_prop(pt_prop_desc* p) {
    memset(p, 0, sizeof(*p));
    p->diameter_m = 0.12954f;
    p->pitch_m = 0.11684f;
    p->blades = 3;
    p->mass_kg = 0.0041f;
    p->inertia_kgm2 = 1.07e-5f;
    p->gyro_inertia_kgm2 = 8.5e-6f;
    p->ct[0] = 0.182f;
    p->ct[1] = -0.1092f;
    p->ct[2] = -0.2002f;
    p->cp[0] = 0.123f;
    p->cp[1] = 0.0246f;
    p->cp[2] = -0.2460f;
    p->ct_reverse_scale = 0.65f;
    p->cp_reverse_scale = 0.75f;
    p->j_min = -0.6f;
    p->j_max = 1.0f;
    p->k_inplane = 0.35f;
    p->k_incidence = 0.08f;
    p->c_h = 0.10f;
}

static void make_esc(pt_esc_desc* e) {
    memset(e, 0, sizeof(*e));
    e->pwm_khz = 48;
    e->timing = 3;
    e->demag = 1;
    e->direction = 0;
    e->dither = 1;
    e->brake_on_stop = 0;
    e->bidirectional_telemetry = 1;
    e->edt_enable = 0;
    e->edt_div = 1;
    e->startup_duty_min = 0.08f;
    e->startup_duty_max = 0.22f;
    e->startup_ramp_s = 0.08f;
    e->rpm_power_slope = 9.0f;
    e->brake_strength = 0.5f;
    e->temp_prot_c = 0.0f;
    e->dshot_timeout_ms = 250.0f;
    e->arm_time_ms = 300.0f;
    e->idle_duty = 0.005f;
    e->rds_on_ohm = 0.005f;
    e->sw_loss_w_per_khz_a = 7.5e-5f;
    e->max_erpm = 250000.0f;
    e->thermal_c_j_per_k = 5.0f;
    e->thermal_r_k_per_w = 8.0f;
    e->thermal_r_static_k_per_w = 25.0f;
    e->temp_init_c = 25.0f;
    e->v_brownout_v = 3.0f;
}

static void make_desc(pt_desc* d, uint32_t motors) {
    memset(d, 0, sizeof(*d));
    d->format_version = PT_API_VERSION;
    d->motor_count = (uint8_t)motors;
    d->profile = 0;
    d->flags = PT_DESC_FLAG_NONE;
    pt_battery_desc_default(&d->battery, PT_CHEM_LIPO, 6, 1, 1.3f);
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        make_motor(&d->motor[i]);
        make_esc(&d->esc[i]);
        make_prop(&d->prop[i]);
        d->spin_dir[i] = (i & 1u) ? -1.0f : 1.0f;
        d->arm_pos_m[i][0] = 0.1f;
        d->arm_pos_m[i][1] = 0.1f;
        d->arm_pos_m[i][2] = 0.0f;
    }
    d->ambient_c = 25.0f;
    d->air_rho_kg_m3 = 1.225f;
    d->idle_current_a = 0.3f;
    d->dt_override_s = 0.0f;
}

static uint16_t frame_for(const pt_desc* d, uint16_t cmd, uint8_t telem) {
    return pt_dshot_encode(cmd, telem, d->esc[0].bidirectional_telemetry);
}

static void in_frames(pt_in* in, const pt_desc* d, uint16_t cmd, uint8_t telem,
                      uint8_t mask) {
    memset(in, 0, sizeof(*in));
    in->esc_enable = 1u;
    in->rho_kg_m3 = 1.225f;
    in->ambient_c = 25.0f;
    in->dshot_valid = mask;
    uint16_t f = frame_for(d, cmd, telem);
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) in->dshot[i] = f;
}

static void world_arm(pt_world* w, const pt_desc* d, pt_in* in, pt_out* out) {
    in_frames(in, d, 0u, 0u, 0x0Fu);
    int n = (int)(0.34f * (float)PT_STEP_HZ);
    for (int k = 0; k < n; k++) pt_step(w, in, out);
}

/* ---------------- direct ext helpers ---------------- */
static void ext_run_setup(pt_esc* e, pt_esc_ext* x, pt_esc_desc* ed,
                          uint8_t pole_pairs) {
    pt_esc_init(e, ed);
    pt_esc_ext_init(x, ed, pole_pairs, 0);
    x->tick = 0;
    x->evq_head = x->evq_tail = x->evq_count = 0;
    e->armed = 1u;
    e->state = PT_ESC_ST_RUN;
    e->throttle_cmd = 2047u;
    e->throttle_norm = 1.0f;
    e->v_bus_v = 16.0f;
    x->flag_startup_phase = 0u;
    x->flag_initial_run_phase = 0u;
    x->flag_motor_started = 1u;
    x->flag_motor_running = 1u;
    x->startup_stall_cnt = 0u;
    x->pwm_limit_beg = 5u;
    x->pwm_limit_by_rpm = 255u;
    x->pwm_limit = 255u;
    x->temp_setpoint = 255u;
    x->demag_metric_u8 = 120u;
    x->demag_metric_max_u8 = 120u;
    e->desc.max_erpm = 1.0e9f;
    e->desc.v_brownout_v = 0.0f;
    x->cfg.rpm_power_slope = 9u;
    x->cfg.startup_power_max = 5u;
    x->cfg.mcu_class = 0u;
    x->cfg.temperature_protection = 0u;
    x->cfg.demag_compensation = 2u;
    x->cfg.beacon_delay = 5u;
}

static void ext_run_step(pt_esc* e, pt_esc_ext* x, float omega, float dt,
                         pt_esc_out* o) {
    uint16_t fr = pt_dshot_encode(2047u, 0u, e->desc.bidirectional_telemetry);
    pt_esc_ext_dshot_rx(e, x, fr);
    e->v_bus_v = 16.0f;
    e->omega_rad_s = omega;
    e->erpm_meas = omega * (float)x->pole_pairs * 60.0f / 6.283185307f;
    pt_esc_ext_step(e, x, dt, o);
}

static float omega_for_cp(uint32_t cp, uint8_t pp) {
    float fe = 4.0e6f / (3.0f * (float)cp);
    return fe * 6.283185307f / (float)pp;
}

static float omega_for_H(uint32_t H, uint8_t pp) {
    return omega_for_cp(H * 256u + 128u, pp);
}

/* ---------------- 1. настройки/дефолты/маппинг ---------------- */
static void test_cfg_defaults(void) {
    pt_esc_cfg c;
    pt_esc_cfg_default(&c);
    CHECK(c.startup_power_min == 21u, "cfg default startup_power_min=21");
    CHECK(c.startup_power_max == 5u, "cfg default startup_power_max=5");
    CHECK(c.commutation_timing == 4u, "cfg default timing=4");
    CHECK(c.demag_compensation == 2u, "cfg default demag=2");
    CHECK(c.direction == 1u, "cfg default direction=1");
    CHECK(c.pwm_khz == 48u, "cfg default pwm=48");
    CHECK(c.rpm_power_slope == 9u, "cfg default slope=9");
    CHECK(c.braking_strength == 255u, "cfg default braking=255");
    CHECK(c.brake_on_stop == 0u, "cfg default brake_on_stop=0");
    CHECK(c.temperature_protection == 0u, "cfg default temp prot=0 (off)");
    CHECK(c.beep_strength == 40u, "cfg default beep=40");
    CHECK(c.beacon_strength == 80u, "cfg default beacon=80");
    CHECK(c.beacon_delay == 4u, "cfg default beacon_delay=4");
    CHECK(c.power_rating == 2u, "cfg default power_rating=2");
    CHECK(c.safety_arm_edt == 0u, "cfg default safety_arm=0");
    CHECK(c.led_control == 0u, "cfg default led=0");
    CHECK(c.startup_beep == 1u, "cfg default startup_beep=1");
    CHECK(c.startup_melody_len == 27u, "cfg default melody len=27");
    CHECK(c.startup_melody[0] == 2u && c.startup_melody[1] == 58u,
          "cfg default melody bytes");
    CHECK(c.startup_melody[127] == 0xFFu, "cfg default melody padded 0xFF");
    CHECK(pt_esc_cfg_valid(&c) == 1, "cfg default valid");

    c.startup_power_max = 81u;
    CHECK(pt_esc_cfg_valid(&c) == 0, "cfg invalid startup_max>80");
    pt_esc_cfg_default(&c);
    c.commutation_timing = 0u;
    CHECK(pt_esc_cfg_valid(&c) == 0, "cfg invalid timing=0");
    pt_esc_cfg_default(&c);
    c.pwm_khz = 50u;
    CHECK(pt_esc_cfg_valid(&c) == 0, "cfg invalid pwm=50");
    pt_esc_cfg_default(&c);
    c.rpm_power_slope = 14u;
    CHECK(pt_esc_cfg_valid(&c) == 0, "cfg invalid slope=14");
    pt_esc_cfg_default(&c);
    c.temperature_protection = 8u;
    CHECK(pt_esc_cfg_valid(&c) == 0, "cfg invalid temp=8");

    pt_desc d;
    make_desc(&d, 4);
    d.esc[0].pwm_khz = 24;
    d.esc[0].timing = 2;
    d.esc[0].demag = 1;
    d.esc[0].direction = 2;
    d.esc[0].rpm_power_slope = 9.0f;
    d.esc[0].brake_strength = 1.0f;
    d.esc[0].brake_on_stop = 1;
    d.esc[0].temp_prot_c = 120.0f;
    d.esc[0].startup_duty_min = 0.08f;
    d.esc[0].startup_duty_max = 0.22f;
    pt_esc_cfg m;
    pt_esc_cfg_from_desc(&m, &d.esc[0]);
    CHECK(m.pwm_khz == 24u, "map pwm");
    CHECK(m.commutation_timing == 3u, "map timing 2->3");
    CHECK(m.demag_compensation == 2u, "map demag 1->2");
    CHECK(m.direction == 3u, "map direction 2->3 (bidir)");
    CHECK(m.rpm_power_slope == 9u, "map slope 9");
    CHECK(m.braking_strength == 255u, "map brake_strength 1.0->255");
    CHECK(m.brake_on_stop == 1u, "map brake_on_stop");
    CHECK(m.temperature_protection == 5u, "map temp 120C -> 5");
    CHECK(m.startup_power_min == 20u, "map startup_min 0.08*255=20");
    CHECK(m.startup_power_max == 56u, "map startup_max 0.22*255=56");
    pt_esc_desc sd;
    memset(&sd, 0, sizeof(sd));
    pt_esc_cfg_sync_desc(&m, &sd);
    CHECK(sd.pwm_khz == 24u && sd.timing == 2u && sd.demag == 1u &&
              sd.direction == 2u && sd.brake_on_stop == 1u,
          "sync desc scalar fields");
    CHECK_NEAR(sd.temp_prot_c, 120.0f, 0.01, "sync desc temp_c 120");
    CHECK_NEAR(sd.brake_strength, 1.0f, 0.001, "sync desc brake_strength");
    printf("bluejay cfg defaults/mapping: ok\n");
}

/* ---------------- 2. независимость 4 ESC, pole_pairs ---------------- */
static void test_independence_polepairs(void) {
    pt_desc d;
    make_desc(&d, 4);
    d.motor[1].pole_pairs = 6;
    d.motor[3].pole_pairs = 6;
    pt_world* a = pt_create(&d, NULL);
    pt_world* b = pt_create(&d, NULL);
    CHECK(a && b, "indep create");
    if (!a || !b) { pt_destroy(a); pt_destroy(b); return; }
    CHECK(a->esc_ext[0].pole_pairs == 7 && a->esc_ext[1].pole_pairs == 6 &&
              a->esc_ext[2].pole_pairs == 7 && a->esc_ext[3].pole_pairs == 6,
          "per-motor pole_pairs 6/7 in esc_ext");

    pt_in in;
    pt_out oa, ob;
    world_arm(a, &d, &in, &oa);
    world_arm(b, &d, &in, &ob);
    pt_world_clear_esc_events(a);
    pt_world_clear_esc_events(b);
    pt_esc_cfg c;
    pt_esc_cfg_default(&c);
    c.direction = 2; /* reversed только для ESC #2 */
    CHECK(pt_world_apply_esc_cfg(a, 2, &c) == 0, "apply cfg ESC2");
    CHECK(pt_world_apply_esc_cfg(a, 4, &c) == -1, "apply cfg bad index");
    CHECK(pt_world_apply_esc_cfg(a, 0, NULL) == -1, "apply cfg NULL");
    pt_esc_cfg c0, c2;
    CHECK(pt_world_get_esc_cfg(a, 0, &c0) == 0 && c0.direction == 1u,
          "get cfg ESC0 unchanged");
    CHECK(pt_world_get_esc_cfg(a, 2, &c2) == 0 && c2.direction == 2u,
          "get cfg ESC2 changed");

    in_frames(&in, &d, 1500u, 0u, 0x0Fu);
    for (int k = 0; k < 2000; k++) {
        pt_step(a, &in, &oa);
        pt_step(b, &in, &ob);
    }
    static const uint32_t others[3] = { 0u, 1u, 3u };
    for (int k = 0; k < 3; k++) {
        uint32_t i = others[k];
        CHECK(oa.esc_state[i] == ob.esc_state[i], "indep ESC state #0/#1/#3");
        CHECK(f_abs(oa.duty[i] - ob.duty[i]) < 1.0e-6f, "indep ESC duty #0/#1/#3");
        CHECK(oa.esc_telem_frame[i] == ob.esc_telem_frame[i],
              "indep ESC telem #0/#1/#3");
    }
    CHECK(a->esc[2].reverse != b->esc[2].reverse, "ESC2 reverse differs");
    CHECK(pt_hash(a) != pt_hash(b), "hash differs after ESC2 cfg change");

    /* per-motor pole_pairs: erpm при равной omega (6/7) и отдельная телеметрия */
    for (uint32_t i = 0; i < 4; i++) a->motor[i].omega = 1000.0f;
    in_frames(&in, &d, 0u, 1u, 0x0Fu); /* telem_req=1 */
    pt_step(a, &in, &oa);
    float expected0 = 1000.0f * 7.0f * 60.0f / 6.283185307f;
    float expected1 = 1000.0f * 6.0f * 60.0f / 6.283185307f;
    CHECK_NEAR(oa.erpm[0], expected0, expected0 * 0.002f, "erpm motor0 pole_pairs=7");
    CHECK_NEAR(oa.erpm[1], expected1, expected1 * 0.002f, "erpm motor1 pole_pairs=6");
    CHECK_NEAR(oa.erpm[1] / oa.erpm[0], 6.0f / 7.0f, 0.002f, "erpm ratio 6/7");
    CHECK(oa.esc_telem_frame[0] != 0u && oa.esc_telem_frame[1] != 0u &&
              oa.esc_telem_frame[0] != oa.esc_telem_frame[1],
          "separate telemetry frames per pole_pairs");
    pt_destroy(a);
    pt_destroy(b);
    printf("bluejay independence/pole_pairs: ok\n");
}

/* ---------------- 3. события: startup/arm/signal_lost ---------------- */
static void test_events_startup_arm_signal(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "events create");
    if (!w) return;
    pt_esc_event ev;
    int cnt = 0, mel = 0;
    while (pt_world_poll_esc_event(w, &ev) == 1) {
        cnt++;
        if (ev.kind == PT_ESC_EV_STARTUP_MELODY && ev.esc_index < 4u) {
            mel++;
            CHECK(ev.strength == 40u, "melody strength 40");
            CHECK_NEAR(ev.freq_hz, 492.4f, 1.0f, "melody first note 492.4");
            CHECK_NEAR(ev.duration_ms, 1041.0f, 1.0f, "melody duration ~1041ms");
        }
    }
    CHECK(cnt == 4 && mel == 4, "startup melody: 4 events at reset");
    CHECK(pt_world_poll_esc_event(w, &ev) == 0, "event queue empty after drain");
    uint64_t h0 = pt_hash(w);
    pt_world_clear_esc_events(w);
    CHECK(pt_hash(w) == h0, "events are not part of pt_hash");

    pt_in in;
    pt_out out;
    world_arm(w, &d, &in, &out);
    int f1 = 0, f2 = 0;
    float f1f = 0.0f, f1d = 0.0f, f2f = 0.0f, f2d = 0.0f;
    uint8_t f1st = 0, f2st = 0;
    while (pt_world_poll_esc_event(w, &ev) == 1) {
        if (ev.kind == PT_ESC_EV_F1_SHORT) {
            f1++;
            f1f = ev.freq_hz;
            f1d = ev.duration_ms;
            f1st = ev.strength;
        } else if (ev.kind == PT_ESC_EV_F2_SHORT) {
            f2++;
            f2f = ev.freq_hz;
            f2d = ev.duration_ms;
            f2st = ev.strength;
        }
    }
    CHECK(f1 == 4 && f2 == 4, "f1_short/f2_short: 4+4 events");
    CHECK_NEAR(f1f, 492.4f, 1.0f, "f1_short freq 492.4");
    CHECK_NEAR(f1d, 60.9f, 0.8f, "f1_short dur 60.9ms");
    CHECK_NEAR(f2f, 661.5f, 1.0f, "f2_short freq 661.5");
    CHECK_NEAR(f2d, 66.3f, 1.0f, "f2_short dur 66.3ms");
    CHECK(f1st == 40u && f2st == 40u, "f1/f2 strength beep_strength=40");

    pt_world_clear_esc_events(w);
    in_frames(&in, &d, 0u, 0u, 0x0Fu);
    for (int k = 0; k < (int)(0.36f * (float)PT_STEP_HZ); k++) {
        in.dshot_valid = 0u;
        pt_step(w, &in, &out);
    }
    int sl = 0;
    while (pt_world_poll_esc_event(w, &ev) == 1) {
        if (ev.kind == PT_ESC_EV_SIGNAL_LOST) sl++;
    }
    CHECK(sl == 12, "signal_lost: 3 tones x 4 ESC");
    CHECK(w->esc[0].state == (uint8_t)PT_ESC_ST_SIGNAL_LOST,
          "signal_lost state");
    pt_destroy(w);
    printf("bluejay events startup/arm/signal_lost: ok\n");
}

/* ---------------- 4. DShot-команды ---------------- */
static void send_cmd(pt_world* w, const pt_desc* d, pt_in* in, pt_out* out,
                     uint16_t cmd, uint8_t telem, int times) {
    in_frames(in, d, cmd, telem, 0x0Fu);
    for (int k = 0; k < times; k++) pt_step(w, in, out);
}

static void test_commands(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "cmd create");
    if (!w) return;
    pt_in in;
    pt_out out;
    world_arm(w, &d, &in, &out);
    pt_world_clear_esc_events(w);

    /* beep 1..5 — один кадр, без 6 повторов, сразу событие */
    send_cmd(w, &d, &in, &out, 1u, 1u, 1);
    pt_esc_event ev;
    CHECK(pt_world_poll_esc_event(w, &ev) == 1, "beep1 immediate event");
    CHECK(ev.kind == PT_ESC_EV_BEEP && ev.tone_id == 1u && ev.strength == 80u &&
              ev.freq_hz > 480.0f && ev.freq_hz < 505.0f,
          "beep1 kind/tone/strength/freq");
    for (uint16_t cmd = 2u; cmd <= 5u; cmd++) {
        send_cmd(w, &d, &in, &out, cmd, 1u, 1);
        int got = 0;
        while (pt_world_poll_esc_event(w, &ev) == 1) {
            if (ev.kind == PT_ESC_EV_BEEP && ev.tone_id == cmd) got++;
        }
        CHECK(got >= 1, "beep cmd 2..5 immediate");
    }
    pt_world_clear_esc_events(w);

    /* 7/8 — направление: 5 кадров нет эффекта, 6-й исполняет */
    send_cmd(w, &d, &in, &out, 8u, 1u, 5);
    CHECK(w->esc_ext[0].flag_pgm_dir_rev == 0u, "cmd8 needs 6 repeats");
    send_cmd(w, &d, &in, &out, 8u, 1u, 1);
    CHECK(w->esc_ext[0].flag_pgm_dir_rev == 1u, "cmd8 executes on 6th");
    CHECK(w->esc[0].reverse == 1u, "cmd8 reverse applied");

    /* 10/9 — 3D вкл/выкл */
    send_cmd(w, &d, &in, &out, 10u, 1u, 6);
    CHECK(w->esc_ext[0].flag_pgm_bidir == 1u, "cmd10 enables 3D");
    send_cmd(w, &d, &in, &out, 9u, 1u, 6);
    CHECK(w->esc_ext[0].flag_pgm_bidir == 0u, "cmd9 disables 3D");
    send_cmd(w, &d, &in, &out, 10u, 1u, 6);

    /* 12 — save settings: cfg.direction из флагов + событие */
    pt_world_clear_esc_events(w);
    send_cmd(w, &d, &in, &out, 12u, 1u, 6);
    CHECK(w->esc_ext[0].cfg.direction == 4u, "cmd12 saves direction 4 (rev+3D)");
    CHECK(w->esc[0].desc.direction == 3u, "cmd12 sync desc direction");
    int save_ev = 0;
    while (pt_world_poll_esc_event(w, &ev) == 1) {
        if (ev.kind == PT_ESC_EV_SAVE_SETTINGS && ev.tone_id == 4u) save_ev++;
    }
    CHECK(save_ev == 4, "cmd12 save event for all 4 ESC");

    /* 20/21 — user programmed/reversed direction + turtle reverse */
    send_cmd(w, &d, &in, &out, 21u, 1u, 6);
    CHECK(w->esc_ext[0].flag_user_reverse == 1u &&
              w->esc_ext[0].flag_pgm_dir_rev == 0u,
          "cmd21 reversed user dir + user_reverse");
    send_cmd(w, &d, &in, &out, 20u, 1u, 6);
    CHECK(w->esc_ext[0].flag_user_reverse == 0u &&
              w->esc_ext[0].flag_pgm_dir_rev == 1u,
          "cmd20 programmed dir (bit0=1)");

    /* 6 не реализована, 32/33 отсутствуют */
    uint8_t dir0 = w->esc_ext[0].cfg.direction;
    uint8_t rev0 = w->esc[0].reverse;
    send_cmd(w, &d, &in, &out, 6u, 1u, 6);
    send_cmd(w, &d, &in, &out, 32u, 1u, 6);
    send_cmd(w, &d, &in, &out, 33u, 1u, 6);
    CHECK(w->esc_ext[0].cfg.direction == dir0 && w->esc[0].reverse == rev0,
          "cmd 6/32/33 ignored");
    pt_destroy(w);

    /* без telemetry-бита команды не распознаются (DShot.asm) */
    pt_world* w2 = pt_create(&d, NULL);
    if (w2) {
        pt_in in2;
        pt_out out2;
        world_arm(w2, &d, &in2, &out2);
        send_cmd(w2, &d, &in2, &out2, 8u, 0u, 6);
        CHECK(w2->esc_ext[0].flag_pgm_dir_rev == 0u,
              "cmd without telemetry bit ignored");
        pt_destroy(w2);
    }
    /* до арминга команды не исполняются */
    pt_world* w3 = pt_create(&d, NULL);
    if (w3) {
        pt_in in3;
        pt_out out3;
        memset(&in3, 0, sizeof(in3));
        in3.esc_enable = 1u;
        in3.rho_kg_m3 = 1.225f;
        send_cmd(w3, &d, &in3, &out3, 8u, 1u, 6);
        CHECK(w3->esc_ext[0].flag_pgm_dir_rev == 0u, "cmd before arm ignored");
        pt_destroy(w3);
    }
    printf("bluejay dshot commands: ok\n");
}

/* ---------------- 5. EDT runtime-флаг/ответ/планировщик ---------------- */
static void test_edt(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_esc_desc ed = d.esc[0];
    pt_esc e;
    pt_esc_ext x;
    pt_esc_init(&e, &ed);
    pt_esc_ext_init(&x, &ed, 7, 0);
    e.armed = 1u;
    e.state = PT_ESC_ST_IDLE;
    uint8_t bd = ed.bidirectional_telemetry;
    uint16_t f13 = pt_dshot_encode(13u, 1u, bd);
    for (int k = 0; k < 6; k++) pt_esc_ext_dshot_rx(&e, &x, f13);
    CHECK(x.flag_ext_tele == 1u && e.desc.edt_enable == 1u, "cmd13 enables EDT");
    CHECK(x.ext_tele_h == 0x0Eu && x.ext_tele_l == 0x00u,
          "cmd13 pending 0x0E00");
    pt_esc_out eo;
    uint16_t fzero_t = pt_dshot_encode(0u, 1u, bd);
    pt_esc_ext_dshot_rx(&e, &x, fzero_t);
    CHECK(e.telemetry_field12 == 0x0E00u, "EDT enable ack 0x0E00");
    uint16_t f14 = pt_dshot_encode(14u, 1u, bd);
    for (int k = 0; k < 6; k++) pt_esc_ext_dshot_rx(&e, &x, f14);
    CHECK(x.flag_ext_tele == 0u && x.ext_tele_h == 0x0Eu &&
              x.ext_tele_l == 0xFFu,
          "cmd14 disables EDT pending 0x0EFF");
    pt_esc_ext_dshot_rx(&e, &x, pt_dshot_encode(0u, 1u, bd));
    CHECK(e.telemetry_field12 == 0x0EFFu, "EDT disable ack 0x0EFF");

    /* включить снова и снять ack */
    for (int k = 0; k < 6; k++) pt_esc_ext_dshot_rx(&e, &x, f13);
    pt_esc_ext_dshot_rx(&e, &x, fzero_t);
    CHECK(e.telemetry_field12 == 0x0E00u, "ack after re-enable");
    x.ext_tele_pending_valid = 0u;
    x.ext_tele_h = 0u;

    /* 8-шаговый планировщик: 8 x 128 мс; кадры 0x0E/0x0C/0x08/0x0C/0x0A/0x0C/0x02/0x0C */
    uint16_t fields[8];
    e.temp_c = 25.0f;
    e.t_since_frame_s = 0.0f;
    e.state = PT_ESC_ST_IDLE;
    for (int s = 0; s < 8; s++) {
        for (int k = 0; k < 8; k++) {
            pt_esc_ext_dshot_rx(&e, &x, pt_dshot_encode(0u, 0u, bd));
            e.v_bus_v = 16.0f;
            e.omega_rad_s = 0.0f;
            e.erpm_meas = 0.0f;
            pt_esc_ext_step(&e, &x, 0.01605f, &eo);
        }
        pt_esc_ext_dshot_rx(&e, &x, fzero_t);
        fields[s] = e.telemetry_field12;
    }
    CHECK(fields[0] == 0x0E00u, "scheduler step1 status 0x0E");
    CHECK(fields[1] == 0x0C78u, "scheduler step2 demag metric 0x0C (120)");
    CHECK(fields[2] == 0x0888u, "scheduler step3 debug1 0x08");
    CHECK(fields[3] == 0x0C78u, "scheduler step4 demag metric");
    CHECK(fields[4] == 0x0AAAu, "scheduler step5 debug2 0x0A");
    CHECK(fields[5] == 0x0C78u, "scheduler step6 demag metric");
    CHECK(fields[6] == 0x0219u, "scheduler step7 temperature 25C");
    CHECK(fields[7] == 0x0C78u, "scheduler step8 demag metric");
    for (int s = 0; s < 8; s++) {
        uint8_t type = (uint8_t)((fields[s] >> 8) & 0x0Fu);
        CHECK(type != 0x04u && type != 0x06u, "no voltage/current EDT frames");
    }

    /* привязка телеметрии к DShot-запросу: без telem_req поле не меняется */
    uint16_t before = e.telemetry_field12;
    pt_esc_ext_step(&e, &x, 0.01605f, &eo);
    pt_esc_ext_dshot_rx(&e, &x, pt_dshot_encode(0u, 0u, bd));
    CHECK(e.telemetry_field12 == before, "telemetry not updated without request");
    pt_esc_ext_dshot_rx(&e, &x, pt_dshot_encode(0u, 1u, bd));
    CHECK(e.telemetry_field12 != before || x.ext_tele_pending_valid == 0u,
          "telemetry response on telem_req");
    printf("bluejay EDT: ok\n");
}

/* ---------------- 6. RPM Power Protection / high-RPM limiter ---------------- */
static void test_rpm_protection(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_esc e;
    pt_esc_ext x;
    pt_esc_out o;
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.pwm_limit_beg = 5u;

    /* low rpm formula: (255/H)*slope, clamp>255->255, min B */
    e.demag_metric = 0.0f;
    ext_run_step(&e, &x, omega_for_H(100u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 18u, "rpm low H=100 slope=9 -> 18");
    CHECK_NEAR(o.duty, 18.0f / 255.0f, 0.002f, "duty limited by rpm low H=100");
    ext_run_step(&e, &x, omega_for_H(10u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 225u, "rpm low H=10 slope=9 -> 225");
    ext_run_step(&e, &x, omega_for_H(30u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 72u, "rpm low H=30 slope=9 -> 72");
    ext_run_step(&e, &x, omega_for_H(8u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 255u, "rpm low prod>255 -> 255");
    x.pwm_limit_by_rpm = 1u;
    x.cfg.rpm_power_slope = 4u;
    ext_run_step(&e, &x, omega_for_H(255u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 5u, "rpm low clamp to min Pwm_Limit_Beg");
    x.cfg.rpm_power_slope = 0u;
    ext_run_step(&e, &x, omega_for_H(100u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 255u, "rpm slope=0 -> full 255");
    x.cfg.rpm_power_slope = 9u;
    x.flag_startup_phase = 1u;
    x.pwm_limit_by_rpm = 0u;
    ext_run_step(&e, &x, omega_for_H(100u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 5u, "startup phase limit = Pwm_Limit_Beg");
    x.flag_startup_phase = 0u;

    /* high-rpm limiter: H<2; target 160 (BB2/BB51) or 228 (BB1); +-1 */
    x.cfg.mcu_class = 0u;
    x.pwm_limit_by_rpm = 100u;
    ext_run_step(&e, &x, omega_for_cp(100u, 7u), PT_DT_S, &o);
    CHECK(x.flag_high_rpm == 1u && x.pwm_limit_by_rpm == 99u,
          "high-rpm cp<160 decrements");
    ext_run_step(&e, &x, omega_for_cp(159u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 98u, "high-rpm cp=159 <160 decrement");
    ext_run_step(&e, &x, omega_for_cp(160u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 99u, "high-rpm cp=160 >=160 increments");
    ext_run_step(&e, &x, omega_for_cp(200u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 100u, "high-rpm cp=200 increments");
    x.cfg.mcu_class = 1u; /* BB1 target 228 */
    ext_run_step(&e, &x, omega_for_cp(200u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 99u, "BB1 cp=200 <228 decrements");
    ext_run_step(&e, &x, omega_for_cp(228u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 100u, "BB1 cp=228 >=228 increments");
    x.cfg.mcu_class = 0u;
    x.pwm_limit_by_rpm = 255u;
    ext_run_step(&e, &x, omega_for_cp(200u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 255u, "high-rpm inc clamp 255");
    x.pwm_limit_by_rpm = 1u;
    ext_run_step(&e, &x, omega_for_cp(100u, 7u), PT_DT_S, &o);
    CHECK(x.pwm_limit_by_rpm == 1u, "high-rpm dec floor 1");
    printf("bluejay RPM protection/high-RPM limiter: ok\n");
}

/* ---------------- 7. демодуляция (firmware-метрика 0..255) ---------------- */
static float omega_one_comm_per_tick(uint8_t pp) {
    float dt = (float)PT_DT_S;
    return 6.283185307f / (6.0f * dt * (float)pp);
}

static void test_demag(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_esc e;
    pt_esc_ext x;
    pt_esc_out o;
    float om = omega_one_comm_per_tick(7u);

    /* High (130): 120 -> 137 -> 151 -> 164; срез уже на 137 >= 130 */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.cfg.demag_compensation = 3u;
    e.demag_metric = 0.9f;
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 137u, "demag leaky 120->137");
    CHECK(x.flag_demag_notify == 1u && x.flag_desync_notify == 1u,
          "demag notify + desync at 137 >= High 130");
    CHECK(e.demag_cut == 1u && (o.flags & PT_ESC_OUT_DEMAG_CUT) != 0u,
          "demag cut at 137 >= High 130");
    CHECK(o.duty == 0.0f, "demag cut zeroes duty");
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 151u, "demag leaky 137->151");
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 164u, "demag leaky 151->164");

    /* decay к полу 120 и снятие среза */
    e.demag_metric = 0.0f;
    for (int k = 0; k < 3; k++) ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 120u, "demag metric floor 120");
    CHECK(e.demag_cut == 0u, "demag cut cleared after demag ends");

    /* Low (160): порог 160; 137 -> 151 -> 164 (срез на 3-й коммутации) */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.cfg.demag_compensation = 2u;
    e.demag_metric = 0.9f;
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 137u && e.demag_cut == 0u,
          "Low 160: no cut at 137");
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 151u && e.demag_cut == 0u,
          "Low 160: no cut at 151");
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 164u && e.demag_cut == 1u,
          "Low 160: cut at 164");

    /* Off (255): насыщение <255, среза нет */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.cfg.demag_compensation = 1u;
    e.demag_metric = 0.9f;
    int cut_any = 0;
    for (int k = 0; k < 30; k++) {
        ext_run_step(&e, &x, om, PT_DT_S, &o);
        if (e.demag_cut || (o.flags & PT_ESC_OUT_DEMAG_CUT)) cut_any = 1;
    }
    CHECK(x.demag_metric_u8 >= 240u && x.demag_metric_u8 < 255u,
          "Off metric saturates <255");
    CHECK(!cut_any, "Off 255 never cuts power");
    CHECK(x.demag_metric_max_u8 <= 249u, "demag metric max <255");

    /* в стартовой/начальной фазе demag не учитывается */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.cfg.demag_compensation = 3u;
    x.flag_initial_run_phase = 1u;
    x.initial_rot_acc = 0.0f;
    x.initial_rot_req = 12u;
    e.demag_metric = 0.9f;
    for (int k = 0; k < 10; k++) ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK(x.demag_metric_u8 == 120u && e.demag_cut == 0u,
          "demag ignored during initial run phase");
    printf("bluejay demag: ok\n");
}

/* ---------------- 8. arming/глитч/таймаут/stall ---------------- */
static void test_arming_timeout_glitch_stall(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_in in;
    pt_out out;

    /* armed только после ~0.321с валидных нулевых кадров (10 тиков T2) */
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "arm create");
    if (!w) return;
    in_frames(&in, &d, 0u, 0u, 0x0Fu);
    for (int k = 0; k < (int)(0.30f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(w->esc[0].armed == 0u, "not armed before 0.321s");
    for (int k = 0; k < (int)(0.04f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(w->esc[0].armed == 1u, "armed after 0.34s zero frames");
    pt_world_clear_esc_events(w);

    /* глитч-фильтр 100 мс */
    in_frames(&in, &d, 1500u, 0u, 0x0Fu);
    for (int k = 0; k < (int)(0.05f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(w->esc[0].state == (uint8_t)PT_ESC_ST_IDLE && out.duty[0] == 0.0f,
          "glitch 50ms: still IDLE, duty 0");
    in_frames(&in, &d, 0u, 0u, 0x0Fu);
    for (int k = 0; k < 10; k++) pt_step(w, &in, &out);
    in_frames(&in, &d, 1500u, 0u, 0x0Fu);
    for (int k = 0; k < (int)(0.09f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(w->esc[0].state == (uint8_t)PT_ESC_ST_IDLE,
          "glitch 90ms after reset: still IDLE");
    for (int k = 0; k < (int)(0.04f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(w->esc[0].state == (uint8_t)PT_ESC_ST_STARTUP ||
              w->esc[0].state == (uint8_t)PT_ESC_ST_RUN,
          "gas >100ms starts motor");
    CHECK(out.duty[0] > 0.0f, "motor duty > 0 after start");
    pt_destroy(w);

    /* safety_arm_edt: газ без EDT не стартует, beep safety_no_arm */
    pt_world* ws = pt_create(&d, NULL);
    if (ws) {
        world_arm(ws, &d, &in, &out);
        pt_esc_cfg c;
        pt_esc_cfg_default(&c);
        c.safety_arm_edt = 1u;
        CHECK(pt_world_apply_esc_cfg(ws, -1, &c) == 0, "apply safety cfg all");
        pt_world_clear_esc_events(ws);
        in_frames(&in, &d, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.15f * (float)PT_STEP_HZ); k++)
            pt_step(ws, &in, &out);
        CHECK(ws->esc[0].state == (uint8_t)PT_ESC_ST_IDLE,
              "safety arm: no start without EDT");
        pt_esc_event ev;
        int saf = 0;
        while (pt_world_poll_esc_event(ws, &ev) == 1) {
            if (ev.kind == PT_ESC_EV_F1_SHORT || ev.kind == PT_ESC_EV_F2_SHORT) saf++;
        }
        CHECK(saf == 8, "safety arm beeps f2_short+f1_short x4 ESC");
        /* включаем EDT командой 13 (6x) и стартуем */
        pt_world_clear_esc_events(ws);
        send_cmd(ws, &d, &in, &out, 13u, 1u, 6);
        in_frames(&in, &d, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.15f * (float)PT_STEP_HZ); k++)
            pt_step(ws, &in, &out);
        CHECK(ws->esc[0].state == (uint8_t)PT_ESC_ST_STARTUP ||
                  ws->esc[0].state == (uint8_t)PT_ESC_ST_RUN,
              "safety arm: starts after EDT enable");
        pt_destroy(ws);
    }

    /* таймаут run ~0.16с, idle ~0.32с, signal_lost + переарм */
    pt_world* wt = pt_create(&d, NULL);
    if (wt) {
        world_arm(wt, &d, &in, &out);
        in_frames(&in, &d, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.30f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].state == (uint8_t)PT_ESC_ST_RUN, "timeout: motor RUN");
        pt_world_clear_esc_events(wt);
        in_frames(&in, &d, 1500u, 0u, 0x0Fu);
        in.dshot_valid = 0u;
        for (int k = 0; k < (int)(0.11f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].state == (uint8_t)PT_ESC_ST_RUN,
              "run timeout not fired at 0.11s");
        for (int k = 0; k < (int)(0.07f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].state == (uint8_t)PT_ESC_ST_IDLE && wt->esc[0].armed == 1u,
              "run timeout ~0.16s: motor stops, armed kept");
        CHECK(out.duty[0] == 0.0f, "run timeout: duty 0");
        for (int k = 0; k < (int)(0.20f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].state == (uint8_t)PT_ESC_ST_SIGNAL_LOST &&
                  wt->esc[0].armed == 0u,
              "idle timeout ~0.32s: SIGNAL_LOST, disarmed");
        pt_esc_event ev;
        int sl = 0;
        while (pt_world_poll_esc_event(wt, &ev) == 1)
            if (ev.kind == PT_ESC_EV_SIGNAL_LOST) sl++;
        CHECK(sl == 12, "run->idle->signal_lost event x4 ESC");
        /* переарм: нужно 0.34с нулевых кадров */
        in_frames(&in, &d, 0u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.30f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].armed == 0u, "rearm needs ~0.321s");
        for (int k = 0; k < (int)(0.04f * (float)PT_STEP_HZ); k++) pt_step(wt, &in, &out);
        CHECK(wt->esc[0].armed == 1u && wt->esc[0].state != (uint8_t)PT_ESC_ST_SIGNAL_LOST,
              "rearmed after zero frames");
        pt_destroy(wt);
    }

    /* stall: 3 попытки (startup_power_max=0), beep_motor_stalled, re-arm */
    pt_world* wst = pt_create(&d, NULL);
    if (wst) {
        world_arm(wst, &d, &in, &out);
        pt_esc_cfg c;
        pt_esc_cfg_default(&c);
        c.startup_power_max = 0u;
        CHECK(pt_world_apply_esc_cfg(wst, -1, &c) == 0, "apply startup_max=0");
        pt_world_clear_esc_events(wst);
        in_frames(&in, &d, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(1.20f * (float)PT_STEP_HZ); k++)
            pt_step(wst, &in, &out);
        CHECK(wst->esc[0].state == (uint8_t)PT_ESC_ST_DISARMED &&
                  wst->esc[0].fault == (uint8_t)PT_FAULT_STALL &&
                  wst->esc[0].armed == 0u,
              "stall after 3 attempts -> DISARMED/STALL");
        pt_esc_event ev;
        int st = 0;
        while (pt_world_poll_esc_event(wst, &ev) == 1)
            if (ev.kind == PT_ESC_EV_MOTOR_STALLED) st++;
        CHECK(st == 12, "motor_stalled beep sequence x4 ESC");
        in_frames(&in, &d, 0u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.34f * (float)PT_STEP_HZ); k++)
            pt_step(wst, &in, &out);
        CHECK(wst->esc[0].armed == 1u && wst->esc[0].fault == (uint8_t)PT_FAULT_NONE,
              "stall: re-arm after zero frames");
        pt_destroy(wst);
    }
    printf("bluejay arming/timeout/glitch/stall: ok\n");
}

/* ---------------- 8b. beacon ---------------- */
static void test_beacon_event(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_esc e;
    pt_esc_ext x;
    pt_esc_out o;
    ext_run_setup(&e, &x, &d.esc[0], 7);
    e.armed = 1u;
    e.state = PT_ESC_ST_IDLE;
    e.throttle_cmd = 0u;
    e.throttle_norm = 0.0f;
    x.cfg.beacon_delay = 1u; /* 1 мин = 20 x 94 x 32.1 мс */
    x.beacon_tick_acc_s = 0.0f;
    x.beacon_timer_x = 0u;
    x.beacon_delay_cnt = 0u;
    for (int k = 0; k < 2000; k++) {
        e.t_since_frame_s = 0.0f;
        e.v_bus_v = 16.0f;
        e.omega_rad_s = 0.0f;
        e.erpm_meas = 0.0f;
        pt_esc_ext_step(&e, &x, 0.0321f, &o);
    }
    pt_esc_event ev;
    int bc = 0;
    while (pt_esc_ext_poll_event(&x, &ev) == 1) {
        if (ev.kind == PT_ESC_EV_BEACON && ev.tone_id == 4u &&
            ev.strength == 80u && ev.freq_hz > 980.0f && ev.freq_hz < 986.0f)
            bc++;
    }
    CHECK(bc >= 1, "beacon event f4 983Hz strength 80");

    /* beacon_delay=5 (infinite) — событий нет */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    e.armed = 1u;
    e.state = PT_ESC_ST_IDLE;
    e.throttle_cmd = 0u;
    x.cfg.beacon_delay = 5u;
    for (int k = 0; k < 3000; k++) {
        e.t_since_frame_s = 0.0f;
        e.v_bus_v = 16.0f;
        pt_esc_ext_step(&e, &x, 0.0321f, &o);
    }
    bc = 0;
    while (pt_esc_ext_poll_event(&x, &ev) == 1) {
        if (ev.kind == PT_ESC_EV_BEACON) bc++;
    }
    CHECK(bc == 0, "beacon_delay=5 infinite: no beacon events");
    printf("bluejay beacon event: ok\n");
}

/* ---------------- 9. температура ---------------- */
static void sched_even_step(pt_esc* e, pt_esc_ext* x, float temp_c, pt_esc_out* o) {
    x->sched_counter = 15u; /* следующий тик -> 16 (step 2, чётный) */
    x->sched_tick_acc_s = 0.0f;
    e->temp_c = temp_c;
    e->t_since_frame_s = 0.0f;
    pt_esc_ext_step(e, x, 0.01605f, o);
}

static void sched_odd_step(pt_esc* e, pt_esc_ext* x, float temp_c, pt_esc_out* o) {
    x->sched_counter = 23u; /* следующий тик -> 24 (step 3, нечётный) */
    x->sched_tick_acc_s = 0.0f;
    e->temp_c = temp_c;
    e->t_since_frame_s = 0.0f;
    pt_esc_ext_step(e, x, 0.01605f, o);
}

static void test_temperature(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_esc e;
    pt_esc_ext x;
    pt_esc_out o;
    pt_esc_init(&e, &d.esc[0]);
    pt_esc_ext_init(&x, &d.esc[0], 7, 0);
    e.state = PT_ESC_ST_DISARMED;
    x.cfg.temperature_protection = 2u; /* n=2: 80+10=90°C; 2S+ limit_adc=58 */
    x.cfg.power_rating = 2u;
    CHECK(pt_esc_temp_adc(&x.cfg, 80.0f) == 49.0f, "temp ADC 2S+ at 80C = 49");
    x.cfg.power_rating = 1u;
    CHECK(pt_esc_temp_adc(&x.cfg, 80.0f) == 92.0f, "temp ADC 1S at 80C = 92");
    x.cfg.power_rating = 2u;

    sched_even_step(&e, &x, 80.0f, &o);
    CHECK(x.temp_setpoint == 255u, "temp 80C below limit -> setpoint 255");
    sched_even_step(&e, &x, 92.0f, &o);
    CHECK(x.temp_setpoint == 200u, "temp 92C -> setpoint 200");
    sched_even_step(&e, &x, 96.0f, &o);
    CHECK(x.temp_setpoint == 150u, "temp 96C -> setpoint 150");
    sched_even_step(&e, &x, 101.0f, &o);
    CHECK(x.temp_setpoint == 100u, "temp 101C -> setpoint 100");
    sched_even_step(&e, &x, 110.0f, &o);
    CHECK(x.temp_setpoint == 50u, "temp 110C -> setpoint 50");

    /* slew +-1 на каждом нечётном шаге */
    x.pwm_limit = 255u;
    sched_odd_step(&e, &x, 110.0f, &o);
    CHECK(x.pwm_limit == 254u, "temp slew -1 (255->254)");
    sched_odd_step(&e, &x, 110.0f, &o);
    CHECK(x.pwm_limit == 253u, "temp slew -1 (254->253)");
    x.pwm_limit = 50u;
    sched_odd_step(&e, &x, 110.0f, &o);
    CHECK(x.pwm_limit == 50u, "temp slew holds at setpoint");
    sched_odd_step(&e, &x, 80.0f, &o); /* setpoint ещё 50, но temp низкая */
    x.temp_setpoint = 255u;
    sched_odd_step(&e, &x, 80.0f, &o);
    CHECK(x.pwm_limit == 51u, "temp slew +1 toward 255");

    /* power_rating=1 даёт те же °C-пороги (своя ADC-база 92) */
    x.cfg.power_rating = 1u;
    x.pwm_limit = 255u;
    sched_even_step(&e, &x, 92.0f, &o);
    CHECK(x.temp_setpoint == 200u, "1S temp 92C -> setpoint 200");
    sched_even_step(&e, &x, 110.0f, &o);
    CHECK(x.temp_setpoint == 50u, "1S temp 110C -> setpoint 50");
    CHECK(pt_esc_temp_adc(&x.cfg, 140.0f) == 146.0f, "temp ADC 1S at 140C = 146");
    x.cfg.power_rating = 2u;
    CHECK(pt_esc_temp_adc(&x.cfg, 140.0f) == 103.0f, "temp ADC 2S+ at 140C = 103");

    /* дефолт off: защита не меняет setpoint/pwm_limit */
    pt_esc e2;
    pt_esc_ext x2;
    pt_esc_init(&e2, &d.esc[0]);
    pt_esc_ext_init(&x2, &d.esc[0], 7, 0);
    e2.state = PT_ESC_ST_DISARMED;
    CHECK(x2.cfg.temperature_protection == 0u, "temp protection default off");
    for (int k = 0; k < 100; k++) {
        e2.temp_c = 200.0f;
        e2.t_since_frame_s = 0.0f;
        pt_esc_ext_step(&e2, &x2, 0.01605f, &o);
    }
    CHECK(x2.temp_setpoint == 255u && x2.pwm_limit == 255u,
          "temp protection off: setpoint/pwm_limit stay 255");

    /* температурный лимит ограничивает скважность */
    ext_run_setup(&e, &x, &d.esc[0], 7);
    x.cfg.temperature_protection = 2u;
    x.pwm_limit = 100u;
    e.temp_c = 80.0f;
    e.demag_metric = 0.0f;
    float om = omega_for_H(5u, 7u);
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK_NEAR(o.duty, 100.0f / 255.0f, 0.004f, "thermal limit 100/255");
    x.pwm_limit = 150u;
    ext_run_step(&e, &x, om, PT_DT_S, &o);
    CHECK_NEAR(o.duty, 150.0f / 255.0f, 0.004f, "thermal limit 150/255");
    printf("bluejay temperature: ok\n");
}

/* ---------------- 10. brake/3D ---------------- */
static void test_brake_3d(void) {
    pt_desc da, db;
    make_desc(&da, 4);
    make_desc(&db, 4);
    da.esc[0].brake_on_stop = 0;
    db.esc[0].brake_on_stop = 1;
    pt_world* wa = pt_create(&da, NULL);
    pt_world* wb = pt_create(&db, NULL);
    CHECK(wa && wb, "brake create");
    if (wa && wb) {
        pt_in in;
        pt_out oa, ob;
        world_arm(wa, &da, &in, &oa);
        world_arm(wb, &db, &in, &ob);
        in_frames(&in, &da, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.50f * (float)PT_STEP_HZ); k++) {
            pt_step(wa, &in, &oa);
            pt_step(wb, &in, &ob);
        }
        CHECK(oa.rpm[0] > 5000.0f && ob.rpm[0] > 5000.0f, "brake test spin-up");
        /* газ 0: brake_on_stop=0 сразу IDLE/coast; =1 ждёт ~100мс в RUN */
        in_frames(&in, &da, 0u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.05f * (float)PT_STEP_HZ); k++) {
            pt_step(wa, &in, &oa);
            pt_step(wb, &in, &ob);
        }
        CHECK(wa->esc[0].state == (uint8_t)PT_ESC_ST_IDLE &&
                  wa->esc_ext[0].brake_active == 0u,
              "brake_on_stop=0: IDLE coast immediately");
        CHECK(wb->esc[0].state == (uint8_t)PT_ESC_ST_RUN,
              "brake_on_stop=1: waits ~100ms before exit");
        for (int k = 0; k < (int)(0.08f * (float)PT_STEP_HZ); k++) {
            pt_step(wa, &in, &oa);
            pt_step(wb, &in, &ob);
        }
        CHECK(wb->esc[0].state == (uint8_t)PT_ESC_ST_IDLE &&
                  wb->esc_ext[0].brake_active == 1u,
              "brake_on_stop=1: exit IDLE + brake_active");
        float rpm_a = f_abs(oa.rpm[0]), rpm_b = f_abs(ob.rpm[0]);
        CHECK(rpm_b < rpm_a, "brake_on_stop=1 decelerates faster than coast");
        pt_destroy(wa);
        pt_destroy(wb);
    }

    /* 3D: реверс через BRAKE до ~5000 eRPM, затем RUN в обратную сторону */
    pt_desc d3;
    make_desc(&d3, 4);
    for (uint32_t i = 0; i < 4; i++) d3.esc[i].direction = PT_DIR_BIDIR;
    pt_world* w3 = pt_create(&d3, NULL);
    CHECK(w3 != NULL, "3D create");
    if (w3) {
        pt_in in;
        pt_out o;
        world_arm(w3, &d3, &in, &o);
        in_frames(&in, &d3, 1500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(0.50f * (float)PT_STEP_HZ); k++) pt_step(w3, &in, &o);
        CHECK(w3->esc[0].state == (uint8_t)PT_ESC_ST_RUN && o.rpm[0] > 5000.0f,
              "3D forward run");
        CHECK(w3->esc[0].reverse == 0u, "3D forward reverse=0");
        int saw_brake = 0;
        /* reverse range: 48..1047; берём 500 */
        in_frames(&in, &d3, 500u, 0u, 0x0Fu);
        for (int k = 0; k < (int)(1.20f * (float)PT_STEP_HZ); k++) {
            pt_step(w3, &in, &o);
            if (w3->esc[0].state == (uint8_t)PT_ESC_ST_BRAKE) saw_brake = 1;
        }
        CHECK(saw_brake, "3D reverse: BRAKE state entered");
        CHECK(w3->esc[0].state == (uint8_t)PT_ESC_ST_RUN &&
                  w3->esc[0].reverse == 1u,
              "3D reverse: RUN reversed after brake");
        CHECK(o.rpm[0] < 0.0f, "3D reverse: negative rpm");
        pt_destroy(w3);
    }
    printf("bluejay brake/3D: ok\n");
}

/* ---------------- 11. hash sensitivity / events ---------------- */
static void test_hash_sensitivity(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "hash create");
    if (!w) return;
    uint64_t h0 = pt_hash(w);

    pt_esc_ext* x = &w->esc_ext[0];
    uint8_t b8 = x->cfg.startup_power_min;
    x->cfg.startup_power_min = (uint8_t)(b8 ^ 1u);
    CHECK(pt_hash(w) != h0, "hash sensitive to cfg.startup_power_min");
    x->cfg.startup_power_min = b8;
    b8 = x->cfg.direction;
    x->cfg.direction = 2u;
    CHECK(pt_hash(w) != h0, "hash sensitive to cfg.direction");
    x->cfg.direction = b8;
    b8 = x->flag_pgm_bidir;
    x->flag_pgm_bidir ^= 1u;
    CHECK(pt_hash(w) != h0, "hash sensitive to flag_pgm_bidir");
    x->flag_pgm_bidir = b8;
    b8 = x->demag_metric_u8;
    x->demag_metric_u8 = 130u;
    CHECK(pt_hash(w) != h0, "hash sensitive to demag_metric_u8");
    x->demag_metric_u8 = b8;
    b8 = x->pwm_limit;
    x->pwm_limit = 200u;
    CHECK(pt_hash(w) != h0, "hash sensitive to pwm_limit");
    x->pwm_limit = b8;
    uint32_t u = x->sched_counter;
    x->sched_counter = 7u;
    CHECK(pt_hash(w) != h0, "hash sensitive to sched_counter");
    x->sched_counter = u;
    b8 = x->ext_tele_h;
    x->ext_tele_h = 0x0Eu;
    CHECK(pt_hash(w) != h0, "hash sensitive to ext_tele_h");
    x->ext_tele_h = b8;
    b8 = x->brake_active;
    x->brake_active = 1u;
    CHECK(pt_hash(w) != h0, "hash sensitive to brake_active");
    x->brake_active = b8;
    b8 = x->pole_pairs;
    x->pole_pairs = 6u;
    CHECK(pt_hash(w) != h0, "hash sensitive to pole_pairs");
    x->pole_pairs = b8;
    b8 = x->flag_ext_tele;
    x->flag_ext_tele ^= 1u;
    CHECK(pt_hash(w) != h0, "hash sensitive to flag_ext_tele");
    x->flag_ext_tele = b8;
    CHECK(pt_hash(w) == h0, "hash restored after undo");

    pt_esc_event ev;
    while (pt_world_poll_esc_event(w, &ev) == 1) {}
    CHECK(pt_hash(w) == h0, "event polling does not change hash");
    pt_world_clear_esc_events(w);
    CHECK(pt_hash(w) == h0, "event clear does not change hash");
    pt_destroy(w);
    printf("bluejay hash sensitivity: ok\n");
}

/* ---------------- 12. двойной прогон байт-в-байт ---------------- */
static void test_double_run(void) {
    pt_desc d;
    make_desc(&d, 4);
    pt_world* a = pt_create(&d, NULL);
    pt_world* b = pt_create(&d, NULL);
    CHECK(a && b, "double run create");
    if (!a || !b) { pt_destroy(a); pt_destroy(b); return; }
    pt_in in;
    pt_out oa, ob;
    int out_diff = 0, ev_diff = 0, states_diff = 0;
    for (int k = 0; k < 12000; k++) {
        uint16_t cmd = 0u;
        uint8_t telem = 0u;
        if (k < 2800) {
            cmd = 0u;
        } else if (k < 6000) {
            cmd = (uint16_t)(1200 + ((k / 400) % 3) * 300);
            telem = (uint8_t)((k % 80) == 0 ? 1u : 0u);
        } else if (k < 9000) {
            cmd = (k % 500 < 20) ? 0u : 1500u;
        } else {
            cmd = 2047u;
        }
        in_frames(&in, &d, cmd, telem, 0x0Fu);
        pt_step(a, &in, &oa);
        pt_step(b, &in, &ob);
        if (memcmp(&oa, &ob, sizeof(oa)) != 0) out_diff = 1;
        if ((k % 700) == 0) {
            pt_esc_event ea, eb;
            int ra, rb;
            do {
                ra = pt_world_poll_esc_event(a, &ea);
                rb = pt_world_poll_esc_event(b, &eb);
                if (ra != rb) ev_diff = 1;
                else if (ra == 1 && memcmp(&ea, &eb, sizeof(ea)) != 0) ev_diff = 1;
            } while (ra == 1 || rb == 1);
        }
    }
    CHECK(!out_diff, "double run outputs identical");
    CHECK(!ev_diff, "double run events identical");
    CHECK(pt_hash(a) == pt_hash(b), "double run pt_hash identical");
    (void)states_diff;
    pt_destroy(a);
    pt_destroy(b);
    printf("bluejay double run determinism: ok\n");
}

int main(void) {
    printf("== core_powertrain bluejay tests ==\n");
    test_cfg_defaults();
    test_independence_polepairs();
    test_events_startup_arm_signal();
    test_commands();
    test_edt();
    test_rpm_protection();
    test_demag();
    test_arming_timeout_glitch_stall();
    test_beacon_event();
    test_temperature();
    test_brake_3d();
    test_hash_sensitivity();
    test_double_run();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0) printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

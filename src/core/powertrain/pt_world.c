/* pt_world.c — агрегатный контур pt_world: валидация пресета, шина, механика,
 * сборка pt_out, гироскопический момент, канонический хеш состояния.
 */
#include "pt_internal.h"

extern void* malloc(size_t size);
extern void free(void* ptr);
extern uint64_t mt_xxh64(const void* data, size_t len, uint64_t seed);

/* ---------------- helpers ---------------- */
static void set_err(char* err, size_t cap, const char* msg) {
    if (!err || cap == 0u) return;
    size_t n = 0;
    while (msg[n] != '\0' && n + 1u < cap) {
        err[n] = msg[n];
        n++;
    }
    err[n] = '\0';
}

#define PT_VALIDATE_FAIL(msg)     \
    do {                          \
        set_err(err, err_cap, msg); \
        return MT_ERR_CONFIG;     \
    } while (0)

static int f_ok(float x) { return mt_is_finite(x); }

static float w_motor_kt(const pt_motor_desc* d) {
    if (d->kt > 0.0f) return d->kt;
    if (d->kv > 0.0f) return 60.0f / (PT_TWO_PI_F * d->kv);
    return 1.0e-3f;
}

static float w_motor_r_eq(const pt_motor_desc* d, float t_w) {
    return 2.0f * d->r_phase_ohm * (1.0f + d->copper_alpha_per_k * (t_w - 25.0f));
}

/* ---------------- validate ---------------- */
mt_status pt_validate(const pt_desc* desc, char* err, size_t err_cap) {
    if (err && err_cap > 0u) err[0] = '\0';
    if (!desc) PT_VALIDATE_FAIL("desc is null");
    if (desc->format_version != PT_API_VERSION)
        PT_VALIDATE_FAIL("format_version != PT_API_VERSION");
    if (desc->motor_count < 1u || desc->motor_count > PT_MAX_MOTORS)
        PT_VALIDATE_FAIL("motor_count out of range");
    if (desc->profile > 1u) PT_VALIDATE_FAIL("profile must be 0 or 1");

    /* --- battery --- */
    const pt_battery_desc* b = &desc->battery;
    if (b->chemistry > PT_CHEM_LIION) PT_VALIDATE_FAIL("battery chemistry invalid");
    if (b->cells_series < 1u || b->cells_series > PT_MAX_CELLS_SERIES)
        PT_VALIDATE_FAIL("battery cells_series out of range");
    if (b->cells_parallel < 1u || b->cells_parallel > PT_MAX_CELLS_PARALLEL)
        PT_VALIDATE_FAIL("battery cells_parallel out of range");
    if (!f_ok(b->cap_ah_cell) || !(b->cap_ah_cell > 0.0f))
        PT_VALIDATE_FAIL("battery cap_ah_cell invalid");
    if (!f_ok(b->r0_ohm) || !(b->r0_ohm > 0.0f)) PT_VALIDATE_FAIL("battery r0 invalid");
    if (!f_ok(b->r1_ohm) || !(b->r1_ohm > 0.0f)) PT_VALIDATE_FAIL("battery r1 invalid");
    if (!f_ok(b->c1_f) || !(b->c1_f > 0.0f)) PT_VALIDATE_FAIL("battery c1 invalid");
    if (!f_ok(b->r2_ohm) || !(b->r2_ohm > 0.0f)) PT_VALIDATE_FAIL("battery r2 invalid");
    if (!f_ok(b->c2_f) || !(b->c2_f > 0.0f)) PT_VALIDATE_FAIL("battery c2 invalid");
    if (!f_ok(b->r_harness_ohm) || b->r_harness_ohm < 0.0f)
        PT_VALIDATE_FAIL("battery r_harness invalid");
    if (!f_ok(b->peukert_p) || b->peukert_p < 1.0f || b->peukert_p > 1.1f)
        PT_VALIDATE_FAIL("battery peukert_p out of range");
    if (!f_ok(b->c_rate_max) || !(b->c_rate_max > 0.0f))
        PT_VALIDATE_FAIL("battery c_rate_max invalid");
    if (!f_ok(b->c_rate_burst) || !(b->c_rate_burst > 0.0f))
        PT_VALIDATE_FAIL("battery c_rate_burst invalid");
    if (b->c_rate_burst < b->c_rate_max)
        PT_VALIDATE_FAIL("battery c_rate_burst < c_rate_max");
    if (!f_ok(b->v_cutoff_cell) || !(b->v_cutoff_cell > 0.0f))
        PT_VALIDATE_FAIL("battery v_cutoff invalid");
    if (!f_ok(b->v_min_cell) || !(b->v_min_cell > 0.0f))
        PT_VALIDATE_FAIL("battery v_min invalid");
    if (!f_ok(b->mass_kg) || !(b->mass_kg > 0.0f)) PT_VALIDATE_FAIL("battery mass invalid");
    if (!f_ok(b->cp_j_per_kgk) || b->cp_j_per_kgk < 500.0f)
        PT_VALIDATE_FAIL("battery cp_j_per_kgk invalid");
    if (!f_ok(b->r_th_cell_k_per_w) || !(b->r_th_cell_k_per_w > 0.0f))
        PT_VALIDATE_FAIL("battery r_th invalid");
    if (!f_ok(b->temp_init_c)) PT_VALIDATE_FAIL("battery temp_init invalid");
    if (!f_ok(b->temp_max_c) || !(b->temp_max_c > b->temp_init_c))
        PT_VALIDATE_FAIL("battery temp_max invalid");
    if (!f_ok(b->deg_cycles) || b->deg_cycles < 0.0f)
        PT_VALIDATE_FAIL("battery deg_cycles invalid");
    if (!f_ok(b->deg_rate) || b->deg_rate < 0.0f)
        PT_VALIDATE_FAIL("battery deg_rate invalid");
    if (!f_ok(b->ocv_hyst_v) || b->ocv_hyst_v < 0.0f)
        PT_VALIDATE_FAIL("battery ocv_hyst invalid");
    if (!f_ok(b->e_act_r_j_per_mol) || b->e_act_r_j_per_mol < 0.0f)
        PT_VALIDATE_FAIL("battery e_act invalid");
    for (uint32_t i = 0; i < PT_OCV_POINTS; i++) {
        float v = b->ocv_v[i];
        if (!f_ok(v) || v < 2.0f || v > 4.35f) PT_VALIDATE_FAIL("battery OCV point out of range");
        if (i > 0u && !(v > b->ocv_v[i - 1u])) PT_VALIDATE_FAIL("battery OCV not monotonic");
    }

    /* --- motors / esc / prop --- */
    for (uint32_t i = 0; i < desc->motor_count; i++) {
        const pt_motor_desc* m = &desc->motor[i];
        if (!f_ok(m->kv) || !(m->kv > 0.0f)) PT_VALIDATE_FAIL("motor kv invalid");
        if (m->pole_pairs < 1u || m->pole_pairs > 14u) PT_VALIDATE_FAIL("motor pole_pairs invalid");
        if (!f_ok(m->r_phase_ohm) || !(m->r_phase_ohm > 0.0f))
            PT_VALIDATE_FAIL("motor r_phase invalid");
        if (!f_ok(m->l_phase_h) || !(m->l_phase_h > 0.0f))
            PT_VALIDATE_FAIL("motor l_phase invalid");
        if (!f_ok(m->rotor_inertia_kgm2) || !(m->rotor_inertia_kgm2 > 0.0f))
            PT_VALIDATE_FAIL("motor rotor_inertia invalid");
        if (!f_ok(m->kt) || m->kt < 0.0f) PT_VALIDATE_FAIL("motor kt invalid");
        if (!f_ok(m->viscous_nm_s) || m->viscous_nm_s < 0.0f)
            PT_VALIDATE_FAIL("motor viscous invalid");
        if (!f_ok(m->friction_nm) || m->friction_nm < 0.0f)
            PT_VALIDATE_FAIL("motor friction invalid");
        if (!f_ok(m->cogging_nm) || m->cogging_nm < 0.0f)
            PT_VALIDATE_FAIL("motor cogging invalid");
        if (!f_ok(m->k_hyst_w_per_hz) || m->k_hyst_w_per_hz < 0.0f)
            PT_VALIDATE_FAIL("motor k_hyst invalid");
        if (!f_ok(m->k_eddy_w_per_hz2) || m->k_eddy_w_per_hz2 < 0.0f)
            PT_VALIDATE_FAIL("motor k_eddy invalid");
        if (!f_ok(m->k_arm) || m->k_arm < 0.0f) PT_VALIDATE_FAIL("motor k_arm invalid");
        if (!f_ok(m->c_winding_j_k) || !(m->c_winding_j_k > 0.0f))
            PT_VALIDATE_FAIL("motor c_winding invalid");
        if (!f_ok(m->c_bell_j_k) || !(m->c_bell_j_k > 0.0f))
            PT_VALIDATE_FAIL("motor c_bell invalid");
        if (!f_ok(m->r_winding_bell_k_w) || !(m->r_winding_bell_k_w > 0.0f))
            PT_VALIDATE_FAIL("motor r_winding_bell invalid");
        if (!f_ok(m->r_bell_amb_k_w) || !(m->r_bell_amb_k_w > 0.0f))
            PT_VALIDATE_FAIL("motor r_bell_amb invalid");
        if (!f_ok(m->r_bell_amb_static_k_w) || !(m->r_bell_amb_static_k_w > 0.0f))
            PT_VALIDATE_FAIL("motor r_bell_amb_static invalid");
        if (!f_ok(m->temp_max_c) || !(m->temp_max_c > 0.0f))
            PT_VALIDATE_FAIL("motor temp_max invalid");
        if (!f_ok(m->temp_init_c)) PT_VALIDATE_FAIL("motor temp_init invalid");
        if (!f_ok(m->magnet_derate_per_k) || m->magnet_derate_per_k < 0.0f)
            PT_VALIDATE_FAIL("motor magnet_derate invalid");
        if (!f_ok(m->copper_alpha_per_k) || m->copper_alpha_per_k < 0.0f)
            PT_VALIDATE_FAIL("motor copper_alpha invalid");

        const pt_esc_desc* e = &desc->esc[i];
        if (e->pwm_khz != 24u && e->pwm_khz != 48u && e->pwm_khz != 96u)
            PT_VALIDATE_FAIL("esc pwm_khz invalid");
        if (e->timing >= (uint8_t)PT_TIMING_COUNT) PT_VALIDATE_FAIL("esc timing invalid");
        if (e->demag > 2u) PT_VALIDATE_FAIL("esc demag invalid");
        if (e->direction > 3u) PT_VALIDATE_FAIL("esc direction invalid");
        if (e->edt_div < 1u) PT_VALIDATE_FAIL("esc edt_div invalid");
        if (!f_ok(e->startup_duty_min) || !(e->startup_duty_min > 0.0f) ||
            !f_ok(e->startup_duty_max) || !(e->startup_duty_max >= e->startup_duty_min) ||
            e->startup_duty_max > 0.6f)
            PT_VALIDATE_FAIL("esc startup_duty invalid");
        if (!f_ok(e->startup_ramp_s) || !(e->startup_ramp_s > 0.0f))
            PT_VALIDATE_FAIL("esc startup_ramp invalid");
        if (!f_ok(e->rpm_power_slope) || e->rpm_power_slope < 0.0f)
            PT_VALIDATE_FAIL("esc rpm_power_slope invalid");
        if (!f_ok(e->brake_strength) || e->brake_strength < 0.0f || e->brake_strength > 1.0f)
            PT_VALIDATE_FAIL("esc brake_strength invalid");
        if (!f_ok(e->temp_prot_c) || e->temp_prot_c < 0.0f)
            PT_VALIDATE_FAIL("esc temp_prot invalid");
        if (!f_ok(e->dshot_timeout_ms) || !(e->dshot_timeout_ms > 0.0f))
            PT_VALIDATE_FAIL("esc dshot_timeout invalid");
        if (!f_ok(e->arm_time_ms) || !(e->arm_time_ms > 0.0f))
            PT_VALIDATE_FAIL("esc arm_time invalid");
        if (!f_ok(e->idle_duty) || e->idle_duty < 0.0f || e->idle_duty > 1.0f)
            PT_VALIDATE_FAIL("esc idle_duty invalid");
        if (!f_ok(e->rds_on_ohm) || e->rds_on_ohm < 0.0f) PT_VALIDATE_FAIL("esc rds_on invalid");
        if (!f_ok(e->sw_loss_w_per_khz_a) || e->sw_loss_w_per_khz_a < 0.0f)
            PT_VALIDATE_FAIL("esc sw_loss invalid");
        if (!f_ok(e->max_erpm) || !(e->max_erpm > 0.0f)) PT_VALIDATE_FAIL("esc max_erpm invalid");
        if (!f_ok(e->thermal_c_j_per_k) || !(e->thermal_c_j_per_k > 0.0f))
            PT_VALIDATE_FAIL("esc thermal_c invalid");
        if (!f_ok(e->thermal_r_k_per_w) || !(e->thermal_r_k_per_w > 0.0f))
            PT_VALIDATE_FAIL("esc thermal_r invalid");
        if (!f_ok(e->thermal_r_static_k_per_w) || !(e->thermal_r_static_k_per_w > 0.0f))
            PT_VALIDATE_FAIL("esc thermal_r_static invalid");
        if (!f_ok(e->temp_init_c)) PT_VALIDATE_FAIL("esc temp_init invalid");
        if (!f_ok(e->v_brownout_v) || e->v_brownout_v < 0.0f)
            PT_VALIDATE_FAIL("esc v_brownout invalid");

        const pt_prop_desc* p = &desc->prop[i];
        if (!f_ok(p->diameter_m) || !(p->diameter_m > 0.0f))
            PT_VALIDATE_FAIL("prop diameter invalid");
        if (!f_ok(p->pitch_m) || p->pitch_m < 0.0f) PT_VALIDATE_FAIL("prop pitch invalid");
        if (p->blades < 2u || p->blades > 7u) PT_VALIDATE_FAIL("prop blades invalid");
        if (!f_ok(p->mass_kg) || !(p->mass_kg > 0.0f)) PT_VALIDATE_FAIL("prop mass invalid");
        if (!f_ok(p->inertia_kgm2) || !(p->inertia_kgm2 > 0.0f))
            PT_VALIDATE_FAIL("prop inertia invalid");
        if (!f_ok(p->gyro_inertia_kgm2) || p->gyro_inertia_kgm2 < 0.0f)
            PT_VALIDATE_FAIL("prop gyro_inertia invalid");
        int ct_nonzero = 0;
        for (uint32_t k = 0; k < PT_PROP_POLY_TERMS; k++) {
            if (!f_ok(p->ct[k]) || !f_ok(p->cp[k])) PT_VALIDATE_FAIL("prop poly NaN");
            if (p->ct[k] != 0.0f) ct_nonzero = 1;
        }
        if (!ct_nonzero) PT_VALIDATE_FAIL("prop ct all zero");
        if (!f_ok(p->ct_reverse_scale) || p->ct_reverse_scale <= 0.0f ||
            !f_ok(p->cp_reverse_scale) || p->cp_reverse_scale <= 0.0f)
            PT_VALIDATE_FAIL("prop reverse_scale invalid");
        if (!f_ok(p->j_min) || !f_ok(p->j_max) || !(p->j_min < p->j_max))
            PT_VALIDATE_FAIL("prop j range invalid");
        if (!f_ok(p->k_inplane) || p->k_inplane < 0.0f) PT_VALIDATE_FAIL("prop k_inplane invalid");
        if (!f_ok(p->k_incidence) || p->k_incidence < 0.0f)
            PT_VALIDATE_FAIL("prop k_incidence invalid");
        if (!f_ok(p->c_h) || p->c_h < 0.0f) PT_VALIDATE_FAIL("prop c_h invalid");

        float sd = desc->spin_dir[i];
        if (!f_ok(sd) || !(mt_fabsf(sd) > 0.5f)) PT_VALIDATE_FAIL("spin_dir invalid");
        for (int k = 0; k < 3; k++) {
            if (!f_ok(desc->arm_pos_m[i][k])) PT_VALIDATE_FAIL("arm_pos NaN");
        }
    }
    if (!f_ok(desc->ambient_c)) PT_VALIDATE_FAIL("ambient_c invalid");
    if (!f_ok(desc->air_rho_kg_m3) || !(desc->air_rho_kg_m3 > 0.0f))
        PT_VALIDATE_FAIL("air_rho invalid");
    if (!f_ok(desc->idle_current_a) || desc->idle_current_a < 0.0f)
        PT_VALIDATE_FAIL("idle_current invalid");
    if (!f_ok(desc->dt_override_s) || desc->dt_override_s < 0.0f)
        PT_VALIDATE_FAIL("dt_override invalid");
    if (desc->dt_override_s > 0.0f) {
        float d1 = desc->dt_override_s - (1.0f / 4000.0f);
        float d2 = desc->dt_override_s - (1.0f / 8000.0f);
        if (!(mt_fabsf(d1) < 1.0e-7f || mt_fabsf(d2) < 1.0e-7f))
            PT_VALIDATE_FAIL("dt_override must be 0, 1/4000 or 1/8000");
    }
    return MT_OK;
}

/* ---------------- create / destroy / reset ---------------- */
pt_world* pt_create(const pt_desc* desc, const mt_alloc* alloc) {
    if (!desc) return (pt_world*)0;
    if (pt_validate(desc, (char*)0, 0u) != MT_OK) return (pt_world*)0;
    void* mem = (void*)0;
    if (alloc && alloc->alloc) {
        mem = alloc->alloc(alloc->ctx, sizeof(pt_world), 16u);
    } else {
        mem = malloc(sizeof(pt_world));
    }
    if (!mem) return (pt_world*)0;
    memset(mem, 0, sizeof(pt_world));
    pt_world* w = (pt_world*)mem;
    w->magic = PT_WORLD_MAGIC;
    /* T-212: дефолты лимитов (совпадают с T-209); пресет может переопределить. */
    w->esc_limit_a = PT_ESC_CURRENT_LIMIT_A;
    w->bat_burst_window_s = PT_BAT_BURST_WINDOW_S;
    w->bat_recover_div = PT_BAT_RECOVER_DIV;
    if (alloc) {
        w->alloc = *alloc;
        w->use_alloc = 1;
    }
    pt_reset(w, desc, 0u);
    return w;
}

void pt_destroy(pt_world* w) {
    if (!w) return;
    if (w->magic != PT_WORLD_MAGIC) return;
    if (w->use_alloc && w->alloc.free) {
        w->alloc.free(w->alloc.ctx, w);
    } else {
        free(w);
    }
}

void pt_reset(pt_world* w, const pt_desc* desc, uint64_t seed) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    if (desc) w->desc = *desc;
    const pt_desc* d = &w->desc;
    float dt = PT_DT_S;
    if (d->profile == 1u) dt = 1.0f / 4000.0f;
    if (d->dt_override_s > 0.0f) dt = d->dt_override_s;
    w->dt_s = dt;
    w->seed = seed;
    w->tick = 0u;
    w->err_count = 0u;
    w->ibat_a = 0.0f;
    w->bat_burst_used_s = 0.0f;
    w->ibat_req_a = 0.0f;
    w->ibat_req_max_a = 0.0f;
    w->bat_limit_a = 0.0f;
    w->esc_current_max_a = 0.0f;
    w->bat_limit_ticks = 0u;
    w->esc_limit_ticks = 0u;
    w->bat_limit_time_s = 0.0f;
    w->esc_limit_time_s = 0.0f;
    w->evq_head = 0u;
    w->evq_tail = 0u;
    w->evq_count = 0u;
    w->evq_dropped = 0u;

    pt_battery_init(&w->bat, &d->battery);
    w->bat.soc = 1.0f;
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        pt_motor_init(&w->motor[i], &d->motor[i]);
        pt_esc_init(&w->esc[i], &d->esc[i]);
        pt_esc_ext_init(&w->esc_ext[i], &d->esc[i], d->motor[i].pole_pairs,
                        (uint8_t)i);
        w->esc_ext[i].tick = 0u;
    }
    pt_esc_ext_drain_events(w);
    w->v_bus_v = pt_battery_ocv(&w->bat, w->bat.soc);
    memset(&w->in, 0, sizeof(w->in));
    memset(&w->out, 0, sizeof(w->out));
}

/* T-207: восстановить начальное состояние АКБ из первой строки BF-лога
 * (SoC, vbat, ibat). Остаточная поляризация RC-ветвей восстанавливается как
 * разность OCV(SoC) - I*R0 - vbat и делится между ветвями (медленная ветвь
 * доминирует после ~0.65 с ожидания ARM). Порог 0.02 В отсекает шум
 * округления vbat в CSV (2 знака); состояние отсечки/гистерезиса сбрасывается,
 * т.к. первая строка пишется при idle-токе (отсечка не активна). */
void pt_world_battery_restore(pt_world* w, float soc, float vbat_v, float ibat_a,
                              int have_vbat, int have_ibat, float pre_idle_s) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    if (!mt_is_finite(soc)) return;
    if (soc < 0.0f) soc = 0.0f;
    if (soc > 1.0f) soc = 1.0f;
    if (!mt_is_finite(pre_idle_s) || pre_idle_s < 0.0f) pre_idle_s = 0.0f;
    if (pre_idle_s > 10.0f) pre_idle_s = 10.0f;
    pt_battery* b = &w->bat;
    const pt_battery_desc* d = &b->desc;
    float soc_pre = soc;
    if (pre_idle_s > 0.0f) {
        float q = d->cap_ah_cell * (float)(d->cells_parallel > 0u ? d->cells_parallel : 1u);
        float qs = 1.0f - 0.0008f * d->deg_cycles;
        if (qs < 0.1f) qs = 0.1f;
        q *= qs;
        float i_idle = w->desc.idle_current_a;
        if (i_idle > 0.0f && q > 1.0e-6f) {
            float ratio = i_idle / q;
            if (ratio < 0.1f) ratio = 0.1f;
            float k_peuk = mt_pow(ratio, d->peukert_p - 1.0f);
            if (!(k_peuk >= 0.9f)) k_peuk = 0.9f;
            float dsoc = i_idle * pre_idle_s / (3600.0f * q) * k_peuk;
            soc_pre = soc + dsoc;
            if (soc_pre > 1.0f) soc_pre = 1.0f;
        }
    }
    pt_battery_reset(b, soc_pre, d->temp_init_c);
    if (have_vbat && mt_is_finite(vbat_v) && vbat_v > 0.0f) {
        float i_est = (have_ibat && mt_is_finite(ibat_a) && ibat_a > 0.0f) ? ibat_a : 0.0f;
        if (i_est > 1000.0f) i_est = 1000.0f;
        float ocv = pt_battery_ocv(b, soc);
        float r0 = pt_battery_r0_pack(b, soc, d->temp_init_c) + d->r_harness_ohm;
        float residual = ocv - i_est * r0 - vbat_v;
        if (residual > 0.02f) {
            if (residual > 5.0f) residual = 5.0f;
            /* Предкомпенсация распада RC-ветвей за pre_idle_s до ARM. */
            float tau1 = d->r1_ohm * d->c1_f;
            float tau2 = d->r2_ohm * d->c2_f;
            if (!(tau1 > 1.0e-6f)) tau1 = 1.0e-6f;
            if (!(tau2 > 1.0e-6f)) tau2 = 1.0e-6f;
            float pre1 = pre_idle_s > 0.0f ? mt_exp(pre_idle_s / tau1) : 1.0f;
            float pre2 = pre_idle_s > 0.0f ? mt_exp(pre_idle_s / tau2) : 1.0f;
            if (pre1 > 50.0f) pre1 = 50.0f;
            if (pre2 > 50.0f) pre2 = 50.0f;
            float r1 = residual * 0.25f;
            float r2 = residual - r1;
            b->v_rc1 = r1 * pre1;
            b->v_rc2 = r2 * pre2;
        }
    }
    w->v_bus_v = pt_battery_ocv(b, b->soc) - b->v_rc1 - b->v_rc2;
    w->ibat_a = 0.0f;
    w->bat_burst_used_s = 0.0f;
    w->ibat_req_a = 0.0f;
    w->ibat_req_max_a = 0.0f;
    w->bat_limit_a = 0.0f;
    w->esc_current_max_a = 0.0f;
    w->bat_limit_ticks = 0u;
    w->esc_limit_ticks = 0u;
    w->bat_limit_time_s = 0.0f;
    w->esc_limit_time_s = 0.0f;
    /* Согласованный снапшот до первого pt_step (для cp_fill_state). */
    memset(&w->out, 0, sizeof(w->out));
    w->out.tick = w->tick;
    w->out.vbat_v = w->v_bus_v;
    w->out.ibat_a = 0.0f;
    w->out.soc = b->soc;
    {
        float ns = (float)(b->desc.cells_series > 0u ? b->desc.cells_series : 1u);
        w->out.cell_v_min = w->v_bus_v / ns;
    }
    w->out.cell_temp_c = b->temp_c;
    w->out.energy_used_wh = b->energy_used_wh;
    w->out.flags = (uint32_t)PT_BAT_FLAG_NONE;
}

/* T-202: физический respawn — сбросить переходное состояние моторов/ESC,
 * сохранив АКБ (SoC/RC-ветви/температуру) и тепловое состояние моторов/ESC,
 * а также armed/reverse ESC: после телепорта все моторы стартуют одинаково
 * из нулевых оборотов, и переходный процесс питания не зависит от того,
 * какие команды были до крэша. Значения АКБ в последнем выходе сохраняются,
 * силовые/моторные поля обнуляются. */
void pt_respawn_reset(pt_world* w) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    uint32_t n = w->desc.motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    for (uint32_t i = 0; i < n; i++) {
        pt_motor* m = &w->motor[i];
        m->omega = 0.0f;
        m->current_a = 0.0f;
        m->theta_e = 0.0f;
        m->copper_loss_w = 0.0f;
        m->iron_loss_w = 0.0f;
        m->mech_loss_w = 0.0f;
        m->v_back_emf_v = 0.0f;
        pt_esc* e = &w->esc[i];
        uint8_t armed = e->armed;
        uint8_t reverse = e->reverse;
        float temp_c = e->temp_c;
        uint32_t frames_ok = e->frames_ok;
        uint32_t crc_errors = e->crc_errors;
        uint8_t desync_count = e->desync_count;
        e->last_frame = 0u;
        e->throttle_cmd = 0u;
        e->throttle_norm = 0.0f;
        e->telem_req = 0u;
        e->cmd_repeat = 0u;
        e->last_cmd = 0u;
        e->state = armed ? PT_ESC_ST_IDLE : PT_ESC_ST_DISARMED;
        e->fault = PT_FAULT_NONE;
        e->armed = armed;
        e->reverse = reverse;
        e->t_state_s = 0.0f;
        /* A-001: не выдавать сброс за только что принятый кадр (frame_rx в
         * pt_esc_step проверяет t_since_frame_s==0 при frames_ok>0). */
        e->t_since_frame_s = w->dt_s;
        e->t_arm_zero_s = 0.0f;
        e->startup_attempts = 0u;
        e->duty_target = 0.0f;
        e->duty_applied = 0.0f;
        e->dither_acc = 0u;
        e->v_bus_v = 0.0f;
        e->omega_rad_s = 0.0f;
        e->erpm_meas = 0.0f;
        e->demag_metric = 0.0f;
        e->demag_metric_max = 0.0f;
        e->demag_cut = 0u;
        e->temp_c = temp_c;
        e->loss_w = 0.0f;
        e->edt_phase = 0u;
        e->telemetry_field12 = 0u;
        e->telemetry_frame16 = 0u;
        e->frames_ok = frames_ok;
        e->crc_errors = crc_errors;
        e->desync_count = desync_count;
        pt_esc_ext_reset_runtime(e, &w->esc_ext[i]);
        if (!w->esc_ext[i].flag_user_reverse) {
            w->esc_ext[i].flag_ext_tele = 0u;
            e->desc.edt_enable = 0u;
        }
        w->esc_ext[i].tick = w->tick;
    }
    w->evq_head = 0u;
    w->evq_tail = 0u;
    w->evq_count = 0u;
    w->evq_dropped = 0u;
    /* Сохранить АКБ (кроме тока моторов), обнулить силовые/моторные поля. */
    pt_out saved = w->out;
    const float i_idle = w->desc.idle_current_a;
    memset(&w->out, 0, sizeof(w->out));
    w->out.tick = saved.tick;
    w->out.vbat_v = saved.vbat_v;
    w->out.ibat_a = i_idle;
    w->out.power_w = saved.vbat_v * i_idle;
    w->out.soc = saved.soc;
    w->out.cell_v_min = saved.cell_v_min;
    w->out.cell_temp_c = saved.cell_temp_c;
    w->out.energy_used_wh = saved.energy_used_wh;
    w->out.flags = (uint32_t)(saved.flags & (PT_OUT_FLAG_BAT_CUTOFF | PT_OUT_FLAG_SIGNAL_LOST));
    w->out.err_count = saved.err_count;
    int all_armed = (n > 0u);
    for (uint32_t i = 0; i < n; i++) {
        const pt_esc* e = &w->esc[i];
        w->out.esc_state[i] = e->state;
        w->out.esc_fault[i] = e->fault;
        w->out.esc_temp_c[i] = e->temp_c;
        w->out.motor_temp_c[i] = w->motor[i].t_winding_c;
        w->out.bell_temp_c[i] = w->motor[i].t_bell_c;
        if (e->armed) w->out.flags |= PT_OUT_FLAG_ARMED;
        else all_armed = 0;
    }
    if (all_armed) w->out.flags |= PT_OUT_FLAG_ARMED;
    w->ibat_a = i_idle;
}

void pt_get_out(const pt_world* w, pt_out* out) {
    if (!w || !out || w->magic != PT_WORLD_MAGIC) {
        if (out) memset(out, 0, sizeof(*out));
        return;
    }
    memcpy(out, &w->out, sizeof(*out));
}

void pt_world_get_diag(const pt_world* w, pt_world_diag* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    out->ibat_req_a = w->ibat_req_a;
    out->ibat_req_max_a = w->ibat_req_max_a;
    out->bat_limit_a = w->bat_limit_a;
    out->bat_burst_used_s = w->bat_burst_used_s;
    out->esc_limit_a = w->esc_limit_a;
    out->esc_current_max_a = w->esc_current_max_a;
    out->bat_limit_ticks = w->bat_limit_ticks;
    out->esc_limit_ticks = w->esc_limit_ticks;
    out->bat_limit_time_s = w->bat_limit_time_s;
    out->esc_limit_time_s = w->esc_limit_time_s;
}

void pt_world_set_limits(pt_world* w, float esc_limit_a, float bat_burst_window_s) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    if (mt_is_finite(esc_limit_a) && esc_limit_a > 1.0e-3f) w->esc_limit_a = esc_limit_a;
    if (mt_is_finite(bat_burst_window_s) && bat_burst_window_s > 1.0e-3f)
        w->bat_burst_window_s = bat_burst_window_s;
}

float pt_world_get_esc_limit(const pt_world* w) {
    if (!w || w->magic != PT_WORLD_MAGIC) return PT_ESC_CURRENT_LIMIT_A;
    return w->esc_limit_a > 1.0e-3f ? w->esc_limit_a : PT_ESC_CURRENT_LIMIT_A;
}

void pt_world_get_diag_raw(const pt_world* w, float out_f[8], uint32_t out_u[2]) {
    pt_world_diag d;
    pt_world_get_diag(w, &d);
    if (out_f) {
        out_f[0] = d.ibat_req_a;
        out_f[1] = d.ibat_req_max_a;
        out_f[2] = d.bat_limit_a;
        out_f[3] = d.bat_burst_used_s;
        out_f[4] = d.esc_limit_a;
        out_f[5] = d.esc_current_max_a;
        out_f[6] = d.bat_limit_time_s;
        out_f[7] = d.esc_limit_time_s;
    }
    if (out_u) {
        out_u[0] = d.bat_limit_ticks;
        out_u[1] = d.esc_limit_ticks;
    }
}

/* ---------------- gyro torque ---------------- */
void pt_gyro_torque(const pt_world* w, const pt_in* in, float out_body_nm[3]) {
    if (!out_body_nm) return;
    out_body_nm[0] = 0.0f;
    out_body_nm[1] = 0.0f;
    out_body_nm[2] = 0.0f;
    if (!w || !in || w->magic != PT_WORLD_MAGIC) return;
    mt_vec3 omega = in->body_rate_rad_s;
    uint32_t n = w->desc.motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    float acc[3] = { 0.0f, 0.0f, 0.0f };
    for (uint32_t i = 0; i < n; i++) {
        float s = w->desc.spin_dir[i] >= 0.0f ? 1.0f : -1.0f;
        float om = mt_fabsf(w->motor[i].omega);
        /* T-212: гиромомент вращающихся масс = пропеллер + ротор мотора. */
        float jg = w->desc.prop[i].gyro_inertia_kgm2 + w->desc.motor[i].rotor_inertia_kgm2;
        if (!(jg > 1.0e-12f)) jg = w->desc.prop[i].gyro_inertia_kgm2;
        if (!(jg > 1.0e-12f)) jg = w->desc.motor[i].rotor_inertia_kgm2;
        float hz = -s * jg * om;
        mt_vec3 h = { 0.0f, 0.0f, hz };
        mt_vec3 c;
        mt_vec3_cross(&c, omega, h);
        acc[0] -= c.x;
        acc[1] -= c.y;
        acc[2] -= c.z;
    }
    out_body_nm[0] = acc[0];
    out_body_nm[1] = acc[1];
    out_body_nm[2] = acc[2];
}

/* ---------------- T-209: токовый предел шины/ESC ---------------- */
static float w_pred_ibus(const pt_world* w, uint32_t i, float v_bus, float duty,
                         float dt) {
    float dc = mt_clampf(duty, -1.0f, 1.0f);
    float i_new = pt_motor_predict_current(&w->motor[i], v_bus, dc,
                                           w->motor[i].omega, dt);
    float ib = dc * i_new;
    return ib > 0.0f ? ib : 0.0f;
}

/* Максимальная скважность (в пределах исходной, со знаком), при которой ток
 * ESC (шины) не превышает PT_ESC_CURRENT_LIMIT_A. Формула ibus(D) — квадратичная. */
static float w_esc_cap_drive(const pt_world* w, uint32_t i, float v_bus,
                             float duty, float dt) {
    float dc = mt_clampf(duty, -1.0f, 1.0f);
    float ib = w_pred_ibus(w, i, v_bus, dc, dt);
    float esc_lim = w->esc_limit_a > 1.0e-3f ? w->esc_limit_a : PT_ESC_CURRENT_LIMIT_A;
    if (ib <= esc_lim) return dc;
    const pt_motor* m = &w->motor[i];
    const pt_motor_desc* md = &w->desc.motor[i];
    float vc = mt_clampf(v_bus, 0.0f, 200.0f);
    if (!(vc > 1.0e-6f)) return 0.0f;
    float ke = w_motor_kt(md) * pt_motor_derate(md, m->t_bell_c);
    float r_eq = w_motor_r_eq(md, m->t_winding_c);
    if (!(r_eq > 1.0e-6f)) r_eq = 1.0e-6f;
    float l_eq = 2.0f * md->l_phase_h;
    if (!(l_eq > 1.0e-9f)) l_eq = 1.0e-9f;
    float tau = l_eq / r_eq;
    float a_e = 1.0f - pt_1mexp(dt / tau);
    float k = (1.0f - a_e) / r_eq;
    float c = a_e * m->current_a - k * ke * m->omega;
    float A = k * vc;
    int neg = dc < 0.0f;
    float d_orig = neg ? -dc : dc;
    float B = neg ? -c : c;
    float d_lim;
    if (A > 1.0e-12f) {
        float disc = B * B + 4.0f * A * esc_lim;
        if (disc < 0.0f) disc = 0.0f;
        d_lim = (-B + mt_sqrt(disc)) / (2.0f * A);
    } else {
        d_lim = (B > 1.0e-12f) ? (esc_lim / B) : d_orig;
    }
    if (!(d_lim >= 0.0f) || d_lim > d_orig) d_lim = d_orig;
    /* страховка от округления корня: не превысить предел */
    for (int it = 0; it < 4; it++) {
        float test = neg ? -d_lim : d_lim;
        if (w_pred_ibus(w, i, v_bus, test, dt) <= esc_lim) break;
        d_lim *= 0.9995f;
    }
    return neg ? -d_lim : d_lim;
}

static float w_limit_load(const pt_world* w, uint32_t n, const float drive[],
                          float v_bus, float alpha, float dt, float drive_out[]) {
    float sum = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float d = w_esc_cap_drive(w, i, v_bus, drive[i] * alpha, dt);
        if (drive_out) drive_out[i] = d;
        sum += w_pred_ibus(w, i, v_bus, d, dt);
    }
    return sum;
}

/* T-212: общий предел АКБ снижает общую составляющую скважностей (сдвиг
 * всех выходов на одну величину), сохраняя дифференциальный момент моторов
 * до насыщения нижних моторов на нуле — вместо уменьшения всех скважностей
 * общим множителем alpha, который резал дифференциальный момент (yaw/roll)
 * на высоком газе. alpha=1 — без снижения, alpha=0 — все на нуле. */
static float w_limit_load_offset(const pt_world* w, uint32_t n, const float drive[],
                                 float v_bus, float alpha, float dt, float drive_out[]) {
    float peak = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float a = mt_fabsf(drive[i]);
        if (a > peak) peak = a;
    }
    if (!(peak > 0.0f)) {
        if (drive_out) {
            for (uint32_t i = 0; i < n; i++) drive_out[i] = 0.0f;
        }
        return 0.0f;
    }
    float off = (1.0f - alpha) * peak;
    if (off < 0.0f) off = 0.0f;
    if (off > peak) off = peak;
    float sum = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        float d0 = drive[i];
        float d = d0;
        if (d0 >= 0.0f) {
            d = d0 - off;
            if (d < 0.0f) d = 0.0f;
        } else {
            d = d0 + off;
            if (d > 0.0f) d = 0.0f;
        }
        d = w_esc_cap_drive(w, i, v_bus, d, dt);
        if (drive_out) drive_out[i] = d;
        sum += w_pred_ibus(w, i, v_bus, d, dt);
    }
    return sum;
}

/* ---------------- step ---------------- */
void pt_step(pt_world* w, const pt_in* in, pt_out* out) {
    if (!out) return;
    if (!w || !in || w->magic != PT_WORLD_MAGIC) {
        memset(out, 0, sizeof(*out));
        return;
    }
    const pt_desc* d = &w->desc;
    uint32_t n = d->motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    float dt = w->dt_s;
    uint32_t err = w->err_count;
    int clamped = 0;

    /* 0. Санитайзер входа */
    pt_in ci = *in;
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        ci.dshot[i] = (uint16_t)(ci.dshot[i] & 0xFFFFu);
        if (pt_sanitize_f(&ci.v_ax_m_s[i])) { err++; clamped = 1; }
        if (ci.v_ax_m_s[i] > PT_VEL_CLAMP) { ci.v_ax_m_s[i] = PT_VEL_CLAMP; clamped = 1; }
        if (ci.v_ax_m_s[i] < -PT_VEL_CLAMP) { ci.v_ax_m_s[i] = -PT_VEL_CLAMP; clamped = 1; }
        if (pt_sanitize_f(&ci.v_inplane_frd[i].x)) { err++; clamped = 1; }
        if (pt_sanitize_f(&ci.v_inplane_frd[i].y)) { err++; clamped = 1; }
        if (pt_sanitize_f(&ci.v_inplane_frd[i].z)) { err++; clamped = 1; }
        mt_vec3_clamp(&ci.v_inplane_frd[i], ci.v_inplane_frd[i], -PT_VEL_CLAMP, PT_VEL_CLAMP);
    }
    if (pt_sanitize_f(&ci.body_rate_rad_s.x)) { err++; clamped = 1; }
    if (pt_sanitize_f(&ci.body_rate_rad_s.y)) { err++; clamped = 1; }
    if (pt_sanitize_f(&ci.body_rate_rad_s.z)) { err++; clamped = 1; }
    mt_vec3_clamp(&ci.body_rate_rad_s, ci.body_rate_rad_s, -PT_RATE_CLAMP, PT_RATE_CLAMP);
    if (pt_sanitize_f(&ci.rho_kg_m3)) { err++; clamped = 1; }
    if (!(ci.rho_kg_m3 > 0.0f)) ci.rho_kg_m3 = d->air_rho_kg_m3;
    if (pt_sanitize_f(&ci.ambient_c)) { err++; clamped = 1; }
    if (!(ci.ambient_c > -998.0f)) ci.ambient_c = d->ambient_c;
    float rho = ci.rho_kg_m3 > 0.0f ? ci.rho_kg_m3 : PT_RHO_DEFAULT;
    float ambient = f_ok(ci.ambient_c) ? ci.ambient_c : PT_AMB_C;
    w->in = ci;

    /* принудительный disarm */
    if (!ci.esc_enable) {
        for (uint32_t i = 0; i < n; i++) {
            pt_esc* e = &w->esc[i];
            e->armed = 0u;
            e->state = PT_ESC_ST_DISARMED;
            e->duty_target = 0.0f;
            e->duty_applied = 0.0f;
            e->t_arm_zero_s = 0.0f;
        }
    }

    /* 1. DShot RX */
    for (uint32_t i = 0; i < n; i++) w->esc_ext[i].tick = w->tick;
    for (uint32_t i = 0; i < n; i++) {
        if (ci.dshot_valid & (1u << i)) {
            uint16_t frame = ci.dshot[i];
            pt_esc* e = &w->esc[i];
            /* A-006 (bluejay_emulation.md §5.3): turtle_mode — инверсия знака
             * throttle_norm для BIDIR/BIDIR_REVERSED. В 3D-диапазоне DShot
             * инверсия эквивалентна cmd' = 48+2047-cmd; команды <48 не трогаем. */
            if (ci.turtle_mode[i] &&
                (e->desc.direction == PT_DIR_BIDIR ||
                 e->desc.direction == PT_DIR_BIDIR_REVERSED)) {
                uint16_t value12 = 0u;
                uint8_t telem = 0u;
                if (pt_dshot_decode(frame, e->desc.bidirectional_telemetry,
                                    &value12, &telem) == MT_OK &&
                    value12 >= PT_DSHOT_MIN_THROTTLE &&
                    value12 <= PT_DSHOT_MAX_THROTTLE) {
                    uint16_t inv = (uint16_t)(PT_DSHOT_MIN_THROTTLE +
                                              PT_DSHOT_MAX_THROTTLE - value12);
                    frame = pt_dshot_encode(inv, telem,
                                            e->desc.bidirectional_telemetry);
                }
            }
            pt_esc_ext_dshot_rx(e, &w->esc_ext[i], frame);
        }
    }

    /* Отсечка АКБ с прошлого тика: шина обесточена, ESC/моторы — coast. */
    int bat_cut = (w->bat.flags & (uint32_t)PT_BAT_FLAG_CUTOFF) != 0u;

    /* 2. ESC FSM -> скважность */
    float drive[PT_MAX_MOTORS];
    pt_esc_out eo[PT_MAX_MOTORS];
    for (uint32_t i = 0; i < n; i++) {
        pt_esc* e = &w->esc[i];
        pt_motor* m = &w->motor[i];
        float pp = (float)(d->motor[i].pole_pairs ? d->motor[i].pole_pairs : 1u);
        float erpm = m->omega * pp * 60.0f / PT_TWO_PI_F;
        float f_e = pp * mt_fabsf(m->omega) / PT_TWO_PI_F;
        float metric = 0.0f;
        if (f_e > 1.0f) {
            float t_window = 1.0f / (6.0f * f_e);
            float e_ph = w_motor_kt(&d->motor[i]) *
                         pt_motor_derate(&d->motor[i], m->t_bell_c) *
                         mt_fabsf(m->omega);
            /* T-158: на свободном ходу ток фазы спадает против ЭДС и напряжения шины
             * (диоды/рекуперация), т.е. V_bus + |E|. Формула V_bus - |E| — это
             * напряжение разгона на ON-интервале; она давала ложный demag_cut на
             * установившемся полном газу (demag_metric ~1.9 при ~30 А/6S). */
            float denom = w->v_bus_v + e_ph;
            if (denom < 1.0f) denom = 1.0f;
            float t_demag = d->motor[i].l_phase_h * mt_fabsf(m->current_a) / denom;
            metric = t_demag / t_window;
        }
        e->demag_metric = mt_clampf(metric, 0.0f, 10.0f);
        e->v_bus_v = w->v_bus_v;
        e->omega_rad_s = m->omega;
        e->erpm_meas = erpm;
        pt_esc_ext_step(e, &w->esc_ext[i], dt, &eo[i]);
        float sign = e->reverse ? -1.0f : 1.0f;
        drive[i] = eo[i].duty * sign;
        if (bat_cut) {
            /* A-009: при отсечке АКБ скважность обнуляется (ESC brownout/
             * FAULT по v_bus=0), моторы не получают момент. */
            e->duty_target = 0.0f;
            e->duty_applied = 0.0f;
            eo[i].duty = 0.0f;
            drive[i] = 0.0f;
        }
    }
    pt_esc_ext_drain_events(w);

    /* 3. Алгебра шины */
    pt_battery* bat = &w->bat;
    float r_s = pt_battery_r0_pack(bat, bat->soc, bat->temp_c) + d->battery.r_harness_ohm;
    float v_src = pt_battery_ocv(bat, bat->soc) - bat->v_rc1 - bat->v_rc2;
    float G = 0.0f, H = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        if (w->motor[i].current_a < 0.0f) continue; /* торможение не возвращает энергию */
        float D = drive[i];
        float ke = w_motor_kt(&d->motor[i]) *
                   pt_motor_derate(&d->motor[i], w->motor[i].t_bell_c);
        float r_eq = w_motor_r_eq(&d->motor[i], w->motor[i].t_winding_c);
        if (!(r_eq > 1.0e-6f)) r_eq = 1.0e-6f;
        /* T-212: Rds ESC учтён в потерях ESC (п. 5), но не в DC-уравнении
         * мотора (pt_motor_step не имеет дескриптора ESC) — убран из G/H для
         * согласованности токов шины и мотора (~1.8–6 %). */
        G += (D * D) / r_eq;
        H += (D * ke * w->motor[i].omega) / r_eq;
    }
    float i_idle = d->idle_current_a;
    float v_bus;
    /* T-203: при активной отсечке АКБ шина обесточена — моторы не могут
     * создавать тягу без энергии батареи (lap: состояние отсечки пришло с
     * предыдущего тика; повторное решение принимает pt_battery_step ниже). */
    if (bat_cut) {
        v_bus = 0.0f;
    } else {
        v_bus = (v_src + r_s * (H - i_idle)) / (1.0f + r_s * G);
        if (!(v_bus >= 0.0f)) v_bus = 0.0f;
        if (v_bus > 400.0f) v_bus = 400.0f;
    }

    /* 3b. T-209: согласованный токовый предел АКБ и ESC.
     * Без срабатывания лимитов расчёт бит-в-бит прежний. Если запрошенный
     * ток превышает предел, снижаются скважности моторов (ограничение ESC
     * 60 А на мотор и/или общий предел АКБ) при напряжении шины по
     * соотношению Тевенина для фактического тока — токи моторов, ESC, АКБ,
     * потери и SoC согласованы, скрытых плоских плато нет. */
    float drive_eff[PT_MAX_MOTORS];
    for (uint32_t i = 0; i < n; i++) drive_eff[i] = drive[i];
    w->ibat_req_a = i_idle;
    float q_eff = pt_battery_q_eff(bat);
    float i_cont = d->battery.c_rate_max * q_eff;
    if (!(i_cont > 1.0e-3f)) i_cont = 1.0e-3f;
    float i_burst = d->battery.c_rate_burst * q_eff;
    if (!(i_burst > 1.0e-3f)) i_burst = 1.0e-3f;
    if (i_cont > i_burst) i_cont = i_burst;
    float burst_win = w->bat_burst_window_s > 1.0e-3f ? w->bat_burst_window_s
                                                        : PT_BAT_BURST_WINDOW_S;
    float burst_frac = w->bat_burst_used_s / burst_win;
    if (!(burst_frac > 0.0f)) burst_frac = 0.0f;
    if (burst_frac > 1.0f) burst_frac = 1.0f;
    float i_bat_limit = i_burst - (i_burst - i_cont) * burst_frac;
    if (i_bat_limit < i_idle) i_bat_limit = i_idle;
    w->bat_limit_a = i_bat_limit;
    int bat_limited = 0;
    int esc_limited = 0;
    if (!bat_cut) {
        float i_req = i_idle;
        int esc_req = 0;
        float esc_lim = w->esc_limit_a > 1.0e-3f ? w->esc_limit_a : PT_ESC_CURRENT_LIMIT_A;
        for (uint32_t i = 0; i < n; i++) {
            float ib = w_pred_ibus(w, i, v_bus, drive[i], dt);
            i_req += ib;
            if (ib > esc_lim) esc_req = 1;
        }
        w->ibat_req_a = i_req;
        if (i_req > w->ibat_req_max_a) w->ibat_req_max_a = i_req;
        if (i_req > i_bat_limit || esc_req) {
            float v_esc = v_bus;
            float i_bat_esc = i_req;
            if (esc_req) {
                /* Узел шины с ограничением ESC (без общего лимита АКБ). */
                float lo = 0.0f;
                float hi = v_src > 0.0f ? v_src : 0.0f;
                for (int it = 0; it < 18; it++) {
                    float mid = 0.5f * (lo + hi);
                    float load = w_limit_load(w, n, drive, mid, 1.0f, dt, (float*)0);
                    float R = mid + r_s * (i_idle + load) - v_src;
                    if (R < 0.0f) lo = mid; else hi = mid;
                }
                v_esc = 0.5f * (lo + hi);
                i_bat_esc = i_idle + w_limit_load(w, n, drive, v_esc, 1.0f, dt, (float*)0);
            }
            const float esc_total_cap = (float)n * esc_lim;
            /* T-212 round4: предел ESC — n*esc_lim на сумму моторов; ток АКБ
             * включает idle, поэтому фактический потолок ibat по ESC равен
             * n*esc_lim. Ветка ESC активна, если предел АКБ не жёстче потолка
             * ESC либо активный ESC-кэп укладывается в предел АКБ. */
            int esc_only = esc_req && (i_bat_limit >= esc_total_cap || i_bat_esc <= i_bat_limit);
            if (esc_only) {
                /* Активен только предел ESC. */
                v_bus = v_esc;
                (void)w_limit_load(w, n, drive, v_bus, 1.0f, dt, drive_eff);
                for (uint32_t i = 0; i < n; i++) {
                    float dsc = mt_clampf(drive[i], -1.0f, 1.0f);
                    if (w_esc_cap_drive(w, i, v_bus, dsc, dt) != dsc) esc_limited = 1;
                }
                /* T-212 round4: суммарный ток моторов не выше n*esc_lim - idle
                 * (ibat ≤ n*esc_lim). Запас 0.05 А покрывает округление
                 * прогноза/шага; предел на отдельный ESC остаётся esc_lim. */
                float target_motor = esc_total_cap - i_idle - 0.05f;
                if (target_motor < 0.0f) target_motor = 0.0f;
                float alo = 0.0f;
                float ahi = 1.0f;
                for (int it = 0; it < 18; it++) {
                    float mid = 0.5f * (alo + ahi);
                    float load = w_limit_load_offset(w, n, drive, v_bus, mid, dt, (float*)0);
                    if (load <= target_motor)
                        alo = mid;
                    else
                        ahi = mid;
                }
                (void)w_limit_load_offset(w, n, drive, v_bus, alo, dt, drive_eff);
                esc_limited = 1;
            } else {
                /* Активен предел АКБ: шина по Тевенину для i_bat_limit,
                 * общий сдвиг скважностей подбирается под ток АКБ (T-212:
                 * дифференциальный момент моторов сохраняется). */
                bat_limited = 1;
                float target_motor = i_bat_limit - i_idle;
                if (target_motor < 0.0f) target_motor = 0.0f;
                float v_lim = v_src - r_s * i_bat_limit;
                if (!(v_lim >= 0.0f)) v_lim = 0.0f;
                float alo = 0.0f;
                float ahi = 1.0f;
                for (int it = 0; it < 18; it++) {
                    float mid = 0.5f * (alo + ahi);
                    float load = w_limit_load_offset(w, n, drive, v_lim, mid, dt, (float*)0);
                    if (load <= target_motor) alo = mid; else ahi = mid;
                }
                float alpha = alo;
                v_bus = v_lim;
                (void)w_limit_load_offset(w, n, drive, v_bus, alpha, dt, drive_eff);
                float peak = 0.0f;
                for (uint32_t i = 0; i < n; i++) {
                    float a = mt_fabsf(drive[i]);
                    if (a > peak) peak = a;
                }
                float off = (1.0f - alpha) * peak;
                for (uint32_t i = 0; i < n; i++) {
                    float d0 = drive[i];
                    float dbase = d0;
                    if (d0 >= 0.0f) { dbase = d0 - off; if (dbase < 0.0f) dbase = 0.0f; }
                    else { dbase = d0 + off; if (dbase > 0.0f) dbase = 0.0f; }
                    if (drive_eff[i] != dbase) esc_limited = 1;
                }
            }
        }
    }

    /* 4. Моторы, пропеллеры, механика */
    float i_bat = i_idle;
    float ibus_motor[PT_MAX_MOTORS];
    pt_motor_out mo[PT_MAX_MOTORS];
    pt_prop_out po[PT_MAX_MOTORS];
    float omega_new[PT_MAX_MOTORS];
    memset(ibus_motor, 0, sizeof(ibus_motor));
    memset(mo, 0, sizeof(mo));
    memset(po, 0, sizeof(po));
    memset(omega_new, 0, sizeof(omega_new));

    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) omega_new[i] = w->motor[i].omega;

    for (uint32_t i = 0; i < n; i++) {
        pt_motor* m = &w->motor[i];
        pt_esc* e = &w->esc[i];
        const pt_esc_ext* ex = &w->esc_ext[i];
        float old_omega = m->omega;
        int drive_mode = 1; /* 0=coast, 1=pwm drive, 2=brake */
        if (bat_cut) {
            drive_mode = 0;
        } else if (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN) {
            if (e->demag_cut || (e->state == PT_ESC_ST_STARTUP && ex->retry_wait_s > 0.0f))
                drive_mode = 0;
        } else if (e->state == PT_ESC_ST_BRAKE) {
            drive_mode = 2;
        } else {
            drive_mode = ex->brake_active ? 2 : 0;
        }
        if (drive_mode == 0) {
            /* A-009 + Bluejay switch_power_off: без шины/при снятом питании
             * обмотки разомкнуты, момент только от коггинга; механику и
             * тепло интегрирует pt_world. */
            pt_motor_coast_step(m, old_omega, dt, &mo[i]);
        } else if (drive_mode == 2) {
            float bf = 1.0f;
            if (ex->brake_dir_change) bf = (float)ex->cfg.braking_strength / 255.0f;
            pt_motor_brake_step(m, old_omega, bf, dt, &mo[i]);
        } else {
            pt_motor_step(m, v_bus, drive_eff[i], old_omega, dt, &mo[i]);
        }
        float ibus = drive_eff[i] * mo[i].current_a;
        if (ibus < 0.0f) ibus = 0.0f;
        ibus_motor[i] = ibus;
        i_bat += ibus;

        pt_prop_eval(&d->prop[i], old_omega, ci.v_ax_m_s[i], ci.v_inplane_frd[i],
                     rho, 1.0f, &po[i]);

        float J = d->prop[i].inertia_kgm2;
        if (!(J > 1.0e-12f)) J = d->motor[i].rotor_inertia_kgm2;
        if (!(J > 1.0e-12f)) J = 1.0e-9f;
        float te = mo[i].torque_nm;
        float qp = po[i].torque_nm;
        float fric = d->motor[i].friction_nm;
        float sgn = old_omega > 0.0f ? 1.0f : (old_omega < 0.0f ? -1.0f : 0.0f);
        float om = old_omega + dt * (te - qp - fric * sgn) / J;
        om = om / (1.0f + dt * d->motor[i].viscous_nm_s / J);
        if (mt_fabsf(om) < 2.0f && mt_fabsf(te - qp) < fric) om = 0.0f;
        om = mt_clampf(om, -PT_OMEGA_MAX, PT_OMEGA_MAX);
        omega_new[i] = om;
    }
    for (uint32_t i = 0; i < n; i++) {
        w->motor[i].omega = omega_new[i];
    }

    /* 5. ESC потери и тепло */
    for (uint32_t i = 0; i < n; i++) {
        pt_esc* e = &w->esc[i];
        float ib = ibus_motor[i];
        float loss = ib * ib * e->desc.rds_on_ohm +
                     e->desc.sw_loss_w_per_khz_a * (float)e->desc.pwm_khz * v_bus * ib;
        if (!(loss >= 0.0f)) loss = 0.0f;
        e->loss_w = loss;
        float c_e = e->desc.thermal_c_j_per_k > 1.0e-9f ? e->desc.thermal_c_j_per_k : 1.0f;
        float r_flow = e->desc.thermal_r_k_per_w > 1.0e-9f ? e->desc.thermal_r_k_per_w : 1.0f;
        float r_stat = e->desc.thermal_r_static_k_per_w > 1.0e-9f
                           ? e->desc.thermal_r_static_k_per_w
                           : 1.0f;
        float wf = mt_saturate(mt_fabsf(w->motor[i].omega) / 200.0f);
        float r_th = mt_lerp(r_stat, r_flow, wf);
        float d_t = (loss - (e->temp_c - ambient) / r_th) / c_e * dt;
        e->temp_c = mt_clampf(e->temp_c + d_t, -50.0f, 250.0f);
    }

    /* 6. Батарея */
    pt_battery_out bo;
    pt_battery_step(bat, i_bat, dt, &bo);
    /* T-203: vbat_v/ibat_a/cell_v_min/pt_out берутся из bo (напряжение при
     * фактическом токе), а внутренняя шина ESC/моторов при отсечке — 0. */
    w->v_bus_v = (bo.flags & (uint32_t)PT_BAT_FLAG_CUTOFF) != 0u ? 0.0f
                                                                : bo.v_terminal_v;
    w->ibat_a = bo.i_a;

    /* 6b. T-209: диагностика и burst-бюджет АКБ (фактический ток ≤ лимита). */
    for (uint32_t i = 0; i < n; i++) {
        if (ibus_motor[i] > w->esc_current_max_a) w->esc_current_max_a = ibus_motor[i];
    }
    if (bat_limited) {
        w->bat_limit_ticks++;
        w->bat_limit_time_s += dt;
    }
    if (esc_limited) {
        w->esc_limit_ticks++;
        w->esc_limit_time_s += dt;
    }
    if (i_burst > i_cont + 1.0e-6f) {
        float i_act = bo.i_a;
        if ((bo.flags & (uint32_t)PT_BAT_FLAG_CUTOFF) != 0u) i_act = 0.0f;
        if (i_act > i_cont + 1.0e-3f) {
            float i_dem = w->ibat_req_a;
            if (i_dem > i_burst) i_dem = i_burst;
            float ex = (i_dem - i_cont) / (i_burst - i_cont);
            if (!(ex > 0.0f)) ex = 0.0f;
            if (ex > 1.0f) ex = 1.0f;
            w->bat_burst_used_s += dt * ex;
        } else if (i_act < i_cont * 0.98f) {
            float un = (i_cont - i_act) / (i_burst - i_cont);
            if (!(un > 0.0f)) un = 0.0f;
            if (un > 1.0f) un = 1.0f;
            float rec_div = w->bat_recover_div > 1.0e-3f ? w->bat_recover_div
                                                         : PT_BAT_RECOVER_DIV;
            w->bat_burst_used_s -= dt * un / rec_div;
        }
        if (w->bat_burst_used_s < 0.0f) w->bat_burst_used_s = 0.0f;
        if (w->bat_burst_used_s > burst_win) w->bat_burst_used_s = burst_win;
    }

    /* 7. Сборка выхода */
    pt_out o;
    memset(&o, 0, sizeof(o));
    o.tick = w->tick;
    uint32_t flags = 0u;
    int all_armed = 1;
    int any_running = 0, any_desync = 0, any_signal_lost = 0, any_telem = 0, any_stall = 0;
    float yaw = 0.0f;
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        if (i >= n) {
            all_armed = 0;
            continue;
        }
        pt_motor* m = &w->motor[i];
        pt_esc* e = &w->esc[i];
        float pp = (float)(d->motor[i].pole_pairs ? d->motor[i].pole_pairs : 1u);
        o.rpm[i] = m->omega * 60.0f / PT_TWO_PI_F;
        o.erpm[i] = m->omega * pp * 60.0f / PT_TWO_PI_F;
        o.thrust_n[i] = po[i].thrust_n;
        o.prop_torque_nm[i] = po[i].torque_nm;
        o.motor_torque_nm[i] = mo[i].torque_nm;
        o.current_a[i] = ibus_motor[i];
        o.duty[i] = e->duty_applied;
        o.motor_temp_c[i] = mo[i].t_winding_c;
        o.bell_temp_c[i] = mo[i].t_bell_c;
        o.esc_temp_c[i] = e->temp_c;
        o.demag_metric[i] = e->demag_metric;
        o.esc_state[i] = e->state;
        o.esc_fault[i] = e->fault;
        o.esc_telem_frame[i] = e->telemetry_frame16;

        if (!e->armed) all_armed = 0;
        if (e->state == PT_ESC_ST_STARTUP || e->state == PT_ESC_ST_RUN) any_running = 1;
        if (e->state == PT_ESC_ST_DESYNC) any_desync = 1;
        if (e->state == PT_ESC_ST_SIGNAL_LOST) any_signal_lost = 1;
        if (e->fault == PT_FAULT_STALL) any_stall = 1;
        if (e->telemetry_frame16 != 0u) any_telem = 1;
        o.esc_faults_packed |= ((uint32_t)(e->fault & 0x0Fu)) << (4u * i);
        yaw += d->spin_dir[i] * po[i].torque_nm;
    }
    o.vbat_v = bo.v_terminal_v;
    o.ibat_a = bo.i_a;
    o.power_w = bo.p_w;
    o.soc = bo.soc;
    o.cell_v_min = bo.cell_v_min;
    o.cell_temp_c = bo.temp_c;
    o.energy_used_wh = bo.energy_used_wh;
    if (bo.flags & (uint32_t)PT_BAT_FLAG_CUTOFF) flags |= PT_OUT_FLAG_BAT_CUTOFF;

    pt_gyro_torque(w, &ci, o.gyro_torque_nm);
    o.yaw_torque_nm = yaw;

    if (all_armed && n > 0u) flags |= PT_OUT_FLAG_ARMED;
    if (any_running) flags |= PT_OUT_FLAG_ANY_RUNNING;
    if (any_desync) flags |= PT_OUT_FLAG_ANY_DESYNC;
    if (any_signal_lost) flags |= PT_OUT_FLAG_SIGNAL_LOST;
    if (any_telem) flags |= PT_OUT_FLAG_TELEM_ACTIVE;
    if (any_stall) flags |= PT_OUT_FLAG_STALL;
    if (clamped) flags |= PT_OUT_FLAG_CLAMPED;
    o.flags = flags;
    o.err_count = err;

    w->err_count = err;
    w->out = o;
    *out = o;
    w->tick++;
}

/* ---------------- canonical hash ---------------- */
static void h_put_u8(uint8_t* p, size_t* n, uint8_t v) { p[(*n)++] = v; }
static void h_put_u16(uint8_t* p, size_t* n, uint16_t v) {
    p[(*n)++] = (uint8_t)(v & 0xFFu);
    p[(*n)++] = (uint8_t)((v >> 8) & 0xFFu);
}
static void h_put_u32(uint8_t* p, size_t* n, uint32_t v) {
    for (int i = 0; i < 4; i++) p[(*n)++] = (uint8_t)((v >> (8 * i)) & 0xFFu);
}
static void h_put_u64(uint8_t* p, size_t* n, uint64_t v) {
    for (int i = 0; i < 8; i++) p[(*n)++] = (uint8_t)((v >> (8 * i)) & 0xFFu);
}
static void h_put_f32(uint8_t* p, size_t* n, float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    h_put_u32(p, n, u);
}
static void h_put_bytes(uint8_t* p, size_t* n, const uint8_t* src, size_t len) {
    for (size_t i = 0; i < len; i++) p[(*n)++] = src[i];
}

uint64_t pt_hash(const pt_world* w) {
    if (!w || w->magic != PT_WORLD_MAGIC) return 0u;
    uint8_t buf[2048];
    size_t n = 0;
    h_put_u64(buf, &n, (uint64_t)w->tick);
    h_put_f32(buf, &n, w->v_bus_v);
    h_put_f32(buf, &n, w->ibat_a);
    h_put_f32(buf, &n, w->bat.soc);
    h_put_f32(buf, &n, w->bat.v_rc1);
    h_put_f32(buf, &n, w->bat.v_rc2);
    h_put_f32(buf, &n, w->bat.temp_c);
    h_put_f32(buf, &n, w->bat.r_scale);
    h_put_f32(buf, &n, w->bat.ocv_hyst);
    /* T-212: в хеш включены флаги АКБ (отсечка/перегрев/перегруз), burst-бюджет
     * и электрический угол мотора (коггинг) — состояния, влияющие на физику. */
    h_put_u32(buf, &n, w->bat.flags);
    h_put_f32(buf, &n, w->bat_burst_used_s);
    /* A-008 (determinism_spec §4.1/R14): таймеры/флаг отсечки АКБ и err_count. */
    h_put_f32(buf, &n, w->bat.cutoff_timer_s);
    h_put_f32(buf, &n, w->bat.cutoff_recover_s);
    h_put_u8(buf, &n, w->bat.cutoff_active);
    h_put_u32(buf, &n, w->err_count);
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        const pt_motor* m = &w->motor[i];
        h_put_f32(buf, &n, m->omega);
        h_put_f32(buf, &n, m->current_a);
        h_put_f32(buf, &n, m->t_winding_c);
        h_put_f32(buf, &n, m->t_bell_c);
        h_put_f32(buf, &n, m->theta_e);
        const pt_esc* e = &w->esc[i];
        h_put_u8(buf, &n, e->state);
        h_put_u8(buf, &n, e->armed);
        h_put_u8(buf, &n, e->fault);
        h_put_u8(buf, &n, e->reverse);
        h_put_u16(buf, &n, e->throttle_cmd);
        h_put_f32(buf, &n, e->duty_applied);
        h_put_u32(buf, &n, e->dither_acc);
        h_put_f32(buf, &n, e->t_state_s);
        h_put_f32(buf, &n, e->t_since_frame_s);
        h_put_f32(buf, &n, e->t_arm_zero_s);
        h_put_u8(buf, &n, e->startup_attempts);
        h_put_u8(buf, &n, e->desync_count);
        h_put_f32(buf, &n, e->demag_metric);
        h_put_u8(buf, &n, e->demag_cut);
        h_put_f32(buf, &n, e->temp_c);
        h_put_u16(buf, &n, e->telemetry_field12);
        /* A-008: цель скважности, состояние DShot-команд, мутируемые
         * DShot-командами поля desc и фаза EDT — от них зависит будущее. */
        h_put_f32(buf, &n, e->duty_target);
        h_put_u16(buf, &n, e->last_cmd);
        h_put_u32(buf, &n, e->cmd_repeat);
        h_put_u8(buf, &n, e->desc.direction);
        h_put_u8(buf, &n, e->desc.edt_enable);
        h_put_u8(buf, &n, e->desc.bidirectional_telemetry);
        h_put_u8(buf, &n, e->edt_phase);
        /* T-002-esc_simulation_bluejay: приватные настройки/состояние Bluejay;
         * очередь событий — выход, в хеш не входит (не зависит от вычитывания). */
        const pt_esc_ext* x = &w->esc_ext[i];
        const pt_esc_cfg* c = &x->cfg;
        h_put_u8(buf, &n, c->startup_power_min);
        h_put_u8(buf, &n, c->startup_power_max);
        h_put_u8(buf, &n, c->commutation_timing);
        h_put_u8(buf, &n, c->demag_compensation);
        h_put_u8(buf, &n, c->direction);
        h_put_u8(buf, &n, c->pwm_khz);
        h_put_u8(buf, &n, c->rpm_power_slope);
        h_put_u8(buf, &n, c->braking_strength);
        h_put_u8(buf, &n, c->brake_on_stop);
        h_put_u8(buf, &n, c->temperature_protection);
        h_put_u8(buf, &n, c->beep_strength);
        h_put_u8(buf, &n, c->beacon_strength);
        h_put_u8(buf, &n, c->beacon_delay);
        h_put_u8(buf, &n, c->power_rating);
        h_put_u8(buf, &n, c->safety_arm_edt);
        h_put_u8(buf, &n, c->led_control);
        h_put_u8(buf, &n, c->startup_beep);
        h_put_u8(buf, &n, c->mcu_class);
        h_put_u16(buf, &n, c->startup_melody_wait_ms);
        h_put_u8(buf, &n, c->startup_melody_len);
        h_put_bytes(buf, &n, c->startup_melody, PT_ESC_MELODY_SIZE);
        h_put_u8(buf, &n, x->pole_pairs);
        h_put_u8(buf, &n, x->flag_pgm_dir_rev);
        h_put_u8(buf, &n, x->flag_pgm_bidir);
        h_put_u8(buf, &n, x->flag_ext_tele);
        h_put_u8(buf, &n, x->flag_user_reverse);
        h_put_u8(buf, &n, x->flag_startup_phase);
        h_put_u8(buf, &n, x->flag_initial_run_phase);
        h_put_u8(buf, &n, x->flag_motor_started);
        h_put_u8(buf, &n, x->flag_motor_running);
        h_put_u8(buf, &n, x->flag_demag_notify);
        h_put_u8(buf, &n, x->flag_desync_notify);
        h_put_u8(buf, &n, x->flag_stall_notify);
        h_put_u8(buf, &n, x->flag_high_rpm);
        h_put_u8(buf, &n, x->signal_seen);
        h_put_u8(buf, &n, x->glitch_blocked);
        h_put_u8(buf, &n, x->startup_stall_cnt);
        h_put_u8(buf, &n, x->initial_rot_req);
        h_put_u8(buf, &n, x->temp_setpoint);
        h_put_u8(buf, &n, x->pwm_limit_beg);
        h_put_u8(buf, &n, x->pwm_limit_by_rpm);
        h_put_u8(buf, &n, x->pwm_limit);
        h_put_u8(buf, &n, x->demag_metric_u8);
        h_put_u8(buf, &n, x->demag_metric_max_u8);
        h_put_u8(buf, &n, x->demag_cut_pending);
        h_put_u8(buf, &n, x->brake_active);
        h_put_u8(buf, &n, x->brake_dir_change);
        h_put_u8(buf, &n, x->ext_tele_h);
        h_put_u8(buf, &n, x->ext_tele_l);
        h_put_u8(buf, &n, x->ext_tele_pending_valid);
        h_put_f32(buf, &n, x->startup_comm_acc);
        h_put_f32(buf, &n, x->initial_rot_acc);
        h_put_f32(buf, &n, x->retry_wait_s);
        h_put_f32(buf, &n, x->glitch_s);
        h_put_f32(buf, &n, x->demag_comm_acc);
        h_put_f32(buf, &n, x->brake_timer_s);
        h_put_f32(buf, &n, x->sched_tick_acc_s);
        h_put_u32(buf, &n, x->sched_counter);
        h_put_f32(buf, &n, x->beacon_tick_acc_s);
        h_put_u16(buf, &n, x->beacon_timer_x);
        h_put_u32(buf, &n, x->beacon_delay_cnt);
    }
    return mt_xxh64(buf, n, 0u);
}

/* ---------------- T-002: приватный API настроек/событий ESC ---------------- */
int pt_world_apply_esc_cfg(pt_world* w, int esc_index, const pt_esc_cfg* cfg) {
    if (!w || w->magic != PT_WORLD_MAGIC || !cfg || !pt_esc_cfg_valid(cfg)) return -1;
    uint32_t n = w->desc.motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    if (esc_index < -1) return -1;
    if (esc_index >= 0 && (uint32_t)esc_index >= n) return -1;
    for (uint32_t i = 0; i < n; i++) {
        if (esc_index >= 0 && (uint32_t)esc_index != i) continue;
        pt_esc_ext_apply_cfg(&w->esc[i], &w->esc_ext[i], cfg);
        pt_esc_cfg_sync_desc(cfg, &w->desc.esc[i]);
    }
    return 0;
}

int pt_world_get_esc_cfg(const pt_world* w, int esc_index, pt_esc_cfg* cfg) {
    if (!w || w->magic != PT_WORLD_MAGIC || !cfg) return -1;
    uint32_t n = w->desc.motor_count;
    if (n > PT_MAX_MOTORS) n = PT_MAX_MOTORS;
    if (esc_index < 0 || (uint32_t)esc_index >= n) return -1;
    *cfg = w->esc_ext[esc_index].cfg;
    return 0;
}

int pt_world_set_esc_cfg_raw(pt_world* w, int esc_index, const void* cfg, size_t sz) {
    if (!cfg || sz != sizeof(pt_esc_cfg)) return -1;
    pt_esc_cfg c;
    memcpy(&c, cfg, sizeof(c));
    return pt_world_apply_esc_cfg(w, esc_index, &c);
}

int pt_world_get_esc_cfg_raw(const pt_world* w, int esc_index, void* cfg, size_t sz) {
    if (!cfg || sz != sizeof(pt_esc_cfg)) return -1;
    pt_esc_cfg c;
    if (pt_world_get_esc_cfg(w, esc_index, &c) != 0) return -1;
    memcpy(cfg, &c, sizeof(c));
    return 0;
}

int pt_world_poll_esc_event(pt_world* w, pt_esc_event* out) {
    if (!w || w->magic != PT_WORLD_MAGIC || !out) return -1;
    if (w->evq_count == 0u) return 0;
    *out = w->evq[w->evq_head];
    w->evq_head = (w->evq_head + 1u) % PT_WORLD_EVQ_CAP;
    w->evq_count--;
    return 1;
}

int pt_world_poll_esc_event_raw(pt_world* w, void* ev, size_t sz) {
    if (!ev || sz != sizeof(pt_esc_event)) return -1;
    pt_esc_event e;
    int r = pt_world_poll_esc_event(w, &e);
    if (r == 1) memcpy(ev, &e, sizeof(e));
    return r;
}

int pt_world_esc_cfg_default_raw(void* cfg, size_t sz) {
    if (!cfg || sz != sizeof(pt_esc_cfg)) return -1;
    pt_esc_cfg c;
    pt_esc_cfg_default(&c);
    memcpy(cfg, &c, sizeof(c));
    return 0;
}

void pt_world_clear_esc_events(pt_world* w) {
    if (!w || w->magic != PT_WORLD_MAGIC) return;
    w->evq_head = 0u;
    w->evq_tail = 0u;
    w->evq_count = 0u;
    w->evq_dropped = 0u;
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        w->esc_ext[i].evq_head = 0u;
        w->esc_ext[i].evq_tail = 0u;
        w->esc_ext[i].evq_count = 0u;
    }
}

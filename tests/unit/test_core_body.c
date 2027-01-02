/* test_core_body.c — unit-тесты модуля core_body (Stage 1).
 * Покрывает T-PHY-01..10, коллизии, BVH/raycast/overlap, триггеры, хеш/сериализацию,
 * валидацию и замер стоимости cb_step на пустом мире.
 */
#include "mt_api/core_body.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"
#include "cb_internal.h"
#include "mt_xxh64.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

static int fails = 0;
#define CHECK(cond, msg) do { if (!(cond)) { \
    printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__); fails++; } } while (0)
#define CHECK_NEAR(a, b, tol, msg) do { \
    double _a = (double)(a), _b = (double)(b), _t = (double)(tol); \
    double _d = _a - _b; if (_d < 0.0) _d = -_d; \
    if (!(_d <= _t)) { printf("FAIL: %s got=%.9g want=%.9g tol=%.3g\n", \
        msg, _a, _b, _t); fails++; } } while (0)

static double dabs(double x) { return x < 0.0 ? -x : x; }

static mt_quat q_level(void) {
    mt_quat q;
    q.x = 0.5f; q.y = 0.5f; q.z = -0.5f; q.w = 0.5f;
    return q;
}

static cb_desc base_desc(void) {
    cb_desc d;
    memset(&d, 0, sizeof(d));
    /* Betaflight order 0=FR, 1=RL, 2=FL, 3=RR, FRD */
    d.arm_pos_m[0][0] =  0.0813f; d.arm_pos_m[0][1] =  0.0813f; d.arm_pos_m[0][2] = 0.0f;
    d.arm_pos_m[1][0] = -0.0813f; d.arm_pos_m[1][1] = -0.0813f; d.arm_pos_m[1][2] = 0.0f;
    d.arm_pos_m[2][0] =  0.0813f; d.arm_pos_m[2][1] = -0.0813f; d.arm_pos_m[2][2] = 0.0f;
    d.arm_pos_m[3][0] = -0.0813f; d.arm_pos_m[3][1] =  0.0813f; d.arm_pos_m[3][2] = 0.0f;
    d.thrust_axis[0] = 0.0f; d.thrust_axis[1] = 0.0f; d.thrust_axis[2] = -1.0f;
    d.spin_dir[0] = 1.0f; d.spin_dir[1] = -1.0f; d.spin_dir[2] = -1.0f; d.spin_dir[3] = 1.0f;
    d.dry_mass_kg = 0.385f;
    d.battery_mass_kg = 0.215f;
    d.inertia_kgm2[0] = 2.6e-3f;
    d.inertia_kgm2[1] = 2.6e-3f;
    d.inertia_kgm2[2] = 4.4e-3f;
    d.aero_cp_from_cg_m = (mt_vec3){ 0.0f, 0.0f, 0.0f };
    d.drag_area_m2[0] = 0.012f;
    d.drag_area_m2[1] = 0.015f;
    d.drag_area_m2[2] = 0.024f;
    d.k_wash = 0.12f;
    d.k_interference = 0.18f;
    d.propwash_gain = 1.0f;
    d.vrs_gain = 0.25f;
    d.ground_effect_max = 1.35f;
    d.ground_h_min_frac = 0.75f;
    d.gravity_m_s2 = 9.80665f;
    d.rho_kg_m3 = 1.225f;
    d.ground_y_m = 0.0f;
    d.max_speed_m_s = 60.0f;
    d.max_rate_rad_s = 40.0f;
    d.body_radius_m = 0.085f;
    d.body_half_len_m = 0.050f;
    d.prop_radius_m = 0.065f;
    d.prop_hit_radius_m = 0.055f;
    d.collision_mask = CB_COL_STATIC | CB_COL_OBB | CB_COL_PROPS;
    d.crash_energy_j = 6.0f;
    d.prop_crash_energy_j = 1.5f;
    d.crash_time_s = 0.35f;
    d.contact_slop_m = 0.0005f;
    d.contact_baumgarte = 0.2f;
    d.contact_iterations = 8;
    d.auto_respawn = 1;
    return d;
}

static mt_pose pose_make(float x, float y, float z, mt_quat q) {
    mt_pose p;
    memset(&p, 0, sizeof(p));
    p.pos.x = x; p.pos.y = y; p.pos.z = z;
    p.rot = q;
    return p;
}

static uint64_t pose60_hash(const cb_state* st) {
    uint8_t buf[60];
    mt_put_f32le(buf + 0, st->pose.pos.x);
    mt_put_f32le(buf + 4, st->pose.pos.y);
    mt_put_f32le(buf + 8, st->pose.pos.z);
    mt_put_f32le(buf + 12, st->pose.rot.w);
    mt_put_f32le(buf + 16, st->pose.rot.x);
    mt_put_f32le(buf + 20, st->pose.rot.y);
    mt_put_f32le(buf + 24, st->pose.rot.z);
    mt_put_f32le(buf + 28, st->pose.vel.x);
    mt_put_f32le(buf + 32, st->pose.vel.y);
    mt_put_f32le(buf + 36, st->pose.vel.z);
    mt_put_f32le(buf + 40, st->pose.ang_vel.x);
    mt_put_f32le(buf + 44, st->pose.ang_vel.y);
    mt_put_f32le(buf + 48, st->pose.ang_vel.z);
    mt_put_u64le(buf + 52, st->tick);
    return mt_xxh64(buf, 60, 0);
}

static void test_validate(void) {
    cb_desc base = base_desc();
    char err[160];
    CHECK(cb_validate(&base, err, sizeof(err)) == MT_OK, "validate base OK");
    CHECK(err[0] == '\0', "validate base err empty");
    CHECK(cb_validate(NULL, err, sizeof(err)) == MT_ERR_CONFIG, "validate NULL desc");

#define BAD_DESC(stmt, msg) do { \
    cb_desc dd = base; stmt; \
    char ee[160]; ee[0] = 'x'; \
    CHECK(cb_validate(&dd, ee, sizeof(ee)) == MT_ERR_CONFIG, msg); \
    CHECK(ee[0] != '\0' && ee[0] != 'x', msg " has message"); \
} while (0)

    BAD_DESC(dd.dry_mass_kg = 0.0f, "dry mass zero");
    BAD_DESC(dd.battery_mass_kg = -1.0f, "battery negative");
    BAD_DESC(dd.dry_mass_kg = MT_NAN, "dry mass NaN");
    BAD_DESC(dd.inertia_kgm2[0] = 0.0f, "inertia zero");
    BAD_DESC(dd.inertia_kgm2[2] = -1.0f, "inertia negative");
    BAD_DESC(dd.inertia_kgm2[0] = MT_INF, "inertia inf");
    BAD_DESC(dd.inertia_offdiag[0] = 1.0f, "inertia not PD");
    BAD_DESC(dd.thrust_axis[2] = -2.0f, "axis not unit");
    BAD_DESC(dd.arm_pos_m[0][0] = MT_NAN, "arm NaN");
    BAD_DESC(dd.drag_area_m2[1] = 0.0f, "drag zero");
    BAD_DESC(dd.drag_area_m2[2] = -0.01f, "drag negative");
    BAD_DESC(dd.k_wash = -0.1f, "k_wash negative");
    BAD_DESC(dd.k_wash = 2.0f, "k_wash too big");
    BAD_DESC(dd.k_interference = 2.0f, "k_interf big");
    BAD_DESC(dd.propwash_gain = 3.0f, "propwash gain big");
    BAD_DESC(dd.vrs_gain = 0.6f, "vrs gain big");
    BAD_DESC(dd.ground_effect_max = 0.5f, "ge max small");
    BAD_DESC(dd.ground_h_min_frac = 0.0f, "ge h frac zero");
    BAD_DESC(dd.gravity_m_s2 = 0.0f, "gravity zero");
    BAD_DESC(dd.rho_kg_m3 = 0.0f, "rho zero");
    BAD_DESC(dd.max_speed_m_s = 0.0f, "max speed zero");
    BAD_DESC(dd.max_rate_rad_s = 0.0f, "max rate zero");
    BAD_DESC(dd.body_radius_m = 0.0f, "body radius zero");
    BAD_DESC(dd.body_half_len_m = -0.1f, "body half len neg");
    BAD_DESC(dd.prop_radius_m = 0.0f, "prop radius zero");
    BAD_DESC(dd.prop_hit_radius_m = 0.0f, "prop hit radius zero");
    BAD_DESC(dd.collision_mask = 0u, "mask zero");
    BAD_DESC(dd.collision_mask = 0x10u, "mask unknown bit");
    BAD_DESC(dd.crash_energy_j = 0.0f, "crash energy zero");
    BAD_DESC(dd.prop_crash_energy_j = 0.0f, "prop crash zero");
    BAD_DESC(dd.crash_time_s = -1.0f, "crash time negative");
    BAD_DESC(dd.contact_slop_m = -0.001f, "slop negative");
    BAD_DESC(dd.contact_baumgarte = 1.5f, "baumgarte big");
    BAD_DESC(dd.contact_iterations = 0, "iterations zero");
    BAD_DESC(dd.auto_respawn = 2, "auto_respawn bad");
    /* ADR-001-frames-fix §3: duct / prop-guard validation. */
    BAD_DESC(dd.duct_thrust_gain = -0.01f, "duct gain negative");
    BAD_DESC(dd.duct_thrust_gain = 0.6f, "duct gain > 0.5");
    BAD_DESC(dd.duct_thrust_gain = MT_NAN, "duct gain NaN");
    BAD_DESC(dd.duct_thrust_gain = MT_INF, "duct gain Inf");
    BAD_DESC(dd.duct_ref_speed_m_s = -1.0f, "duct ref speed negative");
    BAD_DESC(dd.duct_ref_speed_m_s = MT_NAN, "duct ref speed NaN");
    BAD_DESC(dd.duct_ref_speed_m_s = MT_INF, "duct ref speed Inf");
    BAD_DESC(dd.duct_thrust_gain = 0.1f; dd.duct_ref_speed_m_s = 0.0f,
             "duct gain>0 ref_speed=0");
    BAD_DESC(dd.duct_drag_area_m2[0] = -0.001f, "duct drag negative x");
    BAD_DESC(dd.duct_drag_area_m2[1] = MT_NAN, "duct drag NaN y");
    BAD_DESC(dd.duct_drag_area_m2[2] = MT_INF, "duct drag Inf z");
    BAD_DESC(dd.duct_momentum_drag_k = -0.1f, "duct momentum negative");
    BAD_DESC(dd.duct_momentum_drag_k = 2.5f, "duct momentum > 2");
    BAD_DESC(dd.duct_momentum_drag_k = MT_NAN, "duct momentum NaN");
    BAD_DESC(dd.duct_momentum_drag_k = MT_INF, "duct momentum Inf");
#undef BAD_DESC

    /* Valid duct configurations (boundaries and zero-gain variants). */
    cb_desc v = base;
    v.duct_thrust_gain = 0.5f;
    v.duct_ref_speed_m_s = 0.01f;
    v.duct_drag_area_m2[0] = 0.001f;
    v.duct_drag_area_m2[1] = 0.002f;
    v.duct_drag_area_m2[2] = 0.003f;
    v.duct_momentum_drag_k = 2.0f;
    CHECK(cb_validate(&v, err, sizeof(err)) == MT_OK, "validate duct boundaries OK");
    cb_desc v2 = base;
    v2.duct_ref_speed_m_s = 0.0f;
    v2.duct_drag_area_m2[2] = 0.005f;
    v2.duct_momentum_drag_k = 0.5f;
    CHECK(cb_validate(&v2, err, sizeof(err)) == MT_OK,
          "validate duct drag/momentum with gain=0 OK");
    cb_desc v3 = base;
    v3.duct_ref_speed_m_s = 5.0f; /* gain 0: ref speed allowed nonzero */
    CHECK(cb_validate(&v3, err, sizeof(err)) == MT_OK,
          "validate duct ref_speed with gain=0 OK");
}

/* ---------- ADR-001-frames-fix: duct / prop-guard model ---------- */

typedef struct {
    mt_vec3 F;
    mt_vec3 M;
    float thrust_n0;
    float thrust_eff_n0;
} duct_aero_res;

static duct_aero_res duct_aero_at(const cb_desc* d, mt_vec3 v_frd,
                                  const cb_actuation* act, int rotors) {
    duct_aero_res r;
    memset(&r, 0, sizeof(r));
    mt_quat qid = { 0.0f, 0.0f, 0.0f, 1.0f };
    mt_pose spawn = pose_make(0.0f, 10.0f, 0.0f, qid);
    cb_world* w = cb_create(d, NULL);
    if (!w) return r;
    cb_reset(w, d, &spawn, 1u);
    w->vel = v_frd; /* identity orientation: FRD axes == world axes */
    cb_aero_step(w, act, 1.0f / 8000.0f, rotors, &r.F, &r.M);
    r.thrust_n0 = w->thrust_n[0];
    r.thrust_eff_n0 = w->thrust_eff_n[0];
    cb_destroy(w);
    return r;
}

static void test_duct_model(void) {
    cb_desc base = base_desc();
    base.ground_y_m = -100000.0f; /* ground effect exactly 1 */
    float Tcmd = (base.dry_mass_kg + base.battery_mass_kg) * base.gravity_m_s2 * 0.25f;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = Tcmd;

    /* --- 1/2. thrust gain: at v_ax=0 -> x(1+gain); at |v_ax|>=V0 -> x1;
     *          monotonic decrease between; direction unchanged. --- */
    cb_desc base_thr = base;
    base_thr.drag_area_m2[0] = 0.0f;
    base_thr.drag_area_m2[1] = 0.0f;
    base_thr.drag_area_m2[2] = 0.0f;
    cb_desc d = base_thr;
    d.duct_thrust_gain = 0.10f;
    d.duct_ref_speed_m_s = 5.0f;
    cb_desc d0 = base_thr; /* duct disabled */
    duct_aero_res r0 = duct_aero_at(&d0, (mt_vec3){ 0.0f, 0.0f, 0.0f }, &act, 1);
    duct_aero_res rg = duct_aero_at(&d, (mt_vec3){ 0.0f, 0.0f, 0.0f }, &act, 1);
    float F0 = 4.0f * Tcmd;
    CHECK_NEAR(-r0.F.z, F0, F0 * 1.0e-5f, "duct: disabled hover F matches");
    CHECK_NEAR(-rg.F.z, F0 * 1.10f, F0 * 1.0e-5f, "duct: gain 0.10 at v_ax=0");
    CHECK_NEAR(rg.thrust_n0, Tcmd * 1.10f, Tcmd * 1.0e-5f,
               "duct: thrust_n includes duct gain");
    CHECK_NEAR(rg.thrust_eff_n0, Tcmd * 1.10f, Tcmd * 1.0e-5f,
               "duct: thrust_eff_n includes duct gain");
    CHECK(rg.F.x == 0.0f && rg.F.y == 0.0f && rg.F.z < 0.0f,
          "duct: thrust direction unchanged");
    CHECK(dabs((double)rg.M.x) < 1e-6 && dabs((double)rg.M.y) < 1e-6 &&
          dabs((double)rg.M.z) < 1e-6, "duct: no extra moment");

    /* Sweep along the thrust axis (negative FRD z = climbing, no VRS/propwash). */
    float prev_f = 1.0e9f;
    int mono_ok = 1;
    for (int k = 0; k <= 4; k++) {
        float V = 1.0f * (float)k; /* 0..4 < V0=5 */
        duct_aero_res rr = duct_aero_at(&d, (mt_vec3){ 0.0f, 0.0f, -V }, &act, 1);
        float r = V / 5.0f;
        float expect = 1.10f - 0.10f * (r * r);
        float fmeas = (-rr.F.z) / F0;
        CHECK_NEAR(fmeas, expect, 2.0e-5f, "duct: gain sweep formula");
        if (!(fmeas < prev_f)) mono_ok = 0;
        prev_f = fmeas;
    }
    CHECK(mono_ok, "duct: gain monotonic decrease");

    /* At and above V0 multiplier is exactly 1 (bitwise with disabled desc). */
    duct_aero_res rv0 = duct_aero_at(&d, (mt_vec3){ 0.0f, 0.0f, -5.0f }, &act, 1);
    duct_aero_res rv1 = duct_aero_at(&d, (mt_vec3){ 0.0f, 0.0f, -7.0f }, &act, 1);
    duct_aero_res rb5 = duct_aero_at(&d0, (mt_vec3){ 0.0f, 0.0f, -5.0f }, &act, 1);
    duct_aero_res rb7 = duct_aero_at(&d0, (mt_vec3){ 0.0f, 0.0f, -7.0f }, &act, 1);
    CHECK(rv0.F.z == rb5.F.z && rv0.F.x == rb5.F.x && rv0.F.y == rb5.F.y,
          "duct: |v_ax|=V0 force equals disabled");
    CHECK(rv1.F.z == rb7.F.z && rv1.F.x == rb7.F.x && rv1.F.y == rb7.F.y,
          "duct: |v_ax|>V0 force equals disabled");
    CHECK(rv0.thrust_eff_n0 == rb5.thrust_eff_n0, "duct: V0 thrust_eff == disabled");

    /* Symmetry of |v_ax|: descending with VRS disabled gives same multiplier. */
    cb_desc d_sym = d;
    d_sym.vrs_gain = 0.0f;
    duct_aero_res rup = duct_aero_at(&d_sym, (mt_vec3){ 0.0f, 0.0f, -2.5f }, &act, 1);
    duct_aero_res rdn = duct_aero_at(&d_sym, (mt_vec3){ 0.0f, 0.0f, 2.5f }, &act, 1);
    CHECK_NEAR((-rup.F.z) / F0, (-rdn.F.z) / F0, 1.0e-5f, "duct: |v_ax| symmetric");

    /* gain=0 (with ref_speed 0 or nonzero) leaves forces bitwise unchanged. */
    cb_desc dz0 = base_thr;
    cb_desc dz1 = base_thr;
    dz1.duct_ref_speed_m_s = 12.0f;
    duct_aero_res rz0 = duct_aero_at(&dz0, (mt_vec3){ 0.0f, 0.0f, -2.0f }, &act, 1);
    duct_aero_res rz1 = duct_aero_at(&dz1, (mt_vec3){ 0.0f, 0.0f, -2.0f }, &act, 1);
    CHECK(rz0.F.z == rz1.F.z && rz0.F.x == rz1.F.x && rz0.F.y == rz1.F.y,
          "duct: gain=0 bitwise unchanged with ref_speed");

    /* cb_hash is state-only: same reset hash, different behaviour after step. */
    {
        mt_pose spawn = pose_make(0.0f, 10.0f, 0.0f, q_level());
        cb_desc dd = base_desc();
        dd.ground_y_m = -1000.0f;
        cb_desc dd2 = dd;
        dd2.duct_thrust_gain = 0.10f;
        dd2.duct_ref_speed_m_s = 5.0f;
        cb_world* wa = cb_create(&dd, NULL);
        cb_world* wb = cb_create(&dd2, NULL);
        CHECK(wa && wb, "duct hash create");
        if (wa && wb) {
            cb_reset(wa, &dd, &spawn, 31u);
            cb_reset(wb, &dd2, &spawn, 31u);
            CHECK(cb_hash(wa) == cb_hash(wb), "duct: reset hash independent of duct cfg");
            cb_step(wa, &act, 1.0f / 8000.0f);
            cb_step(wb, &act, 1.0f / 8000.0f);
            CHECK(cb_hash(wa) != cb_hash(wb), "duct: state hash changes with behaviour");
            cb_state sa, sb;
            cb_get_state(wa, &sa);
            cb_get_state(wb, &sb);
            CHECK(sb.thrust_eff_n[0] > sa.thrust_eff_n[0],
                  "duct: behaviour changed (thrust gain)");
            CHECK(sa.pose.vel.x == 0.0f && sb.pose.vel.x == 0.0f &&
                  sa.pose.vel.z == 0.0f && sb.pose.vel.z == 0.0f,
                  "duct: no lateral thrust component");
        }
        cb_destroy(wa);
        cb_destroy(wb);
    }

    /* --- 3. duct_drag_area_m2 adds to drag per axis --- */
    cb_desc ddrag = base;
    ddrag.duct_drag_area_m2[0] = 0.002f;
    ddrag.duct_drag_area_m2[1] = 0.003f;
    ddrag.duct_drag_area_m2[2] = 0.004f;
    const float Vd = 10.0f;
    const float axes_duct[3] = { 0.002f, 0.003f, 0.004f };
    for (int ax = 0; ax < 3; ax++) {
        mt_vec3 v = { 0.0f, 0.0f, 0.0f };
        if (ax == 0) v.x = Vd;
        else if (ax == 1) v.y = Vd;
        else v.z = Vd;
        duct_aero_res rbase = duct_aero_at(&base, v, NULL, 0);
        duct_aero_res rduct = duct_aero_at(&ddrag, v, NULL, 0);
        float drag_base = 0.5f * base.rho_kg_m3 * Vd * base.drag_area_m2[ax] * Vd;
        float drag_duct = 0.5f * base.rho_kg_m3 * Vd *
                          (base.drag_area_m2[ax] + axes_duct[ax]) * Vd;
        float comp_base = ax == 0 ? rbase.F.x : (ax == 1 ? rbase.F.y : rbase.F.z);
        float comp_duct = ax == 0 ? rduct.F.x : (ax == 1 ? rduct.F.y : rduct.F.z);
        CHECK_NEAR(-comp_base, drag_base, drag_base * 1.0e-5f, "duct drag: base axis");
        CHECK_NEAR(-comp_duct, drag_duct, drag_duct * 1.0e-5f, "duct drag: added axis");
        /* other axes remain zero */
        if (ax == 0) {
            CHECK(rduct.F.y == 0.0f && rduct.F.z == 0.0f, "duct drag: x only");
        } else if (ax == 1) {
            CHECK(rduct.F.x == 0.0f && rduct.F.z == 0.0f, "duct drag: y only");
        } else {
            CHECK(rduct.F.x == 0.0f && rduct.F.y == 0.0f, "duct drag: z only");
        }
    }

    /* --- 4. momentum drag: horizontal, proportional to |v_xy|*v_xy, k=0 -> 0 --- */
    cb_desc dk0 = base;
    cb_desc dk = base;
    dk.duct_momentum_drag_k = 0.5f;
    float A_disk = (float)CB_MAX_MOTORS * MT_PI_F * base.prop_radius_m * base.prop_radius_m;
    duct_aero_res rb_h = duct_aero_at(&base, (mt_vec3){ 4.0f, 0.0f, 0.0f }, NULL, 0);
    duct_aero_res rk0_h = duct_aero_at(&dk0, (mt_vec3){ 4.0f, 0.0f, 0.0f }, NULL, 0);
    duct_aero_res rk_h = duct_aero_at(&dk, (mt_vec3){ 4.0f, 0.0f, 0.0f }, NULL, 0);
    CHECK(rb_h.F.x == rk0_h.F.x && rb_h.F.y == rk0_h.F.y && rb_h.F.z == rk0_h.F.z,
          "duct momentum: k=0 bitwise equals base");
    {
        float vx = 4.0f;
        float drag = 0.5f * base.rho_kg_m3 * vx * base.drag_area_m2[0] * vx;
        float mom = 0.5f * base.rho_kg_m3 * A_disk * vx * vx;
        CHECK_NEAR(-rk_h.F.x, drag + mom, (drag + mom) * 1.0e-5f,
                   "duct momentum: force formula x");
        CHECK(rk_h.F.x < 0.0f && rk_h.F.y == 0.0f && rk_h.F.z == 0.0f,
               "duct momentum: opposite velocity, horizontal only");
    }
    /* quadratic in speed: delta(2*V)/delta(V) = 4 */
    duct_aero_res rk2 = duct_aero_at(&dk, (mt_vec3){ 2.0f, 0.0f, 0.0f }, NULL, 0);
    duct_aero_res rk4 = duct_aero_at(&dk, (mt_vec3){ 4.0f, 0.0f, 0.0f }, NULL, 0);
    duct_aero_res rb2 = duct_aero_at(&base, (mt_vec3){ 2.0f, 0.0f, 0.0f }, NULL, 0);
    duct_aero_res rb4 = duct_aero_at(&base, (mt_vec3){ 4.0f, 0.0f, 0.0f }, NULL, 0);
    float d2 = rk2.F.x - rb2.F.x;
    float d4 = rk4.F.x - rb4.F.x;
    CHECK(d2 < 0.0f && d4 < 0.0f, "duct momentum: extra drag negative");
    CHECK_NEAR(d4 / d2, 4.0f, 1.0e-4f, "duct momentum: quadratic in speed");
    /* diagonal horizontal flow */
    duct_aero_res rkd = duct_aero_at(&dk, (mt_vec3){ 3.0f, 4.0f, 0.0f }, NULL, 0);
    {
        float vx = 3.0f, vy = 4.0f, vxy = 5.0f;
        float drag_x = 0.5f * base.rho_kg_m3 * vxy * base.drag_area_m2[0] * vx;
        float mom_x = 0.5f * base.rho_kg_m3 * A_disk * vxy * vx;
        float drag_y = 0.5f * base.rho_kg_m3 * vxy * base.drag_area_m2[1] * vy;
        float mom_y = 0.5f * base.rho_kg_m3 * A_disk * vxy * vy;
        CHECK_NEAR(-rkd.F.x, drag_x + mom_x, (drag_x + mom_x) * 1.0e-5f,
                   "duct momentum: diagonal x");
        CHECK_NEAR(-rkd.F.y, drag_y + mom_y, (drag_y + mom_y) * 1.0e-5f,
                   "duct momentum: diagonal y");
        CHECK(rkd.F.z == 0.0f, "duct momentum: no vertical component");
    }
    /* vertical-only flow: momentum drag is zero (no x/y components) */
    duct_aero_res rkv = duct_aero_at(&dk, (mt_vec3){ 0.0f, 0.0f, 4.0f }, NULL, 0);
    duct_aero_res rbv = duct_aero_at(&base, (mt_vec3){ 0.0f, 0.0f, 4.0f }, NULL, 0);
    CHECK(rkv.F.x == rbv.F.x && rkv.F.y == rbv.F.y && rkv.F.z == rbv.F.z,
          "duct momentum: vertical flow unchanged");
    /* zero horizontal speed: momentum term zero */
    duct_aero_res rzero = duct_aero_at(&dk, (mt_vec3){ 0.0f, 0.0f, 0.0f }, NULL, 0);
    CHECK(rzero.F.x == 0.0f && rzero.F.y == 0.0f && rzero.F.z == 0.0f,
          "duct momentum: zero at rest");
}

static void test_free_fall(void) {
    cb_desc d = base_desc();
    d.drag_area_m2[0] = 0.0f; d.drag_area_m2[1] = 0.0f; d.drag_area_m2[2] = 0.0f;
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 0.0f, 0.0f, (mt_quat){ 0.0f, 0.0f, 0.0f, 1.0f });
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "freefall create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 123u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    float dt = 1.0f / 8000.0f;
    uint64_t h100 = 0, h1000 = 0, h8000 = 0;
    for (int t = 1; t <= 8000; t++) {
        cb_step_wrench(w, &wr, dt);
        if (t == 100 || t == 1000 || t == 8000) {
            cb_state st;
            cb_get_state(w, &st);
            uint64_t h = pose60_hash(&st);
            if (t == 100) h100 = h;
            else if (t == 1000) h1000 = h;
            else h8000 = h;
        }
    }
    cb_state st;
    cb_get_state(w, &st);
    CHECK_NEAR(st.pose.vel.y, -9.80665f, 1.0e-4 * 9.80665, "T-PHY-01 v.y 1s");
    CHECK_NEAR(st.pose.pos.y, -4.9033f, 2.5e-4 * 4.9033, "T-PHY-01 p.y 1s (semi-implicit)");
    CHECK_NEAR(st.pose.vel.x, 0.0f, 1e-7, "freefall v.x zero");
    CHECK_NEAR(st.pose.pos.x, 0.0f, 1e-7, "freefall p.x zero");
    CHECK(h100 == 0xF06EC5DBE7E62C13ULL, "free fall trajectory hash tick 100");
    CHECK(h1000 == 0x4254AB01DB586456ULL, "free fall trajectory hash tick 1000");
    CHECK(h8000 == 0xA7722B724A049FFCULL, "free fall trajectory hash tick 8000");
    printf("  free_fall dt125us final hash = 0x%016llX\n",
           (unsigned long long)h8000);

    /* dt = 1/4000 (250 us), 8000 ticks */
    cb_reset(w, &d, &spawn, 123u);
    float dt2 = 1.0f / 4000.0f;
    for (int t = 1; t <= 8000; t++) cb_step_wrench(w, &wr, dt2);
    cb_get_state(w, &st);
    uint64_t h2 = pose60_hash(&st);
    CHECK(h2 == 0xBA893F477E7CBEABULL, "free fall dt250us final hash");
    printf("  free_fall dt250us final hash = 0x%016llX\n", (unsigned long long)h2);
    cb_destroy(w);
}

static void test_terminal_velocity(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 500.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "terminal create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 1u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    float dt = 1.0f / 8000.0f;
    for (int t = 0; t < 48000; t++) cb_step_wrench(w, &wr, dt);
    cb_state st;
    cb_get_state(w, &st);
    float speed = mt_vec3_len(st.pose.vel);
    printf("  T-PHY-02 terminal speed = %.4f m/s\n", (double)speed);
    CHECK(speed > 19.0f && speed < 21.0f, "T-PHY-02 terminal speed 20 +/-5%");
    cb_destroy(w);
}

static void test_hover(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "hover create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 7u);
    {
        cb_airflow af;
        memset(&af, 0, sizeof(af));
        uint64_t h0 = cb_hash(w);
        cb_airflow_sample(w, &af);
        CHECK(cb_hash(w) == h0, "airflow_sample const");
        CHECK_NEAR(af.rho_kg_m3, d.rho_kg_m3, 1e-6f, "airflow sample rho");
        CHECK_NEAR(af.v_ax_m_s[0], 0.0f, 1e-6f, "airflow sample v_ax rest");
        CHECK_NEAR(af.v_inplane_frd[0].x, 0.0f, 1e-6f, "airflow sample inplane");
    }
    float T = (d.dry_mass_kg + d.battery_mass_kg) * d.gravity_m_s2 * 0.25f;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    float dt = 1.0f / 8000.0f;
    for (int t = 0; t < 80000; t++) cb_step(w, &act, dt);
    cb_state st;
    cb_get_state(w, &st);
    float vlen = mt_vec3_len(st.pose.vel);
    float wlen = mt_vec3_len(st.omega_frd);
    printf("  T-PHY-03 hover 10s: |v|=%.3e |w|=%.3e dy=%.3e\n",
           (double)vlen, (double)wlen, (double)(st.pose.pos.y - 100.0f));
    CHECK(vlen < 1.0e-4f, "T-PHY-03 hover |v| small");
    CHECK(wlen < 1.0e-6f, "T-PHY-03 hover |omega| small");
    CHECK_NEAR(st.pose.pos.y, 100.0f, 1.0e-3f, "T-PHY-03 hover height");
    CHECK_NEAR(st.accel_frd.z, -9.80665f, 1.0e-3f, "hover specific force z");
    cb_destroy(w);
}

static void test_moment_inertia(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "moment create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 2u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    wr.torque_frd_nm = (mt_vec3){ 0.1f, 0.0f, 0.0f };
    float dt = 1.0f / 8000.0f;
    int N = 1000;
    for (int t = 0; t < N; t++) cb_step_wrench(w, &wr, dt);
    cb_state st;
    cb_get_state(w, &st);
    float elapsed = dt * (float)N;
    float wdot = st.omega_frd.x / elapsed;
    float expected = 0.1f / d.inertia_kgm2[0];
    printf("  T-PHY-04 wdot=%.6f expected=%.6f rel=%.3e\n",
           (double)wdot, (double)expected,
           (double)dabs((wdot - expected) / expected));
    CHECK_NEAR(wdot, expected, 1.0e-5f * expected, "T-PHY-04 Mx/Ixx");
    CHECK_NEAR(st.omega_frd.y, 0.0f, 1e-6f, "T-PHY-04 wy zero");
    CHECK_NEAR(st.omega_frd.z, 0.0f, 1e-6f, "T-PHY-04 wz zero");
    cb_destroy(w);
}

static void test_quat_norm(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -100000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "quat create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 3u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    /* Mx = Ixx * 20 rad/s^2 -> 20 rad/s in 1 s */
    wr.torque_frd_nm = (mt_vec3){ 20.0f * d.inertia_kgm2[0], 0.0f, 0.0f };
    float dt = 1.0f / 8000.0f;
    for (int t = 0; t < 8000; t++) cb_step_wrench(w, &wr, dt);
    memset(&wr, 0, sizeof(wr));
    float max_err = 0.0f;
    for (int t = 0; t < 80000; t++) {
        cb_step_wrench(w, &wr, dt);
        cb_state st;
        cb_get_state(w, &st);
        float n = mt_quat_norm(st.pose.rot);
        float e = mt_fabsf(n - 1.0f);
        if (e > max_err) max_err = e;
    }
    cb_state st;
    cb_get_state(w, &st);
    float n = mt_quat_norm(st.pose.rot);
    printf("  T-PHY-05 |omega|=%.3f norm_err_max=%.3e final=%.3e\n",
           (double)mt_vec3_len(st.omega_frd), (double)max_err, (double)(n - 1.0f));
    CHECK(mt_vec3_len(st.omega_frd) > 18.0f, "T-PHY-05 omega spin up");
    CHECK(mt_fabsf(n - 1.0f) < 1.0e-6f, "T-PHY-05 quat norm final");
    CHECK(max_err < 1.0e-5f, "T-PHY-05 quat norm during");
    CHECK(st.nan_count == 0, "T-PHY-05 no NaN");
    cb_destroy(w);
}

static void test_ground_effect(void) {
    cb_desc d = base_desc();
    d.collision_mask = CB_COL_PROPS; /* avoid ground contact at h=R */
    float R = d.prop_radius_m;
    mt_pose spawn = pose_make(0.0f, R, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "GE create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 4u);
    float T = (d.dry_mass_kg + d.battery_mass_kg) * d.gravity_m_s2 * 0.25f;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    float dt = 1.0f / 8000.0f;
    cb_step(w, &act, dt);
    cb_state st;
    cb_get_state(w, &st);
    float ratio = st.thrust_eff_n[0] / st.thrust_n[0];
    printf("  T-PHY-06 GE h=R ratio=%.6f (expect 1.066667) flag=%u\n",
           (double)ratio, (unsigned)(st.flags & CB_FLAG_GROUND_EFF));
    CHECK_NEAR(ratio, 1.0666667f, 0.02f * 1.0666667f, "T-PHY-06 GE ratio");
    CHECK((st.flags & CB_FLAG_GROUND_EFF) != 0u, "T-PHY-06 GE flag");
    cb_destroy(w);
}

static void test_vrs(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    d.drag_area_m2[0] = 0.0f; d.drag_area_m2[1] = 0.0f; d.drag_area_m2[2] = 0.0f;
    mt_pose spawn = pose_make(0.0f, 1000.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "VRS create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 5u);
    float m = d.dry_mass_kg + d.battery_mass_kg;
    float T = m * d.gravity_m_s2 * 0.25f;
    float rho = d.rho_kg_m3;
    float A = MT_PI_F * d.prop_radius_m * d.prop_radius_m;
    float v_h = mt_sqrt(T / (2.0f * rho * A));
    float target = 1.1f * v_h;
    float dt = 1.0f / 8000.0f;
    /* one wrench step to set descending velocity target */
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    float accel_needed = target / dt - d.gravity_m_s2;
    float Fz = m * accel_needed; /* FRD +z is down for q_level */
    wr.force_frd_n = (mt_vec3){ 0.0f, 0.0f, Fz };
    cb_step_wrench(w, &wr, dt);
    cb_state st;
    cb_get_state(w, &st);
    float vdown_actual = -st.pose.vel.y;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    cb_step(w, &act, dt);
    cb_get_state(w, &st);
    float ratio = st.thrust_eff_n[0] / st.thrust_n[0];
    float r = vdown_actual / v_h;
    float dr = (r - 1.1f) / 0.45f;
    float expect = 1.0f - 0.25f * mt_exp(-(dr * dr));
    printf("  T-PHY-07 VRS v_down=%.3f v_h=%.3f r=%.4f ratio=%.5f expect=%.5f\n",
           (double)vdown_actual, (double)v_h, (double)r, (double)ratio, (double)expect);
    CHECK_NEAR(ratio, expect, 1.0e-3f, "T-PHY-07 VRS formula");
    CHECK_NEAR(ratio, 0.75f, 0.01f, "T-PHY-07 VRS ~0.75 at r=1.1");
    CHECK((st.flags & CB_FLAG_VRS_ON) != 0u, "T-PHY-07 VRS flag");
    cb_destroy(w);
}

static void test_propwash(void) {
    cb_desc d = base_desc();
    d.vrs_gain = 0.0f;
    d.ground_y_m = 0.0f;
    d.collision_mask = CB_COL_PROPS; /* no ground contacts */
    mt_pose spawn = pose_make(0.0f, 0.5f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "propwash create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 6u);
    float m = d.dry_mass_kg + d.battery_mass_kg;
    float T = m * d.gravity_m_s2 * 0.25f;
    float dt = 1.0f / 8000.0f;
    cb_env env;
    memset(&env, 0, sizeof(env));
    env.wind_world_m_s = (mt_vec3){ 0.0f, 8.0f, 0.0f }; /* upward wind => down-relative flow */
    env.h_ref_m = 0.5f;
    env.sigma_scale = 1.0f;
    env.length_scale = 1.0f;
    cb_set_env(w, &env);
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    double sum = 0.0, sum2 = 0.0;
    int cnt = 0;
    for (int t = 0; t < 2000; t++) {
        cb_step(w, &act, dt);
        if (t < 50) continue;
        cb_state st;
        cb_get_state(w, &st);
        double ratio = (double)st.thrust_eff_n[0] / (double)st.thrust_n[0];
        sum += ratio;
        sum2 += ratio * ratio;
        cnt++;
    }
    double mean = sum / (double)cnt;
    double var = sum2 / (double)cnt - mean * mean;
    double sdev = (var > 0.0) ? (double)mt_sqrt((float)var) : 0.0;
    double rel = sdev / mean;
    printf("  T-PHY-08 propwash sigma/mean=%.4f mean_ratio=%.4f\n", rel, mean);
    CHECK(rel >= 0.05 && rel <= 0.12, "T-PHY-08 propwash sigma/T in [0.05,0.12]");
    cb_destroy(w);
}

static void test_impact(void) {
    cb_desc d = base_desc();
    d.auto_respawn = 0;
    d.collision_mask = CB_COL_STATIC;
    float R = d.body_radius_m;
    float m = d.dry_mass_kg + d.battery_mass_kg;
    /* drop so that impact speed ~6 m/s: h = R + v^2/(2g) */
    float h6 = R + 36.0f / (2.0f * d.gravity_m_s2);
    mt_pose spawn = pose_make(0.0f, h6, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "impact create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 9u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    float dt = 1.0f / 8000.0f;
    int crashed_tick = -1;
    for (int t = 1; t <= 6000; t++) {
        cb_step_wrench(w, &wr, dt);
        if (cb_is_crashed(w) && crashed_tick < 0) crashed_tick = t;
    }
    cb_state st;
    cb_get_state(w, &st);
    float E_expect = 0.5f * m * 36.0f;
    printf("  T-PHY-09 impact E=%.3f J (expect ~%.1f) crashed=%d tick=%d flags=%u\n",
           (double)st.impact_energy_j, (double)E_expect, cb_is_crashed(w),
           crashed_tick, (unsigned)st.flags);
    CHECK(cb_is_crashed(w) == 1, "T-PHY-09 6 m/s crash");
    CHECK(st.flags & CB_FLAG_CRASHED, "T-PHY-09 CRASHED flag");
    CHECK(st.impact_energy_j > 8.5f && st.impact_energy_j < 12.0f, "T-PHY-09 E ~10.8 J");
    cb_destroy(w);

    /* 3 m/s impact should not crash */
    float h3 = R + 9.0f / (2.0f * d.gravity_m_s2);
    mt_pose spawn2 = pose_make(0.0f, h3, 0.0f, q_level());
    cb_world* w2 = cb_create(&d, NULL);
    CHECK(w2 != NULL, "soft impact create");
    if (!w2) return;
    cb_reset(w2, &d, &spawn2, 9u);
    for (int t = 1; t <= 6000; t++) cb_step_wrench(w2, &wr, dt);
    cb_state st2;
    cb_get_state(w2, &st2);
    printf("  T-PHY-09 soft impact E=%.3f J crashed=%d\n",
           (double)st2.impact_energy_j, cb_is_crashed(w2));
    CHECK(cb_is_crashed(w2) == 0, "T-PHY-09 3 m/s no crash");
    CHECK(st2.impact_energy_j > 1.5f && st2.impact_energy_j < 4.0f,
          "T-PHY-09 soft E ~2.7 J");
    CHECK(st2.contact_flags & CB_CONTACT_BODY, "soft contact BODY flag");
    CHECK(st2.contact_flags & CB_CONTACT_GROUND, "soft contact GROUND flag");
    cb_destroy(w2);
}

static uint32_t test_lcg(uint32_t* st) {
    *st = *st * 1664525u + 1013904223u;
    return *st;
}
static float test_randf(uint32_t* st, float lo, float hi) {
    uint32_t u = test_lcg(st) >> 8;
    float t = (float)u * (1.0f / 16777216.0f);
    return lo + (hi - lo) * t;
}

static void test_stress_100k(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -100000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* w1 = cb_create(&d, NULL);
    cb_world* w2 = cb_create(&d, NULL);
    CHECK(w1 && w2, "stress create");
    if (!w1 || !w2) { cb_destroy(w1); cb_destroy(w2); return; }
    cb_reset(w1, &d, &spawn, 42u);
    cb_reset(w2, &d, &spawn, 42u);
    uint32_t rng1 = 0x12345678u, rng2 = 0x12345678u;
    float dt = 1.0f / 8000.0f;
    int bad = 0;
    uint64_t last_h = 0;
    for (int t = 1; t <= 100000; t++) {
        cb_ext_wrench wr;
        wr.force_frd_n.x = test_randf(&rng1, -20.0f, 20.0f);
        wr.force_frd_n.y = test_randf(&rng1, -20.0f, 20.0f);
        wr.force_frd_n.z = test_randf(&rng1, -20.0f, 20.0f);
        wr.torque_frd_nm.x = test_randf(&rng1, -0.5f, 0.5f);
        wr.torque_frd_nm.y = test_randf(&rng1, -0.5f, 0.5f);
        wr.torque_frd_nm.z = test_randf(&rng1, -0.5f, 0.5f);
        cb_step_wrench(w1, &wr, dt);
        cb_ext_wrench wr2;
        wr2.force_frd_n.x = test_randf(&rng2, -20.0f, 20.0f);
        wr2.force_frd_n.y = test_randf(&rng2, -20.0f, 20.0f);
        wr2.force_frd_n.z = test_randf(&rng2, -20.0f, 20.0f);
        wr2.torque_frd_nm.x = test_randf(&rng2, -0.5f, 0.5f);
        wr2.torque_frd_nm.y = test_randf(&rng2, -0.5f, 0.5f);
        wr2.torque_frd_nm.z = test_randf(&rng2, -0.5f, 0.5f);
        cb_step_wrench(w2, &wr2, dt);
        if ((t % 1000) == 0) {
            cb_state st;
            cb_get_state(w1, &st);
            if (!mt_is_finite(st.pose.pos.x) || !mt_is_finite(st.pose.pos.y) ||
                !mt_is_finite(st.pose.vel.y) || !mt_is_finite(st.omega_frd.x)) bad++;
            if (mt_vec3_len(st.pose.vel) > 60.001f) bad++;
            if (st.nan_count != 0) bad++;
            if (cb_hash(w1) != cb_hash(w2)) bad++;
            last_h = cb_hash(w1);
        }
    }
    cb_state st;
    cb_get_state(w1, &st);
    float vlen = mt_vec3_len(st.pose.vel);
    printf("  T-PHY-10 stress 100k: nan=%d |v|=%.3f last_hash=0x%016llX bad=%d\n",
           st.nan_count, (double)vlen, (unsigned long long)last_h, bad);
    CHECK(st.nan_count == 0, "T-PHY-10 nan_count zero");
    CHECK(vlen <= 60.001f, "T-PHY-10 speed clamp");
    CHECK(bad == 0, "T-PHY-10 stress determinism/finiteness");
    cb_destroy(w1);
    cb_destroy(w2);
}

static void test_geometry_queries(void) {
    cb_desc d = base_desc();
    cb_world* ww = cb_create(&d, NULL);
    CHECK(ww != NULL, "geom create");
    if (!ww) return;
    cb_material mats[2];
    memset(mats, 0, sizeof(mats));
    mats[0].friction = 0.45f; mats[0].restitution = 0.35f; mats[0].crash_scale = 1.0f;
    mats[1].friction = 0.60f; mats[1].restitution = 0.15f; mats[1].crash_scale = 1.2f;
    CHECK(cb_world_set_materials(ww, mats, 2u) == MT_OK, "set materials");
    CHECK(cb_world_set_materials(ww, mats, 0u) == MT_ERR_CONFIG, "materials count 0");
    cb_material badm[1];
    memset(badm, 0, sizeof(badm));
    badm[0].friction = 2.0f; badm[0].restitution = 0.1f; badm[0].crash_scale = 1.0f;
    CHECK(cb_world_set_materials(ww, badm, 1u) == MT_ERR_CONFIG, "bad material");

    /* vertical wall at x=1, quad y in [-1,1], z in [-1,1] */
    float verts[] = {
        1.0f, -1.0f, -1.0f,
        1.0f,  1.0f, -1.0f,
        1.0f,  1.0f,  1.0f,
        1.0f, -1.0f,  1.0f
    };
    uint32_t idx[] = { 0u, 1u, 2u, 0u, 2u, 3u };
    cb_mesh_desc mesh;
    memset(&mesh, 0, sizeof(mesh));
    mesh.verts_xyz = verts;
    mesh.indices = idx;
    mesh.vert_count = 4u;
    mesh.tri_count = 2u;
    mesh.material_id = 1u;
    CHECK(cb_world_add_mesh(ww, &mesh) == MT_OK, "add wall mesh");
    /* bad meshes */
    cb_mesh_desc bm = mesh;
    bm.indices = (uint32_t[]){ 0u, 1u, 9u };
    CHECK(cb_world_add_mesh(ww, &bm) == MT_ERR_CONFIG, "mesh bad index");
    bm = mesh;
    bm.material_id = 5u;
    CHECK(cb_world_add_mesh(ww, &bm) == MT_ERR_CONFIG, "mesh bad material");
    bm = mesh;
    float badverts[12];
    memcpy(badverts, verts, sizeof(verts));
    badverts[0] = MT_NAN;
    bm.verts_xyz = badverts;
    CHECK(cb_world_add_mesh(ww, &bm) == MT_ERR_CONFIG, "mesh NaN vertex");

    cb_obb_desc od;
    memset(&od, 0, sizeof(od));
    od.center = (mt_vec3){ 2.0f, 0.0f, 0.0f };
    mt_quat_identity(&od.rot);
    od.half_extents = (mt_vec3){ 0.5f, 1.0f, 1.0f };
    od.material_id = 1u;
    od.flags = CB_OBB_KINEMATIC;
    od.mass_kg = 10.0f;
    uint32_t oi = 99u;
    CHECK(cb_world_add_obb(ww, &od, &oi) == MT_OK && oi == 0u, "add obb");
    od.center = (mt_vec3){ -2.0f, 0.0f, 0.0f };
    od.flags = CB_OBB_STATIC;
    od.mass_kg = 0.0f;
    uint32_t oi2 = 99u;
    CHECK(cb_world_add_obb(ww, &od, &oi2) == MT_OK && oi2 == 1u, "add static obb");

    cb_trigger_desc td;
    memset(&td, 0, sizeof(td));
    td.id = 100u; td.kind = 0u; td.is_checkpoint = 0u;
    td.center = (mt_vec3){ 0.0f, 0.0f, -5.0f };
    td.normal = (mt_vec3){ 0.0f, 0.0f, -1.0f };
    td.half_extents = (mt_vec3){ 1.0f, 1.0f, 0.02f };
    mt_quat_identity(&td.rot);
    uint32_t ti = 99u;
    CHECK(cb_world_add_trigger(ww, &td, &ti) == MT_OK && ti == 0u, "add trigger");
    td.id = 101u; td.is_checkpoint = 1u;
    td.center = (mt_vec3){ 0.0f, 0.0f, -10.0f };
    td.half_extents = (mt_vec3){ 2.0f, 2.0f, 0.02f };
    CHECK(cb_world_add_trigger(ww, &td, &ti) == MT_OK && ti == 1u,
          "add checkpoint trigger");
    /* invalid trigger */
    td.normal = (mt_vec3){ 0.0f, 0.0f, 0.0f };
    CHECK(cb_world_add_trigger(ww, &td, &ti) == MT_ERR_CONFIG, "trigger zero normal");

    CHECK(cb_world_finalize(ww) == MT_OK, "finalize");
    CHECK(cb_world_add_mesh(ww, &mesh) == MT_ERR_CONFIG, "add after finalize");

    float t = -1.0f;
    mt_vec3 n = { 0, 0, 0 };
    uint16_t mat = 99u;
    int hit = cb_raycast(ww, (mt_vec3){ 0.0f, 0.5f, 0.0f },
                         (mt_vec3){ 0.0f, -1.0f, 0.0f }, 5.0f, &t, &n, &mat);
    CHECK(hit == 1 && dabs((double)t - 0.5) < 1e-4, "ray ground hit");
    CHECK(n.y > 0.999f && mat == 0u, "ray ground normal/mat");

    hit = cb_raycast(ww, (mt_vec3){ 0.0f, 0.0f, 0.0f },
                     (mt_vec3){ 1.0f, 0.0f, 0.0f }, 5.0f, &t, &n, &mat);
    CHECK(hit == 1 && dabs((double)t - 1.0) < 1e-4, "ray wall hit t=1");
    CHECK(n.x < -0.999f && mat == 1u, "ray wall normal/material");
    hit = cb_raycast(ww, (mt_vec3){ 0.0f, 0.0f, 0.0f },
                     (mt_vec3){ 1.0f, 0.0f, 0.0f }, 0.5f, &t, &n, &mat);
    CHECK(hit == 0, "ray max_dist rejects");
    hit = cb_raycast(ww, (mt_vec3){ 1.2f, 0.0f, 0.0f },
                     (mt_vec3){ 1.0f, 0.0f, 0.0f }, 5.0f, &t, &n, &mat);
    CHECK(hit == 1 && dabs((double)t - 0.3) < 1e-4, "ray obb hit t=0.3");
    CHECK(n.x < -0.999f && mat == 1u, "ray obb normal/material");
    hit = cb_raycast(ww, (mt_vec3){ 0.0f, 0.0f, 0.0f },
                     (mt_vec3){ 0.0f, 0.0f, -1.0f }, 0.1f, &t, &n, &mat);
    CHECK(hit == 0, "ray miss");

    CHECK(cb_overlap_sphere(ww, (mt_vec3){ 0.95f, 0.0f, 0.0f }, 0.1f) == 1,
          "overlap wall sphere");
    CHECK(cb_overlap_sphere(ww, (mt_vec3){ 0.0f, 0.05f, 0.0f }, 0.1f) == 1,
          "overlap ground sphere");
    CHECK(cb_overlap_sphere(ww, (mt_vec3){ 2.0f, 0.0f, 0.0f }, 0.1f) == 1,
          "overlap inside obb");
    CHECK(cb_overlap_sphere(ww, (mt_vec3){ -0.5f, 2.0f, 0.0f }, 0.1f) == 0,
          "overlap miss");

    /* move kinematic OBB */
    CHECK(cb_world_move_obb(ww, 1u, (mt_vec3){ -2.0f, 0.0f, 0.0f },
                            (mt_quat){ 0, 0, 0, 1 }) == MT_ERR_CONFIG,
          "move static obb rejected");
    CHECK(cb_world_move_obb(ww, 0u, (mt_vec3){ 4.0f, 0.0f, 0.0f },
                            (mt_quat){ 0, 0, 0, 1 }) == MT_OK, "move kinematic obb");
    hit = cb_raycast(ww, (mt_vec3){ 1.2f, 0.0f, 0.0f },
                     (mt_vec3){ 1.0f, 0.0f, 0.0f }, 5.0f, &t, &n, &mat);
    CHECK(hit == 1 && dabs((double)t - 2.3) < 1e-4, "ray moved obb t=2.3");

    /* trigger crossing with swept segment at ~60 m/s */
    mt_pose spawn = pose_make(0.0f, 0.0f, -4.996f, (mt_quat){ 0, 0, 0, 1 });
    cb_reset(ww, &d, &spawn, 11u);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    float Fz = -(0.6f * 60.0f / (1.0f / 8000.0f));
    wr.force_frd_n = (mt_vec3){ 0.0f, 0.0f, Fz };
    cb_step_wrench(ww, &wr, 1.0f / 8000.0f);
    cb_trigger_hit hits[4];
    uint32_t nh = cb_trigger_poll(ww, hits, 4u);
    cb_state st;
    cb_get_state(ww, &st);
    CHECK(nh == 1u, "trigger exactly one hit");
    if (nh >= 1u) {
        CHECK(hits[0].trigger_id == 100u, "trigger id");
        CHECK((hits[0].flags & 1u) != 0u, "trigger forward flag");
        CHECK(hits[0].t_cross >= 0.0f && hits[0].t_cross <= 1.0f, "trigger t_cross");
        CHECK(dabs((double)hits[0].point_world.z + 5.0) < 1e-3, "trigger point z");
    }
    CHECK((st.contact_flags & CB_CONTACT_TRIGGER) != 0u, "trigger contact flag");
    CHECK(cb_trigger_poll(ww, hits, 4u) == 0u, "trigger poll clears");

    /* crossing checkpoint trigger updates checkpoint */
    mt_pose spawn_ck = pose_make(0.0f, 0.0f, -9.996f, (mt_quat){ 0, 0, 0, 1 });
    cb_reset(ww, &d, &spawn_ck, 12u);
    cb_step_wrench(ww, &wr, 1.0f / 8000.0f);
    nh = cb_trigger_poll(ww, hits, 4u);
    CHECK(nh == 1u && hits[0].trigger_id == 101u, "checkpoint trigger hit");
    cb_respawn(ww, NULL);
    cb_get_state(ww, &st);
    CHECK(dabs((double)st.pose.pos.z + 10.0) < 0.01, "respawn to checkpoint pos");
    CHECK(mt_vec3_len(st.pose.vel) == 0.0f, "respawn zero velocity");
    CHECK((st.flags & CB_FLAG_RESPAWNED) != 0u, "respawn flag");
    cb_destroy(ww);
}

static void test_ground_support_geometry(void) {
    /* T-125: тело опирается на 4 сферы радиуса body_radius в точках лучей
     * (arm_pos_m), а не на 3 коллинеарные сферы; плоскость ground_y_m не
     * дублирует OBB-пол на той же высоте. */
    cb_desc d = base_desc();
    float pen0 = 0.0005f; /* внутри slop: контакт уже активен */
    d.ground_y_m = 0.0f;
    mt_pose spawn = pose_make(0.0f, d.body_radius_m - pen0, 0.0f, q_level());
    cb_world *w = cb_create(&d, NULL);
    CHECK(w != NULL, "support create");
    if (!w)
        return;
    cb_reset(w, &d, &spawn, 21u);

    cb_contact cs[CB_MAX_CONTACTS];
    uint32_t n = 0u;
    cb_collect_contacts(w, spawn.pos, spawn.rot, cs, &n);
    CHECK(n == 4u, "support: 4 body contacts on ground plane");
    uint32_t sid_mask = 0u;
    for (uint32_t i = 0; i < n; i++) {
        CHECK((cs[i].flags & CB_CONTACT_BODY) != 0u, "support: BODY flag");
        CHECK((cs[i].flags & CB_CONTACT_PROP) == 0u, "support: not PROP");
        CHECK(cs[i].normal.y > 0.999f, "support: plane normal +Y");
        CHECK_NEAR(cs[i].penetration, pen0, 1.0e-5f, "support: penetration = slop depth");
        CHECK_NEAR(cs[i].point.y, 0.0f, 1.0e-6f, "support: contact point on ground");
        CHECK_NEAR(dabs((double)cs[i].point.x), (double)d.arm_pos_m[0][0], 1.0e-5,
                   "support: contact x at arm offset");
        CHECK_NEAR(dabs((double)cs[i].point.z), (double)d.arm_pos_m[0][0], 1.0e-5,
                   "support: contact z at arm offset");
        uint32_t sid = (uint32_t)(cs[i].key & 0xFFu);
        if (sid < 4u)
            sid_mask |= (1u << sid);
    }
    CHECK(sid_mask == 0x0Fu, "support: contacts at all 4 body spheres");

    /* OBB-пол на y=0 совпадает с плоскостью: контакт остаётся один (OBB). */
    cb_obb_desc od;
    memset(&od, 0, sizeof(od));
    od.center = (mt_vec3){0.0f, -0.5f, 0.0f};
    mt_quat_identity(&od.rot);
    od.half_extents = (mt_vec3){20.0f, 0.5f, 20.0f};
    od.material_id = 0u;
    od.flags = CB_OBB_STATIC;
    od.mass_kg = 0.0f;
    CHECK(cb_world_add_obb(w, &od, NULL) == MT_OK, "support: add OBB floor");
    CHECK(cb_world_finalize(w) == MT_OK, "support: finalize OBB floor");
    n = 0u;
    cb_collect_contacts(w, spawn.pos, spawn.rot, cs, &n);
    CHECK(n == 4u, "support: plane vs OBB floor deduplicated");
    for (uint32_t i = 0; i < n; i++) {
        CHECK((cs[i].flags & CB_CONTACT_BODY) != 0u, "support dedup: BODY flag");
        CHECK((cs[i].flags & CB_CONTACT_OBB) != 0u, "support dedup: OBB flag");
        CHECK((cs[i].key >> 56) == CB_KIND_OBB, "support dedup: OBB contact kept");
    }
    cb_destroy(w);

    /* OBB-пол ниже плоскости на 2 см: плоскость остаётся самостоятельной. */
    cb_world *w2 = cb_create(&d, NULL);
    CHECK(w2 != NULL, "support plane-only create");
    if (!w2)
        return;
    od.center.y = -0.52f; /* top y = -0.02 */
    CHECK(cb_world_add_obb(w2, &od, NULL) == MT_OK, "support: add low OBB");
    CHECK(cb_world_finalize(w2) == MT_OK, "support: finalize low OBB");
    n = 0u;
    cb_collect_contacts(w2, spawn.pos, spawn.rot, cs, &n);
    CHECK(n == 4u, "support: plane contacts kept when OBB is lower");
    for (uint32_t i = 0; i < n; i++) {
        CHECK((cs[i].key >> 56) == CB_KIND_GROUND, "support: ground contact kind");
        CHECK((cs[i].flags & CB_CONTACT_GROUND) != 0u, "support: GROUND flag");
        CHECK((cs[i].flags & CB_CONTACT_OBB) == 0u, "support: no OBB contact");
    }
    cb_destroy(w2);
}

static void test_hash_serialize_nan(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* a = cb_create(&d, NULL);
    cb_world* b = cb_create(&d, NULL);
    CHECK(a && b, "hash create");
    if (!a || !b) { cb_destroy(a); cb_destroy(b); return; }
    cb_reset(a, &d, &spawn, 77u);
    cb_reset(b, &d, &spawn, 77u);
    CHECK(cb_hash(a) == cb_hash(b), "hash reset equal");
    size_t sz = cb_state_size();
    CHECK(sz > 0u && sz <= 768u, "state size sane");
    uint8_t buf1[768], buf2[768];
    CHECK(cb_state_serialize(a, buf1, sz) == sz, "serialize size");
    CHECK(cb_state_serialize(a, buf2, sz) == sz, "serialize twice");
    CHECK(memcmp(buf1, buf2, sz) == 0, "serialize deterministic bytes");
    CHECK(cb_hash(a) == mt_xxh64(buf1, sz, 0u), "hash = xxh64(state)");
    CHECK(cb_state_serialize(a, buf1, sz - 1u) == 0u, "serialize small cap");
    printf("  cb_state_size = %u bytes, hash=0x%016llX\n",
           (unsigned)sz, (unsigned long long)cb_hash(a));

    float dt = 1.0f / 8000.0f;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    float T = (d.dry_mass_kg + d.battery_mass_kg) * d.gravity_m_s2 * 0.25f;
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    int mismatch = 0;
    for (int t = 1; t <= 1000; t++) {
        cb_step(a, &act, dt);
        cb_step(b, &act, dt);
        if ((t % 100) == 0 && cb_hash(a) != cb_hash(b)) mismatch++;
    }
    CHECK(mismatch == 0, "two worlds same input same hash");
    cb_actuation act2 = act;
    act2.thrust_n[0] += 0.1f;
    cb_step(a, &act2, dt);
    cb_step(b, &act, dt);
    CHECK(cb_hash(a) != cb_hash(b), "different input different hash");

    /* NaN input policy */
    cb_state st;
    cb_get_state(a, &st);
    int old_nan = st.nan_count;
    uint32_t old_flags = st.flags;
    cb_actuation actn = act;
    actn.thrust_n[1] = MT_NAN;
    cb_step(a, &actn, dt);
    cb_get_state(a, &st);
    CHECK(st.nan_count > old_nan, "NaN input counted");
    CHECK((st.flags & CB_FLAG_NAN_REPLACED) != 0u || (old_flags & CB_FLAG_NAN_REPLACED),
          "NaN flag set");
    CHECK(mt_is_finite(st.pose.pos.y) && mt_is_finite(st.pose.vel.y) &&
          mt_is_finite(st.omega_frd.x), "state finite after NaN");
    cb_ext_wrench wrn;
    wrn.force_frd_n = (mt_vec3){ MT_NAN, 0.0f, 0.0f };
    wrn.torque_frd_nm = (mt_vec3){ 0.0f, MT_INF, 0.0f };
    cb_step_wrench(a, &wrn, dt);
    cb_get_state(a, &st);
    CHECK(mt_is_finite(st.pose.pos.y) && mt_is_finite(st.pose.vel.x), "wrench NaN finite");
    cb_destroy(a);
    cb_destroy(b);
}

static void test_reset_respawn_flags(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(1.0f, 100.0f, -2.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "reset create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 5u);
    cb_state st;
    cb_get_state(w, &st);
    CHECK(st.tick == 0u, "reset tick 0");
    CHECK_NEAR(st.pose.pos.x, 1.0f, 1e-6f, "reset spawn x");
    float n = mt_quat_norm(st.pose.rot);
    CHECK_NEAR(n, 1.0f, 1e-6f, "reset quat normalized");
    uint64_t h0 = cb_hash(w);
    cb_ext_wrench wr;
    memset(&wr, 0, sizeof(wr));
    cb_step_wrench(w, &wr, 1.0f / 8000.0f);
    CHECK(cb_hash(w) != h0, "step changes hash");
    cb_reset(w, &d, &spawn, 5u);
    CHECK(cb_hash(w) == h0, "reset restores hash");
    /* set checkpoint + respawn */
    mt_pose ck = pose_make(5.0f, 20.0f, 3.0f, q_level());
    cb_set_checkpoint(w, &ck);
    cb_respawn(w, NULL);
    cb_get_state(w, &st);
    CHECK_NEAR(st.pose.pos.x, 5.0f, 1e-6f, "respawn x");
    CHECK_NEAR(st.pose.pos.y, 20.0f, 1e-6f, "respawn y");
    CHECK(st.flags & CB_FLAG_RESPAWNED, "respawn flag");
    cb_step_wrench(w, &wr, 1.0f / 8000.0f);
    cb_get_state(w, &st);
    CHECK((st.flags & CB_FLAG_RESPAWNED) == 0u, "respawn flag lives one tick");
    cb_destroy(w);
}

static void test_perf_empty_world(void) {
    cb_desc d = base_desc();
    d.ground_y_m = -1000.0f;
    mt_pose spawn = pose_make(0.0f, 100.0f, 0.0f, q_level());
    cb_world* w = cb_create(&d, NULL);
    CHECK(w != NULL, "perf create");
    if (!w) return;
    cb_reset(w, &d, &spawn, 1u);
    cb_world_finalize(w);
    float T = (d.dry_mass_kg + d.battery_mass_kg) * d.gravity_m_s2 * 0.25f;
    cb_actuation act;
    memset(&act, 0, sizeof(act));
    for (int i = 0; i < 4; i++) act.thrust_n[i] = T;
    float dt = 1.0f / 8000.0f;
    for (int i = 0; i < 1000; i++) cb_step(w, &act, dt);
    cb_reset(w, &d, &spawn, 1u);
    int N = 100000;
#if defined(_WIN32)
    LARGE_INTEGER f, t0, t1;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t0);
#else
    clock_t c0 = clock();
#endif
    for (int i = 0; i < N; i++) cb_step(w, &act, dt);
#if defined(_WIN32)
    QueryPerformanceCounter(&t1);
    double secs = (double)(t1.QuadPart - t0.QuadPart) / (double)f.QuadPart;
#else
    double secs = (double)(clock() - c0) / (double)CLOCKS_PER_SEC;
#endif
    double us_per_tick = secs * 1.0e6 / (double)N;
    printf("  PERF cb_step empty world: %d ticks in %.4f s = %.3f us/tick\n",
           N, secs, us_per_tick);
    {
        const char* emu = getenv("MT_EMULATED");
        if (emu && emu[0] != '\0' && emu[0] != '0') {
            printf("  budget check skipped under emulation (MT_EMULATED)\n");
        } else {
            CHECK(us_per_tick > 0.0 && us_per_tick < 25.0, "PERF within 25 us budget");
        }
    }
    cb_destroy(w);
}

int main(void) {
    mt_fp_env_init();
    CHECK(mt_fp_env_ok() == 1, "fp env ok");
    printf("== core_body tests ==\n");
    test_validate();
    test_duct_model();
    test_free_fall();
    test_terminal_velocity();
    test_hover();
    test_moment_inertia();
    test_quat_norm();
    test_ground_effect();
    test_vrs();
    test_propwash();
    test_impact();
    test_stress_100k();
    test_geometry_queries();
    test_ground_support_geometry();
    test_hash_serialize_nan();
    test_reset_respawn_flags();
    test_perf_empty_world();
    printf("%s (%d failures)\n", fails ? "RESULT: FAIL" : "RESULT: ALL OK", fails);
    return fails ? 1 : 0;
}



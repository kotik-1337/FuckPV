/* test_replay_battery_restore.c — T-207: unit-тест приватного восстановления
 * начального состояния АКБ для replay BF-лога (pt_world_battery_restore).
 * Проверяет SoC/vbat/остаточную RC-поляризацию первой строки лога,
 * отсутствие ложного остатка на полной АКБ и детерминизм после восстановления.
 */
#include "mt_api/core_powertrain.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"

#include <stdio.h>
#include <string.h>

static int fails = 0;
static int checks = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            printf("FAIL: %s (%s:%d)\n", msg, __FILE__, __LINE__);             \
            fails++;                                                           \
        }                                                                      \
    } while (0)

static float f_abs(float x) { return x < 0.0f ? -x : x; }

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
    e->pwm_khz = 24;
    e->timing = 2;
    e->demag = 1;
    e->direction = 0;
    e->dither = 1;
    e->brake_on_stop = 0;
    e->bidirectional_telemetry = 1;
    e->edt_enable = 0;
    e->edt_div = 4;
    e->startup_duty_min = 0.05f;
    e->startup_duty_max = 0.15f;
    e->startup_ramp_s = 0.08f;
    e->rpm_power_slope = 0.0f;
    e->brake_strength = 1.0f;
    e->temp_prot_c = 0.0f;
    e->dshot_timeout_ms = 250.0f;
    e->arm_time_ms = 300.0f;
    e->idle_duty = 0.005f;
    e->rds_on_ohm = 0.006f;
    e->sw_loss_w_per_khz_a = 7.5e-5f;
    e->max_erpm = 250000.0f;
    e->thermal_c_j_per_k = 1.5f;
    e->thermal_r_k_per_w = 6.0f;
    e->thermal_r_static_k_per_w = 18.0f;
    e->temp_init_c = 25.0f;
    e->v_brownout_v = 3.0f;
}

static void make_desc(pt_desc* d) {
    memset(d, 0, sizeof(*d));
    d->format_version = PT_API_VERSION;
    d->motor_count = 4;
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

/* T-207: приватный символ core_powertrain (pt_internal.h), без публичного ABI. */
extern void pt_world_battery_restore(pt_world* w, float soc, float vbat_v, float ibat_a,
                                     int have_vbat, int have_ibat, float pre_idle_s);

int main(void) {
    pt_desc desc;
    pt_in in;
    pt_out out;
    make_desc(&desc);
    memset(&in, 0, sizeof(in));
    memset(&out, 0, sizeof(out));

    /* 1) Низкий SoC 0.050 и vbat 19.68 (сессия 063101): старт не с полного заряда,
     * остаточная поляризация даёт напряжение первой строки. */
    {
        pt_world* w = pt_create(&desc, NULL);
        CHECK(w != NULL, "create world low-soc");
        if (w) {
            pt_world_battery_restore(w, 0.050f, 19.68f, 0.30f, 1, 1, 0.0f);
            pt_step(w, &in, &out);
            CHECK(f_abs(out.soc - 0.050f) < 0.001f, "restored soc ~0.050 after first step");
            CHECK(f_abs(out.vbat_v - 19.68f) < 0.06f, "restored vbat ~19.68 after first step");
            CHECK((out.flags & PT_OUT_FLAG_BAT_CUTOFF) == 0u,
                  "idle low-soc start does not trigger cutoff immediately");
            pt_destroy(w);
        }
    }

    /* 2) Средний SoC 0.906 и vbat 24.06 (сессия 062518). */
    {
        pt_world* w = pt_create(&desc, NULL);
        CHECK(w != NULL, "create world mid-soc");
        if (w) {
            pt_world_battery_restore(w, 0.906f, 24.06f, 0.30f, 1, 1, 0.0f);
            pt_step(w, &in, &out);
            CHECK(f_abs(out.soc - 0.906f) < 0.002f, "restored soc ~0.906");
            CHECK(f_abs(out.vbat_v - 24.06f) < 0.06f, "restored vbat ~24.06");
            pt_destroy(w);
        }
    }

    /* 3) Полная АКБ 1.000/25.18: шум округления vbat не создаёт остаточную
     * поляризацию, старт ведёт себя как обычный полный заряд. */
    {
        pt_world* a = pt_create(&desc, NULL);
        pt_world* b = pt_create(&desc, NULL);
        CHECK(a != NULL && b != NULL, "create worlds full");
        if (a && b) {
            pt_out oa;
            pt_out ob;
            pt_world_battery_restore(a, 1.0f, 25.18f, 0.30f, 1, 1, 0.0f);
            pt_reset(b, &desc, 0u);
            pt_step(a, &in, &oa);
            pt_step(b, &in, &ob);
            CHECK(f_abs(oa.vbat_v - ob.vbat_v) < 0.02f,
                  "full battery restore adds no spurious residual");
            CHECK(f_abs(oa.soc - 1.0f) < 0.0005f, "full battery soc stays ~1.0");
        }
        pt_destroy(a);
        pt_destroy(b);
    }

    /* 3b) Предкомпенсация idle-периода до ARM (0.65 с): после 5200 тиков
     * idle-тока состояние совпадает с первой строкой лога. */
    {
        pt_world* w = pt_create(&desc, NULL);
        CHECK(w != NULL, "create world pre-idle");
        if (w) {
            pt_world_battery_restore(w, 0.050f, 19.68f, 0.30f, 1, 1, 0.65f);
            for (int k = 0; k < 5200; k++)
                pt_step(w, &in, &out);
            CHECK(f_abs(out.soc - 0.050f) < 0.0015f, "pre-idle 0.65s soc ~0.050");
            CHECK(f_abs(out.vbat_v - 19.68f) < 0.07f, "pre-idle 0.65s vbat ~19.68");
            pt_destroy(w);
        }
    }

    /* 4) Без vbat восстанавливается только SoC; без данных — SoC 0. */
    {
        pt_world* w = pt_create(&desc, NULL);
        CHECK(w != NULL, "create world soc-only");
        if (w) {
            pt_world_battery_restore(w, 0.250f, 0.0f, 0.0f, 0, 0, 0.0f);
            pt_step(w, &in, &out);
            CHECK(f_abs(out.soc - 0.250f) < 0.001f, "soc-only restore soc ~0.250");
            pt_destroy(w);
        }
    }

    /* 5) Детерминизм: одинаковое восстановление даёт одинаковый pt_hash. */
    {
        pt_world* a = pt_create(&desc, NULL);
        pt_world* b = pt_create(&desc, NULL);
        CHECK(a != NULL && b != NULL, "create worlds determinism");
        if (a && b) {
            uint64_t ha;
            uint64_t hb;
            pt_world_battery_restore(a, 0.050f, 19.68f, 0.30f, 1, 1, 0.0f);
            pt_world_battery_restore(b, 0.050f, 19.68f, 0.30f, 1, 1, 0.0f);
            for (int k = 0; k < 1000; k++) {
                pt_step(a, &in, &out);
                pt_step(b, &in, &out);
            }
            ha = pt_hash(a);
            hb = pt_hash(b);
            CHECK(ha == hb && ha != 0u, "restored world deterministic hash");
        }
        pt_destroy(a);
        pt_destroy(b);
    }

    printf("test_replay_battery_restore: %s (%d проверок, %d падений)\n",
           fails ? "FAIL" : "PASS", checks, fails);
    return fails ? 1 : 0;
}

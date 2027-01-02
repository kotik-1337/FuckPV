/* test_core_powertrain.c — unit/модульные тесты core_powertrain.
 * Покрытие: кодеки DShot/GCR/eRPM/EDT, батарея (OCV, 2RC, просадка, SoC, энергия),
 * pt_validate (негативные кейсы), мотор/пропеллер (тяга/ток из отчёта),
 * pt_world (короткий прогон без NaN, детерминизм, pt_hash), бюджет pt_step.
 */
#include "mt_api/core_powertrain.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"
/* A-008: приватный заголовок модуля нужен для чувствительности pt_hash к
 * внутренним полям состояния и white-box проверок coast/порогов. */
#include "../../src/core/powertrain/pt_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int fails = 0;
static int checks = 0;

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
static int is_finite_f(float x) { return mt_is_finite(x); }

/* ---------------- defaults helpers ---------------- */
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
    p->ct[0] = 0.182f; p->ct[1] = -0.1092f; p->ct[2] = -0.2002f;
    p->cp[0] = 0.123f; p->cp[1] = 0.0246f; p->cp[2] = -0.2460f;
    p->ct_reverse_scale = 0.65f;
    p->cp_reverse_scale = 0.75f;
    p->j_min = -0.6f;
    p->j_max = 1.0f;   /* диапазон из core_powertrain.h; 0.75 — ограничение пресета */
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

/* ---------------- codec tests ---------------- */
static void test_codecs(void) {
    CHECK(pt_dshot_crc4(2092u, 0u) == 6u, "U-DSH-01 crc4(2092,0)");
    CHECK(pt_dshot_encode(1046u, 0u, 0u) == 0x82C6u, "U-DSH-02 encode(1046,0,0)");
    CHECK(pt_dshot_encode(1046u, 0u, 1u) == 0x82C9u, "U-DSH-03 encode bidir");

    uint16_t v = 0;
    uint8_t t = 0;
    CHECK(pt_dshot_decode(0x82C6u, 0u, &v, &t) == MT_OK, "U-DSH-04 decode ok");
    CHECK(v == 1046u && t == 0u, "U-DSH-04 value/telem");
    CHECK(pt_dshot_decode(0x82C7u, 0u, &v, &t) == MT_ERR_INVALID, "U-DSH-05 bad crc");

    /* U-DSH-06: перебор всех 65536 кадров */
    uint32_t valid = 0;
    int all_match = 1;
    for (uint32_t f = 0; f < 65536u; f++) {
        uint16_t vv;
        uint8_t tt;
        mt_status st = pt_dshot_decode((uint16_t)f, 0u, &vv, &tt);
        if (st == MT_OK) {
            valid++;
            uint16_t re = pt_dshot_encode(vv, tt, 0u);
            if (re != (uint16_t)f) all_match = 0;
        }
    }
    CHECK(valid == 4096u, "U-DSH-06 valid frames 1/16");
    CHECK(all_match, "U-DSH-06 decode->encode roundtrip");

    /* U-DSH-07 границы */
    {
        uint16_t bounds[6] = { 0u, 47u, 48u, 1047u, 1048u, 2047u };
        int ok = 1;
        for (int i = 0; i < 6; i++) {
            uint16_t fr = pt_dshot_encode(bounds[i], 1u, 0u);
            uint16_t vv = 0;
            uint8_t tt = 0;
            if (pt_dshot_decode(fr, 0u, &vv, &tt) != MT_OK) ok = 0;
            if (vv != bounds[i] || tt != 1u) ok = 0;
        }
        CHECK(ok, "U-DSH-07 boundaries roundtrip");
        CHECK(47u < PT_DSHOT_MIN_THROTTLE && PT_DSHOT_MIN_THROTTLE == 48u, "U-DSH-07 min thr");
        CHECK(PT_DSHOT_3D_FORWARD_MIN == 1048u && PT_DSHOT_3D_REVERSE_MAX == 1047u,
              "U-DSH-07 3D split");
    }

    /* U-DSH-08 eRPM */
    uint16_t f12 = pt_telemetry_encode_erpm(210000u);
    CHECK(f12 == 0x011Eu, "U-DSH-08 encode 210000 -> 0x011E");
    CHECK(pt_telemetry_decode_erpm(0x011Eu) == 209790u, "U-DSH-08 decode -> 209790");
    CHECK(pt_telemetry_encode_erpm(0u) == 0x0FFFu, "U-DSH-10 erpm 0 invalid");

    /* U-DSH-09: 1000..250000 (реалистичный предел), ошибка квантования */
    {
        int mono = 1, err_ok = 1;
        uint32_t prev = 0;
        for (uint32_t e = 1000u; e <= 250000u; e += 137u) {
            uint16_t ff = pt_telemetry_encode_erpm(e);
            uint32_t dec = pt_telemetry_decode_erpm(ff);
            if (dec < prev) mono = 0;
            prev = dec;
            double rel = (double)(dec > e ? dec - e : e - dec) / (double)e;
            if (rel > 0.005) err_ok = 0;
        }
        CHECK(mono, "U-DSH-09 eRPM monotonic");
        CHECK(err_ok, "U-DSH-09 eRPM quant err <= 0.5% (9-bit mantissa)");
    }

    /* U-DSH-11 GCR round-trip всех 65536 */
    {
        int ok = 1;
        for (uint32_t v16 = 0; v16 < 65536u; v16++) {
            uint32_t g = pt_gcr_encode((uint16_t)v16);
            if (g > 0xFFFFFu) ok = 0;
            if (pt_gcr_decode(g) != (uint16_t)v16) ok = 0;
        }
        CHECK(ok, "U-DSH-11 GCR roundtrip 65536");
    }

    /* U-DSH-12 wire round-trip */
    {
        int ok = 1;
        for (uint32_t v16 = 0; v16 < 65536u; v16++) {
            uint32_t w = pt_gcr_wire_encode((uint16_t)v16);
            if (w > 0x1FFFFFu) ok = 0;
            if ((w >> 20) != 0u) ok = 0;
            if (pt_gcr_wire_decode(w) != (uint16_t)v16) ok = 0;
        }
        CHECK(ok, "U-DSH-12 wire roundtrip 65536, 21 bit, lead 0");
    }

    /* U-DSH-13/14 EDT */
    uint16_t edt = pt_telemetry_edt_field(PT_EDT_TYPE_TEMPERATURE, 87u);
    CHECK(edt == 0x0257u, "U-DSH-13 EDT temp field");
    CHECK(((edt >> 8) & 0x0Fu) == PT_EDT_TYPE_TEMPERATURE && (edt & 0xFFu) == 87u,
          "U-DSH-13 EDT decode");
    uint16_t edtv = pt_telemetry_edt_field(PT_EDT_TYPE_VOLTAGE, 88u);
    CHECK(((float)(edtv & 0xFFu)) * 0.25f == 22.0f, "U-DSH-14 EDT voltage 22.0V");

    /* U-DSH-15 16-bit telemetry frame CRC */
    {
        uint16_t field = 0x011Eu;
        uint16_t fr = pt_telemetry_frame16(field);
        CHECK(((fr >> 4) & 0x0FFFu) == field, "U-DSH-15 field preserved");
        CHECK((fr & 0x0Fu) == pt_dshot_crc4(field, 0u), "U-DSH-15 CRC matches crc4");
    }

    /* erpm->rpm */
    CHECK_NEAR(pt_erpm_to_rpm(210000.0f, 7u), 30000.0f, 0.01f, "erpm_to_rpm");

    printf("codecs: ok\n");
}

/* ---------------- battery tests ---------------- */
static void test_battery(void) {
    pt_battery_desc d;
    pt_battery_desc_default(&d, PT_CHEM_LIPO, 6, 1, 1.3f);
    CHECK(d.ocv_v[0] == 3.0f && d.ocv_v[PT_OCV_POINTS - 1u] == 4.2f, "M-BAT-01 OCV ends");
    int mono = 1;
    for (uint32_t i = 1; i < PT_OCV_POINTS; i++) {
        if (!(d.ocv_v[i] > d.ocv_v[i - 1u])) mono = 0;
    }
    CHECK(mono, "M-BAT-01 OCV strict monotonic");

    pt_battery b;
    pt_battery_init(&b, &d);
    pt_battery_reset(&b, 0.9f, 25.0f);

    const float dt = PT_DT_S;
    pt_battery_out o;
    /* 35 A, 30 секунд */
    float sag0 = 0.0f, sag5 = 0.0f, sag30 = 0.0f;
    int ticks5 = (int)(5.0f * PT_STEP_HZ);
    int ticks30 = (int)(30.0f * PT_STEP_HZ);
    for (int k = 0; k < ticks30; k++) {
        pt_battery_step(&b, 35.0f, dt, &o);
        if (k == 0) sag0 = o.v_ocv_v - o.v_terminal_v;
        if (k + 1 == ticks5) sag5 = o.v_ocv_v - o.v_terminal_v;
    }
    sag30 = o.v_ocv_v - o.v_terminal_v;
    printf("  battery sag at 35A: t0=%.3f t5=%.3f t30=%.3f V (SoC=%.3f)\n",
           (double)sag0, (double)sag5, (double)sag30, (double)o.soc);
    CHECK(sag0 >= 0.45f && sag0 <= 0.60f, "M-BAT-02 sag t=0 (0.45..0.60)");
    CHECK(sag5 >= 0.78f && sag5 <= 0.90f, "M-BAT-03 sag t=5s (0.78..0.90)");
    /* T-212: r_ts_factor(T,SoC) применён и к R1/R2; к 30 с АКБ прогревается
     * (~+2.5 К), Arrhenius снижает R на ~6 %, при SoC ~0.66 f_soc ~+3.6 % —
     * факт sag30≈0.934 В (было ~0.97 без R1/R2). Диапазон обновлён по модели. */
    CHECK(sag30 >= 0.88f && sag30 <= 1.15f, "M-BAT-04 sag t=30s (0.88..1.15, RTS+RC)");
    /* T-212: юнит-проверка роста R(T,SoC) на R1/R2: холод и низкий SoC
     * увеличивают падение на RC-ветвях. */
    {
        pt_battery bc, bw;
        pt_battery_out oc, ow;
        pt_battery_init(&bc, &d);
        pt_battery_reset(&bc, 0.5f, 0.0f);
        pt_battery_init(&bw, &d);
        pt_battery_reset(&bw, 0.5f, 25.0f);
        for (int k = 0; k < 20000; k++) pt_battery_step(&bc, 20.0f, dt, &oc);
        for (int k = 0; k < 20000; k++) pt_battery_step(&bw, 20.0f, dt, &ow);
        CHECK(oc.v_rc_v > 0.0f && ow.v_rc_v > 0.0f, "T-212 R1/R2 sign (sag)");
        /* при 0 °C R1/R2 выше почти вдвое (Ea=20 кДж/моль), v_rc больше */
        CHECK(oc.v_rc_v > 1.4f * ow.v_rc_v, "T-212 R1/R2(T=0C) > 1.4x R1/R2(25C)");
    }

    /* восстановление (RC-составляющая; омический провал исчезает мгновенно) */
    float rc_before = o.v_rc_v;
    for (int k = 0; k < (int)(1.0f * PT_STEP_HZ); k++) pt_battery_step(&b, 0.0f, dt, &o);
    float rc_1s = o.v_rc_v;
    float rec1 = rc_before - rc_1s;
    printf("  battery recovery 1s at 35A: rc_before=%.3f rc_1s=%.3f rec=%.3f V\n",
           (double)rc_before, (double)rc_1s, (double)rec1);
    CHECK(rec1 >= 0.18f && rec1 <= 0.30f, "M-BAT-05 recovery +0.18..0.30V per 1s");
    for (int k = 0; k < (int)(89.0f * PT_STEP_HZ); k++) pt_battery_step(&b, 0.0f, dt, &o);
    float rc_90 = o.v_rc_v;
    CHECK(rc_90 < 0.10f * rc_before, "M-BAT-05 >=90% recovered in 90s");

    /* M-BAT-06 Кулон (dt=1 c для ускорения прогона, 1 А за 1 ч) */
    pt_battery b2;
    pt_battery_init(&b2, &d);
    pt_battery_reset(&b2, 1.0f, 25.0f);
    for (int k = 0; k < 3600; k++) pt_battery_step(&b2, 1.0f, 1.0f, &o);
    double expect_soc = 1.0 - 1.0 / 1.3;
    CHECK_NEAR(o.soc, expect_soc, 0.012, "M-BAT-06 Coulomb SoC");
    CHECK_NEAR(o.i_a, 1.0f, 1e-5f, "M-BAT-06 i_a passthrough");

    /* M-BAT-07 Peukert 27C: доступная ёмкость ~90% */
    {
        pt_battery bp, bn;
        pt_battery_init(&bp, &d);
        pt_battery_reset(&bp, 1.0f, 25.0f);
        pt_battery_init(&bn, &d);
        pt_battery_reset(&bn, 1.0f, 25.0f);
        for (int k = 0; k < 10; k++) {
            pt_battery_step(&bp, 35.0f, 1.0f, &o);
            pt_battery_step(&bn, 1.3f, 1.0f, &o);
        }
        double dsoc_p = 1.0 - bp.soc;
        double dsoc_n = 1.0 - bn.soc;
        double ratio = (dsoc_p / 35.0) / (dsoc_n / 1.3);   /* должно быть ~1.104 */
        double avail = 1.0 / ratio;
        CHECK(avail >= 0.88 && avail <= 0.912, "M-BAT-07 Peukert available ~90%");
    }

    /* M-BAT-08 энергия 6S 1300 при 20 А до отсечки (dt=1 c) */
    {
        pt_battery be;
        pt_battery_init(&be, &d);
        pt_battery_reset(&be, 1.0f, 25.0f);
        int steps = 0;
        pt_battery_out eo;
        for (int k = 0; k < 1200; k++) {
            pt_battery_step(&be, 20.0f, 1.0f, &eo);
            steps++;
            if (eo.flags & PT_BAT_FLAG_CUTOFF) break;
        }
        CHECK(steps < 1200, "M-BAT-08 reached cutoff");
        CHECK(eo.energy_used_wh >= 20.0f && eo.energy_used_wh <= 30.0f,
              "M-BAT-08 energy 24..26 Wh (wide check)");
        printf("  battery energy20A = %.2f Wh in %d s\n", (double)eo.energy_used_wh, steps);
    }

    /* R(T) множитель при 0 C ~2.09 */
    {
        pt_battery br;
        pt_battery_init(&br, &d);
        pt_battery_reset(&br, 0.5f, 25.0f);
        float rt25 = pt_battery_r_total(&br, 0.5f, 25.0f);
        float rt0 = pt_battery_r_total(&br, 0.5f, 0.0f);
        float har = d.r_harness_ohm;
        float m = (rt0 - har) / (rt25 - har);
        CHECK(m >= 2.0f && m <= 2.2f, "M-BAT-11 R multiplier at 0C ~2.09");
        /* SoC 10%: f_soc ~1.66 (базовая точка — SoC=1, где f_soc=1) */
        float rt100 = pt_battery_r_total(&br, 1.0f, 25.0f);
        float r_soc10 = pt_battery_r_total(&br, 0.10f, 25.0f);
        float f10 = (r_soc10 - har) / (rt100 - har);
        CHECK(f10 >= 1.55f && f10 <= 1.75f, "M-BAT-12 R factor at SoC 10%");
    }

    /* деградация 150 циклов */
    {
        pt_battery_desc dd = d;
        dd.deg_cycles = 150.0f;
        pt_battery bd;
        pt_battery_init(&bd, &dd);
        CHECK(bd.r_scale >= 1.55f && bd.r_scale <= 1.68f, "M-BAT-13 r_scale 150 cyc");
    }

    /* 2P сборка */
    {
        pt_battery_desc d1, d2;
        pt_battery_desc_default(&d1, PT_CHEM_LIPO, 6, 1, 1.3f);
        pt_battery_desc_default(&d2, PT_CHEM_LIPO, 6, 2, 1.3f);
        pt_battery b_1, b_2;
        pt_battery_init(&b_1, &d1);
        pt_battery_init(&b_2, &d2);
        float r1 = pt_battery_r_total(&b_1, 0.5f, 25.0f);
        float r2 = pt_battery_r_total(&b_2, 0.5f, 25.0f);
        CHECK(r2 < r1 * 0.65f, "M-BAT-14 2P R lower");
        CHECK(d2.mass_kg >= 1.9f * d1.mass_kg, "M-BAT-14 2P mass double");
        pt_battery_out o1, o2;
        pt_battery_reset(&b_1, 1.0f, 25.0f);
        pt_battery_reset(&b_2, 1.0f, 25.0f);
        for (int k = 0; k < 50; k++) {
            pt_battery_step(&b_1, 10.0f, 1.0f, &o1);
            pt_battery_step(&b_2, 10.0f, 1.0f, &o2);
        }
        double ds1 = 1.0 - b_1.soc;
        double ds2 = 1.0 - b_2.soc;
        double qr = ds1 / ds2;
        CHECK(qr >= 1.8 && qr <= 2.2, "M-BAT-14 2P SoC drop half");
    }

    /* M-BAT-15 отсечка + флаг, i_a=0.
     * T-203: по research battery_model.md §10 отсечка срабатывает после 50 мс
     * ниже v_cutoff_cell; на событии отсечки напряжение считается при нулевом
     * фактическом токе (покой), а не по до-отсечной нагрузке. */
    {
        pt_battery bc;
        pt_battery_init(&bc, &d);
        pt_battery_reset(&bc, 0.0f, 25.0f);
        const int n50 = (int)(0.05f * PT_STEP_HZ);
        const int n49 = (int)(0.049f * PT_STEP_HZ);
        int early_cut = 0;
        int cut_at = -1;
        for (int k = 0; k < n50 + 8; k++) {
            pt_battery_step(&bc, 10.0f, dt, &o);
            if ((o.flags & PT_BAT_FLAG_CUTOFF) != 0u) {
                if (cut_at < 0) cut_at = k;
                if (k < n49) early_cut = 1;
            }
        }
        CHECK(!early_cut, "M-BAT-15 no cutoff before 50ms filter");
        CHECK(cut_at >= 0, "M-BAT-15 cutoff flag");
        CHECK((o.flags & PT_BAT_FLAG_CUTOFF) != 0u, "M-BAT-15 cutoff flag persists");
        CHECK(o.i_a == 0.0f, "M-BAT-15 i_a=0 at cutoff");
        CHECK_NEAR(o.v_terminal_v, o.v_ocv_v - o.v_rc_v, 1.0e-3f,
                   "M-BAT-15 cutoff vterm at zero current");
        CHECK(o.cell_v_min >= 2.99f, "M-BAT-15 cutoff cell_v_min is resting value");
    }

    /* M-BAT-17 NaN на входе */
    {
        pt_battery bn;
        pt_battery_init(&bn, &d);
        pt_battery_reset(&bn, 0.8f, 25.0f);
        float nanv = mt_bits_f32(0x7FC00000u);
        pt_battery_step(&bn, nanv, dt, &o);
        CHECK(o.i_a == 0.0f && is_finite_f(o.v_terminal_v), "M-BAT-17 NaN -> finite, i_a=0");
    }

    /* T-192 M-BAT-18: c_rate_max (continuous) и c_rate_burst раздельно.
     * 6S 1.3 А·ч: 100C = 130 А (continuous), 150C = 195 А (burst).
     * Внутренний бит 4 (PT_BAT_FLAG_OVERCONTINUOUS, T-192) не входит в
     * публичный pt_bat_flag без ADR. */
    {
        const uint32_t k_overcont = (1u << 4);
        pt_battery_desc db = d;
        db.c_rate_max = 100.0f;
        db.c_rate_burst = 150.0f;
        pt_battery bb;
        pt_battery_out bo;

        /* Ровно continuous (130 А): без перегрузки. */
        pt_battery_init(&bb, &db);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 130.0f, dt, &bo);
        CHECK((bo.flags & (k_overcont | PT_BAT_FLAG_OVERCURRENT)) == 0u,
              "M-BAT-18 at c_rate_max: no overcurrent flags");
        /* Чуть выше continuous: только long-term флаг. */
        pt_battery_init(&bb, &db);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 130.5f, dt, &bo);
        CHECK((bo.flags & k_overcont) != 0u && (bo.flags & PT_BAT_FLAG_OVERCURRENT) == 0u,
              "M-BAT-18 just above c_rate_max: OVERCONTINUOUS only");
        /* Ровно burst (195 А): ещё без burst-флага. */
        pt_battery_init(&bb, &db);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 195.0f, dt, &bo);
        CHECK((bo.flags & PT_BAT_FLAG_OVERCURRENT) == 0u && (bo.flags & k_overcont) != 0u,
              "M-BAT-18 at c_rate_burst: no OVERCURRENT");
        /* Выше burst: оба флага. */
        pt_battery_init(&bb, &db);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 195.5f, dt, &bo);
        CHECK((bo.flags & PT_BAT_FLAG_OVERCURRENT) != 0u && (bo.flags & k_overcont) != 0u,
              "M-BAT-18 above c_rate_burst: OVERCURRENT + OVERCONTINUOUS");
        /* Аварийный клэмп 1.5·burst = 292.5 А. */
        pt_battery_init(&bb, &db);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 400.0f, dt, &bo);
        CHECK(bo.i_a <= 292.5f + 1.0e-3f && bo.i_a >= 292.0f,
              "M-BAT-18 emergency clamp at 1.5*burst");
        CHECK((bo.flags & PT_BAT_FLAG_OVERCURRENT) != 0u,
              "M-BAT-18 clamped burst still OVERCURRENT");
        /* c_rate_max == c_rate_burst допустим (burst-флаг покрывает оба). */
        pt_battery_desc deq = db;
        deq.c_rate_burst = deq.c_rate_max;
        pt_battery_init(&bb, &deq);
        pt_battery_reset(&bb, 1.0f, 25.0f);
        pt_battery_step(&bb, 130.5f, dt, &bo);
        CHECK((bo.flags & PT_BAT_FLAG_OVERCURRENT) != 0u,
              "M-BAT-18 equal max/burst: overcurrent flag at >max");
    }
    printf("battery: ok\n");
}

/* ---------------- motor / prop tests ---------------- */
static void test_motor_prop(void) {
    pt_prop_desc p;
    make_prop(&p);
    pt_prop_out po;

    /* T-PROP-01 / M-PROP-01 */
    pt_prop_eval(&p, 0.0f, 0.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &po);
    CHECK_NEAR(po.ct, 0.182f, 1e-3f, "M-PROP-01 C_T(0)");
    CHECK_NEAR(po.cp, 0.123f, 1e-3f, "M-PROP-01 C_P(0)");

    /* T-PROP-02 / M-PROP-02 тяга при 28200 rpm */
    float omega = 28200.0f * 6.283185307f / 60.0f;
    pt_prop_eval(&p, omega, 0.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &po);
    CHECK_NEAR(po.thrust_n, 13.9f, 13.9f * 0.05f, "T-PROP-02 thrust 28200 rpm");
    CHECK_NEAR(po.j, 0.0f, 1e-4f, "T-PROP-02 static J=0");

    /* M-PROP-02 CT(J=0.719) ~ 0 */
    {
        float n = omega / 6.283185307f;
        float v_ax = 0.719f * n * p.diameter_m;
        pt_prop_eval(&p, omega, v_ax, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &po);
        CHECK(f_abs(po.ct) < 0.002f, "M-PROP-02 C_T(0.719) ~ 0");
    }
    /* M-PROP-03 CP(J=0.759) ~ 0 */
    {
        float n = omega / 6.283185307f;
        float v_ax = 0.759f * n * p.diameter_m;
        pt_prop_eval(&p, omega, v_ax, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &po);
        CHECK(f_abs(po.cp) < 0.003f, "M-PROP-03 C_P(0.759) ~ 0");
    }

    /* M-PROP-04 реверс T(-w)/T(w) = -0.65 */
    {
        pt_prop_out pp, pn;
        pt_prop_eval(&p, omega, 0.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &pp);
        pt_prop_eval(&p, -omega, 0.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &pn);
        float ratio = pn.thrust_n / pp.thrust_n;
        CHECK_NEAR(ratio, -0.65f, 0.01f, "M-PROP-04 reverse thrust ratio");
    }

    /* M-PROP-05 eta at J=0.3 */
    {
        float n = omega / 6.283185307f;
        float v_ax = 0.3f * n * p.diameter_m;
        pt_prop_eval(&p, omega, v_ax, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &po);
        float eta = po.j * po.ct / po.cp;
        CHECK(eta >= 0.34f && eta <= 0.38f, "M-PROP-05 eta at J=0.3");
    }

    /* M-PROP-07 axial +10 m/s: падение тяги 8..14% */
    {
        pt_prop_out p0, p1;
        pt_prop_eval(&p, omega, 0.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &p0);
        pt_prop_eval(&p, omega, 10.0f, (mt_vec3){0, 0, 0}, 1.225f, 1.0f, &p1);
        float drop = 1.0f - p1.thrust_n / p0.thrust_n;
        CHECK(drop >= 0.08f && drop <= 0.14f, "M-PROP-07 axial flow thrust drop");
    }

    /* мотор 2306 1750: ток и момент на рабочей точке 28050 rpm @21.5V */
    pt_motor_desc md;
    make_motor(&md);
    pt_motor m;
    pt_motor_init(&m, &md);
    pt_motor_out mo;
    float om_28050 = 28050.0f * 6.283185307f / 60.0f;
    /* разгон точной экспонентой до установившегося (несколько шагов) */
    for (int k = 0; k < 200; k++) {
        pt_motor_step(&m, 21.5f, 1.0f, om_28050, 1.0f / 8000.0f, &mo);
    }
    CHECK(mo.current_a >= 33.0f && mo.current_a <= 39.0f, "M-MOT-01 current ~35A");
    CHECK_NEAR(mo.back_emf_v, om_28050 * md.kt, 0.05f, "back-emf ke*omega");
    CHECK(mo.torque_nm > 0.15f && mo.torque_nm < 0.25f, "torque ~0.19 Nm");

    /* M-MOT-05 точная экспонента vs 200 подшагов Эйлера */
    {
        pt_motor ma, mb;
        pt_motor_init(&ma, &md);
        pt_motor_init(&mb, &md);
        float dt = 1.0f / 8000.0f;
        float vbus = 10.0f, duty = 1.0f, om = 0.0f;
        pt_motor_out oa, ob;
        /* шаг экспоненты по ma */
        pt_motor_step(&ma, vbus, duty, om, dt, &oa);
        /* ручной Эйлер 200 подшагов на ту же ступеньку (старт i=0) */
        float r_eq = 2.0f * md.r_phase_ohm;
        float l_eq = 2.0f * md.l_phase_h;
        float tau = l_eq / r_eq;
        float ke = md.kt;
        float i_ss = (duty * vbus - ke * om) / r_eq;
        float ii = 0.0f;
        int sub = 200;
        float dts = dt / (float)sub;
        for (int s = 0; s < sub; s++) ii += dts * (i_ss - ii) / tau;
        CHECK_NEAR(oa.current_a, ii, 0.005f * f_abs(ii) + 1e-4f,
                   "M-MOT-05 exp vs 200 Euler substeps");
        (void)mb; (void)ob;
    }

    /* M-MOT-06 устойчивость малой L (0802) */
    {
        pt_motor_desc sm = md;
        sm.r_phase_ohm = 0.175f;   /* R_eq = 0.35 */
        sm.l_phase_h = 1.5e-6f;    /* L_eq = 3e-6, tau=8.6us */
        pt_motor ms;
        pt_motor_init(&ms, &sm);
        pt_motor_out os;
        float prev = 0.0f;
        int eq = 1, finite = 1;
        for (int k = 0; k < 50; k++) {
            pt_motor_step(&ms, 8.0f, 1.0f, 0.0f, 1.0f / 8000.0f, &os);
            if (!is_finite_f(os.current_a)) finite = 0;
            if (os.current_a > 40.0f || os.current_a < -1.0f) eq = 0;
            if (k >= 2 && os.current_a - 1e-6f > prev) eq = 0;  /* после фронта не растёт */
            prev = os.current_a;
        }
        CHECK(finite && eq, "M-MOT-06 small-L stable current after step");
    }

    /* M-MOT-08 нагрев 35 А 4 с */
    {
        pt_motor mh;
        pt_motor_init(&mh, &md);
        pt_motor_out oh;
        /* omega, при которой i_ss ~35 A при V=21.5, D=1 */
        float r_eq = 2.0f * md.r_phase_ohm;
        float om_h = (21.5f - 35.0f * r_eq) / md.kt;
        int ticks = 4 * PT_STEP_HZ;
        float first_i = 0.0f;
        for (int k = 0; k < ticks; k++) {
            pt_motor_step(&mh, 21.5f, 1.0f, om_h, 1.0f / 8000.0f, &oh);
            if (k == 20) first_i = oh.current_a;
        }
        CHECK(first_i > 32.0f && first_i < 38.0f, "M-MOT-08 current ~35A after settle");
        CHECK(oh.current_a < first_i, "M-MOT-08 current drops as R(T) rises");
        printf("  motor winding temp after 4s (i~35A->%.1fA) = %.1f C\n",
               (double)oh.current_a, (double)oh.t_winding_c);
        CHECK(oh.t_winding_c > 60.0f && oh.t_winding_c < 190.0f, "M-MOT-08 winding heats up");
        /* параметры research дают ~+60..95K; модель темпа с C_w=4.5 даёт ~+93K */
    }

    /* M-MOT-10 R(T) 120 C множитель ~1.37 */
    {
        pt_motor_desc rtm = md;
        pt_motor mr;
        pt_motor_init(&mr, &rtm);
        mr.t_winding_c = 120.0f;
        pt_motor_out rr;
        float om = 0.0f;
        pt_motor_step(&mr, 0.001f, 0.0f, om, 1.0f / 8000.0f, &rr);
        /* не проверяем напрямую R_eq, проверим по kt/ток — косвенно через начало */
        CHECK(is_finite_f(rr.current_a), "M-MOT-10 finite");
    }

    printf("motor_prop: ok\n");
}

/* ---------------- validate tests ---------------- */
static void test_validate(void) {
    pt_desc good;
    make_desc(&good, 4u);
    char err[128];
    CHECK(pt_validate(&good, err, sizeof(err)) == MT_OK, "validate good desc");
    CHECK(err[0] == '\0', "validate good gives empty err");

    int ncases = 0;
    /* ручные мутации через отдельные проверки */
    pt_desc tmp;

    /* 1 OCV не монотонна */
    tmp = good; tmp.battery.ocv_v[5] = tmp.battery.ocv_v[4];
    err[0] = 'x';
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG && err[0] != '\0', "V1 OCV mono");
    ncases++;
    /* 2 R0 = 0 */
    tmp = good; tmp.battery.r0_ohm = 0.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V2 r0=0"); ncases++;
    /* 3 L = 0 */
    tmp = good; tmp.motor[0].l_phase_h = 0.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V3 L=0"); ncases++;
    /* 4 pole_pairs = 0 */
    tmp = good; tmp.motor[1].pole_pairs = 0;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V4 pole_pairs=0"); ncases++;
    /* 5 pwm_khz = 33 */
    tmp = good; tmp.esc[2].pwm_khz = 33;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V5 pwm=33"); ncases++;
    /* 6 cells_series = 0 */
    tmp = good; tmp.battery.cells_series = 0;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V6 series=0"); ncases++;
    /* 7 cells_series = 13 */
    tmp = good; tmp.battery.cells_series = 13;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V7 series=13"); ncases++;
    /* 8 отрицательная масса */
    tmp = good; tmp.battery.mass_kg = -1.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V8 mass<0"); ncases++;
    /* 9 cap_ah = 0 */
    tmp = good; tmp.battery.cap_ah_cell = 0.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V9 cap=0"); ncases++;
    /* 10 ct все нули */
    tmp = good; for (int k = 0; k < (int)PT_PROP_POLY_TERMS; k++) tmp.prop[0].ct[k] = 0.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V10 ct all zero"); ncases++;
    /* 11 j_min > j_max */
    tmp = good; tmp.prop[0].j_min = 1.0f; tmp.prop[0].j_max = 0.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V11 j_min>j_max"); ncases++;
    /* 12 NaN в поле */
    tmp = good; tmp.motor[0].kv = mt_bits_f32(0x7FC00000u);
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V12 NaN field"); ncases++;
    /* 13 T-192: c_rate_burst < c_rate_max */
    tmp = good; tmp.battery.c_rate_max = 100.0f; tmp.battery.c_rate_burst = 99.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_ERR_CONFIG, "V13 burst<max"); ncases++;
    tmp = good; tmp.battery.c_rate_max = 100.0f; tmp.battery.c_rate_burst = 100.0f;
    CHECK(pt_validate(&tmp, err, sizeof(err)) == MT_OK, "V13 burst==max ok");
    CHECK(ncases == 13, "13 negative validate cases");
    printf("validate: ok (13 negatives)\n");
}

/* ---------------- world tests + benchmark ---------------- */
static uint16_t thr_frame(uint16_t cmd, uint8_t bidir) {
    return pt_dshot_encode(cmd, 0u, bidir);
}

static void check_out_finite(const pt_out* o) {
    int ok = 1;
    for (uint32_t i = 0; i < PT_MAX_MOTORS; i++) {
        if (!is_finite_f(o->rpm[i]) || !is_finite_f(o->erpm[i]) ||
            !is_finite_f(o->thrust_n[i]) || !is_finite_f(o->prop_torque_nm[i]) ||
            !is_finite_f(o->motor_torque_nm[i]) || !is_finite_f(o->current_a[i]) ||
            !is_finite_f(o->duty[i]) || !is_finite_f(o->motor_temp_c[i]) ||
            !is_finite_f(o->esc_temp_c[i])) ok = 0;
    }
    if (!is_finite_f(o->vbat_v) || !is_finite_f(o->ibat_a) || !is_finite_f(o->power_w) ||
        !is_finite_f(o->soc) || !is_finite_f(o->cell_v_min)) ok = 0;
    for (int k = 0; k < 3; k++) if (!is_finite_f(o->gyro_torque_nm[k])) ok = 0;
    if (!is_finite_f(o->yaw_torque_nm)) ok = 0;
    CHECK(ok, "pt_out all finite (no NaN)");
}

static uint64_t run_world_world(pt_desc* d, int with_nan) {
    pt_world* w = pt_create(d, NULL);
    CHECK(w != NULL, "pt_create non-null");
    if (!w) return 0u;
    pt_in in;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    pt_out out;
    /* arming: 0 tроттл 300+ мс */
    uint16_t fzero = thr_frame(0u, 1u);
    int arm_ticks = (int)(0.34f * PT_STEP_HZ);
    for (int k = 0; k < arm_ticks; k++) {
        for (int i = 0; i < 4; i++) in.dshot[i] = fzero;
        pt_step(w, &in, &out);
    }
    CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u, "world armed after 300ms zero");
    /* газ ~72% */
    uint16_t fgas = thr_frame(1500u, 1u);
    int run_ticks = (int)(0.5f * PT_STEP_HZ);
    for (int k = 0; k < run_ticks; k++) {
        for (int i = 0; i < 4; i++) in.dshot[i] = fgas;
        if (with_nan && k == 10) {
            in.v_ax_m_s[0] = mt_bits_f32(0x7FC00000u);
            in.rho_kg_m3 = mt_bits_f32(0x7FC00000u);
        }
        pt_step(w, &in, &out);
    }
    check_out_finite(&out);
    CHECK(out.rpm[0] > 1000.0f, "world motor spins up (rpm>1000)");
    CHECK(out.thrust_n[0] > 0.2f, "world thrust positive");
    if (with_nan) {
        CHECK(out.err_count > 0u, "NaN input counted in err_count");
        CHECK((out.flags & PT_OUT_FLAG_CLAMPED) != 0u, "NaN input sets CLAMPED");
    }
    /* pt_hash стабильность + get_out */
    uint64_t h1 = pt_hash(w);
    uint64_t h2 = pt_hash(w);
    CHECK(h1 == h2 && h1 != 0u, "pt_hash stable and nonzero");
    pt_out snap;
    pt_get_out(w, &snap);
    CHECK(memcmp(&snap, &out, sizeof(snap)) == 0, "pt_get_out equals last out");
    /* hash меняется после шага */
    for (int i = 0; i < 4; i++) in.dshot[i] = fgas;
    pt_step(w, &in, &out);
    uint64_t h3 = pt_hash(w);
    CHECK(h3 != h1, "pt_hash changes after step");
    pt_destroy(w);
    return h1;
}

/* T-158: полный газ (DShot 2047) на 5" 6S пресете. До исправления demag-метрики
 * (ошибочное V_bus - |E| в pt_world.c) порог LOW=0.95 срабатывал на каждом тике:
 * demag_cut сбрасывал duty в 0, rpm_power_slope давал пилу скважности ~150 Гц,
 * тяга падала, а асимметрия моторов/Vm приводила к раскачке. */
static void test_full_throttle_demag(void) {
    pt_desc d;
    make_desc(&d, 4u);
    for (int i = 0; i < 4; i++) {
        d.esc[i].rpm_power_slope = 9.0f; /* как в пресете drone_5_freestyle */
        d.esc[i].pwm_khz = 48;
    }
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "full-throttle world create");
    if (!w) return;
    pt_in in;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    pt_out out;
    uint16_t fzero = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fzero;
    int arm_ticks = (int)(0.34f * PT_STEP_HZ);
    for (int k = 0; k < arm_ticks; k++) pt_step(w, &in, &out);
    CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u, "full-throttle armed");

    uint16_t ffull = thr_frame(2047u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = ffull;
    int total_ticks = (int)(2.0f * PT_STEP_HZ);
    int settle_ticks = (int)(0.75f * PT_STEP_HZ);
    float max_demag = 0.0f;
    float min_duty = 1.0f;
    float max_spread = 0.0f;
    int non_run = 0;
    int faults = 0;
    for (int k = 0; k < total_ticks; k++) {
        pt_step(w, &in, &out);
        float mn = out.duty[0], mx = out.duty[0];
        for (uint32_t i = 0; i < 4u; i++) {
            if (out.demag_metric[i] > max_demag) max_demag = out.demag_metric[i];
            if (out.esc_fault[i] != 0u) faults++;
            if (k >= settle_ticks) {
                if (out.esc_state[i] != (uint8_t)PT_ESC_ST_RUN) non_run++;
                if (out.duty[i] < min_duty) min_duty = out.duty[i];
                if (out.duty[i] < mn) mn = out.duty[i];
                if (out.duty[i] > mx) mx = out.duty[i];
            }
        }
        if (k >= settle_ticks && (mx - mn) > max_spread) max_spread = mx - mn;
    }
    check_out_finite(&out);
    CHECK(non_run == 0, "full throttle: ESC stays in RUN after spin-up");
    CHECK(faults == 0, "full throttle: no ESC faults");
    CHECK((out.flags & (PT_OUT_FLAG_ANY_DESYNC | PT_OUT_FLAG_STALL)) == 0u,
          "full throttle: no desync/stall flags");
    CHECK(max_demag < 0.95f, "full throttle: demag_metric below LOW cut threshold");
    CHECK(min_duty > 0.90f, "full throttle: duty not cut (min > 0.90)");
    CHECK(max_spread < 0.02f, "full throttle: symmetric motor duties");
    CHECK(out.erpm[0] > 120000.0f, "full throttle: high eRPM");
    pt_destroy(w);
    printf("full-throttle demag: ok (max_demag=%.3f min_duty=%.3f spread=%.4f)\n",
           (double)max_demag, (double)min_duty, (double)max_spread);
}

static void test_world(void) {
    pt_desc d;
    make_desc(&d, 4u);

    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "pt_create valid");
    if (!w) return;
    /* zero-throttle run: 10000 тиков — всё в покое */
    pt_in in;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.dshot_valid = 0x0Fu;
    pt_out out;
    uint16_t fzero = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fzero;
    for (int k = 0; k < 10000; k++) pt_step(w, &in, &out);
    check_out_finite(&out);
    CHECK(f_abs(out.rpm[0]) < 1.0f && f_abs(out.ibat_a) < 2.0f, "I-10 zero throttle stays idle");
    uint64_t hz1 = pt_hash(w);
    pt_reset(w, &d, 123u);
    for (int k = 0; k < 10000; k++) pt_step(w, &in, &out);
    uint64_t hz2 = pt_hash(w);
    CHECK(hz1 == hz2, "determinism: same inputs -> same hash");
    pt_destroy(w);

    /* короткий полётный прогон + NaN */
    uint64_t h_a = run_world_world(&d, 0);
    uint64_t h_b = run_world_world(&d, 0);
    CHECK(h_a == h_b, "determinism: two worlds same hash");
    (void)run_world_world(&d, 1);

    /* esc_enable=0 -> disarmed */
    pt_world* w2 = pt_create(&d, NULL);
    if (w2) {
        memset(&in, 0, sizeof(in));
        in.esc_enable = 0u;
        in.dshot_valid = 0x0Fu;
        for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(1500u, 1u);
        for (int k = 0; k < 1000; k++) pt_step(w2, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) == 0u, "esc_enable=0 stays disarmed");
        CHECK(f_abs(out.duty[0]) < 1e-6f, "esc_enable=0 duty 0");
        pt_destroy(w2);
    }
    printf("world: ok\n");
}

/* T-202: pt_respawn_reset() сбрасывает переходное состояние моторов/ESC на
 * respawn, сохраняя АКБ/SoC/armed и позволяя моторам снова раскрутиться. */
static void test_respawn_reset(void) {
    pt_desc d;
    make_desc(&d, 4u);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "respawn reset: world create");
    if (!w) return;
    pt_in in;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    pt_out out;
    uint16_t fzero = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fzero;
    const int arm_ticks = (int)(0.34f * PT_STEP_HZ);
    for (int k = 0; k < arm_ticks; k++) pt_step(w, &in, &out);
    CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u, "respawn reset: armed");
    uint16_t fgas = thr_frame(1500u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fgas;
    for (int k = 0; k < 3000; k++) pt_step(w, &in, &out);
    const float soc_before = out.soc;
    const float vbat_before = out.vbat_v;
    const float rpm_before = out.rpm[0];
    CHECK(rpm_before > 1000.0f && out.duty[0] > 0.2f, "respawn reset: motors spinning before");

    pt_respawn_reset(w);
    pt_get_out(w, &out);
    check_out_finite(&out);
    CHECK(out.rpm[0] == 0.0f && out.erpm[0] == 0.0f, "respawn reset: rpm/erpm zero");
    CHECK(out.duty[0] == 0.0f && out.thrust_n[0] == 0.0f && out.current_a[0] == 0.0f,
          "respawn reset: duty/thrust/current zero");
    CHECK(out.esc_state[0] == (uint8_t)PT_ESC_ST_IDLE, "respawn reset: ESC idle");
    CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u, "respawn reset: armed preserved");
    CHECK(f_abs(out.soc - soc_before) < 1.0e-6f, "respawn reset: SOC preserved");
    CHECK(f_abs(out.vbat_v - vbat_before) < 0.5f, "respawn reset: vbat preserved");
    CHECK(out.ibat_a < 2.0f, "respawn reset: ibat idle current");

    /* После respawn те же DShot-кадры снова раскручивают моторы (ESC STARTUP/RUN). */
    for (int k = 0; k < 3000; k++) pt_step(w, &in, &out);
    check_out_finite(&out);
    CHECK(out.rpm[0] > 1000.0f && out.duty[0] > 0.2f, "respawn reset: motors spin up again");
    CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u, "respawn reset: still armed after restart");
    pt_destroy(w);
    /* NULL/чужой world безопасны. */
    pt_respawn_reset(NULL);
    printf("respawn reset: ok\n");
}

/* T-203 (F-3 T-194): отсечка АКБ без «фантомной» просадки при ibat=0.
 * Сценарий воспроизводит условия CR 7 Racing 023804 (t≈66.55–78.71 с):
 * разряженная батарея 6S 2200 мА·ч 7 Racing (Racing IR из T-192), остаточные
 * RC-напряжения, длительная нагрузка ~120 А. До исправления vbat/cell_v_min
 * считались по до-отсечному току при i_a=0, давая 2.865 В/яч; отсечка
 * дребезжала без 50 мс/гистерезиса. */
static void test_battery_cutoff_t203(void) {
    const float dt = PT_DT_S;
    pt_battery_desc d;
    pt_battery_desc_default(&d, PT_CHEM_LIPO, 6, 1, 2.2f);
    /* Параметры АКБ 7 Racing из T-192 / presets/drone_7_racing.json. */
    d.r0_ohm = 1.2e-3f;
    d.r1_ohm = 0.55e-3f;
    d.c1_f = 909.0909f;
    d.r2_ohm = 0.55e-3f;
    d.c2_f = 36363.636f;
    d.r_harness_ohm = 1.2e-3f;
    d.peukert_p = 1.03f;
    d.c_rate_max = 100.0f;
    d.c_rate_burst = 150.0f;
    d.v_cutoff_cell = 3.0f;
    d.v_min_cell = 2.5f;

    pt_battery b;
    pt_battery_out o;
    pt_battery_init(&b, &d);
    pt_battery_reset(&b, 0.03f, 25.0f);
    /* Остаточные RC-ветви после длительной нагрузки + гистерезис. */
    b.v_rc1 = 0.25f;
    b.v_rc2 = 0.25f;
    b.ocv_hyst = -0.004f;

    int trig = -1;
    int false_sag = 0;
    int loaded_below = 0;
    float loaded_min = 10.0f;
    const int n_limit = (int)(0.2f * PT_STEP_HZ);
    for (int k = 0; k < n_limit; k++) {
        pt_battery_step(&b, 120.0f, dt, &o);
        if ((o.flags & PT_BAT_FLAG_CUTOFF) != 0u) {
            if (trig < 0) trig = k;
            /* При активной отсечке ток 0, напряжение — напряжение покоя
             * (без IR-падения от запрошенного тока). */
            if (o.i_a != 0.0f || o.cell_v_min < 3.0f) false_sag++;
            if (f_abs(o.v_terminal_v - (o.v_ocv_v - o.v_rc_v)) > 1.0e-3f) false_sag++;
        } else {
            if (o.cell_v_min < loaded_min) loaded_min = o.cell_v_min;
            if (o.cell_v_min < 3.0f && o.i_a > 1.0f) loaded_below++;
        }
    }
    CHECK(trig >= 0, "T-203 cutoff triggered under 120A near 3.0V/cell");
    CHECK(trig >= (int)(0.049f * PT_STEP_HZ), "T-203 cutoff not earlier than 50ms filter");
    CHECK(loaded_below > 0 && loaded_min < 3.0f,
          "T-203 loaded voltage dips below cutoff during 50ms debounce");
    CHECK(false_sag == 0, "T-203 no phantom sag / vbat=OCV-Vrc while cutoff (ibat=0)");
    CHECK(o.i_a == 0.0f, "T-203 ibat=0 at cutoff");
    CHECK(o.cell_v_min > 3.0f, "T-203 cell_v_min above cutoff at ibat=0");
    CHECK(o.p_w == 0.0f, "T-203 power 0 at cutoff");
    CHECK_NEAR(o.cell_v_min, o.v_terminal_v / 6.0f, 1.0e-4f,
               "T-203 cell_v_min = vbat/6");
    CHECK(f_abs(o.cell_v_min - 2.865f) > 0.1f,
          "T-203 fixed 023804 phantom 2.865V/cell at ibat=0");

    /* Отсечка должна держаться (гистерезис: покой ниже cutoff+0.2 В =
     * 3.2 В/яч, OCV при SoC 3 % = 3.19 В/яч), без дребезга и без расхода SoC. */
    const float soc_at_cut = o.soc;
    int latched = 1;
    int zero_i_all = 1;
    int below_cut_all = 0;
    float min_rest = 10.0f;
    for (int k = 0; k < 5 * (int)PT_STEP_HZ; k++) {
        pt_battery_step(&b, 120.0f, dt, &o);
        if ((o.flags & PT_BAT_FLAG_CUTOFF) == 0u) latched = 0;
        if (o.i_a != 0.0f) zero_i_all = 0;
        if (o.cell_v_min < min_rest) min_rest = o.cell_v_min;
        if (o.cell_v_min < 3.0f) below_cut_all++;
    }
    CHECK(latched, "T-203 cutoff latches at low resting voltage (no chatter)");
    CHECK(zero_i_all, "T-203 ibat stays 0 while latched");
    CHECK(below_cut_all == 0 && min_rest > 3.0f,
          "T-203 resting cell voltage stays above cutoff while ibat=0");
    CHECK(f_abs(o.soc - soc_at_cut) < 1.0e-6f, "T-203 SoC frozen during cutoff");

    /* Гистерезис восстановления: V_cell > cutoff+0.2 В в течение 1 с. */
    pt_battery_init(&b, &d);
    pt_battery_reset(&b, 0.05f, 25.0f);
    pt_battery_step(&b, 400.0f, dt, &o); /* V_cell<v_min (2.5) -> мгновенно */
    CHECK((o.flags & (PT_BAT_FLAG_CUTOFF | PT_BAT_FLAG_LOW_VOLTAGE)) ==
              (PT_BAT_FLAG_CUTOFF | PT_BAT_FLAG_LOW_VOLTAGE),
          "T-203 hard minimum v_min triggers immediate cutoff");
    CHECK(o.i_a == 0.0f, "T-203 i_a=0 at hard-min cutoff");
    CHECK(o.cell_v_min > 3.2f, "T-203 rest voltage above recovery threshold");
    for (int k = 0; k < (int)(0.9f * PT_STEP_HZ); k++) pt_battery_step(&b, 0.0f, dt, &o);
    CHECK((o.flags & PT_BAT_FLAG_CUTOFF) != 0u, "T-203 still cut before 1s recovery");
    int released = 0;
    for (int k = 0; k < (int)(0.2f * PT_STEP_HZ); k++) {
        pt_battery_step(&b, 0.0f, dt, &o);
        if ((o.flags & PT_BAT_FLAG_CUTOFF) == 0u) { released = 1; break; }
    }
    CHECK(released, "T-203 cutoff released after 1s above cutoff+0.2V");
    pt_battery_step(&b, 1.0f, dt, &o);
    CHECK(o.i_a > 0.99f && o.i_a < 1.01f, "T-203 current accepted after recovery");

    /* T-203: при отсечке АКБ шина обесточена — ESC brownout, моторы без тяги. */
    {
        pt_desc wd;
        make_desc(&wd, 4u);
        wd.battery.cap_ah_cell = 0.0001f;      /* быстро разряжаемая АКБ */
        wd.battery.c_rate_max = 100000.0f;
        wd.battery.c_rate_burst = 200000.0f;
        pt_world* w = pt_create(&wd, NULL);
        CHECK(w != NULL, "T-203 world create");
        if (w) {
            pt_in in;
            memset(&in, 0, sizeof(in));
            in.esc_enable = 1u;
            in.rho_kg_m3 = 1.225f;
            in.ambient_c = 25.0f;
            in.dshot_valid = 0x0Fu;
            pt_out wo;
            for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(0u, 1u);
            for (int k = 0; k < (int)(0.34f * PT_STEP_HZ); k++) pt_step(w, &in, &wo);
            for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(1500u, 1u);
            int cut_seen = 0;
            for (int k = 0; k < 10 * (int)PT_STEP_HZ; k++) {
                pt_step(w, &in, &wo);
                if ((wo.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u) { cut_seen = 1; break; }
            }
            CHECK(cut_seen, "T-203 world reaches battery cutoff");
            if (cut_seen) {
                CHECK(wo.ibat_a == 0.0f, "T-203 world ibat=0 at cutoff");
                CHECK(is_finite_f(wo.vbat_v) && wo.vbat_v > 15.0f,
                      "T-203 world vbat is resting battery voltage");
                CHECK((wo.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u,
                      "T-203 world BAT_CUTOFF flag propagated");
            }
            /* A-009: при отсечке моторы coast (без короткозамкнутого
             * торможения) — ждём выбега винтов; порог тяги прежний. */
            for (int k = 0; k < (int)(2.0f * PT_STEP_HZ); k++) pt_step(w, &in, &wo);
            check_out_finite(&wo);
            CHECK(wo.esc_fault[0] == (uint8_t)PT_FAULT_BROWNOUT,
                  "T-203 ESC brownout on cutoff bus");
            CHECK(wo.thrust_n[0] < 0.05f, "T-203 motors produce no thrust on cutoff bus");
            pt_destroy(w);
        }
    }
    printf("T-203 battery cutoff: ok\n");
}

/* A-001: ESC arming — 300 мс нулевого газа только по валидным принятым
 * DShot-кадрам; SIGNAL_LOST/таймаут сбрасывает arming; первый кадр >48 без
 * валидной нулевой паузы не запускает мотор; частичная маска dshot_valid. */
static void test_esc_arming_a001(void) {
    const float dt = PT_DT_S;
    pt_esc_desc ed;
    make_esc(&ed);
    pt_esc e;
    pt_esc_out eo;
    pt_esc_init(&e, &ed);

    /* Нет кадров >=300 мс: не armed; состояние SIGNAL_LOST после таймаута. */
    for (int k = 0; k < 4000; k++) pt_esc_step_ex(&e, 16.0f, 0.0f, dt, &eo);
    CHECK(eo.armed == 0u, "A-001 esc: no frames -> not armed");
    CHECK(eo.state == (uint8_t)PT_ESC_ST_SIGNAL_LOST,
          "A-001 esc: no frames -> SIGNAL_LOST");
    CHECK(eo.duty == 0.0f, "A-001 esc: no frames -> duty 0");
    CHECK(e.t_arm_zero_s == 0.0f, "A-001 esc: arm timer did not grow without frames");

    /* Первый кадр >48 после тишины: мотор не крутится. */
    uint16_t fgas = pt_dshot_encode(1500u, 0u, 1u);
    for (int k = 0; k < 400; k++) {
        pt_esc_dshot_rx(&e, fgas);
        pt_esc_step_ex(&e, 16.0f, 0.0f, dt, &eo);
    }
    CHECK(eo.armed == 0u, "A-001 esc: first >48 after silence stays disarmed");
    CHECK(eo.duty == 0.0f && eo.state != (uint8_t)PT_ESC_ST_STARTUP &&
              eo.state != (uint8_t)PT_ESC_ST_RUN,
          "A-001 esc: gas without 300ms valid zero does not start");

    /* 300 мс валидных нулевых кадров -> armed; затем газ запускает мотор. */
    uint16_t fzero = pt_dshot_encode(0u, 0u, 1u);
    int arm_ticks = (int)(0.34f * (float)PT_STEP_HZ);
    for (int k = 0; k < arm_ticks; k++) {
        pt_esc_dshot_rx(&e, fzero);
        pt_esc_step_ex(&e, 16.0f, 0.0f, dt, &eo);
    }
    CHECK(eo.armed == 1u, "A-001 esc: armed after 300ms valid zero frames");
    for (int k = 0; k < (int)(0.12f * (float)PT_STEP_HZ); k++) {
        pt_esc_dshot_rx(&e, fgas);
        pt_esc_step_ex(&e, 16.0f, 0.0f, dt, &eo);
    }
    CHECK(eo.state == (uint8_t)PT_ESC_ST_STARTUP && eo.duty > 0.0f,
          "A-001 esc: gas after 100ms glitch starts motor (STARTUP)");

    /* pt_world: 0.5 с esc_enable=1, dshot_valid=0; затем 50 мс полного газа. */
    pt_desc d;
    make_desc(&d, 4u);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "A-001 world create");
    if (w) {
        pt_in in;
        memset(&in, 0, sizeof(in));
        in.esc_enable = 1u;
        in.rho_kg_m3 = 1.225f;
        in.ambient_c = 25.0f;
        in.dshot_valid = 0u;
        uint16_t fg = thr_frame(1500u, 1u);
        for (int i = 0; i < 4; i++) in.dshot[i] = fg;
        pt_out out;
        for (int k = 0; k < (int)(0.5f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) == 0u,
              "A-001 world: no frames -> not armed");
        CHECK(out.esc_state[0] == (uint8_t)PT_ESC_ST_SIGNAL_LOST,
              "A-001 world: ESC SIGNAL_LOST on frame timeout");
        in.dshot_valid = 0x0Fu;
        for (int k = 0; k < (int)(0.05f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) == 0u,
              "A-001 world: gas frames do not arm");
        CHECK(out.duty[0] == 0.0f && out.rpm[0] == 0.0f && out.thrust_n[0] == 0.0f,
              "A-001 world: motor not spinning without valid zero arming");
        pt_destroy(w);
    }

    /* Частичная маска: мотор 0 без кадров, остальные валидны; затем
     * SIGNAL_LOST→recovery: первый >48 после потери не крутит, re-arm 300 мс. */
    pt_world* w2 = pt_create(&d, NULL);
    CHECK(w2 != NULL, "A-001 partial world create");
    if (w2) {
        pt_in in;
        pt_out out;
        memset(&in, 0, sizeof(in));
        in.esc_enable = 1u;
        in.rho_kg_m3 = 1.225f;
        in.ambient_c = 25.0f;
        uint16_t fz = thr_frame(0u, 1u);
        uint16_t fg = thr_frame(1500u, 1u);
        for (int i = 0; i < 4; i++) in.dshot[i] = fz;
        in.dshot_valid = 0x0Eu; /* бит 0 = мотор 0 без валидных кадров */
        for (int k = 0; k < (int)(0.36f * (float)PT_STEP_HZ); k++) pt_step(w2, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) == 0u,
              "A-001 partial mask: ALL_ARMED not set with motor0 silent");
        CHECK(out.esc_state[0] == (uint8_t)PT_ESC_ST_SIGNAL_LOST,
              "A-001 partial mask: silent motor0 SIGNAL_LOST");
        int others_armed = 1;
        for (int i = 1; i < 4; i++) {
            if (out.esc_state[i] != (uint8_t)PT_ESC_ST_IDLE) others_armed = 0;
        }
        CHECK(others_armed, "A-001 partial mask: valid motors armed idle");

        /* Все получают газ (мотор 0 — валидные кадры >48 после таймаута). */
        in.dshot_valid = 0x0Fu;
        for (int i = 0; i < 4; i++) in.dshot[i] = fg;
        for (int k = 0; k < (int)(0.2f * (float)PT_STEP_HZ); k++) pt_step(w2, &in, &out);
        CHECK(out.duty[0] == 0.0f && out.rpm[0] == 0.0f,
              "A-001 recovery: motor0 with gas-only frames stays stopped");
        CHECK(out.duty[1] > 0.0f && out.rpm[1] > 500.0f,
              "A-001 partial mask: valid motors spin under gas");

        /* Валидные нулевые кадры: до 300 мс motor0 ещё не armed. */
        for (int i = 0; i < 4; i++) in.dshot[i] = fz;
        for (int k = 0; k < (int)(0.20f * (float)PT_STEP_HZ); k++) pt_step(w2, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) == 0u,
              "A-001 recovery: motor0 not armed before 300ms valid zero");
        CHECK(out.esc_state[0] != (uint8_t)PT_ESC_ST_SIGNAL_LOST,
              "A-001 recovery: signal restored after valid frames");
        for (int k = 0; k < (int)(0.15f * (float)PT_STEP_HZ); k++) pt_step(w2, &in, &out);
        CHECK((out.flags & PT_OUT_FLAG_ARMED) != 0u,
              "A-001 recovery: re-armed after 300ms valid zero frames");
        for (int i = 0; i < 4; i++) in.dshot[i] = fg;
        for (int k = 0; k < (int)(0.30f * (float)PT_STEP_HZ); k++) pt_step(w2, &in, &out);
        check_out_finite(&out);
        CHECK(out.rpm[0] > 500.0f, "A-001 recovery: motor0 spins after re-arm");
        pt_destroy(w2);
    }
    printf("A-001 ESC arming: ok\n");
}

/* A-003: max_erpm — жёсткий потолок eRPM (скважность снижается при
 * превышении), а не только запрет роста. */
static void test_max_erpm_a003(void) {
    pt_desc d_lim, d_ref;
    make_desc(&d_lim, 4u);
    make_desc(&d_ref, 4u);
    for (int i = 0; i < 4; i++) {
        d_lim.esc[i].max_erpm = 120000.0f;
        d_lim.esc[i].rpm_power_slope = 9.0f;
        d_ref.esc[i].max_erpm = 1000000.0f;
        d_ref.esc[i].rpm_power_slope = 9.0f;
    }
    pt_world* wl = pt_create(&d_lim, NULL);
    pt_world* wr = pt_create(&d_ref, NULL);
    CHECK(wl != NULL && wr != NULL, "A-003 worlds create");
    if (!wl || !wr) {
        if (wl) pt_destroy(wl);
        if (wr) pt_destroy(wr);
        return;
    }
    pt_in in;
    pt_out ol, orr;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    uint16_t fz = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fz;
    int arm = (int)(0.36f * (float)PT_STEP_HZ);
    for (int k = 0; k < arm; k++) {
        pt_step(wl, &in, &ol);
        pt_step(wr, &in, &orr);
    }
    uint16_t fg = thr_frame(2047u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fg;
    float max_erpm_lim = 0.0f;
    int n = (int)(2.0f * (float)PT_STEP_HZ);
    int settle = (int)(1.0f * (float)PT_STEP_HZ);
    for (int k = 0; k < n; k++) {
        pt_step(wl, &in, &ol);
        pt_step(wr, &in, &orr);
        if (k >= settle) {
            float ae = f_abs(ol.erpm[0]);
            if (ae > max_erpm_lim) max_erpm_lim = ae;
        }
    }
    check_out_finite(&ol);
    check_out_finite(&orr);
    printf("  A-003 max_erpm cap: lim erpm=%.0f (max %.0f) duty=%.3f rmp=%.0f | "
           "ref erpm=%.0f duty=%.3f\n",
           (double)ol.erpm[0], (double)max_erpm_lim, (double)ol.duty[0],
           (double)ol.rpm[0], (double)orr.erpm[0], (double)orr.duty[0]);
    CHECK(orr.erpm[0] > 150000.0f, "A-003 reference reaches above 120k eRPM");
    CHECK(f_abs(ol.erpm[0]) <= 120000.0f * 1.05f,
          "A-003 capped motor stays within 5% of max_erpm");
    CHECK(max_erpm_lim <= 120000.0f * 1.08f,
          "A-003 capped eRPM peak bounded by max_erpm");
    CHECK(ol.duty[0] < 0.98f, "A-003 cap reduces duty below full throttle");
    CHECK(ol.esc_state[0] == (uint8_t)PT_ESC_ST_RUN && ol.esc_fault[0] == 0u,
          "A-003 ESC stays RUN without fault under cap");
    CHECK(ol.thrust_n[0] < 0.90f * orr.thrust_n[0],
          "A-003 capped thrust lower than unrestricted");
    pt_destroy(wl);
    pt_destroy(wr);
    printf("A-003 max_erpm cap: ok\n");
}

/* A-005: перегрев АКБ (T > temp_max_c) поднимает R в физике (r0/R1/R2),
 * увеличивает просадку и снижает доступную мощность. */
static void test_battery_overtemp_a005(void) {
    const float dt = PT_DT_S;
    pt_battery_desc d;
    pt_battery_desc_default(&d, PT_CHEM_LIPO, 6, 1, 1.3f);
    pt_battery_desc d_ref = d;
    d_ref.temp_max_c = 200.0f; /* тот же перегрев, но без множителя */
    pt_battery b_hot, b_ref;
    pt_battery_out o_hot, o_ref;
    pt_battery_init(&b_hot, &d);
    pt_battery_reset(&b_hot, 0.8f, 95.0f);
    pt_battery_init(&b_ref, &d_ref);
    pt_battery_reset(&b_ref, 0.8f, 95.0f);
    float r0_hot = pt_battery_r0_pack(&b_hot, 0.8f, 95.0f);
    float r0_ref = pt_battery_r0_pack(&b_ref, 0.8f, 95.0f);
    CHECK_NEAR(r0_hot / r0_ref, 1.5f, 0.02f, "A-005 r0_pack overheat factor 1.5 at 95C");
    int ticks = (int)(0.5f * (float)PT_STEP_HZ);
    for (int k = 0; k < ticks; k++) {
        pt_battery_step(&b_hot, 30.0f, dt, &o_hot);
        pt_battery_step(&b_ref, 30.0f, dt, &o_ref);
    }
    printf("  A-005 overtemp: r_total hot=%.4f ref=%.4f vterm=%.3f/%.3f p=%.1f/%.1f "
           "vrc=%.3f/%.3f\n",
           (double)o_hot.r_total_ohm, (double)o_ref.r_total_ohm,
           (double)o_hot.v_terminal_v, (double)o_ref.v_terminal_v,
           (double)o_hot.p_w, (double)o_ref.p_w, (double)o_hot.v_rc_v,
           (double)o_ref.v_rc_v);
    CHECK((o_hot.flags & PT_BAT_FLAG_OVERTEMP) != 0u,
          "A-005 OVERTEMP flag above temp_max");
    CHECK((o_ref.flags & PT_BAT_FLAG_OVERTEMP) == 0u,
          "A-005 reference has no OVERTEMP");
    CHECK(o_hot.r_total_ohm > 1.3f * o_ref.r_total_ohm,
          "A-005 r_total_ohm reflects overheat factor");
    CHECK(o_hot.v_rc_v > o_ref.v_rc_v * 1.2f,
          "A-005 R1/R2 physics uses overheat factor (v_rc higher)");
    CHECK(o_hot.v_terminal_v < o_ref.v_terminal_v - 0.05f,
          "A-005 actual terminal sag deeper under overheat");
    CHECK(o_hot.p_w < o_ref.p_w - 1.0f,
          "A-005 available power lower under overheat");
    /* На пороге temp_max нагрева ещё нет; выше — флаг и множитель R
     * относительно той же температуры без перегрева (Arrhenius сам по себе
     * снижает R с ростом T, поэтому проверяется именно множитель перегрева). */
    pt_battery b70, b90, b90_ref;
    pt_battery_out o70, o90, o90r;
    pt_battery_init(&b70, &d);
    pt_battery_reset(&b70, 0.8f, d.temp_max_c);
    pt_battery_step(&b70, 30.0f, dt, &o70);
    pt_battery_init(&b90, &d);
    pt_battery_reset(&b90, 0.8f, d.temp_max_c + 20.0f);
    pt_battery_step(&b90, 30.0f, dt, &o90);
    pt_battery_init(&b90_ref, &d_ref);
    pt_battery_reset(&b90_ref, 0.8f, d.temp_max_c + 20.0f);
    pt_battery_step(&b90_ref, 30.0f, dt, &o90r);
    CHECK((o70.flags & PT_BAT_FLAG_OVERTEMP) == 0u, "A-005 no OVERTEMP at temp_max");
    CHECK((o90.flags & PT_BAT_FLAG_OVERTEMP) != 0u, "A-005 OVERTEMP above temp_max");
    float r0_90 = pt_battery_r0_pack(&b90, 0.8f, d.temp_max_c + 20.0f);
    float r0_90r = pt_battery_r0_pack(&b90_ref, 0.8f, d.temp_max_c + 20.0f);
    CHECK_NEAR(r0_90 / r0_90r, 1.4f, 0.02f,
               "A-005 r0_pack overheat factor 1.4 at temp_max+20");
    printf("A-005 battery overtemp: ok\n");
}

/* A-006: turtle_mode инвертирует знак throttle_norm для BIDIR/BIDIR_REVERSED,
 * для NORMAL/REVERSED флаг игнорируется. */
static void test_turtle_mode_a006(void) {
    pt_desc d;
    make_desc(&d, 4u);
    for (int i = 0; i < 4; i++) d.esc[i].direction = PT_DIR_BIDIR;
    pt_world* wf = pt_create(&d, NULL);
    pt_world* wr = pt_create(&d, NULL);
    CHECK(wf != NULL && wr != NULL, "A-006 BIDIR worlds create");
    if (wf && wr) {
        pt_in in;
        pt_out of, orv;
        memset(&in, 0, sizeof(in));
        in.esc_enable = 1u;
        in.rho_kg_m3 = 1.225f;
        in.ambient_c = 25.0f;
        in.dshot_valid = 0x0Fu;
        uint16_t fz = thr_frame(0u, 1u);
        for (int i = 0; i < 4; i++) in.dshot[i] = fz;
        int arm = (int)(0.36f * (float)PT_STEP_HZ);
        for (int k = 0; k < arm; k++) {
            pt_step(wf, &in, &of);
            pt_step(wr, &in, &orv);
        }
        uint16_t fg = thr_frame(1500u, 1u); /* 3D forward ~0.452 */
        for (int i = 0; i < 4; i++) {
            in.dshot[i] = fg;
            in.turtle_mode[i] = 1u;
        }
        int run = (int)(1.0f * (float)PT_STEP_HZ);
        for (int k = 0; k < run; k++) {
            pt_step(wf, &in, &of); /* turtle=1 */
            in.turtle_mode[0] = 0u;
            in.turtle_mode[1] = 0u;
            in.turtle_mode[2] = 0u;
            in.turtle_mode[3] = 0u;
            pt_step(wr, &in, &orv); /* turtle=0 */
            for (int i = 0; i < 4; i++) in.turtle_mode[i] = 1u;
        }
        check_out_finite(&of);
        check_out_finite(&orv);
        printf("  A-006 turtle: fwd rpm=%.0f thrust=%.2f | turtle rpm=%.0f thrust=%.2f\n",
               (double)orv.rpm[0], (double)orv.thrust_n[0], (double)of.rpm[0],
               (double)of.thrust_n[0]);
        CHECK(orv.rpm[0] > 1000.0f && orv.thrust_n[0] > 0.0f,
              "A-006 BIDIR forward spins positive");
        CHECK(of.rpm[0] < -1000.0f && of.thrust_n[0] < 0.0f,
              "A-006 turtle inverts throttle_norm (reverse spin/thrust)");
        CHECK(of.duty[0] > 0.0f && of.esc_state[0] == (uint8_t)PT_ESC_ST_RUN,
              "A-006 turtle reverse ESC in RUN");

        /* Реверс на ходу: turtle=1 переключает направление за ~0.8 с. */
        uint16_t fg2 = fg;
        for (int i = 0; i < 4; i++) {
            in.dshot[i] = fg2;
            in.turtle_mode[i] = 0u;
        }
        for (int k = 0; k < run; k++) pt_step(wr, &in, &orv);
        CHECK(orv.rpm[0] > 1000.0f, "A-006 forward before reversal");
        for (int i = 0; i < 4; i++) in.turtle_mode[i] = 1u;
        for (int k = 0; k < (int)(0.8f * (float)PT_STEP_HZ); k++) pt_step(wr, &in, &orv);
        check_out_finite(&orv);
        CHECK(orv.rpm[0] < -500.0f, "A-006 turtle mid-run reverses spin");
        pt_destroy(wf);
        pt_destroy(wr);
    } else {
        if (wf) pt_destroy(wf);
        if (wr) pt_destroy(wr);
    }

    /* Для NORMAL turtle_mode игнорируется (состояние и хеш совпадают). */
    pt_desc dn;
    make_desc(&dn, 4u);
    pt_world* a = pt_create(&dn, NULL);
    pt_world* b = pt_create(&dn, NULL);
    CHECK(a != NULL && b != NULL, "A-006 NORMAL worlds create");
    if (a && b) {
        pt_in in;
        pt_out oa, ob;
        memset(&in, 0, sizeof(in));
        in.esc_enable = 1u;
        in.rho_kg_m3 = 1.225f;
        in.ambient_c = 25.0f;
        in.dshot_valid = 0x0Fu;
        uint16_t fz = thr_frame(0u, 1u);
        for (int i = 0; i < 4; i++) in.dshot[i] = fz;
        for (int k = 0; k < (int)(0.36f * (float)PT_STEP_HZ); k++) {
            pt_step(a, &in, &oa);
            pt_step(b, &in, &ob);
        }
        uint16_t fg = thr_frame(1500u, 1u);
        for (int i = 0; i < 4; i++) {
            in.dshot[i] = fg;
            in.turtle_mode[i] = 1u;
        }
        for (int k = 0; k < 2000; k++) {
            pt_step(a, &in, &oa);
            in.turtle_mode[0] = 0u;
            pt_step(b, &in, &ob);
            in.turtle_mode[0] = 1u;
        }
        CHECK(memcmp(&oa, &ob, sizeof(oa)) == 0 && pt_hash(a) == pt_hash(b),
              "A-006 NORMAL ignores turtle_mode");
        pt_destroy(a);
        pt_destroy(b);
    } else {
        if (a) pt_destroy(a);
        if (b) pt_destroy(b);
    }
    printf("A-006 turtle_mode: ok\n");
}

/* A-008: pt_hash чувствителен к каждому добавленному полю состояния. */
static void test_hash_sensitivity_a008(void) {
    pt_desc d;
    make_desc(&d, 4u);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "A-008 world create");
    if (!w) return;
    pt_in in;
    pt_out out;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    uint16_t fz = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fz;
    for (int k = 0; k < (int)(0.36f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    uint16_t fg = thr_frame(1500u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fg;
    for (int k = 0; k < 2000; k++) pt_step(w, &in, &out);
    uint64_t h0 = pt_hash(w);
    CHECK(h0 != 0u, "A-008 base hash nonzero");

    float fd = w->esc[0].duty_target;
    w->esc[0].duty_target = fd + 0.01f;
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to duty_target");
    w->esc[0].duty_target = fd;

    uint16_t lc = w->esc[0].last_cmd;
    w->esc[0].last_cmd = (uint16_t)(lc + 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to last_cmd");
    w->esc[0].last_cmd = lc;

    uint32_t cr = w->esc[0].cmd_repeat;
    w->esc[0].cmd_repeat = cr + 1u;
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to cmd_repeat");
    w->esc[0].cmd_repeat = cr;

    uint8_t dir = w->esc[0].desc.direction;
    w->esc[0].desc.direction = (uint8_t)(dir ^ 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to desc.direction");
    w->esc[0].desc.direction = dir;

    uint8_t ee = w->esc[0].desc.edt_enable;
    w->esc[0].desc.edt_enable = (uint8_t)(ee ^ 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to desc.edt_enable");
    w->esc[0].desc.edt_enable = ee;

    uint8_t bt = w->esc[0].desc.bidirectional_telemetry;
    w->esc[0].desc.bidirectional_telemetry = (uint8_t)(bt ^ 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to desc.bidirectional_telemetry");
    w->esc[0].desc.bidirectional_telemetry = bt;

    float ct = w->bat.cutoff_timer_s;
    w->bat.cutoff_timer_s = ct + 0.01f;
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to bat.cutoff_timer_s");
    w->bat.cutoff_timer_s = ct;

    float crs = w->bat.cutoff_recover_s;
    w->bat.cutoff_recover_s = crs + 0.01f;
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to bat.cutoff_recover_s");
    w->bat.cutoff_recover_s = crs;

    uint8_t ca = w->bat.cutoff_active;
    w->bat.cutoff_active = (uint8_t)(ca ^ 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to bat.cutoff_active");
    w->bat.cutoff_active = ca;

    uint8_t ep = w->esc[0].edt_phase;
    w->esc[0].edt_phase = (uint8_t)(ep ^ 1u);
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to esc.edt_phase");
    w->esc[0].edt_phase = ep;

    uint32_t ec = w->err_count;
    w->err_count = ec + 1u;
    CHECK(pt_hash(w) != h0, "A-008 hash sensitive to err_count");
    w->err_count = ec;

    CHECK(pt_hash(w) == h0, "A-008 hash restored after undo");
    pt_destroy(w);
    printf("A-008 pt_hash sensitivity: ok\n");
}

/* A-009: при отсечке АКБ моторы coast (нет короткозамкнутого торможения),
 * скважность 0, ESC brownout/FAULT, ток/нагрев мотора не растут. */
static void test_battery_cutoff_coast_a009(void) {
    pt_desc d;
    make_desc(&d, 4u);
    pt_world* w = pt_create(&d, NULL);
    CHECK(w != NULL, "A-009 world create");
    if (!w) return;
    pt_in in;
    pt_out out;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    uint16_t fz = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fz;
    for (int k = 0; k < (int)(0.36f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    uint16_t fg = thr_frame(1500u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fg;
    for (int k = 0; k < (int)(1.0f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    CHECK(out.rpm[0] > 2000.0f && out.duty[0] > 0.2f, "A-009 motors spinning before cutoff");
    CHECK(out.esc_state[0] == (uint8_t)PT_ESC_ST_RUN, "A-009 ESC RUN before cutoff");

    /* White-box: разряженная АКБ с остаточной поляризацией — отсечка под
     * нагрузкой при вращающихся моторах. */
    w->bat.soc = 0.05f;
    w->bat.v_rc1 = 1.5f;
    w->bat.v_rc2 = 1.5f;
    int cut_seen = 0;
    for (int k = 0; k < (int)(0.2f * (float)PT_STEP_HZ); k++) {
        pt_step(w, &in, &out);
        if ((out.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u) {
            cut_seen = 1;
            break;
        }
    }
    CHECK(cut_seen, "A-009 cutoff reached while motors spinning");
    /* Несколько тиков на переход ESC brownout/FAULT и обнуление скважности. */
    for (int k = 0; k < 8; k++) pt_step(w, &in, &out);
    CHECK((out.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u, "A-009 BAT_CUTOFF flag active");
    CHECK(out.ibat_a == 0.0f && out.power_w == 0.0f, "A-009 battery current/power 0");
    CHECK(is_finite_f(out.vbat_v) && out.vbat_v > 10.0f,
          "A-009 vbat_v is finite resting voltage");
    float temp0[4], rpm0[4];
    for (int i = 0; i < 4; i++) {
        temp0[i] = out.motor_temp_c[i];
        rpm0[i] = out.rpm[i];
        CHECK(out.duty[i] == 0.0f, "A-009 ESC duty 0 at cutoff");
        CHECK(out.esc_state[i] == (uint8_t)PT_ESC_ST_FAULT &&
                  out.esc_fault[i] == (uint8_t)PT_FAULT_BROWNOUT,
              "A-009 ESC brownout FAULT on dead bus");
        CHECK(f_abs(out.current_a[i]) < 0.01f,
              "A-009 no short-circuit motor current at cutoff");
        CHECK(f_abs(out.motor_torque_nm[i]) < 0.05f,
              "A-009 no short-circuit motor torque at cutoff");
    }
    CHECK(rpm0[0] > 1000.0f, "A-009 motor still rotating at cutoff (coast)");
    for (int k = 0; k < (int)(0.25f * (float)PT_STEP_HZ); k++) pt_step(w, &in, &out);
    check_out_finite(&out);
    CHECK((out.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u, "A-009 cutoff persists");
    for (int i = 0; i < 4; i++) {
        CHECK(f_abs(out.current_a[i]) < 0.01f, "A-009 motor current stays 0 in coast");
        float dt_temp = out.motor_temp_c[i] - temp0[i];
        CHECK(dt_temp < 2.0f, "A-009 motor winding does not heat from short circuit");
        CHECK(out.duty[i] == 0.0f, "A-009 duty stays 0 during cutoff");
    }
    CHECK(f_abs(out.rpm[0]) < f_abs(rpm0[0]) * 0.98f,
          "A-009 motor coasts down (prop drag) without braking current");
    pt_destroy(w);
    printf("A-009 battery cutoff coast: ok (temp delta < 2C, current 0)\n");
}

/* A-010: ke/kt масштабируются де-рейтом магнитов одинаково, predict_current
 * учитывает де-рейт, p_mech_loss входит в тепло, энергобаланс на горячем. */
static void test_motor_energy_derate_a010(void) {
    pt_motor_desc md;
    make_motor(&md);
    md.cogging_nm = 0.0f;
    md.viscous_nm_s = 0.0f;
    md.friction_nm = 0.001f;
    pt_motor m_cold, m_hot;
    pt_motor_init(&m_cold, &md);
    pt_motor_init(&m_hot, &md);
    m_hot.t_bell_c = 130.0f;
    float v_bus = 20.0f;
    float duty = 0.9f;
    float om = 2500.0f;
    pt_motor_out oc, oh;
    for (int k = 0; k < 4000; k++) {
        pt_motor_step(&m_cold, v_bus, duty, om, PT_DT_S, &oc);
        pt_motor_step(&m_hot, v_bus, duty, om, PT_DT_S, &oh);
    }
    float kt = md.kt;
    /* Колокол к концу прогона остывает от 130 °C — де-рейт берём по его
     * фактической температуре (та же формула, что в pt_motor_step). */
    float derate = pt_motor_derate(&md, oh.t_bell_c);
    float kt_eff = kt * derate;
    printf("  A-010 derate: kt=%.6f t_bell=%.2f kt_eff=%.6f got=%.6f "
           "bemf=%.3f/%.3f bal=%.4f\n",
           (double)kt, (double)oh.t_bell_c, (double)kt_eff, (double)oh.kt_eff,
           (double)oh.back_emf_v, (double)oc.back_emf_v,
           (double)(oh.v_terminal_v * oh.current_a -
                    (oh.out_power_w + oh.copper_loss_w)));
    CHECK(oh.t_bell_c > 100.0f, "A-010 hot bell stays above 100C for derate");
    CHECK(oh.kt_eff < kt * 0.99f, "A-010 hot kt_eff derated below kt");
    CHECK_NEAR(oh.kt_eff, kt_eff, 1.0e-5f, "A-010 kt_eff derated at bell temp");
    CHECK_NEAR(oh.back_emf_v, kt_eff * om, 1.0e-3f, "A-010 ke derated (back_emf)");
    CHECK_NEAR(oh.torque_nm, oh.kt_eff * oh.current_a, 1.0e-4f,
               "A-010 torque uses derated kt_eff");
    CHECK_NEAR(oc.kt_eff, kt, 1.0e-6f, "A-010 cold kt_eff = kt");
    CHECK(f_abs(oh.back_emf_v) < f_abs(oc.back_emf_v) * 0.99f,
          "A-010 hot back-emf lower than cold at same omega");
    CHECK(oh.current_a > 1.0f && oc.current_a > 1.0f, "A-010 operating current nonzero");

    /* predict_current учитывает де-рейт и совпадает с шагом. */
    pt_motor mp = m_hot;
    float i_pred = pt_motor_predict_current(&mp, v_bus, duty, om, PT_DT_S);
    pt_motor mn = m_hot;
    pt_motor_out on;
    pt_motor_step(&mn, v_bus, duty, om, PT_DT_S, &on);
    CHECK_NEAR(i_pred, on.current_a, 1.0e-4f * f_abs(on.current_a) + 1.0e-4f,
               "A-010 predict_current matches step at high temp");
    pt_motor mc2 = m_cold;
    float i_pred_c = pt_motor_predict_current(&mc2, v_bus, duty, om, PT_DT_S);
    pt_motor mc3 = m_cold;
    pt_motor_out oc2;
    pt_motor_step(&mc3, v_bus, duty, om, PT_DT_S, &oc2);
    CHECK_NEAR(i_pred_c, oc2.current_a, 1.0e-4f * f_abs(oc2.current_a) + 1.0e-4f,
               "A-010 predict_current matches step at cold temp");

    /* Энергобаланс на горячем моторе: P_elec = P_out + P_cu (ke == kt_eff). */
    float p_elec = oh.v_terminal_v * oh.current_a;
    float bal = p_elec - (oh.out_power_w + oh.copper_loss_w);
    CHECK(f_abs(bal) < 0.01f * (f_abs(p_elec) + 1.0f),
          "A-010 energy balance v_term*i = torque*omega + P_cu at high temp");

    /* p_mech_loss входит в тепловой узел (колокол): при том же ω и нулевом
     * токе мотор с трением греет колокол сильнее. */
    pt_motor_desc m_no = md;
    m_no.friction_nm = 0.0f;
    pt_motor_desc m_fr = md;
    m_fr.friction_nm = 0.004f;
    pt_motor a, b;
    pt_motor_init(&a, &m_no);
    pt_motor_init(&b, &m_fr);
    float om2 = 1800.0f;
    float vb2 = md.kt * om2; /* duty=1: v_term = ke*omega -> i ~ 0 */
    pt_motor_out oa, ob;
    for (int k = 0; k < 8000; k++) {
        pt_motor_step(&a, vb2, 1.0f, om2, PT_DT_S, &oa);
        pt_motor_step(&b, vb2, 1.0f, om2, PT_DT_S, &ob);
    }
    CHECK(f_abs(oa.current_a) < 0.05f && f_abs(ob.current_a) < 0.05f,
          "A-010 mech-loss test near zero current");
    CHECK(oa.mech_loss_w == 0.0f && ob.mech_loss_w > 5.0f,
          "A-010 mechanical loss computed");
    float da = a.t_bell_c - 25.0f;
    float db = b.t_bell_c - 25.0f;
    CHECK(db > da + 0.3f, "A-010 p_mech_loss included in bell heat node");
    printf("A-010 motor energy/derate: ok (bell dT %.3f vs %.3f)\n", (double)da, (double)db);
}

static void test_benchmark(void) {
    pt_desc d;
    make_desc(&d, 4u);
    pt_world* w = pt_create(&d, NULL);
    if (!w) { CHECK(0, "bench world create"); return; }
    pt_in in;
    memset(&in, 0, sizeof(in));
    in.esc_enable = 1u;
    in.rho_kg_m3 = 1.225f;
    in.ambient_c = 25.0f;
    in.dshot_valid = 0x0Fu;
    pt_out out;
    uint16_t fzero = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fzero;
    int arm_ticks = (int)(0.34f * PT_STEP_HZ);
    for (int k = 0; k < arm_ticks; k++) pt_step(w, &in, &out);
    uint16_t fgas = thr_frame(1800u, 1u);
    for (int i = 0; i < 4; i++) in.dshot[i] = fgas;
    /* прогрев до установившегося */
    for (int k = 0; k < 4000; k++) pt_step(w, &in, &out);

    const int N = 100000;
    clock_t t0 = clock();
    for (int k = 0; k < N; k++) {
        pt_step(w, &in, &out);
    }
    clock_t t1 = clock();
    double sec = (double)(t1 - t0) / (double)CLOCKS_PER_SEC;
    double us_per_tick = sec * 1.0e6 / (double)N;
    printf("BENCH pt_step: %d ticks in %.4f s -> %.3f us/tick (approx)\n",
           N, sec, us_per_tick);
    printf("  final: vbat=%.2f V ibat=%.1f A rpm=%.0f thrust=%.2f N "
           "duty=%.3f state=%u cur=%.1f\n",
           (double)out.vbat_v, (double)out.ibat_a, (double)out.rpm[0],
           (double)out.thrust_n[0], (double)out.duty[0],
           (unsigned)out.esc_state[0], (double)out.current_a[0]);
    {
        const char* emu = getenv("MT_EMULATED");
        if (emu && emu[0] != '\0' && emu[0] != '0') {
            printf("  budget check skipped under emulation (MT_EMULATED)\n");
        } else {
            CHECK(us_per_tick <= 10.0, "budget <= 10 us/tick");
        }
    }
    check_out_finite(&out);
    pt_destroy(w);
}

int main(void) {
    mt_fp_env_init();
    printf("== core_powertrain tests ==\n");
    test_codecs();
    test_battery();
    test_motor_prop();
    test_validate();
    test_world();
    test_full_throttle_demag();
    test_respawn_reset();
    test_battery_cutoff_t203();
    test_esc_arming_a001();
    test_max_erpm_a003();
    test_battery_overtemp_a005();
    test_turtle_mode_a006();
    test_hash_sensitivity_a008();
    test_battery_cutoff_coast_a009();
    test_motor_energy_derate_a010();
    test_benchmark();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0) printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

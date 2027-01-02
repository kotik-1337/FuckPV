/* test_presets.c — тесты JSON-загрузчика пресетов (mt_preset, T-002).
 * Покрывает: загрузку 3 пресетов (3"/5"/7") через load_file/load_text + cp_validate,
 * ключевые параметры (масса, моторы, thrust_axis, батарея, винт), эквивалентность 5"
 * пресета mt_default_desc с перечнем отличий, негативные кейсы (битый JSON, отсутствующие/
 * неизвестные поля, NaN/типы/enum/диапазоны, длинные строки, переполнение буфера ошибок,
 * глубокая вложенность), детерминизм парсинга, общие объекты motor/esc/prop на 4 мотора,
 * висение (±2 % от mg) и статическую тягу полного газа для каждого пресета.
 */
#include "mt_preset.h"
#include "mt_default_desc.h"
#include "mt_api/core_math.h"
#include "mt_api/core_physics.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

static char* slurp(const char* path, size_t* out_len) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    size_t n = (size_t)sz;
    char* buf = (char*)malloc(n + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    size_t rd = fread(buf, 1u, n, f);
    fclose(f);
    if (rd != n) {
        free(buf);
        return NULL;
    }
    buf[n] = '\0';
    if (out_len) *out_len = n;
    return buf;
}

static char* replace_once(const char* src, const char* find, const char* repl) {
    const char* p = strstr(src, find);
    if (!p) return NULL;
    size_t slen = strlen(src);
    size_t flen = strlen(find);
    size_t rlen = strlen(repl);
    size_t off = (size_t)(p - src);
    size_t nlen = slen - flen + rlen;
    char* out = (char*)malloc(nlen + 1u);
    if (!out) return NULL;
    memcpy(out, src, off);
    memcpy(out + off, repl, rlen);
    memcpy(out + off + rlen, p + flen, slen - (off + flen));
    out[nlen] = '\0';
    return out;
}

static char* remove_line_with(const char* src, const char* needle) {
    const char* p = strstr(src, needle);
    if (!p) return NULL;
    const char* ls = p;
    while (ls > src && ls[-1] != '\n') ls--;
    const char* le = p;
    while (*le != '\0' && *le != '\n') le++;
    if (*le == '\n') le++;
    size_t slen = strlen(src);
    size_t keep = (size_t)(ls - src) + (slen - (size_t)(le - src));
    char* out = (char*)malloc(keep + 1u);
    if (!out) return NULL;
    memcpy(out, src, (size_t)(ls - src));
    memcpy(out + (ls - src), le, slen - (size_t)(le - src));
    out[keep] = '\0';
    return out;
}

static char* replace_all(const char* src, const char* find, const char* repl) {
    size_t flen = strlen(find);
    size_t rlen = strlen(repl);
    if (flen == 0u) return NULL;
    size_t out_len = 0u;
    size_t hits = 0u;
    const char* p = src;
    const char* hit = NULL;
    while ((hit = strstr(p, find)) != NULL) {
        out_len += (size_t)(hit - p) + rlen;
        p = hit + flen;
        hits++;
    }
    if (hits == 0u) return NULL;
    out_len += strlen(p);
    char* out = (char*)malloc(out_len + 1u);
    if (!out) return NULL;
    char* q = out;
    p = src;
    while ((hit = strstr(p, find)) != NULL) {
        size_t pre = (size_t)(hit - p);
        memcpy(q, p, pre);
        q += pre;
        memcpy(q, repl, rlen);
        q += rlen;
        p = hit + flen;
    }
    strcpy(q, p);
    return out;
}

static size_t skip_ws_at(const char* s, size_t len, size_t i) {
    while (i < len) {
        char c = s[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') i++;
        else break;
    }
    return i;
}

static size_t scan_matching(const char* s, size_t len, size_t open_idx, char open, char close) {
    int depth = 0;
    size_t i = open_idx;
    while (i < len) {
        char c = s[i];
        if (c == '"') {
            i++;
            while (i < len) {
                if (s[i] == '\\') {
                    i += 2u;
                    continue;
                }
                if (s[i] == '"') {
                    i++;
                    break;
                }
                i++;
            }
            continue;
        }
        if (c == open) depth++;
        else if (c == close) {
            depth--;
            if (depth == 0) return i;
        }
        i++;
    }
    return (size_t)-1;
}

static char* collapse_array(const char* text, size_t len, const char* key) {
    char pat[64];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* p = strstr(text, pat);
    if (!p) return NULL;
    size_t i = (size_t)(p - text) + strlen(pat);
    while (i < len && text[i] != '[') i++;
    if (i >= len) return NULL;
    size_t arr_open = i;
    size_t arr_close = scan_matching(text, len, arr_open, '[', ']');
    if (arr_close == (size_t)-1) return NULL;
    size_t obj_start = skip_ws_at(text, len, arr_open + 1u);
    if (obj_start >= len || text[obj_start] != '{') return NULL;
    size_t obj_end = scan_matching(text, len, obj_start, '{', '}');
    if (obj_end == (size_t)-1) return NULL;
    size_t obj_len = obj_end - obj_start + 1u;
    size_t tail = len - (arr_close + 1u);
    size_t nlen = arr_open + obj_len + tail;
    char* out = (char*)malloc(nlen + 1u);
    if (!out) return NULL;
    memcpy(out, text, arr_open);
    memcpy(out + arr_open, text + obj_start, obj_len);
    memcpy(out + arr_open + obj_len, text + arr_close + 1u, tail);
    out[nlen] = '\0';
    return out;
}

static int st_finite(const cp_state* s) {
    int ok = 1;
    ok &= mt_is_finite(s->pose.pos.x) && mt_is_finite(s->pose.pos.y) &&
          mt_is_finite(s->pose.pos.z);
    ok &= mt_is_finite(s->pose.vel.x) && mt_is_finite(s->pose.vel.y) &&
          mt_is_finite(s->pose.vel.z);
    ok &= mt_is_finite(s->accel_body.x) && mt_is_finite(s->accel_body.y) &&
          mt_is_finite(s->accel_body.z);
    ok &= mt_is_finite(s->gyro_body.x) && mt_is_finite(s->gyro_body.y) &&
          mt_is_finite(s->gyro_body.z);
    ok &= mt_is_finite(s->vbat_v) && mt_is_finite(s->ibat_a) && mt_is_finite(s->soc) &&
          mt_is_finite(s->airspeed_m_s) && mt_is_finite(s->energy_used_wh) &&
          mt_is_finite(s->g_load) && mt_is_finite(s->height_agl_m) &&
          mt_is_finite(s->impact_energy_j);
    for (int i = 0; i < 4; i++) {
        ok &= mt_is_finite(s->rpm[i]) && mt_is_finite(s->erpm[i]) &&
              mt_is_finite(s->motor_cmd_applied[i]) && mt_is_finite(s->thrust_n[i]) &&
              mt_is_finite(s->thrust_eff_n[i]) && mt_is_finite(s->torque_nm[i]) &&
              mt_is_finite(s->esc_temp_c[i]) && mt_is_finite(s->v_i_m_s[i]);
    }
    return ok;
}

/* ---------------- загрузка и параметры пресетов ---------------- */

typedef struct {
    const char* path;
    const char* label;
    double dry_mass;
    double batt_mass;
    int cells;
    double kv;
    double prop_d;
} preset_expect;

static const preset_expect PRESETS[4] = {
    { "presets/drone_3_cinewhoop.json", "3in_cine", 0.190, 0.092, 4, 3850.0, 0.076 },
    { "presets/drone_5_freestyle.json", "5in_free", 0.425, 0.203, 6, 1750.0, 0.12954 },
    { "presets/drone_7_longrange.json", "7in_lr", 0.640, 0.455, 6, 1300.0, 0.1778 },
    { "presets/drone_tinywhoop_75.json", "75mm_whoop", 0.025, 0.014, 1, 25000.0, 0.040 },
};

static void test_load_all(cp_desc out[4], const char* const paths[4]) {
    for (int p = 0; p < 4; p++) {
        const preset_expect* ex = &PRESETS[p];
        size_t len = 0;
        char* text = slurp(paths[p], &len);
        CHECK(text != NULL, "preset file readable");
        if (!text) continue;
        cp_desc d;
        char err[512];
        err[0] = '\0';
        mt_status stf = mt_preset_load_file(paths[p], &d, err, sizeof(err));
        if (stf != MT_OK) printf("load_file %s: status=%d err=%s\n", paths[p], (int)stf, err);
        CHECK(stf == MT_OK, "load_file -> MT_OK");
        char verr[512];
        CHECK(cp_validate(&d, verr, sizeof(verr)) == MT_OK, "cp_validate loaded preset");
        CHECK(d.struct_size == (uint32_t)sizeof(cp_desc), "struct_size");
        CHECK(d.abi_version == CP_API_VERSION, "abi_version");
        CHECK(d.master_seed == 1u, "master_seed default 1");

        cp_desc d2;
        CHECK(mt_preset_load_text(text, len, &d2, err, sizeof(err)) == MT_OK,
              "load_text -> MT_OK");
        CHECK(memcmp(&d, &d2, sizeof(d)) == 0, "file and text load identical");
        CHECK(d.body.dry_mass_kg > 0.0f, "dry_mass > 0");
        CHECK_NEAR(d.body.dry_mass_kg, ex->dry_mass, 1e-6, "dry_mass expected");
        CHECK_NEAR(d.body.battery_mass_kg, ex->batt_mass, 1e-6, "battery_mass expected");
        CHECK_NEAR(d.body.dry_mass_kg + d.body.battery_mass_kg,
                   ex->dry_mass + ex->batt_mass, 1e-6, "AUW expected");
        float ax = d.body.thrust_axis[0], ay = d.body.thrust_axis[1],
              az = d.body.thrust_axis[2];
        float an = mt_sqrt(ax * ax + ay * ay + az * az);
        CHECK_NEAR(an, 1.0, 1e-6, "thrust_axis unit");
        CHECK(d.body.thrust_axis[2] < 0.0f, "thrust_axis -Z FRD");
        int spin_ok = 1, arm_ok = 1;
        for (int i = 0; i < 4; i++) {
            if (!(mt_fabsf(d.body.spin_dir[i]) > 0.5f)) spin_ok = 0;
            if (!mt_is_finite(d.body.arm_pos_m[i][0])) arm_ok = 0;
        }
        CHECK(spin_ok, "spin_dir 4 motors");
        int spin_canon = 1;
        for (int i = 0; i < 4; i++) {
            float want = (i < 2) ? 1.0f : -1.0f;
            if (!(d.body.spin_dir[i] == want)) spin_canon = 0;
            if (!(d.powertrain.spin_dir[i] == want)) spin_canon = 0;
        }
        CHECK(spin_canon, "spin_dir canon {+1,+1,-1,-1} (ADR-024)");
        CHECK(arm_ok, "arm_pos_m 4 motors finite");
        CHECK(d.body.arm_pos_m[0][0] > 0.0f && d.body.arm_pos_m[1][0] < 0.0f,
              "arm_pos FR/RL geometry");
        CHECK(d.body.inertia_kgm2[0] > 0.0f && d.body.inertia_kgm2[1] > 0.0f &&
              d.body.inertia_kgm2[2] > 0.0f, "inertia > 0");
        CHECK(d.body.drag_area_m2[0] > 0.0f && d.body.drag_area_m2[1] > 0.0f &&
              d.body.drag_area_m2[2] > 0.0f, "drag_area > 0");
        CHECK(d.body.ground_effect_max >= 1.0f, "ground_effect_max");
        CHECK(d.body.collision_mask != 0u, "collision_mask");
        CHECK(d.body.contact_iterations >= 1u, "contact_iterations");

        CHECK(d.powertrain.format_version == PT_API_VERSION, "pt format_version");
        CHECK(d.powertrain.motor_count == 4u, "4 motors");
        CHECK(d.powertrain.battery.cells_series == (uint8_t)ex->cells, "battery cells");
        CHECK(d.powertrain.battery.cap_ah_cell > 0.0f, "battery cap > 0");
        int ocv_mono = 1;
        for (uint32_t i = 1; i < PT_OCV_POINTS; i++) {
            if (!(d.powertrain.battery.ocv_v[i] > d.powertrain.battery.ocv_v[i - 1u]))
                ocv_mono = 0;
        }
        CHECK(ocv_mono, "OCV 21 points monotonic");
        int motors_ok = 1, esc_ok = 1, props_ok = 1;
        for (uint32_t i = 0; i < 4; i++) {
            if (!(d.powertrain.motor[i].kv > 0.0f) ||
                !(d.powertrain.motor[i].r_phase_ohm > 0.0f))
                motors_ok = 0;
            if (d.powertrain.esc[i].pwm_khz != 24u && d.powertrain.esc[i].pwm_khz != 48u &&
                d.powertrain.esc[i].pwm_khz != 96u)
                esc_ok = 0;
            if (!(d.powertrain.prop[i].diameter_m > 0.0f) ||
                !(d.powertrain.prop[i].ct[0] > 0.0f))
                props_ok = 0;
        }
        CHECK(motors_ok, "4 motors valid");
        CHECK(esc_ok, "4 ESCs valid");
        CHECK(props_ok, "4 props valid");
        CHECK_NEAR(d.powertrain.motor[0].kv, ex->kv, 1e-3, "motor kv expected");
        CHECK_NEAR(d.powertrain.prop[0].diameter_m, ex->prop_d, 1e-6, "prop diameter");
        out[p] = d;
        printf("preset[%s]: mass=%.3f kg cells=%u kv=%.0f propD=%.5f m k_wash=%.2f "
               "dragZ=%.3f\n",
               ex->label, (double)(d.body.dry_mass_kg + d.body.battery_mass_kg),
               (unsigned)d.powertrain.battery.cells_series,
               (double)d.powertrain.motor[0].kv, (double)d.powertrain.prop[0].diameter_m,
               (double)d.body.k_wash, (double)d.body.drag_area_m2[2]);
        free(text);
    }
}

/* ---------------- 5" JSON vs mt_default_desc ---------------- */

static void cmp_diff_f(const char* name, float a, float b, int* diffs) {
    if (!(a == b)) {
        (*diffs)++;
        printf("  diff %-30s preset=%.9g default=%.9g\n", name, (double)a, (double)b);
    }
}

static void test_equiv_5(const cp_desc* jd) {
    cp_desc dd;
    mt_default_desc(&dd);
    int diffs = 0;
    cmp_diff_f("body.spin_dir[0]", jd->body.spin_dir[0], dd.body.spin_dir[0], &diffs);
    cmp_diff_f("body.spin_dir[1]", jd->body.spin_dir[1], dd.body.spin_dir[1], &diffs);
    cmp_diff_f("body.spin_dir[2]", jd->body.spin_dir[2], dd.body.spin_dir[2], &diffs);
    cmp_diff_f("body.spin_dir[3]", jd->body.spin_dir[3], dd.body.spin_dir[3], &diffs);
    cmp_diff_f("body.ground_y_m", jd->body.ground_y_m, dd.body.ground_y_m, &diffs);
    cmp_diff_f("body.prop_radius_m", jd->body.prop_radius_m, dd.body.prop_radius_m, &diffs);
    cmp_diff_f("pt.spin_dir[2]", jd->powertrain.spin_dir[2],
               dd.powertrain.spin_dir[2], &diffs);
    cmp_diff_f("pt.spin_dir[3]", jd->powertrain.spin_dir[3],
               dd.powertrain.spin_dir[3], &diffs);
    cmp_diff_f("bat.mass_kg", jd->powertrain.battery.mass_kg,
               dd.powertrain.battery.mass_kg, &diffs);
    cmp_diff_f("bat.c_rate_max", jd->powertrain.battery.c_rate_max,
               dd.powertrain.battery.c_rate_max, &diffs);
    cmp_diff_f("bat.c_rate_burst", jd->powertrain.battery.c_rate_burst,
               dd.powertrain.battery.c_rate_burst, &diffs);
    cmp_diff_f("bat.c1_f", jd->powertrain.battery.c1_f,
               dd.powertrain.battery.c1_f, &diffs);
    cmp_diff_f("bat.c2_f", jd->powertrain.battery.c2_f,
               dd.powertrain.battery.c2_f, &diffs);
    cmp_diff_f("esc.bidir_telem", (float)jd->powertrain.esc[0].bidirectional_telemetry,
               (float)dd.powertrain.esc[0].bidirectional_telemetry, &diffs);
    cmp_diff_f("esc.edt_div", (float)jd->powertrain.esc[0].edt_div,
               (float)dd.powertrain.esc[0].edt_div, &diffs);
    cmp_diff_f("esc.brake_strength", jd->powertrain.esc[0].brake_strength,
               dd.powertrain.esc[0].brake_strength, &diffs);
    cmp_diff_f("esc.temp_prot_c", jd->powertrain.esc[0].temp_prot_c,
               dd.powertrain.esc[0].temp_prot_c, &diffs);
    cmp_diff_f("esc.rds_on_ohm", jd->powertrain.esc[0].rds_on_ohm,
               dd.powertrain.esc[0].rds_on_ohm, &diffs);
    cmp_diff_f("esc.thermal_c_j_per_k", jd->powertrain.esc[0].thermal_c_j_per_k,
               dd.powertrain.esc[0].thermal_c_j_per_k, &diffs);
    cmp_diff_f("esc.thermal_r_k_per_w", jd->powertrain.esc[0].thermal_r_k_per_w,
               dd.powertrain.esc[0].thermal_r_k_per_w, &diffs);
    cmp_diff_f("esc.thermal_r_static_k_per_w", jd->powertrain.esc[0].thermal_r_static_k_per_w,
               dd.powertrain.esc[0].thermal_r_static_k_per_w, &diffs);
    printf("5in preset vs default: %d field differences listed above\n", diffs);

    /* T-005-frames-fix: 5" freestyle перекалиброван по реальной сборке (Apex 5,
     * 2306.5 1750KV, 6S 1300 130C/160C) и больше не равен легаси mt_default_desc
     * по массам/геометрии/инерции/моторам/пропам/АКБ (A-014); общие константы
     * аэродинамики и согласованные значения проверяются явно. */
    CHECK(jd->body.dry_mass_kg == 0.425f, "5F dry_mass calibrated 0.425");
    CHECK(jd->body.battery_mass_kg == 0.203f, "5F battery_mass calibrated 0.203");
    CHECK(jd->body.inertia_kgm2[0] == 0.0020f && jd->body.inertia_kgm2[1] == 0.0020f &&
          jd->body.inertia_kgm2[2] == 0.0031f, "5F inertia component estimate");
    CHECK(memcmp(jd->body.drag_area_m2, dd.body.drag_area_m2, sizeof(dd.body.drag_area_m2))
          == 0, "eq drag_area");
    CHECK(jd->body.k_wash == dd.body.k_wash, "eq k_wash");
    CHECK(jd->body.k_interference == dd.body.k_interference, "eq k_interference");
    CHECK(jd->body.propwash_gain == dd.body.propwash_gain, "eq propwash_gain");
    CHECK(jd->body.vrs_gain == dd.body.vrs_gain, "eq vrs_gain");
    CHECK(jd->body.ground_effect_max == dd.body.ground_effect_max, "eq ground_effect_max");
    CHECK(jd->body.ground_h_min_frac == dd.body.ground_h_min_frac, "eq ground_h_min_frac");
    CHECK(jd->body.gravity_m_s2 == dd.body.gravity_m_s2, "eq gravity");
    CHECK(jd->body.rho_kg_m3 == dd.body.rho_kg_m3, "eq rho");
    CHECK(jd->body.body_radius_m == dd.body.body_radius_m, "eq body_radius");
    CHECK(jd->body.body_half_len_m == dd.body.body_half_len_m, "eq body_half_len");
    CHECK(jd->body.crash_energy_j == dd.body.crash_energy_j, "eq crash_energy");
    CHECK(jd->body.prop_crash_energy_j == dd.body.prop_crash_energy_j,
          "eq prop_crash_energy");
    CHECK(jd->body.arm_pos_m[0][0] == 0.07955f && jd->body.arm_pos_m[0][1] == 0.07955f &&
          jd->body.arm_pos_m[1][0] == -0.07955f && jd->body.arm_pos_m[1][1] == -0.07955f,
          "5F arm_pos calibrated (Apex 5, 225 mm)");
    CHECK(memcmp(jd->body.thrust_axis, dd.body.thrust_axis, sizeof(dd.body.thrust_axis))
          == 0, "eq thrust_axis");
    int motors_equal = 1, props_equal = 1;
    for (int i = 1; i < 4; i++) {
        if (memcmp(&jd->powertrain.motor[i], &jd->powertrain.motor[0],
                   sizeof(jd->powertrain.motor[0])) != 0) motors_equal = 0;
        if (memcmp(&jd->powertrain.prop[i], &jd->powertrain.prop[0],
                   sizeof(jd->powertrain.prop[0])) != 0) props_equal = 0;
    }
    CHECK(motors_equal, "5F 4 motors equal");
    CHECK(props_equal, "5F 4 props equal");
    CHECK(jd->powertrain.motor[0].kv == 1750.0f &&
          jd->powertrain.motor[0].kt == 0.005457f &&
          jd->powertrain.motor[0].pole_pairs == 7u,
          "5F motor 2306.5 1750KV 12N14P");
    CHECK(jd->powertrain.prop[0].diameter_m == 0.12954f &&
          jd->powertrain.prop[0].mass_kg == 0.0042f &&
          jd->powertrain.prop[0].inertia_kgm2 == 0.0000110f &&
          jd->powertrain.prop[0].gyro_inertia_kgm2 == 0.0000088f &&
          jd->powertrain.prop[0].ct[0] == 0.169f &&
          jd->powertrain.prop[0].cp[0] == 0.093f,
          "5F prop 51466V2 calibrated");
    CHECK(jd->powertrain.battery.chemistry == dd.powertrain.battery.chemistry,
          "eq battery chemistry");
    CHECK(jd->powertrain.battery.cells_series == dd.powertrain.battery.cells_series,
          "eq battery cells");
    CHECK(jd->powertrain.battery.cap_ah_cell == dd.powertrain.battery.cap_ah_cell,
          "eq battery cap");
    CHECK(memcmp(jd->powertrain.battery.ocv_v, dd.powertrain.battery.ocv_v,
                 sizeof(dd.powertrain.battery.ocv_v)) == 0, "eq battery OCV");
    CHECK(memcmp(jd->powertrain.arm_pos_m, jd->body.arm_pos_m,
                 sizeof(jd->body.arm_pos_m)) == 0, "5F pt arm_pos == body arm_pos");
    /* ADR-001-frames-fix: default desc and legacy 5in preset have zero duct fields. */
    CHECK(dd.body.duct_thrust_gain == 0.0f && dd.body.duct_ref_speed_m_s == 0.0f &&
          dd.body.duct_drag_area_m2[0] == 0.0f && dd.body.duct_drag_area_m2[1] == 0.0f &&
          dd.body.duct_drag_area_m2[2] == 0.0f && dd.body.duct_momentum_drag_k == 0.0f,
          "default desc duct_* zeros");
    CHECK(jd->body.duct_thrust_gain == 0.0f && jd->body.duct_ref_speed_m_s == 0.0f &&
          jd->body.duct_drag_area_m2[0] == 0.0f && jd->body.duct_drag_area_m2[1] == 0.0f &&
          jd->body.duct_drag_area_m2[2] == 0.0f && jd->body.duct_momentum_drag_k == 0.0f,
          "5in preset duct_* zeros");
}

/* ---------------- негативные кейсы ---------------- */

static void expect_fail(const char* label, const char* json, mt_status want,
                        const char* needle) {
    cp_desc d;
    char err[512];
    err[0] = '\0';
    mt_status st = mt_preset_load_text(json, strlen(json), &d, err, sizeof(err));
    checks++;
    if (st != want) {
        printf("FAIL: %s status=%d want=%d err='%s'\n", label, (int)st, (int)want, err);
        fails++;
        return;
    }
    if (err[0] == '\0') {
        printf("FAIL: %s empty err message\n", label);
        fails++;
        return;
    }
    if (needle && strstr(err, needle) == NULL) {
        printf("FAIL: %s err='%s' missing '%s'\n", label, err, needle);
        fails++;
        return;
    }
    printf("  neg ok: %-26s -> %s\n", label, err);
}

static void mut_fail(const char* label, const char* base, const char* find,
                     const char* repl, mt_status want, const char* needle) {
    char* s = replace_once(base, find, repl);
    checks++;
    if (!s) {
        printf("FAIL: mutate %s: pattern not found: %s\n", label, find);
        fails++;
        return;
    }
    expect_fail(label, s, want, needle);
    free(s);
}

static void mut_fail_all(const char* label, const char* base, const char* find,
                         const char* repl, mt_status want, const char* needle) {
    char* s = replace_all(base, find, repl);
    checks++;
    if (!s) {
        printf("FAIL: mutate_all %s: pattern not found: %s\n", label, find);
        fails++;
        return;
    }
    expect_fail(label, s, want, needle);
    free(s);
}

static void test_negative(const char* text) {
    cp_desc d;
    char err[64];
    CHECK(mt_preset_load_text(NULL, 0u, &d, err, sizeof(err)) == MT_ERR_INVALID &&
          err[0] != '\0', "NULL json rejected");
    CHECK(mt_preset_load_text("", 0u, &d, err, sizeof(err)) == MT_ERR_INVALID &&
          err[0] != '\0', "empty json rejected");
    CHECK(mt_preset_load_text("{}", 2u, NULL, err, sizeof(err)) == MT_ERR_INVALID &&
          err[0] != '\0', "NULL out rejected");
    CHECK(mt_preset_load_file("no/such/preset.json", &d, err, sizeof(err)) ==
          MT_ERR_INVALID && err[0] != '\0', "missing file rejected");
    CHECK(mt_preset_load_file(NULL, &d, err, sizeof(err)) == MT_ERR_INVALID,
          "NULL path rejected");

    expect_fail("truncated object", "{", MT_ERR_INVALID, "expected object key string");
    expect_fail("bad token", "{\"a\": @}", MT_ERR_INVALID, "unexpected character");
    expect_fail("leading zero", "{\"a\": 01}", MT_ERR_INVALID, "leading zero");
    expect_fail("root not object", "[1,2,3]", MT_ERR_INVALID, "root");

    mut_fail("NaN literal", text, "\"dry_mass_kg\": 0.425", "\"dry_mass_kg\": NaN",
             MT_ERR_INVALID, "unexpected character");
    mut_fail("Infinity literal", text, "\"dry_mass_kg\": 0.425",
             "\"dry_mass_kg\": Infinity", MT_ERR_INVALID, "unexpected character");
    mut_fail("number overflow", text, "\"dry_mass_kg\": 0.425",
             "\"dry_mass_kg\": 1e999", MT_ERR_INVALID, "out of float range");
    mut_fail("number as string", text, "\"dry_mass_kg\": 0.425",
             "\"dry_mass_kg\": \"heavy\"", MT_ERR_INVALID, "must be a number");
    mut_fail("unknown body field", text, "\"body\": {",
             "\"body\": {\n    \"bogus_field\": 1,", MT_ERR_INVALID,
             "unknown field 'bogus_field'");
    mut_fail("unknown root field", text, "\"format_version\": 2,",
             "\"format_version\": 2,\n  \"bogus_root\": 1,", MT_ERR_INVALID,
             "unknown field 'bogus_root'");
    mut_fail("missing body", text, "\"body\": {", "\"bodyx\": {", MT_ERR_INVALID,
             "missing required field 'body'");
    mut_fail("duplicate key", text, "\"format_version\": 2,",
             "\"format_version\": 2,\n  \"format_version\": 2,", MT_ERR_INVALID,
             "duplicate object key");
    mut_fail("bad chemistry id", text, "\"chemistry_id\": 0,",
             "\"chemistry_id\": 9,", MT_ERR_INVALID, "out of range");
    mut_fail("chemistry mismatch", text, "\"chemistry\": \"lipo\",",
             "\"chemistry\": \"liion\",", MT_ERR_INVALID, "does not match");
    mut_fail("bad chemistry name", text, "\"chemistry\": \"lipo\",",
             "\"chemistry\": \"lithium\",", MT_ERR_INVALID, "must be lipo");
    mut_fail("thrust_axis len", text, "\"thrust_axis\": [0.0, 0.0, -1.0]",
             "\"thrust_axis\": [0.0, -1.0]", MT_ERR_INVALID, "array of 3");
    mut_fail("thrust_axis not unit", text, "\"thrust_axis\": [0.0, 0.0, -1.0]",
             "\"thrust_axis\": [0.0, 0.0, -2.0]", MT_ERR_CONFIG, "thrust_axis");
    mut_fail("negative dry mass", text, "\"dry_mass_kg\": 0.425",
             "\"dry_mass_kg\": -1.0", MT_ERR_CONFIG, "dry_mass_kg");
    mut_fail("bad pole_pairs", text, "\"pole_pairs\": 7,", "\"pole_pairs\": 0,",
             MT_ERR_INVALID, "out of range");
    mut_fail("bad esc pwm", text, "\"pwm_khz\": 48,", "\"pwm_khz\": 50,",
             MT_ERR_INVALID, "must be 24, 48 or 96");
    mut_fail("bad prop blades", text, "\"blades\": 3,", "\"blades\": 1,",
             MT_ERR_INVALID, "out of range");
    mut_fail("bad motor_count", text, "\"motor_count\": 4,", "\"motor_count\": 2,",
             MT_ERR_INVALID, "must be 4");
    mut_fail("bad kind", text, "\"kind\": \"pt_drone\"", "\"kind\": \"pt_motor\"",
             MT_ERR_INVALID, "pt_drone");
    mut_fail("bad root version", text, "\"format_version\": 2,",
             "\"format_version\": 1,", MT_ERR_INVALID, "must be 2");
    mut_fail("spin_dir not +-1", text, "\"spin_dir\": [1.0, 1.0, -1.0, -1.0],",
             "\"spin_dir\": [2.0, 1.0, -1.0, -1.0],", MT_ERR_INVALID, "spin_dir");
    mut_fail("spin_dir degenerate", text, "\"spin_dir\": [1.0, 1.0, -1.0, -1.0],",
             "\"spin_dir\": [1.0, -1.0, 1.0, -1.0],", MT_ERR_INVALID, "spin_dir");
    mut_fail("bad unicode escape", text, "\"class\": \"5in_freestyle_6s\"",
             "\"class\": \"5\\u00G0\"", MT_ERR_INVALID, "invalid \\u escape");
    mut_fail("unpaired surrogate", text, "\"class\": \"5in_freestyle_6s\"",
             "\"class\": \"\\uD800\"", MT_ERR_INVALID, "unpaired high surrogate");

    char* no_kwash = remove_line_with(text, "\"k_wash\"");
    checks++;
    if (!no_kwash) {
        printf("FAIL: remove_line_with k_wash pattern missing\n");
        fails++;
    } else {
        expect_fail("missing field k_wash", no_kwash, MT_ERR_INVALID, "k_wash");
        free(no_kwash);
    }

    size_t tlen = strlen(text);
    char* trail = (char*)malloc(tlen + 2u);
    if (trail) {
        memcpy(trail, text, tlen);
        trail[tlen] = 'x';
        trail[tlen + 1u] = '\0';
        expect_fail("trailing garbage", trail, MT_ERR_INVALID, "trailing characters");
        free(trail);
    } else {
        CHECK(0, "malloc trail");
    }

    {
        size_t big = 20000u;
        char* j = (char*)malloc(big + 512u);
        if (!j) {
            CHECK(0, "malloc long string");
        } else {
            int n = snprintf(j, big + 160u,
                             "{\"format_version\":2,\"kind\":\"pt_drone\",\"name\":\"");
            memset(j + n, 'a', big);
            n += (int)big;
            size_t remaining = (big + 160u) - (size_t)n;
            snprintf(j + n, remaining, "\",\"body\":{},\"powertrain\":{}}");
            expect_fail("too long string", j, MT_ERR_INVALID, "string too long");
            free(j);
        }
    }
    {
        char deep[256];
        size_t pos = 0u;
        for (int i = 0; i < 64; i++) deep[pos++] = '[';
        deep[pos++] = '1';
        for (int i = 0; i < 64; i++) deep[pos++] = ']';
        deep[pos] = '\0';
        expect_fail("deep nesting", deep, MT_ERR_INVALID, "nesting too deep");
    }
    {
        struct {
            char buf[8];
            unsigned char guard[16];
        } g;
        memset(&g, 0x5A, sizeof(g));
        memset(g.buf, 0xAA, sizeof(g.buf));
        cp_desc dd;
        mt_preset_load_text("{bad", 4u, &dd, g.buf, sizeof(g.buf));
        int guard_ok = 1;
        for (size_t i = 0; i < sizeof(g.guard); i++) {
            if (g.guard[i] != 0x5A) guard_ok = 0;
        }
        CHECK(guard_ok, "small err buffer no overflow");
    }
}

/* ---------------- A-007: перекрёстная валидация body <-> powertrain ---------------- */

static void test_cross_validation(const char* text) {
    /* Классы рассинхрона дублирующихся полей body/powertrain: загрузчик
     * обязан вернуть ошибку валидации (MT_ERR_CONFIG/MT_ERR_INVALID), а не MT_OK. */
    mut_fail("x: battery_mass", text, "\"battery_mass_kg\": 0.203,",
             "\"battery_mass_kg\": 0.205,", MT_ERR_CONFIG, "battery_mass_kg");
    mut_fail("x: arm_pos body", text, "[0.07955, 0.07955, 0.0],",
             "[0.0900, 0.07955, 0.0],", MT_ERR_CONFIG, "arm_pos_m");
    mut_fail("x: spin_dir body", text, "\"spin_dir\": [1.0, 1.0, -1.0, -1.0],",
             "\"spin_dir\": [-1.0, -1.0, 1.0, 1.0],", MT_ERR_CONFIG, "spin_dir");
    mut_fail("x: prop_radius", text, "\"prop_radius_m\": 0.06477,",
             "\"prop_radius_m\": 0.07000,", MT_ERR_CONFIG, "prop_radius_m");
    mut_fail("x: arm_len", text, "\"arm_len_m\": 0.1125,", "\"arm_len_m\": 0.130,",
             MT_ERR_CONFIG, "arm_len_m");
    mut_fail("x: motor_count", text, "\"motor_count\": 4,", "\"motor_count\": 3,",
             MT_ERR_INVALID, "must be 4");
    mut_fail("x: spin_dir len", text, "\"spin_dir\": [1.0, 1.0, -1.0, -1.0],",
             "\"spin_dir\": [1.0, 1.0, -1.0],", MT_ERR_INVALID, "array of 4");
    mut_fail("x: arm_pos row len", text, "[0.07955, 0.07955, 0.0],",
             "[0.07955, 0.07955],", MT_ERR_INVALID, "array of 3");
    mut_fail("x: motor_order", text, "\"motor_order\": \"FR,RL,FL,RR\",",
             "\"motor_order\": \"FR,FL,RL,RR\",", MT_ERR_INVALID, "motor_order");
    mut_fail_all("x: arm_pos degenerate", text, "[-0.07955, -0.07955, 0.0],",
                 "[0.07955, 0.07955, 0.0],", MT_ERR_CONFIG, "arm_pos_m");
}

/* ---------------- все 5 пресетов проходят загрузку и cp_validate ---------------- */

static const char* ALL_PRESETS[6] = {
    "presets/drone_3_cinewhoop.json",
    "presets/drone_5_freestyle.json",
    "presets/drone_5_racing.json",
    "presets/drone_7_longrange.json",
    "presets/drone_7_racing.json",
    "presets/drone_tinywhoop_75.json",
};

static void test_all_presets(void) {
    for (int i = 0; i < 6; i++) {
        cp_desc d;
        char err[512];
        err[0] = '\0';
        mt_status st = mt_preset_load_file(ALL_PRESETS[i], &d, err, sizeof(err));
        if (st != MT_OK) printf("all6 load %s: status=%d err=%s\n", ALL_PRESETS[i], (int)st, err);
        CHECK(st == MT_OK, "6 presets: load_file MT_OK");
        if (st == MT_OK) {
            CHECK(cp_validate(&d, err, sizeof(err)) == MT_OK,
                  "6 presets: cp_validate MT_OK");
            if (i == 0) {
                /* 3" cinewhoop: duct/prop-guard model per ADR-001-frames-fix. */
                CHECK(d.body.duct_thrust_gain > 0.0f && d.body.duct_thrust_gain <= 0.10f,
                      "3in: duct_thrust_gain in (0, 0.10]");
                CHECK(d.body.duct_ref_speed_m_s > 0.0f,
                      "3in: duct_ref_speed_m_s > 0");
                CHECK(d.body.duct_drag_area_m2[0] > 0.0f &&
                      d.body.duct_drag_area_m2[1] > 0.0f &&
                      d.body.duct_drag_area_m2[2] > 0.0f,
                      "3in: duct_drag_area_m2 positive");
                CHECK(d.body.duct_momentum_drag_k >= 0.4f &&
                      d.body.duct_momentum_drag_k <= 0.8f,
                      "3in: duct_momentum_drag_k in [0.4, 0.8]");
            } else if (i == 5) {
                /* T-007-frames-fix: 75 мм tinywhoop — защиты пропеллеров
                 * обязательны (ФГДР), модель через duct_* (ADR-001-frames-fix). */
                CHECK(d.body.duct_thrust_gain >= 0.05f && d.body.duct_thrust_gain <= 0.15f,
                      "75mm: duct_thrust_gain in [0.05, 0.15]");
                CHECK(d.body.duct_ref_speed_m_s > 0.0f, "75mm: duct_ref_speed_m_s > 0");
                CHECK(d.body.duct_drag_area_m2[0] > 0.0f &&
                      d.body.duct_drag_area_m2[1] > 0.0f &&
                      d.body.duct_drag_area_m2[2] > 0.0f,
                      "75mm: duct_drag_area_m2 positive");
                CHECK(d.body.duct_momentum_drag_k >= 0.3f &&
                      d.body.duct_momentum_drag_k <= 0.7f,
                      "75mm: duct_momentum_drag_k in [0.3, 0.7]");
            } else {
                /* 5F/5R/7LR/7R — без насадок: duct_* нулевые. */
                CHECK(d.body.duct_thrust_gain == 0.0f &&
                      d.body.duct_ref_speed_m_s == 0.0f &&
                      d.body.duct_drag_area_m2[0] == 0.0f &&
                      d.body.duct_drag_area_m2[1] == 0.0f &&
                      d.body.duct_drag_area_m2[2] == 0.0f &&
                      d.body.duct_momentum_drag_k == 0.0f,
                      "non-duct presets have zero duct_*");
            }
        }
    }
    printf("all 6 presets validated\n");
}

/* T-005-frames-fix: геометрия/электрика согласованы: kt=60/(2*pi*kv),
 * prop_radius=D/2, arm_len=|arm_pos|, диагональ = 2*arm_len. */
static void test_geometry_consistency(void) {
    for (int p = 0; p < 6; p++) {
        cp_desc d;
        char err[512];
        if (mt_preset_load_file(ALL_PRESETS[p], &d, err, sizeof(err)) != MT_OK) {
            CHECK(0, "geom: preset loads");
            continue;
        }
        double arm0 = 0.0;
        for (int i = 0; i < 4; i++) {
            double kv = (double)d.powertrain.motor[i].kv;
            double kt_want = 60.0 / (2.0 * 3.14159265358979323846 * kv);
            CHECK_NEAR(d.powertrain.motor[i].kt, kt_want, kt_want * 1e-3,
                       "geom: kt = 60/(2*pi*kv)");
            CHECK_NEAR(d.body.prop_radius_m, d.powertrain.prop[i].diameter_m * 0.5f,
                       d.body.prop_radius_m * 1e-3, "geom: prop_radius = D/2");
            double ax = d.body.arm_pos_m[i][0];
            double ay = d.body.arm_pos_m[i][1];
            double az = d.body.arm_pos_m[i][2];
            double arm = mt_sqrt((float)(ax * ax + ay * ay + az * az));
            if (i == 0) arm0 = arm;
            CHECK_NEAR(arm, arm0, arm0 * 1e-3 + 1e-5, "geom: |arm_pos| equal for 4 arms");
            double pax = d.powertrain.arm_pos_m[i][0];
            double pay = d.powertrain.arm_pos_m[i][1];
            double paz = d.powertrain.arm_pos_m[i][2];
            CHECK(ax == pax && ay == pay && az == paz, "geom: body/pt arm_pos equal");
        }
        double diag = 2.0 * arm0;
        if (strstr(ALL_PRESETS[p], "tinywhoop") != NULL)
            CHECK(diag >= 0.065 - 1e-6 && diag <= 0.075 + 1e-6,
                  "geom: tinywhoop diagonal 65..75 mm");
        else
            CHECK(diag > 0.10 && diag < 0.40, "geom: diagonal plausible (2*|arm_pos|)");
    }
}

/* T-005-frames-fix: регламентные ограничения ФГДР для 5R (класс 200 мм) и 7R (330 мм).
 * Источник: приказ Минспорта 28.10.2024 № 1063 в ред. 22.07.2025 № 581, п. 5.12,
 * Таблица № 10 (классы 200 мм и 330 мм). Проверка по полям пресета. */
static void test_fgd_classes(void) {
    static const char* P5R = "presets/drone_5_racing.json";
    static const char* P7R = "presets/drone_7_racing.json";
    cp_desc d;
    char err[512];
    if (mt_preset_load_file(P5R, &d, err, sizeof(err)) == MT_OK) {
        double auw = (double)d.body.dry_mass_kg + (double)d.body.battery_mass_kg;
        double diag = 2.0 * mt_sqrt((float)(d.body.arm_pos_m[0][0] * d.body.arm_pos_m[0][0] +
                                            d.body.arm_pos_m[0][1] * d.body.arm_pos_m[0][1] +
                                            d.body.arm_pos_m[0][2] * d.body.arm_pos_m[0][2]));
        CHECK(auw > 0.0 && auw <= 0.650 + 1e-6, "FGD 5R: AUW <= 0.650 kg");
        CHECK(diag >= 0.180 - 1e-6 && diag <= 0.250 + 1e-6,
              "FGD 5R: diagonal 0.180..0.250 m");
        for (int i = 0; i < 4; i++) {
            CHECK(d.powertrain.prop[i].diameter_m <= 0.12954 + 1e-6,
                  "FGD 5R: prop <= 5.1 in (D <= 0.12954 m)");
        }
        CHECK(d.powertrain.battery.chemistry == 0u, "FGD 5R: LiPo chemistry");
        CHECK(d.powertrain.battery.cells_series == 6u, "FGD 5R: LiPo 6S");
        CHECK(d.powertrain.battery.cap_ah_cell <= 1.5 + 1e-6,
              "FGD 5R: capacity <= 1.5 Ah");
        float vmax = 0.0f;
        for (uint32_t i = 0; i < PT_OCV_POINTS; i++) {
            if (d.powertrain.battery.ocv_v[i] > vmax) vmax = d.powertrain.battery.ocv_v[i];
        }
        CHECK(vmax <= 4.20f + 1e-5f, "FGD 5R: max cell OCV <= 4.20 V");
    } else {
        CHECK(0, "FGD 5R: preset loads");
    }
    if (mt_preset_load_file(P7R, &d, err, sizeof(err)) == MT_OK) {
        double auw = (double)d.body.dry_mass_kg + (double)d.body.battery_mass_kg;
        double diag = 2.0 * mt_sqrt((float)(d.body.arm_pos_m[0][0] * d.body.arm_pos_m[0][0] +
                                            d.body.arm_pos_m[0][1] * d.body.arm_pos_m[0][1] +
                                            d.body.arm_pos_m[0][2] * d.body.arm_pos_m[0][2]));
        CHECK(auw >= 0.850 - 1e-6, "FGD 7R: AUW >= 0.850 kg");
        CHECK(diag >= 0.300 - 1e-6 && diag <= 0.350 + 1e-6,
              "FGD 7R: diagonal 0.300..0.350 m");
        for (int i = 0; i < 4; i++) {
            CHECK(d.powertrain.motor[i].kv <= 2000.0 + 1e-3,
                  "FGD 7R: motor KV <= 2000");
            CHECK(d.powertrain.prop[i].diameter_m <= 0.1778 + 1e-6,
                  "FGD 7R: prop <= 7 in (D <= 0.1778 m)");
        }
        CHECK(d.powertrain.battery.chemistry == 0u, "FGD 7R: LiPo chemistry");
        CHECK(d.powertrain.battery.cells_series == 6u, "FGD 7R: LiPo 6S");
        CHECK(d.powertrain.battery.cap_ah_cell <= 2.2 + 1e-6,
              "FGD 7R: capacity <= 2.2 Ah");
        float vmax = 0.0f;
        for (uint32_t i = 0; i < PT_OCV_POINTS; i++) {
            if (d.powertrain.battery.ocv_v[i] > vmax) vmax = d.powertrain.battery.ocv_v[i];
        }
        CHECK(vmax <= 4.20f + 1e-5f, "FGD 7R: max cell OCV <= 4.20 V");
    } else {
        CHECK(0, "FGD 7R: preset loads");
    }
    /* T-007-frames-fix: ФГДР класс 75 мм (приказ № 1063 в ред. № 581,
     * п. 5.12.5, Таблица № 10): AUW <= 50 г, диагональ 65–75 мм, защита
     * пропеллеров обязательна (duct_*), 1S LiPo/LiHV <= 550 мА·ч, <= 4.35 В/эл. */
    {
        static const char* P75 = "presets/drone_tinywhoop_75.json";
        if (mt_preset_load_file(P75, &d, err, sizeof(err)) == MT_OK) {
            double auw = (double)d.body.dry_mass_kg + (double)d.body.battery_mass_kg;
            double diag =
                2.0 * mt_sqrt((float)(d.body.arm_pos_m[0][0] * d.body.arm_pos_m[0][0] +
                                      d.body.arm_pos_m[0][1] * d.body.arm_pos_m[0][1] +
                                      d.body.arm_pos_m[0][2] * d.body.arm_pos_m[0][2]));
            CHECK(auw > 0.0 && auw <= 0.050 + 1e-6, "FGD 75: AUW <= 0.050 kg");
            CHECK(auw >= 0.035 - 1e-6 && auw <= 0.045 + 1e-6,
                  "FGD 75: AUW target ~40 g (0.035..0.045)");
            CHECK(diag >= 0.065 - 1e-6 && diag <= 0.075 + 1e-6,
                  "FGD 75: diagonal 0.065..0.075 m");
            CHECK(d.body.duct_thrust_gain > 0.0f && d.body.duct_ref_speed_m_s > 0.0f &&
                      d.body.duct_drag_area_m2[0] > 0.0f &&
                      d.body.duct_momentum_drag_k > 0.0f,
                  "FGD 75: prop guards mandatory (duct_* non-zero)");
            CHECK(d.powertrain.battery.chemistry == 1u, "FGD 75: LiHV chemistry");
            CHECK(d.powertrain.battery.cells_series == 1u, "FGD 75: 1S");
            CHECK(d.powertrain.battery.cap_ah_cell <= 0.55 + 1e-6,
                  "FGD 75: capacity <= 550 mAh");
            float vmax = 0.0f;
            for (uint32_t i = 0; i < PT_OCV_POINTS; i++) {
                if (d.powertrain.battery.ocv_v[i] > vmax) vmax = d.powertrain.battery.ocv_v[i];
            }
            CHECK(vmax <= 4.35f + 1e-5f && vmax >= 4.30f, "FGD 75: max cell OCV 4.35 V LiHV");
            for (int i = 0; i < 4; i++) {
                CHECK(d.powertrain.motor[i].kv >= 15000.0f &&
                          d.powertrain.motor[i].kv <= 27000.0f,
                      "FGD 75: motor KV in class range (0802)");
                CHECK(d.powertrain.prop[i].diameter_m <= 0.040 + 1e-6,
                      "FGD 75: prop <= 40 mm");
            }
            CHECK(d.body.k_wash > 0.0f && d.body.k_wash <= 0.20f,
                  "FGD 75: k_wash class-small");
        } else {
            CHECK(0, "FGD 75: preset loads");
        }
    }
}

/* T-007-frames-fix: метаданные tinywhoop 75 (данные video_link / powertrain_limits;
 * сам видеотракт не меняется): VTX 25 мВт = 14 dBm, AIO 12 А, burst 2 с. */
static void test_tinywhoop_meta(void) {
    static const char* P75 = "presets/drone_tinywhoop_75.json";
    mt_preset_video_link vl;
    mt_preset_limits lim;
    char err[512];
    err[0] = '\0';
    CHECK(mt_preset_load_video_link_file(P75, &vl, err, sizeof(err)) == MT_OK,
          "75mm: video_link loads");
    CHECK_NEAR(vl.tx_power_dbm, 14.0, 1e-4, "75mm: VTX 25 mW = 14 dBm");
    CHECK_NEAR(vl.freq_mhz, 5800.0, 1e-3, "75mm: VTX 5.8 GHz");
    CHECK_NEAR(vl.tx_gain_dbi, 2.0, 1e-5, "75mm: tx gain preset field");
    CHECK_NEAR(vl.rx_gain_dbi, 2.0, 1e-5, "75mm: rx gain preset field");
    err[0] = '\0';
    CHECK(mt_preset_load_limits_file(P75, &lim, err, sizeof(err)) == MT_OK,
          "75mm: powertrain_limits loads");
    CHECK_NEAR(lim.esc_current_limit_a, 12.0, 1e-5, "75mm: ESC limit 12 A (AIO X12)");
    CHECK_NEAR(lim.bat_burst_window_s, 2.0, 1e-5, "75mm: battery burst window 2 s");
}

/* ---------------- ADR-001-frames-fix: duct_* preset keys ---------------- */

static void test_duct_presets(const char* text) {
    /* Пресет с новыми необязательными ключами body.duct_* мапится в cb_desc. */
    char* dj = replace_once(text, "\"body\": {",
                            "\"body\": {\n"
                            "    \"duct_thrust_gain\": 0.10,\n"
                            "    \"duct_ref_speed_m_s\": 4.0,\n"
                            "    \"duct_drag_area_m2\": [0.0012, 0.0015, 0.0018],\n"
                            "    \"duct_momentum_drag_k\": 0.5,");
    checks++;
    if (!dj) {
        printf("FAIL: duct keys mutation pattern missing\n");
        fails++;
        return;
    }
    cp_desc d;
    char err[512];
    err[0] = '\0';
    mt_status st = mt_preset_load_text(dj, strlen(dj), &d, err, sizeof(err));
    if (st != MT_OK) printf("duct preset load: status=%d err=%s\n", (int)st, err);
    CHECK(st == MT_OK, "duct preset loads");
    if (st == MT_OK) {
        CHECK_NEAR(d.body.duct_thrust_gain, 0.10, 1e-7, "duct_thrust_gain mapped");
        CHECK_NEAR(d.body.duct_ref_speed_m_s, 4.0, 1e-7, "duct_ref_speed_m_s mapped");
        CHECK_NEAR(d.body.duct_drag_area_m2[0], 0.0012, 1e-8, "duct_drag_area_m2[0]");
        CHECK_NEAR(d.body.duct_drag_area_m2[1], 0.0015, 1e-8, "duct_drag_area_m2[1]");
        CHECK_NEAR(d.body.duct_drag_area_m2[2], 0.0018, 1e-8, "duct_drag_area_m2[2]");
        CHECK_NEAR(d.body.duct_momentum_drag_k, 0.5, 1e-7, "duct_momentum_drag_k mapped");
        /* core validation accepts the loaded descriptor */
        CHECK(cp_validate(&d, err, sizeof(err)) == MT_OK, "duct preset cp_validate");
    }
    /* Негативные кейсы: тип, размер массива, диапазоны/конечность. */
    mut_fail("duct: gain type", dj, "\"duct_thrust_gain\": 0.10",
             "\"duct_thrust_gain\": \"x\"", MT_ERR_INVALID, "must be a number");
    mut_fail("duct: ref type", dj, "\"duct_ref_speed_m_s\": 4.0",
             "\"duct_ref_speed_m_s\": \"fast\"", MT_ERR_INVALID, "must be a number");
    mut_fail("duct: drag not array", dj, "[0.0012, 0.0015, 0.0018]",
             "0.0012", MT_ERR_INVALID, "array of 3");
    mut_fail("duct: drag len", dj, "[0.0012, 0.0015, 0.0018]",
             "[0.0012, 0.0015]", MT_ERR_INVALID, "array of 3");
    mut_fail("duct: drag elem type", dj, "[0.0012, 0.0015, 0.0018]",
             "[0.0012, \"x\", 0.0018]", MT_ERR_INVALID, "must be a number");
    mut_fail("duct: gain range", dj, "\"duct_thrust_gain\": 0.10",
             "\"duct_thrust_gain\": 0.6", MT_ERR_CONFIG, "duct_thrust_gain");
    mut_fail("duct: gain neg", dj, "\"duct_thrust_gain\": 0.10",
             "\"duct_thrust_gain\": -0.1", MT_ERR_CONFIG, "duct_thrust_gain");
    mut_fail("duct: gain NaN", dj, "\"duct_thrust_gain\": 0.10",
             "\"duct_thrust_gain\": NaN", MT_ERR_INVALID, "unexpected character");
    mut_fail("duct: ref zero with gain", dj, "\"duct_ref_speed_m_s\": 4.0",
             "\"duct_ref_speed_m_s\": 0.0", MT_ERR_CONFIG, "duct_ref_speed_m_s");
    mut_fail("duct: ref negative", dj, "\"duct_ref_speed_m_s\": 4.0",
             "\"duct_ref_speed_m_s\": -1.0", MT_ERR_CONFIG, "duct_ref_speed_m_s");
    mut_fail("duct: drag neg", dj, "[0.0012, 0.0015, 0.0018]",
             "[-0.0012, 0.0015, 0.0018]", MT_ERR_CONFIG, "duct_drag_area_m2");
    mut_fail("duct: momentum range", dj, "\"duct_momentum_drag_k\": 0.5",
             "\"duct_momentum_drag_k\": 2.5", MT_ERR_CONFIG, "duct_momentum_drag_k");
    mut_fail("duct: momentum neg", dj, "\"duct_momentum_drag_k\": 0.5",
             "\"duct_momentum_drag_k\": -0.5", MT_ERR_CONFIG, "duct_momentum_drag_k");
    free(dj);
}

/* ---------------- детерминизм и общие объекты ---------------- */

static void test_determinism(const char* text, size_t len, const cp_desc* file_desc) {
    cp_desc a, b;
    char err[256];
    CHECK(mt_preset_load_text(text, len, &a, err, sizeof(err)) == MT_OK, "det load a");
    CHECK(mt_preset_load_text(text, len, &b, err, sizeof(err)) == MT_OK, "det load b");
    CHECK(memcmp(&a, &b, sizeof(a)) == 0, "det bytewise equal");
    CHECK(memcmp(&a, file_desc, sizeof(a)) == 0, "det text == file");

    size_t wlen = len + 8u;
    char* w = (char*)malloc(wlen + 1u);
    if (w) {
        memcpy(w, " \n\t", 3u);
        memcpy(w + 3u, text, len);
        memcpy(w + 3u + len, "\r\n ", 3u);
        w[3u + len + 3u] = '\0';
        cp_desc c;
        CHECK(mt_preset_load_text(w, len + 6u, &c, err, sizeof(err)) == MT_OK,
              "det whitespace load");
        CHECK(memcmp(&a, &c, sizeof(a)) == 0, "det whitespace invariant");
        free(w);
    } else {
        CHECK(0, "malloc ws");
    }

    char* seedj = replace_once(text, "\"format_version\": 2,",
                               "\"format_version\": 2,\n  \"master_seed\": 12345,");
    checks++;
    if (seedj) {
        cp_desc sd;
        mt_status st = mt_preset_load_text(seedj, strlen(seedj), &sd, err, sizeof(err));
        CHECK(st == MT_OK && sd.master_seed == 12345u, "master_seed from JSON");
        free(seedj);
    } else {
        printf("FAIL: master_seed mutation pattern missing\n");
        fails++;
    }
    char* uj = replace_once(text, "\"class\": \"5in_freestyle_6s\"",
                            "\"class\": \"5in\\u005ffreestyle_6s\"");
    checks++;
    if (uj) {
        cp_desc ud;
        mt_status st = mt_preset_load_text(uj, strlen(uj), &ud, err, sizeof(err));
        CHECK(st == MT_OK && memcmp(&ud, &a, sizeof(a)) == 0,
              "valid \\u escape accepted");
        free(uj);
    } else {
        printf("FAIL: unicode mutation pattern missing\n");
        fails++;
    }
}

static void test_shared_objects(const char* text, const cp_desc* ref) {
    const char* keys[3] = { "motor", "esc", "prop" };
    size_t len = strlen(text);
    for (int k = 0; k < 3; k++) {
        char* j = collapse_array(text, len, keys[k]);
        checks++;
        if (!j) {
            printf("FAIL: collapse_array %s\n", keys[k]);
            fails++;
            continue;
        }
        cp_desc d;
        char err[256];
        mt_status st = mt_preset_load_text(j, strlen(j), &d, err, sizeof(err));
        if (st != MT_OK) printf("shared %s: status=%d err=%s\n", keys[k], (int)st, err);
        CHECK(st == MT_OK, "shared object loads");
        CHECK(memcmp(&d, ref, sizeof(d)) == 0, "shared object equals array of 4");
        free(j);
    }
}

/* ---------------- физика: висение и полный газ ---------------- */

static void run_hover(const cp_desc* src, const char* label) {
    cp_desc d = *src;
    d.body.ground_y_m = -1000.0f;
    float mass = d.body.dry_mass_kg + d.body.battery_mass_kg;
    float mg = mass * d.body.gravity_m_s2;
    cp_world* w = cp_create(&d, NULL);
    CHECK(w != NULL, "hover create");
    if (!w) return;
    cp_reset(w, &d, d.master_seed);
    cp_esc_input in;
    memset(&in, 0, sizeof(in));
    in.dshot_valid = 0x0Fu;
    cp_state st;
    memset(&st, 0, sizeof(st));
    cp_get_state(w, &st);
    for (int k = 0; k < 2600; k++) cp_step(w, &in, &st);
    float base = 560.0f;
    float p_gain = 120.0f;
    float ki = 0.010f;
    const int n_total = 64000;
    const int n_last = 4000;
    double sum_thrust = 0.0;
    float max_abs_vy = 0.0f;
    int finite_ok = 1;
    for (int k = 0; k < n_total; k++) {
        float vy = st.pose.vel.y;
        base += (-vy) * ki;
        if (base < 48.0f) base = 48.0f;
        if (base > 2047.0f) base = 2047.0f;
        float gas = base - vy * p_gain;
        if (gas < 48.0f) gas = 48.0f;
        if (gas > 2047.0f) gas = 2047.0f;
        uint16_t g = (uint16_t)gas;
        for (int i = 0; i < 4; i++) in.dshot[i] = g;
        cp_step(w, &in, &st);
        if (!st_finite(&st)) finite_ok = 0;
        if (k >= n_total - n_last) {
            /* T-005-frames-fix: учитываем эффективную тягу (duct_thrust_gain,
             * ground effect/VRS/propwash), которой балансируется mg. */
            float ts = 0.0f;
            for (int i = 0; i < 4; i++) ts += st.thrust_eff_n[i];
            sum_thrust += (double)ts;
            float ay = mt_fabsf(st.pose.vel.y);
            if (ay > max_abs_vy) max_abs_vy = ay;
        }
    }
    double mean = sum_thrust / (double)n_last;
    double rel = (mean - (double)mg) / (double)mg * 100.0;
    printf("hover[%s]: mass=%.3f kg mg=%.3f N gas=%.1f mean_thrust=%.3f N (%+.3f%%) "
           "max|vy|=%.4f m/s\n",
           label, (double)mass, (double)mg, (double)base, mean, rel,
           (double)max_abs_vy);
    CHECK(finite_ok, "hover finite");
    CHECK(st.nan_count == 0, "hover nan_count=0");
    CHECK_NEAR(mean, (double)mg, (double)mg * 0.02, "hover thrust within 2% of mg");
    CHECK(max_abs_vy < 0.15f, "hover |vy| small");
    CHECK(mt_fabsf(st.pose.pos.y) < 100.0f, "hover height sane");
    cp_destroy(w);
}

static void run_full_throttle(const cp_desc* src, const char* label) {
    cp_desc d = *src;
    d.body.ground_y_m = -1000.0f;
    float mass = d.body.dry_mass_kg + d.body.battery_mass_kg;
    float mg = mass * d.body.gravity_m_s2;
    cp_world* w = cp_create(&d, NULL);
    CHECK(w != NULL, "full throttle create");
    if (!w) return;
    cp_reset(w, &d, d.master_seed);
    cp_esc_input in;
    memset(&in, 0, sizeof(in));
    in.dshot_valid = 0x0Fu;
    cp_state st;
    memset(&st, 0, sizeof(st));
    cp_get_state(w, &st);
    for (int k = 0; k < 2600; k++) cp_step(w, &in, &st);
    for (int i = 0; i < 4; i++) in.dshot[i] = 2047u;
    float peak = 0.0f, peak_rpm = 0.0f, peak_vbat = 0.0f;
    int finite_ok = 1;
    for (int k = 0; k < 6000; k++) {
        cp_step(w, &in, &st);
        if (!st_finite(&st)) finite_ok = 0;
        float total = 0.0f, rpm_sum = 0.0f;
        for (int i = 0; i < 4; i++) {
            total += st.thrust_n[i];
            rpm_sum += st.rpm[i];
        }
        if (total > peak) {
            peak = total;
            peak_rpm = rpm_sum * 0.25f;
            peak_vbat = st.vbat_v;
        }
    }
    float tw = peak / mg;
    printf("fullthrottle[%s]: peak_thrust=%.2f N (T/W=%.2f) rpm_avg=%.0f "
           "vbat=%.2f V\n",
           label, (double)peak, (double)tw, (double)peak_rpm, (double)peak_vbat);
    CHECK(finite_ok, "full throttle finite");
    CHECK(st.nan_count == 0, "full throttle nan_count=0");
    CHECK(peak > mg * 2.0f, "full throttle T/W > 2");
    CHECK(tw < 15.0f, "full throttle T/W plausible");
    cp_destroy(w);
}

/* ---------------- main ---------------- */

int main(int argc, char** argv) {
    const char* paths[4];
    for (int i = 0; i < 4; i++) {
        paths[i] = (argc > 1 + i) ? argv[1 + i] : PRESETS[i].path;
    }
    mt_fp_env_init();
    printf("== preset loader tests ==\n");
    cp_desc presets[4];
    memset(presets, 0, sizeof(presets));
    test_load_all(presets, paths);
    test_all_presets();
    test_geometry_consistency();
    test_fgd_classes();
    test_tinywhoop_meta();
    test_equiv_5(&presets[1]);
    size_t len5 = 0;
    char* text5 = slurp(paths[1], &len5);
    if (!text5) {
        printf("FAIL: cannot read 5in preset text\n");
        return 1;
    }
    test_negative(text5);
    test_cross_validation(text5);
    test_duct_presets(text5);
    test_determinism(text5, len5, &presets[1]);
    test_shared_objects(text5, &presets[1]);
    for (int p = 0; p < 4; p++) {
        if (presets[p].struct_size == (uint32_t)sizeof(cp_desc)) {
            run_hover(&presets[p], PRESETS[p].label);
            run_full_throttle(&presets[p], PRESETS[p].label);
        }
    }
    free(text5);
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails == 0) printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

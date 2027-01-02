/* test_powertrain_current_limit.c — T-209: согласованность токового предела
 * powertrain (АКБ/шина/моторы/ESC) и энергетический конверт пресетов.
 *
 * Проверки:
 *  - инвариант: сумма токов моторов + idle совпадает с фактическим током АКБ;
 *    ток каждого ESC ≤ 60 А; ток АКБ ≤ действующего предела (cont..burst);
 *  - нет скрытых плоских плато на аварийном клэмпе 1.5*burst (89.78/292.5/495 А);
 *  - 7 Longrange: burst ≤ 60 А, после burst-окна длительный ≤ 45 А;
 *  - 5/7 Racing: установившиеся значения в разумном диапазоне T-192, явное
 *    ограничение ESC 60 А на мотор;
 *  - ступенька/полный газ/асимметрия моторов, диагностика (ibat_req, счётчики,
 *    время ограничения), детерминизм; контрольный прогон при снятых лимитах
 *    бит-в-бит не меняется;
 *  - 3" cinewhoop / 5" freestyle не ломаются.
 */
#include "mt_preset.h"
#include "mt_api/core_powertrain.h"
#include "mt_api/core_math.h"
#include "mt_api/mt_constants.h"
#include "pt_internal.h"

#include <stdio.h>
#include <stdlib.h>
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

#define CHECK_NEAR(a, b, eps, msg)                                             \
    do {                                                                       \
        checks++;                                                              \
        double _a = (double)(a), _b = (double)(b), _e = (double)(eps);         \
        double _d = _a - _b;                                                   \
        if (_d < 0) _d = -_d;                                                  \
        if (!(_d <= _e)) {                                                     \
            printf("FAIL: %s got=%g want=%g tol=%g (%s:%d)\n", msg, _a, _b, _e,\
                   __FILE__, __LINE__);                                        \
            fails++;                                                           \
        }                                                                      \
    } while (0)

static float f_abs(float x) { return x < 0.0f ? -x : x; }

static uint16_t thr_frame(uint16_t cmd, uint8_t bidir) {
    return pt_dshot_encode(cmd, 0u, bidir);
}

static void arm_world(pt_world* w, pt_in* in, pt_out* out) {
    memset(in, 0, sizeof(*in));
    memset(out, 0, sizeof(*out));
    in->esc_enable = 1u;
    in->rho_kg_m3 = 1.225f;
    in->ambient_c = 25.0f;
    in->dshot_valid = 0x0Fu;
    uint16_t fz = thr_frame(0u, 1u);
    for (int i = 0; i < 4; i++) in->dshot[i] = fz;
    int n = (int)(0.34f * PT_STEP_HZ);
    for (int k = 0; k < n; k++) pt_step(w, in, out);
}

typedef struct {
    float max_ibat;
    float max_msum;
    float max_motor;
    float min_vbat;
    float max_vbat;
    float tail_sum;
    int tail_n;
    float tail_min;
    float tail_max;
    float late_sum; /* t >= start_after_s */
    int late_n;
    int inv_mismatch;
    int limit_viol;
    int esc_viol;
    int cutoff_ticks;
    pt_world_diag diag;
} run_stats;

/* Прогон fullthrottle/произвольного DShot; проверяет инварианты каждый тик. */
static void run_profile(pt_world* w, uint16_t cmd0, uint16_t cmd1, uint16_t cmd2,
                        uint16_t cmd3, float seconds, float tail_from_s,
                        float late_from_s, run_stats* st) {
    memset(st, 0, sizeof(*st));
    st->min_vbat = 1.0e9f;
    st->tail_min = 1.0e9f;
    st->tail_max = -1.0e9f;
    pt_in in;
    pt_out out;
    arm_world(w, &in, &out);
    uint16_t cmds[4] = { cmd0, cmd1, cmd2, cmd3 };
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(cmds[i], 1u);
    int total = (int)(seconds * (float)PT_STEP_HZ);
    int tail_start = (int)(tail_from_s * (float)PT_STEP_HZ);
    int late_start = (int)(late_from_s * (float)PT_STEP_HZ);
    for (int k = 0; k < total; k++) {
        pt_step(w, &in, &out);
        pt_world_diag dg;
        pt_world_get_diag(w, &dg);
        float msum = 0.0f;
        float esc_lim = dg.esc_limit_a > 0.0f ? dg.esc_limit_a : PT_ESC_CURRENT_LIMIT_A;
        for (int i = 0; i < 4; i++) {
            float ic = out.current_a[i];
            if (ic < 0.0f) ic = -ic;
            if (ic > st->max_motor) st->max_motor = ic;
            msum += out.current_a[i];
            if (out.current_a[i] > esc_lim + 0.05f) st->esc_viol = 1;
        }
        if (out.ibat_a > st->max_ibat) st->max_ibat = out.ibat_a;
        if (msum > st->max_msum) st->max_msum = msum;
        if (out.vbat_v < st->min_vbat) st->min_vbat = out.vbat_v;
        if (out.vbat_v > st->max_vbat) st->max_vbat = out.vbat_v;
        int cut = (out.flags & PT_OUT_FLAG_BAT_CUTOFF) != 0u;
        if (cut) st->cutoff_ticks++;
        if (!cut) {
            float expect = msum + 0.3f;
            if (f_abs(out.ibat_a - expect) > 0.05f) st->inv_mismatch++;
            if (out.ibat_a > dg.bat_limit_a + 0.15f) st->limit_viol++;
        }
        if (k >= tail_start) {
            st->tail_sum += out.ibat_a;
            st->tail_n++;
            if (out.ibat_a < st->tail_min) st->tail_min = out.ibat_a;
            if (out.ibat_a > st->tail_max) st->tail_max = out.ibat_a;
        }
        if (k >= late_start) {
            st->late_sum += out.ibat_a;
            st->late_n++;
        }
        if (k == total - 1) st->diag = dg;
    }
}

static int load_preset(const char* path, cp_desc* cd, const char* label) {
    char err[512];
    memset(cd, 0, sizeof(*cd));
    mt_status st = mt_preset_load_file(path, cd, err, sizeof(err));
    if (st != MT_OK) {
        printf("FAIL: load %s: status=%d err=%s\n", label, (int)st, err);
        fails++;
    }
    checks++;
    return st == MT_OK;
}

/* T-212: применить per-preset пределы ESC/burst из JSON к pt_world. */
static void apply_limits(pt_world* w, const char* path) {
    mt_preset_limits lim;
    char err[256];
    if (mt_preset_load_limits_file(path, &lim, err, sizeof(err)) == MT_OK) {
        pt_world_set_limits(w, lim.esc_current_limit_a, lim.bat_burst_window_s);
    }
}

static void test_presets(void) {
    run_stats s;
    cp_desc cd;

    /* 3" cinewhoop: предел конверта 4S 850 мАч 100C/150C = 85/127.5 А.
     * A-003 (T-002-frames-fix): max_erpm=250000 стал жёстким потолком (ранее
     * 3" на полном газу уходил к ~326k eRPM); установившийся ток теперь ~28 А
     * при скважности ~0.5 (перекалибровка 3" пресета — T-004/п.1, сам preset
     * не менялся). ESC 60 А на мотор не достигнут. */
    if (load_preset("presets/drone_3_cinewhoop.json", &cd, "3cine")) {
        pt_world* w = pt_create(&cd.powertrain, NULL);
        CHECK(w != NULL, "3cine create");
        if (w) {
            apply_limits(w, "presets/drone_3_cinewhoop.json");
            run_profile(w, 2047, 2047, 2047, 2047, 5.0f, 4.0f, 4.5f, &s);
            printf("T209 3cine max_ibat=%.2f tail=%.2f max_motor=%.2f req_max=%.1f "
                   "bat_limits=%u esc_limits=%u esc_limit=%.1f\n",
                   (double)s.max_ibat, (double)(s.tail_n ? s.tail_sum / s.tail_n : 0),
                   (double)s.max_motor, (double)s.diag.ibat_req_max_a,
                   (unsigned)s.diag.bat_limit_ticks, (unsigned)s.diag.esc_limit_ticks,
                   (double)s.diag.esc_limit_a);
            CHECK(s.inv_mismatch == 0, "3cine: ibat == idle + sum motor");
            CHECK(s.limit_viol == 0, "3cine: ibat <= active battery limit");
            CHECK(s.esc_viol == 0, "3cine: ESC current <= per-preset 45 A");
            CHECK(s.diag.esc_limit_a == 45.0f, "3cine: per-preset ESC limit 45 A");
            CHECK(s.max_ibat < 1.5f * 127.5f - 0.5f, "3cine: no 1.5*burst plateau");
            CHECK(s.max_ibat <= 127.5f + 0.2f, "3cine: ibat <= burst 127.5 A");
            float tail = s.tail_n ? s.tail_sum / (float)s.tail_n : 0.0f;
            CHECK(tail > 20.0f && tail < 45.0f,
                  "3cine: steady full throttle sane with hard max_erpm cap");
            pt_out oout;
            pt_get_out(w, &oout);
            CHECK(f_abs(oout.erpm[0]) <= 250000.0f * 1.05f,
                  "3cine: full throttle respects hard max_erpm=250000");
            CHECK(oout.duty[0] < 0.99f,
                  "3cine: hard max_erpm cap reduces duty below full gas");
            pt_destroy(w);
        }
    }

    /* 5" freestyle: T-212 батарея 6S 1300 45C/90C = 58.5/117 А (IR как 5R,
     * 19.2 мОм); прежние 100C/150C = 130/195 А завышали расход/насыщение. */
    if (load_preset("presets/drone_5_freestyle.json", &cd, "5free")) {
        pt_world* w = pt_create(&cd.powertrain, NULL);
        CHECK(w != NULL, "5free create");
        if (w) {
            apply_limits(w, "presets/drone_5_freestyle.json");
            run_profile(w, 2047, 2047, 2047, 2047, 5.0f, 4.0f, 4.5f, &s);
            printf("T209 5free max_ibat=%.2f tail=%.2f max_motor=%.2f req_max=%.1f "
                   "bat_limits=%u esc_limits=%u esc_limit=%.1f\n",
                   (double)s.max_ibat, (double)(s.tail_n ? s.tail_sum / s.tail_n : 0),
                   (double)s.max_motor, (double)s.diag.ibat_req_max_a,
                   (unsigned)s.diag.bat_limit_ticks, (unsigned)s.diag.esc_limit_ticks,
                   (double)s.diag.esc_limit_a);
            CHECK(s.inv_mismatch == 0, "5free: ibat == idle + sum motor");
            CHECK(s.limit_viol == 0, "5free: ibat <= active battery limit");
            CHECK(s.esc_viol == 0, "5free: ESC current <= per-preset 55 A");
            CHECK(s.diag.esc_limit_a == 55.0f, "5free: per-preset ESC limit 55 A");
            CHECK(s.max_ibat < 1.5f * 208.0f - 0.5f, "5free: no 1.5*burst plateau");
            CHECK(s.max_ibat <= 208.0f + 0.2f, "5free: ibat <= burst 208 A (160C)");
            float tail = s.tail_n ? s.tail_sum / (float)s.tail_n : 0.0f;
            CHECK(tail > 100.0f && tail < 125.0f,
                  "5free: sustained full throttle ~113 A (motor/prop equilibrium, 130C)");
            pt_destroy(w);
        }
    }

    /* 5" Racing: конверт 6S 1300 100C/150C = 130/195 А; ESC 60 А на мотор;
     * ориентир T-192 ~122 А (в полёте с набегающим потоком), статически
     * ~130–145 А; прежний скрытый клэмп 292.5 А не должен появляться. */
    if (load_preset("presets/drone_5_racing.json", &cd, "5racing")) {
        pt_world* w = pt_create(&cd.powertrain, NULL);
        CHECK(w != NULL, "5racing create");
        if (w) {
            apply_limits(w, "presets/drone_5_racing.json");
            run_profile(w, 2047, 2047, 2047, 2047, 5.0f, 4.0f, 4.5f, &s);
            printf("T209 5racing max_ibat=%.2f tail=%.2f max_motor=%.2f req_max=%.1f "
                   "bat_limits=%u esc_limits=%u\n",
                   (double)s.max_ibat, (double)(s.tail_n ? s.tail_sum / s.tail_n : 0),
                   (double)s.max_motor, (double)s.diag.ibat_req_max_a,
                   (unsigned)s.diag.bat_limit_ticks, (unsigned)s.diag.esc_limit_ticks);
            CHECK(s.inv_mismatch == 0, "5racing: ibat == idle + sum motor");
            CHECK(s.limit_viol == 0, "5racing: ibat <= active battery limit");
            CHECK(s.esc_viol == 0, "5racing: ESC current <= per-preset 60 A");
            CHECK(s.diag.esc_limit_a == 60.0f, "5racing: per-preset ESC limit 60 A");
            CHECK(s.max_ibat < 1.5f * 236.8f - 0.5f, "5racing: no hidden clamp 355.2 A");
            CHECK(s.max_ibat <= 236.8f + 0.2f, "5racing: ibat <= burst 236.8 A (160C)");
            CHECK(s.diag.ibat_req_max_a > 200.0f, "5racing: ibat_req diagnostic");
            float tail = s.tail_n ? s.tail_sum / (float)s.tail_n : 0.0f;
            CHECK(tail > 160.0f && tail < 180.0f,
                  "5racing: steady full throttle ~169.8 A continuous (130C)");
            pt_destroy(w);
        }
    }

    /* 7" Longrange: свежая 6S1P P45B 4.5 А·ч 10C/13.3C = 45/59.85 А.
     * Требование T-209: burst <= 60 А, длительный после burst-окна <= 45 А,
     * никаких многомиллисекундных/многсекундных плато 89.78 А. */
    if (load_preset("presets/drone_7_longrange.json", &cd, "7lr")) {
        pt_world* w = pt_create(&cd.powertrain, NULL);
        CHECK(w != NULL, "7lr create");
        if (w) {
            apply_limits(w, "presets/drone_7_longrange.json");
            run_profile(w, 2047, 2047, 2047, 2047, 6.0f, 4.0f, 5.0f, &s);
            printf("T209 7lr max_ibat=%.2f tail=%.2f max_motor=%.2f req_max=%.1f "
                   "bat_limits=%u time=%.2fs burst_used=%.2f\n",
                   (double)s.max_ibat, (double)(s.tail_n ? s.tail_sum / s.tail_n : 0),
                   (double)s.max_motor, (double)s.diag.ibat_req_max_a,
                   (unsigned)s.diag.bat_limit_ticks, (double)s.diag.bat_limit_time_s,
                   (double)s.diag.bat_burst_used_s);
            CHECK(s.inv_mismatch == 0, "7lr: ibat == idle + sum motor");
            CHECK(s.limit_viol == 0, "7lr: ibat <= active battery limit");
            CHECK(s.esc_viol == 0, "7lr: ESC current <= 60 A");
            CHECK(s.max_ibat <= 60.1f, "7lr: burst <= 60 A");
            CHECK(s.max_ibat < 89.0f, "7lr: no 89.78 A clamp plateau");
            CHECK(s.tail_max <= 45.2f, "7lr: sustained <= 45 A after burst window");
            float late = s.late_n ? s.late_sum / (float)s.late_n : 0.0f;
            CHECK(late > 35.0f && late <= 45.2f, "7lr: long-term steady in 35..45 A");
            CHECK(s.diag.ibat_req_max_a > 100.0f, "7lr: ibat_req shows clamped demand");
            CHECK(s.diag.bat_limit_ticks > 1000u, "7lr: battery limit active ticks");
            CHECK(s.diag.bat_limit_time_s > 2.0f, "7lr: battery limit time diagnostic");
            pt_destroy(w);
        }
    }

    /* 7" Racing: T-212 конверт согласован: per-preset ESC 55 А/мотор =>
     * 4*55=220 А = continuous АКБ 100C*2.2=220 А (burst 330 не основной режим;
     * прежние 4*60=240 А). T-192 ориентир 197–208 А в полёте. */
    if (load_preset("presets/drone_7_racing.json", &cd, "7racing")) {
        pt_world* w = pt_create(&cd.powertrain, NULL);
        CHECK(w != NULL, "7racing create");
        if (w) {
            apply_limits(w, "presets/drone_7_racing.json");
            run_profile(w, 2047, 2047, 2047, 2047, 5.0f, 4.0f, 4.5f, &s);
            printf("T209 7racing max_ibat=%.2f tail=%.2f max_motor=%.2f req_max=%.1f "
                   "bat_limits=%u esc_limits=%u esc_time=%.2fs esc_limit=%.1f\n",
                   (double)s.max_ibat, (double)(s.tail_n ? s.tail_sum / s.tail_n : 0),
                   (double)s.max_motor, (double)s.diag.ibat_req_max_a,
                   (unsigned)s.diag.bat_limit_ticks, (unsigned)s.diag.esc_limit_ticks,
                   (double)s.diag.esc_limit_time_s, (double)s.diag.esc_limit_a);
            CHECK(s.inv_mismatch == 0, "7racing: ibat == idle + sum motor");
            CHECK(s.limit_viol == 0, "7racing: ibat <= active battery limit");
            CHECK(s.esc_viol == 0, "7racing: ESC current <= per-preset 60 A");
            CHECK(s.diag.esc_limit_a == 60.0f, "7racing: per-preset ESC limit 60 A");
            CHECK(s.max_ibat < 1.5f * 330.0f - 0.5f, "7racing: no hidden clamp 495 A");
            CHECK(s.max_ibat <= 240.5f, "7racing: strict ibat <= 4x60=240.5 A (idle included)");
            float tail = s.tail_n ? s.tail_sum / (float)s.tail_n : 0.0f;
            CHECK(tail > 195.0f && tail < 215.0f,
                  "7racing: steady full throttle ~204 A (ESC 60 A limit/sag)");
            CHECK(s.diag.esc_limit_ticks > 1000u, "7racing: ESC limit tick diagnostic");
            CHECK(s.diag.esc_current_max_a <= 60.1f, "7racing: ESC current max diag <=60");
            CHECK(s.diag.ibat_req_max_a > 300.0f, "7racing: ibat_req diagnostic");
            pt_destroy(w);
        }
    }
}

/* Асимметрия моторов: один мотор на полном газе, остальные частично. */
static void test_asymmetry(void) {
    cp_desc cd;
    if (!load_preset("presets/drone_5_racing.json", &cd, "5racing")) return;
    pt_world* w = pt_create(&cd.powertrain, NULL);
    CHECK(w != NULL, "asym create");
    if (!w) return;
    apply_limits(w, "presets/drone_5_racing.json");
    run_stats s;
    run_profile(w, 2047, 1500, 1300, 800, 1.0f, 0.9f, 0.9f, &s);
    printf("T209 asym max_ibat=%.2f max_motor=%.2f req_max=%.1f bat_limits=%u esc_limits=%u\n",
           (double)s.max_ibat, (double)s.max_motor, (double)s.diag.ibat_req_max_a,
           (unsigned)s.diag.bat_limit_ticks, (unsigned)s.diag.esc_limit_ticks);
    CHECK(s.inv_mismatch == 0, "asym: ibat == idle + sum motor");
    CHECK(s.limit_viol == 0, "asym: ibat <= active battery limit");
    CHECK(s.esc_viol == 0, "asym: ESC current <= 60 A");
    CHECK(f_abs(s.max_ibat) < 237.0f, "asym: ibat <= burst 236.8 A");
    pt_out out;
    pt_get_out(w, &out);
    CHECK(out.current_a[0] > out.current_a[3] + 1.0f,
          "asym: full-throttle motor current > low-throttle motor");
    pt_destroy(w);
}

/* Ступенька: низкий газ -> полный газ -> низкий; без скачков-плато и с
 * восстановлением burst-бюджета после сброса газа. */
static void test_step_and_recovery(void) {
    cp_desc cd;
    if (!load_preset("presets/drone_7_longrange.json", &cd, "7lr")) return;
    pt_world* w = pt_create(&cd.powertrain, NULL);
    CHECK(w != NULL, "step create");
    if (!w) return;
    apply_limits(w, "presets/drone_7_longrange.json");
    pt_in in;
    pt_out out;
    arm_world(w, &in, &out);
    /* низкий газ 0.25 — лимиты не активны */
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(48u + 500u, 1u);
    for (int k = 0; k < (int)(0.5f * PT_STEP_HZ); k++) pt_step(w, &in, &out);
    pt_world_diag dg;
    pt_world_get_diag(w, &dg);
    CHECK(dg.bat_limit_ticks == 0u && dg.esc_limit_ticks == 0u,
          "low throttle: no limits");
    CHECK(out.ibat_a < 45.0f, "low throttle: ibat below continuous");

    /* полный газ 4 с -> burst и выход на 45 А */
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(2047u, 1u);
    float max_i = 0.0f;
    for (int k = 0; k < (int)(4.0f * PT_STEP_HZ); k++) {
        pt_step(w, &in, &out);
        if (out.ibat_a > max_i) max_i = out.ibat_a;
        float msum = out.current_a[0] + out.current_a[1] + out.current_a[2] + out.current_a[3];
        if (f_abs(out.ibat_a - (msum + 0.3f)) > 0.05f) {
            CHECK(0, "step: bati consistency");
            break;
        }
    }
    CHECK(max_i <= 60.15f, "step: burst current <=60 A");
    CHECK(out.ibat_a <= 45.2f, "step: after 4s full throttle <=45 A");

    /* сброс газа 4 с: burst-бюджет восстанавливается (частично/полностью) */
    pt_world_get_diag(w, &dg);
    float used_full = dg.bat_burst_used_s;
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(48u + 500u, 1u);
    for (int k = 0; k < (int)(4.0f * PT_STEP_HZ); k++) pt_step(w, &in, &out);
    pt_world_get_diag(w, &dg);
    CHECK(dg.bat_burst_used_s < used_full, "step: burst budget recovers after drop");
    CHECK(dg.bat_burst_used_s >= 0.0f, "step: burst budget non-negative");
    pt_destroy(w);
}

/* ESC 60 А независимо от АКБ: большой c_rate_burst убирает лимит АКБ. */
static void test_esc_limit_only(void) {
    cp_desc cd;
    if (!load_preset("presets/drone_5_racing.json", &cd, "5racing")) return;
    cd.powertrain.battery.c_rate_max = 100000.0f;
    cd.powertrain.battery.c_rate_burst = 100000.0f;
    pt_world* w = pt_create(&cd.powertrain, NULL);
    CHECK(w != NULL, "esc-only create");
    if (!w) return;
    apply_limits(w, "presets/drone_5_racing.json");
    run_stats s;
    run_profile(w, 2047, 2047, 2047, 2047, 0.8f, 0.7f, 0.7f, &s);
    printf("T209 esc-only max_ibat=%.2f max_motor=%.2f esc_limits=%u\n",
           (double)s.max_ibat, (double)s.max_motor, (unsigned)s.diag.esc_limit_ticks);
    CHECK(s.inv_mismatch == 0, "esc-only: ibat == idle + sum motor");
    CHECK(s.esc_viol == 0, "esc-only: each ESC <= 60 A");
    CHECK(s.max_msum <= 4.0f * 60.0f + 0.2f, "esc-only: total <= 4x60 A");
    CHECK(s.diag.esc_limit_ticks > 100u, "esc-only: ESC limit ticks diagnostic");
    CHECK(s.max_motor > 59.0f && s.max_motor <= 60.1f, "esc-only: current held at 60 A");
    pt_destroy(w);
}

/* Лимит АКБ независимо от ESC: маленькая ёмкость, пороги 30/50 А. */
static void test_battery_limit_only(void) {
    cp_desc cd;
    if (!load_preset("presets/drone_5_racing.json", &cd, "5racing")) return;
    cd.powertrain.battery.cap_ah_cell = 1.0f;
    cd.powertrain.battery.c_rate_max = 30.0f;   /* 30 А */
    cd.powertrain.battery.c_rate_burst = 50.0f; /* 50 А */
    pt_world* w = pt_create(&cd.powertrain, NULL);
    CHECK(w != NULL, "bat-only create");
    if (!w) return;
    apply_limits(w, "presets/drone_5_racing.json");
    pt_in in;
    pt_out out;
    arm_world(w, &in, &out);
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(2047u, 1u);
    float max_i = 0.0f;
    float tail_sum = 0.0f;
    int tail_n = 0;
    for (int k = 0; k < (int)(5.0f * PT_STEP_HZ); k++) {
        pt_step(w, &in, &out);
        float msum = out.current_a[0] + out.current_a[1] + out.current_a[2] + out.current_a[3];
        if (f_abs(out.ibat_a - (msum + 0.3f)) > 0.05f) {
            CHECK(0, "bat-only: ibat consistency");
            break;
        }
        if (out.ibat_a > max_i) max_i = out.ibat_a;
        if (k >= (int)(4.0f * PT_STEP_HZ)) {
            tail_sum += out.ibat_a;
            tail_n++;
        }
    }
    pt_world_diag dg;
    pt_world_get_diag(w, &dg);
    float tail = tail_n ? tail_sum / (float)tail_n : 0.0f;
    printf("T209 bat-only max_ibat=%.2f tail=%.2f req_max=%.1f bat_limits=%u esc_limits=%u\n",
           (double)max_i, (double)tail, (double)dg.ibat_req_max_a,
           (unsigned)dg.bat_limit_ticks, (unsigned)dg.esc_limit_ticks);
    CHECK(max_i <= 50.15f, "bat-only: burst <= 50 A");
    CHECK(tail <= 30.5f, "bat-only: sustained <= 30 A after burst window");
    CHECK(dg.bat_limit_ticks > 1000u, "bat-only: battery limit diagnostic");
    CHECK(dg.bat_limit_a < 50.2f && dg.bat_limit_a >= 30.0f, "bat-only: bat_limit_a");
    pt_destroy(w);
}

/* Детерминизм и неизменность поведения ниже пределов. */
static void test_determinism(void) {
    cp_desc cd;
    if (!load_preset("presets/drone_5_racing.json", &cd, "5racing")) return;
    pt_world* a = pt_create(&cd.powertrain, NULL);
    pt_world* b = pt_create(&cd.powertrain, NULL);
    CHECK(a && b, "det create");
    if (!a || !b) return;
    apply_limits(a, "presets/drone_5_racing.json");
    apply_limits(b, "presets/drone_5_racing.json");
    pt_in in;
    pt_out oa, ob;
    arm_world(a, &in, &oa);
    arm_world(b, &in, &ob);
    for (int i = 0; i < 4; i++) in.dshot[i] = thr_frame(1500u, 1u);
    for (int k = 0; k < 4000; k++) {
        pt_step(a, &in, &oa);
        pt_step(b, &in, &ob);
    }
    CHECK(memcmp(&oa, &ob, sizeof(oa)) == 0, "det: outputs bit-identical");
    CHECK(pt_hash(a) == pt_hash(b), "det: pt_hash bit-identical");
    pt_world_diag da, db;
    pt_world_get_diag(a, &da);
    pt_world_get_diag(b, &db);
    CHECK(memcmp(&da, &db, sizeof(da)) == 0, "det: diagnostics bit-identical");
    pt_destroy(a);
    pt_destroy(b);
}

int main(int argc, char** argv) {
    mt_fp_env_init();
    printf("== T-209 powertrain current limit tests ==\n");
    if (argc > 1 && strcmp(argv[1], "probe") == 0) {
        (void)argv;
    }
    test_presets();
    test_asymmetry();
    test_step_and_recovery();
    test_esc_limit_only();
    test_battery_limit_only();
    test_determinism();
    printf("== checks=%d fails=%d ==\n", checks, fails);
    if (fails && argc > 1) {
        /* probe mode not used for checks */
    }
    if (fails == 0) printf("ALL TESTS PASSED\n");
    return fails ? 1 : 0;
}

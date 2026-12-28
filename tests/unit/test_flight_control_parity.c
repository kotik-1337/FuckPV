/* test_flight_control_parity.c — T-133: e2e-набор `flight_control_parity`.
 *
 * Детерминированный прогон cp_step + fc_step на одинаковых RC-последовательностях
 * для обоих бэкендов fc_sitl (cleanroom и Betaflight 4.5.1 host-HAL) при нулевом
 * cfg.tune (ADR-031/ADR-040). Тест НЕ сравнивает сборки сам (для этого есть
 * tests/tooling/compare_flight_parity.py): он гоняет общую матрицу сценариев,
 * считает одинаковым кодом метрики Level A/B (§5.3 research/08) и выдаёт их
 * машиночитаемым JSON (--json <path>), плюс локальные smoke-проверки
 * (знаки/конечность/ограниченность/отсутствие раскачки).
 *
 * Air mode (решение PO для T-133, ADR-040): паритетные проверки выполняются
 * в Acro при ОТКЛЮЧЁННОМ air mode в Betaflight (FEATURE_AIRMODE снят, активный
 * BOXAIRMODE отсутствует); cleanroom всегда работает в airmode-off семантике
 * профиля (fc_parity_profile.airmode_off_mix_scaling). Штатный дефолт BF
 * (air mode включён, golden hover_bf) не меняется: отключение выполняется
 * приватным тестовым хуком fc_parity_bf_set_airmode(0) только в этом тесте.
 *
 * Матрица: step (roll/pitch/yaw, +/-, s=0.1/0.2/0.4; длинный 1 с), высокий
 * yaw (s=0.6/0.8/1.0: T-146 — нормальные рейты ~670 dps, слежение/устойчивость
 * у обоих; выше порога FC_PARITY_YAW_LIMIT_RPS 3.6 рад/с паритет CR<->BF по
 * решению PO не требуется, порог — только Level A),
 * doublet, sine (0.5/2 Гц, s=0.25/0.5), центр/смещения, газ, контакт/земля.
 * T-193: добавлены double-step (0.2 -> 0.4) по всем осям, полные стики
 * roll/pitch (s=1.0), yaw на пороге 3.6 рад/с и чуть выше, низкий газ +
 * полный стик (airmode-off scaling, моторы/микс), overflow 0x95 (latch
 * 0.98*FSR) и сценарии 5"/7" Racing на общем per-class профиле T-191
 * (с presets/drone_{5,7}_racing.json, метриками gyro/yaw/saturation/
 * overflow/моторов/газа/vbat/ibat для парного сравнения CR<->BF).
 * Оси — ADR-024 (FRD). Hover-hold: детерминированный altitude-hold по газу
 * до старта манёвра, затем фиксированный throttle на манёвр.
 *
 * CLI:
 *   test_flight_control_parity [--json PATH] [--fast] [--filter SUBSTR]
 *   test_flight_control_parity --list
 */
#include "mt_api/mt_api.h"
#include "mt_api/core_math.h"
#include "mt_api/core_physics.h"
#include "mt_api/fc_sitl.h"
#include "fc_parity.h"
#include "fc_parity_test_hooks.h"
#include "bf_host/fc_sitl_ext.h" /* T-201: fc_on_respawn для respawn-сценария */
#include "mt_default_desc.h"
#include "mt_preset.h"
#include "mt_sim_fc.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FP_PI 3.14159265358979323846f
#define FP_DEG 57.29577951308232f
#define FP_TICK_S (1.0f / 8000.0f)
/* T-146: верхняя граница yaw на полном стике (рад/с): рейты ACTUAL дают
 * 670 dps = 11.694 рад/с; запас на переходный процесс (факт ~11.8 рад/с). */
#define FCP_YAW_HIGH_MAX_RPS 13.0f

/* Таймлайн (8 кГц тиков): ARM 0.65 с, газ 0.725 с, hover-hold 7.5 с. */
#define FP_T_ARM 5200
#define FP_T_THR 5800
#define FP_HOVER_TICKS 80000
#define FP_T_EV (FP_T_THR + FP_HOVER_TICKS)
/* Высота hover-hold: 10 м (достаточно далеко от земли — ground effect < 0.1%,
 * и при этом float32-шаг позиции ~1e-6 м не «замораживает» медленную
 * вертикальную скорость, как это происходит на y=1000 м при dpos < 6e-5 м). */
#define FP_HOVER_Y0 10.0f
/* T-193: Racing-манёвры в Acro держат наклон после release при фиксированном
 * газе (потеря подъёмной силы cos угла) — старт выше, чтобы за 3 с хвоста не
 * коснуться земли (иначе крэш/overflow маскирует метрики паритета). */
#define FP_HOVER_Y0_RACING 40.0f
#define FP_HOVER_BASE_US 1234.0f
/* Газ взлёта с земли (общий для CR/BF; hover-hold в воздухе даёт ~1232-1234). */
#define FP_TAKEOFF_US 1320u

/* Altitude-hold тестового стенда (одинаковый для обоих бэкендов, до манёвра):
 * u = base + kp*ey - kd*vy + ki*integral(ey), шаг 5 мс; base ~ равновесный
 * газ висения, small trim integral с анти-виндапом. */
#define FP_ALT_KP 120.0f
#define FP_ALT_KI 10.0f
#define FP_ALT_KD 90.0f
#define FP_ALT_STEP_TICKS 40

static int g_checks = 0;
static int g_fails = 0;
static const char *g_json = NULL;
static int g_fast = 0;
static const char *g_filter = NULL;
static int g_airmode_state = 0;

#define CHECK(cond, msg)                                                                           \
    do {                                                                                           \
        g_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            printf("FAIL: %s\n", msg);                                                             \
            g_fails++;                                                                             \
        }                                                                                          \
    } while (0)

#if defined(MT_FC_BACKEND_BETAFLIGHT)
#define BACKEND_NAME "betaflight"
#elif defined(MT_FC_BACKEND_CLEANROOM)
#define BACKEND_NAME "cleanroom"
#else
#define BACKEND_NAME "unknown"
#endif

typedef enum {
    K_STEP = 0,
    K_DOUBLET = 1,
    K_SINE = 2,
    K_CENTER = 3,
    K_THROTTLE = 4,
    K_GROUND = 5,
    K_DSTEP = 6,    /* T-193: double-step, две ступеньки одного знака 0.2 -> 0.4 */
    K_LOWTHR = 7,   /* T-193: низкий газ + полный стик (airmode-off микс) */
    K_OVERFLOW = 8, /* T-193: насыщение FSR -> GYRO_OVERFLOW/0x95 latch */
    K_RESPAWN = 9,  /* T-201: 5 циклов respawn (fc_on_respawn) + step-проверка после 5-го */
    K_OVERFLOW_BOUNDARY = 10 /* T-204: короткие пики на границах крэша/respawn — без ложного latch */
} fp_kind;

typedef struct {
    const char *id;
    fp_kind kind;
    int axis;    /* 0 roll, 1 pitch, 2 yaw */
    int sign;    /* +1 / -1 */
    float mag;   /* отклонение стика 0..1 */
    float freq;  /* sine, Гц */
    int sat;     /* выше общего предела yaw */
    int fast;    /* входит в быстрый набор */
    int hold;    /* override длительности импульса, тиков (0 = авто) */
    uint16_t us; /* K_THROTTLE: значение газа, мкс */
    int off;     /* K_CENTER: смещение, мкс; K_GROUND: 0 rest, 1 takeoff */
} fp_case;

typedef struct {
    const char *id;
    int kind;
    int axis;
    int sat;
    int fast;
    int off;
    int finite;
    int sign_ok;
    float want;
    float mean;
    float mean2;
    float rms;
    float peak;
    float overshoot_pct;
    float rise_ms;
    float lag_ms;
    float post_max;
    float settle_ms; /* T-133/PO: время успокоения после release (step/doublet) */
    float cross_max;
    float angle_deg;
    float pos_delta_m;
    float pos_dh_m;
    float pos_dv_m;
    float pos5_dh_m;
    float pos5_dv_m;
    float roll_deg;
    float pitch_deg;
    float value;
    float hover_us;
    float hover_y_m;
    float hover_vy_mps;
    float checks;
    float fails;
    /* T-193: метрики для double-step/racing/low-thr/overflow (парные CR<->BF). */
    float want2;
    int class_id;
    int preset_id;
    int overflow_hits;
    int overflow_false_hits; /* T-204: тики с overflow до реального спайка */
    int respawn_count; /* T-201: число выполненных fc_on_respawn (ожидается 5) */
    float overflow_clear_ms;
    float overflow_spread;
    float normal_spread;
    int armed_ticks;
    int motor_n;
    float motor_mean;
    float motor_min;
    float motor_max;
    float motor_spread;
    float motor[4];
    float dshot_max;
    int motor_sat_ticks;
    int motor_idle_ticks;
    float vbat_min;
    float vbat_end;
    float ibat_max;
    float ibat_end;
    /* T-202: переходный процесс питания/моторов вокруг respawn (RS_TRANS тиков). */
    int resp_ticks;
    float resp_vbat_min;
    float resp_vbat_cell_min;
    float resp_ibat_max;
    float resp_motor_mean;
    float resp_motor_spread;
    float resp_motor_max;
    float resp_dshot_max;
    int resp_sat_ticks;
    int resp_overflow_hits;
    /* T-212: force disarm на respawn — disarmed-тики, задержка re-arm после
     * AUX low->high и максимум моторов/DShot в disarmed-состоянии. */
    int resp_disarmed_ticks;
    int resp_rearm_ticks;
    float resp_motor_zero_max;
} fp_metric;

static const fp_case g_cases[] = {
    /* step ниже/на общем пределе yaw: 2.164 рад/с при s=0.4 */
    {"step_roll_p_0.1", K_STEP, 0, +1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_roll_n_0.1", K_STEP, 0, -1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_roll_p_0.2", K_STEP, 0, +1, 0.20f, 0.0f, 0, 1, 0, 0u, 0},
    {"step_roll_n_0.2", K_STEP, 0, -1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_roll_p_0.4", K_STEP, 0, +1, 0.40f, 0.0f, 0, 1, 0, 0u, 0},
    {"step_roll_n_0.4", K_STEP, 0, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_pitch_p_0.1", K_STEP, 1, +1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_pitch_n_0.1", K_STEP, 1, -1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_pitch_p_0.2", K_STEP, 1, +1, 0.20f, 0.0f, 0, 1, 0, 0u, 0},
    {"step_pitch_n_0.2", K_STEP, 1, -1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_pitch_p_0.4", K_STEP, 1, +1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_pitch_n_0.4", K_STEP, 1, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_yaw_p_0.1", K_STEP, 2, +1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_yaw_n_0.1", K_STEP, 2, -1, 0.10f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_yaw_p_0.2", K_STEP, 2, +1, 0.20f, 0.0f, 0, 1, 0, 0u, 0},
    {"step_yaw_n_0.2", K_STEP, 2, -1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_yaw_p_0.4", K_STEP, 2, +1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"step_yaw_n_0.4", K_STEP, 2, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    /* длинный манёвр (1 с удержания): Level A steady/overshoot/rms/post +
     * Level B угол <=5 град на длинном манёвре */
    {"step_roll_long_0.4", K_STEP, 0, +1, 0.40f, 0.0f, 0, 0, 8000, 0u, 0},
    /* высокий yaw: выше порога паритета 3.6 рад/с (T-133/PO; уровень Level A,
     * не production-лимит). T-146: оба FC выходят на нормальные рейты
     * ~670 dps (11.694 рад/с) вместо старого плато 3.595 рад/с — проверяются
     * знак, нормальное слежение, ограниченность (FCP_YAW_HIGH_MAX_RPS),
     * устойчивость (rms) и затухание (settle); s=0.4 (2.164 рад/с) ниже
     * порога и идёт полным паритетом Level A */
    {"yaw_high_p_0.6", K_STEP, 2, +1, 0.60f, 0.0f, 1, 0, 8000, 0u, 0},
    {"yaw_high_n_0.6", K_STEP, 2, -1, 0.60f, 0.0f, 1, 0, 8000, 0u, 0},
    {"yaw_high_p_0.8", K_STEP, 2, +1, 0.80f, 0.0f, 1, 1, 8000, 0u, 0},
    {"yaw_high_n_0.8", K_STEP, 2, -1, 0.80f, 0.0f, 1, 0, 8000, 0u, 0},
    {"yaw_high_p_1.0", K_STEP, 2, +1, 1.00f, 0.0f, 1, 0, 8000, 0u, 0},
    {"yaw_high_n_1.0", K_STEP, 2, -1, 1.00f, 0.0f, 1, 0, 8000, 0u, 0},
    /* doublet: +s -> пауза 0.5 с -> -s, симметрия и остаточное вращение */
    {"doublet_roll", K_DOUBLET, 0, +1, 0.40f, 0.0f, 0, 1, 8000, 0u, 0},
    {"doublet_pitch", K_DOUBLET, 1, +1, 0.40f, 0.0f, 0, 0, 8000, 0u, 0},
    {"doublet_yaw", K_DOUBLET, 2, +1, 0.40f, 0.0f, 0, 0, 8000, 0u, 0},
    /* sine: усиление/лаг/перекрёстная связь */
    {"sine_roll_0.5_0.25", K_SINE, 0, +1, 0.25f, 0.5f, 0, 0, 0, 0u, 0},
    {"sine_roll_0.5_0.50", K_SINE, 0, +1, 0.50f, 0.5f, 0, 1, 0, 0u, 0},
    {"sine_pitch_0.5_0.25", K_SINE, 1, +1, 0.25f, 0.5f, 0, 0, 0, 0u, 0},
    {"sine_pitch_0.5_0.50", K_SINE, 1, +1, 0.50f, 0.5f, 0, 0, 0, 0u, 0},
    {"sine_yaw_0.5_0.25", K_SINE, 2, +1, 0.25f, 0.5f, 0, 0, 0, 0u, 0},
    {"sine_yaw_0.5_0.50", K_SINE, 2, +1, 0.50f, 0.5f, 0, 0, 0, 0u, 0},
    {"sine_roll_2.0_0.25", K_SINE, 0, +1, 0.25f, 2.0f, 0, 0, 0, 0u, 0},
    {"sine_roll_2.0_0.50", K_SINE, 0, +1, 0.50f, 2.0f, 0, 1, 0, 0u, 0},
    {"sine_pitch_2.0_0.25", K_SINE, 1, +1, 0.25f, 2.0f, 0, 0, 0, 0u, 0},
    {"sine_pitch_2.0_0.50", K_SINE, 1, +1, 0.50f, 2.0f, 0, 0, 0, 0u, 0},
    {"sine_yaw_2.0_0.25", K_SINE, 2, +1, 0.25f, 2.0f, 0, 0, 0, 0u, 0},
    {"sine_yaw_2.0_0.50", K_SINE, 2, +1, 0.50f, 2.0f, 0, 0, 0, 0u, 0},
    /* центр/дрейф: 10 с нейтрали и смещения центра +-2/+-5/+-10 мкс */
    {"center_neutral_air", K_CENTER, 0, 0, 0.0f, 0.0f, 0, 0, 0, 0u, 0},
    {"center_offset_p2", K_CENTER, 0, +1, 0.0f, 0.0f, 0, 1, 0, 0u, 2},
    {"center_offset_n2", K_CENTER, 0, -1, 0.0f, 0.0f, 0, 0, 0, 0u, -2},
    {"center_offset_p5", K_CENTER, 0, +1, 0.0f, 0.0f, 0, 1, 0, 0u, 5},
    {"center_offset_n5", K_CENTER, 0, -1, 0.0f, 0.0f, 0, 0, 0, 0u, -5},
    {"center_offset_p10", K_CENTER, 0, +1, 0.0f, 0.0f, 0, 0, 0, 0u, 10},
    {"center_offset_n10", K_CENTER, 0, -1, 0.0f, 0.0f, 0, 0, 0, 0u, -10},
    /* газ -> motor_cmd (общая карта T-128/T-131) */
    {"throttle_1000", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 1, 0, 1000u, 0},
    {"throttle_1050", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 1, 0, 1050u, 0},
    {"throttle_1100", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1100u, 0},
    {"throttle_1200", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1200u, 0},
    {"throttle_1239", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1239u, 0},
    {"throttle_1253", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 1, 0, 1253u, 0},
    {"throttle_1500", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1500u, 0},
    {"throttle_1800", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 0, 0, 1800u, 0},
    {"throttle_2000", K_THROTTLE, 0, 0, 0.0f, 0.0f, 0, 1, 0, 2000u, 0},
    /* контакт/земля: покой 10 с и hover-взлёт */
    {"ground_rest", K_GROUND, 0, 0, 0.0f, 0.0f, 0, 1, 0, 0u, 0},
    {"ground_takeoff", K_GROUND, 0, 0, 0.0f, 0.0f, 0, 1, 0, 0u, 1},
    /* T-193: double-step (две ступеньки одного знака 0.2 -> 0.4) по всем осям */
    {"dstep_roll_p", K_DSTEP, 0, +1, 0.40f, 0.0f, 0, 1, 0, 0u, 0},
    {"dstep_roll_n", K_DSTEP, 0, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"dstep_pitch_p", K_DSTEP, 1, +1, 0.40f, 0.0f, 0, 1, 0, 0u, 0},
    {"dstep_pitch_n", K_DSTEP, 1, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    {"dstep_yaw_p", K_DSTEP, 2, +1, 0.40f, 0.0f, 0, 1, 0, 0u, 0},
    {"dstep_yaw_n", K_DSTEP, 2, -1, 0.40f, 0.0f, 0, 0, 0, 0u, 0},
    /* T-193: полные стики roll/pitch (sat=2: ограниченность/устойчивость) */
    {"step_roll_p_1.0", K_STEP, 0, +1, 1.00f, 0.0f, 2, 1, 8000, 0u, 0},
    {"step_roll_n_1.0", K_STEP, 0, -1, 1.00f, 0.0f, 2, 0, 8000, 0u, 0},
    {"step_pitch_p_1.0", K_STEP, 1, +1, 1.00f, 0.0f, 2, 1, 8000, 0u, 0},
    {"step_pitch_n_1.0", K_STEP, 1, -1, 1.00f, 0.0f, 2, 0, 8000, 0u, 0},
    /* T-193: yaw у общего предела 3.6 рад/с и выше */
    {"yaw_limit_p_0.53", K_STEP, 2, +1, 0.53f, 0.0f, 0, 1, 8000, 0u, 0},
    {"yaw_limit_n_0.53", K_STEP, 2, -1, 0.53f, 0.0f, 0, 0, 8000, 0u, 0},
    {"yaw_over_p_0.55", K_STEP, 2, +1, 0.55f, 0.0f, 1, 1, 8000, 0u, 0},
    {"yaw_over_n_0.55", K_STEP, 2, -1, 0.55f, 0.0f, 1, 0, 8000, 0u, 0},
    /* T-193: низкий газ + полный стик -> моторы/airmode-off scaling */
    {"lowthr_roll_full_1000", K_LOWTHR, 0, +1, 1.00f, 0.0f, 0, 1, 0, 1000u, 0},
    {"lowthr_pitch_full_1050", K_LOWTHR, 1, +1, 1.00f, 0.0f, 0, 1, 0, 1050u, 0},
    {"lowthr_yaw_full_1000", K_LOWTHR, 2, +1, 1.00f, 0.0f, 0, 1, 0, 1000u, 0},
    /* T-193: overflow 0x95 (насыщение FSR > 0.98, latch ~50 мс) */
    {"overflow_spike_fsr", K_OVERFLOW, 0, +1, 1.00f, 0.0f, 0, 1, 0, 0u, 0},
    /* T-204: короткие (1/2/9 тиков) сырые пики на границе крэша/respawn
     * (кламп 40 рад/с = 2291.8 dps) не поднимают latch; устойчивый 15-мс
     * спайк >0.98*FSR ловится с тем же latch ~50 мс. */
    {"overflow_boundary_t204", K_OVERFLOW_BOUNDARY, 0, +1, 1.00f, 0.0f, 0, 1, 0, 0u, 0},
    /* T-193: 5"/7" Racing на общем per-class профиле T-191 (preset r5_/r7_).
     * Roll/pitch step 0.2 (<=37° за 1 с) — манёвр остаётся в воздухе без
     * кувырка; yaw 0.4/1.0 без крена; sine 0.5 2 Гц (±13°). */
    {"r5_step_roll_0.2", K_STEP, 0, +1, 0.20f, 0.0f, 0, 1, 8000, 0u, 0},
    {"r5_step_pitch_0.2", K_STEP, 1, +1, 0.20f, 0.0f, 0, 0, 8000, 0u, 0},
    {"r5_step_yaw_0.4", K_STEP, 2, +1, 0.40f, 0.0f, 0, 0, 8000, 0u, 0},
    {"r5_yaw_high_1.0", K_STEP, 2, +1, 1.00f, 0.0f, 1, 0, 8000, 0u, 0},
    {"r5_sine_roll_2.0_0.50", K_SINE, 0, +1, 0.50f, 2.0f, 0, 0, 0, 0u, 0},
    {"r5_lowthr_roll_full", K_LOWTHR, 0, +1, 1.00f, 0.0f, 0, 1, 0, 1000u, 0},
    {"r5_overflow_spike", K_OVERFLOW, 0, +1, 1.00f, 0.0f, 0, 0, 0, 0u, 0},
    {"r7_step_roll_0.2", K_STEP, 0, +1, 0.20f, 0.0f, 0, 1, 8000, 0u, 0},
    {"r7_step_pitch_0.2", K_STEP, 1, +1, 0.20f, 0.0f, 0, 0, 8000, 0u, 0},
    {"r7_step_yaw_0.4", K_STEP, 2, +1, 0.40f, 0.0f, 0, 0, 8000, 0u, 0},
    {"r7_yaw_high_0.6", K_STEP, 2, +1, 0.60f, 0.0f, 1, 0, 8000, 0u, 0},
    /* T-195: полный стик yaw 7" (T-193/T-194: settle 1622-1624 мс > 1.5 с). */
    {"r7_yaw_high_1.0", K_STEP, 2, +1, 1.00f, 0.0f, 1, 0, 8000, 0u, 0},
    {"r7_sine_roll_2.0_0.50", K_SINE, 0, +1, 0.50f, 2.0f, 0, 0, 0, 0u, 0},
    {"r7_lowthr_roll_full", K_LOWTHR, 0, +1, 1.00f, 0.0f, 0, 1, 0, 1000u, 0},
    {"r7_overflow_spike", K_OVERFLOW, 0, +1, 1.00f, 0.0f, 0, 0, 0, 0u, 0},
    /* T-195: 3" cinewhoop (preset r3_) — per-class профиль 3" в parity-матрице. */
    {"r3_step_roll_0.2", K_STEP, 0, +1, 0.20f, 0.0f, 0, 1, 8000, 0u, 0},
    {"r3_step_pitch_0.2", K_STEP, 1, +1, 0.20f, 0.0f, 0, 1, 8000, 0u, 0},
    {"r3_step_yaw_0.4", K_STEP, 2, +1, 0.40f, 0.0f, 0, 1, 8000, 0u, 0},
    {"r3_yaw_high_0.8", K_STEP, 2, +1, 0.80f, 0.0f, 1, 0, 8000, 0u, 0},
    {"r3_yaw_high_1.0", K_STEP, 2, +1, 1.00f, 0.0f, 1, 0, 8000, 0u, 0},
    {"r3_sine_roll_2.0_0.50", K_SINE, 0, +1, 0.50f, 2.0f, 0, 0, 0, 0u, 0},
    {"r3_lowthr_roll_full", K_LOWTHR, 0, +1, 1.00f, 0.0f, 0, 0, 0, 1000u, 0},
    {"r3_overflow_spike", K_OVERFLOW, 0, +1, 1.00f, 0.0f, 0, 0, 0, 0u, 0},
    /* T-201: регрессия CR<->BF после 5-го respawn: 5 циклов возмущение ->
     * fc_on_respawn, затем step-проверка roll/yaw (RMS/насыщение/overflow). */
    {"r5_respawn5_roll_0.2", K_RESPAWN, 0, +1, 0.20f, 0.0f, 0, 1, 0, 0u, 0},
    {"r5_respawn5_yaw_0.2", K_RESPAWN, 2, +1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
    /* T-202: 7 Racing — тот же respawn-сценарий с окном переходного процесса
     * vbat/ibat/cell/motor_cmd/saturation/overflow вокруг каждого respawn. */
    {"r7_respawn5_roll_0.2", K_RESPAWN, 0, +1, 0.20f, 0.0f, 0, 1, 0, 0u, 0},
    {"r7_respawn5_pitch_0.2", K_RESPAWN, 1, +1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
    {"r7_respawn5_yaw_0.2", K_RESPAWN, 2, +1, 0.20f, 0.0f, 0, 0, 0, 0u, 0},
};

static int selected(const fp_case *c) {
    if (g_fast && !c->fast)
        return 0;
    if (g_filter && !strstr(c->id, g_filter))
        return 0;
    return 1;
}

/* T-193/T-195: пресет сценария: 0 = дефолтный 5" freestyle, 1 = 5" Racing,
 * 2 = 7" Racing, 3 = 3" Cinewhoop. Задаётся префиксом id
 * ("r5_"/"r7_"/"r3_"), чтобы не менять сигнатуру всех существующих записей. */
static int case_preset_id(const fp_case *c) {
    if (strncmp(c->id, "r5_", 3u) == 0)
        return 1;
    if (strncmp(c->id, "r7_", 3u) == 0)
        return 2;
    if (strncmp(c->id, "r3_", 3u) == 0)
        return 3;
    return 0;
}

static int case_class_id(const fp_case *c) {
    const int p = case_preset_id(c);
    if (p == 1)
        return FC_DRONE_CLASS_5IN_RACING;
    if (p == 2)
        return FC_DRONE_CLASS_7IN_RACING;
    if (p == 3)
        return FC_DRONE_CLASS_3IN;
    return FC_DRONE_CLASS_5IN;
}

/* T-193: загрузка Racing-пресетов (те же файлы, что у приложения/autotest).
 * Путь MT_PRESETS_DIR задаётся CMake; fallback "presets/..." для запуска из
 * корня репозитория. Результат кешируется: загрузка детерминирована. */
static int load_racing_preset(int preset, cp_desc *out) {
    static cp_desc cache[4];
    static int loaded[4] = {0, 0, 0, 0};
    static int ok[4] = {0, 0, 0, 0};
    if (preset <= 0 || preset > 3)
        return 0;
    if (!loaded[preset]) {
        const char *name = (preset == 1)   ? "drone_5_racing.json"
                           : (preset == 2) ? "drone_7_racing.json"
                                           : "drone_3_cinewhoop.json";
        char path[1024];
        char err[256] = {0};
        snprintf(path, sizeof(path), "%s/%s", MT_PRESETS_DIR, name);
        mt_status st = mt_preset_load_file(path, &cache[preset], err, sizeof(err));
        if (st != MT_OK) {
            snprintf(path, sizeof(path), "presets/%s", name);
            st = mt_preset_load_file(path, &cache[preset], err, sizeof(err));
        }
        loaded[preset] = 1;
        ok[preset] = (st == MT_OK) ? 1 : 0;
        if (!ok[preset]) {
            g_checks++;
            g_fails++;
            printf("FAIL: T-193 cannot load racing preset %s: %s\n", name, err);
        }
    }
    if (ok[preset])
        *out = cache[preset];
    return ok[preset];
}

/* BF rates ACTUAL (ADR-040): dps = s*rc_rate*10 + sign*...(movement)*s^2,
 * ось pitch -> FRD -y. T-193: рейты берутся из per-class профиля T-191
 * (5" Racing = 7/67/0 670 dps, 7" Racing = 7/55/0 550 dps). */
static float rate_from_stick_ex(int axis, float s, int preset) {
    const int cls = (preset == 1)   ? FC_DRONE_CLASS_5IN_RACING
                    : (preset == 2) ? FC_DRONE_CLASS_7IN_RACING
                    : (preset == 3) ? FC_DRONE_CLASS_3IN
                                    : FC_DRONE_CLASS_5IN;
    fc_parity_profile p = fc_parity_default_for_class(cls);
    float dps = fc_parity_rates_actual_dps(axis, s, &p);
    float r = dps / FP_DEG;
    if (axis == 1)
        r = -r;
    return r;
}

static float want_rate(const fp_case *c) {
    return rate_from_stick_ex(c->axis, (float)c->sign * c->mag, case_preset_id(c));
}

static fc_rc_input make_rc(uint16_t thr, uint16_t roll, uint16_t pitch, uint16_t yaw,
                           uint16_t aux) {
    fc_rc_input r;
    memset(&r, 0, sizeof(r));
    for (int i = 0; i < 16; i++)
        r.rc_us[i] = 1500u;
    r.rc_us[0] = roll;
    r.rc_us[1] = pitch;
    r.rc_us[2] = thr;
    r.rc_us[3] = yaw;
    r.rc_us[4] = aux;
    r.channel_count = 16u;
    return r;
}

static uint16_t stick_us_f(float signed_mag) {
    float v = 1500.0f + signed_mag * 500.0f;
    if (v < 1000.0f)
        v = 1000.0f;
    if (v > 2000.0f)
        v = 2000.0f;
    return (uint16_t)(v + 0.5f);
}

static float quat_angle_deg(mt_quat a, mt_quat b) {
    float d = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (d < 0.0f)
        d = -d;
    if (d > 1.0f)
        d = 1.0f;
    return 2.0f * atan2f(sqrtf(1.0f - d * d), d) * FP_DEG;
}

/* Углы roll/pitch относительно мировой вертикали (как test_ground_support). */
static void body_tilt_rp(mt_quat q, float *roll_deg, float *pitch_deg) {
    mt_vec3 up_in_body;
    mt_quat_unrotate_vec3(&up_in_body, q, (mt_vec3){0.0f, 1.0f, 0.0f});
    float px = up_in_body.x;
    if (px > 1.0f)
        px = 1.0f;
    if (px < -1.0f)
        px = -1.0f;
    *pitch_deg = atan2f(px, sqrtf(1.0f - px * px)) * FP_DEG;
    *roll_deg = atan2f(-up_in_body.y, -up_in_body.z) * FP_DEG;
}

static void set_cfg(const cp_desc *d, fc_config *cfg) {
    mt_sim_fc_default_config(d, 1u, cfg);
    cfg->gyro_model = (uint8_t)FC_GYRO_IDEAL;
    cfg->imu_mode = (uint8_t)FC_IMU_EXTERNAL; /* чистый общий сенсорный поток */
    cfg->osd.mode = (uint8_t)FC_OSD_MODE_NONE;
    cfg->bb.enabled = 0u;
    /* ADR-040/ADR-031: паритет сравнивается при нулевом cfg.tune. */
    memset(&cfg->tune, 0, sizeof(cfg->tune));
}

static int init_world_ex(cp_desc *d, int ground, int preset) {
    if (preset > 0) {
        if (!load_racing_preset(preset, d))
            return 0;
    } else {
        mt_default_desc(d);
    }
    d->spawn_pos.x = 0.0f;
    d->spawn_pos.z = 0.0f;
    /* Нулевой spawn_rot = каноническая уровневая ориентация ADR-020 §2
     * (FRD->world, вперёд=-Z, вправо=+X, вниз=-Y), как в cp_world/cp_reset. */
    d->spawn_rot.x = 0.0f;
    d->spawn_rot.y = 0.0f;
    d->spawn_rot.z = 0.0f;
    d->spawn_rot.w = 0.0f;
    d->master_seed = 1u;
    d->spawn_pos.y =
        ground ? d->body.body_radius_m : ((preset > 0) ? FP_HOVER_Y0_RACING : FP_HOVER_Y0);
    if (ground)
        d->body.ground_y_m = 0.0f;
    return 1;
}

static void init_world(cp_desc *d, int ground) {
    (void)init_world_ex(d, ground, 0);
}

static void check_airmode_config(void) {
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    int am = fc_parity_bf_airmode_enabled();
    g_airmode_state = am;
    CHECK(am == 0, "BF air mode disabled (T-133 PO requirement)");
#else
    g_airmode_state = 0;
#endif
}

static int default_hold(const fp_case *c) {
    if (c->hold > 0)
        return c->hold;
    if (c->kind == K_DOUBLET || c->kind == K_DSTEP)
        return 8000; /* 1 с на импульс/две ступеньки: установившийся отклик и затухание */
    if (c->kind == K_SINE) {
        int periods = c->freq < 1.0f ? 2 : 4;
        return (int)((float)periods / c->freq / FP_TICK_S + 0.5f);
    }
    if (c->kind == K_CENTER) {
        if (c->off == 0)
            return 80000; /* 10 с нейтрали */
        return 4000;      /* 0.5 с смещения */
    }
    /* step: 1 с удержания (steady-окно [0.5T,T]); угол 13/38/124 град для
     * s=0.1/0.2/0.4 — Level A угол проверяется для <=60 град (0.1/0.2),
     * длинный step_roll_long_0.4 идёт в Level B (<=5 град на длинном манёвре). */
    return 8000;
}

/* Общий прогон step/doublet/sine/center (T-193: также double-step и Racing). */
static void sim_dynamic(const fp_case *c, fp_metric *m) {
    const int preset = case_preset_id(c);
    const int is_neutral = (c->kind == K_CENTER && c->off == 0);
    const int hold = default_hold(c);
    int seq_len = hold;
    if (c->kind == K_DOUBLET)
        seq_len = 2 * hold + 4000;
    /* T-133/PO: для step/doublet/dstep хвост 3 с — достаточно, чтобы измерить
     * время успокоения после release (yaw 0.4 фактически ~1.27 с; post-окно
     * метрики post_max остаётся [T+0.1,T+1] с). */
    const int tail = is_neutral
                         ? 0
                         : (((c->kind == K_STEP) || (c->kind == K_DOUBLET) ||
                             (c->kind == K_DSTEP))
                                ? 24000
                                : 8000);
    int t_total = FP_T_EV + seq_len + tail;
    if (!is_neutral && t_total < FP_T_EV + 8001)
        t_total = FP_T_EV + 8001;

    cp_desc d;
    if (!init_world_ex(&d, 0, preset)) {
        m->fails += 1.0f;
        return;
    }
    char err[256] = {0};
    if (cp_validate(&d, err, sizeof(err)) != MT_OK) {
        printf("FAIL: %s cp_validate: %s\n", c->id, err);
        m->fails += 1.0f;
        return;
    }
    cp_world *w = cp_create(&d, NULL);
    if (!w) {
        printf("FAIL: %s cp_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    cp_reset(w, &d, 1u);

    fc_config cfg;
    set_cfg(&d, &cfg);
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        cp_destroy(w);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();

    cp_state st;
    cp_get_state(w, &st);
    fc_outputs fo;
    memset(&fo, 0, sizeof(fo));
    int have_out = 0;

    /* T-193: газ висения/база alt-hold по классу (5" Racing 1242 мкс,
     * 7" Racing 1380 мкс — те же значения, что scripts/run_autotest_flights). */
    const float base_us = (preset == 2)   ? 1190.0f
                          : (preset == 1) ? 1205.0f
                          : (preset == 3) ? 1300.0f
                                          : FP_HOVER_BASE_US;
    const float hover_y0 = (preset > 0) ? FP_HOVER_Y0_RACING : FP_HOVER_Y0;
    float thr_cmd = base_us;
    float alt_int = 0.0f;
    uint16_t frozen_thr = 0u;
    float hover_y = 0.0f, hover_vy = 0.0f;

    double sum[3] = {0.0, 0.0, 0.0};
    double sum2[3] = {0.0, 0.0, 0.0};
    double sum_d1 = 0.0;
    int n_d1 = 0;
    double sum2axis = 0.0;
    double sum2_p2 = 0.0;
    int n = 0, n2 = 0;
    double peak_cmd = 0.0, peak_abs = 0.0;
    double cross_max = 0.0;
    double post_max = 0.0;
    int settle_last_tick = -1;
    double drift_max = 0.0, drift_max5 = 0.0;
    double tilt_max = 0.0, roll_max = 0.0, pitch_max = 0.0;
    /* T-193: моторы/газ/vbat/ibat/overflow в окне измерения. */
    int overflow_hits = 0;
    int armed_ticks = 0;
    int motor_n = 0;
    double motor_sum = 0.0, motor_min = 1e9, motor_max = -1e9, motor_spread = 0.0;
    double motor_sum_i[4] = {0.0, 0.0, 0.0, 0.0};
    double dshot_max = 0.0;
    int motor_sat_ticks = 0, motor_idle_ticks = 0;
    double vbat_min = 1e9, ibat_max = 0.0;
    /* sine LS */
    double sc = 0.0, ss = 0.0, scc = 0.0, scs = 0.0, sss = 0.0;
    double err2 = 0.0;
    int n_sine = 0;
    float hist[8200];
    int nhist = 0;

    mt_quat q0 = {0, 0, 0, 1}, q1 = {0, 0, 0, 1};
    mt_vec3 p0 = {0, 0, 0}, p1 = {0, 0, 0}, p5 = {0, 0, 0};
    const int rel1 = FP_T_EV + hold;
    const int rel2 = FP_T_EV + seq_len;
    const int ss0 = FP_T_EV + ((c->kind == K_DSTEP) ? (hold / 2 + 2000) : (hold / 2));
    const int ss2_0 = FP_T_EV + hold + 4000 + hold / 2;
    const int ss2_1 = FP_T_EV + 2 * hold + 4000;
    const int sine_skip = (int)(0.25f / c->freq * 8000.0f + 0.5f);

    for (int t = 0; t < t_total; t++) {
        uint16_t thr = 1000u, aux = 1000u;
        uint16_t r = 1500u, p = 1500u, y = 1500u;
        if (t >= FP_T_ARM)
            aux = 2000u;
        if (t >= FP_T_THR) {
            if (t < FP_T_EV) {
                if (((t - FP_T_THR) % FP_ALT_STEP_TICKS) == 0) {
                    float ey = hover_y0 - st.pose.pos.y;
                    float vy = st.pose.vel.y;
                    if (ey > 3.0f)
                        ey = 3.0f;
                    if (ey < -3.0f)
                        ey = -3.0f;
                    alt_int += ey * (FP_ALT_STEP_TICKS * FP_TICK_S);
                    if (alt_int > 1.0f)
                        alt_int = 1.0f;
                    if (alt_int < -1.0f)
                        alt_int = -1.0f;
                    float u = base_us + FP_ALT_KP * ey - FP_ALT_KD * vy +
                              FP_ALT_KI * alt_int;
                    if (u < 1100.0f)
                        u = 1100.0f;
                    if (u > 1700.0f)
                        u = 1700.0f;
                    thr_cmd = u;
                }
                thr = (uint16_t)(thr_cmd + 0.5f);
            } else {
                if (frozen_thr == 0u) {
                    frozen_thr = (uint16_t)(thr_cmd + 0.5f);
                    hover_y = st.pose.pos.y;
                    hover_vy = st.pose.vel.y;
                }
                thr = frozen_thr;
            }
        }

        if (c->kind == K_STEP || c->kind == K_DOUBLET || c->kind == K_DSTEP) {
            float s = 0.0f;
            if (c->kind == K_DSTEP) {
                if (t >= FP_T_EV && t < FP_T_EV + hold / 2)
                    s = (float)c->sign * c->mag * 0.5f;
                else if (t >= FP_T_EV + hold / 2 && t < FP_T_EV + hold)
                    s = (float)c->sign * c->mag;
            } else if (t >= FP_T_EV && t < FP_T_EV + hold) {
                s = (float)c->sign * c->mag;
            }
            if (c->kind == K_DOUBLET && t >= rel1 + 4000 && t < rel2)
                s = -(float)c->sign * c->mag;
            uint16_t us = stick_us_f(s);
            if (c->axis == 0)
                r = us;
            else if (c->axis == 1)
                p = us;
            else
                y = us;
        } else if (c->kind == K_SINE) {
            float s = 0.0f;
            if (t >= FP_T_EV && t < rel1)
                s = c->mag * sinf(2.0f * FP_PI * c->freq * (float)(t - FP_T_EV) * FP_TICK_S);
            uint16_t us = stick_us_f(s);
            if (c->axis == 0)
                r = us;
            else if (c->axis == 1)
                p = us;
            else
                y = us;
        } else if (c->kind == K_CENTER && c->off != 0 && t >= FP_T_EV && t < rel1) {
            r = stick_us_f((float)c->off / 500.0f);
        }

        fc_rc_input rc = make_rc(thr, r, p, y, aux);
        fc_set_rc(fc, &rc);
        cp_esc_input in;
        memset(&in, 0, sizeof(in));
        if (have_out) {
            for (int i = 0; i < 4; i++)
                in.dshot[i] = fo.dshot[i];
            in.dshot_valid = 0x0Fu;
        }
        cp_step(w, &in, &st);
        fc_sensors fs;
        mt_sim_fc_fill_sensors(&st, (uint64_t)t, &fs);
        fc_step(fc, &fs, &fo);
        have_out = 1;

        const float gv[3] = {st.gyro_body.x, st.gyro_body.y, st.gyro_body.z};
        const int in_hold = (t >= FP_T_EV && t < rel1);
        const int in_steady = is_neutral ? in_hold : (t >= ss0 && t < rel1);
        const int in_steady1 = (c->kind == K_DSTEP && t >= FP_T_EV + 2000 &&
                                t < FP_T_EV + hold / 2);
        const int in_steady2 = (c->kind == K_DOUBLET && t >= ss2_0 && t < ss2_1);
        const int in_post = (t >= rel2 + 800 && t < rel2 + 8000);

        /* T-193: overflow latch / armed / моторы / питание в окне манёвра. */
        if (fo.status_flags & FC_STATUS_GYRO_OVERFLOW)
            overflow_hits++;
        if (fo.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED)
            armed_ticks++;
        if (in_hold && c->kind != K_CENTER) {
            double tick_spread = 0.0;
            double tmin = 1e9, tmax = -1e9;
            for (int i = 0; i < 4; i++) {
                double cm = (double)fo.motor_cmd[i];
                motor_sum += cm;
                motor_sum_i[i] += cm;
                if (cm < tmin)
                    tmin = cm;
                if (cm > tmax)
                    tmax = cm;
                if (cm > motor_max)
                    motor_max = cm;
                if (cm < motor_min)
                    motor_min = cm;
                if (cm >= 0.999)
                    motor_sat_ticks++;
                if (cm <= 0.072)
                    motor_idle_ticks++;
                if ((double)fo.dshot[i] > dshot_max)
                    dshot_max = (double)fo.dshot[i];
            }
            tick_spread = tmax - tmin;
            motor_spread += tick_spread;
            motor_n++;
            if ((double)st.vbat_v < vbat_min)
                vbat_min = (double)st.vbat_v;
            if ((double)st.ibat_a > ibat_max)
                ibat_max = (double)st.ibat_a;
        }

        if (t == FP_T_EV) {
            q0 = st.pose.rot;
            p0 = st.pose.pos;
        }
        if (c->kind == K_DOUBLET) {
            if (t == rel2 - 1)
                q1 = st.pose.rot;
        } else if (c->kind == K_STEP || c->kind == K_CENTER || c->kind == K_DSTEP) {
            if (t == rel1 - 1)
                q1 = st.pose.rot;
        }
        if (t == FP_T_EV + 8000)
            p1 = st.pose.pos;
        if (t == FP_T_EV + 40000)
            p5 = st.pose.pos;

        if (c->kind == K_CENTER && is_neutral) {
            float roll = 0.0f, pitch = 0.0f;
            body_tilt_rp(st.pose.rot, &roll, &pitch);
            if (fabsf(roll) > roll_max)
                roll_max = fabsf(roll);
            if (fabsf(pitch) > pitch_max)
                pitch_max = fabsf(pitch);
            if (fabsf(roll) > tilt_max)
                tilt_max = fabsf(roll);
            if (fabsf(pitch) > tilt_max)
                tilt_max = fabsf(pitch);
            for (int k = 0; k < 3; k++) {
                double a = fabs((double)gv[k]);
                if (a > drift_max)
                    drift_max = a;
                if (t >= FP_T_EV + hold - 40000 && a > drift_max5)
                    drift_max5 = a;
            }
            sum[c->axis] += gv[c->axis];
            sum2[c->axis] += (double)gv[c->axis] * (double)gv[c->axis];
            n++;
            continue;
        }

        if (c->kind == K_SINE) {
            if (t >= FP_T_EV + sine_skip && t < rel1) {
                double ph = 2.0 * (double)FP_PI * (double)c->freq * (double)(t - FP_T_EV) *
                            (double)FP_TICK_S;
                double co = cos(ph), si = sin(ph);
                const double ysgn = (c->axis == 1) ? -1.0 : 1.0;
                double yv = (double)gv[c->axis] * ysgn;
                sc += yv * co;
                ss += yv * si;
                scc += co * co;
                scs += co * si;
                sss += si * si;
                float s_in = c->mag * sinf(2.0f * FP_PI * c->freq * (float)(t - FP_T_EV) * FP_TICK_S);
                double w_des = (double)rate_from_stick_ex(c->axis, s_in, preset);
                double e = (double)gv[c->axis] - w_des;
                err2 += e * e;
                n_sine++;
                double aa = fabs((double)gv[c->axis]);
                if (aa > peak_abs)
                    peak_abs = aa;
                for (int k = 0; k < 3; k++) {
                    if (k == c->axis)
                        continue;
                    double o = fabs((double)gv[k]);
                    if (o > cross_max)
                        cross_max = o;
                }
            }
        } else {
            if (in_steady1) {
                sum_d1 += gv[c->axis];
                n_d1++;
            }
            if (in_steady) {
                for (int k = 0; k < 3; k++) {
                    sum[k] += gv[k];
                    sum2[k] += (double)gv[k] * (double)gv[k];
                }
                sum2axis += (double)gv[c->axis] * (double)gv[c->axis];
                n++;
            }
            if (in_steady2) {
                sum2_p2 += gv[c->axis];
                n2++;
            }
            if (in_hold) {
                double vice = (double)c->sign * (double)gv[c->axis];
                if (vice > peak_cmd)
                    peak_cmd = vice;
                double aa = fabs((double)gv[c->axis]);
                if (aa > peak_abs)
                    peak_abs = aa;
                if (nhist < (int)(sizeof(hist) / sizeof(hist[0])) &&
                    (c->kind == K_STEP || (c->kind == K_DOUBLET && t < rel1)))
                    hist[nhist++] = gv[c->axis];
            }
            if (in_steady) {
                for (int k = 0; k < 3; k++) {
                    if (k == c->axis)
                        continue;
                    double o = fabs((double)gv[k]);
                    if (o > cross_max)
                        cross_max = o;
                }
            }
        }
        if (in_post) {
            for (int k = 0; k < 3; k++) {
                double a = fabs((double)gv[k]);
                if (a > post_max)
                    post_max = a;
            }
        }
        /* T-133/PO: последний момент после release, когда |ω_основной оси| > 0.05. */
        if ((c->kind == K_STEP || c->kind == K_DOUBLET || c->kind == K_DSTEP) && t >= rel2 &&
            fabs((double)gv[c->axis]) > 0.05)
            settle_last_tick = t;
    }

    if (c->kind == K_STEP || c->kind == K_DOUBLET || c->kind == K_DSTEP) {
        if (settle_last_tick < 0)
            m->settle_ms = 0.0f;
        else if (settle_last_tick == t_total - 1)
            m->settle_ms = -1.0f; /* |ω| > 0.05 на конце хвоста: не успокоился */
        else
            m->settle_ms =
                (float)((double)(settle_last_tick - rel2) * (double)FP_TICK_S * 1000.0);
    }

    m->hover_us = (float)frozen_thr;
    m->hover_y_m = hover_y;
    m->hover_vy_mps = hover_vy;
    m->overflow_hits = overflow_hits;
    m->armed_ticks = armed_ticks;
    m->motor_n = motor_n;
    if (motor_n > 0) {
        m->motor_mean = (float)(motor_sum / (4.0 * (double)motor_n));
        m->motor_min = (float)motor_min;
        m->motor_max = (float)motor_max;
        m->motor_spread = (float)(motor_spread / (double)motor_n);
        m->dshot_max = (float)dshot_max;
        for (int i = 0; i < 4; i++)
            m->motor[i] = (float)(motor_sum_i[i] / (double)motor_n);
        if (vbat_min < 1e8)
            m->vbat_min = (float)vbat_min;
        m->ibat_max = (float)ibat_max;
    }
    m->vbat_end = st.vbat_v;
    m->ibat_end = st.ibat_a;
    m->motor_sat_ticks = motor_sat_ticks;
    m->motor_idle_ticks = motor_idle_ticks;

    if (c->kind == K_CENTER && is_neutral) {
        const double nd = n > 0 ? (double)n : 1.0;
        m->mean = (float)(sum[0] / nd);
        double var = sum2[0] / nd - (double)m->mean * (double)m->mean;
        m->rms = (float)sqrt(var > 0.0 ? var : 0.0);
        m->value = (float)drift_max5;
        m->peak = (float)drift_max;
        m->post_max = (float)drift_max5;
        m->angle_deg = (float)tilt_max;
        m->roll_deg = (float)roll_max;
        m->pitch_deg = (float)pitch_max;
        float dx = p5.x - p0.x, dz = p5.z - p0.z;
        m->pos_dh_m = sqrtf(dx * dx + dz * dz);
        m->pos_dv_m = p5.y - p0.y;
        m->pos_delta_m = m->pos_dh_m;
        m->want = 0.0f;
        m->sign_ok = 1;
        m->finite = mt_is_finite(m->mean) && mt_is_finite(m->rms) && mt_is_finite(m->value) &&
                    mt_is_finite(m->angle_deg) && mt_is_finite(m->pos_dh_m);
        CHECK(m->finite, "center neutral finite metrics");
        fc_destroy(fc);
        cp_destroy(w);
        return;
    }

    const double nd = n > 0 ? (double)n : 1.0;
    double mn = sum[c->axis] / nd;
    if (c->kind == K_CENTER) {
        /* смещение центра: value = установившаяся скорость по roll */
        m->mean = (float)mn;
        double var = sum2axis / nd - mn * mn;
        m->rms = (float)sqrt(var > 0.0 ? var : 0.0);
        m->value = m->mean;
        m->want = 0.0f;
        m->sign_ok = (c->off > 0) ? (m->mean > 0.0f) : ((c->off < 0) ? (m->mean < 0.0f) : 1);
        if (c->off <= 2 && c->off >= -2)
            m->sign_ok = fabsf(m->mean) <= 0.02f;
        m->peak = (float)peak_abs;
        m->overshoot_pct = 0.0f;
        m->cross_max = (float)cross_max;
        m->post_max = (float)post_max;
        m->angle_deg = quat_angle_deg(q0, q1);
        m->rise_ms = -1.0f;
        m->lag_ms = 0.0f;
    } else if (c->kind == K_SINE) {
        double det = scc * sss - scs * scs;
        double a = 0.0, b = 0.0;
        if (fabs(det) > 1e-12) {
            a = (sc * sss - ss * scs) / det;
            b = (ss * scc - sc * scs) / det;
        }
        double amp = sqrt(a * a + b * b);
        double phi = atan2(-a, b);
        double lag_ms = fabs(phi) / (2.0 * (double)FP_PI * (double)c->freq) * 1000.0;
        m->mean = (float)amp;
        m->value = (float)amp;
        m->lag_ms = (float)lag_ms;
        m->rms = (float)sqrt(n_sine > 0 ? err2 / (double)n_sine : 0.0);
        m->peak = (float)peak_abs;
        m->cross_max = (float)cross_max;
        m->post_max = (float)post_max;
        m->angle_deg = quat_angle_deg(q0, q1);
        m->want = fabsf(want_rate(c));
        m->sign_ok = (amp > 0.0) ? 1 : 0;
        m->overshoot_pct = 0.0f;
        m->rise_ms = -1.0f;
    } else {
        /* step / doublet / double-step / long */
        m->mean = (float)mn;
        double var = sum2axis / nd - mn * mn;
        m->rms = (float)sqrt(var > 0.0 ? var : 0.0);
        double pk = fabs(peak_cmd);
        m->peak = (float)pk;
        double ov = (pk - fabs(mn)) / (fabs(mn) > 0.05 ? fabs(mn) : 0.05) * 100.0;
        m->overshoot_pct = (float)(ov > 0.0 ? ov : 0.0);
        m->cross_max = (float)cross_max;
        m->post_max = (float)post_max;
        m->angle_deg = quat_angle_deg(q0, q1);
        m->want = want_rate(c);
        if (c->kind == K_DOUBLET) {
            m->mean2 = n2 > 0 ? (float)(sum2_p2 / (double)n2) : 0.0f;
            m->sign_ok = (m->mean * m->want > 0.0f) && (m->mean2 * m->want < 0.0f);
        } else if (c->kind == K_DSTEP) {
            /* T-193: double-step 0.2 -> 0.4 одного знака: mean=первая
             * ступенька, mean2=вторая; обе следуют знаку и вторая больше. */
            double mn1 = n_d1 > 0 ? sum_d1 / (double)n_d1 : 0.0;
            m->mean = (float)mn1;
            m->mean2 = (float)mn;
            m->want = rate_from_stick_ex(c->axis, (float)c->sign * c->mag * 0.5f, preset);
            m->want2 = rate_from_stick_ex(c->axis, (float)c->sign * c->mag, preset);
            m->sign_ok = (fabsf(m->want) > 0.05f)
                             ? (m->mean * m->want > 0.0f && m->mean2 * m->want2 > 0.0f &&
                                fabsf(m->mean2) > fabsf(m->mean))
                             : 1;
        } else {
            m->sign_ok = (fabsf(m->want) > 0.05f) ? (m->mean * m->want > 0.0f) : 1;
        }
        /* 10-90% фронт по |ω| установившейся скорости */
        if (fabsf(m->mean) > 0.02f && nhist > 0) {
            double sign = mn >= 0.0 ? 1.0 : -1.0;
            double lo = 0.1 * fabs(mn), hi = 0.9 * fabs(mn);
            int t10 = -1, t90 = -1;
            for (int i = 0; i < nhist; i++) {
                double v = sign * (double)hist[i];
                if (t10 < 0 && v >= lo)
                    t10 = i;
                if (t90 < 0 && v >= hi) {
                    t90 = i;
                    break;
                }
            }
            m->rise_ms = (t10 >= 0 && t90 >= 0)
                             ? (float)((t90 - t10) * (double)FP_TICK_S * 1000.0)
                             : -1.0f;
        } else {
            m->rise_ms = -1.0f;
        }
        m->lag_ms = 0.0f;
    }

    float dx = p1.x - p0.x, dz = p1.z - p0.z;
    m->pos_dh_m = sqrtf(dx * dx + dz * dz);
    m->pos_dv_m = p1.y - p0.y;
    m->pos_delta_m = m->pos_dh_m;
    m->pos5_dh_m = sqrtf((p5.x - p0.x) * (p5.x - p0.x) + (p5.z - p0.z) * (p5.z - p0.z));
    m->pos5_dv_m = p5.y - p0.y;
    m->roll_deg = 0.0f;
    m->pitch_deg = 0.0f;
    m->mean2 = (c->kind == K_DOUBLET || c->kind == K_DSTEP) ? m->mean2 : 0.0f;

    m->finite = mt_is_finite(m->mean) && mt_is_finite(m->rms) && mt_is_finite(m->peak) &&
                mt_is_finite(m->angle_deg) && mt_is_finite(m->post_max) &&
                mt_is_finite(m->overshoot_pct) && mt_is_finite(m->cross_max) &&
                mt_is_finite(m->pos_dh_m) && mt_is_finite(m->pos_dv_m) &&
                mt_is_finite(m->hover_y_m) && mt_is_finite(m->hover_vy_mps);

    CHECK(m->finite, "finite metrics");
    if (c->kind == K_STEP && fabsf(m->want) > 0.05f)
        CHECK(m->sign_ok, "rate sign follows stick");
    if (c->kind == K_DOUBLET)
        CHECK(m->sign_ok, "doublet pulse signs"); /* mean*want>0, mean2*want<0 */
    if (c->kind == K_DSTEP)
        CHECK(m->sign_ok, "double-step levels follow stick and increase");
    if (c->kind == K_CENTER && c->off != 0)
        CHECK(m->sign_ok, "center offset sign/snap");
    if (c->sat == 1) {
        /* T-146: нормальные рейты yaw на высоком стике (регрессия старого
         * плато ~206 dps): слежение в пределах 15% команды, ограниченность,
         * отсутствие раскачки и успокоение после отпускания. */
        CHECK(fabsf(m->mean - m->want) <= 0.15f * fabsf(m->want) + 0.05f,
              "high yaw tracks normal rate");
        CHECK(fabsf(m->mean) <= FCP_YAW_HIGH_MAX_RPS, "high yaw bounded");
        CHECK(m->rms <= 0.15f * fabsf(m->mean) + 0.05f, "high yaw steady (rms)");
        CHECK(m->settle_ms >= 0.0f && m->settle_ms <= 1500.0f, "high yaw settles");
    } else if (c->sat == 2) {
        /* T-193: полные стики roll/pitch (s=1.0): физический предел по тяге
         * у обоих; проверяются знак, ограниченность, отсутствие раскачки и
         * успокоение после отпускания. */
        CHECK(m->sign_ok, "full stick sign follows stick");
        CHECK(fabsf(m->mean) <= FCP_YAW_HIGH_MAX_RPS, "full stick bounded");
        CHECK(m->rms <= 0.15f * fabsf(m->mean) + 0.05f, "full stick steady (rms)");
        CHECK(m->settle_ms >= 0.0f && m->settle_ms <= 1500.0f, "full stick settles");
    }
    if ((c->kind == K_STEP || c->kind == K_DOUBLET || c->kind == K_DSTEP) && !c->sat)
        CHECK(m->settle_ms >= 0.0f, "settle time measured within tail");

    /* T-210: регрессия отскока/звона после нового per-class профиля (CR и BF
     * одинаково): бывший overshoot yaw 28-37 % снижен до <=26 %, settle yaw
     * сокращён; roll/pitch 3" не ухудшены сверх границ; высокий yaw успокаивается
     * раньше прежних 1123-1241 мс. Пороги измеряются в сим-тиках, не wall-clock. */
    if (strcmp(c->id, "step_yaw_p_0.2") == 0 || strcmp(c->id, "step_yaw_p_0.4") == 0 ||
        strcmp(c->id, "doublet_yaw") == 0 || strcmp(c->id, "r5_step_yaw_0.4") == 0 ||
        strcmp(c->id, "r3_step_yaw_0.4") == 0 || strcmp(c->id, "r7_step_yaw_0.4") == 0) {
        CHECK(m->overshoot_pct <= 26.0f, "T-210 yaw overshoot <= 26%");
        if (strcmp(c->id, "step_yaw_p_0.2") == 0)
            CHECK(m->settle_ms <= 560.0f, "T-210 yaw 0.2 settle <= 560 ms");
        else if (strcmp(c->id, "r5_step_yaw_0.4") == 0)
            CHECK(m->settle_ms <= 560.0f, "T-210 r5 yaw settle <= 560 ms");
        else if (strcmp(c->id, "r7_step_yaw_0.4") == 0)
            CHECK(m->settle_ms <= 700.0f, "T-210 r7 yaw settle <= 700 ms");
        else
            CHECK(m->settle_ms <= 650.0f, "T-210 yaw settle <= 650 ms");
    }
    if (strcmp(c->id, "r3_step_roll_0.2") == 0) {
        CHECK(m->overshoot_pct <= 35.0f && m->settle_ms <= 260.0f,
              "T-210 3in roll overshoot/settle bounded");
    }
    if (strcmp(c->id, "r3_step_pitch_0.2") == 0)
        CHECK(m->overshoot_pct <= 15.0f && m->settle_ms <= 260.0f,
              "T-210 3in pitch overshoot/settle bounded");
    if (strcmp(c->id, "yaw_high_p_0.6") == 0)
        CHECK(m->settle_ms <= 950.0f, "T-210 5in high yaw settle <= 950 ms");
    if (strcmp(c->id, "r3_yaw_high_0.8") == 0)
        CHECK(m->settle_ms <= 900.0f, "T-210 3in high yaw settle <= 900 ms");
    if (strcmp(c->id, "r7_yaw_high_0.6") == 0)
        CHECK(m->settle_ms <= 800.0f, "T-210 7in high yaw settle <= 800 ms");
    if (strcmp(c->id, "yaw_high_p_1.0") == 0)
        CHECK(m->settle_ms <= 1100.0f, "T-210 5in full yaw settle <= 1100 ms");

    fc_destroy(fc);
    cp_destroy(w);
}

/* Таблица газ->motor_cmd: только fc_ctx, нулевой гироскоп, 8 кГц. */
/* T-201: парный CR<->BF сценарий после 5-го respawn: hover-hold, 5 циклов
 * «возмущение стиком -> fc_on_respawn» (как mt_app по CP_STATE_FLAG_RESPAWNED),
 * затем контролируемый step по оси и замер устойчивого отклика (mean/rms),
 * насыщения моторов, overflow/0x95, питания и пост-реакции. */
static void sim_respawn(const fp_case *c, fp_metric *m) {
    const int preset = case_preset_id(c);
    cp_desc d;
    if (!init_world_ex(&d, 0, preset)) {
        m->fails += 1.0f;
        return;
    }
    char err[256] = {0};
    if (cp_validate(&d, err, sizeof(err)) != MT_OK) {
        printf("FAIL: %s cp_validate: %s\n", c->id, err);
        m->fails += 1.0f;
        return;
    }
    cp_world *w = cp_create(&d, NULL);
    if (!w) {
        printf("FAIL: %s cp_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    cp_reset(w, &d, 1u);
    fc_config cfg;
    set_cfg(&d, &cfg);
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        cp_destroy(w);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();

    cp_state st;
    cp_get_state(w, &st);
    fc_outputs fo;
    memset(&fo, 0, sizeof(fo));
    int have_out = 0;

    const float base_us = (preset == 2)   ? 1190.0f
                          : (preset == 1) ? 1205.0f
                          : (preset == 3) ? 1300.0f
                                          : FP_HOVER_BASE_US;
    const float hover_y0 = (preset > 0) ? FP_HOVER_Y0_RACING : FP_HOVER_Y0;
    float thr_cmd = base_us, alt_int = 0.0f;
    uint16_t frozen_thr = 0u;
    float hover_y = 0.0f, hover_vy = 0.0f;

    enum { RS_CYCLE = 4000, RS_NCYC = 5, RS_TRANS = 480, RS_REARM_LOW = 300, RS_REARM_HOLD = 120 };
    const int t_cycles_end = FP_T_EV + RS_NCYC * RS_CYCLE;
    const int t_step = t_cycles_end + 12000;
    const int t_step_end = t_step + 8000;
    const int t_total = t_step_end + 4000;

    int respawns = 0;
    int overflow_hits = 0;
    int armed_ticks = 0;
    double sum_axis = 0.0, sum2_axis = 0.0;
    int n_steady = 0;
    double cross_max = 0.0, post_max = 0.0;
    double motor_sum = 0.0, motor_min = 1e9, motor_max = -1e9, motor_spread = 0.0;
    double motor_sum_i[4] = {0.0, 0.0, 0.0, 0.0};
    double dshot_max = 0.0, vbat_min = 1e9, ibat_max = 0.0;
    int motor_n = 0, motor_sat_ticks = 0, motor_idle_ticks = 0;
    /* T-202: окно 60 мс после каждого fc_on_respawn. */
    int resp_left = 0;
    int resp_ticks = 0, resp_sat_ticks = 0, resp_overflow_hits = 0;
    double resp_vbat_min = 1e9, resp_ibat_max = 0.0, resp_motor_sum = 0.0;
    double resp_motor_spread = 0.0, resp_motor_max = -1e9, resp_dshot_max = 0.0;
    /* T-212: явный re-arm AUX low->high после respawn. */
    int rearm_left = 0;
    int rearm_hold = 0;
    int resp_window_pending = 0;
    int resp_window_started = 0;
    int respawn_age = -1;
    int resp_disarmed_ticks = 0;
    int resp_rearm_ticks = 0;
    double resp_motor_zero_max = 0.0;
    const double cells = (d.powertrain.battery.cells_series > 0u)
                             ? (double)d.powertrain.battery.cells_series
                             : 1.0;

    for (int t = 0; t < t_total; t++) {
        uint16_t thr = 1000u, aux = 1000u;
        uint16_t r = 1500u, p = 1500u, y = 1500u;
        if (t >= FP_T_ARM)
            aux = 2000u;
        if (t >= FP_T_THR) {
            if (t < t_step) {
                if (((t - FP_T_THR) % FP_ALT_STEP_TICKS) == 0) {
                    float ey = hover_y0 - st.pose.pos.y;
                    float vy = st.pose.vel.y;
                    if (ey > 3.0f)
                        ey = 3.0f;
                    if (ey < -3.0f)
                        ey = -3.0f;
                    alt_int += ey * (FP_ALT_STEP_TICKS * FP_TICK_S);
                    if (alt_int > 1.0f)
                        alt_int = 1.0f;
                    if (alt_int < -1.0f)
                        alt_int = -1.0f;
                    float u = base_us + FP_ALT_KP * ey - FP_ALT_KD * vy +
                              FP_ALT_KI * alt_int;
                    if (u < 1100.0f)
                        u = 1100.0f;
                    if (u > 1700.0f)
                        u = 1700.0f;
                    thr_cmd = u;
                }
                thr = (uint16_t)(thr_cmd + 0.5f);
            } else {
                if (frozen_thr == 0u) {
                    frozen_thr = (uint16_t)(thr_cmd + 0.5f);
                    hover_y = st.pose.pos.y;
                    hover_vy = st.pose.vel.y;
                }
                thr = frozen_thr;
            }
        }

        /* T-212: после respawn AUX удерживается low (arm_lock снимается),
         * затем high — явный новый ARM. */
        if (rearm_left > 0) {
            aux = 1000u;
            thr = 1000u;
            rearm_left--;
        } else if (rearm_hold > 0) {
            /* AUX high, газ низкий: BF ARM требует mincheck; фиксированное
             * окно выравнивает CR/BF до восстановления газа/окна метрик. */
            aux = 2000u;
            thr = 1000u;
            rearm_hold--;
        }
        int respawn_now = 0;
        if (t >= FP_T_EV && t < t_cycles_end) {
            const int k = (t - FP_T_EV) / RS_CYCLE;
            const int ph = (t - FP_T_EV) % RS_CYCLE;
            if (ph < 1600) {
                float s = ((k & 1) ? -1.0f : 1.0f) * 0.10f;
                uint16_t us = stick_us_f(s);
                if (c->axis == 0)
                    r = us;
                else if (c->axis == 1)
                    p = us;
                else
                    y = us;
            }
            if (ph == RS_CYCLE - 1)
                respawn_now = 1;
        } else if (t >= t_step && t < t_step_end) {
            uint16_t us = stick_us_f((float)c->sign * c->mag);
            if (c->axis == 0)
                r = us;
            else if (c->axis == 1)
                p = us;
            else
                y = us;
        }

        fc_rc_input rc = make_rc(thr, r, p, y, aux);
        cp_esc_input in;
        memset(&in, 0, sizeof(in));
        if (have_out) {
            for (int i = 0; i < 4; i++)
                in.dshot[i] = fo.dshot[i];
            in.dshot_valid = 0x0Fu;
        }
        cp_step(w, &in, &st);
        if (respawn_now && fc_on_respawn(fc) == 1) {
            respawns++;
            /* T-212: force disarm -> AUX low для снятия arm_lock + re-arm. */
            rearm_left = RS_REARM_LOW;
            rearm_hold = RS_REARM_HOLD;
            resp_window_pending = 1;
            resp_window_started = 0;
            rc.rc_us[4] = 1000u;
            rc.rc_us[2] = 1000u;
            respawn_age = 0;
        }
        fc_set_rc(fc, &rc);
        fc_sensors fs;
        mt_sim_fc_fill_sensors(&st, (uint64_t)t, &fs);
        fc_step(fc, &fs, &fo);
        have_out = 1;
        if (respawn_age >= 0) {
            respawn_age++;
            if (fo.flight_mode != (uint8_t)FC_FLIGHT_MODE_ARMED) {
                resp_disarmed_ticks++;
                for (int i = 0; i < 4; i++) {
                    double cm = (double)fo.motor_cmd[i];
                    double ds = (double)fo.dshot[i];
                    if (cm > resp_motor_zero_max)
                        resp_motor_zero_max = cm;
                    if (ds > resp_motor_zero_max)
                        resp_motor_zero_max = ds;
                }
            } else {
                resp_rearm_ticks = respawn_age;
                respawn_age = -1;
            }
        }
        if (resp_window_pending && rearm_left == 0 && rearm_hold == 0 &&
            !resp_window_started) {
            /* T-202: окно 60 мс после нового ARM (газ восстановлен на
             * следующем тике) — паритет переходного процесса моторов/питания. */
            resp_left = RS_TRANS;
            resp_window_pending = 0;
            resp_window_started = 1;
        }

        const float gv[3] = {st.gyro_body.x, st.gyro_body.y, st.gyro_body.z};
        if (fo.status_flags & FC_STATUS_GYRO_OVERFLOW)
            overflow_hits++;
        if (fo.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED)
            armed_ticks++;
        const int in_steady = (t >= t_step + 4000 && t < t_step_end);
        const int in_post = (t >= t_step_end && t < t_total);
        if (in_steady) {
            sum_axis += gv[c->axis];
            sum2_axis += (double)gv[c->axis] * (double)gv[c->axis];
            n_steady++;
            for (int k = 0; k < 3; k++) {
                if (k != c->axis) {
                    double o = fabs((double)gv[k]);
                    if (o > cross_max)
                        cross_max = o;
                }
            }
            double tmin = 1e9, tmax = -1e9;
            for (int i = 0; i < 4; i++) {
                double cm = (double)fo.motor_cmd[i];
                motor_sum += cm;
                motor_sum_i[i] += cm;
                if (cm < tmin)
                    tmin = cm;
                if (cm > tmax)
                    tmax = cm;
                if (cm > motor_max)
                    motor_max = cm;
                if (cm < motor_min)
                    motor_min = cm;
                if (cm >= 0.999)
                    motor_sat_ticks++;
                if (cm <= 0.072)
                    motor_idle_ticks++;
                if ((double)fo.dshot[i] > dshot_max)
                    dshot_max = (double)fo.dshot[i];
            }
            motor_spread += tmax - tmin;
            motor_n++;
            if ((double)st.vbat_v < vbat_min)
                vbat_min = (double)st.vbat_v;
            if ((double)st.ibat_a > ibat_max)
                ibat_max = (double)st.ibat_a;
        }
        if (in_post) {
            for (int k = 0; k < 3; k++) {
                double a = fabs((double)gv[k]);
                if (a > post_max)
                    post_max = a;
            }
        }
        if (resp_left > 0) {
            resp_ticks++;
            if (fo.status_flags & FC_STATUS_GYRO_OVERFLOW)
                resp_overflow_hits++;
            if ((double)st.vbat_v < resp_vbat_min)
                resp_vbat_min = (double)st.vbat_v;
            if ((double)st.ibat_a > resp_ibat_max)
                resp_ibat_max = (double)st.ibat_a;
            double tmin = 1e9, tmax = -1e9;
            for (int i = 0; i < 4; i++) {
                double cm = (double)fo.motor_cmd[i];
                resp_motor_sum += cm;
                if (cm < tmin)
                    tmin = cm;
                if (cm > tmax)
                    tmax = cm;
                if (cm > resp_motor_max)
                    resp_motor_max = cm;
                if (cm >= 0.999)
                    resp_sat_ticks++;
                if ((double)fo.dshot[i] > resp_dshot_max)
                    resp_dshot_max = (double)fo.dshot[i];
            }
            resp_motor_spread += tmax - tmin;
            resp_left--;
        }
    }

    const double nd = n_steady > 0 ? (double)n_steady : 1.0;
    const double mn = sum_axis / nd;
    m->respawn_count = respawns;
    m->want = want_rate(c);
    m->mean = (float)mn;
    {
        double var = sum2_axis / nd - mn * mn;
        m->rms = (float)sqrt(var > 0.0 ? var : 0.0);
    }
    m->sign_ok = (m->mean * m->want > 0.0f) ? 1 : 0;
    m->post_max = (float)post_max;
    m->cross_max = (float)cross_max;
    m->overflow_hits = overflow_hits;
    m->armed_ticks = armed_ticks;
    m->hover_us = (float)frozen_thr;
    m->hover_y_m = hover_y;
    m->hover_vy_mps = hover_vy;
    m->motor_n = motor_n;
    if (motor_n > 0) {
        m->motor_mean = (float)(motor_sum / (4.0 * (double)motor_n));
        m->motor_min = (float)motor_min;
        m->motor_max = (float)motor_max;
        m->motor_spread = (float)(motor_spread / (double)motor_n);
        m->dshot_max = (float)dshot_max;
        for (int i = 0; i < 4; i++)
            m->motor[i] = (float)(motor_sum_i[i] / (double)motor_n);
        if (vbat_min < 1e8)
            m->vbat_min = (float)vbat_min;
        m->ibat_max = (float)ibat_max;
    }
    m->vbat_end = st.vbat_v;
    m->ibat_end = st.ibat_a;
    m->motor_sat_ticks = motor_sat_ticks;
    m->motor_idle_ticks = motor_idle_ticks;
    m->resp_disarmed_ticks = resp_disarmed_ticks;
    m->resp_rearm_ticks = resp_rearm_ticks;
    m->resp_motor_zero_max = (float)resp_motor_zero_max;
    m->resp_ticks = resp_ticks;
    if (resp_ticks > 0) {
        m->resp_vbat_min = (float)resp_vbat_min;
        m->resp_vbat_cell_min = (float)(resp_vbat_min / cells);
        m->resp_ibat_max = (float)resp_ibat_max;
        m->resp_motor_mean = (float)(resp_motor_sum / (4.0 * (double)resp_ticks));
        m->resp_motor_spread = (float)(resp_motor_spread / (double)resp_ticks);
        m->resp_motor_max = (float)resp_motor_max;
        m->resp_dshot_max = (float)resp_dshot_max;
        m->resp_sat_ticks = resp_sat_ticks;
        m->resp_overflow_hits = resp_overflow_hits;
    }
    m->finite = mt_is_finite(m->mean) && mt_is_finite(m->rms) && mt_is_finite(m->want) &&
                mt_is_finite(m->post_max) && mt_is_finite(m->cross_max) &&
                mt_is_finite(m->hover_y_m) && mt_is_finite(m->resp_vbat_min) &&
                mt_is_finite(m->resp_ibat_max) && armed_ticks > 0;
    CHECK(m->respawn_count == RS_NCYC, "respawn5: five fc_on_respawn cycles");
    CHECK(m->resp_ticks == RS_NCYC * RS_TRANS, "respawn5: transition window sampled");
    CHECK(m->resp_disarmed_ticks >= RS_REARM_LOW,
          "respawn5 T-212: disarmed after respawn until AUX low->high");
    CHECK(m->resp_rearm_ticks > 0, "respawn5 T-212: explicit re-arm after respawn");
    CHECK(m->resp_motor_zero_max == 0.0f,
          "respawn5 T-212: motors/DShot zero while disarmed");
    CHECK(m->finite, "respawn5: finite metrics and armed");
    fc_destroy(fc);
    cp_destroy(w);
}

static void sim_throttle(const fp_case *c, fp_metric *m) {
    fc_config cfg;
    set_cfg(NULL, &cfg);
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 1.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                   FC_SENSOR_VALID_IBAT;
    const int phases[4] = {5200, 4000, 2000, 64};
    const uint16_t thr_ph[4] = {1000u, 1000u, c->us, c->us};
    const uint16_t aux_ph[4] = {1000u, 2000u, 2000u, 2000u};
    double acc = 0.0;
    int armed_ok = 1;
    for (int ph = 0; ph < 4; ph++) {
        for (int i = 0; i < phases[ph]; i++) {
            fc_rc_input rc = make_rc(thr_ph[ph], 1500u, 1500u, 1500u, aux_ph[ph]);
            fc_set_rc(fc, &rc);
            s.tick = t++;
            fc_step(fc, &s, &out);
            if (ph == 3) {
                acc += out.motor_cmd[0] + out.motor_cmd[1] + out.motor_cmd[2] + out.motor_cmd[3];
                if (out.flight_mode != (uint8_t)FC_FLIGHT_MODE_ARMED)
                    armed_ok = 0;
            }
        }
    }
    m->value = (float)(acc / (4.0 * 64.0));
    m->mean = m->value;
    m->want = 0.0f;
    m->sign_ok = 1;
    m->finite = mt_is_finite(m->value) && armed_ok;
    CHECK(m->finite, "throttle motor_cmd finite and armed");
    fc_destroy(fc);
}

/* T-193: низкий газ + полный стик (airmode-off scaling) на обоих бэкендах.
 * Стенд без физики: ARM при низком газе (AUX1 high), затем газ c->us
 * (1000/1050 мкс — ниже/на mincheck) и полный стик по оси; измеряются
 * motor_cmd[4]/spread/dshot/armed. Одинаковые входы CR<->BF. */
static void sim_lowthr(const fp_case *c, fp_metric *m) {
    const int preset = case_preset_id(c);
    fc_config cfg;
    if (preset > 0) {
        cp_desc d;
        if (!init_world_ex(&d, 0, preset)) {
            m->fails += 1.0f;
            return;
        }
        set_cfg(&d, &cfg);
    } else {
        set_cfg(NULL, &cfg);
    }
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = (preset == 3) ? 15.0f : 24.0f;
    s.ibat_a = 1.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                   FC_SENSOR_VALID_IBAT;
    const uint16_t thr_low = (c->us >= 1000u) ? c->us : 1000u;
    const uint16_t stick = stick_us_f((float)c->sign * c->mag);
    double msum[4] = {0.0, 0.0, 0.0, 0.0};
    double dmax = 0.0, spread_acc = 0.0;
    int armed_ok = 0;
    const int n_sample = 64;
    /* 5200 boot (AUX low), 4000 ARM (AUX high, throttle low), 8000 маневр. */
    for (int ph = 0; ph < 3; ph++) {
        const int len = (ph == 0) ? 5200 : ((ph == 1) ? 4000 : 8000);
        uint16_t aux = (ph == 0) ? 1000u : 2000u;
        uint16_t thr = thr_low;
        uint16_t r = 1500u, p = 1500u, yv = 1500u;
        if (ph == 2) {
            if (c->axis == 0)
                r = stick;
            else if (c->axis == 1)
                p = stick;
            else
                yv = stick;
        }
        fc_rc_input rc = make_rc(thr, r, p, yv, aux);
        fc_set_rc(fc, &rc);
        for (int i = 0; i < len; i++) {
            s.tick = t++;
            fc_step(fc, &s, &out);
            if (ph == 2 && i >= len - n_sample) {
                double tmin = 1e9, tmax = -1e9;
                for (int k = 0; k < 4; k++) {
                    double cm = (double)out.motor_cmd[k];
                    msum[k] += cm;
                    if (cm < tmin)
                        tmin = cm;
                    if (cm > tmax)
                        tmax = cm;
                    if ((double)out.dshot[k] > dmax)
                        dmax = (double)out.dshot[k];
                }
                spread_acc += tmax - tmin;
                if (out.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED)
                    armed_ok++;
                if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
                    m->overflow_hits++;
            }
        }
    }
    double mn = 1e9, mx = -1e9, mean = 0.0;
    for (int k = 0; k < 4; k++) {
        double v = msum[k] / (double)n_sample;
        m->motor[k] = (float)v;
        mean += v;
        if (v < mn)
            mn = v;
        if (v > mx)
            mx = v;
    }
    m->motor_mean = (float)(mean / 4.0);
    m->motor_min = (float)mn;
    m->motor_max = (float)mx;
    m->motor_spread = (float)(spread_acc / (double)n_sample);
    m->value = m->motor_spread;
    m->mean = m->motor_spread;
    m->dshot_max = (float)dmax;
    m->armed_ticks = armed_ok;
    m->motor_n = n_sample;
    m->want = 0.0f;
    m->want2 = 0.0f;
    m->sign_ok = (m->motor_spread > 0.001f) ? 1 : 0;
    m->finite = mt_is_finite(m->motor_spread) && mt_is_finite(m->motor_mean) &&
                mt_is_finite(m->motor_min) && mt_is_finite(m->motor_max);
    CHECK(m->finite, "low-throttle motor metrics finite");
    CHECK(armed_ok == n_sample, "low-throttle armed");
    CHECK(m->motor_spread > 0.001f, "low-throttle full stick produces mix");
    CHECK(m->motor_min >= 0.0f && m->motor_max <= 1.0001f, "low-throttle motor_cmd in [0,1]");
    fc_destroy(fc);
}

/* T-193: GYRO_OVERFLOW/статус 0x95 — одинаковый вход гироскопа >0.98*FSR
 * (1980 dps) -> обоих latch ~50 мс; при overflow PID обнулён (моторы равны
 * throttle map), затем флаг снимается. Метрики: overflow_hits (тики с битом 7),
 * overflow_clear_ms (от конца спайка до снятия), overflow_spread/normal_spread. */
static void sim_overflow(const fp_case *c, fp_metric *m) {
    const int preset = case_preset_id(c);
    const float deg_to_rad = 0.017453292519943295f;
    const float over = 1980.0f * deg_to_rad;
    fc_config cfg;
    if (preset > 0) {
        cp_desc d;
        if (!init_world_ex(&d, 0, preset)) {
            m->fails += 1.0f;
            return;
        }
        set_cfg(&d, &cfg);
    } else {
        set_cfg(NULL, &cfg);
    }
    cfg.imu.gyro_fsr_dps = 2000.0f;
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 1.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                   FC_SENSOR_VALID_IBAT;
    /* ARM: 5000 boot + 700 AUX high (как test_rc_center_throttle). */
    fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
    fc_set_rc(fc, &rc);
    for (int i = 0; i < 5000; i++) {
        s.tick = t++;
        fc_step(fc, &s, &out);
    }
    /* ARM при низком газе (BF требует throttle < mincheck на взводе). */
    rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    for (int i = 0; i < 700; i++) {
        s.tick = t++;
        fc_step(fc, &s, &out);
    }
    rc = make_rc(1253u, 1500u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    int normal_hits = 0, spike_hits = 0, tail_hits = 0, cleared_at = -1;
    int spike_ticks = 120;   /* 15 мс */
    int tail_ticks = 640;    /* 80 мс */
    /* Нормальный полёт (100 dps): флага быть не должно. */
    for (int i = 0; i < 800; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = 100.0f * deg_to_rad;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
            normal_hits++;
        if ((out.status_flags & FC_STATUS_GYRO_OVERFLOW) && out.flight_mode == 1)
            m->armed_ticks++;
    }
    /* Насыщение FSR + полный roll стик: PID обнулён -> моторы равны throttle map. */
    rc = make_rc(1253u, 2000u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    double spike_spread_max = 0.0;
    for (int i = 0; i < spike_ticks; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = over;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW) {
            spike_hits++;
            /* BF квантует motor_cmd по int16 PWM (<=1 мкс ~1e-3). */
            float mx = out.motor_cmd[0];
            float mn = out.motor_cmd[0];
            for (int k = 1; k < 4; k++) {
                if (out.motor_cmd[k] > mx) mx = out.motor_cmd[k];
                if (out.motor_cmd[k] < mn) mn = out.motor_cmd[k];
            }
            double sp = (double)(mx - mn);
            if (sp > spike_spread_max)
                spike_spread_max = sp;
        }
    }
    /* Возврат в норму: latch держится ~50 мс, затем снимается. */
    double normal_spread = 0.0;
    int normal_n = 0;
    for (int i = 0; i < tail_ticks; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = 0.0f;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW) {
            tail_hits++;
        } else if (cleared_at < 0) {
            cleared_at = i;
        } else {
            /* после снятия флага PID снова следит за стиком (спред > 0) */
            float mx = out.motor_cmd[0];
            float mn = out.motor_cmd[0];
            for (int k = 1; k < 4; k++) {
                if (out.motor_cmd[k] > mx) mx = out.motor_cmd[k];
                if (out.motor_cmd[k] < mn) mn = out.motor_cmd[k];
            }
            normal_spread += (double)(mx - mn);
            normal_n++;
        }
    }
    if (cleared_at < 0)
        cleared_at = tail_ticks;
    m->overflow_hits = spike_hits + tail_hits;
    m->overflow_clear_ms = (float)((double)cleared_at * (double)FP_TICK_S * 1000.0);
    m->overflow_spread = (float)spike_spread_max;
    m->normal_spread = (float)(normal_n > 0 ? normal_spread / (double)normal_n : 0.0);
    m->value = m->overflow_clear_ms;
    m->mean = m->overflow_clear_ms;
    m->sign_ok = (normal_hits == 0 && spike_hits > 0 && cleared_at < tail_ticks) ? 1 : 0;
    m->finite = mt_is_finite(m->overflow_clear_ms) && mt_is_finite(m->overflow_spread);
    printf("T-193 %s overflow: normal_hits=%d spike_hits=%d tail_hits=%d clear=%.1fms "
           "spread_overflow=%.5f spread_normal=%.5f\n",
           c->id, normal_hits, spike_hits, tail_hits, (double)m->overflow_clear_ms,
           (double)m->overflow_spread, (double)m->normal_spread);
    CHECK(m->finite, "overflow metrics finite");
    CHECK(normal_hits == 0, "overflow: no false flag in normal flight");
    CHECK(spike_hits > 0, "overflow: bit7 set on FSR saturation");
    CHECK(cleared_at < tail_ticks, "overflow: latch clears after ~50ms");
    CHECK(m->overflow_clear_ms >= 40.0f && m->overflow_clear_ms <= 60.0f,
          "overflow: clear time ~50ms (BF/CR latch)");
    CHECK(m->overflow_spread <= 0.003f, "overflow: PID zeroed -> motors equal throttle map");
    CHECK(m->normal_spread > 0.001f, "overflow: PID active after clear");
    fc_destroy(fc);
}

/* T-204: границы крэша/респавна. Короткие сырые пики на клампе
 * max_rate_rad_s=40 рад/с (2291.8 dps > 0.98*FSR=1960 dps), в т.ч. сразу
 * после fc_on_respawn, не должны поднимать GYRO_OVERFLOW/0x95 (в 1-кГц логе
 * они выглядят как low_peak). Реальный устойчивый спайк 1980 dps/15 мс
 * по-прежнему ловится тем же latch ~50 мс; PID Zeroed/active. */
static void sim_overflow_boundary(const fp_case *c, fp_metric *m) {
    const float deg_to_rad = 0.017453292519943295f;
    const float over = 1980.0f * deg_to_rad;
    const float crash_peak = 40.0f; /* rad/s = 2291.83 dps (кламп физики) */
    const float post_spike = 338.4f * deg_to_rad;
    fc_config cfg;
    set_cfg(NULL, &cfg);
    cfg.imu.gyro_fsr_dps = 2000.0f;
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();
    uint64_t t = 0u;
    fc_outputs out;
    memset(&out, 0, sizeof(out));
    fc_sensors s;
    memset(&s, 0, sizeof(s));
    s.accel_m_s2.z = 9.80665f;
    s.vbat_v = 22.2f;
    s.ibat_a = 1.0f;
    s.valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL | FC_SENSOR_VALID_VBAT |
                   FC_SENSOR_VALID_IBAT;
    fc_rc_input rc = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
    fc_set_rc(fc, &rc);
    for (int i = 0; i < 5000; i++) {
        s.tick = t++;
        fc_step(fc, &s, &out);
    }
    rc = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    for (int i = 0; i < 700; i++) {
        s.tick = t++;
        fc_step(fc, &s, &out);
    }
    rc = make_rc(1253u, 1500u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    int false_hits = 0;
    /* Нормальный полёт 100 dps: флага быть не должно. */
    for (int i = 0; i < 400; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = 100.0f * deg_to_rad;
        s.gyro_rad_s.y = 0.0f;
        s.gyro_rad_s.z = 0.0f;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
            false_hits++;
    }
    static const int short_ticks[3] = {1, 2, 9};
    for (int k = 0; k < 3; k++) {
        if (k == 1) {
            /* T-212: respawn -> force disarm; явный AUX low->high re-arm
             * (с низким газом для BF mincheck), затем продолжаем полёт. */
            (void)fc_on_respawn(fc);
            fc_rc_input rl = make_rc(1000u, 1500u, 1500u, 1500u, 1000u);
            fc_set_rc(fc, &rl);
            for (int i = 0; i < 300; i++) {
                s.tick = t++;
                s.gyro_rad_s.x = 0.0f;
                s.gyro_rad_s.y = 0.0f;
                s.gyro_rad_s.z = 0.0f;
                fc_step(fc, &s, &out);
                if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
                    false_hits++;
            }
            fc_rc_input rh = make_rc(1000u, 1500u, 1500u, 1500u, 2000u);
            fc_set_rc(fc, &rh);
            for (int i = 0; i < 100; i++) {
                s.tick = t++;
                s.gyro_rad_s.x = 0.0f;
                s.gyro_rad_s.y = 0.0f;
                s.gyro_rad_s.z = 0.0f;
                fc_step(fc, &s, &out);
                if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
                    false_hits++;
            }
            fc_rc_input rt = make_rc(1253u, 1500u, 1500u, 1500u, 2000u);
            fc_set_rc(fc, &rt);
        }
        s.gyro_rad_s.x = 0.0f;
        s.gyro_rad_s.y = 0.0f;
        s.gyro_rad_s.z = 0.0f;
        for (int i = 0; i < short_ticks[k]; i++) {
            s.tick = t++;
            s.gyro_rad_s.x = crash_peak;
            s.gyro_rad_s.y = crash_peak;
            fc_step(fc, &s, &out);
            if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
                false_hits++;
        }
        for (int i = 0; i < 160; i++) {
            s.tick = t++;
            s.gyro_rad_s.x = post_spike;
            s.gyro_rad_s.y = 0.0f;
            s.gyro_rad_s.z = 0.0f;
            fc_step(fc, &s, &out);
            if (out.status_flags & FC_STATUS_GYRO_OVERFLOW)
                false_hits++;
        }
    }
    /* Реальное устойчивое переполнение FSR (15 мс, 1980 dps). */
    rc = make_rc(1253u, 2000u, 1500u, 1500u, 2000u);
    fc_set_rc(fc, &rc);
    int spike_hits = 0, tail_hits = 0, cleared_at = -1;
    const int spike_ticks = 120;
    const int tail_ticks = 640;
    double spike_spread_max = 0.0;
    for (int i = 0; i < spike_ticks; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = over;
        s.gyro_rad_s.y = 0.0f;
        s.gyro_rad_s.z = 0.0f;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW) {
            spike_hits++;
            float mx = out.motor_cmd[0];
            float mn = out.motor_cmd[0];
            for (int k = 1; k < 4; k++) {
                if (out.motor_cmd[k] > mx) mx = out.motor_cmd[k];
                if (out.motor_cmd[k] < mn) mn = out.motor_cmd[k];
            }
            double sp = (double)(mx - mn);
            if (sp > spike_spread_max)
                spike_spread_max = sp;
        } else if (spike_hits > 0) {
            /* latch уже был активен, но снялся во время спайка — ошибка */
            false_hits++;
        }
    }
    double normal_spread = 0.0;
    int normal_n = 0;
    for (int i = 0; i < tail_ticks; i++) {
        s.tick = t++;
        s.gyro_rad_s.x = 0.0f;
        s.gyro_rad_s.y = 0.0f;
        s.gyro_rad_s.z = 0.0f;
        fc_step(fc, &s, &out);
        if (out.status_flags & FC_STATUS_GYRO_OVERFLOW) {
            tail_hits++;
        } else if (cleared_at < 0) {
            cleared_at = i;
        } else {
            float mx = out.motor_cmd[0];
            float mn = out.motor_cmd[0];
            for (int k = 1; k < 4; k++) {
                if (out.motor_cmd[k] > mx) mx = out.motor_cmd[k];
                if (out.motor_cmd[k] < mn) mn = out.motor_cmd[k];
            }
            normal_spread += (double)(mx - mn);
            normal_n++;
        }
    }
    if (cleared_at < 0)
        cleared_at = tail_ticks;
    m->overflow_false_hits = false_hits;
    m->overflow_hits = spike_hits + tail_hits;
    m->overflow_clear_ms = (float)((double)cleared_at * (double)FP_TICK_S * 1000.0);
    m->overflow_spread = (float)spike_spread_max;
    m->normal_spread = (float)(normal_n > 0 ? normal_spread / (double)normal_n : 0.0);
    m->value = m->overflow_clear_ms;
    m->mean = m->overflow_clear_ms;
    m->sign_ok = (false_hits == 0 && spike_hits > 0 && cleared_at < tail_ticks) ? 1 : 0;
    m->finite = mt_is_finite(m->overflow_clear_ms) && mt_is_finite(m->overflow_spread);
    printf("T-204 %s overflow boundary: false_hits=%d spike_hits=%d tail_hits=%d "
           "clear=%.1fms spread_overflow=%.5f spread_normal=%.5f\n",
           c->id, false_hits, spike_hits, tail_hits, (double)m->overflow_clear_ms,
           (double)m->overflow_spread, (double)m->normal_spread);
    CHECK(m->finite, "T-204 overflow boundary metrics finite");
    CHECK(false_hits == 0, "T-204 no false overflow on crash/respawn boundary");
    CHECK(spike_hits > 0, "T-204 real FSR saturation still sets bit7");
    CHECK(cleared_at < tail_ticks, "T-204 latch clears after ~50ms");
    CHECK(m->overflow_clear_ms >= 40.0f && m->overflow_clear_ms <= 60.0f,
          "T-204 clear time ~50ms (BF/CR latch)");
    CHECK(m->overflow_spread <= 0.003f, "T-204 PID zeroed -> motors equal throttle map");
    CHECK(m->normal_spread > 0.001f, "T-204 PID active after clear");
    fc_destroy(fc);
}

static void sim_ground(const fp_case *c, fp_metric *m) {
    cp_desc d;
    init_world(&d, 1);
    char err[256] = {0};
    if (cp_validate(&d, err, sizeof(err)) != MT_OK) {
        printf("FAIL: %s cp_validate: %s\n", c->id, err);
        m->fails += 1.0f;
        return;
    }
    cp_world *w = cp_create(&d, NULL);
    if (!w) {
        printf("FAIL: %s cp_create\n", c->id);
        m->fails += 1.0f;
        return;
    }
    cp_reset(w, &d, 1u);
    fc_config cfg;
    set_cfg(&d, &cfg);
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: %s fc_create\n", c->id);
        cp_destroy(w);
        m->fails += 1.0f;
        return;
    }
    check_airmode_config();
    cp_state st;
    cp_get_state(w, &st);
    fc_outputs fo;
    memset(&fo, 0, sizeof(fo));
    int have_out = 0;

    const int is_takeoff = (c->off == 1);
    const int t_arm = 5200;
    const int t_idle_end = t_arm + 16000; /* 2 с idle после ARM */
    const int t_total = is_takeoff ? (t_idle_end + 40000) : (t_arm + 80000);
    float roll_max = 0.0f, pitch_max = 0.0f, tilt_max = 0.0f;
    double rate_max = 0.0;
    mt_vec3 p_arm = {0, 0, 0}, p_to = {0, 0, 0}, p_1s = {0, 0, 0}, p_end = {0, 0, 0};
    int armed = 0;

    for (int t = 0; t < t_total; t++) {
        uint16_t thr = 1000u, aux = 1000u;
        if (t >= t_arm)
            aux = 2000u;
        if (is_takeoff && t >= t_idle_end)
            thr = FP_TAKEOFF_US;
        fc_rc_input rc = make_rc(thr, 1500u, 1500u, 1500u, aux);
        fc_set_rc(fc, &rc);
        cp_esc_input in;
        memset(&in, 0, sizeof(in));
        if (have_out) {
            for (int i = 0; i < 4; i++)
                in.dshot[i] = fo.dshot[i];
            in.dshot_valid = 0x0Fu;
        }
        cp_step(w, &in, &st);
        fc_sensors fs;
        mt_sim_fc_fill_sensors(&st, (uint64_t)t, &fs);
        fc_step(fc, &fs, &fo);
        have_out = 1;
        if (t == t_arm - 1)
            p_arm = st.pose.pos;
        if (is_takeoff) {
            if (t == t_idle_end - 1)
                p_to = st.pose.pos;
            if (t == t_idle_end + 8000)
                p_1s = st.pose.pos;
            if (t == t_total - 1)
                p_end = st.pose.pos;
            if (t >= t_idle_end) {
                float roll = 0.0f, pitch = 0.0f;
                body_tilt_rp(st.pose.rot, &roll, &pitch);
                if (fabsf(roll) > roll_max)
                    roll_max = fabsf(roll);
                if (fabsf(pitch) > pitch_max)
                    pitch_max = fabsf(pitch);
                if (fabsf(roll) > tilt_max)
                    tilt_max = fabsf(roll);
                if (fabsf(pitch) > tilt_max)
                    tilt_max = fabsf(pitch);
                float gx = st.gyro_body.x, gy = st.gyro_body.y, gz = st.gyro_body.z;
                double gm = sqrt((double)gx * gx + (double)gy * gy + (double)gz * gz);
                if (gm > rate_max)
                    rate_max = gm;
                if (fo.flight_mode == (uint8_t)FC_FLIGHT_MODE_ARMED)
                    armed = 1;
            }
        } else {
            if (t >= t_arm) {
                float roll = 0.0f, pitch = 0.0f;
                body_tilt_rp(st.pose.rot, &roll, &pitch);
                if (fabsf(roll) > roll_max)
                    roll_max = fabsf(roll);
                if (fabsf(pitch) > pitch_max)
                    pitch_max = fabsf(pitch);
                if (fabsf(roll) > tilt_max)
                    tilt_max = fabsf(roll);
                if (fabsf(pitch) > tilt_max)
                    tilt_max = fabsf(pitch);
            }
            if (t == t_total - 1)
                p_end = st.pose.pos;
        }
    }

    m->roll_deg = roll_max;
    m->pitch_deg = pitch_max;
    m->value = tilt_max;
    m->angle_deg = tilt_max;
    if (is_takeoff) {
        m->pos_dh_m = sqrtf((p_1s.x - p_to.x) * (p_1s.x - p_to.x) +
                            (p_1s.z - p_to.z) * (p_1s.z - p_to.z));
        m->pos_dv_m = p_1s.y - p_to.y;
        m->pos5_dh_m = sqrtf((p_end.x - p_to.x) * (p_end.x - p_to.x) +
                             (p_end.z - p_to.z) * (p_end.z - p_to.z));
        m->pos5_dv_m = p_end.y - p_to.y;
        m->post_max = (float)rate_max;
        m->finite = mt_is_finite(m->value) && mt_is_finite(m->pos_dh_m) &&
                    mt_is_finite(m->pos_dv_m) && armed;
        CHECK(m->finite, "ground takeoff finite and armed");
        CHECK(tilt_max <= 5.0f, "ground takeoff no tip-over (tilt <= 5 deg)");
    } else {
        m->pos_dh_m = sqrtf((p_end.x - p_arm.x) * (p_end.x - p_arm.x) +
                            (p_end.z - p_arm.z) * (p_end.z - p_arm.z));
        m->pos_dv_m = p_end.y - p_arm.y;
        m->finite = mt_is_finite(roll_max) && mt_is_finite(pitch_max) &&
                    mt_is_finite(m->pos_dh_m);
        CHECK(m->finite, "ground rest finite");
        CHECK(roll_max <= 0.05f && pitch_max <= 0.05f,
              "ground rest |roll|,|pitch| <= 0.05 deg (10 s)");
    }
    m->pos_delta_m = m->pos_dh_m;
    m->want = 0.0f;
    m->sign_ok = 1;
    fc_destroy(fc);
    cp_destroy(w);
}

static double jf(float v) {
    return mt_is_finite(v) ? (double)v : 0.0;
}

static void json_case(FILE *out, const fp_metric *m, int last) {
    fprintf(out,
            "    {\"id\":\"%s\",\"kind\":%d,\"axis\":%d,\"sat\":%d,\"fast\":%d,\"off\":%d,"
            "\"class_id\":%d,\"preset_id\":%d,\"finite\":%d,\"sign_ok\":%d,"
            "\"want\":%.6f,\"want2\":%.6f,\"mean\":%.6f,\"mean2\":%.6f,"
            "\"rms\":%.6f,\"peak\":%.6f,\"overshoot_pct\":%.3f,\"rise_ms\":%.3f,"
            "\"lag_ms\":%.3f,\"post_max\":%.6f,\"settle_ms\":%.2f,\"cross_max\":%.6f,\"angle_deg\":%.4f,"
            "\"pos_delta_m\":%.4f,\"pos_dh_m\":%.4f,\"pos_dv_m\":%.4f,"
            "\"pos5_dh_m\":%.4f,\"pos5_dv_m\":%.4f,\"roll_deg\":%.5f,\"pitch_deg\":%.5f,"
            "\"value\":%.6f,\"hover_us\":%.1f,\"hover_y_m\":%.4f,\"hover_vy_mps\":%.4f,"
            "\"overflow_hits\":%d,\"overflow_false_hits\":%d,"
            "\"overflow_clear_ms\":%.3f,\"overflow_spread\":%.6f,"
            "\"normal_spread\":%.6f,\"armed_ticks\":%d,\"motor_n\":%d,"
            "\"motor_mean\":%.6f,\"motor_min\":%.6f,\"motor_max\":%.6f,\"motor_spread\":%.6f,"
            "\"motor0\":%.6f,\"motor1\":%.6f,\"motor2\":%.6f,\"motor3\":%.6f,"
            "\"dshot_max\":%.1f,\"motor_sat_ticks\":%d,\"motor_idle_ticks\":%d,"
            "\"vbat_min\":%.4f,\"vbat_end\":%.4f,\"ibat_max\":%.4f,\"ibat_end\":%.4f,"
            "\"respawn_count\":%d,"
            "\"resp_ticks\":%d,\"resp_vbat_min\":%.4f,\"resp_vbat_cell_min\":%.4f,"
            "\"resp_ibat_max\":%.4f,\"resp_motor_mean\":%.6f,\"resp_motor_spread\":%.6f,"
            "\"resp_motor_max\":%.6f,\"resp_dshot_max\":%.1f,\"resp_sat_ticks\":%d,"
            "\"resp_overflow_hits\":%d,\"resp_disarmed_ticks\":%d,\"resp_rearm_ticks\":%d,"
            "\"resp_motor_zero_max\":%.6f}%s\n",
            m->id, m->kind, m->axis, m->sat, m->fast, m->off, m->class_id, m->preset_id,
            m->finite, m->sign_ok, jf(m->want), jf(m->want2), jf(m->mean), jf(m->mean2),
            jf(m->rms), jf(m->peak), jf(m->overshoot_pct), jf(m->rise_ms), jf(m->lag_ms),
            jf(m->post_max), jf(m->settle_ms), jf(m->cross_max), jf(m->angle_deg),
            jf(m->pos_delta_m), jf(m->pos_dh_m), jf(m->pos_dv_m), jf(m->pos5_dh_m),
            jf(m->pos5_dv_m), jf(m->roll_deg), jf(m->pitch_deg), jf(m->value), jf(m->hover_us),
            jf(m->hover_y_m), jf(m->hover_vy_mps), m->overflow_hits, m->overflow_false_hits,
            jf(m->overflow_clear_ms), jf(m->overflow_spread), jf(m->normal_spread),
            m->armed_ticks, m->motor_n, jf(m->motor_mean), jf(m->motor_min), jf(m->motor_max),
            jf(m->motor_spread), jf(m->motor[0]), jf(m->motor[1]), jf(m->motor[2]),
            jf(m->motor[3]), jf(m->dshot_max), m->motor_sat_ticks, m->motor_idle_ticks,
            jf(m->vbat_min), jf(m->vbat_end), jf(m->ibat_max), jf(m->ibat_end),
            m->respawn_count, m->resp_ticks, jf(m->resp_vbat_min), jf(m->resp_vbat_cell_min),
            jf(m->resp_ibat_max), jf(m->resp_motor_mean), jf(m->resp_motor_spread),
            jf(m->resp_motor_max), jf(m->resp_dshot_max), m->resp_sat_ticks,
            m->resp_overflow_hits, m->resp_disarmed_ticks, m->resp_rearm_ticks,
            jf(m->resp_motor_zero_max), last ? "" : ",");
}

/* T-193: e2e-проверка per-class профиля и tune на Racing-пресетах и при
 * замене класса (7in tuned -> 5in baseline -> 3in tuned): бэкенд применяет
 * профиль T-191 по craft_name из геометрии пресета, legacy tune масштабирует
 * одинаково, а смена класса не оставляет утечек предыдущего профиля.
 * Выполняется одинаково в cleanroom и Betaflight (readback из PG). */
static int read_backend_profile(const char *craft_name, float kp0, float gyro_hz,
                                float dterm_hz, fc_parity_profile *out) {
    fc_config cfg;
    set_cfg(NULL, &cfg);
    if (craft_name)
        snprintf(cfg.board.craft_name, sizeof(cfg.board.craft_name), "%s", craft_name);
    else
        cfg.board.craft_name[0] = '\0';
    cfg.tune.pid_kp[0] = kp0;
    cfg.tune.gyro_lpf_hz = gyro_hz;
    cfg.tune.dterm_lpf_hz = dterm_hz;
    /* legacy tune: kp0=0.16 -> x2 только на axis 0; LPF x0.5 (gyro 100/200,
     * dterm 50/100); остальные оси не масштабируются. */
    char err[256] = {0};
    if (fc_validate_config(&cfg, err, sizeof(err)) != 0) {
        printf("FAIL: T-193 validate_config(%s): %s\n", craft_name ? craft_name : "", err);
        return 0;
    }
    fc_ctx *fc = fc_create(&cfg, NULL);
    if (!fc) {
        printf("FAIL: T-193 fc_create\n");
        return 0;
    }
    int rc;
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    rc = fc_parity_bf_profile_get(out);
#else
    rc = fc_parity_cr_profile_get(fc, out);
#endif
    fc_destroy(fc);
    return rc == 0;
}

static int profile_core_fields_equal(const fc_parity_profile *a, const fc_parity_profile *b) {
    if (a->rates_type != b->rates_type)
        return 0;
    for (int i = 0; i < 3; i++) {
        if (a->rc_rate[i] != b->rc_rate[i] || a->rate[i] != b->rate[i] ||
            a->expo[i] != b->expo[i] || a->rate_limit[i] != b->rate_limit[i] ||
            a->pid_p[i] != b->pid_p[i] || a->pid_i[i] != b->pid_i[i] ||
            a->pid_d[i] != b->pid_d[i] || a->pid_ff[i] != b->pid_ff[i] ||
            a->d_min[i] != b->d_min[i])
            return 0;
    }
    return a->tpa_rate_pct == b->tpa_rate_pct;
}

static int profile_core_equal(const fc_parity_profile *a, const fc_parity_profile *b) {
    return profile_core_fields_equal(a, b) &&
           a->gyro_lpf_min_hz == b->gyro_lpf_min_hz &&
           a->gyro_lpf_max_hz == b->gyro_lpf_max_hz &&
           a->dterm_lpf_min_hz == b->dterm_lpf_min_hz &&
           a->dterm_lpf_max_hz == b->dterm_lpf_max_hz;
}

/* T-210: legacy tune x0.5 даёт дробные dterm_min/max (3": 75/145 -> 37.5/72.5).
 * Betaflight PG хранит частоты как uint16 с округлением, CR — float; допускаем
 * расхождение <=0.5 Гц именно для tuned-фильтров (PID/rates сверяются точно). */
static int profile_core_equal_tuned(const fc_parity_profile *a, const fc_parity_profile *b) {
    if (!profile_core_fields_equal(a, b))
        return 0;
    return fabsf(a->gyro_lpf_min_hz - b->gyro_lpf_min_hz) <= 0.5001f &&
           fabsf(a->gyro_lpf_max_hz - b->gyro_lpf_max_hz) <= 0.5001f &&
           fabsf(a->dterm_lpf_min_hz - b->dterm_lpf_min_hz) <= 0.5001f &&
           fabsf(a->dterm_lpf_max_hz - b->dterm_lpf_max_hz) <= 0.5001f;
}

static void test_t193_profile_roundtrip(void) {
    fc_parity_profile p5 = fc_parity_default_for_class(FC_DRONE_CLASS_5IN);
    fc_parity_profile p5r = fc_parity_default_for_class(FC_DRONE_CLASS_5IN_RACING);
    fc_parity_profile p7 = fc_parity_default_for_class(FC_DRONE_CLASS_7IN);
    fc_parity_profile p7r = fc_parity_default_for_class(FC_DRONE_CLASS_7IN_RACING);
    fc_parity_profile p3 = fc_parity_default_for_class(FC_DRONE_CLASS_3IN);
    fc_parity_profile got;
    memset(&got, 0, sizeof(got));
    CHECK(read_backend_profile("FuckPV 7in", 0.0f, 0.0f, 0.0f, &got),
          "T-193 readback 7in profile");
    CHECK(profile_core_equal(&got, &p7), "T-193 backend 7in profile matches class table");

    /* Racing-пресеты: класс из геометрии пропеллера -> канонический craft_name,
     * тот же профиль класса, что и fc_parity_default_for_class(5inR/7inR/3in). */
    for (int preset = 1; preset <= 3; preset++) {
        cp_desc d;
        if (!init_world_ex(&d, 0, preset))
            continue;
        fc_config cfg;
        set_cfg(&d, &cfg);
        const int expect_cls = (preset == 1)   ? FC_DRONE_CLASS_5IN_RACING
                               : (preset == 2) ? FC_DRONE_CLASS_7IN_RACING
                               : (preset == 3) ? FC_DRONE_CLASS_3IN
                                               : FC_DRONE_CLASS_5IN;
        const fc_parity_profile *expect_p = (preset == 1)   ? &p5r
                                            : (preset == 2) ? &p7r
                                            : (preset == 3) ? &p3
                                                            : &p5;
        CHECK(fc_parity_class_from_craft_name(cfg.board.craft_name) == expect_cls,
              "T-193 racing preset selects canonical class craft_name");
        fc_ctx *fc = fc_create(&cfg, NULL);
        CHECK(fc != NULL, "T-193 racing preset fc_create");
        if (fc) {
            int rc;
#if defined(MT_FC_BACKEND_BETAFLIGHT)
            rc = fc_parity_bf_profile_get(&got);
#else
            rc = fc_parity_cr_profile_get(fc, &got);
#endif
            CHECK(rc == 0 && profile_core_equal(&got, expect_p),
                  "T-193 racing preset applies common class profile");
            fc_destroy(fc);
        }
    }

    /* Замена класса и tune: 7in tuned (x2 PID, x0.5 фильтры) -> 5in baseline
     * без утечек -> 3in tuned; проверяется одинаково в CR и BF. */
    fc_parity_profile want7 = p7;
    want7.pid_p[0] *= 2.0f;
    want7.gyro_lpf_min_hz *= 0.5f;
    want7.gyro_lpf_max_hz *= 0.5f;
    want7.dterm_lpf_min_hz *= 0.5f;
    want7.dterm_lpf_max_hz *= 0.5f;
    CHECK(read_backend_profile("FuckPV 7in", 0.16f, 100.0f, 50.0f, &got),
          "T-193 readback 7in tuned");
    CHECK(profile_core_equal_tuned(&got, &want7),
          "T-193 7in legacy tune x2 PID / x0.5 LPF applied identically");
    CHECK(read_backend_profile("FuckPV 5in", 0.0f, 0.0f, 0.0f, &got),
          "T-193 readback 5in after 7in");
    CHECK(profile_core_equal(&got, &p5), "T-193 7in->5in replacement has no profile leakage");
    fc_parity_profile want3 = p3;
    want3.pid_p[0] *= 2.0f;
    want3.gyro_lpf_min_hz *= 0.5f;
    want3.gyro_lpf_max_hz *= 0.5f;
    want3.dterm_lpf_min_hz *= 0.5f;
    want3.dterm_lpf_max_hz *= 0.5f;
    CHECK(read_backend_profile("FuckPV 3in", 0.16f, 100.0f, 50.0f, &got),
          "T-193 readback 3in tuned");
    CHECK(profile_core_equal_tuned(&got, &want3),
          "T-193 3in legacy tune applied identically");
    CHECK(read_backend_profile("FuckPV 5in", 0.0f, 0.0f, 0.0f, &got),
          "T-193 readback 5in baseline after 3in");
    CHECK(profile_core_equal(&got, &p5), "T-193 3in->5in replacement restores baseline");
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--json") == 0 && i + 1 < argc) {
            g_json = argv[++i];
        } else if (strcmp(argv[i], "--fast") == 0) {
            g_fast = 1;
        } else if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
            g_filter = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            for (size_t k = 0; k < sizeof(g_cases) / sizeof(g_cases[0]); k++)
                printf("%s %s\n", g_cases[k].id, g_cases[k].fast ? "fast" : "slow");
            return 0;
        } else {
            fprintf(stderr,
                    "usage: test_flight_control_parity [--json PATH] [--fast] "
                    "[--filter SUBSTR] [--list]\n");
            return 2;
        }
    }

    printf("== flight_control_parity (%s, %s) ==\n", BACKEND_NAME, g_fast ? "fast" : "full");
    test_t193_profile_roundtrip();
#if defined(MT_FC_BACKEND_BETAFLIGHT)
    /* T-133/PO: паритетные проверки — при отключённом air mode в BF. */
    fc_parity_bf_set_airmode(0);
    g_airmode_state = fc_parity_bf_airmode_enabled();
#elif defined(MT_FC_BACKEND_CLEANROOM)
    {
        fc_parity_profile p = fc_parity_default();
        CHECK(p.airmode_off_mix_scaling != FC_PARITY_FLAG_OFF,
              "cleanroom profile uses airmode-off mix scaling");
        g_airmode_state = 0;
    }
#else
    g_airmode_state = 0;
#endif
    /* Согласованность констант общего предела yaw (T-132, обновлён T-133). */
    const float dps = FC_PARITY_YAW_LIMIT_RPS * FP_DEG;
    CHECK(fabsf(dps - FC_PARITY_YAW_LIMIT_DPS) <= 0.01f, "yaw limit RPS/DPS consistent");

    FILE *out = NULL;
    if (g_json) {
        out = fopen(g_json, "w");
        if (!out) {
            printf("FAIL: cannot open JSON output %s\n", g_json);
            return 2;
        }
        fprintf(out,
                "{\"backend\":\"%s\",\"airmode\":%d,\"yaw_limit_rps\":%.4f,\"tune_zero\":1,"
                "\"mode\":\"%s\",\"cases\":[\n",
                BACKEND_NAME, g_airmode_state, FC_PARITY_YAW_LIMIT_RPS, g_fast ? "fast" : "full");
    }

    int total = 0;
    for (size_t k = 0; k < sizeof(g_cases) / sizeof(g_cases[0]); k++)
        if (selected(&g_cases[k]))
            total++;
    int emitted = 0;
    for (size_t k = 0; k < sizeof(g_cases) / sizeof(g_cases[0]); k++) {
        const fp_case *c = &g_cases[k];
        if (!selected(c))
            continue;
        int before = g_fails;
        fp_metric m;
        memset(&m, 0, sizeof(m));
        m.id = c->id;
        m.kind = (int)c->kind;
        m.axis = c->axis;
        m.sat = c->sat;
        m.fast = c->fast;
        m.off = c->off;
        m.preset_id = case_preset_id(c);
        m.class_id = case_class_id(c);
        m.settle_ms = -1.0f;
        if (c->kind == K_THROTTLE)
            sim_throttle(c, &m);
        else if (c->kind == K_GROUND)
            sim_ground(c, &m);
        else if (c->kind == K_LOWTHR)
            sim_lowthr(c, &m);
        else if (c->kind == K_OVERFLOW)
            sim_overflow(c, &m);
        else if (c->kind == K_OVERFLOW_BOUNDARY)
            sim_overflow_boundary(c, &m);
        else if (c->kind == K_RESPAWN)
            sim_respawn(c, &m);
        else
            sim_dynamic(c, &m);
        m.checks = (float)g_checks;
        m.fails = (float)g_fails;
        printf("PARITY %-22s kind=%d want=%+.4f mean=%+.4f mean2=%+.4f rms=%.4f ov=%.1f%% "
               "rise=%.2f lag=%.2f post=%.4f settle=%.1f cross=%.4f angle=%.3f dh=%.3f dv=%.3f "
               "roll=%.4f pitch=%.4f val=%.5f thr=%u spread=%.4f mtr=%.4f ovf=%d %s\n",
               c->id, (int)c->kind, jf(m.want), jf(m.mean), jf(m.mean2), jf(m.rms),
               jf(m.overshoot_pct), jf(m.rise_ms), jf(m.lag_ms), jf(m.post_max), jf(m.settle_ms),
               jf(m.cross_max), jf(m.angle_deg), jf(m.pos_dh_m), jf(m.pos_dv_m), jf(m.roll_deg),
               jf(m.pitch_deg), jf(m.value), (unsigned)m.hover_us, jf(m.motor_spread),
               jf(m.motor_mean), m.overflow_hits, g_fails == before ? "OK" : "FAIL");
        if (out)
            json_case(out, &m, emitted == total - 1);
        emitted++;
    }
    if (out) {
        fprintf(out, "],\"checks\":%d,\"fails\":%d}\n", g_checks, g_fails);
        fclose(out);
    }
    printf("== cases=%d checks=%d fails=%d airmode=%d ==\n", emitted, g_checks, g_fails,
           g_airmode_state);
    if (g_fails == 0)
        printf("ALL TESTS PASSED\n");
    return g_fails == 0 ? 0 : 1;
}

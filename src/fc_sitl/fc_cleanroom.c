/* fc_cleanroom.c — clean-room FC для web (план B2-A, ADR-021) за контрактом
 * include/mt_api/fc_sitl.h (ABI v3; T-062/ADR-031: чтение cfg->tune).
 *
 * Модуль детерминирован: только float32 в горячем пути, без libm (кроме
 * mt_* из core_math), без FMA/SIMD/pthread/atomic, без malloc/time/rand/getenv
 * в тике. Вся память выделяется в fc_create и освобождается в fc_destroy.
 *
 * Функциональный объём: Acro/rate PID (P/I/D на измерении + feedforward),
 * базовые фильтры (biquad LPF гироскопа, PT1 LPF D-терма), ARM/DISARM по
 * AUX1 (канал 5), газ с idle-минимумом, микшер quad X, оценка motor_rpm.
 * Канон осей/моторов — ADR-024: FRD (x вперёд, y вправо, z вниз), порядок
 * моторов 0=FR, 1=RL, 2=FL, 3=RR; +roll — правый борт вниз (+x), +pitch —
 * нос вверх (+y), +yaw — по часовой стрелке сверху (+z).
 * MSP/CLI/Blackbox/OSD — безопасные заглушки (см. docs/handoff/fc_sitl.md).
 * T-126: семантика IMU единая с Betaflight — модель шума/смещения работает
 * только при imu_mode=FC_IMU_INTERNAL && gyro_model != FC_GYRO_IDEAL; при
 * IDEAL гироскоп отдаёт чистый вход. Калибровка нуля (~500 мс) запускается
 * на фронте ARM и вычитает оценённое смещение.
 *
 * // thread: sim thread only (владелец — mt_app).
 * // deterministic: yes для заданных (config, seed, поток входов).
 */
#include "mt_api/fc_sitl.h"
#include "mt_api/core_math.h"
#include "bf_host/fc_rc_parity.h"
#include "bf_host/fc_sitl_ext.h"
#include "fonts/fc_osd_font_data.h"
#include "fc_parity.h"
#include "fc_parity_tune.h"
#include "fc_parity_test_hooks.h"
#include "imu_model.h"

#include <string.h>

/* Разрешённые стандартные/math-символы объявлены явно: check_deps запрещает
 * <stdlib.h> в fc_sitl, а mt_xxh64.h — приватный заголовок core_math. */
extern void *malloc(size_t size);
extern void free(void *ptr);
extern uint64_t mt_xxh64(const void *data, size_t len, uint64_t seed);

/* ------------------------------------------------------------------------- */
/* Константы управляющего контура. T-062/ADR-031: поля fc_config.tune        */
/* переопределяют дефолты; нулевое поле tune => значение этих констант.     */
/* ------------------------------------------------------------------------- */

#define FC_AUX_ARM_CH 4u      /* канал 5 (AUX1), 0-based          */
#define FC_AUX_ARM_HIGH 1700u /* порог ARM                        */
#define FC_AUX_ARM_LOW 1300u  /* порог DISARM (гистерезис)        */

#define FC_RATE_MAX_RP 8.0f  /* рад/с, roll/pitch                */
#define FC_RATE_MAX_YAW 5.0f /* рад/с, yaw                       */

#define FC_GYRO_LPF_HZ 200.0f
#define FC_GYRO_LPF_Q 0.70710678f
#define FC_DTERM_LPF_HZ 100.0f

/* PID-гейны: [axis] = roll, pitch, yaw; поля kp, ki, kd, kff. */
#define FC_PID_IT_LIMIT 0.35f

/* T-126: калибровка нуля гироскопа — ~500 мс, как Betaflight
 * (gyroCalibrationDuration=50). T-212: как в BF, калибровка идёт с момента
 * создания FC (включая DISARM) и gyroZero сохраняется через force disarm. */
#define FC_GYRO_CALIB_S 0.5f

typedef struct {
    fc_rc_input rc;

    uint64_t tick_cur;
    uint64_t next_tick;
    uint64_t total_ticks;

    uint32_t loop_period;
    uint32_t loop_count;

    uint8_t armed;
    uint8_t was_armed;
    uint8_t arm_lock; /* после ресинхронизации тика: до AUX low */
    uint8_t flight_mode;
    uint32_t status_flags;
    uint32_t arming_flags;
    /* T-190: latched GYRO_OVERFLOW (0.98*FSR trigger, 0.925*FSR/50ms reset)
     * — синхронно с BF gyroOverflowDetected()/FC_STATUS_GYRO_OVERFLOW. */
    uint8_t gyro_overflow;
    uint64_t gyro_overflow_time_us;

    /* T-130/ADR-040: всё состояние контура BF живёт в приватном модуле.
     * `pid_sum_bf` и `setpoint_bf` нужны только для хеша/интроспекции. */
    fc_parity_ctrl parity;
    float pid_sum_bf[3];
    float setpoint_bf[3];
    uint8_t rx_new_pending;
    uint8_t rx_frame_delay;
    uint32_t parity_last_rx_new_us;

    /* T-212: общая с Betaflight модель IMU (imu_model.c) в сенсорной рамке BF. */
    fc_imu_model imu;
    float gyro_unfilt_dps[3]; /* BF gyroADC: модель+квантование-калибровка, до LPF */
    float gyro_adc_dps[3];    /* BF gyroADCf: после gyro LPF2/LPF1 */
    float dt_loop;

    /* T-126/T-212: калибровка нуля гироскопа (только реалистичный IMU-профиль);
     * calib_bias хранится в counts (как gyroZero BF). */
    uint32_t calib_samples;
    uint32_t calib_total;
    float calib_sum[3];
    float calib_bias[3];
    uint8_t calib_active;
    uint8_t calib_just_done; /* reset PID integrators after calibration */

    float motor_cmd[4];
    uint16_t dshot[4];
    float motor_rpm[4];

    float vbat;
    float ibat;
    uint32_t nan_count;
    uint32_t osd_seq;
    uint32_t bb_bytes_written;
    uint32_t seq_seen;
} fc_state;

struct fc_ctx {
    fc_config cfg;
    fc_parity_profile parity_profile; /* приватный профиль ADR-040 */
    mt_alloc alloc;
    uint8_t has_alloc;
    fc_state st;
    fc_osd_frame osd;
    uint8_t osd_font[FC_OSD_FONT_BYTES];
};

/* ------------------------------------------------------------------------- */
/* Вспомогательные функции                                                    */
/* ------------------------------------------------------------------------- */

static float fc_sanitize(fc_ctx *c, float x) {
    if (!mt_is_finite(x)) {
        if (c)
            c->st.nan_count++;
        return 0.0f;
    }
    return mt_flushf(x);
}

static float fc_clampf(float v, float lo, float hi) {
    if (!(v >= lo))
        return lo;
    return v > hi ? hi : v;
}

/* T-128: центр/газ берутся из общего профиля (`fc_rc_parity.h`), того же,
 * что применяет Betaflight host-HAL. 1500 мкс (и +/-2 мкс deadband) дают
 * нулевой стик; моторный газ — карта mincheck/minthrottle BF. */
static uint16_t fc_cmd_to_dshot(float cmd) {
    if (!(cmd > 0.0f))
        return 0u;
    float scaled = cmd * 2047.0f + 0.5f;
    int v = (int)scaled;
    if (v < 0)
        v = 0;
    if (v > 2047)
        v = 2047;
    return (uint16_t)v;
}

/* ------------------------------------------------------------------------- */
/* OSD (T-086): читаемая телеметрия clean-room FC в кадре 30x16               */
/* ------------------------------------------------------------------------- */

/* Рендерер draw'ит 80% safe area SD: cols 3..26, rows 2..13 (см. rr_core.c
 * osd_rebuild_vbo), поэтому весь контент размещается внутри неё. */
#define FC_OSD_SAFE_COL0 3u
#define FC_OSD_SAFE_COL1 27u

typedef struct {
    char *p;
    int n;
    int cap;
} fc_sb;

static void fc_sb_ch(fc_sb *b, char ch) {
    if (b->n + 1 < b->cap)
        b->p[b->n++] = ch;
}

static void fc_sb_str(fc_sb *b, const char *s) {
    while (*s)
        fc_sb_ch(b, *s++);
}

static void fc_sb_uint(fc_sb *b, uint32_t v, int min_digits) {
    char tmp[12];
    int n = 0;
    if (v == 0u)
        tmp[n++] = '0';
    while (v > 0u && n < (int)sizeof(tmp)) {
        tmp[n++] = (char)('0' + (int)(v % 10u));
        v /= 10u;
    }
    while (n < min_digits && n < (int)sizeof(tmp))
        tmp[n++] = '0';
    while (n > 0)
        fc_sb_ch(b, tmp[--n]);
}

static void fc_sb_int(fc_sb *b, int32_t v) {
    if (v < 0) {
        fc_sb_ch(b, '-');
        fc_sb_uint(b, (uint32_t)(-v), 1);
    } else {
        fc_sb_uint(b, (uint32_t)v, 1);
    }
}

static void fc_sb_fixed1(fc_sb *b, float v) {
    if (!mt_is_finite(v))
        v = 0.0f;
    if (v > 9999.0f)
        v = 9999.0f;
    if (v < -9999.0f)
        v = -9999.0f;
    float scaled = v * 10.0f;
    int32_t t = (int32_t)(scaled + (scaled >= 0.0f ? 0.5f : -0.5f));
    if (t < 0) {
        fc_sb_ch(b, '-');
        t = -t;
    }
    fc_sb_uint(b, (uint32_t)(t / 10), 1);
    fc_sb_ch(b, '.');
    fc_sb_ch(b, (char)('0' + (int)((uint32_t)t % 10u)));
}

static int32_t fc_osd_deg_round(float rad_s) {
    if (!mt_is_finite(rad_s))
        return 0;
    float v = rad_s * MT_RAD_TO_DEG;
    if (v > 999.0f)
        v = 999.0f;
    if (v < -999.0f)
        v = -999.0f;
    return (int32_t)(v + (v >= 0.0f ? 0.5f : -0.5f));
}

static void fc_osd_text(uint8_t nch[][FC_OSD_COLS], uint32_t row, uint32_t col, uint32_t max_col,
                        const char *s) {
    uint32_t c = col;
    if (row >= FC_OSD_ROWS)
        return;
    while (*s != '\0' && c < max_col && c < FC_OSD_COLS) {
        nch[row][c] = (uint8_t)(unsigned char)*s;
        c++;
        s++;
    }
}

/* OSD показывает процент стика газа (1000..2000 мкс -> 0..100%), а не
 * motor_cmd: моторный выход имеет idle 0.070/mincheck, и его шкала не совпадает
 * с пользовательской (как в Betaflight). */
static uint32_t fc_throttle_pct(uint16_t us) {
    const float v = ((float)us - (float)FC_PARITY_RC_MIN_US) /
                    ((float)FC_PARITY_RC_MAX_US - (float)FC_PARITY_RC_MIN_US);
    uint32_t pct = (uint32_t)(fc_clampf(v, 0.0f, 1.0f) * 100.0f + 0.5f);
    return pct > 100u ? 100u : pct;
}

/* T-192: пороги OSD согласованы с Betaflight 4.5.1 (PG batteryConfig:
 * vbatwarningcellvoltage=350, vbatmincellvoltage=330 -> 3.50/3.30 В/яч) и
 * моделью АКБ core_powertrain (v_cutoff_cell=3.00 В/яч, v_min_cell=2.50 В/яч):
 * WARN > CRIT > CUTOFF > MIN. Предупреждение — advisory, отсечка модели —
 * аварийная. */
#define FC_OSD_BAT_WARN_CELL_V 3.50f
#define FC_OSD_BAT_CRIT_CELL_V 3.30f

/* Строки: armed/mode, батарея, газ, время, темпы. Детерминированно, без
 * libm/аллокаций; вызывается с частотой osd.framerate_hz. */
static void fc_osd_render(fc_ctx *c, const fc_sensors *s, const fc_state *st) {
    uint8_t nch[FC_OSD_ROWS][FC_OSD_COLS];
    uint8_t nattr[FC_OSD_ROWS][FC_OSD_COLS];
    char line[FC_OSD_COLS + 1];
    fc_sb b;
    uint32_t max_col = FC_OSD_SAFE_COL1;

    memset(nch, 0x20, sizeof(nch));
    memset(nattr, 0, sizeof(nattr));
    b.p = line;
    b.n = 0;
    b.cap = (int)sizeof(line);

    /* row 2: armed + режим */
    if (st->flight_mode == (uint8_t)FC_FLIGHT_MODE_FAILSAFE)
        fc_osd_text(nch, 2u, FC_OSD_SAFE_COL0, max_col, "FAILSAFE");
    else
        fc_osd_text(nch, 2u, FC_OSD_SAFE_COL0, max_col, st->armed ? "ARMED" : "DISARMED");
    fc_osd_text(nch, 2u, 23u, max_col, "ACRO");

    /* row 3: батарея (напряжение/ток) */
    fc_sb_str(&b, "BAT ");
    if ((s->valid_mask & FC_SENSOR_VALID_VBAT) != 0u)
        fc_sb_fixed1(&b, st->vbat);
    else
        fc_sb_str(&b, "--.-");
    fc_sb_ch(&b, 'V');
    fc_sb_ch(&b, ' ');
    if ((s->valid_mask & FC_SENSOR_VALID_IBAT) != 0u)
        fc_sb_fixed1(&b, st->ibat);
    else
        fc_sb_str(&b, "--.-");
    fc_sb_ch(&b, 'A');
    /* T-192: предупреждение/критика по ячейке (как OSD warnings BF). */
    if ((s->valid_mask & FC_SENSOR_VALID_VBAT) != 0u) {
        uint32_t cells = (c->cfg.board.cell_count > 0u) ? (uint32_t)c->cfg.board.cell_count : 1u;
        float cell_v = st->vbat / (float)cells;
        if (cell_v < FC_OSD_BAT_CRIT_CELL_V)
            fc_sb_str(&b, " CRIT");
        else if (cell_v < FC_OSD_BAT_WARN_CELL_V)
            fc_sb_str(&b, " LOW");
    }
    line[b.n] = '\0';
    fc_osd_text(nch, 3u, FC_OSD_SAFE_COL0, max_col, line);

    /* row 4: газ в процентах (шкала стика, как в Betaflight OSD) */
    b.n = 0;
    {
        const uint32_t pct = fc_throttle_pct(st->rc.rc_us[2]);
        fc_sb_str(&b, "THR ");
        fc_sb_uint(&b, pct, 1);
        fc_sb_ch(&b, '%');
    }
    line[b.n] = '\0';
    fc_osd_text(nch, 4u, FC_OSD_SAFE_COL0, max_col, line);

    /* row 5: время MM:SS (тики 8 кГц) */
    b.n = 0;
    {
        uint32_t secs = (uint32_t)(st->tick_cur / 8000u);
        uint32_t mins = secs / 60u;
        uint32_t ss = secs % 60u;
        if (mins > 99u)
            mins = 99u;
        fc_sb_str(&b, "TIME ");
        fc_sb_uint(&b, mins, 2);
        fc_sb_ch(&b, ':');
        fc_sb_uint(&b, ss, 2);
    }
    line[b.n] = '\0';
    fc_osd_text(nch, 5u, FC_OSD_SAFE_COL0, max_col, line);

    /* row 6: темпы гироскопа, deg/s */
    b.n = 0;
    fc_sb_str(&b, "R:");
    fc_sb_int(&b, fc_osd_deg_round(s->gyro_rad_s.x));
    fc_sb_str(&b, " P:");
    fc_sb_int(&b, fc_osd_deg_round(s->gyro_rad_s.y));
    fc_sb_str(&b, " Y:");
    fc_sb_int(&b, fc_osd_deg_round(s->gyro_rad_s.z));
    line[b.n] = '\0';
    fc_osd_text(nch, 6u, FC_OSD_SAFE_COL0, max_col, line);

    if (memcmp(nch, c->osd.ch, sizeof(nch)) != 0 ||
        memcmp(nattr, c->osd.attr, sizeof(nattr)) != 0) {
        memcpy(c->osd.ch, nch, sizeof(nch));
        memcpy(c->osd.attr, nattr, sizeof(nattr));
        c->osd.seq++;
    }
}

static void fc_disarm_state(fc_ctx *c) {
    fc_state *st = &c->st;
    st->armed = 0;
    st->was_armed = 0;
    fc_parity_ctrl_reset_pid(&st->parity);
    for (int i = 0; i < 3; i++) {
        st->pid_sum_bf[i] = 0.0f;
        st->setpoint_bf[i] = 0.0f;
    }
    for (int i = 0; i < 4; i++) {
        st->motor_cmd[i] = 0.0f;
        st->dshot[i] = 0u;
        st->motor_rpm[i] = 0.0f;
    }
    /* T-212: калибровка (gyroZero) сохраняется через DISARM/force disarm,
     * как в BF (gyro_cal_on_first_arm=0, gyroResetState не трогает gyroZero). */
    st->calib_just_done = 0u;
}

/* T-212: force disarm (crash/respawn/restart/resync) — немедленно снять ARM,
 * обнулить моторы/телеметрию, выставить arm_lock=1 до явного AUX low и
 * сбросить полное переходное состояние контура (PID/FF/RC-smoothing/фильтры/
 * throttle/AG/TPA), latch GYRO_OVERFLOW и калибровку (перекалибровка на новом
 * ARM по T-126). Калибровка IMU-модели (bias/OU/RNG) сохраняется как общий
 * сенсор. */
static void fc_force_disarm_state(fc_ctx *c) {
    fc_state *st = &c->st;
    fc_disarm_state(c);
    st->arm_lock = 1u;
    st->flight_mode = (uint8_t)FC_FLIGHT_MODE_DISARMED;
    st->status_flags &= ~FC_STATUS_ARMED;
    st->arming_flags = 1u;
    st->gyro_overflow = 0u;
    st->gyro_overflow_time_us = 0u;
    st->rx_new_pending = 0u;
    st->rx_frame_delay = 0u;
    for (int i = 0; i < 3; i++)
        st->gyro_adc_dps[i] = 0.0f;
    fc_parity_ctrl_reset_force_disarm(&st->parity);
    for (int i = 0; i < 3; i++) {
        st->pid_sum_bf[i] = 0.0f;
        st->setpoint_bf[i] = 0.0f;
    }
    for (int i = 0; i < 4; i++) {
        st->motor_cmd[i] = 0.0f;
        st->dshot[i] = 0u;
        st->motor_rpm[i] = 0.0f;
    }
}

/* ------------------------------------------------------------------------- */
/* Инициализация состояния из конфига                                         */
/* ------------------------------------------------------------------------- */

/* T-130/ADR-040: legacy-поля cfg.tune (ADR-031) сохраняются как относительные
 * множители к профилю BF 4.5.1. Явные старые дефолты дают множитель 1.0,
 * поэтому "zero tune == explicit legacy defaults" продолжает выполняться.
 * T-191: профиль выбирается по классу 3"/5"/7" из канонического
 * board.craft_name (baseline 5" для любого другого имени); tune применяется
 * тем же общим helper-ом, что и в Betaflight-бэкенде (fc_parity_tune.h). */
static fc_parity_profile fc_build_parity_profile(const fc_config *cfg) {
    int class_id = fc_parity_class_from_craft_name(cfg->board.craft_name);
    fc_parity_profile p = fc_parity_default_for_class(class_id);
    if (cfg->rx.rate_hz >= 50u && cfg->rx.rate_hz <= 1000u)
        p.rx_rate_hz = cfg->rx.rate_hz;
    fc_parity_apply_legacy_tune(&cfg->tune, p.pid_p, p.pid_i, p.pid_d, p.pid_ff,
                                &p.gyro_lpf_min_hz, &p.gyro_lpf_max_hz, &p.dterm_lpf_min_hz,
                                &p.dterm_lpf_max_hz);
    return p;
}

static void fc_start_calibration(fc_ctx *c);

static void fc_init_state(fc_ctx *c) {
    memset(&c->st, 0, sizeof(c->st));
    memset(&c->osd, 0, sizeof(c->osd));
    /* T-018: встроенный оригинальный OSD-шрифт MAX7456 (MIT, R-12). */
    memcpy(c->osd_font, fc_osd_font_builtin, sizeof(c->osd_font));

    uint32_t lr = c->cfg.loop_rate_hz;
    if (lr == 0u)
        lr = 8000u;
    c->st.loop_period = 8000u / lr;
    if (c->st.loop_period == 0u)
        c->st.loop_period = 1u;
    c->st.dt_loop = 1.0f / (float)lr;

    for (int i = 0; i < 16; i++) {
        c->st.rc.rc_us[i] = 1500u;
        c->st.rc.switch_state[i] = 0u;
    }
    c->st.rc.rc_us[2] = 1000u;             /* throttle min */
    c->st.rc.rc_us[FC_AUX_ARM_CH] = 1000u; /* disarmed */
    c->st.rc.channel_count = 16u;

    c->st.armed = 0u;
    c->st.was_armed = 0u;
    c->st.flight_mode = (uint8_t)FC_FLIGHT_MODE_DISARMED;
    c->st.status_flags = 0u;
    c->st.arming_flags = 1u; /* arm switch off */

    c->parity_profile = fc_build_parity_profile(&c->cfg);
    fc_parity_ctrl_init(&c->st.parity, &c->parity_profile, c->st.dt_loop);

    {
        fc_imu_model_params ip;
        fc_imu_model_params_from_fc_config(&ip, &c->cfg);
        fc_imu_model_configure(&c->st.imu, &ip);
    }
    fc_start_calibration(c);

    /* OSD init */
    c->osd.mode = c->cfg.osd.mode;
    c->osd.cols = (c->cfg.osd.cols >= 1u && c->cfg.osd.cols <= FC_OSD_COLS) ? c->cfg.osd.cols
                                                                            : (uint8_t)FC_OSD_COLS;
    c->osd.rows = (c->cfg.osd.rows >= 1u && c->cfg.osd.rows <= FC_OSD_ROWS) ? c->cfg.osd.rows
                                                                            : (uint8_t)FC_OSD_ROWS;
    c->osd.seq = 0u;
    c->osd.blink_phase = 0u;
    c->osd.font_rev = 0u;
    {
        uint8_t flags = 0u;
        if (c->cfg.osd.video_system == (uint8_t)FC_VIDEO_PAL)
            flags |= FC_OSD_FLAG_PAL;
        if (c->cfg.osd.los)
            flags |= FC_OSD_FLAG_LOS;
        if (c->cfg.osd.invert)
            flags |= FC_OSD_FLAG_INVERT;
        if (c->osd.cols > FC_OSD_COLS)
            flags |= FC_OSD_FLAG_HD;
        c->osd.flags = flags;
        /* T-018/T-086: стартовая канва 0x20/attr 0 для MAX7456 и MSP_DP;
         * читаемая телеметрия (armed/газ/режим/время/батарея/темпы) рисуется
         * в fc_step с частотой osd.framerate_hz. */
        if (c->cfg.osd.mode != (uint8_t)FC_OSD_MODE_NONE) {
            memset(c->osd.ch, 0x20, sizeof(c->osd.ch));
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Управляющий контур                                                         */
/* ------------------------------------------------------------------------- */

/* T-126: единая с Betaflight семантика IMU. Модель шума активна ТОЛЬКО при
 * FC_IMU_INTERNAL и gyro_model != FC_GYRO_IDEAL. В режиме IDEAL гироскоп
 * отдаёт входной чистый сигнал без шума и без смещения (как BF 4.5.1). */
static int fc_noise_active(const fc_ctx *c) {
    return c->cfg.imu_mode == (uint8_t)FC_IMU_INTERNAL &&
           c->cfg.gyro_model != (uint8_t)FC_GYRO_IDEAL;
}

/* Калибровка нуля при арме (T-126): усредняем показания гироскопа с шумом
 * за FC_GYRO_CALIB_S и затем вычитаем оценённое смещение. В IDEAL/EXTERNAL
 * калибровки нет — выход равен входу. */
static void fc_start_calibration(fc_ctx *c) {
    fc_state *st = &c->st;
    st->calib_active = 0u;
    st->calib_just_done = 0u;
    st->calib_samples = 0u;
    st->calib_total = 0u;
    for (int i = 0; i < 3; i++) {
        st->calib_sum[i] = 0.0f;
        st->calib_bias[i] = 0.0f;
    }
    if (fc_noise_active(c)) {
        float n = FC_GYRO_CALIB_S / st->dt_loop;
        if (!(n >= 1.0f))
            n = 1.0f;
        st->calib_total = (uint32_t)n;
        st->calib_active = 1u;
    }
}

/* T-212: FRD -> Betaflight sensor frame, как bf_map_frame в fc_betaflight.c. */
static int fc_rot_is_zero(const float m[9]) {
    for (int i = 0; i < 9; i++)
        if (m[i] != 0.0f)
            return 0;
    return 1;
}

static int fc_sign_is_zero(const float s[3]) {
    return (s[0] == 0.0f && s[1] == 0.0f && s[2] == 0.0f) ? 1 : 0;
}

static void fc_map_frame(const float in[3], float out[3], const float rot[9],
                         const float sign[3], const float def_sign[3]) {
    float s[3];
    if (fc_sign_is_zero(sign)) {
        s[0] = def_sign[0];
        s[1] = def_sign[1];
        s[2] = def_sign[2];
    } else {
        s[0] = sign[0];
        s[1] = sign[1];
        s[2] = sign[2];
    }
    if (fc_rot_is_zero(rot)) {
        out[0] = s[0] * in[0];
        out[1] = s[1] * in[1];
        out[2] = s[2] * in[2];
        return;
    }
    for (int i = 0; i < 3; i++) {
        const float v = rot[i * 3 + 0] * in[0] + rot[i * 3 + 1] * in[1] +
                        rot[i * 3 + 2] * in[2];
        out[i] = s[i] * v;
    }
}

/* Как bf_round_i16 в fc_vspi.c: квантование модели в 16-битные counts. */
static int16_t fc_round_i16(float x) {
    if (!(x == x)) return 0;
    if (x > 32767.0f) x = 32767.0f;
    if (x < -32768.0f) x = -32768.0f;
    float r = x >= 0.0f ? x + 0.5f : x - 0.5f;
    int32_t v = (int32_t)r;
    if (v > 32767) v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

/* T-212: общий IMU-конвейер (imu_model.c) + квантование vSPI/калибровка BF.
 * Вход/выход gyro_sensor_rad_s — сенсорная рамка BF. Возвращает gyroUnfilt
 * (после модели/квантования/калибровки, до gyro LPF) в rad/s. */
static void fc_imu_pipeline(fc_ctx *c, const fc_sensors *s, float gyro_sensor_rad_s[3]) {
    fc_state *st = &c->st;

    float gin[3], ain[3], gs[3], as[3];
    gin[0] = fc_sanitize(c, s->gyro_rad_s.x);
    gin[1] = fc_sanitize(c, s->gyro_rad_s.y);
    gin[2] = fc_sanitize(c, s->gyro_rad_s.z);
    ain[0] = fc_sanitize(c, s->accel_m_s2.x);
    ain[1] = fc_sanitize(c, s->accel_m_s2.y);
    ain[2] = fc_sanitize(c, s->accel_m_s2.z);
    static const float gyro_def_sign[3] = {1.0f, -1.0f, -1.0f};
    static const float acc_def_sign[3] = {1.0f, -1.0f, 1.0f};
    fc_map_frame(gin, gs, c->cfg.board.sensor_rot_gyro, c->cfg.board.sensor_sign_gyro,
                 gyro_def_sign);
    fc_map_frame(ain, as, c->cfg.board.sensor_rot_acc, c->cfg.board.sensor_sign_acc,
                 acc_def_sign);

    {
        float mcmd[4], erpm_c[4];
        for (int i = 0; i < 4; i++) {
            mcmd[i] = mt_is_finite(s->motor_cmd[i]) ? mt_flushf(s->motor_cmd[i]) : 0.0f;
            erpm_c[i] = mt_is_finite(s->esc_erpm[i]) ? mt_flushf(s->esc_erpm[i]) : 0.0f;
        }
        const int temp_valid = ((s->valid_mask & FC_SENSOR_VALID_TEMP) != 0u) &&
                               mt_is_finite(s->temperature_c);
        const float temp_c = temp_valid ? s->temperature_c : c->cfg.imu.temperature_c;
        fc_imu_model_set_drive(&st->imu, mcmd, erpm_c, c->cfg.board.motor_pole_pairs, temp_c,
                               temp_valid ? 1u : 0u);
    }
    fc_imu_model_step(&st->imu, gs, as);

    /* Как vSPI: 16-битные counts при FSR -> gyro.scale BF (dps/lsb). */
    float fsr_dps = c->cfg.imu.gyro_fsr_dps;
    if (!(fsr_dps > 0.0f) || !mt_is_finite(fsr_dps))
        fsr_dps = 2000.0f;
    const float gyro_scale_rad = fsr_dps * MT_DEG_TO_RAD / 32768.0f;
    float counts[3];
    for (int i = 0; i < 3; i++) {
        const int16_t raw = fc_round_i16(gs[i] / gyro_scale_rad);
        counts[i] = (float)raw;
    }

    if (st->calib_active) {
        for (int i = 0; i < 3; i++)
            st->calib_sum[i] += counts[i];
        st->calib_samples++;
        if (st->calib_samples >= st->calib_total) {
            const float inv = 1.0f / (float)st->calib_samples;
            for (int i = 0; i < 3; i++)
                st->calib_bias[i] = st->calib_sum[i] * inv;
            st->calib_active = 0u;
            st->calib_just_done = 1u;
        }
        /* Пока калибровка активна, BF gyroADC не обновляется (остаётся 0). */
        for (int i = 0; i < 3; i++) {
            gyro_sensor_rad_s[i] = 0.0f;
            st->gyro_unfilt_dps[i] = 0.0f;
        }
        return;
    }
    for (int i = 0; i < 3; i++) {
        const float v = (counts[i] - st->calib_bias[i]) * gyro_scale_rad;
        gyro_sensor_rad_s[i] = fc_sanitize(c, v);
        st->gyro_unfilt_dps[i] = fc_sanitize(c, v * MT_RAD_TO_DEG);
    }
}

/* T-190/T-204: latch overflow как BF gyro.c: триггер — устойчивый статус
 * модели (сырой вход >0.98*FSR), сброс — отфильтрованный gyroADCf <92.5% FSR
 * (все оси) дольше 50 мс. */
static float fc_gyro_fsr_dps(const fc_ctx *c) {
    float fsr_dps = c->cfg.imu.gyro_fsr_dps;
    if (!(fsr_dps > 0.0f) || !mt_is_finite(fsr_dps))
        fsr_dps = 2000.0f;
    return fsr_dps;
}

static float fc_abs_finite(float x) {
    return mt_is_finite(x) ? mt_fabsf(x) : 0.0f;
}

static void fc_update_gyro_overflow(fc_ctx *c, const float gyro_adc_dps[3], uint64_t time_us) {
    fc_state *st = &c->st;
    const float lim_dps = fc_gyro_fsr_dps(c);
    const float reset = FC_PARITY_GYRO_OVERFLOW_RESET_FSR * lim_dps;
    const int trigger = (fc_imu_model_status(&st->imu) & 1u) ? 1 : 0;
    const int below_reset = (fc_abs_finite(gyro_adc_dps[0]) < reset) &&
                            (fc_abs_finite(gyro_adc_dps[1]) < reset) &&
                            (fc_abs_finite(gyro_adc_dps[2]) < reset);
    if (st->gyro_overflow) {
        if (below_reset) {
            if (time_us - st->gyro_overflow_time_us > (uint64_t)FC_PARITY_GYRO_OVERFLOW_RESET_US) {
                st->gyro_overflow = 0u;
                st->gyro_overflow_time_us = 0u;
            }
        } else {
            st->gyro_overflow_time_us = time_us;
        }
    } else if (trigger) {
        st->gyro_overflow = 1u;
        st->gyro_overflow_time_us = time_us;
    }
}

static void fc_control_step(fc_ctx *c, const fc_sensors *s) {
    fc_state *st = &c->st;

    /* T-126: сброс накопленного I/D после калибровки нуля (как чистый re-arm). */
    if (!st->was_armed || st->calib_just_done) {
        fc_parity_ctrl_reset_pid(&st->parity);
        st->calib_just_done = 0u;
    }
    st->was_armed = 1u;

    /* T-212: гироскоп из общего IMU-конвейера уже в сенсорной рамке BF (deg/s). */
    float gyro_bf[3] = {st->gyro_unfilt_dps[0], st->gyro_unfilt_dps[1],
                        st->gyro_unfilt_dps[2]};
    uint8_t rx_new = st->rx_new_pending;
    st->rx_new_pending = 0u;
    if (rx_new) st->parity_last_rx_new_us = (uint32_t)(st->tick_cur * 125u);
    uint32_t time_ms = (uint32_t)(st->tick_cur / 8u); /* 8 кГц -> 1 мс на 8 тиков */

    fc_parity_ctrl_step(&st->parity, &c->parity_profile, st->rc.rc_us, rx_new, gyro_bf, time_ms,
                        st->dt_loop, st->motor_cmd, st->pid_sum_bf, st->setpoint_bf,
                        st->gyro_overflow);
    for (int i = 0; i < 3; i++)
        st->gyro_adc_dps[i] = st->parity.gyro_out[i];
    for (int i = 0; i < 4; i++) {
        st->motor_cmd[i] = fc_sanitize(c, st->motor_cmd[i]);
        st->dshot[i] = fc_cmd_to_dshot(st->motor_cmd[i]);
        /* T-190: единый контракт с BF — motor_rpm = 0 при выключенной DShot
         * телеметрии; при включённой — eRPM / pole_pairs (контрактный порядок). */
        if (c->cfg.enable_dshot_telemetry) {
            const float pp = (float)(c->cfg.board.motor_pole_pairs ? c->cfg.board.motor_pole_pairs
                                                                   : 1u);
            float erpm = mt_is_finite(s->esc_erpm[i]) ? s->esc_erpm[i] : 0.0f;
            st->motor_rpm[i] = fc_sanitize(c, erpm / pp);
        } else {
            st->motor_rpm[i] = 0.0f;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Жизненный цикл                                                             */
/* ------------------------------------------------------------------------- */

static int fc_set_err(char *err, size_t err_cap, const char *msg) {
    if (err && err_cap) {
        strncpy(err, msg, err_cap - 1u);
        err[err_cap - 1u] = '\0';
    }
    return -1;
}

/* T-062/ADR-031: нулевое поле tune допустимо (дефолт), ненулевое должно быть
 * конечным и лежать в (0, верхняя граница]. reserved игнорируется (не
 * валидируется — зарезервирован под будущее использование, см. handoff). */
static int fc_validate_tune(const fc_tune_params *t, char *err, size_t err_cap) {
    const float *gains[4] = {t->pid_kp, t->pid_ki, t->pid_kd, t->pid_kff};
    const char *names[4] = {"tune.pid_kp must be 0 or finite in (0,100]",
                            "tune.pid_ki must be 0 or finite in (0,100]",
                            "tune.pid_kd must be 0 or finite in (0,100]",
                            "tune.pid_kff must be 0 or finite in (0,100]"};
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < 3; i++) {
            float v = gains[k][i];
            if (!mt_is_finite(v))
                return fc_set_err(err, err_cap, names[k]);
            if (v != 0.0f && !(v > 0.0f && v <= 100.0f)) {
                return fc_set_err(err, err_cap, names[k]);
            }
        }
    }
    if (!mt_is_finite(t->gyro_lpf_hz))
        return fc_set_err(err, err_cap, "tune.gyro_lpf_hz must be 0 or finite in (0,4000]");
    if (t->gyro_lpf_hz != 0.0f && !(t->gyro_lpf_hz > 0.0f && t->gyro_lpf_hz <= 4000.0f))
        return fc_set_err(err, err_cap, "tune.gyro_lpf_hz must be 0 or finite in (0,4000]");
    if (!mt_is_finite(t->gyro_lpf_q))
        return fc_set_err(err, err_cap, "tune.gyro_lpf_q must be 0 or finite in (0,10]");
    if (t->gyro_lpf_q != 0.0f && !(t->gyro_lpf_q > 0.0f && t->gyro_lpf_q <= 10.0f))
        return fc_set_err(err, err_cap, "tune.gyro_lpf_q must be 0 or finite in (0,10]");
    if (!mt_is_finite(t->dterm_lpf_hz))
        return fc_set_err(err, err_cap, "tune.dterm_lpf_hz must be 0 or finite in (0,2000]");
    if (t->dterm_lpf_hz != 0.0f && !(t->dterm_lpf_hz > 0.0f && t->dterm_lpf_hz <= 2000.0f))
        return fc_set_err(err, err_cap, "tune.dterm_lpf_hz must be 0 or finite in (0,2000]");
    return 0;
}

int fc_validate_config(const fc_config *cfg, char *err, size_t err_cap) {
    if (err && err_cap)
        err[0] = '\0';
    if (!cfg) {
        if (err && err_cap) {
            strncpy(err, "cfg is NULL", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->struct_size != (uint32_t)sizeof(fc_config)) {
        if (err && err_cap) {
            strncpy(err, "struct_size mismatch", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->abi_version != FC_SITL_ABI_VERSION) {
        if (err && err_cap) {
            strncpy(err, "abi_version mismatch", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->profile > (uint8_t)FC_PROFILE_HIGH) {
        if (err && err_cap) {
            strncpy(err, "profile out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->loop_rate_hz != 2000u && cfg->loop_rate_hz != 4000u && cfg->loop_rate_hz != 8000u) {
        if (err && err_cap) {
            strncpy(err, "loop_rate_hz must be 2000/4000/8000", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->gyro_model > (uint8_t)FC_GYRO_BMI270) {
        if (err && err_cap) {
            strncpy(err, "gyro_model out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->imu_mode > (uint8_t)FC_IMU_INTERNAL) {
        if (err && err_cap) {
            strncpy(err, "imu_mode out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->osd.mode > (uint8_t)FC_OSD_MODE_NONE) {
        if (err && err_cap) {
            strncpy(err, "osd.mode out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->osd.framerate_hz < 1u || cfg->osd.framerate_hz > 60u) {
        if (err && err_cap) {
            strncpy(err, "osd.framerate_hz must be 1..60", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->osd.cols > FC_OSD_HD_COLS || cfg->osd.rows > FC_OSD_HD_ROWS) {
        if (err && err_cap) {
            strncpy(err, "osd cols/rows out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->bb.device > (uint8_t)FC_BB_DEVICE_SERIAL) {
        if (err && err_cap) {
            strncpy(err, "bb.device out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->rx.proto > (uint8_t)FC_RX_NONE) {
        if (err && err_cap) {
            strncpy(err, "rx.proto out of range", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->board.cell_count > 6u) {
        if (err && err_cap) {
            strncpy(err, "board.cell_count must be 1..6", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (cfg->board.motor_pole_pairs == 0u) {
        if (err && err_cap) {
            strncpy(err, "board.motor_pole_pairs must be > 0", err_cap - 1u);
            err[err_cap - 1u] = '\0';
        }
        return -1;
    }
    if (fc_validate_tune(&cfg->tune, err, err_cap) != 0)
        return -1;
    {
        fc_parity_profile p = fc_build_parity_profile(cfg);
        if (fc_parity_validate(&p, err, err_cap) != 0)
            return -1;
    }
    return 0;
}

fc_ctx *fc_create(const fc_config *cfg, const mt_alloc *alloc) {
    if (fc_validate_config(cfg, NULL, 0u) != 0)
        return NULL;
    fc_ctx *c;
    uint8_t use_alloc = 0u;
    if (alloc && alloc->alloc) {
        c = (fc_ctx *)alloc->alloc(alloc->ctx, sizeof(fc_ctx), 8u);
        use_alloc = 1u;
    } else {
        c = (fc_ctx *)malloc(sizeof(fc_ctx));
    }
    if (!c)
        return NULL;
    memset(c, 0, sizeof(*c));
    c->cfg = *cfg;
    if (use_alloc) {
        c->alloc = *alloc;
        c->has_alloc = 1u;
    }
    fc_init_state(c);
    return c;
}

void fc_destroy(fc_ctx *c) {
    if (!c)
        return;
    if (c->has_alloc) {
        /* Память выделена пользовательским alloc->alloc. Если free не задан,
         * освободить её безопасно нельзя — не вызываем libc free для чужой
         * памяти (см. docs/handoff/fc_sitl.md). */
        if (c->alloc.free)
            c->alloc.free(c->alloc.ctx, c);
        return;
    }
    free(c);
}

/* T-191: приватный тестовый хук — фактически применённый профиль cleanroom. */
int fc_parity_cr_profile_get(const fc_ctx *c, fc_parity_profile *out) {
    if (!c || !out)
        return -1;
    *out = c->parity_profile;
    return 0;
}

/* T-212: нейтральная диагностика RC-тайминга/IMU cleanroom. */
int fc_parity_diag_get(const fc_ctx *c, fc_parity_diag *out) {
    if (!c || !out)
        return -1;
    memset(out, 0, sizeof(*out));
    const fc_parity_ctrl *pc = &c->st.parity;
    out->rx_interval_us = pc->rx_interval_us;
    out->rx_interval_valid = pc->rx_interval_valid;
    out->rx_rate_hz = pc->rx_rate_hz;
    out->smoothed_rx_rate_hz = pc->smoothed_rx_rate_hz;
    out->cutoff_sp = (uint16_t)(pc->sm_cutoff_sp + 0.5f);
    out->cutoff_thr = (uint16_t)(pc->sm_cutoff_thr + 0.5f);
    out->cutoff_ff = (uint16_t)(pc->sm_cutoff_ff + 0.5f);
    out->rx_last_new_us = c->st.parity_last_rx_new_us;
    for (int i = 0; i < 3; i++) {
        out->gyro_unfilt_dps[i] = c->st.gyro_unfilt_dps[i];
        out->gyro_adc_dps[i] = c->st.gyro_adc_dps[i];
    }
    out->gyro_overflow = c->st.gyro_overflow;
    return 0;
}

void fc_reset(fc_ctx *c, const fc_config *cfg) {
    if (!c)
        return;
    if (cfg) {
        if (fc_validate_config(cfg, NULL, 0u) != 0)
            return;
        c->cfg = *cfg;
    }
    fc_init_state(c);
}

/* T-164: cleanroom не имеет внешнего MSP/RX-тракта; вход уже в st->rc. */
int fc_service_rc(fc_ctx *c) {
    (void)c;
    return 0;
}

/* T-212: приватный force disarm (crash/restart) — без публичного ABI.
 * Снимает ARM, обнуляет моторы, ставит arm_lock до AUX low и сбрасывает
 * переходное состояние/overflow. Возвращает 1, если FC обработан. */
int fc_force_disarm(fc_ctx *c) {
    if (!c)
        return 0;
    fc_force_disarm_state(c);
    return 1;
}

/* T-152/T-201/T-202/T-212: автореспавн физики (cb_respawn) не перезагружает
 * FC. Телепорт скачком меняет гироскоп, поэтому respawn выполняет force
 * disarm (идемпотентно): снимает ARM (armed/was_armed=0, ARMED-бит снят,
 * моторы/DShot=0), ставит arm_lock=1 до явного AUX low (новый ARM — только
 * по AUX low->high), сбрасывает полное переходное состояние контура PID/
 * фильтров/RC-smoothing/FF/throttle/AG/TPA, overflow latch и калибровку.
 * MSP-контракт cleanroom не задействован; калибровка IMU-модели/RNG
 * (сенсор) сохраняются. */
int fc_on_respawn(fc_ctx *c) {
    if (!c || c->st.total_ticks == 0u)
        return 0;
    fc_force_disarm_state(c);
    return 1;
}

void fc_set_rc(fc_ctx *c, const fc_rc_input *rc) {
    if (!c || !rc)
        return;
    c->st.rc = *rc;
}

/* ------------------------------------------------------------------------- */
/* Симуляция                                                                  */
/* ------------------------------------------------------------------------- */

void fc_step(fc_ctx *c, const fc_sensors *s, fc_outputs *out) {
    if (!c)
        return;
    fc_sensors zero;
    if (!s) {
        memset(&zero, 0, sizeof(zero));
        s = &zero;
    }
    fc_state *st = &c->st;

    uint64_t cur = s->tick;
    int resync = (cur != st->next_tick);
    if (resync) {
        /* Рассинхронизация счётчика тиков: безопасное детерминированное
         * поведение — force disarm (T-212), сброс делителя/фильтров и
         * блокировка повторного ARM до перевода AUX1 в 0 (гистерезис). */
        fc_force_disarm_state(c);
        st->loop_count = 0u;
    }
    st->tick_cur = cur;
    st->next_tick = cur + 1u;
    st->total_ticks++;

    /* T-212: общий IMU-конвейер идёт каждый тик 8 кГц (как vSPI/gyroUpdate BF):
     * модель, 16-битное квантование, калибровка gyroZero (включая DISARM). */
    {
        float gyro_sensor_rad_s[3];
        fc_imu_pipeline(c, s, gyro_sensor_rad_s);
        /* T-212: rc_new для PID приходит с фазой BF taskUpdateRxMain:
         * кадр N -> updateRcCommands N+2 -> PID N+3. */
        if (st->rx_frame_delay > 0u) {
            st->rx_frame_delay--;
            if (st->rx_frame_delay == 0u)
                st->rx_new_pending = 1u;
        }
    }

    /* ARM/DISARM по AUX1 с гистерезисом. */
    int prev_armed = st->armed ? 1 : 0;
    uint16_t aux = st->rc.rc_us[FC_AUX_ARM_CH];
    if (aux <= FC_AUX_ARM_LOW)
        st->arm_lock = 0u;
    int armed = st->armed ? 1 : 0;
    if (st->arm_lock)
        armed = 0;
    else if (aux >= FC_AUX_ARM_HIGH)
        armed = 1;
    else if (aux <= FC_AUX_ARM_LOW)
        armed = 0;

    if (!armed) {
        fc_disarm_state(c);
    } else {
        st->armed = 1u;
        st->arming_flags = 0u;
        /* T-212: новый ARM — полный согласованный сброс переходного
         * состояния контура (после force disarm/respawn/restart/обычного
         * disarm), чтобы старые фильтры/FF не давали выброс. На первом ARM
         * после init состояние уже нулевое — golden не меняется. */
        if (!prev_armed) {
            fc_parity_ctrl_reset_force_disarm(&st->parity);
            st->gyro_overflow = 0u;
            st->gyro_overflow_time_us = 0u;
            for (int i = 0; i < 3; i++)
                st->gyro_adc_dps[i] = 0.0f;
        }
    }

    /* T-013/T-130/T-212: виртуальный приёмник выдаёт кадр с частотой rx.rate_hz
     * (как CRSF в host-HAL BF). Метка времени кадра — момент выдачи; rx_new
     * для PID с задержкой 3 тика (фаза BF taskUpdateRxMain). */
    {
        uint32_t rate = c->cfg.rx.rate_hz ? c->cfg.rx.rate_hz : 250u;
        uint32_t period = 8000u / rate;
        if (period == 0u)
            period = 1u;
        if ((cur % (uint64_t)period) == 0u) {
            fc_parity_ctrl_rx_note_frame(&st->parity, (uint32_t)(cur * 125u));
            st->rx_frame_delay = 3u;
        }
    }
    st->loop_count++;
    int run_control = 0;
    if (st->loop_count >= st->loop_period) {
        st->loop_count = 0u;
        run_control = 1;
    }

    /* T-212: latch overflow BF-семантики: trigger от модели (сырой >0.98*FSR),
     * reset по отфильтрованному gyroADCf (<92.5% FSR все оси, >50 мс).
     * Выполняется до PID-задачи (как gyro-таск BF раньше PID), чтобы при
     * активном latch PID текущего тика был обнулён в CR и BF одновременно. */
    fc_update_gyro_overflow(c, st->gyro_adc_dps, cur * 125u);

    if (run_control) {
        if (st->armed) {
            fc_control_step(c, s);
        } else {
            fc_disarm_state(c);
        }
    }

    st->vbat = fc_sanitize(c, s->vbat_v);
    st->ibat = fc_sanitize(c, s->ibat_a);

    st->status_flags = 0u;
    if (st->armed)
        st->status_flags |= FC_STATUS_ARMED;
    if (st->gyro_overflow)
        st->status_flags |= FC_STATUS_GYRO_OVERFLOW;
    if (c->cfg.osd.mode != (uint8_t)FC_OSD_MODE_NONE && c->cfg.osd.los)
        st->status_flags |= FC_STATUS_OSD_LOS;
    st->flight_mode = st->armed ? (uint8_t)FC_FLIGHT_MODE_ARMED : (uint8_t)FC_FLIGHT_MODE_DISARMED;
    if (!st->armed)
        st->arming_flags = 1u;

    /* OSD-кадр (T-086): blink-фаза 2 Гц + телеметрия на частоте framerate_hz. */
    {
        uint8_t phase = (uint8_t)((cur / 4000u) & 1u);
        if (phase != c->osd.blink_phase) {
            c->osd.blink_phase = phase;
            c->osd.seq++;
        }
        if (c->cfg.osd.mode != (uint8_t)FC_OSD_MODE_NONE) {
            uint32_t fr = c->cfg.osd.framerate_hz ? c->cfg.osd.framerate_hz : 12u;
            uint32_t period;
            if (fr > 60u)
                fr = 60u;
            period = 8000u / fr;
            if (period == 0u)
                period = 1u;
            if (st->total_ticks <= 1u || (cur % (uint64_t)period) == 0u)
                fc_osd_render(c, s, st);
        }
        if (c->osd.seq != st->seq_seen) {
            st->seq_seen = c->osd.seq;
            st->osd_seq = c->osd.seq;
        }
    }

    if (!out)
        return;
    out->dshot[0] = st->dshot[0];
    out->dshot[1] = st->dshot[1];
    out->dshot[2] = st->dshot[2];
    out->dshot[3] = st->dshot[3];
    for (int i = 0; i < 4; i++) {
        out->motor_cmd[i] = st->motor_cmd[i];
        out->motor_rpm[i] = st->motor_rpm[i];
    }
    out->osd = (c->cfg.osd.mode != (uint8_t)FC_OSD_MODE_NONE) ? &c->osd : NULL;
    out->msp_out = NULL;
    out->msp_len = 0u;
    out->bb_chunk = NULL;
    out->bb_len = 0u;
    out->status_flags = st->status_flags;
    out->arming_flags = st->arming_flags;
    out->osd_seq = st->osd_seq;
    out->bb_bytes_written = st->bb_bytes_written;
    out->tick_us = (uint32_t)(cur * 125u);
    out->bb_log_number = 0u;
    out->loop_rate_hz = (uint8_t)(c->cfg.loop_rate_hz / 1000u);
    out->flight_mode = st->flight_mode;
    out->vbat_v = st->vbat;
    out->ibat_a = st->ibat;
}

/* ------------------------------------------------------------------------- */
/* MSP / CLI (safe stubs for web)                                             */
/* ------------------------------------------------------------------------- */

size_t fc_msp_rx(fc_ctx *c, const uint8_t *in, size_t len) {
    (void)c;
    (void)in;
    (void)len;
    return 0u;
}

size_t fc_msp_poll(fc_ctx *c, uint8_t *out, size_t cap) {
    (void)c;
    (void)out;
    (void)cap;
    return 0u;
}

size_t fc_msp_tx_pending(const fc_ctx *c) {
    (void)c;
    return 0u;
}

void fc_msp_disconnect(fc_ctx *c) {
    (void)c;
}

/* ------------------------------------------------------------------------- */
/* Blackbox (disabled in clean-room web)                                      */
/* ------------------------------------------------------------------------- */

size_t fc_blackbox_read(fc_ctx *c, uint8_t *out, size_t cap) {
    (void)c;
    (void)out;
    (void)cap;
    return 0u;
}

int fc_blackbox_seek(fc_ctx *c, uint32_t addr) {
    (void)c;
    (void)addr;
    return 0;
}

uint32_t fc_blackbox_size(const fc_ctx *c) {
    (void)c;
    return 0u;
}

uint32_t fc_blackbox_capacity(const fc_ctx *c) {
    if (!c)
        return 0u;
    if (!c->cfg.bb.enabled)
        return 0u;
    return (uint32_t)c->cfg.bb.flash_kb * 1024u;
}

uint32_t fc_blackbox_flash_offset(const fc_ctx *c) {
    (void)c;
    return 0u;
}

void fc_blackbox_erase(fc_ctx *c) {
    (void)c;
}

/* ------------------------------------------------------------------------- */
/* OSD                                                                        */
/* ------------------------------------------------------------------------- */

const fc_osd_frame *fc_osd_get(const fc_ctx *c) {
    if (!c)
        return NULL;
    if (c->cfg.osd.mode == (uint8_t)FC_OSD_MODE_NONE)
        return NULL;
    return &c->osd;
}

const uint8_t *fc_osd_font(const fc_ctx *c, size_t *out_size) {
    if (out_size)
        *out_size = 0u;
    if (!c)
        return NULL;
    if (c->cfg.osd.mode == (uint8_t)FC_OSD_MODE_NONE)
        return NULL;
    if (out_size)
        *out_size = FC_OSD_FONT_BYTES;
    return c->osd_font;
}

int fc_osd_upload_glyph(fc_ctx *c, uint8_t addr, const uint8_t glyph[FC_OSD_GLYPH_BYTES]) {
    if (!c || !glyph)
        return -1;
    memcpy(&c->osd_font[(size_t)addr * FC_OSD_GLYPH_BYTES], glyph, FC_OSD_GLYPH_BYTES);
    c->osd.font_rev++;
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Интроспекция                                                               */
/* ------------------------------------------------------------------------- */

typedef struct {
    uint8_t *p;
    size_t n;
} fc_hbuf;

static void hb_u8(fc_hbuf *b, uint8_t v) {
    b->p[b->n++] = v;
}

static void hb_u16(fc_hbuf *b, uint16_t v) {
    b->p[b->n++] = (uint8_t)(v & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 8) & 0xFFu);
}

static void hb_u32(fc_hbuf *b, uint32_t v) {
    b->p[b->n++] = (uint8_t)(v & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 8) & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 16) & 0xFFu);
    b->p[b->n++] = (uint8_t)((v >> 24) & 0xFFu);
}

static void hb_u64(fc_hbuf *b, uint64_t v) {
    for (int i = 0; i < 8; i++) {
        b->p[b->n++] = (uint8_t)((v >> (8 * i)) & 0xFFu);
    }
}

static void hb_f32(fc_hbuf *b, float v) {
    hb_u32(b, mt_f32_bits(v));
}

uint64_t fc_state_hash(const fc_ctx *c) {
    if (!c)
        return 0u;
    uint8_t buf[2048]; /* T-130/T-212: BF-контур + сериализованное состояние IMU-модели */
    fc_hbuf b;
    b.p = buf;
    b.n = 0u;

    /* Общий канонический префикс с betaflight-фасадом (T-010, A-003):
     * tick/total_ticks, armed/was_armed/arm_lock/flight_mode, флаги, vbat/ibat,
     * motor_cmd/dshot, счётчики OSD/BB/NaN. Остаточные поля ниже — состояние
     * фильтров/PID/RNG/bias IMU clean-room (у betaflight — реальное состояние BF). */
    hb_u64(&b, c->st.tick_cur);
    hb_u64(&b, c->st.total_ticks);
    hb_u8(&b, c->st.armed);
    hb_u8(&b, c->st.was_armed);
    hb_u8(&b, c->st.arm_lock);
    hb_u8(&b, c->st.flight_mode);
    hb_u32(&b, c->st.status_flags);
    hb_u32(&b, c->st.arming_flags);
    hb_u8(&b, c->st.gyro_overflow);
    hb_u64(&b, c->st.gyro_overflow_time_us);
    hb_f32(&b, c->st.vbat);
    hb_f32(&b, c->st.ibat);
    for (int i = 0; i < 4; i++)
        hb_f32(&b, c->st.motor_cmd[i]);
    for (int i = 0; i < 4; i++)
        hb_u16(&b, c->st.dshot[i]);
    hb_u32(&b, c->st.nan_count);
    hb_u32(&b, c->st.osd_seq);
    hb_u32(&b, c->st.bb_bytes_written);

    /* Остаточное состояние clean-room: BF-контур T-130 (только поведение,
     * конфигурация профиля в хеш не входит — ADR-040 §2). */
    hb_u32(&b, c->st.loop_count);
    /* RC-кадр вёлся до ближайшего PID-тика: он часть детерминированного
     * состояния, даже если контур ещё его не обработал. */
    for (int i = 0; i < 4; i++)
        hb_u16(&b, c->st.rc.rc_us[i]);
    const fc_parity_ctrl *pc = &c->st.parity;
    for (int i = 0; i < 3; i++) {
        hb_f32(&b, pc->gyro_lpf1[i].state);
        hb_f32(&b, pc->gyro_lpf2[i].state);
        hb_f32(&b, pc->d_lpf1[i].state);
        hb_f32(&b, pc->d_lpf2[i].state);
        hb_f32(&b, pc->d_out[i]);
        hb_f32(&b, pc->prev_gyro_d[i]);
        hb_f32(&b, pc->i_term[i]);
        hb_f32(&b, pc->iterm_lpf_state[i].state);
        hb_f32(&b, pc->pid_sum[i]);
        hb_f32(&b, pc->setpoint_rate[i]);
        hb_f32(&b, pc->raw_setpoint[i]);
        hb_f32(&b, pc->ff_raw[i]);
        hb_f32(&b, pc->ff_smoothed[i]);
        hb_f32(&b, pc->ff_prev_rc[i]);
        hb_f32(&b, pc->ff_prev_delta[i]);
        hb_f32(&b, pc->ff_prev_setpoint[i]);
        hb_f32(&b, pc->ff_prev_speed[i]);
        hb_f32(&b, pc->ff_prev_accel[i]);
        hb_u8(&b, pc->ff_prev_dup[i]);
        hb_f32(&b, pc->dmin_range[i].state);
        hb_f32(&b, pc->dmin_range[i].state1);
        hb_f32(&b, pc->dmin_lowpass[i].state);
        hb_f32(&b, pc->dmin_lowpass[i].state1);
        hb_f32(&b, pc->d_min_percent[i]);
    }
    hb_f32(&b, pc->pterm_yaw_lpf.state);
    hb_f32(&b, pc->ag_lpf.state);
    hb_f32(&b, pc->ag_throttle_d);
    hb_f32(&b, pc->iterm_accelerator);
    hb_f32(&b, pc->prev_throttle);
    hb_f32(&b, pc->tpa_factor);
    hb_u8(&b, pc->tpa_low_faded);
    for (int i = 0; i < 4; i++) {
        hb_f32(&b, pc->sm_setpoint[i].state);
        hb_f32(&b, pc->sm_setpoint[i].state1);
        hb_f32(&b, pc->sm_setpoint[i].state2);
        hb_f32(&b, pc->rx_data[i]);
        hb_f32(&b, pc->rc_command[i]);
    }
    for (int i = 0; i < 3; i++) {
        hb_f32(&b, pc->sm_ff[i].state);
        hb_f32(&b, pc->sm_ff[i].state1);
        hb_f32(&b, pc->sm_ff[i].state2);
    }
    hb_f32(&b, pc->sm_cutoff_sp);
    hb_f32(&b, pc->sm_cutoff_thr);
    hb_f32(&b, pc->sm_cutoff_ff);
    hb_f32(&b, pc->smoothed_rx_rate_hz);
    hb_f32(&b, pc->prev_rx_rate_hz);
    hb_f32(&b, pc->prev_rx_interval_us);
    hb_u16(&b, pc->rx_interval_us);
    hb_f32(&b, pc->rx_rate_hz);
    hb_u32(&b, pc->rx_last_frame_time_us);
    hb_u8(&b, pc->rx_have_frame_time);
    hb_u8(&b, pc->rx_interval_valid);
    hb_u8(&b, pc->sm_initialized);
    hb_u8(&b, pc->filter_initialized);
    hb_u8(&b, pc->smoothing_seeded);
    hb_u8(&b, pc->sample_count);
    hb_f32(&b, pc->throttle_lpf.state);
    hb_f32(&b, pc->throttle);
    hb_f32(&b, pc->throttle_cmd);
    hb_f32(&b, pc->motor_mix_range);
    hb_f32(&b, pc->gyro_lpf1_cutoff);
    hb_f32(&b, pc->dterm_lpf1_cutoff);
    hb_u8(&b, c->st.rx_new_pending);
    hb_u8(&b, c->st.rx_frame_delay);
    for (int i = 0; i < 3; i++)
        hb_f32(&b, c->st.pid_sum_bf[i]);
    for (int i = 0; i < 3; i++)
        hb_f32(&b, c->st.setpoint_bf[i]);
    for (int i = 0; i < 4; i++)
        hb_f32(&b, c->st.motor_rpm[i]);
    /* font_rev не хешируется: загрузка глифов идёт путём Configurator
     * (MSP_OSD_CHAR_WRITE), а MSP-трафик исключён из fc_state_hash. */
    /* T-212: состояние общей IMU-модели (RNG-потоки, OU, фазы, фильтры) —
     * тот же сериализатор, что в Betaflight host-HAL. */
    {
        uint8_t ms[512];
        const size_t mn = fc_imu_model_serialize(&c->st.imu, ms, sizeof(ms));
        hb_u32(&b, (uint32_t)mn);
        if (mn > 0u && b.n + mn <= sizeof(buf)) {
            memcpy(&b.p[b.n], ms, mn);
            b.n += mn;
        }
    }
    /* T-126: состояние калибровки гироскопа (детерминированная часть состояния). */
    for (int i = 0; i < 3; i++)
        hb_f32(&b, c->st.calib_bias[i]);
    hb_u32(&b, c->st.calib_samples);
    hb_u8(&b, c->st.calib_active);
    hb_u8(&b, c->st.calib_just_done);

    return mt_xxh64(buf, b.n, 0u);
}

void fc_get_stats(const fc_ctx *c, fc_stats *out) {
    if (!out)
        return;
    memset(out, 0, sizeof(*out));
    if (!c)
        return;
    out->loop_rate_hz = c->cfg.loop_rate_hz;
    out->bb_bytes = c->st.bb_bytes_written;
}

const char *fc_version_string(void) {
    return "fc_sitl 2.0 cleanroom (web)";
}

uint32_t fc_abi_version(void) {
    return FC_SITL_ABI_VERSION;
}

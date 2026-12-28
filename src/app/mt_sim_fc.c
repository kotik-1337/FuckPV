/* mt_sim_fc.c — адаптер core_physics <-> fc_sitl для mt_sim (ADR-023).
 *
 * Горячий тик: только float32/POD-копии, без malloc/time/rand/getenv/libm.
 * Символы core_math объявлены через extern (как в cp_world.c): mt_xxh64.h —
 * приватный заголовок core_math.
 */
#include "mt_sim_fc.h"

#include "../fc_sitl/bf_host/fc_parity_class.h"

#include <string.h>

extern uint64_t mt_xxh64(const void* data, size_t len, uint64_t seed);
extern void mt_put_u64le(uint8_t* p, uint64_t v);

static void fc_set_identity_rot(float m[9]) {
    memset(m, 0, sizeof(float) * 9u);
    m[0] = 1.0f;
    m[4] = 1.0f;
    m[8] = 1.0f;
}

void mt_sim_fc_default_config(const cp_desc* desc, uint64_t master_seed, fc_config* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->struct_size = (uint32_t)sizeof(*out);
    out->abi_version = FC_SITL_ABI_VERSION;
    out->master_seed = master_seed;
    out->profile = (uint8_t)FC_PROFILE_HIGH;
    /* T-126/T-134: единый реалистичный IMU-профиль для обеих сборок (CR и BF):
     * ICM42688P + FC_IMU_INTERNAL => детерминированный шум из master_seed и
     * калибровка нуля гироскопа на ARM (~500 мс). Приложение и сценарии не
     * переопределяют этот профиль по бэкенду. Тесты задают чистый сенсор явно
     * (FC_IMU_EXTERNAL / FC_GYRO_IDEAL). */
    out->gyro_model = (uint8_t)FC_GYRO_ICM42688P;
    out->imu_mode = (uint8_t)FC_IMU_INTERNAL;
    out->loop_rate_hz = (uint16_t)FC_LOOP_8K;

    /* Детерминированный шум IMU из master_seed (типовые значения clean-room). */
    out->imu.gyro_arw_dps_sqrthz = 0.0028f;
    out->imu.gyro_bias_instability_dps = 0.01f;
    out->imu.gyro_bias_tau_s = 300.0f;
    out->imu.gyro_bias0_dps = 0.05f;
    out->imu.gyro_fsr_dps = 2000.0f;
    out->imu.accel_fsr_g = 16.0f;
    out->imu.temperature_c = 25.0f;
    out->imu.odr_hz = 8000u;
    out->imu.aaf_cutoff_hz = 258u;
    out->imu.clamp_enable = 1u;
    out->vib.broadband_dps = 0.15f;

    out->bus.gyro_spi_hz = 24000000u;
    out->bus.osd_spi_hz = 10000000u;
    out->bus.flash_spi_hz = 24000000u;

    strncpy(out->board.target, "SITL", sizeof(out->board.target) - 1u);
    /* T-191: класс дрона 3"/5"/7" определяется по геометрии пресета и
     * передаётся FC каноническим craft_name (публичный fc_config не меняется).
     * Неизвестная/пустая геометрия => baseline 5". */
    float prop_diameter_m = 0.0f;
    uint8_t cells = 1u;
    uint8_t poles = 7u;
    if (desc) {
        if (desc->powertrain.motor_count > 0u &&
            desc->powertrain.prop[0].diameter_m > 0.0f) {
            prop_diameter_m = desc->powertrain.prop[0].diameter_m;
        } else if (desc->body.prop_radius_m > 0.0f) {
            prop_diameter_m = 2.0f * desc->body.prop_radius_m;
        }
        if (desc->powertrain.battery.cells_series >= 1u &&
            desc->powertrain.battery.cells_series <= 6u) {
            cells = desc->powertrain.battery.cells_series;
        }
        if (desc->powertrain.motor[0].pole_pairs > 0u) {
            poles = desc->powertrain.motor[0].pole_pairs;
        }
    }
    int class_id = fc_parity_class_from_prop_diameter_m(prop_diameter_m);
    /* T-212 round4: приватный per-preset override 5" Racing без изменения
     * публичного ABI. 5" Racing отличается от 5" Freestyle: 6S, батарея
     * ~1.3 А·ч, мотор 1980KV (диапазон 1800..2200) и масса ~0.58 кг
     * (0.365+0.215) против 1750KV и 0.60 кг (0.385+0.215) у 5F; неизвестная
     * геометрия остаётся baseline 5in (5F). */
    if (class_id == FC_DRONE_CLASS_5IN && desc && desc->powertrain.motor_count > 0u) {
        const float cap = desc->powertrain.battery.cap_ah_cell;
        const float kv = desc->powertrain.motor[0].kv;
        const float mass = desc->body.dry_mass_kg + desc->body.battery_mass_kg;
        if (desc->powertrain.battery.cells_series == 6u && cap >= 1.2f && cap <= 1.4f &&
            kv >= 1800.0f && kv <= 2200.0f && mass >= 0.56f && mass <= 0.595f)
            class_id = FC_DRONE_CLASS_5IN_RACING;
    }
    /* T-212 round3: приватный per-preset override 7" Racing без изменения
     * публичного ABI. 7" Racing отличается от 7" Long-Range батареей 2.2 Ач
     * (vs 4.5) и мотором 1500KV (vs 1000); неизвестная геометрия остаётся
     * baseline 7in (7LR). */
    if (class_id == FC_DRONE_CLASS_7IN && desc && desc->powertrain.motor_count > 0u) {
        const float cap = desc->powertrain.battery.cap_ah_cell;
        const float kv = desc->powertrain.motor[0].kv;
        if (cap >= 1.8f && cap <= 3.0f && kv >= 1200.0f && kv <= 1700.0f)
            class_id = FC_DRONE_CLASS_7IN_RACING;
    }
    strncpy(out->board.craft_name, fc_parity_class_craft_name(class_id),
            sizeof(out->board.craft_name) - 1u);
    out->board.cell_count = cells;
    out->board.motor_pole_pairs = poles;
    out->board.gyro_spi_bus = 1u;
    out->board.osd_spi_bus = 2u;
    out->board.flash_spi_bus = 3u;
    out->board.flash_size_mb = 16u;
    out->board.vbat_scale = 110.0f;
    out->board.amperage_scale = 400.0f;
    fc_set_identity_rot(out->board.sensor_rot_gyro);
    fc_set_identity_rot(out->board.sensor_rot_acc);
    /* T-012 (синхронизация с T-011): калиброванный FRD -> Betaflight sensor frame
     * для desktop-пути: gyro {+1,-1,-1}, acc {+1,-1,+1}. Cleanroom эти поля не
     * применяет (identity FRD), поэтому hover_fc golden не меняется. */
    out->board.sensor_sign_gyro[0] = 1.0f;
    out->board.sensor_sign_gyro[1] = -1.0f;
    out->board.sensor_sign_gyro[2] = -1.0f;
    out->board.sensor_sign_acc[0] = 1.0f;
    out->board.sensor_sign_acc[1] = -1.0f;
    out->board.sensor_sign_acc[2] = 1.0f;

    out->osd.mode = (uint8_t)FC_OSD_MODE_NONE;
    out->osd.cols = (uint8_t)FC_OSD_COLS;
    out->osd.rows = (uint8_t)FC_OSD_ROWS;
    out->osd.video_system = (uint8_t)FC_VIDEO_PAL;
    out->osd.framerate_hz = 12u;

    out->bb.enabled = 0u;
    out->bb.device = (uint8_t)FC_BB_DEVICE_NONE;
    out->bb.flash_kb = 16384u;

    out->msp.enabled = 0u;
    out->msp.rx_ring = (uint16_t)FC_MSP_RX_RING_DEFAULT;
    out->msp.tx_ring = (uint16_t)FC_MSP_TX_RING_DEFAULT;
    out->msp.api_major = (uint8_t)FC_SITL_API_MAJOR;
    out->msp.api_minor = (uint8_t)FC_SITL_API_MINOR;

    out->rx.proto = (uint8_t)FC_RX_CRSF;
    out->rx.rate_hz = 250u;
    out->rx.baud = 420000u;
    out->rx.channel_count = 16u;

    /* T-062/ADR-031 + T-191: базовый tune нулевой; per-class профиль 3"/5"/7"
     * выбирается каноническим craft_name выше и одинаково применяется CR/BF.
     * Явный ненулевой cfg.tune (legacy-множители) теперь тоже одинаково
     * применяется обоими FC. */
    memset(&out->tune, 0, sizeof(out->tune));
}

void mt_sim_fc_fill_rc_bf(uint64_t fc_tick, uint16_t throttle_us, fc_rc_input* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    for (int i = 0; i < 16; i++) out->rc_us[i] = 1500u;
    out->rc_us[0] = 1500u; /* roll */
    out->rc_us[1] = 1500u; /* pitch */
    out->rc_us[2] = (fc_tick < MT_SIM_FC_SCEN_THROTTLE_TICKS) ? 1000u : throttle_us;
    out->rc_us[3] = 1500u; /* yaw */
    out->rc_us[4] = (fc_tick < MT_SIM_FC_SCEN_ARM_TICKS) ? 1000u : 2000u; /* AUX1 */
    out->channel_count = 16u;
}

void mt_sim_fc_fill_sensors(const cp_state* st, uint64_t fc_tick, fc_sensors* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!st) return;
    out->tick = (mt_tick_t)fc_tick;
    /* FRD -> сенсорный фрейм cleanroom: гироскоп — identity (FRD). */
    out->gyro_rad_s = st->gyro_body;
    /* Удельная сила: core_physics FRD (в покое z = -g), контракт fc_sitl — +g по z
     * (в покое ≈ (0,0,+9.80665)); матрица diag(1,1,-1). Cleanroom accel не использует. */
    out->accel_m_s2.x = st->accel_body.x;
    out->accel_m_s2.y = st->accel_body.y;
    out->accel_m_s2.z = -st->accel_body.z;
    out->vbat_v = st->vbat_v;
    out->ibat_a = st->ibat_a;
    out->pose = st->pose;
    out->valid_mask = FC_SENSOR_VALID_GYRO | FC_SENSOR_VALID_ACCEL |
                      FC_SENSOR_VALID_VBAT | FC_SENSOR_VALID_IBAT;
    for (int i = 0; i < 4; i++) {
        out->motor_cmd[i] = st->motor_cmd_applied[i];
        out->esc_erpm[i] = st->erpm[i];
        out->esc_temp_c[i] = st->esc_temp_c[i];
    }
    out->temperature_c = st->temp_cell_c;
    out->airspeed_m_s = st->airspeed_m_s;
}

uint64_t mt_sim_fc_combined_hash(uint64_t cp_hash, uint64_t fc_hash) {
    uint8_t buf[16];
    mt_put_u64le(buf + 0, cp_hash);
    mt_put_u64le(buf + 8, fc_hash);
    return mt_xxh64(buf, sizeof(buf), 0u);
}

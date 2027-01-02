/* mt_app.c — приложение FuckPV: Stage 4 сценарий + UI/HID/OSD (T-075/T-076).
 *
 * Поток кадра:
 *   UI-события/клавиши -> сценарий/платформа -> HID raw -> тик 8 кГц
 *   (hid_tick_begin -> hid_to_rc -> fc_set_rc -> cp_step -> sensors -> fc_step)
 *   -> ui_update -> обработка UI_REQ_* -> ui_build/ui_emit (RR_PASS_UI)
 *   -> камера/VTX/OSD -> rr_render_frame (RR_FLAG_UI|OSD) -> present.
 *
 * --headless/--smoke: без окна и GL; тот же сценарий/UI/HID/тик/OSD-контракт.
 *
 * Коды возврата: 0 ok; 1 аргументы/формат/рендер; 2 SDL/GL недоступны;
 * 3 IO (нет файла/не пишется/файл существует); 4 внутренняя ошибка/память.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "mt_api/mt_types.h"
#include "mt_api/core_math.h"
#include "mt_api/core_physics.h"
#include "mt_api/fc_sitl.h"
#include "mt_api/platform_hid.h"
#include "mt_api/ui_layer.h"
#include "mt_api/camera.h"
#include "mt_api/render_retro.h"
#include "camera/camera_profiles.h"

#include "app_bf_bridge.h"
#include "app_esc_bridge.h"
#include "fc_sitl_ext.h" /* T-152: fc_on_respawn (private hook; all FC backends) */
#include "app_hid_device.h"
#include "app_levels.h"
#include "app_presets.h"
#include "app_paths.h"
#include "app_rc_map.h"
#include "app_drone_control.h"
#include "app_graphics.h"
#include "app_level_colliders.h"
#include "app_loading.h"
#include "app_fps_window.h"
#include "app_flight_log.h"
#include "cp_world_battery.h" /* T-207: private battery restore hook */
#include "cp_world_esc.h" /* T-006: события Bluejay ESC */
#include "fc_sitl_events.h" /* T-006: BF beeper / DShot-команды */
#include "app_settings.h"
#include "app_audio_output.h"
#include "app_ui_assets.h"
#include "platform_hid_internal.h"
#include "ui_ext.h"
#include "mt_preset.h"
#include "mt_sim_fc.h"
#include "mt_window_sdl.h"
#include "rr_core.h"
#include "rr_gl_loader.h"
#include "ui_gfx.h"
#include "video_link.h"

#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

#ifndef MT_DEFAULT_PRESET
#define MT_DEFAULT_PRESET "presets/drone_5_freestyle.json"
#endif
#ifndef MT_PRESETS_DIR
#define MT_PRESETS_DIR "presets"
#endif
#ifndef MT_LEVELS_DIR
#define MT_LEVELS_DIR "levels"
#endif
#ifndef MT_ASSETS_UI_DIR
#define MT_ASSETS_UI_DIR "assets/ui"
#endif
#ifndef MT_DEFAULT_SETTINGS
#define MT_DEFAULT_SETTINGS "settings_ui.json"
#endif
#ifndef MT_DEFAULT_HID_PROFILE_OUT
#define MT_DEFAULT_HID_PROFILE_OUT "input_profile_custom.json"
#endif

/* T-134: единые дефолты приложения Betaflight (ADR-040/ADR-045):
 * газ висения 5" и сценарный таймлайн ARM/газ — из mt_sim_fc.h. */
#define MT_APP_DEFAULT_THROTTLE_US MT_SIM_FC_HOVER_THROTTLE_US
#define MT_APP_SCEN_ARM_TICKS MT_SIM_FC_SCEN_ARM_TICKS
#define MT_APP_SCEN_THROTTLE_TICKS MT_SIM_FC_SCEN_THROTTLE_TICKS

#define APP_MAX_DIM 4096
#define APP_MAX_PIXELS (4096u * 2048u)
#define APP_TICK_NS 125000ull /* 1/8000 c */
#define APP_FRAME_NS_DEFAULT (1000000000ull / 60ull)
#define APP_MAX_STEPS_PER_FRAME 8000ull /* 1 c тиков за кадр (антиспираль) */
#define APP_PI 3.14159265358979323846f

#ifndef MT_APP_VERSION
#define MT_APP_VERSION "0.1.0"
#endif
#ifndef MT_APP_GIT_COMMIT
#define MT_APP_GIT_COMMIT "unknown"
#endif
#ifndef MT_APP_GIT_COMMIT_FULL
#define MT_APP_GIT_COMMIT_FULL MT_APP_GIT_COMMIT
#endif

static const char *app_backend_name(void) {
    return "betaflight";
}

_Static_assert(sizeof(mt_rc_frame) == sizeof(fc_rc_input), "mt_rc_frame vs fc_rc_input size");
_Static_assert(offsetof(mt_rc_frame, rc_us) == offsetof(fc_rc_input, rc_us),
               "mt_rc_frame vs fc_rc_input rc_us offset");

typedef enum {
    SCEN_NONE = 0,
    SCEN_STAGE4,
    SCEN_STAGE4_BANDO,
    SCEN_SETTINGS,
    SCEN_CALIB,
    SCEN_INPUT,
    SCEN_QUIT,
    SCEN_SELECT,
    SCEN_SNR, /* T-096: полёт + ручное изменение SNR (вариант C) */
    SCEN_RESTART,
    SCEN_DBLCLICK,
    SCEN_SETTINGS_GFX, /* T-098: настройки графики/окна/OSD/HUD/VTX */
    SCEN_CALRESET,
    SCEN_CALBLOCK, /* T-144: блокировка неоткалиброванного пульта / повтор после калибровки */
    SCEN_CALBLOCK_RESUME, /* T-150: RESUME_FLIGHT при заблокированном пульте */
    SCEN_BINDINGS,
    SCEN_HOTPLUG,
    SCEN_HOTPLUG_CAL, /* T-145: hot-plug с калибровкой по ключу/блокировкой/безопасным режимом */
    SCEN_BF_BRIDGE,  /* T-102: кнопка Betaflight Configurator в «Дрон/VTX» */
    SCEN_BF_BRIDGE_BG,   /* T-147: горячий мост при неактивном/свёрнутом окне */
    SCEN_BF_BRIDGE_TABS, /* T-147: вкладки Configurator (MSP/CLI) без зависаний */
    SCEN_BF_BRIDGE_SAVE, /* T-147: CLI save/reboot + сохранение NVM BF */
    SCEN_GFX_PRESETS, /* T-114: 7 пресетов, Custom, сброс к пресету, Ultra вручную */
    SCEN_LOADING,     /* T-149: реальный прогресс загрузки уровня и переход в полёт */
    SCEN_CAMERA,      /* T-159: FOV/tilt в настройках и стрелками в полёте */
    SCEN_RX_ALWAYS,   /* T-162: приёмник/вход всегда (меню/пауза/неактивное окно) */
    SCEN_FLIGHT_LOG,  /* T-165: UI-переключатель «Писать логи полёта» + сохранение */
    SCEN_FLIGHT_LOG_CYCLE, /* T-182: ARM->DISARM->ARM->DISARM (два полёта) */
    SCEN_FLIGHT_LOG_CYCLE_CRASH, /* T-192: два полёта с крэшем/респавном (сброс счётчиков) */
    SCEN_FLIGHT_LOG_EARLY_CRASH, /* T-205: два полёта с crash/respawn в первые <3 с */
    SCEN_FLIGHT_LOG_SHORT, /* T-182: короткий полёт < 3 с (не сохраняется) */
    SCEN_FLIGHT_LOG_HOT,   /* T-181/T-182: горячее ВЫКЛ настройки в полёте */
    SCEN_FLIGHT_LOG_HOT_ON, /* T-181/T-182: горячее ВКЛ настройки в полёте */
    SCEN_FLIGHT_LOG_FULL,   /* T-158/T-182: длинный полёт: 0.9 с полный газ, затем висение */
    SCEN_RX_BRIDGE,   /* T-164: MSP-мост видит живой RC-вход в фоне/меню */
    SCEN_OPTICS_OFF_LOAD,   /* T-166: выключение «Оптики» в UI и загрузка уровня */
    SCEN_OPTICS_OFF_RESUME, /* T-166: выключение «Оптики» в паузе и возврат в полёт */
    SCEN_OFF_RELOAD,        /* T-166: полёт без оптики -> меню -> повторная загрузка */
    SCEN_BANDO5_OFF,        /* T-166: bando + 5" Freestyle при выключенной оптике */
    SCEN_POST_SCREEN,       /* T-171: отдельный экран настроек постобработки */
    SCEN_HUD_F3,            /* T-176: полёт + F3 (статистика остаётся при HUD off) */
    SCEN_VTX_SNR,           /* T-186: строка «VTX SNR (дБ)» в DRONE/VTX + live apply */
    SCEN_VTX_SNR_RESET,     /* T-186: сброс SYS возвращает VTX SNR к 40 дБ */
    SCEN_T206_PRESETS,      /* T-206: выбор 4-го динамического пресета из presets/ */
    SCEN_T206_LEVELS,       /* T-206: выбор 3-го уровня из списка со скроллом */
    SCEN_AUTOTEST_AXES,     /* длинный автотест: все оси, виражи, подъёмы/спуски */
    SCEN_AUTOTEST_ACRO,     /* длинный автотест: роллы, флипы, развороты, комбинации */
    SCEN_DRONE_CONTROL,     /* T-219: профиль управления — чтение/правка/apply/смена дрона */
    SCEN_AUDIO_SETTINGS,    /* T-255: настройки звука (подэкран «Звук», settings_audio.json) */
    SCEN_ESC_CONFIG,        /* T-005: редактор ESC Bluejay — правка полей и сохранение */
    SCEN_ESC_RESET,         /* T-005: редактор ESC Bluejay — сброс к дефолтам v0.21 */
    SCEN_ESC_BRIDGE         /* T-005: редактор ESC Bluejay — запуск/остановка TCP-моста 4-way */
} app_scenario;

typedef enum { APP_INPUT_AUTO = 0, APP_INPUT_SYNTHETIC, APP_INPUT_KEYBOARD } app_input_mode;

typedef enum {
    APP_VIS_OFF = 0,
    APP_VIS_CONTRAST,
    APP_VIS_PRESHARP,
    APP_VIS_CONTRAST_PRESHARP
} app_visibility_mode;

typedef struct {
    const char *level_path;
    const char *preset_path;
    int preset_explicit; /* T-219: --preset задан явно (CLI приоритетнее active_drone_id) */
    char preset_buf[4096];
    char level_buf[4096];
    const char *screenshot_path;
    const char *settings_path;
    const char *esc_settings_path; /* T-001: --esc-settings (иначе рядом с settings_ui) */
    const char *calibration_path;
    const char *hid_profile_path;
    const char *hid_profile_out;
    const char *data_dir; /* T-174: явный каталог данных (по умолчанию рядом с mt_app) */
    int calibration_explicit;
    int esc_settings_explicit;
    int hid_out_explicit;
    char settings_buf[4096];
    char calibration_buf[4096];
    char flight_log_dir_buf[4096];
    char hid_profile_buf[4096];
    char hid_out_buf[4096];
    int frames;
    int frames_set;
    int headless;
    int smoke;
    int width;
    int height;
    int width_set;
    int height_set;
    int force;
    int vsync;
    int vsync_set;
    int window_mode_set;
    int internal_scale_set;
    uint8_t quality_current; /* T-098: применённый rr_quality */
    int osd_readable;
    int throttle_us;
    int demo_sticks; /* T-134: явные демо-стики только по --demo-sticks */
    int no_save;
    int no_audio; /* T-258: полностью отключить звук/вывод (тесты) */
    int start_flight; /* сразу запустить выбранный уровень/пресет без главного меню */
    int autotest;     /* пометить логи как снятые автотестом */
    int settings_explicit;
    int profile;
    int profile_cpu;
    int bf_bridge_port; /* T-102: TCP-порт моста Betaflight Configurator (0=эфемерный) */
    int esc_bridge_port; /* T-005: TCP-порт моста 4-way ESC (0=эфемерный) */
    int snr_override_set;
    float snr_override_db;
    mt_app_window_mode window_mode;      /* T-117: независимо от пресетов рендера */
    int internal_scale_pct;              /* T-117: внутренний масштаб RT, 25..200 */
    app_visibility_mode visibility_mode; /* T-116: visibility prep (effective) */
    int visibility_mode_set;
    int visibility_strength_set;
    double visibility_strength;
    int visibility_contrast_set;
    double visibility_contrast_strength;
    int visibility_presharp_set;
    double visibility_presharp_strength;
    app_scenario scenario;
    app_input_mode input_mode;
    /* T-151: диагностический CSV-лог полёта и Blackbox. */
    int flight_log;
    int flight_log_set;
    int flight_log_off;
    const char *flight_log_dir;
    int flight_log_rate_hz;
    uint64_t flight_log_max_rows;
    int blackbox;
    int blackbox_explicit;
    int blackbox_off;
    const char *blackbox_out;
} app_options;

typedef struct {
    cp_world *world;
    fc_ctx *fc;
    cp_state st;
    fc_outputs fcout;
    fc_rc_input rc;
    int have_out;
    uint64_t fc_tick;
    uint64_t tick_count;
    uint32_t nan_count;
} app_sim;

typedef struct {
    mt_lens_desc lens;
    mt_cam_rig rig;
    mt_cam_vib_state vib;
    mt_vl_config vl_cfg;
    mt_vl_home home;
    mt_vl_state vl_state;
    rr_level_gpu *level;
    uint32_t level_id;
    mt_preset_video_link pvl;
} app_scene;

typedef struct {
    app_options opt;
    uint8_t *level_bytes;
    size_t level_size;
    rr_level_gpu *level;
    cp_desc desc;
    fc_config fcfg;
    app_sim sim;
    app_scene scene;
    mt_vl_frame vl_frame;
    uint32_t last_font_rev;
    uint32_t font_loads;
    int font_loaded;
    uint32_t osd_frames;
    uint32_t last_fc_tick;
    rr_stats stats;
    float last_snr_db;
    uint32_t snr_manual_changes; /* T-096: ручные изменения SNR в полёте */

    /* T-076: UI / HID / настройки / сценарий */
    ui_ctx *ui;
    ui_state uist;
    app_ui_assets assets;
    app_settings_state settings;
    app_audio_output audio_out; /* T-258: синтезатор/вывод звука (desktop SDL3 Audio) */
    app_drone_control_state drone_control; /* T-218: сервис профилей/применения/dirty */
    int drone_control_started;  /* T-219: первый scene commit прошёл */
    int drone_control_external; /* T-219: BF изменён извне (Configurator/CLI) */
    int drone_control_nvm_corrupt; /* T-219: NVM-файл повреждён при старте */
    app_levels_list levels; /* T-174: уровни, найденные в levels/ рядом с mt_app */
    app_presets_list presets; /* T-206: пресеты дрона, найденные в presets/ */
    app_bf_bridge *bf_bridge; /* T-102: горячий TCP/MSP-мост Configurator */
    uint16_t bf_bridge_port;  /* T-102: фактический/последний порт моста */
    esc_4way_engine esc_engine; /* T-005: 4 виртуальных ESC Bluejay v0.21 */
    int esc_engine_ready;
    app_esc_bridge *esc_bridge; /* T-005: TCP-мост 4-way (127.0.0.1:5762) */
    uint16_t esc_bridge_port;
    int ui_ready;
    uint64_t app_tick;
    uint64_t ui_frames;
    /* T-148: меню не рендерит сцену уровня и не тикает полёт/FC. */
    uint32_t scene_frames;
    uint32_t menu_frames;
    uint64_t flight_ticks;
    uint64_t menu_skip_ticks;
    uint64_t hid_ticks;
    /* T-162: физический RC-вход обновляется всегда (меню/пауза/неактивное/
     * свёрнутое окно); hid_ticks остаётся счётчиком полётных тиков. */
    uint64_t hid_live_ticks;
    uint64_t hid_live_changes;
    uint64_t hid_live_log_tick;
    uint64_t rc_live_logged_pack;
    int last_frame_menu;
    int render_mode_valid;
    int last_render_menu;
    ui_screen last_render_screen;
    uint8_t last_render_modal;
    ui_build_stats ui_stats;
    uint32_t ui_requests;
    uint32_t esc_settings_applies; /* T-001: применений настроек ESC к миру */
    uint32_t ui_quits;
    uint32_t ui_overflows;
    int flight_active;
    int focus_lost;
    int quit_requested;
    int hid_ready;
    int hid_opened;
    int hid_synthetic;
    int hid_keyboard_backend;
    int hid_connected_flag;
    int hid_profile_loaded;
    /* T-144: калибровка по устройствам и блокировка управления. */
    int hid_cal_required;
    int hid_cal_valid;
    int hid_cal_blocked;
    int hid_cal_shared;
    int hid_cal_center_warn;
    int hid_cal_force_required;
    int hid_cal_state_logged;
    uint32_t hid_cal_blocked_ticks;
    uint32_t hid_cal_flight_blocked;
    char hid_cal_active_path[256];
    /* T-101: hot-plug HID и выбор устройства */
    app_hid_device_state hid_dev;
    int hid_hotplug_active;
    uint32_t hid_hotplug_events;
    uint32_t hid_hotplug_switches;
    int hid_hotplug_devices;
    int hid_hotplug_selected;
    int hid_hotplug_keyboard;
    int hid_hotplug_manual_kb;
    char hid_device_path[256];
    /* T-150: активный hot-plug-контроллер как единый источник имени/статуса. */
    char hid_active_name[128];
    int hid_active_present;
    int hid_link_connected;
    /* T-150: контекст авто-калибровки при блокировке выбора/старта. */
    int cal_auto_active;
    uint8_t cal_auto_action; /* 1 start, 2 resume, 3 load-only */
    uint32_t cal_auto_req;
    uint32_t cal_auto_level_id;
    uint32_t cal_auto_preset_id;
    uint32_t ui_fps_est;
    /* T-086: счётчики выбора/спавна/падений для e2e/GL-проверок */
    uint32_t flight_starts;
    uint32_t respawn_count;
    uint32_t crash_count;
    uint8_t was_crashed;
    /* T-212: force disarm на crash/respawn/restart; arm_lock до AUX low;
     * rearm_low_until — сценарии синтезируют AUX low после respawn. */
    uint8_t force_disarm_active;
    uint64_t rearm_low_until;
    /* указатель/фокус окна */
    uint8_t ptr_connected;
    int32_t ptr_x;
    int32_t ptr_y;
    uint8_t ptr_buttons;
    int8_t ptr_wheel;
    int window_focus;
    char level_path_storage[4096];
    char preset_path_storage[4096];
    /* путь пресета для первого автозапуска (в т.ч. внешнего racing-пресета) */
    char start_preset_path[4096];

    /* T-149: пошаговая реальная загрузка уровня (один этап на кадр). */
    app_load_progress load_progress;
    uint8_t load_need_level;
    uint8_t load_gl_ready;
    uint32_t load_level_id;
    uint32_t load_preset_id;
    uint32_t load_level_gpu_id;
    char load_level_path[4096];
    char load_preset_path[4096];
    uint8_t *load_bytes;
    size_t load_size;
    rr_level_gpu *load_level;
    cp_desc load_desc;
    mt_preset_video_link load_pvl;
    mt_vl_home load_home;
    fc_config load_fcfg;
    cp_world *load_world;

    /* T-098/T-114: графика/окно/OSD/HUD/VTX и live-применение настроек. */
    mt_app_window *win;
    mt_app_gl *gl;
    int rr_ready;
    int gl_ready_now;
    int vsync_eff;
    ui_gfx_settings applied_gfx;
    ui_vtx_settings applied_vtx;
    /* T-169: актуальный drawable-размер окна после live-применения разрешения. */
    int win_width;
    int win_height;
    int last_osd_visible;
    uint32_t osd_palette_state;
    uint32_t gfx_applied_rev;
    int gfx_preset_logged;
    int gfx_first_run;
    int gfx_gpu_tier;
    char gfx_gpu_vendor[128];
    char gfx_gpu_renderer[128];
    uint8_t applied_camera_profile;
    /* T-159: пользовательские FOV/tilt камеры (применяются к рендер-камере). */
    uint8_t applied_camera_fov_deg;
    uint8_t applied_camera_tilt_deg;
    int camera_controls_logged;
    uint32_t camera_manual_changes;
    float last_rr_cam_fov;
    float last_rr_cam_tilt;
    int applied_post_valid;
    uint8_t applied_post_enabled;
    uint8_t applied_post_passes;
    uint8_t applied_post_effects;
    uint8_t applied_vis_mode;
    float applied_vis_contrast;
    float applied_vis_presharp;
    uint8_t applied_quality;
    int applied_scale_pct;
    /* T-098 Q13: PID/рейты Betaflight (bf-версия), асинхронный MSP-запрос. */
    int bf_msp_requested;
    uint8_t bf_have_pid;
    uint8_t bf_have_rates;
    char bf_pid_str[48];
    char bf_rates_str[32];
    uint8_t bf_pid_raw[9];
    uint8_t bf_rc_rates[3];
    uint8_t bf_srates[3];
    uint8_t bf_msp_buf[1024];
    size_t bf_msp_len;
    int sim_minimized; /* T-147: headless-сценарий «окно свёрнуто» */
    /* T-151: лог полёта и Blackbox. */
    app_flight_log flog;
    /* T-182: ARM/DISARM-цикл и счётчики полётов журнала. */
    int flog_arm_prev;
    uint64_t flog_arm_tick;
    uint32_t flog_flights_started;
    uint32_t flog_flights_saved;
    uint32_t flog_flights_discarded;
    uint32_t bb_dumps;
    uint32_t bb_erases;
    int flog_was_menu;
} app_ctx;

static void app_hid_safe_rc(mt_rc_frame *rf);
static void app_hid_calibration_reload(app_ctx *ctx, int log_loaded);
static void app_fail_flight_start(app_ctx *ctx);
#ifdef MT_FC_BACKEND_BETAFLIGHT
static int app_flight_log_ensure_session(app_ctx *ctx);
#endif
static void app_flight_log_fill_row(const app_ctx *ctx, uint64_t t_ms,
                                    app_flight_log_row *row);
static void app_flight_log_begin_flight(app_ctx *ctx);
static int app_flight_log_end_active(app_ctx *ctx, const char *reason, int restart_mode);
static void app_flight_log_on_tick(app_ctx *ctx);
static void app_reset_flight(app_ctx *ctx);
static int app_esc_apply_world(app_ctx *ctx, cp_world *w, const char *preset_path);
#ifdef MT_FC_BACKEND_BETAFLIGHT
static void app_drone_id_for_path(app_ctx *ctx, const char *preset_path, char *out, size_t cap);
#endif
static void app_esc_sync_engine(app_ctx *ctx);
static void app_esc_sync_ui(app_ctx *ctx, uint8_t notice);
static void app_sync_flight_log_from_ui(app_ctx *ctx);
static int app_audio_ui_sync(app_ctx *ctx, int force_save);
/* T-212: сценарии удерживают AUX low окно после crash/respawn, чтобы
 * arm_lock снялся и произошёл явный новый ARM (AUX low->high). */
static int app_arm_forced_low(const app_ctx *ctx) {
    return ctx && ctx->force_disarm_active && ctx->sim.fc_tick < ctx->rearm_low_until;
}

/* T-148: «пользователь в меню» — любой экран кроме FLIGHT, а также открытая
 * модалка поверх экрана. В меню полностью отключаются рендер сцены уровня и
 * полётный тик/управление (UI/меню остаются работоспособны). */
static int app_menu_active(const app_ctx *ctx) {
    if (!ctx || !ctx->ui || !ctx->ui_ready)
        return 0;
    if (ctx->load_progress.active)
        return 1;
    if (ctx->uist.screen != UI_SCREEN_FLIGHT)
        return 1;
    if (ctx->uist.modal != (uint8_t)UI_MODAL_NONE)
        return 1;
    if ((ctx->uist.flags & UI_STATE_FLAG_MODAL_OPEN) != 0u)
        return 1;
    return 0;
}

static void app_log_render_mode(app_ctx *ctx, int in_menu, int frame_no) {
    ui_screen scr = ctx->uist.screen;
    uint8_t modal = ctx->uist.modal;
    if (ctx->render_mode_valid && ctx->last_render_menu == in_menu &&
        (!in_menu || (ctx->last_render_screen == scr && ctx->last_render_modal == modal)))
        return;
    ctx->render_mode_valid = 1;
    ctx->last_render_menu = in_menu;
    ctx->last_render_screen = scr;
    ctx->last_render_modal = modal;
    printf("mt_app: RENDER_MODE scene=%d menu=%d screen=%s modal=%u frame=%d\n",
           in_menu ? 0 : 1, in_menu ? 1 : 0, ui_screen_id(scr), (unsigned)modal, frame_no);
}

/* ------------------------------------------------------------- utilities */

static void err_msg(const char *tag, const char *fmt, ...) {
    va_list ap;
    fprintf(stderr, "error: %s: ", tag);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

static int f32_finite(float v) {
    uint32_t u;
    memcpy(&u, &v, sizeof(u));
    return (u & 0x7F800000u) != 0x7F800000u;
}

static int vec3_finite(mt_vec3 v) {
    return f32_finite(v.x) && f32_finite(v.y) && f32_finite(v.z);
}

static int quat_finite(mt_quat q) {
    return f32_finite(q.x) && f32_finite(q.y) && f32_finite(q.z) && f32_finite(q.w);
}

static int parse_int_arg(const char *s, int lo, int hi, int *out) {
    char *end = NULL;
    long v;
    if (!s || !*s || !out)
        return 0;
    v = strtol(s, &end, 10);
    if (end == s || *end != '\0')
        return 0;
    if (v < (long)lo || v > (long)hi)
        return 0;
    *out = (int)v;
    return 1;
}

static uint8_t *slurp_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    size_t rd;
    if (!f)
        return NULL;
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return NULL;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return NULL;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return NULL;
    }
    buf = (uint8_t *)malloc((size_t)sz + 1u);
    if (!buf) {
        fclose(f);
        return NULL;
    }
    rd = fread(buf, 1u, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) {
        free(buf);
        return NULL;
    }
    buf[sz] = 0u;
    if (out_len)
        *out_len = (size_t)sz;
    return buf;
}

static int file_exists(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

/* ------------------------------------------------------ T-098: settings glue */

static void app_update_drone_info(app_ctx *ctx) {
    ui_drone_info info;
    double mass_g;
    const char *tw = "";
    if (!ctx->ui || !ctx->ui_ready)
        return;
    memset(&info, 0, sizeof(info));
    {
        int dbm = (int)(ctx->scene.pvl.tx_power_dbm + 0.5f);
        if (dbm < 23)
            dbm = 23;
        if (dbm > 30)
            dbm = 30;
        if (dbm != 23 && dbm != 27 && dbm != 30) {
            if (dbm < 25)
                dbm = 23;
            else if (dbm < 29)
                dbm = 27;
            else
                dbm = 30;
        }
        info.vtx_preset_dbm = (uint8_t)dbm;
    }
    snprintf(info.antenna, sizeof(info.antenna), "RHCP %.0f dBi",
             (double)ctx->scene.pvl.tx_gain_dbi);
    snprintf(info.frequency, sizeof(info.frequency), "%.0f MHz", (double)ctx->scene.pvl.freq_mhz);
    mass_g = ((double)ctx->desc.body.dry_mass_kg + (double)ctx->desc.body.battery_mass_kg) * 1000.0;
    if (ctx->presets.count > 0) {
        int pi = (ctx->uist.drone_preset_id < (uint32_t)ctx->presets.count)
                     ? (int)ctx->uist.drone_preset_id
                     : 0;
        const char *pid = ctx->presets.items[pi].id;
        if (strcmp(pid, "drone_3_cinewhoop") == 0)
            tw = " · ≈5.6";
        else if (strcmp(pid, "drone_5_freestyle") == 0)
            tw = " · 9.3";
        else if (strcmp(pid, "drone_7_longrange") == 0)
            tw = " · ≈5.2";
        else if (strcmp(pid, "drone_tinywhoop_75") == 0)
            tw = " · ≈4.5";
    } else if (ctx->uist.drone_preset_id == 0u)
        tw = " · ≈5.6";
    else if (ctx->uist.drone_preset_id == 1u)
        tw = " · 9.3";
    else if (ctx->uist.drone_preset_id == 2u)
        tw = " · ≈5.2";
    snprintf(info.mass_tw, sizeof(info.mass_tw), "%.0f g%s", mass_g, tw);
    info.has_info = 1u;
    if (ctx->bf_have_pid) {
        int n = snprintf(info.pid_rates, sizeof(info.pid_rates), "%u/%u/%u,%u/%u/%u,%u/%u/%u",
                         (unsigned)ctx->bf_pid_raw[0], (unsigned)ctx->bf_pid_raw[1],
                         (unsigned)ctx->bf_pid_raw[2], (unsigned)ctx->bf_pid_raw[3],
                         (unsigned)ctx->bf_pid_raw[4], (unsigned)ctx->bf_pid_raw[5],
                         (unsigned)ctx->bf_pid_raw[6], (unsigned)ctx->bf_pid_raw[7],
                         (unsigned)ctx->bf_pid_raw[8]);
        if (n > 0 && (size_t)n < sizeof(info.pid_rates) && ctx->bf_have_rates) {
            snprintf(info.pid_rates + n, sizeof(info.pid_rates) - (size_t)n, ";%u/%u/%u;%u/%u/%u",
                     (unsigned)ctx->bf_rc_rates[0], (unsigned)ctx->bf_rc_rates[1],
                     (unsigned)ctx->bf_rc_rates[2], (unsigned)ctx->bf_srates[0],
                     (unsigned)ctx->bf_srates[1], (unsigned)ctx->bf_srates[2]);
        }
        info.pid_valid = 1u;
    }
    ui_drone_info_set(ctx->ui, &info);
}

static void app_apply_vtx_power(app_ctx *ctx) {
    ui_vtx_settings vx;
    if (ctx->ui && ctx->ui_ready) {
        ui_vtx_get(ctx->ui, &vx);
        ctx->settings.vtx = vx;
        ctx->applied_vtx = vx;
        ctx->scene.vl_cfg.link.tx_power_dbm = (float)vx.vtx_power_dbm;
        /* T-186: настройка «VTX SNR (дБ)» задаёт постоянный SNR (snr_fixed=1). */
        mt_vl_set_fixed_snr(&ctx->scene.vl_cfg, (float)vx.vtx_snr_db);
        if (ctx->scene.vl_cfg.snr_fixed)
            ctx->last_snr_db = ctx->scene.vl_cfg.snr_fixed_db;
    } else {
        ctx->scene.vl_cfg.link.tx_power_dbm = ctx->scene.pvl.tx_power_dbm;
    }
}

/* T-186: значения UI_VTX_SNR_* должны совпадать с MT_VL_SNR_FIXED_* видеотракта. */
_Static_assert(UI_VTX_SNR_DEFAULT == 40, "T-186: UI VTX SNR default must match video_link 40 dB");
_Static_assert(UI_VTX_SNR_MIN == -10, "T-186: UI VTX SNR min must match video_link -10 dB");
_Static_assert(UI_VTX_SNR_MAX == 60, "T-186: UI VTX SNR max must match video_link 60 dB");
_Static_assert(UI_VTX_SNR_STEP == 1, "T-186: UI VTX SNR step must match video_link 1 dB");

static uint32_t app_scale_rgba_alpha(uint32_t rgba, uint32_t pct) {
    uint32_t a = (rgba >> 24) & 0xffu;
    uint32_t na = (a * pct) / 80u;
    if (na > 255u)
        na = 255u;
    return (rgba & 0x00ffffffu) | (na << 24);
}

static void app_apply_osd_palette(app_ctx *ctx) {
    uint32_t pct = (uint32_t)ctx->applied_gfx.osd_alpha_pct;
    if (pct > 100u)
        pct = 100u;
    rr_osd_set_palette(app_scale_rgba_alpha(0xFFFAF5F2u, pct),
                       app_scale_rgba_alpha(0xE6140E0Bu, pct),
                       app_scale_rgba_alpha(0xB3BDA79Au, pct));
}

#ifdef MT_FC_BACKEND_BETAFLIGHT
static size_t app_msp_v1_req(uint8_t cmd, uint8_t out[6]) {
    out[0] = '$';
    out[1] = 'M';
    out[2] = '<';
    out[3] = 0u;
    out[4] = cmd;
    out[5] = (uint8_t)(cmd & 0xffu);
    return 6u;
}
#endif

static void app_bf_request_info(app_ctx *ctx) {
#ifdef MT_FC_BACKEND_BETAFLIGHT
    /* T-147: при запущенном мосте VCP принадлежит Configurator'у; не
     * подмешиваем служебные MSP_PID/MSP_RC_TUNING в его поток. */
    if (ctx && ctx->bf_bridge && app_bf_bridge_is_running(ctx->bf_bridge))
        return;
#endif
    ctx->bf_have_pid = 0u;
    ctx->bf_have_rates = 0u;
    ctx->bf_pid_str[0] = '\0';
    ctx->bf_rates_str[0] = '\0';
    ctx->bf_msp_len = 0u;
    ctx->bf_msp_requested = 0;
#ifdef MT_FC_BACKEND_BETAFLIGHT
    if (ctx->sim.fc) {
        uint8_t req[6];
        (void)fc_msp_rx(ctx->sim.fc, req, app_msp_v1_req(112u, req)); /* MSP_PID */
        (void)fc_msp_rx(ctx->sim.fc, req, app_msp_v1_req(111u, req)); /* MSP_RC_TUNING */
        ctx->bf_msp_requested = 1;
    }
#else
    (void)ctx;
#endif
}

static void app_bf_poll_info(app_ctx *ctx) {
#ifdef MT_FC_BACKEND_BETAFLIGHT
    size_t pos = 0u;
    int changed = 0;
    if (ctx->bf_bridge && app_bf_bridge_is_running(ctx->bf_bridge))
        return;
    if (!ctx->bf_msp_requested || !ctx->sim.fc)
        return;
    for (;;) {
        size_t got;
        if (ctx->bf_msp_len >= sizeof(ctx->bf_msp_buf))
            break;
        got = fc_msp_poll(ctx->sim.fc, ctx->bf_msp_buf + ctx->bf_msp_len,
                          sizeof(ctx->bf_msp_buf) - ctx->bf_msp_len);
        if (got == 0u)
            break;
        ctx->bf_msp_len += got;
    }
    while (pos + 6u <= ctx->bf_msp_len) {
        const uint8_t *f = ctx->bf_msp_buf + pos;
        size_t plen, flen, k;
        uint8_t crc = 0u;
        if (f[0] != '$' || f[1] != 'M' || (f[2] != '>' && f[2] != '!')) {
            pos++;
            continue;
        }
        plen = (size_t)f[3];
        flen = 6u + plen;
        if (pos + flen > ctx->bf_msp_len)
            break;
        for (k = 3u; k < 5u + plen; k++)
            crc ^= f[k];
        if (f[2] != '>' || crc != f[5u + plen]) {
            pos += flen;
            continue;
        }
        if (f[4] == 112u && plen >= 9u) {
            int i;
            for (i = 0; i < 9; i++)
                ctx->bf_pid_raw[i] = f[5u + (size_t)i];
            ctx->bf_have_pid = 1u;
            changed = 1;
        } else if (f[4] == 111u && plen >= 14u) {
            ctx->bf_rc_rates[0] = f[5u + 0u];
            ctx->bf_rc_rates[1] = f[5u + 12u];
            ctx->bf_rc_rates[2] = f[5u + 11u];
            ctx->bf_srates[0] = f[5u + 2u];
            ctx->bf_srates[1] = f[5u + 3u];
            ctx->bf_srates[2] = f[5u + 4u];
            ctx->bf_have_rates = 1u;
            changed = 1;
        }
        pos += flen;
    }
    if (pos > 0u) {
        memmove(ctx->bf_msp_buf, ctx->bf_msp_buf + pos, ctx->bf_msp_len - pos);
        ctx->bf_msp_len -= pos;
    }
    if (changed) {
        if (ctx->bf_have_pid) {
            snprintf(ctx->bf_pid_str, sizeof(ctx->bf_pid_str), "%u/%u/%u,%u/%u/%u,%u/%u/%u",
                     (unsigned)ctx->bf_pid_raw[0], (unsigned)ctx->bf_pid_raw[1],
                     (unsigned)ctx->bf_pid_raw[2], (unsigned)ctx->bf_pid_raw[3],
                     (unsigned)ctx->bf_pid_raw[4], (unsigned)ctx->bf_pid_raw[5],
                     (unsigned)ctx->bf_pid_raw[6], (unsigned)ctx->bf_pid_raw[7],
                     (unsigned)ctx->bf_pid_raw[8]);
        }
        if (ctx->bf_have_rates) {
            snprintf(ctx->bf_rates_str, sizeof(ctx->bf_rates_str), "%u/%u/%u,%u/%u/%u",
                     (unsigned)ctx->bf_rc_rates[0], (unsigned)ctx->bf_rc_rates[1],
                     (unsigned)ctx->bf_rc_rates[2], (unsigned)ctx->bf_srates[0],
                     (unsigned)ctx->bf_srates[1], (unsigned)ctx->bf_srates[2]);
        }
        app_update_drone_info(ctx);
        if (ctx->bf_have_pid && ctx->bf_have_rates)
            printf("mt_app: BF_PID pids=%s rates=%s\n", ctx->bf_pid_str, ctx->bf_rates_str);
    }
#else
    (void)ctx;
#endif
}

/* T-148/T-147: в меню/фоне, когда sim_step_tick/fc_step не идут (загрузка,
 * пауза, MAIN/LEVELS/SETTINGS/OSD-меню и т.п.), обслуживаем только служебный
 * MSP-запрос UI (PID/рейты для вкладки «Дрон/VTX») через fc_msp_service():
 * без полётного тика, HID, физики и рендера сцены. */
static void app_bf_service_ui_msp(app_ctx *ctx) {
#ifdef MT_FC_BACKEND_BETAFLIGHT
    if (!ctx || !ctx->sim.fc || !ctx->bf_msp_requested)
        return;
    if (ctx->bf_have_pid && ctx->bf_have_rates)
        return;
    if (ctx->bf_bridge && app_bf_bridge_is_running(ctx->bf_bridge))
        return;
    if (fc_msp_service(ctx->sim.fc))
        ctx->sim.fcout.status_flags |= FC_STATUS_REBOOT_REQUIRED;
#else
    (void)ctx;
#endif
}

#ifdef MT_FC_BACKEND_BETAFLIGHT
/* T-147/T-162: NVM BF Configurator — betaflight_eeprom.bin в каталоге
 * исполняемого файла (mt_app.exe), а не в текущем рабочем каталоге:
 * настройки Configurator переживают перезапуск приложения независимо от CWD.
 * Запись атомарная: .tmp + flush/close -> rename/MoveFileEx(REPLACE_EXISTING).
 * Отсутствующий/повреждённый файл не роняет приложение: loadEEPROM() в
 * host-HAL проверяет magic/CRC и при ошибке поднимает дефолты, а следующее
 * сохранение перезаписывает файл. Отключается --no-save и headless без
 * явного --settings. */
#define APP_BF_NVM_FILE "betaflight_eeprom.bin"
#define APP_BF_OSD_FONT_FILE "betaflight_osd_font.bin"
static char g_bf_nvm_path[1200];
static char g_bf_osd_path[1200];
static int g_bf_nvm_enabled;


static int app_bf_nvm_derive_path_named(char *out, size_t cap, const char *file) {
    char dir[1000];
    if (!out || cap == 0u || !file)
        return 0;
    if (!app_paths_exe_dir(dir, sizeof(dir)))
        return 0;
    return app_paths_join(out, cap, dir, file);
}

static int app_bf_nvm_derive_path(char *out, size_t cap) {
    return app_bf_nvm_derive_path_named(out, cap, APP_BF_NVM_FILE);
}

static int app_bf_nvm_load_cb(void *user, uint8_t *out, size_t cap, size_t *out_len) {
    FILE *f;
    size_t n;
    (void)user;
    if (!g_bf_nvm_enabled || !g_bf_nvm_path[0] || !out || !out_len || cap == 0u)
        return 0;
    f = fopen(g_bf_nvm_path, "rb");
    if (!f)
        return 0;
    n = fread(out, 1u, cap, f);
    if (ferror(f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    if (n == 0u)
        return 0;
    *out_len = n;
    printf("mt_app: BF_NVM_LOAD path=%s bytes=%u\n", g_bf_nvm_path, (unsigned)n);
    return 1;
}

static int app_bf_nvm_store_cb(void *user, const uint8_t *data, size_t len) {
    char tmp[1300];
    FILE *f;
    int ok = 0;
    (void)user;
    if (!g_bf_nvm_enabled || !g_bf_nvm_path[0] || !data || len == 0u)
        return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", g_bf_nvm_path) >= (int)sizeof(tmp))
        return -1;
    f = fopen(tmp, "wb");
    if (f) {
        const int wrote = (fwrite(data, 1u, len, f) == len);
        const int flushed = (fflush(f) == 0);
        const int closed = (fclose(f) == 0);
        if (wrote && flushed && closed) {
#ifdef _WIN32
            ok = MoveFileExA(tmp, g_bf_nvm_path,
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                     ? 1
                     : 0;
#else
            ok = (rename(tmp, g_bf_nvm_path) == 0) ? 1 : 0;
#endif
        }
    }
    if (!ok)
        (void)remove(tmp);
    printf("mt_app: BF_NVM_SAVED path=%s bytes=%u ok=%d\n", g_bf_nvm_path, (unsigned)len,
           ok);
    return ok ? 0 : -1;
}

/* T-164: NVM виртуального MAX7456 (шрифт OSD) — отдельный файл рядом с exe:
 * Configurator загружает глифы через MSP_OSD_CHAR_WRITE без MSP_EEPROM_WRITE,
 * поэтому шрифт сохраняется при изменении NVM и переживает reboot/restart. */
static int app_bf_osd_load_cb(void *user, uint8_t *out, size_t cap, size_t *out_len) {
    FILE *f;
    size_t n;
    (void)user;
    if (!g_bf_nvm_enabled || !g_bf_osd_path[0] || !out || !out_len || cap == 0u)
        return 0;
    f = fopen(g_bf_osd_path, "rb");
    if (!f)
        return 0;
    n = fread(out, 1u, cap, f);
    if (ferror(f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    if (n == 0u)
        return 0;
    *out_len = n;
    printf("mt_app: BF_OSD_FONT_LOAD path=%s bytes=%u\n", g_bf_osd_path, (unsigned)n);
    return 1;
}

static int app_bf_osd_store_cb(void *user, const uint8_t *data, size_t len) {
    char tmp[1300];
    FILE *f;
    int ok = 0;
    (void)user;
    if (!g_bf_nvm_enabled || !g_bf_osd_path[0] || !data || len == 0u)
        return -1;
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", g_bf_osd_path) >= (int)sizeof(tmp))
        return -1;
    f = fopen(tmp, "wb");
    if (f) {
        const int wrote = (fwrite(data, 1u, len, f) == len);
        const int flushed = (fflush(f) == 0);
        const int closed = (fclose(f) == 0);
        if (wrote && flushed && closed) {
#ifdef _WIN32
            ok = MoveFileExA(tmp, g_bf_osd_path,
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                     ? 1
                     : 0;
#else
            ok = (rename(tmp, g_bf_osd_path) == 0) ? 1 : 0;
#endif
        }
    }
    if (!ok)
        (void)remove(tmp);
    printf("mt_app: BF_OSD_FONT_SAVED path=%s bytes=%u ok=%d\n", g_bf_osd_path,
           (unsigned)len, ok);
    return ok ? 0 : -1;
}

static void app_bf_nvm_configure(const app_options *o) {
    fc_nvm_backend nb;
    const int disabled = (o->no_save || (o->headless && !o->settings_explicit)) ? 1 : 0;
    g_bf_nvm_path[0] = '\0';
    g_bf_osd_path[0] = '\0';
    g_bf_nvm_enabled = 0;
    memset(&nb, 0, sizeof(nb));
    if (!disabled && app_bf_nvm_derive_path(g_bf_nvm_path, sizeof(g_bf_nvm_path))) {
        g_bf_nvm_enabled = 1;
        (void)app_bf_nvm_derive_path_named(g_bf_osd_path, sizeof(g_bf_osd_path),
                                           APP_BF_OSD_FONT_FILE);
        nb.user = NULL;
        nb.load = app_bf_nvm_load_cb;
        nb.store = app_bf_nvm_store_cb;
        nb.load_osd = app_bf_osd_load_cb;
        nb.store_osd = app_bf_osd_store_cb;
        fc_nvm_set_backend(&nb);
        printf("mt_app: BF_NVM path=%s enabled=1\n", g_bf_nvm_path);
    } else {
        fc_nvm_set_backend(NULL);
        printf("mt_app: BF_NVM enabled=0\n");
    }
}
#endif

static int app_vis_has_contrast(int mode) {
    return mode == (int)APP_VIS_CONTRAST || mode == (int)APP_VIS_CONTRAST_PRESHARP;
}

static int app_vis_has_presharp(int mode) {
    return mode == (int)APP_VIS_PRESHARP || mode == (int)APP_VIS_CONTRAST_PRESHARP;
}

static void app_gfx_compute_visibility(app_ctx *ctx, const ui_gfx_settings *g, int with_cli) {
    app_options *o = &ctx->opt;
    int mode = (int)(g->vis_mode % UI_GFX_VIS_COUNT);
    double contrast = (double)g->vis_contrast;
    double presharp = (double)g->vis_presharp;
    if (with_cli) {
        if (o->visibility_mode_set)
            mode = (int)o->visibility_mode;
        if (o->visibility_strength_set) {
            if (app_vis_has_contrast(mode) && !o->visibility_contrast_set)
                contrast = o->visibility_strength;
            if (app_vis_has_presharp(mode) && !o->visibility_presharp_set)
                presharp = o->visibility_strength;
        }
        if (o->visibility_contrast_set)
            contrast = o->visibility_contrast_strength;
        if (o->visibility_presharp_set)
            presharp = o->visibility_presharp_strength;
    }
    o->visibility_mode = (app_visibility_mode)mode;
    o->visibility_contrast_strength = contrast;
    o->visibility_presharp_strength = presharp;
}

/* T-252: прицел-крестик (настройка вкладки «Интерфейс», независима от HUD).
 * Рисуется только в полёте; в меню/паузе режим OFF, чтобы состояние рендера
 * не влияло на UI-only и тестовые кадры. */
static void app_apply_crosshair(app_ctx *ctx, int in_menu) {
    rr__crosshair_controls cc;
    uint8_t mode;
    if (!ctx || !ctx->rr_ready || !ctx->gl_ready_now)
        return;
    mode = ctx->applied_gfx.crosshair_mode;
    if (mode >= UI_GFX_CROSSHAIR_COUNT || in_menu)
        mode = (uint8_t)UI_GFX_CROSSHAIR_OFF;
    memset(&cc, 0, sizeof(cc));
    cc.struct_size = (uint32_t)sizeof(cc);
    cc.mode = mode;
    cc.color = UI_GFX_CROSSHAIR_UI_RGBA;
    if (rr__core_crosshair_set(&cc) != RR_OK)
        err_msg("MT-E-RENDER", "crosshair controls rejected: %s", rr_last_error());
}

static void app_apply_camera_profile(app_ctx *ctx, uint8_t profile) {
    static const mt_cam_profile_id ids[5] = {
        MT_CAM_PROFILE_P1_RATEL2, MT_CAM_PROFILE_P2_PREDATOR5_M8,
        MT_CAM_PROFILE_P3_PHOENIX2_SP_V3_43, MT_CAM_PROFILE_P4_TOOTHLESS2_43,
        MT_CAM_PROFILE_P5_ANT};
    const mt_cam_profile_info *info;
    uint8_t idx = (uint8_t)(profile % 5u);
    if (ctx->applied_camera_profile == idx) {
        (void)mt_cam_profile_fill(ids[idx], &ctx->scene.lens);
        return;
    }
    if (mt_cam_profile_fill(ids[idx], &ctx->scene.lens) == MT_OK) {
        ctx->applied_camera_profile = idx;
        info = mt_cam_profile_get_info(ids[idx]);
        printf("mt_app: CAMERA_PROFILE index=%u id=%s hfov=%.2f vfov=%.2f k1=%.4f k2=%.4f\n",
               (unsigned)idx, info ? info->id_str : "?", (double)ctx->scene.lens.hfov_eff_deg,
               (double)ctx->scene.lens.vfov_eff_deg, (double)ctx->scene.lens.k1,
               (double)ctx->scene.lens.k2);
    }
}

/* T-159: пользовательский FOV (горизонтальный, град.) с клампом. */
static uint8_t app_camera_fov_eff(const app_ctx *ctx) {
    int v = (int)ctx->applied_gfx.camera_fov_deg;
    if (v < (int)UI_GFX_CAM_FOV_MIN || v > (int)UI_GFX_CAM_FOV_MAX)
        v = (int)UI_GFX_CAM_FOV_DEFAULT;
    return (uint8_t)v;
}

static uint8_t app_camera_tilt_eff(const app_ctx *ctx) {
    int v = (int)ctx->applied_gfx.camera_tilt_deg;
    if (v < (int)UI_GFX_CAM_TILT_MIN || v > (int)UI_GFX_CAM_TILT_MAX)
        v = (int)UI_GFX_CAM_TILT_DEFAULT;
    return (uint8_t)v;
}

/* T-159: применяет FOV/tilt из настроек к рендер-камере/UI. FOV переопределяет
 * hfov профиля линзы в build_frame (дисторсия k1/k2 сохраняется), tilt пишется
 * в scene.rig.tilt_deg (view-матрица и rr_camera.cam_tilt_deg). */
static void app_apply_camera_controls(app_ctx *ctx, const ui_gfx_settings *g) {
    uint8_t fov;
    uint8_t tilt;
    if (!ctx || !g)
        return;
    ctx->applied_gfx.camera_fov_deg = g->camera_fov_deg;
    ctx->applied_gfx.camera_tilt_deg = g->camera_tilt_deg;
    ui_gfx_clamp(&ctx->applied_gfx);
    fov = app_camera_fov_eff(ctx);
    tilt = app_camera_tilt_eff(ctx);
    ctx->scene.rig.tilt_deg = (float)tilt;
    if (ctx->ui && ctx->ui_ready)
        ui_camera_state_set(ctx->ui, fov, tilt);
    if (!ctx->camera_controls_logged || fov != ctx->applied_camera_fov_deg ||
        tilt != ctx->applied_camera_tilt_deg) {
        ctx->applied_camera_fov_deg = fov;
        ctx->applied_camera_tilt_deg = tilt;
        ctx->camera_controls_logged = 1;
        printf("mt_app: CAMERA_APPLY fov=%u tilt=%u\n", (unsigned)fov, (unsigned)tilt);
    }
}

static void app_gfx_apply_render(app_ctx *ctx) {
    const ui_gfx_settings *g = &ctx->applied_gfx;
    /* T-240: quality — legacy, to remove; приложение всегда работает с HIGH
     * (полная маска эффектов, включая motion blur/rolling shutter). */
    ctx->scene.vl_cfg.feature_mask = mt_post_feature_mask(MT_POST_HIGH);
    ctx->opt.quality_current = 2u;
    /* T-242: линзовая виньетка post_optics масштабируется отдельной
     * настройкой fx_lens_vignette_pct (0..300 % -> 0..3.0; базовая HIGH 0.30
     * * scale, clamp 0..1); аналоговая виньетка VTX идёт через
     * mt_vl_post_strength из fx_vignette_pct. */
    rr__core_post_lens_vignette_scale_set(
        (float)g->fx_pct[UI_GFX_FX_LENS_VIGNETTE_IDX] * 0.01f);
    if (!ctx->rr_ready || !ctx->gl_ready_now)
        return;
    {
        rr__post_controls pc;
        rr_status st;
        memset(&pc, 0, sizeof(pc));
        pc.struct_size = (uint32_t)sizeof(pc);
        pc.enabled = g->post_enabled ? 1u : 0u;
        pc.passes = (uint32_t)(g->post_passes & UI_GFX_POST_PASS_ALL);
        pc.effects = (uint32_t)(g->post_effects & UI_GFX_POST_FX_ALL);
        st = rr__core_post_controls_set(&pc);
        if (st != RR_OK)
            err_msg("MT-E-RENDER", "post controls rejected: %s", rr_last_error());
        ctx->applied_post_enabled = pc.enabled;
        ctx->applied_post_passes = (uint8_t)pc.passes;
        ctx->applied_post_effects = (uint8_t)pc.effects;
        ctx->applied_post_valid = 1;
    }
    {
        rr__visibility_controls vc;
        rr_status st;
        uint8_t mode = (uint8_t)ctx->opt.visibility_mode;
        memset(&vc, 0, sizeof(vc));
        vc.struct_size = (uint32_t)sizeof(vc);
        vc.enabled = (mode != (uint8_t)APP_VIS_OFF) ? 1u : 0u;
        vc.contrast_strength =
            app_vis_has_contrast(mode) ? (float)ctx->opt.visibility_contrast_strength : 0.0f;
        vc.presharp_strength =
            app_vis_has_presharp(mode) ? (float)ctx->opt.visibility_presharp_strength : 0.0f;
        st = rr__core_visibility_controls_set(&vc);
        if (st != RR_OK)
            err_msg("MT-E-RENDER", "visibility controls rejected: %s", rr_last_error());
        ctx->applied_vis_mode = mode;
        ctx->applied_vis_contrast = vc.contrast_strength;
        ctx->applied_vis_presharp = vc.presharp_strength;
    }
    {
        rr_status st = rr__core_graphics_apply(RR_QUALITY_HIGH,
                                               (int32_t)ctx->opt.internal_scale_pct);
        if (st != RR_OK)
            err_msg("MT-E-RENDER", "graphics apply rejected: %s", rr_last_error());
        ctx->applied_quality = 2u; /* T-240: legacy quality fixed high */
        ctx->applied_scale_pct = ctx->opt.internal_scale_pct;
    }
}

static void app_gfx_log_applied(app_ctx *ctx, const char *reason) {
    const ui_gfx_settings *g = &ctx->applied_gfx;
    int rw = 1280, rh = 720;
    (void)ui_gfx_resolution_get(g->resolution_idx, &rw, &rh);
    printf("mt_app: GFX_APPLIED reason=%s preset=%s base=%s custom=%d scale=%d quality=%s "
           "post=%u passes=%u effects=%u visibility=%s vis_contrast=%.3f vis_presharp=%.3f "
           "window_mode=%s res=%dx%d vsync=%d hud=%u osd=%u osd_mode=%s hud_scale=%u "
           "osd_alpha=%u camera=%u camera_fov=%u camera_tilt=%u\n",
           reason ? reason : "-", ui_gfx_preset_name(g->preset),
           ui_gfx_preset_name(g->base_preset < 7u ? g->base_preset : 0u),
           g->preset == UI_GFX_PRESET_CUSTOM ? 1 : 0, ctx->opt.internal_scale_pct,
           ui_gfx_quality_name(g->quality), (unsigned)g->post_enabled,
           (unsigned)(g->post_passes & UI_GFX_POST_PASS_ALL),
           (unsigned)(g->post_effects & UI_GFX_POST_FX_ALL),
           ui_gfx_vis_mode_name((uint8_t)ctx->opt.visibility_mode),
           (double)ctx->opt.visibility_contrast_strength,
           (double)ctx->opt.visibility_presharp_strength, ui_gfx_window_mode_name(g->window_mode),
           rw, rh, g->vsync ? 1 : 0, (unsigned)g->hud, (unsigned)g->osd,
           g->osd_readable ? "readable" : "realistic", (unsigned)g->hud_scale_pct,
           (unsigned)g->osd_alpha_pct, (unsigned)g->camera_profile, (unsigned)g->camera_fov_deg,
           (unsigned)g->camera_tilt_deg);
}

static void app_gfx_log_notes(app_ctx *ctx) {
    const char *keys[8];
    const ui_gfx_settings *g = &ctx->applied_gfx;
    int n;
    int i;
    n = ui_gfx_note_keys(g, (uint8_t)ctx->gfx_gpu_tier, ctx->gfx_first_run, keys, 8);
    for (i = 0; i < n; i++)
        printf("mt_app: GFX_NOTE key=%s\n", keys[i]);
    if (ctx->gfx_first_run) {
        printf("mt_app: GFX_FIRST_RUN preset=%s hint=1\n", ui_gfx_preset_name(g->preset));
        printf("mt_app: GFX_TIP key=%s\n", ui_gfx_preset_tip_key(g->preset));
    }
    if (g->preset == UI_GFX_PRESET_CUSTOM)
        printf("mt_app: GFX_CUSTOM base=%s\n",
               ui_gfx_preset_name(g->base_preset < 7u ? g->base_preset : 0u));
    if (g->preset >= 4u && g->preset < 7u)
        printf("mt_app: GFX_WARNING preset=%s gpu=%s manual=1\n", ui_gfx_preset_name(g->preset),
               app_graphics_gpu_tier_name(ctx->gfx_gpu_tier));
}

/* T-169: немедленно применить разрешение/режим окна из настроек к живому
 * окну и render target (viewport/UI/OSD/HUD пересчитываются по drawable).
 * В headless окна нет — состояние фиксируется в логе без изменения размеров
 * детерминированного кадра. */
static int app_apply_window_settings(app_ctx *ctx, const ui_gfx_settings *g) {
    int rw = 1280;
    int rh = 720;
    int dw = 0;
    int dh = 0;
    int mode_i = 0;
    mt_app_window_mode mode;
    mt_status st;
    if (!ctx || !g)
        return 0;
    if (app_graphics_window_params(g, &rw, &rh, &mode_i) != 0)
        return 0;
    mode = (mt_app_window_mode)(mode_i % (int)UI_GFX_WINDOW_COUNT);
    if (ctx->opt.headless || !ctx->win) {
        printf("mt_app: WINDOW_APPLY mode=%s requested=%dx%d applied=0 reason=%s\n",
               mt_app_window_mode_name(mode), rw, rh,
               ctx->opt.headless ? "headless" : "no-window");
        return 0;
    }
    st = mt_app_window_apply(ctx->win, rw, rh, mode);
    if (st != MT_OK) {
        err_msg("MT-E-RENDER", "window apply failed (%s %dx%d): %s",
                mt_app_window_mode_name(mode), rw, rh, mt_app_window_error());
        printf("mt_app: WINDOW_APPLY mode=%s requested=%dx%d applied=0 reason=error\n",
               mt_app_window_mode_name(mode), rw, rh);
        return 0;
    }
    ctx->opt.window_mode = mode;
    mt_app_window_drawable_size(ctx->win, &dw, &dh);
    if (dw <= 0 || dh <= 0) {
        dw = rw;
        dh = rh;
    }
    ctx->opt.width = dw;
    ctx->opt.height = dh;
    ctx->win_width = dw;
    ctx->win_height = dh;
    if (ctx->rr_ready && ctx->gl_ready_now) {
        st = rr_resize(dw, dh);
        if (st != MT_OK)
            err_msg("MT-E-RENDER", "rr_resize %dx%d after window apply failed: %s (%s)", dw, dh,
                    rr_status_string((rr_status)st), rr_last_error());
    }
    printf("mt_app: WINDOW_APPLY mode=%s requested=%dx%d drawable=%dx%d applied=1\n",
           mt_app_window_mode_name(mode), rw, rh, dw, dh);
    return 1;
}

/* T-255: зеркало UI -> app_audio + автосохранение settings_audio.json.
 * Настройки звука независимы от пресетов графики и не сбрасываются ими. */
static int app_audio_ui_sync(app_ctx *ctx, int force_save) {
    ui_audio_settings ua;
    char aerr[160];
    int changed;
    int saved = -1;
    if (!ctx || !ctx->ui)
        return 0;
    ui_audio_get(ctx->ui, &ua);
    changed = app_audio_set(&ctx->settings.audio, &ua);
    if ((changed || force_save) && !ctx->settings.disabled) {
        aerr[0] = '\0';
        saved = app_audio_save(&ctx->settings.audio, aerr, sizeof(aerr));
        if (saved != 0)
            printf("mt_app: AUDIO_SAVE_ERR err=%s\n", aerr[0] ? aerr : "write error");
    }
    if (changed) {
        const ui_audio_settings *a = app_audio_get(&ctx->settings.audio);
        printf("mt_app: AUDIO_CHANGE enabled=%u master=%u motors=%u props=%u wind=%u beeps=%u "
               "profile=%u quality=%u mute=%u rev=%u saved=%d\n",
               (unsigned)a->enabled, (unsigned)a->master, (unsigned)a->motors,
               (unsigned)a->props, (unsigned)a->wind, (unsigned)a->beeps, (unsigned)a->beep_profile,
               (unsigned)a->quality, (unsigned)a->mute_unfocused,
               (unsigned)ctx->settings.audio.rev, saved);
        /* T-258: применить изменения настроек звука к синтезатору/выводу сразу
         * (master/profile/desc — сглаженно на границе блока). */
        app_audio_output_apply_settings(&ctx->audio_out, a);
    }
    return changed;
}

static void app_sync_gfx_from_ui(app_ctx *ctx) {
    ui_gfx_settings g;
    ui_vtx_settings vx;
    if (!ctx->ui || !ctx->ui_ready)
        return;
    ui_gfx_get(ctx->ui, &g);
    ui_vtx_get(ctx->ui, &vx);
    if (memcmp(&g, &ctx->applied_gfx, sizeof(g)) != 0) {
        ui_gfx_settings old = ctx->applied_gfx;
        uint8_t old_preset = ctx->applied_gfx.preset;
        ctx->applied_gfx = g;
        ctx->settings.gfx = g;
        ctx->settings.s.hud_scale_pct = g.hud_scale_pct;
        ctx->settings.s.osd_alpha_pct = g.osd_alpha_pct;
        ctx->opt.internal_scale_pct = (int)g.internal_scale_pct;
        ctx->opt.vsync = g.vsync ? 1 : 0;
        app_gfx_compute_visibility(ctx, &g, 0);
        app_apply_camera_profile(ctx, g.camera_profile);
        app_apply_camera_controls(ctx, &g);
        app_gfx_apply_render(ctx);
        if (old.window_mode != g.window_mode || old.resolution_idx != g.resolution_idx)
            (void)app_apply_window_settings(ctx, &g);
        if (ctx->gl && ctx->gl_ready_now) {
            mt_app_gl_set_vsync(ctx->gl, g.vsync ? 1 : 0);
            ctx->vsync_eff = mt_app_gl_vsync(ctx->gl);
        }
        if (ctx->rr_ready && ctx->gl_ready_now && old.osd != g.osd)
            rr_osd_set_enabled(g.osd ? 1u : 0u);
        if (ctx->rr_ready && ctx->gl_ready_now &&
            ctx->applied_gfx.osd_alpha_pct != (uint8_t)ctx->osd_palette_state) {
            ctx->osd_palette_state = (uint32_t)ctx->applied_gfx.osd_alpha_pct;
            app_apply_osd_palette(ctx);
        }
        if (ctx->gfx_first_run) {
            ctx->gfx_first_run = 0;
            ui_gfx_set_first_run(ctx->ui, 0);
        }
        ctx->gfx_applied_rev++;
        app_gfx_log_applied(ctx, "ui");
        if (g.preset != old_preset || g.preset == UI_GFX_PRESET_CUSTOM)
            app_gfx_log_notes(ctx);
    }
    if (memcmp(&vx, &ctx->applied_vtx, sizeof(vx)) != 0) {
        int old_snr = (int)ctx->applied_vtx.vtx_snr_db;
        ctx->applied_vtx = vx;
        ctx->settings.vtx = vx;
        app_apply_vtx_power(ctx);
        printf("mt_app: VTX_POWER dbm=%u override=%u\n", (unsigned)vx.vtx_power_dbm,
               (unsigned)vx.vtx_power_override);
        if ((int)vx.vtx_snr_db != old_snr)
            printf("mt_app: VTX_SNR snr_db=%d fixed=%d\n", (int)vx.vtx_snr_db,
                   ctx->scene.vl_cfg.snr_fixed ? 1 : 0);
    }
}

/* ----------------------------------------------------------- scenario keys */

typedef struct {
    int16_t frame;
    uint8_t code;
    uint8_t pressed;
} scen_key;

static const scen_key g_keys_stage4[] = {
    {10, MT_APP_KEY_CONFIRM, 1},  {11, MT_APP_KEY_CONFIRM, 0}, {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},    {20, MT_APP_KEY_LEFT, 1},    {21, MT_APP_KEY_LEFT, 0},
    {24, MT_APP_KEY_DOWN, 1},     {25, MT_APP_KEY_DOWN, 0},    {28, MT_APP_KEY_UP, 1},
    {29, MT_APP_KEY_UP, 0},       {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0},
    {105, MT_APP_KEY_PAUSE, 1},   {106, MT_APP_KEY_PAUSE, 0},  {112, MT_APP_KEY_DOWN, 1},
    {113, MT_APP_KEY_DOWN, 0},    {114, MT_APP_KEY_DOWN, 1},   {115, MT_APP_KEY_DOWN, 0},
    {116, MT_APP_KEY_DOWN, 1},    {117, MT_APP_KEY_DOWN, 0},   {118, MT_APP_KEY_CONFIRM, 1},
    {119, MT_APP_KEY_CONFIRM, 0}, {126, MT_APP_KEY_RIGHT, 1},  {127, MT_APP_KEY_RIGHT, 0},
    {128, MT_APP_KEY_CONFIRM, 1}, {129, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_bando[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},  {16, MT_APP_KEY_LEFT, 1},
    {17, MT_APP_KEY_LEFT, 0},    {20, MT_APP_KEY_DOWN, 1},     {21, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_CONFIRM, 1}, {25, MT_APP_KEY_CONFIRM, 0},  {98, MT_APP_KEY_PAUSE, 1},
    {99, MT_APP_KEY_PAUSE, 0},   {104, MT_APP_KEY_DOWN, 1},    {105, MT_APP_KEY_DOWN, 0},
    {106, MT_APP_KEY_DOWN, 1},   {107, MT_APP_KEY_DOWN, 0},    {108, MT_APP_KEY_DOWN, 1},
    {109, MT_APP_KEY_DOWN, 0},   {110, MT_APP_KEY_CONFIRM, 1}, {111, MT_APP_KEY_CONFIRM, 0},
    {114, MT_APP_KEY_RIGHT, 1},  {115, MT_APP_KEY_RIGHT, 0},   {116, MT_APP_KEY_CONFIRM, 1},
    {117, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_settings[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_RIGHT, 1},    {13, MT_APP_KEY_RIGHT, 0},
    {16, MT_APP_KEY_DOWN, 1},     {17, MT_APP_KEY_DOWN, 0},     {18, MT_APP_KEY_RIGHT, 1},
    {19, MT_APP_KEY_RIGHT, 0},    {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_RIGHT, 1},    {25, MT_APP_KEY_RIGHT, 0},    {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {30, MT_APP_KEY_RIGHT, 1},    {31, MT_APP_KEY_RIGHT, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {36, MT_APP_KEY_RIGHT, 1},
    {37, MT_APP_KEY_RIGHT, 0},    {40, MT_APP_KEY_TAB_NEXT, 1}, {41, MT_APP_KEY_TAB_NEXT, 0},
    {44, MT_APP_KEY_TAB_NEXT, 1}, {45, MT_APP_KEY_TAB_NEXT, 0}, {48, MT_APP_KEY_DOWN, 1},
    {49, MT_APP_KEY_DOWN, 0},     {52, MT_APP_KEY_RIGHT, 1},    {53, MT_APP_KEY_RIGHT, 0},
    {58, MT_APP_KEY_BACK, 1},     {59, MT_APP_KEY_BACK, 0},     {62, MT_APP_KEY_BACK, 1},
    {63, MT_APP_KEY_BACK, 0}};

#define SCEN_KEY_PAIR(f, c) {(f), (c), 1}, {(f) + 1, (c), 0}

/* T-114/T-169/T-176: сценарий «settings-gfx» — общие UI-настройки
 * (FPS/индикаторы/HUD в полёте на вкладке «Интерфейс», строка 6), затем вкладка
 * «Графика/Видео»: сверху окно/разрешение (независимые), пресет Competitive,
 * тонкая настройка масштаба -> Custom, VSync, OSD/режим OSD/масштаб HUD/
 * прозрачность OSD (14 строк, HUD перенесён), сохранение в settings_graphics.json. */
static const scen_key g_keys_settings_gfx[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(15, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(18, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(21, MT_APP_KEY_RIGHT), /* row3 fps */
    SCEN_KEY_PAIR(24, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(27, MT_APP_KEY_RIGHT), /* row4 indicators */
    SCEN_KEY_PAIR(30, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(33, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(36, MT_APP_KEY_RIGHT),                                        /* row6 flight HUD off */
    SCEN_KEY_PAIR(40, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(43, MT_APP_KEY_RIGHT), /* row0 window */
    SCEN_KEY_PAIR(45, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(47, MT_APP_KEY_RIGHT), /* row1 res */
    SCEN_KEY_PAIR(49, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(51, MT_APP_KEY_RIGHT), /* row2 preset */
    SCEN_KEY_PAIR(53, MT_APP_KEY_DOWN),                                        /* row3 reset */
    SCEN_KEY_PAIR(55, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(57, MT_APP_KEY_RIGHT), /* row4 scale */
    /* T-176: после масштаба — row5 «Постобработка», row6..8 visibility, row9 vsync,
     * row10 osd, row11 osd_mode, row12 hud_scale, row13 osd_alpha (HUD нет). */
    SCEN_KEY_PAIR(60, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(62, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(64, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(66, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(68, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(70, MT_APP_KEY_RIGHT), /* row9 vsync */
    SCEN_KEY_PAIR(72, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(74, MT_APP_KEY_RIGHT), /* row10 osd */
    SCEN_KEY_PAIR(76, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(78, MT_APP_KEY_RIGHT), /* row11 osd_mode */
    SCEN_KEY_PAIR(80, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(82, MT_APP_KEY_RIGHT), /* row12 hud_scale */
    SCEN_KEY_PAIR(84, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(86, MT_APP_KEY_RIGHT), /* row13 osd_alpha */
    SCEN_KEY_PAIR(90, MT_APP_KEY_BACK)};
/* T-176: полёт (вход как в stage4) + нажатие F3 для проверки, что статистика
 * остаётся доступной при выключенном HUD. */
static const scen_key g_keys_hud_f3[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0}, {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},   {20, MT_APP_KEY_LEFT, 1},    {21, MT_APP_KEY_LEFT, 0},
    {24, MT_APP_KEY_DOWN, 1},    {25, MT_APP_KEY_DOWN, 0},    {28, MT_APP_KEY_UP, 1},
    {29, MT_APP_KEY_UP, 0},      {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0},
    {55, MT_APP_KEY_DEBUG, 1},   {56, MT_APP_KEY_DEBUG, 0}};

/* T-114/T-169: сценарий «gfx-presets» — выбор Competitive, правка масштаба ->
 * Custom, сброс к пресету -> Competitive, ручной выбор Ultra (с
 * предупреждением), правка масштаба -> Custom (base Ultra), сохранение.
 * Строки вкладки: 0 окно, 1 разрешение, 2 пресет, 3 сброс, 4 масштаб. */
static const scen_key g_keys_gfx_presets[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(16, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(20, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(24, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(28, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(32, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(36, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(40, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(44, MT_APP_KEY_CONFIRM),  SCEN_KEY_PAIR(48, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(52, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(56, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(60, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(64, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(68, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(72, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(76, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(80, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(84, MT_APP_KEY_BACK)};
/* T-240/T-242: сценарий «post-screen» — вход с вкладки «Графика/Видео»
 * (строка 5 «Постобработка»), экран поста: master RIGHT (все 17), CONFIRM
 * (ВЫКЛ 0/17), RIGHT (ВКЛ 17/17), LEFT (ВЫКЛ 0/17), затем только «оптика»
 * (линзовая виньетка + CA + motion blur) -> [3/3], [3/17]; BACK закрывает
 * экран поста, BACK сохраняет настройки. */
/* T-219: настройки -> «Дрон/VTX» (tab 3) -> строка 6 «PID и рейты» ->
 * подэкран «Профиль управления»: правка P roll +1 -> «Применить» (commit),
 * «Сбросить к дефолту класса» (dirty) -> BACK -> смена пресета (подтверждение
 * discard+switch) -> новый подэкран -> BACK -> выход с сохранением. */
#define SCEN_KEY_PAIR(f, c) {(f), (c), 1}, {(f) + 1, (c), 0}
static const scen_key g_keys_drone_control[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(16, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(20, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(24, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(27, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(30, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(33, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(36, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(39, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(43, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(48, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(51, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(54, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(57, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(60, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(64, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(68, MT_APP_KEY_UP),       SCEN_KEY_PAIR(71, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(74, MT_APP_KEY_UP),       SCEN_KEY_PAIR(77, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(80, MT_APP_KEY_UP),       SCEN_KEY_PAIR(84, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(90, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(93, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(97, MT_APP_KEY_CONFIRM),  SCEN_KEY_PAIR(103, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(108, MT_APP_KEY_UP),      SCEN_KEY_PAIR(111, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(114, MT_APP_KEY_UP),      SCEN_KEY_PAIR(117, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(120, MT_APP_KEY_UP),      SCEN_KEY_PAIR(123, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(127, MT_APP_KEY_LEFT),    SCEN_KEY_PAIR(132, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(136, MT_APP_KEY_CONFIRM), SCEN_KEY_PAIR(145, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(148, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(151, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(154, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(157, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(160, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(164, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(169, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(172, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(175, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(178, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(182, MT_APP_KEY_RIGHT),   SCEN_KEY_PAIR(186, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(190, MT_APP_KEY_BACK),    SCEN_KEY_PAIR(195, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(199, MT_APP_KEY_CONFIRM)};

/* T-255/T-262/T-266: сценарий «audio-settings» — меню → Настройки → вкладка
 * «Система» → строка 3 «Звук» → подэкран «Звук» (10 строк): выключение звука
 * (строки 1..9 неактивны, RIGHT по громкости игнорируется), включение обратно,
 * правка строк 1..9 (master 75, motors 65, props 95, wind 65, beeps 75,
 * profile BLHeli_S, quality Low, oversampling x2, mute OFF), BACK закрывает
 * подэкран (сохранение), BACK выходит из настроек. */
static const scen_key g_keys_audio_settings[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(16, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(20, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(24, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(28, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(33, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(36, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(39, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(43, MT_APP_KEY_CONFIRM),  SCEN_KEY_PAIR(48, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(52, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(55, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(59, MT_APP_KEY_UP),       SCEN_KEY_PAIR(62, MT_APP_KEY_LEFT),
    SCEN_KEY_PAIR(66, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(69, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(73, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(76, MT_APP_KEY_LEFT),
    SCEN_KEY_PAIR(80, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(83, MT_APP_KEY_LEFT),
    SCEN_KEY_PAIR(87, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(90, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(94, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(97, MT_APP_KEY_LEFT),
    SCEN_KEY_PAIR(101, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(104, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(108, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(111, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(115, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(118, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(121, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(124, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(127, MT_APP_KEY_BACK),    SCEN_KEY_PAIR(132, MT_APP_KEY_BACK)};

static const scen_key g_keys_post_screen[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(16, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(19, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(22, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(25, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(28, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(31, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(34, MT_APP_KEY_RIGHT),    /* master: ВКЛ (17/17) */
    SCEN_KEY_PAIR(38, MT_APP_KEY_CONFIRM),  /* master: ВЫКЛ (0/17) */
    SCEN_KEY_PAIR(42, MT_APP_KEY_RIGHT),    /* master: ВКЛ (17/17) */
    SCEN_KEY_PAIR(46, MT_APP_KEY_LEFT),     /* master: ВЫКЛ (0/17) */
    SCEN_KEY_PAIR(50, MT_APP_KEY_DOWN),     /* row1 optics */
    SCEN_KEY_PAIR(53, MT_APP_KEY_RIGHT),    /* optics -> [3/3], master [3/17] */
    SCEN_KEY_PAIR(118, MT_APP_KEY_BACK),    /* закрыть экран поста */
    SCEN_KEY_PAIR(122, MT_APP_KEY_BACK)};   /* выйти из настроек (сохранение) */
#undef SCEN_KEY_PAIR

static const scen_key g_keys_flight_log[] = {
    {5, MT_APP_KEY_DOWN, 1},    {6, MT_APP_KEY_DOWN, 0},    {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0}, {12, MT_APP_KEY_DOWN, 1},   {13, MT_APP_KEY_DOWN, 0},
    {16, MT_APP_KEY_DOWN, 1},   {17, MT_APP_KEY_DOWN, 0},   {20, MT_APP_KEY_DOWN, 1},
    {21, MT_APP_KEY_DOWN, 0},   {24, MT_APP_KEY_DOWN, 1},   {25, MT_APP_KEY_DOWN, 0},
    {28, MT_APP_KEY_DOWN, 1},   {29, MT_APP_KEY_DOWN, 0},   {34, MT_APP_KEY_RIGHT, 1},
    {35, MT_APP_KEY_RIGHT, 0},  {40, MT_APP_KEY_BACK, 1},   {41, MT_APP_KEY_BACK, 0},
    {46, MT_APP_KEY_BACK, 1},   {47, MT_APP_KEY_BACK, 0}};

/* T-182: старт полёта (MAIN -> LEVELS -> CONFIRM) для сценариев цикла ARM/DISARM. */
static const scen_key g_keys_flight_log_cycle[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},
    {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0}};

/* T-181/T-182: старт полёта; HOT-таймлайн: пауза -> настройки -> строка 5 ->
 * RIGHT (ВЫКЛ) -> BACK -> BACK (продолжить); затем снова пауза -> настройки ->
 * строка 5 -> RIGHT (ВКЛ) -> BACK -> BACK. */
static const scen_key g_keys_flight_log_hot[] = {
    {10, MT_APP_KEY_CONFIRM, 1},  {11, MT_APP_KEY_CONFIRM, 0}, {32, MT_APP_KEY_CONFIRM, 1},
    {33, MT_APP_KEY_CONFIRM, 0},  {300, MT_APP_KEY_PAUSE, 1},  {301, MT_APP_KEY_PAUSE, 0},
    {306, MT_APP_KEY_DOWN, 1},    {307, MT_APP_KEY_DOWN, 0},   {310, MT_APP_KEY_DOWN, 1},
    {311, MT_APP_KEY_DOWN, 0},    {314, MT_APP_KEY_CONFIRM, 1}, {315, MT_APP_KEY_CONFIRM, 0},
    {320, MT_APP_KEY_DOWN, 1},    {321, MT_APP_KEY_DOWN, 0},   {324, MT_APP_KEY_DOWN, 1},
    {325, MT_APP_KEY_DOWN, 0},    {328, MT_APP_KEY_DOWN, 1},   {329, MT_APP_KEY_DOWN, 0},
    {332, MT_APP_KEY_DOWN, 1},    {333, MT_APP_KEY_DOWN, 0},   {336, MT_APP_KEY_DOWN, 1},
    {337, MT_APP_KEY_DOWN, 0},    {342, MT_APP_KEY_RIGHT, 1},  {343, MT_APP_KEY_RIGHT, 0},
    /* BACK #1 закрывает подсказку (tip), #2 — настройки (сохранение), #3 — resume. */
    {348, MT_APP_KEY_BACK, 1},    {349, MT_APP_KEY_BACK, 0},   {354, MT_APP_KEY_BACK, 1},
    {355, MT_APP_KEY_BACK, 0},    {360, MT_APP_KEY_BACK, 1},   {361, MT_APP_KEY_BACK, 0}};

/* T-181/T-182: старт с OFF; пауза -> настройки -> строка 5 -> RIGHT (ВКЛ) ->
 * BACK -> BACK (продолжить) -> полёт > 3 с до выхода. */
static const scen_key g_keys_flight_log_hot_on[] = {
    {10, MT_APP_KEY_CONFIRM, 1},  {11, MT_APP_KEY_CONFIRM, 0}, {32, MT_APP_KEY_CONFIRM, 1},
    {33, MT_APP_KEY_CONFIRM, 0},  {300, MT_APP_KEY_PAUSE, 1},  {301, MT_APP_KEY_PAUSE, 0},
    {306, MT_APP_KEY_DOWN, 1},    {307, MT_APP_KEY_DOWN, 0},   {310, MT_APP_KEY_DOWN, 1},
    {311, MT_APP_KEY_DOWN, 0},    {314, MT_APP_KEY_CONFIRM, 1}, {315, MT_APP_KEY_CONFIRM, 0},
    {320, MT_APP_KEY_DOWN, 1},    {321, MT_APP_KEY_DOWN, 0},   {324, MT_APP_KEY_DOWN, 1},
    {325, MT_APP_KEY_DOWN, 0},    {328, MT_APP_KEY_DOWN, 1},   {329, MT_APP_KEY_DOWN, 0},
    {332, MT_APP_KEY_DOWN, 1},    {333, MT_APP_KEY_DOWN, 0},   {336, MT_APP_KEY_DOWN, 1},
    {337, MT_APP_KEY_DOWN, 0},    {342, MT_APP_KEY_RIGHT, 1},  {343, MT_APP_KEY_RIGHT, 0},
    {348, MT_APP_KEY_BACK, 1},    {349, MT_APP_KEY_BACK, 0},   {354, MT_APP_KEY_BACK, 1},
    {355, MT_APP_KEY_BACK, 0},    {360, MT_APP_KEY_BACK, 1},   {361, MT_APP_KEY_BACK, 0}};

static const scen_key g_keys_calib[] = {
    {5, MT_APP_KEY_DOWN, 1},
    {6, MT_APP_KEY_DOWN, 0},
    {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},
    {12, MT_APP_KEY_TAB_NEXT, 1},
    {13, MT_APP_KEY_TAB_NEXT, 0},
    {16, MT_APP_KEY_TAB_NEXT, 1},
    {17, MT_APP_KEY_TAB_NEXT, 0},
    {20, MT_APP_KEY_DOWN, 1},
    {21, MT_APP_KEY_DOWN, 0},
    {22, MT_APP_KEY_DOWN, 1},
    {23, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_CONFIRM, 1},
    {25, MT_APP_KEY_CONFIRM, 0},
    {28, MT_APP_KEY_CONFIRM, 1},
    {29, MT_APP_KEY_CONFIRM, 0},
    {34, MT_APP_KEY_CONFIRM, 1},
    {35, MT_APP_KEY_CONFIRM, 0},
    {46, MT_APP_KEY_CONFIRM, 1},
    {47, MT_APP_KEY_CONFIRM, 0},
    {136, MT_APP_KEY_CONFIRM, 1},
    {137, MT_APP_KEY_CONFIRM, 0},
    {138, MT_APP_KEY_RIGHT, 1},
    {139, MT_APP_KEY_RIGHT, 0},
    {140, MT_APP_KEY_DOWN, 1},
    {141, MT_APP_KEY_DOWN, 0},
    {142, MT_APP_KEY_RIGHT, 1},
    {143, MT_APP_KEY_RIGHT, 0},
    {144, MT_APP_KEY_CONFIRM, 1},
    {145, MT_APP_KEY_CONFIRM, 0},
    {150, MT_APP_KEY_CONFIRM, 1},
    {151, MT_APP_KEY_CONFIRM, 0},
    /* T-085: после калибровки настройки возвращаются на ту же вкладку «Ввод» и пункт
     * «Калибровка» (focus=2), поэтому для перехода к привязкам достаточно одного DOWN. */
    {158, MT_APP_KEY_DOWN, 1},
    {159, MT_APP_KEY_DOWN, 0},
    {164, MT_APP_KEY_CONFIRM, 1},
    {165, MT_APP_KEY_CONFIRM, 0},
    {174, MT_APP_KEY_CONFIRM, 1},
    {175, MT_APP_KEY_CONFIRM, 0},
    {180, MT_APP_KEY_BACK, 1},
    {181, MT_APP_KEY_BACK, 0},
    {184, MT_APP_KEY_BACK, 1},
    {185, MT_APP_KEY_BACK, 0}};

/* T-150: попытка старта при неоткалиброванном пульте (MAIN -> LEVELS -> CONFIRM):
 * автоматически открывается мастер калибровки, затем он проходит 6 шагов
 * (синтетический ввод в app_inject_frame_hid), сохраняется и полёт стартует. */
static const scen_key g_keys_calblock[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0}, {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},   {20, MT_APP_KEY_LEFT, 1},    {21, MT_APP_KEY_LEFT, 0},
    {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0}, {38, MT_APP_KEY_CONFIRM, 1},
    {39, MT_APP_KEY_CONFIRM, 0}, {44, MT_APP_KEY_CONFIRM, 1}, {45, MT_APP_KEY_CONFIRM, 0},
    {60, MT_APP_KEY_CONFIRM, 1}, {61, MT_APP_KEY_CONFIRM, 0}, {152, MT_APP_KEY_CONFIRM, 1},
    {153, MT_APP_KEY_CONFIRM, 0}, {156, MT_APP_KEY_CONFIRM, 1}, {157, MT_APP_KEY_CONFIRM, 0},
    {160, MT_APP_KEY_CONFIRM, 1}, {161, MT_APP_KEY_CONFIRM, 0}};

/* T-150: полёт с откалиброванным пультом A, пауза, подмена на неоткалиброванный
 * B, попытка возобновления -> авто мастер калибровки; отмена -> LEVELS с баннером. */
static const scen_key g_keys_calblock_resume[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0}, {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},   {20, MT_APP_KEY_LEFT, 1},    {21, MT_APP_KEY_LEFT, 0},
    {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0}, {60, MT_APP_KEY_PAUSE, 1},
    {61, MT_APP_KEY_PAUSE, 0},   {80, MT_APP_KEY_CONFIRM, 1}, {81, MT_APP_KEY_CONFIRM, 0},
    {94, MT_APP_KEY_BACK, 1},    {95, MT_APP_KEY_BACK, 0}};

/* T-099: settings -> INPUT -> «Сбросить калибровку» (row 16) -> сохранить/назад. */
static const scen_key g_keys_calreset[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {16, MT_APP_KEY_TAB_NEXT, 1}, {17, MT_APP_KEY_TAB_NEXT, 0}, {20, MT_APP_KEY_DOWN, 1},
    {21, MT_APP_KEY_DOWN, 0},     {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_DOWN, 1},     {25, MT_APP_KEY_DOWN, 0},     {26, MT_APP_KEY_DOWN, 1},
    {27, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},     {29, MT_APP_KEY_DOWN, 0},
    {30, MT_APP_KEY_DOWN, 1},     {31, MT_APP_KEY_DOWN, 0},     {32, MT_APP_KEY_DOWN, 1},
    {33, MT_APP_KEY_DOWN, 0},     {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},
    {36, MT_APP_KEY_DOWN, 1},     {37, MT_APP_KEY_DOWN, 0},     {38, MT_APP_KEY_DOWN, 1},
    {39, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {42, MT_APP_KEY_DOWN, 1},     {43, MT_APP_KEY_DOWN, 0},     {44, MT_APP_KEY_DOWN, 1},
    {45, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_DOWN, 1},     {47, MT_APP_KEY_DOWN, 0},
    {48, MT_APP_KEY_DOWN, 1},     {49, MT_APP_KEY_DOWN, 0},     {50, MT_APP_KEY_DOWN, 1},
    {51, MT_APP_KEY_DOWN, 0},     {54, MT_APP_KEY_CONFIRM, 1},  {55, MT_APP_KEY_CONFIRM, 0},
    {64, MT_APP_KEY_BACK, 1},     {65, MT_APP_KEY_BACK, 0}};

/* T-100 (HR-002-8j1..8j4): привязки — фронт AUX4 вверх (AUX2 вниз игнорируется),
 * затем правка МИН/МАКС стрелками и сохранение HID-профиля. */
static const scen_key g_keys_bindings[] = {
    {5, MT_APP_KEY_DOWN, 1},       {6, MT_APP_KEY_DOWN, 0},       {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},    {12, MT_APP_KEY_TAB_NEXT, 1},  {13, MT_APP_KEY_TAB_NEXT, 0},
    {16, MT_APP_KEY_TAB_NEXT, 1},  {17, MT_APP_KEY_TAB_NEXT, 0},  {20, MT_APP_KEY_DOWN, 1},
    {21, MT_APP_KEY_DOWN, 0},      {22, MT_APP_KEY_DOWN, 1},      {23, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_DOWN, 1},      {25, MT_APP_KEY_DOWN, 0},      {28, MT_APP_KEY_CONFIRM, 1},
    {29, MT_APP_KEY_CONFIRM, 0},   {34, MT_APP_KEY_UP, 1},        {35, MT_APP_KEY_UP, 0},
    {38, MT_APP_KEY_CONFIRM, 1},   {39, MT_APP_KEY_CONFIRM, 0},   {110, MT_APP_KEY_RIGHT, 1},
    {111, MT_APP_KEY_RIGHT, 0},    {116, MT_APP_KEY_RIGHT, 1},    {117, MT_APP_KEY_RIGHT, 0},
    {122, MT_APP_KEY_TAB_NEXT, 1}, {123, MT_APP_KEY_TAB_NEXT, 0}, {128, MT_APP_KEY_LEFT, 1},
    {129, MT_APP_KEY_LEFT, 0},     {134, MT_APP_KEY_BACK, 1},     {135, MT_APP_KEY_BACK, 0},
    {140, MT_APP_KEY_BACK, 1},     {141, MT_APP_KEY_BACK, 0}};

/* T-149: MAIN -> LEVELS -> CONFIRM (LOAD_LEVEL|START_FLIGHT): прогресс
 * реальной загрузки (этапы по кадрам), 100% и переход в полёт. */
/* T-159: сценарий «camera» — вкладка «Дрон/VTX»: FOV 110→112 (2×→) и tilt
 * 30→32 (2×→) в настройках, сохранение; затем полёт: ←/→ FOV (→113, ←112),
 * ↑/↓ tilt (↑33, ↓32), пауза и стрелки в паузе (не меняют камеру), возобновление,
 * ещё ↑/↓ в полёте (33→32). Итог: FOV 112, tilt 32, 6 ручных изменений. */
#define SCEN_KEY_PAIR(f, c) {(f), (c), 1}, {(f) + 1, (c), 0}
static const scen_key g_keys_camera[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(16, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(20, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(24, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(28, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(32, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(36, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(40, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(44, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(48, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(52, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(56, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(60, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(64, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(68, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(72, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(76, MT_APP_KEY_RIGHT),    SCEN_KEY_PAIR(80, MT_APP_KEY_RIGHT),
    /* T-186: строки DRONE рисуются полностью (ui_settings_row_count=12), у
     * сфокусированной строки 10 видна подсказка — BACK #1 закрывает её,
     * BACK #2 выходит из настроек (таймлайн полёта не сдвигается). */
    SCEN_KEY_PAIR(82, MT_APP_KEY_BACK),     SCEN_KEY_PAIR(86, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(90, MT_APP_KEY_UP),       SCEN_KEY_PAIR(94, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(98, MT_APP_KEY_CONFIRM),  SCEN_KEY_PAIR(140, MT_APP_KEY_RIGHT),
    SCEN_KEY_PAIR(146, MT_APP_KEY_UP),      SCEN_KEY_PAIR(152, MT_APP_KEY_LEFT),
    SCEN_KEY_PAIR(158, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(168, MT_APP_KEY_PAUSE),
    SCEN_KEY_PAIR(176, MT_APP_KEY_RIGHT),   SCEN_KEY_PAIR(190, MT_APP_KEY_PAUSE),
    SCEN_KEY_PAIR(198, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(202, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(206, MT_APP_KEY_PAUSE),   SCEN_KEY_PAIR(224, MT_APP_KEY_UP),
    SCEN_KEY_PAIR(230, MT_APP_KEY_DOWN)};
#undef SCEN_KEY_PAIR

/* T-186: сценарий «vtx-snr» — вкладка «Дрон/VTX» (tab 3): строка 11
 * «VTX SNR (дБ)»: 40→41→42→41→42 стрелками, сохранение/выход, полёт, пауза ->
 * настройки -> снижение до 41 (live apply на паузе), возврат в полёт. */
#define SCEN_KEY_PAIR(f, c) {(f), (c), 1}, {(f) + 1, (c), 0}
static const scen_key g_keys_vtx_snr[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(15, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(18, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(22, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(25, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(28, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(31, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(34, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(37, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(40, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(43, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(46, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(49, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(52, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(55, MT_APP_KEY_DOWN), /* row 12 */
    SCEN_KEY_PAIR(59, MT_APP_KEY_RIGHT),    /* 40 -> 41 */
    SCEN_KEY_PAIR(62, MT_APP_KEY_RIGHT),    /* 41 -> 42 */
    SCEN_KEY_PAIR(65, MT_APP_KEY_LEFT),     /* 42 -> 41 */
    SCEN_KEY_PAIR(68, MT_APP_KEY_RIGHT),    /* 41 -> 42 */
    /* BACK #1 закрывает подсказку строки 12, BACK #2 сохраняет/выходит в MAIN. */
    SCEN_KEY_PAIR(73, MT_APP_KEY_BACK),     SCEN_KEY_PAIR(77, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(81, MT_APP_KEY_UP),       SCEN_KEY_PAIR(85, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(89, MT_APP_KEY_CONFIRM),  /* старт полёта */
    SCEN_KEY_PAIR(112, MT_APP_KEY_PAUSE),   /* пауза */
    SCEN_KEY_PAIR(118, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(121, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(124, MT_APP_KEY_CONFIRM), /* пауза -> настройки */
    SCEN_KEY_PAIR(128, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(131, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(134, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(138, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(141, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(144, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(147, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(150, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(153, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(156, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(159, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(162, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(165, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(168, MT_APP_KEY_DOWN),    SCEN_KEY_PAIR(171, MT_APP_KEY_DOWN), /* row 12 */
    SCEN_KEY_PAIR(175, MT_APP_KEY_LEFT),    /* 42 -> 41 (live на паузе) */
    /* BACK #1 закрывает подсказку, #2 — настройки -> пауза, #3 — пауза -> полёт. */
    SCEN_KEY_PAIR(180, MT_APP_KEY_BACK),    SCEN_KEY_PAIR(184, MT_APP_KEY_BACK),
    SCEN_KEY_PAIR(188, MT_APP_KEY_BACK)};
#undef SCEN_KEY_PAIR

/* T-186: сценарий «vtx-snr-reset» — строка 11 (40 -> 41), затем вкладка
 * «Система» (tab 5), строка 5 «Сбросить настройки» -> VTX SNR снова 40 дБ. */
#define SCEN_KEY_PAIR(f, c) {(f), (c), 1}, {(f) + 1, (c), 0}
static const scen_key g_keys_vtx_snr_reset[] = {
    SCEN_KEY_PAIR(5, MT_APP_KEY_DOWN),      SCEN_KEY_PAIR(7, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(12, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(15, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(18, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(22, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(25, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(28, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(31, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(34, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(37, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(40, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(43, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(46, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(49, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(52, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(55, MT_APP_KEY_DOWN), /* row 12 */
    SCEN_KEY_PAIR(59, MT_APP_KEY_RIGHT),    /* 40 -> 41 */
    SCEN_KEY_PAIR(63, MT_APP_KEY_TAB_NEXT), SCEN_KEY_PAIR(66, MT_APP_KEY_TAB_NEXT),
    SCEN_KEY_PAIR(70, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(73, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(76, MT_APP_KEY_DOWN),     SCEN_KEY_PAIR(79, MT_APP_KEY_DOWN),
    SCEN_KEY_PAIR(82, MT_APP_KEY_DOWN),     /* SYS row 5 reset */
    SCEN_KEY_PAIR(86, MT_APP_KEY_CONFIRM),
    SCEN_KEY_PAIR(93, MT_APP_KEY_BACK),     /* закрыть подсказку/сохранить */
    SCEN_KEY_PAIR(97, MT_APP_KEY_BACK)};
#undef SCEN_KEY_PAIR

static const scen_key g_keys_loading[] = {{10, MT_APP_KEY_CONFIRM, 1},
                                          {11, MT_APP_KEY_CONFIRM, 0},
                                          {14, MT_APP_KEY_CONFIRM, 1},
                                          {15, MT_APP_KEY_CONFIRM, 0}};

/* T-166/T-169/T-241: MAIN -> SETTINGS -> вкладка «Графика/Видео» -> строка 5
 * «Постобработка» -> экран поста -> строка 1 «Проход: оптика» -> LEFT
 * (выключить группу optics) -> BACK (сохранение) -> MAIN -> LEVELS -> CONFIRM. */
static const scen_key g_keys_optics_off_load[] = {
    {5, MT_APP_KEY_DOWN, 1},    {6, MT_APP_KEY_DOWN, 0},    {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0}, {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    /* T-171/T-241: 5 DOWN до row5 «Постобработка» → CONFIRM (открыть экран поста)
     * → DOWN (row1 «Проход: оптика») → LEFT (выключить) → BACK (закрыть
     * подсказку фокуса) → BACK (закрыть экран) → BACK (выйти из настроек). */
    {16, MT_APP_KEY_DOWN, 1},   {17, MT_APP_KEY_DOWN, 0},   {19, MT_APP_KEY_DOWN, 1},
    {20, MT_APP_KEY_DOWN, 0},   {22, MT_APP_KEY_DOWN, 1},   {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},   {26, MT_APP_KEY_DOWN, 0},   {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},   {31, MT_APP_KEY_CONFIRM, 1}, {32, MT_APP_KEY_CONFIRM, 0},
    {35, MT_APP_KEY_DOWN, 1},   {36, MT_APP_KEY_DOWN, 0},   {39, MT_APP_KEY_LEFT, 1},
    {40, MT_APP_KEY_LEFT, 0},   {43, MT_APP_KEY_BACK, 1},   {44, MT_APP_KEY_BACK, 0},
    {47, MT_APP_KEY_BACK, 1},   {48, MT_APP_KEY_BACK, 0},   {51, MT_APP_KEY_BACK, 1},
    {52, MT_APP_KEY_BACK, 0},   {56, MT_APP_KEY_UP, 1},     {57, MT_APP_KEY_UP, 0},
    {60, MT_APP_KEY_CONFIRM, 1}, {61, MT_APP_KEY_CONFIRM, 0}, {66, MT_APP_KEY_CONFIRM, 1},
    {67, MT_APP_KEY_CONFIRM, 0}};

/* T-166/T-169/T-241: загрузка уровня -> PAUSE -> SETTINGS -> «Графика/Видео» ->
 * экран поста -> строка 1 «Проход: оптика» -> LEFT (выключить) -> BACK -> PAUSE
 * -> BACK (продолжить). */
static const scen_key g_keys_optics_off_resume[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},
    {14, MT_APP_KEY_CONFIRM, 1}, {15, MT_APP_KEY_CONFIRM, 0},
    {35, MT_APP_KEY_PAUSE, 1},   {36, MT_APP_KEY_PAUSE, 0},
    {40, MT_APP_KEY_DOWN, 1},    {41, MT_APP_KEY_DOWN, 0},
    {44, MT_APP_KEY_DOWN, 1},    {45, MT_APP_KEY_DOWN, 0},
    {48, MT_APP_KEY_CONFIRM, 1}, {49, MT_APP_KEY_CONFIRM, 0},
    {54, MT_APP_KEY_TAB_NEXT, 1}, {55, MT_APP_KEY_TAB_NEXT, 0},
    /* T-171/T-241: 5 DOWN до row5 → CONFIRM (экран поста) → DOWN (оптика) → LEFT
     * (выключить) → BACK (закрыть подсказку) → BACK (закрыть экран) → BACK
     * (выйти в паузу) → BACK (полёт). */
    {58, MT_APP_KEY_DOWN, 1},    {59, MT_APP_KEY_DOWN, 0},
    {61, MT_APP_KEY_DOWN, 1},    {62, MT_APP_KEY_DOWN, 0},
    {64, MT_APP_KEY_DOWN, 1},    {65, MT_APP_KEY_DOWN, 0},
    {67, MT_APP_KEY_DOWN, 1},    {68, MT_APP_KEY_DOWN, 0},
    {70, MT_APP_KEY_DOWN, 1},    {71, MT_APP_KEY_DOWN, 0},
    {73, MT_APP_KEY_CONFIRM, 1}, {74, MT_APP_KEY_CONFIRM, 0},
    {77, MT_APP_KEY_DOWN, 1},    {78, MT_APP_KEY_DOWN, 0},
    {81, MT_APP_KEY_LEFT, 1},    {82, MT_APP_KEY_LEFT, 0},
    {85, MT_APP_KEY_BACK, 1},    {86, MT_APP_KEY_BACK, 0},
    {89, MT_APP_KEY_BACK, 1},    {90, MT_APP_KEY_BACK, 0},
    {93, MT_APP_KEY_BACK, 1},    {94, MT_APP_KEY_BACK, 0},
    {99, MT_APP_KEY_BACK, 1},    {100, MT_APP_KEY_BACK, 0}};

/* T-166: MAIN -> LEVELS -> DOWN (bando) -> CONFIRM: bando с пресетом 5"
 * Freestyle по умолчанию (без LEFT/RIGHT выбора пресета). */
static const scen_key g_keys_bando5_off[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},
    {16, MT_APP_KEY_DOWN, 1},    {17, MT_APP_KEY_DOWN, 0},
    {24, MT_APP_KEY_CONFIRM, 1}, {25, MT_APP_KEY_CONFIRM, 0}};

/* T-166: загрузка уровня без оптики -> полёт -> PAUSE -> выход в меню ->
 * LEVELS (bando) -> повторная загрузка уровня. */
static const scen_key g_keys_off_reload[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},
    {14, MT_APP_KEY_CONFIRM, 1}, {15, MT_APP_KEY_CONFIRM, 0},
    {40, MT_APP_KEY_PAUSE, 1},   {41, MT_APP_KEY_PAUSE, 0},
    {45, MT_APP_KEY_DOWN, 1},    {46, MT_APP_KEY_DOWN, 0},
    {48, MT_APP_KEY_DOWN, 1},    {49, MT_APP_KEY_DOWN, 0},
    {51, MT_APP_KEY_DOWN, 1},    {52, MT_APP_KEY_DOWN, 0},
    {55, MT_APP_KEY_CONFIRM, 1}, {56, MT_APP_KEY_CONFIRM, 0},
    {59, MT_APP_KEY_RIGHT, 1},   {60, MT_APP_KEY_RIGHT, 0},
    {63, MT_APP_KEY_CONFIRM, 1}, {64, MT_APP_KEY_CONFIRM, 0},
    {70, MT_APP_KEY_CONFIRM, 1}, {71, MT_APP_KEY_CONFIRM, 0},
    {76, MT_APP_KEY_DOWN, 1},    {77, MT_APP_KEY_DOWN, 0},
    {80, MT_APP_KEY_CONFIRM, 1}, {81, MT_APP_KEY_CONFIRM, 0}};

/* T-149: полёт стартует после 7 кадров реальной загрузки, поэтому события
 * после старта сдвинуты на 8 кадров (60->62, 58->66 и т.д.): окно полёта до
 * паузы сохраняет 36+ кадров, нужных таймлайну ARM 5200 тиков (39 кадров). */
static const scen_key g_keys_input[] = {
    {5, MT_APP_KEY_DOWN, 1},        {6, MT_APP_KEY_DOWN, 0},        {7, MT_APP_KEY_UP, 1},
    {8, MT_APP_KEY_UP, 0},          {9, MT_APP_KEY_CONFIRM, 1},     {10, MT_APP_KEY_CONFIRM, 0},
    {12, MT_APP_KEY_BACK, 1},       {13, MT_APP_KEY_BACK, 0},       {15, MT_APP_KEY_CONFIRM, 1},
    {16, MT_APP_KEY_CONFIRM, 0},    {18, MT_APP_KEY_CONFIRM, 1},    {19, MT_APP_KEY_CONFIRM, 0},
    {58, MT_APP_KEY_OSD_TOGGLE, 1}, {59, MT_APP_KEY_OSD_TOGGLE, 0}, {62, MT_APP_KEY_PAUSE, 1},
    {63, MT_APP_KEY_PAUSE, 0},      {66, MT_APP_KEY_BACK, 1},       {67, MT_APP_KEY_BACK, 0},
    {70, MT_APP_KEY_LANG, 1},       {71, MT_APP_KEY_LANG, 0},       {74, MT_APP_KEY_PAUSE, 1},
    {75, MT_APP_KEY_PAUSE, 0}};

static const scen_key g_keys_quit[] = {{5, MT_APP_KEY_BACK, 1},     {6, MT_APP_KEY_BACK, 0},
                                       {9, MT_APP_KEY_RIGHT, 1},    {10, MT_APP_KEY_RIGHT, 0},
                                       {11, MT_APP_KEY_CONFIRM, 1}, {12, MT_APP_KEY_CONFIRM, 0}};

/* T-086 (HR-001-01): выбор уровня/пресета клавиатурой без старта полёта
 * (UP/DOWN/LEFT/TAB только меняют выбор); старт — только явным CONFIRM на 50. */
static const scen_key g_keys_select[] = {
    {10, MT_APP_KEY_CONFIRM, 1},  {11, MT_APP_KEY_CONFIRM, 0},  {14, MT_APP_KEY_DOWN, 1},
    {15, MT_APP_KEY_DOWN, 0},     {18, MT_APP_KEY_UP, 1},       {19, MT_APP_KEY_UP, 0},
    {22, MT_APP_KEY_TAB_NEXT, 1}, {23, MT_APP_KEY_TAB_NEXT, 0}, {26, MT_APP_KEY_DOWN, 1},
    {27, MT_APP_KEY_DOWN, 0},     {30, MT_APP_KEY_TAB_PREV, 1}, {31, MT_APP_KEY_TAB_PREV, 0},
    {34, MT_APP_KEY_TAB_NEXT, 1}, {35, MT_APP_KEY_TAB_NEXT, 0}, {50, MT_APP_KEY_CONFIRM, 1},
    {51, MT_APP_KEY_CONFIRM, 0}};

/* T-206: выбор динамического пресета/уровня из расширенного списка. */
static const scen_key g_keys_t206_presets[] = {
    {10, MT_APP_KEY_CONFIRM, 1},    {11, MT_APP_KEY_CONFIRM, 0},
    {14, MT_APP_KEY_TAB_NEXT, 1},   {15, MT_APP_KEY_TAB_NEXT, 0},
    {18, MT_APP_KEY_TAB_NEXT, 1},   {19, MT_APP_KEY_TAB_NEXT, 0},
    {30, MT_APP_KEY_CONFIRM, 1},    {31, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_t206_levels[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0},
    {14, MT_APP_KEY_DOWN, 1},    {15, MT_APP_KEY_DOWN, 0},
    {18, MT_APP_KEY_DOWN, 1},    {19, MT_APP_KEY_DOWN, 0},
    {30, MT_APP_KEY_CONFIRM, 1}, {31, MT_APP_KEY_CONFIRM, 0}};

/* T-097 (PP2): двойной клик по карточке уровня запускает полёт; одиночный — только выбор. */
typedef struct {
    int16_t frame;
    int32_t x, y;
    uint8_t buttons;
    uint8_t connected;
} scen_ptr;

static const scen_key g_keys_dblclick[] = {{10, MT_APP_KEY_CONFIRM, 1},
                                           {11, MT_APP_KEY_CONFIRM, 0}};

/* T-102 (PP5, Q9): MAIN -> SETTINGS -> вкладка «Дрон/VTX» (3×TAB_NEXT) ->
 * строка «Betaflight Configurator» (8×DOWN, row 8) -> CONFIRM (запуск моста);
 * на кадре 160 CONFIRM (остановка моста). 180 кадров = 3 с; в headless при
 * активном мосте темп кадров реальный (1/60 с), чтобы клиент (Configurator /
 * e2e-тест) успел подключиться по TCP. */
static const scen_key g_keys_bf_bridge_start[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_CONFIRM, 1},
    {47, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_bf_bridge[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_CONFIRM, 1},
    {47, MT_APP_KEY_CONFIRM, 0},  {160, MT_APP_KEY_CONFIRM, 1}, {161, MT_APP_KEY_CONFIRM, 0}};

/* T-147: сценарии e2e моста Configurator. bf-bridge-bg: старт, 120 кадров
 * неактивного окна, 120 свёрнутого, 90 активного, остановка; bf-bridge-tabs:
 * старт и длинное окно для запросов вкладок/CLI; bf-bridge-save: старт,
 * CLI set/save/reboot и проверка сохранённого NVM. */
static const scen_key g_keys_bf_bridge_bg[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_CONFIRM, 1},
    {47, MT_APP_KEY_CONFIRM, 0},  {390, MT_APP_KEY_CONFIRM, 1}, {391, MT_APP_KEY_CONFIRM, 0}};

/* T-005: редактор ESC Bluejay (строка 9 «ESC (Bluejay)» вкладки «Дрон/VTX»).
 * Навигация: MAIN -> SETTINGS -> «Дрон/VTX» (3×TAB_NEXT) -> 9×DOWN -> CONFIRM
 * (открывает редактор, фокус 0). esc-bridge: строка 1 (DOWN), CONFIRM — старт
 * моста, CONFIRM на кадре 160 — остановка. esc-config: правка PWM 48→96 и
 * startup_power_min 21→22, сохранение; esc-reset: сброс к дефолтам v0.21. */
static const scen_key g_keys_esc_bridge[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_DOWN, 1},
    {47, MT_APP_KEY_DOWN, 0},     {49, MT_APP_KEY_CONFIRM, 1},  {50, MT_APP_KEY_CONFIRM, 0},
    {53, MT_APP_KEY_DOWN, 1},     {54, MT_APP_KEY_DOWN, 0},     {56, MT_APP_KEY_CONFIRM, 1},
    {57, MT_APP_KEY_CONFIRM, 0},  {160, MT_APP_KEY_CONFIRM, 1}, {161, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_esc_config[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_DOWN, 1},
    {47, MT_APP_KEY_DOWN, 0},     {49, MT_APP_KEY_CONFIRM, 1},  {50, MT_APP_KEY_CONFIRM, 0},
    {53, MT_APP_KEY_DOWN, 1},     {54, MT_APP_KEY_DOWN, 0},     {56, MT_APP_KEY_DOWN, 1},
    {57, MT_APP_KEY_DOWN, 0},     {59, MT_APP_KEY_DOWN, 1},     {60, MT_APP_KEY_DOWN, 0},
    {62, MT_APP_KEY_DOWN, 1},     {63, MT_APP_KEY_DOWN, 0},     {65, MT_APP_KEY_RIGHT, 1},
    {66, MT_APP_KEY_RIGHT, 0},    {68, MT_APP_KEY_DOWN, 1},     {69, MT_APP_KEY_DOWN, 0},
    {71, MT_APP_KEY_RIGHT, 1},    {72, MT_APP_KEY_RIGHT, 0},    {74, MT_APP_KEY_UP, 1},
    {75, MT_APP_KEY_UP, 0},       {77, MT_APP_KEY_UP, 1},       {78, MT_APP_KEY_UP, 0},
    {80, MT_APP_KEY_UP, 1},       {81, MT_APP_KEY_UP, 0},       {83, MT_APP_KEY_CONFIRM, 1},
    {84, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_esc_reset[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_DOWN, 1},
    {47, MT_APP_KEY_DOWN, 0},     {49, MT_APP_KEY_CONFIRM, 1},  {50, MT_APP_KEY_CONFIRM, 0},
    {53, MT_APP_KEY_DOWN, 1},     {54, MT_APP_KEY_DOWN, 0},     {56, MT_APP_KEY_DOWN, 1},
    {57, MT_APP_KEY_DOWN, 0},     {59, MT_APP_KEY_DOWN, 1},     {60, MT_APP_KEY_DOWN, 0},
    {62, MT_APP_KEY_DOWN, 1},     {63, MT_APP_KEY_DOWN, 0},     {65, MT_APP_KEY_RIGHT, 1},
    {66, MT_APP_KEY_RIGHT, 0},    {68, MT_APP_KEY_UP, 1},       {69, MT_APP_KEY_UP, 0},
    {71, MT_APP_KEY_CONFIRM, 1},  {72, MT_APP_KEY_CONFIRM, 0},  {74, MT_APP_KEY_CONFIRM, 1},
    {75, MT_APP_KEY_CONFIRM, 0}};

static const scen_key g_keys_bf_bridge_tabs[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {15, MT_APP_KEY_TAB_NEXT, 1}, {16, MT_APP_KEY_TAB_NEXT, 0}, {18, MT_APP_KEY_TAB_NEXT, 1},
    {19, MT_APP_KEY_TAB_NEXT, 0}, {22, MT_APP_KEY_DOWN, 1},     {23, MT_APP_KEY_DOWN, 0},
    {25, MT_APP_KEY_DOWN, 1},     {26, MT_APP_KEY_DOWN, 0},     {28, MT_APP_KEY_DOWN, 1},
    {29, MT_APP_KEY_DOWN, 0},     {31, MT_APP_KEY_DOWN, 1},     {32, MT_APP_KEY_DOWN, 0},
    {34, MT_APP_KEY_DOWN, 1},     {35, MT_APP_KEY_DOWN, 0},     {37, MT_APP_KEY_DOWN, 1},
    {38, MT_APP_KEY_DOWN, 0},     {40, MT_APP_KEY_DOWN, 1},     {41, MT_APP_KEY_DOWN, 0},
    {43, MT_APP_KEY_DOWN, 1},     {44, MT_APP_KEY_DOWN, 0},     {46, MT_APP_KEY_CONFIRM, 1},
    {47, MT_APP_KEY_CONFIRM, 0},  {220, MT_APP_KEY_CONFIRM, 1}, {221, MT_APP_KEY_CONFIRM, 0}};

/* T-101 (PP3): MAIN -> SETTINGS (вкладка «Ввод», строка «Устройство»), затем
 * выбор устройства стрелками RIGHT; присоединения/отключения — по кадрам. */
static const scen_key g_keys_hotplug[] = {
    {5, MT_APP_KEY_DOWN, 1},      {6, MT_APP_KEY_DOWN, 0},      {7, MT_APP_KEY_CONFIRM, 1},
    {8, MT_APP_KEY_CONFIRM, 0},   {12, MT_APP_KEY_TAB_NEXT, 1}, {13, MT_APP_KEY_TAB_NEXT, 0},
    {16, MT_APP_KEY_TAB_NEXT, 1}, {17, MT_APP_KEY_TAB_NEXT, 0}, {30, MT_APP_KEY_RIGHT, 1},
    {31, MT_APP_KEY_RIGHT, 0},    {60, MT_APP_KEY_RIGHT, 1},    {61, MT_APP_KEY_RIGHT, 0},
    {90, MT_APP_KEY_RIGHT, 1},    {91, MT_APP_KEY_RIGHT, 0}};

/* T-145/T-150: hot-plug с per-device калибровкой: B (неоткалиброван) -> попытка
 * старта открывает мастер калибровки (отменяем Esc); A (калиброван) -> полёт;
 * смена порта A; B снова -> блокировка/безопасный RC; нет устройств -> клавиатура
 * (исключение T-144); A возвращается -> калибровка подхвачена без перезапуска;
 * снова B -> блокировка. */
static const scen_key g_keys_hotplugcal[] = {
    {10, MT_APP_KEY_CONFIRM, 1}, {11, MT_APP_KEY_CONFIRM, 0}, {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},   {20, MT_APP_KEY_LEFT, 1},    {21, MT_APP_KEY_LEFT, 0},
    {32, MT_APP_KEY_CONFIRM, 1}, {33, MT_APP_KEY_CONFIRM, 0}, {50, MT_APP_KEY_BACK, 1},
    {51, MT_APP_KEY_BACK, 0},    {56, MT_APP_KEY_CONFIRM, 1}, {57, MT_APP_KEY_CONFIRM, 0}};

static const scen_ptr g_ptr_dblclick[] = {{20, 700, 400, 1, 1},  {21, 700, 400, 0, 1},
                                          {120, 700, 400, 1, 1}, {121, 700, 400, 0, 1},
                                          {125, 700, 400, 1, 1}, {126, 700, 400, 0, 1}};

/* T-094 (HR-002-2g): R в полёте после 3 с (раньше UI молча не открывал модалку
 * над FLIGHT) и R в паузе (раньше UI игнорировал R в PAUSE). Оба должны
 * перезапускать полёт (RESTART quick=1; из PAUSE — возврат во FLIGHT). */
static const scen_key g_keys_restart[] = {
    {5, MT_APP_KEY_CONFIRM, 1},  {6, MT_APP_KEY_CONFIRM, 0},   {10, MT_APP_KEY_CONFIRM, 1},
    {11, MT_APP_KEY_CONFIRM, 0}, {205, MT_APP_KEY_RESTART, 1}, {206, MT_APP_KEY_RESTART, 0},
    {212, MT_APP_KEY_PAUSE, 1},  {213, MT_APP_KEY_PAUSE, 0},   {216, MT_APP_KEY_RESTART, 1},
    {217, MT_APP_KEY_RESTART, 0}};

/* T-096: полёт как stage4 (CONFIRM 10, RIGHT 16, LEFT 20, CONFIRM 32), затем
 * ручное SNR прямо в полёте: -1 дБ (50), -1 дБ (54), +1 дБ (70) => 40→38→39. */
static const scen_key g_keys_snr[] = {
    {10, MT_APP_KEY_CONFIRM, 1},  {11, MT_APP_KEY_CONFIRM, 0},  {16, MT_APP_KEY_RIGHT, 1},
    {17, MT_APP_KEY_RIGHT, 0},    {20, MT_APP_KEY_LEFT, 1},     {21, MT_APP_KEY_LEFT, 0},
    {32, MT_APP_KEY_CONFIRM, 1},  {33, MT_APP_KEY_CONFIRM, 0},  {50, MT_APP_KEY_SNR_DOWN, 1},
    {51, MT_APP_KEY_SNR_DOWN, 0}, {54, MT_APP_KEY_SNR_DOWN, 1}, {55, MT_APP_KEY_SNR_DOWN, 0},
    {70, MT_APP_KEY_SNR_UP, 1},   {71, MT_APP_KEY_SNR_UP, 0}};

#define APP_PROFILE_SAMPLES 8192u

typedef struct {
    int enabled;
    uint32_t frames;
    uint64_t total_ns;
    uint64_t max_ns;
    uint64_t min_ns;
    uint32_t stalls_50ms;
    uint32_t stalls_100ms;
    uint32_t stalls_250ms;
    uint64_t prev_ns;
    uint32_t sample_count;
    uint32_t samples_us[APP_PROFILE_SAMPLES];
} app_profile;

/* T-121: диагностическое CPU-разложение кадра (--profile-cpu), не влияет на симуляцию. */
typedef struct {
    int enabled;
    uint64_t frames;
    uint64_t ticks;
    uint64_t t_hid_ns;
    uint64_t t_fc_rc_ns;
    uint64_t t_cp_ns;
    uint64_t t_sensors_ns;
    uint64_t t_fc_ns;
    uint64_t t_tick_ns;
    uint64_t t_pre_ns;
    uint64_t t_post_ticks_ns;
    uint64_t t_ui_update_ns;
    uint64_t t_ui_build_ns;
    uint64_t t_build_frame_ns;
    uint64_t t_render_ns;
    uint64_t t_swap_ns;
    uint64_t t_frame_ns;
} app_cpu_prof;

static app_cpu_prof g_cpu_prof;

static void app_cpu_prof_reset(int enabled) {
    memset(&g_cpu_prof, 0, sizeof(g_cpu_prof));
    g_cpu_prof.enabled = enabled;
}

static void app_cpu_prof_print(void) {
    const app_cpu_prof *c = &g_cpu_prof;
    double n;
    double other_ns;
    if (!c->enabled || c->frames == 0u)
        return;
    n = (double)c->frames;
    other_ns = (double)c->t_tick_ns - (double)c->t_hid_ns - (double)c->t_fc_rc_ns -
               (double)c->t_cp_ns - (double)c->t_sensors_ns - (double)c->t_fc_ns;
    printf("mt_app: PROFILE_CPU frames=%llu ticks=%llu tick_ms=%.3f hid_ms=%.3f "
           "fc_set_rc_ms=%.3f cp_step_ms=%.3f sensors_ms=%.3f fc_step_ms=%.3f "
           "tick_other_ms=%.3f pre_ms=%.3f post_ticks_ms=%.3f ui_update_ms=%.3f "
           "ui_build_ms=%.3f build_frame_ms=%.3f render_ms=%.3f swap_ms=%.3f "
           "frame_total_ms=%.3f\n",
           (unsigned long long)c->frames, (unsigned long long)c->ticks,
           (double)c->t_tick_ns / n / 1e6, (double)c->t_hid_ns / n / 1e6,
           (double)c->t_fc_rc_ns / n / 1e6, (double)c->t_cp_ns / n / 1e6,
           (double)c->t_sensors_ns / n / 1e6, (double)c->t_fc_ns / n / 1e6, other_ns / n / 1e6,
           (double)c->t_pre_ns / n / 1e6, (double)c->t_post_ticks_ns / n / 1e6,
           (double)c->t_ui_update_ns / n / 1e6, (double)c->t_ui_build_ns / n / 1e6,
           (double)c->t_build_frame_ns / n / 1e6, (double)c->t_render_ns / n / 1e6,
           (double)c->t_swap_ns / n / 1e6, (double)c->t_frame_ns / n / 1e6);
}

static void app_profile_frame(app_profile *p, uint64_t now_ns) {
    if (!p || !p->enabled)
        return;
    if (p->frames > 0u) {
        uint64_t d = (now_ns > p->prev_ns) ? (now_ns - p->prev_ns) : 0u;
        p->total_ns += d;
        if (d > p->max_ns)
            p->max_ns = d;
        if (p->frames == 1u || d < p->min_ns)
            p->min_ns = d;
        if (d > 50000000ull)
            p->stalls_50ms++;
        if (d > 100000000ull) {
            p->stalls_100ms++;
            if (p->stalls_100ms <= 10u)
                printf("mt_app: PROFILE_STALL frame=%u ms=%.2f\n", (unsigned)(p->frames + 1u),
                       (double)d / 1e6);
        }
        if (d > 250000000ull)
            p->stalls_250ms++;
        if (p->sample_count < APP_PROFILE_SAMPLES) {
            uint64_t us = (d + 500ull) / 1000ull;
            p->samples_us[p->sample_count++] = (us > 4000000000ull) ? 4000000000u : (uint32_t)us;
        }
    }
    p->prev_ns = now_ns;
    p->frames++;
}

static int app_profile_cmp_u32(const void *a, const void *b) {
    uint32_t va = *(const uint32_t *)a;
    uint32_t vb = *(const uint32_t *)b;
    return (va > vb) - (va < vb);
}

static double app_profile_percentile_ms(const app_profile *p, int pct) {
    uint32_t n = p->sample_count;
    static uint32_t sorted[APP_PROFILE_SAMPLES];
    uint32_t i;
    uint32_t idx;
    if (n == 0u)
        return 0.0;
    if (n > APP_PROFILE_SAMPLES)
        n = APP_PROFILE_SAMPLES;
    memcpy(sorted, p->samples_us, (size_t)n * sizeof(uint32_t));
    qsort(sorted, n, sizeof(uint32_t), app_profile_cmp_u32);
    idx = (uint32_t)(((uint64_t)(n - 1u) * (uint64_t)pct + 99ull) / 100ull);
    if (idx >= n)
        idx = n - 1u;
    i = idx;
    return (double)sorted[i] / 1000.0;
}

static const char *visibility_mode_name(app_visibility_mode m);
static double visibility_reported_strength(const app_options *o);

static void app_profile_print(const app_profile *p, const app_options *o) {
    uint32_t n;
    double mean_ms;
    if (!p || !p->enabled)
        return;
    n = (p->frames > 1u) ? (p->frames - 1u) : 0u;
    mean_ms = n ? ((double)p->total_ns / (double)n) / 1e6 : 0.0;
    printf("mt_app: PROFILE frames=%u mean_ms=%.3f median_ms=%.3f p95_ms=%.3f p99_ms=%.3f "
           "min_ms=%.3f max_ms=%.3f stalls_50ms=%u "
           "stalls_100ms=%u stalls_250ms=%u window_mode=%s internal_scale_pct=%d "
           "visibility=%s visibility_strength=%.3f\n",
           (unsigned)p->frames, mean_ms, app_profile_percentile_ms(p, 50),
           app_profile_percentile_ms(p, 95), app_profile_percentile_ms(p, 99),
           (double)p->min_ns / 1e6, (double)p->max_ns / 1e6, (unsigned)p->stalls_50ms,
           (unsigned)p->stalls_100ms, (unsigned)p->stalls_250ms,
           mt_app_window_mode_name(o ? o->window_mode : MT_APP_WINDOW_WINDOW),
           o ? o->internal_scale_pct : 100, o ? visibility_mode_name(o->visibility_mode) : "off",
           o ? visibility_reported_strength(o) : 0.0);
}

static const char *scenario_name(app_scenario s) {
    switch (s) {
    case SCEN_STAGE4:
        return "stage4";
    case SCEN_STAGE4_BANDO:
        return "stage4-bando";
    case SCEN_SETTINGS:
        return "settings";
    case SCEN_CALIB:
        return "calib";
    case SCEN_INPUT:
        return "input";
    case SCEN_QUIT:
        return "quit";
    case SCEN_SELECT:
        return "select";
    case SCEN_SNR:
        return "snr";
    case SCEN_RESTART:
        return "restart";
    case SCEN_DBLCLICK:
        return "dblclick";
    case SCEN_SETTINGS_GFX:
        return "settings-gfx";
    case SCEN_CALRESET:
        return "calreset";
    case SCEN_CALBLOCK:
        return "calblock";
    case SCEN_CALBLOCK_RESUME:
        return "calblock-resume";
    case SCEN_BINDINGS:
        return "bindings";
    case SCEN_HOTPLUG:
        return "hotplug";
    case SCEN_HOTPLUG_CAL:
        return "hotplugcal";
    case SCEN_BF_BRIDGE:
        return "bf-bridge";
    case SCEN_BF_BRIDGE_BG:
        return "bf-bridge-bg";
    case SCEN_BF_BRIDGE_TABS:
        return "bf-bridge-tabs";
    case SCEN_BF_BRIDGE_SAVE:
        return "bf-bridge-save";
    case SCEN_GFX_PRESETS:
        return "gfx-presets";
    case SCEN_LOADING:
        return "loading";
    case SCEN_CAMERA:
        return "camera";
    case SCEN_RX_ALWAYS:
        return "rx-always";
    case SCEN_FLIGHT_LOG:
        return "flight-log";
    case SCEN_FLIGHT_LOG_CYCLE:
        return "flight-log-cycle";
    case SCEN_FLIGHT_LOG_CYCLE_CRASH:
        return "flight-log-cycle-crash";
    case SCEN_FLIGHT_LOG_EARLY_CRASH:
        return "flight-log-early-crash";
    case SCEN_FLIGHT_LOG_SHORT:
        return "flight-log-short";
    case SCEN_FLIGHT_LOG_HOT:
        return "flight-log-hot";
    case SCEN_FLIGHT_LOG_HOT_ON:
        return "flight-log-hot-on";
    case SCEN_FLIGHT_LOG_FULL:
        return "flight-log-fullthrottle";
    case SCEN_RX_BRIDGE:
        return "rx-bridge";
    case SCEN_OPTICS_OFF_LOAD:
        return "optics-off-load";
    case SCEN_OPTICS_OFF_RESUME:
        return "optics-off-resume";
    case SCEN_OFF_RELOAD:
        return "off-reload";
    case SCEN_BANDO5_OFF:
        return "bando5-off";
    case SCEN_POST_SCREEN:
        return "post-screen";
    case SCEN_DRONE_CONTROL:
        return "drone-control";
    case SCEN_AUDIO_SETTINGS:
        return "audio-settings";
    case SCEN_ESC_CONFIG:
        return "esc-config";
    case SCEN_ESC_RESET:
        return "esc-reset";
    case SCEN_ESC_BRIDGE:
        return "esc-bridge";
    case SCEN_HUD_F3:
        return "hud-f3";
    case SCEN_VTX_SNR:
        return "vtx-snr";
    case SCEN_VTX_SNR_RESET:
        return "vtx-snr-reset";
    case SCEN_T206_PRESETS:
        return "t206-presets";
    case SCEN_T206_LEVELS:
        return "t206-levels";
    case SCEN_AUTOTEST_AXES:
        return "autotest-axes";
    case SCEN_AUTOTEST_ACRO:
        return "autotest-acro";
    default:
        return "none";
    }
}

static int scenario_default_frames(app_scenario s) {
    switch (s) {
    case SCEN_STAGE4:
        return 140;
    case SCEN_STAGE4_BANDO:
        return 140;
    case SCEN_SETTINGS:
        return 70;
    case SCEN_SETTINGS_GFX:
        return 160;
    case SCEN_CALIB:
        return 200;
    case SCEN_INPUT:
        return 80;
    case SCEN_QUIT:
        return 30;
    case SCEN_SELECT:
        return 60;
    case SCEN_SNR:
        return 100;
    case SCEN_RESTART:
        return 230;
    case SCEN_DBLCLICK:
        return 160;
    case SCEN_CALRESET:
        return 80;
    case SCEN_CALBLOCK:
        return 220;
    case SCEN_CALBLOCK_RESUME:
        return 120;
    case SCEN_BINDINGS:
        return 160;
    case SCEN_HOTPLUG:
        return 190;
    case SCEN_HOTPLUG_CAL:
        return 220;
    case SCEN_BF_BRIDGE:
        return 180;
    case SCEN_BF_BRIDGE_BG:
        return 420;
    case SCEN_BF_BRIDGE_TABS:
        return 260;
    case SCEN_BF_BRIDGE_SAVE:
        return 220;
    case SCEN_GFX_PRESETS:
        return 100;
    case SCEN_LOADING:
        return 40;
    case SCEN_CAMERA:
        return 260;
    case SCEN_RX_ALWAYS:
        return 120;
    case SCEN_FLIGHT_LOG:
        return 60;
    case SCEN_FLIGHT_LOG_CYCLE:
        return 560;
    case SCEN_FLIGHT_LOG_CYCLE_CRASH:
    case SCEN_FLIGHT_LOG_EARLY_CRASH:
        return 720;
    case SCEN_FLIGHT_LOG_SHORT:
        return 180;
    case SCEN_FLIGHT_LOG_HOT:
    case SCEN_FLIGHT_LOG_HOT_ON:
        return 560;
    case SCEN_FLIGHT_LOG_FULL:
        return 320;
    case SCEN_RX_BRIDGE:
        return 360;
    case SCEN_OPTICS_OFF_LOAD:
        return 120;
    case SCEN_OPTICS_OFF_RESUME:
        return 150;
    case SCEN_OFF_RELOAD:
    case SCEN_BANDO5_OFF:
        return 150;
    case SCEN_POST_SCREEN:
        return 135;
    case SCEN_DRONE_CONTROL:
        return 210;
    case SCEN_AUDIO_SETTINGS:
        return 135;
    case SCEN_ESC_CONFIG:
        return 90;
    case SCEN_ESC_RESET:
        return 85;
    case SCEN_ESC_BRIDGE:
        return 180;
    case SCEN_HUD_F3:
        return 90;
    case SCEN_VTX_SNR:
        return 230;
    case SCEN_VTX_SNR_RESET:
        return 110;
    case SCEN_T206_PRESETS:
    case SCEN_T206_LEVELS:
        return 120;
    case SCEN_AUTOTEST_AXES:
        return 1900;
    case SCEN_AUTOTEST_ACRO:
        return 3000;
    default:
        return 60;
    }
}

/* --------------------------------------------------------------- PNG out */

static uint32_t png_crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    size_t i;
    crc = ~crc;
    for (i = 0; i < len; i++) {
        uint32_t mask;
        int k;
        crc ^= (uint32_t)data[i];
        for (k = 0; k < 8; k++) {
            mask = (uint32_t)(-(int32_t)(crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static uint32_t png_adler32_update(uint32_t adler, const uint8_t *data, size_t len) {
    uint32_t a = adler & 0xFFFFu;
    uint32_t b = (adler >> 16) & 0xFFFFu;
    size_t i;
    for (i = 0; i < len; i++) {
        a += data[i];
        if (a >= 65521u)
            a -= 65521u;
        b += a;
        if (b >= 65521u)
            b -= 65521u;
    }
    return (b << 16) | a;
}

static void png_put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFu);
    p[1] = (uint8_t)((v >> 16) & 0xFFu);
    p[2] = (uint8_t)((v >> 8) & 0xFFu);
    p[3] = (uint8_t)(v & 0xFFu);
}

static int png_fwrite_chunk(FILE *f, const char *tag, const uint8_t *data, size_t len) {
    uint8_t len_be[4];
    uint8_t crc_be[4];
    uint32_t crc;
    png_put_be32(len_be, (uint32_t)len);
    crc = png_crc32_update(0u, (const uint8_t *)tag, 4u);
    if (data && len > 0u)
        crc = png_crc32_update(crc, data, len);
    png_put_be32(crc_be, crc);
    if (fwrite(len_be, 1u, 4u, f) != 4u)
        return 0;
    if (fwrite(tag, 1u, 4u, f) != 4u)
        return 0;
    if (len > 0u && data && fwrite(data, 1u, len, f) != len)
        return 0;
    if (fwrite(crc_be, 1u, 4u, f) != 4u)
        return 0;
    return 1;
}

static int write_png_rgb(const char *path, int width, int height, const uint8_t *rgba, int stride) {
    size_t row_bytes = (size_t)width * 3u;
    size_t raw_len = (size_t)height * (row_bytes + 1u);
    uint8_t *raw = (uint8_t *)malloc(raw_len ? raw_len : 1u);
    uint8_t *z;
    size_t max_blocks;
    size_t zlen;
    size_t zp = 0u;
    size_t off = 0u;
    uint32_t adler;
    FILE *f;
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    uint8_t ihdr[13];
    int ok;
    int y;
    if (!raw)
        return 0;
    for (y = 0; y < height; y++) {
        uint8_t *dst = raw + (size_t)y * (row_bytes + 1u);
        const uint8_t *src = rgba + (size_t)y * (size_t)stride;
        int x;
        dst[0] = 0u;
        for (x = 0; x < width; x++) {
            dst[1 + (size_t)x * 3u + 0u] = src[(size_t)x * 4u + 0u];
            dst[1 + (size_t)x * 3u + 1u] = src[(size_t)x * 4u + 1u];
            dst[1 + (size_t)x * 3u + 2u] = src[(size_t)x * 4u + 2u];
        }
    }
    max_blocks = (raw_len + 65534u) / 65535u;
    zlen = 2u + max_blocks * 5u + raw_len + 4u;
    z = (uint8_t *)malloc(zlen ? zlen : 1u);
    if (!z) {
        free(raw);
        return 0;
    }
    z[zp++] = 0x78u;
    z[zp++] = 0x01u;
    while (off < raw_len) {
        size_t chunk = raw_len - off;
        uint16_t nlen;
        int last;
        if (chunk > 65535u)
            chunk = 65535u;
        last = (off + chunk >= raw_len) ? 1 : 0;
        z[zp++] = (uint8_t)(last ? 1u : 0u);
        z[zp++] = (uint8_t)(chunk & 0xFFu);
        z[zp++] = (uint8_t)((chunk >> 8) & 0xFFu);
        nlen = (uint16_t)(~(uint16_t)chunk);
        z[zp++] = (uint8_t)(nlen & 0xFFu);
        z[zp++] = (uint8_t)((nlen >> 8) & 0xFFu);
        memcpy(z + zp, raw + off, chunk);
        zp += chunk;
        off += chunk;
    }
    adler = png_adler32_update(1u, raw, raw_len);
    z[zp++] = (uint8_t)((adler >> 24) & 0xFFu);
    z[zp++] = (uint8_t)((adler >> 16) & 0xFFu);
    z[zp++] = (uint8_t)((adler >> 8) & 0xFFu);
    z[zp++] = (uint8_t)(adler & 0xFFu);
    free(raw);
    f = fopen(path, "wb");
    if (!f) {
        free(z);
        return 0;
    }
    png_put_be32(ihdr + 0, (uint32_t)width);
    png_put_be32(ihdr + 4, (uint32_t)height);
    ihdr[8] = 8u;
    ihdr[9] = 2u;
    ihdr[10] = 0u;
    ihdr[11] = 0u;
    ihdr[12] = 0u;
    ok = fwrite(sig, 1u, 8u, f) == 8u;
    ok = ok && png_fwrite_chunk(f, "IHDR", ihdr, sizeof(ihdr));
    ok = ok && png_fwrite_chunk(f, "IDAT", z, zp);
    ok = ok && png_fwrite_chunk(f, "IEND", NULL, 0u);
    if (fclose(f) != 0)
        ok = 0;
    free(z);
    return ok;
}

/* ----------------------------------------------------------- sim/scene */

static void rc_frame_to_fc(const mt_rc_frame *in, fc_rc_input *out) {
    app_rc_frame_to_fc(in, out);
}

/* T-098/T-250 (Q12): режим стиков реально меняет назначение осей полёта
 * (общий паритетный helper с web: app_rc_map.h). hid_to_rc:
 * rc_us[0]=roll, [1]=pitch, [2]=yaw, [3]=throttle (Mode 2 по умолчанию). */
static void app_apply_stick_mode(const app_ctx *ctx, mt_rc_frame *rf) {
    app_rc_apply_stick_mode(rf, ctx->settings.s.stick_mode);
}

/* T-164: передать обновлённый RC-вход (ctx->sim.rc) в FC без полётного
 * тика/физики: MSP_RC (Configurator, автодетект стика/режима) видит актуальные
 * каналы в меню, паузе, неактивном и свёрнутом окне. */
static void app_service_rc(app_ctx *ctx) {
    if (!ctx || !ctx->sim.fc)
        return;
    if (ctx->uist.screen == UI_SCREEN_CALIBRATION ||
        ctx->uist.screen == UI_SCREEN_BINDINGS)
        return;
    fc_set_rc(ctx->sim.fc, &ctx->sim.rc);
    (void)fc_service_rc(ctx->sim.fc);
}

/* T-162: один тик физического RC-входа (hid_tick_begin -> hid_to_rc ->
 * stick_mode -> sim.rc). Вызывается всегда, когда есть способ ввода: в
 * полёте, меню, паузе, неактивном/свёрнутом окне. Игровые действия (UI,
 * полётный тик FC/физики) при этом остаются отдельными и не идут в
 * неподходящих экранах. На экранах калибровки/привязок сырые сэмплы
 * забирает мастер через hid_poll_raw, поэтому hid_tick_begin пропускается.
 * Возвращает 1, если hid_tick_begin выполнен успешно. */
static int app_input_tick(app_ctx *ctx) {
    mt_input_tick_sample ts;
    mt_rc_frame rf;
    fc_rc_input prev;
    uint64_t prev_changes;
    int ok = 0;
    if (!ctx || !ctx->hid_ready)
        return 0;
    if (ctx->uist.screen == UI_SCREEN_CALIBRATION ||
        ctx->uist.screen == UI_SCREEN_BINDINGS) {
        /* T-250: клавиатурный fallback тоже даёт сырые сэмплы мастеру калибровки. */
        hid__keyboard_poll_raw((mt_tick_t)ctx->app_tick);
        return 0;
    }
    memset(&ts, 0, sizeof(ts));
    memset(&rf, 0, sizeof(rf));
    prev = ctx->sim.rc;
    prev_changes = ctx->hid_live_changes;
    if (hid_tick_begin((mt_tick_t)ctx->app_tick, &ts) == 0) {
        ok = 1;
        if (ctx->hid_cal_blocked) {
            /* T-144: неоткалиброванный пульт — стики/ARM заблокированы,
             * в FC/симуляцию уходит безопасный нейтральный кадр. */
            app_hid_safe_rc(&rf);
            rc_frame_to_fc(&rf, &ctx->sim.rc);
        } else {
            hid_to_rc(&ts, &rf);
            app_apply_stick_mode(ctx, &rf);
            rc_frame_to_fc(&rf, &ctx->sim.rc);
        }
    } else {
        /* T-145: сбой HID-тика/отключение — безопасный нейтральный RC
         * вместо удержания последнего кадра стиков. */
        app_hid_safe_rc(&rf);
        rc_frame_to_fc(&rf, &ctx->sim.rc);
    }
    ctx->hid_live_ticks++;
    if (memcmp(&prev, &ctx->sim.rc, sizeof(prev)) != 0) {
        ctx->hid_live_changes++;
        /* Лог изменений RC вне полёта (в полёте — сводка rc_*_us) с
         * ограничением частоты, чтобы не спамить при плавном клавиатурном
         * вводе. */
        if ((!ctx->uist.screen || ctx->uist.screen != UI_SCREEN_FLIGHT ||
             ctx->focus_lost || ctx->sim_minimized) &&
            (ctx->hid_live_changes != prev_changes) &&
            (ctx->hid_live_log_tick == 0u ||
             ctx->app_tick >= ctx->hid_live_log_tick + 800u)) {
            uint64_t pack = (uint64_t)ctx->sim.rc.rc_us[0] |
                            ((uint64_t)ctx->sim.rc.rc_us[1] << 16) |
                            ((uint64_t)ctx->sim.rc.rc_us[2] << 32) |
                            ((uint64_t)ctx->sim.rc.rc_us[3] << 48);
            if (pack != ctx->rc_live_logged_pack || ctx->hid_live_log_tick == 0u) {
                ctx->rc_live_logged_pack = pack;
                ctx->hid_live_log_tick = ctx->app_tick;
                printf("mt_app: RC_LIVE screen=%s focus=%d minimized=%d "
                       "thr_us=%u roll_us=%u pitch_us=%u yaw_us=%u arm_us=%u "
                       "live_ticks=%llu live_changes=%llu\n",
                       ctx->uist.screen ? ui_screen_id(ctx->uist.screen) : "none",
                       ctx->focus_lost ? 0 : 1, ctx->sim_minimized ? 1 : 0,
                       (unsigned)ctx->sim.rc.rc_us[2], (unsigned)ctx->sim.rc.rc_us[0],
                       (unsigned)ctx->sim.rc.rc_us[1], (unsigned)ctx->sim.rc.rc_us[3],
                       (unsigned)ctx->sim.rc.rc_us[4],
                       (unsigned long long)ctx->hid_live_ticks,
                       (unsigned long long)ctx->hid_live_changes);
            }
        }
    }
    return ok;
}

static void sim_step_tick(app_ctx *ctx, int hid_tick_enabled) {
    app_sim *s = &ctx->sim;
    cp_esc_input in;
    fc_sensors fs;
    uint64_t t0 = 0u;
    uint64_t ta = 0u;
    uint64_t tb = 0u;
    if (g_cpu_prof.enabled) {
        t0 = mt_app_now_ns();
        ta = t0;
    }
    if (hid_tick_enabled && ctx->hid_ready) {
        if (app_input_tick(ctx)) {
            ctx->hid_ticks++;
            if (ctx->hid_cal_blocked)
                ctx->hid_cal_blocked_ticks++;
        }
    }
    if (g_cpu_prof.enabled) {
        tb = mt_app_now_ns();
        g_cpu_prof.t_hid_ns += tb - ta;
        ta = tb;
    }
    fc_set_rc(s->fc, &s->rc);
    if (g_cpu_prof.enabled) {
        tb = mt_app_now_ns();
        g_cpu_prof.t_fc_rc_ns += tb - ta;
        ta = tb;
    }
    memset(&in, 0, sizeof(in));
    if (s->have_out) {
        int k;
        for (k = 0; k < 4; k++)
            in.dshot[k] = s->fcout.dshot[k];
        in.dshot_valid = 0x0Fu;
    }
    /* T-006: BF DShot-команды (beacon 1..5, save settings и т.п.) -> ESC на
     * следующем тике как валидный кадр команды для целевых моторов. */
    {
        fc_sitl_dshot_cmd cmd;
        while (fc_sitl_dshot_cmd_pop(&cmd)) {
            int k;
            for (k = 0; k < 4; k++) {
                if (cmd.motor_mask & (uint8_t)(1u << k))
                    in.dshot[k] = cmd.command;
            }
            if (cmd.motor_mask != 0u)
                in.dshot_valid = 0x0Fu;
            printf("mt_app: DSHOT_CMD command=%u motors=0x%02x tick=%llu\n",
                   (unsigned)cmd.command, (unsigned)cmd.motor_mask,
                   (unsigned long long)ctx->app_tick);
        }
    }
    cp_step(s->world, &in, &s->st);
    /* T-006: реальные события Bluejay ESC -> аудио/настройки (SAVE_SETTINGS). */
    {
        cp_esc_event ev;
        while (cp_world_poll_esc_event(s->world, &ev) == 1) {
            app_audio_output_push_esc_event(&ctx->audio_out, (mt_tick_t)ctx->app_tick,
                                            ev.kind, ev.tone_id, ev.freq_hz,
                                            ev.duration_ms, ev.strength);
            if (ev.kind == (uint8_t)CP_ESC_EV_SAVE_SETTINGS) {
                int ch = app_esc_settings_on_event(&ctx->settings.esc, &ev);
                int ok = 0;
                if (ch > 0) {
                    char eerr[128];
                    eerr[0] = '\0';
                    ok = app_esc_settings_save(&ctx->settings.esc, eerr, sizeof(eerr)) == 0 ? 1 : 0;
                }
                printf("mt_app: ESC_EVENT_SAVE esc=%u direction=%u changed=%d saved=%d\n",
                       (unsigned)ev.esc_index, (unsigned)ev.tone_id, ch, ok);
            }
        }
    }
    if (g_cpu_prof.enabled) {
        tb = mt_app_now_ns();
        g_cpu_prof.t_cp_ns += tb - ta;
        ta = tb;
    }
    if ((s->st.flags & CP_STATE_FLAG_CRASHED) != 0u) {
        if (!ctx->was_crashed) {
            char detail[96];
            ctx->crash_count++;
            snprintf(detail, sizeof(detail), "count=%u", (unsigned)ctx->crash_count);
            app_flight_log_event(&ctx->flog, "crash", detail);
            printf("mt_app: CRASH count=%u\n", (unsigned)ctx->crash_count);
            /* T-212: crash — немедленный force disarm FC (ARM снят, моторы 0,
             * arm_lock до AUX low); системный disarm не завершает полёт. */
            if (fc_force_disarm(s->fc) != 0) {
                ctx->force_disarm_active = 1u;
                ctx->rearm_low_until = s->fc_tick + 4000ull;
                printf("mt_app: FORCE_DISARM reason=crash count=%u\n",
                       (unsigned)ctx->crash_count);
            }
        }
        ctx->was_crashed = 1u;
    } else {
        ctx->was_crashed = 0u;
    }
    if ((s->st.flags & CP_STATE_FLAG_RESPAWNED) != 0u) {
        char detail[96];
        ctx->respawn_count++;
        snprintf(detail, sizeof(detail), "count=%u", (unsigned)ctx->respawn_count);
        app_flight_log_event(&ctx->flog, "respawn", detail);
        printf("mt_app: RESPAWN count=%u\n", (unsigned)ctx->respawn_count);
        /* T-001: на respawn повторно применить настройки ESC (вне cp_step,
         * детерминированная точка; при неактивных настройках — no-op). */
        (void)app_esc_apply_world(ctx, s->world, ctx->preset_path_storage);
        /* T-152/T-212: cb_respawn() телепортирует физику без перезагрузки FC —
         * force disarm (идемпотентно) + сброс AHRS/PID/фильтров/overflow;
         * MSP-мост не рвём. Сценарии синтезируют AUX low->high. */
        if (fc_on_respawn(s->fc) != 0) {
            ctx->force_disarm_active = 1u;
            ctx->rearm_low_until = s->fc_tick + 2400ull;
            printf("mt_app: FC_RESPAWN_RESET respawns=%u\n", (unsigned)ctx->respawn_count);
        }
    }
    mt_sim_fc_fill_sensors(&s->st, s->fc_tick, &fs);
    if (g_cpu_prof.enabled) {
        tb = mt_app_now_ns();
        g_cpu_prof.t_sensors_ns += tb - ta;
        ta = tb;
    }
    fc_step(s->fc, &fs, &s->fcout);
    /* T-006: реальные фронты BF-бипера -> as_trigger_beeper (FC buzzer). */
    {
        fc_sitl_beeper_event bev;
        while (fc_sitl_beeper_pop(&bev)) {
            app_audio_output_push_beeper_edge(&ctx->audio_out, (mt_tick_t)ctx->app_tick,
                                              bev.time_us, bev.on ? 1 : 0, bev.freq_hz,
                                              fc_sitl_beeper_mode_name(bev.mode));
        }
    }
    if (g_cpu_prof.enabled) {
        tb = mt_app_now_ns();
        g_cpu_prof.t_fc_ns += tb - ta;
        g_cpu_prof.t_tick_ns += tb - t0;
        g_cpu_prof.ticks++;
    }
    s->have_out = 1;
    s->fc_tick++;
    s->tick_count++;
    app_flight_log_on_tick(ctx);
    /* T-258: телеметрия/события звука каждый тик (8 кГц): as_push_telemetry,
     * ARM/DISARM, краш/удар/респавн, failsafe/батарея -> бипер. */
    app_audio_output_push_tick(&ctx->audio_out, &s->st, (mt_tick_t)ctx->app_tick,
                               (s->fcout.status_flags & FC_STATUS_ARMED) ? 1 : 0,
                               s->fcout.status_flags, ctx->desc.body.crash_energy_j);
    if (s->st.nan_count > 0)
        s->nan_count = (uint32_t)s->st.nan_count;
}

static int cp_state_finite(const cp_state *st) {
    int i;
    if (!vec3_finite(st->pose.pos) || !quat_finite(st->pose.rot) || !vec3_finite(st->pose.vel) ||
        !vec3_finite(st->pose.ang_vel) || !vec3_finite(st->accel_body) ||
        !vec3_finite(st->gyro_body)) {
        return 0;
    }
    if (!f32_finite(st->vbat_v) || !f32_finite(st->ibat_a) || !f32_finite(st->soc) ||
        !f32_finite(st->airspeed_m_s) || !f32_finite(st->g_load) || !f32_finite(st->height_agl_m)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        if (!f32_finite(st->rpm[i]) || !f32_finite(st->erpm[i]) ||
            !f32_finite(st->motor_cmd_applied[i])) {
            return 0;
        }
    }
    return 1;
}

static int rr_camera_finite(const rr_camera *c) {
    int i;
    for (i = 0; i < 16; i++) {
        if (!f32_finite(c->view[i]) || !f32_finite(c->proj[i]))
            return 0;
    }
    if (!f32_finite(c->fov_deg) || !f32_finite(c->cam_tilt_deg) || !f32_finite(c->lens_k1) ||
        !f32_finite(c->lens_k2) || !vec3_finite(c->pos) || !vec3_finite(c->forward) ||
        !f32_finite(c->near_m) || !f32_finite(c->far_m) || !f32_finite(c->aspect)) {
        return 0;
    }
    return 1;
}

static int analog_finite(const mt_analog_params *a) {
    size_t n = offsetof(mt_analog_params, flags) / sizeof(float);
    size_t i;
    if (n > sizeof(mt_analog_params) / sizeof(float))
        return 0;
    for (i = 0; i < n; i++) {
        float v;
        memcpy(&v, (const char *)a + i * sizeof(float), sizeof(v));
        if (!f32_finite(v))
            return 0;
    }
    return 1;
}

static void build_rr_camera(rr_camera *cam, const mt_cam_view *v, const mt_lens_desc *lens,
                            const mt_cam_rig *rig, int width, int height) {
    float aspect = (width > 0 && height > 0) ? (float)width / (float)height : 1.0f;
    float near_m = (v->near_m > 0.0f) ? v->near_m : MT_CAM_NEAR_M;
    float far_m = (v->far_m > near_m) ? v->far_m : MT_CAM_FAR_M;
    float fov =
        (v->hfov_deg > 1.0f && v->hfov_deg < 179.0f) ? v->hfov_deg : MT_CAM_HFOV_DEFAULT_DEG;
    float fovx = fov * (APP_PI / 180.0f);
    float fy = 1.0f / tanf(fovx * 0.5f);
    mt_vec3 fwd_local;
    mt_vec3 fwd;
    memset(cam, 0, sizeof(*cam));
    memcpy(cam->view, v->view, sizeof(cam->view));
    cam->proj[0] = fy / aspect;
    cam->proj[5] = fy;
    cam->proj[10] = -(far_m + near_m) / (far_m - near_m);
    cam->proj[11] = -1.0f;
    cam->proj[14] = -2.0f * far_m * near_m / (far_m - near_m);
    cam->fov_deg = fov;
    cam->cam_tilt_deg = rig ? rig->tilt_deg : 0.0f;
    cam->lens_k1 = lens ? lens->k1 : 0.0f;
    cam->lens_k2 = lens ? lens->k2 : 0.0f;
    cam->pos = v->pos;
    fwd_local.x = 0.0f;
    fwd_local.y = 0.0f;
    fwd_local.z = -1.0f;
    mt_quat_rotate_vec3(&fwd, v->rot, fwd_local);
    cam->forward = fwd;
    cam->near_m = near_m;
    cam->far_m = far_m;
    cam->aspect = aspect;
}

static void app_scene_defaults(app_ctx *ctx) {
    char lerr[128];
    mt_lens_default(&ctx->scene.lens);
    (void)mt_lens_solve(&ctx->scene.lens, lerr, sizeof(lerr));
    memset(&ctx->scene.rig, 0, sizeof(ctx->scene.rig));
    ctx->scene.rig.tilt_deg = MT_CAM_TILT_DEFAULT_DEG;
    ctx->scene.rig.shutter_s = 1.0f / 120.0f;
    ctx->scene.rig.readout_s = 1.0f / 90.0f;
    ctx->scene.rig.vib_gain = 0.5f;
    mt_cam_vib_init(&ctx->scene.vib);
    mt_vl_config_default(&ctx->scene.vl_cfg);
    mt_vl_state_init(&ctx->scene.vl_state);
}

static int resolve_preset_by_id(const app_ctx *ctx, uint32_t id, char *buf, size_t cap) {
    const char *name;
    if (ctx && ctx->presets.count > 0) {
        if (id >= (uint32_t)ctx->presets.count)
            return 0;
        if (snprintf(buf, cap, "%s", ctx->presets.items[id].path) >= (int)cap)
            return 0;
        return 1;
    }
    switch (id % 3u) {
    case 0u:
        name = "drone_3_cinewhoop.json";
        break;
    case 1u:
        name = "drone_5_freestyle.json";
        break;
    default:
        name = "drone_7_longrange.json";
        break;
    }
    {
        char rel[256];
        if (snprintf(rel, sizeof(rel), "%s/%s", MT_PRESETS_DIR, name) >= (int)sizeof(rel))
            return 0;
        return app_paths_resolve(buf, cap, rel);
    }
}

static int resolve_level_by_id(const app_ctx *ctx, uint32_t id, char *buf, size_t cap) {
    if (!ctx || id >= (uint32_t)ctx->levels.count)
        return 0;
    if (snprintf(buf, cap, "%s", ctx->levels.items[id].path) >= (int)cap)
        return 0;
    return 1;
}

static int preset_id_from_path(const app_ctx *ctx, const char *path) {
    if (ctx && ctx->presets.count > 0) {
        int idx;
        if (path) {
            idx = app_presets_find_path(&ctx->presets, path);
            if (idx < 0)
                idx = app_presets_find_id(&ctx->presets, path);
            if (idx >= 0)
                return idx;
            if (strcmp(path, "3") == 0 || strstr(path, "drone_3_cinewhoop")) {
                idx = app_presets_find_id(&ctx->presets, "drone_3_cinewhoop");
                if (idx >= 0)
                    return idx;
            }
            if (strcmp(path, "7") == 0 || strstr(path, "drone_7_longrange")) {
                idx = app_presets_find_id(&ctx->presets, "drone_7_longrange");
                if (idx >= 0)
                    return idx;
            }
            if (strcmp(path, "5") == 0 || strstr(path, "drone_5_freestyle")) {
                idx = app_presets_find_id(&ctx->presets, "drone_5_freestyle");
                if (idx >= 0)
                    return idx;
            }
            if (strstr(path, "drone_5_racing")) {
                idx = app_presets_find_id(&ctx->presets, "drone_5_racing");
                if (idx >= 0)
                    return idx;
            }
            if (strstr(path, "drone_7_racing")) {
                idx = app_presets_find_id(&ctx->presets, "drone_7_racing");
                if (idx >= 0)
                    return idx;
            }
            if (strcmp(path, "75") == 0 || strstr(path, "drone_tinywhoop_75")) {
                idx = app_presets_find_id(&ctx->presets, "drone_tinywhoop_75");
                if (idx >= 0)
                    return idx;
            }
        }
        idx = app_presets_find_id(&ctx->presets, "drone_5_freestyle");
        return idx >= 0 ? idx : 0;
    }
    if (!path)
        return 1;
    if (strstr(path, "drone_3") || strcmp(path, "3") == 0)
        return 0;
    if (strstr(path, "drone_7") || strcmp(path, "7") == 0)
        return 2;
    return 1;
}

static int level_id_from_path(const app_ctx *ctx, const char *path) {
    int idx;
    if (!ctx || !path)
        return 0;
    idx = app_levels_find_path(&ctx->levels, path);
    return idx >= 0 ? idx : 0;
}

static int scene_load_level_mem(app_ctx *ctx, const char *path, int gl_ready) {
    size_t sz = 0u;
    uint8_t *bytes;
    rr_level_gpu *nlvl = NULL;
    rr_status rst;
    uint32_t nid = 0u;
    bytes = slurp_file(path, &sz);
    if (!bytes) {
        err_msg("MT-E-IO-NOTFOUND", "cannot read level %s", path);
        return 3;
    }
    rst = (rr_status)rr_level_load(bytes, sz, &nlvl);
    if (rst != RR_OK) {
        err_msg("MT-E-FORMAT", "cannot load level %s: %s (%s)", path, rr_status_string(rst),
                rr_last_error());
        free(bytes);
        return (rst == RR_ERR_NOMEM) ? 4 : 1;
    }
    if (gl_ready) {
        rst = (rr_status)rr_upload_level(nlvl);
        if (rst != RR_OK) {
            err_msg("MT-E-RENDER", "rr_upload_level failed: %s (%s)", rr_status_string(rst),
                    rr_last_error());
            rr_level_free(nlvl);
            free(bytes);
            return 1;
        }
        nid = rr_level_id();
        if (nid == 0u) {
            err_msg("MT-E-RENDER", "rr_level_id returned 0 after upload");
            rr_level_free(nlvl);
            free(bytes);
            return 1;
        }
    }
    free(ctx->level_bytes);
    if (ctx->level)
        rr_level_free(ctx->level);
    ctx->level_bytes = bytes;
    ctx->level_size = sz;
    ctx->level = nlvl;
    ctx->scene.level = nlvl;
    if (gl_ready)
        ctx->scene.level_id = nid;
    snprintf(ctx->level_path_storage, sizeof(ctx->level_path_storage), "%s", path);
    ctx->opt.level_path = ctx->level_path_storage;
    return 0;
}

/* T-086 (HR-001-02): дрон стартует на опоре (земле/площадке), а не в воздухе.
 * SPWN уровней задаёт стартовую точку над землёй (altitude_agl_m); для физики
 * центр корпуса ставится на высоту опоры под точкой спавна (raycast вниз по
 * COLL уровня, fallback — ground_y_m пресета) + габарит корпуса/пропов.
 * Ориентация (yaw) из SPWN сохраняется. */
static mt_vec3 app_ground_spawn_pos(const rr_level_gpu *level, const cp_desc *desc, mt_vec3 pos) {
    float rest = desc->body.body_radius_m;
    float support_y = desc->body.ground_y_m;
    float org[3];
    float dir[3];
    rr_ray_hit hit;
    mt_status rst;

    if ((desc->body.collision_mask & CB_COL_PROPS) != 0u && desc->body.prop_hit_radius_m > rest) {
        rest = desc->body.prop_hit_radius_m;
    }
    if (!(rest > 0.0f) || !f32_finite(rest))
        rest = 0.05f;
    org[0] = pos.x;
    org[1] = pos.y + 0.05f;
    org[2] = pos.z;
    dir[0] = 0.0f;
    dir[1] = -1.0f;
    dir[2] = 0.0f;
    memset(&hit, 0, sizeof(hit));
    hit.struct_size = (uint32_t)sizeof(hit);
    if (level) {
        rst = rr_level_raycast(level, org, dir, 200.0f, &hit);
        if (rst == MT_OK && hit.normal[1] > 0.9f && hit.t > 1.0e-4f && f32_finite(hit.point[1]) &&
            hit.point[1] <= pos.y + 0.01f)
            support_y = hit.point[1];
    }
    pos.y = support_y + rest;
    return pos;
}

/* T-149: этап PRESET — чтение/валидация пресета, video_link, спавн, FC-конфиг. */
static int app_preset_prepare(app_ctx *ctx, const char *preset_path, const uint8_t *level_bytes,
                              size_t level_size, const rr_level_gpu *level_gpu, cp_desc *out_desc,
                              mt_preset_video_link *out_pvl, mt_vl_home *out_home,
                              fc_config *out_fcfg, char *err, size_t err_cap) {
    cp_desc desc;
    cp_desc desc_sp;
    mt_preset_video_link pvl;
    mt_vl_home home;
    fc_config fcfg;
    char perr[256];
    char ferr[256];
    mt_status st;
    int have_spawn = 0;

    if (!file_exists(preset_path)) {
        err_msg("MT-E-IO-NOTFOUND", "cannot read preset %s", preset_path);
        return 3;
    }
    st = mt_preset_load_file(preset_path, &desc, err, err_cap);
    if (st != MT_OK) {
        err_msg("MT-E-CONFIG", "cannot load preset %s: %s", preset_path, err);
        return 1;
    }
    mt_preset_video_link_default(&pvl);
    st = mt_preset_load_video_link_file(preset_path, &pvl, perr, sizeof(perr));
    if (st != MT_OK) {
        err_msg("MT-E-CONFIG", "cannot load video_link from %s: %s", preset_path, perr);
        return 1;
    }
    memset(&home, 0, sizeof(home));
    if (mt_vl_home_from_mtlvl(level_bytes, level_size, MT_VL_SPAWN_ANY, &home) == MT_OK) {
        have_spawn = 1;
    }
    if (!have_spawn) {
        if (mt_vl_home_from_cp_desc(&desc, &home) != MT_OK) {
            err_msg("MT-E-CONFIG", "cannot determine pilot home/spawn");
            return 1;
        }
    }
    {
        mt_vec3 grounded = app_ground_spawn_pos(level_gpu, &desc, home.pos);
        printf("mt_app: SPAWN level_y=%.3f drone_y=%.3f body_radius=%.3f grounded=1\n",
               (double)home.pos.y, (double)grounded.y, (double)desc.body.body_radius_m);
        home.pos = grounded;
        desc_sp = desc;
        desc_sp.spawn_pos = home.pos;
        desc_sp.spawn_rot = home.rot;
        if (cp_validate(&desc_sp, err, err_cap) != MT_OK) {
            err_msg("MT-E-CONFIG", "grounded spawn invalid: %s", err);
            return 1;
        }
        desc = desc_sp;
    }
    mt_sim_fc_default_config(&desc, desc.master_seed, &fcfg);
    /* T-003-esc_simulation_bluejay: bidir DShot telemetry + RPM filter включены
     * по умолчанию в игровом FC (RPM/Err/Temp в Betaflight Configurator, MSP 139). */
    fcfg.enable_dshot_telemetry = 1u;
    fcfg.enable_rpm_filter = 1u;
    /* T-134/T-191: приложение не обходит parity-профиль ADR-040 и не обнуляет
     * tune поверх адаптера: per-class профиль 3"/5"/7" выбирается по пресету
     * (канонический board.craft_name из mt_sim_fc_default_config) и одинаково
     * применяется Betaflight; legacy-tune остаётся как задан
     * (по умолчанию 0). */
    fcfg.osd.mode = (uint8_t)FC_OSD_MODE_MAX7456;
    fcfg.osd.cols = (uint8_t)FC_OSD_COLS;
    fcfg.osd.rows = (uint8_t)FC_OSD_ROWS;
    fcfg.osd.video_system = (uint8_t)FC_VIDEO_PAL;
    fcfg.osd.framerate_hz = 12u;
    fcfg.osd.invert = 0u;
    fcfg.osd.los = 0u;
#ifdef MT_FC_BACKEND_BETAFLIGHT
    /* T-102: VCP MSP/CLI для горячего подключения Betaflight Configurator. */
    fcfg.msp.enabled = 1u;
    if (fcfg.msp.tx_ring < 32768u)
        fcfg.msp.tx_ring = 32768u;
    /* T-181: Blackbox/FLASHFS (W25Q128, 16 МиБ) у FC Betaflight настроен ВСЕГДА,
     * независимо от настройки «Писать логи полёта» и CLI-флагов: Betaflight
     * Configurator всегда видит модуль памяти (MSP_DATAFLASH_SUMMARY). Запись
     * .bbl/выгрузка управляются приложением (flog.cfg.blackbox_enabled). */
    fcfg.bb.enabled = 1u;
    fcfg.bb.device = (uint8_t)FC_BB_DEVICE_FLASH;
    fcfg.bb.sample_rate_div = 8u;
    fcfg.bb.high_resolution = 1u;
    if (fcfg.bb.flash_kb == 0u)
        fcfg.bb.flash_kb = 16384u;
    (void)ctx;
#endif
    if (fc_validate_config(&fcfg, ferr, sizeof(ferr)) < 0) {
        err_msg("MT-E-CONFIG", "fc_validate_config failed: %s", ferr);
        return 1;
    }
    if (out_desc)
        *out_desc = desc;
    if (out_pvl)
        *out_pvl = pvl;
    if (out_home)
        *out_home = home;
    if (out_fcfg)
        *out_fcfg = fcfg;
    (void)ctx;
    return 0;
}

/* T-005: id активного дрона для настроек ESC (как в T-001), с fallback. */
static void app_esc_drone_id(app_ctx *ctx, const char *preset_path, char *out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
#ifdef MT_FC_BACKEND_BETAFLIGHT
    app_drone_id_for_path(ctx, preset_path, out, cap);
#else
    (void)ctx;
    (void)preset_path;
#endif
    if (!out[0])
        snprintf(out, cap, "%s", "drone_5_freestyle");
}

/* T-006: реальная мелодия/startup_beep ESC Bluejay из settings_esc.json -> audio. */
static void app_audio_sync_esc_config(app_ctx *ctx) {
    char drone_id[APP_ESC_DRONE_ID_MAX];
    uint8_t mel[APP_ESC_MELODY_SIZE];
    uint8_t mlen = 0u;
    uint32_t startup_beep = 1u;
    if (!ctx)
        return;
    app_esc_drone_id(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
    memset(mel, 0, sizeof(mel));
    (void)app_esc_settings_get_melody(&ctx->settings.esc.settings, drone_id, 0, mel,
                                      sizeof(mel), &mlen);
    if (!app_esc_settings_get_field(&ctx->settings.esc.settings, drone_id, 0,
                                    APP_ESC_FIELD_STARTUP_BEEP, &startup_beep))
        startup_beep = 1u;
    app_audio_output_set_esc_config(&ctx->audio_out, mlen > 0u ? mel : NULL, mlen,
                                    startup_beep != 0u ? 1 : 0);
}

/* T-005: применить настройки ESC к движку 4-way (EEPROM/сигнатуры ESC). */
static void app_esc_sync_engine(app_ctx *ctx) {
    char drone_id[APP_ESC_DRONE_ID_MAX];
    if (!ctx || !ctx->esc_engine_ready)
        return;
    app_esc_drone_id(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
    (void)app_esc_settings_apply_to_engine(app_esc_settings_get(&ctx->settings.esc),
                                           &ctx->esc_engine, drone_id);
}

/* T-005: синхронизация состояния моста 4-way и модели редактора ESC в ui_layer
 * (приватный канал ui_ext.h, не входит в ui_state_hash). */
static void app_esc_sync_ui(app_ctx *ctx, uint8_t notice) {
    app_esc_bridge_info bi;
    app_esc_settings_info si;
    uint8_t err_code = UI_ESC_ERR_NONE;
    uint16_t port;
    uint32_t fields[APP_ESC_FIELD_COUNT];
    uint8_t mel[APP_ESC_MELODY_SIZE];
    uint8_t mlen = 0u;
    char drone_id[APP_ESC_DRONE_ID_MAX];
    int esc_index;
    uint32_t i;
    uint8_t saved;
    if (!ctx || !ctx->ui)
        return;
    memset(&bi, 0, sizeof(bi));
    if (ctx->esc_bridge)
        app_esc_bridge_get_info(ctx->esc_bridge, &bi);
    if (bi.available) {
        if (bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_PORT_BUSY)
            err_code = UI_ESC_ERR_PORT_BUSY;
        else if (bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_START ||
                 bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_TRANSPORT)
            err_code = UI_ESC_ERR_GENERAL;
        else if (bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_UNAVAILABLE)
            err_code = UI_ESC_ERR_UNAVAILABLE;
    }
    if (bi.running && bi.bound_port != 0u)
        ctx->esc_bridge_port = bi.bound_port;
    port = bi.running ? bi.bound_port : bi.configured_port;
    if (port == 0u)
        port = (uint16_t)ctx->opt.esc_bridge_port;
    if (port == 0u && ctx->esc_bridge_port != 0u)
        port = ctx->esc_bridge_port;
    ui_esc_bridge_set_state(ctx->ui, bi.available, bi.running, err_code, port, notice);
    memset(fields, 0, sizeof(fields));
    memset(&si, 0, sizeof(si));
    app_esc_settings_info_get(&ctx->settings.esc, &si);
    app_esc_drone_id(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
    esc_index = (int)ui_esc_selected_motor(ctx->ui);
    if (esc_index > 0)
        esc_index--;
    if (esc_index < 0 || esc_index > 3)
        esc_index = 0;
    for (i = 0u; i < (uint32_t)APP_ESC_FIELD_COUNT; i++) {
        uint32_t v = 0u;
        if ((app_esc_field)i == APP_ESC_FIELD_STARTUP_MELODY)
            continue;
        if (app_esc_settings_get_field(&ctx->settings.esc.settings, drone_id, esc_index,
                                       (app_esc_field)i, &v))
            fields[i] = v;
    }
    mel[0] = 0u;
    (void)app_esc_settings_get_melody(&ctx->settings.esc.settings, drone_id, esc_index, mel,
                                      sizeof(mel), &mlen);
    fields[APP_ESC_FIELD_STARTUP_MELODY] = mlen > 0u ? 1u : 0u;
    saved = (uint8_t)((si.loaded && !si.dirty && !si.corrupt) || (si.saves > 0u && !si.dirty));
    ui_esc_settings_set_state(ctx->ui, (uint8_t)(si.dirty ? 1 : 0),
                              (uint8_t)(si.corrupt ? 1 : 0), saved,
                              (uint8_t)(si.loaded ? 1 : 0), (uint8_t)(si.active ? 1 : 0),
                              (uint8_t)(si.disabled ? 1 : 0), si.saves, fields, mlen,
                              mlen > 0u ? 1u : 0u);
}

/* T-001-esc_simulation_bluejay: применить settings_esc.json к 4 ESC мира.
 * Только в детерминированной точке между тиками (create/reset/preset/respawn);
 * без загруженного/сохранённого файла поведение по умолчанию не меняется. */
static int app_esc_apply_world(app_ctx *ctx, cp_world *w, const char *preset_path) {
    char drone_id[APP_ESC_DRONE_ID_MAX];
    cp_esc_cfg c0;
    const char *src;
    if (!ctx || !w)
        return -1;
    app_esc_sync_engine(ctx);
    app_audio_sync_esc_config(ctx);
    if (!app_esc_settings_is_active(&ctx->settings.esc))
        return 0;
    app_esc_drone_id(ctx, preset_path, drone_id, sizeof(drone_id));
    src = app_esc_settings_source_name(&ctx->settings.esc);
    if (app_esc_settings_apply_to_world(&ctx->settings.esc.settings, w, drone_id) != 0) {
        printf("mt_app: ESC_SETTINGS_APPLY target=world drone=%s ok=0 source=%s\n", drone_id,
               src);
        return -1;
    }
    ctx->esc_settings_applies++;
    if (cp_world_get_esc_cfg(w, 0, &c0) == 0) {
        printf("mt_app: ESC_SETTINGS_APPLY target=world drone=%s ok=1 esc0_pwm=%u "
               "esc0_startup_min=%u esc0_startup_max=%u esc0_direction=%u esc0_rpm_slope=%u "
               "esc0_melody_len=%u source=%s\n",
               drone_id, (unsigned)c0.pwm_khz, (unsigned)c0.startup_power_min,
               (unsigned)c0.startup_power_max, (unsigned)c0.direction,
               (unsigned)c0.rpm_power_slope, (unsigned)c0.startup_melody_len, src);
    } else {
        printf("mt_app: ESC_SETTINGS_APPLY target=world drone=%s ok=1 source=%s\n", drone_id,
               src);
    }
    return 0;
}

/* T-149: этап PHYSICS — мир, коллайдеры уровня, cp_reset. */
static cp_world *app_world_prepare(app_ctx *ctx, const cp_desc *desc,
                                   const rr_level_gpu *level_gpu, const char *preset_path) {
    cp_world *nw;
    uint32_t ncoll = 0u;
    nw = cp_create(desc, NULL);
    if (!nw) {
        err_msg("MT-E-CONFIG", "cp_create failed (preset/level config)");
        return NULL;
    }
    /* T-212: per-preset пределы ESC/burst (приватно, без публичного ABI). */
    if (preset_path && preset_path[0] != '\0') {
        mt_preset_limits lim;
        char lerr[128];
        if (mt_preset_load_limits_file(preset_path, &lim, lerr, sizeof(lerr)) == MT_OK &&
            (lim.esc_current_limit_a > 0.0f || lim.bat_burst_window_s > 0.0f)) {
            (void)cp_world_set_powertrain_limits(nw, lim.esc_current_limit_a,
                                                 lim.bat_burst_window_s);
        }
    }
    if (app_level_colliders_apply(nw, level_gpu, &ncoll) < 0) {
        cp_destroy(nw);
        err_msg("MT-E-CONFIG", "level colliders failed");
        return NULL;
    }
    printf("mt_app: COLLIDERS count=%u\n", (unsigned)ncoll);
    cp_reset(nw, desc, desc->master_seed);
    (void)app_esc_apply_world(ctx, nw, preset_path);
    return nw;
}

#ifdef MT_FC_BACKEND_BETAFLIGHT
/* T-218/ADR-047: id дрона из пути/списка пресетов (стабильный строковый id). */
static void app_drone_id_for_path(app_ctx *ctx, const char *preset_path, char *out, size_t cap) {
    int idx;
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (ctx && ctx->presets.count > 0 && preset_path) {
        idx = app_presets_find_path(&ctx->presets, preset_path);
        if (idx < 0)
            idx = app_presets_find_id(&ctx->presets, preset_path);
        if (idx < 0 && strcmp(preset_path, "3") == 0)
            idx = app_presets_find_id(&ctx->presets, "drone_3_cinewhoop");
        if (idx < 0 && strcmp(preset_path, "7") == 0)
            idx = app_presets_find_id(&ctx->presets, "drone_7_longrange");
        if (idx < 0 && strcmp(preset_path, "5") == 0)
            idx = app_presets_find_id(&ctx->presets, "drone_5_freestyle");
        if (idx < 0 && strcmp(preset_path, "75") == 0)
            idx = app_presets_find_id(&ctx->presets, "drone_tinywhoop_75");
        if (idx >= 0) {
            snprintf(out, cap, "%s", ctx->presets.items[idx].id);
            return;
        }
    }
    if (preset_path && strcmp(preset_path, "75") == 0) {
        snprintf(out, cap, "%s", "drone_tinywhoop_75");
        return;
    }
    if (preset_path && preset_path[0]) {
        const char *b = strrchr(preset_path, '/');
        const char *b2 = strrchr(preset_path, '\\');
        char *dot;
        if (b2 && (!b || b2 > b))
            b = b2;
        b = b ? b + 1 : preset_path;
        snprintf(out, cap, "%s", b);
        dot = strrchr(out, '.');
        if (dot)
            *dot = '\0';
    }
    if (!out[0])
        snprintf(out, cap, "%s", "drone_5_freestyle");
}

/* T-219: NVM-файл существует и имеет мировой заголовок MTBF. */
static int app_bf_nvm_file_valid(const char *path) {
    FILE *f;
    char hdr[4];
    if (!path || !path[0])
        return 0;
    f = fopen(path, "rb");
    if (!f)
        return 0;
    if (fread(hdr, 1u, 4u, f) != 4u || memcmp(hdr, "MTBF", 4) != 0) {
        fclose(f);
        return 0;
    }
    fclose(f);
    return 1;
}

static void app_drone_control_save_snapshot(app_ctx *ctx, const app_drone_control_profile *prof,
                                            int backup, const char *tag) {
    char data_dir[1000];
    char path[1300];
    char err[160];
    if (!ctx || !prof || !ctx->ui_ready || ctx->settings.disabled || !prof->drone_id[0])
        return;
    data_dir[0] = '\0';
    (void)app_paths_data_dir(data_dir, sizeof(data_dir));
    if (app_drone_control_user_path(data_dir, prof->drone_id, path, sizeof(path)) != 0)
        return;
    if (app_drone_control_save_file(path, prof, backup, err, sizeof(err)) == 0) {
        printf("mt_app: DRONE_CONTROL_SNAPSHOT tag=%s drone=%s path=%s\n", tag ? tag : "-",
               prof->drone_id, path);
    } else {
        printf("mt_app: DRONE_CONTROL_SNAPSHOT_ERR tag=%s drone=%s err=%s\n", tag ? tag : "-",
               prof->drone_id, err);
    }
}

/* T-219: фактический readback BF -> отображаемые PID/рейты (без устаревшего кэша). */
static void app_drone_control_update_display(app_ctx *ctx, const app_drone_control_profile *p) {
    int i;
    if (!ctx || !p)
        return;
    ctx->bf_pid_raw[0] = (uint8_t)p->p[0];
    ctx->bf_pid_raw[1] = (uint8_t)p->i[0];
    ctx->bf_pid_raw[2] = (uint8_t)p->d[0];
    ctx->bf_pid_raw[3] = (uint8_t)p->p[1];
    ctx->bf_pid_raw[4] = (uint8_t)p->i[1];
    ctx->bf_pid_raw[5] = (uint8_t)p->d[1];
    ctx->bf_pid_raw[6] = (uint8_t)p->p[2];
    ctx->bf_pid_raw[7] = (uint8_t)p->i[2];
    ctx->bf_pid_raw[8] = (uint8_t)p->d[2];
    for (i = 0; i < 3; i++) {
        ctx->bf_rc_rates[i] = (uint8_t)(p->rc_rate[i] < 0 ? 0 : (p->rc_rate[i] > 255 ? 255 : p->rc_rate[i]));
        ctx->bf_srates[i] = (uint8_t)(p->rate[i] < 0 ? 0 : (p->rate[i] > 255 ? 255 : p->rate[i]));
    }
    ctx->bf_have_pid = 1u;
    ctx->bf_have_rates = 1u;
    snprintf(ctx->bf_pid_str, sizeof(ctx->bf_pid_str), "%u/%u/%u,%u/%u/%u,%u/%u/%u",
             (unsigned)ctx->bf_pid_raw[0], (unsigned)ctx->bf_pid_raw[1],
             (unsigned)ctx->bf_pid_raw[2], (unsigned)ctx->bf_pid_raw[3],
             (unsigned)ctx->bf_pid_raw[4], (unsigned)ctx->bf_pid_raw[5],
             (unsigned)ctx->bf_pid_raw[6], (unsigned)ctx->bf_pid_raw[7],
             (unsigned)ctx->bf_pid_raw[8]);
    snprintf(ctx->bf_rates_str, sizeof(ctx->bf_rates_str), "%u/%u/%u,%u/%u/%u",
             (unsigned)ctx->bf_rc_rates[0], (unsigned)ctx->bf_rc_rates[1],
             (unsigned)ctx->bf_rc_rates[2], (unsigned)ctx->bf_srates[0],
             (unsigned)ctx->bf_srates[1], (unsigned)ctx->bf_srates[2]);
    app_update_drone_info(ctx);
}

/* T-219: отправить текущее состояние профиля в UI (значения, dirty, ошибки). */
static void app_drone_control_push_ui(app_ctx *ctx) {
    ui_control_info info;
    const app_drone_control_profile *p;
    int i;
    if (!ctx || !ctx->ui || !ctx->ui_ready)
        return;
    memset(&info, 0, sizeof(info));
    p = &ctx->drone_control.draft;
    if (!p->drone_id[0] && !ctx->drone_control.active_drone_id[0] &&
        !ctx->drone_control.committed.drone_id[0]) {
        ui_control_info_set(ctx->ui, &info);
        return;
    }
    snprintf(info.drone_id, sizeof(info.drone_id), "%s",
             p->drone_id[0] ? p->drone_id : ctx->drone_control.active_drone_id);
    snprintf(info.name, sizeof(info.name), "%s", p->name);
    snprintf(info.source, sizeof(info.source), "%s", p->source);
    info.has_profile = 1;
    info.dirty = ctx->drone_control.dirty ? 1 : 0;
    info.armed = ctx->sim.fc ? fc_control_is_armed(ctx->sim.fc) : 0;
    info.external_change = ctx->drone_control_external ? 1 : 0;
    snprintf(info.warning, sizeof(info.warning), "%s", ctx->drone_control.warn);
    snprintf(info.error, sizeof(info.error), "%s", ctx->drone_control.last_error);
    for (i = 0; i < UI_CONTROL_FIELDS; i++) {
        int v = 0;
        if (app_drone_control_field_get(p, i, &v))
            info.field[i] = v;
    }
    ui_control_info_set(ctx->ui, &info);
}

/* T-219: прочитать актуальные PG BF, сверить с JSON-снимком (BF wins): при
 * внешнем изменении Configurator/CLI снимок автоматически обновляется из BF,
 * UI/лог получают предупреждение; устаревший JSON не перетирает BF. */
static void app_drone_control_refresh(app_ctx *ctx, const char *reason, int sync_snapshot) {
    char drone_id[APP_DRONE_CONTROL_ID_MAX];
    char data_dir[1000];
    char presets_dir[1000];
    char err[160];
    app_drone_control_profile saved;
    app_drone_control_profile bf;
    int rc;
    int external = 0;
    int source = 0;
    int json_updated = 0;
    if (!ctx)
        return;
    if (ctx->drone_control.active_drone_id[0])
        snprintf(drone_id, sizeof(drone_id), "%s", ctx->drone_control.active_drone_id);
    else
        app_drone_id_for_path(ctx, ctx->preset_path_storage[0] ? ctx->preset_path_storage
                                                               : ctx->opt.preset_path,
                              drone_id, sizeof(drone_id));
    data_dir[0] = '\0';
    presets_dir[0] = '\0';
    (void)app_paths_data_dir(data_dir, sizeof(data_dir));
    (void)app_paths_resolve(presets_dir, sizeof(presets_dir), MT_PRESETS_DIR);
    memset(&saved, 0, sizeof(saved));
    err[0] = '\0';
    rc = app_drone_control_load_for_drone(data_dir, presets_dir, drone_id, &saved, err,
                                          sizeof(err), NULL, 0u);
    source = rc;
    if (!ctx->sim.fc) {
        /* T-250: до старта полёта FC ещё не создан — работаем с сохранённым
         * профилем/дефолтом класса (PID-экран доступен из меню Windows). */
        if (rc < 0)
            app_drone_control_default_for_drone_id(drone_id, &saved);
        if (!saved.drone_id[0])
            snprintf(saved.drone_id, sizeof(saved.drone_id), "%s", drone_id);
        snprintf(ctx->drone_control.active_drone_id, sizeof(ctx->drone_control.active_drone_id),
                 "%s", drone_id);
        ctx->drone_control.committed = saved;
        if (!ctx->drone_control.dirty)
            ctx->drone_control.draft = saved;
        ctx->drone_control_external = 0;
        ctx->drone_control.warn[0] = '\0';
        if (!ctx->drone_control.dirty)
            ctx->drone_control.last_error[0] = '\0';
        app_drone_control_update_display(ctx, &saved);
        app_drone_control_push_ui(ctx);
        printf("mt_app: DRONE_CONTROL_READ reason=%s drone=%s source=%d dirty=%d external=0 "
               "json_updated=0 p=%d/%d/%d rates=%d/%d/%d\n",
               reason ? reason : "-", drone_id, source, ctx->drone_control.dirty, saved.p[0],
               saved.p[1], saved.p[2], saved.rc_rate[0], saved.rc_rate[1], saved.rc_rate[2]);
        return;
    }
    if (rc >= 0 && !saved.drone_id[0])
        snprintf(saved.drone_id, sizeof(saved.drone_id), "%s", drone_id);
    if (app_drone_control_reconcile_fc(ctx->sim.fc, rc >= 0 ? &saved : NULL, &bf, &external, err,
                                       sizeof(err)) != 0) {
        printf("mt_app: DRONE_CONTROL_READ reason=%s drone=%s rc=-1 err=%s\n",
               reason ? reason : "-", drone_id, err);
        return;
    }
    if (rc < 0)
        external = 0;
    snprintf(ctx->drone_control.active_drone_id, sizeof(ctx->drone_control.active_drone_id), "%s",
             drone_id);
    if (ctx->drone_control.dirty) {
        ctx->drone_control.committed = bf;
    } else {
        ctx->drone_control.committed = bf;
        ctx->drone_control.draft = bf;
    }
    ctx->drone_control_external = external ? 1 : 0;
    if (external && sync_snapshot && !ctx->settings.disabled) {
        app_drone_control_profile snap = bf;
        snprintf(snap.source, sizeof(snap.source), "%s", "snapshot");
        if (snap.profile_version <= 0)
            snap.profile_version = 1;
        app_drone_control_save_snapshot(ctx, &snap, 1, "external");
        json_updated = 1;
        snprintf(ctx->drone_control.warn, sizeof(ctx->drone_control.warn), "%s",
                 "BF changed externally: snapshot updated from BF");
    } else if (external) {
        snprintf(ctx->drone_control.warn, sizeof(ctx->drone_control.warn), "%s",
                 "BF changed externally");
    } else {
        ctx->drone_control.warn[0] = '\0';
    }
    if (!ctx->drone_control.dirty)
        ctx->drone_control.last_error[0] = '\0';
    app_drone_control_update_display(ctx, &bf);
    app_drone_control_push_ui(ctx);
    printf("mt_app: DRONE_CONTROL_READ reason=%s drone=%s source=%d dirty=%d external=%d "
           "json_updated=%d p=%d/%d/%d rates=%d/%d/%d\n",
           reason ? reason : "-", drone_id, source, ctx->drone_control.dirty, external,
           json_updated, bf.p[0], bf.p[1], bf.p[2], bf.rc_rate[0], bf.rc_rate[1], bf.rc_rate[2]);
}

/* T-219: заменяет метаданные профиля readback BF данными цели (id/name/class/version). */
static void app_drone_control_merge_meta(app_drone_control_profile *dst,
                                         const app_drone_control_profile *meta) {
    snprintf(dst->drone_id, sizeof(dst->drone_id), "%s", meta->drone_id);
    snprintf(dst->name, sizeof(dst->name), "%s", meta->name);
    snprintf(dst->class_name, sizeof(dst->class_name), "%s", meta->class_name);
    snprintf(dst->source, sizeof(dst->source), "%s", meta->source);
    snprintf(dst->notes, sizeof(dst->notes), "%s", meta->notes);
    if (meta->profile_version > 0)
        dst->profile_version = meta->profile_version;
}

static void app_drone_control_save_active_setting(app_ctx *ctx, const char *drone_id) {
    if (!ctx || !drone_id || !drone_id[0])
        return;
    if (strcmp(ctx->settings.active_drone_id, drone_id) == 0)
        return;
    snprintf(ctx->settings.active_drone_id, sizeof(ctx->settings.active_drone_id), "%s",
             drone_id);
    /* T-219: при повреждённых settings_graphics/control NVM не создаём и не
     * перезаписываем файлы настроек на старте/сбросе. */
    if (ctx->settings.disabled || ctx->settings.graphics_corrupt ||
        ctx->drone_control_nvm_corrupt)
        return;
    if (ctx->settings.path[0] && ctx->settings.loaded) {
        char serr[160];
        (void)app_settings_save(&ctx->settings, &ctx->uist, serr, sizeof(serr));
    }
}

/* T-218/T-219: загрузить профиль дрона (пользовательский -> поставляемый ->
 * дефолт класса), применить к PG BF без reboot (readback/откат внутри сервиса)
 * и запомнить active_drone_id. При первом старте с валидным NVM BF имеет
 * приоритет (BF wins): профиль читается из BF, а не перетирается JSON. */
static void app_drone_control_apply_current(app_ctx *ctx, const char *preset_path,
                                            int save_nvm, const char *reason) {
    char drone_id[APP_DRONE_CONTROL_ID_MAX];
    char data_dir[1000];
    char presets_dir[1000];
    char user_path[1300];
    char shipped_path[1300];
    char err[160];
    char warn[200];
    app_drone_control_profile prof;
    int rc;
    int rolled = 0;
    int source = 0;
    int nvm_valid = 0;
    const char *path = "-";
    if (!ctx || !ctx->sim.fc)
        return;
    app_drone_id_for_path(ctx, preset_path, drone_id, sizeof(drone_id));
    data_dir[0] = '\0';
    presets_dir[0] = '\0';
    (void)app_paths_data_dir(data_dir, sizeof(data_dir));
    (void)app_paths_resolve(presets_dir, sizeof(presets_dir), MT_PRESETS_DIR);
    err[0] = '\0';
    warn[0] = '\0';
    rc = app_drone_control_load_for_drone(data_dir, presets_dir, drone_id, &prof, err,
                                          sizeof(err), warn, sizeof(warn));
    source = rc;
    if (rc < 0)
        printf("mt_app: DRONE_CONTROL_WARN drone=%s err=%s\n", drone_id,
               err[0] ? err : "load error");
    else if (warn[0])
        printf("mt_app: DRONE_CONTROL_WARN drone=%s warn=%s\n", drone_id, warn);
    if (rc == 1)
        path = app_drone_control_user_path(data_dir, drone_id, user_path, sizeof(user_path)) == 0
                   ? user_path : "-";
    else if (rc == 2)
        path = app_drone_control_shipped_path(presets_dir, drone_id, shipped_path,
                                              sizeof(shipped_path)) == 0 ? shipped_path : "-";
    nvm_valid = (g_bf_nvm_enabled && app_bf_nvm_file_valid(g_bf_nvm_path)) ? 1 : 0;
    if (!ctx->drone_control_started) {
        int nvm_present = (g_bf_nvm_enabled && g_bf_nvm_path[0] && file_exists(g_bf_nvm_path)) ? 1 : 0;
        ctx->drone_control_started = 1;
        if (nvm_valid || nvm_present) {
            bf_host_parity_cfg cfg;
            if (fc_control_read(ctx->sim.fc, &cfg) == 0) {
                app_drone_control_profile bf;
                char serr[160];
                memset(&bf, 0, sizeof(bf));
                app_drone_control_from_cfg(&cfg, &bf);
                app_drone_control_merge_meta(&bf, &prof);
                if (bf.profile_version <= 0)
                    bf.profile_version = 1;
                if (app_drone_control_set_active(&ctx->drone_control, &bf, serr, sizeof(serr)) !=
                    0)
                    printf("mt_app: DRONE_CONTROL_WARN drone=%s state_err=%s\n", drone_id, serr);
                ctx->drone_control.last_error[0] = '\0';
                ctx->drone_control.last_error_code = 0;
                ctx->drone_control_external = 0;
                if (!nvm_valid) {
                    /* NVM повреждён: актуальные дефолты BF не перетираем сохранённым
                     * control-профилем/active_drone до штатного восстановления. */
                    ctx->drone_control_nvm_corrupt = 1;
                }
                app_drone_control_update_display(ctx, &bf);
                app_drone_control_push_ui(ctx);
                printf("mt_app: DRONE_CONTROL_ADOPT_BF reason=%s drone=%s source=%d corrupt=%d path=%s\n",
                       reason ? reason : "scene", drone_id, source, !nvm_valid, path);
                return;
            }
        }
    } else if (strcmp(ctx->drone_control.active_drone_id, drone_id) == 0) {
        if (nvm_valid) {
            /* Тот же дрон (level rebind/restore): BF wins, JSON не перетирает BF. */
            app_drone_control_refresh(ctx, reason ? reason : "scene", 1);
            return;
        }
        /* Без файлового NVM (--no-save): повторно применяем профиль как раньше. */
    }
    if (app_drone_control_set_active(&ctx->drone_control, &prof, err, sizeof(err)) != 0)
        printf("mt_app: DRONE_CONTROL_WARN drone=%s state_err=%s\n", drone_id, err);
    rc = app_drone_control_apply_to_fc(ctx->sim.fc, &prof,
                                       (save_nvm && g_bf_nvm_enabled) ? 1 : 0, &rolled, err,
                                       sizeof(err));
    snprintf(ctx->drone_control.last_error, sizeof(ctx->drone_control.last_error), "%s",
             rc == 0 ? "" : err);
    ctx->drone_control.last_error_code = rc;
    printf("mt_app: DRONE_CONTROL_APPLY reason=%s drone=%s source=%d rc=%d rolled=%d "
           "save_nvm=%d path=%s err=%s\n",
           reason ? reason : "scene", drone_id, source, rc, rolled,
           (save_nvm && g_bf_nvm_enabled) ? 1 : 0, path, rc == 0 ? "-" : err);
    if (rc == 0) {
        bf_host_parity_cfg cfg;
        app_drone_control_profile rb;
        ctx->drone_control_external = 0;
        ctx->drone_control.warn[0] = '\0';
        if (fc_control_read(ctx->sim.fc, &cfg) == 0) {
            memset(&rb, 0, sizeof(rb));
            app_drone_control_from_cfg(&cfg, &rb);
            app_drone_control_merge_meta(&rb, &prof);
            if (rb.profile_version <= 0)
                rb.profile_version = 1;
            ctx->drone_control.committed = rb;
            ctx->drone_control.draft = rb;
            app_drone_control_update_display(ctx, &rb);
            if (strcmp(prof.source, "snapshot") != 0) {
                app_drone_control_profile snap = rb;
                snprintf(snap.source, sizeof(snap.source), "%s", "snapshot");
                app_drone_control_save_snapshot(ctx, &snap, 1, "apply");
            }
        } else {
            app_drone_control_update_display(ctx, &prof);
        }
    } else {
        app_drone_control_update_display(ctx, &prof);
    }
    app_drone_control_push_ui(ctx);
    app_drone_control_save_active_setting(ctx, drone_id);
}

/* T-219: обработка событий экрана «Профиль управления» (UI_EVT_VALUE_CHANGED
 * 0x1400..0x1435): правка черновика -> dirty, «Применить» -> live-apply/readback/
 * rollback + EEPROM + JSON-снимок, сброс/откат/обновление из BF. */
static void app_drone_control_ui_event(app_ctx *ctx, const ui_event *ev) {
    uint32_t a;
    if (!ctx || !ev || ev->type != UI_EVT_VALUE_CHANGED)
        return;
    a = ev->a;
    if (a >= UI_CTRL_EVT_FIELD_BASE &&
        a < UI_CTRL_EVT_FIELD_BASE + (uint32_t)APP_DRONE_CONTROL_FIELD_COUNT) {
        int field = (int)(a - UI_CTRL_EVT_FIELD_BASE);
        int delta = (int)(int32_t)ev->b;
        if (app_drone_control_field_step(&ctx->drone_control.draft, field, delta)) {
            app_drone_control_mark_dirty(&ctx->drone_control, &ctx->drone_control.draft);
            printf("mt_app: DRONE_CONTROL_EDIT field=%d delta=%d dirty=1 drone=%s\n", field, delta,
                   ctx->drone_control.active_drone_id);
            app_drone_control_push_ui(ctx);
        }
        return;
    }
    switch (a) {
    case UI_CTRL_EVT_APPLY: {
        char err[160];
        int rc;
        if (!ctx->drone_control.dirty) {
            printf("mt_app: DRONE_CONTROL_COMMIT rc=0 drone=%s dirty=0 noop=1\n",
                   ctx->drone_control.active_drone_id);
            return;
        }
        if (!ctx->sim.fc) {
            /* T-250: до старта полёта применяем черновик в снимок профиля. */
            ctx->drone_control.committed = ctx->drone_control.draft;
            ctx->drone_control.committed.source[0] = '\0';
            snprintf(ctx->drone_control.committed.source,
                     sizeof(ctx->drone_control.committed.source), "%s", "snapshot");
            ctx->drone_control.draft = ctx->drone_control.committed;
            ctx->drone_control.dirty = 0;
            ctx->drone_control.last_error[0] = '\0';
            ctx->drone_control_external = 0;
            ctx->drone_control.warn[0] = '\0';
            app_drone_control_save_snapshot(ctx, &ctx->drone_control.committed, 1, "commit");
            app_drone_control_save_active_setting(ctx, ctx->drone_control.active_drone_id);
            app_drone_control_update_display(ctx, &ctx->drone_control.committed);
            app_drone_control_push_ui(ctx);
            printf("mt_app: DRONE_CONTROL_COMMIT rc=0 drone=%s p=%d/%d/%d dirty=0 snapshot=1 "
                   "preflight=1\n",
                   ctx->drone_control.active_drone_id, ctx->drone_control.draft.p[0],
                   ctx->drone_control.draft.p[1], ctx->drone_control.draft.p[2]);
            break;
        }
        err[0] = '\0';
        rc = app_drone_control_commit_fc(&ctx->drone_control, ctx->sim.fc,
                                         g_bf_nvm_enabled ? 1 : 0, err, sizeof(err));
        if (rc == 0) {
            bf_host_parity_cfg cfg;
            app_drone_control_profile rb;
            ctx->drone_control_external = 0;
            ctx->drone_control.warn[0] = '\0';
            if (fc_control_read(ctx->sim.fc, &cfg) == 0) {
                memset(&rb, 0, sizeof(rb));
                app_drone_control_from_cfg(&cfg, &rb);
                app_drone_control_merge_meta(&rb, &ctx->drone_control.committed);
                if (rb.profile_version <= 0)
                    rb.profile_version = 1;
                ctx->drone_control.committed = rb;
                ctx->drone_control.draft = rb;
                app_drone_control_update_display(ctx, &rb);
                rb.source[0] = '\0';
                snprintf(rb.source, sizeof(rb.source), "%s", "snapshot");
                app_drone_control_save_snapshot(ctx, &rb, 1, "commit");
            } else {
                app_drone_control_update_display(ctx, &ctx->drone_control.committed);
                app_drone_control_save_snapshot(ctx, &ctx->drone_control.committed, 1, "commit");
            }
            app_drone_control_save_active_setting(ctx, ctx->drone_control.active_drone_id);
            printf("mt_app: DRONE_CONTROL_COMMIT rc=0 drone=%s p=%d/%d/%d dirty=0 snapshot=1\n",
                   ctx->drone_control.active_drone_id, ctx->drone_control.draft.p[0],
                   ctx->drone_control.draft.p[1], ctx->drone_control.draft.p[2]);
        } else {
            if (err[0])
                snprintf(ctx->drone_control.last_error,
                         sizeof(ctx->drone_control.last_error), "%s", err);
            printf("mt_app: DRONE_CONTROL_COMMIT rc=%d drone=%s dirty=%d err=%s\n", rc,
                   ctx->drone_control.active_drone_id, ctx->drone_control.dirty,
                   err[0] ? err : "apply failed");
            app_drone_control_update_display(ctx, &ctx->drone_control.committed);
        }
        app_drone_control_push_ui(ctx);
        break;
    }
    case UI_CTRL_EVT_DISCARD:
    case UI_CTRL_EVT_DISCARD_CONFIRMED:
        app_drone_control_discard_dirty(&ctx->drone_control);
        printf("mt_app: DRONE_CONTROL_DISCARD reason=%s drone=%s dirty=0\n",
               a == UI_CTRL_EVT_DISCARD_CONFIRMED ? "confirm" : "button",
               ctx->drone_control.active_drone_id);
        app_drone_control_update_display(ctx, &ctx->drone_control.committed);
        app_drone_control_push_ui(ctx);
        break;
    case UI_CTRL_EVT_RESET: {
        app_drone_control_profile def;
        const char *id = ctx->drone_control.active_drone_id[0]
                             ? ctx->drone_control.active_drone_id
                             : "drone_5_freestyle";
        app_drone_control_default_for_drone_id(id, &def);
        app_drone_control_mark_dirty(&ctx->drone_control, &def);
        printf("mt_app: DRONE_CONTROL_RESET_DRAFT drone=%s dirty=1\n", id);
        app_drone_control_push_ui(ctx);
        break;
    }
    case UI_CTRL_EVT_REFRESH:
    case UI_CTRL_EVT_OPEN:
        app_drone_control_refresh(ctx, a == UI_CTRL_EVT_OPEN ? "open" : "refresh", 1);
        break;
    case UI_CTRL_EVT_CONFIRM_OPEN:
        printf("mt_app: DRONE_CONTROL_CONFIRM_OPEN kind=%u\n", (unsigned)ev->b);
        break;
    case UI_CTRL_EVT_CONFIRM_CANCEL:
        printf("mt_app: DRONE_CONTROL_CONFIRM_CANCEL kind=%u\n", (unsigned)ev->b);
        break;
    default:
        break;
    }
}
#endif

/* T-149: этап REBIND — FC и финальная привязка сцены/камеры/видео. */
static int app_scene_commit(app_ctx *ctx, const char *preset_path, const cp_desc *desc,
                            const mt_preset_video_link *pvl, const mt_vl_home *home,
                            const fc_config *fcfg, cp_world *nw) {
    int i;
    if (app_flight_log_flight_is_open(&ctx->flog))
        (void)app_flight_log_end_active(ctx, "reset", 0);
    if (ctx->flog.session_open)
        app_flight_log_close(&ctx->flog);
    ctx->flog_arm_prev = 0;
    ctx->flog_was_menu = 0;
    if (!ctx->sim.fc) {
        ctx->sim.fc = fc_create(fcfg, NULL);
        if (!ctx->sim.fc) {
            cp_destroy(nw);
            err_msg("MT-E-INTERNAL", "fc_create failed");
            return 4;
        }
    } else {
        fc_reset(ctx->sim.fc, fcfg);
        /* T-250: свежий старт полёта/сцены — fc_reset штатно инициализирует
         * disarmed с arm_lock=0 (как fc_create и как web rt_build_scene), поэтому
         * ARM по AUX1 high на старте работает без ручного low->high. Защита
         * arm_lock после crash/respawn/quick restart остаётся в sim_step_tick
         * (fc_force_disarm/fc_on_respawn) и app_reset_flight (fc_force_disarm). */
    }
    if (ctx->sim.world)
        cp_destroy(ctx->sim.world);
    ctx->sim.world = nw;
    ctx->desc = *desc;
    /* T-258: дескриптор дрона для звука (prop_dia/pitch/blades/pole_pairs/spin_dir). */
    app_audio_output_set_preset(&ctx->audio_out, &ctx->desc);
    app_audio_sync_esc_config(ctx);
    ctx->fcfg = *fcfg;
    ctx->scene.pvl = *pvl;
    ctx->scene.home = *home;
    ctx->scene.level = ctx->level;
    ctx->sim.rc.channel_count = 16u;
    for (i = 0; i < 16; i++)
        ctx->sim.rc.rc_us[i] = 1500u;
    ctx->sim.rc.rc_us[2] = 1000u;
    ctx->sim.rc.rc_us[4] = 1000u;
    memset(&ctx->sim.fcout, 0, sizeof(ctx->sim.fcout));
    ctx->sim.have_out = 0;
    ctx->sim.fc_tick = 0u;
    ctx->sim.tick_count = 0u;
    ctx->sim.nan_count = 0u;
    ctx->respawn_count = 0u;
    ctx->crash_count = 0u;
    ctx->was_crashed = 0u;
    ctx->force_disarm_active = 0u;
    ctx->rearm_low_until = 0u;
    cp_get_state(ctx->sim.world, &ctx->sim.st);
    mt_vl_config_default(&ctx->scene.vl_cfg);
    mt_vl_config_apply_preset(&ctx->scene.vl_cfg, &ctx->scene.pvl);
    ctx->scene.vl_cfg.feature_mask = mt_post_feature_mask(MT_POST_HIGH);
    if (ctx->opt.snr_override_set)
        mt_vl_set_fixed_snr(&ctx->scene.vl_cfg, ctx->opt.snr_override_db);
    /* T-148: в меню кадр сцены не строится — сводка сразу показывает
     * действующий фиксированный SNR (вариант C), а не 0 до первого полёта. */
    ctx->last_snr_db = ctx->scene.vl_cfg.snr_fixed ? ctx->scene.vl_cfg.snr_fixed_db : 0.0f;
    mt_vl_state_init(&ctx->scene.vl_state);
    mt_cam_vib_init(&ctx->scene.vib);
    ctx->last_font_rev = 0xFFFFFFFFu;
    ctx->font_loaded = 0;
    snprintf(ctx->preset_path_storage, sizeof(ctx->preset_path_storage), "%s", preset_path);
    ctx->opt.preset_path = ctx->preset_path_storage;
    app_update_drone_info(ctx);
    app_apply_vtx_power(ctx);
#ifdef MT_FC_BACKEND_BETAFLIGHT
    /* T-218/T-219: применить профиль управления активного дрона к PG BF (без
     * reboot; readback/откат внутри сервиса; общие PG не меняются). */
    app_drone_control_apply_current(ctx, preset_path, 1, "scene");
#endif
    app_bf_request_info(ctx);
    return 0;
}

static int scene_rebind(app_ctx *ctx, const char *preset_path, char *err, size_t err_cap) {
    cp_desc desc;
    mt_preset_video_link pvl;
    mt_vl_home home;
    cp_world *nw;
    fc_config fcfg;
    int rc;

    rc = app_preset_prepare(ctx, preset_path, ctx->level_bytes, ctx->level_size, ctx->level, &desc,
                            &pvl, &home, &fcfg, err, err_cap);
    if (rc != 0)
        return rc;
    nw = app_world_prepare(ctx, &desc, ctx->level, preset_path);
    if (!nw)
        return 1;
    return app_scene_commit(ctx, preset_path, &desc, &pvl, &home, &fcfg, nw);
}

/* T-149: освобождение временных ресурсов незавершённой пошаговой загрузки. */
static void app_load_cleanup(app_ctx *ctx) {
    if (!ctx)
        return;
    if (ctx->load_world) {
        cp_destroy(ctx->load_world);
        ctx->load_world = NULL;
    }
    if (ctx->load_level) {
        rr_level_free(ctx->load_level);
        ctx->load_level = NULL;
    }
    free(ctx->load_bytes);
    ctx->load_bytes = NULL;
    ctx->load_size = 0u;
    ctx->load_level_gpu_id = 0u;
    ctx->load_need_level = 0u;
    ctx->load_gl_ready = 0u;
    ctx->load_level_id = 0u;
    ctx->load_preset_id = 0u;
    ctx->load_level_path[0] = '\0';
    ctx->load_preset_path[0] = '\0';
}

static int app_load_step_read(app_ctx *ctx) {
    size_t sz = 0u;
    uint8_t *bytes = slurp_file(ctx->load_level_path, &sz);
    if (!bytes) {
        err_msg("MT-E-IO-NOTFOUND", "cannot read level %s", ctx->load_level_path);
        return 3;
    }
    ctx->load_bytes = bytes;
    ctx->load_size = sz;
    return 0;
}

static int app_load_step_parse(app_ctx *ctx) {
    rr_status rst = (rr_status)rr_level_load(ctx->load_bytes, ctx->load_size, &ctx->load_level);
    if (rst != RR_OK) {
        err_msg("MT-E-FORMAT", "cannot load level %s: %s (%s)", ctx->load_level_path,
                rr_status_string(rst), rr_last_error());
        return (rst == RR_ERR_NOMEM) ? 4 : 1;
    }
    return 0;
}

static int app_load_step_upload(app_ctx *ctx, int gl_ready) {
    rr_status rst;
    uint32_t nid = 0u;
    if (!gl_ready)
        return 0;
    rst = (rr_status)rr_upload_level(ctx->load_level);
    if (rst != RR_OK) {
        err_msg("MT-E-RENDER", "rr_upload_level failed: %s (%s)", rr_status_string(rst),
                rr_last_error());
        return 1;
    }
    nid = rr_level_id();
    if (nid == 0u) {
        err_msg("MT-E-RENDER", "rr_level_id returned 0 after upload");
        return 1;
    }
    ctx->load_level_gpu_id = nid;
    return 0;
}

static int app_load_step_preset(app_ctx *ctx, char *err, size_t err_cap) {
    const uint8_t *bytes = ctx->load_need_level ? ctx->load_bytes : ctx->level_bytes;
    size_t size = ctx->load_need_level ? ctx->load_size : ctx->level_size;
    const rr_level_gpu *lvl = ctx->load_need_level ? ctx->load_level : ctx->level;
    return app_preset_prepare(ctx, ctx->load_preset_path, bytes, size, lvl, &ctx->load_desc,
                              &ctx->load_pvl, &ctx->load_home, &ctx->load_fcfg, err, err_cap);
}

static int app_load_step_physics(app_ctx *ctx) {
    const rr_level_gpu *lvl = ctx->load_need_level ? ctx->load_level : ctx->level;
    ctx->load_world =
        app_world_prepare(ctx, &ctx->load_desc, lvl, ctx->load_preset_path);
    return ctx->load_world ? 0 : 1;
}

static int app_load_step_rebind(app_ctx *ctx, char *err, size_t err_cap) {
    int rc;
    if (ctx->load_need_level) {
        free(ctx->level_bytes);
        if (ctx->level)
            rr_level_free(ctx->level);
        ctx->level_bytes = ctx->load_bytes;
        ctx->level_size = ctx->load_size;
        ctx->level = ctx->load_level;
        ctx->load_bytes = NULL;
        ctx->load_size = 0u;
        ctx->load_level = NULL;
        ctx->scene.level = ctx->level;
        if (ctx->load_gl_ready)
            ctx->scene.level_id = ctx->load_level_gpu_id;
        snprintf(ctx->level_path_storage, sizeof(ctx->level_path_storage), "%s",
                 ctx->load_level_path);
        ctx->opt.level_path = ctx->level_path_storage;
    }
    rc = app_scene_commit(ctx, ctx->load_preset_path, &ctx->load_desc, &ctx->load_pvl,
                          &ctx->load_home, &ctx->load_fcfg, ctx->load_world);
    ctx->load_world = NULL;
    if (rc != 0)
        return rc;
    (void)err;
    (void)err_cap;
    if (ctx->load_need_level) {
        printf("mt_app: LEVEL path=%s id=%u\n", ctx->level_path_storage,
               (unsigned)ctx->load_level_id);
    }
    return 0;
}

static int app_load_step_ready(app_ctx *ctx) {
    ctx->flight_active = 1;
    ctx->flight_starts++;
    /* T-258: старт полёта (уровень загружен) — сброс фаз и стартовые писки АКБ. */
    app_audio_output_mark_flight_start(&ctx->audio_out);
    return 0;
}

/* T-149: один этап реальной загрузки на кадр; прогресс монотонен 0->100%. */
static int app_loading_tick(app_ctx *ctx, int gl_ready) {
    app_load_progress *lp = &ctx->load_progress;
    app_load_step step;
    char err[256];
    int rc = 0;
    int skipped = 0;
    if (!lp->active)
        return 1;
    if (lp->step >= (uint8_t)APP_LOAD_STEP_COUNT) {
        printf("mt_app: LOAD_DONE kind=level percent=%u\n", (unsigned)lp->percent);
        app_load_progress_finish(lp);
        app_load_cleanup(ctx);
        if (ctx->ui)
            ui_loading_set(ctx->ui, 0u, 100u, (uint8_t)UI_LOAD_STAGE_READY);
        return 1;
    }
    step = (app_load_step)lp->step;
    err[0] = '\0';
    switch (step) {
    case APP_LOAD_STEP_READ:
        rc = app_load_step_read(ctx);
        break;
    case APP_LOAD_STEP_PARSE:
        rc = app_load_step_parse(ctx);
        break;
    case APP_LOAD_STEP_UPLOAD:
        skipped = gl_ready ? 0 : 1;
        rc = app_load_step_upload(ctx, gl_ready);
        break;
    case APP_LOAD_STEP_PRESET:
        rc = app_load_step_preset(ctx, err, sizeof(err));
        break;
    case APP_LOAD_STEP_PHYSICS:
        rc = app_load_step_physics(ctx);
        break;
    case APP_LOAD_STEP_REBIND:
        rc = app_load_step_rebind(ctx, err, sizeof(err));
        break;
    case APP_LOAD_STEP_READY:
        rc = app_load_step_ready(ctx);
        break;
    default:
        break;
    }
    if (rc != 0) {
        app_load_cleanup(ctx);
        app_load_progress_reset(lp);
        if (ctx->ui)
            ui_loading_set(ctx->ui, 0u, 0u, (uint8_t)UI_LOAD_STAGE_READY);
        app_fail_flight_start(ctx);
        return 1;
    }
    if (!app_load_progress_advance(lp, step)) {
        app_load_cleanup(ctx);
        app_load_progress_reset(lp);
        if (ctx->ui)
            ui_loading_set(ctx->ui, 0u, 0u, (uint8_t)UI_LOAD_STAGE_READY);
        app_fail_flight_start(ctx);
        return 1;
    }
    printf("mt_app: LOAD_PROGRESS kind=level percent=%u stage=%s active=1%s\n",
           (unsigned)lp->percent, app_load_step_name(step), skipped ? " skipped=1" : "");
    if (ctx->ui)
        ui_loading_set(ctx->ui, 1u, lp->percent, app_load_step_ui_stage(step));
    if (step == APP_LOAD_STEP_READY)
        printf("mt_app: FLIGHT_START level=%s preset=%s seed=0x%016llx\n", ctx->level_path_storage,
               ctx->preset_path_storage, (unsigned long long)ctx->desc.master_seed);
    return 1;
}

/* T-149: запуск пошаговой загрузки уровня/полёта (один этап на кадр). */
static int app_loading_start(app_ctx *ctx, uint32_t req) {
    /* T-197: буферы того же размера, что и load_level_path/load_preset_path (4096):
     * путь из start_preset_path не обрезается до 1023 и GCC не падает с
     * -Wformat-truncation. */
    char lvl_buf[sizeof(ctx->load_level_path)];
    char preset_buf[sizeof(ctx->load_preset_path)];
    app_load_step start = APP_LOAD_STEP_READ;
    uint8_t need_level;
    if (!ctx->ui || ctx->load_progress.active)
        return 0;
    need_level = (uint8_t)(((req & UI_REQ_LOAD_LEVEL) != 0u || !ctx->level) ? 1u : 0u);
    if (need_level) {
        if (!resolve_level_by_id(ctx, ctx->uist.level_id, lvl_buf, sizeof(lvl_buf))) {
            err_msg("MT-E-CONFIG", "unknown level_id %u", (unsigned)ctx->uist.level_id);
            return 0;
        }
    } else {
        lvl_buf[0] = '\0';
    }
    if (ctx->start_preset_path[0]) {
        snprintf(preset_buf, sizeof(preset_buf), "%s", ctx->start_preset_path);
    } else if (!resolve_preset_by_id(ctx, ctx->uist.drone_preset_id, preset_buf,
                                     sizeof(preset_buf))) {
        err_msg("MT-E-CONFIG", "unknown preset_id %u", (unsigned)ctx->uist.drone_preset_id);
        return 0;
    }
    app_load_cleanup(ctx);
    ctx->load_need_level = need_level;
    ctx->load_gl_ready = (uint8_t)(ctx->gl_ready_now ? 1 : 0);
    ctx->load_level_id = ctx->uist.level_id;
    ctx->load_preset_id = ctx->uist.drone_preset_id;
    snprintf(ctx->load_level_path, sizeof(ctx->load_level_path), "%s",
             need_level ? lvl_buf : ctx->level_path_storage);
    snprintf(ctx->load_preset_path, sizeof(ctx->load_preset_path), "%s", preset_buf);
    ctx->start_preset_path[0] = '\0';
    if (!need_level)
        start = APP_LOAD_STEP_PRESET;
    app_load_progress_begin(&ctx->load_progress, start);
    printf("mt_app: LOAD_BEGIN kind=level level=%s preset=%s need_level=%u\n",
           ctx->load_level_path[0] ? ctx->load_level_path : "-", ctx->load_preset_path,
           (unsigned)need_level);
    printf("mt_app: LOAD_PROGRESS kind=level percent=%u stage=%s active=1\n",
           (unsigned)ctx->load_progress.percent, app_load_step_name(start));
    ui_loading_set(ctx->ui, 1u, ctx->load_progress.percent, app_load_step_ui_stage(start));
    return 1;
}

/* Контракт T-078: font_rev из fc_osd_get/out.osd -> rr_osd_set_font. */
static const fc_osd_frame *osd_sync(app_ctx *ctx, int gl_ready, int *ok) {
    const fc_osd_frame *ofr;
    const uint8_t *fnt;
    size_t fsz = 0u;
    *ok = 1;
    ofr = fc_osd_get(ctx->sim.fc);
    if (!ofr) {
        ctx->font_loaded = 0;
        return NULL;
    }
    fnt = fc_osd_font(ctx->sim.fc, &fsz);
    if (!fnt || fsz != (size_t)FC_OSD_FONT_BYTES) {
        ctx->font_loaded = 0;
        return NULL;
    }
    if (!ctx->font_loaded || ofr->font_rev != ctx->last_font_rev) {
        if (gl_ready) {
            mt_status st = rr_osd_set_font(fnt, fsz);
            if (st != MT_OK) {
                err_msg("MT-E-RENDER", "rr_osd_set_font failed: %s (%s)",
                        rr_status_string((rr_status)st), rr_last_error());
                *ok = 0;
                return NULL;
            }
        }
        ctx->last_font_rev = ofr->font_rev;
        ctx->font_loaded = 1;
        ctx->font_loads++;
    }
    if (gl_ready) {
        (void)rr_osd_upload(ofr);
        rr_osd_set_invert((uint8_t)((ofr->flags & FC_OSD_FLAG_INVERT) ? 1u : 0u));
    }
    return ofr;
}

static int build_frame(app_ctx *ctx, int width, int height, float dt_s, int gl_ready, int capture,
                       int ui_present, rr_frame_desc *fd) {
    app_sim *s = &ctx->sim;
    app_scene *sc = &ctx->scene;
    mt_cam_vib_in vin;
    mt_cam_view camv;
    const fc_osd_frame *ofr;
    float sim_time_s;
    int osd_ok = 1;
    int i;
    int osd_visible;

    if (width <= 0 || height <= 0)
        return 0;
    sim_time_s = (float)((double)s->tick_count / (double)MT_TICK_HZ);

    memset(&vin, 0, sizeof(vin));
    for (i = 0; i < 4; i++) {
        vin.rpm[i] = s->st.rpm[i];
        vin.motor_cmd[i] = s->st.motor_cmd_applied[i];
    }
    vin.blades = 3;
    vin.contact_flags = s->st.contact_flags;
    vin.armed = (s->fcout.status_flags & FC_STATUS_ARMED) ? 1u : 0u;
    mt_cam_vib_step(&sc->vib, &vin, dt_s);
    mt_cam_build_view(&camv, &sc->lens, &sc->rig, &s->st.pose, &s->st.pose.ang_vel, &sc->vib, 60.0f,
                      width, height);
    /* T-159: пользовательский FOV имеет приоритет над HFOV профиля линзы;
     * дисторсия/модель линзы (lens k1/k2) остаются из профиля. */
    camv.hfov_deg = (float)app_camera_fov_eff(ctx);

    memset(&ctx->vl_frame, 0, sizeof(ctx->vl_frame));
    {
        mt_status vst = mt_vl_update(&sc->vl_state, &sc->vl_cfg, &sc->home, &s->st, sc->level,
                                     sim_time_s, dt_s, &ctx->vl_frame);
        if (vst != MT_OK && vst != MT_ERR_CONFIG) {
            err_msg("MT-E-RENDER", "mt_vl_update failed (%d)", (int)vst);
            return 0;
        }
        ctx->last_snr_db = ctx->vl_frame.link.snr_db;
    }
    /* T-240: силы эффектов из настроек постобработки применяются к
     * mt_analog_params и motion/rolling shutter; флаги MOTION_BLUR/
     * ROLLING_SHUT выставляются только при ненулевом движении и силе > 0
     * (в покое вектор/коэффициенты нулевые — эффект выключен). */
    {
        mt_vl_post_strength ps;
        mt_vl_post_strength_from_gfx(&ps, ctx->applied_gfx.fx_pct);
        mt_vl_apply_post_strength(&ctx->vl_frame.analog, &ps, &camv.motion_x, &camv.motion_y,
                                  &camv.roll_shear, &camv.roll_shift_y);
    }

    ofr = osd_sync(ctx, gl_ready, &osd_ok);
    if (!osd_ok)
        return 0;
    if (ofr)
        ctx->osd_frames++;
    osd_visible = (ofr && ctx->font_loaded && !(ctx->uist.flags & UI_STATE_FLAG_OSD_HIDDEN) &&
                   ctx->applied_gfx.osd)
                      ? 1
                      : 0;
    ctx->last_osd_visible = osd_visible;

    memset(fd, 0, sizeof(*fd));
    fd->struct_size = (uint32_t)sizeof(*fd);
    fd->states = &s->st;
    fd->states_prev = NULL;
    fd->state_count = 1;
    fd->alpha = 0.0f;
    fd->osd = osd_visible ? ofr : NULL;
    build_rr_camera(&fd->cam, &camv, &sc->lens, &sc->rig, width, height);
    ctx->last_rr_cam_fov = fd->cam.fov_deg;
    ctx->last_rr_cam_tilt = fd->cam.cam_tilt_deg;
    fd->level_id = sc->level_id;
    fd->time_of_day = 12.0f;
    fd->time_s = sim_time_s;
    fd->flags = 0u;
    if (fd->osd)
        fd->flags |= RR_FLAG_OSD;
    if (gl_ready && ctx->opt.vsync)
        fd->flags |= RR_FLAG_VSYNC;
    if (fd->osd && (ctx->applied_gfx.osd_readable || ctx->opt.osd_readable))
        fd->flags |= RR_FLAG_OSD_READABLE;
    if (capture)
        fd->flags |= RR_FLAG_CAPTURE;
    if (ui_present)
        fd->flags |= RR_FLAG_UI;
    fd->viewport[0] = 0u;
    fd->viewport[1] = 0u;
    fd->viewport[2] = 0u;
    fd->viewport[3] = 0u;
    fd->analog = &ctx->vl_frame.analog;
    fd->motion_x = camv.motion_x;
    fd->motion_y = camv.motion_y;
    fd->roll_shear = camv.roll_shear;
    fd->roll_shift_y = camv.roll_shift_y;

    if (!cp_state_finite(&s->st) || !rr_camera_finite(&fd->cam) || !analog_finite(fd->analog) ||
        !f32_finite(camv.motion_x) || !f32_finite(camv.motion_y) || !f32_finite(camv.roll_shear) ||
        !f32_finite(camv.roll_shift_y)) {
        err_msg("MT-E-SIM", "non-finite frame data (nan_count=%d)", (int)s->st.nan_count);
        return 0;
    }
    ctx->last_fc_tick = (uint32_t)s->fc_tick;
    return 1;
}

/* T-148: кадр меню — без камеры/видеолинка/OSD/уровня; rr_render_ui_only
 * очищает экран фоном и рисует только UI (RR_PASS_UI), не трогая сцену. */
static void build_menu_frame(app_ctx *ctx, int gl_ready, int capture, int ui_present,
                             rr_frame_desc *fd) {
    memset(fd, 0, sizeof(*fd));
    fd->struct_size = (uint32_t)sizeof(*fd);
    fd->flags = 0u;
    if (gl_ready && ctx->opt.vsync)
        fd->flags |= RR_FLAG_VSYNC;
    if (capture)
        fd->flags |= RR_FLAG_CAPTURE;
    if (ui_present)
        fd->flags |= RR_FLAG_UI;
    memset(&ctx->vl_frame, 0, sizeof(ctx->vl_frame));
}

/* ----------------------------------------------------------- screenshot */

static int save_screenshot(const char *path, int force, int width, int height) {
    int stride = width * 4;
    uint8_t *pixels;
    rr_image img;
    char tmp_path[4096];
    mt_status st;
    pixels = (uint8_t *)malloc((size_t)stride * (size_t)height);
    if (!pixels) {
        err_msg("MT-E-INTERNAL", "out of memory for screenshot %dx%d", width, height);
        return 0;
    }
    memset(&img, 0, sizeof(img));
    img.struct_size = (uint32_t)sizeof(img);
    img.width = width;
    img.height = height;
    img.stride = stride;
    img.format = 0u;
    img.data = pixels;
    img.capacity = (size_t)stride * (size_t)height;
    st = rr_capture(&img);
    if (st != MT_OK) {
        err_msg("MT-E-RENDER", "rr_capture failed: %s (%s)", rr_status_string((rr_status)st),
                rr_last_error());
        free(pixels);
        return 0;
    }
    if (strlen(path) + 5u >= sizeof(tmp_path)) {
        err_msg("MT-E-ARG", "screenshot path too long");
        free(pixels);
        return 0;
    }
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", path);
    if (!write_png_rgb(tmp_path, width, height, pixels, stride)) {
        remove(tmp_path);
        err_msg("MT-E-IO-WRITE", "cannot write screenshot %s", path);
        free(pixels);
        return 0;
    }
    if (force)
        remove(path);
    if (rename(tmp_path, path) != 0) {
        remove(tmp_path);
        err_msg("MT-E-IO-WRITE", "cannot replace screenshot %s", path);
        free(pixels);
        return 0;
    }
    free(pixels);
    return 1;
}

/* --------------------------------------------------------------- HID/UI */

static void raw_fill(hid_raw_sample *r, const int32_t axes[HID_MAX_AXES]) {
    int i;
    memset(r, 0, sizeof(*r));
    r->axis_count = (uint8_t)HID_MAX_AXES;
    for (i = 0; i < (int)HID_MAX_AXES; i++)
        r->axis_raw[i] = axes ? axes[i] : 1024;
    r->button_count = 0u;
    r->report_len = 19u;
    r->flags = HID_RAW_FLAG_SYNTHETIC;
}

static int32_t us_to_raw(uint16_t us) {
    int32_t v = ((int32_t)us - 1000) * 2047;
    if (v < 0)
        v = 0;
    return (v + 500) / 1000;
}

/* ------------------------------------------------- T-101: hot-plug/выбор HID */

static const char *app_hid_backend_name(uint8_t b) {
    switch (b) {
    case HID_BACKEND_AUTO:
        return "auto";
    case HID_BACKEND_HIDAPI:
        return "hidapi";
    case HID_BACKEND_SDL_JOYSTICK:
        return "sdl_joystick";
    case HID_BACKEND_WEBHID:
        return "webhid";
    case HID_BACKEND_GAMEPAD:
        return "gamepad";
    case HID_BACKEND_KEYBOARD:
        return "keyboard";
    case HID_BACKEND_REPLAY:
        return "replay";
    default:
        return "unknown";
    }
}

static void app_hid_events_str(uint32_t ev, char *buf, size_t cap) {
    static const struct {
        uint32_t bit;
        const char *name;
    } names[] = {{HID_HOTPLUG_EVT_ATTACHED, "attached"},
                 {HID_HOTPLUG_EVT_DETACHED, "detached"},
                 {HID_HOTPLUG_EVT_SWITCHED, "switched"},
                 {HID_HOTPLUG_EVT_KEYBOARD_FALLBACK, "keyboard_fallback"},
                 {HID_HOTPLUG_EVT_KEYBOARD_LEFT, "keyboard_left"},
                 {HID_HOTPLUG_EVT_OPEN_FAILED, "open_failed"}};
    size_t pos = 0u;
    size_t i;
    if (!buf || cap == 0u)
        return;
    buf[0] = '\0';
    for (i = 0u; i < sizeof(names) / sizeof(names[0]); i++) {
        int n;
        if ((ev & names[i].bit) == 0u)
            continue;
        n = snprintf(buf + pos, cap - pos, "%s%s", pos ? "+" : "", names[i].name);
        if (n < 0 || (size_t)n >= cap - pos)
            break;
        pos += (size_t)n;
    }
    if (pos == 0u)
        snprintf(buf, cap, "none");
}

static void app_hid_make_device_name(const hid_device_info *d, char *out, size_t cap) {
    if (!out || cap == 0u)
        return;
    out[0] = '\0';
    if (!d)
        return;
    snprintf(out, cap, "%.96s (%04X:%04X)", d->product[0] != '\0' ? d->product : "HID",
             (unsigned)d->vendor_id, (unsigned)d->product_id);
}

static void app_hid_refresh_state(app_ctx *ctx) {
    hid_hotplug_status hs;
    hid_device_info dinfo;
    if (!ctx || !ctx->hid_ready)
        return;
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid__hotplug_status_get(&hs);
    ctx->hid_hotplug_devices = hs.device_count;
    ctx->hid_hotplug_selected = hs.selected_index;
    ctx->hid_hotplug_keyboard = hs.keyboard_fallback ? 1 : 0;
    ctx->hid_hotplug_manual_kb = hs.manual_keyboard ? 1 : 0;
    ctx->hid_opened = hs.device_open ? 1 : 0;
    ctx->hid_keyboard_backend = hs.keyboard_fallback ? 1 : 0;
    ctx->hid_connected_flag = hs.connected ? 1 : 0;
    ctx->hid_active_name[0] = '\0';
    ctx->hid_active_present = 0;
    if (hs.active_index >= 0) {
        memset(&dinfo, 0, sizeof(dinfo));
        if (hid__hotplug_device_get(hs.active_index, &dinfo) == 0) {
            app_hid_make_device_name(&dinfo, ctx->hid_active_name, sizeof(ctx->hid_active_name));
            ctx->hid_active_present = 1;
        }
    }
    ctx->hid_link_connected =
        (hs.device_open && !hs.keyboard_fallback && (ctx->hid_active_present || hs.connected))
            ? 1
            : 0;
    if (ctx->ui)
        ui_hid_device_name_set(ctx->ui, ctx->hid_active_name);
    if (hs.active_path[0] != '\0')
        snprintf(ctx->hid_device_path, sizeof(ctx->hid_device_path), "%s", hs.active_path);
    else if (hs.selected_path[0] != '\0')
        snprintf(ctx->hid_device_path, sizeof(ctx->hid_device_path), "%s", hs.selected_path);
    else
        ctx->hid_device_path[0] = '\0';
}

static void app_hid_hotplug_poll(app_ctx *ctx) {
    uint32_t ev = 0u;
    hid_hotplug_status hs;
    hid_device_info dinfo;
    char evbuf[128];
    if (!ctx || !ctx->hid_ready)
        return;
    if (ctx->hid_hotplug_active)
        ev = hid__hotplug_poll();
    app_hid_refresh_state(ctx);
    if (ctx->hid_cal_state_logged != 0 &&
        (strcmp(ctx->hid_cal_active_path, ctx->hid_device_path) != 0 ||
         (ev & (HID_HOTPLUG_EVT_SWITCHED | HID_HOTPLUG_EVT_KEYBOARD_FALLBACK |
                HID_HOTPLUG_EVT_KEYBOARD_LEFT | HID_HOTPLUG_EVT_DETACHED)) != 0u)) {
        snprintf(ctx->hid_cal_active_path, sizeof(ctx->hid_cal_active_path), "%s",
                 ctx->hid_device_path);
        /* T-145 использует этот же путь перезагрузки калибровки по ключу. */
        app_hid_calibration_reload(ctx, 0);
        printf("mt_app: CALIBRATION_SWITCHED key=%s kind=%s complete=%d found=%d blocked=%d "
               "path=%s\n",
               ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-",
               ctx->settings.calibration_kind[0] ? ctx->settings.calibration_kind : "-",
               ctx->settings.calibration_complete, ctx->settings.calibration_found,
               ctx->hid_cal_blocked, ctx->hid_device_path[0] ? ctx->hid_device_path : "-");
    }
    if (ev == 0u)
        return;
    ctx->hid_hotplug_events++;
    if ((ev & HID_HOTPLUG_EVT_SWITCHED) != 0u)
        ctx->hid_hotplug_switches++;
    app_hid_events_str(ev, evbuf, sizeof(evbuf));
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid__hotplug_status_get(&hs);
    memset(&dinfo, 0, sizeof(dinfo));
    if (hs.active_index >= 0)
        (void)hid__hotplug_device_get(hs.active_index, &dinfo);
    else if (hs.selected_index >= 0)
        (void)hid__hotplug_device_get(hs.selected_index, &dinfo);
    printf("mt_app: HID_HOTPLUG evt=%s devices=%d active=%d selected=%d backend=%s "
           "keyboard_fallback=%d manual_keyboard=%d path=%s product=\"%s\"\n",
           evbuf, hs.device_count, hs.active_index, hs.selected_index,
           app_hid_backend_name(hs.active_backend), hs.keyboard_fallback ? 1 : 0,
           hs.manual_keyboard ? 1 : 0, (hs.active_path[0] != '\0') ? hs.active_path : "-",
           dinfo.product[0] != '\0' ? dinfo.product : "-");
}

static void app_hid_device_cycle(app_ctx *ctx, int dir) {
    hid_hotplug_status hs;
    hid_device_info d;
    int n;
    int nslots;
    int cur_slot;
    int next_slot;
    int target_index;
    int rc;
    const char *target_path = "keyboard";
    if (!ctx || !ctx->hid_ready || !ctx->hid_hotplug_active)
        return;
    memset(&hs, 0, sizeof(hs));
    hs.struct_size = (uint32_t)sizeof(hs);
    hid__hotplug_status_get(&hs);
    n = hs.device_count;
    if (n < 0)
        n = 0;
    nslots = n + 1;
    if (!hs.manual_keyboard && hs.selected_index >= 0 && hs.selected_index < n)
        cur_slot = hs.selected_index;
    else
        cur_slot = n;
    next_slot = (cur_slot + (dir > 0 ? 1 : -1) + nslots) % nslots;
    target_index = (next_slot >= n) ? -1 : next_slot;
    if (target_index >= 0) {
        memset(&d, 0, sizeof(d));
        if (hid__hotplug_device_get(target_index, &d) == 0)
            target_path = d.path;
    }
    rc = hid__hotplug_select(target_index);
    printf("mt_app: HID_DEVICE_SELECT source=key slot=%d index=%d path=%s ok=%d\n", next_slot,
           target_index, target_path, rc == 0 ? 1 : 0);
    if (rc == 0) {
        int ok = 0;
        memset(&hs, 0, sizeof(hs));
        hs.struct_size = (uint32_t)sizeof(hs);
        hid__hotplug_status_get(&hs);
        app_hid_device_set(&ctx->hid_dev, hs.manual_keyboard ? "" : hs.selected_path,
                           hs.manual_keyboard);
        if (!ctx->hid_dev.disabled)
            ok = (app_hid_device_save(&ctx->hid_dev) == 0) ? 1 : 0;
        printf("mt_app: HID_DEVICE_SAVED path=%s ok=%d skipped=%d\n", ctx->hid_dev.path, ok,
               ctx->hid_dev.disabled ? 1 : 0);
    }
    app_hid_hotplug_poll(ctx);
}

static void app_hid_make_fake(hid_device_info *d, uint16_t vid, uint16_t pid, const char *product,
                              const char *path) {
    memset(d, 0, sizeof(*d));
    d->vendor_id = vid;
    d->product_id = pid;
    snprintf(d->path, sizeof(d->path), "%s", path);
    snprintf(d->product, sizeof(d->product), "%s", product);
    d->usage_page = 1u;
    d->usage = 5u;
    d->release_number = 0x0100u;
    d->interface_number = 0u;
    d->bus = 3u;
    d->backend = (uint8_t)HID_BACKEND_REPLAY;
    d->is_gamepad = 1u;
    d->report_len = 19u;
    d->poll_hz_max = 1000u;
}

static int app_scen_hotplug_stage_devices(int stage) {
    hid_device_info devs[2];
    hid_device_info a;
    hid_device_info b;
    int count = 0;
    app_hid_make_fake(&a, 0x1209u, 0x4F55u, "Virtual Pocket A", "virtual://hp-a");
    app_hid_make_fake(&b, 0x1209u, 0x4F56u, "Virtual Pocket B", "virtual://hp-b");
    switch (stage) {
    case 0:
        devs[count++] = a;
        break;
    case 1:
        devs[count++] = a;
        devs[count++] = b;
        break;
    case 2:
        devs[count++] = b;
        break;
    case 3:
        devs[count++] = b;
        devs[count++] = a;
        break;
    case 4:
        devs[count++] = a;
        break;
    case 5:
        break;
    case 6:
        devs[count++] = b;
        break;
    default:
        break;
    }
    return hid__hotplug_debug_set_devices(devs, count);
}

/* T-145: эмуляция физических пультов с уникальным serial (debug-устройства
 * с USB-путём требуют калибровку по T-144). A — калиброван, B — нет. */
static int app_scen_hotplugcal_stage_devices(int stage) {
    hid_device_info devs[4];
    hid_device_info a;
    hid_device_info b;
    hid_device_info mouse;
    hid_device_info kbd;
    int count = 0;
    /* T-150: смесь «пульт + MI Mouse A1w Col02 (usage 0xf1f2) + клавиатура»:
     * не-контроллеры должны игнорироваться hot-plug и не попадать в список. */
    app_hid_make_fake(&a, 0x1209u, 0x4F54u, "Radiomaster Pocket Joystick", "usb://hp-a");
    snprintf(a.serial, sizeof(a.serial), "%s", "HP-A");
    app_hid_make_fake(&b, 0x1209u, 0x4F54u, "Other Radio", "usb://hp-b");
    snprintf(b.serial, sizeof(b.serial), "%s", "HP-B");
    app_hid_make_fake(&mouse, 0x2717u, 0x004bu, "MI Mouse A1w", "usb://mi-mouse-col02");
    mouse.usage_page = 0xf1f2u;
    mouse.usage = 0xf1f2u;
    mouse.is_gamepad = 0u;
    app_hid_make_fake(&kbd, 0x046du, 0xc31cu, "USB Keyboard", "usb://keyboard");
    kbd.usage_page = 1u;
    kbd.usage = 6u;
    kbd.is_gamepad = 0u;
    switch (stage) {
    case 0:
        devs[count++] = b;
        break;
    case 1:
        devs[count++] = a;
        break;
    case 2:
        snprintf(a.path, sizeof(a.path), "%s", "usb://hp-a2");
        devs[count++] = a;
        break;
    case 3:
        devs[count++] = b;
        break;
    case 4:
        break;
    case 5:
        devs[count++] = a;
        break;
    case 6:
        devs[count++] = b;
        break;
    default:
        break;
    }
    devs[count++] = mouse;
    devs[count++] = kbd;
    return hid__hotplug_debug_set_devices(devs, count);
}

static void app_apply_scenario_hotplug(app_ctx *ctx, int frame_no) {
    int stage = -1;
    int hotcal = 0;
    if (!ctx)
        return;
    if (ctx->opt.scenario == SCEN_CALBLOCK_RESUME) {
        if (frame_no == 70)
            stage = 3; /* подмена A -> неоткалиброванный B во время паузы */
        if (stage >= 0) {
            int rc = app_scen_hotplugcal_stage_devices(stage);
            printf("mt_app: HID_SCEN devices stage=%d rc=%d\n", stage, rc);
        }
        return;
    }
    if (ctx->opt.scenario != SCEN_HOTPLUG && ctx->opt.scenario != SCEN_HOTPLUG_CAL)
        return;
    hotcal = (ctx->opt.scenario == SCEN_HOTPLUG_CAL) ? 1 : 0;
    if (hotcal) {
        switch (frame_no) {
        case 40:
            stage = 1;
            break;
        case 70:
            stage = 2;
            break;
        case 100:
            stage = 3;
            break;
        case 130:
            stage = 4;
            break;
        case 160:
            stage = 5;
            break;
        case 190:
            stage = 6;
            break;
        default:
            break;
        }
    } else {
        switch (frame_no) {
        case 10:
            stage = 1;
            break;
        case 50:
            stage = 2;
            break;
        case 80:
            stage = 3;
            break;
        case 110:
            stage = 4;
            break;
        case 130:
            stage = 5;
            break;
        case 150:
            stage = 6;
            break;
        case 170:
            stage = 7;
            break;
        default:
            break;
        }
    }
    if (stage >= 0) {
        int rc = hotcal ? app_scen_hotplugcal_stage_devices(stage)
                        : app_scen_hotplug_stage_devices(stage);
        printf("mt_app: HID_SCEN devices stage=%d rc=%d\n", stage, rc);
    }
}

/* T-147: детерминированная эмуляция неактивного/свёрнутого окна для
 * headless e2e (реальные события окна в CI недоступны). */
static void app_apply_scenario_window_state(app_ctx *ctx, int frame_no) {
    const char *state = NULL;
    if (!ctx)
        return;
    if (ctx->opt.scenario == SCEN_BF_BRIDGE_BG) {
        if (frame_no == 60) {
            ctx->focus_lost = 1;
            ctx->sim_minimized = 0;
            state = "focus_lost";
        } else if (frame_no == 180) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 1;
            state = "minimized";
        } else if (frame_no == 300) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 0;
            state = "active";
        }
    } else if (ctx->opt.scenario == SCEN_RX_BRIDGE) {
        if (frame_no == 120) {
            ctx->focus_lost = 1;
            ctx->sim_minimized = 0;
            state = "focus_lost";
        } else if (frame_no == 200) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 1;
            state = "minimized";
        } else if (frame_no == 280) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 0;
            state = "active";
        }
    } else if (ctx->opt.scenario == SCEN_RX_ALWAYS) {
        if (frame_no == 80) {
            ctx->focus_lost = 1;
            ctx->sim_minimized = 0;
            state = "focus_lost";
        } else if (frame_no == 100) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 1;
            state = "minimized";
        } else if (frame_no == 110) {
            ctx->focus_lost = 0;
            ctx->sim_minimized = 0;
            state = "active";
        }
    }
    if (state)
        printf("mt_app: WINDOW_STATE state=%s frame=%d\n", state, frame_no);
}

/* T-144: статус калибровки активного пульта, блокировка и синхронизация UI. */
static uint8_t app_cal_ui_state(const app_ctx *ctx) {
    if (ctx->hid_cal_blocked)
        return (uint8_t)UI_CAL_STATE_REQUIRED;
    if (!ctx->hid_cal_required)
        return (uint8_t)UI_CAL_STATE_EXEMPT;
    if (ctx->hid_cal_shared)
        return (uint8_t)UI_CAL_STATE_SHARED;
    return (uint8_t)UI_CAL_STATE_OK;
}

static void app_ui_cal_sync(app_ctx *ctx) {
    char label[APP_CAL_DEVICE_LABEL_MAX];
    if (!ctx || !ctx->ui)
        return;
    if (ctx->hid_active_name[0] != '\0')
        snprintf(label, sizeof(label), "%s", ctx->hid_active_name);
    else if (ctx->settings.calibration_device[0] != '\0')
        snprintf(label, sizeof(label), "%s", ctx->settings.calibration_device);
    else
        snprintf(label, sizeof(label), "%s", "-");
    ui_cal_state_set(ctx->ui, app_cal_ui_state(ctx), (uint8_t)ctx->hid_cal_center_warn,
                     (uint8_t)ctx->hid_cal_shared, label,
                     ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-");
}

/* T-145: статус подключения hot-plug пульта для UI-баннера (блокировка/отключение/
 * клавиатурный fallback). Обычный подключённый пульт баннер не рисует. */
static void app_ui_link_sync(app_ctx *ctx) {
    uint8_t state = (uint8_t)UI_HID_LINK_NONE;
    if (!ctx || !ctx->ui)
        return;
    if (ctx->hid_cal_blocked) {
        state = (uint8_t)UI_HID_LINK_BLOCKED;
    } else if (ctx->hid_hotplug_active) {
        if (ctx->hid_keyboard_backend) {
            if (!ctx->hid_hotplug_manual_kb)
                state = (uint8_t)UI_HID_LINK_FALLBACK;
        } else if (ctx->hid_link_connected) {
            state = (uint8_t)UI_HID_LINK_CONNECTED;
        } else {
            state = (uint8_t)UI_HID_LINK_DISCONNECTED;
        }
    }
    ui_hid_link_set(ctx->ui, state, ctx->hid_device_path[0] ? ctx->hid_device_path : "");
}

static void app_hid_calibration_apply_state(app_ctx *ctx, int log_changes) {
    const hid_profile *p;
    int complete;
    int req;
    int packed;
    if (!ctx)
        return;
    p = hid_get_profile();
    complete = (p && app_settings_calibration_profile_complete(p)) ? 1 : 0;
    req = (hid__device_calibration_required() || ctx->hid_cal_force_required) ? 1 : 0;
    ctx->hid_cal_required = req;
    /* Для физического пульта калибровка действительна только если профиль
     * полный И есть запись/калибровка для активного ключа устройства. */
    ctx->hid_cal_valid = (complete && (!req || ctx->settings.calibration_found)) ? 1 : 0;
    ctx->hid_cal_blocked = (req && !ctx->hid_cal_valid) ? 1 : 0;
    ctx->hid_cal_shared = (ctx->settings.calibration_shared && req) ? 1 : 0;
    ctx->hid_cal_center_warn = p ? app_settings_calibration_center_nonzero(p) : 0;
    ctx->settings.calibration_complete = complete;
    app_ui_cal_sync(ctx);
    app_ui_link_sync(ctx);
    packed = (ctx->hid_cal_required ? 1 : 0) | (ctx->hid_cal_valid ? 2 : 0) |
             (ctx->hid_cal_blocked ? 4 : 0) | (ctx->hid_cal_shared ? 8 : 0) |
             (ctx->hid_cal_center_warn ? 16 : 0);
    if (log_changes && packed + 1 != ctx->hid_cal_state_logged) {
        ctx->hid_cal_state_logged = packed + 1;
        printf("mt_app: CAL_STATE required=%d valid=%d blocked=%d shared=%d complete=%d found=%d "
               "center_warn=%d key=%s kind=%s\n",
               ctx->hid_cal_required, ctx->hid_cal_valid, ctx->hid_cal_blocked, ctx->hid_cal_shared,
               complete, ctx->settings.calibration_found, ctx->hid_cal_center_warn,
               ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-",
               ctx->settings.calibration_kind[0] ? ctx->settings.calibration_kind : "-");
    }
}

static void app_hid_calibration_reload(app_ctx *ctx, int log_loaded) {
    char cerr[256];
    int crc = 0;
    if (!ctx)
        return;
    app_settings_calibration_update_key(&ctx->settings);
    if (!ctx->settings.disabled) {
        cerr[0] = '\0';
        crc = app_settings_load_calibration(&ctx->settings, cerr, sizeof(cerr));
        if (crc < 0)
            err_msg("MT-E-CONFIG", "calibration ignored: %s", cerr);
    } else {
        ctx->settings.calibration_found = 0;
    }
    if (log_loaded) {
        printf("mt_app: CALIBRATION_LOADED path=%s ok=%d migrated=%d skipped=%d key=%s kind=%s "
               "shared=%d complete=%d\n",
               ctx->settings.disabled ? "-" : ctx->settings.calibration_path, crc > 0 ? 1 : 0,
               ctx->settings.calibration_migrated, ctx->settings.disabled ? 1 : 0,
               ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-",
               ctx->settings.calibration_kind[0] ? ctx->settings.calibration_kind : "-",
               ctx->settings.calibration_shared, ctx->settings.calibration_complete);
    }
    app_hid_calibration_apply_state(ctx, 1);
}

static void app_hid_safe_rc(mt_rc_frame *rf) {
    int i;
    if (!rf)
        return;
    memset(rf, 0, sizeof(*rf));
    for (i = 0; i < 16; i++) {
        rf->rc_us[i] = 1500u;
        rf->switch_state[i] = 0xFFu;
    }
    /* hid_to_rc: rc_us[2]=yaw, rc_us[3]=throttle; aux1..12 = rc_us[4..15]. */
    rf->rc_us[3] = 1000u;
    for (i = 4; i < 16; i++)
        rf->rc_us[i] = 1000u;
    rf->channel_count = 16u;
}

static int app_hid_setup(app_ctx *ctx, int window_mode) {
    char err[256];
    uint8_t *json;
    size_t len = 0u;
    hid_profile prof;
    hid_status hs;
    int rc;
    int i;

    if (hid_init() != 0) {
        err_msg("MT-E-HID", "hid_init failed");
        return 4;
    }
    ctx->hid_ready = 1;
    json = slurp_file(ctx->opt.hid_profile_path, &len);
    if (!json) {
        err_msg("MT-E-IO-NOTFOUND", "cannot read HID profile %s", ctx->opt.hid_profile_path);
        return 3;
    }
    err[0] = '\0';
    rc = hid_profile_from_json((const char *)json, len, &prof, err, sizeof(err));
    free(json);
    if (rc < 0) {
        err_msg("MT-E-CONFIG", "cannot parse HID profile: %s", err);
        return 1;
    }
    if (hid_set_profile(&prof) != 0) {
        err_msg("MT-E-CONFIG", "hid_set_profile failed");
        return 1;
    }
    ctx->hid_profile_loaded = 1;
    /* T-144: сценарии калибровки/блокировки явно проверяют политику даже для
     * синтетического ввода (обычные тестовые/виртуальные сценарии освобождены). */
    ctx->hid_cal_force_required =
        (ctx->opt.scenario == SCEN_CALIB || ctx->opt.scenario == SCEN_CALBLOCK) ? 1 : 0;
    for (i = 0; i < 16; i++)
        ctx->sim.rc.rc_us[i] = 1500u;
    ctx->sim.rc.rc_us[2] = 1000u;
    ctx->sim.rc.rc_us[4] = 1000u;
    ctx->sim.rc.channel_count = 16u;

    {
        int disabled =
            (ctx->opt.no_save || (ctx->opt.headless && !ctx->opt.settings_explicit)) ? 1 : 0;
        app_hid_device_init(&ctx->hid_dev, ctx->opt.settings_path, disabled);
        (void)app_hid_device_load(&ctx->hid_dev);
        printf("mt_app: HID_DEVICE_SETTINGS path=%s loaded=%d pref_keyboard=%d device_path=%s "
               "saves=%u\n",
               ctx->hid_dev.path, ctx->hid_dev.loaded, ctx->hid_dev.prefer_keyboard,
               ctx->hid_dev.selected_path[0] ? ctx->hid_dev.selected_path : "-",
               (unsigned)ctx->hid_dev.saves);
    }

    if (ctx->opt.scenario == SCEN_HOTPLUG || ctx->opt.scenario == SCEN_HOTPLUG_CAL ||
        ctx->opt.scenario == SCEN_CALBLOCK_RESUME) {
        hid_device_config cfg;
        int hotcal = (ctx->opt.scenario == SCEN_HOTPLUG_CAL) ? 1 : 0;
        int resume_scen = (ctx->opt.scenario == SCEN_CALBLOCK_RESUME) ? 1 : 0;
        if (hotcal) {
            hid__hotplug_debug_set_calibration_required(1);
            (void)app_scen_hotplugcal_stage_devices(0);
        } else if (resume_scen) {
            hid__hotplug_debug_set_calibration_required(1);
            (void)app_scen_hotplugcal_stage_devices(5); /* откалиброванный A */
        } else {
            (void)app_scen_hotplug_stage_devices(0);
        }
        memset(&cfg, 0, sizeof(cfg));
        cfg.struct_size = (uint32_t)sizeof(cfg);
        cfg.backend = HID_BACKEND_AUTO;
        cfg.channels = 16u;
        cfg.poll_hz = 1000u;
        cfg.read_timeout_ms = 1u;
        cfg.flags = HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT;
        hid__hotplug_enable(&cfg);
        hid__hotplug_set_preference(ctx->hid_dev.selected_path, ctx->hid_dev.prefer_keyboard);
        ctx->hid_hotplug_active = 1;
        if (hid_open(HID_DEVICE_ANY, &cfg) == 0) {
            ctx->hid_opened = 1;
        } else {
            ctx->hid_synthetic = 1;
        }
    } else if (ctx->opt.scenario != SCEN_NONE || ctx->opt.input_mode == APP_INPUT_SYNTHETIC)
        ctx->hid_synthetic = 1;
    else if (ctx->opt.input_mode == APP_INPUT_KEYBOARD) {
        hid_device_config cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.struct_size = (uint32_t)sizeof(cfg);
        cfg.backend = HID_BACKEND_KEYBOARD;
        cfg.channels = 16u;
        cfg.poll_hz = 1000u;
        if (hid_open(HID_DEVICE_ANY, &cfg) == 0) {
            ctx->hid_opened = 1;
            ctx->hid_keyboard_backend = 1;
        } else {
            ctx->hid_synthetic = 1;
        }
    } else if (!window_mode || !mt_app_sdl_available()) {
        ctx->hid_synthetic = 1;
    } else {
        hid_device_config cfg;
        memset(&cfg, 0, sizeof(cfg));
        cfg.struct_size = (uint32_t)sizeof(cfg);
        cfg.backend = HID_BACKEND_AUTO;
        cfg.channels = 16u;
        cfg.poll_hz = 1000u;
        cfg.read_timeout_ms = 1u;
        cfg.flags = HID_OPEN_KEYBOARD_FALLBACK | HID_OPEN_AUTO_RECONNECT;
        hid__hotplug_enable(&cfg);
        if (ctx->hid_dev.loaded)
            hid__hotplug_set_preference(ctx->hid_dev.selected_path, ctx->hid_dev.prefer_keyboard);
        if (hid_open(HID_DEVICE_ANY, &cfg) == 0) {
            ctx->hid_opened = 1;
            ctx->hid_hotplug_active = 1;
            memset(&hs, 0, sizeof(hs));
            hs.struct_size = (uint32_t)sizeof(hs);
            hid_get_status(&hs);
            if (hs.backend == (uint8_t)HID_BACKEND_KEYBOARD)
                ctx->hid_keyboard_backend = 1;
            else if (hs.backend == (uint8_t)HID_BACKEND_REPLAY)
                ctx->hid_synthetic = 1;
        } else {
            ctx->hid_synthetic = 1;
        }
    }
    app_hid_hotplug_poll(ctx);
    snprintf(ctx->hid_cal_active_path, sizeof(ctx->hid_cal_active_path), "%s",
             ctx->hid_device_path);
    app_hid_calibration_reload(ctx, 1);
    printf("mt_app: HID mode=%s profile=%s keyboard_fallback=%d\n",
           ctx->hid_synthetic
               ? "synthetic"
               : (ctx->hid_keyboard_backend ? "keyboard" : (ctx->hid_opened ? "device" : "none")),
           ctx->opt.hid_profile_path, ctx->hid_keyboard_backend);
    return 0;
}

static void app_hid_shutdown(app_ctx *ctx) {
    if (!ctx->hid_ready)
        return;
    if (ctx->hid_opened) {
        (void)hid_close();
        ctx->hid_opened = 0;
    }
    hid_shutdown();
    ctx->hid_ready = 0;
}

/* Автономные длинные полётные сценарии (без участия пользователя, окно/GL).
 * Ключевые кадры задают стики AETR в мкс; throttle — смещение от hover-газа. */
typedef struct {
    uint32_t t_ms; /* мс от ARM (совпадает с t_ms в flight.csv) */
    int16_t roll;
    int16_t pitch;
    int16_t yaw;
    int16_t thr_delta;
    uint8_t arm;
} app_autotest_key;

static const app_autotest_key g_keys_autotest_axes[] = {
    {0, 1500, 1500, 1500, -500, 1},   {600, 1500, 1500, 1500, 0, 1},
    {1500, 1500, 1500, 1500, 0, 1},   {2100, 1650, 1500, 1500, 0, 1},
    {3200, 1650, 1500, 1500, 0, 1},   {3700, 1500, 1500, 1500, 0, 1},
    {4300, 1350, 1500, 1500, 0, 1},   {5400, 1350, 1500, 1500, 0, 1},
    {5900, 1500, 1500, 1500, 0, 1},   {6500, 1500, 1650, 1500, 0, 1},
    {7600, 1500, 1650, 1500, 0, 1},   {8100, 1500, 1500, 1500, 0, 1},
    {8700, 1500, 1350, 1500, 0, 1},   {9800, 1500, 1350, 1500, 0, 1},
    {10300, 1500, 1500, 1500, 0, 1},  {10900, 1500, 1500, 1650, 0, 1},
    {12000, 1500, 1500, 1650, 0, 1},  {12500, 1500, 1500, 1500, 0, 1},
    {13100, 1500, 1500, 1350, 0, 1},  {14200, 1500, 1500, 1350, 0, 1},
    {14700, 1500, 1500, 1500, 0, 1},  {15300, 1650, 1500, 1350, 250, 1},
    {17300, 1650, 1500, 1350, 250, 1}, {17800, 1500, 1500, 1500, 0, 1},
    {18400, 1350, 1500, 1650, -200, 1}, {20400, 1350, 1500, 1650, -200, 1},
    {20900, 1500, 1500, 1500, 0, 1},  {21500, 1650, 1600, 1650, 100, 1},
    {22500, 1350, 1400, 1350, 100, 1}, {23500, 1500, 1500, 1500, 0, 1},
    {26500, 1500, 1500, 1500, 0, 1},  {27100, 1500, 1500, 1500, -400, 0},
    {28000, 1500, 1500, 1500, -400, 0},
};

static const app_autotest_key g_keys_autotest_acro[] = {
    {0, 1500, 1500, 1500, -500, 1},    {600, 1500, 1500, 1500, 0, 1},
    {1200, 1500, 1500, 1500, 250, 1},  {3000, 1500, 1500, 1500, 250, 1},
    {3500, 1500, 1500, 1500, 0, 1},    {4000, 2000, 1500, 1500, 150, 1},
    {5000, 2000, 1500, 1500, 150, 1},  {5400, 1500, 1500, 1500, 0, 1},
    {5800, 1000, 1500, 1500, 150, 1},  {6800, 1000, 1500, 1500, 150, 1},
    {7200, 1500, 1500, 1500, 0, 1},    {7600, 1500, 1000, 1500, 200, 1},
    {8700, 1500, 1000, 1500, 200, 1},  {9100, 1500, 1500, 1500, 0, 1},
    {9500, 1500, 2000, 1500, 200, 1},  {10600, 1500, 2000, 1500, 200, 1},
    {11000, 1500, 1500, 1500, 0, 1},   {11400, 1500, 1500, 2000, 150, 1},
    {12400, 1500, 1500, 2000, 150, 1}, {12800, 1500, 1500, 1500, 0, 1},
    {13200, 1500, 1500, 1000, 150, 1}, {14200, 1500, 1500, 1000, 150, 1},
    {14600, 1500, 1500, 1500, 0, 1},   {15000, 2000, 1500, 2000, 250, 1},
    {16200, 2000, 1500, 2000, 250, 1}, {16600, 1500, 1500, 1500, 0, 1},
    {17000, 1350, 2000, 1500, 250, 1}, {18200, 1350, 2000, 1500, 250, 1},
    {18600, 1500, 1500, 1500, 0, 1},   {19000, 1650, 1000, 1500, 250, 1},
    {20200, 1650, 1000, 1500, 250, 1}, {20600, 1500, 1500, 1500, 0, 1},
    {21000, 1000, 1500, 1500, 200, 1}, {22000, 1000, 1500, 1500, 200, 1},
    {22400, 1500, 1500, 1500, 0, 1},   {22800, 1500, 1000, 1500, 250, 1},
    {23800, 1500, 1000, 1500, 250, 1}, {24200, 1500, 1500, 1500, 0, 1},
    {24600, 1900, 1900, 1900, 200, 1}, {25800, 1900, 1900, 1900, 200, 1},
    {26200, 1500, 1500, 1500, 0, 1},   {26600, 1100, 1100, 1100, 200, 1},
    {27800, 1100, 1100, 1100, 200, 1}, {28200, 1500, 1500, 1500, 0, 1},
    {28600, 1000, 1500, 1500, 200, 1}, {29600, 1000, 1500, 1500, 200, 1},
    {30000, 1500, 1500, 1500, 0, 1},   {30400, 1500, 2000, 1500, 200, 1},
    {31400, 1500, 2000, 1500, 200, 1}, {31800, 1500, 1500, 1500, 0, 1},
    {32200, 2000, 1500, 1000, 200, 1}, {33400, 2000, 1500, 1000, 200, 1},
    {33800, 1500, 1500, 1500, 0, 1},   {34200, 1500, 2000, 1500, 250, 1},
    {35400, 1500, 2000, 1500, 250, 1}, {35800, 1500, 1500, 1500, 0, 1},
    {36200, 1000, 1000, 2000, 250, 1}, {37400, 1000, 1000, 2000, 250, 1},
    {37800, 1500, 1500, 1500, 0, 1},   {38200, 2000, 2000, 1000, 250, 1},
    {39400, 2000, 2000, 1000, 250, 1}, {39800, 1500, 1500, 1500, 0, 1},
    {40200, 1500, 1500, 1500, 0, 1},   {41200, 1500, 1500, 1500, 0, 1},
    {43600, 1500, 1500, 1500, -400, 0}, {45000, 1500, 1500, 1500, -400, 0},
};

static int autotest_clamp_rc(int v) {
    if (v < 1000)
        return 1000;
    if (v > 2000)
        return 2000;
    return v;
}

static void app_autotest_eval(const app_autotest_key *keys, size_t n, uint32_t t_ms,
                              int base_thr, uint16_t rc[4], int *arm) {
    const app_autotest_key *a;
    const app_autotest_key *b;
    size_t i;
    int64_t off = 0, span = 1;
    int r, p, y, td;
    if (!keys || n == 0u) {
        rc[0] = rc[1] = rc[3] = 1500u;
        rc[2] = 1000u;
        *arm = 0;
        return;
    }
    if (t_ms <= keys[0].t_ms) {
        a = b = &keys[0];
    } else if (t_ms >= keys[n - 1u].t_ms) {
        a = b = &keys[n - 1u];
    } else {
        a = &keys[0];
        b = &keys[1];
        for (i = 0u; i + 1u < n; i++) {
            if (t_ms >= keys[i].t_ms && t_ms < keys[i + 1u].t_ms) {
                a = &keys[i];
                b = &keys[i + 1u];
                break;
            }
        }
        span = (int64_t)b->t_ms - (int64_t)a->t_ms;
        off = (int64_t)t_ms - (int64_t)a->t_ms;
        if (span <= 0)
            span = 1;
    }
    if (a == b) {
        r = a->roll;
        p = a->pitch;
        y = a->yaw;
        td = a->thr_delta;
    } else {
        r = (int)((int64_t)a->roll + ((int64_t)b->roll - (int64_t)a->roll) * off / span);
        p = (int)((int64_t)a->pitch + ((int64_t)b->pitch - (int64_t)a->pitch) * off / span);
        y = (int)((int64_t)a->yaw + ((int64_t)b->yaw - (int64_t)a->yaw) * off / span);
        td = (int)((int64_t)a->thr_delta +
                   ((int64_t)b->thr_delta - (int64_t)a->thr_delta) * off / span);
    }
    *arm = (t_ms >= keys[n - 1u].t_ms) ? (int)keys[n - 1u].arm : (int)a->arm;
    if (!*arm) {
        r = p = y = 1500;
        rc[2] = 1000u;
    } else {
        rc[2] = (uint16_t)autotest_clamp_rc(base_thr + td);
    }
    rc[0] = (uint16_t)autotest_clamp_rc(r);
    rc[1] = (uint16_t)autotest_clamp_rc(p);
    rc[3] = (uint16_t)autotest_clamp_rc(y);
}

static void app_inject_frame_hid(app_ctx *ctx, int frame_no) {
    int32_t a[HID_MAX_AXES];
    hid_raw_sample r;
    int i;
    int s;
    if (!ctx->hid_ready || !(ctx->hid_synthetic || ctx->opt.scenario == SCEN_HOTPLUG ||
                             ctx->opt.scenario == SCEN_HOTPLUG_CAL ||
                             ctx->opt.scenario == SCEN_CALBLOCK_RESUME))
        return;
    for (i = 0; i < (int)HID_MAX_AXES; i++)
        a[i] = 1024;
    if ((ctx->opt.scenario == SCEN_AUTOTEST_AXES || ctx->opt.scenario == SCEN_AUTOTEST_ACRO) &&
        (ctx->uist.screen == UI_SCREEN_FLIGHT || ctx->uist.screen == UI_SCREEN_PAUSE)) {
        uint64_t ft = ctx->sim.fc_tick;
        uint64_t arm0 = (uint64_t)MT_APP_SCEN_ARM_TICKS;
        uint16_t rc[4] = {1500u, 1500u, 1000u, 1500u};
        int arm = 0;
        if (ft >= arm0) {
            uint32_t t_ms = (uint32_t)((ft - arm0) / 8ull);
            if (ctx->opt.scenario == SCEN_AUTOTEST_AXES) {
                app_autotest_eval(g_keys_autotest_axes,
                                  sizeof(g_keys_autotest_axes) /
                                      sizeof(g_keys_autotest_axes[0]), t_ms,
                                  ctx->opt.throttle_us, rc, &arm);
            } else {
                app_autotest_eval(g_keys_autotest_acro,
                                  sizeof(g_keys_autotest_acro) /
                                      sizeof(g_keys_autotest_acro[0]), t_ms,
                                  ctx->opt.throttle_us, rc, &arm);
            }
        }
        /* T-212: после crash/respawn BF требует низкий газ в момент AUX low->high
         * (mincheck) — как и в общем HID-пути, держим его на окне re-arm + 100 мс. */
        if (ctx->force_disarm_active && ctx->sim.fc_tick < ctx->rearm_low_until + 800ull)
            rc[2] = 1000u;
        a[0] = us_to_raw(rc[0]);
        a[1] = us_to_raw(rc[1]);
        a[2] = us_to_raw(rc[2]);
        a[3] = us_to_raw(rc[3]);
        a[4] = (arm && !app_arm_forced_low(ctx)) ? 2047 : 0;
        a[5] = 0;
        a[6] = 0;
        a[7] = 1024;
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    /* T-162: детерминированный сценарий «вход всегда» — значения меняются в
     * меню, полёте, паузе, неактивном и свёрнутом окне. */
    if (ctx->opt.scenario == SCEN_RX_BRIDGE) {
        const int block = (frame_no / 45) % 2;
        a[0] = us_to_raw(block ? 1250 : 1750);
        a[1] = us_to_raw(block ? 1700 : 1250);
        a[2] = us_to_raw(block ? 1120 : 1700);
        a[3] = us_to_raw(block ? 1800 : 1600);
        a[4] = 2047;
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    if (ctx->opt.scenario == SCEN_RX_ALWAYS) {
        if (frame_no < 26) {
            /* MAIN/LEVELS (меню): произвольный вход при отсутствии полёта. */
            a[0] = us_to_raw(1750);
            a[1] = us_to_raw(1250);
            a[2] = us_to_raw(1700);
            a[3] = us_to_raw(1600);
            a[4] = 2047;
        } else if (frame_no < 62) {
            /* Полёт: обычный hover-газ, стики в центре. */
            a[0] = 1024;
            a[1] = 1024;
            a[2] = us_to_raw(MT_APP_DEFAULT_THROTTLE_US);
            a[3] = 1024;
            a[4] = (ctx->sim.fc_tick < MT_APP_SCEN_ARM_TICKS) ? 0 : 2047;
        } else if (frame_no < 80) {
            /* Пауза: меняем вход, полётный тик при этом не идёт. */
            a[0] = us_to_raw(1250);
            a[1] = us_to_raw(1700);
            a[2] = us_to_raw(1120);
            a[3] = us_to_raw(1800);
            a[4] = 2047;
        } else if (frame_no < 100) {
            /* Неактивное окно (focus_lost): вход продолжает обновляться. */
            a[0] = us_to_raw(1350);
            a[1] = us_to_raw(1150);
            a[2] = us_to_raw(1350);
            a[3] = us_to_raw(1200);
            a[4] = 2047;
        } else {
            /* Свёрнутое окно (minimized): вход продолжает обновляться. */
            a[0] = us_to_raw(1900);
            a[1] = us_to_raw(1024);
            a[2] = us_to_raw(1600);
            a[3] = us_to_raw(1400);
            a[4] = 2047;
        }
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    if (ctx->opt.scenario == SCEN_CALBLOCK || ctx->opt.scenario == SCEN_CALBLOCK_RESUME) {
        if (ctx->uist.screen == UI_SCREEN_CALIBRATION) {
            for (i = 0; i < (int)HID_MAX_AXES; i++)
                a[i] = 1024;
            if (ctx->opt.scenario == SCEN_CALBLOCK) {
                if (frame_no >= 46 && frame_no <= 59) {
                    int32_t v = (frame_no & 1) ? 2047 : 0;
                    for (i = 0; i < 4; i++)
                        a[i] = v;
                } else if (frame_no >= 62 && frame_no <= 149) {
                    int off = frame_no - 62;
                    int block = off / 22;
                    int phase = off % 22;
                    if (phase < 18) {
                        if (block == 0)
                            a[0] = 2047;
                        else if (block == 1)
                            a[1] = 0;
                        else if (block == 2)
                            a[2] = 2047;
                        else if (block == 3)
                            a[3] = 2047;
                    }
                }
            }
            raw_fill(&r, a);
            r.tick_hint = (uint32_t)ctx->app_tick;
            (void)hid_inject_sample(&r);
            return;
        }
    }
    if (ctx->opt.scenario == SCEN_CALIB) {
        if (ctx->uist.screen == UI_SCREEN_CALIBRATION) {
            /* T-099: детерминированный таймлайн по кадрам — центр (шаг 1), края всех
             * осей (шаг 2), затем 4 направления с удержанием >=250 мс (шаг 3).
             * Каждый кадр ≈133 тика 8 кГц; блок направления 22 кадра: 18 удержание,
             * 4 возврат в центр (сброс захвата). Направления: roll=axis0 вверх,
             * pitch=axis1 вниз (инверсия), throttle=axis2 вверх, yaw=axis3 вверх. */
            (void)s;
            for (i = 0; i < (int)HID_MAX_AXES; i++)
                a[i] = 1024;
            if (frame_no >= 34 && frame_no <= 45) {
                int32_t v = (frame_no & 1) ? 2047 : 0;
                for (i = 0; i < 4; i++)
                    a[i] = v;
            } else if (frame_no >= 46 && frame_no <= 133) {
                int off = frame_no - 46;
                int block = off / 22;
                int phase = off % 22;
                if (phase < 18) {
                    if (block == 0)
                        a[0] = 2047;
                    else if (block == 1)
                        a[1] = 0;
                    else if (block == 2)
                        a[2] = 2047;
                    else if (block == 3)
                        a[3] = 2047;
                }
            }
            raw_fill(&r, a);
            r.tick_hint = (uint32_t)ctx->app_tick;
            (void)hid_inject_sample(&r);
            return;
        }
        if (ctx->uist.screen == UI_SCREEN_BINDINGS) {
            a[4] = (frame_no & 1) ? 2047 : 0;
            a[5] = (frame_no % 3 == 0) ? 0 : 2047;
            a[6] = 1024;
            raw_fill(&r, a);
            r.tick_hint = (uint32_t)ctx->app_tick;
            (void)hid_inject_sample(&r);
            return;
        }
    }
    if (ctx->opt.scenario == SCEN_BINDINGS && ctx->uist.screen == UI_SCREEN_BINDINGS) {
        /* AUX2 (axis5): high -> low (descending) на кадре 72 — игнорируется;
         * AUX4 (axis7): low -> high на кадре 80 — привязка FREE AUX. */
        a[4] = 0;
        a[5] = (frame_no < 72) ? 2047 : 0;
        a[6] = 0;
        a[7] = (frame_no < 80) ? 0 : 2047;
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    /* T-181/T-182: детерминированный ARM/DISARM-таймлайн для сценариев
     * жизненного цикла лога (цикл из двух полётов, короткий полёт, hot-toggle). */
    if ((ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE_CRASH ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_EARLY_CRASH ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_SHORT ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_HOT ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_HOT_ON ||
         ctx->opt.scenario == SCEN_FLIGHT_LOG_FULL) &&
        (ctx->uist.screen == UI_SCREEN_FLIGHT || ctx->uist.screen == UI_SCREEN_PAUSE)) {
        uint64_t ft = ctx->sim.fc_tick;
        int arm = 0;
        uint16_t thr = 1000u;
        const uint64_t arm0 = (uint64_t)MT_APP_SCEN_ARM_TICKS;
        const uint64_t arm_hold = 26000ull; /* 3.25 с в тиках 8 кГц */
        const uint64_t gap = 2400ull;                            /* 0.3 с DISARM */
        if (ctx->opt.scenario == SCEN_FLIGHT_LOG_SHORT) {
            if (ft >= arm0 && ft < arm0 + 8000ull) { /* 1.0 с < 3 с */
                arm = 1;
                thr = (ft < arm0 + 600ull) ? 1000u : (uint16_t)ctx->opt.throttle_us;
            }
        } else if (ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE ||
                   ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE_CRASH ||
                   ctx->opt.scenario == SCEN_FLIGHT_LOG_EARLY_CRASH) {
            const int early = (ctx->opt.scenario == SCEN_FLIGHT_LOG_EARLY_CRASH);
            const uint64_t crash = (ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE_CRASH || early);
            /* T-212: cycle-crash — 5.0 с, чтобы после crash (~3.9 с) успеть
             * respawn (0.35 с) + AUX low->high re-arm (0.3 с) до конца полёта.
             * T-009-frames-fix: после калибровки 5F (T-005, T/W 8.74, AUW 0.628 кг)
             * начало импульса сдвинуто раньше (см. pulse) — crash снова после
             * материализации лога (~3.86 с), respawn/re-arm укладываются в 5.0 с. */
            const uint64_t hold = (ctx->opt.scenario == SCEN_FLIGHT_LOG_CYCLE_CRASH)
                                      ? 40000ull
                                      : (early ? 36000ull : arm_hold);
            uint64_t p = hold;
            int in_flight = 0;
            if (ft >= arm0 && ft < arm0 + hold) {
                p = ft - arm0;
                in_flight = 1;
            } else if (ft >= arm0 + hold + gap &&
                       ft < arm0 + hold + gap + hold) {
                p = ft - (arm0 + hold + gap);
                in_flight = 1;
            }
            if (in_flight) {
                arm = 1;
                if (p < 600ull) {
                    thr = 1000u; /* ARM: нулевой газ */
                } else if (crash) {
                    /* T-192: короткий импульс полного газа на ~3.0 с (сессия лога
                     * уже материализована), затем падение/крэш/авто-респавн.
                     * T-205: early — импульс на ~1.0 с, crash и respawn приходятся
                     * на первые <3 с, до материализации сессии, а полёт длится 4.5 с.
                     * T-209: с согласованным токовым пределом powertrain
                     * (АКБ burst 195 А / ESC 60 А на мотор) короткий импульс
                     * 75 мс даёт недостаточную энергию удара для crash_energy_j;
                     * 100 мс и начало чуть раньше (2.75 с) сохраняют сценарий
                     * крэша/респавна после материализации лога (>=3 с).
                     * T-212: новая батарея 5" Freestyle 45C/90C и ESC/burst-лимиты
                     * снижают импульс тяги; длительность подобрана под энергию удара
                     * > crash_energy_j и тайминги cycle/early crash.
                     * T-009-frames-fix: после калибровки 5F (T-005: T/W 6.53→8.74,
                     * AUW 0.628 кг, 2306.5 1750KV, 51466 C_T 0.169/C_P 0.093) импульс
                     * поднимает дрон выше и падение длится ~1.7 с вместо ~1.0 с;
                     * начало импульса (1200 тиков = 150 мс) сдвинуто раньше:
                     * early 1.0→0.65 с (crash ~2.45 с, respawn ~2.80 с < 3 с),
                     * cycle 2.75→2.0 с (crash ~3.86 с после материализации,
                     * respawn ~4.21 с, re-arm ~4.54 с в пределах hold 5.0 с и 720 кадров). */
                    const uint64_t pulse = early ? 5200ull : 16000ull;
                    thr = (p >= pulse && p < pulse + 1200ull) ? 2000u : 1000u;
                } else {
                    thr = (uint16_t)ctx->opt.throttle_us;
                }
            }
        } else if (ctx->opt.scenario == SCEN_FLIGHT_LOG_FULL) {
            if (ft >= arm0) {
                arm = 1;
                if (ft < arm0 + 600ull)
                    thr = 1000u;
                else if (ft < arm0 + 600ull + 24000ull) /* ~3.0 с висение (порог 3 с) */
                    thr = (uint16_t)MT_APP_DEFAULT_THROTTLE_US;
                else /* финальные ~1 с полный газ до выхода */
                    thr = 2000u;
            }
        } else {
            if (ft >= arm0) {
                arm = 1;
                thr = (ft < arm0 + 600ull) ? 1000u : (uint16_t)ctx->opt.throttle_us;
            }
        }
        a[0] = 1024;
        a[1] = 1024;
        a[3] = 1024;
        a[2] = us_to_raw(thr);
        a[4] = (arm && !app_arm_forced_low(ctx)) ? 2047 : 0;
        a[5] = 0;
        a[6] = 0;
        a[7] = 1024;
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    if (ctx->uist.screen == UI_SCREEN_FLIGHT || ctx->uist.screen == UI_SCREEN_PAUSE) {
        if (ctx->opt.scenario == SCEN_STAGE4 || ctx->opt.scenario == SCEN_STAGE4_BANDO ||
            ctx->opt.scenario == SCEN_INPUT || ctx->opt.scenario == SCEN_HUD_F3) {
            uint64_t ft = ctx->sim.fc_tick;
            uint16_t tus =
                (ft < MT_APP_SCEN_THROTTLE_TICKS) ? 1000u : (uint16_t)ctx->opt.throttle_us;
            /* T-134: проверочные сценарии (stage4/stage4-bando/input) держат
             * roll/pitch/yaw по центру, чтобы проверки паритета/приёмки не
             * искажались демо-стиками. Ненулевые стики — только явный демо-режим
             * --demo-sticks (маркер demo_sticks=1 в сводке). */
            if (ft >= MT_APP_SCEN_THROTTLE_TICKS && ctx->opt.demo_sticks) {
                a[0] = 1177;
                a[1] = 1126;
                a[3] = 973;
            } else {
                a[0] = 1024;
                a[1] = 1024;
                a[3] = 1024;
            }
            a[2] = us_to_raw(tus);
            a[4] = (ft < MT_APP_SCEN_ARM_TICKS || app_arm_forced_low(ctx)) ? 0 : 2047;
            a[5] = 0;
            a[6] = 0;
            a[7] = 1024;
        } else {
            fc_rc_input tmp;
            mt_sim_fc_fill_rc_bf(ctx->sim.fc_tick, (uint16_t)ctx->opt.throttle_us, &tmp);
            /* T-212: после crash/respawn мало AUX low — для BF нужен ещё и низкий газ
             * в момент AUX low->high; держим его на окне re-arm + 100 мс запаса. */
            if (ctx->force_disarm_active && ctx->sim.fc_tick < ctx->rearm_low_until + 800ull)
                tmp.rc_us[2] = 1000u;
            a[0] = us_to_raw(tmp.rc_us[0]);
            a[1] = us_to_raw(tmp.rc_us[1]);
            a[2] = us_to_raw(tmp.rc_us[2]);
            a[3] = us_to_raw(tmp.rc_us[3]);
            a[4] = (tmp.rc_us[4] >= 1700u && !app_arm_forced_low(ctx)) ? 2047 : 0;
            a[5] = 0;
            a[6] = 0;
            a[7] = 1024;
        }
        raw_fill(&r, a);
        r.tick_hint = (uint32_t)ctx->app_tick;
        (void)hid_inject_sample(&r);
        return;
    }
    /* Вне полёта: нейтральный сэмпл, чтобы пульт оставался подключённым. */
    raw_fill(&r, NULL);
    r.tick_hint = (uint32_t)ctx->app_tick;
    (void)hid_inject_sample(&r);
}

static void app_ui_hid_sample(app_ctx *ctx, int frame_no, mt_input_sample *out) {
    memset(out, 0, sizeof(*out));
    if ((ctx->opt.scenario == SCEN_CALIB || ctx->opt.scenario == SCEN_CALBLOCK ||
         ctx->opt.scenario == SCEN_CALBLOCK_RESUME) &&
        ctx->uist.screen == UI_SCREEN_CALIBRATION) {
        /* Как у реального устройства: последний tick-сэмпл в CALIBRATION устарел
         * (hid_tick_begin выключен), живой мастер обязан брать значения из hid_poll_raw. */
        (void)frame_no;
        out->connected = 1u;
        return;
    }
    if (ctx->opt.scenario == SCEN_CALIB && ctx->uist.screen == UI_SCREEN_BINDINGS) {
        out->connected = 1u;
        out->switches = (frame_no & 1) ? 0x1u : 0u;
        return;
    }
    if (ctx->hid_ready) {
        mt_input_tick_sample ts;
        memset(&ts, 0, sizeof(ts));
        if (hid_get_last_sample(&ts) == 0 && (ts.flags & HID_TICK_VALID) != 0u) {
            memcpy(out->ch, ts.ch, sizeof(out->ch));
            out->seq = ts.seq;
            out->switches = ts.switches;
            out->connected =
                ((ts.flags & (HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) == 0u) ? 1u : 0u;
        }
    }
}

static ui_key app_ui_key_from_code(uint8_t code) {
    switch (code) {
    case MT_APP_KEY_UP:
        return UI_KEY_UP;
    case MT_APP_KEY_DOWN:
        return UI_KEY_DOWN;
    case MT_APP_KEY_LEFT:
        return UI_KEY_LEFT;
    case MT_APP_KEY_RIGHT:
        return UI_KEY_RIGHT;
    case MT_APP_KEY_CONFIRM:
        return UI_KEY_CONFIRM;
    case MT_APP_KEY_BACK:
        return UI_KEY_BACK;
    case MT_APP_KEY_PAUSE:
        return UI_KEY_PAUSE;
    case MT_APP_KEY_RESTART:
        return UI_KEY_RESTART;
    case MT_APP_KEY_TAB_PREV:
        return UI_KEY_TAB_PREV;
    case MT_APP_KEY_TAB_NEXT:
        return UI_KEY_TAB_NEXT;
    case MT_APP_KEY_DELETE:
        return UI_KEY_DELETE;
    case MT_APP_KEY_PAGE_UP:
        return UI_KEY_PAGE_UP;
    case MT_APP_KEY_PAGE_DOWN:
        return UI_KEY_PAGE_DOWN;
    case MT_APP_KEY_LANG:
        return UI_KEY_LANG;
    case MT_APP_KEY_OSD_TOGGLE:
        return UI_KEY_OSD_TOGGLE;
    case MT_APP_KEY_DEBUG:
        return UI_KEY_DEBUG;
    default:
        return UI_KEY_NONE;
    }
}

static void app_adjust_snr_key(app_ctx *ctx, uint8_t code, int pressed, int repeat) {
    float delta;
    float before;
    int was_fixed;
    if (!pressed)
        return;
    if (code == MT_APP_KEY_SNR_UP)
        delta = MT_VL_SNR_FIXED_STEP_DB;
    else if (code == MT_APP_KEY_SNR_DOWN)
        delta = -MT_VL_SNR_FIXED_STEP_DB;
    else
        return;
    before = ctx->scene.vl_cfg.snr_fixed_db;
    was_fixed = ctx->scene.vl_cfg.snr_fixed;
    mt_vl_adjust_fixed_snr(&ctx->scene.vl_cfg, delta);
    if (!was_fixed || ctx->scene.vl_cfg.snr_fixed_db != before) {
        ctx->snr_manual_changes++;
        printf("mt_app: SNR_MANUAL snr_db=%.2f fixed=%d screen=%s repeat=%d\n",
               (double)ctx->scene.vl_cfg.snr_fixed_db, ctx->scene.vl_cfg.snr_fixed ? 1 : 0,
               (ctx->ui && ctx->ui_ready) ? ui_screen_id(ctx->uist.screen) : "-", repeat ? 1 : 0);
    }
}

/* T-159: стрелки в полёте управляют камерой только в чистом FLIGHT
 * (без модалок, CMS, загрузки и паузы/других экранов). */
static int app_camera_key_active(const app_ctx *ctx) {
    if (!ctx->ui || !ctx->ui_ready)
        return 0;
    if (ctx->uist.screen != UI_SCREEN_FLIGHT)
        return 0;
    if (ctx->uist.modal != (uint8_t)UI_MODAL_NONE)
        return 0;
    if ((ctx->uist.flags & UI_STATE_FLAG_MODAL_OPEN) != 0u)
        return 0;
    if (ctx->uist.cms_active)
        return 0;
    if (ctx->load_progress.active)
        return 0;
    return 1;
}

static int app_adjust_camera_key(app_ctx *ctx, uint8_t code, int pressed, int repeat) {
    ui_gfx_settings g;
    int dfov = 0;
    int dtilt = 0;
    int nf, nt;
    int saved = 0;
    if (!pressed || !app_camera_key_active(ctx))
        return 0;
    if (code == MT_APP_KEY_LEFT)
        dfov = -(int)UI_GFX_CAM_FOV_STEP;
    else if (code == MT_APP_KEY_RIGHT)
        dfov = (int)UI_GFX_CAM_FOV_STEP;
    else if (code == MT_APP_KEY_UP)
        dtilt = (int)UI_GFX_CAM_TILT_STEP;
    else if (code == MT_APP_KEY_DOWN)
        dtilt = -(int)UI_GFX_CAM_TILT_STEP;
    else
        return 0;
    ui_gfx_get(ctx->ui, &g);
    nf = (int)g.camera_fov_deg + dfov;
    nt = (int)g.camera_tilt_deg + dtilt;
    if (nf < (int)UI_GFX_CAM_FOV_MIN)
        nf = (int)UI_GFX_CAM_FOV_MIN;
    if (nf > (int)UI_GFX_CAM_FOV_MAX)
        nf = (int)UI_GFX_CAM_FOV_MAX;
    if (nt < (int)UI_GFX_CAM_TILT_MIN)
        nt = (int)UI_GFX_CAM_TILT_MIN;
    if (nt > (int)UI_GFX_CAM_TILT_MAX)
        nt = (int)UI_GFX_CAM_TILT_MAX;
    if (nf == (int)g.camera_fov_deg && nt == (int)g.camera_tilt_deg)
        return 1; /* на пределе: клавиша всё равно принадлежит камере */
    g.camera_fov_deg = (uint8_t)nf;
    g.camera_tilt_deg = (uint8_t)nt;
    ui_gfx_clamp(&g);
    ui_gfx_set(ctx->ui, &g);
    ui_gfx_get(ctx->ui, &g);
    ctx->settings.gfx = g;
    ctx->applied_gfx = g;
    app_apply_camera_controls(ctx, &g);
    ctx->camera_manual_changes++;
    if (!ctx->settings.disabled) {
        char serr[160];
        serr[0] = '\0';
        if (app_settings_save(&ctx->settings, &ctx->uist, serr, sizeof(serr)) == 0)
            saved = 1;
    }
    printf("mt_app: CAMERA_MANUAL fov=%u tilt=%u screen=%s repeat=%d saved=%d\n",
           (unsigned)g.camera_fov_deg, (unsigned)g.camera_tilt_deg, ui_screen_id(ctx->uist.screen),
           repeat ? 1 : 0, saved);
    return 1;
}

static int app_try_restart(app_ctx *ctx);

static void app_push_key(app_ctx *ctx, uint8_t code, int pressed, int repeat) {
    ui_key_event ev;
    ui_key key;
    /* T-101 (PP3): выбор HID-устройства/клавиатуры в строке «Устройство»
     * вкладки «Ввод» настроек (LEFT/RIGHT). UI-строку не меняем. */
    if (ctx->hid_hotplug_active && pressed && !repeat && ctx->ui &&
        ctx->uist.screen == UI_SCREEN_SETTINGS && ctx->uist.tab == 2u && ctx->uist.focus == 0u &&
        (code == MT_APP_KEY_LEFT || code == MT_APP_KEY_RIGHT)) {
        app_hid_device_cycle(ctx, code == MT_APP_KEY_RIGHT ? 1 : -1);
        return;
    }
    /* T-159: в полёте ←/→ меняют FOV, ↑/↓ — угол подъёма камеры. */
    if (app_adjust_camera_key(ctx, code, pressed, repeat))
        return;
    /* T-096: ручное SNR в полёте обрабатывается в приложении, в UI не идёт. */
    if (code == MT_APP_KEY_SNR_UP || code == MT_APP_KEY_SNR_DOWN) {
        app_adjust_snr_key(ctx, code, pressed, repeat);
        return;
    }
    if (!ctx->ui)
        return;
    key = app_ui_key_from_code(code);
    if (key == UI_KEY_NONE)
        return;
    /* T-094 (HR-002-2g): R — горячий рестарт в полёте/паузе. UI не обрабатывает
     * R в PAUSE и не может открыть модалку поверх FLIGHT (accepts_modal=0),
     * поэтому после 3 с полёта R «молчал»; приложение обрабатывает R само. */
    if (key == UI_KEY_RESTART && pressed && !repeat) {
        if (app_try_restart(ctx))
            return;
    }
    memset(&ev, 0, sizeof(ev));
    ev.struct_size = (uint32_t)sizeof(ev);
    ev.key = key;
    ev.pressed = pressed ? 1u : 0u;
    ev.repeat = repeat ? 1u : 0u;
    ev.source = (uint8_t)UI_SRC_SYSTEM;
    ev.tick = (mt_tick_t)ctx->app_tick;
    (void)ui_input_key(ctx->ui, &ctx->uist, &ev);
}

/* T-102 (PP5, Q9): синхронизация состояния горячего TCP/MSP-моста Betaflight
 * Configurator в ui_layer (приватный канал ui_ext.h; ui_layer.h не меняется). */
static void app_bf_bridge_sync_ui(app_ctx *ctx, uint8_t notice) {
    app_bf_bridge_info bi;
    uint8_t err_code = UI_BF_ERR_NONE;
    uint16_t port;
    if (!ctx)
        return;
    memset(&bi, 0, sizeof(bi));
    if (ctx->bf_bridge)
        app_bf_bridge_get_info(ctx->bf_bridge, &bi);
    if (bi.available) {
        if (bi.error == (uint8_t)APP_BF_BRIDGE_ERR_PORT_BUSY)
            err_code = UI_BF_ERR_PORT_BUSY;
        else if (bi.error == (uint8_t)APP_BF_BRIDGE_ERR_START ||
                 bi.error == (uint8_t)APP_BF_BRIDGE_ERR_TRANSPORT)
            err_code = UI_BF_ERR_GENERAL;
    }
    if (bi.running && bi.bound_port != 0u)
        ctx->bf_bridge_port = bi.bound_port;
    port = bi.running ? bi.bound_port : bi.configured_port;
    if (port == 0u)
        port = (uint16_t)ctx->opt.bf_bridge_port;
    if (ctx->ui)
        ui_bf_bridge_set_state(ctx->ui, bi.available, bi.running, err_code, port, notice);
}

static void app_bf_bridge_toggle(app_ctx *ctx) {
    app_bf_bridge_info bi;
    uint8_t notice = (uint8_t)UI_BF_NOTICE_NONE;
    if (!ctx || !ctx->bf_bridge)
        return;
    memset(&bi, 0, sizeof(bi));
    app_bf_bridge_get_info(ctx->bf_bridge, &bi);
    if (!bi.available) {
        uint16_t dummy = 0u;
        (void)app_bf_bridge_start(ctx->bf_bridge, ctx->sim.fc, &dummy);
        app_bf_bridge_get_info(ctx->bf_bridge, &bi);
        printf("mt_app: BF_BRIDGE_UNAVAILABLE detail=%s\n", bi.detail);
        app_bf_bridge_sync_ui(ctx, (uint8_t)UI_BF_NOTICE_ERR_UNAVAILABLE);
        return;
    }
    if (app_bf_bridge_is_running(ctx->bf_bridge)) {
        const uint16_t old_port = ctx->bf_bridge_port;
        const uint8_t had_client = bi.client_connected;
        (void)app_bf_bridge_stop(ctx->bf_bridge, ctx->sim.fc);
        if (had_client)
            printf("mt_app: BF_BRIDGE_CLIENT connected=0 reason=stop\n");
        printf("mt_app: BF_BRIDGE_STOP port=%u\n", (unsigned)old_port);
        notice = (uint8_t)UI_BF_NOTICE_STOPPED;
        /* T-147: после остановки моста VCP снова свободен для UI-опроса PID. */
        app_bf_request_info(ctx);
    } else {
        uint16_t port = 0u;
        int rc;
        ctx->bf_msp_requested = 0;
        ctx->bf_msp_len = 0u;
        rc = app_bf_bridge_start(ctx->bf_bridge, ctx->sim.fc, &port);
        app_bf_bridge_get_info(ctx->bf_bridge, &bi);
        if (rc == 0) {
            ctx->bf_bridge_port = port;
            printf("mt_app: BF_BRIDGE_START host=127.0.0.1 port=%u\n", (unsigned)port);
            notice = (uint8_t)UI_BF_NOTICE_STARTED;
        } else {
            printf("mt_app: BF_BRIDGE_ERROR reason=%s detail=%s\n",
                   app_bf_bridge_error_name((app_bf_bridge_err)bi.error), bi.detail);
            if (bi.error == (uint8_t)APP_BF_BRIDGE_ERR_PORT_BUSY)
                notice = (uint8_t)UI_BF_NOTICE_ERR_BUSY;
            else if (bi.error == (uint8_t)APP_BF_BRIDGE_ERR_UNAVAILABLE)
                notice = (uint8_t)UI_BF_NOTICE_ERR_UNAVAILABLE;
            else
                notice = (uint8_t)UI_BF_NOTICE_ERR_START;
        }
    }
    app_bf_bridge_sync_ui(ctx, notice);
}

/* T-005: переключение TCP-моста 4-way ESC (строка 1 редактора ESC). */
static void app_esc_bridge_toggle(app_ctx *ctx) {
    app_esc_bridge_info bi;
    uint8_t notice = (uint8_t)UI_ESC_NOTICE_NONE;
    if (!ctx || !ctx->esc_bridge || !ctx->esc_engine_ready)
        return;
    memset(&bi, 0, sizeof(bi));
    app_esc_bridge_get_info(ctx->esc_bridge, &bi);
    if (!bi.available) {
        uint16_t dummy = 0u;
        (void)app_esc_bridge_start(ctx->esc_bridge, &ctx->esc_engine, &dummy);
        app_esc_bridge_get_info(ctx->esc_bridge, &bi);
        printf("mt_app: ESC_BRIDGE_ERROR reason=unavailable detail=%s\n", bi.detail);
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_ERR_UNAVAILABLE);
        return;
    }
    if (app_esc_bridge_is_running(ctx->esc_bridge)) {
        const uint16_t old_port = ctx->esc_bridge_port;
        const uint8_t had_client = bi.client_connected;
        (void)app_esc_bridge_stop(ctx->esc_bridge);
        if (had_client)
            printf("mt_app: ESC_BRIDGE_CLIENT connected=0 reason=stop\n");
        printf("mt_app: ESC_BRIDGE_STOP port=%u\n", (unsigned)old_port);
        notice = (uint8_t)UI_ESC_NOTICE_STOPPED;
    } else {
        uint16_t port = 0u;
        int rc;
        app_esc_sync_engine(ctx);
        rc = app_esc_bridge_start(ctx->esc_bridge, &ctx->esc_engine, &port);
        app_esc_bridge_get_info(ctx->esc_bridge, &bi);
        if (rc == 0) {
            ctx->esc_bridge_port = port;
            printf("mt_app: ESC_BRIDGE_START host=127.0.0.1 port=%u\n", (unsigned)port);
            notice = (uint8_t)UI_ESC_NOTICE_STARTED;
        } else {
            printf("mt_app: ESC_BRIDGE_ERROR reason=%s detail=%s\n",
                   app_esc_bridge_error_name((app_esc_bridge_err)bi.error), bi.detail);
            if (bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_PORT_BUSY)
                notice = (uint8_t)UI_ESC_NOTICE_ERR_BUSY;
            else if (bi.error == (uint8_t)APP_ESC_BRIDGE_ERR_UNAVAILABLE)
                notice = (uint8_t)UI_ESC_NOTICE_ERR_UNAVAILABLE;
            else
                notice = (uint8_t)UI_ESC_NOTICE_ERR_START;
        }
    }
    app_esc_sync_ui(ctx, notice);
}

/* T-005: применить правку поля редактора ESC к defaults, движку и миру
 * (экран настроек — меню, между тиками; в полёте мир не трогаем). */
static void app_esc_apply_world_after_edit(app_ctx *ctx) {
    app_esc_sync_engine(ctx);
    if (ctx->sim.world && !ctx->flight_active)
        (void)app_esc_apply_world(ctx, ctx->sim.world, ctx->preset_path_storage);
    app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
}

static void app_esc_edit_field(app_ctx *ctx, app_esc_field field, uint32_t value) {
    int rc;
    if (!ctx)
        return;
    rc = app_esc_settings_set_field(&ctx->settings.esc, APP_ESC_SCOPE_DEFAULTS, NULL, 0, field,
                                    value);
    printf("mt_app: ESC_EDIT field=%u value=%u changed=%d\n", (unsigned)field, (unsigned)value,
           rc);
    if (rc > 0)
        app_esc_apply_world_after_edit(ctx);
    else
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
}

static void app_esc_edit_melody(app_ctx *ctx, int on) {
    esc_bluejay_settings def;
    uint8_t mel[APP_ESC_MELODY_SIZE];
    size_t len = 0u;
    int rc;
    if (!ctx)
        return;
    esc_bluejay_settings_defaults(&def);
    memset(mel, 0xFF, sizeof(mel));
    if (on) {
        while (len < sizeof(def.startup_melody) && def.startup_melody[len] != 0xFFu)
            len++;
        if (len > sizeof(mel))
            len = sizeof(mel);
        memcpy(mel, def.startup_melody, len);
    }
    rc = app_esc_settings_set_melody(&ctx->settings.esc, APP_ESC_SCOPE_DEFAULTS, NULL, 0, mel, len);
    printf("mt_app: ESC_EDIT field=melody value=%u len=%u changed=%d\n", (unsigned)(on ? 1 : 0),
           (unsigned)len, rc);
    if (rc > 0)
        app_esc_apply_world_after_edit(ctx);
    else
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
}

/* T-005: сохранение settings_esc.json из редактора ESC. */
static void app_esc_save_from_ui(app_ctx *ctx) {
    char eerr[160];
    app_esc_settings_info si;
    int rc;
    if (!ctx)
        return;
    eerr[0] = '\0';
    rc = app_esc_settings_save(&ctx->settings.esc, eerr, sizeof(eerr));
    app_esc_settings_info_get(&ctx->settings.esc, &si);
    printf("mt_app: ESC_SETTINGS_SAVED path=%s ok=%d skipped=%d saves=%u dirty=%d corrupt=%d\n",
           si.path[0] ? si.path : "-", rc == 0 ? 1 : 0, si.disabled ? 1 : 0, (unsigned)si.saves,
           si.dirty, si.corrupt);
    if (rc != 0) {
        printf("mt_app: ESC_SETTINGS_SAVE_ERR err=%s\n", eerr[0] ? eerr : "write error");
        err_msg("MT-E-IO-WRITE", "ESC settings save failed: %s", eerr[0] ? eerr : "write error");
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_SAVE_ERR);
        return;
    }
    app_esc_apply_world_after_edit(ctx);
    if (!si.disabled)
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_SAVED);
    else
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
}

/* T-005: сброс к дефолтам Bluejay v0.21 из редактора ESC. */
static void app_esc_reset_from_ui(app_ctx *ctx) {
    int changed;
    app_esc_settings_info si;
    if (!ctx)
        return;
    changed = app_esc_settings_reset_to_defaults(&ctx->settings.esc);
    app_esc_settings_info_get(&ctx->settings.esc, &si);
    printf("mt_app: ESC_SETTINGS_RESET changed=%d dirty=%d active=%d\n", changed, si.dirty,
           si.active);
    app_esc_apply_world_after_edit(ctx);
    app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_RESET);
}

static void app_cal_auto_abort(app_ctx *ctx, uint8_t notice, const char *reason) {
    if (!ctx || !ctx->cal_auto_active)
        return;
    ctx->cal_auto_active = 0;
    ctx->cal_auto_action = 0;
    if (ctx->ui) {
        ui_cal_notice_set(ctx->ui, notice);
        ui_calibration_reset(ctx->ui);
        if (ctx->uist.screen != UI_SCREEN_LEVELS)
            (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_LEVELS, (mt_tick_t)ctx->app_tick);
    }
    printf("mt_app: CALIBRATION_AUTO_ABORT reason=%s key=%s\n", reason ? reason : "unknown",
           ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-");
}

static void app_log_ui_event(app_ctx *ctx, const ui_event *ev) {
    (void)ctx;
    switch (ev->type) {
    case UI_EVT_SCREEN_CHANGED:
        printf("mt_app: SCREEN from=%s to=%s\n", ui_screen_id((ui_screen)ev->a),
               ui_screen_id((ui_screen)ev->b));
        break;
    case UI_EVT_MODAL_OPEN:
        printf("mt_app: MODAL_OPEN modal=%u\n", (unsigned)ev->a);
        break;
    case UI_EVT_MODAL_CLOSE:
        printf("mt_app: MODAL_CLOSE modal=%u choice=%u\n", (unsigned)ev->a, (unsigned)ev->b);
        break;
    case UI_EVT_CALIBRATION_STEP:
        printf("mt_app: CAL_STEP step=%u status=%u\n", (unsigned)ev->a, (unsigned)ev->b);
        break;
    case UI_EVT_CALIBRATION_COMPLETED:
        printf("mt_app: CAL_COMPLETED result=%u\n", (unsigned)ev->a);
        break;
    default:
        break;
    }
}

static void app_poll_ui_events(app_ctx *ctx) {
    ui_event evs[16];
    uint32_t n;
    uint32_t i;
    if (!ctx->ui)
        return;
    for (;;) {
        n = ui_poll_events(ctx->ui, evs, 16u);
        if (n == 0u)
            break;
        for (i = 0u; i < n; i++) {
            (void)app_settings_on_event(&ctx->settings, &evs[i]);
            /* T-255: настройки звука — зеркало app_audio и автосохранение. */
            if (evs[i].type == UI_EVT_VALUE_CHANGED) {
                uint32_t ea = evs[i].a;
                if (ea >= UI_AUDIO_EVT_FIELD_BASE &&
                    ea < UI_AUDIO_EVT_FIELD_BASE + (uint32_t)UI_AUDIO_FIELD_COUNT) {
                    printf("mt_app: AUDIO_EDIT field=%u dir=%d\n",
                           (unsigned)(ea - UI_AUDIO_EVT_FIELD_BASE), (int)(int32_t)evs[i].b);
                    (void)app_audio_ui_sync(ctx, 0);
                } else if (ea == UI_AUDIO_EVT_OPEN) {
                    printf("mt_app: AUDIO_OPEN screen=audio\n");
                } else if (ea == UI_AUDIO_EVT_CLOSE) {
                    (void)app_audio_ui_sync(ctx, 1);
                    printf("mt_app: AUDIO_CLOSE saved=%u\n", (unsigned)ctx->settings.audio.saves);
                }
            }
            /* T-005: редактор ESC Bluejay (строка 9 «ESC (Bluejay)») и мост 4-way. */
            if (evs[i].type == UI_EVT_VALUE_CHANGED) {
                uint32_t ea = evs[i].a;
                if (ea == 0x1309u) {
                    printf("mt_app: ESC_EDITOR_ROW9\n");
                } else if (ea == UI_ESC_EVT_OPEN) {
                    printf("mt_app: ESC_EDITOR_OPEN\n");
                    app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
                } else if (ea == UI_ESC_EVT_CLOSE) {
                    printf("mt_app: ESC_EDITOR_CLOSE dirty=%u\n", (unsigned)(evs[i].b & 1u));
                } else if (ea == UI_ESC_EVT_MOTOR) {
                    printf("mt_app: ESC_MOTOR motor=%u\n", (unsigned)evs[i].b);
                    app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_NONE);
                } else if (ea >= UI_ESC_EVT_FIELD_BASE &&
                           ea < UI_ESC_EVT_FIELD_BASE + (uint32_t)APP_ESC_FIELD_COUNT) {
                    app_esc_edit_field(ctx, (app_esc_field)(ea - UI_ESC_EVT_FIELD_BASE), evs[i].b);
                } else if (ea == UI_ESC_EVT_MELODY) {
                    app_esc_edit_melody(ctx, evs[i].b ? 1 : 0);
                } else if (ea == UI_ESC_EVT_SAVE) {
                    app_esc_save_from_ui(ctx);
                } else if (ea == UI_ESC_EVT_RESET) {
                    app_esc_reset_from_ui(ctx);
                } else if (ea == UI_ESC_EVT_BRIDGE_TOGGLE) {
                    app_esc_bridge_toggle(ctx);
                }
            }
            /* T-102: кнопка «Подключить/Отключить» на вкладке «Дрон/VTX». */
            if (evs[i].type == UI_EVT_VALUE_CHANGED && evs[i].a == 0x1308u) {
                app_bf_bridge_toggle(ctx);
#ifdef MT_FC_BACKEND_BETAFLIGHT
                app_drone_control_refresh(ctx, "bridge", 1);
#endif
            }
#ifdef MT_FC_BACKEND_BETAFLIGHT
            /* T-219: экран «Профиль управления» и чтение BF при открытии настроек. */
            app_drone_control_ui_event(ctx, &evs[i]);
            if (evs[i].type == UI_EVT_SCREEN_CHANGED &&
                evs[i].b == (uint32_t)UI_SCREEN_SETTINGS)
                app_drone_control_refresh(ctx, "screen_open", 1);
#endif
            app_log_ui_event(ctx, &evs[i]);
            if (evs[i].type == UI_EVT_CALIBRATION_COMPLETED && evs[i].a != 0u &&
                ctx->cal_auto_active) {
                app_cal_auto_abort(ctx,
                                   evs[i].a == 1u ? (uint8_t)UI_CAL_NOTICE_CANCELLED
                                                  : (uint8_t)UI_CAL_NOTICE_FAILED,
                                   evs[i].a == 1u ? "cancelled" : "failed");
            }
        }
    }
    app_sync_gfx_from_ui(ctx);
    app_sync_flight_log_from_ui(ctx);
}

/* ------------------------------------------------- T-151: лог полёта/BB */

static void app_flight_log_fill_row(const app_ctx *ctx, uint64_t t_ms,
                                    app_flight_log_row *row) {
    const app_sim *s;
    int i;
    if (!ctx || !row)
        return;
    s = &ctx->sim;
    memset(row, 0, sizeof(*row));
    row->t_ms = t_ms;
    row->rc_a = s->rc.rc_us[0]; /* A (roll) */
    row->rc_e = s->rc.rc_us[1]; /* E (pitch) */
    row->rc_t = s->rc.rc_us[2]; /* T (throttle) */
    row->rc_r = s->rc.rc_us[3]; /* R (yaw) */
    row->roll = s->st.gyro_body.x;
    row->pitch = s->st.gyro_body.y;
    row->yaw = s->st.gyro_body.z;
    row->armed = (s->fcout.status_flags & FC_STATUS_ARMED) ? 1u : 0u;
    row->status = s->fcout.status_flags;
    for (i = 0; i < 4; i++) {
        row->motor[i] = s->fcout.motor_cmd[i];
        row->dshot[i] = s->fcout.dshot[i];
    }
    /* T-192: телеметрия АКБ/питания в строке лога. */
    row->vbat = s->st.vbat_v;
    row->ibat = s->st.ibat_a;
    {
        float cells = (ctx->desc.powertrain.battery.cells_series > 0u)
                          ? (float)ctx->desc.powertrain.battery.cells_series
                          : 1.0f;
        row->cell_v_min = s->st.vbat_v / cells;
    }
    row->soc = s->st.soc;
}

/* T-165/T-181: эффективные параметры лога полёта.
 * Приоритеты: --no-flight-log > --flight-log[=<dir>] > --blackbox* >
 * settings.flight_log (default OFF). bb_on — выгрузка .bbl приложением; сам
 * модуль памяти/FLASHFS у FC Betaflight настроен всегда (T-181). */
static void app_flight_log_compute(const app_ctx *ctx, int *log_on, int *bb_on) {
    const app_options *o = &ctx->opt;
    int lg = ctx->settings.flight_log ? 1 : 0;
    int bb;
    if (o->flight_log_off) /* sticky: --no-flight-log сильнее --flight-log */
        lg = 0;
    else if (o->flight_log_set)
        lg = o->flight_log ? 1 : 0;
#ifdef MT_FC_BACKEND_BETAFLIGHT
    if (o->blackbox_off)
        bb = 0;
    else if (o->blackbox_explicit)
        bb = 1;
    else
        bb = lg ? 1 : 0;
#else
    (void)o;
    bb = 0;
#endif
    if (log_on)
        *log_on = lg;
    if (bb_on)
        *bb_on = bb;
}

static const char *app_flight_log_source(const app_ctx *ctx) {
    const app_options *o = &ctx->opt;
    if (o->flight_log_off || o->flight_log_set)
        return "cli";
    if (o->blackbox_off || o->blackbox_explicit)
        return "cli-blackbox";
    return "setting";
}

static void app_init_flight_log(app_ctx *ctx) {
    app_flight_log_cfg lcfg;
    int log_on = 0;
    int bb_on = 0;
    if (!ctx)
        return;
    app_flight_log_compute(ctx, &log_on, &bb_on);
    ctx->opt.flight_log = log_on;
    ctx->opt.blackbox = bb_on;
    app_flight_log_cfg_init(&lcfg);
    /* ADR-045: backend Betaflight всегда доступен; BLACKBOX_UNAVAILABLE не emit. */
    lcfg.enabled = (log_on || bb_on) ? 1 : 0;
    lcfg.csv_enabled = log_on ? 1 : 0;
    lcfg.blackbox_enabled = bb_on ? 1 : 0;
    if (ctx->opt.flight_log_dir) {
        lcfg.root = ctx->opt.flight_log_dir;
    } else {
        char base[1000];
        char sdir[1000];
        int have_dir = 0;
        if (ctx->opt.settings_explicit &&
            app_paths_dirname(ctx->opt.settings_path, sdir, sizeof(sdir)) && sdir[0]) {
            (void)app_paths_join(ctx->opt.flight_log_dir_buf,
                                 sizeof(ctx->opt.flight_log_dir_buf), sdir,
                                 APP_FLIGHT_LOG_DEFAULT_ROOT);
            have_dir = ctx->opt.flight_log_dir_buf[0] != '\0';
        } else if (app_paths_resolve(base, sizeof(base), APP_FLIGHT_LOG_DEFAULT_ROOT)) {
            (void)app_paths_join(ctx->opt.flight_log_dir_buf,
                                 sizeof(ctx->opt.flight_log_dir_buf), base, "");
            have_dir = ctx->opt.flight_log_dir_buf[0] != '\0';
        }
        lcfg.root = have_dir ? ctx->opt.flight_log_dir_buf : APP_FLIGHT_LOG_DEFAULT_ROOT;
    }
    lcfg.rate_hz = ctx->opt.flight_log_rate_hz;
    lcfg.max_rows = ctx->opt.flight_log_max_rows;
    lcfg.blackbox_out = ctx->opt.blackbox_out;
    lcfg.autotest = ctx->opt.autotest ? 1 : 0;
    app_flight_log_init(&ctx->flog, &lcfg);
    printf("mt_app: FLIGHT_LOG_CONFIG enabled=%d csv=%d blackbox=%d source=%s\n",
           ctx->flog.cfg.enabled, ctx->flog.cfg.csv_enabled, ctx->flog.cfg.blackbox_enabled,
           app_flight_log_source(ctx));
}

/* T-165: применение настройки, переключённой в UI во время запуска. */
static void app_flight_log_apply_runtime(app_ctx *ctx) {
    int log_on = 0;
    int bb_on = 0;
    int old_log;
    int old_bb;
    int was_on;
    int now_on;
    if (!ctx)
        return;
    app_flight_log_compute(ctx, &log_on, &bb_on);
    old_log = ctx->flog.cfg.csv_enabled;
    old_bb = ctx->flog.cfg.blackbox_enabled;
    was_on = (old_log || old_bb);
    now_on = (log_on || bb_on);
    if (old_log != (log_on ? 1 : 0) || old_bb != (bb_on ? 1 : 0) ||
        ctx->flog.cfg.enabled != (now_on ? 1 : 0)) {
        /* T-181/T-182: выключение на лету — корректно завершить текущий
         * CSV/полёт и BB-дамп (короткий полёт будет отброшен). */
        if (was_on && ((old_log && !log_on) || (old_bb && !bb_on))) {
            if (ctx->flog.flight_open) {
                (void)app_flight_log_end_active(ctx, "setting_off", 0);
            } else if (ctx->flog.session_open) {
                app_flight_log_close(&ctx->flog);
            }
        }
        ctx->flog.cfg.csv_enabled = log_on ? 1 : 0;
        ctx->flog.cfg.blackbox_enabled = bb_on ? 1 : 0;
        ctx->flog.cfg.enabled = now_on ? 1 : 0;
        ctx->opt.flight_log = log_on;
        ctx->opt.blackbox = bb_on;
        printf("mt_app: FLIGHT_LOG_CONFIG enabled=%d csv=%d blackbox=%d source=ui\n",
               ctx->flog.cfg.enabled, ctx->flog.cfg.csv_enabled, ctx->flog.cfg.blackbox_enabled);
    }
    /* T-181: включение на лету — начать новую запись без перезапуска: если FC
     * уже armed, стартуем новый полёт-запись с текущего момента; иначе (в
     * меню/до взлёта) запись начнётся по штатному rising edge ARM. */
    if (now_on && !was_on && ctx->sim.fc && ctx->sim.world && ctx->flight_active &&
        (ctx->sim.fcout.status_flags & FC_STATUS_ARMED) && !ctx->flog.flight_open) {
        app_flight_log_begin_flight(ctx);
        ctx->flog_arm_prev = 1;
    }
}

static void app_sync_flight_log_from_ui(app_ctx *ctx) {
    uint8_t v;
    if (!ctx || !ctx->ui || !ctx->ui_ready)
        return;
    v = ui_flight_log_get(ctx->ui);
    if (ctx->settings.flight_log != v) {
        ctx->settings.flight_log = v;
        app_flight_log_apply_runtime(ctx);
    }
}

static int app_flight_log_ensure_session(app_ctx *ctx) {
    app_flight_log_info info;
    if (!ctx || !ctx->flog.cfg.enabled)
        return 0;
    if (ctx->flog.session_open)
        return 1;
    memset(&info, 0, sizeof(info));
    info.backend = app_backend_name();
    info.preset = ctx->preset_path_storage[0] ? ctx->preset_path_storage : ctx->opt.preset_path;
    info.level = ctx->level_path_storage[0] ? ctx->level_path_storage : ctx->opt.level_path;
    info.seed = ctx->desc.master_seed;
    info.app_version = MT_APP_VERSION;
    info.git_commit = MT_APP_GIT_COMMIT;
    return app_flight_log_session_begin(&ctx->flog, &info);
}

static void app_flight_log_begin_flight(app_ctx *ctx) {
    app_flight_log_info info;
    app_flight_log_row row;
    if (!ctx || !ctx->sim.fc || !ctx->sim.world)
        return;
    if (!ctx->flog.cfg.enabled || ctx->flog.flight_open)
        return;
    if (!ctx->flog.cfg.csv_enabled && !ctx->flog.cfg.blackbox_enabled)
        return;
    memset(&info, 0, sizeof(info));
    info.backend = app_backend_name();
    info.preset = ctx->preset_path_storage[0] ? ctx->preset_path_storage : ctx->opt.preset_path;
    info.level = ctx->level_path_storage[0] ? ctx->level_path_storage : ctx->opt.level_path;
    info.seed = ctx->desc.master_seed;
    info.app_version = MT_APP_VERSION;
    info.git_commit = MT_APP_GIT_COMMIT;
    app_flight_log_fill_row(ctx, 0u, &row);
    ctx->flog_arm_tick = ctx->sim.tick_count;
    if (app_flight_log_flight_begin(&ctx->flog, &info, &row)) {
        ctx->flog_flights_started++;
        ctx->flog_was_menu = 0;
    }
}

#ifdef MT_FC_BACKEND_BETAFLIGHT
static int app_blackbox_write_file(app_ctx *ctx, const char *path) {
    FILE *f;
    uint8_t buf[4096];
    size_t n;
    uint64_t total = 0u;
    if (!ctx || !ctx->sim.fc || !path || !path[0])
        return 0;
    if (fc_blackbox_seek(ctx->sim.fc, 0u) != 0)
        return 0;
    f = fopen(path, "wb");
    if (!f) {
        printf("mt_app: BLACKBOX_OPEN_FAILED path=%s\n", path);
        return 0;
    }
    while ((n = fc_blackbox_read(ctx->sim.fc, buf, sizeof(buf))) > 0u) {
        if (fwrite(buf, 1u, n, f) != n) {
            fclose(f);
            printf("mt_app: BLACKBOX_WRITE_FAILED path=%s\n", path);
            return 0;
        }
        total += (uint64_t)n;
    }
    fclose(f);
    printf("mt_app: BLACKBOX_DUMP path=%s bytes=%llu log_number=%u\n", path,
           (unsigned long long)total, (unsigned)ctx->sim.fcout.bb_log_number);
    if (total > 0u)
        ctx->bb_dumps++;
    return total > 0u ? 1 : 0;
}

static void app_blackbox_erase_fc(app_ctx *ctx) {
    if (!ctx || !ctx->sim.fc)
        return;
    if (!ctx->fcfg.bb.enabled || ctx->fcfg.bb.device != (uint8_t)FC_BB_DEVICE_FLASH)
        return;
    fc_blackbox_erase(ctx->sim.fc);
    ctx->bb_erases++;
    printf("mt_app: BLACKBOX_ERASE ok=1\n");
}

static int app_blackbox_dump_active(app_ctx *ctx, const char *session_dir) {
    uint32_t size;
    char path[1500];
    if (!ctx || !ctx->sim.fc || !ctx->flog.cfg.blackbox_enabled)
        return 0;
    if (!ctx->fcfg.bb.enabled || ctx->fcfg.bb.device != (uint8_t)FC_BB_DEVICE_FLASH)
        return 0;
    size = fc_blackbox_size(ctx->sim.fc);
    if (size == 0u)
        return 0;
    if (ctx->opt.blackbox_out && ctx->opt.blackbox_out[0]) {
        return app_blackbox_write_file(ctx, ctx->opt.blackbox_out);
    }
    if (!session_dir || !session_dir[0]) {
        if (!app_flight_log_ensure_session(ctx))
            return 0;
        session_dir = ctx->flog.session_dir;
    }
    {
        int idx;
        for (idx = 1; idx <= 99; idx++) {
            if (idx == 1)
                snprintf(path, sizeof(path), "%s/flight.bbl", session_dir);
            else
                snprintf(path, sizeof(path), "%s/flight_%d.bbl", session_dir, idx);
            if (!file_exists(path))
                return app_blackbox_write_file(ctx, path);
        }
    }
    return 0;
}
#endif

/* T-182: завершение записи полёта (DISARM / restart / reset / exit / setting_off). */
static int app_flight_log_end_active(app_ctx *ctx, const char *reason, int restart_mode) {
    uint64_t end_ms = 0u;
    int saved = 0;
    int session_materialized;
    char sdir[1200];
    if (!ctx || !ctx->flog.flight_open)
        return 0;
    if (ctx->sim.fc && ctx->sim.tick_count >= ctx->flog_arm_tick)
        end_ms = (ctx->sim.tick_count - ctx->flog_arm_tick) * 1000ull / APP_FLIGHT_LOG_TICK_HZ;
    if (restart_mode)
        saved = app_flight_log_flight_restart(&ctx->flog, end_ms);
    else
        saved = app_flight_log_flight_end(&ctx->flog, end_ms, reason);
    session_materialized = saved && ctx->flog.session_dir[0] != '\0';
    snprintf(sdir, sizeof(sdir), "%s", session_materialized ? ctx->flog.session_dir : "");
    if (saved) {
        ctx->flog_flights_saved++;
#ifdef MT_FC_BACKEND_BETAFLIGHT
        if (ctx->flog.cfg.blackbox_enabled && sdir[0])
            (void)app_blackbox_dump_active(ctx, sdir);
#endif
    } else {
        ctx->flog_flights_discarded++;
    }
#ifdef MT_FC_BACKEND_BETAFLIGHT
    /* T-181: память BB у FC всегда доступна Configurator'у; после полёта
     * очищаем дамп (короткий/выключенный полёт не оставляет запись, длинный
     * уже выгружен в папку полёта). */
    app_blackbox_erase_fc(ctx);
#endif
    printf("mt_app: FLIGHT_LOG_END reason=%s saved=%d duration_ms=%llu\n",
           reason ? reason : "disarm", saved,
           (unsigned long long)ctx->flog.flight_duration_ms);
    /* T-209: диагностика токового предела powertrain (приватный hook, без ABI). */
    if (ctx->sim.world) {
        cp_powertrain_diag pd;
        if (cp_world_get_powertrain_diag(ctx->sim.world, &pd) == 0) {
            printf("mt_app: POWERTRAIN_LIMIT ibat_req_max=%.2f bat_limit=%.2f "
                   "bat_limit_ticks=%u bat_limit_time=%.2f burst_used=%.2f "
                   "esc_limit=%.2f esc_limit_ticks=%u esc_limit_time=%.2f "
                   "esc_current_max=%.2f\n",
                   (double)pd.ibat_req_max_a, (double)pd.bat_limit_a,
                   pd.bat_limit_ticks, (double)pd.bat_limit_time_s,
                   (double)pd.bat_burst_used_s, (double)pd.esc_limit_a,
                   pd.esc_limit_ticks, (double)pd.esc_limit_time_s,
                   (double)pd.esc_current_max_a);
        }
    }
    return saved;
}

/* T-182: сэмплирование текущего полёта (вызывается после fc_step). */
static void app_flight_log_sample_tick(app_ctx *ctx) {
    uint64_t dt;
    uint64_t t_ms;
    int rate;
    uint64_t div;
    app_flight_log_row row;
    if (!ctx || !ctx->flog.flight_open || !ctx->flog.cfg.csv_enabled)
        return;
    if (!ctx->sim.fc || ctx->sim.tick_count <= ctx->flog_arm_tick)
        return;
    dt = ctx->sim.tick_count - ctx->flog_arm_tick;
    rate = ctx->flog.cfg.rate_hz > 0 ? ctx->flog.cfg.rate_hz : APP_FLIGHT_LOG_DEFAULT_RATE_HZ;
    div = (uint64_t)APP_FLIGHT_LOG_TICK_HZ / (uint64_t)rate;
    if (div == 0u || (dt % div) != 0u)
        return;
    t_ms = dt * 1000ull / (uint64_t)APP_FLIGHT_LOG_TICK_HZ;
    app_flight_log_fill_row(ctx, t_ms, &row);
    (void)app_flight_log_flight_sample(&ctx->flog, &row);
}

/* T-182: границы ARM/DISARM по FC_STATUS_ARMED после fc_step. */
static void app_flight_log_on_tick(app_ctx *ctx) {
    int armed_now;
    if (!ctx || !ctx->sim.fc)
        return;
    armed_now = (ctx->sim.fcout.status_flags & FC_STATUS_ARMED) ? 1 : 0;
    if (armed_now && !ctx->flog_arm_prev) {
        if (ctx->flog.flight_open && ctx->force_disarm_active) {
            /* T-212: системный re-arm (AUX low->high) внутри того же полёта
             * (новые BF-логи после force-disarm): не начинаем новый полёт и не
             * сбрасываем crash/respawn-счётчики. */
            app_flight_log_event(&ctx->flog, "rearm", NULL);
            printf("mt_app: FC_REARM crashes=%u respawns=%u\n",
                   (unsigned)ctx->crash_count, (unsigned)ctx->respawn_count);
            ctx->force_disarm_active = 0u;
        } else {
            /* T-192: счётчики крэшей/респавнов относятся к текущему полёту
             * (ARM -> DISARM), а не ко всей сессии приложения. */
            ctx->crash_count = 0u;
            ctx->respawn_count = 0u;
            ctx->force_disarm_active = 0u;
            app_flight_log_begin_flight(ctx);
        }
    } else if (!armed_now && ctx->flog_arm_prev) {
        const char *reason = "disarm";
        if (ctx->force_disarm_active && ctx->flog.flight_open) {
            /* T-212: системный force disarm (crash/respawn/restart) не
             * завершает сессию полёта; событие respawn остаётся в логе,
             * строки CSV продолжаются (armed=0) без разрыва t_ms. */
        } else {
            app_flight_log_sample_tick(ctx);
            (void)app_flight_log_end_active(ctx, reason, 0);
        }
    }
    if (armed_now || (ctx->flog.flight_open && ctx->force_disarm_active))
        app_flight_log_sample_tick(ctx);
    ctx->flog_arm_prev = armed_now;
}

static void app_reset_flight(app_ctx *ctx) {
    if (ctx->flog.flight_open) {
        app_flight_log_event(&ctx->flog, "restart", "reason=reset");
        (void)app_flight_log_end_active(ctx, "restart", 1);
    }
    ctx->flog_arm_prev = 0;
    ctx->flog_was_menu = 0;
    cp_reset(ctx->sim.world, &ctx->desc, ctx->desc.master_seed);
    (void)app_esc_apply_world(ctx, ctx->sim.world, ctx->preset_path_storage);
    fc_reset(ctx->sim.fc, &ctx->fcfg);
    /* T-212: restart — после fc_reset принудительно не armed и arm_lock до
     * явного AUX low->high (иначе удержанный ARM-тумблер ARM-ит сразу). */
    (void)fc_force_disarm(ctx->sim.fc);
    cp_get_state(ctx->sim.world, &ctx->sim.st);
    memset(&ctx->sim.fcout, 0, sizeof(ctx->sim.fcout));
    ctx->sim.have_out = 0;
    ctx->sim.fc_tick = 0u;
    ctx->sim.tick_count = 0u;
    ctx->sim.nan_count = 0u;
    ctx->respawn_count = 0u;
    ctx->crash_count = 0u;
    ctx->was_crashed = 0u;
    ctx->force_disarm_active = 0u;
    ctx->rearm_low_until = 0u;
    mt_vl_state_init(&ctx->scene.vl_state);
    mt_cam_vib_init(&ctx->scene.vib);
    ctx->font_loaded = 0;
    ctx->last_font_rev = 0xFFFFFFFFu;
    /* T-258: рестарт — сброс синтезатора + RESPAWN/STARTUP писки. */
    app_audio_output_restart(&ctx->audio_out);
    app_bf_request_info(ctx);
}

/* T-102: обслуживание TCP-моста Configurator (каждый кадр) и reboot FC по
 * CLI save / MSP reboot, как в fc_e2e_bridge. */
static void app_bf_bridge_poll(app_ctx *ctx) {
    app_bf_bridge_info bi;
    int ev;
    if (!ctx || !ctx->bf_bridge || !app_bf_bridge_is_running(ctx->bf_bridge))
        return;
    ev = app_bf_bridge_service(ctx->bf_bridge, ctx->sim.fc);
    if (ev & APP_BF_BRIDGE_EV_CONNECTED)
        printf("mt_app: BF_BRIDGE_CLIENT connected=1 port=%u\n", (unsigned)ctx->bf_bridge_port);
    if (ev & APP_BF_BRIDGE_EV_DISCONNECTED)
        printf("mt_app: BF_BRIDGE_CLIENT connected=0\n");
    if (ev & APP_BF_BRIDGE_EV_ERROR) {
        app_bf_bridge_get_info(ctx->bf_bridge, &bi);
        printf("mt_app: BF_BRIDGE_ERROR reason=%s detail=%s\n",
               app_bf_bridge_error_name((app_bf_bridge_err)bi.error), bi.detail);
        app_bf_bridge_sync_ui(ctx, (uint8_t)UI_BF_NOTICE_ERR_START);
        return;
    }
    if (ctx->sim.fc && (ctx->sim.fcout.status_flags & FC_STATUS_REBOOT_REQUIRED) != 0u) {
        printf("mt_app: BF_BRIDGE_REBOOT requested=1\n");
        app_bf_bridge_on_fc_reset(ctx->bf_bridge, ctx->sim.fc);
        app_reset_flight(ctx);
        app_bf_bridge_sync_ui(ctx, (uint8_t)UI_BF_NOTICE_NONE);
    }
}

/* T-005: обслуживание TCP-моста 4-way ESC каждый кадр (вне 8-кГц тика).
 * Трафик/состояние моста не входят в ui_state_hash/fc_state_hash/cp_state_hash. */
static void app_esc_bridge_poll(app_ctx *ctx) {
    app_esc_bridge_info bi;
    int ev;
    if (!ctx || !ctx->esc_bridge || !app_esc_bridge_is_running(ctx->esc_bridge))
        return;
    ev = app_esc_bridge_service(ctx->esc_bridge);
    if (ev & APP_ESC_BRIDGE_EV_CONNECTED)
        printf("mt_app: ESC_BRIDGE_CLIENT connected=1 port=%u\n", (unsigned)ctx->esc_bridge_port);
    if (ev & APP_ESC_BRIDGE_EV_DISCONNECTED)
        printf("mt_app: ESC_BRIDGE_CLIENT connected=0\n");
    if (ev & APP_ESC_BRIDGE_EV_ERROR) {
        app_esc_bridge_get_info(ctx->esc_bridge, &bi);
        printf("mt_app: ESC_BRIDGE_ERROR reason=%s detail=%s\n",
               app_esc_bridge_error_name((app_esc_bridge_err)bi.error), bi.detail);
        app_esc_sync_ui(ctx, (uint8_t)UI_ESC_NOTICE_ERR_START);
    }
}

/* T-147: фоновая обработка моста и FC, когда тик симуляции не идёт
 * (окно неактивно/свёрнуто/пауза): транспорт + MSP/CLI без fc_step(). */
static void app_bg_service(app_ctx *ctx, int rounds) {
#ifdef MT_FC_BACKEND_BETAFLIGHT
    int i;
    if (!ctx || !ctx->bf_bridge || !app_bf_bridge_is_running(ctx->bf_bridge))
        return;
    for (i = 0; i < rounds; i++) {
        app_bf_bridge_poll(ctx);
        if (!app_bf_bridge_is_running(ctx->bf_bridge))
            break;
        if (ctx->sim.fc) {
            if (fc_msp_service(ctx->sim.fc))
                ctx->sim.fcout.status_flags |= FC_STATUS_REBOOT_REQUIRED;
        }
        app_bf_bridge_poll(ctx);
    }
#else
    (void)ctx;
    (void)rounds;
#endif
}

static int app_try_restart(app_ctx *ctx) {
    ui_screen scr = ctx->uist.screen;
    if (ctx->load_progress.active)
        return 0;
    if (scr != UI_SCREEN_FLIGHT && scr != UI_SCREEN_PAUSE && scr != UI_SCREEN_OSD_MENU)
        return 0;
    if (!ctx->sim.world || !ctx->sim.fc)
        return 0;
    /* R в открытой модалке подтверждения рестарта — подтвердить. */
    if (ctx->uist.modal == (uint8_t)UI_MODAL_CONFIRM_RESTART) {
        (void)ui_close_modal(ctx->ui, &ctx->uist, 1u, (mt_tick_t)ctx->app_tick);
        return 1;
    }
    if (ctx->uist.modal != (uint8_t)UI_MODAL_NONE &&
        ctx->uist.modal != (uint8_t)UI_MODAL_ERROR_BANNER)
        return 1;
    if (scr != UI_SCREEN_FLIGHT)
        (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_FLIGHT, (mt_tick_t)ctx->app_tick);
    app_reset_flight(ctx);
    ctx->flight_active = 1;
    if (ctx->ui)
        ui_loading_set(ctx->ui, 0u, 100u, (uint8_t)UI_LOAD_STAGE_READY);
    printf("mt_app: RESTART quick=1\n");
    return 1;
}

static void app_fail_flight_start(app_ctx *ctx) {
    ctx->flight_active = 0;
    app_load_cleanup(ctx);
    app_load_progress_reset(&ctx->load_progress);
    if (ctx->ui) {
        ui_loading_set(ctx->ui, 0u, 0u, (uint8_t)UI_LOAD_STAGE_READY);
        (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_LEVELS, (mt_tick_t)ctx->app_tick);
        (void)ui_open_modal(ctx->ui, &ctx->uist, UI_MODAL_ERROR_BANNER, (mt_tick_t)ctx->app_tick);
    }
}

static void app_cal_auto_open(app_ctx *ctx, uint32_t req) {
    ui_screen base = (req & UI_REQ_RESUME_FLIGHT) ? UI_SCREEN_PAUSE : UI_SCREEN_LEVELS;
    uint8_t action;
    if (req & UI_REQ_RESUME_FLIGHT)
        action = 2u;
    else if (req & UI_REQ_START_FLIGHT)
        action = 1u;
    else
        action = 3u;
    ctx->cal_auto_active = 1;
    ctx->cal_auto_action = action;
    ctx->cal_auto_req = req & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT | UI_REQ_RESUME_FLIGHT);
    ctx->cal_auto_level_id = ctx->uist.level_id;
    ctx->cal_auto_preset_id = ctx->uist.drone_preset_id;
    if (ctx->ui)
        ui_cal_notice_set(ctx->ui, (uint8_t)UI_CAL_NOTICE_NONE);
    printf("mt_app: CALIBRATION_AUTO_OPEN reason=calibration_required from=%s key=%s\n",
           base == UI_SCREEN_PAUSE ? "pause" : "levels",
           ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-");
    if (ctx->ui && ctx->uist.screen != UI_SCREEN_CALIBRATION) {
        if (ctx->uist.screen != base)
            (void)ui_go(ctx->ui, &ctx->uist, base, (mt_tick_t)ctx->app_tick);
        (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_CALIBRATION, (mt_tick_t)ctx->app_tick);
    }
}

static void app_cal_auto_resume(app_ctx *ctx, int gl_ready) {
    uint8_t action;
    uint32_t req;
    uint32_t lid;
    uint32_t pid;
    if (!ctx || !ctx->cal_auto_active || ctx->hid_cal_blocked)
        return;
    action = ctx->cal_auto_action;
    req = ctx->cal_auto_req;
    lid = ctx->cal_auto_level_id;
    pid = ctx->cal_auto_preset_id;
    ctx->cal_auto_active = 0;
    ctx->cal_auto_action = 0;
    ctx->uist.level_id = lid;
    ctx->uist.drone_preset_id = pid;
    if (ctx->ui)
        ui_cal_notice_set(ctx->ui, (uint8_t)UI_CAL_NOTICE_NONE);
    printf("mt_app: CALIBRATION_AUTO_RESUME action=%s key=%s\n",
           action == 2u ? "resume" : (action == 1u ? "start" : "load"),
           ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-");
    if (action == 2u) {
        if (ctx->ui)
            (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_FLIGHT, (mt_tick_t)ctx->app_tick);
        ctx->flight_active = 1;
        printf("mt_app: RESUME\n");
    } else if (action == 1u) {
        if (ctx->ui)
            (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_FLIGHT, (mt_tick_t)ctx->app_tick);
        if (!ctx->load_progress.active) {
            if (!app_loading_start(ctx, req | UI_REQ_START_FLIGHT))
                app_fail_flight_start(ctx);
        }
    } else if (action == 3u) {
        char buf[1024];
        if (resolve_level_by_id(ctx, lid, buf, sizeof(buf))) {
            int lrc = scene_load_level_mem(ctx, buf, gl_ready);
            if (lrc != 0) {
                app_fail_flight_start(ctx);
            } else {
                printf("mt_app: LEVEL path=%s id=%u\n", ctx->level_path_storage, (unsigned)lid);
            }
        } else {
            err_msg("MT-E-CONFIG", "unknown level_id %u", (unsigned)lid);
            app_fail_flight_start(ctx);
        }
    }
}

static void app_process_requests(app_ctx *ctx, int gl_ready) {
    uint32_t req;
    int load_ok = 1;
    if (!ctx->ui)
        return;
    req = ctx->uist.pending_request;
    if (req == 0u)
        return;
    ctx->uist.pending_request = 0u;
    ctx->ui_requests++;
    printf("mt_app: REQUEST bits=0x%08x screen=%s\n", (unsigned)req,
           ui_screen_id(ctx->uist.screen));

    /* T-150: при заблокированном пульте выбор уровня/старт/возобновление не
     * игнорируются и не запускают полёт — автоматически открывается мастер
     * калибровки с сохранением контекста (level_id/пресет/экран возврата). */
    if (ctx->hid_cal_blocked &&
        (req & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT | UI_REQ_RESUME_FLIGHT)) != 0u) {
        uint32_t action_bits = req & (UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT | UI_REQ_RESUME_FLIGHT);
        ctx->hid_cal_flight_blocked++;
        printf("mt_app: FLIGHT_BLOCKED reason=calibration_required key=%s\n",
               ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-");
        app_cal_auto_open(ctx, req);
        req &= ~action_bits;
    }

    if ((req & UI_REQ_LOAD_LEVEL) && !(req & UI_REQ_START_FLIGHT)) {
        /* T-086 (HR-001-01): LOAD_LEVEL только загружает/выбирает уровень;
         * полёт не стартует — старт только по явному UI_REQ_START_FLIGHT. */
        char buf[1024];
        if (resolve_level_by_id(ctx, ctx->uist.level_id, buf, sizeof(buf))) {
            int lrc = scene_load_level_mem(ctx, buf, gl_ready);
            if (lrc != 0) {
                load_ok = 0;
                app_fail_flight_start(ctx);
            } else {
                printf("mt_app: LEVEL path=%s id=%u\n", ctx->level_path_storage,
                       (unsigned)ctx->uist.level_id);
            }
        } else {
            load_ok = 0;
            err_msg("MT-E-CONFIG", "unknown level_id %u", (unsigned)ctx->uist.level_id);
            app_fail_flight_start(ctx);
        }
    }
    if ((req & UI_REQ_APPLY_PRESET) && !(req & UI_REQ_START_FLIGHT) && load_ok) {
        char buf[1024];
        char err[256];
        if (resolve_preset_by_id(ctx, ctx->uist.drone_preset_id, buf, sizeof(buf)) &&
            scene_rebind(ctx, buf, err, sizeof(err)) == 0) {
            printf("mt_app: PRESET_APPLIED path=%s id=%u\n", ctx->preset_path_storage,
                   (unsigned)ctx->uist.drone_preset_id);
        } else {
            err_msg("MT-E-CONFIG", "apply preset failed");
        }
    }
    if ((req & UI_REQ_START_FLIGHT) && load_ok) {
        if (!ctx->hid_cal_blocked && !ctx->load_progress.active) {
            if (!app_loading_start(ctx, req))
                app_fail_flight_start(ctx);
        }
    }
    if (req & UI_REQ_RESUME_FLIGHT) {
        if (!ctx->hid_cal_blocked) {
            ctx->flight_active = 1;
            printf("mt_app: RESUME\n");
        }
    }
    if (req & (UI_REQ_RESTART_FLIGHT | UI_REQ_QUICK_RESTART)) {
        if (ctx->sim.world && ctx->sim.fc) {
            app_reset_flight(ctx);
            ctx->flight_active = 1;
            if (ctx->ui)
                ui_loading_set(ctx->ui, 0u, 100u, (uint8_t)UI_LOAD_STAGE_READY);
            printf("mt_app: RESTART quick=%d\n", (req & UI_REQ_QUICK_RESTART) ? 1 : 0);
        }
    }
    if (req & UI_REQ_TOGGLE_PAUSE) {
        printf("mt_app: PAUSE_TOGGLE screen=%s\n", ui_screen_id(ctx->uist.screen));
    }
    if (req & UI_REQ_EXIT_FLIGHT) {
        if (ctx->flog.flight_open)
            (void)app_flight_log_end_active(ctx, "exit_flight", 0);
        ctx->flight_active = 0;
        printf("mt_app: EXIT_FLIGHT\n");
    }
    if (req & UI_REQ_QUIT_APP) {
        ctx->ui_quits++;
        ctx->quit_requested = 1;
        printf("mt_app: QUIT_APP\n");
    }
    if (req & UI_REQ_SAVE_SETTINGS) {
        int ok = 0;
        app_sync_gfx_from_ui(ctx);
        app_sync_flight_log_from_ui(ctx);
        if (ctx->ui) {
            uint8_t fl = 1u, fls = 1u;
            ui_a11y_get(ctx->ui, &fl, &fls);
            ctx->settings.a11y_flicker_reduce = fl;
            ctx->settings.a11y_flashes = fls;
        }
        if (!ctx->settings.disabled) {
            char serr[256];
            ok = (app_settings_save(&ctx->settings, &ctx->uist, serr, sizeof(serr)) == 0) ? 1 : 0;
            if (!ok)
                err_msg("MT-E-IO-WRITE", "settings save failed: %s", serr);
        }
        printf("mt_app: SETTINGS_SAVED path=%s ok=%d skipped=%d graphics_path=%s\n",
               ctx->settings.path, ok, ctx->settings.disabled ? 1 : 0,
               ctx->settings.graphics_path[0] ? ctx->settings.graphics_path : "-");
        if (ok && !ctx->settings.disabled)
            printf("mt_app: GFX_SAVED path=%s ok=1 preset=%s\n", ctx->settings.graphics_path,
                   ui_gfx_preset_name(ctx->settings.gfx.preset));
    }
    if (req & UI_REQ_SAVE_RECORDS) {
        printf("mt_app: RECORDS_SAVED ok=0 skipped=1\n");
    }
    if (req & UI_REQ_CALIBRATION_BEGIN) {
        printf("mt_app: CALIBRATION_BEGIN\n");
    }
    if (req & UI_REQ_CALIBRATION_CANCEL) {
        printf("mt_app: CALIBRATION_CANCEL\n");
    }
    if (req & (UI_REQ_CALIBRATION_SAVE | UI_REQ_SAVE_HID_PROFILE)) {
        int ok = 0;
        int cal_ok = 0;
        if (!ctx->settings.disabled) {
            char herr[256];
            ok = (app_settings_save_hid_profile(&ctx->settings, herr, sizeof(herr)) == 0) ? 1 : 0;
            if (!ok)
                err_msg("MT-E-IO-WRITE", "HID profile save failed: %s", herr);
            cal_ok =
                (app_settings_save_calibration(&ctx->settings, herr, sizeof(herr)) == 0) ? 1 : 0;
            if (!cal_ok)
                err_msg("MT-E-IO-WRITE", "calibration save failed: %s", herr);
        }
        if ((cal_ok || ctx->settings.disabled) && hid_get_profile()) {
            ctx->settings.calibration_found =
                app_settings_calibration_profile_complete(hid_get_profile()) ? 1 : 0;
            ctx->settings.calibration_loaded = ctx->settings.calibration_found;
        }
        printf("mt_app: HID_PROFILE_SAVED path=%s ok=%d skipped=%d\n", ctx->settings.hid_out, ok,
               ctx->settings.disabled ? 1 : 0);
        printf("mt_app: CALIBRATION_SAVED path=%s ok=%d skipped=%d\n",
               ctx->settings.disabled ? "-" : ctx->settings.calibration_path, cal_ok,
               ctx->settings.disabled ? 1 : 0);
        /* T-144: после успешной калибровки/сохранения разрешаем управление без
         * перезапуска (и наоборот, сброс калибровки снова блокирует пульт). */
        app_hid_calibration_apply_state(ctx, 1);
        if (ctx->cal_auto_active) {
            if (!ctx->hid_cal_blocked)
                app_cal_auto_resume(ctx, gl_ready);
            else
                app_cal_auto_abort(ctx, (uint8_t)UI_CAL_NOTICE_FAILED, "still_blocked");
        }
    }
    if (req & (UI_REQ_SAVE_PRESET | UI_REQ_DELETE_PRESET | UI_REQ_OPEN_REPLAY | UI_REQ_SAVE_RESULT |
               UI_REQ_SFX_UI)) {
        printf("mt_app: REQ_NOOP bits=0x%08x\n",
               (unsigned)(req & (UI_REQ_SAVE_PRESET | UI_REQ_DELETE_PRESET | UI_REQ_OPEN_REPLAY |
                                 UI_REQ_SAVE_RESULT | UI_REQ_SFX_UI)));
    }
}

static void app_apply_scenario_keys(app_ctx *ctx, int frame_no) {
    const scen_key *keys = NULL;
    size_t n = 0u;
    size_t i;
    switch (ctx->opt.scenario) {
    case SCEN_STAGE4:
        keys = g_keys_stage4;
        n = sizeof(g_keys_stage4) / sizeof(g_keys_stage4[0]);
        break;
    case SCEN_STAGE4_BANDO:
        keys = g_keys_bando;
        n = sizeof(g_keys_bando) / sizeof(g_keys_bando[0]);
        break;
    case SCEN_SETTINGS:
        keys = g_keys_settings;
        n = sizeof(g_keys_settings) / sizeof(g_keys_settings[0]);
        break;
    case SCEN_SETTINGS_GFX:
        keys = g_keys_settings_gfx;
        n = sizeof(g_keys_settings_gfx) / sizeof(g_keys_settings_gfx[0]);
        break;
    case SCEN_CALIB:
        keys = g_keys_calib;
        n = sizeof(g_keys_calib) / sizeof(g_keys_calib[0]);
        break;
    case SCEN_INPUT:
        keys = g_keys_input;
        n = sizeof(g_keys_input) / sizeof(g_keys_input[0]);
        break;
    case SCEN_QUIT:
        keys = g_keys_quit;
        n = sizeof(g_keys_quit) / sizeof(g_keys_quit[0]);
        break;
    case SCEN_SELECT:
        keys = g_keys_select;
        n = sizeof(g_keys_select) / sizeof(g_keys_select[0]);
        break;
    case SCEN_SNR:
        keys = g_keys_snr;
        n = sizeof(g_keys_snr) / sizeof(g_keys_snr[0]);
        break;
    case SCEN_RESTART:
        keys = g_keys_restart;
        n = sizeof(g_keys_restart) / sizeof(g_keys_restart[0]);
        break;
    case SCEN_DBLCLICK:
        keys = g_keys_dblclick;
        n = sizeof(g_keys_dblclick) / sizeof(g_keys_dblclick[0]);
        break;
    case SCEN_CALRESET:
        keys = g_keys_calreset;
        n = sizeof(g_keys_calreset) / sizeof(g_keys_calreset[0]);
        break;
    case SCEN_CALBLOCK:
        keys = g_keys_calblock;
        n = sizeof(g_keys_calblock) / sizeof(g_keys_calblock[0]);
        break;
    case SCEN_CALBLOCK_RESUME:
        keys = g_keys_calblock_resume;
        n = sizeof(g_keys_calblock_resume) / sizeof(g_keys_calblock_resume[0]);
        break;
    case SCEN_BINDINGS:
        keys = g_keys_bindings;
        n = sizeof(g_keys_bindings) / sizeof(g_keys_bindings[0]);
        break;
    case SCEN_HOTPLUG:
        keys = g_keys_hotplug;
        n = sizeof(g_keys_hotplug) / sizeof(g_keys_hotplug[0]);
        break;
    case SCEN_HOTPLUG_CAL:
        keys = g_keys_hotplugcal;
        n = sizeof(g_keys_hotplugcal) / sizeof(g_keys_hotplugcal[0]);
        break;
    case SCEN_BF_BRIDGE:
        keys = g_keys_bf_bridge;
        n = sizeof(g_keys_bf_bridge) / sizeof(g_keys_bf_bridge[0]);
        break;
    case SCEN_BF_BRIDGE_BG:
        keys = g_keys_bf_bridge_bg;
        n = sizeof(g_keys_bf_bridge_bg) / sizeof(g_keys_bf_bridge_bg[0]);
        break;
    case SCEN_BF_BRIDGE_TABS:
        keys = g_keys_bf_bridge_tabs;
        n = sizeof(g_keys_bf_bridge_tabs) / sizeof(g_keys_bf_bridge_tabs[0]);
        break;
    case SCEN_BF_BRIDGE_SAVE:
        keys = g_keys_bf_bridge_start;
        n = sizeof(g_keys_bf_bridge_start) / sizeof(g_keys_bf_bridge_start[0]);
        break;
    case SCEN_GFX_PRESETS:
        keys = g_keys_gfx_presets;
        n = sizeof(g_keys_gfx_presets) / sizeof(g_keys_gfx_presets[0]);
        break;
    case SCEN_LOADING:
        keys = g_keys_loading;
        n = sizeof(g_keys_loading) / sizeof(g_keys_loading[0]);
        break;
    case SCEN_CAMERA:
        keys = g_keys_camera;
        n = sizeof(g_keys_camera) / sizeof(g_keys_camera[0]);
        break;
    case SCEN_RX_ALWAYS:
        keys = g_keys_input;
        n = sizeof(g_keys_input) / sizeof(g_keys_input[0]);
        break;
    case SCEN_FLIGHT_LOG:
        keys = g_keys_flight_log;
        n = sizeof(g_keys_flight_log) / sizeof(g_keys_flight_log[0]);
        break;
    case SCEN_FLIGHT_LOG_CYCLE:
    case SCEN_FLIGHT_LOG_CYCLE_CRASH:
    case SCEN_FLIGHT_LOG_EARLY_CRASH:
    case SCEN_FLIGHT_LOG_SHORT:
        keys = g_keys_flight_log_cycle;
        n = sizeof(g_keys_flight_log_cycle) / sizeof(g_keys_flight_log_cycle[0]);
        break;
    case SCEN_FLIGHT_LOG_HOT:
        keys = g_keys_flight_log_hot;
        n = sizeof(g_keys_flight_log_hot) / sizeof(g_keys_flight_log_hot[0]);
        break;
    case SCEN_FLIGHT_LOG_HOT_ON:
        keys = g_keys_flight_log_hot_on;
        n = sizeof(g_keys_flight_log_hot_on) / sizeof(g_keys_flight_log_hot_on[0]);
        break;
    case SCEN_FLIGHT_LOG_FULL:
        keys = g_keys_flight_log_cycle;
        n = sizeof(g_keys_flight_log_cycle) / sizeof(g_keys_flight_log_cycle[0]);
        break;
    case SCEN_OPTICS_OFF_LOAD:
        keys = g_keys_optics_off_load;
        n = sizeof(g_keys_optics_off_load) / sizeof(g_keys_optics_off_load[0]);
        break;
    case SCEN_OPTICS_OFF_RESUME:
        keys = g_keys_optics_off_resume;
        n = sizeof(g_keys_optics_off_resume) / sizeof(g_keys_optics_off_resume[0]);
        break;
    case SCEN_OFF_RELOAD:
        keys = g_keys_off_reload;
        n = sizeof(g_keys_off_reload) / sizeof(g_keys_off_reload[0]);
        break;
    case SCEN_BANDO5_OFF:
        keys = g_keys_bando5_off;
        n = sizeof(g_keys_bando5_off) / sizeof(g_keys_bando5_off[0]);
        break;
    case SCEN_POST_SCREEN:
        keys = g_keys_post_screen;
        n = sizeof(g_keys_post_screen) / sizeof(g_keys_post_screen[0]);
        break;
    case SCEN_DRONE_CONTROL:
        keys = g_keys_drone_control;
        n = sizeof(g_keys_drone_control) / sizeof(g_keys_drone_control[0]);
        break;
    case SCEN_AUDIO_SETTINGS:
        keys = g_keys_audio_settings;
        n = sizeof(g_keys_audio_settings) / sizeof(g_keys_audio_settings[0]);
        break;
    case SCEN_ESC_CONFIG:
        keys = g_keys_esc_config;
        n = sizeof(g_keys_esc_config) / sizeof(g_keys_esc_config[0]);
        break;
    case SCEN_ESC_RESET:
        keys = g_keys_esc_reset;
        n = sizeof(g_keys_esc_reset) / sizeof(g_keys_esc_reset[0]);
        break;
    case SCEN_ESC_BRIDGE:
        keys = g_keys_esc_bridge;
        n = sizeof(g_keys_esc_bridge) / sizeof(g_keys_esc_bridge[0]);
        break;
    case SCEN_HUD_F3:
        keys = g_keys_hud_f3;
        n = sizeof(g_keys_hud_f3) / sizeof(g_keys_hud_f3[0]);
        break;
    case SCEN_VTX_SNR:
        keys = g_keys_vtx_snr;
        n = sizeof(g_keys_vtx_snr) / sizeof(g_keys_vtx_snr[0]);
        break;
    case SCEN_VTX_SNR_RESET:
        keys = g_keys_vtx_snr_reset;
        n = sizeof(g_keys_vtx_snr_reset) / sizeof(g_keys_vtx_snr_reset[0]);
        break;
    case SCEN_T206_PRESETS:
        keys = g_keys_t206_presets;
        n = sizeof(g_keys_t206_presets) / sizeof(g_keys_t206_presets[0]);
        break;
    case SCEN_T206_LEVELS:
        keys = g_keys_t206_levels;
        n = sizeof(g_keys_t206_levels) / sizeof(g_keys_t206_levels[0]);
        break;
    case SCEN_RX_BRIDGE:
        keys = g_keys_bf_bridge_start;
        n = sizeof(g_keys_bf_bridge_start) / sizeof(g_keys_bf_bridge_start[0]);
        break;
    default:
        break;
    }
    for (i = 0u; i < n; i++) {
        if ((int)keys[i].frame == frame_no)
            app_push_key(ctx, keys[i].code, keys[i].pressed, 0);
    }
}

/* T-097 (PP2): сценарий указателя для e2e двойного клика (координаты виртуального холста). */
static void app_apply_scenario_pointer(app_ctx *ctx, int frame_no) {
    size_t i;
    if (ctx->opt.scenario != SCEN_DBLCLICK)
        return;
    for (i = 0u; i < sizeof(g_ptr_dblclick) / sizeof(g_ptr_dblclick[0]); i++) {
        if ((int)g_ptr_dblclick[i].frame == frame_no) {
            ctx->ptr_connected = g_ptr_dblclick[i].connected;
            ctx->ptr_x = g_ptr_dblclick[i].x;
            ctx->ptr_y = g_ptr_dblclick[i].y;
            ctx->ptr_buttons = g_ptr_dblclick[i].buttons;
        }
    }
}

static int app_build_ui_frame(app_ctx *ctx, int width, int height, int gl_ready, int *ui_present) {
    ui_frame_in fin;
    ui_result r;
    *ui_present = 0;
    if (!ctx->ui || !ctx->ui_ready)
        return 1;
    memset(&fin, 0, sizeof(fin));
    fin.struct_size = (uint32_t)sizeof(fin);
    fin.tick = (mt_tick_t)ctx->app_tick;
    fin.drone = &ctx->sim.st;
    fin.osd = ctx->sim.fc ? fc_osd_get(ctx->sim.fc) : NULL;
    fin.cells_series = ctx->desc.powertrain.battery.cells_series;
    fin.units_aviation = ctx->settings.s.units;
    fin.flags = ctx->applied_gfx.osd ? (uint8_t)UI_FRAME_OSD_VISIBLE : 0u;
    if (ctx->uist.flags & UI_STATE_FLAG_SHOW_HINTS)
        fin.flags |= (uint8_t)UI_FRAME_DRAW_HINTS;
    fin.perf_fps = ctx->ui_fps_est ? ctx->ui_fps_est : 60u;
    fin.width = (int32_t)width;
    fin.height = (int32_t)height;
    r = ui_build(ctx->ui, &ctx->uist, &fin);
    if (r != UI_OK) {
        err_msg("MT-E-UI", "ui_build failed: %d", (int)r);
        return 0;
    }
    ui_build_stats_get(ctx->ui, &ctx->ui_stats);
    if (ctx->ui_stats.dropped > 0u) {
        ctx->ui_overflows += ctx->ui_stats.dropped;
        err_msg("MT-E-UI", "ui_build dropped %u commands", (unsigned)ctx->ui_stats.dropped);
    }
    if (gl_ready && ctx->ui_stats.cmds > 0u) {
        rr_draw_list *dl = rr_draw_list_begin(RR_PASS_UI);
        if (!dl) {
            err_msg("MT-E-RENDER", "rr_draw_list_begin(RR_PASS_UI) failed: %s", rr_last_error());
            return 0;
        }
        r = ui_emit(ctx->ui, dl);
        rr_draw_list_end(dl);
        if (r != UI_OK) {
            err_msg("MT-E-UI", "ui_emit failed: %d", (int)r);
            return 0;
        }
    }
    *ui_present = (ctx->ui_stats.cmds > 0u) ? 1 : 0;
    ctx->ui_frames++;
    return 1;
}

static int app_process_frame(app_ctx *ctx, int frame_no, int width, int height, int gl_ready,
                             int capture, uint64_t steps, float dt_s, rr_frame_desc *fd) {
    uint64_t k;
    int ui_present = 0;
    int sim_running;
    int hid_enabled;
    int in_menu;
    ui_input_frame in;
    mt_input_sample hs;
    ui_pointer pin;
    uint64_t p0 = g_cpu_prof.enabled ? mt_app_now_ns() : 0u;
    uint64_t pq = p0;
    uint64_t pt;

    ctx->gl_ready_now = gl_ready;
    if (!app_loading_tick(ctx, gl_ready))
        return 0;
    if (ctx->opt.scenario != SCEN_NONE)
        app_apply_scenario_keys(ctx, frame_no);
    app_apply_scenario_pointer(ctx, frame_no);
    app_apply_scenario_hotplug(ctx, frame_no);
    app_hid_hotplug_poll(ctx);
    app_poll_ui_events(ctx);
    app_process_requests(ctx, gl_ready);
    app_poll_ui_events(ctx);
    if (ctx->quit_requested)
        return 1;
    /* T-169: live resolution/window_mode мог изменить drawable в этом кадре. */
    if (ctx->win_width > 0 && ctx->win_height > 0) {
        width = ctx->win_width;
        height = ctx->win_height;
    }

    app_inject_frame_hid(ctx, frame_no);
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        g_cpu_prof.t_pre_ns += pt - pq;
        pq = pt;
    }
    /* T-148: в меню полётный тик/управление полностью отключены (включая
     * паузу, настройки, выбор уровня/пресета, OSD-меню, калибровку, привязки
     * и модалки). */
    in_menu = app_menu_active(ctx);
    if (app_flight_log_flight_is_open(&ctx->flog) && app_flight_log_segment_is_open(&ctx->flog)) {
        if (in_menu && !ctx->flog_was_menu)
            app_flight_log_event(&ctx->flog, "pause", NULL);
        else if (!in_menu && ctx->flog_was_menu)
            app_flight_log_event(&ctx->flog, "resume", NULL);
    }
    ctx->flog_was_menu = in_menu;
    sim_running = (!ctx->focus_lost && !ctx->sim_minimized && !in_menu);
    hid_enabled =
        !in_menu &&
        !(ctx->uist.screen == UI_SCREEN_CALIBRATION || ctx->uist.screen == UI_SCREEN_BINDINGS);
    for (k = 0u; k < steps; k++) {
        ctx->app_tick++;
        if (sim_running && ctx->sim.world && ctx->sim.fc) {
            sim_step_tick(ctx, hid_enabled);
            ctx->flight_ticks++;
        } else {
            /* T-162: физический RC-вход обновляется всегда, даже когда
             * полётный тик/игровое управление отключены (меню/пауза/
             * неактивное/свёрнутое окно). */
            app_input_tick(ctx);
            if (in_menu)
                ctx->menu_skip_ticks++;
        }
    }
    if (steps == 0u)
        app_input_tick(ctx);
    if (!sim_running)
        app_service_rc(ctx);
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        pq = pt;
    }
    /* T-147: активный тик FC обслуживает MSP внутри fc_step; при паузе/
     * неактивном/свёрнутом окне дрейним VCP-мост фоново. */
    if (sim_running && steps > 0u && ctx->sim.world && ctx->sim.fc) {
        app_bf_bridge_poll(ctx);
    } else {
        app_bg_service(ctx, 4);
        app_bf_service_ui_msp(ctx);
    }
    app_esc_bridge_poll(ctx); /* T-005: TCP-мост 4-way ESC вне 8-кГц тика */
    app_bf_poll_info(ctx);
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        g_cpu_prof.t_post_ticks_ns += pt - pq;
        pq = pt;
    }

    memset(&in, 0, sizeof(in));
    memset(&pin, 0, sizeof(pin));
    app_ui_hid_sample(ctx, frame_no, &hs);
    pin.tick = (mt_tick_t)ctx->app_tick;
    if (ctx->ptr_connected && ctx->ui) {
        /* T-250: raw window px; ui_pointer_process maps to virtual 1280x720. */
        pin.x_px = ctx->ptr_x;
        pin.y_px = ctx->ptr_y;
        pin.buttons = ctx->ptr_buttons;
        pin.wheel = ctx->ptr_wheel;
        pin.connected = 1u;
    }
    ctx->ptr_wheel = 0;
    in.struct_size = (uint32_t)sizeof(in);
    in.tick = (mt_tick_t)ctx->app_tick;
    in.hid = &hs;
    in.pointer = pin;
    in.cms_active = 0u;
    in.pad_connected = (ctx->hid_link_connected && !ctx->hid_keyboard_backend) ? 1u : 0u;
    in.window_focus = ctx->focus_lost ? 0u : 1u;
    if (ui_update(ctx->ui, &ctx->uist, &in) != UI_OK) {
        err_msg("MT-E-UI", "ui_update failed");
        return 0;
    }
    app_poll_ui_events(ctx);
    app_process_requests(ctx, gl_ready);
    app_poll_ui_events(ctx);
    if (ctx->quit_requested)
        return 1;
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        g_cpu_prof.t_ui_update_ns += pt - pq;
        pq = pt;
    }

    in_menu = app_menu_active(ctx);
    /* T-258: состояние звука кадра (mute/пауза/фокус/отложенные события) и
     * headless null-sink насос (768 фреймов/кадр при активном полёте). */
    app_audio_output_update_state(&ctx->audio_out, in_menu, ctx->focus_lost,
                                  ctx->sim_minimized, ctx->flight_active);
    app_audio_output_frame(&ctx->audio_out);
    app_log_render_mode(ctx, in_menu, frame_no);
    app_hid_calibration_apply_state(ctx, 1);
    if (!app_build_ui_frame(ctx, width, height, gl_ready, &ui_present))
        return 0;
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        g_cpu_prof.t_ui_build_ns += pt - pq;
        pq = pt;
    }
    ctx->last_frame_menu = in_menu ? 1 : 0;
    app_apply_crosshair(ctx, in_menu);
    if (in_menu) {
        ctx->menu_frames++;
        build_menu_frame(ctx, gl_ready, capture, ui_present, fd);
    } else {
        ctx->scene_frames++;
        if (!build_frame(ctx, width, height, dt_s, gl_ready, capture, ui_present, fd))
            return 0;
    }
    if (g_cpu_prof.enabled) {
        pt = mt_app_now_ns();
        g_cpu_prof.t_build_frame_ns += pt - pq;
        g_cpu_prof.t_frame_ns += pt - p0;
        g_cpu_prof.frames++;
    }
    return 1;
}

/* -------------------------------------------------------------- CLI/help */

static void usage(FILE *out) {
    fprintf(out,
            "usage: mt_app [--level <file.mtlvl|id>] [--preset <file|3|5|7|75>] [--data-dir <dir>]\n"
            "              [--width W] [--height H] [--frames N]\n"
            "              [--headless | --smoke]\n"
            "              [--scenario "
            "none|stage4|stage4-bando|settings|settings-gfx|gfx-presets|calib|input|quit|"
            "select|snr|restart|dblclick|calreset|calblock|calblock-resume|bindings|hotplug|hotplugcal|"
             "bf-bridge|bf-bridge-bg|bf-bridge-tabs|bf-bridge-save|loading|camera|rx-always|"
             "rx-bridge|flight-log|optics-off-load|optics-off-resume|off-reload|bando5-off|"
             "post-screen|hud-f3]\n"
            "              [--settings <file>] [--esc-settings <file>] [--calibration <file>] [--no-save] [--no-audio]\n"
            "              [--snr <dB>] [--start-flight] [--autotest]\n"
            "              [--hid-profile <file>] [--hid-profile-out <file>]\n"
            "              [--input auto|synthetic|keyboard]\n"
            "              [--screenshot <out.png> [--force]] [--vsync 0|1]\n"
            "              [--window-mode window|borderless|fullscreen]\n"
            "              [--internal-scale <25..200>]\n"
            "              [--visibility off|contrast|presharp|contrast_presharp]\n"
            "              [--visibility-strength <0..2>]\n"
            "              [--visibility-contrast-strength <0..2>]\n"
            "              [--visibility-presharp-strength <0..2>]\n"
            "              [--osd-readable] [--throttle-us N] [--demo-sticks]\n"
            "              [--profile] [--profile-cpu]\n"
            "              [--bf-bridge-port <0..65535>] [--esc-bridge-port <0..65535>]\n"
            "              [--flight-log[=<dir>] | --no-flight-log]\n"
            "              [--flight-log-rate <Hz>] [--flight-log-max-rows <N>]\n"
            "              [--blackbox | --no-blackbox] [--blackbox-out <file.bbl>] [--help|--version]\n"
            "  --headless/--smoke: без окна и GL (smoke-проверка сборки кадра)\n"
            "  --version: версия приложения и полный commit сборки (без открытия окна/GL)\n"
            "  --scenario: детерминированный сценарий Stage 4 (UI/HID/OSD);\n"
            "         проверочные сценарии держат стики в центре\n"
            "  --throttle-us: газ сценариев 1000..2000 (по умолчанию %u — висение 5\")\n"
            "  --demo-sticks: явные демо-стики roll/pitch/yaw в проверочных сценариях\n"
            "  --bf-bridge-port: TCP-порт горячего моста Betaflight Configurator\n"
            "         (по умолчанию 5761; 0 — эфемерный; только betaflight-сборка)\n"
            "  --esc-bridge-port: TCP-порт моста 4-way ESC Bluejay (127.0.0.1:5762;\n"
            "         0 — эфемерный; запуск/остановка — «Дрон/VTX» → строка 9 → «ESC (Bluejay)»)\n"
            "  --data-dir: каталог с levels/, presets/, assets/ui/ (по умолчанию рядом с mt_app)\n"
            "  --settings: settings_ui.json (по умолчанию рядом с mt_app)\n"
            "  --esc-settings: settings_esc.json (по умолчанию рядом с settings_ui.json)\n"
            "  --no-audio: полностью отключить звук и SDL3 Audio (тесты/headless);\n"
            "         по умолчанию в окне — SDL3 Audio, в headless — null-sink без устройства\n"
            "  --calibration: settings_calibration.json (по умолчанию "
            "settings_calibration.json)\n"
            "  --snr: постоянный SNR видеотракта, дБ (-10..60, по умолчанию 40);\n"
            "         в полёте менять клавишами [ / ] или - / = (шаг 1 дБ)\n"
            "  --window-mode: режим окна независимо от пресетов (по умолчанию window;\n"
            "         синонимы: windowed, full; borderless/fullscreen снижают present-налог)\n"
            "  --internal-scale: внутренний масштаб RT в %% (25..200, по умолчанию 100);\n"
            "         не зависит от размера окна и качества; 125 = SSAA 1.25x (для True)\n"
            "  --visibility: независимый pre_visibility до пост-проходов и реалистичного\n"
            "         OSD (по умолчанию off; contrast+presharp — комбинация PO), не\n"
            "         зависит от post_optics; применяется при internal-scale 25..99%%, на\n"
            "         100%%/SSAA — no-op; OSD/UI не затрагиваются)\n"
            "  --visibility-strength: сила 0..2 для выбранного режима (по умолчанию\n"
            "         contrast 1.5 / presharp 1.0; задаёт обе силы, если не переопределены)\n"
            "  --visibility-contrast-strength/--visibility-presharp-strength: раздельные\n"
            "         силы contrast/presharp 0..2 (переопределяют --visibility-strength)\n"
            "  --frames 0 (по умолчанию в окне без сценария): до закрытия окна\n"
            "  --flight-log[=<dir>]: CSV-лог полёта в <dir>/<YYYYMMDD-HHMMSS>/flight.csv\n"
            "         (по умолчанию <dir>=output/logs; по умолчанию ВЫКЛ — включается\n"
            "         настройкой UI «Писать логи полёта» или этим флагом;\n"
            "         --no-flight-log отключает всегда и имеет приоритет)\n"
            "  --flight-log-rate: частота сэмплов, Гц (1..1000, делит 1000 и 8000; 1000 => 1 мс)\n"
            "  --flight-log-max-rows: лимит строк на сегмент (по умолчанию %llu)\n"
            "  --blackbox/--no-blackbox: Blackbox .bbl (Betaflight; по умолчанию\n"
            "         включён вместе с CSV-логом); --blackbox-out — явный путь .bbl\n",
            (unsigned)MT_APP_DEFAULT_THROTTLE_US,
            (unsigned long long)APP_FLIGHT_LOG_DEFAULT_MAX_ROWS);
}

static int resolve_preset_path(app_options *o) {
    if (o->preset_path && (strcmp(o->preset_path, "3") == 0 || strcmp(o->preset_path, "5") == 0 ||
                           strcmp(o->preset_path, "7") == 0 || strcmp(o->preset_path, "75") == 0)) {
        const char *name = NULL;
        char rel[256];
        if (strcmp(o->preset_path, "3") == 0)
            name = "drone_3_cinewhoop.json";
        if (strcmp(o->preset_path, "5") == 0)
            name = "drone_5_freestyle.json";
        if (strcmp(o->preset_path, "7") == 0)
            name = "drone_7_longrange.json";
        if (strcmp(o->preset_path, "75") == 0)
            name = "drone_tinywhoop_75.json";
        if (snprintf(rel, sizeof(rel), "%s/%s", MT_PRESETS_DIR, name) >= (int)sizeof(rel))
            return 0;
        if (!app_paths_resolve(o->preset_buf, sizeof(o->preset_buf), rel))
            return 0;
        o->preset_path = o->preset_buf;
    } else if (o->preset_path && !app_paths_is_abs(o->preset_path)) {
        if (!app_paths_resolve_existing(o->preset_buf, sizeof(o->preset_buf), o->preset_path))
            return 0;
        o->preset_path = o->preset_buf;
    }
    return 1;
}

static int parse_double_arg(const char *s, double lo, double hi, double *out) {
    char *end = NULL;
    double v;
    if (!s || !*s || !out)
        return 0;
    v = strtod(s, &end);
    if (end == s || *end != '\0')
        return 0;
    if (!(v == v) || v < lo || v > hi)
        return 0;
    *out = v;
    return 1;
}

static const char *visibility_mode_name(app_visibility_mode m) {
    switch (m) {
    case APP_VIS_CONTRAST:
        return "contrast";
    case APP_VIS_PRESHARP:
        return "presharp";
    case APP_VIS_CONTRAST_PRESHARP:
        return "contrast_presharp";
    case APP_VIS_OFF:
    default:
        return "off";
    }
}

static int parse_visibility_mode(const char *s, app_visibility_mode *out) {
    if (strcmp(s, "off") == 0)
        *out = APP_VIS_OFF;
    else if (strcmp(s, "contrast") == 0)
        *out = APP_VIS_CONTRAST;
    else if (strcmp(s, "presharp") == 0)
        *out = APP_VIS_PRESHARP;
    else if (strcmp(s, "contrast_presharp") == 0)
        *out = APP_VIS_CONTRAST_PRESHARP;
    else
        return 0;
    return 1;
}

static double visibility_reported_strength(const app_options *o) {
    if (o->visibility_mode == APP_VIS_CONTRAST)
        return o->visibility_contrast_strength;
    if (o->visibility_mode == APP_VIS_PRESHARP)
        return o->visibility_presharp_strength;
    if (o->visibility_mode == APP_VIS_CONTRAST_PRESHARP)
        return o->visibility_contrast_strength;
    return 0.0;
}

static int parse_scenario(const char *s, app_scenario *out) {
    if (strcmp(s, "none") == 0)
        *out = SCEN_NONE;
    else if (strcmp(s, "stage4") == 0)
        *out = SCEN_STAGE4;
    else if (strcmp(s, "stage4-bando") == 0 || strcmp(s, "bando") == 0)
        *out = SCEN_STAGE4_BANDO;
    else if (strcmp(s, "settings") == 0)
        *out = SCEN_SETTINGS;
    else if (strcmp(s, "calib") == 0)
        *out = SCEN_CALIB;
    else if (strcmp(s, "input") == 0)
        *out = SCEN_INPUT;
    else if (strcmp(s, "quit") == 0)
        *out = SCEN_QUIT;
    else if (strcmp(s, "select") == 0)
        *out = SCEN_SELECT;
    else if (strcmp(s, "snr") == 0)
        *out = SCEN_SNR;
    else if (strcmp(s, "restart") == 0)
        *out = SCEN_RESTART;
    else if (strcmp(s, "dblclick") == 0)
        *out = SCEN_DBLCLICK;
    else if (strcmp(s, "settings-gfx") == 0 || strcmp(s, "settings_gfx") == 0)
        *out = SCEN_SETTINGS_GFX;
    else if (strcmp(s, "calreset") == 0)
        *out = SCEN_CALRESET;
    else if (strcmp(s, "calblock") == 0)
        *out = SCEN_CALBLOCK;
    else if (strcmp(s, "calblock-resume") == 0 || strcmp(s, "calblock_resume") == 0)
        *out = SCEN_CALBLOCK_RESUME;
    else if (strcmp(s, "bindings") == 0)
        *out = SCEN_BINDINGS;
    else if (strcmp(s, "hotplug") == 0)
        *out = SCEN_HOTPLUG;
    else if (strcmp(s, "hotplugcal") == 0 || strcmp(s, "hotplug-cal") == 0)
        *out = SCEN_HOTPLUG_CAL;
    else if (strcmp(s, "bf-bridge") == 0)
        *out = SCEN_BF_BRIDGE;
    else if (strcmp(s, "bf-bridge-bg") == 0)
        *out = SCEN_BF_BRIDGE_BG;
    else if (strcmp(s, "bf-bridge-tabs") == 0)
        *out = SCEN_BF_BRIDGE_TABS;
    else if (strcmp(s, "bf-bridge-save") == 0)
        *out = SCEN_BF_BRIDGE_SAVE;
    else if (strcmp(s, "gfx-presets") == 0)
        *out = SCEN_GFX_PRESETS;
    else if (strcmp(s, "loading") == 0)
        *out = SCEN_LOADING;
    else if (strcmp(s, "camera") == 0)
        *out = SCEN_CAMERA;
    else if (strcmp(s, "rx-always") == 0)
        *out = SCEN_RX_ALWAYS;
    else if (strcmp(s, "rx-bridge") == 0)
        *out = SCEN_RX_BRIDGE;
    else if (strcmp(s, "optics-off-load") == 0 || strcmp(s, "optics_off_load") == 0)
        *out = SCEN_OPTICS_OFF_LOAD;
    else if (strcmp(s, "optics-off-resume") == 0 || strcmp(s, "optics_off_resume") == 0)
        *out = SCEN_OPTICS_OFF_RESUME;
    else if (strcmp(s, "off-reload") == 0 || strcmp(s, "off_reload") == 0)
        *out = SCEN_OFF_RELOAD;
    else if (strcmp(s, "bando5-off") == 0 || strcmp(s, "bando5_off") == 0)
        *out = SCEN_BANDO5_OFF;
    else if (strcmp(s, "post-screen") == 0 || strcmp(s, "post_screen") == 0)
        *out = SCEN_POST_SCREEN;
    else if (strcmp(s, "drone-control") == 0 || strcmp(s, "drone_control") == 0)
        *out = SCEN_DRONE_CONTROL;
    else if (strcmp(s, "audio-settings") == 0 || strcmp(s, "audio_settings") == 0)
        *out = SCEN_AUDIO_SETTINGS;
    else if (strcmp(s, "esc-config") == 0 || strcmp(s, "esc_config") == 0)
        *out = SCEN_ESC_CONFIG;
    else if (strcmp(s, "esc-reset") == 0 || strcmp(s, "esc_reset") == 0)
        *out = SCEN_ESC_RESET;
    else if (strcmp(s, "esc-bridge") == 0 || strcmp(s, "esc_bridge") == 0)
        *out = SCEN_ESC_BRIDGE;
    else if (strcmp(s, "hud-f3") == 0 || strcmp(s, "hud_f3") == 0)
        *out = SCEN_HUD_F3;
    else if (strcmp(s, "vtx-snr") == 0 || strcmp(s, "vtx_snr") == 0)
        *out = SCEN_VTX_SNR;
    else if (strcmp(s, "vtx-snr-reset") == 0 || strcmp(s, "vtx_snr_reset") == 0)
        *out = SCEN_VTX_SNR_RESET;
    else if (strcmp(s, "t206-presets") == 0 || strcmp(s, "t206_presets") == 0)
        *out = SCEN_T206_PRESETS;
    else if (strcmp(s, "t206-levels") == 0 || strcmp(s, "t206_levels") == 0)
        *out = SCEN_T206_LEVELS;
    else if (strcmp(s, "flight-log") == 0 || strcmp(s, "flight_log") == 0)
        *out = SCEN_FLIGHT_LOG;
    else if (strcmp(s, "flight-log-cycle") == 0 || strcmp(s, "flight_log_cycle") == 0)
        *out = SCEN_FLIGHT_LOG_CYCLE;
    else if (strcmp(s, "flight-log-cycle-crash") == 0 ||
             strcmp(s, "flight_log_cycle_crash") == 0)
        *out = SCEN_FLIGHT_LOG_CYCLE_CRASH;
    else if (strcmp(s, "flight-log-early-crash") == 0 ||
             strcmp(s, "flight_log_early_crash") == 0)
        *out = SCEN_FLIGHT_LOG_EARLY_CRASH;
    else if (strcmp(s, "flight-log-short") == 0 || strcmp(s, "flight_log_short") == 0)
        *out = SCEN_FLIGHT_LOG_SHORT;
    else if (strcmp(s, "flight-log-hot") == 0 || strcmp(s, "flight_log_hot") == 0)
        *out = SCEN_FLIGHT_LOG_HOT;
    else if (strcmp(s, "flight-log-hot-on") == 0 || strcmp(s, "flight_log_hot_on") == 0)
        *out = SCEN_FLIGHT_LOG_HOT_ON;
    else if (strcmp(s, "flight-log-fullthrottle") == 0 ||
             strcmp(s, "flight_log_fullthrottle") == 0)
        *out = SCEN_FLIGHT_LOG_FULL;
    else if (strcmp(s, "autotest-axes") == 0 || strcmp(s, "autotest_axes") == 0)
        *out = SCEN_AUTOTEST_AXES;
    else if (strcmp(s, "autotest-acro") == 0 || strcmp(s, "autotest_acro") == 0)
        *out = SCEN_AUTOTEST_ACRO;
    else
        return 0;
    return 1;
}

static int parse_input_mode(const char *s, app_input_mode *out) {
    if (strcmp(s, "auto") == 0)
        *out = APP_INPUT_AUTO;
    else if (strcmp(s, "synthetic") == 0)
        *out = APP_INPUT_SYNTHETIC;
    else if (strcmp(s, "keyboard") == 0)
        *out = APP_INPUT_KEYBOARD;
    else
        return 0;
    return 1;
}

/* --------------------------------------------------------------- setup UI */

static const char *settings_source_name(int source) {
    if (source == 1)
        return "loaded";
    if (source == 2)
        return "disabled";
    return "default";
}

static const char *hid_mode_name(const app_ctx *ctx) {
    if (ctx->hid_synthetic)
        return "synthetic";
    if (ctx->hid_keyboard_backend)
        return "keyboard";
    if (ctx->hid_opened)
        return "device";
    return "none";
}

static void app_apply_settings_to_options(app_ctx *ctx) {
    app_options *o = &ctx->opt;
    const ui_gfx_settings *g = &ctx->settings.gfx;
    if (!o->width_set && !o->height_set) {
        int rw = 1280, rh = 720;
        (void)ui_gfx_resolution_get(g->resolution_idx, &rw, &rh);
        o->width = rw;
        o->height = rh;
    }
    if (!o->window_mode_set)
        o->window_mode = (mt_app_window_mode)(g->window_mode % UI_GFX_WINDOW_COUNT);
    if (!o->vsync_set)
        o->vsync = g->vsync ? 1 : 0;
    if (!o->internal_scale_set) {
        int sc = (int)g->internal_scale_pct;
        if (sc < (int)UI_GFX_SCALE_MIN || sc > (int)UI_GFX_SCALE_MAX)
            sc = (int)UI_GFX_SCALE_MIN;
        o->internal_scale_pct = sc;
    }
    app_gfx_compute_visibility(ctx, g, 1);
    o->quality_current = 2u; /* T-240: legacy quality fixed high */
    ctx->applied_gfx = *g;
    ctx->applied_vtx = ctx->settings.vtx;
    ctx->settings.s.hud_scale_pct = g->hud_scale_pct;
    ctx->settings.s.osd_alpha_pct = g->osd_alpha_pct;
    ctx->osd_palette_state = (uint32_t)g->osd_alpha_pct;
    ctx->scene.vl_cfg.feature_mask = mt_post_feature_mask(MT_POST_HIGH);
    app_apply_camera_profile(ctx, g->camera_profile);
    app_apply_camera_controls(ctx, g);
    app_gfx_log_applied(ctx, "init");
    app_gfx_log_notes(ctx);
}

static int setup_ui(app_ctx *ctx, int width, int height) {
    ui_config ucfg;
    char err[256];
    int disabled;
    int pid;
    int lid;

    disabled = (ctx->opt.no_save || (ctx->opt.headless && !ctx->opt.settings_explicit)) ? 1 : 0;
    app_settings_init(&ctx->settings, ctx->opt.settings_path, ctx->opt.hid_profile_out, disabled);
    app_settings_set_calibration_path(&ctx->settings, ctx->opt.calibration_path);
    if (ctx->opt.esc_settings_explicit && ctx->opt.esc_settings_path)
        app_settings_set_esc_path(&ctx->settings, ctx->opt.esc_settings_path);
    (void)ui_config_defaults(&ucfg);
    ucfg.width = (uint32_t)(width > 0 ? width : 1280);
    ucfg.height = (uint32_t)(height > 0 ? height : 720);
    ucfg.lang = UI_LANG_RU;
    ucfg.flags = disabled ? (uint8_t)UI_CFG_NO_SAVE : 0u;
    ucfg.initial_screen = UI_SCREEN_MAIN;
    ucfg.osd_alpha_permille = 800u;
    ctx->ui = ui_create(&ucfg, NULL);
    if (!ctx->ui) {
        err_msg("MT-E-UI", "ui_create failed");
        return 0;
    }
    if (ctx->levels.count > 0) {
        ui_level_desc *ud = (ui_level_desc *)calloc((size_t)ctx->levels.count, sizeof(*ud));
        int li;
        if (!ud) {
            err_msg("MT-E-UI", "out of memory (levels)");
            return 0;
        }
        for (li = 0; li < ctx->levels.count; li++) {
            const app_level_info *src = &ctx->levels.items[li];
            snprintf(ud[li].id, sizeof(ud[li].id), "%s", src->id);
            snprintf(ud[li].name, sizeof(ud[li].name), "%s", src->name);
            snprintf(ud[li].description, sizeof(ud[li].description), "%s", src->description);
            snprintf(ud[li].name_ru, sizeof(ud[li].name_ru), "%s", src->name_ru);
            snprintf(ud[li].name_en, sizeof(ud[li].name_en), "%s", src->name_en);
            snprintf(ud[li].description_ru, sizeof(ud[li].description_ru), "%s",
                     src->description_ru);
            snprintf(ud[li].description_en, sizeof(ud[li].description_en), "%s",
                     src->description_en);
            snprintf(ud[li].mode, sizeof(ud[li].mode), "%s", src->mode);
            ud[li].difficulty = (uint8_t)(src->difficulty < 0 ? 0 : (src->difficulty > 5 ? 5 : src->difficulty));
        }
        ui_levels_set(ctx->ui, ud, (uint32_t)ctx->levels.count);
        free(ud);
    }
    /* T-206: динамический список пресетов из presets/ -> UI (даже пустой). */
    if (ctx->presets.count > 0) {
        ui_preset_desc *pd = (ui_preset_desc *)calloc((size_t)ctx->presets.count, sizeof(*pd));
        int pi;
        if (!pd) {
            err_msg("MT-E-UI", "out of memory (presets)");
            return 0;
        }
        for (pi = 0; pi < ctx->presets.count; pi++) {
            const app_preset_info *src = &ctx->presets.items[pi];
            snprintf(pd[pi].id, sizeof(pd[pi].id), "%s", src->id);
            snprintf(pd[pi].name, sizeof(pd[pi].name), "%s", src->name);
            snprintf(pd[pi].subtitle, sizeof(pd[pi].subtitle), "%s", src->subtitle);
            snprintf(pd[pi].meta_ru, sizeof(pd[pi].meta_ru), "%s", src->meta_ru);
            snprintf(pd[pi].meta_en, sizeof(pd[pi].meta_en), "%s", src->meta_en);
            pd[pi].auw_g = src->auw_g;
            pd[pi].tx_power_dbm = src->tx_power_dbm;
        }
        ui_presets_set(ctx->ui, pd, (uint32_t)ctx->presets.count);
        free(pd);
    } else {
        ui_presets_set(ctx->ui, NULL, 0u);
    }
    if (ui_state_init(ctx->ui, &ctx->uist) != UI_OK) {
        err_msg("MT-E-UI", "ui_state_init failed");
        return 0;
    }
    err[0] = '\0';
    if (app_settings_load(&ctx->settings, ctx->ui, &ctx->uist, err, sizeof(err)) < 0) {
        err_msg("MT-E-CONFIG", "settings load failed: %s", err);
        return 0;
    }
    ctx->gfx_first_run = ctx->settings.graphics_first_run;
    ctx->gfx_gpu_tier = UI_GPU_TIER_UNKNOWN;
    ctx->gfx_gpu_vendor[0] = '\0';
    ctx->gfx_gpu_renderer[0] = '\0';
    if (ctx->ui) {
        ui_gfx_set_first_run(ctx->ui, ctx->gfx_first_run);
        ui_gfx_set_gpu_info(ctx->ui, UI_GPU_TIER_UNKNOWN, "");
    }
    printf("mt_app: GFX_LOAD gfx_path=%s graphics_loaded=%d migrated=%d corrupt=%d first_run=%d "
           "warn=%s\n",
           ctx->settings.graphics_path[0] ? ctx->settings.graphics_path : "-",
           ctx->settings.graphics_loaded, ctx->settings.graphics_migrated,
           ctx->settings.graphics_corrupt, ctx->settings.graphics_first_run,
           ctx->settings.graphics_warn[0] ? ctx->settings.graphics_warn : "-");
    if (ctx->settings.graphics_warn[0] != '\0')
        printf("mt_app: GFX_WARN_LOAD text=%s\n", ctx->settings.graphics_warn);
    printf("mt_app: AUDIO_LOAD path=%s loaded=%d corrupt=%d warn=%s\n",
           ctx->settings.audio_path[0] ? ctx->settings.audio_path : "-",
           ctx->settings.audio.loaded, ctx->settings.audio.corrupt,
           ctx->settings.audio.warn[0] ? ctx->settings.audio.warn : "-");
    if (ctx->settings.audio.warn[0] != '\0')
        printf("mt_app: AUDIO_WARN_LOAD text=%s\n", ctx->settings.audio.warn);
    {
        app_esc_settings_info esi;
        app_esc_settings_info_get(&ctx->settings.esc, &esi);
        printf("mt_app: ESC_SETTINGS loaded=%d corrupt=%d disabled=%d active=%d saves=%u "
               "by_drone=%u by_motor=%u source=%s path=%s warn=%s\n",
               esi.loaded, esi.corrupt, esi.disabled, esi.active, (unsigned)esi.saves,
               (unsigned)esi.by_drone_count, (unsigned)esi.by_motor_count, esi.source,
               esi.path[0] ? esi.path : "-", esi.warn[0] ? esi.warn : "-");
        if (esi.warn[0] != '\0')
            printf("mt_app: ESC_SETTINGS_WARN text=%s\n", esi.warn);
    }
    pid = preset_id_from_path(ctx, ctx->opt.preset_path);
    lid = level_id_from_path(ctx, ctx->opt.level_path);
    ctx->uist.drone_preset_id = (uint32_t)pid;
    ctx->uist.preset_cursor = (uint32_t)pid;
    ctx->uist.level_id = (uint32_t)lid;
    ctx->uist.level_cursor = (uint32_t)lid;
    ctx->ui_ready = 1;
    /* T-186: --snr CLI — стартовый override: копируется в UI-настройку, чтобы
     * строка «VTX SNR (дБ)» показывала фактическое значение, а последующее
     * изменение в UI применялось поверх CLI и сохранялось. */
    if (ctx->opt.snr_override_set) {
        ui_vtx_settings vx;
        int v = (int)ctx->opt.snr_override_db;
        if (v < UI_VTX_SNR_MIN)
            v = UI_VTX_SNR_MIN;
        if (v > UI_VTX_SNR_MAX)
            v = UI_VTX_SNR_MAX;
        ui_vtx_get(ctx->ui, &vx);
        vx.vtx_snr_db = (int8_t)v;
        ui_vtx_set(ctx->ui, &vx);
        ctx->settings.vtx = vx;
    }
    app_update_drone_info(ctx);
    app_apply_vtx_power(ctx);
    if (ctx->opt.start_flight) {
        snprintf(ctx->start_preset_path, sizeof(ctx->start_preset_path), "%s",
                 ctx->opt.preset_path ? ctx->opt.preset_path : "");
        ctx->uist.pending_request |= UI_REQ_LOAD_LEVEL | UI_REQ_START_FLIGHT;
        (void)ui_go(ctx->ui, &ctx->uist, UI_SCREEN_FLIGHT, (mt_tick_t)ctx->app_tick);
        printf("mt_app: AUTOSTART level=%s preset=%s id=%d\n",
               ctx->opt.level_path ? ctx->opt.level_path : "-",
               ctx->start_preset_path[0] ? ctx->start_preset_path : "-", lid);
    }
    printf("mt_app: UI screen=%s settings=%s lang=%u preset=%d level=%d\n",
           ui_screen_id(ctx->uist.screen), settings_source_name(ctx->settings.source),
           (unsigned)ctx->settings.s.lang, pid, lid);
    return 1;
}

#ifdef MT_FC_BACKEND_BETAFLIGHT
/* T-218/ADR-047: миграция при старте — бэкап общего NVM перед первой миграцией,
 * снимок текущего BF активного дрона в пользовательский профиль (если файла нет),
 * идемпотентность через маркер в каталоге данных. --no-save/headless без settings
 * ничего не пишут. */
static void app_drone_control_after_ui(app_ctx *ctx) {
    char data_dir[1000];
    char drone_id[APP_DRONE_CONTROL_ID_MAX];
    char path[1300];
    char err[160];
    int created = 0;
    app_drone_control_profile prof;
    if (!ctx)
        return;
    data_dir[0] = '\0';
    (void)app_paths_data_dir(data_dir, sizeof(data_dir));
    if (!ctx->settings.disabled) {
        if (g_bf_nvm_path[0]) {
            if (app_drone_control_migrate_nvm(g_bf_nvm_path, &created, err, sizeof(err)) != 0)
                printf("mt_app: DRONE_CONTROL_MIGRATE backup=0 err=%s\n", err);
            else if (created)
                printf("mt_app: DRONE_CONTROL_MIGRATE backup=1 src=%s dst=%s.bak\n", g_bf_nvm_path,
                       g_bf_nvm_path);
            else
                printf("mt_app: DRONE_CONTROL_MIGRATE backup=0 idempotent=1\n");
        }
        if (!app_drone_control_migration_done(data_dir) && ctx->sim.fc) {
            err[0] = '\0';
            app_drone_id_for_path(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
            if (app_drone_control_read_from_fc(ctx->sim.fc, &prof, err, sizeof(err)) == 0) {
                int saved = 0;
                snprintf(prof.drone_id, sizeof(prof.drone_id), "%s", drone_id);
                if (!prof.name[0])
                    snprintf(prof.name, sizeof(prof.name), "%s", drone_id);
                snprintf(prof.source, sizeof(prof.source), "%s", "snapshot");
                if (prof.profile_version <= 0)
                    prof.profile_version = 1;
                if (app_drone_control_user_path(data_dir, drone_id, path, sizeof(path)) == 0 &&
                    !file_exists(path)) {
                    if (app_drone_control_save_file(path, &prof, 0, err, sizeof(err)) == 0)
                        saved = 1;
                }
                if (app_drone_control_mark_migrated(data_dir, &prof, err, sizeof(err)) == 0) {
                    printf("mt_app: DRONE_CONTROL_MIGRATE snapshot=%d path=%s marker=1\n", saved,
                           path);
                } else {
                    printf("mt_app: DRONE_CONTROL_MIGRATE snapshot=%d marker=0 err=%s\n", saved,
                           err);
                }
            }
        }
    }
    /* T-219: восстановить активный дрон по active_drone_id (если возможно). */
    app_drone_id_for_path(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
    if (!ctx->settings.disabled && !ctx->opt.preset_explicit &&
        !ctx->drone_control_nvm_corrupt && ctx->settings.active_drone_id[0] &&
        strcmp(ctx->settings.active_drone_id, drone_id) != 0) {
        int idx = app_presets_find_id(&ctx->presets, ctx->settings.active_drone_id);
        if (idx >= 0 && ctx->level) {
            int rc;
            ctx->uist.drone_preset_id = (uint32_t)idx;
            ctx->uist.preset_cursor = (uint32_t)idx;
            err[0] = '\0';
            rc = scene_rebind(ctx, ctx->presets.items[idx].path, err, sizeof(err));
            printf("mt_app: DRONE_CONTROL_RESTORE active=%s preset=%d rc=%d err=%s\n",
                   ctx->settings.active_drone_id, idx, rc, rc == 0 ? "-" : err);
        } else {
            printf("mt_app: DRONE_CONTROL_RESTORE active=%s preset=-1 skipped=1\n",
                   ctx->settings.active_drone_id);
        }
    }
    /* BF wins: актуальные PG/снимок; при внешнем изменении снимок обновляется. */
    app_drone_control_refresh(ctx, "startup", ctx->settings.disabled ? 0 : 1);
    app_drone_id_for_path(ctx, ctx->preset_path_storage, drone_id, sizeof(drone_id));
    if (ctx->drone_control.active_drone_id[0] &&
        strcmp(ctx->settings.active_drone_id, ctx->drone_control.active_drone_id) != 0) {
        if (!ctx->settings.active_drone_id[0]) {
            /* Не создаём и не перезаписываем settings_ui.json на старте (в т.ч.
             * при повреждённом settings_ui/graphics): только память. */
            snprintf(ctx->settings.active_drone_id, sizeof(ctx->settings.active_drone_id), "%s",
                     ctx->drone_control.active_drone_id);
        } else if (!ctx->drone_control_nvm_corrupt && !ctx->settings.graphics_corrupt) {
            app_drone_control_save_active_setting(ctx, ctx->drone_control.active_drone_id);
        }
    }
    app_drone_control_push_ui(ctx);
}
#endif

static int setup_scene_all(app_ctx *ctx) {
    char err[256];
    int rc;
    app_scene_defaults(ctx);
    rc = scene_load_level_mem(ctx, ctx->opt.level_path, 0);
    if (rc != 0)
        return rc;
    rc = scene_rebind(ctx, ctx->opt.preset_path, err, sizeof(err));
    if (rc != 0)
        return rc;
    return 0;
}

static uint32_t osd_nonblank_cells(const fc_osd_frame *f) {
    uint32_t n = 0u;
    int r;
    int c;
    if (!f)
        return 0u;
    for (r = 0; r < FC_OSD_ROWS; r++) {
        for (c = 0; c < FC_OSD_COLS; c++) {
            if (f->ch[r][c] != 0x20u && f->ch[r][c] != 0u)
                n++;
        }
    }
    return n;
}

static uint64_t osd_frame_hash(const fc_osd_frame *f) {
    uint64_t h = 1469598103934665603ull;
    int r;
    int c;
    if (!f)
        return 0ull;
    for (r = 0; r < FC_OSD_ROWS; r++) {
        for (c = 0; c < FC_OSD_COLS; c++) {
            h ^= (uint64_t)f->ch[r][c];
            h *= 1099511628211ull;
            h ^= (uint64_t)f->attr[r][c];
            h *= 1099511628211ull;
        }
    }
    return h;
}

static void print_summary(app_ctx *ctx, const char *mode, int width, int height, int frames,
                          double fps, double ms, int vsync_eff) {
    int hid_connected = 0;
    app_bf_bridge_info bfi;
    app_esc_bridge_info ebi;
    as_stats ast;
    memset(&ast, 0, sizeof(ast));
    ast.struct_size = (uint32_t)sizeof(ast);
    if (ctx->audio_out.initialized)
        as_get_stats(&ast);
    memset(&bfi, 0, sizeof(bfi));
    if (ctx->bf_bridge)
        app_bf_bridge_get_info(ctx->bf_bridge, &bfi);
    memset(&ebi, 0, sizeof(ebi));
    if (ctx->esc_bridge)
        app_esc_bridge_get_info(ctx->esc_bridge, &ebi);
    int gfx_rw = 1280, gfx_rh = 720;
    (void)ui_gfx_resolution_get(ctx->settings.gfx.resolution_idx, &gfx_rw, &gfx_rh);
    if (ctx->hid_ready) {
        mt_input_tick_sample ts;
        memset(&ts, 0, sizeof(ts));
        if (hid_get_last_sample(&ts) == 0 && (ts.flags & HID_TICK_VALID) != 0u &&
            (ts.flags & (HID_TICK_FAILSAFE | HID_TICK_DISCONNECTED)) == 0u) {
            hid_connected = 1;
        }
    }
    {
        const fc_osd_frame *ofr = ctx->sim.fc ? fc_osd_get(ctx->sim.fc) : NULL;
        uint8_t tune_zero = 1u;
        const uint8_t *tp = (const uint8_t *)&ctx->fcfg.tune;
        size_t ti;
        for (ti = 0u; ti < sizeof(ctx->fcfg.tune); ti++) {
            if (tp[ti] != 0u) {
                tune_zero = 0u;
                break;
            }
        }
        printf("mt_app: OK mode=%s window_mode=%s internal_scale_pct=%d visibility=%s "
               "visibility_strength=%.3f visibility_contrast_strength=%.3f "
               "visibility_presharp_strength=%.3f level=%s preset=%s "
               "width=%d height=%d frames=%d ticks=%llu "
               "flight_ticks=%llu menu_skip_ticks=%llu hid_ticks=%llu "
               "hid_live_ticks=%llu hid_live_changes=%llu "
               "scene_frames=%u menu_frames=%u frame_scene=%d "
               "sim_time_s=%.3f cp_hash=0x%016llx fc_hash=0x%016llx snr_db=%.2f snr_fixed=%d "
               "snr_set_db=%.2f snr_manual=%u osd_font_rev=%u "
               "osd_font_loads=%u osd=%d osd_cells=%u osd_hash=0x%016llx osd_seq=%u osd_frames=%u "
               "spawn_y=%.4f pos_x=%.4f pos_y=%.4f pos_z=%.4f vel_y=%.4f flight_starts=%u "
               "respawns=%u crashes=%u nan=%u "
               "fc_gyro_model=%u fc_imu_mode=%u fc_loop_hz=%u fc_tune_zero=%u "
               "fc_dshot_telemetry=%u fc_rpm_filter=%u fc_pole_pairs=%u "
               "rc_roll_us=%u rc_pitch_us=%u rc_yaw_us=%u demo_sticks=%d ",
               mode, mt_app_window_mode_name(ctx->opt.window_mode), ctx->opt.internal_scale_pct,
               visibility_mode_name(ctx->opt.visibility_mode),
               visibility_reported_strength(&ctx->opt), ctx->opt.visibility_contrast_strength,
               ctx->opt.visibility_presharp_strength, ctx->opt.level_path, ctx->opt.preset_path,
               width, height, frames, (unsigned long long)ctx->sim.tick_count,
               (unsigned long long)ctx->flight_ticks, (unsigned long long)ctx->menu_skip_ticks,
               (unsigned long long)ctx->hid_ticks, (unsigned long long)ctx->hid_live_ticks,
               (unsigned long long)ctx->hid_live_changes, (unsigned)ctx->scene_frames,
               (unsigned)ctx->menu_frames, ctx->last_frame_menu ? 0 : 1,
               (double)ctx->sim.tick_count / (double)MT_TICK_HZ,
               (unsigned long long)cp_state_hash(ctx->sim.world),
               (unsigned long long)fc_state_hash(ctx->sim.fc), (double)ctx->last_snr_db,
               ctx->scene.vl_cfg.snr_fixed ? 1 : 0, (double)ctx->scene.vl_cfg.snr_fixed_db,
               (unsigned)ctx->snr_manual_changes, (unsigned)ctx->last_font_rev,
               (unsigned)ctx->font_loads, ctx->font_loaded ? 1 : 0,
               (unsigned)osd_nonblank_cells(ofr), (unsigned long long)osd_frame_hash(ofr),
               (unsigned)(ofr ? ofr->seq : 0u), (unsigned)ctx->osd_frames,
               (double)ctx->desc.spawn_pos.y, (double)ctx->sim.st.pose.pos.x,
               (double)ctx->sim.st.pose.pos.y, (double)ctx->sim.st.pose.pos.z,
               (double)ctx->sim.st.pose.vel.y, (unsigned)ctx->flight_starts,
               (unsigned)ctx->respawn_count, (unsigned)ctx->crash_count,
               (unsigned)ctx->sim.nan_count, (unsigned)ctx->fcfg.gyro_model,
               (unsigned)ctx->fcfg.imu_mode, (unsigned)ctx->fcfg.loop_rate_hz, (unsigned)tune_zero,
               (unsigned)ctx->fcfg.enable_dshot_telemetry, (unsigned)ctx->fcfg.enable_rpm_filter,
               (unsigned)ctx->fcfg.board.motor_pole_pairs,
               (unsigned)ctx->sim.rc.rc_us[0], (unsigned)ctx->sim.rc.rc_us[1],
               (unsigned)ctx->sim.rc.rc_us[3], ctx->opt.demo_sticks);
    }
    if (strcmp(mode, "window") == 0) {
        int vs = ctx->gl ? ctx->vsync_eff : vsync_eff;
        printf("vsync=%d draw_calls=%u triangles=%u scene_objects=%u vram_kb=%u fps=%.2f "
               "frame_ms=%.3f ",
               vs, (unsigned)ctx->stats.draw_calls, (unsigned)ctx->stats.triangles,
               (unsigned)ctx->stats.objects_drawn, (unsigned)ctx->stats.vram_estimate_kb, fps,
               ms);
    }
    printf(
        "scenario=%s ui_screen=%s ui_cmds=%u ui_quads=%u ui_texts=%u ui_lines=%u "
        "ui_text_bytes=%u ui_dropped=%u ui_hash=0x%016llx ui_requests=%u ui_quits=%u "
        "ui_frames=%llu ui_overflows=%u ui_preset=%u ui_focus=%u ui_scale=%.2f assets=%d "
        "gl_assets=%d "
        "asset_vram=%u settings_source=%s settings_lang=%u settings_units=%u "
        "settings_hud=%u settings_osd=%u settings_stick_mode=%u settings_indicators=%u "
        "settings_flight_log=%u flog_started=%u flog_saved=%u flog_discarded=%u "
        "bb_dumps=%u bb_erases=%u settings_saved=%u hid_profile_saved=%u hid_profile_loaded=%u "
        "calibration_loaded=%d calibration_saved=%u "
        "cal_required=%d cal_valid=%d cal_blocked=%d cal_found=%d cal_shared=%d "
        "cal_center_warn=%d cal_blocked_ticks=%u cal_flight_blocked=%u cal_key=%s cal_kind=%s "
        "hid_mode=%s "
        "hid_connected=%d fc_armed=%d rc_thr_us=%u rc_arm_us=%u "
        "hid_hotplug_devices=%d hid_hotplug_selected=%d hid_hotplug_keyboard=%d "
        "hid_hotplug_manual_kb=%d hid_hotplug_events=%u hid_hotplug_switches=%u "
        "hid_device_loaded=%d hid_device_saved=%u hid_device_pref_kb=%d hid_device_path=%s "
        "gfx_quality=%u gfx_vsync=%u gfx_hud=%u gfx_osd=%u gfx_osd_mode=%u gfx_scanlines=%u "
        "gfx_crt=%u gfx_fps=%u gfx_window_mode=%s gfx_res=%dx%d osd_visible=%u "
        "gfx_preset=%s gfx_base=%s gfx_custom=%u gfx_scale=%d gfx_post=%u gfx_passes=%u "
        "gfx_effects=%u gfx_post_count=%u gfx_post_total=%u gfx_visibility=%s "
        "gfx_vis_contrast=%.3f gfx_vis_presharp=%.3f "
        "gfx_hud_scale=%u gfx_osd_alpha=%u gfx_camera=%u gfx_camera_hfov=%.2f "
        "gfx_camera_fov=%u gfx_camera_tilt=%u cam_fov=%.2f cam_tilt=%.2f cam_manual=%u "
        "gfx_gpu_tier=%s gfx_first_run=%u gfx_loaded=%d gfx_migrated=%d gfx_corrupt=%d "
        "gfx_saves=%u gfx_scene_hfov=%.2f "
        "vtx_power_dbm=%.1f vtx_preset_dbm=%.1f vtx_snr_db=%d bf_pid_valid=%u bf_pid=%s "
        "bf_rates=%s "
        "bf_bridge=%s bf_bridge_port=%u bf_bridge_starts=%u bf_bridge_stops=%u "
        "bf_bridge_errors=%u bf_bridge_clients=%u "
        "esc_bridge=%s esc_bridge_port=%u esc_bridge_starts=%u esc_bridge_stops=%u "
        "esc_bridge_errors=%u esc_bridge_clients=%u esc_bridge_passthroughs=%u "
        "esc_bridge_frames4way=%u "
        "audio_loaded=%d audio_corrupt=%d audio_enabled=%u audio_master=%u audio_motors=%u "
        "audio_props=%u audio_wind=%u audio_beeps=%u audio_profile=%u audio_quality=%u "
        "audio_oversampling=%u audio_os_factor=%u audio_mute=%u audio_saves=%u "
        "audio_device=%s audio_synth=%d audio_blocks=%llu audio_events=%llu "
        "audio_dropped_events=%llu audio_impacts=%u audio_beeps_played=%u "
        "audio_telemetry=%u audio_desc=%u audio_apply=%u audio_mutes=%u audio_startups=%u "
        "audio_muted=%d audio_peak=%.4f "
        "esc_settings_loaded=%d esc_settings_corrupt=%d esc_settings_active=%d "
        "esc_settings_saves=%u esc_settings_applies=%u\n",
        scenario_name(ctx->opt.scenario), ui_screen_id(ctx->uist.screen),
        (unsigned)ctx->ui_stats.cmds, (unsigned)ctx->ui_stats.quads, (unsigned)ctx->ui_stats.texts,
        (unsigned)ctx->ui_stats.lines, (unsigned)ctx->ui_stats.text_bytes,
        (unsigned)ctx->ui_stats.dropped, (unsigned long long)ctx->ui_stats.hash,
        (unsigned)ctx->ui_requests, (unsigned)ctx->ui_quits, (unsigned long long)ctx->ui_frames,
        (unsigned)ctx->ui_overflows, (unsigned)ctx->uist.preset_cursor, (unsigned)ctx->uist.focus,
        ctx->ui ? (double)ui_ui_scale(ctx->ui) : 0.0, ctx->assets.files_ok, ctx->assets.gl_uploaded,
        (unsigned)ctx->assets.vram_bytes, settings_source_name(ctx->settings.source),
        (unsigned)ctx->settings.s.lang, (unsigned)ctx->settings.s.units,
        (unsigned)ctx->settings.s.hud_scale_pct, (unsigned)ctx->settings.s.osd_alpha_pct,
        (unsigned)ctx->settings.s.stick_mode, (unsigned)ctx->settings.s.show_stick_indicators,
        (unsigned)ctx->settings.flight_log, (unsigned)ctx->flog_flights_started,
        (unsigned)ctx->flog_flights_saved, (unsigned)ctx->flog_flights_discarded,
        (unsigned)ctx->bb_dumps, (unsigned)ctx->bb_erases,
        (unsigned)ctx->settings.saves, (unsigned)ctx->settings.hid_saves, ctx->hid_profile_loaded,
        ctx->settings.calibration_loaded, (unsigned)ctx->settings.calibration_saves,
        ctx->hid_cal_required, ctx->hid_cal_valid, ctx->hid_cal_blocked,
        ctx->settings.calibration_found, ctx->hid_cal_shared, ctx->hid_cal_center_warn,
        (unsigned)ctx->hid_cal_blocked_ticks, (unsigned)ctx->hid_cal_flight_blocked,
        ctx->settings.calibration_key[0] ? ctx->settings.calibration_key : "-",
        ctx->settings.calibration_kind[0] ? ctx->settings.calibration_kind : "-",
        hid_mode_name(ctx), hid_connected, (ctx->sim.fcout.status_flags & FC_STATUS_ARMED) ? 1 : 0,
        (unsigned)ctx->sim.rc.rc_us[2], (unsigned)ctx->sim.rc.rc_us[4], ctx->hid_hotplug_devices,
        ctx->hid_hotplug_selected, ctx->hid_hotplug_keyboard, ctx->hid_hotplug_manual_kb,
        (unsigned)ctx->hid_hotplug_events, (unsigned)ctx->hid_hotplug_switches, ctx->hid_dev.loaded,
        (unsigned)ctx->hid_dev.saves, ctx->hid_dev.prefer_keyboard,
        ctx->hid_device_path[0] ? ctx->hid_device_path : "-",
        2u, (unsigned)(ctx->settings.gfx.vsync ? 1u : 0u),
        (unsigned)(ctx->settings.gfx.hud ? 1u : 0u), (unsigned)(ctx->settings.gfx.osd ? 1u : 0u),
        (unsigned)(ctx->settings.gfx.osd_readable ? 1u : 0u),
        (unsigned)((ctx->settings.gfx.post_effects & UI_GFX_POST_FX_CRT) ? 1u : 0u),
        (unsigned)((ctx->settings.gfx.post_effects & UI_GFX_POST_FX_CRT) ? 1u : 0u),
        (unsigned)(ctx->settings.s.show_fps ? 1u : 0u),
        ui_gfx_window_mode_name(ctx->settings.gfx.window_mode), gfx_rw, gfx_rh,
        (unsigned)ctx->last_osd_visible, ui_gfx_preset_name(ctx->settings.gfx.preset),
        ui_gfx_preset_name(ctx->settings.gfx.base_preset < 7u ? ctx->settings.gfx.base_preset : 0u),
        ctx->settings.gfx.preset == UI_GFX_PRESET_CUSTOM ? 1u : 0u,
        (int)ctx->settings.gfx.internal_scale_pct, (unsigned)ctx->settings.gfx.post_enabled,
        (unsigned)(ctx->settings.gfx.post_passes & UI_GFX_POST_PASS_ALL),
        (unsigned)(ctx->settings.gfx.post_effects & UI_GFX_POST_FX_ALL),
        (unsigned)ui_gfx_post_count(&ctx->settings.gfx), (unsigned)UI_GFX_POST_TOTAL,
        ui_gfx_vis_mode_name(ctx->settings.gfx.vis_mode), (double)ctx->settings.gfx.vis_contrast,
        (double)ctx->settings.gfx.vis_presharp, (unsigned)ctx->settings.gfx.hud_scale_pct,
        (unsigned)ctx->settings.gfx.osd_alpha_pct, (unsigned)ctx->settings.gfx.camera_profile,
        (double)ctx->scene.lens.hfov_eff_deg, (unsigned)ctx->settings.gfx.camera_fov_deg,
        (unsigned)ctx->settings.gfx.camera_tilt_deg, (double)ctx->last_rr_cam_fov,
        (double)ctx->last_rr_cam_tilt, (unsigned)ctx->camera_manual_changes,
        app_graphics_gpu_tier_name(ctx->gfx_gpu_tier),
        (unsigned)ctx->gfx_first_run, ctx->settings.graphics_loaded,
        ctx->settings.graphics_migrated, ctx->settings.graphics_corrupt,
        (unsigned)ctx->settings.graphics_saves, (double)ctx->scene.lens.hfov_eff_deg,
        (double)ctx->scene.vl_cfg.link.tx_power_dbm, (double)ctx->scene.pvl.tx_power_dbm,
        (int)ctx->settings.vtx.vtx_snr_db,
        (unsigned)(ctx->bf_have_pid ? 1u : 0u), ctx->bf_have_pid ? ctx->bf_pid_str : "-",
        ctx->bf_have_rates ? ctx->bf_rates_str : "-",
        app_bf_bridge_state_name((app_bf_bridge_state)bfi.state),
        (unsigned)(bfi.running ? bfi.bound_port
                               : (ctx->bf_bridge_port ? ctx->bf_bridge_port : bfi.configured_port)),
        (unsigned)bfi.starts, (unsigned)bfi.stops, (unsigned)bfi.errors, (unsigned)bfi.clients,
        app_esc_bridge_state_name((app_esc_bridge_state)ebi.state),
        (unsigned)(ebi.running ? ebi.bound_port
                               : (ctx->esc_bridge_port ? ctx->esc_bridge_port
                                                       : ebi.configured_port)),
        (unsigned)ebi.starts, (unsigned)ebi.stops, (unsigned)ebi.errors, (unsigned)ebi.clients,
        (unsigned)ebi.passthroughs, (unsigned)ebi.frames_4way,
        ctx->settings.audio.loaded, ctx->settings.audio.corrupt,
        (unsigned)ctx->settings.audio.s.enabled, (unsigned)ctx->settings.audio.s.master,
        (unsigned)ctx->settings.audio.s.motors, (unsigned)ctx->settings.audio.s.props,
        (unsigned)ctx->settings.audio.s.wind, (unsigned)ctx->settings.audio.s.beeps,
        (unsigned)ctx->settings.audio.s.beep_profile, (unsigned)ctx->settings.audio.s.quality,
        (unsigned)ctx->settings.audio.s.oversampling,
        (unsigned)app_audio_map_oversampling(ctx->settings.audio.s.oversampling),
        (unsigned)ctx->settings.audio.s.mute_unfocused, (unsigned)ctx->settings.audio.saves,
        app_audio_output_device_name(&ctx->audio_out),
        ctx->audio_out.initialized ? 1 : 0, (unsigned long long)ast.blocks_rendered,
        (unsigned long long)ast.events_processed, (unsigned long long)ast.dropped_events,
        (unsigned)ctx->audio_out.stat_impacts, (unsigned)ctx->audio_out.stat_beepers,
        (unsigned)ctx->audio_out.stat_telemetry, (unsigned)ctx->audio_out.stat_desc_updates,
        (unsigned)ctx->audio_out.stat_settings_applied, (unsigned)ctx->audio_out.stat_mutes,
        (unsigned)ctx->audio_out.stat_startups, ctx->audio_out.last_muted,
        (double)ast.peak_abs, ctx->settings.esc.loaded, ctx->settings.esc.corrupt,
        ctx->settings.esc.active, (unsigned)ctx->settings.esc.saves,
        (unsigned)ctx->esc_settings_applies);
}

/* --------------------------------------------------------------- main */

int main(int argc, char **argv) {
    app_ctx ctx;
    app_options *o;
    int rc = 1;
    int i;
    int platform_up = 0;
    int win_up = 0;
    int gl_up = 0;
    int rr_up = 0;
    int bind_up = 0;
    mt_app_window *win = NULL;
    mt_app_gl *gl = NULL;
    rr_gl_api api;
    rr_status rst;
    rr_config cfg;
    mt_status st;
    char merr[256];
    int vsync_eff = 0;

    setvbuf(stdout, NULL, _IONBF, 0);
    memset(&ctx, 0, sizeof(ctx));
    o = &ctx.opt;
    o->level_path = NULL;
    o->preset_path = NULL;
    o->settings_path = MT_DEFAULT_SETTINGS;
    o->esc_settings_path = NULL;
    o->calibration_path = APP_DEFAULT_CALIBRATION_FILE;
    o->hid_profile_out = MT_DEFAULT_HID_PROFILE_OUT;
    o->frames = 0;
    o->frames_set = 0;
    o->width = 1280;
    o->height = 720;
    o->vsync = 1;
    o->osd_readable = 0;
    o->throttle_us = MT_APP_DEFAULT_THROTTLE_US;
    o->demo_sticks = 0;
    o->window_mode = MT_APP_WINDOW_WINDOW;
    o->internal_scale_pct = 100;
    o->bf_bridge_port = (int)APP_BF_BRIDGE_DEFAULT_PORT;
    o->esc_bridge_port = (int)APP_ESC_BRIDGE_DEFAULT_PORT;
    o->visibility_mode = APP_VIS_OFF;
    o->visibility_strength = 0.0;
    o->visibility_contrast_strength = (double)RR__VIS_DEFAULT_CONTRAST;
    o->visibility_presharp_strength = (double)RR__VIS_DEFAULT_PRESHARP;
    o->scenario = SCEN_NONE;
    o->input_mode = APP_INPUT_AUTO;
    o->flight_log_rate_hz = APP_FLIGHT_LOG_DEFAULT_RATE_HZ;
    o->flight_log_max_rows = APP_FLIGHT_LOG_DEFAULT_MAX_ROWS;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(a, "--version") == 0) {
            printf("mt_app: VERSION app=%s commit=%s\n", MT_APP_VERSION, MT_APP_GIT_COMMIT_FULL);
            return 0;
        } else if (strcmp(a, "--headless") == 0) {
            o->headless = 1;
        } else if (strcmp(a, "--smoke") == 0) {
            o->smoke = 1;
            o->headless = 1;
        } else if (strcmp(a, "--level") == 0 && i + 1 < argc) {
            o->level_path = argv[++i];
        } else if (strcmp(a, "--preset") == 0 && i + 1 < argc) {
            o->preset_path = argv[++i];
            o->preset_explicit = 1;
        } else if (strcmp(a, "--width") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1, APP_MAX_DIM, &o->width)) {
                err_msg("MT-E-ARG", "--width expects 1..%d", APP_MAX_DIM);
                return 1;
            }
            o->width_set = 1;
        } else if (strcmp(a, "--height") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1, APP_MAX_DIM, &o->height)) {
                err_msg("MT-E-ARG", "--height expects 1..%d", APP_MAX_DIM);
                return 1;
            }
            o->height_set = 1;
        } else if (strcmp(a, "--frames") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, 10000000, &o->frames)) {
                err_msg("MT-E-ARG", "--frames expects 0..10000000");
                return 1;
            }
            o->frames_set = 1;
        } else if (strcmp(a, "--screenshot") == 0 && i + 1 < argc) {
            o->screenshot_path = argv[++i];
        } else if (strcmp(a, "--force") == 0) {
            o->force = 1;
        } else if (strcmp(a, "--vsync") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, 1, &o->vsync)) {
                err_msg("MT-E-ARG", "--vsync expects 0 or 1");
                return 1;
            }
            o->vsync_set = 1;
        } else if (strcmp(a, "--window-mode") == 0 && i + 1 < argc) {
            if (!mt_app_window_mode_parse(argv[++i], &o->window_mode)) {
                err_msg("MT-E-ARG", "--window-mode expects window|borderless|fullscreen "
                                    "(aliases: windowed, full)");
                return 1;
            }
            o->window_mode_set = 1;
        } else if (strcmp(a, "--internal-scale") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 25, 200, &o->internal_scale_pct)) {
                err_msg("MT-E-ARG", "--internal-scale expects 25..200 (percent)");
                return 1;
            }
            o->internal_scale_set = 1;
        } else if (strcmp(a, "--visibility") == 0 && i + 1 < argc) {
            if (!parse_visibility_mode(argv[++i], &o->visibility_mode)) {
                err_msg("MT-E-ARG", "--visibility expects off|contrast|presharp|contrast_presharp");
                return 1;
            }
            o->visibility_mode_set = 1;
        } else if (strcmp(a, "--visibility-strength") == 0 && i + 1 < argc) {
            if (!parse_double_arg(argv[++i], 0.0, 2.0, &o->visibility_strength)) {
                err_msg("MT-E-ARG", "--visibility-strength expects 0..2");
                return 1;
            }
            o->visibility_strength_set = 1;
        } else if (strcmp(a, "--visibility-contrast-strength") == 0 && i + 1 < argc) {
            if (!parse_double_arg(argv[++i], 0.0, 2.0, &o->visibility_contrast_strength)) {
                err_msg("MT-E-ARG", "--visibility-contrast-strength expects 0..2");
                return 1;
            }
            o->visibility_contrast_set = 1;
        } else if (strcmp(a, "--visibility-presharp-strength") == 0 && i + 1 < argc) {
            if (!parse_double_arg(argv[++i], 0.0, 2.0, &o->visibility_presharp_strength)) {
                err_msg("MT-E-ARG", "--visibility-presharp-strength expects 0..2");
                return 1;
            }
            o->visibility_presharp_set = 1;
        } else if (strcmp(a, "--osd-readable") == 0) {
            o->osd_readable = 1;
        } else if (strcmp(a, "--throttle-us") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1000, 2000, &o->throttle_us)) {
                err_msg("MT-E-ARG", "--throttle-us expects 1000..2000");
                return 1;
            }
        } else if (strcmp(a, "--demo-sticks") == 0) {
            o->demo_sticks = 1;
        } else if (strcmp(a, "--scenario") == 0 && i + 1 < argc) {
            if (!parse_scenario(argv[++i], &o->scenario)) {
                err_msg("MT-E-ARG", "unknown --scenario: %s", argv[i]);
                return 1;
            }
        } else if (strcmp(a, "--settings") == 0 && i + 1 < argc) {
            o->settings_path = argv[++i];
            o->settings_explicit = 1;
        } else if (strcmp(a, "--esc-settings") == 0 && i + 1 < argc) {
            o->esc_settings_path = argv[++i];
            o->esc_settings_explicit = 1;
        } else if (strcmp(a, "--data-dir") == 0 && i + 1 < argc) {
            o->data_dir = argv[++i];
        } else if (strcmp(a, "--calibration") == 0 && i + 1 < argc) {
            o->calibration_path = argv[++i];
            o->calibration_explicit = 1;
        } else if (strcmp(a, "--start-flight") == 0) {
            o->start_flight = 1;
        } else if (strcmp(a, "--autotest") == 0) {
            o->autotest = 1;
        } else if (strcmp(a, "--no-save") == 0) {
            o->no_save = 1;
        } else if (strcmp(a, "--no-audio") == 0) {
            o->no_audio = 1;
        } else if (strcmp(a, "--profile") == 0) {
            o->profile = 1;
        } else if (strcmp(a, "--profile-cpu") == 0) {
            o->profile_cpu = 1;
        } else if (strcmp(a, "--flight-log") == 0) {
            o->flight_log = 1;
            o->flight_log_set = 1;
        } else if (strncmp(a, "--flight-log=", 13) == 0) {
            if (!a[13]) {
                err_msg("MT-E-ARG", "--flight-log=<dir> expects non-empty dir");
                return 1;
            }
            o->flight_log = 1;
            o->flight_log_set = 1;
            o->flight_log_dir = a + 13;
        } else if (strcmp(a, "--no-flight-log") == 0) {
            o->flight_log = 0;
            o->flight_log_set = 1;
            o->flight_log_off = 1; /* sticky: сильнее --flight-log */
        } else if (strcmp(a, "--flight-log-rate") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 1, 1000, &o->flight_log_rate_hz) ||
                !app_flight_log_rate_valid(o->flight_log_rate_hz)) {
                err_msg("MT-E-ARG", "--flight-log-rate expects Hz dividing 1000 and 8000 "
                                    "(e.g. 1000, 500, 250, 200, 125, 100)");
                return 1;
            }
        } else if (strcmp(a, "--flight-log-max-rows") == 0 && i + 1 < argc) {
            int v = 0;
            if (!parse_int_arg(argv[++i], 1, 100000000, &v)) {
                err_msg("MT-E-ARG", "--flight-log-max-rows expects 1..100000000");
                return 1;
            }
            o->flight_log_max_rows = (uint64_t)v;
        } else if (strcmp(a, "--blackbox") == 0) {
            o->blackbox = 1;
            o->blackbox_explicit = 1;
        } else if (strcmp(a, "--no-blackbox") == 0) {
            o->blackbox = 0;
            o->blackbox_explicit = 0;
            o->blackbox_off = 1; /* sticky */
        } else if (strcmp(a, "--blackbox-out") == 0 && i + 1 < argc) {
            o->blackbox_out = argv[++i];
            o->blackbox_explicit = 1;
        } else if (strcmp(a, "--bf-bridge-port") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, 65535, &o->bf_bridge_port)) {
                err_msg("MT-E-ARG", "--bf-bridge-port expects 0..65535");
                return 1;
            }
        } else if (strcmp(a, "--esc-bridge-port") == 0 && i + 1 < argc) {
            if (!parse_int_arg(argv[++i], 0, 65535, &o->esc_bridge_port)) {
                err_msg("MT-E-ARG", "--esc-bridge-port expects 0..65535");
                return 1;
            }
        } else if (strcmp(a, "--snr") == 0 && i + 1 < argc) {
            const char *sv = argv[++i];
            char *end = NULL;
            double v = strtod(sv, &end);
            if (end == sv || *end != '\0' ||
                !(v >= (double)MT_VL_SNR_FIXED_MIN_DB && v <= (double)MT_VL_SNR_FIXED_MAX_DB)) {
                err_msg("MT-E-ARG", "--snr expects %.0f..%.0f dB", (double)MT_VL_SNR_FIXED_MIN_DB,
                        (double)MT_VL_SNR_FIXED_MAX_DB);
                return 1;
            }
            o->snr_override_set = 1;
            o->snr_override_db = (float)v;
        } else if (strcmp(a, "--hid-profile") == 0 && i + 1 < argc) {
            o->hid_profile_path = argv[++i];
        } else if (strcmp(a, "--hid-profile-out") == 0 && i + 1 < argc) {
            o->hid_profile_out = argv[++i];
            o->hid_out_explicit = 1;
        } else if (strcmp(a, "--input") == 0 && i + 1 < argc) {
            if (!parse_input_mode(argv[++i], &o->input_mode)) {
                err_msg("MT-E-ARG", "unknown --input: %s", argv[i]);
                return 1;
            }
        } else {
            err_msg("MT-E-ARG", "unknown or incomplete argument: %s", a);
            return 1;
        }
    }
    /* T-165: итоговое включение лога полёта определяется после загрузки
     * settings_ui.json (app_init_flight_log): по умолчанию ВЫКЛ; явные
     * --flight-log/--no-flight-log/--blackbox имеют приоритет. */
    if (o->visibility_strength_set) {
        if ((o->visibility_mode == APP_VIS_CONTRAST ||
             o->visibility_mode == APP_VIS_CONTRAST_PRESHARP) &&
            !o->visibility_contrast_set) {
            o->visibility_contrast_strength = o->visibility_strength;
        }
        if ((o->visibility_mode == APP_VIS_PRESHARP ||
             o->visibility_mode == APP_VIS_CONTRAST_PRESHARP) &&
            !o->visibility_presharp_set) {
            o->visibility_presharp_strength = o->visibility_strength;
        }
    }
    if (o->data_dir)
        app_paths_set_data_dir(o->data_dir);
    /* T-174: все ресурсы по умолчанию — относительно каталога mt_app. */
    if (!o->settings_explicit) {
        if (!app_paths_resolve(o->settings_buf, sizeof(o->settings_buf), MT_DEFAULT_SETTINGS)) {
            err_msg("MT-E-ARG", "settings path too long");
            return 1;
        }
        o->settings_path = o->settings_buf;
    }
    if (!o->calibration_explicit) {
        char cdir[1000];
        if (o->settings_explicit &&
            app_paths_dirname(o->settings_path, cdir, sizeof(cdir)) && cdir[0]) {
            if (!app_paths_join(o->calibration_buf, sizeof(o->calibration_buf), cdir,
                                APP_DEFAULT_CALIBRATION_FILE)) {
                err_msg("MT-E-ARG", "calibration path too long");
                return 1;
            }
        } else if (!app_paths_resolve(o->calibration_buf, sizeof(o->calibration_buf),
                                      APP_DEFAULT_CALIBRATION_FILE)) {
            err_msg("MT-E-ARG", "calibration path too long");
            return 1;
        }
        o->calibration_path = o->calibration_buf;
    }
    if (!o->hid_out_explicit) {
        if (!app_paths_resolve(o->hid_out_buf, sizeof(o->hid_out_buf),
                               MT_DEFAULT_HID_PROFILE_OUT)) {
            err_msg("MT-E-ARG", "hid profile out path too long");
            return 1;
        }
        o->hid_profile_out = o->hid_out_buf;
    }
    if (!o->preset_path) {
        if (!app_paths_resolve(o->preset_buf, sizeof(o->preset_buf), MT_DEFAULT_PRESET)) {
            err_msg("MT-E-ARG", "preset path too long");
            return 1;
        }
        o->preset_path = o->preset_buf;
    }
    {
        char ldir[1100];
        char lwarn[512];
        int li;
        if (!app_paths_resolve(ldir, sizeof(ldir), MT_LEVELS_DIR)) {
            err_msg("MT-E-ARG", "levels dir too long");
            return 1;
        }
        app_levels_scan(ldir, &ctx.levels, lwarn, sizeof(lwarn));
        printf("mt_app: LEVELS dir=%s count=%d skipped=%d\n", ldir, ctx.levels.count,
               ctx.levels.skipped);
        if (lwarn[0])
            printf("mt_app: LEVELS_WARN text=%s\n", lwarn);
        for (li = 0; li < ctx.levels.count; li++) {
            const app_level_info *it = &ctx.levels.items[li];
            printf("mt_app: LEVEL_META index=%d id=%s name=%s desc=%s difficulty=%d mode=%s path=%s\n",
                   li, it->id, it->name, it->description, it->difficulty, it->mode, it->path);
            if (it->name_ru[0] || it->name_en[0] || it->description_ru[0] ||
                it->description_en[0])
                printf("mt_app: LEVEL_I18N index=%d id=%s name_ru=%s name_en=%s desc_ru=%s desc_en=%s\n",
                       li, it->id, it->name_ru, it->name_en, it->description_ru,
                       it->description_en);
        }
        if (o->level_path) {
            int li_idx = app_levels_find_id(&ctx.levels, o->level_path);
            if (li_idx < 0)
                li_idx = app_levels_find_path(&ctx.levels, o->level_path);
            if (li_idx >= 0) {
                snprintf(o->level_buf, sizeof(o->level_buf), "%s",
                         ctx.levels.items[li_idx].path);
            } else if (!app_paths_resolve_existing(o->level_buf, sizeof(o->level_buf),
                                                   o->level_path)) {
                err_msg("MT-E-ARG", "level path too long");
                return 1;
            }
            o->level_path = o->level_buf;
        } else if (ctx.levels.count > 0) {
            snprintf(o->level_buf, sizeof(o->level_buf), "%s", ctx.levels.items[0].path);
            o->level_path = o->level_buf;
        } else {
            err_msg("MT-E-IO-NOTFOUND", "no levels found in %s", ldir);
            return 3;
        }
    }
    if (!o->hid_profile_path) {
        if (!app_paths_resolve(o->hid_profile_buf, sizeof(o->hid_profile_buf),
                               MT_PRESETS_DIR "/input_profile_elrs.json")) {
            err_msg("MT-E-ARG", "hid profile path too long");
            return 1;
        }
        o->hid_profile_path = o->hid_profile_buf;
    }
    if (!resolve_preset_path(o)) {
        err_msg("MT-E-ARG", "preset path too long");
        return 1;
    }
    /* T-206: динамическое сканирование presets/ (drone_*.json) для UI и загрузки. */
    {
        char pdir[1100];
        char pwarn[512];
        int pi;
        if (!app_paths_resolve(pdir, sizeof(pdir), MT_PRESETS_DIR)) {
            err_msg("MT-E-ARG", "presets dir too long");
            return 1;
        }
        app_presets_scan(pdir, &ctx.presets, pwarn, sizeof(pwarn));
        printf("mt_app: PRESETS dir=%s count=%d skipped=%d\n", pdir, ctx.presets.count,
               ctx.presets.skipped);
        if (pwarn[0])
            printf("mt_app: PRESETS_WARN text=%s\n", pwarn);
        for (pi = 0; pi < ctx.presets.count; pi++) {
            const app_preset_info *it = &ctx.presets.items[pi];
            printf("mt_app: PRESET_META index=%d id=%s name=%s class=%s auw=%u tx=%u path=%s\n",
                   pi, it->id, it->name, it->class_name, (unsigned)it->auw_g,
                   (unsigned)it->tx_power_dbm, it->path);
        }
    }
    if ((uint64_t)(uint32_t)o->width * (uint64_t)(uint32_t)o->height > (uint64_t)APP_MAX_PIXELS) {
        err_msg("MT-E-ARG", "image %dx%d exceeds limit (%u pixels)", o->width, o->height,
                (unsigned)APP_MAX_PIXELS);
        return 1;
    }
    if (!o->frames_set) {
        if (o->scenario != SCEN_NONE)
            o->frames = scenario_default_frames(o->scenario);
        else if (o->headless)
            o->frames = 60;
    }
    if (o->headless && o->frames <= 0) {
        err_msg("MT-E-ARG", "--headless requires --frames >= 1");
        return 1;
    }
    if (o->screenshot_path) {
        if (o->headless) {
            err_msg("MT-E-ARG", "--screenshot requires a window/GL run");
            return 1;
        }
        if (!o->frames_set || o->frames <= 0) {
            err_msg("MT-E-ARG", "--screenshot requires --frames N (N > 0)");
            return 1;
        }
        if (!o->force && file_exists(o->screenshot_path)) {
            err_msg("MT-E-IO-EXISTS", "%s exists (use --force)", o->screenshot_path);
            return 3;
        }
    }

    mt_fp_env_init();
#ifdef MT_FC_BACKEND_BETAFLIGHT
    app_bf_nvm_configure(o);
#endif
    rc = setup_scene_all(&ctx);
    if (rc != 0)
        goto done;
    if (!setup_ui(&ctx, o->width, o->height)) {
        rc = 1;
        goto done;
    }
#ifdef MT_FC_BACKEND_BETAFLIGHT
    /* T-218: миграция NVM/снимка профиля после загрузки settings_ui.json. */
    app_drone_control_after_ui(&ctx);
#endif
    /* T-098: настройки из settings_ui.json применяются до/при создании окна и
     * rr_init; явные CLI-опции имеют приоритет. */
    app_apply_settings_to_options(&ctx);
    /* T-165: лог полёта — после загрузки settings_ui.json (по умолчанию ВЫКЛ). */
    app_init_flight_log(&ctx);
    /* T-258: звук — после загрузки settings_audio.json (app_audio_get);
     * в окне вывод через SDL3 Audio (при наличии), в headless — null-sink. */
    (void)app_audio_output_start(&ctx.audio_out, app_audio_get(&ctx.settings.audio), &ctx.desc,
                                 o->no_audio, o->headless ? 0 : 1, o->headless ? 1 : 0);

    /* T-102 (PP5, Q9): контроллер горячего моста Betaflight Configurator. */
    ctx.bf_bridge = app_bf_bridge_create((uint16_t)o->bf_bridge_port);
    if (!ctx.bf_bridge) {
        err_msg("MT-E-INTERNAL", "app_bf_bridge_create failed");
        rc = 4;
        goto done;
    }
    ctx.bf_bridge_port = (uint16_t)o->bf_bridge_port;
    app_bf_bridge_sync_ui(&ctx, (uint8_t)UI_BF_NOTICE_NONE);
    /* T-005 (esc_simulation_bluejay): движок 4 виртуальных ESC Bluejay v0.21
     * и TCP-мост 4-way (127.0.0.1:5762; WASM — available=0). */
    esc_engine_init(&ctx.esc_engine, NULL, ESC_BLUEJAY_ESC_COUNT);
    ctx.esc_engine_ready = 1;
    app_esc_sync_engine(&ctx);
    ctx.esc_bridge = app_esc_bridge_create((uint16_t)o->esc_bridge_port);
    if (!ctx.esc_bridge) {
        err_msg("MT-E-INTERNAL", "app_esc_bridge_create failed");
        rc = 4;
        goto done;
    }
    ctx.esc_bridge_port = (uint16_t)o->esc_bridge_port;
    app_esc_sync_ui(&ctx, (uint8_t)UI_ESC_NOTICE_NONE);
    rc = app_hid_setup(&ctx, o->headless ? 0 : 1);
    if (rc != 0)
        goto done;
    if (o->scenario != SCEN_NONE)
        printf("mt_app: SCENARIO name=%s frames=%d\n", scenario_name(o->scenario), o->frames);

    if (o->headless) {
        int target = o->frames;
        int executed = 0;
        uint64_t acc = 0u;
        int f;
        char uiad[1100];
        char uirel[256];
        snprintf(uirel, sizeof(uirel), "%s", MT_ASSETS_UI_DIR);
        (void)app_paths_resolve(uiad, sizeof(uiad), uirel);
        if (app_ui_assets_load(&ctx.assets, uiad, 0, merr, sizeof(merr)) != 0) {
            err_msg("MT-E-IO", "UI assets: %s", merr);
            rc = 1;
            goto done;
        }
        app_ui_assets_apply_theme(&ctx.assets, ctx.ui);
        {
            app_profile prof;
            memset(&prof, 0, sizeof(prof));
            prof.enabled = o->profile;
            app_cpu_prof_reset(o->profile_cpu);
            for (f = 0; f < target; f++) {
                uint64_t steps;
                rr_frame_desc fd;
                app_profile_frame(&prof, mt_app_now_ns());
                app_apply_scenario_window_state(&ctx, f + 1);
                if (ctx.sim_minimized) {
                    /* T-147: свёрнутое окно — кадр не строится, но мост/FC
                     * обслуживаются фоново (как в оконном цикле). */
                    app_inject_frame_hid(&ctx, f + 1);
                    app_input_tick(&ctx);
                    app_service_rc(&ctx);
                    app_bg_service(&ctx, 8);
                    app_bf_service_ui_msp(&ctx);
                    app_esc_bridge_poll(&ctx);
                    app_audio_output_update_state(&ctx.audio_out, app_menu_active(&ctx),
                                                  ctx.focus_lost, 1, ctx.flight_active);
                    mt_app_sleep_ms(10u);
                    executed++;
                    if (ctx.quit_requested)
                        break;
                    continue;
                }
                acc += APP_FRAME_NS_DEFAULT;
                steps = acc / APP_TICK_NS;
                acc %= APP_TICK_NS;
                if (steps > APP_MAX_STEPS_PER_FRAME)
                    steps = APP_MAX_STEPS_PER_FRAME;
                if (!app_process_frame(&ctx, f + 1, o->width, o->height, 0, 0, steps, 1.0f / 60.0f,
                                       &fd)) {
                    rc = 1;
                    goto done;
                }
                executed++;
                /* T-102: при активном TCP-мосте Configurator headless-цикл
                 * идёт в реальном темпе 60 Гц (клиент успевает подключиться). */
                if ((ctx.bf_bridge && app_bf_bridge_is_running(ctx.bf_bridge)) ||
                    (ctx.esc_bridge && app_esc_bridge_is_running(ctx.esc_bridge)))
                    mt_app_sleep_ms(16u);
                if (ctx.quit_requested)
                    break;
            }
            app_profile_print(&prof, o);
            app_cpu_prof_print();
        }
        if (ctx.flog.flight_open)
            (void)app_flight_log_end_active(&ctx, "exit", 0);
        print_summary(&ctx, "headless", o->width, o->height, executed, 0.0, 0.0, 0);
        rc = 0;
        goto done;
    }

    /* ---------------------------------------------------- window/GL path */
    if (!mt_app_sdl_available()) {
        const char *werr = mt_app_window_error();
        err_msg("MT-E-GL-UNAVAILABLE", "%s",
                (werr && werr[0]) ? werr : "SDL3 is not built (use --headless)");
        rc = 2;
        goto done;
    }
    st = mt_app_sdl_init();
    if (st != MT_OK) {
        err_msg("MT-E-GL-UNAVAILABLE", "SDL init failed: %s", mt_app_window_error());
        rc = 2;
        goto done;
    }
    platform_up = 1;
    st = mt_app_window_create_ex("FuckPV", o->width, o->height, o->window_mode, &win);
    if (st != MT_OK) {
        err_msg("MT-E-GL-UNAVAILABLE", "window create failed (%s): %s",
                mt_app_window_mode_name(o->window_mode), mt_app_window_error());
        rc = 2;
        goto done;
    }
    win_up = 1;
    ctx.win = win;
    {
        int dw = 0;
        int dh = 0;
        int req_w = o->width;
        int req_h = o->height;
        mt_app_window_drawable_size(win, &dw, &dh);
        if (dw <= 0 || dh <= 0) {
            err_msg("MT-E-GL-UNAVAILABLE", "window drawable size is %dx%d", dw, dh);
            rc = 2;
            goto done;
        }
        printf("mt_app: WINDOW mode=%s requested=%dx%d drawable=%dx%d\n",
               mt_app_window_mode_name(o->window_mode), req_w, req_h, dw, dh);
        o->width = dw;
        o->height = dh;
        ctx.win_width = dw;
        ctx.win_height = dh;
    }
    st = mt_app_gl_create(win, 2, 1, o->vsync, &gl);
    if (st != MT_OK) {
        err_msg("MT-E-GL-UNAVAILABLE", "GL context failed: %s", mt_app_window_error());
        rc = 2;
        goto done;
    }
    gl_up = 1;
    ctx.gl = gl;
    vsync_eff = mt_app_gl_vsync(gl);
    ctx.vsync_eff = vsync_eff;
    if (o->vsync && !vsync_eff) {
        fprintf(stderr, "warning: VSync requested but SDL_GL_SetSwapInterval failed "
                        "(continuing without VSync)\n");
    }
    rst = rr_gl_api_load(&api);
    if (rst != RR_OK) {
        err_msg("MT-E-GL-UNAVAILABLE", "GL API load failed: %s (%s)", rr_status_string(rst),
                rr_last_error());
        rc = (rst == RR_ERR_UNSUPPORTED || rst == RR_ERR_GL) ? 2 : 4;
        goto done;
    }
    printf("GL_VENDOR=%s\n",
           api.get_string(RR_GL_VENDOR) ? api.get_string(RR_GL_VENDOR) : "(null)");
    printf("GL_RENDERER=%s\n",
           api.get_string(RR_GL_RENDERER) ? api.get_string(RR_GL_RENDERER) : "(null)");
    printf("GL_VERSION=%s\n",
           api.get_string(RR_GL_VERSION) ? api.get_string(RR_GL_VERSION) : "(null)");
    printf("GLSL=%s\n", api.get_string(RR_GL_SHADING_LANGUAGE_VERSION)
                            ? api.get_string(RR_GL_SHADING_LANGUAGE_VERSION)
                            : "(null)");
    {
        const char *gv = api.get_string(RR_GL_VENDOR);
        const char *gr = api.get_string(RR_GL_RENDERER);
        snprintf(ctx.gfx_gpu_vendor, sizeof(ctx.gfx_gpu_vendor), "%s", gv ? gv : "");
        snprintf(ctx.gfx_gpu_renderer, sizeof(ctx.gfx_gpu_renderer), "%s", gr ? gr : "");
        ctx.gfx_gpu_tier = app_graphics_detect_gpu_tier(ctx.gfx_gpu_vendor, ctx.gfx_gpu_renderer);
        if (ctx.ui) {
            ui_gfx_set_gpu_info(ctx.ui, (uint8_t)ctx.gfx_gpu_tier, ctx.gfx_gpu_renderer);
            ui_gfx_set_first_run(ctx.ui, ctx.gfx_first_run);
        }
        printf("mt_app: GFX_GPU vendor=%s renderer=%s tier=%s\n",
               ctx.gfx_gpu_vendor[0] ? ctx.gfx_gpu_vendor : "-",
               ctx.gfx_gpu_renderer[0] ? ctx.gfx_gpu_renderer : "-",
               app_graphics_gpu_tier_name(ctx.gfx_gpu_tier));
        app_gfx_log_notes(&ctx);
    }
    rst = rr__core_bind_gl(&api);
    if (rst != RR_OK) {
        err_msg("MT-E-INTERNAL", "rr__core_bind_gl failed: %s (%s)", rr_status_string(rst),
                rr_last_error());
        rc = 4;
        goto done;
    }
    bind_up = 1;
    memset(&cfg, 0, sizeof(cfg));
    cfg.struct_size = (uint32_t)sizeof(cfg);
    cfg.window = NULL;
    cfg.gl = NULL;
    cfg.dialect = RR_SHADER_GLSL120;
    cfg.quality = RR_QUALITY_HIGH; /* T-240: legacy quality fixed high */
    cfg.flags = 0u;
    cfg.width = o->width;
    cfg.height = o->height;
    cfg.internal_scale_pct = o->internal_scale_pct;
    cfg.alloc = NULL;
    st = rr_init(&cfg);
    if (st != MT_OK) {
        err_msg("MT-E-RENDER", "rr_init failed: %s (%s)", rr_status_string((rr_status)st),
                rr_last_error());
        rc = 1;
        goto done;
    }
    rr_up = 1;
    ctx.rr_ready = 1;
    ctx.gl_ready_now = 1;
    app_gfx_apply_render(&ctx);
    app_gfx_log_applied(&ctx, "gl");
    st = rr_upload_level(ctx.level);
    if (st != MT_OK) {
        err_msg("MT-E-RENDER", "rr_upload_level failed: %s (%s)", rr_status_string((rr_status)st),
                rr_last_error());
        rc = 1;
        goto done;
    }
    ctx.scene.level_id = rr_level_id();
    if (ctx.scene.level_id == 0u) {
        err_msg("MT-E-RENDER", "rr_level_id returned 0 after upload");
        rc = 1;
        goto done;
    }
    st = rr_osd_set_mode(RR_OSD_SD);
    if (st != MT_OK) {
        err_msg("MT-E-RENDER", "rr_osd_set_mode failed: %s (%s)", rr_status_string((rr_status)st),
                rr_last_error());
        rc = 1;
        goto done;
    }
    rr_osd_set_layout(0.0f, 0.0f, (float)MT_FPV_RASTER_W / (float)FC_OSD_COLS,
                      (float)MT_FPV_RASTER_H / (float)FC_OSD_ROWS);
    app_apply_osd_palette(&ctx);
    ctx.osd_palette_state = (uint32_t)ctx.applied_gfx.osd_alpha_pct;
    rr_osd_set_enabled(ctx.applied_gfx.osd ? 1u : 0u);
    {
        char uiad[1100];
        char uirel[256];
        snprintf(uirel, sizeof(uirel), "%s", MT_ASSETS_UI_DIR);
        (void)app_paths_resolve(uiad, sizeof(uiad), uirel);
    if (app_ui_assets_load(&ctx.assets, uiad, 1, merr, sizeof(merr)) != 0) {
        err_msg("MT-E-IO", "UI assets: %s", merr);
        rc = 1;
        goto done;
    }
    }
    app_ui_assets_apply_theme(&ctx.assets, ctx.ui);

    {
        int target = o->frames;
        int target_set = o->frames_set;
        uint32_t rendered = 0u;
        uint64_t acc_ns = 0u;
        uint64_t last_ns = mt_app_now_ns();
        uint64_t first_ns = 0u;
        uint64_t last_frame_ns = 0u;
        int minimized = 0;
        int width = o->width;
        int height = o->height;
        int need_capture = 0;
        app_profile prof;
        app_fps_window fps_win;

        memset(&prof, 0, sizeof(prof));
        app_fps_window_reset(&fps_win);
        prof.enabled = o->profile;
        app_cpu_prof_reset(o->profile_cpu);
        for (;;) {
            mt_app_events ev;
            uint64_t now;
            uint64_t dt_ns;
            uint64_t steps;
            rr_frame_desc fd;
            float dt_s;
            int is_capture;
            uint8_t ki;

            app_profile_frame(&prof, mt_app_now_ns());
            mt_app_window_poll(win, &ev);
            if (ev.quit)
                break;
            if (ev.focus_lost && o->scenario == SCEN_NONE)
                ctx.focus_lost = 1;
            if (ev.focus_gained) {
                ctx.focus_lost = 0;
                acc_ns = 0u;
                last_ns = mt_app_now_ns();
                if (ctx.ui)
                    ui_input_reset(ctx.ui);
            }
            for (ki = 0u; ki < ev.key_count; ki++) {
                app_push_key(&ctx, ev.keys[ki].code, ev.keys[ki].pressed, ev.keys[ki].repeat);
            }
            if (ev.pointer_connected) {
                ctx.ptr_connected = 1u;
                ctx.ptr_x = ev.pointer_x;
                ctx.ptr_y = ev.pointer_y;
                ctx.ptr_buttons = ev.pointer_buttons;
                if (ev.pointer_wheel != 0)
                    ctx.ptr_wheel = ev.pointer_wheel;
            }
            if (ev.minimized)
                minimized = 1;
            if (ev.restored)
                minimized = 0;
            if (ev.resize) {
                int dw = 0;
                int dh = 0;
                mt_app_window_drawable_size(win, &dw, &dh);
                if (dw > 0 && dh > 0 && (dw != width || dh != height)) {
                    st = rr_resize(dw, dh);
                    if (st != MT_OK) {
                        err_msg("MT-E-RENDER", "rr_resize %dx%d failed: %s (%s)", dw, dh,
                                rr_status_string((rr_status)st), rr_last_error());
                        rc = 1;
                        goto done;
                    }
                    width = dw;
                    height = dh;
                    ctx.win_width = dw;
                    ctx.win_height = dh;
                }
            }
            app_apply_scenario_window_state(&ctx, (int)(rendered + 1u));
            if (minimized || ctx.sim_minimized) {
                /* T-147/T-162: в свёрнутом окне продолжаем обслуживать мост,
                 * FC и физический RC-вход. */
                app_inject_frame_hid(&ctx, (int)(rendered + 1u));
                app_input_tick(&ctx);
                app_service_rc(&ctx);
                app_bg_service(&ctx, 8);
                app_bf_service_ui_msp(&ctx);
                app_esc_bridge_poll(&ctx);
                app_audio_output_update_state(&ctx.audio_out, app_menu_active(&ctx),
                                              ctx.focus_lost, 1, ctx.flight_active);
                mt_app_sleep_ms(10u);
                continue;
            }
            if (o->scenario != SCEN_NONE) {
                now = mt_app_now_ns();
                dt_ns = APP_FRAME_NS_DEFAULT;
                last_ns = now;
            } else {
                now = mt_app_now_ns();
                dt_ns = (now > last_ns) ? (now - last_ns) : 0u;
                last_ns = now;
                if (dt_ns > 250000000ull)
                    dt_ns = 250000000ull;
                if (ctx.focus_lost) {
                    dt_ns = 0u;
                    acc_ns = 0u;
                }
            }
            acc_ns += dt_ns;
            steps = acc_ns / APP_TICK_NS;
            if (steps > APP_MAX_STEPS_PER_FRAME) {
                steps = APP_MAX_STEPS_PER_FRAME;
                acc_ns = 0u;
            } else {
                acc_ns -= steps * APP_TICK_NS;
            }
            dt_s = (float)((double)dt_ns / 1000000000.0);
            is_capture = (o->screenshot_path && target_set && target > 0 &&
                          rendered + 1u == (uint32_t)target);
            if (!app_process_frame(&ctx, (int)(rendered + 1u), width, height, 1, is_capture, steps,
                                   dt_s, &fd)) {
                rc = 1;
                goto done;
            }
            /* T-169: синхронизировать размер окна после live-применения настроек. */
            if (ctx.win_width > 0 && ctx.win_height > 0) {
                width = ctx.win_width;
                height = ctx.win_height;
            }
            if (ctx.ui)
                mt_app_window_set_cursor(win, ctx.uist.hover_id != 0u ? 1 : 0);
            if (ctx.quit_requested)
                break;
            {
                uint64_t r0 = g_cpu_prof.enabled ? mt_app_now_ns() : 0u;
                /* T-148: в меню сцена уровня не рендерится вовсе — только UI. */
                st = ctx.last_frame_menu ? rr_render_ui_only(&fd) : rr_render_frame(&fd);
                if (g_cpu_prof.enabled) {
                    uint64_t r1 = mt_app_now_ns();
                    g_cpu_prof.t_render_ns += r1 - r0;
                }
            }
            if (st != MT_OK) {
                err_msg("MT-E-RENDER", "%s failed: %s (%s)",
                        ctx.last_frame_menu ? "rr_render_ui_only" : "rr_render_frame",
                        rr_status_string((rr_status)st), rr_last_error());
                rc = 1;
                goto done;
            }
            if (is_capture)
                need_capture = 1;
            if (need_capture && o->screenshot_path) {
                if (!save_screenshot(o->screenshot_path, o->force, width, height)) {
                    rc = 1;
                    goto done;
                }
                need_capture = 0;
                printf("mt_app: SCREENSHOT path=%s width=%d height=%d frame=%u screen=%s\n",
                       o->screenshot_path, width, height, (unsigned)rendered + 1u,
                       ui_screen_id(ctx.uist.screen));
            }
            {
                uint64_t s0 = g_cpu_prof.enabled ? mt_app_now_ns() : 0u;
                mt_app_gl_swap(gl);
                if (g_cpu_prof.enabled) {
                    uint64_t s1 = mt_app_now_ns();
                    g_cpu_prof.t_swap_ns += s1 - s0;
                }
            }
            rendered++;
            if (rendered == 1u)
                first_ns = now;
            last_frame_ns = mt_app_now_ns();
            /* T-161: UI-оценка FPS — скользящее окно ~500 мс, а не среднее за сессию.
             * Итоговая сводка perf (fps/ms ниже) остаётся средним за прогон. */
            ctx.ui_fps_est = app_fps_window_push(&fps_win, last_frame_ns);
            if (target_set && target > 0 && rendered >= (uint32_t)target) {
                break;
            }
            if (o->scenario != SCEN_NONE && !target_set && target > 0 &&
                rendered >= (uint32_t)target) {
                break;
            }
        }
        memset(&ctx.stats, 0, sizeof(ctx.stats));
        ctx.stats.struct_size = (uint32_t)sizeof(ctx.stats);
        rr_get_stats(&ctx.stats);
        {
            double elapsed_s = (last_frame_ns > first_ns && rendered > 1u)
                                   ? (double)(last_frame_ns - first_ns) / 1e9
                                   : 0.0;
            double fps = (elapsed_s > 0.0) ? (double)(rendered - 1u) / elapsed_s : 0.0;
            double ms = (rendered > 1u && elapsed_s > 0.0)
                            ? elapsed_s * 1000.0 / (double)(rendered - 1u)
                            : 0.0;
            app_profile_print(&prof, o);
            app_cpu_prof_print();
            if (ctx.flog.flight_open)
                (void)app_flight_log_end_active(&ctx, "exit", 0);
            print_summary(&ctx, "window", width, height, (int)rendered, fps, ms, vsync_eff);
        }
    }
    rc = 0;

done:
    app_load_cleanup(&ctx);
    if (rr_up)
        rr_shutdown();
    if (bind_up)
        rr__core_unbind_gl();
    if (gl_up)
        mt_app_gl_destroy(gl);
    if (win_up)
        mt_app_window_destroy(win);
    app_hid_shutdown(&ctx);
    app_audio_output_shutdown(&ctx.audio_out);
    if (platform_up)
        mt_app_sdl_shutdown();
    if (ctx.bf_bridge)
        app_bf_bridge_destroy(ctx.bf_bridge);
    if (ctx.esc_bridge) {
        if (app_esc_bridge_is_running(ctx.esc_bridge))
            printf("mt_app: ESC_BRIDGE_STOP port=%u\n", (unsigned)ctx.esc_bridge_port);
        app_esc_bridge_destroy(ctx.esc_bridge);
    }
    /* T-255: сохранение настроек звука на остановке (если есть несохранённые правки). */
    if (ctx.ui && ctx.ui_ready) {
        (void)app_audio_ui_sync(&ctx, 0);
        if (!ctx.settings.disabled && ctx.settings.audio.dirty) {
            char aerr[160];
            aerr[0] = '\0';
            if (app_audio_save(&ctx.settings.audio, aerr, sizeof(aerr)) != 0)
                printf("mt_app: AUDIO_SAVE_ERR err=%s\n", aerr[0] ? aerr : "write error");
        }
        if (!ctx.settings.disabled && app_esc_settings_is_dirty(&ctx.settings.esc)) {
            char eerr[160];
            eerr[0] = '\0';
            if (app_esc_settings_save(&ctx.settings.esc, eerr, sizeof(eerr)) != 0)
                printf("mt_app: ESC_SETTINGS_SAVE_ERR err=%s\n", eerr[0] ? eerr : "write error");
        }
    }
    if (ctx.ui)
        ui_destroy(ctx.ui);
    app_ui_assets_release(&ctx.assets);
    if (ctx.flog.flight_open)
        (void)app_flight_log_end_active(&ctx, "exit", 0);
    app_flight_log_close(&ctx.flog);
    if (ctx.sim.fc)
        fc_destroy(ctx.sim.fc);
    if (ctx.sim.world)
        cp_destroy(ctx.sim.world);
    if (ctx.level)
        rr_level_free(ctx.level);
    free(ctx.level_bytes);
    return rc;
}

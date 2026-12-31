/* ui_ext.h — T-102: приватный (не публичный mt_api) канал mt_app -> ui_layer
 * для состояния горячего подключения Betaflight Configurator (PP5, Q9).
 * Публичный контракт include/mt_api/ui_layer.h не изменяется. */
#ifndef UI_EXT_H
#define UI_EXT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ui_ctx;
struct ui_state;

/* Коды ошибок моста для строки статуса (ui_ctx.bf_bridge_error). */
#define UI_BF_ERR_NONE 0u
#define UI_BF_ERR_PORT_BUSY 1u
#define UI_BF_ERR_GENERAL 2u

/* Локальное уведомление (тост на UI_TOAST_TICKS) о действии/ошибке. */
typedef enum {
    UI_BF_NOTICE_NONE = 0,
    UI_BF_NOTICE_STARTED = 1,
    UI_BF_NOTICE_STOPPED = 2,
    UI_BF_NOTICE_ERR_BUSY = 3,
    UI_BF_NOTICE_ERR_START = 4,
    UI_BF_NOTICE_ERR_UNAVAILABLE = 5
} ui_bf_notice;

/* Обновляет состояние моста на экране настроек «Дрон/VTX». notice != NONE
 * показывает уведомление на UI_TOAST_TICKS; port=0 сохраняет прежний/5761. */
void ui_bf_bridge_set_state(struct ui_ctx *ctx, uint8_t available, uint8_t running,
                            uint8_t error_code, uint16_t port, uint8_t notice);

/* T-144: статус калибровки активного HID-устройства (приватный канал app->UI,
 * не входит в ui_state_hash). */
#define UI_CAL_STATE_EXEMPT 0u   /* клавиатура/виртуальный/тест — не требуется */
#define UI_CAL_STATE_OK 1u       /* калибровка активного пульта валидна */
#define UI_CAL_STATE_REQUIRED 2u /* требуется калибровка, управление заблокировано */
#define UI_CAL_STATE_SHARED 3u   /* калибровка ok, но общая запись fallback */

void ui_cal_state_set(struct ui_ctx *ctx, uint8_t state, uint8_t center_warn, uint8_t shared,
                      const char *device_label, const char *device_key);

/* T-145: статус подключения HID-пульта (hot-plug) и баннер безопасного режима
 * (приватный канал app->UI, не входит в ui_state_hash). */
#define UI_HID_LINK_NONE 0u         /* не управляется/обычный режим без баннера */
#define UI_HID_LINK_CONNECTED 1u    /* пульт подключён и принимает ввод */
#define UI_HID_LINK_FALLBACK 2u     /* пульт отключён -> авто-клавиатура (safe) */
#define UI_HID_LINK_DISCONNECTED 3u /* пульт отключён/ожидание (RC нейтраль) */
#define UI_HID_LINK_BLOCKED 4u      /* неоткалиброванный пульт -> блокировка */

void ui_hid_link_set(struct ui_ctx *ctx, uint8_t state, const char *label);

/* T-150: имя активного hot-plug-устройства из единого источника приложения
 * (независимое перечисление с fallback в UI не используется). */
void ui_hid_device_name_set(struct ui_ctx *ctx, const char *name);

/* T-150: уведомление авто-калибровки при заблокированном старте/возобновлении
 * (приватный канал app->UI, не входит в ui_state_hash). */
#define UI_CAL_NOTICE_NONE 0u
#define UI_CAL_NOTICE_CANCELLED 1u
#define UI_CAL_NOTICE_FAILED 2u
void ui_cal_notice_set(struct ui_ctx *ctx, uint8_t kind);
/* Сброс активного состояния мастера калибровки (без запроса сохранения/отмены);
 * приложение само переводит экран на LEVELS при отмене/ошибке авто-калибровки. */
void ui_calibration_reset(struct ui_ctx *ctx);

/* T-149: реальный прогресс загрузки уровня (приватный канал app->UI,
 * не входит в ui_state_hash). Этапы упорядочены по ходу загрузки. */
#define UI_LOAD_STAGE_READ 0u    /* чтение .mtlvl */
#define UI_LOAD_STAGE_PARSE 1u   /* разбор геометрии/секций */
#define UI_LOAD_STAGE_UPLOAD 2u  /* загрузка мешей/текстур на GPU */
#define UI_LOAD_STAGE_PRESET 3u  /* пресет, video_link, спавн */
#define UI_LOAD_STAGE_PHYSICS 4u /* мир, коллайдеры, FC */
#define UI_LOAD_STAGE_REBIND 5u  /* сборка сцены/камеры */
#define UI_LOAD_STAGE_READY 6u   /* готово, 100% */
#define UI_LOAD_STAGE_COUNT 7u

void ui_loading_set(struct ui_ctx *ctx, uint8_t active, uint8_t percent, uint8_t stage);

/* T-159: текущие FOV (горизонтальный, град.) и угол подъёма камеры (град.)
 * для верхней плашки FLIGHT (приватный канал app->UI, не входит в ui_state_hash). */
void ui_camera_state_set(struct ui_ctx *ctx, uint8_t fov_deg, uint8_t tilt_deg);

/* T-174: динамический список уровней (метаданные из папок levels/).
 * Программа не хранит список уровней/имён хардкодом: приложение сканирует
 * каталог и передаёт сюда найденные метаданные. UI_MAX_LEVELS/UI_MAX_ROWS. */
typedef struct {
    char id[64];
    char name[160];
    char description[512];
    char name_ru[160];
    char name_en[160];
    char description_ru[512];
    char description_en[512];
    char mode[40];
    uint8_t difficulty;
    uint8_t reserved[3];
} ui_level_desc;

void ui_levels_set(struct ui_ctx *ctx, const ui_level_desc *levels, uint32_t count);
uint32_t ui_levels_count(const struct ui_ctx *ctx);
const ui_level_desc *ui_levels_get(const struct ui_ctx *ctx, uint32_t index);
const char *ui_levels_name(const struct ui_ctx *ctx, uint32_t index);

/* T-206: динамический список пресетов дрона из presets/ (аналог уровней).
 * Если ui_presets_set не вызывался, UI сохраняет legacy-список из 3 пресетов
 * (3"/5" freestyle/7" longrange) для обратной совместимости unit-тестов. */
#define UI_EXT_MAX_PRESETS 32
typedef struct {
    char id[64];
    char name[160];
    char subtitle[192];
    char meta_ru[160];
    char meta_en[160];
    uint16_t auw_g;
    uint8_t tx_power_dbm;
    uint8_t reserved[3];
} ui_preset_desc;

void ui_presets_set(struct ui_ctx *ctx, const ui_preset_desc *presets, uint32_t count);
uint32_t ui_presets_count(const struct ui_ctx *ctx);
const ui_preset_desc *ui_presets_get(const struct ui_ctx *ctx, uint32_t index);
const char *ui_presets_name(const struct ui_ctx *ctx, uint32_t index);

/* T-250: приватный доступ web-рантайма к текущим UI-настройкам и прямой
 * инъекции указателя (без изменения публичного include/mt_api/ui_layer.h). */
void ui_settings_get(const struct ui_ctx *ctx, void *out_ui_settings);
void ui_pointer_input(struct ui_ctx *ctx, void *st, const void *pointer, uint64_t tick);
int ui_control_screen_get(const struct ui_ctx *ctx);

#ifdef __cplusplus
}
#endif

#endif /* UI_EXT_H */

/* SPDX-License-Identifier: GPL-3.0-or-later */
/* fc_sitl_ext.h — T-147: приватные точки расширения fc_sitl для mt_app.
 *
 * 1) fc_msp_service() — фоновая обработка MSP/CLI в Betaflight host-HAL без
 *    тика симуляции (когда окно/симуляция на паузе, неактивны или свёрнуты):
 *    TCP-мост должен отвечать Configurator'у независимо от рендера и фокуса.
 * 2) fc_nvm_backend / fc_nvm_set_backend() — хранилище NVM BF Configurator
 *    (сериализованный снимок PG-реестра). Без зарегистрированного backend'а
 *    fc_sitl держит снимок в памяти процесса (переживает fc_reset/reboot, но
 *    не перезапуск приложения); mt_app регистрирует файловый backend в
 *    workspace (settings_bf_nvm.bin рядом с settings_ui.json).
 *
 * Заголовок приватный (src/fc_sitl/bf_host), входят только наши модули;
 * публичный контракт include/mt_api/fc_sitl.h не меняется.
 */
#ifndef FC_SITL_EXT_H
#define FC_SITL_EXT_H

#include <stddef.h>
#include <stdint.h>

#include "bf_host.h"

#ifdef __cplusplus
extern "C" {
#endif

struct fc_ctx;

/* Обслуживает VCP MSP/CLI (аналог TASK_SERIAL) один шаг без fc_step().
 * Возвращает 1, если после обслуживания FC запросил reboot (CLI save /
 * MSP reboot), иначе 0. */
int fc_msp_service(struct fc_ctx *fc);

/* T-152/T-201/T-202/T-212: физический автореспавн (cb_respawn) — телепорт
 * позы/скоростей без перезагрузки FC. Выполняет force disarm (идемпотентно):
 * снимает ARM (armed/was_armed=0, ARMED-бит статуса снят, моторы/DShot=0),
 * ставит arm_lock=1 до явного AUX low (новый ARM — только по AUX low->high),
 * сбрасывает полное переходное состояние PID/фильтров/RC-smoothing/FF/
 * throttle/AG/TPA и latch GYRO_OVERFLOW; Betaflight дополнительно сбрасывает
 * AHRS/Mahony integral, gyro state и RC-smoothing.
 * MSP-мост не разрывается. Возвращает 1, если сброс выполнен. */
int fc_on_respawn(struct fc_ctx *fc);

/* T-212: приватный force disarm (crash/restart) — та же семантика, что
 * fc_on_respawn, без привязки к respawn (доступен сразу после fc_create).
 * Публичный ABI include/mt_api/fc_sitl.h не меняется. Возвращает 1, если FC
 * обработан. */
int fc_force_disarm(struct fc_ctx *fc);

typedef struct {
    void *user;
    /* Прочитать сохранённый снимок NVM: 1 — прочитано, 0 — нет данных,
     * <0 — ошибка. */
    int (*load)(void *user, uint8_t *out, size_t cap, size_t *out_len);
    /* Записать снимок NVM: 0 — успех, <0 — ошибка. */
    int (*store)(void *user, const uint8_t *data, size_t len);
    /* T-164: отдельное хранилище NVM MAX7456 (шрифт OSD, 13824 Б):
     * Configurator загружает глифы без MSP_EEPROM_WRITE, поэтому шрифт
     * сохраняется отдельно от PG-снимка. Необязательные колбэки (NULL —
     * только память процесса). */
    int (*load_osd)(void *user, uint8_t *out, size_t cap, size_t *out_len);
    int (*store_osd)(void *user, const uint8_t *data, size_t len);
} fc_nvm_backend;

/* Регистрирует backend хранилища (NULL или пустые колбэки — только память
 * процесса). Вызывать до fc_create(). */
void fc_nvm_set_backend(const fc_nvm_backend *be);

/* Доступ к NVM снимку для host-HAL (реализация в fc_betaflight.c). */
int fc_nvm_load(uint8_t *out, size_t cap, size_t *out_len);
int fc_nvm_store(const uint8_t *data, size_t len);

/* T-164: NVM MAX7456 (шрифт OSD) — снимок/восстановление. */
int fc_nvm_load_osd(uint8_t *out, size_t cap, size_t *out_len);
int fc_nvm_store_osd(const uint8_t *data, size_t len);

/* T-164: обновить RC-вход FC без полётного тика/физики (MSP_RC в фоне,
 * меню и паузе). Для Betaflight — bf_host_rc_service. */
int fc_service_rc(struct fc_ctx *fc);

/* T-218/ADR-047: приватные хуки per-drone профиля управления (allowlist ADR-047).
 * fc_control_read: снять allowlist-поля из реальных PG; 0 ok.
 * fc_control_apply: записать allowlist в PG + переинициализация без reboot;
 *   0 ok, -1 invalid, -2 ARM/полёт.
 * fc_control_save_nvm: сохранить PG в общий EEPROM/NVM без reboot; 0 ok, <0 ошибка.
 * fc_control_is_armed: 1 если FC в ARM/полёте. */
int fc_control_read(struct fc_ctx *fc, bf_host_parity_cfg *out);
int fc_control_apply(struct fc_ctx *fc, const bf_host_parity_cfg *p);
int fc_control_save_nvm(struct fc_ctx *fc);
int fc_control_is_armed(struct fc_ctx *fc);
/* T-218 тестовый хук: следующая fc_control_apply вернёт 0 без записи (для проверки
 * readback-отката); автоматически сбрасывается. */
void fc_control_test_fail_apply(int enable);

#ifdef __cplusplus
}
#endif

#endif /* FC_SITL_EXT_H */

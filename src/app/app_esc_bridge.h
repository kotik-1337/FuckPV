/* SPDX-License-Identifier: GPL-3.0-or-later */
/* app_esc_bridge.h — T-004-esc_simulation_bluejay: TCP-мост к виртуальным
 * ESC Bluejay (127.0.0.1:5762) по образцу app_bf_bridge.
 *
 * После подключения клиент шлёт MSP v1 запрос MSP_SET_PASSTHROUGH (245,
 * пустой payload: 24 4D 3C 00 F5 F5), мост отвечает 1 байтом count=4
 * (24 4D 3E 01 F5 04 F0) и переводит поток на кадры 4-way 0x2F/0x2E в
 * esc_4way_engine. Команда InterfaceExit (0x34) возвращает мост к ожиданию
 * MSP; обрыв клиента сбрасывает сеанс (выбранный ESC, буферы, ожидание MSP).
 *
 * Транспорт — существующий fc_transport_tcp_server (127.0.0.1; порт 0 —
 * эфемерный для тестов), сессионный слой — fc_bridge_io (колбэки).
 * В WASM (__EMSCRIPTEN__) мост недоступен: available()=0, start() возвращает
 * ошибку UNAVAILABLE. Трафик моста не входит в хеши состояния симуляции.
 */
#ifndef APP_ESC_BRIDGE_H
#define APP_ESC_BRIDGE_H

#include <stdint.h>

#include "esc_4way_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

#define APP_ESC_BRIDGE_DEFAULT_PORT 5762u
#define APP_ESC_BRIDGE_HOST "127.0.0.1"
#define APP_ESC_BRIDGE_MSP_SET_PASSTHROUGH 245u

/* Биты событий app_esc_bridge_service() (совпадают с FC_IO_EV_*). */
#define APP_ESC_BRIDGE_EV_CONNECTED 1
#define APP_ESC_BRIDGE_EV_DISCONNECTED 2
#define APP_ESC_BRIDGE_EV_DATA 4
#define APP_ESC_BRIDGE_EV_ERROR 8

typedef enum {
    APP_ESC_BRIDGE_UNAVAILABLE = 0,
    APP_ESC_BRIDGE_STOPPED = 1,
    APP_ESC_BRIDGE_RUNNING = 2,
    APP_ESC_BRIDGE_ERROR = 3
} app_esc_bridge_state;

typedef enum {
    APP_ESC_BRIDGE_ERR_NONE = 0,
    APP_ESC_BRIDGE_ERR_UNAVAILABLE = 1,
    APP_ESC_BRIDGE_ERR_ALREADY = 2,
    APP_ESC_BRIDGE_ERR_PORT_BUSY = 3,
    APP_ESC_BRIDGE_ERR_START = 4,
    APP_ESC_BRIDGE_ERR_TRANSPORT = 5
} app_esc_bridge_err;

typedef struct {
    uint8_t state; /* app_esc_bridge_state */
    uint8_t available;
    uint8_t running;
    uint8_t error; /* app_esc_bridge_err */
    uint8_t client_connected;
    uint8_t session_4way; /* 1 — после MSP_SET_PASSTHROUGH активен 4-way */
    uint16_t configured_port;
    uint16_t bound_port;
    uint32_t starts;
    uint32_t stops;
    uint32_t errors;
    uint32_t clients;
    uint32_t msp_frames;      /* валидные MSP v1 запросы клиента */
    uint32_t passthroughs;    /* MSP_SET_PASSTHROUGH (пустой payload) → 4-way */
    uint32_t interface_exits; /* cmd_InterfaceExit (0x34) */
    uint32_t frames_4way;     /* успешно разобранные 4-way кадры (движок) */
    uint32_t crc_errors;      /* кадры 4-way с неверным CRC (движок) */
    uint32_t rx_bytes;
    uint32_t tx_bytes;
    char last_event[64]; /* краткий лог последнего события (для печати T-005) */
    char detail[128];    /* детали ошибки/старта */
} app_esc_bridge_info;

typedef struct app_esc_bridge app_esc_bridge;

/* Создаёт контроллер моста (TCP-сервер поднимается в start()).
 * port=0 — эфемерный порт (для тестов), иначе 1..65535. */
app_esc_bridge *app_esc_bridge_create(uint16_t port);
void app_esc_bridge_destroy(app_esc_bridge *b);

int app_esc_bridge_available(const app_esc_bridge *b);
int app_esc_bridge_is_running(const app_esc_bridge *b);

/* Запуск моста к движку engine (настройки/EEPROM уже в движке).
 * 0 — запущен (out_port — фактический порт); -1 — неверные аргументы;
 * -2 — уже запущен; -3 — ошибка (порт занят/сбой старта/недоступно). */
int app_esc_bridge_start(app_esc_bridge *b, esc_4way_engine *engine, uint16_t *out_port);

/* Остановка моста (0 — остановлен; -1 — не был запущен). */
int app_esc_bridge_stop(app_esc_bridge *b);

/* Неблокирующее обслуживание транспорта (вызывать каждый кадр, вне 8-кГц
 * тика). Возвращает битовую маску APP_ESC_BRIDGE_EV_* (0 — нет событий). */
int app_esc_bridge_service(app_esc_bridge *b);

void app_esc_bridge_get_info(const app_esc_bridge *b, app_esc_bridge_info *out);
const char *app_esc_bridge_state_name(app_esc_bridge_state s);
const char *app_esc_bridge_error_name(app_esc_bridge_err e);

#ifdef __cplusplus
}
#endif

#endif /* APP_ESC_BRIDGE_H */

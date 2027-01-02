/* SPDX-License-Identifier: GPL-3.0-or-later */
/* esc_4way_engine.h — T-004-esc_simulation_bluejay: transport-independent
 * движок 4 виртуальных ESC Bluejay v0.21 (EEPROM layout 208) по протоколу
 * 4-way (BLHeli_S/BLHeli bootloader поверх serial/TCP).
 *
 * Чистый C17: без ОС, времени, rand и динамической памяти в обработке;
 * полностью детерминирован. Движок не знает о TCP/UI и пригоден для
 * встроенного редактора (T-005), TCP-моста app_esc_bridge и будущего
 * passthrough внутри SITL.
 *
 * Протокол кадров (serial_4way.c / FourWay.js):
 *   запрос: 0x2F CMD ADDR_H ADDR_L LEN PAYLOAD[LEN] CRC_Hi CRC_Lo
 *   ответ:  0x2E CMD ADDR_H ADDR_L LEN PAYLOAD[LEN] ACK CRC_Hi CRC_Lo
 * LEN=0 означает 256 байт; CRC-16/XMODEM (poly 0x1021, init 0), в кадре
 * старший байт CRC идёт первым. CRC считается по всем байтам до CRC.
 */
#ifndef ESC_4WAY_ENGINE_H
#define ESC_4WAY_ENGINE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ESC_BLUEJAY_ESC_COUNT 4u
#define ESC_BLUEJAY_EEPROM_SIZE 255u
#define ESC_BLUEJAY_MELODY_SIZE 128u
#define ESC_BLUEJAY_LAYOUT_REVISION 208u
#define ESC_BLUEJAY_FW_MAIN_REVISION 0u
#define ESC_BLUEJAY_FW_SUB_REVISION 21u

/* Смещения EEPROM Bluejay v0.21 (layout 208, esc-configurator eeprom.js). */
#define ESC_BJ_OFF_MAIN_REVISION 0x00u
#define ESC_BJ_OFF_SUB_REVISION 0x01u
#define ESC_BJ_OFF_LAYOUT_REVISION 0x02u
#define ESC_BJ_OFF_P_GAIN 0x03u
#define ESC_BJ_OFF_STARTUP_POWER_MIN 0x04u
#define ESC_BJ_OFF_STARTUP_BEEP 0x05u
#define ESC_BJ_OFF_DITHERING 0x06u
#define ESC_BJ_OFF_STARTUP_POWER_MAX 0x07u
#define ESC_BJ_OFF_MOTOR_IDLE 0x08u
#define ESC_BJ_OFF_RPM_POWER_SLOPE 0x09u
#define ESC_BJ_OFF_PWM_FREQUENCY 0x0Au
#define ESC_BJ_OFF_MOTOR_DIRECTION 0x0Bu
#define ESC_BJ_OFF_INPUT_POLARITY 0x0Cu
#define ESC_BJ_OFF_MODE 0x0Du
#define ESC_BJ_OFF_TX_PROGRAM 0x0Fu
#define ESC_BJ_OFF_BRAKING_STRENGTH 0x10u
#define ESC_BJ_OFF_COMMUTATION_TIMING 0x15u
#define ESC_BJ_OFF_BEEP_STRENGTH 0x1Bu
#define ESC_BJ_OFF_BEACON_STRENGTH 0x1Cu
#define ESC_BJ_OFF_BEACON_DELAY 0x1Du
#define ESC_BJ_OFF_DEMAG_COMPENSATION 0x1Fu
#define ESC_BJ_OFF_TEMPERATURE_PROTECTION 0x23u
#define ESC_BJ_OFF_BRAKE_ON_STOP 0x27u
#define ESC_BJ_OFF_LED_CONTROL 0x28u
#define ESC_BJ_OFF_POWER_RATING 0x29u
#define ESC_BJ_OFF_SAFETY_ARM_EDT 0x2Au
#define ESC_BJ_OFF_LAYOUT_TAG 0x40u
#define ESC_BJ_OFF_MCU_TAG 0x50u
#define ESC_BJ_OFF_NAME_TAG 0x60u
#define ESC_BJ_OFF_STARTUP_MELODY 0x70u
#define ESC_BJ_OFF_MELODY_WAIT_MS 0xF0u
#define ESC_BJ_TAG_SIZE 16u

/* 4-way протокол: команды и ACK (serial_4way.c, FourWayConstants.js). */
#define ESC_4WAY_FRAME_LOCAL_ESCAPE 0x2Fu
#define ESC_4WAY_FRAME_REMOTE_ESCAPE 0x2Eu

#define ESC_4WAY_CMD_TEST_ALIVE 0x30u
#define ESC_4WAY_CMD_PROTOCOL_GET_VERSION 0x31u
#define ESC_4WAY_CMD_INTERFACE_GET_NAME 0x32u
#define ESC_4WAY_CMD_INTERFACE_GET_VERSION 0x33u
#define ESC_4WAY_CMD_INTERFACE_EXIT 0x34u
#define ESC_4WAY_CMD_DEVICE_RESET 0x35u
#define ESC_4WAY_CMD_DEVICE_INIT_FLASH 0x37u
#define ESC_4WAY_CMD_DEVICE_ERASE_ALL 0x38u
#define ESC_4WAY_CMD_DEVICE_PAGE_ERASE 0x39u
#define ESC_4WAY_CMD_DEVICE_READ 0x3Au
#define ESC_4WAY_CMD_DEVICE_WRITE 0x3Bu
#define ESC_4WAY_CMD_DEVICE_C2CK_LOW 0x3Cu
#define ESC_4WAY_CMD_DEVICE_READ_EEPROM 0x3Du
#define ESC_4WAY_CMD_DEVICE_WRITE_EEPROM 0x3Eu
#define ESC_4WAY_CMD_INTERFACE_SET_MODE 0x3Fu
#define ESC_4WAY_CMD_DEVICE_VERIFY 0x40u

#define ESC_4WAY_ACK_OK 0x00u
#define ESC_4WAY_ACK_INVALID_CMD 0x02u
#define ESC_4WAY_ACK_INVALID_CRC 0x03u
#define ESC_4WAY_ACK_VERIFY_ERROR 0x04u
#define ESC_4WAY_ACK_INVALID_CHANNEL 0x08u
#define ESC_4WAY_ACK_INVALID_PARAM 0x09u
#define ESC_4WAY_ACK_GENERAL_ERROR 0x0Fu

#define ESC_4WAY_PROTOCOL_VERSION 108u
#define ESC_4WAY_INTERFACE_VERSION_HI 0xC8u
#define ESC_4WAY_INTERFACE_VERSION_LO 0x06u
#define ESC_4WAY_INTERFACE_NAME "m4wFCIntf"

#define ESC_4WAY_SIGNATURE_EFM8BB1 0xE8B1u
#define ESC_4WAY_SIGNATURE_EFM8BB2 0xE8B2u
#define ESC_4WAY_INTERFACE_MODE_SILBLB 1u

/* Флеш-область EFM8BB1/BB2: 16 страниц по 512 Б, EEPROM в странице 0x0D. */
#define ESC_4WAY_EEPROM_BASE 0x1A00u
#define ESC_4WAY_EEPROM_BYTES 0xFFu
#define ESC_4WAY_PAGE_SIZE 512u
#define ESC_4WAY_EEPROM_PAGE 0x0Du
#define ESC_4WAY_FLASH_PAGES 16u

#define ESC_4WAY_ENGINE_RX_CAP 263u /* 5 + 256 + 2 */
#define ESC_4WAY_ENGINE_MAX_REPLY 264u
#define ESC_4WAY_ENGINE_TX_CAP 1024u

/* Настройки Bluejay v0.21 (сырые значения EEPROM layout 208). */
typedef struct {
    uint8_t pwm_khz_variant;                         /* вариант прошивки 24/48/96 (0x0A) */
    uint8_t startup_power_min;                       /* 0..255, дефолт 21 (0x04) */
    uint8_t startup_power_max;                       /* 0..80 (кламп), дефолт 5 (0x07) */
    uint8_t commutation_timing;                      /* 1..5, дефолт 4 (0x15) */
    uint8_t demag_compensation;                      /* 1..3, дефолт 2 (0x1F) */
    uint8_t direction;                               /* 1..4, дефолт 1 (0x0B) */
    uint8_t rpm_power_slope;                         /* 0..13, дефолт 9 (0x09) */
    uint8_t braking_strength;                        /* 0..255, дефолт 255 (0x10) */
    uint8_t brake_on_stop;                           /* 0/1, дефолт 0 (0x27) */
    uint8_t temperature_protection;                  /* 0..7, дефолт 0 (0x23) */
    uint8_t beep_strength;                           /* 0..255, дефолт 40 (0x1B) */
    uint8_t beacon_strength;                         /* 0..255, дефолт 80 (0x1C) */
    uint8_t beacon_delay;                            /* 1..5, дефолт 4 (0x1D) */
    uint8_t power_rating;                            /* 1/2, дефолт 2 (0x29) */
    uint8_t safety_arm_edt;                          /* 0/1, дефолт 0 (0x2A) */
    uint8_t led_control;                             /* 0..63, дефолт 0 (0x28) */
    uint8_t startup_beep;                            /* 0/1, дефолт 1 (0x05) */
    uint8_t startup_melody[ESC_BLUEJAY_MELODY_SIZE]; /* 0x70..0xEF */
    uint16_t startup_melody_wait_ms;                 /* 0xF0..0xF1, LE */
} esc_bluejay_settings;

/* Состояние движка: 4 виртуальных ESC + парсер 4-way + очередь ответов. */
typedef struct {
    uint8_t esc_count; /* 0..4 */
    uint8_t selected_esc;
    uint8_t device_connected; /* DeviceInfo валиден после DeviceInitFlash */
    uint8_t interface_mode;   /* 1 = SiLBLB */
    uint8_t initialized[ESC_BLUEJAY_ESC_COUNT];
    uint8_t exit_pending; /* InterfaceExit обработан, ждёт take_exit */
    uint16_t signature[ESC_BLUEJAY_ESC_COUNT];
    uint8_t eeprom[ESC_BLUEJAY_ESC_COUNT][ESC_BLUEJAY_EEPROM_SIZE];
    uint8_t rx_buf[ESC_4WAY_ENGINE_RX_CAP];
    size_t rx_len;
    uint8_t tx_buf[ESC_4WAY_ENGINE_TX_CAP];
    size_t tx_len;
    uint32_t frames_ok;
    uint32_t frames_crc_errors;
    uint32_t frames_other;
    uint32_t exits;
} esc_4way_engine;

/* CRC-16/XMODEM (poly 0x1021, init 0). */
uint16_t esc_4way_crc16_update(uint16_t crc, uint8_t byte);
uint16_t esc_4way_crc16(const uint8_t *data, size_t len);

/* Дефолты Bluejay v0.21 (21/5/4/2/1/9/255/0/0/40/80/4/2/0/0, мелодия 7 нот). */
void esc_bluejay_settings_defaults(esc_bluejay_settings *out);

/* Приводит поля к допустимым диапазонам (startup_power_max <= 80,
 * rpm_power_slope <= 13, enum'ы и т.п.). Возвращает число исправленных полей. */
int esc_bluejay_clamp_settings(esc_bluejay_settings *s);

/* Строит виртуальный EEPROM (255 Б, layout 208) из настроек. Заполняет
 * ревизии, LAYOUT/MCU/NAME (BB2: #BLHELI$EFM8B21#), мелодию и резерв 0xFF.
 * Не меняет исходную структуру; значения клампятся во временной копии. */
void esc_bluejay_build_eeprom(const esc_bluejay_settings *s, uint8_t out[ESC_BLUEJAY_EEPROM_SIZE]);

/* Разбирает EEPROM layout 208 в настройки. Возвращает:
 *   1 — layout 208 распознан, поля заполнены (значения клампнуты);
 *   0 — ревизия/раскладка неизвестна (out получает дефолты, байты не портятся);
 *  -1 — неверные аргументы. */
int esc_bluejay_parse_eeprom(const uint8_t bytes[ESC_BLUEJAY_EEPROM_SIZE],
                             esc_bluejay_settings *out);

/* Инициализация движка. sets — массив настроек для ESC 0..esc_count-1
 * (NULL — дефолты Bluejay для всех); esc_count зажимается в 0..4. */
void esc_engine_init(esc_4way_engine *e, const esc_bluejay_settings *sets, uint8_t esc_count);

/* Сброс сеанса 4-way (disconnect/TCP): выбранный ESC, парсер и очередь
 * ответов очищаются; EEPROM и счётчики сохраняются. */
void esc_engine_reset_session(esc_4way_engine *e);

uint8_t esc_engine_esc_count(const esc_4way_engine *e);

/* Сигнатура MCU для ESC (0xE8B2 EFM8BB21 по умолчанию, 0xE8B1 — BB1).
 * Обновляет MCU-тег в EEPROM. Возвращает 1 при успехе, -1 при ошибке. */
int esc_engine_set_signature(esc_4way_engine *e, uint8_t index, uint16_t signature);
uint16_t esc_engine_signature(const esc_4way_engine *e, uint8_t index);

/* Настройки/EEPROM по индексу ESC (для T-001/T-005).
 * set_settings строит EEPROM заново (с MCU-тегом по сигнатуре);
 * get_settings разбирает текущий EEPROM (1 — layout 208, 0 — неизвестная
 * ревизия с дефолтами, -1 — ошибка аргументов). set_eeprom копирует 255 Б
 * как есть. Возврат: 1 — успех, -1 — неверный индекс/аргументы. */
int esc_engine_set_settings(esc_4way_engine *e, uint8_t index,
                            const esc_bluejay_settings *settings);
int esc_engine_get_settings(const esc_4way_engine *e, uint8_t index, esc_bluejay_settings *out);
int esc_engine_set_eeprom(esc_4way_engine *e, uint8_t index,
                          const uint8_t bytes[ESC_BLUEJAY_EEPROM_SIZE]);
int esc_engine_get_eeprom(const esc_4way_engine *e, uint8_t index,
                          uint8_t out[ESC_BLUEJAY_EEPROM_SIZE]);

/* Байтовый ввод/вывод. esc_engine_rx подаёт байты в парсер и возвращает
 * число принятых байт (0..len). Ответы копятся во внутренней очереди и
 * забираются esc_engine_poll(); при заполнении очереди ввод частично не
 * принимается (backpressure, без блокировок). После кадра InterfaceExit rx
 * останавливается сразу после его последнего байта (остаток входного
 * буфера отдаётся вызывающему — например, мосту для возврата к MSP). */
size_t esc_engine_rx(esc_4way_engine *e, const uint8_t *data, size_t len);
size_t esc_engine_poll(esc_4way_engine *e, uint8_t *out, size_t cap);

/* Удобная обёртка для тестов/простых клиентов: подаёт data и забирает
 * ответы в out; возвращает число записанных в out байт. Если out не
 * вмещает все ответы, остаток остаётся в очереди (см. esc_engine_poll). */
size_t esc_engine_exchange(esc_4way_engine *e, const uint8_t *data, size_t len, uint8_t *out,
                           size_t out_cap);

/* Возвращает 1 (и сбрасывает флаг), если с прошлого вызова был обработан
 * InterfaceExit (0x34) — мост переключает поток обратно на ожидание MSP. */
int esc_engine_take_exit(esc_4way_engine *e);

#ifdef __cplusplus
}
#endif

#endif /* ESC_4WAY_ENGINE_H */

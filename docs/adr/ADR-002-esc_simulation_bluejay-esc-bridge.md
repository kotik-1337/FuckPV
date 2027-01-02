# ADR-002 — Подключение к ESC (Bluejay): движок 4-way, TCP-мост и встроенный редактор (сценарий C)

**Дата:** 2027-01-02. **Статус:** принято оркестратором ветки `esc_simulation_bluejay`.
**Задача:** PO, 2027-01-02: «можно подключиться к ESC (возможно через BF passthrough), TCP или COM-порт — выясни возможность и реализуй лучший сценарий; в настройках UI если нужно добавь открытие моста рядом с BF Configurator»; основа — `docs/current_research/18_esc_passthrough-esc_simulation_bluejay/report.md`.
**Зона:** `src/app/` (новый `esc_4way_engine`, `app_esc_bridge`, `app_esc_settings`), `src/ui/`, `src/app/mt_app.c`, `tests/`, `docs/`.

## Контекст

1. Реальный браузерный `esc-configurator.com` (v0.32.1) подключается к ESC только через Web Serial/WebUSB (COM/serial-порт); TCP/WebSocket-режима у него нет. «Betaflight passthrough» — это не транспорт, а команда `MSP_SET_PASSTHROUGH` (245) по serial, после которой поток переходит на кадры 4-way `0x2F/0x2E` с CRC-16/XMODEM.
2. В Betaflight 4.5.1 (SITL) 4-way выключен (`target/SITL/target.h`, `common_post.h`), `MSP_SET_PASSTHROUGH` отвечает `0`; включение требует инвазивных патчей BF и неблокирующего переписывания blocking `esc4wayProcess`.
3. Виртуальный COM-порт на Windows требует стороннего kernel-драйвера (com0com и т.п.) — внешняя зависимость, запрещённая без ADR; в WASM/web COM/сеть недоступны.
4. В приложении уже есть TCP-мост Betaflight Configurator (`app_bf_bridge`, `127.0.0.1:5761`) и кнопка на вкладке «Дрон/VTX» — образец для нового моста/UI.

## Решение

Принят **сценарий C** (встроенный редактор + transport-independent движок + опциональный TCP-фасад), как дающий пользовательскую цель в MVP на всех платформах без внешних зависимостей:

1. **`esc_4way_engine`** — чистый C, без ОС/аллокаций в шаге: 4 виртуальных ESC (сигнатуры EFM8BB21 0xE8B2 / EFM8BB1 0xE8B1, mode 1 = SiLBLB), виртуальный EEPROM Bluejay layout 208 (0xFF байт по адресу 0x1A00 для BB1/BB2), приём/ответ кадров 4-way (`0x2F`/`0x2E`, CRC-16/XMODEM), команды 0x30–0x3F (`DeviceInitFlash`, `DeviceRead`, `DeviceWrite`, `PageErase`, `DeviceReset`, `InterfaceExit`, ACK-коды), сериализация/десериализация полей JSON ↔ EEPROM. Прошивка (read/write flash firmware) в MVP не поддерживается.
2. **`app_esc_settings`** — JSON-канон настроек ESC (`settings_esc.json` v1, web `fuckpv.esc.v1`), см. ADR-001; виртуальный EEPROM — производное от JSON, `pt_esc_desc`/модель — производное от JSON.
3. **`app_esc_bridge`** — TCP-сервер `127.0.0.1:5762` (отдельный от 5761, чтобы BF Configurator и ESC-мост работали одновременно; CLI `--esc-bridge-port`, 0 — эфемерный для тестов; в WASM `available=0`): при подключении ждёт MSP-пакет `MSP_SET_PASSTHROUGH` (245, пустой payload) → отвечает 1 байт `4` → дальше поток идёт в `esc_4way_engine`; `InterfaceExit` возвращает к ожиданию MSP; disconnect сбрасывает сеанс. Логи `ESC_BRIDGE_START/CLIENT/STOP/ERROR`, сервис вне 8-кГц тика, трафик не входит в `ui_state_hash`/`fc_state_hash`.
4. **UI** — вкладка «Дрон/VTX»: строка 9 «ESC (Bluejay)» рядом с Betaflight Configurator (строка 8), встроенный редактор 4 ESC (выбор ESC, ключевые поля Bluejay, сохранение/сброс, dirty), статус/уведомления/порт 5762; тексты RU/EN; приватное состояние без изменения `include/mt_api/ui_layer.h`.
5. **Честное ограничение:** браузерный `esc-configurator.com` по TCP не подключается (ему нужен COM/PTY); в UI-подсказке и документации это фиксируется. Этап 2 (сценарий D: 4-way внутри Betaflight SITL / serial-COM/PTY-мост) — только по отдельному решению PO/ADR; COM-драйверы без ADR не добавляются.

## Последствия

- Закрывает требование «подключиться к ESC» в объёме MVP: настройки читаются/пишутся через 4-way протокол (TCP 5762) и встроенный редактор; байтовый протокол совместим с будущим D-этапом.
- Пользователь получает понятное сообщение об ограничении внешнего браузерного конфигуратора.
- Риск: при будущем D потребуются патчи Betaflight SITL и неблокирующий state machine — вынесено за MVP.

## Источники

`docs/current_research/18_esc_passthrough-esc_simulation_bluejay/report.md`; `docs/current_research/17_bluejay_firmware-esc_simulation_bluejay/report.md`; `third_party/betaflight` 4.5.1 (`src/main/io/serial_4way.c`, `msp/msp.c`).

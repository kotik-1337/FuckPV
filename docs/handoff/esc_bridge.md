# Handoff: ESC Bluejay 4-way движок и TCP-мост (`esc_4way_engine`, `app_esc_bridge`)

**Задача:** T-004-esc_simulation_bluejay (ветка `esc_simulation_bluejay`).
**Дата:** 2027-01-02. **Зона:** `src/app/`, `tests/unit/`, `docs/handoff/`.
**Основа:** ADR-001, ADR-002, RESEARCH-002 §4.4–4.6/§5/§6/§8/§10, RESEARCH-001 §4.2–4.3/§6.1–6.2.

## Что сделано

1. **`src/app/esc_4way_engine.c/.h`** — транспортно-независимый чистый C-движок
   4 виртуальных ESC Bluejay v0.21:
   - POD `esc_bluejay_settings` (все поля/дефолты/диапазоны ADR-001, мелодия
     128 Б + `startup_melody_wait_ms`); `esc_bluejay_settings_defaults`,
     `esc_bluejay_clamp_settings`, `esc_bluejay_build_eeprom` (layout 208,
     255 Б), `esc_bluejay_parse_eeprom` (1 — layout 208, 0 — неизвестная
     ревизия → дефолты, -1 — ошибка);
   - EEPROM layout 208: ревизии 0/21/208, `0x55 0xAA` в `MODE`, LAYOUT
     `#G_H_30#`, MCU `#BLHELI$EFM8B21#` (для сигнатуры BB1 `0xE8B1` —
     `#BLHELI$EFM8B11#`), NAME `Bluejay (.1 RC1)`, мелодия по умолчанию
     (27 Б) + `0xFF`, резерв `0xFF`;
   - состояние 4 ESC: `esc_count`, `signature[4]` (по умолчанию `0xE8B2`),
     `interface_mode = 1 (SiLBLB)`, `selected_esc`, `device_connected`,
     `initialized[4]`, EEPROM `4×255 Б`, парсер кадра `0x2F` (263 Б) и
     очередь ответов `0x2E` (1024 Б, backpressure без блокировок);
   - CRC-16/XMODEM (poly 0x1021, init 0; `esc_4way_crc16_update/crc16`),
     запрос `0x2F CMD ADDR_H ADDR_L LEN PAYLOAD CRC_Hi CRC_Lo`, ответ
     `0x2E CMD ADDR_H ADDR_L LEN PAYLOAD ACK CRC_Hi CRC_Lo`; `LEN=0` = 256;
   - команды: `0x30` TestAlive, `0x31` ProtocolGetVersion (108), `0x32`
     GetName (`m4wFCIntf`), `0x33` GetVersion (`0xC8 0x06`), `0x34`
     InterfaceExit, `0x35` DeviceReset, `0x37` DeviceInitFlash (DeviceInfo:
     сигнатура LE, input 0, mode 1), `0x38` EraseAll → INVALID_CMD, `0x39`
     PageErase (страница `0x0D` → EEPROM 0xFF; валидные 0..15 → OK, иначе
     INVALID_PARAM; адрес в ответе = `page << 1` как в BF), `0x3A`
     DeviceRead (EEPROM `0x1A00..0x1AFE`, вне — 0xFF; длина 0 = 256),
     `0x3B` DeviceWrite (только EEPROM-область, иначе GENERAL_ERROR), `0x3C`
     C2CK_LOW → OK, `0x3D/0x3E` Read/WriteEEProm → INVALID_CMD (SiLabs),
     `0x3F` SetMode (1 → OK, иначе INVALID_PARAM), `0x40` Verify →
     INVALID_CMD; неизвестные → INVALID_CMD (0x02); битый CRC → ACK 0x03;
     неверный канал → 0x08; общий сбой → 0x0F;
   - API настроек по индексу для T-001/T-005: `esc_engine_init`,
     `esc_engine_reset_session`, `esc_engine_esc_count`,
     `esc_engine_set_signature/esc_engine_signature`,
     `esc_engine_set_settings/esc_engine_get_settings`,
     `esc_engine_set_eeprom/esc_engine_get_eeprom`;
   - байтовый ввод/вывод: `esc_engine_rx(e, data, len)` (число принятых байт),
     `esc_engine_poll(e, out, cap)`, `esc_engine_exchange(e, in, len, out, cap)`;
     `esc_engine_take_exit(e)` — признак обработанного InterfaceExit (rx
     останавливается сразу после кадра 0x34, остаток буфера — вызывающему для
     возврата к MSP).

2. **`src/app/app_esc_bridge.c/.h`** — TCP-мост `127.0.0.1:5762` по образцу
   `app_bf_bridge` на `fc_transport_tcp_server`/`fc_bridge_io`:
   - API: `app_esc_bridge_create(port)`, `destroy`, `available`,
     `is_running`, `start(b, engine, &out_port)`, `stop(b)`, `service(b)`,
     `get_info(&info)`, `state_name`, `error_name`; состояния
     `UNAVAILABLE/STOPPED/RUNNING/ERROR`, ошибки
     `NONE/UNAVAILABLE/ALREADY/PORT_BUSY/START/TRANSPORT`; порт 0 — эфемерный;
   - сессия: подключение → ожидание MSP v1 `$M<` (`cmd=245`,
     `MSP_SET_PASSTHROUGH`, пустой payload) → ответ `24 4D 3E 01 F5 04 F0`
     (count=4) → 4-way в `esc_4way_engine`; `InterfaceExit` → ответ + возврат
     к ожиданию MSP; disconnect → `esc_engine_reset_session`; мусор/частичные
     кадры/битый CRC MSP обрабатываются без блокировок; MSP_SET_PASSTHROUGH с
     ненулевым payload → ответ count=0 и ожидание MSP продолжается;
   - `app_esc_bridge_info`: состояние/флаги, порт, `starts/stops/errors/clients`,
     `msp_frames/passthroughs/interface_exits/frames_4way/crc_errors`,
     `rx_bytes/tx_bytes`, `last_event` (для печати в `mt_app` T-005), `detail`;
   - WASM (`__EMSCRIPTEN__`): `available()=0`, состояние `UNAVAILABLE` при
     создании, `start()` → -3 + `ERR_UNAVAILABLE`.

3. Тесты:
   - `tests/unit/test_esc_4way.c` — CRC-векторы (пустой 0x0000, `"123456789"`
     0x31C3, кадры 0x6585/0xCFD4/0xA800/0x46D2), дефолты/клампы/round-trip
     EEPROM layout 208, неизвестная ревизия/мусор, команды 0x30–0x40,
     каналы 0..3 и ошибки канала, BB1-сигнатура, DeviceRead/Write/PageErase/
     Reset/Exit, LEN=0/256, частичные кадры/мусор/битый CRC, backpressure,
     детерминизм (два прогона байт-в-байт);
   - `tests/unit/test_app_esc_bridge.c` — loopback TCP: MSP passthrough →
     count=4 → DeviceInitFlash(0) → DeviceRead(0x1A00,0xFF) → NAME/поля →
     PageErase/DeviceWrite/readback → битый CRC/частичные кадры/мусор →
     InterfaceExit → повторный MSP → disconnect/reconnect (сброс сеанса) →
     stop/start, занятый порт, destroy при активном мосте; WASM-ветка
     (available=0 / UNAVAILABLE).
   - CTest-имена: `esc_4way_engine_test`, `app_esc_bridge_test` (в
     `CMakeLists.txt`; в WASM `test_app_esc_bridge` добавлен к
     `-sNODERAWSOCKETS=1`, `test_esc_4way` — к Node-флагам).

## API для T-005 (интеграция в `mt_app` / UI)

```c
#include "esc_4way_engine.h"
#include "app_esc_bridge.h"

/* Движок: 4 набора настроек (NULL — дефолты Bluejay v0.21). */
esc_4way_engine engine;
esc_bluejay_settings sets[4];
for (int i = 0; i < 4; i++) esc_bluejay_settings_defaults(&sets[i]);
esc_engine_init(&engine, sets, 4);

/* Мост на порту по умолчанию или эфемерном (0). */
app_esc_bridge *bridge = app_esc_bridge_create(APP_ESC_BRIDGE_DEFAULT_PORT);
uint16_t bound = 0;
int rc = app_esc_bridge_start(bridge, &engine, &bound);
/* rc: 0 — запущен; -1 — неверные аргументы; -2 — уже запущен;
 *     -3 — ошибка (порт занят/старт/WASM unavailable). */

/* В основном цикле (вне 8-кГц тика): */
int ev = app_esc_bridge_service(bridge);
app_esc_bridge_info info;
app_esc_bridge_get_info(bridge, &info);
/* info.bound_port, info.last_event, info.detail — для статуса/логов UI. */

app_esc_bridge_stop(bridge);
app_esc_bridge_destroy(bridge);
```

- Изменение настроек из редактора (T-005): `esc_engine_set_settings(&engine, esc_index, &s)`
  (строит EEPROM + MCU-тег по сигнатуре ESC); чтение после записи через
  протокол — `esc_engine_get_settings(&engine, esc_index, &s)` (1 — layout
  208; 0 — неизвестная ревизия/дефолты). Можно применять настройки к
  работающему движку — мост увидит их в EEPROM сразу (при следующем
  `DeviceInitFlash`/`DeviceRead`/`DeviceWrite`).
- Текущие настройки из 4-way (после сессии редактора) читаются тем же
  `esc_engine_get_settings` — это готовый мост «JSON/UI ↔ виртуальный EEPROM»
  для T-001/`app_esc_settings`.
- Сигнатуры: `esc_engine_set_signature(&engine, i, ESC_4WAY_SIGNATURE_EFM8BB1)`
  (BB1) / `ESC_4WAY_SIGNATURE_EFM8BB2` (BB2, по умолчанию).
- Для UI-логов моста использовать `info.last_event` (`ESC_BRIDGE_START`,
  `ESC_BRIDGE_CLIENT connected=1/0`, `ESC_BRIDGE_PASSTHROUGH count=4`,
  `ESC_BRIDGE_INTERFACE_EXIT`, `ESC_BRIDGE_STOP`, `ESC_BRIDGE_ERROR`).

## Ограничения и заметки

- Браузерный `esc-configurator.com` по TCP не подключается (Web Serial/COM);
  порт 5762 — для совместимых клиентов/тестов и будущего этапа D.
- Прошивка (flash firmware) не эмулируется: `DeviceRead` вне EEPROM-области
  возвращает `0xFF`, `DeviceEraseAll`/`DeviceVerify`/Read/WriteEEProm —
  `INVALID_CMD`, `PageErase` не-EEPROM страниц — no-op с `ACK_OK`.
- Ограничение: `DeviceWrite` принимает только полностью помещающуюся в
  `0x1A00..0x1AFE` запись; иначе `ACK_D_GENERAL_ERROR` без изменений.
- Детерминизм: движок не использует ОС/время/rand/malloc/libm; вся
  арифметика целочисленная. Мост использует существующий транспорт и
  `fc_bridge_io` (вне 8-кГц тика, в хеши состояния не входит).
- В WASM-сборке мост компилируется, но `available()=0`; движок доступен
  in-process для будущего встроенного редактора.
- Следующий шаг: T-005 — встроенный редактор (JSON `app_esc_settings`),
  строка 9 «ESC (Bluejay)», сервис моста в `mt_app`, e2e/UI-тесты.

## T-005 (2027-01-02): интеграция моста 4-way в `mt_app` и UI

- **`mt_app`:** `esc_4way_engine` инициализируется 4 дефолтами Bluejay v0.21, затем
  `app_esc_settings_apply_to_engine()` применяет эффективные настройки активного дрона
  (при каждом изменении/сохранении/сбросе из редактора и при `app_esc_apply_world()`).
  `app_esc_bridge` создаётся с `--esc-bridge-port` (по умолчанию 5762, 0 — эфемерный);
  `app_esc_bridge_service()` вызывается каждый кадр вне 8-кГц тика (`app_esc_bridge_poll`),
  в том числе в свёрнутом/неактивном окне и `sim_minimized`; в WASM `available=0`.
- **Логи:** `ESC_BRIDGE_START host=127.0.0.1 port=<N>`, `ESC_BRIDGE_CLIENT connected=1/0`
  (+`reason=stop`), `ESC_BRIDGE_STOP port=<N>`, `ESC_BRIDGE_ERROR reason=<name> detail=<...>`
  (`unavailable` в WASM, `port_busy` при занятом порте). Сводка `mt_app: OK` дополнена
  `esc_bridge= esc_bridge_port= esc_bridge_starts= esc_bridge_stops= esc_bridge_errors=`
  `esc_bridge_clients= esc_bridge_passthroughs= esc_bridge_frames4way=`; трафик/состояние моста
  в `ui_state_hash`/`fc_state_hash`/`cp_state_hash` не входят.
- **Управление из UI:** «Дрон/VTX» → строка 9 «ESC (Bluejay)» → редактор → строка 1
  «TCP-МОСТ 4-WAY» (ЗАПУСТИТЬ/ОСТАНОВИТЬ, приватное событие `UI_ESC_EVT_BRIDGE_TOGGLE=0x1326`).
  Во время работы моста настройки движка можно менять в редакторе — EEPROM обновляется сразу и
  виден при следующем `DeviceInitFlash`/`DeviceRead`/`DeviceWrite`.
- **Тесты:** `tests/tooling/test_mt_app.py::run_t005_esc_e2e` — сквозной loopback TCP:
  `--headless --scenario esc-bridge --esc-bridge-port 0` → `ESC_BRIDGE_START` → MSP
  `$M<` 245 → `24 4D 3E 01 F5 04 F0` → `DeviceInitFlash(0)` → `DeviceRead(0x1A00,0xFF)` →
  NAME `Bluejay`/MCU/LAYOUT/поля v0.21/мелодия → `PageErase(0x0D)` + `DeviceWrite` + readback →
  ESC1 не изменён → `InterfaceExit` → повторный MSP passthrough → disconnect/stop → сводка;
  также проверка занятого порта (`ESC_BRIDGE_ERROR reason=port_busy`).
- **Проверки (2027-01-02):** `windows-headless-nosdl` — полный default `ctest -LE slow -j 4`
  108/108 passed (1 skipped); `wasm-release` — сборка + `ctest -LE slow` 91/91 passed.

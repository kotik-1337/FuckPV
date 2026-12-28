# T-214 — Web Configurator (app.betaflight.com): Sec-WebSocket-Protocol binary

## Проблема

`app.betaflight.com` (2026.12.2) в manual connection mode открывает
`new WebSocket("ws://127.0.0.1:5761", ["binary"])`. Мост
`src/app/fc_bridge_transport.c` в `ws_handshake()` не разбирал
`Sec-WebSocket-Protocol` и не возвращал выбранный subprotocol в ответе 101,
поэтому браузер отклонял handshake (UI писал «Не удалось подключиться к
выбранному порту»).

## Исправление

- `src/app/fc_bridge_transport.c`:
  - добавлен разбор заголовка `Sec-WebSocket-Protocol` как списка токенов;
  - выбирается поддерживаемый клиентом subprotocol `binary` (первый
    поддерживаемый токен в порядке предпочтения клиента);
  - в 101-ответ добавляется ровно один заголовок
    `Sec-WebSocket-Protocol: binary` (эхо токена клиента);
  - если клиент перечислил subprotocol-токены, но ни один не поддерживается,
    handshake завершается `400 Bad Request` до апгрейда;
  - клиенты без `Sec-WebSocket-Protocol` и сырой TCP (десктопный
    Configurator) работают как раньше.
- Браузерные заголовки `Origin` и `Sec-WebSocket-Extensions` принимаются без
  изменения протокола: `Origin` не ограничивается, расширения не
  согласуются (клиент работает без сжатия), бинарные WS-фреймы и обмен MSP
  после 101 сохранены.

## Тесты

Добавлены регрессии:

- `tests/unit/test_fc_bridge_transport.c`: браузерный handshake с `Origin` и
  `Sec-WebSocket-Protocol: binary`, выбор `binary` из нескольких токенов,
  отклонение неизвестного subprotocol (`400`), отсутствие заголовка у
  клиента без subprotocol, raw TCP и framing/MSP регрессии.
- `tests/unit/test_app_bf_bridge.c`: браузерный handshake + MSP_API_VERSION
  через бинарный WS-фрейм, несколько токенов, клиент без subprotocol,
  отклонение неизвестного subprotocol, raw TCP после WebSocket.
- `tests/tooling/test_mt_app.py`: `run_bf_bridge_ws_e2e` подключается как
  браузер (`Origin` + `binary`), проверяет ровно один заголовок
  `Sec-WebSocket-Protocol: binary`, несколько токенов, `400` для
  неизвестного токена, клиента без subprotocol и переподключение.

## Проверки (Windows x64 BF, clang-cl)

- `cmake --build build/windows-clangcl` (MT_WERROR=ON) — PASS.
- `ctest --test-dir build/windows-clangcl -R "^(fc_bridge_transport_test|app_bf_bridge_test|fc_sitl_bf_bridge)$" --output-on-failure`
  — 3/3 PASS.
- `test_fc_bridge_transport.exe` — `OK (48 checks)`.
- `test_app_bf_bridge.exe` — `OK (156 checks)`.
- `test_fc_sitl_bf_bridge.exe` — `checks=119 fails=0`.
- `run_bf_bridge_ws_e2e` — `OK (31 checks)`.
- `test_mt_app.py` bf-bridge блоки (`run_bf_bridge_e2e`) — `OK (156 checks)`.
- `git diff --check` — PASS (без замечаний).
- `python scripts/check_mojibake.py --root .` — `OK (823 файлов, бинарных пропущено: 139)`.

## Сборка

`output/build/261228-225247-task-T-214-bf-web-configurator-subprotocol/windows-x64/betaflight`:
`mt_app.exe`, `mt_sim.exe`, `assets/`, `levels/`, `presets/`, `output/logs/`.
Cleanroom отсутствует (ADR-045), собран только BF backend.

## Ограничения

- Проверка в реальном браузере `app.betaflight.com` после PR — на стороне
  оркестратора/пользователя; тесты моделируют browser handshake и MSP-обмен.
- `permessage-deflate` не поддерживается (заголовок расширений не
  согласуется); `Origin` не валидируется (поведение сохранено как ранее).
- Поддерживается только subprotocol `binary`; unknown/multiple без `binary`
  отклоняются `400`.
- Собрана только Windows x64 BF; Linux/ARM64/WASM в рамках T-214 не
  собирались.
- `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, пользовательские JSON,
  `research/` и существующие `output/build/261228-*` не изменялись.

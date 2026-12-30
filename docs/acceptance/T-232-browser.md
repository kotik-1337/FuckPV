# T-232 — браузерная e2e-приёмка WASM-версии (отчёт)

**Дата:** 2026-12-31
**Ветка:** `task/T-232-browser-e2e` (база: `main` `0c37f4f`, после слияния T-229/T-230/T-231)
**Зона:** QA / Dev-G / Dev-I — `tests/e2e/`, `docs/acceptance/`
**Итог приёмки:** **FAIL** — на актуальном `main` (`0c37f4f`) браузерный WASM-бандл
не запускается в реальном браузере из-за трёх блокирующих дефектов (**D-1**, **D-2**, **D-3**).
После их локального устранения (временные диагностические правки, **не в коммите**)
сценарий полёта работает; оставшиеся находки — **D-4…D-6** (§5).

> **Область изменений ветки:** только отчёт `docs/acceptance/T-232-browser.md`,
> доказательства `docs/acceptance/t232/` и e2e-харнесс `tests/e2e/browser_e2e.js`.
> `src/`, `include/mt_api/`, `research/`, `levels/`, `web/`, `CMakeLists.txt`,
> `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не изменялись.

## 1. Что проверялось

Браузерная e2e-приёмка WASM-бандла `build/wasm-release/web-bundle` (WebGL1-рендер,
fetch `.mtlvl`, WebHID/Gamepad/клавиатура, browser storage) по сценарию T-232:

1. сборка `main`: `cmake --preset wasm-release`, `cmake --build build/wasm-release -j 4`,
   упаковка `build/wasm-release/web-bundle`, `scripts/check_web_bundle.py`;
2. реальный браузер (Chrome/Edge 110+) через локальный HTTP-сервер (не `file://`):
   загрузка → пресет → уровни `race_ring` и `bando` → полёт → пауза/выход;
3. отрисовка WebGL1-сцены (не чёрный canvas), fetch `.mtlvl`, ошибки 404/пустой/битый
   файл, ввод WebHID/Gamepad/клавиатура (что реально доступно в окружении),
   сохранение/повторное чтение настроек в `localStorage`, память/загрузка/FPS-бюджеты,
   ошибки console/network.

**Ограничение по уровням:** T-234/T-235 (доработка `race_ring`/`bando`) — `planned`,
поэтому приёмка выполнена на **текущих** уровнях `race_ring` и `bando`
(`0c37f4f`). Финальная визуальная/геймплейная приёмка уровней — T-236.

## 2. Окружение, сборка и методика

- **Стенд:** Windows 10 Enterprise LTSC 10.0.19044 x64; AMD Ryzen 5 3600 (6C/12T);
  15,9 ГБ RAM; GPU окружения — программный рендер (в headless Chrome: ANGLE Vulkan 1.3.0
  SwiftShader Device (Subzero)).
- **Инструменты:** Chrome `159.0.8154.113` (`--headless=new`, CDP), Node.js `v22.17.0`,
  Python `3.12.4`, CMake `4.5.0`, Emscripten `7.0.5`.
- **Сборка (main `0c37f4f`):**
  `cmake --preset wasm-release` → OK;
  `cmake --build build/wasm-release -j 4` → OK;
  бандл `build/wasm-release/web-bundle`: 40 файлов, 30 351 004 Б (28,94 МиБ),
  `levels_profile=safe`, было 37 файлов/27,72 МиБ в T-230 → +1,22 МиБ был добавлен
  T-231 (JS-рантайм и ассеты).
- **Бандл-гейт:** `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py --json-out
  build/wasm-release/web-bundle-report.json` → **OK** (checks=363, files=40, 28,94 МиБ,
  `levels=2 core_webgl1=True ext=[]`, wasm memory initial=64 MiB maximum=256 MiB
  shared=False).
- **Методика e2e:** добавлен zero-npm харнесс `tests/e2e/browser_e2e.js` (Node 22:
  встроенные `fetch`/`WebSocket`/`zlib`/`child_process`; новых npm-зависимостей нет):
  поднимает локальный HTTP-сервер над `web-bundle` на `127.0.0.1:<случайный порт>`
  (плюс тестовые маршруты `/__e2e__/corrupt.mtlvl`, `/__e2e__/truncated.mtlvl`,
  `/__e2e__/empty.mtlvl`), запускает установленный Chrome в `--headless=new` с CDP,
  снимает состояние приложения (`mt_web_get_status`, `mt_web_level_info`,
  `#status`/`#error`/`#log`), console/network-события, скриншоты (полная страница и
  clip canvas) и статистику пикселей canvas (доля не-чёрных, средняя яркость, число
  цветов). Запуск:
  `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle --out <dir> --timeout 60000`.
- **Диагностический прогон:** так как на `main` приложение не доходит до загрузки
  уровня, после фиксации baseline-провала были **временно** (локально, не в коммите,
  затем откачены) применены три минимальные правки к `src/platform/mt_platform.c`,
  `src/render/rr_core.c`, `src/app/mt_web_runtime.c`, бандл пересобран, харнесс прогнан
  повторно. После диагностики правки откачены (`git checkout`), бандл `main`
  пересобран, baseline-прогон повторён. Диагностические результаты помечены ниже как
  «(диагностика)» и **не** являются состоянием `main`.

Артефакты: `docs/acceptance/t232/e2e-summary.json` (сводка baseline/диагностики),
`docs/acceptance/t232/baseline-race_ring-webgl-error.png`,
`docs/acceptance/t232/diagnostic-race_ring-webgl.png`,
`docs/acceptance/t232/diagnostic-bando-webgl.png`. Полные `result.json` и скриншоты
прогонов лежат в `build/wasm-release/e2e-baseline/` и `build/wasm-release/e2e-diagnostic/`
(вне git).

## 3. Результаты baseline (main `0c37f4f`)

Харнесс: **0/13 проверок** пройдено, итог **FAIL**.

| Пункт | Ожидание | Факт (main `0c37f4f`) | Evidence |
|---|---|---|---|
| Загрузка WASM | инициализация WebGL1 | через ~317 мс после навигации `#error`: `WebGL1 недоступен или ошибка инициализации (-7): GL/WebGL context creation failed`; `#status` = «Инициализация WebGL1…» | `e2e-summary.json` baseline/race_ring; `baseline-race_ring-webgl-error.png` |
| Сцена WebGL1 | непустой canvas | сцена не запущена (`frames=0`, `flight_active=0`, `level_ready=0`), canvas пуст (страница: nonBlack 7,2 %, только текст/рамки оболочки) | `baseline-race_ring-webgl-error.png`, stats `{meanLuma:7.65, nonBlackPct:7.2}` |
| fetch `.mtlvl` | загрузка 12,7 МБ | **не происходит**: сетевой лог содержит только документ, 4 JS, `mt_web.js`, `mt_web.wasm`; `.mtlvl` не запрашивался | `e2e-summary.json` baseline/race_ring `non200`/responses |
| Уровни `race_ring`/`bando` | сцена запущена | оба сценария завершаются ошибкой `-7` до загрузки уровня | baseline checks 1–5 (все FAIL) |
| Пресет | `?preset=…` принят | не доходит (ошибка WebGL1 раньше) | baseline check 6 |
| Ошибки 404/битый/пустой `.mtlvl` | понятная ошибка загрузки уровня | не достижимы: приложение падает на инициализации WebGL1 и не делает fetch уровня | baseline checks 7–10; для `?level=levels/missing/nope.mtlvl` — тот же `-7`, 404 не запрашивался |
| Ввод (клавиатура/Gamepad/WebHID) | регистрация ввода | не достижимо (сцена не запущена) | baseline checks 11–13 |
| Console/network | без ошибок приложения | исключений JS нет; 404 только `favicon.ico` (бенignно) | `e2e-summary.json` baseline/race_ring/events |

**Причина baseline-провала:** дефекты **D-1**, **D-2**, **D-3** (§5), воспроизводимые
в любом Chrome/Edge 110+ с WebGL1 (не особенность headless: ошибка возникает на
стороне C/WASM до отрисовки).

## 4. Результаты диагностического прогона (временные правки, не в коммите)

После временного устранения D-1…D-3: **24/26 проверок** пройдено; не пройдены
«статус-панель оболочки» (D-4) и «пауза/выход» (D-5).

### 4.1. Уровни и рендер

| Пункт | Факт (диагностика) | Evidence |
|---|---|---|
| `race_ring` | running; `loaded=true`, `name="Race Ring"`, `tris=5776`, `verts=4877`, `content_hash=-4889427858878897305`; `image_bytes=12 707 548`; загрузка до running ≈ **536 мс**; canvas 1280×720 WebGL 1.0 (`OpenGL ES 2.0 Chromium`), `drawingBufferWidth=1280`, `extensions=35`, `contextLost=false` | `diagnostic-race_ring-webgl.png`; canvas clip: `nonBlackPct=98.66`, `meanLuma=68.51`, `uniqueColors=446`, 316 678 Б PNG |
| `bando` | running; `loaded=true`, `name="Bando: Cekh 9 (Abandoned Yard 9)"`, `tris=11842`, `verts=23856`, `content_hash=1412009014804261406`, `image_bytes=12 846 380`; загрузка ≈ **593 мс**; canvas 1280×720 WebGL1 | `diagnostic-bando-webgl.png`; canvas clip: `nonBlackPct=99.32`, `meanLuma=56.80`, `uniqueColors=462`, 380 629 Б |
| Пресет | `?preset=presets/drone_7_longrange.json&level=levels/bando/bando.mtlvl` → running, в `#log`: `preset loaded: presets/drone_7_longrange.json` | `e2e-summary.json` diagnostic/preset_longrange |
| OSD/UI/ассеты | `assets_loaded=1`, `osd_cells=101`, `ui_cmds=74`, в `#log`: `ui assets: 11/11 applied`; на скриншотах видны 3D-сцена, OSD Betaflight (`U4.5.1`, `ЧИТАЕМЫЙ`, `FOV 110° · УГОЛ 30°`), оверлей UI и подсказка управления | скриншоты |
| Рендер WebGL1 | сцена не чёрная: 98,66 % / 99,32 % не-чёрных пикселей canvas, 446/462 цветов; `glError`-проверки рендера не падают; в консоли только GL-предупреждения `GPU stall due to ReadPixels` (следствие CDP-скриншота) | stats в `e2e-summary.json` |

### 4.2. Ошибки загрузки уровня (fetch `.mtlvl`)

| Случай | Факт | Evidence |
|---|---|---|
| 404 (`levels/missing/nope.mtlvl`) | `#error`: `Ошибка загрузки уровня: not-found — level not found (HTTP 404) (HTTP 404)`; сеть: 404 на `.mtlvl`; JS-исключений нет | `e2e-summary.json` diagnostic/level_404 |
| Битый файл (`__e2e__/corrupt.mtlvl`, 4096 Б `0xAB`) | `Ошибка загрузки уровня: corrupt — corrupt or unsupported .mtlvl (rc=-3)` | diagnostic/level_corrupt |
| Обрезанный (`__e2e__/truncated.mtlvl`, первые 1024 Б `race_ring`) | `Ошибка загрузки уровня: corrupt — corrupt or unsupported .mtlvl (rc=-3)` | diagnostic/level_truncated |
| Пустой (`__e2e__/empty.mtlvl`, 0 Б) | `Ошибка загрузки уровня: empty — level file is empty` | diagnostic/level_empty |

Во всех случаях страница не падает, `#error` показывает понятное сообщение и код,
исключений JS нет.

### 4.3. Ввод

| Пункт | Факт (диагностика) | Ограничение |
|---|---|---|
| Клавиатура | CDP `KeyW` → `MTWebInput.fillKeys` = `[0,0,1,0,…]` (index 2 = 1), отпускание → 0; после `Digit1` `input_source = 5` (**клавиатура**), сцена продолжает рендер | — |
| Gamepad | смоделирован `navigator.getGamepads()` (Mode 2: axes `[0.25,-0.75,0.5,-0.5]`, кнопка A нажата): `deviceCount=1`, `deviceInfo` backend=4, `path=gamepad://0:0`, `reportLen=19`, report `[1,0,0,255,5,0,2,255,6,255,4,0,…]` → btn0=1, roll=1535, pitch=512, thr=1791, yaw=1279; `input_source = 4` (**Gamepad**) | Физический геймпад в окружении отсутствует — проверена JS-глю и выбор backend с симуляцией |
| WebHID | в headless Chrome 159 на `http://127.0.0.1` `navigator.hid` доступен (`hidSupported=true`); клик по `#btn-hid` (CDP mouse) → в `#log` `WebHID: запрос устройства отправлен (выберите пульт в диалоге)`, `hidRequested=true`, `lastError=""`, сцена продолжает работать | **Физический HID-пульт недоступен**; доставка 19-байтового `inputreport` и приоритет WebHID над Gamepad в реальном браузере не проверены (только JS-тесты T-231) |

### 4.4. Настройки в браузере (localStorage)

- Клик «Сохранить настройки» (`#btn-save`) → записаны три ключа:
  `fuckpv.ui.v1` (275 Б), `fuckpv.graphics.v1` (1289 Б),
  `fuckpv.calibration.v1` (1278 Б) — валидный JSON (`format_version: 1`,
  `settings_graphics:v1`, `input_profile:v1`); счётчик `storage_saves` увеличился.
- Reload страницы → `storage_loads=2`, приложение запускается, ключи сохранены,
  ошибок нет.
- Повреждённый ключ (`localStorage['fuckpv.ui.v1'] = '{corrupt-json'`, save-on-hide
  текущей страницы отключён на время теста) → приложение запускается на дефолтах,
  JS-исключений нет, ключ при загрузке не перезаписан (`'{corrupt-json'`).
- **Наблюдение:** при обычном reload браузер вызывает `beforeunload` →
  `app.onHide()` → `saveSettings()`, который перезаписывает повреждённый ключ
  дефолтными настройками (ожидаемое поведение save-on-hide T-231).

### 4.5. Память, загрузка, FPS

- WASM heap: 67 108 864 Б (64 МиБ) при старте → **80 543 744 Б (~76,8 МиБ)** после
  загрузки уровня; лимит `maximum_memory_bytes=268 435 456` (256 МиБ) — в бюджете.
- `max_level_bytes=67 108 864` (64 МиБ); уровни 12 707 548 и 12 846 380 Б (< 64 МиБ),
  сумма 24,37 МиБ (< 32 МиБ web-бюджета); бандл 28,94 МиБ (< 100 МиБ).
- Время до запущенной сцены на SwiftShader: `race_ring` 536 мс, `bando` 593 мс
  (включая fetch 12,7 МБ с localhost, разбор `.mtlvl`, GPU-upload, UI-ассеты, пресет).
- Кадры: 74 кадра за 3034 мс = **24,4 FPS** (`snapAfter.status.fps=20`, оценка
  1/dt); `ticks` растут (24 929 за ~3 с при 8 кГц с ограничением 400 тиков/кадр).
  Это **программный рендер SwiftShader в headless без GPU**; бюджет C3 (60 FPS) —
  для целевого desktop-GPU и на web-стенде не проверяется. На реальном GPU
  Chrome/Edge FPS не измерялся.

### 4.6. Console/network

- JS-исключений (`Runtime.exceptionThrown`) — 0 на всех сценариях.
- Единственный 4xx — `favicon.ico` (404, у оболочки нет favicon) — на baseline и
  диагностике; на 404-сценарии уровня дополнительно 404 на `.mtlvl` (ожидаемо).
- GL-предупреждения `GL Driver Message ... GPU stall due to ReadPixels` — артефакт
  снятия скриншота через CDP в headless, не ошибка приложения.

### 4.7. Сценарий «меню → пресет → уровень → полёт → пауза/выход»

- Оболочка **сразу** запускает полёт (`UI_SCREEN_FLIGHT`), меню/выбор пресета и
  уровня доступны только через URL-параметры `?preset=…&level=…` (кнопки-ссылки
  «Race Ring»/«Bando» в оболочке перезагружают страницу с другим `?level=`).
- `P`/`Escape` не вызывают паузу/выход: после нажатий `frames` 33→64,
  `stillRunning=true`, `flight_active=1`; в API `MTWebAppInstance` нет
  pause/menu/exit (`start, stop, requestHid, saveSettings, onHide, statusUpdate,
  lastError, isRunning`). Подсказка в кадре обещает «P пауза R рестарт O OSD F3
  статистика», но web-оболочка эти клавиши не обрабатывает.
- В `rt_build_ui` (`mt_web_runtime.c`) `in.hid = NULL` — UI-навигация ввода не
  подключена. Это **D-5**; финализация геймплея — T-227, HR — T-228.

## 5. Найденные дефекты

| ID | Severity | Где | Описание и репро | Статус |
|---|---|---|---|---|
| **D-1** | **BLOCKER** | `src/platform/mt_platform.c:791-794` | `mt_gl_create()` до web-ветки отвергает `d->webgl != 0u` (`"WebGL context is not available in desktop build"`, `MT_ERR_CONFIG`), а `src/app/mt_web_runtime.c:512` на Emscripten выставляет `gd.webgl = 1u`. Итог: `mt_web_runtime_init` → `-7`, `"GL/WebGL context creation failed"` при любом запуске в браузере. **Репро:** собрать `wasm-release`, открыть `index.html` по HTTP в Chrome/Edge 110+ → красный `#error`, сцена не стартует. **Фикс (рекомендация):** обернуть проверку `if (d->webgl != 0u)` в `#if !defined(MT_PLAT_WEB)` (или проверять только для desktop-веток) и покрыть `mt_gl_create`/`mt_web_rt_init` unit-тестом. | open (не в моей зоне; нужна fix-задача) |
| **D-2** | **BLOCKER** | `src/render/rr_core.c:2957-2958` | `fill_caps()` выбирает WebGL1-ветку запроса `GL_MAX_*_VECTORS` только если `strncmp(caps->gl_version, "WebGL", 5) == 0`. Emscripten `glGetString(GL_VERSION)` возвращает `"OpenGL ES 2.0 (WebGL 1.0 (OpenGL ES 2.0 Chromium))"` (префикс `OpenGL ES 2.0`), поэтому выбирается legacy-ветка с `GL_MAX_VARYING_FLOATS` → `GL_INVALID_ENUM` (0) → `rr_init` падает: `"GL query GL_MAX_VARYING_FLOATS failed (value 0)"`. **Репро:** после D-1 открыть `index.html` → ошибка `-7` с этим текстом. **Фикс:** определять WebGL по подстроке (`strstr(caps->gl_version, "WebGL") != NULL`) либо по признаку браузерного контекста, сохранив legacy-ветку для моков/GLES. | open |
| **D-3** | **BLOCKER** | `src/app/mt_web.c:110,126` + `src/app/mt_web_runtime.c:672,985` | В рантайм передаётся `level_id=1` (счётчик сессии ABI), а `rr_render_frame` требует `rr_level_id()`, вычисленный из `content_hash` (`compute_level_id`, для `race_ring` = `0x38baa023`). Первый кадр падает: `rr_render_frame: level_id 0x00000001 does not match active 0x38baa023` (ошибка рендера `-7`). **Репро:** после D-1/D-2 открыть `?level=levels/race_ring/race_ring.mtlvl` → `#error` на первом кадре. **Фикс:** в `mt_web_rt_set_level` после `rr_upload_level` использовать `rr_level_id()` (или передавать вычисленный id из `mt_web.c`). | open |
| **D-4** | **MAJOR** | `web/mt_web_app.js:166` vs `src/app/mt_web.c:283` | JS-оболочка заполняет `struct_size = 64`, а `mt_web_get_status` требует точного равенства `sizeof(mt_web_status) = 60` (`!=` → `MT_WEB_ERR_INVALID = -1`). В результате `statusUpdate()` всегда выходит раньше обновления и статус-панель навсегда замирает на «Сцена запущена · WebGL1 · свободный полёт» без кадров/FPS/ввода/OSD/UI/storage. **Evidence:** харнесс с `struct_size=64` получает `rc=-1`; с `60` — `rc=0` и все поля. **Фикс:** передавать `60` (или принимать `>= sizeof` в C; согласовать контракт). | open (диагностика: 24/26, этот чек FAIL) |
| **D-5** | **MAJOR** | `src/app/mt_web_runtime.c` (`rt_build_ui`, `rt_start`, `in.hid = NULL`), `web/mt_web_shell.html` | Сценарий B8 «меню → пресет → уровень → полёт → пауза/выход» в web-версии не реализован: запуск сразу в `UI_SCREEN_FLIGHT`; меню/пауза/выход отсутствуют, клавиши `P/R/O/F3` из подсказки кадра не обрабатываются; выбор уровня/пресета — только URL-параметры. **Репро:** в запущенной сцене нажать `P`/`Escape` — ничего не меняется. | open (зона T-227/Dev-I/Dev-E; T-232 фиксирует) |
| **D-6** | **MINOR** | `src/app/mt_web_runtime.c:256-267` | UI-список уровней/пресетов захардкожен одним элементом: `race_ring` («Рейс-ринг») и `5" freestyle`. На уровне `bando` и пресете `drone_7_longrange` заголовок UI всё равно показывает «Рейс-ринг / ПРЕСЕТ» (видно на `diagnostic-bando-webgl.png`). | open |
| **D-7** | **INFO** | `tests/unit/test_web_runtime.c`, `CMakeLists.txt` | `test_web_runtime` тестирует только storage-адаптер; `mt_web_rt_init`/`mt_gl_create`/`fill_caps` в браузерном контексте не покрыты, поэтому D-1…D-3 не были пойманы unit-тестами T-231. **Рекомендация:** добавить unit-тест web-ветки `mt_gl_create` (мок/флаг `MT_PLAT_WEB`) и `fill_caps` с Emscripten-строкой `GL_VERSION`. | open |

## 6. Ограничения приёмки

1. **T-234/T-235 не выполнены** — проверены текущие уровни `race_ring`/`bando`
   (`0c37f4f`); их финальное качество/проходимость/визуал — T-236.
2. **Главный результат — FAIL на `main`** из-за D-1…D-3. Числа §4 получены на
   локальной диагностической сборке с тремя временными правками (не закоммичены,
   откачены); после отката пересобран и повторно проверен baseline.
3. **Программный рендер:** headless Chrome 159 на этой машине использует
   SwiftShader (ANGLE/Vulkan), поэтому 24,4 FPS не характеризуют реальный GPU;
   целевой web-FPS на физическом GPU и C7 (≤4 мс — только desktop) не проверялись.
4. **Ввод:** физический WebHID-пульт (EdgeTX) и физический Gamepad в окружении
   отсутствуют — проверены клавиатура (реальные DOM-события), Gamepad (симуляция
   `navigator.getGamepads`) и WebHID-кнопка (вызов `requestDevice` без выбора
   устройства; доставка `inputreport` не проверена).
5. **Визуальная субъективная оценка** сцен и HR-сессия (T-228) не проводились.
6. Сценарий меню/паузы/выхода не прошёл (D-5) — это ограничение web-рантайма
   T-231, финализация в T-227.

## 7. Проверки (фактические)

- `cmake --preset wasm-release` + `cmake --build build/wasm-release -j 4` — **PASS**
  (бандл 40 файлов, 30 351 004 Б = 28,94 МиБ, levels_profile=safe).
- `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py --json-out
  build/wasm-release/web-bundle-report.json` — **PASS** (363 проверки, core_webgl1=True,
  ext=[], memory 64/256 MiB).
- `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle
  --out build/wasm-release/e2e-baseline` (main `0c37f4f`, Chrome 159 headless) —
  **FAIL 0/13** (D-1/D-2/D-3).
- `node tests/e2e/browser_e2e.js ... --out build/wasm-release/e2e-diagnostic`
  (временные правки D-1…D-3, не в коммите) — **24/26**; не пройдены статус-панель
  (D-4) и пауза/выход (D-5).
- `ctest --test-dir build/wasm-release --output-on-failure -LE slow -j 4` —
  **PASS 78/78** (57,49 с; полный default-набор WASM).
- `python scripts/check_deps.py --root . --modules.json` — PASS (13 модулей, WARN по
  отсутствующим `audio_synth`/`platform_fs`, как и до задачи).
- `python scripts/check_flags.py --compile-commands build/wasm-release/compile_commands.json
  --wasm` — PASS (142 файла, emcc).
- `python scripts/check_symbols.py --build-dir build/wasm-release --platform wasm` —
  PENDING (нет `wasm-objdump` в окружении; в CI `wasm-node` wabt ставится).
- `python scripts/check_mojibake.py --root .` — PASS.
- `git diff --check` — PASS.

**Итоговый вывод: FAIL** (BLOCKER D-1/D-2/D-3 в `main`; после их исправления —
PASS WITH FINDINGS: D-4…D-6).

# T-232 — браузерная e2e-приёмка WASM-версии (отчёт)

**Дата:** 2026-12-31 (повторная приёмка после T-248, PR #264)
**Ветка:** `task/T-232-browser-e2e` (база: `main` `964c2c8`, T-248 поверх `0c37f4f`)
**Зона:** QA / Dev-G / Dev-I — `tests/e2e/`, `docs/acceptance/`
**Итог приёмки:** **PASS WITH FINDINGS** — на `main` `964c2c8` реальный браузерный
e2e-прогон харнесса: **28/28 проверок PASS**; блокеры **D-1…D-3** и дефекты
**D-4, D-6, D-7** закрыты T-248 (подтверждено фактами), **D-5** закрыт минимально
(pause/resume/exit; полноценного меню/выбора уровня/пресета в UI нет — T-227).
Остаточные ограничения и наблюдение флака headless SwiftShader — §6–§7.

> **История:** первичная приёмка на `0c37f4f` дала **FAIL** (0/13 проверок):
> приложение не запускалось в Chrome из-за трёх BLOCKER-дефектов D-1…D-3
> (`mt_gl_create` отвергал `webgl=1`, `fill_caps` не распознавал Emscripten
> `GL_VERSION`, `level_id=1` не совпадал с `rr_level_id()`). Дефекты и репро
> описаны в §5; T-248 (#264) исправил D-1…D-4, D-6, D-7 и минимально D-5.
> Настоящий отчёт фиксирует повторную приёмку на `964c2c8`.

> **Область изменений ветки:** отчёт `docs/acceptance/T-232-browser.md`,
> доказательства `docs/acceptance/t232/` и e2e-харнесс `tests/e2e/browser_e2e.js`.
> `src/`, `include/mt_api/`, `research/`, `levels/`, `web/`, `CMakeLists.txt`,
> `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не изменялись.

## 1. Что проверялось

Браузерная e2e-приёмка WASM-бандла `build/wasm-release/web-bundle` (WebGL1-рендер,
fetch `.mtlvl`, WebHID/Gamepad/клавиатура, browser storage, пауза/выход) по
сценарию T-232:

1. сборка `main` `964c2c8`: `cmake --preset wasm-release`, `cmake --build
   build/wasm-release -j 4`, упаковка `build/wasm-release/web-bundle`,
   `scripts/check_web_bundle.py`;
2. реальный браузер Chrome/Edge 110+ через локальный HTTP-сервер (не `file://`):
   загрузка → пресет → уровни `race_ring` и `bando` → полёт → пауза/возобновление/
   выход;
3. отрисовка WebGL1-сцены (не чёрный canvas), fetch `.mtlvl`, ошибки 404/пустой/
   битый/обрезанный файл, ввод WebHID/Gamepad/клавиатура (что реально доступно в
   окружении), сохранение/повторное чтение настроек в `localStorage`, память/загрузка/
   FPS-бюджеты, ошибки console/network, обновление статус-панели.

**Ограничение по уровням:** T-234/T-235 (доработка `race_ring`/`bando`) остаются
`planned`, поэтому приёмка выполнена на **текущих** уровнях `race_ring` и `bando`
(`964c2c8`). Финальная визуальная/геймплейная приёмка уровней — T-236.

## 2. Окружение, сборка и методика

- **Стенд:** Windows 10 Enterprise LTSC 10.0.19044 x64; AMD Ryzen 5 3600 (6C/12T);
  15,9 ГБ RAM; в headless Chrome рендер программный: ANGLE Vulkan 1.3.0
  SwiftShader Device (Subzero).
- **Инструменты:** Chrome `159.0.8154.113` (`--headless=new`, CDP), Node.js `v22.17.0`,
  Python `3.12.4`, CMake `4.5.0`, Emscripten `7.0.5`.
- **Сборка (`main` `964c2c8`):** `cmake --preset wasm-release` → OK;
  `cmake --build build/wasm-release -j 4` → OK; бандл
  `build/wasm-release/web-bundle`: 40 файлов, 30 355 171 Б (28,95 МиБ),
  `levels_profile=safe` (T-248: +4637 Б к wasm относительно `0c37f4f`).
- **Бандл-гейт:** `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py --json-out
  build/wasm-release/web-bundle-report.json` → **OK** (checks=363, files=40,
  28,95 МиБ, `levels=2 core_webgl1=True ext=[]`, wasm memory initial=64 MiB
  maximum=256 MiB shared=False).
- **Методика e2e:** `tests/e2e/browser_e2e.js` (zero-npm: Node 22 встроенные
  `fetch`/`WebSocket`/`zlib`/`child_process`) поднимает локальный HTTP-сервер над
  `web-bundle` на `127.0.0.1:<случайный порт>` (плюс тестовые маршруты
  `/__e2e__/corrupt.mtlvl`, `/__e2e__/truncated.mtlvl`, `/__e2e__/empty.mtlvl`),
  запускает Chrome в `--headless=new` с CDP, читает состояние приложения
  (`mt_web_get_status`, info уровня, `#status`/`#error`/`#log`), console/network,
  снимает скриншоты (полная страница и clip canvas) и считает статистику пикселей
  canvas. В этой ревизии харнесс дополнен реальными проверками `P` (пауза/продолжить:
  остановка кадров/возобновление) и `Escape` (выход), а также проверкой обновления
  статус-панели. Запуск:
  `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle --out <dir> --timeout 60000`.
- **Артефакты:** `docs/acceptance/t232/e2e-summary.json` (сводка финального прогона +
  наблюдение флака), `docs/acceptance/t232/race_ring-webgl.png`,
  `bando-webgl.png`, `pause-canvas.png`. Полные `result.json` и скриншоты прогонов —
  в `build/wasm-release/e2e-final2/` и `e2e-final/` (вне git).

## 3. Фактические результаты (финальный прогон, `964c2c8`)

Харнесс: **28/28 проверок PASS**, итог **PASS**.

### 3.1. Уровни и рендер WebGL1

| Пункт | Факт | Evidence |
|---|---|---|
| Инициализация WebGL1 | `race_ring` до запущенной сцены ≈ **544 мс**, `bando` ≈ **564 мс**; `WebGL 1.0 (OpenGL ES 2.0 Chromium)`, `ANGLE (Google, Vulkan 1.3.0 SwiftShader Device…)`, `drawingBufferWidth=1280`, `extensions=35`, `contextLost=false`; ошибок в `#error` нет | `e2e-summary.json` final/race_ring, bando |
| `race_ring` | `running`; `loaded=true`, `name="Race Ring"`, `tri_count=5776`, `vertex_count=4877`, `image_bytes=12 707 548`, `level_id=951754787` (`0x38baa023` = id из `content_hash`), `content_hash=-4889427858878897305` | `race_ring-webgl.png`; canvas clip: `nonBlackPct=98.65`, `meanLuma=68.6`, `uniqueColors=451` |
| `bando` | `running`; `loaded=true`, `name="Bando: Cekh 9 (Abandoned Yard 9)"`, `tri_count=11842`, `vertex_count=23856`, `image_bytes=12 846 380`, `content_hash=1412009014804261406` | `bando-webgl.png`; canvas clip: `nonBlackPct=99.33`, `meanLuma=56.92`, `uniqueColors=471` |
| Canvas не чёрный | 98,65 % / 99,33 % не-чёрных пикселей canvas, 451/471 цвет; видны 3D-сцена, OSD Betaflight (`U4.5.1`, `ЧИТАЕМЫЙ`, `FOV 110° · УГОЛ 30°`), UI-оверлей и подсказка управления | скриншоты |
| Статус-панель (D-4) | обновляется: `status.rc=0`, `#status` = `WebGL1 · 1280×720 \| кадров: 60 \| FPS: 20 \| тиков: 21854 \| ввод: клавиатура \| OSD: 101 \| UI: 74 \| UI-ассеты: да \| storage: 2/0` | `e2e-summary.json` final/race_ring `statusTextAfter` |
| Имя уровня/пресета (D-6) | в кадре `bando` заголовок UI: `Bando: Cekh 9 (Abandoned Yard 9) / 5" Freestyle (2306 1750KV, 6S 1300 LiPo, 51466)`; в `preset_longrange` — пресет из `?preset=` | `bando-webgl.png`; лог `preset loaded: presets/drone_7_longrange.json` |

### 3.2. Fetch `.mtlvl` и ошибки загрузки

| Случай | Факт | Evidence |
|---|---|---|
| Прессет + уровень | `?preset=presets/drone_7_longrange.json&level=levels/bando/bando.mtlvl` → running; `#log`: `ui assets: 11/11 applied`, `preset loaded: presets/drone_7_longrange.json`, `level loaded: levels/bando/bando.mtlvl tris=11842 verts=23856 bytes=12846380` | final/preset_longrange |
| 404 (`levels/missing/nope.mtlvl`) | `#error`: `Ошибка загрузки уровня: not-found — level not found (HTTP 404) (HTTP 404)`; сеть: 404 на `.mtlvl`; исключений JS нет | final/level_404 |
| Битый (`__e2e__/corrupt.mtlvl`, 4096 Б `0xAB`) | `Ошибка загрузки уровня: corrupt — corrupt or unsupported .mtlvl (rc=-3)` | final/level_corrupt |
| Обрезанный (`__e2e__/truncated.mtlvl`, 1024 Б `race_ring`) | `Ошибка загрузки уровня: corrupt — corrupt or unsupported .mtlvl (rc=-3)` | final/level_truncated |
| Пустой (`__e2e__/empty.mtlvl`, 0 Б) | `Ошибка загрузки уровня: empty — level file is empty` | final/level_empty |

Во всех случаях страница не падает, `#error` показывает понятный код и сообщение.

### 3.3. Ввод

| Пункт | Факт | Ограничение |
|---|---|---|
| Клавиатура | CDP `KeyW` → `MTWebInput.fillKeys` = `[0,0,1,0,…]` (index 2 = 1), отпускание → 0; после `Digit1` `input_source=5` (**клавиатура**) | — |
| Gamepad | симуляция `navigator.getGamepads()` (axes `[0.25,-0.75,0.5,-0.5]`, кнопка A): `deviceCount=1`, `deviceInfo` backend=4, `path=gamepad://0:0`, `reportLen=19`, report `[1,0,0,255,5,0,2,255,6,255,4,0,…]` → btn0=1, roll=1535, pitch=512, thr=1791, yaw=1279; `input_source=4` (**Gamepad**) | Физического геймпада в окружении нет — проверены JS-глю и выбор backend |
| WebHID | `navigator.hid` доступен (`hidSupported=true`); клик по `#btn-hid` → `#log`: `WebHID: запрос устройства отправлен (выберите пульт в диалоге)`, `hidRequested=true`, `lastError=""`, сцена работает | **Физический HID-пульт недоступен**; доставка `inputreport` и приоритет WebHID над Gamepad в реальном браузере не проверены |

### 3.4. Пауза / возобновление / выход (D-5, минимально)

- `P`: `isPaused()=true`, `#status` = `Пауза · WebGL1 · P — продолжить, Esc — выход`,
  `#log`: `пауза: P — продолжить, Esc — выход`; кадры останавливаются
  (`frames` 34 → 34 за 700 мс), сцена на паузе (`pause-canvas.png`).
- Повторный `P`: `isPaused()=false`, `#log`: `пауза снята`, кадры идут дальше
  (34 → 58), статус возвращается к счётчикам кадров/FPS.
- `Escape`: `isRunning()=false`, `isPaused()=false`, `#status` =
  `Выход из полёта · меню (перезагрузите страницу для нового запуска)`,
  `#log`: `выход из полёта`; ошибок нет.
- **Остаточное ограничение D-5:** отдельного экрана меню нет — выход показывает
  текст «меню (перезагрузите страницу)»; выбор уровня и пресета — только через
  URL-параметры `?level=…&preset=…` (кнопки-ссылки «Race Ring»/«Bando» перезагружают
  страницу). Полноценный сценарий меню/пресета/уровня — T-227.

### 3.5. Настройки в браузере (localStorage)

- Клик «Сохранить настройки» (`#btn-save`) → записаны `fuckpv.ui.v1` (275 Б),
  `fuckpv.graphics.v1` (1289 Б), `fuckpv.calibration.v1` (1278 Б) — валидный JSON;
  счётчик `storage_saves` увеличился, статус показывает `storage: 2/0`.
- Reload → `storage_loads=2`, приложение запускается, ключи сохранены.
- Повреждённый ключ (`localStorage['fuckpv.ui.v1'] = '{corrupt-json'`, save-on-hide
  текущей страницы отключён на время теста) → запуск на дефолтах, JS-исключений нет,
  ключ при загрузке не перезаписан (`'{corrupt-json'`).
- Наблюдение: при обычном reload `beforeunload` → `onHide()` → `saveSettings()`
  перезаписывает повреждённый ключ дефолтами (ожидаемое save-on-hide поведение T-231).

### 3.6. Память, загрузка, FPS

- WASM heap: 67 108 864 Б (64 МиБ) → **80 543 744 Б (~76,8 МиБ)** после загрузки
  уровня; лимит `maximum_memory_bytes=268 435 456` (256 МиБ) — в бюджете.
- `max_level_bytes=67 108 864` (64 МиБ); уровни 12,71 и 12,85 МБ (< 64 МиБ),
  сумма 24,37 МиБ (< 32 МиБ); бандл 28,95 МиБ (< 100 МиБ).
- Кадры: 65 кадров за 3114 мс = **20,9 FPS** (`status.fps=20`) на **программном
  SwiftShader в headless без GPU**; это не показатель реального GPU. Бюджет C3
  (60 FPS) — для целевого desktop-GPU; на web-стенде не проверяется, C7 (≤4 мс)
  на web не требуется.
- OSD/UI: `osd_cells=101`, `ui_cmds=74`, `assets_loaded=1` (`ui assets: 11/11 applied`).

### 3.7. Console/network и статус

- JS-исключений (`Runtime.exceptionThrown`) — **0** на всех сценариях.
- Единственный 4xx — `favicon.ico` 404 (у оболочки нет favicon); в сценарии 404
  уровня дополнительно 404 на `.mtlvl` (ожидаемо). Приложение не падает.
- GL-предупреждения `GPU stall due to ReadPixels` — артефакт снятия скриншота через
  CDP в headless, не ошибка приложения.
- Один промежуточный прогон после холодного старта Chrome показал разовый
  `WebGL: CONTEXT_LOST_WEBGL: loseContext: context lost` на первой сцене (`race_ring`:
  `ui assets apply failed: upload strike 0 failed`, `rr_render_frame: post target B
  framebuffer incomplete (status 0x8cdd)`); повторный прогон — **PASS 28/28**.
  Классифицировано как флак headless/SwiftShader на холодном старте (INFO, §7),
  не как дефект продукта; воспроизвести повторно не удалось (T-248 также сообщает
  26/26 локально).

## 4. Соответствие сценарию B8

| Шаг | Статус на web (`964c2c8`) |
|---|---|
| Меню | нет экрана меню; запуск сразу в полёт (T-227) |
| Пресет | через `?preset=…` (пресет применяется, имя в UI обновляется) |
| Уровень | через `?level=…` (кнопки оболочки перезагружают страницу), `race_ring`/`bando` работают |
| Полёт | работает: WebGL1-сцена, OSD, UI, физика/FC 8 кГц, ввод клавиатура/Gamepad/WebHID-кнопка |
| Пауза | `P` — пауза/продолжить (кадры останавливаются/возобновляются) |
| Выход | `Esc` — выход из полёта (показывает «меню — перезагрузите страницу»; отдельного меню нет) |

## 5. Дефекты D-1…D-7: подтверждение исправлений (T-248, `964c2c8`)

| ID | Было (на `0c37f4f`) | Статус | Подтверждение |
|---|---|---|---|
| **D-1** BLOCKER | `mt_gl_create` отвергал `d->webgl != 0` до web-ветки → `-7 GL/WebGL context creation failed` | **fixed-verified** | `src/platform/mt_platform.c`: проверка обёрнута `#if !defined(MT_PLAT_WEB)`, на web требуется `webgl=1`; в браузере сцена стартует (`race_ring`/`bando` running) |
| **D-2** BLOCKER | `fill_caps` ждал префикс `WebGL`, Emscripten отдаёт `OpenGL ES 2.0 (WebGL 1.0 …)` → `GL_MAX_VARYING_FLOATS` → падение `rr_init` | **fixed-verified** | `src/render/rr_core.c`: распознавание WebGL по подстроке/признаку; `rr_init` проходит на реальном WebGL1 (контекст `WebGL 1.0 (OpenGL ES 2.0 Chromium)`) |
| **D-3** BLOCKER | `level_id=1` вместо `rr_level_id()` → `level_id 0x00000001 does not match active 0x38baa023` | **fixed-verified** | `src/app/mt_web.c`/`mt_web_runtime.c`: используется `rr_level_id()`; в браузере `level_id=951754787` (`0x38baa023`), кадры рендерятся |
| **D-4** MAJOR | `struct_size=64` vs 60 → `mt_web_get_status` = `-1`, статус-панель не обновлялась | **fixed-verified** | `web/mt_web_app.js`: `malloc(60)` / `i32[0]=60`; в браузере `status.rc=0`, `#status` показывает кадры/FPS/ввод/OSD/UI/storage |
| **D-5** MAJOR | нет паузы/выхода, `P`/`Escape` игнорируются, меню отсутствует | **fixed (минимально), остаточное ограничение** | `web/mt_web_app.js`: `pause/resume/exit/togglePause/handleKey`, `P` и `Esc`; проверено: кадры останавливаются/возобновляются, выход работает. Полноценного экрана меню/выбора уровня и пресета нет (URL-параметры; выход — «перезагрузите страницу») — зона T-227 |
| **D-6** MINOR | UI показывал «Рейс-ринг / ПРЕСЕТ 5" freestyle» на любом уровне/пресете | **fixed-verified** | `rt_ui_apply_level/rt_ui_apply_preset`: заголовок `bando` — `Bando: Cekh 9 (Abandoned Yard 9) / 5" Freestyle (2306 1750KV, 6S 1300 LiPo, 51466)`; для `?preset=drone_7_longrange` лог подтверждает пресет |
| **D-7** INFO | unit-тесты T-231 не покрывали web-рантайм/`mt_gl_create`/`fill_caps` | **fixed-verified** | T-248 добавил `tests/unit/test_rr_core.c`, `tests/unit/test_web_runtime.c`, `tests/tooling/web_runtime_test.js`; WASM ctest 78/78 PASS |

## 6. Ограничения приёмки

1. **T-234/T-235 не выполнены** — проверены текущие уровни `race_ring`/`bando`
   (`964c2c8`); финальное качество/проходимость/визуал — T-236.
2. **Программный рендер:** headless Chrome 159 использует SwiftShader
   (ANGLE/Vulkan); 20,9 FPS не характеризуют реальный GPU, целевой web-FPS на
   физическом GPU и C7 (≤4 мс, только desktop) не проверялись.
3. **Ввод:** физический WebHID-пульт (EdgeTX) и физический Gamepad в окружении
   отсутствуют — проверены клавиатура (реальные DOM-события), Gamepad (симуляция
   `navigator.getGamepads`) и WebHID-кнопка (вызов `requestDevice` без выбора
   устройства; доставка `inputreport` не проверена).
4. **D-5 минимальный:** отдельного экрана меню и выбора уровня/пресета в UI нет
   (только URL-параметры/ссылки-перезагрузки); выход возвращает текст «меню
   (перезагрузите страницу)».
5. **Флак окружения:** один разовый `CONTEXT_LOST_WEBGL` на холодном старте
   headless SwiftShader (повторный прогон PASS 28/28); для CI-стабильности
   e2e-харнесс в автотесты не включён.
6. Визуальная субъективная оценка сцен и HR-сессия (T-228) не проводились.

## 7. Проверки (фактические, `964c2c8`)

- `cmake --preset wasm-release` + `cmake --build build/wasm-release -j 4` — **PASS**
  (бандл 40 файлов, 30 355 171 Б = 28,95 МиБ, levels_profile=safe).
- `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py --json-out
  build/wasm-release/web-bundle-report.json` — **PASS** (363 проверки,
  core_webgl1=True, ext=[], memory 64/256 MiB).
- `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle
  --out build/wasm-release/e2e-final2 --timeout 60000` (Chrome 159 headless,
  реальный HTTP) — **PASS 28/28**.
- Промежуточный прогон `e2e-final`: 23/26 — баг харнесса (`exitSnap.paused` вместо
  `isPaused`) и разовый `CONTEXT_LOST_WEBGL` на холодном старте; после исправления
  харнесса и повторного старта — PASS 28/28 (флак зафиксирован в
  `e2e-summary.json` → `flakeObservation`).
- `ctest --test-dir build/wasm-release --output-on-failure -LE slow -j 4` —
  **PASS 78/78** (включая новые регрессии T-248 `web_runtime_unit`,
  `render_retro_core_unit`, `web_runtime_js_test`).
- `python scripts/check_deps.py --root . --modules modules.json` — **PASS**
  (13 модулей; WARN по отсутствующим `audio_synth`/`platform_fs`, как и до задачи).
  *Актуализировано 2027-01-02 (T-272):* на момент T-232 (2026-12-30) `audio_synth` ещё не был реализован — модуль добавлен волной звука T-254…T-266 (ADR-048/049/050), `SDL_AUDIO=ON` для desktop; сейчас `check_deps` даёт WARN только по `platform_fs` (`src/platform/fs`).
- `python scripts/check_flags.py --compile-commands build/wasm-release/compile_commands.json
  --wasm` — **PASS** (142 файла, emcc).
- `python scripts/check_symbols.py --build-dir build/wasm-release --platform wasm` —
  **PENDING** (нет `wasm-objdump` в окружении; в CI `wasm-node` wabt ставится).
- `python scripts/check_mojibake.py --root .` — **PASS** (после исправления опечатки).
- `git diff --check` — **PASS**.

**Итоговый вывод: PASS WITH FINDINGS.**

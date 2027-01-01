# handoff: web_runtime — Stage 5, T-231 (WebGL1-рантайм, ввод, storage)

**Дата:** 2026-12-30. **Задача:** T-231 (ветка `task/T-231-web-runtime`, база `main` `1ff9dea`).
**Статус:** реализовано; wasm- и desktop-сборки и default-тесты зелёные; реальный
браузерный smoke — см. §7 (ограничение окружения).

## 1. Что реализовано

### 1.1. WebGL1-рендер (`render_retro` под Emscripten)
- `src/platform/mt_platform.c` (ветка `MT_PLAT_WEB`): создание WebGL1-контекста
  `emscripten_webgl_create_context("#canvas", major=1, minor=0)` + `make_current`;
  адаптеры `glGetString` и `glClearDepth` → `glClearDepthf`; `mt__platform_gl_proc`
  через `emscripten_webgl_get_proc_address` (статические GLES2-функции Emscripten,
  `FULL_ES2=1`, `GL_ENABLE_GET_PROC_ADDRESS=1`); `mt_gl_swap` →
  `emscripten_webgl_commit_frame()`. Ошибка создания контекста/версии возвращает
  `MT_ERR_CONFIG` с текстом в `mt__platform_gl_error()`.
- `src/render/rr_gl_loader.c`: принимает строки версии `WebGL …` / `OpenGL ES …`
  (WebGL1/ES2.0), сохраняя проверку `≥2.1` для desktop GL.
- `src/render/rr_core.c`:
  - `fill_caps`: для реального WebGL1 (`GL_VERSION` начинается с `WebGL`) читает
    `GL_MAX_VARYING_VECTORS` / `GL_MAX_VERTEX_UNIFORM_VECTORS` /
    `GL_MAX_FRAGMENT_UNIFORM_VECTORS` вместо отсутствующих `*_COMPONENTS`;
    для мок-таблиц/desktop остаётся прежняя ветка (тесты `render_retro_core_unit`
    не изменились);
  - `gl_internal_format`: в диалекте ES100 `RR_GL_RGBA8` заменяется на `RGBA`
    (WebGL1/GLES2 требует `internalformat == format`) для RT, пост-текстур и
    загрузки текстур; `g_dialect` выставляется до `create_rt`.
- `rr_init` в web-рантайме получает `RR_SHADER_ES100`, `RR_QUALITY_MEDIUM`
  (или LOW) и `internal_scale_pct = 75`; шейдерный каталог уже содержит ES100-
  диалект. Постобработка/OSD/UI-пассы — существующий `rr_render_frame`, без
  `glBlitFramebuffer` (WebGL1 → штатная двухпассовая цепочка).

### 1.2. Web-рантайм (`src/app/mt_web_runtime.c/.h`)
- Инициализация: `mt_platform` → GL/WebGL1 → `rr_gl_api_load` →
  `rr__core_bind_gl` → `rr_init` → `localStorage`-настройки → `ui_layer`
  (`ui_create`/`ui_state_init`, тема/настройки), `platform_hid` (профиль +
  `hid_open(AUTO, KEYBOARD_FALLBACK)`), камера (`mt_lens_default/solve`, tilt 30°),
  `video_link` (SNR fixed 40 дБ по умолчанию), OSD-шрифт FC.
- Уровень: `mt_web_level_submit` (T-229 fetch-мост) после `rr_level_load` передаёт
  уровень в рантайм: `rr_upload_level`, `rr_level_info_get`, спавн из `SPWN`
  (`mt_vl_home_from_mtlvl`) с посадкой на COLL через `rr_level_raycast`.
- Сцена: `mt_default_desc` или JSON-пресет (`mt_preset_load_text`,
  `mt_preset_load_video_link_text`) → `cp_create` + `app_level_colliders_apply`
  + `cp_reset` → `mt_sim_fc_default_config` + `fc_create` (Betaflight 4.5.1 SITL,
  OSD MAX7456 30×16, PAL, 12 Гц) → экран `UI_SCREEN_FLIGHT`.
- Кадр (`mt_web_frame(dt)`): аккумулятор 8 кГц тиков (шаг 125 мкс, максимум 400
  тиков/кадр), `hid_tick_begin`/`hid_to_rc`/`rt_rc_to_fc` → `fc_set_rc` →
  `cp_step` → `mt_sim_fc_fill_sensors` → `fc_step`; OSD (`fc_osd_get`,
  `fc_osd_font` → `rr_osd_set_font`, `rr_osd_upload`), UI (`ui_update`/`ui_build`/
  `ui_emit` в `RR_PASS_UI`), `mt_vl_update`, `mt_cam_build_view`/`mt_cam_vib_step`,
  `rr_build_rr_camera` (копия логики `mt_app`), `rr_render_frame` с
  флагами `OSD|OSD_READABLE|UI`, `mt_gl_swap`. Без звука, без ФС, без Node API.
- UI-ассеты: JS-оболочка скачивает `assets/ui/*.r8` (9 страйков), `ui_panels.rgba`,
  `ui_icons.rgba` и передаёт в `_mt_web_asset_submit(kind, ptr, len)`; рантайм
  конвертирует R8→RGBA8 (белый RGB + alpha), RGBA4444→RGBA8, загружает через
  `rr_upload_texture`, регистрирует метрики `rr__ui_font_register` и тему
  `app_ui_assets_apply_theme`. Неполный набор — UI работает без текста (статус
  в `#status`/`#log`), ошибка не роняет сцену.
- Расширенный C ABI точки входа (`mt_web.h`, `MT_WEB_ABI_VERSION=2`):
  `mt_web_runtime_init/resize`, `mt_web_preset_submit`, `mt_web_runtime_start`,
  `mt_web_frame`, `mt_web_asset_submit/assets_apply`, `mt_web_request_hid`,
  `mt_web_settings_load/save`, `mt_web_get_status`, `mt_web_last_error`,
  `mt_web_frame_count`, `mt_web_tick_count`; новые коды ошибок
  `MT_WEB_ERR_GL=-7`, `MT_WEB_ERR_CONFIG=-8`, `MT_WEB_ERR_STORAGE=-9`
  (проброшены в `mt_web_bridge.js` как `render`/`config`/`storage`).

### 1.3. Ввод: WebHID → Gamepad → клавиатура
- `src/platform/hid/platform_hid_backend_web.c`: бэкенд Emscripten через
  `EM_JS`-мост к `globalThis.MTWebInput` (`web/mt_web_input.js`, без npm):
  `hid__be_enumerate` возвращает WebHID-устройства (backend 3) и геймпады
  (backend 4); `hid__be_supported` — AUTO/WEBHID/GAMEPAD/KEYBOARD/REPLAY;
  `hid__be_request_device` вызывает `navigator.hid.requestDevice` из
  DOM-жеста (ошибка `-MT_ERR_CONFIG`, если WebHID/secure context недоступны);
  `hid__web_poll()` (вызывается рантаймом перед `hid_tick_begin`) забирает
  свежий 19-байтовый отчёт EdgeTX Classic и пушит через
  `hid__extract_report_sample` + `hid__backend_push`; `hid__be_keyboard_state`
  читает DOM-клавиатуру, а без `MTWebInput` (Node-тесты) — виртуальные ключи
  `hid__virtual_set_keys`.
- `web/mt_web_input.js`: WebHID (`requestDevice` с фильтрами usage 0x01/0x04,
  0x05, 0x06, 0x02; `inputreport` → последние 19 Б; приоритет свежему WebHID);
  Gamepad (`getGamepads`, Mode 2: правый стик — roll/pitch, левый — yaw/газ,
  кнопка A → бит 0 ARM, троттлинг отчёта 8 мс); клавиатура (W/S/A/D, Q/E,
  Shift/Ctrl, 1/2/3) с игнорированием полей ввода и сбросом по blur.
- Рантайм добавляет в профиль ARM-свитч (кнопка 0 → AUX1), если профиль без
  свитчей — иначе free-flight не армится. Публичный `include/mt_api/platform_hid.h`
  не менялся; новые web-hooks объявлены в `platform_hid_internal.h`.

### 1.4. Браузерное хранилище настроек
- `src/app/app_web_storage.c/.h`: изолированный адаптер с колбэками IO
  (`get`/`set`) и ключами `fuckpv.ui.v1`, `fuckpv.graphics.v1`,
  `fuckpv.calibration.v1`; сериализация/разбор:
  - UI — `ui_settings_export` + разбор плоских ключей и `ui_settings_clamp`;
  - графика — существующие `app_graphics_build_json` / `app_graphics_parse_json`;
  - калибровка — `input_profile v1` (`hid_profile_from_json`) и сериализация
    активного `hid_profile` (совместима с `app_settings_save_hid_profile`).
  Повреждённый ключ → дефолты в памяти, флаг `corrupt_*`, ключ не перезаписывается;
  ошибки чтения/записи/квоты учитываются в `errors`, `save` возвращает `-1`;
  desktop-файлы и формат настроек не менялись. В браузере IO привязан к
  `web/mt_web_storage.js` (`localStorage`, `readCString`/`writeCString`,
  in-memory fallback, лимит 64 КиБ, перехват `QuotaExceededError`).
- **Ограничение/открытый вопрос:** финальная модель настроек дронов (T-218) и
  мульти-устройственная калибровка settings_calibration v2 (T-144) ещё не
  приняты для web; адаптер хранит один активный `hid_profile` и не заменяет
  T-218/T-217/T-144.

### 1.5. HTML-оболочка, бандл, CI
- `web/mt_web_shell.html`: canvas 1280×720, статус, `#error`, журнал, кнопки
  подключения WebHID (`#btn-hid`), сохранения настроек (`#btn-save`), ссылки
  уровней (`?level=…`), подсказки ввода; подключает `mt_web_bridge.js`,
  `mt_web_input.js`, `mt_web_storage.js`, `mt_web_app.js` и `{{{ SCRIPT }}}`.
- `web/mt_web_app.js`: сценарий запуска (runtime_init → UI-ассеты → пресет →
  уровень через `MTWeb.loadLevelFromUrl` → runtime_start → rAF-цикл
  `_mt_web_frame(dt)`), обновление статуса через `_mt_web_get_status` (буфер
  64 Б), показ ошибок через `_mt_web_last_error`, сохранение настроек по
  `visibilitychange`/`beforeunload`.
- `scripts/package_web_bundle.py`: копирует 4 JS-файла, контракт `abi_version=2`
  + `input_js/storage_js/app_js/runtime_symbol`; детерминизм и бюджеты сохранены.
- `scripts/check_web_bundle.py`: обязательные 4 JS, HTML-ссылки, токены новых JS,
  новые экспорты C ABI; бюджет бандла ~11,44 МиБ (лимит 100 МиБ), wasm ~1,29 МиБ
  (лимит 12 МиБ).

## 2. Файлы T-231
- Новые: `src/app/mt_web_runtime.h/.c`, `src/app/app_web_storage.h/.c`,
  `web/mt_web_input.js`, `web/mt_web_storage.js`, `web/mt_web_app.js`,
  `tests/unit/test_web_runtime.c`, `tests/tooling/web_runtime_test.js`,
  `tests/tooling/test_web_runtime.py`, `docs/handoff/web_runtime.md`.
- Изменённые: `src/app/mt_web.h/.c`, `src/platform/mt_platform.c`,
  `src/platform/hid/platform_hid_backend_web.c`, `src/platform/hid/platform_hid_internal.h`,
  `src/render/rr_gl_loader.c`, `src/render/rr_gl.h`, `src/render/rr_core.c`,
  `web/mt_web_bridge.js`, `web/mt_web_shell.html`, `CMakeLists.txt`,
  `scripts/package_web_bundle.py`, `scripts/check_web_bundle.py`,
  `tests/tooling/test_web_bundle.py`, `docs/handoff/{mt_app,platform_hid,render_retro,ci_testing}.md`.
- Не менялись: `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md`, desktop-форматы настроек, дефолты T-229.

## 3. Проверки (фактические)
- `cmake --preset wasm-release` + `cmake --build build/wasm-release -j 4` — OK;
  `ctest --test-dir build/wasm-release --output-on-failure -LE slow` — 77/77 PASS.
- `scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle
  --require-levels race_ring,bando --size-report scripts/size_report.py` — OK
  (checks=352, 40 файлов, 11.44 МиБ, память 64/256 MiB).
- Desktop: конфигурация `windows-clangcl` локально потребовала `CXX=clang-cl`
  (иначе CMake берёт clang++ для SDL и падает на mixed frontend); сборка
  `cmake --build --preset windows-clangcl` — OK; полный default
  `ctest --test-dir build/windows-clangcl --output-on-failure -LE slow -j 4` —
  95/95 PASS.
- Гейты: `check_deps` OK; `check_flags` wasm (142 файла, emcc) и desktop
  (143 файла, clang-cl) OK; `check_symbols` desktop OK; `check_symbols` wasm —
  PENDING (нет `wasm-objdump` в окружении); `check_mojibake` OK; `git diff --check` — чисто
  (только предупреждения LF→CRLF).
- JS-тесты: `web_runtime_js_test` — PASS (71 проверка, Node без npm).

## 4. Ограничения и открытые вопросы
1. **Реальный браузерный smoke:** локальный headless Chrome в этом окружении
   завершается ошибкой `Multiple targets are not supported in headless mode`
   (exit 13), поэтому визуальная сцена в Chrome/Edge 110+ не проверялась
   запуском; проверены wasm-сборка, статика/бандл-гейты и JS-тесты. Нужен
   ручной/автоматизированный прогон на машине с видимым Chrome/Edge (WebGL1,
   `requestAnimationFrame` в видимом окне, WebHID с физическим пультом и
   Gamepad API).
2. **T-230 (форматы текстур):** рантайм использует существующий `rr_upload_level`
   и форматы `.mtlvl` v1 (RGB565/RGBA4444/R8); конвертеры T-230 не дублировались.
   Если T-230 изменит форматы/загрузчик — интеграционный стык один:
   `mt_web_rt_set_level` / `rr_upload_level`.
3. **T-218/T-217:** адаптер настроек изолирован и хранит один `hid_profile`;
   финальная модель дронов и мульти-устройственная калибровка — открытый вопрос.
4. **Звук:** в MVP отсутствует (B: звук после MVP), web-рантайм его не подключает.
5. **Память/ошибки:** лимит `.mtlvl` 64 МиБ (fetch-мост), память 64/256 МиБ,
   рост памяти разрешён; ошибки WebGL/конфигурации/сети/формата отображаются в
   `#error`, без падения страницы.
6. **WebHID:** запрос устройства требует DOM-жеста (кнопка «Подключить пульт») и
   secure context (HTTPS/localhost); при отсутствии — fallback Gamepad →
   клавиатура; калибровка не блокирует keyboard fallback.

## 5. Сборка/запуск локально
```bash
cmake --preset wasm-release && cmake --build build/wasm-release -j 4
# статический сервер над бандлом:
python -m http.server 8000 --bind 127.0.0.1 --directory build/wasm-release/web-bundle
# открыть в Chrome/Edge 110+: http://127.0.0.1:8000/index.html
# ?level=levels/race_ring/race_ring.mtlvl (по умолчанию) или levels/bando/bando.mtlvl
```

## 6. T-250 — доделать WASM до паритета (WebHID/фокус/UI/localStorage)

**Дата:** 2026-12-31. **Ветка:** `task/T-250-web-finish`. **Зона:** Web/Platform/UI.

- **WebHID-путь:** `web/mt_web_input.js` разбирает `device.collections/inputReports`
  (usage page 1 оси 0x30..0x37 signed/unsigned, page 9 кнопки) и нормализует
  каждый `inputreport` в EdgeTX Classic 19 Б; `open()` ожидается до приёма отчётов
  (`opened`/`pending`), устройство попадает в перечисление только после открытия.
  `hid__web_poll` → `platform_hid` → RC/FC; `mt_web_rt_frame` раз в 0.5 с сверяет
  перечислимые устройства и переоткрывает backend (WebHID → Gamepad → keyboard),
  `mt_web_status.input_source`/`mt_web_get_hid_info` отражают реальный open и данные.
  `disconnect` снимает устройство, даёт `lastError` «WebHID: пульт отключён» и
  возвращает keyboard fallback; `navigator.hid` нет → понятная ошибка без падения.
  Без дескриптора — raw 19-байтовый fallback. Калибровка/профиль: мастер
  `CALIBRATION`/`BINDINGS` открывается из SETTINGS, `hid_poll_raw` получает raw-сэмплы
  из того же нормализованного отчёта; профиль/калибровка сохраняются в
  `fuckpv.calibration.v1`, при загрузке `hid_set_profile`.
- **Фокус canvas/клавиатура/мышь:** `#canvas tabindex="0"`; клик по canvas
  фокусирует его и включает захват клавиатуры (Pointer Lock не используется),
  keydown/keyup на `window` только при захвате, `preventDefault` для игровых/UI
  клавиш; `blur` canvas очищает нажатия, потеря фокуса окна → `window_focus=0`
  (UI auto-pause в FLIGHT) и сброс клавиш. Указатель/клики/wheel canvas →
  `_mt_web_ui_pointer` (очередь событий в C, клик не теряется) → hit-test UI.
- **Паритет UI:** default запуск без `?level=` открывает MAIN (каталог из
  `manifest.json` + `level.i18n.json` + пресетов); `?level=` сохранён как прямой
  запуск. JS-действия `_mt_web_get_action/_mt_web_action_finish` загружают
  выбранные уровень/пресет (fetch) и строят сцену; доступны MAIN/LEVELS/FLIGHT/
  PAUSE/SETTINGS/CALIBRATION/BINDINGS/RESULTS/модалки, выбор уровня/пресета,
  настройки, пауза/выход/выход из приложения; рендер меню — `rr_render_ui_only`,
  в FLIGHT — мир+OSD+UI с применением `ui_gfx_get` (FOV/tilt/OSD/readable).
  **Ограничение паритета desktop:** `GARAGE` в текущем desktop UI отключён
  (POST-MVP, строка PAUSE disabled) и `OSD_MENU/CMS` не имеет перехода в
  `mt_app.c` (CMS всегда 0) — web повторяет текущее поведение desktop, отдельных
  post-MVP переходов не добавлено; экраны остаются в `ui_layer` и отрисуются при
  `ui_go`.
- **localStorage:** ключи `fuckpv.ui.v1`, `fuckpv.graphics.v1`,
  `fuckpv.calibration.v1` (версии сохранены). UI JSON расширен обратно
  совместимыми полями `a11y_flicker_reduce/a11y_flashes/flight_log/vtx_*`
  (`ui_settings_export`-формат не менялся). Сохранение синхронизирует текущие
  UI/GFX/VTX/a11y и активный `hid_get_profile()`; повреждённый ключ при загрузке
  даёт дефолты и **не перезаписывается** ни загрузкой, ни сохранением.
- **Проверки:** wasm build + `ctest --test-dir build/wasm-release -LE slow` —
  **78/78 PASS**; desktop build + `ctest --test-dir build/windows-clangcl -LE slow
  -j 4` — **96/96 PASS**; `web_runtime_js_test` PASS; `browser_e2e.js` в реальном
  headless Chrome — **PASS 56/56** (WebHID-мок с дескриптором/дисконнектом,
  клавиатура/фокус/preventDefault/blur, клики/UI-навигация, MAIN/LEVELS/SETTINGS/
  CALIBRATION/BINDINGS/PAUSE/модалки/выход, localStorage reload/повреждённый ключ,
  рендер). `check_web_bundle` OK, `check_deps` OK, `check_flags` wasm (142)/desktop
  (143) OK, `check_symbols` desktop OK, wasm PENDING (нет `wasm-objdump`),
  `check_mojibake` OK, `git diff --check` чисто.
- **Ручная проверка PO (физического пульта в окружении нет):** подключение реального
  ELRS/EdgeTX через WebHID (дескриптор конкретного устройства, оси/кнопки/калибровка
  мастера до сохранения), поведение при отключении кабеля и настройка `fuckpv.*`
  в реальном Chrome/Edge. Мок покрывает requestDevice → open → inputreport →
  нормализацию → platform_hid → RC/FC и disconnect.

---

## T-218 (2026-12-31): per-drone профиль управления в web-хранилище (ADR-047)

- **Ключ:** `fuckpv.drone_control.v1` (`APP_WEB_STORAGE_KEY_DRONE_CONTROL`) — карта всех профилей управления + активный `drone_id` (`{"format_version":1,"$schema":"urn:fuckpv:schema:drone_control_store:v1","active_drone_id":"…","profiles":{…}}`), функции `app_web_storage_load_drone_control/save_drone_control` в `app_web_storage.c` через общий IO-механизм и `web/mt_web_storage.js`. Существующие ключи `fuckpv.ui/graphics/calibration.v1` не менялись.
- **Применение:** `mt_web_runtime.c` при загрузке настроек читает ключ; в `rt_build_scene` после `fc_create/fc_reset` применяет активный профиль к in-memory BF (`app_drone_control_apply_to_fc`, без reboot/файлового NVM) при старте/смене дрона. Нет файлового NVM: профиль живёт в `localStorage`.
- **Обработка ошибок:** отсутствие ключа → дефолтный профиль 5" без предупреждения; повреждённый ключ/неизвестная версия → дефолт + `corrupt_drone_control=1`, `drone_warn`/`warn`, ключ **не перезаписывается**; ошибка записи/квота → `-1`, `errors++`, `saves` не растёт.
- **Тесты:** `web_runtime_unit` (save/load/active/профиль, corrupt+warning+no overwrite, отсутствие ключа, квота, неизменность ui/gfx/cal ключей); `check_mojibake` OK.

## T-219 (2026-12-31): UI/смена дрона и активный профиль в web (ADR-047)

- **Старт/перезагрузка страницы:** `mt_web_rt_settings_load` читает `fuckpv.drone_control.v1`; `rt_setup_ui` выбирает пресет по `active_drone_id` (индекс в каталоге), `rt_build_scene` применяет активный профиль к in-memory BF (`rt_apply_stored_drone_control`, `app_drone_control_apply_to_fc`, без reboot/файлового NVM). Повреждённый/недоступный ключ → дефолт 5" + `drone_warn`/предупреждение, ключ не перезаписывается, падения нет; существующие `fuckpv.ui/graphics/calibration.v1` не меняются.
- **Смена дрона:** при `UI_REQ_APPLY_PRESET` / загрузке уровня активный `drone_id` берётся из выбранного пресета (`rt_set_active_drone`): профиль из карты или дефолт класса, `active_drone_id` и карта сохраняются в `fuckpv.drone_control.v1`; при наличии FC профиль сразу применяется (live, disarm). Страница после перезагрузки сохраняет активный дрон/профиль.
- **Редактирование/сохранение:** тот же приватный подэкран UI (`ui_control_info` / события `0x1400..0x1435`) обрабатывается в `mt_web_runtime.c` (`rt_control_ui_event`): правка черновика → dirty; «Применить» → live-apply/readback/rollback в in-memory BF, обновление профиля в карте + сохранение ключа; «Отменить/Сбросить/Обновить/Открыть» — discard/reset/refresh из BF (BF wins: карта обновляется из фактических PG с `external_change`). `mt_web_rt_settings_save` сохраняет карту/active id вместе с остальными ключами. Dirty-подтверждения при смене дрона/выходе общие (UI-слой).

## T-250 (2026-12-31): исправления паритета WASM/desktop

- **Колесо мыши:** знак `wheel` в `web/mt_web_app.js` приведён к desktop/SDL (`deltaY>0` — вниз): фокус/скролл во всех экранах идут в ту же сторону.
- **Калибровка web:** web-профиль без `layout_override` получает EdgeTX Classic layout по умолчанию (`hid__default_layout`); `app_web_storage_cal_to_json` сохраняет `layout_override` (8 осей) и свитчи, поэтому мастер калибровки завершается (`hid_calibration_finish`), профиль сохраняется в `fuckpv.calibration.v1` и восстанавливается после reload.
- **Клавиатура/мастер калибровки:** клавиатурный fallback даёт сырые сэмплы на экранах CALIBRATION/BINDINGS через `hid__keyboard_poll_raw` (web и desktop), не блокируя `hid_poll_raw`.
- **ARM/AUX1:** WebHID/Gamepad/клавиатура → ARM-свитч на AUX1 работает после калибровки (проверено `armed=1/0`); gamepad pitch инвертирован к desktop-конвенции (стик вверх = рост канала).
- **Сборка:** генерация `drone_control_shipped_data.h` T-219 вынесена из `if(NOT EMSCRIPTEN)` и добавлена в зависимости целей — WASM-сборка из чистого worktree больше не падает.
- **ABI/наблюдаемость:** в приватную `mt_web_ui_info` добавлено поле `armed` (struct_size 368); JS/оболочка и e2e обновлены.
- **Тесты:** `browser_e2e.js` — 70+ проверок (меню/оба уровня, колесо MAIN/LEVELS, калибровка+save/reload, ARM WebHID, gamepad pitch); `web_runtime_unit` (layout/switches roundtrip); `platform_hid_unit` (keyboard raw stream); WASM ctest 80/80 PASS, desktop `mt_app_e2e` PASS.
- **Указатель/свитчи (продолжение T-250):** web/desktop передают в `ui_pointer_process` сырые пиксели (маппинг в virtual 1280×720 один — в UI); первая стабильная маска свитчей HID задаёт базовую линию без CONFIRM/BACK (`switch_mask_ready`), поэтому преднажатый ARM/AUX на пульте PO не уводит меню на старте.
- **Универсальный AUX/ARM:** `hid__fill_auto_switches` (`platform_hid.c`) заполняет доп. оси (4..7) и кнопки (до 24 в WebHID/Gamepad) в AUX-каналы, объединяя несколько источников одного AUX через OR/max; привязки к модели пульта нет.
- **Уровни:** `tools/mtlvl_web.py` (safe) даёт побайтовый паритет секций/лайтмапов и пикселей декодированных DXT1-текстур с desktop; `test_mtlvl_web.py` сверяет оба реальных уровня. `browser_e2e.js` изолирует физический пульт хоста от gamepad-сценариев; итог финального прогона — 84/84 PASS. PID-BACK при dirty возвращает на вкладку DRONE/VTX, сохраняя dirty; подтверждение выхода kind=2 открывается из настроек (паритет с desktop T-219).
- **Универсальный WebHID-дескриптор (T-250, fix `fix/T-250-universal-aux-webhid`):** `web/mt_web_input.js` извлекает page/usage из 32-битных combined usages (`0xPPUUUU = page<<16 | usage`), учитывает `item.usagePage`/унаследованный `col.usagePage`, диапазоны `usageMinimum/Maximum`, `usages`, `reportId`, constant-паддинг, битовые смещения/размеры и signed-оси; кнопки page `0x09` (до 24) и оси page `0x01`/`0x02` usage `0x30..0x37` (до 8) нормализуются в канонический 19-байтовый EdgeTX Classic. Для реального дескриптора Radiomaster Pocket (collection usagePage=1 usage=5, combined usages `0x90001..0x90018` / `0x10030..0x10037`, reportId=0, 24 кнопки + 8 осей 0..2047) нормализация байт-в-байт совпадает с raw-отчётом, включая оси 4..7; нераспознанные/нестандартные устройства остаются на raw-фолбэке. Тесты — `web_runtime_test.js` (реальный дескриптор + synthetic reportId/4/8 осей/8-bit/signed/constant/nested/raw fallback).
- **Аддитивный auto-AUX (T-250):** `hid__fill_auto_switches` больше не сбрасывает свитчи и вызывается всегда: явные пользовательские привязки сохраняются, оси 4..7 → AUX1..4 и кнопки добавляются без дублей `source/index` в пределах `HID_MAX_SWITCHES=8`; при нехватке слотов работает эквивалентный fallback в `hid_sample_from_raw`. Старый `fuckpv.calibration.v1` со `switch_count=1` (ARM на button0) после загрузки получает оси 4..7 без потери калибровки/привязки; ARM снимается явным AUX low (защита `fc_betaflight.c` не отключена). Тесты — `platform_hid_unit` (`test_auto_aux_additive`), `web_runtime_unit` (миграция сохранённого профиля).
- **Приоритет web-источника (T-250):** при доступном/открытом WebHID активным выбирается WebHID (Gamepad — fallback, клавиатура — последний fallback); устаревший `hp_pref_path` Gamepad сбрасывается/перезаписывается выбранным путём, `input_source` и статус `ввод:` показывают WebHID; при отключении WebHID рантайм возвращается на Gamepad/клавиатуру. Чистый селектор `hid__web_pick_device` (внутренний API) покрыт `platform_hid_unit`/`web_runtime_unit`.
- **Полётный путь и калибровка (T-250, `fix/T-250-flight-calib-parity`):** `web/mt_web_input.js` `takeReport` удерживает WebHID активным, пока устройство открыто: между его отчётами возвращается 0 (ядро держит сэмпл через ZOH), Gamepad не перебивает WebHID и используется только после disconnect. `src/app/app_rc_map.h` — общий desktop/web RC-маппинг (`hid_to_rc` → `stick_mode` Mode 1..4, включая Mode 4 в web, → `rc_frame_to_fc` AETR + 16 каналов). `mt_web_hid_info.fc_rc_us[16]` (struct_size 484) отдаёт все каналы на входе FC; JS/e2e читают `fcRcUs`. `mt_web_ui_select`/`mt_web_rt_ui_select` синхронизируют выбор UI с загруженным по URL уровнем/пресетом — заголовок HUD и подпись паузы совпадают с desktop.
- **ARM свежего полёта:** `fc_betaflight.c` при `arm_lock=0` и AUX1 high на старте снимает boot/RXLOSS-защёлку `ARM_SWITCH` (`unsetArmingDisabled`) при чистом наборе прочих флагов и отпускает AUX1 (синтетический low→high) — ARM работает и в desktop, и в web; при `arm_lock` (crash/respawn/quick restart) защита прежняя: web сбрасывает `fc_force_disarm` при crash и в `rt_reset_flight_state`, вызывает `fc_on_respawn` при respawn.
- **Тесты:** `test_t250_flight_rc_map_modes` (`web_runtime_unit`), `test_t250_calibration_to_flight_rc` (`platform_hid_unit`: инверсия/центр/мёртвая зона/trim → FC, AUX1..4), `test_fc_sitl_bf_smoke` (свежий ARM при AUX1 high), `web_runtime_test.js` (sticky WebHID против конфликтующего Gamepad), `browser_e2e.js`: сценарии `flight_parity_pocket` (Pocket-мок 19 Б + конфликтующий Gamepad, ARM/AUX1..4, Mode 4) и `legacy_profile_flight` (старый `fuckpv.calibration.v1` без `layout_override`), итог 97/97 PASS; e2e Chrome запускается с `--use-angle=swiftshader` для стабильного headless WebGL1. Скриншоты desktop и WASM сверены для одинаковых состояний (меню/настройки/калибровка/привязки/полёт/пауза, в пределах платформенных различий).
- **Выбор уровня в direct `?level=` и визуальный паритет (T-250, `fix/T-250-level-parity-visual`):** после перехода каталога обоих уровней (`ui_levels_set` с двумя записями, порядок manifest: bando, race_ring) прямой запуск `?level=…` (кнопки оболочки Race Ring/Bando) не синхронизировал `uist.level_id/level_cursor` — HUD показывал «Бандо: Цех 9» для race_ring, из-за чего принимался за кривой рендер bando (плоская земля, белый куб-склад, редкие ворота). Добавлен экспорт `_mt_web_select_level_path(path)` (вызывается из `loadLevelPath` в `web/mt_web_app.js`: ищет путь в каталоге, ставит `uist.level_id` и `level_cursor`; ведущий `/` допускается). Покрыто `web_runtime_unit` (`test_level_selection_sync`) и `tests/e2e/level_parity.js`.
- **Паритет рендера desktop↔web:** добавлен тестовый экспорт `_mt_web_parity_render_cam(x,y,z,yaw,pitch,fov)` (камера как `mt_test_frames`, MEDIUM/100 % RT, clean-аналог, post по умолчанию без OSD/UI). `tests/e2e/level_parity.js` проверяет direct-запуск обоих уровней (UI-идентичность) и сравнивает web-кадры всех 7+7 камер с desktop-эталонами `tests/fixtures/web_parity/*.png` (320×180 RGB, `mt_test_frames --camera-profile none --profile clean --no-osd`, пороги mean abs diff ≤3.0 и |Δ|>16 ≤2 %); фактические расхождения ≤0.75/0.44 %. Desktop-уровни `levels/` не менялись; web-вариант `mtlvl_web.py` на desktop-рендере пиксельно совпадает с исходным.

## T-255 (2027-01-01): настройки звука в web-хранилище (`fuckpv.audio.v1`)

- `app_web_storage.c/.h`: новый ключ `fuckpv.audio.v1` (рядом с `fuckpv.ui.v1`/
  `fuckpv.graphics.v1`/`fuckpv.calibration.v1`) с тем же JSON/валидацией
  `app_audio_build_json/parse_json`, что и desktop `settings_audio.json`; отсутствие → дефолты,
  битый ключ → дефолты в памяти и `corrupt_audio=1` без перезаписи (при загрузке и при
  сохранении остальных ключей). Формат `fuckpv.ui/graphics/calibration.v1` не менялся.
- `mt_web_runtime.c`: применение `ui_audio_set` в `rt_setup_ui`/`mt_web_rt_settings_load`,
  синхронизация `ui_audio_get` в `rt_sync_storage_from_runtime`, сохранение ключей при событиях
  звука (`rt_audio_ui_sync`: `0x1600+field`/`0x1621`); UI-подэкран и клавиши общие с desktop.
- Проверки: `web_runtime_unit` (`test_t255_audio_key`: roundtrip/валидация/независимость
  ключей/битый ключ/отсутствие — PASS, 185 checks); `mt_app_smoke`/`mt_app_e2e` PASS;
  `check_mojibake`/`check_deps`/`check_flags`/`git diff --check` PASS. WASM-сборка
  (`cmake --preset wasm-release`, цели `mt_web`, `test_ui_layer`, `test_app_audio`,
  `test_web_runtime`) — PASS; WASM ctest `ui_layer_unit`/`app_audio_unit`/`web_runtime_unit`
  — 3/3 PASS. Браузерный e2e (`browser_e2e.js`) не пересобирался/не запускался в этой
  задаче — PENDING (нужен WASM-бандл и Chrome; ключ `fuckpv.audio.v1` покрыт unit-тестом).

## T-259 (2027-01-01): WebAudio-вывод as_render и интеграция звука в web-рантайм

- Подробности, выбор AudioWorklet (MessagePort без SAB/COOP) / fallback ScriptProcessor,
  маппинг `fuckpv.audio.v1` → `as_config`/`as_drone_desc`, телеметрия/события/удары,
  фокус/видимость/пауза, упаковка и проверки — `docs/handoff/audio_web.md`.
- `mt_web_core` линкует `audio_synth`; новые экспорты `_mt_web_get_audio_info`,
  `_mt_web_audio_set_page_state`, `_mt_web_audio_sync`, `_mt_web_audio_render`; в
  `web-bundle`/`manifest.json` добавлены `mt_web_audio.js` и `mt_web_audio_worklet.js`.
- WASM unit: `test_web_audio` PASS (64 checks), `test_web_runtime` PASS (185 checks); e2e
  `tests/e2e/web_audio_e2e.js` — PASS 23/23 (Chrome headless; акустический вывод не
  проверяется, см. ограничения в `audio_web.md`).

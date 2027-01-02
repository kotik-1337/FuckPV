# handoff: mt_app — Stage 4: сценарий, UI/HID/OSD, настройки (T-076, ADR-037)


> **Актуальное состояние (T-135, 2026-12-22):** разделы ниже — исторические срезы по
> задачам; итоговые дефолты и поведение приложения: профиль ADR-040 (`tune=0`, единый газ
> `MT_SIM_FC_HOVER_THROTTLE_US=1242`, таймлайн ARM 5200 / газ 5800, `FC_GYRO_ICM42688P` +
> `FC_IMU_INTERNAL` — T-134), калибровка HID по устройствам с блокировкой
> неоткалиброванного пульта (T-144), HID hot plug и безопасное состояние (T-145).
> Golden/fixture в T-135 не перегенерировались (историческое: `hover_fc` `0x3aa251d1f7b2bc05`,
> `hover_bf` `0x1de1f2f6b52d129d`; см. `docs/handoff/fc_sitl.md`, раздел T-135). Актуально на
> 2027-01-02 (T-002-frames-fix, `b574b8c`, расширение `pt_hash`): `hover_bf`
> `0x3df5f957218af683`, `hover` `0x00ffe912330d844a`, `step` `0x6f96984e072492db`,
> `free_fall` `0xe2330cbc2a017189`, `terminal` `0xc6e0a7c0b32784c1`, `crash`
> `0x5797a9ca043029c2`; `hover_fc` и cleanroom удалены T-213 (`0c85522`, ADR-045); 6 пресетов
> (включая tinywhoop 75 мм — T-007-frames-fix).
> `docs/STATUS.md` и `docs/ORCHESTRATOR_LOG.md` обновляет оркестратор.

**Состояние (T-076, историческое):** `mt_app` интегрирует `ui_layer` v2 (`src/ui`) и
`platform_hid` в видимом окне SDL3/GL и в headless. Сценарий Stage 4:
MAIN → LEVELS → пресет → уровень → FLIGHT (UI+OSD+стики+темпы) → PAUSE/модалка
→ выход/возврат; ввод клавиш/указателя SDL3 → `ui_input_frame` → `ui_requests`
и HID-профиль → `hid_inject_sample` → `hid_to_rc` → `rc_frame_to_fc` →
`fc_set_rc` → `cp_step`/`fc_step`; UI-команды `ui_emit` рисуются в `RR_PASS_UI`
через страйки шрифта `render_retro`; сохранение `settings_ui.json` и экспорт
`input_profile_custom.json`; сценарий калибровки/биндингов; `mt_app_e2e`.
`include/mt_api/*`, `research/`, `src/ui/*`, `src/platform/hid/*`,
`assets/ui/*`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не менялись;
новых зависимостей нет.

## Файлы T-076

- `src/app/mt_app.c` — Stage 4: CLI-флаги сценариев/настроек/HID/ввода,
  `app_ctx`, загрузка UI-ассетов, HID-профиль (v1) через `hid_get_profile`/
  `hid_inject_sample`, тик `hid_tick_begin → hid_to_rc → rc_frame_to_fc →
  fc_set_rc → cp_step → mt_sim_fc_fill_sensors → fc_step`, `ui_build`/`ui_emit`
  в `RR_PASS_UI`, обработка всех `UI_REQ_*`, OSD `osd_sync`, скриншоты PNG,
  сводка `mt_app: OK ...`, e2e-диагностика (`SCREEN/REQUEST/LEVEL/...`).
- `src/app/app_settings.c/.h` — `settings_ui.json` (format_version 1:
  `lang`, `units`, `hud_scale_pct`, `osd_alpha_pct`, `show_hints`, `show_fps`,
  `invert_stick_y`, `deadzone_permille`, `repeat_delay_ms`, `repeat_rate_ms`,
  `flags`, `stick_mode`, `show_stick_indicators`); атомарная запись `.tmp`;
  экспорт HID-профиля v1 (`urn:fuckpv:schema:input_profile:v1`, match/report/
  layout_override/channels/switches, пропуск каналов `src_axis==0xFF`).
- `src/app/app_ui_assets.c/.h` — загрузка `assets/ui/manifest.json` + 9 `.r8`
  страйков + `ui_panels.rgba` (128×32 RGBA4444) + `ui_icons.rgba` (128×128
  RGBA4444), конвертация в RGBA8, `rr_upload_texture`,
  `rr__ui_font_register`, тема (`ui_theme`), освобождение.
- `src/render/rr_ui_font.h` — приватный интерфейс регистрации страйков
  (`rr_ui_font_strike`, `rr__ui_font_register/reset`).
- `src/render/rr_core.c` — `RR_CMD_TEXT.material` может задавать id текстуры
  страйка (R8-атлас), `ui_font_find/glyph/quad/utf8`, `ui_emit_font_text`;
  `material==0` — прежний путь OSD (`g_osd.atlas_tex`), golden-контракты не
  затронуты.
- `src/platform/mt_window_sdl.c/.h` — расширенные события: `mt_app_events`
  (`key_count/keys[]`, `pointer_*`), `mt_app_key_event` (UP/DOWN/LEFT/RIGHT/
  CONFIRM/BACK/PAUSE/RESTART/TAB_PREV/TAB_NEXT/DELETE/PAGE_UP/PAGE_DOWN/LANG/
  OSD_TOGGLE/DEBUG), `mt_app_key_code`, SDL3 + fallback мыши, `map_sdl_key`.
- `CMakeLists.txt` — `mt_app` += `app_settings.c`, `app_ui_assets.c`, include
  `src/ui`, линковка `ui_layer`, `platform_hid`, дефайны `MT_LEVELS_DIR`,
  `MT_ASSETS_UI_DIR`; ctest `mt_app_e2e`.
- `tests/tooling/test_mt_app.py` — режимы `headless|gl|e2e`; `run_e2e()`
  (8 блоков, 140 проверок): stage4, select/select-start, stage4-bando (без
  `--frames` — проверяется дефолт 140), settings (save/reload/corrupt),
  передаётся ctest из `${MT_FC_BACKEND}`; GL-режим расширен
  stage4-проверками.
- `docs/handoff/mt_app.md`, `docs/perf/mt_app.md`.

## CLI (`mt_app`)

```text
mt_app [--level <file.mtlvl>] [--preset <file|3|5|7>]
       [--width W] [--height H] [--frames N]
       [--headless | --smoke]
       [--scenario none|stage4|stage4-bando|settings|calib|input|quit|select]
       [--settings <file>] [--no-save]
       [--hid-profile <file>] [--hid-profile-out <file>]
       [--input auto|synthetic|keyboard]
       [--screenshot <out.png> [--force]]
       [--vsync 0|1] [--osd-readable] [--throttle-us N] [--help]
```

- `--level/--preset/--width/--height/--frames` — как в T-075; `--headless`/
  `--smoke` — без окна и GL (тот же сценарий/UI/HID/тик/OSD-контракт); в
  headless без явного `--settings` сохранение настроек отключено
  (`settings_source=disabled`).
- `--scenario none|stage4|stage4-bando|settings|calib|input|quit|select` —
  детерминированные таблицы клавиш по кадрам (`g_keys_*`): stage4 (140
  кадров: MAIN→LEVELS→пресет→FLIGHT→PAUSE→модалка→MAIN), stage4-bando (140,
  уровень `bando`: выбор 3" 10–25, полёт, PAUSE 98–99, выход из модалки
  104–111, возврат в MAIN 114–117), settings (50: вкладки/язык/единицы/HUD/
  режим стиков/BINDINGS), calib (100: калибровка→бинд→сохранение профиля),
  input (80: навигация/язык/OSD toggle/пауза), quit (30: модалка выхода и
  `QUIT_APP`), select (60: выбор без старта до кадра 49, явный CONFIRM на 50).
- `--settings <file>` — путь `settings_ui.json` (по умолчанию
  `settings_ui.json`); `--no-save` — отключить запись (`UI_CFG_NO_SAVE`).
- `--hid-profile <file>` / `--hid-profile-out <file>` — входной HID-профиль
  (по умолчанию `presets/input_profile_elrs.json`) и файл экспорта (по
  умолчанию `input_profile_custom.json`).
- `--input auto|synthetic|keyboard` — реальный HID AUTO / синтетический
  timeline (для сценариев) / клавиатурный fallback.
- `--screenshot <png>` — RGB8 PNG последнего кадра (окно+GL, требует
  `--frames N>0`), атомарная запись через `.tmp`, существующий файл без
  `--force` → exit 3; `--vsync 0|1`, `--osd-readable`, `--throttle-us N` — как
  в T-075.

Коды возврата: `0` ok; `1` аргументы/формат/рендер; `2` SDL/GL недоступны;
`3` IO (нет уровня/пресета, не пишется/существует скриншот); `4` внутренняя
ошибка/память.

## Сценарий и UI/HID (Stage 4)

- Тик 8 кГц: `hid_tick_begin` → `hid_to_rc` → `rc_frame_to_fc` (swap throttle/
  yaw) → `fc_set_rc` → `cp_step` (DShot от FC(T−1), `dshot_valid=0x0F`) →
  `mt_sim_fc_fill_sensors` → `fc_step`; вне полёта инжектится нейтральный
  HID-сэмпл (`raw_fill(&r,NULL)` + `hid_inject_sample`) — HID остаётся
  подключённым (`hid_connected=1`) на экранах меню. При CALIBRATION/BINDINGS
  HID-тик отключён.
- Ввод: события SDL3 (`mt_app_events`: клавиши/указатель/колесо) → при
  необходимости повтор (repeat delay/rate) → `ui_input_key`, указатель →
  `ui_input_frame.pointer`; `app_ui_hid_sample` отдаёт HID-сэмпл в
  `ui_input_frame.hid`; ответы `ui_layer` — `ui_poll_events` → `ui_requests`
  (`REQUEST bits=...`) → `app_process_requests`: START_LEVEL/PRESET/ARM/etc,
  PAUSE/RESUME/EXIT/QUIT, SAVE_SETTINGS, SAVE_HID_PROFILE, CALIBRATION, осд
  toggle, язык; `UI_REQ_SAVE_RECORDS` осознанно no-op (`RECORDS_SAVED ok=0
  skipped=1`).
- UI-кадр: `ui_build` (`ui_frame_in`: tick/дрон/OSD/units/perf/width/height) →
  `ui_emit` в `RR_PASS_UI` (`ui_cmds/quads/texts/text_bytes/hash/dropped/
  overflows` в сводке); текст рисуется страйками шрифта, панели/иконки — из
  `ui_panels.rgba`/`ui_icons.rgba`. OSD-контракт T-078 (`font_rev →
  индикаторы строит `ui_layer`.
- Настройки: `app_settings_load/save` (`settings_ui.json`), сбой/битый JSON →
  дефолты (`settings_lang=0`, `nan=0`); HID-профиль экспортируется при
  SAVE_HID_PROFILE и читается обратно `--hid-profile` (`hid_profile_loaded=1`).
- Калибровка (T-084): `app_calibration_shim` удалён — баг T-074 исправлен в
  `src/ui/ui_calib.c` (`hid_calibration_begin` вызывается один раз при входе в
  мастер; центр и min/max сохраняются через шаги 1→2→…→5; на шаге 5 профиль
  применяется `hid_set_profile` и сохраняется по `UI_REQ_CALIBRATION_SAVE |
  UI_REQ_SAVE_HID_PROFILE`). В логе — `CAL_STEP`/`CAL_COMPLETED result=0`,
  ошибочных `status=2` нет; `mt_app.c` больше не включает `ui_internal.h`.

## Окно, GL-контекст и рендер

- SDL3 окно/GL 2.1 Compatibility (ADR-037), `rr_gl_api_load` через хук
  `mt_platform`, `rr_init` (`GLSL 120`, `RR_QUALITY_MEDIUM`), resize/focus/
  minimized, vsync fallback; `mt_app_gl_smoke` и `mt_app_smoke` сохранены.
- Ассеты UI загружаются до первого кадра: `assets=1`, в GL `gl_assets=1`,
  `asset_vram=12009472` Б (RGBA8-конвертированные страйки/панели/иконки,
  128×32 и 128×128; на диске R8/RGBA4444 компактнее). При отсутствии GL
  (`headless`/virtual-only) `gl_assets=0`, `asset_vram=0`, UI-логика работает.
- Штатный цикл: тик → камера/lens → `video_link` → `ui_build/ui_emit` →
  `rr_render_frame` (оптика → OSD → VTX → грейд/display; UI-команды идут в
  UI-проход) → swap; временный буфер только у скриншота PNG.
- Диагностика (`mt_app:`): `UI screen=... settings=... lang=... preset=...
  level=...`, `HID mode=... profile=... keyboard_fallback=...`, `SCENARIO`,
  `SCREEN from=.. to=..`, `REQUEST bits=0x%08x screen=`, `LEVEL path=.. id=`,
  `PRESET_APPLIED`, `FLIGHT_START`, `PAUSE_TOGGLE`/`RESUME`/`RESTART quick=`/
  `EXIT_FLIGHT`, `QUIT_APP`, `SETTINGS_SAVED path=.. ok=.. skipped=..`,
  `RECORDS_SAVED ok=0 skipped=1`, `CALIBRATION_BEGIN/CANCEL`, `HID_PROFILE_SAVED`,
  `MODAL_OPEN/CLOSE`, `CAL_STEP`, `CAL_COMPLETED`, `mt_app: OK`.

## Отклонения / упрощения T-076

1. `UI_REQ_SAVE_RECORDS` не реализуется (`RECORDS_SAVED ok=0 skipped=1`):
   запись рекордов полёта не входит в срез Stage 4.
   пустая (как в T-075), UI-текст отображается полностью.
3. Реальные SDL-события resize/focus/close не автоматизированы в ctest;
   покрыты кодом и ручными GL-прогонами, headless/e2e покрывает сценарий
   целиком.
4. Сборка без SDL (`-DMT_HID_VIRTUAL_ONLY=1`): окно → exit 2
   `MT-E-GL-UNAVAILABLE`, `mt_app_gl_smoke` SKIP 77; headless/e2e и все
   остальные тесты проходят.
5. В `src/render/rr_core.c` переформатированы только добавленные участки;
   предсуществующие clang-format-отклонения файла не трогались (чтобы не
   раздувать дифф).
6. `app_calibration_shim` удалён в T-084 (фикс `ui_calib.c` принят);
   `tests/tooling/test_mt_app.py` e2e расширен проверками шагов калибровки
   (90 проверок).

## Проверки T-076 (локально, Windows GCC 16.2.0 MinGW, Release/Ninja)

- Default build (SDL3, `C:\Temp\fpv-t076-build`): configure/build PASS;
  `ctest -LE slow -j4`: **53/53 PASS** (включая `mt_app_smoke`,
  `mt_app_gl_smoke` 19 проверок, `mt_app_e2e` 76 проверок).
- Virtual-only (`-DMT_HID_VIRTUAL_ONLY=1`, `C:\Temp\fpv-t076-build-nosdl`):
  build PASS; `ctest -LE slow -j4`: **52/52 PASS**, `mt_app_gl_smoke` SKIP 77.
- `check_deps.py`: OK (14 модулей; WARN: `audio_synth` `src/audio`,
  `platform_fs` `src/platform/fs` отсутствуют — пропущены).
- `check_flags.py`: OK (30 детерминированных файлов, gcc 30; default и
  virtual-only).
- `check_symbols.py --platform windows`: OK (9 библиотек, 62 439 инструкций).
- `check_mojibake.py`: OK (633 файла, 128 бинарных пропущено).
- `clang-format` (LLVM 19.1.7): новые файлы и добавленные участки `rr_core.c`
  чистые; `--dry-run` по новым файлам rc=0.
- Замеры — `docs/perf/mt_app.md`.

### Перепроверка T-084 (2026-12-19, без `app_calibration_shim`)

- Default SDL3 build (`C:\Temp\fpv-t084-build`): configure/build PASS;
  `ctest -LE slow -j4`: **53/53 PASS** (`mt_app_e2e` 90 проверок,
  `ui_layer_unit` 406 проверок).
- Virtual-only (`C:\Temp\fpv-t084-build-nosdl`): build PASS;
  `ctest -LE slow -j4`: **52/52 PASS** (`mt_app_gl_smoke` SKIP 77).
- `check_deps` OK (14), `check_flags` OK (30, обе сборки),
  `check_symbols --platform windows` OK (9 библиотек, 62 439 инструкций),
  `check_mojibake` OK (638 файлов, 128 бинарных), `clang-format --dry-run` OK.

### T-085 + T-087 (2026-12-19, общий срез UI/HID)

- Сценарий `calib` (`g_keys_calib`) обновлён под возврат настроек на ту же вкладку/пункт:
  после калибровки не нужно заново листать вкладки — один `DOWN` до «Привязок» и `CONFIRM`.
- Синтетическая HID-калибровка подаёт 8 сэмплов: центр, все минимумы, все максимумы,
  направления roll+/pitch+/thr+/yaw+, центр — этап 4 закрывает все 4 оси.
- `app_ui_hid_sample` в CALIBRATION не подсовывает устаревший `in->hid` (мастер берёт raw
  через `hid_poll_raw`); `app_inject_frame_hid` формирует полный набор осей.
- `tests/tooling/test_mt_app.py`: e2e calib проверяет открытие/возврат калибровки и
  привязок, 4 калиброванных канала в экспортированном JSON (min/max/center), перезагрузку
  профиля; проверок e2e — 102.
- Проверки: default 53/53 PASS, virtual-only 52/52 PASS, гейты PASS (см. `ui_layer.md` §7).
- Отклонения: реальный Radiomaster Pocket не проверялся; `settings_ui.json` не хранит
  UI-local GFX-настройки (см. `ui_layer.md` §7).

### T-086 (2026-12-19, HR-001-01/02/03)

- **HR-001-01 (выбор без старта).** Поведение `ui_layer` уже click-only после T-085:
  клик по карточке пресета/уровня только меняет `preset_cursor`/`focus`, клавиши
  `UP/DOWN/LEFT/TAB_PREV/TAB_NEXT` — только выбор; `UI_REQ_LOAD_LEVEL` (без
  `UI_REQ_START_FLIGHT`) полёт не стартует. Старт — только явный `CONFIRM`/`RIGHT`
  или клик по кнопке «В ПОЛЁТ» выбранной карточки. В `mt_app.c` добавлен сценарий
  `--scenario select` (выбор → проверка LEVELS без старта → `CONFIRM` на 50 кадре),
  поля сводки `ui_preset`/`ui_focus`/`flight_starts` и e2e-проверки; в
  `tests/unit/test_ui_layer.c` — unit-тест клика по карточкам/кнопке «Старт» и Enter.
  `src/ui/*` не менялся.
- **HR-001-02 (спавн).** `scene_rebind` после чтения `SPWN`/дома ставит центр корпуса
  на опору: raycast вниз по `COLL` уровня (`rr_level_raycast`, fallback `ground_y_m`
  пресета) + `max(body_radius_m, prop_hit_radius_m)`; ориентация yaw из `SPWN`
  сохраняется. Данные уровней/пресетов и `SPWN` не менялись (golden/валидаторы
  уровней не затронуты). Для `race_ring` (`SPWN.y=1.2`) и `bando` (`1.6`) дрон
  стартует на `y≈0.085` (5"), `0.055` (3"), `0.110` (7") и не падает/не респавнится;
  в сводке `SPAWN ... grounded=1`, `spawn_y`, `pos_*`, `vel_y`, `respawns`, `crashes`.
  Проверено headless 3"/5"/7" + bando и 4-секундный полёт 7" (`pos_y=6.76`,
  `vel_y=3.04`, `respawns=0`, `crashes=0`, `nan=0`), а также GL-кадром.
  ранний UI-лейбл (убран в T-085); рендерер/контракт T-078/ADR-034/035 исправны
  (30×16) с частотой `osd.framerate_hz`: armed/mode, батарея V/A, газ %, время MM:SS,
  темпы deg/s; весь контент в 80% safe area рендерера (cols 3..26, rows 2..13).
  `osd_seq`/`out->osd_seq` обновляются при изменении/мигании (2 Гц); betaflight-путь
  не тронут. В сводке `osd_cells`, `osd_hash`, `osd_seq`, `osd_frames`; GL-проверка
  `stage4 --osd-readable` находит 1480 точных OSD-пикселей `#F2F5FA` в кадре.
- **Тесты:** `fc_sitl_unit` 346 проверок, `ui_layer_unit` 518, `mt_app_smoke` 54,
  `mt_app_gl_smoke` 27 (PNG 691 678 Б), `mt_app_e2e` 129 на момент T-086
  (после T-088 — 130, после T-090 — 140).
- **Проверки T-086 (Windows GCC 16.2.0 MinGW, Release/Ninja):**
  default SDL3 (`C:\Temp\fpv-t086-main`) — `ctest -LE slow -j4` **53/53 PASS**;
  virtual-only (`C:\Temp\fpv-t086-main-nosdl`, `-DMT_HID_VIRTUAL_ONLY=1`) — **52/52
  PASS** (`mt_app_gl_smoke` SKIP 77); `check_deps` OK (14), `check_flags` OK (30, обе
  сборки), `check_symbols --platform windows` OK (9 библиотек, 63 228 инструкций),
  `check_mojibake` OK (639 файлов, 128 бинарных); clang-format LLVM 23.1.3 — добавленные
  предсуществующие отклонения файлов не трогались. Замеры — `docs/perf/mt_app.md`.
- **Открытые вопросы/отклонения:** `SPWN` уровней остаётся с высотой `altitude_agl_m`
  (валидаторы/golden), посадка на опору выполняется в `mt_app`; пилотский дом для
  SNR = посаженная точка спавна. В окне реальный ручной прогон PO не выполнялся (GL
  проверен автоматическим SDL3/GL-прогоном + скриншот/пиксели).

### T-088 + T-090 (2026-12-19, AUDIT-009 не-PO находки)

- **T-088:** тайминги betaflight-сценариев приведены к реальному boot FC
  (`MT_SIM_FC_BF_BOOT_TICKS=5200`, `ARM_TICKS=600`, `THROTTLE_TICK=5800`;
  `mt_app.c` использует их в `app_inject_frame_hid`); в ctest для
  betaflight / stub) — тест выбирает пороги OSD по бэкенду.
- **A-005 (T-090):** `scenario_default_frames(SCEN_STAGE4_BANDO)` увеличен
  90 → 140, согласованно с `g_keys_bando` (PAUSE 98–99, модалка/выход
  104–111, RIGHT/CONFIRM 114–117). e2e-блок `stage4-bando` запускается БЕЗ
  `--frames` и проверяет `SCENARIO name=stage4-bando frames=140`, достижение
  PAUSE, `MODAL_OPEN`/`MODAL_CLOSE`, возврат в MAIN.
- **A-004 (T-090):** `flight_osd_ok` для betaflight сужен до измеренного
  полётного диапазона `5..32` ячеек (в headless stage4/stage4-bando на кадрах
  60..140 с `fc_armed=1` наблюдалось 5, 9 и 17 ячеек; в финальной сводке
  изменений (`>20`, фактически 50–52). Каждое OSD-проверочное место логирует
  `osd_cells/osd_hash/osd_seq/osd_frames/osd`; в headless-e2e добавлены
  проверки `osd_frames>0`, `osd_seq>0`, `osd=1` и `osd_hash!=0` для stage4 и
  bando, в GL — `osd_seq>0`, `osd=1`.
- **A-006 (T-090):** актуальные счётчики: `mt_app_e2e` — **140 проверок**
  `ui_layer_unit` — 542.
  Release/Ninja) `ctest -LE slow -j4` — **53/53 PASS**; betaflight
  (`build-hr002-bf`, clang-cl+lld, Release) `ctest -LE "slow|level" -j4` —
  **59/59 PASS** (включая `mt_app_gl_smoke` 29 на GL: betaflight
  `check_mojibake`, `check_flags`, `check_symbols` — OK на обеих сборках;
  `git diff --check` чисто. A-001/A-007 — см. `docs/handoff/ui_layer.md` §8.

---


- PITCH в обеих сборках — как Betaflight/реальный пульт: высокий стик (вперёд) = нос вниз; в
  `rc_frame_to_fc`) не менялся; калибровочные подсказки HID — зона T-099.
- Betaflight: патч 0019 (yaw PID 20/20) удалён — штатные PID 4.5.1; корневая причина автоколебаний —
  отсутствие роторного демпфирования в `core_body` — исправлена в `cb_integrator.c` (ADR-039).
- E2E: добавлен `flight_control_e2e` (`tests/unit/test_flight_control_e2e.c`, 75 проверок в каждой
  сборке) — стики → желаемые по рейтам vs фактические угловые скорости/наклон; в `mt_app`-сценариях
  поведение не ломалось (см. `docs/handoff/fc_sitl.md` T-092, `docs/perf/fc_sitl.md`).

---

### T-093 (2026-12-19, HR-002-2b: периодический фриз)

- **Корень фриза:** `ui_hid_name_refresh()` (`src/ui/ui_calib.c`), вызываемая из
  `ui_update()` каждый кадр на всех экранах, раз в 2 с (`hid_name_next_tick =
  tick + 2u * MT_TICK_HZ`) делала синхронный `hid_enumerate()` →
  `SDL_hid_enumerate(0, 0)` + `SDL_GetJoysticks()` в главном потоке. Замер:
  ~210 мс на вызов на стенде без пульта (при реальном пульте/большем числе
  на любом экране; без пульта (keyboard fallback) старый код до вызова не
  доходил, поэтому smoke/headless его не видели.
- **Фикс:** кеш имени устройства на подключение (`hid_name_resolved`,
  `hid_name_backend` в `src/ui/ui_internal.h`): `hid_enumerate()` один раз при
  подключении (HIDAPI/SDL_JOYSTICK/REPLAY), сброс кеша только по
  `HID_EVT_ATTACHED`/`HID_EVT_DETACHED` или смене backend; без периодического
  таймера и без перечисления при transient failsafe; `ui_calibration_enter()`
  больше не сбрасывает таймер. `include/mt_api/*` не менялся.
- **Метрика/`--profile`:** `src/app/mt_app.c` — флаг `--profile`, сводка
  `mt_app: PROFILE frames=.. mean_ms=.. max_ms=.. stalls_50ms=.. stalls_100ms=..
  stalls_250ms=..` и до 10 `PROFILE_STALL` (>100 мс), headless и окно.
- **Регрессия:** `tests/unit/test_ui_layer.c` — `test_hid_name_not_periodic`
  (600 кадров ≈ 10 с: `hid_enumerate` ровно 1 раз на подключение; failsafe без
  перечисления; реальный reconnect — ещё 1); `test_device_name_display`
  обновлён на семантику reconnect; стаб `hid_get_status` сбрасывает
  `event_flags` как реальный API. `tests/tooling/test_mt_app.py` — headless
  `--profile` 600 кадров: `stalls_100ms<=1` (фактически 0), `stalls_250ms=0`.
- **Счётчики:** `ui_layer_unit` 545 проверок, `mt_app_smoke` 58,
- **Замеры до/после** — `docs/perf/mt_app.md` §6: до фикса 6 спайков >100 мс за
  300 кадров (251 мс на старте + 209–213 мс каждые ~53–55 кадров ≈ 2 с); после
  фикса — только однократный 254 мс на первом кадре (первичное определение имени
  при подключении), периодических спайков 0 (обычный режим стенда —
  `stalls_100ms=0`, max 87.9 мс).
  Release/Ninja) `ctest -LE slow -j4` — **53/53 PASS** (`mt_app_smoke` 58,
  `mt_app_gl_smoke` 29, `mt_app_e2e` 140, `ui_layer_unit` 545); betaflight
  (`build-t093-bf`, clang-cl 19.1.7 + lld-link, Release) `ctest -LE
  `check_deps` OK (14), `check_mojibake` OK (641 файл, 128 бинарных),
  `check_flags` OK (30, gcc), `check_symbols --platform windows` OK (9
  библиотек, 63 101 инструкция); betaflight: `check_deps` OK, `check_flags` OK
  (140, clang-cl), `check_symbols --platform windows` OK (10 библиотек, 144 290
  инструкций), `check_mojibake` OK; `git diff --check` чисто.
- **Отклонения:** на стенде нет физического пульта (Radiomaster Pocket), поэтому
  «до» воспроизведено тем же путём `hid_enumerate()` с временно снятым
  early-return для keyboard backend (в коммит не вошло) и прямым замером пяти
  вызовов `hid_enumerate()` (211/209/212/210/210 мс); однократное первичное
  перечисление при подключении реального HIDAPI-устройства сохранено (так же
  было и до фикса; публичный API `platform_hid` не расширялся).

### T-095 (2026-12-20): OSD Betaflight полный 30×16, завершение

- `camera`/`video_link`: multipath без временной фазы (geom-only), ghost offset ~3.46 px, порог motion blur 0.15 рад/с; `mtgen/meshbase.py`: вертикальные label-квады с v=0 на верхней кромке (BANDO/RING прямо), перегенерированы уровни/ассеты/эталоны.

### T-097 (2026-12-20): UI-ввод, курсор, двойной клик (HR-002-8h, PP2)

- `src/platform/mt_window_sdl.c/.h`: `mt_app_window_set_cursor(win, pointer)` (SDL3
  `SDL_SYSTEM_CURSOR_POINTER/DEFAULT`, ленивое создание/освобождение курсоров) — вызывается из
  `mt_app` по `ui_state.hover_id != 0`; исправлен `mt_app_window_poll`: на
  `SDL_EVENT_MOUSE_BUTTON_DOWN/UP` обновляется сохраняемая маска кнопок (`w->buttons`), на
  motion — из `e.motion.state`; клик без движения мыши больше не теряет `buttons`.
- `src/app/mt_app.c`: сценарий `--scenario dblclick` (клавиатурный вход MAIN→LEVELS + клики
  мышью по карточке уровня 1: одиночный выбор, затем двойной клик через 100 кадров);
  `app_apply_scenario_pointer` подаёт виртуальные координаты указателя; в оконном цикле —
  обновление курсора после кадра.
- `tests/tooling/test_mt_app.py`: e2e-блок `dblclick` (175 проверок в `mt_app_e2e` после
  синхронизации с main/T-094/T-096) проверяет старт полёта двойным кликом именно выбранного
  уровня 1 (`bando.mtlvl`), один `FLIGHT_START`, `ui_requests=1`.
- Проверки T-097: headless-nosdl clang-cl 20.1.8 — `ui_layer_unit` 647 PASS, `mt_app_e2e`
  175 PASS, `mt_app_smoke` PASS; SDL-ветка `mt_window_sdl.c` — синтаксическая компиляция
  clang-cl PASS; полный CI — на PR. Подробности — `docs/handoff/ui_layer.md` §9.

### T-094 (2026-12-20): коллизии препятствий (HR-002-2e) и рестарт R (HR-002-2g)

- **Корень 2e (подтверждено):** `mt_app` создавал `cp_world` только из `cp_desc` пресета —
  физический мир содержал бесконечную плоскость земли и НЕ получал геометрию уровня: секция
  `COLL` `.mtlvl` была доступна только рендеру и raycast'у спавна (`rr_level_*`). Поэтому дрон
  пролетал сквозь все коллайдеры уровня (в `src/app` не было ни одного `cb_world_add_obb/mesh`,
  а публичный `core_physics.h` не имел функции передачи геометрии). Дефект воспроизведён в
  детерминированном тесте: тело, отпущенное над стеной, падало сквозь неё до земли.
- **Фикс 2e:** `src/app/app_level_colliders.c/.h` читает `COLL` загруженного `.mtlvl`
  (`rr_level_internal.h`) и переносит статические OBB (`box`; для `convex` — локальный AABB по
  вершинам хвоста, чтобы центр/полуразмеры учитывали смещение локальных вершин) + материалы
  (`friction`/`restitution` из заголовка, дедупликация, до 32 пар) в `cp_world`; геометрия
  финализируется до первого тика. Расширение фасада — приватный `src/core/physics/cp_world_geom.h`
  (`cp_world_add_obb/set_materials/finalize_geometry`), без изменений `include/mt_api/*` и тика.
  `scene_rebind` вызывает перенос при каждом создании мира (старт/смена уровня/пресета) и пишет
  `COLLIDERS count=N` (race_ring 43, bando 204). CCD и дискретные контакты `core_body` не
  менялись (при 8 кГц и радиусе ≥0,055 м туннелирования нет; OBB/материалы уже поддерживались
  `cb_collide.c`). Детерминизм сохранён: добавление OBB детерминировано, `cb_hash` геометрию не
  хеширует, `det_*` goldens совпадают.
- **Корень 2g (подтверждено):** (1) в `ui_keys.c` R в FLIGHT при `flight_ticks > 3 с` вызывает
  `ui_open_modal(CONFIRM_RESTART)`, но FLIGHT не принимает модалки (`accepts_modal=0`) —
  запрос молча отклонялся, рестарт не происходил (работал только в первые 3 с); (2) в PAUSE
  `UI_KEY_RESTART` вообще не обрабатывается; (3) буквенные клавиши в `mt_window_sdl.c`
  маппились по `SDL_Keycode`, зависящему от раскладки (на RU физическая R даёт не `SDLK_R`).
- **Фикс 2g:** `src/app/mt_app.c` — `app_push_key` перехватывает R (press, без auto-repeat): в
  FLIGHT/PAUSE/OSD_MENU выполняет `app_reset_flight` и `RESTART quick=1`, из PAUSE возвращает
  во FLIGHT (`ui_go`), в открытой модалке `CONFIRM_RESTART` подтверждает её; `src/ui/**` не
  менялся. `src/platform/mt_window_sdl.c` — маппинг по физическому `SDL_Scancode` с fallback на
  `SDL_Keycode` (раскладка RU/EN не влияет на R/P/O/L/Q/E/W/A/S/D).
- **Регрессия:** `tests/unit/test_level_colliders.c` (ctest `level_colliders_test`, 29 проверок) —
  `app_level_colliders_apply` (43/204), посадка на верх `col_wall_n` race_ring (y≈50,085) и на
  convex `col_silo` bando (y≈24,085), контроль без коллайдеров (проваливается), детерминизм
  двух прогонов; `tests/tooling/test_mt_app.py` — новый сценарий `restart` (R после 3 с полёта
  и R в паузе → 2×`RESTART quick=1`, `pause→flight`) и проверки `COLLIDERS count=43/204`;
  `mt_app_e2e` — 150 проверок.
- **Проверки T-094 (локально, clang-cl 20.1.8 + lld-link, preset `windows-headless-nosdl`,
  `-DMT_ENABLE_SDL=OFF`):** `level_colliders_test` PASS (29); `mt_app_e2e` PASS (150),
  `mt_app_smoke` PASS (58); `core_body_unit`, `core_physics_unit`, `flight_control_e2e`,
  `det_hover/step/terminal/crash`, `det_hover_fc` PASS; `check_deps` OK (14), `check_mojibake` OK
  (645), `check_flags` OK (30, clang-cl), `check_symbols` OK (8 библиотек, 67 035 инструкций);
  SDL-ветка `mt_window_sdl.c` проверена синтаксически clang-cl `/Zs` с заголовками SDL3
  (`/W4 /WX`). Полный `ctest`/SDL-сборка/Betaflight — на CI PR.
- **Отклонения:** trimesh-коллайдеры (`COLL.type=2`) в текущих уровнях отсутствуют и
  пропускаются; для `convex` используется ограничивающий OBB (в уровнях один convex — silo);
  R в FLIGHT теперь всегда быстрый рестарт без модалки подтверждения (модалка остаётся в
  PAUSE-меню и подтверждается R/Enter); бут-оверлей после R не перезапускается; `include/mt_api/*`
  не менялись.

### T-096 (2026-12-20, HR-002-2c, Q3): вариант C — постоянный SNR с ручным изменением в полёте

- **Модель.** `src/app/video_link.c/.h`: в `mt_vl_config` добавлены `snr_fixed` и
  `snr_fixed_db`; `mt_vl_config_default()` включает вариант C по умолчанию
  (`snr_fixed=1`, `snr_fixed_db=40 дБ`). Диапазон — `-10..60 дБ`
  (`MT_VL_SNR_FIXED_MIN_DB/MAX_DB`), шаг ручной регулировки — `1 дБ`
  (`MT_VL_SNR_FIXED_STEP_DB`). `mt_vl_config_apply_preset()` эти поля не меняет.
- **Поведение в режиме `snr_fixed=1`.** `vl_eval_link_core()` вызывает
  `mt_link_eval()` без occlusion-колбэка (лучи `rr_level_raycast` не трассируются,
  `ray_calls=0`) и переопределяет радиолинк: `snr_db=snr_fixed_db`,
  `rx_power_dbm=noise_dbm+snr_db`, `obstruction=0`, `fresnel_clearance=1`,
  `pol_cos=1`, `pol_loss_db=0`, `fade_db=0`, `flags=MT_LINKF_LOS`
  (+`MT_LINKF_OVER_RANGE` только если ручной SNR ниже `snr_usable_db`). Поэтому
  бетон/окклюзия/дистанция/поляризация/multipath не дают провалов и шума; при
  40 дБ аналог чистый (`noise/snow/chroma/ringing/ghost/sync = 0`,
  `saturation=1`, без `MT_POSTF_FREEZE`). Физическая модель `mt_link_eval`
  сохранена как opt-in `snr_fixed=0` (тесты физики явно выставляют его).
- **Ручное управление.** API `mt_vl_set_fixed_snr(cfg, snr_db)` и
  `mt_vl_adjust_fixed_snr(cfg, delta_db)` (clamp в диапазон, включение
  `snr_fixed`, нечисловые значения санитизируются). В приложении:
  - клавиши в полёте: `[` или `-` — SNR −1 дБ, `]` или `=` — SNR +1 дБ
    (`MT_APP_KEY_SNR_DOWN/UP` в `src/platform/mt_window_sdl.h/.c`,
    `map_sdl_scancode`/`map_sdl_key`; обрабатываются в `app_push_key` до
    `ui_layer`, UI не затрагивается);
  - CLI `--snr <dB>` — стартовое значение (`-10..60`, вне диапазона/не число →
    exit 1 `MT-E-ARG`), применяется в `scene_rebind` при выборе/старте;
    ручное значение переживает рестарт полёта (`app_reset_flight` не сбрасывает
    `vl_cfg`), при смене пресета/старте заново берётся `--snr`/дефолт 40 дБ;
  - лог каждого изменения: `mt_app: SNR_MANUAL snr_db=.. fixed=1 screen=..
    repeat=..`; в сводке `mt_app: OK` добавлены `snr_fixed=`, `snr_set_db=`,
    `snr_manual=` рядом с фактическим `snr_db=`.
- **Сценарий/тесты.** Новый детерминированный сценарий `--scenario snr`
  (100 кадров по умолчанию): старт полёта как в stage4, затем −1 дБ (кадр 50),
  −1 дБ (54), +1 дБ (70) → 40→38→39 дБ в полёте. Обновлены тесты:
  `test_video_link.c` (`test_fixed_snr_variant_c`: дефолты/clamp/adjust;
  race_ring blocked/clear/far/time → ровно 40 дБ, `ray_calls=0`, чистый флаг
  LOS, физика при `snr_fixed=0` даёт провал ≥20 дБ; `mt_vl_update` в бетоне —
  чистый аналог; ручные 25/35/−2 дБ и реакция аналога; детерминизм ×2 с
  ручными изменениями; bando 40 дБ/0 лучей), `test_mt_app.py` (headless:
  `snr_fixed=1/snr_db=40.00`, ошибки `--snr 999`/`abc`; e2e stage4/bando 40 дБ,
  сценарий `snr` с 3 `SNR_MANUAL` в полёте и итогом 39.00, CLI `--snr 25`).
- **Счётчики/проверки (Windows clang-cl 20.1.8, `windows-headless-nosdl`,
  `build/windows-headless-nosdl`, configure 0.5–1.3 с; после синхронизации с
  main/T-094):** `video_link_unit` — **285 проверок**, `mt_app_smoke` — **63**,
  `mt_app_e2e` — **164** (включая T-094 `restart`/`COLLIDERS`), `level_colliders_test`
  — 29; целевой `ctest -R "^(video_link_unit|mt_app_smoke|mt_app_e2e|level_colliders_test)$"`
  — **4/4 PASS**; `check_deps` OK (14), `check_mojibake` OK (653 файла,
  128 бинарных), `check_flags` OK (30, clang-cl), `check_symbols --platform
  windows` OK (8 библиотек, 67 141 инструкция, `video_link` 1936),
  `git diff --check` чисто. Полная SDL/Betaflight-сборка локально не
  запускалась (правило T-107/T-108) — проверяется CI на PR.
- **Отклонения/ограничения:** вариант C временный по решению PO (Q3);
  физическая модель остаётся доступной через `snr_fixed=0`; визуальная
  индикация текущего SNR в HUD не добавлялась (только лог/сводка и клавиши —
  чтобы не конфликтовать с T-097); при ручном SNR < 15 дБ аналог показывает
  шум/снег как раньше (это ручной тест, не провал от бетона); реальный GL/
  ручной прогон клавиш в окне не выполнялся (headless/e2e + GL в CI).

### T-117 (2026-12-20): режим окна и внутренний масштаб независимо от пресетов

- **CLI (`mt_app`).** Добавлены независимые от пресетов опции:
  - `--window-mode window|borderless|fullscreen` (по умолчанию `window`;
    синонимы: `windowed` → `window`, `full` → `fullscreen`); неверное значение
    или пропуск аргумента → exit 1 `MT-E-ARG`;
  - `--internal-scale <25..200>` — внутренний масштаб RT в процентах (по
    умолчанию `100`, прежнее поведение); вне диапазона/не число → exit 1
    `MT-E-ARG`; значение передаётся в `rr_config.internal_scale_pct`
    (`rr_init`, `include/mt_api/*` не менялся);
  - `--width/--height/--vsync` остаются независимыми; окно/разрешение не
    привязаны к пресетам.
  - `usage()` и `--help` обновлены.
  - **SSAA/True:** `--internal-scale 125` даёт внутренний RT 1.25× при native
    выводе (1920×1080 → 2400×1350) и линейный downscale в `post_grade`; в
    `rr_core` `quality=HIGH` по умолчанию тоже 125 %, но `mt_app` всегда
    передаёт явный `internal_scale_pct`. T-114/пресет True должен задавать
    `internal_scale_pct=125` (через CLI или будущий конфиг настроек) — окно и
    разрешение при этом остаются независимыми.
  - В сводке `mt_app: OK` добавлены `window_mode=` и `internal_scale_pct=`;
    в `mt_app: PROFILE` — `window_mode=.. internal_scale_pct=..` (T-122 может
    фиксировать режим/масштаб в логах); в оконном запуске печатается
    `mt_app: WINDOW mode=<режим> requested=WxH drawable=WxH`.
- **Платформа (`src/platform/mt_window_sdl.c/.h`).**
  - `mt_app_window_mode` (`WINDOW/BORDERLESS/FULLSCREEN`),
    `mt_app_window_mode_name`, `mt_app_window_mode_parse`,
    `mt_app_window_create_ex(title, w, h, mode, out)`; прежний
    `mt_app_window_create` сохранён как обёртка с `MT_APP_WINDOW_WINDOW`.
    Stub-ветка без SDL возвращает `MT_ERR_CONFIG` для окна (имя/разбор режима
    доступны и без SDL).
  - `window` — прежние флаги `SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE`.
  - `borderless` — `SDL_WINDOW_OPENGL | SDL_WINDOW_BORDERLESS`, перед
    созданием выставляется подсказка `SDL_BORDERLESS_WINDOWED_STYLE=0`
    (иначе SDL3 добавляет `WS_CAPTION/WS_SYSMENU` — оконный DWM-стиль);
    окно центрируется на мониторе, чей рабочий режим совпадает с запросом,
    иначе на основном; drawable на HiDPI подгоняется под запрошенные пиксели
    (`SDL_SetWindowSize`/`SDL_SyncWindow`, до 2 попыток).
  - `fullscreen` — скрытое окно позиционируется на выбранном мониторе: если
    запрошенный размер совпадает с рабочим режимом монитора — desktop-
    fullscreen без смены режима (`SDL_SetWindowFullscreenMode(NULL)` +
    `SDL_SetWindowFullscreen(true)`); если совпадает с отдельным fullscreen-
    режимом монитора — используется он; иначе — desktop-fullscreen основного
    монитора (drawable = разрешение рабочего стола, приложение адаптируется
    по фактическому drawable). Мультимонитор: выбор монитора по совпадению
    размера, иначе основной.
  - События `focus_lost/focus_gained`, `resize`, `minimized/restored`,
    клавиатура/указатель/курсор и маппинг HID/UI не менялись; alt-tab из
    fullscreen обрабатывается существующими событиями SDL (фокус/сворачивание).
- **Тесты.** `tests/tooling/test_mt_app.py`: headless — дефолт
  `window_mode=window internal_scale_pct=100`, `borderless/30`, `full/125`,
  `windowed/25`, отражение в `--profile` и сводке, независимость
  `--width/--height`, ошибки `MT-E-ARG` для `--window-mode bogus`,
  `--internal-scale 24/201/abc` (итого **80** проверок); GL — borderless
  `drawable=320x180` точно по запросу, fullscreen `WINDOW mode=fullscreen`,
  SSAA `internal_scale_pct=125` (итого **41** проверка); e2e — без изменений
  (**175** проверок).
- **Проверки T-117 (локально, Windows, 9600 GT, GCC 16.2.0 MinGW,
  Release/Ninja, отдельные build-каталоги вне репозитория):**
  - SDL3-сборка (`MT_ENABLE_SDL=ON`): configure/build PASS; ctest
    `mt_app_smoke` PASS (80), `mt_app_gl_smoke` PASS (41, реальный GL на
    9600 GT), `mt_app_e2e` PASS (175);
  - headless без SDL (`MT_ENABLE_SDL=OFF`): build PASS; `mt_app_smoke` PASS
    (80), `mt_app_e2e` PASS (175), `mt_app_gl_smoke` SKIP 77 (ожидаемо);
  - `check_deps` OK (14 модулей), `check_flags` OK (30, gcc, обе сборки),
    `check_symbols --platform windows` OK (9 библиотек, 63 368 инструкций,
    обе сборки), `check_mojibake` OK (659 файлов, 140 бинарных),
    `git diff --check` чисто; синтаксическая проверка clang-cl 23.1.3
    `/Zs /W4 /WX /std:c17` для `mt_window_sdl.c` и `mt_app.c` PASS.
  - Локальные замеры 9600 GT 1920×1080 (`--scenario snr --frames 200 --vsync 0
    --no-save --profile`, race_ring/5"): см. `docs/perf/mt_app.md` §8; логи в
    temp (в репозиторий не входят).
- **Отклонения/ограничения T-117:** на текущей ветке (без оптимизаций
  T-115/T-116/T-118) borderless/fullscreen на 1920×1080 не дали ускорения
  относительно окна (mean 42,0–42,3 мс против 39,2 мс на 25 %); снижение
  present-налога нужно перепроверить в T-122 на оптимизированном рендере.
  Автотесты подтверждают создание режимов, точный drawable borderless и
  прохождение кадра; ручной alt-tab/мультимонитор в ctest не автоматизированы
  (проверены кодом и локальным запуском на одном мониторе 1920×1080).
  Headless принимает `--window-mode` как конфигурацию (валидация и сводка),
  окно в headless не создаётся.

### T-116 (2026-12-20): visibility prep в CLI `mt_app`

- Добавлены независимые от пресетов опции:
  `--visibility off|contrast|presharp|contrast_presharp` (по умолчанию `off` — поведение не
  меняется), `--visibility-strength <0..2>` (сила для выбранного режима; для combo задаёт обе
  силы, дефолт combo contrast 1.5 / presharp 1.0), а также раздельные
  `--visibility-contrast-strength <0..2>` и `--visibility-presharp-strength <0..2>`
  (переопределяют `--visibility-strength`). Неверные значения/пропуск аргумента → exit 1
  `MT-E-ARG`; `usage()`/`--help` обновлены.
- Значения применяются через внутренний `rr__core_visibility_controls_set` после `rr_init`
  (в `--headless` не применяются к GL, но валидируются и отражаются в сводке). Prep эффективен
  только при `--internal-scale 25..99` и включённом `post_optics`; на 100%/SSAA — no-op.
  Опции работают вместе с `--window-mode`/`--internal-scale` T-117.
- Сводка `mt_app: OK`: `visibility=`, `visibility_strength=`,
  `visibility_contrast_strength=`, `visibility_presharp_strength=`. В `mt_app: PROFILE` добавлены
  `visibility=`, `visibility_strength=`, а также `median_ms=` и `p95_ms=` (перцентили интервалов
  кадров по выборке до 8192 значений; используется T-122).
- Тесты `tests/tooling/test_mt_app.py`: headless — дефолт off/0.000/1.500/1.000, combo с
  `--window-mode borderless --internal-scale 30`, contrast с `--visibility-strength 1.2`,
  presharp с раздельными силами, off, ошибки `MT-E-ARG` для неизвестного режима и сил
  2.1/-0.1/abc/3/abc (итого **104** проверки PASS); GL — прогон borderless/25% с combo
  (`visibility=contrast_presharp`, `visibility_strength=1.500`) PASS; e2e — **175** PASS.
- Локальные замеры 9600 GT 1920×1080 и таблицы — `docs/perf/render_retro.md` §30.

### T-098 (2026-12-20): применение и персистентность «Графика»/окно/OSD/HUD/VTX

- **settings_ui.json (аддитивное расширение, `format_version` остался 1):**
  добавлены объекты `"graphics"` (`resolution`/`resolution_idx`, `window_mode`,
  `quality`, `internal_scale_pct`, `vsync`, `hud`, `osd`, `osd_mode`,
  `scanlines`, `crt`, `camera_profile`) и `"drone"` (`vtx_power_dbm`,
  `vtx_power_override`); старые поля `ui_settings` не изменялись; `settings_graphics.json`
  не создаётся (зона T-114). `app_settings_load` (`setup_ui`) читает и применяет
  их до создания окна/`rr_init`.
- **Порядок применения:** явные CLI-опции (`--width/--height`, `--vsync`,
  `--window-mode`, `--internal-scale`) имеют приоритет; иначе разрешение/
  режим окна/VSync/качество/масштаб берутся из `settings_ui.json` до
  `mt_app_window_create_ex` и `rr_init` (`rr_config.quality`,
  `internal_scale_pct`). Разрешение и режим окна применяются при следующем
  запуске (в текущем сеансе сохраняются и показываются в сводке).
- **Live-применение (без перезапуска):** смена режима стиков (ремап осей в
  `sim_step_tick`: Mode1 pitch↔throttle, Mode3 roll↔yaw+pitch↔throttle,
  Mode4 roll↔yaw); качество — `rr_set_quality` + `feature_mask`
  `mt_post_feature_mask`; VSync — `mt_app_gl_set_vsync`; HUD/OSD/OSD-режим и
  FPS — флаги UI/`fd->osd`/`RR_FLAG_OSD_READABLE`; прозрачность OSD —
  `rr_osd_set_palette` (масштаб альфы от значения 80 % по умолчанию, при 80 %
  палитра бит-в-бит прежняя); мощность VTX — `vl_cfg.link.tx_power_dbm`
  (доходит до `mt_vl_update`, отражается в сводке `vtx_power_dbm`).
- **Betaflight PID/рейты (Q13):** в bf-сборке (`MT_FC_BACKEND_BETAFLIGHT`)
  в `fcfg` включается `msp.enabled=1` (иначе `fc_msp_rx` отбрасывает запросы и
  `bf_pid_valid=0`); после `scene_rebind`/`app_reset_flight` асинхронно шлются MSP_PID (112) и
  MSP_RC_TUNING (111) через `fc_msp_rx`; ответы парсятся из `fc_msp_poll`
  без дополнительных тиков FC (MSP исключён из `fc_state_hash`, хеш не меняется), попадают в
  `ui_drone_info` (read-only строка «PID и рейты») и в лог `BF_PID`/сводку
  остаётся post-MVP.
- **Сценарий и тесты:** добавлен headless-сценарий `settings-gfx` (150
  кадров: FPS/индикаторы → разрешение/окно/качество/VSync/HUD/OSD/режим
  OSD/скан-линии/CRT → мощность VTX → сохранение). `test_mt_app.py`: дефолты
  `gfx_*`/VTX из пресета 5" (27 dBm), сохранение/загрузка/приоритет CLI,
  VTX 3" (23 dBm) из пресета, OSD/HUD off из файла (`osd_visible=0`),
  реальный эффект Mode 1 (`rc_thr_us` меняется 1256→1500), условная проверка
  BF PID для betaflight-бэкенда. После merge с main (T-099/T-100/T-101):
  betaflight; `--mode headless`/`--mode e2e`), полный `ctest -LE "slow|level"` —
  BF PID-проверка подтверждена локально (`bf_pid_valid=1`, `45/80/40,47/84/46,45/80/0`).
- **Ограничения:** реальный GL/окно локально не запускались (SDL-сборка не проверялась);
  betaflight-сборка проверена headless (Windows clang-cl, `MT_ENABLE_SDL=OFF`); скан-линии/CRT
  только сохраняются (подключение post — T-114/T-115); профиль камеры disabled (Q7).
### T-100 (2026-12-20, HR-002-8j1–8j4): сценарий `bindings` и сохранение диапазонов

- `src/app/mt_app.c`: новый детерминированный сценарий `--scenario bindings` (160 кадров):
  MAIN→SETTINGS→INPUT→BINDINGS, выбор FREE AUX, старт автоопределения; синтетическая raw-инъекция
  в `app_inject_frame_hid` подаёт AUX2 `high→low` на кадре 72 (нисходящий фронт игнорируется) и
  AUX4 `low→high` на кадре 80 (привязка FREE AUX); далее `←/→`/`Q/E` правят МИН/МАКС (1700→1750,
  MAX 2100→2075), `Esc` возвращает в настройки/меню; HID-профиль сохраняется (`HID_PROFILE_SAVED`).
- UI-часть (алгоритм фронта +15 %, «Отмена» в конфликте, AUX1–AUX12 со скроллом и белой
  полоской, редактор МИН/МАКС, синхронизация `hid_profile.switches`) — `src/ui/*`,
  `tests/unit/test_ui_layer.c`; подробно `docs/handoff/ui_layer.md` §10.
- `tests/tooling/test_mt_app.py`: e2e-блок `bindings` проверяет экраны, сохранение профиля,
  `free_aux` (`aux_channel=3`, `source=axis/index=7`, `threshold_milli [364, 955]`) и перезагрузку
  Windows GCC + SDL3-сборка).
- Совместимость с T-101: в `mt_app.c` сохранены оба сценария (`bindings` и `hotplug`), общий
  enum/usage/parse и обе ветки `app_apply_scenario_keys`; синтетическая инъекция T-100 работает
  при `hid_synthetic` (headless-сценарии), hot-plug выбор устройства T-101 не затронут.
- Ограничение: физический пульт в среде отсутствует; проверка синтетическая/виртуальная.

### T-102 (2026-12-20, HR-002-PP5, Q9): горячее подключение Betaflight Configurator

- **Мост (`src/app/app_bf_bridge.c/.h`).** В betaflight-сборке (`MT_FC_BACKEND=betaflight`)
  поднимает/останавливает слушающий TCP-сервер `127.0.0.1:5761` (порт по умолчанию,
  `--bf-bridge-port <0..65535>`, 0 — эфемерный) и пробрасывает MSP/CLI Configurator 10.x
  (`tcp://127.0.0.1:5761`) в **живой** `fc_ctx` приложения через `fc_msp_rx()`/`fc_msp_poll()`
  (MSP включается в `scene_rebind`: `fcfg.msp.enabled=1`, `tx_ring=32768`). Транспорт и
  сессионный слой — существующие `fc_bridge_transport`/`fc_bridge_io` (T-019); в
  `fc_bridge_io` добавлен конструктор на колбэках `fc_bridge_io_create_cb` (legacy
  недоступен (`available=0`, `start` → ошибка unavailable), сетевые зависимости не линкуются.
- **Обработка ошибок/краёв.** Повторный `start` → «уже запущен» (-2, без смены состояния);
  занятый порт → `APP_BF_BRIDGE_ERR_PORT_BUSY` (`BF_BRIDGE_ERROR reason=port_busy`), UI
  показывает «ПОРТ ЗАНЯТ»; сбой транспорта закрывает мост и переводит в состояние error;
  клиент disconnect/reconnect (`BF_BRIDGE_CLIENT connected=1/0`); CLI `save`/MSP reboot
  (`FC_STATUS_REBOOT_REQUIRED`) → `BF_BRIDGE_REBOOT`, `app_reset_flight`, сброс VCP/очередей
  (`app_bf_bridge_on_fc_reset`); выход из приложения останавливает мост (`destroy` в `done`).
  В `fc_bridge_transport.c` на Windows `SO_REUSEADDR` заменён на `SO_EXCLUSIVEADDRUSE`
  (иначе второй сокет занимал занятый порт без ошибки; перезапуск после close проверен).
- **UI «Дрон/VTX» (приватный канал, `include/mt_api/ui_layer.h` не менялся).** На вкладке
  DRONE добавлена строка 8 «Betaflight Configurator» (action «ПОДКЛЮЧИТЬ»/«ОТКЛЮЧИТЬ»;
  `src/ui/ui_ext.h` (`ui_bf_bridge_set_state`): под заметкой вкладки рисуется блок статуса
  (ожидание/отключено/ошибка + `127.0.0.1:<port>`) и тост на `UI_TOAST_TICKS` (3 с)
  «МОСТ ЗАПУЩЕН/ОСТАНОВЛЕН/ОШИБКА: ПОРТ ЗАНЯТ/НЕДОСТУПНО…». Нажатие эмитит
  `UI_EVT_VALUE_CHANGED` с id `0x1308` (без новых `UI_REQ_*` и без участия `ui_state_hash`).
- **Сценарий/CLI.** `--scenario bf-bridge` (180 кадров, по умолчанию): MAIN → SETTINGS →
  3×TAB_NEXT (DRONE) → 8×DOWN (строка 8) → CONFIRM (старт, кадр 46) → CONFIRM (стоп, кадр 160);
  в headless при активном мосте темп кадров реальный 60 Гц (клиент успевает подключиться).
  Сводка `mt_app: OK`: `bf_bridge=<state> bf_bridge_port= bf_bridge_starts= bf_bridge_stops=
  bf_bridge_errors= bf_bridge_clients=`.
- **Тесты.** `tests/unit/test_app_bf_bridge.c` (`app_bf_bridge_test`: betaflight — реальный
  loopback TCP: MSP_API_VERSION 1.46 / MSP_FC_VARIANT BTFL, частичные кадры,
  disconnect/reconnect, сброс VCP, stop/start, порт занят и повторный запуск, destroy при
  `tests/unit/test_ui_layer.c` — `test_t102_bf_bridge_ui` (строка/статус/тосты/событие 0x1308,
  `ui_layer_unit` — **689**). `tests/tooling/test_mt_app.py` — e2e-блок `bf-bridge`:
  кнопку UI, остановка закрывает сокет; занятый порт → `port_busy`), CLI-ошибки
- **Проверки (Windows x64, clang-cl 20.1.8 + lld-link, headless `MT_ENABLE_SDL=OFF`,
  `<my build>` = `C:\Users\Kot\AppData\Local\Temp\gigatool\build-T-102`):**
  включены); betaflight `ctest -LE "slow|level" -j4` — **62/62 PASS** (`mt_app_gl_smoke` SKIP);
  `check_deps` OK (14), `check_flags` OK (140, clang-cl), `check_symbols --platform windows` OK
  (10 библиотек, 147 708 инструкций), `check_mojibake` OK (660 файлов, 140 бинарных),
  `git diff --check` чисто; `clang-format --dry-run --Werror` — новые файлы и изменённые
  `ui_*`/`mt_app.c`/`test_ui_layer.c`/`fc_bridge_io.c/.h` чистые (в `fc_bridge_transport.c`
  сохранён исторический стиль T-019, правка 8 строк без полного переформатирования).
- **Отклонения/ограничения.** Реальный GUI Betaflight Configurator 10.x и окно SDL локально не
  запускались (проверено loopback TCP/MSP-клиентом и headless-сценарием UI; GL-сборка/CI — на
  PR). `UI_BF_*`/`ui_ext.h` — приватный интерфейс внутри `src/`; публичный контракт
  `include/mt_api/*` не менялся. Строка DRONE добавлена в конец списка (row 8), чтобы не
  пересекаться с T-098 (VTX/антенна/частота/масса), меняющим строки 0–7.
- **Merge main (T-098…T-101, 2026-12-20) и исправление CI PR #115.** Конфликты разрешены с
  сохранением всех наборов изменений: T-101 hot-plug/HID-устройство (`app_hid_device`,
  `hid_hotplug*` в сводке), T-100 привязки (`bindings`), T-099 калибровка (`calreset`,
  per-axis строки вкладки «Ввод»), T-098 графика/«Дрон‑VTX» (`settings-gfx`, VTX power, PID/рейты
  из BF, `app_bf_poll_info`). В `mt_app.c` в одном кадре вызываются `app_bf_bridge_poll` и
  `app_bf_poll_info`; `scene_rebind` сохраняет `fcfg.msp.enabled=1` (T-098) и `tx_ring=32768`
  (T-102); в `ui_core.c` строки вкладок `{7,10,19,9,6,7}` (DRONE: 8 строк T-098 + строка 8
  BF Configurator). Причина падения Linux/BF-desktop CI (`-Werror=unused-but-set-variable`) —
  неиспользуемая переменная `line` в `ui_s2_draw_bf_status` удалена. После merge: betaflight
  `ctest -LE "slow|level" -j4` — **62/62 PASS** (GL smoke SKIP); `ui_layer_unit` — **897**;
  `check_deps`/`check_flags`/`check_symbols`/`check_mojibake` OK; `git diff --check` чисто.

### T-128 (2026-12-20): согласование RC-центра и газа между сборками

- `src/app/mt_sim_fc.c/.h` не менялись: замороженный `fc_config` не имеет полей под общий
  профиль, поэтому профиль T-128 живёт в приватном `src/fc_sitl/bf_host/fc_rc_parity.h`
  и применяется внутри обеих сборок FC. Код приложения (CLI/сценарии/UI) не тронут.
  `(us−1000)/1000` заменён на BF-карту `0.070 + 0.930*(us−1050)/950` (idle 0.070 вместо 0.05).
  Демо-значение `T_HOVER` в `mt_app` по-прежнему 1256/1242 мкс и остаётся валидным как
  «restart/hover»; точная настройка газа и подсказок — T-134/T-129 (выполнено в T-134:
  единый `MT_SIM_FC_HOVER_THROTTLE_US=1242`; 1234/1235 мкс — результат hover-hold parity
  `test_flight_control_parity`, не дефолт приложения; подсказки/калибровка — T-144).
  0..100%, как Betaflight (проверки `THR 0%`/`THR 50%` в `fc_sitl_unit` сохранены).
- Предупреждение/индикация ненулевого центра в UI перенесены в T-144 (выделено из T-134;
  зона `src/ui`, `src/app/mt_app.c`); в T-128 подготовлен примитив
  `fc_parity_center_nonzero()` и тесты центров ±2/5/10 мкс.
- Golden `det_hover_fc`/`det_hover_bf` перегенерированы после одобрения оркестратора по
  процедуре `docs/perf/mt_sim.md`: финальные хеши `0x2460f92da3643505` / `0x3f88c1548340c81e`,
  SHA-256 реплеев/эталонов и доказательства детерминизма — `docs/handoff/fc_sitl.md`, раздел
  T-128; полный `ctest` обеих сборок зелёный (55/55 и 64/64).
- Открытый вопрос: полный ADR-040/T-129 (дефолтный профиль BF: рейты/PID/фильтры/тримы);
  после его внедрения или изменений T-126 возможна согласованная перегенерация golden.
### T-114 (2026-12-20): 7 пресетов графики, Custom и `settings_graphics.json`

- **Новый модуль `src/app/app_graphics.c/.h`.** Отдельный версионируемый
  `settings_graphics.json` рядом с `settings_ui.json` (имя `APP_GRAPHICS_FILE`,
  путь — sibling через `sibling_calibration_path`). Схема:
  `$schema="urn:fuckpv:schema:settings_graphics:v1"`, `format_version: 1`,
  `preset` (`performance|competitive|balanced|quality|high|ultra|true|custom`),
  `base_preset`, `settings` — полный снимок (`internal_scale_pct`, `quality`,
  `post_enabled`, `post_optics/post_vtx/post_grade`, `fx_agc/crt/vignette/dither/
  saturation/ca`, `visibility_mode` + `visibility_contrast_strength`/
  `visibility_presharp_strength`, `osd`, `hud`, `osd_mode`, `hud_scale_pct`,
  `osd_alpha_pct`, `camera_profile`, `resolution`, `resolution_idx`,
  `window_mode`, `vsync`). Запись атомарная (temp + rename).
- **Валидация/миграция.** Неизвестные поля игнорируются, отсутствующие берутся
  из пресета/дефолта, числа клампятся (масштаб 25–200, strength 0–2, перечисления
  проверяются). Битый файл → Performance-дефолты в памяти + `GFX_WARN_LOAD`,
  файл **не** перезаписывается; отсутствующий → дефолты + `first_run=1` +
  предупреждение. `preset != custom` при несовпадении значений → Custom.
  Одноразовая миграция из `settings_ui.json` (секция `graphics`, top-level
  `hud_scale_pct`/`osd_alpha_pct`): старые post all passes/effects, visibility
  off, `scanlines/crt` → `fx_crt` + quality HIGH; результат сохраняется в
  `settings_graphics.json`. `app_graphics_detect_gpu_tier` — эвристика по
  `GL_VENDOR/GL_RENDERER` (9600 GT/8600/HD4000/Radeon HD4–6 → weak; RTX/GTX/RX7/
  Arc → modern; иначе unknown), без блокировки выбора.
- **`app_settings.c/.h`.** `settings_ui.json` хранит только UI/язык/единицы/
  доступность (flicker reduce/flashes) и `drone.vtx_power_*`; графические/OSD/HUD/
  камерные поля и `hud_scale_pct`/`osd_alpha_pct` туда не пишутся (legacy-поля
  отфильтровываются, дублирование запрещено). Добавлены поля состояния
  `graphics_path/graphics_warn/graphics_loaded/migrated/corrupt/first_run/saves`,
  `a11y_flicker_reduce/a11y_flashes`; `app_settings_save` пишет оба файла,
  ошибка записи графики возвращает ошибку сохранения.
- **`mt_app.c`.** Карта пресетов: Performance (25 %, passes optics+grade = 5,
  effects 0, visibility contrast_presharp 1.5/1.0, дефолт первого запуска),
  Competitive (30 %, passes 7, effects 5 AGC+VIGNETTE), Balanced (35 %, effects 29),
  Quality (40 %, effects 29), High (50 %, quality HIGH, effects 61, warning),
  Ultra (100 %, quality HIGH, effects 63, visibility off, warning), True (125 %
  SSAA, quality HIGH, effects 63, visibility off, warning); окно/разрешение/VSync
  отвязаны от пресетов (не перезаписываются при выборе пресета, не входят в
  сравнение Custom); любая тонкая настройка → Custom, сброс к пресету и системный
  сброс возвращают значения пресета. Применение: `rr__core_graphics_apply`
  (quality + internal_scale атомарно), post passes/effects через
  `rr__post_controls`, visibility, OSD/HUD/alpha/камера/VSync, HUD scale через UI,
  VTX; CLI `--window-mode/--internal-scale/--width/--height/--vsync` имеют
  приоритет. Окно/разрешение применяются при создании окна/следующем запуске;
  масштаб/качество/пост/visibility/OSD/HUD/alpha/камера — на лету. Логи:
  `GFX_LOAD`, `GFX_WARN_LOAD`, `GFX_APPLIED reason=init|ui|gl`, `GFX_SAVED`,
  `GFX_NOTE`, `GFX_FIRST_RUN`, `GFX_TIP`, `GFX_CUSTOM`, `GFX_WARNING ... manual=1`
  (High/Ultra/True); в сводке `mt_app: OK` добавлены `gfx_preset/base/custom/
  scale/post/passes/effects/visibility/vis_contrast/vis_presharp/hud_scale/
  osd_alpha/camera/camera_hfov/gpu_tier/first_run/loaded/migrated/corrupt/saves`.
- **Сценарии.** `settings` (70 кадров) сохраняет оба файла; `settings-gfx`
  (160 кадров) — Competitive, правка масштаба → Custom, окно/разрешение/VSync,
  OSD/HUD/режим OSD/HUD scale/alpha, сохранение; `gfx-presets` (100 кадров) —
  Competitive → Custom → сброс → Balanced → Quality → High → Ultra → Custom
  (base Ultra), предупреждения и сохранение.
- **Тесты.** Новый `tests/unit/test_app_graphics.c` (`app_graphics_unit` — **181**
  проверка: сериализация/парсинг/валидация/клампы/битый файл без перезаписи/
  миграция/Custom/7 пресетов/GPU tier). `tests/unit/test_rr_core.c` — **1884**
  проверки (добавлен `rr__core_graphics_apply`: quality+scale, 25..200, откат при
  ошибке). `tests/unit/test_ui_layer.c` — **938** проверок (24 строки GFX,
  пресеты/Custom/сброс, независимость окна/разрешения/VSync, HUD scale/FPS
  в FLIGHT, A11Y 2 строки, DRONE camera/VTX). `tests/tooling/test_mt_app.py` —
  обновлены headless/GL ожидания (Performance: 25 %, contrast_presharp 1.5/1.0);
  e2e `settings-gfx`/`gfx-presets`/legacy-миграция/битый `settings_graphics.json`/
  unknown fields/preset mismatch/True/VTX; `mt_app_smoke` — **111** проверок,
- **Проверки (Windows x64, clang-cl 20.1.8 + lld-link, Release/Ninja, headless
  `MT_ENABLE_SDL=OFF`, `<build>` = `C:\Users\Kot\AppData\Local\Temp\gigatool\build-T-114`):**
  сборка PASS; полный `ctest` — **59/59 PASS** (`mt_app_gl_smoke` SKIP: нет
  SDL/GL-окна в headless-сборке); `check_deps` OK (14 модулей), `check_flags` OK
  (30, clang-cl), `check_mojibake` OK (668 файлов, 140 бинарных), `git diff
  --check` чисто; `clang-format --dry-run --Werror` по новым/изменённым файлам
  (кроме исторического стиля `rr_core.c/.h`/`test_rr_core.c`, которые уже не
  соответствовали LLVM20-формату в `HEAD` — в них внесены только минимальные
  вставки без переформатирования) — OK.
- **Отклонения/ограничения.** Реальное GL-окно/9600 GT локально не проверялись
  (headless-сборка без SDL; GL smoke — SKIP, проверки на PR/CI и T-122); auto-detect
  GPU проверен unit-тестами и логикой tier, не на реальном 9600 GT; изменение
  режима окна/разрешения в UI применяется при следующем создании окна (в текущей
  сессии live-пересоздание SDL-окна не выполняется), масштаб/качество/пост/
  visibility/OSD/HUD/alpha/камера применяются на лету; `rr__core_graphics_apply`
  добавлен в приватный `rr_core.h` (публичный `include/mt_api/*` не менялся).

### T-125 (2026-12-20): контактная опора на земле и дедупликация ground/OBB

- Код `mt_app`/`app_level_colliders.c` не менялся: `scene_rebind` по-прежнему ставит спавн
  `app_ground_spawn_pos` на `support_y + max(body_radius, prop_hit_radius)` по raycast `COLL`
  (или `ground_y_m`), а `app_level_colliders_apply` переносит `COLL` в OBB. Изменения в
  `core_body` (`src/core/body/cb_collide.c`): тело опирается на 4 сферы `body_radius_m` в точках
  лучей `arm_pos_m` + 4 винтовые сферы; статическая плоскость `ground_y_m` дедуплицируется с
  OBB-полом уровня на той же высоте (покой на `race_ring`/`bando`: 4 контакта OBB, не 8;
  `contact_flags=0xd` BODY|GROUND|OBB, `flags` содержит ON_GROUND/GROUND_EFF).
- Спавн и высоты прежние: 3" `y≈0.0545`, 5" `0.0845`, 7" `0.1095` (rb − slop 0.0005); e2e
  `mt_app_e2e` PASS (331 проверка), `mt_app_gl_smoke` SKIP (нет SDL/GL в локальной сборке);
  `COLLIDERS count=43` (`race_ring`) / `204` (`bando`), `respawns=0`, `crashes=0`, `nan=0`.
  CLI/сценарии/настройки и публичный ABI не менялись; golden `crash` перегенерирован (см.
  `docs/handoff/core_body.md`), остальные `det_*` без изменений.


### T-121 (2026-12-21): CPU-профиль кадра bando (`--profile-cpu`)

- **CLI/диагностика.** Добавлен флаг `--profile-cpu` (`app_options.profile_cpu`), строка
  `mt_app: PROFILE_CPU frames=.. ticks=.. tick_ms=.. hid_ms=.. fc_set_rc_ms=.. cp_step_ms=..
  sensors_ms=.. fc_step_ms=.. tick_other_ms=.. pre_ms=.. post_ticks_ms=.. ui_update_ms=..
  ui_build_ms=.. build_frame_ms=.. render_ms=.. swap_ms=.. frame_total_ms=..` (средние на
  кадр по QPC). Флаг только диагностический; без него поведение, симуляция, UI, рендер и
  вывод `--profile` не меняются. `frame_total_ms` — `app_process_frame` без
  `rr_render_frame`/`swap`; `render_ms`/`swap_ms` печатаются отдельно (в окне `render_ms`
  включает ожидание GL-драйвера/GPU). `usage()` обновлён.
- **Замеры.** До/после оптимизации `core_body` (OBB broadphase) для `stage4-bando`:
  4,969 → 1,375; `fc_step` 0,059 → 0,060), Betaflight 8,863 → 1,593 мс/кадр (tick
  8,741 → 1,500; `cp_step` 8,561 → 1,350; `fc_step` 0,151 → 0,126); полётный 90-кадровый
  Цель ≤3–4 мс CPU/кадр выполнена; хеши траектории/FC не изменились. Подробно —
  `docs/perf/mt_app.md` §9, `docs/perf/core_physics.md` (T-121).
  `ctest -LE "slow|level" -j4` — 65/65 PASS (`mt_app_smoke`/`gl_smoke`/`e2e`,
  `render_*`, все `det_*`); `check_deps`/`check_flags`/`check_symbols`/`check_mojibake`
  PASS (clean и BF); `git diff --check` чисто; `clang-format --dry-run --Werror`
  `mt_app.c` OK (в `core_body` — исторический стиль указателей файла, добавленные строки
  в стиле файла). `include/mt_api/*`, `src/fc_sitl/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md` не менялись.

### T-134 (2026-12-21): единый профиль паритета ADR-040, дефолты и проверочные сценарии

  `MT_SIM_FC_HOVER_THROTTLE_US = 1242` (5" пресет, профиль ADR-040; hover-hold
  `test_flight_control_parity` даёт 1234/1235 мкс у CR/BF, |Δ|=1≤3 мкс; 1242 —
  рабочая точка 60-с hover-сценариев с реалистичным IMU/просадкой батареи:
  CR y∈[-23.2; 9.2], BF y∈[-24.0; 4.9] м, без крашей/respawn/NaN); единый
  сценарный таймлайн `MT_SIM_FC_SCEN_ARM_TICKS=5200`,
  `MT_SIM_FC_SCEN_THROTTLE_TICKS=5800` (алиасы `MT_SIM_FC_BF_BOOT_TICKS`/
  `MT_SIM_FC_BF_THROTTLE_TICK`) для обоих бэкендов; удалены divergent
  `mt_sim_fc_fill_rc`/`MT_SIM_FC_ARM_DELAY_TICKS` (2600), `mt_sim_fc_fill_rc_bf`
  использует общий таймлайн. `mt_sim_fc_default_config` как дефолт ADR-040:
  `FC_PROFILE_HIGH`, 8k/8k, `FC_GYRO_ICM42688P` + `FC_IMU_INTERNAL` (T-126),
  CRSF 250 Гц/16 каналов, OSD/BB off, `sensor_rot`=I,
  `sensor_sign_gyro={+1,-1,-1}`, `sensor_sign_acc={+1,-1,+1}`, `tune=0`.
- **`mt_app.c`.** `MT_APP_DEFAULT_THROTTLE_US` = `MT_SIM_FC_HOVER_THROTTLE_US`
  (1242) без `#ifdef MT_FC_BACKEND_*`; `MT_APP_SCEN_ARM_TICKS`/`_THROTTLE_TICKS`
  = 5200/5800 для обеих сборок; `--throttle-us` по умолчанию 1242; в
  `scene_rebind` `fcfg.tune` явно обнуляется (приложение не обходит parity-профиль
  дефолтами.
- **Проверочные сценарии и демо-стики.** В `stage4`/`stage4-bando`/`input`
  roll/pitch/yaw по центру (1024 raw) по умолчанию — проверки паритета/приёмки не
  искажаются; прежние ненулевые стики (1177/1126/973 raw) доступны только по
  явному флагу `--demo-sticks` (маркер `demo_sticks=1` в сводке). Новая сводка
  `mt_app: OK`: `fc_gyro_model`, `fc_imu_mode`, `fc_loop_hz`, `fc_tune_zero`,
  `rc_roll_us`, `rc_pitch_us`, `rc_yaw_us`, `demo_sticks`.
- **Мост/симулятор.** `fc_msp_bridge.c/.h` использует `MT_SIM_FC_HOVER_THROTTLE_US`
  вместо 1242-литерала; `mt_sim_main.c` для `hover_fc`/`hover_bf` применяет один
  `mt_sim_fc_default_config` (убрана избыточная backend-ветка `gyro_model`) и один
  RC-таймлайн/газ 1242.
- **Тесты.** Новый `tests/unit/test_app_fc_defaults.c` (ctest `app_fc_defaults`,
  32 проверки: hover-константа, FC/RC/IMU-дефолты, `tune=0`, знаки сенсоров,
  `test_flight_control_e2e.c` берёт общий `MT_SIM_FC_HOVER_THROTTLE_US` (215/0 в
  обеих сборках). `tests/tooling/test_mt_app.py`: e2e `stage4`/`stage4-bando`
  проверяют `fc_gyro_model=1`, `fc_imu_mode=1`, `fc_loop_hz=8000`, `fc_tune_zero=1`,
  `demo_sticks=0`; новый прогон `stage4 --frames 100` в полёте — стики 1500,
  `rc_thr_us=1242`, тот же профиль, отдельный `--demo-sticks` даёт ненулевые стики
  и `demo_sticks=1`; GL-проверки те же; добавлена ошибка `--throttle-us 999`.
- **Golden.** Перегенерированы по процедуре `docs/perf/mt_sim.md` (двойная
  генерация + 3 replay): `hover_fc` — первый дифф тик 100, финал
  **`0x3aa251d1f7b2bc05`** (было `0x56cdab8550ae8c52`), replay SHA-256
  `B5F87A34E5F5B2152CD255C8B24064D1ECA40CC7B9B4BF910B3FF91F43C2E41C`,
  `replay_crc32=0xb38c449d`, hashes SHA-256
  `701F4DA843C45C8B525373A7C46904898F9EE79D8E82E5D50E7DF27246355A58`;
  `hover_bf` после возврата к единому 1242/таймлайну 5200/5800 бит-в-бит совпал с
  T-146 (`0x1de1f2f6b52d129d`, replay/golden SHA-256 без изменений). Причина
  изменения `hover_fc` — единый газ 1242 (было 1256) и общий ARM/газ-таймлайн
  5200/5800 (было 2600/газ сразу).
- **Проверки T-134 (Windows, clang-cl 23.1.3 + lld-link, headless `MT_ENABLE_SDL=OFF`):**
  `flight_control_parity_compare_fast` без peer); betaflight — целевые ctest
  (`app_fc_defaults`, `mt_app_smoke`, `mt_app_e2e`, `flight_control_e2e`,
  `flight_control_parity_fast`, `det_hover_bf`, `determinism_free_fall`, `det_hover`,
  `det_step`, `det_terminal`, `det_crash`) PASS + unit-тесты BF PASS (smoke 205,
  vspi 136, osd_bb 236, imu_noise 109, rc_smoothing 23, bench 28, osd_upload 308,
  fc_sitl 4, fc_parity 128051, rc_center 123); компаратор CR↔BF fast 16/133 0/0,
  22.17.0 локально): `mt_sim`, `test_app_fc_defaults`, `test_flight_control_e2e`,
  `test_flight_control_parity` собраны; `app_fc_defaults` 32/0, e2e 215/0,
  parity fast 0 fails, `det_hover_fc` OK (4801 хеш) на новом golden; полный
  WASM-ctest — CI `wasm-node` (Node 24).
- **Границы задач (явно).** Acro остаётся основным режимом; Angle/Horizon и
  air mode как продуктовая опция — **T-136**, здесь не реализованы. Калибровка
  HID по устройствам, подсказки и предупреждение о ненулевом центре/триме —
  **T-144** (выделено из T-134), здесь не реализованы; примитив
  `fc_parity_center_nonzero()` остаётся в `fc_rc_parity.h`. HID hot plug — T-145.
  `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `include/mt_api/*`, `research/`
  не менялись; новых ADR не потребовалось (использованы приватные механизмы
  ADR-040).

### T-144 (2026-12-21): калибровка HID по устройствам и блокировка неоткалиброванного пульта

- **Формат `settings_calibration.json` v2 (`app_settings.c/.h`):**
  `$schema="urn:fuckpv:schema:settings_calibration:v2"`, `format_version: 2`,
  `devices: { "<key>": { kind, shared, label, serial, vendor_id, product_id,
  usage_page, usage, descriptor_hash, path, axes: { roll|pitch|yaw|throttle: {...} } } }`.
  Сохранение сливает запись активного устройства с записями других устройств
  (до 32, атомарно `.tmp`); ключ — из `hid__device_key_active`/`hid__device_test_key`.
  Старые одиночные файлы v1 (root `axes`) читаются и мигрируют в v2 под ключ
  активного устройства; миграция старого имени `calibration_settings.json` сохранена.
  Битый/неподдерживаемый JSON — ошибка без изменения профиля (`calibration ignored`).
- **Ключ устройства:** уникальный `serial`; иначе fallback VID:PID+usage+hash HID
  report descriptor; без дескриптора — VID:PID+usage+hash device path (см.
  `platform_hid.md` §8). Одинаковые пульты без уникального serial делят запись
  (`shared=true`) — UI показывает предупреждение; это осознанное ограничение.
- **Блокировка до калибровки (`mt_app.c`):** для физического HID-пульта
  (`hid__device_calibration_required()`) управление разрешено только при полной
  калибровке активного ключа (`app_settings_calibration_profile_complete` +
  найденная запись/калибровка сессии). Иначе `sim_step_tick` подставляет безопасный
  нейтральный RC-кадр (центр, газ 1000, aux 1000), а `UI_REQ_START_FLIGHT`/
  `UI_REQ_RESUME_FLIGHT` блокируются (`FLIGHT_BLOCKED reason=calibration_required`).
  UI (включая мастер калибровки) остаётся доступен; после сохранения калибровки
  блокировка снимается без перезапуска (`CAL_STATE ... blocked=0`). Сброс калибровки
  снова блокирует пульт.
- **Исключения:** клавиатура, виртуальный/REPLAY, WebHID/Gamepad и
  синтетический/тестовый ввод не блокируются (`cal_required=0`, `cal_blocked=0`);
  существующие e2e остаются зелёными. Для проверки политики без реального пульта
  сценарии `calib`/`calblock` явно включают `hid_cal_force_required` (тестовый режим,
  ключ `test:default`); обычные сценарии не затронуты.
- **T-145:** при hot-plug переключении/отключении активного устройства приложение
  перезагружает калибровку по ключу (`app_hid_calibration_reload`, лог
  `CALIBRATION_SWITCHED`), используя `hid__hotplug_device_key`/кэш descriptor hash.
  Полный hot plug/переподключение не реализовывался (T-145).
- **Предупреждение о центре/триме:** `app_settings_calibration_center_nonzero()`
  использует `fc_parity_center_nonzero()` (отклонение центра/трима RC > ±2 мкс, либо
  калиброванный центр смещён от середины диапазона) и передаётся в UI через
  `ui_cal_state_set(..., center_warn, ...)`; в логе/сводке — `cal_center_warn=1`.
- **Сценарии/сводка:** новый `--scenario calblock` (60 кадров): попытка старта полёта
  на неоткалиброванном пульте → `FLIGHT_BLOCKED`; на откалиброванном (тот же
  `settings_calibration.json`) → `FLIGHT_START`. В сводке `mt_app: OK` добавлены
  `cal_required`, `cal_valid`, `cal_blocked`, `cal_found`, `cal_shared`,
  `cal_center_warn`, `cal_blocked_ticks`, `cal_flight_blocked`, `cal_key`, `cal_kind`;
  лог `CALIBRATION_LOADED` дополнен `key/kind/shared/complete`.
- **Тесты:** новый `tests/unit/test_app_calibration.c` (ctest
  `app_calibration_unit`, 62 проверки: запись/чтение нескольких устройств по serial,
  fallback shared, миграция v1→v2, полнота/неполнота, предупреждение центра/трима,
  битый JSON). `tests/tooling/test_mt_app.py`: обновлены проверки формата v2 +
  добавлены calib unblock, v1-миграция, calblock fresh/calibrated, исключения
  keyboard/stage4/hotplug (e2e PASS). `platform_hid_unit`, `ui_layer_unit` PASS.
- **Проверки (Windows x64, clang-cl 20.1.8 + lld-link, headless `MT_ENABLE_SDL=OFF`,
  (2 skipped по дизайну: `mt_app_gl_smoke` без SDL и
  `flight_control_parity_compare_fast` без peer); `check_deps` OK (14),
  `check_flags` OK (32, clang-cl), `check_symbols` OK (9 библиотек, 77723 инструкции),
  `check_mojibake` OK (705 файлов), `git diff --check` чисто. Betaflight-сборка
  локально не запускалась: submodule `third_party/betaflight` в worktree не
  инициализирован; CI не проверялся по указанию PO (один прогон после T-144/T-145/T-135).
- **Границы:** `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md` не менялись; ADR не требовался (внутреннее API
  `platform_hid_internal.h`, приватный UI-канал `ui_ext.h`). Реальный Radiomaster
  Pocket/живой HIDAPI-путь в среде без пульта не проверялся; одинаковые пульты без
  уникального serial делят запись калибровки.

### T-145 (2026-12-22): HID hot plug с per-device калибровкой, блокировкой и безопасным режимом

- **Подхват калибровки по ключу без перезапуска:** `app_hid_hotplug_poll()` реагирует на
  смену активного устройства/пути/события `SWITCHED|KEYBOARD_FALLBACK|KEYBOARD_LEFT|DETACHED`
  и вызывает `app_hid_calibration_reload()`: ключ T-144 (`serial:`/`desc:`/`path:`)
  вычисляется заново, `settings_calibration.json` v2 перечитывается, профиль
  применяется/сбрасывается к базовому, затем `app_hid_calibration_apply_state()` сразу
  пересчитывает `cal_valid/cal_blocked` и обновляет UI. Лог `CALIBRATION_SWITCHED`
  содержит `key/kind/complete/found/blocked/path`.
- **Новый неоткалиброванный пульт:** при подключении пульта без записи калибровки
  управление и старт/возобновление полёта блокируются (безопасный нейтральный RC:
  roll/pitch/yaw 1500, газ 1000); на попытку старта — `FLIGHT_BLOCKED`, экран остаётся
  на выборе уровня (не уходит в полёт), UI показывает баннер «ТРЕБУЕТСЯ КАЛИБРОВКА
  ПУЛЬТА — УПРАВЛЕНИЕ ЗАБЛОКИРОВАНО (ВВОД → МАСТЕР КАЛИБРОВКИ)»; мастер калибровки
  доступен. После появления записи калибровки для ключа устройства блокировка снимается
  без перезапуска (в т.ч. при переключении устройства/порта).
- **Отключение/безопасное состояние:** отключение активного пульта переводит HID в
  безопасное состояние: при наличии других устройств — переключение на подходящее
  (сначала сохранённый path, затем стабильный ключ T-144 при смене порта), иначе
  keyboard fallback (исключение T-144, газ в минимуме 1000) или закрытие устройства
  (`hid_tick_begin` failsafe). В `sim_step_tick` добавлена страховка: ошибка
  `hid_tick_begin` тоже отправляет в FC безопасный нейтральный кадр.
- **Сценарий `hotplugcal` (220 кадров):** debug-устройства A (`usb://hp-a`, serial
  `HP-A`) и B (`usb://hp-b`, serial `HP-B`) с хуком
  `hid__hotplug_debug_set_calibration_required(1)`: старт с B без калибровки →
  `FLIGHT_BLOCKED`; A (запись `serial:HP-A` в файле) → `CALIBRATION_SWITCHED ... found=1
  blocked=0` и `FLIGHT_START`; смена порта A (`usb://hp-a2`) → та же калибровка;
  B → блокировка/безопасный RC; нет устройств → keyboard fallback (`required=0
  blocked=0`, `test:default`); возврат A → восстановление; снова B → блокировка.
  Сценарий `hotplug` (T-101) расширен логом `CALIBRATION_SWITCHED` для виртуальных
  устройств (без блокировки — исключение T-144).
- **Тесты:** `tests/tooling/test_mt_app.py`: новый e2e-блок `hotplugcal` (2 прогона:
  A откалиброван / A+B откалиброваны — проверка освобождения после сохранения B),
  проверки безопасного RC (`rc_roll/pitch/yaw_us=1500`, `rc_thr_us=1000`), смены порта,
  keyboard fallback и счётчиков блокировки; `tests/unit/test_app_calibration.c`
  расширен hot-plug сценарием (ключ при смене устройства/порта, сброс к базовому
  профилю, сохранение обеих записей, исключение клавиатуры) — `app_calibration_unit`
  95 проверок PASS. `mt_app_e2e` PASS (460 проверок).
- **Проверки T-145 (Windows x64, clang-cl 20.1.8 + lld-link, headless `MT_ENABLE_SDL=OFF`,
  (2 skipped по дизайну: `mt_app_gl_smoke` без SDL и
  `flight_control_parity_compare_fast` без peer); `check_deps` OK (14),
  `check_flags` OK (32, clang-cl), `check_symbols` OK (9 библиотек, 77723 инструкции),
  `check_mojibake` OK (706 файлов), `git diff --check` чисто. Betaflight-сборка
  локально не запускалась: submodule `third_party/betaflight`/`third_party/SDL` в
  worktree не инициализированы; CI не проверялся по указанию PO (один прогон после
  T-144/T-145/T-135). Реальный HIDAPI-путь и живой hot-plug на железе в среде без
  пульта не проверялись.
- **Границы:** `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md` не менялись; ADR не требовался.

### T-135 (2026-12-22): фиксация паритета, golden/fixtures и документация

- Код приложения, HID и UI в T-135 не менялся; изменения — только документация
  (`docs/handoff/fc_sitl.md`, `docs/handoff/mt_app.md`, `docs/perf/fc_sitl.md`,
  `docs/perf/mt_sim.md`, `docs/handoff/mt_sim.md`, ADR-039, ADR-040).
- Проверено, что T-144 (per-device `settings_calibration.json` v2, блокировка
  неоткалиброванного физического пульта, исключения клавиатура/virtual/REPLAY/WebHID/
  Gamepad/тест) и T-145 (hot plug attach/detach/reconnect, безопасный RC при отключении,
  подхват калибровки по ключу T-144) не затронули профиль FC и golden/хеши: `hover_fc`
  `0x3aa251d1f7b2bc05`, `hover_bf` `0x1de1f2f6b52d129d`, fixture
  `tests/fixtures/bf_configurator_e2e_transcript.hex` (LF SHA-256
  `67073ac319d098adc90445bca75f48507c38881522abe776fa30dc7df5009254`) — без
  (headless) сборках.
  (3 PASS + 1 SKIP), betaflight `ctest -LE "slow|level"` 72 (70 PASS + 2 SKIP),
  компаратор CR↔BF full 560 PASS (Level A 0 / Level B 0) / fast 133 PASS (0/0),
  `check_deps` (14), `check_flags` (32/141), `check_symbols` (9/77 723 и 10/146 249),
  `check_mojibake` (706), `py_compile`, `git diff --check` — PASS. CI в GitHub не
  проверялся по указанию PO (один прогон после T-144/T-145/T-135).

### T-147 (2026-12-22): MSP-мост BF Configurator — фоновый сервис, вкладки, save/reboot

- **Причины багов.** (1) `app_process_frame` вызывал `fc_step` только при активном окне/сцене
  (`sim_running`), поэтому при потере фокуса или свёртывании окна планировщик BF не выполнял
  `TASK_SERIAL` и MSP/CLI Configurator переставали отвечать. (2) Вкладки (режимы/моторы/приёмник/CLI)
  зависали по той же причине (нет обслуживания MSP/CLI в фоне) и из-за того, что часть длинных
  ответов/переход в CLI не дрейнилась без тика симуляции. (3) `save` в host-HAL был пустой заглушкой
  (`loadEEPROM`/`writeConfigToEEPROM`), поэтому настройки не сохранялись и терялись после reboot/restart.
- **Фоновый сервис (`app_bg_service(ctx, rounds)`).** При `focus_lost`/`sim_minimized` или паузе
  вместо `fc_step` вызывается `app_bf_bridge_poll` + `fc_msp_service()` (BF: `bf_host_msp_service` —
  два прохода `mspSerialProcess`, второй с временным виртуальным сдвигом +110 мс для отложенного
  выхода в CLI, после чего тик восстанавливается; либо `cliProcess()` в `cliMode`). В оконном цикле
  при свёрнутом окне и в headless-цикле при `sim_minimized` также крутится фоновый сервис (с
  `mt_app_sleep_ms(10)`), без рендера. `app_bf_request_info`/`app_bf_poll_info` при запущенном мосте
  не трогают VCP.
- **Reboot/save.** `app_bf_bridge` при `FC_STATUS_REBOOT_REQUIRED` сбрасывает только входной буфер
  (`fc_bridge_io_drop_input`), чтобы недоставленный хвост ответа «saving/Rebooting» ушёл клиенту;
  после остановки моста перезапрашивается `MSP_API_VERSION`/инфо. Для обновления настроек VCP
  используется `fc_msp_service()`.
- **Хранение настроек BF Configurator.** Снимок PG-реестра BF (формат `MTBF`: 16-байтовый заголовок
  с версией `EEPROM_CONF_VERSION`, записи `[u16 pgn, u8 version, u8 flags, u16 size, data]`,
  CRC16-CCITT) хранится в `fc_betaflight.c` (кэш переживает `bf_mem_reset`/reboot через `fc_reset`),
  а `mt_app` регистрирует файловый backend `settings_bf_nvm.bin` рядом с `settings_ui.json`
  (атомарная запись `.tmp`→rename; логи `BF_NVM path=... enabled=`, `BF_NVM_SAVED ... bytes= ok=`).
  Backend отключается при `--no-save` и в headless без `--settings`; каталог настроек должен
  существовать. Пишется только явное пользовательское сохранение (CLI `save`/`defaults` или
  `MSP_EEPROM_WRITE`/`MSP_SET_OSD_CANVAS`), служебные `writeEEPROM()` при инициализации датчиков
  не создают файл и не меняют `size: 0` (транскрипт/фикстура T-146 не изменились).
- **Сценарии и проверки.** Новые сценарии `bf-bridge-bg` (420 кадров: фон при `focus_lost`,
  `sim_minimized`, затем снова active), `bf-bridge-tabs` (260 кадров: MSP_API_VERSION/STATUS/CLI),
  `bf-bridge-save` (220 кадров: save/reboot и повторный запуск с тем же `--settings` для проверки
  персистентности). `tests/tooling/test_mt_app.py`: `run_bf_bridge_bg_e2e`, `run_bf_bridge_tabs_e2e`,
  `run_bf_bridge_save_e2e` (проверяет `settings_bf_nvm.bin` и сохранённый `p_pitch` между
  перезапусками); ручной прогон betaflight: `mt_app_test: PASS (e2e, 530 проверок)`. Unit:
  `test_fc_sitl_bf_msp` (`test_bg_service_no_step`, `test_save_reboot_persist`) — 179/0;
  `test_fc_sitl_bf_bridge` — 119/0; `test_app_bf_bridge` — 53/0 (включая фон без `env_step`).
- **Локальные гейты T-147 (Windows x64, clang-cl 20.1.8 + lld-link, Release/Ninja).**
  и `flight_control_parity_compare_fast` без peer); betaflight `ctest` (bf/app/e2e subset) 14/14
  (1 skipped); `det_hover_bf` PASS (golden не изменились); `check_deps` OK (14), `check_flags` OK
  `check_mojibake` OK (706), `git diff --check` чисто.
- **Границы:** `include/mt_api/*`, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не
  менялись. Не проверялись: реальное GUI-окно/сворачивание с SDL и живой BF Configurator (headless
  протокольный harness), CI в GitHub (по указанию PO).

### T-148 (2026-12-22): меню не рендерит сцену уровня и не тикает полёт

- **Найденные «меню»:** любой `ui_screen`, кроме `UI_SCREEN_FLIGHT` (`MAIN`, `LEVELS`,
  `GARAGE`, `PAUSE`, `OSD_MENU`, `RESULTS`, `RECORDS`, `SETTINGS`, `CALIBRATION`,
  `BINDINGS`), а также открытая модалка (`ui_state.modal != UI_MODAL_NONE` или
  `UI_STATE_FLAG_MODAL_OPEN`) — `app_menu_active()` в `src/app/mt_app.c`. Раньше
  `sim_running` отключался только для `PAUSE`/focus/minimized, поэтому на MAIN/LEVELS/
  SETTINGS/OSD_MENU/CALIBRATION/BINDINGS и в модалках на фоне рисовалась сцена
  (камера/уровень/пост/VTX/OSD) и тикал 8 кГц полёт с управлением HID → FC.
- **Полное отключение рендера сцены:** для меню `build_menu_frame()` не считает камеру,
  `video_link`, OSD и не передаёт уровень в `rr_render_frame`; окно вызывает новый
  приватный `rr_render_ui_only(&fd)` (`src/render/rr_core.c/.h`, не `include/mt_api/`):
  очищает default-framebuffer цветом фона и рисует только `RR_PASS_UI` (UI/quads/text),
  без level/sky/post/OSD, без `glDraw*` сцены; статистика обнуляет
  `objects_drawn/pvs_leafs/visible_leafs/objects_culled`. `RR_FLAG_CAPTURE` поддержан
  (скриншот меню), `RR_FLAG_VSYNC` игнорируется. `rr_render_frame` и golden-путь не
  менялись.
- **Отключение полётного тика/управления:** в меню цикл `app_process_frame` не вызывает
  `sim_step_tick` (нет `hid_tick_begin/hid_to_rc/fc_set_rc/cp_step/fc_step`),
  `hid_enabled=0`, состояние симуляции/FC заморожено (пауза не теряет позицию/батарею/
  ARM/газ), `app_tick`/UI-кадр/`ui_update`/`ui_build`/`ui_emit` и HID-сэмпл для
  калибровки/UI продолжают работать; в BF-сборке фоном дренится только MSP-мост
  (`app_bg_service`, без `fc_step`). При выходе в `FLIGHT` (resume/confirm/двойной клик)
  тик/управление/рендер сцены возобновляются с того же состояния.
- **Диагностика/счётчики:** лог переходов `mt_app: RENDER_MODE scene=0|1 menu=0|1
  screen=<id> modal=<n> frame=<n>`; в `mt_app: OK` — `flight_ticks=`,
  `menu_skip_ticks=`, `hid_ticks=`, `scene_frames=`, `menu_frames=`, `frame_scene=`;
  в оконной сводке — `scene_objects=`. В меню сводка `snr_db` инициализируется
  действующим фиксированным SNR, `last_osd_visible`/OSD-поля сохраняют последний
  полётный кадр (для диагностики), сам OSD в меню не рисуется.
- **Тесты:** `tests/unit/test_rr_core.c` — `test_render_ui_only_t148` (mock GL: без
  загруженного уровня, очистка default-framebuffer, 1 UI draw/2 треугольника, 0
  scene-объектов, отклонение scene/OSD-флагов, состояние после shutdown);
  `tests/tooling/test_mt_app.py` — headless (`mt_app_smoke` 113 проверок: дефолтный
  MAIN без тика/сцены/OSD, пресеты/уровни в меню `ticks=0/scene_frames=0`) и e2e
  (`mt_app_e2e` 493 проверки: stage4/bando сцены и тик только в FLIGHT, переходы
  `RENDER_MODE` включая модалку, settings 70 кадров без тика/рендера, input — кадры
  70/80 в одной паузе дают одинаковые `ticks/fluid_ticks/hid_ticks/cp_hash/fc_hash/
  scene_frames` при растущих `menu_frames/menu_skip_ticks/ui_frames`, а после RESUME
  кадр 62 снова FLIGHT с выросшими тиками/хешами/`scene_frames`; calib/calblock/
  hotplugcal проверяют отсутствие полётного тика в меню и его наличие в полёте);
  GL-режим расширен проверками меню (3 кадра MAIN: `scene_frames=0`, `frame_scene=0`,
  `scene_objects=0`, `ticks=0`, PNG UI) и паузного кадра `input --frames 80` с
  PNG-скриншотом, снижением `draw_calls/triangles` против полётного кадра и UI-пикселями.
- **Границы/не проверено:** `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  65/66 с предсуществующим/исправленным mojibake-замечанием — после правки
  `encoding_hygiene_test` PASS), `check_deps`, `check_flags`, `check_symbols`,
  `check_mojibake`, `py_compile`, `git diff --check` — OK. Реальный GL/SDL-прогон и
  betaflight-сборка локально не выполнялись (нет SDL submodule; BF — по согласованию
  пре-существующий clang-cl warning), проверяются CI/GL-режимом.

### T-149 (2026-12-22): реальная индикация загрузки уровня

- **Где была заглушка.** `ui_d_boot` рисовал жёсткие `512*0.64` и строку `boot.progress`
  «ЗАГРУЗКА ГЕОМЕТРИИ И ФИЗИКИ… 64 %» по таймеру `UI_BOOT_TICKS=400 мс`; фактическая
  загрузка (`scene_load_level_mem` + `scene_rebind`) выполнялась синхронно в одном кадре.
- **Реальные этапы (`src/app/app_loading.h/.c`, `mt_app.c`).** Подтверждение уровня
  (`UI_REQ_LOAD_LEVEL|UI_REQ_START_FLIGHT`) запускает пошаговую загрузку: один этап на
  кадр, проценты монотонны и соответствуют завершённым этапам:
  `read` slurp `.mtlvl` — 10 %; `parse` `rr_level_load` — 35 %; `upload`
  `rr_upload_level` (в headless пропускается, `skipped=1`) — 55 %; `preset` пресет/
  `video_link`/спавн/FC-конфиг — 70 %; `physics` `cp_create`+`app_level_colliders_apply`+
  `cp_reset`+FC — 85 %; `rebind` замена уровня/мира и сборка сцены/камеры/RC/видео — 95 %;
  `ready` `flight_active/flight_starts` — 100 %. Логи: `LOAD_BEGIN`,
  `LOAD_PROGRESS kind=level percent=N stage=<...> active=1 [skipped=1]` (стартовый 0 %
  + каждый этап), `FLIGHT_START` после 100 %, `LOAD_DONE` на следующем кадре (снятие
  оверлея). Пока загрузка/100 %-кадр активны, кадр идёт в UI-only режиме T-148 без
  рендера сцены и полётного тика. Ошибка этапа очищает временные ресурсы, закрывает
  прогресс и возвращает на LEVELS с error-banner (`app_fail_flight_start`). Сценарии
  `stage4`/`bando`/`select-start`/`dblclick`/`snr`/`restart`/`hotplugcal` синхронизированы
  под добавленные кадры загрузки; в `input` события после старта сдвинуты на +8 кадров
  (пауза 62, возврат 66, язык 70, пауза 74), чтобы окно полёта до паузы сохранило ARM
  5200 тиков. Новый сценарий `loading` (40 кадров: MAIN→LEVELS→CONFIRM).
- **Тесты.** `test_app_loading` (`app_loading_unit`, 55 проверок): таблица процентов
  строго монотонна 0→100 %, нет 64-заглушки, порядок/уникальность этапов, пропуск
  READ/PARSE/UPLOAD при повторном пресете; `test_ui_layer` — `test_t149_loading_progress_ui`
  (997 проверок); `tests/tooling/test_mt_app.py` — `validate_load_progress()` в `stage4`
  и отдельный e2e-блок `loading` (повторный прогон даёт идентичную последовательность
  прогресса и хеши полёта, `LOAD_PROGRESS` 0→10→35→55→70→85→95→100, `skipped=1` для
  upload в headless, 100 %→`FLIGHT_START`→`LOAD_DONE`→полёт; `mt_app_e2e` 529 проверок,
  `mt_app_smoke` 113).
- **Границы/не проверено:** `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md` не менялись; реальный GL-прогон загрузки (`gl_ready=1`,
  `rr_upload_level` на GPU) локально не выполнялся (нет SDL submodule), проверены

### T-151 (2026-12-22): диагностический CSV-лог полёта и Blackbox для расследования раскачки roll

**Назначение.** Лёгкая буферизованная запись параметров полёта для анализа T-152
(раскачка roll) и сверки с Betaflight Blackbox. На физику/детерминизм/golden не влияет:
в тике только `fprintf` в буфер 64 КБ, без обращений к симуляции/FC; в headless/e2e/perf
по умолчанию выключен.

**Включение (CLI `mt_app`).**
```text
--flight-log[=<dir>]         включить CSV-лог (по умолчанию <dir>=output/logs)
--no-flight-log              отключить (в т.ч. в интерактивном окне)
--flight-log-rate <Hz>       частота сэмплов 1..1000, делит 1000 и 8000
                             (по умолчанию 1000 => каждый 8-й тик 8 кГц, шаг t_ms=1)
--flight-log-max-rows <N>    лимит строк на сегмент (по умолчанию 600000)
--blackbox / --no-blackbox   запись Blackbox .bbl (только betaflight-сборка)
--blackbox-out <file.bbl>    явный путь .bbl (иначе рядом с CSV)
```
- **По умолчанию (T-165):** запись лога **выключена** во всех режимах (включая
  интерактивное окно) — управляется настройкой UI «Писать логи полёта»
  (`settings_ui.json`, ключ `"flight_log"`, по умолчанию `0`; отсутствие поля в
  старых файлах = ВЫКЛ). При включённой настройке — прежний формат T-151:
  `<cwd>/output/logs/<YYYYMMDD-HHMMSS>/flight.csv` и `meta.json` (каталог
  создаётся автоматически только при старте полёта; при совпадении секунды —
  суффикс `-2`, `-3`, …). Явные `--flight-log[=<dir>]` / `--no-flight-log`
  имеют приоритет над настройкой; `--no-flight-log` выключает всегда.
- **Betaflight-сборка:** при включённом логе Blackbox включается автоматически
  (`--no-blackbox` отключает): `fc_config.bb` = `FLASH` (W25Q128/flashfs, существующий
  T-012), `sample_rate_div=8` (1 кГц, как CSV), `high_resolution=1`. При выходе/рестарте
  `.bbl` выгружается в `<session>/flight.bbl` (`flight_2.bbl` при повторных сегментах)
  или в `--blackbox-out`; в лог пишется `mt_app: BLACKBOX_DUMP path=... bytes=...`.
  `.bbl` не создаётся. `--blackbox` без `--flight-log` создаёт только сессию/meta и `.bbl`.

**Файл `flight.csv`.** Один файл на сегмент полёта (первый — `flight.csv`, после рестарта
/ повторного входа в полёт — `flight_2.csv`, …): сегменты не смешиваются, `t_ms` каждого
начинается с 0. Внутри сегмента `t_ms` монотонен с шагом `1000/rate` мс (при 1000 Гц —
ровно 1 мс); первая строка — `t_ms=0` (начальное состояние полёта), далее каждый 8-й тик
8 кГц. Заголовочные `#`-комментарии содержат `format_version=1`, `backend`, `app_version`,
`git_commit`, `preset`, `level`, `seed`, `sample_rate_hz`, `timezone=UTC`,
`local_timezone_offset_min`, `wall_start_utc`, `session_local`, `columns`, `units`; рядом
пишется `meta.json` с теми же полями (плюс сегменты/строки/`limit_reached`/`closed_utc`).
События и пометки — строки `# event=...`: `start segment=N`, `pause`, `resume`, `restart`,
`reset`, `limit rows=... max_rows=...`, `end reason=... rows=...`.

Колонки (числа с точкой, C locale; stdlib `csv`/pandas с `comment='#'`):

| колонка | единицы / смысл |
|---|---|
| `t_ms` | сим-время с начала полёта (сегмента), мс; шаг `1000/rate` (по умолчанию 1 мс) |
| `wall_time` | реальное UTC-время сэмпла, ISO-8601 с миллисекундами (`...Z`) |
| `wall_ms` | то же в epoch ms UTC (для сопоставления с внешними логами/Blackbox) |
| `rc_a`,`rc_e`,`rc_t`,`rc_r` | RC-кадр на входе FC (AETR: roll/pitch/throttle/yaw), мкс 1000..2000 (после `rc_frame_to_fc`/stick mode) |
| `roll`,`pitch`,`yaw` | угловые скорости/гироскоп `cp_state.gyro_body`, рад/с, FRD (ADR-024) |
| `armed` | 0/1 (`FC_STATUS_ARMED`) |
| `status` | `fc_outputs.status_flags` hex (`0x%08x`) |
| `m0`..`m3` | `fc_outputs.motor_cmd` (FR,RL,FL,RR), 0..1 |
| `dshot0`..`dshot3` | `fc_outputs.dshot` (FR,RL,FL,RR), 0..2047 |

Ограничение размера: на сегмент по умолчанию 600000 строк (~10 мин при 1 кГц, ~50 МБ;
ориентир ~5–10 МБ/мин). При достижении лимита в файл пишется
`# event=limit ...` + `# event=end reason=limit`, файл корректно закрывается,
печатается `mt_app: FLIGHT_LOG_LIMIT ...` (ровно 1 раз), в сводке `limit_reached=1`.
Выход закрывает сегмент (`# event=end reason=exit`), печатает
`mt_app: FLIGHT_LOG path=... rows=... segments=... limit_reached=...`. Позиция/пауза:
в меню/паузе тик не идёт (сэмплы не пишутся), при входе/выходе — `# event=pause/resume`;
`t_ms` после паузы продолжает сим-время полёта.

**Сравнение с Betaflight Blackbox.** `scripts/compare_flight_log_bb.py` (только stdlib
Python 3.11+; парсер `.bbl` Data version 2: заголовки `H Field I/P/S`, I/P/S-кадры с
предикторами и кодировками `SIGNED/UNSIGNED_VB`, `NEG_14BIT`, `TAG2_3S32`,
`TAG2_3SVARIABLE`, `TAG8_4S16`, `TAG8_8SVB`, `NULL`, события `E`, `G`/повторный `H`):
```powershell
python scripts/compare_flight_log_bb.py --csv output/logs/<datetime>/flight.csv `
  --bbl output/logs/<datetime>/flight.bbl --json report.json
```
Отчёт: смещение/лаг по roll-гироскопу (`lag_ms_roll`, поиск −50..+50 мс), для каналов
`gyro_roll/pitch/yaw`, `rc_a/e/t/r`, `m0..m3` — `rms`, `max`, `mean`, амплитуда
CSV/BBL и доминирующая частота (для гироскопов). Пересчёт единиц: BB `gyroADC` — deg/s ×
`gyro_scale` / `10^high_resolution`, sensor frame → FRD знаками `--gyro-sign` (по
умолчанию `+1,-1,-1`, как `sensor_sign_gyro` в `mt_sim_fc_default_config`), затем rad/s;
BB `rcCommand[0..2]` — смещение от центра (после /high_res) → мкс `1500 + v`, [3] —
throttle мкс; BB `motor[i]` (BF порядок RR,FR,RL,FL, PWM 1000..2000) → 0..1 и
контрактный порядок FR,RL,FL,RR. **Важно:** BF пишет `rcCommand` внутреннего контура
(после CRSF-маппинга/сглаживания/actual rates и `FEATURE_THRUST_LINEAR`), поэтому
throttle/моторы могут систематически отличаться от сырых мкс CSV на десятки мкс/единиц —
метрики показывают факт и величину расхождения; точная сверка 1:1 проверена на
синтетическом `.bbl` и на фикстуре `docs/handoff/evidence/AUDIT-006-A-001/capture.bbl`.
Пример чтения CSV на stdlib Python:
```python
import csv
with open(path, encoding="utf-8") as f:
    rows = [r for r in csv.DictReader(l for l in f if not l.startswith("#"))]
t_ms = [float(r["t_ms"]) for r in rows]
```
Готовый парсер/метрики — `scripts/compare_flight_log_bb.py` (`parse_bbl`, `read_flight_csv`,
`compare`).

**Тесты.** `tests/unit/test_app_flight_log.c` (`app_flight_log_unit`, 73 проверки:
формат/шаг/UTC/лимит/сегменты/meta/BB-only); `tests/tooling/test_flight_log_compare.py`
(`flight_log_compare_selftest`, 33 проверки: синтетический `.bbl` 1600 кадров high_res,
точечная сверка всех полей, лаг ±5 мс, реальная фикстура `capture.bbl` 18436 кадров);
`tests/tooling/test_flight_log_e2e.py` (`flight_log_e2e`, 2864 проверки BF / 2844 CR; T-158:
полный газ 2000 мкс — rms roll/pitch/yaw < 0.05 рад/с, моторы > 0.90 без асимметрии):
дефолт-off в headless, `output/logs/<datetime>/flight.csv`+`meta.json`, колонки, шаг 1 мс,
монотонность, ISO/`wall_ms`/`wall_start_utc`, rc ≡ summary, armed после 650 мс, конечность
roll/pitch/yaw, повторяемость без wall-колонок, `--no-flight-log`, лимит 50 строк,
частота 500 Гц, сегменты рестарта, ошибки аргументов, v1-plus; для BF — `.bbl` рядом
`ctest -LE slow -j4` **69/69 PASS** (2 SKIP: GL smoke без SDL, compare без peer);
betaflight clang-cl 19.1.7 (локальный fallback, 20.1.8 в среде отсутствует) + lld-link
`ctest -LE "slow|level" -j4` **77/77 PASS**; гейты `check_deps` OK (14),
`check_flags` OK (32 gcc / 141 clang-cl), `check_symbols` OK (9/69333 CR,
10/147438 BF), `check_mojibake` OK (711), `py_compile`, `git diff --check` — OK.
Логи в git не коммитятся (`output/` уже в `.gitignore`); реальный пульт/PO-логи —
после приёмки (T-152).

### T-150 (2026-12-22): HID hot-plug/имя пульта и авто-калибровка при блокировке

- **Корневые причины.** Активным пультом могла стать мышь `MI Mouse A1w Col02`
  (`0xf1f2`) из-за fallback в hot-plug/перечислении `platform_hid` (исправлено в
  ядре, см. `docs/handoff/platform_hid.md`); UI показывал имя через независимое
  `hid_enumerate` с fallback, а `app_ui_link_sync` считал баннер DISCONNECTED,
  потому что для мыши не было сэмплов. В настройках оставалось «КЛАВИАТУРА», в
  меню висел «ПУЛЬТ ОТКЛЮЧЁН … (RC НЕЙТРАЛЬ)».
- **Единый источник имени/статуса (`mt_app.c`).** `app_hid_refresh_state` строит
  `hid_active_name` (`Product (VID:PID)`) только из активного hot-plug-контроллера
  (`hid__hotplug_status_get/device_get`) и передаёт в UI через
  `ui_hid_device_name_set`; `hid_link_connected` = открытый активный контроллер
  (или есть сэмплы) без keyboard fallback. `app_ui_link_sync` даёт CONNECTED для
  подключённого пульта (баннер не рисуется), FALLBACK/DISCONNECTED/BLOCKED — для
  отключённого/заблокированного; `in.pad_connected` и `app_ui_cal_sync` используют
  тот же источник.
- **Авто-калибровка при блокировке (T-150 п.2).** В `app_process_requests` при
  `hid_cal_blocked` запросы `UI_REQ_LOAD_LEVEL|UI_REQ_START_FLIGHT` и
  `UI_REQ_RESUME_FLIGHT` больше не игнорируются: `FLIGHT_BLOCKED` + лог
  `CALIBRATION_AUTO_OPEN`, контекст (`level_id`/пресет/экран возврата LEVELS или
  PAUSE/биты запроса) сохраняется, экран переводится в
  `UI_SCREEN_CALIBRATION` через `ui_go` (`ui_calibration_enter`), уровень не
  загружается и полёт не стартует. После успешного сохранения калибровки
  `app_cal_auto_resume` возвращает на LEVELS/PAUSE и повторяет действие
  (`CALIBRATION_AUTO_RESUME`, `LOAD_BEGIN`/`FLIGHT_START` или `RESUME`);
  отмена/ошибка (`UI_EVT_CALIBRATION_COMPLETED result!=0` или повторная блокировка
  после сохранения) — `CALIBRATION_AUTO_ABORT` + `ui_calibration_reset` и возврат
  на LEVELS с баннером (`cal.auto_cancel`/`cal.auto_fail`). Исключения
  T-144 (клавиатура/виртуальный/веб-HID/тест) не затронуты.
- **Сценарии/e2e.** `calblock` (220 кадров): авто-открытие мастера при старте без
  калибровки, прохождение 6 шагов синтетикой, сохранение `test:default`, возврат и
  успешный старт (`LOAD_BEGIN`/`FLIGHT_START` строго после `CALIBRATION_SAVED`);
  `--frames 60` проверяет блокировку без загрузки уровня/полёта. `hotplugcal`:
  в список добавлены MI Mouse A1w (`0xf1f2`) и клавиатура (игнорируются, в логах
  и списке только пульты), отмена авто-мастера при B, затем старт после
  подключения откалиброванного A. Новый сценарий `calblock-resume` (120 кадров):
  полёт A → пауза → подмена на неоткалиброванный B → RESUME блокируется и
  открывает мастер из PAUSE → отмена возвращает LEVELS, `RESUME` не выполняется.
  `mt_app_e2e` PASS (551 проверка), `mt_app_smoke` — см. прогон гейтов T-150.
- **Границы:** `include/mt_api/*`, `research/`, `docs/STATUS.md`,
  `docs/ORCHESTRATOR_LOG.md` не менялись; реальный ввод PO-железа не проверялся,
  используются debug/virtual HID сценарии.

### T-152 (2026-12-23): автореспавн с подключённым Betaflight Configurator — сброс FC/AHRS/PID

- **Причина.** `cb_respawn_internal()` ставит `CP_STATE_FLAG_RESPAWNED`, но `sim_step_tick()` только
  считал `ctx->respawn_count`; FC продолжал работать на состоянии упавшего дрона: AHRS Betaflight
  PID/фильтры также не сбрасывались. Ручной рестарт (`app_reset_flight`/`fc_reset`) сбрасывал, автореспавн — нет.
- **Изменение.** В `sim_step_tick()` при `CP_STATE_FLAG_RESPAWNED` вызывается внутренний
  `fc_on_respawn(s->fc)` (`src/fc_sitl/bf_host/fc_sitl_ext.h`, публичный API не менялся):
  Betaflight — `imuSetAttitudeQuat(1,0,0,0)` + `pidResetIterm()` (патч `0035-host-hal-respawn-reset.patch`),
  при успехе лог `mt_app: FC_RESPAWN_RESET respawns=N`. Включение `fc_sitl_ext.h` в `mt_app.c` сделано
  безусловным (заголовок бэкенд-нейтральный).
  (`test_respawn_msp_attitude`: ARM -> переворот -> автореспавн -> MSP_ATTITUDE roll/pitch ≈ 0, моторы
  `ctest -LE slow` 78/78, `mt_app_e2e` PASS; `det_*`/golden не изменились.
- **Границы:** живой Configurator/окно не проверялись (протокольный MSP harness); диагностика раскачки
  осей вынесена в T-158.

### T-159 (2026-12-23): FOV и угол подъёма камеры в полёте и в настройках

- **Настройки.** `settings_graphics.json` (`format_version 1`, schema без изменений) в объекте
  `settings`: `camera_fov_deg` (60..150°, по умолчанию **110**) и `camera_tilt_deg` (0..60°, по
  умолчанию **30**). Поля независимы от пресета графики (как окно/разрешение/VSync), не переводят
  пресет в Custom; старые файлы без полей получают дефолты 110°/30° (совместимо, без миграции
  версии); значения вне диапазона клампятся (`ui_gfx_clamp`, `app_graphics_parse_json`).
  Вкладка «Дрон/VTX»: строки 9 «FOV камеры» (`set.camera_fov`) и 10 «Угол камеры»
  (`set.camera_tilt`), правка ←/→ с шагом 1°, RU/EN-подписи и подсказки.
- **Применение к рендер-камере.** `app_apply_camera_controls()` кламп + `scene.rig.tilt_deg`
  (view-матрица и `rr_camera.cam_tilt_deg`) + приватный канал `ui_camera_state_set()`.
  В `build_frame()` после `mt_cam_build_view()` `camv.hfov_deg` переопределяется пользовательским
  FOV до `build_rr_camera()` → `rr_camera.fov_deg`/`proj`. **Приоритет пользовательского FOV над
  HFOV профиля линзы**: дисторсия `k1/k2`, модель линзы и аналоговый тракт сохраняются из профиля
  P1..P5; `include/mt_api/` не менялся. Шаг 1°, повтор — штатный SDL key-repeat (`repeat` в логе).
- **Полёт.** Стрелки ←/→ меняют FOV (−/+1°), ↑/↓ — tilt (−/+1°) в чистом экране FLIGHT (без
  модалок, CMS, загрузки; в PAUSE/SETTINGS и остальных экранах стрелки работают по существующей
  логике UI). Изменение сразу применяется к камере, логируется
  `mt_app: CAMERA_MANUAL fov=.. tilt=.. screen=flight repeat=.. saved=..` и сохраняется в
  `settings_graphics.json` (кроме `--no-save`/disabled), поэтому переживает рестарт полёта и
  приложения. Итоговая сводка: `gfx_camera_fov`, `gfx_camera_tilt` (настройки),
  `cam_fov`, `cam_tilt` (фактические значения последнего `rr_camera`), `cam_manual`.
- **Сценарий/тесты.** Новый headless-сценарий `camera` (260 кадров): правка FOV/tilt в настройках,
  сохранение, полёт со стрелками, пауза и стрелка в паузе (камера не меняется), возобновление;
  итог 112°/32°, 6 ручных изменений. `test_app_graphics` (дефолты/JSON/клампы/легаси) 196 checks,
  `ui_layer_unit` (строки DRONE, стрелки настроек, плашка FLIGHT RU/EN, FPS скрыт, HUD 125%,
  640×360) 1159 checks, `mt_app_e2e` (сценарий `camera`, сохранение/перезагрузка/клампы/легаси,
  Golden UI обновлён только для FLIGHT (`0x75665428bb6a3955`) из-за новой надписи камеры в плашке.
- **Границы:** живой ввод PO/реальный пульт не проверялись (синтетические клавиши/сценарий);
  golden симуляции/паритет CR↔BF не затронуты (FOV/tilt — только презентация).

### T-161 (2026-12-23): FPS за скользящее окно ~500 мс и показ FPS в заголовке MAIN

- **Окно 500 мс (`src/app/app_fps_window.h/.c`, unit `app_fps_window_unit`).**
  `ui_fps_est` больше не среднее за всю сессию: в оконном цикле `mt_app` метки кадров
  (после swap) подаются в `app_fps_window_push(&fps_win, last_frame_ns)`; оценка — число
  интервалов между метками в окне `[now − 500 мс, now]` / прошедшее время (целочисленное
  `intervals*1e9/elapsed`, округление до целого). Граница окна — последняя метка `≤ cutoff`
  (чтобы окно покрывало ~500 мс); при истории `< 500 мс` используется доступное окно
  (старшая метка). Пока период `< 50 мс` (`APP_FPS_WINDOW_MIN_SPAN_NS`) возвращается пустое
  значение/последняя оценка — без скачков на первых кадрах. Разрыв `> 2 с` (пауза/сворачивание)
  не считается границей окна — после resume оценка восстанавливается за ~500 мс. Дубликат/немонотонная
  метка не ломает окно (возвращается последняя оценка). Кольцо на `APP_FPS_WINDOW_CAP=256`
  меток (500 мс при ~500 FPS), аллокаций нет. Итоговая сводка perf (`fps`/`ms` в `print_summary`)
  по-прежнему считает среднее за прогон; физика/детерминизм/рендер-детерминизм не затронуты.
- **Тесты.** `tests/unit/test_app_fps_window.c` (`app_fps_window_unit`, 22 проверки):
  пустое окно/дубликаты, 60/30/120/144 FPS, смена 60→120 (rolling, не среднее), 1 кадр/с
  (граница ≤ cutoff), пауза 10 с (оценка не прилипает), немонотонность, джиттер 10/20 мс,
  длинная сессия 5000 кадров (кольцо ограничено), NULL/ноль. `ui_layer_unit` расширен
  `test_t161_header_fps`; `mt_app_e2e`/`mt_app_smoke` без изменений.
  `C:\Users\Kot\AppData\Local\Temp\gigatool\build-t161-clean`):** configure/build PASS;
  `ctest -LE slow -j4` **70/70 PASS** (2 ожидаемых SKIP: `mt_app_gl_smoke` без SDL,
  `flight_control_parity_compare_fast` без peer); `mt_app_e2e` PASS, `ui_layer_unit` PASS,
  `app_fps_window_unit` PASS, `app_graphics_unit` PASS; `check_deps` OK (14),
  `check_flags` OK (32, gcc), `check_symbols --platform windows` OK (9 библиотек, 69 422
  инструкции), `check_mojibake` OK (721 файл, 140 бинарных), `git diff --check` чисто;
  `clang-format` по новым файлам OK (предсуществующие отклонения старых файлов не трогались).
  BF (`clang-cl` 23.1.3 + `lld-link`, headless, `MT_FC_BACKEND=betaflight`,
  `C:\Users\Kot\AppData\Local\Temp\gigatool\build-t161-bf`): configure/build PASS;
  `ctest -LE slow -j4` **79/79 PASS** (те же 2 ожидаемых SKIP); `check_flags` OK (141,
  clang-cl), `check_symbols --platform windows` OK (10 библиотек, 146 552 инструкции),
  `check_mojibake` OK (721), `git diff --check` чисто; `mt_app_e2e`, `ui_layer_unit`,
  `app_fps_window_unit`, `app_graphics_unit` PASS; `det_*`/golden CR↔BF не изменились.
- **Границы:** реальный GL/SDL-прогон окна и ручной визуальный контроль заголовка MAIN
  локально не выполнялись (headless-сборка без SDL); `include/mt_api/*`, `research/`,
  `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не менялись.

### T-162 (2026-12-23): NVM рядом с mt_app.exe, Save and Reboot, приёмник/вход всегда

- **NVM BF Configurator:** файл перенесён из CWD/каталога settings_ui.json в каталог исполняемого файла
  `mt_app.exe` — `betaflight_eeprom.bin` (имя зафиксировано `APP_BF_NVM_FILE` в `src/app/mt_app.c`).
  Загрузка при старте, атомарная запись `.tmp` -> `MoveFileExA(REPLACE_EXISTING|WRITE_THROUGH)`
  (POSIX `rename`), обработка отсутствующего/повреждённого файла (валидация `MTBF`/CRC в host-HAL:
  дефолты, затем перезапись). Логи `BF_NVM path=... enabled=1`, `BF_NVM_LOAD ... bytes=`,
  `BF_NVM_SAVED ... bytes=... ok=1`. Отключается `--no-save` / headless без `--settings`.
- **Save and Reboot hang:** причина — `mspRebootFn()` в `src/main/msp/msp.c` после возврата host-HAL
  `systemReset()` попадал в `while (true) ;` (в прошивке туда не возвращаются). Патч
  `0036-host-hal-msp-reboot-return.patch` под `FC_SITL_VIRTUAL_CLOCK` возвращает управление в MSP;
  reboot-флаг обрабатывает приложение (`BF_BRIDGE_REBOOT` -> `fc_reset`/`BF_NVM_LOAD`).
- **Приёмник/вход всегда:** `app_input_tick()` в `mt_app.c` обновляет физический RC-вход
  (`hid_tick_begin -> hid_to_rc -> stick_mode -> sim.rc`) в полёте, меню, паузе, неактивном
  и свёрнутом окне; игровой тик/физика/UI-действия по-прежнему отключены в неподходящих экранах
  (`app_menu_active`), на экранах калибровки/привязок сырые сэмплы забирает мастер. Добавлены счётчики
  `hid_live_ticks`/`hid_live_changes` и лог `RC_LIVE`; сценарий `rx-always` и проверки
  `run_rx_always_e2e` (меню/пауза/focus_lost/minimized/возврат в полёт).
  `mt_app_smoke` PASS (114/114), `fc_sitl_bf_msp`, `fc_sitl_bf_bridge`, `app_bf_bridge_test`,
  `platform_hid_unit`, `ui_layer_unit` PASS; `check_deps`/`check_flags` (32/141)/
  `check_symbols` (8/9 библиотек)/`check_mojibake`/`git diff --check` PASS. Golden не менялись.
- **Реальный Betaflight Configurator 10.9.0 (tcp://127.0.0.1:5761, SITL 4.5.1 BTFL):**
  PID-вкладка -> изменение Yaw P -> «Сохранить» -> лог `BF_NVM_SAVED ... bytes=2775 ok=1` /
  `BF_NVM_LOAD`; вкладка «Конфигурация» -> «Сохранить и Перезагрузить» -> `BF_NVM_SAVED`,
  `BF_BRIDGE_REBOOT requested=1`, `BF_BRIDGE_CLIENT connected=0`, `mt_app` не завис;
  повторное «Подключиться» -> `BF_BRIDGE_CLIENT connected=1 port=5761` (Configurator 10.9.0
  переподключается вручную; порт и прошивка видны). Evidence: лог `docs/handoff/evidence/T-162/mt_app-real-configurator.log`; скриншоты сессии — локально в build/bf/real_cfg/evidence/ (бинарники в репозиторий не коммитятся).
- **Границы:** реальный физический USB-пульт на этой машине не подключался (проверка ввода —
  синтетический HID + unit `platform_hid_unit` для клавиатурного fallback; клавиатурный backend
  использует прежний `hid_keyboard_tick`); GUI-окно mt_app с SDL/GL отдельно не запускалось,
  реальный Configurator работал через headless-мост с реальными TCP/MSP-сессиями.

### T-165 (2026-12-23): настройка «писать логи полёта», по умолчанию ВЫКЛ

- **Настройка UI (`src/ui`, приватный канал, `include/mt_api/*` не менялся).** В
  `ui_ctx` добавлено `flight_log` (`ui_flight_log_get/set` в `ui_gfx.h/.c`, UI-local,
  не входит в `ui_state_hash`), по умолчанию `0`. Вкладка «Интерфейс» (вкладка 0)
  расширена до 6 строк: строка 5 `set.flight_log` («Писать логи полёта» / «Write
  flight logs»), значение `set.on/set.off`, подсказка `set.flight_log_tip` (RU/EN),
  переключение RIGHT/LEFT, событие `UI_EVT_VALUE_CHANGED 0x1005`, dirty-флаг;
  сброс SYS возвращает `flight_log=0`.
- **Хранение (`settings_ui.json`).** `app_settings_state.flight_log`; загрузка
  `json_get_bool("flight_log")` (bool/int, нормализация в 0/1, мусор = 0), запись
  `"flight_log": 0|1` (format_version 1, аддитивно), отсутствие поля = ВЫКЛ
  (миграция старых файлов без перезаписи до сохранения). `mt_app` синхронизирует
  значение из UI (`app_sync_flight_log_from_ui`) при событиях и перед сохранением.
- **Поведение `mt_app`.** `app_init_flight_log` вызывается после загрузки
  `settings_ui.json` (раньше лог включался до настроек): эффективные значения
  `--no-flight-log` > `--flight-log[=<dir>]` > `--blackbox*` > `settings.flight_log`
  (default OFF). При OFF `flog.cfg.enabled=0`, `output/logs` не создаётся, сессии/
  CSV/meta не открываются (в т.ч. обычный запуск/меню/полёт); при ON — прежний T-151
  (сегменты, лимиты, CSV/meta, авто-Blackbox в BF-сборке). Явные CLI-флаги
  работают как раньше: `--flight-log=<dir>` включает CSV даже при OFF, `--no-flight-log`
  выключает даже при ON, `--blackbox` без CSV создаёт сессию/meta+`.bbl` (BF),
  `--blackbox-out` — явный путь. Переключение настройки в UI во время запуска
  применяется (`FLIGHT_LOG_CONFIG ... source=ui`, при выключении активный сегмент
  закрывается `setting_off`). Диагностика: `FLIGHT_LOG_CONFIG enabled=.. csv=..
  blackbox=.. source=setting|ui|cli`, в сводке `settings_flight_log=`.
- **Сценарий/e2e.** Новый детерминированный `--scenario flight-log` (60 кадров:
  настройки → строка 5 → RIGHT → BACK/сохранение). `tests/tooling/test_mt_app.py`:
  default OFF без `output/`, миграция (нет поля = OFF), UI-переключение ON/save/reload
  (`"flight_log": 1`, `output/logs/*/flight.csv`+`meta.json`, BF `.bbl`), OFF обратно,
  приоритет `--flight-log[=<dir>]` и `--no-flight-log`; `test_flight_log_e2e.py`
  (default-off, явные флаги, лимиты, сегменты, BB) без регрессий. `test_ui_layer.c`:
  вкладка «Интерфейс» 6 строк, строка 5/toggle/event/dirty. Golden-хеши не менялись.
- **Границы:** ручной прогон в окне SDL/GL не выполнялся (headless e2e + сборки
  SDL/BF проверяются CI/локально); реальный пульт не затрагивался.

### T-181/T-182 (2026-12-24): BF Blackbox/модуль памяти, hot-toggle лога; CSV по ARM/DISARM, папка на полёт, порог 3 с

- **T-181 (BF Blackbox/FLASHFS).** `app_preset_prepare` теперь всегда (`MT_FC_BACKEND_BETAFLIGHT`)
  задаёт `fcfg.bb.enabled=1`, `device=FC_BB_DEVICE_FLASH` (W25Q128, `flash_kb=16384`, 16 МиБ,
  `sample_rate_div=8`, `high_resolution=1`) независимо от настройки «Писать логи полёта» и
  CLI-флагов — Betaflight Configurator всегда видит модуль памяти (`MSP_DATAFLASH_SUMMARY`,
  cmd 70: flags bit1 supported, total 16 МиБ). `flog.cfg.blackbox_enabled`/`--no-blackbox`/OFF
  управляют только выгрузкой `.bbl` приложением, не наличием FLASHFS у FC. После полёта
  (`disarm`/`restart`/`reset`/`exit`/`setting_off`) память BB очищается (`fc_blackbox_erase`),
  чтобы каждая папка полёта содержала `.bbl` только этого полёта; короткий/выключенный полёт
  запись не оставляет. `--blackbox` без CSV (`--no-flight-log --blackbox`, bb-only) создаёт
  папку/meta+`.bbl` без `flight.csv`.
- **T-181 hot-toggle.** `app_flight_log_apply_runtime` (UI `RIGHT` по строке 5 → `source=ui`)
  при ВЫКЛ завершает текущий полёт/сегмент (`reason=setting_off`, `FLIGHT_LOG_END`), выгружает
  `.bbl` (если полёт >= порога и BB включён) и очищает BB FC; при ВКЛ без перезапуска начинает
  новую запись: если FC уже armed и полёт активен — с текущего момента (новая ARM-запись t_ms=0),
  иначе — по следующему rising edge ARM. FC/MSP-мост/Configurator не перезапускаются.
  Приоритеты CLI/настройки: `--no-flight-log` (sticky) > `--flight-log[=<dir>]` > `--blackbox*`
  (`--no-blackbox` sticky) > `settings.flight_log` (default OFF). Матрица (BF):
  | Условие | CSV | `.bbl` | FLASHFS/модуль памяти |
  |---|---|---|---|
  | setting OFF (default), без CLI | нет | нет | есть (Configurator видит) |
  | setting ON | да (полёт >= 3 с) | да | есть |
  | `--flight-log[=<dir>]` (setting OFF) | да | да | есть |
  | `--no-flight-log` (+setting ON) | нет | нет (если не `--blackbox`) | есть |
  | `--no-blackbox` (+`--flight-log`) | да | нет | есть |
  | `--blackbox` / `--blackbox-out` (`--no-flight-log`) | нет | да / в явный путь | есть |
- **T-182 (ARM→DISARM).** Полёт = rising edge `FC_STATUS_ARMED` в `fcout.status_flags` после
  `fc_step` → falling edge. На каждый полёт — отдельная папка `output/logs/YYYYMMDD-hhmmss(-N)`
  (локальное время момента ARM), в ней `flight.csv` + `meta.json` (+ `flight.bbl` в BF при
  включённом BB). `t_ms` — симуляционное время от ARM/начала записи (`t_ms_origin=ARM`),
  первая строка `t_ms=0, armed=1`, шаг `1000/rate_hz` мс, отсчёт каждого сегмента с нуля.
  Строки до порога буферизуются в памяти (не теряются); папка/файлы/meta создаются только при
  достижении `min_flight_ms=3000` (симуляционное время ARM→DISARM), короткий полёт
  отбрасывается (`FLIGHT_LOG_DISCARD ... reason=short`, папки/0-байтных файлов нет).
  На DISARM немедленно `fflush`/`fclose` CSV, финализируется `meta.json` (`closed=true`,
  `duration_ms`, `end_reason`, `t_ms_origin`, `min_flight_ms` — аддитивно), выгружается `.bbl`;
  после disarm файл полный и читаемый. `app_reset_flight`/reset/exit/setting_off завершают или
  перезапускают запись с reason; при ручном restart после сохранённого сегмента сессия остаётся
  и следующий сегмент пишется в `flight_2.csv` (T-151-совместимость, покрыто unit-тестом).
  Рестарт до 3 с отбрасывается (`restart_short`). Лимиты `--flight-log-max-rows` (в т.ч. limit
  до 3 с — файл материализуется/финализируется на пороге), `rate_hz`, CLI T-165 и UI-настройка
  сохранены.
- **Сценарии/e2e/unit.** `--scenario flight-log-cycle` (560 кадров: ARM→DISARM→ARM→DISARM,
  два полёта по ~3.25 с), `flight-log-short` (1 с → discard), `flight-log-hot` (ON→OFF в паузе,
  `setting_off`), `flight-log-hot-on` (OFF→ON, новая запись), `flight-log-fullthrottle`
  (T-158: длинный полёт с финальным полным газом). `tests/unit/test_app_flight_log.c`:
  буферизация/порог/дискрад/две папки/`flight_2.csv`/meta. `tests/tooling/test_flight_log_e2e.py`
  переписан под ARM-семантику (snr 320 для длинных полётов, короткий discard, цикл 2 папок,
  hot-toggle OFF/ON, bb-only, `--no-blackbox`, restart); `test_mt_app.py`: T-165 ON/CLI на
  длинном полёте + BF `MSP_DATAFLASH_SUMMARY` (OFF и ON, flags supported, total 16 МиБ);
  BF `.bbl`/сравнение CSV↔BBL сохранены. Golden-хеши не менялись.

### T-164 (2026-12-23): EEPROM save/restart + шрифт OSD + RC-вход в фоне

- **Корневые причины (T-162 остаточные):** (1) `MSP_EEPROM_WRITE`/`MSP_SET_REBOOT` в
  Betaflight отклонялись при `ARMING_FLAG(ARMED)` — реальный сценарий «открыт полёт +
  Configurator»/пауза оставляли FC armed, поэтому «Сохранить» и «Сохранить и перезагрузить»
  не писали NVM (после перезапуска режимы/OSD откатывались к предыдущему снимку);
  (2) шрифт OSD хранится в NVM MAX7456, а виртуальный MAX7456 сбрасывался в встроенный
  шрифт на каждом boot/restart, и Configurator грузит глифы через `MSP_OSD_CHAR_WRITE` без
  `MSP_EEPROM_WRITE` — загрузка шрифта терялась; (3) `app_input_tick()` обновлял
  `sim.rc` в меню/паузе/неактивном окне, но `fc_set_rc`/RC-тракт BF не обновлялись без
  `fc_step`, поэтому `MSP_RC` (автодетект стика/режима Angle в Configurator) оставался
  замороженным до фокуса окна и «Продолжить».
- **Исправления:** патч 0037 (save/reboot при armed в SITL, `bf_host_rc_service`,
  `bf_host_osd_nvm_get/set`); `betaflight_osd_font.bin` рядом с exe (`MTFO` + len + crc,
  атомарная запись, `BF_OSD_FONT_LOAD/SAVED`); `app_service_rc()` (fc_set_rc +
  `fc_service_rc`) в меню/паузе/focus_lost/minimized; `fc_osd_font` синхронизируется с
  восстановленным шрифтом. NVM PG-снимок остаётся `betaflight_eeprom.bin` (`MTBF`, 2775 Б,
  путь — каталог `mt_app.exe`). Golden не менялись.
- **Проверки:** BF clang-cl 23.1.3 (VS2022 Pro): `mt_app_e2e` PASS (705), `mt_app_smoke`,
  `mt_app_smoke`/`mt_app_e2e`/`flight_log_e2e` PASS; `check_deps`/`check_flags` (141/32)/
  `check_symbols` (10/9 библиотек)/`check_mojibake`/`git diff --check` PASS.
  Протокольный e2e: `MSP_SET_MODE_RANGE`/`MSP_SET_OSD_CONFIG`/`MSP_OSD_CHAR_WRITE` ->
  `MSP_EEPROM_WRITE` -> `MSP_SET_REBOOT` -> перезапуск: режим/OSD/`MTFO`-шрифт загружаются;
  `rx-bridge`: `MSP_RC` меняется в меню, `focus_lost` и minimized (Evidence:
  `docs/handoff/evidence/T-164/mt_app-nvm-configurator-protocol.log`,
  `mt_app-rx-bridge-msp-rc.log`; команды сверены с Betaflight Configurator 10.9.0 `main.js`,
  endpoint TCP `127.0.0.1:<port>`). Новые e2e: `run_bf_configurator_persist_e2e`,
  `run_rx_bridge_e2e`, сценарий `rx-bridge`.
- **Границы:** ручной GUI-клик-прогон устанавливаемого Betaflight Configurator 10.9.0 в
  этой сессии не автоматизировался (вместо него — реальные TCP/MSP-сессии к `mt_app.exe` с
  точными командами Configurator 10.9.0 и реальными файлами NVM); физический USB-пульт не
  подключался (синтетический HID); окно SDL/GL не запускалось (headless-мосты).

### T-169 (2026-12-23): немедленное применение настроек графики (окно/разрешение и остальные)

- **Окно/разрешение на лету (`src/platform/mt_window_sdl.c/.h`, `src/app/mt_app.c`).**
  Добавлена `mt_app_window_apply(win, w, h, mode)` (SDL-ветка меняет размер/режим
  существующего окна без пересоздания окна/GL-контекста: window/borderless/fullscreen,
  центрирование, `win_ensure_pixel_size`, fallback fullscreen; stub-ветка возвращает
  `MT_ERR_CONFIG`). `app_apply_window_settings()` вызывается из `app_sync_gfx_from_ui()`
  при изменении `resolution_idx`/`window_mode`: применяет окно, читает drawable,
  обновляет `ctx->win_width/win_height/opt.width/height/opt.window_mode`, вызывает
  `rr_resize()` (render target/viewport), синхронизирует `width/height` кадра в
  `app_process_frame()` и главном цикле — UI/OSD/HUD/scale пересчитываются от нового
  drawable. В headless окно не создаётся: пишется `WINDOW_APPLY ... applied=0
  reason=headless`, размеры детерминированного кадра не меняются.
- **Остальные настройки сразу.** `app_sync_gfx_from_ui()` применяет без перезапуска:
  `internal_scale_pct`/`quality` (`rr__core_graphics_apply`), пост-проходы/эффекты
  (`rr__core_post_controls_set`), visibility (`rr__core_visibility_controls_set`),
  `vsync` (`mt_app_gl_set_vsync`), камеру/FOV/tilt (линза, `rig.tilt_deg`, UI),
  HUD/OSD/режим OSD/HUD-scale/OSD-alpha; добавлено применение `rr_osd_set_enabled()`
  при переключении OSD. В логе `GFX_APPLIED reason=ui` отражается каждый live-переход.
- **Порядок экрана «Графика/Видео» (T-172, `src/ui/ui_draw_screens2.c`,
  `src/ui/ui_calib.c`, `src/ui/ui_text.c`).** Строки 0/1 — «Режим окна» и «Разрешение»,
  затем пресет (row 2), сброс к пресету (row 3), масштаб (row 4) и остальные 24 строки;
  обновлены заголовки/значения/подсказки (`gfx.window_tip` — применяется сразу,
  добавлен `gfx.resolution_tip`), навигация и сценарии. Пресет/сброс/Custom не меняют
  resolution/window_mode; изменение resolution/window_mode не меняет пресет/Custom.
- **Тесты.** `test_app_graphics.c`: `test_t169_window_params_independent_of_presets`
  (маппинг `app_graphics_window_params`, отвязка окна/разрешения от всех 7 пресетов,
  Custom-логика). `test_ui_layer.c`: новые заголовки/строки 0-3, live-события 0x1100/
  0x1101/0x1102/0x1103, независимость окна/разрешения от пресетов и сброса. `test_mt_app.py`:
  `settings-gfx` проверяет `WINDOW_APPLY` (headless applied=0), немедленные `GFX_APPLIED
  reason=ui` для окна/разрешения/vsync/HUD/OSD до `SETTINGS_SAVED`; `gfx-presets` —
  отсутствие `WINDOW_APPLY` и сохранение `window_mode=window res=1280x720`. Сценарии
  `settings-gfx`/`gfx-presets`/T-166 обновлены под новые номера строк.
  `ui_layer_unit`, `mt_app_e2e`, полная сборка/тесты). `include/mt_api/*`, `research/`,
  `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не менялись; golden не затронуты.

## T-174: переносимые пути и динамические уровни

- `src/app/app_paths.c/.h` — единый каталог исполняемого файла (Windows
  `GetModuleFileNameA`, Linux `/proc/self/exe`, macOS `_NSGetExecutablePath`,
  Emscripten fallback `.`), `app_paths_resolve*`/`join`/`dirname`, `--data-dir`.
- `src/app/app_levels.c/.h` — сканирование `levels/` рядом с `mt_app`: метаданные из
  `level.json` (`meta`) с fallback на `level.yaml` (id/name/description/mode/
  difficulty/tags), выбор `<id>.mtlvl`/`<папка>.mtlvl`/первого `.mtlvl`, детерминированная
  сортировка по difficulty/id, пропуск битых папок без падения.
- `mt_app`: убраны абсолютные дефайны `MT_DEFAULT_LEVEL/MT_*_DIR`; default-пути
  (`settings_ui.json`, калибровка, HID-профиль/out, пресеты, `assets/ui`, `output/logs`,
  BF NVM/OSD font) разрешаются от каталога mt_app; `--level <id|file>` ищет id через
  метаданные; в логе `LEVELS dir=.. count=..` и `LEVEL_META ...` для диагностики.
- `ui_layer` (приватный `ui_ext.h`): `ui_levels_set/count/get/name`; экран LEVELS строит
  карточки и прокрутку по динамическому списку (без `levels.ring_*`/`levels.bando_*`);
  хардкод-ключи удалены из `ui_text.c`; `ui_levels_set` ограничивает UI_MAX_ROWS.
- `mt_sim`: `MT_PRESETS_DIR="presets"` (относительно), поиск пресетов относительно
  exe/данных с fallback на cwd.
- `CMakeLists.txt`: post-build staging `levels/`, `presets/`, `assets/ui/` рядом с
  `mt_app`; новые тесты `app_levels_unit` и `portable_dist_test`.
- Тесты обновлены под новые пути: `test_ui_layer.c` задаёт тестовую фикстуру уровней;
  `test_mt_app.py`/`test_flight_log_e2e.py` учитывают пути относительно exe/настроек.


## T-175/T-176 (2026-12-24): масштаб HUD в полёте и «HUD в полёте» на вкладке «Интерфейс»

- **Рендер и захват (`src/render/rr_core.c`).** UI/HUD и читаемый OSD рисуются в default
  framebuffer после present (`frame_present_no_post` для NO_POST; финальный post-проход для
  post/optics-off) в координатах `present_vp`, поэтому `internal_scale_pct` 25..200 больше не
  масштабирует HUD и текст остаётся читаемым. `rr_capture` читает presented rect default
  framebuffer (`g_capture_source_post=1`), включая UI/HUD/OSD; реалистичный OSD в NO_POST
  по-прежнему запекается в scene FBO.
- **Скрытый Win32-контекст (`src/platform/mt_platform.c`).** `mt_window_create` создаёт окно
  с клиентской областью запрошенного размера (`AdjustWindowRectEx`), а не внешним размером:
  иначе default framebuffer `mt_gl_smoke` был меньше (640×360 → 624×321) и present/capture
  терял края; golden/stress SSIM снова совпадают.
- **Приложение (`src/app/mt_app.c`).** Сценарий `hud-f3` (вход в полёт как stage4 + F3 на
  кадре 55) для проверки, что статистика остаётся при выключенном HUD; HID-инъекция для
  `hud-f3` использует тот же ветвь, что stage4 (детерминированное сравнение кадров). Сценарий
  `settings-gfx` переводит HUD на вкладке «Интерфейс» (строка 6) и проверяет live apply и
  сохранение `gfx_hud=0`; сценарии под новые номера строк обновлены.
  `render_stress_scene_test` по FPS 39.65 < 60 на GeForce 9600 GT в этой среде (SSIM 0.998937,
  outlier 0.000013; базовая сборка T-174 даёт 27.54 FPS — ограничение среды, не регрессия).
  Betaflight clang-cl 23.1.3: сборка 609/609, `ctest -LE slow -j4`: 85/86 PASS (тот же
  environment FPS FAIL, BF `mt_app_gl_smoke` и `mt_app_e2e` PASS). Гейты:
  `check_mojibake.py` OK (762 файла), `git diff --check` OK.
- **Границы.** `include/mt_api/*`, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
  не менялись; golden не менялись. В `mt_platform.c` на Windows исправлен только размер
  клиентской области скрытого окна.

## T-183 (2026-12-24): WebSocket для новой Betaflight App (app.betaflight.com)

- **Причина.** Новая Betaflight App (`app.betaflight.com`, с Betaflight 2025.12) — веб-конфигуратор:
  браузер не может открыть сырой TCP к SITL («tcp is not allowed») и подключается к SITL по
  WebSocket `ws://127.0.0.1:5761` (официальный SITL-док Betaflight предлагает для этого
  websockify-прокси, например 6761→5761). Наш мост на `127.0.0.1:5761` (и `--bf-bridge-port`)
  принимал только сырой TCP с MSP-кадрами.
- **Решение (`src/app/fc_bridge_transport.c`).** На том же порту 5761 (и `--bf-bridge-port`) первый
  клиент каждого TCP-соединения автоопределяется: начинается с `$` (MSP) — прежний сырой TCP без
  изменений (десктопный Betaflight Configurator 10.9.0, `tcp://127.0.0.1:5761`); начинается с
  `GET ` в HTTP/1.1 — HTTP Upgrade → `HTTP/1.1 101 Switching Protocols` (`Upgrade: websocket`,
  `Connection: Upgrade`, `Sec-WebSocket-Accept: base64(SHA1(key + 258EAFA5-...-C5AB0DC85B11))`;
  SHA-1/base64 встроены, новых зависимостей нет). Далее RFC6455:
  - клиент→сервер только masked-фреймы (немаркированный фрейм → close 1002), сервер→клиент без
    маски; payload len 7/16/64 бит; фрагментация FIN/continuation (включая ping между фрагментами);
    несколько фреймов в одном TCP-сегменте; частичные TCP-байты handshake и фреймов;
  - ping (0x9) → pong (0xA) с тем же payload; close (0x8) → эхо close с тем же payload и
    корректное закрытие; текст (0x1) валидируется и игнорируется, не ломая MSP-поток; неизвестный
    opcode, continuation без начала, фрагментированный control или control >125, RSV-биты → close
    1002 и закрытие;
  - внутри binary-фреймов — те же байты MSP/CLI, что и в сыром TCP (`fc_bridge_io`/`fc_msp_bridge`/
    живой `fc_ctx` не менялись);
  - handshake: GET, HTTP/1.1, путь, начинающийся с `/` (любой путь → 101), `Upgrade: websocket`,
    `Connection` с токеном `upgrade` (в т.ч. `keep-alive, Upgrade`), обязательный
    `Sec-WebSocket-Key`, `Sec-WebSocket-Version` при наличии только `13` (иначе 426 +
    `Sec-WebSocket-Version: 13`); без ключа/Upgrade/Connection, HTTP/1.0, путь без `/`, заголовок
    >4096 Б → `400 Bad Request`; перед серверным закрытием входящие байты вычитываются, чтобы
    Windows не отправил RST и не потерял HTTP-ответ;
  - backpressure: исходящая очередь `ws_out` 131072 Б (частичная запись, остаток досылается),
    входящий поток декодируется streaming (`ws_in` 16384 Б + `sock_rx` 4096 Б); один MSP-ответ
    может занимать один или несколько WS-фреймов без потери/дублирования байт.
- **Как подключаться (web-версия).** Запустить betaflight-сборку `mt_app`, включить «Betaflight
  Configurator» в «Дрон/VTX» (или сценарий `bf-bridge*`) — мост слушает `127.0.0.1:5761` (порт
  задаётся `--bf-bridge-port`). В `app.betaflight.com` подключиться к SITL по адресу
  `ws://127.0.0.1:5761`; внешний websockify-прокси (6761→5761) больше не нужен. Десктопный
  Configurator 10.9.0 продолжает подключаться по `tcp://127.0.0.1:5761` без изменений (тот же
- **Тесты.** `tests/unit/test_app_bf_bridge.c` — блок `test_betaflight_ws`: RFC-вектор accept
  (`dGhlIHNhbXBsZSBub25jZQ==` → `s3pPLMBiTxaQ9kYGzzhZRbK+xOo=`), частичный handshake, MSP
  API/VARIANT/VERSION через WS, частичные фреймы, склейка фреймов, 2 MSP в одном фрейме,
  фрагментация с ping, pong, текст, длины 7/16/64 (фрейм 65536 с нулями перед запросом), close-эхо
  и закрытие, сырой TCP после WS, другой путь/неверные handshake (400/426/переполнение заголовка),
  нарушения RFC6455 (unmasked, opcode 0x3, continuation без начала, фрагментированный/126 control,
  `tests/unit/test_fc_bridge_transport.c` — прямой тест транспорта (raw TCP, handshake, входящий
  16-бит masked, исходящие 16/64-битные фреймы без маски, backpressure-поток без потерь/дублей) —
  30 PASS. `tests/tooling/test_mt_app.py` — `run_bf_bridge_ws_e2e`: реальный stdlib
  WebSocket-клиент к запущенному `mt_app.exe` (сценарий `bf-bridge-bg`), 26 проверок PASS.
- **Проверки (Windows x64, clang-cl 23.1.3, VS2022 Professional, `CXX=clang-cl`).** Сборки
  `ctest -LE slow -j4`: 76/77 PASS; единственное падение в обеих сборках — известный env-флейк
  `render_stress_scene_test` (FPS 51.10/51.30 < 60 на GeForce 9600 GT, SSIM 0.998937);
  `flight_control_parity_compare_fast` Skipped (нет peer). `app_bf_bridge_test` 143 (BF) / 15 (CR),
  `fc_bridge_transport_test` 30, `det_*` golden PASS. `check_deps` FAILED (1) — предсуществующее
  нарушение в `src/fc_sitl/bf_host/bf_x86_ceil_compat.h:12` (`math.h`, T-178), не наши файлы;
  OK (766 файлов); `git diff --check` чисто. Новый `test_fc_bridge_transport.c` отформатирован
  clang-format; изменённые исторические файлы сохраняют исходный стиль (как в T-102;
  clang-format-гейта в CI нет).
- **Границы.** Реальная сессия `app.betaflight.com` в браузере на этой машине не выполнялась
  (протокол проверен реальным loopback WebSocket-клиентом на Python stdlib против запущенного
  `mt_app.exe` с точными MSP-командами); ручной прогон десктопного Configurator 10.9.0 не
  повторялся — регрессия подтверждена тестами raw TCP и протокольными e2e. `include/mt_api/*`,
  `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, `.github/workflows/*` не менялись.

## T-186 (2026-12-25): настройка «VTX SNR (дБ)» в «Дрон/VTX»

- **UI/хранение.** Вкладка «Дрон/VTX» (tab 3) — 12 строк: строка 11 «VTX SNR (дБ)» / «VTX SNR (dB)»
  (`set.vtx_snr`), значение `<N> дБ` / `<N> dB` (`set.unit_db`), подсказка `set.vtx_snr_tip`,
  шаг ±1 дБ, клампы `UI_VTX_SNR_MIN/MAX = -10..60`, дефолт `40`
  (`UI_VTX_SNR_DEFAULT`, совпадает с `MT_VL_SNR_FIXED_*`; проверено `_Static_assert` в `mt_app.c`).
  Поле `int8_t vtx_snr_db` добавлено в `ui_vtx_settings` (`ui_gfx.h/.c`: `ui_vtx_defaults/get/set`,
  нормализация клампом) и в `ui_ctx`; событие `UI_EVT_VALUE_CHANGED` id `0x130B`. Хранение —
  `settings_ui.json`, объект `drone`, аддитивное поле `"vtx_snr_db": <int>` (`app_settings.c`);
  отсутствие поля = 40, значения вне диапазона нормализуются клампом. Сброс SYS (tab 5 row 5)
  возвращает 40 и применяет его. `ui_settings_row_count(3)`/`focus_count` обновлены до 12.
- **Применение (live).** `app_apply_vtx_power()` дополнительно вызывает
  `mt_vl_set_fixed_snr(&scene.vl_cfg, vx.vtx_snr_db)` (`snr_fixed=1`, `snr_fixed_db`), обновляет
  `last_snr_db`; `app_sync_gfx_from_ui()` по изменению `ui_vtx_settings` применяет настройку и
  логирует `mt_app: VTX_SNR snr_db=<N> fixed=1` — сразу в меню, полёте и на паузе, без перезапуска.
  Сводка дополнена `vtx_snr_db=<int>`.
- **Приоритет `--snr` CLI / UI / T-096.** `--snr <dB>` остаётся стартовым override: в `setup_ui()`
  значение CLI копируется в UI-настройку (строка показывает фактический SNR), после чего любое
  изменение в UI применяется поверх и сохраняется; при последующих пересборах сцены действует
  UI-настройка. Ручные ключи T-096 (`MT_APP_KEY_SNR_UP/DOWN`, `SNR_MANUAL`, `snr_manual_changes`)
  не изменены и работают с тем же `scene.vl_cfg`. Дефолт без опций — 40 дБ (`snr_fixed=1`).
- **Сценарии/тесты.** Новые headless-сценарии `vtx-snr` (230 кадров: 40→41→42→41→42, выход,
  полёт, пауза → настройки → 41, возврат в полёт) и `vtx-snr-reset` (40→41, сброс SYS → 40).
  В сценарии `camera` добавлен второй BACK (первый закрывает подсказку сфокусированной строки 10,
  т.к. строки DRONE теперь рисуются полностью; таймлайн полёта не сдвинут).
  `tests/tooling/test_mt_app.py`: сценарии `vtx-snr`/`vtx-snr-reset`, save/load
  `drone.vtx_snr_db`, отсутствие поля → 40, клампы 999/-999 → 60/-10, сброс SYS → 40,
  совместимость `--snr 25` (и UI-изменение поверх CLI → 26), существующие `snr`/`stage4`/`camera`
  проверки. `ui_layer_unit` (новый `test_t186_vtx_snr_setting`: дефолт/клампы/строка 11 RU/EN,
  шаг ±1, событие 0x130B, dirty, сброс SYS) PASS.
  `ctest -LE slow -j4`: 73/77 PASS при параллельном прогоне; последовательно перепроверены
  `render_golden_test`, `mt_test_frames_test`, `mt_app_gl_smoke` — PASS;
  `render_stress_scene_test` — известный env-флейк FPS 57.75 < 60 (SSIM 0.998937). Betaflight
  `ctest -LE slow -j4`: 85/87 PASS; `mt_app_gl_smoke` последовательно PASS;
  `render_stress_scene_test` — тот же FPS-флейк (39.22). `mt_app_e2e` PASS в обеих сборках;
  `check_deps` OK (14), `check_flags` OK (CR 32 / BF 141 clang-cl), `check_symbols` OK
  (CR 9/77728, BF 10/147080), `check_mojibake` OK (767 файлов), `git diff --check` чисто.
- **Границы.** `include/mt_api/*`, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`,
  `.github/workflows/*`, `third_party/*` не менялись; golden/детерминизм симуляции не затронуты
  (изменения — только UI-настройка и прикладной `vl_cfg`, без влияния на физику/FC).


## T-243 (2026-12-30)

- Visibility prep теперь работает до постобработки и независимо от `post_optics`: `mt_app` передаёт управление через `rr__core_visibility_controls_set`, pre-pass `pre_visibility` выполняется на internal RT при 25–99 % и включённом мастере; при 100 %/SSAA — no-op.
- В настройках графики добавлено `fx_profile_distortion` (профиль камеры/дисторсия), по умолчанию ВКЛ во всех пресетах; счётчик поста `[x/18]`.

## T-229 (2026-12-30): браузерный WASM-бандл и fetch-загрузка .mtlvl

- **Точка входа.** `src/app/mt_web.c/.h` — приватный C ABI (не `include/mt_api`):
  `mt_web_level_submit(ptr, size)` принимает байты `.mtlvl` из HEAPU8, проверяет лимит
  64 МиБ, вызывает существующий `rr_level_load()` и отдаёт `mt_web_info`
  (tri/vertex/image_bytes/content_hash/name). Ошибки: `MT_WEB_ERR_INVALID/TOO_LARGE/
  FORMAT/NOMEM/BUDGET`; `mt_web_fc_abi()` подтверждает связку Betaflight 4.5.1.
- **JS-мост и HTML.** `web/mt_web_bridge.js` (без npm): `fetch(url)` → проверка HTTP
  404/другой ошибки/сети/Content-Length → `arrayBuffer()` → `malloc`/`HEAPU8.set`/
  `_mt_web_level_submit`/`free`; ошибки `not-found/http-error/network/read-error/
  too-large/empty/corrupt/budget/oom/no-module/no-fetch`. `web/mt_web_shell.html` —
  HTML-оболочка с canvas и авто-загрузкой `levels/race_ring/race_ring.mtlvl`
  (`?level=` для выбора).
- **Сборка/упаковка.** CMake-цель `mt_web` (Emscripten, `build/<preset>/web/mt_web.html|
  .js|.wasm`): `ENVIRONMENT=web`, `FILESYSTEM=0`, без NODERAWFS/NODERAWSOCKETS/
  ASYNCIFY/pthread/LTO; `INITIAL_MEMORY=64 МиБ`, `MAXIMUM_MEMORY=256 МиБ`,
  `STACK_SIZE=1 МиБ`, `ALLOW_MEMORY_GROWTH=1`, `MALLOC=emmalloc`,
  `MIN_WEBGL_VERSION=1/MAX_WEBGL_VERSION=2`, `FULL_ES2=1`,
  `GL_ENABLE_GET_PROC_ADDRESS=1`. Кастомная цель `mt_web_bundle` (ALL) вызывает
  `scripts/package_web_bundle.py` → `build/<preset>/web-bundle/` (`index.html`,
  `mt_web.js`, `mt_web.wasm`, `mt_web_bridge.js`, `levels/*/*.mtlvl`,
  `presets/*.json`, `assets/ui/*`, `manifest.json` с SHA-256/размерами/контрактом
  памяти; без абсолютных путей и временных меток; порядок = сортировка путей).
- **Проверка/бюджеты.** `scripts/check_web_bundle.py`: манифест/файлы/пути/SHA-256,
  парсинг wasm Memory/Export (64/256 МиБ, не shared, экспорты `mt_web_*`/malloc/free),
  контракт загрузки HTML/JS, `scripts/size_report.py` (C6 < 100 МиБ; wasm ≤ 12 МиБ).
  Тесты: `web_level_unit` (C, реальные `race_ring`/`bando` + ошибки),
  `web_bridge_js_test` (Node, mock fetch/Module), `web_bundle_unit_test` (детерминизм,
  подмена/лишние файлы, бюджеты, неверные memory/экспорты), `web_bundle_check_test`
  (реальный бандл в WASM-сборке). CI: шаг `wasm-node` + артефакт
  `web-bundle-manifest`.
- **Границы.** WebGL1-рендерер/WebHID/Gamepad/полный web-рантайм — T-231; интерфейс
  `mt_web_*` и раскладка бандла сохранены для T-230/T-231. Desktop-загрузка и
  Node WASM не менялись; `include/mt_api/*`, `research/` не затронуты.

---
## T-231 (2026-12-30): браузерный рантайм и storage-адаптер
- mt_web_runtime.c переиспользует сцену/камеру/видео/OSD/UI и Betaflight SITL FC для WebGL1 (диалект ES100), без звука и ФС; точка входа расширена C ABI v2 (mt_web.h).
- pp_web_storage.c — изолированный адаптер JSON-настроек (UI/graphics/input_profile v1) с ключами uckpv.*.v1 в localStorage; desktop-форматы не менялись.
- Ограничение: T-218/T-217 не завершены — хранится один активный HID-профиль, мульти-устройственная калибровка v2 не переносилась. Подробно — docs/handoff/web_runtime.md.

---

## T-218 (2026-12-31): per-drone профиль управления и хранение (ADR-047)

- **Модуль:** `src/app/app_drone_control.h/.c` — схема/валидатор `drone_control` v1 (`$schema urn:fuckpv:schema:drone_control:v1`, `format_version: 1`), allowlist PID/PID advanced/рейты/фильтры/моторные концы, JSON Schema `docs/schemas/drone_control.v1.schema.json`, описание `docs/DRONE_CONTROL_PROFILE.md`. Неизвестные ключи — предупреждение; битый JSON/неизвестная мажорная версия/диапазоны/`d_min>D` — отказ без изменения BF.
- **Поставляемые профили:** `presets/control/drone_{3_cinewhoop,5_freestyle,5_racing,7_longrange,7_racing}.json`, синхронизированы с `fc_parity.c`/`fc_parity_bf_defaults.h` (unit-тест `app_drone_control_unit`). Пользовательские/снимки — `<каталог данных>/control/<id>.json`; атомарная запись `.tmp`→rename, бэкап `<path>.bak`, `--no-save`/headless без settings не пишут.
- **Хранение/миграция:** `active_drone_id` аддитивно в `settings_ui.json` (format_version 1); при старте (не disabled) — бэкап `betaflight_eeprom.bin` → `.bak`, снимок текущих PG активного дрона в пользовательский профиль (если файла нет), маркер `<data>/control/.migrated_v1`; повторный запуск идемпотентен. Логи `DRONE_CONTROL_MIGRATE/APPLY/WARN`.
- **Применение (desktop):** `app_drone_control_apply_to_fc()` — валидация, запрет в ARM/полёте (`-2`), запись allowlist в PG через `bf_host_control_apply` (патч `0044-host-hal-control-live-apply.patch`: переинициализация фильтров/PID/RC/mixer/esc без reboot), readback-проверка, откат при расхождении/ошибке NVM, сохранение в общий EEPROM `bf_host_nvm_save_now`; общие PG (привязки/AUX/RC-маппинг/rc_smoothing/mincheck/midrc/deadband/trim/OSD/serial/features) не меняются. Вызов в `app_scene_commit` (переключение дрона/сцена). Сервис dirty/commit (`app_drone_control_state`: `mark_dirty/discard_dirty/commit_fc`) заложен для T-219; UI-диалоги подтверждения — T-219.
- **Тесты:** `app_drone_control_unit` (дефолтные профили vs `fc_parity`, валид/битый/неизвестная версия/границы, round-trip всех allowlist-полей, атомарность/бэкап/повреждение файлов, миграция/idempotency, web-карта, live-apply/readback/откат/ARM-блокировка/неизменность общих PG/dirty-commit). `web_runtime_unit` — ключ `fuckpv.drone_control.v1` (save/load/corrupt/quota, существующие ключи не затронуты). Проверено локально (Windows headless clang-cl): сборка `mt_app`, `test_app_drone_control`, `test_web_runtime`; ctest 10/10 по смежным тестам PASS; `check_mojibake` OK; `git diff --check` чисто. FAQ: см. `docs/DRONE_CONTROL_PROFILE.md`.
- **Границы:** `include/mt_api/*`, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не менялись; UI-редактор/диалоги — T-219; экспорт/импорт JSON — через `app_drone_control_load_file/save_file` (CLI/UI — T-219).

## T-219 (2026-12-31): интеграция профиля управления с UI/Configurator/сменой дрона (ADR-047)

- **UI-поток (desktop):** вкладка «Дрон/VTX» строка 6 «PID и рейты» (краткий факт. состав PID/рейт из BF, `*` при dirty) открывает приватный подэкран SETTINGS «Профиль управления» (`src/ui/ui_control.c`, `ui_gfx.h`; `UI_CTRL_ROW_COUNT = 22` ≤ `UI_MAX_ROWS`: 4 действия — Применить / Отменить правки / Сбросить к дефолту класса / Обновить из BF — и 18 редактируемых allowlist-полей: PID P/I/D/F R/P/Y, rc_rate/rate R/P/Y). Остальные allowlist-поля (d_min, TPA, AG, FF, фильтры, моторные концы) применяются/читаются сервисом T-218; общие/скрытые параметры ADR-046 §5 не редактируются. Приватный канал `ui_control_info_set` (значения, dirty, armed, external, warning/error); события `UI_EVT_VALUE_CHANGED` 0x1400+field (шаг), 0x1430 apply, 0x1431 discard, 0x1432 reset draft, 0x1433/0x1435 refresh/open, 0x1434 discard confirmed, 0x1437/0x1439 подтверждение открыто/отменено.
- **Гибридное сохранение (PO):** UI/графика автосохраняются; параметры контура пишутся в BF только по «Применить» (`app_drone_control_commit_fc` → live-apply/readback/rollback без reboot в disarm + EEPROM `bf_host_nvm_save_now` при включённом NVM + JSON-снимок `<data>/control/<id>.json` с `.bak`). В ARM/полёте apply возвращает `-2`, откат и сообщение в UI; dirty сохраняется. При смене дрона (tab 3 row 0) и выходе из настроек/приложении с dirty — подтверждение (`ui_control_confirm_*`): Отмена / подтвердить (discard + действие). Закрытие подэкрана не сбрасывает dirty.
- **BF wins / внешние правки Configurator/CLI:** `app_drone_control_reconcile_fc()` читает фактические PG BF и сверяет с JSON-снимком; при отличии снимок активного дрона автоматически обновляется из BF (`DRONE_CONTROL_SNAPSHOT tag=external`), UI показывает предупреждение (`external_change`), устаревший JSON не перетирает BF. Чтение BF выполняется при открытии настроек (`screen_open`), открытии подэкрана (`open`), явном «Обновить из BF», после смены моста Configurator и на старте (`startup`); после apply/commit readback BF обновляет отображаемые PID/рейты (`DRONE_CONTROL_READ/EDIT/COMMIT/DISCARD/RESET_DRAFT/CONFIRM_*/ADOPT_BF`). При старте с валидным NVM (`MTBF` рядом с exe) BF имеет приоритет: профиль читается из BF (`ADOPT_BF`), JSON не перетирает PG; без NVM/`--no-save` применяется JSON (поставка/пользовательский/дефолт класса).
- **Смена дрона и активный дрон:** смена пресета применяет allowlist-профиль целевого дрона на лету без reboot, сохраняет общий EEPROM и `active_drone_id` в `settings_ui.json`; общие PG не меняются. При старте без явного `--preset` активный дрон восстанавливается по `active_drone_id` (`DRONE_CONTROL_RESTORE`), затем выполняется reconcile BF→JSON. `active_drone_id` сохраняется аддитивно (format_version 1).
- **Тесты/проверки:** unit `test_app_drone_control` (109 checks), `test_web_runtime` (49), `test_ui_layer` (2798) — PASS; headless-сценарий `--scenario drone-control` проверяет read/open/EDIT/COMMIT(снимок)/RESET_DRAFT/dirty-confirm при смене дрона/APPLY drone_3_cinewhoop/record NVM 2775 Б/`active_drone_id=drone_3_cinewhoop`. Сборка Windows headless clang-cl: `mt_app`, тесты собраны. Полный e2e/CI и финальные сборки — оркестратор. Ограничения: редактируется подмножество allowlist через UI (остальное — сервис/JSON); web-редактор использует тот же подэкран и хранит карту профилей/active id в `fuckpv.drone_control.v1`.

## T-250 (2026-12-31): паритет WASM/desktop (исправления приёмки PO)

- **Клавиатурная калибровка:** в `app_input_tick` на экранах CALIBRATION/BINDINGS вызывается `hid__keyboard_poll_raw` (см. `platform_hid.c`), поэтому клавиатурный fallback, как и WebHID/Gamepad, даёт сырые сэмплы мастеру; `hid_tick_begin` на этих экранах по-прежнему не потребляет очередь.
- **Сборка:** генерация `drone_control_shipped_data.h` (T-219) перенесена на общий уровень CMake и добавлена в зависимости `mt_app`/`mt_web_core`/`test_app_drone_control`, чтобы WASM- и desktop-сборки не зависели от порядка генерации.
- **Проверки:** desktop `platform_hid_unit`, `web_runtime_unit`, `ui_layer_unit`, `app_drone_control_unit`, `mt_app_smoke`, `mt_app_e2e` — PASS; WASM ctest 80/80.
- **PID-экран до старта полёта:** `app_drone_control_refresh` и `UI_CTRL_EVT_APPLY` работают без `sim.fc` (сохранённый/дефолтный профиль класса), поэтому экран PID/рейтов доступен и редактируется из меню Windows и web до загрузки уровня.
- **Строка PID/рейты и имена:** в «ДРОН/VTX» строка PID/рейты всегда показывает кнопку `ОТКРЫТЬ`/`OPEN` и открывает PID-экран; строки PID названы по осям (`ROLL P/I/D/F`, `PITCH …`, `YAW …`, RU `КРЕН/ТАНГАЖ/РЫСКАНЬЕ`), порядок строк сохранён от T-219 (P roll/pitch/yaw, I …, D …, F …, рейты), чтобы `drone-control` и привычная навигация не менялись; стиль экрана приведён к общим меню (ADR-040 golden обновлён в `test_t250_pid_screen_and_menu_hits`).
- **Dirty/BACK (T-219):** BACK в PID-подэкране возвращает на «Дрон/VTX», сохраняя dirty; подтверждение выхода kind=2 открывается при BACK из настроек, смена дрона — kind=1; после смены/выхода dirty-подтверждение сбрасывает правки. Сценарий `mt_app_e2e` (включая T-219) и web-e2e обновлены под это поведение без ослабления проверок.
- **Меню/мышь:** клик по верхней вкладке SETTINGS меняет только вкладку и не меняет значения/не открывает строки; hit-testing и колесо выровнены desktop/web.
- **Полёт и ARM (T-250, `fix/T-250-flight-calib-parity`):** `rc_frame_to_fc` и `app_apply_stick_mode` вынесены в общий `src/app/app_rc_map.h` (его же использует web runtime: Mode 1..4 и AETR/16 каналов паритетны). `app_scene_commit` после `fc_reset` больше не вызывает `fc_force_disarm` для свежего старта — ARM по AUX1 high на старте работает как в web; `arm_lock` сохранён для crash/respawn и quick restart (`app_reset_flight`). Скриншоты desktop сверены с WASM для одинаковых состояний (меню/настройки/калибровка/привязки/полёт/пауза).

## T-255 (2027-01-01): хранение и UI-настройки звука (ADR-048 §5)

- Новый приватный слой `src/app/app_audio.c/.h`: дефолты/клампы/валидация (BOOL, проценты
  0..100 с округлением к шагу 5, enum Bluejay/BLHeli_S/Off и Auto/Low/Medium/High), JSON
  `settings_audio.json` (`format_version: 1`, `$schema: urn:fuckpv:schema:settings_audio:v1`,
  объект `audio`), атомарная запись `.tmp`, загрузка с дефолтами при отсутствии и сохранением
  битого файла (дефолты в памяти, `corrupt=1`, без перезаписи до явного изменения),
  `--no-save`/disabled не читает/не пишет. Зеркало `app_audio_state` с геттером
  `app_audio_get()` (точка входа для T-254/T-258/T-259), `app_audio_set()`,
  `app_audio_step_field()` и колбэком изменения.
- `app_settings.c/.h`: путь `settings_audio.json` рядом с `settings_ui.json` (из каталога
  `--settings`), независим от `settings_graphics.json`/`settings_ui.json`/
  `settings_calibration.json`; `app_settings_save()` сохраняет и звук (кроме corrupt без dirty и
  disabled). В `mt_app.c`: загрузка до старта UI (`AUDIO_LOAD`/`AUDIO_WARN_LOAD`), обработка
  событий подэкрана (`AUDIO_EDIT`/`AUDIO_OPEN`/`AUDIO_CLOSE`, автосохранение при изменении/
  закрытии/остановке при dirty), `app_audio_ui_sync`, поля `audio_*` в итоговом summary,
  сценарий `audio-settings` (`g_keys_audio_settings`, 135 кадров).
- Пресеты графики не сбрасывают звук (отдельный файл/состояние); SYS-сброс по-прежнему
  сбрасывает только `settings_ui.json`/графику/VTX (звук как калибровка — отдельно; при
  необходимости решение PO).
- Проверки: `app_audio_unit` (`test_app_audio`: OK, 53 checks), `ui_layer_unit` (2966 checks),
  `web_runtime_unit` (185 checks), `app_calibration_unit` (95), `app_graphics_unit` (352),
  `mt_app_smoke`, `mt_app_e2e` (включая `run_t255_audio_e2e`: сценарий `audio-settings` →
  `settings_audio.json`, игнор disabled-правки, перезапуск/чтение, независимость от
  `gfx-presets`, битый файл, `--no-save`) — PASS. `check_deps` OK (13 модулей),
  `check_flags` OK (144 файла, clang-cl), `check_mojibake` OK (969 файлов, 175 бинарных),
  `git diff --check` чисто. WASM-сборка — см. отчёт оркестратору/`web_runtime.md`.

## T-009-frames-fix (2027-01-02): тайминги flight-log crash-сценариев под 5F после T-005

- После калибровки пресета 5" freestyle (T-005-frames-fix: T/W 6.53→8.74, AUW 0.628 кг,
  2306.5 1750KV, 51466 C_T 0.169/C_P 0.093) импульс полного газа 150 мс в сценариях
  `flight-log-early-crash`/`flight-log-cycle-crash` поднимает дрон выше: падение после
  импульса длится ~1.7 с вместо ~1.0 с. В `src/app/mt_app.c` сдвинуто начало импульса
  (`pulse`): early 8000→5200 тиков (1.0→0.65 с) — crash 2493–2511 мс, respawn
  2843–2861 мс (<3 с, до материализации сессии); cycle 22000→16000 тиков (2.75→2.0 с) —
  crash 3786–3802 мс (после материализации), respawn 4137–4152 мс, re-arm 4449–4460 мс,
  disarm на 5.0 с; `hold`/`gap` не менялись.
- Проверки `tests/tooling/test_flight_log_e2e.py` не ослаблялись (строгие `==1`,
  `<3000.0`, 2 сессии/2 disarm-полёта): `flight_log_e2e` PASS на свежей сборке
  `windows-headless-nosdl` со staged-пресетами (`PRESET_META index=1 ... auw=628`).

## T-007-frames-fix (2027-01-02): пресет tinywhoop 75 мм ФГДР + класс `FC_DRONE_CLASS_TINYWHOOP`

- Новый пресет `presets/drone_tinywhoop_75.json` (id `drone_tinywhoop_75`, class
  `tinywhoop_75_1s_lihv`): рама 75 мм (диагональ 74.9 мм, arm_len 0.03745, arm_pos 0.02648),
  сухая 0.025 кг + АКБ 1S 550 LiHV 0.014 кг = AUW 0.039 кг (≤50 г ФГДР); 4× 0802 25000KV
  (9N12P, pole_pairs=6, R_phase 0.12), проп 40 мм 3 лопасти (1614-3, C_T 0.10/C_P 0.065),
  ESC/AIO 12 А (лимит 12 А, max_erpm 700k), дукты через `duct_*` (gain 0.10, ref 18 м/с,
  drag [0.0014,0.0016,0.0018], momentum 0.5) по ADR-051; `video_link` 14 dBm
  (25 мВт), остальные поля как у 3". Метрики харнесса: статика 2 с T/W 4.19 (eff 4.70),
  hover 35.9 %, вперёд 37.1 км/ч, подъём 49.7 км/ч (max_speed 13.8 м/с), ресурс ховера >10 мин
  (смешанный ~4–7 мин); подробности — `notes` пресета.
- Класс контроля: `FC_DRONE_CLASS_TINYWHOOP = 10`, craft_name `FuckPV 75mm`, диаметр
  пропа <0.06 м → tinywhoop (3" порог 0.10 сохранён); ветка профиля в `fc_parity.c` и
  `fc_parity_bf_defaults.h` (синхронно), поставляемый профиль
  `presets/control/drone_tinywhoop_75.json` (rates 65/65/67, P 42/44/66, I 58/62/12,
  D 54/60/52, D_MIN 44/48/0, FF 88/92/108, TPA 28 %, AG 32/32, dterm 75/125/140).
  Дефолтный класс 5F, golden и реплеи не менялись.
- Интеграция: `app_presets` (сортировка: tinywhoop 6-й, индексы 0..4 сохранены),
  `app_drone_control` (класс/имя/дефолт), `mt_sim_fc` (класс по диаметру 0.040 → whoop),
  `mt_app` (`--preset 75`, T/W в инфо), `mt_sim` (`--preset-name 75`), web-runtime
  fallback-каталог (+tinywhoop, 14 dBm), UI `preset_tw_str/time_str`, CMake preset_loader
  (4-й путь). Тесты: `test_presets` (6 пресетов, ФГДР 75 мм, VTX/лимиты, hover/full throttle),
  `test_app_presets` (5 temp-пресетов, метаданные 39 г/14 dBm), `test_app_drone_control`
  (6 профилей/переключений), `test_fc_parity` (класс 10 + sync 6 классов),
  `test_fc_sitl_bf_smoke` (PG round-trip и фасад `FuckPV 75mm`), `test_web_runtime`
  (встроенный профиль tinywhoop), `test_mt_app.py` (count=6, PRESET_META index=5, AUW 39).

## T-003-esc_simulation_bluejay (2027-01-02): DShot telemetry / RPM в Configurator

- `mt_app.c` (`app_config_load`) и `mt_web_runtime.c`: `enable_dshot_telemetry=1`,
  `enable_rpm_filter=1` для игрового app/web (после `mt_sim_fc_default_config`; golden
  `hover_bf` не затронут). В сводке `mt_app: OK` — поля `fc_dshot_telemetry=`, `fc_rpm_filter=`,
  `fc_pole_pairs=` (диагностика; сценарии/UI не добавлялись).
- `test_mt_app.py`: headless basic проверяет `fc_dshot_telemetry=1 fc_rpm_filter=1
  fc_pole_pairs=7`; bf-bridge-tabs проверяет `MSP_MOTOR_CONFIG` (131) `use_dshot_telemetry=1`,
  `MSP_MOTOR_TELEMETRY` (139) count=4/len 53 (в меню до полётных тиков invalidPct=10000,
  после — 0; полная цепочка в `test_fc_sitl_bf_bridge`), `MSP_ESC_SENSOR_DATA` (134) count=4;
  mt_app_e2e — 1148 проверок (e2e) PASS после правки.

## T-001-esc_simulation_bluejay (2027-01-02): settings_esc.json / fuckpv.esc.v1

- `app_settings`: `settings_esc.json` рядом с `settings_ui.json`/`settings_audio.json`
  (аддитивно, формат `settings_ui.json` не менялся), явный путь `--esc-settings <file>`;
  `app_settings_load` подхватывает файл, `app_settings_save` сохраняет (первое сохранение создаёт
  файл с дефолтами/значениями).
- `mt_app`: при старте — `mt_app: ESC_SETTINGS loaded=... corrupt=... disabled=... active=...
  saves=... by_drone=... by_motor=... source=... path=... warn=...`; применение к 4 ESC мира в
  `app_world_prepare` (создание/смена пресета/загрузка), `app_reset_flight` и после
  `CP_STATE_FLAG_RESPAWNED` (вне `cp_step`) с логом `mt_app: ESC_SETTINGS_APPLY target=world
  drone=... ok=1 esc0_pwm=... esc0_startup_min=... esc0_startup_max=... esc0_direction=...
  esc0_rpm_slope=... esc0_melody_len=... source=...`. При отсутствии файла/`--no-save`/corrupt
  (`active=0`) поведение по умолчанию (пресет/T-002) не меняется; golden/детерминизм не
  затронуты. В сводке `mt_app: OK` добавлены поля `esc_settings_loaded=`,
  `esc_settings_corrupt=`, `esc_settings_active=`, `esc_settings_saves=`,
  `esc_settings_applies=`; старые поля без изменений. `--no-save` отключает чтение/запись;
  shutdown сохраняет dirty-настройки ESC. `CMD_SAVE_SETTINGS` — обработчик
  `app_esc_settings_handle_save_event/on_event` (аудио-канал T-006 не реализован).
- `mt_web_runtime.c` / `app_web_storage.*`: ключ `fuckpv.esc.v1` (тот же JSON v1), применение к
  миру в `rt_build_scene`/`rt_reset_flight_state`/на respawn при наличии валидного ключа;
  отсутствие/ошибка — дефолты в памяти (поведение по умолчанию). `web/mt_web_storage.js` —
  универсальный адаптер (список ключей не ведётся); `web/mt_web_shell.html` дополнен описанием
  ключа.
- Тесты: `test_app_esc_settings` (ctest `app_esc_settings_test`), обновлён `test_web_runtime`
  (5 ключей, `fuckpv.esc.v1`), новый `run_t001_esc_settings_e2e` в `tests/tooling/test_mt_app.py`,
  JS-тест round-trip `fuckpv.esc.v1` в `tests/tooling/web_runtime_test.js`. Подробно —
  `docs/handoff/esc_settings.md`.

### T-005 (2027-01-02): UI настроек ESC Bluejay и интеграция моста 4-way в приложение

- **Новые исходники:** `src/app/app_esc_bridge.c` добавлен в `mt_app` (источники и `ws2_32` уже
  были настроены для T-102); `src/ui/ui_esc.c` добавлен в `ui_layer` (`CMakeLists.txt`).
  Публичный `include/mt_api/ui_layer.h` не менялся.
- **`app_ctx` / опции:** `esc_4way_engine esc_engine` (+`esc_engine_ready`),
  `app_esc_bridge *esc_bridge`, `uint16_t esc_bridge_port`, опция `--esc-bridge-port <0..65535>`
  (по умолчанию `APP_ESC_BRIDGE_DEFAULT_PORT = 5762`, 0 — эфемерный для тестов).
  Движок инициализируется 4 дефолтами Bluejay v0.21 после `setup_ui` (когда загружен
  `settings_esc.json`), затем `app_esc_sync_engine()` применяет эффективные настройки активного
  дрона (`app_esc_settings_apply_to_engine`). `app_esc_apply_world()` теперь также синхронизирует
  движок (до проверки `active`), поэтому смена пресета/ресет/респавн держат EEPROM 4-way
  согласованным с JSON.
- **Сервис моста:** `app_esc_bridge_poll()` вызывается каждый кадр вне 8-кГц тика
  (`app_process_frame` после тиков, а также в ветках свёрнутого/неактивного окна и в
  headless-цикле `sim_minimized`). Логи: `ESC_BRIDGE_START host=127.0.0.1 port=<N>`,
  `ESC_BRIDGE_CLIENT connected=1 port=<N>` / `connected=0` (+`reason=stop` при остановке с
  клиентом), `ESC_BRIDGE_STOP port=<N>`, `ESC_BRIDGE_ERROR reason=<name> detail=<...>`.
  При `available=0` (WASM) `ESC_BRIDGE_ERROR reason=unavailable`. Трафик/состояние моста не
  входят в `ui_state_hash`/`fc_state_hash`/`cp_state_hash`; в headless-сценарии с активным
  мостом кадры идут в реальном темпе 60 Гц (как для BF-моста), чтобы клиент успел подключиться.
  В `print_summary` добавлены поля `esc_bridge=<state> esc_bridge_port=<N> esc_bridge_starts=`
  `esc_bridge_stops= esc_bridge_errors= esc_bridge_clients= esc_bridge_passthroughs=`
  `esc_bridge_frames4way=` (существующие поля сохранены).
- **UI-события редактора ESC (приватные, `ui_ext.h`):** строка 9 вкладки «Дрон/VTX» при
  CONFIRM испускает `UI_EVT_VALUE_CHANGED` `0x1309` и открывает подэкран через
  `ui_esc_editor_open` (`UI_ESC_EVT_OPEN=0x1320`); закрытие — `0x1321`; выбор ESC — `0x1322`
  (b=0 «Все» / 1..4); сохранение — `0x1323`; сброс (2 подтверждения) — `0x1324`; мелодия —
  `0x1325` (b=1/0); переключатель моста — `0x1326` (b=текущее running); поля — `0x1340 + field`
  (b = новое значение, `field` в порядке `app_esc_field`). `mt_app` обрабатывает их в
  `app_poll_ui_events`: `ESC_EDITOR_ROW9/OPEN/CLOSE dirty=`, `ESC_MOTOR motor=`,
  `ESC_EDIT field=<n> value=<v> changed=<0/1>` (для мелодии `field=melody value=<on> len=<n>`),
  `ESC_SETTINGS_SAVED path=... ok= skipped= saves= dirty= corrupt=`,
  `ESC_SETTINGS_RESET changed= dirty= active=`, `ESC_SETTINGS_SAVE_ERR`.
- **Синхронизация модели редактора:** `app_esc_sync_ui()` передаёт в UI состояние моста
  (`ui_esc_bridge_set_state`) и эффективные значения 20 полей + мелодии выбранного ESC
  (`app_esc_settings_get_field/get_melody`, `app_esc_settings_info_get`; выбор ESC —
  `ui_esc_selected_motor`; для «Все» показываются эффективные значения ESC 0). Правки пишутся
  в `APP_ESC_SCOPE_DEFAULTS` (общие настройки для всех дронов), клампятся в `app_esc_settings` и
  после изменения применяются к движку и миру (только вне полёта: экран настроек — меню,
  между тиками); сохранение — `app_esc_settings_save` (атомарно, создаёт `settings_esc.json`),
  сброс — `app_esc_settings_reset_to_defaults` (очищает `by_drone`/`by_motor`).
  При отсутствии файла/`--no-save`/битом файле без явных правок `active=0` и поведение/golden не
  меняются; `--no-save` оставляет правки в памяти, `ESC_SETTINGS_SAVED ... skipped=1`,
  `esc_settings_saves=0`, файл не создаётся; при shutdown dirty-настройки сохраняются (как T-001).
- **Сценарии (`--scenario`):** `esc-config` (открыть строку 9 → PWM 48→96, startup_power_min
  21→22 → сохранить), `esc-reset` (PWM 48→96 → сброс к дефолтам v0.21, 2 подтверждения),
  `esc-bridge` (открыть редактор → строка 1 «TCP-МОСТ 4-WAY» → старт моста; CONFIRM на кадре 160
  — остановка). Навигация: MAIN → SETTINGS → «Дрон/VTX» (3×TAB_NEXT) → 9×DOWN → CONFIRM.
- **Сдвиг строк «Дрон/VTX»:** строка 9 — «ESC (Bluejay)», бывшие 9/10/11 (FOV/tilt/VTX SNR)
  стали 10/11/12, всего 13 строк (`ui_settings_row_count`, `t_dr[]`, `ui_settings_row_get/step`,
  `ui_screen_focus_count`). Сценарии `camera`, `vtx-snr`, `vtx-snr-reset` обновлены (+1 DOWN),
  события строк — `0x130A/0x130B/0x130C` соответственно.
- **Тесты:** `test_ui_layer.c` — новый `test_t005_esc_ui` (строка 9/13 строк, статус/порт 5762,
  открытие по CONFIRM/события 0x1309/0x1320, редактор, выбор ESC, поля/клампы, мелодия,
  двухшаговый сброс, сохранение, мост/недоступность, BACK, независимость `ui_state_hash` от
  приватного состояния; обновлены T-159/T-186 под сдвиг строк);
  `tests/tooling/test_mt_app.py` — новый `run_t005_esc_e2e`: loopback `esc-bridge`
  (MSP_SET_PASSTHROUGH → count=4 → DeviceInitFlash/Read/Name/поля → PageErase/DeviceWrite/
  readback → ESC1 не изменён → InterfaceExit → повторный MSP → disconnect/stop), `esc-config`
  (правки/сохранение/JSON/reload), `esc-reset` (сброс → shutdown сохраняет дефолты),
  `--no-save` (файл не создаётся, save skipped), занятый порт (`ESC_BRIDGE_ERROR reason=port_busy`).
- **Проверки (2027-01-02):** `windows-headless-nosdl` сборка OK; полный default
  `ctest --test-dir build/windows-headless-nosdl --output-on-failure -LE slow -j 4` — 108/108
  passed (1 skipped: `mt_app_gl_smoke`, headless); `wasm-release` сборка + `ctest -LE slow` —
  91/91 passed; `check_deps` OK, `check_flags` OK, `check_symbols --platform windows` OK,
  `check_mojibake` OK, `git diff --check` OK.
- **Ограничения:** в WASM TCP-мост недоступен (`available=0`), редактор работает локально;
  веб-персистентность правок редактора в `fuckpv.esc.v1` (обработка событий 0x132x/0x134x в
  `mt_web_runtime.c`) не входила в зону T-005 и остаётся следующим шагом; браузерный
  `esc-configurator.com` по TCP не подключается (нужен COM/PTY), это честно указано в UI.

## T-006-esc_simulation_bluejay (2027-01-03): реальные писки BF/Bluejay → аудио (desktop и web)

- **Desktop (`mt_app.c`):** `app_audio_sync_esc_config` применяет `settings_esc.json`
  (`app_esc_settings_get_melody`, `APP_ESC_FIELD_STARTUP_BEEP`) в `app_audio_output_set_esc_config`
  при `app_esc_apply_world` и `app_scene_commit`. В тике: команды BF (`fc_sitl_dshot_cmd_pop`)
  кладутся в `cp_esc_input.dshot[k]` целевых моторов (лог `DSHOT_CMD`), после `cp_step`
  вычерпываются `cp_world_poll_esc_event` → `app_audio_output_push_esc_event`; `SAVE_SETTINGS`
  проходит через `app_esc_settings_on_event` + `app_esc_settings_save` (лог `ESC_EVENT_SAVE`);
  после `fc_step` фронты BF-бипера (`fc_sitl_beeper_pop`) → `app_audio_output_push_beeper_edge`
  с причиной `fc_sitl_beeper_mode_name`. Синтетические ARM/DISARM/BEACON/STARTUP удалены.
- **Web (`mt_web_runtime.c`, `app_web_audio.c/.h`):** те же реальные источники:
  `rt_audio_poll_real_events` (ESC-события через `app_web_audio_map_esc_event`, `SAVE_SETTINGS`
  обновляет `g_rt.storage.esc` и сохраняет `fuckpv.esc.v1`, BF-бипер), DShot-команды BF в
  `rt_sim_tick` → `in.dshot[k]`, `rt_audio_sync_esc_config`/`rt_audio_apply_desc` применяют
  мелодию и `startup_beep`; синтетические события и собственный таймер маяка удалены.
- **Наблюдаемые строки headless (`--headless --start-flight --preset
  presets/drone_5_freestyle.json`):** `AUDIO_EVENT type=startup tick=1067 source=esc
  kind=startup_melody`, `type=disarm tick=1068 source=esc kind=f1_short tone=1`,
  `type=arm tick=3636 source=esc kind=f2_short tone=2`, `AUDIO_BEEPER reason=gyro_calibrated
  freq=2700 duration_ms=200 source=bf` (×3).
- **Тесты:** новый unit `test_fc_sitl_bf_beeper_dshot` (28 проверок), обновлён
  `test_fc_sitl_bf_msp` (322/0, e2e-фикстура обновлена из-за `set beeper_frequency = 0`),
  `tests/tooling/test_mt_app.py` проверяет `source=esc kind=startup_melody/f1_short/f2_short`,
  `AUDIO_BEEPER reason=gyro_calibrated freq=2700 ... source=bf`, детерминизм двух прогонов и
  отсутствие `AUDIO_BEEPER` при `--no-audio`.
- **Проверки (2027-01-03):** `windows-headless-nosdl` сборка OK; полный default
  `ctest --test-dir build/windows-headless-nosdl --output-on-failure -LE slow -j 4` — 109/109
  passed (1 skipped `mt_app_gl_smoke`, headless); WASM `wasm-release` — сборка OK,
  `ctest --test-dir build/wasm-release --output-on-failure -LE slow` — 92/92 passed;
  `check_deps` OK, `check_flags` OK (windows 147 clang-cl; wasm 146 emcc),
  `check_symbols --platform windows` OK, `check_mojibake` OK, `git diff --check` OK.

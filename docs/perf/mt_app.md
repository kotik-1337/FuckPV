# perf: mt_app — полный кадр, UI/HID и CPU-цепочка (T-076)

**Стенд:** Windows x64, Intel Core i5-7500 (как в T-075), GPU **NVIDIA GeForce
GTX 1050 Ti**, драйвер NVIDIA 581.57, GL 4.6.0 Compatibility / GLSL 4.60,
GCC 16.2.0 (MinGW w64), Release/Ninja, SDL3 3.4.22 (static `libSDL3.a`),
сборка `C:\Temp\fpv-t076-build` вне репозитория.

## 1. Stage 4: сценарий + UI/OSD/ассеты (T-076)

**Методика:** `mt_app --scenario stage4 --frames 600 --width W --height H
--vsync 0 --no-save` (140 кадров сценария: MAIN → LEVELS → пресет → FLIGHT →
PAUSE → модалка → MAIN; далее MAIN), пресеты/уровень по умолчанию, UI-ассеты
загружены, HID synthetic, OSD-контракт T-078. `frame_ms` — среднее по
интервалам между кадрами, включая `ui_build`/`ui_emit`, тик 8 кГц, камеру,
`video_link` и `rr_render_frame` (как в T-075, без `glFinish`).

| Разрешение | Прогоны (fps / ms) | Медиана |
|---|---:|---:|
| 1280×720 | 832.1 / 1.202; 861.8 / 1.160; 841.1 / 1.189 | **841 fps / 1.189 ms** |
| 640×360 | 872.3 / 1.146; 830.7 / 1.204 | **~850 fps / 1.18 ms** |

- С UI/HID-сценарием цикл на 1280×720 идёт ~1,16–1,20 мс (≈840 FPS), т.е.
  запас к бюджету 60 FPS (16,67 мс) >13×; по сравнению с T-075 (0,45–0,53 мс
  без UI) добавка ~0,6–0,7 мс/кадр — это `ui_build/ui_emit`, обработка UI-команд
  в `RR_PASS_UI`, HID-тик и загрузка/рисование UI-страйков.
- Кадр FLIGHT 1280×720 (кадр 80): `draw_calls=102`, `triangles=5422`,
  `rr_stats.vram_kb=9000` (базовый RT); UI за кадр: `ui_cmds=92`,
  `ui_quads=74`, `ui_texts=18`, `ui_text_bytes=314`, `ui_dropped=0`,
  `ui_overflows=0`.
- VRAM ассетов UI: `asset_vram=12 009 472` Б (≈11,45 МиБ) — RGBA8-конверсия
  9 R8-страйков шрифта + `ui_panels.rgba` (128×32) + `ui_icons.rgba` (128×128);
  на диске R8/RGBA4444 компактнее. С учётом RT (9000 КБ) и ленивого postB
  (4 Б/пиксель, ≈3,5 МиБ на 720p) суммарно ≈24 МиБ — бюджет ≤64 МБ текстур
  соблюдён. `headless`/virtual-only: `gl_assets=0`, `asset_vram=0`.
- `vsync=1` не перемерялся отдельно в T-076; pacing окна обеспечивается тем же
  `SDL_GL_SetSwapInterval(1)` (T-075: ~60,5 FPS на 1280×720).
- Headless Stage 4: `mt_app --headless --scenario stage4 --frames 600
  --width 1280 --height 720 --no-save` — 600 кадров (≈80 000 тиков + UI/HID)
  за ~912 мс процесса (≈1,5 мс/кадр с учётом запуска/загрузки; в T-075 без
  UI/HID было 418 мс за 600 кадров ≈0,70 мс/кадр). В headless нет GL-рендера
  UI, но `ui_build/ui_emit`, сценарий, HID и OSD-контракт выполняются.
- Аллокаций в горячем пути нет: UI-ассеты загружаются один раз, `ui_build/
  ui_emit` работают в арене `ui_layer`, скриншотный PNG-буфер только при
  `--screenshot`.

## 2. T-075 (справочно): полный кадр без UI

**Методика:** `mt_app --frames 600 --width W --height H --vsync 0` (без
сценария/UI; 3 прохода оптика → OSD → VTX → грейд/display).

| Разрешение | Режим | Медиана |
|---|---|---:|
| 640×360 | `--vsync 0`, 600 кадров | **3096.6 fps / 0.323 ms** |
| 1280×720 | `--vsync 0`, 600 кадров | **1977 fps / 0.506 ms** |
| 1920×1080 | `--vsync 0`, 300 кадров | **1137 fps / 0.881 ms** |
| 1280×720 | `--vsync 1`, 120 кадров | **60.5 fps** (pacing дисплея) |
| 640×360 | `--vsync 1`, 60 кадров | **60.3 fps** (pacing дисплея) |

- Без UI: `draw_calls` 26–27, `triangles≈6462`, VRAM RT 2250/9000/20250 КБ
  (640×360/720p/1080p) + postB.
- Headless T-075: 600 кадров — 418,1 мс; 6000 кадров — 4 181,7 мс
  (0,697 мс/кадр), без UI/HID-сценария.

## 3. Тесты/гейты этой машины (T-076)

- Default build (SDL3, `C:\Temp\fpv-t076-build`): `ctest -LE slow -j4` —
  **53/53 PASS** (`mt_app_smoke` 30 проверок, `mt_app_gl_smoke` 19 проверок,
  `mt_app_e2e` 76 проверок; PNG 640×360 = 691 678 Б; `render_golden_test`,
  `render_stress_scene_test`, `render_retro_post_gl_test`, `det_*` без
  изменений).
- Virtual-only (`-DMT_HID_VIRTUAL_ONLY=1`, `C:\Temp\fpv-t076-build-nosdl`):
  `ctest -LE slow -j4` — **52/52 PASS**, `mt_app_gl_smoke` SKIP 77.
- `check_deps.py` OK (14 модулей; WARN по отсутствующим `src/audio` и
  `src/platform/fs` — пропущены); `check_flags.py` OK (30, gcc);
  `check_symbols.py --platform windows` OK (9 библиотек, 62 439 инструкций);
  `check_mojibake.py` OK (633 файла, 128 бинарных пропущено).
- `clang-format` LLVM 19.1.7: новые файлы и добавленные участки — rc=0;
  предсуществующие отклонения `rr_core.c` вне добавленных участков не
  трогались.

## 4. T-086 (2026-12-19, OSD-телеметрия cleanroom + спавн)

- `mt_app --scenario stage4 --frames 600 --width 1280 --height 720 --vsync 0 --no-save`
  (реальный GL, локальная сборка `C:\Temp\fpv-t086-main`): два прогона —
  **769,7 fps / 1,299 ms** и **772,7 fps / 1,294 ms** (в T-076 с пустой OSD-канвой
  было ~841 fps / 1,19 ms; разница — отрисовка ненулевых OSD-глифов и кадр 80/600).
- Headless `--headless --scenario stage4 --frames 600 --width 1280 --height 720
  --no-save` — ~1,0 с процесса (с учётом запуска и загрузки уровня/UI-ассетов).
- Контент OSD: `osd_cells` 45–52 непустых ячейки на кадр (5 строк телеметрии),
  `osd_seq` растёт по мере изменения времени/состояния.
- Тесты/гейты T-086: default SDL3 `ctest -LE slow -j4` **53/53 PASS**
  (`mt_app_smoke` 54, `mt_app_gl_smoke` 27, `mt_app_e2e` 129 на момент T-086
  — после T-088/T-090 актуально 140, `fc_sitl_unit` 346, `ui_layer_unit` 518
  — после T-090 актуально 542); virtual-only **52/52 PASS**
  (`mt_app_gl_smoke` SKIP 77); `check_deps` OK (14), `check_flags` OK (30, обе
  сборки), `check_symbols --platform windows` OK (9 библиотек, 63 228 инструкций),
  `check_mojibake` OK (639 файлов, 128 бинарных); GL-пиксельная проверка OSD:
  1480 точных пикселей `#F2F5FA` в кадре 640×360 (порог теста >100).

## 5. T-090 (2026-12-19, информативно: `stage4-bando` и счётчики)

- **Сценарий `stage4-bando` после T-088/T-090:** дефолт `--frames` увеличен
  90 → 140; клавиши: PAUSE 98–99, выход из модалки 104–111, возврат в MAIN
  114–117 (`g_keys_bando`, `src/app/mt_app.c`). Прежние 90 кадров не доходили
  до паузы/модалки.
- **GL, та же машина (GTX 1050 Ti, GCC 16.2.0 MinGW, Release/Ninja, сборка
  `build-t090-clean`):** `mt_app --scenario stage4-bando --frames 600
  --width 1280 --height 720 --vsync 0 --no-save` — два прогона:
  **743,3 fps / 1,345 ms** и **748,5 fps / 1,336 ms**; `draw_calls` 528–533,
  `triangles` 8306–8316, `vram_kb=9000`, `asset_vram=12 009 472` Б,
  `fc_armed=1`, `osd_cells=46`, `nan=0`. Запас к бюджету 60 FPS (>16,6 мс)
  более 12×.
- **Headless:** `mt_app --headless --scenario stage4-bando --frames 600
  --width 1280 --height 720 --no-save` — ~1,11 с процесса (с учётом
  запуска/загрузки уровня и UI-ассетов), `ticks=74533`.
- **Тесты T-090:** cleanroom `ctest -LE slow -j4` **53/53 PASS**
  (`mt_app_smoke` 54, `mt_app_gl_smoke` 29, `mt_app_e2e` **140**,
  `ui_layer_unit` 542); betaflight clang-cl `ctest -LE "slow|level" -j4`
  **59/59 PASS** (`mt_app_e2e` 140, в headless OSD betaflight: `osd_cells=9`
  в финале кадра 140, порог `5..32`; cleanroom `osd_cells=50..52`, порог
  `>20`). Гейты `check_deps`/`check_mojibake`/`check_flags`/`check_symbols` —
  OK на обеих сборках.

## 6. T-093 (2026-12-19): периодический фриз 0.5 с каждые 2–3 с (HR-002-2b)

**Корневая причина (инструментально подтверждена).** `ui_update()` каждый кадр
вызывает `ui_hid_name_refresh()` (`src/ui/ui_calib.c`). В ней был таймер
`ctx->hid_name_next_tick = tick + 2u * MT_TICK_HZ` (ровно 2 с) и при каждом
срабатывании — синхронный `hid_enumerate()` в главном потоке. На desktop
`hid_enumerate()` → `hid_refresh_devices()` → `hid__be_enumerate()` →
`SDL_hid_enumerate(0, 0)` + `SDL_GetJoysticks()`, т.е. полное перечисление HID
через SetupAPI с открытием каждого устройства. На стенде (Windows, 9600 GT,
GCC 16.2.0 MinGW, Release/Ninja) пять подряд вызовов `hid_enumerate()` дали
**211.16 / 209.13 / 211.89 / 210.11 / 209.89 мс** (~210 мс каждый); при реальном
пульте и большем числе USB/HID-устройств это те самые ~0.5 с.
`ui_update()` выполняется на всех экранах и в обеих FC-сборках, поэтому фриз
проявлялся «абсолютно везде» и в cleanroom, и в Betaflight; на машине без пульта
(backend `HID_BACKEND_KEYBOARD`) старый код выходил до `hid_enumerate()` — этим
и объясняется, что headless/smoke без контроллера фриз не ловили.

**Фикс.** Имя устройства кешируется на текущее подключение в `ui_ctx`
(`hid_name_resolved`, `hid_name_backend`): `hid_enumerate()` вызывается один раз
при подключении на backend `HIDAPI`/`SDL_JOYSTICK`/`REPLAY`, кеш сбрасывается
только по `HID_EVT_ATTACHED`/`HID_EVT_DETACHED` или смене backend; периодического
таймера нет, кратковременный failsafe (`connected 0→1` без событий) повторного
перечисления не вызывает. `ui_calibration_enter()` больше не сбрасывает таймер.
Публичный контракт `include/mt_api/*` не менялся.

**Замеры до/после (окно 640×360, `--vsync 0 --profile --no-save`, 300 кадров).**
Стенд без пульта, поэтому для воспроизведения пути HIDAPI в диагностической
сборке условие early-return для `HID_BACKEND_KEYBOARD` было временно снято (в
коммит не входит); путь `hid_enumerate()` тот же, что у реального HIDAPI.

| Состояние | Кадров / время | mean_ms | max_ms | stalls_50ms | stalls_100ms | stalls_250ms | Периодические спайки |
|---|---:|---:|---:|---:|---:|---:|---|
| До фикса (enumerate каждые 2 с) | 300 / ~11.25 с | 37.647 | 251.452 | 6 | **6** | 1 | кадры 2 (251.45), 53 (209.46), 108 (208.92), 161 (209.80), 214 (211.87), 271 (213.47) — каждые ~53–55 кадров ≈ 2 с |
| После фикса (тот же принудительный путь) | 300 / ~10.5 с | 35.218 | 254.322 | 2 | **1** | 1 | только первый кадр 2 (254.32) — однократное первичное определение имени при подключении; далее 0 спайков |
| После фикса (обычный режим стенда, keyboard backend) | 300 / ~10.07 с | 33.677 | 87.861 | 2 | **0** | 0 | нет |

- `mt_app --headless --frames 600 --width 640 --height 360 --no-save --profile`:
  `PROFILE frames=600 mean_ms=0.703 max_ms=1.295 stalls_50ms=0 stalls_100ms=0
  stalls_250ms=0`.
- **Регрессия:** `ui_layer_unit` — новый детерминированный тест
  `test_hid_name_not_periodic` (600 кадров ≈ 10 с виртуального времени):
  `hid_enumerate()` вызывается ровно 1 раз на подключение (до фикса было бы 5+),
  failsafe не перечисляет, реальный reconnect — ровно ещё 1 раз; счётчик
  `mt_app_smoke` расширен профилем headless (`stalls_100ms<=1` — фактически 0,
  `stalls_250ms=0`; периодические 200-мс спайки дали бы ~5 и упали бы), всего
  `ui_layer_unit` 545 проверок, `mt_app_smoke` 58.
- **Метрика:** в `mt_app` добавлен CLI-флаг `--profile`: строка
  `mt_app: PROFILE frames=.. mean_ms=.. max_ms=.. stalls_50ms=.. stalls_100ms=..
  stalls_250ms=..` и до 10 строк `PROFILE_STALL` (кадры > 100 мс); работает в
  headless и в окне, поведение без флага не меняется.
- **Проверки T-093:** cleanroom `ctest -LE slow -j4` — **53/53 PASS**
  (`mt_app_smoke` 58, `mt_app_gl_smoke` 29, `mt_app_e2e` 140, `ui_layer_unit`
  545); betaflight clang-cl 19.1.7 `ctest -LE "slow|level" -j4` — **59/59
  PASS** (58/29/140/545); гейты cleanroom/betaflight — OK (`check_deps`,
  `check_mojibake`, `check_flags` 30 gcc / 140 clang-cl, `check_symbols`
  9/63 101 и 10/144 290 инструкций).
- Наблюдение вне T-093: на GeForce 9600 GT кадр меню рисует ~510 draw calls
  (~35–75 мс/кадр), это отдельная производительность рендера UI, не фриз.

## 7. T-096 (2026-12-20): вариант C — постоянный SNR (HR-002-2c, Q3)

- **Стоимость кадра.** В режиме варианта C (`snr_fixed=1`, по умолчанию)
  `vl_eval_link_core()` не передаёт occlusion-колбэк в `mt_link_eval()`:
  `ray_calls=0` на кадр вместо прежних `1+fresnel_samples` (для blocked/clear
  в `race_ring` unit-тест фиксирует 5 вызовов `rr_level_raycast` в физическом
  режиме `snr_fixed=0`). Остальной расчёт `mt_link_eval` (Friis/FSPL, шум)
  выполняется без аллокаций; SNR/поля радиолинка переопределяются
  детерминированно, `analog` при 40 дБ чистый.
- **Headless-замеры (Windows, clang-cl 20.1.8, `windows-headless-nosdl`,
  `build/windows-headless-nosdl`):** `mt_app --headless --scenario stage4
  --frames 600 --width 1280 --height 720 --no-save` — 399 мс процесса;
  `mt_app --headless --scenario snr --frames 100 --no-save` — 152 мс
  (включая запуск/загрузку уровня/UI-ассетов; GL-бенчмарк в T-096 не
  перемерялся — по правилу T-107/T-108 полная SDL-сборка только в CI).
- **Тесты/гейты (тот же стенд; после синхронизации с main/T-094):**
  `video_link_unit` — 285 проверок, `mt_app_smoke` — 63, `mt_app_e2e` — 164
  (включая T-094 `restart`/`COLLIDERS`), `level_colliders_test` — 29; целевой
  `ctest` — 4/4 PASS; `check_deps` OK (14), `check_flags` OK (30, clang-cl),
  `check_symbols --platform windows` OK (8 библиотек, 67 141 инструкция),
  `check_mojibake` OK (653 файла, 128 бинарных). В `mt_app` добавлены поля
  сводки `snr_fixed=`, `snr_set_db=`, `snr_manual=` и лог `SNR_MANUAL`.

## 8. T-117 (2026-12-20): режим окна/внутренний масштаб — локальные замеры

**Стенд:** Windows 10 x64, AMD Ryzen 5 3600, GPU NVIDIA GeForce 9600 GT
(драйвер 21.21.13.4201), рабочий стол 1920×1080, GCC 16.2.0 MinGW,
Release/Ninja, SDL3 3.4.22 (submodule), отдельный build-каталог вне
репозитория, ветка `task/T-117-scale-window-present` (оптимизации T-115/
T-116/T-118 в ней отсутствуют: шейдеры/пост-цепочка как в `main`).
Команда: `mt_app --scenario snr --frames 200 --width 1920 --height 1080
--vsync 0 --no-save --profile --window-mode <m> --internal-scale <s>`
(race_ring, пресет 5", HID synthetic); mean_ms — среднее по 199 интервалам
`PROFILE` (включает стартовые спайки 100–590 мс на прогрев шейдеров),
`fps/frame_ms` — сводка `OK` по 200 кадрам. Логи — в temp, в репозиторий не
входят. Числа: 9600 GT, 1080p.

| Режим | Масштаб | Внутренний RT (расчёт) | mean_ms (PROFILE) | fps (сводка) | VRAM-оценка, КБ |
|---|---:|---|---:|---:|---:|
| window | 100 % | 1920×1080 | 97,796 | 10,17 | 20 250 |
| borderless | 100 % | 1920×1080 | 100,286 | 9,93 | 20 250 |
| fullscreen | 100 % | 1920×1080 | 100,080 | 9,95 | 20 250 |
| window | 25 % | 480×270 | 39,179 / 39,258 (2 прогона) | 25,39 / 25,34 | 1 266 |
| borderless | 25 % | 480×270 | 41,302 / 42,275 / 42,276 (3 прогона) | 24,14 / 23,51 / 23,59 | 1 266 |
| fullscreen | 25 % | 480×270 | 42,080 | 23,62 | 1 266 |
| borderless | 30 % | 576×324 | 43,143 | 23,03 | 1 823 |
| borderless | 40 % | 768×432 | 46,670 | 21,32 | 3 240 |

- Во всех режимах `WINDOW ... requested=1920x1080 drawable=1920x1080`
  (borderless — точный запрошенный drawable), `nan=0`, детерминированные
  `cp_hash=0x653128dd9003d090`/`fc_hash=0x56bfd2c6905885f6` совпадают во
  всех прогонах (режим окна/масштаб не влияет на симуляцию/FC), DC=101,
  треугольников 6 744.
- На 9600 GT 1080p штатный рендер `main` остаётся ~10 FPS (100 %) и ~21–25 FPS
  (25–30 %); 60+ FPS не получено и не заявляется — нужны оптимизации
  T-115/T-116/T-118 и чистый стенд T-122.
- **Present-налог:** в этой ветке borderless/fullscreen на 1080p оказались
  немного медленнее окна (25 %: 42,0–42,3 мс против 39,2 мс; на 100 % разница
  в пределах шума). Дополнительные прогоны: 640×360, 300 кадров, 25 % —
  window 22,163/22,279 мс, borderless 21,666/21,916 мс (borderless быстрее
  на ~0,4–0,5 мс); 320×180, 300 кадров, 25 % — window 13,682/15,242 мс,
  borderless 14,566/15,189 мс (различия в шуме, стартовые спайки ~250–440 мс
  входят в среднее). Уверенного снижения present-налога относительно окна на
  текущем неоптимизированном рендере не зафиксировано; проверка эффекта
  после оптимизаций — T-122 (ожидаемые по T-089 −9…−13 мс на borderless/
  fullscreen относятся к прототипу с оптимизированными шейдерами).
- **Тесты/гейты T-117:** SDL-сборка — `mt_app_smoke` PASS (80),
  `mt_app_gl_smoke` PASS (41), `mt_app_e2e` PASS (175); headless-nosdl —
  `mt_app_smoke` PASS (80), `mt_app_e2e` PASS (175), `mt_app_gl_smoke`
  SKIP 77; `check_deps` OK (14), `check_flags` OK (30, gcc), `check_symbols`
  OK (9 библиотек, 63 368 инструкций), `check_mojibake` OK (659 файлов,
  140 бинарных), `git diff --check` чисто, clang-cl `/Zs /W4 /WX` PASS.



## 9. T-121 (2026-12-21): CPU-стоимость кадра bando (cleanroom и Betaflight)

**Стенд:** Windows 10 x64, AMD Ryzen 5 3600, GPU NVIDIA GeForce 9600 GT (драйвер
21.21.13.4201, GL 3.3.0), clang-cl 20.1.8 + lld-link 20.1.8, Release/Ninja, SDL3 3.4.22;
сборки `C:\Temp\fpv-wt-T121-clean` (cleanroom) и `C:\Temp\fpv-wt-T121-bf` (betaflight,
bf-src 4.5.1 + патчи 0001–0023). Настройки графики по умолчанию (пресет `performance`,
`internal_scale=25`, окно `window`), `--no-save`.

**Команды (каждый пункт — 3 последовательных повтора, ниже медианы):**

```text
mt_app --headless --scenario stage4-bando --frames 600 --width 1280 --height 720 \
       --no-save --profile --profile-cpu
mt_app --scenario stage4-bando --frames 140 --width 1280 --height 720 --vsync 0 \
       --no-save --profile --profile-cpu
mt_app --scenario stage4-bando --frames 140 --width 1920 --height 1080 --vsync 0 \
       --no-save --profile --profile-cpu
```

Новый диагностический флаг `--profile-cpu` (T-121) печатает строку `mt_app: PROFILE_CPU`
со средним CPU-разложением кадра по `mt_app_now_ns()` (QPC): `tick_ms` (сумма
`sim_step_tick`), `hid_ms` (`hid_tick_begin` → `hid_to_rc` → `rc_frame_to_fc`),
`fc_set_rc_ms`, `cp_step_ms`, `sensors_ms` (`mt_sim_fc_fill_sensors`), `fc_step_ms`,
`tick_other_ms`, `pre_ms` (опрос/запросы перед тиками + `app_inject_frame_hid`),
`ui_update_ms`, `ui_build_ms` (`app_build_ui_frame`), `build_frame_ms`, `render_ms`
(`rr_render_frame`), `swap_ms` (`mt_app_gl_swap`), `frame_total_ms` (`app_process_frame`).
Без `--profile-cpu` поведение, вывод и `--profile` не меняются. `frame_total_ms` не
включает `render_ms`/`swap_ms`; `render_ms` в окне — время главного потока внутри
`rr_render_frame` и включает ожидание/блокировку GL-драйвера 9600 GT (GPU-bound), а не
CPU-цепочку физики/FC.

### 9.1 Headless, `stage4-bando`, 600 кадров (медиана 3 повторов, мс/кадр)

| Метрика | cleanroom до | cleanroom после | Betaflight до | Betaflight после |
|---|---:|---:|---:|---:|
| `PROFILE` mean (интервал кадра) | 5,142 | **1,558** | 8,863 | **1,593** |
| `tick_ms` (`sim_step_tick`) | 5,053 | **1,463** | 8,741 | **1,500** |
| `hid_ms` (HID → `rc_frame_to_fc`) | 0,015 | 0,015 | 0,018 | 0,015 |
| `fc_set_rc_ms` | 0,005 | 0,005 | 0,005 | 0,005 |
| `cp_step_ms` | 4,969 | **1,375** | 8,561 | **1,350** |
| `sensors_ms` (`mt_sim_fc_fill_sensors`) | 0,005 | 0,005 | 0,006 | 0,005 |
| `fc_step_ms` | 0,059 | 0,060 | 0,151 | 0,126 |
| `pre_ms` (poll/requests/inject HID) | 0,008 | 0,008 | 0,011 | 0,010 |
| `ui_build_ms` (`ui_build` + `ui_emit`) | 0,076 | 0,080 | 0,095 | 0,076 |
| `frame_total_ms` (`app_process_frame`) | 5,142 | **1,558** | 8,857 | **1,592** |

p95 интервала кадра (`PROFILE`) — cleanroom 5,843 → 1,996 мс; Betaflight 13,113 → 2,083 мс.
В T-121 изменён только `core_body`: OBB-broadphase по консервативному world-AABB
(см. `docs/perf/core_physics.md`); `fc_sitl`, `mt_sim_fc`, `sim_step_tick` и UI не
менялись. В полёте (сценарий `stage4-bando`, 90 кадров, преимущественно полёт, headless):
cleanroom 4,884 → 1,767 мс/кадр (`cp_step` 4,697 → 1,589, `fc_step` 0,051 → 0,049);
Betaflight 5,207 → 2,072 мс/кадр (`cp_step` 4,909 → 1,768, `fc_step` 0,141 → 0,134).
Цель T-121 — CPU-цепочка кадра bando ≤3–4 мс — выполнена с запасом: 1,56–1,59 мс
(весь `app_process_frame` в headless) и 1,77–2,07 мс в полётном участке.

### 9.2 Окно GL, `stage4-bando`, 140 кадров, vsync 0 (медиана 3 повторов)

| Разрешение | Бэкенд | `tick_ms` до → после | `cp_step_ms` до → после | `frame_total_ms` до → после | `PROFILE` mean (GPU-bound), мс до → после |
|---|---|---:|---:|---:|---:|
| 1280×720 | cleanroom | 4,182 → 1,314 | 4,112 → 1,245 | 4,893 → 2,044 | 19,847 → 18,083 |
| 1280×720 | Betaflight | 4,449 → 1,451 | 4,273 → 1,302 | 5,744 → 2,190 | 25,430 → 16,957 |
| 1920×1080 | cleanroom | 4,132 → 1,310 | 4,063 → 1,242 | 4,953 → 2,109 | 29,408 → 29,350 |
| 1920×1080 | Betaflight | 4,408 → 1,429 | 4,233 → 1,289 | 5,316 → 2,229 | 34,366 → 28,571 |

В оконном GL-прогоне `frame_total_ms` включает `pre_ms` (в окне ~0,6–0,7 мс: hot-plug/
события/HID-опрос), `ui_build_ms` (~0,06–0,07 мс) и тики; `render_ms` (14–27 мс) —
ожидание GL-драйвера/GPU на 9600 GT и в цель CPU-цепочки не входит. После оптимизации
CPU-цепочка приложения в полёте/меню — 1,6–2,2 мс/кадр; суммарный кадр 1080p остаётся
GPU/present-bound (см. RESEARCH-09, T-115…T-120/T-122).

### 9.3 Детерминизм и проверки T-121

- Хеши до/после совпадают байт-в-байт: cleanroom headless600 `cp_hash=0x4502bc443fe4444e`,
  `fc_hash=0xf2f0dc5740f0b3a7`; cleanroom GL140 `cp_hash=0xf2c750f5697c5951`,
  `fc_hash=0xa0457522ed44b275`; Betaflight headless600 `cp_hash=0x4cc5fe6c2e203283`,
  `fc_hash=0xf7ef3f549c96ea33`; Betaflight GL140 `cp_hash=0xc41e7e91c678f7e1`,
  `fc_hash=0x2e9d523736a4e57b`.
- `ctest -LE slow -j4` (cleanroom): 59/59 PASS; `ctest -LE "slow|level" -j4`
  (Betaflight): 65/65 PASS (включая `det_hover_fc`, `det_hover_bf`, `core_body_unit`,
  `core_physics_unit`, `core_physics_refs`, `fc_sitl_unit`, `flight_control_e2e`,
  `render_retro_core_unit`, `render_golden_test`, `mt_app_smoke`, `mt_app_gl_smoke`,
  `mt_app_e2e`); `check_deps` OK (14), `check_flags` OK (30 clean / 140 BF),
  `check_symbols` OK (9 библиотек / 74 144 инстр. clean, 10 / 144 847 BF),
  `check_mojibake` OK (673 файла, 140 бинарных), `git diff --check` чисто.

## 10. T-145 (2026-12-22): HID hot-plug в кадре приложения

- `app_hid_hotplug_poll()` уже вызывался раз в кадр (T-101); T-145 добавляет к нему
  только сравнение пути активного устройства и проверку битов событий. При смене
  устройства/порта выполняется однократный `app_hid_calibration_reload()` (чтение
  `settings_calibration.json` v2, разбор JSON и `hid_set_profile`) — вне горячего тика
  8 кГц и только на событие attach/detach/switch, не на каждом кадре.
- `app_hid_refresh_state()` читает `hid__hotplug_status_get()` без аллокаций;
  `app_ui_link_sync()` обновляет два поля `ui_ctx` и плашку UI (0/1 квад + текст).
  `sim_step_tick` в блокировке/сбое HID-тика использует прежний безопасный кадр
  `app_hid_safe_rc` (без новых вычислений/аллокаций).
- Отдельных замеров производительности T-145 не требовалось: headless `mt_app_e2e`
  (включая `hotplug`/`hotplugcal`) проходит за 8.3 с набора; бюджеты FPS/кадра не
  изменились. Реальный hot-plug HIDAPI-пульта в среде без пульта не замерялся.

## 11. T-147 (2026-12-22): фоновый MSP-мост BF Configurator

- Отдельных замеров производительности не требовалось: фоновый сервис (`app_bg_service`) работает
  только когда окно неактивно/свёрнуто или стоит пауза, и заменяет `fc_step` (poll моста +
  `fc_msp_service`, в BF — два прохода `mspSerialProcess` с восстановлением виртуального тика), т.е.
  нагрузка на кадр активного полёта не меняется. `mt_app_e2e` (включая `bf-bridge`, `bf-bridge-bg`,
  `bf-bridge-tabs`, `bf-bridge-save`) проходит за ~35 с в headless-betaflight сборке; бюджеты
  FPS/кадра не затронуты. Замеры реального GUI с SDL не проводились (headless-среда).

## 12. T-148 (2026-12-22): меню без рендера сцены и без полётного тика

- **Что изменилось для цены кадра.** В меню (все экраны кроме `FLIGHT` и модалки) кадр
  больше не проходит оптику/VTX/грейд/OSD и не рисует геометрию уровня: вместо
  `rr_render_frame` вызывается приватный `rr_render_ui_only` (очистка
  default-framebuffer + `RR_PASS_UI`). Это убирает draw calls сцены и world-проходы в
  кадре меню; UI-проход (батчинг T-119) остаётся прежним. CPU-цепочка кадра меню тоже
  меньше: `app_process_frame` не вызывает `sim_step_tick` (8 кГц hid/pc/fc-тики) и не
  строит камеру/`video_link`/OSD; в BF-сборке вместо `fc_step` работает только
  фоновый дренаж MSP (`app_bg_service`). В `FLIGHT` поведение/замеры не менялись.
- **Инструменты замера (headless, cleanroom GCC 16.2.0 MinGW, Release/Ninja):**
  `mt_app: OK` содержит `flight_ticks=/menu_skip_ticks=/hid_ticks=/scene_frames=/
  menu_frames=/frame_scene=`, логи переходов `RENDER_MODE scene=/menu=`, в оконной
  сводке `scene_objects=` (в UI-only кадре 0). Headless-прогоны: `settings` 50 кадров —
  `ticks=0 flight_ticks=0 hid_ticks=0 scene_frames=0 menu_frames=50
  menu_skip_ticks=6666`; `input` кадры 70/80 в паузе — `ticks=5867` без прироста
  (ранее рос на ~1333 тика за 10 кадров), `scene_frames=44` без прироста; после RESUME
  кадр 62 — `scene_frames`/`ticks` растут, `frame_scene=1`. Полные окно/GL-замеры
  FPS/draw calls на стенде с SDL локально не выполнялись (в этой среде нет SDL
  submodule); GL-режим `test_mt_app.py` проверяет `scene_frames=0/scene_objects=0` для
  MAIN и снижение `draw_calls/triangles` паузного кадра против полётного.
- **Бюджеты.** Запас к 60 FPS не уменьшается: меню дешевле по GPU/CPU, полётный кадр
  не менялся; лишних аллокаций/зависимостей нет, `include/mt_api/*` не менялся.

## 13. T-149 (2026-12-22): реальный прогресс загрузки уровня

- Пошаговая загрузка (`read`/`parse`/`upload`/`preset`/`physics`/`rebind`/`ready`)
  разносит прежнюю синхронную работу `scene_load_level_mem`+`scene_rebind` на 7 кадров
  (один этап на кадр, без искусственных sleep/задержек). Загрузочные кадры идут в
  UI-only режиме T-148 (без сцены и полётного тика); суммарная работа та же, лишних
  аллокаций нет (временные буферы/мир освобождаются при ошибке/завершении).
- В headless `upload`-этап пропускается (`skipped=1`, `gl_ready=0`); в GL-сборке он
  включает реальный `rr_upload_level` на новом уровне до освобождения старого.
  UI-кадр загрузки — те же квады/текст (полоса по проценту + строка этапа), без
  дополнительных проходов рендера. Замеры FPS/кадра не требовались: этапы занимают
  единицы кадров один раз при входе в полёт, бюджеты 60 FPS не затронуты.
  `mt_app_e2e` (включая `stage4`/`loading`) PASS; реальный GL-прогон локально не
  выполнялся (нет SDL submodule).

## 14. T-151 (2026-12-22): диагностический CSV-лог полёта и Blackbox

- **Цена включённого лога (1 кГц).** Запись идёт из `sim_step_tick` каждый 8-й тик:
  один `snprintf`+`fprintf` в 64-КБ буфер `FILE` (`_IOFBF`), без malloc в тике, без
  обращений к физике/FC и без влияния на `cp_hash`/`fc_hash`/golden. Замер на
  cleanroom headless (`stage4`, 140 кадров, ~10800 тиков = 1351 строка):
  `flight.csv` 189 136 Б + `meta.json` 1 147 Б (≈8,4 МБ/мин на 1 кГц — в ориентире
  ~5–10 МБ/мин); запись ≈1350 строк/1,35 с сим-времени, на порядки дешевле кадра
  16,67 мс. Запас к 60 FPS не уменьшается.
- **Дефолты и замеры.** В headless/e2e/perf (`--profile`, `--profile-cpu`, бенчмарк
  T-137) лог **выключен по умолчанию** — замеры `docs/perf/mt_app.md` не затронуты
  (`flight_ticks`/`frame_ms`/хеши без изменений; повторяемость проверена e2e).
  В интерактивном окне лог включён по умолчанию (`--no-flight-log` отключает).
  Лимит 600000 строк/сегмент (~10 мин при 1 кГц, ~50 МБ) — при достижении сегмент
  закрывается (`# event=limit`/`# event=end reason=limit`), пишется одно
  предупреждение `FLIGHT_LOG_LIMIT`, сводка `limit_reached=1`.
- **Betaflight Blackbox.** При включённом логе BF-сборка пишет `.bbl` на виртуальный
  W25Q128/flashfs (`sample_rate_div=8` → 1 кГц, `high_resolution=1`) и выгружает его
  на выходе/рестарте; это доп. работа FC-тика (в T-012 оценка OSD+BB ≈1,29 мкс/тик
  на reference-сборке, бюджет C4 ≤60). В headless/e2e/бенчмарках BB по умолчанию
  выключен вместе с логом; `flight_log_e2e` на BF-сборке (stage4, 140 кадров, полёт
  ~0,57 с) даёт `flight.bbl` 20 405 Б (~572 кадра, ~36 Б/кадр), парсится и сравнивается
  `compare_flight_log_bb.py` за < 1 с на stdlib Python. FPS/кадр на стенде с SDL не перемерялся (в среде
  локально SDL submodule не инициализирован для cleanroom; BF-сборка с SDL собрана,
  но GUI-замер не выполнялся) — бюджеты 60 FPS не затронуты по построению
  (лог выключен в headless/perf, в окне — буферизованная запись).

## 15. T-122 (2026-12-29): полная приёмка графики на GeForce 9600 GT (4 разрешения PO)

> **Историчность §15.1–15.7:** замеры 2026-12-29 получены на 9600 GT **без
> дополнительного питания PCIe** и на сборке `main` `11531e6` (exe `b5dc9830…`, post 2/9
> и 5/9). Они исторические; актуальная оценка — **§15.8** (2026-12-30, доп. питание PCIe,
> сборка `main` `1084f06a…`, exe `1f123c9a…`, post 3/18 и 14/18).

### 15.1 Стенд, сборка и методика

- **Стенд:** Windows 10 Enterprise LTSC 10.0.19044 x64, AMD Ryzen 5 3600 (6C/12T),
  16 ГБ RAM, **NVIDIA GeForce 9600 GT** (1 ГБ, драйвер 21.21.13.4201, GL 3.3.0,
  `GL_RENDERER=GeForce 9600 GT/PCIe/SSE2`, GLSL 3.30 NVIDIA via Cg compiler), экран
  1920×1080@60 Гц. Betaflight 4.5.1 — единственный FC backend (ADR-045, cleanroom
  удалён), сборка `Windows x64 clang-cl` (`MT_ENABLE_SDL=ON`, Release).
  `mt_app.exe` из `output/t137-benchmark` (комплект T-137, 611 файлов, 29,69 МБ),
  SHA-256 `b5dc98301089ca18f536512c49134701f12f3f5b40adc89950d61d764cc1e79f`;
  базовый `main` `11531e6`. Бенчмарк — `tools/gfx_bench/mt_gfx_bench.py` из комплекта
  (встроенный Python 3.12.4).
- **Матрица (13 конфигураций, `--plan-file output/t122-acceptance/plan-t122-acceptance.json`):**
  - Performance (эквивалент пресета UI T-114: `scale=25`, `quality=medium`,
    `post 2/9` = `post_optics`+`post_grade`, visibility `contrast_presharp` 1.5/1.0,
    OSD/HUD on, readable, 100%/80%, camera P1): `1280x720`, `1366x768`, `1600x900`,
    `1920x1080` в `window`; `1920x1080` в `borderless` и `fullscreen` (fullscreen
    отмечен отдельно; фактический drawable 1920×1080, как и монитор);
  - Competitive (эквивалент пресета UI `k_presets[1]`: `scale=30`, `quality=medium`,
    все 3 прохода `post_optics/post_vtx/post_grade` + эффекты `fx_agc` и `fx_vignette`
    → **`post 5/9`**, visibility `contrast_presharp` 1.5/1.0, OSD/HUD on):
    `1280x720 window`, `1920x1080 window`, `1920x1080 borderless`;
  - ключевые настройки T-122 (Performance base, `1920x1080 window`):
    `internal_scale_pct=50`, `internal_scale_pct=100` (native), `visibility_mode=off`,
    `post_enabled=false` → `post 0/9` (NO_POST).
- **Соответствие пресетам и minor-наборам.** Бенчмарк T-137 не нажимает кнопки
  пресетов в UI, а пишет полный `settings_graphics.json` (`preset=custom`,
  `base_preset=performance`) и 23 поля `settings`; приложение нормализует снимок и
  в `mt_app: OK` подтверждает фактический пресет (`reported`): для всех Performance-
  конфигураций `gfx_preset=performance, gfx_custom=0, gfx_scale=25, gfx_passes=5,
  gfx_effects=0`, для Competitive — `gfx_preset=competitive, gfx_base=competitive,
  gfx_custom=0, gfx_scale=30, gfx_passes=7, gfx_effects=5` (маски битов: 5 = optics|grade,
  7 = optics|vtx|grade, 5 = AGC|vignette; счётчик `post 5/9`). Поле `minor_bundle`
  в плане для Competitive указано `medium` (13 минорных полей OSD/HUD/камеры — как у
  Performance), а сильные поля переопределены до пресета Competitive; поэтому в CSV
  бенчмарка `minor_bundle=medium`, но фактически применённый пресет подтверждён
  `reported.gfx_preset=competitive`. Окно/разрешение — независимые поля (PO), поэтому
  они перебираются отдельно от пресета.
- **Протокол:** для каждого сценария (`stage4` — race_ring/5", `stage4-bando` —
  bando/3" cinewhoop, `snr` — race_ring/5" с ручным SNR) отдельная сессия:
  `--frames 140 --repeats 3 --warmup 1 --vsync 0`, VSync принудительно 0, одинаковые
  длительность/повторы/прогрев, последовательный запуск на одном стенде. Одна
  конфигурация = 1 прогревочный (только в начале сессии) + 3 измеренных прогона;
  всего 40 запусков × 3 сценария = **120 реальных запусков** `mt_app` (39 измеренных
  на сценарий). Число повторов 3 и прогрев 1 — требование T-122; не все 345
  конфигураций плана `full` запускались сознательно: 13 конфигураций покрывают все
  4 разрешения PO, оба пресета, окно/borderless/fullscreen и ключевые рычаги
  (масштаб/visibility/постобработка), а полный перебор качества/CRT/SSAA — предмет
  T-124. `coverage_missing` плана: `internal_scale_pct=125`, `quality=low/high`,
  `post_optics=false`, `post_grade=false`, `visibility_mode=contrast`, `fx_crt=true`.
- **Команды (из корня репозитория, комплект `output/t137-benchmark`):**
  ```powershell
  output\t137-benchmark\python\python.exe output\t137-benchmark\mt_gfx_bench.py `
    --exe output\t137-benchmark\mt_app.exe --data-dir output\t137-benchmark\data `
    --plan-file output\t122-acceptance\plan-t122-acceptance.json `
    --scenario <stage4|stage4-bando|snr> --frames 140 --repeats 3 --warmup 1 `
    --out-dir output\t122-acceptance\logs --session-id <t122-...-clean> `
    --commit 11531e6 --timeout 300
  ```
  Сессии: `t122-stage4-clean`, `t122-stage4-bando-clean`, `t122-snr-clean`
  (сырые логи, `runs.csv/jsonl`, `raw/*.txt`, `configs/*` — в
  `output/t122-acceptance/logs/`, вне git). Сводка — `output/t122-acceptance/summary-clean.csv`.
- **Контроль фона (важно, честно).** На стенде обнаружено сильное влияние фонового
  окна хоста: при видимом (не свёрнутом) окне MultiTool его Electron-рендерер
  постоянно занимал ~0,8–1,5 ядра CPU; на лёгких кадрах это давало ~2× падение
  (например, `stage4-bando`, Performance 1280×720 `window`: 83,5 FPS в чистой сессии
  против 39,9–41,7 FPS в шумных; 1920×1080 `borderless`: 73,5 против 46–48 FPS).
  Контрольный зонд при свёрнутом MultiTool вернул 83,2 / 59,2 / 36,7 / 72,9 FPS для
  720p/900p/1080p window/1080p borderless. Поэтому **все три основные сессии `*-clean`
  выполнены при свёрнутом окне MultiTool** (окно восстановлено после прогона); шумные
  сессии (`t122-*-acceptance`, `-r2`, зонды) сохранены отдельно как evidence и в
  таблицы ниже не входят. GPU-температура/частоты на стенде недоступны (старый драйвер
  21.21.13.4201, `nvidia-smi` 581.57 падает); по разбросу повторов (обычно ≤0,3 мс
  mean, ≤0,5 FPS) признаков нагрева/дрейфа не видно.
- **Стартовые спайки.** В `borderless`/`fullscreen` на кадре 5 фиксируется один
  `PROFILE_STALL` длительностью 243–336 мс (у `window` — без >250 мс, max ~90–106 мс).
  Из-за этого `stable=false` (критерий T-137: нет `stalls_250ms`) во всех 3 повторах
  `P1080B`, `P1080F`, `C1080B`; этот же спайк формирует `p99` 70–92 мс и `max`.
  В таблицах он не скрывается.

### 15.2 Performance preset (медиана 3 повторов, 140 кадров, VSync 0)

`FPS` = `1000/mean_ms` из `mt_app: PROFILE` (средний FPS); `DC/tris` и `vram_kb` — из
`mt_app: OK`; `vram_kb` — оценка внутреннего RT по масштабу (563/642/879/1266/5063/20250 КБ),
общий `asset_vram` = 12 009 472 Б (~11,45 МиБ) во всех прогонах.

| Сценарий | Режим / разрешение | FPS | mean_ms | median_ms | p95_ms | p99_ms | max_ms | DC / tris | vram_kb |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| stage4 (race_ring) | 1280×720 window | **85,70** | 11,67 | 11,26 | **14,65** | 60,05 | 89,2 | 40 / 2004 | 563 |
| stage4 | 1366×768 window | 76,80 | 13,02 | 12,60 | 18,23 | 65,15 | 91,4 | 41 / 2012 | 642 |
| stage4 | 1600×900 window | 58,42 | 17,12 | 16,36 | 21,86 | 72,92 | 88,8 | 40 / 2004 | 879 |
| stage4 | 1920×1080 window | 36,78 | 27,19 | 27,85 | 36,61 | 86,10 | 97,2 | 40 / 2004 | 1266 |
| stage4 | 1920×1080 borderless | **73,80** | 13,55 | 9,40 | **16,66** | 92,06 | 332,6 | 40 / 2004 | 1266 |
| stage4 | 1920×1080 fullscreen | 73,68 | 13,57 | 9,41 | 16,68 | 90,86 | 332,4 | 40 / 2004 | 1266 |
| stage4-bando | 1280×720 window | **83,46** | 11,98 | 11,61 | **14,50** | 48,55 | 90,6 | 40 / 1996 | 563 |
| stage4-bando | 1366×768 window | 75,29 | 13,28 | 13,52 | **16,59** | 50,90 | 89,3 | 41 / 2004 | 642 |
| stage4-bando | 1600×900 window | 59,18 | 16,90 | 16,36 | 21,11 | 61,04 | 89,6 | 40 / 1996 | 879 |
| stage4-bando | 1920×1080 window | 36,68 | 27,26 | 28,59 | 37,50 | 81,06 | 91,8 | 40 / 1996 | 1266 |
| stage4-bando | 1920×1080 borderless | **73,55** | 13,60 | 9,58 | **16,67** | 90,01 | 336,6 | 40 / 1996 | 1266 |
| stage4-bando | 1920×1080 fullscreen | 73,31 | 13,64 | 9,60 | 16,75 | 83,64 | 333,8 | 40 / 1996 | 1266 |
| snr (race_ring, полёт) | 1280×720 window | **86,46** | 11,57 | 11,43 | **14,10** | 59,79 | 88,8 | 29 / 6776 | 563 |
| snr | 1366×768 window | 77,80 | 12,85 | 12,68 | **15,95** | 62,81 | 88,9 | 29 / 6776 | 642 |
| snr | 1600×900 window | 59,30 | 16,86 | 16,46 | 18,42 | 73,01 | 89,0 | 29 / 6776 | 879 |
| snr | 1920×1080 window | 37,52 | 26,65 | 27,73 | 36,61 | 90,89 | 105,8 | 29 / 6776 | 1266 |
| snr | 1920×1080 borderless | **76,69** | 13,04 | 9,26 | 17,44 | 85,68 | 275,5 | 29 / 6776 | 1266 |
| snr | 1920×1080 fullscreen | 76,30 | 13,11 | 9,25 | **16,22** | 82,39 | 297,2 | 29 / 6776 | 1266 |

Жирным отмечены случаи, где одновременно `FPS ≥ 60` и `p95 ≤ 16,7 мс` (по медиане
3 повторов); у `borderless`/`fullscreen` при этом `stable=false` из-за стартового
спайка на кадре 5 (см. §15.1). `fullscreen` дополнительно проверен отдельно: по
скорости он совпадает с `borderless` в пределах 0,04–0,15 мс mean, а кадр пиксельно
идентичен (§15.5).

### 15.3 Competitive preset и ключевые настройки (1920×1080, если не указано)

| Сценарий | Конфигурация | FPS | mean_ms | median_ms | p95_ms | p99_ms | max_ms | DC / tris | vram_kb |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| stage4 | Competitive 1280×720 window | 83,94 | 11,91 | 11,01 | 16,23 | 59,48 | 88,7 | 40 / 2004 | 810 |
| stage4 | Competitive 1920×1080 window | 35,94 | 27,83 | 29,15 | 39,89 | 85,12 | 97,3 | 40 / 2004 | 1823 |
| stage4 | Competitive 1920×1080 borderless | 69,42 | 14,41 | 10,27 | 23,14 | 74,10 | 283,0 | 40 / 2004 | 1823 |
| stage4 | Performance, scale 50 %, window | 31,78 | 31,46 | 33,38 | 39,20 | 92,20 | 100,0 | 40 / 2004 | 5063 |
| stage4 | Performance, scale 100 % (native), window | 23,13 | 43,23 | 53,47 | 55,76 | 85,60 | 91,4 | 40 / 2004 | 20250 |
| stage4 | Performance, visibility off, window | 37,33 | 26,79 | 27,27 | 36,09 | 84,04 | 97,1 | 40 / 2004 | 1266 |
| stage4 | Performance, `post 0/9`, window | 38,34 | 26,08 | 26,32 | 35,23 | 84,77 | 97,1 | 40 / 2004 | 1266 |
| stage4-bando | Competitive 1280×720 window | 82,06 | 12,19 | 11,59 | 16,66 | 46,19 | 89,9 | 40 / 1996 | 810 |
| stage4-bando | Competitive 1920×1080 window | 36,10 | 27,70 | 27,69 | 42,64 | 85,35 | 90,7 | 40 / 1996 | 1823 |
| stage4-bando | Competitive 1920×1080 borderless | 70,61 | 14,16 | 10,75 | 20,54 | 72,50 | 283,4 | 40 / 1996 | 1823 |
| stage4-bando | Performance, scale 50 %, window | 32,94 | 30,36 | 33,44 | 35,87 | 78,67 | 90,3 | 40 / 1996 | 5063 |
| stage4-bando | Performance, scale 100 %, window | 25,63 | 39,02 | 38,54 | 53,74 | 79,67 | 85,3 | 40 / 1996 | 20250 |
| stage4-bando | Performance, visibility off, window | 37,07 | 26,98 | 28,02 | 36,88 | 76,92 | 87,9 | 40 / 1996 | 1266 |
| stage4-bando | Performance, `post 0/9`, window | 37,77 | 26,47 | 27,15 | 36,09 | 81,42 | 87,0 | 40 / 1996 | 1266 |
| snr | Competitive 1280×720 window | 83,58 | 11,96 | 11,13 | 14,85 | 59,95 | 88,4 | 31 / 6780 | 810 |
| snr | Competitive 1920×1080 window | 35,98 | 27,79 | 27,48 | 40,11 | 87,30 | 97,0 | 31 / 6780 | 1823 |
| snr | Competitive 1920×1080 borderless | 71,01 | 14,08 | 10,50 | 21,63 | 70,40 | 335,5 | 31 / 6780 | 1823 |
| snr | Performance, scale 50 %, window | 30,49 | 32,79 | 33,53 | 35,84 | 90,12 | 99,9 | 29 / 6776 | 5063 |
| snr | Performance, scale 100 %, window | 20,24 | 49,41 | 53,67 | 55,74 | 85,95 | 100,1 | 29 / 6776 | 20250 |
| snr | Performance, visibility off, window | 38,10 | 26,25 | 27,05 | 36,06 | 89,93 | 97,2 | 29 / 6776 | 1266 |
| snr | Performance, `post 0/9`, window | 39,70 | 25,19 | 22,22 | 35,24 | 84,68 | 97,1 | 28 / 6774 | 1266 |

Все прогоны: `status=ok`, `nan=0`, `crashes=0`, `respawns=0`, `fc_armed=1`,
`width/height/window_drawable/gfx_res` совпадают с конфигурацией, `gfx_window_mode`
и `gfx_visibility` — с запрошенными.

### 15.4 Выводы по цели 60+ FPS / p95 ≤ 16,7 мс и сравнение с исходными данными

> **Оговорка (дополнение 2026-12-30):** все числа ниже получены **без доп. питания PCIe**
> и на сборке `11531e6` — они **исторические** и не должны использоваться как актуальная
> оценка производительности. Актуальные powered-результаты — §15.8.

**Честный итог (исторические данные без доп. питания): цель «60+ FPS и p95 ≤ 16,7 мс»
на GeForce 9600 GT по всем 4 разрешениям PO не достигнута.** Достижимые точки:

- **1280×720, Performance, window** — цель выполнена во всех трёх сценариях:
  85,7 / 83,5 / 86,5 FPS, p95 14,65 / 14,50 / 14,10 мс.
- **1280×720, Competitive, window** — средний FPS 60+ (83,9 / 82,1 / 83,6), p95
  16,23 / 16,66 / 14,85 мс — на границе порога (в bando 16,66).
- **1366×768, Performance, window** — средний FPS 60+ (76,8 / 75,3 / 77,8), но p95
  18,23 (stage4 — выше 16,7) / 16,59 (bando) / 15,95 (snr): по p95 цель выполнена
  не во всех сценариях.
- **1600×900, Performance, window** — 58,4 / 59,2 / 59,3 FPS: средний FPS ниже 60
  (недобор ~1–2 FPS), p95 21,9 / 21,1 / 18,4 мс — цель не выполнена.
- **1920×1080, Performance, window** — 36,8 / 36,7 / 37,5 FPS, p95 36,6 / 37,5 /
  36,6 мс — цель не выполнена (present-налог окна ~13,6 мс mean).
- **1920×1080, Performance, borderless/fullscreen** — средний FPS 60+ (73,6–76,7),
  но p95 на границе: 16,66–16,75 мс (stage4/bando; bando fullscreen 16,75 > 16,7),
  17,44 мс (snr borderless > 16,7), 16,22 мс (snr fullscreen). Дополнительно
  `stable=false`: на кадре 5 есть стартовый спайк >250 мс (max 243–336 мс, p99
  70–92 мс), поэтому «стабильные 60+ по p95 с запасом» **не заявляются**.
- **1920×1080, Competitive, borderless** — средний FPS 60+ (69,4 / 70,6 / 71,0),
  но p95 23,1 / 20,5 / 21,6 мс > 16,7 — цель по p95 не выполнена.

**Сравнение с исходными данными PO (15 vs 19–20 FPS) — новые факты против исторических.**
- Исходные данные PO (15 FPS в Betaflight и 19–20 FPS в cleanroom, native 1080p)
  относятся к состоянию до оптимизаций T-114…T-121 и к удалённому cleanroom
  (T-213/ADR-045); это **исторические** числа, не замеры этой сессии.
- **Новые факты T-122 (Betaflight, чистые сессии):** Performance 25 % на 1920×1080
  `borderless`/`fullscreen` — 73,6–76,7 FPS по среднему (в 4,9–5,1 раза выше 15 FPS
  и в 3,6–3,8 раза выше 19–20 FPS), 1920×1080 `window` — 36,7–37,5 FPS (2,4–2,5×);
  native 100 % (`scale=100`, Performance-пост, window) — 20,2–25,6 FPS (20,2 FPS в
  snr-полёте, 23,1/25,6 в циклах с меню/паузой; сопоставимо с 19–20, но сценарии и
  доля дешёвых кадров меню различаются). Все числа T-122 — из `runs.csv` чистых
  сессий, не экстраполяция.
- **Предыдущие perf-замеры (исторические, другие сборки/условия):** T-089 native
  1080p ~10,3–10,5 FPS (cleanroom/BF), прототип 25 % race_ring 94,7 / bando 74,2 FPS;
  T-116 `snr` 25 % borderless mean 15,66 мс (63,5 FPS), p95 21,7 мс; T-118 `snr`
  25 % borderless 65,6–66,4 FPS, p95 20,8–21,4 мс, `stage4-bando` 54,6 FPS; T-120
  25 % race_ring ~40,9 FPS / bando ~34 FPS (window, 140/200 кадров). Текущие числа
  T-122 (например, `snr` 25 % borderless 76,69 FPS, mean 13,04 мс, p95 17,44;
  `stage4-bando` 73,55 FPS, mean 13,60, p95 16,67) лучше исторических, но это новые
  факты обновлённой Betaflight-сборки/стенда, а не пересчёт старых прогонов; причины
  прироста (T-121 и др.) в этой сессии по отдельности не изолировались.

**Влияние ключевых настроек (новые факты, 1920×1080 window / borderless, mean_ms):**
- `window → borderless/fullscreen` при Performance 25 %: **−13,64 мс** (stage4
  27,19→13,55), **−13,66 мс** (bando 27,26→13,60), **−13,61 мс** (snr 26,65→13,04);
  FPS ×2,0–2,1. Это подтверждает present-налог окна ~13,6 мс на 9600 GT (T-089
  оценивал ~9–13 мс) и оправдывает рекомендацию borderless/fullscreen для 1080p.
- `internal_scale` 25→50→100 % (window): mean_ms 27,19→31,46→43,23 (stage4),
  27,26→30,36→39,02 (bando), 26,65→32,79→49,41 (snr); FPS 36,8→31,8→23,1 /
  36,7→32,9→25,6 / 37,5→30,5→20,2.
- `visibility off` против `contrast_presharp` (window): −0,40 мс (stage4),
  −0,28 мс (bando), −0,40 мс (snr); FPS +0,4…+0,6. Стоимость prep мала (~0,3–0,4 мс
  mean на 1080p), что согласуется с T-116.
- `post 0/9` (NO_POST) против `post 2/9` (window): −1,11 мс (stage4), −0,79 мс
  (bando), −1,46 мс (snr); FPS +1,1…+2,2. Экономия меньше, чем у смены режима окна:
  на 1080p доминируют present/композит и остальные проходы.
- `Competitive` (scale 30, `post 5/9`, AGC+vignette) против `Performance`
  (scale 25, `post 2/9`): mean_ms borderless 14,41 против 13,55 (stage4),
  14,16 против 13,60 (bando), 14,08 против 13,04 (snr); p95 borderless 23,1 / 20,5 /
  21,6 против 16,7 / 16,7 / 17,4; mean_ms window 27,83 против 27,19, 27,70 против
  27,26, 27,79 против 26,65; FPS 720p window 83,9 против 85,7 (stage4), 82,1 против
  83,5 (bando), 83,6 против 86,5 (snr). Competitive на 9600 GT 1080p даёт 60+ по
  среднему только в borderless/fullscreen и не проходит p95 ≤ 16,7.

### 15.5 Визуальная приёмка, скриншоты и SSIM

- **Реальные скриншоты `mt_app --screenshot`** (RGB8 PNG, окно+GL) сняты для
  всех 4 разрешений PO: полёт `snr` кадр 100 (Performance 25 %, OSD readable/HUD,
  лента сверху, стик-индикаторы, подсказки клавиш), экран SETTINGS кадр 40 и MAIN
  кадр 5 — по 4 разрешения; дополнительно 1920×1080 window/borderless/fullscreen,
  Competitive 1920×1080 window/borderless и native 100 % 1920×1080 (для SSIM).
  Сырые PNG — `output/t122-acceptance/screenshots/*.png` (вне git, SHA-256/размеры
  в `output/t122-acceptance/screenshot-stats.json` и `docs-png-manifest.json`).
  В документацию добавлены lossless-пережатые (zlib 9, pixel-identical, проверено
  round-trip) выбранные PNG в `docs/perf/t122/`:
  `perf-1280x720-snr-f100.png`, `perf-1366x768-snr-f100.png`,
  `perf-1600x900-snr-f100.png`, `perf-1920x1080-snr-f100.png`,
  `competitive-1920x1080-snr-f100.png`, `settings-1366x768-f40.png`,
  `main-1366x768-f5.png` (всего 7 файлов, ~1,52 МБ).
- **Визуальная проверка:** на всех 4 разрешениях (1280×720, 1366×768, 1600×900,
  1920×1080) HUD/OSD читаемы, элементы не обрезаны и не наезжают друг на друга;
  MAIN и SETTINGS (включая панель пресетов, подсказки и предупреждение о GPU 9600 GT)
  полностью помещаются, прокрутка/строки не обрезаны. На 1920×1080 Performance 25 %
  картинка мягче native 100 % (ожидаемо для внутреннего масштаба 25 %), Competitive
  30 % с AGC/vignette даёт более тёмные углы/контраст; читаемость мира и OSD
  сохранена. Это визуальная проверка инженером по превью и реальным PNG; финальная
  субъективная оценка «нравится/приемлемо» остаётся за PO.
- **SSIM (`tools/mt_ssim.py`, канонические пороги 0,98 / 0,005 не менялись):**

  | Пара (1920×1080, кадр 100) | SSIM | outlier | Вывод |
  |---|---:|---:|---|
  | borderless повтор vs borderless | 1,000000 | 0,0000 | детерминизм |
  | window vs borderless | 1,000000 | 0,0000 | идентичный кадр |
  | borderless vs fullscreen | 1,000000 | 0,0000 | идентичный кадр |
  | Performance 25 % vs native 100 % | 0,978688 | 0,0925 | диагностика отличия масштаба (не порог приёмки) |
  | Performance 25 % vs Competitive 30 % | 0,922474 | 0,7454 | диагностика отличия пресетов (не порог приёмки) |

  SHA-256 PNG у `window`/`borderless`/`fullscreen` Performance 1920×1080 совпадает
  (`19f7d0fb…a35c`): режим представления не меняет пиксели кадра. Различия
  Performance/Competitive и 25 %/100 % — содержательные (масштаб/эффекты), поэтому
  SSIM ниже 0,98 для этих пар не является провалом; канонический SSIM-гейт
  `render_golden_test` пройден отдельно (§15.6).

### 15.6 Проверки и гейты (фактические результаты)

- `ctest --test-dir build\windows-clangcl -R "^(render_golden_test|mt_app_gl_smoke|mt_app_smoke)$" -j 1`
  (при свёрнутом окне MultiTool): **3/3 PASS** — `render_golden_test` 23,22 с
  (**569/569 проверок, 0 FAIL**; synthetic 9 камер mean SSIM 0,999479/min 0,999320,
  outlier 0,000052; race_ring 7 камер mean 0,997256/min 0,993841, outlier 0,004323;
  bando 7 камер mean 0,994861/min 0,989795, outlier 0,003542; пороги 0,98/0,005
  не ослаблены); `mt_app_gl_smoke` 89,69 с — **PASS (381 проверка)**, первый прогон
  на этот раз прошёл без нестабильного FAIL 8/373 по T-177; `mt_app_smoke` 8,32 с —
  PASS (headless, 118 проверок). Лог — `output/t122-acceptance/ctest-gates.log`.
- `python scripts\check_mojibake.py --root .` → OK (после правок — см. итоговый вывод
  задачи/acceptance-отчёт); `git diff --check` → PASS (чисто).
- Код/тесты/CMake/include/research/чужие доки/пользовательские JSON не менялись;
  `docs/STATUS.md` и `docs/ORCHESTRATOR_LOG.md` не правились (итоговая формулировка
  предложена оркестратору).

### 15.7 Ограничения и открытые вопросы

- **Фон/стенд не был полностью чистым по умолчанию:** видимое окно хоста MultiTool
  (~0,8–1,5 ядра Electron-рендерера) замедляло лёгкие кадры ~2×; чистые сессии
  выполнены при свёрнутом окне MultiTool. Для сравнимых замеров PO/QA нужен
  действительно чистый стенд (без видимых браузеров/тяжёлых приложений) или
  явный контроль фона; шумные прогоны сохранены в `output/t122-acceptance/logs/`.
- **Стартовый спайк >250 мс на кадре 5 в borderless/fullscreen** (243–336 мс,
  `stable=false`) — не устранён; причина (инициализация окна/шейдеров/загрузка уровня
  на первом кадре в безрамочном/полноэкранном режиме) требует отдельного
  расследования; он влияет на `max`/`p99` и формально не даёт `stable=true`.
- **GPU-телеметрия недоступна** на 9600 GT с драйвером 21.21.13.4201 (`nvidia-smi`
  581.57 не поддерживает карту/падает); нагрев/частоты инструментально не
  подтверждены, оценка — по малому разбросу повторов.
- **Неполная матрица:** 13 конфигураций на сценарий (не 345 плана `full`);
  не проверялись `scale=125` (True/SSAA), `quality=low/high`, раздельные
  `post_optics=false`/`post_grade=false`, `visibility=contrast` без presharp,
  `fx_crt=true` и minor-наборы `light`/`heavy` — это следующий этап (T-124) или
  отдельные задачи; для T-122 выбран ключевой набор, обоснование в §15.1.
- **`vram_kb`** в логах бенчмарка — не полная видеопамять, а оценка внутреннего RT
  по размеру/масштабу (563/642/879/1266/5063/20250 КБ); `asset_vram` ~12,0 МБ
  постоянен. Отдельного счётчика VRAM драйвера на 9600 GT получить не удалось.
- **Betaflight-only:** cleanroom удалён (T-213/ADR-045); сравнение с «19–20 FPS
  cleanroom» — только историческая ссылка.
- **1440p/2560×1440 и fullscreen с другим режимом монитора** не проверялись; в
  fullscreen фактический drawable равен режиму монитора (1920×1080).

### 15.8 Дополнение 2026-12-30: переприёмка с доп. питанием PCIe

#### 15.8.1 Стенд, сборка и методика

- **Стенд тот же:** Windows 10 Enterprise LTSC 10.0.19044 x64, AMD Ryzen 5 3600 (6C/12T),
  16 ГБ RAM, NVIDIA GeForce 9600 GT 1 ГБ (драйвер 21.21.13.4201), экран 1920×1080@60 Гц;
  **доп. питание PCIe подключено**.
- **Сборка:** `main` `1084f06a87ed3570bad987e03c0d0b80009939ea`;
  `output/t137-benchmark/mt_app.exe` SHA-256
  `1f123c9a8fff201307461e2234d25eceb0541234eb444ea143bfd1908628ae7c`, версия `0.1.0`.
- **План:** `output/t122-acceptance/plan-t122-acceptance-powered.json` — 13 конфигураций
  на сценарий: Performance с актуальными полями (post 3/18), Competitive с актуальными
  полями T-242/T-243 (post 14/18), scale 50/100, visibility off, post 0/18; 4 разрешения
  PO; window/borderless/fullscreen.
- **Протокол:** 3 сессии `t122-stage4-powered` (`stage4`, race_ring/5"), `t122-stage4-bando-powered`
  (`stage4-bando`, bando/3" cinewhoop), `t122-snr-powered` (`snr`, race_ring/5" с ручным SNR)
  в `output/t122-acceptance/logs/`; каждая — 140 кадров, `--repeats 3 --warmup 1`, VSync 0,
  40 запусков (1 прогрев + 39 измеренных), всего **120 реальных запусков** (117 измеренных
  + 3 прогрева).
- **Контроль:** все 120 `status=ok`, `stable=true` (40/40 в каждой сессии); `nan=0`,
  `crashes=0`, `respawns=0`; `width/height/window_drawable/gfx_res` и
  `gfx_window_mode/gfx_visibility` соответствуют конфигурации; в каждой сессии max stalls:
  `stalls_50ms<=2`, `stalls_100ms<=1`, `stalls_250ms=0`; max `max_ms` до 182,5 (bando),
  117,0 (snr), 104,5 (stage4).
- **Пресеты:** Performance = `gfx_preset=performance` (`gfx_custom=0`, post 3/18);
  Competitive = `gfx_preset=competitive` (`gfx_custom=0`, post 14/18); кастомные точки
  scale/visibility/post — `custom=1` с `base_preset=performance`.
- `fullscreen`/`borderless` дают отдельные стартовые спайки на кадре 5 (медианный p99 до
  62,51 мс; в одном прогоне p99 83,82 мс, max до 182,5 мс), но `p95` и `stable=true`
  выполнены; `vram_kb` — оценка внутреннего RT по масштабу (563/642/879/1266/5063/20250 КБ),
  `asset_vram` = 12 009 472 Б (~11,45 МиБ) во всех прогонах.

#### 15.8.2 Performance preset (powered, медиана 3 повторов, 140 кадров, VSync 0)

| Сценарий | Режим / разрешение | FPS | mean_ms | median_ms | p95_ms | p99_ms | max_ms | DC / tris | vram_kb |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| stage4 (race_ring) | 1280×720 window | **457,04** | 2,19 | 1,90 | 2,86 | 10,15 | 41,2 | 40 / 2004 | 563 |
| stage4 | 1366×768 window | 429,55 | 2,33 | 1,93 | 3,30 | 10,47 | 40,9 | 41 / 2012 | 642 |
| stage4 | 1600×900 window | 351,25 | 2,85 | 2,25 | 4,20 | 11,27 | 41,8 | 40 / 2004 | 879 |
| stage4 | 1920×1080 window | 262,26 | 3,81 | 3,09 | 6,64 | 12,75 | 46,4 | 40 / 2004 | 1266 |
| stage4 | 1920×1080 borderless | 339,67 | 2,94 | 1,97 | 4,04 | 49,99 | 85,5 | 40 / 2004 | 1266 |
| stage4 | 1920×1080 fullscreen | 331,79 | 3,01 | 1,92 | 3,50 | 62,51 | 88,5 | 40 / 2004 | 1266 |
| stage4-bando | 1280×720 window | 411,69 | 2,43 | 2,49 | 2,98 | 9,00 | 40,4 | 40 / 1996 | 563 |
| stage4-bando | 1366×768 window | 393,08 | 2,54 | 2,51 | 3,04 | 8,07 | 40,7 | 41 / 2004 | 642 |
| stage4-bando | 1600×900 window | 346,62 | 2,88 | 2,59 | 4,11 | 10,08 | 40,6 | 40 / 1996 | 879 |
| stage4-bando | 1920×1080 window | 265,75 | 3,76 | 3,06 | 6,82 | 11,12 | 43,6 | 40 / 1996 | 1266 |
| stage4-bando | 1920×1080 borderless | 313,58 | 3,19 | 2,42 | 3,26 | 46,08 | 87,0 | 40 / 1996 | 1266 |
| stage4-bando | 1920×1080 fullscreen | 306,56 | 3,26 | 2,48 | 3,48 | 48,20 | 106,8 | 40 / 1996 | 1266 |
| snr (race_ring, полёт) | 1280×720 window | 462,96 | 2,16 | 1,91 | 2,90 | 10,96 | 41,0 | 30 / 6778 | 563 |
| snr | 1366×768 window | 434,59 | 2,30 | 1,91 | 3,18 | 11,25 | 41,1 | 30 / 6778 | 642 |
| snr | 1600×900 window | 357,65 | 2,80 | 2,23 | 3,99 | 10,70 | 42,0 | 30 / 6778 | 879 |
| snr | 1920×1080 window | 271,52 | 3,68 | 3,02 | 5,69 | 11,62 | 46,3 | 30 / 6778 | 1266 |
| snr | 1920×1080 borderless | 360,49 | 2,77 | 1,58 | 3,61 | 46,91 | 83,3 | 30 / 6778 | 1266 |
| snr | 1920×1080 fullscreen | 339,21 | 2,95 | 1,39 | 3,65 | 48,35 | 112,9 | 30 / 6778 | 1266 |

#### 15.8.3 Competitive preset и ключевые настройки (powered, 1920×1080 если не указано)

| Сценарий | Конфигурация | FPS | mean_ms | median_ms | p95_ms | p99_ms | max_ms | DC / tris | vram_kb |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| stage4 | Competitive 1280×720 window | 403,06 | 2,48 | 2,13 | 3,83 | 9,96 | 40,0 | 40 / 2004 | 810 |
| stage4 | Competitive 1920×1080 window | 206,23 | 4,85 | 4,04 | 11,36 | 11,81 | 47,4 | 40 / 2004 | 1823 |
| stage4 | Competitive 1920×1080 borderless | 275,94 | 3,62 | 2,93 | 3,94 | 45,58 | 80,4 | 40 / 2004 | 1823 |
| stage4 | Performance, scale 50 %, window | 242,60 | 4,12 | 3,48 | 8,01 | 12,73 | 45,9 | 40 / 2004 | 5063 |
| stage4 | Performance, scale 100 % (native), window | 213,45 | 4,68 | 4,00 | 10,86 | 12,09 | 46,2 | 40 / 2004 | 20250 |
| stage4 | Performance, visibility off, window | 267,38 | 3,74 | 3,09 | 6,67 | 12,18 | 46,4 | 40 / 2004 | 1266 |
| stage4 | Performance, `post 0/18`, window | 281,29 | 3,56 | 2,66 | 6,60 | 11,85 | 45,5 | 40 / 2004 | 1266 |
| stage4-bando | Competitive 1280×720 window | 404,69 | 2,47 | 2,52 | 2,87 | 8,00 | 40,6 | 40 / 1996 | 810 |
| stage4-bando | Competitive 1920×1080 window | 213,81 | 4,68 | 3,90 | 11,38 | 11,99 | 45,0 | 40 / 1996 | 1823 |
| stage4-bando | Competitive 1920×1080 borderless | 295,51 | 3,38 | 2,79 | 3,96 | 47,52 | 81,9 | 40 / 1996 | 1823 |
| stage4-bando | Performance, scale 50 %, window | 245,76 | 4,07 | 3,22 | 8,03 | 11,90 | 47,4 | 40 / 1996 | 5063 |
| stage4-bando | Performance, scale 100 %, window | 221,63 | 4,51 | 3,49 | 10,62 | 14,67 | 46,1 | 40 / 1996 | 20250 |
| stage4-bando | Performance, visibility off, window | 267,02 | 3,75 | 2,97 | 6,83 | 10,75 | 48,0 | 40 / 1996 | 1266 |
| stage4-bando | Performance, `post 0/18`, window | 284,01 | 3,52 | 2,66 | 6,69 | 12,23 | 48,9 | 40 / 1996 | 1266 |
| snr | Competitive 1280×720 window | 372,58 | 2,68 | 2,17 | 4,05 | 10,35 | 40,3 | 31 / 6780 | 810 |
| snr | Competitive 1920×1080 window | 192,27 | 5,20 | 4,56 | 11,44 | 12,93 | 45,6 | 31 / 6780 | 1823 |
| snr | Competitive 1920×1080 borderless | 250,75 | 3,99 | 2,96 | 4,11 | 48,36 | 77,9 | 31 / 6780 | 1823 |
| snr | Performance, scale 50 %, window | 240,79 | 4,15 | 3,44 | 8,00 | 13,83 | 44,1 | 30 / 6778 | 5063 |
| snr | Performance, scale 100 % (native), window | 201,33 | 4,97 | 4,33 | 10,97 | 13,78 | 44,7 | 29 / 6776 | 20250 |
| snr | Performance, visibility off, window | 276,63 | 3,62 | 3,04 | 5,40 | 11,94 | 47,0 | 29 / 6776 | 1266 |
| snr | Performance, `post 0/18`, window | 302,02 | 3,31 | 2,57 | 5,88 | 13,39 | 45,2 | 28 / 6774 | 1266 |

Все 39 точек (13 конфигураций × 3 сценария) одновременно `FPS ≥ 60` и `p95 ≤ 16,7 мс`:
минимальный медианный FPS — **192,27** (snr, Competitive 1920×1080 window), максимальный
медианный p95 — **11,44 мс** (там же). Жирным выделен только максимум Performance; в
borderless/fullscreen остаются стартовые спайки (медианный p99 до 62,51 мс, в одном прогоне
83,82 мс; max до 182,5 мс), но p95 и `stable`-критерий выполнены.

#### 15.8.4 Сравнение питания: два full-прогона T-137 на одной сборке

План `full`: 240 конфигураций × 3 повтора = 721 запуск (1 прогрев + 720 измеренных),
140 кадров, VSync 0; одинаковые metadata host/GPU/CPU/display/build (exe `1f123c9a…`,
commit `1084f06a…`, version `0.1.0`).

| Прогон (`output/t137-benchmark/logs/`) | Условие | Статусы | Stable | Медиана FPS (240 конф.) | Медиана p95 |
|---|---|---|---:|---:|---:|
| `20261230-045012-616` | без доп. питания (11:50–12:38 local) | 721/721 ok | 595 / 126 нестаб. | 59,6 | 23,54 мс |
| `20261230-093708-714` | с доп. питанием (16:37–16:54 local) | 721/721 ok | 721/721 | **346,5** | **3,92 мс** |

Рост по конфигурациям: медиана **×6,32**, диапазон **×2,81…×10,43**; все 240 конфигураций
быстрее с питанием. По разрешению/режиму (медиана FPS без→с, p95 мс без→с):

| Разрешение / режим | FPS без → с | p95 без → с |
|---|---|---|
| 1280×720 window | 76,2 → 422,8 | 17,9 → 2,7 |
| 1280×720 borderless | 76,3 → 423,3 | 17,8 → 2,8 |
| 1280×720 fullscreen | 102,1 → 349,3 | 15,4 → 4,2 |
| 1366×768 window | 68,9 → 400,9 | 20,0 → 3,1 |
| 1366×768 borderless | 69,0 → 406,7 | 19,8 → 2,9 |
| 1366×768 fullscreen | 92,4 → 347,2 | 17,1 → 4,8 |
| 1600×900 window | 52,3 → 353,0 | 26,2 → 4,3 |
| 1600×900 borderless | 52,5 → 363,4 | 25,9 → 3,9 |
| 1600×900 fullscreen | 77,7 → 340,1 | 22,5 → 4,2 |
| 1920×1080 window | 34,9 → 269,8 | 40,1 → 6,8 |
| 1920×1080 borderless | 64,3 → 329,6 | 18,3 → 3,3 |
| 1920×1080 fullscreen | 63,4 → 334,5 | 18,3 → 3,3 |

#### 15.8.5 Вывод и ограничения

- **Цель 60+ FPS / p95 ≤ 16,7 мс выполнена** во всех 13 конфигурациях и всех 3 сценариях
  (39/39 точек): минимальный медианный FPS 192,27, максимальный медианный p95 11,44 мс;
  все 117 измеренных powered-запусков `status=ok` и `stable=true`.
- **Старые таблицы §15.2–15.4 историчны:** предыдущая приёмка T-122 (29.12, сборка
  `11531e6`, exe `b5dc9830…`) получена на 9600 GT без доп. питания. Например,
  stage4-bando Performance 1280×720 — 83,5 FPS / p95 14,5 мс, 1600×900 — 59,2 / 21,1,
  1080p window — 36,7 / 37,5, 1080p borderless — 73,6 / 16,7; powered — 411,7 / 3,0,
  346,6 / 4,1, 265,7 / 6,8, 313,6 / 3,3.
- **Оговорка о сравнении:** старый и новый замеры отличаются также версией кода/полей
  поста (2/9 → 3/18, 5/9 → 14/18), поэтому точное сравнение «только питания» — это
  full-прогоны 045012 vs 093708 на одном exe; сравнение старых clean-точек с powered —
  ориентировочное.
- **Ограничения:** визуальные скриншоты/SSIM в этом дополнении не переснимались (см.
  §15.5, данные 29.12); матрица та же (13 конфигураций, `coverage_missing` тот же);
  GPU-телеметрия недоступна; финальная субъективная оценка и закрытие T-122 — за PO.

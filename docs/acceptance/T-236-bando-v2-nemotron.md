# T-236 / T-008 — приёмка уровня `bando_v2` (независимая QA)

**Дата:** 2027-01-01. **Роль:** QA / Module Owner приёмки T-236 (субагент оркестратора ветки `nemotron-new-levels`).
**Ветка задачи:** `task/T-008-nemotron-new-levels-qa` (worktree `C:\Temp\fpv-nl-wt-T008`).
**Проверяемый срез:** `nemotron-new-levels` HEAD `de5b2a7` (включает T-007 `bcc831a` + `1271545`, T-006b `9389131`, T-006a `757c66f`).
**Итоговый вердикт:** **PASS WITH FINDINGS** (BLOCKER 0; MAJOR 1 — F-001 fixed-verified в T-008a; MINOR 2; INFO 4).

## 1. Окружение и методика

- **Desktop-сборка:** `C:\Temp\fpv-nemotron-levels\build\windows-clangcl` (Windows, clang-cl 23.1.3, CMake 4.5, ninja; `mt_app.exe`, `mt_ref_render.exe`, `mtbake.exe` собраны из `de5b2a7`).
- **WASM-сборка:** `C:\Temp\fpv-nemotron-levels\build\wasm-release` (Emscripten 7.0.5, Node 24, web-bundle 49 файлов, 67 003 696 Б).
- **Браузер:** установленный Chrome (`C:/Program Files/Google/Chrome/Application/chrome.exe`), headless, SwiftShader.
- **Python 3.12.4** (numpy 2.5.5; PIL отсутствует — метрики PNG считались собственным декодером).
- Гейты запускались в родительском worktree оркестратора `C:\Temp\fpv-nemotron-levels` (код совпадает с `de5b2a7`); QA-артефакты (кадры, скриншоты, e2e-evidence, логи) сложены в `C:\Temp\fpv-nl-wt-T008\build\` и **не коммитятся**.
- Визуальный просмотр: кадры 16 ракурсов, web-скриншоты и desktop GL-кадры просмотрены напрямую (модель с vision); дополнительно посчитаны объективные метрики (яркость/цвет/доля тёмных/уникальные цвета/высокочастотная энергия/неоновые пиксели).

## 2. Чек-лист «пункт → команда → результат → доказательство»

| # | Пункт | Команда | Результат | Доказательство |
|---|---|---|---|---|
| 1 | Полный default ctest desktop (вкл. slow), прогон 1 (параллельно с WASM ctest и рендерами) | `ctest --test-dir build/windows-clangcl --output-on-failure -j 4` | **102/103 PASS**, FAIL `#91 mt_app_gl_smoke` (11/394, 81.98 с), 315.18 с, exit 8 | `build/qa_logs/ctest_desktop_full.log` |
| 1a | Повтор `mt_app_gl_smoke` изолированно (без нагрузки) | `ctest --test-dir build/windows-clangcl -R "^mt_app_gl_smoke$"` | **1/1 PASS**, 62.95 с, exit 0 | `build/qa_logs/ctest_desktop_gl_smoke_rerun.log` |
| 1b | Полный default ctest desktop, прогон 2 (один, без параллельных нагрузок) | `ctest --test-dir build/windows-clangcl --output-on-failure -j 4` | **103/103 PASS**, 268.21 с, exit 0 | `build/qa_logs/ctest_desktop_full_run2.log` |
| 2 | Полный default ctest WASM (вкл. slow) | `ctest --test-dir build/wasm-release --output-on-failure -j 4` | **82/82 PASS**, 160.63 с, exit 0 | `build/qa_logs_wasm/ctest_wasm_full.log` |
| 3 | Браузерная e2e (Chrome headless) | `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle --out build/qa_browser_e2e` | **102/102 PASS**, 106.4 с, exit 0 | `build/qa_browser_e2e/result.json`, `*.png`, `build/qa_logs/browser_e2e.log` |
| 4 | Паритет рендера desktop↔web | `node tests/e2e/level_parity.js --bundle build/wasm-release/web-bundle --out build/qa_level_parity` | **PASS 24/24**, 4.6 с, exit 0 (только `race_ring` + `bando`) | `build/qa_level_parity/result.json`, `build/qa_logs/level_parity.log` |
| 5 | Графическая e2e WASM | `node tests/e2e/web_graphics_e2e.js --bundle build/wasm-release/web-bundle --out build/qa_web_graphics` | **PASS 146/146**, 48.4 с, exit 0 (только `race_ring`) | `build/qa_web_graphics/result.json`, `build/qa_logs/web_graphics_e2e.log` |
| 6 | Web-бандл и бюджеты | `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle --require-levels race_ring,bando,bando_v2` | **OK** checks=447, files=49, bytes=67 003 696 (63.90 MiB), levels=3, safe, core_webgl1=True, ext=[]; wasm memory 64/256 МиБ | вывод команды |
| 7 | Граф зависимостей | `python scripts/check_deps.py` | **OK** (13 модулей, граф ацикличен), exit 0; WARN: пропущены пути модулей `audio_synth` (`src/audio`), `platform_fs` (`src/platform/fs`) | вывод команды |
| 8 | Флаги компиляции | `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`; `... build/wasm-release/compile_commands.json --wasm` | **OK** Windows: 144 файла (clang-cl); **OK** WASM: 143 файла (emcc) | вывод команд |
| 9 | Символы/библиотеки | `python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows`; `... --build-dir build/wasm-release --platform wasm --allow-missing-tools` | Windows: **OK** 10 библиотек, 154 618 инструкций; WASM: **OK** 10 библиотек, 0 инструкций (локально нет `wasm-objdump`, строгий запуск rc=2) | вывод команд; F-005 |
| 10 | Mojibake / гигиена текста / diff | `python scripts/check_mojibake.py`; `python tests/tooling/test_encoding_hygiene.py --root .`; `git diff --check` | **OK** 1117 файлов (291 бинарных); **71/71**; чисто (exit 0) | вывод команд |
| 11 | Отсутствие регрессий golden `race_ring`/`bando` | `git diff main...HEAD -- levels/race_ring levels/bando`; `git log main..HEAD -- levels/race_ring levels/bando` | пусто — файлы не изменены; `render_golden_test`, `level_race_ring_test_slow`, `level_bando_test` — PASS | git; логи ctest |
| 12 | Независимый состав `.mtlvl` | `python tools/mtool.py info levels/bando_v2/bando_v2.mtlvl` | 17 секций, 18 120 760 Б, tris 99 766, textures 27, LM 4, SURF 95, PROP 60, SPWN 5, COLL 286; все checks=OK; SHA-256 `ff2aab09…` (T-008a; до фикса `64bc103f…`) совпадает с `golden.json` | вывод команды |
| 13 | Визуальная приёмка 16 ракурсов | `mt_ref_render.exe --level levels/bando_v2/bando_v2.mtlvl --camera ... --width 960 --height 540` (16 камер из `editor_hints.camera_bookmarks`) | **16/16 rc=0**, 0.20–0.56 с/кадр; метрики и просмотр — §4 | `build/qa_shots/*.png`, `render_log.json`, `metrics.json` |
| 14 | Реальные GL-метрики `mt_app` | `mt_app.exe --scenario t206-levels --frames 120 --width 640 --height 360 --vsync 0 --no-save --screenshot ...`; `--scenario stage4 --frames 100 ...` | exit 0 оба; см. §3 | `build/qa_logs/mt_app_bando_v2_gl.log`, `mt_app_stage4_gl.log`, `build/qa_gl/*.png` |

**Slow-метки (по `ctest -N -L slow`):**
- desktop (3): `flight_control_parity`, `level_bando_test`, `level_race_ring_test_slow` — в прогоне 2: 35.59 / 42.77 / 40.82 с (суммарно `slow = 119.18 sec*proc (3 tests)`); все PASS.
- WASM (1): `flight_control_parity` — 38.70 с, PASS (`slow = 38.70 sec*proc (1 test)`).
- `level_bando_v2_fast` имеет метку `level` (не `slow`): 246.42 с в прогоне 1, 216.10 с в прогоне 2, PASS; полного slow-теста для `bando_v2` нет (F-003).

**Детали падения `mt_app_gl_smoke` в прогоне 1** (не маскируется): 11/394 проверок, все — GL-сценарий `stage4` (`--frames 100`): `ui_screen=flight` отсутствует, `frame_scene`/`scene_frames`/`flight_ticks` не активны, `fc_armed != 1`, `osd_cells=0`, `flight_starts != 1`, `rc_thr_us=1500` (ожидается 1242), OSD fg pixels=0. При этом сценарий `t206-levels` (bando_v2, 120 кадров) в том же тесте прошёл, а изолированный повтор и повторный полный прогон — PASS. Классифицировано как MINOR/флейк теста под нагрузкой (F-002).

## 3. Бюджеты и производительность (факт / цель)

| Метрика | Факт | Цель/лимит | Статус | Источник |
|---|---|---|---|---|
| Треугольники | 99 766 | ≤150 000 (цель 75–110k) | OK | `golden.json`, `mtool info`, browser `tri_count` |
| Видимые объекты SURF+PROP | 95 + 60 = 155 | ≤170 | OK | `golden.json` (`visible_objects=155`), `mtool info` |
| Draw calls (оценка контента) | ~128 | ≤250 | OK | T-006b (оценка) |
| Draw calls (замер GL, вид спавна) | **74** | ≤250 | OK | `mt_app` `t206-levels` (`draw_calls=74`, `scene_objects=66`) |
| Triangles в кадре (GL, вид спавна) | 35 577 | — | информация | `mt_app` `t206-levels` (`triangles=35577`) |
| Текстуры | 27 | ≤32 | OK | `golden.json`, `mtool info` |
| Байты текстур | 5 767 668 Б (5.50 MiB) | ≤64 MiB | OK | `golden.json` (`texture_bytes`) |
| VRAM ассетов (`asset_vram`) | 12 009 472 Б (11.45 MiB) | ≤64 MiB | OK | `mt_app` (`asset_vram=12009472`, `vram_kb=141`) |
| Lightmap-страницы | 4 (512², RGB565, 2 097 152 Б) | ≤8 | OK | `golden.json`, `mtool info` |
| Коллайдеры | 286 box (CBVH 187) | ≤420 | OK | `golden.json`, `mtool info`; `COLLIDERS count=286` в `mt_app` |
| `.mtlvl` | 18 120 760 Б (17.28 MiB) | ≤64 MiB | OK | `golden.json`, `mtool info`; SHA-256 совпал |
| Bounds / потолок | `[-210,-8,-160]..[210,260,160]`, потолок 260 | по дизайну | OK | `level.json`, `mtool info` bounds |
| Web: категория `levels` | 59.15 MiB (62 024 532 Б: race_ring 12 707 548 + bando 12 846 380 + bando_v2 safe 36 470 604) | ≤64 MiB (ADR-002 D5b) | OK | `check_web_bundle`, `manifest.json` |
| Web: весь бандл | 63.90 MiB (67 003 696 Б) | ≤100 MiB | OK | `check_web_bundle` |
| Web: `.mtlvl` bando_v2 в safe | 34.78 MiB (36 470 604 Б) | ≤64 MiB | OK | `manifest.json`, `browser_e2e` (`image_bytes=36470604`) |
| Память WASM | initial 64 MiB / max 256 MiB | 64/256 MiB | OK | `check_web_bundle` |
| Heap в браузере | 142 671 872 Б (136.06 MiB) | ≤256 MiB | OK | `browser_e2e` (`heap_bytes`) |
| Время загрузки уровня в web | `loadMs=786` | — | информация | `browser_e2e` сценарий `bando_v2` |
| Desktop GL производительность | 282.35 fps, `frame_ms=3.542` (120 кадров, 640×360, `internal_scale 25`, `vsync 0`, `scene_frames=83`, `flight_ticks=11066`) | — | информация (не 8600-эталон) | `mt_app` `t206-levels` |
| Desktop GL `stage4` (`race_ring`) | 342.47 fps, `frame_ms=2.920`, `draw_calls=30`, `triangles=6762` | — | информация | `mt_app` `stage4` |
| Web-кадр (canvas) | 1006×566, `meanLuma=14.57`, `nonBlackPct=33.22`, `uniqueColors=403`, `status.fps=60` | не чёрный | OK (но см. F-001) | `browser_e2e` `result.json` |
| Загрузка/полёт GL `bando_v2` | `LOAD_PROGRESS` 0→100 (read/parse/upload/preset/physics/rebind/ready), `nan=0`, `respawns=0`, `crashes=0`, `fc_armed=1`, `rc_thr_us=1242` | — | OK | `mt_app_bando_v2_gl.log` |

Примечание: замер DC (74) снят на стартовом ракурсе уровня; максимум по 16 ракурсам отдельно не профилировался, оценка контента ~128 DC (T-006b) в пределах бюджета 250.

## 4. Визуальная приёмка 16 ракурсов

**Рендер:** `mt_ref_render.exe`, 960×540, все 16 камер `editor_hints.camera_bookmarks` (`bv_01`…`bv_16`), 16/16 OK, 0.20–0.56 с/кадр; кадры и метрики — `build/qa_shots/` (не в git). **Просмотр:** все 16 кадров просмотрены (vision), все ключевые сцены читаются.

**Объективные метрики по 16 кадрам (`metrics.json`):**
- средняя яркость 46.85–86.69; std 17.99–43.16; min 2–6, max 255;
- доля «чёрного» (lum<6): 0–0.00024; доля «белого» (lum>250): 0–0.0101; доля полностью насыщенных пикселей (sat): 0 во всех кадрах;
- «маджента» (признак missing texture): 0 в 13 кадрах; 0.0007 в `bv_08` и 0.0073 в `bv_09` — это неоновые кромки/декаль-табличка `Z06 MAZE` (визуально подтверждено), а не шахматная заглушка;
- уникальных цветов 7 789–25 224 на кадр; высокочастотная энергия 0.79–3.34 (признаков «шахматки»/подмены тайла нет), `lap_abs_mean` 0.62–2.16;
- яркие локальные источники (неон/лампы ярче фона): `bright_spot_frac` 0.00009–0.00803 (максимумы в `bv_05`, `bv_07`, `bv_09`, `bv_15` — интерьеры и неоновые кромки);
- тёплые/холодные: `warm_frac` 0.030–0.698, `cool_frac` 0.043–0.946 — холодные интерьеры/тени против тёплых закатных/ламповых акцентов.

**Кадр → впечатление/соответствие §9–§10 дизайна:**
- `bv_01_sunset_overview`: градиентное закатное небо, диск солнца, жёлтый кран, силосы, ангары, контейнеры, забор и мачты — все доминанты читаются. OK.
- `bv_02_club_neon`: гирлянды (тёплые лампы + гало), клуб-контейнер, столбы, мебель, скамья/шины, кран и труба на фоне. Вывеска `NODE-9` с 54 м мелкая и частично пересечена столбом гирлянд (видно маджента-пятно ~1100 px, средняя яркость неона 123 против ~72 фона); с близкой камеры (`crops/sign_closeup.png`) вывеска читается отлично: маджента `NODE-9` + циановая трубка, `OPEN`, табличка `Z01` (неон 5303+908 px, яркость 115 против 74 фона). Замечание по кадру — INFO (F-007).
- `bv_03_crane_hero`: герой-кран на фоне заката с диском солнца за мачтой, красный маяк/гало на оголовке; читается. OK.
- `bv_04_crane_dive`: вид вдоль мачты в dive-колодец, две тёмные крыши, контрстрела справа в верхнем углу кадра (известное пересечение визуально, коллайдеров нет). OK.
- `bv_05_hangar_a_int`: интерьер ангара A, мостовой кран, лампы с гало, тёплый свет ворот, фермы/стены. OK.
- `bv_06_hangar_hatch`: крыша/люк A (люк на тёмной крыше читается слабо), труба Z14, контейнеры, ворота/кольца, закат. OK (INFO).
- `bv_07_hangar_b_tunnel`: сквозной тоннель B, лампы с гало, гофра, проёмы. OK.
- `bv_08_container_maze`: двухъярусные контейнеры с цветовыми tint, мостики, маджента-неон кромок, вывеска зоны, кран/солнце. OK.
- `bv_09_container_canyon`: коридор между контейнерами, табличка `Z06 MAZE`, циан-неон кромки, пыль/гравий. OK.
- `bv_10_silo_pipes`: 4 силоса, эстакада труб с опорами, цистерна, козловой кран вдали, солнце между силосами. OK.
- `bv_11_scaffold_wells`: бетонный каркас с плитами/колоннами, красный аварийный элемент, солнце; кадр разреженный, но зона читается. OK.
- `bv_12_gantry_yard`: козловой кран 44 м, рельсы, штабели/контейнеры, мачта света, кран на фоне; большая открытая площадка в переднем плане (по дизайну двор). OK.
- `bv_13_watchtower_view`: решётчатая вышка с маяком, контейнерные ряды, ангары, краны/силосы, закатная палитра. OK.
- `bv_14_crane_top_overview`: вид с оголовка крана: мачта, двор, контейнерные ряды, силосы, периметр. OK.
- `bv_15_gate_park`: ворота/кольца с эмиссивными рамами и гало, стрелка-декаль на земле. OK.
- `bv_16_bunker_entrance`: паркинг Z11: плита-крыша, светильники, колонны, контейнеры, тёплый свет у выхода. OK.

**Критерии §10 дизайна:** (1) «шахматки»/повтора одного тайла подряд нет, детализация (детейл-шум + крупные панели/гофра/швы) читается — OK; (2) закатная палитра стабильна (холодные тени/тёплые света), неон/лампы ярче фона, гало — не белые квадраты — OK; (3) масштаб/доминанты читаются на большинстве ракурсов (кран, труба, силосы, ангары, козловой кран, контейнеры) — OK; (4) маршруты читаются (таблички `Z06 MAZE`/`Z01`, стрелки, неон-кромки, ворота) — OK; (5) крупные открытые дворы в переднем плане `bv_12`/`bv_15`/`bv_16` — по дизайну открытые зоны, ориентиры в глубине кадра — приемлемо (INFO); (6) внешние модели приведены к ретро-палитре, фотореализма нет — OK; (7) web↔desktop: web-кадр `bando_v2-canvas.png` (1006×566) и desktop GL-кадр `mt_app_bando_v2.png` (640×360) совпадают по композиции и цвету (тёмный навес сверху, оранжевая гофра справа, сине-фиолетовая земля; mean_luma 13.37 против 16.33, warm 0.481 против 0.439, unique 16 507 против 11 045), чёрных/розовых текстур и пропавших мешей нет — OK; но сам ракурс спавна тёмный — см. F-001.

## 5. Находки

| ID | Severity | Статус | Описание и доказательства | Рекомендация |
|---|---|---|---|---|
| **F-001** | **MAJOR** | **fixed-verified (T-008a)** | **Стартовый спавн desktop и web — `sp_east_silos`, а не заявленный главный `sp_free_start`.** Компилятор `tools/mtlvl_build.py` (`_by_id`) сортирует `spawn_points` по `id`, поэтому в секции `SPWN` файла `bando_v2.mtlvl` порядок: 0 `sp_east_silos` (120,1.8,100), 1 `sp_free_start` (0,1.6,96), 2 `sp_north_avenue`, 3 `sp_respawn`, 4 `sp_west_yard`; `INFO.spawn_freestyle=0`. Рантайм (`mt_vl_home_from_mtlvl`, `MT_VL_SPAWN_ANY`) и web (`mt_web_runtime.c`) берут первый freestyle-спавн → позиция `pos_x=120, pos_z=100` в `mt_app` (`t206-levels`) и тот же кадр в web `browser_e2e`. README `levels/bando_v2` утверждает «ID/порядок сохранены», дизайн §5 назначает главным стартом `sp_free_start` (0,1.6,96). Фактический стартовый кадр — тёмный (meanLuma 14.57 web / 16.33 desktop, чёрных пикселей 31–42 %, сверху тёмный контейнерный штабель/навес Z13); контрольный рендер с `sp_free_start` (`build/qa_shots/sp_free_start_view.png`) даёт открытый проспект с клубом, неоном, солнцем, козловым и башенным кранами. Затрагивает первый кадр/впечатление и критерии визуальной приёмки для старта; геймплей и коллизии не сломаны (спавн валиден, clearance OK). | Исправить в зоне контента/компилятора: сохранять порядок спавнов из `level.json` (для `race_ring`/`bando` порядок уже совпадает с алфавитным, байты не изменятся) либо переименовать спавны `bando_v2` (например `sp_00_free_start`); перегенерировать `.mtlvl`/`golden.json`, web-бандл (safe) и перепроверить тесты; добавить регресс-проверку стартовой позиции `x/z`. До исправления — решение PO/оркестратора (fix-задача перед T-009 либо waiver). **Исправлено T-008a:** `sp_free_start` ставится первым в `SPWN` (его и берёт рантайм), `INFO.spawn_freestyle=0`; новый `.mtlvl`/golden, headless-старт `(0,1.6,96)` — см. §8. |
| **F-002** | MINOR | OPEN | **Флейк `mt_app_gl_smoke` (GL-сценарий `stage4`) под параллельной нагрузкой.** В прогоне 1 (одновременно desktop ctest `-j4`, WASM ctest `-j4` и рендер кадров) 11/394 проверок GL `stage4` упали: не достигнут экран FLIGHT к кадру 100 (`rc_thr_us=1500` вместо 1242, `fc_armed!=1`, `flight_starts!=1`, `osd_cells=0`, OSD fg=0 и т.д.). Изолированный повтор — PASS 62.95 с; полный desktop ctest в одиночку (прогон 2) — 103/103 PASS, `mt_app_gl_smoke` 76.94 с; сценарий `t206-levels` (bando_v2) в том же упавшем прогоне прошёл. Причина: сценарий `stage4` на 100 кадров с `--vsync 0` чувствителен к задержке загрузки/CPU-нагрузке (загрузка идёт по шагам на кадр, при конкуренции не успевает к кадру 100); продукт не дефектен. | Сделать сценарий/тест устойчивым: дождаться перехода в FLIGHT перед проверками (или увеличить `--frames` / добавить ожидание загрузки), либо не запускать gl-smoke одновременно с тяжёлыми slow-тестами; в отчётах фиксировать прогон без параллельной нагрузки. |
| **F-003** | MINOR | OPEN | **Для `bando_v2` зарегистрирован только fast-тест уровня** (`level_bando_v2_fast`, метка `level`), полного slow-теста (детерминированная двойная сборка/сверка golden по образцу `level_bando_test`/`level_race_ring_test_slow`) нет; `ctest -N -L slow`: desktop 3 теста (`flight_control_parity`, `level_bando_test`, `level_race_ring_test_slow`), WASM 1 (`flight_control_parity`). `level_bando_v2_fast` прошёл за 216–246 с. | Добавить slow-тест `bando_v2` (level-local builders ×2, golden/hash) в следующей задаче/фиксе. |
| **F-004** | INFO | OPEN | **`level_parity.js` и `web_graphics_e2e.js` не покрывают `bando_v2`:** golden-манифест `tests/fixtures/web_parity/manifest.json` содержит только `race_ring` (7 камер) и `bando` (7 камер); `web_graphics_e2e.js` открывает только `levels/race_ring/race_ring.mtlvl`. Оба теста зелёные (24/24 за 4.6 с; 146/146 за 48.4 с), метрики паритета старых уровней: meanAbsDiff ≤0.754 (порог 3.0), outlier16 ≤0.443 % (порог 2.0 %). Паритет `bando_v2` подтверждён косвенно: `browser_e2e` 102/102 (загрузка/рендер/UI/меню), один и тот же `.mtlvl` в desktop и web, совпадение GL-кадра desktop и web-кадра по композиции/цвету. | Добавить виды `bando_v2` в `tests/fixtures/web_parity` (desktop-эталоны + manifest) и/или сценарий в `web_graphics_e2e`; учесть при планировании тестов. |
| **F-005** | INFO | OPEN | **Локальный `check_symbols --wasm` без дизассемблера:** `wasm-objdump` отсутствует в PATH (`where.exe` не находит), поэтому строгий запуск даёт rc=2 («wasm-objdump не найден»), а с `--allow-missing-tools` — OK (10 библиотек, 0 инструкций). Дизассемблерная проверка WASM-символов локально не выполнена (в CI используется wabt 1.0.36). | Установить wabt локально (или полагаться на CI-проверку `wasm-node`); зафиксировать ограничение в отчётах. |
| **F-006** | INFO | OPEN | Контрстрела башенного крана визуально заходит в верхний угол dive-колодца (`bv_04_crane_dive`), коллайдеров нет (`dive_hits=0`); известно из T-006b, подтверждено на кадре. | Оставить или укоротить модель контрстрелы в fix-задаче (решение PO/контента). |
| **F-007** | INFO | OPEN | Визуальные замечания: (а) на `bv_02_club_neon` вывеска `NODE-9` с 54 м мелкая и частично пересечена столбом гирлянд (крупный план работает — `crops/sign_closeup.png`); (б) на `bv_12`/`bv_15`/`bv_16` крупные открытые площадки в переднем плане (по дизайну открытые дворы, ориентиры в глубине); (в) на `bv_06` люк в крыше ангара A на тёмной крыше читается слабо; (г) `bv_11` разреженный кадр. | Опционально поправить ракурс `bv_02`/освещение крыши в fix-задаче; на вердикт не влияет. |
| **F-008** | INFO | OPEN | `check_deps.py`: WARN о пропущенных путях модулей `audio_synth` (`src/audio`) и `platform_fs` (`src/platform/fs`); итог OK (13 модулей, граф ацикличен). | Не связано с `bando_v2`; проверить актуальность `modules.json` отдельно при случае. |

## 6. Регрессии

Нет. `levels/race_ring/**` и `levels/bando/**` в ветке не изменены (`git diff main...HEAD` и `git log main..HEAD` по этим путям пусты); `render_golden_test`, `level_race_ring_test_slow`, `level_bando_test`, `level_bando_v2_fast` — PASS; старые уровни работают в браузере (`browser_e2e` 102/102, `level_parity` 24/24); web-бандл по-прежнему `levels=3`, `core_webgl1=True`, `ext=[]`. Единственное замечание по стабильности — F-002 (тест-флейк под нагрузкой, не регрессия продукта). После фикса T-008a пересборка `race_ring`/`bando` (`test_level_fast.py`) снова дала байт-в-байт совпадение с committed `.mtlvl`/golden (81/0 и 51/0 проверок).

## 7. Открытые вопросы / следующий шаг

1. **F-001 (MAJOR):** закрыта в T-008a (`fixed-verified`, см. §8): фикс компилятора/схемы, новый `.mtlvl`/`golden.json`, headless-подтверждение старта `sp_free_start` (0, 1.6, 96). Для финальных сборок T-009 перегенерировать web-бандл (safe) с обновлённым `.mtlvl` — в объём T-008a не входил.
2. **F-003/F-004:** добавить slow-тест `bando_v2` и покрытие `bando_v2` в `level_parity`/`web_parity` (отдельная тестовая задача/фикс).
3. **F-002:** стабилизировать `mt_app_gl_smoke`/сценарий `stage4` (ожидание FLIGHT, а не фиксированные 100 кадров).
4. **T-009:** финальные сборки Windows/WASM в `output/build/...` и зелёный CI (включая пересборку web-бандла с новым `bando_v2.mtlvl`).

**Вердикт:** **PASS WITH FINDINGS** — все функциональные гейты, бюджеты, паритет и визуальные критерии выполнены; BLOCKER нет, MAJOR нет (F-001 исправлена и проверена в T-008a, см. §8); открыты 2 MINOR (F-002, F-003) и 4 INFO (F-004…F-008).

## 8. Fix-верификация F-001 (T-008a)

- **Причина:** компилятор сортировал `spawn_points` по `id`, поэтому `SPWN[0]` был `sp_east_silos`; при этом рантайм (`mt_vl_home_from_mtlvl`, desktop и web) для `MT_VL_SPAWN_ANY` выбирает первый freestyle-спавн в порядке `SPWN` и не читает `INFO.spawn_freestyle`. Одного изменения `INFO.spawn_freestyle` недостаточно (`src/**` вне зоны T-008a).
- **Фикс:** в `tools/mtlvl_schema.py` (`order_spawns`, `spawn_freestyle_index`) и `tools/mtlvl_build.py` главный старт `sp_free_start` ставится первым в `SPWN` (остальные — по `id`), `INFO.spawn_freestyle` указывает на него; при отсутствии `sp_free_start` порядок/выбор прежние (первые freestyle по `id`). Зеркально обновлён source-view (`check-source`).
- **Новый `bando_v2.mtlvl`** (пересобран штатным `bake-level`, `bake-level` ×2 побайтово идентичны, `source_hash` прежний `0x6b80489a7ef8a815`): `content_hash=0x7690011d3a9aa148`, `file_hash=0x1c0332fdfe96d5c1`, `header_hash=0x7372a80cabe7e3d6`, `uuid=15a8f87e9a48806b7f5f197e6c691486`, `lightmap_pages_hash=0xf231f0008a7aa717`, размер 18 120 760 Б, SHA-256 `ff2aab0963a87d6e5afb35df4735e4b8952c6a113563cb18aad06ff124b186ee`; `golden.json` обновлён.
- **Порядок SPWN:** 0 `sp_free_start` (0, 1.6, 96) kind=freestyle, 1 `sp_east_silos`, 2 `sp_north_avenue`, 3 `sp_respawn`, 4 `sp_west_yard`; `INFO.spawn_freestyle=0`.
- **Проверки:** `check-source` по `level.json` и `level.yaml` — OK; `test_mtlvl_build.py` 1405/0 (добавлен регресс T-008a: `sp_free_start` не первый по алфавиту → `SPWN[0]`/`spawn_freestyle=0`, fallback без `sp_free_start` сохранён), `test_mtlvl_1_1.py` 158/0, `test_mtlvl_t063.py` 81/0; `test_level_fast.py` для `bando_v2` 39/0; пересборка `race_ring`/`bando` — байт-в-байт с committed (81/0, 51/0). Headless `mt_app` на изолированном staging с новым `.mtlvl`: `LEVELS count=3 skipped=0`, `SPAWN level_y=1.600`, `pos_x=0.0000 pos_y=0.0850 pos_z=96.0000`, `respawns=0 crashes=0 nan=0`.
- **Не входило в T-008a:** пересборка web-бандла (safe) — выполнить в финальных сборках T-009; web-рантайм использует тот же `mt_vl_home_from_mtlvl` и тот же `SPWN`, поэтому получит `sp_free_start`.

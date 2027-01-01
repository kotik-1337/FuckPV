# T-236 / T-014 — приёмка уровня `bando_v3` «Завод „Восход“» (независимая QA)

**Дата:** 2027-01-02. **Роль:** QA / Module Owner приёмки T-236 (субагент оркестратора ветки `nemotron-new-levels`).
**Ветка задачи:** `task/T-014-nemotron-new-levels-v3-qa` (worktree `C:\Temp\fpv-nl-wt-T014`).
**Проверяемый срез:** `nemotron-new-levels` HEAD `c16b571` (включает T-013 `8ba1d26` + `8d53144`, T-012 `5b99561`, T-011 `9e73fd3`, T-010 `be76558`).
**Итоговый вердикт:** **PASS WITH FINDINGS** (BLOCKER 0; MAJOR 0; MINOR 4; INFO 6).

## 1. Окружение и методика

- **Desktop-сборка:** `C:\Temp\fpv-nl-wt-T014\build\windows-clangcl` (Windows, `vcvars64.bat` VS 2022 Professional + clang-cl, `cmake --fresh --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl`, 685 шагов сборки, exit 0; `mt_app.exe`, `mt_ref_render.exe`, `mtbake.exe`, `mt_gl_smoke.exe` собраны).
- **WASM-сборка:** `build\wasm-release` (Emscripten 7.0.5, `cmake --fresh --preset wasm-release`, 377 шагов, exit 0; `web-bundle`: 51 файл, 84 201 958 Б, levels=3, profile=safe).
- **Сабмодули:** `third_party/betaflight` (`77d01ba3b76a22909d5f09cb0628820141f95eaa`), `third_party/SDL` (`4efb4a0d95e8187a77f2574d197e6843e483c5bf`) — `git submodule update --init --depth 1`.
- **Браузер:** установленный Chrome (`C:/Program Files/Google/Chrome/Application/chrome.exe`), headless, SwiftShader (WebGL1).
- **Python 3.12.4** (метрики PNG считались собственным декодером — PIL не используется).
- Все гейты и замеры выполнены **в своём worktree** `C:\Temp\fpv-nl-wt-T014`; QA-артефакты (логи, кадры, кропы, e2e-evidence) сложены в `build/**` и **не коммитятся**.
- **Визуальный просмотр:** все 36 кадров `mt_ref_render` (960×540) просмотрены через `read` (полноразмерно/уменьшенные копии 480×270), плюс кропы деталей (таблички, двор, обзор) и desktop GL-кадр `mt_app`/web-канвас `browser_e2e`; дополнено объективными метриками PNG.

## 2. Чек-лист «пункт → команда → результат → доказательство»

| # | Пункт | Команда | Результат | Доказательство |
|---|---|---|---|---|
| 1 | Полный default ctest desktop (вкл. slow), без параллельных нагрузок | `ctest --test-dir build/windows-clangcl --output-on-failure -j 4` | **110/110 PASS**, 305.22 с, exit 0; флейка `mt_app_gl_smoke` нет (`mt_app_gl_smoke` PASS 60.97 с) | `build/qa_logs/ctest_desktop_full.log` |
| 2 | Полный default ctest WASM (вкл. slow) | `ctest --test-dir build/wasm-release --output-on-failure -j 4` | **89/89 PASS**, 145.60 с, exit 0 | `build/qa_logs_wasm/ctest_wasm_full.log` |
| 3 | Slow-метки и тайминги | `ctest -N -L slow` (desktop/WASM); grep по логам | desktop: 3 теста (`flight_control_parity` 31.46 с, `level_bando_test` 42.78 с, `level_race_ring_test_slow` 39.53 с), `slow = 113.76 sec*proc`; WASM: 1 (`flight_control_parity` 36.62 с, `slow = 36.62 sec*proc`); все PASS. `level_bando_v3_fast` (метка `level`) PASS 295.16 с | логи ctest |
| 4 | Браузерная e2e (Chrome headless) | `node tests/e2e/browser_e2e.js --bundle build/wasm-release/web-bundle --out build/qa_browser_e2e` | **102/102 PASS**, exit 0; `bando_v3`: running/loaded, `loadMs=1110`, `tri_count=99521`, `vertex_count=298213`, `image_bytes=53579036`, `name="Bando V3: Zavod Voskhod"`, UI `levelId=1/levelCursor=1/levelCount=3`, canvas 1006×566 `nonBlackPct=92.61`, `meanLuma=34.95`, `uniqueColors=325`, heap **194 576 384 Б (185.56 MiB ≤256)**; `loadMs`: race_ring 1128, bando 860 | `build/qa_browser_e2e/result.json`, `*.png`, `build/qa_logs/browser_e2e.log` |
| 5 | Паритет рендера desktop↔web | `node tests/e2e/level_parity.js --bundle build/wasm-release/web-bundle --out build/qa_level_parity` | **PASS 24/24**, exit 0; покрытие — только `race_ring` + `bando` (в `tests/fixtures/web_parity/manifest.json` нет `bando_v3`, см. F-007) | `build/qa_level_parity/result.json`, `build/qa_logs/level_parity.log` |
| 6 | Графическая e2e WASM | `node tests/e2e/web_graphics_e2e.js --bundle build/wasm-release/web-bundle --out build/qa_web_graphics` | **PASS 146/146**, exit 0; открывает только `levels/race_ring/race_ring.mtlvl` (F-007) | `build/qa_web_graphics/result.json`, `build/qa_logs/web_graphics_e2e.log` |
| 7 | Web-бандл и бюджеты | `python scripts/check_web_bundle.py --bundle build/wasm-release/web-bundle --require-levels race_ring,bando,bando_v3 --size-report scripts/size_report.py`; `python scripts/size_report.py --root build/wasm-release/web-bundle` | **OK** checks=486, files=51, bytes=84 201 958 (80.30 MiB), levels=3, `core_webgl1=True`, `ext=[]`; wasm memory 64/256 МиБ; категории: assets 2.98 MiB/23f, data 0.32 MiB/13f, levels 75.47 MiB/6f, wasm 1.53 MiB/9f; `web_levels`: input 32 952 520 → output 79 132 964, safe; `bando_v3` safe 53 579 036 Б (51.10 MiB) | вывод команд, `build/qa_logs/check_web_bundle.log` |
| 8 | Граф зависимостей | `python scripts/check_deps.py` | **OK** (13 модулей, граф ацикличен), exit 0; WARN: путь модуля `platform_fs` не найден (`src/platform/fs`) — F-010 | `build/qa_logs/check_deps.log` |
| 9 | Флаги компиляции | `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`; `... build/wasm-release/compile_commands.json --wasm` | **OK** Windows: 144 файла (clang-cl); **OK** WASM: 143 файла (emcc) | `build/qa_logs/check_flags_win.log`, `check_flags_wasm.log` |
| 10 | Символы/библиотеки | `python scripts/check_symbols.py --build-dir build/windows-clangcl --platform windows`; `... --build-dir build/wasm-release --platform wasm --allow-missing-tools` | Windows: **OK** 10 библиотек, 154 618 инструкций, 140 объектов; WASM: **OK** 10 библиотек, 0 инструкций (локально нет `wasm-objdump`, F-009) | `build/qa_logs/check_symbols_win.log`, `check_symbols_wasm.log` |
| 11 | Mojibake / гигиена текста / diff | `python scripts/check_mojibake.py`; `python tests/tooling/test_encoding_hygiene.py --root .`; `git diff --check` | **OK** 1673 файла (825 бинарных пропущено); **71/71**, files_scanned=1673; чисто (exit 0) | `build/qa_logs/check_mojibake.log`, `encoding_hygiene.log` |
| 12 | Отсутствие регрессий golden `race_ring`/`bando`/архив `bando_v2` | `git diff main...HEAD -- levels/race_ring levels/bando`; `git log main..HEAD -- levels/race_ring levels/bando`; SHA-256 | `race_ring`/`bando` относительно `main` не изменены (diff/log пусты); архив `bando_v2.mtlvl` SHA-256 `ff2aab09…` совпадает с T-008a; `render_golden_test`, `level_race_ring_test_slow`, `level_bando_test` — PASS | git; логи ctest |
| 13 | Независимый состав `.mtlvl` | `python tools/mtool.py info levels/bando_v3/bando_v3.mtlvl --json`; `Get-FileHash` | 17 секций, 25 748 392 Б, tris 99 521, mesh 445, textures 36 (13 326 328 Б), LM 4 (2 097 152 Б), SURF 409, PROP 157, SPWN 5, COLL 556, CBVH 343, geometry 10 141 644 Б; `checks.*` все true; SHA-256 `279d0f3e780d7c0455a6066249a4d38b2afde066f9119c182078e299355cdbc9` совпадает с `golden.json` и README; `content_hash=0xa47c5622249b7fea`, `source_hash=0xe24c1e443dfaf2bd`, bounds `[-240,-8,-200]..[240,292,200]` | `build/qa_info_bando_v3.json` |
| 14 | Визуальная приёмка 36 ракурсов | `mt_ref_render.exe --level levels/bando_v3/bando_v3.mtlvl --camera x,y,z,yaw,pitch,fov --width 960 --height 540` (32 `camera_bookmarks` + 4 `EXTRA_SHOTS`) | **36/36 rc=0**, 0.17–0.35 с/кадр (всего 9.2 с); метрики и просмотр — §4 | `build/qa_shots/*.png`, `render_log.json`, `metrics.json`; `build/qa_shots_small/` (кропы) |
| 15 | Реальные GL-метрики `mt_app` на `bando_v3` | `build/windows-clangcl/mt_app.exe --scenario t206-levels --frames 120 --width 640 --height 360 --vsync 0 --no-save --screenshot build/qa_logs/mt_app_bando_v3.png --force` | exit 0; `LEVEL_META index=2 id=bando_v3 difficulty=3 mode=freestyle`, `COLLIDERS count=556`, `FLIGHT_START ... bando_v3.mtlvl`, `spawn_y=0.0850 pos_x=0.0000 pos_z=158.0000`, `nan=0 crashes=0 respawns=0 fc_armed=1 rc_thr_us=1242`; см. §3 | `build/qa_logs/mt_app_bando_v3_gl.log`, `mt_app_bando_v3.png` |
| 16 | Проверка `bando_v3` fast-теста | входит в полный desktop ctest (#86) | **PASS** 295.16 с (level-local builders + bake + golden sha; отдельного `-L slow` теста нет — F-008) | `ctest_desktop_full.log` |
| 17 | Целостность рабочего дерева | `git status --short` перед коммитом | только отчёт `docs/acceptance/T-236-bando-v3-nemotron.md` (артефакты — в `build/**`) | git |

## 3. Бюджеты и производительность (факт / цель / лимит)

| Метрика | Факт | Цель T-010 | Лимит (×3/схема) | Статус | Источник |
|---|---|---|---|---|---|
| Треугольники (`tri_count`) | **99 521** | 220–280k | ≤300k | OK (ниже цели) | `golden.json`, `mtool info`, `browser_e2e` |
| Видимые `SURF+PROP` | **409 + 157 = 566** | 320–420 | ≤450–510 | **выше лимита на 56 (+11.0 %)** — F-001 | `golden.json` (`visible_objects=566`) |
| Draw calls (замер GL, вид спавна) | **481** (`scene_objects=477`) | 320–520 | ≤600 | OK (в цели) | `mt_app` `t206-levels` |
| Triangles в кадре (GL, вид спавна) | 141 303 | — | — | информация (включает проходы кадра) | `mt_app` `t206-levels` |
| Текстуры | **36** / 13 326 328 Б (12.71 MiB) | 48–72 / 15–30 MiB | ≤80–96 / 64 MiB | OK (ниже цели) | `golden.json`, `mtool info` |
| Lightmap-страницы | **4** (512², RGB565, 2 097 152 Б) | 6–8 | ≤8 | OK (в жёстком лимите) | `golden.json`, `mtool info` |
| Коллайдеры | **556** box (CBVH 343) | 550–680 | ≤700 | OK | `golden.json`, `mtool info`; `COLLIDERS count=556` в `mt_app` |
| `.mtlvl` | 25 748 392 Б (24.56 MiB); geometry 10 141 644 Б (9.67 MiB) | 30–45 МБ | геометрия ≤24 MiB | OK (ниже цели) | `golden.json`, `mtool info` |
| Bounds | `[-240,-8,-200]..[240,292,200]` | по дизайну | — | OK | `level.json`, `mtool info` |
| Web: категория `levels` | 75.47 MiB (79 132 964 Б: race_ring 12 707 548 + bando 12 846 380 + bando_v3 safe 53 579 036) | решение OQ-2 | ≤96 MiB (ADR-002 D5b) | OK | `check_web_bundle`, `manifest.json` |
| Web: весь бандл | 80.30 MiB (84 201 958 Б, 51 файл) | — | ≤100 MiB | OK | `check_web_bundle`, `size_report` |
| Web: `.mtlvl` bando_v3 в safe | 51.10 MiB (53 579 036 Б) | — | ≤64 MiB | OK | `manifest.json`, `browser_e2e` (`image_bytes`) |
| Память WASM | initial 64 MiB / max 256 MiB, shared=False | 64/256 | 64/256 | OK | `check_web_bundle` |
| Heap в браузере | 194 576 384 Б (185.56 MiB) | — | ≤256 MiB | OK | `browser_e2e` (`heap_bytes`) |
| Время загрузки уровня в web | `loadMs=1110` | — | — | информация | `browser_e2e` сценарий `bando_v3` |
| Web-кадр (canvas) | 1006×566, `meanLuma=34.95`, `nonBlackPct=92.61`, `uniqueColors=325` | не чёрный | — | OK | `browser_e2e` |
| Desktop GL производительность | **212.37 fps**, `frame_ms=4.709` (120 кадров, 640×360, `vsync 0`, `gfx_scale=25`, `scene_frames=83`, `flight_ticks=11 066`) | — | — | информация (не 8600-эталон) | `mt_app` `t206-levels` |
| VRAM ассетов | `asset_vram=12 009 472` Б (11.45 MiB), `vram_kb=141` | — | — | информация | `mt_app` |
| Desktop GL ↔ web canvas (вид спавна) | desktop `mean=37.37`, dark 4.60 %, uniq 559, RGB [32.6,39.2,44.9] (640×360); web `mean=34.67`, dark 4.97 %, uniq 897, RGB [29.8,36.6,42.0] (1006×566) | паритет | — | совпадают по композиции/тону | `mt_app_bando_v3.png`, `bando_v3-canvas.png` |
| Браузер FPS (SwiftShader, headless) | `status.fps=60` при старте, 23–24 в `snapAfter` (49 кадров) | — | — | информация (софт-рендер, не аппаратный perf) | `browser_e2e` |

## 4. Визуальная приёмка 36 ракурсов

**Рендер:** `mt_ref_render.exe`, 960×540, 32 `camera_bookmarks` (`bv3_01`…`bv3_32`) + 4 `EXTRA_SHOTS` (`bv3_33`…`bv3_36`); 36/36 OK, 0.17–0.35 с/кадр, всего 9.2 с. Кадры — `build/qa_shots/` (не в git), кропы — `build/qa_shots_small/`. **Просмотр:** все 36 кадров просмотрены (vision), плюс кропы (`crop_03_sign`, `crop_26_signs`, `crop_30_yard`, `crop_01`), desktop GL-кадр и web-канвас.

**Объективные метрики по 36 кадрам (`metrics.json`):**
- средняя яркость 30.17–62.78; std 6.79–34.82; тёмных (lum<6) 0–2.86 % (максимум `bv3_31` 2.86 %, `bv3_21` 2.02 %); на `bv3_02` 16.51 % — тёмные силуэты арки/забора/КПП и дороги;
- доля «белого» (lum>250): 0 в 32 кадрах; 0.97 % `bv3_11`, 0.37 % `bv3_15`, 0.27 % `bv3_21`, 0.26 % `bv3_33` — **белый солнечный диск/гало в небе** (F-002);
- «маджента» (missing texture): **0 во всех 36 кадрах**; доля насыщенных пикселей ≤0.0012 (макс. `bv3_32`) — шахматок/розовых/кислотных текстур нет;
- уникальных цветов (сетка 5 бит) 37–479; высокочастотная энергия 1.61–10.56 (на земляных/степных кадрах 1.6–2.3 — ровно, без «шахматки»);
- тёплые/холодные: warm 0–0.415, cool 0–0.006 — единая приглушённая палитра, без синевы в среднем; локально есть холодные (сине-серые) пятна асфальта/луж (F-003): `bv3_12` RGB [39.1,44.9,45.7], синий патч `bv3_16` [41.1,47.6,47.2], `bv3_30` влажный асфальт у двора.

**Группы кадров:**
- **Общие виды и верхние ракурсы (`bv3_01`, `16`–`20`, `25`):** уровень читается целиком: ЦЕХ №1 в центре, котельная с трубой, башня Рожновского, панельки 5/9 эт., ГСК/автопарк, ГСМ с ж/л тупиком, контейнеры, руины, забор и степь по периметру. Края платформы/обрывов нет: за забором степь уходит до горизонта в тумане (визуально «бесконечный» — выполнено). Зоны связаны дорогами/проездами. **Замечание:** внутри забора остаются крупные открытые плоские участки (травиные/асфальтовые прямоугольники) с малым числом объектов — F-004; на верхних видах заметны сине-серые прямоугольники асфальта/луж — F-003.
- **Вход, спавн, ворота, КПП, таблички (`bv3_02`, `15`, `31`, `32`):** арка «ЗАВОД „ВОСХОД“» читается снаружи и изнутри; на `bv3_31` чётко читаются «КПП», «ПРОХОДНАЯ», «БЮРО ПРОПУСКОВ», «ПОСТОРОННИМ ВХОД ВОСПРЕЩЕН», «РЕЖИМ РАБОТЫ: 7:00–19:00» — кириллица, без латиницы; тёплый фонарь не перекрывает надписи (правка PO №3 выполнена). `bv3_32` — натриевый фонарь с гало на опоре, объявления, ЛЭП, труба. Спавн `sp_free_start` (0, 0.209, 158): desktop/web-кадр совпадают, но передний план тёмный и широкий (асфальт/лужи), `meanLuma≈35–37`. На `bv3_15` в небе — яркий белый диск с гало (F-002).
- **ЦЕХ №1 — экстерьер/интерьер/кровля (`bv3_03`–`06`, `26`–`28`):** доминанта 120×72×24 читается; на фасаде синяя вывеска «ЦЕХ №1» (читается), жёлтая табличка; внутри — колонны, фермы, мостовые краны, антресоль/галерея, лестницы, ворота, жёлтые/красные таблички; кровля с проёмами фонарей. **Замечание:** интерьеры тёмные (средняя яркость 30–34), восточная стена на `bv3_26` монотонна и разрежена, лампы мелкие — F-006; на `bv3_03`/`14` через кадр проходят провода ЛЭП (3 нити).
- **Котельная, труба, башня Рожновского (`bv3_07`, `08`, `29`):** кирпичная котельная с вывеской «КОТЕЛЬНАЯ», труба 45 м, башня Рожновского 21.5 м на основании с будкой, вышка; масштаб реалистичный (вышка 16 м ≈ 5-этажка на `bv3_01`/`29`); вокруг разреженно, но зона читается.
- **Посёлок, гаражи, руины, ГСМ (`bv3_09`–`12`, `30`):** панельки 5/9 эт. с балконами/подъездами, ГСК/автопарк с боксами, руины с завалами плит/колец/металлолома, ж/д цистерна, резервуары, козловой кран; на `bv3_30` — крупное сине-серое пятно влажного асфальта у двора (F-003); на `bv3_11` — белый диск в небе (F-002).
- **Пустырь, периметр, степь (`bv3_13`, `14`, `21`–`24`, `33`–`36`):** высокий деревянный забор 5.5–6 м непрерывный, вышки, служебные ворота; за забором — степь до горизонта, края платформы нет ни на одном ракурсе. **Замечания:** рельеф степи 0–8 м с земли почти не читается (горизонт ровный, `bv3_34`–`36`), видна повторяемость/полосы травяной текстуры — F-005; на `bv3_21`/`33` — белый солнечный диск (F-002).

**Критерии PO/T-010:**
1. «Визуально бесконечный», без краёв платформы — **OK** (забор + степь до горизонта + туман).
2. Естественный terrain (разбитый асфальт/грунт/трава/руины/завалы/лужи, приглушённые цвета, не синие) — **в основном OK**, локальные сине-серые пятна (F-003), степь почти плоская (F-005).
3. Собранность/гармония/разнообразие — **OK** (единая пасмурная палитра, 13 зон, 40+ типов объектов, без неона/заката Vice City), но остаточные пустоты (F-004) и тёмные/разреженные интерьеры (F-006).
4. Мало пустот — **частично**: существенно плотнее `bando_v2`, но крупные пустые прямоугольники внутри забора сохраняются (F-004, MINOR).
5. ЦЕХ №1 — доминанта снаружи и внутри (пролёты, колонны, лестницы, краны, антресоль, проёмы кровли) — **OK**.
6. Свет не мешает русским надписям; латиницы нет — **OK** (`bv3_31`, `02`, `03`, `15`, `29`); фонари на опорах/стенах.
7. Реалистичный масштаб (вышка 16 м, панельки 15/27 м, труба 45 м, ворота/двери) — **OK**.
8. Нет шахматок/чёрных/розовых текстур — **OK** (mag=0, sat≤0.0012).

## 5. Находки

| ID | Severity | Статус | Описание и доказательства | Рекомендация |
|---|---|---|---|---|
| **F-001** | **MINOR** | OPEN | **Видимые `SURF+PROP` = 566 (409+157) выше лимита ×3 (≤450–510) на 56 объектов (+11.0 %).** Цель T-010 320–420; факт в `golden.json` (`visible_objects=566`, `visible_surf_count=409`, `visible_prop_count=157`) и `mtool info` (SURF 409, PROP 157). При этом замеренный GL DC на виде спавна — 481 (в цели 320–520 и ≤600), tris 99 521 (значительно ниже цели 220–280k) — производительность не страдает. | Решение PO/оркестратора: либо срезать ~56 мелких декоративных SURF/PROP (бурьян/мелкие пропсы, крупные в приоритете), либо оформить waiver на видимые объекты (DC в норме). |
| **F-002** | **MINOR** | OPEN | **Белый солнечный диск с гало в пасмурном небе.** На `bv3_11`, `bv3_15`, `bv3_21`, `bv3_33` в небе виден яркий белый круг с ореолом (белых пикселей 0.26–0.97 %); шейдер `shaders/src/sky.glsl:59` всегда добавляет `u_sun_color*(s256*1.5+s8*0.18)*u_sun.w` (облака не рисуются в варианте `RR_NO_CLOUDS`), `world.sky.sun`: intensity 1.25, color 0.645–0.687, `disc=false`, `clouds.coverage=0.85`. По концепции — пасмурные сумерки; диск воспринимается как «луна/фонарь» и спорит с вайбом. | Контент: снизить `sun.intensity`/`sun.color` (или опустить солнце за горизонт/сменить направление), чтобы осталось мягкое светлое пятно; либо код (вне зоны T-014): учитывать `disc:false`/облачность. |
| **F-003** | **MINOR** | OPEN | **Локальные сине-серые пятна асфальта/луж.** `bv3_30` (двор посёлка) — крупное сине-серое пятно влажного асфальта; `bv3_12` дорога RGB [39.1,44.9,45.7]; `bv3_16` синий прямоугольник [41.1,47.6,47.2]; на верхних видах (`bv3_16`–`20`) много сине-серых прямоугольников покрытий. В среднем палитра приглушённая (rgb≈[50–62,52–64,50–57]), но эти участки читаются «синими» — перекликается с правкой PO «цвета менее насыщенные (грунт/асфальт/серый бетон), не синие». | Контент: нейтрализовать tint/текстуры `asphalt_old`/`asphalt_patch`/`puddle`/`concrete` в сторону `#3f4143`/`#56585a`/`#8c8d88` (убрать голубой сдвиг). |
| **F-004** | **MINOR** | OPEN | **Остаточные пустые участки внутри забора.** Наряду с заполненными зонами на обзорных/верхних кадрах видны крупные плоские участки с малым числом объектов: `bv3_01` (нижний левый квадрант — трава/плиты), `bv3_16` (левая-центральная и правая нижняя четверти — трава/асфальт), `bv3_19`/`20` (пустые поля), `bv3_03`/`14` (асфальтовые поляны у ЦЕХ №1). Зоны связаны, доминанты читаются, но правка PO «много пустых мест» закрыта не полностью. | Опционально в fix-задаче: добавить кластеры бурьяна/луж/плит/покрышек/заборчиков в пустые прямоугольники либо подтвердить PO, что открытые дворы приемлемы. |
| **F-005** | INFO | OPEN | **Степь за забором почти плоская + тайлинг травы.** На `bv3_34`–`36` горизонт ровный (холмы 0–8 м с земли не читаются; рельеф виден только с высоты `bv3_16`); в ближней зоне заметны полосы/повтор травяной текстуры; линия горизонта резкая, туман 85/540 почти не смягчает стык. Края платформы нет. | Опционально усилить рельеф степи (2–6 м) и вариативность травы/тумана у горизонта. |
| **F-006** | INFO | OPEN | **Тёмные и местами разреженные интерьеры.** `bv3_04`, `05`, `26`, `27`: средняя яркость 30–34; `bv3_26` (восточная стена ЦЕХ №1) монотонна, мало деталей/света; лампы мелкие. На `bv3_03`/`14`/`32` через кадр проходят провода ЛЭП. | Опционально добавить/усилить светильники и детали у восточной стены цеха. |
| **F-007** | INFO | OPEN | **`level_parity.js` и `web_graphics_e2e.js` не покрывают `bando_v3`:** `tests/fixtures/web_parity/manifest.json` содержит только `race_ring`/`bando`; `web_graphics_e2e.js` открывает только `levels/race_ring/race_ring.mtlvl`. Оба зелёные (24/24; 146/146). Паритет `bando_v3` подтверждён косвенно: `browser_e2e` 102/102 (загрузка/UI/рендер), один и тот же `.mtlvl` на desktop/web, совпадение GL-кадра и web-канваса по тону/композиции (§3). | Добавить виды `bando_v3` в `tests/fixtures/web_parity` и/или сценарий `web_graphics_e2e` (отдельная тестовая задача). |
| **F-008** | INFO | OPEN | **Для `bando_v3` нет отдельного slow-теста (`-L slow`):** `level_bando_v3_fast` имеет метку `level` и проходит за 295.16 с (level-local builders + bake + сверка golden sha); slow-набор desktop — 3 теста (`flight_control_parity`, `level_bando_test`, `level_race_ring_test_slow`), WASM — 1. | При желании добавить slow-тест `bando_v3` (двойной bake/сверка) в тестовой задаче. |
| **F-009** | INFO | OPEN | **Локальный `check_symbols --wasm` без дизассемблера:** `wasm-objdump` отсутствует, строгий запуск недоступен; с `--allow-missing-tools` — OK (10 библиотек, 0 инструкций). | Полагаться на CI (wabt) либо установить wabt локально. |
| **F-010** | INFO | OPEN | `check_deps.py`: WARN о пропущенном пути модуля `platform_fs` (`src/platform/fs`); итог OK (13 модулей, граф ацикличен). | Не связано с `bando_v3`; проверить актуальность `modules.json` отдельно. |
| **F-011** | INFO | OPEN | **CI workflow не требует `bando_v3`:** `.github/workflows/ci.yml:113` — `--require-levels race_ring,bando` (унаследовано из T-013); локальный `check_web_bundle` с `race_ring,bando,bando_v3` — OK. | Обновить `--require-levels` в CI-задаче/T-015. |

## 6. Регрессии

Нет. `levels/race_ring/**` и `levels/bando/**` относительно `main` не изменены (`git diff`/`git log` пусты); архив `archive/levels/bando_v2/bando_v2.mtlvl` SHA-256 `ff2aab09…` совпадает с T-008a; полный desktop ctest 110/110 (вкл. `render_golden_test`, `level_race_ring_test_slow`, `level_bando_test`), WASM 89/89; `browser_e2e` 102/102 (race_ring/bando/bando_v3), `level_parity` 24/24, `web_graphics_e2e` 146/146; web-бандл `levels=3`, `core_webgl1=True`, `ext=[]`. Флейк `mt_app_gl_smoke` (F-002 предыдущего отчёта) в одиночном полном прогоне не воспроизвёлся (PASS 60.97 с).

## 7. Открытые вопросы / следующий шаг

1. **F-001 (MINOR):** решение PO/оркестратора — срезать ~56 мелких видимых SURF/PROP до ≤510 либо оформить waiver (DC 481 ≤600, tris 99.5k в норме).
2. **F-002/F-003/F-004 (MINOR, визуальные):** по усмотрению PO — fix-задача контента (солнечный диск, сине-серые пятна, заполнение пустых участков) или принятие как есть; на функциональность/бюджеты не влияет.
3. **F-007/F-008/F-011 (INFO):** покрытие `bando_v3` в `level_parity`/`web_graphics_e2e`, slow-тест, `--require-levels` в CI — тестовая/CI-задача.
4. **T-015:** финальные сборки Windows x64/x86 + WASM в `output/build/YYMMDD-hhmmss-nemotron-new-levels/<arch>/` (§7.4), smoke desktop/web, зелёный CI, финальные STATUS/журнал/handoff.

**Вердикт:** **PASS WITH FINDINGS** — все функциональные гейты, полные ctest desktop/WASM (вкл. slow), браузерные e2e, web-бюджеты, паритет desktop↔web, гейты зависимостей/флагов/символов/кодировок и 36-ракурсная визуальная приёмка выполнены; BLOCKER/MAJOR нет; открыты 4 MINOR (F-001…F-004) и 7 INFO (F-005…F-011).

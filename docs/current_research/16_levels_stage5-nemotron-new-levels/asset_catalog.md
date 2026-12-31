# Каталог открытых 3D-моделей, паков и текстур для `bando_v2`

**Дата проверки:** 2026-12-31. **Правило:** в продукт берутся только ассеты с лицензией, разрешённой ADR-001/политикой ветки; для v1 рекомендуется **только CC0-1.0** (все приоритетные источники это позволяют). CC-BY — только через отдельный `THIRD_PARTY_NOTICES.md` и решение оркестратора/PO. Полигоны Poly Haven — поле `polycount` их API (триангулированная модель до импорта); Grab3D — с карточки модели. После децимации/конвертации цифры изменятся.

**Как пользоваться (T-005):**
1. Скачать исходник в рабочий каталог ассетов (НЕ в `research/` и не в git до подготовки; в репо коммитятся подготовленные `.mtmesh`/`.mttex` + PNG-источники и SBOM).
2. Blender: импорт glTF/FBX/OBJ; проверка масштаба (1 ед.=1 м) и осей (Blender Z-up/-Y → mtlvl Y-up/-Z, поворот −90° по X для импорта и +90° при экспорте по регламенту T-002); децимация; применение масштаба; разбиение мешей >60 000 вершин; diffuse-only, даунскейл 256/512.
3. Экспорт OBJ/glTF + PNG; `mtool import-mesh`/`pack-texture` (T-001); запись в `ASSET_SBOM.json` (id, title, author, license, source URL, версия/дата, md5, модификации, куда используется).
4. Для повторяющихся объектов (контейнеры, забор, лампы, гало) — **слияние в зоновые меши** под бюджет DC; уникальные hero-пропы остаются отдельными PROP.

Статус проверки ссылок: **[V]** — страница/API открыты и проверены 2026-12-31; **[S]** — поисковая выжимка/список на проверенной странице (отдельная страница не открывалась); **[K]** — только каталог/знание, проверка при скачивании.

---

## A. Паки и наборы (модули, здания, частицы)

| # | Пак | Автор | Лицензия | Форматы | Состав/размер | URL | Статус | Для чего в bando_v2 |
|---|---|---|---|---|---|---|---|---|
| A1 | **City Kit (Industrial)** | Kenney | CC0-1.0 | GLB/FBX/OBJ/Blend (типично для Kenney; проверить в архиве) | 40 ассетов; релиз 2025-06-25, v2 2026-08-31; теги factory/warehouse | https://kenney.nl/assets/city-kit-industrial | [V] | Модульные корпуса цехов, склады, промышленные фасады, элементы Z02/Z03/Z14 |
| A2 | **Factory Kit** | Kenney | CC0-1.0 | то же | 140 ассетов, часть анимирована; релиз 2023-02-14, v3 2026-05-01; конвейеры/станки/трубы | https://kenney.nl/assets/factory-kit | [V] | Интерьер цеха Z03, конвейеры, станки, мелкое оборудование (анимации не импортировать без задачи) |
| A3 | **Building Kit** | Kenney | CC0-1.0 | GLB/OBJ | стены/полы/окна/двери модульно | https://kenney.nl/assets/building-kit | [S] | Быстрая сборка ангаров/перегородок/будки; альтернатива собственным примитивом |
| A4 | **Particle Pack** | Kenney | CC0-1.0 | PNG-спрайты 512² | 80 частиц (мягкие круги, свечение, дым) | https://kenney.nl/assets/particle-pack | [V] | Источник glow/radial-текстур для L01–L15 (или референс для процедурной) |
| A5 | **Light Masks** | Kenney | CC0 (политика Kenney; проверить файл лицензии в архиве) | PNG | маски света/окон/теней | https://kenney.nl/assets/light-masks | [S] | Маски световых пятен и окон для лайтмап-декалей |
| A6 | **Smoke Particles** | Kenney | CC0 | PNG | дым/пар | https://kenney.nl/assets/smoke-particles | [S] | Опц. пар из труб/бочки (без particle-секции уровня — только как декаль/карточка) |
| A7 | **Foliage Sprites** | Kenney | CC0 | PNG | растительность-спрайты | https://kenney.nl/assets/foliage-sprites | [S] | Сухие сорняки у забора (alpha-test карточки, вместо PH high-poly травы) |
| A8 | **Ultimate Buildings Pack** | Quaternius | CC0-1.0 | FBX/OBJ/Blend | 76 моделей, модульные здания с атласными текстурами | https://quaternius.com/packs/ultimatetexturedbuildings.html | [V] через LICENSES.md | Городские/промздания для фона периметра; атласная текстура — пример правильного атласа |
| A9 | **Buildings Pack** | Quaternius | CC0-1.0 | FBX/OBJ/Blend | 9 зданий | https://quaternius.com/packs/buildings.html | [V] через LICENSES.md | Крупные фоновые корпуса за периметром (low-poly) |
| A10 | **Modular Streets Pack** | Quaternius | CC0-1.0 | FBX/OBJ/Blend | модули улиц/тротуаров | https://quaternius.com/packs/modularstreets.html | [V] через LICENSES.md | Дороги/бордюры/разметка Z01/Z10/Z12 |
| A11 | **Ultimate Nature / Simple Nature** | Quaternius | CC0-1.0 | FBX/OBJ/Blend | деревья/кусты/камни low-poly | https://quaternius.com/packs/ultimatenature.html ; https://quaternius.com/packs/simplenature.html | [V] через LICENSES.md | Сухая растительность и камни Z13/периметр (дешевле PH) |
| A12 | **Ultimate House Interior** | Quaternius | CC0-1.0 | FBX/OBJ/Blend | мебель/интерьер | https://quaternius.com/packs/ultimatehomeinterior.html | [V] через LICENSES.md | Диваны/столы/шкафы клуба Z01 как альтернатива PH |
| A13 | **High Quality Industrial Asset Pack** | Silverknot / OGA | CC0-1.0 | (OGA: модели + текстуры; формат в архиве, вероятно OBJ/Blend) | tanks, pipes, chimney, vents, container и др.; архив `OGA_industrial.zip` | https://opengameart.org/content/high-quality-industrial-asset-pack | [S] (страница отдала 403 нашему fetch; CC0 подтверждён CREDITS.txt коллекции) | Силосы/трубы/вентиляция/дымовая труба Z07/Z14 |
| A14 | **Modular Industrial Kit** | OGA | CC0-1.0 | low-poly modular | модульные промышленные элементы | https://opengameart.org/content/modular-industrial-kit | [S] (поиск) | Стены/фермы/трубы; сравнить с Kenney A1/A2 |
| A15 | **3TD Industrial Pack** | 3 Tier Digital Studios (Ron Kapaun) | CC0 (Public Domain) | DAE | промышленные модели | https://opengameart.org/content/3td-industrial-pack | [S] (поиск) | Резервный источник пром-мелочёвки; DAE конвертировать через Blender |
| A16 | **3D House Construction Site (LowPoly, CC0)** | OGA | CC0-1.0 | low-poly | дом-стройка с лестницей, грунт, окружение | https://opengameart.org/content/3d-house-construction-site-lowpoly-cc0 | [S] (поиск) | Референс/детали для Z08 (леса, лестницы, стройматериалы) |
| A17 | **Construction Site Kit (Silverknot)** | Silverknot / OGA | CC0-1.0 | low-poly | стройплощадка | https://opengameart.org/content/construction-site-kit | [S] (поиск; CC0 указан в выжимке) | Стройматериалы/знаки/ограждения |
| A18 | **Shipping containers 20/40 ft (Mint)** | Mint.gg (агрегатор CC0) | CC0-1.0 (заявлено на сайте; проверить манифест модели) | GLB/FBX/OBJ | контейнеры 20/40 ft | https://mint.gg/free-3d-shipping-container-models | [S] (поиск) | Контейнерный двор Z06/Z13, если PH/собственные не устроят |
| A19 | **Industrial & warehouse collection (Mint)** | Mint.gg | CC0-1.0 | GLB/FBX/OBJ | здания, контейнеры, краны, forklift, силосы | https://mint.gg/free-3d-models/collection/industrial | [S] (поиск) | Резерв на недостающие категории (forklift, силос) |
| A20 | **Sketchfab: tower crane (downloadable)** | разные | **только CC0/CC-BY после фильтра** | glTF/FBX (часто) | поиск с фильтром Downloadable + лицензия | https://sketchfab.com/search?q=tower%20crane&type=models&features=downloadable | [K] (нужен логин; лицензию проверять на каждой модели) | Только если собственный кран T-005 не уложится в срок; CC-BY → NOTICE |
| A21 | **Sketchfab: neon sign (downloadable)** | разные | CC0/CC-BY | glTF/FBX | неон/вывески | https://sketchfab.com/search?q=neon%20sign&type=models&features=downloadable | [K] | Опц. неон; рекомендуется собственная модель (текст и стиль) |

**Важно по Quaternius:** сторонний каталог лицензий (проверен 2026-12-31, данные на 2026-10-10) предупреждает: новые релизы Quaternius выходят под **Quaternius Asset License (QAL)**, запрещающей перераспространение ассетов; перед скачиванием каждого пака открыть его страницу и убедиться, что там указан CC0. В белом списке выше — только паки из CC0-таблицы.

---

## B. Grab3D / Cozy Construction Kit — приоритетные модели стройки и двора

Все модели линейки: **CC0 1.0, без логина**, прямые файлы `/dl/<slug>/<slug>.glb` (и `.fbx`, `-obj.zip`, `.blend`, `.usdz`), рядом `LICENSE.txt` и `manifest.json`; страница крана проверена [V] 2026-12-31, остальные slug — из блока «More from the Cozy Construction Kit» на этой странице [S]. Полигоны — с карточек.

| # | Модель (slug) | tris | Габариты/особенности | URL страницы | Прямой GLB (паттерн) | Назначение |
|---|---|---:|---|---|---|---|
| B1 | **Construction Crane** `construction-crane` | 15 254 | 4.62×18.33×14.41 м (W×D×H), стрела 12 м, 2 подвижные части, 2 красных маячка, 2K PBR | https://grab3d.com/models/buildings/construction-crane | https://grab3d.com/dl/construction-crane/construction-crane.glb | Средний кран/декоративный фон; **для героя 112 м не годится** (масштаб ×7 сделает балки толстыми) — референс и запасной вариант; можно использовать в Z05/Z13 в масштабе ~1.2–1.5 |
| B2 | **Scaffolding** `scaffolding` | 13 592 | 2-ярусные леса с настилами/лестницами | https://grab3d.com/models/buildings/scaffolding | `/dl/scaffolding/scaffolding.glb` | Леса Z08/Z02 (децимация до 3–5k) |
| B3 | **Site Office** `site-office` | 14 052 | бытовка-контейнер с окнами/лестницей | https://grab3d.com/models/buildings/site-office | `/dl/site-office/site-office.glb` | Офис у крана Z04, пост охраны Z10 |
| B4 | **Roller Door** `roller-door` | 7 988 | роллетные ворота в стене | https://grab3d.com/models/buildings/roller-door | `/dl/roller-door/roller-door.glb` | Ворота Z11/Z02 (или PH `rollershutter_door` 1 104 tris) |
| B5 | **Steel Beam Stack** `steel-beam-stack` | 11 268 | штабель двутавров | https://grab3d.com/models/props/steel-beam-stack | `/dl/steel-beam-stack/steel-beam-stack.glb` | Z05/Z13 |
| B6 | **Cable Reel** `cable-reel` | 13 568 | деревянный кабельный барабан | https://grab3d.com/models/tools/cable-reel | `/dl/cable-reel/cable-reel.glb` | Z04/Z01 |
| B7 | **Cement Bags** `cement-bags` | 11 888 | поддон с мешками | https://grab3d.com/models/props/cement-bags | `/dl/cement-bags/cement-bags.glb` | Стройдвор Z08 |
| B8 | **Concrete Pipes** `concrete-pipe` | 5 912 | 3 трубы Ø крупные на брусьях | https://grab3d.com/models/props/concrete-pipe | `/dl/concrete-pipe/concrete-pipe.glb` | Z05/Z13, пролёты сквозь трубы |
| B9 | **Conveyor Belt** `conveyor-belt` | 8 648 | лента на опорах | https://grab3d.com/models/tools/conveyor-belt | `/dl/conveyor-belt/conveyor-belt.glb` | Цех Z03/Z07 |
| B10 | **Air Compressor** `air-compressor` | 15 012 | передвижной компрессор | https://grab3d.com/models/tools/air-compressor | `/dl/air-compressor/air-compressor.glb` | Z03/Z08 |
| B11 | **Truck Trailer** `truck-trailer` | 28 804 | шторный полуприцеп 3 оси | https://grab3d.com/models/vehicles/truck-trailer | `/dl/truck-trailer/truck-trailer.glb` | Z13 (децимация до 6–10k) |
| B12 | **Crane Truck** `crane-truck` | 29 915 | автокран с телескопом | https://grab3d.com/models/vehicles/crane-truck | `/dl/crane-truck/crane-truck.glb` | Фон Z10/Z13 (децимация) |
| B13 | **Bulldozer** `bulldozer` | 28 610 | гусеничный бульдозер | https://grab3d.com/models/vehicles/bulldozer | `/dl/bulldozer/bulldozer.glb` | Стройплощадка Z08 (децимация) |
| B14 | **Concrete Mixer Truck** `concrete-mixer-truck` | 29 998 | миксер | https://grab3d.com/models/vehicles/concrete-mixer-truck | `/dl/concrete-mixer-truck/concrete-mixer-truck.glb` | Периметр/стройка (децимация) |
| B15 | **Power Plant** `power-plant` | 20 930 | мини-ТЭЦ: турбинный зал, котельная, 2 трубы, трансформаторы | https://grab3d.com/models/buildings/power-plant | `/dl/power-plant/power-plant.glb` | Готовый силуэт для Z07/Z14 (разбить на чанки/материалы) |
| B16 | **Oil Pump Jack** `oil-pump-jack` | 14 744 | нефтяная качалка | https://grab3d.com/models/buildings/oil-pump-jack | `/dl/oil-pump-jack/oil-pump-jack.glb` | Опц. дальний фон за периметром |

Примечание Grab3D: часть High Detail-моделей начинается с AI-черновика Meshy и дорабатывается в Blender (раскрыто на сайте); для CC0-продукта это не создаёт обязательств, но фиксируется в SBOM-поле `origin_note`.

---

## C. Poly Haven — приоритетные модели (CC0; glTF/FBX/Blend/USD, 1/2/4K)

Каждая: страница `https://polyhaven.com/a/<id>` [канон; API-каталог проверен], файлы и прямые CDN-ссылки (с md5) — `https://api.polyhaven.com/files/<id>` [V для каталога и формата файлов на примере `WetFloorSign_01`]. Лицензия — CC0 (polyhaven.com/license; подтверждено также в стороннем `LICENSES.md` Quaternius от 2026-10-10). Текстуры PBR 4–8K брать только diffuse и даунскейлить.

### C.1 Промышленные конструкции, свет, трубы

| ID | tris (API) | Автор | Назначение / зона | Конвертация |
|---|---:|---|---|---|
| `overhead_crane` | 89 964 | Timothy3D | Мостовой кран-балка Hangar A (Z02) | Децимация до 6–10k; взять только балку/тельфер; коллайдеры box |
| `modular_chainlink_fence` | 89 232 | James Ray Cock, Amal Kumar | Сетчатый забор (если не свой) | Сильная децимация/альфа-карта; вероятно дешевле свой забор |
| `concrete_road_barrier_02` | 42 578 | Amal Kumar | Барьеры/бордюры Z01/Z10 | Децимация до 1–2k или собственный box-барьер |
| `portable_generator` | 26 419 | James Ray Cock | Генератор у клуба/ангара | до 3–5k, diffuse 512 |
| `flood_lights` | 76 868 | James Ray Cock | Головы прожекторных мачт L04/L13 | до 4–6k; мачта собственная |
| `street_lamp_02` | 20 338 | Josh Dean | Уличный свет периметра | до 2–4k |
| `industrial_wall_lamp` | 4 446 | Kuutti Siitonen | Настенные лампы Z03/Z02 | почти готово; em-материал добавить в Blender/через tint |
| `hanging_industrial_lamp` | 9 530 | Kuutti Siitonen | Подвесные лампы цеха L08 | до 2k |
| `industrial_pipe_lamp` | 8 626 | Mateusz Sadek | Лампа на трубе Z07 | до 2k |
| `lightbulb_01` | 4 372 | Josh Dean | Лампочки гирлянд (как отдельный hero-объект; для 120 шт — запечь в меш) | до 0.5k/шт в объединённом меше |
| `pull_chain_light_socket` | 10 902 | Josh Dean | Патрон с цепочкой (интерьер) | до 1k |
| `security_light` | 4 668 | Maximilian Schuster | Настенный охранный свет | до 1k |
| `mounted_fluorescent_lights` | 17 820 | Ulan Cabanilla | Флуоресцентные панели Z11/Z02 | до 2–3k; эмиссивные трубки |
| `modular_industrial_pipes_01` | 12 340 | Jorge Camacho | Секции труб Z07 | готово; резать на сегменты |
| `modular_fire_escape` | 11 322 | Juniix | Пожарная лестница/катвок Z02/Z14 | до 3k |
| `rollershutter_door` | 1 104 | MP | Роллетные ворота (лучший low-poly вход) | без децимации |
| `utility_box_01` | 4 404 | James Ray Cock | Электрошкафы/утилити-боксы | готово |
| `power_box_01` | 21 272 | Rico Cilliers, Yann Kervran | Силовой шкаф Z03/Z10 | до 2–3k |
| `security_camera_01` | 13 571 | Alexander Otterbeck, Yann Kervran | Камеры наблюдения на вышках | до 1–2k |
| `modular_electric_cables` | 42 078 | Kuutti Siitonen | Кабельные трассы | децимация; запечь в статику |
| `modular_airduct_circular_01` | 14 280 | Riley Queen | Воздуховоды Z03 | до 2–3k |
| `ceiling_fan` | 16 356 | Ulan Cabanilla | Потолочный вентилятор ангара (опц. анимация rotor) | до 2k |
| `exterior_aircon_unit` | 18 986 | Monsta3D | Наружные блоки на стенах | до 2k |
| `fire_alarm` | 2 705 | Slinc | Пожарный извещатель/красная точка | готово |
| `korean_fire_extinguisher_01` | 9 913 | UM JOORIN | Огнетушитель (деталь интерьера) | до 1k |
| `water_manhole_cover` | 6 301 | Raunox | Люк на асфальте | до 0.5k |

### C.2 Бочки, ящики, мебель клуба, мусор

| ID | tris | Автор | Назначение |
|---|---:|---|---|
| `Barrel_01` | 2 682 | Jorge Camacho | Ржавая красная бочка (атлас/одиночный проп) |
| `barrel_03` | 1 473 | Serhii Khromov | Синяя бочка |
| `barrel_stove` | 11 404 | MP | Бочка-печь/огонь L15 (децимация до 2k) |
| `old_tyre` | 2 880 | MP | Шины: круг у костра, отбойники, Z13 |
| `wooden_crate_01` | 6 576 | James Ray Cock | Ящики |
| `wooden_crate_02` | 5 176 | James Ray Cock, Jurita Burger | Ящики |
| `cardboard_box_01` | 16 952 | Rahul Chaudhary | Коробки (децимация/атлас) |
| `plastic_crate_02` | 5 840 | Fabi_G | Пластиковые крейты |
| `ammo_box` | 4 382 | DanKit | Железный ящик (военный колорит) |
| `old_military_crate` | 10 476 | Jack Mavar | Крупный военный ящик |
| `metal_toolbox` | 14 228 | Mateusz Sadek | Инструментальный ящик Z01/Z03 |
| `metal_tool_chest` | 14 576 | Yann Kervran, John Hutcheson | Верстак-тумба Z03 |
| `bench_vice_01` | 2 864 | Yann Kervran, Antanas Kep | Тиски на верстак |
| `metal_trash_can` | 13 960 | GurJas Studios | Мусорный бак |
| `propane_tank` | 5 238 | Slinc | Баллон (сварка/газ) |
| `metal_jerrycan_green` | 9 636 | Ulan Cabanilla | Канистра |
| `garden_hose_wall_mounted_01` | 11 684 | Kuutti Siitonen | Шланг на стене |
| `hand_truck` | 13 220 | Mutanzom3D | Тележка-рохля |
| `wooden_ladder` | 8 492 | Miroslav Turura | Лестница |
| `crowbar_01` | 2 300 | Alexander Otterbeck | Лом (мелкий проп) |
| `sledgehammer_01` | 2 596 | Dylan Guzman | Кувалда |
| `spray_paint_bottles` | 5 040 | James Ray Cock | Баллончики (граффити-клуб) |
| `WetFloorSign_01` | **228** | Fran Calvente | Предупреждающий знак (идеальный low-poly декор) |
| `painted_wooden_bench` | **630** | Kirill Sannikov | Скамейка клуба |
| `painted_wooden_chair_01` | **724** | Kuutti Siitonen | Стулья |
| `painted_wooden_stool` | **676** | Kirill Sannikov | Табурет |
| `chinese_sofa` | **704** | Kirill Sannikov | Диван клуба (лучший tris/вид) |
| `sofa_02` | 2 728 | Kirill Sannikov | Диван |
| `WoodenTable_02` | **196** | Serhii Khromov | Стол (рекордно лёгкий) |
| `dining_table` | 1 048 | Aron Łyczek | Стол |
| `metal_stool_01` | 8 334 | Ulan Cabanilla | Цеховой табурет |
| `steel_frame_shelves_01` | 4 348 | James Ray Cock | Стеллаж |
| `worn_metal_rack` | 6 372 | Luca B | Стеллаж/стойка |
| `boombox` | 10 168 | Thomas Paul Mouilleron | Бумбокс клуба |
| `Television_01` | **1 918** | Gabriel Radić | CRT-телевизор (светящийся экран L03) |
| `cassette_player` | 4 830 | Oday Abuzaeed | Кассетная магнитола |
| `standing_chalkboard_01` | 2 372 | ParzivalCG | Доска с надписями/картой |
| `dartboard` | 6 800 | Satyaki Mandal | Дартс в клубе |
| `wooden_picnic_table` | 10 210 | Ulan Cabanilla | Стол на улице |
| `outdoor_table_chair_set_01` | 9 828 | James Ray Cock | Уличный комплект |
| `covered_car` | 12 592 | MP | Машина под тентом Z13 |
| `rock_07` / `rock_09` | 27 830 / 23 280 | Jenelle van Heerden и др. | Щебень/камни (сильная децимация до 0.5–1k или собственные) |
| `weed_plant_02` | 17 062 | Rob Tuytel, Rico Cilliers | Сухие сорняки (децимация/кросс-карточки) |
| `shrub_03` | 16 955 | Rico Cilliers | Куст (децимация) |
| `fern_02` | 6 232 | Rob Tuytel | Сухой папоротник |

Расширенный полный список из 522 моделей и 879 текстур остаётся в API; локальная выжимка по ключевым словам (crane/container/fence/lamp/.../furniture) была сделана в ходе исследования и при необходимости воспроизводится запросом `https://api.polyhaven.com/assets?type=models`.

---

## D. Текстуры: проверенные ID Poly Haven (CC0) и ambientCG

Poly Haven: страница `https://polyhaven.com/a/<id>`, файлы — `https://api.polyhaven.com/files/<id>`; в каталоге API у всех указано `max_resolution` (обычно 8192/16384) — брать **1K diffuse JPG/PNG** и при импорте приводить к 256/512 POT.

| Назначение | ID Poly Haven (проверен в JSON каталога 2026-12-31) |
|---|---|
| Бетонные стены | `concrete_wall_001`, `concrete_wall_003`, `concrete_wall_004`, `cracked_concrete_wall`, `blue_plaster_wall`, `chipped_concrete` |
| Бетонный пол | `concrete_floor`, `concrete_floor_01`, `concrete_floor_02`, `concrete_floor_damaged_01`, `concrete_floor_worn_001`, `concrete_floor_painted`, `brushed_concrete` |
| Бетонные блоки/панели | `concrete_block_wall`, `concrete_block_wall_02`, `concrete_panels`, `concrete_layers_02` |
| Асфальт | `asphalt_01`, `asphalt_02` (cracked), `asphalt_03`, `asphalt_track`, `asphalt_pit_lane`, `aerial_asphalt_01` |
| Гравий/грунт | `bicolour_gravel`, `brown_mud_dry`, `brown_mud`, `aerial_ground_rock`, `brick_gravel` |
| Гофрометалл/крыши | `corrugated_iron`, `corrugated_iron_02`, `corrugated_iron_03`, `box_profile_metal_sheet`, `factory_wall`, `bitumen`, `grey_roof_01` |
| Ржавый/крашеный металл | `green_metal_rust`, `blue_metal_plate`, `metal_plate`, `metal_plate_02`, `metal_grate_rusty`, `painted_metal_shutter`, `container_side` |
| Кирпич | `brick_wall_001`…`brick_wall_009` (особенно `brick_wall_005/006/008`), `brick_4`, `brick_floor`, `brick_pavement` |
| Дерево | `brown_planks_03/04/05/07/08/09`, `dark_planks`, `dark_wooden_planks`, `black_painted_planks`, `blue_painted_planks`, `distressed_painted_planks`, `green_rough_planks` |
| Плитка/полы | `brick_floor_02/03`, `brown_floor_tiles`, `checkered_pavement_tiles` |

ambientCG (сайт/API проверены 2026-12-31; лицензия — CC0 согласно политике сайта, перепроверить https://docs.ambientcg.com/license):
- API поиска: `https://ambientcg.com/api/v2/full_json?q=<запрос>&limit=20`; short-link страницы: `https://ambientcg.com/a/<AssetID>`.
- Проверенные ID гофры: **`CorrugatedSteel005`** (bare/painted steel, 134k скачиваний), **`CorrugatedSteel006A`** (green painted rust), **`CorrugatedSteel007A`** (blue painted rust), **`CorrugatedSteel007B`**, **`CorrugatedSteel009`** (dark worn industrial).
- Кандидаты других категорий (имена стабильны, но **проверить через API `q=` перед скачиванием**): `Concrete030`/`Concrete033`/`Concrete046` (бетон), `Asphalt023`/`Asphalt025` (асфальт), `Gravel022`/`Gravel040` (гравий), `Bricks040`/`Bricks042` (кирпич), `Metal031`/`RustyMetal001`/`RustyMetal002` (ржавый металл), `Wood062`/`Wood066` (доски), `RoofingTiles012`/`CorrugatedSteel...` (крыши), `PavingStones...`, `Ground...`. Если ID не находится — взять эквивалент из проверенного списка Poly Haven.
- Скачивать только `..._2K-JPG.zip` (color; при необходимости — AO/roughness для запекания в diffuse в Blender, но не как runtime-карты); нормали/дисплейс не используются.

### Процедурные альтернативы (не зависеть от внешнего скачивания в CI)

- T17 hazard, T18 detail noise, T19 radial glow, T20–T23 вывески/граффити/стрелки, T24 prop-atlas — генерируются детерминированно в `tools/mtgen`/`tools/research_textures` (как 17 PNG bando с фиксированным seed; см. `docs/current_research/03_level_bando/textures/README.txt`).
- Базовые поверхности (бетон/асфальт/гофра/кирпич/доски) имеют простые процедурные аналоги (шум + полосы/швы), если внешний источник недоступен; качество ниже, но пайплайн не блокируется. В ADR-001 зафиксировано: внешние ассеты — разовый ручной импорт, CI их не скачивает; в git коммитятся подготовленные `.mttex`/PNG.

---

## E. Атрибуция и SBOM (шаблон записи)

```json
{
  "id": "ph_overhead_crane",
  "title": "Overhead Crane",
  "author": "Timothy3D",
  "license": "CC0-1.0",
  "source_page": "https://polyhaven.com/a/overhead_crane",
  "source_files_api": "https://api.polyhaven.com/files/overhead_crane",
  "retrieved": "2026-12-31",
  "raw_polycount": 89964,
  "imported_polycount": null,
  "formats_taken": ["gltf", "jpg-diffuse-1k"],
  "modifications": "decimate; scale check; diffuse only; merge into hangar_a mesh",
  "used_by": ["Z02"],
  "md5": null
}
```

Для CC0 строка атрибуции не обязательна по лицензии, но SBOM и секция `THIRD_PARTY_NOTICES.md` с общим списком источников обязательны по процессу ветки (ADR-001, T-005). Для любого CC-BY добавить: название, автора, ссылку на модель и лицензию, указание изменений.

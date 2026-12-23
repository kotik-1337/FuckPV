# 11 — Creative Research по уровням: редакторы → mtlvl, реверс карт, местность по снимкам, пробелы mtlvl

**ID:** `RESEARCH-011-creative-research`
**Роль:** Deep Researcher (оркестратор `creative-research-giga`)
**Дата:** 2026-12-23
**Статус:** review
**Якоря:** `tools/schemas/level_schema_1_1.json`, `tools/mtlvl_build.py`, `tools/mtool.py`, `tools/mtgen/`, `levels/race_ring/README.md`, `levels/bando/README.md`, `docs/adr/ADR-029-stage3-levels-schema-props-materials-bounds.md`, `docs/current_research/01_levels_common/report.md`, `research/05_graphics_levels/report.md`, `docs/handoff/render_retro.md`
**Рабочая ветка:** `research/RESEARCH-011-creative-research` (перенос из `origin/research/creative-research-giga-20261223`, PR #182)
**Рабочая папка:** `docs/current_research/11_creative_research/`

Краткий вывод: ручное создание локаций «мышкой» реально уже сейчас через **Blender** (GPL-2.0-or-later, но GPL не распространяется на экспортированные модели) или **Godot 4** (MIT) с экспортом в **OBJ/glTF**, но в FuckPV **нет импортёра OBJ/glTF в `.mtmesh`** — это главный недостающий элемент пайплайна (оценка: конвертер + децимация). Реверс карт из FPV-симуляторов технически возможен (Unity AssetBundle: AssetRipper/AssetStudio/UABEA; Velocidrone `.trk`), но юридически ограничен EULA/ToS и ст. 1270/1299 ГК РФ — легально использовать только открытые Workshop/CC-карты и собственные карты. Для местности по «хаотичным» снимкам практичный бесплатный пайплайн — **COLMAP (BSD) / Meshroom (MPLv2) → очистка и децимация → `.mtmesh`**, для объектов — **TRELLIS/TripoSR (MIT)**; ориентиры по снимкам: объект 40–150, помещение 150–300, здание/участок 300–500+ (вторичные источники), перекрытие ≥60–80 %. Для полноценных локаций mtlvl не хватает: импорта мешей/текстур из внешних форматов, нормалей/PBR/прозрачности, LOD-цепочек для пропов, merge/инстансинга статики, воды, растительности, процедурного рельефа/heightmap, физических коллизий mesh-уровня и аудио/ветра.

---

## 1. Вопросы и рамка исследования

- **Тема:** Creative Research по созданию полноценных локаций для FPV-симулятора FuckPV в формате/движке `mtlvl`.
- **Вопросы:**
  1. Создание уровней «мышкой» в бесплатных 3D/level-редакторах (желательно MIT/BSD/Apache, допустимы другие лицензии) и конвертация в `mtlvl`.
  2. Реверс-инжиниринг уровней из других игр/программ (карты FPV-симуляторов и не только), воссоздание в `mtlvl`.
  3. Воссоздание местности по хаотичным снимкам из открытых источников (разные ракурсы, освещение, объективы): сколько снимков нужно, бесплатные ИИ-инструменты (облако/локальный ПК), перенос в `mtlvl`.
  4. Чего не хватает `mtlvl` для полноценных локаций FPV-симулятора (механика трасс на этом этапе не рассматривается).
- **Входит в рамки:** техническая и лицензионная оценка, сравнение инструментов, объёмы работ, пробелы формата и рантайма, рекомендации.
- **Не входит:** реализация кода, изменение `mtlvl`/схемы, механика трасс/таймера, юридическая экспертиза конкретных сделок.
- **Метод:** чтение кода и схем репозитория (worktree от `origin/main` `6dc0a5e`), веб-поиск по официальным страницам/репозиториям (дата обращения 2026-12-23). Часть сведений получена из поисковых выдержек, а не из полного текста страниц, — такие пункты помечены как «выдержка/оценка».

---

## 2. Выводы

| # | Вывод | Значение/факт | Источник |
|---|---|---|---|
| 1 | Ручное создание уровней «мышкой» возможно уже сейчас | Blender (GPL-2.0-or-later) и Godot 4 (MIT) дают 3D-viewport, блочный/меш-редактинг, экспорт OBJ/glTF; TrenchBroom (GPLv3+) — brush-редактор с экспортом `.obj` | blender.org, godotengine.org/license, trenchbroom.github.io, github.com/TrenchBroom/TrenchBroom |
| 2 | GPL редактора не заражает результат | Официальный FAQ Blender: «Anything you create with Blender … exported 3d files … is your sole property» (архивная копия FAQ для художников) | web.archive.org (blender.org GPL for artists) |
| 3 | Главный пробел пайплайна «редактор → mtlvl» | `tools/mtlvl_build.py` читает только `.mtmesh` (magic `MTMSH`) и `.mttex` (`MTTEX`); импортёра OBJ/glTF/FBX/PLY в репозитории нет. `tools/mtgen/` — только процедурный генератор примитивов/мешей | `tools/mtlvl_build.py:66-67,1244-1335`, `tools/mtgen/` |
| 4 | Что нужно для конвертации | Конвертер OBJ/glTF → `.mtmesh` (позиции/UV/нормали, индексы 16-бит ≤60 000 вершин на меш, AABB, LOD-таблица 1–3 уровня, file_hash), плюс упаковка текстур в `.mttex` (RGBA8/RGB565/DXT1/R8, мипы) и сборка `level.json`/`level.yaml` | `tools/mtlvl_build.py:1244-1350`, `docs/current_research/01_levels_common/report.md` §3.5, §4.1 |
| 5 | Лучшие бесплатные редакторы для FuckPV | **Godot 4.x (MIT)** — основной для блокинга локаций/трасс: Y-up/−Z forward, glTF, импорт-хинты коллизий, Generate LODs; **Blender** (GPL, результат — собственность автора) — геометрия/UV/текстуры, экспорт glTF/OBJ/FBX; **TrenchBroom** (GPLv3+) — brush-блокинг `.map`/`.obj`; **Blockbench** (GPL-3.0) — low-poly props. OpenSCAD (скриптовый), Sweet Home 3D (интерьеры), SketchUp Free (нет OBJ/glTF-экспорта) не рекомендуются | godotengine.org/license, docs.godotengine.org, trenchbroom.github.io, github.com/JannisX11/blockbench |
| 6 | Реверс карт FPV-симуляторов технически возможен | Liftoff и DRL — Unity; Uncrashed, TRYP (UE 5.1), FPV LOGIC (UE 5.3.2) — Unreal; Velocidrone — вероятно собственный движок. Liftoff: Track Builder + Steam Workshop (~25 482 записи, 7 958 Track на 2026-12-23); Velocidrone: Track Editor и `.trk`; Uncrashed: Environment & Track Editor + Workshop; у TRYP редактор анонсирован | steamcommunity.com/workshop/browse/?appid=410340, velocidrone.co.uk/desktop_manual, store.steampowered.com/app/1682970 |
| 7 | Инструменты реверса | Unity: AssetRipper (GPL-3.0, Unity 3.5–6000.4), UABEA (MIT), AssetStudio (архивный), UABE (архивирован 04.10.2025); Unreal: FModel (GPL-3.0), UE Viewer; Source/GoldSrc: Crowbar, BSPSrc, WinBSPC; `.map` — открытый формат | github.com/AssetRipper/AssetRipper, github.com/nesrak1/UABEA, github.com/4sval/FModel |
| 8 | Юридические рамки реверса | Velocidrone EULA прямо запрещает reverse engineering/decompile (кроме разрешённого законом); Steam SSA — «personal, non-commercial use», «licensed, not sold»; извлечение/переиспользование ассетов без разрешения — ст. 1270 ГК РФ, обход ТСЗ — ст. 1299, ответственность — ст. 1301; за рубежом — DMCA §1201. Легально — только открытые/CC-карты, своё авторство или письменное разрешение | velocidrone.com/eula, store.steampowered.com/subscriber_agreement, consultant.ru (ст. 1299), law.cornell.edu/uscode/text/17/1201 |
| 9 | Практичный бесплатный SfM-пайплайн | **COLMAP** (new BSD; SIFT/ALIKED/LoMa, LightGlue, разные камеры, маски, GPS; dense требует CUDA) и **Meshroom/AliceVision** (MPL-2.0, NVIDIA CUDA, минимум 8 ГБ RAM); OpenMVG — MPL-2.0, OpenSfM — BSD-2; **OpenDroneMap/ODM** — AGPL-3.0 (осторожно с копилефтом) | colmap.github.io/license.html, github.com/alicevision/AliceVision, github.com/OpenDroneMap/ODM |
| 10 | Нейро-инструменты | Nerfstudio и gsplat — Apache-2.0; Instant-NGP — **NVIDIA Source Code License (non-commercial)**; оригинальный 3DGS — Inria/MPII (non-commercial); TRELLIS — MIT, TripoSR — MIT, InstantMesh — Apache-2.0; Hunyuan3D-2 — Tencent Community License (не EU/UK/Южная Корея, >1 млн MAU — отдельно); Postshot — проприетарный (RTX 2060+). Для mtlvl результат всё равно конвертируется в статичный меш + текстуры | github.com/nerfstudio-project/nerfstudio, github.com/NVlabs/instant-ngp, github.com/graphdeco-inria/gaussian-splatting, github.com/microsoft/TRELLIS |
| 11 | Ориентиры по числу снимков | Объект 20–100 (рекомендуемо 60–100), здание 100–400, участок/трасса 300–1500; перекрытие WebODM 70–85 %, Meshroom/Agisoft 80/60 % (фронт/бок), Pix4D ≥75/60 %; вторичный блог: 40–80 малый объект, 80–150 средний, 150–300 комната, 300–500+ здание/территория | docs.webodm.net, 3dx.info, replica3d.xyz (выдержки) |
| 12 | «Хаотичные» снимки | SfM требует перекрытия и стабильных признаков; разное освещение/время суток, рыбий глаз, размытие, вода/небо/растительность, отсутствие GPS-масштаба снижают качество. Нужны: перекрытие ≥60–80 %, текстурированные поверхности, масштабный маркер/известный размер, неподвижные объекты | COLMAP FAQ, документация Meshroom (оценка/общие ограничения SfM) |
| 13 | Что mtlvl уже умеет | Схема 1.1: `static_geometry`, `props`, `colliders` (box/convex/trimesh), `spawn_points`, `gates`, `checkpoints`, `triggers`, `audio_emitters`, `race`, `nav`, `track`, `world.sky/fog/ambient/lightmap/out_of_bounds`; запечённые lightmap-страницы RGB565, компоновка `.mtlvl` v1 | `tools/schemas/level_schema_1_1.json`, `levels/race_ring/README.md` |
| 14 | Чего не хватает mtlvl | Импорт внешних мешей/текстур; карты нормалей/спекуляр/шероховатость/эмиссия в PBR-виде (есть только `tint`, `uv_scale`, `alpha_ref`, `emissive`, diffuse+detail); вода; растительность/инстансинг; LOD для пропов (в `MESD` экспортируется только LOD0, у пропов цепочка не экспортируется); merge статики (1 draw call на SURF/PROP); встроенный рельеф/heightmap; полноценные mesh-коллизии (валидатор предупреждает V-37); аудио/ветер/навигация в MVP пустые | `tools/schemas/level_schema_1_1.json`, `docs/current_research/01_levels_common/report.md` §2, `research/05_graphics_levels/report.md` §1 |
| 15 | Бюджеты контента | ≤150k tris на уровень (цель 50–100k), ≤150–200 видимых SURF+PROP (жёсткий предел 250 draw calls), текстуры ≤64 МБ, lightmap ≤8 страниц 512² RGB565; текущие `race_ring` 5 776 tris / 77 объектов, `bando` 11 842 tris / 111 объектов | `docs/current_research/01_levels_common/report.md`, `levels/race_ring/README.md`, `levels/bando/README.md` |
| 16 | Что делать в первую очередь | P0: конвертер OBJ/glTF → `.mtmesh` + PNG → `.mttex` + генератор `level.json` из сцены; P1: процедурный/импортный рельеф (heightmap), нормали/альфа-тест, LOD пропов, merge статики; P2: вода/растительность/инстансинг, реверс только открытых карт, SfM-пайплайн как отдельный инструмент | Синтез отчёта |

---

## 3. Альтернативы и сравнение

### 3.1. Бесплатные 3D/level-редакторы

| Инструмент | Лицензия | Платформы | Сильная сторона для локаций | Экспорт | Риск/ограничение | Вердикт |
|---|---|---|---|---|---|---|
| **Godot 4 + Cyclops Level Builder** | Godot — MIT; плагин Cyclops — MIT | Windows/Linux/macOS/Web | Блочный level design прямо в редакторе, CSG, сетка, импорт-хинты коллизий/Generate LODs, экспорт glTF; оси Y-up/−Z совпадают с FuckPV | glTF/GLB (импорт FBX/.blend) | Плагин community; тяжёлые сцены требуют оптимизации; нет прямого mtlvl | **Рекомендуется №1** |
| **Blender** | GPL-2.0-or-later (сам редактор; результат — собственность автора) | Windows/Linux/macOS | Полный 3D-меш, UV, скульпт, модификаторы; крупные сцены и раскладка «мышкой» | OBJ, glTF/GLB, FBX, STL, PLY, USD | Нет встроенного «level design» brush-режима; нужен конвертер в mtlvl; GPL не заражает экспорт (подтверждено мануалом и FAQ) | **Рекомендуется №2** |
| **TrenchBroom** | GPLv3+ | Windows/macOS/Linux | Brush-based редактор Quake-уровней, 3D+2D-вью, CSG, UV, texture lock, «huge maps» | `.map`, `.obj` | Ориентирован на Quake-геометрию; не для органики/фотограмметрии; нужен парсер `.map`/`.obj` | Хорош для блочной геометрии |
| **Blockbench** | GPL-3.0 | Desktop + Web | Low-poly props/модели, ассеты остаются за автором | OBJ, glTF/glb, FBX, STL, DAE | Не для больших открытых уровней | Для пропов |
| **OpenSCAD** | GPL-2.0 | Windows/Linux/macOS | Параметрические примитивы/CSG | STL, OFF, DXF | Не «мышкой» (скриптовый «3D-компилятор»), нет UV | Не подходит |
| **Sweet Home 3D** | GPL | Windows/macOS/Linux/Web | Планировка помещений | OBJ+MTL | Ниша интерьеров, не трассы | Не подходит |
| **SketchUp Free** | проприетарная free | Web | Веб-моделирование | SKP/PNG/STL (без OBJ/glTF) | Нет удобного экспорта в glTF/OBJ | Не подходит |

### 3.2. Реверс-инжиниринг уровней

| Источник/инструмент | Формат/подход | Лицензия инструмента | Что даёт | Юридический риск | Вердикт |
|---|---|---|---|---|---|
| **Liftoff** (Steam) | Steam Workshop (сцены `Environments`, `Track`, `Race`) | — | Огромная библиотека пользовательских карт; легальный путь — подписки/Workshop и запрос автора | Использование чужих карт без лицензии — нарушение прав автора | Только с разрешением автора/CC |
| **Velocidrone** | Встроенный Track Editor; `.trk`-файлы (пример Bubanj Bando — открытый GitHub-репозиторий) | — | Пользовательские карты сообщества, некоторые публикуются открыто | Зависит от лицензии конкретной карты и EULA симулятора | Легально только открытые карты |
| **Unity AssetBundle (Liftoff и др.)** | AssetRipper / AssetStudio / UABEA | открытые (см. репозитории) | Извлечение мешей, текстур, сцен для анализа | Извлечение и переиспользование проприетарных ассетов — ст. 1270 ГК РФ; обход защиты — ст. 1299 | Не рекомендуется без разрешения |
| **Unreal Engine игры (например, TRYP FPV)** | FModel / umodel (не проверялись первично) | открытые | Извлечение `.pak`-ассетов | То же | Только для исследования/совместимости |
| **Quake/GoldSrc/Source** | BSP/VMF, `.map`, Crowbar | открытые | Блочные карты, открытые сообщества | Уровни Quake — под GPL/открытыми лицензиями (проверять конкретный тайтл) | Перспективно для открытых карт |
| **Воссоздание «по мотивам»** | Ручная пересборка в Blender/Godot по референсам/видео | — | Безопасный путь: своя геометрия и текстуры | Низкий (если не копировать ассеты) | **Рекомендуется** |

**Вывод по реверсу:** технически извлечение геометрии из Unity/Unreal/Quake-игр — решённая задача (инструменты открытые), но для продукта FuckPV безопасный и масштабируемый путь — **собственная пересборка открытых/разрешённых карт** либо импорт карт, опубликованных авторами под CC-лицензией. Пошаговые инструкции обхода DRM/защиты в отчёт не включены.

### 3.3. Фотограмметрия / нейро-3D / ИИ-генерация

| Инструмент | Лицензия | Запуск | Вход | Выход | Для mtlvl |
|---|---|---|---|---|---|
| **COLMAP** | новый BSD | локально (GPU CUDA для dense; CPU для sparse) | неупорядоченный набор фото; SIFT/ALIKED/LoMa, LightGlue, разные камеры/маски/GPS | sparse/dense point cloud, mesh (PLY/OBJ), `mesh_texturer` | **Базовый вариант**: меш → очистка → децимация → `.mtmesh` |
| **Meshroom (AliceVision)** | MPL-2.0 | локально (Windows/Linux, NVIDIA CUDA; минимум 8 ГБ RAM) | фото | textured mesh (OBJ/PLY) | Удобный GUI-пайплайн, MPLv2 пермиссивна |
| **OpenDroneMap/ODM** | AGPL-3.0 | локально/Docker | аэрофото/фото | textured mesh, orthophoto | AGPL: допустимо как локальный инструмент, не встраивать в проприетарный продукт без анализа |
| **Nerfstudio (nerfacto, splatfacto)** | Apache-2.0 | локально (NVIDIA; 8–24 ГБ VRAM — оценка), официальный Colab demo | фото/видео | NeRF/3DGS, экспорт mesh ограничен | Как промежуточный «цифровой двойник»; в mtlvl — только через mesh+текстуры |
| **gsplat** | Apache-2.0 | локально | COLMAP poses | 3D Gaussian Splatting | Аналогично: нужен mesh-экспорт |
| **Instant-NGP** | NVIDIA Source Code License (**только non-commercial**) | локально (NVIDIA RTX) | фото/видео | NeRF/SDF mesh | Только исследование, не для продукта |
| **оригинальный 3DGS (graphdeco-inria)** | Inria/MPII (**non-commercial**) | локально | COLMAP poses | 3DGS | Для продукта не использовать без согласия INRIA |
| **TRELLIS / TRELLIS.2** | MIT | локально/облако (GPU, ~16 ГБ VRAM — оценка) | изображение/текст | GLB/меш с PBR | Генерация **отдельных пропов**, не целых локаций |
| **TripoSR** | MIT | локально/облако | одно изображение | OBJ/GLB | Быстрые черновые пропы; качество ниже |
| **InstantMesh** | Apache-2.0 | локально/облако | 1–6 изображений | OBJ/GLB | Пропы среднего качества |
| **Hunyuan3D-2** | Tencent Hunyuan 3D 2.0 Community License (не EU/UK/Южная Корея; >1 млн MAU — отдельная лицензия) | локально (CUDA) | изображение | GLB/OBJ | Пропы; проверять условия лицензии |
| **Postshot (Jawset)** | проприетарный, free-загрузка | локально (Windows 10+, RTX 2060+) | фото/видео | 3DGS, экспорт mesh | Альтернатива Nerfstudio на Windows |
| **Luma AI / Polycam / KIRI Engine** | проприетарные (free-тарифы/лимиты: Polycam — 10 захватов, до 150 изображений на модель) | облако/мобильные | фото/видео | mesh/3DGS (GLB/OBJ/USDZ) | Простой старт для «хаотичных» снимков, но лимиты и лицензии нужно проверять |

### 3.4. Сколько снимков требуется (ориентиры)

| Сценарий | Число снимков | Перекрытие | Источник/уровень |
|---|---|---|---|
| Отдельный объект (проп, ворота, вышка) | минимум 20–40, рекомендуемо 60–100 | ~60–80 % (круг в 2–3 высоты) | оценка треда 3; Replica (выдержка) |
| Здание / сооружение снаружи | минимум 100–150, рекомендуемо 200–400 | 70–80 % | оценка треда 3; WebODM 70–85 % |
| Участок местности / трасса | 300–500 минимум, 700–1500 рекомендуемо | 70–85 % | оценка треда 3; WebODM |
| Комната / интерьер | 150–300 | ≥60–80 % | Replica (выдержка) |
| Видео | 2–4 кадра/с, перекрытие 60–80 % | 60–80 % | оценка треда 3 |
| «Хаотичный» набор (разные камеры/свет) | +30–100 % к базовому числу; при слабом перекрытии реконструкция может не собраться | ≥60–80 %, лучше 80 % | Оценка на основе ограничений SfM (COLMAP FAQ) |

**Что критично для «хаотичных» снимков (по треду 3):** не смешивать разные фокусные в одном наборе (или задавать интринсики из EXIF); ширик/рыбий глаз >120° — только с fisheye-моделью (`SIMPLE_RADIAL_FISHEYE`/`OPENCV_FISHEYE`); маскировать небо, людей, машины; при резкой смене освещения включать ALIKED/LoMa + LightGlue; слаботекстурированные поверхности (асфальт, вода, стены) требуют маркеров; без GPS нужна масштабная линейка/известное расстояние; для 3DGS/NeRF равномерность покрытия важнее числа кадров.

---

## 4. Анализ `mtlvl`: что уже есть и чего не хватает

### 4.1. Что есть (проверено по коду/схеме)

- Схема уровня 1.1 (`tools/schemas/level_schema_1_1.json`): `format_version`, `meta`, `world`, `static_geometry`, `props`, `gates`, `checkpoints`, `spawn_points`, `triggers`, `colliders`, `audio_emitters`, `race`, `nav`, `editor_hints`, `track`.
- Мир: `bounds`, `geometry_mode` (`bsp`/`grid`), `grid` (`cell_size_m`, `pvs_mode`, `pvs_eye_height_m`), `sky` (gradient/skybox, sun, clouds, stars), `fog`, `ambient`, `lightmap` (page_size, format `rgb565`, max_pages, default_luxels_per_meter, bounce), `out_of_bounds` (hard_wall, warning, respawn).
- Материалы: `id`, `variant` (`lightmap`/`vertexlit`/`prop`), `tint`, `uv_scale`, `uv_offset`, `alpha_ref`, `emissive`, `diffuse`, `detail` (`.mttex`).
- Коллайдеры: `box`, `convex` (4–128 вершин, локальное пространство), `trimesh` (`mesh` ref), флаги `solid`, `one_way`, `kill`, `water`, `no_drone`, материал `friction`/`restitution`/`surface` (concrete/metal/wood/dirt/grass/plastic/glass/carpet).
- Бинарник `.mtlvl` v1: 16 секций (в `race_ring`), `LMPI`/`LMPD`, `MATL.diffuse_tex/detail_tex`, `MESD` (LOD0), `SURF`, `PROP`, `GRID`, `TEXI`, `TEXD`.
- `.mtmesh` v1: magic `MTMSH`, версия/header, vertex_format, vertex_count 1..60000, LOD 1..3, AABB, LOD-таблица, индексы uint16, позиции/UV, file_hash.
- `.mttex` v1: magic `MTTEX`, форматы 0/1/2/7 (RGBA8/RGB565/DXT1/R8), мипы.
- Инструменты: `tools/mtool.py` (`gen-texture`, `gen-mesh`, `validate`, `compile`, `bake-lightmaps`, `bake-level`, `info`, `check-source`, `preview`), `tools/mtgen/` (процедурные примитивы), `tools/mtbake/` (запекание световых карт).

### 4.2. Пробелы для полноценных локаций

| # | Пробел | Почему важен для FPV-локаций | Текущее состояние | Что нужно |
|---|---|---|---|---|
| G1 | Нет импорта внешних мешей (OBJ/glTF/FBX/PLY) | Без импорта нельзя использовать Blender/Godot/фотограмметрию | `mtlvl_build.py` читает только `.mtmesh`; `mtgen` генерирует примитивы кодом | Конвертер `OBJ/glTF → .mtmesh` (с децимацией, нормализацией координат, AABB, LOD, uint16-индексами) |
| G2 | Нет импорта изображений в `.mttex` из PNG | Текстуры для handmade-локаций/фотограмметрии нечем упаковать | `gen-texture` генерирует процедурные текстуры; `.mttex` только собирается из спеки | `mtool pack-texture`/`png2mttex` (RGBA8/RGB565/DXT1/R8, мипы, resize/atlas) |
| G3 | Нет нормалей/спекуляра/шероховатости/прозрачности | Ретро-пайплайн GL 2.1/WebGL1, но современные материалы хочется упрощать | Только diffuse/detail + tint/emissive/alpha_ref; `research/05` фиксирует ретро-шейдер без PBR | Либо запекать свет/детали в diffuse, либо добавить лёгкие карты (normal/alpha) в шейдер — отдельный ADR |
| G4 | Нет воды | FPV-локации часто у воды | `research/05`: вода не предусмотрена; в схеме есть флаг `water` у коллайдера, но нет water-объёма/шейдера | Water volume + простой шейдер (или отложить как post-MVP) |
| G5 | Нет растительности/инстансинга | Леса/трава — основа outdoor-лок | Каждый PROP = draw call, merge/инстансинг не реализованы | Инстансинг/батчинг по материалу + billboard/cross-quad растительности |
| G6 | LOD ограничен | Большие локации не влезают в бюджет | Компилятор экспортирует только LOD0; LOD-цепочка пропов не экспортируется | Полная LOD-цепочка в `MESI.lod_next` для пропов/статики |
| G7 | Нет merge статики | 250 draw calls — жёсткий предел; каждая SURF/PROP = 1 DC | `merge_static_props=false`, `detail_props=false` | Merge/батчинг статических пропов на этапе компиляции |
| G8 | Нет встроенного рельефа/heightmap | Фотограмметрия/ГИС-данные дают heightmap/меш | `geometry_mode=grid`, рельеф — обычный `.mtmesh` из `gen` | Генератор рельефа из heightmap (PNG/R16) + триангуляция с LOD/квадродеревом |
| G9 | Collision mesh неполноценно | Полёты вокруг сложной геометрии | Схема поддерживает `trimesh`, но валидатор V-37 предупреждает о пропуске mesh-коллайдеров; на практике используются box-коллайдеры | Проверка/поддержка trimesh/BVH в рантайме, автоматическая генерация коллайдеров из меша |
| G10 | Нет аудио/ветра/навигации в MVP | Атмосфера и геймплей | `audio_emitters`, `wind_volumes`, `nav` пустые | Отложено до соответствующих этапов |
| G11 | Нет редактора уровней / визуального размещения | «Мышкой» пока только вне FuckPV | `mtool preview` — 2D-превью; `editor_hints` в схеме есть | Внешний редактор (Blender/Godot) + импорт; либо собственный редактор (post-MVP) |
| G12 | Детерминизм компиляции и бюджеты | CI/golden | Уже реализовано (`canonical_json`, `source_hash`, golden) | Сохранить при добавлении импорта |

---

## 5. Математика и бюджеты

- **Децимация фотограмметрии:** типичный dense mesh 200k–2M tris → целевой вклад на локацию 50–100k tris (жёсткий лимит 150k). Например, 1M-меш нужно уменьшить в 10–20 раз; сохранять силуэт и UV, запекать детализацию в diffuse-атлас 512²/1024² DXT1.
- **Текстуры:** 512² DXT1 ≈ 174 776 Б; 20 текстур ≈ 3.5 МБ (лимит 64 МБ). Атлас 1024² DXT1 ≈ 699 КБ.
- **Draw calls:** ≤150–200 видимых SURF+PROP; при 250 DC и 40–60 FPS нужен merge/инстансинг, иначе крупная локация упирается в CPU.
- **Lightmap:** ≤8 страниц 512² RGB565; 1 страница = 524 288 Б; для больших локаций 6–8 страниц (4 МБ).
- **Снимки:** при перекрытии 60–80 % число снимков ≈ (площадь поверхности / площадь кадра) × (1/перекрытие) × (1 + запас на хаотичность). Для участка 100×100 м при съёмке с высоты 30 м и кадре ~30×20 м: ~ (10 000/600) × 2.5–4 ≈ 42–67 кадров на один проход, с 3 высотами/ракурсами — 120–200+; для зданий обычно 300–500+.

---

## 6. Данные и форматы

- **`.mtmesh` v1** (по `tools/mtlvl_build.py:1244-1350`): заголовок 88 Б (magic, version, header_size, vertex_format, vertex_count, lod_count, flags, AABB, offsets), LOD-таблица (16 байт/уровень), индексы, вершины (позиция + UV; для формата с нормалями — нормали), хеш файла. `vertex_count` ≤ 60 000 → большие меши надо резать на куски или использовать несколько SURF/PROP.
- **`.mttex` v1**: magic `MTTEX`, формат 0 (RGBA8), 1 (RGB565), 2 (DXT1), 7 (R8), мипы.
- **`level.json`/`level.yaml`**: источник правды; `format_version` 1.1; ссылки `mesh://...mtmesh`, `tex://...mttex`, `prefab://...`; компиляция `mtool compile`; проверка `check-source`.
- **Конвертер (проект):** вход OBJ/glTF + PNG; выход `.mtmesh` + `.mttex` + фрагмент `level.json` (static_geometry/props + materials); нормализация в Y-up, -Z forward, метры; оси Blender (Z-up, -Y forward) → mtlvl (Y-up, -Z forward) с поворотом.

---

## 7. Производительность

- Текущие локации далеки от лимитов: `race_ring` 5 776 tris / 77 объектов, `bando` 11 842 tris / 111 объектов; запас по tris большой, узкое место — draw calls и загрузка CPU/GPU на старых GPU (9600 GT: ~10 FPS 1080p в `race_ring`/`bando`, см. `docs/current_research/09_9600gt_perf/report.md`).
- Импорт handmade/фотограмметрической локации быстро упрётся в 250 DC и 150k tris; обязательны децимация, атласы, merge/инстансинг и LOD.
- Оценка времени конвертации: OBJ 100k tris → `.mtmesh` (Python) — секунды; децимация в Blender (Decimate) — секунды–минуты; SfM COLMAP для 200–500 фото на GPU 8–12 ГБ — десятки минут–часы (оценка, зависит от разрешения/плотности).

---

## 8. Детерминизм и надёжность

- Импорт внешних мешей должен сохранять детерминизм: фиксированные порядок вершин/индексов, округление координат, сортировка материалов, фиксированный LOD-алгоритм и хеш исходников.
- Фотограмметрия недетерминирована (SfM), поэтому в репозиторий коммитятся подготовленные `.mtmesh`/`.mttex`/`level.json` и golden-хеши; исходные фото — нет.
- Реверс-инструменты не должны становиться зависимостью сборки: только разовые конвертеры/скрипты.

---

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Конвертер OBJ/glTF → `.mtmesh` окажется сложнее ожидаемого (нормали, материалы, LOD, 60k лимит) | Высокая | Среднее | Начать с OBJ (простой формат), затем glTF; резать меш на части; тесты на эталонных моделях |
| Юридические претензии из-за реверса проприетарных карт | Средняя | Высокое | Только открытые/CC-карты и собственная пересборка; не публиковать извлечённые ассеты |
| AGPL у ODM | Средняя | Среднее | Использовать как отдельный локальный инструмент, не встраивать; предпочесть COLMAP (BSD) |
| «Хаотичные» снимки не соберутся в SfM | Высокая | Среднее | Требовать перекрытие 60–80 %, 3 высоты, неподвижные объекты, масштабный маркер; комбинировать с ручной доработкой в Blender |
| Бюджеты mtlvl (tris/DC/VRAM) при импорте | Высокая | Высокое | Децимация, атласы, merge/инстансинг, LOD; валидатор уже проверяет лимиты |
| Отсутствие PBR/нормалей даст «плоский» вид | Средняя | Среднее | Запекать свет/детализацию в diffuse/lightmap; принять ретро-стиль |
| Нейро-инструменты (NeRF/3DGS) несовместимы с GL 2.1/WebGL1 | Высокая | Низкое | Использовать только как промежуточный этап с экспортом в mesh+текстуры |

---

## 10. Рекомендации и план проверки/внедрения

1. **P0 — конвертер внешних ассетов.** Реализовать `tools/mtool.py import-mesh` (OBJ → `.mtmesh`) и `pack-texture` (PNG → `.mttex`, DXT1/RGB565/RGBA8/R8, мипы), затем импорт glTF (позиции/UV/материалы/группы). Проверка: собрать тестовую локацию из Blender-сцены (10–20 объектов, 1–2 текстуры) и прогнать `validate`/`compile`/`preview`.
2. **P0 — пайплайн Blender → mtlvl.** Регламент: соглашение осей (Z-up/-Y → Y-up/-Z), масштаб 1 единица = 1 м, именование объектов = id, материалы = diffuse/detail, разбиение мешей >60k вершин, децимация до бюджета. Проверить на реальной сцене «двор + ангар» (аналог `bando`).
3. **P1 — рельеф.** Добавить генератор `heightmap (PNG/R16) → .mtmesh` с триангуляцией/квадродеревом и LOD; это закрывает и фотограмметрию, и ГИС-данные, и ручной рельеф.
4. **P1 — LOD и merge.** Реализовать экспорт LOD-цепочек пропов в `MESI.lod_next` и merge статических пропов (или инстансинг), иначе крупные handmade-локации не пройдут 250 DC.
5. **P1 — коллизии.** Поддержать `trimesh`-коллайдеры в рантайме и автогенерацию упрощённых коллайдеров из меша; проверить V-37.
6. **P2 — вода/растительность/инстансинг** — по мере роста контента; отдельный ADR на water-шейдер и billboard-растительность.
7. **P2 — SfM-пайплайн.** Инструкция: съёмка (перекрытие 60–80 %, 3 высоты, масштабный маркер) → COLMAP/Meshroom → чистка в Blender → децимация/запекание → `import-mesh` → `level.json`. Прогнать на тестовом объекте (здание/памятник) с 100–300 фото из открытых источников (с соблюдением лицензий).
8. **P2 — реверс.** Изучать только открытые карты (Workshop с CC-лицензией, открытые GitHub-карты Velocidrone) и собственную пересборку; юридическая памятка — в этом отчёте; не использовать проприетарные ассеты.
9. **Метрики приёмки:** тестовая handmade-локация ≤150k tris, ≤200 видимых объектов, ≤64 МБ текстур, ≤8 lightmap-страниц, ≥30–60 FPS на целевом GPU; время конвертации сцены из Blender ≤5 мин.

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение.

---

## 11. Источники

**Проверено (локальный репозиторий, дата обращения 2026-12-23):**
- `tools/schemas/level_schema_1_1.json` — состав схемы 1.1, поля world/static_geometry/props/colliders/material_ref.
- `tools/mtlvl_build.py:66-67,1244-1350` — `.mtmesh`/`.mttex` магические сигнатуры и валидация формата; отсутствие импорта OBJ/glTF.
- `tools/mtgen/` — процедурный генератор мешей (`meshbase.py`, `meshspec.py`, `meshes.py` и др.).
- `levels/race_ring/README.md`, `levels/bando/README.md` — бюджеты и состав уровней.
- `docs/adr/ADR-029-stage3-levels-schema-props-materials-bounds.md` — решения по схеме 1.1, бюджетам, merge/detail_props.
- `docs/current_research/01_levels_common/report.md` — инвентаризация пайплайна и пробелов mtool.
- `research/05_graphics_levels/report.md` — ограничения ретро-рендера (GL 2.1/WebGL1, вода отсутствует, lightmap RGB565 и т.д.).
- `docs/current_research/09_9600gt_perf/report.md` — производительность на старом GPU.

**Проверено по официальным страницам/репозиториям (веб-поиск, выдержки, дата обращения 2026-12-23):**
- Blender FAQ / архив «GPL for artists»: https://www.blender.org/support/faq ; https://web.archive.org/web/20130301132440/http://www.blender.org/education-help/faq/gpl-for-artists — GPL не распространяется на созданные/экспортированные модели.
- Blender glTF 2.0 manual: https://docs.blender.org/manual/en/4.2/addons/import_export/scene_gltf2.html
- Godot License (MIT): https://godotengine.org/license
- Godot exporting 3D scenes: https://docs.godotengine.org/en/4.4/tutorials/assets_pipeline/exporting_3d_scenes.html
- Cyclops Level Builder (MIT): https://godotengine.org/asset-library/asset/5532
- TrenchBroom: https://trenchbroom.github.io/ ; https://github.com/TrenchBroom/TrenchBroom — GPLv3+, экспорт `.obj`, 3D/2D-вью.
- COLMAP: https://github.com/colmap/colmap (новый BSD), https://colmap.github.io/faq.html (CUDA для dense).
- Meshroom (MPLv2): https://github.com/alicevision/Meshroom ; https://meshroom-manual.readthedocs.io/en/latest/about/licenses/licenses.html
- OpenDroneMap (AGPL-3.0): https://github.com/OpenDroneMap/ODM/blob/master/LICENSE
- Nerfstudio (Apache-2.0): https://github.com/nerfstudio-project/nerfstudio
- gsplat (Apache-2.0): https://github.com/nerfstudio-project/gsplat (arXiv:2409.06765)
- Instant-NGP: https://github.com/NVlabs/instant-ngp
- TRELLIS (MIT): https://github.com/microsoft/TRELLIS ; TripoSR (MIT): https://github.com/VAST-AI-Research/TripoSR
- AssetRipper: https://github.com/AssetRipper/AssetRipper ; AssetStudio (форк): https://github.com/Razviar/assetstudio ; UABEA: https://github.com/nesrak1/UABEA
- Liftoff Workshop: https://steamcommunity.com/workshop/browse/?appid=410340 (25 482 записи, из них 7 958 Track — по выдержке страницы)
- Velocidrone manual (Track Editor): https://velocidrone.co.uk/desktop_manual ; пример открытой карты: https://github.com/andrejrs/Bubanj-Bando---VelociDrone-custom-map
- Ориентиры по снимкам (вторичные): https://replica3d.xyz/blog/how-many-photos-photogrammetry ; https://3dx.info/photogrammetry-photo-overlap-percentage
- TRELLIS.2-4B (MIT): https://huggingface.co/microsoft/TRELLIS.2-4B

**Не проверено (оценка/предположение):**
- Точные требования VRAM/RAM для Nerfstudio/Instant-NGP/COLMAP на конкретных наборах — зависят от разрешения и числа фото; нужны замеры на целевом ПК.
- Точные объёмы и формат карт Liftoff/Velocidrone (кроме `.trk` и Workshop) — требует установки и легального изучения открытых карт.
- Условия EULA конкретных симуляторов и применимость ст. 1270/1299 ГК РФ к каждому сценарию — нужна отдельная юридическая проверка; в отчёте дана общая рамка.
- Реальная производительность импортированной handmade-локации на целевом GPU — после реализации конвертера.
- Данные по OpenSCAD, SketchUp, MagicaVoxel, Fumefx/другим редакторам — не проверялись детально.

## Приложения

- Детальный разбор пробелов `mtlvl` с ссылками на код: `docs/current_research/11_creative_research/mtlvl_gap_analysis.md`.

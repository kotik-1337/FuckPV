# 03-creative-research — Воссоздание местности по хаотичным снимкам из открытых источников с ИИ и перенос в mtlvl

**Роль:** Deep Researcher
**Дата:** 2026-12-23
**Статус:** review
**Якоря:** `docs/PRODUCT_DECISIONS.md`, `research/CONSTRAINTS.md` §0–§2,
`docs/current_research/01_levels_common/report.md`, `01_dcc_to_mtlvl-creative-research/report.md`,
`tools/mtlvl_build.py` (1.5.0), `tools/mtlvl_schema.py`, `tools/mtbake/`, `tools/mtool.py`,
`levels/race_ring/level.yaml`, `levels/bando/level.yaml`.
**Рабочая папка:** `docs/current_research/03_photo_ai_reconstruction-creative-research/`

Краткий вывод: воссоздание локации по хаотичным открытым снимкам возможно без проприетарного
платного софта; рабочий бесплатный стек — **COLMAP (BSD-3) + ALIKED/LightGlue (ONNX) для сложных
ракурсов/освещения → Meshroom/AliceVision (MPL-2.0) или OpenMVS (AGPL-3.0) для меша →
CloudCompare/MeshLab (GPL) + Instant Meshes (BSD-3) для чистки/децимации → конвертер Q1 →
`.mtmesh`/`.mttex`/`level.yaml` → `.mtlvl`**. По геометрии перекрытия 60 % бокового / 80 %
фронтального (проверено в Meshroom Manual) для объекта 3–10 м требуется **25–60 кадров**,
для здания/ангара 10–40 м — **60–150**, для участка 50–200 м — **150–500**; при хаотичном
наборе из открытых источников запас по кандидатам ×2–4 (отбор по EXIF/качеству/перекрытию).
3D Gaussian Splatting (Inria, non-commercial) и DUSt3R/MASt3R (CC BY-NC-SA 4.0) **нельзя**
встраивать в GPL-3.0 продукт, но допустимы как внешние инструменты генерации при
соблюдении некоммерческих условий; для продакшн-пайплайна безопаснее COLMAP/Meshroom/OpenMVG.

---

## 1. Вопросы и рамка исследования

- **Тема:** реконструкция местности по снимкам из открытых источников (разные ракурсы,
  освещение, объективы — «хаотичные»), количество требуемых снимков, упор на бесплатные
  ИИ-инструменты (локально / легко в облаке) и перенос результата в `.mtlvl`.
- **Вопросы:** какие открытые источники и лицензии; сколько снимков и при каком перекрытии;
  какие бесплатные ИИ/фотограмметрические инструменты и их требования к железу; как
  нормализовать хаотичный набор; как перенести меш в `mtlvl` с соблюдением budgets.
- **Входит в рамки:** количественные оценки по числу кадров (с выводом формул), таблица
  инструментов с проверенными лицензиями, рецепт обработки, узкие места пайплайна `mtlvl`.
- **Не входит:** конкретный сбор/скачивание фото, добавление бинарников в репозиторий,
  изменения кода, juridical оценка конкретных фото (требуется per-file проверка лицензий).
- **Метод:** официальная документация COLMAP (`colmap.github.io/faq.html`) и Meshroom
  (`meshroom-manual.readthedocs.io`), LICENSE-файлы и GitHub REST API (2026-12-23),
  исходники пайплайна `mtlvl`; проверенные числа отделены от расчётных оценок (§11).

## 2. Выводы

| # | Вывод | Значение/факт | Источник |
|---|---|---|---|
| 1 | Проверенное правило перекрытия | **Side overlap ≥60 %, frontal overlap ≥80 %**; не менять фокусное расстояние, без вспышки, без съёмки с одной точки, объект заполняет кадр | `meshroom-manual.readthedocs.io/.../capturing/capturing.html` (2026-12-23) |
| 2 | Оценка числа кадров (расчёт по §5) | объект 3–10 м: **25–60**; здание/ангар 10–40 м: **60–150**; участок 50–200 м: **150–500**; ландшафт >200 м: **500–2000+** или DEM/аэро | расчётная оценка из п.1 + геометрия FOV |
| 3 | Для «хаотичных» наборов нужен запас | из-за отбраковки размытия/пересвета/несвязных компонент: **×2–4 кандидатов** от расчётного числа; минимальная связность графа SfM — каждый кадр с ≥2–3 общими следами с соседями | инженерная оценка + COLMAP FAQ («Increase number of matches») |
| 4 | COLMAP умеет работать с хаосом | **ALIKED / LoMa** — обученные дескрипторы для «limited view overlap, little texture, drastic illumination changes» (нужен ONNX); **LightGlue** — нейроматчер для «large viewpoint or illumination changes»; SIFT — базовый при умеренном перекрытии | `https://colmap.github.io/faq.html` (2026-12-23) |
| 5 | EXIF/GPS реально используются | COLMAP автоматически читает EXIF orientation (гравитация) и GPS pose priors; `--Mapper.use_prior_position 1`, `model_aligner` (≥3 изображения, ECEF/ENU); `SIMPLE_RADIAL`/`OPENCV`/`FISHEYE` модели камеры | `https://colmap.github.io/faq.html` (2026-12-23) |
| 6 | VRAM SfM (проверенная формула) | `4·num_matches² + 4·num_matches·256` байт для SIFT; при `max_num_matches=10000` ≈ **400 МБ** GPU; без CUDA SfM работает на CPU (медленнее, больше RAM), dense MVS требует CUDA или внешний MVS | `https://colmap.github.io/faq.html` (2026-12-23) |
| 7 | Лицензии ядра фотограмметрии | COLMAP **BSD-3-Clause**; Meshroom/AliceVision **MPL-2.0**; OpenMVG **MPL-2.0**; OpenSfM **BSD-2-Clause** (archived); openMVS **AGPL-3.0**; Instant Meshes **BSD-3-Clause** | `api.github.com` + LICENSE-файлы (2026-12-23) |
| 8 | ИИ-модели: безопасные vs ограниченные | `cvg/LightGlue` **Apache-2.0**, `DepthAnything/Depth-Anything-V2` **Apache-2.0**, `facebookresearch/sam2` **Apache-2.0**, `facebookresearch/dinov2` **Apache-2.0**, `YvanYin/Metric3D` **BSD-2-Clause**; `naver/dust3r`, `naver/mast3r` **CC BY-NC-SA 4.0**; `magicleap/SuperPoint`, `SuperGlue` **non-commercial**; `graphdeco-inria/gaussian-splatting` **research-only, non-commercial** | `api.github.com` + LICENSE (2026-12-23) |
| 9 | Ограничения `.mttex` | fmt 0/1/2/7, **64–1024 px** степень двойки, 1–11 mip, xxHash64; ≤64 МиБ текстур, ≤2048 ссылок | `tools/mtlvl_build.py:70-73,1351-1379`; `tools/mtlvl_schema.py:84-102` |
| 10 | Материалы уже связываются с текстурами | `MATL.diffuse_tex`/`detail_tex` резолвятся при `--asset-dir` и `tex://...` | `tools/mtlvl_build.py:1671-1689` |
| 11 | Источники фото требуют per-file лицензии | Wikimedia Commons: авторские права у авторов, файлы под CC BY / CC BY-SA / PD; нужны атрибуция, указание лицензии и лицензирование производных для ShareAlike | `commons.wikimedia.org/wiki/Commons:Reusing_content_outside_Wikimedia` (2026-12-23) |

## 3. Альтернативы и сравнение

### 3.1 Инструменты (проверенные лицензии, 2026-12-23)

| Инструмент | Лицензия | Назначение | Локально (домашний ПК) / облако | Выход | Вердикт |
|---|---|---|---|---|---|
| **COLMAP** (13 523★, push 2026-12-23) | **BSD-3-Clause** (`LICENSE`) | SfM + MVS + Poisson/Delaunay + `mesh_texturer` | CPU/RAM ≥16 ГБ; CUDA-GPU 6–12 ГБ для dense; готовые бинари/Python `pycolmap`; Colab/Docker | sparse/dense `.ply`, textured mesh | **Основной выбор** |
| **Meshroom / AliceVision** (13 233★) | **MPL-2.0** (`LICENSE-MPL2.md`) | node-based пайплайн: `LdrToHdrCalibration`, `ColorCheckerCorrection`, `LightingEstimation`, `ImageMasking`, `Split360Images`, `MeshDecimate`, `Texturing`, `ExportMeshUSD` | NVIDIA GPU (CUDA), Windows/Linux/Docker; `meshroom_batch`/`meshroom_compute` CLI | `.obj`/`.ply`/`.usd` + текстуры | **Лучший для хаотичного освещения** |
| **OpenMVG** (6 633★) + **openMVS** (4 368★) | MPL-2.0 + **AGPL-3.0** | глобальный SfM + MVS | C++/CLI, CPU/GPU | `.ply`/`.obj` | Запасной; **AGPL-3.0** опасен при встраивании в код |
| **OpenSfM** (3 836★, archived) | BSD-2-Clause (`LICENSE`) | SfM для уличных/геотагированных наборов | Python CLI | JSON/PLY | Ограничен: архив, нет MVS |
| **CloudCompare** (4 957★) / **MeshLab** (5 983★) | GPL (ядро) / GPL-3.0 | чистка облаков, децимация, нормали, ре-топология | Локально, CPU/RAM | `.ply`/`.obj` | **Внешние утилиты** (не встраивать в GPL-продукт без проверки) |
| **Instant Meshes** (6 365★) | BSD-3-Clause (`LICENSE.txt`) | быстрая quad-ретопология | Локально, CPU | `.obj` | Для приведения к бюджету tris |
| **Nerfstudio** (12 389★) / **instant-ngp** (17 642★) | Apache-2.0 / **NVIDIA Source Code License** | NeRF-реконструкция | CUDA GPU 8–24 ГБ | mesh/checkpoint | Экспериментально; экспорт меша и качество на хаосе — прототип |
| **3D Gaussian Splatting** (Inria) | **Research/non-commercial** (`LICENSE.md` §3, §5) | 3DGS | CUDA GPU ≥12 ГБ | `.ply` (Gaussian) | **Не для дистрибуции**, только оценка/внутренний инструмент при соблюдении лицензии |
| **DUSt3R / MASt3R** (7 438★ / 3 203★) | **CC BY-NC-SA 4.0** | безкалибровочная 3D-реконструкция по парам/наборам | CUDA GPU ≥12–24 ГБ | 3D-точки/камеры | Некоммерческое использование; не встраивать в код |
| **Depth Anything V2** (9 400★), **SAM 2** (20 411★), **DINOv2** (13 660★), **LightGlue** (4 949★), **Metric3D** (2 364★) | Apache-2.0 / BSD-2-Clause | монокулярная глубина, сегментация динамики, признаки, метрическая глубина | локально PyTorch/CUDA или Colab/Kaggle | карты глубины/маски/дескрипторы | **Безопасно как внешний препроцесс** |
| RealityCapture / Polycam / Luma AI | проприетарные / freemium | коммерческая фотограмметрия | облако/Desktop | mesh | Не бесплатные / условия облака проверять отдельно |

**Ключевой вывод по лицензиям:** для GPL-3.0-or-later продукта безопасно
использовать **внешние** утилиты с любой лицензией (результат — геометрия/текстуры уровня,
а не их код), но **встраивать в репозиторий/бинарь** можно только BSD/MIT/Apache/MPL-код
(MPL-2.0 — file-level copyleft; AGPL-3.0 и research/non-commercial — исключить).
Отдельно: фото Wikimedia Commons под CC BY-SA требуют атрибуции и ShareAlike для производных;
предпочтительны **CC0 / PD / собственные снимки** (`commons.wikimedia.org` «Reusing content outside Wikimedia»).

### 3.2 Источники снимков

| Источник | Лицензия/доступ (проверено) | Пригодность для хаотичной реконструкции |
|---|---|---|
| Wikimedia Commons API (`commons.wikimedia.org`) | per-file CC BY / CC BY-SA / CC0 / PD; атрибуция обязательна для CC BY | Высокая: geosearch + EXIF + категории; но разный фокус/освещение → требуется отбор |
| Flickr CC / Openverse | per-file CC; атрибуция | Средняя: много дублей/низкого разрешения |
| Mapillary / KartaView (OpenStreetMap-экосистема) | данные/снимки под открытыми лицензиями (проверить условия API/атрибуцию отдельно) | Высокая для уличной/дорожной геометрии; последовательные кадры, но движущиеся объекты |
| Copernicus DEM / SRTM / ASTER GDEM | открытые данные (проверить конкретный продукт/версию) | Основа для рельефа и абсолютного масштаба (≥3 опорные точки для `model_aligner`) |
| Google Street View | **ToS ограничивает массовую загрузку/переиспользование** | Не рекомендуется без отдельной правовой проверки |

## 4. Анализ/архитектура/механизмы

### 4.1 Почему «хаотичные» снимки ломают классический SfM и что с этим делать

| Проблема хаоса | Механизм отказа | Смягчение (проверенное/рекомендуемое) |
|---|---|---|
| Разное освещение (день/закат/ночь, пересвет) | SIFT/LoG-дескрипторы несовпадают, падает inlier ratio | **ALIKED/LoMa + LightGlue** (`colmap.github.io/faq.html`); `LdrToHdrCalibration`/`ColorCheckerCorrection` в Meshroom; отбор по гистограмме/экспозиции |
| Разные объективы/дисторсия/зум | нарушается модель одной камеры; `FULL_OPENCV` переобучается при малом числе кадров | группировка по EXIF `FocalLength`/`LensModel` + `camera_id` (share intrinsics), простейшая адекватная модель `SIMPLE_RADIAL`→`OPENCV`→`FISHEYE` (>120°); дедисторсия на предпроцессе |
| Разные разрешения/ориентации | несовпадение intrinsic | EXIF orientation читается COLMAP автоматически; ресайз к общему разрешению (например, ≤1600 px по длинной стороне) |
| Малое перекрытие / разреженный граф | SfM распадается на подмодели | `vocab_tree_matcher` + `model_merger` + повторный global BA; досъёмка «мостиковых» кадров; цель ≥60 % side / ≥80 % frontal |
| Движущиеся объекты (люди, авто, листва) | ложные соответствия, «призраки» в MVS | `ImageMasking` (Meshroom) / `SAM 2` (Apache-2.0) / `Depth Anything V2` для масок + `mask_path` в COLMAP; съёмка в пасмурную погоду (Meshroom Capturing) |
| Гладкие стены/небо/земля без текстуры | нет отличительных точек для триангуляции | поднять resolution (`--PatchMatchStereo.max_image_size`), `window_radius`, `DSP-SIFT`/affine shape, внешние метрические глубины (Metric3D) как prior |
| Нет масштаба/геореференции | модель в произвольных единицах | EXIF GPS → `--Mapper.use_prior_position 1` (default σ=1 м), `model_aligner` (≥3 кадров, ECEF/ENU), либо известный эталон 3 м |

### 4.2 Рекомендуемый рецепт (локально на домашнем ПК / в бесплатном облаке)

1. **Отбор и сегментация источника (ИИ-препроцесс, Apache-2.0):** собрать кандидатов по
   гео/тегу/категории → отбросить размытые/пересвеченные/дубли (резкость Laplacian,
   гистограмма, pHash) → кластеризовать по EXIF `FocalLength`/времени/освещению →
   `SAM 2` для масок людей/авто/неба, `Depth Anything V2` для оценки правдоподобия глубины.
2. **SfM:** COLMAP `feature_extractor` (`SIFT` при хорошем перекрытии; `ALIKED` + `LightGlue`
   при «хаосе»; `--ImageReader.camera_mode` по группам камер) → `vocab_tree_matcher` /
   `exhaustive_matcher` (до ~200 кадров) → `mapper` с `--Mapper.use_prior_position 1` при
   наличии GPS → при распаде `model_merger` + `bundle_adjuster`.
3. **Dense / mesh:** `image_undistorter` → `patch_match_stereo` (CUDA; при нехватке VRAM
   снизить `max_image_size`, `num_samples`, `__auto__, 10` вместо 30 источника; TDR-таймаут
   на Windows) → `stereo_fusion` → Poisson/Delaunay meshing; альтернатива — Meshroom
   (`Meshing` → `MeshDecimate` → `Texturing`) или openMVS (AGPL-3.0, только внешний запуск).
4. **Калибровка/чистка (внешние утилиты):** `CloudCompare`/`MeshLab` — удалить «плавающие»
   фрагменты, выровнять пол по нормали/gravity (`model_orientation_aligner`), привязать
   масштаб по DEM/эталону; `Instant Meshes` — ретопология под бюджет.
5. **Семантика и перенос в `mtlvl`:** см. §6.

**Оборудование (оценка по documented VRAM-режиму COLMAP, §2 п.6 и FAQ):**
- SfM/Feature: CPU 4–8 ядер, RAM 16–32 ГБ, GPU CUDA 6–8 ГБ (при `max_num_matches=10000` ≈400 МБ, но при 20k ≈1,6 ГБ);
- Dense MVS: CUDA 8–12 ГБ для 100–300 кадров ≤1600 px; 16–24 ГБ для 500+; без CUDA — CPU-месяцы/внешний MVS;
- NeRF/3DGS/DUSt3R: CUDA 12–24 ГБ, но лицензионные ограничения (§3.1).
- Бесплатное облако: Google Colab (T4/L4, сессионные лимиты), Kaggle Notebook (30 ч/нед, GPU),
  Hugging Face Spaces (CPU/ограниченный GPU) — пригодны для пакетного SfM/MVS без хранения
  персональных фото; конкретные квоты на 2026-12-23 не проверялись (§11).

## 5. Математика и алгоритмы: «сколько снимков»

Проверенная база — **side overlap ≥60 %, frontal overlap ≥80 %** (`Meshroom Capturing`).
Ниже — вывод оценок для камеры с горизонтальным углом обзора `α` и вертикальным `β`.

**Обход объекта по кругу (side overlap `o_s = 0.60`):**
при дистанции `D` ширина покрытия на объекте `w = 2·D·tan(α/2)`, шаг между позициями
`Δ = (1−o_s)·w = 0.4·2D·tan(α/2)`. Число позиций на одном кольце:

`N_ring ≈ 2πD / Δ = π / (0.4·tan(α/2))` — **не зависит от D**.

| α (эквивалент фокусного на full-frame) | `N_ring` | 3 высотных кольца (0°/25°/50°) |
|---|---|---|
| 60° (≈35 мм) | ≈14 | ≈42 кадра |
| 75° (≈28 мм) | ≈10,5 | ≈32 кадра |
| 90° (≈24 мм) | ≈8 | ≈24 кадра |

**Проход по площадке/ленте (frontal overlap `o_f = 0.80`):**
при высоте `H` над поверхностью и `β` покрытие вдоль маршрута `2H·tan(β/2)`, шаг
`Δ = 0.2·2H·tan(β/2)`, число кадров на полосу длины `L`: `N_strip ≈ L / Δ + 1`.
Пример: `L=100 м, H=20 м, β=45°` → `Δ≈3,31 м` → `≈31 кадр/полоса`; 3 полосы с боковым
перекрытием → **≈93 кадра** (+пара поперечных «крестовых» проходов для связности).

**Итоговая таблица оценок (расчёт + инженерная поправка на детализацию/хаос):**

| Масштаб сцены | Кадров при контролируемой съёмке (расчёт) | Кандидатов из открытых источников (оценка ×2–4) | Дополнительно |
|---|---|---|---|
| Объект/ворота 3–10 м | 25–60 | 50–200 | 360° + 3–5 колец по высоте, эталон 1–3 м |
| Здание/ангар 10–40 м | 60–150 | 150–500 | обход вокруг + интерьер при необходимости |
| Участок/локация 50–200 м | 150–500 | 300–1500 | DEM GPS-приоры, разбиение на кластеры (CMVS/тайлы) |
| Ландшафт >200 м | 500–2000+ | — | лучше DEM (Copernicus/SRTM) + ортофото, SfM для отдельных объектов |

**Минимальный порог связности (эвристика):** каждый кадр должен иметь ≥3–5 общих
feature tracks с соседним и ≥2 соседями в графе совпадений; при распаде на подмодели
(`COLMAP` создаёт несколько `sparse/`) нужны «мостиковые» кадры или `model_merger`.
**Влияние хаоса на число кадров:** ALIKED/LightGlue повышают inlier ratio при смене
освещения/ракурса (`colmap.github.io/faq.html`), но **не отменяют** требование физического
перекрытия: при 20 % вместо 60 % число кадров растёт примерно в 3 раза и растёт риск
распада SfM.

## 6. Данные и форматы: перенос в `mtlvl`

| Этап | Формат | Ограничение/действие |
|---|---|---|
| Результат SfM/MVS | `.ply` / `.obj` / `.glb`, текстурный атлас | триангуляция, нормали, UV |
| Чистка/децимация | `.ply`/`.obj` (CloudCompare, MeshLab, Instant Meshes) | ≤150 000 tris в кадре, ≤400 000 в уровне (`tools/mtlvl_schema.py:86,90`) |
| Ассеты проекта | `.mtmesh` (LOD0 + таблица LOD), `.mttex` | `.mttex` fmt 0/1/2/7, **64–1024 px** степень двойки, 1–11 mip; ≤64 МиБ текстур, ≤2048 ссылок (`tools/mtlvl_build.py:70-73,1351-1379`) |
| Описание уровня | `level.yaml` + `level.json` (dual-format) | `static_geometry` (mesh, material, transform, lightmap, collision), `props`, `spawn_points`, `world.bounds/sky/fog/ambient`, `meta.license` (атрибуция фото!) |
| Компиляция | `mtlvl_build.py compile --asset-dir <dir> [--lightmap-dir <dir>]` | `MATL.diffuse_tex`/`detail_tex` резолвятся из `tex://...` (`1662-1701`), `SURF` 48 Б (`1934-1975`), `TEXI`/`TEXD` с бюджетом 64 МиБ (`1794`) |
| Свет | `.mtbs` / LMPI/LMPD | `mtbake` → `--lightmap-dir`; ≤8 страниц, RGB565/overbright |
| Проверка | `mtool preview --renderer ref\|map`, `mt_ref_render`, `mtlvl_schema.py` | V-05…V-10 (геометрия/коллизии), V-23…V-29, V-31/V-32, V-34, V-41 |

**Узкие места при переносе фотограмметрии:**
1. Текстуры MVS обычно 2k–8k → обязательна нарезка/даунскейл до ≤1024 px и атласизация (иначе
   `mtlvl_build.py:1365` отклоняет `.mttex`).
2. Число уникальных материалов/мешей после тайлинга легко даёт >250 draw calls → группировка
   по материалу, `prefab://` для повторов, V-25 до компиляции.
3. Коллайдеры фотограмметрического меша тривиально не строятся: требуется отдельный упрощённый
   `col_*` OBB/trimesh слой (V-05…V-10, V-37…V-39).
4. Освещение «запекается» в текстуры MVS под разным небом → необходимо привести к единому
   ретро-палитре/свету уровня (`world.sky/ambient`, `mtbake`), иначе швы между тайлами.
5. `SURF` пока не хранит индексный диапазон (`tools/mtlvl_build.py:1970-1973`) → каждый тайл
   отдельный draw call; для больших реконструкций нужен merge статики.

## 7. Производительность

- **Обработка (оценка, не замер):** 50–100 кадров 1600 px на CUDA 8 ГБ — COLMAP SfM ~10–30 мин,
  dense MVS ~30–120 мин; Meshroom того же порядка; 300+ кадров — часы и разбиение на кластеры
  (COLMAP FAQ рекомендует CMVS/кластеризацию и снижение `max_image_size`/`num_samples`).
- **Рантайм:** целевые budgets из `research/CONSTRAINTS.md` §2 — ≤250 draw calls,
  ≤150 000 tris в кадре, ≤64 МиБ текстур, 60+ FPS на GPU класса GT 8600. Фотограмметрический
  меш **обязан** проходить децимацию/LOD/атласизацию до попадания в `.mtlvl`.

## 8. Детерминизм и надёжность

- `source_hash` = `xxh64(canonical_json(source))` (`tools/mtlvl_schema.py:1850`), повторная
  сборка обязана быть байт-в-байт (V-31/V-32). ИИ-предобработка (SAM 2, Depth Anything V2)
  выполняется **вне** конвейера сборки уровня и фиксируется как версионированный артефакт
  (модель+веса+параметры+список входных файлов с хешами), а не перезапускается при каждом
  `mtlvl_build compile`.
- Для воспроизводимости: фиксировать версии COLMAP/AliceVision, seed/порядок кадров,
  `--ImageReader.camera_mode`, список отбракованных кадров; хранить только выжимки в репозитории
  (сырые фото и мегибайтные `.ply` не коммитить — `docs/DEEP_RESEARCHER.md` §2 п.3).
- Надёжность: проверять число зарегистрированных камер, reprojection error, connectivity
  графа SfM и долю inlier-совпадений **до** MVS; при распаде — досъёмка/мостиковые кадры,
  а не «замазывание» дыр в меше.

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Лицензия фото (CC BY-SA, несвободные/неизвестные) | Высокая | **BLOCKER** при публикации | Отбирать CC0/PD/свои; хранить per-file атрибуцию в `meta.license`/`LICENSES`; не использовать Google Street View без юр. проверки |
| Несовместимость лицензий ИИ-инструментов (3DGS, DUSt3R, MASt3R, SuperPoint/SuperGlue non-commercial) | Высокая | Высокое | Для кода продукта — только BSD/MIT/Apache/MPL; non-commercial инструменты — внешний запуск без встраивания |
| Недостаточное перекрытие в открытом наборе → распад SfM | Высокая | Высокое | Запас ×2–4 кадров, ALIKED/LightGlue, `model_merger`, досъёмка опорных точек |
| Нет абсолютного масштаба/привязки к деме | Средняя | Высокое | EXIF GPS + `--Mapper.use_prior_position 1`, `model_aligner`, эталонный объект/DEM |
| VRAM/TDR на домашнем CUDA | Средняя | Среднее | `max_image_size`, `num_samples`, `__auto__,10`, `TdrDelay` (`colmap.github.io/faq.html`), облако Colab/Kaggle |
| Превышение budgets `.mttex`/tris/draw calls | Высокая | Высокое | Атласизация ≤1024 px, децимация/LOD, тайлинг + проверка V-23…V-29/V-41 |
| «Запечённое» освещение и швы тайлов | Высокая | Среднее | Нормализация цвета/экспозиции (`LdrToHdr`/ColorChecker), единый свет уровня, `mtbake` |

## 10. Рекомендации и план проверки/внедрения

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение.

1. **Зафиксировать политику источников:** только CC0/PD/собственные снимки для включаемых в
   дистрибутив локаций; для CC BY/CC BY-SA — обязательная атрибуция и проверка ShareAlike;
   Google Street View не использовать без юридического решения PO.
2. **Выбрать основной стек:** COLMAP (BSD-3) + ALIKED/LightGlue (ONNX, Apache-2.0) + Meshroom
   (MPL-2.0) для хаотичного освещения + CloudCompare/MeshLab/Instant Meshes для чистки;
   3DGS/DUSt3R/NeRF оставить в роли исследовательских инструментов (лицензионные ограничения).
3. **Дать количественную норму съёмки:** side ≥60 %, frontal ≥80 %, фиксированный фокус,
   3 кольца по высоте для объекта, 2–4× запас кандидатов для открытых наборов; числа из §5.
4. **Сначала решить узкие места пайплайна Q4** (атласизация/децимация, `SURF` ranges,
   `--lightmap-dir`, коллайдеры), иначе перенос фотограмметрии упрётся в ручную доработку.
5. **POC (оценка 2–4 агент-дня, без коммита сырых данных):** открытый набор из 30–60
   геотагированных фото одного здания (CC0/CC BY с атрибуцией) → отбор/маски → COLMAP
   (`ALIKED`+`LightGlue`, GPS prior) → dense → децимация до ≤100k tris → `.mtmesh` +
   `.mttex` 512/1024 px → `level.yaml` → `mtlvl_build.py compile --asset-dir` →
   `mtool preview --renderer ref`. Критерии: ≥80 % зарегистрированных камер, 0 ошибок
   V-01/V-05…V-10/V-34, ≤250 draw calls, ≤64 МиБ текстур, воспроизводимость `source_hash`.
6. **Открытый вопрос для PO:** допустима ли генерация локаций из чужих CC BY-SA фото с учётом
   требования ShareAlike на производные текстуры в GPL-3.0 дистрибутиве (совместимость лицензий
   требует юр. review).

## 11. Источники

**Проверенное:**
- `https://meshroom-manual.readthedocs.io/en/latest/capturing/capturing.html` (2026-12-23) — 60 % side / 80 % frontal overlap, фиксированный фокус, без вспышки/с одной точки, рассеянный свет.
- `https://colmap.github.io/faq.html` и `https://colmap.github.io/` (COLMAP 4.3.0.dev0, 2026-12-23) — SIFT/ALIKED/LoMa/LightGlue, камерные модели, GPS pose priors ≥3, `model_aligner`, EXIF orientation, формула VRAM `4·m² + 4·m·256`, CPU-only SfM и ограничения плотной реконструкции, `mesh_texturer`, CMVS.
- `https://api.github.com/repos/{colmap/colmap,alicevision/Meshroom,openMVG/openMVG,cdcseacave/openMVS,mapillary/OpenSfM,CloudCompare/CloudCompare,cnr-isti-vclab/meshlab,wjakob/instant-meshes,nerfstudio-project/nerfstudio,NVlabs/instant-ngp,graphdeco-inria/gaussian-splatting,naver/dust3r,naver/mast3r,cvg/LightGlue,DepthAnything/Depth-Anything-V2,facebookresearch/sam2,facebookresearch/dinov2,YvanYin/Metric3D}` (2026-12-23) — лицензии/звёзды/активность.
- LICENSE-файлы: `colmap/colmap/LICENSE` (new BSD), `alicevision/Meshroom/LICENSE-MPL2.md`, `mapillary/OpenSfM/LICENSE` (BSD-2), `wjakob/instant-meshes/LICENSE.txt` (BSD-3), `NVlabs/instant-ngp/LICENSE.txt` (NVIDIA Source Code License), `graphdeco-inria/gaussian-splatting/LICENSE.md` (non-commercial research), `naver/dust3r/LICENSE` и `naver/mast3r/LICENSE` (CC BY-NC-SA 4.0), `magicleap/SuperGluePretrainedNetwork/LICENSE` и `magicleap/SuperPointPretrainedNetwork/LICENSE` (non-commercial).
- `https://commons.wikimedia.org/wiki/Commons:Reusing_content_outside_Wikimedia` (2026-12-23) — требования атрибуции, указания лицензии и ShareAlike; отсутствие гарантии статуса копирайта от WMF.
- `tools/mtlvl_build.py:70-73,1351-1379,1662-1701,1794,1934-1975`; `tools/mtlvl_schema.py:84-102,1850`; `research/CONSTRAINTS.md` §2; `docs/current_research/01_levels_common/report.md`.

**Не проверено (оценка/предположение):**
- Числа кадров 25–60 / 60–150 / 150–500 и множитель ×2–4 — расчётная/инженерная оценка из правил перекрытия и геометрии FOV (§5), не замер на реальных наборах.
- Время обработки и конкретный VRAM на домашнем GPU — оценки по формуле COLMAP и типичным режимам; проверить в POC.
- Квоты бесплатных облачных GPU (Colab/Kaggle/HF Spaces) на 2026-12-23 не проверялись.
- Лицензии/API-условия Mapillary, KartaView, Copernicus DEM, SRTM, ASTER GDEM, Google Street View не подтверждены первичными документами; перед использованием — отдельная проверка.
- Совместимость CC BY-SA производных текстур с GPL-3.0 дистрибутивом — требует юр. review.

## Приложения

- Расчёт числа кадров по side/frontal overlap и FOV — §5; проверенные лицензии инструментов — §3.1.

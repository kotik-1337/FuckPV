# Уровень 3 `bando_v2` — «Bando V2: North Node»

Третий уровень проекта (отдельный от `bando`; `race_ring` и `bando` не меняются):
заброшенный промкомплекс 420×320×268 м
(`world.bounds = [-210,-8,-160]..[210,260,160]`, потолок **260**), режим `freestyle`,
лицензия `CC0-1.0`, схема `level.json` 1.1, `geometry_mode = "grid"` (ячейка 24 м,
PVS heightfield). Дизайн — `docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md`.

Финальный арт (`T-006b`): зоны Z01–Z14 наполнены моделями `src/cc0` (35 CC0-моделей,
49 922 tris) и `src/custom` (8 собственных моделей, 15 530 tris), поверхностями на
текстурах `src/textures` (24 слота / 38 PNG, в уровне используются 27 `.mttex`),
закатным `world` и запечённым светом. Серый блокинг `T-006a` полностью заменён.

## Состав

- `level.json` — исходник уровня (схема `tools/schemas/level_schema_1_1.json`),
  генерируется детерминированно: `python levels/bando_v2/build_level.py --check`.
- `level.yaml` — авторский dual-format (ADR-042), генерируется из `level.json`:
  `python tools/mtool.py emit-yaml levels/bando_v2/level.json -o levels/bando_v2/level.yaml --force`
  (108 433 Б, LF); повторная генерация байт-в-байт совпадает, canonical JSON == YAML
  (`check-source` по YAML даёт тот же `source_hash`).
- `level.i18n.json` — RU/EN названия/описания уровня (sidecar, на `source_hash` не влияет).
- `gen/*.mesh.gen.json` — 4 спеки квадов земли `ground_{nw,ne,sw,se}` (world, 2 tris,
  uv1 0..1 для лайтмапа); материалы земли — `ground_dirt`/`ground_asphalt`/
  `ground_concrete`/`ground_gravel`.
- `build_level.py` — детерминированный генератор `level.json` (коллайдеры, спавны,
  камеры, `world`, ссылки на меши/материалы из `bv_art.py`).
- `bv_art_base.py`, `bv_art.py`, `bv_art_zones_a.py`, `bv_art_zones_b.py` — единый
  источник раскладки финального арта: палитра материалов на слотах T-005c, параметры
  заката/glow, процессуальная геометрия зон, слияние исходных OBJ (CC0/собственных)
  в world-меши, таблица hero-пропов и глобальных декалей/гало.
- `build_cc0_assets.py` (T-005a) — `src/cc0/*.obj|*.png` → `levels/bando_v2/cc0/**`
  (`--asset-dir`; 35 OBJ / 46 PNG → 88 `.mtmesh` / 46 `.mttex`).
- `build_custom_assets.py` (T-005b) — `src/custom/<id>/<id>.obj` → `levels/bando_v2/custom/**`
  (8 моделей / 45 частей / 15 530 tris).
- `build_textures.py` (T-005c) — `src/textures/*.png` → `levels/bando_v2/bv_*.mttex`
  (38 `.mttex`, 8 128 985 Б).
- `build_art_assets.py` — `bv_art.py` → 91 объединённый world-меш
  `levels/bando_v2/art/<zone>__<material>__art.mtmesh` (`mtool import-mesh
  --vertex-format world --axes canonical`).
- `bando_v2.mtlvl` — скомпилированный уровень (коммитится): 18 120 760 Б.
- `golden.json` — `content_hash`, `source_hash`, SHA-256 `.mtlvl`, бюджеты и счётчики секций.

## Модели и текстуры

- **CC0 (`src/cc0`, 35 моделей, 49 922 tris; атрибуция — `src/cc0/ATTRIBUTION.md`,
  `src/cc0/asset_manifest.json`)**: 13 моделей используются как PROP-ссылки на
  собранные `.mtmesh` (`ph_overhead_crane`, `g3d_site_office`, `g3d_cable_reel`,
  `g3d_fire_escape`, `ph_rollershutter_door`, `ph_chinese_sofa`, `ph_wooden_table`,
  `ph_wooden_chair`, `ph_boombox`, `ph_television`, `ph_toolbox`, `ph_barrel_stove`,
  `ph_wooden_crate`), повторяющиеся/массовые — контейнеры, леса, лампы, цистерны,
  шины, конусы, барьеры, трубы, кучи балок, ржавый автомобиль — слиты по зонам из
  исходных OBJ (материалы переназначены на палитру T-005c, UV сохранены).
- **Собственные модели (`src/custom`, 8 моделей, 15 530 tris; `src/custom/ATTRIBUTION.md`)**:
  как PROP — башенный кран `bv_tower_crane_112`, козловой кран `bv_gantry_crane`,
  неон-вывески `bv_neon_signs` (NODE-9 / SHOP-03 / OPEN), гирлянды `bv_string_lights`,
  клубные пропы `bv_club_props` и glow-карточка `bv_glow_cross_unit` (маяки крана);
  частая мелочь — 4 сторожевые вышки `bv_watchtower` и 6 мачт света `bv_light_mast` —
  слиты в world-меши зоны Z10 из исходного OBJ.
- **Текстуры (`src/textures`, 24 слота / 38 PNG; `ATTRIBUTION.md`,
  `texture_manifest.json`)**: в уровне 27 `.mttex` (5 767 668 Б, ≤32): поверхности
  бетона/кирпича/кортеновской стали/контейнера/асфальта/гравия/дерева/битума/
  решётки/жалюзи/hazard, `bv_detail_noise` (R8 detail + база плоских tint-цветов),
  `bv_glow_radial` (аддитивные гало), атласы граффити/табличек зон/стрелок.
  Шахматок и внешних текстур нет.

## Материалы, свет и glow

- 58 определений материалов (`mat://bv2/*`) на слотах T-005c; варианты:
  `lightmap` (4 квада земли, bake), `vertexlit` (здания/объекты/модели),
  `emissive` (неон, лампы, экраны, маяки, огонь), `glow` (аддитивные гало,
  `flags=ADDITIVE`, класс 1, transparent-проход) и `masked` (декали: граффити,
  таблички зон, стрелки маршрутов). Плоские цвета моделей — `bv_detail_noise` + tint.
- Закатный `world`: небо-градиент `zenith [0.085,0.095,0.235]` /
  `horizon [0.98,0.43,0.22]` / `ground [0.15,0.095,0.085]`, солнце
  `dir [-0.619,0.160,-0.769]`, `color [1.0,0.52,0.27]`, `intensity 2.8`
  (тёплый свет с запада-севера, холодные тени); туман linear 110/400 м
  `[0.47,0.29,0.31]`; ambient `[0.15,0.17,0.30]` × 1.55.
- В `static_geometry` 91 объединённый world-меш (порядок зон/материалов
  детерминирован) + 4 квада земли; в `props` 60 PROP-ссылок на `.mtmesh` из
  `cc0/` и `custom/` (инстансы без коллайдеров, `collider.type = "none"`).
- Glow: 5 материалов гало (`glow_warm`, `glow_cold`, `glow_red`, `glow_cyan`,
  `glow_magenta`) — 6 world-SURF `fx_glow__*` (~140 пар скрещённых карточек:
  фонари, лампы ангаров и паркинга, прожекторы мачт, маяки вышек/трубы/крана,
  неон и гирлянды) плюс glow-части моделей `bv_string_lights` и `bv_glow_cross_unit`.
- Декали: 4 world-SURF `fx_decal__*` (граффити 2×4, таблички зон 4×4, стрелки
  маршрутов cyan/magenta на земле).
- Запечённый свет: 4 LM-страницы 512² RGB565 (`luxels_per_meter = 2.0`, quality
  `normal`, `bounce = 1`, `overbright_scale = 2.0`) — 2 097 152 Б.

## Зоны (14, Z01–Z14)

| Зона | Финальное содержимое |
|---|---|
| Z01 Club Yard | клуб-контейнер 12×3.2×3.2 с террасой и рамой вывески, неон NODE-9 (6×1.6) и OPEN, стена граффити 12×4, контейнеры-склады, кольцо шин и огненная бочка, гирлянды (2 столба + 8 тросов + 120 лампочек + halo-карточки), верстак, флагштоки (2), антенна на крыше, диваны/стол/стулья/бумбокс/TV на ящиках |
| Z02 Hangar A | 72×44×18: бетонные стены, ворота 14×10 (юг) и 10×8 (север), боковая дверь 2×2.4, люк в крыше 14×10, фермы, подвесные лампы (4), холодные светополосы (5), мостовой кран `ph_overhead_crane` на y≈13, стеллаж с ящиками, пожарная лестница, колонны |
| Z03 Hangar B | 56×36×15: стенки corr-teal, сквозные порталы 12×9, боковой проём 5×5, настил-антресоль y5.2, воздуховоды, шкаф, подвесные (3) и настенные (2) лампы, вывеска SHOP-03 над входом |
| Z04 Tower Crane | башня 112 м из 6 частей `bv_tower_crane_112` (стрела на запад до x≈89, контрстрела до x≈173), красные маяки + glow-карточки, фундаментные блоки, бытовка `g3d_site_office`, кабельный барабан, штабель плит, dive-колодец x[158,172] z[-108,-92] y[15,190] свободен от коллайдеров |
| Z05 Gantry Yard | козловой кран 44 м (4 части `bv_gantry_crane`), рельсы, 3 контейнера, штабель балок |
| Z06 Container Maze | 5 рядов (23 слота, 2 яруса): 6 детальных контейнеров + 17 коробов на `bv_container` с цветовыми tint (rust/teal/bordeaux/graphite/ochre), 2 мостика, неоновые кромки cyan/magenta, декали граффити и табличка Z06 |
| Z07 Silos / pipes | 4 силоса Ø8.6 h32–38 с конусами и кольцевыми площадками (2), 3 цистерны 12 м, N-S и E-W эстакады труб на опорах, riser, бочки/паллеты, рабочие лампы, 2 модульных трубных узла |
| Z08 Scaffold / wells | бетонный каркас 6 колонн ×28.8 м, плиты y3.6/7.2/14.4/21.6/28.8 с проёмами, corr-стена, 1 модуль лесов, бетонные трубы, щебень, аварийные маяки |
| Z09 Causeway | надземный мост y5.7–6.3 (4×55 м), ограждения, опоры, южная и северная рампы, фонари и halos |
| Z10 Perimeter | забор h5 (corr) с постами, 4 сторожевые вышки (модель `bv_watchtower`, слиты), 6 мачт света (модель `bv_light_mast`, слиты), КПП с окном и шлагбаумом, табличка Z10 |
| Z11 Parking | плита-крыша y6.0 (78×48), колонны, рампа, северная стена с полуоткрытой рольставней 4.4×2.4 (`ph_rollershutter_door`), 2 контейнера (масштаб 0.7), 4 потолочных светильника, cold-гало |
| Z12 Gate Park | 7 ворот разной высоты (3–9 м) с эмиссивными рамами янтарь/cyan и гало, вывеска зоны, мачта света у x=82 |
| Z13 Stack Yard | 8 длинных рядов-штабелей на `bv_container`, 4 отдельных контейнера, ржавый автомобиль, 1 бетонный барьер (x2), куча труб, штабель балок, шины, конусы, граффити/таблички |
| Z14 Chimney | кирпичная труба Ø5.5→3.8 h60 (16 сегментов) с поясами, лестница и площадка, руины котельной (кирпич/бетон), труба к ангару, аварийные маяки, щебень |

## Спавны, камеры, коллайдеры

- 5 спавнов `SPWN` (ID сохранены; порядок секции с T-008a: главный `sp_free_start`
  первым, далее по `id` — `sp_east_silos`, `sp_north_avenue`, `sp_respawn`,
  `sp_west_yard`; `INFO.spawn_freestyle = 0` → `sp_free_start`): `sp_free_start` (0, 1.6, 96) yaw 0,
  `sp_respawn` (0, 1.8, 88) yaw 0, `sp_west_yard` (-120, 1.8, 96) yaw -20,
  `sp_east_silos` (120, 1.8, 100) yaw 25, `sp_north_avenue` (6, 1.8, -86) yaw 0.
- 16 камер приёмки (`editor_hints.camera_bookmarks`), `meta.preview_camera` —
  `[120,70,150]` yaw -27.6 pitch -9.8 fov 95. Ракурс `bv_13_watchtower_view`
  уточнён под арт: `[202,24,152]` yaw -45.0 pitch -13.8 fov 100 (старая точка
  `[186,17,138]` оказалась внутри модели вышки h≈17 — красный маяк в кадре).
  `bv_01` остаётся на z=180 (за `bounds+8`, только книга камер для рендера).
- 286 box-коллайдеров (`colliders[]`, без convex/trimesh): OOB-плита/стены/потолок,
  здания, ангары, краны, контейнеры, силосы, каркас, мост, забор, вышки, мачты,
  новый объект/коллайдеры под арт; V-09 чист (стыки встык), self-check:
  `overlap_pairs=0 dive_hits=0`.

## Бюджеты (факт)

| Метрика | Факт | Цель T-006b |
|---|---:|---:|
| Треугольники (`tri_count`) | **99 766** | 75–110k |
| Видимые `SURF + PROP` | **95 + 60 = 155** | ≤170 |
| Оценка draw calls (V-25) | **128** (68 material batch + 60 static prop) | ≤240 |
| Текстуры / байты | **27 / 5 767 668 Б** | ≤32 / VRAM ≤64 МиБ |
| LM-страницы 512² RGB565 | **4** / 2 097 152 Б | ≤8 (цель 4–6) |
| Коллайдеры | **286** | ≤420 |
| Меши / `.mtlvl` | **149** / 18 120 760 Б | — |

`bando_v2.mtlvl`: `content_hash=0x7690011d3a9aa148`, `source_hash=0x6b80489a7ef8a815`,
`lightmap_pages_hash=0xf231f0008a7aa717`, `file_hash=0x1c0332fdfe96d5c1`,
`header_hash=0x7372a80cabe7e3d6`, SHA-256
`ff2aab0963a87d6e5afb35df4735e4b8952c6a113563cb18aad06ff124b186ee`.
`validate --asset-dir`: 0 ошибок, 1 предупреждение `V-37` (mesh-коллайдеры
пропускаются: все 286 коллайдеров — box). `info --json`: все `checks.* = true`.

## Сборка

Из корня репозитория (Python 3.12+, собранный `mtbake` из `build/`):

```powershell
$assets = "build/bv_final_assets"
$out    = "build/bv_out"
python levels/bando_v2/build_cc0_assets.py    --asset-dir $assets
python levels/bando_v2/build_custom_assets.py --asset-dir $assets
python levels/bando_v2/build_textures.py      --asset-dir $assets
python levels/bando_v2/build_art_assets.py    --asset-dir $assets
python tools/mtool.py gen-mesh levels/bando_v2/gen/*.mesh.gen.json --asset-dir $assets --force
python levels/bando_v2/build_level.py --check
python tools/mtool.py validate levels/bando_v2/level.json --asset-dir $assets --json
python tools/mtool.py bake-level --level levels/bando_v2/level.json --asset-dir $assets `
       --out $out --mtbake build/windows-clangcl/mtbake.exe --quality normal --bounce 1 --force
python tools/mtool.py info $out/bando_v2.mtlvl --json
python tools/mtool.py check-source levels/bando_v2/level.json $out/bando_v2.mtlvl
Copy-Item $out/bando_v2.mtlvl levels/bando_v2/bando_v2.mtlvl -Force
python tools/mtool.py emit-yaml levels/bando_v2/level.json -o levels/bando_v2/level.yaml --force
```

Детерминизм проверен: сборка ассетов ×2 в разные каталоги (CC0+custom+textures:
217 файлов `.mtmesh/.mttex`, 0 отличий; art-меши ×2: 91 `.mtmesh`, 0 отличий;
`tree_sha256 = a75ab0db064f16e55f1bba43e80aa76a605a7673cc631a356569042ae0be1ae9`),
повторный `bake-level` даёт побайтово тот же `.mtlvl`, `emit-yaml` ×2 — тот же YAML.

## Проверки и скриншоты

```powershell
# fast-гейт уровня (пересобирает ассеты builders + bake + compile): 39/39
python tests/tooling/test_level_fast.py --mtool tools/mtool.py `
  --mtbake build/windows-clangcl/mtbake.exe `
  --c-checker build/windows-clangcl/test_render_retro_level.exe `
  --level-dir levels/bando_v2
# headless mt_app на изолированном staging (levels/ рядом с копией mt_app.exe): 123/123
python tests/tooling/test_mt_app.py --mode headless --app <stage>\mt_app.exe `
  --level <repo>\levels\race_ring\race_ring.mtlvl `
  --level-bando <repo>\levels\bando\bando.mtlvl `
  --presets-dir <repo>\presets --workdir <abs workdir> --fc-backend betaflight
# 16 ракурсов §9 через CPU-референс (960×540; build/bv_shots_final, не коммитится)
build/windows-clangcl/mt_ref_render.exe --level levels/bando_v2/bando_v2.mtlvl `
  --camera 120,70,180,-27.6,-9.8,95 --width 960 --height 540 `
  --out build/bv_shots_final/bv_01_sunset_overview.png --force
```

Скриншоты 16 ракурсов подтверждают: закатная палитра (тёплые света/холодные тени),
неон/лампы/гирлянды и аддитивные гало ярче фона, текстуры читаются (крупный шов +
detail-шум), шахматок/чёрных/розовых текстур нет. Визуальная VL-приёмка — отдельный T-008.

## Отклонения и примечания

- `meta.difficulty = 3` (не 4 из дизайна): сохраняет порядок сканирования
  `race_ring` (2) → `bando` (3) → `bando_v2` (3, tie-break по id); UI/меню видят
  три уровня (`count=3`).
- Z11 — наземный паркинг (вариант A дизайна) вместо полуподземного бункера.
- `bv_13_watchtower_view` уточнена под модель вышки (см. выше); остальные 15 камер
  сохранены из T-006a.
- Контрстрела модели башенного крана `bv_tower_crane_112` тянется на восток до
  x≈173 на высоте y≈106 и визуально пересекает верхний угол объёма dive-колодца
  x[158,172] z[-108,-92] y[15,190] (проектное требование 18 м контрстрелы).
  Коллайдер на этом участке не ставится, чтобы dive-колодец оставался свободным
  (self-check `dive_hits=0`); коллайдер контрстрелы — только у башни (x≤157.6).
- 2 из 8 собственных моделей (`bv_watchtower`, `bv_light_mast`) не ссылаются как
  PROP-меши: их копии (4 и 6) слиты в world-меши Z10 из исходных OBJ; остальные
  6 собственных и 13 CC0-моделей используются PROP-ссылками на собранные `.mtmesh`.
- `gen/blockout_unit.mesh.gen.json` из T-006a удалён (блокинг заменён артом).

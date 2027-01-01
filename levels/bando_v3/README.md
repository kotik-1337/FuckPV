# Уровень `bando_v3` — «Завод „Восход“» (ассеты и текстуры, T-011)

**Задача:** `T-011-nemotron-new-levels` (Module Owner контента/ассетов). **Статус:** ассеты и текстуры
готовы; сборка уровня/зон/света/камер — `T-012`.

Постсоветский заброшенный завод: пасмурная осень, приглушённая палитра
(`docs/current_research/17_bando_v3_soviet/palette.md`), все надписи по-русски (кириллица),
без латиницы/неона/vice-city. Технический контракт — `.opencode/skills/blender-level-assets/SKILL.md`,
ADR-001/ADR-002, `docs/handoff/level_asset_pipeline.md`.

## Состав (самодостаточно; `levels/bando_v2/**` не изменялся)

- `src/custom/` — **46 новых собственных моделей** `bv3_*` (Blender 5.3 authoring через
  `build_<id>.py` + `_common.py` → `tools/blender/export_scene.py` → канонические
  OBJ/MTL + `manifest.json` + `asset.json`) + **3 переиспользованных legacy-модели**
  `bando_v2` (`bv_glow_cross_unit`, `bv_light_mast`, `bv_gantry_crane`).
  Новые модели: **101,316 tris** (46 шт.), legacy: **2,290 tris**;
  всего custom: **103,606 tris**, 407 частей/мешей.
- `src/cc0/` — 30 CC0-моделей (Grab3D / Poly Haven), скопированных из архива `bando_v2`
  без изменения исходников; `build_cc0_assets.py` собирает **61 `.mtmesh`**
  (41,318 tris) и 39 `.mttex`.
- `src/textures/` — **50 процедурных PNG-текстур** (`gen_bv3_textures.py` +
  `bv3_atlases.py`): разбитый асфальт/заплатки, грунт/колея, сухая трава/степь, серый бетон,
  старый кирпич, ржавчина, облупившаяся краска, шифер, кровельное железо, дерево забора,
  битые стёкла, hazard, рельсы, атласы: кириллические таблички (32 шт.), объявления (16 шт.),
  бурьян/кусты/ветки (16 карточек), лужи, трещины, glow radial/flare.
- `bv3_art_base.py` + `bv3_art.py` + `build_art_assets.py` — базовая версия world-арта для T-012:
  палитра материалов `MAT_SPECS` (все ключи `mat_*` новых моделей + `ground_*`/`steppe`/
  `container_*`/`decal_*`/`glow_*`), `GeoBuilder`, `merge_asset()` для слияния neutral-исходников,
  справочник зон `ZONES`, базовая степь-полоса по периметру за забором (4 чанка,
  **1,632 tris**, `mesh://levels/bando_v3/art/steppe_<n|s|e|w>__steppe__art.mtmesh`).
- `preview_render.py` — authoring-помощник тестовых рендеров (Blender → PNG; в CI не нужен).

## Сборка (без Blender, детерминированно)

```powershell
# 1. Все нейтральные источники (OBJ/PNG/asset.json/manifest.json) уже в git.
# 2. Сборка движковых ассетов в каталог ассетов (например build/bv3_assets):
python levels/bando_v3/build_cc0_assets.py --asset-dir build/bv3_assets
python levels/bando_v3/build_custom_assets.py --asset-dir build/bv3_assets
python levels/bando_v3/build_textures.py --asset-dir build/bv3_assets
python levels/bando_v3/build_art_assets.py --asset-dir build/bv3_assets
```

Проверено: две сборки в разные каталоги дают побайтово одинаковые `.mtmesh`/`.mttex`
(561 файл: 407 custom + 61 cc0 + 39 cc0-tex + 50 текстур bv3 + 4 art).

Authoring-пересборка исходников моделей (нужен Blender 5.3, только для авторов):

```powershell
python levels/bando_v3/src/custom/rebuild_sources.py --jobs 4
python levels/bando_v3/src/textures/gen_bv3_textures.py
```

## Новые модели `bv3_*` (габариты локальные, канон: X восток, Y вверх, Z юг, м)

Полная таблица — `src/custom/ATTRIBUTION.md`; у каждой модели в `asset.json`:
`parts`, `materials` (variant/emissive), `colliders` (канонические box-центры/полуразмеры),
`placement` (локальные координаты дверей/ворот/проёмов для T-012).

Ключевые модели (id → габариты → tris → части):

| id | габариты / назначение | tris | parts |
|---|---|---:|---:|
| `bv3_admin` | Factory management 36x14x15 (4 floors) with canteen annex | 5808 | 21 |
| `bv3_autopark` | Motor pool 26x12x6 with 3 bays and 4x4 gates | 2948 | 12 |
| `bv3_boiler` | Brick boiler house 34x18x11 with boilers and roof breach | 3984 | 18 |
| `bv3_bus_stop` | Bus stop shelter 4.5x2x2.5 with sign ОСТАНОВКА ЗАВОДСКАЯ | 2260 | 11 |
| `bv3_cex1` | Main production hall CEX No.1 120x72x24 with interior | 19568 | 35 |
| `bv3_checkpoint` | Checkpoint 9x5x3.6 with barrier 5 m and bollard | 4812 | 16 |
| `bv3_chimney` | Brick chimney 45 m (D3.2->2.0), bands, platform, beacon | 1748 | 7 |
| `bv3_fence_gate` | Service gate 7 m in wooden fence with brick pillars and signs | 3352 | 11 |
| `bv3_fence_wood` | High wooden fence section 4 m, h 5.5-6.0, post 0.25x6.2 | 1720 | 8 |
| `bv3_garages` | Garage box module 3.6x6.2x2.7 with closed gate | 912 | 9 |
| `bv3_garages_open` | Open garage box module 3.6x6.2x2.7 (fly-in interior) | 1704 | 10 |
| `bv3_gate_arch` | Entrance arch ЗАВОД ВОСХОД (span 12 m, h 6.5) with gate leaves | 2908 | 11 |
| `bv3_gms` | Fuel depot pump house 6x4x3 with pipes and fire-safety signs | 2660 | 10 |
| `bv3_greenhouse` | Greenhouse 6x3x2.2 with metal frame and torn film | 540 | 4 |
| `bv3_guard_booth` | Guard booth 3x3x2.8 with window, door, signs | 764 | 9 |
| `bv3_heat_pipe` | Heat main module 30 m: 2 insulated pipes D0.5 on supports h=1.2 | 1344 | 5 |
| `bv3_mine_cart` | Mine cart VG-4.5 3.35x1.35x1.55 m | 364 | 4 |
| `bv3_panel5` | 5-storey 1-464 panel block 30x11.5x15 with entrances and balconies | 7584 | 15 |
| `bv3_panel9` | 9-storey 1-464 tower panel block 18x12x27 | 4820 | 14 |
| `bv3_pipe_rack` | Pipe rack 90 m: 3 pipes D1.2/0.8/0.6, 11 portal supports | 2764 | 11 |
| `bv3_power_pole` | 110 kV power pole PB 110-3, h 19.5 m, traverses 14.5 | 280 | 4 |
| `bv3_power_wire` | Sagging 110 kV wire span 60 m (3 phases + ground wire) | 256 | 2 |
| `bv3_rail_tank` | Railway tank car 12x2.8x3.2 (60 m3) on bogies | 1788 | 10 |
| `bv3_ruins` | Ruins of old brick workshop 30x20, walls 3-8 m, no roof | 4056 | 12 |
| `bv3_shed` | Storage shed / canopy 20x10x5 with open front | 1696 | 12 |
| `bv3_stele` | Factory stele ЗАВОД ВОСХОД 6x2.4 on 8x2x0.8 pedestal | 4148 | 7 |
| `bv3_street_lamp` | Sodium street lamp h=9 m with 1.5 m console and HPS lens | 116 | 6 |
| `bv3_tank_rgs` | Horizontal RGS tank D2.8x12 m on two saddles | 1192 | 8 |
| `bv3_tp` | Transformer substation TP No.4 6x4x3 brick | 3344 | 11 |
| `bv3_unloading` | Loading dock 8x12x3 with ramp and canopy | 1816 | 9 |
| `bv3_watchtower` | 16 m braced watchtower with booth, ladder, searchlight, beacon | 2514 | 9 |
| `bv3_watertower` | Rozhnovsky VBR-50 water tower 21.5 m with water booth | 3884 | 14 |

Остальные (завалы, мелкие пропсы, природа): `bv3_slab_stack`, `bv3_slate_pile`,
`bv3_brick_pile`, `bv3_scrap_metal`, `bv3_concrete_rings`, `bv3_trash_pile`,
`bv3_toilet`, `bv3_board`, `bv3_bench`, `bv3_weeds`, `bv3_bush`,
`bv3_dry_tree`, `bv3_stump`, `bv3_log` — см. `src/custom/ATTRIBUTION.md`.

Бюджеты T-010: весь уровень 220–280k tris (≤300k), текстур 48–72 (≤80–96).
Здесь: custom 103,606 + cc0 41,318 + base art 1,632 = **146,556 tris**;
текстур `bando_v3` — **50 `.mttex`** (+39 cc0-текстур в каталоге cc0).

## Контракт для T-012

- **Канонические координаты** (Y вверх, −Z север, +X восток, 1 unit = 1 m). Новые модели
  экспортированы `export_scene.py` в каноническом фрейме и импортированы с `--axes canonical`;
  legacy `bando_v2` custom и CC0 OBJ — в исходном Blender-фрейме (`--axes blender`).
- **Ссылки на меши:** custom `mesh://levels/bando_v3/custom/<id>__<part>.mtmesh`;
  CC0 `mesh://levels/bando_v3/cc0/<id>/<id>__<part>.mtmesh`; art
  `mesh://levels/bando_v3/art/<bucket>__art.mtmesh`; текстуры
  `tex://levels/bando_v3/<tex_id>.mttex`.
- **Материалы:** имена материалов частей (`mat_brick`, `mat_concrete`, `mat_sign_white_lit`, …)
  совпадают с ключами `bv3_art_base.MAT_SPECS`; `material(key)` отдаёт уровень-совместимый
  дескриптор (`variant`, `diffuse`, `tint`, `emissive`, `alpha_ref`, `two_sided`).
  Эмиссив/ glow: `mat_sign_white_lit` 0.95, `mat_sign_white/yellow/red` 0.45,
  `mat_sodium_lamp` 2.0, `mat_cold_lamp` 1.7, `mat_beacon_red` 2.8,
  `mat_glow_warm/cold/red` — variant glow (радиальные/star карточки, атлас `bv3_glow_radial`).
- **Таблички-атласы:** `bv3_soviet_signs_atlas` (4×8 ячеек 256×128, 32 русские таблички: «ЦЕХ №1»,
  «ПРОХОДНАЯ», «ЗАВОДОУПРАВЛЕНИЕ», «КОТЕЛЬНАЯ», «СТОЛОВАЯ», «ГАРАЖИ», «ГСМ — ОГНЕОПАСНО»,
  «ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН», «НЕ ВЛЕЗАЙ — УБЬЁТ!», «ОПАСНО ДЛЯ ЖИЗНИ»,
  «ВЫСОКОЕ НАПРЯЖЕНИЕ», «ШТРАФ», «РЕЖИМНЫЙ ОБЪЕКТ», «ЗАВОД „ВОСХОД“» и др.),
  `bv3_posters_atlas` (4×4, 16 объявлений/табличек), `bv3_weed_atlas` (4×4 карточки бурьяна/кустов).
- **Коллайдеры:** в `asset.json` каждой модели (`colliders[]`: канонические center/half_extents).
  У `bv3_cex1` коллайдеры стен исключают ворота/двери/проёмы кровли (можно летать внутри);
  коллайдеры лестниц — приближённые box (T-012 может заменить ступенями/убрать).
- **ЦЕХ №1 (`bv3_cex1`):** ставить центром в `(40, 0, 4)`; локальные ворота: запад x=-60,z=0
  (→мир x=-20,z=4), восток x=+60,z=0 (→100,4), юг x=0,z=+36 (→40,40), север x=0,z=-36
  (→40,-32); проёмы кровли 12×4 в локальных (-20, 0) и (+30, 0) на y≈21; антресоль y=7
  (z -36..-28), южная галерея y=4 (z 33.25..36), 44 колонны по сетке 12 м.
- **Забор:** `bv3_fence_wood` — 4-метровая секция (столб в локальном x=-2; тираж по X каждые 4 м);
  `bv3_fence_gate` — проём 7 м (правая створка открыта внутрь −Z).
- **Степь/террейн:** `bv3_art.build_geo()` уже даёт кольцо за забором x±210/z±170..границы
  x±240/z±200 (высота 0..8 м, 0 на линии забора), материал `steppe`; T-012 может расширять
  `bv3_art.py` зонами Z01–Z13 (константы `ZONES` в `bv3_art.py`) и сливать модели через
  `bv3_art_base.merge_asset(g, mesh, 'custom'|'cc0', asset_id, pos, yaw_deg, scale, mat_map)`.
- **Превью-рендеры (authoring, не в git):** `build/bv3_preview/*.png`; повтор:
  `blender --background --factory-startup --python levels/bando_v3/preview_render.py --
  --asset bv3_cex1 --out <png> [--cam x,y,z --target x,y,z --headlight]`.

## Ограничения/примечания

- `levels/bando_v2/**` не изменялся (только чтение/копирование исходников CC0 и 3 legacy-моделей).
- Все надписи в новых моделях и текстурах — по-русски (кириллица), латиницы/неона нет.
- Шрифт меш-текста: DejaVu Sans Mono из поставки Blender (authoring-only; в репозиторий не
  копируется; геометрия букв запечена в OBJ); текстовые атласы — проектный 5×7 шрифт.
- Blender в сборке уровня/CI не требуется.

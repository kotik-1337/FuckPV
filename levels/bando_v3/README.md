# Уровень `bando_v3` — «Завод „Восход“» (ассеты T-011, уровень T-012)

**Задачи:** `T-011-nemotron-new-levels` (ассеты и текстуры) и `T-012-nemotron-new-levels`
(сборка уровня, зоны, свет, камеры). **Статус:** уровень собран, проверен и закоммичен (T-012).

Постсоветский заброшенный завод: пасмурная осень, приглушённая палитра
(`docs/current_research/17_bando_v3_soviet/palette.md`), все надписи по-русски (кириллица),
без латиницы/неона/vice-city. Технический контракт — `.opencode/skills/blender-level-assets/SKILL.md`,
ADR-001/ADR-002, `docs/handoff/level_asset_pipeline.md`.

## Уровень `bando_v3` (T-012)

- **Файлы:** `level.json` (генерируется детерминированно `build_level.py --check`, 678 544 Б),
  `level.yaml` (dual-format, 310 859 Б), `level.i18n.json` (1 198 Б), `golden.json` (1 144 Б),
  `bando_v3.mtlvl` (28 724 648 Б), `build_level.py`, `bv3_layout.py`, `bv3_zones.py`,
  `bv3_zones_b.py`, `update_golden.py`.
- **Мир:** bounds `[-240,-8,-200]..[240,292,200]`, `geometry_mode=grid` (ячейка 24 м,
  heightfield-PVS); пасмурные сумерки: zenith `[0.1559,0.1845,0.2159]`, horizon
  `[0.3231,0.3515,0.3663]`, ground `[0.0931,0.0976,0.0782]`, солнце dir `[0.280,0.429,0.859]`
  color `[0.6445,0.6654,0.6867]` intensity 1.25, облачность 0.85; туман linear 85/540 м
  `[0.2049,0.2334,0.2599]`; ambient `[0.1470,0.1714,0.1981]` ×1.35; lightmap 512² rgb565,
  max 8 страниц, overbright 1.7, bounce 1 (ground slabs — 2.0 luxels/m, остальные — 4.0).
  T-016 (F-002): для `bando_v3` `world.sky.sun.disc=false` — INFO `race_flags` бит 3
  (`0x8`), шейдер `sky.glsl`/референс `rr_ref.c` не рисуют диск и гало, `u_horizon.w`
  включает непрерывную пасмурную дымку у горизонта (для остальных уровней бит 0 — поведение
  и golden прежние).
- **Земля (грунт):** плоская **непересекающаяся** партиция прямоугольника забора
  x±210/z±170 на **81 прямоугольник `terrain`** (`amp_m=0`, `cells 1×1`,
  `vertex_format=world`), с вырезами под полы ЦЕХ №1 и котельной (T-016, PO п. 2);
  UV0 — мировой тайлинг по ключу (`tile_m`), UV1 — локальный [0,1] чарт для лайтмапа;
  один общий LM-материал на ключ `mat://bv3/gw_<key>` (8 ключей:
  `dirt`, `dirt_grass`, `grass_dry`, `asphalt`, `asphalt_old`, `asphalt_patch`, `concrete`,
  `gravel`). Перекрытие слоёв убрано (z-fighting в 16-битном depth референс-рендере).
- **Степь за забором (T-016, визуальное ревью):** кольца от забора `±210/±170` до
  **+580 м за bounds** (`TERRAIN_RINGS = 0,12,28,52,86,134,210,330,580`), высота
  0–44 м (clamp; фактический максимум ~26 м), плавный рамп от забора 64 м; 29 пологих
  бугров 8–14.5 м (радиусы 36–72 м) и дальние гряды 9.5–23 м со всех сторон (восток/юг/
  запад/север + углы), гладкие нормали `vn` из градиента высот, per-vertex `ca`-модуляция
  0.76–1.0 (низкочастотные пятна 150–480 м); сетка `TERRAIN_NX=28 / TERRAIN_NZ=22`
  (1 600 tris), 4 bucket-меша `steppe_n/s/e/w` (`vertexlit`, материал `steppe`):
  тайл 56 м, 1024² dxt1-текстура со стационарным мелким зерном (без крупных пятен),
  искажённые UV (≤8% локальный стрейч) — «обоев» и видимого тайлинга нет; горизонт
  уходит в туман без края платформы; в полях 5 отдельных мелких горок (`z_hills`).
- **ЦЕХ №1** (`bv3_cex1`) в (40,0,4) — доминанта с полётом внутри (3 пролёта, антресоль,
  галерея, краны, 4 ворот, 2 проёма кровли). T-022 (ревью-раунд 2): плотное наполнение всех
  трёх пролётов и 7 зон — станки 1К62/16К20/16К20Ф3/6Р82/2Н135/3Б722 в нескольких экземплярах
  и окрасах (тёмно-зелёный, ржавый/бурый, серый, синий, выцветший), робот-ячейка (КД2120 +
  МП-9С + пост управления, увеличенные до читаемого масштаба), сборочный стенд, сварочный пост
  с кислородной рамой и пропановыми баллонами, кран-балка с тельфером, 10 стеллажей с грузом
  (ящики, поддоны, заготовки, бочки), 17 крупных стадийных блоков, 8 штабелей под брезентом,
  10 высоких поддонных штабелей, штабеля листа/труб/балок, верстаки, тиски, шкафы инструмента,
  компрессоры, тележки, бочки, кабельные катушки; технопанк R1–R3 (распредщиты, шкафы,
  кабельные лотки, огнетушители, скамейки, столы, документация, душевая) с дополнительными
  холодными/тёплыми лампами и гало; 4 крупных завала (основной scale 2.0, западный и юго-
  восточный scale 1.25, низкий мусор под двумя проёмами кровли); лужи (16), трещины (12),
  выцветшая разметка, покрышка; 4 увеличенные русские таблички атласа (СКЛАД №2, ОПАСНО ДЛЯ
  ЖИЗНИ, ОПАСНАЯ ЗОНА, НЕ ВЛЕЗАЙ — УБЬЁТ!) читаются на стенах. Новых lightmap-страниц и
  материалов нет; в ревью-раунде новых текстур не добавлялось (texture_count=38 — база первого
  круга T-022: 37 в `21a6d87` + слот материала `mat_corr_green_faded`, нового `tex://` нет).
  Коллайдеры новых крупных объектов — 918 box по видимой геометрии (75 перекрытий разведено/
  отброшено), мелкий декор без коллайдеров. Остальные зоны Z01–Z13: вход/КПП/арка/стела,
  заводоуправление, котельная+труба 45 м, башня Рожновского, ГСК/автопарк, посёлок
  (5 и 9 эт.), руины/завалы, склад ГСМ + ж/д тупик, складская площадка, пустырь/теплотрасса/ЛЭП,
  периметр (забор 5.5–6.2 м, 4 вышки, ворота), северный двор.
- **Таблички:** у КПП восстановлены родные вывески модели («КПП», «ПРОХОДНАЯ»,
  «БЮРО ПРОПУСКОВ», «ПОСТОРОННИМ ВХОД ВОСПРЕЩЁН», «РЕЖИМ РАБОТЫ: 7:00–19:00», «ВХОД»)
  без наложений атласных декалей; у арки убран дублирующий синий щит (его обратная сторона
  зеркалилась со стороны спавна) — по обе стороны арки стоят родные вывески «ЗАВОД „ВОСХОД“».
- **Спавны (5):** `sp_free_start` (0, 1.7, 158) yaw 0, `sp_respawn` (0, 1.8, 150) yaw 0,
  `sp_town` (-105, 1.8, 155) yaw -25, `sp_fuel` (160, 1.8, -5) yaw 0,
  `sp_boiler` (-50, 1.8, -115) yaw -90.
- **Коллайдеры:** 918 box-коллайдеров (75 перекрытий разведено/отброшено при сборке);
  self-check: `overlap_pairs=0`, спавны свободны, id уникальны. T-016: коллайдеры
  приведены к видимой геометрии (ступенчатые скаты крыши ЦЕХ и монитора, стены с
  проёмами, трубы/опоры теплотрассы и эстакады, балконы/козырьки панелек, крыши и
  лестница котельной, краны и ограждения ЦЕХ, горки); невидимые боксы убраны.
- **Камеры/снимки:** 32 `editor_hints.camera_bookmarks` (`bv3_01..bv3_32`, лимит схемы 32)
  + 4 render-only кадра `EXTRA_SHOTS` (`bv3_33..bv3_36`) = **36 снимков приёмки** (960×540,
  `mt_ref_render`).

### Бюджеты (факт)

| Метрика | Факт |
|---|---:|
| `tri_count` | **98 817** (арт-бакеты 82 810 + пропы/модели 16 007) |
| static_geometry | **313** (312 арт-бакетов + 1 ground) |
| props | **185** |
| colliders | **918** (box) |
| mesh_count / texture_count | **355** / **38** (17 826 520 Б) |
| geometry_bytes | **10 077 632** Б |
| lightmap | **1** страница 512² rgb565 (524 288 Б), `pages_hash=0x3a5897169cc8fea2` |
| `.mtlvl` | **28 634 152** Б, SHA-256 `12addc2e7bb3cc3bc2a3882199651ee6e44fba963e4ce725ac1bbfc699b8c09b` |
| hashes | `content_hash=0xc7279fd7969a060d`, `source_hash=0xc2ae98e8691055c7`, `file_hash=0x736e24c6fd36c3ac`, `header_hash=0xe1c17e06bb352312` |

`validate --asset-dir`: **0 ошибок**, 1 предупреждение `V-37` (mesh-коллайдеры
пропускаются — все 918 коллайдеров box); `V-42` отсутствует (98 817 < 100 000).
Бюджет достигнут децимацией второстепенных sign-free частей 17 моделей
(Collapse-ratio 0.50–0.85; `bv3_cex1` — 0.85 для не-надписных частей): надписи и
hero-наполнение ЦЕХ №1 не децимировались.
`info --json`: все `checks.* = true`.
`bake-level` детерминирован (два прогона — одинаковый SHA-256 `.mtlvl` и lightmap).
`check-source` по JSON и YAML даёт один `source_hash`. `test_level_fast`: **35/0**.
`check_mojibake`: OK (1610 файлов); `encoding_hygiene`: 71/0; `git diff --check`: чисто.
`test_render_golden`: 569/0; `test_mt_app` headless: 141/0, gl: 394/0. Web-safe
`mtlvl_web convert --profile safe`: **64 110 620 Б** (61,1 MiB), `web_ok=true`,
`core_webgl1=true`, `requires_extensions=[]`. Headless `mt_app` на `bando_v3.mtlvl`:
`mt_app: OK`, `spawn_y=0.085`, `pos_z=158.0000`, `nan=0`, `crashes=0`, `respawns=0`.

### Сборка уровня (T-012)

```powershell
# ассеты T-011 (если ещё не собраны): build_cc0_assets / build_custom_assets /
# build_textures / build_art_assets --asset-dir build/bv3_assets
python levels\bando_v3\build_level.py --check
python tools\mtool.py gen-mesh levels\bando_v3\gen\*.mesh.gen.json --asset-dir build\bv3_assets --force
python levels\bando_v3\build_art_assets.py --asset-dir build\bv3_assets
python tools\mtool.py validate levels\bando_v3\level.json --asset-dir build\bv3_assets --json
python tools\mtool.py bake-level --level levels\bando_v3\level.json --asset-dir build\bv3_assets `
       --out build\bv3_bake --mtbake <build>\mtbake.exe --force
python tools\mtool.py info build\bv3_bake\bando_v3.mtlvl --json > build\bv3_info.json
python levels\bando_v3\update_golden.py --mtlvl build\bv3_bake\bando_v3.mtlvl `
       --info-json build\bv3_info.json --bake-report build\bv3_bake\bake_report.json
Copy-Item build\bv3_bake\bando_v3.mtlvl levels\bando_v3\bando_v3.mtlvl -Force
python tools\mtool.py emit-yaml levels\bando_v3\level.json -o levels\bando_v3\level.yaml --force
```

### 36 снимков приёмки (960×540, `mt_ref_render`)

`bv3_01_overview` — общий вид с высоты; `bv3_02_gate_spawn` — вид со спавна через арку;
`bv3_03_shop_ext` — фасад ЦЕХ №1; `bv3_04_shop_nave` — неф ЦЕХ №1; `bv3_05_shop_mezzanine` —
антресоль; `bv3_06_shop_roof` — кровля ЦЕХ №1; `bv3_07_boiler_chimney` — котельная и труба;
`bv3_08_water_tower` — башня Рожновского; `bv3_09_panel_quarter` — посёлок;
`bv3_10_garages` — ГСК/автопарк; `bv3_11_ruins` — руины; `bv3_12_fuel_rail` — ГСМ и ж/д тупик;
`bv3_13_fence_steppe` — забор и степь; `bv3_14_wasteland` — пустырь у ЦЕХ №1;
`bv3_15_gate_back` — вид изнутри на ворота; `bv3_16_top_axial` — вид сверху (ось);
`bv3_17_top_north`, `bv3_18_top_nw`, `bv3_19_top_west`, `bv3_20_top_east` — верхние ракурсы;
`bv3_21_edge_south`, `bv3_22_edge_north`, `bv3_23_edge_east`, `bv3_24_edge_west` — края/периметр;
`bv3_25_skyline_se` — скайлайн с юго-востока; `bv3_26_shop_east_int`, `bv3_27_shop_crane`,
`bv3_28_shop_gate_north` — интерьер ЦЕХ №1; `bv3_29_boiler_roof` — кровля котельной;
`bv3_30_settlement_yard` — двор посёлка; `bv3_31_signs_detail` — таблички КПП;
`bv3_32_lamp_detail` — фонарь и детали; `bv3_33_horizon_south` — горизонт/степь на юге;
`bv3_34_terrain_nw`, `bv3_35_terrain_west`, `bv3_36_terrain_east` — степь и холмы у границ.
Снимки в git не коммитятся (генерируются `mt_ref_render` в `build/bv3_shots`).

## Состав (самодостаточно; `levels/bando_v2/**` не изменялся)

- `src/custom/` — **61 собственная модель** `bv3_*` (46 из T-011 + **15 новых в T-022**:
  `bv3_lathe_1k62`, `bv3_lathe_16k20`, `bv3_lathe_16k20f3`, `bv3_mill_6r82`, `bv3_drill_2n135`,
  `bv3_grinder_3b722`, `bv3_press_kd2120`, `bv3_robot_mp9s`, `bv3_rack`, `bv3_welding_post`,
  `bv3_gas_cylinders`, `bv3_techpanel`, `bv3_operator_cabin`, `bv3_rubble_heap`, `bv3_telfer`;
  Blender 5.3 authoring через `build_<id>.py` + `_common.py` → `tools/blender/export_scene.py`
  → канонические OBJ/MTL + `manifest.json` + `asset.json`) + **3 переиспользованных
  legacy-модели** `bando_v2` (`bv_glow_cross_unit`, `bv_light_mast`, `bv_gantry_crane`).
  Всего custom: **53 656 tris**, 449 частей/мешей (включая legacy 2 290 tris);
  ревью-раунд 3 T-022: sign-free части 17 моделей децимированы Collapse-экспортом
  (надписи и hero-наполнение ЦЕХ №1 сохранены).
- `src/cc0/` — 30 CC0-моделей (Grab3D / Poly Haven), скопированных из архива `bando_v2`;
  T-022: 7 тяжёлых CC0-мешей децимированы в исходниках (`g3d_trailer`, `g3d_container_20ft`,
  `g3d_fire_escape`, `g3d_beam_stack`, `g3d_rusty_car`, `g3d_dumpster`, `g3d_barrel_stack`)
  для бюджета tri_count ≤100k; `build_cc0_assets.py` собирает **61 `.mtmesh`**
  (35 910 tris) и 39 `.mttex`.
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
Здесь: фактический `tri_count` сборки — **98 817** (арт-бакеты 82 810 + пропы/модели
16 007; плотность ЦЕХ №1 сохранена, бюджет <100k достигнут оптимизацией вторичной
геометрии); `.mtlvl` содержит 38 текстур (новых текстур в ревью-раунде нет).
Источников `bando_v3` — **50 `.mttex`** (+39 cc0-текстур в каталоге cc0).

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
- Шрифты надписей: OFL-1.1 **PT Sans Narrow Bold / Russo One / PT Mono** (authoring-only,
  ADR-003); меш-текст и текстовые атласы используют эти шрифты, `DejaVu Sans Mono` и шрифт
  5×7 не используются. Шрифты и провенанс — `src/textures/fonts/`, `src/textures/ATTRIBUTION.md`,
  `src/textures/texture_manifest.json`; геометрия букв запечена в OBJ, PNG-атласы закоммичены.
- Blender в сборке уровня/CI не требуется.

# Attribution - bando_v3 custom models (T-011-nemotron-new-levels)

All `bv3_*` models in this `custom/` tree are **original procedural models
created for the FuckPV project** by the content agent for task
`T-011-nemotron-new-levels`. They are not downloaded or derived from any
third-party asset library.

- **Author:** FuckPV content (T-011-nemotron-new-levels)
- **License:** **CC0-1.0** (generated model data and generator scripts)
- **Generator:** deterministic headless Blender 5.3 scripts (`build_<id>.py`)
  plus the shared `_common.py`; neutral export via
  `tools/blender/export_scene.py` (skill contract `.opencode/skills/
  blender-level-assets/SKILL.md`) -> canonical OBJ/MTL + `manifest.json` +
  `asset.json`. Authoring uses OFL-1.1 **PT Sans Narrow Bold / Russo One /
  PT Mono** fonts (authoring-only, ADR-003; vendored with provenance in
  `../textures/fonts/`, `../textures/ATTRIBUTION.md`,
  `../textures/texture_manifest.json`) for Cyrillic mesh text and text
  atlases; `DejaVu Sans Mono` and the old 5×7 font are not used. Mesh text is
  converted to triangles; fonts are not redistributed in `.mtlvl`, and
  Blender is authoring-only (CI/rebuild does not need it).
- **Axis/scale:** canonical mtlvl frame (Y up, -Z forward, 1 unit = 1 m),
  imported with `mtool import-mesh --axes canonical --vertex-format prop`.
- **Signs:** all lettering is Russian (Cyrillic), no Latin text, no neon;
  emissive strengths follow palette.md / design §11 (enamel 0.45, lightbox
  0.95, lamps 1.7–2.8).

## New bv3 models

| id | description | tris | parts | AABB (min .. max) |
|---|---|---:|---:|---|
| `bv3_admin` | Factory management 36x14x15 (4 floors) with canteen annex | 5808 | 21 | [-18.38, -0.15, -7.37] .. [34.34, 17.3, 12.8] |
| `bv3_autopark` | Motor pool 26x12x6 with 3 bays and 4x4 gates | 2948 | 12 | [-13.27, -0.05, -10.7] .. [13.27, 6.42, 10.7] |
| `bv3_bench` | Wooden bench 1.5x0.5x0.8 with concrete legs | 108 | 3 | [-0.75, 0.0, -0.2908] .. [0.75, 0.8624, 0.22] |
| `bv3_board` | Notice board 1.5x1.0 on posts with papers and signs | 1224 | 7 | [-0.875, 0.0, -0.1472] .. [0.875, 2.301, 0.2472] |
| `bv3_boiler` | Brick boiler house 34x18x11 with boilers and roof breach | 3984 | 18 | [-17.3, -0.3, -9.37] .. [17.5, 13.8, 10.9] |
| `bv3_brick_pile` | Heap of broken brick and rubble 7x5x2.2 | 168 | 5 | [-3.5298, -0.05, -2.9847] .. [3.5, 2.2, 2.9335] |
| `bv3_bus_stop` | Bus stop shelter 4.5x2x2.5 with sign ОСТАНОВКА ЗАВОДСКАЯ | 2260 | 11 | [-2.4, 0.0, -1.2] .. [2.4, 2.5, 1.1] |
| `bv3_bush` | Dry bush 1.8 m: crossed cards (atlas row 1) + woody stems | 52 | 2 | [-0.9726, -0.0103, -0.8726] .. [0.9876, 1.85, 0.9376] |
| `bv3_cex1` | Main production hall CEX No.1 120x72x24 with interior | 19568 | 35 | [-64.1, -0.3, -38.9] .. [64.1, 23.7, 39.3] |
| `bv3_checkpoint` | Checkpoint 9x5x3.6 with barrier 5 m and bollard | 4812 | 16 | [-6.3, 0.0, -3.05] .. [6.0, 3.6, 3.8] |
| `bv3_chimney` | Brick chimney 45 m (D3.2->2.0), bands, platform, beacon | 1748 | 7 | [-2.75, 0.0, -2.75] .. [2.75, 47.77, 2.75] |
| `bv3_concrete_rings` | Three concrete well rings D1.5x0.9 (two stacked, one leaning) | 368 | 4 | [-0.75, 0.0, -0.7612] .. [2.65, 2.055, 1.2312] |
| `bv3_dry_tree` | Leafless dry tree ~4 m with branches and twig cards | 204 | 3 | [-1.6535, -0.0083, -1.2608] .. [1.9568, 5.1, 1.3064] |
| `bv3_fence_gate` | Service gate 7 m in wooden fence with brick pillars and signs | 3352 | 11 | [-4.18, 0.0, -3.4] .. [4.25, 6.5, 0.38] |
| `bv3_fence_wood` | High wooden fence section 4 m, h 5.5-6.0, post 0.25x6.2 | 1720 | 8 | [-2.22, 0.0, -0.22] .. [2.001, 6.4725, 0.22] |
| `bv3_garages` | Garage box module 3.6x6.2x2.7 with closed gate | 912 | 9 | [-1.95, 0.0, -3.25] .. [1.95, 3.0, 3.25] |
| `bv3_garages_open` | Open garage box module 3.6x6.2x2.7 (fly-in interior) | 1704 | 10 | [-1.95, -0.05, -3.25] .. [1.95, 3.0, 3.25] |
| `bv3_gate_arch` | Entrance arch ЗАВОД ВОСХОД (span 12 m, h 6.5) with gate leaves | 2908 | 11 | [-7.1, 0.0, -5.8] .. [7.0, 6.725, 0.5131] |
| `bv3_gms` | Fuel depot pump house 6x4x3 with pipes and fire-safety signs | 2660 | 10 | [-4.72, -0.05, -2.25] .. [3.2849, 4.0, 3.75] |
| `bv3_greenhouse` | Greenhouse 6x3x2.2 with metal frame and torn film | 540 | 4 | [-2.84, 0.0, -1.5] .. [2.84, 2.2044, 1.5] |
| `bv3_guard_booth` | Guard booth 3x3x2.8 with window, door, signs | 764 | 9 | [-1.7, -0.05, -1.7] .. [1.7, 3.45, 2.55] |
| `bv3_heat_pipe` | Heat main module 30 m: 2 insulated pipes D0.5 on supports h=1.2 | 1344 | 5 | [-15.25, 0.0, -0.95] .. [15.43, 2.2, 0.95] |
| `bv3_log` | Fallen tree trunk 3.6x0.55 m with branch stubs | 142 | 3 | [-2.0, -0.0031, -0.5183] .. [2.02, 0.9712, 0.4756] |
| `bv3_mine_cart` | Mine cart VG-4.5 3.35x1.35x1.55 m | 364 | 4 | [-1.675, 0.0, -0.6959] .. [1.675, 1.56, 0.6959] |
| `bv3_panel5` | 5-storey 1-464 panel block 30x11.5x15 with entrances and balconies | 7584 | 15 | [-15.06, 0.0, -5.89] .. [15.12, 15.05, 7.0627] |
| `bv3_panel9` | 9-storey 1-464 tower panel block 18x12x27 | 4820 | 14 | [-9.05, 0.0, -6.14] .. [9.14, 27.0, 7.3127] |
| `bv3_pipe_rack` | Pipe rack 90 m: 3 pipes D1.2/0.8/0.6, 11 portal supports | 2764 | 11 | [-45.4, 0.0, -2.15] .. [45.4, 7.52, 2.15] |
| `bv3_power_pole` | 110 kV power pole PB 110-3, h 19.5 m, traverses 14.5 | 280 | 4 | [-0.9, 0.0, -3.1] .. [0.9, 19.5, 3.1] |
| `bv3_power_wire` | Sagging 110 kV wire span 60 m (3 phases + ground wire) | 256 | 2 | [-30.0037, 12.265, -2.835] .. [30.0037, 19.1299, 2.835] |
| `bv3_rail_tank` | Railway tank car 12x2.8x3.2 (60 m3) on bogies | 1788 | 10 | [-6.35, 0.0, -1.3941] .. [6.45, 3.53, 1.51] |
| `bv3_ruins` | Ruins of old brick workshop 30x20, walls 3-8 m, no roof | 4056 | 12 | [-15.225, -0.05, -10.225] .. [15.225, 8.9539, 10.3161] |
| `bv3_scrap_metal` | Scrap metal heap 6x4x2: beams, pipes, sheets | 168 | 5 | [-2.8568, 0.04, -1.8403] .. [2.8568, 1.921, 1.836] |
| `bv3_shed` | Storage shed / canopy 20x10x5 with open front | 1696 | 12 | [-10.3, -0.05, -5.145] .. [10.3, 5.0989, 5.145] |
| `bv3_slab_stack` | Stack of concrete slabs 6x1.5x0.25 (6 layers) | 180 | 3 | [-3.1, -0.1132, -0.85] .. [3.9744, 1.8132, 0.83] |
| `bv3_slate_pile` | Heap of broken slate (asbestos-cement sheets) 4x3x1.1 | 144 | 2 | [-1.9005, 0.02, -1.3241] .. [2.05, 1.0732, 1.5169] |
| `bv3_stele` | Factory stele ЗАВОД ВОСХОД 6x2.4 on 8x2x0.8 pedestal | 4148 | 7 | [-4.08, 0.0, -1.08] .. [4.08, 3.38, 1.08] |
| `bv3_street_lamp` | Sodium street lamp h=9 m with 1.5 m console and HPS lens | 116 | 6 | [-0.25, 0.0, -0.25] .. [2.05, 9.0, 0.25] |
| `bv3_stump` | Tree stump D0.78x0.75 with roots | 132 | 3 | [-0.7555, -0.0206, -0.7074] .. [0.8011, 0.75, 0.7956] |
| `bv3_tank_rgs` | Horizontal RGS tank D2.8x12 m on two saddles | 1192 | 8 | [-7.26, 0.0, -1.5] .. [6.25, 3.75, 1.58] |
| `bv3_toilet` | Soviet street toilet booth 2x2x2.6 | 420 | 7 | [-1.2, -0.05, -1.2] .. [1.2, 2.95, 1.2] |
| `bv3_tp` | Transformer substation TP No.4 6x4x3 brick | 3344 | 11 | [-3.25, -0.05, -2.25] .. [3.283, 4.55, 3.1] |
| `bv3_trash_pile` | Heap of household garbage 4x3x1.1 (bags, boxes, boards) | 332 | 6 | [-2.0, -0.02, -1.5] .. [2.0, 1.081, 1.5] |
| `bv3_unloading` | Loading dock 8x12x3 with ramp and canopy | 1816 | 9 | [-4.2, -0.1261, -6.1349] .. [4.2, 3.2959, 6.0784] |
| `bv3_watchtower` | 16 m braced watchtower with booth, ladder, searchlight, beacon | 2514 | 9 | [-2.12, 0.0, -2.155] .. [2.12, 19.15, 2.12] |
| `bv3_watertower` | Rozhnovsky VBR-50 water tower 21.5 m with water booth | 3884 | 14 | [-2.0, 0.0, -2.0] .. [8.7, 21.75, 2.0] |
| `bv3_weeds` | Dry weeds cluster (5 crossed cards, 4x4 atlas cells) | 20 | 1 | [-1.0249, 0.0, -0.8986] .. [0.845, 1.35, 1.0019] |
| **Total** | 46 new models | **101316** | | |

## Reused legacy bando_v2 custom models (copied unchanged, CC0-1.0)

| id | description | tris | parts |
|---|---|---:|---:|
| `bv_gantry_crane` | Procedural 44 m gantry crane (Z05) | 2054 | 4 |
| `bv_glow_cross_unit` | Reusable crossed glow/halo card unit (1 m) | 4 | 1 |
| `bv_light_mast` | h20 floodlight mast with 4 heads (Z10/L04) | 232 | 3 |
| **Total** | 3 legacy models | **2290** | |

Legacy models keep the bando_v2 raw Blender-frame OBJ contract and are
imported with `--axes blender` (as in bando_v2).

## Rebuild

```powershell
# Authoring-only (needs Blender 5.3, regenerates committed neutral sources):
python levels/bando_v3/src/custom/rebuild_sources.py --jobs 4

# Deterministic CI/level rebuild (no Blender):
python levels/bando_v3/build_custom_assets.py --asset-dir <ASSET_DIR>
```

`asset.json` in each folder documents parts, materials (variant/emissive),
colliders (canonical boxes), placement notes and AABB for T-012.

## T-023 additions/rework (original CC0 models, Blender 5.3 headless)

New models added for task T-023-nemotron-new-levels (all original, CC0-1.0,
same generator contract as above):

| id | description | tris |
|---|---|---:|
| `bv3_bus_liaz677` | LiAZ-677 city bus 10.57x2.5x3.03 | 260 |
| `bv3_glass_block_section` | Glass-block wall section 2.0x2.0 m | 12 |
| `bv3_heat_node` | Brick heat distribution chamber 3.2x2.4x2.5 | 240 |
| `bv3_ktp` | KTPN-250 kiosk transformer substation | 144 |
| `bv3_lv_pole` | Concrete line pole SV 95-2 h 9.5 m | 84 |
| `bv3_mtz80` | MTZ-80 Belarus tractor | 296 |
| `bv3_pipe_support` | T-shaped pipe-rack support h 5.3 m | 60 |
| `bv3_po2_section` | Concrete fence section PO-2 | 60 |
| `bv3_rsp_lamp` | Hanging industrial bell lamp RSP-05-400 | 44 |
| `bv3_semaphore` | Two-wing railway semaphore h 10.9 m | 244 |
| `bv3_shr_cabinet` | Street distribution cabinet ShR11 | 120 |
| `bv3_zil130` | ZIL-130 flatbed truck | 332 |

Rebuilt with T-023 interiors: `bv3_admin`, `bv3_autopark`, `bv3_boiler`,
`bv3_checkpoint`, `bv3_garages_open`, `bv3_gms`, `bv3_shed`, `bv3_tp`.
CC0 props re-decimated for the tri budget (UVs/materials kept): 13 models
under `src/cc0/` (see their `asset.json` `decimation` records).
New procedural texture `bv3_glass_blocks` (256x256 dxt1) generated by
`levels/bando_v3/src/textures/gen_bv3_textures.py` (CC0-1.0 pixels).

# bando_v2 CC0 asset attribution & manifest

**Task:** T-005a-nemotron-new-levels. **Generated:** 2027-01-01.

All models in this directory are released under **CC0 1.0 Universal (Public Domain Dedication)**; attribution is recorded here for provenance even though CC0 does not require it.  No CC-BY assets are used.

The machine-readable summary is [`asset_manifest.json`](asset_manifest.json) (array of per-asset records); each folder also has `asset.json` with exact `mesh://`/`tex://` references, AABBs, hashes and conversion details.

## Pipeline

- Sources: [Grab3D](https://grab3d.com/) (keyless JSON API + direct GLB) and [Poly Haven](https://polyhaven.com/) (files API, glTF 1K bundle).  Raw downloads, archives and Blender `.blend` files are **not** committed; the neutral OBJ/MTL/PNG sources are.

- Conversion: headless Blender 5.3 (`src/cc0/blender_convert.py` via each folder's `convert.py`): transform bake + join + Decimate COLLAPSE to the per-asset budget + XZ-centre/base-Y=0 normalisation + base-colour texture downscale to 512 px PNG.  Normal/roughness/AO maps are discarded (retro diffuse-only pipeline).

- Import: `python levels/bando_v2/build_cc0_assets.py --asset-dir <DIR>` runs `tools/mtool.py import-mesh --axes blender` and `pack-texture`; outputs are generated and not committed.

- Axes: committed OBJ is native Blender (Z up); `--axes blender` applies the single documented proper rotation to canonical Y-up/-Z. This is the same matrix the T-002 `tools/blender/export_scene.py` bridge applies internally; the two paths must not be chained.

- **Totals: 35 assets, 49922 imported triangles (budget 55 000), 88 `.mtmesh` parts, 46 embedded PNG textures.**  The high part counts on a few multi-material Grab3D models (trailer 19, watchtower 15, tower-crane reference 8, cone 4) are the importer's one-mesh-per-material split; T-006 should merge by zone/material for the draw-call budget.


## Assets

| ID | Title | Author | License | Source | tris raw -> final | PNG | Zones |
|---|---|---|---|---|---:|---:|---|
| `g3d_tower_crane_ref` | Construction Crane | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/buildings/construction-crane/) / [file](https://grab3d.com/dl/construction-crane/construction-crane.glb) | 15254 -> **2200** | 2 | Z04, reference |
| `g3d_scaffolding` | Scaffolding | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/buildings/scaffolding/) / [file](https://grab3d.com/dl/scaffolding/scaffolding.glb) | 13592 -> **3000** | 1 | Z08, Z02 |
| `g3d_cable_reel` | Cable Reel | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/tools/cable-reel/) / [file](https://grab3d.com/dl/cable-reel/cable-reel.glb) | 13568 -> **1300** | 2 | Z04, Z01 |
| `g3d_site_office` | Site Office | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/buildings/site-office/) / [file](https://grab3d.com/dl/site-office/site-office.glb) | 14052 -> **2600** | 2 | Z04, Z10 |
| `g3d_trailer` | Truck Trailer | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/vehicles/truck-trailer/) / [file](https://grab3d.com/dl/truck-trailer/truck-trailer.glb) | 28804 -> **3200** | 1 | Z13 |
| `g3d_dumpster` | Dumpster | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/dumpster/) / [file](https://grab3d.com/dl/dumpster/dumpster.glb) | 15508 -> **1300** | 1 | Z13, Z01 |
| `g3d_container_20ft` | Shipping Container | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/shipping-container-proz/) / [file](https://grab3d.com/dl/shipping-container-proz/shipping-container-proz.glb) | 4208 -> **1500** | 1 | Z06, Z01, Z13 |
| `g3d_pallet` | Wooden Pallet | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/wooden-pallet/) / [file](https://grab3d.com/dl/wooden-pallet/wooden-pallet.glb) | 3916 -> **450** | 1 | Z01, Z02, Z06 |
| `g3d_traffic_cone` | Traffic Cone | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/traffic-cone/) / [file](https://grab3d.com/dl/traffic-cone/traffic-cone.glb) | 5968 -> **400** | 1 | Z01, Z10, Z12 |
| `g3d_chain_fence` | Chain Link Fence | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/chain-link-fence/) / [file](https://grab3d.com/dl/chain-link-fence/chain-link-fence.glb) | 43004 -> **1600** | 1 | Z10 |
| `g3d_watchtower` | Guard Tower | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/buildings/guard-tower/) / [file](https://grab3d.com/dl/guard-tower/guard-tower.glb) | 38232 -> **3000** | 1 | Z10 |
| `g3d_concrete_barrier` | Concrete Barrier | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/concrete-barrier/) / [file](https://grab3d.com/dl/concrete-barrier/concrete-barrier.glb) | 2112 -> **1100** | 1 | Z01, Z10 |
| `g3d_beam_stack` | Steel Beam Stack | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/props/steel-beam-stack/) / [file](https://grab3d.com/dl/steel-beam-stack/steel-beam-stack.glb) | 11268 -> **1400** | 1 | Z05, Z13 |
| `g3d_concrete_pipes` | Concrete Pipes | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/props/concrete-pipe/) / [file](https://grab3d.com/dl/concrete-pipe/concrete-pipe.glb) | 5912 -> **1100** | 1 | Z05, Z13, Z07 |
| `g3d_barrel_stack` | Barrel Stack | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/props/barrel-stack/) / [file](https://grab3d.com/dl/barrel-stack/barrel-stack.glb) | 19508 -> **1300** | 1 | Z07, Z13 |
| `g3d_fire_escape` | Metal Fire Escape | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/city/fire-escape/) / [file](https://grab3d.com/dl/fire-escape/fire-escape.glb) | 3300 -> **1200** | 1 | Z02, Z14 |
| `g3d_rusty_car` | Overgrown Rusty Car | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/vehicles/rusty-car-overgrown/) / [file](https://grab3d.com/dl/rusty-car-overgrown/rusty-car-overgrown.glb) | 30369 -> **2000** | 1 | Z13 |
| `g3d_metal_crate` | Metal Crate | Grab3D | CC0-1.0 | [page](https://grab3d.com/models/props/metal-crate/) / [file](https://grab3d.com/dl/metal-crate/metal-crate.glb) | 10440 -> **800** | 2 | Z02, Z03 |
| `ph_overhead_crane` | Overhead Crane | Timothy3D | CC0-1.0 | [page](https://polyhaven.com/a/overhead_crane) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/overhead_crane/overhead_crane_1k.gltf) | 89964 -> **4500** | 2 | Z02 |
| `ph_flood_lights` | Flood Lights | James Ray Cock | CC0-1.0 | [page](https://polyhaven.com/a/flood_lights) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/flood_lights/flood_lights_1k.gltf) | 76868 -> **1799** | 2 | Z10, Z01 |
| `ph_industrial_pipes` | Modular Industrial Pipes 01 | Jorge Camacho | CC0-1.0 | [page](https://polyhaven.com/a/modular_industrial_pipes_01) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/modular_industrial_pipes_01/modular_industrial_pipes_01_1k.gltf) | 12340 -> **1400** | 2 | Z07 |
| `ph_rollershutter_door` | Rollershutter Door | MP | CC0-1.0 | [page](https://polyhaven.com/a/rollershutter_door) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/rollershutter_door/rollershutter_door_1k.gltf) | 1104 -> **1104** | 2 | Z11, Z02 |
| `ph_chinese_sofa` | Chinese Sofa | Kirill Sannikov | CC0-1.0 | [page](https://polyhaven.com/a/chinese_sofa) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/chinese_sofa/chinese_sofa_1k.gltf) | 704 -> **704** | 1 | Z01 |
| `ph_wooden_table` | Wooden Table 02 | Serhii Khromov | CC0-1.0 | [page](https://polyhaven.com/a/wooden_table_02) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/wooden_table_02/wooden_table_02_1k.gltf) | 196 -> **196** | 1 | Z01 |
| `ph_wooden_chair` | Painted Wooden Chair 01 | Kuutti Siitonen | CC0-1.0 | [page](https://polyhaven.com/a/painted_wooden_chair_01) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/painted_wooden_chair_01/painted_wooden_chair_01_1k.gltf) | 724 -> **724** | 1 | Z01 |
| `ph_television` | Television 01 | Gabriel Radić | CC0-1.0 | [page](https://polyhaven.com/a/Television_01) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/Television_01/Television_01_1k.gltf) | 1918 -> **1500** | 1 | Z01 |
| `ph_toolbox` | Metal Toolbox | Mateusz Sadek | CC0-1.0 | [page](https://polyhaven.com/a/metal_toolbox) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/metal_toolbox/metal_toolbox_1k.gltf) | 14228 -> **1200** | 1 | Z01, Z03 |
| `ph_barrel_stove` | Barrel Stove | MP | CC0-1.0 | [page](https://polyhaven.com/a/barrel_stove) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/barrel_stove/barrel_stove_1k.gltf) | 11404 -> **1499** | 1 | Z01 |
| `ph_boombox` | Boombox | Thomas Paul Mouilleron | CC0-1.0 | [page](https://polyhaven.com/a/boombox) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/boombox/boombox_1k.gltf) | 10168 -> **1200** | 2 | Z01 |
| `ph_hanging_lamp` | Hanging Industrial Lamp | Kuutti Siitonen | CC0-1.0 | [page](https://polyhaven.com/a/hanging_industrial_lamp) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/hanging_industrial_lamp/hanging_industrial_lamp_1k.gltf) | 9530 -> **800** | 2 | Z03, Z02 |
| `ph_wall_lamp` | Industrial Wall Lamp | Kuutti Siitonen | CC0-1.0 | [page](https://polyhaven.com/a/industrial_wall_lamp) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/industrial_wall_lamp/industrial_wall_lamp_1k.gltf) | 4446 -> **599** | 2 | Z03, Z02 |
| `ph_fluorescent_lamp` | Mounted Fluorescent Lights | Ulan Cabanilla | CC0-1.0 | [page](https://polyhaven.com/a/mounted_fluorescent_lights) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/mounted_fluorescent_lights/mounted_fluorescent_lights_1k.gltf) | 17820 -> **1100** | 1 | Z11, Z02 |
| `ph_barrel` | Barrel_01 | Jorge Camacho | CC0-1.0 | [page](https://polyhaven.com/a/Barrel_01) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/Barrel_01/Barrel_01_1k.gltf) | 2682 -> **699** | 1 | Z01, Z07 |
| `ph_wooden_crate` | Wooden Crate 01 | James Ray Cock | CC0-1.0 | [page](https://polyhaven.com/a/wooden_crate_01) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/wooden_crate_01/wooden_crate_01_1k.gltf) | 6576 -> **899** | 1 | Z01, Z02 |
| `ph_old_tyre` | Old Tyre | MP | CC0-1.0 | [page](https://polyhaven.com/a/old_tyre) / [file](https://dl.polyhaven.org/file/ph-assets/Models/gltf/1k/old_tyre/old_tyre_1k.gltf) | 2880 -> **549** | 1 | Z13, Z01 |

## Selection notes / substitutions

- **20 ft container:** used Grab3D `shipping-container-proz` (6.128 x 2.44 x 2.591 m, matching the design's 6.06 x 2.44 x 2.59 m ISO container) instead of the Kenney/Mint container; no Kenney download was required.
- **Watchtower:** Grab3D `guard-tower` (~14.4 m) covers the Z10 perimeter tower; the catalog had no dedicated CC0 watchtower.
- **Fence:** Grab3D `chain-link-fence` is a decimated geometry module; if the wire density is too low after decimation, T-006 may prefer the project's own alpha-card fence (the PH `modular_chainlink_fence` was not imported to save triangle budget).
- **Barrels:** Grab3D `barrel-stack` covers the barrel cluster; the single PH `Barrel_01` is also included for club/yard dressing.
- **Tower crane:** Grab3D `construction-crane` is kept as a small decor/reference model only; the 112 m hero crane is the separate custom model owned by the parallel agent.
- Catalog items not downloaded were cut for the 55k-triangle / ~35-asset budget or because an equivalent was selected (e.g. additional vehicles, rocks/weeds, duplicate furniture, Kenney/Quaternius packs).  Nothing required by the task list is missing; see the task return report for the explicit skip list.

## Grab3D origin / AI disclosure

Grab3D models are built procedurally with Blender scripts whose scripts were written with an AI coding assistant; no generative AI model produced the geometry or textures directly (per each model's `manifest.json`/`LICENSE.txt`).  Recorded here for provenance.

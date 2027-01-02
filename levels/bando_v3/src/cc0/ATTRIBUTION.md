# Attribution - bando_v3 CC0 model library (reused from bando_v2)

All assets in this `cc0/` tree are **neutral neutral-source conversions of
CC0-1.0 models** (Grab3D Cozy Industrial and Poly Haven) copied from the
archived `levels/bando_v2/src/cc0/` tree for task `T-011-nemotron-new-levels`
(`bando_v3`, «Завод „Восход“»). Original authors, source URLs, retrieval
dates and original licenses are preserved in `asset_manifest.json`.

- **License:** CC0-1.0 (public domain dedication) for all models.
- **Source tree:** `levels/bando_v2/src/cc0` (read-only archive; unchanged).
- **Conversion:** one-time headless Blender conversion (`blender_convert.py`
  + per-asset `convert.py`), committed as neutral OBJ/PNG/asset.json.
- **Runtime rebuild:** `levels/bando_v3/build_cc0_assets.py` runs
  `mtool import-mesh --axes blender` and `pack-texture`; no Blender needed.
- **Excluded from bando_v2 set (not copied):** `g3d_watchtower` (replaced by
  new 16 m `bv3_watchtower`), `g3d_tower_crane_ref` (reference only),
  `ph_boombox`, `ph_chinese_sofa`, `ph_television` (vice-city club aesthetic).

| id | title | author | source | license |
|---|---|---|---|---|
| `g3d_scaffolding` | Scaffolding | Grab3D | https://grab3d.com/models/buildings/scaffolding/ | CC0-1.0 |
| `g3d_cable_reel` | Cable Reel | Grab3D | https://grab3d.com/models/tools/cable-reel/ | CC0-1.0 |
| `g3d_site_office` | Site Office | Grab3D | https://grab3d.com/models/buildings/site-office/ | CC0-1.0 |
| `g3d_trailer` | Truck Trailer | Grab3D | https://grab3d.com/models/vehicles/truck-trailer/ | CC0-1.0 |
| `g3d_dumpster` | Dumpster | Grab3D | https://grab3d.com/models/city/dumpster/ | CC0-1.0 |
| `g3d_container_20ft` | Shipping Container | Grab3D | https://grab3d.com/models/city/shipping-container-proz/ | CC0-1.0 |
| `g3d_pallet` | Wooden Pallet | Grab3D | https://grab3d.com/models/city/wooden-pallet/ | CC0-1.0 |
| `g3d_traffic_cone` | Traffic Cone | Grab3D | https://grab3d.com/models/city/traffic-cone/ | CC0-1.0 |
| `g3d_chain_fence` | Chain Link Fence | Grab3D | https://grab3d.com/models/city/chain-link-fence/ | CC0-1.0 |
| `g3d_concrete_barrier` | Concrete Barrier | Grab3D | https://grab3d.com/models/city/concrete-barrier/ | CC0-1.0 |
| `g3d_beam_stack` | Steel Beam Stack | Grab3D | https://grab3d.com/models/props/steel-beam-stack/ | CC0-1.0 |
| `g3d_concrete_pipes` | Concrete Pipes | Grab3D | https://grab3d.com/models/props/concrete-pipe/ | CC0-1.0 |
| `g3d_barrel_stack` | Barrel Stack | Grab3D | https://grab3d.com/models/props/barrel-stack/ | CC0-1.0 |
| `g3d_fire_escape` | Metal Fire Escape | Grab3D | https://grab3d.com/models/city/fire-escape/ | CC0-1.0 |
| `g3d_rusty_car` | Overgrown Rusty Car | Grab3D | https://grab3d.com/models/vehicles/rusty-car-overgrown/ | CC0-1.0 |
| `g3d_metal_crate` | Metal Crate | Grab3D | https://grab3d.com/models/props/metal-crate/ | CC0-1.0 |
| `ph_overhead_crane` | Overhead Crane | Timothy3D | https://polyhaven.com/a/overhead_crane | CC0-1.0 |
| `ph_flood_lights` | Flood Lights | James Ray Cock | https://polyhaven.com/a/flood_lights | CC0-1.0 |
| `ph_industrial_pipes` | Modular Industrial Pipes 01 | Jorge Camacho | https://polyhaven.com/a/modular_industrial_pipes_01 | CC0-1.0 |
| `ph_rollershutter_door` | Rollershutter Door | MP | https://polyhaven.com/a/rollershutter_door | CC0-1.0 |
| `ph_wooden_table` | Wooden Table 02 | Serhii Khromov | https://polyhaven.com/a/wooden_table_02 | CC0-1.0 |
| `ph_wooden_chair` | Painted Wooden Chair 01 | Kuutti Siitonen | https://polyhaven.com/a/painted_wooden_chair_01 | CC0-1.0 |
| `ph_toolbox` | Metal Toolbox | Mateusz Sadek | https://polyhaven.com/a/metal_toolbox | CC0-1.0 |
| `ph_barrel_stove` | Barrel Stove | MP | https://polyhaven.com/a/barrel_stove | CC0-1.0 |
| `ph_hanging_lamp` | Hanging Industrial Lamp | Kuutti Siitonen | https://polyhaven.com/a/hanging_industrial_lamp | CC0-1.0 |
| `ph_wall_lamp` | Industrial Wall Lamp | Kuutti Siitonen | https://polyhaven.com/a/industrial_wall_lamp | CC0-1.0 |
| `ph_fluorescent_lamp` | Mounted Fluorescent Lights | Ulan Cabanilla | https://polyhaven.com/a/mounted_fluorescent_lights | CC0-1.0 |
| `ph_barrel` | Barrel_01 | Jorge Camacho | https://polyhaven.com/a/Barrel_01 | CC0-1.0 |
| `ph_wooden_crate` | Wooden Crate 01 | James Ray Cock | https://polyhaven.com/a/wooden_crate_01 | CC0-1.0 |
| `ph_old_tyre` | Old Tyre | MP | https://polyhaven.com/a/old_tyre | CC0-1.0 |

Total: 30 CC0 models.

Blender itself is GPL; per the official Blender position and ADR-001,
exported model data is not a derivative of Blender code.

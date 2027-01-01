# Attribution - bando_v2 custom procedural models (T-005b)

All files in this `custom/` tree are **original procedural models created for
the FuckPV project** by the project content agent for task
`T-005b-nemotron-new-levels`. They are **not** downloaded or derived from any
third-party asset library.

- **Author:** FuckPV content (T-005b-nemotron-new-levels)
- **License:** **CC0-1.0** (Creative Commons Zero v1.0 Universal)
- **Generator:** deterministic headless Blender 5.3 Python scripts
  (`build_<id>.py`) plus the shared `bv_common.py` geometry/OBJ writer.
- **Built-in font:** lettering uses Blender's bundled Bfont (ASCII only),
  converted to mesh at build time. No external fonts, textures, models or
  other assets are used.
- **Geometry:** boxes, low-segment cylinders/tubes, UV spheres and Bfont text
  only; flat-shaded normals derived from winding. Retro low-poly budget.

Blender itself is GPL, but per the official Blender position and ADR-001,
exported model data is not a derivative of Blender code. The CC0 grant above
covers the generated model data and the generator scripts in this folder.

## Asset list

Neutral sources are `<id>.obj` + `<id>.mtl` + `asset.json` next to each
`build_<id>.py`. The OBJ is authored in the Blender default frame
(Z up, metres) and imported with
`mtool import-mesh ... --axes blender --vertex-format prop`; the importer
splits each OBJ into one `.mtmesh` per `(group, material)` pair.

| id | description | tris | parts |
|---|---|---:|---:|
| `bv_tower_crane_112` | Z04 hero lattice tower crane, 104 m mast, 66 m main jib, 18 m counter-jib, trolley, cable/hook, 3 beacons | 4794 | 6 |
| `bv_gantry_crane` | Z05 44 m span gantry crane, 4 braced legs, rail bogies, hoist, cab | 2054 | 4 |
| `bv_neon_signs` | `NODE-9` 6x1.6, `SHOP-03` 4x1.2, `OPEN` 1.6x0.8; panel/text/tube groups | 1892 | 9 |
| `bv_string_lights` | 2 h7 poles, 8 sagging cables, 120 merged bulbs, 120 crossed halo cards | 4368 | 5 |
| `bv_glow_cross_unit` | reusable 1x1 crossed glow planes, full 0..1 UVs | 4 | 1 |
| `bv_light_mast` | h20 floodlight mast with 4 tilted heads | 232 | 3 |
| `bv_watchtower` | h14 braced watchtower, 4x4 deck, ladder, booth, searchlight, beacon | 1402 | 6 |
| `bv_club_props` | barrel stove, workbench+toolbox, flagpole+flag, h16 antenna+beacon, bench, table | 784 | 11 |
| **Total** |  | **15530** | **45** |

Combined triangle count is well under the task budget of 45 000; every
imported part is far below the 60 000-vertex `.mtmesh` v1 limit.

## Material / runtime contract for T-006

Material names are semantic (`mat_warm_bulb`, `mat_neon_magenta`,
`mat_neon_cyan`, `mat_red_beacon`, `mat_warm_lamp`, ...). T-006 assigns
`variant: "emissive"` / `"glow"` and tints in `level.json`; see each
`asset.json` `part_info[]` for the suggested variant, emissive strength,
tint, collider hints and per-asset placement notes.

- `cable_hook` (crane) and `hoist_cable` (gantry) and all halo/bulb/neon
  parts are **non-colliding**.
- `halo_quads` and `glow_cross` are double-sided radial cards; they need the
  T19 radial glow texture and the `glow` variant.
- The glow cross unit is centred on the origin and scaled per source; all
  standing assets have their base at z=0 and are centred on x=y=0 in the
  Blender source frame.
- Axis conversion: `(x, y, z)_blender -> (-x, z, y)_canonical`. The crane
  main jib points along Blender -X (canonical +X after import); the
  placement yaw aims it west for Z04.

## Rebuild

```powershell
# Regenerate OBJ/MTL/asset.json (optional; committed sources are current):
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" `
  --background --factory-startup `
  --python levels/bando_v2/src/custom/<id>/build_<id>.py

# Deterministic OBJ -> .mtmesh rebuild into an asset directory:
python levels/bando_v2/build_custom_assets.py --asset-dir <ASSET_DIR>
```

Two rebuilds into different asset directories produce byte-identical
`.mtmesh` files (verified for T-005b).

# bando_v2 texture sources (T-005c)

Deterministic, from-scratch texture set for the `bando_v2` level. This folder is
the single source of truth for the 24 design-doc texture slots T01..T24 plus
anti-tiling variants (38 PNGs total). Generated `.mttex` are **not** committed;
they are rebuilt into an asset root by `../../build_textures.py`.

* Design: `docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md` section 7 (T01-T24, anti-tiling) and section 8 (light colours).
* Licence/provenance: see [ATTRIBUTION.md](ATTRIBUTION.md). All pixels CC0-1.0; generator code MIT.

## Files

| File | Purpose |
|---|---|
| `gen_bv_textures.py` | Generates every PNG + `texture_manifest.json` (surfaces, hazard, detail, glow, registry). |
| `bv_atlases.py` | Atlas/sprite drawing: neon, graffiti, zone signs, arrows, 4x4 prop atlas. |
| `texture_manifest.json` | Per-slot/variant metadata: id, file, size, source, licence, seed, tileable, format, atlas grid, SHA-256. |
| `ATTRIBUTION.md` | CC0 provenance, reviewed external IDs, replacement procedure. |
| `bv_*.png` | The 38 committed source images (8-bit RGB or RGBA PNG, filter 0). |

## Regenerate PNGs (deterministic)

```
python levels/bando_v2/src/textures/gen_bv_textures.py
```

Re-writes the PNGs and `texture_manifest.json` in this folder. Fixed seeds,
stdlib + `tools/mtgen/texcore.py` only; two runs produce byte-identical files.
Do not hand-edit generated PNGs; change the generator instead.

## Pack into .mttex (deterministic)

```
python levels/bando_v2/build_textures.py --asset-dir <asset-root>
```

Outputs:

```
<asset-root>/levels/bando_v2/<id>.mttex
```

and the level material references them as:

```
tex://levels/bando_v2/<id>.mttex
```

The builder decodes each PNG with the same decoder as `mtool pack-texture`,
encodes with the canonical `texcore.encode_mttex`, round-trip validates with
`mtlvl_build._parse_mttex`, verifies the manifest PNG SHA-256, and writes
`texture_build_report.json` next to the `.mttex`.

Formats / flags chosen per slot:

* opaque surfaces + prop atlas: `dxt1` (BC1), full mip chain;
* `bv_detail_noise`: `r8` (the shader reads `.rgb`; GL backend replicates R to RGB as luminance);
* glow / arrows / neon / graffiti / zone atlases: `rgba8` (alpha required);
* tileable surfaces/detail set mttex flag bit0 (repeat wrap); atlases set bit1; alpha sprites set bit2.

The stock `mtool pack-texture` CLI always writes `tileable=false` and cannot
emit R8/atlas flags, which is why the builder calls the shared writer directly.
Every PNG is still run through the real CLI as a compatibility gate:

```
# example gate over all PNGs (PowerShell)
$out = "$env:TEMP\bv_cli"; New-Item -ItemType Directory -Force $out | Out-Null
Get-ChildItem levels/bando_v2/src/textures/*.png | ForEach-Object {
  python tools/mtool.py pack-texture $_.FullName --out "$out/$($_.BaseName).mttex" --force
}
```

## Slot and variant table

| Slot | Primary id | Size | Format | Tile | Variants |
|---|---|---:|---|---|---|
| T01 | `bv_concrete_wall` | 512 | dxt1 | yes | `_b` warm, `_c` cool |
| T02 | `bv_concrete_floor` | 512 | dxt1 | yes | `_b` oily, `_c` dusty |
| T03 | `bv_concrete_block` | 256 | dxt1 | yes | - |
| T04 | `bv_asphalt` | 512 | dxt1 | yes | `_b` faded/oil, `_c` fresh dark |
| T05 | `bv_gravel` | 256 | dxt1 | yes | - |
| T06 | `bv_ground_dirt` | 512 | dxt1 | yes | - |
| T07 | `bv_corr_rust` | 512 | dxt1 | yes | `_b` heavy rust, `_c` graphite |
| T08 | `bv_corr_teal` | 512 | dxt1 | yes | `_b` more rust |
| T09 | `bv_corr_green` | 512 | dxt1 | yes | `_b` more rust |
| T10 | `bv_container` | 512 | dxt1 | yes | - (tint via material/vertex colour) |
| T11 | `bv_metal_plate` | 256 | dxt1 | yes | - |
| T12 | `bv_metal_grate` | 256 | dxt1 | yes | - |
| T13 | `bv_shutter` | 256 | dxt1 | yes | - |
| T14 | `bv_brick_old` | 512 | dxt1 | yes | `_b` bordeaux, `_c` weathered |
| T15 | `bv_wood_old` | 256 | dxt1 | yes | - |
| T16 | `bv_roof_bitumen` | 256 | dxt1 | yes | - |
| T17 | `bv_hazard` | 256 | dxt1 | yes | - |
| T18 | `bv_detail_noise` | 256 | r8 | yes | - |
| T19 | `bv_glow_radial` | 128 | rgba8 | no | `bv_glow_flare` (+cross/star) |
| T20 | `bv_neon_sign_atlas` | 512x256 | rgba8 | no | 2x2 cells |
| T21 | `bv_graffiti_atlas` | 512 | rgba8 | no | 2x4 cells |
| T22 | `bv_zone_sign_atlas` | 512 | rgba8 | no | 4x4 cells |
| T23 | `bv_arrow_decal` | 128 | rgba8 | no | `bv_arrow_decal_magenta` |
| T24 | `bv_prop_atlas` | 512 | dxt1 | no | 4x4 cells |

Anti-tiling usage (design section 7): assign the `_b/_c` variants and different
UV offsets/scales across neighbouring chunks; use the detail map; break large
surfaces with the decals/atlases.

## Atlas cell maps (row-major, top-left origin)

* **T20 neon** `bv_neon_sign_atlas.png`, 2 cols x 2 rows, cell 256x128:
  0 `NODE-9` (magenta + cyan, `NORTH NODE`), 1 `SHOP-03` (cold + `EAST HALL`),
  2 `OPEN` (amber + `24 H`), 3 cyan right arrow (+ magenta chevron).
* **T21 graffiti** `bv_graffiti_atlas.png`, 2 cols x 4 rows, cell 256x128:
  0 big `9` + swoosh, 1 `NO NODE` tag, 2 skull, 3 gear/cog with `9`,
  4 `RUST` drip tag, 5 three chevrons + stars, 6 `X` marker, 7 crown + `9`.
* **T22 zones** `bv_zone_sign_atlas.png`, 4x4, cell 128:
  0..13 = `Z01 CLUB`, `Z02 HGR A`, `Z03 HGR B`, `Z04 CRANE`, `Z05 GANTRY`,
  `Z06 MAZE`, `Z07 SILO`, `Z08 SCAF`, `Z09 WAY`, `Z10 FENCE`, `Z11 BUNK`,
  `Z12 GATES`, `Z13 JUNK`, `Z14 STACK`; 14 = hazard `!`; 15 = `EXIT` arrow.
* **T24 props** `bv_prop_atlas.png`, 4x4, cell 128:
  barrel, crate, pallet, tire, cone, jerrycan, toolbox, wrench, hanging lamp,
  cable reel, pipe, road barrier, cement bag, extinguisher, trash bin, spray cans.

## Determinism / verification

* Generator: fixed seeds, no wall-clock / random / env / network use.
* Builder: no timestamps in `.mttex`; two builds into different roots were
  compared and all 38 SHA-256 hashes matched byte-for-byte.
* All PNGs pass the real `mtool pack-texture` CLI and `_parse_mttex`.
* Surfaces are seamless by construction (toroidal fBm; brick/grate/corrugation/
  stripe periods divide the tile). Visual 2x2 contact sheets were inspected.
  The `texcore.seam_check` ratio can flag strong periodic edges; the shipped
  `bando` textures show the same heuristic behaviour, so visual tiling is the
  operative seam check.

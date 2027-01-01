# ATTRIBUTION - bando_v2 texture sources (T-005c)

Level: `bando_v2` ("North Node"). Folder: `levels/bando_v2/src/textures/`.
Date: 2027-01-01.

## 1. What these files are

All 38 PNG files in this folder (the 24 design-doc slots T01..T24 plus the
required anti-tiling / colour variants) are **original procedural works**
generated deterministically by:

* `gen_bv_textures.py` - surface/material generators, noise, registry and
  manifest writer;
* `bv_atlases.py` - neon / graffiti / zone-sign / arrow / prop-atlas drawing
  and the glow sprite.

The generators use only the Python standard library and the project's own
`tools/mtgen/texcore.py` (deterministic value/fBm noise, 5x7 pixel font, PNG
writer). No network assets, no third-party pixels, no PIL/numpy and no binary
font files are used.

**Licence of the generated texture pixels: CC0-1.0**, matching
`meta.license = CC0-1.0` of the bando_v2 level (design section 1).
The generator source code carries the repository's MIT SPDX header, consistent
with the rest of `tools/`.

The 5x7 lettering is rendered from the project font table
`tools/mtgen/font5x7.py` (MIT; its header states the ASCII glyph table matches
the MIT font used by the repository). Only rendered glyph pixels end up in the
PNGs; no font binary is redistributed.

`texture_manifest.json` records, for every slot and variant: id, file, pixel
size, source, licence, fixed seed, tileable flag, mttex format, atlas grid,
generator name, PNG byte size and SHA-256.

## 2. No external texture was imported

Network access to the recommended CC0 sources **was available** during T-005c
(Poly Haven `https://api.polyhaven.com/files/concrete_wall_001` returned 200
and the ambientCG API returned 200 on 2027-01-01). The decision to ship a fully
procedural set was deliberate, not a download failure:

1. **Deterministic offline rebuild** - the committed PNGs and the generator
   reproduce byte-identical sources and `.mttex` without network access,
   matching ADR-001 section D4 and the no-network CI policy.
2. **Guaranteed tiling and wrap flags** - every surface uses toroidal noise and
   periods that divide the tile size, and `build_textures.py` sets the mttex
   tileable/atlas/alpha flags correctly (the stock `pack-texture` CLI marks
   imports non-tileable, which the compiler maps to clamp wrap).
3. **Unified retro art direction** - design section 10.6 asks for muted,
   palette-consistent diffuse maps that do not look like photorealistic PBR;
   the procedural set shares one industrial palette (rust orange, faded teal,
   ochre, graphite, bordeaux) and the same detail scale as the shipped `bando`
   textures.
4. **No JPEG decoder in the stdlib pipeline** - the reviewed CC0 colour maps are
   JPG; the repository's T-001 PNG importer decodes PNG only and Pillow is not
   installed. Converting/downscaling external JPGs would require an extra image
   tool and a manual colour/contrast pass anyway.

The procedural generators are the mandatory offline fallback named in design
section 7 note 7 for the base surfaces, and are the same approach already
accepted for the 17 shipped `bando` textures
(`tools/research_textures/tex_bando.py`).

## 3. CC0 candidates reviewed for future drop-in replacement

These are the exact IDs from `bando_v2_design.md` section 7 and
`asset_catalog.md` section D. They are **not** bundled; they are listed for
provenance and as documented replacements. Poly Haven assets are CC0-1.0
(`https://polyhaven.com/license`); ambientCG assets are CC0-1.0
(`https://docs.ambientcg.com/license`).

| Slot | Current file (procedural) | Recommended CC0 replacement ID(s) | Source page / files API |
|---|---|---|---|
| T01 concrete wall | `bv_concrete_wall*.png` (x3) | Poly Haven `concrete_wall_001`, `cracked_concrete_wall` | https://polyhaven.com/a/concrete_wall_001 ; https://api.polyhaven.com/files/concrete_wall_001 |
| T02 concrete floor | `bv_concrete_floor*.png` (x3) | PH `concrete_floor_worn_001`, `concrete_floor_damaged_01` | https://polyhaven.com/a/concrete_floor_worn_001 |
| T03 concrete block | `bv_concrete_block.png` | PH `concrete_block_wall_02` | https://polyhaven.com/a/concrete_block_wall_02 |
| T04 asphalt | `bv_asphalt*.png` (x3) | PH `asphalt_02` (cracked), `asphalt_track` | https://polyhaven.com/a/asphalt_02 |
| T05 gravel | `bv_gravel.png` | PH `bicolour_gravel` | https://polyhaven.com/a/bicolour_gravel |
| T06 ground dirt | `bv_ground_dirt.png` | PH `brown_mud_dry`, `aerial_ground_rock` | https://polyhaven.com/a/brown_mud_dry |
| T07 corrugated rust | `bv_corr_rust*.png` (x3) | ambientCG `CorrugatedSteel009`; PH `corrugated_iron_02` | https://ambientcg.com/a/CorrugatedSteel009 ; https://polyhaven.com/a/corrugated_iron_02 |
| T08 corrugated teal | `bv_corr_teal*.png` (x2) | ambientCG `CorrugatedSteel007A` | https://ambientcg.com/a/CorrugatedSteel007A |
| T09 corrugated green | `bv_corr_green*.png` (x2) | ambientCG `CorrugatedSteel006A`; PH `green_metal_rust` | https://ambientcg.com/a/CorrugatedSteel006A |
| T10 container side | `bv_container.png` | PH `container_side` | https://polyhaven.com/a/container_side |
| T11 metal plate | `bv_metal_plate.png` | PH `blue_metal_plate`, `metal_plate_02` | https://polyhaven.com/a/blue_metal_plate |
| T12 metal grate | `bv_metal_grate.png` | PH `metal_grate_rusty` | https://polyhaven.com/a/metal_grate_rusty |
| T13 shutter | `bv_shutter.png` | PH `painted_metal_shutter` | https://polyhaven.com/a/painted_metal_shutter |
| T14 old brick | `bv_brick_old*.png` (x3) | PH `brick_wall_008`, `brick_wall_005` | https://polyhaven.com/a/brick_wall_008 |
| T15 old wood | `bv_wood_old.png` | PH `brown_planks_05`, `dark_wooden_planks` | https://polyhaven.com/a/brown_planks_05 |
| T16 bitumen roof | `bv_roof_bitumen.png` | PH `bitumen` | https://polyhaven.com/a/bitumen |
| T17 hazard stripes | `bv_hazard.png` | procedural (no external needed) | - |
| T18 detail noise | `bv_detail_noise.png` | procedural (matches shared detail) | - |
| T19 glow radial/flare | `bv_glow_radial.png`, `bv_glow_flare.png` | procedural; Kenney Particle Pack (CC0) optional reference | https://kenney.nl/assets/particle-pack |
| T20 neon atlas | `bv_neon_sign_atlas.png` | own pixel/vector lettering | - |
| T21 graffiti atlas | `bv_graffiti_atlas.png` | own artwork | - |
| T22 zone sign atlas | `bv_zone_sign_atlas.png` | own artwork | - |
| T23 arrow decals | `bv_arrow_decal*.png` (x2) | own artwork (extends bando arrow) | - |
| T24 prop atlas | `bv_prop_atlas.png` | own retro icons | - |

## 4. How to drop in a CC0 replacement (if the team chooses to)

1. Download the **1K colour/diffuse** map only (no normal/roughness/AO needed;
   the retro pipeline uses diffuse + detail). For ambientCG take the
   `*_Color.jpg/png` from the ZIP.
2. Convert and downscale to the exact POT size in the manifest
   (512x512 / 512x256 / 256x256 / 128x128) and save an 8-bit non-interlaced PNG
   with the **same file name** in this folder. The repository has no JPEG
   decoder, so use an external image tool (or a one-off Pillow/ImageMagick
   step outside the committed pipeline).
3. Make the surface seamless if the source crop is not already tileable
   (Poly Haven/ambientCG surface materials normally are).
4. Update that file's `sha256`, `png_bytes` and `size` in
   `texture_manifest.json`, and set its `source` to
   `"cc0:<exact source URL>"`, keeping `license = "CC0-1.0"`. Do **not**
   re-run `gen_bv_textures.py` for a replaced file (it would overwrite it).
5. Rebuild: `python levels/bando_v2/build_textures.py --asset-dir <root>`.
   The builder verifies PNG SHA-256 against the manifest, so the manifest hash
   update in step 4 is required.
6. Record author/title/URL/change in this file's section 3 table and, if the
   level ships it, the level SBOM / `THIRD_PARTY_NOTICES.md`.

## 5. Verification summary (T-005c)

* All 38 PNGs decode through `tools/asset_import.py:decode_png_rgba` and pass
  the real `python tools/mtool.py pack-texture <png> --out <x.mttex>` CLI
  (38/38 OK, each round-trip validated by `mtlvl_build._parse_mttex`).
* `build_textures.py` packs all 38 into `<asset-root>/levels/bando_v2/*.mttex`
  with the correct flags/formats and re-validates every blob with
  `_parse_mttex`.
* Two independent builds into different temp roots produced byte-identical
  `.mttex` files for all 38 ids (SHA-256 compared).
* Surface tiling was checked visually via 2x2 contact sheets; the toroidal
  noise and period-dividing grids make the surfaces seamless by construction.
  The `texcore.seam_check` ratio heuristic can flag strong periodic edges
  (mortar lines, grate bars, corrugation) - the same is true for the accepted
  shipped `bando` textures - so visual 2x2 tiling is the operative check.

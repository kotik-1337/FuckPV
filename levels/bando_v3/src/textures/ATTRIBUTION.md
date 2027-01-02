# Attribution - bando_v3 textures (T-011-nemotron-new-levels)

All `bv3_*.png` source textures are **procedural, deterministically generated**
by `gen_bv3_textures.py` + `bv3_atlases.py` (pure Python stdlib + project
`tools/mtgen/texcore.py` and `tools/mtgen/font5x7.py`). No photos, no
external textures, no downloads.

- **License:** generated pixels CC0-1.0; generator code MIT.
- **Palette:** `docs/current_research/17_bando_v3_soviet/palette.md`
  (muted post-Soviet autumn, no saturated blue / neon / sunset).
- **Lettering:** project 5x7 pixel font (Cyrillic А..Я, Ё + local extra
  glyphs № « » „ “ —); all signs/posters are Russian, no Latin text.
- **Sizes:** POT 64..1024 (all textures 128..1024 as listed below).
- **Rebuild:** `python levels/bando_v3/src/textures/gen_bv3_textures.py` then
  `python levels/bando_v3/build_textures.py --asset-dir <ASSET_DIR>`.

| id | size | format | tileable | atlas | notes |
|---|---|---|---|---|---|
| `bv3_concrete_wall` | 512x512 | dxt1 | yes | no | Grey concrete wall panels, rust streaks, efflorescence. |
| `bv3_concrete_wall_b` | 512x512 | dxt1 | yes | no | Lighter concrete variant for admin / boiler upper walls. |
| `bv3_concrete_wall_c` | 512x512 | dxt1 | yes | no | Soot/dark concrete variant (boiler, chimney base). |
| `bv3_concrete_floor` | 512x512 | dxt1 | yes | no | Concrete floor with joints, oil, dust. |
| `bv3_concrete_floor_b` | 512x512 | dxt1 | yes | no | Darker oily floor variant. |
| `bv3_concrete_block` | 256x256 | dxt1 | yes | no | CMU block wall / columns. |
| `bv3_asphalt_cracked` | 512x512 | dxt1 | yes | no | Broken asphalt with cracks, patches and worn tracks. |
| `bv3_asphalt_old` | 512x512 | dxt1 | yes | no | Old worn asphalt with ruts/wet spots. |
| `bv3_asphalt_patch` | 512x512 | dxt1 | yes | no | Patched asphalt variant. |
| `bv3_gravel` | 256x256 | dxt1 | yes | no | Gravel / crushed stone. |
| `bv3_dirt` | 512x512 | dxt1 | yes | no | Packed dirt / yard ground. |
| `bv3_dirt_dry` | 256x256 | dxt1 | yes | no | Dry dirt / road shoulder. |
| `bv3_dirt_wet` | 256x256 | dxt1 | yes | no | Wet dirt / wheel ruts. |
| `bv3_dirt_grass` | 512x512 | dxt1 | yes | no | Dirt overgrown with dry grass. |
| `bv3_grass_dry` | 512x512 | dxt1 | yes | no | Dry autumn grass. |
| `bv3_steppe` | 512x512 | dxt1 | yes | no | Steppe grass with soil patches. |
| `bv3_steppe_b` | 512x512 | dxt1 | yes | no | Steppe grass variant (greener/dusty). |
| `bv3_corr_rust` | 512x512 | dxt1 | yes | no | Rusty corrugated roof/wall sheets. |
| `bv3_corr_rust_b` | 512x512 | dxt1 | yes | no | Peeling green-painted corrugated sheets. |
| `bv3_corr_teal_faded` | 512x512 | dxt1 | yes | no | Faded teal corrugated sheets (garages). |
| `bv3_corr_green_faded` | 512x512 | dxt1 | yes | no | Faded green corrugated sheets. |
| `bv3_container` | 512x512 | dxt1 | yes | no | Neutral container side for muted tint families. |
| `bv3_metal_plate` | 256x256 | dxt1 | yes | no | Riveted metal plate. |
| `bv3_metal_grate` | 256x256 | dxt1 | yes | no | Steel grating walkway. |
| `bv3_shutter` | 256x256 | dxt1 | yes | no | Roller shutter / gate slats. |
| `bv3_brick_old` | 512x512 | dxt1 | yes | no | Old red-brown brick. |
| `bv3_brick_old_b` | 512x512 | dxt1 | yes | no | Lighter brick variant (admin, boiler). |
| `bv3_brick_soot` | 512x512 | dxt1 | yes | no | Sooted brick (chimney, ruins). |
| `bv3_wood_old` | 256x256 | dxt1 | yes | no | Old boards / pallets. |
| `bv3_fence_wood` | 512x512 | dxt1 | yes | no | High wooden fence boards, peeling green paint. |
| `bv3_fence_wood_b` | 512x512 | dxt1 | yes | no | High wooden fence boards, weathered grey. |
| `bv3_roof_bitumen` | 256x256 | dxt1 | yes | no | Bitumen roll roof. |
| `bv3_roof_rust` | 512x512 | dxt1 | yes | no | Rusty standing-seam roof iron. |
| `bv3_slate` | 512x512 | dxt1 | yes | no | Asbestos-cement slate roof. |
| `bv3_peeled_paint_green` | 256x256 | dxt1 | yes | no | Peeling Soviet green paint. |
| `bv3_peeled_paint_blue` | 256x256 | dxt1 | yes | no | Peeling Soviet blue paint. |
| `bv3_peeled_paint_yellow` | 256x256 | dxt1 | yes | no | Peeling Soviet yellow paint. |
| `bv3_rust_streaks` | 256x256 | dxt1 | yes | no | Rust streaks on dark metal. |
| `bv3_rust` | 256x256 | dxt1 | yes | no | Mottled rust. |
| `bv3_glass_broken` | 256x256 | dxt1 | no | no | Dark broken window panes (2x2). |
| `bv3_hazard` | 256x256 | dxt1 | yes | no | Yellow/dark hazard stripes. |
| `bv3_rail` | 256x256 | dxt1 | yes | no | Top-down rail track with sleepers and ballast. |
| `bv3_detail_noise` | 256x256 | r8 | yes | no | Neutral detail noise (R8) for flat tints. |
| `bv3_glow_radial` | 128x128 | rgba8 | no | no | Radial halo card texture (tinted per material). |
| `bv3_glow_flare` | 128x128 | rgba8 | no | no | Star-flare halo variant. |
| `bv3_puddle` | 256x256 | rgba8 | no | no | Flat puddle decal. |
| `bv3_crack_decal` | 256x256 | rgba8 | no | no | Asphalt crack decal. |
| `bv3_weed_atlas` | 512x512 | rgba8 | no | yes (4x4) | 16 weed/bush/twig cards (alpha). |
| `bv3_soviet_signs_atlas` | 1024x1024 | rgba8 | no | yes (4x8) | 32 Russian sign plates (ЦЕХ №1, ПРОХОДНАЯ...). |
| `bv3_posters_atlas` | 512x512 | rgba8 | no | yes (4x4) | 16 paper notices / plaques (Russian). |

Total: 50 source PNGs, 3945752 bytes.

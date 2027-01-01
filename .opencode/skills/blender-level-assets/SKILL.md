---
name: Blender Level Assets
description: Create and convert 3D assets for FuckPV levels (bando_v2 and later) with the deterministic headless Blender bridge tools/blender/export_scene.py and build_sample.py — axis/scale/material/license contract, OBJ+PNG+manifest export, mtool import-mesh/pack-texture handoff, budgets, Blender-MCP setup.
metadata:
  opencode/autoinvoke: true
---

# Blender Level Assets (FuckPV / mtlvl)

You are producing **neutral source assets** (Wavefront OBJ + PNG + `manifest.json`) for the
offline pipeline `Blender -> OBJ/PNG -> mtool import-mesh/pack-texture -> .mtmesh/.mttex ->
level.json -> validate/bake/compile`. Blender is an **authoring tool only**: CI and level
rebuilds never require Blender. The authoritative contract is
`docs/adr/ADR-001-nemotron-new-levels-asset-import.md`; glow/halo rules are
`docs/adr/ADR-002-nemotron-new-levels-glow-sunset-bounds.md`; the full human runbook is
`docs/handoff/level_asset_pipeline.md`.

## When to use this skill

Use it when a task asks you to:

- create a new prop, modular piece, sign, lamp, halo card, container, crane part, etc. for a level;
- convert a downloaded CC0/CC-BY model (`.blend/.glb/.gltf/.fbx/.obj`) into the project pipeline;
- prepare OBJ/PNG sources under `levels/<level>/src/` and their provenance/SBOM;
- debug axis, scale, material, texture or collider-hint issues before `mtool import-mesh`.

Do **not** use it for runtime rendering changes, `.mtmesh`/`.mttex` format changes, or anything
under `include/mt_api/` (frozen; changes need an ADR).

## Fixed contract (do not improvise)

- **Units:** 1 Blender unit = 1 metre. The exporter forces `scene.unit_settings` to metric
  scale 1.0; `--scale S` is the only geometry multiplier.
- **Axes:** Blender is Z-up, -Y forward; mtlvl is Y-up, -Z forward. The bridge applies the
  fixed proper rotation `M = R_y(180°) @ R_x(-90°)`:

  ```
  x_c = -x_b,  y_c = z_b,  z_c = y_b
  ```

  Matrix `[[-1,0,0],[0,0,1],[0,1,0]]`, determinant +1 (180° about axis (0,1,1)); winding and
  normals are preserved. This is the **same matrix** that `mtool import-mesh --axes blender`
  applies. The bridge writes OBJ **already canonical**, so the importer must use
  `--axes canonical` (the default). Never pass `--axes blender` again on bridge output — that
  would double-transform. Do not use the naive permutation `(x, z, y)`: determinant -1 mirrors
  the model and flips winding.
- **Names:** asset ids are lowercase `[a-z0-9_.-]`, max 64 chars; object/group/material names
  become OBJ groups and `usemtl` tokens. Prefer stable semantic names
  (`container_20ft`, `lamp_bulb`, `halo_cross`, `neon_node9`).
- **One material per part:** split by `(group, usemtl)` (default `--split-materials`); one
  `.mtmesh` ends up per material pair. Merge repeated small props into zone meshes/atlases to
  protect the draw-call budget.
- **Textures:** diffuse-only retro pipeline; PNG 8-bit, POT dimensions 64..1024 (256/512
  typical). No normal/roughness/AO maps at runtime. Keep alpha only for halo/decal/cutout
  cards; `pack-texture` keeps alpha in `rgba8` only.
- **Budgets (ADR-001/ADR-002, bando_v2):** whole level ≤ ~150 000 triangles, ≤ 250 draw calls,
  each `.mtmesh` ≤ 60 000 vertices (importer chunks at 20 000 tris), textures POT 64..1024.
  Halo cards are merged into 3–5 shared meshes by colour and one shared glow atlas.
- **Licenses:** only CC0-1.0, MIT, Apache-2.0, CC-BY-4.0 (or compatible permissive). CC-BY
  requires `ATTRIBUTION.md`; CC0 still requires an SBOM/manifest entry. **Forbidden:** extracted
  assets from proprietary FPV simulators (Liftoff, Velocidrone, Uncrashed, TRYP, …) and
  Quaternius packs under the newer QAL license — verify each Quaternius page actually states
  CC0 before downloading (see `asset_catalog.md` warning).

## Headless commands (the reliable path)

Blender 5.3 is installed at `C:\Program Files\Blender Foundation\Blender 5.3\blender.exe`
(headless Python 3.13). Always pass `--background --factory-startup`.

### 1. Generate the verification scene (no external assets)

```powershell
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" `
  --background --factory-startup `
  --python tools/blender/build_sample.py -- `
  --out $env:TEMP\fpv_t002_sample --name sample
```

Produces `sample.blend` with a box container, an emissive bulb sphere, two crossed halo planes
and a neon quad, plus deterministic procedural PNGs packed into the blend. Add `--no-pack` to
write the PNGs externally instead. **Only Python scripts are committed**; run outputs stay in
`%TEMP%` (or the level's `src/` when doing real content).

### 2. Export neutral OBJ + PNG + manifest

```powershell
& "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe" `
  --background --factory-startup `
  --python tools/blender/export_scene.py -- `
  --input  $env:TEMP\fpv_t002_sample\sample.blend `
  --out    $env:TEMP\fpv_t002_sample\export `
  --name   sample
```

Inputs: `.blend` (opened directly) or `.glb/.gltf/.fbx/.obj` (imported by extension; the glTF
addon is enabled automatically). Useful options:

- `--scale S` — uniform metre multiplier (default 1.0);
- `--decimate-ratio R` or `--target-tris N` — deterministic Decimate COLLAPSE with
  triangulation (fixed object order; no symmetry);
- `--no-split-materials` — one OBJ per group with `usemtl` transitions (default splits per
  `(group, material)`);
- `--vertex-format prop|world` — only a **hint** in the manifest; the actual format is chosen
  at `import-mesh` time;
- `--collider-hints hints|all|none` — default `hints`: objects with custom property
  `mt_collider="box"|"convex"` or `col_`/`collider_` name prefixes produce
  `collider_hints[]` AABBs; `all` adds a box hint for every mesh;
- `--obj-axes canonical|blender` — axis convention of an input `.obj` only. Default
  `canonical` (Wavefront Y-up/-Z, importer defaults); use `blender` for a raw OBJ exported
  from Blender with Z-up/-Y. glTF/FBX carry their own axis metadata and need no flag;
- `--author/--source-url/--license` — attribution written into the manifest (scene custom
  properties `author/source_url/license` are also read);
- `--max-verts N` (default 60000), `--atlas-none` (explicit diffuse-only; the bridge never
  builds atlases).

The script prints one JSON report line and writes `manifest.json` (schema 1.0): source file +
SHA-256, Blender version, units, the exact axis matrix/rule, `parts[]` (OBJ file, group,
material, vertex/triangle counts, canonical AABB, suggested `mesh://<part>.mtmesh`, SHA-256),
`materials[]` (id, diffuse PNG, tint, alpha, `emissive`, `variant_hint`, hint), `textures[]`,
`collider_hints[]`, `attribution`, and an `import_hint`. Exit code is non-zero with a JSON
`{"ok": false, "code": "MT-BLENDER-E.."}` on error. The exporter writes **only** `--out` and
refuses protected directories (`tools/`, `research/`, `include/mt_api/`, repo root).

### 3. Import into engine formats (T-001)

```powershell
python tools/mtool.py import-mesh <part.obj> `
  --asset-dir levels/bando_v2/assets `
  --name levels/bando_v2/props/<asset> `
  --axes canonical --vertex-format prop `
  --emit-fragment levels/bando_v2/gen/<asset>.fragment.json

python tools/mtool.py pack-texture <diffuse.png> `
  --out levels/bando_v2/assets/levels/bando_v2/props/<asset>.mttex
```

Then the author merges the fragment's `mesh://`/`tex://` references into `level.json`
(never auto-rewritten), sets material `variant` (`prop`, `emissive`, `masked`, `glow` when
available) and `emissive` (0..8), adds colliders from `collider_hints[]`, and runs
`mtool validate` -> `bake-level` -> `compile` -> `info`. Full commands and the mini-level
example are in `docs/handoff/level_asset_pipeline.md`.

## Authoring conventions the exporter reads

- Custom object properties: `mt_collider` (`box`/`convex`), `mt_group` (override OBJ group),
  `mt_skip=1` (exclude object).
- Custom material properties: `mt_emissive` (float 0..8), `mt_variant`
  (`prop`/`emissive`/`glow`/`masked`), `mt_tint` (`[r,g,b,a]`).
- Name heuristics (fallback only): names containing `halo`/`glow_card` -> variant hint `glow`;
  `emissive/glow/neon/lamp/bulb/beacon/light` -> emissive hint (default strength 2.0);
  alpha < 1 -> `masked`. Always confirm and correct in `level.json`.
- UV0 is preserved; when missing, a deterministic planar/box fallback (0.25 tile/m) is used.
  Normals come from evaluated corner normals; modifiers and object transforms are applied.

## Export checklist (run before handing an asset to T-005/T-006)

1. Scene is metric, model is real-world scale (container 6.06×2.44×2.59 m, door ~2.1 m,
   lamp bulb ~0.1 m); no unapplied scale/rotation left (the bridge evaluates transforms, but
   clean source scenes are easier to review).
2. Forward direction is -Y in Blender for hero pieces; up is +Z. After export, spot-check the
   manifest AABB and one `vn` per face: up faces have `+Y`, forward faces `-Z`.
3. Every material has a diffuse PNG (or intentional flat tint); textures are POT 64..1024 and
   ≤ 1024; no 4K/PSD/raw libraries in git.
4. Triangle count fits the zone budget; decimate high-poly CC0 models (Poly Haven cranes etc.)
   before export; verify UVs survive decimation.
5. Objects > 60k vertices or multi-material meshes are split; repeated props are merged into
   zone meshes (DC budget 250).
6. Colliders are simple boxes/convex from `mt_collider` hints; no trimesh colliders for props;
   thin cables/halo cards have **no** collider.
7. Attribution is complete: source URL, author, license, retrieved date, modifications,
   source SHA-256 (manifest `source.sha256`), SBOM entry and `ATTRIBUTION.md` for CC-BY.
8. Re-run the export into a clean temp dir and compare SHA-256 of every OBJ/PNG/manifest:
   outputs from the same input must be byte-identical. Note: a rebuilt `.blend` itself is not
   byte-reproducible (Blender writer embeds session/path data); the committed source of truth is
   the Python generator plus exported OBJ/PNG, per ADR-001 D4.
9. Run `python scripts/check_mojibake.py --root .` and `git diff --check` before committing;
   commit only `tools/blender/*.py`, skill/docs, and real level sources — never temp exports,
   `__pycache__`, `.blend` dumps or build artefacts.

## Blender-MCP (optional interactive add-on)

`mcp-for-blender` is installed (`C:\Python312`, 14 MCP tools), the `blender_mcp.py` add-on is
enabled in Blender 5.3 user preferences, and the global OpenCode config defines the
`blender` MCP server on `localhost:9876` (command `C:\Python312\Scripts\mcp-for-blender.exe`).

To use it in a GUI session:

1. Start GUI Blender 5.3 (not headless), open the 3D viewport sidebar (N) -> BlenderMCP tab;
2. click **Start MCP Server** (port 9876);
3. the agent's MCP tools then drive the live scene (create objects, run code, inspect).

Why the headless scripts remain the critical path: MCP requires a human-started GUI, is
stateful and session-dependent, and its results depend on live scene state; headless
`export_scene.py`/`build_sample.py` are versioned, reviewable, deterministic, run on Linux
agents and CI-like machines, and produce the exact manifest/hashes the pipeline expects. Use
MCP for exploration and rapid modelling, then **bake the result into a versioned
`build_*.py` generator or a committed `.blend`/OBJ source** and export through the headless
bridge. Do not add MCP/Blender as a CI dependency.

## References

- `docs/adr/ADR-001-nemotron-new-levels-asset-import.md` — formats, matrix, source/license policy, D7 tests.
- `docs/adr/ADR-002-nemotron-new-levels-glow-sunset-bounds.md` — emissive + halo cards, glow atlas, budgets.
- `docs/handoff/level_asset_pipeline.md` — full Blender -> mtlvl -> desktop/web runbook.
- `docs/handoff/asset_import.md` — exact `import-mesh`/`pack-texture` semantics and error codes.
- `docs/current_research/16_levels_stage5-nemotron-new-levels/asset_catalog.md` — verified CC0 sources and per-asset budgets.
- `docs/current_research/16_levels_stage5-nemotron-new-levels/bando_v2_design.md` — zones, object names, glow list L01–L15.
- https://opencode.ai/docs/skills — skill format and discovery rules.

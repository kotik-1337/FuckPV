# tools/blender — headless Blender bridge (T-002)

Versioned authoring tooling for the `Blender -> OBJ/PNG -> mtool` asset pipeline
(ADR-001). Blender is an authoring tool, **not** a CI dependency.

## Files

- `export_scene.py` — headless exporter: `.blend/.glb/.gltf/.fbx/.obj` ->
  canonical-axis OBJ (+`.mtl`), PNG textures, `manifest.json`.
- `build_sample.py` — deterministic verification scene (container, emissive bulb,
  crossed halo planes, neon quad) with procedural PNGs.
- `_common.py` — shared axis matrix, deterministic PNG writer, hashing and helpers.

## Quick start (Windows, Blender 5.3)

```powershell
$blender = "C:\Program Files\Blender Foundation\Blender 5.3\blender.exe"

# 1. Build the sample .blend into a temp directory (do not commit outputs).
& $blender --background --factory-startup `
  --python tools/blender/build_sample.py -- `
  --out $env:TEMP\fpv_t002_sample --name sample

# 2. Export neutral OBJ + PNG + manifest.
& $blender --background --factory-startup `
  --python tools/blender/export_scene.py -- `
  --input  $env:TEMP\fpv_t002_sample\sample.blend `
  --out    $env:TEMP\fpv_t002_sample\export `
  --name   sample

# 3. Import into engine formats (T-001), already canonical axes.
python tools/mtool.py import-mesh $env:TEMP\fpv_t002_sample\export\sample_container__sample_corrugated.obj `
  --asset-dir levels/bando_v2/assets --name levels/bando_v2/props/sample_container `
  --axes canonical --vertex-format prop
```

Run `export_scene.py --help` after the `--` separator for all options.

## Contract

- Axes: Blender Z-up / -Y forward -> mtlvl Y-up / -Z forward via the fixed proper
  rotation `(x, y, z)_b -> (-x, z, y)_c` (det = +1). Exported OBJ is already
  canonical; use `mtool import-mesh --axes canonical` (default), never
  `--axes blender` on this output.
- Units: 1 Blender unit = 1 metre; `--scale` is the only multiplier.
- Budgets: <= 150k tris/level, <= 60k verts per `.mtmesh`, <= 250 draw calls,
  POT textures 64..1024.

Full runbook: `docs/handoff/level_asset_pipeline.md`.
Agent skill: `.opencode/skills/blender-level-assets/SKILL.md`.

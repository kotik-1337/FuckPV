"""Parametric verification scene for the headless Blender bridge (T-002).

Generates a tiny authoring .blend (BOX container + emissive bulb + crossed halo
planes + neon sign quad) with deterministic procedural RGBA PNG textures packed
into the .blend (or written as external PNGs with --no-pack).

Usage:
  blender --background --factory-startup --python tools/blender/build_sample.py -- \
      --out <DIR> [--name sample] [--no-pack]

Then:
  blender --background --factory-startup --python tools/blender/export_scene.py -- \
      --input <DIR>/<name>.blend --out <DIR>/export --name <name>
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpy  # noqa: E402
from mathutils import Vector  # noqa: E402

from _common import (  # noqa: E402
    png_rgba,
    sha256_bytes,
    slug,
    write_json,
)


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description="Build deterministic Blender sample scene")
    ap.add_argument("--out", required=True, help="Output directory (no writes into the repo)")
    ap.add_argument("--name", default="sample", help="Asset/scene id")
    ap.add_argument("--no-pack", action="store_true", help="Keep PNGs external instead of packing")
    return ap.parse_args(argv)


def _hash2(x, y, seed=17):
    n = (x * 374761393 + y * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFF) / 255.0


def corrugated_png(size=64):
    rgba = bytearray(size * size * 4)
    for y in range(size):
        for x in range(size):
            stripe = 0.5 + 0.5 * math.sin(2.0 * math.pi * x * 6.0 / size)
            rust = _hash2(x // 4, y // 4, 31)
            r = int(70 + 55 * stripe + 35 * rust)
            g = int(88 + 45 * stripe - 10 * rust)
            b = int(96 + 40 * stripe - 20 * rust)
            i = (y * size + x) * 4
            rgba[i : i + 4] = bytes((max(0, min(255, r)), max(0, min(255, g)), max(0, min(255, b)), 255))
    return png_rgba(size, size, bytes(rgba))


def warm_bulb_png(size=64):
    rgba = bytearray(size * size * 4)
    for y in range(size):
        for x in range(size):
            i = (y * size + x) * 4
            rgba[i : i + 4] = bytes((255, 196, 120, 255))
    return png_rgba(size, size, bytes(rgba))


def radial_glow_png(size=128):
    rgba = bytearray(size * size * 4)
    half = (size - 1) * 0.5
    for y in range(size):
        for x in range(size):
            dx = (x - half) / half
            dy = (y - half) / half
            r = math.sqrt(dx * dx + dy * dy)
            a = max(0.0, 1.0 - r)
            a = a * a
            dither = (_hash2(x, y, 7) - 0.5) * 8.0 * a
            alpha = max(0, min(255, round(a * 255.0 + dither)))
            i = (y * size + x) * 4
            rgba[i : i + 4] = bytes((255, 190, 110, alpha))
    return png_rgba(size, size, bytes(rgba))


_GLYPHS = {
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "-": ["00000", "00000", "00000", "11111", "00000", "00000", "00000"],
    "9": ["01110", "10001", "10001", "01111", "00001", "00010", "01100"],
}


def neon_sign_png(width=256, height=64):
    rgba = bytearray(width * height * 4)
    for y in range(height):
        for x in range(width):
            i = (y * width + x) * 4
            rgba[i : i + 4] = bytes((12, 10, 20, 255))
    # Cyan frame.
    for x in range(width):
        for y in (2, 3, height - 4, height - 3):
            i = (y * width + x) * 4
            rgba[i : i + 4] = bytes((40, 220, 240, 255))
    for y in range(height):
        for x in (2, 3, width - 4, width - 3):
            i = (y * width + x) * 4
            rgba[i : i + 4] = bytes((40, 220, 240, 255))
    # "NODE-9" lettering, 5x7 glyphs scaled 5x, centered.
    text = "NODE-9"
    scale = 5
    glyph_w = 5 * scale
    gap = scale * 2
    total_w = len(text) * (glyph_w + gap) - gap
    ox = (width - total_w) // 2
    oy = (height - 7 * scale) // 2
    for ci, ch in enumerate(text):
        bitmap = _GLYPHS[ch]
        for gy, row in enumerate(bitmap):
            for gx, bit in enumerate(row):
                if bit != "1":
                    continue
                for sy in range(scale):
                    for sx in range(scale):
                        px = ox + ci * (glyph_w + gap) + gx * scale + sx
                        py = oy + gy * scale + sy
                        if 0 <= px < width and 0 <= py < height:
                            i = (py * width + px) * 4
                            rgba[i : i + 4] = bytes((255, 45, 160, 255))
    return png_rgba(width, height, bytes(rgba))


def make_material(mat_id, png_bytes, out_dir, pack, tint=(1.0, 1.0, 1.0, 1.0),
                  emissive=None, variant=None, alpha=1.0):
    mat = bpy.data.materials.new(name=mat_id)
    mat["mt_tint"] = list(tint)
    if mat.node_tree is None:
        mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    bsdf.inputs["Base Color"].default_value = tint
    bsdf.inputs["Alpha"].default_value = alpha
    tex = nt.nodes.new("ShaderNodeTexImage")
    tex.name = "mt_diffuse"
    tex.location = (-320, 200)
    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    if pack:
        # Load from PNG bytes via a temporary file so packed bytes stay verbatim.
        tmp = out_dir / f"_{slug(mat_id)}_tmp.png"
        tmp.write_bytes(png_bytes)
        img = bpy.data.images.load(str(tmp), check_existing=False)
        img.name = mat_id + "_img"
        img.pack()
        tmp.unlink()
        # Relative virtual path: keeps the saved .blend byte-identical across output dirs.
        img.filepath = f"//{slug(mat_id)}.png"
    else:
        path = out_dir / f"{slug(mat_id)}.png"
        path.write_bytes(png_bytes)
        img = bpy.data.images.load(str(path), check_existing=False)
        img.name = mat_id + "_img"
    tex.image = img
    if emissive is not None:
        mat["mt_emissive"] = float(emissive)
    if variant:
        mat["mt_variant"] = variant
    return mat, sha256_bytes(png_bytes)


def create_box(name, size, center, material, collider=True):
    sx, sy, sz = (float(v) for v in size)
    cx, cy, cz = (float(v) for v in center)
    hx, hy, hz = sx * 0.5, sy * 0.5, sz * 0.5
    # 6 faces, 4 verts each, CCW outward in Blender Z-up space.
    # Winding verified by cross(e1, e2) == outward axis before the axis permutation.
    faces = [
        ((-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz), (hx, -hy, -hz)),  # bottom (-Z)
        ((-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)),      # top (+Z)
        ((-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)),  # front (-Y)
        ((hx, hy, -hz), (-hx, hy, -hz), (-hx, hy, hz), (hx, hy, hz)),      # back (+Y)
        ((-hx, hy, -hz), (-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz)),  # left (-X)
        ((hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz), (hx, -hy, hz)),      # right (+X)
    ]
    verts = [(cx + v[0], cy + v[1], cz + v[2]) for f in faces for v in f]
    polys = [(4 * i, 4 * i + 1, 4 * i + 2, 4 * i + 3) for i in range(6)]
    me = bpy.data.meshes.new(name + "_mesh")
    me.from_pydata(verts, [], polys)
    me.materials.append(material)
    uv = me.uv_layers.new(name="UVMap")
    quad_uv = ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0))
    for poly in me.polygons:
        for k, li in enumerate(poly.loop_indices):
            uv.data[li].uv = quad_uv[k]
    me.update()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    if collider:
        obj["mt_collider"] = "box"
    return obj


def create_quad(name, width, height, center, rot_z_deg, material, collider=False):
    hw, hh = width * 0.5, height * 0.5
    angle = math.radians(rot_z_deg)
    ca, sa = math.cos(angle), math.sin(angle)

    def xform(x, y, z):
        return (
            center[0] + x * ca - y * sa,
            center[1] + x * sa + y * ca,
            center[2] + z,
        )

    verts = [xform(-hw, 0.0, -hh), xform(hw, 0.0, -hh),
             xform(hw, 0.0, hh), xform(-hw, 0.0, hh)]
    me = bpy.data.meshes.new(name + "_mesh")
    me.from_pydata(verts, [], [(0, 1, 2, 3)])
    me.materials.append(material)
    uv = me.uv_layers.new(name="UVMap")
    for li, coord in zip(me.polygons[0].loop_indices,
                         ((0.0, 0.0), (1.0, 0.0), (1.0, 1.0), (0.0, 1.0))):
        uv.data[li].uv = coord
    me.update()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    if collider:
        obj["mt_collider"] = "box"
    return obj


def create_bulb(name, center, material, radius=0.12, segments=12, rings=8):
    """Explicit deterministic UV sphere (no bmesh operator hash-order dependence)."""
    cx, cy, cz = (float(v) for v in center)
    verts = []
    for i in range(rings + 1):
        theta = math.pi * i / rings
        for j in range(segments):
            phi = 2.0 * math.pi * j / segments
            verts.append((
                cx + radius * math.sin(theta) * math.cos(phi),
                cy + radius * math.sin(theta) * math.sin(phi),
                cz + radius * math.cos(theta),
            ))
    polys = []
    uv_coords = []
    for i in range(rings):
        for j in range(segments):
            jn = (j + 1) % segments
            a = i * segments + j
            b = (i + 1) * segments + j
            c = (i + 1) * segments + jn
            d = i * segments + jn
            u0, u1 = j / segments, (j + 1) / segments
            v0, v1 = 1.0 - i / rings, 1.0 - (i + 1) / rings
            if i == 0:
                polys.append((a, b, c))
                uv_coords.append(((u0, v0), (u0, v1), (u1, v1)))
            elif i == rings - 1:
                polys.append((a, b, d))
                uv_coords.append(((u0, v0), (u0, v1), (u1, v0)))
            else:
                polys.append((a, b, c, d))
                uv_coords.append(((u0, v0), (u0, v1), (u1, v1), (u1, v0)))
    me = bpy.data.meshes.new(name + "_mesh")
    me.from_pydata(verts, [], polys)
    me.materials.append(material)
    uv = me.uv_layers.new(name="UVMap")
    for poly, coords in zip(me.polygons, uv_coords):
        for li, coord in zip(poly.loop_indices, coords):
            uv.data[li].uv = coord
    me.update()
    obj = bpy.data.objects.new(name, me)
    bpy.context.collection.objects.link(obj)
    return obj


def build(args):
    out = Path(args.out).resolve()
    out.mkdir(parents=True, exist_ok=True)
    asset = slug(args.name)
    pack = not args.no_pack

    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene["author"] = "FuckPV T-002 sample generator"
    scene["source_url"] = "procedural:tools/blender/build_sample.py"
    scene["license"] = "CC0-1.0"

    mat_box, sha_box = make_material(
        "sample_corrugated", corrugated_png(64), out, pack,
        tint=(0.55, 0.62, 0.66, 1.0),
    )
    mat_bulb, _ = make_material(
        "sample_bulb_emissive", warm_bulb_png(64), out, pack,
        tint=(1.0, 0.62, 0.32, 1.0), emissive=2.5, variant="emissive",
    )
    mat_halo, sha_halo = make_material(
        "sample_halo_glow", radial_glow_png(128), out, pack,
        tint=(1.0, 0.78, 0.48, 1.0), alpha=1.0, variant="glow",
    )
    mat_neon, sha_neon = make_material(
        "sample_neon_emissive", neon_sign_png(256, 64), out, pack,
        tint=(1.0, 0.18, 0.62, 1.0), emissive=3.5, variant="emissive",
    )

    create_box("sample_container", (6.0, 2.44, 2.59), (0.0, 0.0, 1.295), mat_box)
    create_bulb("sample_bulb", (4.0, 0.0, 2.6), mat_bulb)
    create_quad("sample_halo_a", 1.0, 1.0, (4.0, 0.0, 2.6), 0.0, mat_halo)
    create_quad("sample_halo_b", 1.0, 1.0, (4.0, 0.0, 2.6), 90.0, mat_halo)
    create_quad("sample_neon_sign", 2.0, 0.6, (-3.2, -1.3, 2.0), 0.0, mat_neon)

    blend_path = out / f"{asset}.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path), compress=False, relative_remap=True)
    report = {
        "ok": True,
        "code": "MT-BLENDER-OK",
        "blend": blend_path.name,
        "out": str(out),
        "packed_textures": pack,
        "objects": sorted(o.name for o in scene.objects if o.type == "MESH"),
        "textures_sha256": {
            "sample_corrugated": sha_box,
            "sample_halo_glow": sha_halo,
            "sample_neon_emissive": sha_neon,
        },
        "next_command": (
            "blender --background --factory-startup --python tools/blender/export_scene.py -- "
            f"--input {blend_path} --out {out / 'export'} --name {asset}"
        ),
    }
    print(json.dumps(report, sort_keys=True, ensure_ascii=False))
    write_json(out / "sample_build_report.json", report)
    return report


def main():
    args = parse_args()
    try:
        build(args)
    except Exception as exc:
        print(json.dumps({"ok": False, "code": "MT-BLENDER-E90", "error": str(exc)}, sort_keys=True))
        sys.exit(1)


if __name__ == "__main__":
    main()

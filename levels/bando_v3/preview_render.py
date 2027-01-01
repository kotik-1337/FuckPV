#!/usr/bin/env python3
"""preview_render.py - Blender authoring previews for bando_v3 assets (T-011).

Not part of the CI/build path: uses Blender only to render PNG previews of the
committed neutral OBJ parts into a scratch directory (e.g. build/bv3_preview).
Cameras/targets are given in canonical coordinates (Y up, -Z north, +X east,
metres, model-local); Blender imports the canonical OBJ upright.

Usage:
  blender --background --factory-startup --python levels/bando_v3/preview_render.py -- \
      --asset bv3_gate_arch --out build/bv3_preview/gate_arch.png \
      [--cam x,y,z --target x,y,z --lens 50] [--size 960x600] \
      [--azim 35 --elev 22 --margin 1.25] [--lineup id1,id2,...]
"""
from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
REPO_ROOT = HERE.parents[1]


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--asset", default=None, help="custom asset id under src/custom")
    ap.add_argument("--lineup", default=None, help="comma list of asset ids")
    ap.add_argument("--out", required=True)
    ap.add_argument("--cam", default=None, help="canonical x,y,z")
    ap.add_argument("--target", default=None, help="canonical x,y,z")
    ap.add_argument("--lens", type=float, default=45.0)
    ap.add_argument("--size", default="960x600")
    ap.add_argument("--azim", type=float, default=35.0)
    ap.add_argument("--elev", type=float, default=22.0)
    ap.add_argument("--margin", type=float, default=1.2)
    ap.add_argument("--headlight", action="store_true",
                    help="add interior point light at the camera position")
    ap.add_argument("--no-import", action="store_true")
    return ap.parse_args(argv)


def c2b(p):
    """canonical (x, y_up, z_south) -> Blender after OBJ import: (x,-z,y)."""
    return Vector((p[0], -p[2], p[1]))


def clear_scene():
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob, do_unlink=True)
    for m in list(bpy.data.meshes):
        bpy.data.meshes.remove(m)
    for m in list(bpy.data.materials):
        bpy.data.materials.remove(m)


def load_asset(asset_id: str, place_xyz=(0.0, 0.0, 0.0), yaw_deg=0.0):
    folder = HERE / "src" / "custom" / asset_id
    manifest = folder / "manifest.json"
    parts = []
    if manifest.is_file():
        data = json.loads(manifest.read_text(encoding="utf-8"))
        parts = [folder / p["obj"] for p in sorted(data["parts"],
                                                   key=lambda x: x["obj"])]
    else:
        obj = folder / (asset_id + ".obj")
        if obj.is_file():
            parts = [obj]
    objs = []
    for path in parts:
        before = set(bpy.data.objects)
        bpy.ops.wm.obj_import(filepath=str(path))
        new = [o for o in bpy.data.objects if o not in before]
        objs.extend(new)
    # parent transform for lineup
    a = math.radians(-yaw_deg)  # OBJ imported in Blender frame: x=canonical x,
    # y=canonical z, z=canonical y; rotating about Blender Z by yaw matches
    # canonical yaw about +Y.
    for ob in objs:
        if ob.parent is not None:
            continue
        ob.location += Vector((place_xyz[0], -place_xyz[2], place_xyz[1]))
        if yaw_deg:
            import mathutils
            rot = mathutils.Matrix.Rotation(a, 4, 'Z')
            ob.matrix_world = (
                mathutils.Matrix.Translation(Vector((place_xyz[0],
                                                      -place_xyz[2],
                                                      place_xyz[1]))) @
                rot @ ob.matrix_world)
    return objs


def fix_material_colors():
    for mat in bpy.data.materials:
        base = None
        if mat.use_nodes and mat.node_tree:
            for n in mat.node_tree.nodes:
                if n.type == "BSDF_PRINCIPLED":
                    base = tuple(n.inputs["Base Color"].default_value)
                    break
        if base:
            mat.diffuse_color = (base[0], base[1], base[2], 1.0)
            # workbench uses diffuse_color for MATERIAL color mode


def setup_render(size):
    scene = bpy.context.scene
    w, h = (int(v) for v in size.lower().split("x"))
    scene.render.resolution_x = w
    scene.render.resolution_y = h
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = "PNG"
    scene.render.film_transparent = False
    # Cycles CPU works reliably in headless/background mode on this machine
    # (Workbench GPU context crashes with EXCEPTION_ACCESS_VIOLATION).
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 12
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.05
    scene.cycles.max_bounces = 2
    scene.cycles.diffuse_bounces = 1
    scene.cycles.glossy_bounces = 0
    scene.cycles.transmission_bounces = 0
    scene.cycles.use_denoising = False
    scene.render.use_persistent_data = True
    scene.world = bpy.data.worlds.new("PreviewWorld")
    scene.world.use_nodes = True
    bg = scene.world.node_tree.nodes["Background"]
    bg.inputs[0].default_value = (0.48, 0.52, 0.56, 1.0)
    bg.inputs[1].default_value = 1.1
    # key sun (soft overcast-like)
    sun_data = bpy.data.lights.new("PreviewSun", type="SUN")
    sun_data.energy = 2.6
    sun_data.angle = math.radians(12.0)
    sun = bpy.data.objects.new("PreviewSun", sun_data)
    scene.collection.objects.link(sun)
    sun.rotation_euler = (math.radians(52.0), 0.0, math.radians(-35.0))
    scene.view_settings.view_transform = "Standard"
    return scene


def scene_bounds(objs):
    mn = Vector((1e9, 1e9, 1e9))
    mx = Vector((-1e9, -1e9, -1e9))
    for ob in objs:
        if ob.type != "MESH":
            continue
        for corner in ob.bound_box:
            w = ob.matrix_world @ Vector(corner)
            mn.x = min(mn.x, w.x); mn.y = min(mn.y, w.y); mn.z = min(mn.z, w.z)
            mx.x = max(mx.x, w.x); mx.y = max(mx.y, w.y); mx.z = max(mx.z, w.z)
    return mn, mx


def add_camera(scene, cam_pos_b, target_b, lens=45.0, ortho=False, ortho_scale=10.0):
    cam_data = bpy.data.cameras.new("PreviewCam")
    cam_data.lens = lens
    cam_data.clip_start = 0.05
    cam_data.clip_end = 5000.0
    if ortho:
        cam_data.type = "ORTHO"
        cam_data.ortho_scale = ortho_scale
    cam = bpy.data.objects.new("PreviewCam", cam_data)
    scene.collection.objects.link(cam)
    cam.location = cam_pos_b
    direction = target_b - cam_pos_b
    cam.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam
    return cam


def main():
    args = parse_args()
    clear_scene()
    scene = setup_render(args.size)
    objs = []
    if args.lineup:
        ids = [s.strip() for s in args.lineup.split(",") if s.strip()]
        # place assets side by side along canonical X with spacing
        x_cursor = 0.0
        for i, aid in enumerate(ids):
            folder = HERE / "src" / "custom" / aid
            aj = folder / "asset.json"
            width = 10.0
            if aj.is_file():
                rec = json.loads(aj.read_text(encoding="utf-8"))
                aabb = rec.get("aabb_min"), rec.get("aabb_max")
                if aabb[0] and aabb[1]:
                    width = aabb[1][0] - aabb[0][0]
                    # shift so left edge starts at cursor
                    cx = (aabb[0][0] + aabb[1][0]) * 0.5
                    place_x = x_cursor - aabb[0][0]
                else:
                    place_x = x_cursor
            else:
                place_x = x_cursor
            new = load_asset(aid, place_xyz=(place_x, 0.0, 0.0))
            objs.extend(new)
            x_cursor += max(width, 2.0) + 4.0
    else:
        objs = load_asset(args.asset)
    fix_material_colors()
    if not objs:
        raise SystemExit("preview_render: no objects imported")

    if args.cam and args.target:
        cam_b = c2b([float(v) for v in args.cam.split(",")])
        tgt_b = c2b([float(v) for v in args.target.split(",")])
        add_camera(scene, cam_b, tgt_b, lens=args.lens)
        if args.headlight:
            for name, loc, power in (("Head", cam_b, 14000.0),
                                     ("Fill", tgt_b, 18000.0)):
                ldata = bpy.data.lights.new("Preview" + name, type="POINT")
                ldata.energy = power
                ldata.shadow_soft_size = 1.2
                ldata.color = (1.0, 0.96, 0.9)
                lob = bpy.data.objects.new("Preview" + name, ldata)
                scene.collection.objects.link(lob)
                lob.location = loc
    else:
        mn, mx = scene_bounds(objs)
        center = (mn + mx) * 0.5
        size = mx - mn
        diag = max(size.length, 1.0)
        az = math.radians(args.azim)
        el = math.radians(args.elev)
        # camera direction in Blender: x east, y south (canonical z), z up
        dist = diag * args.margin
        # azim measured from canonical south (+Z) toward east (+X);
        # imported OBJ maps canonical +Z to Blender -Y.
        offset = Vector((math.cos(el) * math.sin(az) * dist,
                         -math.cos(el) * math.cos(az) * dist,
                         math.sin(el) * dist))
        cam_pos = center + offset
        add_camera(scene, cam_pos, center, lens=args.lens,
                   ortho=True, ortho_scale=max(size.x, size.y, size.z * 1.4,
                                              size.length * 0.85) * 1.05)
    out = Path(args.out)
    if not out.is_absolute():
        out = (Path.cwd() / out).resolve()
    out.parent.mkdir(parents=True, exist_ok=True)
    scene.render.filepath = str(out)
    bpy.ops.render.render(write_still=True)
    print("PREVIEW_OK %s exists=%s" % (out, out.is_file()))


if __name__ == "__main__":
    main()

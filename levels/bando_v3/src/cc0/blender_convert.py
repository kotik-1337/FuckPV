#!/usr/bin/env python3
"""T-005a bando_v2 CC0 asset converter (runs INSIDE Blender headless Python).

Contract (see task T-005a and docs/adr/ADR-001):
  * import glb/gltf/fbx/obj, bake world transforms, join meshes;
  * decimate to a triangle budget (iterative collapse, material delimit);
  * normalise: X/Y centred, base at Z=0 (Blender frame: Z up);
  * extract base-colour textures, downscale to <=512 px, save PNG;
  * export OBJ in NATIVE Blender axes (forward=+Y, up=Z -> identity coords)
    so `mtool import-mesh --axes blender` performs the single documented
    Blender(Z-up,-Y fwd) -> canonical(Y-up,-Z fwd) conversion;
  * strip OBJ o/g group records so the importer keys parts by material;
  * write a clean deterministic MTL with map_Kd PNG references;
  * write a JSON report to job["report_path"].

Usage:
  blender --background --python blender_convert.py -- --job job.json
"""
import json
import math
import os
import re
import sys
import traceback
from pathlib import Path

import bpy
from mathutils import Matrix

# --------------------------------------------------------------------------- #
# args
# --------------------------------------------------------------------------- #
def parse_args():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1:]
    else:
        argv = []
    job_path = None
    i = 0
    while i < len(argv):
        if argv[i] == "--job" and i + 1 < len(argv):
            job_path = argv[i + 1]
            i += 2
        else:
            i += 1
    if not job_path:
        raise SystemExit("blender_convert: --job <job.json> required")
    return json.loads(Path(job_path).read_text(encoding="utf-8"))


def slugify(raw, fallback="mat"):
    s = str(raw or "").strip()
    out = []
    for ch in s:
        if ch.isascii() and (ch.isalnum() or ch in "_-"):
            out.append(ch)
        else:
            out.append("_")
    token = "".join(out).strip("_-").lower()
    token = re.sub(r"_+", "_", token)
    return token or fallback


# --------------------------------------------------------------------------- #
# scene reset / import
# --------------------------------------------------------------------------- #
def reset_scene():
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        try:
            bpy.ops.object.mode_set(mode="OBJECT")
        except Exception:
            pass
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    for coll in (bpy.data.meshes, bpy.data.materials, bpy.data.images,
                 bpy.data.cameras, bpy.data.lights, bpy.data.curves):
        for block in list(coll):
            try:
                coll.remove(block)
            except Exception:
                pass


def import_source(path: Path):
    ext = path.suffix.lower()
    if ext in (".glb", ".gltf"):
        bpy.ops.import_scene.gltf(filepath=str(path))
    elif ext == ".fbx":
        bpy.ops.import_scene.fbx(filepath=str(path))
    elif ext == ".obj":
        bpy.ops.wm.obj_import(filepath=str(path))
    else:
        raise RuntimeError(f"unsupported source format: {ext}")


def is_collider(name: str) -> bool:
    n = name.lower()
    return n.startswith(("ucx_", "ucx-", "collision", "collider", "blocker", "proxy"))


def mesh_objects():
    out = []
    for ob in bpy.data.objects:
        if ob.type != "MESH":
            continue
        if is_collider(ob.name):
            continue
        if ob.hide_get() or ob.hide_render:
            continue
        if not ob.data or len(ob.data.polygons) == 0:
            continue
        out.append(ob)
    return out


# --------------------------------------------------------------------------- #
# transform bake / scale / bounds
# --------------------------------------------------------------------------- #
def bake_world_transforms(objs):
    for ob in objs:
        # unique mesh data so baking matrix_world never hits a shared datablock
        if ob.data.users > 1:
            ob.data = ob.data.copy()
        mw = ob.matrix_world.copy()
        ob.data.transform(mw)
        ob.data.update()
        ob.parent = None
        ob.matrix_world = Matrix.Identity(4)
        ob.location = (0.0, 0.0, 0.0)
        ob.rotation_euler = (0.0, 0.0, 0.0)
        ob.scale = (1.0, 1.0, 1.0)


def combined_bounds(objs):
    mn = [math.inf, math.inf, math.inf]
    mx = [-math.inf, -math.inf, -math.inf]
    for ob in objs:
        for v in ob.data.vertices:
            for a in range(3):
                c = v.co[a]
                if c < mn[a]:
                    mn[a] = c
                if c > mx[a]:
                    mx[a] = c
    return mn, mx


def scale_meshes(objs, factor):
    if abs(factor - 1.0) < 1e-9:
        return
    m = Matrix.Scale(factor, 4)
    for ob in objs:
        ob.data.transform(m)
        ob.data.update()


def tri_count(ob):
    me = ob.data
    me.calc_loop_triangles()
    return len(me.loop_triangles)


# --------------------------------------------------------------------------- #
# join + decimate + normalize
# --------------------------------------------------------------------------- #
def join_all(objs, name):
    bpy.ops.object.select_all(action="DESELECT")
    for ob in objs:
        ob.select_set(True)
    active = objs[0]
    bpy.context.view_layer.objects.active = active
    bpy.ops.object.join()
    active.name = name
    active.data.name = name + "_mesh"
    return active


def decimate(ob, target):
    pre = tri_count(ob)
    if target and pre <= int(target * 1.05):
        return pre, pre, 1.0, 0
    ratio = 1.0 if not target else max(0.02, min(1.0, float(target) / float(pre)))
    passes = 0
    cur = pre
    for _ in range(3):
        if not target or cur <= int(target * 1.08):
            break
        r = max(0.02, min(1.0, float(target) / float(cur)))
        mod = ob.modifiers.new(name="cc0_decimate", type="DECIMATE")
        mod.decimate_type = "COLLAPSE"
        mod.ratio = r
        try:
            mod.use_collapse_triangulate = True
        except Exception:
            pass
        try:
            mod.delimit = {"MATERIAL", "SHARP"}
        except Exception:
            try:
                mod.delimit = {"MATERIAL"}
            except Exception:
                pass
        bpy.context.view_layer.objects.active = ob
        ob.select_set(True)
        bpy.ops.object.modifier_apply(modifier=mod.name)
        passes += 1
        cur = tri_count(ob)
    return pre, cur, ratio, passes


def normalize(ob):
    mn, mx = combined_bounds([ob])
    cx = (mn[0] + mx[0]) * 0.5
    cy = (mn[1] + mx[1]) * 0.5
    minz = mn[2]
    t = Matrix.Translation((-cx, -cy, -minz))
    ob.data.transform(t)
    ob.data.update()
    return {"center_xy": [round(cx, 5), round(cy, 5)], "min_z_before": round(minz, 5),
            "size_before": [round(mx[a] - mn[a], 5) for a in range(3)]}


# --------------------------------------------------------------------------- #
# materials + textures
# --------------------------------------------------------------------------- #
COLOR_KEYS = ("basecolor", "base_color", "diffuse", "diff", "albedo", "color",
              "_col", "colour", "base colour")
DATA_KEYS = ("normal", "nor_gl", "nor_dx", "_nor", "rough", "metal", "arm",
             "ao", "occlusion", "height", "displace", "opacity", "alpha",
             "emissive", "emission")


def image_is_color(img, mat=None):
    name = (img.name or "").lower()
    path = (getattr(img, "filepath", "") or "").lower()
    blob = name + " " + os.path.basename(path)
    if any(k in blob for k in ("normal", "nor_gl", "nor_dx", "rough", "metal",
                               "_arm", "ao_", "_ao", "occlusion", "height",
                               "displace", "opacity")):
        return False
    if any(k in blob for k in COLOR_KEYS):
        return True
    # linked to a Base Color socket is the strongest signal
    if mat is not None and mat.node_tree:
        for node in mat.node_tree.nodes:
            if node.type == "TEX_IMAGE" and node.image == img:
                for out in node.outputs:
                    for link in out.links:
                        sock = link.to_socket
                        if sock and sock.name in ("Base Color", "Base Color"):
                            return True
    return False


def material_color_image(mat):
    if not mat.use_nodes or not mat.node_tree:
        return None
    candidates = []
    for node in mat.node_tree.nodes:
        if node.type != "TEX_IMAGE" or node.image is None:
            continue
        img = node.image
        base_linked = False
        try:
            for out in node.outputs:
                for link in out.links:
                    if link.to_socket and link.to_socket.name == "Base Color":
                        base_linked = True
        except Exception:
            pass
        candidates.append((base_linked, img))
    if not candidates:
        return None
    candidates.sort(key=lambda c: 0 if c[0] else 1)
    # prefer base-color-linked color images
    for linked, img in candidates:
        if linked and image_is_color(img, mat):
            return img
    for linked, img in candidates:
        if image_is_color(img, mat):
            return img
    # last resort: first image
    return candidates[0][1]


def save_png_via_render(img, png_path: Path):
    """Encode the image datablock as a real 8-bit PNG.

    Image.save() re-encodes the original source format (e.g. JPEG bytes with a
    .png name); save_render honours scene.render.image_settings and always
    emits PNG.  Standard view transform keeps the sRGB colour round-trip.
    """
    scene = bpy.context.scene
    rs = scene.render.image_settings
    rs.file_format = "PNG"
    rs.color_mode = "RGB"
    rs.color_depth = "8"
    try:
        scene.view_settings.view_transform = "Standard"
        scene.view_settings.look = "None"
        scene.view_settings.exposure = 0.0
        scene.view_settings.gamma = 1.0
    except Exception:
        pass
    png_path.parent.mkdir(parents=True, exist_ok=True)
    img.save_render(str(png_path), scene=scene)
    with open(png_path, "rb") as fh:
        magic = fh.read(8)
    if magic != b"\x89PNG\r\n\x1a\n":
        raise RuntimeError(f"PNG encode failed for {png_path} (magic={magic!r})")


def save_texture(img, png_path: Path, max_px=512):
    """Encode the material colour image to a <=max_px real PNG.

    glTF/GLB images may be packed; scaling such a datablock then save_render
    can still emit the original packed resolution.  The reliable sequence is:
    native PNG encode -> reload that PNG as a fresh file image -> scale (the
    scale+save_render path is verified on file images) -> final PNG encode.
    """
    try:
        img.colorspace_settings.name = "sRGB"
    except Exception:
        pass

    native_tmp = png_path.with_name(png_path.stem + ".__native.png")
    save_png_via_render(img, native_tmp)

    fresh = bpy.data.images.load(str(native_tmp), check_existing=False)
    try:
        fresh.colorspace_settings.name = "sRGB"
    except Exception:
        pass
    w0, h0 = int(fresh.size[0]), int(fresh.size[1])
    w, h = w0, h0
    scaled = False
    m = max(w, h)
    if m > max_px and m > 0:
        w = max(1, int(round(w * max_px / m)))
        h = max(1, int(round(h * max_px / m)))
        fresh.scale(w, h)
        scaled = True
    save_png_via_render(fresh, png_path)
    try:
        bpy.data.images.remove(fresh)
    except Exception:
        pass
    try:
        native_tmp.unlink()
    except OSError:
        pass
    return {"file": png_path.name, "width": w, "height": h,
            "source_width": w0, "source_height": h0, "scaled": scaled,
            "source_name": img.name}


def clean_material_names(ob):
    used = set()
    mapping = {}
    for slot in ob.material_slots:
        mat = slot.material
        if mat is None:
            continue
        base = slugify(mat.name)
        name = base
        k = 2
        while name in used:
            name = f"{base}_{k}"
            k += 1
        used.add(name)
        mapping[mat.name] = name
        mat.name = name
    return mapping


def extract_textures(ob, out_dir: Path, asset_id: str, max_px=512):
    """Returns list of texture records and material->png map."""
    records = []
    mat_png = {}
    image_saved = {}
    for slot in ob.material_slots:
        mat = slot.material
        if mat is None:
            continue
        mslug = slugify(mat.name)
        img = material_color_image(mat)
        if img is None:
            mat_png[mat.name] = None
            continue
        if img in image_saved:
            mat_png[mat.name] = image_saved[img]
            continue
        png_name = f"{asset_id}__{mslug}.png"
        png_path = out_dir / png_name
        info = save_texture(img, png_path, max_px)
        rec = {"material": mat.name, "png": png_name, **info}
        records.append(rec)
        image_saved[img] = png_name
        mat_png[mat.name] = png_name
    return records, mat_png


# --------------------------------------------------------------------------- #
# OBJ post-process + MTL
# --------------------------------------------------------------------------- #
def export_obj(ob, obj_path: Path):
    bpy.ops.object.select_all(action="DESELECT")
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob
    kwargs = dict(
        filepath=str(obj_path),
        forward_axis="Y",
        up_axis="Z",
        export_selected_objects=False,
        export_uv=True,
        export_normals=True,
        export_materials=True,
        export_triangulated_mesh=True,
    )
    try:
        bpy.ops.wm.obj_export(path_mode="STRIP", **kwargs)
    except TypeError:
        bpy.ops.wm.obj_export(**kwargs)


def strip_groups(obj_path: Path, mtl_name: str):
    lines = obj_path.read_text(encoding="utf-8", errors="replace").splitlines()
    kept = []
    for ln in lines:
        if ln.startswith("o ") or ln.startswith("g "):
            continue
        kept.append(ln)
    # ensure a single mtllib line pointing at our clean mtl
    out = []
    have_mtllib = False
    for ln in kept:
        if ln.startswith("mtllib "):
            if not have_mtllib:
                out.append(f"mtllib {mtl_name}")
                have_mtllib = True
            continue
        out.append(ln)
    if not have_mtllib:
        # insert after leading comments
        idx = 0
        while idx < len(out) and (out[idx].startswith("#") or out[idx].strip() == ""):
            idx += 1
        out.insert(idx, f"mtllib {mtl_name}")
    obj_path.write_text("\n".join(out) + "\n", encoding="utf-8")


def write_mtl(ob, mtl_path: Path, mat_png: dict):
    lines = [f"# {mtl_path.name} - generated by T-005a blender_convert.py",
             "# Blender native frame (Z up); mtool --axes blender converts axes.", ""]
    for slot in ob.material_slots:
        mat = slot.material
        if mat is None:
            continue
        name = mat.name
        lines.append(f"newmtl {name}")
        kd = (0.8, 0.8, 0.8)
        try:
            bsdf = next((n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED"), None)
            if bsdf and "Base Color" in bsdf.inputs:
                c = bsdf.inputs["Base Color"].default_value
                kd = (c[0], c[1], c[2])
        except Exception:
            pass
        lines.append(f"Kd {kd[0]:.4f} {kd[1]:.4f} {kd[2]:.4f}")
        png = mat_png.get(name)
        if png:
            lines.append(f"map_Kd {png}")
        lines.append("")
    while lines and lines[-1] == "":
        lines.pop()
    mtl_path.write_text("\n".join(lines) + "\n", encoding="utf-8")


# --------------------------------------------------------------------------- #
# main
# --------------------------------------------------------------------------- #
def main():
    job = parse_args()
    asset_id = job["id"]
    src = Path(job["source_path"])
    out_dir = Path(job["out_dir"])
    out_dir.mkdir(parents=True, exist_ok=True)
    # clean generated neutral sources so re-runs never leave orphan textures
    for pat in ("*.obj", "*.mtl", "*.png"):
        for old in out_dir.glob(pat):
            try:
                old.unlink()
            except OSError:
                pass
    report_path = Path(job["report_path"])
    report = {"id": asset_id, "ok": False}
    try:
        reset_scene()
        import_source(src)
        objs = mesh_objects()
        if not objs:
            raise RuntimeError("no mesh objects after import")
        report["mesh_objects_imported"] = len(objs)

        bake_world_transforms(objs)

        # optional explicit scale + auto cm/m correction from expected dims
        extra_scale = float(job.get("scale", 1.0) or 1.0)
        mn, mx = combined_bounds(objs)
        size = [mx[a] - mn[a] for a in range(3)]
        exp = job.get("expected_dims_m")
        auto = 1.0
        if exp and len(exp) == 3 and exp[2] and size[2] > 0:
            ratio = size[2] / float(exp[2])
            if ratio > 30:        # imported in centimetres-ish
                auto = 0.01
            elif ratio < 0.03:    # imported in kilometres-ish
                auto = 100.0
        total_scale = extra_scale * auto
        if abs(total_scale - 1.0) > 1e-9:
            scale_meshes(objs, total_scale)
        report["scale_applied"] = total_scale
        report["size_before_norm"] = [round(v, 5) for v in
                                       (combined_bounds(objs)[1][a] - combined_bounds(objs)[0][a]
                                        for a in range(3))]

        ob = join_all(objs, asset_id)
        pre_tris = tri_count(ob)
        pre, post, ratio, passes = decimate(ob, int(job.get("target_tris", 0) or 0))
        report["tris_before_decimate"] = pre
        report["tris_after_decimate"] = post
        report["decimate_ratio_last"] = ratio
        report["decimate_passes"] = passes

        norm = normalize(ob)
        report["normalization"] = norm

        clean_material_names(ob)
        tex_records, mat_png = extract_textures(
            ob, out_dir, asset_id, int(job.get("texture_max", 512)))
        report["textures"] = tex_records
        report["materials"] = [s.material.name for s in ob.material_slots if s.material]

        obj_path = out_dir / f"{asset_id}.obj"
        mtl_name = f"{asset_id}.mtl"
        mtl_path = out_dir / mtl_name
        export_obj(ob, obj_path)
        strip_groups(obj_path, mtl_name)
        write_mtl(ob, mtl_path, mat_png)

        # final sanity: count v/f in written obj
        txt = obj_path.read_text(encoding="utf-8", errors="replace")
        nv = sum(1 for ln in txt.splitlines() if ln.startswith("v "))
        nf = sum(1 for ln in txt.splitlines() if ln.startswith("f "))
        report["obj_vertices"] = nv
        report["obj_faces"] = nf
        report["obj_path"] = str(obj_path)
        report["mtl_path"] = str(mtl_path)
        report["ok"] = True
        print(f"CONVERT_OK {asset_id} pre={pre} post={post} faces={nf} "
              f"mats={len(report['materials'])} tex={len(tex_records)} "
              f"scale={total_scale}")
    except Exception as exc:  # noqa: BLE001
        report["error"] = f"{type(exc).__name__}: {exc}"
        report["traceback"] = traceback.format_exc()
        print(f"CONVERT_FAIL {asset_id}: {report['error']}")
        traceback.print_exc()
    finally:
        report_path.parent.mkdir(parents=True, exist_ok=True)
        report_path.write_text(json.dumps(report, ensure_ascii=False, indent=2),
                               encoding="utf-8")
    if not report.get("ok"):
        sys.exit(1)


if __name__ == "__main__":
    main()

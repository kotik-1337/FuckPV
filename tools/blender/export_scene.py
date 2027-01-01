"""Headless Blender -> neutral OBJ + PNG + manifest.json bridge (T-002).

Usage (Blender 5.3+; authoring tool only, never required by CI):
  blender --background --factory-startup --python tools/blender/export_scene.py -- \
      --input <scene.blend|model.glb|model.gltf|model.fbx|model.obj> \
      --out <DIR> [--name ID] [--scale 1.0] [--target-tris N | --decimate-ratio R] \
      [--split-materials | --no-split-materials] [--vertex-format prop|world] \
      [--collider-hints hints|all|none] [--max-verts 60000] [--atlas-none] \
      [--author A --source-url URL --license LICENSE]

Axis/unit contract (fixed, independent of scene.unit_settings):
  Blender Z-up, -Y forward, 1 unit = 1 m
    -> mtlvl Y-up, -Z forward, 1 unit = 1 m
  M = R_y(180 deg) @ R_x(-90 deg): (x, y, z) -> (-x, z, y), det = +1.
  Winding and normals are preserved. --scale is the only geometry multiplier;
  scene.unit_settings is forced to METRIC / scale_length=1.0 after loading.
  Output OBJ is already canonical: import with `mtool import-mesh --axes canonical`.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bpy  # noqa: E402
from mathutils import Vector  # noqa: E402

from _common import (  # noqa: E402
    AXIS_MATRIX,
    AXIS_RULE,
    DC_BUDGET,
    MAX_VERTS_PER_MESH,
    POT_RANGE,
    TRI_BUDGET,
    aabb,
    f6,
    is_png,
    num,
    png_rgba,
    sha256_bytes,
    sha256_file,
    slug,
    to_canonical,
    to_canonical_dir,
    write_json,
    write_text,
)

GENERATOR = "tools/blender/export_scene.py"
EMISSIVE_TOKEN = ("emissive", "glow", "neon", "lamp", "bulb", "beacon", "light")
HALO_TOKEN = ("halo", "glow_card", "glowcard", "oreol", "flare")


class ExportError(Exception):
    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser(description="Headless Blender -> OBJ/PNG/manifest exporter")
    ap.add_argument("--input", required=True, help="Input .blend/.glb/.gltf/.fbx/.obj")
    ap.add_argument("--out", required=True, help="Output directory (only place written to)")
    ap.add_argument("--name", default=None, help="Asset id (default: sanitized input stem)")
    ap.add_argument("--scale", type=float, default=1.0, help="Uniform meter multiplier")
    ap.add_argument("--target-tris", type=int, default=0, help="Global triangle budget for decimation")
    ap.add_argument("--decimate-ratio", type=float, default=None, help="Decimate COLLAPSE ratio (0,1]")
    ap.add_argument("--split-materials", dest="split_materials", action="store_true", default=True)
    ap.add_argument("--no-split-materials", dest="split_materials", action="store_false")
    ap.add_argument("--vertex-format", choices=("prop", "world"), default="prop")
    ap.add_argument("--atlas-none", action="store_true", default=False,
                    help="Explicit diffuse-only mode; no atlas packing is performed")
    ap.add_argument("--max-verts", type=int, default=MAX_VERTS_PER_MESH)
    ap.add_argument("--collider-hints", choices=("hints", "all", "none"), default="hints")
    ap.add_argument("--obj-axes", choices=("canonical", "blender"), default="canonical",
                    help="Axis convention of an input .obj only: canonical Y-up/-Z (default, "
                         "Wavefront convention) or blender Z-up/-Y (raw Blender OBJ export)")
    ap.add_argument("--author", default=None)
    ap.add_argument("--source-url", default=None)
    ap.add_argument("--license", default=None)
    ap.add_argument("--report", default=None, help="Optional extra path for the JSON report")
    return ap.parse_args(argv)


def validate_args(args):
    src = Path(args.input)
    if not src.is_file():
        raise ExportError("MT-BLENDER-E01", f"input not found: {src}")
    ext = src.suffix.lower()
    if ext not in (".blend", ".glb", ".gltf", ".fbx", ".obj"):
        raise ExportError("MT-BLENDER-E02", f"unsupported input extension: {ext}")
    if not (args.scale > 0.0):
        raise ExportError("MT-BLENDER-E03", "--scale must be > 0")
    if not (1 <= args.max_verts <= MAX_VERTS_PER_MESH):
        raise ExportError("MT-BLENDER-E04", f"--max-verts must be in 1..{MAX_VERTS_PER_MESH}")
    if args.decimate_ratio is not None and not (0.0 < args.decimate_ratio <= 1.0):
        raise ExportError("MT-BLENDER-E05", "--decimate-ratio must be in (0,1]")
    if args.target_tris < 0:
        raise ExportError("MT-BLENDER-E06", "--target-tris must be >= 0")
    if args.target_tris and args.decimate_ratio is not None:
        raise ExportError("MT-BLENDER-E07", "use either --target-tris or --decimate-ratio")
    out = Path(args.out).resolve()
    cwd = Path.cwd().resolve()
    forbidden = (cwd, cwd / "research", cwd / "include" / "mt_api", cwd / "tools")
    if out in forbidden:
        raise ExportError("MT-BLENDER-E08", f"refusing to write into protected directory: {out}")
    args._src = src
    args._ext = ext
    args._out = out
    args._name = slug(args.name or src.stem)


def load_input(args):
    src = args._src
    ext = args._ext
    # Reset any factory-startup objects for non-blend inputs.
    if ext != ".blend":
        bpy.ops.object.select_all(action="SELECT")
        bpy.ops.object.delete(use_global=False)
    try:
        if ext == ".blend":
            bpy.ops.wm.open_mainfile(filepath=str(src))
        elif ext in (".glb", ".gltf"):
            bpy.ops.preferences.addon_enable(module="io_scene_gltf2")
            bpy.ops.import_scene.gltf(filepath=str(src))
        elif ext == ".fbx":
            try:
                bpy.ops.preferences.addon_enable(module="io_scene_fbx")
            except Exception:
                pass  # built-in on some Blender builds
            bpy.ops.import_scene.fbx(filepath=str(src))
        elif ext == ".obj":
            # The OBJ importer itself converts the file's axis convention into Blender
            # space; afterwards the fixed Blender->canonical matrix below applies.
            if args.obj_axes == "blender":
                obj_forward, obj_up = "NEGATIVE_Y", "Z"
            else:
                obj_forward, obj_up = "NEGATIVE_Z", "Y"
            bpy.ops.wm.obj_import(
                filepath=str(src), forward_axis=obj_forward, up_axis=obj_up
            )
    except Exception as exc:
        raise ExportError("MT-BLENDER-E10", f"failed to load {ext}: {exc}") from exc

    # Force metric units; --scale is the sole multiplier.
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1.0
    scene.unit_settings.length_unit = "METERS"
    bpy.context.view_layer.update()
    return scene


def mesh_objects():
    objs = [o for o in bpy.context.scene.objects if o.type == "MESH" and o.get("mt_skip") != "1"]
    return sorted(objs, key=lambda o: o.name)


def original_triangle_count(objs):
    total = 0
    depsgraph = bpy.context.evaluated_depsgraph_get()
    for obj in objs:
        ev = obj.evaluated_get(depsgraph)
        me = ev.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
        try:
            me.calc_loop_triangles()
            total += len(me.loop_triangles)
        finally:
            ev.to_mesh_clear()
    return total


def apply_decimation(objs, args, input_tris):
    ratio = None
    mode = "none"
    if args.decimate_ratio is not None:
        ratio = args.decimate_ratio
        mode = "ratio"
    elif args.target_tris and input_tris > args.target_tris:
        ratio = min(1.0, float(args.target_tris) / float(input_tris))
        mode = "target_tris"
    if ratio is not None and ratio < 1.0:
        for obj in objs:
            mod = obj.modifiers.new(name="mt_decimate", type="DECIMATE")
            mod.decimate_type = "COLLAPSE"
            mod.ratio = ratio
            mod.use_collapse_triangulate = True
            mod.use_symmetry = False
        bpy.context.view_layer.update()
    return {
        "mode": mode,
        "requested_ratio": num(ratio) if ratio is not None else 1.0,
        "target_tris": args.target_tris if mode == "target_tris" else None,
        "input_triangles": input_tris,
        "output_triangles": 0,  # filled after geometry extraction
    }


def _node_input(node_tree, node_type, socket_name):
    if not node_tree:
        return None
    for node in sorted(node_tree.nodes, key=lambda n: n.name):
        if node.type == node_type:
            sock = node.inputs.get(socket_name)
            if sock is not None:
                return sock
    return None


def _linked_from(sock):
    if sock is None or not sock.is_linked:
        return None
    link = sock.links[0]
    return link.from_node, link.from_socket


def _pick_image(mat):
    nt = mat.node_tree
    if not nt:
        return None
    # 1) Base Color texture, 2) Emission texture, 3) first image node (deterministic name order).
    for node_type, socket_name in (("BSDF_PRINCIPLED", "Base Color"), ("EMISSION", "Color")):
        sock = _node_input(nt, node_type, socket_name)
        src = _linked_from(sock)
        if src and src[0].type == "TEX_IMAGE":
            return src[0].image
    images = sorted((n.image for n in nt.nodes if n.type == "TEX_IMAGE" and n.image), key=lambda i: i.name)
    return images[0] if images else None


def _image_bytes(image):
    """Prefer verbatim PNG bytes (packed or external); else encode pixels deterministically."""
    if image.packed_file is not None:
        data = bytes(image.packed_file.data)
        if is_png(data):
            return data
    if image.source == "FILE":
        try:
            path = Path(bpy.path.abspath(image.filepath, library=image.library))
            if path.is_file():
                data = path.read_bytes()
                if is_png(data):
                    return data
        except Exception:
            pass
    # Generated or non-PNG packed/external image: decode sRGB pixels from Blender.
    w, h = image.size
    if w <= 0 or h <= 0 or len(image.pixels) < w * h * 4:
        return None
    px = image.pixels[:]
    rgba = bytearray(w * h * 4)
    for y in range(h):
        src_row = (h - 1 - y) * w * 4  # Blender pixels are bottom-up
        dst_row = y * w * 4
        for i in range(w * 4):
            rgba[dst_row + i] = max(0, min(255, round(float(px[src_row + i]) * 255.0)))
    return png_rgba(w, h, bytes(rgba))


def build_materials(asset_name, out_dir):
    """Collect deterministic material metadata and export referenced PNG textures."""
    materials = []
    textures = []
    seen_images = {}
    used = sorted((m for m in bpy.data.materials if m.users > 0), key=lambda m: m.name)
    for mat in used:
        mid = slug(mat.name)
        nt = mat.node_tree
        base = [1.0, 1.0, 1.0, 1.0]
        principled = None
        if nt:
            for node in sorted(nt.nodes, key=lambda n: n.name):
                if node.type == "BSDF_PRINCIPLED":
                    principled = node
                    break
            if principled and not _linked_from(principled.inputs.get("Base Color")):
                v = principled.inputs["Base Color"].default_value
                base = [num(v[0]), num(v[1]), num(v[2]), num(v[3])]
        else:
            c = mat.diffuse_color
            base = [num(c[0]), num(c[1]), num(c[2]), num(c[3])]

        # Alpha from Principled Alpha if unlinked.
        if principled and not _linked_from(principled.inputs.get("Alpha")):
            base[3] = num(principled.inputs["Alpha"].default_value)
        # Explicit author tint override: mt_tint = [r, g, b, a] custom property.
        if "mt_tint" in mat.keys():
            try:
                values = [num(float(c)) for c in mat["mt_tint"]]
                if len(values) >= 3:
                    base = values[:3] + [values[3] if len(values) > 3 else base[3]]
            except (TypeError, ValueError):
                pass

        image = _pick_image(mat)
        diffuse_png = None
        if image is not None:
            key = image.name + "|" + (image.filepath or "")
            if key not in seen_images:
                data = _image_bytes(image)
                if data is not None:
                    tex_id = f"{asset_name}__tex_{len(seen_images):02d}"
                    tex_file = f"{slug(tex_id)}.png"
                    (out_dir / tex_file).write_bytes(data)
                    seen_images[key] = {
                        "id": slug(tex_id),
                        "png": tex_file,
                        "sha256": sha256_bytes(data),
                        "bytes": len(data),
                        "source_image": image.name,
                        "packed": image.packed_file is not None,
                    }
                    textures.append(seen_images[key])
            if key in seen_images:
                diffuse_png = seen_images[key]["png"]

        name_low = mat.name.lower()
        emissive = None
        for prop in ("mt_emissive", "emissive", "emissive_strength"):
            if prop in mat.keys():
                try:
                    emissive = float(mat[prop])
                except (TypeError, ValueError):
                    pass
                break
        if emissive is None and nt:
            sock = _node_input(nt, "EMISSION", "Strength")
            if sock is not None and not sock.is_linked and float(sock.default_value) > 0.0:
                emissive = float(sock.default_value)
            if emissive is None and principled:
                es = principled.inputs.get("Emission Strength")
                if es is not None and not es.is_linked and float(es.default_value) > 0.0:
                    emissive = float(es.default_value)
        if emissive is None and any(tok in name_low for tok in EMISSIVE_TOKEN):
            emissive = 2.0
        emissive = max(0.0, min(8.0, num(emissive or 0.0)))

        variant = str(mat.get("mt_variant", "")).strip().lower() or None
        if variant is None:
            if any(tok in name_low for tok in HALO_TOKEN):
                variant = "glow"
            elif emissive > 0.0:
                variant = "emissive"
            elif base[3] < 0.999:
                variant = "masked"
            else:
                variant = "prop"

        if variant == "glow":
            hint = "cross-plane halo; pack into shared glow atlas (ADR-002 D1)"
        elif emissive > 0.0:
            hint = "emissive core; set variant:emissive + emissive in level.json (ADR-002 D1)"
        elif base[3] < 0.999:
            hint = "alpha-blended/masked; no additive blend without ADR-002 support"
        else:
            hint = "diffuse-only; POT 64..1024 RGBA8/RGB565/DXT1 via pack-texture"

        materials.append({
            "id": mid,
            "source_name": mat.name,
            "diffuse_png": diffuse_png,
            "tint": base[:3],
            "alpha": base[3],
            "emissive": emissive,
            "variant_hint": variant,
            "hint": hint,
        })
    return materials, textures


def fallback_uv(pos, normal):
    """Deterministic planar/box UV fallback: 1 tile per 4 canonical meters."""
    ax = max(range(3), key=lambda i: abs(normal[i]))
    if ax == 0:
        return (pos[2] * 0.25, pos[1] * 0.25)
    if ax == 1:
        return (pos[0] * 0.25, pos[2] * 0.25)
    return (pos[0] * 0.25, pos[1] * 0.25)


def extract_faces(objs, scale):
    """Evaluate modifiers/transforms; return (face_records, collider_hints)."""
    depsgraph = bpy.context.evaluated_depsgraph_get()
    faces = []
    hints = []
    total_tris = 0
    for obj in objs:
        ev = obj.evaluated_get(depsgraph)
        me = ev.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
        try:
            world = ev.matrix_world
            nmat = world.to_3x3().inverted_safe().transposed()
            positions = [to_canonical(world @ v.co, scale) for v in me.vertices]
            if not positions or not me.polygons:
                continue
            uv_layer = me.uv_layers.active
            corner_normals = me.corner_normals
            uvs = []
            normals = []
            for li, loop in enumerate(me.loops):
                n_local = corner_normals[li].vector if li < len(corner_normals) else Vector((0, 0, 1))
                normals.append(to_canonical_dir(nmat @ n_local))
                if uv_layer is not None:
                    uv = uv_layer.data[li].uv
                    uvs.append((num(uv[0]), num(uv[1])))
                else:
                    uvs.append(None)
            group = slug(str(obj.get("mt_group") or obj.name))
            for poly in me.polygons:
                loops = list(poly.loop_indices)
                if len(loops) < 3:
                    continue
                mat_obj = me.materials[poly.material_index] if poly.material_index < len(me.materials) else None
                mat_id = slug(mat_obj.name) if mat_obj else "default"
                face_norm = to_canonical_dir(nmat @ poly.normal)
                corners = []
                for li in loops:
                    vi = me.loops[li].vertex_index
                    pos = positions[vi]
                    uv = uvs[li] if uvs[li] is not None else fallback_uv(pos, face_norm)
                    corners.append((pos, normals[li], uv))
                if len(corners) == 3 or len(corners) == 4:
                    face_records = [(corners, group, mat_id)]
                else:
                    # Deterministic fan triangulation for ngons.
                    face_records = [
                        ([corners[0], corners[i], corners[i + 1]], group, mat_id)
                        for i in range(1, len(corners) - 1)
                    ]
                for rec in face_records:
                    faces.append(rec)
                    total_tris += len(rec[0]) - 2

            # Collider hints: explicit custom property or col_/collider_ naming.
            bounds = aabb(positions)
            if bounds is None:
                continue
            ctype = str(obj.get("mt_collider", "")).strip().lower()
            name_low = obj.name.lower()
            if not ctype and (name_low.startswith("col_") or name_low.startswith("collider_")):
                ctype = "box"
            if ctype not in ("box", "convex"):
                ctype = None
            if ctype is not None:
                hints.append({
                    "id": slug(obj.name),
                    "type": ctype,
                    "center": bounds[2],
                    "half_extents": bounds[3],
                    "source_object": obj.name,
                })
        finally:
            ev.to_mesh_clear()
    return faces, hints, total_tris


class ObjChunk:
    """One OBJ part, capped at max_verts unique v/vt/vn corner triples."""

    def __init__(self, max_verts: int):
        self.max_verts = max_verts
        self.v_lines = []
        self.vt_lines = []
        self.vn_lines = []
        self.v_map = {}
        self.vt_map = {}
        self.vn_map = {}
        self.key_to_face_idx = {}
        self.lines = []
        self.face_count = 0
        self.tri_count = 0
        self.material = None
        self.groups = []
        self.used_materials = []
        self.points = []

    def _corner_key(self, corner):
        pos, norm, uv = corner
        v = "v " + " ".join(f6(x) for x in pos)
        vn = "vn " + " ".join(f6(x) for x in norm)
        vt = "vt " + " ".join(f6(x) for x in uv)
        return v, vt, vn

    def needed(self, corners):
        return sum(1 for c in corners if self._corner_key(c) not in self.key_to_face_idx)

    def can_add(self, corners):
        return len(self.key_to_face_idx) + self.needed(corners) <= self.max_verts

    def add(self, corners, group, material):
        if group not in self.groups:
            self.groups.append(group)
            self.lines.append(f"g {group}")
        if material != self.material:
            self.material = material
            self.lines.append(f"usemtl {material}")
            if material not in self.used_materials:
                self.used_materials.append(material)
        ref = []
        for corner in corners:
            v, vt, vn = self._corner_key(corner)
            key = (v, vt, vn)
            if key not in self.key_to_face_idx:
                self.key_to_face_idx[key] = len(self.key_to_face_idx) + 1
                self.points.append(corner[0])
            vi = self.v_map.get(v)
            if vi is None:
                vi = len(self.v_lines) + 1
                self.v_map[v] = vi
                self.v_lines.append(v)
            vti = self.vt_map.get(vt)
            if vti is None:
                vti = len(self.vt_lines) + 1
                self.vt_map[vt] = vti
                self.vt_lines.append(vt)
            vni = self.vn_map.get(vn)
            if vni is None:
                vni = len(self.vn_lines) + 1
                self.vn_map[vn] = vni
                self.vn_lines.append(vn)
            ref.append(f"{vi}/{vti}/{vni}")
        self.lines.append("f " + " ".join(ref))
        self.face_count += 1
        self.tri_count += len(corners) - 2


def write_obj_chunk(path: Path, chunk: ObjChunk, asset_name: str, part_id: str, mtl_file: str):
    header = [
        "# generated by " + GENERATOR,
        "# axis_conversion: " + AXIS_RULE,
        "# units: meters (canonical Y-up, -Z forward)",
        "# part: " + part_id,
        f"mtllib {mtl_file}",
        f"o {asset_name}",
    ]
    text = "\n".join(
        header + chunk.v_lines + chunk.vt_lines + chunk.vn_lines + chunk.lines
    ) + "\n"
    write_text(path, text)
    return sha256_bytes(text.encode("utf-8"))


def write_mtl(path: Path, materials):
    by_id = {m["id"]: m for m in materials}
    lines = ["# generated by " + GENERATOR]
    for mid in sorted(by_id):
        m = by_id[mid]
        lines.append(f"newmtl {mid}")
        lines.append("Kd " + " ".join(f6(x) for x in m["tint"]))
        lines.append("d " + f6(m["alpha"]))
        if m["diffuse_png"]:
            lines.append("map_Kd " + m["diffuse_png"])
        if m["emissive"] > 0.0:
            lines.append("Ke " + " ".join(f6(x * m["emissive"]) for x in m["tint"]))
    write_text(path, "\n".join(lines) + "\n")


def export_parts(faces, args, materials):
    by_id = {m["id"]: m for m in materials}
    mtl_file = f"{args._name}.mtl"
    write_mtl(args._out / mtl_file, materials)

    buckets = {}
    for rec in faces:
        corners, group, mat_id = rec
        key = (group, mat_id) if args.split_materials else (group,)
        buckets.setdefault(key, []).append(rec)

    parts = []
    total_verts = 0
    total_tris = 0
    for key in sorted(buckets):
        chunks = []
        cur = None
        for rec in buckets[key]:
            if cur is None or not cur.can_add(rec[0]):
                cur = ObjChunk(args.max_verts)
                chunks.append(cur)
            cur.add(rec[0], rec[1], rec[2])
        multi = len(chunks) > 1
        for ci, chunk in enumerate(chunks):
            suffix = f"__c{ci}" if multi else ""
            part_id = slug("__".join(key) + suffix, default="part", max_len=96)
            part_file = f"{part_id}.obj"
            digest = write_obj_chunk(args._out / part_file, chunk, args._name, part_id, mtl_file)
            bounds = aabb(chunk.points)
            parts.append({
                "id": part_id,
                "obj": part_file,
                "group": key[0],
                "material": key[1] if args.split_materials and len(key) > 1 else None,
                "materials": chunk.used_materials,
                "vertex_count": len(chunk.key_to_face_idx),
                "triangles": chunk.tri_count,
                "aabb": {"min": bounds[0], "max": bounds[1]},
                "mesh_ref": f"mesh://{part_id}.mtmesh",
                "sha256": digest,
            })
            total_verts += len(chunk.key_to_face_idx)
            total_tris += chunk.tri_count
    return sorted(parts, key=lambda p: p["id"]), total_verts, total_tris, mtl_file


def collect_attribution(args, scene):
    def pick(prop, cli_value):
        if cli_value:
            return cli_value
        val = scene.get(prop)
        return str(val) if val is not None else None

    attr = {
        "author": pick("author", args.author),
        "source_url": pick("source_url", args.source_url),
        "license": pick("license", args.license),
    }
    if not any(attr.values()):
        return {}
    return {k: v for k, v in attr.items() if v is not None}


def run(args):
    validate_args(args)
    args._out.mkdir(parents=True, exist_ok=True)
    scene = load_input(args)
    objs = mesh_objects()
    input_tris = original_triangle_count(objs)
    decimation = apply_decimation(objs, args, input_tris)
    materials, textures = build_materials(args._name, args._out)
    faces, collider_hints, out_tris = extract_faces(objs, args.scale)
    decimation["output_triangles"] = out_tris
    if args.collider_hints == "all":
        # Every exported object gets a box hint; explicit hints stay authoritative.
        existing = {h["source_object"] for h in collider_hints}
        depsgraph = bpy.context.evaluated_depsgraph_get()
        for obj in objs:
            if obj.name in existing:
                continue
            ev = obj.evaluated_get(depsgraph)
            me = ev.to_mesh(preserve_all_data_layers=True, depsgraph=depsgraph)
            try:
                pts = [to_canonical(ev.matrix_world @ v.co, args.scale) for v in me.vertices]
                b = aabb(pts)
                if b is not None:
                    collider_hints.append({
                        "id": slug(obj.name),
                        "type": "box",
                        "center": b[2],
                        "half_extents": b[3],
                        "source_object": obj.name,
                    })
            finally:
                ev.to_mesh_clear()
    elif args.collider_hints == "none":
        collider_hints = []
    collider_hints.sort(key=lambda h: h["id"])

    parts, total_verts, total_tris, mtl_file = export_parts(faces, args, materials)
    src_sha = sha256_file(args._src)
    manifest = {
        "schema_version": "1.0",
        "generator": GENERATOR,
        "name": args._name,
        "source": {"file": args._src.name, "format": args._ext, "sha256": src_sha},
        "blender_version": bpy.app.version_string,
        "units": {
            "system": "metric",
            "meters_per_unit": 1.0,
            "applied_scale": num(args.scale),
            "scene_unit_settings": "forced to METRIC / scale_length=1.0 after load",
        },
        "axis_conversion": {
            "from": "Blender: Z-up, -Y forward",
            "to": "mtlvl: Y-up, -Z forward",
            "matrix": [list(row) for row in AXIS_MATRIX],
            "rule": AXIS_RULE,
            "output_axes": "canonical (no extra --axes blender needed in mtool)",
            "obj_input_axes": args.obj_axes if args._ext == ".obj" else None,
        },
        "vertex_format_hint": args.vertex_format,
        "split_materials": args.split_materials,
        "atlas": "none",
        "atlas_none": bool(args.atlas_none),
        "material_file": mtl_file,
        "limits": {
            "max_verts_per_mesh": args.max_verts,
            "budget_tris": TRI_BUDGET,
            "budget_dc": DC_BUDGET,
            "texture_pot_range": list(POT_RANGE),
        },
        "decimation": decimation,
        "parts": parts,
        "materials": materials,
        "textures": textures,
        "collider_hints": collider_hints,
        "attribution": collect_attribution(args, scene),
        "import_hint": {
            "command": (
                "python tools/mtool.py import-mesh <part.obj> "
                "--asset-dir levels/<level>/assets "
                "--name levels/<level>/<category>/<asset> "
                f"--axes canonical --vertex-format {args.vertex_format}"
            ),
            "texture_command": (
                "python tools/mtool.py pack-texture <diffuse.png> "
                "--out levels/<level>/assets/levels/<level>/<category>/<tex>.mttex"
            ),
            "note": (
                "OBJ is already canonical (matrix identical to mtool --axes blender); "
                "do NOT pass --axes blender again. mtool still splits by (group, usemtl) "
                "and chunks at 60000 vertices; mesh_ref includes the .mtmesh suffix."
            ),
        },
    }
    manifest_path = args._out / "manifest.json"
    write_json(manifest_path, manifest)
    report = {
        "ok": True,
        "code": "MT-BLENDER-OK",
        "name": args._name,
        "out": str(args._out),
        "manifest": manifest_path.name,
        "manifest_sha256": sha256_file(manifest_path),
        "parts": len(parts),
        "vertices": total_verts,
        "triangles": total_tris,
        "textures": len(textures),
        "collider_hints": len(collider_hints),
        "decimation_ratio": decimation["requested_ratio"],
    }
    print(json.dumps(report, sort_keys=True, ensure_ascii=False))
    if args.report:
        write_json(Path(args.report), report)
    return report


def main():
    args = parse_args()
    try:
        run(args)
    except ExportError as exc:
        print(json.dumps({"ok": False, "code": exc.code, "error": str(exc)}, sort_keys=True))
        sys.exit(1)
    except Exception as exc:
        print(json.dumps({"ok": False, "code": "MT-BLENDER-E99", "error": str(exc)}, sort_keys=True))
        sys.exit(1)


if __name__ == "__main__":
    main()

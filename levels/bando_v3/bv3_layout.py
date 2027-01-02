# SPDX-License-Identifier: MIT
"""bv3_layout.py - deterministic placement helpers for bando_v3 (T-012).

Collects merged world geometry (GeoBuilder buckets), PROP entries (references
to built .mtmesh parts) and box colliders (axis-aligned, resolved for V-09)
for the level generator.  All coordinates: Y up, -Z north, +X east, metres.
"""
from __future__ import annotations

import json
import math

import bv3_art_base as B
from bv3_art_base import (GeoBuilder, MAT_SPECS, material, mesh_ref, tile_of,
                          yaw_quat, rot_canonical, merge_asset)

CUSTOM_REF = "mesh://levels/bando_v3/custom/%s__%s.mtmesh"
CC0_REF = "mesh://levels/bando_v3/cc0/%s/%s__%s.mtmesh"
ART_REF = "mesh://levels/bando_v3/art/%s__art.mtmesh"

# CC0 part catalogue: asset_id -> [(part_token, default_material_key)]
CC0_PARTS = {
    "g3d_container_20ft": [
        ("shipping-container_body_pbr_001", "container_rust")],
    "g3d_dumpster": [("dumpster_body_pbr", "mat_paint_green")],
    "g3d_rusty_car": [("rusty-car-overgrown_body_pbr", "mat_car_paint")],
    "g3d_concrete_pipes": [("concrete-pipe_body_pbr", "mat_concrete")],
    "g3d_beam_stack": [("steel-beam-stack_body_pbr", "mat_metal_dark")],
    "g3d_barrel_stack": [("barrel-stack_body_pbr", "mat_rust")],
    "g3d_concrete_barrier": [
        ("concrete-barrier_body_pbr", "mat_concrete")],
    "g3d_scaffolding": [("scaffolding_body_pbr", "mat_metal_light")],
    "g3d_fire_escape": [("fire-escape_body_pbr", "mat_metal_dark")],
    "g3d_site_office": [
        ("site-office_body_pbr", "flat_booth"),
        ("site-office_door_pbr", "mat_rust")],
    "g3d_cable_reel": [
        ("cable-reel_body_pbr", "mat_wood_dark"),
        ("cable-reel_spool_pbr", "mat_metal_dark")],
    "ph_barrel": [("barrel_01", "mat_rust")],
    "ph_old_tyre": [("old_tyre", "mat_rubber")],
    "ph_wooden_crate": [("wooden_crate_01", "mat_wood_grey")],
    "g3d_pallet": [("wooden-pallet_body_pbr", "mat_wood_grey")],
    "ph_hanging_lamp": [
        ("hanging_industrial_lamp", "mat_metal_dark"),
        ("hanging_industrial_lamp_glass", "mat_cold_lamp")],
    "ph_wooden_table": [("wooden_table_02", "mat_wood_grey")],
}

# T-017: low decorative ground debris; their tight boxes still stuck out
# into empty air at the irregular pile corners, so they carry no colliders
# (PO: small decorative details may be sacrificed; no invisible walls).
NO_COLLIDER_ASSETS = frozenset((
    "bv3_slab_stack", "bv3_slate_pile", "bv3_brick_pile", "bv3_scrap_metal",
    "bv3_trash_pile", "bv3_log", "bv3_concrete_rings",
    "ph_old_tyre", "ph_wooden_crate", "g3d_pallet", "ph_barrel",
    "g3d_rusty_car",
))

# CC0 collider boxes (canonical local): asset -> [(cx, cy, cz, hx, hy, hz)]
CC0_BOXES = {
    "g3d_container_20ft": [(0.0, 1.2955, 0.0, 3.064, 1.2955, 1.22)],
    "g3d_dumpster": [(0.0, 0.66, 0.0, 0.69, 0.66, 0.53)],
    "g3d_rusty_car": [(0.02, 0.835, 0.075, 1.30, 0.835, 2.60)],
    "g3d_concrete_pipes": [(0.0, 1.0, 0.0, 0.80, 1.0, 0.95)],
    "g3d_beam_stack": [(0.0, 0.465, 0.0, 2.02, 0.465, 0.60)],
    "g3d_barrel_stack": [(0.0, 1.03, 0.0, 0.61, 1.03, 0.62)],
    "g3d_concrete_barrier": [(0.0, 0.405, 0.0, 3.0, 0.405, 0.30)],
    "g3d_fire_escape": [(0.0, 2.0, 0.0, 2.54, 2.0, 0.45)],
    "g3d_site_office": [(0.0, 1.45, 0.0, 3.05, 1.45, 1.64)],
    "g3d_cable_reel": [(0.0, 0.605, 0.0, 0.40, 0.605, 0.60)],
    "ph_barrel": [(0.0, 0.44, 0.0, 0.28, 0.44, 0.28)],
    "ph_old_tyre": [(0.0, 0.305, 0.0, 0.30, 0.305, 0.08)],
    "ph_wooden_crate": [(0.0, 0.175, 0.0, 0.41, 0.175, 0.20)],
    "g3d_pallet": [(0.0, 0.07, 0.0, 0.60, 0.07, 0.40)],
    "ph_wooden_table": [(0.0, 0.40, 0.0, 0.57, 0.40, 0.35)],
    "g3d_scaffolding": [(0.0, 2.6, -2.4, 0.14, 2.6, 0.14),
                        (0.0, 2.6, 2.4, 0.14, 2.6, 0.14)],
}


def _ground_snap(pos):
    """T-021: seat a ground-level object on the terrain height.

    Only exact y=0 placements are snapped; stacked props keep explicit y.
    Building footprints are zeroed in bv3_ground.configure(), so houses are
    unaffected while barrels, debris, poles, lamps and trees no longer sink
    into the terrain or hover above it on the noisy T-020 relief.
    """
    if abs(float(pos[1])) > 1e-9:
        return pos
    try:
        import bv3_ground as _G
        h = _G.height(pos[0], pos[2])
    except Exception:
        return pos
    if h > 0.005:
        return (pos[0], round(float(h), 4), pos[2])
    return pos


def _aabb_half(hx, hy, hz, yaw):
    a = math.radians(float(yaw))
    c, s = abs(math.cos(a)), abs(math.sin(a))
    return (c * hx + s * hz, hy, s * hx + c * hz)


def _clip_poly_x(poly, xa, xb):
    """Clip a 2D (x,z) convex polygon to the vertical slab xa <= x <= xb."""
    def clip_edge(pts, keep_ge, bound):
        out = []
        n = len(pts)
        if n == 0:
            return out
        for i in range(n):
            p = pts[i]
            q = pts[(i + 1) % n]
            pin = (p[0] >= bound - 1e-9) if keep_ge else (p[0] <= bound + 1e-9)
            qin = (q[0] >= bound - 1e-9) if keep_ge else (q[0] <= bound + 1e-9)
            if pin:
                out.append(p)
            if pin != qin:
                den = (q[0] - p[0])
                t = (bound - p[0]) / den if abs(den) > 1e-12 else 0.0
                out.append((bound, p[1] + t * (q[1] - p[1])))
        return out
    return clip_edge(clip_edge(list(poly), True, xa), False, xb)


def _clip_poly_z(poly, za, zb):
    """Clip a 2D (x,z) convex polygon to the slab za <= z <= zb."""
    def clip_edge(pts, keep_ge, bound):
        out = []
        n = len(pts)
        if n == 0:
            return out
        for i in range(n):
            p = pts[i]
            q = pts[(i + 1) % n]
            pin = (p[1] >= bound - 1e-9) if keep_ge else (p[1] <= bound + 1e-9)
            qin = (q[1] >= bound - 1e-9) if keep_ge else (q[1] <= bound + 1e-9)
            if pin:
                out.append(p)
            if pin != qin:
                den = (q[1] - p[1])
                t = (bound - p[1]) / den if abs(den) > 1e-12 else 0.0
                out.append((p[0] + t * (q[0] - p[0]), bound))
        return out
    return clip_edge(clip_edge(list(poly), True, za), False, zb)


def _obb_aabb_cover(lcx, lcz, lhx, lhz, yaw, step=0.9):
    """Disjoint axis-aligned boxes covering a yaw-rotated local rectangle.

    T-017: slicing the rotated OBB into consecutive X (or Z) columns and
    taking each clipped polygon's bounding box gives tight AABBs that never
    overlap each other (adjacent columns only touch), unlike inflated
    per-cell AABBs which the V-09 overlap resolver dropped/shrunk.
    Returns [(cx, cz, hx, hz)] in rotated (world-local) coordinates.
    """
    corners = [rot_canonical(lcx - lhx, lcz - lhz, yaw),
               rot_canonical(lcx + lhx, lcz - lhz, yaw),
               rot_canonical(lcx + lhx, lcz + lhz, yaw),
               rot_canonical(lcx - lhx, lcz + lhz, yaw)]
    xs = [p[0] for p in corners]
    zs = [p[1] for p in corners]
    out = []
    if (max(xs) - min(xs)) >= (max(zs) - min(zs)):
        x0, x1 = min(xs), max(xs)
        n = max(1, int(math.ceil((x1 - x0) / step)))
        for i in range(n):
            xa = x0 + (x1 - x0) * i / n
            xb = x0 + (x1 - x0) * (i + 1) / n
            poly = _clip_poly_x(corners, xa, xb)
            if len(poly) < 3:
                continue
            zlo = min(p[1] for p in poly)
            zhi = max(p[1] for p in poly)
            if zhi - zlo < 1e-4:
                continue
            out.append(((xa + xb) * 0.5, (zlo + zhi) * 0.5,
                        (xb - xa) * 0.5, (zhi - zlo) * 0.5))
    else:
        z0, z1 = min(zs), max(zs)
        n = max(1, int(math.ceil((z1 - z0) / step)))
        for i in range(n):
            za = z0 + (z1 - z0) * i / n
            zb = z0 + (z1 - z0) * (i + 1) / n
            poly = _clip_poly_z(corners, za, zb)
            if len(poly) < 3:
                continue
            xlo = min(p[0] for p in poly)
            xhi = max(p[0] for p in poly)
            if xhi - xlo < 1e-4:
                continue
            out.append(((xlo + xhi) * 0.5, (za + zb) * 0.5,
                        (xhi - xlo) * 0.5, (zb - za) * 0.5))
    return out


class Scene:
    def __init__(self):
        self.g = GeoBuilder()
        self.props = []
        self.colliders = []
        self._coll_ids = set()
        self._prop_ids = set()

    # ------------------------------------------------------------ colliders
    def collider(self, cid, cx, cy, cz, hx, hy, hz, surface="concrete",
                 prio=1):
        if cid in self._coll_ids:
            raise ValueError("duplicate collider id %r" % cid)
        self._coll_ids.add(cid)
        self.colliders.append({
            "id": cid,
            "c": [round(float(cx), 4), round(float(cy), 4),
                  round(float(cz), 4)],
            "h": [round(abs(float(hx)), 4), round(abs(float(hy)), 4),
                  round(abs(float(hz)), 4)],
            "surface": surface,
            "prio": int(prio),
        })

    def model_colliders(self, aid, prefix, pos, yaw=0.0, scale=1.0,
                        asset_ids=None, surface="concrete", prio=1):
        """Add colliders from custom asset.json (or CC0 table) transformed.

        T-017: a rotated collider's AABB can stick metres into empty air
        (the 90 m pipe rack at yaw 42.8 produced 66 m invisible slabs).
        For non-90-degree yaws a long local box is split into short local
        cells whose AABBs hug the rotated OBB; tiny overhangs are kept as a
        single box.  Small ground debris assets carry no colliders at all.
        """
        if aid in NO_COLLIDER_ASSETS:
            return 0
        if asset_ids is None:
            asset_ids = [aid]
        items = []
        if aid in CC0_BOXES:
            for (cx, cy, cz, hx, hy, hz) in CC0_BOXES[aid]:
                items.append((cx, cy, cz, hx, hy, hz, ""))
        else:
            p = B.SRC_CUSTOM / aid / "asset.json"
            if not p.is_file():
                return 0
            data = json.loads(p.read_text(encoding="utf-8"))
            for col in data.get("colliders", []):
                c = col["center"]
                h = col["half_extents"]
                items.append((c[0], c[1], c[2], h[0], h[1], h[2],
                              col.get("note", "")))
        n = 0
        # T-021: thin decorative additions (roof debris beams, truss beams,
        # pipe/gallery brackets, ladder/platform strips, sign rails) must
        # never win against structural roof/wall colliders in the V-09
        # overlap resolver (higher priority number = loses).
        detail_tokens = ("roof debris", "roof truss", "breach edge",
                          "window sill canopy", "lower traverse",
                          "upper traverse", "flue pipe", "horizontal pipe",
                          "gallery bracket", "landing platform",
                          "ladder shaft", "ladder tank",
                          "sign mounting rail")

        def emit(wx, wy, wz, whx, why, whz, cprio=None):
            nonlocal n
            n += 1
            base = "%s_%02d" % (prefix, n)
            cid = base
            k = 2
            while cid in self._coll_ids:
                cid = "%s_%d" % (base, k)
                k += 1
            self.collider(cid, wx, wy, wz, whx, why, whz,
                          surface=surface,
                          prio=prio if cprio is None else cprio)

        a = math.radians(float(yaw))
        # yaw multiple of 90 deg -> axis-aligned box stays exact
        snap = (abs(math.sin(2.0 * a)) < 1e-6)
        for (cx, cy, cz, hx, hy, hz, _note) in items:
            lcx, lcy, lcz = cx * scale, cy * scale, cz * scale
            lhx, lhy, lhz = abs(hx * scale), abs(hy * scale), abs(hz * scale)
            cprio = 4 if any(tok in _note for tok in detail_tokens) else None
            if snap:
                rx, rz = rot_canonical(lcx, lcz, yaw)
                whx, why, whz = _aabb_half(lhx, lhy, lhz, yaw)
                emit(pos[0] + rx, pos[1] + lcy, pos[2] + rz,
                     whx, why, whz, cprio)
                continue
            ax, _ay, az = _aabb_half(lhx, lhy, lhz, yaw)
            over = max(ax - lhx, az - lhz)
            if over <= 0.30:
                rx, rz = rot_canonical(lcx, lcz, yaw)
                emit(pos[0] + rx, pos[1] + lcy, pos[2] + rz, ax, lhy, az,
                     cprio)
                continue
            for (wx, wz, whx, whz) in _obb_aabb_cover(lcx, lcz, lhx, lhz,
                                                       yaw):
                emit(pos[0] + wx, pos[1] + lcy, pos[2] + wz,
                     whx, lhy, whz, cprio)
        return n

    # ---------------------------------------------------------------- props
    def prop(self, pid, mesh, mat_key, pos, yaw=0.0, scale=None, shadow="none"):
        if pid in self._prop_ids:
            raise ValueError("duplicate prop id %r" % pid)
        self._prop_ids.add(pid)
        tr = {"position": [round(float(v), 4) for v in pos],
              "rotation": [round(float(v), 7) for v in yaw_quat(yaw)]}
        if scale is not None:
            if isinstance(scale, (int, float)):
                tr["scale"] = [round(float(scale), 5)] * 3
            else:
                tr["scale"] = [round(float(v), 5) for v in scale]
        self.props.append({
            "id": pid,
            "mesh": mesh,
            "material": material(mat_key),
            "transform": tr,
            "static": True,
            "shadow": shadow,
            "collider": {"type": "none"},
        })

    def custom_prop(self, prefix, asset, pos, yaw=0.0, scale=None,
                    skip_groups=(), skip_materials=(), mat_overrides=None,
                    colliders=True, surface="concrete", prio=1):
        """Reference a custom model's parts as PROP entries (+ colliders)."""
        pos = _ground_snap(pos)
        mat_overrides = mat_overrides or {}
        parts = B.custom_parts(asset, skip_groups=skip_groups,
                               skip_materials=skip_materials)
        for (token, _grp, mat, ref) in parts:
            mk = mat_overrides.get(_grp, mat_overrides.get(mat, mat))
            if mk not in MAT_SPECS:
                mk = B.resolve_mat_key(mk)
            self.prop("%s_%s" % (prefix, token), ref, mk, pos, yaw=yaw,
                      scale=scale)
        if colliders:
            self.model_colliders(asset, prefix, pos, yaw=yaw,
                                 scale=scale or 1.0, surface=surface,
                                 prio=prio)
        return parts

    def cc0_prop(self, prefix, asset, pos, yaw=0.0, scale=None,
                 mat_override=None, mat_map=None, colliders=True,
                 surface="concrete", prio=1, shadow="none"):
        pos = _ground_snap(pos)
        mat_map = dict(mat_map or {})
        if mat_override:
            for _tok, mk in CC0_PARTS[asset]:
                mat_map[mk] = mat_override
        for (tok, mk) in CC0_PARTS[asset]:
            key = mat_map.get(mk, mk)
            if key not in MAT_SPECS:
                key = B.resolve_mat_key(key)
            ref = CC0_REF % (asset, asset, tok)
            self.prop("%s_%s" % (prefix, tok), ref, key, pos, yaw=yaw,
                      scale=scale, shadow=shadow)
        if colliders:
            self.model_colliders(asset, prefix, pos, yaw=yaw,
                                 scale=scale or 1.0, surface=surface,
                                 prio=prio)

    def merge_model(self, mesh_bucket, asset, pos, yaw=0.0, scale=1.0,
                    kind="custom", skip_groups=(), skip_materials=(),
                    mat_map=None, material_override=None, colliders=True,
                     surface="concrete", prio=1, prefix=None):
        pos = _ground_snap(pos)
        merge_asset(self.g, mesh_bucket, kind, asset, pos=pos, yaw_deg=yaw,
                    scale=scale, mat_map=mat_map,
                    material_override=material_override,
                    skip_groups=skip_groups,
                    skip_materials=skip_materials)
        if colliders:
            pid = prefix or asset
            self.model_colliders(asset, pid, pos, yaw=yaw, scale=scale,
                                 surface=surface, prio=prio)


def h01(i: int, salt: int = 0) -> float:
    """Deterministic 0..1 hash (no random module state)."""
    x = (int(i) * 2654435761 + int(salt) * 40503 + 0x9E3779B9) & 0xFFFFFFFF
    x ^= (x >> 15)
    x = (x * 2246822519) & 0xFFFFFFFF
    x ^= (x >> 13)
    x = (x * 3266489917) & 0xFFFFFFFF
    x ^= (x >> 16)
    return (x & 0xFFFFFF) / float(0x1000000)


def street_lamp(sc: Scene, x, z, yaw=0.0, h=8.5, prefix="lamp",
                lit=True):
    """Procedural sodium street lamp (pole + arm + head + lens + glow)."""
    g = sc.g
    # T-021: seat the lamp on the terrain and give it a concrete footing
    # (the pole used to start at y=0 and could sink into the relief).
    try:
        import bv3_ground as _G
        gy = _G.height(x, z)
    except Exception:
        gy = 0.0
    gy = round(float(gy), 4)
    pole_top = gy + h
    g.box("z_proc", "mat_concrete", x, gy + 0.14, z, 0.58, 0.28, 0.58)
    g.box("z_proc", "mat_metal_dark", x, (gy + 0.28 + pole_top) * 0.5, z,
          0.22, h - 0.28, 0.22)
    ax, az = rot_canonical(1.35, 0.0, yaw)
    mx, mz = x + ax * 0.5, z + az * 0.5
    # arm as thin box oriented axis-aligned (lamps use 0/90/180/270 yaw)
    if abs(ax) >= abs(az):
        g.box("z_proc", "mat_metal_dark", mx, pole_top - 0.12, mz,
              abs(ax) + 0.22, 0.14, 0.16)
        g.box("z_proc", "mat_metal_dark", x + ax, pole_top - 0.30,
              z + az, 0.55, 0.16, 0.28)
        g.box("z_proc", "mat_sodium_lamp", x + ax, pole_top - 0.39,
              z + az, 0.42, 0.05, 0.20)
    else:
        g.box("z_proc", "mat_metal_dark", mx, pole_top - 0.12, mz,
              0.16, 0.14, abs(az) + 0.22)
        g.box("z_proc", "mat_metal_dark", x + ax, pole_top - 0.30,
              z + az, 0.28, 0.16, 0.55)
        g.box("z_proc", "mat_sodium_lamp", x + ax, pole_top - 0.39,
              z + az, 0.20, 0.05, 0.42)
    if lit:
        g.halo("mat_glow_warm", x + ax, pole_top - 0.55, z + az, 1.7, 1.7)
    sc.collider("%s_%d_%d" % (prefix, int(round(x)), int(round(z))),
                x, (gy + pole_top) * 0.5, z, 0.24, h * 0.5 + 0.14, 0.24,
                surface="metal", prio=2)


def heat_main_x(sc: Scene, x0, x1, z, prefix, y=1.55):
    g = sc.g
    cx, length = (x0 + x1) * 0.5, abs(x1 - x0)
    for dz, rad, mk in ((-0.45, 0.30, "mat_metal_light"),
                        (0.45, 0.24, "mat_roof_rust")):
        g.cyl_x("z_proc", mk, cx, y, z + dz, length, rad, sides=8,
                caps=True, tile=2.0)
    n = max(1, int(round(length / 9.0)))
    for i in range(n + 1):
        sx = x0 + (x1 - x0) * i / n
        g.box("z_proc", "mat_metal_dark", sx, 0.75, z, 0.22, 1.5, 0.22)
        g.box("z_proc", "mat_metal_dark", sx, 1.24, z, 0.18, 0.14, 1.5)
        g.box("z_proc", "mat_concrete", sx, 0.14, z, 0.55, 0.28, 0.55)
        # colliders match the visible posts (incl. their concrete pads) only;
        # the old single 1.9x1.9 m full-length box was an invisible wall
        # between supports (PO T-016 item 3).
        sc.collider("%s_post_%d" % (prefix, i), sx, 0.75, z,
                    0.28, 0.75, 0.28, surface="metal", prio=3)
    # two pipe cylinders + their narrow bounding volume (y 1.25..1.85)
    sc.collider("%s_pipes" % prefix, cx, y, z, length * 0.5, 0.32, 0.78,
                surface="metal", prio=2)


def heat_main_z(sc: Scene, z0, z1, x, prefix, y=1.55):
    g = sc.g
    cz, length = (z0 + z1) * 0.5, abs(z1 - z0)
    for dx, rad, mk in ((-0.45, 0.30, "mat_metal_light"),
                        (0.45, 0.24, "mat_roof_rust")):
        g.cyl_z("z_proc", mk, x + dx, y, cz, length, rad, sides=8,
                caps=True, tile=2.0)
    n = max(1, int(round(length / 9.0)))
    for i in range(n + 1):
        sz = z0 + (z1 - z0) * i / n
        g.box("z_proc", "mat_metal_dark", x, 0.75, sz, 0.22, 1.5, 0.22)
        g.box("z_proc", "mat_metal_dark", x, 1.24, sz, 1.5, 0.14, 0.18)
        g.box("z_proc", "mat_concrete", x, 0.14, sz, 0.55, 0.28, 0.55)
        sc.collider("%s_post_%d" % (prefix, i), x, 0.75, sz,
                    0.28, 0.75, 0.28, surface="metal", prio=3)
    sc.collider("%s_pipes" % prefix, x, y, cz, 0.78, 0.32, length * 0.5,
                surface="metal", prio=2)


def scatter_weeds(sc: Scene, rects, count, seed, exclude=(), min_dist=0.0):
    """Scatter deterministic weed/bush cards in given xz rectangles."""
    g = sc.g
    for i in range(count):
        if i % 3 == 0:
            continue  # deterministic thinning (T-021/T-023 V-42 budget)
        x0, z0, x1, z1 = rects[i % len(rects)]
        x = x0 + (x1 - x0) * h01(i, seed + 1)
        z = z0 + (z1 - z0) * h01(i, seed + 2)
        skip = False
        for (ex0, ez0, ex1, ez1) in exclude:
            if ex0 <= x <= ex1 and ez0 <= z <= ez1:
                skip = True
                break
        if skip:
            continue
        r = h01(i, seed + 3)
        if r < 0.45:
            cell = int(h01(i, seed + 4) * 4)          # row0 tall weeds
            w = 1.0 + 0.55 * h01(i, seed + 5)
            h = 0.95 + 0.55 * h01(i, seed + 6)
            mk = "mat_weed_card"
        elif r < 0.68:
            cell = 4 + int(h01(i, seed + 4) * 4)      # row1 bushes
            w = 1.5 + 0.7 * h01(i, seed + 5)
            h = 1.45 + 0.75 * h01(i, seed + 6)
            mk = "mat_weed_card_b"
        elif r < 0.9:
            cell = 8 + int(h01(i, seed + 4) * 4)      # row2 grass tufts
            w = 0.8 + 0.4 * h01(i, seed + 5)
            h = 0.45 + 0.35 * h01(i, seed + 6)
            mk = "mat_weed_card"
        else:
            cell = 12 + int(h01(i, seed + 4) * 4)     # row3 thistle
            w = 0.9 + 0.5 * h01(i, seed + 5)
            h = 0.8 + 0.5 * h01(i, seed + 6)
            mk = "mat_weed_card_b"
        yaw = 360.0 * h01(i, seed + 7)
        try:
            import bv3_ground as _G
            gy = _G.height(x, z) - 0.03
        except Exception:
            gy = 0.01
        g.card(mk, x, max(0.0, gy) if gy != 0.01 else 0.01, z, w, h,
               cell, 4, 4, yaw=yaw)

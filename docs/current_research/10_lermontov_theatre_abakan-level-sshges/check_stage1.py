"""Independent Stage 1b verifier for RESEARCH-10 (Lermontov Theatre, Abakan).

Recomputes SHA-256 and pHash for every local file referenced by manifest.jsonl,
checks all Stage 1b acceptance criteria and prints a JSON report.
Exit code 0 = all criteria met, 2 = criteria not met / data mismatch (honest FAIL).

Usage: python check_stage1.py [--json-out report.json]
"""
from __future__ import annotations

import hashlib
import json
import sys
from collections import Counter
from pathlib import Path

import imagehash
from PIL import Image

ROOT = Path(__file__).resolve().parent
RAW = ROOT / "assets_raw"
MANIFEST = ROOT / "manifest.jsonl"
PHASH_THRESHOLD = 8
MIN_LONG_SIDE = 1600
MIN_MP = 2.0
TARGET = 1000
SECTORS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]
UNKNOWN_AZIMUTH_MAX = 0.30
UNKNOWN_ARR_MAX = 0.40


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def phash_file(p: Path) -> str:
    with Image.open(p) as im:
        im.load()
        return str(imagehash.phash(im))


def hamming(a: str, b: str) -> int:
    return bin(int(a, 16) ^ int(b, 16)).count("1")


def main():
    rows = [json.loads(line) for line in MANIFEST.read_text(encoding="utf-8").splitlines() if line.strip()]
    errors: list[str] = []
    hash_mismatch = []
    missing = []
    checked = 0

    for r in rows:
        if r.get("status") not in ("accepted", "rejected_lowres", "rejected_out_of_scope", "reference_only", "rejected_duplicate"):
            errors.append(f"{r.get('id')}: unknown status {r.get('status')!r}")
            continue
        rel = r["local_path"]
        p = (ROOT / rel) if not Path(rel).is_absolute() else Path(rel)
        if not p.exists():
            # fallback for paths recorded relative to assets_raw
            p2 = RAW / rel
            if p2.exists():
                p = p2
            else:
                missing.append(rel)
                continue
        checked += 1
        got_sha = sha256_file(p)
        got_ph = phash_file(p)
        if got_sha != r["sha256"]:
            hash_mismatch.append({"id": r["id"], "field": "sha256"})
        if got_ph != r["phash"]:
            hash_mismatch.append({"id": r["id"], "field": "phash"})
        with Image.open(p) as im:
            w, h = im.size
        if (w, h) != (int(r["width"]), int(r["height"])):
            hash_mismatch.append({"id": r["id"], "field": "size", "manifest": [r["width"], r["height"]], "actual": [w, h]})

    if missing:
        errors.append(f"missing local files: {missing}")
    if hash_mismatch:
        errors.append(f"hash/size mismatches: {len(hash_mismatch)}")

    accepted = [r for r in rows if r.get("status") == "accepted"]
    lowres = [r for r in rows if r.get("status") == "rejected_lowres"]
    ref_only = [r for r in rows if r.get("status") == "reference_only"]
    dups = [r for r in rows if r.get("status") == "rejected_duplicate"]

    # uniqueness checks among accepted
    shas = [r["sha256"] for r in accepted]
    phs = [r["phash"] for r in accepted]
    exact_dups = len(shas) - len(set(shas))
    near_dups = 0
    for i in range(len(phs)):
        for j in range(i + 1, len(phs)):
            if hamming(phs[i], phs[j]) <= PHASH_THRESHOLD:
                near_dups += 1
    if exact_dups:
        errors.append(f"accepted contains {exact_dups} exact duplicates")
    if near_dups:
        errors.append(f"accepted contains {near_dups} near-duplicate pairs (pHash <= {PHASH_THRESHOLD})")

    # resolution check for accepted
    bad_res = [r["id"] for r in accepted if max(int(r["width"]), int(r["height"])) < MIN_LONG_SIDE or float(r["width"]) * int(r["height"]) / 1e6 < MIN_MP]
    if bad_res:
        errors.append(f"accepted below resolution threshold: {bad_res}")

    # azimuth sectors
    az = Counter(r.get("view_azimuth", "unknown") for r in accepted)
    sector_counts = {s: az.get(s, 0) for s in SECTORS}
    unknown_az = az.get("unknown", 0) + sum(v for k, v in az.items() if k not in SECTORS and k != "unknown")
    empty_sectors = [s for s in SECTORS if sector_counts[s] == 0]
    unknown_az_frac = (unknown_az / len(accepted)) if accepted else 0.0

    # license share among accepted counter
    lic_classes = Counter(r.get("license_class", "unknown") for r in accepted)
    ua = lic_classes.get("unknown", 0) + lic_classes.get("arr", 0)
    ua_frac = (ua / len(accepted)) if accepted else 0.0

    # acceptance criteria
    criteria = {
        "unique_accepted_ge_1000": len(accepted) >= TARGET,
        "all_8_azimuth_sectors_nonempty": len(empty_sectors) == 0,
        "unknown_azimuth_share_le_30pct": unknown_az_frac <= UNKNOWN_AZIMUTH_MAX,
        "unknown_arr_share_le_40pct": ua_frac <= UNKNOWN_ARR_MAX,
        "no_exact_duplicates": exact_dups == 0,
        "no_near_duplicates": near_dups == 0,
        "accepted_resolution_ok": len(bad_res) == 0,
        "hashes_and_files_ok": not missing and not hash_mismatch,
        "manifest_fields_complete": all(
            all(k in r for k in ("id", "sha256", "phash", "platform", "page_url", "src_url",
                                 "author", "license", "date", "date_kind", "width", "height",
                                 "view_azimuth", "distance_band", "elevation",
                                 "depicts_persons", "depicts_plate", "local_path"))
            for r in rows
        ),
    }
    ok = all(criteria.values()) and not errors

    report = {
        "target_unique": TARGET,
        "unique_accepted": len(accepted),
        "deficit_vs_target": max(0, TARGET - len(accepted)),
        "lowres_rejected": len(lowres),
        "reference_only_excluded": len(ref_only),
        "rejected_duplicates": len(dups),
        "total_manifest_rows": len(rows),
        "azimuth_sectors": sector_counts,
        "empty_azimuth_sectors": empty_sectors,
        "unknown_azimuth_share": round(unknown_az_frac, 4),
        "license_classes_accepted": dict(lic_classes),
        "unknown_arr_share": round(ua_frac, 4),
        "files_checked": checked,
        "missing_files": missing,
        "hash_mismatches": hash_mismatch,
        "criteria": criteria,
        "errors": errors,
        "PASS": ok,
    }
    print(json.dumps(report, ensure_ascii=False, indent=2))
    if "--json-out" in sys.argv:
        outp = Path(sys.argv[sys.argv.index("--json-out") + 1])
        outp.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    sys.exit(0 if ok else 2)


if __name__ == "__main__":
    main()

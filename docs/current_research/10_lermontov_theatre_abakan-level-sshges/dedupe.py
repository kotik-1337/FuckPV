"""Deduplicate collected candidates and build the Stage 1b manifest.

- exact duplicates: equal SHA-256
- near-duplicates: pHash Hamming distance <= 8 (threshold is fixed here and in report)
- minimum resolution for accepted photos: long side >= 1600 px AND >= 2.0 MP
- unknown / all-rights-reserved (reference-only) share: <= 40% of accepted counter
  (computed as u <= (2/3)*cc, since u/(cc+u) <= 0.4)

Inputs : candidates.jsonl (written by collect.py), raw files in assets_raw/
Outputs: manifest.jsonl, manifest.csv
"""
from __future__ import annotations

import csv
import hashlib
import json
from pathlib import Path

import imagehash
from PIL import Image

ROOT = Path(__file__).resolve().parent
RAW = ROOT / "assets_raw"
PHASH_THRESHOLD = 8
MIN_LONG_SIDE = 1600
MIN_MP = 2.0

FIELDS = [
    "id", "status", "reason", "sha256", "phash", "platform", "page_url", "src_url",
    "title", "author", "license", "license_url", "license_class",
    "date", "date_kind", "width", "height", "megapixels", "long_side",
    "view_azimuth", "distance_band", "elevation", "depicts_persons", "depicts_plate",
    "local_path", "bytes", "notes",
]

SECTORS = ["N", "NE", "E", "SE", "S", "SW", "W", "NW"]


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
    rows = [json.loads(line) for line in (ROOT / "candidates.jsonl").read_text(encoding="utf-8").splitlines() if line.strip()]

    # recompute hashes from local files
    for r in rows:
        rel = r["local_path"].replace("\\", "/")
        p = ROOT / rel
        if not p.exists():
            p = RAW / rel
        if not p.exists():
            p = RAW / Path(rel).name
        r["_path"] = p
        r["sha256"] = sha256_file(p)
        r["phash"] = phash_file(p)
        with Image.open(p) as im:
            im.load()
            r["width"], r["height"] = im.size
        r["megapixels"] = round(r["width"] * r["height"] / 1e6, 3)
        r["long_side"] = max(r["width"], r["height"])

    # 1. exact duplicates by SHA-256
    seen_sha: dict[str, str] = {}
    uniq = []
    for r in rows:
        if r["sha256"] in seen_sha:
            r["status"] = "rejected_duplicate"
            r["reason"] = f"exact duplicate of {seen_sha[r['sha256']]}"
            continue
        seen_sha[r["sha256"]] = r["id"]
        uniq.append(r)

    # 2. near-duplicates by pHash (Hamming <= PHASH_THRESHOLD)
    kept = []
    for r in uniq:
        dup_of = None
        for k in kept:
            if hamming(r["phash"], k["phash"]) <= PHASH_THRESHOLD:
                dup_of = k["id"]
                break
        if dup_of:
            r["status"] = "rejected_duplicate"
            r["reason"] = f"near-duplicate of {dup_of} (pHash Hamming <= {PHASH_THRESHOLD})"
        else:
            kept.append(r)

    # 3. resolution filter
    passed = []
    for r in kept:
        if r["long_side"] < MIN_LONG_SIDE or r["megapixels"] < MIN_MP:
            r["status"] = "rejected_lowres"
            r["reason"] = f"long_side={r['long_side']} px (<{MIN_LONG_SIDE}) or {r['megapixels']} MP (<{MIN_MP})"
        else:
            passed.append(r)

    # 3b. out-of-scope: known not to depict the target location
    in_scope = []
    for r in passed:
        if r["id"] == "commons_fountain_2016":
            r["status"] = "rejected_out_of_scope"
            r["reason"] = "another fountain in Abakan (~1.85 km from the theatre), not the square fountain near the theatre"
        else:
            in_scope.append(r)

    # 4. license cap: accepted = CC/PD; unknown/ARR only reference-only, at most 40% of counter
    cc = [r for r in in_scope if r.get("license_class") in ("cc", "public_domain", "pd")]
    ref = [r for r in in_scope if r.get("license_class") not in ("cc", "public_domain", "pd")]
    allowed_ref = int((2 * len(cc)) // 3)  # u/(cc+u) <= 0.4
    for r in cc:
        r["status"] = "accepted"
        r["reason"] = ""
    for i, r in enumerate(ref):
        if i < allowed_ref:
            r["status"] = "accepted"
            r["reason"] = "reference-only license within 40% cap"
        else:
            r["status"] = "reference_only"
            r["reason"] = "unknown/ARR license exceeds 40% cap (reference-only, not counted for 1b target)"

    # final order for manifest
    order = {"accepted": 0, "rejected_lowres": 1, "rejected_out_of_scope": 2, "reference_only": 3, "rejected_duplicate": 4}
    rows_sorted = sorted(rows, key=lambda r: (order.get(r.get("status", "rejected_duplicate"), 9), r["id"]))

    with (ROOT / "manifest.jsonl").open("w", encoding="utf-8") as f:
        for r in rows_sorted:
            row = {k: r.get(k, "") for k in FIELDS}
            f.write(json.dumps(row, ensure_ascii=False) + "\n")

    with (ROOT / "manifest.csv").open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=FIELDS)
        w.writeheader()
        for r in rows_sorted:
            w.writerow({k: r.get(k, "") for k in FIELDS})

    accepted = [r for r in rows if r.get("status") == "accepted"]
    print("candidates:", len(rows))
    print("accepted (counted):", len(accepted))
    print("reference_only:", sum(1 for r in rows if r.get("status") == "reference_only"))
    print("rejected_lowres:", sum(1 for r in rows if r.get("status") == "rejected_lowres"))
    print("rejected_duplicate:", sum(1 for r in rows if r.get("status") == "rejected_duplicate"))


if __name__ == "__main__":
    main()

"""Stage 1b collector for RESEARCH-10 (Lermontov Drama Theatre, Abakan).

Collects candidate photos of the location from open sources that permit access
without login, paywall, CAPTCHA bypass or robots.txt violation.
Stores raw files under assets_raw/ (git-ignored) and writes candidates.jsonl.

Usage:  python collect.py
Requires: requests, Pillow, imagehash (see report.md, section "Воспроизведение").
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import time
from datetime import datetime, timezone
from pathlib import Path

import requests
from PIL import Image
from PIL.ExifTags import TAGS

ROOT = Path(__file__).resolve().parent
RAW = ROOT / "assets_raw"
RAW.mkdir(exist_ok=True)
UA = "FuckPVResearch/1.0 (open-data research; non-commercial; contact: local project)"
S = requests.Session()
S.headers["User-Agent"] = UA

COMMONS_API = "https://commons.wikimedia.org/w/api.php"


def log(*a):
    print(*a, flush=True)


def sha256_bytes(b: bytes) -> str:
    return hashlib.sha256(b).hexdigest()


def fetch(url: str, timeout: int = 40, tries: int = 3) -> bytes | None:
    for i in range(tries):
        try:
            r = S.get(url, timeout=timeout)
            if r.status_code == 200 and r.content:
                return r.content
            log(f"  HTTP {r.status_code} {url[:120]}")
        except Exception as e:  # noqa: BLE001
            log(f"  ERR {type(e).__name__} {url[:120]}: {str(e)[:100]}")
        time.sleep(2 + 2 * i)
    return None


def commons_meta_and_url(titles: list[str]) -> dict:
    """Fetch imageinfo for Commons files (with backoff on 429)."""
    out = {}
    for i in range(0, len(titles), 20):
        params = {
            "action": "query", "format": "json", "formatversion": 2,
            "titles": "|".join(titles[i:i + 20]),
            "prop": "imageinfo",
            "iiprop": "url|size|mime|extmetadata|sha1",
        }
        for attempt in range(6):
            try:
                r = S.get(COMMONS_API, params=params, timeout=40)
                if r.status_code == 200:
                    data = r.json()
                    for p in data.get("query", {}).get("pages", []):
                        ii = (p.get("imageinfo") or [{}])[0]
                        out[p["title"]] = ii
                    break
                log(f"  commons retry {r.status_code}")
            except Exception as e:  # noqa: BLE001
                log(f"  commons err {e}")
            time.sleep(5 + 4 * attempt)
    return out


# ---------------------------------------------------------------------------
# 1. Wikimedia Commons (CC / public domain, open API)
# ---------------------------------------------------------------------------
COMMONS_THEATRE = "File:Русский республиканский драматический театр имени М. Ю. Лермонтова.jpg"
COMMONS_FOUNTAIN = "File:Музыкальный фонтан в Абакане (172847407).jpeg"

CANDIDATES: list[dict] = []


def add_candidate(**kw):
    CANDIDATES.append(kw)


def collect_commons() -> dict:
    log("== Wikimedia Commons")
    meta = commons_meta_and_url([COMMONS_THEATRE, COMMONS_FOUNTAIN])
    stats = {}
    for title, short in [(COMMONS_THEATRE, "commons_theatre_2015"), (COMMONS_FOUNTAIN, "commons_fountain_2016")]:
        ii = meta.get(title)
        if not ii:
            log("  missing metadata", title)
            stats[short] = 0
            continue
        url = ii["url"].split("?")[0]
        log("  download", short, ii.get("width"), ii.get("height"))
        blob = fetch(url)
        if not blob:
            stats[short] = 0
            continue
        ext = ".jpg"
        rel = f"commons/{short}{ext}"
        path = RAW / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(blob)
        md = ii.get("extmetadata", {})
        add_candidate(
            id=short,
            platform="wikimedia_commons",
            page_url="https://commons.wikimedia.org/wiki/" + title.replace(" ", "_"),
            src_url=url,
            title=title,
            author=re.sub(r"<[^>]+>", "", md.get("Artist", {}).get("value", ""))[:200] or "unknown",
            license=md.get("LicenseShortName", {}).get("value", "unknown"),
            license_url=md.get("LicenseUrl", {}).get("value", ""),
            license_class="cc" if md.get("LicenseShortName", {}).get("value", "").upper().startswith(("CC", "PUBLIC")) else "unknown",
            date=md.get("DateTimeOriginal", {}).get("value", "")[:40],
            date_kind="exif",
            view_azimuth="unknown",
            distance_band="mid",
            elevation="ground",
            depicts_persons=False,
            depicts_plate=False,
            local_path=rel.replace("/", os.sep),
            notes="theatre facade and square fountain at night" if short == "commons_theatre_2015" else "fountain ~1.85 km from theatre (not the square fountain) -> not a location photo",
        )
        stats[short] = 1
    return stats


# ---------------------------------------------------------------------------
# 2. VK public pages (public, no login; all rights reserved / unknown)
# ---------------------------------------------------------------------------
VK_WALL = "https://vk.ru/wall-138337102_3686"
VK_ALBUM = "https://m.vk.com/album-8942066_305718951"
VK_ALBUM_PAGE = "https://vk.com/album-8942066_305718951"


def _vk_photo_urls(html: str) -> list[str]:
    # VK serves absolute photo URLs in public pages (unescaped or \/ escaped)
    t = html.replace("\\/", "/")
    urls = re.findall(r"https?://sun\d+-?\d*\.userapi\.com/[^\s\"'<>\\]+", t)
    # strip html entities
    urls = [u.replace("&amp;", "&") for u in urls]
    return urls


def _download_vk(url: str, short: str, page_url: str, note: str):
    # remove size/as query to try original; fall back to given URL
    base = url.split("?")[0]
    blob = fetch(base)
    used = base
    if not blob:
        blob = fetch(url)
        used = url
    if not blob:
        return None
    path = RAW / "vk" / f"{short}.jpg"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(blob)
    add_candidate(
        id=short, platform="vk", page_url=page_url, src_url=used,
        title="VK public photo", author="VK user/community (not extracted; see page)",
        license="unknown/ARR (reference-only)", license_url="",
        license_class="unknown", date="", date_kind="unknown",
        view_azimuth="unknown", distance_band="mid", elevation="ground",
        depicts_persons=False, depicts_plate=False,
        local_path=str(Path("vk") / f"{short}.jpg"),
        notes=note,
    )
    return 1


def collect_vk() -> dict:
    log("== VK public pages")
    stats = {"vk_wall": 0, "vk_album": 0}
    html = fetch(VK_WALL)
    if html:
        urls = _vk_photo_urls(html.decode("utf-8", "ignore"))
        # dedupe by base URL
        uniq = []
        for u in urls:
            b = u.split("?")[0]
            if b not in [x.split("?")[0] for x in uniq]:
                uniq.append(u)
        log("  vk wall unique photo urls:", len(uniq))
        for i, u in enumerate(uniq[:20]):
            n = _download_vk(u, f"vk_wall_{i+1:02d}", VK_WALL, "public VK post about the theatre building")
            stats["vk_wall"] += n or 0
    time.sleep(2)
    html = fetch(VK_ALBUM)
    if html:
        t = html.decode("utf-8", "ignore").replace("\\/", "/")
        # m.vk.com renders photo URLs in HTML/JSON
        urls = _vk_photo_urls(t)
        uniq = []
        for u in urls:
            b = u.split("?")[0]
            if b not in [x.split("?")[0] for x in uniq]:
                uniq.append(u)
        log("  vk album unique photo urls:", len(uniq))
        for i, u in enumerate(uniq[:30]):
            n = _download_vk(u, f"vk_album_{i+1:02d}", VK_ALBUM_PAGE, "public VK album 'Театральная площадь Абакана' (13 photos)")
            stats["vk_album"] += n or 0
    return stats


# ---------------------------------------------------------------------------
# 3. Public historical/local pages (all rights reserved / unknown)
# ---------------------------------------------------------------------------
EXTRA = [
    dict(
        id="pastvu_fountain_1922422", platform="pastvu",
        page_url="https://pastvu.com/p/1922422",
        src_url="https://pastvu.com/_p/d/5/c/3/5c3etul0wet4kw8tew.jpg",
        title="Фонтан на Первомайской площади (historical photo)",
        author="PastVu user (see page)",
        license="unknown (PastVu user content)", license_class="unknown",
        date="", date_kind="unknown", view_azimuth="unknown",
        distance_band="far", elevation="ground",
        depicts_persons=True, depicts_plate=False,
        rel="history/pastvu_fountain_1922422.jpg",
        notes="historical photo of the square fountain; low resolution and old state",
    ),
    dict(
        id="russiainphoto_238268", platform="russiainphoto.ru",
        page_url="https://russiainphoto.ru/photos/238268",
        src_url="https://735606.selcdn.ru/thumbnails/photos/2019/07/08/vnemayco3di8snm7_1024.jpg",
        title="Афиша театра имени М. Ю. Лермонтова в Абакане, 1983",
        author="Павел Сухарев", license="unknown/ARR (russiainphoto.ru)", license_class="unknown",
        date="1983-07", date_kind="posted", view_azimuth="unknown",
        distance_band="close", elevation="ground",
        depicts_persons=False, depicts_plate=True,
        rel="history/russiainphoto_238268.jpg",
        notes="1983 archive photo; max available thumbnail 1024 px",
    ),
]


def collect_extra() -> dict:
    log("== PastVu / russiainphoto.ru")
    stats = {}
    for c in EXTRA:
        blob = fetch(c["src_url"])
        if not blob:
            stats[c["id"]] = 0
            continue
        path = RAW / c["rel"]
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(blob)
        d = {k: v for k, v in c.items() if k not in ("rel", "src_url")}
        add_candidate(src_url=c["src_url"], local_path=c["rel"].replace("/", os.sep), **d)
        stats[c["id"]] = 1
        time.sleep(1)
    return stats


# ---------------------------------------------------------------------------
# 4. gorod.abakan.city historical gallery (thumbnails only, rights unknown)
# ---------------------------------------------------------------------------
GOROD_PAGE = "https://gorod.abakan.city/autors_projects/fotoletopis-abakana-vladimira-azarenkova/abakan.-fontany-i-skulptury"


def collect_gorod() -> dict:
    """The page exposes only small previews (s001..s020) of scanned historical photos.
    Record them in the source log; do not add to manifest (not the modern location, low res).
    """
    log("== gorod.abakan.city (source log only)")
    html = fetch(GOROD_PAGE)
    if not html:
        return {"found": 0}
    urls = sorted(set(re.findall(r"https?://abakan\.city/gallery/assets/images/azarenkov/340/s\d+\.jpg", html.decode("utf-8", "ignore"))))
    log("  historical previews:", len(urls))
    return {"found": len(urls), "example": urls[0] if urls else ""}


def image_stats(path: Path) -> dict:
    with Image.open(path) as im:
        im.load()
        w, h = im.size
        fmt = im.format
        exif_date = None
        try:
            ex = im.getexif()
            for tag_id, val in ex.items():
                tag = TAGS.get(tag_id, tag_id)
                if tag in ("DateTimeOriginal", "DateTime", "DateTimeDigitized"):
                    exif_date = str(val)[:40]
                    break
        except Exception:  # noqa: BLE001
            pass
    return {"width": w, "height": h, "format": fmt, "exif_date": exif_date,
            "megapixels": round(w * h / 1e6, 3), "long_side": max(w, h)}


def main():
    sources = {}
    sources["wikimedia_commons"] = collect_commons()
    sources["vk"] = collect_vk()
    sources["history"] = collect_extra()
    sources["gorod_abakan_city"] = collect_gorod()

    rows = []
    for c in CANDIDATES:
        p = RAW / c["local_path"].replace("\\", "/")
        if not p.exists():
            p = Path(c["local_path"])
            if not p.is_absolute():
                p = RAW / p
        if not p.exists():
            log("MISSING", c["id"], c["local_path"])
            continue
        blob = p.read_bytes()
        st = image_stats(p)
        row = dict(c)
        row["local_path"] = str(Path("assets_raw") / Path(c["local_path"]).as_posix()).replace("\\", "/")
        row["sha256"] = sha256_bytes(blob)
        row["bytes"] = len(blob)
        row.update(st)
        row["fetched_utc"] = datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")
        rows.append(row)

    out = ROOT / "candidates.jsonl"
    with out.open("w", encoding="utf-8") as f:
        for r in rows:
            f.write(json.dumps(r, ensure_ascii=False) + "\n")
    log("candidates written:", len(rows), "->", out)
    log("sources:", json.dumps(sources, ensure_ascii=False))


if __name__ == "__main__":
    main()

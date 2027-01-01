#!/usr/bin/env python3
"""package_web_bundle.py — T-229: детерминированная упаковка браузерного WASM-бандла.

Собирает отдельный выходной каталог (по умолчанию <build-dir>/web-bundle):
  index.html            — HTML-оболочка Emscripten (mt_web.html)
  mt_web.js / mt_web.wasm — браузерная WASM-цель (ENVIRONMENT=web, FILESYSTEM=0)
  mt_web_bridge.js      — JS-мост fetch -> HEAPU8 -> _mt_web_level_submit
  levels/*/*.mtlvl      — уровни (web-вариант через tools/mtlvl_web.py, T-230)
  presets/*.json        — пресеты
  assets/ui/*           — UI-ассеты
  manifest.json         — манифест: пути/размеры/SHA-256, контракт памяти/загрузки,
                          web_levels (профиль/форматы/расширения)

Детерминизм: входы фиксированы, порядок копирования = сортировка по POSIX-пути,
никаких абсолютных путей/временных меток в манифесте, одинаковые входы дают
побайтово одинаковые файлы и manifest.json.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import shutil
import sys
from pathlib import Path

TOOLS_DIR = Path(__file__).resolve().parent.parent / "tools"


def _load_mtlvl_web():
    spec = importlib.util.spec_from_file_location("mtlvl_web", TOOLS_DIR / "mtlvl_web.py")
    if spec is None or spec.loader is None:
        raise ImportError(f"не загружается {TOOLS_DIR / 'mtlvl_web.py'}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def is_level_path(rel: str) -> bool:
    p = rel.replace("\\", "/")
    return p.startswith("levels/") and p.lower().endswith(".mtlvl")

DEFAULT_CONTRACT = {
    "format_version": 1,
    "target": "mt_web",
    "environment": "web",
    "filesystem": 0,
    "initial_memory_bytes": 67108864,
    "maximum_memory_bytes": 268435456,
    "stack_size_bytes": 1048576,
    "allow_memory_growth": True,
    "malloc": "emmalloc",
    "pthreads": False,
    "lto": False,
    "asyncify": False,
    "webgl_min_version": 1,
    "webgl_max_version": 2,
    "max_level_bytes": 67108864,
    "abi_version": 2,
    "entry_html": "index.html",
    "bridge_js": "mt_web_bridge.js",
    "input_js": "mt_web_input.js",
    "storage_js": "mt_web_storage.js",
    "audio_js": "mt_web_audio.js",
    "audio_worklet_js": "mt_web_audio_worklet.js",
    "app_js": "mt_web_app.js",
    "level_submit_symbol": "mt_web_level_submit",
    "runtime_symbol": "mt_web_runtime_init",
}

WEB_JS_FILES = (
    "mt_web_bridge.js",
    "mt_web_input.js",
    "mt_web_storage.js",
    "mt_web_audio.js",
    "mt_web_audio_worklet.js",
    "mt_web_app.js",
)


def _utf8_stdio() -> None:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def category_of(rel: str) -> str:
    p = rel.replace("\\", "/")
    low = p.lower()
    if low.startswith("levels/") or low.endswith(".mtlvl"):
        return "levels"
    if low.startswith("presets/") or low.endswith(".json"):
        return "data"
    if low.startswith("assets/"):
        return "assets"
    if low.endswith((".html", ".js", ".mjs", ".wasm", ".data")):
        return "wasm"
    return "other"


def collect_assets(source_root: Path) -> list[tuple[str, Path]]:
    """Фиксированный набор ассетов и стабильный порядок копирования."""
    entries: list[tuple[str, Path]] = []
    levels_dir = source_root / "levels"
    if levels_dir.is_dir():
        for f in sorted(levels_dir.rglob("*.mtlvl"), key=lambda x: x.as_posix()):
            if f.is_file():
                entries.append((f.relative_to(source_root).as_posix(), f))
        # T-250: метаданные/локализация уровней для списка LEVELS (без .mtlvl).
        for f in sorted(levels_dir.rglob("level.i18n.json"), key=lambda x: x.as_posix()):
            if f.is_file():
                entries.append((f.relative_to(source_root).as_posix(), f))
    presets_dir = source_root / "presets"
    if presets_dir.is_dir():
        # T-219: пресеты дрона + поставляемые control-профили (presets/control/*.json).
        for f in sorted(presets_dir.rglob("*.json"), key=lambda x: x.as_posix()):
            if f.is_file():
                entries.append((f.relative_to(source_root).as_posix(), f))
    ui_dir = source_root / "assets" / "ui"
    if ui_dir.is_dir():
        for f in sorted(ui_dir.rglob("*"), key=lambda x: x.as_posix()):
            if f.is_file():
                entries.append((f.relative_to(source_root).as_posix(), f))
    entries.sort(key=lambda pair: pair[0])
    return entries


def load_contract(path: Path | None) -> dict:
    contract = dict(DEFAULT_CONTRACT)
    if path is not None:
        data = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(data, dict):
            raise ValueError("contract JSON должен быть объектом")
        contract.update(data)
    return contract


def package_bundle(source_root: Path, build_dir: Path, out_dir: Path,
                   contract_path: Path | None = None, with_assets: bool = True,
                   level_profile: str = "safe") -> dict:
    source_root = source_root.resolve()
    build_dir = build_dir.resolve()
    out_dir = out_dir.resolve()
    if out_dir == source_root or out_dir == build_dir:
        raise ValueError("--out не должен совпадать с source-root или build-dir")
    web_dir = build_dir / "web"
    required = {
        "mt_web.html": "index.html",
        "mt_web.js": "mt_web.js",
        "mt_web.wasm": "mt_web.wasm",
    }
    for src_name in required:
        if not (web_dir / src_name).is_file():
            raise FileNotFoundError(f"нет артефакта браузерной сборки: {web_dir / src_name}")
    web_js: list[tuple[str, Path]] = []
    for js_name in WEB_JS_FILES:
        js_src = source_root / "web" / js_name
        if not js_src.is_file():
            raise FileNotFoundError(f"нет JS-файла браузерного бандла: {js_src}")
        web_js.append((js_name, js_src))

    web_mod = _load_mtlvl_web() if level_profile else None
    if level_profile and level_profile not in web_mod.PROFILES:
        raise ValueError(f"неизвестный web-профиль уровней: {level_profile}")

    if out_dir.exists():
        shutil.rmtree(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    # (dest_rel, source_path): фиксированный порядок копирования.
    plan: list[tuple[str, Path]] = []
    for src_name, dest_name in required.items():
        plan.append((dest_name, web_dir / src_name))
    plan.extend(web_js)
    if with_assets:
        plan.extend(collect_assets(source_root))
    plan.sort(key=lambda pair: pair[0])
    seen: set[str] = set()
    for dest_rel, _ in plan:
        if dest_rel in seen:
            raise ValueError(f"дублирующийся путь бандла: {dest_rel}")
        seen.add(dest_rel)

    files_meta: list[dict] = []
    cat_totals: dict[str, dict[str, int]] = {}
    level_stats = {
        "profile": level_profile,
        "levels": 0,
        "input_bytes": 0,
        "output_bytes": 0,
        "texture_formats": {},
        "lightmap_formats": {},
        "requires_extensions": set(),
        "core_webgl1": True,
    }
    for dest_rel, src in plan:
        dst = out_dir / dest_rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        if level_profile and is_level_path(dest_rel):
            raw = src.read_bytes()
            try:
                converted, rep = web_mod.convert_bytes(raw, level_profile)
            except ValueError as exc:
                raise ValueError(f"web-конвертация уровня {dest_rel}: {exc}") from exc
            dst.write_bytes(converted)
            level_stats["levels"] += 1
            level_stats["input_bytes"] += len(raw)
            level_stats["output_bytes"] += len(converted)
            for k, v in rep["output"]["texture_formats"].items():
                level_stats["texture_formats"][k] = level_stats["texture_formats"].get(k, 0) + v
            for k, v in rep["output"]["lightmap_formats"].items():
                level_stats["lightmap_formats"][k] = level_stats["lightmap_formats"].get(k, 0) + v
            level_stats["requires_extensions"].update(rep["output"]["requires_extensions"])
            if not rep["output"]["core_webgl1"]:
                level_stats["core_webgl1"] = False
        else:
            shutil.copyfile(src, dst)
        size = dst.stat().st_size
        digest = sha256_file(dst)
        cat = category_of(dest_rel)
        files_meta.append({"path": dest_rel, "size": size, "sha256": digest, "category": cat})
        c = cat_totals.setdefault(cat, {"files": 0, "bytes": 0})
        c["files"] += 1
        c["bytes"] += size

    contract = load_contract(contract_path)
    total_files = len(files_meta)
    total_bytes = sum(f["size"] for f in files_meta)
    manifest = {
        "format_version": 1,
        "bundle": "fuckpv-web",
        "entry": "index.html",
        "files": files_meta,
        "categories": {k: cat_totals[k] for k in sorted(cat_totals)},
        "totals": {"files": total_files, "bytes": total_bytes},
        "contract": contract,
        "web_levels": {
            "profile": level_profile,
            "levels": level_stats["levels"],
            "input_bytes": level_stats["input_bytes"],
            "output_bytes": level_stats["output_bytes"],
            "texture_formats": dict(sorted(level_stats["texture_formats"].items())),
            "lightmap_formats": dict(sorted(level_stats["lightmap_formats"].items())),
            "requires_extensions": sorted(level_stats["requires_extensions"]),
            "core_webgl1": level_stats["core_webgl1"],
        },
    }
    manifest_path = out_dir / "manifest.json"
    manifest_text = json.dumps(manifest, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    manifest_path.write_text(manifest_text, encoding="utf-8", newline="\n")
    return manifest


def main() -> int:
    _utf8_stdio()
    ap = argparse.ArgumentParser(description="Упаковка браузерного WASM-бандла (T-229)")
    ap.add_argument("--source-root", type=Path, default=Path(__file__).resolve().parent.parent)
    ap.add_argument("--build-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, default=None)
    ap.add_argument("--contract", type=Path, default=None)
    ap.add_argument("--web-profile", default="safe",
                    help="профиль web-конвертации уровней: safe|compact|etc1")
    ap.add_argument("--no-assets", action="store_true")
    args = ap.parse_args()
    out_dir = args.out or (args.build_dir / "web-bundle")
    try:
        manifest = package_bundle(args.source_root, args.build_dir, out_dir,
                                  args.contract, not args.no_assets,
                                  args.web_profile)
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: package_web_bundle: {exc}", file=sys.stderr)
        return 2
    print(f"package_web_bundle: OK out={out_dir} files={manifest['totals']['files']} "
          f"bytes={manifest['totals']['bytes']} entry={manifest['entry']} "
          f"levels={manifest['web_levels']['levels']} "
          f"levels_profile={manifest['web_levels']['profile']}")
    for cat in sorted(manifest["categories"]):
        c = manifest["categories"][cat]
        print(f"  {cat:8s} files={c['files']:3d} bytes={c['bytes']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

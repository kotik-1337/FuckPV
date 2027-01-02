#!/usr/bin/env python3
"""check_web_bundle.py — T-229: проверка браузерного WASM-бандла.

Проверяет:
  * манифест: схема, сортировка путей, SHA-256/размеры каждого файла, отсутствие
    лишних/недостающих файлов, отсутствие абсолютных путей и временных меток;
  * обязательные файлы: index.html, mt_web.js, mt_web.wasm, mt_web_bridge.js,
    уровни (--require-levels), пресеты, assets/ui;
  * WASM-контракт: секция Memory (initial/max = 64/256 МиБ, без shared/pthread),
    экспорты memory/malloc/free и функций загрузки .mtlvl;
  * контракт загрузки: HTML ссылается на mt_web.js и mt_web_bridge.js, нет
    необработанных {{{...}}}, JS-мост содержит fetch-обработку ошибок;
  * бюджеты C6: общий размер <= --max-mib (100 МиБ) и подбюджеты через
    scripts/size_report.py (wasm <= 12 МиБ, levels <= 96 МиБ и др.; T-013:
    levels поднят 64 -> 96 МиБ по ADR-002 D5 для третьего уровня bando_v3).

Коды: 0 — OK; 1 — нарушение; 2 — ошибка входа/окружения.
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import re
import subprocess
import sys
from pathlib import Path

MIB = 1024 * 1024
# T-013/ADR-002 D5: три уровня в профиле safe дают 79 132 964 Б (75.47 МиБ):
# race_ring 12 707 548 + bando 12 846 380 + bando_v3 53 579 036 Б; бюджет
# levels поднят 64 -> 96 МиБ при сохранении общего потолка бандла 100 МиБ.
DEFAULT_BUDGETS = "wasm=12,levels=96,assets=40,binaries=40,data=2"
TOOLS_DIR = Path(__file__).resolve().parent.parent / "tools"


def _load_mtlvl_web():
    spec = importlib.util.spec_from_file_location("mtlvl_web", TOOLS_DIR / "mtlvl_web.py")
    if spec is None or spec.loader is None:
        raise ImportError(f"не загружается {TOOLS_DIR / 'mtlvl_web.py'}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod
ABS_PATH_RE = re.compile(r"(^[A-Za-z]:[\\/]|^\\\\|^/[A-Za-z0-9_.-]+/)")
TIMESTAMP_RE = re.compile(r"\d{4}-\d{2}-\d{2}[T ]\d{2}:\d{2}")
IGNORED_MANIFEST_FILES = {"manifest.json"}

# Функции C-точки входа, которые обязаны быть доступны JS-мосту (в wasm или
# через маппинг Module["_sym"]=wasmExports[...] в сгенерированном Emscripten JS:
# Emscripten 7 минифицирует имена экспортов wasm при оптимизации).
REQUIRED_EXPORTS = (
    "malloc",
    "free",
    "mt_web_init",
    "mt_web_level_submit",
    "mt_web_level_unload",
    "mt_web_max_level_bytes",
    "mt_web_level_loaded",
    "mt_web_level_tri_count",
    "mt_web_level_vertex_count",
    "mt_web_level_content_hash",
    "mt_web_fc_abi",
    # T-231: браузерный рантайм (WebGL1/сцена/UI/ввод/storage)
    "mt_web_runtime_init",
    "mt_web_preset_submit",
    "mt_web_runtime_start",
    "mt_web_frame",
    "mt_web_asset_submit",
    "mt_web_assets_apply",
    "mt_web_get_status",
    "mt_web_last_error",
    "mt_web_request_hid",
    "mt_web_settings_load",
    "mt_web_settings_save",
    # T-250: паритет UI/ввод/WebHID-диагностика
    "mt_web_runtime_menu_start",
    "mt_web_catalog_reset",
    "mt_web_level_add",
    "mt_web_preset_add",
    "mt_web_ui_select",
    "mt_web_ui_key",
    "mt_web_ui_pointer",
    "mt_web_set_focus",
    "mt_web_get_ui_info",
    "mt_web_get_action",
    "mt_web_action_finish",
    "mt_web_get_hid_info",
    # T-259: web-аудио (as_render 48 кГц stereo, диагностика/управление)
    "mt_web_get_audio_info",
    "mt_web_audio_set_page_state",
    "mt_web_audio_sync",
    "mt_web_audio_render",
)
REQUIRED_WEB_JS = ("mt_web_bridge.js", "mt_web_input.js", "mt_web_storage.js",
                   "mt_web_audio.js", "mt_web_app.js")
REQUIRED_WORKLET_JS = "mt_web_audio_worklet.js"
NODE_ONLY_TOKENS = ("ENVIRONMENT_IS_NODE", "require('fs')", 'require("fs")',
                    "require('node:", 'require("node:', "process.versions.node")


class Checker:
    def __init__(self) -> None:
        self.checks = 0
        self.failures: list[str] = []

    def check(self, cond: bool, msg: str) -> None:
        self.checks += 1
        if not cond:
            self.failures.append(msg)
            print(f"FAIL: {msg}", file=sys.stderr)


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def read_uleb(data: bytes, pos: int) -> tuple[int, int]:
    result = 0
    shift = 0
    while True:
        if pos >= len(data):
            raise ValueError("неожиданный конец wasm при чтении LEB128")
        b = data[pos]
        pos += 1
        result |= (b & 0x7F) << shift
        if (b & 0x80) == 0:
            return result, pos
        shift += 7
        if shift > 35:
            raise ValueError("слишком длинный LEB128 в wasm")


def parse_wasm_contract(wasm: bytes) -> dict:
    """Минимальный парсер wasm: секции Memory (5) и Export (7)."""
    if len(wasm) < 8 or wasm[:4] != b"\x00asm":
        raise ValueError("не wasm-файл (нет магии \\0asm)")
    version = int.from_bytes(wasm[4:8], "little")
    if version != 1:
        raise ValueError(f"неизвестная версия wasm: {version}")
    pos = 8
    memories: list[dict] = []
    exports: set[str] = set()
    while pos < len(wasm):
        sec_id = wasm[pos]
        pos += 1
        size, pos = read_uleb(wasm, pos)
        end = pos + size
        if end > len(wasm):
            raise ValueError("секция wasm выходит за границу файла")
        if sec_id == 5:  # Memory
            count, p = read_uleb(wasm, pos)
            for _ in range(count):
                flags, p = read_uleb(wasm, p)
                initial, p = read_uleb(wasm, p)
                maximum = None
                if flags & 1:
                    maximum, p = read_uleb(wasm, p)
                memories.append({
                    "initial_pages": initial,
                    "maximum_pages": maximum,
                    "shared": bool(flags & 2),
                    "memory64": bool(flags & 4),
                    "initial_bytes": initial * 65536,
                    "maximum_bytes": (maximum * 65536) if maximum is not None else None,
                })
        elif sec_id == 7:  # Export
            count, p = read_uleb(wasm, pos)
            for _ in range(count):
                nlen, p = read_uleb(wasm, p)
                name = wasm[p:p + nlen].decode("utf-8", errors="replace")
                p += nlen
                _kind = wasm[p]
                p += 1
                _idx, p = read_uleb(wasm, p)
                exports.add(name)
        pos = end
    return {"version": version, "memories": memories, "exports": sorted(exports)}


def iter_strings(obj):
    if isinstance(obj, str):
        yield obj
    elif isinstance(obj, dict):
        for k, v in obj.items():
            if isinstance(k, str):
                yield k
            yield from iter_strings(v)
    elif isinstance(obj, list):
        for v in obj:
            yield from iter_strings(v)


def check_manifest_paths(manifest: dict, text: str, chk: Checker, forbid_paths: list[str]) -> None:
    chk.check(manifest.get("format_version") == 1, "manifest.format_version == 1")
    chk.check(manifest.get("bundle") == "fuckpv-web", "manifest.bundle == fuckpv-web")
    chk.check(manifest.get("entry") == "index.html", "manifest.entry == index.html")
    files = manifest.get("files")
    chk.check(isinstance(files, list) and len(files) > 0, "manifest.files непустой список")
    if not isinstance(files, list):
        return
    paths = [f.get("path") for f in files]
    chk.check(paths == sorted(paths), "manifest.files отсортированы по пути")
    chk.check(len(paths) == len(set(paths)), "manifest.files без дублей")
    for rel in paths:
        if not isinstance(rel, str) or not rel:
            chk.check(False, f"некорректный путь в манифесте: {rel!r}")
            continue
        chk.check("\\" not in rel, f"путь не POSIX: {rel}")
        chk.check(not rel.startswith("/") and ".." not in rel.split("/"),
                  f"путь не относительный: {rel}")
        chk.check(not ABS_PATH_RE.search(rel), f"абсолютный путь в манифесте: {rel}")
    for needle in ("users", "documents", "temp", ".git"):
        # Проверяем только строковые значения путей/метаданных, не имена файлов.
        pass
    chk.check(TIMESTAMP_RE.search(text) is None, "в манифесте нет временных меток")
    chk.check("source_root" not in manifest and "build_dir" not in manifest,
              "манифест не содержит source_root/build_dir")
    abs_hits = [s for s in iter_strings(manifest)
                if ABS_PATH_RE.search(s) or TIMESTAMP_RE.search(s)]
    chk.check(not abs_hits, f"в значениях манифеста нет абсолютных путей/времени: {abs_hits[:2]}")
    for p in forbid_paths:
        if p:
            norm = p.replace("\\", "/").rstrip("/").lower()
            chk.check(norm not in text.lower(), f"в манифесте нет пути '{p}'")


def run_check(bundle: Path, require_levels: list[str], max_mib: float,
              budgets: str, size_report: Path | None, forbid_paths: list[str],
              json_out: Path | None) -> tuple[Checker, dict]:
    chk = Checker()
    bundle = bundle.resolve()
    report: dict = {"tool": "check_web_bundle", "format_version": 1, "bundle": str(bundle)}
    manifest_path = bundle / "manifest.json"
    chk.check(manifest_path.is_file(), "manifest.json существует")
    if not manifest_path.is_file():
        return chk, report
    text = manifest_path.read_text(encoding="utf-8")
    try:
        manifest = json.loads(text)
    except json.JSONDecodeError as exc:
        chk.check(False, f"manifest.json не JSON: {exc}")
        return chk, report
    check_manifest_paths(manifest, text, chk, forbid_paths)

    files = manifest.get("files") if isinstance(manifest.get("files"), list) else []
    listed = {f.get("path"): f for f in files if isinstance(f, dict)}
    actual = {p.relative_to(bundle).as_posix() for p in bundle.rglob("*") if p.is_file()}
    actual -= IGNORED_MANIFEST_FILES
    chk.check(set(listed.keys()) == actual,
              f"состав файлов совпадает с манифестом (лишние={sorted(actual - set(listed))}, "
              f"недостающие={sorted(set(listed) - actual)})")

    for rel in sorted(listed.keys() & actual):
        meta = listed[rel]
        p = bundle / rel
        chk.check(p.stat().st_size == meta.get("size"), f"размер {rel} == manifest")
        chk.check(sha256_file(p) == meta.get("sha256"), f"SHA-256 {rel} == manifest")
        chk.check(meta.get("category") in ("wasm", "levels", "assets", "data", "other"),
                  f"категория {rel} валидна")

    required = ["index.html", "mt_web.js", "mt_web.wasm", *REQUIRED_WEB_JS,
                REQUIRED_WORKLET_JS]
    for rel in required:
        chk.check(rel in listed and (bundle / rel).is_file(), f"обязательный файл {rel}")
    for lvl in require_levels:
        matches = [p for p in listed if p.startswith("levels/") and p.endswith(f"/{lvl}.mtlvl")]
        chk.check(len(matches) == 1, f"уровень levels/{lvl}/{lvl}.mtlvl присутствует")
    chk.check(any(p.startswith("presets/") and p.endswith(".json") for p in listed),
              "пресеты presets/*.json присутствуют")
    chk.check(any(p.startswith("assets/ui/") for p in listed),
              "UI-ассеты assets/ui/* присутствуют")

    # T-230: web-совместимость уровней (TEXI/LMPI форматы, WebGL1).
    level_files = [p for p in sorted(listed) if p.startswith("levels/") and p.endswith(".mtlvl")]
    level_infos = []
    agg_tex = {}
    agg_lm = {}
    agg_ext = set()
    all_web_ok = True
    all_core = True
    try:
        web_mod = _load_mtlvl_web()
    except ImportError as exc:
        chk.check(False, f"загрузка tools/mtlvl_web.py: {exc}")
        web_mod = None
    if web_mod is not None:
        for rel in level_files:
            p = bundle / rel
            if not p.is_file():
                continue
            try:
                info = web_mod.inspect_level(p.read_bytes())
            except Exception as exc:  # noqa: BLE001 - report as check failure
                chk.check(False, f"уровень {rel} разбирается как .mtlvl: {exc}")
                all_web_ok = False
                all_core = False
                continue
            chk.check(info["web_ok"], f"уровень {rel} без desktop-only форматов: "
                      f"{info['desktop_only_formats']}")
            if not info["web_ok"]:
                all_web_ok = False
            if not info["core_webgl1"]:
                all_core = False
            for k, v in info["texture_formats"].items():
                agg_tex[k] = agg_tex.get(k, 0) + v
            for k, v in info["lightmap_formats"].items():
                agg_lm[k] = agg_lm.get(k, 0) + v
            agg_ext.update(info["requires_extensions"])
            level_infos.append({
                "path": rel,
                "file_size": info["file_size"],
                "texture_formats": info["texture_formats"],
                "lightmap_formats": info["lightmap_formats"],
                "requires_extensions": info["requires_extensions"],
                "web_ok": info["web_ok"],
                "core_webgl1": info["core_webgl1"],
            })
        chk.check(len(level_files) > 0, "в бандле есть web-уровни levels/*/*.mtlvl")
        wl = manifest.get("web_levels")
        chk.check(isinstance(wl, dict), "manifest.web_levels присутствует (T-230)")
        if isinstance(wl, dict):
            chk.check(wl.get("profile") in ("safe", "compact", "etc1"),
                      f"manifest.web_levels.profile валиден: {wl.get('profile')!r}")
            chk.check(wl.get("levels") == len(level_files),
                      "manifest.web_levels.levels совпадает с числом уровней")
            chk.check(wl.get("texture_formats") == dict(sorted(agg_tex.items())),
                      f"manifest.web_levels.texture_formats согласован: {wl.get('texture_formats')} "
                      f"!= {dict(sorted(agg_tex.items()))}")
            chk.check(wl.get("lightmap_formats") == dict(sorted(agg_lm.items())),
                      "manifest.web_levels.lightmap_formats согласован")
            chk.check(wl.get("requires_extensions") == sorted(agg_ext),
                      "manifest.web_levels.requires_extensions согласован")
            chk.check(wl.get("core_webgl1") is all_core,
                      "manifest.web_levels.core_webgl1 согласован")
            chk.check(wl.get("output_bytes") == sum(i["file_size"] for i in level_infos),
                      "manifest.web_levels.output_bytes согласован")
    report["level_web_ok"] = all_web_ok
    report["level_core_webgl1"] = all_core
    report["level_requires_extensions"] = sorted(agg_ext)
    report["levels"] = level_infos

    contract = manifest.get("contract") if isinstance(manifest.get("contract"), dict) else {}
    chk.check(contract.get("environment") == "web", "контракт: environment=web")
    chk.check(contract.get("filesystem") == 0, "контракт: filesystem=0")
    chk.check(contract.get("malloc") == "emmalloc", "контракт: malloc=emmalloc")
    chk.check(contract.get("pthreads") is False, "контракт: pthreads=false")
    chk.check(contract.get("lto") is False, "контракт: lto=false")
    chk.check(contract.get("asyncify") is False, "контракт: asyncify=false")
    chk.check(contract.get("initial_memory_bytes") == 64 * MIB,
              "контракт: initial_memory 64 МиБ")
    chk.check(contract.get("maximum_memory_bytes") == 256 * MIB,
              "контракт: maximum_memory 256 МиБ")
    chk.check(contract.get("stack_size_bytes") == 1 * MIB, "контракт: stack 1 МиБ")
    chk.check(contract.get("allow_memory_growth") is True, "контракт: growth=true")
    chk.check(contract.get("webgl_min_version") == 1, "контракт: MIN_WEBGL_VERSION=1")
    chk.check(contract.get("webgl_max_version") == 2, "контракт: MAX_WEBGL_VERSION=2")
    chk.check(contract.get("max_level_bytes") == 64 * MIB,
              "контракт: max_level_bytes 64 МиБ")
    max_level_bytes = contract.get("max_level_bytes")
    if isinstance(max_level_bytes, int) and max_level_bytes > 0:
        for li in level_infos:
            chk.check(li["file_size"] <= max_level_bytes,
                      f"уровень {li['path']} <= max_level_bytes ({li['file_size']} Б)")

    html_path = bundle / "index.html"
    if html_path.is_file():
        html = html_path.read_text(encoding="utf-8", errors="replace")
        chk.check("mt_web.js" in html, "index.html подключает mt_web.js")
        chk.check("mt_web_bridge.js" in html, "index.html подключает mt_web_bridge.js")
        for js in REQUIRED_WEB_JS:
            chk.check(js in html, f"index.html подключает {js}")
        chk.check("{{{" not in html, "index.html не содержит необработанных {{{...}}}")
        chk.check("canvas" in html, "index.html содержит canvas")
    bridge_path = bundle / "mt_web_bridge.js"
    if bridge_path.is_file():
        bridge = bridge_path.read_text(encoding="utf-8", errors="replace")
        for token in ("loadLevelFromUrl", "loadLevelFromBytes", "_mt_web_level_submit",
                      "arrayBuffer", "not-found", "too-large", "network", "corrupt"):
            chk.check(token in bridge, f"mt_web_bridge.js содержит '{token}'")
    input_path = bundle / "mt_web_input.js"
    if input_path.is_file():
        text = input_path.read_text(encoding="utf-8", errors="replace")
        for token in ("requestHid", "takeReport", "fillKeys", "getGamepads",
                      "requestDevice", "inputreport", "WebHID", "disconnect",
                      "normalizeReport", "setCanvas", "keydown", "preventDefault"):
            chk.check(token in text, f"mt_web_input.js содержит '{token}'")
    storage_path = bundle / "mt_web_storage.js"
    if storage_path.is_file():
        text = storage_path.read_text(encoding="utf-8", errors="replace")
        for token in ("localStorage", "getItem", "setItem", "readCString",
                      "writeCString", "memoryFallback"):
            chk.check(token in text, f"mt_web_storage.js содержит '{token}'")
    audio_path = bundle / "mt_web_audio.js"
    if audio_path.is_file():
        text = audio_path.read_text(encoding="utf-8", errors="replace")
        for token in ("AudioContext", "AudioWorkletNode", "createScriptProcessor",
                      "audioWorklet", "mt_web_audio_worklet.js", "_mt_web_audio_render",
                      "_mt_web_get_audio_info", "ScriptProcessor",
                      "linearRampToValueAtTime"):
            chk.check(token in text, f"mt_web_audio.js содержит '{token}'")
    worklet_path = bundle / REQUIRED_WORKLET_JS
    if worklet_path.is_file():
        text = worklet_path.read_text(encoding="utf-8", errors="replace")
        for token in ("AudioWorkletProcessor", "registerProcessor", "mt-web-audio",
                      "process(", "underruns", "postMessage"):
            chk.check(token in text, f"{REQUIRED_WORKLET_JS} содержит '{token}'")
    app_path = bundle / "mt_web_app.js"
    if app_path.is_file():
        text = app_path.read_text(encoding="utf-8", errors="replace")
        for token in ("_mt_web_runtime_init", "_mt_web_runtime_start", "_mt_web_frame",
                      "_mt_web_asset_submit", "requestAnimationFrame", "loadLevelFromUrl",
                      "_mt_web_get_status", "_mt_web_last_error",
                      "_mt_web_runtime_menu_start", "_mt_web_get_action",
                      "_mt_web_ui_key", "_mt_web_ui_pointer", "_mt_web_get_ui_info",
                      "_mt_web_get_hid_info", "_mt_web_set_focus", "manifest.json",
                      "MTWebAudio", "_mt_web_audio_set_page_state", "getAudioStatus",
                      "shutdownAudio", "mt_web_audio_worklet.js"):
            chk.check(token in text, f"mt_web_app.js содержит '{token}'")

    wasm_path = bundle / "mt_web.wasm"
    js_path = bundle / "mt_web.js"
    js_text = js_path.read_text(encoding="utf-8", errors="replace") if js_path.is_file() else ""
    if wasm_path.is_file():
        try:
            wasm_info = parse_wasm_contract(wasm_path.read_bytes())
        except ValueError as exc:
            chk.check(False, f"разбор mt_web.wasm: {exc}")
            wasm_info = {"memories": [], "exports": []}
        memories = wasm_info.get("memories", [])
        chk.check(len(memories) >= 1, "wasm содержит секцию Memory")
        if memories:
            mem = memories[0]
            chk.check(mem["initial_bytes"] == contract.get("initial_memory_bytes"),
                      f"wasm memory initial={mem['initial_bytes']} == contract")
            chk.check(mem["maximum_bytes"] == contract.get("maximum_memory_bytes"),
                      f"wasm memory maximum={mem['maximum_bytes']} == contract")
            chk.check(not mem["shared"], "wasm memory не shared (без pthread)")
            chk.check(not mem["memory64"], "wasm memory не memory64")
        exports = set(wasm_info.get("exports", []))
        chk.check(len(exports) > 0, "wasm содержит экспорты")
        exports_ok = True
        for sym in REQUIRED_EXPORTS:
            mapped = (f'Module["_{sym}"]=wasmExports[' in js_text or
                      f'Module["{sym}"]=wasmExports[' in js_text)
            present = sym in exports or ("_" + sym) in exports or mapped
            chk.check(present, f"точка входа экспортирует {sym} (wasm/Module-маппинг)")
            exports_ok = exports_ok and present
        if js_path.is_file():
            chk.check("wasmMemory=wasmExports[" in js_text or "new WebAssembly.Memory(" in js_text,
                      "mt_web.js инициализирует WebAssembly.Memory")
            chk.check('Module["HEAPU8"]' in js_text or "Module.HEAPU8" in js_text,
                      "mt_web.js экспортирует HEAPU8")
            for tok in NODE_ONLY_TOKENS:
                chk.check(tok not in js_text, f"mt_web.js не содержит Node-only '{tok}'")
            chk.check(("WebAssembly.instantiateStreaming" in js_text or
                       "WebAssembly.instantiate(" in js_text),
                      "mt_web.js загружает wasm в браузере (instantiate)")
        report["wasm_memory"] = memories[0] if memories else None
        report["wasm_exports_ok"] = exports_ok

    # Бюджеты: подбюджеты и общий размер через size_report.py (C6 < 100 МиБ).
    if size_report is not None and size_report.is_file():
        cmd = [sys.executable, str(size_report), "--root", str(bundle), "--label", "web",
               "--max-mib", str(max_mib), "--budget", budgets]
        proc = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8",
                              errors="replace")
        chk.check(proc.returncode == 0,
                  f"size_report: бюджет C6/подбюджеты (rc={proc.returncode})\n{proc.stdout}\n{proc.stderr}")
        report["size_report_stdout"] = proc.stdout
        if proc.returncode != 0:
            print(proc.stdout)
            print(proc.stderr, file=sys.stderr)
    else:
        # Встроенная проверка общего размера, если size_report не передан.
        total = sum(f["size"] for f in files)
        chk.check(total <= int(max_mib * MIB), f"общий размер {total} <= {max_mib} МиБ")

    totals = manifest.get("totals") if isinstance(manifest.get("totals"), dict) else {}
    chk.check(totals.get("files") == len(files), "manifest.totals.files согласован")
    chk.check(totals.get("bytes") == sum(f.get("size", 0) for f in files),
              "manifest.totals.bytes согласован")
    report["files"] = len(files)
    report["bytes"] = totals.get("bytes", 0)
    report["categories"] = manifest.get("categories", {})
    report["contract"] = contract
    if json_out is not None:
        json_out.parent.mkdir(parents=True, exist_ok=True)
        json_out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n",
                            encoding="utf-8")
    return chk, report


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser(description="Проверка браузерного WASM-бандла (T-229)")
    ap.add_argument("--bundle", type=Path, required=True)
    ap.add_argument("--require-levels", default="",
                    help="список id уровней через запятую (например race_ring,bando,bando_v3)")
    ap.add_argument("--max-mib", type=float, default=100.0)
    ap.add_argument("--budget", default=DEFAULT_BUDGETS)
    ap.add_argument("--size-report", type=Path, default=None)
    ap.add_argument("--forbid-path", action="append", default=[],
                    help="строка, которой не должно быть в манифесте (напр. путь source root)")
    ap.add_argument("--json-out", type=Path, default=None)
    args = ap.parse_args()

    require_levels = [x.strip() for x in args.require_levels.split(",") if x.strip()]
    size_report = args.size_report
    if size_report is None:
        default_sr = Path(__file__).resolve().parent / "size_report.py"
        if default_sr.is_file():
            size_report = default_sr
    if not args.bundle.is_dir():
        print(f"ERROR: --bundle не каталог: {args.bundle}", file=sys.stderr)
        return 2
    chk, report = run_check(args.bundle, require_levels, args.max_mib, args.budget,
                            size_report, args.forbid_path, args.json_out)
    if chk.failures:
        print(f"check_web_bundle: FAILED ({len(chk.failures)} нарушений из {chk.checks} проверок)",
              file=sys.stderr)
        return 1
    print(f"check_web_bundle: OK checks={chk.checks} files={report.get('files', 0)} "
          f"bytes={report.get('bytes', 0)} "
          f"({report.get('bytes', 0) / MIB:.2f} MiB) "
          f"levels={len(report.get('levels', []))} "
          f"core_webgl1={report.get('level_core_webgl1')} "
          f"ext={report.get('level_requires_extensions')}")
    mem = report.get("wasm_memory")
    if mem:
        print(f"  wasm memory: initial={mem['initial_bytes'] / MIB:.0f} MiB "
              f"maximum={(mem['maximum_bytes'] or 0) / MIB:.0f} MiB shared={mem['shared']}")
    cats = report.get("categories", {})
    if cats:
        print("  categories: " + ", ".join(
            f"{k}={v['bytes'] / MIB:.2f}MiB/{v['files']}f" for k, v in sorted(cats.items())))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

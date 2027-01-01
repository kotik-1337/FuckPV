#!/usr/bin/env python3
"""test_web_bundle.py — T-229: tooling-тесты упаковки/проверки браузерного бандла.

Проверяет (синтетические фикстуры, без внешних зависимостей):
  * детерминированную упаковку (два прогона -> побайтово одинаковые файлы/манифест),
    сортировку путей, SHA-256/размеры, отсутствие абсолютных путей/временных меток;
  * отказ упаковщика при отсутствии артефактов браузерной сборки;
  * проверку состава (лишний/изменённый/удалённый файл), путей и контракта памяти;
  * разбор WASM Memory/Export и отказ при неверных лимитах/экспортах;
  * бюджеты C6/подбюджеты через scripts/size_report.py;
  * реальный бандл (если передан --bundle) и реальные уровни (--require-levels).

Коды: 0 PASS; 1 FAIL; 2 ошибка входа.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import shutil
import sys
import tempfile
from pathlib import Path


class Checker:
    def __init__(self) -> None:
        self.checks = 0
        self.failures: list[str] = []

    def check(self, cond: bool, msg: str) -> None:
        self.checks += 1
        if not cond:
            self.failures.append(msg)
            print(f"FAIL: {msg}", file=sys.stderr)


def load_module(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise ImportError(f"не загружается модуль {path}")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def uleb(n: int) -> bytes:
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        if n:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def section(sec_id: int, payload: bytes) -> bytes:
    return bytes([sec_id]) + uleb(len(payload)) + payload


def make_wasm(initial_pages: int = 1024, max_pages: int = 4096,
              exports: list[str] | None = None, shared: bool = False) -> bytes:
    if exports is None:
        exports = ["memory", "malloc", "free", "mt_web_init", "mt_web_level_submit",
                   "mt_web_level_unload", "mt_web_max_level_bytes", "mt_web_level_loaded",
                   "mt_web_level_tri_count", "mt_web_level_vertex_count",
                   "mt_web_level_content_hash", "mt_web_fc_abi",
                   "mt_web_runtime_init", "mt_web_preset_submit", "mt_web_runtime_start",
                   "mt_web_frame", "mt_web_asset_submit", "mt_web_assets_apply",
                   "mt_web_get_status", "mt_web_last_error", "mt_web_request_hid",
                   "mt_web_settings_load", "mt_web_settings_save",
                   "mt_web_runtime_menu_start", "mt_web_catalog_reset", "mt_web_level_add",
                   "mt_web_preset_add", "mt_web_ui_select", "mt_web_ui_key",
                   "mt_web_ui_pointer", "mt_web_set_focus", "mt_web_get_ui_info",
                   "mt_web_get_action", "mt_web_action_finish", "mt_web_get_hid_info",
                   "mt_web_get_audio_info", "mt_web_audio_set_page_state",
                   "mt_web_audio_sync", "mt_web_audio_render"]
    flags = 1 | (2 if shared else 0)
    mem = uleb(1) + uleb(flags) + uleb(initial_pages) + uleb(max_pages)
    exp = bytearray(uleb(len(exports)))
    for i, name in enumerate(exports):
        raw = name.encode("utf-8")
        exp += uleb(len(raw)) + raw + bytes([0]) + uleb(i)
    return b"\x00asm" + (1).to_bytes(4, "little") + section(5, mem) + section(7, bytes(exp))


def make_fixture(root: Path, repo_root: Path) -> tuple[Path, Path]:
    src = root / "src"
    build = root / "build"
    (src / "web").mkdir(parents=True)
    for js in ("mt_web_bridge.js", "mt_web_input.js", "mt_web_storage.js",
               "mt_web_audio.js", "mt_web_audio_worklet.js", "mt_web_app.js"):
        shutil.copyfile(repo_root / "web" / js, src / "web" / js)
    (src / "levels" / "race_ring").mkdir(parents=True)
    (src / "levels" / "bando").mkdir(parents=True)
    (src / "levels" / "bando_v2").mkdir(parents=True)
    # T-230/T-007: валидные .mtlvl (RGBA8 + DXT1, RGB565 lightmap) -> конвертируются
    # упаковщиком в web-вариант; исходники остаются desktop-вариантами.
    sample_level = (repo_root / "tests" / "fixtures" / "rr_ref" / "synthetic_assets.mtlvl").read_bytes()
    (src / "levels" / "race_ring" / "race_ring.mtlvl").write_bytes(sample_level)
    (src / "levels" / "bando" / "bando.mtlvl").write_bytes(sample_level)
    (src / "levels" / "bando_v2" / "bando_v2.mtlvl").write_bytes(sample_level)
    (src / "levels" / "race_ring" / "level.json").write_text("{}", encoding="utf-8")
    (src / "presets").mkdir(parents=True)
    (src / "presets" / "drone_5_freestyle.json").write_text('{"name":"5"}', encoding="utf-8")
    (src / "presets" / "notes.txt").write_text("skip", encoding="utf-8")
    (src / "assets" / "ui").mkdir(parents=True)
    (src / "assets" / "ui" / "ui_font.png").write_bytes(b"\x89PNG\r\n\x1a\n" + b"0" * 16)
    (src / "assets" / "ui" / "ui_font.r8").write_bytes(b"\x11" * 32)

    web = build / "web"
    web.mkdir(parents=True)
    (web / "mt_web.html").write_text(
        '<!doctype html><html><body><canvas id="canvas"></canvas>'
        '<script src="mt_web_bridge.js"></script>'
        '<script src="mt_web_input.js"></script>'
        '<script src="mt_web_storage.js"></script>'
        '<script src="mt_web_audio.js"></script>'
        '<script src="mt_web_app.js"></script>'
        '<script src="mt_web.js"></script></body></html>', encoding="utf-8")
    js_map = "".join(
        f'Module["_{s}"]=wasmExports["{i + 10}"];'
        for i, s in enumerate([
            "malloc", "free", "mt_web_init", "mt_web_level_submit",
            "mt_web_level_unload", "mt_web_max_level_bytes", "mt_web_level_loaded",
            "mt_web_level_tri_count", "mt_web_level_vertex_count",
            "mt_web_level_content_hash", "mt_web_fc_abi",
            "mt_web_runtime_init", "mt_web_preset_submit", "mt_web_runtime_start",
            "mt_web_frame", "mt_web_asset_submit", "mt_web_assets_apply",
            "mt_web_get_status", "mt_web_last_error", "mt_web_request_hid",
            "mt_web_settings_load", "mt_web_settings_save",
            "mt_web_runtime_menu_start", "mt_web_catalog_reset", "mt_web_level_add",
            "mt_web_preset_add", "mt_web_ui_select", "mt_web_ui_key", "mt_web_ui_pointer",
            "mt_web_set_focus", "mt_web_get_ui_info", "mt_web_get_action",
            "mt_web_action_finish", "mt_web_get_hid_info",
            "mt_web_get_audio_info", "mt_web_audio_set_page_state",
            "mt_web_audio_sync", "mt_web_audio_render"]))
    (web / "mt_web.js").write_text(
        'var Module = {};var HEAPU8;Module["HEAPU8"]=HEAPU8;'
        'function assignWasmExports(wasmExports){'
        + js_map +
        'wasmMemory=wasmExports["b"];}'
        'WebAssembly.instantiateStreaming(fetch("mt_web.wasm"));\n', encoding="utf-8")
    (web / "mt_web.wasm").write_bytes(make_wasm())
    contract = build / "mt_web_contract.json"
    contract.write_text(json.dumps({
        "format_version": 1, "target": "mt_web", "environment": "web", "filesystem": 0,
        "initial_memory_bytes": 64 * 1024 * 1024,
        "maximum_memory_bytes": 256 * 1024 * 1024,
        "stack_size_bytes": 1024 * 1024, "allow_memory_growth": True, "malloc": "emmalloc",
        "pthreads": False, "lto": False, "asyncify": False,
        "webgl_min_version": 1, "webgl_max_version": 2,
        "max_level_bytes": 64 * 1024 * 1024, "abi_version": 2,
        "entry_html": "index.html", "bridge_js": "mt_web_bridge.js",
        "input_js": "mt_web_input.js", "storage_js": "mt_web_storage.js",
        "audio_js": "mt_web_audio.js", "audio_worklet_js": "mt_web_audio_worklet.js",
        "app_js": "mt_web_app.js",
        "level_submit_symbol": "mt_web_level_submit",
        "runtime_symbol": "mt_web_runtime_init",
    }, sort_keys=True), encoding="utf-8")
    return src, build


def snapshot_dir(root: Path) -> dict[str, bytes]:
    return {p.relative_to(root).as_posix(): p.read_bytes()
            for p in sorted(root.rglob("*")) if p.is_file()}


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parent.parent.parent)
    ap.add_argument("--bundle", type=Path, default=None, help="реальный бандл для проверки")
    ap.add_argument("--require-levels", default="race_ring,bando,bando_v2")
    args = ap.parse_args()
    repo_root = args.repo_root.resolve()
    scripts = repo_root / "scripts"
    package_mod = load_module("package_web_bundle", scripts / "package_web_bundle.py")
    check_mod = load_module("check_web_bundle", scripts / "check_web_bundle.py")
    size_report = scripts / "size_report.py"

    chk = Checker()
    with tempfile.TemporaryDirectory(prefix="t229_bundle_") as td:
        root = Path(td)
        src, build = make_fixture(root, repo_root)
        sample_level = (src / "levels" / "race_ring" / "race_ring.mtlvl").read_bytes()
        contract = build / "mt_web_contract.json"

        # 1. Детерминированная упаковка: два прогона -> одинаковые байты.
        out1 = root / "bundle1"
        out2 = root / "bundle2"
        m1 = package_mod.package_bundle(src, build, out1, contract, True)
        m2 = package_mod.package_bundle(src, build, out2, contract, True)
        snap1 = snapshot_dir(out1)
        snap2 = snapshot_dir(out2)
        chk.check(snap1 == snap2, "два прогона упаковки побайтово одинаковы")
        manifest_bytes = snap1.get("manifest.json", b"")
        chk.check(manifest_bytes == snap2.get("manifest.json", b""), "manifest.json детерминирован")
        manifest = json.loads(manifest_bytes.decode("utf-8"))
        chk.check(manifest["files"] == m1["files"] == m2["files"], "manifest.files одинаковы")
        paths = [f["path"] for f in manifest["files"]]
        chk.check(paths == sorted(paths), "порядок файлов отсортирован")
        chk.check("index.html" in paths and "mt_web.js" in paths and "mt_web.wasm" in paths,
                  "html/js/wasm в бандле")
        chk.check("mt_web_bridge.js" in paths, "JS-мост в бандле")
        for js in ("mt_web_input.js", "mt_web_storage.js", "mt_web_audio.js",
                   "mt_web_audio_worklet.js", "mt_web_app.js"):
            chk.check(js in paths, f"{js} в бандле")
        chk.check("levels/race_ring/race_ring.mtlvl" in paths and
                  "levels/bando/bando.mtlvl" in paths and
                  "levels/bando_v2/bando_v2.mtlvl" in paths, "все три .mtlvl в бандле")
        chk.check("levels/race_ring/level.json" not in paths, "не-.mtlvl файлы уровней не копируются")
        chk.check("presets/drone_5_freestyle.json" in paths, "пресеты .json в бандле")
        chk.check("presets/notes.txt" not in paths, "не-.json файлы пресетов не копируются")
        chk.check("assets/ui/ui_font.png" in paths and "assets/ui/ui_font.r8" in paths,
                  "UI-ассеты в бандле")
        text = manifest_bytes.decode("utf-8")
        chk.check(str(root) not in text and str(src) not in text and str(build) not in text,
                  "в манифесте нет абсолютных путей фикстуры")
        chk.check("T00:00" not in text and "2026-" not in text, "в манифесте нет временных меток")
        chk.check(manifest["contract"]["environment"] == "web" and
                  manifest["contract"]["initial_memory_bytes"] == 64 * 1024 * 1024,
                  "контракт памяти в манифесте")
        for f in manifest["files"]:
            chk.check(f["size"] == len(snap1[f["path"]]), f"размер {f['path']}")
            chk.check(len(f["sha256"]) == 64, f"sha256 {f['path']}")
        # T-230: уровни в бандле — web-вариант (без DXT1), манифест согласован.
        wl = manifest.get("web_levels")
        chk.check(isinstance(wl, dict), "manifest.web_levels присутствует")
        if isinstance(wl, dict):
            chk.check(wl.get("profile") == "safe", "web_levels.profile=safe")
            chk.check(wl.get("levels") == 3, "web_levels.levels=3")
            chk.check(wl.get("core_webgl1") is True, "web_levels.core_webgl1=true")
            chk.check(wl.get("requires_extensions") == [], "web_levels без расширений")
            chk.check(wl.get("texture_formats") == {"rgba8": 6},
                      f"web_levels.texture_formats: {wl.get('texture_formats')}")
            chk.check(wl.get("lightmap_formats") == {"rgb565": 3},
                      f"web_levels.lightmap_formats: {wl.get('lightmap_formats')}")
            chk.check(wl.get("input_bytes") == 3 * len(sample_level),
                      "web_levels.input_bytes = сумма исходных уровней")
            out_level = (out1 / "levels" / "race_ring" / "race_ring.mtlvl").read_bytes()
            chk.check(out_level != sample_level, "уровень в бандле отличается от desktop-исходника")
            chk.check(out_level[:8] == b"MTLVL\x00\x00\x00",
                      "web-уровень имеет заголовок .mtlvl")

        # 2. Упаковщик отказывает без артефакта браузерной сборки.
        (build / "web" / "mt_web.wasm").unlink()
        try:
            package_mod.package_bundle(src, build, root / "bundle_missing", contract, True)
            missing_ok = False
        except FileNotFoundError:
            missing_ok = True
        chk.check(missing_ok, "упаковщик отказывает без mt_web.wasm")
        (build / "web" / "mt_web.wasm").write_bytes(make_wasm())

        # 3. Проверка корректного бандла (с size_report и без).
        ck, rep = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 100.0,
                                      check_mod.DEFAULT_BUDGETS, size_report,
                                      [str(root), str(src)], None)
        chk.check(not ck.failures, f"корректный бандл проходит проверку: {ck.failures[:3]}")
        chk.check(rep.get("files") == len(manifest["files"]), "отчёт: число файлов")
        chk.check(rep.get("wasm_memory", {}).get("initial_bytes") == 64 * 1024 * 1024,
                  "отчёт: memory initial 64 МиБ")
        chk.check(rep.get("wasm_memory", {}).get("maximum_bytes") == 256 * 1024 * 1024,
                  "отчёт: memory maximum 256 МиБ")
        chk.check(rep.get("wasm_memory", {}).get("shared") is False, "отчёт: memory не shared")

        # 4. Изменённый файл -> проверка падает (SHA-256).
        (out1 / "mt_web.js").write_text("tampered", encoding="utf-8")
        ck_bad, _ = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 100.0,
                                        check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_bad.failures), "подмена файла обнаруживается по SHA-256")
        (out1 / "mt_web.js").write_bytes(snap1["mt_web.js"])

        # 5. Лишний файл и удалённый файл.
        (out1 / "extra.txt").write_text("x", encoding="utf-8")
        ck_extra, _ = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 100.0,
                                          check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_extra.failures), "лишний файл обнаруживается")
        (out1 / "extra.txt").unlink()
        backup = (out1 / "presets" / "drone_5_freestyle.json").read_bytes()
        (out1 / "presets" / "drone_5_freestyle.json").unlink()
        ck_missing, _ = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 100.0,
                                            check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_missing.failures), "недостающий файл обнаруживается")
        (out1 / "presets" / "drone_5_freestyle.json").write_bytes(backup)

        # 6. Бюджеты: общий гейт и подбюджет wasm.
        ck_total, _ = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 0.0001,
                                          check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_total.failures), "превышение общего бюджета ловится")
        ck_wasm, _ = check_mod.run_check(out1, ["race_ring", "bando", "bando_v2"], 100.0,
                                         "wasm=0.0001,levels=32,assets=40,data=2",
                                         size_report, [], None)
        chk.check(bool(ck_wasm.failures), "превышение подбюджета wasm ловится")

        # 7. WASM-контракт: неверные memory/экспорты/shared.
        for name, payload, desc in [
            ("mem_init", make_wasm(initial_pages=512, max_pages=4096), "неверный initial memory"),
            ("mem_max", make_wasm(initial_pages=1024, max_pages=2048), "неверный maximum memory"),
            ("shared", make_wasm(shared=True), "shared memory (pthread)"),
            ("exports", make_wasm(exports=["memory", "malloc"]), "нет экспортов загрузчика"),
        ]:
            b = root / f"bundle_{name}"
            shutil.copytree(out2, b)
            (b / "mt_web.wasm").write_bytes(payload)
            mf = json.loads((b / "manifest.json").read_text(encoding="utf-8"))
            for f in mf["files"]:
                if f["path"] == "mt_web.wasm":
                    f["size"] = len(payload)
                    f["sha256"] = check_mod.sha256_file(b / "mt_web.wasm")
            (b / "manifest.json").write_text(
                json.dumps(mf, ensure_ascii=False, indent=2, sort_keys=True) + "\n",
                encoding="utf-8")
            ck_w, _ = check_mod.run_check(b, ["race_ring", "bando", "bando_v2"], 100.0,
                                          check_mod.DEFAULT_BUDGETS, size_report, [], None)
            chk.check(bool(ck_w.failures), f"был составной тест: {desc}")

        # 8. Парсер wasm напрямую.
        info = check_mod.parse_wasm_contract(make_wasm())
        chk.check(info["memories"][0]["initial_pages"] == 1024, "парсер: initial_pages=1024")
        chk.check(info["memories"][0]["maximum_pages"] == 4096, "парсер: maximum_pages=4096")
        chk.check("mt_web_level_submit" in info["exports"], "парсер: экспорт mt_web_level_submit")
        try:
            check_mod.parse_wasm_contract(b"not wasm")
            bad_wasm_rejected = False
        except ValueError:
            bad_wasm_rejected = True
        chk.check(bad_wasm_rejected, "парсер отклоняет не-wasm")

        # 9. Абсолютный путь/временная метка в манифесте отклоняются.
        bad_bundle = root / "bundle_abspath"
        shutil.copytree(out2, bad_bundle)
        mf = json.loads((bad_bundle / "manifest.json").read_text(encoding="utf-8"))
        mf["note"] = "C:\\Users\\x\\file"
        (bad_bundle / "manifest.json").write_text(json.dumps(mf), encoding="utf-8")
        ck_abs, _ = check_mod.run_check(bad_bundle, ["race_ring", "bando", "bando_v2"], 100.0,
                                        check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_abs.failures), "абсолютный путь в манифесте ловится")
        bad_bundle2 = root / "bundle_ts"
        shutil.copytree(out2, bad_bundle2)
        mf = json.loads((bad_bundle2 / "manifest.json").read_text(encoding="utf-8"))
        mf["built"] = "2026-12-30T10:00:00Z"
        (bad_bundle2 / "manifest.json").write_text(json.dumps(mf), encoding="utf-8")
        ck_ts, _ = check_mod.run_check(bad_bundle2, ["race_ring", "bando", "bando_v2"], 100.0,
                                       check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_ts.failures), "временная метка в манифесте ловится")

        # 10. Требование конкретных уровней.
        ck_lvl, _ = check_mod.run_check(out1, ["race_ring", "missing_level"], 100.0,
                                        check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_lvl.failures), "отсутствующий требуемый уровень ловится")

        # 10a. T-230: desktop-уровень (DXT1) в бандле отклоняется проверкой.
        desk_bundle = root / "bundle_desktop_level"
        shutil.copytree(out2, desk_bundle)
        desk_lvl = desk_bundle / "levels" / "race_ring" / "race_ring.mtlvl"
        desk_lvl.write_bytes(sample_level)
        mf = json.loads((desk_bundle / "manifest.json").read_text(encoding="utf-8"))
        for f in mf["files"]:
            if f["path"] == "levels/race_ring/race_ring.mtlvl":
                f["size"] = len(sample_level)
                f["sha256"] = check_mod.sha256_file(desk_lvl)
        mf["web_levels"]["texture_formats"] = {"dxt1": 1, "rgba8": 5}
        mf["web_levels"]["core_webgl1"] = False
        (desk_bundle / "manifest.json").write_text(
            json.dumps(mf, ensure_ascii=False, indent=2, sort_keys=True) + "\n", encoding="utf-8")
        ck_desk, rep_desk = check_mod.run_check(desk_bundle, ["race_ring", "bando", "bando_v2"], 100.0,
                                                check_mod.DEFAULT_BUDGETS, size_report, [], None)
        chk.check(bool(ck_desk.failures), "desktop DXT1-уровень в бандле отклоняется")
        chk.check(rep_desk.get("level_web_ok") is False, "отчёт фиксирует level_web_ok=false")

        # 11. size_report.py сам по себе принимает синтетический бандл.
        import subprocess
        proc = subprocess.run([sys.executable, str(size_report), "--root", str(out2),
                               "--label", "web", "--max-mib", "100"],
                              capture_output=True, text=True, encoding="utf-8", errors="replace")
        chk.check(proc.returncode == 0, f"size_report на синтетическом бандле: {proc.stderr}")
        chk.check("wasm" in proc.stdout and "levels" in proc.stdout, "size_report печатает категории")

    # 12. Реальный бандл (в WASM-сборке) — если передан.
    if args.bundle is not None:
        chk.check(args.bundle.is_dir(), f"реальный бандл существует: {args.bundle}")
        if args.bundle.is_dir():
            levels = [x.strip() for x in args.require_levels.split(",") if x.strip()]
            ck_real, rep = check_mod.run_check(args.bundle, levels, 100.0,
                                               check_mod.DEFAULT_BUDGETS, size_report,
                                               [str(repo_root)], None)
            chk.check(not ck_real.failures,
                      f"реальный бандл проходит проверку: {ck_real.failures[:3]}")
            chk.check(rep.get("files", 0) >= 8, "реальный бандл содержит обязательные файлы и ассеты")
            print(f"real bundle: files={rep.get('files')} bytes={rep.get('bytes')} "
                  f"categories={rep.get('categories')}")

    if chk.failures:
        for msg in chk.failures:
            print(f"FAILED CHECK: {msg}", file=sys.stderr)
        print(f"test_web_bundle: FAILED checks={chk.checks} failures={len(chk.failures)}",
              file=sys.stderr)
        return 1
    print(f"test_web_bundle: PASS checks={chk.checks}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

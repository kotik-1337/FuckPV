#!/usr/bin/env python3
"""test_mtlvl_web.py — T-230: тесты web-форматов уровней и конвертера.

Проверяет:
  * ETC1 кодер/декодер: детерминизм, постоянный блок, PSNR на гладком градиенте;
  * конвертер .mtlvl (профили safe/compact/etc1, --textures/--lightmaps):
    форматы TEXI/LMPI, размеры мип-цепочек, пересчёт хешей, сохранность
    source_hash/level_id/остальных секций, детерминизм двух прогонов;
  * RGBA4444/RGB565 лайтмапы и ETC1-текстуры валидируются C-загрузчиком
    render_retro (--check), если передан --c-checker;
  * реалистичные уровни race_ring/bando: web-вариант safe без DXT1,
    укладывается в бюджет levels 32 МиБ и грузится C-загрузчиком;
  * .mttex-парсер компилятора принимает ETC1 (4) и отклоняет 5/6.
Коды: 0 PASS; 1 FAIL; 2 ошибка входа.
"""
from __future__ import annotations

import argparse
import importlib.util
import json
import math
import os
import shlex
import shutil
import struct
import subprocess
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


def run_tool(tool: Path, args, cwd=None):
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    return subprocess.run([sys.executable, str(tool)] + [str(a) for a in args],
                          cwd=cwd, env=env, capture_output=True, text=True,
                          encoding="utf-8", errors="replace")


def run_checker(checker: Path, path: Path):
    if checker.suffix.lower() in (".js", ".mjs"):
        node = shutil.which("node") or "node"
        cmd = [node, str(checker), "--check", str(path)]
    else:
        prefix = shlex.split(os.environ.get("MT_RUN_PREFIX", ""))
        cmd = prefix + [str(checker), "--check", str(path)]
    return subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8",
                          errors="replace")


def psnr(orig: bytes, dec: bytes) -> float:
    mse = 0.0
    for a, b in zip(orig, dec):
        d = a - b
        mse += d * d
    mse /= max(1, len(orig))
    if mse == 0.0:
        return 999.0
    return 10.0 * math.log10((255.0 * 255.0) / mse)


def test_etc1(chk: Checker) -> None:
    tools = Path(__file__).resolve().parent.parent.parent / "tools"
    if str(tools) not in sys.path:
        sys.path.insert(0, str(tools))
    from mtgen import etc1  # noqa: E402

    # Constant 4x4 block roundtrip and determinism.
    pix = [(200, 50, 30)] * 16
    b1 = etc1.encode_etc1_block(pix)
    b2 = etc1.encode_etc1_block(pix)
    chk.check(len(b1) == 8, "ETC1 block = 8 байт")
    chk.check(b1 == b2, "ETC1 блок детерминирован")
    dec = etc1.decode_etc1(b1, 4, 4)
    chk.check(max(abs(dec[i] - v) for i, v in enumerate((200, 50, 30) * 16)) <= 8,
              "ETC1 постоянный блок декодируется близко")
    # Smooth grayscale gradient 8x8.
    w = h = 8
    img = bytearray()
    for y in range(h):
        for x in range(w):
            v = (x * 12 + y * 20) & 255
            img += bytes((v, v, v))
    enc = etc1.encode_etc1(w, h, img, 3)
    chk.check(len(enc) == 4 * 8, "ETC1 8x8 = 4 блока")
    dec = etc1.decode_etc1(enc, w, h)
    p = psnr(bytes(img), bytes(dec))
    chk.check(p >= 24.0, f"ETC1 PSNR градиента >= 24 дБ (получено {p:.2f})")
    chk.check(etc1.decode_etc1(enc, w, h) == dec, "ETC1 декодер детерминирован")
    # Buffer sizing matches canonical mip chain.
    chk.check(etc1.etc1_mip_bytes(64, 64, 7) == etc1.etc1_block_bytes(64, 64) +
              sum(etc1.etc1_block_bytes(max(1, 64 >> m), max(1, 64 >> m))
                  for m in range(1, 7)),
              "ETC1 размер мип-цепи")


def test_mttex_etc1(chk: Checker, builder) -> None:
    tools = Path(__file__).resolve().parent.parent.parent / "tools"
    if str(tools) not in sys.path:
        sys.path.insert(0, str(tools))
    from mtgen import texcore  # noqa: E402

    w = h = 64
    pixels = bytearray()
    for y in range(h):
        for x in range(w):
            pixels += bytes(((x * 4) & 255, (y * 4) & 255, ((x + y) * 2) & 255))
    img = texcore.TexImage(w, h, 3, pixels, tileable=True, default_format=texcore.FORMAT_ETC1)
    blob, info = texcore.encode_mttex(img, texcore.FORMAT_ETC1)
    chk.check(info["format_name"] == "etc1" and info["format"] == 4, "texcore: .mttex ETC1 info")
    parsed = builder._parse_mttex(blob, "test_etc1.mttex")
    chk.check(parsed["format"] == 4 and parsed["width"] == 64 and parsed["height"] == 64,
              "mtlvl_build: .mttex формат 4 (ETC1) принят")
    chk.check(parsed["data_size"] == info["data_size"], "mtlvl_build: ETC1 data_size")
    # Formats 5/6 remain unsupported by the .mttex compiler path.
    bad = bytearray(blob)
    struct.pack_into("<I", bad, 16, 5)
    try:
        builder._parse_mttex(bytes(bad), "bad5.mttex")
        rejected = False
    except builder.CompileError:
        rejected = True
    chk.check(rejected, "mtlvl_build: .mttex формат 5 отклонён")


def test_fixture_part(chk: Checker, mw, builder, fixture: Path, c_checker: Path | None,
                      workdir: Path) -> None:
    data = fixture.read_bytes()
    info = mw.inspect_level(data)
    chk.check(info["web_ok"] is False and info["core_webgl1"] is False,
              "фикстура: исходный .mtlvl не web (DXT1)")
    chk.check(info["texture_formats"].get("dxt1") == 1 and
              info["texture_formats"].get("rgba8") == 1,
              "фикстура: форматы dxt1+rgba8")
    chk.check(info["lightmap_formats"].get("rgb565") == 1,
              "фикстура: лайтмап rgb565")

    # keep/keep is byte-identical to the input (desktop formats are preserved).
    same, rep_keep = mw.convert_bytes(data, "safe", textures="keep", lightmaps="keep")
    chk.check(same == data, "keep/keep сохраняет .mtlvl побайтово")
    chk.check(rep_keep["output"]["texture_formats"] == info["texture_formats"] and
              rep_keep["output"]["core_webgl1"] is False,
              "keep/keep сохраняет desktop-форматы (core_webgl1=false)")

    expected = {
        "safe": ({"rgba8": 2}, {"rgb565": 1}, True, set()),
        "compact": ({"rgba8": 1, "rgb565": 1}, {"rgba4444": 1}, True, set()),
        "etc1": ({"etc1": 1, "rgba8": 1}, {"rgba4444": 1}, False,
                 {"WEBGL_compressed_texture_etc1"}),
    }
    hdr_in, secs_in = mw.parse_sections(data)
    source_hash = hdr_in["source_hash"]
    level_id = struct.unpack_from("<I", data, 80)[0]
    other_secs = {s["tag"]: s["payload"] for s in secs_in
                  if s["tag"] not in ("TEXI", "TEXD", "LMPI", "LMPD")}
    for profile, (tex_f, lm_f, core, exts) in expected.items():
        out, rep = mw.convert_bytes(data, profile)
        out2, _ = mw.convert_bytes(data, profile)
        chk.check(out == out2, f"профиль {profile}: детерминизм байтов")
        chk.check(len(out) == rep["output_bytes"], f"профиль {profile}: output_bytes")
        chk.check(rep["output"]["texture_formats"] == tex_f,
                  f"профиль {profile}: форматы текстур {rep['output']['texture_formats']}")
        chk.check(rep["output"]["lightmap_formats"] == lm_f,
                  f"профиль {profile}: форматы лайтмапов {rep['output']['lightmap_formats']}")
        chk.check(rep["output"]["core_webgl1"] is core,
                  f"профиль {profile}: core_webgl1={core}")
        chk.check(set(rep["output"]["requires_extensions"]) == exts,
                  f"профиль {profile}: requires_extensions={sorted(exts)}")
        out_info = mw.inspect_level(out)
        chk.check(out_info["web_ok"] is True, f"профиль {profile}: выход web_ok")
        chk.check(out_info["source_hash"] == f"0x{source_hash:016x}",
                  f"профиль {profile}: source_hash сохранён")
        chk.check(struct.unpack_from("<I", out, 80)[0] == level_id,
                  f"профиль {profile}: level_id сохранён")
        _, secs_out = mw.parse_sections(out)
        other_out = {s["tag"]: s["payload"] for s in secs_out
                     if s["tag"] not in ("TEXI", "TEXD", "LMPI", "LMPD")}
        chk.check(other_out == other_secs, f"профиль {profile}: прочие секции не изменены")
        insp = builder.inspect_mtlvl(out)
        chk.check(all(insp["checks"].values()),
                  f"профиль {profile}: inspect_mtlvl checks={insp['checks']}")
        if c_checker is not None:
            p = workdir / f"fixture_{profile}.mtlvl"
            p.write_bytes(out)
            proc = run_checker(c_checker, p)
            chk.check(proc.returncode == 0,
                      f"профиль {profile}: C-загрузчик render_retro (rc={proc.returncode} {proc.stderr.strip()})")
        # check semantics: core-only rejects etc1 only.
        info_core = mw.check_bytes(out, core_only=True)
        chk.check(info_core["ok"] is core, f"профиль {profile}: check --core-only={core}")
        info_web = mw.check_bytes(out, core_only=False)
        chk.check(info_web["ok"] is True, f"профиль {profile}: check web_ok")

    # Lightmap data sanity: RGBA4444 decode is close to source RGB565.
    out_compact, _ = mw.convert_bytes(data, "compact")
    _, secs_c = mw.parse_sections(out_compact)
    sec_c = {s["tag"]: s for s in secs_c}
    lmpi = sec_c["LMPI"]["payload"]
    lmpd = sec_c["LMPD"]["payload"]
    fmt = struct.unpack_from("<I", lmpi, 12)[0]
    doff, dsz = struct.unpack_from("<QI", lmpi, 16)
    chk.check(fmt == 2 and dsz == 256 * 256 * 2, "compact: лайтмап RGBA4444 2 байта/пиксель")
    px = struct.unpack_from("<H", lmpd, doff)[0]
    r4 = (px >> 12) & 0xF
    g4 = (px >> 8) & 0xF
    b4 = (px >> 4) & 0xF
    a4 = px & 0xF
    chk.check(a4 == 15, "RGBA4444: альфа = 15")
    chk.check(r4 == 0 and g4 == 0 and b4 == 0, "RGBA4444: нулевой пиксель синтетической страницы")

    # CLI: convert/check/info, overwrite guard and bad input.
    cli_in = workdir / "cli_input.mtlvl"
    cli_out = workdir / "cli_safe.mtlvl"
    cli_etc1 = workdir / "cli_etc1.mtlvl"
    for stale in (cli_out, cli_etc1, workdir / "bad.mtlvl"):
        if stale.exists():
            stale.unlink()
    cli_in.write_bytes(data)
    proc = run_tool(Path(mw.__file__), ["convert", cli_in, "-o", cli_out])
    chk.check(proc.returncode == 0 and cli_out.is_file(), "CLI convert safe rc=0")
    proc2 = run_tool(Path(mw.__file__), ["convert", cli_in, "-o", cli_out])
    chk.check(proc2.returncode == 1 and "force" in proc2.stderr, "CLI: существующий output без --force")
    proc3 = run_tool(Path(mw.__file__), ["check", cli_out])
    chk.check(proc3.returncode == 0, "CLI check safe rc=0")
    proc4 = run_tool(Path(mw.__file__), ["convert", cli_in, "-o", workdir / "cli_etc1.mtlvl",
                                         "--profile", "etc1"])
    chk.check(proc4.returncode == 0, "CLI convert etc1 rc=0")
    proc5 = run_tool(Path(mw.__file__), ["check", workdir / "cli_etc1.mtlvl", "--core-only"])
    chk.check(proc5.returncode == 1, "CLI check --core-only для etc1 rc=1")
    proc6 = run_tool(Path(mw.__file__), ["info", cli_out, "--json"])
    try:
        parsed = json.loads(proc6.stdout)
    except json.JSONDecodeError:
        parsed = {}
    chk.check(proc6.returncode == 0 and parsed.get("web_ok") is True, "CLI info --json")
    bad = workdir / "bad.mtlvl"
    bad.write_bytes(b"not a level")
    proc7 = run_tool(Path(mw.__file__), ["check", bad])
    chk.check(proc7.returncode == 1, "CLI: повреждённый файл отклонён")


def test_real_levels(chk: Checker, mw, c_checker: Path | None, levels_dir: Path,
                     workdir: Path) -> None:
    total = 0
    for lid in ("race_ring", "bando"):
        path = levels_dir / lid / f"{lid}.mtlvl"
        if not path.is_file():
            continue
        data = path.read_bytes()
        before = mw.inspect_level(data)
        chk.check(before["web_ok"] is False, f"{lid}: исходный уровень использует DXT1")
        out, rep = mw.convert_bytes(data, "safe")
        chk.check(rep["output"]["core_webgl1"] is True, f"{lid}: safe — core WebGL1")
        info = mw.inspect_level(out)
        chk.check("dxt1" not in info["texture_formats"] and
                  "dxt5" not in info["texture_formats"],
                  f"{lid}: web-вариант без S3TC-форматов")
        chk.check(info["texture_formats"].get("r8", 0) ==
                  before["texture_formats"].get("r8", 0),
                  f"{lid}: R8-текстуры сохранены")
        chk.check(info["lightmap_formats"] == before["lightmap_formats"],
                  f"{lid}: лайтмапы сохранены (RGB565)")
        chk.check(info["texture_count"] == before["texture_count"],
                  f"{lid}: число текстур сохранено")
        total += len(out)
        if c_checker is not None:
            p = workdir / f"{lid}_web_safe.mtlvl"
            p.write_bytes(out)
            proc = run_checker(c_checker, p)
            chk.check(proc.returncode == 0,
                      f"{lid}: C-загрузчик web-варианта (rc={proc.returncode} {proc.stderr.strip()})")
    if total:
        chk.check(total <= 32 * 1024 * 1024,
                  f"web-уровни safe укладываются в бюджет levels 32 МиБ ({total} Б)")


def main() -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except (AttributeError, ValueError):
            pass
    ap = argparse.ArgumentParser()
    ap.add_argument("--tool", type=Path, required=True)
    ap.add_argument("--builder", type=Path, required=True)
    ap.add_argument("--fixture", type=Path, required=True)
    ap.add_argument("--levels-dir", type=Path, default=None)
    ap.add_argument("--c-checker", type=Path, default=None)
    ap.add_argument("--workdir", type=Path, default=None)
    args = ap.parse_args()

    mw = load_module("mtlvl_web", args.tool.resolve())
    builder = load_module("mtlvl_build_mod", args.builder.resolve())
    chk = Checker()
    test_etc1(chk)
    test_mttex_etc1(chk, builder)

    work_root = args.workdir or Path(tempfile.mkdtemp(prefix="t230_web_"))
    work_root.mkdir(parents=True, exist_ok=True)
    test_fixture_part(chk, mw, builder, args.fixture.resolve(),
                      args.c_checker.resolve() if args.c_checker else None, work_root)
    if args.levels_dir is not None and args.levels_dir.is_dir():
        test_real_levels(chk, mw,
                         args.c_checker.resolve() if args.c_checker else None,
                         args.levels_dir.resolve(), work_root)

    if chk.failures:
        print(f"test_mtlvl_web: FAILED checks={chk.checks} failures={len(chk.failures)}",
              file=sys.stderr)
        return 1
    print(f"test_mtlvl_web: PASS checks={chk.checks}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

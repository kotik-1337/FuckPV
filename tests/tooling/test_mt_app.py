#!/usr/bin/env python3
"""test_mt_app.py — ctest smoke/e2e для mt_app (T-075/T-076).

Режимы:
  --mode headless — только без окна/GL: сборка кадра, пресеты, уровни,
                    детерминизм, exit-коды ошибок, отсутствие NaN;
  --mode gl       — реальное окно SDL3/GL и скриншот (если SDL3/дисплей/GL
                    недоступны -> код 77/SKIP, если не MT_APP_REQUIRE_GL=1),
                    плюс GL-кадр сценария stage4 (UI+OSD+стики);
  --mode e2e      — headless сценарии Stage 4: меню → пресет → уровень →
                    полёт → пауза → модалка → выход, bando, настройки
                    save/load, клавиатурный ввод, калибровка/привязки, выход.

Коды: 0 PASS; 1 FAIL; 77 SKIP (только --mode gl).
"""
from __future__ import annotations

import argparse
import base64
import hashlib
import json
import os
import queue
import re
import shutil
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib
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


def run(cmd: list[str], cwd: Path, timeout: int = 180) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(
            cmd,
            cwd=str(cwd),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        return subprocess.CompletedProcess(cmd, 124, exc.stdout or "", exc.stderr or "timeout")


def extract_field(out: str, name: str) -> str | None:
    for line in out.splitlines():
        if line.startswith("mt_app: OK "):
            m = re.search(rf"\b{re.escape(name)}=([^\s]+)", line)
            if m:
                return m.group(1)
    m = re.search(rf"\b{re.escape(name)}=([^\s]+)", out)
    return m.group(1) if m else None


def parse_load_progress(out: str) -> list[tuple[int, str, int, int]]:
    """T-149: строки LOAD_PROGRESS kind=level -> (percent, stage, active, skipped)."""
    res: list[tuple[int, str, int, int]] = []
    for line in out.splitlines():
        if "mt_app: LOAD_PROGRESS " not in line:
            continue
        m = re.search(
            r"kind=level percent=(\d+) stage=([a-z]+) active=(\d)(?: skipped=(\d))?", line
        )
        if m:
            res.append((int(m.group(1)), m.group(2), int(m.group(3)), int(m.group(4) or 0)))
    return res


def validate_load_progress(chk: Checker, out: str, label: str,
                           expect_skipped: bool = False) -> None:
    """T-149: реальный прогресс загрузки — этапы по порядку, монотонный 0->100%."""
    expected = ["read", "parse", "upload", "preset", "physics", "rebind", "ready"]
    prog = parse_load_progress(out)
    chk.check("mt_app: LOAD_BEGIN kind=level" in out, f"{label}: LOAD_BEGIN missing")
    chk.check("mt_app: LOAD_DONE kind=level percent=100" in out, f"{label}: LOAD_DONE missing")
    chk.check(len(prog) >= 8, f"{label}: LOAD_PROGRESS lines={len(prog)} (want >=8)")
    if len(prog) < 8:
        return
    percents = [p[0] for p in prog]
    stages = [p[1] for p in prog]
    chk.check(percents[0] == 0 and stages[0] == "read" and prog[0][2] == 1,
              f"{label}: first progress not 0% read active ({prog[0]})")
    chk.check(percents[-1] == 100 and stages[-1] == "ready",
              f"{label}: last progress not 100% ready ({prog[-1]})")
    chk.check(all(percents[i] < percents[i + 1] for i in range(len(percents) - 1)),
              f"{label}: progress not strictly increasing {percents}")
    chk.check(len(set(percents)) >= 7 and len(set(percents)) != 1,
              f"{label}: progress constant/placeholder {percents}")
    dedup = [stages[0]]
    for sname in stages[1:]:
        if sname != dedup[-1]:
            dedup.append(sname)
    chk.check(dedup == expected,
              f"{label}: stages {dedup} != {expected}")
    chk.check(all(p[2] == 1 for p in prog), f"{label}: progress active flag lost")
    if expect_skipped:
        chk.check(any(p[3] == 1 and p[1] == "upload" for p in prog),
                  f"{label}: skipped upload stage not reported in headless")
    chk.check("RENDER_MODE scene=0 menu=1 screen=flight modal=0" in out,
              f"{label}: loading frame did not render UI-only")
    chk.check("RENDER_MODE scene=1 menu=0 screen=flight modal=0" in out,
              f"{label}: flight render did not resume after loading")
    ready_pos = out.rfind("mt_app: LOAD_PROGRESS kind=level percent=100 stage=ready")
    flight_pos = out.rfind("mt_app: FLIGHT_START")
    done_pos = out.rfind("mt_app: LOAD_DONE kind=level percent=100")
    chk.check(ready_pos >= 0 and flight_pos > ready_pos and done_pos > ready_pos,
              f"{label}: completion order wrong (ready={ready_pos} flight={flight_pos} "
              f"done={done_pos})")


def extract_float(out: str, name: str) -> float | None:
    v = extract_field(out, name)
    if v is None:
        return None
    try:
        return float(v)
    except ValueError:
        return None


def parse_png_rgb(path: Path) -> tuple[int, int, bytes]:
    data = path.read_bytes()
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("bad PNG signature")
    pos = 8
    w = h = 0
    idat = bytearray()
    while pos + 12 <= len(data):
        length = struct.unpack(">I", data[pos:pos + 4])[0]
        tag = data[pos + 4:pos + 8]
        chunk = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if tag == b"IHDR":
            w, h, depth, ctype, comp, filt, inter = struct.unpack(">IIBBBBB", chunk)
            if depth != 8 or ctype != 2 or comp != 0 or filt != 0 or inter != 0:
                raise ValueError(f"unexpected IHDR {w}x{h} depth={depth} ctype={ctype}")
        elif tag == b"IDAT":
            idat += chunk
        elif tag == b"IEND":
            break
    raw = zlib.decompress(bytes(idat))
    stride = w * 3
    if len(raw) != h * (stride + 1):
        raise ValueError("decompressed size mismatch")
    pixels = bytearray()
    prev = bytearray(stride)
    off = 0
    for _y in range(h):
        ftype = raw[off]
        off += 1
        row = bytearray(raw[off:off + stride])
        off += stride
        if ftype == 1:
            for i in range(3, stride):
                row[i] = (row[i] + row[i - 3]) & 0xFF
        elif ftype == 2:
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:
            for i in range(stride):
                left = row[i - 3] if i >= 3 else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                a = row[i - 3] if i >= 3 else 0
                b = prev[i]
                c = prev[i - 3] if i >= 3 else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                row[i] = (row[i] + pr) & 0xFF
        elif ftype != 0:
            raise ValueError(f"filter {ftype}")
        pixels += row
        prev = row
    return w, h, bytes(pixels)


def count_rgb_color(path: Path, rgb: tuple[int, int, int],
                    box: tuple[int, int, int, int] | None = None) -> int:
    w, h, pix = parse_png_rgb(path)
    x0, y0, x1, y1 = box if box else (0, 0, w, h)
    n = 0
    for y in range(max(0, y0), min(h, y1)):
        row = y * w * 3
        for x in range(max(0, x0), min(w, x1)):
            i = row + x * 3
            if (pix[i], pix[i + 1], pix[i + 2]) == rgb:
                n += 1
    return n


def color_bbox(pix: bytes, w: int, h: int, rgb: tuple[int, int, int],
               box: tuple[int, int, int, int], tol: int = 12) -> tuple[int, int, int, int, int]:
    """Bounding box (inclusive pixel indices) of pixels near rgb inside box."""
    x0, y0, x1, y1 = box
    minx = w
    miny = h
    maxx = -1
    maxy = -1
    n = 0
    tr, tg, tb = rgb
    for y in range(max(0, y0), min(h, y1)):
        row = y * w * 3
        for x in range(max(0, x0), min(w, x1)):
            i = row + x * 3
            if (abs(pix[i] - tr) <= tol and abs(pix[i + 1] - tg) <= tol and
                    abs(pix[i + 2] - tb) <= tol):
                n += 1
                if x < minx:
                    minx = x
                if y < miny:
                    miny = y
                if x > maxx:
                    maxx = x
                if y > maxy:
                    maxy = y
    return minx, miny, maxx, maxy, n


def stickbox_even_len(v: float) -> int:
    k = int(v * 0.5 + 0.5)
    if k < 1:
        k = 1
    return k * 2


def check_png(path: Path) -> tuple[bool, int, int, int]:
    try:
        data = path.read_bytes()
    except OSError:
        return False, 0, 0, 0
    if len(data) < 33 or data[:8] != b"\x89PNG\r\n\x1a\n":
        return False, 0, 0, len(data)
    if data[12:16] != b"IHDR":
        return False, 0, 0, len(data)
    w, h = struct.unpack(">II", data[16:24])
    return True, w, h, len(data)


def run_headless(chk: Checker, args: argparse.Namespace, work: Path) -> int:
    app = str(Path(args.app))
    level = str(Path(args.level))
    level_bando = str(Path(args.level_bando))
    presets = Path(args.presets_dir)
    preset5 = str(presets / "drone_5_freestyle.json")
    preset3 = str(presets / "drone_3_cinewhoop.json")
    preset7 = str(presets / "drone_7_longrange.json")
    work.mkdir(parents=True, exist_ok=True)
    for stale in ("settings_ui.json", "settings_graphics.json", "settings_audio.json",
                  "settings_esc.json", "settings_hid.json"):
        if (work / stale).exists():
            (work / stale).unlink()

    # T-244: --version печатает версию и полный commit сборки без окна/GL/SDL.
    rv = run([app, "--version"], work, timeout=30)
    chk.check(rv.returncode == 0, f"T-244: --version rc={rv.returncode}: {rv.stderr.strip()}")
    ver_line = next((ln for ln in rv.stdout.splitlines()
                     if ln.startswith("mt_app: VERSION ")), "")
    chk.check(bool(ver_line), f"T-244: --version output missing VERSION line: {rv.stdout!r}")
    m_ver = re.match(r"^mt_app: VERSION app=(\S+) commit=(\S+)$", ver_line.strip())
    chk.check(m_ver is not None, f"T-244: --version format: {ver_line!r}")
    if m_ver:
        chk.check(m_ver.group(1) not in ("", "unknown"),
                  f"T-244: --version app={m_ver.group(1)!r}")
        chk.check(m_ver.group(2) not in ("", "unknown"),
                  f"T-244: --version commit={m_ver.group(2)!r}")

    # 1) Базовый headless smoke: 5" + race_ring.
    r = run([app, "--headless", "--frames", "60", "--width", "640", "--height", "360",
             "--level", level, "--preset", preset5], work)
    chk.check(r.returncode == 0, f"headless basic rc={r.returncode}: {r.stderr.strip()}")
    chk.check("mt_app: OK" in r.stdout, "headless basic: missing 'mt_app: OK'")
    chk.check("mode=headless" in r.stdout, "headless basic: missing mode=headless")
    chk.check("frames=60" in r.stdout, "headless basic: missing frames=60")
    chk.check("nan=0" in r.stdout, "headless basic: nan != 0")
    chk.check("osd_font_rev=" in r.stdout, "headless basic: OSD font_rev not reported")
    # T-148: дефолтный запуск остаётся в меню MAIN — полётный тик/управление и
    # рендер сцены отключены, UI работает.
    chk.check(extract_field(r.stdout, "ticks") == "0",
              f"headless basic: ticks={extract_field(r.stdout, 'ticks')} in menu")
    chk.check(extract_field(r.stdout, "flight_ticks") == "0" and
              extract_field(r.stdout, "hid_ticks") == "0",
              "headless basic: flight/hid ticks in MAIN menu")
    chk.check(extract_field(r.stdout, "scene_frames") == "0" and
              extract_field(r.stdout, "frame_scene") == "0" and
              extract_field(r.stdout, "menu_frames") == "60",
              f"headless basic: scene_frames={extract_field(r.stdout, 'scene_frames')} "
              f"menu_frames={extract_field(r.stdout, 'menu_frames')} "
              f"frame_scene={extract_field(r.stdout, 'frame_scene')}")
    chk.check((_num(r.stdout, "menu_skip_ticks") or 0) > 0,
              "headless basic: menu_skip_ticks not counted")
    chk.check("RENDER_MODE scene=0 menu=1 screen=main modal=0" in r.stdout and
              "RENDER_MODE scene=1" not in r.stdout,
              "headless basic: menu render mode log missing")
    basic_out = r.stdout
    chk.check(extract_field(basic_out, "cp_hash") is not None, "headless basic: no cp_hash")
    chk.check(extract_field(basic_out, "fc_hash") is not None, "headless basic: no fc_hash")
    # T-003-esc_simulation_bluejay: bidir DShot telemetry + RPM filter включены
    # в игровом app по умолчанию (RPM/Err/Temp в Betaflight Configurator).
    chk.check(extract_field(basic_out, "fc_dshot_telemetry") == "1" and
              extract_field(basic_out, "fc_rpm_filter") == "1",
              f"T-003 headless: FC dshot flags "
              f"dshot={extract_field(basic_out, 'fc_dshot_telemetry')} "
              f"rpm_filter={extract_field(basic_out, 'fc_rpm_filter')}")
    chk.check(extract_field(basic_out, "fc_pole_pairs") == "7",
              f"T-003 headless: pole pairs 5in = "
              f"{extract_field(basic_out, 'fc_pole_pairs')}")
    # T-206: динамические списки из levels/ и presets/ + локализация уровней.
    chk.check("mt_app: PRESETS dir=" in basic_out and
              "count=6 skipped=0" in basic_out,
              "T-206 headless: dynamic presets scan (6 valid) missing")
    chk.check("PRESET_META index=0 id=drone_3_cinewhoop" in basic_out and
              "PRESET_META index=1 id=drone_5_freestyle" in basic_out and
              "PRESET_META index=2 id=drone_7_longrange" in basic_out and
              "PRESET_META index=3 id=drone_5_racing" in basic_out and
              "PRESET_META index=4 id=drone_7_racing" in basic_out and
              "PRESET_META index=5 id=drone_tinywhoop_75" in basic_out,
              "T-206 headless: dynamic preset metadata/order missing")
    chk.check("PRESET_META index=5 id=drone_tinywhoop_75" in basic_out and
              "auw=39" in next((ln for ln in basic_out.splitlines()
                                if "id=drone_tinywhoop_75" in ln), ""),
              "T-007 headless: tinywhoop preset meta AUW 39 g missing")
    chk.check("mt_app: LEVELS dir=" in basic_out and
              "count=2 skipped=0" in basic_out,
              "T-206 headless: levels scan count changed")
    chk.check("LEVEL_I18N index=0 id=race_ring" in basic_out and
              "name_ru=Гоночное кольцо" in basic_out and
              "name_en=Race Ring" in basic_out and
              "LEVEL_I18N index=1 id=bando" in basic_out and
              "name_ru=Бандо: Цех 9" in basic_out,
              "T-206 headless: RU/EN level metadata not loaded")
    # T-086: спавн на земле (не в воздухе), без падений/респавнов; OSD реальный.
    chk.check(extract_field(basic_out, "respawns") == "0",
              f"headless basic: respawns={extract_field(basic_out, 'respawns')}")
    chk.check(extract_field(basic_out, "crashes") == "0",
              f"headless basic: crashes={extract_field(basic_out, 'crashes')}")
    chk.check(extract_field(basic_out, "flight_starts") == "0",
              "headless basic: unexpected flight start")
    chk.check("SPAWN " in basic_out and "grounded=1" in basic_out,
              "headless basic: no grounded SPAWN log")
    spawn_y = extract_float(basic_out, "spawn_y")
    pos_y = extract_float(basic_out, "pos_y")
    chk.check(spawn_y is not None and abs(spawn_y - 0.085) < 0.005,
              f"headless basic: spawn_y={spawn_y} (want grounded ~0.085)")
    chk.check(pos_y is not None and abs(pos_y - 0.085) < 0.03,
              f"headless basic: pos_y={pos_y} (want resting ~0.085, not in air)")
    # T-148: в меню OSD/сцена не рендерятся и FC не тикает.
    chk.check(extract_field(basic_out, "osd") == "0" and
              extract_field(basic_out, "osd_frames") == "0" and
              extract_field(basic_out, "osd_cells") == "0",
              f"headless basic: menu OSD rendered "
              f"(osd={extract_field(basic_out, 'osd')} "
              f"osd_frames={extract_field(basic_out, 'osd_frames')} "
              f"osd_cells={extract_field(basic_out, 'osd_cells')})")
    chk.check("ui_screen=main" in basic_out, "headless basic: not on MAIN")
    # T-096 (HR-002-2c, Q3): вариант C — постоянный SNR по умолчанию.
    chk.check(extract_field(basic_out, "snr_fixed") == "1",
              "headless basic: snr_fixed != 1 (variant C off)")
    chk.check(extract_field(basic_out, "snr_db") == "40.00" and
              extract_field(basic_out, "snr_set_db") == "40.00",
              f"headless basic: snr_db={extract_field(basic_out, 'snr_db')} "
              f"snr_set_db={extract_field(basic_out, 'snr_set_db')} (want 40.00)")
    chk.check(_num(basic_out, "snr_manual") == 0,
              f"headless basic: snr_manual={extract_field(basic_out, 'snr_manual')}")
    # T-159: дефолтная камера FOV 110° / tilt 30° применяется к рендер-камере.
    chk.check("CAMERA_APPLY fov=110 tilt=30" in basic_out and
              extract_field(basic_out, "gfx_camera_fov") == "110" and
              extract_field(basic_out, "gfx_camera_tilt") == "30",
              f"headless basic: camera defaults wrong "
              f"(fov={extract_field(basic_out, 'gfx_camera_fov')} "
              f"tilt={extract_field(basic_out, 'gfx_camera_tilt')})")
    # T-117/T-114: окно/масштаб независимы от пресетов; дефолт Performance — 25 %.
    chk.check(extract_field(basic_out, "window_mode") == "window" and
              extract_field(basic_out, "internal_scale_pct") == "25",
              f"headless basic: window_mode={extract_field(basic_out, 'window_mode')} "
              f"internal_scale_pct={extract_field(basic_out, 'internal_scale_pct')} "
              "(want window/25)")
    # T-116/T-114: visibility prep дефолта Performance = contrast_presharp 1.5/1.0.
    chk.check(extract_field(basic_out, "visibility") == "contrast_presharp" and
              extract_field(basic_out, "visibility_strength") == "1.500",
              f"headless basic: visibility={extract_field(basic_out, 'visibility')} "
              f"visibility_strength={extract_field(basic_out, 'visibility_strength')} "
              "(want contrast_presharp/1.500)")
    chk.check(extract_field(basic_out, "visibility_contrast_strength") == "1.500" and
              extract_field(basic_out, "visibility_presharp_strength") == "1.000",
              "headless basic: visibility default strengths not 1.5/1.0")
    # T-098: VTX из пресета 5" (27 dBm) доходит до video_link; bf PID читается.
    chk.check(extract_field(basic_out, "vtx_preset_dbm") == "27.0" and
              extract_field(basic_out, "vtx_power_dbm") == "27.0",
              f"headless basic: vtx power={extract_field(basic_out, 'vtx_power_dbm')} "
              f"preset={extract_field(basic_out, 'vtx_preset_dbm')} (want 27.0/27.0)")
    chk.check(extract_field(basic_out, "gfx_quality") == "2" and
              extract_field(basic_out, "gfx_vsync") == "1" and
              extract_field(basic_out, "gfx_hud") == "1" and
              extract_field(basic_out, "gfx_osd") == "1" and
              extract_field(basic_out, "gfx_osd_mode") == "1" and
              extract_field(basic_out, "gfx_fps") == "0" and
              extract_field(basic_out, "gfx_res") == "1280x720" and
              extract_field(basic_out, "gfx_preset") == "performance" and
              extract_field(basic_out, "gfx_base") == "performance" and
              extract_field(basic_out, "gfx_custom") == "0" and
              extract_field(basic_out, "gfx_scale") == "25" and
              extract_field(basic_out, "gfx_passes") == "1" and
              extract_field(basic_out, "gfx_effects") == "64" and
              extract_field(basic_out, "gfx_visibility") == "contrast_presharp" and
              extract_field(basic_out, "gfx_scanlines") == "0" and
              extract_field(basic_out, "gfx_crt") == "0",
              "headless basic: default gfx summary fields wrong")
    chk.check(extract_field(basic_out, "bf_pid_valid") == "1" and
              "36/56/50" in (extract_field(basic_out, "bf_pid") or ""),
              f"headless basic: bf_pid_valid={extract_field(basic_out, 'bf_pid_valid')} "
              f"bf_pid={extract_field(basic_out, 'bf_pid')} (want BF PID round4 5F)")
    # T-258: headless-звук — синтезатор инициализирован, вывод null-sink (без SDL
    # устройства), в меню приглушён, без событий/рендера и без ошибок.
    chk.check("AUDIO_INIT ok=1" in basic_out and
              "AUDIO_DEVICE state=null headless=1" in basic_out and
              "AUDIO_INIT ok=0" not in basic_out,
              "T-258 headless: AUDIO_INIT/AUDIO_DEVICE null missing")
    chk.check(extract_field(basic_out, "audio_device") == "null" and
              extract_field(basic_out, "audio_synth") == "1" and
              extract_field(basic_out, "audio_blocks") == "0" and
              extract_field(basic_out, "audio_muted") == "1" and
              extract_field(basic_out, "audio_startups") == "0" and
              extract_field(basic_out, "audio_oversampling") == "0" and
              extract_field(basic_out, "audio_os_factor") == "0",
              f"T-258 headless: audio summary wrong "
              f"(device={extract_field(basic_out, 'audio_device')} "
              f"synth={extract_field(basic_out, 'audio_synth')} "
              f"blocks={extract_field(basic_out, 'audio_blocks')} "
              f"muted={extract_field(basic_out, 'audio_muted')})")
    chk.check("AUDIO_DESC prop_dia=0.12954 prop_pitch=0.11684 blades=3 pole_pairs=7 pwm_khz=24 "
              "beep_fw=2" in basic_out,
              "T-258 headless: 5\" AUDIO_DESC (prop/pitch/pwm/beep) missing")
    chk.check("AUDIO_MUTE muted=1 reason=menu" in basic_out and
              "AUDIO_EVENT" not in basic_out,
              "T-258 headless: menu must be muted without events")
    chk.check("AUDIO_SHUTDOWN" in basic_out, "T-258 headless: AUDIO_SHUTDOWN missing")

    # T-093: профиль главного цикла headless — без периодических фризов.
    rp = run([app, "--headless", "--frames", "600", "--width", "640", "--height", "360",
              "--level", level, "--preset", preset5, "--no-save", "--profile"], work)
    chk.check(rp.returncode == 0, f"headless profile rc={rp.returncode}: {rp.stderr.strip()}")
    chk.check("mt_app: PROFILE frames=600 " in rp.stdout,
              "headless profile: missing PROFILE summary")
    chk.check(_num(rp.stdout, "stalls_250ms") == 0,
              f"headless profile: stalls_250ms={extract_field(rp.stdout, 'stalls_250ms')}")
    chk.check((_num(rp.stdout, "stalls_100ms") or 0) <= 1,
              f"headless profile: stalls_100ms={extract_field(rp.stdout, 'stalls_100ms')}")
    chk.check("PROFILE frames=600 " in rp.stdout and
              "window_mode=window internal_scale_pct=25" in rp.stdout,
              "headless profile: window_mode/internal_scale_pct missing")
    chk.check(" p99_ms=" in rp.stdout and " min_ms=" in rp.stdout,
              "headless profile: p99_ms/min_ms missing (T-137)")
    chk.check("visibility=contrast_presharp visibility_strength=1.500" in rp.stdout,
              "headless profile: visibility defaults missing")

    # T-117: CLI --window-mode / --internal-scale (синонимы, границы 25..200,
    # отражение в сводке и --profile; окно/разрешение не привязаны к пресетам).
    rw = run([app, "--headless", "--frames", "8", "--width", "640", "--height", "360",
              "--level", level, "--preset", preset5, "--no-save", "--profile",
              "--window-mode", "borderless", "--internal-scale", "30"], work)
    chk.check(rw.returncode == 0, f"headless window-mode rc={rw.returncode}: {rw.stderr.strip()}")
    chk.check("mode=headless" in rw.stdout and
              extract_field(rw.stdout, "window_mode") == "borderless" and
              extract_field(rw.stdout, "internal_scale_pct") == "30",
              f"headless window-mode: mode={extract_field(rw.stdout, 'mode')} "
              f"window_mode={extract_field(rw.stdout, 'window_mode')} "
              f"internal_scale_pct={extract_field(rw.stdout, 'internal_scale_pct')}")
    chk.check("window_mode=borderless internal_scale_pct=30" in rw.stdout,
              "headless window-mode: PROFILE lacks window_mode/internal_scale_pct")
    chk.check(extract_field(rw.stdout, "width") == "640" and
              extract_field(rw.stdout, "height") == "360",
              "headless window-mode: --width/--height changed by window mode")
    rf = run([app, "--headless", "--frames", "5", "--width", "640", "--height", "360",
              "--level", level, "--preset", preset5, "--no-save",
              "--window-mode", "full", "--internal-scale", "125"], work)
    chk.check(rf.returncode == 0, f"headless fullscreen/125 rc={rf.returncode}: {rf.stderr.strip()}")
    chk.check(extract_field(rf.stdout, "window_mode") == "fullscreen" and
              extract_field(rf.stdout, "internal_scale_pct") == "125",
              f"headless fullscreen/125: window_mode={extract_field(rf.stdout, 'window_mode')} "
              f"internal_scale_pct={extract_field(rf.stdout, 'internal_scale_pct')}")
    rwd = run([app, "--headless", "--frames", "3", "--width", "640", "--height", "360",
               "--level", level, "--preset", preset5, "--no-save",
               "--window-mode", "windowed", "--internal-scale", "25"], work)
    chk.check(rwd.returncode == 0 and
              extract_field(rwd.stdout, "window_mode") == "window" and
              extract_field(rwd.stdout, "internal_scale_pct") == "25",
              f"headless windowed/25: rc={rwd.returncode} "
              f"window_mode={extract_field(rwd.stdout, 'window_mode')} "
              f"internal_scale_pct={extract_field(rwd.stdout, 'internal_scale_pct')}")

    # T-116: CLI --visibility / --visibility-strength (+ раздельные силы) вместе с
    # --window-mode/--internal-scale; поведение по умолчанию не меняется.
    rv = run([app, "--headless", "--frames", "5", "--width", "640", "--height", "360",
              "--level", level, "--preset", preset5, "--no-save", "--profile",
              "--window-mode", "borderless", "--internal-scale", "30",
              "--visibility", "contrast_presharp"], work)
    chk.check(rv.returncode == 0, f"headless visibility combo rc={rv.returncode}: {rv.stderr.strip()}")
    chk.check(extract_field(rv.stdout, "visibility") == "contrast_presharp" and
              extract_field(rv.stdout, "visibility_strength") == "1.500" and
              extract_field(rv.stdout, "visibility_contrast_strength") == "1.500" and
              extract_field(rv.stdout, "visibility_presharp_strength") == "1.000",
              f"headless visibility combo summary: visibility={extract_field(rv.stdout, 'visibility')} "
              f"strength={extract_field(rv.stdout, 'visibility_strength')} "
              f"contrast={extract_field(rv.stdout, 'visibility_contrast_strength')} "
              f"presharp={extract_field(rv.stdout, 'visibility_presharp_strength')}")
    chk.check("window_mode=borderless internal_scale_pct=30 visibility=contrast_presharp "
              "visibility_strength=1.500" in rv.stdout,
              "headless visibility combo: PROFILE fields missing")
    chk.check(extract_field(rv.stdout, "width") == "640" and
              extract_field(rv.stdout, "height") == "360",
              "headless visibility combo: width/height changed")

    rvc = run([app, "--headless", "--frames", "4", "--width", "640", "--height", "360",
               "--level", level, "--preset", preset5, "--no-save",
               "--internal-scale", "25", "--visibility", "contrast",
               "--visibility-strength", "1.2"], work)
    chk.check(rvc.returncode == 0, f"headless visibility contrast rc={rvc.returncode}: {rvc.stderr.strip()}")
    chk.check(extract_field(rvc.stdout, "visibility") == "contrast" and
              extract_field(rvc.stdout, "visibility_strength") == "1.200" and
              extract_field(rvc.stdout, "visibility_contrast_strength") == "1.200" and
              extract_field(rvc.stdout, "visibility_presharp_strength") == "1.000",
              f"headless visibility contrast strength wrong: "
              f"{extract_field(rvc.stdout, 'visibility_strength')}/"
              f"{extract_field(rvc.stdout, 'visibility_contrast_strength')}/"
              f"{extract_field(rvc.stdout, 'visibility_presharp_strength')}")

    rvp = run([app, "--headless", "--frames", "4", "--width", "640", "--height", "360",
               "--level", level, "--preset", preset5, "--no-save",
               "--internal-scale", "40", "--visibility", "presharp",
               "--visibility-presharp-strength", "0.75",
               "--visibility-contrast-strength", "0.5"], work)
    chk.check(rvp.returncode == 0, f"headless visibility presharp rc={rvp.returncode}: {rvp.stderr.strip()}")
    chk.check(extract_field(rvp.stdout, "visibility") == "presharp" and
              extract_field(rvp.stdout, "visibility_strength") == "0.750" and
              extract_field(rvp.stdout, "visibility_contrast_strength") == "0.500" and
              extract_field(rvp.stdout, "visibility_presharp_strength") == "0.750",
              f"headless visibility presharp strengths wrong: "
              f"{extract_field(rvp.stdout, 'visibility_strength')}/"
              f"{extract_field(rvp.stdout, 'visibility_contrast_strength')}/"
              f"{extract_field(rvp.stdout, 'visibility_presharp_strength')}")

    rvo = run([app, "--headless", "--frames", "3", "--width", "640", "--height", "360",
               "--level", level, "--preset", preset5, "--no-save",
               "--visibility", "off", "--visibility-strength", "2.0"], work)
    chk.check(rvo.returncode == 0 and
              extract_field(rvo.stdout, "visibility") == "off" and
              extract_field(rvo.stdout, "visibility_strength") == "0.000",
              f"headless visibility off rc={rvo.returncode} "
              f"visibility={extract_field(rvo.stdout, 'visibility')} "
              f"strength={extract_field(rvo.stdout, 'visibility_strength')}")

    # 2) Детерминизм: повторный прогон даёт те же хеши/тики.
    r2 = run([app, "--smoke", "--frames", "60", "--width", "640", "--height", "360",
              "--level", level, "--preset", preset5], work)
    chk.check(r2.returncode == 0, f"headless determinism rc={r2.returncode}: {r2.stderr.strip()}")
    for field in ("cp_hash", "fc_hash", "ticks", "frames"):
        chk.check(extract_field(basic_out, field) == extract_field(r2.stdout, field),
                  f"determinism: {field} differs between runs")

    # 3) Пресеты 3"/5"/7" и уровень bando: спавн на земле для всех, OSD есть.
    for label, preset, lvl, rest_y in (
        ("3in", preset3, level, 0.055),
        ("7in", preset7, level, 0.110),
        ("bando", preset5, level_bando, 0.085),
    ):
        rr = run([app, "--headless", "--frames", "60", "--width", "320", "--height", "180",
                  "--level", lvl, "--preset", preset], work)
        chk.check(rr.returncode == 0, f"headless {label} rc={rr.returncode}: {rr.stderr.strip()}")
        chk.check("mt_app: OK" in rr.stdout and "nan=0" in rr.stdout,
                  f"headless {label}: bad summary")
        chk.check(extract_field(rr.stdout, "respawns") == "0" and
                  extract_field(rr.stdout, "crashes") == "0",
                  f"headless {label}: respawn/crash on ground")
        sy = extract_float(rr.stdout, "spawn_y")
        py = extract_float(rr.stdout, "pos_y")
        chk.check(sy is not None and abs(sy - rest_y) < 0.005,
                  f"headless {label}: spawn_y={sy} want ~{rest_y}")
        chk.check(py is not None and abs(py - rest_y) < 0.03,
                  f"headless {label}: pos_y={py} want resting ~{rest_y}")
        # T-148: запуск без сценария остаётся в MAIN (меню) — сцена/тик/OSD off.
        chk.check(extract_field(rr.stdout, "ticks") == "0" and
                  extract_field(rr.stdout, "flight_ticks") == "0" and
                  extract_field(rr.stdout, "scene_frames") == "0" and
                  extract_field(rr.stdout, "menu_frames") == "60" and
                  extract_field(rr.stdout, "frame_scene") == "0",
                  f"headless {label}: menu must not tick/render scene "
                  f"(ticks={extract_field(rr.stdout, 'ticks')} "
                  f"scene_frames={extract_field(rr.stdout, 'scene_frames')})")

    # 4) Ошибки аргументов/ввода/IO.
    bad_level = work / "bad_level.mtlvl"
    bad_level.write_bytes(b"not a mtlvl file")
    bad_preset = work / "bad_preset.json"
    bad_preset.write_text("{}", encoding="utf-8")
    missing = work / "missing.file"
    existing_png = work / "existing.png"
    existing_png.write_bytes(b"old")

    cases = [
        ("unknown arg", [app, "--headless", "--bogus"], 1),
        ("throttle-us out of range", [app, "--headless", "--frames", "1",
                                      "--throttle-us", "999",
                                      "--level", level, "--preset", preset5], 1),
        ("missing level", [app, "--headless", "--level", str(missing)], 3),
        ("bad level", [app, "--headless", "--level", str(bad_level)], 1),
        ("missing preset", [app, "--headless", "--level", level,
                            "--preset", str(missing)], 3),
        ("bad preset", [app, "--headless", "--level", level,
                        "--preset", str(bad_preset)], 1),
        ("frames 0 headless", [app, "--headless", "--frames", "0",
                               "--level", level, "--preset", preset5], 1),
        ("width 0", [app, "--headless", "--width", "0"], 1),
        ("screenshot headless", [app, "--headless", "--frames", "5",
                                 "--screenshot", str(work / "x.png"),
                                 "--level", level, "--preset", preset5], 1),
        ("screenshot no frames", [app, "--screenshot", str(work / "y.png"),
                                  "--level", level, "--preset", preset5], 1),
        ("screenshot exists", [app, "--frames", "1", "--screenshot",
                               str(existing_png), "--level", level,
                               "--preset", preset5], 3),
        ("snr out of range", [app, "--headless", "--frames", "1", "--snr", "999",
                              "--level", level, "--preset", preset5], 1),
        ("snr not a number", [app, "--headless", "--frames", "1", "--snr", "abc",
                              "--level", level, "--preset", preset5], 1),
        ("window-mode unknown", [app, "--headless", "--frames", "1",
                                 "--window-mode", "bogus",
                                 "--level", level, "--preset", preset5], 1),
        ("internal-scale low", [app, "--headless", "--frames", "1",
                                "--internal-scale", "24",
                                "--level", level, "--preset", preset5], 1),
        ("internal-scale high", [app, "--headless", "--frames", "1",
                                 "--internal-scale", "201",
                                 "--level", level, "--preset", preset5], 1),
        ("internal-scale not a number", [app, "--headless", "--frames", "1",
                                         "--internal-scale", "abc",
                                         "--level", level, "--preset", preset5], 1),
        ("visibility unknown", [app, "--headless", "--frames", "1",
                                "--visibility", "bogus",
                                "--level", level, "--preset", preset5], 1),
        ("visibility-strength high", [app, "--headless", "--frames", "1",
                                      "--visibility-strength", "2.1",
                                      "--level", level, "--preset", preset5], 1),
        ("visibility-strength low", [app, "--headless", "--frames", "1",
                                     "--visibility-strength", "-0.1",
                                     "--level", level, "--preset", preset5], 1),
        ("visibility-strength nan", [app, "--headless", "--frames", "1",
                                     "--visibility-strength", "abc",
                                     "--level", level, "--preset", preset5], 1),
        ("visibility-contrast high", [app, "--headless", "--frames", "1",
                                      "--visibility-contrast-strength", "3",
                                      "--level", level, "--preset", preset5], 1),
        ("visibility-presharp nan", [app, "--headless", "--frames", "1",
                                     "--visibility-presharp-strength", "abc",
                                     "--level", level, "--preset", preset5], 1),
        ("bf-bridge-port high", [app, "--headless", "--frames", "1",
                                 "--bf-bridge-port", "65536",
                                 "--level", level, "--preset", preset5], 1),
        ("bf-bridge-port nan", [app, "--headless", "--frames", "1",
                                "--bf-bridge-port", "abc",
                                "--level", level, "--preset", preset5], 1),
    ]
    for name, cmd, want in cases:
        rr = run(cmd, work, timeout=60)
        chk.check(rr.returncode == want,
                  f"error case '{name}': rc={rr.returncode}, want {want}; "
                  f"stderr={rr.stderr.strip()}")
        if name.startswith(("window-mode", "internal-scale", "visibility", "bf-bridge-port")):
            chk.check("MT-E-ARG" in rr.stderr,
                      f"error case '{name}': missing MT-E-ARG tag: {rr.stderr.strip()}")

    if chk.failures:
        print(f"mt_app_test: FAIL ({len(chk.failures)}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"mt_app_test: PASS (headless, {chk.checks} проверок)")
    return 0


def run_gl(chk: Checker, args: argparse.Namespace, work: Path) -> int:
    app = str(Path(args.app))
    level = str(Path(args.level))
    preset5 = str(Path(args.presets_dir) / "drone_5_freestyle.json")
    work.mkdir(parents=True, exist_ok=True)
    png = work / "mt_app_frame.png"
    if png.exists():
        png.unlink()

    r = run([app, "--frames", "3", "--width", "640", "--height", "360",
             "--vsync", "0", "--screenshot", str(png), "--force",
             "--level", level, "--preset", preset5], work, timeout=240)
    if r.returncode == 2:
        if os.environ.get("MT_APP_REQUIRE_GL") == "1":
            print(f"mt_app_test: FAIL (GL required, rc=2): {r.stderr.strip()}",
                  file=sys.stderr)
            return 1
        print(f"mt_app_test: SKIP (GL/SDL unavailable: {r.stderr.strip()})")
        return 77
    chk.check(r.returncode == 0, f"gl smoke rc={r.returncode}: {r.stderr.strip()}")
    chk.check("GL_RENDERER=" in r.stdout, "gl smoke: no GL_RENDERER")
    chk.check("GL_VERSION=" in r.stdout, "gl smoke: no GL_VERSION")
    chk.check("mode=window" in r.stdout, "gl smoke: no mode=window")
    chk.check("frames=3" in r.stdout, "gl smoke: frames != 3")
    chk.check("nan=0" in r.stdout, "gl smoke: nan != 0")
    chk.check(extract_field(r.stdout, "osd_font_rev") is not None,
              "gl smoke: no osd_font_rev")
    chk.check(extract_field(r.stdout, "gl_assets") == "1", "gl smoke: UI assets not uploaded")
    # T-148: базовый запуск остаётся в меню MAIN — сцена уровня и полётный тик
    # отключены, но UI рисуется (rr_render_ui_only).
    chk.check("RENDER_MODE scene=0 menu=1 screen=main modal=0" in r.stdout and
              "RENDER_MODE scene=1" not in r.stdout,
              "gl smoke: menu render mode not disabled")
    chk.check(extract_field(r.stdout, "scene_frames") == "0" and
              extract_field(r.stdout, "menu_frames") == "3" and
              extract_field(r.stdout, "frame_scene") == "0",
              f"gl smoke: menu scene_frames={extract_field(r.stdout, 'scene_frames')} "
              f"menu_frames={extract_field(r.stdout, 'menu_frames')} "
              f"frame_scene={extract_field(r.stdout, 'frame_scene')}")
    chk.check(extract_field(r.stdout, "ticks") == "0" and
              extract_field(r.stdout, "flight_ticks") == "0" and
              extract_field(r.stdout, "hid_ticks") == "0",
              "gl smoke: flight tick/control active in menu")
    chk.check(extract_field(r.stdout, "osd") == "0",
              "gl smoke: OSD rendered in menu")
    menu_draws = _num(r.stdout, "draw_calls")
    menu_tris = _num(r.stdout, "triangles")
    chk.check(menu_draws is not None and menu_draws > 0 and
              extract_field(r.stdout, "scene_objects") == "0",
              f"gl smoke: menu draw_calls={menu_draws} "
              f"scene_objects={extract_field(r.stdout, 'scene_objects')}")
    ok, w, h, size = check_png(png)
    chk.check(ok, f"gl smoke: invalid PNG {png}")
    chk.check(ok and w == 640 and h == 360, f"gl smoke: PNG size {w}x{h}, want 640x360")
    chk.check(ok and size > 1000, f"gl smoke: PNG too small ({size} bytes)")
    chk.check(extract_field(r.stdout, "window_mode") == "window" and
              extract_field(r.stdout, "internal_scale_pct") == "25",
              f"gl smoke: window_mode={extract_field(r.stdout, 'window_mode')} "
              f"internal_scale_pct={extract_field(r.stdout, 'internal_scale_pct')} "
              "(want window/25)")

    # T-117: borderless с запрошенным размером drawable и малым internal-scale.
    rb = run([app, "--frames", "2", "--width", "320", "--height", "180",
              "--vsync", "0", "--no-save", "--window-mode", "borderless",
              "--internal-scale", "25"], work, timeout=240)
    chk.check(rb.returncode == 0, f"gl borderless rc={rb.returncode}: {rb.stderr.strip()}")
    chk.check("mode=window" in rb.stdout and "window_mode=borderless" in rb.stdout and
              "internal_scale_pct=25" in rb.stdout,
              "gl borderless: summary window_mode/internal_scale_pct wrong")
    # T-116: visibility prep вместе с borderless/internal-scale 25.
    rv = run([app, "--frames", "2", "--width", "320", "--height", "180",
              "--vsync", "0", "--no-save", "--window-mode", "borderless",
              "--internal-scale", "25", "--visibility", "contrast_presharp"], work,
             timeout=240)
    chk.check(rv.returncode == 0, f"gl visibility rc={rv.returncode}: {rv.stderr.strip()}")
    chk.check("mode=window" in rv.stdout and "window_mode=borderless" in rv.stdout and
              "internal_scale_pct=25" in rv.stdout and
              extract_field(rv.stdout, "visibility") == "contrast_presharp" and
              extract_field(rv.stdout, "visibility_strength") == "1.500",
              f"gl visibility: summary wrong visibility={extract_field(rv.stdout, 'visibility')} "
              f"strength={extract_field(rv.stdout, 'visibility_strength')}")
    chk.check("nan=0" in rv.stdout, "gl visibility: nan != 0")
    chk.check("WINDOW mode=borderless requested=320x180 drawable=320x180" in rb.stdout,
              "gl borderless: drawable size != requested "
              f"({[ln for ln in rb.stdout.splitlines() if 'WINDOW mode=' in ln]})")
    chk.check("nan=0" in rb.stdout, "gl borderless: nan != 0")

    # T-117: fullscreen (режим рабочего стола/монитора, drawable от режима).
    rfs = run([app, "--frames", "2", "--width", "320", "--height", "180",
               "--vsync", "0", "--no-save", "--window-mode", "full"], work, timeout=240)
    chk.check(rfs.returncode == 0, f"gl fullscreen rc={rfs.returncode}: {rfs.stderr.strip()}")
    chk.check("mode=window" in rfs.stdout and "window_mode=fullscreen" in rfs.stdout,
              "gl fullscreen: summary window_mode wrong")
    chk.check(any(ln.startswith("mt_app: WINDOW mode=fullscreen requested=320x180 drawable=")
                  for ln in rfs.stdout.splitlines()),
              "gl fullscreen: missing WINDOW mode=fullscreen log")
    fw = extract_field(rfs.stdout, "width")
    fh = extract_field(rfs.stdout, "height")
    chk.check(fw is not None and fh is not None and int(fw) > 0 and int(fh) > 0,
              f"gl fullscreen: bad drawable {fw}x{fh}")
    chk.check("nan=0" in rfs.stdout, "gl fullscreen: nan != 0")

    # T-117: SSAA 1.25x (internal-scale 125) в оконном режиме.
    rs = run([app, "--frames", "1", "--width", "640", "--height", "360",
              "--vsync", "0", "--no-save", "--window-mode", "window",
              "--internal-scale", "125"], work, timeout=240)
    chk.check(rs.returncode == 0, f"gl scale-125 rc={rs.returncode}: {rs.stderr.strip()}")
    chk.check("window_mode=window" in rs.stdout and
              extract_field(rs.stdout, "internal_scale_pct") == "125",
              f"gl scale-125: summary internal_scale_pct="
              f"{extract_field(rs.stdout, 'internal_scale_pct')}")

    # T-076: реальный GL-кадр Stage 4 (FLIGHT с UI+OSD+стиками).
    flight_png = work / "mt_app_flight.png"
    if flight_png.exists():
        flight_png.unlink()
    rf = run([app, "--scenario", "stage4", "--frames", "100", "--width", "640",
              "--height", "360", "--vsync", "0", "--no-save", "--osd-readable",
              "--screenshot", str(flight_png), "--force"], work, timeout=240)
    if rf.returncode == 2:
        if os.environ.get("MT_APP_REQUIRE_GL") == "1":
            print(f"mt_app_test: FAIL (GL required scenario, rc=2): {rf.stderr.strip()}",
                  file=sys.stderr)
            return 1
        print(f"mt_app_test: SKIP (GL/SDL unavailable for scenario: {rf.stderr.strip()})")
        return 77
    chk.check(rf.returncode == 0, f"gl stage4 rc={rf.returncode}: {rf.stderr.strip()}")
    chk.check("ui_screen=flight" in rf.stdout, "gl stage4: not in FLIGHT at frame 100")
    chk.check(extract_field(rf.stdout, "frame_scene") == "1" and
              (_num(rf.stdout, "scene_frames") or 0) > 0 and
              (_num(rf.stdout, "menu_frames") or 0) > 0 and
              (_num(rf.stdout, "flight_ticks") or 0) > 0 and
              (_num(rf.stdout, "hid_ticks") or 0) > 0,
              "gl stage4: flight scene render/tick not active")
    chk.check("RENDER_MODE scene=1 menu=0 screen=flight" in rf.stdout,
              "gl stage4: flight render mode log missing")
    chk.check(extract_field(rf.stdout, "fc_armed") == "1", "gl stage4: FC not armed")
    chk.check(extract_field(rf.stdout, "ui_texts") not in (None, "0"),
              "gl stage4: UI text not emitted")
    chk.check(extract_field(rf.stdout, "gl_assets") == "1", "gl stage4: UI assets not uploaded")
    log_osd("gl stage4", rf.stdout, args.fc_backend)
    chk.check(flight_osd_ok(rf.stdout, args.fc_backend),
              f"gl stage4: osd_cells={extract_field(rf.stdout, 'osd_cells')} (real OSD expected)")
    chk.check(extract_field(rf.stdout, "osd_hash") not in (None, "0x0000000000000000"),
              "gl stage4: osd_hash missing/zero (OSD placeholder?)")
    chk.check((_num(rf.stdout, "osd_frames") or 0) > 0, "gl stage4: osd not uploaded to renderer")
    chk.check((_num(rf.stdout, "osd_seq") or 0) > 0, "gl stage4: osd_seq=0 (no telemetry)")
    chk.check(extract_field(rf.stdout, "osd") == "1", "gl stage4: osd flag != 1")
    chk.check(_num(rf.stdout, "flight_starts") == 1, "gl stage4: flight_starts != 1")
    chk.check(_num(rf.stdout, "respawns") == 0, "gl stage4: respawn in flight")
    chk.check(extract_field(rf.stdout, "rc_roll_us") == "1500" and
              extract_field(rf.stdout, "rc_pitch_us") == "1500" and
              extract_field(rf.stdout, "rc_yaw_us") == "1500" and
              extract_field(rf.stdout, "demo_sticks") == "0",
              "gl stage4: demo sticks present in verification scenario")
    chk.check(extract_field(rf.stdout, "rc_thr_us") == "1242",
              f"gl stage4: rc_thr_us={extract_field(rf.stdout, 'rc_thr_us')} "
              "(want unified hover 1242)")
    chk.check(extract_field(rf.stdout, "fc_gyro_model") == "1" and
              extract_field(rf.stdout, "fc_imu_mode") == "1" and
              extract_field(rf.stdout, "fc_loop_hz") == "8000" and
              extract_field(rf.stdout, "fc_tune_zero") == "1",
              "gl stage4: FC parity defaults wrong")
    okf, wf, hf, sf = check_png(flight_png)
    chk.check(okf, f"gl stage4: invalid PNG {flight_png}")
    chk.check(okf and wf == 640 and hf == 360, f"gl stage4: PNG size {wf}x{hf}")
    chk.check(okf and sf > 5000, f"gl stage4: PNG too small ({sf} bytes)")
    flight_draws = _num(rf.stdout, "draw_calls")
    flight_tris = _num(rf.stdout, "triangles")
    if okf:
        try:
            # OSD fg палитры (0xFFFAF5F2 -> RGB F2:F5:FA), readable overlay
            # после grade: точные пиксели OSD в верхней части safe area.
            n_osd_px = count_rgb_color(flight_png, (0xF2, 0xF5, 0xFA), (0, 0, 640, 240))
            chk.check(n_osd_px > 100, f"gl stage4: OSD fg pixels={n_osd_px} (want >100)")
        except Exception as exc:  # noqa: BLE001
            chk.check(False, f"gl stage4: OSD pixel check failed: {exc}")

    # T-148: кадр меню паузы (сценарий input, кадр 80 = PAUSE) — сцена уровня не
    # рендерится (только UI): draw_calls/triangles меньше полётного кадра,
    # scene_objects=0, PNG с UI-пикселями.
    pause_png = work / "mt_app_menu_pause.png"
    if pause_png.exists():
        pause_png.unlink()
    rp = run([app, "--scenario", "input", "--frames", "80", "--width", "640",
              "--height", "360", "--vsync", "0", "--no-save",
              "--screenshot", str(pause_png), "--force"], work, timeout=240)
    chk.check(rp.returncode == 0, f"gl menu-pause rc={rp.returncode}: {rp.stderr.strip()}")
    chk.check("ui_screen=pause" in rp.stdout, "gl menu-pause: not in PAUSE at frame 80")
    chk.check("RENDER_MODE scene=0 menu=1 screen=pause modal=0" in rp.stdout,
              "gl menu-pause: pause render mode log missing")
    chk.check(extract_field(rp.stdout, "frame_scene") == "0" and
              extract_field(rp.stdout, "scene_objects") == "0" and
              (_num(rp.stdout, "scene_frames") or 0) > 0 and
              (_num(rp.stdout, "menu_frames") or 0) > 0 and
              (_num(rp.stdout, "flight_ticks") or 0) > 0 and
              (_num(rp.stdout, "menu_skip_ticks") or 0) > 0,
              "gl menu-pause: menu must not render scene / tick flight "
              f"(frame_scene={extract_field(rp.stdout, 'frame_scene')} "
              f"scene_objects={extract_field(rp.stdout, 'scene_objects')})")
    pause_draws = _num(rp.stdout, "draw_calls")
    pause_tris = _num(rp.stdout, "triangles")
    chk.check(pause_draws is not None and pause_tris is not None and
              (flight_draws or 0) > pause_draws and
              (flight_tris or 0) > pause_tris,
              f"gl menu-pause: draw_calls/triangles not reduced "
              f"(pause={pause_draws}/{pause_tris} flight={flight_draws}/{flight_tris})")
    okp, wp, hp, sp = check_png(pause_png)
    chk.check(okp, f"gl menu-pause: invalid PNG {pause_png}")
    chk.check(okp and wp == 640 and hp == 360, f"gl menu-pause: PNG size {wp}x{hp}")
    chk.check(okp and sp > 1000, f"gl menu-pause: PNG too small ({sp} bytes)")
    if okp:
        try:
            _, _, pix = parse_png_rgb(pause_png)
            n_ui = sum(1 for i in range(0, len(pix), 3)
                       if pix[i] + pix[i + 1] + pix[i + 2] > 90)
            chk.check(n_ui > 200,
                      f"gl menu-pause: UI pixels={n_ui} (menu UI not drawn?)")
        except Exception as exc:  # noqa: BLE001
            chk.check(False, f"gl menu-pause: pixel check failed: {exc}")
    # T-175/T-176: real GL HUD checks (internal_scale 25..200 x HUD scale
    # 75/100/125, NO_POST/post/optics-off, HUD ON/OFF top+bottom, F3 stats).
    hud_work = work / "hud_gl"
    hud_work.mkdir(parents=True, exist_ok=True)

    def hud_settings(d: Path, internal: int, hud_scale: int, hud: bool,
                     osd: bool, mode: str, res: str = "640x360") -> Path:
        d.mkdir(parents=True, exist_ok=True)
        ui_s = d / "settings_ui.json"
        ui_s.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
        post = {"nopost": (False, False, False, False),
                "post": (True, True, True, True),
                "optics_off": (True, False, True, True)}[mode]
        (d / "settings_graphics.json").write_text(
            json.dumps({
                "format_version": 1, "preset": "custom",
                "base_preset": "performance",
                "settings": {
                    "post_enabled": post[0], "post_optics": post[1],
                    "post_vtx": post[2], "post_grade": post[3],
                    "internal_scale_pct": internal, "hud_scale_pct": hud_scale,
                    "hud": hud, "osd": osd, "resolution": res,
                    "resolution_idx": 0, "window_mode": "window",
                    "vsync": False, "camera_profile": 0,
                },
            }) + "\n", encoding="utf-8")
        if (d / "settings_hid.json").exists():
            (d / "settings_hid.json").unlink()
        return ui_s

    def run_hud_gl(tag: str, *, internal: int, hud_scale: int, hud: bool,
                   osd: bool, mode: str, scenario: str = "stage4",
                   frames: int = 45, width: int = 640,
                   height: int = 360,
                   throttle_us: int | None = None) -> tuple[str, Path]:
        d = hud_work / tag
        ui_s = hud_settings(d, internal, hud_scale, hud, osd, mode,
                            res=f"{width}x{height}")
        shot = d / "shot.png"
        if shot.exists():
            shot.unlink()
        extra = ["--throttle-us", str(throttle_us)] if throttle_us is not None else []
        rr = run([app, "--scenario", scenario, "--frames", str(frames),
                  "--width", str(width), "--height", str(height), "--vsync", "0",
                  "--settings", str(ui_s), "--screenshot", str(shot), "--force"] +
                 extra, work, timeout=240)
        o = rr.stdout
        chk.check(rr.returncode == 0, f"{tag} rc={rr.returncode}: {rr.stderr.strip()}")
        chk.check("ui_screen=flight" in o and "nan=0" in o,
                  f"{tag}: flight/nan")
        ok, w, h, _ = check_png(shot)
        chk.check(ok and w == width and h == height, f"{tag}: PNG {w}x{h}")
        return o, shot

    def diff_pixels(p1: Path, p2: Path, box: tuple[int, int, int, int],
                    thr: int = 24) -> tuple[int, tuple[int, int, int, int]]:
        w, h, pix1 = parse_png_rgb(p1)
        _, _, pix2 = parse_png_rgb(p2)
        x0, y0, x1, y1 = box
        n = 0
        minx, miny, maxx, maxy = w, h, -1, -1
        for y in range(max(0, y0), min(h, y1)):
            row = y * w * 3
            for x in range(max(0, x0), min(w, x1)):
                i = row + x * 3
                d = (abs(pix1[i] - pix2[i]) + abs(pix1[i + 1] - pix2[i + 1]) +
                     abs(pix1[i + 2] - pix2[i + 2]))
                if d > thr:
                    n += 1
                    if x < minx: minx = x
                    if y < miny: miny = y
                    if x > maxx: maxx = x
                    if y > maxy: maxy = y
        return n, (minx, miny, maxx, maxy)

    scales = (25, 50, 75, 100, 125, 200)
    hscales = (75, 100, 125)
    base_nopost: dict[int, Path] = {}
    for sc in scales:
        _, base_nopost[sc] = run_hud_gl(f"base_nopost_sc{sc}", internal=sc,
                                       hud_scale=100, hud=False, osd=False,
                                       mode="nopost")
    gl_hashes: dict[int, set[str]] = {hs: set() for hs in hscales}
    top_widths: dict[int, list[int]] = {hs: [] for hs in hscales}
    bot_widths: dict[int, list[int]] = {hs: [] for hs in hscales}
    for hs in hscales:
        for sc in scales:
            o, shot = run_hud_gl(f"nopost_hs{hs}_sc{sc}", internal=sc,
                                 hud_scale=hs, hud=True, osd=False, mode="nopost")
            tag = f"T-175 GL NO_POST hs={hs} sc={sc}"
            chk.check(f"internal_scale_pct={sc}" in o and
                      f"gfx_hud_scale={hs}" in o, f"{tag}: scale settings")
            chk.check((_num(o, "ui_texts") or 0) > 0, f"{tag}: UI text missing")
            h = extract_field(o, "ui_hash")
            if h is not None:
                gl_hashes[hs].add(h)
            if os.path.exists(shot) and base_nopost[sc].exists():
                nt, bt = diff_pixels(base_nopost[sc], shot, (0, 0, 640, 60))
                nb, bb = diff_pixels(base_nopost[sc], shot, (0, 295, 640, 360))
                chk.check(nt > 100, f"{tag}: top HUD diff pixels={nt}")
                chk.check(nb > 100, f"{tag}: bottom HUD diff pixels={nb}")
                # Короткие полосы внутри самих плашек (исключают верхнюю
                # полноэкранную линию/углы и стики): ширина плашки HUD.
                tb = (0, 9, 640, 12)
                bb2 = (0, 344, 640, 348)
                _, bt_band = diff_pixels(base_nopost[sc], shot, tb)
                _, bb_band = diff_pixels(base_nopost[sc], shot, bb2)
                if bt_band[2] >= bt_band[0] and bb_band[2] >= bb_band[0]:
                    top_widths[hs].append(bt_band[2] - bt_band[0] + 1)
                    bot_widths[hs].append(bb_band[2] - bb_band[0] + 1)
                    chk.check(bt_band[0] >= 0 and bt_band[2] < 640 and
                              bb_band[0] >= 0 and bb_band[2] < 640,
                              f"{tag}: HUD bars within screen")
    for hs in hscales:
        chk.check(len(gl_hashes[hs]) == 1,
                  f"T-175 GL hs={hs}: ui_hash depends on internal_scale "
                  f"({len(gl_hashes[hs])})")
        chk.check(len(top_widths[hs]) == len(scales) and
                  len(set(top_widths[hs])) == 1 and
                  len(set(bot_widths[hs])) == 1,
                  f"T-175 GL hs={hs}: HUD bar geometry depends on internal_scale "
                  f"top={top_widths[hs]} bot={bot_widths[hs]}")
    chk.check(len({next(iter(gl_hashes[hs]), None) for hs in hscales}) == 3,
              "T-175 GL: HUD layout differs across hud_scale 75/100/125")
    if all(top_widths[hs] and bot_widths[hs] for hs in hscales):
        chk.check(top_widths[75][0] < top_widths[100][0] < top_widths[125][0] and
                  bot_widths[75][0] < bot_widths[100][0] < bot_widths[125][0],
                  f"T-175 GL: HUD scale 75<100<125 widths top="
                  f"{[top_widths[h][0] for h in hscales]} "
                  f"bot={[bot_widths[h][0] for h in hscales]}")
    # post and optics-off at 25/100/200: same HUD geometry as NO_POST, text visible.
    for mode in ("post", "optics_off"):
        for sc in (25, 100, 200):
            _, shot_off = run_hud_gl(f"{mode}_off_sc{sc}", internal=sc,
                                     hud_scale=100, hud=False, osd=False, mode=mode)
            o, shot_on = run_hud_gl(f"{mode}_on_sc{sc}", internal=sc,
                                    hud_scale=100, hud=True, osd=False, mode=mode)
            tag = f"T-175 GL {mode} sc={sc}"
            chk.check(extract_field(o, "ui_hash") in gl_hashes[100],
                      f"{tag}: ui_hash differs from NO_POST (HUD geometry)")
            if os.path.exists(shot_on) and os.path.exists(shot_off):
                nt, bt = diff_pixels(shot_off, shot_on, (0, 0, 640, 60))
                nb, bb = diff_pixels(shot_off, shot_on, (0, 295, 640, 360))
                chk.check(nt > 100 and nb > 100,
                          f"{tag}: HUD top/bottom not visible (top={nt} bot={nb})")
                _, bt_band = diff_pixels(shot_off, shot_on, (0, 9, 640, 12))
                if bt_band[2] >= bt_band[0] and top_widths[100]:
                    chk.check(bt_band[2] - bt_band[0] + 1 == top_widths[100][0],
                              f"{tag}: top HUD bar width differs from NO_POST")
    # HUD OFF: no flight UI commands; ON restores; F3 stats remain.
    o_off, shot_off = run_hud_gl("hud_off_post", internal=100, hud_scale=100,
                                 hud=False, osd=False, mode="post")
    o_on, shot_on = run_hud_gl("hud_on_post", internal=100, hud_scale=100,
                               hud=True, osd=False, mode="post")
    chk.check((_num(o_off, "ui_cmds") or 0) == 0 and "ui_texts=0" in o_off,
              "T-176 GL: HUD OFF emits no flight HUD")
    chk.check((_num(o_on, "ui_texts") or 0) > 0 and
              (_num(o_on, "ui_cmds") or 0) > 0,
              "T-176 GL: HUD ON restores flight HUD")
    o_f3, shot_f3 = run_hud_gl("hud_off_f3", internal=100, hud_scale=100,
                               hud=False, osd=False, mode="post",
                               scenario="hud-f3", frames=70)
    chk.check((_num(o_f3, "ui_texts") or 0) == 8 and
              (_num(o_f3, "ui_cmds") or 0) > 0,
              "T-176 GL: F3 stats remain with HUD OFF (8 texts)")
    # Same frame count and input branch as hud-f3 so only the F3 panel differs.
    o_base70, shot_base70 = run_hud_gl("hud_off_post70", internal=100,
                                       hud_scale=100, hud=False, osd=False,
                                       mode="post", frames=70)
    if os.path.exists(shot_f3) and os.path.exists(shot_base70):
        n_f3, b_f3 = diff_pixels(shot_base70, shot_f3, (0, 0, 640, 360))
        n_dbg, _ = diff_pixels(shot_base70, shot_f3, (430, 35, 620, 110))
        n_bot, _ = diff_pixels(shot_base70, shot_f3, (0, 295, 640, 360))
        chk.check(n_dbg > 50 and n_f3 == n_dbg and n_bot == 0,
                  f"T-176 GL: F3 overlay only in stats region "
                  f"(all={n_f3} dbg={n_dbg} bottom={n_bot} box={b_f3})")
    chk.check((_num(o_base70, "ui_cmds") or 0) == 0 and
              "ui_texts=0" in o_base70,
              "T-176 GL: HUD OFF baseline at 70 frames stays empty")
    # 1280x720 real GL: HUD visible, readable and inside the screen at
    # internal_scale=25 and hud_scale=125 (NO_POST).
    o_720_off, shot_720_off = run_hud_gl(
        "720p_off", internal=25, hud_scale=125, hud=False, osd=False,
        mode="nopost", width=1280, height=720)
    o_720_on, shot_720_on = run_hud_gl(
        "720p_on", internal=25, hud_scale=125, hud=True, osd=False,
        mode="nopost", width=1280, height=720)
    chk.check((_num(o_720_on, "ui_texts") or 0) > 0, "T-175 GL 720p: HUD text")
    if os.path.exists(shot_720_off) and os.path.exists(shot_720_on):
        # Skip the full-width top scanline (y<8); bars/corners start inside margins.
        n_top, bt = diff_pixels(shot_720_off, shot_720_on, (0, 8, 1280, 60))
        n_bot, bb = diff_pixels(shot_720_off, shot_720_on, (0, 640, 1280, 720))
        chk.check(n_top > 200 and n_bot > 200,
                  f"T-175 GL 720p: HUD top/bottom visible (top={n_top} bot={n_bot})")
        chk.check(bt[0] > 0 and bt[2] < 1279 and bb[0] > 0 and bb[2] < 1279 and
                  bt[1] >= 8 and bb[3] < 719,
                  f"T-175 GL 720p: HUD inside screen (top={bt} bot={bb})")

    # T-177: real-GL pixel bbox centre of flight stickbox and neutral amber
    # indicator at 640x360 / 1280x720 / 1920x1080 x HUD 75/100/125 (neutral HID).
    t177_cases = [(640, 360, 75), (640, 360, 100), (640, 360, 125),
                  (1280, 720, 75), (1280, 720, 100), (1280, 720, 125),
                  (1920, 1080, 100)]
    for (tw, th, hs) in t177_cases:
        tag = f"t177_{tw}x{th}_hs{hs}"
        o_t, shot_t = run_hud_gl(tag, internal=100, hud_scale=hs, hud=True,
                                 osd=False, mode="nopost", width=tw, height=th,
                                 frames=100, throttle_us=1500)
        scale = min(tw / 1280.0, th / 720.0)
        if scale < 0.5:
            scale = 0.5
        offx = (tw - 1280.0 * scale) * 0.5
        offy = (th - 720.0 * scale) * 0.5
        u = hs / 100.0
        chk.check("ui_screen=flight" in o_t and "nan=0" in o_t and
                  (extract_field(o_t, "rc_roll_us") == "1500") and
                  (extract_field(o_t, "rc_pitch_us") == "1500") and
                  (extract_field(o_t, "rc_thr_us") == "1500") and
                  (extract_field(o_t, "rc_yaw_us") == "1500"),
                  f"T-177 GL {tag}: neutral stick / screenshot state")
        if not os.path.exists(shot_t):
            continue
        try:
            iw, ih, ipix = parse_png_rgb(shot_t)
            for k, vcx in enumerate((202.0, 1078.0)):
                pxc = offx + vcx * scale
                pyc = offy + 562.0 * scale
                half = 42.0 * u * scale + 8.0
                region = (int(pxc - half), int(pyc - half),
                          int(pxc + half) + 1, int(pyc + half) + 1)
                bb = color_bbox(ipix, iw, ih, (0x4B, 0xE0, 0xFF), region)
                db = color_bbox(ipix, iw, ih, (0xFF, 0xC2, 0x4D), region)
                chk.check(bb[4] > 0 and db[4] > 0,
                          f"T-177 GL {tag} stick{k}: box/dot pixels missing "
                          f"(box={bb[4]} dot={db[4]})")
                if bb[4] == 0 or db[4] == 0:
                    continue
                bcx = (bb[0] + bb[2] + 1) * 0.5
                bcy = (bb[1] + bb[3] + 1) * 0.5
                dcx = (db[0] + db[2] + 1) * 0.5
                dcy = (db[1] + db[3] + 1) * 0.5
                chk.check(bcx == dcx and bcy == dcy,
                          f"T-177 GL {tag} stick{k}: centre mismatch "
                          f"box=({bcx},{bcy}) dot=({dcx},{dcy})")
                exp_box = stickbox_even_len(84.0 * u * scale)
                exp_dot = stickbox_even_len(8.0 * u * scale)
                chk.check(bb[2] - bb[0] + 1 == exp_box and
                          bb[3] - bb[1] + 1 == exp_box and
                          db[2] - db[0] + 1 == exp_dot and
                          db[3] - db[1] + 1 == exp_dot,
                          f"T-177 GL {tag} stick{k}: even sizes "
                          f"box={bb[2]-bb[0]+1}/{bb[3]-bb[1]+1} want {exp_box}, "
                          f"dot={db[2]-db[0]+1}/{db[3]-db[1]+1} want {exp_dot}")
        except Exception as exc:  # noqa: BLE001
            chk.check(False, f"T-177 GL {tag}: pixel check failed: {exc}")

    if chk.failures:
        print(f"mt_app_test: FAIL (gl, {len(chk.failures)}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"mt_app_test: PASS (gl, {chk.checks} проверок, png={size} B, "
          f"flight_png={sf} B)")
    return 0


def _num(out: str, name: str) -> int | None:
    v = extract_field(out, name)
    if v is None or not v.lstrip("-").isdigit():
        return None
    return int(v)


def flight_osd_ok(out: str, backend: str) -> bool:
    """Проверка непустого OSD в полёте с обоснованными порогами по бэкендам.

    betaflight (T-090 / AUDIT-009 A-004): реальный OSD Betaflight 4.5.1 в
    полётных кадрах headless-сценариев stage4/stage4-bando (кадры 60..140,
    fc_armed=1) даёт 5, 9 или 17 непустых ячеек — набор строк растёт по мере
    телеметрии; в финальной сводке на кадре 140 — 9 ячеек в обоих сценариях.
    До взлёта (boot-сплэш Betaflight, fc_armed=0, кадры < ~55) — 101 ячейка.
    Порог 5..32 покрывает измеренный полётный диапазон с запасом на
    дополнительные строки телеметрии и исключает boot-сплэш (~101).
    Наблюдаемое значение логируется в check_osd().
    """
    cells = _num(out, "osd_cells") or 0
    if backend == "betaflight":
        return 5 <= cells <= 32
    return cells > 20


def log_osd(tag: str, out: str, backend: str) -> None:
    print(f"mt_app_test: {tag} osd_cells={extract_field(out, 'osd_cells')} "
          f"osd_hash={extract_field(out, 'osd_hash')} "
          f"osd_seq={extract_field(out, 'osd_seq')} "
          f"osd_frames={extract_field(out, 'osd_frames')} "
          f"osd={extract_field(out, 'osd')} backend={backend}")


def msp_v1_request(cmd: int) -> bytes:
    return bytes([0x24, 0x4D, 0x3C, 0, cmd & 0xFF, cmd & 0xFF])


def msp_v1_payload_request(cmd: int, payload: bytes) -> bytes:
    n = len(payload)
    body = bytes([cmd & 0xFF, n]) + payload
    crc = 0
    for b in body:
        crc ^= b
    return bytes([0x24, 0x4D, 0x3C, n, cmd & 0xFF]) + payload + bytes([crc])


def msp_send_payload(sock: socket.socket, cmd: int, payload: bytes,
                     timeout: float = 4.0) -> tuple[int, bytes] | None:
    sock.sendall(msp_v1_payload_request(cmd, payload))
    buf = bytearray()
    deadline = time.time() + timeout
    while time.time() < deadline:
        while len(buf) >= 6:
            idx = buf.find(b"$M")
            if idx < 0:
                buf.clear()
                break
            if idx > 0:
                del buf[:idx]
            if len(buf) < 6:
                break
            typ = buf[2]
            if typ not in (0x3E, 0x21):
                del buf[:1]
                continue
            n = buf[3]
            flen = 6 + n
            if len(buf) < flen:
                break
            frame = bytes(buf[:flen])
            del buf[:flen]
            crc = 0
            for b in frame[3:5 + n]:
                crc ^= b
            if crc != frame[5 + n]:
                continue
            if frame[4] == cmd:
                return typ, frame[5:5 + n]
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
    return None


def _msp_rc_channels(sock: socket.socket) -> list[int] | None:
    r = msp_wait_reply(sock, 105, timeout=3.0)
    if r is None or r[0] != 0x3E or len(r[1]) < 32:
        return None
    return [int.from_bytes(r[1][2 * i:2 * i + 2], "little") for i in range(16)]


class StreamProc:
    """Popen с построчным чтением stdout в фоне (без блокировки до выхода)."""

    def __init__(self, cmd: list[str], cwd: Path) -> None:
        self.p = subprocess.Popen(
            cmd,
            cwd=str(cwd),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            bufsize=1,
        )
        self.lines: list[str] = []
        self.q: queue.Queue[str | None] = queue.Queue()
        self.seen = ""
        self.t = threading.Thread(target=self._reader, daemon=True)
        self.t.start()

    def _reader(self) -> None:
        assert self.p.stdout is not None
        for line in self.p.stdout:
            self.lines.append(line)
            self.q.put(line)
        self.q.put(None)

    def wait_for(self, needle: str, timeout: float) -> bool:
        deadline = time.time() + timeout
        while True:
            if needle in self.seen:
                return True
            left = deadline - time.time()
            if left <= 0:
                return False
            try:
                item = self.q.get(timeout=min(0.1, left))
            except queue.Empty:
                continue
            if item is None:
                return needle in self.seen
            self.seen += item

    def finish(self, timeout: float = 30.0) -> tuple[int, str]:
        rc = self.p.wait(timeout=timeout)
        self.t.join(timeout=5.0)
        return rc, "".join(self.lines)


def msp_exchange(chk: Checker, sock: socket.socket, cmd: int, want: bytes,
                 tag: str) -> None:
    sock.sendall(msp_v1_request(cmd))
    deadline = time.time() + 4.0
    data = b""
    while time.time() < deadline:
        try:
            chunk = sock.recv(1024)
        except socket.timeout:
            continue
        if not chunk:
            break
        data += chunk
        if want in data:
            break
    chk.check(b"$M>" in data, f"{tag}: no MSP v1 reply (got {data[:24]!r})")
    chk.check(want in data, f"{tag}: expected {want!r} in reply (got {data[:48]!r})")


def sock_read_until(sock: socket.socket, needles: bytes | tuple[bytes, ...],
                    timeout: float = 4.0, start: bytes = b"") -> bytes:
    """Читает из сокета до появления одного из needles (или таймаута)."""
    if isinstance(needles, bytes):
        needles = (needles,)
    data = bytearray(start)
    deadline = time.time() + timeout
    while time.time() < deadline:
        if any(n in data for n in needles):
            break
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        data += chunk
    return bytes(data)


def msp_wait_reply(sock: socket.socket, cmd: int, timeout: float = 4.0) -> tuple[int, bytes] | None:
    """Отправляет MSP v1 запрос и ждёт ответ ($M> или $M!) на cmd."""
    sock.sendall(msp_v1_request(cmd))
    buf = bytearray()
    deadline = time.time() + timeout
    while time.time() < deadline:
        while len(buf) >= 6:
            idx = buf.find(b"$M")
            if idx < 0:
                buf.clear()
                break
            if idx > 0:
                del buf[:idx]
            if len(buf) < 6:
                break
            typ = buf[2]
            if typ not in (0x3E, 0x21):
                del buf[:1]
                continue
            n = buf[3]
            flen = 6 + n
            if len(buf) < flen:
                break
            frame = bytes(buf[:flen])
            del buf[:flen]
            rcmd = frame[4]
            payload = frame[5:5 + n]
            crc = 0
            for b in frame[3:5 + n]:
                crc ^= b
            if crc != frame[5 + n]:
                continue
            if rcmd == cmd:
                return typ, payload
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
    return None


# T-265: build option id из betaflight-app FIRMWARE_BUILD_OPTIONS (нужны для gating OSD-вкладки).
BF_BUILD_OPTION_NAMES = {
    4097: "USE_SERIALRX_CRSF",
    4103: "USE_SERIALRX_SBUS",
    8231: "USE_DSHOT",
    8235: "USE_PWM_OUTPUT",
    16416: "USE_OSD_SD",
    16417: "USE_OSD_HD",
}


def msp_build_option_ids(payload: bytes) -> list[int] | None:
    """MSP_BUILD_INFO (API 1.46): date[11]+time[8]+revision[7], далее u16 id опций."""
    if len(payload) < 28 or ((len(payload) - 26) & 1) != 0:
        return None
    return [int.from_bytes(payload[i:i + 2], "little") for i in range(26, len(payload) - 1, 2)]


def bf_build_option_names(ids: list[int]) -> list[str]:
    return [BF_BUILD_OPTION_NAMES.get(i, f"OPT_{i}") for i in ids]


def app_osd_tab_gating(build_names: list[str], feature_mask: int) -> tuple[bool, bool, bool]:
    """Логика betaflight-app: Features.supportedByBuild + allowedTabsForBuildOptions."""
    feature_osd_supported = any("OSD" in n for n in build_names)
    tab_allowed = any("osd" in n.lower() for n in build_names)
    feature_bit = bool(feature_mask & (1 << 18))
    return feature_osd_supported, tab_allowed, feature_bit


def msp_collect_burst(sock: socket.socket, cmds: list[int], timeout: float = 5.0) -> dict[int, tuple[int, bytes]]:
    """Отправляет пакет MSP-запросов (как вкладка Configurator) и собирает ответы."""
    sock.sendall(b"".join(msp_v1_request(c) for c in cmds))
    got: dict[int, tuple[int, bytes]] = {}
    buf = bytearray()
    deadline = time.time() + timeout
    while time.time() < deadline and len(got) < len(cmds):
        while len(buf) >= 6:
            idx = buf.find(b"$M")
            if idx < 0:
                buf.clear()
                break
            if idx > 0:
                del buf[:idx]
            if len(buf) < 6:
                break
            typ = buf[2]
            if typ not in (0x3E, 0x21):
                del buf[:1]
                continue
            n = buf[3]
            flen = 6 + n
            if len(buf) < flen:
                break
            frame = bytes(buf[:flen])
            del buf[:flen]
            rcmd = frame[4]
            payload = frame[5:5 + n]
            crc = 0
            for b in frame[3:5 + n]:
                crc ^= b
            if crc != frame[5 + n]:
                continue
            if rcmd not in got:
                got[rcmd] = (typ, payload)
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
    return got


WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def ws_accept_key(key: str) -> str:
    digest = hashlib.sha1((key + WS_GUID).encode("ascii")).digest()
    return base64.b64encode(digest).decode("ascii")


def ws_client_frame(opcode: int, payload: bytes, fin: bool = True,
                    mask: bytes = b"\x37\xfa\x21\x3d") -> bytes:
    """Клиентский WS-фрейм (RFC6455): всегда маскированный, длины 7/16/64."""
    h = bytes([(0x80 if fin else 0) | (opcode & 0x0F)])
    n = len(payload)
    if n <= 125:
        h += bytes([0x80 | n])
    elif n <= 0xFFFF:
        h += bytes([0x80 | 126]) + struct.pack(">H", n)
    else:
        h += bytes([0x80 | 127]) + struct.pack(">Q", n)
    h += mask
    return h + bytes(b ^ mask[i & 3] for i, b in enumerate(payload))


class WsReader:
    """Чтение серверных WS-фреймов (без маски) из буферизованного сокета."""

    def __init__(self, sock: socket.socket) -> None:
        self.sock = sock
        self.buf = bytearray()
        self.msp = bytearray()
        self.last_masked = False

    def read_frame(self, timeout: float = 4.0) -> tuple[bool, int, bytes] | None:
        deadline = time.time() + timeout
        while True:
            if len(self.buf) >= 2:
                b0 = self.buf[0]
                b1 = self.buf[1]
                n = b1 & 0x7F
                hl = 2
                ok = True
                if n == 126:
                    if len(self.buf) >= 4:
                        n = struct.unpack(">H", bytes(self.buf[2:4]))[0]
                        hl = 4
                    else:
                        ok = False
                elif n == 127:
                    if len(self.buf) >= 10:
                        n = struct.unpack(">Q", bytes(self.buf[2:10]))[0]
                        hl = 10
                    else:
                        ok = False
                if ok:
                    masked = bool(b1 & 0x80)
                    extra = 4 if masked else 0
                    total = hl + extra + n
                    if len(self.buf) >= total:
                        payload = bytes(self.buf[hl + extra:total])
                        if masked:
                            m = bytes(self.buf[hl:hl + 4])
                            payload = bytes(b ^ m[i & 3] for i, b in enumerate(payload))
                        del self.buf[:total]
                        self.last_masked = masked
                        return bool(b0 & 0x80), b0 & 0x0F, payload
            if time.time() >= deadline:
                return None
            self.sock.settimeout(max(0.05, min(0.5, deadline - time.time())))
            try:
                chunk = self.sock.recv(4096)
            except socket.timeout:
                continue
            if not chunk:
                return None
            self.buf += chunk


def ws_msp_take(stream: bytearray, want_cmd: int) -> tuple[int, bytes] | None:
    """Извлекает из накопленного MSP-потока ответ want_cmd (с CRC)."""
    pos = 0
    while True:
        while pos < len(stream):
            if stream[pos] == 0x24:
                if pos + 1 >= len(stream) or stream[pos + 1] == 0x4D:
                    break
            pos += 1
        if pos >= len(stream):
            del stream[:]
            return None
        if pos + 2 > len(stream):
            if pos:
                del stream[:pos]
            return None
        if stream[pos + 1] != 0x4D:
            pos += 1
            continue
        if pos + 6 > len(stream):
            if pos:
                del stream[:pos]
            return None
        typ = stream[pos + 2]
        if typ not in (0x3E, 0x21):
            pos += 1
            continue
        n = stream[pos + 3]
        flen = 6 + n
        if pos + flen > len(stream):
            if pos:
                del stream[:pos]
            return None
        frame = bytes(stream[pos:pos + flen])
        crc = 0
        for b in frame[3:5 + n]:
            crc ^= b
        if crc != frame[5 + n]:
            pos += 1
            continue
        cmd = frame[4]
        del stream[:pos + flen]
        if cmd == want_cmd:
            return typ, frame[5:5 + n]
        pos = 0


def ws_wait_msp(sock: socket.socket, reader: WsReader, cmd: int,
                timeout: float = 5.0) -> tuple[int, bytes] | None:
    deadline = time.time() + timeout
    while time.time() < deadline:
        got = ws_msp_take(reader.msp, cmd)
        if got is not None:
            return got
        fr = reader.read_frame(timeout=max(0.1, deadline - time.time()))
        if fr is None:
            return None
        _fin, opcode, payload = fr
        if opcode in (0x2, 0x0):
            reader.msp += payload
    return None


def ws_handshake(port: int, path: str = "/", timeout: float = 4.0,
                 protocol: str | None = None,
                 origin: str | None = None) -> tuple[socket.socket, str, str]:
    key = base64.b64encode(os.urandom(16)).decode("ascii")
    sock = socket.create_connection(("127.0.0.1", port), timeout=timeout)
    sock.settimeout(timeout)
    req = (f"GET {path} HTTP/1.1\r\nHost: 127.0.0.1:{port}\r\n"
           "Upgrade: websocket\r\nConnection: keep-alive, Upgrade\r\n"
           f"Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n")
    if origin is not None:
        req += f"Origin: {origin}\r\n"
    if protocol is not None:
        req += f"Sec-WebSocket-Protocol: {protocol}\r\n"
    req += "\r\n"
    sock.sendall(req.encode("ascii"))
    resp = b""
    deadline = time.time() + timeout
    while b"\r\n\r\n" not in resp and time.time() < deadline:
        chunk = sock.recv(4096)
        if not chunk:
            break
        resp += chunk
    return sock, resp.decode("latin1", "replace"), ws_accept_key(key)


def ws_wait_closed(sock: socket.socket, timeout: float = 4.0) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        sock.settimeout(0.2)
        try:
            chunk = sock.recv(1024)
        except socket.timeout:
            continue
        except OSError:
            return True
        if not chunk:
            return True
    return False


def bf_bridge_extract_port(out: str, timeout: float = 20.0, sp: StreamProc | None = None) -> int:
    if sp is not None:
        if not sp.wait_for("BF_BRIDGE_START host=127.0.0.1 port=", timeout):
            return 0
        out = sp.seen
    m = re.search(r"BF_BRIDGE_START host=127\.0\.0\.1 port=(\d+)", out)
    return int(m.group(1)) if m else 0


def run_bf_bridge_bg_e2e(chk: Checker, app: str, work: Path) -> None:
    """T-147: горячее подключение работает при неактивном/свёрнутом окне."""
    sub = work / "bf_bridge_bg"
    sub.mkdir(parents=True, exist_ok=True)
    sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-bg",
                     "--width", "640", "--height", "360", "--no-save",
                     "--bf-bridge-port", "0"], sub)
    port = bf_bridge_extract_port("", 20.0, sp)
    chk.check(port > 0, f"bf-bridge-bg: start not logged (port={port})")
    if port <= 0:
        sp.finish(timeout=10.0)
        return
    try:
        sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
        sock.settimeout(0.2)
        r = msp_wait_reply(sock, 1)
        chk.check(r is not None and r[0] == 0x3E and r[1][:1] == b"\x00",
                  f"bf-bridge-bg active: no API reply ({r!r})")
        chk.check(sp.wait_for("WINDOW_STATE state=focus_lost", 8.0),
                  "bf-bridge-bg: focus_lost state not logged")
        r = msp_wait_reply(sock, 101)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) >= 8,
                  f"bf-bridge-bg focus_lost: MSP_STATUS failed/hung ({r!r})")
        r = msp_wait_reply(sock, 2)
        chk.check(r is not None and r[0] == 0x3E and r[1] == b"BTFL",
                  f"bf-bridge-bg focus_lost: MSP_FC_VARIANT failed/hung ({r!r})")
        chk.check(sp.wait_for("WINDOW_STATE state=minimized", 8.0),
                  "bf-bridge-bg: minimized state not logged")
        r = msp_wait_reply(sock, 105)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) >= 16,
                  f"bf-bridge-bg minimized: MSP_RC failed/hung ({r!r})")
        got = msp_collect_burst(sock, [1, 2, 101, 112], timeout=4.0)
        chk.check(all(c in got and got[c][0] == 0x3E for c in [1, 2, 101, 112]),
                  f"bf-bridge-bg minimized: burst MSP failed ({sorted(got)})")
        chk.check(sp.wait_for("WINDOW_STATE state=active", 8.0),
                  "bf-bridge-bg: active state not logged")
        r = msp_wait_reply(sock, 3)
        chk.check(r is not None and r[0] == 0x3E and r[1] == b"\x04\x05\x01",
                  f"bf-bridge-bg active restored: MSP_FC_VERSION failed ({r!r})")
        chk.check(sp.wait_for("BF_BRIDGE_STOP", 8.0),
                  "bf-bridge-bg: bridge stop not logged")
        closed = False
        deadline = time.time() + 4.0
        while time.time() < deadline:
            try:
                if not sock.recv(1024):
                    closed = True
                    break
            except socket.timeout:
                continue
        chk.check(closed, "bf-bridge-bg: client socket not closed on stop")
        sock.close()
    except OSError as exc:
        chk.check(False, f"bf-bridge-bg: TCP failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"bf-bridge-bg rc={rc}")
    chk.check("SCENARIO name=bf-bridge-bg" in out, "bf-bridge-bg: scenario log missing")
    chk.check("BF_BRIDGE_ERROR" not in out, "bf-bridge-bg: unexpected bridge error")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "bf-bridge-bg: nan/dropped")
    chk.check(extract_field(out, "bf_bridge") == "stopped",
              f"bf-bridge-bg: bf_bridge={extract_field(out, 'bf_bridge')} (want stopped)")


def run_bf_bridge_ws_e2e(chk: Checker, app: str, work: Path) -> None:
    """T-183: WebSocket (app.betaflight.com) на том же порту моста 5761."""
    sub = work / "bf_bridge_ws"
    sub.mkdir(parents=True, exist_ok=True)
    sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-bg",
                     "--width", "640", "--height", "360", "--no-save",
                     "--bf-bridge-port", "0"], sub)
    port = bf_bridge_extract_port("", 20.0, sp)
    chk.check(port > 0, f"bf-bridge-ws: start not logged (port={port})")
    if port <= 0:
        sp.finish(timeout=10.0)
        return
    try:
        # T-214: app.betaflight.com подключается как браузер: Origin +
        # Sec-WebSocket-Protocol: binary и требует эхо выбранного subprotocol.
        sock, resp, accept = ws_handshake(port, protocol="binary",
                                          origin="https://app.betaflight.com")
        chk.check("HTTP/1.1 101 Switching Protocols" in resp,
                  f"bf-bridge-ws: no 101 ({resp[:80]!r})")
        chk.check("Upgrade: websocket" in resp, "bf-bridge-ws: no Upgrade header")
        chk.check("Connection: Upgrade" in resp, "bf-bridge-ws: no Connection header")
        chk.check(f"Sec-WebSocket-Accept: {accept}" in resp,
                  f"bf-bridge-ws: bad accept ({resp[:160]!r})")
        chk.check("Sec-WebSocket-Protocol: binary\r\n" in resp and
                  resp.lower().count("sec-websocket-protocol:") == 1,
                  f"bf-bridge-ws: binary subprotocol missing/duplicated ({resp[:200]!r})")
        reader = WsReader(sock)

        sock.sendall(ws_client_frame(0x2, msp_v1_request(1)))
        r = ws_wait_msp(sock, reader, 1)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) == 3 and r[1][0] == 0,
                  f"bf-bridge-ws: MSP_API_VERSION failed ({r!r})")
        sock.sendall(ws_client_frame(0x2, msp_v1_request(2)))
        r = ws_wait_msp(sock, reader, 2)
        chk.check(r is not None and r[0] == 0x3E and r[1] == b"BTFL",
                  f"bf-bridge-ws: MSP_FC_VARIANT failed ({r!r})")
        sock.sendall(ws_client_frame(0x2, msp_v1_request(3)))
        r = ws_wait_msp(sock, reader, 3)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) == 3,
                  f"bf-bridge-ws: MSP_FC_VERSION failed ({r!r})")
        chk.check(not reader.last_masked, "bf-bridge-ws: server frame masked")

        # T-265: app.betaflight.com фильтрует feature/вкладки по buildOptions из MSP_BUILD_INFO,
        # а OSD-вкладка требует feature OSD (бит 18) и build option с "OSD" (USE_OSD_SD).
        sock.sendall(ws_client_frame(0x2, msp_v1_request(5)))
        r = ws_wait_msp(sock, reader, 5)
        opt_ids = msp_build_option_ids(r[1]) if r is not None and r[0] == 0x3E else None
        chk.check(opt_ids is not None and 16416 in opt_ids,
                  f"bf-bridge-ws: MSP_BUILD_INFO missing USE_OSD_SD ({r!r})")
        chk.check(opt_ids is not None and 16417 not in opt_ids,
                  f"bf-bridge-ws: MSP_BUILD_INFO must not report USE_OSD_HD ({opt_ids})")
        sock.sendall(ws_client_frame(0x2, msp_v1_request(36)))
        r = ws_wait_msp(sock, reader, 36)
        feature_mask = int.from_bytes(r[1], "little") if r is not None and len(r[1]) == 4 else 0
        chk.check(r is not None and r[0] == 0x3E and (feature_mask & (1 << 18)) != 0,
                  f"bf-bridge-ws: FEATURE_OSD bit missing in MSP_FEATURE_CONFIG ({r!r})")
        sock.sendall(ws_client_frame(0x2, msp_v1_request(84)))
        r = ws_wait_msp(sock, reader, 84)
        osd_flags = r[1][0] if r is not None and len(r[1]) > 4 else 0
        osd_video = r[1][1] if r is not None and len(r[1]) > 4 else 0xFF
        chk.check((osd_flags & 0x31) == 0x31 and (osd_flags & 0x48) == 0,
                  f"bf-bridge-ws: OSD_CONFIG not analog MAX7456 ({osd_flags:#x})")
        chk.check(osd_video in (1, 2),
                  f"bf-bridge-ws: OSD video system is not PAL/NTSC ({osd_video})")
        if opt_ids is not None:
            names = bf_build_option_names(opt_ids)
            ok_feat, ok_tab, ok_bit = app_osd_tab_gating(names, feature_mask)
            chk.check(ok_feat and ok_tab and ok_bit,
                      f"bf-bridge-ws: betaflight-app OSD tab gating failed "
                      f"(feature={ok_feat} tab={ok_tab} bit={ok_bit} opts={names})")

        # Ping -> pong с тем же payload.
        sock.sendall(ws_client_frame(0x9, b"ping42"))
        pong = None
        deadline = time.time() + 4.0
        while time.time() < deadline:
            fr = reader.read_frame(timeout=max(0.1, deadline - time.time()))
            if fr is None:
                break
            fin, op, pl = fr
            if op == 0xA:
                chk.check(fin and not reader.last_masked,
                          "bf-bridge-ws: pong fin/unmasked")
                pong = pl
                break
        chk.check(pong == b"ping42", f"bf-bridge-ws: pong payload ({pong!r})")

        # Фрагментация: binary FIN=0 + continuation FIN=1.
        req = msp_v1_request(1)
        sock.sendall(ws_client_frame(0x2, req[:3], fin=False))
        sock.sendall(ws_client_frame(0x0, req[3:], fin=True))
        r = ws_wait_msp(sock, reader, 1)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) == 3,
                  f"bf-bridge-ws: fragmented MSP failed ({r!r})")

        # Несколько фреймов в одном TCP-сегменте.
        both = (ws_client_frame(0x2, msp_v1_request(1)) +
                ws_client_frame(0x2, msp_v1_request(2)))
        sock.sendall(both)
        r1 = ws_wait_msp(sock, reader, 1)
        r2 = ws_wait_msp(sock, reader, 2)
        chk.check(r1 is not None and r2 is not None and r2[1] == b"BTFL",
                  f"bf-bridge-ws: coalesced frames failed ({r1!r}/{r2!r})")

        # Текстовый фрейм игнорируется, бинарный MSP продолжает работать.
        sock.sendall(ws_client_frame(0x1, b"hello"))
        sock.sendall(ws_client_frame(0x2, msp_v1_request(1)))
        r = ws_wait_msp(sock, reader, 1)
        chk.check(r is not None and r[0] == 0x3E,
                  f"bf-bridge-ws: text broke MSP ({r!r})")

        # 16-битная длина payload (126..65535): 130 нулей + MSP-запрос.
        big = bytes(130) + msp_v1_request(1)
        sock.sendall(ws_client_frame(0x2, big))
        r = ws_wait_msp(sock, reader, 1)
        chk.check(r is not None and r[0] == 0x3E and r[1][:1] == b"\x00",
                  f"bf-bridge-ws: 16-bit payload failed ({r!r})")

        # Close -> сервер отвечает close с тем же payload и закрывает.
        sock.sendall(ws_client_frame(0x8, b"\x03\xe8"))
        close_pl = None
        deadline = time.time() + 4.0
        while time.time() < deadline:
            fr = reader.read_frame(timeout=max(0.1, deadline - time.time()))
            if fr is None:
                break
            _fin, op, pl = fr
            if op == 0x8:
                close_pl = pl
                break
        chk.check(close_pl == b"\x03\xe8", f"bf-bridge-ws: close echo ({close_pl!r})")
        chk.check(ws_wait_closed(sock, 4.0), "bf-bridge-ws: socket not closed after close")
        sock.close()

        # Неверный handshake (без ключа) -> 400.
        bad = socket.create_connection(("127.0.0.1", port), timeout=3.0)
        bad.settimeout(3.0)
        bad.sendall(b"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\n"
                    b"Connection: Upgrade\r\n\r\n")
        bad_resp = b""
        try:
            while b"\r\n\r\n" not in bad_resp:
                chunk = bad.recv(1024)
                if not chunk:
                    break
                bad_resp += chunk
        except socket.timeout:
            pass
        chk.check(b"HTTP/1.1 400 Bad Request" in bad_resp,
                  f"bf-bridge-ws: missing key not rejected ({bad_resp[:80]!r})")
        bad.close()

        # T-214: неизвестный subprotocol -> 400 до апгрейда.
        sock_badp, resp_badp, _accept_badp = ws_handshake(port, protocol="foo")
        chk.check("HTTP/1.1 400 Bad Request" in resp_badp,
                  f"bf-bridge-ws: unknown subprotocol not rejected ({resp_badp[:120]!r})")
        sock_badp.close()

        # T-214: несколько токенов -> выбирается binary ровно один раз.
        sock_multi, resp_multi, accept_multi = ws_handshake(port, protocol="foo, binary, bar")
        chk.check("HTTP/1.1 101 Switching Protocols" in resp_multi and
                  accept_multi in resp_multi and
                  "Sec-WebSocket-Protocol: binary\r\n" in resp_multi and
                  resp_multi.lower().count("sec-websocket-protocol:") == 1,
                  f"bf-bridge-ws: multi-subprotocol failed ({resp_multi[:160]!r})")
        sock_multi.close()

        # T-214: клиент без subprotocol продолжает работать, заголовок не добавляется.
        sock_plain, resp_plain, accept_plain = ws_handshake(port)
        chk.check("HTTP/1.1 101 Switching Protocols" in resp_plain and
                  accept_plain in resp_plain and
                  "sec-websocket-protocol" not in resp_plain.lower(),
                  f"bf-bridge-ws: no-subprotocol client failed ({resp_plain[:160]!r})")
        reader_plain = WsReader(sock_plain)
        sock_plain.sendall(ws_client_frame(0x2, msp_v1_request(1)))
        r = ws_wait_msp(sock_plain, reader_plain, 1)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) == 3,
                  f"bf-bridge-ws: no-subprotocol MSP failed ({r!r})")
        sock_plain.close()

        # Переподключение WebSocket после close (снова как браузер).
        sock2, resp2, accept2 = ws_handshake(port, protocol="binary",
                                             origin="https://app.betaflight.com")
        chk.check("HTTP/1.1 101 Switching Protocols" in resp2 and accept2 in resp2 and
                  "Sec-WebSocket-Protocol: binary\r\n" in resp2,
                  f"bf-bridge-ws: reconnect failed ({resp2[:80]!r})")
        reader2 = WsReader(sock2)
        sock2.sendall(ws_client_frame(0x2, msp_v1_request(1)))
        r = ws_wait_msp(sock2, reader2, 1)
        chk.check(r is not None and r[0] == 0x3E and len(r[1]) == 3,
                  f"bf-bridge-ws: MSP after reconnect failed ({r!r})")
        sock2.close()

        chk.check(sp.wait_for("BF_BRIDGE_STOP", 20.0), "bf-bridge-ws: bridge stop not logged")
    except OSError as exc:
        chk.check(False, f"bf-bridge-ws: WS/TCP failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"bf-bridge-ws rc={rc}")
    chk.check("SCENARIO name=bf-bridge-bg" in out, "bf-bridge-ws: scenario log missing")
    chk.check("BF_BRIDGE_ERROR" not in out, "bf-bridge-ws: unexpected bridge error")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "bf-bridge-ws: nan/dropped")
    chk.check(extract_field(out, "bf_bridge") == "stopped",
              f"bf-bridge-ws: bf_bridge={extract_field(out, 'bf_bridge')} (want stopped)")


def run_bf_bridge_tabs_e2e(chk: Checker, app: str, work: Path) -> None:
    """T-147: вкладки Configurator (режимы/моторы/приёмник/CLI) не зависают."""
    sub = work / "bf_bridge_tabs"
    sub.mkdir(parents=True, exist_ok=True)
    sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-tabs",
                     "--width", "640", "--height", "360", "--no-save",
                     "--bf-bridge-port", "0"], sub)
    port = bf_bridge_extract_port("", 20.0, sp)
    chk.check(port > 0, f"bf-bridge-tabs: start not logged (port={port})")
    if port <= 0:
        sp.finish(timeout=10.0)
        return
    cmds = [1, 2, 3, 4, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112,
            113, 114, 115, 116, 117, 118, 119, 120, 121, 122, 123, 124, 125, 126,
            127, 128, 129, 130, 131, 132, 133, 134, 139]
    must_ok = [1, 2, 3, 4, 101, 104, 105, 111, 112, 116, 117, 119, 124, 125, 126, 128, 129, 130, 131, 134, 139]
    try:
        sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
        sock.settimeout(0.2)
        got = msp_collect_burst(sock, cmds, timeout=6.0)
        chk.check(len(got) >= len(cmds),
                  f"bf-bridge-tabs: not all tab requests answered ({len(got)}/{len(cmds)})")
        missing = [c for c in cmds if c not in got]
        chk.check(not missing, f"bf-bridge-tabs: unanswered commands {missing}")
        bad = [c for c in must_ok if c not in got or got[c][0] != 0x3E]
        chk.check(not bad, f"bf-bridge-tabs: expected MSP replies missing/error {bad}")
        chk.check(101 in got and len(got[101][1]) >= 8, "bf-bridge-tabs: MSP_STATUS payload")
        # T-003-esc_simulation_bluejay: Motors tab видит use_dshot_telemetry=1 и MSP 139.
        if 131 in got:
            p131 = got[131][1]
            chk.check(len(p131) == 10 and p131[6] == 4 and p131[7] == 14 and p131[8] == 1,
                      f"bf-bridge-tabs: MSP_MOTOR_CONFIG T-003 fields {p131.hex()}")
        if 139 in got:
            p139 = got[139][1]
            chk.check(len(p139) == 53 and p139[0] == 4,
                      f"bf-bridge-tabs: MSP_MOTOR_TELEMETRY len/count {len(p139)}/{p139[:1].hex()}")
            if len(p139) == 53 and p139[0] == 4:
                inv = [int.from_bytes(p139[1 + i * 13 + 4:1 + i * 13 + 6], "little")
                       for i in range(4)]
                temps = [p139[1 + i * 13 + 6] for i in range(4)]
                rpms = [int.from_bytes(p139[1 + i * 13:1 + i * 13 + 4], "little")
                        for i in range(4)]
                # В меню (сценарий вкладок) fc_step ещё не тикал -> телеметрия
                # не эмитилась (100.00% Err); после полётных тиков invalidPct=0
                # и температура от ESC (полная цепочка — test_fc_sitl_bf_bridge).
                active = all(v == 0 for v in inv)
                inactive = all(v == 10000 for v in inv)
                chk.check(active or inactive,
                          f"bf-bridge-tabs: MOTOR_TELEMETRY invalidPct mixed: {inv}")
                if active:
                    chk.check(all(t > 0 for t in temps),
                              f"bf-bridge-tabs: MOTOR_TELEMETRY temp missing: {temps}")
                chk.check(all(r >= 0 for r in rpms),
                          f"bf-bridge-tabs: MOTOR_TELEMETRY rpm invalid: {rpms}")
        if 134 in got:
            chk.check(len(got[134][1]) == 13 and got[134][1][0] == 4,
                      "bf-bridge-tabs: MSP_ESC_SENSOR_DATA count=4")
        # CLI-вкладка: вход, version, diff all (длинный ответ).
        sock.sendall(b"#")
        data = sock_read_until(sock, b"Entering CLI Mode", timeout=4.0)
        chk.check(b"Entering CLI Mode" in data, f"bf-bridge-tabs: CLI not entered ({data[:64]!r})")
        data = sock_read_until(sock, b"# ", timeout=4.0, start=data)
        chk.check(b"# " in data, f"bf-bridge-tabs: CLI prompt missing ({data[:120]!r})")
        sock.sendall(b"version\r\n")
        data = sock_read_until(sock, b"# ", timeout=4.0)
        chk.check(b"Betaflight" in data and b"4.5.1" in data,
                  f"bf-bridge-tabs: CLI version failed ({data[:120]!r})")
        sock.sendall(b"diff all\r\n")
        data = sock_read_until(sock, b"# ", timeout=6.0)
        chk.check(b"board_name SITL" in data and b"save" in data,
                  f"bf-bridge-tabs: CLI diff all failed ({data[:120]!r})")
        # Пока CLI активен, MSP-вкладки не должны блокировать процесс.
        sock.sendall(b"exit\r\n")
        data = sock_read_until(sock, b"Rebooting", timeout=4.0)
        chk.check(b"Rebooting" in data or sp.wait_for("BF_BRIDGE_REBOOT", 4.0),
                  "bf-bridge-tabs: CLI exit/reboot not acknowledged")
        chk.check(sp.wait_for("BF_BRIDGE_STOP", 10.0),
                  "bf-bridge-tabs: bridge stop not logged")
        sock.close()
    except OSError as exc:
        chk.check(False, f"bf-bridge-tabs: TCP failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"bf-bridge-tabs rc={rc}")
    chk.check("SCENARIO name=bf-bridge-tabs" in out, "bf-bridge-tabs: scenario log missing")
    chk.check("BF_BRIDGE_ERROR" not in out, "bf-bridge-tabs: unexpected bridge error")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "bf-bridge-tabs: nan/dropped")


def bf_bridge_save_verify_pitch(chk: Checker, sock: socket.socket, tag: str) -> bytes:
    sock.sendall(b"#")
    data = sock_read_until(sock, b"Entering CLI Mode", timeout=4.0)
    chk.check(b"Entering CLI Mode" in data, f"{tag}: CLI not entered ({data[:64]!r})")
    data = sock_read_until(sock, b"# ", timeout=4.0, start=data)
    chk.check(b"# " in data, f"{tag}: CLI prompt missing ({data[:120]!r})")
    sock.sendall(b"get p_pitch\r\n")
    data = sock_read_until(sock, b"# ", timeout=4.0)
    chk.check(b"p_pitch" in data and b"77" in data,
              f"{tag}: p_pitch=77 not persisted ({data[:160]!r})")
    return data


def _wait_line_count(sp: StreamProc, needle: str, count: int, timeout: float) -> bool:
    deadline = time.time() + timeout
    while time.time() < deadline:
        if sum(1 for ln in sp.lines if needle in ln) >= count:
            return True
        time.sleep(0.05)
    return sum(1 for ln in sp.lines if needle in ln) >= count


def _nvm_path_for_app(app: str) -> Path:
    """T-162: NVM BF-настроек — betaflight_eeprom.bin рядом с mt_app.exe."""
    return Path(app).resolve().parent / "betaflight_eeprom.bin"


def run_bf_bridge_save_e2e(chk: Checker, app: str, work: Path) -> None:
    """T-147/T-162: CLI save/reboot, MSP_EEPROM_WRITE+MSP_SET_REBOOT (Save and
    Reboot без зависания), NVM рядом с exe, restart и повреждённый файл."""
    sub = work / "bf_bridge_save"
    sub.mkdir(parents=True, exist_ok=True)
    settings = sub / "settings_ui.json"
    nvm = _nvm_path_for_app(app)
    for p in (nvm, Path(str(nvm) + ".tmp")):
        if p.exists():
            p.unlink()
    try:
        sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-save",
                         "--frames", "400", "--width", "640", "--height", "360",
                         "--settings", str(settings), "--bf-bridge-port", "0"], sub)
        port = bf_bridge_extract_port("", 20.0, sp)
        chk.check(port > 0, f"bf-bridge-save: start not logged (port={port})")
        chk.check("BF_NVM path=" in sp.seen and "enabled=1" in sp.seen,
                  f"bf-bridge-save: NVM not enabled in log: {sp.seen[:200]!r}")
        chk.check(str(nvm).replace("\\", "/").lower() in sp.seen.replace("\\", "/").lower(),
                  f"bf-bridge-save: NVM path not next to exe (want {nvm})")
        if port <= 0:
            sp.finish(timeout=10.0)
            return
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
            sock.settimeout(0.2)
            r = msp_wait_reply(sock, 1)
            chk.check(r is not None and r[0] == 0x3E, f"bf-bridge-save: API before save ({r!r})")
            sock.sendall(b"#")
            data = sock_read_until(sock, b"Entering CLI Mode", timeout=4.0)
            chk.check(b"Entering CLI Mode" in data, f"bf-bridge-save: CLI not entered ({data[:64]!r})")
            data = sock_read_until(sock, b"# ", timeout=4.0, start=data)
            chk.check(b"# " in data, f"bf-bridge-save: CLI prompt missing ({data[:120]!r})")
            sock.sendall(b"set p_pitch = 77\r\n")
            data = sock_read_until(sock, b"# ", timeout=4.0)
            chk.check(b"# " in data, f"bf-bridge-save: set not completed ({data[:120]!r})")
            sock.sendall(b"save\r\n")
            data = sock_read_until(sock, b"Rebooting", timeout=4.0)
            chk.check(b"Rebooting" in data or b"# saving" in data,
                      f"bf-bridge-save: save not acknowledged ({data[:160]!r})")
            chk.check(sp.wait_for("BF_BRIDGE_REBOOT requested=1", 6.0),
                      "bf-bridge-save: reboot not logged")
            chk.check(sp.wait_for("BF_NVM_SAVED", 6.0),
                      "bf-bridge-save: NVM snapshot not stored")
            chk.check(sp.wait_for("BF_NVM_LOAD", 6.0),
                      "bf-bridge-save: NVM not reloaded after reboot")
            time.sleep(0.2)
            r = msp_wait_reply(sock, 1, timeout=5.0)
            chk.check(r is not None and r[0] == 0x3E,
                      f"bf-bridge-save: no MSP reply after reboot (hang?) ({r!r})")
            # T-162: «Save and Reboot» как в Configurator 10.9:
            # MSP_EEPROM_WRITE -> MSP_SET_REBOOT, без зависания mspRebootFn.
            r = msp_wait_reply(sock, 250, timeout=4.0)
            chk.check(r is not None and r[0] == 0x3E,
                      f"bf-bridge-save: MSP_EEPROM_WRITE failed ({r!r})")
            r = msp_wait_reply(sock, 68, timeout=4.0)
            chk.check(r is not None and r[0] == 0x3E,
                      f"bf-bridge-save: MSP_SET_REBOOT failed/hung ({r!r})")
            chk.check(_wait_line_count(sp, "BF_BRIDGE_REBOOT", 2, 6.0),
                      "bf-bridge-save: MSP reboot not applied (mspRebootFn hang?)")
            time.sleep(0.2)
            r = msp_wait_reply(sock, 1, timeout=5.0)
            chk.check(r is not None and r[0] == 0x3E,
                      f"bf-bridge-save: no MSP reply after Save and Reboot ({r!r})")
            bf_bridge_save_verify_pitch(chk, sock, "bf-bridge-save reboot")
            sock.close()
        except OSError as exc:
            chk.check(False, f"bf-bridge-save: TCP failed: {exc}")
        rc, out = sp.finish(timeout=30.0)
        chk.check(rc == 0, f"bf-bridge-save rc={rc}")
        chk.check("SCENARIO name=bf-bridge-save" in out, "bf-bridge-save: scenario log missing")
        chk.check("BF_BRIDGE_ERROR" not in out, "bf-bridge-save: unexpected bridge error")
        chk.check("nan=0" in out and "ui_dropped=0" in out, "bf-bridge-save: nan/dropped")
        chk.check(nvm.is_file() and nvm.stat().st_size > 0,
                  f"bf-bridge-save: NVM file missing/empty: {nvm}")
        chk.check(not Path(str(nvm) + ".tmp").exists(),
                  "bf-bridge-save: temp NVM file left after atomic write")

        # Второй запуск приложения из ДРУГОГО CWD: настройки переживают restart.
        sub2 = sub / "other_cwd"
        sub2.mkdir(parents=True, exist_ok=True)
        settings2 = sub2 / "settings_ui.json"
        sp2 = StreamProc([app, "--headless", "--scenario", "bf-bridge-save", "--frames", "150",
                          "--width", "640", "--height", "360",
                          "--settings", str(settings2), "--bf-bridge-port", "0"], sub2)
        port2 = bf_bridge_extract_port("", 20.0, sp2)
        chk.check(port2 > 0, f"bf-bridge-save restart: start not logged (port={port2})")
        if port2 > 0:
            try:
                sock2 = socket.create_connection(("127.0.0.1", port2), timeout=3.0)
                sock2.settimeout(0.2)
                r = msp_wait_reply(sock2, 1)
                chk.check(r is not None and r[0] == 0x3E,
                          f"bf-bridge-save restart: API failed ({r!r})")
                bf_bridge_save_verify_pitch(chk, sock2, "bf-bridge-save restart")
                sock2.close()
            except OSError as exc:
                chk.check(False, f"bf-bridge-save restart: TCP failed: {exc}")
        rc2, out2 = sp2.finish(timeout=30.0)
        chk.check("BF_NVM_LOAD" in out2, "bf-bridge-save restart: NVM not loaded")
        chk.check(rc2 == 0, f"bf-bridge-save restart rc={rc2}")

        # T-162: повреждённый файл NVM — не падаем, дефолты, затем перезапись.
        nvm.write_bytes(b"NOT-A-VALID-BF-NVM" * 64)
        sp3 = StreamProc([app, "--headless", "--scenario", "bf-bridge-save", "--frames", "150",
                          "--width", "640", "--height", "360",
                          "--settings", str(settings2), "--bf-bridge-port", "0"], sub2)
        port3 = bf_bridge_extract_port("", 20.0, sp3)
        chk.check(port3 > 0, f"bf-bridge-save corrupt: start not logged (port={port3})")
        if port3 > 0:
            try:
                sock3 = socket.create_connection(("127.0.0.1", port3), timeout=3.0)
                sock3.settimeout(0.2)
                r = msp_wait_reply(sock3, 1)
                chk.check(r is not None and r[0] == 0x3E,
                          f"bf-bridge-save corrupt: API failed ({r!r})")
                sock3.sendall(b"#")
                data = sock_read_until(sock3, b"Entering CLI Mode", timeout=4.0)
                data = sock_read_until(sock3, b"# ", timeout=4.0, start=data)
                sock3.sendall(b"get p_pitch\r\n")
                data = sock_read_until(sock3, b"# ", timeout=4.0)
                m = re.search(rb"p_pitch = (\d+)", data)
                chk.check(m is not None and m.group(1) != b"77",
                          f"bf-bridge-save corrupt: p_pitch not reset to default ({data[:160]!r})")
                sock3.sendall(b"set p_pitch = 66\r\n")
                sock3.sendall(b"save\r\n")
                chk.check(sp3.wait_for("BF_NVM_SAVED", 6.0),
                          "bf-bridge-save corrupt: NVM not rewritten after corrupt load")
                sock3.close()
            except OSError as exc:
                chk.check(False, f"bf-bridge-save corrupt: TCP failed: {exc}")
        rc3, out3 = sp3.finish(timeout=30.0)
        chk.check(rc3 == 0, f"bf-bridge-save corrupt rc={rc3}")
        chk.check("BF_BRIDGE_ERROR" not in out3, "bf-bridge-save corrupt: bridge error")
        chk.check(nvm.is_file() and nvm.read_bytes()[:4] == b"MTBF",
                  "bf-bridge-save corrupt: rewritten NVM has no MTBF header")
    finally:
        for p in (nvm, Path(str(nvm) + ".tmp")):
            if p.exists():
                try:
                    p.unlink()
                except OSError:
                    pass


def run_rx_always_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-162: физический RC-вход обновляется всегда (меню, пауза, неактивное
    и свёрнутое окно), а полётный тик/FC при этом не идёт; возврат в полёт
    не сломан."""
    preset5 = str(Path(args.presets_dir) / "drone_5_freestyle.json")
    base = [app, "--headless", "--scenario", "rx-always", "--width", "640",
            "--height", "360", "--no-save", "--level", str(args.level),
            "--preset", preset5]

    def go(frames: int) -> str:
        r = run(base + ["--frames", str(frames)], work, timeout=120)
        chk.check(r.returncode == 0,
                  f"rx-always f{frames} rc={r.returncode}: {r.stderr.strip()}")
        return r.stdout

    # 1) Меню/загрузка (до первого полётного тика): вход поступает,
    #    полётного тика нет.
    out20 = go(20)
    chk.check(extract_field(out20, "frame_scene") == "0" and
              _num(out20, "flight_ticks") == 0 and _num(out20, "hid_ticks") == 0,
              f"rx-always menu: flight tick went (scene={extract_field(out20, 'frame_scene')} "
              f"flight={_num(out20, 'flight_ticks')} hid={_num(out20, 'hid_ticks')})")
    chk.check(extract_field(out20, "rc_thr_us") == "1700" and
              int(extract_field(out20, "rc_roll_us") or "0") > 1500 and
              (_num(out20, "hid_live_ticks") or 0) > 0,
              f"rx-always menu: input not updated (thr={extract_field(out20, 'rc_thr_us')} "
              f"roll={extract_field(out20, 'rc_roll_us')} "
              f"live={extract_field(out20, 'hid_live_ticks')})")
    chk.check("RC_LIVE" in out20, "rx-always menu: RC_LIVE log missing")

    # 2) Пауза (кадры 63/65, до возврата в полёт на 66): вход меняется и
    #    обновляется, полётный тик и FC-хеш заморожены.
    out63 = go(63)
    out65 = go(65)
    chk.check("ui_screen=pause" in out63 and "ui_screen=pause" in out65,
              "rx-always pause: not paused at frames 63/65")
    chk.check(extract_field(out63, "rc_thr_us") == "1120" and
              extract_field(out65, "rc_thr_us") == "1120" and
              int(extract_field(out65, "rc_yaw_us") or "0") > 1500,
              f"rx-always pause: input not active (thr={extract_field(out65, 'rc_thr_us')} "
              f"yaw={extract_field(out65, 'rc_yaw_us')})")
    chk.check(_num(out63, "ticks") == _num(out65, "ticks") and
              _num(out63, "flight_ticks") == _num(out65, "flight_ticks") and
              _num(out63, "hid_ticks") == _num(out65, "hid_ticks") and
              extract_field(out63, "cp_hash") == extract_field(out65, "cp_hash") and
              extract_field(out63, "fc_hash") == extract_field(out65, "fc_hash"),
              "rx-always pause: flight/FC ticked while paused")
    chk.check((_num(out65, "hid_live_ticks") or 0) > (_num(out63, "hid_live_ticks") or 0),
              f"rx-always pause: live input ticks did not advance "
              f"({_num(out63, 'hid_live_ticks')} -> {_num(out65, 'hid_live_ticks')})")
    chk.check("RC_LIVE screen=pause" in out63, "rx-always pause: RC_LIVE screen=pause missing")

    # 3) Возврат в полёт после паузы (frame 66..73).
    out70 = go(70)
    chk.check("ui_screen=flight" in out70 and
              "SCREEN from=pause to=flight" in out70 and "RESUME" in out70,
              "rx-always resume: pause->flight not reached")
    chk.check((_num(out70, "flight_ticks") or 0) > (_num(out65, "flight_ticks") or 0) and
              _num(out70, "ticks") == _num(out70, "flight_ticks"),
              f"rx-always resume: flight ticks did not resume "
              f"({_num(out65, 'flight_ticks')} -> {_num(out70, 'flight_ticks')})")

    # 4) Неактивное окно (focus_lost, кадры 80..99): вход обновляется, тик стоит.
    out85 = go(85)
    out95 = go(95)
    chk.check("WINDOW_STATE state=focus_lost" in out85 and
              extract_field(out85, "rc_thr_us") == "1350" and
              extract_field(out95, "rc_thr_us") == "1350",
              f"rx-always focus_lost: input not updated "
              f"(thr={extract_field(out95, 'rc_thr_us')})")
    chk.check(_num(out85, "ticks") == _num(out95, "ticks") and
              _num(out85, "hid_ticks") == _num(out95, "hid_ticks") and
              extract_field(out85, "cp_hash") == extract_field(out95, "cp_hash") and
              extract_field(out85, "fc_hash") == extract_field(out95, "fc_hash"),
              "rx-always focus_lost: flight/FC ticked while window inactive")
    chk.check((_num(out95, "hid_live_ticks") or 0) > (_num(out85, "hid_live_ticks") or 0),
              f"rx-always focus_lost: live input ticks did not advance "
              f"({_num(out85, 'hid_live_ticks')} -> {_num(out95, 'hid_live_ticks')})")
    chk.check("RC_LIVE screen=pause focus=0" in out85,
              "rx-always focus_lost: RC_LIVE focus=0 log missing")

    # 5) Свёрнутое окно (minimized, кадры 100..109) и возврат active.
    out105 = go(105)
    chk.check("WINDOW_STATE state=minimized" in out105 and
              extract_field(out105, "rc_thr_us") == "1600" and
              int(extract_field(out105, "rc_roll_us") or "0") > 1850 and
              "RC_LIVE screen=pause focus=1 minimized=1" in out105,
              f"rx-always minimized: input not updated (thr={extract_field(out105, 'rc_thr_us')} "
              f"roll={extract_field(out105, 'rc_roll_us')})")
    out120 = go(120)
    chk.check("WINDOW_STATE state=active" in out120 and
              "ui_screen=pause" in out120 and
              extract_field(out120, "rc_thr_us") == "1600",
              "rx-always active: state/input after restore wrong")



def run_rx_bridge_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-164: RC-вход виден Configurator по MSP_RC в меню, неактивном и
    свёрнутом окне (без полётного тика/фокуса)."""
    sp = StreamProc([app, "--headless", "--scenario", "rx-bridge", "--frames", "360",
                     "--width", "640", "--height", "360", "--no-save",
                     "--bf-bridge-port", "0"], work)
    port = bf_bridge_extract_port("", 20.0, sp)
    chk.check(port > 0, f"rx-bridge: start not logged (port={port})")
    if port <= 0:
        sp.finish(timeout=10.0)
        return
    try:
        sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
        sock.settimeout(0.2)
        r = msp_wait_reply(sock, 1)
        chk.check(r is not None and r[0] == 0x3E, f"rx-bridge: API failed ({r!r})")
        menu_seen = set()
        deadline = time.time() + 2.0
        while time.time() < deadline and len(menu_seen) < 2:
            ch = _msp_rc_channels(sock)
            if ch:
                menu_seen.add(ch[0])
            time.sleep(0.15)
        chk.check(any(abs(v - 1750) <= 10 for v in menu_seen) and
                  any(abs(v - 1250) <= 10 for v in menu_seen),
                  f"rx-bridge: menu MSP_RC roll not updating ({sorted(menu_seen)})")
        # В неактивном окне (focus_lost, кадры 120..199) MSP_RC продолжает меняться.
        end = time.time() + 4.0
        while time.time() < end and not any("WINDOW_STATE state=focus_lost" in ln for ln in sp.lines):
            time.sleep(0.05)
        chk.check(any("WINDOW_STATE state=focus_lost" in ln for ln in sp.lines),
                  "rx-bridge: focus_lost state not reached")
        fl_vals = []
        end = time.time() + 1.3
        while time.time() < end:
            ch = _msp_rc_channels(sock)
            if ch:
                fl_vals.append(ch[0])
            time.sleep(0.12)
        chk.check(any(v != fl_vals[0] for v in fl_vals[1:]) if fl_vals else False,
                  f"rx-bridge: MSP_RC frozen while window inactive ({fl_vals})")
        # Свёрнутое окно (minimized, кадры 200..279): тоже обновляется.
        end = time.time() + 4.0
        while time.time() < end and not any("WINDOW_STATE state=minimized" in ln for ln in sp.lines):
            time.sleep(0.05)
        min_vals = []
        end = time.time() + 1.2
        while time.time() < end:
            ch = _msp_rc_channels(sock)
            if ch:
                min_vals.append(ch[0])
            time.sleep(0.12)
        chk.check(any(v != min_vals[0] for v in min_vals[1:]) if min_vals else False,
                  f"rx-bridge: MSP_RC frozen while window minimized ({min_vals})")
        sock.close()
    except OSError as exc:
        chk.check(False, f"rx-bridge: TCP failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"rx-bridge rc={rc}")
    chk.check("SCENARIO name=rx-bridge" in out, "rx-bridge: scenario log missing")
    chk.check("BF_BRIDGE_ERROR" not in out, "rx-bridge: unexpected bridge error")
    chk.check("nan=0" in out, "rx-bridge: nan != 0")


def run_bf_configurator_persist_e2e(chk: Checker, app: str, work: Path) -> None:
    """T-164: Configurator-подобное сохранение режимов/OSD/шрифта OSD ->
    Save and Reboot -> перезапуск mt_app: значения и шрифт MAX7456 применяются."""
    import struct
    sub = work / "bf_cfg_persist"
    sub.mkdir(parents=True, exist_ok=True)
    nvm = _nvm_path_for_app(app)
    osd_font = nvm.with_name("betaflight_osd_font.bin")
    for p in (nvm, Path(str(nvm) + ".tmp"), osd_font, Path(str(osd_font) + ".tmp")):
        if p.exists():
            p.unlink()
    glyph = bytes(0xC0 + (i & 0x3F) for i in range(54))
    # video_system=1 (PAL), units=1, rssi_alarm=45 — как Configurator для аналогового MAX7456.
    osd_payload = (bytes([0xFF, 1, 1, 45]) + struct.pack("<HHH", 1100, 0, 100) +
                   struct.pack("<H", 0xFFFF) + struct.pack("<I", 0xFFFF) +
                   bytes([1, 0, 0, 0, 0]))
    try:
        sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-save",
                         "--frames", "700", "--width", "640", "--height", "360",
                         "--settings", str(sub / "settings_ui.json"),
                         "--bf-bridge-port", "0"], sub)
        port = bf_bridge_extract_port("", 20.0, sp)
        chk.check(port > 0, f"cfg-persist: start not logged (port={port})")
        if port > 0:
            try:
                sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
                sock.settimeout(0.2)
                r = msp_wait_reply(sock, 1)
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: API failed ({r!r})")
                # Режим (MSP_SET_MODE_RANGE 35), OSD (MSP_SET_OSD_CONFIG 85),
                # глиф шрифта (MSP_OSD_CHAR_WRITE 87) — как Configurator.
                r = msp_send_payload(sock, 35, bytes([1, 1, 0, 40, 48, 0, 0]))
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: SET_MODE_RANGE ({r!r})")
                r = msp_send_payload(sock, 85, osd_payload)
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: SET_OSD_CONFIG ({r!r})")
                r = msp_send_payload(sock, 87, bytes([0]) + glyph)
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: OSD_CHAR_WRITE ({r!r})")
                mr = msp_wait_reply(sock, 34)
                chk.check(mr is not None and mr[0] == 0x3E and
                          mr[1][4:8] == bytes([1, 0, 40, 48]),
                          f"cfg-persist: mode range RAM ({mr!r})")
                orp = msp_wait_reply(sock, 84)
                chk.check(orp is not None and orp[0] == 0x3E and
                          orp[1][2] == 1 and orp[1][3] == 45,
                          f"cfg-persist: OSD config RAM ({orp!r})")
                chk.check(orp is not None and orp[0] == 0x3E and orp[1][1] == 1 and
                          (orp[1][0] & 0x31) == 0x31 and (orp[1][0] & 0x48) == 0,
                          f"cfg-persist: OSD config not analog PAL MAX7456 ({orp!r})")
                r = msp_wait_reply(sock, 250)
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: EEPROM_WRITE ({r!r})")
                chk.check(sp.wait_for("BF_NVM_SAVED", 6.0),
                          "cfg-persist: BF_NVM_SAVED missing")
                chk.check(sp.wait_for("BF_OSD_FONT_SAVED", 6.0),
                          "cfg-persist: BF_OSD_FONT_SAVED missing")
                r = msp_wait_reply(sock, 68)
                chk.check(r is not None and r[0] == 0x3E, f"cfg-persist: SET_REBOOT ({r!r})")
                chk.check(sp.wait_for("BF_BRIDGE_REBOOT requested=1", 6.0),
                          "cfg-persist: reboot not logged")
                time.sleep(0.4)
                r = msp_wait_reply(sock, 1, timeout=5.0)
                chk.check(r is not None and r[0] == 0x3E,
                          f"cfg-persist: no MSP after Save and Reboot ({r!r})")
                sock.close()
            except OSError as exc:
                chk.check(False, f"cfg-persist: TCP failed: {exc}")
        rc, out = sp.finish(timeout=30.0)
        chk.check(rc == 0, f"cfg-persist rc={rc}")
        chk.check("BF_BRIDGE_ERROR" not in out, "cfg-persist: unexpected bridge error")
        chk.check(nvm.is_file() and nvm.read_bytes()[:4] == b"MTBF",
                  "cfg-persist: NVM missing/not MTBF")
        chk.check(osd_font.is_file() and osd_font.read_bytes()[:4] == b"MTFO",
                  "cfg-persist: OSD font NVM file missing/not MTFO")

        # Перезапуск приложения из другого CWD: настройки и шрифт применяются.
        sub2 = sub / "restart"
        sub2.mkdir(parents=True, exist_ok=True)
        sp2 = StreamProc([app, "--headless", "--scenario", "bf-bridge-save",
                          "--frames", "500", "--width", "640", "--height", "360",
                          "--settings", str(sub2 / "settings_ui.json"),
                          "--bf-bridge-port", "0"], sub2)
        port2 = bf_bridge_extract_port("", 20.0, sp2)
        chk.check(port2 > 0, f"cfg-persist restart: start not logged (port={port2})")
        if port2 > 0:
            try:
                sock2 = socket.create_connection(("127.0.0.1", port2), timeout=3.0)
                sock2.settimeout(0.2)
                r = msp_wait_reply(sock2, 1)
                chk.check(r is not None and r[0] == 0x3E,
                          f"cfg-persist restart: API failed ({r!r})")
                mr = msp_wait_reply(sock2, 34)
                chk.check(mr is not None and mr[0] == 0x3E and
                          mr[1][4:8] == bytes([1, 0, 40, 48]),
                          f"cfg-persist restart: mode range not loaded ({mr!r})")
                orp = msp_wait_reply(sock2, 84)
                chk.check(orp is not None and orp[0] == 0x3E and
                          orp[1][2] == 1 and orp[1][3] == 45,
                          f"cfg-persist restart: OSD config not loaded ({orp!r})")
                chk.check(orp is not None and orp[0] == 0x3E and orp[1][1] == 1 and
                          (orp[1][0] & 0x31) == 0x31 and (orp[1][0] & 0x48) == 0,
                          f"cfg-persist restart: OSD analog PAL not persisted ({orp!r})")
                fr = msp_wait_reply(sock2, 36)
                fmask = int.from_bytes(fr[1], "little") if fr is not None and len(fr[1]) == 4 else 0
                chk.check(fr is not None and fr[0] == 0x3E and (fmask & (1 << 18)) != 0,
                          f"cfg-persist restart: FEATURE_OSD bit missing ({fr!r})")
                bi = msp_wait_reply(sock2, 5)
                bids = msp_build_option_ids(bi[1]) if bi is not None and bi[0] == 0x3E else None
                chk.check(bids is not None and 16416 in bids and 16417 not in bids,
                          f"cfg-persist restart: build options OSD_SD missing/HD present ({bids})")
                sock2.close()
            except OSError as exc:
                chk.check(False, f"cfg-persist restart: TCP failed: {exc}")
        rc2, out2 = sp2.finish(timeout=30.0)
        chk.check(rc2 == 0, f"cfg-persist restart rc={rc2}")
        chk.check("BF_NVM_LOAD" in out2, "cfg-persist restart: BF_NVM_LOAD missing")
        chk.check("BF_OSD_FONT_LOAD" in out2,
                  "cfg-persist restart: BF_OSD_FONT_LOAD missing (font not persisted)")
        chk.check("BF_BRIDGE_ERROR" not in out2, "cfg-persist restart: bridge error")
    finally:
        for p in (nvm, Path(str(nvm) + ".tmp"), osd_font, Path(str(osd_font) + ".tmp")):
            if p.exists():
                try:
                    p.unlink()
                except OSError:
                    pass


def run_bf_bridge_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-102 (PP5, Q9): кнопка «Подключить/Отключить» Betaflight Configurator."""
    # betaflight: реальный loopback TCP к живому SITL через кнопку UI.
    sp = StreamProc([app, "--headless", "--scenario", "bf-bridge", "--frames", "180",
                     "--width", "640", "--height", "360", "--no-save",
                     "--bf-bridge-port", "0"], work)
    ok_start = sp.wait_for("BF_BRIDGE_START host=127.0.0.1 port=", 20.0)
    out_now = "".join(sp.lines)
    m = re.search(r"BF_BRIDGE_START host=127\.0\.0\.1 port=(\d+)", out_now)
    port = int(m.group(1)) if m else 0
    chk.check(ok_start and port > 0, f"bf-bridge bf: start not logged (port={port})")
    connected = False
    if port > 0:
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
            sock.settimeout(0.2)
            connected = True
            msp_exchange(chk, sock, 1, b"$M>\x03\x01", "bf-bridge bf API")
            api_ok = False
            sock.sendall(msp_v1_request(2))
            deadline = time.time() + 4.0
            data = b""
            while time.time() < deadline:
                try:
                    chunk = sock.recv(1024)
                except socket.timeout:
                    continue
                if not chunk:
                    break
                data += chunk
                if b"BTFL" in data:
                    api_ok = True
                    break
            chk.check(api_ok, f"bf-bridge bf variant BTFL (got {data[:48]!r})")
            # мост останавливается по второму CONFIRM (кадр 160) -> соединение закрывается
            chk.check(sp.wait_for("BF_BRIDGE_STOP", 8.0),
                      "bf-bridge bf: stop not logged by button")
            closed = False
            deadline = time.time() + 4.0
            while time.time() < deadline:
                try:
                    chunk = sock.recv(1024)
                except socket.timeout:
                    continue
                if not chunk:
                    closed = True
                    break
            chk.check(closed, "bf-bridge bf: client socket not closed on stop")
            sock.close()
        except OSError as exc:
            chk.check(False, f"bf-bridge bf: TCP connect/exchange failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"bf-bridge bf rc={rc}")
    chk.check(connected, "bf-bridge bf: client was not connected")
    chk.check("BF_BRIDGE_CLIENT connected=1" in out, "bf-bridge bf: client connect log missing")
    chk.check("BF_BRIDGE_CLIENT connected=0" in out, "bf-bridge bf: client disconnect log missing")
    chk.check("BF_BRIDGE_ERROR" not in out, "bf-bridge bf: unexpected bridge error")
    chk.check(extract_field(out, "bf_bridge") == "stopped",
              f"bf-bridge bf: summary bf_bridge={extract_field(out, 'bf_bridge')} (want stopped)")
    chk.check(_num(out, "bf_bridge_starts") == 1 and _num(out, "bf_bridge_stops") == 1,
              f"bf-bridge bf: starts={extract_field(out, 'bf_bridge_starts')} "
              f"stops={extract_field(out, 'bf_bridge_stops')} (want 1/1)")
    chk.check((_num(out, "bf_bridge_clients") or 0) >= 1,
              f"bf-bridge bf: clients={extract_field(out, 'bf_bridge_clients')}")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "bf-bridge bf: nan/dropped")

    # Порт занят: Python-слушатель занимает порт -> ошибка и уведомление.
    busy = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    busy.bind(("127.0.0.1", 0))
    busy.listen(1)
    busy_port = busy.getsockname()[1]
    try:
        r = run([app, "--headless", "--scenario", "bf-bridge", "--frames", "60",
                 "--no-save", "--bf-bridge-port", str(busy_port)], work, timeout=60)
    finally:
        busy.close()
    out = r.stdout
    chk.check(r.returncode == 0, f"bf-bridge busy rc={r.returncode}: {r.stderr.strip()}")
    chk.check("BF_BRIDGE_ERROR reason=port_busy" in out,
              f"bf-bridge busy: expected port_busy log, got "
              f"{[ln for ln in out.splitlines() if 'BF_BRIDGE' in ln]}")
    chk.check("BF_BRIDGE_START" not in out, "bf-bridge busy: must not log start")
    chk.check(extract_field(out, "bf_bridge") == "error" and
              _num(out, "bf_bridge_errors") == 1 and
              _num(out, "bf_bridge_starts") == 0,
              f"bf-bridge busy: summary bf_bridge={extract_field(out, 'bf_bridge')} "
              f"errors={extract_field(out, 'bf_bridge_errors')} "
              f"starts={extract_field(out, 'bf_bridge_starts')} (want error/1/0)")

    run_bf_bridge_bg_e2e(chk, app, work)
    run_bf_bridge_ws_e2e(chk, app, work)
    run_bf_bridge_tabs_e2e(chk, app, work)
    run_bf_bridge_save_e2e(chk, app, work)
    run_bf_configurator_persist_e2e(chk, app, work)
    run_rx_bridge_e2e(chk, app, args, work)


def run_e2e(chk: Checker, args: argparse.Namespace, work: Path) -> int:
    app = str(Path(args.app))
    work.mkdir(parents=True, exist_ok=True)
    for stale in ("settings_ui.json", "settings_graphics.json", "settings_audio.json",
                  "settings_esc.json", "settings_hid.json"):
        if (work / stale).exists():
            (work / stale).unlink()

    # 1) stage4: MAIN -> LEVELS (выбор пресета/уровня) -> FLIGHT -> PAUSE ->
    #    модалка выхода -> MAIN.
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e stage4 rc={r.returncode}: {r.stderr.strip()}")
    chk.check("mt_app: OK" in out, "e2e stage4: missing OK")
    chk.check("SCENARIO name=stage4" in out, "e2e stage4: no scenario log")
    chk.check("SCREEN from=main to=levels" in out, "e2e stage4: main->levels")
    chk.check("SCREEN from=levels to=flight" in out, "e2e stage4: levels->flight")
    chk.check("SCREEN from=flight to=pause" in out, "e2e stage4: flight->pause")
    chk.check("SCREEN from=pause to=main" in out, "e2e stage4: pause->main")
    chk.check("REQUEST bits=0x00000003" in out, "e2e stage4: LOAD_LEVEL|START_FLIGHT req")
    chk.check("REQUEST bits=0x00002000" in out, "e2e stage4: TOGGLE_PAUSE req")
    chk.check("REQUEST bits=0x00000010" in out, "e2e stage4: EXIT_FLIGHT req")
    chk.check("MODAL_OPEN modal=2" in out, "e2e stage4: confirm modal not opened")
    chk.check("MODAL_CLOSE modal=2 choice=1" in out, "e2e stage4: modal not confirmed")
    chk.check("FLIGHT_START level=" in out and "race_ring.mtlvl" in out,
              "e2e stage4: race_ring not loaded")
    chk.check("drone_5_freestyle.json" in out, "e2e stage4: 5in preset not applied")
    chk.check("nan=0" in out, "e2e stage4: nan != 0")
    chk.check("ui_screen=main" in out, "e2e stage4: did not return to MAIN")
    # T-148: в меню (MAIN/LEVELS/PAUSE/модалка) сцена не рендерится и полёт не
    # тикает; в FLIGHT — рендер/тик/управление возобновляются.
    chk.check(extract_field(out, "frame_scene") == "0" and
              (_num(out, "menu_frames") or 0) > 0 and
              (_num(out, "scene_frames") or 0) > 0,
              f"e2e stage4: scene/menu frames wrong "
              f"(frame_scene={extract_field(out, 'frame_scene')} "
              f"scene_frames={extract_field(out, 'scene_frames')} "
              f"menu_frames={extract_field(out, 'menu_frames')})")
    st_ticks = _num(out, "ticks")
    st_fticks = _num(out, "flight_ticks")
    chk.check((st_ticks or 0) > 0 and st_ticks == st_fticks and
              st_ticks == _num(out, "hid_ticks") and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              f"e2e stage4: ticks={st_ticks} flight_ticks={st_fticks} "
              f"hid_ticks={_num(out, 'hid_ticks')} "
              f"menu_skip={_num(out, 'menu_skip_ticks')}")
    for need in ("RENDER_MODE scene=0 menu=1 screen=main modal=0",
                 "RENDER_MODE scene=0 menu=1 screen=levels modal=0",
                 "RENDER_MODE scene=1 menu=0 screen=flight modal=0",
                 "RENDER_MODE scene=0 menu=1 screen=pause modal=0",
                 "RENDER_MODE scene=0 menu=1 screen=pause modal=2",
                 "RENDER_MODE scene=0 menu=1 screen=main modal=0"):
        chk.check(need in out, f"e2e stage4: missing '{need}'")
    chk.check("ui_dropped=0" in out, "e2e stage4: UI commands dropped")
    chk.check("ui_overflows=0" in out, "e2e stage4: UI overflow")
    chk.check(_num(out, "ui_requests") == 3, f"e2e stage4: ui_requests={_num(out, 'ui_requests')}")
    chk.check((_num(out, "ui_cmds") or 0) > 0, "e2e stage4: ui_build cmds=0")
    chk.check((_num(out, "ui_texts") or 0) > 0, "e2e stage4: ui_build texts=0")
    chk.check((_num(out, "ui_quads") or 0) > 0, "e2e stage4: ui_build quads=0")
    chk.check(extract_field(out, "ui_hash") not in (None, "0x0000000000000000"),
              "e2e stage4: ui_hash missing/zero")
    chk.check(_num(out, "fc_armed") == 1, "e2e stage4: FC not armed in flight")
    chk.check(extract_field(out, "hid_connected") == "1", "e2e stage4: HID not connected")
    chk.check("cal_required=0" in out and "cal_blocked=0" in out,
              "e2e stage4: T-144 blocked synthetic/test input")
    chk.check(_num(out, "flight_starts") == 1, "e2e stage4: flight_starts != 1")
    chk.check(_num(out, "respawns") == 0, "e2e stage4: respawn happened")
    log_osd("e2e stage4", out, args.fc_backend)
    chk.check(flight_osd_ok(out, args.fc_backend),
              f"e2e stage4: osd_cells={extract_field(out, 'osd_cells')} invalid in flight")
    chk.check(extract_field(out, "osd_hash") not in (None, "0x0000000000000000"),
              "e2e stage4: osd_hash missing/zero")
    chk.check((_num(out, "osd_frames") or 0) > 0, "e2e stage4: osd_frames=0 (OSD not rendered)")
    chk.check((_num(out, "osd_seq") or 0) > 0, "e2e stage4: osd_seq=0 (no OSD telemetry)")
    chk.check(extract_field(out, "osd") == "1", "e2e stage4: osd flag != 1")
    chk.check(extract_field(out, "snr_db") == "40.00" and
              extract_field(out, "snr_fixed") == "1" and
              _num(out, "snr_manual") == 0,
              f"e2e stage4: snr_db={extract_field(out, 'snr_db')} "
              f"snr_fixed={extract_field(out, 'snr_fixed')} "
              f"snr_manual={extract_field(out, 'snr_manual')} (want 40.00/1/0)")
    chk.check("SPAWN " in out and "grounded=1" in out, "e2e stage4: no grounded SPAWN log")
    chk.check("COLLIDERS count=43" in out, "e2e stage4: race_ring colliders not in physics")
    # T-134: единый профиль ADR-040 (FC/RC/IMU/tune=0) и проверочные сценарии
    # без демо-стиков.
    chk.check(extract_field(out, "fc_gyro_model") == "1" and
              extract_field(out, "fc_imu_mode") == "1" and
              extract_field(out, "fc_loop_hz") == "8000" and
              extract_field(out, "fc_tune_zero") == "1",
              "e2e stage4: FC parity defaults wrong "
              f"(gyro={extract_field(out, 'fc_gyro_model')} "
              f"imu={extract_field(out, 'fc_imu_mode')} "
              f"loop={extract_field(out, 'fc_loop_hz')} "
              f"tune_zero={extract_field(out, 'fc_tune_zero')})")
    chk.check(extract_field(out, "demo_sticks") == "0",
              "e2e stage4: demo_sticks marker != 0")
    # T-159: в полёте FOV 110°/tilt 30° реально доходят до rr_camera.
    chk.check(extract_field(out, "cam_fov") == "110.00" and
              extract_field(out, "cam_tilt") == "30.00",
              f"e2e stage4: camera FOV/tilt not applied "
              f"(cam_fov={extract_field(out, 'cam_fov')} "
              f"cam_tilt={extract_field(out, 'cam_tilt')}, want 110.00/30.00)")
    # T-149: загрузка уровня показывает реальные этапы/прогресс 0->100% и завершается полётом.
    validate_load_progress(chk, out, "e2e stage4")

    # 1a2) T-134: проверочный сценарий в полёте (кадр 100) — стики по центру,
    #      газ висения единый (1234 мкс), без демо-стиков; --demo-sticks явно
    #      помечает демо-режим.
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "100",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e stage4-flight rc={r.returncode}: {r.stderr.strip()}")
    chk.check("ui_screen=flight" in out, "e2e stage4-flight: not in FLIGHT at frame 100")
    chk.check(extract_field(out, "frame_scene") == "1" and
              (_num(out, "scene_frames") or 0) > 0 and
              (_num(out, "menu_frames") or 0) > 0 and
              (_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "hid_ticks") or 0) > 0 and
              _num(out, "ticks") == _num(out, "flight_ticks") and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              "e2e stage4-flight: scene/tick mode wrong "
              f"(frame_scene={extract_field(out, 'frame_scene')} "
              f"flight_ticks={_num(out, 'flight_ticks')} "
              f"ticks={_num(out, 'ticks')})")
    chk.check("RENDER_MODE scene=1 menu=0 screen=flight modal=0" in out,
              "e2e stage4-flight: flight render mode log missing")
    chk.check(_num(out, "fc_armed") == 1, "e2e stage4-flight: FC not armed")
    chk.check(extract_field(out, "rc_roll_us") == "1500" and
              extract_field(out, "rc_pitch_us") == "1500" and
              extract_field(out, "rc_yaw_us") == "1500",
              f"e2e stage4-flight: demo sticks present "
              f"(roll={extract_field(out, 'rc_roll_us')} "
              f"pitch={extract_field(out, 'rc_pitch_us')} "
              f"yaw={extract_field(out, 'rc_yaw_us')})")
    chk.check(extract_field(out, "demo_sticks") == "0",
              "e2e stage4-flight: demo_sticks != 0")
    chk.check(extract_field(out, "rc_thr_us") == "1242",
              f"e2e stage4-flight: rc_thr_us={extract_field(out, 'rc_thr_us')} "
              "(want unified hover 1242)")
    chk.check(extract_field(out, "fc_gyro_model") == "1" and
              extract_field(out, "fc_imu_mode") == "1" and
              extract_field(out, "fc_loop_hz") == "8000" and
              extract_field(out, "fc_tune_zero") == "1",
              "e2e stage4-flight: FC parity defaults wrong")
    rd = run([app, "--headless", "--scenario", "stage4", "--frames", "100",
              "--width", "1280", "--height", "720", "--no-save", "--demo-sticks"],
             work, timeout=120)
    outd = rd.stdout
    chk.check(rd.returncode == 0, f"e2e stage4-demo rc={rd.returncode}: {rd.stderr.strip()}")
    chk.check(extract_field(outd, "demo_sticks") == "1",
              "e2e stage4-demo: demo_sticks != 1")
    chk.check(extract_field(outd, "rc_roll_us") != "1500" or
              extract_field(outd, "rc_pitch_us") != "1500" or
              extract_field(outd, "rc_yaw_us") != "1500",
              "e2e stage4-demo: --demo-sticks did not apply demo sticks")

    # 1a3) T-149: выделенная e2e-проверка реального прогресса загрузки уровня:
    #      не константа-заглушка, этапы read/parse/upload/preset/physics/rebind/ready
    #      по порядку, строго растущие проценты, 100% -> FLIGHT_START -> полёт;
    #      повторный запуск даёт идентичную последовательность (детерминизм).
    r = run([app, "--headless", "--scenario", "loading", "--frames", "40",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e loading rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=loading frames=40" in out, "e2e loading: scenario/frames")
    chk.check("SCREEN from=main to=levels" in out, "e2e loading: main->levels")
    chk.check("SCREEN from=levels to=flight" in out, "e2e loading: levels->flight")
    chk.check("ui_screen=flight" in out, "e2e loading: not in FLIGHT after loading")
    chk.check("FLIGHT_START" in out and _num(out, "flight_starts") == 1,
              "e2e loading: flight_start count != 1")
    chk.check((_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "scene_frames") or 0) > 0,
              f"e2e loading: flight did not continue (ticks={_num(out, 'flight_ticks')} "
              f"scene_frames={_num(out, 'scene_frames')})")
    chk.check("nan=0" in out and "ui_dropped=0" in out,
              "e2e loading: nan/dropped")
    validate_load_progress(chk, out, "e2e loading", expect_skipped=True)
    prog1 = parse_load_progress(out)
    r2 = run([app, "--headless", "--scenario", "loading", "--frames", "40",
              "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out2 = r2.stdout
    chk.check(r2.returncode == 0, f"e2e loading repeat rc={r2.returncode}: {r2.stderr.strip()}")
    prog2 = parse_load_progress(out2)
    chk.check(prog1 == prog2 and len(prog1) >= 8,
              f"e2e loading: non-deterministic progress {prog1} != {prog2}")
    chk.check(extract_field(out, "cp_hash") == extract_field(out2, "cp_hash") and
              extract_field(out, "fc_hash") == extract_field(out2, "fc_hash"),
              "e2e loading: final flight hashes differ between identical runs")

    # 1b) T-086 (HR-001-01): выбор пресета/уровня клавиатурой без старта полёта.
    r = run([app, "--headless", "--scenario", "select", "--frames", "40",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e select rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=select" in out, "e2e select: no scenario log")
    chk.check("SCREEN from=main to=levels" in out, "e2e select: main->levels")
    chk.check("SCREEN from=levels to=flight" not in out,
              "e2e select: selection started flight (levels->flight)")
    chk.check("FLIGHT_START" not in out, "e2e select: FLIGHT_START on selection")
    chk.check("REQUEST bits=" not in out, "e2e select: selection emitted start request")
    chk.check("ui_screen=levels" in out, "e2e select: left LEVELS screen")
    chk.check("ui_preset=2" in out and "ui_focus=1" in out,
              "e2e select: keyboard selection did not change preset/level")
    chk.check(_num(out, "flight_starts") == 0, "e2e select: flight_starts != 0")
    chk.check(_num(out, "ui_requests") == 0, "e2e select: ui_requests != 0")

    # 1c) явное подтверждение запускает полёт (bando + 7") и он не падает/респавнится.
    # 7" long-range (1000KV, 7x3.5): для взлёта нужен газ выше 5"-hover (1242 мкс).
    r = run([app, "--headless", "--scenario", "select", "--frames", "300",
             "--width", "1280", "--height", "720", "--no-save",
             "--throttle-us", "1300"], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e select-start rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCREEN from=levels to=flight" in out, "e2e select-start: no flight")
    chk.check(out.count("FLIGHT_START") == 1, "e2e select-start: FLIGHT_START count != 1")
    chk.check("bando.mtlvl" in out and "drone_7_longrange.json" in out,
              "e2e select-start: selected level/preset not applied")
    chk.check("ui_screen=flight" in out, "e2e select-start: not in FLIGHT")
    chk.check(_num(out, "respawns") == 0 and _num(out, "crashes") == 0,
              "e2e select-start: respawn/crash during flight")
    chk.check("nan=0" in out, "e2e select-start: nan != 0")
    sy = extract_float(out, "spawn_y")
    pos_y = extract_float(out, "pos_y")
    vel_y = extract_float(out, "vel_y")
    chk.check(sy is not None and abs(sy - 0.11) < 0.005,
              f"e2e select-start: spawn_y={sy} (want grounded ~0.11 for 7\")")
    chk.check(pos_y is not None and pos_y > 0.5,
              f"e2e select-start: pos_y={pos_y} did not take off / fell")
    chk.check(vel_y is not None and abs(vel_y) < 100.0,
              f"e2e select-start: vel_y={vel_y} non-finite")
    chk.check("COLLIDERS count=204" in out, "e2e select-start: bando colliders not in physics")

    # 1d) T-097 (PP2): одиночный клик по уровню выбирает, двойной — запускает полёт.
    #     Сценарий двойного клика кликает уровень 1 (bando) мышью: если бы одиночный
    #     клик стартовал полёт, загрузился бы уровень 0 (race_ring), а не bando.
    r = run([app, "--headless", "--scenario", "dblclick", "--frames", "160",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e dblclick rc={r.returncode}: {r.stderr.strip()}")
    chk.check("mt_app: OK" in out, "e2e dblclick: missing OK")
    chk.check("SCENARIO name=dblclick" in out, "e2e dblclick: no scenario log")
    chk.check("SCREEN from=main to=levels" in out, "e2e dblclick: main->levels")
    chk.check(out.count("SCREEN from=levels to=flight") == 1,
              "e2e dblclick: levels->flight count != 1")
    chk.check(out.count("FLIGHT_START") == 1, "e2e dblclick: FLIGHT_START count != 1")
    chk.check("FLIGHT_START" in out and "bando.mtlvl" in out,
              "e2e dblclick: double click did not start the selected level 1")
    chk.check("ui_screen=flight" in out, "e2e dblclick: not in FLIGHT")
    chk.check(_num(out, "flight_starts") == 1, "e2e dblclick: flight_starts != 1")
    chk.check(_num(out, "ui_requests") == 1, "e2e dblclick: ui_requests != 1")
    chk.check("nan=0" in out, "e2e dblclick: nan != 0")

    # 2) stage4-bando: выбор пресета 3" и уровня bando через UI; запуск БЕЗ
    #    --frames проверяет дефолтную длину сценария (T-090 / A-005: 140
    #    кадров, чтобы пройти паузу/модалку и вернуться в MAIN).
    r = run([app, "--headless", "--scenario", "stage4-bando",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e bando rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=stage4-bando frames=140" in out,
              f"e2e bando: default frames != 140 ({extract_field(out, 'frames')})")
    chk.check("bando.mtlvl" in out, "e2e bando: bando level not loaded")
    chk.check("drone_3_cinewhoop.json" in out, "e2e bando: 3in preset not applied")
    chk.check("COLLIDERS count=204" in out, "e2e bando: bando colliders not in physics")
    chk.check("SCREEN from=levels to=flight" in out, "e2e bando: no flight")
    chk.check("SCREEN from=flight to=pause" in out, "e2e bando: pause not reached by default")
    chk.check("MODAL_OPEN modal=2" in out, "e2e bando: exit modal not opened")
    chk.check("MODAL_CLOSE modal=2 choice=1" in out, "e2e bando: exit modal not confirmed")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e bando: nan/dropped")
    chk.check("ui_screen=main" in out, "e2e bando: did not return to MAIN")
    chk.check(extract_field(out, "frame_scene") == "0" and
              (_num(out, "scene_frames") or 0) > 0 and
              (_num(out, "menu_frames") or 0) > 0 and
              (_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              "e2e bando: T-148 menu/flight render/tick counters wrong")
    chk.check(_num(out, "flight_starts") == 1, "e2e bando: flight_starts != 1")
    chk.check(_num(out, "fc_armed") == 1, "e2e bando: FC not armed in flight")
    log_osd("e2e bando", out, args.fc_backend)
    chk.check(flight_osd_ok(out, args.fc_backend),
              f"e2e bando: osd_cells={extract_field(out, 'osd_cells')} invalid")
    chk.check(extract_field(out, "osd_hash") not in (None, "0x0000000000000000"),
              "e2e bando: osd_hash missing/zero")
    chk.check((_num(out, "osd_frames") or 0) > 0, "e2e bando: osd_frames=0 (OSD not rendered)")
    chk.check((_num(out, "osd_seq") or 0) > 0, "e2e bando: osd_seq=0 (no OSD telemetry)")
    chk.check(extract_field(out, "osd") == "1", "e2e bando: osd flag != 1")
    chk.check(extract_field(out, "snr_db") == "40.00" and
              extract_field(out, "snr_fixed") == "1",
              f"e2e bando: snr_db={extract_field(out, 'snr_db')} "
              f"snr_fixed={extract_field(out, 'snr_fixed')} (want constant 40.00)")
    chk.check(extract_field(out, "demo_sticks") == "0" and
              extract_field(out, "fc_gyro_model") == "1" and
              extract_field(out, "fc_imu_mode") == "1" and
              extract_field(out, "fc_loop_hz") == "8000" and
              extract_field(out, "fc_tune_zero") == "1",
              "e2e bando: parity defaults/demo marker wrong")

    # 2b) T-096 (HR-002-2c, Q3): вариант C — постоянный SNR и ручное изменение
    #     прямо в полёте: сценарий snr жмёт -1 дБ (50), -1 дБ (54), +1 дБ (70).
    r = run([app, "--headless", "--scenario", "snr", "--frames", "100",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e snr rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=snr frames=100" in out,
              f"e2e snr: scenario/default frames wrong ({extract_field(out, 'frames')})")
    chk.check("SCREEN from=levels to=flight" in out, "e2e snr: no flight")
    chk.check(out.count("SNR_MANUAL") == 3,
              f"e2e snr: SNR_MANUAL count={out.count('SNR_MANUAL')} (want 3)")
    chk.check("SNR_MANUAL snr_db=38.00" in out and "SNR_MANUAL snr_db=39.00" in out and
              "screen=flight" in out,
              "e2e snr: manual SNR logs missing (want 38.00/39.00 in flight)")
    chk.check(extract_field(out, "snr_db") == "39.00" and
              extract_field(out, "snr_set_db") == "39.00",
              f"e2e snr: summary snr_db={extract_field(out, 'snr_db')} "
              f"snr_set_db={extract_field(out, 'snr_set_db')} (want 39.00)")
    chk.check(extract_field(out, "snr_fixed") == "1" and _num(out, "snr_manual") == 3,
              f"e2e snr: snr_fixed={extract_field(out, 'snr_fixed')} "
              f"snr_manual={extract_field(out, 'snr_manual')}")
    chk.check(_num(out, "fc_armed") == 1 and _num(out, "flight_starts") == 1,
              "e2e snr: not in armed flight")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e snr: nan/dropped")

    # 2c) CLI --snr задаёт стартовый постоянный SNR (в т.ч. низкий => шум).
    r = run([app, "--headless", "--frames", "30", "--width", "640", "--height", "360",
             "--level", str(Path(args.level_bando)), "--preset",
             str(Path(args.presets_dir) / "drone_3_cinewhoop.json"),
             "--no-save", "--snr", "25"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e snr-cli rc={r.returncode}: {r.stderr.strip()}")
    chk.check(extract_field(out, "snr_db") == "25.00" and
              extract_field(out, "snr_set_db") == "25.00" and
              extract_field(out, "snr_fixed") == "1",
              f"e2e snr-cli: snr_db={extract_field(out, 'snr_db')} "
              f"snr_set_db={extract_field(out, 'snr_set_db')} (want 25.00)")
    chk.check(extract_field(out, "vtx_snr_db") == "25",
              f"T-186: --snr override should sync UI setting (vtx_snr_db={extract_field(out, 'vtx_snr_db')})")
    chk.check(_num(out, "snr_manual") == 0 and "nan=0" in out, "e2e snr-cli: manual/nan")

    # 3) settings: settings_ui.json (UI-only) + settings_graphics.json (T-114).
    sdir = work / "settings_basic"
    sdir.mkdir(parents=True, exist_ok=True)
    settings = sdir / "settings_ui.json"
    gfx_file = sdir / "settings_graphics.json"
    for p in (settings, gfx_file, sdir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "settings", "--frames", "70",
             "--settings", str(settings)], work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e settings save rc={r.returncode}: {r.stderr.strip()}")
    # T-148: все кадры сценария — в меню настроек: без рендера сцены и тика.
    chk.check("RENDER_MODE scene=0 menu=1 screen=settings modal=0" in out and
              "RENDER_MODE scene=1" not in out,
              "e2e settings: menu render mode log wrong")
    chk.check(extract_field(out, "ticks") == "0" and
              extract_field(out, "flight_ticks") == "0" and
              extract_field(out, "hid_ticks") == "0" and
              extract_field(out, "scene_frames") == "0" and
              extract_field(out, "menu_frames") == "70" and
              extract_field(out, "frame_scene") == "0" and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              "e2e settings: menu scene render/flight tick not disabled "
              f"(ticks={extract_field(out, 'ticks')} "
              f"scene_frames={extract_field(out, 'scene_frames')})")
    chk.check("SETTINGS_SAVED" in out and "ok=1" in out, "e2e settings: save not ok")
    chk.check("GFX_SAVED path=" in out and "ok=1" in out and "preset=performance" in out,
              "e2e settings: graphics save not ok")
    chk.check(settings.exists(), "e2e settings: settings_ui.json not created")
    chk.check(gfx_file.exists(), "e2e settings: settings_graphics.json not created")
    content = settings.read_text(encoding="utf-8") if settings.exists() else ""
    for needle in ('"lang": "en"', '"units": 1', '"show_fps": 1', '"stick_mode": 1',
                   '"show_stick_indicators": 0', '"a11y_flicker_reduce": 1',
                   '"a11y_flashes": 1', '"flight_log": 0', '"drone": {',
                   '"vtx_power_override": 0', '"vtx_snr_db": 40'):
        chk.check(needle in content, f"e2e settings: missing {needle}")
    for banned in ('"graphics"', '"hud_scale_pct"', '"osd_alpha_pct"',
                   '"internal_scale_pct"', '"resolution"', '"window_mode"', '"quality"'):
        chk.check(banned not in content,
                  f"e2e settings: graphics field {banned} leaked into settings_ui.json")
    gcontent = gfx_file.read_text(encoding="utf-8") if gfx_file.exists() else ""
    try:
        gj = json.loads(gcontent)
    except Exception as exc:  # noqa: BLE001
        gj = {}
        chk.check(False, f"e2e settings: settings_graphics.json invalid: {exc}")
    gs = gj.get("settings", {}) if isinstance(gj, dict) else {}
    chk.check(gj.get("$schema") == "urn:fuckpv:schema:settings_graphics:v1" and
              gj.get("format_version") == 1 and
              gj.get("preset") == "performance" and gj.get("base_preset") == "performance",
              f"e2e settings: graphics header wrong ({gj.get('preset')}/{gj.get('base_preset')})")
    for key, want in (("internal_scale_pct", 25), ("quality", "high"),
                      ("post_enabled", True), ("post_optics", True), ("post_vtx", False),
                      ("post_grade", False), ("fx_agc", False), ("fx_crt", False),
                      ("fx_vignette", False), ("fx_dither", False),
                      ("fx_lens_vignette_pct", 0), ("fx_vignette_pct", 0),
                      ("fx_saturation", False), ("fx_ca", False),
                      ("visibility_mode", "contrast_presharp"),
                      ("visibility_contrast_strength", 1.5),
                      ("visibility_presharp_strength", 1.0),
                      ("osd", True), ("hud", True), ("osd_mode", "readable"),
                      ("hud_scale_pct", 100), ("osd_alpha_pct", 80),
                      ("camera_profile", 0), ("resolution", "1280x720"),
                      ("resolution_idx", 0), ("window_mode", "window"), ("vsync", True)):
        chk.check(gs.get(key) == want,
                  f"e2e settings: graphics {key}={gs.get(key)!r} (want {want!r})")
    chk.check("settings_saved=1" in out and "gfx_saves=1" in out and
              "gfx_preset=performance" in out and "gfx_loaded=0" in out and
              "gfx_first_run=1" in out and "gfx_corrupt=0" in out,
              "e2e settings: summary save/first-run wrong")
    chk.check("settings_lang=1" in out and "settings_units=1" in out and
              "settings_hud=100" in out and "settings_osd=80" in out and
              "settings_stick_mode=1" in out and "settings_indicators=0" in out and
              "settings_flight_log=0" in out,
              "e2e settings: mirror values wrong")

    r = run([app, "--headless", "--frames", "5", "--settings", str(settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e settings load rc={r.returncode}: {r.stderr.strip()}")
    chk.check("settings_source=loaded" in out, "e2e settings: not loaded")
    chk.check("settings_lang=1" in out and "settings_units=1" in out and
              "settings_hud=100" in out and "settings_stick_mode=1" in out and
              "settings_indicators=0" in out,
              "e2e settings: loaded values wrong")
    chk.check("gfx_loaded=1" in out and "gfx_migrated=0" in out and
              "gfx_preset=performance" in out and "gfx_scale=25" in out,
              "e2e settings: graphics not loaded from settings_graphics.json")
    chk.check("settings_flight_log=0" in out,
              "e2e settings: flight log default OFF not loaded")

    # 3a) T-165: настройка «писать логи полёта» — default OFF (без output/logs),
    #     миграция старых файлов (нет поля = OFF), UI-переключение/save/reload,
    #     ON создаёт output/logs/.../flight.csv+meta.json, явные CLI-флаги важнее.
    for stale_dir in (work / "t165_default_off", work / "t165_migration",
                      work / "t165_ui_toggle", work / "t165_off_reload",
                      work / "t165_cli_logs", work / "t165_cli_on_setting",
                      work / "t165_on_no_cli"):
        if stale_dir.exists():
            shutil.rmtree(stale_dir, ignore_errors=True)
    t165_off = work / "t165_default_off"
    t165_off.mkdir(parents=True, exist_ok=True)
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--no-save"], t165_off, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-165 off rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG_CONFIG enabled=0 csv=0" in out and
              "settings_flight_log=0" in out,
              "T-165 off: default log config not disabled")
    chk.check("FLIGHT_LOG path=" not in out and "FLIGHT_LOG_SESSION" not in out,
              "T-165 off: flight log unexpectedly written")
    chk.check(not (t165_off / "output").exists(),
              "T-165 off: output/ directory created with setting OFF")

    t165_mig = work / "t165_migration"
    t165_mig.mkdir(parents=True, exist_ok=True)
    mig_settings = t165_mig / "settings_ui.json"
    mig_settings.write_text(
        '{"format_version": 1, "lang": "ru", "units": 1, "show_hints": 1, '
        '"show_fps": 0, "stick_mode": 0, "show_stick_indicators": 1, "flags": 0}\n',
        encoding="utf-8")
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--settings", str(mig_settings)],
            t165_mig, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-165 migration rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("settings_source=loaded" in out and "settings_flight_log=0" in out and
              "FLIGHT_LOG_CONFIG enabled=0 csv=0" in out,
              "T-165 migration: missing flight_log field not treated as OFF")
    chk.check("FLIGHT_LOG path=" not in out and not (t165_mig / "output").exists(),
              "T-165 migration: output created with absent field (should be OFF)")

    t165_ui = work / "t165_ui_toggle"
    t165_ui.mkdir(parents=True, exist_ok=True)
    ui_settings = t165_ui / "settings_ui.json"
    r = run([app, "--headless", "--scenario", "flight-log", "--frames", "60",
             "--width", "640", "--height", "360", "--settings", str(ui_settings)],
            t165_ui, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-165 UI toggle rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("SCENARIO name=flight-log frames=60" in out and
              "SETTINGS_SAVED" in out and "ok=1" in out,
              "T-165 UI toggle: scenario/save missing")
    chk.check("settings_flight_log=1" in out and
              "FLIGHT_LOG_CONFIG enabled=1 csv=1" in out and "source=ui" in out,
              "T-165 UI toggle: setting not applied at runtime")
    ui_content = ui_settings.read_text(encoding="utf-8") if ui_settings.exists() else ""
    chk.check('"flight_log": 1' in ui_content,
              "T-165 UI toggle: flight_log=1 not saved to settings_ui.json")
    chk.check(not (t165_ui / "output").exists(),
              "T-165 UI toggle: output created without a flight (must not)")

    # Перезагрузка ON: длинный полёт (T-182, >=3 с) создаёт output/logs/<date>/flight.csv+meta.
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--settings", str(ui_settings)],
            t165_ui, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-165 ON reload rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("settings_source=loaded" in out and "settings_flight_log=1" in out and
              "FLIGHT_LOG_CONFIG enabled=1 csv=1" in out,
              "T-165 ON reload: setting not loaded/applied")
    chk.check("FLIGHT_LOG_SESSION dir=" in out and "FLIGHT_LOG path=" in out,
              "T-165 ON reload: flight log session not started")
    csvs = sorted((t165_ui / "output" / "logs").glob("*/flight.csv")) \
        if (t165_ui / "output" / "logs").is_dir() else []
    chk.check(len(csvs) >= 1, "T-165 ON reload: output/logs/*/flight.csv missing")
    if csvs:
        sess_dir = csvs[0].parent
        csv_text = csvs[0].read_text(encoding="utf-8", errors="replace")
        chk.check("t_ms,wall_time,wall_ms" in csv_text and csv_text.count("\n") > 10,
                  "T-165 ON reload: flight.csv content invalid")
        chk.check((sess_dir / "meta.json").exists(),
                  "T-165 ON reload: meta.json missing")
    if args.fc_backend == "betaflight":
        chk.check(any((t165_ui / "output" / "logs").glob("*/flight.bbl")),
                  "T-165 ON reload: Blackbox .bbl missing on betaflight build")

    # Переключение ON -> OFF через UI и сохранение.
    r = run([app, "--headless", "--scenario", "flight-log", "--frames", "60",
             "--width", "640", "--height", "360", "--settings", str(ui_settings)],
            t165_ui, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_flight_log=0" in out and
              "FLIGHT_LOG_CONFIG enabled=0 csv=0" in out,
              "T-165 UI toggle OFF: setting not turned off")
    ui_content = ui_settings.read_text(encoding="utf-8") if ui_settings.exists() else ""
    chk.check('"flight_log": 0' in ui_content,
              "T-165 UI toggle OFF: flight_log=0 not saved")
    t165_off2 = work / "t165_off_reload"
    t165_off2.mkdir(parents=True, exist_ok=True)
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--settings", str(ui_settings)],
            t165_off2, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_flight_log=0" in out and
              "FLIGHT_LOG_CONFIG enabled=0 csv=0" in out and
              "FLIGHT_LOG path=" not in out,
              "T-165 OFF reload: log not disabled after UI toggle OFF")
    chk.check(not (t165_off2 / "output").exists(),
              "T-165 OFF reload: output created with setting OFF")

    # Явные CLI-флаги важнее настройки OFF: --flight-log включает, --no-flight-log
    # выключает даже при ON.
    logroot_cli = work / "t165_cli_logs"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--settings", str(ui_settings),
             f"--flight-log={logroot_cli}"], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0 and "FLIGHT_LOG_CONFIG enabled=1 csv=1" in out and
              "source=cli" in out and "FLIGHT_LOG path=" in out and logroot_cli.is_dir(),
              "T-165 CLI --flight-log: did not override OFF setting")
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--settings", str(ui_settings),
             "--flight-log", "--no-flight-log"], t165_off2, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0 and "FLIGHT_LOG_CONFIG enabled=0 csv=0" in out and
              "source=cli" in out and "FLIGHT_LOG path=" not in out,
              "T-165 CLI --no-flight-log: did not disable log")
    logroot_on = work / "t165_cli_on_setting"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--settings", str(ui_settings),
             f"--flight-log={logroot_on}"], work, timeout=180)
    chk.check(r.returncode == 0 and logroot_on.is_dir(),
              "T-165 CLI --flight-log=<dir>: explicit dir failed")
    # ON + --no-flight-log: отключает CSV даже при включённой настройке.
    on_settings = t165_ui / "settings_ui_on.json"
    on_settings.write_text('{"format_version": 1, "flight_log": 1}\n', encoding="utf-8")
    t165_on_nocl = work / "t165_on_no_cli"
    t165_on_nocl.mkdir(parents=True, exist_ok=True)
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--settings", str(on_settings),
             "--no-flight-log"], t165_on_nocl, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_flight_log=1" in out and
              "FLIGHT_LOG_CONFIG enabled=0 csv=0" in out and
              "FLIGHT_LOG path=" not in out and not (t165_on_nocl / "output").exists(),
              "T-165 ON + --no-flight-log: CLI did not override setting")

    # T-181: в BF-сборке модуль памяти Blackbox/FLASHFS (W25Q128, 16 МиБ) виден
    # Configurator'у (MSP_DATAFLASH_SUMMARY, cmd 70) всегда — при OFF и ON.
    if args.fc_backend == "betaflight":
        for tag, fl_val in (("off", 0), ("on", 1)):
            sub = work / f"t181_dataflash_{tag}"
            sub.mkdir(parents=True, exist_ok=True)
            fl_settings = sub / "settings_ui.json"
            fl_settings.write_text(
                '{"format_version": 1, "flight_log": %d}\n' % fl_val, encoding="utf-8")
            sp = StreamProc([app, "--headless", "--scenario", "bf-bridge-tabs",
                             "--frames", "260", "--width", "640", "--height", "360",
                             "--settings", str(fl_settings), "--bf-bridge-port", "0"], sub)
            port = bf_bridge_extract_port("", 20.0, sp)
            chk.check(port > 0, f"T-181 dataflash {tag}: bridge start not logged (port={port})")
            if port > 0:
                try:
                    sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
                    sock.settimeout(0.2)
                    r = msp_wait_reply(sock, 1)
                    chk.check(r is not None and r[0] == 0x3E,
                              f"T-181 dataflash {tag}: API failed ({r!r})")
                    rep = msp_wait_reply(sock, 70)
                    chk.check(rep is not None and rep[0] == 0x3E,
                              f"T-181 dataflash {tag}: MSP_DATAFLASH_SUMMARY missing ({rep!r})")
                    if rep is not None and rep[0] == 0x3E:
                        payload = rep[1]
                        chk.check(len(payload) >= 13,
                                  f"T-181 dataflash {tag}: payload len={len(payload)}")
                        if len(payload) >= 13:
                            flags = payload[0]
                            sectors = int.from_bytes(payload[1:5], "little")
                            total = int.from_bytes(payload[5:9], "little")
                            used = int.from_bytes(payload[9:13], "little")
                            chk.check((flags & 0x02) != 0,
                                      f"T-181 dataflash {tag}: supported flag=0x{flags:02x}")
                            chk.check(sectors > 0, f"T-181 dataflash {tag}: sectors={sectors}")
                            chk.check(total == 16 * 1024 * 1024,
                                      f"T-181 dataflash {tag}: total={total} (want 16 MiB)")
                            chk.check(used <= total, f"T-181 dataflash {tag}: used={used}")
                    sock.close()
                except OSError as exc:
                    chk.check(False, f"T-181 dataflash {tag}: TCP failed: {exc}")
            rc_d, out_d = sp.finish(timeout=30.0)
            chk.check(rc_d == 0, f"T-181 dataflash {tag}: rc={rc_d}")
            chk.check("settings_flight_log=%d" % fl_val in out_d,
                      f"T-181 dataflash {tag}: setting not applied")

    bad_dir = work / "bad_settings"
    bad_dir.mkdir(parents=True, exist_ok=True)
    bad_settings = bad_dir / "settings_ui.json"
    bad_gfx = bad_dir / "settings_graphics.json"
    for p in (bad_settings, bad_gfx):
        if p.exists():
            p.unlink()
    bad_settings.write_text("{not a settings json", encoding="utf-8")
    r = run([app, "--headless", "--frames", "5", "--settings", str(bad_settings)],
            work, timeout=60)
    chk.check(r.returncode == 0, f"e2e settings corrupt rc={r.returncode}: {r.stderr.strip()}")
    chk.check("settings_lang=0" in r.stdout and "nan=0" in r.stdout and
              "gfx_quality=2" in r.stdout and "gfx_res=1280x720" in r.stdout and
              "gfx_preset=performance" in r.stdout and "gfx_corrupt=0" in r.stdout,
              "e2e settings: corrupt fallback failed")
    chk.check(not bad_gfx.exists(),
              "e2e settings: corrupt settings_ui.json created settings_graphics.json")

    # 3b) T-114: «Графика/Видео» — 7 пресетов, Custom, тонкие настройки,
    #     settings_graphics.json, независимость окна/разрешения/VSync, VTX.
    gfxdir = work / "gfx_settings"
    gfxdir.mkdir(parents=True, exist_ok=True)
    gsettings = gfxdir / "settings_ui.json"
    ggfx = gfxdir / "settings_graphics.json"
    for p in (gsettings, ggfx, gfxdir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "settings-gfx", "--frames", "160",
             "--settings", str(gsettings)], work, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e gfx save rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SETTINGS_SAVED" in out and "ok=1" in out, "e2e gfx: save not ok")
    chk.check("GFX_SAVED" in out and "ok=1" in out and "preset=custom" in out,
              "e2e gfx: graphics save not ok")
    chk.check(gsettings.exists(), "e2e gfx: settings_ui.json not created")
    chk.check(ggfx.exists(), "e2e gfx: settings_graphics.json not created")
    gcontent = ggfx.read_text(encoding="utf-8") if ggfx.exists() else ""
    try:
        gj = json.loads(gcontent)
    except Exception as exc:  # noqa: BLE001
        gj = {}
        chk.check(False, f"e2e gfx: settings_graphics.json invalid: {exc}")
    gs = gj.get("settings", {}) if isinstance(gj, dict) else {}
    chk.check(gj.get("format_version") == 1 and
              gj.get("$schema") == "urn:fuckpv:schema:settings_graphics:v1" and
              gj.get("preset") == "custom" and gj.get("base_preset") == "competitive",
              f"e2e gfx: preset/base={gj.get('preset')}/{gj.get('base_preset')}")
    for key, want in (("internal_scale_pct", 35), ("quality", "high"),
                      ("post_enabled", True), ("post_optics", True), ("post_vtx", True),
                      ("post_grade", False), ("fx_agc", True), ("fx_crt", False),
                      ("fx_vignette", True), ("fx_lens_vignette_pct", 100),
                      ("fx_dither", False),
                      ("fx_saturation", False), ("fx_ca", False),
                      ("visibility_mode", "contrast_presharp"),
                      ("osd", False), ("hud", False), ("osd_mode", "realistic"),
                      ("hud_scale_pct", 125), ("osd_alpha_pct", 85),
                      ("resolution", "1600x900"), ("resolution_idx", 1),
                      ("window_mode", "borderless"), ("vsync", False)):
        chk.check(gs.get(key) == want,
                  f"e2e gfx: graphics {key}={gs.get(key)!r} (want {want!r})")
    chk.check("settings_saved=1" in out and "settings_indicators=0" in out and
              "gfx_preset=custom" in out and "gfx_base=competitive" in out and
              "gfx_custom=1" in out and "GFX_CUSTOM base=competitive" in out,
              "e2e gfx: custom summary wrong")
    chk.check("gfx_quality=2" in out and "gfx_vsync=0" in out and "gfx_hud=0" in out and
              "gfx_osd=0" in out and "gfx_osd_mode=0" in out and "gfx_fps=1" in out and
              "gfx_window_mode=borderless" in out and "gfx_res=1600x900" in out and
              "gfx_scale=35" in out and "gfx_passes=3" in out and "gfx_effects=69" in out and
              "gfx_hud_scale=125" in out and "gfx_osd_alpha=85" in out and
              "gfx_scanlines=0" in out and "gfx_crt=0" in out,
              "e2e gfx: live summary gfx fields wrong")
    chk.check("osd_visible=0" in out, "e2e gfx: OSD off not applied in frame")
    chk.check("GFX_APPLIED reason=ui preset=competitive base=competitive custom=0 scale=30 "
              in out and
              "GFX_APPLIED reason=ui preset=custom base=competitive custom=1 scale=35 " in out,
              "e2e gfx: preset/Custom transitions missing")
    # T-169: окно/разрешение и все остальные настройки применяются сразу при
    # изменении в UI (GFX_APPLIED reason=ui до сохранения), а окно/разрешение
    # не зависят от пресета. Headless фиксирует запрос без смены размера кадра.
    chk.check("WINDOW_APPLY mode=borderless requested=1600x900 applied=0 reason=headless"
              in out,
              "T-169: headless window/resolution apply request missing")
    gfx_ui_lines = [ln for ln in out.splitlines() if "GFX_APPLIED reason=ui " in ln]
    chk.check(any("window_mode=borderless res=1600x900" in ln for ln in gfx_ui_lines),
              "T-169: immediate window/resolution apply not logged")
    chk.check(any("preset=competitive" in ln and "window_mode=borderless res=1600x900" in ln
                  for ln in gfx_ui_lines),
              "T-169: preset switch changed window/resolution?")
    chk.check(any("vsync=0" in ln and "hud=0" in ln and "osd=0" in ln and
                  "osd_mode=realistic" in ln and "hud_scale=125" in ln and
                  "osd_alpha=85" in ln for ln in gfx_ui_lines),
              "T-169: live apply of vsync/HUD/OSD/OSD-mode/HUD-scale/OSD-alpha missing")
    chk.check("SETTINGS_SAVED" in out and
              out.index("GFX_APPLIED reason=ui") < out.index("SETTINGS_SAVED"),
              "T-169: settings applied only after save")

    r = run([app, "--headless", "--frames", "5", "--settings", str(gsettings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e gfx load rc={r.returncode}: {r.stderr.strip()}")
    chk.check("settings_source=loaded" in out and "gfx_loaded=1" in out and
              "gfx_migrated=0" in out and "gfx_corrupt=0" in out,
              "e2e gfx load: graphics file not loaded")
    chk.check(extract_field(out, "width") == "1600" and extract_field(out, "height") == "900",
              f"e2e gfx load: resolution {extract_field(out, 'width')}x"
              f"{extract_field(out, 'height')} (want 1600x900)")
    chk.check(extract_field(out, "window_mode") == "borderless" and
              extract_field(out, "internal_scale_pct") == "35",
              f"e2e gfx load: window_mode={extract_field(out, 'window_mode')} "
              f"scale={extract_field(out, 'internal_scale_pct')}")
    for field, want in (("gfx_preset", "custom"), ("gfx_base", "competitive"),
                        ("gfx_custom", "1"), ("gfx_quality", "2"), ("gfx_vsync", "0"),
                        ("gfx_hud", "0"), ("gfx_osd", "0"), ("gfx_osd_mode", "0"),
                        ("gfx_fps", "1"), ("gfx_scanlines", "0"), ("gfx_crt", "0"),
                        ("gfx_window_mode", "borderless"), ("gfx_res", "1600x900"),
                        ("gfx_scale", "35"), ("gfx_passes", "3"), ("gfx_effects", "69"),
                        ("gfx_hud_scale", "125"), ("gfx_osd_alpha", "85"),
                        ("settings_indicators", "0"), ("osd_visible", "0")):
        chk.check(extract_field(out, field) == want,
                  f"e2e gfx load: {field}={extract_field(out, field)} (want {want})")

    # T-122: 1366x768 (idx 4) — приложение принимает новое разрешение из
    # settings_graphics.json и сообщает согласованные width/height/gfx_res.
    d1366 = gfxdir / "res1366"
    d1366.mkdir(parents=True, exist_ok=True)
    s1366 = d1366 / "settings_ui.json"
    g1366 = d1366 / "settings_graphics.json"
    s1366.write_text(json.dumps({"format_version": 1}), encoding="utf-8")
    g1366.write_text(json.dumps({
        "format_version": 1,
        "preset": "performance",
        "base_preset": "performance",
        "settings": {"resolution": "1366x768", "resolution_idx": 4,
                     "window_mode": "window", "vsync": False},
    }), encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(s1366)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-122: 1366x768 rc={r.returncode}: {r.stderr.strip()}")
    chk.check(extract_field(out, "width") == "1366" and extract_field(out, "height") == "768" and
              extract_field(out, "gfx_res") == "1366x768",
              f"T-122: 1366x768 reported {extract_field(out, 'width')}x"
              f"{extract_field(out, 'height')} res={extract_field(out, 'gfx_res')}")

    # Явные CLI-опции имеют приоритет над settings_graphics.json (T-117 не сломан).
    r = run([app, "--headless", "--frames", "3", "--width", "640", "--height", "360",
             "--window-mode", "full", "--internal-scale", "30", "--settings", str(gsettings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e gfx cli rc={r.returncode}: {r.stderr.strip()}")
    chk.check(extract_field(out, "width") == "640" and extract_field(out, "height") == "360" and
              extract_field(out, "window_mode") == "fullscreen" and
              extract_field(out, "internal_scale_pct") == "30",
              f"e2e gfx cli: w={extract_field(out, 'width')} h={extract_field(out, 'height')} "
              f"mode={extract_field(out, 'window_mode')} "
              f"scale={extract_field(out, 'internal_scale_pct')}")

    # 3b2) T-171/T-241/T-242: отдельный экран настроек постобработки — вход с
    #      «Графики/Видео» (строка 5), счётчик [x/17] и группы проходов [x/N],
    #      возврат BACK, live apply и сохранение/загрузка.
    postdir = work / "post_screen"
    postdir.mkdir(parents=True, exist_ok=True)
    post_settings = postdir / "settings_ui.json"
    post_gfx = postdir / "settings_graphics.json"
    for p in (post_settings, post_gfx, postdir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "post-screen", "--frames", "135",
             "--settings", str(post_settings)], work, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-171 post-screen rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=post-screen frames=135" in out, "T-171: scenario/frames")
    chk.check("SETTINGS_SAVED" in out and "ok=1" in out and "GFX_SAVED" in out,
              "T-171: settings not saved after leaving post screen")
    post_applied = [ln for ln in out.splitlines() if "GFX_APPLIED reason=ui " in ln]
    chk.check(any("post=1 passes=7 effects=127" in ln for ln in post_applied),
              "T-171: master ON (9/9, all passes/effects) not applied live")
    chk.check(any("post=0 passes=0 effects=0" in ln for ln in post_applied),
              "T-171: master OFF (0/9, NO_POST) not applied live")
    chk.check(any("post=1 passes=1 effects=100" in ln for ln in post_applied),
              "T-241: optics group (CA+motion blur+vignette) not applied live")
    try:
        pj = json.loads(post_gfx.read_text(encoding="utf-8")) if post_gfx.exists() else {}
    except Exception as exc:  # noqa: BLE001
        pj = {}
        chk.check(False, f"T-171: settings_graphics.json invalid: {exc}")
    pgs = pj.get("settings", {}) if isinstance(pj, dict) else {}
    for key, want in (("post_enabled", True), ("post_optics", True), ("post_vtx", False),
                      ("post_grade", False), ("fx_agc", False), ("fx_crt", False),
                      ("fx_vignette", True), ("fx_dither", False),
                      ("fx_saturation", False), ("fx_ca", True),
                      ("fx_ca_pct", 100), ("fx_lens_vignette_pct", 100),
                      ("fx_vignette_pct", 0),
                      ("fx_motion_blur_pct", 100), ("fx_noise_pct", 0)):
        chk.check(pgs.get(key) == want,
                  f"T-171/T-241: saved graphics {key}={pgs.get(key)!r} (want {want!r})")
    chk.check(pj.get("preset") == "custom" and pj.get("base_preset") == "performance",
              f"T-171: saved preset/base={pj.get('preset')}/{pj.get('base_preset')}")

    r = run([app, "--headless", "--frames", "5", "--settings", str(post_settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-171 post load rc={r.returncode}: {r.stderr.strip()}")
    chk.check("gfx_loaded=1" in out and "gfx_passes=1" in out and "gfx_effects=100" in out,
              "T-171/T-241: optics group not restored from settings_graphics.json")
    chk.check(extract_field(out, "gfx_crt") == "0", "T-171: CRT off restored")

    # VTX-мощность читается из пресета (3" = 23 dBm), без override (чистый cwd).
    run_dir = work / "vtx_default"
    run_dir.mkdir(parents=True, exist_ok=True)
    for p in run_dir.glob("settings*"):
        p.unlink()
    r = run([app, "--headless", "--frames", "3", "--no-save", "--width", "640",
             "--height", "360", "--level", str(Path(args.level)),
             "--preset", str(Path(args.presets_dir) / "drone_3_cinewhoop.json")],
            run_dir, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and extract_field(out, "vtx_preset_dbm") == "23.0" and
              extract_field(out, "vtx_power_dbm") == "23.0",
              f"e2e gfx: 3in VTX preset={extract_field(out, 'vtx_preset_dbm')} "
              f"power={extract_field(out, 'vtx_power_dbm')} (want 23.0)")

    # 3c) T-114: сценарий gfx-presets — 7 пресетов, сброс к пресету, Custom,
    #     предупреждения High/Ultra/True на слабом GPU, сохранение.
    pdir = work / "gfx_presets"
    pdir.mkdir(parents=True, exist_ok=True)
    psettings = pdir / "settings_ui.json"
    pgfx = pdir / "settings_graphics.json"
    for p in (psettings, pgfx):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "gfx-presets", "--frames", "100",
             "--settings", str(psettings)], work, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e gfx-presets rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=gfx-presets frames=100" in out, "e2e gfx-presets: scenario/frames")
    chk.check("GFX_APPLIED reason=ui preset=competitive base=competitive custom=0 scale=30 "
              "quality=high post=1 passes=3 effects=69 " in out,
              "e2e gfx-presets: Competitive preset not applied (30%, passes 3, effects 5)")
    chk.check("GFX_APPLIED reason=ui preset=custom base=competitive custom=1 scale=35 " in out and
              "GFX_CUSTOM base=competitive" in out,
              "e2e gfx-presets: edit -> Custom (base Competitive) missing")
    ui_lines = [ln for ln in out.splitlines() if "GFX_APPLIED reason=ui " in ln]
    chk.check(sum(1 for ln in ui_lines if "preset=competitive base=competitive custom=0 scale=30 "
                in ln) >= 2,
              "e2e gfx-presets: reset to preset Competitive missing")
    for needle, desc in (
        ("preset=balanced base=balanced custom=0 scale=35 quality=high post=1 passes=7 "
         "effects=93", "Balanced 35%/effects 93"),
        ("preset=quality base=quality custom=0 scale=40 quality=high post=1 passes=7 "
         "effects=93", "Quality 40%/effects 93"),
        ("preset=high base=high custom=0 scale=50 quality=high post=1 passes=7 effects=125",
         "High 50%/effects 61/quality high"),
        ("preset=ultra base=ultra custom=0 scale=100 quality=high post=1 passes=7 effects=127 "
         "visibility=off", "Ultra 100%/effects 63/vis off"),
        ("preset=custom base=ultra custom=1 scale=105 quality=high post=1 passes=7 effects=127 "
         "visibility=off", "Custom base Ultra 105%"),
    ):
        chk.check(needle in out, f"e2e gfx-presets: missing {desc}")
    chk.check("GFX_WARNING preset=high gpu=unknown manual=1" in out and
              "GFX_WARNING preset=ultra gpu=unknown manual=1" in out,
              "e2e gfx-presets: High/Ultra warnings missing")
    chk.check("GFX_NOTE key=gfx.warn_gpu_depends" in out and
              "GFX_NOTE key=gfx.warn_ssaa" in out,
              "e2e gfx-presets: GPU-depends/SSAA notes missing")
    # T-169: смена пресетов/сброс/правка масштаба не меняют окно/разрешение.
    chk.check("WINDOW_APPLY" not in out,
              "T-169: preset scenario unexpectedly changed window/resolution")
    chk.check(ui_lines and all("window_mode=window res=1280x720" in ln for ln in ui_lines),
              "T-169: preset switch changed window_mode/resolution")
    chk.check("GFX_SAVED path=" in out and "preset=custom" in out,
              "e2e gfx-presets: not saved")
    chk.check("gfx_preset=custom" in out and "gfx_base=ultra" in out and
              "gfx_custom=1" in out and "gfx_scale=105" in out and
              "gfx_quality=2" in out and "gfx_passes=7" in out and
              "gfx_effects=127" in out and "gfx_visibility=off" in out and
              "gfx_scanlines=1" in out and "gfx_crt=1" in out and
              "gfx_saves=1" in out,
              "e2e gfx-presets: final summary wrong")
    pcontent = pgfx.read_text(encoding="utf-8") if pgfx.exists() else ""
    try:
        pj = json.loads(pcontent)
    except Exception as exc:  # noqa: BLE001
        pj = {}
        chk.check(False, f"e2e gfx-presets: settings_graphics.json invalid: {exc}")
    ps = pj.get("settings", {}) if isinstance(pj, dict) else {}
    chk.check(pj.get("preset") == "custom" and pj.get("base_preset") == "ultra" and
              ps.get("internal_scale_pct") == 105 and ps.get("quality") == "high" and
              ps.get("visibility_mode") == "off" and ps.get("fx_crt") is True,
              f"e2e gfx-presets: saved graphics mismatch preset={pj.get('preset')}/"
              f"{pj.get('base_preset')} scale={ps.get('internal_scale_pct')} "
              f"quality={ps.get('quality')} vis={ps.get('visibility_mode')} "
              f"crt={ps.get('fx_crt')}")

    # 3d) T-114: ручной True (SSAA 125%, предупреждение), неизвестные поля
    #     игнорируются, несовпадение preset+настройки -> Custom, битый файл -> дефолты
    #     в памяти без перезаписи, legacy-миграция из settings_ui.json.
    tdir = work / "gfx_true"
    tdir.mkdir(parents=True, exist_ok=True)
    (tdir / "settings_ui.json").write_text('{"format_version": 1}', encoding="utf-8")
    (tdir / "settings_graphics.json").write_text(
        '{"format_version": 1, "preset": "true", "unknown_field": 123}\n', encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(tdir / "settings_ui.json")],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "gfx_loaded=1" in out and "gfx_corrupt=0" in out and
              "gfx_preset=true" in out and "gfx_custom=0" in out and
              "gfx_scale=125" in out and "gfx_quality=2" in out and
              "gfx_effects=127" in out and "gfx_visibility=off" in out and
              "GFX_WARNING preset=true gpu=unknown manual=1" in out,
              f"e2e gfx true: preset true not applied/warned "
              f"(preset={extract_field(out, 'gfx_preset')} "
              f"scale={extract_field(out, 'gfx_scale')})")

    mdir = work / "gfx_mismatch"
    mdir.mkdir(parents=True, exist_ok=True)
    (mdir / "settings_ui.json").write_text('{"format_version": 1}', encoding="utf-8")
    (mdir / "settings_graphics.json").write_text(
        '{"format_version": 1, "preset": "ultra", "settings": {"internal_scale_pct": 40}}\n',
        encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(mdir / "settings_ui.json")],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "gfx_loaded=1" in out and "gfx_preset=custom" in out and
              "gfx_base=ultra" in out and "gfx_custom=1" in out and
              "gfx_scale=40" in out and "gfx_effects=127" in out and
              "gfx_visibility=off" in out and "GFX_CUSTOM base=ultra" in out,
              f"e2e gfx mismatch: preset mismatch did not become Custom base Ultra "
              f"(preset={extract_field(out, 'gfx_preset')} "
              f"base={extract_field(out, 'gfx_base')} scale={extract_field(out, 'gfx_scale')})")

    cdir = work / "gfx_corrupt"
    cdir.mkdir(parents=True, exist_ok=True)
    (cdir / "settings_ui.json").write_text('{"format_version": 1}', encoding="utf-8")
    cgfx = cdir / "settings_graphics.json"
    cgfx.write_text("{broken gfx json\n", encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(cdir / "settings_ui.json")],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "nan=0" in out and "gfx_corrupt=1" in out and
              "gfx_loaded=0" in out and "gfx_preset=performance" in out and
              "gfx_scale=25" in out and "GFX_WARN_LOAD text=" in out,
              f"e2e gfx corrupt: corrupt file fallback wrong "
              f"(corrupt={extract_field(out, 'gfx_corrupt')} "
              f"preset={extract_field(out, 'gfx_preset')})")
    chk.check(cgfx.read_text(encoding="utf-8") == "{broken gfx json\n",
              "e2e gfx corrupt: corrupt file was overwritten")

    # T-159: FOV/tilt камеры — настройки DRONE (строки 9/10), стрелки в полёте,
    # пауза не меняет камеру, сохранение/загрузка, пределы и миграция.
    cam_dir = work / "camera_settings"
    cam_dir.mkdir(parents=True, exist_ok=True)
    cam_settings = cam_dir / "settings_ui.json"
    cam_gfx = cam_dir / "settings_graphics.json"
    for p in (cam_settings, cam_gfx, cam_dir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "camera", "--frames", "260",
             "--width", "640", "--height", "360", "--settings", str(cam_settings)],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e camera rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=camera frames=260" in out, "e2e camera: scenario/frames")
    chk.check("SCREEN from=settings to=main" in out and
              "SCREEN from=levels to=flight" in out,
              "e2e camera: navigation settings->flight missing")
    chk.check(out.count("CAMERA_MANUAL") == 6,
              f"e2e camera: CAMERA_MANUAL count={out.count('CAMERA_MANUAL')} (want 6)")
    chk.check(extract_field(out, "gfx_camera_fov") == "112" and
              extract_field(out, "gfx_camera_tilt") == "32" and
              extract_field(out, "cam_fov") == "112.00" and
              extract_field(out, "cam_tilt") == "32.00" and
              extract_field(out, "cam_manual") == "6" and
              "nan=0" in out and "ui_dropped=0" in out,
              f"e2e camera: final camera wrong "
              f"(gfx={extract_field(out, 'gfx_camera_fov')}/{extract_field(out, 'gfx_camera_tilt')} "
              f"rr={extract_field(out, 'cam_fov')}/{extract_field(out, 'cam_tilt')} "
              f"manual={extract_field(out, 'cam_manual')})")
    # В паузе RIGHT возобновил полёт, камера не изменилась (6 изменений: 4 в полёте
    # до паузы + 2 после возобновления; стрелки в паузе не считаются).
    chk.check("CAMERA_MANUAL fov=113 tilt=32" in out and
              "CAMERA_MANUAL fov=113 tilt=33" in out and
              "CAMERA_MANUAL fov=112 tilt=33" in out and
              "CAMERA_MANUAL fov=112 tilt=32" in out,
              "e2e camera: expected flight FOV/tilt sequence missing")
    chk.check(cam_gfx.exists(), "e2e camera: settings_graphics.json not saved")
    try:
        cj = json.loads(cam_gfx.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        cj = {}
        chk.check(False, f"e2e camera: settings_graphics.json invalid: {exc}")
    cs = cj.get("settings", {}) if isinstance(cj, dict) else {}
    chk.check(cj.get("format_version") == 1 and
              cs.get("camera_fov_deg") == 112 and cs.get("camera_tilt_deg") == 32,
              f"e2e camera: saved FOV/tilt wrong (fov={cs.get('camera_fov_deg')} "
              f"tilt={cs.get('camera_tilt_deg')})")
    # Перезапуск с теми же настройками: FOV 112°/tilt 32° загружаются и применяются.
    r = run([app, "--headless", "--frames", "3", "--settings", str(cam_settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "gfx_loaded=1" in out and
              "CAMERA_APPLY fov=112 tilt=32" in out and
              extract_field(out, "gfx_camera_fov") == "112" and
              extract_field(out, "gfx_camera_tilt") == "32",
              f"e2e camera: reload after restart wrong "
              f"(fov={extract_field(out, 'gfx_camera_fov')} "
              f"tilt={extract_field(out, 'gfx_camera_tilt')})")
    # Клампы при загрузке (999/-5 -> 150/0) и отсутствие FOV/tilt -> 110/30.
    clamp_dir = work / "camera_clamp"
    clamp_dir.mkdir(parents=True, exist_ok=True)
    csettings = clamp_dir / "settings_ui.json"
    csettings.write_text('{"format_version": 1}\n', encoding="utf-8")
    (clamp_dir / "settings_graphics.json").write_text(
        '{"format_version": 1, "preset": "performance", "settings": '
        '{"camera_fov_deg": 999, "camera_tilt_deg": -5}}\n', encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(csettings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "CAMERA_APPLY fov=150 tilt=0" in out and
              extract_field(out, "gfx_camera_fov") == "150" and
              extract_field(out, "gfx_camera_tilt") == "0",
              f"e2e camera clamp wrong (fov={extract_field(out, 'gfx_camera_fov')} "
              f"tilt={extract_field(out, 'gfx_camera_tilt')})")
    legacy_dir = work / "camera_legacy"
    legacy_dir.mkdir(parents=True, exist_ok=True)
    lsettings2 = legacy_dir / "settings_ui.json"
    lsettings2.write_text('{"format_version": 1}\n', encoding="utf-8")
    (legacy_dir / "settings_graphics.json").write_text(
        '{"format_version": 1, "preset": "balanced"}\n', encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(lsettings2)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "CAMERA_APPLY fov=110 tilt=30" in out and
              extract_field(out, "gfx_camera_fov") == "110" and
              extract_field(out, "gfx_camera_tilt") == "30" and
              extract_field(out, "gfx_preset") == "balanced",
              f"e2e camera legacy defaults wrong "
              f"(fov={extract_field(out, 'gfx_camera_fov')} "
              f"tilt={extract_field(out, 'gfx_camera_tilt')} "
              f"preset={extract_field(out, 'gfx_preset')})")

    # Legacy settings_ui.json с секцией graphics (T-098) мигрирует один раз.
    ldir = work / "gfx_legacy"
    ldir.mkdir(parents=True, exist_ok=True)
    if (ldir / "settings_graphics.json").exists():
        (ldir / "settings_graphics.json").unlink()
    lsettings = ldir / "settings_ui.json"
    lsettings.write_text(
        '{"format_version": 1, "lang": "ru", "graphics": {"osd": 0, "hud": 0, '
        '"osd_mode": "realistic", "scanlines": 1, "crt": 0}, '
        '"drone": {"vtx_power_override": 0}}\n', encoding="utf-8")
    r = run([app, "--headless", "--frames", "5", "--settings", str(lsettings),
             "--width", "640", "--height", "360"], work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_source=loaded" in out and
              "gfx_migrated=1" in out and "gfx_loaded=1" in out and
              "gfx_preset=custom" in out and "gfx_base=performance" in out and
              "gfx_osd=0" in out and "gfx_hud=0" in out and "gfx_osd_mode=0" in out and
              "gfx_visibility=off" in out and "gfx_passes=7" in out and
              "gfx_effects=127" in out and "gfx_scale=25" in out and
              "gfx_quality=2" in out and "gfx_scanlines=1" in out and
              "gfx_crt=1" in out and "osd_visible=0" in out,
              "e2e gfx legacy: migration from settings_ui.json wrong")
    chk.check((ldir / "settings_graphics.json").exists(),
              "e2e gfx legacy: migrated settings_graphics.json not created")
    r2 = run([app, "--headless", "--frames", "3", "--settings", str(lsettings)],
             work, timeout=60)
    chk.check(r2.returncode == 0 and "gfx_migrated=0" in r2.stdout and
              "gfx_loaded=1" in r2.stdout and "gfx_preset=custom" in r2.stdout,
              "e2e gfx legacy: second run migrated again")

    # T-186: строка 11 «VTX SNR (дБ)» в «Дрон/VTX» — шаг ±1 дБ, live apply
    # (в меню/полёте/паузе), сохранение/загрузка settings_ui.json (drone.vtx_snr_db),
    # отсутствие поля -> 40, значения вне диапазона -> clamp, сброс SYS -> 40,
    # приоритет CLI --snr (стартовый override) и ручных ключей T-096.
    vsnr_dir = work / "vtx_snr"
    vsnr_dir.mkdir(parents=True, exist_ok=True)
    vsnr_settings = vsnr_dir / "settings_ui.json"
    for p in (vsnr_settings, vsnr_dir / "settings_graphics.json",
              vsnr_dir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "vtx-snr", "--frames", "230",
             "--width", "640", "--height", "360", "--settings", str(vsnr_settings)],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-186 vtx-snr rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=vtx-snr frames=230" in out, "T-186 vtx-snr: scenario/frames")
    chk.check(out.count("VTX_SNR snr_db=41") >= 2 and
              out.count("VTX_SNR snr_db=42") >= 2 and "fixed=1" in out,
              f"T-186 vtx-snr: expected VTX_SNR 41/42 logs missing "
              f"(41={out.count('VTX_SNR snr_db=41')}, 42={out.count('VTX_SNR snr_db=42')})")
    chk.check(extract_field(out, "vtx_snr_db") == "41" and
              extract_field(out, "snr_set_db") == "41.00" and
              extract_field(out, "snr_db") == "41.00" and
              extract_field(out, "snr_fixed") == "1",
              f"T-186 vtx-snr: summary snr_db={extract_field(out, 'snr_db')} "
              f"snr_set_db={extract_field(out, 'snr_set_db')} "
              f"vtx_snr_db={extract_field(out, 'vtx_snr_db')} (want 41.00/41)")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "T-186 vtx-snr: nan/dropped")
    try:
        vj = json.loads(vsnr_settings.read_text(encoding="utf-8")) if vsnr_settings.exists() else {}
    except Exception as exc:  # noqa: BLE001
        vj = {}
        chk.check(False, f"T-186 vtx-snr: settings_ui.json invalid: {exc}")
    chk.check(vj.get("drone", {}).get("vtx_snr_db") == 41,
              f"T-186 vtx-snr: saved drone.vtx_snr_db={vj.get('drone', {}).get('vtx_snr_db')} (want 41)")
    # Перезапуск с тем же settings_ui.json: SNR 41 загружается и применяется.
    r = run([app, "--headless", "--frames", "3", "--settings", str(vsnr_settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_source=loaded" in out and
              extract_field(out, "vtx_snr_db") == "41" and
              extract_field(out, "snr_db") == "41.00" and
              extract_field(out, "snr_set_db") == "41.00" and
              extract_field(out, "snr_fixed") == "1",
              f"T-186 vtx-snr load: snr_db={extract_field(out, 'snr_db')} "
              f"snr_set_db={extract_field(out, 'snr_set_db')} "
              f"vtx_snr_db={extract_field(out, 'vtx_snr_db')} (want 41 loaded)")

    # Сброс SYS (вкладка 5, строка 5) возвращает VTX SNR к 40 и применяет.
    rst_dir = work / "vtx_snr_reset"
    rst_dir.mkdir(parents=True, exist_ok=True)
    rst_settings = rst_dir / "settings_ui.json"
    for p in (rst_settings, rst_dir / "settings_graphics.json",
              rst_dir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "vtx-snr-reset", "--frames", "110",
             "--width", "640", "--height", "360", "--settings", str(rst_settings)],
            work, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-186 vtx-snr-reset rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=vtx-snr-reset frames=110" in out, "T-186 reset: scenario/frames")
    chk.check("VTX_SNR snr_db=41" in out and "VTX_SNR snr_db=40" in out and
              out.index("VTX_SNR snr_db=41") < out.index("VTX_SNR snr_db=40"),
              "T-186 reset: expected VTX_SNR 41 -> 40 live apply logs")
    chk.check(extract_field(out, "vtx_snr_db") == "40" and
              extract_field(out, "snr_set_db") == "40.00" and
              extract_field(out, "snr_db") == "40.00",
              f"T-186 reset: summary vtx_snr_db={extract_field(out, 'vtx_snr_db')} "
              f"snr_set_db={extract_field(out, 'snr_set_db')} snr_db={extract_field(out, 'snr_db')} "
              f"(want 40)")
    try:
        rj = json.loads(rst_settings.read_text(encoding="utf-8")) if rst_settings.exists() else {}
    except Exception as exc:  # noqa: BLE001
        rj = {}
        chk.check(False, f"T-186 reset: settings_ui.json invalid: {exc}")
    chk.check(rj.get("drone", {}).get("vtx_snr_db") == 40,
              f"T-186 reset: saved vtx_snr_db={rj.get('drone', {}).get('vtx_snr_db')} (want 40)")

    # Отсутствие поля vtx_snr_db в старом файле -> дефолт 40 дБ.
    old_dir = work / "vtx_snr_legacy"
    old_dir.mkdir(parents=True, exist_ok=True)
    old_settings = old_dir / "settings_ui.json"
    old_settings.write_text('{"format_version": 1, "lang": "ru", "drone": '
                            '{"vtx_power_dbm": 27, "vtx_power_override": 0}}\n',
                            encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(old_settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0 and "settings_source=loaded" in out and
              extract_field(out, "vtx_snr_db") == "40" and
              extract_field(out, "snr_set_db") == "40.00" and
              extract_field(out, "snr_db") == "40.00" and
              extract_field(out, "snr_fixed") == "1",
              f"T-186 legacy: absent vtx_snr_db not 40 (vtx_snr_db="
              f"{extract_field(out, 'vtx_snr_db')} snr_db={extract_field(out, 'snr_db')})")

    # Значения вне диапазона нормализуются клампом (-10..60).
    for tag, raw, want in (("hi", 999, 60), ("lo", -999, -10)):
        cdir = work / f"vtx_snr_clamp_{tag}"
        cdir.mkdir(parents=True, exist_ok=True)
        csettings = cdir / "settings_ui.json"
        csettings.write_text(
            f'{{"format_version": 1, "drone": {{"vtx_snr_db": {raw}}}}}\n',
            encoding="utf-8")
        r = run([app, "--headless", "--frames", "3", "--settings", str(csettings)],
                work, timeout=60)
        out = r.stdout
        chk.check(r.returncode == 0 and
                  extract_field(out, "vtx_snr_db") == str(want) and
                  extract_field(out, "snr_set_db") == f"{want}.00" and
                  extract_field(out, "snr_db") == f"{want}.00",
                  f"T-186 clamp {tag}: vtx_snr_db={extract_field(out, 'vtx_snr_db')} "
                  f"snr_set_db={extract_field(out, 'snr_set_db')} (want {want})")

    # UI-изменение поверх CLI --snr: CLI задаёт старт 25, строка меняет на 26+...
    # (сценарий из +1/+1/-1/+1 и -1 в паузе даёт 26 при старте 25).
    cli_dir = work / "vtx_snr_cli"
    cli_dir.mkdir(parents=True, exist_ok=True)
    cli_settings = cli_dir / "settings_ui.json"
    for p in (cli_settings, cli_dir / "settings_graphics.json",
              cli_dir / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "vtx-snr", "--frames", "230",
             "--width", "640", "--height", "360", "--settings", str(cli_settings),
             "--snr", "25"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-186 cli override rc={r.returncode}: {r.stderr.strip()}")
    chk.check(extract_field(out, "vtx_snr_db") == "26" and
              extract_field(out, "snr_set_db") == "26.00" and
              extract_field(out, "snr_db") == "26.00" and
              "VTX_SNR snr_db=26" in out and "VTX_SNR snr_db=27" in out,
              f"T-186 cli override: summary vtx_snr_db={extract_field(out, 'vtx_snr_db')} "
              f"snr_db={extract_field(out, 'snr_db')} (want 26; UI overrides CLI)")

    # «Режим стиков» реально меняет оси полёта (Mode 2 vs Mode 1, Q12).
    sm1 = work / "settings_stick_mode1.json"
    if (work / "settings_graphics.json").exists():
        (work / "settings_graphics.json").unlink()
    sm1.write_text('{"format_version": 1, "stick_mode": 1}\n', encoding="utf-8")
    r0 = run([app, "--headless", "--scenario", "snr", "--frames", "100",
              "--width", "1280", "--height", "720", "--no-save"], work, timeout=90)
    r1 = run([app, "--headless", "--scenario", "snr", "--frames", "100",
              "--width", "1280", "--height", "720", "--settings", str(sm1)],
             work, timeout=90)
    t0 = extract_field(r0.stdout, "rc_thr_us")
    t1 = extract_field(r1.stdout, "rc_thr_us")
    chk.check(r0.returncode == 0 and r1.returncode == 0 and
              "settings_stick_mode=1" in r1.stdout and t0 is not None and
              t1 is not None and t0 != t1,
              f"e2e gfx: stick mode 1 did not remap flight axes "
              f"(thr mode2={t0}, mode1={t1})")

    # 4) input: клавиатурная навигация/пауза/возврат/язык/OSD.
    # T-149: события после старта полёта сдвинуты на +8 кадров под реальную
    # загрузку (7 этапов + кадр готовности); проверки ниже синхронизированы.
    r = run([app, "--headless", "--scenario", "input", "--frames", "90", "--no-save"],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e input rc={r.returncode}: {r.stderr.strip()}")
    for seq in ("SCREEN from=main to=levels", "SCREEN from=levels to=main",
                "SCREEN from=levels to=flight", "SCREEN from=flight to=pause",
                "SCREEN from=pause to=flight", "SCREEN from=flight to=pause"):
        chk.check(seq in out, f"e2e input: missing '{seq}'")
    chk.check("REQUEST bits=0x00000004" in out, "e2e input: RESUME req missing")
    chk.check("ui_screen=pause" in out, "e2e input: final screen != pause")
    chk.check("settings_lang=1" in out, "e2e input: L key did not switch language")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e input: nan/dropped")
    chk.check(out.count("RENDER_MODE scene=0 menu=1 screen=pause modal=0") >= 2 and
              "RENDER_MODE scene=1 menu=0 screen=flight modal=0" in out,
              "e2e input: T-148 pause/flight render mode transitions missing")
    chk.check(extract_field(out, "frame_scene") == "0" and
              (_num(out, "scene_frames") or 0) > 0 and
              (_num(out, "menu_frames") or 0) > 0 and
              (_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              "e2e input: T-148 counters wrong in pause")

    # 4b) T-148: в паузе нет полётного тика/управления и рендера сцены (два
    #     прогона в одной паузе: кадры 70 и 80 — состояние FC/физики неизменно,
    #     а меню/UI продолжает работать); после выхода из паузы полёт и рендер
    #     сцены возобновляются.
    rp70 = run([app, "--headless", "--scenario", "input", "--frames", "80",
                "--width", "640", "--height", "360", "--no-save"], work, timeout=120)
    out70 = rp70.stdout
    chk.check(rp70.returncode == 0, f"e2e input-pause70 rc={rp70.returncode}: {rp70.stderr.strip()}")
    chk.check("ui_screen=pause" in out70 and extract_field(out70, "frame_scene") == "0",
              "e2e input-pause70: not paused / scene rendered")
    for field in ("ticks", "flight_ticks", "hid_ticks", "cp_hash", "fc_hash",
                  "scene_frames"):
        chk.check(extract_field(out70, field) == extract_field(out, field),
                  f"e2e input-pause: {field} changed while paused "
                  f"({extract_field(out70, field)} != {extract_field(out, field)})")
    chk.check(_num(out, "menu_frames") == (_num(out70, "menu_frames") or 0) + 10 and
              (_num(out, "menu_skip_ticks") or 0) > (_num(out70, "menu_skip_ticks") or 0) and
              _num(out, "ui_frames") == (_num(out70, "ui_frames") or 0) + 10,
              "e2e input-pause: menu frames/skips/UI frames did not advance while paused")
    rp56 = run([app, "--headless", "--scenario", "input", "--frames", "64",
                "--width", "640", "--height", "360", "--no-save"], work, timeout=120)
    out56 = rp56.stdout
    rp62 = run([app, "--headless", "--scenario", "input", "--frames", "70",
                "--width", "640", "--height", "360", "--no-save"], work, timeout=120)
    out62 = rp62.stdout
    chk.check(rp56.returncode == 0 and rp62.returncode == 0,
              f"e2e input-resume rc={rp56.returncode}/{rp62.returncode}")
    chk.check("ui_screen=pause" in out56 and extract_field(out56, "frame_scene") == "0",
              "e2e input-resume: frame 64 not paused")
    chk.check("ui_screen=flight" in out62 and extract_field(out62, "frame_scene") == "1" and
              "SCREEN from=pause to=flight" in out62 and "RESUME" in out62,
              "e2e input-resume: flight did not resume at frame 70")
    chk.check((_num(out62, "ticks") or 0) > (_num(out56, "ticks") or 0) and
              (_num(out62, "flight_ticks") or 0) > (_num(out56, "flight_ticks") or 0) and
              (_num(out62, "hid_ticks") or 0) > (_num(out56, "hid_ticks") or 0) and
              (_num(out62, "scene_frames") or 0) > (_num(out56, "scene_frames") or 0) and
              extract_field(out62, "cp_hash") != extract_field(out56, "cp_hash") and
              extract_field(out62, "fc_hash") != extract_field(out56, "fc_hash"),
              "e2e input-resume: flight tick/render/hashes did not resume")
    chk.check(_num(out62, "fc_armed") == 1 and "nan=0" in out62,
              "e2e input-resume: FC not armed or nan after resume")

    # 5) T-099 calib: 6 шагов, удержание краёв, 4 направления (в т.ч. инверсия),
    #    deadzone/trim per-axis, сохранение settings_calibration.json отдельно от
    #    settings_ui.json и профиля HID; профиль и калибровка читаются обратно.
    cal_settings = work / "cal_settings.json"
    hid_out = work / "input_profile_custom.json"
    cal_file = work / "settings_calibration.json"
    for p in (cal_settings, hid_out, cal_file):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "calib", "--frames", "200",
             "--settings", str(cal_settings), "--hid-profile-out", str(hid_out)],
            work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calib rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=calib frames=200" in out, "e2e calib: scenario/frames")
    chk.check("REQUEST bits=0x00010000" in out, "e2e calib: CALIBRATION_BEGIN req")
    for seq in ("CAL_STEP step=0 status=0", "CAL_STEP step=0 status=1",
                "CAL_STEP step=1 status=0", "CAL_STEP step=1 status=1",
                "CAL_STEP step=2 status=0", "CAL_STEP step=2 status=1",
                "CAL_STEP step=3 status=0", "CAL_STEP step=3 status=1",
                "CAL_STEP step=4 status=0", "CAL_STEP step=4 status=1",
                "CAL_STEP step=5 status=0", "CAL_STEP step=5 status=1"):
        chk.check(seq in out, f"e2e calib: missing '{seq}'")
    chk.check("CAL_STEP step=1 status=2" not in out,
              "e2e calib: step 1 error (center lost after 1->2)")
    chk.check("CAL_STEP step=2 status=2" not in out, "e2e calib: step 2 error")
    chk.check("CAL_STEP step=5 status=2" not in out, "e2e calib: finish error")
    chk.check("CAL_STATE required=1 valid=0 blocked=1" in out,
              "e2e calib: T-144 uncalibrated state not reported (must block)")
    chk.check("CAL_STATE required=1 valid=1 blocked=0" in out,
              "e2e calib: T-144 calibration did not unblock without restart")
    chk.check("CAL_COMPLETED result=0" in out, "e2e calib: wizard did not complete ok")
    chk.check("REQUEST bits=0x000a0000" in out, "e2e calib: SAVE|SAVE_HID_PROFILE req")
    chk.check("HID_PROFILE_SAVED" in out and "ok=1" in out, "e2e calib: profile save failed")
    chk.check("CALIBRATION_SAVED path=" in out and "settings_calibration.json ok=1" in out,
              "e2e calib: calibration save failed")
    chk.check("SCREEN from=settings to=calibration" in out, "e2e calib: calibration not opened")
    chk.check("SCREEN from=calibration to=settings" in out, "e2e calib: calibration back")
    chk.check("SCREEN from=settings to=bindings" in out, "e2e calib: bindings not opened")
    chk.check("SCREEN from=bindings to=settings" in out, "e2e calib: bindings back")
    chk.check("hid_profile_saved=1" in out, "e2e calib: summary profile saved != 1")
    chk.check("calibration_saved=1" in out, "e2e calib: summary calibration saved != 1")
    chk.check("cal_required=1" in out and "cal_valid=1" in out and "cal_blocked=0" in out and
              "cal_found=1" in out, "e2e calib: T-144 final calibration state wrong")
    chk.check("cal_center_warn=1" in out,
              "e2e calib: T-144 nonzero trim/center warning not reported")
    # T-148: калибровка/привязки — экраны меню: полётный тик/управление и
    # рендер сцены отключены, поэтому blocked-ticks именно полётного тика = 0
    # (блокировка подтверждена CAL_STATE/cal_blocked=1/FLIGHT_BLOCKED).
    chk.check(extract_field(out, "ticks") == "0" and
              extract_field(out, "flight_ticks") == "0" and
              extract_field(out, "hid_ticks") == "0" and
              extract_field(out, "scene_frames") == "0" and
              extract_field(out, "frame_scene") == "0" and
              "RENDER_MODE scene=0 menu=1 screen=calibration" in out and
              "RENDER_MODE scene=0 menu=1 screen=bindings" in out and
              "RENDER_MODE scene=1" not in out,
              "e2e calib: T-148 menu tick/render not disabled")
    chk.check(extract_field(out, "cal_blocked_ticks") == "0",
              "e2e calib: blocked flight ticks while only in menu")
    chk.check(hid_out.exists(), "e2e calib: HID profile file not created")
    chk.check(cal_file.exists(), "e2e calib: settings_calibration.json not created")
    chk.check(not (work / "calibration_settings.json").exists(),
              "e2e calib: wrong calibration filename created")
    pcontent = hid_out.read_text(encoding="utf-8") if hid_out.exists() else ""
    for needle in ('"format_version": 1', '"layout_override"', '"switches"', '"arm"'):
        chk.check(needle in pcontent, f"e2e calib: profile missing {needle}")
    chk.check("CAL_STEP step=3 status=2" not in out, "e2e calib: step 3 error")
    try:
        pj = json.loads(pcontent)
        chans = pj["profile"]["channels"]
    except Exception as exc:  # noqa: BLE001
        chans = []
        chk.check(False, f"e2e calib: profile JSON invalid: {exc}")
    chk.check(len([c for c in chans if c.get("channel", -1) in (0, 1, 2, 3)]) == 4,
              "e2e calib: 4 axis channels exported")
    by_ch = {c.get("channel"): c for c in chans}
    for c in chans:
        if c.get("channel", -1) not in (0, 1, 2, 3):
            continue
        chk.check(c.get("min", 1) <= 5 and c.get("max", -1) >= 2040,
                  f"e2e calib: channel {c.get('channel')} min/max not calibrated")
        chk.check(1015 <= c.get("center", -1) <= 1033,
                  f"e2e calib: channel {c.get('channel')} center not captured")
    chk.check(by_ch.get(0, {}).get("invert") is False and
              by_ch.get(1, {}).get("invert") is True and
              by_ch.get(2, {}).get("invert") is False and
              by_ch.get(3, {}).get("invert") is False,
              "e2e calib: per-axis inversion flags exported")
    chk.check(abs(float(by_ch.get(0, {}).get("deadband", 0)) - 0.02) < 1e-6 and
              abs(float(by_ch.get(0, {}).get("trim", 0)) - 0.01) < 1e-6,
              "e2e calib: step 4 deadzone/trim exported")
    cj = {}
    cdev = {}
    axes = {}
    try:
        cj = json.loads(cal_file.read_text(encoding="utf-8"))
        cdev = cj["devices"]
        centry = cdev.get("test:default") or next(iter(cdev.values()))
        axes = centry["axes"]
    except Exception as exc:  # noqa: BLE001
        axes = {}
        chk.check(False, f"e2e calib: calibration JSON invalid: {exc}")
    chk.check(isinstance(cj, dict) and cj.get("format_version") == 2,
              "e2e calib: calibration format_version (v2)")
    chk.check(isinstance(cdev, dict) and "test:default" in cdev and
              centry.get("kind") == "test" and centry.get("shared") is False,
              "e2e calib: T-144 device entry key/kind")
    for name, ch_idx, inv in (("roll", 0, False), ("pitch", 1, True),
                              ("yaw", 3, False), ("throttle", 2, False)):
        ax = axes.get(name, {})
        chk.check(ax.get("src_axis") == ch_idx and ax.get("invert") is inv,
                  f"e2e calib: axis {name} mapping/invert")
        chk.check(-1.001 <= float(ax.get("min", 0.0)) <= -0.999 and
                  0.999 <= float(ax.get("max", 0.0)) <= 1.001 and
                  abs(float(ax.get("center", 1.0))) < 0.01,
                  f"e2e calib: axis {name} min/center/max")
    chk.check(abs(float(axes.get("roll", {}).get("deadzone", 0)) - 0.02) < 1e-6 and
              abs(float(axes.get("roll", {}).get("trim", 0)) - 0.01) < 1e-6,
              "e2e calib: roll deadzone/trim in calibration file")
    r = run([app, "--headless", "--frames", "2", "--no-save",
             "--hid-profile", str(hid_out)], work, timeout=60)
    chk.check(r.returncode == 0, f"e2e calib: profile reload rc={r.returncode}: {r.stderr.strip()}")
    chk.check("hid_profile_loaded=1" in r.stdout, "e2e calib: profile not reloaded")
    # calibration applied on load (with explicit settings path enabling disk reads)
    r = run([app, "--headless", "--frames", "2", "--settings", str(cal_settings),
             "--hid-profile", str(hid_out)], work, timeout=60)
    chk.check(r.returncode == 0, f"e2e calib: calibration load rc={r.returncode}: {r.stderr.strip()}")
    chk.check("CALIBRATION_LOADED path=" in out and "settings_calibration.json ok=1 migrated=0 skipped=0"
              in r.stdout, "e2e calib: calibration not loaded")
    chk.check("calibration_loaded=1" in r.stdout, "e2e calib: summary calibration_loaded")
    # corrupt calibration is validated/ignored without breaking startup
    bad_cal = work / "bad_calibration.json"
    bad_cal.write_text("{not a calibration json", encoding="utf-8")
    r = run([app, "--headless", "--frames", "2", "--settings", str(cal_settings),
             "--calibration", str(bad_cal), "--hid-profile", str(hid_out)],
            work, timeout=60)
    chk.check(r.returncode == 0, f"e2e calib: corrupt calibration rc={r.returncode}")
    chk.check("CALIBRATION_LOADED path=" in r.stdout and "ok=0" in r.stdout,
              "e2e calib: corrupt calibration not reported")
    chk.check("calibration ignored" in r.stderr, "e2e calib: corrupt calibration no warning")
    chk.check("calibration_loaded=0" in r.stdout, "e2e calib: corrupt calibration loaded")
    # legacy filename migration calibration_settings.json -> settings_calibration.json
    leg_dir = work / "legacy_cal"
    leg_dir.mkdir(parents=True, exist_ok=True)
    leg_new = leg_dir / "settings_calibration.json"
    leg_old = leg_dir / "calibration_settings.json"
    if leg_new.exists():
        leg_new.unlink()
    leg_old.write_text(cal_file.read_text(encoding="utf-8"), encoding="utf-8")
    r = run([app, "--headless", "--frames", "2", "--settings", str(cal_settings),
             "--calibration", str(leg_new), "--hid-profile", str(hid_out)],
            work, timeout=60)
    chk.check(r.returncode == 0, f"e2e calib: legacy migration rc={r.returncode}: {r.stderr.strip()}")
    chk.check("ok=1 migrated=1" in r.stdout, "e2e calib: legacy migration not logged")
    chk.check(leg_new.exists(), "e2e calib: migrated settings_calibration.json missing")
    # T-144: миграция старого одиночного JSON v1 -> v2 по ключу устройства.
    v1_dir = work / "v1_migrate"
    v1_dir.mkdir(parents=True, exist_ok=True)
    v1_file = v1_dir / "settings_calibration.json"
    v1_file.write_text(json.dumps({
        "format_version": 1,
        "axes": {
            "roll": {"src_axis": 0, "invert": False, "min": -1.0, "center": 0.0, "max": 1.0,
                     "deadzone": 0.01, "trim": 0.0},
            "pitch": {"src_axis": 1, "invert": False, "min": -1.0, "center": 0.0, "max": 1.0,
                      "deadzone": 0.01, "trim": 0.0},
            "yaw": {"src_axis": 3, "invert": False, "min": -1.0, "center": 0.0, "max": 1.0,
                    "deadzone": 0.01, "trim": 0.0},
            "throttle": {"src_axis": 2, "invert": False, "min": -1.0, "center": 0.0, "max": 1.0,
                         "deadzone": 0.01, "trim": 0.0},
        },
    }), encoding="utf-8")
    r = run([app, "--headless", "--frames", "2", "--settings", str(v1_dir / "settings_ui.json"),
             "--calibration", str(v1_file), "--hid-profile", str(hid_out)], work, timeout=60)
    chk.check(r.returncode == 0, f"e2e calib: v1 migration rc={r.returncode}: {r.stderr.strip()}")
    chk.check("ok=1 migrated=1" in r.stdout, "e2e calib: v1 JSON migration not logged")
    try:
        vj = json.loads(v1_file.read_text(encoding="utf-8"))
    except Exception as exc:  # noqa: BLE001
        vj = {}
        chk.check(False, f"e2e calib: migrated v1 JSON invalid: {exc}")
    chk.check(vj.get("format_version") == 2 and
              "test:default" in vj.get("devices", {}),
              "e2e calib: v1 calibration not migrated to v2 device entry")
    chk.check("calibration_loaded=1" in r.stdout,
              "e2e calib: v1 calibration not applied")
    # T-144: блокировка неоткалиброванного пульта и разрешение после калибровки.
    cb_dir = work / "calblock_fresh"
    cb_dir.mkdir(parents=True, exist_ok=True)
    r = run([app, "--headless", "--scenario", "calblock", "--frames", "60",
             "--settings", str(cb_dir / "settings_ui.json"),
             "--calibration", str(cb_dir / "settings_calibration.json")],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calblock fresh rc={r.returncode}: {r.stderr.strip()}")
    chk.check("CAL_STATE required=1 valid=0 blocked=1" in out,
              "e2e calblock: uncalibrated device not blocked")
    chk.check("FLIGHT_BLOCKED reason=calibration_required" in out,
              "e2e calblock: flight start not blocked")
    chk.check("FLIGHT_START" not in out, "e2e calblock: flight started while blocked")
    chk.check("cal_required=1" in out and "cal_blocked=1" in out and
              "cal_found=0" in out and "flight_starts=0" in out,
              "e2e calblock: summary blocked state wrong")
    chk.check((_num(out, "cal_flight_blocked") or 0) >= 1,
              "e2e calblock: blocked flight counter not set")
    chk.check(extract_field(out, "flight_ticks") == "0" and
              extract_field(out, "hid_ticks") == "0" and
              extract_field(out, "scene_frames") == "0" and
              "RENDER_MODE scene=1" not in out,
              "e2e calblock: T-148 menu tick/render active while blocked")
    # T-150: при блокировке старт автоматически открывает мастер калибровки.
    chk.check("CALIBRATION_AUTO_OPEN reason=calibration_required from=levels" in out and
              "SCREEN from=levels to=calibration" in out and
              "ui_screen=calibration" in out,
              "e2e calblock: calibration wizard not opened automatically")
    chk.check("LOAD_BEGIN" not in out and "FLIGHT_START" not in out,
              "e2e calblock: level loaded/flight started before calibration")
    # T-150: полный цикл — мастер калибровки проходит шаги, сохраняет калибровку
    # и автоматически возвращается к старту (LOAD_BEGIN/FLIGHT_START после сохранения).
    cb_save = work / "calblock_save"
    cb_save.mkdir(parents=True, exist_ok=True)
    for p in (cb_save / "settings_ui.json", cb_save / "settings_calibration.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "calblock",
             "--settings", str(cb_save / "settings_ui.json"),
             "--calibration", str(cb_save / "settings_calibration.json")],
            work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calblock save rc={r.returncode}: {r.stderr.strip()}")
    pos_auto = out.find("CALIBRATION_AUTO_OPEN reason=calibration_required from=levels")
    pos_save = out.find("CALIBRATION_SAVED path=")
    pos_load = out.find("LOAD_BEGIN kind=level")
    pos_start = out.find("FLIGHT_START")
    chk.check(0 <= pos_auto < pos_save < pos_load < pos_start,
              "e2e calblock save: auto-open/save/load/start order wrong "
              f"({pos_auto},{pos_save},{pos_load},{pos_start})")
    chk.check("CALIBRATION_AUTO_RESUME action=start" in out and
              "FLIGHT_START" in out and "flight_starts=1" in out,
              "e2e calblock save: flight not started after calibration")
    chk.check("CAL_STATE required=1 valid=1 blocked=0" in out and
              "cal_blocked=0" in out and "cal_found=1" in out and "cal_valid=1" in out and
              "cal_key=test:default" in out and "ui_screen=flight" in out,
              "e2e calblock save: calibrated summary state wrong")
    chk.check((cb_save / "settings_calibration.json").exists(),
              "e2e calblock save: calibration file not written")
    # после калибровки (cal_file от сценария calib, test:default) полёт разрешён
    r = run([app, "--headless", "--scenario", "calblock", "--frames", "60",
             "--settings", str(cal_settings), "--calibration", str(cal_file)],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calblock cal rc={r.returncode}: {r.stderr.strip()}")
    chk.check("CAL_STATE required=1 valid=1 blocked=0" in out,
              "e2e calblock: calibrated device still blocked")
    chk.check("FLIGHT_START" in out and "flight_starts=1" in out,
              "e2e calblock: flight not allowed after calibration")
    chk.check("cal_blocked=0" in out and "cal_found=1" in out and "cal_valid=1" in out,
              "e2e calblock: calibrated summary state wrong")
    chk.check("CALIBRATION_AUTO_OPEN" not in out and "FLIGHT_BLOCKED" not in out,
              "e2e calblock: calibrated radio unexpectedly opened calibration/blocked")
    # Исключения T-144: клавиатура/виртуальный/тестовый ввод не блокируются.
    r = run([app, "--headless", "--frames", "2", "--input", "keyboard", "--no-save"],
            work, timeout=60)
    chk.check(r.returncode == 0, f"e2e keyboard exception rc={r.returncode}: {r.stderr.strip()}")
    chk.check("cal_required=0" in r.stdout and "cal_blocked=0" in r.stdout,
              "e2e keyboard: T-144 blocked keyboard input")
    # separate reset of calibration (settings_calibration.json) vs settings_ui.json
    reset_out = work / "input_profile_reset.json"
    if reset_out.exists():
        reset_out.unlink()
    settings_before = settings.read_text(encoding="utf-8")
    r = run([app, "--headless", "--scenario", "calreset", "--frames", "80",
             "--settings", str(settings), "--calibration", str(cal_file),
             "--hid-profile", str(hid_out),
             "--hid-profile-out", str(reset_out)], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calreset rc={r.returncode}: {r.stderr.strip()}")
    chk.check("REQUEST bits=0x000a0000" in out, "e2e calreset: SAVE|SAVE_HID_PROFILE req")
    chk.check("CALIBRATION_SAVED path=" in out and "settings_calibration.json ok=1" in out,
              "e2e calreset: calibration save failed")
    chk.check("HID_PROFILE_SAVED path=" in out and "ok=1" in out,
              "e2e calreset: profile save failed")
    chk.check(settings.read_text(encoding="utf-8") == settings_before,
              "e2e calreset: settings_ui.json changed by calibration reset")
    cj = json.loads(cal_file.read_text(encoding="utf-8"))
    cdev = cj.get("devices", {})
    centry = cdev.get("test:default") or next(iter(cdev.values()), {})
    caxes = centry.get("axes", {})
    for name in ("roll", "pitch", "yaw", "throttle"):
        ax = caxes.get(name, {})
        chk.check(ax.get("invert") is False and float(ax.get("min", 1)) == 0.0 and
                  float(ax.get("center", 1)) == 0.0 and float(ax.get("max", 1)) == 0.0 and
                  float(ax.get("deadzone", 1)) == 0.0 and float(ax.get("trim", 1)) == 0.0,
                  f"e2e calreset: axis {name} not reset")
    chk.check(reset_out.exists(), "e2e calreset: reset profile not written")
    rj = json.loads(reset_out.read_text(encoding="utf-8"))
    rch = {c.get("channel"): c for c in rj["profile"]["channels"]}
    for idx in (0, 1, 2, 3):
        c = rch.get(idx, {})
        chk.check(c.get("invert") is False and float(c.get("deadband", 1)) == 0.0 and
                  float(c.get("trim", 1)) == 0.0,
                  f"e2e calreset: profile channel {idx} not reset")

    # 5c) T-100 (HR-002-8j1..8j4): bindings — фронт AUX4 вверх привязывает FREE AUX,
    #     нисходящий фронт AUX2 игнорируется, диапазон правится стрелками и
    #     сохраняется/читается обратно из HID-профиля.
    bind_settings = work / "bind_settings.json"
    bind_out = work / "input_profile_bindings.json"
    for p in (bind_settings, bind_out):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "bindings", "--frames", "160",
             "--settings", str(bind_settings), "--hid-profile-out", str(bind_out)],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e bindings rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=bindings frames=160" in out, "e2e bindings: scenario/frames")
    chk.check("SCREEN from=settings to=bindings" in out, "e2e bindings: bindings not opened")
    chk.check("SCREEN from=bindings to=settings" in out, "e2e bindings: bindings back")
    chk.check("HID_PROFILE_SAVED" in out and "ok=1" in out,
              "e2e bindings: profile save failed")
    chk.check((_num(out, "hid_profile_saved") or 0) >= 1,
              "e2e bindings: summary profile saved < 1")
    chk.check(bind_out.exists(), "e2e bindings: HID profile file not created")
    bcontent = bind_out.read_text(encoding="utf-8") if bind_out.exists() else ""
    try:
        bj = json.loads(bcontent)
        bsw = bj["profile"]["switches"]
    except Exception as exc:  # noqa: BLE001
        bsw = []
        chk.check(False, f"e2e bindings: profile JSON invalid: {exc}")
    free_sw = next((s for s in bsw if s.get("name") == "free_aux"), None)
    chk.check(free_sw is not None, "e2e bindings: free_aux switch not saved")
    if free_sw is not None:
        chk.check(free_sw.get("aux_channel") == 3,
                  f"e2e bindings: free_aux aux_channel={free_sw.get('aux_channel')} (want 3)")
        chk.check(free_sw.get("source") == "axis" and free_sw.get("index") == 7,
                  "e2e bindings: free_aux source/index != axis/7")
        chk.check(free_sw.get("positions") == 2, "e2e bindings: free_aux positions != 2")
        th = free_sw.get("threshold_milli", [])
        chk.check(len(th) == 2 and th[0] == 364 and th[1] == 955,
                  f"e2e bindings: free_aux threshold_milli={th} (want [364, 955])")
    arm_sw = next((s for s in bsw if s.get("name") == "arm"), None)
    chk.check(arm_sw is not None and arm_sw.get("aux_channel") == 0,
              "e2e bindings: arm binding changed unexpectedly")
    r = run([app, "--headless", "--frames", "2", "--no-save",
             "--hid-profile", str(bind_out)], work, timeout=60)
    chk.check(r.returncode == 0,
              f"e2e bindings: profile reload rc={r.returncode}: {r.stderr.strip()}")
    chk.check("hid_profile_loaded=1" in r.stdout, "e2e bindings: profile not reloaded")

    # 5b) T-094 (HR-002-2g): R в полёте после 3 с (раньше модалка не открывалась
    #     над FLIGHT и R молчал) и R в паузе (раньше UI игнорировал R в PAUSE).
    r = run([app, "--headless", "--scenario", "restart", "--no-save"], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e restart rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=restart frames=230" in out, "e2e restart: scenario/frames")
    chk.check(out.count("RESTART quick=1") == 2,
              f"e2e restart: RESTART quick count={out.count('RESTART quick=1')} (want 2)")
    chk.check("SCREEN from=flight to=pause" in out, "e2e restart: pause not reached")
    chk.check("SCREEN from=pause to=flight" in out, "e2e restart: R in pause did not resume")
    chk.check("ui_screen=flight" in out, "e2e restart: final screen != flight")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e restart: nan/dropped")

    # 5c) T-101 (PP3): hot-plug HID и выбор устройства при нескольких HID
    #     (виртуальные устройства через внутренний тестовый хук; e2e/headless).
    hp_dir = work / "hotplug"
    hp_dir.mkdir(parents=True, exist_ok=True)
    hp_settings = hp_dir / "settings_ui.json"
    hp_hid = hp_dir / "settings_hid.json"
    for p in (hp_settings, hp_hid):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "hotplug", "--settings", str(hp_settings)],
            work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e hotplug rc={r.returncode}: {r.stderr.strip()}")
    chk.check("mt_app: OK" in out, "e2e hotplug: missing OK")
    chk.check("SCENARIO name=hotplug frames=190" in out, "e2e hotplug: scenario/frames")
    chk.check("SCREEN from=main to=settings" in out, "e2e hotplug: settings not opened")
    chk.check("HID_DEVICE_SETTINGS" in out and "loaded=0" in out,
              "e2e hotplug: fresh settings not reported")
    chk.check('evt=attached devices=2 active=0 selected=0 backend=replay '
              'keyboard_fallback=0 manual_keyboard=0 path=virtual://hp-a' in out,
              "e2e hotplug: second device attach/active A wrong")
    chk.check("HID_DEVICE_SELECT source=key slot=1 index=1 path=virtual://hp-b ok=1" in out,
              "e2e hotplug: select B key did not switch")
    chk.check("HID_DEVICE_SAVED" in out and "ok=1" in out,
              "e2e hotplug: selection not saved")
    chk.check(out.count("HID_DEVICE_SAVED") >= 3, "e2e hotplug: expected >=3 saves")
    chk.check('evt=switched devices=2 active=0 selected=0 backend=replay '
              'keyboard_fallback=0 manual_keyboard=0 path=virtual://hp-b '
              'product="Virtual Pocket B"' in out,
              "e2e hotplug: switch to B not logged")
    chk.check('evt=detached devices=1 active=0 selected=0' in out and
              'path=virtual://hp-b' in out,
              "e2e hotplug: detach A / keep B not logged")
    chk.check("HID_DEVICE_SELECT source=key slot=1 index=-1 path=keyboard ok=1" in out,
              "e2e hotplug: keyboard selection via UI keys failed")
    chk.check('evt=switched+keyboard_fallback devices=1 active=-1 selected=-1 '
              'backend=keyboard keyboard_fallback=1 manual_keyboard=1' in out,
              "e2e hotplug: manual keyboard fallback not logged")
    chk.check('evt=attached devices=2 active=-1 selected=-1 backend=keyboard '
              'keyboard_fallback=1 manual_keyboard=1' in out,
              "e2e hotplug: manual keyboard overridden by attach")
    chk.check("HID_DEVICE_SELECT source=key slot=0 index=0 path=virtual://hp-b ok=1" in out,
              "e2e hotplug: leaving manual keyboard failed")
    chk.check('evt=switched+keyboard_left devices=2 active=0 selected=0' in out,
              "e2e hotplug: keyboard->device switch not logged")
    chk.check('evt=detached+switched devices=1' in out and
              'path=virtual://hp-a' in out,
              "e2e hotplug: active B detach did not switch to A")
    chk.check(out.count('evt=detached+switched+keyboard_fallback devices=0') >= 2,
              "e2e hotplug: last-device detach did not fall back to keyboard")
    chk.check('evt=attached+switched+keyboard_left devices=1' in out and
              'path=virtual://hp-b' in out,
              "e2e hotplug: reattach did not leave keyboard")
    chk.check("hid_hotplug_devices=0" in out and "hid_hotplug_selected=-1" in out and
              "hid_hotplug_keyboard=1" in out and "hid_hotplug_manual_kb=0" in out,
              "e2e hotplug: final hotplug summary wrong")
    chk.check(_num(out, "hid_hotplug_switches") == 7,
              f"e2e hotplug: switches={_num(out, 'hid_hotplug_switches')}")
    chk.check(_num(out, "hid_hotplug_events") == 10,
              f"e2e hotplug: events={_num(out, 'hid_hotplug_events')}")
    chk.check("hid_device_loaded=0" in out and "hid_device_saved=3" in out,
              "e2e hotplug: device settings summary wrong")
    chk.check("hid_mode=keyboard" in out, "e2e hotplug: final HID mode != keyboard")
    chk.check("cal_required=0" in out and "cal_blocked=0" in out,
              "e2e hotplug: T-144 blocked virtual HID input")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e hotplug: nan/dropped")
    chk.check(hp_hid.exists(), "e2e hotplug: settings_hid.json not created")
    hcontent = hp_hid.read_text(encoding="utf-8") if hp_hid.exists() else ""
    try:
        hj = json.loads(hcontent)
    except Exception as exc:  # noqa: BLE001
        hj = {}
        chk.check(False, f"e2e hotplug: settings_hid.json invalid: {exc}")
    chk.check(hj.get("format_version") == 1, "e2e hotplug: hid settings version")
    chk.check(hj.get("device_path") == "virtual://hp-b",
              f"e2e hotplug: saved device_path={hj.get('device_path')}")
    chk.check(hj.get("prefer_keyboard") is False, "e2e hotplug: saved prefer_keyboard != false")
    # Сохранённый выбор читается обратно.
    r = run([app, "--headless", "--frames", "5", "--settings", str(hp_settings)],
            work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e hotplug reload rc={r.returncode}: {r.stderr.strip()}")
    chk.check("HID_DEVICE_SETTINGS" in out and "loaded=1" in out and
              "device_path=virtual://hp-b" in out,
              "e2e hotplug: saved device_path not reloaded")
    chk.check("hid_device_loaded=1" in out and "hid_device_saved=0" in out,
              "e2e hotplug: reload summary wrong")
    # Сохранённый выбор клавиатуры: устройство не перехватывает ввод даже при attach.
    hp_hid.write_text('{"format_version": 1, "device_path": "", "prefer_keyboard": true}\n',
                      encoding="utf-8")
    r = run([app, "--headless", "--scenario", "hotplug", "--frames", "3",
             "--settings", str(hp_settings)], work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e hotplug kbpref rc={r.returncode}: {r.stderr.strip()}")
    chk.check("HID_DEVICE_SETTINGS" in out and "loaded=1" in out and
              "pref_keyboard=1" in out,
              "e2e hotplug: saved keyboard preference not loaded")
    chk.check("hid_hotplug_manual_kb=1" in out and "hid_hotplug_keyboard=1" in out,
              "e2e hotplug: saved keyboard preference not applied")
    chk.check("HID mode=keyboard" in out, "e2e hotplug: keyboard preference mode != keyboard")

    # 5d) T-145: hot-plug с per-device калибровкой по ключу T-144, блокировкой
    #     неоткалиброванного пульта, безопасным RC при отключении, сменой порта
    #     и исключением для клавиатуры (сценарий hotplugcal).
    hpc_dir = work / "hotplugcal"
    hpc_dir.mkdir(parents=True, exist_ok=True)
    hpc_settings = hpc_dir / "settings_ui.json"
    hpc_hid = hpc_dir / "settings_hid.json"
    hpc_cal = hpc_dir / "settings_calibration.json"

    def _hpc_entry(serial, label, path):
        axes = {}
        for name, ch in (("roll", 0), ("pitch", 1), ("yaw", 3), ("throttle", 2)):
            axes[name] = {"src_axis": ch, "invert": False, "min": -1.0, "center": 0.0,
                          "max": 1.0, "deadzone": 0.01, "trim": 0.0}
        return {"kind": "serial", "shared": False, "label": label, "serial": serial,
                "vendor_id": 0x1209, "product_id": 0x4F54, "usage_page": 1, "usage": 5,
                "descriptor_hash": "0x0000000000000000", "path": path, "axes": axes}

    def _hpc_write_cal(keys):
        devices = {f"serial:{s}": _hpc_entry(s, l, p) for (s, l, p) in keys}
        hpc_cal.write_text(json.dumps({
            "$schema": "urn:fuckpv:schema:settings_calibration:v2",
            "format_version": 2, "devices": devices}), encoding="utf-8")

    for p in (hpc_settings, hpc_hid, hpc_cal):
        if p.exists():
            p.unlink()
    # A откалиброван, B — новый неоткалиброванный пульт.
    _hpc_write_cal([("HP-A", "Pocket A", "usb://hp-a")])
    r = run([app, "--headless", "--scenario", "hotplugcal", "--settings", str(hpc_settings),
             "--calibration", str(hpc_cal)], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e hotplugcal rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=hotplugcal frames=220" in out,
              "e2e hotplugcal: scenario/frames")
    chk.check("CAL_STATE required=1 valid=0 blocked=1" in out and
              "key=serial:HP-B" in out,
              "e2e hotplugcal: uncalibrated B not blocked")
    chk.check("FLIGHT_BLOCKED reason=calibration_required key=serial:HP-B" in out,
              "e2e hotplugcal: flight start not blocked for B")
    chk.check("CALIBRATION_AUTO_OPEN reason=calibration_required from=levels "
              "key=serial:HP-B" in out and
              "CALIBRATION_AUTO_ABORT reason=cancelled" in out and
              "SCREEN from=levels to=calibration" in out,
              "e2e hotplugcal: blocked start did not open/abort calibration wizard")
    chk.check("MI Mouse A1w" not in out and "USB Keyboard" not in out and
              'product="Radiomaster Pocket Joystick"' in out,
              "e2e hotplugcal: non-controller HID leaked into active radio/logs")
    chk.check("hid_hotplug_devices=1" in out,
              "e2e hotplugcal: non-controller in hotplug device list")
    chk.check("CALIBRATION_SWITCHED key=serial:HP-A kind=serial complete=1 found=1 blocked=0 "
              "path=usb://hp-a" in out,
              "e2e hotplugcal: calibration A not picked on attach")
    chk.check("FLIGHT_START" in out and _num(out, "flight_starts") == 1,
              "e2e hotplugcal: flight not started after A calibration picked")
    chk.check("CALIBRATION_SWITCHED key=serial:HP-A kind=serial complete=1 found=1 blocked=0 "
              "path=usb://hp-a2" in out,
              "e2e hotplugcal: USB port change lost A calibration")
    chk.check("CALIBRATION_SWITCHED key=serial:HP-B kind=serial complete=1 found=0 blocked=1 "
              "path=usb://hp-b" in out,
              "e2e hotplugcal: uncalibrated B switch not blocked")
    chk.check("CAL_STATE required=0 valid=1 blocked=0" in out and
              "key=test:default" in out,
              "e2e hotplugcal: keyboard fallback blocked by T-144")
    chk.check("CALIBRATION_SWITCHED key=test:default kind=test complete=1 found=0 blocked=0 "
              "path=-" in out,
              "e2e hotplugcal: keyboard fallback calibration state wrong")
    chk.check("HID_HOTPLUG evt=detached+switched+keyboard_fallback devices=0" in out,
              "e2e hotplugcal: keyboard fallback event missing")
    chk.check("CAL_STATE required=1 valid=1 blocked=0" in out and
              "key=serial:HP-A" in out,
              "e2e hotplugcal: A reconnect not restored")
    chk.check("cal_required=1" in out and "cal_valid=0" in out and "cal_blocked=1" in out and
              "cal_found=0" in out and "cal_key=serial:HP-B" in out and
              "cal_kind=serial" in out,
              "e2e hotplugcal: final blocked summary wrong")
    chk.check((_num(out, "cal_blocked_ticks") or 0) > 0 and
              (_num(out, "cal_flight_blocked") or 0) >= 1,
              "e2e hotplugcal: blocked counters not set")
    chk.check((_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "scene_frames") or 0) > 0 and
              (_num(out, "menu_skip_ticks") or 0) > 0,
              "e2e hotplugcal: T-148 flight/menu tick split wrong")
    chk.check(extract_field(out, "rc_roll_us") == "1500" and
              extract_field(out, "rc_pitch_us") == "1500" and
              extract_field(out, "rc_yaw_us") == "1500" and
              extract_field(out, "rc_thr_us") == "1000",
              "e2e hotplugcal: safe neutral RC not applied while blocked")
    chk.check("hid_hotplug_devices=1" in out and "hid_device_path=usb://hp-b" in out,
              "e2e hotplugcal: final hotplug device state wrong")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e hotplugcal: nan/dropped")
    # После сохранения калибровки B (запись serial:HP-B в файле) новый пульт
    # освобождается без перезапуска; в кадре 100 (B) блокировки нет.
    _hpc_write_cal([("HP-A", "Pocket A", "usb://hp-a"),
                    ("HP-B", "Pocket B", "usb://hp-b")])
    r = run([app, "--headless", "--scenario", "hotplugcal", "--settings", str(hpc_settings),
             "--calibration", str(hpc_cal)], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e hotplugcal cal rc={r.returncode}: {r.stderr.strip()}")
    chk.check("FLIGHT_BLOCKED" not in out,
              "e2e hotplugcal cal: calibrated devices still blocked")
    chk.check("CALIBRATION_SWITCHED key=serial:HP-B kind=serial complete=1 found=1 blocked=0 "
              "path=usb://hp-b" in out,
              "e2e hotplugcal cal: B calibration not picked after save")
    chk.check("FLIGHT_START" in out and (_num(out, "flight_starts") or 0) >= 1,
              "e2e hotplugcal cal: flight not allowed for calibrated B")
    chk.check("cal_required=1" in out and "cal_valid=1" in out and "cal_blocked=0" in out and
              "cal_found=1" in out and "cal_key=serial:HP-B" in out,
              "e2e hotplugcal cal: final calibrated summary wrong")
    chk.check("cal_blocked_ticks=0" in out, "e2e hotplugcal cal: blocked ticks > 0")
    chk.check(extract_field(out, "frame_scene") == "1" and
              (_num(out, "flight_ticks") or 0) > 0 and
              (_num(out, "scene_frames") or 0) > 0,
              "e2e hotplugcal cal: flight tick/render not active after calibration")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e hotplugcal cal: nan/dropped")
    chk.check("MI Mouse A1w" not in out and "USB Keyboard" not in out,
              "e2e hotplugcal cal: non-controller leaked into logs")

    # 5e) T-150: RESUME_FLIGHT при заблокированном пульте -> авто мастер
    #     калибровки (из PAUSE), отмена -> возврат на LEVELS с баннером.
    rsa_dir = work / "calblock_resume"
    rsa_dir.mkdir(parents=True, exist_ok=True)
    rsa_settings = rsa_dir / "settings_ui.json"
    rsa_cal = rsa_dir / "settings_calibration.json"
    for p in (rsa_settings, rsa_cal):
        if p.exists():
            p.unlink()
    _hpc_write_cal([("HP-A", "Pocket A", "usb://hp-a")])
    rsa_cal.write_text(hpc_cal.read_text(encoding="utf-8"), encoding="utf-8")
    r = run([app, "--headless", "--scenario", "calblock-resume",
             "--settings", str(rsa_settings), "--calibration", str(rsa_cal)],
            work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e calblock-resume rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=calblock-resume frames=120" in out,
              "e2e calblock-resume: scenario/frames")
    chk.check("SCREEN from=levels to=flight" in out and
              "SCREEN from=flight to=pause" in out and
              out.count("FLIGHT_START") == 1,
              "e2e calblock-resume: initial flight/pause flow wrong")
    chk.check("CALIBRATION_SWITCHED key=serial:HP-B kind=serial complete=1 found=0 blocked=1 "
              "path=usb://hp-b" in out,
              "e2e calblock-resume: uncalibrated B switch not blocked")
    chk.check("FLIGHT_BLOCKED reason=calibration_required key=serial:HP-B" in out and
              "CALIBRATION_AUTO_OPEN reason=calibration_required from=pause "
              "key=serial:HP-B" in out and
              "SCREEN from=pause to=calibration" in out,
              "e2e calblock-resume: blocked RESUME did not open calibration from PAUSE")
    chk.check("mt_app: RESUME" not in out,
              "e2e calblock-resume: flight resumed while calibration blocked")
    chk.check("CALIBRATION_AUTO_ABORT reason=cancelled" in out and
              "SCREEN from=calibration to=pause" in out and
              "SCREEN from=pause to=levels" in out and
              "ui_screen=levels" in out,
              "e2e calblock-resume: cancel did not return to LEVELS")
    chk.check("cal_blocked=1" in out and "cal_key=serial:HP-B" in out and
              "flight_starts=1" in out,
              "e2e calblock-resume: final blocked state wrong")
    chk.check("MI Mouse A1w" not in out, "e2e calblock-resume: mouse leaked into logs")
    chk.check("nan=0" in out and "ui_dropped=0" in out, "e2e calblock-resume: nan/dropped")

    # 6) quit: Esc -> модалка CONFIRM_QUIT_APP -> подтверждение -> UI_REQ_QUIT_APP.
    r = run([app, "--headless", "--scenario", "quit", "--no-save"], work, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"e2e quit rc={r.returncode}: {r.stderr.strip()}")
    chk.check("MODAL_OPEN modal=4" in out, "e2e quit: quit modal not opened")
    chk.check("REQUEST bits=0x00000020" in out, "e2e quit: QUIT_APP req missing")
    chk.check("ui_quits=1" in out, "e2e quit: ui_quits != 1")

    # 7) T-162: приёмник/вход всегда — меню, пауза, неактивное/свёрнутое окно,
    #    возврат в полёт (полётный тик/FC в меню и паузе не идут).
    run_rx_always_e2e(chk, app, args, work)

    # 7b) T-166: выключение прохода «Оптика» в UI и загрузка уровня без
    #     включённых проходов постобработки (NO_POST, passes=0) не виснут.
    t166_ui = work / "t166_optics_ui"
    t166_ui.mkdir(parents=True, exist_ok=True)
    t166_ui_settings = t166_ui / "settings_ui.json"
    for p in (t166_ui_settings, t166_ui / "settings_graphics.json",
              t166_ui / "settings_hid.json"):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "optics-off-load", "--frames", "120",
             "--settings", str(t166_ui_settings)], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-166 optics-off-load rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=optics-off-load frames=120" in out,
              "T-166 optics-off-load: scenario/frames")
    chk.check("GFX_APPLIED reason=ui" in out and "passes=0" in out,
              "T-242 optics-off-load: Оптика did not turn off via UI (derived passes!=0)")
    chk.check("LOAD_DONE kind=level percent=100" in out and
              (_num(out, "flight_starts") or 0) == 1 and
              (_num(out, "scene_frames") or 0) > 0,
              "T-166 optics-off-load: level loading/flight did not complete")
    chk.check("nan=0" in out and "ui_dropped=0" in out,
              "T-166 optics-off-load: nan/dropped")

    t166_np = work / "t166_optics_nopost"
    t166_np.mkdir(parents=True, exist_ok=True)
    t166_np_settings = t166_np / "settings_ui.json"
    t166_np_settings.write_text('{"format_version": 1}\n', encoding="utf-8")
    (t166_np / "settings_graphics.json").write_text(
        '{"format_version": 1, "preset": "custom", "base_preset": "performance", '
        '"settings": {"post_enabled": false, "post_optics": false, '
        '"post_vtx": false, "post_grade": false, "internal_scale_pct": 25}}\n',
        encoding="utf-8")
    for p in (t166_np / "settings_hid.json",):
        if p.exists():
            p.unlink()
    r = run([app, "--headless", "--scenario", "bando5-off", "--frames", "150",
             "--settings", str(t166_np_settings)], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-166 bando5-off rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=bando5-off frames=150" in out,
              "T-166 bando5-off: scenario/frames")
    chk.check("gfx_loaded=1" in out and "gfx_passes=0" in out and "warn_no_post" in out,
              "T-166 bando5-off: NO_POST settings not applied")
    chk.check("FLIGHT_START level=" in out and "levels/bando/bando.mtlvl" in out and
              "presets/drone_5_freestyle.json" in out,
              "T-166 bando5-off: bando/5\" level preset not loaded")
    chk.check("LOAD_DONE kind=level percent=100" in out and
              (_num(out, "flight_starts") or 0) == 1 and
              (_num(out, "scene_frames") or 0) > 0,
              "T-166 bando5-off: level loading/flight did not complete under NO_POST")
    chk.check("nan=0" in out and "ui_dropped=0" in out,
              "T-166 bando5-off: nan/dropped")

    # 7c) T-170: выключенная «Оптика»/NO_POST (passes=0) на разных внутренних
    #     масштабах 25..200% — сценарии загружаются, UI строится без overflow,
    #     масштаб применяется в рендер (gfx_scale/internal_scale_pct).
    for scale in (25, 50, 75, 100, 125, 200):
        t170_np = work / f"t170_nopost_{scale}"
        t170_np.mkdir(parents=True, exist_ok=True)
        t170_ui = t170_np / "settings_ui.json"
        t170_ui.write_text('{"format_version": 1}\n', encoding="utf-8")
        (t170_np / "settings_graphics.json").write_text(
            json.dumps({
                "format_version": 1, "preset": "custom", "base_preset": "performance",
                "settings": {"post_enabled": False, "post_optics": False,
                             "post_vtx": False, "post_grade": False,
                             "internal_scale_pct": scale},
            }) + "\n", encoding="utf-8")
        if (t170_np / "settings_hid.json").exists():
            (t170_np / "settings_hid.json").unlink()
        r = run([app, "--headless", "--scenario", "bando5-off", "--frames", "150",
                 "--settings", str(t170_ui)], work, timeout=120)
        out = r.stdout
        tag = f"T-170 bando5-off NO_POST scale={scale}"
        chk.check(r.returncode == 0, f"{tag} rc={r.returncode}: {r.stderr.strip()}")
        chk.check(f"internal_scale_pct={scale}" in out and
                  f"gfx_scale={scale}" in out,
                  f"{tag}: scale not applied to renderer")
        chk.check("gfx_loaded=1" in out and "gfx_passes=0" in out and "warn_no_post" in out,
                  f"{tag}: NO_POST settings not applied")
        chk.check("LOAD_DONE kind=level percent=100" in out and
                  (_num(out, "flight_starts") or 0) == 1 and
                  (_num(out, "scene_frames") or 0) > 0,
                  f"{tag}: level loading/flight did not complete")
        chk.check("nan=0" in out and "ui_dropped=0" in out,
                  f"{tag}: nan/dropped")

    for scale in (25, 125, 200):
        t170_opt = work / f"t170_optics_off_{scale}"
        t170_opt.mkdir(parents=True, exist_ok=True)
        t170_ui = t170_opt / "settings_ui.json"
        t170_ui.write_text('{"format_version": 1}\n', encoding="utf-8")
        (t170_opt / "settings_graphics.json").write_text(
            json.dumps({
                "format_version": 1, "preset": "custom", "base_preset": "performance",
                "settings": {"post_enabled": True, "post_optics": True,
                             "post_vtx": False, "post_grade": True,
                             "internal_scale_pct": scale},
            }) + "\n", encoding="utf-8")
        if (t170_opt / "settings_hid.json").exists():
            (t170_opt / "settings_hid.json").unlink()
        r = run([app, "--headless", "--scenario", "optics-off-load", "--frames", "120",
                 "--settings", str(t170_ui)], work, timeout=120)
        out = r.stdout
        tag = f"T-170 optics-off-load scale={scale}"
        chk.check(r.returncode == 0, f"{tag} rc={r.returncode}: {r.stderr.strip()}")
        chk.check(f"internal_scale_pct={scale}" in out and
                  f"gfx_scale={scale}" in out,
                  f"{tag}: scale not applied to renderer")
        chk.check("GFX_APPLIED reason=ui" in out and "passes=0" in out and
                  "gfx_passes=0" in out,
                  f"{tag}: Оптика did not turn off via UI (derived passes!=0)")
        chk.check("LOAD_DONE kind=level percent=100" in out and
                  (_num(out, "flight_starts") or 0) == 1 and
                  (_num(out, "scene_frames") or 0) > 0,
                  f"{tag}: level loading/flight did not complete")
        chk.check("nan=0" in out and "ui_dropped=0" in out,
                  f"{tag}: nan/dropped")

    # 7d) T-175/T-176: HUD в полёте — масштаб HUD зависит только от hud_scale_pct
    #     (75/100/125) и не зависит от internal_scale_pct (25..200); при HUD=OFF
    #     скрывается ВЕСЬ HUD (верх+низ), статистика F3 остаётся (ui_texts=8).
    hud_dir = work / "hud_e2e"
    hud_dir.mkdir(parents=True, exist_ok=True)
    hud_hashes: dict[int, set[str]] = {75: set(), 100: set(), 125: set()}

    def run_hud(tag: str, *, internal: int, hud_scale: int, hud: bool,
                scenario: str = "stage4", frames: int = 100,
                expect_texts: int | None = None) -> str:
        d = hud_dir / tag
        d.mkdir(parents=True, exist_ok=True)
        ui_s = d / "settings_ui.json"
        ui_s.write_text('{"format_version": 1}\n', encoding="utf-8")
        (d / "settings_graphics.json").write_text(
            json.dumps({
                "format_version": 1, "preset": "custom",
                "base_preset": "performance",
                "settings": {
                    "post_enabled": False, "internal_scale_pct": internal,
                    "hud_scale_pct": hud_scale, "hud": hud, "osd": True,
                },
            }) + "\n", encoding="utf-8")
        if (d / "settings_hid.json").exists():
            (d / "settings_hid.json").unlink()
        rr = run([app, "--headless", "--scenario", scenario, "--frames",
                  str(frames), "--settings", str(ui_s)], work, timeout=120)
        o = rr.stdout
        chk.check(rr.returncode == 0, f"{tag} rc={rr.returncode}: {rr.stderr.strip()}")
        chk.check("nan=0" in o and "ui_dropped=0" in o, f"{tag}: nan/dropped")
        chk.check("ui_screen=flight" in o, f"{tag}: not in flight")
        if expect_texts is not None:
            chk.check(extract_field(o, "ui_texts") == str(expect_texts),
                      f"{tag}: ui_texts={extract_field(o, 'ui_texts')} "
                      f"(want {expect_texts})")
        return o

    for hs in (75, 100, 125):
        for sc in (25, 50, 75, 100, 125, 200):
            o = run_hud(f"hs{hs}_sc{sc}", internal=sc, hud_scale=hs, hud=True)
            chk.check(f"internal_scale_pct={sc}" in o and
                      f"gfx_hud_scale={hs}" in o and "gfx_hud=1" in o,
                      f"T-175 hs={hs} sc={sc}: settings not applied")
            chk.check((_num(o, "ui_texts") or 0) > 0 and
                      (_num(o, "ui_cmds") or 0) > 0,
                      f"T-175 hs={hs} sc={sc}: HUD commands/text missing")
            h = extract_field(o, "ui_hash")
            chk.check(h is not None, f"T-175 hs={hs} sc={sc}: ui_hash missing")
            if h is not None:
                hud_hashes[hs].add(h)
    for hs in (75, 100, 125):
        chk.check(len(hud_hashes[hs]) == 1,
                  f"T-175 hs={hs}: HUD layout depends on internal_scale "
                  f"({len(hud_hashes[hs])} distinct ui_hash)")
    chk.check(len({next(iter(hud_hashes[hs]), None) for hs in (75, 100, 125)}) == 3,
              "T-175: HUD layout differs across hud_scale 75/100/125")
    # T-177 e2e: neutral stick HUD (roll/pitch/yaw = 1500 us, no demo sticks)
    # stays centered/stable across HUD scales without dropped UI commands.
    for hs in (75, 100, 125):
        o_t177 = run_hud(f"t177_hs{hs}", internal=100, hud_scale=hs, hud=True)
        chk.check(extract_field(o_t177, "rc_roll_us") == "1500" and
                  extract_field(o_t177, "rc_pitch_us") == "1500" and
                  extract_field(o_t177, "rc_yaw_us") == "1500" and
                  extract_field(o_t177, "demo_sticks") == "0",
                  f"T-177 e2e hs={hs}: neutral sticks not 1500/no-demo")
        chk.check("ui_dropped=0" in o_t177 and
                  (_num(o_t177, "ui_quads") or 0) > 0 and
                  (_num(o_t177, "ui_cmds") or 0) > 0,
                  f"T-177 e2e hs={hs}: HUD stick commands missing/dropped")
    o_off = run_hud("hud_off", internal=100, hud_scale=100, hud=False,
                    expect_texts=0)
    chk.check((_num(o_off, "ui_cmds") or 0) == 0 and
              (_num(o_off, "ui_quads") or 0) == 0 and
              "ui_texts=0" in o_off,
              "T-176: HUD OFF hides whole flight HUD (top+bottom, 0 UI cmds)")
    o_on = run_hud("hud_on", internal=100, hud_scale=100, hud=True)
    chk.check((_num(o_on, "ui_texts") or 0) > 0 and
              (_num(o_on, "ui_cmds") or 0) > (_num(o_off, "ui_cmds") or 0),
              "T-176: HUD ON restores flight HUD")
    o_f3 = run_hud("hud_off_f3", internal=100, hud_scale=100, hud=False,
                   scenario="hud-f3", frames=80, expect_texts=8)
    chk.check((_num(o_f3, "ui_cmds") or 0) > 0 and
              (_num(o_f3, "ui_texts") or 0) == 8,
              "T-176: HUD OFF + F3 keeps stats overlay (8 texts)")
    chk.check("SCENARIO name=hud-f3 frames=80" in o_f3,
              "T-176: hud-f3 scenario log missing")
    # Обе сборки покрывают синхронизацию HUD: settings-gfx выше переключает
    # HUD на вкладке «Интерфейс» и сохраняет/загружает gfx_hud=0.

    # T-001-esc_simulation_bluejay: settings_esc.json v1 — загрузка/применение
    # к 4 ESC мира, приоритеты/детерминизм, битый файл, первое сохранение, --no-save.
    run_t001_esc_settings_e2e(chk, app, args, work)

    # T-005-esc_simulation_bluejay: редактор «ESC (Bluejay)» (строка 9 «Дрон/VTX»),
    # settings_esc.json из UI (edit/save/reset/--no-save) и TCP-мост 4-way (5762).
    run_t005_esc_e2e(chk, app, args, work)

    # T-255/T-266: меню → Система → Звук → правка 9 строк (включая oversampling
    # и mute) → settings_audio.json → перезапуск/чтение, disabled при enabled=off,
    # независимость от пресетов графики, битый файл (дефолты без перезаписи), --no-save.
    run_t255_audio_e2e(chk, app, args, work)

    # T-258: desktop-интеграция звука — стартовые писки/ARM/телеметрия/пресеты
    # 3"/5"/7", применение настроек, --no-audio, headless null-sink.
    run_t258_audio_e2e(chk, app, args, work)

    # T-206: динамические пресеты, локализованные уровни, список >2 уровней.
    run_t206_e2e(chk, app, args, work)

    # 8) T-102 (PP5, Q9): горячее подключение/отключение Betaflight Configurator
    #    на вкладке «Дрон/VTX» (реальный TCP/MSP).
    run_bf_bridge_e2e(chk, app, args, work)

    # T-219: профиль управления UI<->BF<->EEPROM, dirty-подтверждения смены
    # дрона/выхода, снимок/active_drone_id, восстановление активного дрона.
    run_t219_e2e(chk, app, args, work)

    if chk.failures:
        print(f"mt_app_test: FAIL (e2e, {len(chk.failures)}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"mt_app_test: PASS (e2e, {chk.checks} проверок)")
    return 0


def run_t001_esc_settings_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-001-esc_simulation_bluejay: settings_esc.json — load/apply/corrupt/save."""
    # Базовая линия без файла настроек ESC (--no-save): поведение по умолчанию.
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "640", "--height", "360", "--no-save"], work, timeout=120)
    base_out = r.stdout
    chk.check(r.returncode == 0, f"T-001 esc baseline rc={r.returncode}: {r.stderr.strip()}")
    base_hash = extract_field(base_out, "cp_hash")
    chk.check(base_hash not in (None, "0x0000000000000000"),
              f"T-001 esc baseline: cp_hash={base_hash}")
    chk.check("ESC_SETTINGS loaded=0 corrupt=0 disabled=1 active=0" in base_out,
              "T-001 esc baseline: --no-save must disable ESC settings")
    chk.check("ESC_SETTINGS_APPLY target=world" not in base_out,
              "T-001 esc baseline: no-file must not apply ESC settings")
    chk.check(extract_field(base_out, "esc_settings_loaded") == "0" and
              extract_field(base_out, "esc_settings_active") == "0",
              "T-001 esc baseline: summary esc fields wrong")

    # Файл настроек рядом с settings_ui.json: defaults + by_drone + by_motor.
    d = work / "t001_esc_custom"
    if d.exists():
        shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True, exist_ok=True)
    settings = d / "settings_ui.json"
    settings.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
    esc_file = d / "settings_esc.json"
    esc_file.write_text(json.dumps({
        "$schema": "urn:fuckpv:schema:settings_esc:v1",
        "format_version": 1,
        "firmware": "bluejay",
        "fw_revision": "0.21",
        "layout_revision": 208,
        "defaults": {
            "pwm_khz_variant": 96,
            "startup_power_min": 60,
            "direction": 3,
            "startup_melody_wait_ms": 0,
        },
        "by_drone": {"drone_5_freestyle": {"startup_power_min": 45}},
        "by_motor": [{}, {"direction": 2}, {}, {}],
    }, indent=2) + "\n", encoding="utf-8")
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "640", "--height", "360", "--settings", str(settings)],
            d, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-001 esc custom rc={r.returncode}: {r.stderr.strip()}")
    chk.check("ESC_SETTINGS loaded=1 corrupt=0 disabled=0 active=1" in out and
              "by_drone=1 by_motor=1 source=loaded" in out,
              "T-001 esc custom: load diagnostics missing")
    chk.check("ESC_SETTINGS_APPLY target=world drone=drone_5_freestyle ok=1 "
              "esc0_pwm=96 esc0_startup_min=45 esc0_startup_max=5 esc0_direction=3 "
              "esc0_rpm_slope=9 esc0_melody_len=27 source=loaded" in out,
              "T-001 esc custom: world apply diagnostics missing/wrong")
    chk.check(extract_field(out, "esc_settings_loaded") == "1" and
              extract_field(out, "esc_settings_corrupt") == "0" and
              extract_field(out, "esc_settings_active") == "1" and
              (_num(out, "esc_settings_applies") or 0) >= 1,
              "T-001 esc custom: summary esc fields wrong")
    custom_hash = extract_field(out, "cp_hash")
    chk.check(custom_hash not in (None, base_hash),
              f"T-001 esc custom: cp_hash not changed ({custom_hash} vs {base_hash})")
    # Повторный запуск детерминирован (тот же файл/мир).
    r2 = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
              "--width", "640", "--height", "360", "--settings", str(settings)],
             d, timeout=120)
    chk.check(r2.returncode == 0 and extract_field(r2.stdout, "cp_hash") == custom_hash,
              "T-001 esc custom: non-deterministic cp_hash on repeat")
    # Явный --esc-settings (альтернативный путь).
    alt = d / "alt_esc.json"
    alt.write_text(esc_file.read_text(encoding="utf-8"), encoding="utf-8")
    r3 = run([app, "--headless", "--frames", "3", "--settings", str(settings),
              "--esc-settings", str(alt)], d, timeout=60)
    chk.check(r3.returncode == 0 and
              f"ESC_SETTINGS loaded=1 corrupt=0 disabled=0 active=1" in r3.stdout and
              str(alt) in r3.stdout,
              "T-001 esc --esc-settings path not loaded")

    # Битый файл: дефолты в памяти (не применяются), файл не перезаписывается.
    cd = work / "t001_esc_corrupt"
    if cd.exists():
        shutil.rmtree(cd, ignore_errors=True)
    cd.mkdir(parents=True, exist_ok=True)
    csettings = cd / "settings_ui.json"
    csettings.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
    cfile = cd / "settings_esc.json"
    broken = '{"format_version": 1, "defaults": {"direction": '
    cfile.write_text(broken, encoding="utf-8")
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "640", "--height", "360", "--settings", str(csettings)],
            cd, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-001 esc corrupt rc={r.returncode}: {r.stderr.strip()}")
    chk.check("ESC_SETTINGS loaded=0 corrupt=1" in out and
              "active=0" in out and "ESC_SETTINGS_WARN text=" in out,
              "T-001 esc corrupt: diagnostics missing")
    chk.check("ESC_SETTINGS_APPLY target=world" not in out,
              "T-001 esc corrupt: inactive settings must not apply")
    chk.check(extract_field(out, "esc_settings_corrupt") == "1" and
              extract_field(out, "esc_settings_active") == "0" and
              extract_field(out, "cp_hash") == base_hash,
              "T-001 esc corrupt: must fall back to baseline and keep corrupt flag")
    chk.check(cfile.read_text(encoding="utf-8") == broken,
              "T-001 esc corrupt: file was overwritten")

    # Первое сохранение из UI/API создаёт settings_esc.json с дефолтами; затем читается.
    sd = work / "t001_esc_save"
    if sd.exists():
        shutil.rmtree(sd, ignore_errors=True)
    sd.mkdir(parents=True, exist_ok=True)
    ssettings = sd / "settings_ui.json"
    r = run([app, "--headless", "--scenario", "settings", "--frames", "70",
             "--settings", str(ssettings)], sd, timeout=60)
    chk.check(r.returncode == 0 and "SETTINGS_SAVED" in r.stdout,
              f"T-001 esc save scenario rc={r.returncode}: {r.stderr.strip()}")
    sfile = sd / "settings_esc.json"
    chk.check(sfile.exists(), "T-001 esc: settings_esc.json not created on first save")
    sj = {}
    if sfile.exists():
        try:
            sj = json.loads(sfile.read_text(encoding="utf-8"))
        except Exception as exc:  # noqa: BLE001
            chk.check(False, f"T-001 esc: saved settings_esc.json invalid: {exc}")
    sdef = sj.get("defaults", {}) if isinstance(sj, dict) else {}
    chk.check(sj.get("$schema") == "urn:fuckpv:schema:settings_esc:v1" and
              sj.get("format_version") == 1 and sj.get("firmware") == "bluejay" and
              sj.get("fw_revision") == "0.21" and sj.get("layout_revision") == 208 and
              sdef.get("pwm_khz_variant") == 48 and
              sdef.get("startup_power_min") == 21 and sdef.get("direction") == 1 and
              sdef.get("startup_melody_wait_ms") == 0,
              f"T-001 esc: saved defaults/header wrong ({sj.get('$schema')}, {sdef})")
    r = run([app, "--headless", "--frames", "3", "--settings", str(ssettings)], sd,
            timeout=60)
    chk.check(r.returncode == 0 and "ESC_SETTINGS loaded=1 corrupt=0 disabled=0 active=1" in
              r.stdout and "source=loaded" in r.stdout,
              "T-001 esc: saved file not loaded on restart")

    # --no-save: файл не читается и не создаётся.
    nd = work / "t001_esc_nosave"
    if nd.exists():
        shutil.rmtree(nd, ignore_errors=True)
    nd.mkdir(parents=True, exist_ok=True)
    nsettings = nd / "settings_ui.json"
    r = run([app, "--headless", "--scenario", "settings", "--frames", "70",
             "--no-save", "--settings", str(nsettings)], nd, timeout=60)
    chk.check(r.returncode == 0 and
              "ESC_SETTINGS loaded=0 corrupt=0 disabled=1 active=0" in r.stdout,
              "T-001 esc nosave: diagnostics wrong")
    chk.check(not (nd / "settings_esc.json").exists() and not nsettings.exists(),
              "T-001 esc nosave: --no-save wrote settings files")


def esc4way_crc16(data: bytes) -> int:
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def esc4way_frame(cmd: int, addr: int, payload: bytes) -> bytes:
    body = bytes([0x2F, cmd & 0xFF, (addr >> 8) & 0xFF, addr & 0xFF,
                  0 if len(payload) == 256 else len(payload)]) + payload
    crc = esc4way_crc16(body)
    return body + bytes([(crc >> 8) & 0xFF, crc & 0xFF])


def esc4way_read_reply(sock: socket.socket, timeout: float = 4.0) -> tuple[int, bytes, int] | None:
    buf = bytearray()
    deadline = time.time() + timeout
    while time.time() < deadline:
        idx = buf.find(b"\x2e")
        if idx > 0:
            del buf[:idx]
        if len(buf) >= 5:
            plen = 256 if buf[4] == 0 else buf[4]
            total = 5 + plen + 1 + 2
            if len(buf) >= total:
                body = bytes(buf[:5 + plen + 1])
                crc_rx = (buf[5 + plen + 1] << 8) | buf[5 + plen + 2]
                if esc4way_crc16(body) == crc_rx:
                    return buf[1], bytes(buf[5:5 + plen]), buf[5 + plen]
                del buf[:1]
                continue
        try:
            chunk = sock.recv(4096)
        except socket.timeout:
            continue
        if not chunk:
            break
        buf += chunk
    return None


def esc4way_cmd(sock: socket.socket, cmd: int, addr: int,
                payload: bytes) -> tuple[int, bytes, int] | None:
    sock.sendall(esc4way_frame(cmd, addr, payload))
    return esc4way_read_reply(sock)


def run_t005_esc_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-005: редактор ESC Bluejay (esc-config/esc-reset) и TCP-мост 4-way (esc-bridge)."""
    sub = work / "t005_esc"
    # Идемпотентность: прошлые прогоны могли оставить settings_esc.json
    # (иначе повторный RIGHT по PWM 96→24 и startup 22→23).
    for d in (sub, work / "t005_esc_cfg", work / "t005_esc_reset", work / "t005_esc_nosave"):
        if d.exists():
            shutil.rmtree(d)
    sub.mkdir(parents=True, exist_ok=True)

    # A) esc-bridge: UI открывает «Дрон/VTX» → строку 9 → редактор → строку 1
    # (мост 4-way, порт 0). Клиент: MSP_SET_PASSTHROUGH → count=4 →
    # DeviceInitFlash(0) → DeviceRead(0x1A00,0xFF) → NAME/поля → PageErase/
    # DeviceWrite/readback → ESC1 не изменён → InterfaceExit → повторный MSP.
    sp = StreamProc([app, "--headless", "--scenario", "esc-bridge", "--frames", "200",
                     "--settings", str(sub / "bridge_ui.json"),
                     "--esc-settings", str(sub / "bridge_esc.json"),
                     "--esc-bridge-port", "0"], sub)
    port = 0
    deadline = time.time() + 20.0
    while time.time() < deadline:
        sp.wait_for("ESC_BRIDGE_START host=127.0.0.1 port=", 0.4)
        m = re.search(r"ESC_BRIDGE_START host=127\.0\.0\.1 port=(\d+)", sp.seen)
        if m:
            port = int(m.group(1))
            break
    chk.check(port > 0, f"T-005 bridge: start not logged (port={port})")
    chk.check("ESC_EDITOR_OPEN" in sp.seen, "T-005 bridge: ESC editor not opened")
    if port > 0:
        try:
            sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
            sock.settimeout(0.2)
            sock.sendall(bytes([0x24, 0x4D, 0x3C, 0x00, 0xF5, 0xF5]))
            reply = sock_read_until(sock, bytes([0x24, 0x4D, 0x3E, 0x01, 0xF5, 0x04]), 4.0)
            chk.check(reply[:7] == bytes([0x24, 0x4D, 0x3E, 0x01, 0xF5, 0x04, 0xF0]),
                      f"T-005 bridge: MSP_SET_PASSTHROUGH reply {reply[:8]!r}")
            r = esc4way_cmd(sock, 0x37, 0, bytes([0]))
            chk.check(r is not None and r[2] == 0 and r[1] == bytes([0xB2, 0xE8, 0x00, 0x01]),
                      f"T-005 bridge: DeviceInitFlash {r!r}")
            r = esc4way_cmd(sock, 0x3A, 0x1A00, bytes([0xFF]))
            chk.check(r is not None and r[2] == 0 and len(r[1]) == 255,
                      f"T-005 bridge: DeviceRead reply {r!r}")
            if r is not None and r[2] == 0 and len(r[1]) == 255:
                eep = r[1]
                chk.check(eep[0] == 0 and eep[1] == 21 and eep[2] == 208,
                          f"T-005 bridge: EEPROM fw/layout {eep[:3]!r}")
                chk.check(eep[0x60:0x67] == b"Bluejay",
                          f"T-005 bridge: NAME {eep[0x60:0x70]!r}")
                chk.check(eep[0x50:0x5C].startswith(b"#BLHELI$EFM8"),
                          f"T-005 bridge: MCU tag {eep[0x50:0x60]!r}")
                chk.check(eep[0x40:0x48] == b"#G_H_30#", "T-005 bridge: LAYOUT tag")
                chk.check(eep[0x04] == 21 and eep[0x07] == 5 and eep[0x0A] == 48 and
                          eep[0x0B] == 1 and eep[0x15] == 4 and eep[0x10] == 255 and
                          eep[0x1B] == 40 and eep[0x1C] == 80 and eep[0x1D] == 4 and
                          eep[0x29] == 2,
                          f"T-005 bridge: Bluejay v0.21 defaults {eep[4:16]!r}")
                chk.check(eep[0x70:0x7B] == bytes([2, 58, 4, 32, 52, 66, 13, 0, 69, 45, 13]),
                          f"T-005 bridge: startup melody {eep[0x70:0x80]!r}")
                new_eep = bytearray(eep)
                new_eep[0x04] = 44
                new_eep[0x0A] = 96
                new_eep[0x0B] = 2
                new_eep[0x10] = 120
                r = esc4way_cmd(sock, 0x39, 0, bytes([0x0D]))
                chk.check(r is not None and r[2] == 0, f"T-005 bridge: PageErase {r!r}")
                r = esc4way_cmd(sock, 0x3B, 0x1A00, bytes(new_eep))
                chk.check(r is not None and r[2] == 0, f"T-005 bridge: DeviceWrite {r!r}")
                r = esc4way_cmd(sock, 0x3A, 0x1A00, bytes([0xFF]))
                chk.check(r is not None and r[2] == 0 and r[1] == bytes(new_eep),
                          "T-005 bridge: DeviceWrite readback byte-exact")
                # Остальные ESC не затронуты (выбор ESC1, InitFlash/Read).
                r = esc4way_cmd(sock, 0x37, 0, bytes([1]))
                chk.check(r is not None and r[2] == 0 and r[1][:2] == bytes([0xB2, 0xE8]),
                          f"T-005 bridge: ESC1 InitFlash {r!r}")
                r = esc4way_cmd(sock, 0x3A, 0x1A00, bytes([0xFF]))
                chk.check(r is not None and r[2] == 0 and r[1][0x04] == 21 and
                          r[1][0x0A] == 48 and r[1][0x0B] == 1,
                          "T-005 bridge: ESC1 defaults intact")
            r = esc4way_cmd(sock, 0x34, 0, bytes([0]))
            chk.check(r is not None and r[2] == 0, f"T-005 bridge: InterfaceExit {r!r}")
            # После InterfaceExit мост снова ждёт MSP_SET_PASSTHROUGH (count=4).
            sock.sendall(bytes([0x24, 0x4D, 0x3C, 0x00, 0xF5, 0xF5]))
            reply = sock_read_until(sock, bytes([0x24, 0x4D, 0x3E, 0x01, 0xF5, 0x04]), 4.0)
            chk.check(reply[:7] == bytes([0x24, 0x4D, 0x3E, 0x01, 0xF5, 0x04, 0xF0]),
                      f"T-005 bridge: MSP wait after InterfaceExit {reply[:8]!r}")
            sock.close()
        except OSError as exc:
            chk.check(False, f"T-005 bridge: TCP failed: {exc}")
    rc, out = sp.finish(timeout=30.0)
    chk.check(rc == 0, f"T-005 bridge rc={rc}: {out[-400:]}")
    chk.check("ESC_BRIDGE_CLIENT connected=1" in out, "T-005 bridge: connect not logged")
    chk.check("ESC_BRIDGE_CLIENT connected=0" in out, "T-005 bridge: disconnect not logged")
    chk.check("ESC_BRIDGE_STOP port=" in out, "T-005 bridge: stop not logged")
    chk.check("ESC_BRIDGE_ERROR" not in out, "T-005 bridge: unexpected ESC_BRIDGE_ERROR")
    chk.check(extract_field(out, "esc_bridge") == "stopped",
              f"T-005 bridge: esc_bridge={extract_field(out, 'esc_bridge')}")
    chk.check(_num(out, "esc_bridge_starts") == 1 and _num(out, "esc_bridge_stops") == 1,
              f"T-005 bridge: starts={_num(out, 'esc_bridge_starts')} "
              f"stops={_num(out, 'esc_bridge_stops')}")
    chk.check((_num(out, "esc_bridge_clients") or 0) >= 1,
              "T-005 bridge: clients not counted")
    chk.check((_num(out, "esc_bridge_passthroughs") or 0) >= 2 and
              (_num(out, "esc_bridge_frames4way") or 0) >= 7,
              f"T-005 bridge: passthroughs={_num(out, 'esc_bridge_passthroughs')} "
              f"frames4way={_num(out, 'esc_bridge_frames4way')}")
    chk.check("ui_dropped=0" in out and "nan=0" in out, "T-005 bridge: ui_dropped/nan")

    # B) esc-config: редактор ESC — PWM 48→96, startup_power_min 21→22, сохранение.
    cfg = work / "t005_esc_cfg"
    cfg.mkdir(parents=True, exist_ok=True)
    esc_json = cfg / "settings_esc.json"
    r = run([app, "--headless", "--scenario", "esc-config", "--frames", "90",
             "--settings", str(cfg / "settings_ui.json"),
             "--esc-settings", str(esc_json)], cfg, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-005 config rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=esc-config" in out, "T-005 config: scenario log missing")
    chk.check("ESC_EDITOR_ROW9" in out and "ESC_EDITOR_OPEN" in out,
              "T-005 config: ESC editor open missing")
    chk.check("ESC_EDIT field=0 value=96 changed=1" in out,
              "T-005 config: PWM edit 96 missing")
    chk.check("ESC_EDIT field=1 value=22 changed=1" in out,
              "T-005 config: startup_power_min edit 22 missing")
    chk.check("ESC_SETTINGS_APPLY target=world" in out and "esc0_pwm=96" in out and
              "esc0_startup_min=22" in out,
              "T-005 config: world effective apply missing")
    chk.check("ESC_SETTINGS_SAVED" in out and "ok=1" in out and "saves=1" in out,
              "T-005 config: save log missing")
    chk.check(_num(out, "esc_settings_saves") == 1 and _num(out, "esc_settings_active") == 1,
              f"T-005 config: summary saves={_num(out, 'esc_settings_saves')} "
              f"active={_num(out, 'esc_settings_active')}")
    chk.check("ui_dropped=0" in out, "T-005 config: ui_dropped")
    chk.check(esc_json.is_file(), "T-005 config: settings_esc.json not created")
    if esc_json.is_file():
        try:
            data = json.loads(esc_json.read_text(encoding="utf-8"))
            d = data.get("defaults", {})
            chk.check(data.get("format_version") == 1 and data.get("layout_revision") == 208 and
                      data.get("firmware") == "bluejay",
                      "T-005 config: JSON header wrong")
            chk.check(d.get("pwm_khz_variant") == 96 and d.get("startup_power_min") == 22 and
                      d.get("startup_power_max") == 5 and d.get("braking_strength") == 255 and
                      len(d.get("startup_melody", [])) == 27,
                      f"T-005 config: JSON defaults pwm={d.get('pwm_khz_variant')} "
                      f"startup_min={d.get('startup_power_min')}")
        except (OSError, ValueError) as exc:
            chk.check(False, f"T-005 config: bad settings_esc.json: {exc}")
        # Перезапуск с тем же файлом: загружается и активен, файл не изменён.
        before = esc_json.read_bytes()
        r2 = run([app, "--headless", "--frames", "20",
                  "--settings", str(cfg / "settings_ui.json"),
                  "--esc-settings", str(esc_json)], cfg, timeout=120)
        chk.check(r2.returncode == 0, f"T-005 config reload rc={r2.returncode}")
        chk.check("ESC_SETTINGS loaded=1 corrupt=0 disabled=0 active=1" in r2.stdout,
                  "T-005 config reload: ESC settings not loaded")
        chk.check(_num(r2.stdout, "esc_settings_saves") == 0 and
                  esc_json.read_bytes() == before,
                  "T-005 config reload: settings_esc.json changed")

    # C) esc-reset: правка PWM → сброс к дефолтам Bluejay v0.21 (2 подтверждения);
    # dirty сохраняется на shutdown → файл с дефолтами 48/21.
    rs = work / "t005_esc_reset"
    rs.mkdir(parents=True, exist_ok=True)
    res_json = rs / "settings_esc.json"
    rr = run([app, "--headless", "--scenario", "esc-reset", "--frames", "85",
              "--settings", str(rs / "settings_ui.json"),
              "--esc-settings", str(res_json)], rs, timeout=120)
    rout = rr.stdout
    chk.check(rr.returncode == 0, f"T-005 reset rc={rr.returncode}: {rr.stderr.strip()}")
    chk.check("SCENARIO name=esc-reset" in rout, "T-005 reset: scenario log missing")
    chk.check("ESC_EDIT field=0 value=96 changed=1" in rout, "T-005 reset: edit before reset")
    chk.check("ESC_SETTINGS_RESET changed=1" in rout, "T-005 reset: reset log missing")
    chk.check(res_json.is_file(), "T-005 reset: shutdown save missing")
    if res_json.is_file():
        try:
            d = json.loads(res_json.read_text(encoding="utf-8")).get("defaults", {})
            chk.check(d.get("pwm_khz_variant") == 48 and d.get("startup_power_min") == 21,
                      f"T-005 reset: defaults not restored "
                      f"(pwm={d.get('pwm_khz_variant')} min={d.get('startup_power_min')})")
        except (OSError, ValueError) as exc:
            chk.check(False, f"T-005 reset: bad settings_esc.json: {exc}")

    # D) --no-save: правки в памяти работают, файл не создаётся, save → skipped.
    ns = work / "t005_esc_nosave"
    ns.mkdir(parents=True, exist_ok=True)
    rns = run([app, "--headless", "--scenario", "esc-config", "--frames", "90", "--no-save",
               "--settings", str(ns / "settings_ui.json")], ns, timeout=120)
    chk.check(rns.returncode == 0, f"T-005 no-save rc={rns.returncode}")
    chk.check("ESC_EDIT field=0 value=96 changed=1" in rns.stdout,
              "T-005 no-save: edit in memory missing")
    chk.check("ESC_SETTINGS loaded=0 corrupt=0 disabled=1 active=0" in rns.stdout,
              "T-005 no-save: ESC settings not disabled")
    chk.check(_num(rns.stdout, "esc_settings_saves") == 0 and
              "skipped=1" in rns.stdout,
              "T-005 no-save: save not skipped")
    chk.check(not (ns / "settings_esc.json").exists(),
              "T-005 no-save: settings_esc.json created")

    # E) Занятый порт: мост не стартует, ESC_BRIDGE_ERROR reason=port_busy.
    busy = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    busy.bind(("127.0.0.1", 0))
    busy.listen(1)
    bport = busy.getsockname()[1]
    try:
        rb = run([app, "--headless", "--scenario", "esc-bridge", "--frames", "65",
                  "--no-save", "--esc-bridge-port", str(bport)], sub, timeout=120)
    finally:
        busy.close()
    chk.check(rb.returncode == 0, f"T-005 busy rc={rb.returncode}")
    chk.check("ESC_BRIDGE_ERROR reason=port_busy" in rb.stdout,
              f"T-005 busy: port_busy missing ({rb.stdout[-300:]})")
    chk.check("ESC_BRIDGE_START" not in rb.stdout, "T-005 busy: bridge started on busy port")
    chk.check(extract_field(rb.stdout, "esc_bridge") == "error" and
              _num(rb.stdout, "esc_bridge_errors") == 1 and
              _num(rb.stdout, "esc_bridge_starts") == 0,
              f"T-005 busy: summary state={extract_field(rb.stdout, 'esc_bridge')} "
              f"errors={_num(rb.stdout, 'esc_bridge_errors')}")


def run_t255_audio_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-255: подэкран «Звук» (Система → Звук), settings_audio.json, перезапуск."""
    d = work / "t255_audio"
    if d.exists():
        shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True, exist_ok=True)
    settings = d / "settings_ui.json"
    gfx_file = d / "settings_graphics.json"
    audio_file = d / "settings_audio.json"

    r = run([app, "--headless", "--scenario", "audio-settings", "--frames", "135",
             "--width", "640", "--height", "360", "--settings", str(settings)],
            d, timeout=90)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-255 audio scenario rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=audio-settings frames=135" in out,
              "T-255: audio-settings scenario log missing")
    chk.check("AUDIO_OPEN screen=audio" in out, "T-255: audio screen open log missing")
    chk.check("AUDIO_EDIT field=0" in out, "T-255: enabled toggle edit missing")
    chk.check(out.count("AUDIO_EDIT field=1 dir=1") == 1,
              "T-255: disabled master RIGHT must be ignored (only enabled edit logged)")
    chk.check("AUDIO_CLOSE saved=" in out, "T-255: audio close/save log missing")
    chk.check("SETTINGS_SAVED" in out and "ok=1" in out, "T-255: settings save not ok")
    chk.check(audio_file.exists(), "T-255: settings_audio.json not created")
    aj = {}
    if audio_file.exists():
        try:
            aj = json.loads(audio_file.read_text(encoding="utf-8"))
        except Exception as exc:  # noqa: BLE001
            chk.check(False, f"T-255: settings_audio.json invalid: {exc}")
    aobj = aj.get("audio", {}) if isinstance(aj, dict) else {}
    chk.check(aj.get("$schema") == "urn:fuckpv:schema:settings_audio:v1" and
              aj.get("format_version") == 1,
              f"T-255: audio header wrong ({aj.get('format_version')})")
    for key, want in (("enabled", True), ("master", 75), ("motors", 65), ("props", 95),
                      ("wind", 65), ("beeps", 75), ("beep_profile", "blheli_s"),
                      ("quality", "low"), ("oversampling", "x2"), ("mute_unfocused", False)):
        chk.check(aobj.get(key) == want,
                  f"T-262/T-266: audio {key}={aobj.get(key)!r} (want {want!r})")
    chk.check("rotors" not in aobj,
              "T-262: settings_audio.json must not write legacy rotors key")
    ui_content = settings.read_text(encoding="utf-8") if settings.exists() else ""
    chk.check('"audio"' not in ui_content and '"master"' not in ui_content,
              "T-255: audio fields leaked into settings_ui.json")
    chk.check(gfx_file.exists(), "T-255: settings_graphics.json missing after audio save")
    chk.check("audio_saved" not in out and "AUDIO_SAVE_ERR" not in out,
              "T-255: audio save error reported")

    # Перезапуск с теми же файлами: settings_audio.json читается и применяется.
    r = run([app, "--headless", "--frames", "5", "--settings", str(settings)],
            d, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-255 audio reload rc={r.returncode}: {r.stderr.strip()}")
    chk.check("AUDIO_LOAD path=" in out and "loaded=1 corrupt=0" in out,
              "T-255: audio not loaded on restart")
    chk.check("audio_loaded=1" in out and "audio_corrupt=0" in out and
              "audio_enabled=1" in out and "audio_master=75" in out and
              "audio_motors=65" in out and "audio_props=95" in out and
              "audio_wind=65" in out and "audio_beeps=75" in out and
              "audio_profile=2" in out and "audio_quality=1" in out and
              "audio_oversampling=1" in out and "audio_os_factor=2" in out and
              "audio_mute=0" in out and "audio_rotors=" not in out,
              f"T-262/T-266: loaded audio summary wrong: {out.splitlines()[-1] if out else ''}")
    chk.check("oversampling=1 os_factor=2" in out,
              "T-266: loaded explicit x2 must be passed to audio init/apply")

    # Настройки звука не сбрасываются пресетом/сохранением графики.
    before_audio = audio_file.read_text(encoding="utf-8") if audio_file.exists() else ""
    r = run([app, "--headless", "--scenario", "gfx-presets", "--frames", "100",
             "--width", "640", "--height", "360", "--settings", str(settings)],
            d, timeout=90)
    chk.check(r.returncode == 0 and "SETTINGS_SAVED" in r.stdout,
              f"T-255 gfx preset run rc={r.returncode}: {r.stderr.strip()}")
    after_audio = audio_file.read_text(encoding="utf-8") if audio_file.exists() else ""
    chk.check(before_audio != "" and after_audio == before_audio,
              "T-255: graphics preset reset/changed settings_audio.json")

    # Битый settings_audio.json: дефолты в памяти, файл не перезаписывается.
    cd = work / "t255_audio_corrupt"
    if cd.exists():
        shutil.rmtree(cd, ignore_errors=True)
    cd.mkdir(parents=True, exist_ok=True)
    csettings = cd / "settings_ui.json"
    csettings.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
    caudio = cd / "settings_audio.json"
    broken = '{"format_version": 1, "audio": {"master": '
    caudio.write_text(broken, encoding="utf-8")
    r = run([app, "--headless", "--frames", "3", "--settings", str(csettings)],
            cd, timeout=60)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-255 corrupt audio rc={r.returncode}: {r.stderr.strip()}")
    chk.check("AUDIO_LOAD path=" in out and "corrupt=1" in out and
              "AUDIO_WARN_LOAD text=" in out,
              "T-255: corrupt audio warning missing")
    chk.check("audio_loaded=0" in out and "audio_corrupt=1" in out and
              "audio_master=70" in out,
              "T-255: corrupt audio did not fall back to defaults")
    chk.check(caudio.read_text(encoding="utf-8") == broken,
              "T-255: corrupt settings_audio.json was overwritten")

    # --no-save: звук работает в памяти, settings_audio.json не создаётся.
    nd = work / "t255_audio_nosave"
    if nd.exists():
        shutil.rmtree(nd, ignore_errors=True)
    nd.mkdir(parents=True, exist_ok=True)
    nsettings = nd / "settings_ui.json"
    r = run([app, "--headless", "--scenario", "audio-settings", "--frames", "135",
             "--width", "640", "--height", "360", "--no-save", "--settings", str(nsettings)],
            nd, timeout=90)
    chk.check(r.returncode == 0, f"T-255 no-save audio rc={r.returncode}: {r.stderr.strip()}")
    chk.check(not (nd / "settings_audio.json").exists() and not nsettings.exists(),
              "T-255: --no-save wrote audio/settings files")


def run_t258_audio_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-258: звук desktop-интеграции в headless (null-sink): стартовые писки,
    ARM/телеметрия, дескриптор пресетов 3"/5"/7", применение настроек, --no-audio."""
    d = work / "t258_audio"
    if d.exists():
        shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True, exist_ok=True)
    preset3 = str(Path(args.presets_dir) / "drone_3_cinewhoop.json")
    preset5 = str(Path(args.presets_dir) / "drone_5_freestyle.json")
    preset7 = str(Path(args.presets_dir) / "drone_7_longrange.json")

    # 1) Старт полёта 5": STARTUP (АКБ) -> ARM, телеметрия/блоки, без потерь.
    r = run([app, "--headless", "--start-flight", "--frames", "130",
             "--width", "640", "--height", "360", "--no-save",
             "--level", str(args.level), "--preset", preset5], d, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-258 start-flight 5\" rc={r.returncode}: {r.stderr.strip()}")
    chk.check("AUDIO_INIT ok=1 profile=255 block_frames=256 master_gain=0.70" in out,
              "T-258: AUDIO_INIT defaults (Auto->256/master 0.70) missing")
    chk.check("AUDIO_DEVICE state=null headless=1" in out,
              "T-258: headless AUDIO_DEVICE null missing")
    chk.check("AUDIO_DESC prop_dia=0.12954 prop_pitch=0.11684 blades=3 pole_pairs=7 "
              "pwm_khz=24 beep_fw=2 beep_strength=40 beep_source=0 startup=1 beacon=1 "
              "motor_gain=0.7000 prop_gain=1.0000 wind_coeff=0.00066667" in out,
              "T-258/T-262: 5\" AUDIO_DESC mapping wrong")
    chk.check("AUDIO_MUTE muted=1 reason=menu" in out and
              "AUDIO_MUTE muted=0 reason=active" in out,
              "T-258: menu->flight mute transitions missing")
    chk.check("AUDIO_EVENT type=startup" in out and "AUDIO_EVENT type=arm" in out,
              "T-258: startup/arm audio events missing")
    chk.check("AUDIO_EVENT type=startup" in out and "source=esc kind=startup_melody" in out and
              "AUDIO_EVENT type=arm" in out and "source=esc kind=f2_short" in out and
              "AUDIO_EVENT type=disarm" in out and "source=esc kind=f1_short" in out,
              "T-006: real ESC events (startup/f1/f2) with source/kind missing")
    chk.check("AUDIO_BEEPER reason=gyro_calibrated freq=2700" in out and "source=bf" in out,
              "T-006: real BF beeper line with reason/freq/source missing")
    startup_pos = out.find("AUDIO_EVENT type=startup")
    arm_pos = out.find("AUDIO_EVENT type=arm")
    chk.check(0 <= startup_pos < arm_pos, "T-258: startup event must precede ARM")
    chk.check(extract_field(out, "audio_device") == "null" and
              extract_field(out, "audio_synth") == "1" and
              (_num(out, "audio_startups") or 0) == 1 and
              (_num(out, "audio_events") or 0) >= 2 and
              (_num(out, "audio_blocks") or 0) > 0 and
              (_num(out, "audio_telemetry") or 0) > 0 and
              _num(out, "audio_dropped_events") == 0 and
              (extract_float(out, "audio_peak") or 0.0) > 0.0,
              f"T-258: audio summary wrong: device={extract_field(out, 'audio_device')} "
              f"blocks={extract_field(out, 'audio_blocks')} "
              f"events={extract_field(out, 'audio_events')} "
              f"telemetry={extract_field(out, 'audio_telemetry')} "
              f"peak={extract_field(out, 'audio_peak')}")
    chk.check("AUDIO_SHUTDOWN" in out, "T-258: AUDIO_SHUTDOWN missing")

    # T-006: двойной прогон — линия реальных событий BF/ESC детерминирована.
    r_det = run([app, "--headless", "--start-flight", "--frames", "130",
                 "--width", "640", "--height", "360", "--no-save",
                 "--level", str(args.level), "--preset", preset5], d, timeout=120)
    def _audio_event_lines(text):
        return [ln.strip() for ln in text.splitlines()
                if "mt_app: AUDIO_EVENT" in ln or "mt_app: AUDIO_BEEPER" in ln]
    lines1 = _audio_event_lines(out)
    lines2 = _audio_event_lines(r_det.stdout)
    chk.check(r_det.returncode == 0 and len(lines1) >= 4 and lines1 == lines2,
              f"T-006: real audio events not deterministic on double run "
              f"({len(lines1)} vs {len(lines2)})")

    # 2) Пресеты 3"/7": дескриптор prop_dia/prop_pitch и стартовые писки.
    r3 = run([app, "--headless", "--start-flight", "--frames", "100",
              "--width", "640", "--height", "360", "--no-save",
              "--level", str(args.level), "--preset", preset3], d, timeout=120)
    chk.check(r3.returncode == 0, f"T-258 3\" rc={r3.returncode}: {r3.stderr.strip()}")
    chk.check("AUDIO_DESC prop_dia=0.07600 prop_pitch=0.07620 blades=3 pole_pairs=6" in r3.stdout,
              "T-258: 3\" cinewhoop AUDIO_DESC wrong")
    chk.check("AUDIO_EVENT type=startup" in r3.stdout,
              "T-258: 3\" startup event missing")
    r7 = run([app, "--headless", "--start-flight", "--frames", "100",
              "--width", "640", "--height", "360", "--no-save",
              "--level", str(args.level), "--preset", preset7], d, timeout=120)
    chk.check(r7.returncode == 0, f"T-258 7\" rc={r7.returncode}: {r7.stderr.strip()}")
    chk.check("AUDIO_DESC prop_dia=0.17780 prop_pitch=0.10160 blades=3 pole_pairs=7" in r7.stdout,
              "T-258: 7\" longrange AUDIO_DESC wrong (preset 7x4x3 pitch 0.1016)")
    chk.check("AUDIO_EVENT type=startup" in r7.stdout,
              "T-258: 7\" startup event missing")

    # 3) Изменения настроек из UI (T-255 scenario): AUDIO_APPLY/новый AUDIO_DESC.
    ad = d / "settings"
    ad.mkdir(parents=True, exist_ok=True)
    sfile = ad / "settings_ui.json"
    rs = run([app, "--headless", "--scenario", "audio-settings", "--frames", "135",
              "--width", "640", "--height", "360", "--no-save",
              "--settings", str(sfile)], ad, timeout=120)
    chk.check(rs.returncode == 0, f"T-258 audio-settings rc={rs.returncode}: {rs.stderr.strip()}")
    chk.check("AUDIO_APPLY enabled=" in rs.stdout and
              "motors=65" in rs.stdout and "props=95" in rs.stdout and
              "quality=1" in rs.stdout and "oversampling=1" in rs.stdout and
              "mute_unfocused=0" in rs.stdout and "profile=0" in rs.stdout and
              "os_factor=2" in rs.stdout and
              "motor_gain=0.6500" in rs.stdout and "prop_gain=0.9500" in rs.stdout,
              "T-258/T-262/T-266: AUDIO_APPLY motors/props/quality Low/x2/mute off missing")
    chk.check("AUDIO_DESC" in rs.stdout and "beep_fw=1" in rs.stdout and
              "motor_gain=0.6500" in rs.stdout and "prop_gain=0.9500" in rs.stdout and
              "beep_source=0" in rs.stdout and "wind_coeff=0.00072222" in rs.stdout and
              "oversampling=1 os_factor=2" in rs.stdout,
              "T-258/T-262/T-266: UI settings did not rebuild desc with x2 oversampling")
    chk.check(not (ad / "settings_audio.json").exists(),
              "T-258: --no-save created settings_audio.json")

    # 4) --no-audio: звук полностью отключён, сценарий не ломается.
    rn = run([app, "--headless", "--start-flight", "--frames", "80", "--no-audio",
              "--width", "640", "--height", "360", "--no-save",
              "--level", str(args.level), "--preset", preset5], d, timeout=120)
    outn = rn.stdout
    chk.check(rn.returncode == 0, f"T-258 --no-audio rc={rn.returncode}: {rn.stderr.strip()}")
    chk.check("AUDIO_INIT ok=0 reason=no-audio" in outn and
              extract_field(outn, "audio_device") == "off" and
              extract_field(outn, "audio_synth") == "0",
              "T-258: --no-audio not reflected in init/summary")
    chk.check("AUDIO_EVENT" not in outn and "AUDIO_IMPACT" not in outn and
              "AUDIO_BEEPER" not in outn and "AUDIO_DESC" not in outn,
              "T-258: --no-audio emitted audio events/desc")

    # 5) T-262: миграция старого settings_audio.json с ключом rotors ->
    #    motors+props=85; старый файл не перезаписывается без правки.
    md = work / "t262_audio_legacy"
    if md.exists():
        shutil.rmtree(md, ignore_errors=True)
    md.mkdir(parents=True, exist_ok=True)
    msettings = md / "settings_ui.json"
    msettings.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
    mf = md / "settings_audio.json"
    legacy = ('{"format_version": 1, "audio": {"enabled": true, "master": 70, '
              '"rotors": 85, "wind": 60, "beeps": 80, "beep_profile": "bluejay", '
              '"quality": "auto", "mute_unfocused": true}}\n')
    mf.write_text(legacy, encoding="utf-8")
    rl = run([app, "--headless", "--frames", "5", "--settings", str(msettings)],
             md, timeout=60)
    chk.check(rl.returncode == 0, f"T-262 legacy rotors rc={rl.returncode}: {rl.stderr.strip()}")
    chk.check("loaded=1 corrupt=0" in rl.stdout and
              "audio_motors=85" in rl.stdout and "audio_props=85" in rl.stdout and
              "audio_oversampling=0" in rl.stdout and "audio_os_factor=0" in rl.stdout and
              "motor_gain=0.8500" in rl.stdout and "prop_gain=0.8500" in rl.stdout,
              "T-262/T-266: legacy rotors must map to motors/props (85%) and Auto OS")
    chk.check(mf.read_text(encoding="utf-8") == legacy,
              "T-262: legacy settings_audio.json overwritten without edit")

    # 6) T-262: новые ключи motors/props раздельно + quality High + beeps=0 ->
    #    profile HIGH, x8 (на старте AUDIO_INIT profile=2), писки выключены.
    nd = work / "t262_audio_new"
    if nd.exists():
        shutil.rmtree(nd, ignore_errors=True)
    nd.mkdir(parents=True, exist_ok=True)
    nsettings = nd / "settings_ui.json"
    nsettings.write_text('{"format_version": 1, "lang": "ru"}\n', encoding="utf-8")
    (nd / "settings_audio.json").write_text(
        '{"format_version": 1, "audio": {"enabled": true, "master": 50, '
        '"motors": 40, "props": 80, "wind": 30, "beeps": 0, '
        '"beep_profile": "blheli_s", "quality": "high", "mute_unfocused": true}}\n',
        encoding="utf-8")
    rn2 = run([app, "--headless", "--frames", "5", "--settings", str(nsettings)],
              nd, timeout=60)
    outn2 = rn2.stdout
    chk.check(rn2.returncode == 0, f"T-262 new settings rc={rn2.returncode}: {rn2.stderr.strip()}")
    chk.check("AUDIO_INIT ok=1 profile=2 block_frames=256 master_gain=0.50" in outn2 and
              "oversampling=0 os_factor=0" in outn2,
              "T-262/T-266: quality High must init profile=2/256/master 0.50 with Auto OS")
    chk.check("audio_motors=40" in outn2 and "audio_props=80" in outn2 and
              "audio_quality=3" in outn2 and "audio_beeps=0" in outn2 and
              "audio_oversampling=0" in outn2 and "audio_os_factor=0" in outn2,
              "T-262/T-266: new motors/props/quality/beeps/OS not in summary")
    chk.check("AUDIO_DESC" in outn2 and
              "motor_gain=0.4000" in outn2 and "prop_gain=0.8000" in outn2 and
              "beep_fw=0 beep_strength=1 beep_source=0 startup=0 beacon=0" in outn2 and
              "oversampling=0 os_factor=0" in outn2,
              "T-262/T-266: motors/props/beeps=0/Auto OS mapping to desc wrong")


def run_t219_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-219: drone-control сценарий (read/apply/dirty confirm/exit confirm),
    снимок/active_drone_id и восстановление активного дрона при рестарте."""
    d = work / "t219"
    d.mkdir(parents=True, exist_ok=True)
    settings = d / "settings_ui.json"
    if settings.exists():
        settings.unlink()
    appdir = Path(app).resolve().parent
    nvm = appdir / "betaflight_eeprom.bin"
    nvm_bak = nvm.read_bytes() if nvm.exists() else None
    preset5 = str(Path(args.presets_dir) / "drone_5_freestyle.json")
    try:
        r = run([app, "--headless", "--scenario", "drone-control", "--frames", "210",
                 "--width", "640", "--height", "360", "--level", args.level,
                 "--preset", preset5, "--settings", str(settings)], work, timeout=120)
        out = r.stdout
        chk.check(r.returncode == 0, f"T-219 drone-control rc={r.returncode}: {r.stderr.strip()}")
        chk.check("SCENARIO name=drone-control" in out, "T-219: scenario log missing")
        chk.check("DRONE_CONTROL_READ reason=screen_open" in out and
                  "DRONE_CONTROL_EDIT field=1" in out, "T-219: UI edit/open logs missing")
        chk.check("DRONE_CONTROL_COMMIT rc=0" in out and
                  "DRONE_CONTROL_SNAPSHOT tag=commit" in out,
                  "T-219: commit/snapshot log missing")
        chk.check("DRONE_CONTROL_RESET_DRAFT" in out, "T-219: reset draft log missing")
        chk.check("DRONE_CONTROL_CONFIRM_OPEN kind=1" in out and
                  "DRONE_CONTROL_DISCARD reason=confirm" in out,
                  "T-219: dirty drone-switch confirm missing")
        chk.check(any("DRONE_CONTROL_APPLY reason=scene drone=drone_3_cinewhoop" in ln and
                      "rc=0" in ln for ln in out.splitlines()),
                  "T-219: switch to drone_3_cinewhoop failed")
        chk.check("DRONE_CONTROL_EDIT field=0" in out and
                  "DRONE_CONTROL_CONFIRM_OPEN kind=2" in out and
                  "DRONE_CONTROL_DISCARD reason=confirm" in out,
                  "T-219: dirty exit confirm missing")
        sjson = settings.read_text(encoding="utf-8") if settings.is_file() else ""
        chk.check('"active_drone_id": "drone_3_cinewhoop"' in sjson,
                  "T-219: active_drone_id not saved")
        chk.check(nvm.is_file() and nvm.read_bytes()[:4] == b"MTBF",
                  "T-219: EEPROM not written")
        chk.check((appdir / "control" / "drone_5_freestyle.json").is_file(),
                  "T-219: control snapshot not written")

        # Рестарт: восстановление активного дрона по active_drone_id (без --preset).
        r2 = run([app, "--headless", "--frames", "5", "--level", args.level,
                  "--settings", str(settings)], work, timeout=60)
        out2 = r2.stdout
        chk.check(r2.returncode == 0, f"T-219 restart rc={r2.returncode}: {r2.stderr.strip()}")
        chk.check("DRONE_CONTROL_RESTORE active=drone_3_cinewhoop preset=0 rc=0" in out2,
                  "T-219: active drone not restored at startup")
    finally:
        for p in (nvm, Path(str(nvm) + ".tmp")):
            try:
                if p.exists():
                    p.unlink()
            except OSError:
                pass
        if nvm_bak is not None:
            try:
                nvm.write_bytes(nvm_bak)
            except OSError:
                pass


def run_t206_e2e(chk: Checker, app: str, args: argparse.Namespace, work: Path) -> None:
    """T-206: динамический выбор пресета (racing) и 3-го уровня со скроллом,
    локализация уровней RU/EN, пропуск битого пресета без падения."""
    # 1) Выбор 4-го динамического пресета (drone_5_racing) и старт полёта с ним.
    r = run([app, "--headless", "--scenario", "t206-presets", "--frames", "120",
             "--width", "1280", "--height", "720", "--no-save"], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0, f"T-206 presets rc={r.returncode}: {r.stderr.strip()}")
    chk.check("SCENARIO name=t206-presets" in out,
              "T-206 presets: scenario log missing")
    chk.check("PRESETS dir=" in out and "count=6 skipped=0" in out,
              "T-206 presets: dynamic 6 presets not scanned")
    chk.check("PRESET_META index=3 id=drone_5_racing" in out and
              "PRESET_META index=4 id=drone_7_racing" in out and
              "PRESET_META index=5 id=drone_tinywhoop_75" in out,
              "T-206 presets: racing/tinywhoop presets not in dynamic list")
    chk.check("SCREEN from=main to=levels" in out and
              "SCREEN from=levels to=flight" in out,
              "T-206 presets: UI navigation failed")
    chk.check("drone_5_racing.json" in out and
              "FLIGHT_START" in out and
              extract_field(out, "level") is not None,
              "T-206 presets: selected racing preset not loaded for flight")
    chk.check(extract_field(out, "ui_preset") == "3",
              f"T-206 presets: ui_preset={extract_field(out, 'ui_preset')} (want 3)")
    chk.check(extract_field(out, "vtx_preset_dbm") == "23.0",
              f"T-206 presets: racing VTX={extract_field(out, 'vtx_preset_dbm')} (want 23.0)")

    # 2) Временный data-dir: 3 уровня (третий — extra), битый пресет в presets/.
    data = work / "t206_data"
    if data.exists():
        shutil.rmtree(data)
    lv_src_root = Path(args.level).resolve().parents[1]
    preset_src = Path(args.presets_dir).resolve()
    repo_root = preset_src.parent
    (data / "levels").mkdir(parents=True, exist_ok=True)
    (data / "presets").mkdir(parents=True, exist_ok=True)
    ui_assets_src = repo_root / "assets" / "ui"
    if ui_assets_src.is_dir():
        shutil.copytree(ui_assets_src, data / "assets" / "ui", dirs_exist_ok=True)
    for name in ("race_ring", "bando"):
        src = lv_src_root / name
        dst = data / "levels" / name
        dst.mkdir(parents=True, exist_ok=True)
        for fn in ("level.json", "level.yaml", "level.i18n.json", f"{name}.mtlvl"):
            if (src / fn).is_file():
                shutil.copyfile(src / fn, dst / fn)
    # Третий уровень: геометрия bando под своим id/метаданными и RU/EN sidecar.
    extra = data / "levels" / "extra"
    extra.mkdir(parents=True, exist_ok=True)
    bando_dir = lv_src_root / "bando"
    shutil.copyfile(bando_dir / "bando.mtlvl", extra / "extra.mtlvl")
    doc = json.loads((bando_dir / "level.json").read_text(encoding="utf-8-sig"))
    doc.setdefault("meta", {})
    doc["meta"]["id"] = "extra"
    doc["meta"]["name"] = "Extra Level"
    doc["meta"]["description"] = "Extra legacy description"
    doc["meta"]["difficulty"] = 4
    (extra / "level.json").write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n",
                                      encoding="utf-8")
    (extra / "level.i18n.json").write_text(
        json.dumps({
            "format_version": "1.0",
            "name_ru": "Доп. уровень",
            "name_en": "Extra Level",
            "description_ru": "Описание доп. уровня",
            "description_en": "Extra level description",
        }, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    for p in preset_src.glob("*.json"):
        shutil.copyfile(p, data / "presets" / p.name)
    (data / "presets" / "drone_bad.json").write_text("{not json\n", encoding="utf-8")

    r2 = run([app, "--headless", "--data-dir", str(data), "--scenario", "t206-levels",
              "--frames", "120", "--width", "1280", "--height", "720", "--no-save"],
             work, timeout=180)
    out2 = r2.stdout
    chk.check(r2.returncode == 0, f"T-206 levels rc={r2.returncode}: {r2.stderr.strip()}")
    chk.check("SCENARIO name=t206-levels" in out2,
              "T-206 levels: scenario log missing")
    chk.check("PRESETS dir=" in out2 and "count=6 skipped=1" in out2 and
              "PRESETS_WARN" in out2 and "drone_bad.json" in out2,
              "T-206 levels: invalid preset not skipped with warning")
    chk.check("LEVELS dir=" in out2 and "count=3 skipped=0" in out2,
              "T-206 levels: 3 levels not scanned from data-dir")
    chk.check("LEVEL_META index=2 id=extra" in out2 and
              "LEVEL_I18N index=2 id=extra" in out2 and
              "name_ru=Доп. уровень" in out2 and
              "desc_en=Extra level description" in out2,
              "T-206 levels: third level localization metadata missing")
    chk.check("SCREEN from=main to=levels" in out2 and
              "SCREEN from=levels to=flight" in out2,
              "T-206 levels: UI navigation failed")
    chk.check("extra.mtlvl" in out2 and "FLIGHT_START" in out2 and
              "spawn_y=0.0850" in out2,
              "T-206 levels: 3rd level behind scroll not selected/started")
    chk.check(extract_field(out2, "ui_preset") == "1",
              f"T-206 levels: ui_preset={extract_field(out2, 'ui_preset')} (want 1)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=("headless", "gl", "e2e"), default="headless")
    ap.add_argument("--app", required=True)
    ap.add_argument("--level", required=True)
    ap.add_argument("--level-bando", required=True)
    ap.add_argument("--presets-dir", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--fc-backend", choices=("betaflight",), default="betaflight")
    args = ap.parse_args()
    chk = Checker()
    work = Path(args.workdir)
    if args.mode == "headless":
        return run_headless(chk, args, work)
    if args.mode == "e2e":
        return run_e2e(chk, args, work)
    return run_gl(chk, args, work)


if __name__ == "__main__":
    sys.exit(main())

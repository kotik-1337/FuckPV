#!/usr/bin/env python3
"""test_flight_replay_e2e.py — T-200: e2e replay ручного BF-лога в cleanroom.

Проверяет: парсинг BF CSV/meta, подачу RC AETR по времени, маркировку replay
(CSV/meta), совпадение длительности/строк/событий, несовместимый preset/level,
явные --preset/--level, неизменность BF-логов, повторный запуск. Только stdlib.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import shutil
import subprocess
import sys
from pathlib import Path

COLS = ["t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
        "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3",
        "vbat", "ibat", "cell_v_min", "soc"]


class Checker:
    def __init__(self):
        self.checks = 0
        self.failures: list[str] = []

    def check(self, cond, msg: str) -> None:
        self.checks += 1
        if not cond:
            self.failures.append(msg)
            print(f"FAIL: {msg}", file=sys.stderr)


def run(cmd: list[str], cwd: Path, timeout: int = 240) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, encoding="utf-8",
                              errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        return subprocess.CompletedProcess(cmd, 124, exc.stdout or "", exc.stderr or "timeout")


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def parse_csv(path: Path):
    comments: dict[str, str] = {}
    events: list[str] = []
    rows = []
    header: list[str] = []
    for line in path.read_text(encoding="utf-8").splitlines():
        s = line.strip()
        if not s:
            continue
        if s.startswith("#"):
            body = s[1:].strip()
            if body.startswith("event="):
                events.append(body[6:])
            elif "=" in body:
                k, v = body.split("=", 1)
                comments.setdefault(k.strip(), v.strip())
            continue
        if not header:
            header = [c.strip() for c in s.split(",")]
            continue
        parts = s.split(",")
        if len(parts) != len(header):
            continue
        rows.append(dict(zip(header, parts)))
    return comments, header, rows, events


def make_bf_session(root: Path, session: str, duration_ms: int = 3200,
                    preset: str = "C:/Users/test/FuckPV/output/build/win/betaflight/presets/drone_5_racing.json",
                    level: str = "C:/Users/test/FuckPV/output/build/win/betaflight/levels/bando/bando.mtlvl",
                    end_reason: str = "exit_flight", seed: str = "0x000000000000002a",
                    init_soc: float = 1.000, init_vbat: float = 25.19,
                    init_ibat: float = 0.30, init_cell: float = 4.198,
                    high_throttle: bool = False,
                    interim_disarm: tuple[int, int] | None = None) -> Path:
    d = root / session
    d.mkdir(parents=True, exist_ok=True)
    rows = []
    events_extra: list[tuple[int, str]] = []
    if interim_disarm is not None:
        a, b = interim_disarm
        respawn_t = a + max(1, (b - a) // 2)
        events_extra.append((a, "crash count=1"))
        events_extra.append((respawn_t, "respawn count=1"))
        events_extra.append((b, "rearm"))
    for t in range(duration_ms + 1):
        if high_throttle:
            thr = 2000 if t >= 100 else 1000
        elif t < 100:
            thr = 1000
        elif t < 2400:
            thr = 1242
        else:
            thr = 1242 + ((t - 2400) // 20)
        thr = max(1000, min(2000, thr))
        roll = 1500 + int(round(120 * math.sin(t / 180.0)))
        pitch = 1500 + int(round(80 * math.cos(t / 230.0)))
        yaw = 1500 + int(round(60 * math.sin(t / 310.0)))
        armed = 1
        status = "0x00000015"
        if interim_disarm is not None and a <= t < b:
            armed = 0
            # T-212: новые BF-логи пишут disarmed 0x10 и overflow 0x90 (бит 0x80),
            # не требуя legacy 0x15/0x95.
            status = "0x00000090" if t == a + 1 else "0x00000010"
        rows.append(
            f"{t},2026-01-01T00:00:00.000Z,{t},{roll},{pitch},{thr},{yaw},"
            f"0.00000,0.00000,0.00000,{armed},{status},"
            f"0.100,0.100,0.100,0.100,143,143,143,143,"
            f"{init_vbat:.2f},{init_ibat:.2f},{init_cell:.3f},{init_soc:.3f}\n")
    header = ",".join(COLS)
    lines = [
        "# format_version=1", "# kind=flight_log_csv", "# backend=betaflight",
        f"# preset={preset}", f"# level={level}", f"# seed={seed}",
        "# sample_rate_hz=1000", "# tick_rate_hz=8000",
        f"# columns={header}", "# event=start segment=1", header,
    ]
    ev_by_t: dict[int, list[str]] = {}
    for et, ev in events_extra:
        ev_by_t.setdefault(et, []).append(ev)
    for t, row in enumerate(rows):
        for ev in ev_by_t.get(t, []):
            lines.append(f"# event={ev}")
        lines.append(row.rstrip("\n"))
    lines += ["# event=pause", f"# event=end reason={end_reason} rows={len(rows)}"]
    text = "\n".join(lines) + "\n"
    (d / "flight.csv").write_text(text, encoding="utf-8")
    meta = {
        "format_version": 1,
        "kind": "flight_log_csv",
        "autotest": False,
        "session_local": session,
        "sample_rate_hz": 1000,
        "tick_rate_hz": 8000,
        "duration_ms": duration_ms,
        "end_reason": end_reason,
        "backend": "betaflight",
        "preset": preset,
        "level": level,
        "seed": seed,
        "git_commit": "deadbeef1234",
        "rows_total": len(rows),
        "closed": True,
    }
    (d / "meta.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2) + "\n",
                                 encoding="utf-8")
    return d


def make_bf_session_multi(root: Path, session: str,
                          durations: tuple[int, ...] = (3100, 3000),
                          end_reasons: tuple[str, ...] = ("restart", "exit_flight"),
                          preset: str = "C:/Users/test/FuckPV/output/build/win/betaflight/presets/drone_7_racing.json",
                          level: str = "C:/Users/test/FuckPV/output/build/win/betaflight/levels/bando/bando.mtlvl",
                          seed: str = "0x0000000000000001") -> Path:
    """T-212: синтетическая multi-segment BF-сессия (flight.csv + flight_2.csv)."""
    d = root / session
    d.mkdir(parents=True, exist_ok=True)
    header = ",".join(COLS)
    seg_infos = []
    for seg_idx, (duration_ms, end_reason) in enumerate(
            zip(durations, end_reasons), 1):
        rows = []
        for t in range(duration_ms + 1):
            if seg_idx == 1:
                thr = 1000 if t < 100 else (1242 if t < 2400 else
                                            1242 + ((t - 2400) // 20))
                roll = 1500 + int(round(120 * math.sin(t / 180.0)))
                pitch = 1500 + int(round(80 * math.cos(t / 230.0)))
                yaw = 1500 + int(round(60 * math.sin(t / 310.0)))
            else:
                thr = 1010 + ((t // 50) % 200)
                roll = 1500 + int(round(90 * math.sin(t / 140.0 + 1.0)))
                pitch = 1500 + int(round(70 * math.cos(t / 190.0 + 0.5)))
                yaw = 1500 + int(round(50 * math.sin(t / 260.0 + 0.3)))
            thr = max(1000, min(2000, thr))
            rows.append(
                f"{t},2026-01-01T00:00:00.000Z,{t},{roll},{pitch},{thr},{yaw},"
                f"0.00000,0.00000,0.00000,1,0x00000015,"
                f"0.100,0.100,0.100,0.100,143,143,143,143,"
                f"25.19,0.30,4.198,1.000\n")
        lines = [
            "# format_version=1", "# kind=flight_log_csv", "# backend=betaflight",
            f"# preset={preset}", f"# level={level}", f"# seed={seed}",
            "# sample_rate_hz=1000", "# tick_rate_hz=8000",
            f"# columns={header}", f"# event=start segment={seg_idx}", header,
        ]
        lines += [r.rstrip("\n") for r in rows]
        lines += ["# event=pause",
                  f"# event=end reason={end_reason} rows={len(rows)}"]
        text = "\n".join(lines) + "\n"
        fname = "flight.csv" if seg_idx == 1 else f"flight_{seg_idx}.csv"
        (d / fname).write_text(text, encoding="utf-8")
        seg_infos.append({"file": fname, "rows": len(rows),
                          "duration_ms": duration_ms, "end_reason": end_reason})
    meta = {
        "format_version": 1,
        "kind": "flight_log_csv",
        "autotest": False,
        "session_local": session,
        "sample_rate_hz": 1000,
        "tick_rate_hz": 8000,
        "duration_ms": durations[-1],
        "end_reason": end_reasons[-1],
        "backend": "betaflight",
        "preset": preset,
        "level": level,
        "seed": seed,
        "git_commit": "deadbeef1234",
        "rows_total": sum(s["rows"] for s in seg_infos),
        "segments": len(seg_infos),
        "closed": True,
    }
    (d / "meta.json").write_text(json.dumps(meta, ensure_ascii=False, indent=2) + "\n",
                                 encoding="utf-8")
    return d


def find_sessions(out_root: Path) -> list[Path]:
    if not out_root.is_dir():
        return []
    return sorted(p for p in out_root.iterdir() if p.is_dir() and (p / "meta.json").is_file())


def check_replay_log(chk: Checker, sess: Path, src: Path, src_sha: str, src_meta_sha: str,
                     backend: str, autotest: bool = False, expire_dur: int = 3200,
                     expire_end: str = "exit_flight") -> tuple[dict, list, list]:
    meta_path = sess / "meta.json"
    csv_path = sess / "flight.csv"
    chk.check(csv_path.is_file(), f"{sess}: flight.csv missing")
    if not csv_path.is_file():
        return {}, [], []
    comments, header, rows, events = parse_csv(csv_path)
    meta = json.loads(meta_path.read_text(encoding="utf-8"))
    chk.check(header == COLS, f"{sess}: columns")
    chk.check(comments.get("replay") == "true", f"{sess}: CSV replay=true")
    chk.check(comments.get("replay_of", "").replace("\\", "/") ==
              str(src.resolve()).replace("\\", "/"), f"{sess}: CSV replay_of")
    chk.check(comments.get("replay_source_sha256") == src_sha, f"{sess}: CSV source sha")
    chk.check(comments.get("replay_source_meta_sha256") == src_meta_sha,
              f"{sess}: CSV source meta sha")
    chk.check(comments.get("replay_session") == src.name, f"{sess}: CSV replay_session")
    chk.check(comments.get("replay_backend") == "betaflight", f"{sess}: CSV replay_backend")
    chk.check(comments.get("replay_source_git_commit") == "deadbeef1234",
              f"{sess}: CSV replay source commit")
    chk.check(comments.get("replay_end_reason") == expire_end, f"{sess}: CSV replay_end_reason")
    if autotest:
        chk.check(comments.get("autotest") == "1", f"{sess}: CSV autotest=1")
        chk.check(meta.get("autotest") is True, f"{sess}: meta autotest=true")
    else:
        chk.check("autotest" not in comments, f"{sess}: CSV autotest marker unexpectedly present")
        chk.check(meta.get("autotest") is False, f"{sess}: meta autotest=false")
    chk.check(meta.get("replay") is True, f"{sess}: meta replay=true")
    chk.check(meta.get("closed") is True, f"{sess}: meta closed=true")
    chk.check(meta.get("backend") == backend, f"{sess}: meta backend")
    chk.check(meta.get("replay_of", "").replace("\\", "/") ==
              str(src.resolve()).replace("\\", "/"), f"{sess}: meta replay_of")
    chk.check(meta.get("replay_source_sha256") == src_sha, f"{sess}: meta source sha")
    chk.check(meta.get("replay_source_meta_sha256") == src_meta_sha,
              f"{sess}: meta source meta sha")
    chk.check(meta.get("replay_session") == src.name, f"{sess}: meta replay_session")
    chk.check(meta.get("replay_backend") == "betaflight", f"{sess}: meta replay_backend")
    chk.check(meta.get("replay_source_git_commit") == "deadbeef1234",
              f"{sess}: meta replay source commit")
    chk.check(meta.get("replay_end_reason") == expire_end, f"{sess}: meta replay_end_reason")
    chk.check(meta.get("replay_duration_ms") == expire_dur, f"{sess}: meta replay_duration_ms")
    chk.check(meta.get("duration_ms") == expire_dur,
              f"{sess}: meta duration_ms={meta.get('duration_ms')} want {expire_dur}")
    chk.check(meta.get("rows_total") == expire_dur + 1,
              f"{sess}: meta rows_total={meta.get('rows_total')} want {expire_dur + 1}")
    chk.check(len(rows) == expire_dur + 1, f"{sess}: CSV rows={len(rows)} want {expire_dur + 1}")
    chk.check(meta.get("end_reason") == expire_end,
              f"{sess}: meta end_reason={meta.get('end_reason')} want {expire_end}")
    chk.check(meta.get("segments") == 1, f"{sess}: meta segments")
    chk.check(meta.get("limit_reached") is False, f"{sess}: meta limit_reached")
    chk.check("pause" in events, f"{sess}: pause event mirrored")
    # RC/тайминг совпадают с источником построчно.
    s_comments, s_header, s_rows, _ = parse_csv(src / "flight.csv")
    chk.check(len(rows) == len(s_rows), f"{sess}: rows vs source")
    mismatch = 0
    first = None
    for i, (a, b) in enumerate(zip(s_rows, rows)):
        for c in ("t_ms", "rc_a", "rc_e", "rc_t", "rc_r"):
            if a[c] != b[c]:
                mismatch += 1
                first = first or (i, c, a[c], b[c])
                break
        for c in ("roll", "pitch", "yaw"):
            v = float(b[c])
            if not math.isfinite(v) or abs(v) > 200.0:
                chk.check(False, f"{sess}: bad {c} at row {i}: {b[c]}")
                break
    chk.check(mismatch == 0, f"{sess}: RC/t_ms mismatch={mismatch} first={first}")
    # T-207: начальное состояние АКБ CR совпадает с первой строкой BF-лога.
    if rows and s_rows:
        if "soc" in rows[0] and "soc" in s_rows[0]:
            dsoc = abs(float(rows[0]["soc"]) - float(s_rows[0]["soc"]))
            chk.check(dsoc <= 0.003,
                      f"{sess}: initial soc CR={rows[0]['soc']} src={s_rows[0]['soc']}")
        if "vbat" in rows[0] and "vbat" in s_rows[0]:
            dvbat = abs(float(rows[0]["vbat"]) - float(s_rows[0]["vbat"]))
            chk.check(dvbat <= 0.08,
                      f"{sess}: initial vbat CR={rows[0]['vbat']} src={s_rows[0]['vbat']}")
    if backend == "cleanroom":
        chk.check(not any(sess.glob("*.bbl")), f"{sess}: cleanroom wrote .bbl")
    else:
        chk.check((sess / "flight.bbl").exists(), f"{sess}: betaflight .bbl missing")
    return meta, header, rows


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--fc-backend", choices=("cleanroom", "betaflight", "stub"),
                    default="cleanroom")
    args = ap.parse_args()
    app = Path(args.app).resolve()
    work = Path(args.workdir).resolve()
    if work.exists():
        shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True, exist_ok=True)
    chk = Checker()
    backend = args.fc_backend
    if backend != "cleanroom":
        print("flight_replay_e2e: SKIP (replay target is cleanroom)")
        return 77

    src_root = work / "bf_logs"
    src = make_bf_session(src_root, "20260101-010203")
    src_csv = src / "flight.csv"
    src_meta = src / "meta.json"
    src_bytes = src_csv.read_bytes()
    src_meta_bytes = src_meta.read_bytes()
    src_sha = sha256_bytes(src_bytes)
    src_meta_sha = sha256_bytes(src_meta_bytes)

    # 1) Основной replay: авто preset/level/seed из meta, RC по времени, exit_flight.
    out1 = work / "out1"
    r = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
             "--replay-log", str(src), f"--flight-log={out1}"], app.parent)
    out = r.stdout
    chk.check(r.returncode == 0, f"main rc={r.returncode}: {r.stderr.strip()[:300]}")
    chk.check("mt_app: REPLAY_LOAD" in out, "main: stdout REPLAY_LOAD")
    chk.check("mt_app: REPLAY_START" in out, "main: stdout REPLAY_START")
    chk.check("mt_app: REPLAY_END" in out, "main: stdout REPLAY_END")
    chk.check("source_preset" not in r.stderr, "main: stderr")
    sess1 = find_sessions(out1)
    chk.check(len(sess1) == 1, f"main: sessions={len(sess1)} want 1")
    rows1 = []
    if sess1:
        meta1, _, rows1 = check_replay_log(chk, sess1[0], src, src_sha, src_meta_sha, backend)
        chk.check(meta1.get("seed") == "0x000000000000002a",
                  f"main: seed from meta = {meta1.get('seed')}")
        chk.check("drone_5_racing.json" in str(meta1.get("preset", "")),
                  f"main: preset from meta = {meta1.get('preset')}")
        chk.check("bando.mtlvl" in str(meta1.get("level", "")),
                  f"main: level from meta = {meta1.get('level')}")
    # BF-источник не изменён.
    chk.check(src_csv.read_bytes() == src_bytes, "main: source flight.csv changed")
    chk.check(src_meta.read_bytes() == src_meta_bytes, "main: source meta.json changed")

    # 2) Повторный запуск в тот же output-root: новая сессия, данные детерминированы.
    r = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
             "--replay-log", str(src), f"--flight-log={out1}"], app.parent)
    chk.check(r.returncode == 0, f"repeat rc={r.returncode}: {r.stderr.strip()[:300]}")
    sess_all = find_sessions(out1)
    chk.check(len(sess_all) == 2, f"repeat: sessions={len(sess_all)} want 2")
    if len(sess_all) == 2:
        new_sess = [p for p in sess_all if not sess1 or p.name != sess1[0].name]
        if new_sess:
            check_replay_log(chk, new_sess[0], src, src_sha, src_meta_sha, backend)
            if rows1:
                _, _, rows2, _ = parse_csv(new_sess[0] / "flight.csv")
                same = len(rows1) == len(rows2) and all(
                    all(rows1[i][c] == rows2[i][c] for c in COLS
                        if c not in ("wall_time", "wall_ms"))
                    for i in range(min(len(rows1), len(rows2))))
                chk.check(same, "repeat: deterministic columns differ (excluding wall_*)")

    # 3) Несовместимый preset/level из meta: ошибка MT-E-REPLAY, код != 0, лог не создан.
    bad_preset = make_bf_session(src_root, "20260101-010204",
                                 preset="C:/bf/presets/unknown_preset_t200.json")
    bad_level = make_bf_session(src_root, "20260101-010205",
                                level="C:/bf/levels/unknown/unknown_t200.mtlvl")
    for tag, bad in (("bad_preset", bad_preset), ("bad_level", bad_level)):
        out_bad = work / f"out_{tag}"
        rb = run([str(app), "--headless", "--no-save", "--replay-log", str(bad),
                  f"--flight-log={out_bad}"], app.parent)
        chk.check(rb.returncode != 0, f"{tag}: rc={rb.returncode} want non-zero")
        chk.check("MT-E-REPLAY" in rb.stderr, f"{tag}: MT-E-REPLAY missing: {rb.stderr[:200]}")
        chk.check(len(find_sessions(out_bad)) == 0, f"{tag}: CR log created on failure")

    # 4) Явные --preset/--level переопределяют несовместимые пути из meta.
    preset_ok = app.parent / "presets" / "drone_5_freestyle.json"
    level_ok = app.parent / "levels" / "bando" / "bando.mtlvl"
    chk.check(preset_ok.is_file(), f"override preset exists: {preset_ok}")
    chk.check(level_ok.is_file(), f"override level exists: {level_ok}")
    out_ovr = work / "out_override"
    ro = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
              "--replay-log", str(bad_preset),
              "--preset", str(preset_ok), "--level", str(level_ok),
              f"--flight-log={out_ovr}"], app.parent)
    chk.check(ro.returncode == 0, f"override rc={ro.returncode}: {ro.stderr.strip()[:300]}")
    chk.check("REPLAY_PRESET override=" in ro.stdout, "override: preset override log")
    chk.check("REPLAY_LEVEL override=" in ro.stdout, "override: level override log")
    sess_ovr = find_sessions(out_ovr)
    chk.check(len(sess_ovr) == 1, f"override: sessions={len(sess_ovr)} want 1")
    if sess_ovr:
        meta_o, _, _ = check_replay_log(chk, sess_ovr[0], bad_preset,
                                        sha256_bytes((bad_preset / "flight.csv").read_bytes()),
                                        sha256_bytes((bad_preset / "meta.json").read_bytes()),
                                        backend)
        chk.check("drone_5_freestyle.json" in str(meta_o.get("preset", "")),
                  "override: preset not overridden")
        chk.check(meta_o.get("replay_source_preset", "").endswith("unknown_preset_t200.json"),
                  "override: source preset not preserved")

    # 5) --autotest помечает лог autotest=true вместе с replay=true.
    out_at = work / "out_autotest"
    ra = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
              "--autotest", "--replay-log", str(src), f"--flight-log={out_at}"], app.parent)
    chk.check(ra.returncode == 0, f"autotest rc={ra.returncode}: {ra.stderr.strip()[:300]}")
    sess_at = find_sessions(out_at)
    chk.check(len(sess_at) == 1, f"autotest: sessions={len(sess_at)} want 1")
    if sess_at:
        check_replay_log(chk, sess_at[0], src, src_sha, src_meta_sha, backend, autotest=True)

    # 5b) T-207: низкий начальный SoC/vbat из первой строки (как 063101):
    # CR стартует с ~0.050 и ~19.68 В, а не с полного заряда 1.000/25.20.
    low_src = make_bf_session(src_root, "20260101-010206", init_soc=0.050,
                              init_vbat=19.68, init_ibat=0.30, init_cell=3.279,
                              high_throttle=True)
    out_low = work / "out_low_soc"
    rl = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
              "--replay-log", str(low_src), f"--flight-log={out_low}"], app.parent)
    chk.check(rl.returncode == 0, f"low_soc rc={rl.returncode}: {rl.stderr.strip()[:300]}")
    chk.check("REPLAY_BATTERY soc=0.050" in rl.stdout,
              "low_soc: stdout REPLAY_BATTERY")
    sess_low = find_sessions(out_low)
    chk.check(len(sess_low) == 1, f"low_soc: sessions={len(sess_low)} want 1")
    if sess_low:
        _, _, low_rows = check_replay_log(
            chk, sess_low[0], low_src,
            sha256_bytes((low_src / "flight.csv").read_bytes()),
            sha256_bytes((low_src / "meta.json").read_bytes()), backend)
        if low_rows:
            chk.check(float(low_rows[0]["soc"]) < 0.06,
                      f"low_soc: initial CR soc={low_rows[0]['soc']} want ~0.050")
            chk.check(not any(float(r["soc"]) > 0.9 for r in low_rows[1:]),
                      "low_soc: CR soc never jumps to full charge")

    # 5c) T-208/T-212: контракт статуса CR-лога: normalized (ARMED|GYRO_OVERFLOW=0x81)
    # совпадает с BF 0x15->0x01; новые BF-логи могут иметь 0x00/0x80/0x01/... без
    # legacy 0x15/0x95; overflow считается по биту 0x80, literal 0x95 у CR не
    # используется, capability-биты BLACKBOX/MSP не маскируют overflow.
    if rows1:
        mism = 0
        bad_norm = set()
        ovf_bit = 0
        ovf_81 = 0
        ovf_80 = 0
        ovf_95 = 0
        for row in rows1:
            try:
                st = int(row["status"], 0)
            except (KeyError, ValueError):
                mism += 1
                continue
            norm = st & 0x81
            bad_norm.add(norm)
            armed = 1 if float(row["armed"]) >= 0.5 else 0
            if (st & 0x01) != armed:
                mism += 1
            if st & 0x80:
                ovf_bit += 1
            if st == 0x81:
                ovf_81 += 1
            if st == 0x80:
                ovf_80 += 1
            if st == 0x95:
                ovf_95 += 1
        chk.check(mism == 0, f"status: ARMED bit mismatches armed column ({mism})")
        # T-212: после force disarm ARMED=0; overflow latch во время crash
        # может быть 0x80 (disarmed+overflow), 0x81 (armed+overflow).
        chk.check(bad_norm <= {0x00, 0x01, 0x80, 0x81},
                  f"status: normalized values={sorted(hex(v) for v in bad_norm)}")
        chk.check(ovf_95 == 0, f"status: CR literal 0x95 samples={ovf_95} want 0")
        chk.check(ovf_bit == ovf_81 + ovf_80,
                  f"status: overflow by bit 0x80={ovf_bit} vs literal 0x81={ovf_81} "
                  f"+ 0x80={ovf_80}")

    # 5d) T-212: промежуточный armed=0/rearm в новом BF-логе (crash/respawn/rearm)
    # не завершает replay раньше source-span; CR-лог проходит весь диапазон,
    # закрывается closed=true, длительность/строки как у источника, фиксирует
    # armed=0 и синтезированный rearm по AUX low->high.
    interim_src = make_bf_session(src_root, "20260101-010207",
                                  interim_disarm=(1500, 1800))
    out_interim = work / "out_interim"
    ri = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
              "--replay-log", str(interim_src), f"--flight-log={out_interim}"],
             app.parent)
    chk.check(ri.returncode == 0,
              f"interim: rc={ri.returncode}: {ri.stderr.strip()[:300]}")
    sess_i = find_sessions(out_interim)
    chk.check(len(sess_i) == 1, f"interim: sessions={len(sess_i)} want 1")
    if sess_i:
        meta_i, _, rows_i = check_replay_log(
            chk, sess_i[0], interim_src,
            sha256_bytes((interim_src / "flight.csv").read_bytes()),
            sha256_bytes((interim_src / "meta.json").read_bytes()), backend)
        chk.check(meta_i.get("closed") is True, "interim: meta closed=true")
        chk.check(int(meta_i.get("duration_ms", -1)) == 3200,
                  f"interim: duration_ms={meta_i.get('duration_ms')} want 3200")
        if rows_i:
            chk.check(any(int(float(r["armed"])) == 0 for r in rows_i),
                      "interim: CR log has armed=0 rows")
            chk.check(int(float(rows_i[0]["armed"])) == 1 and
                      int(float(rows_i[-1]["armed"])) == 1,
                      "interim: CR armed at start/end")
        _, _, _, events_i = parse_csv(sess_i[0] / "flight.csv")
        chk.check(any(e == "rearm" or e.startswith("rearm ") for e in events_i),
                  "interim: CR rearm event after source AUX low->high")

    # 5e) T-212: multi-segment (flight.csv + flight_2.csv): полный replay всех
    # сегментов, reset/restart с t_ms=0 на втором сегменте, per-segment rows/
    # duration/RC/end_reason/pause/SHA, без stale-tail и лишнего хвоста.
    multi_src = make_bf_session_multi(src_root, "20260101-010208",
                                      durations=(3100, 3000),
                                      end_reasons=("restart", "exit_flight"))
    multi_files_before = {p.name: p.read_bytes() for p in multi_src.iterdir()
                          if p.is_file()}
    out_multi = work / "out_multi"
    rmulti = run([str(app), "--headless", "--no-save", "--width", "320", "--height", "180",
                  "--replay-log", str(multi_src), f"--flight-log={out_multi}"],
                 app.parent)
    chk.check(rmulti.returncode == 0,
              f"multi: rc={rmulti.returncode}: {rmulti.stderr.strip()[:300]}")
    chk.check(rmulti.stdout.count("mt_app: REPLAY_SEGMENT_END") == 2,
              f"multi: REPLAY_SEGMENT_END count="
              f"{rmulti.stdout.count('mt_app: REPLAY_SEGMENT_END')} want 2")
    chk.check(rmulti.stdout.count("mt_app: REPLAY_START") == 2,
              f"multi: REPLAY_START count={rmulti.stdout.count('mt_app: REPLAY_START')} want 2")
    sess_m = find_sessions(out_multi)
    chk.check(len(sess_m) == 1, f"multi: sessions={len(sess_m)} want 1")
    if sess_m:
        sm = sess_m[0]
        meta_m = json.loads((sm / "meta.json").read_text(encoding="utf-8"))
        src_csv_a = multi_src / "flight.csv"
        src_csv_b = multi_src / "flight_2.csv"
        src_sha_a = sha256_bytes(src_csv_a.read_bytes())
        src_sha_b = sha256_bytes(src_csv_b.read_bytes())
        chk.check(meta_m.get("closed") is True, "multi: meta closed=true")
        chk.check(meta_m.get("replay") is True, "multi: meta replay=true")
        chk.check(meta_m.get("backend") == backend, "multi: meta backend")
        chk.check(meta_m.get("segments") == 2, f"multi: meta segments={meta_m.get('segments')}")
        chk.check(meta_m.get("rows_total") == 6102,
                  f"multi: meta rows_total={meta_m.get('rows_total')} want 6102")
        chk.check(meta_m.get("duration_ms") == 3000,
                  f"multi: meta duration_ms={meta_m.get('duration_ms')} want 3000")
        chk.check(meta_m.get("duration_ms_total") == 6100,
                  f"multi: meta duration_ms_total={meta_m.get('duration_ms_total')} want 6100")
        chk.check(meta_m.get("end_reason") == "exit_flight",
                  f"multi: meta end_reason={meta_m.get('end_reason')}")
        chk.check(meta_m.get("replay_source_segments") == 2,
                  f"multi: meta replay_source_segments="
                  f"{meta_m.get('replay_source_segments')}")
        chk.check(meta_m.get("replay_duration_ms") == 6100,
                  f"multi: meta replay_duration_ms={meta_m.get('replay_duration_ms')}")
        chk.check(meta_m.get("replay_source_sha256") == src_sha_a,
                  "multi: meta replay_source_sha256 first segment")
        chk.check(meta_m.get("replay_source_meta_sha256") ==
                  sha256_bytes((multi_src / "meta.json").read_bytes()),
                  "multi: meta replay_source_meta_sha256")
        detail = meta_m.get("segments_detail")
        chk.check(isinstance(detail, list) and len(detail) == 2,
                  f"multi: segments_detail len={len(detail) if isinstance(detail, list) else None}")
        expected = [
            (1, "flight.csv", 3101, 3100, "restart", src_sha_a),
            (2, "flight_2.csv", 3001, 3000, "exit_flight", src_sha_b),
        ]
        for idx, (exp_idx, fname, exp_rows, exp_dur, exp_end, exp_sha) in enumerate(
                expected, 1):
            cr_seg = sm / fname
            src_seg = multi_src / fname
            chk.check(cr_seg.is_file(), f"multi seg {idx}: {fname} exists")
            chk.check(not (sm / "flight_3.csv").is_file(),
                      f"multi seg {idx}: no extra segment file")
            if not cr_seg.is_file():
                continue
            c_comments, c_header, c_rows, c_events = parse_csv(cr_seg)
            s_comments, s_header, s_rows, s_events = parse_csv(src_seg)
            chk.check(c_header == COLS, f"multi seg {idx}: columns")
            chk.check(c_comments.get("replay") == "true",
                      f"multi seg {idx}: CSV replay=true")
            chk.check(c_comments.get("replay_of", "").replace("\\", "/") ==
                      str(multi_src.resolve()).replace("\\", "/"),
                      f"multi seg {idx}: CSV replay_of")
            chk.check(c_comments.get("replay_source_sha256") == src_sha_a,
                      f"multi seg {idx}: CSV replay_source_sha256 (first)")
            chk.check(c_comments.get("replay_source_segments") == "2",
                      f"multi seg {idx}: CSV replay_source_segments=2")
            chk.check(c_comments.get("replay_segment") == str(idx),
                      f"multi seg {idx}: CSV replay_segment={idx}")
            chk.check(c_comments.get("replay_source_segment_sha256") == exp_sha,
                      f"multi seg {idx}: CSV replay_source_segment_sha256")
            chk.check(c_comments.get("replay_session") == multi_src.name,
                      f"multi seg {idx}: CSV replay_session")
            chk.check(c_comments.get("replay_end_reason") == "exit_flight",
                      f"multi seg {idx}: CSV replay_end_reason")
            chk.check(len(c_rows) == exp_rows,
                      f"multi seg {idx}: CR rows={len(c_rows)} want {exp_rows}")
            chk.check(len(s_rows) == exp_rows,
                      f"multi seg {idx}: source rows={len(s_rows)} want {exp_rows}")
            chk.check(c_rows and c_rows[0].get("t_ms") == "0",
                      f"multi seg {idx}: CR t_ms=0 at segment start")
            mismatch = 0
            first = None
            if len(c_rows) == len(s_rows):
                for ridx, (a, b) in enumerate(zip(s_rows, c_rows)):
                    for col in ("t_ms", "rc_a", "rc_e", "rc_t", "rc_r"):
                        if a[col] != b[col]:
                            mismatch += 1
                            first = first or (ridx, col, a[col], b[col])
                            break
            else:
                mismatch = 1
                first = "row-count"
            chk.check(mismatch == 0,
                      f"multi seg {idx}: RC/t_ms mismatch={mismatch} first={first}")
            # Явный конец сегмента: restart для 1-го, exit_flight для 2-го.
            end_ev = next((e for e in c_events if e == "end" or e.startswith("end ")), "")
            chk.check(f"reason={exp_end}" in end_ev,
                      f"multi seg {idx}: CR end event={end_ev!r} want reason={exp_end}")
            chk.check(any(e == "pause" or e.startswith("pause ") for e in c_events),
                      f"multi seg {idx}: pause event mirrored")
            # Нет замороженного хвоста: последняя RC-строка = последней строке источника.
            if c_rows and s_rows:
                same_last = all(c_rows[-1][col] == s_rows[-1][col]
                                for col in ("t_ms", "rc_a", "rc_e", "rc_t", "rc_r"))
                chk.check(same_last, f"multi seg {idx}: last RC row matches source (no tail)")
            if idx - 1 < len(detail):
                det = detail[idx - 1]
                chk.check(det.get("index") == exp_idx and
                          det.get("csv_file") == fname and
                          det.get("rows") == exp_rows and
                          det.get("duration_ms") == exp_dur and
                          det.get("end_reason") == exp_end and
                          det.get("closed") is True and
                          det.get("bbl_file") is None and
                          det.get("replay_source_sha256") == exp_sha,
                          f"multi seg {idx}: meta detail={det}")
        chk.check(not any(sm.glob("*.bbl")), "multi: cleanroom wrote .bbl")
    chk.check({p.name: p.read_bytes() for p in multi_src.iterdir() if p.is_file()} ==
              multi_files_before, "multi: source files changed")

    # 6) Исходные BF-логи по-прежнему не изменены.
    chk.check(src_csv.read_bytes() == src_bytes, "final: source flight.csv changed")
    chk.check(src_meta.read_bytes() == src_meta_bytes, "final: source meta.json changed")

    if chk.failures:
        print(f"flight_replay_e2e: FAIL ({len(chk.failures)}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"flight_replay_e2e: PASS ({backend}, {chk.checks} проверок)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

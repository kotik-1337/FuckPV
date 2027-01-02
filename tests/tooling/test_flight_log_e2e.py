#!/usr/bin/env python3
"""test_flight_log_e2e.py — T-151: e2e-проверки CSV-лога полёта mt_app и
выгрузки/сравнения Betaflight Blackbox .bbl.

Запускается ctest для Betaflight-сборки (ADR-045). Работает в изолированном
--workdir (не засоряет рабочее дерево).

Зависимости: только stdlib Python 3.11+.
"""
from __future__ import annotations

import argparse
import csv
import datetime as dt
import importlib.util
import math
import re
import shutil
import subprocess
import sys
from pathlib import Path

COLS = ["t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
        "roll", "pitch", "yaw", "armed", "status",
        "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3",
        "vbat", "ibat", "cell_v_min", "soc"]
ISO_RE = re.compile(r"^(\d{4})-(\d{2})-(\d{2})T(\d{2}):(\d{2}):(\d{2})\.(\d{3})Z$")
DATE_RE = re.compile(r"^\d{8}-\d{6}(-\d+)?$")


class Checker:
    def __init__(self):
        self.checks = 0
        self.failures: list[str] = []

    def check(self, cond, msg: str) -> None:
        self.checks += 1
        if not cond:
            self.failures.append(msg)
            print(f"FAIL: {msg}", file=sys.stderr)


_APP_PATH = ""
_DATA_DIR: Path | None = None


def run(cmd: list[str], cwd: Path, timeout: int = 180) -> subprocess.CompletedProcess:
    # T-006: изолируем data-dir от общего каталога сборки. Иначе параллельные
    # ctest-тесты (mt_app_e2e/drone-control) пишут build/control/*.json, а
    # flight_log_e2e читает их между двумя прогонами snr -> csv repeat flake.
    if _DATA_DIR is not None and cmd and cmd[0] == _APP_PATH and "--data-dir" not in cmd:
        cmd = [cmd[0], "--data-dir", str(_DATA_DIR)] + cmd[1:]
    try:
        return subprocess.run(cmd, cwd=str(cwd), stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, encoding="utf-8",
                              errors="replace", timeout=timeout)
    except subprocess.TimeoutExpired as exc:
        return subprocess.CompletedProcess(cmd, 124, exc.stdout or "", exc.stderr or "timeout")


def field(out: str, name: str) -> str | None:
    m = re.search(rf"(?:^|\s){re.escape(name)}=([^\s]+)", out, re.M)
    return m.group(1) if m else None


def parse_csv(path: Path):
    comments: dict[str, str] = {}
    lines = path.read_text(encoding="utf-8").splitlines()
    idx = 0
    while idx < len(lines) and lines[idx].startswith("#"):
        body = lines[idx][1:].strip()
        if "=" in body:
            k, v = body.split("=", 1)
            comments.setdefault(k.strip(), []).append(v.strip())
        idx += 1
    if idx >= len(lines):
        raise ValueError("no header")
    header = lines[idx].split(",")
    rows = []
    raw_rows = []
    for row in csv.DictReader(lines[idx + 1:], fieldnames=header):
        if not row["t_ms"] or row["t_ms"].startswith("#"):
            # события/комментарии после заголовка (csv.DictReader склеит в один столбец)
            continue
        if None in row or any(row[c] is None for c in header):
            continue
        raw_rows.append(row)
        obj = {}
        for c in header:
            if c in ("wall_time", "status"):
                obj[c] = row[c]
            else:
                obj[c] = float(row[c])
        rows.append(obj)
    return comments, header, rows, raw_rows, lines


def event_times(lines: list[str]) -> list[tuple[str, float]]:
    """T-202: времена событий (t_ms последней строки перед комментарием)."""
    events: list[tuple[str, float]] = []
    last_t = 0.0
    header_seen = False
    for line in lines:
        if line.startswith("#"):
            if line.startswith("# event=crash") or line.startswith("# event=respawn"):
                name = line[len("# event="):].split()[0]
                events.append((name, last_t))
            continue
        if not header_seen:
            header_seen = True
            continue
        try:
            last_t = float(line.split(",", 1)[0])
        except ValueError:
            pass
    return events


def check_csv(chk: Checker, path: Path, label: str, expect_min_rows: int = 10):
    comments, header, rows, raw, lines = parse_csv(path)
    chk.check(header == COLS, f"{label}: columns {header}")
    chk.check(comments.get("format_version", [""])[0] == "1", f"{label}: format_version")
    for key in ("backend", "app_version", "git_commit", "preset", "level", "seed",
                "sample_rate_hz", "timezone", "local_timezone_offset_min",
                "wall_start_utc", "columns", "units", "t_ms_origin"):
        chk.check(key in comments, f"{label}: header comment missing {key}")
    chk.check(comments.get("t_ms_origin", [""])[0] == "ARM", f"{label}: t_ms_origin ARM")
    chk.check(comments.get("timezone", [""])[0] == "UTC", f"{label}: timezone UTC")
    chk.check(any("event=start" in l for l in lines), f"{label}: event=start")
    chk.check(any("event=end" in l for l in lines), f"{label}: event=end")
    chk.check(len(rows) >= expect_min_rows, f"{label}: rows={len(rows)} < {expect_min_rows}")

    # t_ms: 0, шаг 1 мс, монотонность
    t = [r["t_ms"] for r in rows]
    chk.check(t[0] == 0, f"{label}: t_ms starts {t[0]}")
    steps = [t[i + 1] - t[i] for i in range(len(t) - 1)]
    chk.check(all(s == 1 for s in steps), f"{label}: t_ms step != 1 "
              f"(min={min(steps) if steps else None}, max={max(steps) if steps else None})")

    # wall_time / wall_ms
    prev_wall = None
    prev_wall_ms = None
    w0 = None
    w_last = None
    for i, r in enumerate(rows):
        ws = r["wall_time"]
        m = ISO_RE.match(ws)
        if i == 0 or i == len(rows) - 1 or i == len(rows) // 2:
            chk.check(m is not None, f"{label}: wall_time format '{ws}'")
        if not m:
            continue
        parsed = dt.datetime.strptime(ws, "%Y-%m-%dT%H:%M:%S.%fZ").replace(
            tzinfo=dt.timezone.utc)
        epoch_ms = int(parsed.timestamp() * 1000)
        if i in (0, len(rows) - 1):
            chk.check(int(r["wall_ms"]) == epoch_ms,
                      f"{label}: wall_ms {int(r['wall_ms'])} != wall_time ms {epoch_ms}")
        if prev_wall_ms is not None:
            chk.check(int(r["wall_ms"]) >= prev_wall_ms, f"{label}: wall_ms decreased row {i}")
            chk.check(ws >= prev_wall, f"{label}: wall_time decreased row {i}")
        prev_wall_ms = int(r["wall_ms"])
        prev_wall = ws
        if w0 is None:
            w0 = r["wall_ms"]
        w_last = r["wall_ms"]
    chk.check(w0 is not None and w_last is not None and w_last >= w0,
              f"{label}: wall range")
    start_utc = comments.get("wall_start_utc", [""])[0]
    if w0 is not None and ISO_RE.match(start_utc):
        sp = dt.datetime.strptime(start_utc, "%Y-%m-%dT%H:%M:%S.%fZ").replace(
            tzinfo=dt.timezone.utc)
        chk.check(abs(w0 - int(sp.timestamp() * 1000)) < 60000,
                  f"{label}: wall_time not near wall_start_utc")

    # значения каналов
    n_armed = 0
    for i, r in enumerate(rows):
        for c in ("rc_a", "rc_e", "rc_t", "rc_r"):
            v = r[c]
            if not (1000.0 <= v <= 2000.0):
                chk.check(False, f"{label}: {c} out of range at row {i}: {v}")
                break
        for c in ("roll", "pitch", "yaw"):
            if not math.isfinite(r[c]) or abs(r[c]) > 200.0:
                chk.check(False, f"{label}: {c} non-finite/unrealistic at row {i}: {r[c]}")
                break
        for c in ("m0", "m1", "m2", "m3"):
            if not (0.0 <= r[c] <= 1.0 + 1e-6):
                chk.check(False, f"{label}: {c} out of range at row {i}: {r[c]}")
                break
        for c in ("dshot0", "dshot1", "dshot2", "dshot3"):
            if not (0 <= r[c] <= 2047):
                chk.check(False, f"{label}: {c} out of range at row {i}: {r[c]}")
                break
        # T-192: телеметрия АКБ/питания.
        if not (15.0 <= r["vbat"] <= 30.0):
            chk.check(False, f"{label}: vbat out of range at row {i}: {r['vbat']}")
            break
        if not (0.0 <= r["ibat"] <= 600.0):
            chk.check(False, f"{label}: ibat out of range at row {i}: {r['ibat']}")
            break
        if not (1.5 <= r["cell_v_min"] <= 4.4):
            chk.check(False, f"{label}: cell_v_min out of range at row {i}: {r['cell_v_min']}")
            break
        if out_of_sync := abs(r["cell_v_min"] - r["vbat"] / 6.0) > 0.01:
            chk.check(False, f"{label}: cell_v_min != vbat/6 at row {i}: "
                             f"{r['cell_v_min']} vs {r['vbat'] / 6.0:.3f}")
            break
        if not (0.0 <= r["soc"] <= 1.0):
            chk.check(False, f"{label}: soc out of range at row {i}: {r['soc']}")
            break
        if i > 0 and r["soc"] > rows[i - 1]["soc"] + 1e-3:
            chk.check(False, f"{label}: soc increased at row {i}: "
                             f"{rows[i - 1]['soc']} -> {r['soc']}")
            break
        if r["armed"] == 1:
            n_armed += 1
        # в disarmed моторы/DShot = 0
        if i == 0 and r["armed"] == 0:
            chk.check(r["m0"] == 0 and r["dshot0"] == 0, f"{label}: disarmed initial motors != 0")
        if r["armed"] == 0:
            chk.check(r["m0"] == 0 and r["dshot0"] == 0,
                      f"{label}: disarmed motors != 0 at row {i}")
    # T-182: запись начинается с ARM; первая строка t_ms=0 и armed=1.
    chk.check(rows[0]["armed"] == 1.0, f"{label}: first row not armed")
    chk.check(n_armed > 0, f"{label}: never armed")
    # ARM-строка t_ms=0; газ висения 1242 устанавливается через 75 мс после ARM
    chk.check(len(rows) > 100 and rows[100]["rc_t"] == 1242.0,
              f"{label}: row100 rc_t={rows[100]['rc_t']} (want 1242)")
    late = rows[-1]
    chk.check(abs(late["rc_t"] - 1242.0) < 1e-6,
              f"{label}: last rc_t={late['rc_t']} (want 1242)")
    chk.check(late["rc_a"] == 1500.0 and late["rc_e"] == 1500.0 and late["rc_r"] == 1500.0,
              f"{label}: last AETR sticks not centered: "
              f"{late['rc_a']},{late['rc_e']},{late['rc_r']}")
    if late["armed"] == 1:
        chk.check(int(late["status"], 16) != 0, f"{label}: last status zero while armed")
        chk.check(late["m0"] > 0.0 and late["dshot0"] > 0,
                  f"{label}: last row motors/dshot zero while armed")
    return comments, header, rows, raw, lines


def check_meta(chk: Checker, meta_path: Path, label: str, backend: str, segments=None):
    import json
    chk.check(meta_path.exists(), f"{label}: meta.json exists")
    if not meta_path.exists():
        return {}
    try:
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
    except Exception as exc:
        chk.check(False, f"{label}: meta.json invalid: {exc}")
        return {}
    chk.check(meta.get("format_version") == 1, f"{label}: meta format_version")
    chk.check(meta.get("kind") == "flight_log_csv", f"{label}: meta kind")
    chk.check(meta.get("backend") == backend, f"{label}: meta backend={meta.get('backend')}")
    chk.check(meta.get("timezone") == "UTC", f"{label}: meta timezone")
    chk.check(isinstance(meta.get("local_timezone_offset_min"), int),
              f"{label}: meta tz offset")
    chk.check(meta.get("sample_rate_hz") in (1000, 500), f"{label}: meta rate")
    chk.check(meta.get("columns") == ",".join(COLS), f"{label}: meta columns")
    for k in ("vbat", "ibat", "cell_v_min", "soc"):
        chk.check(k in meta, f"{label}: meta missing {k}")
    if meta.get("rows_total", 0) > 0:
        chk.check(isinstance(meta.get("vbat"), (int, float)) and
                  15.0 <= meta["vbat"] <= 30.0, f"{label}: meta vbat={meta.get('vbat')}")
        chk.check(isinstance(meta.get("ibat"), (int, float)) and
                  0.0 <= meta["ibat"] <= 600.0, f"{label}: meta ibat={meta.get('ibat')}")
        chk.check(isinstance(meta.get("cell_v_min"), (int, float)) and
                  1.5 <= meta["cell_v_min"] <= 4.4,
                  f"{label}: meta cell_v_min={meta.get('cell_v_min')}")
        chk.check(isinstance(meta.get("soc"), (int, float)) and
                  0.0 <= meta["soc"] <= 1.0, f"{label}: meta soc={meta.get('soc')}")
    units = meta.get("units") or {}
    for k in ("vbat", "ibat", "cell_v_min", "soc"):
        chk.check(k in units, f"{label}: meta units missing {k}")
    chk.check(bool(meta.get("preset")) and bool(meta.get("level")), f"{label}: meta preset/level")
    chk.check(bool(meta.get("seed")) and bool(meta.get("git_commit")) and
              bool(meta.get("app_version")), f"{label}: meta seed/commit/version")
    chk.check(meta.get("closed") is True, f"{label}: meta closed")
    chk.check(isinstance(meta.get("rows_total"), int), f"{label}: meta rows_total")
    chk.check(meta.get("t_ms_origin") == "ARM", f"{label}: meta t_ms_origin")
    chk.check(meta.get("min_flight_ms") == 3000, f"{label}: meta min_flight_ms")
    chk.check(isinstance(meta.get("duration_ms"), int) and meta["duration_ms"] >= 3000,
              f"{label}: meta duration_ms={meta.get('duration_ms')}")
    chk.check(bool(meta.get("end_reason")) and meta.get("end_reason") != "-",
              f"{label}: meta end_reason")
    if segments is not None:
        chk.check(meta.get("segments") == segments,
                  f"{label}: meta segments={meta.get('segments')} want {segments}")
    return meta


def find_sessions(logroot: Path) -> list[Path]:
    if not logroot.is_dir():
        return []
    return sorted(p for p in logroot.iterdir() if p.is_dir() and DATE_RE.match(p.name))


def find_session(logroot: Path) -> Path:
    dirs = find_sessions(logroot)
    if not dirs:
        raise AssertionError(f"no session dir in {logroot}")
    return dirs[0]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--workdir", required=True)
    ap.add_argument("--fc-backend", choices=("betaflight",), default="betaflight")
    ap.add_argument("--compare-script", required=True)
    args = ap.parse_args()
    global _APP_PATH, _DATA_DIR
    app = str(Path(args.app))
    work = Path(args.workdir)
    if work.exists():
        shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True, exist_ok=True)
    # T-006: ресурсы приложения (presets/levels/assets) копируются в приватный
    # data-dir теста; control/ там отсутствует и не разделяется с другими тестами.
    app_dir = Path(app).resolve().parent
    data_dir = work / "data"
    data_dir.mkdir(parents=True, exist_ok=True)
    for res in ("presets", "levels", "assets"):
        src = app_dir / res
        if src.is_dir():
            shutil.copytree(src, data_dir / res)
    _APP_PATH = app
    _DATA_DIR = data_dir
    chk = Checker()
    backend = args.fc_backend

    # 1) Headless default: лог отключён (не создаёт output/ и нет FLIGHT_LOG path).
    d = work / "default_off"
    d.mkdir()
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--no-save"], d, timeout=120)
    chk.check(r.returncode == 0, f"default_off rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG path=" not in r.stdout, "default_off: log unexpectedly enabled in headless")
    chk.check(not (d / "output").exists(), "default_off: output/ created in headless")

    # 2) Основной сценарий (T-182: длинный полёт snr >= 3 с): --flight-log=<dir>,
    #    файл с ARM (t_ms=0), колонки, шаг 1 мс, wall_time, RC/armed/гироскоп, meta.json.
    logroot = work / "logs1"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=120)
    out = r.stdout
    chk.check(r.returncode == 0, f"csv rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("mt_app: OK" in out, "csv: no OK summary")
    chk.check("FLIGHT_LOG_SESSION dir=" in out, "csv: no session log")
    chk.check("FLIGHT_LOG_ARM t_ms=0" in out, "csv: no FLIGHT_LOG_ARM log")
    chk.check("FLIGHT_LOG path=" in out, "csv: no FLIGHT_LOG summary line")
    chk.check("nan=0" in out, "csv: nan != 0")
    chk.check("flight_starts=1" in out, "csv: flight_starts != 1")
    chk.check("flog_started=1" in out and "flog_saved=1" in out,
              "csv: summary flog counters wrong")
    sess = find_session(logroot)
    csv_path = sess / "flight.csv"
    chk.check(csv_path.exists(), f"csv: missing {csv_path}")
    if csv_path.exists():
        comments, header, rows, raw, lines = check_csv(chk, csv_path, "csv")
        meta = check_meta(chk, sess / "meta.json", "csv", backend, segments=1)
        chk.check(len(rows) == meta.get("duration_ms", -1) + 1,
                  f"csv: rows={len(rows)} vs duration_ms={meta.get('duration_ms')} + 1")
        chk.check(field(out, "rc_thr_us") == str(int(rows[-1]["rc_t"])),
                  f"csv: summary rc_thr_us {field(out, 'rc_thr_us')} vs last {rows[-1]['rc_t']}")
        chk.check(field(out, "rc_roll_us") == str(int(rows[-1]["rc_a"])),
                  "csv: summary rc_roll_us mismatch")
        # повторяемость: второй прогон в другой root даёт те же данные (кроме wall_*)
        logroot2 = work / "logs2"
        r2 = run([app, "--headless", "--scenario", "snr", "--frames", "320",
                  "--width", "320", "--height", "180", "--no-save",
                  f"--flight-log={logroot2}"], work, timeout=120)
        chk.check(r2.returncode == 0, f"csv repeat rc={r2.returncode}")
        sess2 = find_session(logroot2)
        _, _, rows2, raw2, _ = parse_csv(sess2 / "flight.csv")
        chk.check(len(rows) == len(rows2), f"csv repeat rows {len(rows)} vs {len(rows2)}")
        det_cols = [c for c in COLS if c not in ("wall_time", "wall_ms")]
        diff_txt = ""
        for i in range(min(len(raw), len(raw2))):
            a = [raw[i][c] for c in det_cols]
            b = [raw2[i][c] for c in det_cols]
            if a != b:
                diffs = [f"{c}:{x}!={y}" for c, x, y in zip(det_cols, a, b) if x != y]
                diff_txt = f": row={i} {';'.join(diffs[:4])}"
                break
        chk.check(diff_txt == "",
                  f"csv repeat: deterministic columns differ (excluding wall_*){diff_txt}")

    # 2b) T-158: полный газ (2000 мкс), нейтральные стики — устойчивость всех осей.
    #     До фикса demag-метрики ESC (V_bus - |E|) demag_cut давал пилу duty ~150 Гц,
    #     тяга падала, а roll/pitch/yaw расходились (rms ~0.5 рад/с, motory 0.3..1.0).
    logroot_ft = work / "logs_full_throttle"
    r = run([app, "--headless", "--scenario", "flight-log-fullthrottle", "--frames", "320",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot_ft}"], work, timeout=180)
    out = r.stdout
    chk.check(r.returncode == 0,
              f"full-thr: rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("respawns=0" in out and "crashes=0" in out and "nan=0" in out,
              "full-thr: respawns/crashes/nan")
    sess_ft = find_session(logroot_ft)
    _, _, rows_ft, _, _ = parse_csv(sess_ft / "flight.csv")
    # T-158/T-182: полный газ — финальные ~1 с длинного полёта (после 3 с
    # висения); переходный ~225 мс после скачка газа исключаем.
    sel_ft = [x for x in rows_ft if x["t_ms"] >= 3300.0 and x["rc_t"] >= 1999.0]
    chk.check(len(sel_ft) > 300, f"full-thr: short full-throttle window {len(sel_ft)}")
    for ax in ("roll", "pitch", "yaw"):
        vals = [x[ax] for x in sel_ft]
        rms_ax = math.sqrt(sum(v * v for v in vals) / len(vals))
        max_ax = max(abs(v) for v in vals)
        chk.check(rms_ax < 0.05, f"full-thr {ax}: rms={rms_ax:.4f} (want <0.05 rad/s)")
        chk.check(max_ax < 0.2, f"full-thr {ax}: max={max_ax:.4f} (want <0.2 rad/s)")
    for m in ("m0", "m1", "m2", "m3"):
        vals = [x[m] for x in sel_ft]
        chk.check(min(vals) > 0.90, f"full-thr {m}: min={min(vals):.3f} (want >0.90)")
    tail = sel_ft[-100:]
    means = [sum(x[m] for x in tail) / len(tail) for m in ("m0", "m1", "m2", "m3")]
    chk.check(max(means) - min(means) < 0.02,
              f"full-thr: motor asymmetry mean={means}")

    # 2c) T-192: 7" Racing на полном газу (после калибровки IR) — реалистичный
    #     ток и отсутствие устойчивого low battery (<3.5 В/яч) на свежей АКБ.
    repo_root = Path(args.compare_script).resolve().parents[1]
    preset7r = repo_root / "presets" / "drone_7_racing.json"
    if not preset7r.exists():
        preset7r = work / "presets" / "drone_7_racing.json"
    chk.check(preset7r.exists(), f"7racing: preset not found: {preset7r}")
    if preset7r.exists():
        logroot_7r = work / "logs_7racing_full"
        r = run([app, "--headless", "--start-flight", "--scenario", "none",
                 "--input", "synthetic", "--throttle-us", "2000", "--frames", "320",
                 "--width", "320", "--height", "180", "--no-save",
                 "--preset", str(preset7r), f"--flight-log={logroot_7r}"],
                work, timeout=240)
        chk.check(r.returncode == 0,
                  f"7racing: rc={r.returncode}: {r.stderr.strip()[:200]}")
        if r.returncode == 0 and logroot_7r.exists() and find_sessions(logroot_7r):
            sess7 = find_session(logroot_7r)
            _, _, rows7, _, lines7 = parse_csv(sess7 / "flight.csv")
            chk.check(len(rows7) > 1000, f"7racing: rows={len(rows7)}")
            # T-202: respawn сбрасывает переходное состояние моторов/ESC (общий
            # cp_world для CR/BF), поэтому окно от crash до respawn+250 мс —
            # переходный процесс (включая пусковой пик тока), а не
            # установившийся полный газ; исключаем его из steady-окна.
            respawn_windows7 = []
            crash_t7 = None
            for kind, ev_t in event_times(lines7):
                if kind == "crash":
                    crash_t7 = ev_t
                elif kind == "respawn" and crash_t7 is not None:
                    respawn_windows7.append((crash_t7, ev_t + 250.0))
                    crash_t7 = None
            sel7 = [x for x in rows7
                    if x["t_ms"] >= 3300.0 and x["rc_t"] >= 1999.0
                    and not any(a <= x["t_ms"] <= b for a, b in respawn_windows7)]
            chk.check(len(sel7) > 300, f"7racing: short full-throttle window {len(sel7)}")
            if sel7:
                mean_i = sum(x["ibat"] for x in sel7) / len(sel7)
                chk.check(120.0 < mean_i < 260.0,
                          f"7racing: steady ibat mean={mean_i:.1f} A (want 120..260)")
                min_cell_ss = min(x["cell_v_min"] for x in sel7)
                chk.check(min_cell_ss > 3.50,
                          f"7racing: steady cell_v_min={min_cell_ss:.3f} V "
                          f"(want >3.50, no low battery at full throttle)")
            min_cell_all = min(x["cell_v_min"] for x in rows7)
            chk.check(min_cell_all > 3.30,
                      f"7racing: min cell_v_min={min_cell_all:.3f} V (want >3.30 critical)")
            max_i7 = max(x["ibat"] for x in rows7)
            chk.check(max_i7 <= 240.5,
                      f"7racing: max ibat={max_i7:.2f} A (want <=240.5 A strict ESC limit 4x60)")
            over240 = [x for x in rows7 if x["ibat"] > 240.5]
            chk.check(not over240,
                      f"7racing: rows >240.5 A: {len(over240)} (max={max_i7:.2f} A)")
            check_meta(chk, sess7 / "meta.json", "7racing-full", backend, segments=1)

    # 2c2) T-209: headless-полный газ для 3" cinewhoop, 5 Racing и 7 Longrange:
    #      согласованный токовый предел (сумма моторов + idle == ibat в пределах
    #      квантования CSV), нет скрытых плато 1.5*burst, 7LR burst<=60/длительный<=45,
    #      5 Racing ~T-192 (~122 А в полёте), ESC 60 А на мотор.
    for pname, tag in (("drone_3_cinewhoop", "3cine-t209"),
                       ("drone_5_racing", "5racing-t209"),
                       ("drone_7_longrange", "7lr-t209")):
        ppreset = repo_root / "presets" / f"{pname}.json"
        if not ppreset.exists():
            ppreset = work / "presets" / f"{pname}.json"
        chk.check(ppreset.exists(), f"{tag}: preset not found: {ppreset}")
        if not ppreset.exists():
            continue
        lr = work / f"logs_{tag}"
        r = run([app, "--headless", "--start-flight", "--scenario", "none",
                 "--input", "synthetic", "--throttle-us", "2000", "--frames", "320",
                 "--width", "320", "--height", "180", "--no-save",
                 "--preset", str(ppreset), f"--flight-log={lr}"],
                work, timeout=240)
        chk.check(r.returncode == 0,
                  f"{tag}: rc={r.returncode}: {r.stderr.strip()[:200]}")
        if r.returncode != 0 or not lr.exists() or not find_sessions(lr):
            continue
        sess = find_session(lr)
        _, _, rows, _, lines = parse_csv(sess / "flight.csv")
        chk.check(len(rows) > 1000, f"{tag}: rows={len(rows)}")
        if not rows:
            continue
        if pname == "drone_3_cinewhoop":
            max_burst, sel_lo, sel_hi, tail_max_cap = 127.5, 10.0, 80.0, 127.5
            tail_lo, tail_hi = 10.0, 80.0
        elif pname == "drone_5_racing":
            # T-005-frames-fix: 6S 1300 130C/160C (burst 208 A, 2 s); ESC 60 A/мотор.
            # T-002: в полёте с набегающим потоком установившийся ток полного
            # газа ~137 A (статически на стенде ~170 A, T-209 unit); допуск 125..150 A
            # (старая граница 150..180 A включала переходный процесс после re-arm).
            max_burst, sel_lo, sel_hi, tail_max_cap = 208.0, 125.0, 150.0, 208.0
            tail_lo, tail_hi = 125.0, 150.0
        else:
            max_burst, sel_lo, sel_hi, tail_max_cap = 60.0, 35.0, 45.2, 45.2
            tail_lo, tail_hi = 35.0, 45.2
        max_i = max(x["ibat"] for x in rows)
        chk.check(max_i <= max_burst + 0.3,
                  f"{tag}: max ibat={max_i:.2f} A (want <= burst {max_burst})")
        chk.check(max_i < 1.5 * max_burst - 0.5,
                  f"{tag}: hidden 1.5*burst plateau at {max_i:.2f} A")
        # T-212: force disarm на crash/respawn — ток полного газа измеряем на
        # armed-строках; после re-arm даём контуру/лимитеру ~0.8 с на установление.
        arm_edges = [rows[i]["t_ms"] for i in range(len(rows))
                     if rows[i]["armed"] >= 0.5 and
                     (i == 0 or rows[i - 1]["armed"] < 0.5)]
        last_arm_t = arm_edges[-1] if arm_edges else 0.0
        # T-202/T-212: после каждого re-arm (и после частичного восстановления
        # burst-бюджета АКБ на disarm) даём приводу/лимитеру время установиться,
        # чтобы переходный процесс пуска не попадал в steady-окно.
        settle_ms = (1000.0 if pname == "drone_7_longrange"
                     else 800.0 if pname == "drone_5_racing" else 0.0)
        sel = [x for x in rows
               if x["t_ms"] >= 3300.0 and x["rc_t"] >= 1999.0 and x["armed"] >= 0.5
               and all(x["t_ms"] < a or x["t_ms"] >= a + settle_ms
                       for a in arm_edges)]
        if pname == "drone_7_longrange":
            # T-212: для 7" longrange измеряем установившийся предел 45 А.
            sel = [x for x in sel if x["t_ms"] >= last_arm_t + settle_ms]
        chk.check(len(sel) > 300, f"{tag}: short full-throttle window {len(sel)}")
        if sel:
            mean_i = sum(x["ibat"] for x in sel) / len(sel)
            chk.check(sel_lo <= mean_i <= sel_hi,
                      f"{tag}: steady ibat mean={mean_i:.1f} A (want {sel_lo}..{sel_hi})")
            min_cell = min(x["cell_v_min"] for x in sel)
            chk.check(min_cell > 3.30,
                      f"{tag}: steady cell_v_min={min_cell:.3f} V (want >3.30)")
        if pname == "drone_7_longrange":
            tail = [x for x in rows
                    if x["t_ms"] >= rows[-1]["t_ms"] - 1000.0
                    and x["armed"] >= 0.5 and x["t_ms"] >= last_arm_t + settle_ms]
            tail_mean = sum(x["ibat"] for x in tail) / max(1, len(tail))
            chk.check(tail_lo <= tail_mean <= tail_hi,
                      f"{tag}: sustained ibat={tail_mean:.2f} A (want <=45.2)")
            chk.check(all(x["ibat"] <= tail_max_cap for x in tail),
                      f"{tag}: sustained max ibat={max((x['ibat'] for x in tail), default=0.0):.2f} A")
        # диагностика токового предела в stdout (приватный hook, без ABI)
        chk.check("mt_app: POWERTRAIN_LIMIT" in r.stdout,
                  f"{tag}: POWERTRAIN_LIMIT diagnostic missing")
        if pname != "drone_3_cinewhoop":
            check_meta(chk, sess / "meta.json", tag, backend, segments=1)

    # 2d) T-203 (F-3): длинный полный газ 7" Racing до отсечки АКБ.
    #     Проверяем воспроизведение условий 023804: при активной отсечке
    #     ibat=0, но vbat/cell_v_min — напряжение покоя (> cutoff 3.0 В/яч),
    #     без «фантомной» просадки ниже cutoff при нулевом токе; SoC не растёт.
    if preset7r.exists():
        logroot_cut = work / "logs_7racing_cutoff"
        # T-212 round3: после снижения лимитов 7R (ESC 40 А/мотор, АКБ 70C/100C,
        # burst 2 с) расход на полном газе ~154 А; 4500 кадров (~74 с) дают
        # устойчивую отсечку АКБ (ibat=0 при armed и моторах > 0.5).
        r = run([app, "--headless", "--start-flight", "--scenario", "none",
                 "--input", "synthetic", "--throttle-us", "2000", "--frames", "4500",
                 "--width", "320", "--height", "180", "--no-save",
                 "--preset", str(preset7r), f"--flight-log={logroot_cut}"],
                work, timeout=300)
        chk.check(r.returncode == 0,
                  f"7racing-cut: rc={r.returncode}: {r.stderr.strip()[:200]}")
        if r.returncode == 0 and logroot_cut.exists() and find_sessions(logroot_cut):
            sess_cut = find_session(logroot_cut)
            _, _, rows_cut, _, _ = parse_csv(sess_cut / "flight.csv")
            chk.check(len(rows_cut) > 30000, f"7racing-cut: rows={len(rows_cut)}")
            zero_i = [x for x in rows_cut if x["ibat"] <= 0.01]
            cut_rows = [x for x in zero_i
                        if max(x["m0"], x["m1"], x["m2"], x["m3"]) > 0.5]
            chk.check(len(cut_rows) > 100,
                      f"7racing-cut: cutoff rows with motors>0.5: {len(cut_rows)}")
            if zero_i:
                bad_sag = [x for x in zero_i if x["cell_v_min"] < 3.0]
                chk.check(not bad_sag,
                          f"7racing-cut: cell_v_min<3.0 at ibat=0: n={len(bad_sag)} "
                          f"min={min(x['cell_v_min'] for x in bad_sag) if bad_sag else 0:.3f}")
                min_vbat = min(x["vbat"] for x in zero_i)
                chk.check(min_vbat > 18.0,
                          f"7racing-cut: min vbat at ibat=0 is {min_vbat:.2f} V "
                          f"(want resting >18.0 V)")
            chk.check(all(abs(x["cell_v_min"] - x["vbat"] / 6.0) <= 0.01
                          for x in rows_cut),
                      "7racing-cut: cell_v_min != vbat/6")
            chk.check(all(rows_cut[i + 1]["soc"] <= rows_cut[i]["soc"] + 1e-3
                          for i in range(len(rows_cut) - 1)),
                      "7racing-cut: soc increased")
            if cut_rows:
                chk.check(cut_rows[0]["cell_v_min"] >= 3.0,
                          f"7racing-cut: first cutoff cell={cut_rows[0]['cell_v_min']:.3f}")
            check_meta(chk, sess_cut / "meta.json", "7racing-cut", backend)

    # 3) --flight-log без значения => output/logs/<datetime>/flight.csv
    # относительно каталога mt_app (T-174, не cwd).
    d = work / "default_path"
    d.mkdir()
    app_dir = Path(app).resolve().parent
    out_dir = app_dir / "output" / "logs"
    if out_dir.is_dir():
        shutil.rmtree(out_dir)
    r = run([app, "--data-dir", str(app_dir), "--headless", "--scenario", "snr",
             "--frames", "320", "--width", "320", "--height", "180", "--no-save",
             "--flight-log"],
            d, timeout=120)
    chk.check(r.returncode == 0, f"default path rc={r.returncode}")
    chk.check(out_dir.is_dir(), "default path: output/logs not created next to mt_app")
    if out_dir.is_dir():
        sess = find_session(out_dir)
        chk.check(DATE_RE.match(sess.name) is not None, f"default path: bad dirname {sess.name}")
        chk.check((sess / "flight.csv").exists(), "default path: flight.csv missing")
        chk.check((sess / "meta.json").exists(), "default path: meta.json missing")

    # 4) --no-flight-log отключает (даже с --flight-log до него).
    d = work / "no_log"
    d.mkdir()
    logroot = work / "logs_no"
    r = run([app, "--headless", "--scenario", "stage4", "--frames", "140",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}", "--no-flight-log"], d, timeout=120)
    chk.check(r.returncode == 0, f"no-log rc={r.returncode}")
    chk.check("FLIGHT_LOG path=" not in r.stdout and not logroot.exists(),
              "no-log: log created despite --no-flight-log")

    # 5) Лимит строк: предупреждение, корректное закрытие, meta limit_reached, rc=0.
    logroot = work / "logs_limit"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}", "--flight-log-max-rows", "50"], work, timeout=120)
    chk.check(r.returncode == 0, f"limit rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG_LIMIT" in r.stdout, "limit: no FLIGHT_LOG_LIMIT warning")
    chk.check("limit_reached=1" in r.stdout, "limit: summary limit_reached != 1")
    sess = find_session(logroot)
    csv_path = sess / "flight.csv"
    raw_text = csv_path.read_text(encoding="utf-8")
    chk.check("# event=limit rows=50 max_rows=50" in raw_text, "limit: event comment missing")
    _, header, rows, raw, lines = parse_csv(csv_path)
    chk.check(len(rows) == 50, f"limit: rows={len(rows)} != 50")
    chk.check("# event=end" in raw_text, "limit: end event missing")
    meta = check_meta(chk, sess / "meta.json", "limit", backend)
    chk.check(meta.get("limit_reached") is True, "limit: meta limit_reached")
    chk.check(len(rows) == 0 or rows[-1]["t_ms"] == 49.0, "limit: last t_ms != 49")

    # 6) Частота 500 Гц => шаг t_ms = 2 мс, число строк ~ ticks/16+1.
    logroot = work / "logs_500"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}", "--flight-log-rate", "500"], work, timeout=120)
    chk.check(r.returncode == 0, f"rate500 rc={r.returncode}")
    sess = find_session(logroot)
    _, header, rows, raw, lines = parse_csv(sess / "flight.csv")
    steps = [rows[i + 1]["t_ms"] - rows[i]["t_ms"] for i in range(len(rows) - 1)]
    chk.check(rows and rows[0]["t_ms"] == 0 and all(s == 2 for s in steps),
              f"rate500: step not 2 ms ({set(steps)})")
    meta500 = check_meta(chk, sess / "meta.json", "rate500", backend)
    chk.check(abs(len(rows) - (meta500.get("duration_ms", 0) // 2 + 1)) <= 1,
              f"rate500: rows={len(rows)} vs duration/2+1={meta500.get('duration_ms', 0) // 2 + 1}")

    # 7) T-182: рестарт/сброс сцены. Короткий первый полёт (<3 с до R) отбрасывается
    #    (restart_short), следующий длинный полёт сохраняется в отдельную папку.
    logroot = work / "logs_restart"
    r = run([app, "--headless", "--scenario", "restart", "--frames", "480", "--no-save",
             f"--flight-log={logroot}"], work, timeout=240)
    chk.check(r.returncode == 0, f"restart rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check(r.stdout.count("RESTART quick=1") >= 2, "restart: expected >=2 restarts")
    chk.check("FLIGHT_LOG_DISCARD" in r.stdout and "reason=restart_short" in r.stdout,
              "restart: short first flight not discarded")
    sessions = find_sessions(logroot)
    chk.check(len(sessions) == 1, f"restart: sessions={len(sessions)} (want 1)")
    if sessions:
        sess = sessions[0]
        seg = sess / "flight.csv"
        chk.check(seg.exists(), "restart: flight.csv missing")
        if seg.exists():
            _, header, rows, raw, lines = parse_csv(seg)
            chk.check(header == COLS, "restart: columns")
            chk.check(rows and rows[0]["t_ms"] == 0, "restart: t_ms not reset to 0")
            chk.check(any(l.lstrip("# ").strip() == "event=start segment=1" for l in lines),
                      "restart: start event")
            check_meta(chk, sess / "meta.json", "restart", backend, segments=1)

    # 8) Неверные аргументы.
    for bad in (["--flight-log-rate", "3"], ["--flight-log-rate", "0"],
                ["--flight-log-max-rows", "0"], ["--flight-log-rate", "abc"]):
        rb = run([app, "--headless", "--frames", "1", "--no-save"] + bad, work, timeout=60)
        chk.check(rb.returncode == 1 and "MT-E-ARG" in rb.stderr,
                  f"bad arg {bad}: rc={rb.returncode}")
    rb = run([app, "--headless", "--frames", "1", "--no-save", "--flight-log="], work, timeout=60)
    chk.check(rb.returncode == 1, f"empty --flight-log= rc={rb.returncode}")

    # 9) Blackbox: BF-сборка пишет .bbl рядом с CSV, сравнение даёт метрики.
    logroot = work / "logs_bb"
    r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=240)
    chk.check(r.returncode == 0, f"bb run rc={r.returncode}: {r.stderr.strip()[:200]}")
    sess = find_session(logroot)
    bbl_path = sess / "flight.bbl"
    if backend == "betaflight":
        chk.check("BLACKBOX_DUMP path=" in r.stdout, "bb: no BLACKBOX_DUMP log")
        chk.check(bbl_path.exists() and bbl_path.stat().st_size > 1000,
                  f"bb: flight.bbl missing/small "
                  f"({bbl_path.stat().st_size if bbl_path.exists() else 0})")
        spec = importlib.util.spec_from_file_location("cmp", args.compare_script)
        cmp_mod = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cmp_mod)  # type: ignore[union-attr]
        if bbl_path.exists():
            data = bbl_path.read_bytes()
            chk.check(b"H Product:Blackbox flight data recorder" in data[:4096],
                      "bb: header Product missing")
            logs = cmp_mod.parse_bbl(data)
            chk.check(len(logs) >= 1 and len(logs[0].frames) > 100,
                      f"bb: parsed frames={len(logs[0].frames) if logs else 0}")
            if logs and logs[0].frames:
                names = [f.name for f in logs[0].fields_i]
                for nm in ("time", "rcCommand[0]", "rcCommand[3]", "gyroADC[0]", "motor[0]"):
                    chk.check(nm in names, f"bb: field {nm} missing")
                ts = [f["time"] for f in logs[0].frames[:50]]
                chk.check(all(ts[i + 1] > ts[i] for i in range(len(ts) - 1)),
                          "bb: time not increasing")
                chk.check(any(f["motor[0]"] > 1000 for f in logs[0].frames),
                          "bb: motors never > 1000")
            # сравнение CSV <-> BBL (stdlib)
            class A:
                align = True
                max_lag_ms = 10.0
                gyro_sign = [1.0, -1.0, -1.0]
            try:
                rep = cmp_mod.compare(sess / "flight.csv", bbl_path, A())
                chk.check(rep["csv_meta"]["backend"] == "betaflight",
                          "compare: csv backend != betaflight")
                chk.check(rep["bbl_frames"] > 100, "compare: bbl frames")
                chk.check(rep["overlap_ms"] > 100.0,
                          f"compare: overlap {rep['overlap_ms']:.1f} ms")
                chk.check("rc_t" in rep["channels"] and "gyro_roll" in rep["channels"],
                          "compare: channels missing")
                for k in ("rc_t", "gyro_roll", "rc_a"):
                    m = rep["channels"][k]
                    chk.check(all(math.isfinite(m[x]) for x in ("rms", "max", "amp_csv", "amp_bb")),
                              f"compare: {k} metrics non-finite")
                # На BF-сборке rcCommand/моторы в Blackbox идут через
                # actual-rates/rc-smoothing/FEATURE_THRUST_LINEAR (семантика BF
                # отличается от сырых мкс/команд), поэтому проверяем конечность/
                # осмысленность. Требуем: гироскоп совпадает с CSV (один поток IMU),
                # RC roll/pitch/yaw в пределах 1 мкс (центр 1500).
                rms_t = rep["channels"]["rc_t"]["rms"]
                chk.check(math.isfinite(rms_t) and rms_t < 300.0,
                          f"compare: rc_t rms={rms_t:.2f} (want finite <300 мкс)")
                chk.check(rep["channels"]["rc_a"]["max"] <= 1.0 and
                          rep["channels"]["rc_e"]["max"] <= 1.0,
                          f"compare: rc roll/pitch mismatch "
                          f"(a_max={rep['channels']['rc_a']['max']:.2f}, "
                          f"e_max={rep['channels']['rc_e']['max']:.2f})")
                gr = rep["channels"]["gyro_roll"]
                chk.check(gr["rms"] < 0.05, f"compare: gyro_roll rms={gr['rms']:.4f} (want <0.05 рад/с)")
                chk.check(gr["amp_csv"] > 0.0 and gr["amp_bb"] > 0.0,
                          "compare: gyro amplitude zero")
            except Exception as exc:
                chk.check(False, f"compare raised: {exc}")
        # --blackbox-out: явный путь .bbl
        explicit = work / "explicit.bbl"
        r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
                 "--width", "320", "--height", "180", "--no-save",
                 f"--flight-log={work / 'logs_bbo'}", "--blackbox-out", str(explicit)],
                work, timeout=240)
        chk.check(r.returncode == 0 and explicit.exists() and explicit.stat().st_size > 1000,
                  f"blackbox-out: missing .bbl (rc={r.returncode})")
        # T-181: --no-blackbox с CSV: CSV есть, .bbl нет.
        logroot_nb = work / "logs_no_bb"
        r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
                 "--width", "320", "--height", "180", "--no-save",
                 f"--flight-log={logroot_nb}", "--no-blackbox"], work, timeout=240)
        chk.check(r.returncode == 0, f"no-blackbox rc={r.returncode}")
        sess_nb = find_session(logroot_nb)
        chk.check((sess_nb / "flight.csv").exists(), "no-blackbox: CSV missing")
        chk.check(not (sess_nb / "flight.bbl").exists(), "no-blackbox: .bbl written")
        # T-181: --blackbox без --flight-log (bb-only): папка/meta + .bbl, без CSV.
        logroot_bbo = work / "logs_bb_only"
        r = run([app, "--headless", "--scenario", "snr", "--frames", "320",
                 "--width", "320", "--height", "180", "--no-save",
                 f"--flight-log={logroot_bbo}", "--no-flight-log", "--blackbox"],
                work, timeout=240)
        # --no-flight-log сильнее --flight-log, но --blackbox* включает bb-сессию
        # (приоритет T-181: --no-flight-log > --flight-log > --blackbox* > settings).
        chk.check(r.returncode == 0, f"bb-only rc={r.returncode}")
        sessions_bbo = find_sessions(logroot_bbo)
        chk.check(len(sessions_bbo) == 1, f"bb-only: sessions={len(sessions_bbo)}")
        if sessions_bbo:
            sess_bbo = sessions_bbo[0]
            chk.check(not (sess_bbo / "flight.csv").exists(), "bb-only: unexpected CSV")
            chk.check((sess_bbo / "flight.bbl").exists() and
                      (sess_bbo / "flight.bbl").stat().st_size > 1000,
                      "bb-only: flight.bbl missing/small")
            meta_bbo = check_meta(chk, sess_bbo / "meta.json", "bb-only", backend)
            chk.check(meta_bbo.get("blackbox_enabled") is True, "bb-only: meta blackbox")
            chk.check(meta_bbo.get("rows_total", 0) == 0, "bb-only: meta rows_total != 0")
    # 10) T-182: короткий полёт (<3 с симуляционного времени ARM->DISARM) не
    #     сохраняется: папки/meta/0-байтных файлов не остаётся.
    logroot = work / "logs_short"
    r = run([app, "--headless", "--scenario", "flight-log-short", "--frames", "180",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=180)
    chk.check(r.returncode == 0, f"short rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG_ARM" in r.stdout, "short: ARM not logged")
    chk.check("FLIGHT_LOG_DISCARD" in r.stdout and "reason=short" in r.stdout,
              "short: discard event missing")
    chk.check("flog_discarded=1" in r.stdout, "short: summary flog_discarded != 1")
    chk.check(not logroot.exists() or not find_sessions(logroot),
              "short: flight dir created for <3 s flight")
    chk.check(not any(logroot.rglob("*.csv")) if logroot.exists() else True,
              "short: CSV left for short flight")

    # 11) T-182: два полёта в одном запуске (ARM->DISARM->ARM->DISARM) =>
    #     две отдельные папки YYYYMMDD-hhmmss(-2), в каждой flight.csv/meta.
    logroot = work / "logs_cycle"
    r = run([app, "--headless", "--scenario", "flight-log-cycle", "--frames", "560",
             "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=300)
    chk.check(r.returncode == 0, f"cycle rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check(r.stdout.count("FLIGHT_LOG_END reason=disarm saved=1") == 2,
              "cycle: expected 2 saved disarm flights")
    chk.check("flog_started=2" in r.stdout and "flog_saved=2" in r.stdout,
              "cycle: summary flog counters != 2/2")
    sessions = find_sessions(logroot)
    chk.check(len(sessions) == 2, f"cycle: sessions={len(sessions)} (want 2)")
    for si, sess in enumerate(sessions):
        tag = f"cycle[{si}]"
        csv_path = sess / "flight.csv"
        chk.check(csv_path.exists(), f"{tag}: flight.csv missing")
        chk.check(csv_path.exists() and csv_path.stat().st_size > 1000,
                  f"{tag}: flight.csv empty")
        if csv_path.exists():
            _, header, rows, raw, lines = parse_csv(csv_path)
            chk.check(header == COLS, f"{tag}: columns")
            chk.check(rows and rows[0]["t_ms"] == 0 and rows[0]["armed"] == 1.0,
                      f"{tag}: first row not ARM/t_ms=0")
            steps = [rows[i + 1]["t_ms"] - rows[i]["t_ms"] for i in range(len(rows) - 1)]
            chk.check(all(s == 1 for s in steps), f"{tag}: t_ms step != 1 ({set(steps)})")
            meta = check_meta(chk, sess / "meta.json", tag, backend, segments=1)
            chk.check(meta.get("end_reason") == "disarm", f"{tag}: end_reason")
            chk.check(len(rows) == meta.get("duration_ms", -1) + 1,
                      f"{tag}: rows vs duration")
            bbl = sess / "flight.bbl"
            chk.check(bbl.exists() and bbl.stat().st_size > 1000,
                      f"{tag}: flight.bbl missing/small")

    # 11b) T-192: два полёта с крэшем/респавном в одном процессе — счётчики
    #      crash_count/respawn_count сбрасываются на новый ARM (снова count=1).
    logroot = work / "logs_cycle_crash"
    r = run([app, "--headless", "--scenario", "flight-log-cycle-crash",
             "--frames", "720", "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=360)
    chk.check(r.returncode == 0,
              f"cycle-crash rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check(r.stdout.count("mt_app: CRASH count=1") == 2,
              f"cycle-crash: CRASH count=1 x{r.stdout.count('mt_app: CRASH count=1')} (want 2)")
    chk.check("mt_app: CRASH count=2" not in r.stdout,
              "cycle-crash: crash_count not reset on second flight")
    chk.check(r.stdout.count("mt_app: RESPAWN count=1") == 2,
              f"cycle-crash: RESPAWN count=1 x{r.stdout.count('mt_app: RESPAWN count=1')} (want 2)")
    chk.check("mt_app: RESPAWN count=2" not in r.stdout,
              "cycle-crash: respawn_count not reset on second flight")
    chk.check(r.stdout.count("FLIGHT_LOG_END reason=disarm saved=1") == 2,
              "cycle-crash: expected 2 saved disarm flights")
    sessions = find_sessions(logroot)
    chk.check(len(sessions) == 2, f"cycle-crash: sessions={len(sessions)} (want 2)")
    for si, sess in enumerate(sessions):
        tag = f"cycle-crash[{si}]"
        csv_path = sess / "flight.csv"
        chk.check(csv_path.exists(), f"{tag}: flight.csv missing")
        if csv_path.exists():
            _, header, rows, raw, lines = parse_csv(csv_path)
            chk.check(header == COLS, f"{tag}: columns")
            chk.check(rows and rows[0]["t_ms"] == 0 and rows[0]["armed"] == 1.0,
                      f"{tag}: first row not ARM/t_ms=0")
            events = [l.lstrip("# ").strip() for l in lines if l.startswith("# event=")]
            chk.check("event=crash count=1" in events,
                      f"{tag}: crash count=1 event missing ({[e for e in events if 'crash' in e]})")
            chk.check("event=respawn count=1" in events,
                      f"{tag}: respawn count=1 event missing "
                      f"({[e for e in events if 'respawn' in e]})")
            chk.check(not any("count=2" in e for e in events),
                      f"{tag}: stale count=2 event present")
            meta = check_meta(chk, sess / "meta.json", tag, backend, segments=1)
            chk.check(meta.get("end_reason") == "disarm", f"{tag}: end_reason")

    # 11c) T-205 (F-5): crash/respawn в первые <3 с (до материализации сессии)
    #      буферизуются и попадают в CSV/materialized-лог; два полёта подряд
    #      дают по одной паре событий count=1 в каждом CSV, без дублей.
    logroot = work / "logs_early_crash"
    r = run([app, "--headless", "--scenario", "flight-log-early-crash",
             "--frames", "720", "--width", "320", "--height", "180", "--no-save",
             f"--flight-log={logroot}"], work, timeout=360)
    chk.check(r.returncode == 0,
              f"early-crash rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check(r.stdout.count("mt_app: CRASH count=1") == 2,
              f"early-crash: CRASH count=1 x{r.stdout.count('mt_app: CRASH count=1')} (want 2)")
    chk.check("mt_app: CRASH count=2" not in r.stdout,
              "early-crash: crash_count not reset on second flight")
    chk.check(r.stdout.count("mt_app: RESPAWN count=1") == 2,
              f"early-crash: RESPAWN count=1 x{r.stdout.count('mt_app: RESPAWN count=1')} (want 2)")
    chk.check("mt_app: RESPAWN count=2" not in r.stdout,
              "early-crash: respawn_count not reset on second flight")
    chk.check("flog_started=2" in r.stdout and "flog_saved=2" in r.stdout,
              "early-crash: summary flog counters != 2/2")
    sessions = find_sessions(logroot)
    chk.check(len(sessions) == 2, f"early-crash: sessions={len(sessions)} (want 2)")
    for si, sess in enumerate(sessions):
        tag = f"early-crash[{si}]"
        csv_path = sess / "flight.csv"
        chk.check(csv_path.exists(), f"{tag}: flight.csv missing")
        if not csv_path.exists():
            continue
        _, header, rows, raw, lines = parse_csv(csv_path)
        chk.check(header == COLS, f"{tag}: columns")
        chk.check(rows and rows[0]["t_ms"] == 0.0 and rows[0]["armed"] == 1.0,
                  f"{tag}: first row not ARM/t_ms=0")
        steps = [rows[i + 1]["t_ms"] - rows[i]["t_ms"] for i in range(len(rows) - 1)]
        chk.check(all(s == 1 for s in steps), f"{tag}: t_ms step != 1 ({set(steps)})")
        events = [l.lstrip("# ").strip() for l in lines if l.startswith("# event=")]
        chk.check(sum(1 for e in events if e == "event=crash count=1") == 1,
                  f"{tag}: crash count=1 missing/duplicated "
                  f"({[e for e in events if 'crash' in e]})")
        chk.check(sum(1 for e in events if e == "event=respawn count=1") == 1,
                  f"{tag}: respawn count=1 missing/duplicated "
                  f"({[e for e in events if 'respawn' in e]})")
        chk.check(not any("count=2" in e for e in events),
                  f"{tag}: stale count=2 event present")
        ev_t = event_times(lines)
        crash_ev = [t for k, t in ev_t if k == "crash"]
        respawn_ev = [t for k, t in ev_t if k == "respawn"]
        chk.check(len(crash_ev) == 1 and len(respawn_ev) == 1,
                  f"{tag}: event_times crash={crash_ev} respawn={respawn_ev}")
        if crash_ev and respawn_ev:
            chk.check(crash_ev[0] < 3000.0 and respawn_ev[0] < 3000.0,
                      f"{tag}: early events not in first 3 s "
                      f"(crash={crash_ev[0]}, respawn={respawn_ev[0]})")
            chk.check(crash_ev[0] < respawn_ev[0],
                      f"{tag}: event order crash={crash_ev[0]} respawn={respawn_ev[0]}")
        meta = check_meta(chk, sess / "meta.json", tag, backend, segments=1)
        chk.check(meta.get("end_reason") == "disarm", f"{tag}: end_reason")
        chk.check(len(rows) == meta.get("duration_ms", -1) + 1,
                  f"{tag}: rows={len(rows)} vs duration_ms={meta.get('duration_ms')} + 1")
        bbl = sess / "flight.bbl"
        chk.check(bbl.exists() and bbl.stat().st_size > 1000,
                  f"{tag}: flight.bbl missing/small")

    # 11d) T-212: autotest-axes — после crash/respawn газ удерживается низким
    #      на окне re-arm, поэтому BF выполняет повторный ARM:
    #      FC_REARM, событие event=rearm и переход armed 0->1 в CSV.
    preset5r = repo_root / "presets" / "drone_5_racing.json"
    level_bando = repo_root / "levels" / "bando" / "bando.mtlvl"
    chk.check(preset5r.exists(), f"autotest-rearm: preset not found: {preset5r}")
    chk.check(level_bando.exists(), f"autotest-rearm: level not found: {level_bando}")
    if preset5r.exists() and level_bando.exists():
        logroot = work / "logs_autotest_rearm"
        # T-005-frames-fix: базовый газ сценария autotest-axes привязан к hover
        # пресета 5R: старый 5R имел hover ~20.6% (1206 мкс), новый калиброванный
        # 5R — ~18.6% (1186 мкс); 1210 мкс (как +24 мкс к hover) даёт ровно один
        # crash/respawn и rearm, 1242 мкс на новой динамике даёт повторный crash.
        r = run([app, "--headless", "--start-flight", "--autotest",
                 "--input", "synthetic", "--no-save", "--scenario", "autotest-axes",
                 "--frames", "800", "--throttle-us", "1210",
                 "--preset", str(preset5r), "--level", str(level_bando),
                 f"--flight-log={logroot}"], work, timeout=240)
        chk.check(r.returncode == 0,
                  f"autotest-rearm: rc={r.returncode}: {r.stderr.strip()[:200]}")
        chk.check("mt_app: CRASH count=1" in r.stdout,
                  "autotest-rearm: CRASH count=1 missing")
        chk.check("mt_app: RESPAWN count=1" in r.stdout,
                  "autotest-rearm: RESPAWN count=1 missing")
        chk.check("FC_REARM" in r.stdout, "autotest-rearm: FC_REARM missing")
        chk.check("flog_saved=1" in r.stdout, "autotest-rearm: flog_saved != 1")
        sessions = find_sessions(logroot)
        chk.check(len(sessions) == 1, f"autotest-rearm: sessions={len(sessions)} (want 1)")
        if sessions:
            sess = sessions[0]
            csv_path = sess / "flight.csv"
            chk.check(csv_path.exists(), "autotest-rearm: flight.csv missing")
            if csv_path.exists():
                _, header, rows, _, lines = parse_csv(csv_path)
                chk.check(header == COLS, "autotest-rearm: columns")
                chk.check(len(rows) > 1000, f"autotest-rearm: rows={len(rows)} (want >1000)")
                steps = [rows[i + 1]["t_ms"] - rows[i]["t_ms"] for i in range(len(rows) - 1)]
                chk.check(all(s == 1 for s in steps),
                          f"autotest-rearm: t_ms step != 1 ({set(steps)})")
                events = [l.lstrip("# ").strip() for l in lines if l.startswith("# event=")]
                chk.check("event=crash count=1" in events,
                          f"autotest-rearm: crash event missing "
                          f"({[e for e in events if 'crash' in e]})")
                chk.check("event=respawn count=1" in events,
                          f"autotest-rearm: respawn event missing "
                          f"({[e for e in events if 'respawn' in e]})")
                chk.check("event=rearm" in events,
                          f"autotest-rearm: rearm event missing "
                          f"({[e for e in events if 'rearm' in e]})")
                ev_t = event_times(lines)
                crash_ev = [t for k, t in ev_t if k == "crash"]
                respawn_ev = [t for k, t in ev_t if k == "respawn"]
                chk.check(len(crash_ev) == 1 and len(respawn_ev) == 1,
                          f"autotest-rearm: event_times crash={crash_ev} respawn={respawn_ev}")
                transitions = []
                prev_armed = rows[0]["armed"] >= 0.5 if rows else False
                for row in rows:
                    armed_now = row["armed"] >= 0.5
                    if armed_now != prev_armed:
                        transitions.append((row["t_ms"], 1 if armed_now else 0))
                        prev_armed = armed_now
                disarmed = [(t, a) for t, a in transitions
                            if a == 0 and crash_ev and t >= crash_ev[0]]
                rearmed = [(t, a) for t, a in transitions
                           if a == 1 and respawn_ev and t > respawn_ev[0]]
                chk.check(bool(disarmed),
                          f"autotest-rearm: no 1->0 armed transition after crash "
                          f"(transitions={transitions})")
                chk.check(bool(rearmed),
                          f"autotest-rearm: no 0->1 armed transition after respawn "
                          f"(transitions={transitions})")
            meta = check_meta(chk, sess / "meta.json", "autotest-rearm", backend, segments=1)
            chk.check(meta.get("closed") is True, "autotest-rearm: meta not closed")

    # 12) T-181: hot toggle настройки «Писать логи полёта» через UI (без перезапуска/CLI).
    # 12a) ON -> OFF в полёте (пауза): текущий полёт сохраняется (setting_off).
    hot = work / "hot_off"
    hot.mkdir()
    hot_settings = hot / "settings_ui.json"
    hot_settings.write_text('{"format_version": 1, "flight_log": 1}\n', encoding="utf-8")
    r = run([app, "--headless", "--scenario", "flight-log-hot", "--frames", "560",
             "--width", "640", "--height", "360", "--settings", str(hot_settings)],
            hot, timeout=300)
    chk.check(r.returncode == 0, f"hot-off rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG_CONFIG enabled=1 csv=1" in r.stdout and
              "source=setting" in r.stdout, "hot-off: initial ON missing")
    chk.check("FLIGHT_LOG_CONFIG enabled=0 csv=0" in r.stdout and
              "source=ui" in r.stdout, "hot-off: hot OFF not applied")
    chk.check("FLIGHT_LOG_END reason=setting_off saved=1" in r.stdout,
              "hot-off: setting_off save missing")
    sessions = find_sessions(hot / "output" / "logs")
    chk.check(len(sessions) == 1, f"hot-off: sessions={len(sessions)} (want 1)")
    if sessions:
        sess = sessions[0]
        chk.check((sess / "flight.csv").exists() and
                  (sess / "flight.csv").stat().st_size > 1000, "hot-off: CSV missing")
        meta = check_meta(chk, sess / "meta.json", "hot-off", backend, segments=1)
        chk.check(meta.get("end_reason") == "setting_off", "hot-off: meta end_reason")
        if backend == "betaflight":
            chk.check((sess / "flight.bbl").exists() and
                      (sess / "flight.bbl").stat().st_size > 1000,
                      "hot-off: flight.bbl missing/small")
    chk.check('"flight_log": 0' in hot_settings.read_text(encoding="utf-8"),
              "hot-off: settings not saved OFF")
    # 12b) OFF -> ON в полёте (пауза): новая запись стартует без перезапуска.
    hot2 = work / "hot_on"
    hot2.mkdir()
    hot2_settings = hot2 / "settings_ui.json"
    hot2_settings.write_text('{"format_version": 1, "flight_log": 0}\n', encoding="utf-8")
    r = run([app, "--headless", "--scenario", "flight-log-hot-on", "--frames", "560",
             "--width", "640", "--height", "360", "--settings", str(hot2_settings)],
            hot2, timeout=300)
    chk.check(r.returncode == 0, f"hot-on rc={r.returncode}: {r.stderr.strip()[:200]}")
    chk.check("FLIGHT_LOG_CONFIG enabled=0 csv=0" in r.stdout,
              "hot-on: initial OFF missing")
    chk.check("FLIGHT_LOG_CONFIG enabled=1 csv=1" in r.stdout and
              "source=ui" in r.stdout, "hot-on: hot ON not applied")
    chk.check("FLIGHT_LOG_ARM" in r.stdout, "hot-on: new log not started")
    chk.check("FLIGHT_LOG_END reason=exit saved=1" in r.stdout,
              "hot-on: saved flight log missing")
    sessions = find_sessions(hot2 / "output" / "logs")
    chk.check(len(sessions) == 1, f"hot-on: sessions={len(sessions)} (want 1)")
    if sessions:
        sess = sessions[0]
        chk.check((sess / "flight.csv").exists() and
                  (sess / "flight.csv").stat().st_size > 1000, "hot-on: CSV missing")
        check_meta(chk, sess / "meta.json", "hot-on", backend, segments=1)
        if backend == "betaflight":
            chk.check((sess / "flight.bbl").exists() and
                      (sess / "flight.bbl").stat().st_size > 1000,
                      "hot-on: flight.bbl missing/small")
    chk.check('"flight_log": 1' in hot2_settings.read_text(encoding="utf-8"),
              "hot-on: settings not saved ON")

    if chk.failures:
        print(f"flight_log_e2e: FAIL ({len(chk.failures)}/{chk.checks})", file=sys.stderr)
        return 1
    print(f"flight_log_e2e: PASS ({backend}, {chk.checks} проверок)")
    return 0


if __name__ == "__main__":
    sys.exit(main())

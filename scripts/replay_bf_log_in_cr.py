#!/usr/bin/env python3
"""replay_bf_log_in_cr.py — T-200/T-212: пакетный replay ручных BF-логов в cleanroom.

Запускает cleanroom `mt_app.exe` с `--replay-log <session-dir|flight.csv>`,
проверяет созданный CR-лог (replay-маркеры, hash источника, closed=true,
совпадение длительности/строк/RC AETR/событий) и формирует manifest.json.
T-212: поддержка multi-segment сессий (flight.csv, flight_2.csv, ...):
перебираются все `flight*.csv`, строки считаются полностью (без раннего break),
проверяются per-segment rows/duration/RC/t_ms/closed/end_reason/status/pause и
SHA всех файлов сессии; `cr_meta.segments == 1` больше не требуется — число
сегментов CR должно совпадать с числом сегментов источника, а `all_ok=true`
означает фактически полный replay всех сегментов. Исходные BF-логи только
читаются и не изменяются. Только stdlib Python.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import subprocess
import sys
from datetime import datetime, timezone
from itertools import zip_longest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_CR_BIN = ROOT / "build" / "windows-clangcl-cleanroom" / "mt_app.exe"
DEFAULT_OUT = ROOT / "output" / "replay_cr"
MAX_SEGMENTS = 64


def latest_output_cr_bin() -> Path | None:
    """T-212: проверяемая сборка — свежий output/build/*/windows-x64/cleanroom/mt_app.exe.

    Если в output/build уже есть собранные артефакты, replay по умолчанию берёт
    именно их, а не отдельный build/... с потенциально другим SHA-256.
    """
    base = ROOT / "output" / "build"
    if not base.is_dir():
        return None
    candidates = [p / "windows-x64" / "cleanroom" / "mt_app.exe"
                  for p in base.iterdir() if p.is_dir()]
    existing = [p for p in candidates if p.is_file()]
    if not existing:
        return None
    return max(existing, key=lambda p: p.stat().st_mtime_ns)

# T-208: контракт статуса FC для сравнения BF<->CR (include/mt_api/fc_sitl.h).
FLIGHT_STATUS_ARMED = 0x01
FLIGHT_STATUS_BLACKBOX_ACTIVE = 0x04
FLIGHT_STATUS_BLACKBOX_FULL = 0x08
FLIGHT_STATUS_MSP_CONNECTED = 0x10
FLIGHT_STATUS_GYRO_OVERFLOW = 0x80
STATUS_NORMALIZED_MASK = FLIGHT_STATUS_ARMED | FLIGHT_STATUS_GYRO_OVERFLOW
STATUS_CAPABILITY_MASK = (FLIGHT_STATUS_BLACKBOX_ACTIVE |
                          FLIGHT_STATUS_BLACKBOX_FULL |
                          FLIGHT_STATUS_MSP_CONNECTED)
STATUS_CONTRACT = {
    "normalized_mask": "0x81",
    "normalized_bits": ["ARMED(0x01)", "GYRO_OVERFLOW(0x80)"],
    "allowed_normalized": ["0x00", "0x01", "0x80", "0x81"],
    "ignored_capability_bits": [
        "BLACKBOX_ACTIVE(0x04)", "BLACKBOX_FULL(0x08)", "MSP_CONNECTED(0x10)"
    ],
    "overflow_bit": "0x80",
    "bf_legacy_overflow_literal": "0x95",
    "cr_overflow_literals": ["0x80", "0x81"],
    "equivalence": "normalize(x) = x & 0x81; ARMED validated by bit 0x01, "
                   "overflow by bit 0x80; new BF logs may use 0x00/0x80/0x01/0x81 "
                   "without legacy 0x15/0x95, literal 0x95 is not required",
}


def now_utc() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def safe_name(s: str) -> str:
    s = re.sub(r"[^A-Za-z0-9._-]+", "_", s.strip())
    return s.strip("._") or "session"


def norm_path(p) -> str:
    return str(p).replace("\\", "/")


def read_meta(session_dir: Path) -> dict:
    p = session_dir / "meta.json"
    if not p.is_file():
        return {}
    try:
        return json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return {}


def read_comments(path: Path) -> tuple[dict[str, str], list[str], list[str]]:
    comments: dict[str, str] = {}
    events: list[str] = []
    header: list[str] = []
    with path.open("r", encoding="utf-8", errors="replace") as f:
        for line in f:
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
    return comments, events, header


def iter_rows(path: Path, header: list[str]):
    with path.open("r", encoding="utf-8", errors="replace") as f:
        for line in f:
            if not line or line[0] == "#":
                continue
            s = line.rstrip("\r\n")
            if not s or s.startswith("t_ms,"):
                continue
            parts = s.split(",")
            if len(parts) != len(header):
                continue
            yield parts


def count_events(events: list[str], name: str) -> int:
    return sum(1 for e in events if e == name or e.startswith(name + " "))


def has_event(events: list[str], name: str) -> bool:
    return any(e == name or e.startswith(name + " ") for e in events)


def event_reason(events: list[str], name: str = "end") -> str | None:
    for e in events:
        if e == name or e.startswith(name + " "):
            for tok in e.split()[1:]:
                if tok.startswith("reason="):
                    return tok.split("=", 1)[1]
    return None


def list_segment_csvs(session_dir: Path) -> list[Path]:
    """T-212: последовательные сегменты flight.csv, flight_2.csv, ..."""
    out: list[Path] = []
    p = session_dir / "flight.csv"
    if p.is_file():
        out.append(p)
    idx = 2
    while idx <= MAX_SEGMENTS:
        q = session_dir / f"flight_{idx}.csv"
        if q.is_file():
            out.append(q)
            idx += 1
        else:
            break
    return out


def read_first_row(path: Path, header: list[str]) -> dict[str, str]:
    """Первая строка данных CSV как dict имя-колонки -> строка (T-207)."""
    for row in iter_rows(path, header):
        return {name: row[i] for i, name in enumerate(header) if i < len(row)}
    return {}


def first_row_num(row: dict[str, str], key: str):
    if key not in row:
        return None
    try:
        return float(row[key])
    except (TypeError, ValueError):
        return None


def normalize_status(status: int) -> int:
    """T-208: общие для BF/CR биты статуса (ARMED|GYRO_OVERFLOW)."""
    return status & STATUS_NORMALIZED_MASK


def status_has_overflow(status: int) -> bool:
    """T-208: overflow определяется битом 0x80 (0x95 у BF <=> 0x81 у CR)."""
    return (status & FLIGHT_STATUS_GYRO_OVERFLOW) != 0


def summarize_status_rows(path: Path, header: list[str]) -> dict | None:
    """Сводка статуса CSV по контракту T-208 (norm-биты и overflow по 0x80)."""
    idx = {name: i for i, name in enumerate(header)}
    if "status" not in idx:
        return None
    have_armed = "armed" in idx
    rows = 0
    raw_hist: dict[str, int] = {}
    norm_hist: dict[str, int] = {}
    overflow_samples = 0
    overflow_runs = 0
    in_run = False
    literal_95 = 0
    literal_81 = 0
    literal_80 = 0
    armed_mismatch = 0
    for row in iter_rows(path, header):
        try:
            st = int(row[idx["status"]], 0)
        except (TypeError, ValueError, IndexError):
            continue
        rows += 1
        raw_hist[f"0x{st:08x}"] = raw_hist.get(f"0x{st:08x}", 0) + 1
        nk = f"0x{normalize_status(st):02x}"
        norm_hist[nk] = norm_hist.get(nk, 0) + 1
        if status_has_overflow(st):
            overflow_samples += 1
            if not in_run:
                overflow_runs += 1
                in_run = True
        else:
            in_run = False
        if st == 0x95:
            literal_95 += 1
        if st == 0x81:
            literal_81 += 1
        if st == 0x80:
            literal_80 += 1
        if have_armed:
            try:
                ar = 1 if float(row[idx["armed"]]) >= 0.5 else 0
            except (TypeError, ValueError):
                ar = None
            if ar is not None and ar != (1 if (st & FLIGHT_STATUS_ARMED) else 0):
                armed_mismatch += 1
    return {
        "rows": rows,
        "raw_hist": raw_hist,
        "normalized_hist": norm_hist,
        "overflow_samples": overflow_samples,
        "overflow_runs": overflow_runs,
        "literal_0x95_samples": literal_95,
        "literal_0x81_samples": literal_81,
        "literal_0x80_samples": literal_80,
        "capability_bits_present": any(
            (int(k, 16) & STATUS_CAPABILITY_MASK) != 0 for k in raw_hist),
        "armed_bit_mismatch_rows": armed_mismatch,
    }


def merge_status_summaries(items: list[dict]) -> dict | None:
    items = [it for it in items if it]
    if not items:
        return None
    out = {
        "rows": 0,
        "raw_hist": {},
        "normalized_hist": {},
        "overflow_samples": 0,
        "overflow_runs": 0,
        "literal_0x95_samples": 0,
        "literal_0x81_samples": 0,
        "literal_0x80_samples": 0,
        "capability_bits_present": False,
        "armed_bit_mismatch_rows": 0,
    }
    for it in items:
        out["rows"] += it["rows"]
        for key in ("raw_hist", "normalized_hist"):
            for k, v in it[key].items():
                out[key][k] = out[key].get(k, 0) + v
        for key in ("overflow_samples", "overflow_runs", "literal_0x95_samples",
                    "literal_0x81_samples", "literal_0x80_samples",
                    "armed_bit_mismatch_rows"):
            out[key] += it[key]
        out["capability_bits_present"] = out["capability_bits_present"] or \
            it["capability_bits_present"]
    return out


def collect_segment_info(path: Path) -> dict:
    """T-212: метаданные сегмента CSV потоково (rows/t_ms/duration/events)."""
    comments, events, header = read_comments(path)
    idx = {name: i for i, name in enumerate(header)}
    rows = 0
    first_t = None
    last_t = None
    prev_t = None
    monotonic = True
    first_row: dict[str, str] | None = None
    if "t_ms" in idx:
        for parts in iter_rows(path, header):
            try:
                t = int(float(parts[idx["t_ms"]]))
            except (ValueError, IndexError):
                continue
            if first_row is None:
                first_row = {name: parts[i] for i, name in enumerate(header)
                             if i < len(parts)}
            if prev_t is not None and t < prev_t:
                monotonic = False
            prev_t = t
            if first_t is None:
                first_t = t
            last_t = t
            rows += 1
    first_row = first_row or {}
    duration = (last_t - first_t) if (first_t is not None and last_t is not None) else 0
    return {
        "file": path.name,
        "path": str(path),
        "header": header,
        "comments": comments,
        "events": events,
        "rows": rows,
        "first_t_ms": first_t,
        "last_t_ms": last_t,
        "duration_ms": duration,
        "monotonic_t_ms": monotonic,
        "end_reason": event_reason(events, "end"),
        "has_pause": has_event(events, "pause"),
        "first_row": first_row,
        "initial_soc": first_row_num(first_row, "soc"),
        "initial_vbat": first_row_num(first_row, "vbat"),
        "initial_ibat": first_row_num(first_row, "ibat"),
        "initial_cell_v_min": first_row_num(first_row, "cell_v_min"),
    }


def snapshot_files(session_dir: Path) -> dict[str, str]:
    if not session_dir.is_dir():
        return {}
    return {p.name: sha256_file(p) for p in sorted(session_dir.iterdir()) if p.is_file()}


def discover_sources(items: list[str], dirs: list[str]) -> list[Path]:
    out: list[Path] = []
    for raw in items:
        p = Path(raw).resolve()
        if p.is_dir():
            csv_path = p / "flight.csv"
            if csv_path.is_file():
                out.append(p)
            else:
                print(f"ERROR: no flight.csv in {p}", file=sys.stderr)
        elif p.is_file():
            out.append(p)
        else:
            print(f"ERROR: source not found: {p}", file=sys.stderr)
    for raw in dirs:
        d = Path(raw).resolve()
        if not d.is_dir():
            print(f"ERROR: source dir not found: {d}", file=sys.stderr)
            continue
        found = []
        if (d / "flight.csv").is_file():
            found.append(d)
        for sub in sorted(d.iterdir()):
            if sub.is_dir() and (sub / "flight.csv").is_file():
                found.append(sub)
        if not found:
            print(f"ERROR: no BF sessions (flight.csv) in {d}", file=sys.stderr)
        out.extend(found)
    # dedup preserving order
    seen = set()
    res = []
    for p in out:
        key = str(p)
        if key not in seen:
            seen.add(key)
            res.append(p)
    return res


def source_session(src: Path) -> tuple[Path, list[Path]]:
    """Каталог сессии и все её flight*.csv (для file-аргумента — сессия файла)."""
    src_dir = src if src.is_dir() else src.parent
    segs = list_segment_csvs(src_dir)
    if not segs and src.is_file():
        segs = [src]
    return src_dir, segs


def run_one(cr_bin: Path, out_root: Path, src: Path, args) -> dict:
    src_dir, src_segs = source_session(src)
    if not src_segs:
        raise RuntimeError(f"no flight*.csv in {src_dir}")
    smeta_path = src_dir / "meta.json"
    smeta = read_meta(src_dir)
    src_infos: list[dict] = []
    for idx, p in enumerate(src_segs, 1):
        info = collect_segment_info(p)
        info["index"] = idx
        info["sha256"] = sha256_file(p)
        bbl = (src_dir / ("flight.bbl" if idx == 1 else f"flight_{idx}.bbl"))
        info["bbl_file"] = bbl.name if bbl.is_file() else None
        info["bbl_sha256"] = sha256_file(bbl) if bbl.is_file() else None
        src_infos.append(info)
    scsv = src_segs[0]
    sheader = src_infos[0]["header"]
    scomments = src_infos[0]["comments"]
    sevents = src_infos[0]["events"]
    session_name = smeta.get("session_local") or scomments.get("session_local") or src_dir.name
    session_name = safe_name(str(session_name))
    src_files_before = snapshot_files(src_dir)
    src_sha_before = src_infos[0]["sha256"]
    src_meta_sha_before = sha256_file(smeta_path) if smeta_path.is_file() else ""
    src_duration = smeta.get("duration_ms")
    src_end_reason = smeta.get("end_reason")
    src_preset = smeta.get("preset") or scomments.get("preset", "")
    src_level = smeta.get("level") or scomments.get("level", "")
    src_rows_total = sum(info["rows"] for info in src_infos)
    src_duration_total = sum(info["duration_ms"] for info in src_infos)
    src_segments_count = len(src_infos)

    out_dir = out_root / session_name
    out_dir.mkdir(parents=True, exist_ok=True)
    before = {p.name for p in out_dir.iterdir() if p.is_dir() and (p / "meta.json").is_file()}
    started = now_utc()
    cmd = [
        str(cr_bin),
        "--headless",
        "--no-save",
        "--width", "320",
        "--height", "180",
        "--replay-log", str(src_dir if src.is_dir() else scsv),
        f"--flight-log={out_dir}",
    ]
    if args.preset:
        cmd += ["--preset", args.preset]
    if args.level:
        cmd += ["--level", args.level]
    if args.autotest:
        cmd += ["--autotest"]
    try:
        r = subprocess.run(
            cmd,
            cwd=str(cr_bin.parent),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=args.timeout,
        )
        rc, out, err = r.returncode, r.stdout, r.stderr
    except subprocess.TimeoutExpired as exc:
        rc = 124
        out = exc.stdout or ""
        err = (exc.stderr or "") + "\nTIMEOUT"
    finished = now_utc()
    (out_dir / "run.stdout.log").write_text(out, encoding="utf-8")
    (out_dir / "run.stderr.log").write_text(err, encoding="utf-8")

    after_meta = {p.name for p in out_dir.iterdir() if p.is_dir() and (p / "meta.json").is_file()}
    new_dirs = sorted(after_meta - before)
    cr_sess = (out_dir / new_dirs[0]) if new_dirs else None
    checks: list[tuple[bool, str]] = []
    checks.append((rc == 0, f"exit code {rc}"))
    checks.append((len(new_dirs) == 1, f"new CR sessions={len(new_dirs)} (want 1)"))
    checks.append(("mt_app: REPLAY_LOAD" in out, "stdout REPLAY_LOAD"))
    checks.append(("mt_app: REPLAY_START" in out, "stdout REPLAY_START"))
    checks.append(("mt_app: REPLAY_END" in out, "stdout REPLAY_END"))
    checks.append((out.count("mt_app: REPLAY_SEGMENT_END") == src_segments_count,
                   f"stdout REPLAY_SEGMENT_END count="
                   f"{out.count('mt_app: REPLAY_SEGMENT_END')} (want {src_segments_count})"))

    # Source meta self-consistency (T-212; не ослабляет single-segment проверки).
    if smeta.get("segments") is not None:
        checks.append((int(smeta.get("segments") or 0) == src_segments_count,
                       f"source meta segments={smeta.get('segments')} vs files={src_segments_count}"))
    if smeta.get("rows_total") is not None:
        checks.append((int(smeta.get("rows_total") or 0) == src_rows_total,
                       f"source meta rows_total={smeta.get('rows_total')} vs csv rows={src_rows_total}"))
    if smeta.get("duration_ms_total") is not None:
        checks.append((int(smeta.get("duration_ms_total") or 0) == src_duration_total,
                       f"source meta duration_ms_total={smeta.get('duration_ms_total')} "
                       f"vs segments={src_duration_total}"))
    if smeta.get("duration_ms") is not None and src_infos:
        checks.append((int(smeta.get("duration_ms") or 0) == src_infos[-1]["duration_ms"],
                       f"source meta duration_ms={smeta.get('duration_ms')} vs last segment="
                       f"{src_infos[-1]['duration_ms']}"))
    if smeta.get("segments_detail") is not None:
        sd = smeta.get("segments_detail") or []
        checks.append((len(sd) == src_segments_count,
                       f"source meta segments_detail len={len(sd)} want {src_segments_count}"))
        if len(sd) == src_segments_count:
            for i, (se, det) in enumerate(zip(src_infos, sd), 1):
                checks.append((det.get("csv_file") == se["file"],
                               f"source detail[{i}] csv_file={det.get('csv_file')} want {se['file']}"))
                checks.append((det.get("rows") == se["rows"],
                               f"source detail[{i}] rows={det.get('rows')} want {se['rows']}"))
                checks.append((det.get("duration_ms") == se["duration_ms"],
                               f"source detail[{i}] duration_ms={det.get('duration_ms')} want "
                               f"{se['duration_ms']}"))
                if se["end_reason"] is not None:
                    checks.append((det.get("end_reason") == se["end_reason"],
                                   f"source detail[{i}] end_reason={det.get('end_reason')} want "
                                   f"{se['end_reason']}"))
                if se["bbl_file"]:
                    checks.append((det.get("bbl_file") == se["bbl_file"],
                                   f"source detail[{i}] bbl_file={det.get('bbl_file')} want "
                                   f"{se['bbl_file']}"))

    cr_meta: dict = {}
    cr_seg_csvs: list[Path] = []
    cr_seg_infos: list[dict] = []
    cr_events_all: list[str] = []
    cr_status_list: list[dict] = []
    src_status_list: list[dict] = []
    rc_match_all = True
    cr_rows_total = 0
    cr_init_soc = None
    cr_init_vbat = None
    cr_init_ibat = None
    cr_init_cell = None
    src_init_soc = src_infos[0]["initial_soc"]
    src_init_vbat = src_infos[0]["initial_vbat"]
    src_init_ibat = src_infos[0]["initial_ibat"]
    src_init_cell = src_infos[0]["initial_cell_v_min"]

    if cr_sess is not None:
        cr_meta = read_meta(cr_sess)
        cr_seg_csvs = list_segment_csvs(cr_sess)
        checks.append((len(cr_seg_csvs) == src_segments_count,
                       f"CR segments files={len(cr_seg_csvs)} want {src_segments_count}"))
        checks.append((cr_meta.get("segments") == src_segments_count,
                       f"meta segments={cr_meta.get('segments')} want {src_segments_count}"))
        cr_detail = cr_meta.get("segments_detail")
        if src_segments_count > 0:
            checks.append((isinstance(cr_detail, list) and len(cr_detail) == src_segments_count,
                           f"meta segments_detail len="
                           f"{len(cr_detail) if isinstance(cr_detail, list) else None} "
                           f"want {src_segments_count}"))
        for idx, (scsv_i, sinfo, ccsv) in enumerate(
                zip_longest(src_segs, src_infos, cr_seg_csvs), 1):
            if scsv_i is None or sinfo is None or ccsv is None:
                checks.append((False, f"segment {idx}: missing source/CR file"))
                continue
            seg_checks_start = len(checks)
            cr_comments, cr_events, cheader = read_comments(ccsv)
            cr_seg_infos.append({
                "index": idx,
                "file": ccsv.name,
                "path": str(ccsv),
                "sha256": sha256_file(ccsv),
                "comments": cr_comments,
                "events": cr_events,
                "header": cheader,
            })
            cr_events_all.extend(cr_events)
            checks.append((cheader == sinfo["header"], f"seg {idx}: CSV columns match source"))
            checks.append((cr_comments.get("replay") == "true", f"seg {idx}: CSV # replay=true"))
            checks.append((norm_path(cr_comments.get("replay_of", "")) == norm_path(src_dir),
                           f"seg {idx}: CSV replay_of"))
            checks.append((cr_comments.get("replay_source_sha256", "") == src_sha_before,
                           f"seg {idx}: CSV replay_source_sha256 (first source segment)"))
            checks.append((cr_comments.get("replay_segment") == str(idx),
                           f"seg {idx}: CSV replay_segment={cr_comments.get('replay_segment')} "
                           f"want {idx}"))
            checks.append((cr_comments.get("replay_source_segment_sha256", "") == sinfo["sha256"],
                           f"seg {idx}: CSV replay_source_segment_sha256 matches source segment"))
            if src_segments_count > 1:
                checks.append((cr_comments.get("replay_source_segments") == str(src_segments_count),
                               f"seg {idx}: CSV replay_source_segments="
                               f"{cr_comments.get('replay_source_segments')} want "
                               f"{src_segments_count}"))
            checks.append((cr_comments.get("autotest") == ("1" if args.autotest else None),
                           f"seg {idx}: CSV autotest marker"))

            # Streaming RC/t_ms compare с полным подсчётом строк (без раннего break).
            si = {name: i for i, name in enumerate(sinfo["header"])}
            needed = ["t_ms", "rc_a", "rc_e", "rc_t", "rc_r"]
            if all(k in si for k in needed):
                mismatch = 0
                first_mismatch = None
                src_rows_seg = 0
                cr_rows_seg = 0
                for ridx, (a, b) in enumerate(zip_longest(iter_rows(scsv_i, sinfo["header"]),
                                                          iter_rows(ccsv, cheader))):
                    if a is not None:
                        src_rows_seg += 1
                    if b is not None:
                        cr_rows_seg += 1
                    if a is None or b is None:
                        mismatch += 1
                        first_mismatch = first_mismatch or (
                            ridx, "row-count", "src" if a is None else "cr",
                            src_rows_seg if a is None else cr_rows_seg)
                        continue
                    for key in needed:
                        if a[si[key]] != b[si[key]]:
                            mismatch += 1
                            first_mismatch = first_mismatch or (
                                ridx, key, a[si[key]], b[si[key]])
                            break
                checks.append((mismatch == 0, f"seg {idx}: RC/t_ms rows match source "
                                              f"({src_rows_seg} src / {cr_rows_seg} cr rows, "
                                              f"mismatches={mismatch}"
                                              f"{', first=' + str(first_mismatch) if first_mismatch else ''})"))
                checks.append((src_rows_seg == sinfo["rows"] and cr_rows_seg == sinfo["rows"],
                               f"seg {idx}: rows src={src_rows_seg} cr={cr_rows_seg} "
                               f"want={sinfo['rows']}"))
                seg_rc_match = mismatch == 0
                rc_match_all = rc_match_all and seg_rc_match
                cr_rows_total += cr_rows_seg
            else:
                seg_rc_match = False
                rc_match_all = False
                cr_rows_seg = 0
                checks.append((False, f"seg {idx}: required CSV columns missing: {needed}"))

            cr_info = collect_segment_info(ccsv)
            cr_info["index"] = idx
            cr_info["rc_match"] = seg_rc_match
            cr_seg_infos[-1] = {**cr_seg_infos[-1], **cr_info}
            checks.append((cr_info["rows"] == sinfo["rows"],
                           f"seg {idx}: rows cr={cr_info['rows']} want {sinfo['rows']}"))
            checks.append((cr_info["duration_ms"] == sinfo["duration_ms"],
                           f"seg {idx}: duration_ms cr={cr_info['duration_ms']} "
                           f"want {sinfo['duration_ms']}"))
            checks.append((cr_info["first_t_ms"] == 0,
                           f"seg {idx}: CR t_ms starts at 0 (got {cr_info['first_t_ms']})"))
            cr_end_reason = event_reason(cr_info["events"], "end")
            if sinfo["end_reason"] is not None:
                checks.append((cr_end_reason == sinfo["end_reason"],
                               f"seg {idx}: end_reason cr={cr_end_reason} "
                               f"want {sinfo['end_reason']}"))
            if sinfo["has_pause"]:
                checks.append((has_event(cr_info["events"], "pause"),
                               f"seg {idx}: pause event mirrored"))
            # Per-segment meta detail (closed/csv_file/rows/duration/end_reason/sha).
            if isinstance(cr_detail, list) and idx - 1 < len(cr_detail):
                det = cr_detail[idx - 1]
                checks.append((det.get("index") == idx,
                               f"seg {idx}: detail index={det.get('index')} want {idx}"))
                checks.append((det.get("csv_file") == sinfo["file"],
                               f"seg {idx}: detail csv_file={det.get('csv_file')} "
                               f"want {sinfo['file']}"))
                checks.append((det.get("rows") == sinfo["rows"],
                               f"seg {idx}: detail rows={det.get('rows')} want {sinfo['rows']}"))
                checks.append((det.get("duration_ms") == sinfo["duration_ms"],
                               f"seg {idx}: detail duration_ms={det.get('duration_ms')} "
                               f"want {sinfo['duration_ms']}"))
                if sinfo["end_reason"] is not None:
                    checks.append((det.get("end_reason") == sinfo["end_reason"],
                                   f"seg {idx}: detail end_reason={det.get('end_reason')} "
                                   f"want {sinfo['end_reason']}"))
                checks.append((det.get("closed") is True, f"seg {idx}: detail closed=true"))
                checks.append((det.get("bbl_file") is None,
                               f"seg {idx}: detail bbl_file={det.get('bbl_file')} (cleanroom none)"))
                checks.append((det.get("replay_source_sha256") == sinfo["sha256"],
                               f"seg {idx}: detail replay_source_sha256 matches source segment"))

            # T-207/T-212: начальное состояние АКБ каждого сегмента CR == первой строке BF.
            cr_info_init_soc = cr_info["initial_soc"]
            cr_info_init_vbat = cr_info["initial_vbat"]
            cr_info_init_ibat = cr_info["initial_ibat"]
            cr_info_init_cell = cr_info["initial_cell_v_min"]
            if idx == 1:
                cr_init_soc = cr_info_init_soc
                cr_init_vbat = cr_info_init_vbat
                cr_init_ibat = cr_info_init_ibat
                cr_init_cell = cr_info_init_cell
            if sinfo["initial_soc"] is not None and cr_info_init_soc is not None:
                checks.append((abs(cr_info_init_soc - sinfo["initial_soc"]) <= 0.003,
                               f"seg {idx}: initial soc CR={cr_info_init_soc:.3f} "
                               f"vs source={sinfo['initial_soc']:.3f}"))
            if sinfo["initial_vbat"] is not None and cr_info_init_vbat is not None:
                checks.append((abs(cr_info_init_vbat - sinfo["initial_vbat"]) <= 0.08,
                               f"seg {idx}: initial vbat CR={cr_info_init_vbat:.2f} "
                               f"vs source={sinfo['initial_vbat']:.2f}"))

            # T-208: статусы каждого сегмента по контракту (ARMED|GYRO_OVERFLOW).
            cr_status = summarize_status_rows(ccsv, cheader)
            src_status = summarize_status_rows(scsv_i, sinfo["header"])
            if cr_status is not None:
                cr_status_list.append(cr_status)
                checks.append((cr_status["armed_bit_mismatch_rows"] == 0,
                               f"seg {idx}: CR status ARMED bit matches armed column "
                               f"(mismatches={cr_status['armed_bit_mismatch_rows']})"))
                checks.append((all(k in ("0x00", "0x01", "0x80", "0x81")
                                   for k in cr_status["normalized_hist"]),
                               f"seg {idx}: CR normalized status histogram="
                               f"{cr_status['normalized_hist']}"))
                checks.append((cr_status["literal_0x95_samples"] == 0,
                               f"seg {idx}: CR does not use BF literal 0x95 (base 0x01 -> 0x81, "
                               f"0x95={cr_status['literal_0x95_samples']})"))
                checks.append((
                    cr_status["overflow_samples"] ==
                    cr_status["literal_0x80_samples"] + cr_status["literal_0x81_samples"],
                    f"seg {idx}: CR overflow samples counted by bit 0x80 "
                    f"({cr_status['overflow_samples']} vs 0x80 "
                    f"{cr_status['literal_0x80_samples']} + 0x81 "
                    f"{cr_status['literal_0x81_samples']})"))
            if src_status is not None:
                src_status_list.append(src_status)
                checks.append((src_status["armed_bit_mismatch_rows"] == 0,
                               f"seg {idx}: source status ARMED bit matches armed column "
                               f"(mismatches={src_status['armed_bit_mismatch_rows']})"))
                checks.append((all(k in ("0x00", "0x01", "0x80", "0x81")
                                   for k in src_status["normalized_hist"]),
                               f"seg {idx}: source normalized status histogram="
                               f"{src_status['normalized_hist']}"))
                checks.append((src_status["overflow_samples"] ==
                               sum(v for k, v in src_status["normalized_hist"].items()
                                   if int(k, 0) & FLIGHT_STATUS_GYRO_OVERFLOW),
                               f"seg {idx}: source overflow samples counted by bit 0x80 "
                               f"(ovf={src_status['overflow_samples']}, "
                               f"norm={src_status['normalized_hist']})"))
            sinfo["cr_info"] = cr_info
            sinfo["src_status"] = src_status
            sinfo["cr_status"] = cr_status
            cr_seg_infos[-1]["src_status"] = src_status
            cr_seg_infos[-1]["cr_status"] = cr_status
            del seg_checks_start

        checks.append((cr_meta.get("closed") is True, "meta closed=true"))
        checks.append((cr_meta.get("replay") is True, "meta replay=true"))
        checks.append((cr_meta.get("autotest") is (True if args.autotest else False),
                       "meta autotest flag"))
        checks.append((cr_meta.get("backend") == "cleanroom", "meta backend=cleanroom"))
        checks.append((norm_path(cr_meta.get("replay_of", "")) == norm_path(src_dir),
                       "meta replay_of"))
        checks.append((cr_meta.get("replay_session") == (smeta.get("session_local") or
                                                         scomments.get("session_local") or
                                                         src_dir.name),
                       "meta replay_session"))
        checks.append((cr_meta.get("replay_source_sha256") == src_sha_before,
                       "meta replay_source_sha256"))
        if src_meta_sha_before:
            checks.append((cr_meta.get("replay_source_meta_sha256") == src_meta_sha_before,
                           "meta replay_source_meta_sha256"))
        exp_dur = int(smeta["duration_ms"]) if smeta.get("duration_ms") is not None else \
            src_infos[-1]["duration_ms"]
        checks.append((cr_meta.get("duration_ms") == exp_dur,
                       f"duration_ms={cr_meta.get('duration_ms')} vs {exp_dur} "
                       f"(last segment)"))
        checks.append((cr_meta.get("duration_ms_total") == src_duration_total,
                       f"duration_ms_total={cr_meta.get('duration_ms_total')} vs "
                       f"{src_duration_total}"))
        checks.append((cr_meta.get("rows_total") == src_rows_total,
                       f"rows_total={cr_meta.get('rows_total')} vs {src_rows_total}"))
        checks.append((cr_meta.get("replay_duration_ms") == src_duration_total,
                       f"meta replay_duration_ms={cr_meta.get('replay_duration_ms')} vs "
                       f"{src_duration_total}"))
        checks.append((cr_meta.get("replay_source_segments") == src_segments_count,
                       f"meta replay_source_segments={cr_meta.get('replay_source_segments')} "
                       f"want {src_segments_count}"))
        exp_end = str(smeta.get("end_reason") or (src_infos[-1]["end_reason"] or "disarm"))
        checks.append((cr_meta.get("end_reason") == exp_end,
                       f"end_reason={cr_meta.get('end_reason')} vs {exp_end}"))
        if src_infos[0]["has_pause"]:
            checks.append((has_event(cr_events_all, "pause"), "pause event mirrored"))
        checks.append((cr_meta.get("limit_reached") is False, "meta limit_reached=false"))

    # Source unchanged: SHA всех файлов сессии (CSV/BBL/meta) до и после.
    src_files_after = snapshot_files(src_dir)
    checks.append((src_files_after.get(scsv.name) == src_sha_before,
                   "source flight.csv unchanged"))
    if smeta_path.is_file():
        checks.append((src_files_after.get("meta.json") == src_meta_sha_before,
                       "source meta.json unchanged"))
    checks.append((src_files_after == src_files_before,
                   f"all source files unchanged ({len(src_files_before)} files)"))
    cr_files_after = snapshot_files(cr_sess) if cr_sess is not None else {}

    # Per-segment payload в manifest (T-212).
    source_segments_out = []
    for sinfo in src_infos:
        ci = sinfo.get("cr_info")
        source_segments_out.append({
            "index": sinfo["index"],
            "file": sinfo["file"],
            "sha256": sinfo["sha256"],
            "rows": sinfo["rows"],
            "duration_ms": sinfo["duration_ms"],
            "first_t_ms": sinfo["first_t_ms"],
            "last_t_ms": sinfo["last_t_ms"],
            "end_reason": sinfo["end_reason"],
            "events": sinfo["events"],
            "has_pause": sinfo["has_pause"],
            "bbl_file": sinfo["bbl_file"],
            "bbl_sha256": sinfo["bbl_sha256"],
            "initial_soc": sinfo["initial_soc"],
            "initial_vbat": sinfo["initial_vbat"],
            "initial_ibat": sinfo["initial_ibat"],
            "initial_cell_v_min": sinfo["initial_cell_v_min"],
            "status": sinfo.get("src_status"),
            "cr_file": ci["file"] if ci else None,
            "cr_sha256": cr_seg_infos[sinfo["index"] - 1]["sha256"]
            if sinfo["index"] - 1 < len(cr_seg_infos) else None,
            "cr_rows": ci["rows"] if ci else None,
            "cr_duration_ms": ci["duration_ms"] if ci else None,
            "cr_end_reason": ci["end_reason"] if ci else None,
            "cr_rc_match": ci.get("rc_match") if ci else None,
            "cr_status": sinfo.get("cr_status"),
        })
    cr_segments_out = []
    for cinfo in cr_seg_infos:
        cr_segments_out.append({
            "index": cinfo["index"],
            "file": cinfo["file"],
            "path": cinfo["path"],
            "sha256": cinfo["sha256"],
            "rows": cinfo["rows"],
            "duration_ms": cinfo["duration_ms"],
            "first_t_ms": cinfo["first_t_ms"],
            "last_t_ms": cinfo["last_t_ms"],
            "end_reason": cinfo["end_reason"],
            "events": cinfo["events"],
            "has_pause": cinfo["has_pause"],
            "initial_soc": cinfo["initial_soc"],
            "initial_vbat": cinfo["initial_vbat"],
            "initial_ibat": cinfo["initial_ibat"],
            "initial_cell_v_min": cinfo["initial_cell_v_min"],
            "rc_match": cinfo.get("rc_match"),
            "status": cinfo.get("cr_status"),
        })

    ok = all(c for c, _ in checks)
    for c, d in checks:
        if not c:
            print(f"FAIL {session_name}: {d}", file=sys.stderr)
    return {
        "source": str(src),
        "source_dir": str(src_dir),
        "source_session": session_name,
        "source_preset": src_preset,
        "source_level": src_level,
        "source_duration_ms": src_duration,
        "source_duration_ms_total": src_duration_total,
        "source_rows": smeta.get("rows_total") if smeta.get("rows_total") is not None
        else src_rows_total,
        "source_rows_total": src_rows_total,
        "source_end_reason": src_end_reason,
        "source_events": sevents,
        "source_segments_count": src_segments_count,
        "source_segments": source_segments_out,
        "source_files": src_files_before,
        "source_sha256": src_sha_before,
        "source_meta_sha256": src_meta_sha_before,
        "source_unchanged": src_files_after == src_files_before,
        "source_init_soc": src_init_soc,
        "source_init_vbat": src_init_vbat,
        "source_init_ibat": src_init_ibat,
        "source_init_cell_v_min": src_init_cell,
        "source_status": merge_status_summaries(
            [s.get("src_status") for s in src_infos]),
        "cr_output_dir": str(cr_sess) if cr_sess else None,
        "cr_segments_count": len(cr_seg_csvs),
        "cr_segments": cr_segments_out,
        "cr_files": cr_files_after,
        "cr_rows": cr_rows_total,
        "cr_init_soc": cr_init_soc,
        "cr_init_vbat": cr_init_vbat,
        "cr_init_ibat": cr_init_ibat,
        "cr_init_cell_v_min": cr_init_cell,
        "cr_status": merge_status_summaries([c.get("cr_status") for c in cr_seg_infos]),
        "cr_events": cr_events_all,
        "cr_crash_count": count_events(cr_events_all, "crash"),
        "cr_respawn_count": count_events(cr_events_all, "respawn"),
        "cr_meta": cr_meta,
        "rc_match": rc_match_all,
        "cmd": cmd,
        "started_utc": started,
        "finished_utc": finished,
        "returncode": rc,
        "timeout": args.timeout,
        "ok": ok,
        "checks": [{"ok": bool(c), "desc": d} for c, d in checks],
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Replay BF flight logs in cleanroom")
    ap.add_argument("sources", nargs="*", help="BF session dir or flight.csv")
    ap.add_argument("--source-dir", action="append", default=[],
                    help="каталог с сессиями BF (подкаталоги с flight.csv)")
    ap.add_argument("--cr-bin", default="",
                    help="путь к cleanroom mt_app.exe (по умолчанию — свежий output/build/.../cleanroom)")
    ap.add_argument("--out", default=str(DEFAULT_OUT), help="корневой output-каталог replay")
    ap.add_argument("--preset", default="", help="явный --preset для переопределения")
    ap.add_argument("--level", default="", help="явный --level для переопределения")
    ap.add_argument("--autotest", action="store_true", help="передать --autotest в CR-лог")
    ap.add_argument("--timeout", type=int, default=300, help="таймаут на один лог, с")
    args = ap.parse_args()

    if args.cr_bin:
        cr_bin = Path(args.cr_bin).resolve()
    else:
        cr_bin = (latest_output_cr_bin() or DEFAULT_CR_BIN).resolve()
    if not cr_bin.is_file():
        print(f"ERROR: CR binary not found: {cr_bin}", file=sys.stderr)
        return 2
    cr_bin_sha256 = sha256_file(cr_bin)
    print(f"CR_BIN {cr_bin} sha256={cr_bin_sha256}", flush=True)
    out_root = Path(args.out).resolve()
    out_root.mkdir(parents=True, exist_ok=True)
    sources = discover_sources(list(args.sources), list(args.source_dir))
    if not sources:
        print("ERROR: no replay sources", file=sys.stderr)
        return 2

    runs = []
    for src in sources:
        print(f"REPLAY {src} ...", flush=True)
        res = run_one(cr_bin, out_root, src, args)
        print(f"  {'OK' if res['ok'] else 'FAIL'} rc={res['returncode']} "
              f"rows={res['cr_rows']} segs={res['source_segments_count']} "
              f"out={res['cr_output_dir']}", flush=True)
        runs.append(res)
    manifest = {
        "generated_by": "scripts/replay_bf_log_in_cr.py",
        "generated_utc": now_utc(),
        "cr_bin": str(cr_bin),
        "cr_bin_sha256": cr_bin_sha256,
        "out_root": str(out_root),
        "sources_count": len(sources),
        "all_ok": all(r["ok"] for r in runs),
        "status_contract": STATUS_CONTRACT,
        "runs": runs,
    }
    mp = out_root / "manifest.json"
    mp.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"MANIFEST {mp} all_ok={manifest['all_ok']} cr_bin_sha256={manifest['cr_bin_sha256']}")
    return 0 if manifest["all_ok"] else 1


if __name__ == "__main__":
    sys.exit(main())

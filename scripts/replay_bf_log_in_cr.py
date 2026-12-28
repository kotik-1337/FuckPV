#!/usr/bin/env python3
"""replay_bf_log_in_cr.py — T-200: пакетный replay ручных BF-логов в cleanroom.

Запускает cleanroom `mt_app.exe` с `--replay-log <session-dir|flight.csv>`,
проверяет созданный CR-лог (replay-маркеры, hash источника, closed=true,
совпадение длительности/строк/RC AETR/событий) и формирует manifest.json.
Исходные BF-логи только читаются и не изменяются. Только stdlib Python.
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


def source_paths(src: Path) -> tuple[Path, Path | None, str]:
    if src.is_dir():
        sdir = src
        scsv = src / "flight.csv"
        meta = src / "meta.json"
        return scsv, (meta if meta.is_file() else None), sdir.name
    sdir = src.parent
    meta = sdir / "meta.json"
    return src, (meta if meta.is_file() else None), sdir.name


def run_one(cr_bin: Path, out_root: Path, src: Path, args) -> dict:
    scsv, smeta_path, dir_name = source_paths(src)
    smeta = read_meta(scsv.parent)
    scomments, sevents, sheader = read_comments(scsv)
    session_name = smeta.get("session_local") or scomments.get("session_local") or dir_name
    session_name = safe_name(str(session_name))
    src_sha_before = sha256_file(scsv)
    src_meta_sha_before = sha256_file(smeta_path) if smeta_path else ""
    src_dir = scsv.parent
    src_duration = smeta.get("duration_ms")
    src_end_reason = smeta.get("end_reason")
    src_preset = smeta.get("preset") or scomments.get("preset", "")
    src_level = smeta.get("level") or scomments.get("level", "")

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

    after = {p.name for p in out_dir.iterdir() if p.is_dir() and (p / "meta.json").is_file() or
             (p.is_dir() and (p / "flight.csv").is_file())}
    # after-фильтр: сессии с meta.json (частичные без meta тоже считаем новыми)
    after_meta = {p.name for p in out_dir.iterdir() if p.is_dir() and (p / "meta.json").is_file()}
    new_dirs = sorted(after_meta - before)
    cr_sess = (out_dir / new_dirs[0]) if new_dirs else None
    checks: list[tuple[bool, str]] = []
    checks.append((rc == 0, f"exit code {rc}"))
    checks.append((len(new_dirs) == 1, f"new CR sessions={len(new_dirs)} (want 1)"))
    checks.append(("mt_app: REPLAY_LOAD" in out, "stdout REPLAY_LOAD"))
    checks.append(("mt_app: REPLAY_START" in out, "stdout REPLAY_START"))
    checks.append(("mt_app: REPLAY_END" in out, "stdout REPLAY_END"))

    cr_meta: dict = {}
    cr_rows = 0
    cr_events: list[str] = []
    cr_comments: dict[str, str] = {}
    rc_match = False
    src_rows = 0
    src_first = read_first_row(scsv, sheader)
    src_init_soc = first_row_num(src_first, "soc")
    src_init_vbat = first_row_num(src_first, "vbat")
    src_init_ibat = first_row_num(src_first, "ibat")
    src_init_cell = first_row_num(src_first, "cell_v_min")
    cr_init_soc = None
    cr_init_vbat = None
    cr_init_ibat = None
    cr_init_cell = None
    src_status = summarize_status_rows(scsv, sheader)
    cr_status = None
    if cr_sess is not None:
        cr_meta = read_meta(cr_sess)
        ccsv = cr_sess / "flight.csv"
        checks.append((ccsv.is_file(), "CR flight.csv exists"))
        if ccsv.is_file():
            cr_comments, cr_events, cheader = read_comments(ccsv)
            checks.append((cheader == sheader, "CSV columns match source"))
            checks.append((cr_comments.get("replay") == "true", "CSV # replay=true"))
            checks.append((norm_path(cr_comments.get("replay_of", "")) == norm_path(src_dir),
                           "CSV replay_of"))
            checks.append((cr_comments.get("replay_source_sha256", "") == src_sha_before,
                           "CSV replay_source_sha256"))
            checks.append((cr_comments.get("autotest") == ("1" if args.autotest else None),
                           "CSV autotest marker"))
            # Streaming RC compare + counts.
            si = {name: i for i, name in enumerate(sheader)}
            needed = ["t_ms", "rc_a", "rc_e", "rc_t", "rc_r"]
            if all(k in si for k in needed):
                mismatch = 0
                first_mismatch = None
                for idx, (a, b) in enumerate(zip_longest(iter_rows(scsv, sheader),
                                                          iter_rows(ccsv, cheader))):
                    if a is None or b is None:
                        mismatch += 1
                        first_mismatch = first_mismatch or (idx, "row-count")
                        break
                    src_rows = idx + 1
                    cr_rows = idx + 1
                    for key in needed:
                        if a[si[key]] != b[si[key]]:
                            mismatch += 1
                            first_mismatch = first_mismatch or (idx, key, a[si[key]], b[si[key]])
                            break
                checks.append((mismatch == 0, f"RC/t_ms rows match source "
                                              f"({src_rows} rows, mismatches={mismatch}"
                                              f"{', first=' + str(first_mismatch) if first_mismatch else ''})"))
                rc_match = mismatch == 0
            else:
                checks.append((False, f"required CSV columns missing: {needed}"))
            checks.append((cr_rows == (smeta.get("rows_total") or cr_rows), f"rows={cr_rows} vs meta rows_total"))
            # T-207: начальное состояние АКБ CR должно совпадать с первой строкой BF-лога.
            cr_first = read_first_row(ccsv, cheader)
            cr_init_soc = first_row_num(cr_first, "soc")
            cr_init_vbat = first_row_num(cr_first, "vbat")
            cr_init_ibat = first_row_num(cr_first, "ibat")
            cr_init_cell = first_row_num(cr_first, "cell_v_min")
            if src_init_soc is not None and cr_init_soc is not None:
                checks.append((abs(cr_init_soc - src_init_soc) <= 0.003,
                               f"initial soc CR={cr_init_soc:.3f} vs source={src_init_soc:.3f}"))
            if src_init_vbat is not None and cr_init_vbat is not None:
                checks.append((abs(cr_init_vbat - src_init_vbat) <= 0.08,
                               f"initial vbat CR={cr_init_vbat:.2f} vs source={src_init_vbat:.2f}"))
            # T-208: статус CR сравнивается по контракту (ARMED|GYRO_OVERFLOW, overflow по 0x80).
            cr_status = summarize_status_rows(ccsv, cheader)
            if cr_status is not None:
                checks.append((cr_status["armed_bit_mismatch_rows"] == 0,
                               "CR status ARMED bit matches armed column "
                               f"(mismatches={cr_status['armed_bit_mismatch_rows']})"))
                checks.append((all(k in ("0x00", "0x01", "0x80", "0x81")
                                   for k in cr_status["normalized_hist"]),
                               f"CR normalized status histogram={cr_status['normalized_hist']}"))
                checks.append((cr_status["literal_0x95_samples"] == 0,
                               "CR does not use BF literal 0x95 (base 0x01 -> 0x81, "
                               f"0x95={cr_status['literal_0x95_samples']})"))
                checks.append((
                    cr_status["overflow_samples"] ==
                    cr_status["literal_0x80_samples"] + cr_status["literal_0x81_samples"],
                    "CR overflow samples counted by bit 0x80 "
                    f"({cr_status['overflow_samples']} vs 0x80 "
                    f"{cr_status['literal_0x80_samples']} + 0x81 "
                    f"{cr_status['literal_0x81_samples']})"))
        if src_status is not None:
            checks.append((src_status["armed_bit_mismatch_rows"] == 0,
                           "source status ARMED bit matches armed column "
                           f"(mismatches={src_status['armed_bit_mismatch_rows']})"))
            # T-212: новые BF-логи используют 0x00/0x80/0x01/... (disarmed+overflow
            # 0x80/0x90) без legacy 0x15/0x95; валидируем нормализованный контракт
            # 0x81 (ARMED|GYRO_OVERFLOW), literal 0x95 не обязателен.
            checks.append((all(k in ("0x00", "0x01", "0x80", "0x81")
                               for k in src_status["normalized_hist"]),
                           f"source normalized status histogram="
                           f"{src_status['normalized_hist']}"))
            checks.append((src_status["overflow_samples"] ==
                           sum(v for k, v in src_status["normalized_hist"].items()
                               if int(k, 0) & FLIGHT_STATUS_GYRO_OVERFLOW),
                           "source overflow samples counted by bit 0x80 "
                           f"(ovf={src_status['overflow_samples']}, "
                           f"norm={src_status['normalized_hist']})"))
        checks.append((cr_meta.get("closed") is True, "meta closed=true"))
        checks.append((cr_meta.get("replay") is True, "meta replay=true"))
        checks.append((cr_meta.get("autotest") is (True if args.autotest else False),
                       "meta autotest flag"))
        checks.append((cr_meta.get("backend") == "cleanroom", "meta backend=cleanroom"))
        checks.append((norm_path(cr_meta.get("replay_of", "")) == norm_path(src_dir),
                       "meta replay_of"))
        checks.append((cr_meta.get("replay_session") == (smeta.get("session_local") or
                                                         scomments.get("session_local") or dir_name),
                       "meta replay_session"))
        checks.append((cr_meta.get("replay_source_sha256") == src_sha_before,
                       "meta replay_source_sha256"))
        if src_meta_sha_before:
            checks.append((cr_meta.get("replay_source_meta_sha256") == src_meta_sha_before,
                           "meta replay_source_meta_sha256"))
        exp_dur = int(smeta.get("duration_ms") or smeta.get("rows_total", 1) - 1)
        checks.append((cr_meta.get("duration_ms") == exp_dur,
                       f"duration_ms={cr_meta.get('duration_ms')} vs {exp_dur}"))
        exp_end = str(smeta.get("end_reason") or "disarm")
        checks.append((cr_meta.get("end_reason") == exp_end,
                       f"end_reason={cr_meta.get('end_reason')} vs {exp_end}"))
        if "pause" in sevents:
            checks.append(("pause" in cr_events, "pause event mirrored"))
        checks.append((cr_meta.get("segments") == 1, "meta segments=1"))
        checks.append((cr_meta.get("limit_reached") is False, "meta limit_reached=false"))
    # Source unchanged.
    src_sha_after = sha256_file(scsv)
    checks.append((src_sha_after == src_sha_before, "source flight.csv unchanged"))
    if smeta_path:
        src_meta_sha_after = sha256_file(smeta_path)
        checks.append((src_meta_sha_after == src_meta_sha_before, "source meta.json unchanged"))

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
        "source_rows": smeta.get("rows_total") or src_rows,
        "source_end_reason": src_end_reason,
        "source_events": sevents,
        "source_sha256": src_sha_before,
        "source_meta_sha256": src_meta_sha_before,
        "source_unchanged": src_sha_after == src_sha_before,
        "source_init_soc": src_init_soc,
        "source_init_vbat": src_init_vbat,
        "source_init_ibat": src_init_ibat,
        "source_init_cell_v_min": src_init_cell,
        "source_status": src_status,
        "cr_output_dir": str(cr_sess) if cr_sess else None,
        "cr_rows": cr_rows,
        "cr_init_soc": cr_init_soc,
        "cr_init_vbat": cr_init_vbat,
        "cr_init_ibat": cr_init_ibat,
        "cr_init_cell_v_min": cr_init_cell,
        "cr_status": cr_status,
        "cr_events": cr_events,
        "cr_crash_count": count_events(cr_events, "crash"),
        "cr_respawn_count": count_events(cr_events, "respawn"),
        "cr_meta": cr_meta,
        "rc_match": rc_match,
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
              f"rows={res['cr_rows']} out={res['cr_output_dir']}", flush=True)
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

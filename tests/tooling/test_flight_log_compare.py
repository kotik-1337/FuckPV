#!/usr/bin/env python3
"""test_flight_log_compare.py — T-151: самотест парсера .bbl и сравнения CSV.

Синтезирует .bbl в формате Betaflight Blackbox 4.5.x (Data version 2) кодером
scripts/compare_flight_log_bb.py (или его инлайн-копией), пишет парный CSV,
проверяет восстановление всех полей (gyroADC, rcCommand, motor, P-предикторы,
E-события, S-кадры) и метрики сравнения. Также проверяет парсер на реальном
фикстурном .bbl (если передан --fixture).

Зависимости: только stdlib Python 3.11+.
"""
from __future__ import annotations

import argparse
import importlib.util
import math
import random
import struct
import sys
from pathlib import Path


def load_module(script: Path):
    spec = importlib.util.spec_from_file_location("compare_flight_log_bb", script)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)  # type: ignore[union-attr]
    return mod


def uvb(v: int) -> bytes:
    out = bytearray()
    while v > 127:
        out.append((v & 0x7F) | 0x80)
        v >>= 7
    out.append(v)
    return bytes(out)


def svb(v: int) -> bytes:
    z = (v << 1) if v >= 0 else ((-v - 1) << 1) | 1
    return uvb(z)


def tag2_3s32(vals) -> bytes:
    # упрощённый кодер: только 32-bit variant (как BF для больших дельт)
    sel2 = 0
    payload = bytearray()
    for x in (2, 1, 0):
        v = vals[x]
        if -128 <= v < 128:
            n = 1
        elif -32768 <= v < 32768:
            n = 2
        elif -8388608 <= v < 8388608:
            n = 3
        else:
            n = 4
        sel2 = (sel2 << 2) | (n - 1)
    out = bytearray()
    out.append(0xC0 | sel2)
    for x in range(3):
        n = ((sel2 >> (2 * x)) & 3) + 1
        out.extend((vals[x] & ((1 << (8 * n)) - 1)).to_bytes(n, "little"))
    return bytes(out)


def tag8_4s16(vals) -> bytes:
    selector = 0
    for x in (3, 2, 1, 0):
        v = vals[x]
        selector <<= 2
        if v == 0:
            selector |= 0
        elif -8 <= v < 8:
            selector |= 1
        elif -128 <= v < 128:
            selector |= 2
        else:
            selector |= 3
    out = bytearray([selector])
    nib = 0
    buf = 0
    for x in range(4):
        kind = (selector >> (2 * x)) & 3
        v = vals[x]
        if kind == 0:
            continue
        if kind == 1:
            if nib == 0:
                buf = (v & 0x0F) << 4
                nib = 1
            else:
                out.append(buf | (v & 0x0F))
                nib = 0
        elif kind == 2:
            if nib == 0:
                out.append(v & 0xFF)
            else:
                out.append(buf | ((v >> 4) & 0x0F))
                buf = (v & 0x0F) << 4
        else:
            if nib == 0:
                out.append((v >> 8) & 0xFF)
                out.append(v & 0xFF)
            else:
                out.append(buf | ((v >> 12) & 0x0F))
                out.append((v >> 4) & 0xFF)
                buf = (v & 0x0F) << 4
    if nib == 1:
        out.append(buf)
    return bytes(out)


def tag8_8svb(vals) -> bytes:
    if len(vals) == 1:
        return svb(vals[0])
    header = 0
    for i, v in enumerate(vals):
        if v != 0:
            header |= 1 << i
    out = bytearray([header])
    for v in vals:
        if v != 0:
            out.extend(svb(v))
    return bytes(out)


def synth_bbl(n_frames=400, seed=7, high_res=1, fields_variant="full"):
    """Синтезирует .bbl с полями как в реальном логе BF (без debug/mag/baro)."""
    rnd = random.Random(seed)
    names = [
        "loopIteration", "time", "axisP[0]", "axisP[1]", "axisP[2]",
        "axisI[0]", "axisI[1]", "axisI[2]", "axisD[0]", "axisD[1]", "axisD[2]",
        "axisF[0]", "axisF[1]", "axisF[2]",
        "rcCommand[0]", "rcCommand[1]", "rcCommand[2]", "rcCommand[3]",
        "setpoint[0]", "setpoint[1]", "setpoint[2]", "setpoint[3]",
        "vbatLatest", "amperageLatest", "rssi",
        "gyroADC[0]", "gyroADC[1]", "gyroADC[2]",
        "gyroUnfilt[0]", "gyroUnfilt[1]", "gyroUnfilt[2]",
        "accSmooth[0]", "accSmooth[1]", "accSmooth[2]",
        "motor[0]", "motor[1]", "motor[2]", "motor[3]",
        "eRPM[0]", "eRPM[1]", "eRPM[2]", "eRPM[3]",
    ]
    signed = [0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 0,
              1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0]
    ipred = [0] * len(names)
    ienc = [1, 1] + [0] * (len(names) - 2)
    # vbat, motors: как в BF
    ienc[names.index("vbatLatest")] = 3
    ipred[names.index("vbatLatest")] = 9
    ienc[names.index("motor[0]")] = 1
    ipred[names.index("motor[0]")] = 11
    for i in range(1, 4):
        ipred[names.index(f"motor[{i}]")] = 5
    ppred = []
    penc = []
    for nm in names:
        if nm == "loopIteration":
            ppred.append(6); penc.append(9)
        elif nm == "time":
            ppred.append(2); penc.append(0)
        elif nm.startswith(("gyroADC", "gyroUnfilt", "accSmooth", "motor")):
            ppred.append(3); penc.append(0)
        elif nm.startswith("axisI"):
            ppred.append(1); penc.append(7)
        elif nm.startswith(("rcCommand", "setpoint")):
            ppred.append(1); penc.append(8)
        elif nm in ("vbatLatest", "amperageLatest", "rssi"):
            ppred.append(1); penc.append(6)
        else:
            ppred.append(1); penc.append(0)
    s_names = ["flightModeFlags", "stateFlags", "failsafePhase", "rxSignalReceived",
               "rxFlightChannelsValid"]
    out = bytearray()
    out += b"H Product:Blackbox flight data recorder by Nicholas Sherlock\n"
    out += b"H Data version:2\n"
    out += ("H Field I name:" + ",".join(names) + "\n").encode()
    out += ("H Field I signed:" + ",".join(str(x) for x in signed) + "\n").encode()
    out += ("H Field I predictor:" + ",".join(str(x) for x in ipred) + "\n").encode()
    out += ("H Field I encoding:" + ",".join(str(x) for x in ienc) + "\n").encode()
    out += ("H Field P predictor:" + ",".join(str(x) for x in ppred) + "\n").encode()
    out += ("H Field P encoding:" + ",".join(str(x) for x in penc) + "\n").encode()
    out += ("H Field S name:" + ",".join(s_names) + "\n").encode()
    out += b"H Field S signed:0,0,0,0,0\n"
    out += b"H Field S predictor:0,0,0,0,0\n"
    out += b"H Field S encoding:1,1,7,7,7\n"
    out += b"H Firmware type:Cleanflight\n"
    out += b"H Firmware revision:Betaflight 4.5.1 (4.5.1) SITL\n"
    out += b"H Firmware date:Dec 16 2026 00:00:00\n"
    out += b"H Log start datetime:0000-01-01T00:00:00.000+00:00\n"
    out += b"H I interval:256\nH P interval:4\nH P ratio:64\n"
    out += b"H minthrottle:1000\nH maxthrottle:2000\nH motorOutput:1000,2000\n"
    out += b"H gyro_scale:0x3f800000\n"
    out += b"H vbatref:2500\nH looptime:125\n"
    out += ("H blackbox_high_resolution:%d\n" % high_res).encode()
    out += ("H rates:67,67,67\n").encode()
    # генерация данных
    time_us = 0
    gyro = [0, 0, 0]
    gyro_unf = [0, 0, 0]
    acc = [0, 0, 0]
    motor = [1100, 1100, 1100, 1100]
    erpm = [1000, 1000, 1000, 1000]
    rc = [0, 0, 0, 1300]
    sp = [0, 0, 0, 1300]
    pidp = [0, 0, 0]
    pidi = [0, 0, 0]
    pidd = [0, 0, 0]
    pidf = [0, 0, 0]
    vbat = 2500
    amp = 500
    rssi = 50
    prev = None
    hist = [None, None]  # prev1, prev2 (P-состояние по именам)
    # гистограмма для проверки
    for k in range(n_frames):
        if k > 0:
            time_us += 1000
        # желаемые значения
        t_s = time_us / 1e6
        roll_dps = 50.0 * math.sin(2 * math.pi * 1.5 * t_s)  # 1.5 Гц, 50 dps -> *10 highres
        pitch_dps = 10.0 * math.sin(2 * math.pi * 0.7 * t_s)
        yaw_dps = 5.0 * math.sin(2 * math.pi * 0.3 * t_s)
        gyro = [int(round(roll_dps * 10 * high_res / 10)),
                int(round(pitch_dps * 10 * high_res / 10)),
                int(round(yaw_dps * 10 * high_res / 10))]
        # гироскопы в BF пишутся умноженными на scale (10 при high_res)
        scale = 10 if high_res else 1
        gyro = [int(round(roll_dps * scale)), int(round(pitch_dps * scale)),
                int(round(yaw_dps * scale))]
        gyro_unf = [g + rnd.randint(-5, 5) for g in gyro]
        acc = [int(round(900 * math.sin(2 * math.pi * 0.5 * t_s))) + rnd.randint(-2, 2),
               int(round(300 * math.cos(2 * math.pi * 0.5 * t_s))),
               2048]
        motor = [int(1100 + 100 * math.sin(2 * math.pi * 1.5 * t_s + i * 1.57)) for i in range(4)]
        erpm = [m * 10 for m in motor]
        rc = [int(round(roll_dps * 10 * scale)), int(round(pitch_dps * 10 * scale)),
              int(round(yaw_dps * 10 * scale)),
              int(round((1300 + 50 * math.sin(2 * math.pi * 0.2 * t_s)) * scale))]
        sp = [int(rc[0]), int(rc[1]), int(rc[2]), int(rc[3])]
        pidp = [int(rc[0] / 10) + i for i in range(3)]
        pidi = [pidi[i] + (1 if k % 3 == 0 else 0) for i in range(3)]
        pidd = [int(5 * math.sin(t_s * 6.0)) + i for i in range(3)]
        pidf = [int(rc[0] / 20) + i for i in range(3)]
        vbat = 2500 - k // 10
        amp = 500 + k
        rssi = 50 + (k % 5)
        cur = {
            "loopIteration": k, "time": time_us,
            "axisP[0]": pidp[0], "axisP[1]": pidp[1], "axisP[2]": pidp[2],
            "axisI[0]": pidi[0], "axisI[1]": pidi[1], "axisI[2]": pidi[2],
            "axisD[0]": pidd[0], "axisD[1]": pidd[1], "axisD[2]": pidd[2],
            "axisF[0]": pidf[0], "axisF[1]": pidf[1], "axisF[2]": pidf[2],
            "rcCommand[0]": rc[0], "rcCommand[1]": rc[1], "rcCommand[2]": rc[2],
            "rcCommand[3]": rc[3],
            "setpoint[0]": sp[0], "setpoint[1]": sp[1], "setpoint[2]": sp[2],
            "setpoint[3]": sp[3],
            "vbatLatest": vbat, "amperageLatest": amp, "rssi": rssi,
            "gyroADC[0]": gyro[0], "gyroADC[1]": gyro[1], "gyroADC[2]": gyro[2],
            "gyroUnfilt[0]": gyro_unf[0], "gyroUnfilt[1]": gyro_unf[1],
            "gyroUnfilt[2]": gyro_unf[2],
            "accSmooth[0]": acc[0], "accSmooth[1]": acc[1], "accSmooth[2]": acc[2],
            "motor[0]": motor[0], "motor[1]": motor[1], "motor[2]": motor[2],
            "motor[3]": motor[3],
            "eRPM[0]": erpm[0], "eRPM[1]": erpm[1], "eRPM[2]": erpm[2], "eRPM[3]": erpm[3],
        }
        if k == 0:
            # I-кадр
            out += b"I"
            out += uvb(cur["loopIteration"])
            out += uvb(cur["time"])
            for nm in ("axisP[0]", "axisP[1]", "axisP[2]", "axisI[0]", "axisI[1]", "axisI[2]",
                       "axisD[0]", "axisD[1]", "axisD[2]", "axisF[0]", "axisF[1]", "axisF[2]"):
                out += svb(cur[nm])
            out += svb(cur["rcCommand[0]"]) + svb(cur["rcCommand[1]"]) + svb(cur["rcCommand[2]"])
            out += uvb(cur["rcCommand[3]"])
            for nm in ("setpoint[0]", "setpoint[1]", "setpoint[2]", "setpoint[3]"):
                out += svb(cur[nm])
            out += uvb((2500 - cur["vbatLatest"]) & 0x3FFF)
            out += svb(cur["amperageLatest"])
            out += uvb(cur["rssi"])
            for nm in ("gyroADC[0]", "gyroADC[1]", "gyroADC[2]", "gyroUnfilt[0]",
                       "gyroUnfilt[1]", "gyroUnfilt[2]", "accSmooth[0]", "accSmooth[1]",
                       "accSmooth[2]"):
                out += svb(cur[nm])
            out += uvb(cur["motor[0]"] - 1000)
            for i in range(1, 4):
                out += svb(cur[f"motor[{i}]"] - cur["motor[0]"])
            for i in range(4):
                out += uvb(cur[f"eRPM[{i}]"])
            hist = [dict(cur), dict(cur)]
            prev = cur
        else:
            out += b"P"
            dt = cur["time"] - 2 * hist[0]["time"] + hist[1]["time"]
            out += svb(dt)
            for a in range(3):
                out += svb(cur[f"axisP[{a}]"] - hist[0][f"axisP[{a}]"])
            d = [cur[f"axisI[{a}]"] - hist[0][f"axisI[{a}]"] for a in range(3)]
            out += tag2_3s32(d)
            for a in range(3):
                out += svb(cur[f"axisD[{a}]"] - hist[0][f"axisD[{a}]"])
            for a in range(3):
                out += svb(cur[f"axisF[{a}]"] - hist[0][f"axisF[{a}]"])
            d = [cur[f"rcCommand[{a}]"] - hist[0][f"rcCommand[{a}]"] for a in range(4)]
            out += tag8_4s16(d)
            d = [cur[f"setpoint[{a}]"] - hist[0][f"setpoint[{a}]"] for a in range(4)]
            out += tag8_4s16(d)
            opt = [
                cur["vbatLatest"] - hist[0]["vbatLatest"],
                cur["amperageLatest"] - hist[0]["amperageLatest"],
                cur["rssi"] - hist[0]["rssi"],
            ]
            out += tag8_8svb(opt)
            for nm in ("gyroADC[0]", "gyroADC[1]", "gyroADC[2]", "gyroUnfilt[0]",
                       "gyroUnfilt[1]", "gyroUnfilt[2]", "accSmooth[0]", "accSmooth[1]",
                       "accSmooth[2]"):
                # C-деление: усечение к нулю
                s = hist[0][nm] + hist[1][nm]
                pred = int(s / 2) if s >= 0 else -int((-s) / 2)
                out += svb(cur[nm] - pred)
            for i in range(4):
                nm = f"motor[{i}]"
                s = hist[0][nm] + hist[1][nm]
                pred = int(s / 2) if s >= 0 else -int((-s) / 2)
                out += svb(cur[nm] - pred)
            for i in range(4):
                out += svb(cur[f"eRPM[{i}]"] - hist[0][f"eRPM[{i}]"])
            hist = [dict(cur), hist[0]]
        # S-кадр и события на некоторых кадрах
        if k == 0:
            out += b"S" + uvb(1) + uvb(0) + tag2_3s32([0, 1, 1])
            out += b"E" + bytes([30]) + uvb(0x20000000) + uvb(0)
        if k == 50:
            out += b"E" + bytes([0]) + uvb(time_us)  # SYNC_BEEP
        if k == n_frames - 1:
            out += b"E" + bytes([255]) + b"End of log\x00"
        last = cur
    return bytes(out), last, names


def write_csv_paired(path: Path, last: dict, n_frames: int, high_res: int, lag_ms=0.0):
    """CSV по данным синтетического полёта (те же значения, что в .bbl)."""
    rows = []
    for k in range(n_frames):
        t_ms = k
        t_s = (k * 1000) / 1e6
        t_eff = (k * 1000 + lag_ms * 1000) / 1e6
        roll_dps = 50.0 * math.sin(2 * math.pi * 1.5 * t_eff)
        pitch_dps = 10.0 * math.sin(2 * math.pi * 0.7 * t_eff)
        yaw_dps = 5.0 * math.sin(2 * math.pi * 0.3 * t_eff)
        scale = 10 if high_res else 1
        # CSV: rad/s FRD; BB: sensor frame (знаки +1,-1,-1) deg/s * scale
        rc_a = int(round(roll_dps * 10)) if scale == 10 else int(round(roll_dps * 10))
        rc_e = int(round(pitch_dps * 10))
        rc_r = int(round(yaw_dps * 10))
        rc_t = int(1300 + 50 * math.sin(2 * math.pi * 0.2 * t_eff))
        vbat = 22.2 - 0.2 * math.sin(2 * math.pi * 0.2 * t_eff)
        rows.append(
            f"{t_ms},2026-01-01T00:00:{k % 60:02d}.000Z,{1767225600000 + t_ms},"
            f"{1500 + int(rc_a)},{1500 + int(rc_e)},{rc_t},{1500 + int(rc_r)},"
            f"{roll_dps * math.pi / 180:.5f},{-pitch_dps * math.pi / 180:.5f},"
            f"{-yaw_dps * math.pi / 180:.5f},1,0x00000005,0.1,0.1,0.1,0.1,2047,2047,2047,2047,"
            f"{vbat:.2f},12.50,{vbat / 6.0:.3f},0.900"
        )
    header = ("# format_version=1\n# sample_rate_hz=1000\n# timezone=UTC\n"
              "# local_timezone_offset_min=0\n"
              "t_ms,wall_time,wall_ms,rc_a,rc_e,rc_t,rc_r,roll,pitch,yaw,armed,status,"
              "m0,m1,m2,m3,dshot0,dshot1,dshot2,dshot3,vbat,ibat,cell_v_min,soc\n")
    path.write_text(header + "\n".join(rows) + "\n", encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--script", required=True)
    ap.add_argument("--fixture", default=None)
    ap.add_argument("--workdir", required=True)
    args = ap.parse_args()
    mod = load_module(Path(args.script))
    work = Path(args.workdir)
    work.mkdir(parents=True, exist_ok=True)
    checks = 0
    fails = 0

    def chk(cond, msg):
        nonlocal checks, fails
        checks += 1
        if not cond:
            fails += 1
            print("FAIL:", msg, file=sys.stderr)

    # 1) Синтетический .bbl high_res=1
    n_frames = 1600
    bbl_bytes, last, names = synth_bbl(n_frames, seed=7, high_res=1)
    bbl_path = work / "synth_hr.bbl"
    bbl_path.write_bytes(bbl_bytes)
    logs = mod.parse_bbl(bbl_bytes)
    chk(len(logs) == 1, f"bbl logs={len(logs)}")
    if logs:
        lg = logs[0]
        chk(len(lg.frames) == n_frames, f"bbl frames={len(lg.frames)}")
        chk(len(lg.fields_i) == len(names), "fields count")
        f0 = lg.frames[0]
        f1 = lg.frames[1]
        fl = lg.frames[-1]
        chk(f0["time"] == 0 and f1["time"] == 1000, f"time I/P {f0['time']},{f1['time']}")
        # сверка последнего кадра с ожидаемым
        chk(fl["gyroADC[0]"] == last["gyroADC[0]"], f"gyroADC0 last {fl['gyroADC[0]']} vs {last['gyroADC[0]']}")
        chk(fl["rcCommand[3]"] == last["rcCommand[3]"], f"rcCommand3 last {fl['rcCommand[3]']} vs {last['rcCommand[3]']}")
        chk(fl["motor[2]"] == last["motor[2]"], f"motor2 last {fl['motor[2]']} vs {last['motor[2]']}")
        chk(fl["axisI[1]"] == last["axisI[1]"], f"axisI1 last {fl['axisI[1]']} vs {last['axisI[1]']}")
        chk(fl["vbatLatest"] == last["vbatLatest"], f"vbat last {fl['vbatLatest']} vs {last['vbatLatest']}")
        chk(fl["amperageLatest"] == last["amperageLatest"], "amperage last")
        chk(fl["rssi"] == last["rssi"], "rssi last")
        chk(any(e[0] == "sync_beep" for e in lg.events), "sync_beep event")
        chk(any(e[0] == "flightmode" for e in lg.events), "flightmode event")
        chk(any(e[0] == "log_end" for e in lg.events), "log_end event")
        chk(lg.slow.get("flightModeFlags") == 1, "slow frame")

    # 2) Сравнение с парным CSV (lag 0)
    csv_path = work / "synth.csv"
    write_csv_paired(csv_path, last, n_frames, high_res=1)
    class A:
        align = False
        max_lag_ms = 20.0
        gyro_sign = [1.0, -1.0, -1.0]
    rep = mod.compare(csv_path, bbl_path, A())
    ch = rep["channels"]
    chk("gyro_roll" in ch and ch["gyro_roll"]["rms"] < 0.01, f"gyro_roll rms {ch.get('gyro_roll')}")
    chk("gyro_pitch" in ch and ch["gyro_pitch"]["rms"] < 0.01, "gyro_pitch rms")
    chk("gyro_yaw" in ch and ch["gyro_yaw"]["rms"] < 0.01, "gyro_yaw rms")
    chk("rc_a" in ch and ch["rc_a"]["max"] <= 1.0, "rc_a near equal")
    chk("rc_e" in ch and ch["rc_e"]["max"] <= 1.0, "rc_e near equal")
    chk("rc_t" in ch and ch["rc_t"]["rms"] < 1.0, "rc_t rms")
    fc = ch["gyro_roll"].get("freq_csv_hz")
    fb = ch["gyro_roll"].get("freq_bb_hz")
    chk(fc is not None and fb is not None, "freq present")
    if fc and fb:
        chk(abs(fc - 1.5) < 0.2 and abs(fb - 1.5) < 0.2, f"freq roll ~1.5 Hz ({fc}, {fb})")
    chk(abs(ch["gyro_roll"]["amp_csv"] - 50 * 3.14159 / 180) < 0.02, "amp_csv roll")

    # 3) Лаг: CSV сдвинут на 5 мс -> поиск должен найти ±5..6 мс
    csv_lag = work / "synth_lag.csv"
    write_csv_paired(csv_lag, last, n_frames, high_res=1, lag_ms=5.0)
    class A2(A):
        align = True
    rep2 = mod.compare(csv_lag, bbl_path, A2())
    lag = rep2["lag_ms_roll"]
    chk(abs(lag) >= 4.0 and abs(lag) <= 7.0, f"lag detected {lag} ms")
    chk(rep2["channels"]["gyro_roll"]["rms"] < 2.0, "aligned rms small")

    # 4) Реальный фикстурный .bbl: парсер не падает и даёт кадры
    if args.fixture and Path(args.fixture).exists():
        data = Path(args.fixture).read_bytes()
        flogs = mod.parse_bbl(data)
        chk(len(flogs) >= 1, f"fixture logs={len(flogs)}")
        if flogs:
            fr = flogs[0].frames
            chk(len(fr) > 1000, f"fixture frames={len(fr)}")
            chk("gyroADC[0]" in fr[0] and "rcCommand[0]" in fr[0] and "motor[0]" in fr[0],
                "fixture fields present")
            t = [f["time"] for f in fr[:50]]
            chk(t[0] < t[1] < t[2], f"fixture time monotonic {t[:3]}")
            # sanity: гироскоп в разумных пределах (deg/s * 10)
            vals = [abs(f["gyroADC[0]"]) for f in fr[:500]]
            chk(max(vals) < 20000, f"fixture gyro sane max={max(vals)}")
            # события/заголовок
            hdr = flogs[0].header
            chk(hdr.get("Data version", [""])[-1] == "2", "fixture data version 2")
            # кадры реального лога по разумным моторам (1000..2000)
            mv = [f["motor[0]"] for f in fr[:200]]
            chk(min(mv) >= 900 and max(mv) <= 2100, f"fixture motor range {min(mv)}..{max(mv)}")

    print(f"test_flight_log_compare: {'PASS' if fails == 0 else 'FAIL'} "
          f"({checks} проверок, {fails} падений)")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())

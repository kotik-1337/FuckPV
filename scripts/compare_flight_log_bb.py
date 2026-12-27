#!/usr/bin/env python3
"""compare_flight_log_bb.py — T-151: сравнение CSV-лога полёта mt_app с
Betaflight Blackbox (.bbl).

Читает CSV (stdlib csv, comment='#') и .bbl (чистый Python-парсер формата
Betaflight Blackbox 4.5.x, Data version 2), сопоставляет RC AETR, гироскоп
roll/pitch/yaw и выходы моторов, печатает метрики расхождения (смещение по
времени, лаг, rms/max diff, амплитуда/частота) и JSON-отчёт.

Зависимости: только stdlib Python 3.11+.

Формат .bbl (реализованный парсер): заголовки "H Key:Value", поля
"H Field I/P/S name|signed|predictor|encoding", I/P-кадры (conditional
encoding: VB, TAG2_3S32, TAG2_3SVARIABLE, TAG8_4S16, TAG8_8SVB, NULL),
S-кадры, E-события (SYNC_BEEP, DISARM, FLIGHTMODE, INFLIGHT_ADJUSTMENT,
LOGGING_RESUME, LOG_END), G/H GPS-кадры пропускаются с ресинхронизацией по
заголовку следующего лога. Поля декодируются побайтово (PYTHONHASHSEED не
влияет на результат).

Единицы вывода:
  gyro (CSV roll/pitch/yaw) — рад/с FRD;
  BB gyroADC — deg/s * gyro_scale * 10^high_res (в sensor frame BF), переносим
  в FRD умножением на знаки sensor_sign (по умолчанию +1,-1,-1 из
  mt_sim_fc_default_config / fc_betaflight.c), затем в рад/с;
  rcCommand[0..3] — roll/pitch/yaw (deg/s желаемой угловой скорости, как в
  Betaflight rcCommand) и throttle (мкс); сравниваются с CSV rc_* в мкс:
  канал A->roll, E->pitch, T->throttle, R->yaw;
  motor[*] — PWM 1000..2000 (minthrottle..maxthrottle из заголовка), CSV m0..m3
  — motor_cmd 0..1 (FR,RL,FL,RR; BF 0=RR,1=FR,2=RL,3=FL).

Использование:
  python scripts/compare_flight_log_bb.py --csv output/logs/.../flight.csv \
      --bbl output/logs/.../flight.bbl [--json report.json] [--no-align]
      [--max-lag-ms 50] [--gyro-sign +1,-1,-1] [--roll-hz 1.0]
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path

# --------------------------------------------------------------------------
# Blackbox constants (Betaflight 4.5.x blackbox_fielddefs.h)
# --------------------------------------------------------------------------
PRED_0 = 0
PRED_PREVIOUS = 1
PRED_STRAIGHT_LINE = 2
PRED_AVERAGE_2 = 3
PRED_MINTHROTTLE = 4
PRED_MOTOR_0 = 5
PRED_INC = 6
PRED_HOME_COORD = 7
PRED_1500 = 8
PRED_VBATREF = 9
PRED_LAST_MAIN_FRAME_TIME = 10
PRED_MINMOTOR = 11

ENC_SIGNED_VB = 0
ENC_UNSIGNED_VB = 1
ENC_NEG_14BIT = 3
ENC_TAG8_8SVB = 6
ENC_TAG2_3S32 = 7
ENC_TAG8_4S16 = 8
ENC_NULL = 9
ENC_TAG2_3SVARIABLE = 10

EVENT_SYNC_BEEP = 0
EVENT_INFLIGHT_ADJUSTMENT = 13
EVENT_LOGGING_RESUME = 14
EVENT_DISARM = 15
EVENT_FLIGHTMODE = 30
EVENT_LOG_END = 255


class BlackboxError(Exception):
    pass


class Buf:
    """Байтовый курсор для декодирования кадров."""

    def __init__(self, data: bytes, pos: int = 0):
        self.d = data
        self.p = pos
        self.n = len(data)

    def eof(self) -> bool:
        return self.p >= self.n

    def byte(self) -> int:
        if self.p >= self.n:
            raise BlackboxError("unexpected EOF")
        b = self.d[self.p]
        self.p += 1
        return b

    def read(self, n: int) -> bytes:
        if self.p + n > self.n:
            raise BlackboxError("unexpected EOF")
        r = self.d[self.p:self.p + n]
        self.p += n
        return r

    def skip_line(self) -> None:
        while self.p < self.n and self.d[self.p] != 0x0A:
            self.p += 1
        if self.p < self.n:
            self.p += 1

    def line(self) -> bytes:
        s = self.p
        while self.p < self.n and self.d[self.p] != 0x0A:
            self.p += 1
        r = self.d[s:self.p]
        if self.p < self.n:
            self.p += 1
        return r


def _zigzag_decode(v: int) -> int:
    return (v >> 1) ^ -(v & 1)


def read_unsigned_vb(b: Buf) -> int:
    result = 0
    shift = 0
    for _ in range(5):
        c = b.byte()
        result |= (c & 0x7F) << shift
        if not (c & 0x80):
            return result
        shift += 7
    raise BlackboxError("bad VB encoding")


def read_signed_vb(b: Buf) -> int:
    v = read_unsigned_vb(b)
    # 32-bit two's complement zigzag
    if v >= 0x100000000:
        v &= 0xFFFFFFFF
    return _zigzag_decode(v)


def read_tag2_3s32(b: Buf):
    """2-битный тег + 3 signed поля (blackboxWriteTag2_3S32)."""
    first = b.byte()
    sel = first >> 6
    out = [0, 0, 0]
    if sel == 0:  # 2 bits per field: ss11 2233
        out[0] = (first >> 4) & 0x3
        out[1] = (first >> 2) & 0x3
        out[2] = first & 0x3
        out = [v - 4 if v >= 2 else v for v in out]
    elif sel == 1:  # 4 bits per field: ss00 1111 2222 3333
        b2 = b.byte()
        v0 = first & 0x0F
        v1 = (b2 >> 4) & 0x0F
        v2 = b2 & 0x0F
        out = [v - 16 if v >= 8 else v for v in (v0, v1, v2)]
    elif sel == 2:  # 6 bits per field: ss11 1111 0022 2222 0033 3333
        b2 = b.byte()
        b3 = b.byte()
        v0 = first & 0x3F
        v1 = b2 & 0x3F
        v2 = b3 & 0x3F
        out = [v - 64 if v >= 32 else v for v in (v0, v1, v2)]
    else:  # 32 bits per field: sstt tttt followed by 1..4 bytes each
        sel2 = first & 0x3F
        for x in range(3):
            nbytes = ((sel2 >> (2 * x)) & 3) + 1
            raw = b.read(nbytes)
            v = int.from_bytes(raw, "little", signed=False)
            if v & (1 << (8 * nbytes - 1)):
                v -= 1 << (8 * nbytes)
            out[x] = v
    return out


def read_tag2_3svariable(b: Buf):
    """2-битный тег + 3 signed поля (blackboxWriteTag2_3SVariable)."""
    first = b.byte()
    sel = first >> 6
    if sel == 0:  # 2 bits per field: ss11 2233
        vals = [(first >> 4) & 0x3, (first >> 2) & 0x3, first & 0x3]
        return [v - 4 if v >= 2 else v for v in vals]
    if sel == 1:  # 554: ss11 1112 2222 3333
        b2 = b.byte()
        v0 = ((first & 0x1F) << 1) | ((b2 >> 7) & 0x01)
        v1 = (b2 >> 3) & 0x1F
        v2 = b2 & 0x0F
        return [v - 32 if v >= 16 else v for v in (v0, v1, v2)]
    if sel == 2:  # 877: ss11 1111 1122 2222 2333 3333
        b2 = b.byte()
        b3 = b.byte()
        v0 = ((first & 0x3F) << 2) | ((b2 >> 6) & 0x03)
        v1 = ((b2 & 0x3F) << 1) | ((b3 >> 7) & 0x01)
        v2 = b3 & 0x7F
        return [v - 256 if v >= 128 else v for v in (v0, v1, v2)]
    # selector 3: 32-bit per field with per-field byte count
    sel2 = first & 0x3F
    out = []
    for x in range(3):
        nbytes = ((sel2 >> (2 * x)) & 3) + 1
        raw = b.read(nbytes)
        v = int.from_bytes(raw, "little", signed=False)
        if v & (1 << (8 * nbytes - 1)):
            v -= 1 << (8 * nbytes)
        out.append(v)
    return out


def read_tag8_4s16(b: Buf):
    """4 signed поля delta (blackboxWriteTag8_4S16).

    Кодер BF пишет поля как поток полубайтов (high nibble first): поле 4/8/16
    бит занимает 1/2/4 полубайта; при нечётном числе полубайтов последний
    байт дополняется нулевым полубайтом.
    """
    selector = b.byte()
    state = {"have": False, "byte": 0}

    def nib() -> int:
        if not state["have"]:
            state["byte"] = b.byte()
            state["have"] = True
            return (state["byte"] >> 4) & 0x0F
        state["have"] = False
        return state["byte"] & 0x0F

    def sbits(n_nibbles: int) -> int:
        v = 0
        for _ in range(n_nibbles):
            v = (v << 4) | nib()
        bits = n_nibbles * 4
        if v & (1 << (bits - 1)):
            v -= 1 << bits
        return v

    out = [0, 0, 0, 0]
    for x in range(4):
        kind = (selector >> (2 * x)) & 0x03
        if kind == 0:
            out[x] = 0
        elif kind == 1:
            out[x] = sbits(1)
        elif kind == 2:
            out[x] = sbits(2)
        else:
            out[x] = sbits(4)
    return out


def read_tag8_8svb(b: Buf, count: int):
    """Группа из count полей (blackboxWriteTag8_8SVB)."""
    if count == 0:
        return []
    if count == 1:
        return [read_signed_vb(b)]
    header = b.byte()
    out = []
    for i in range(count):
        if header & (1 << i):
            out.append(read_signed_vb(b))
        else:
            out.append(0)
    return out


def read_conditions_encoding(b: Buf, enc: int):
    raise BlackboxError("unconditional TAG8_8SVB group not implemented")


# --------------------------------------------------------------------------
# Парсер .bbl
# --------------------------------------------------------------------------
class FieldDef:
    __slots__ = ("name", "signed", "predictor", "encoding")

    def __init__(self, name: str, signed: int, predictor: int, encoding: int):
        self.name = name
        self.signed = signed
        self.predictor = predictor
        self.encoding = encoding


class LogBlock:
    """Один лог внутри .bbl (до EVENT_LOG_END или конца файла)."""

    def __init__(self, header: dict):
        self.header = header
        self.fields_i: list[FieldDef] = []
        self.fields_p: list[FieldDef] = []
        self.fields_s: list[FieldDef] = []
        self.frames: list[dict] = []
        self.events: list[tuple[str, object]] = []
        self.slow: dict = {}


def _split_csv(s: str) -> list[str]:
    return [x.strip() for x in s.split(",")] if s.strip() else []


def _parse_header_line(line: str, hdr: dict) -> None:
    body = line[2:]
    if ":" in body:
        k, v = body.split(":", 1)
        hdr.setdefault(k.strip(), []).append(v.strip())


def parse_bbl(data: bytes, max_frames: int | None = None) -> list[LogBlock]:
    """Разбирает .bbl в список логов (LogBlock)."""
    logs: list[LogBlock] = []
    pos = 0
    n = len(data)
    while pos < n:
        # ищем начало лога: строка "H Product:" или "H Data version:"
        start = pos
        header: dict = {}
        b = Buf(data, pos)
        saw_h = False
        while not b.eof():
            c = b.d[b.p]
            if c == 0x48 and b.p + 2 <= n and b.d[b.p + 1] == 0x20:  # 'H '
                line = b.line().decode("latin1")
                _parse_header_line(line, header)
                saw_h = True
            else:
                break
        if not saw_h:
            if not header:
                break
        if "Product" not in header and "Data version" not in header:
            break
        block = LogBlock(header)
        logs.append(block)
        # headers I/P/S
        fi = {"name": [], "signed": [], "predictor": [], "encoding": []}
        fp = {"name": [], "predictor": [], "encoding": []}
        fs = {"name": [], "encoding": []}
        for key, vals in header.items():
            if key.startswith("Field I "):
                sub = key[len("Field I "):]
                if sub in fi:
                    fi[sub] = _split_csv(vals[-1])
            elif key.startswith("Field P "):
                sub = key[len("Field P "):]
                if sub in fp:
                    fp[sub] = _split_csv(vals[-1])
            elif key.startswith("Field S "):
                sub = key[len("Field S "):]
                if sub in fs:
                    fs[sub] = _split_csv(vals[-1])
        names_i = fi["name"]
        pi = _to_ints(fi["predictor"], len(names_i))
        ei = _to_ints(fi["encoding"], len(names_i))
        si = _to_ints(fi["signed"], len(names_i))
        names_p = fp["name"]
        if not names_p:
            names_p = names_i
        pp = _to_ints(fp["predictor"], len(names_p))
        ep = _to_ints(fp["encoding"], len(names_p))
        names_s = fs["name"]
        es = _to_ints(fs["encoding"], len(names_s))
        block.fields_i = [FieldDef(names_i[i], si[i], pi[i], ei[i]) for i in range(len(names_i))]
        block.fields_p = [FieldDef(names_p[i], 0, pp[i], ep[i]) for i in range(len(names_p))]
        block.fields_s = [FieldDef(names_s[i], 1, 0, es[i]) for i in range(len(names_s))]

        # быстрый поиск условий (бортовые группы)
        cond = _derive_conditions(block)
        ok = _parse_frames(block, b, cond, max_frames)
        if not ok:
            # ресинхронизация: ищем следующий "H Product:"
            nxt = data.find(b"H Product:", b.p)
            if nxt < 0:
                break
            b.p = nxt
        pos = b.p
    return logs


def _to_ints(vals: list[str], count: int) -> list[int]:
    out = []
    for i in range(count):
        if i < len(vals) and vals[i] != "":
            try:
                out.append(int(vals[i]))
            except ValueError:
                out.append(0)
        else:
            out.append(0)
    return out


def _derive_conditions(block: LogBlock) -> dict:
    """Определяет, какие условные группы полей присутствуют (по заголовку)."""
    names = [f.name for f in block.fields_i]
    present = set(names)
    motor_count = sum(1 for nm in names if nm == "motor" or nm.startswith("motor["))
    erpm_count = sum(1 for nm in names if nm.startswith("eRPM["))
    return {
        "pid": any(nm.startswith("axisP") for nm in names),
        "pid_d": [any(nm == f"axisD[{a}]" for nm in names) for a in range(3)],
        "rc": any(nm.startswith("rcCommand") for nm in names),
        "setpoint": any(nm.startswith("setpoint") for nm in names),
        "vbat": "vbatLatest" in present,
        "amperage": "amperageLatest" in present,
        "mag": any(nm.startswith("magADC") for nm in names),
        "baro": any(nm.startswith("baroAlt") for nm in names),
        "rangefinder": any(nm.startswith("surfaceRaw") for nm in names),
        "rssi": "rssi" in present,
        "gyro": any(nm.startswith("gyroADC") for nm in names),
        "gyrounfilt": any(nm.startswith("gyroUnfilt") for nm in names),
        "acc": any(nm.startswith("accSmooth") or nm.startswith("accADC") for nm in names),
        "debug": any(nm.startswith("debug") for nm in names),
        "motor": motor_count,
        "tricopter": False,
        "erpm": erpm_count,
    }


def _lookup(fields: list[FieldDef], name: str, axis: int | None = None) -> int:
    if axis is None:
        for i, f in enumerate(fields):
            if f.name == name:
                return i
        return -1
    want = f"{name}[{axis}]"
    for i, f in enumerate(fields):
        if f.name == want:
            return i
    return -1


class _History:
    def __init__(self, count: int):
        self.cur = [0] * count
        self.prev1 = [0] * count
        self.prev2 = [0] * count

    def rotate(self) -> None:
        self.prev2 = self.prev1
        self.prev1 = self.cur
        self.cur = [0] * len(self.cur)

    def reset_intra(self) -> None:
        self.prev2 = list(self.cur)
        self.prev1 = list(self.cur)


def _parse_frames(block: LogBlock, b: Buf, cond: dict, max_frames: int | None) -> bool:
    names_i = [f.name for f in block.fields_i]
    idx = {nm: i for i, nm in enumerate(names_i)}
    names_p = [f.name for f in block.fields_p]
    idxp = {nm: i for i, nm in enumerate(names_p)}
    n_i = len(names_i)
    n_p = len(names_p)
    hi = _History(n_i)
    hp = _History(n_p)
    last_time = 0
    last_iter = 0
    current_time_us = 0
    last_main_time = 0
    vbatref = 0
    minthrottle = 0
    minmotor = 0
    motor_present = cond["motor"]
    frame_count = 0
    for key, vals in block.header.items():
        if key == "vbatref":
            try:
                vbatref = int(vals[-1])
            except ValueError:
                vbatref = 0
        if key == "minthrottle":
            try:
                minthrottle = int(vals[-1])
            except ValueError:
                minthrottle = 0
        if key == "motorOutput":
            parts = _split_csv(vals[-1])
            if len(parts) == 2:
                try:
                    minmotor = int(parts[0])
                except ValueError:
                    minmotor = 0
    if minmotor == 0:
        minmotor = minthrottle
    try:
        while not b.eof():
            if max_frames is not None and frame_count >= max_frames:
                return True
            c = b.byte()
            if c == 0x49:  # 'I'
                last_iter = read_unsigned_vb(b)
                current_time_us = read_unsigned_vb(b)
                last_time = current_time_us
                cur = hi.cur
                cur[idx["loopIteration"]] = last_iter
                cur[idx["time"]] = current_time_us
                last_main_time = current_time_us
                if cond["pid"]:
                    for a in range(3):
                        cur[idx[f"axisP[{a}]"]] = read_signed_vb(b)
                    for a in range(3):
                        cur[idx[f"axisI[{a}]"]] = read_signed_vb(b)
                    for a in range(3):
                        if cond["pid_d"][a]:
                            cur[idx[f"axisD[{a}]"]] = read_signed_vb(b)
                    for a in range(3):
                        cur[idx[f"axisF[{a}]"]] = read_signed_vb(b)
                if cond["rc"]:
                    cur[idx["rcCommand[0]"]] = read_signed_vb(b)
                    cur[idx["rcCommand[1]"]] = read_signed_vb(b)
                    cur[idx["rcCommand[2]"]] = read_signed_vb(b)
                    cur[idx["rcCommand[3]"]] = read_unsigned_vb(b)
                if cond["setpoint"]:
                    for a in range(4):
                        cur[idx[f"setpoint[{a}]"]] = read_signed_vb(b)
                if cond["vbat"]:
                    cur[idx["vbatLatest"]] = (vbatref - (read_unsigned_vb(b) & 0x3FFF)) & 0xFFFF
                if cond["amperage"]:
                    cur[idx["amperageLatest"]] = read_signed_vb(b)
                if cond["mag"]:
                    for a in range(3):
                        cur[idx[f"magADC[{a}]"]] = read_signed_vb(b)
                if cond["baro"]:
                    cur[idx["baroAlt"]] = read_signed_vb(b)
                if cond["rangefinder"]:
                    cur[idx["surfaceRaw"]] = read_signed_vb(b)
                if cond["rssi"]:
                    cur[idx["rssi"]] = read_unsigned_vb(b)
                if cond["gyro"]:
                    for a in range(3):
                        cur[idx[f"gyroADC[{a}]"]] = read_signed_vb(b)
                if cond["gyrounfilt"]:
                    for a in range(3):
                        cur[idx[f"gyroUnfilt[{a}]"]] = read_signed_vb(b)
                if cond["acc"]:
                    acc_name = "accSmooth" if any(nm.startswith("accSmooth") for nm in names_i) else "accADC"
                    for a in range(3):
                        cur[idx[f"{acc_name}[{a}]"]] = read_signed_vb(b)
                if cond["debug"]:
                    raise BlackboxError("debug fields unsupported")
                if motor_present:
                    cur[idx["motor[0]"]] = read_unsigned_vb(b) + minmotor
                    for a in range(1, motor_present):
                        cur[idx[f"motor[{a}]"]] = read_signed_vb(b) + cur[idx["motor[0]"]]
                if cond["erpm"]:
                    for a in range(cond["erpm"]):
                        cur[idx[f"eRPM[{a}]"]] = read_unsigned_vb(b)
                hi.prev1 = hi.cur
                hi.prev2 = hi.cur
                # P-history на I-кадре не пишется; синхронизируем prev из cur по именам
                _sync_p(hp, hi, names_p, idxp, names_i, idx)
                block.frames.append(_snapshot(cur, names_i))
                frame_count += 1
            elif c == 0x50:  # 'P'
                # time: second-order
                dt = read_signed_vb(b)
                cur = hp.cur
                base_time = hp.prev1[idxp["time"]] if "time" in idxp else last_time
                prev1_time = hp.prev1[idxp["time"]] if "time" in idxp else last_time
                prev2_time = hp.prev2[idxp["time"]] if "time" in idxp else last_time
                t = prev1_time + (prev1_time - prev2_time) + dt
                cur[idxp["loopIteration"]] = last_iter + 1
                cur[idxp["time"]] = t
                last_iter += 1
                last_time = t
                last_main_time = t
                unpred = _unpredict_p(hp, idxp, names_p)
                if cond["pid"]:
                    for a in range(3):
                        k = idxp[f"axisP[{a}]"]
                        cur[k] = hp.prev1[k] + read_signed_vb(b)
                    ds = read_tag2_3s32(b)
                    for a in range(3):
                        k = idxp[f"axisI[{a}]"]
                        cur[k] = hp.prev1[k] + ds[a]
                    for a in range(3):
                        if cond["pid_d"][a]:
                            k = idxp[f"axisD[{a}]"]
                            cur[k] = hp.prev1[k] + read_signed_vb(b)
                    for a in range(3):
                        k = idxp[f"axisF[{a}]"]
                        cur[k] = hp.prev1[k] + read_signed_vb(b)
                if cond["rc"]:
                    ds = read_tag8_4s16(b)
                    for a in range(4):
                        k = idxp[f"rcCommand[{a}]"]
                        cur[k] = hp.prev1[k] + ds[a]
                if cond["setpoint"]:
                    ds = read_tag8_4s16(b)
                    for a in range(4):
                        k = idxp[f"setpoint[{a}]"]
                        cur[k] = hp.prev1[k] + ds[a]
                opt_vals = []
                if cond["vbat"]:
                    opt_vals.append(("vbatLatest", 0))
                if cond["amperage"]:
                    opt_vals.append(("amperageLatest", 0))
                if cond["mag"]:
                    for a in range(3):
                        opt_vals.append((f"magADC[{a}]", 0))
                if cond["baro"]:
                    opt_vals.append(("baroAlt", 0))
                if cond["rangefinder"]:
                    opt_vals.append(("surfaceRaw", 0))
                if cond["rssi"]:
                    opt_vals.append(("rssi", 0))
                ds = read_tag8_8svb(b, len(opt_vals))
                for (nm, _), dv in zip(opt_vals, ds):
                    k = idxp[nm]
                    cur[k] = hp.prev1[k] + dv
                if cond["gyro"]:
                    for a in range(3):
                        k = idxp[f"gyroADC[{a}]"]
                        cur[k] = _avg_predict(hp, k) + read_signed_vb(b)
                if cond["gyrounfilt"]:
                    for a in range(3):
                        k = idxp[f"gyroUnfilt[{a}]"]
                        cur[k] = _avg_predict(hp, k) + read_signed_vb(b)
                if cond["acc"]:
                    acc_name = "accSmooth" if any(nm.startswith("accSmooth") for nm in names_p) else "accADC"
                    for a in range(3):
                        k = idxp[f"{acc_name}[{a}]"]
                        cur[k] = _avg_predict(hp, k) + read_signed_vb(b)
                if cond["debug"]:
                    raise BlackboxError("debug fields unsupported")
                if motor_present:
                    for a in range(motor_present):
                        k = idxp[f"motor[{a}]"]
                        cur[k] = _avg_predict(hp, k) + read_signed_vb(b)
                if cond["erpm"]:
                    for a in range(cond["erpm"]):
                        k = idxp[f"eRPM[{a}]"]
                        cur[k] = hp.prev1[k] + read_signed_vb(b)
                # rotate
                hp.prev2 = hp.prev1
                hp.prev1 = hp.cur
                hp.cur = [0] * n_p
                block.frames.append(_snapshot(cur, names_p))
                frame_count += 1
            elif c == 0x53:  # 'S'
                slow = {}
                flags = read_unsigned_vb(b)
                slow["flightModeFlags"] = flags
                slow["stateFlags"] = read_unsigned_vb(b)
                vals = read_tag2_3s32(b)
                slow["failsafePhase"] = vals[0]
                slow["rxSignalReceived"] = vals[1]
                slow["rxFlightChannelsValid"] = vals[2]
                block.slow.update(slow)
            elif c == 0x45:  # 'E'
                ev = b.byte()
                if ev == EVENT_SYNC_BEEP:
                    t = read_unsigned_vb(b)
                    block.events.append(("sync_beep", t))
                elif ev == EVENT_DISARM:
                    r = read_unsigned_vb(b)
                    block.events.append(("disarm", r))
                elif ev == EVENT_FLIGHTMODE:
                    fl = read_unsigned_vb(b)
                    lf = read_unsigned_vb(b)
                    block.events.append(("flightmode", (fl, lf)))
                elif ev == EVENT_INFLIGHT_ADJUSTMENT:
                    af = b.byte()
                    if af & 0x80:
                        _ = b.read(4)
                        block.events.append(("adjust_float", af & 0x7F))
                    else:
                        v = read_signed_vb(b)
                        block.events.append(("adjust", (af, v)))
                elif ev == EVENT_LOGGING_RESUME:
                    li = read_unsigned_vb(b)
                    ct = read_unsigned_vb(b)
                    block.events.append(("logging_resume", (li, ct)))
                elif ev == EVENT_LOG_END:
                    # "End of log\0"
                    s = []
                    while not b.eof():
                        ch = b.byte()
                        if ch == 0:
                            break
                        s.append(ch)
                    block.events.append(("log_end", bytes(s).decode("latin1")))
                    # конец лога: пропускаем до следующего H Product
                    return True
                else:
                    block.events.append(("unknown", ev))
            elif c == 0x47:  # 'G' GPS frame: пропускаем (не пишется без USE_GPS)
                return True
            elif c == 0x48:  # 'H' — следующий лог/заголовок
                b.p -= 1
                return True
            elif c == 0x0A or c == 0x0D or c == 0x00:
                continue
            else:
                # мусор/конец файла -> ресинхронизация на следующий лог
                return False
        return True
    except BlackboxError:
        return True


def _avg_predict(h: _History, k: int) -> int:
    # C: (prev1 + prev2) / 2 с усечением к нулю
    s = h.prev1[k] + h.prev2[k]
    if s >= 0:
        return s // 2
    return -((-s) // 2)


def _unpredict_p(hp: _History, idxp: dict, names_p: list[str]) -> None:
    pass


def _sync_p(hp: _History, hi: _History, names_p, idxp, names_i, idx) -> None:
    """После I-кадра: переносим значения в P-историю для предикторов."""
    n = len(names_p)
    cur = [0] * n
    for nm, kp in idxp.items():
        ki = idx.get(nm, -1)
        if ki >= 0:
            cur[kp] = hi.cur[ki]
    hp.cur = cur
    hp.prev1 = list(cur)
    hp.prev2 = list(cur)


def _snapshot(cur: list[int], names: list[str]) -> dict:
    return {nm: cur[i] for i, nm in enumerate(names)}


# --------------------------------------------------------------------------
# CSV читатель
# --------------------------------------------------------------------------
BASE_COLS = [
    "t_ms", "wall_time", "wall_ms", "rc_a", "rc_e", "rc_t", "rc_r",
    "roll", "pitch", "yaw", "armed", "status",
    "m0", "m1", "m2", "m3", "dshot0", "dshot1", "dshot2", "dshot3",
]
# T-192: добавленные колонки телеметрии АКБ; старые CSV (v1, без них)
# по-прежнему читаются.
TELEMETRY_COLS = ["vbat", "ibat", "cell_v_min", "soc"]
EXPECTED_COLS = BASE_COLS + TELEMETRY_COLS


def read_flight_csv(path: Path) -> tuple[dict, list[dict]]:
    """Читает CSV-лог mt_app: '#'-комментарии (в т.ч. события после заголовка)
    пропускаются, данные — stdlib csv."""
    meta: dict = {}
    events: list[str] = []
    rows: list[dict] = []
    with open(path, "r", encoding="utf-8", newline="") as f:
        lines = [ln for ln in f]
    idx = 0
    while idx < len(lines):
        ln = lines[idx]
        if ln.startswith("#"):
            body = ln[1:].strip()
            if "=" in body:
                k, v = body.split("=", 1)
                key = k.strip()
                if key == "event":
                    events.append(v.strip())
                else:
                    meta[key] = v.strip()
            idx += 1
        else:
            break
    if idx >= len(lines):
        raise ValueError("CSV: no header")
    header = [h.strip() for h in lines[idx].strip().split(",")]
    if header not in (EXPECTED_COLS, BASE_COLS):
        raise ValueError(f"CSV: unexpected columns: {header}")
    data_lines = [ln for ln in lines[idx + 1:] if ln.strip() and not ln.startswith("#")]
    rdr = csv.DictReader(data_lines, fieldnames=header)
    for r in rdr:
        if not r or None in r:
            continue
        try:
            obj = {}
            for k in header:
                v = r[k]
                if k in ("wall_time", "status"):
                    obj[k] = v
                else:
                    obj[k] = float(v)
        except (TypeError, ValueError):
            continue
        rows.append(obj)
    if events:
        meta["events"] = events
    return meta, rows


def read_csv_meta_json(path: Path) -> dict:
    p = path.parent / "meta.json"
    if not p.exists():
        return {}
    try:
        return json.loads(p.read_text(encoding="utf-8"))
    except Exception:
        return {}


# --------------------------------------------------------------------------
# Метрики
# --------------------------------------------------------------------------
def _series_from_frames(frames: list[dict], names: list[str]) -> dict:
    def col(name: str) -> list[float]:
        return [float(f.get(name, 0)) for f in frames]
    return {
        "time_us": col("time"),
        "roll_dps": col("gyroADC[0]"),
        "pitch_dps": col("gyroADC[1]"),
        "yaw_dps": col("gyroADC[2]"),
        "rc_r": col("rcCommand[0]"),
        "rc_p": col("rcCommand[1]"),
        "rc_y": col("rcCommand[2]"),
        "rc_t": col("rcCommand[3]"),
        "motor": [col(f"motor[{i}]") for i in range(4)]
        if "motor[0]" in names else [],
    }


def _interp(t: list[float], y: list[float], x: float) -> float:
    if not t:
        return 0.0
    if x <= t[0]:
        return y[0]
    if x >= t[-1]:
        return y[-1]
    lo, hi = 0, len(t) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if t[mid] <= x:
            lo = mid
        else:
            hi = mid
    span = t[lo + 1] - t[lo]
    if span <= 0:
        return y[hi]
    a = (x - t[lo]) / span
    return y[lo] + (y[lo + 1] - y[lo]) * a


def _resample_to_csv(csv_t_ms: list[float], bb_t_ms: list[float], bb_y: list[float]) -> list[float]:
    out = []
    j = 0
    n = len(bb_t_ms)
    for x in csv_t_ms:
        while j + 1 < n and bb_t_ms[j + 1] <= x:
            j += 1
        if x <= bb_t_ms[0]:
            out.append(bb_y[0])
        elif x >= bb_t_ms[-1]:
            out.append(bb_y[-1])
        elif j + 1 < n:
            span = bb_t_ms[j + 1] - bb_t_ms[j]
            a = (x - bb_t_ms[j]) / span if span > 0 else 0.0
            out.append(bb_y[j] + (bb_y[j + 1] - bb_y[j]) * a)
        else:
            out.append(bb_y[j])
    return out


def _diff_metric(csv_t_ms: list[float], csv_y: list[float], bb_t_ms: list[float],
                 bb_y: list[float], lag_ms: float) -> dict:
    shifted = _resample_to_csv(csv_t_ms, [t + lag_ms for t in bb_t_ms], bb_y)
    diffs = [a - b for a, b in zip(csv_y, shifted)]
    n = len(diffs)
    if n == 0:
        return {"n": 0, "rms": 0.0, "max": 0.0, "mean": 0.0, "amp_csv": 0.0, "amp_bb": 0.0}
    mean = sum(diffs) / n
    rms = math.sqrt(sum(d * d for d in diffs) / n)
    mx = max(abs(d) for d in diffs)
    return {
        "n": n,
        "rms": rms,
        "max": mx,
        "mean": mean,
        "amp_csv": (max(csv_y) - min(csv_y)) / 2.0,
        "amp_bb": (max(shifted) - min(shifted)) / 2.0,
    }


def _best_lag(csv_t_ms: list[float], csv_y: list[float], bb_t_ms: list[float], bb_y: list[float],
              max_lag_ms: float) -> tuple[float, float]:
    """Грубый поиск лага: сдвиг BB относительно CSV в мкс (шаг 1 мс)."""
    best_lag = 0.0
    best_rms = float("inf")
    n = int(max_lag_ms)
    for lag in range(-n, n + 1):
        m = _diff_metric(csv_t_ms, csv_y, bb_t_ms, bb_y, float(lag))
        if m["rms"] < best_rms:
            best_rms = m["rms"]
            best_lag = float(lag)
    return best_lag, best_rms


def _dominant_freq_hz(t_s: list[float], y: list[float]) -> float | None:
    """Грубая оценка доминирующей частоты: пересечения нуля/среднего."""
    if len(t_s) < 16:
        return None
    mean = sum(y) / len(y)
    crossings = []
    for i in range(1, len(y)):
        a = y[i - 1] - mean
        b = y[i] - mean
        if (a <= 0 < b) or (a >= 0 > b):
            t0, t1 = t_s[i - 1], t_s[i]
            frac = abs(a) / (abs(a) + abs(b)) if (abs(a) + abs(b)) > 0 else 0.5
            crossings.append(t0 + (t1 - t0) * frac)
    if len(crossings) < 3:
        return None
    periods = [crossings[i + 1] - crossings[i] for i in range(len(crossings) - 1)]
    periods = [p for p in periods if p > 0]
    if not periods:
        return None
    periods.sort()
    med = periods[len(periods) // 2]
    if med <= 0:
        return None
    return 0.5 / med


def compare(csv_path: Path, bbl_path: Path, args) -> dict:
    meta, csv_rows = read_flight_csv(csv_path)
    if not csv_rows:
        raise ValueError("CSV has no rows")
    meta_json = read_csv_meta_json(csv_path)
    data = bbl_path.read_bytes()
    logs = parse_bbl(data)
    if not logs:
        raise ValueError("BBL: no logs parsed")
    log = logs[0]
    if not log.frames:
        raise ValueError("BBL: log has no frames")
    names = [f.name for f in log.fields_i] if log.fields_i else list(log.frames[0].keys())
    hdr = log.header
    gyro_scale = 1.0
    if "gyro_scale" in hdr:
        try:
            raw = int(hdr["gyro_scale"][-1], 16)
            import struct
            gyro_scale = struct.unpack("<f", struct.pack("<I", raw))[0]
        except Exception:
            gyro_scale = 1.0
    high_res = 1
    if "blackbox_high_resolution" in hdr:
        try:
            high_res = int(hdr["blackbox_high_resolution"][-1])
        except ValueError:
            high_res = 1
    hi_scale = gyro_scale * (10.0 if high_res else 1.0)
    signs = args.gyro_sign  # [sx, sy, sz] FRD <- BF sensor frame
    bb = _series_from_frames(log.frames, names)
    D2R = math.pi / 180.0
    bb_t_ms = [t / 1000.0 for t in bb["time_us"]]
    csv_t_ms = [r["t_ms"] for r in csv_rows]
    csv_gyro = {
        "roll": [r["roll"] for r in csv_rows],
        "pitch": [r["pitch"] for r in csv_rows],
        "yaw": [r["yaw"] for r in csv_rows],
    }
    scale_h = 10.0 if high_res else 1.0
    # BB gyro: deg/s * gyro_scale / high_res -> sensor frame -> FRD (знаки) -> rad/s
    bb_gyro = {
        "roll": [v * gyro_scale * signs[0] * D2R / scale_h for v in bb["roll_dps"]],
        "pitch": [v * gyro_scale * signs[1] * D2R / scale_h for v in bb["pitch_dps"]],
        "yaw": [v * gyro_scale * signs[2] * D2R / scale_h for v in bb["yaw_dps"]],
    }
    csv_rc = {
        "rc_a": [r["rc_a"] for r in csv_rows],
        "rc_e": [r["rc_e"] for r in csv_rows],
        "rc_t": [r["rc_t"] for r in csv_rows],
        "rc_r": [r["rc_r"] for r in csv_rows],
    }
    # BB rcCommand: roll/pitch/yaw — смещение от центра в мкс (после /high_res),
    # throttle — мкс (1000..2000). Каналы BF: [0]=roll(A), [1]=pitch(E),
    # [2]=yaw(R), [3]=throttle(T).
    bb_rc = {
        "rc_a": [1500.0 + v / scale_h for v in bb["rc_r"]],
        "rc_e": [1500.0 + v / scale_h for v in bb["rc_p"]],
        "rc_t": [v / scale_h for v in bb["rc_t"]],
        "rc_r": [1500.0 + v / scale_h for v in bb["rc_y"]],
    }
    # Моторы: CSV m0..m3 = FR,RL,FL,RR (контракт), BB 0=RR,1=FR,2=RL,3=FL
    csv_motor = {f"m{i}": [r[f"m{i}"] for r in csv_rows] for i in range(4)}
    bb_motor = {}
    if len(bb["motor"]) == 4:
        lo = 1000.0
        hi_v = 2000.0
        if "motorOutput" in hdr:
            parts = hdr["motorOutput"][-1].split(",")
            if len(parts) == 2:
                try:
                    lo, hi_v = float(parts[0]), float(parts[1])
                except ValueError:
                    pass
        span = (hi_v - lo) if hi_v > lo else 1000.0
        # BF order -> contract order
        order = {"m0": 1, "m1": 2, "m2": 3, "m3": 0}
        for k, bfidx in order.items():
            bb_motor[k] = [max(0.0, min(1.0, (v - lo) / span)) for v in bb["motor"][bfidx]]

    # Общий диапазон
    t0 = max(csv_t_ms[0], bb_t_ms[0])
    t1 = min(csv_t_ms[-1], bb_t_ms[-1])
    overlap_ms = max(0.0, t1 - t0)
    # Ограничим выборки общим диапазоном
    sel = [i for i, t in enumerate(csv_t_ms) if t0 <= t <= t1]
    lag_ms = 0.0
    lag_roll_s = 0.0
    if args.align and sel:
        # поиск лага по roll-гироскопу и rcCommand throttle (наиболее информативно)
        c_t = [csv_t_ms[i] for i in sel]
        c_roll = [csv_gyro["roll"][i] for i in sel]
        c_thr = [csv_rc["rc_t"][i] for i in sel]
        cand = []
        if any(abs(v - c_thr[0]) > 1e-6 for v in c_thr):
            lag_thr, rms_thr = _best_lag(c_t, c_thr, bb_t_ms, bb_rc["rc_t"], args.max_lag_ms)
            cand.append((lag_thr, rms_thr, "rc_t"))
        lag_roll, rms_roll = _best_lag(c_t, c_roll, bb_t_ms, bb_gyro["roll"], args.max_lag_ms)
        cand.append((lag_roll, rms_roll, "roll"))
        # выбор по меньшему относительному rms: rc_t (мкс) и roll (рад/с) несравнимы;
        # приоритет — roll-гироскоп (раскачка roll — тема T-152)
        lag_ms = lag_roll
        lag_roll_s = lag_roll
        lag_candidates = {k: {"lag_ms": l, "rms": r} for l, r, k in cand}
    else:
        lag_candidates = {}

    def gyro_freq(key):
        cs = [csv_gyro[key][i] for i in sel]
        c_t_s = [csv_t_ms[i] / 1000.0 for i in sel]
        f_csv = _dominant_freq_hz(c_t_s, cs)
        b_sel = [i for i, t in enumerate(bb_t_ms) if t0 <= t <= t1]
        f_bb = _dominant_freq_hz([bb_t_ms[i] / 1000.0 for i in b_sel],
                                 [bb_gyro[key][i] for i in b_sel])
        return f_csv, f_bb

    report = {
        "tool": "compare_flight_log_bb",
        "version": 1,
        "csv": str(csv_path),
        "bbl": str(bbl_path),
        "csv_rows": len(csv_rows),
        "csv_meta": {
            "format_version": meta.get("format_version"),
            "backend": meta.get("backend"),
            "sample_rate_hz": meta.get("sample_rate_hz"),
            "timezone": meta.get("timezone"),
            "local_timezone_offset_min": meta.get("local_timezone_offset_min"),
            "meta_json_backend": meta_json.get("backend"),
            "meta_json_seed": meta_json.get("seed"),
            "meta_json_git_commit": meta_json.get("git_commit"),
        },
        "bbl_header": {
            "product": hdr.get("Product", [""])[-1] if "Product" in hdr else "",
            "data_version": hdr.get("Data version", [""])[-1] if "Data version" in hdr else "",
            "firmware": hdr.get("Firmware revision", [""])[-1] if "Firmware revision" in hdr else "",
            "looptime_us": hdr.get("looptime", [""])[-1] if "looptime" in hdr else "",
            "i_interval": hdr.get("I interval", [""])[-1] if "I interval" in hdr else "",
            "p_interval": hdr.get("P interval", [""])[-1] if "P interval" in hdr else "",
            "p_ratio": hdr.get("P ratio", [""])[-1] if "P ratio" in hdr else "",
            "gyro_scale": hi_scale,
            "high_resolution": high_res,
            "log_start_datetime": hdr.get("Log start datetime", [""])[-1]
            if "Log start datetime" in hdr else "",
            "fields": names,
            "events": [e[0] for e in log.events],
        },
        "bbl_logs": len(logs),
        "bbl_frames": len(log.frames),
        "bbl_duration_ms": (bb_t_ms[-1] - bb_t_ms[0]) if bb_t_ms else 0.0,
        "csv_duration_ms": (csv_t_ms[-1] - csv_t_ms[0]) if csv_t_ms else 0.0,
        "overlap_ms": overlap_ms,
        "align_applied": bool(args.align and sel),
        "lag_ms_roll": lag_ms,
        "lag_candidates": lag_candidates,
        "channels": {},
    }
    if sel:
        sel_t = [csv_t_ms[i] for i in sel]
        for key in ("roll", "pitch", "yaw"):
            fc, fb = gyro_freq(key)
            report["channels"][f"gyro_{key}"] = {
                **_diff_metric(sel_t, [csv_gyro[key][i] for i in sel], bb_t_ms,
                               bb_gyro[key], lag_ms),
                "freq_csv_hz": fc,
                "freq_bb_hz": fb,
            }
        for key in ("rc_a", "rc_e", "rc_t", "rc_r"):
            report["channels"][key] = _diff_metric(sel_t, [csv_rc[key][i] for i in sel],
                                                   bb_t_ms, bb_rc[key], lag_ms)
        for key in ("m0", "m1", "m2", "m3"):
            if key in bb_motor:
                report["channels"][key] = _diff_metric(sel_t, [csv_motor[key][i] for i in sel],
                                                       bb_t_ms, bb_motor[key], lag_ms)
    return report


def _fmt_report(rep: dict) -> str:
    lines = []
    lines.append(f"csv: {rep['csv']} ({rep['csv_rows']} строк)")
    lines.append(f"bbl: {rep['bbl']} (логов {rep['bbl_logs']}, кадров {rep['bbl_frames']}, "
                 f"dur {rep['bbl_duration_ms']:.1f} мс)")
    lines.append(f"firmware: {rep['bbl_header']['firmware']} | looptime {rep['bbl_header']['looptime_us']}"
                 f" мкс | I {rep['bbl_header']['i_interval']} P {rep['bbl_header']['p_interval']}")
    lines.append(f"overlap: {rep['overlap_ms']:.1f} мс | lag(roll): {rep['lag_ms_roll']:.1f} мс")
    if rep["lag_candidates"]:
        lines.append("lag candidates: " + ", ".join(
            f"{k}: {v['lag_ms']:.1f} мс (rms {v['rms']:.3g})"
            for k, v in rep["lag_candidates"].items()))
    lines.append(f"{'channel':<12} {'rms':>10} {'max':>10} {'mean':>10} "
                 f"{'amp_csv':>10} {'amp_bb':>10} {'f_csv':>8} {'f_bb':>8}")
    for k, m in rep["channels"].items():
        fc = m.get("freq_csv_hz")
        fb = m.get("freq_bb_hz")
        lines.append(f"{k:<12} {m['rms']:>10.4g} {m['max']:>10.4g} {m['mean']:>10.4g} "
                     f"{m['amp_csv']:>10.4g} {m['amp_bb']:>10.4g} "
                     f"{(f'{fc:.2f}' if fc else '-'):>8} {(f'{fb:.2f}' if fb else '-'):>8}")
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description="T-151: сравнение CSV-лога полёта с BF Blackbox .bbl")
    ap.add_argument("--csv", required=True)
    ap.add_argument("--bbl", required=True)
    ap.add_argument("--json", default=None, help="путь JSON-отчёта")
    ap.add_argument("--no-align", dest="align", action="store_false", default=True)
    ap.add_argument("--max-lag-ms", type=float, default=50.0)
    ap.add_argument("--gyro-sign", default="+1,-1,-1",
                    help="знаки BB sensor frame -> FRD (по умолчанию +1,-1,-1)")
    args = ap.parse_args(argv)
    try:
        signs = [float(x) for x in args.gyro_sign.split(",")]
        if len(signs) != 3:
            raise ValueError
    except ValueError:
        print("ERROR: --gyro-sign expects 3 comma-separated numbers", file=sys.stderr)
        return 2
    args.gyro_sign = signs
    try:
        rep = compare(Path(args.csv), Path(args.bbl), args)
    except (OSError, ValueError, BlackboxError) as exc:
        print(f"compare_flight_log_bb: ERROR: {exc}", file=sys.stderr)
        return 1
    print(_fmt_report(rep))
    if args.json:
        Path(args.json).write_text(json.dumps(rep, indent=2, ensure_ascii=False), encoding="utf-8")
        print(f"json: {args.json}")
    return 0


if __name__ == "__main__":
    sys.exit(main())

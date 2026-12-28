#!/usr/bin/env python3
"""Генерация таблицы reset-регионов Betaflight для Emscripten WASM.

В WASM/LLVM не сохраняются именованные ELF/COFF-секции bf_data/bf_bss, поэтому
desktop-механизм soft-reset (bf_host_get_regions по границам секций) в WASM не
работает. Скрипт выполняется после сборки static-архива libfc_sitl_bf.a:

1. В wasm-объектах архива находит символы DATA, лежащие в сегментах
   .data*/.bss* (кроме .rodata* и .data.rel.ro*), и делает их глобальными;
   локальные (static) символы получают уникальные имена __mtbf_wasm_<...>.
2. Пишет сгенерированный C-файл с таблицей адресов/размеров этих символов и
   функцией bf_host_wasm_get_regions(); адреса разрешаются линкером как
   обычные relocations, поэтому таблица корректна для каждого executable
   и переживает оптимизации Emscripten/wasm-opt.
3. Пересобирает индекс архива (ranlib).

Скрипт не меняет поведение desktop-сборок (Windows/Linux): они по-прежнему
используют секции bf_data/bf_bss.
"""

import argparse
import os
import shutil
import subprocess
import sys


def read_uleb(data, pos):
    value = 0
    shift = 0
    while True:
        if pos >= len(data):
            raise ValueError("uleb: unexpected EOF")
        b = data[pos]
        pos += 1
        value |= (b & 0x7F) << shift
        if not (b & 0x80):
            return value, pos
        shift += 7
        if shift > 35:
            raise ValueError("uleb: too long")


def write_uleb(value):
    out = bytearray()
    while True:
        b = value & 0x7F
        value >>= 7
        if value:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def read_wstr(data, pos):
    n, pos = read_uleb(data, pos)
    if pos + n > len(data):
        raise ValueError("string: out of range")
    return data[pos:pos + n].decode("utf-8", "surrogateescape"), pos + n


def write_wstr(text):
    raw = text.encode("utf-8", "surrogateescape")
    return write_uleb(len(raw)) + raw


def parse_sections(data):
    if data[:8] != b"\x00asm\x01\x00\x00\x00":
        raise ValueError("not a wasm object")
    sections = []
    pos = 8
    while pos < len(data):
        sid = data[pos]
        pos += 1
        size, pos = read_uleb(data, pos)
        end = pos + size
        if end > len(data):
            raise ValueError("section out of range")
        sections.append((sid, data[pos:end]))
        pos = end
    return sections


def parse_linking_payload(payload):
    name, pos = read_wstr(payload, 0)
    if name != "linking":
        raise ValueError("not a linking section")
    version, pos = read_uleb(payload, pos)
    if version != 2:
        raise ValueError("unsupported linking section version %d" % version)
    subs = []
    while pos < len(payload):
        sub_id = payload[pos]
        pos += 1
        size, pos = read_uleb(payload, pos)
        end = pos + size
        if end > len(payload):
            raise ValueError("subsection out of range")
        subs.append((sub_id, payload[pos:end]))
        pos = end
    return subs


def parse_segments(sub_payload):
    count, pos = read_uleb(sub_payload, 0)
    segs = []
    for _ in range(count):
        name, pos = read_wstr(sub_payload, pos)
        align, pos = read_uleb(sub_payload, pos)
        flags, pos = read_uleb(sub_payload, pos)
        segs.append((name, align, flags))
    if pos != len(sub_payload):
        raise ValueError("segment info trailing bytes")
    return segs


def parse_symbols(sub_payload):
    count, pos = read_uleb(sub_payload, 0)
    syms = []
    for _ in range(count):
        start = pos
        if pos >= len(sub_payload):
            raise ValueError("symbol table truncated")
        kind = sub_payload[pos]
        pos += 1
        flags, pos = read_uleb(sub_payload, pos)
        info = {"kind": kind, "flags": flags, "raw": None, "name": None}
        if kind in (0, 2, 4, 5, 6):
            index, pos = read_uleb(sub_payload, pos)
            info["index"] = index
            if not (flags & 0x10):
                name, pos = read_wstr(sub_payload, pos)
                info["name"] = name
            elif flags & 0x40:
                name, pos = read_wstr(sub_payload, pos)
                info["name"] = name
        elif kind == 1:
            name, pos = read_wstr(sub_payload, pos)
            info["name"] = name
            if not (flags & 0x10):
                seg, pos = read_uleb(sub_payload, pos)
                off, pos = read_uleb(sub_payload, pos)
                size, pos = read_uleb(sub_payload, pos)
                info["seg"] = seg
                info["off"] = off
                info["size"] = size
        elif kind == 3:
            section, pos = read_uleb(sub_payload, pos)
            info["section"] = section
        else:
            raise ValueError("unknown symbol kind %d" % kind)
        if (flags & 0x40) and info.get("name") is None:
            name, pos = read_wstr(sub_payload, pos)
            info["name"] = name
        info["raw"] = sub_payload[start:pos]
        syms.append(info)
    if pos != len(sub_payload):
        raise ValueError("symbol table trailing bytes")
    return syms


def encode_local_data_symbol(flags, name, seg, off, size):
    return (bytes([1]) + write_uleb(flags) + write_wstr(name) +
            write_uleb(seg) + write_uleb(off) + write_uleb(size))


def is_reset_segment(name):
    if name.startswith(".rodata"):
        return False
    if name.startswith(".data.rel.ro"):
        return False
    if name.startswith(".data") or name.startswith(".bss"):
        return True
    if name.startswith(".sdata") or name.startswith(".sbss"):
        return True
    return False


def process_object(raw, member_index, region_counter):
    """Возвращает (новый_байты_объекта, список регионов)."""
    sections = parse_sections(raw)
    new_sections = []
    found_linking = 0
    regions = []
    for sid, payload in sections:
        if sid != 0:
            new_sections.append((sid, payload))
            continue
        name, _ = read_wstr(payload, 0)
        if name != "linking":
            new_sections.append((sid, payload))
            continue
        found_linking += 1
        subs = parse_linking_payload(payload)
        new_subs = []
        seg_names = []
        for sub_id, sub_payload in subs:
            if sub_id == 5:
                segs = parse_segments(sub_payload)
                seg_names = [s[0] for s in segs]
        for sub_id, sub_payload in subs:
            if sub_id != 8:
                new_subs.append((sub_id, sub_payload))
                continue
            syms = parse_symbols(sub_payload)
            encoded = [write_uleb(len(syms))]
            for sym_index, sym in enumerate(syms):
                kind = sym["kind"]
                flags = sym["flags"]
                name = sym.get("name") or ""
                if (kind == 1 and not (flags & 0x10) and
                        "seg" in sym and sym["seg"] < len(seg_names)):
                    seg_name = seg_names[sym["seg"]]
                    if is_reset_segment(seg_name) and sym["name"]:
                        asm_name = sym["name"]
                        if flags & 0x2:
                            region_counter[0] += 1
                            asm_name = "__mtbf_wasm_%d_%d" % (member_index, sym_index)
                            flags &= ~0x2
                            encoded.append(encode_local_data_symbol(
                                flags, asm_name, sym["seg"], sym["off"], sym["size"]))
                        else:
                            encoded.append(sym["raw"])
                        is_bss = seg_name.startswith(".bss") or seg_name.startswith(".sbss")
                        regions.append((is_bss, asm_name, sym["size"]))
                        continue
                encoded.append(sym["raw"])
            new_subs.append((sub_id, b"".join(encoded)))
        # Собираем linking payload заново (name + version 2 + subsections).
        body = bytearray()
        body += write_wstr("linking") + write_uleb(2)
        for sub_id, sub_payload in new_subs:
            body.append(sub_id)
            body += write_uleb(len(sub_payload))
            body += sub_payload
        new_sections.append((sid, bytes(body)))
    if found_linking != 1:
        raise ValueError("expected exactly one linking section, got %d" % found_linking)
    out = bytearray(b"\x00asm\x01\x00\x00\x00")
    for sid, payload in new_sections:
        out.append(sid)
        out += write_uleb(len(payload))
        out += payload
    return bytes(out), regions


def parse_ar(data):
    if not data.startswith(b"!<arch>\n"):
        raise ValueError("not an ar archive")
    pos = 8
    members = []
    while pos < len(data):
        if pos + 60 > len(data):
            raise ValueError("ar header truncated")
        header = data[pos:pos + 60]
        if header[58:60] != b"`\n":
            raise ValueError("bad ar header magic")
        name_field = header[0:16].decode("ascii", "replace")
        size = int(header[48:58].decode("ascii").strip())
        payload = data[pos + 60:pos + 60 + size]
        if len(payload) != size:
            raise ValueError("ar member truncated")
        members.append([header, payload])
        pos += 60 + size
        if size & 1:
            if pos < len(data) and data[pos:pos + 1] == b"\n":
                pos += 1
    return members


def write_ar(members):
    out = bytearray(b"!<arch>\n")
    for header, payload in members:
        h = bytearray(header)
        h[48:58] = ("%-10d" % len(payload)).encode("ascii")
        out += bytes(h)
        out += payload
        if len(payload) & 1:
            out += b"\n"
    return bytes(out)


def is_special_member(header):
    name = header[0:16].decode("ascii", "replace").strip()
    return name in ("/", "//", "/SYM64/")


def generate_c(regions, out_path):
    data_regions = [r for r in regions if not r[0]]
    bss_regions = [r for r in regions if r[0]]
    lines = []
    lines.append("/* Сгенерировано scripts/wasm_bf_reset_gen.py — не редактировать. */")
    lines.append("#include <stddef.h>")
    lines.append("#include \"bf_host.h\"")
    lines.append("")
    for i, (_is_bss, name, _size) in enumerate(regions):
        esc = name.replace("\\", "\\\\").replace('"', '\\"')
        lines.append("extern unsigned char mtbf_sym_%d[] __asm__(\"%s\");" % (i, esc))
    lines.append("")
    lines.append("int bf_host_wasm_get_regions(bf_host_mem_region *data, int *data_count,")
    lines.append("                             bf_host_mem_region *bss, int *bss_count) {")
    lines.append("    if (!data || !data_count || !bss || !bss_count)")
    lines.append("        return -1;")
    # Составляем списки пар (символ, размер).
    line = "    data[%d].start = (void *)mtbf_sym_%d; data[%d].size = %du;"
    # Индексы в obщем массиве regions; соберём отдельно.
    data_items = []
    bss_items = []
    for i, (is_bss, _name, size) in enumerate(regions):
        (bss_items if is_bss else data_items).append((i, size))
    for pos, (orig_idx, size) in enumerate(data_items):
        lines.append("    data[%d].start = (void *)mtbf_sym_%d;" % (pos, orig_idx))
        lines.append("    data[%d].size = %du;" % (pos, size))
    for pos, (orig_idx, size) in enumerate(bss_items):
        lines.append("    bss[%d].start = (void *)mtbf_sym_%d;" % (pos, orig_idx))
        lines.append("    bss[%d].size = %du;" % (pos, size))
    lines.append("    *data_count = %d;" % len(data_items))
    lines.append("    *bss_count = %d;" % len(bss_items))
    lines.append("    return (%d > 0 && %d > 0) ? 0 : 1;" % (len(data_items), len(bss_items)))
    lines.append("}")
    lines.append("")
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)
    with open(out_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--archive", required=True)
    ap.add_argument("--out-c", required=True)
    ap.add_argument("--ranlib", required=True)
    args = ap.parse_args()

    with open(args.archive, "rb") as f:
        members = parse_ar(f.read())

    new_members = []
    all_regions = []
    region_counter = [0]
    member_index = 0
    for header, payload in members:
        if is_special_member(header):
            name = header[0:16].decode("ascii", "replace").strip()
            if name == "/":
                # Индекс символов пересоберём ranlib-ом.
                continue
            new_members.append([header, payload])
            continue
        member_index += 1
        if payload[:8] == b"\x00asm\x01\x00\x00\x00":
            new_payload, regions = process_object(payload, member_index, region_counter)
            all_regions.extend(regions)
            new_members.append([header, new_payload])
        else:
            new_members.append([header, payload])

    # Дубликаты глобальных имён недопустимы: локальные уже переименованы.
    seen = set()
    for _is_bss, name, _size in all_regions:
        if name in seen:
            raise ValueError("duplicate globalized data symbol: %s" % name)
        seen.add(name)

    with open(args.archive, "wb") as f:
        f.write(write_ar(new_members))

    ranlib = args.ranlib
    found = shutil.which(ranlib)
    if found:
        ranlib = found
    subprocess.check_call([ranlib, args.archive])
    generate_c(all_regions, args.out_c)
    n_data = sum(1 for r in all_regions if not r[0])
    n_bss = len(all_regions) - n_data
    print("wasm_bf_reset_gen: regions=%d (data=%d bss=%d)" %
          (len(all_regions), n_data, n_bss))


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:  # noqa: BLE001
        print("wasm_bf_reset_gen: ERROR: %s" % exc, file=sys.stderr)
        sys.exit(1)

#!/usr/bin/env python3
"""finalize_atlas.py — .r8 -> PNG (8-bit grayscale, 256x256) + metrics.js + хеши.

Запуск: python atlas/finalize_atlas.py atlas
Stdlib only. Детерминированно: PNG filter 0, zlib level 9, без метаданных.
"""
import base64
import hashlib
import json
import os
import struct
import sys
import zlib

FONTS = ("ui_font", "ui_font_small")


def write_gray_png(path: str, width: int, height: int, data: bytes) -> None:
    assert len(data) == width * height
    raw = bytearray()
    for y in range(height):
        raw.append(0)  # filter 0
        raw.extend(data[y * width:(y + 1) * width])

    def chunk(tag: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(tag + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + tag + payload + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)
    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main() -> int:
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    metrics_path = os.path.join(out_dir, "metrics.json")
    with open(metrics_path, "r", encoding="utf-8") as f:
        metrics = json.load(f)
    for name in FONTS:
        r8_path = os.path.join(out_dir, name + ".r8")
        with open(r8_path, "rb") as f:
            data = f.read()
        if len(data) != 256 * 256:
            raise SystemExit(f"{name}.r8: expected 65536 bytes, got {len(data)}")
        if set(data) - {0, 255}:
            raise SystemExit(f"{name}.r8: non-monochrome bytes")
        png_path = os.path.join(out_dir, name + ".png")
        write_gray_png(png_path, 256, 256, data)
        with open(png_path, "rb") as f:
            png_bytes = f.read()
        font = metrics["fonts"][name]
        font["r8_sha256"] = hashlib.sha256(data).hexdigest()
        font["png_sha256"] = hashlib.sha256(png_bytes).hexdigest()
        font["png_data_uri"] = "data:image/png;base64," + base64.b64encode(png_bytes).decode("ascii")
        font["png"] = name + ".png"
        font["r8"] = name + ".r8"
        font["atlas_w"] = 256
        font["atlas_h"] = 256
        font["cell"] = 16
        font["cols"] = 16
        font["rows"] = 16
    metrics["fonts"]["ui_font"]["baseline_y"] = 12
    metrics["fonts"]["ui_font_small"]["baseline_y"] = 12
    with open(metrics_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(metrics, f, ensure_ascii=False, separators=(",", ":"), sort_keys=False)
        f.write("\n")
    js = "/* Сгенерировано atlas/finalize_atlas.py из metrics.json — не править вручную. */\n"
    js += "window.MT_ATLAS = " + json.dumps(metrics, ensure_ascii=False, separators=(",", ":")) + ";\n"
    with open(os.path.join(out_dir, "metrics.js"), "w", encoding="utf-8", newline="\n") as f:
        f.write(js)
    print("finalize: ui_font png", metrics["fonts"]["ui_font"]["png_sha256"][:16],
          "r8", metrics["fonts"]["ui_font"]["r8_sha256"][:16])
    print("finalize: ui_font_small png", metrics["fonts"]["ui_font_small"]["png_sha256"][:16],
          "r8", metrics["fonts"]["ui_font_small"]["r8_sha256"][:16])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

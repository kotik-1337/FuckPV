#!/usr/bin/env python3
"""contrast.py — расчёт контраста WCAG 2.x для палитр вариантов 06_ui_design_night_crt.

Формула из WCAG 2.1 (relative luminance, sRGB):
  L = 0.2126 R + 0.7152 G + 0.0722 B,  c = c8/255; c <= 0.03928 ? c/12.92 : ((c+0.055)/1.055)^2.4
  ratio = (L1 + 0.05) / (L2 + 0.05)
Пишет contrast_report.json и .md; печатает минимумы.
"""
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PALETTES = {
    "v1-fosfor": {
        "bg": "#050A0C", "bg2": "#081215", "panel": "#0C1B1F", "panel2": "#0F2E2C",
        "line": "#16363C", "line2": "#2B6A6E", "hi": "#D8F4EC", "dim": "#6E9A94",
        "ok": "#35E29A", "amber": "#FFC24D", "cyan": "#4BE0FF", "err": "#FF5A36", "warn": "#FFD23F",
        "focus_bg": "#FFC24D", "focus_fg": "#050A0C", "hint_bg": "#081215",
        "focus_text": "#050A0C", "focus_dim": "#050A0C", "focus_accent": "#050A0C",
        "dim_on_focus": "#6E9A94",
    },
    "v2-amber": {
        "bg": "#0A0704", "bg2": "#120C06", "panel": "#1A1108", "panel2": "#281A0B",
        "line": "#3D2811", "line2": "#7A541F", "hi": "#FFE9C7", "dim": "#B08F5E",
        "ok": "#D7E06A", "amber": "#FFB547", "cyan": "#8FE3C0", "err": "#FF5A36", "warn": "#FFD23F",
        "focus_bg": "#281A0B", "focus_fg": "#FFB547", "hint_bg": "#120C06",
        "focus_text": "#FFB547", "focus_dim": "#FFB547", "focus_accent": "#FFB547",
        "dim_on_focus": "#FFB547",
    },
    "v3-cyan": {
        "bg": "#04080D", "bg2": "#08131C", "panel": "#0D1D2A", "panel2": "#123044",
        "line": "#1E3A52", "line2": "#3C7EA6", "hi": "#E6F6FF", "dim": "#86A9BE",
        "ok": "#35E29A", "amber": "#FFC24D", "cyan": "#4BE0FF", "err": "#FF5A36", "warn": "#FFD23F",
        "focus_bg": "#4BE0FF", "focus_fg": "#04080D", "hint_bg": "#08131C",
        "focus_text": "#04080D", "focus_dim": "#04080D", "focus_accent": "#04080D",
        "dim_on_focus": "#86A9BE",
    },
}


def srgb(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def lum(hex_color):
    h = hex_color.lstrip("#")
    r, g, b = int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)
    return 0.2126 * srgb(r) + 0.7152 * srgb(g) + 0.0722 * srgb(b)


def contrast(a, b):
    la, lb = lum(a), lum(b)
    hi, lo = max(la, lb), min(la, lb)
    return round((hi + 0.05) / (lo + 0.05), 2)


def pairs(p):
    f, d = p["focus_text"], p["focus_dim"]
    return {
        "text_on_bg": contrast(p["hi"], p["bg"]),
        "text_on_panel": contrast(p["hi"], p["panel"]),
        "text_on_bg2": contrast(p["hi"], p["bg2"]),
        "dim_on_panel": contrast(p["dim"], p["panel"]),
        "dim_on_bg": contrast(p["dim"], p["bg"]),
        "dim_on_bg2": contrast(p["dim"], p["bg2"]),
        "ok_on_panel": contrast(p["ok"], p["panel"]),
        "amber_on_panel": contrast(p["amber"], p["panel"]),
        "cyan_on_panel": contrast(p["cyan"], p["panel"]),
        "err_on_panel": contrast(p["err"], p["panel"]),
        "warn_on_panel": contrast(p["warn"], p["panel"]),
        "line2_on_panel": contrast(p["line2"], p["panel"]),
        "line_on_bg": contrast(p["line"], p["bg"]),
        "focus_bg_on_panel": contrast(p["focus_bg"], p["panel"]),
        "focus_fg_on_focus_bg": contrast(f, p["focus_bg"]),
        "focus_dim_on_focus_bg": contrast(d, p["focus_bg"]),
        "focus_accent_on_panel2": contrast(p["focus_accent"], p["panel2"]),
        "focus_accent_on_panel": contrast(p["focus_accent"], p["panel"]),
        "focus_accent_on_bg": contrast(p["focus_accent"], p["bg"]),
        "text_on_panel2": contrast(p["hi"], p["panel2"]),
    }


def main():
    report = {"format_version": "wcag-contrast-1", "formula": "WCAG 2.1 relative luminance (sRGB)", "variants": {}}
    thresholds = {"text": 4.5, "large_or_ui": 3.0, "aaa": 7.0}
    for name, p in PALETTES.items():
        c = pairs(p)
        v = {"palette": p, "contrast": c,
             "pass": {
                 "text_AA": c["text_on_bg"] >= 4.5 and c["text_on_panel"] >= 4.5,
                 "dim_AA": c["dim_on_panel"] >= 4.5 and c["dim_on_bg2"] >= 4.5,
                 "focus_AA": c["focus_fg_on_focus_bg"] >= 4.5 and c["focus_dim_on_focus_bg"] >= 4.5,
                 "focus_AAA": c["focus_fg_on_focus_bg"] >= 7.0,
                 "border_3": c["line2_on_panel"] >= 1.5 and c["line_on_bg"] >= 1.2,
             }}
        report["variants"][name] = v
    with open(os.path.join(ROOT, "colors", "contrast_report.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
        f.write("\n")
    md = ["# Контраст вариантов (WCAG 2.1, sRGB)", "",
          "| Пара | V1 Фосфор | V2 Янтарь | V3 Циан |",
          "|---|---:|---:|---:|"]
    keys = list(report["variants"]["v1-fosfor"]["contrast"].keys())
    for k in keys:
        md.append(f"| `{k}` | {report['variants']['v1-fosfor']['contrast'][k]} | "
                  f"{report['variants']['v2-amber']['contrast'][k]} | {report['variants']['v3-cyan']['contrast'][k]} |")
    with open(os.path.join(ROOT, "colors", "contrast_report.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(md) + "\n")
    for name, v in report["variants"].items():
        c = v["contrast"]
        print(f"{name}: text={c['text_on_bg']}/{c['text_on_panel']} dim={c['dim_on_panel']}/{c['dim_on_bg2']} "
              f"focus_fg={c['focus_fg_on_focus_bg']} focus_dim={c['focus_dim_on_focus_bg']} "
              f"focus_on_panel2={c['focus_accent_on_panel2']} ok={c['ok_on_panel']} cyan={c['cyan_on_panel']} pass={v['pass']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

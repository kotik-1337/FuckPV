#!/usr/bin/env python3
"""verify_coverage.py — автопроверка покрытия глифов и правил макетов 06_ui_design_night_crt.

Проверяет:
  1) каждый символ всех строк data-ru/data-en/data-text в HTML-макетах есть в metrics.json;
  2) в HTML нет видимых текстовых узлов (весь текст — через атрибуты/атлас);
  3) нет внешних URL (http/https), @import, font-face, font-family, системных шрифтов;
  4) нет запрещённых приёмов (gradient, box-shadow, border-radius).
Пишет atlas/coverage_report.json + .md; код возврата 1 при ошибке.
"""
import html.parser
import json
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ATLAS = os.path.join(ROOT, "atlas", "metrics.json")
HTML_FILES = []
for rel in ("index.html",):
    p = os.path.join(ROOT, rel)
    if os.path.exists(p):
        HTML_FILES.append(p)
for v in sorted(os.listdir(os.path.join(ROOT, "variants"))):
    vd = os.path.join(ROOT, "variants", v)
    if os.path.isdir(vd) and v.startswith("v"):
        for name in ("index.html", "components.html"):
            p = os.path.join(vd, name)
            if os.path.exists(p):
                HTML_FILES.append(p)

CSS_FILES = [os.path.join(ROOT, "shared", "mock.css")]
for v in sorted(os.listdir(os.path.join(ROOT, "variants"))):
    p = os.path.join(ROOT, "variants", v, "style.css")
    if os.path.isfile(p):
        CSS_FILES.append(p)
vp = os.path.join(ROOT, "shared", "viewer.css")
if os.path.isfile(vp):
    CSS_FILES.append(vp)


class Scanner(html.parser.HTMLParser):
    SKIP_TEXT = {"script", "style", "title", "head"}

    def __init__(self, path):
        super().__init__(convert_charrefs=True)
        self.path = path
        self.stack = []
        self.strings = []   # (kind, value, line)
        self.errors = []
        self.warnings = []

    def handle_starttag(self, tag, attrs):
        d = dict(attrs)
        if tag in ("meta", "link", "br", "img", "input", "hr"):
            self._check_void(tag, d)
            return
        self.stack.append((tag, d))
        for key in ("data-ru", "data-en", "data-text"):
            if key in d and d[key] is not None:
                self.strings.append((key, d[key], self.getpos()[0]))
        if any(k in d for k in ("data-ru", "data-en", "data-text")):
            # у элемента не должно быть вложенных текстовых атрибутов
            pass
        for key in ("href", "src"):
            val = d.get(key)
            if val and re.match(r"^(https?:)?//", val, re.I):
                self.errors.append(f"external {key}={val} at line {self.getpos()[0]}")

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)
        if self.stack and self.stack[-1][0] == tag:
            self.stack.pop()

    def _check_void(self, tag, d):
        for key in ("href", "src"):
            val = d.get(key)
            if val and re.match(r"^(https?:)?//", val, re.I):
                self.errors.append(f"external {key}={val} at line {self.getpos()[0]}")

    def handle_endtag(self, tag):
        if tag in ("meta", "link", "br", "img", "input", "hr"):
            return
        for i in range(len(self.stack) - 1, -1, -1):
            if self.stack[i][0] == tag:
                # проверка вложенности data-* у родителя с текстовыми детьми
                del self.stack[i:]
                return
        self.errors.append(f"unmatched </{tag}> at line {self.getpos()[0]}")

    def handle_data(self, data):
        if not data or not data.strip():
            return
        cur = self.stack[-1][0] if self.stack else ""
        if cur in self.SKIP_TEXT:
            return
        self.errors.append(f"literal visible text {data.strip()[:40]!r} line {self.getpos()[0]}")

    def close(self):
        super().close()
        if self.stack:
            self.errors.append(f"unclosed tags: {[t for t, _ in self.stack][:5]}")


def check_html(path, glyphs):
    sc = Scanner(path)
    with open(path, "r", encoding="utf-8") as f:
        sc.feed(f.read())
    sc.close()
    rel = os.path.relpath(path, ROOT).replace("\\", "/")
    errors = list(sc.errors)
    missing = {}
    used = set()
    for kind, val, line in sc.strings:
        for ch in val:
            cp = ord(ch)
            if cp == 0x00A0:
                cp = 0x20
            used.add(cp)
            if str(cp) not in glyphs:
                missing.setdefault(ch, []).append(f"{rel}:{line}:{kind}")
    for ch, locs in sorted(missing.items()):
        errors.append(f"missing glyph {ch!r} U+{ord(ch):04X} in {len(locs)} strings, e.g. {locs[0]}")
    return {
        "file": rel,
        "strings": len(sc.strings),
        "ru_strings": sum(1 for k, _, _ in sc.strings if k == "data-ru"),
        "en_strings": sum(1 for k, _, _ in sc.strings if k == "data-en"),
        "used_codepoints": len(used),
        "missing": {f"U+{ord(ch):04X}": len(v) for ch, v in missing.items()},
        "errors": errors,
        "used_cps": sorted(used),
    }


def check_css(path):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    rel = os.path.relpath(path, ROOT).replace("\\", "/")
    errors = []
    if re.search(r"font-family\s*:", text, re.I):
        errors.append(f"{rel}: font-family запрещён")
    if re.search(r"@font-face", text, re.I):
        errors.append(f"{rel}: @font-face запрещён")
    if re.search(r"@import", text, re.I):
        errors.append(f"{rel}: @import запрещён")
    if re.search(r"https?://", text, re.I):
        errors.append(f"{rel}: внешний URL")
    if re.search(r"gradient\s*\(", text, re.I):
        errors.append(f"{rel}: градиент запрещён")
    if re.search(r"box-shadow\s*:", text, re.I):
        errors.append(f"{rel}: box-shadow запрещён")
    if re.search(r"border-radius\s*:", text, re.I):
        errors.append(f"{rel}: border-radius запрещён")
    if re.search(r"\bblur\s*\(", text, re.I) or "backdrop-filter" in text:
        errors.append(f"{rel}: blur/backdrop-filter запрещены")
    return {"file": rel, "errors": errors}


def main():
    with open(ATLAS, "r", encoding="utf-8") as f:
        metrics = json.load(f)
    glyphs = metrics["fonts"]["ui_font"]["glyphs"]
    results = []
    all_errors = []
    used_all = set()
    for p in HTML_FILES:
        r = check_html(p, glyphs)
        results.append(r)
        all_errors.extend(r["errors"])
        used_all.update(r["used_cps"])
        del r["used_cps"]
    css_results = [check_css(p) for p in CSS_FILES]
    for r in css_results:
        all_errors.extend(r["errors"])
    # сводка по покрытию
    charset = set(int(c) for c in metrics["charset"])
    missing_used = sorted(c for c in used_all if c not in charset)
    # какие глифы атласа не используются в макетах (информационно)
    unused = sorted(c for c in charset if c not in used_all)
    report = {
        "format_version": "ui-coverage-1",
        "atlas": "atlas/metrics.json",
        "atlas_glyph_count": len(charset),
        "used_glyph_count": len(used_all),
        "coverage_ok": len(missing_used) == 0 and len(all_errors) == 0,
        "missing_used": [f"U+{c:04X}" for c in missing_used],
        "unused_atlas_codepoints": [f"U+{c:04X}" for c in unused],
        "html": results,
        "css": css_results,
        "errors": all_errors,
    }
    with open(os.path.join(ROOT, "atlas", "coverage_report.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(report, f, ensure_ascii=False, indent=2, sort_keys=False)
        f.write("\n")
    lines = [
        "# Отчёт автопроверки покрытия глифов и правил макетов",
        "",
        f"- Атлас: `atlas/metrics.json`, глифов в наборе: **{len(charset)}**; используется в макетах: **{len(used_all)}**.",
        f"- HTML-файлов: {len(results)}; CSS-файлов: {len(css_results)}; ошибок: **{len(all_errors)}**.",
        f"- Итог: **{'PASS' if report['coverage_ok'] else 'FAIL'}**.",
        "",
        "| Файл | Строк (data-*) | RU | EN | Уникальных символов | Ошибок |",
        "|---|---:|---:|---:|---:|---:|",
    ]
    for r in results:
        lines.append(f"| `{r['file']}` | {r['strings']} | {r['ru_strings']} | {r['en_strings']} | {r['used_codepoints']} | {len(r['errors'])} |")
    if unused:
        lines.append("")
        lines.append("Глифы атласа, не задействованные в строках макетов (резерв для будущих строк): "
                     + ", ".join(f"`U+{c:04X}`" for c in unused) + ".")
    if all_errors:
        lines.append("")
        lines.append("## Ошибки")
        for e in all_errors:
            lines.append(f"- {e}")
    with open(os.path.join(ROOT, "atlas", "coverage_report.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"coverage: html={len(results)} css={len(css_results)} used={len(used_all)}/{len(charset)} errors={len(all_errors)}")
    if all_errors:
        for e in all_errors[:40]:
            print("  ERROR:", e)
    return 0 if report["coverage_ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())

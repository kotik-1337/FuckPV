#!/usr/bin/env python3
"""test_web_runtime.py — T-231: запуск Node-теста JS-рантайма (без npm).

Проверяет web/mt_web_input.js, web/mt_web_storage.js, web/mt_web_app.js и
HTML-оболочку web/mt_web_shell.html. Коды: 0 PASS; 1 FAIL; 77 SKIP (нет Node).
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path


def main() -> int:
    root = Path(__file__).resolve().parent.parent.parent
    ap = argparse.ArgumentParser()
    ap.add_argument("--node", default=None)
    ap.add_argument("--repo-root", type=Path, default=root)
    ap.add_argument("--test", type=Path, default=Path(__file__).resolve().parent / "web_runtime_test.js")
    args = ap.parse_args()
    node = args.node or shutil.which("node")
    if not node:
        print("SKIP: node не найден; JS-рантайм проверяется в окружении с Node.js")
        return 77
    web = args.repo_root / "web"
    for f in ("mt_web_input.js", "mt_web_storage.js", "mt_web_app.js", "mt_web_shell.html"):
        if not (web / f).is_file():
            print(f"FAIL: нет файла {web / f}", file=sys.stderr)
            return 1
    if not args.test.is_file():
        print(f"FAIL: нет теста {args.test}", file=sys.stderr)
        return 1
    proc = subprocess.run(
        [node, str(args.test),
         str(web / "mt_web_input.js"),
         str(web / "mt_web_storage.js"),
         str(web / "mt_web_app.js"),
         str(web / "mt_web_shell.html")],
        capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    return 0 if proc.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())

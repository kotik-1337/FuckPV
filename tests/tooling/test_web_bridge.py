#!/usr/bin/env python3
"""test_web_bridge.py — T-229: запуск Node-теста JS-моста (web/mt_web_bridge.js).

Коды: 0 PASS; 1 FAIL; 77 SKIP (Node.js не найден).
"""
from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--node", default=None)
    ap.add_argument("--bridge", type=Path,
                    default=Path(__file__).resolve().parent.parent.parent / "web" / "mt_web_bridge.js")
    ap.add_argument("--test", type=Path,
                    default=Path(__file__).resolve().parent / "web_bridge_test.js")
    args = ap.parse_args()
    node = args.node or shutil.which("node")
    if not node:
        print("SKIP: node не найден; JS-мост проверяется в окружении с Node.js")
        return 77
    if not args.bridge.is_file():
        print(f"FAIL: нет моста {args.bridge}", file=sys.stderr)
        return 1
    proc = subprocess.run([node, str(args.test), str(args.bridge)],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    return 0 if proc.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())

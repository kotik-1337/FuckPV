#!/usr/bin/env python3
"""test_web_audio_js.py — T-259: запуск Node-теста web/mt_web_audio.js (без npm).
Коды: 0 PASS; 1 FAIL; 77 SKIP (нет Node).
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
    args = ap.parse_args()
    node = args.node or shutil.which("node")
    if not node:
        print("SKIP: node не найден; JS-аудио-мост проверяется окружением с Node.js")
        return 77
    web = args.repo_root / "web"
    js = web / "mt_web_audio.js"
    worklet = web / "mt_web_audio_worklet.js"
    test = Path(__file__).resolve().parent / "web_audio_test.js"
    for f in (js, worklet, test):
        if not f.is_file():
            print(f"FAIL: нет файла {f}", file=sys.stderr)
            return 1
    proc = subprocess.run([node, str(test), str(js), str(worklet)],
                          capture_output=True, text=True, encoding="utf-8", errors="replace")
    sys.stdout.write(proc.stdout)
    sys.stderr.write(proc.stderr)
    return 0 if proc.returncode == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())

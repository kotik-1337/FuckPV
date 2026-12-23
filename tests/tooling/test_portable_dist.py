#!/usr/bin/env python3
"""test_portable_dist.py — T-174: портативная сборка и динамические уровни.

Проверяет:
1. Рядом с mt_app лежат staging-каталоги levels/, presets/, assets/ui/.
2. Папка сборки копируется/переименовывается в temp (вне source/build) и запускается
   из другого cwd: уровень находится, в stdout/stderr нет абсолютного source-пути.
3. Новая папка уровня с метаданными (level.json) обнаруживается без правок
   C-кода; битая папка уровня пропускается без падения.
4. Загрузка уровня по metadata-id и сценарий работают из перенесённой папки.
"""
from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


class Checker:
    def __init__(self) -> None:
        self.checks = 0
        self.failures: list[str] = []

    def check(self, cond: bool, msg: str) -> None:
        self.checks += 1
        if not cond:
            self.failures.append(msg)
            print(f"FAIL: {msg}", file=sys.stderr)


def run(cmd: list[str], cwd: Path, timeout: int = 120) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(
            cmd,
            cwd=str(cwd),
            capture_output=True,
            text=True,
            encoding="utf-8",
            errors="replace",
            timeout=timeout,
        )
    except subprocess.TimeoutExpired as exc:
        return subprocess.CompletedProcess(cmd, 124, exc.stdout or "", exc.stderr or "timeout")


def path_variants(path: Path | str) -> list[str]:
    s = str(path)
    return sorted({s, s.replace("\\", "/"), s.replace("/", "\\")})


def leaks_path(out: str, path: Path | str) -> bool:
    return any(v and v in out for v in path_variants(path))


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--app", required=True)
    ap.add_argument("--source-root", required=True)
    ap.add_argument("--presets-dir", required=True)
    ap.add_argument("--workdir", required=True)
    args = ap.parse_args()

    chk = Checker()
    app = Path(args.app).resolve()
    build_dir = app.parent
    source_root = Path(args.source_root).resolve()
    work = Path(args.workdir).resolve()
    if work.exists():
        shutil.rmtree(work)
    work.mkdir(parents=True, exist_ok=True)

    # 1) Staging рядом с mt_app
    for d in ("levels", "presets", "assets/ui"):
        chk.check((build_dir / d).is_dir(), f"staging missing next to mt_app: {d}")
    chk.check((build_dir / "levels" / "race_ring" / "level.json").is_file(),
              "staging levels/race_ring/level.json missing")
    chk.check((build_dir / "levels" / "race_ring" / "race_ring.mtlvl").is_file(),
              "staging levels/race_ring/race_ring.mtlvl missing")
    chk.check((build_dir / "presets" / "drone_5_freestyle.json").is_file(),
              "staging presets/drone_5_freestyle.json missing")
    chk.check((build_dir / "assets" / "ui" / "manifest.json").is_file(),
              "staging assets/ui/manifest.json missing")

    # Portable-копия создаётся в системном temp вне source/build: в CI workdir лежит
    # внутри build dir под source_root, и путь копии иначе содержал бы source_root.
    portable_root = Path(tempfile.mkdtemp(prefix="mt_portable_"))
    try:
        # 2) Копируем/переименовываем папку сборки в temp
        portable = portable_root / "renamed-build-xyz"
        portable.mkdir(parents=True)
        shutil.copy2(app, portable / app.name)
        for dll in build_dir.glob("*.dll"):
            shutil.copy2(dll, portable / dll.name)
        for d in ("levels", "presets", "assets"):
            if (build_dir / d).is_dir():
                shutil.copytree(build_dir / d, portable / d)
        portable_app = portable / app.name
        chk.check(portable_app.is_file(), "copied mt_app missing")

        # 3) Динамический третий уровень + битая папка
        src_level = portable / "levels" / "race_ring"
        new_level = portable / "levels" / "zzz_test_zone"
        new_level.mkdir(parents=True)
        meta = {
            "format_version": "1.1",
            "meta": {
                "id": "zzz_test_zone",
                "name": "Zeta Proving Ground",
                "description": "Dynamically discovered test level",
                "mode": "freestyle",
                "difficulty": 4,
                "tags": ["dynamic", "test"],
            },
        }
        (new_level / "level.json").write_text(json.dumps(meta, ensure_ascii=False), encoding="utf-8")
        shutil.copy2(src_level / "race_ring.mtlvl", new_level / "zzz_test_zone.mtlvl")
        broken = portable / "levels" / "broken_zone"
        broken.mkdir(parents=True)
        (broken / "level.json").write_text('{"meta":{"id":"broken_zone"}}', encoding="utf-8")

        # 4) Запуск из другого cwd
        other_cwd = work / "other-cwd"
        other_cwd.mkdir()

        r = run([str(portable_app), "--headless", "--level", "zzz_test_zone", "--preset", "5",
                 "--frames", "3", "--width", "320", "--height", "180", "--no-save"], other_cwd)
        out = r.stdout + r.stderr
        chk.check(r.returncode == 0, f"portable run rc={r.returncode}: {r.stderr.strip()[:200]}")
        chk.check("mt_app: OK" in r.stdout, "portable run: missing OK")
        chk.check("zzz_test_zone" in r.stdout, "dynamic level id not discovered")
        chk.check("Zeta Proving Ground" in r.stdout, "dynamic level metadata name not discovered")
        chk.check("Dynamically discovered test level" in r.stdout,
                  "dynamic level metadata description not discovered")
        chk.check("broken_zone" not in r.stdout or "skipped=1" in r.stdout,
                  "broken level handling unexpected")
        chk.check("LEVELS dir=" in r.stdout, "LEVELS diagnostic missing")
        chk.check(not leaks_path(out, source_root),
                  "absolute source path leaked to runtime output")
        chk.check(not leaks_path(out, build_dir),
                  "original build dir path leaked (portable copy used)")

        # 5) Сценарий по умолчанию из перенесённой папки (первый уровень по метаданным)
        r2 = run([str(portable_app), "--headless", "--scenario", "stage4", "--frames", "40",
                  "--width", "320", "--height", "180", "--no-save"], other_cwd)
        out2 = r2.stdout + r2.stderr
        chk.check(r2.returncode == 0, f"portable stage4 rc={r2.returncode}: {r2.stderr.strip()[:200]}")
        chk.check("mt_app: OK" in r2.stdout, "portable stage4: missing OK")
        chk.check(".mtlvl" in r2.stdout, "portable stage4: level not loaded")
        chk.check(not leaks_path(out2, source_root), "portable stage4: source path leaked")
        chk.check("LEVELS dir=" + str(portable / "levels").replace("\\", "/") in r2.stdout
                  or str(portable / "levels").replace("\\", "/") in r2.stdout,
                  "levels dir not resolved relative to renamed mt_app")

        # 6) Отсутствующий уровень -> ошибка IO (3), без падения
        r3 = run([str(portable_app), "--headless", "--level", "no_such_level", "--frames", "1",
                  "--no-save"], other_cwd)
        chk.check(r3.returncode == 3, f"missing level rc={r3.returncode} (want 3)")
        chk.check(not leaks_path(r3.stdout + r3.stderr, source_root),
                  "missing level error leaks source path")
    finally:
        shutil.rmtree(portable_root, ignore_errors=True)

    # 7) Статическая проверка: CMake не задаёт абсолютные runtime-дефайны
    cmake = source_root / "CMakeLists.txt"
    if cmake.is_file():
        text = cmake.read_text(encoding="utf-8", errors="replace")
        for bad in ('MT_DEFAULT_LEVEL="${CMAKE_CURRENT_SOURCE_DIR}',
                    'MT_PRESETS_DIR="${CMAKE_CURRENT_SOURCE_DIR}',
                    'MT_LEVELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}',
                    'MT_ASSETS_UI_DIR="${CMAKE_CURRENT_SOURCE_DIR}'):
            # допустимо только в тестовых target'ах (test_level_colliders/test_ground_support);
            # проверяем, что в mt_app/mt_sim блоках этого нет
            chk.check(not (bad.split("=")[0] + '=' in text and
                           text.find(bad) != -1 and
                           "target_compile_definitions(mt_app" in
                           text[max(0, text.find(bad) - 900):text.find(bad) + 200] or
                           "target_compile_definitions(mt_sim" in
                           text[max(0, text.find(bad) - 500):text.find(bad) + 200]),
                      f"absolute compile-time path still in runtime target: {bad}")

    print(f"test_portable_dist: {chk.checks} checks, {len(chk.failures)} failures")
    return 1 if chk.failures else 0


if __name__ == "__main__":
    sys.exit(main())

# DEV_SETUP.md — развёртывание разработки на новой машине

**Назначение:** минимально достаточная инструкция, чтобы начать разработку FuckPV
на другом компьютере (Windows или Linux) и пройти те же гейты, что и текущая машина.
Продуктовые и процессные правила — `AGENTS.md`, `docs/ORCHESTRATOR.md` (§15 git-процесс),
`docs/PRODUCT_DECISIONS.md`, регламент ревью с product-owner — `human-review.md`.

**Единственный FC backend — Betaflight 4.5.1 SITL (ADR-045, с коммита `2fdd3be`):**
desktop (Windows x64/x86, Linux x86_64) и WASM (Emscripten/Node) собираются и
тестируются только с Betaflight. `-DMT_FC_BACKEND` принимает только `betaflight`
(default); любое другое значение даёт `FATAL_ERROR`. Локальный пресет `linux-arm64`
сохранён, но в CI не проверяется (job `linux-arm64` удалён в `59f9a14`).

## 1. Требования

- ОС: Windows 10/11 x64 (также x86/WOW64) или Linux x86_64 (Ubuntu 20.04+);
  для WASM — Linux или Windows с Emscripten/Node.
- CMake 3.28+, Ninja, Python 3.11+ (stdlib; `pyyaml` не требуется — vendored restricted
  loader в `tools/level_yaml.py`), Git с submodule `third_party/betaflight` (4.5.1, pinned)
  и `third_party/SDL` (3.4.22, pinned `4efb4a0…`) при `MT_ENABLE_SDL=ON`.
- Компиляторы:
  - Windows: **LLVM/clang-cl + lld-link** (официальный LLVM, проверено 20.1.8 и 23.1.3;
    CI закрепляет 20.1.8). Запускать из Developer Command Prompt (`vcvars64.bat` для x64,
    `vcvars32.bat` для x86) с `clang-cl`, `lld-link`, `ninja` в `PATH`. MSVC `link.exe`
    не поддерживается для BF soft-reset (объединяет секции `bf_data/bf_bss`) — нужен `lld-link`.
  - Linux: GCC 13+ (C17, strict-FP; x86_64; локально доступен кросс `aarch64-linux-gnu-gcc` + QEMU
    для пресета `linux-arm64`, в CI не проверяется).
  - WASM: **Emscripten 7.0.5** (`emcc`, `emar`, `emranlib` в `PATH` или активированный
    `emsdk`), Node.js 22/24.
- Пути с кириллицей на Windows ломают binutils/сборку — клонируй и собирай в ASCII-каталоге.
- Git/gh: см. `docs/ORCHESTRATOR.md` §15; remote `origin` (GitHub, CI) и `gitverse`
  (https://gitverse.ru/kotik1337/FuckPV), push в оба remote.

## 2. Клонирование и подготовка Betaflight

```bash
git clone --recurse-submodules https://github.com/kotik-1337/FuckPV.git
cd FuckPV
# либо, если репозиторий уже склонирован:
git submodule update --init --depth 1 third_party/betaflight
# SDL нужен только для desktop-сборок с MT_ENABLE_SDL=ON:
git submodule update --init --depth 1 third_party/SDL
```

CMake при конфигурации сам готовит `build/<preset>/bf-src` из submodule (commit
`77d01ba…`, Betaflight 4.5.1) и применяет патч-сет `src/fc_sitl/patches/`
(`prepare_betaflight.cmake` + `scripts/betaflight_patchset.py`; повторный запуск
идемпотентен по stamp; `-DBF_PREPARE_FORCE=ON` — переподготовка).

## 3. Пресеты сборки (BF-only)

Все пресеты — `CMakePresets.json`; актуальные:

| Платформа | Configure/build/test |
|---|---|
| Windows x64 clang-cl + SDL/Viewer (релизная) | `cmake --preset windows-clangcl` / `cmake --build --preset windows-clangcl` / `ctest --test-dir build/windows-clangcl -LE slow -j 4` |
| Windows x64 + внешний кэш (sccache/ccache) | `windows-clangcl-cache` |
| Windows x86 clang-cl + SDL/Viewer | `cmake --preset windows-x86-clangcl` (из x86 Native Tools / после `vcvars32.bat`) |
| Windows headless (без SDL/GL) | `windows-headless-nosdl` (x64), `windows-x86-headless-nosdl` (x86) |
| Linux x86_64 GCC + SDL/Viewer | `linux-gcc` |
| Linux ARM64 кросс + QEMU (локальный пресет; не в CI) | `linux-arm64` (toolchain `cmake/toolchains/aarch64-linux.cmake`) |
| WASM Release/Debug (Emscripten) | `wasm-release`, `wasm-debug` |
| Linux headless | `headless` |
| Linux GCC ASan+UBSan | `asan` |

Пример Windows x64 (после `vcvars64.bat`, из ASCII-каталога):

```powershell
cmake --preset windows-clangcl
cmake --build --preset windows-clangcl
ctest --test-dir build/windows-clangcl --output-on-failure -LE slow -j 4
```

Пример Linux x86_64:

```bash
cmake --preset linux-gcc
cmake --build --preset linux-gcc -j 4
ctest --test-dir build/linux-gcc --output-on-failure -LE slow -j 4
```

Пример WASM (Emscripten 7.0.5, Node):

```bash
cmake --preset wasm-release
cmake --build build/wasm-release -j 4
ctest --test-dir build/wasm-release --output-on-failure -LE slow
```

WASM-примечания:
- В wasm нет именованных секций `bf_data/bf_bss`, поэтому soft-reset BF в WASM
  реализован генерацией таблицы reset-регионов (`scripts/wasm_bf_reset_gen.py`,
  `bf_host_wasm_get_regions`): скрипт глобализует data/bss-символы в
  `libfc_sitl_bf.a` и создаёт `build/<preset>/generated/bf_wasm_reset_table.c`
  с адресными relocations. Desktop (Windows/Linux) по-прежнему использует
  секции `bf_data/bf_bss`.
- `test_fc_sitl_bf_msp` читает фикстуру с диска — в WASM включён `NODERAWFS`.
- Сетевые bridge-тесты в WASM используют `-sNODERAWSOCKETS=1` (реальный `node:net`,
  без npm-пакета `ws`) и `-sASYNCIFY=1` с `emscripten_sleep` для отдачи управления
  event loop Node; тесты проходят в `ctest -LE slow`.
- Для WASM `check_symbols.py` требует `wasm-objdump` (пакет `wabt` / `wasm-objdump`
  в `PATH`); при отсутствии инструмента проверка символов не выполняется.
  Флаги WASM-сборки проверяются как `python scripts/check_flags.py --compile-commands
  build/wasm-release/compile_commands.json --wasm` (флага `--platform` у `check_flags.py` нет).

## 4. Тесты и гейты

- Default-набор: `ctest --test-dir build/<preset> -LE slow -j 4`;
  slow-набор (полный double-run детерминизма уровней): `ctest --test-dir build/<preset> -L slow -j 2`.
- **Перед закрытием задачи/PR обязателен полный default-прогон**
  `ctest --test-dir build/<preset> --output-on-failure -LE slow -j 4` (для WASM —
  `ctest --test-dir build/wasm-release --output-on-failure -LE slow`). Выборочный прогон
  `ctest -R "<фильтр>"` допустим только как дополнение и **не заменяет** полный default-набор:
  в отчёте/журнале фиксируется результат полного прогона (и отдельно — выборочного, если он был).
  Если задача затрагивает slow-тесты/детерминизм, дополнительно запускается соответствующий `-L slow`.
- Полный default-набор можно запустить и без фильтра `-LE slow` (`ctest --test-dir build/<preset> -j 4`),
  но он включает slow-тесты и идёт дольше; фильтр `-R` не является заменой полному прогону.
- Метки CTest: `slow` — double-run level-детерминизм и полный `flight_control_parity`;
  `parity` — BF parity-сценарии; `fast` — быстрый профиль `flight_control_parity_fast`.
- Гейты (Python 3, из корня репозитория):

```bash
python scripts/check_deps.py --root . --modules modules.json
python scripts/check_flags.py --compile-commands build/<preset>/compile_commands.json                       # для WASM: + --wasm; для debug: + --allow-debug
python scripts/check_symbols.py --build-dir build/<preset> --platform windows                               # windows / linux / wasm
python scripts/check_mojibake.py --root .
git diff --check
```

- `check_deps` проверяет DAG модулей (`modules.json`), `check_flags` — strict-FP/детерминизм
  флаги в `compile_commands.json` (платформа определяется содержимым файла; для WASM —
  `--wasm`, для debug-пресетов — `--allow-debug`, отчёт `--json-out <file>`),
  `check_symbols` — отсутствие запрещённых libm/дублей и корректность платформенных объектных
  файлов, `check_mojibake` — UTF-8/кодировку.
  Примеры: `python scripts/check_flags.py --compile-commands build/windows-clangcl/compile_commands.json`,
  `python scripts/check_flags.py --compile-commands build/wasm-release/compile_commands.json --wasm`.
- CI: `.github/workflows/ci.yml` — Linux x64 (`linux-x64`), slow (`linux-x64-slow`, schedule/push
  main/dispatch), WASM/Node (`wasm-node`), llvmpipe (`llvmpipe-smoke`), SDL desktop
  (`linux-x64-sdl`, schedule/dispatch); `.github/workflows/betaflight.yml` — BF на Linux x86_64 и
  Windows (clang-cl, x64/x86). Linux ARM64/QEMU job и `windows-msvc` удалены (ARM64 — `59f9a14`,
  MSVC — T-213/ADR-045). Windows в CI: LLVM 20.1.8 (`clang-cl`, `lld-link`, `llvm-nm`,
  `llvm-objdump`), SHA submodule `77d01ba…` проверяется в обоих workflow; `ci.yml` и
  `betaflight.yml` пиннят actions по commit SHA.

## 5. Полезные замечания

- `scripts/check_symbols.py` разбирает и ELF/COFF, и `wasm-objdump -d`; самотест —
  ctest `check_symbols_selftest`.
- Для локального запуска `linux-arm64` под QEMU выставлен `MT_EMULATED=1`: функциональность/
  детерминизм/хеши проверяются, проверки бюджета времени (`us/tick`) пропускаются (в CI job
  `linux-arm64` удалён в `59f9a14`).
- `MT_COMPILER_CACHE=ON` (пресет `windows-clangcl-cache`) использует sccache/ccache,
  если он есть в `PATH`; без инструмента сборка идёт без кэша.
- Полные исторические заметки по модулям — `docs/handoff/*.md` (BF-only актуальное
  состояние; старые записи удалённых backend-ов не являются инструкциями).

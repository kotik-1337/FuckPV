# SOURCE_OFFER — предложение исходного кода

Продукт FuckPV распространяется под GNU General Public License v3.0 or later,
поскольку включает Betaflight 4.5.1 (GPL-3.0) в том же процессе.

Для каждой распространяемой сборки (бинарники Windows/Linux, WASM-бандл) Corresponding Source
включает: исходники монорепозитория на теге релиза, сабмодуль `third_party/betaflight` на теге
4.5.1 (commit `77d01ba3b76a22909d5f09cb0628820141f95eaa`, upstream
`https://github.com/betaflight/betaflight`), патч-сет `src/fc_sitl/patches/` (применяется при
сборке к копии `bf-src` скриптом `src/fc_sitl/bf_host/prepare_betaflight.cmake` и
`scripts/betaflight_patchset.py`), host-HAL и фасад Betaflight-бэкенда `src/fc_sitl/bf_host/` +
`src/fc_sitl/fc_betaflight.c`, скрипты сборки и флаги Emscripten (включая `scripts/wasm_bf_reset_gen.py`
для reset-таблицы WASM и `scripts/coff_rename_sections.py`), тексты лицензий
(`LICENSES/GPL-3.0-or-later.txt`, `LICENSES/MIT.txt`).

Betaflight 4.5.1 (GPL-3.0-or-later) статически линкуется в `fc_sitl_bf` и входит во **все**
сборки, включая WASM/web: сборка desktop (Windows x64/x86 clang-cl, Linux x86_64 GCC) и сборка
WASM (Emscripten) используют `-DMT_FC_BACKEND=betaflight` — единственный поддерживаемый FC
backend (ADR-045); для WASM дополнительно генерируется таблица reset-регионов
`bf_wasm_reset_table.c` (`scripts/wasm_bf_reset_gen.py`). Прежней сборки без Betaflight не
существует.

Способ предоставления исходников: публичный репозиторий
https://github.com/kotik-1337/FuckPV (тег релиза; архивы исходников — раздел Releases того же
репозитория). Для сборок, распространяемых отдельно от репозитория, в комплекте/описании
указывается ссылка на соответствующий тег и письменное предложение исходников по контакту ниже.

Контакт: GitHub Issues проекта — https://github.com/kotik-1337/FuckPV/issues
(отдельный почтовый адрес для запросов Corresponding Source на момент T-010 не опубликован).

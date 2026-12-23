# perf: core_powertrain (Stage 1)

**Дата:** 2026-12-15. **Окружение:** Windows 10 x64, GCC 16.2.0 `-O2` + strict-FP
(`mt_deterministic`), виртуализированное окружение; замеры зависят от нагрузки, разброс до +40 % (AUDIT-004 A-007).

| Сценарий | Замер | Бюджет | Статус |
|---|---|---|---|
| `pt_step` (4 мотора, полный контур: ESC+мотор+проп+батарея+шина), 100 000 тиков | 1,06–1,22 мкс/тик (0,122 с) | ≤10 мкс/тик (C4/бюджет powertrain) | PASS |
| WASM (Emscripten 7.0.5 / Node 24.19.0, в составе `cp_step`) | см. `docs/perf/core_physics.md` | — | PASS (справочно) |

**Команда замера:** `C:\Temp\fpv-build-final\test_core_powertrain.exe` (BENCH: 100 000 тиков,
`clock()/CLOCKS_PER_SEC`). Аллокаций в `pt_step` нет (выделение только в `pt_create`/`pt_destroy`);
`nm` показывает в горячих объектах только `mt_*`/`pt_*`.

**Вывод:** ориентир research 0,6–0,9 мкс/тик немного превышен (1,06–1,22), но бюджет ≤10 мкс/тик
соблюдён; причина — более полная модель Bluejay/термики. Оптимизация — после MVP (не блокирует).

## T-158 (2026-12-23): регрессия полного газа и demag

Исправлена formula demag-метрики в `pt_world.c` (`V_bus + |E|` вместо `V_bus - |E|`): на полном
газу 5" 6S ложный `demag_cut` давал пилу duty ~150 Гц и раскачку по всем осям. `test_core_powertrain`
(123 проверки) включает `test_full_throttle_demag`: `max_demag=0.406`, `min_duty=1.000`,
`spread=0.0000`, ESC RUN без fault. На прогоне T-158 (Windows x64 clang-cl 23.1.3, Release/Ninja,
виртуализированное окружение) `pt_step`: 0,79–0,80 мкс/тик (100 000 тиков) — бюджет ≤10 мкс/тик
соблюдён, горячий путь не менялся. Golden `hover/step/hover_fc/hover_bf` перегенерированы по
ADR-040 (двойная генерация + 3 replay byte-в-байт); подробности — `docs/perf/mt_sim.md`.


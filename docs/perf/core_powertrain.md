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

## T-002-frames-fix (2027-01-02): AUDIT-001-frames-fix и перегенерация golden

Исправления A-001/A-003/A-005/A-006/A-008/A-009/A-010 (подробно —
`docs/handoff/core_powertrain.md`). Замер Windows x64 clang-cl 23.1.3 / Ninja Release,
виртуализированная общая среда (нагружена): `test_core_powertrain.exe` BENCH `pt_step`
100 000 тиков — **4,94–5,41 мкс/тик** (3 прогона); бюджет ≤10 мкс/тик PASS (в тестовом
профиле 1800 активен лимит АКБ 39 А; аллокаций/libm в горячем пути не добавлено).

**Golden (ADR-040 §6, процедура `docs/perf/mt_sim.md`):** причина — расширение `pt_hash`
(A-008) меняет `cp_state_hash` всех сценариев; поведенческие правки A-001/A-005/A-010 для
условий сценариев (полные валидные кадры, T магнитов <100 °C, T АКБ <70 °C) эквивалентны,
A-003 в сценариях не достигает потолка 250k eRPM, A-006 не активен (`turtle_mode=0`).
Выполнено: двойная генерация replay (байт-в-байт совпала) + 3 replay (байт-в-байт совпали),
`--hash-every 100`, платформа `windows-gcc-local`; заголовки replay (байты 0..87) и размеры
файлов идентичны прежним, обновлены manifest/final/CRC; в `tests/replays/*.mtreplay` и
`tests/determinism/golden/*.hashes` — LF для hashes:

| Сценарий | Тиков | Хешей | replay SHA-256 | replay_crc32 | hashes SHA-256 | Финальный хеш |
|---|---|---|---|---|---|---|
| free_fall | 8000 | 81 | `af74f371…b003a` | `0xea11c7ba` | `755f613f…99be1` | `0xe2330cbc2a017189` |
| hover | 80000 | 801 | `773179db…189c` | `0xdce782db` | `de3d2761…11b4f` | `0x00ffe912330d844a` |
| step | 32000 | 321 | `b78d5f17…4f93` | `0x36ef3ff2` | `82a76775…f895` | `0x6f96984e072492db` |
| terminal | 96000 | 961 | `7bf4fbd4…2053` | `0x0ff07994` | `57a81518…29ec` | `0xc6e0a7c0b32784c1` |
| crash | 12000 | 121 | `d873e638…e689` | `0x1382f2cf` | `79f982b1…8497` | `0x5797a9ca043029c2` |
| hover_bf | 480000 | 4801 | `e20e8a40…307b` | `0xc554c5a2` | `1f744c53…a914` | `0x3df5f957218af683` |

Проверки: `test_core_powertrain` 300/300; `ctest -LE slow -j4` 104/104 (1 skip
`mt_app_gl_smoke`); `ctest -L slow` 3/3; `det_*` 6/6 и `replay_v1_v2` PASS; гейты
`check_deps`/`check_flags`/`check_symbols`/`check_mojibake`/`git diff --check` OK.


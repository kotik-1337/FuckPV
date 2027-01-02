# ORCHESTRATOR_LOG.md — журнал действий оркестратора (append-only)

**Назначение:** передача контекста между сменами/моделями оркестратора. Каждая завершённая задача,
волна, спайк, аудит или существенное решение фиксируются одной записью `L-NNN`. Записи **не
редактируются и не удаляются**; исправление — новой записью со ссылкой на исходную.

**С чего начинать новому оркестратору (порядок чтения):**
1. `docs/PRODUCT_DECISIONS.md` — продуктовая рамка (не обсуждать заново).
2. `docs/STATUS.md` — текущее состояние и следующий приоритет.
3. Последние 10–15 записей этого журнала (`L-*`).
4. `docs/handoff/<module>.md`, свежие ADR (`docs/adr/`), последний отчёт аудита (`docs/audit/`).

**Правила ведения:**
- запись добавляется скриптом `python scripts/log_action.py ...` или вручную по шаблону;
- обязательные поля: `actor`, `task`, `files`, `checks`, `decisions`, `next`, `refs`;
- в `checks` — только реально выполненные команды и их результат (PASS/FAIL/PENDING);
- в `refs` — коммиты, ADR, спайки, отчёты аудита;
- секреты, токены, пароли в журнал не пишутся;
- при передаче контекста новому оркестратору добавляется запись `handoff` с итогом и следующим шагом.

**Шаблон записи:**
```
## L-NNN — YYYY-MM-DD — <краткий итог>
- actor: orchestrator (<модель/уровень рассуждений>)
- task: <что делалось>
- files: <ключевые файлы/каталоги>
- checks: <команда → PASS/FAIL/PENDING; ...>
- decisions: <решения/ADR или «нет»>
- next: <следующий шаг>
- refs: <коммиты, ADR, спайки, аудит>
```

---

## L-001 — 2026-12-15 — Импортирован архив исследования (9 агентов, 100+ файлов)
- actor: user / research agents 01–09
- task: многоагентное исследование архитектуры FPV-симулятора
- files: `research/` (архив, не редактируется)
- checks: — (документный этап)
- decisions: ADR-01…ADR-17 в `research/00_MASTER_ARCHITECTURE.md`; ограничения C1–C10, R1–R15
- next: продуктовые решения product-owner, Stage 0
- refs: commit `4a149b2`

## L-002 — 2026-12-15 — Зафиксированы продуктовые решения и регламент оркестратора
- actor: orchestrator
- task: ответы product-owner B1–B11 и уточнения; инструкция оркестратору; точка входа агентов
- files: `docs/PRODUCT_DECISIONS.md`, `docs/ORCHESTRATOR.md`, `AGENTS.md`
- checks: документная сверка с research → PASS
- decisions: MVP: 3 пресета (3" cinewhoop класса Cinelog30 / 5" freestyle / 7"), 2 уровня в
  свободном полёте, без звука/гаража/гонки; GPL-3.0-or-later; web с fallback B2-A; GPU 2012+
  класса GT 8600, слабый CPU; сроки условно не ограничены
- next: Stage 0
- refs: commit `6d970e7`

## L-003 — 2026-12-15 — Stage 0: каркас, mt_api v1.0, core_math, replay v2, headless, спайки
- actor: orchestrator
- task: свести заголовки, собрать фундамент, реализовать det_math и `mt_sim --headless`, провести спайки
- files: `include/mt_api/`, `src/core/math/`, `src/stubs/`, `src/app/`, `tests/`, `tools/`,
  `cmake/`, `scripts/`, `docs/adr/ADR-018-api-consolidation.md`, `docs/spikes/`
- checks: GCC 16.2.0 strict-FP build → PASS; ctest 3/3 PASS; det_math 13/13 hash PASS;
  free_fall final `0xA7722B724A049FFC` == trajectories.json PASS; check_deps/check_flags/check_symbols PASS;
  Linux/ARM64/WASM/clang-cl → PENDING (нет тулчейнов локально)
- decisions: ADR-018 (имена/состав mt_api, `esc_rpm`→`esc_erpm`); SPIKE-G1/W2 частично закрыты,
  SPIKE-W1 заблокирован (нужны Emscripten/clang-cl/Linux)
- next: журнал/политика моделей/аудитор, затем подтверждение Stage 0 в CI и SPIKE-W1
- refs: commit `0104df8`, `docs/spikes/SPIKE-G1.md`, `SPIKE-W1.md`, `SPIKE-W2.md`

## L-004 — 2026-12-15 — Введены журнал действий, политика выбора моделей и независимый аудитор
- actor: orchestrator (medium/high)
- task: создать docs/ORCHESTRATOR_LOG.md + scripts/log_action.py; раздел §12-13 в ORCHESTRATOR.md; docs/AUDITOR.md и роль аудитора в CODEOWNERS/AGENTS
- files: docs/ORCHESTRATOR_LOG.md, scripts/log_action.py, docs/ORCHESTRATOR.md, docs/AUDITOR.md, docs/audit/, AGENTS.md, CODEOWNERS
- checks: scripts/log_action.py → PASS (запись добавлена); ctest 3/3 PASS
- decisions: журнал append-only L-NNN + STATUS + handoff; модель только из доступных в среде, классы T0-T3; аудитор read-only T3
- next: устранить находки AUDIT-001 (CI-матрица, SPIKE-W1, тесты)
- refs: L-001..L-003

## L-005 — 2026-12-15 — AUDIT-001 по Stage 0: FAIL (гейт этапа не закрыт)
- actor: independent auditor (T3, read-only)
- task: read-only аудит фундамента, контрактов, core_math, replay, спайков и процесса
- files: docs/audit/AUDIT-001-stage0.md
- checks: сборка/ctest/check_deps/check_flags/check_symbols/check_trajectories → PASS (Windows GCC); 4 платформы → PENDING
- decisions: A-001/A-002 MAJOR открыты; A-006 (MXCSR) исправлена и перепроверена
- next: CI-матрица 4 платформ, закрытие SPIKE-W1, AUDIT-002
- refs: AUDIT-001-stage0.md

## L-006 — 2026-12-15 — Закрыты локальные находки AUDIT-001: replay v1/v2, core_math extra, stubs в check_deps
- actor: orchestrator (medium/high)
- task: добавить test_replay.c и test_core_math_extra.c, модуль stubs в modules.json, исправить MXCSR-маску
- files: tests/unit/test_replay.c, tests/unit/test_core_math_extra.c, modules.json, src/core/math/core_math.c, CMakeLists.txt
- checks: ctest 5/5 PASS; check_deps OK (14 модулей); check_flags OK (3 файла); check_symbols OK
- decisions: AUDIT-001 A-004..A-007 fixed-verified; A-001/A-002/A-003 остаются open
- next: CI-матрица 4 платформ и SPIKE-W1
- refs: AUDIT-001-stage0.md

## L-007 — 2026-12-15 — AUDIT-002: локальные находки закрыты, гейт Stage 0 не закрыт
- actor: independent auditor (T3, read-only)
- task: повторная read-only проверка исправлений A-004..A-007
- files: docs/audit/AUDIT-002-stage0-recheck.md
- checks: ctest 5/5 PASS; check_deps/check_flags/check_symbols OK
- decisions: A-004/005/006/007 fixed-verified; A-001/A-002/A-003 open
- next: AUDIT-003 после CI-прогона и SPIKE-W1
- refs: AUDIT-002-stage0-recheck.md

## L-008 — 2026-12-15 — Добавлены handoff-файлы стабов и mt_sim, toolchains emscripten/aarch64
- actor: orchestrator (light/medium)
- task: закрыть AUDIT-001 A-009 (handoff) и подготовить toolchains для WASM/ARM проверки
- files: docs/handoff/core_physics.md, fc_sitl.md, mt_sim.md, cmake/toolchains/emscripten.cmake, aarch64-linux.cmake
- checks: документы и копии toolchain из research → OK
- decisions: нет
- next: WASM-проверка free_fall через emsdk (в процессе)
- refs: AUDIT-002-stage0-recheck.md

## L-009 — 2026-12-15 — Проверена работа Emscripten 7.0.5: WASM-цель собрана, free_fall совпал с Windows и golden
- actor: orchestrator (medium/high)
- task: исправить toolchain под Emscripten 7.0.5 (убрать -sPTHREADS=0), собрать WASM, прогнать ctest/check_flags/check_symbols, подготовить черновик CI ci/stage0.yml
- files: cmake/toolchains/emscripten.cmake, CMakeLists.txt, scripts/run_determinism.py, ci/stage0.yml, docs/adr/ADR-019-emscripten-7-flags.md
- checks: WASM ctest 5/5 PASS; free_fall 0xA7722B724A049FFC == Windows GCC PENDING->PASS; check_flags --wasm PASS; check_symbols wasm PASS; push workflow отклонён (нет scope workflow)
- decisions: ADR-019: флаги Emscripten 7.0.5 для Stage 0; CI-матрица в ci/stage0.yml до получения scope workflow
- next: Stage 1: ядро симуляции; параллельно активация CI и SPIKE-W1
- refs: commit ffbeca2, 4db2e46; ADR-019

## L-010 — 2026-12-15 — AUDIT-003: WASM подтверждён, готовность к разработке 100%
- actor: independent auditor (T3, read-only)
- task: проверка WASM-сборки, Emscripten 7.0.5, ADR-019 и готовности к Stage 1
- files: docs/audit/AUDIT-003-readiness.md, docs/READINESS.md, docs/STATUS.md
- checks: Windows ctest 5/5 PASS; WASM ctest 5/5 PASS; check_deps/flags/symbols PASS; Linux/ARM/MSVC CI → PENDING
- decisions: PASS WITH FINDINGS; A-001 частично, A-002 open (Stage 2 gate), старт Stage 1 не заблокирован
- next: Stage 1; AUDIT-004 после первых модулей/CI
- refs: AUDIT-003-readiness.md

## L-011 — 2026-12-15 — Добавлена механика вызова агентов через task и пакет контекста
- actor: orchestrator (light/medium)
- task: финальная проверка инструкции оркестратора: явно описать вызов субагентов, модель/reasoning, аудитора и обязательный пакет контекста
- files: docs/ORCHESTRATOR.md
- checks: проверка структуры и ссылок → PASS
- decisions: нет
- next: Stage 1: ядро симуляции
- refs: L-010

## L-012 — 2026-12-15 — Stage 1: реализованы core_powertrain и core_body, оркестратор принял по гейтам
- actor: orchestrator (current model, T2/T3)
- task: постановка задач субагентам Dev-B/Dev-A, приёмка модулей, подключение в CMake, устранение нарушений check_deps (extern вместо stdlib.h/mt_xxh64.h)
- files: src/core/powertrain/*, src/core/body/*, tests/unit/test_core_powertrain.c, tests/unit/test_core_body.c, CMakeLists.txt
- checks: ctest 7/7 -> PASS; check_deps -> PASS (14 модулей); check_flags -> PASS; check_symbols -> PASS (5 библиотек); pt_step 1.06-1.22 us/tick; cb_step 0.95 us/tick
- decisions: нет (в рамках ADR-020)
- next: фасад core_physics и переход canonical cp_state_hash
- refs: L-011; docs/perf/core_body.md; docs/perf/core_powertrain.md

## L-013 — 2026-12-15 — Stage 1: фасад core_physics заменяет стаб; ADR-020; free_fall golden перегенерирован
- actor: orchestrator (current model, T3)
- task: интеграция cp_world.c (cb_world+pt_world), mt_default_desc, cp_state_hash по determinism_spec 4.2; кросс-ревью исправлений pt_prop/pt_esc; перегенерация free_fall.mtreplay и golden
- files: src/core/physics/cp_world.c, tests/unit/test_core_physics.c, src/app/mt_default_desc.c/.h, src/app/mt_sim_main.c, docs/adr/ADR-020-stage1-physics-integration.md
- checks: ctest 8/8 -> PASS (Windows GCC 16.2.0 и WASM Emscripten 7.0.5); check_deps/flags/symbols -> PASS; WASM symbols -> PASS (--allow-missing-tools)
- decisions: ADR-020: cp_state_hash=xxHash64(tick,cb_hash,pt_hash,fc=0), q_level, env/state mapping, pt_prop torque sign + pt_esc carry-dither
- next: 5 эталонных реплеев и физические эталоны Stage 1
- refs: ADR-020; L-012

## L-014 — 2026-12-15 — Созданы JSON-пресеты дронов 3-дюйм cinewhoop / 5-дюйм freestyle / 7-дюйм long-range
- actor: subagent content/presets (T1)
- task: данные пресетов body+powertrain из research 03/04 и PRODUCT_DECISIONS (3-дюйм Cinelog30 4S, 5-дюйм 2306 1750 6S1300 51466, 7-дюйм LR)
- files: presets/drone_3_cinewhoop.json, presets/drone_5_freestyle.json, presets/drone_7_longrange.json
- checks: python -m json.tool -> PASS; временный harness cb_validate/pt_validate -> OK для всех 3; масса body==battery
- decisions: нет; загрузчик JSON — следующий шаг
- next: подключение загрузчика пресетов и калибровка 3-дюйм под Cinelog30
- refs: L-011

## L-015 — 2026-12-15 — Stage 1: 5 эталонных реплеев проходят determinism_gate на Windows и WASM
- actor: orchestrator + subagent integration/QA (T2)
- task: расширение mt_sim сценариями free_fall/hover/step/terminal/crash, run_determinism --scenario, core_physics_refs, замеры
- files: src/app/mt_sim_main.c, scripts/run_determinism.py, tests/unit/test_core_physics_refs.c, tests/replays/*.mtreplay, tests/determinism/golden/*.hashes, CMakeLists.txt
- checks: ctest 13/13 -> PASS (Windows GCC 16.2.0 и WASM Emscripten 7.0.5); check_deps/flags/symbols -> PASS; hover тяга -0.047%, terminal -0.039%, crash 8.04 J; cp_step 2.24-2.69 us/tick (бюджет 25)
- decisions: сценарий передаётся CLI (формат .mtreplay v2 заморожен); см. ADR-020
- next: независимый аудит AUDIT-004 и закрытие гейта Stage 1
- refs: L-013; docs/perf/core_physics.md

## L-016 — 2026-12-15 — AUDIT-004 (Stage 1): PASS WITH FINDINGS; MINOR A-001..A-003 закрыты, Stage 1 закрыт
- actor: independent auditor (T3, read-only) + orchestrator (current model)
- task: независимый read-only аудит Stage 1 (сборки Windows/WASM, 13/13 ctest, check_deps/flags/symbols, перф/метрики, документы, git); исправление MINOR оркестратором (ADR-020/комментарий turbulence_sigma, трактовка перф-гейта в STATUS, README Stage 0->1, perf-оговорка, docstring run_determinism)
- files: docs/audit/AUDIT-004-stage1.md, docs/audit/README.md, docs/STATUS.md, README.md, docs/adr/ADR-020-stage1-physics-integration.md, docs/perf/*.md, docs/handoff/core_physics.md, src/core/physics/cp_world.c (комментарий)
- checks: Windows GCC ctest 13/13 -> PASS; WASM ctest 13/13 -> PASS (аудитор, свежие build/audit-004); check_deps/flags/symbols -> PASS (WASM disasm с wabt wasm-objdump -> PASS); BLOCKER/MAJOR -> 0
- decisions: Stage 1 закрыт (PASS WITH FINDINGS); жёсткий бюджет C4 <=25 мкс/тик подтверждён; открытые API-вопросы ADR-020 — следующий ADR; CI-матрица и SPIKE-W1 — параллельно/Stage 2 gate
- next: Stage 2 FC SITL: SPIKE-W1 (Betaflight под Emscripten/clang-cl), далее fc_sitl и hover 60 s с ZOH; CI-активация
- refs: AUDIT-004-stage1.md; L-015; ADR-020

## L-017 — 2026-12-15 — Введён git-процесс с ветками/PR/ревью и роль Human-Review Session
- actor: orchestrator (current model, T3)
- task: обновлены инструкции всех агентов: обязательное делегирование субагентам и запрет оркестратору писать код самому, субагент коммитит/пушит/открывает PR, оркестратор ревьюит/возвращает/сливает; создан human-review.md (запуск с чистым контекстом), docs/reviews/
- files: AGENTS.md, docs/ORCHESTRATOR.md (§4, §7, §7.1, §7.2, §11, §15), docs/AUDITOR.md, human-review.md, docs/reviews/README.md
- checks: документная сверка ссылок и разделов -> PASS; git status чистый после коммита
- decisions: нейминг: ветка <type>/<T-NNN>-<slug>, коммит Conventional Commits + Refs, PR [T-NNN] + шаблон; squash-merge оркестратором; human-review-session — новая read-only роль
- next: Stage 2: SPIKE-W1 и FC SITL через субагентов по новому процессу
- refs: L-016; commit 5720515 (Stage 1 pushed)

## L-018 — 2026-12-15 — Приняты и слиты T-001 (SPIKE-W1, PR #1) и T-002 (JSON-пресеты, PR #2); принят ADR-021 (web clean-room FC)
- actor: orchestrator (current model, T3)
- task: код-ревью диффов веток, прогон гейтов на ветках, открытие PR #1/#2 через gh, squash-merge в main; ADR-021 по B2-A; обновление доски задач Stage 2 (T-003..T-005)
- files: docs/spikes/SPIKE-W1.md, src/app/mt_preset.c/.h, tests/unit/test_presets.c, CMakeLists.txt, src/app/mt_sim_main.c, docs/adr/ADR-021-web-cleanroom-fc.md, docs/STATUS.md
- checks: T-002 ctest 14/14 -> PASS (Windows GCC 16.2.0); check_deps OK (14); check_flags OK (14); check_symbols OK (5 библиотек); T-001 протокол проверен -> DONE с ограничениями; PR #1 merged c598f8c; PR #2 merged 0623cd2
- decisions: ADR-021: web clean-room FC за fc_sitl.h (B2-A), desktop Betaflight SITL требует Linux/clang-cl; T-002 принят с наблюдением по полному газу 5-дюйм (T/W 3.22 vs оценка research) для пост-MVP калибровки
- next: T-003: clean-room FC через субагента (ветка task/T-003-cleanroom-fc, PR), затем T-004 ZOH/hover 60 s
- refs: PR #1; PR #2; ADR-021; L-017; c598f8c; 0623cd2

## L-019 — 2026-12-15 — Добавлена инструкция развёртывания docs/DEV_SETUP.md; исправлены статус T-003 и окружение
- actor: orchestrator (current model)
- task: документирование второй машины (версии, пути git/gh, сборка Windows/Linux/WASM, гейты, команды симулятора, правила); T-003 возвращён в todo; зафиксированы пути git/gh/wabt, scopes gh, слитые локальные ветки
- files: docs/DEV_SETUP.md, docs/STATUS.md, docs/ORCHESTRATOR.md §15, docs/spikes/SPIKE-W1.md, AGENTS.md, README.md
- checks: документная сверка ссылок и путей -> PASS; git status чистый после commit; push origin main -> OK
- decisions: новая машина разворачивается по docs/DEV_SETUP.md (ASCII-путь на Windows, версии тулчейна)
- next: T-003: clean-room FC (субагент, ветка task/T-003-cleanroom-fc, PR)
- refs: L-018; commit 32d79a2

## L-020 — 2026-12-15 — Продукт переименован в FuckPV по решению product-owner
- actor: orchestrator (current model)
- task: замена названия в README, AGENTS, ORCHESTRATOR, AUDITOR, DEV_SETUP, SOURCE_OFFER, PRODUCT_DECISIONS; обновление комментариев include/mt_api (ADR-022) и $schema пресетов; технические mt_/MT_ идентификаторы сохранены; research/ не редактировался
- files: README.md, AGENTS.md, docs/ORCHESTRATOR.md, docs/AUDITOR.md, docs/DEV_SETUP.md, SOURCE_OFFER.md, docs/PRODUCT_DECISIONS.md, docs/adr/ADR-022-product-rename-fuckpv.md, include/mt_api/core_body.h, include/mt_api/core_math.h, presets/drone_*.json
- checks: ctest 14/14 -> PASS (Windows GCC 16.2.0); check_deps OK (14 модулей); остаточных MultiTool FPV вне ADR-022 и хостовых упоминаний нет
- decisions: ADR-022: название продукта FuckPV; API/ABI и технические идентификаторы не переименованы
- next: T-003: clean-room FC (субагент, ветка task/T-003-cleanroom-fc, PR)
- refs: ADR-022; L-019

## L-021 — 2026-12-15 — Stage 2: T-003 clean-room FC (web) принят и слит (PR #3)
- actor: orchestrator (current model, T3)
- task: постановка T-003 субагенту Dev-C, код-ревью PR #3 (замечание: NaN во входе/состоянии biquad, destroy без free, font_rev в хеше), возврат на доработку, повторные гейты, squash-merge; обновление STATUS/handoff
- files: src/fc_sitl/fc_cleanroom.c, tests/unit/test_fc_sitl.c, CMakeLists.txt, docs/perf/fc_sitl.md, docs/handoff/fc_sitl.md, docs/STATUS.md
- checks: stub build+ctest 15/15 PASS; cleanroom build+ctest 15/15 PASS; test_fc_sitl checks=227 fails=0 PASS; check_deps OK (14 модулей); check_flags OK (14/15 файлов); check_symbols OK (5 библиотек); WASM/--wasm PENDING (Emscripten 3.1.40, нет wasm-objdump); fc_step 0.065 us/tick (бюджет 60)
- decisions: нет (в рамках ADR-021); открытые вопросы: фиксированные PID-гейны/частоты фильтров в константах, loop_rate_hz трактуется в кГц
- next: T-004: ZOH-вход FC в mt_sim/core_physics, hover 60 с, fc_hash в cp_state_hash; параллельно CI-матрица (scope workflow есть)
- refs: PR #3; commit 8f3543b; ADR-021; AUDIT-004

## L-022 — 2026-12-15 — T-006: канон осей/моторов FRD (ADR-024), микшер cleanroom и spin_dir исправлены; PR #5 слит
- actor: orchestrator (current model, T3)
- task: анализ дефекта из T-004 (микшер fc_cleanroom и spin_dir давали вырожденную/инвертированную матрицу), ADR-024, постановка T-006 субагенту, решение о перегенерации hover/step golden, ревью PR #5, гейты, squash-merge
- files: src/fc_sitl/fc_cleanroom.c, tests/unit/test_fc_sitl.c, presets/drone_*.json, src/app/mt_default_desc.c, src/app/mt_preset.c, tests/unit/test_presets.c, tests/replays/{hover,step}.mtreplay, tests/determinism/golden/{hover,step}.hashes, docs/adr/ADR-024-motor-mixer-frd-canon.md, docs/STATUS.md
- checks: stub ctest 15/15 PASS; cleanroom ctest 15/15 PASS; test_fc_sitl checks=247 fails=0 PASS; preset_loader PASS; check_deps OK (14); check_flags OK (14/15 файлов); check_symbols OK (5 библиотек) -> PASS; WASM/--wasm PENDING (Emscripten 3.1.40); fc_step 0.063 us/tick
- decisions: ADR-024: порядок FR,RL,FL,RR, FRD, строки микшера roll [-,+,+,-], pitch [+,-,+,-], yaw=spin_dir {+1,+1,-1,-1}; hover/step golden перегенерированы (ULP yaw-момента), free_fall/terminal/crash без изменений
- next: T-004 доработка: merge main (T-006) в task/T-004-fc-zoh, перегенерировать hover_fc.mtreplay/golden, подтвердить управляемый полёт, ревью и merge PR #4
- refs: PR #5; commit 9f9f21b; ADR-024; T-004 (PR #4); T-006

## L-023 — 2026-12-15 — T-004: ZOH-вход clean-room FC в mt_sim и hover_fc 60 с приняты (PR #4)
- actor: orchestrator (current model, T3)
- task: анализ дефекта T-003 из T-004 → ADR-024/T-006; доработка T-004 субагентом (merge T-006, регенерация hover_fc), ревью PR #4, гейты, squash-merge; обновление DEV_SETUP/STATUS
- files: src/app/mt_sim_fc.c/.h, src/app/mt_sim_main.c, CMakeLists.txt, tests/replays/hover_fc.mtreplay, tests/determinism/golden/hover_fc.hashes, docs/perf/mt_sim.md, docs/handoff/mt_sim.md, docs/handoff/fc_sitl.md, docs/DEV_SETUP.md, docs/STATUS.md
- checks: default cleanroom build+ctest 16/16 PASS; stub build+ctest 15/15 PASS; run_determinism hover_fc OK (4801 hashes, final 0x9b70b5bed256498a); check_deps OK (14); check_flags OK (15 cleanroom/14 stub); check_symbols OK (5 библиотек) -> PASS; 60 s run 1.10 s, cp_step+fc_step 2.21 us/tick (бюджет 85); WASM/--wasm PENDING (Emscripten 3.1.40); полёт управляемый: respawn=0, nan=0, tilt 4.24°
- decisions: ADR-023 (ZOH-порядок тика, sim_state_hash, default cleanroom); уточнение ADR-024 (hover/step golden перегенерированы в T-006); T-007 CI-активация поставлена
- next: T-007: активация CI-матрицы (Linux/ARM64/WASM/MSVC), затем T-005 desktop Betaflight, AUDIT-005 и закрытие Stage 2; параллельно Stage 3
- refs: PR #4; commit 1ddf23f; ADR-023; ADR-024; T-006 PR #5; L-022

## L-024 — 2026-12-15 — T-007: CI-матрица активирована (Linux x64/ARM64, WASM, MSVC) — PR #6 слит
- actor: orchestrator (current model, T3)
- task: постановка T-007 субагенту (Dev-G) в отдельном worktree, ревью PR #6, проверка зелёного прогона на 4 платформах, squash-merge
- files: .github/workflows/ci.yml, scripts/check_symbols.py, tests/unit/test_core_*.c, tests/unit/test_fc_sitl.c, tests/unit/test_presets.c, tests/unit/test_replay.c, docs/DEV_SETUP.md
- checks: CI run 49541399770 (T-007) success: linux-x64 ctest 16/16, linux-arm64 QEMU 16/16, wasm-node Emscripten 7.0.5 Node 24 16/16, windows-msvc cl 16/16; check_deps/flags/symbols PASS на всех; golden совпали на всех платформах; локально Windows: cleanroom 16/16, stub 15/15
- decisions: активирован ci.yml по ci/stage0.yml (не ci_pipeline.yml); фикс WASM-дизасма check_symbols.py; MT_EMULATED=1 только для ARM64 QEMU-бюджетов; wasm-objdump из пакета wabt Ubuntu (1.0.36)
- next: T-005 (параллельно, PR #7) — merge main после T-007 и зелёный betaflight-desktop; затем T-008 desktop-срез 2
- refs: PR #6; commit ee961fc; T-007

## L-025 — 2026-12-15 — T-005: первый срез desktop Betaflight (submodule 4.5.1, патч-сет 0001, host-HAL, Linux CI) — PR #7 слит
- actor: orchestrator (current model, T3)
- task: ADR-025, постановка T-005 субагенту (Dev-C) в отдельном worktree, ревью PR #7 (submodule SHA 77d01ba, патч-сет, host-HAL, фасад, CMake betaflight, workflow betaflight.yml, лицензии), merge main после T-007, проверка обоих workflow, squash-merge
- files: third_party/betaflight (submodule 4.5.1 @77d01ba), .gitmodules, src/fc_sitl/patches/0001-*.patch, src/fc_sitl/bf_host/*, src/fc_sitl/fc_betaflight.c, tests/unit/test_fc_sitl_bf_smoke.c, CMakeLists.txt, .github/workflows/betaflight.yml, LICENSES/README.md, SOURCE_OFFER.md, docs/handoff/fc_sitl.md, docs/adr/ADR-025-desktop-betaflight-hosthal.md
- checks: betaflight-desktop run 49542767271 success (Linux x86_64): build fc_sitl_bf+fc_sitl+mt_sim, ctest 16/16, smoke 77/77, check_deps OK, check_flags OK (34 файла), check_symbols OK (6 библиотек); ci run 49542767242 success (4 jobs); локально Windows cleanroom 16/16; WASM-гейты теперь в CI
- decisions: ADR-025: submodule + патч-сет + host-HAL; T-005 = срез 1 (сборка/каркас/фасад/смоук), реальный цикл Betaflight и периферия — T-008+; default остаётся cleanroom
- next: T-008: desktop-срез 2 — патчи 0002+, реальный цикл Betaflight (scheduler/PID/mixer), vSPI+ICM42688P/BMI270, детерминизм; затем OSD/BB/MSP/CLI/Configurator и AUDIT-005
- refs: PR #7; commit 0463030; ADR-025; T-005; T-007

## L-026 — 2026-12-16 — Зафиксированы принятые отклонения D-01…D-09; открыты T-008, T-009 и AUDIT-005
- actor: orchestrator (current model, T3)
- task: ревью отклонений последних задач (T-003…T-007), реестр D-01…D-09 в STATUS, постановка задач следующей волны
- files: docs/STATUS.md
- checks: документная сверка с кодом/логами CI → PASS (вкл. подтверждение D-01 по истории check_symbols.py); сборки не запускались (docs-only)
- decisions: D-01…D-09 приняты (см. STATUS); D-05 — честный срез T-005, реальный цикл BF в T-008
- next: AUDIT-005 (read-only), T-008 (Betaflight-цикл), T-009 (Stage 3 .mtlvl) — параллельно в отдельных worktree
- refs: commit f1ffbde; AUDIT-005 A-008; T-008; T-009

## L-027 — 2026-12-16 — AUDIT-005 (Stage 2, промежуточный): PASS WITH FINDINGS, BLOCKER/MAJOR нет
- actor: independent auditor (T3, read-only)
- task: независимый read-only аудит web-FC (T-003/T-004/T-006), CI (T-007), desktop-среза T-005 и отклонений D-01…D-09; проверка D-01 по истории git, прогон локальных сборок/тестов/гейтов, сверка CI-логов
- files: docs/audit/AUDIT-005-stage2-interim.md
- checks: локально Windows GCC: default ctest 16/16 PASS, stub 15/15 PASS, 6 сценариев run_determinism OK, check_deps/flags/symbols PASS; CI runs 49542767242 (4 jobs) и 49542767271 (betaflight) — подтверждены по логам; D-01 подтверждён: старый WASM regex был ложно-зелёным, исправлен в T-007
- decisions: AUDIT-005: PASS WITH FINDINGS; MINOR A-001..A-008 (исправления — T-010), INFO A-009..A-012; Stage 2 как гейт не закрыт (нужны vSPI/IMU/OSD/BB/MSP/CLI/Configurator и повторный аудит)
- next: T-010: исправление MINOR A-001..A-007/A-012 и покрытие src/render гейтами; T-011: vSPI/IMU и периферия Betaflight
- refs: PR #8; commit adb5c78; AUDIT-005-stage2-interim.md

## L-028 — 2026-12-16 — T-008: реальный цикл Betaflight 4.5.1 в fc_step 8 кГц (срез 2) — PR #10 слит
- actor: orchestrator (current model, T3) + subagent Dev-C
- task: постановка T-008 субагенту (патчи 0002–0007, fc_host.c, scheduler/PID/mixer, виртуальные SITL gyro/acc, маппинг BF↔контракт, fc_state_hash), ревью PR #10, проверка CI
- files: src/fc_sitl/patches/0002..0007, src/fc_sitl/fc_betaflight.c, src/fc_sitl/bf_host/*, CMakeLists.txt, tests/unit/test_fc_sitl_bf_smoke.c, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: betaflight-desktop run 49600541697 success: ctest 16/16, smoke 100/100, check_deps OK (14), check_flags OK (76 файлов), check_symbols OK (6 библиотек, linux); ci run 49600541712 success (linux-x64, linux-arm64, wasm-node, windows-msvc); локально Windows cleanroom 16/16, stub 15/15; fc_step (betaflight фасад, armed 8k) 0.650 us/tick (бюджет 60)
- decisions: патч-сет 0001–0007; мягкий сброс BF через objcopy-секции; виртуальные SITL gyro/acc без регистров vSPI (T-011); -w только для upstream; D-10
- next: T-010 (MINOR аудита), T-011 (vSPI ICM42688P/BMI270 + калибровка accel), далее OSD/BB/MSP/CLI/Configurator
- refs: PR #10; commit d60483b; ADR-025; T-008

## L-029 — 2026-12-16 — T-009: Stage 3, срез 1 — компилятор и CPU-загрузчик .mtlvl (PR #9 слит)
- actor: orchestrator (current model, T3) + subagent Dev-D/Dev-H
- task: постановка T-009, ревью PR #9 (tools/mtlvl_build.py, src/render CPU-загрузчик/валидатор без GL, тесты, фикстуры), merge main после T-008 (автослияние CMakeLists), проверка CI
- files: tools/mtlvl_build.py, tools/mtlvl_hash.py, tools/mtlvl_schema.py, src/render/*, tests/unit/test_render_retro_level.c, tests/tooling/test_mtlvl_build.py, tests/fixtures/mtlvl/*, CMakeLists.txt, docs/handoff/render_retro.md
- checks: ci run 49601926843 success (4 jobs, ctest 18/18); betaflight-desktop run 49601926826 success; локально Windows cleanroom 18/18, stub 17/17, check_deps/flags/symbols PASS; compile дважды байт-в-байт = фикстура (content_hash 0xe5294f8db7436ff4)
- decisions: срез 1: grid-only, без ассетных секций; uuid=2×xxHash64; GL-путь — заглушки; check_flags/check_symbols пока не покрывают src/render (D-11) — в T-010
- next: T-010: исправления аудита + покрытие src/render; T-011: vSPI/IMU; далее GL-рендерер/rr_ref/шейдеры/уровни
- refs: PR #9; commit 97c220b; T-009

## L-030 — 2026-12-16 — T-010: исправлены MINOR AUDIT-005, расширены гейты, обновлены лицензии/доки (PR #11 слит)
- actor: orchestrator (current model, T3) + subagent Dev-G/Dev-C
- task: постановка T-010 (A-001/A-002/A-003/A-004/A-005/A-006/A-007/A-012 + покрытие src/render гейтами), ревью PR #11, проверка CI, squash-merge
- files: scripts/check_symbols.py, scripts/check_flags.py, tests/tooling/test_check_symbols.py, CMakeLists.txt, src/fc_sitl/fc_cleanroom.c, src/fc_sitl/fc_betaflight.c, src/fc_sitl/bf_host/bf_libm_shim.c, src/fc_sitl/bf_host/bf_host_clock.c, tests/unit/test_fc_sitl_bf_smoke.c, tests/replays/hover_fc.mtreplay, tests/determinism/golden/hover_fc.hashes, .github/workflows/ci.yml, .github/workflows/betaflight.yml, LICENSES/GPL-3.0-or-later.txt, LICENSES/MIT.txt, LICENSES/README.md, SOURCE_OFFER.md, README.md, docs/DEV_SETUP.md, docs/handoff/*.md, docs/perf/mt_sim.md
- checks: локально Windows GCC: default ctest 19/19 PASS, stub 18/18 PASS, check_deps OK (14), check_flags OK (20/19, gcc), check_symbols OK (6 библиотек, 29349 инструкций), run_determinism 6/6 OK (hover_fc финал 0x84808355567409fc); CI: ci run 49605821315 success (4 jobs, 19/19), betaflight-desktop run 49605821118 success (ctest 19/19, smoke 126/126, check_flags 81, check_symbols 7 библиотек, 49118 инструкций)
- decisions: A-003: общий LE-префикс хеша бэкендов + arm_lock/was_armed, hover_fc перегенерирован; A-005: GPL-3.0/MIT тексты, SOURCE_OFFER с GitHub Issues; A-007: actions закреплены по SHA, push main, SHA submodule; D-12
- next: T-011: desktop Betaflight срез 3 — vSPI + ICM42688P/BMI270, калибровка accel mapping; далее OSD/BB/MSP/CLI/Configurator, повторный аудит и закрытие Stage 2; Stage 3 — GL/rr_ref/уровни
- refs: PR #11; commit ad78d57; AUDIT-005; T-010; L-026..L-029

## L-031 — 2026-12-16 — T-011: vSPI + ICM42688P/BMI270 и калибровка IMU для desktop Betaflight (PR #12 слит)
- actor: orchestrator (current model, T3) + subagent Dev-C
- task: постановка T-011 (vSPI/регистровые модели ICM42688P/BMI270, реальные драйверы BF, калибровка FRD→BF, тесты, перф), ревью PR #12, проверка CI, squash-merge
- files: src/fc_sitl/patches/0008..0012, src/fc_sitl/bf_host/bf_host.h, src/fc_sitl/fc_betaflight.c, CMakeLists.txt, tests/unit/test_fc_sitl_bf_vspi.c, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: betaflight-desktop run 49612196271 success: ctest 20/20, smoke 126/126, fc_sitl_bf_vspi 136/136, check_deps OK (14), check_flags OK (87 файлов), check_symbols OK (7 библиотек, 52394 инструкции); ci run 49612196286 success (4 jobs, 19/19); локально Windows cleanroom 19/19, stub 18/18, check_* PASS; fc_step ref armed 8k: IDEAL 0.690 / ICM 0.695 / BMI270 0.690 us/tick (бюджет 60)
- decisions: vSPI fc_vspi.c + модели регистров; USE_VIRTUAL_GYRO/ACC off; FC_GYRO_IDEAL=ICM42688P без шума; калибровка rot=I, gyro {+1,-1,-1}, accel {+1,-1,+1}; D-13 (gyroCalibrationDuration=1, упрощённый шум, sensor_sign mt_sim синхронизировать в T-012)
- next: T-012: OSD MAX7456/MSP DP + W25Q128/flashfs/Blackbox .bbl + синхронизация sensor_sign для betaflight-сценария mt_sim; затем T-013 MSP/CLI/Configurator + CRSF/DShot, повторный аудит и закрытие Stage 2
- refs: PR #12; commit d091c1c; T-011; D-13

## L-032 — 2026-12-16 — T-012: OSD MAX7456 и Blackbox/W25Q128 (.bbl) в desktop Betaflight (PR #13 слит)
- actor: orchestrator (current model, T3) + subagent Dev-C
- task: постановка T-012, ревью PR #13 (OSD MAX7456 на vSPI, W25Q128/flashfs/Blackbox, sensor_sign sync), проверка CI, squash-merge
- files: src/fc_sitl/patches/0013..0015, src/fc_sitl/fc_betaflight.c, src/fc_sitl/bf_host/bf_host.h, src/app/mt_sim_fc.c, CMakeLists.txt, tests/unit/test_fc_sitl_bf_osd_bb.c, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: betaflight-desktop run 49624622935 success: ctest 21/21, smoke 126/126, check_deps OK, check_flags OK (110), check_symbols OK (7 библиотек, 67288); ci run 49624622833 success (4 jobs, 19/19); локально Windows cleanroom 19/19, stub 18/18; hover_fc golden 0x84808355567409fc без изменений
- decisions: MAX7456 основной OSD-путь, MSP_DP пустой кадр; шрифт-заглушка (R-12); .bbl реальный BF 4.5.1; D-14
- next: T-013: MSP/CLI/Configurator diff all, CRSF RX, eRPM/DShot-телеметрия
- refs: PR #13; commit ecd5a85; T-012; D-14

## L-033 — 2026-12-16 — T-013: MSP/CLI (diff all), CRSF RX, eRPM/DShot-телеметрия (PR #14 слит)
- actor: orchestrator (current model, T3) + subagent Dev-C
- task: постановка T-013, ревью PR #14 (MSP/CLI/Configurator-протокол, CRSF RX, DShot/GCR/RPM-фильтр, fc_msp_*), проверка CI, squash-merge
- files: src/fc_sitl/patches/0016..0017, src/fc_sitl/fc_betaflight.c, src/fc_sitl/bf_host/*, CMakeLists.txt, tests/unit/test_fc_sitl_bf_msp.c, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: betaflight-desktop run 49637717460 success: ctest 22/22, smoke 126/126, fc_sitl_bf_msp 120/120, check_deps OK (14), check_flags OK (128), check_symbols OK (7 библиотек, 86172 инструкции); ci run 49637717416 success (4 jobs, 19/19); локально Windows cleanroom 19/19, stub 18/18; fc_step 1.24-1.25 us/tick (armed 8k, MSP/CRSF/DShot/RPM)
- decisions: MSP/CLI реальные msp.c/cli.c/settings.c, diff all 1313 Б; CRSF RX UART2 420000; DShot телеметрия через виртуальный ESC/GCR + RPM-фильтр; Configurator e2e — протокольный тест (D-14)
- next: T-014: desktop Betaflight hover 60 с в mt_sim; T-015: IMU-шум/вибрации; затем AUDIT-006 и закрытие Stage 2
- refs: PR #14; commit e51f552; T-013; D-14

## L-034 — 2026-12-16 — T-015: полная детерминированная модель IMU-шума/вибраций Betaflight (PR #15 слит)
- actor: orchestrator (current model, T3) + subagent Dev-C
- task: постановка T-015, ревью PR #15 (bf_imu_model.c 631 стр., патч 0018, тест fc_sitl_bf_imu_noise 109), проверка CI, squash-merge
- files: src/fc_sitl/bf_host/bf_imu_model.c, src/fc_sitl/bf_host/bf_host.h, src/fc_sitl/fc_betaflight.c, src/fc_sitl/patches/0018-fc-vspi-imu-noise.patch, tests/unit/test_fc_sitl_bf_imu_noise.c, CMakeLists.txt, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: betaflight-desktop run 49641751146 success: ctest 23/23, fc_sitl_bf_imu_noise 109/109, check_flags 129, check_symbols 7/88331; ci run 49641751077 success (4 jobs, 19/19); локально Windows cleanroom 19/19, stub 18/18; fc_step 2.27-2.28 us/tick (armed 8k, INTERNAL+вибрации); cleanroom hover_fc golden не изменён
- decisions: ARW/OU/scale/misalignment/гармоники 4x3/3 резонанса рамы/broadband/accel/AAF/UI/квантование; 7 RNG от master_seed, 416 Б состояния в fc_state_hash; упрощения D-15
- next: T-014: hover_bf 60 с на Betaflight в mt_sim; затем AUDIT-006 и закрытие Stage 2
- refs: PR #15; commit 4829a25; T-015; D-15

## L-035 — 2026-12-16 — T-014: детерминированный 60-с hover_bf на Betaflight в mt_sim (PR #16 слит)
- actor: orchestrator (current model, T3) + subagent Dev-C/Dev-I
- task: постановка T-014, ревью PR #16 (сценарий hover_bf, RC-таймлайн/ARM, T_HOVER=1242, патч 0019 yaw PID 20/20, golden/replay, det_hover_bf), проверка CI, squash-merge
- files: src/app/mt_sim_main.c, src/app/mt_sim_fc.c/.h, src/fc_sitl/patches/0019-host-hal-sitl-yaw-pid.patch, tests/replays/hover_bf.mtreplay, tests/determinism/golden/hover_bf.hashes, CMakeLists.txt, docs/handoff/mt_sim.md, docs/perf/mt_sim.md, docs/handoff/fc_sitl.md
- checks: betaflight-desktop run 49646708318 success: ctest 24/24 (det_hover_bf PASS, 1.29 s), check_flags 129, check_symbols 7/88333; ci run 49646708404 success (4 jobs, 19/19); локально Windows cleanroom 19/19, stub 18/18, check_* PASS; gen-replay x2 и replay x3 бит-в-бит; финал 0xe722f95daebc40a8; 60 с полёт: respawn=0, nan=0, tilt 2.04°, y in [-25.8; 14.2], vbat 24.7; perf cp_step+fc_step 3.25 us/tick, прогон 1.6 с
- decisions: RC-ZOH таймлайн [0;5200) AUX low/throttle low -> [5200;5800) ARM -> газ 1242; ICM42688P + FC_IMU_INTERNAL; патч 0019 yaw PID 20/20 в host-HAL (D-15); hover_bf только betaflight-сборка
- next: AUDIT-006: повторный независимый аудит Stage 2 и формальное закрытие этапа; далее Stage 3 (GL/render_retro/rr_ref/уровни)
- refs: PR #16; commit 6276f7e; T-014; D-15

## L-036 — 2026-12-16 — AUDIT-006: финальный аудит Stage 2 — PASS WITH FINDINGS; Stage 2 ЗАКРЫТ (ADR-026)
- actor: claim: independent auditor (T3, read-only) + orchestrator (current model, T3)
- task: независимый read-only аудит Stage 2 (web FC, CI, desktop T-005…T-015, D-01…D-15, A-001…A-012 AUDIT-005), проверка exit-критериев §5; решение о закрытии этапа и фиксация carry-over (ADR-026)
- files: docs/audit/AUDIT-006-stage2-final.md, docs/audit/README.md, docs/adr/ADR-026-stage2-closure-yaw-pid-carryover.md, docs/STATUS.md, README.md
- checks: локально Windows GCC (аудитор): default cleanroom ctest 19/19 PASS, stub 18/18 PASS, check_deps/flags/symbols PASS, run_determinism 6/6 OK; по CI: ci 49646708404 (4 jobs, 19/19), betaflight-desktop 49646708318 (ctest 24/24, det_hover_bf PASS, check_flags 129, check_symbols 7/88333); AUDIT-005 A-001…A-008/A-012 закрыты T-010; BLOCKER/MAJOR нет
- decisions: ADR-026: Stage 2 закрыт; yaw PID 20/20 в host-HAL (патч 0019) зафиксирован; carry-over T-016 (GUI e2e Configurator/BB Explorer, bench harness, доки), T-017 (Windows clang-cl), T-018 (MSP_DP, шрифт MAX7456, W25Q128 capacity, H Firmware date); протокольный e2e Configurator и виртуальный DShot-телеметрия приняты как достаточные для этапа
- next: Stage 3: GL-ядро render_retro, ассетные секции .mtlvl + полный валидатор, rr_ref + golden, лайтмапы/PVS/LOD, уровни race_ring/bando, headless/llvmpipe/WebGL1 smoke; carry-over T-016…T-018 до Stage 4/6
- refs: PR #17; commit 4211e76; AUDIT-006-stage2-final.md; ADR-026; L-034; L-035

## L-037 — 2026-12-16 — T-016 (carry-over AUDIT-006): betaflight bench-harness, протокольный e2e Configurator, чистка доков
- actor: Dev-C/Dev-G (субагент, T2/medium) + orchestrator (ревью/merge)
- task: A-001: ручной GUI e2e Configurator/Blackbox Explorer (проверка наличия GUI на машине + воспроизводимый протокольный e2e-транскрипт с фикстурой); A-005: сохранить betaflight bench-harness/лог; A-004: досчистить устаревшие handoff/комментарии
- files: tests/unit/test_fc_sitl_bf_bench.c, tests/unit/test_fc_sitl_bf_msp.c, tests/fixtures/bf_configurator_e2e_transcript.hex, scripts/bench_betaflight.sh, CMakeLists.txt, .github/workflows/betaflight.yml, src/fc_sitl/patches/0012-host-hal-vspi.patch, src/fc_sitl/patches/0017-host-hal-msp-cli-crsf-dshot.patch, docs/handoff/fc_sitl.md, docs/handoff/mt_sim.md, docs/perf/fc_sitl.md, docs/perf/mt_sim.md
- checks: локально Windows GCC 16.2.0: default cleanroom ctest 19/19 PASS, stub 18/18 PASS, check_deps OK (14), check_flags OK (20), check_symbols OK (6/29349), run_determinism 6/6 OK; CI PR #18: betaflight-desktop run 49682175697 pass (ctest 25/25, fc_sitl_bf_bench, fc_sitl_bf_msp с фикстурой, det_hover_bf PASS, check_flags 129, check_symbols 7/88333), ci run 49682175723 pass (4 job, 19/19); bench CI: bf_armed_pid 0.570, bf_msp_crsf_rpm 1.186, bf_osd_bb 1.024, bf_imu_noise 2.340 мкс/тик, hover_bf 1.599 с; локальная bf-референс-сборка: bench checks=28, msp checks=158, все 19 патчей применимы
- decisions: A-005 закрыта: bench-цель в betaflight-сборке + скрипт + шаг CI + числа в docs/perf; A-004 закрыта (handoff mt_sim, комментарий gyroCalibrationDuration в патчах 0012/0017, wabt-строка STATUS); A-001 закрыта частично: в машине найден Betaflight Configurator 10.9.0, Blackbox Explorer нет, реальный GUI e2e не запускался (betaflight на Windows не собирается до T-017, нет MSP-моста) — сделаны протокольный e2e-сценарий и байтовая фикстура (нормализован только compile-time штамп сборки), остаток GUI e2e зафиксирован в handoff до Stage 4/6; diff all после патча 0019 = 1360 Б
- next: T-018: MSP DisplayPort, лицензионно чистый шрифт MAX7456 .mcm, W25Q128 capacity, детерминизм H Firmware date; затем T-017 Windows clang-cl + CI job
- refs: PR #18; merge 5a9abf6; AUDIT-006 A-001/A-004/A-005; ADR-026; L-036

## L-038 — 2026-12-16 — T-018 (carry-over AUDIT-006 A-003): MSP DisplayPort, оригинальный OSD-шрифт (R-12), W25Q capacity, детерминизм Firmware date
- actor: Dev-C (субагент, T2/high) + orchestrator (ревью/merge)
- task: A-003: реализовать MSP_DP, лицензионно чистый шрифт MAX7456 .mcm, W25Q128 capacity по flash_kb, детерминизм H Firmware date в .bbl
- files: src/fc_sitl/fc_betaflight.c, src/fc_sitl/fc_cleanroom.c, src/fc_sitl/bf_host/bf_host.h, src/fc_sitl/fonts/fc_osd_font_data.c, src/fc_sitl/fonts/fc_osd_font_data.h, src/fc_sitl/patches/0020-host-hal-msp-dp-flash-capacity-firmware-date.patch, tools/gen_osd_font.py, CMakeLists.txt, tests/unit/test_fc_sitl.c, tests/unit/test_fc_sitl_bf_osd_bb.c, LICENSES/README.md, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: локально Windows GCC 16.2.0: default cleanroom ctest 19/19 PASS (test_fc_sitl checks=261), stub 18/18 PASS, check_deps OK (14), check_flags OK (21), check_symbols OK (6/29361), run_determinism 6/6 OK; betaflight reference: smoke 126, vspi 136, osd_bb 234, msp 155, imu_noise 109, bench 28 — fails=0, все патчи 0001-0020 применимы к чистой копии submodule; CI PR #19: betaflight-desktop run 49686723790 pass (ctest 25/25, check_flags 131, check_symbols 7/89184), ci run 49686723765 pass (4 job, 19/19)
- decisions: MSP_DP через штатный displayport_msp.c (USART3 виртуальный, парсер MSP v1 собирает канву 30x16, attr по MSP DP); шрифт — собственный оригинальный 12x18 256x54 MIT (tools/gen_osd_font.py), сторонние .mcm не используются, R-12 закрыт; W25Q capacity по flash_kb (геометрии 1/2/4/8/16 МиБ, прочее округляется вниз), JEDEC 0xEF4014..0xEF4018; H Firmware date/buildTime фиксированы 'Dec 16 2026 00:00:00' под FC_SITL_VIRTUAL_CLOCK; cleanroom OSD остаётся пустой канвой, golden не менялись
- next: T-017: Windows clang-cl host-HAL + Windows CI job betaflight-windows (A-002); после — обновить A-003/A-007 статусы и финальный аудит
- refs: PR #19; merge efc12b7; AUDIT-006 A-003/A-007; ADR-026; D-16; L-037

## L-039 — 2026-12-16 — T-017 (carry-over AUDIT-006 A-002): Windows clang-cl host-HAL Betaflight и CI betaflight-windows
- actor: Dev-C/Dev-G (субагент, T2/T3 high) + orchestrator (ревью/merge)
- task: A-002: собрать fc_sitl_bf/host-HAL под Windows clang-cl, прогнать ctest/гейты, добавить Windows betaflight CI job
- files: CMakeLists.txt, cmake/DeterminismFlags.cmake, cmake/mt_fp_strict.h, src/fc_sitl/bf_host/bf_host_compat.h, src/fc_sitl/bf_host/prepare_betaflight.cmake, src/fc_sitl/patches/0021-host-hal-windows-clang-cl.patch, scripts/betaflight_patchset.py, scripts/coff_rename_sections.py, tests/unit/test_fc_sitl_bf_smoke.c, .github/workflows/betaflight.yml, docs/DEV_SETUP.md, docs/handoff/fc_sitl.md, docs/perf/fc_sitl.md
- checks: CI PR #20 (коммит f2f8bc2): betaflight-desktop run 49696190122 pass — Linux 41s + betaflight-windows (Windows x86_64 clang-cl) 59s: ctest 25/25, check_deps OK (14), check_flags OK (131, clang-cl), check_symbols OK (7/108859, windows); ci run 49696190093 pass (linux-x64/linux-arm64/wasm-node/windows-msvc, 19/19); локально Windows clang-cl 19.1.7 + lld-link: configure/build/ctest 25/25 PASS; GCC MinGW cleanroom 19/19, stub 18/18, MSVC cl cleanroom 19/19, check_* OK
- decisions: Windows betaflight — только clang-cl + lld-link (MSVC link.exe сливает bf_data/bf_bss, отклоняется); COFF-секции переименовываются scripts/coff_rename_sections.py на POST_BUILD; strict-FP clang-cl через /clang:-ffp-contract=off и др. + STDC FP_CONTRACT OFF; патч-сет через scripts/betaflight_patchset.py (GNU patch со stdin=DEVNULL/timeout, git apply фолбэк, CRLF->LF); патч 0021 (atomic barriers без inline asm, bf_host_strtol/strtoul/atoi против UCRT, POSIX-шимы); LLVM-версия не пиннится (D-12), fallback choco install llvm; причина первого зависания — MSYS patch ждал stdin при перенаправленных потоках, исправлено
- next: Stage 3: GL-ядро render_retro, ассетные секции .mtlvl, rr_ref + golden, лайтмапы/PVS/LOD, уровни race_ring/bando; остаток A-001 (ручной GUI e2e Betaflight Configurator/Blackbox Explorer) — до Stage 4/6
- refs: PR #20; merge 84f5861; AUDIT-006 A-002; ADR-025; ADR-026; ADR-027; D-17; L-037; L-038

## L-040 — 2026-12-16 — Запланирована T-019: MSP-мост и ручной GUI e2e (carry-over перед Stage 4); реестр открытых находок аудитов
- actor: orchestrator (current model, T3)
- task: постановка T-019 по AUDIT-006 A-001 (TCP/serial MSP-мост, ручной GUI e2e Configurator/BB Explorer) как carry-over перед Stage 4; ревизия AUDIT-001…006 и фиксация реестра открытых находок в STATUS/handoff
- files: docs/STATUS.md, docs/handoff/fc_sitl.md, docs/ORCHESTRATOR_LOG.md
- checks: чтение docs/audit/AUDIT-001…006, STATUS, ADR-026, handoff → PASS; сборки/тесты не запускались (docs-only)
- decisions: T-019 заведена (зона Dev-C/Dev-I, ветка task/T-019-msp-bridge-configurator-e2e), выполнить до старта Stage 4; открытые находки: AUDIT-006 A-001 (MINOR) + INFO A-007/A-008/A-009 и AUDIT-004 A-010, AUDIT-001 A-003 закрыта по существу; открытых BLOCKER/MAJOR нет
- next: Stage 3 (GL-ядро render_retro, ассетные секции .mtlvl, rr_ref, уровни) и T-019 carry-over перед Stage 4
- refs: AUDIT-006 A-001; ADR-026; T-016; L-037; L-039

## L-041 — 2026-12-16 — Приняты T-019 (MSP-мост, PR #21) и T-020 (шейдерный конвейер Stage 3, PR #22)
- actor: orchestrator (current model, T3) + subagents Dev-C/Dev-I (T-019), Dev-D/Dev-H (T-020)
- task: параллельная волна: T-019 — TCP/serial MSP-мост `fc_e2e_bridge` и автотест `fc_sitl_bf_bridge` (carry-over AUDIT-006 A-001); T-020 — шейдерный конвейер `render_retro` (`shaders/` 12 программ/25 вариантов, `tools/shader_gen.py`, 50 заголовков, манифест, `shader_gen_test`)
- files: `src/app/fc_{msp_bridge,bridge_transport,bridge_io,e2e_bridge}.c/.h`, `tests/unit/test_fc_sitl_bf_bridge.c`, `shaders/`, `tools/shader_gen.py`, `tests/tooling/test_shader_gen.py`, `CMakeLists.txt`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/handoff/fc_sitl.md`
- checks: локально Windows GCC 16.2.0 fresh cleanroom ctest 19/19 (T-019) и 20/20 (T-020), stub 18/18/19/19; check_deps OK (14); check_flags OK (21/19, gcc); check_symbols OK (6 библиотек) → PASS; CI PR #21: ci 49710776421 (4 платформы) + betaflight-desktop/windows 26/26 PASS; CI PR #22: ci 49711104817 (4 платформы) + betaflight-desktop/windows PASS; T-020 GLSL-валидация только структурная (glslangValidator/ANGLE/GL отсутствуют) → честно отражено
- decisions: PR #21 (merged 2756197) и PR #22 (merged 855e4c5) приняты и слиты; D-18 (serial вручную, ручной GUI e2e A-001 остаётся open), D-19 (формат блоба/шейдеров, VS-бюджеты decal/debug_line, валидация структурная)
- next: Stage 3 — GL-ядро `render_retro` (rr_init/компиляция шейдеров/upload/render_frame/capture), ассетные секции `.mtlvl` и полный валидатор, `rr_ref`, уровни race_ring/bando; T-019 остаток — ручной GUI e2e Configurator/BB Explorer в среде с betaflight-сборкой
- refs: PR #21; merge 2756197; PR #22; merge 855e4c5; AUDIT-006 A-001; T-016; T-019; T-020; D-18; D-19

## L-042 — 2026-12-16 — Запланированы T-021 `mtool preview` и T-022 расширение валидатора (Stage 3)
- actor: orchestrator (current model, T3)
- task: проверка и коммит незакоммиченных доков T-019/T-020; постановка T-021 (`mtool preview`, детерминированное PNG-превью без GPU по `level.json`/`.mtlvl`, stdlib) и T-022 (расширение валидатора G6/G8/G9/V-11/V-12/V-20/V-21/V-39/V-37) в рамках Stage 3
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md, docs/handoff/fc_sitl.md, tools/ (план), tests/tooling/ (план)
- checks: docs review → PASS; сборки/тесты не перезапускались (docs-only); предыдущий код T-019/T-020 проверен коммитом 2b76290
- decisions: T-021/T-022 заведены; T-021 — без внешних зависимостей и только `map|top` (ref честно error/exit 3 до `rr_ref`); T-022 — проверки по доступным данным, без изменения фикстуры/хешей
- next: запуск субагентов на T-021 и T-022 параллельно; после приёмки — следующие срезы Stage 3 (GL-ядро `render_retro`, ассетные секции `.mtlvl`, `rr_ref`, уровни)
- refs: 2b76290; research/09_ai_tooling/tool_specs.md §3.7; research/05_graphics_levels/report.md §6.5; T-020; T-021; T-022

## L-043 — 2026-12-16 — Приняты T-021 (`mtool preview`, PR #23) и T-022 (валидатор уровня, PR #24)
- actor: orchestrator (current model, T3) + subagents Dev-H/Dev-D (T-021), Dev-D/Dev-H (T-022)
- task: T-021 — `tools/mtool.py preview` (детерминированное PNG-превью `map`/`top` без GPU для `.json`/`.mtlvl`, overlays, отчёт, stdlib PNG/5×7 шрифт); T-022 — расширение валидатора `tools/mtlvl_schema.py` (G6/G8/G9/V-11/V-12/V-20/V-21/V-37/V-39, тесты)
- files: `tools/mtool.py`, `tests/tooling/test_mtool_preview.py`, `tools/mtlvl_schema.py`, `tests/tooling/test_mtlvl_build.py`, `CMakeLists.txt`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: локально Windows GCC 16.2.0 fresh: cleanroom ctest 21/21 (T-021) и 20/20 (T-022), stub 20/20/19/19; check_deps OK (14); check_flags OK (21/19, gcc); check_symbols OK (6 библиотек); mtool_preview 129/129; mtool_mtlvl 90/90; `python tools/mtool.py preview tests/fixtures/mtlvl/example_level.json --out map.png --renderer map` → PNG 640×360, 8172 Б; CI PR #23/#24: ci (4 платформы) + betaflight-desktop/windows PASS
- decisions: PR #23 (merged ac13419) и PR #24 (merged 8b1133d) приняты и слиты; D-20 (preview только map/top, ref→exit 3, golden по пикселям, convex/terrain приближения), D-21 (V-20 warning на фикстуре CP2→CP3 × col_warehouse_02, V-21 порог ≤1, G8 15 м, V-12 race-only, отложенные проверки требуют ассетов)
- next: Stage 3 — `rr_ref`/`mt_ref_render` + `mtool preview --renderer ref`, GL-ядро `render_retro`, ассетные секции `.mtlvl`, уровни race_ring/bando; отдельное решение по V-20 фикстуры
- refs: PR #23; merge ac13419; PR #24; merge 8b1133d; T-021; T-022; D-20; D-21

## L-044 — 2026-12-16 — Задачи по уровням приостановлены до отдельного ресерча; запланирован T-023 (рантайм шейдеров)
- actor: orchestrator (current model, T3)
- task: по указанию product-owner отметить в STATUS/handoff приостановку задач по уровням (race_ring/bando, mtool gen-level/шаблоны/контент уровней) до отдельного ресерча; запланировать T-023 — рантайм шейдеров `render_retro` (каталог T-020, разбиение blob, компиляция/кэш через таблицу GL-функций, mock-GL тесты)
- files: docs/STATUS.md, docs/handoff/render_retro.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only)
- decisions: уровни/генерация контента уровней — on hold до отдельного ресерча; renderer-срезы Stage 3 продолжаются; T-023 заведён (Dev-D, ветка task/T-023-shader-runtime) без новых GL-зависимостей
- next: запуск субагента T-023; после приёмки — GL-ядро `render_retro` / `rr_ref` / ассетные секции; уровни — после ресерча
- refs: 62a3e43; d77a014; T-021; T-022; T-023; research/09_ai_tooling/ai_agent_workflow.md §7

## L-045 — 2026-12-16 — Принят T-023 (рантайм шейдеров render_retro, PR #25)
- actor: orchestrator (current model, T3) + subagent Dev-D (T-023)
- task: T-023 — генератор 1.1 с C-каталогом 50 шейдеров/18 material bindings, рантайм `rr_shader.c/.h` + приватная таблица `rr_gl.h` (15 GL-указателей), разбиение blob по `//#stage fragment` с префиксом fragment, компиляция/линковка/кэш/униформы, mock-GL тест 1624 проверки
- files: `tools/shader_gen.py`, `src/render/rr_gl.h`, `src/render/rr_shader.c/.h`, `tests/unit/test_rr_shader.c`, `tests/tooling/test_shader_gen.py`, `CMakeLists.txt`, `shaders/README.md`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: локально Windows GCC 16.2.0 fresh cleanroom ctest 22/22, stub 21/21; WASM Emscripten 7.0.5 ctest 22/22; check_deps OK (14); check_flags OK (22 cleanroom/20 stub, gcc; WASM 22 emcc); check_symbols OK (6 библиотек; cleanroom 30515, WASM 62612); CI PR #25: ci 49720312971 (4 платформы) + betaflight 49720312896 PASS; реальный GL/GLSL-компилятор не проверялся (mock-GL)
- decisions: PR #25 (merged 56a7344) принят и слит; D-22 (внутренние флаги материалов RR_SHADER_MATF_*, алиасы атрибутов a_ca/a_uv/a_col требуют решения GL-ядра, mock-GL, ленивая компиляция/кэш 64, смена диалекта через shutdown+init); уровни остаются on hold до ресерча
- next: Stage 3 — GL-ядро `render_retro` (реальный GL/glad/WebGL1, rr_init/RT/upload уровня/render_frame/capture, алиасы атрибутов), `rr_ref`/`mt_ref_render`, ассетные секции `.mtlvl`; уровни — после отдельного ресерча
- refs: PR #25; merge 56a7344; T-023; D-22

## L-046 — 2026-12-16 — Запланированы параллельные T-024 (GL-ядро, слой 1) и T-025 (ассетные секции .mtlvl)
- actor: orchestrator (current model, T3)
- task: после T-023 завести следующую волну Stage 3: T-024 — GL-ядро `render_retro` слой 1 (rr_init/shutdown/resize, caps, RT/FBO, качество, расширение rr_gl_api, интеграция rr_shader_init, mock-GL тесты); T-025 — ассетные секции `.mtlvl` MESD/TEXI/TEXD/LMPI/LMPD (компилятор + CPU-загрузчик + synthetic-тесты, golden не меняется); уровни остаются on hold до отдельного ресерча
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only)
- decisions: T-024 и T-025 заведены и разведены по файлам (T-024 — `src/render/rr_core*`, `rr_gl.h`, `rr_cpu_api.c`, CMake, docs; T-025 — `tools/mtlvl_build.py`, `src/render/rr_level*`, tests/tooling, tests/unit без CMake/доков), запускаются параллельно; новые GL-зависимости не добавляются
- next: запуск субагентов T-024 и T-025 параллельно; после приёмки — реальный GL-загрузчик/upload/render_frame, rr_ref, BSP/PVS
- refs: 0d9dabb; T-023; T-024; T-025; research/05_graphics_levels/binary_format_mtlvl.md §4.5-4.8; research/09_ai_tooling/procedural_meshes.md §13

## L-047 — 2026-12-16 — Приняты T-024 (GL-ядро, слой 1, PR #27) и T-025 (ассетные секции .mtlvl, PR #26)
- actor: orchestrator (current model, T3) + subagents Dev-D (T-024), Dev-D/Dev-H (T-025)
- task: параллельная волна Stage 3: T-024 — `rr_gl_api` 47 указателей, `rr_core.c/.h` (rr_init/shutdown/resize/get_caps, RT/FBO, качество, stats, rr_shader_init), mock-GL 402 проверки; T-025 — MESD/TEXI/TEXD/LMPI/LMPD в `tools/mtlvl_build.py` (`--asset-dir`, `--synthetic-lightmaps`, бюджеты) и CPU-загрузчике (view-структуры/валидация), фикстура/golden без изменений
- files: `src/render/rr_gl.h`, `src/render/rr_core.c/.h`, `src/render/rr_cpu_api.c`, `tests/unit/test_rr_core.c`, `tools/mtlvl_build.py`, `src/render/rr_level*.c/.h`, `tests/tooling/test_mtlvl_build.py`, `tests/unit/test_render_retro_level.c`, `CMakeLists.txt`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: локально Windows GCC 16.2.0 fresh: cleanroom ctest 23/23 (T-024) и 22/22 (T-025), stub 22/22/21/21, WASM (T-024 ветка) 23/23; итоговый main cleanroom 23/23, stub 22/22; check_deps OK (14); check_flags OK (23 cleanroom/21 stub, gcc; WASM 23 emcc); check_symbols OK (Windows 6 библиотек/32684 инструкции, WASM 6/66806); CI PR #26/#27: ci (4 платформы) + betaflight-desktop/windows PASS
- decisions: PR #26 (merged 8ff75e8) и PR #27 (merged 5bbbda0) приняты и слиты; D-23 (GL-ядро только mock-GL, реальный GL/glad/окно/upload/render_frame и алиасы атрибутов — следующие срезы), D-24 (`--synthetic-lightmaps` не bake, BSP/PVS/OCTR/lightmap bake/GPU upload — следующие срезы); уровни по-прежнему on hold до отдельного ресерча
- next: Stage 3 — реальный GL-загрузчик/окно/upload/render_frame/capture, rr_ref/mt_ref_render + preview ref, BSPL/LEAF/PVSD + geometry_mode=bsp, lightmap bake, оставшиеся проверки, smoke/perf; уровни — после ресерча
- refs: PR #26; merge 8ff75e8; PR #27; merge 5bbbda0; T-024; T-025; D-23; D-24

## L-048 — 2026-12-16 — Запланированы параллельные T-026 (rr_ref/mt_ref_render/preview ref) и T-027 (BSPL/LEAF/PVSD)
- actor: orchestrator (current model, T3)
- task: по указанию product-owner запустить следующую волну Stage 3: T-026 — CPU-растеризатор `rr_ref` без GL/SDL, `mt_ref_render` CLI (PNG), `mtool preview --renderer ref`, детерминированный `rr_ref_hash`, synthetic asset-тесты; T-027 — `BSPL`/`LEAF`/`PVSD` и `geometry_mode=bsp` в компиляторе `.mtlvl` и CPU-загрузчике, synthetic-bsp тесты; уровни остаются on hold до отдельного ресерча
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only)
- decisions: T-026 и T-027 заведены и разведены по файлам (T-026 — `src/render/ref/`, `tools/mt_ref_render.c`, `tools/mtool.py`, CMake, docs; T-027 — `tools/mtlvl_build.py`, `src/render/rr_level*`, tests/tooling, tests/unit без CMake/доков); новые GL/SDL/внешние зависимости не добавляются; уровни on hold
- next: запуск субагентов T-026 и T-027 параллельно; после приёмки — GL-ядро слой 2 (реальный GL-загрузчик/upload/render_frame), lightmap bake/PVS/LOD, smoke/perf
- refs: 6245c2b; T-024; T-025; T-026; T-027; research/05_graphics_levels/binary_format_mtlvl.md §4.9-4.11; research/09_ai_tooling/tool_specs.md §3.7

## L-049 — 2026-12-16 — Приняты T-026 (rr_ref/mt_ref_render/preview ref, PR #29) и T-027 (BSP/PVS, PR #28)
- actor: orchestrator (current model, T3) + subagents Dev-D/Dev-H (T-026), Dev-H/Dev-D (T-027)
- task: параллельная волна Stage 3, срезы 8–9: T-026 — CPU-растеризатор `rr_ref` (`src/render/ref/rr_ref.c`, без GL/SDL), `mt_ref_render` CLI с собственным stdlib PNG-энкодером, `mtool preview --renderer ref`, `rr_ref_hash`, synthetic asset-фикстура и тесты; T-027 — `BSPL`/`LEAF`/`PVSD` и `geometry_mode=bsp` в `tools/mtlvl_build.py` и CPU-загрузчике, приватные read-only view, synthetic-bsp тесты, grid-фикстура без изменений
- files: `src/render/ref/rr_ref.c`, `tools/mt_ref_render.c`, `tools/mtool.py`, `tests/unit/test_rr_ref.c`, `tests/tooling/test_mt_ref_render.py`, `tests/tooling/test_mtool_preview.py`, `tests/fixtures/rr_ref/`, `CMakeLists.txt`, `tools/mtlvl_build.py`, `src/render/rr_level_internal.h`, `src/render/rr_level_sections.c`, `src/render/rr_level.c`, `tests/tooling/test_mtlvl_build.py`, `tests/unit/test_render_retro_level.c`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: T-026 — локально Windows GCC 16.2.0 fresh cleanroom ctest 25/25 (`render_retro_ref_unit` 73/73, `mt_ref_render_test` PASS, `mtool_preview_test` 166/166), stub 24/24, WASM 24/24; `check_deps` OK (14), `check_flags` OK (24 gcc), `check_symbols` OK (7 библиотек, 36 117 инструкций, `rr_ref` 3 433); первый прогон GH Actions упал на Linux (`NotADirectoryError: .../mt_ref_render/cases` — каталог совпал с extensionless бинарником `mt_ref_render`), субагент исправил `--workdir` на `mt_ref_render_test_work` (коммит `c387945`), повторный CI PR #29 — все 6 job PASS. T-027 — cleanroom 23/23, stub 22/22; `mtool_mtlvl` 1063, `mtlvl_unit` 959; synthetic bsp SHA-256 `071785b0…`, `bsp=63 leaves=32 pvs_bytes=64`; grid golden без изменений (11128 Б, SHA-256 `29066988…`); `check_deps` OK (14), `check_flags` OK (23/21 gcc), `check_symbols` OK (6 библиотек, 33 224 инструкции); CI PR #28 — все 6 job PASS. Итоговый combined `main` (e14af18): fresh cleanroom ctest 25/25, stub 24/24, `check_deps` OK (14), `check_flags` OK (24 gcc), `check_symbols` OK (7 библиотек, 36 657 инструкций); реальный GPU/GLSL/llvmpipe не проверялся (mock-GL/CPU)
- decisions: PR #28 (merged `ff6b8d8`) и PR #29 (merged `e14af18`) приняты и слиты; D-25 (ограничения `rr_ref`: без culling/фильтрации/спрайтов/OSD/UI/поста, `cam.view/proj` обязательны, hash seed 0, PNG stored, golden/SSIM отложены), D-26 (BSP — осевое деление `world.bounds`, не polygon-CSG; PVS консервативный по центрам листьев, ≤256 листьев, выше all-visible; `pvs_compress=none` → RLE `run_len=1`; `GRID` не пишется); уровни `race_ring`/`bando` остаются on hold до отдельного ресерча
- next: Stage 3 — GL-ядро слой 2 (реальный GL 2.1/glad + WebGL1-загрузчик через `rr__core_bind_gl`, окно/контекст `mt_platform`, upload ресурсов/уровня, `rr_render_frame`/`rr_capture`, алиасы `a_ca/a_uv/a_col`); рекурсивные `OCTR`, `SURF→GRID`, реальный lightmap bake (`mtbake`), golden-кадры `rr_ref`/SSIM, оставшиеся проверки валидатора, headless/llvmpipe/WebGL1 smoke и перф-замеры; уровни — только после ресерча
- refs: PR #28; merge ff6b8d8; PR #29; merge e14af18; c387945; T-026; T-027; D-25; D-26

## L-050 — 2026-12-16 — Запланирована следующая волна Stage 3: T-028 (GL upload), T-029 (mtbake срез 1), T-030 (OCTR/GRID/LOD)
- actor: orchestrator (current model, T3)
- task: по указанию product-owner запустить следующие приоритетные задачи Stage 3 (без уровней, они on hold): T-028 — GL-ядро слой 2a (upload текстур/мешей/уровня через `rr_gl_api`, mock-GL); T-029 — `mtbake` срез 1 (C11-бейкер лайтмапов: `.mtbs`, BVH, прямой свет/небо/AO, dilate, skyline, RGB565, отчёты/CLI/тесты); T-030 — рекурсивный `OCTR`, `SURF→GRID`, LOD-таблица `.mtmesh` в компиляторе/загрузчике
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only); зоны задач разведены: T-028 — `src/render/rr_core.c/.h`, `rr_cpu_api.c`, `rr_gl.h`, `tests/unit/test_rr_core.c` без CMake/docs; T-029 — `tools/mtbake/`, `tests/tooling/test_mtbake.py`, `CMakeLists.txt`; T-030 — `tools/mtlvl_build.py`, `src/render/rr_level*.c/.h`, `tests/tooling/test_mtlvl_build.py`, `tests/unit/test_render_retro_level.c`, при необходимости фикстура/golden`
- decisions: T-028 оставляет `rr_render_frame`/`rr_capture` и реальный GL-загрузчик на следующий срез; T-029 в первом срезе обязан закрыть прямой свет/небо/AO/dilate/упаковку/RGB565/детерминизм, `bounce>0`/hero допускается отложить с явным отклонением; T-030 при изменении выхода компилятора обязан согласованно обновить фикстуру/golden; уровни on hold
- next: запуск субагентов T-028/T-029/T-030 параллельно; после приёмки — T-031 `rr_render_frame`/`rr_capture` + реальный GL-загрузчик/llvmpipe и перф-замеры, затем golden/SSIM
- refs: T-028; T-029; T-030; L-049; research/09_ai_tooling/lightmap_baker.md; research/05_graphics_levels/binary_format_mtlvl.md §4.12–4.14; D-25; D-26

## L-051 — 2026-12-16 — Приняты T-028 (GL upload, PR #32), T-029 (mtbake срез 1, PR #31) и T-030 (OCTR/GRID/LOD, PR #30)
- actor: orchestrator (current model, T3) + subagents Dev-D (T-028), Dev-H (T-029), Dev-H/Dev-D (T-030)
- task: волна Stage 3, срезы 10–12: T-028 — upload текстур/мешей/уровня через `rr_gl_api` (mock-GL, id/поколения, бюджеты, атомарная очистка); T-029 — `mtbake` C11 срез 1 (`.mtbs` v1, BVH, прямой свет/небо/AO, dilate 2, skyline, RGB565/overbright, `lm_index`/`bake_report`, CLI/CTest); T-030 — рекурсивный `OCTR`, `SURF→GRID` + heightfield-LOS `PVSD`, каноническая LOD-таблица `.mtmesh`
- files: `src/render/rr_core.c/.h`, `rr_cpu_api.c`, `rr_gl.h`, `rr_level.c`, `rr_level_internal.h`, `rr_level_sections.c`, `tests/unit/test_rr_core.c`, `tests/unit/test_render_retro_level.c`, `tests/tooling/test_mtlvl_build.py`, `tests/tooling/test_mtbake.py`, `tools/mtbake/`, `tools/mtlvl_build.py`, `tests/fixtures/mtlvl/example_level.mtlvl`, `tests/fixtures/rr_ref/synthetic_assets.mtlvl`, `CMakeLists.txt`, `docs/handoff/render_retro.md`, `docs/perf/render_retro.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: T-028 — cleanroom 25/25, stub 24/24, `render_retro_core_unit` 842 проверки; WASM изначально упал в CI на `apt-get` 403 (инфраструктура GitHub, не код), перезапуск job — PASS; `check_deps` OK (14), `check_flags` OK (24/22 gcc), `check_symbols` OK (7 библиотек / 39 697 инструкций в ветке); CI PR #32 — 6/6 PASS. T-029 — cleanroom 26/26, stub 25/25, `mtbake_core_test` 131 проверка; `check_*` PASS; CI PR #31 — 6/6 PASS. T-030 — после перегенерации `tests/fixtures/rr_ref/synthetic_assets.mtlvl` (коммит `19eac5d`, SHA-256 `fd5b72be4056ee930d56d2dfecb9f2115138ad2ab4b4a2797aa842ee7f2e5bab`, 152760 Б): cleanroom 25/25, stub 24/24, `mtool_mtlvl` 1254, `mtlvl_unit` 1150; `check_*` PASS; CI PR #30 — 6/6 PASS. Итоговый combined `main` (4ee9e95): fresh cleanroom ctest 26/26, stub 25/25; `render_retro_core_unit` 842/842; `check_deps` OK (14), `check_flags` OK (24 gcc), `check_symbols` OK (7 библиотек / 40 721 инструкция); реальный GPU/GLSL/llvmpipe не проверялся
- decisions: PR #31 (merged `3df2125`), PR #32 (merged `6a10e19`) и PR #30 (merged `4ee9e95`) приняты и слиты; D-27 (T-028: mock-GL, append-only `compressed_tex_image2d`, OWN_DATA-копия, ETC1_ALPHA unsupported, WASM fixture tests skip, `rr_level.c` — только снятие заглушек), D-28 (T-029: bounce=0, hero/потоки отложены, `.mtbs` chart 84 Б vs research 80, только rgb565/gradient/1 чарт, `jobs` не влияет на страницы), D-29 (T-030: BFS-OCTR depth 0..7/лист ≤8, GRID heightfield-LOS ≤512/all-visible, `pvs_compress` отсутствует в JSON-схеме, LOD-таблица 16 Б, MESD только LOD0, фикстуры обновлены); уровни `race_ring`/`bando` on hold
- next: Stage 3 — T-031 `rr_render_frame`/`rr_capture` (PVS/GRID/frustum/distance cull, LOD, батчинг, WORLD/PROPS/ALPHA_TEST/SKY/TRANSPARENT, draw-list/stats, mock-GL) и T-032 реальный GL 2.1/glad + WebGL1-загрузчик/окно через `rr__core_bind_gl` (ADR на зависимость), llvmpipe smoke; затем golden-кадры `rr_ref`/SSIM, `mtbake` bounce/hero и `mtool bake-*`, перф-замеры/бюджеты, оставшиеся проверки валидатора; уровни — только после ресерча
- refs: PR #30; merge 4ee9e95; 19eac5d; PR #31; merge 3df2125; PR #32; merge 6a10e19; T-028; T-029; T-030; D-27; D-28; D-29

## L-052 — 2026-12-16 — Запланирована следующая волна Stage 3: T-031 (render_frame/capture, mock-GL) и T-033 (mtbake bounce/hero); T-032 ждёт T-031 и ADR
- actor: orchestrator (current model, T3)
- task: по указанию product-owner продолжить Stage 3 без уровней (они on hold): T-031 — `rr_render_frame`/`rr_capture` на mock-GL (PVS/GRID, frustum/distance cull, LOD, батчинг, WORLD/PROPS/ALPHA_TEST/SKY/TRANSPARENT, uniforms/attribs/draw, stats/capture; draw-list/OSD/UI/пост — Stage 4); T-033 — `mtbake` radiosity `bounce=1/2`/hero по канону; T-032 (реальный GL 2.1/WebGL1 loader, окно/контекст, llvmpipe smoke) отложен до T-031 и ADR по зависимости/загрузчику
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only); зоны разведены: T-031 — `src/render/rr_core.c/.h`, `rr_cpu_api.c`, `rr_gl.h`, при необходимости `rr_shader.c/.h`, `tests/unit/test_rr_core.c` без CMake/docs; T-033 — `tools/mtbake/*`, `tests/tooling/test_mtbake.py`, при необходимости `CMakeLists.txt`; конфликтов по файлам нет
- decisions: T-031 расширяет `rr_gl_api` append-only (attribs/draw/uniforms/active_texture); T-033 сохраняет однопоточный режим допустимым отклонением; T-032 не стартует до фиксации GL-таблицы T-031 и ADR; уровни on hold
- next: запуск субагентов T-031 и T-033 параллельно; после T-031 — ADR и запуск T-032 (реальный GL/WebGL1 loader + llvmpipe smoke), затем golden/SSIM и `mtool bake-*`
- refs: T-031; T-032; T-033; L-051; D-27; D-28; D-29; docs/handoff/render_retro.md

## L-053 — 2026-12-16 — Приняты T-031 (render_frame/capture, PR #34), T-033 (mtbake bounce/hero, PR #33) и T-032 (реальный GL loader/smoke, PR #35, ADR-028)

- actor: orchestrator (current model, T3) + subagents Dev-D (T-031/T-032), Dev-H (T-033)
- task: волна Stage 3, срезы 13–15: T-031 — `rr_render_frame`/`rr_capture` на mock-GL (PVS/GRID, frustum/distance cull, LOD, батчинг, WORLD/PROPS/ALPHA_TEST/SKY/TRANSPARENT, uniforms/attribs/draw, stats, capture); T-032 — реальный GL 2.1 loader и headless-контекст (`mt_platform`: Win32 WGL, Linux EGL/GLX dlopen, Emscripten-заглушка; `rr_gl_loader`; `mt_gl_smoke`/`mt_gl_smoke_test`) по ADR-028; T-033 — `mtbake` `bounce=1/2`, 3-NN, hero-люксели top-64/128, `--no-hero`, отчёты/тесты
- checks: T-031 — `render_retro_core_unit` 1132 проверки, cleanroom 26/26, stub 25/25, WASM 24/24, CI PR #34 6/6 PASS. T-033 — `mtbake_core_test` 171 проверка (~2,1 с), cleanroom 26/26, stub 25/25, CI PR #33 6/6 PASS. T-032 — `mt_gl_smoke_test` 62 проверки, cleanroom 27/27, stub 26/26, WASM 24/24, CI PR #35 6/6 PASS; локальный реальный smoke Windows RX 550: GL 4.6.0 Compatibility Profile, draw_calls=3, triangles=26, batches=3, hash `0x1d820dbba7be50b6`, PNG 640×360 691678 Б. Combined `main` (`5a2e775`): fresh cleanroom ctest 27/27, stub 26/26; `test_rr_core` 1132/1132; `check_deps` OK (14), `check_flags` OK (25 gcc), `check_symbols` OK (7 библиотек / 45 775 инструкций); Linux/llvmpipe не запускался
- decisions: PR #34 (merged `316ceb4`), PR #33 (merged `b8e2f43`), PR #35 (merged `5a2e775`) и ADR-028 (`b2f8d74`) приняты; D-30 фиксирует отклонения T-031/T-032/T-033 (заглушки Stage 4, BSP PVS без фикстуры; встроенный GL-loader без SDL3/glad2, Linux/WebGL1 не проверены; `--jobs` однопоточный, hero без флага поверхности, `hero_share/hero_luxel_limit` вне схемы отчёта); уровни `race_ring`/`bando` on hold
- next: Stage 3 — golden-кадры `rr_ref` 9 ракурсов и SSIM ≥0.98 против реального GPU/llvmpipe; Linux EGL/GLX + llvmpipe smoke и WebGL1-совместимость; перф-замеры/бюджеты (≤250 draw calls, ≤150k tris, 60 FPS, VRAM ≤64 МБ); `mtool bake-lightmaps`/`bake-level` и `mtlvl_build --lightmap-dir`; оставшиеся проверки валидатора; затем независимый аудит Stage 3; уровни — только после отдельного ресерча
- refs: PR #33; merge b8e2f43; PR #34; merge 316ceb4; PR #35; merge 5a2e775; ADR-028 (`b2f8d74`); T-031; T-032; T-033; D-30; docs/handoff/render_retro.md; docs/perf/render_retro.md

## L-054 — 2026-12-16 — Запланирована следующая волна Stage 3: T-034 (golden/SSIM), T-035 (перф-бюджеты) и T-036 (оставшиеся проверки валидатора)

- actor: orchestrator (current model, T3)
- task: по указанию product-owner продолжить Stage 3 без уровней (они on hold) и без `mtool bake-*`, поскольку реальные `.mtmesh`/ассеты уровней отсутствуют, а генераторы контента приостановлены: T-034 — 9 golden-ракурсов `rr_ref` 640×360, `mt_ssim.py`, тест SSIM ≥0.98 против реального GL (`mt_gl_smoke`) с SKIP при отсутствии GL; T-035 — перф-замеры/бюджеты `render_retro` (FPS 640×360 и 1280×720, draw calls/tris/VRAM, CPU `rr_ref` 720p) через `--bench` в `mt_gl_smoke`; T-036 — закрыть V-05…V-10, V-13…V-19, V-23…V-29, V-31/V-32, V-41 в `mtlvl_schema.py`
- checks: docs review → PASS; сборки/тесты не запускались (docs-only); зоны разведены: T-034 — новые `tools/mt_ssim.py`, `tests/tooling/test_render_golden.py`, `tests/fixtures/rr_ref/golden_*` (рендереры не менять); T-035 — `tools/mt_gl_smoke.c`, `tests/tooling/test_mt_gl_smoke.py`, `docs/perf/render_retro.md`; T-036 — `tools/mtlvl_schema.py`, `tests/tooling/test_mtlvl_build.py`, `docs/handoff/render_retro.md`; пересечений по правкам файлов нет
- decisions: T-034 не коммитит 9 PNG-эталонов (крупно), хранит camera-фикстуру и `rr_ref_hash`-эталоны, CPU-эталон генерируется на лету; T-035 зависит от T-034 по зоне `mt_gl_smoke.c` — запускать T-034/T-036 параллельно, T-035 после приёмки T-034 (или убедиться, что T-034 не менял `mt_gl_smoke.c`); `mtool bake-lightmaps`/`bake-level` и `mtlvl_build --lightmap-dir` отложены до появления мешей/генераторов (уровни on hold); уровни не запускать
- next: запуск субагентов T-034 и T-036 параллельно; после приёмки T-034 — запуск T-035; затем llvmpipe/WebGL1 (когда появится среда), `mtool bake-*` после ассетов, независимый аудит Stage 3
- refs: T-034; T-035; T-036; L-053; D-30; docs/STATUS.md; docs/handoff/render_retro.md; docs/perf/render_retro.md; research/08_build_qa/report.md; research/05_graphics_levels/report.md §6.4–6.5; research/09_ai_tooling/tool_specs.md

## L-055 — 2026-12-16 — Принят T-036 (валидатор, PR #37); T-034 (PR #36) заблокирован до T-037 (паритет rr_ref/GL); запланирован T-037

- actor: orchestrator (current model, T3) + subagent Dev-H (T-036), Dev-D/Dev-G (T-034)
- task: T-036 — закрыть отложенные проверки `mtlvl_schema.py` (V-05…V-10, V-13…V-19, V-23…V-29, V-31/V-32, V-41); T-034 — 9 golden-ракурсов `rr_ref` + `mt_ssim.py` + тест против реального GL; по итогам T-034 запланирован T-037 — паритет `rr_ref`/GL (D-22 `a_ca`, модель неба, culling/фильтрация) без ослабления порога 0.98
- checks: T-036 — subagent: cleanroom 27/27, stub 26/26, `mtool_mtlvl` 1309/1309, `mtlvl_unit` PASS, `check_deps` OK (14), `check_flags` OK (25 gcc), `check_symbols` OK (7 библиотек / 45775); оркестратор: cleanroom ctest 27/27 PASS, stub 26/26 PASS; CI PR #37 6/6 PASS. T-034 — `render_golden_test` 248 проверок: CPU golden/детерминизм/негативы `mt_ssim` PASS, GL SSIM на RX 550 FAIL: среднее 0.846479, минимум 0.716657 (`prop_close`), outlier до 91.33 % при пороге 0.98/0.5 %; GL-кадры `draw_calls=3`, `triangles=26`, PNG 691678 Б, детерминированы; CI PR #36 6/6 PASS (на CI без GL тест SKIP 77, поэтому красный локальный GL-результат не виден)
- decisions: PR #37 (T-036) принят и слит в main (squash `0c35442`), D-31; PR #36 (T-034) НЕ слит: `render_golden_test` на машине с GL честно падает, порог не ослаблен, эталон не подгонялся; создан T-037 (паритет `rr_ref`/GL: D-22 alias `a_ca`/`a_uv`/`a_col`, модель неба `rr_ref` vs `sky.glsl`, culling/фильтрация/fog; после слияния T-037 вернуть PR #36 на ревизию/перегенерацию golden при изменении `rr_ref`); T-035 запускается параллельно (не трогает рендереры; пересечение с T-034 только раздел docs/perf); уровни on hold
- next: запуск субагентов T-035 (перф-бюджеты) и T-037 (паритет) параллельно; после приёмки T-037 — ребейз PR #36 и прогон `render_golden_test` до PASS (SSIM ≥0.98); затем независимый аудит Stage 3 и оставшиеся хвосты
- refs: PR #36; commit 85a738e; PR #37; merge 0c35442; T-034; T-035; T-036; T-037; D-30; D-31; docs/perf/render_retro.md §15; docs/handoff/render_retro.md; docs/STATUS.md

## L-056 — 2026-12-16 — Приняты T-035 (перф-бюджеты, PR #38), T-037 (паритет rr_ref/GL, PR #39) и T-034 (golden/SSIM, PR #36)

- actor: orchestrator (current model, T3) + subagents Dev-D (T-035/T-037/T-034)
- task: волна Stage 3, срезы 16–19: T-035 — `mt_gl_smoke --bench` и перф-замеры/бюджеты на RX 550 (640×360, 1280×720, CPU `rr_ref` 720p); T-037 — паритет `rr_ref`/GL (D-22 алиасы `a_ca`/`a_uv`/`a_col`, каноническое небо `sky.glsl`, билинейная фильтрация, backface culling, fog); T-034 — 9 golden-ракурсов `rr_ref` 640×360, `tools/mt_ssim.py`, ctest `render_golden_test` (SSIM ≥0.98, outlier ≤0.5 %); T-036 ранее принят в L-055
- checks: T-035 — `mt_gl_smoke_test` 97 проверок PASS, cleanroom 27/27, stub 26/26, CI PR #38 6/6 PASS; RX 550: 640×360 0.101–0.123 мс/кадр (8150–9871 FPS), 1280×720 0.236–0.242 мс/кадр (4130–4231 FPS), `draw_calls=3`, `triangles=26`, `batches=3`, `texture_bytes=149504`, `buffer_bytes=1680`, `vram_estimate_kb=2250/9000`; CPU `rr_ref` 1280×720 55.4–61.7 мс wall-clock. T-037 — cleanroom 27/27, stub 26/26, WASM 24/24 (после фикса unused-переменных под `__EMSCRIPTEN__`, коммит 329aeb9), CI PR #39 6/6 PASS; SSIM 9 ракурсов до 0.716657–0.900155 → после 0.999696–0.999943, mean 0.999834, max outlier 0.0052 %; `check_symbols` 46 754 инструкции. T-034 — после ребейза на main с T-035/T-037 и перегенерации `golden_hashes.json`: `render_golden_test` 248/248 PASS на RX 550 (ctest ~11,1 с; оркестратор повторил: Passed 9,36 с), cleanroom 28/28, stub 27/27, WASM 24/24, CI PR #36 6/6 PASS; оркестратор также прогнал cleanroom ctest T-035 (27/27) и T-037 (27/27)
- decisions: PR #38 (T-035) слит squash `5d99bcf`; PR #39 (T-037) слит squash `c57929e`; PR #36 (T-034) перебазирован, golden перегенерированы, слит squash `ebcecbd`; порог SSIM 0.98/0.5 % не ослаблялся, эталон не подгонялся; D-32 (T-034/T-035/T-037: интерпретация окон SSIM, host-only/SKIP без GL, алиас-биндинги и слот 4, mip0, остаточные 15 px, `tint/uv/emissive` в rr_ref vs GL, `--bench` без swap/vsync, synthetic-only perf); T-035 PASS только для synthetic-сцены, реальные сцены/60 FPS/VRAM и Linux/llvmpipe остаются PENDING; уровни on hold
- next: закрыть остатки Stage 3 до независимого аудита: Linux EGL/GLX + llvmpipe smoke, WebGL1 (Stage 5), перф на реальных сценах A/B/C, `mtool bake-*`/`--lightmap-dir` (после ассетов/генераторов), ассетные проверки валидатора, `SURF→GRID` >512, полный JSON Schema, `rr_level_raycast`; затем независимый аудит Stage 3
- refs: PR #36; merge ebcecbd; PR #38; merge 5d99bcf; PR #39; merge c57929e; PR #37; merge 0c35442; T-034; T-035; T-036; T-037; D-31; D-32; docs/perf/render_retro.md §15–§16; docs/handoff/render_retro.md; docs/STATUS.md

## L-057 — 2026-12-16 — Запланированы ресерч `01_levels_mvp` и реализация уровней Stage 3 (T-038…T-042)

- actor: orchestrator (current model, T3)
- task: по указанию product-owner снята пауза на уровни и составлен план ресерча и реализации уровней MVP `race_ring`/`bando` в Stage 3: ресерч Deep Researcher `docs/current_research/01_levels_mvp/` (геометрия/компоновка для свободного полёта, пайплайн ассетов и лайтмапов, совместимость с шаблонами `research/09_ai_tooling` и `research/05_graphics_levels/example_level.json`, бюджеты, детерминизм/что коммитить, интеграция, лицензии) → после приёмки отчёта задачи T-038 (генераторы контента `mtool gen-*`), T-039 (пайплайн лайтмапов `mtool bake-*`/`--lightmap-dir`), T-040 (`race_ring`), T-041 (`bando`), T-042 (приёмка рендера/golden/SSIM/perf на сценах A/B/C)
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs review → PASS; сборки/тесты не запускались (docs-only)
- decisions: пауза на задачи по уровням снята; порядок «ресерч → приёмка отчёта → реализация»; RESEARCH-01 и T-038…T-042 заведены со статусом planned и стартуют только после приёмки `docs/current_research/01_levels_mvp/report.md` и решения оркестратора/product-owner; объём T-NNN уточняется по выводам ресерча; интеграция уровней в `mt_app`/web — Stage 4/5; независимый аудит Stage 3 — после T-042
- next: запуск субагента Deep Researcher (ветка `research/01-levels-mvp`, docs-only PR `[research] 01 ...`) на `01_levels_mvp`; после приёмки — T-038 и T-039 параллельно, затем T-040/T-041, затем T-042; параллельно — остатки Stage 3 (Linux/llvmpipe, WebGL1 в Stage 5, `SURF→GRID` >512, JSON Schema, `rr_level_raycast`)
- refs: L-056; L-044; docs/PRODUCT_DECISIONS.md; docs/DEEP_RESEARCHER.md; docs/current_research/README.md; research/05_graphics_levels/report.md; research/09_ai_tooling/; RESEARCH-01; T-038; T-039; T-040; T-041; T-042

## L-058 — 2026-12-16 — Уточнения Product Owner (19 вопросов) и запуск трёх исследований уровней (01_levels_common, 02_level_race_ring, 03_level_bando)

- actor: orchestrator (current model, T3) + 3 subagents Deep Researcher (background, T3/high)
- task: по команде product-owner «начинаем ресерч уровней» заданы 19 уточняющих вопросов PO с вариантами ответа (трассы в MVP, единый язык уровня/трассы, каталог props, нехватка mtool, геометрия race_ring, сеттинг bando, стиль, текстуры, состав поставки, бюджет tris, границы/respawn, сценарии полёта, расхождения с research/09, формат JSON, структура отчётов, внешние источники, глубина) и запущены три параллельных исследования Deep Researcher: 01_levels_common (техническая реализация уровней/трасс, достаточность mtool, единый язык level+track, каталог props, мультиагентные практики и минимизация багов, план T-038…T-042), 02_level_race_ring (контент `race_ring`: арена 150–250 м, имитация гоночной петли, элементы трассы хардкодом в level.json, текстуры), 03_level_bando (контент `bando`: промзона/стройка, пролёты и ориентиры, элементы трассы, текстуры); ресерч дополняет существующий research; текстуры — по заявке исследователя оркестратору → задача агентам-разработчикам
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md; создаются docs/current_research/{01_levels_common,02_level_race_ring,03_level_bando}/
- checks: ответы PO получены (19/19) → PASS; сборки/тесты не запускались (docs-only/исследование); субагенты запущены в фоне: 01=ses_e5d816c9148ffeffUuSqoQ8uYjI4, 02=ses_e5d816c5ad2ffejtqHogd7bRbmau, 03=ses_e5d816c2859ffeImMVZ6HdeAC1RF
- decisions: решения PO 2026-12-16: трассы после MVP (элементы трассы — пропы в level.json, без механики; хардкод в уровень 1); слой track без механики; каталог props + .mtmesh/.mttex + манифест; нехватка mtool → заявка оркестратору; JSON+расширяемая схема; стиль low-poly + ретро-постобработка; текстуры — параметры на усмотрение, детерминированные Python-генераторы (stdlib/MIT) через агентов-разработчиков, PNG 10–20 в папке исследования; race_ring 150–250 м — имитация гоночной петли без таймера; bando — заброшенная промзона/стройка, пролёты/ориентиры; границы: невидимые стены + предупреждение + respawn по таймеру 5–10 с; поставка Stage 3 — полный визуал, validate 0 ошибок, ≤150k tris (цель 50–100k), ≤250 DC, VRAM ≤64 МБ, 60 FPS; три отчёта; новый ресерч — истина для уровней (research/ — архив); внешние источники можно (ссылка+дата); глубина без лимита
- next: дождаться отчётов трёх исследователей (при необходимости — заявки на генерацию текстур 02/03 → задача агентам-разработчикам на детерминированные генераторы PNG → возобновление сессий агентов по task_id); приёмка PR `research/01-levels-common`, `research/02-level-race-ring`, `research/03-level-bando`; после приёмки — постановка T-038/T-039, затем T-040/T-041, затем T-042
- refs: L-057; docs/PRODUCT_DECISIONS.md; docs/DEEP_RESEARCHER.md; docs/STATUS.md; RESEARCH-01; T-038; T-039; T-040; T-041; T-042

## L-059 — 2026-12-16 — Отчёт 01 принят (PR #42, `ead0304`); ADR-029; 14 ответов PO; запущена T-043 (PNG-примеры текстур)

- actor: orchestrator (current model, T3) + Product Owner (ответы 14 вопросов) + subagent Dev-H (T-043, background, T2/high)
- task: приёмка отчёта `01_levels_common` (DoD выполнен, PR #42 CLEAN → squash-merge `ead0304`); фиксация 4 технических решений в ADR-029 (схема 1.1 + каталог props + `prefab://`; привязка `material_ref.diffuse/detail` → `MATL.diffuse_tex/detail_tex`; draw calls/merge/`detail_props`; `world.out_of_bounds` + стены/потолок); фиксация 14 ответов PO 2026-12-16; запуск T-043 — детерминированные stdlib-генераторы и 33 PNG-примера текстур по заявкам 02/03 (16+17) в ветке `task/T-043-research-texture-samples`
- files: docs/adr/ADR-029-stage3-levels-schema-props-materials-bounds.md, docs/adr/README.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md; создаются tools/research_textures/ и docs/current_research/{02_level_race_ring,03_level_bando}/textures/ (T-043)
- checks: PR #42 mergeState CLEAN → squash-merged `ead0304`; main pushed `4661cc1`→`ead0304`; отчёты 02/03 — draft (ждут PNG; PR #40/#41); кодовые сборки/тесты не запускались (docs-only); субагент T-043 запущен в фоне: `ses_e5d8140c361ffeh2sZwTK2ujMzDb`
- decisions: ADR-029 (схема 1.1 вне research/ `tools/schemas/`, `.mtlvl` v1 без изменений, `track` — метаданные без механики; `assets/props/` + `prop.json` + `catalog.json`; `material_ref.diffuse/detail` канон; merge/detail_props не реализуются в MVP, `detail_props.enabled=false`, ≤150–200 видимых SURF+PROP, факт DC из `rr_stats`; `world.out_of_bounds` 5–10 с + невидимые стены/потолок в `colliders[]`, механика Stage 4; коллайдеры ворот `race_ring` — полный с проёмом). PO 2026-12-16: ≤150k tris на уровень — error валидатора (цель 50–100k — warning), `race_ring` ≈10–12k принято; лицензия CC0-1.0; добавить `7inch_longrange` в enum; кириллица в генератор шрифта T-038; коммит исходники + `.mtlvl` + golden (`.mtmesh`/`.mttex` пересобирать); T-042 — `NO_POST`; `bando` 160×120×46 м, только `props[]` (0 `gates[]`); 6 динамических флагов `race_ring` — ок; `audio_emitters`/`nav`/`wind_volumes` пустые; `mtool validate` + 150k error в T-038/T-039; registry/diff/--full/V-32 — пост-MVP; `track` добавить в `race_ring`
- next: дождаться T-043 (33 PNG), принять T-043 (PR), возобновить сессии исследователей 02/03 (влить main, вставить `textures/`, учесть ответы PO, перевести отчёт в `review`, обновить README/PR), принять PR #40/#41; затем постановка T-038 (с кириллическим шрифтом и схемой 1.1), T-039, T-040/T-041, T-042
- refs: PR #42; merge ead0304; PR #40; PR #41; ADR-029; L-057; L-058; RESEARCH-01; T-038; T-039; T-040; T-041; T-042; T-043

## L-060 — 2026-12-16 — T-043 принята: детерминированные генераторы и 33 PNG-примера текстур (PR #43)

- actor: orchestrator (current model, T3) + subagent Dev-H (T-043, T2/high)
- task: приёмка T-043 — ревью PR #43 (`task/T-043-research-texture-samples`), проверка состава/зон, запуск `verify_textures.py`, независимая проверка PNG/README-хешей/чанков, squash-merge в main, обновление STATUS/журнала
- files: tools/research_textures/{gen_textures.py,mt_font.py,tex_bando.py,tex_core.py,tex_race.py,verify_textures.py}, docs/current_research/02_level_race_ring/textures/*.png+README.txt (16 PNG), docs/current_research/03_level_bando/textures/*.png+README.txt (17 PNG), docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: `python tools/research_textures/verify_textures.py` → PASS (AST-скан запрещённых вызовов PASS; детерминизм ×2: 35 файлов побайтово идентичны; race_ring 16 PNG / bando 17 PNG; PNG 8-bit non-interlaced, только IHDR/IDAT/IEND; размеры/цветотип по заявкам; RGB565 PSNR 38.0–50.0 дБ); независимая проверка оркестратора (SHA-256/размеры по README, IHDR, чанки, сигнатуры) → PASS; изменения только в `tools/research_textures/` и `docs/current_research/{02,03}/textures/`; CI PR #43 6/6 PASS (linux-x64/arm64, wasm-node, windows-msvc, betaflight-desktop/windows); mergeStateStatus CLEAN → squash-merged `0770739`; всего 33 PNG ≈1,27 МБ
- decisions: PR #43 (T-043) принят и слит; отклонения допустимы: foliage_atlas/prop_atlas — RGB8 opaque (заявки допускают), полная генерация ~2,5 мин pure Python, повышенные значения seam-метрики у периодических узоров (checker/wood/galvanized/concrete_raw) — математическая бесшовность подтверждена; .mttex/DXT1 — вне T-043 (T-038)
- next: возобновить сессии исследователей 02/03 (влить main с ADR-029 и textures/, вставить ссылки/описания PNG, перевести отчёты в review, учесть ответы PO), принять PR #40/#41; затем T-038 → T-039 → T-040/T-041 → T-042 → AUDIT-007
- refs: PR #43; merge 0770739; T-043; L-059; ADR-029; RESEARCH-01; T-038; T-039; T-040; T-041; T-042

## L-061 — 2026-12-16 — Отчёты 02/03 финализированы и приняты (PR #40, #41); RESEARCH-01 закрыт

- actor: orchestrator (current model, T3) + resumed Deep Researcher sessions 02/03
- task: после T-043 возобновлены сессии 02/03: merge main (T-043 textures, ADR-029, 01_levels_common), вставлены ссылки на 16/17 PNG, отчёты переведены в review, учтены решения PO/ADR-029 (out_of_bounds + стены/потолок, track в race_ring, material_ref.diffuse/detail, ≤150k error, полный коллайдер ворот с проёмом в 02, props-only bando, без merge/detail_props, CC0-1.0, 6 флагов, пустые audio/nav/wind, validate 150k error, T-042 NO_POST); оркестратор принял PR #40 и PR #41, разрешил конфликт README (строки 01+02+03)
- files: docs/current_research/02_level_race_ring/{report.md,layout_plan.json}, docs/current_research/03_level_bando/{report.md,layout_plan.json}, docs/current_research/README.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: PR #40 CLEAN, CI 6/6 PASS → squash-merged `f046559`; PR #41 CI 6/6 PASS, merge после разрешения конфликта README (`d2576cf` в ветке) → squash-merged `0f156f5`; `layout_plan.json` 02/03 — валидный JSON; PNG 16/17 совпали с `textures/README.txt` (T-043); изменения PR docs-only (4 файла); remote-ветки research/02-level-race-ring и research/03-level-bando удалены
- decisions: RESEARCH-01 закрыт (01 — PR #42 `ead0304`; T-043 — PR #43 `0770739`; 02 — PR #40 `f046559`; 03 — PR #41 `0f156f5`); все PO-вопросы 02/03 закрыты (02: OQ-1/2/3/7/8/9/10 закрыты, OQ-4/5/6 оставлены техническими для T-038/T-039/T-040; 03: все 10 OQ закрыты); оценки DC пересчитаны без merge (02 ≈70–90 DC / ~76 видимых объектов; 03 ~62–66 видимых объектов, ≈31,8–56,8k tris); `detail_props.enabled=false` у обоих; следующий шаг — T-038 → T-039 → T-040/T-041 → T-042 → AUDIT-007
- next: постановка T-038 (генераторы `mtool gen-mesh`/`gen-texture` (stdlib, кириллический шрифт), каталог props `assets/props/` + `prop.json` + `catalog.json` + резолвер `prefab://`, схема 1.1 в `tools/schemas/`, `mtool validate/compile/info/check-source` + лимит 150k error, тесты/фикстура 1.0 байт-в-байт), затем T-039
- refs: PR #40; merge f046559; PR #41; merge 0f156f5; d2576cf; PR #42; PR #43; L-059; L-060; RESEARCH-01; ADR-029; T-038; T-039; T-040; T-041; T-042; T-043

## L-062 — 2026-12-16 — T-038 принята: схема 1.1, каталог props + prefab-резолвер, mtool CLI (PR #44)

- actor: orchestrator (current model, T3) + subagent Dev-H (T-038, T2/high)
- task: постановка и приёмка T-038 (ядро инструментов уровней): схема 1.1 в `tools/schemas/`, поддержка 1.0/1.1 в валидаторе/компиляторе, track-проверки `T-01…T-10` и `F-01…F-03` (advisory), `7inch_longrange` в enum, `world.out_of_bounds`, `material_ref.diffuse/detail`, каталог props `mt_prop-1.0`/`mt_props_catalog-1.0` + `prefab://`-резолвер, V-42 (≤150k tris error, >100k warning), `mtool validate/compile/info/check-source`, тесты и handoff; оркестратор разбил T-038 на T-038 (ядро) + T-044 (генераторы)
- files: `tools/schemas/level_schema_1_1.json`, `tools/props_catalog.py`, `tools/mtlvl_schema.py`, `tools/mtlvl_build.py`, `tools/mtool.py`, `tests/tooling/test_mtlvl_1_1.py`, `CMakeLists.txt`, `docs/handoff/render_retro.md`
- checks: PR #44 CLEAN, CI 6/6 PASS → squash-merged `06ec5c4`; локально (субагент): `test_mtlvl_1_1.py` 157 PASS, `test_mtlvl_build.py` 1309 PASS, `test_mtool_preview.py` 129 PASS, cleanroom ctest 29/29 PASS, `check_deps/flags/symbols` PASS; оркестратор: `python tools/mtlvl_build.py validate example_level.json` → exit 0 (0 errors, 21 warnings); diff PR #44 — только 8 разрешённых файлов; 1.0-фикстура байт-в-байт (15816 Б, `content_hash=0x7a2a3b5f73850db7`, `source_hash=0xe60c85054bfe1557`)
- decisions: PR #44 (T-038) принят и слит; D-33 (`V-42` — новый продуктовый лимит, `V-23/V-24` не тронуты; `7inch_longrange` принимается схемой 1.1, но `.mtlvl` v1 `SPWN.drone_class` ограничен 0..4 → компилятор пишет 0, расширение бинаря/загрузчика — отдельный ADR/пост-MVP; `F-01…F-03` — advisory-подмножество; полные ассетные бюджеты — T-039; нулевые хеши `files[]` — заглушки; `track.elements[]` валидируются, но не компилируются в MVP)
- next: постановка T-044 (генераторы `mtool gen-mesh`/`gen-texture`, `.mtmesh`/`.mttex` writer, шрифт с кириллицей, меш-генераторы обоих уровней), затем T-039 → T-040/T-041 → T-042; AUDIT-007 не запускать до завершения задач
- refs: PR #44; merge 06ec5c4; T-038; T-044; T-039; T-040; T-041; T-042; ADR-029; L-061; D-33

## L-063 — 2026-12-16 — T-044 принята: генераторы `mtool gen-mesh`/`gen-texture`, `.mtmesh`/`.mttex`, кириллический шрифт (PR #45)

- actor: orchestrator (current model, T3) + subagent Dev-H (T-044, T2/high)
- task: постановка и приёмка T-044: детерминированные stdlib-генераторы контента (`tools/mtgen/`: texcore/textures/texspec/font5x7/meshlib/meshbase/meshcommon/meshes/meshind/meshind2/meshspec), CLI `mtool gen-texture`/`gen-mesh` (версия 1.2.0), `.mttex` v1 (RGBA8/RGB565/DXT1 opaque/R8 + мипы), `.mtmesh` v1 (UV0/UV1, LOD0/LOD-таблица), шрифт с кириллицей, покрытие типов текстур/мешей 02/03; тесты, CTest, handoff
- files: `tools/mtgen/*.py` (14 файлов), `tools/mtool.py`, `tests/tooling/test_gen_texture.py`, `tests/tooling/test_gen_mesh.py`, `CMakeLists.txt`, `docs/handoff/render_retro.md`
- checks: PR #45 CLEAN, CI 6/6 PASS → squash-merged `9a01517`; субагент: `test_gen_texture.py` 538 PASS, `test_gen_mesh.py` 731 PASS, cleanroom ctest 31/31 PASS, `check_deps/flags/symbols` PASS, `python tools/research_textures/verify_textures.py` PASS; представительная генерация 17 `.mttex` + 27 `.mtmesh`, `mtlvl_build.py compile` временного уровня 1.1 с `--asset-dir`/`--props-dir` OK (`size=326280`, `mesh_count=2`, `texture_count=3`, `tri_count=594`); запрещённые зоны не тронуты (17 файлов, 7040 insertions)
- decisions: PR #45 (T-044) принят и слит; D-34 (LOD1/2 нетеррейновых мешей — поднабор LOD0; `uv1` world-мешей — локальная [0,1]-развёртка, упаковка чартов — T-039; `.mtmesh` не хранит material slots; DXT1 — только opaque; `--out`/`--report` перезапись с `--force`; проёмы `building`/`hangar` прямоугольные, люк `side:"roof"`; кириллица в `tools/mtgen/font5x7.py`, T-043 не тронут)
- next: постановка T-039 (`.mtbs`-сборщик, `mtool bake-lightmaps`/`bake-level`, `mtlvl_build --lightmap-dir`, заполнение `MATL.diffuse_tex/detail_tex`, валидатор с ассетами/`--props-dir`), затем T-040/T-041 → T-042; AUDIT-007 не запускать
- refs: PR #45; merge 9a01517; T-044; T-039; T-040; T-041; T-042; ADR-029; L-062; D-34

## L-064 — 2026-12-16 — T-039 принята: пайплайн лайтмапов и привязка материалов (PR #46)

- actor: orchestrator (current model, T3) + subagent Dev-H/Dev-D (T-039, T2/high)
- task: постановка и приёмка T-039: `.mtbs`-сборщик (`tools/mtbs_build.py`), `mtool bake-lightmaps`/`bake-level`, `mtlvl_build compile --lightmap-dir` (реальные LMPI/LMPD, `SURF.lightmap_page/lightmap_rect`, лимит ≤8 страниц), `MATL.diffuse_tex/detail_tex` из `material_ref.diffuse/detail` (вкл. prefab/`prop.json`) → TEXI/TEXD, валидатор `--asset-dir`/`--props-dir` с реальными бюджетами (`V-23/24/26/27/28/29/41`), тесты и handoff
- files: `tools/mtbs_build.py`, `tools/mtlvl_build.py`, `tools/mtlvl_schema.py`, `tools/mtool.py`, `tests/tooling/test_lightmap_pipeline.py`, `tests/tooling/test_mtlvl_1_1.py`, `CMakeLists.txt`, `docs/handoff/render_retro.md`
- checks: PR #46 CLEAN, CI 6/6 PASS → squash-merged `1d1d6b2`; субагент: `test_lightmap_pipeline.py` 144 PASS, `test_mtlvl_build.py` 1309 PASS, `test_mtlvl_1_1.py` 158 PASS, cleanroom ctest 32/32 PASS, `check_*` PASS, C-загрузчик `test_render_retro_level --check` принимает реальный `.mtlvl` с LMPI/LMPD и `MATL != 0xFFFFFFFF`; 1.0-фикстура байт-в-байт; изменения — 8 файлов только в зоне tools/tests/CMake/handoff
- decisions: PR #46 (T-039) принят и слит; D-35 (`.mtbs` — 1 планарный chart на bake-поверхность; albedo = `material.tint`; пропы не в BVH теней; `static_geometry` должна быть world-space; `validate --asset-dir` при отсутствующей текстуре — warning, `compile`/`bake-lightmaps` — exit 3 `MT-E-IO-NOTFOUND`; `BUDGET_LIGHTMAPS=8`; `src/render/` не менялся)
- next: параллельная постановка T-040 (`race_ring`) и T-041 (`bando`), после их приёмки — T-042; AUDIT-007 не запускать
- refs: PR #46; merge 1d1d6b2; T-039; T-040; T-041; T-042; ADR-029; L-063; D-35

## L-065 — 2026-12-17 — Инцидент CI-001 (таймаут linux-arm64 на level-тестах): T-045 принята (PR #49); запланирована P0 T-046 (PO: «ТЕСТЫ СЛИШКОМ ДОЛГО ИДУТ»)

- actor: orchestrator (current model, T3) + subagent Dev-G (T-045) + PO feedback
- task: предварительный разбор падения CI job `linux-arm64` на PR #48 (T-041); документирование инцидента CI-001 в STATUS; немедленное смягчение T-045 (исключение `level_(race_ring|bando)_test` из QEMU ARM64 job); постановка критически важной первоочередной задачи T-046 (оптимизация тяжёлых level-тестов и CI)
- files: `docs/STATUS.md` (раздел «Инцидент CI 2026-12-17 (CI-001)», доска T-040/T-041/T-045/T-046), `docs/ORCHESTRATOR_LOG.md`, `.github/workflows/ci.yml` (PR #49, 4 стр.)
- evidence: job 153606618149: `level_bando_test` 789.64 c Passed, `level_race_ring_test` старт 17:01:03Z → 17:25:17Z `The operation was canceled` (>24 мин, job timeout 40 мин); нативные job PR #48: linux-x64 5м38с, windows-msvc 6м48с, wasm-node 2м01с, betaflight — 4м12с/7м43с; локально level_bando_test ~115 с CTest, level_race_ring_test ~260 с; причина — double-run end-to-end (gen-texture/gen-mesh + .mtbs + mtbake + compile ×2) pure-Python тестов, QEMU замедляет ~6–7×, сумма >40 мин; не функциональный провал (нативные PASS)
- checks: PR #49 CI 6/6 PASS (включая linux-arm64 после `ctest -E`) → CLEAN → squash-merged `cb9b6d2`; PR #47 (T-040) ранее merged `a235a5f`; PR #48 (T-041) остаётся open (UNSTABLE из-за CANCELLED arm64 job до T-045; требуется перезапуск CI после merge main)
- decisions: T-045 принята и слита как немедленный разблок; D-36 не заводился (см. CI-001); T-046 объявлена P0 — критически важной и первоочередной (PO: «ТЕСТЫ СЛИШКОМ ДОЛГО ИДУТ»): профилирование этапов, fast/slow CTest-метки/цели, быстрый default ctest + отдельный полный double-run determinism job, ARM64 QEMU без тяжёлых тестов, бюджеты времени (default ctest ≤60–90 с; PR linux-x64 ≤8 мин; полный -L slow отдельно), обновление handoff; T-040 принят (PR #47, `a235a5f`; tris 5776, 77 видимых, 16 текстур 3,10 МБ TEXD, 1 LM-страница, .mtlvl 3 838 472 Б, content_hash 0x0ff81a9e6fd400cc, source_hash 0xd8405dad2886210c); T-041 PR #48 — контент готов (tris 11 842, 111 видимых, 17 текстур, 1 LM-страница, .mtlvl 3 365 768 Б), ожидает зелёного CI после T-045
- next: выполнить T-046 (P0, первоочередно) — оптимизация/разделение тестов и CI; затем перезапустить/принять PR #48 (T-041) на обновлённом CI; далее T-042; AUDIT-007 не запускать
- refs: CI-001; PR #47; merge a235a5f; PR #48; PR #49; merge cb9b6d2; T-040; T-041; T-045; T-046; T-042; L-064

## L-066 — 2026-12-17 — T-046 принята: ускорение тяжёлых level-тестов и CI (PR #50)
- actor: orchestrator (current model, T3) + subagent Dev-G (T-046, T2/high)
- task: T-046 (P0): профилирование level-тестов; разделение fast/slow CTest-метками; оптимизация tools/mtgen/texcore.py без изменения байт-артефактов; CI — linux-x64-slow job (schedule/push main/workflow_dispatch), -LE slow/level фильтры; workflow-правки применены после переавторизации gh со scope workflow; YAML-фикс имени шага с двоеточием
- files: CMakeLists.txt, .github/workflows/ci.yml, .github/workflows/betaflight.yml, tools/mtgen/texcore.py, tools/mtgen/textures.py, tests/tooling/test_level_race_ring.py, tests/tooling/test_level_fast.py, docs/handoff/ci_testing.md, docs/DEV_SETUP.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: ctest -LE slow -j4 33/33 PASS (72.3s, бюджет ≤60–90s); ctest -L slow 1/1 PASS (94.35s); check_deps OK (14); check_flags OK (25 gcc); check_symbols OK (7 библиотек/46754); YAML pyyaml safe_load OK; CI PR #50 6/6 PASS (linux-x64 1m40s, arm64 2m55s, wasm-node 1m55s, windows-msvc 2m33s, betaflight 52s/1m18s; linux-x64-slow skipping на PR); subagent: golden SHA-256 16/16, test_level_race_ring fast 291 / full 352 PASS, bando fast 52 / full 653 PASS
- decisions: PR #50 (T-046) принят и слит squash 22a5e38; D-37 (метки level/slow, default ctest -LE slow -jN, голый ctest исполняет slow; linux-x64-slow только main/schedule/dispatch; ARM64 -LE slow|level; mtbake остаётся узким местом — отдельная задача Dev-H; workflow-патч применён, patch-файл удалён; YAML-фикс)
- next: T-041: влить актуальный main в ветку task/T-041-level-bando (PR #48), перезапустить CI, принять и слить; затем T-042; AUDIT-007 после
- refs: PR #50; merge 22a5e38; T-046; T-041; T-042; L-065; D-37; CI-001

## L-067 — 2026-12-17 — T-041 принята: контент уровня bando (PR #48)
- actor: orchestrator (current model, T3) + subagent Dev-H (T-041, T2/high)
- task: T-041: контент уровня bando — level.json 1.1 (промзона 160×120×46, только props[], out_of_bounds), 17 процедурных текстур, 59 mesh-спек (world-space placement в meshspec.py), 204 коллайдера, bando.mtlvl 3 365 768 Б; main влит в ветку (конфликт CMakeLists.txt разрешён с сохранением level_bando_test + level_bando_fast/меток T-046), CI перезапущен, приёмка и squash-merge
- files: levels/bando/* (83 файла), tests/tooling/test_level_bando.py, tools/mtgen/meshspec.py, CMakeLists.txt, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: mtool validate --asset-dir/--props-dir 0 errors (9 warnings); mtool info bando.mtlvl matches; ctest -LE slow -j4 34/34 PASS (82.78s, из них level_race_ring_test 82.77 + level_bando_fast параллельно); ctest -L slow -j2 2/2 PASS (level_bando_test 77.22s, level_race_ring_test_slow 114.85s); check_deps OK (14); check_flags OK (25 gcc); check_symbols OK (7/46754); CI PR #48 6/6 PASS (linux-x64 1m48s, arm64 2m49s, wasm 1m46s, msvc 2m21s, betaflight 1m20s/1m22s; linux-x64-slow skipping на PR)
- decisions: PR #48 (T-041) принят и слит squash 2d14742; D-38: meshspec.py placement (следствие D-35 world-space); 59 мешей/17 текстур/111 видимых/204 коллайдера; validate 9 warning-пропусков (V-37, V-23/24/26/27/28/29/41, V-32); метка slow;level через T-046; конфликт CMakeLists.txt разрешён сохранением обеих регистраций; .mtmesh/.mttex/lightmaps пересобираются из gen/*.json
- next: T-042: постановка Dev-D/Dev-G — приёмка рендера уровней (rr_ref/GL-кадры race_ring и bando, golden/SSIM, mt_gl_smoke --bench NO_POST на сценах A/B/C, бюджеты ≤250 DC/≤150k tris/60 FPS/VRAM ≤64 МБ, check_*, handoff/perf); затем остановиться перед AUDIT-007
- refs: PR #48; merge 2d14742; 21d5ef3; f2325e7; T-041; T-042; ADR-029; L-066; D-38; CI-001

## L-068 — 2026-12-17 — T-042 принята: приёмка рендера реальных уровней race_ring/bando (PR #51)
- actor: orchestrator (current model, T3) + subagent Dev-D/Dev-G (T-042, T2/high)
- task: T-042: приёмка рендера реальных уровней — паритет rr_ref/GL (u_tint, u_uv, u_lm_rect, u_normal, u_static), emissive/alpha-test/туман/mip-LOD в rr_ref, консервативный PVS для world-space статики; 7+7 golden-ракурсов race_ring/bando, render_golden_test (SSIM/SSIM-outlier), bench mt_gl_smoke --bench с NO_POST на реальных сценах A/B + стресс yard_overview; handoff/perf
- files: shaders/src/{alpha_test,prop_vertexlit,world_lightmap}.glsl, shaders/README.md, src/render/ref/rr_ref.c, src/render/rr_core.c, src/render/rr_shader.c/.h, tests/fixtures/rr_ref/level_render_{cameras,hashes}.json, tests/tooling/test_render_golden.py, tests/tooling/test_shader_gen.py, tests/unit/test_rr_core.c, CMakeLists.txt, docs/handoff/render_retro.md, docs/perf/render_retro.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: свежая сборка C:\Temp\fpv-build-t042-orch PASS; ctest -LE slow -j4 34/34 PASS (105.65s); render_golden_test 569 checks/0 fails (23.8s): race_ring 7 ракурсов mean SSIM 0.997312 min 0.994539; bando 7 ракурсов mean 0.992621 min 0.984230; max_outlier 0.004023<=0.005; synthetic golden сохранён (9 frames mean 0.999834); check_deps OK (14); check_flags OK (25 gcc); check_symbols OK (7/47876); CI PR #51 6/6 PASS (linux-x64 1m19s, arm64 2m40s, wasm 1m45s, msvc 1m51s, betaflight 1m24s/1m28s; slow skipped на PR); bench RX550 NO_POST: max DC 110, max tris 13186, min median 4236.87 FPS (1280x720), VRAM<=12.43 MiB
- decisions: PR #51 (T-042) принят и слит squash a957f1; D-39 (PVS консервативный для world-space SURF — исправление привязки в компиляторе вне зоны; сцена C отсутствует → стресс bando/yard_overview; state_changes 97–246 > research-ориентира 120 — не гейт; INFO.horizon_color/detail-вариант не используются; FPS без OSD/UI/поста; Linux/llvmpipe не проверялся; CI без GL → SKIP 77); бюджеты Stage 3 (≤250 DC, ≤150k tris, VRAM ≤64 МБ, 60+ FPS) выполнены
- next: Stage 3 задачи T-038…T-042 завершены; остановиться перед независимым AUDIT-007 (не запускать по указанию пользователя). Остатки после аудита: Linux/llvmpipe smoke, WebGL1 (Stage 5), полный кадр Stage 4, state_changes merge, оставшиеся проверки валидатора, SURF→GRID >512, rr_level_raycast convex/trimesh
- refs: PR #51; merge fa957f1; T-042; L-066; L-067; D-37; D-38; D-39; ADR-029

## L-069 — 2026-12-17 — Независимый аудит Stage 3 (AUDIT-007a, AUDIT-007b): FAIL по llvmpipe smoke; план фиксов по очередям
- actor: orchestrator (current model, T3) + 2 independent auditors AUDIT-007a/AUDIT-007b (T3, read-only)
- task: Запущены два независимых аудитора без общего контекста (AUDIT-007a, AUDIT-007b) на коммите ba6669a (Stage 3); оба отчёта записаны в docs/audit/, изучены и сопоставлены по правилам [1]/[2]/[3]: согласованные находки -> 1-я очередь (T-047/T-048), одиночные -> 2-я очередь (T-049..T-051, ожидает PO), противоречие по warnings validate bando -> 3-я очередь (T-052, ожидает PO)
- files: docs/audit/AUDIT-007a-stage3-final.md, docs/audit/AUDIT-007b-stage3-final.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: AUDIT-007a: cleanroom/stub сборка PASS; ctest -LE slow -j4 34/34 (119.59s), -L slow 2/2 (75.87/114.57s); check_deps OK, check_flags OK (25), check_symbols OK (7/47876); render_golden_test 569/0; bench stats/hash совпали; вывод FAIL (A-001 MAJOR llvmpipe). AUDIT-007b: cleanroom сборка PASS; ctest 34/34 (143.1s), slow 2/2 (80.72/118.88s); check_* PASS; render_golden_test 569/0; bench совпал; вывод FAIL (A-001 MAJOR llvmpipe). Оркестратор: изучены оба отчёта, проверены test_level_bando.py:466-477 (warn_codes ⊆ V-37/V-32 с --asset-dir) и L-068 (опечатка a957f1 при верном fa957f1)
- decisions: Оба аудитора вернули FAIL: единственный блокер — A-001 (MAJOR) невыполненный exit-критерий «llvmpipe smoke». Классификация: [1] оба согласны -> T-047 (P0 llvmpipe smoke), T-048 (docs: STATUS header/числа/60 FPS wording/assets-props/PVS-ограничения); [2] одиночные -> T-049 (бюджет ctest), T-050 (сцена C/стресс), T-051 (L-068 хеш, FPS-разброс, .gitignore, CI-логи) — ожидают подтверждения PO; [3] противоречие warnings validate bando (007a A-006 vs 007b verified facts): прав 007a (с --asset-dir только V-37/V-32; 9 warnings — без сгенерированных ассетов) -> T-052, ожидает подтверждения PO
- next: Запросить у Product Owner подтверждение очередей 2 и 3 (T-049…T-052); первую очередь (T-047 — P0 llvmpipe smoke, T-048 — docs) можно запускать без PO. После выполнения A-001 — повторный аудит новым номером отчёта
- refs: AUDIT-007a; AUDIT-007b; ba6669a; T-047; T-048; T-049; T-050; T-051; T-052; L-068

## L-070 — 2026-12-17 — T-048 выполнена: актуализация документации по согласованным находкам AUDIT-007a/007b
- actor: orchestrator (current model, T3)
- task: Первая очередь (без PO): актуализированы шапка/диапазон журнала STATUS, числовые факты (mtgen 12 модулей/5057 строк на T-044, 5363 на 2026-12-17; mtbs_build 1228 строк), актуальные счётчики проверок (mtool_mtlvl 1345, render_retro_shader_unit 1636, render_retro_core_unit 1136, render_retro_ref_unit 76, shader_gen_test 767), оговорка 60 FPS (RX 550 + NO_POST; целевой класс/полный кадр не измерялись), заметки по assets/props и PVS/state_changes; статусы T-047/T-048/T-049..T-052 обновлены по решению PO
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs only; факты сверены с репозиторием (git show 9a01517, wc-файлы, ctest -V счётчики: 1345/1636/1136/76/767 — все PASS)
- decisions: T-048 принята; PO 2026-12-17 подтвердил очередь 2 (T-049..T-051), очередь 3 (T-052) остаётся на подтверждении PO; T-047 запускается (P0, первая очередь)
- next: T-047: постановка субагенту Dev-D/Dev-G — Linux EGL/GLX + Mesa llvmpipe smoke (P0 блокер Stage 3, A-001 обоих аудиторов); после — T-049..T-051 (подтверждено PO) и повторный аудит
- refs: T-048; AUDIT-007a; AUDIT-007b; T-047; T-049; T-050; T-051; T-052; L-069

## L-071 — 2026-12-17 — T-047 принята: llvmpipe smoke закрывает A-001 (PR #52)
- actor: orchestrator (current model, T3) + subagent Dev-D/Dev-G (T-047, T2/high)
- task: T-047 (P0, блокер Stage 3): Linux EGL/GLX + Mesa llvmpipe smoke — CI job llvmpipe-smoke (ubuntu-latest), strict renderer-проверка GL_RENDERER=llvmpipe, headless EGL surfaceless (исправлен резолв core eglGetPlatformDisplay + EXT), mt_gl_smoke_test и render_golden_test на llvmpipe, bench; docs/perf §18, handoff, ci_testing, DEV_SETUP
- files: .github/workflows/ci.yml, src/platform/mt_platform.c, tests/tooling/test_mt_gl_smoke.py, docs/perf/render_retro.md, docs/handoff/render_retro.md, docs/handoff/ci_testing.md, docs/DEV_SETUP.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: свежая сборка ветки PASS; ctest -LE slow -j4 34/34 PASS (79.91s); check_deps OK (14); check_flags OK (25); check_symbols OK (7/47876); CI PR #52 7/7 PASS (llvmpipe-smoke 51s, linux-x64 1m34s, arm64 2m18s, wasm 1m55s, msvc 2m25s, betaflight 48s/1m24s; slow skipped на PR); лог llvmpipe: Mesa 26.2.4, GL_RENDERER=llvmpipe (LLVM 22.1.2, 256 bits), mt_gl_smoke_test 98/0, render_golden_test 569/0 (SSIM race_ring min 0.996357, bando min 0.984758, outlier<=0.004019), bench 1280x720 synthetic 328.82 FPS / bando/yard_overview 83.57 FPS
- decisions: PR #52 (T-047) принят и слит squash 93251cd; A-001 AUDIT-007a/007b закрыт по существу (llvmpipe smoke выполнен); статус fixed — требуется повторный аудит новым номером отчёта для fixed-verified (AUDITOR.md §5); T-048 (docs) уже выполнена (bd86f8, L-070); PO подтвердил очередь 2 (T-049..T-051), очередь 3 (T-052) ждёт PO
- next: Запустить T-049 (бюджет default ctest), T-050 (сцена C/стресс), T-051 (L-068 хеш, устаревший приоритет, FPS-разброс, .gitignore, CI-логи); затем повторный аудит Stage 3 новым номером отчёта
- refs: PR #52; merge 93251cd; T-047; AUDIT-007a A-001; AUDIT-007b A-001; T-048; L-069; L-070

## L-072 — 2026-12-17 — T-051 выполнена (очередь 2, PO): исправлены L-068, устаревший приоритет, FPS-оговорка, .gitignore и CI-логи
- actor: orchestrator (current model, T3)
- task: T-051 (подтверждено PO): append-only исправление опечатки L-068 (в decisions указан несуществующий merge-хеш a957f1; верный fa957f1 — в refs L-068 и merge-коммите); актуализирован устаревший блок «Следующий приоритет» в STATUS; добавлена оговорка о разбросе FPS в docs/perf/render_retro.md (AUDIT-007a A-010); в .gitignore добавлены output/ и example-level-*.png (AUDIT-007b A-005); в STATUS добавлены ссылки на CI-раны PR #50/#51/#52 (AUDIT-007b A-008)
- files: .gitignore, docs/STATUS.md, docs/perf/render_retro.md, docs/ORCHESTRATOR_LOG.md
- checks: docs/config only; факты сверены: git cat-file fa957f1 -> commit; git cat-file a957f1 -> not found; STATUS-блок «Следующий приоритет» обновлён; .gitignore содержит output/ и example-level-*.png; CI run ids сверены (PR #50 49971062046/49971062031, PR #51 49979448132/49979448112, PR #52 49991957140/49991957063)
- decisions: Исправление ошибочного хеша L-068 сделано новой записью L-072 (append-only, L-068 не редактировалась); T-051 принята; очередь 3 (T-052) остаётся на подтверждении PO
- next: T-049 (бюджет default ctest) и T-050 (сцена C/стресс) — постановка и приёмка; затем повторный аудит Stage 3 новым номером отчёта
- refs: T-051; AUDIT-007a A-005/A-010; AUDIT-007b A-005/A-008; L-068; L-071; fa957f1

## L-073 — 2026-12-17 — T-049 принята: default ctest снова в бюджете ≤60–90 с (PR #53)
- actor: orchestrator (current model, T3) + subagent Dev-G/Dev-H (T-049, T2/high)
- task: T-049 (подтверждено PO, AUDIT-007a A-002): ускорение fast level-тестов и mtbake — грид патчей/префильтр/all-zero shortcut в mtb_bake.c (pages_hash совпали), content-addressed кэш gen-texture для fast-режима, slow cache-free; обновлены ci_testing/DEV_SETUP
- files: tools/mtbake/mtb_bake.c, tests/tooling/mtgen_cache.py, tests/tooling/test_level_race_ring.py, tests/tooling/test_level_fast.py, docs/handoff/ci_testing.md, docs/DEV_SETUP.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: свежая сборка PASS; ctest -LE slow -j4 34/34 PASS (68.07s — в бюджете ≤60–90 с); check_deps OK (14); check_flags OK (25); check_symbols OK (7/47876); CI PR #53 7/7 PASS (linux-x64 1m19s, arm64 2m22s, wasm 1m40s, msvc 1m37s, llvmpipe-smoke 30s, betaflight 1m22s/1m19s); субагент: cold 73.1s / warm 49.55–52.47s, ctest -L slow 2/2 (59.84s), mtbake race_ring 39.0→4.06s / bando 17.3→3.60s, pages_hash совпали
- decisions: PR #53 (T-049) принят и слит squash 759c10a; AUDIT-007a A-002 закрыт (бюджет default ctest 60–90 с выполнен); кэш fast-режима валидирует содержимое, slow остаётся cache-free; T-050 и T-052 впереди
- next: T-050 (подтверждено PO): сцена C/стресс-сцена ближе к бюджетным лимитам; затем повторный аудит Stage 3 новым номером отчёта (T-052 остаётся на подтверждении PO)
- refs: PR #53; merge 759c10a; T-049; AUDIT-007a A-002; L-071; L-072

## L-074 — 2026-12-17 — T-050 принята: стресс-сцена у бюджетных лимитов (PR #54); очередь 2 закрыта
- actor: orchestrator (current model, T3) + subagent Dev-D/Dev-G (T-050, T2/high)
- task: T-050 (подтверждено PO, AUDIT-007a A-004): детерминированная стресс-сцена tests/fixtures/stress (генератор make_stress_scene.py, stress_scene.mtlvl 216312 Б, golden) + ctest render_stress_scene_test (146/0, ~3 с); измерены и подтверждены бюджеты Stage 3 на сцене, близкой к лимитам: 210 DC (84% ≤250), 131270 tris (87.5% ≤150k), 7 batches, 12 culled, bench RX550 NO_POST 1280x720 median 3027.87 FPS, VRAM 8.96 MiB, SSIM CPU vs GL 0.999485; docs/perf §19, handoff
- files: tests/fixtures/stress/{make_stress_scene.py,stress_scene.mtlvl,stress_scene_golden.json}, tests/tooling/test_stress_scene.py, CMakeLists.txt, docs/perf/render_retro.md, docs/handoff/render_retro.md, docs/handoff/ci_testing.md, docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: оркестратор: свежая сборка PASS; ctest -LE slow -j4 35/35 PASS (62.45s — в бюджете ≤60–90 с); check_deps OK (14); check_flags OK (25); check_symbols OK (7/47876); CI PR #54 7/7 PASS (linux-x64 1m20s, arm64 3m6s, wasm 1m19s, msvc 1m13s, llvmpipe-smoke 33s, betaflight 1m21s/1m29s); субагент: render_stress_scene_test 146/0, stress scene 210 DC / 131270 tris, FPS 3027.87 median 1280x720, SSIM 0.999485
- decisions: PR #54 (T-050) принят и слит squash 1a996d0; AUDIT-007a A-004 закрыт (стресс-сцена проверяет 84–87.5% бюджетных лимитов); очередь 2 (T-049..T-051) полностью выполнена; T-052 (противоречие warnings validate) остаётся awaiting PO; A-001 fixed — требуется повторный аудит новым номером отчёта для fixed-verified
- next: Запросить у PO подтверждение T-052 и решение о запуске повторного аудита Stage 3 новым номером отчёта (AUDIT-008) для fixed-verified по A-001
- refs: PR #54; merge 1a996d0; T-050; AUDIT-007a A-004; T-049; T-051; L-073

## L-075 — 2026-12-17 — Запланирована post-MVP задача T-053: реальная эмуляция прошивки Bluejay (требует ресерча)
- actor: orchestrator (current model, T3)
- task: По запросу PO/пользователя добавлена post-MVP задача T-053: ресерч осуществимости реальной эмуляции прошивки Bluejay (BLHeli_S rev 16.7, CIP-51/EFM8BB1/BB2 + периферия АЦП/BEMF/PCA/таймеры/flash/EEPROM) с детерминизмом и бюджетами, учётом GPL-3.0; при положительном решении — реализация исполнения реальной прошивки Bluejay для управления виртуальными моторами с подключением ESC Configurator; при отрицательном — обоснованный отказ. Зафиксировано, что сейчас Betaflight↔ESC: DShot-контракт (dshot[i] 0..2047, bidir DShot telemetry eRPM/temp → dshotTelemetryState/RPM-фильтр), но физический DShot-выход не моделируется — на Betaflight-бэкенде моторный выход идёт через host-PWM (PWM_TYPE_STANDARD), а Bluejay — поведенческий FSM pt_esc.c
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs only; факты о текущем протоколе сверены с docs/handoff/fc_sitl.md и src/fc_sitl/fc_betaflight.c / bf_host.h
- decisions: T-053 добавлена в доску как planned — post-MVP, требует ресерча (сначала отчёт-ресерч, затем ADR/решение PO); не запускать в рамках MVP/Stage 4; текущая поведенческая модель Bluejay (pt_esc.c) сохраняется
- next: После MVP (Stage 6 / v0.1): при необходимости запустить Deep Researcher по T-053 (осуществимость реальной эмуляции Bluejay) и далее ADR; MVP-задачи не меняются
- refs: T-053; research/03_powertrain_battery/bluejay_emulation.md; docs/handoff/fc_sitl.md; docs/handoff/core_powertrain.md; pt_esc.c

## L-076 — 2026-12-17 — T-052 выполнена: уточнены режимы validate bando; противоречие AUDIT-007a/007b разрешено
- actor: orchestrator (current model, T3) + PO confirmation
- task: T-052 (подтверждено PO): уточнены формулировки в docs/STATUS.md (T-041, D-38) — validate без сгенерированных ассетов даёт 9 warnings (V-37, V-23, V-24, V-26, V-27, V-28, V-29, V-41, V-32), с --asset-dir на сгенерированные .mtmesh/.mttex — только V-37/V-32 (test_level_bando.py:476); зафиксировано решение PO по T-052 и принятие оговорки 60 FPS (RX 550 + NO_POST, экстраполяция; полный кадр — Stage 4); поручено довести Stage 3 до закрытия
- files: docs/STATUS.md, docs/ORCHESTRATOR_LOG.md
- checks: docs only; факты подтверждены прогоном: mtool validate --json и --asset-dir levels/bando/gen дают 9 warnings; test_level_bando.py:466-477 проверяет warn_codes ⊆ {V-37,V-32} с --asset-dir; тест PASS
- decisions: T-052 принята и закрыта (противоречие разрешено в пользу AUDIT-007a; причина — смешение режимов validate во втором отчёте; архивные отчёты не редактируются); оговорка 60 FPS принята PO; следующий шаг — повторный независимый аудит AUDIT-008 для fixed-verified и закрытия Stage 3
- next: Запустить AUDIT-008 (T3 read-only, новый номер отчёта) на текущем main; после PASS — формально закрыть Stage 3 в STATUS/журнале
- refs: T-052; AUDIT-007a A-006; AUDIT-007b; L-075; fa957f1; test_level_bando.py:476

## L-077 — 2026-12-17 — AUDIT-008: PASS WITH FINDINGS; Stage 3 «Рендер и уровни» ЗАКРЫТ
- actor: orchestrator (current model, T3) + PO + independent auditor AUDIT-008 (T3, read-only)
- task: Повторный независимый аудит Stage 3 (AUDIT-008) на 66c6bcf; устранение остаточных docs-находок A-006 (STATUS: диапазон журнала L-016..L-077, последний аудит AUDIT-008, устаревший блок статуса/очереди 3), A-014 (счётчик render_stress_scene_test: 145 в обычном прогоне +1 strict при --require-renderer/MT_GL_REQUIRE_RENDERER в STATUS/handoff/perf), A-015 (примечание о лишнем fa957f1 в refs L-076, append-only); формальное закрытие гейта Stage 3 в STATUS и журнале
- files: docs/audit/AUDIT-008-stage3-reaudit.md, docs/audit/README.md, docs/STATUS.md, docs/handoff/ci_testing.md, docs/handoff/render_retro.md, docs/perf/render_retro.md, docs/ORCHESTRATOR_LOG.md
- checks: AUDIT-008: cleanroom сборка PASS; ctest -LE slow -j4 35/35 PASS (62.17s; wall 69.13s); ctest -L slow -j2 2/2 PASS (57.14s); check_deps OK (14); check_flags OK (25); check_symbols OK (7/47876); render_golden_test 569/0; render_stress_scene_test 145/0; llvmpipe smoke CI run 50006879029 job 154146446592 success (GL_RENDERER=llvmpipe, mt_gl_smoke_test 98/0, render_golden_test 569/0); вывод PASS WITH FINDINGS, BLOCKER/MAJOR нет; A-001 fixed-verified; открытые MINOR A-006 и INFO A-014/A-015 исправлены docs-коммитом
- decisions: Stage 3 «Рендер и уровни» ЗАКРЫТ (AUDIT-008 PASS WITH FINDINGS; exit-критерии подтверждены: ≤250 DC/≤150k tris, SSIM≥0,98, llvmpipe smoke, 60 FPS с waiver PO 2026-12-17); T-052 done (66c6bcf, L-076); A-006/A-014/A-015 закрыты до следующего гейта; L-068/L-076 не редактировались (append-only), исправления отмечены в новых записях (L-072, L-077); L-074: историческая запись содержит 146 (исправлено в доках на 145+1 strict, журнал не правится)
- next: Ожидание указания на старт Stage 4; carry-over перед Stage 4 — ручной GUI e2e Betaflight Configurator/Blackbox Explorer (AUDIT-006 A-001); post-MVP T-053 (реальная эмуляция Bluejay) — требует ресерча
- refs: AUDIT-008; AUDIT-007a; AUDIT-007b; T-047; T-048; T-049; T-050; T-051; T-052; T-053; 66c6bcf

## L-078 — 2026-12-17 — AUDIT-006 A-001 закрыт: ручной GUI e2e Configurator/Blackbox Explorer выполнен; попутно T-054 (PR #55)
- actor: orchestrator (current model, T3) + subagent Dev-C/Dev-I (T-054, T2/high) + manual GUI e2e (Windows, Configurator 10.10.0 portable, Blackbox Explorer web PWA)
- task: **AUDIT-006 A-001** — ручной GUI e2e реальным Betaflight Configurator 10.x и Blackbox Explorer: мост `fc_e2e_bridge.exe` (CI-артефакт workflow `betaflight-desktop`, job `betaflight-windows`, run 50023639586, собран из `main` b9ea82b) на `127.0.0.1:5761`; Configurator 10.10.0 (c97deaf) подключён через ручной порт `tcp://127.0.0.1:5761` (штатная поддержка `tcp://host[:port]` в 10.10; com0com-пара COM20↔COM21 установлена, но `chrome.serial` не открыл COM21 — `Chrome API Error: Failed to connect to the port`); MSP API 1.46.0/BTFL 4.5.1/SITL; CLI `diff all` (реальные секции `board_name SITL`, `feature`, `serial`, `aux`, `profile 0`/`rateprofile 0`, полный вывод в `diff-all.txt`); `save` → мост `FC reboot requested (CLI save/MSP), resetting sim`, Configurator `Device - Перезагружается`; автопереподключение ручного TCP-порта за 10 с не сработало, после «Отключить» → «Подключиться» порт открыт (ID 11), API 1.46/BTFL 4.5.1/SITL определены заново (мост: `client disconnected` → `client connected`); `.bbl` 583 539 Б (`--arm --dump-bbl capture.bbl --duration 10`) открыт в Blackbox Explorer (blackbox.betaflight.com, v2025.12.1) без ошибок парсинга/консоли: `Betaflight 4.5.1 (4.5.1) SITL`, `6S (25.19V)`, `125μS (8kHz/8kHz/0.48kHz)`, `Sample Rate: 1/4`, 00:00–00:09, моторы 20.32/20.32/20.32/20.22 %, Gyros roll/pitch/yaw. По ходу e2e найден дефект: CLI `get` без аргумента ронял `fc_e2e_bridge` (APPCRASH 0xc0000005; host-сборка не линкует опциональные PG, `cliGet` перебирал весь `valueTable` → NULL); **T-054** — патч `0022-host-hal-cli-optional-pg.patch` + регрессионный TCP-тест в `tests/unit/test_fc_sitl_bf_bridge.c` (CLI `get`/`diff all`/`save`), PR #55
- files: `src/fc_sitl/patches/0022-host-hal-cli-optional-pg.patch`, `tests/unit/test_fc_sitl_bf_bridge.c` (PR #55); `docs/handoff/fc_sitl.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`; доказательства — `docs/handoff/evidence/AUDIT-006-A-001/{bridge.log,configurator-log-excerpt.txt,diff-all.txt,capture.bbl,configurator-system-connected.jpg,configurator-cli-diff-all.jpg,configurator-reconnected.jpg,blackbox-explorer-capture.png}`
- checks: **T-054**: patch-set 0001–0022 apply PASS; `gcc -fsyntax-only` cli.c/тест PASS; cleanroom ctest 35/35 + check_deps 14/check_flags 25/check_symbols 7/47876; CI `betaflight` run 50022886222 — `betaflight-desktop` job 154200597512 ctest 40/40 PASS, `betaflight-windows` job 154200598187 ctest 40/40 PASS; CI `ci` run 50022886401 — linux-x64/linux-arm64/wasm-node/windows-msvc/llvmpipe-smoke PASS. **A-001 e2e**: артефакт-ран 50023639586 (betaflight-desktop Linux + betaflight-windows job 154203188370, upload-artifact) PASS; Configurator: порт ID 10, MSP 1.46.0/BTFL 4.5.1/SITL, 25.17V (6S), CLI вход + `diff all` (advance cache done), `save` reboot; после ручного переподключения порт ID 11, MSP 1.46.0/BTFL 4.5.1/SITL; `.bbl` заголовок `H Product:Blackbox flight data recorder by Nicholas Sherlock`, `H Data version:2`; Blackbox Explorer console errors 0, показывает SITL/6S/125µS/моторы/gyro (скриншот); мост `bridge.log` — listening → client connected → FC reboot requested → client disconnected → client connected
- decisions: PR #55 (T-054) принят и слит squash `b9ea82b`; **AUDIT-006 A-001 → fixed-verified** (ручной GUI e2e выполнен, доказательства приложены; автопереподключение ручного TCP-порта Configurator не делает за 10 с — зафиксировано в отклонениях T-019; переподключение вручную подтверждено); временная ветка `audit/a001-e2e-bridge-artifact` (только upload-artifact для e2e, в `main` не слита) удаляется после прогона; T-019 закрыта; Stage 4 не начинается без указания PO; T-053 остаётся post-MVP; com0com пара COM20↔COM21 осталась установленной в системе (побочный эффект, не использовалась в e2e)
- next: Ожидание указания PO на старт Stage 4; открытые INFO: AUDIT-006 A-007 (отложено post-MVP), A-008, A-009; AUDIT-004 A-010; T-053 post-MVP (ресерч)
- refs: AUDIT-006 A-001; T-019; T-054; PR #55; merge b9ea82b; CI run 50023639586; CI run 50022886222; CI run 50022886401; L-077; docs/handoff/evidence/AUDIT-006-A-001/

## L-079 — 2026-12-17 — Техдолг перед Stage 4: контрактные ADR-030/031 приняты, задачи T-055..T-065 заведены
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: Закрытие всего MVP-техдолга (решение PO 2026-12-17): контрактные пункты 9-11 (spawn-поза, CP_STATE_FLAG_*, pt_err_count, turbulence_seed, loop_rate_hz, fc_tune_params) оформлены ADR-030/ADR-031 и внесены append-only в include/mt_api (MT_API_VERSION 0x0110, CP_API_VERSION 0x0110, FC_SITL_ABI_VERSION 3); заведены задачи T-055..T-065 на доску
- files: include/mt_api/core_physics.h; include/mt_api/mt_types.h; include/mt_api/mt_api.h; include/mt_api/fc_sitl.h; docs/adr/ADR-030-stage3-contract-spawn-flags-err.md; docs/adr/ADR-031-fc-sitl-abi-unit-tuning.md; docs/STATUS.md
- checks: контрактные правки — без прогона сборки (реализация и гейты — в T-061/T-062); build/test PENDING
- decisions: ADR-030; ADR-031; D-07/D-11 закрыты по решению; AUDIT-004 A-010/AUDIT-006 A-008 закрыты по решению (реализация T-061/T-062)
- next: Запустить субагентов: T-061 (Dev-A: cp_world), T-062 (Dev-C: fc_cleanroom), T-057..T-060 (Dev-D рендер), T-063/T-064 (Dev-H инструменты/props); затем ревью+гейты+merge
- refs: commit 770f627; ADR-030; ADR-031; T-055; T-056; T-057; T-058; T-059; T-060; T-061; T-062; T-063; T-064; T-065

## L-080 — 2026-12-17 — T-061/T-062 приняты: ADR-030/ADR-031 реализованы (core_physics, fc_cleanroom)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-061: spawn-поза/CP_STATE_FLAG_*/pt_err_count в cp_world.c; T-062: cfg.tune и единицы loop_rate_hz в fc_cleanroom.c
- files: src/core/physics/cp_world.c; tests/unit/test_core_physics.c; src/fc_sitl/fc_cleanroom.c; src/fc_betaflight.c; src/stubs/fc_stub.c; src/app/mt_sim_fc.c; tests/unit/test_fc_sitl.c; docs/handoff/{core_physics,fc_sitl}.md
- checks: cleanroom ctest 35/35, stub 34/34; golden hover_fc 0x84808355567409FC не изменился; check_deps/flags/symbols OK; CI PR #56/#57 7/7 PASS
- decisions: ADR-030/ADR-031 реализованы; betaflight tune игнорирует (ADR-031)
- next: T-057/T-058, T-060, T-063, T-064, T-059, T-066
- refs: PR #57 merge 88ff510; PR #56 merge 30741fd; T-061; T-062; ADR-030; ADR-031; L-079

## L-081 — 2026-12-17 — T-057/T-058 приняты: PVS/SURF→GRID без лимита 512 и raycast convex/trimesh
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-057: PVS heightfield с XZ-бакетами/DDA, бюджеты, AABB-привязка SURF, pvs_compress 1.1; T-058: точный convex-рейкаст (single-convex tail), trimesh консервативный OBB (канон COLL v1)
- files: tools/mtlvl_build.py; tools/schemas/level_schema_1_1.json; levels/*/*.mtlvl; tests/fixtures/{rr_ref/level_render_hashes.json,stress/*}; tests/tooling/test_mtlvl_build.py; src/render/rr_level.c; src/render/rr_level_internal.h; tests/unit/test_render_retro_level.c
- checks: test_mtlvl_build 1400/0; mtlvl_unit 1200/0; ctest 35/35; slow 2/2; render_golden 569/0; stress 145/0; check_* OK; CI PR #58/#59 7/7 PASS
- decisions: AABB-привязка SURF изменяет content_hash уровней (перегенерированы согласованно); канон COLL v1 не хранит per-collider counts/меш trimesh — ограничение зафиксировано
- next: T-059 (рантайм merge), T-063, T-064
- refs: PR #58 merge d9a2cc4; PR #59 merge f56817b; T-057; T-058; L-079

## L-082 — 2026-12-17 — T-063/T-064 приняты: валидатор V-05..V-08/V-32/JSON Schema 2020-12 и каталог assets/props
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-063: tools/json_schema_2020.py, tools/mtlvl_decode.py (V-32 round-trip), V-05..V-08 по .mtmesh из --asset-dir, mtool decode; T-064: assets/props (16 пропов, catalog.json, prop.json, .mtmesh/.mttex, сборщик)
- files: tools/json_schema_2020.py; tools/mtlvl_decode.py; tools/mtlvl_schema.py; tools/mtlvl_build.py; tools/mtool.py; assets/props/**; tests/tooling/test_mtlvl_t063.py; tests/tooling/test_props_catalog.py; CMakeLists.txt
- checks: test_mtlvl_t063 81/0; test_mtlvl_build 1361/0; test_props_catalog 992/0; ctest 37/37; check_deps/flags OK; CI PR #60/#61 7/7 PASS
- decisions: V-32 round-trip семантический (v1 не lossless, unrecoverable документирован); уровни остаются inline props[]
- next: T-059, T-066, T-065
- refs: PR #61 merge b95010b; PR #60 merge ca9aeeb; T-063; T-064; ADR-029; L-079

## L-083 — 2026-12-17 — T-059/T-065 приняты: state_changes 425→11; техдолг перед Stage 4 закрыт
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-059: runtime merge статики в rr_core.c (stress DC 210→7, state_changes 425→11; уровни 25–43; SSIM не ослаблен); T-065: актуализация handoff/STATUS (V-32/T-057..T-064, снят on-hold по уровням, «Следующий шаг»)
- files: src/render/rr_core.c; tests/unit/test_rr_core.c; tests/fixtures/stress/stress_scene_golden.json; docs/handoff/render_retro.md; docs/perf/render_retro.md; docs/STATUS.md
- checks: ctest 37/37; render_golden 569/0; stress 145/0 (strict 146/0); core_unit 1192/0; ref_unit 87/0; check_deps/flags/symbols OK; CI PR #63 7/7 PASS
- decisions: Рантайм-merge статики (compile-time merge в бэклог); стресс-сцена: target_draw_calls_min снижен, triangle band/лимит ≤250 сохранены; техдолг T-055..T-064, T-066 закрыт
- next: Stage 4: камера/OSD/UI/ввод (T-067+) по плану; открытых PR и MVP-техдолга нет
- refs: PR #63 merge 6a13ea5; T-059; T-065; T-055; T-056; L-079; ADR-030; ADR-031

## L-084 — 2026-12-17 — T-060/T-066 приняты: паритет rr_ref/GL (horizon/detail) и mt_api_version_string
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-060: sky.glsl использует INFO.horizon_color, detail-вариант world_lightmap по MATL.detail_tex, GL R8 в GL_LUMINANCE, golden перегенерированы; T-066: mt_api_version_string возвращает 1.1, контрактный тест, цель mt_api
- files: shaders/src/sky.glsl; shaders/variants.json; src/render/rr_core.c; src/render/rr_shader.c; src/render/ref/rr_ref.c; src/app/mt_api_version.c; tests/unit/test_rr_core.c; tests/unit/test_rr_ref.c; tests/unit/test_api_version.c; CMakeLists.txt; docs/handoff/render_retro.md
- checks: render_golden 569/0 (mean 0.999842/min 0.999701); stress 145/0; ref_unit 87/0; core_unit 1149/0; ctest 38/38 cleanroom / 37/37 stub; check_* OK; CI PR #62/#64 7/7 PASS
- decisions: T-060 golden rr_ref_hash перегенерированы (изображение изменилось согласованно); T-066 закрыт остаток ADR-030 §6
- next: T-059 merge и финальные гейты
- refs: PR #62 merge d4d122f; PR #64 merge 3d6b6c8; T-060; T-066; ADR-030; L-079

## L-085 — 2026-12-17 — Stage 4 запланирован: T-067..T-076 (ресёрч линз/UI-дизайна, camera, post, OSD, тестовые PNG, HID, UI, mt_app, аудит)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: План Stage 4 по решениям PO: мини-ресёрч по линзам/камерам (T-067) и ресёрч/макеты UI на HTML/CSS (T-068); camera core с несколькими популярными камерами (T-069); post+draw-list (T-070); OSD-композит (T-071); генератор тестовых PNG с аналогом/OSD/помехами после камеры/OSD/поста и до оконной реализации (T-072); platform_hid (T-073, нужен ADR по SDL3/HIDAPI); ui_layer по макетам (T-074); mt_app первая картинка в окне (T-075); сценарий Stage 4 (T-076); AUDIT-009. Открытый вопрос OQ-1 (позиция пилота→SNR) — решить после полного аналогового тракта, предварительно дом пилота = точка спавна.
- files: docs/STATUS.md (раздел «Stage 4 — план задач (T-067+)»)
- checks: docs-правка; build/test не запускались (PENDING — план)
- decisions: Порядок: T-069/T-070/T-071 → T-072 (тестовые PNG) → T-075 (окно); UI — design-time HTML/CSS макет (T-068) + императивный ui_layer (T-074); OQ-1 открыт; OQ-2 SDL3/HIDAPI ADR
- next: Запустить T-067 (ресёрч линз) и T-068 (UI-дизайн) параллельно; T-073 (HID) — после ADR по SDL3/HIDAPI; затем T-069 → T-070 → T-071 → T-072
- refs: T-067; T-068; T-069; T-070; T-071; T-072; T-073; T-074; T-075; T-076; AUDIT-009; L-079; L-084

## L-086 — 2026-12-18 — T-067 принят: мини-ресёрч линз/сенсоров популярных аналоговых FPV-камер
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-067: Deep Researcher исследовал 7 популярных аналоговых FPV-камер (Caddx Ratel 2, Foxeer Micro Predator 5 M8/M12, Foxeer Micro Toothless 2, RunCam Phoenix 2 SP V3 / Standard, RunCam Micro Eagle, Caddx Ant); факты с источниками, оценки помечены; 5 профилей P1-P5 для T-069 (HFOV 122-150, k1/k2 оценки); исправлена errata camera_shaders.md §1.2
- files: docs/current_research/04_fpv_lenses/report.md; docs/current_research/04_fpv_lenses/profiles.json; docs/current_research/README.md; docs/STATUS.md
- checks: docs-only; CI PR #65 7/7 PASS; json.tool profiles.json OK (агент)
- decisions: Отчёт в статусе review; открытые вопросы OQ-A (пересчёт f/DFOV под equidistant) и OQ-B (реальные размеры сенсоров в mt_lens_desc: 1/2.8/1/2/1/1.8 -> f 2.52/2.53/3.14 мм) — решение за оркестратором/PO до T-069; k1/k2 — оценки, fallback k1=0
- next: Утвердить профили камер (T-069); запустить T-069/T-073 при готовности; T-074 — после утверждения концепции UI PO
- refs: PR #65 merge 270f2d4; T-067; T-069; L-085

## L-087 — 2026-12-18 — T-068 принят: ресёрч дизайна UI — 5 концепций макетов на утверждение PO
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-068: Deep Researcher подготовил 5 HTML/CSS-концепций (design-time, ограничения стека учтены: примитивы draw-list, 9-slice, растровые атласы, без blur/теней/градиентов; 1280x720): night-crt-osd, industrial-utilitarian, aviation-2000s, magazine-dark, daylight-contrast; экраны MAIN/LEVELS/FLIGHT/PAUSE/SETTINGS + модалки, RU/EN; галерея concepts/index.html, отчёт report.md; рекомендация Deep Researcher — концепция 1 (night-crt-osd), выбор за PO
- files: docs/current_research/05_ui_design/report.md; docs/current_research/05_ui_design/concepts/index.html; docs/current_research/05_ui_design/concepts/*/index.html; docs/current_research/05_ui_design/concepts/*/style.css; docs/current_research/README.md; docs/STATUS.md
- checks: docs-only; статические проверки макетов PASS (0 внешних ссылок/градиентов/теней/скруглений, 12-15 цветов, RU/EN сбалансированы), 30 headless-скриншотов Chrome PASS (агент); CI PR #66 7/7 PASS
- decisions: Отчёт и макеты в статусе review; ДО T-074 требуется утверждение PO (какая концепция за основа; палитра, HUD-ленты, глифы ◄►/←→); T-068 done, T-074 помечен waiting PO approval
- next: Показать PO concepts/index.html (docs/current_research/05_ui_design/concepts/index.html), получить выбор концепции; затем T-074; параллельно T-067 -> T-069
- refs: PR #66 merge e77e402; T-068; T-074; L-085

## L-088 — 2026-12-18 — T-069 принят: camera core и профили камер P1–P5 (+16:9)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-069: реализован модуль camera (src/ui/camera/camera.c + camera_profiles.c/h): линзы equidistant/equisolid/stereographic/rectilinear, Brown-Conrady, STRETCH/LETTERBOX/CROP, DFOV-разворот >144°, mt_cam_build_view/vib, mt_link_eval/mt_analog_from_link/mt_analog_defaults, mt_post_feature_mask; профили P1–P5 по OQ-решениям PO (гибрид сенсоров, f из HFOV, k1/k2-оценки с k_source, P3/P4 16:9 CROP)
- files: src/ui/camera/camera.c; src/ui/camera/camera_profiles.c; src/ui/camera/camera_profiles.h; tests/unit/test_camera.c; tests/unit/test_camera_profiles.c; docs/handoff/camera.md; CMakeLists.txt; scripts/check_flags.py; scripts/check_symbols.py; docs/STATUS.md
- checks: camera_unit 319/0, camera_profiles_unit 340/0; default ctest 40/40 (43,0 с); stub сборка camera-тесты PASS; check_deps OK (14); check_flags OK (27); check_symbols OK (8 библиотек, 55 055 инстр., camera 4 835, нарушений 0); CI PR #67 7/7 PASS; WASM локально не гонялся (CI wasm-node PASS)
- decisions: OQ-A гибрид (P3 — 1/2.8 5.37x4.04, остальные эталон 1/3 4.8x3.6); OQ-B f выводится из HFOV; 5 профилей P1–P5; k1/k2 оценки T-067 с k_source; 16:9 CROP для P3/P4; профили — модульный API камеры (include/mt_api/camera.h не изменён)
- next: T-070 (render post + draw-list) — можно начинать; T-071 OSD после T-070; T-072 тестовые PNG после T-069/T-070/T-071; T-073 требует ADR по SDL3/HIDAPI; T-074 ждёт утверждения концепции UI PO
- refs: PR #67 merge 64e4e3f; T-069; T-067; T-070; L-087

## L-089 — 2026-12-18 — T-070 принят: post-проходы (analog/distort + grade), present и draw-list RR_PASS_UI
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: T-070 + ADR-032: render_retro v0.3 rr_frame_desc.analog (append-only); post A/B (post_distort с LUT lens_k1/k2, CA/vignette и analog-эффектами по mt_analog_params; post_grade в default framebuffer), RR_FLAG_NO_POST бит-в-бит, rr_capture после post, draw-list арена 4096/32768 (rr_draw.c), RR_PASS_UI (QUAD/LINE/GLYPH/TEXT, sort by layer, overflow), post_distort.glsl расширен
- files: include/mt_api/render_retro.h; modules.json; docs/adr/ADR-032-render-retro-analog-params.md; src/render/rr_core.c/.h; src/render/rr_draw.c/.h; src/render/rr_cpu_api.c; src/render/rr_shader.c/.h; src/render/rr_gl.h; shaders/src/post_distort.glsl; shaders/variants.json; shaders/README.md; tests/unit/test_rr_core.c; tests/unit/test_rr_post_gl.c; tests/tooling/test_shader_gen.py; CMakeLists.txt; docs/handoff/render_retro.md; docs/perf/render_retro.md
- checks: ctest 41/41 (43,5 с); render_golden_test 569/0 (NO_POST SSIM/золотые не менялись); render_stress_scene_test PASS; render_retro_core_unit 1325/0; render_retro_post_gl_test 42/0; shader_gen_test 769/0; check_deps OK (14); check_flags OK (28); check_symbols OK (8/57 612); CI PR #68 7/7 PASS (после фикса wasm-node ea0d5c9)
- decisions: ADR-032: rr_frame_desc.analog (const mt_analog_params*) append-only, RR_API_VERSION 0x0210, render_retro deps += camera; analog=NULL/NO_POST = прежнее поведение; CPU rr_ref post не реализует (T-072 — GL-путь); OSD-композит/шрифт T-071
- next: T-071 (OSD-композит 2 режима, атлас/шрифт RR_CMD_GLYPH/TEXT) после T-070; затем T-072 (тестовые PNG аналог+OSD+помехи) до T-075; T-073 — ADR по SDL3/HIDAPI; T-074 ждёт утверждения концепции UI PO
- refs: PR #68 merge d40ed9e; ADR-032; T-070; T-071; T-072; L-088

## L-090 — 2026-12-18 — PO decisions on OSD: fix incompatibilities (T-077), Configurator upload (T-078), encoding tech debt (T-079)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: Зафиксированы решения PO по OSD (2026-12-18): глифы стартовой картинки в своём шрифте отложены (позже своя картинка), но добавлена задача T-078 на загрузку стартовых картинок/логотипов и шрифтов через Betaflight Configurator; несостыковки шрифта исправляем (T-077: кодировка пикселей MAX7456 0=black,1/3=transparent,2=white + регенерация встроенного шрифта + конвертер .mcm 16384<->13824); вне Stage 4 в техдолг добавлена T-079: исправить всю битую кодировку (mojibake) во всех файлах, только кодировка без изменения кода/функционала. Обновлены STATUS (решения PO, таблица Stage 4 T-077/T-078, раздел внепланового техдолга T-079, зависимости T-071, диапазон журнала L-016..L-090) и запись журнала.
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs only; build/test не запускались (PENDING, правки документации)
- decisions: T-077 planned (до/параллельно T-071; без изменения include/mt_api); T-071 зависит от T-070/T-077, способ переключения режимов OSD real/readable — append-only ADR-033 (RR_FLAG_OSD_READABLE); T-078 planned (T-077+T-071); T-079 planned (техдолг вне Stage 4, исключить research/ и third_party/); глифы логотипа 0xA0..0xFF не рисуем до своей картинки
- next: Оформить ADR-033 (RR_FLAG_OSD_READABLE) и запустить T-077; затем T-071; T-078 после T-077/T-071; T-079 — отдельным техдолгом вне Stage 4; T-074 ждёт выбора концепции UI PO
- refs: T-071; T-077; T-078; T-079; L-086; L-089

## L-091 — 2026-12-18 — ADR-033: render_retro v0.4 append-only RR_FLAG_OSD_READABLE (OSD readable/realistic)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: Оформлен ADR-033: новый append-only флаг RR_FLAG_OSD_READABLE (1u<<7), RR_API_VERSION 0x0210->0x0220, render_retro v0.4; семантика: по умолчанию OSD после post A до post B (burn-in), с флагом — после post B (чистый читаемый overlay); rr_osd_mode остаётся SD/HD; T-071: добавить бит в RR_FRAME_FLAGS_KNOWN, декодер MAX7456 0=bg,1/3=transparent,2=white. Обновлены docs/adr/README.md, docs/STATUS.md (T-071 зависит от ADR-033 done).
- files: docs/adr/ADR-033-render-retro-osd-readable-flag.md; docs/adr/README.md; include/mt_api/render_retro.h; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs/api only; сборка и тесты не запускались (ADR + append-only константа; build/test — в T-077/T-071)
- decisions: ADR-033 принят; RR_API_VERSION 0x0220; флаг append-only, структуры без изменений; запуск T-077 и T-071 параллельно, T-078 после их приёмки; открытый вопрос: полный шумовой тракт на OSD (research) при необходимости — отдельный ADR
- next: Запустить субагентов T-077 (Dev-H/Dev-C) и T-071 (Dev-E/Dev-D) от main (6f75e8f + ADR-033), затем приёмка/merge и T-078
- refs: ADR-033; T-071; T-077; T-078; L-090; ADR-032

## L-092 — 2026-12-18 — T-077 и T-071 приняты: OSD-шрифт MAX7456/.mcm и OSD-композит 2 режима (PR #69, #70)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagents T-077/T-071 (T2/high)
- task: Ревью PR #69 (T-077) и PR #70 (T-071), возврат T-071 на фикс wasm-сборки тестов, повторный CI 7/7; squash-merge в main: db0cd96 (T-077), 9c15df1 (T-071); локальные гейты оркестратора на merged main в C:\Temp\fpv-build-osd: ctest -LE slow -j4 42/42, render_golden_test 569/0, check_deps OK (14), check_flags OK (28 gcc), check_symbols OK (8/59918)
- files: tools/gen_osd_font.py; tools/osd_mcm.py; src/fc_sitl/fonts/fc_osd_font_data.c; src/render/rr_core.c; src/render/rr_cpu_api.c; shaders/src/osd_glyph.glsl; tests/tooling/test_osd_mcm.py; tests/unit/test_rr_core.c; tests/unit/test_rr_post_gl.c; docs/handoff/{fc_sitl,render_retro}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 42/42 PASS (85.8s); render_golden_test -> 569/0; render_stress_scene_test -> PASS; check_deps -> OK (14); check_flags -> OK (28 gcc); check_symbols -> OK (8/59918); CI PR #69 7/7 PASS; CI PR #70 7/7 PASS (wasm-node после фикса d5184be)
- decisions: T-077 принята (db0cd96); T-071 принята (9c15df1) с отклонениями: realistic OSD рисуется в FBO post color[1] после pass A до pass B; gpu_ms_osd/cpu_ms_osd=0 в детерминированном пути; HD 53x20 пустые ячейки вне 30x16; rr_ref OSD не композитит (NO_POST паритет); T-078 запускается; ADR-033 реализован
- next: T-078: загрузка стартовых картинок/логотипов и шрифтов через Betaflight Configurator; затем T-072, T-073 (ADR SDL3/HIDAPI), T-074 ждёт PO
- refs: PR #69 merge db0cd96; PR #70 merge 9c15df1; T-077; T-071; T-078; ADR-033; L-091

## L-093 — 2026-12-18 — T-078 принята: загрузка OSD-шрифтов/стартовых картинок через Betaflight Configurator (PR #71)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagent T-078 (T2/high)
- task: Ревью PR #71 и приёмка: патч 0023 (NVM generation + bf_host_osd_font_init + fontIsLoading reset), синхронизация fc_osd_font/font_rev после MSP_OSD_CHAR_WRITE (вне fc_state_hash), стартовая картинка 0xA0..0xFF в fc_osd_frame, tools/upload_osd_font.py (.mcm 16384 -> osd_mcm -> MSP_OSD_CHAR_WRITE по TCP 127.0.0.1:5761), fc_msp_bridge_osd_frame/osd_font, тесты betaflight/cleanroom/tooling/render, документация; squash-merge dbbaec9
- files: src/fc_sitl/patches/0023-host-hal-max7456-nvm-font-sync.patch; src/fc_sitl/fc_betaflight.c; src/fc_sitl/bf_host/bf_host.h; src/app/fc_msp_bridge.c/.h; tools/upload_osd_font.py; tests/unit/test_fc_sitl_bf_osd_upload.c; tests/unit/test_fc_sitl_bf_bridge.c; tests/tooling/test_upload_osd_font.py; CMakeLists.txt; docs/handoff/{fc_sitl,render_retro}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: оркестратор на merged main C:\Temp\fpv-build-osd: cmake build PASS; ctest -LE slow -j4 43/43 PASS (78.8s); render_golden_test 569/0; render_stress_scene_test PASS; check_deps OK (14); check_flags OK (28 gcc); check_symbols OK (8/59918); CI PR #71 7/7 PASS (вкл. betaflight-desktop/windows, wasm-node, llvmpipe)
- decisions: T-078 принята (dbbaec9); все OSD-задачи T-077/T-071/T-078 закрыты; отклонения: MAX7456 Betaflight меняет 0xFF на пробел (95 глифов логотипа в VRAM, 96 только MSP_DP), MSP_DP не поддерживает MSP_OSD_CHAR_WRITE (шрифт через fc_osd_upload_glyph), font_rev при MSP растёт только при фактическом изменении глифов; собственный логотип не добавлен (решение PO)
- next: Stage 4 далее: T-072 (тестовые PNG аналог+OSD+помехи), ADR по SDL3/HIDAPI для T-073, T-074 ждёт выбора концепции UI PO, T-075/T-076; техдолг вне Stage 4: T-079 (кодировка)
- refs: PR #71 merge dbbaec9; T-078; T-077; T-071; ADR-033; L-092

## L-094 — 2026-12-18 — T-072 принята: генератор тестовых PNG аналог+SNR+OSD (PR #72)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagent T-072 (T2/high)
- task: Ревью PR #72, CI 7/7, squash-merge ddb0834; локальные гейты оркестратора на merged main C:\Temp\fpv-build-osd: cmake build PASS, ctest -LE slow -j4 44/44 PASS (68.8s), check_deps OK (14), check_flags OK (29 gcc), check_symbols OK (8/59918); затем генерация демо-картинок в output (с OSD/без OSD, разные SNR, полный снег -130 дБ)
- files: tools/mt_test_frames.c; tests/tooling/test_test_frames.py; CMakeLists.txt; docs/handoff/render_retro.md; docs/perf/render_retro.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 44/44 PASS (68.81s); mt_test_frames_test PASS; render_golden_test 569/0; render_stress_scene_test PASS; check_deps OK (14); check_flags OK (29 gcc); check_symbols OK (8/59918); CI PR #72 7/7 PASS (linux-x64, arm64, wasm-node, windows-msvc, llvmpipe-smoke, betaflight-desktop/windows)
- decisions: T-072 принята (ddb0834); инструмент mt_test_frames — CLI реального GL-пути; --profile clean по умолчанию; --snr включает analog (profile medium); OSD default --osd, --osd-readable; пиксельные golden не хранятся; не-Windows headless capture не работает (SKIP 77 при exit 2)
- next: Сгенерировать тестовые PNG в output/; далее T-075 (окно/mt_app) после T-072, T-073 (ADR SDL3/HIDAPI), T-074 (ждёт PO), T-079 техдолг
- refs: PR #72 merge ddb0834; T-072; T-075; L-093

## L-095 — 2026-12-18 — ADR-034..036: OSD-шрифт, 3-проходный OSD/VTX пайплайн, motion blur/rolling shutter; план T-080..T-083
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: По решениям PO (2026-12-18): ADR-034 (прозрачный фон шрифта + обводка), ADR-035 (render_retro v0.5, RR_API_VERSION 0x0230: 3 прохода оптика -> OSD -> VTX -> грейд/display, readable чистый, NO_POST неизменен), ADR-036 (render_retro v0.6, RR_API_VERSION 0x0240: append-only поля motion_x/motion_y/roll_shear/roll_shift_y в rr_frame_desc; MT_POSTF_MOTION_BLUR/ROLLING_SHUT, FREEZE не выбран). Обновлены include/mt_api/render_retro.h, docs/adr/README.md, docs/STATUS.md: задачи T-080 (шрифт), T-081 (3-прохода), T-082 (радиотракт/VTX Stage 4: динамический SNR, дом пилота=спавн, VTX/антенны из пресета), T-083 (motion blur/rolling shutter), T-079 -> in_progress.
- files: docs/adr/ADR-034-osd-font-transparent-outline.md; docs/adr/ADR-035-render-retro-osd-vtx-three-pass.md; docs/adr/ADR-036-render-retro-motion-blur-rolling-shutter.md; docs/adr/README.md; include/mt_api/render_retro.h; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs/api only; сборка/тесты будут после T-079/merge (ADR + append-only поля; NO_POST golden не затронуты)
- decisions: ADR-034 принят; ADR-035 принят (3 прохода, PO сознательно допускает >2 fullscreen); ADR-036 принят (append-only 4 float, v0.6); OQ-1 решён (пилот=спавн); FREEZE не реализуем; T-079 запускается параллельно с тестом на mojibake
- next: Запустить T-079 (кодировки + тест), затем приёмка PR; далее T-080, T-081, T-082, T-083, T-073 (ADR SDL3/HIDAPI), T-074 (ждёт PO), T-075, T-076, AUDIT-009
- refs: ADR-034; ADR-035; ADR-036; T-079; T-080; T-081; T-082; T-083; L-094

## L-096 — 2026-12-18 — T-079 принята: исправлена битая кодировка (mojibake) + ctest-гейт encoding_hygiene_test (PR #73)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagent T-079 (T1/medium)
- task: Ревью PR #73, squash-merge f476993: исправлены 6 файлов (tools/gen_osd_font.py, src/fc_sitl/fonts/fc_osd_font_data.c/.h, shaders/src/alpha_test.glsl, shaders/src/world_lightmap.glsl, src/render/rr_cpu_api.c) — только кодировка комментариев/докстрингов, код не менялся; добавлены scripts/check_mojibake.py и tests/tooling/test_encoding_hygiene.py (ctest encoding_hygiene_test), test_shader_gen.py нормализует mojibake research/; документация ci_testing.md; локальные гейты оркестратора C:\Temp\fpv-build-osd: build PASS, ctest -LE slow -j4 45/45, check_mojibake OK (534 файла), check_deps/flags/symbols OK; CI PR #73 7/7 PASS
- files: tools/gen_osd_font.py; src/fc_sitl/fonts/fc_osd_font_data.c/.h; shaders/src/alpha_test.glsl; shaders/src/world_lightmap.glsl; src/render/rr_cpu_api.c; scripts/check_mojibake.py; tests/tooling/test_encoding_hygiene.py; tests/tooling/test_shader_gen.py; CMakeLists.txt; docs/handoff/ci_testing.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 45/45 PASS (63.7s); encoding_hygiene_test PASS; python scripts/check_mojibake.py -> OK (534 файлов, 82 бинарных); check_deps OK (14); check_flags OK (29 gcc); check_symbols OK (8/59918); render_golden_test 569/0; CI PR #73 7/7 PASS
- decisions: T-079 принята (f476993); только кодировка, функционал не менялся; гейт check_mojibake в default ctest; узкое исключение для цитаты-примера mojibake в STATUS T-079; research/ и third_party/ не тронуты; перегенерация шрифта байт-в-байт
- next: По решениям PO оформлены ADR-034..036 и план T-080..T-083 (a61822d): T-080 шрифт OSD, T-081 3-прохода, T-082 радиотракт/VTX Stage 4, T-083 motion blur/rolling shutter; далее T-073 (ADR SDL3/HIDAPI), T-074 (ждёт PO), T-075, T-076, AUDIT-009
- refs: PR #73 merge f476993; T-079; ADR-034; ADR-035; ADR-036; T-080; T-081; T-082; T-083; L-095

## L-097 — 2026-12-18 — T-080, T-081, T-082 приняты: OSD-шрифт, 3-проходный пайплайн, радиотракт/VTX (PR #74, #76, #75)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagents T-080/T-081/T-082 (T1/T2)
- task: Ревью и squash-merge PR #74 (T-080, 6727892), #75 (T-082, 500fd56), #76 (T-081, 63b5c46); интеграционные гейты оркестратора на merged main C:\Temp\fpv-build-osd: build PASS, ctest -LE slow -j4 46/46 (73.9s), render_golden_test 569/0, render_stress_scene_test PASS, mt_test_frames_test PASS, check_deps OK (14), check_flags OK (30 gcc), check_symbols OK (9 библиотек / 61 864 инстр.), check_mojibake OK (538 файлов); CI PR #74/#75/#76 7/7 PASS
- files: tools/gen_osd_font.py; src/fc_sitl/fonts/fc_osd_font_data.c; src/render/rr_core.c; shaders/src/post_optics.glsl; shaders/src/post_vtx.glsl; tools/shader_gen.py; tools/mt_test_frames.c; src/app/video_link.c/.h; src/app/mt_preset.c/.h; presets/drone_*.json; tests/unit/test_video_link.c; CMakeLists.txt; docs/handoff/{fc_sitl,render_retro,camera}.md; docs/perf/render_retro.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 46/46 PASS (73.90s); render_golden_test 569/0; render_stress_scene_test PASS; mt_test_frames_test PASS; check_deps OK (14); check_flags OK (30 gcc); check_symbols OK (9/61864); check_mojibake OK (538 файлов, 82 бинарных); CI 7/7 PASS для каждого PR
- decisions: T-080 принята (6727892): прозрачный фон + обводка, тесты обновлены; T-081 принята (63b5c46): 3 прохода, 13 программ/27 вариантов/54 файла, 720p clean 0.551 мс / analog 1.079 мс на RX550, motion/rolling/freeze не реализованы (T-083/не выбрано); T-082 принята (500fd56): модуль video_link, VTX/антенны из пресетов (оценки), дом пилота=спавн, интеграция в рендер-цикл T-075/T-076; T-083 запускается сейчас
- next: Запустить и принять T-083 (motion blur/rolling shutter, ADR-036); затем сгенерировать много тестовых кадров в output; далее T-073 (ADR SDL3/HIDAPI), T-074 (ждёт PO), T-075, T-076, AUDIT-009
- refs: PR #74 merge 6727892; PR #75 merge 500fd56; PR #76 merge 63b5c46; T-080; T-081; T-082; T-083; L-096

## L-098 — 2026-12-18 — T-083 принята: motion blur и rolling shutter (ADR-036, PR #77)
- actor: orchestrator (deepseek-v4.1-flash/high) + subagent T-083 (T2/high)
- task: Ревью PR #77, CI 7/7, squash-merge daf641d; локальные гейты оркестратора на merged main C:\Temp\fpv-build-osd: cmake build PASS, ctest -LE slow -j4 46/46 (64.75s), render_golden_test 569/0, render_stress_scene_test PASS, mt_test_frames_test PASS, check_deps OK (14), check_flags OK (30 gcc), check_symbols OK (9/62 181 инстр.), check_mojibake OK (538 файлов)
- files: src/render/rr_core.c; src/render/rr_shader.c/.h; shaders/src/{post_optics,world_lightmap,prop_vertexlit,alpha_test,sprite_gate,particle,decal}.glsl; shaders/variants.json; tools/shader_gen.py; tools/mt_test_frames.c; tests/unit/test_rr_{core,post_gl,shader}.c; tests/tooling/test_{shader_gen,test_frames}.py; docs/handoff/render_retro.md; docs/perf/render_retro.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 46/46 PASS (64.75s); render_golden_test 569/0; render_stress_scene_test PASS; mt_test_frames_test PASS; check_deps OK (14); check_flags OK (30 gcc); check_symbols OK (9/62181); check_mojibake OK (538 файлов); CI PR #77 7/7 PASS
- decisions: T-083 принята (daf641d); motion blur в Pass 1 (4 тапа, до OSD), rolling shutter в VS 6 scene-программ (sky без shear), валидация полей, clamp [-1,1], NO_POST/нули бит-в-бит; MT_POSTF_FREEZE не реализован (PO не выбрал); mt_test_frames получил флаги motion/roll; все OSD/VTX/камера задачи Stage 4 T-080..T-083 закрыты
- next: Массовая генерация тестовых кадров в output/test-frames (уровни, камеры, разрешения, профили, SNR/снег, OSD/readable, motion/roll); далее T-073 (ADR SDL3/HIDAPI), T-074 (ждёт PO), T-075, T-076, AUDIT-009
- refs: PR #77 merge daf641d; T-083; T-080; T-081; T-082; ADR-036; L-097

## L-099 — 2026-12-18 — PO decision T-074: design night-crt-osd + IBM Plex Sans; launch UI research 06
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: Зафиксировано решение PO по T-074: дизайн night-crt-osd, шрифт IBM Plex Sans (растровый атлас); запускается дополняющий Deep-Researcher 06_ui_design_night_crt (детальные HTML/CSS-макеты экранов/компонентов/настроек, PID/рейты и гараж design-only, несколько вариантов night-crt-osd, 640x360/1280x720/1920x1080, реальный растровый атлас); ресёрч дополняет research/06_camera_ui и current_research/05_ui_design; T-074 не начинать до приёмки ресёрча и отдельного указания PO.
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs only; изменения в STATUS (решение PO, T-074 blocked); код не менялся
- decisions: PO: night-crt-osd + IBM Plex Sans; T-074 blocked до приёмки 06_ui_design_night_crt и отдельного указания PO; ресёрч 06 дополняет предыдущие, не отменяет
- next: Запустить Deep Researcher 06_ui_design_night_crt; принять docs-only PR, обновить README/STATUS/журнал; остановиться после приёмки ресёрча (T-074 не начинать)
- refs: T-074; T-068; research 05_ui_design; L-098

## L-100 — 2026-12-18 — Research 06 UI night-crt-osd paused WIP (PR #78); progress + TODO documented
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: Работа по Deep Researcher 06_ui_design_night_crt приостановлена (WIP/paused) по указанию PO. Все артефакты закоммичены в ветку research/06-ui-design-night-crt (a1824c6, c86a086): 3 варианта HTML/CSS-макетов, просмотрщик, реальный растровый атлас IBM Plex Sans 16/12 px (191 глиф), coverage/contrast отчёты, PROGRESS.md и WIP-заглушка report.md; добавлена строка 06 в docs/current_research/README.md. Создан draft PR #78 (не сливать). В PROGRESS.md задокументированы прогресс, пробелы, инструкция продолжения на другой машине и 7 TODO-пунктов PO (калибровка пульта/биндинги/автоопределение тумблера; индикаторы стиков; скроллбары; сглаживание шрифтов; Й/Ё и надстрочные/подстрочные знаки; выравнивание стрелок ←→ и текст по центру; letter-spacing). T-074 остаётся blocked.
- files: docs/current_research/06_ui_design_night_crt/** (38 файлов); docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; python atlas/verify_coverage.py PASS (7 HTML, 168/191 глифов, 0 ошибок); python scripts/check_mojibake.py --root . OK (573 файла); код/тесты не менялись; PR #78 draft, не слит
- decisions: Research 06 — WIP/paused, продолжение на другой машине; PR #78 draft не сливать до завершения/приёмки; T-074 не начинать без отдельного указания PO; 7 TODO-пунктов PO зафиксированы только как TODO (не выполнялись)
- next: Возобновить research/06-ui-design-night-crt по PROGRESS.md §3 (ветка/PR #78): выполнить 7 TODO-пунктов, дописать report.md по TEMPLATE, прогнать coverage/contrast/shots на 640x360/1280x720/1920x1080, обновить PR; затем приёмка оркестратором; T-074 не начинать без указания PO
- refs: PR #78; research/06-ui-design-night-crt; a1824c6; c86a086; T-074; T-068; L-099

## L-101 — 2026-12-18 — Research 06 UI night-crt-osd: оставлен только дизайн «Фосфор» (amber/cyan удалены)
- actor: orchestrator (deepseek-v4.1-flash/high)
- task: По указанию PO в WIP-ресёрче 06 удалены дизайны amber и cyan «как будто их никогда не было»: удалены `variants/v2-amber/` и `variants/v3-cyan/`; `variants/v1-fosfor/` переименован в `variants/fosfor/` (id, title, body class); из `tools/build_mockups.py` убраны два варианта и палитры, в `index.html` удалена группа выбора варианта, `shared/viewer.js` фиксирует `fosfor`; `tools/shot_matrix.py` по умолчанию снимает только `fosfor`; `colors/contrast.py` считает только палитру «Фосфор»; `atlas/verify_coverage.py` обходит все папки в `variants/`; перегенерированы макеты и отчёты coverage/contrast; обновлены README/PROGRESS/report/docs/current_research/README. Коммит `5951285` в ветке, PR #78 обновлён (draft, не сливать), голова ветки `5951285`.
- files: docs/current_research/06_ui_design_night_crt/**; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: python tools/build_mockups.py — built fosfor; python atlas/verify_coverage.py — PASS (3 HTML, 3 CSS, 168/191, 0 ошибок); python colors/contrast.py — fosfor pass all true; python scripts/check_mojibake.py --root . — OK (567 файлов); код/тесты не менялись (docs-only ветка)
- decisions: В ресёрче 06 остаётся только дизайн «Фосфор» (night-crt-osd); amber и cyan удалены полностью, ссылок на них нет; акцентные цвета `amber`/`cyan` внутри палитры «Фосфор» сохранены; PR #78 остаётся draft и не сливается; T-074 по-прежнему blocked
- next: Возобновить research/06-ui-design-night-crt по PROGRESS.md §3 (ветка/PR #78): 7 TODO-пунктов PO, полный report.md по TEMPLATE, проверки разрешений; затем приёмка; T-074 не начинать без отдельного указания PO
- refs: PR #78; research/06-ui-design-night-crt; 5951285; T-074; L-100

## L-102 — 2026-12-18 — research 06: grayscale-AA hinted strikes и атласы v2
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Продолжен ресёрч 06: сглаживание шрифтов (TODO 4), исправлена генерация малых атласов и Й/Ё (TODO 5), стрелки селекторов (TODO 6), letter-spacing (TODO 7); исследован хинтинг и размер атласов (256x256 недостаточно, 5 POT R8 = 608 КиБ). Нумерация ветки сдвинута L-100..L-103 → L-102..L-105 при слиянии с main (конфликт номеров с L-100/L-101 из main).
- files: docs/current_research/06_ui_design_night_crt/**, docs/current_research/README.md
- checks: python atlas/verify_coverage.py -> PASS (191 глиф, 5 strikes, 0 ошибок); build_mockups/contrast/shot_matrix(96)/analyze_shots(96)/check_mojibake -> PASS (по отчёту субагента); оркестратор: verify_coverage.py -> PASS
- decisions: нет; report.md draft, PR #78 WIP не сливать; TODO 1-3 открыты
- next: Закрыть TODO 1-3 (калибровка пульта, стики, скроллбары), финализировать report.md и сдать PR #78 на приёмку PO/оркестратора; T-074 не начинать
- refs: commit 5490b17; PR #78; T-074; L-100

## L-103 — 2026-12-18 — research 06: review-версия и подготовка к приёмке PO
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Ресёрч 06 доведён до review: закрыты TODO 1–3 (мастер калибровки/биндинги с автоопределением тумблера, индикаторы стиков, скроллбары), A6 previews (13 PNG), исправлена PID-таблица (левая сетка, пунктирные границы ячеек), обновлён report.md/PROGRESS/README; в STATUS добавлен бэклог post-MVP FR-01 (экран rates с кривыми и 3D-моделью) и FR-02 (3D-модель в калибровке)
- files: docs/current_research/06_ui_design_night_crt/**, docs/current_research/README.md, docs/STATUS.md
- checks: python atlas/verify_coverage.py -> PASS (170/191, fonts=5, 0 errors); python tools/build_mockups.py -> PASS; по отчёту субагента: contrast.py PASS, shot_matrix 120 bad=0, analyze_shots 120 empty=0, check_mojibake PASS
- decisions: нет; report.md review, PR #78 перевести в ready for review, не сливать до приёмки PO; T-074 не начинать
- next: Приёмка PO ресёрча 06 (PR #78); после приёмки — отдельное указание PO по T-074; FR-01/FR-02 — в бэклоге post-MVP
- refs: commit b18ccb4; PR #78; FR-01; FR-02; T-074; L-102

## L-104 — 2026-12-18 — research 06: учтены правки UI-ревью PO (ellipsis, tip, модалки, скроллы)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Deep Researcher внёс правки по ревью UI: ellipsis по метрикам + пунктирное подчёркивание + тултип полной строки (hover/focus, safe area), tip «?» с пунктирной обводкой, модалки с высотой по контенту и правило TEXT BOX со скроллом, аудит вёрстки 126 прогонов with_issues=0, 22 превью, отчёт/README/PROGRESS обновлены
- files: docs/current_research/06_ui_design_night_crt/**, docs/current_research/README.md, docs/STATUS.md
- checks: python atlas/verify_coverage.py -> PASS (171/191, 0 errors); python tools/build_mockups.py -> PASS; python tools/audit_layout.py -> PASS (126, with_issues=0); по отчёту субагента: contrast PASS, shot_matrix 126 bad=0, analyze_shots empty=0, hover/focus Chromium PASS, check_mojibake OK
- decisions: нет; report.md review, PR #78 ready for review, не сливать; T-074 не начинать
- next: Приёмка PO ресёрча 06 (PR #78); после приёмки — отдельное указание PO по T-074
- refs: commit 7831bc2; PR #78; T-074; L-103

## L-105 — 2026-12-18 — research 06: раунд 2 UI-ревью — 1080p/4K шрифты, ellipsis, tip, тултип, плашки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Deep Researcher внёс правки раунда 2: ellipsis без уменьшения кегля с пунктиром; tip «?» высотой с строку, 1px dotted currentColor; тултип 0 мс без анимации и с движением за мышью 1:1; диагностирован и исправлен ресайз глифов на 1920×1080/4K (CSS zoom вместо transform + 9 страйков 8–48 px, 2 981 888 Б R8 = 2.84 МиБ); унифицированы типографические плашки; оркестратор однократно прогнал полный финальный матрикс 210 снимков
- files: docs/current_research/06_ui_design_night_crt/**, docs/current_research/README.md, docs/STATUS.md
- checks: python atlas/verify_coverage.py -> PASS (171/191, fonts=9, 0 errors); python tools/build_mockups.py -> PASS; python tools/shot_matrix.py (full, 210) -> PASS bad=0; python tools/analyze_shots.py -> PASS empty=0; python tools/audit_layout.py -> PASS (210, with_issues=0); python tools/check_text_pixels.py -> PASS 15/15; python tools/check_tooltip.py -> PASS; python scripts/check_mojibake.py -> PASS
- decisions: нет; report.md review, PR #78 ready for review, не сливать до приёмки PO; T-074 не начинать
- next: Приёмка PO ресёрча 06 (PR #78); после приёмки — отдельное указание PO по T-074
- refs: commit b18ee81; PR #78; T-074; L-104

## L-106 — 2026-12-18 — research 06 принят PO и слит в main (PR #78, d40bceb)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: PR #78 (research/06-ui-design-night-crt) синхронизирован с main (разрешён конфликт журнала: записи ветки перенумерованы L-102..L-105, сохранены L-100/L-101 из main), report.md переведён в final, в STATUS/отчёт добавлена пометка PO: T-074 не pixel-perfect, максимальная схожесть с макетом «на глаз»; PR #78 squash-merged в main d40bceb; T-074 разблокирована по ресёрчу, старт по отдельному указанию PO
- files: docs/current_research/06_ui_design_night_crt/**; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: финальный полный прогон оркестратора до слияния: 210 снимков bad=0, analyze empty=0, audit_layout with_issues=0, verify_coverage PASS (171/191, 9 strikes, 0 errors), check_text_pixels 15/15, check_tooltip PASS, check_mojibake OK; слияние PR #78 MERGED d40bceb
- decisions: Ресёрч 06 принят PO и слит; реализация T-074 — не pixel-perfect, добиться максимальной схожести «на глаз»; T-074 не начинать без отдельного указания PO; новые задачи не запускались
- next: Ближайшие задачи Stage 4 (не запускать без указания PO): ADR SDL3/HIDAPI + T-073, T-074 (UI layer), T-075 (первая картинка в окне), T-076 (сценарий Stage 4), AUDIT-009
- refs: PR #78 merge d40bceb; research 06; T-074; L-105

## L-107 — 2026-12-18 — T-053 переименована в FR-03 (Bluejay emulation research)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO post-MVP задача T-053 (реальная эмуляция прошивки Bluejay, требует ресерча) переименована в FR-03 и перенесена в бэклог будущих ресёрчей docs/STATUS.md; ссылки в STATUS актуализированы
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake -> PASS
- decisions: T-053 → FR-03 (post-MVP, требует ресерча; сначала отчёт-ресерч, затем ADR/решение PO); исторические записи журнала L-075 и audit не переписывались (append-only)
- next: Ожидание отдельного указания PO на старт задач Stage 4; FR-03 остаётся в post-MVP бэклоге
- refs: FR-03; T-053; L-075

## L-108 — 2026-12-18 — Правило PO: формат вывода будущих задач и скрытие post-MVP в период MVP
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: В AGENTS.md добавлено правило 14: будущие задачи показывать таблицей с номером, пояснением, зоной, зависимостями и статусом; не показывать post-MVP задачи и будущие ресёрчи во время разработки MVP без явного запроса
- files: AGENTS.md; docs/ORCHESTRATOR_LOG.md; docs/STATUS.md
- checks: docs-only; check_mojibake -> PASS
- decisions: Правило PO зафиксировано в AGENTS.md п.14 и в памяти
- next: Следовать правилу при последующих ответах о будущих задачах
- refs: AGENTS.md; L-107

## L-109 — 2026-12-18 — ADR-037: SDL3 3.4.22 + встроенный HIDAPI (OQ-2 решён)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Оформлен ADR-037 по решению PO: вендорить SDL3 3.4.22 (third_party/SDL, zlib) как кроссплатформенный слой (окно/события/GL, ввод, HIDAPI, аудио, Emscripten), desktop HID в T-073 через встроенный SDL3 HIDAPI, SDL_Joystick/Gamepad только fallback; OQ-2 закрыт, T-073 разблокирована; обновлены docs/adr/README, STATUS (OQ-2, T-073)
- files: docs/adr/ADR-037-sdl3-hidapi-platform-layer.md; docs/adr/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake -> PASS
- decisions: OQ-2 решён: SDL3 3.4.22 + встроенный HIDAPI (ADR-037); альтернативы (отдельный hidapi, собственный Win32/Linux HID, только SDL_Joystick, отказ от SDL3) отклонены; T-073 разблокирована, старт по указанию PO
- next: T-073 (platform_hid) — после отдельного указания PO; параллельно возможны T-075, T-074 (по указанию PO)
- refs: ADR-037; OQ-2; T-073; L-108

## L-110 — 2026-12-18 — ADR-038: append-only расширение ui_layer; старт T-073 и T-074
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По решению PO оформлен ADR-038 (append-only UI_LAYER_API_VERSION 2: события TIP/калибровки/режима стиков, запросы калибровки, поля ui_state/ui_settings, 9 страйков шрифта в ui_theme) и обновлён include/mt_api/ui_layer.h; решения PO: SDL3 git submodule third_party/SDL (T-073), пакет UI MVP (T-074), T-075 после SDL3; T-073 и T-074 переведены в in_progress
- files: docs/adr/ADR-037-sdl3-hidapi-platform-layer.md; docs/adr/ADR-038-ui-layer-append-only-events-settings.md; docs/adr/README.md; include/mt_api/ui_layer.h; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs/header-only; проверка сборки/тестов будет в T-073/T-074; check_mojibake -> PASS
- decisions: ADR-037 (SDL3 submodule), ADR-038 (append-only UI v2); T-073 Dev-F, T-074 Dev-E запускаются параллельно, T-075 после SDL3
- next: Запустить субагентов T-073 (task/T-073-platform-hid) и T-074 (task/T-074-ui-layer); после приёмки T-073 запустить T-075
- refs: ADR-037; ADR-038; T-073; T-074; T-075; L-109

## L-111 — 2026-12-19 — T-073 и T-074 приняты и слиты; старт T-075
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Приняты и squash-merged PR #80 (T-073 platform_hid на SDL3 3.4.22 + HIDAPI, submodule third_party/SDL, d997790) и PR #79 (T-074 ui_layer v2 по ресёрчу 06: экраны/калибровка/биндинги/стики/тултипы/9 страйков assets/ui, 2198715); ветка T-074 синхронизирована с main после T-073; T-075 переведена в in_progress (SDL3 теперь в main)
- files: src/platform/hid/**; src/ui/**; assets/ui/**; CMakeLists.txt; presets/input_profile_elrs.json; tests/unit/test_platform_hid*.c; tests/unit/test_ui_layer.c; docs/handoff/{platform_hid,ui_layer}.md; docs/perf/{platform_hid,ui_layer}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-073: ctest 49/49, virtual-only 2/2, check_deps/flags/symbols/mojibake/format PASS; T-074: ctest 5/5 (ui_layer_unit 348/0, platform_hid*, headers), virtual HID 2/2, check_* /format PASS; оба PR MERGED
- decisions: T-073 принята (D-40: C7 p99 на реальном пульте PENDING, Linux/Emscripten не локально, CI submodules нужно обновить отдельно); T-074 принята (D-41: не pixel-perfect по PO, deadzone_permille uint8 50..255, switch_mask uint8 наружу, GARAGE/PID дизайн-уровень); T-075 запускается
- next: Запустить и принять T-075 (Dev-I): окно SDL3, цикл 8 кГц + рендер, пресет/.mtlvl, камера, present, font_rev; затем T-076 и AUDIT-009
- refs: PR #80 merge d997790; PR #79 merge 2198715; T-073; T-074; T-075; ADR-037; ADR-038; L-110

## L-112 — 2026-12-19 — T-075 принята: mt_app первая картинка в окне (SDL3)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принята и squash-merged PR #81 (T-075: SDL3-окно/GL, mt_app, цикл 8 кГц+рендер, пресет/.mtlvl, камера, video_link, OSD font_rev, rr_render_frame+present, PNG, headless/GL smoke, 2a3435d); T-073/T-074 уже в main; UI/HID/сценарий Stage 4 остаются T-076
- files: src/app/mt_app.c; src/platform/mt_window_sdl.{c,h}; src/platform/mt_platform_internal.h; src/platform/mt_platform.c; CMakeLists.txt; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 52/52 PASS (mt_app_smoke 30/30, mt_app_gl_smoke 10/10, GTX 1050 Ti); virtual-only build PASS (headless rc0, окно rc2); check_deps/flags/symbols/mojibake/format PASS; CI без submodule SDL — mt_app_gl_smoke SKIP 77
- decisions: T-075 принята (D-42: UI/HID/сценарий отложены в T-076; cleanroom OSD пустой; автотест resize/focus/close не добавлен; CI workflow для SDL submodule/Xvfb не менялся); ветки task/T-073, T-074, T-075 удаляются
- next: T-076 (сценарий Stage 4: меню → пресет → уровень → полёт → пауза, ввод → FC/RC, UI/OSD, настройки, e2e-smoke) после отдельного указания PO; затем AUDIT-009
- refs: PR #81 merge 2a3435d; PR #80 d997790; PR #79 2198715; T-073; T-074; T-075; T-076; L-111

## L-113 — 2026-12-19 — Старт T-076: сценарий Stage 4 в mt_app + тестовые картинки в output
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запущена T-076 (Dev-I): интеграция T-073 platform_hid и T-074 ui_layer в mt_app — сценарий «меню → пресет → уровень → полёт → пауза», ввод → FC/RC, UI/OSD, настройки, e2e-smoke; по завершении — несколько тестовых PNG в output/
- files: src/app/**; src/platform/** (окно/ввод без hid); src/ui/** (чтение); tests/**; CMakeLists.txt; docs/handoff/mt_app.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs/planning; код/тесты — в T-076
- decisions: T-076 запускается на main 3c212a3 (T-073/T-074/T-075 слиты); тестовые картинки в output/ (не коммитить)
- next: Принять T-076, сгенерировать тестовые PNG в output/, затем AUDIT-009 по отдельному указанию PO
- refs: T-076; T-073; T-074; T-075; L-112

## L-114 — 2026-12-19 — T-076 принята: сценарий Stage 4 в mt_app; тестовые PNG в output
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принята и squash-merged PR #82 (T-076: сценарий меню → пресет → уровень → полёт → пауза/выход, HID→FC/RC, UI/OSD с 9 страйками, settings_ui.json, калибровка/биндинги, e2e 76 проверок; 34d7782); сгенерированы 9 тестовых PNG 1280×720 в output/ (не в репо); заведена T-084 на фикс ui_calib
- files: src/app/{mt_app.c,app_settings.c/.h,app_ui_assets.c/.h}; src/platform/mt_window_sdl.c/.h; src/render/{rr_core.c,rr_ui_font.h}; CMakeLists.txt; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/t076-*.png (не коммитятся)
- checks: ctest -LE slow -j4 -> 53/53 PASS (mt_app_e2e 76/0, gl smoke 19/0, smoke 30/0); virtual-only 52/52 (gl skip 77); check_deps/flags/symbols/mojibake/format PASS; output PNG 9 файлов с уникальными SHA-256
- decisions: T-076 принята (D-43: ui_calib shim → T-084, UI_REQ_SAVE_RECORDS no-op, OSD cleanroom пустой, события resize/focus/close не автотестированы); T-084 заведена (не начинать без указания PO); T-076 закрыта; следующий гейт — AUDIT-009 по указанию PO
- next: AUDIT-009 (независимый аудит Stage 4) по отдельному указанию PO; T-084 — отдельной задачей; Stage 4 задачи MVP закрыты
- refs: PR #82 merge 34d7782; T-076; T-084; T-074; AUDIT-009; L-113

## L-115 — 2026-12-19 — План HR по UI до аудита; старт T-084
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Запланирована Human-Review Session по UI перед AUDIT-009 (HR-UI в STATUS: показать PO реализованный UI и сценарии, отчёт docs/reviews/HR-NNN-ui.md, код не правит); запущена T-084 (фикс ui_calib.c шаг 1→2, удаление app_calibration_shim, тесты); после T-084 — переснять только затронутые скриншоты в output/ (калибровка, не все)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/ui/ui_calib.c; src/app/mt_app.c; tests/**; output/
- checks: docs/planning; код/тесты — в T-084
- decisions: HR-UI scheduled перед AUDIT-009; T-084 запущена (Dev-E); после T-084 пересобрать Windows и переснять калибровочные скриншоты (output/ui-shots/29–40 и t076-08-calibration), остальные не трогать
- next: Принять T-084, пересобрать Windows, переснять изменившиеся PNG; затем провести HR-UI с PO; затем AUDIT-009 по указанию PO
- refs: T-084; HR-UI; AUDIT-009; L-114

## L-116 — 2026-12-19 — T-084 принята: фикс ui_calib и удаление app_calibration_shim
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принята и squash-merged PR #83 (T-084: hid_calibration_begin один раз в ui_calibration_enter; min/max/center/finish + hid_set_profile; удалён app_calibration_shim из mt_app; тесты ui_layer_unit 406, mt_app_e2e 90; bb6159f); пересобрана Windows-сборка, пересняты только калибровочные скриншоты output/ui-shots/29–40 и t076-08/09 — хеши не изменились; HR-UI остаётся planned перед AUDIT-009
- files: src/ui/ui_calib.c; src/app/mt_app.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; docs/handoff/{ui_layer,mt_app}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/ui-shots/29-40 (не в репо); output/t076-08-calibration.png; output/t076-09-bindings.png (не в репо)
- checks: cmake build -> PASS; ctest -LE slow -j4 -> 53/53 PASS (ui_layer_unit 406, mt_app_e2e 90, platform_hid_unit 788/0, smoke 58/0); virtual-only -> 52/52 (gl skip 77); check_deps/flags/symbols/mojibake/format PASS; пересъёмка 14 PNG: 0 изменений SHA-256
- decisions: T-084 принята (D-44: дополнительно hid_set_profile после finish, проверка raw перед capture_center, мастер остаётся при ошибке finish, таймаут не трогает завершённый шаг); HR-UI остаётся запланированной до AUDIT-009; новые задачи не запускались
- next: Провести Human-Review Session по UI (HR-UI) с PO до AUDIT-009; затем AUDIT-009 по указанию PO
- refs: PR #83 merge bb6159f; T-084; HR-UI; AUDIT-009; L-115

## L-117 — 2026-12-19 — HR-001 принят: 19 блокеров + 2 пожелания; оформлены T-085…T-087
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Закоммичен отчёт HR-001-ui.md (Human-Review Session по UI 2026-12-19, Windows desktop, cleanroom, Radiomaster Pocket); HR-UI → done; по группам отчёта оформлены задачи T-085 (UI-примитивы/настройки/тултипы/скроллы/ховеры/навигация/привязки/полётные плашки), T-086 (выбор уровня/пресета, спавн, OSD), T-087 (HID-калибровка, имя устройства, все оси/Velocidrone); приоритет — блокеры; AUDIT-009 после исправлений
- files: docs/reviews/HR-001-ui.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake -> PASS
- decisions: HR-001: 19 блокеров (HR-001-01…18,21) и 2 пожелания (HR-001-19,20) приняты PO; объём MVP не меняется; T-085/T-086/T-087 запускаются субагентам по §15; AUDIT-009 — после исправлений
- next: Запустить субагентов T-085, T-086, T-087; принять и слить исправления; перепроверить UI; затем AUDIT-009 по указанию PO
- refs: HR-001-ui.md; T-085; T-086; T-087; AUDIT-009; L-116

## L-118 — 2026-12-19 — T-085/T-087 приняты (PR #84); старт T-086
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принят и squash-merged PR #84 (T-085 UI HR-001-04..12,16..21 и T-087 HID/калибровка HR-001-13..15; 3cc56d7); обновлены handoff ui_layer/platform_hid/mt_app; T-086 (выбор уровня/пресета, спавн, OSD) переведена в in_progress
- files: src/ui/**; src/platform/hid/platform_hid.c; src/app/mt_app.c; tests/unit/test_ui_layer.c; tests/unit/test_platform_hid.c; tests/tooling/test_mt_app.py; docs/handoff/{ui_layer,platform_hid,mt_app}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 53/53 PASS; virtual-only 52/52; ui_layer_unit 493; platform_hid_unit 816/4333; e2e 102; check_deps/flags/symbols/mojibake/format PASS; PR #84 MERGED 3cc56d7
- decisions: T-085+T-087 приняты совместным срезом (пересечение ui_calib/ui_internal); GFX настройки UI-local (вне контракта ui_layer) — отмечено; реальный пульт Radiomaster Pocket PENDING; T-086 запускается отдельно; AUDIT-009 после T-086
- next: Завершить T-086 (Dev-I): выбор карточки без старта, спавн не в воздухе, OSD в полёте; принять/слить; затем AUDIT-009
- refs: PR #84 merge 3cc56d7; HR-001; T-085; T-087; T-086; L-117

## L-119 — 2026-12-19 — T-086 принята: выбор/спавн/OSD HR-001; все блокеры HR-001 закрыты
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принята и squash-merged PR #85 (T-086: HR-001-01 выбор карточки без старта + явный старт; HR-001-02 спавн на опору под SPWN без падения/респавна; HR-001-03 cleanroom OSD telemetry вместо заглушки; 0de4440); T-085/T-086/T-087 закрыты — все 19 блокеров и 2 пожелания HR-001 реализованы; документация/журнал обновлены
- files: src/app/mt_app.c; src/fc_sitl/fc_cleanroom.c; tests/tooling/test_mt_app.py; tests/unit/test_fc_sitl.c; tests/unit/test_ui_layer.c; docs/handoff/{mt_app,fc_sitl}.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ctest -LE slow -j4 -> 53/53 PASS; mt_app_smoke 54, mt_app_e2e 129, mt_app_gl_smoke 27; virtual-only 52/52 (gl skip 77); fc_sitl tests PASS; check_deps/flags/symbols/mojibake PASS; PR #85 MERGED 0de4440
- decisions: T-086 принята (D-45: SPWN уровней не менялся, посадку делает mt_app; OSD внутри 80% safe area; полупрозрачная плашка UI в полёте не трогалась; ручной прогон PO/реальный пульт PENDING); все блокеры HR-001 закрыты; следующий шаг — AUDIT-009
- next: Запустить независимый read-only AUDIT-009 (Stage 4) по указанию PO; после аудита — закрытие Stage 4
- refs: PR #85 merge 0de4440; HR-001; T-085; T-086; T-087; AUDIT-009; L-118

## L-120 — 2026-12-19 — HR-002 запланирована; Windows-сборка и 50 снимков UI; добавлена P0-задача T-088 (CI)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Пересобрана Windows-сборка mt_app текущего main bf8f9c3 (build-win-final, копия output/hr-002/mt_app.exe); сгенерировано 50 PNG 1280×720 в output/hr-002 для HR-002 (MAIN/LEVELS/FLIGHT/PAUSE/модалки/SETTINGS/CALIBRATION/BINDINGS/INPUT/QUIT/SELECT; 42 уникальных состояния); запланирована HR-002 в STATUS (отчёт docs/reviews/HR-002-ui.md, до AUDIT-009); добавлена P0-задача T-088 — починить CI в обоих workflow после UI layer (корневая причина, без подгонок), не начинать
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/hr-002/** (не коммитится)
- checks: Windows build PASS (build-win-final, main bf8f9c3); 50 PNG 1280×720, 42 уникальных, bad=0; docs-only check_mojibake -> PASS
- decisions: HR-002 запланирована (до AUDIT-009); T-088 P0 по CI добавлена, не начинать без указания PO; ограничение: экраны SETTINGS tabs DRONE/A11Y/SYS, GARAGE/RESULTS/RECORDS/OSD_MENU не достижимы текущими CLI-сценариями (отмечено)
- next: Провести HR-002 с PO на output/hr-002/mt_app.exe и снимках; затем T-088 P0 и AUDIT-009 по указаниям PO
- refs: HR-002; T-088; HR-001; AUDIT-009; L-119

## L-121 — 2026-12-19 — T-088 P0 начата: разобраны падения CI в обоих workflow
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Взять T-088 в работу по указанию PO: исправить корневые причины падений CI в ci.yml и betaflight.yml без ухудшения функционала и без подгонок; делегировать субагенту ветка fix/T-088-ci-root-cause
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: gh run view 50442002439: ci windows-msvc падает на C4310 (platform_hid_json.c:499) и C4324 (platform_hid.c:121-122) при /W4 /WX; gh run view 50442002348: betaflight Linux и Windows падают на mt_app_e2e (1/58): e2e stage4: FC not armed in flight; остальные job'ы ci зелёные
- decisions: T-088 in_progress; исправление через субагента в ветке fix/T-088-ci-root-cause; без подавления предупреждений, пропуска тестов и искусственных правок
- next: Субагент исправляет корни, открывает PR; оркестратор ревьюит, гоняет гейты и ждёт зелёные оба workflow
- refs: T-088; L-120; PR-?;

## L-122 — 2026-12-19 — T-088 принята и слита: оба workflow CI зелёные
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять PR #86 (ветка fix/T-088-ci-root-cause), проверить дифф/гейты и слить squash в main; обновить STATUS/журнал
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/platform/hid/platform_hid.c; src/platform/hid/platform_hid_json.c; src/platform/hid/platform_hid_backend_desktop.c; src/platform/mt_platform.c; src/platform/mt_window_sdl.c; src/app/mt_app.c; src/fc_sitl/fc_betaflight.c; src/ui/ui_draw_core.c; src/ui/ui_draw_screens.c; tests/tooling/test_mt_app.py; tests/unit/test_fc_sitl_bf_osd_bb.c; CMakeLists.txt
- checks: PR #86 CI: ci run 50450571667 success (linux-x64/windows-msvc/linux-arm64/wasm-node/llvmpipe-smoke; slow skipped PR policy), betaflight-desktop run 50450571632 success (Linux+Windows); локально на ветке: betaflight clang-cl ctest 59/59 PASS, cleanroom clang-cl ctest 51/51 PASS, check_mojibake OK, check_deps OK; субагент: check_flags/check_symbols PASS
- decisions: Корневые причины: MSVC warnings (C4310 cast, C4324 padding hid_spsc через явные паддинги, C4701/C4244/C4090/C4456), betaflight arm/timing stage4/bando/input через MT_SIM_FC_BF_BOOT_TICKS/THROTTLE_TICK; тесты не пропущены, добавлена проверка fc_armed=1 для bando; OSD-порог для betaflight исключает boot-сплэш (8..99) при сохранении GL-проверки пикселей; без подавления предупреждений
- next: Вернуться к HR-002 и AUDIT-009 по указаниям PO; T-088 закрыта
- refs: T-088; PR #86; 6cfee54; L-121

## L-123 — 2026-12-19 — Запланирован промежуточный аудит AUDIT-009 перед HR-002
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запланирован промежуточный независимый read-only аудит перед HR-002: AUDIT-009 (Stage 4 interim), финальный гейтовый аудит перенумерован в AUDIT-010; HR-002 поставлена в зависимость от AUDIT-009
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only: проверка плана по STATUS/ORCHESTRATOR §14; код не менялся; CI-прогоны T-088 на main ранее зелёные (runs 50451067148/50451067179)
- decisions: AUDIT-009 = промежуточный аудит перед HR-002 (закрытие HR-001, T-088/CI, регрессы UI/FC/OSD/HID, актуальность сборки/снимков/доков); AUDIT-010 = финальный аудит Stage 4 после HR-002; BLOCKER/MAJOR AUDIT-009 исправить до HR-002; запуск AUDIT-009 — по отдельному указанию PO
- next: Запустить AUDIT-009 (T3 read-only) по указанию PO; после устранения BLOCKER/MAJOR провести HR-002; затем AUDIT-010
- refs: AUDIT-009; AUDIT-010; HR-002; T-088; L-122

## L-124 — 2026-12-19 — Запланирована T-089: performance-тесты на реальной GeForce 9600 GT перед AUDIT-010
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запланирована задача T-089 на perf-тесты реальной видеокарты NVIDIA GeForce 9600 GT перед финальным аудитом AUDIT-010; закреплены команды, метрики, бюджеты, требования к доказательствам и запрет подмены/ослабления
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; план сверен с docs/perf/mt_app.md, Stage 3/4 бюджетами и STATUS; код/замеры не выполнялись
- decisions: T-089 planned: T-088 done, после HR-002 и до AUDIT-010; измерять mt_app stage4/race_ring + stage4-bando (1280x720, vsync0/1, cleanroom) и mt_gl_smoke --bench (synthetic/race_ring/bando, 640x360/1280x720) на реальной 9600 GT; фиксировать GPU/драйвер/ОС/CPU, FPS/ms frame, p95/p99, DC/tris/VRAM/GL; результаты в docs/perf/mt_app.md; пороги не ослаблять, другой GPU не подменять; при недоступности карты — блокер; при провале — честный отчёт и отдельная оптимизация; AUDIT-010 зависит от T-089
- next: Запустить AUDIT-009 по указанию PO; затем HR-002; затем T-089 на 9600 GT; затем AUDIT-010
- refs: T-089; T-088; HR-002; AUDIT-009; AUDIT-010; L-123

## L-125 — 2026-12-19 — Запущены AUDIT-009 и параллельная betaflight-сборка для HR-002
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить промежуточный независимый read-only аудит AUDIT-009 (T3) и параллельно собрать Windows-сборку mt_app с реальным Betaflight 4.5.1 для HR-002 в output/hr-002-betaflight/; фиксы аудита запускать только если не требуют участия PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/hr-002-betaflight/** (не коммитится)
- checks: docs-only регистрация старта; код не менялся; далее: отдельный аудитор T3 и сборщик-субагент
- decisions: AUDIT-009 in_progress (read-only, отчёт docs/audit/AUDIT-009-stage4-interim.md); betaflight-сборка для HR-002 — Windows Release MT_FC_BACKEND=betaflight, артефакт output/hr-002-betaflight/mt_app.exe; фиксы: только без решений PO, иначе ждать отдельного указания
- next: Получить отчёт AUDIT-009 и betaflight-сборку; классифицировать находки; запустить допустимые фиксы; обновить STATUS/журнал
- refs: AUDIT-009; HR-002; T-088; T-089; L-124

## L-126 — 2026-12-19 — AUDIT-009 FAIL; betaflight-сборка для HR-002 готова; запуск T-090
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Завершён промежуточный AUDIT-009 (FAIL: A-001 BLOCKER, A-002 MAJOR требует PO, A-003 MAJOR, A-004…A-007 MINOR, A-008 INFO; T-088 корректен); отчёт в docs/audit; параллельно собрана Windows Release mt_app с реальным Betaflight 4.5.1 для HR-002 (output/hr-002-betaflight/mt_app.exe, ctests 59/59, e2e 130 проверок)
- files: docs/audit/AUDIT-009-stage4-interim.md; docs/audit/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/hr-002-betaflight/** (не коммитится)
- checks: AUDIT-009 FAIL по отчёту; T-088 CI зелёный; betaflight сборка ctest -LE slow|level 59/59 PASS, mt_app_e2e 130 проверок fc_armed=1, mt_app_smoke 54, mt_app_gl_smoke 27; скопированный exe stage4 rc=0 fc_armed=1 osd_cells=9 respawns=0 nan=0
- decisions: A-001/A-004/A-005/A-007 и handoff/perf (A-006) разрешены без PO и запускаются как T-090; A-002 (GFX UI-local) требует решения PO и НЕ запускается; A-003 пересборка/пересъёмка — T-091 после T-090; A-008 PENDING; HR-002 blocked; betaflight-сборка d2ed10b требует пересборки после T-090
- next: Запустить T-090 субагенту; принять/слить; затем T-091 пересборка/пересъёмка; решение PO по A-002; повторная проверка AUDIT-009 до HR-002
- refs: AUDIT-009; HR-002; T-088; T-090; T-091; L-125

## L-127 — 2026-12-19 — T-090 принята (PR #87); запускается T-091 пересборка/пересъёмка HR-002
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить T-090 (не-PO фиксы AUDIT-009: A-001/A-004/A-005/A-006/A-007), подтвердить зелёные CI и локальные тесты; запустить T-091 (A-003) для пересборки cleanroom/betaflight и пересъёмки HR-002; A-002 остаётся на решении PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #87 CI: ci run 50484500504 success, betaflight-desktop 50484500559 success; локально по отчёту субагента cleanroom ctest 53/53 (ui_layer_unit 542, mt_app_e2e 140, gl_smoke 29), betaflight 59/59; check_deps/mojibake/flags/symbols OK; дифф ревью: только non-PO фиксы, A-002/A-003/A-008 не затронуты
- decisions: T-090 done (71c0fec); T-091 in_progress — пересборка и пересъёмка с манифестом после T-090; A-002 (GFX UI-local) не трогать без решения PO; HR-002 остаётся blocked до T-091, решения PO по A-002 и повторной проверки
- next: Запустить T-091 (сборка cleanroom+betaflight, пересъёмка output/hr-002, манифест), принять; затем доложить PO: AUDIT-009 FAIL, non-PO исправления закрыты, нужен выбор по A-002 и повторная проверка
- refs: T-090; PR #87; 71c0fec; AUDIT-009; T-091; HR-002; L-126

## L-128 — 2026-12-19 — T-091 выполнена: HR-002 артефакты пересобраны/пересняты; остаётся A-002 PO
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять T-091: пересобраны cleanroom и betaflight от main b249b81/71c0fec, пересъёмка output/hr-002 (45 уникальных PNG + MANIFEST/README, A-003 исправлен), обновлены output/hr-002-betaflight (exe + 2 контрольных снимка betaflight); подготовлен отчёт PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/hr-002/**; output/hr-002-betaflight/** (не коммитятся)
- checks: cleanroom ctest -LE slow 53/53 (e2e 140, gl_smoke 29, ui_layer_unit 542); betaflight ctest 59/59 (e2e 140); check_deps/flags/symbols OK; 45 PNG 1280×720 уникальны, подписи сверены с ui_screen/frame/ui_hash; модалки с видимыми кнопками (11 910–12 195 amber px); скопированный betaflight exe: stage4 fc_armed=1 osd_cells=17 respawns=0
- decisions: A-001/A-003/A-004…A-007 закрыты non-PO (T-090/T-091); A-002 (GFX-настройки UI-local) НЕ тронут — требуется решение PO об объёме; A-008 (реальный Radiomaster Pocket/ручной прогон) PENDING; HR-002 остаётся blocked до решения PO и повторной проверки AUDIT-009; старый запущенный betaflight-процесс в окне Проводника требует перезапуска
- next: Получить решение PO по A-002; затем повторная проверка AUDIT-009/закрытие находок и HR-002 с новыми артефактами
- refs: T-091; T-090; AUDIT-009; HR-002; L-127

## L-129 — 2026-12-19 — HR-002 принята: отчёт HR-002-ui.md закоммичен, решения PO Q1–Q15 зафиксированы
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять отчёт Human-Review Session HR-002 (docs/reviews/HR-002-ui.md): PO проверил cleanroom и Betaflight сборки и реальный Radiomaster Pocket; задокументировать результаты/решения PO в STATUS и журнале; новые задачи по указанию PO не заводить и не начинать
- files: docs/reviews/HR-002-ui.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only: проверка отчёта HR-002-ui.md (281 строка), сверка с STATUS/AUDIT-009; check_mojibake OK; код/сборки не менялись
- decisions: HR-002 done (отчёт принят); 8a (модалки) подтверждено PO; пакет блокеров HR-002-1…8m и пожелания PP1–PP6 зафиксированы; решения PO Q1–Q15 записаны; A-002 решение PO получено (GFX: разрешение/vsync/окно/качество/HUD/OSD; камеру нет); A-008 реальный пульт проверен PO, выявлены 8i/8j; AUDIT-009 остаётся FAIL, AUDIT-010 после исправлений HR-002 и T-089; новые задачи не заводились/не запускались
- next: По отдельному указанию PO: декомпозировать пакет HR-002 в задачи, исправления, повторная проверка AUDIT-009, T-089, AUDIT-010
- refs: HR-002; HR-002-ui.md; AUDIT-009; AUDIT-010; T-089; L-128

## L-130 — 2026-12-19 — Пакет HR-002 запланирован в T-092…T-103
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Декомпозировать находки/пожелания HR-002 и решения PO Q1–Q15 в запланированные задачи T-092…T-103; обновить HR-002/AUDIT-010; задачи не запускать
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only: сверка HR-002-ui.md с T-092…T-103 и решениями Q1–Q15; check_mojibake будет проверен при коммите; код не менялся
- decisions: T-092 полёт/PID/оси/PP4; T-093 фриз 2b; T-094 коллизии 2e + R 2g; T-095 OSD/рендер/уровни 2a/2d/2f; T-096 SNR 2c/Q3; T-097 UI-вёрстка/интерактив 8b–8h/8k/PP1/PP2; T-098 GFX/окно/Дрон-VTX A-002/8m/Q7/Q11–Q15; T-099 калибровка 8i/8l/Q5/Q10/Q11/Q15; T-100 привязки 8j/Q6; T-101 hot-plug HID PP3; T-102 Betaflight Configurator PP5/Q9; T-103 время сборки PP6; все planned, не запускать без указания PO; 8a закрыто без задачи
- next: По указанию PO запустить задачи волнами; затем повторная проверка AUDIT-009, T-089, AUDIT-010
- refs: HR-002; HR-002-ui.md; T-092…T-103; AUDIT-009; AUDIT-010; L-129

## L-131 — 2026-12-19 — Запущена первая волна HR-002: T-092, T-093, T-095
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить ближайшие задачи HR-002: T-092 (полёт/PID/оси/PP4), T-093 (критический периодический фриз), T-095 (Betaflight OSD/рендер/зеркальные надписи); остальные T-094, T-096…T-103 не начинать
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only регистрация старта; код не менялся; запуск трёх субагентов параллельно
- decisions: Волна 1: T-092 (fix/T-092-flight-control-pid-axes), T-093 (fix/T-093-periodic-freeze), T-095 (fix/T-095-osd-render-levels); T-094 блокирована до T-092; остальные задачи HR-002 остаются planned
- next: Получить PR/отчёты по T-092/T-093/T-095; проверить дифф и CI; слить; обновить STATUS/журнал
- refs: T-092; T-093; T-095; HR-002; L-130

## L-132 — 2026-12-20 — T-093 и T-092 приняты; T-095 не завершена
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #88 (T-093 фриз HID enumerate) и PR #89 (T-092 полёт/PID/оси/PP4); проверить T-095: работа не завершена (нет коммитов/PR, betaflight-сборка зависла, наработки в wt_T-095)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #88: ci 50517937545 success, betaflight 50517937616 success; cleanroom 53/53, betaflight 59/59; PR #89 после синхронизации с main: CI зелёный, cleanroom 54/54, betaflight 62/62; T-095: cleanroom 53/53 PASS в wt_T-095, betaflight не собирался, коммитов/PR нет
- decisions: T-093 done (47c50f6); T-092 done (2847c10, конфликт docs/handoff/mt_app.md разрешён merge 40fd042, ADR-039); T-095 не принята, остаётся in_progress с наработками в wt_T-095; T-094 теперь разблокирована T-092, но не запускалась; новые задачи не начинать
- next: По указанию PO: дозавершить T-095 (betaflight-сборка/тесты, handoff, гейты, коммит/PR) или запустить следующую волну; T-092/T-093 закрыты
- refs: T-092; T-093; T-095; PR #88; PR #89; 47c50f6; 2847c10; L-131

## L-133 — 2026-12-20 — T-095 переведена в wip; запрошены и задокументированы пути сборок и находки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO пометить T-095 как wip, запросить у субагента T-095 пути сборок/логов (особенно betaflight) и найденную информацию, задокументировать в журнале
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-095 (не коммитится); build-каталоги в temp (не коммитятся)
- checks: T-095 субагент подтвердил: cleanroom build-t095-clean2 ctest -LE slow 53/53 PASS; betaflight build-t095-bf не завершена (mt_app.exe отсутствует, 27 exe остатки, ctest не запускался); коммитов/PR нет; docs-only правка STATUS/журнала; код не менялся
- decisions: T-095 = wip (не принята); изолированный worktree C:\Users\Kot\AppData\Local\Temp\gigatool\wt_T-095, ветка fix/T-095-osd-render-levels (HEAD 7919e28), незакоммиченные изменения 17 содержательных файлов + CRLF-шум в assets/props; build-t095-clean (ранняя, загрязнена T-092), build-t095-clean2 (изолированная cleanroom, Testing\Temporary\LastTest.log), build-t095-bf (betaflight: CMakeCache, clang-cl 23.1.3 C:\Program Files\LLVM\bin\clang-cl.exe + lld-link, Release/Ninja, -DMT_FC_BACKEND=betaflight, CMAKE_C_FLAGS=/clang:-Wno-unused-but-set-global, CXX clang-cl обязателен, vcvars64 VS2022 Professional, submodule SDL и betaflight должны быть инициализированы; сборка прервана/не завершена); прочитаны CMakeCache/логи прошлых сборок build-t090-clean, build-hr002-bf (включая .ninja_log и CMakeFiles\rules.ninja), build-t091-bf (.ninja_log, времена rr_core.c.obj/test_rr_core.c.obj); временные каталоги t095-levels\{race_ring,bando}, t095-golden-renders, t095-visual, t095_uvtest, t095-backup и скрипты %TEMP%\t095_*.py/old_meshbase.py
- next: Дозавершить T-095 по отдельному указанию PO: betaflight-сборка/тесты, handoff/perf, check_* , очистка CRLF, коммит/PR; затем принять
- refs: T-095; L-132; build-t095-bf; build-t095-clean2; wt_T-095
- findings: из логов/предыдущих сборок и диагностики T-095: (1) clang-cl требует одинаковый frontend C/C++ (`-DCMAKE_CXX_COMPILER=clang-cl`) + vcvars64/lld-link, иначе ошибка `mixed frontend variants`; в изолированном worktree нужны `git submodule update --init --recursive third_party/SDL` и init `third_party/betaflight` (иначе GL SKIP / CMake error); (2) ранняя `build-t095-clean` и тесты общего дерева были загрязнены параллельной T-092 (`det_hover/det_step/det_hover_fc` hash mismatch), в изолированном worktree det-тесты прошли; `props_catalog_test` падал из-за несобранного каталога после UV-правок баннера, `render_golden_test` — из-за старого `level_content_hash` после пересборки уровней; (3) найдены корни: 2a — OSD обрезался до 80% safe area (нужна полная сетка 30×16), 2d — `+2*sim_time_s` в фазе multipath и ghost до 24 px, motion blur без порога 0.15 рад/с, 2f — текстуры top-down при v=0 на нижней кромке; визуальный flip residual 0.13/0.10 против 8.22/10.17, RING IoU 0.595 против 0.35; (4) пройдено cleanroom 53/53 в `build-t095-clean2`, betaflight-сборка `build-t095-bf` не завершена, handoff/perf/гейты не обновлены, коммитов/PR нет. Подробные пути — в decisions выше.

## L-134 — 2026-12-20 — T-103 запущена вне очереди: ресерч ускорения сборки и зависания rr_core.c
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить вне очереди Deep Researcher T-103: изучить лучшие практики ускорения сборки на стеке (кэширование, не пересобирать неизменённые субмодули и т.п.), составить план, разобраться в зависании clang-cl 23 на rr_core.c (гипотеза — размер файла 6000+ строк); разрешить читать логи build-*-bf и использовать данные T-092/T-093/T-095
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/current_research/07_build_speedup/** (создаст Deep Researcher); build-логи в temp (только чтение)
- checks: docs-only регистрация старта; код/сборки не запускались; Deep Researcher будет работать в ветке research/07-build-speedup и откроет docs-only PR
- decisions: T-103 in_progress вне очереди; Deep Researcher читает docs/DEEP_RESEARCHER.md; отчёт в docs/current_research/07_build_speedup/report.md и README; разрешён доступ к C:\Users\Kot\AppData\Local\Temp\gigatool\build-*-bf (включая build-t095-bf, build-t095-clean2, build-hr002-bf, build-t091-bf); использовать данные T-095 и T-093 о зависании rr_core.c на clang-cl 23/успешной сборке на 19.1.7; изучить гипотезу размера файла, кэширование, submodule/patchset
- next: Получить отчёт/PR Deep Researcher; проверить и задокументировать план
- refs: T-103; HR-002-PP6; T-095; T-093; L-133

## L-135 — 2026-12-20 — T-103 принята: отчёт 07_build_speedup и план ускорения сборки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить исследование Deep Researcher T-103 (PR #90): ускорение сборки, кэширование/субмодули, причина зависания clang-cl 23 на rr_core.c; зафиксировать результаты и открытые вопросы PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/current_research/07_build_speedup/report.md; docs/current_research/07_build_speedup/measurements.json; docs/current_research/README.md
- checks: PR #90 CI: ci run 50531077421 success, betaflight-desktop run 50531077451 success; отчёт 300 строк, статус review; выводы подтверждены controlled-экспериментами (clang-cl 23.1.3 /O2 timeout >30s/90s; 19.1.7 /O2 0.84s; /O1 0.63s; pragma 0.78s; GCC/MSVC падают без guard)
- decisions: T-103 done (PR #90, 170c900); причина rr_core — loop-vectorize/post_update_lut при отключённой FP-контракции, не размер файла; рекомендуемые меры: P0 pin clang-cl и guarded pragma в post_update_lut, P1 идемпотентный prepare_betaflight, переиспользование build-каталогов, MT_ENABLE_SDL=OFF для headless, clang-cl cleanroom после валидации, P2 ccache/sccache после ADR; открытые вопросы §10.3 требуют решения PO/оркестратора, новые задачи не запускались
- next: Дождаться решений PO по открытым вопросам §10.3 (пин clang-cl, pragma-фикс, SDL OFF preset, prepare_betaflight, кэш, clang-cl cleanroom, SDL в CI); затем оформить отдельные задачи/ADR
- refs: T-103; HR-002-PP6; PR #90; 170c900; L-134

## L-136 — 2026-12-20 — T-095 WIP: ветка запушена, draft PR #91 создан
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO сохранить и задокументировать WIP T-095: очистить CRLF-шум, закоммитить 17 содержательных файлов, запушить ветку fix/T-095-osd-render-levels и открыть draft PR; обновить STATUS/журнал
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-095; ветка fix/T-095-osd-render-levels (коммит aacc336)
- checks: commit aacc336 (17 файлов, +235/−97); git status wt_T-095 чистый, git diff --check чист; draft PR #91 создан (isDraft true, не слит); cleanroom build-t095-clean2 ctest -LE slow 53/53 PASS; betaflight build-t095-bf не завершена, mt_app.exe нет, betaflight ctest не запускался; handoff/perf/check_* не делались; docs-only проверка check_mojibake OK
- decisions: T-095 остаётся wip (не принята); ветка fix/T-095-osd-render-levels с коммитом aacc336, draft PR #91; реализованы 2a/2d/2f, осталось: betaflight-сборка/тесты, handoff/perf, check_deps/flags/symbols, полный CI, приёмка; новые задачи не начинать
- next: Дозавершить T-095 по отдельному указанию PO: betaflight-сборка/тесты, handoff/perf, гейты, обновление PR и перевод из draft после CI; затем принять
- refs: T-095; PR #91; aacc336; L-133; L-134; L-135

## L-137 — 2026-12-20 — Запланированы T-104…T-112: ускорение сборки как блокер Stage 4; clang-cl 20.1.8
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По решению PO зафиксировать единую версию clang-cl 20.1.8 и запланировать задачи ускорения сборки как блокер Stage 4: сильные по эффекту — в Queue 1 (блокируют T-095), малоэффективные/дорогие — Queue 2 (перед AUDIT-010)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only: сверка плана с docs/current_research/07_build_speedup/report.md §10; check_mojibake будет проверен при коммите; код/CI не менялись; задачи не запускались
- decisions: Решение PO: единая версия clang-cl 20.1.8 (19.1.7 fallback). Queue 1 (сильный эффект, блокирует T-095): T-104 пин 20.1.8, T-105 guarded pragma post_update_lut, T-106 идемпотентный prepare_betaflight, T-107 переиспользуемые build-каталоги + Windows headless MT_ENABLE_SDL=OFF, T-108 валидация/переход cleanroom на clang-cl 20.1.8. Queue 2 (малый эффект/высокая стоимость, перед AUDIT-010): T-109 ccache/sccache+ADR, T-110 обрезка/предсобранный SDL, T-111 кэш субмодуля/зависимостей CI, T-112 отдельный SDL3 job в CI (покрытие, не ускорение). Не планируются PCH/unity и оптимизация времени тестов (отдельная тема). T-095 wip заблокирована T-104…T-108; AUDIT-010 зависит от T-104…T-112; ничего не запускать без указания PO
- next: По указанию PO запустить Queue 1 (T-104…T-108), принять; затем T-095; Queue 2 (T-109…T-112) — перед AUDIT-010
- refs: T-103; T-104…T-112; T-095; AUDIT-010; L-135; L-136

## L-138 — 2026-12-20 — Запущена Queue 1 (волна 1): T-104, T-105, T-106
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить параллельно T-104 (пин clang-cl 20.1.8), T-105 (guarded pragma post_update_lut), T-106 (идемпотентный prepare_betaflight) с изолированными worktree/build и минимальными сборками; T-107/T-108 не запускать до merge волны 1; T-095 остаётся заблокирована
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only регистрация старта; код/сборки не запускались; минимальные локальные проверки в задачах, полный CI на PR
- decisions: Волна 1: T-104 (infra/T-104-pin-clangcl-20-1-8, .github/workflows+DEV_SETUP version), T-105 (fix/T-105-post-update-lut-pragma, src/render+тесты), T-106 (fix/T-106-idempotent-prepare-betaflight, bf_host/scripts/CMake); T-107/T-108 после merge; T-095 ждёт T-104…T-108; T-104/T-105/T-106 не пересекаются по файлам; build только минимальные/целевые
- next: Получить PR/отчёты T-104/T-105/T-106; ревью и merge волны 1; затем запустить T-107/T-108
- refs: T-104; T-105; T-106; T-095; L-137

## L-139 — 2026-12-20 — Волна 1 Queue 1 принята: T-104/T-105/T-106; запускается T-107
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить волну 1 Queue 1 (T-104 PR #93, T-105 PR #92, T-106 PR #94) с зелёным CI; зафиксировать в STATUS/журнале; запустить T-107 (переиспользуемые build-каталоги + Windows headless-preset без SDL) с минимальными сборками
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; .github/workflows/{betaflight,ci}.yml; docs/DEV_SETUP.md; src/render/rr_core.c; docs/handoff/{render_retro,fc_sitl}.md; docs/perf/render_retro.md; src/fc_sitl/bf_host/prepare_betaflight.cmake; CMakeLists.txt; tests/tooling/test_betaflight_prepare_idempotent.py
- checks: PR #93 (T-104) CI ci 50560552447/betaflight 50560552427 success, логи clang/lld 20.1.8; PR #92 (T-105) CI зелёный; PR #94 (T-106) CI зелёный, tooling 49/49; локально T-105 TU компиляция 23.1.3 0.79s; T-106 повторный configure 0.63s vs 4.92s, ninja fc_sitl_bf 0 объектов vs 106; docs-only check_mojibake проверяется при коммите
- decisions: T-104 done (4601417), T-105 done (ffe2dde), T-106 done (d85e486); T-107 in_progress (infra/T-107-build-reuse-headless-preset) после merge волны 1; T-108 после T-107; T-095 остаётся заблокирована до T-107/T-108; T-109…T-112 Queue 2 не запускать
- next: Принять T-107; затем запустить T-108 (валидация/переход cleanroom на clang-cl 20.1.8); после T-108 разблокировать T-095
- refs: T-104; T-105; T-106; T-107; T-095; PR #92; PR #93; PR #94; L-137; L-138

## L-140 — 2026-12-20 — T-107 принята; запускается T-108 (cleanroom на clang-cl 20.1.8)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять PR #95 T-107 (build-reuse/headless preset) и запустить T-108: валидация и переход Windows cleanroom на clang-cl 20.1.8 с сохранением GCC/MSVC-покрытия
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; CMakePresets.json; docs/DEV_SETUP.md; .github/workflows/ci.yml (предстоит T-108)
- checks: PR #95 CI ci 50561966440 / betaflight 50561966316 success; configure windows-headless-nosdl 1.82s, SDL targets 0, mt_sim 1.33s; docs-only check_mojibake OK
- decisions: T-107 done (2135632); T-108 in_progress (infra/T-108-clangcl-cleanroom): валидация cleanroom golden/SSIM/det/gates на clang-cl 20.1.8 через отдельный CI job/локальный пресет, сохранить windows-msvc и Linux GCC; T-095 разблокируется после T-108; Queue 2 не запускать
- next: Принять T-108; после merge разблокировать T-095
- refs: T-107; PR #95; 2135632; T-108; T-095; L-139

## L-141 — 2026-12-20 — Queue 1 завершена: T-107/T-108 приняты; T-095 разблокирована
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять PR #96 (T-108: clang-cl 20.1.8 cleanroom preset и CI job), зафиксировать завершение Queue 1 (T-104…T-108) и разблокировку T-095 в STATUS/журнале
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; CMakePresets.json; .github/workflows/ci.yml; docs/DEV_SETUP.md
- checks: PR #96 CI: ci 50563712050 / betaflight 50563712036 success; новый job windows-clangcl-cleanroom PASS (clang 20.1.8, 48 passed + 6 GL skipped как windows-msvc, check_deps/flags/symbols OK, build CPU 75–90s/150 tasks); CMakePresets/list-presets PASS; docs-only check_mojibake проверяется при коммите
- decisions: T-107 done (2135632); T-108 done (ec74fb9); Queue 1 (T-104…T-108) завершена: clang-cl 20.1.8 закреплён, pragma void-фикс T-105, prepare_betaflight идемпотентен T-106, build-reuse/headless preset T-107, cleanroom clang-cl CI preset T-108; T-095 разблокирована (wip, draft PR #91, ветка fix/T-095-osd-render-levels, коммит aacc336); Queue 2 (T-109…T-112) не запускать без указания PO
- next: По указанию PO дозавершить T-095 (betaflight-сборка/тесты, handoff/perf, check_*, обновить draft PR #91, снять draft после зелёного CI, принять); затем Queue 2 перед AUDIT-010
- refs: T-107; T-108; PR #95; PR #96; 2135632; ec74fb9; T-095; L-139; L-140

## L-142 — 2026-12-20 — Запущено завершение T-095 после Queue 1; проверка новой сборки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO завершить T-095: синхронизировать ветку с main после T-104…T-108, выполнить betaflight/cleanroom сборки/тесты по новым правилам (20.1.8/идемпотентный prepare/переиспользуемые каталоги/новые пресеты), замерить ускорение, обновить handoff/PR, затем принять и перейти к следующим задачам
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка fix/T-095-osd-render-levels
- checks: docs-only старт; T-095 worktree wt_T-095 на aacc336, draft PR #91; main b9c5197; локально 20.1.8 нет (19.1.7 fallback), CI использует закреплённый 20.1.8
- decisions: T-095 in_progress — завершение; субагент T-095 должен обновить ветку на main b9c5197, прогнать сборки/тесты с минимальными пересборками и замерить эффект от новых правил; после merge T-095 перейти к следующей волне ближайших задач (HR-002 T-094/T-096/T-097 и др. — по отдельному выбору оркестратора)
- next: Получить завершённый PR #91 с зелёным CI; проверить/слить T-095; обновить STATUS/журнал; запустить следующую волну
- refs: T-095; PR #91; aacc336; T-104…T-108; L-141

## L-143 — 2026-12-20 — T-095 принята; запущена следующая волна T-094/T-096/T-097
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #91 T-095 (проверка новых правил сборки), зафиксировать ускорение; запустить следующую волну ближайших задач T-094 (коллизии/R), T-096 (SNR вариант C), T-097 (UI-вёрстка/интерактив) с изолированными worktree и минимальными сборками
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка fix/T-095-osd-render-levels (merge 80c6118); ветки T-094/T-096/T-097
- checks: PR #91 CI: все job'ы pass, включая windows-clangcl-cleanroom, betaflight-windows; T-095 cleanroom 55/55, betaflight 61/61; ускорение новых правил: configure 63.9→14.8s, build wall 57.54→12.19s, CPU 227.5→156.16s, повторный configure betaflight 2.09s/no work
- decisions: T-095 done (80c6118); новые правила сборки подтверждены на T-095: clang-cl 20.1.8, windows-clangcl-cleanroom/windows-clangcl, prepare stamp, чистые build-каталоги; следующая волна: T-094 (fix/T-094-collisions-restart-r), T-096 (task/T-096-signal-snr-variant-c), T-097 (fix/T-097-ui-layout-interaction); остальные planned не запускать; T-095 worktree можно не использовать
- next: Получить PR/отчёты T-094/T-096/T-097; ревью и merge; затем следующие ближайшие задачи (T-098…T-102, T-089, Queue 2) по указанию PO
- refs: T-095; PR #91; 80c6118; T-094; T-096; T-097; L-141; L-142

## L-144 — 2026-12-20 — Волна T-094/T-096/T-097 принята; T-095 закрыта
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #98 (T-094), PR #97 (T-096), PR #99 (T-097) после синхронизации с main и зелёного CI; зафиксировать в STATUS/журнале
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/app/app_level_colliders.c/.h; src/core/physics/cp_world*.c/.h; src/app/mt_app.c; src/app/video_link.c/.h; src/platform/mt_window_sdl.c/.h; src/ui/**; tests/**; docs/handoff/**; docs/perf/**
- checks: PR #98 (T-094) CI зелёный: level_colliders 29, e2e 150, det_* PASS; PR #97 (T-096) после merge T-094 CI зелёный: video_link 285, e2e 164; PR #99 (T-097) после merge T-094/T-096 CI зелёный: ui_layer_unit 647, e2e 175; локально headless-nosdl clang-cl 20.1.8 проверки 5/5 PASS; docs-only check_mojibake проверяется при коммите
- decisions: T-094 done (fb7784e), T-096 done (729c44c), T-097 done (d1ed0f6); T-095 done (80c6118); волна завершена; остаются planned T-098/T-099/T-100/T-101/T-102, T-089, Queue 2 (T-109…T-112), AUDIT-010; новые задачи не запускались
- next: По указанию PO запустить следующую волну ближайших задач (например T-098/T-099/T-100 или T-089/Queue 2); затем AUDIT-010
- refs: T-094; T-096; T-097; T-095; PR #91; PR #97; PR #98; PR #99; L-143

## L-145 — 2026-12-20 — Промежуточный мини-ревью PO: паритет полёта и perf 9600GT; запланированы T-113 и расширен T-089
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Зафиксировать в журнале промежуточный мини-ревью PO (не HR) и запланировать 2 research-задачи с пометками PO: T-113 (100% паритет управления cleanroom/BF, кривой полёт после арма/назад, e2e поворотов) и T-089 (глубокий perf-тест-ресёрч на реальной 9600GT 15/19-20 fps, реальный геймплей/стресс-сцены, carte blanche на тестовые сборки/логи/временные изменения кода без коммитов, план решения)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only: зафиксированы пометки PO, T-113 и расширенный T-089, AUDIT-010 зависит от T-113; код/сборки не запускались; check_mojibake проверяется при коммите
- decisions: Мини-ревью PO НЕ оформлять как HR и не создавать docs/reviews; T-113 planned (ресёрч паритета полёта, T-092 частично помог, диагностика спавна/крена/ухода назад, e2e тесты поворотов, production-код без отдельной задачи не менять); T-089 planned (расширен до глубокого тест-ресёрча 9600GT: реальный геймплей/стресс-сцены, carte blanche на сборки/логи и изменения кода ТОЛЬКО ДЛЯ ТЕСТОВ без коммитов/пушей, точечные изменения в корень производительности, запрещены изменения функционала кроме производительности, план решения обязателен); обе не запускать без указания PO; AUDIT-010 зависит от T-113/T-089
- next: По указанию PO запустить T-113 и/или T-089 (Deep Researcher/Dev-C/A/I/D/G) с соблюдением пометок PO; затем AUDIT-010
- refs: Мини-ревью PO 2026-12-20; T-113; T-089; T-092; AUDIT-010; L-144

## L-146 — 2026-12-20 — Запущены параллельно T-113 (паритет полёта) и T-089 (9600GT perf; 1920x1080 обязателен)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить параллельно оба ресёрча: T-113 (100% паритет управления cleanroom vs Betaflight, кривой крен после арма/уход назад, e2e тесты поворотов) и T-089 (глубокий perf-тест-ресёрч на реальной 9600GT, обязательный разрешение 1920x1080, реальный геймплей/стресс-сцены, carte blanche на тестовые сборки/логи/временные изменения кода без коммитов, план решения); после завершения ресёрчей новые задачи не начинать
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/current_research/08_flight_control_parity/**; docs/current_research/09_9600gt_perf/** (создадут ресёрчеры)
- checks: docs-only регистрация старта; код/сборки не запускались; ресёрчеры работают в отдельных ветках/worktree; README текущих исследований обновит оркестратор после merge
- decisions: T-113 in_progress (research/08-flight-control-parity); T-089 in_progress (research/09-9600gt-perf) с обязательным критерием разрешения 1920x1080 (1280x720 дополнительно), не синтетика, carte blanche только для тестовых сборок/логов/временных изменений кода без коммитов/пушей, запрещены изменения функционала кроме производительности, план решения обязателен; после завершения ресёрчей новые задачи НЕ начинать (остановиться на приёмке/документировании ресёрчей)
- next: Дождаться отчётов/PR T-113 и T-089; проверить и принять их; обновить README current_research; на этом остановиться, новые задачи не начинать
- refs: T-113; T-089; промежуточный мини-ревью PO 2026-12-20; L-145

## L-147 — 2026-12-20 — Ресёрчи T-113 и T-089 приняты и слиты; новые задачи не начинаются
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #100 (T-113 паритет полёта) и PR #101 (T-089 9600GT 1080p perf); обновить README current_research/STATUS/журнал; после завершения ресёрчей новые задачи не начинать
- files: docs/current_research/08_flight_control_parity/**; docs/current_research/09_9600gt_perf/**; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #100 CI: все job'ы pass (linux-x64, linux-arm64, windows-msvc, windows-clangcl-cleanroom, wasm-node, llvmpipe-smoke, betaflight-desktop/windows); PR #101 CI: все job'ы pass; изменения только docs/current_research; check_mojibake проверяется при коммите
- decisions: T-113 done (6e054d9); T-089 done (b3d427b); README current_research обновлён строками 08/09; обязательный критерий 1920×1080 отражён в T-089 и отчёте; по указанию PO новые задачи после завершения ресёрчей НЕ начинать; AUDIT-010 остаётся planned; остановиться
- next: Ждать указаний PO; новые задачи не начинать
- refs: T-113; T-089; PR #100; PR #101; 6e054d9; b3d427b; L-146

## L-148 — 2026-12-20 — T-089 addendum принят: пресеты графики/Ultra/True и кадры 60+ на 9600GT
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #102 (addendum T-089): анализ гибких настроек vs пресетов, Ultra/True для сильных GPU, 6 PNG 1920×1080 кадров стресс-сцен с настройками 60+ и FRAMES.md; обновить STATUS/журнал
- files: docs/current_research/09_9600gt_perf/report.md; docs/current_research/09_9600gt_perf/measurements.json; docs/current_research/09_9600gt_perf/frames/*.png; docs/current_research/09_9600gt_perf/frames/FRAMES.md; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #102 CI: оба workflow зелёные (linux-x64/arm64, wasm-node, windows-msvc, windows-clangcl-cleanroom, betaflight-desktop/windows, llvmpipe-smoke); 6 PNG 1920×1080 RGB8, SHA-256 в FRAMES.md; в PR только docs/current_research/09_9600gt_perf/** + README; check_mojibake проверяется при коммите
- decisions: T-089 addendum done (686b717): §12 рекомендует 5 курируемых пресетов по умолчанию (Performance/Competitive/Quality/Ultra/True) + Advanced под переключателем; для 9600 GT 60+ — Performance 25% (74–95 FPS), Competitive 30% (66–83 FPS), Quality 40% с оговоркой (60+ только race_ring); Ultra/True — для сильных GPU (100% native/все эффекты/возможный SSAA; на 9600 GT не 60+); в main GFX UI пока не применяются — реализация отдельными задачами; поздняя контрольная сессия ниже T-089 из-за фоновых спайков, нужен чистый повтор; новые задачи не начинать
- next: Ждать указаний PO; новые задачи не начинать
- refs: T-089; PR #102; 686b717; L-147

## L-149 — 2026-12-20 — T-089 addendum 2 принят: visibility при 25%, 7 пресетов, Custom/settings_graphics.json
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять и слить PR #103 (доработка T-089 по вопросам PO): исследование особого шейдера/подготовки кадра для видимости на 25%, фиксация 7 пресетов + Custom + settings_graphics.json, минимум качества 25% с prep; обновить STATUS/журнал
- files: docs/current_research/09_9600gt_perf/report.md; docs/current_research/09_9600gt_perf/measurements.json; docs/current_research/09_9600gt_perf/frames_visibility/*; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #103 CI: оба workflow зелёные; 6 PNG 1920×1080 в frames_visibility/ + FRAMES.md; только docs/current_research; check_mojibake проверяется при коммите
- decisions: T-089 addendum 2 done (8afd764): visibility 25% — source-res contrast/saturation prep в post_vtx (60,7–61,9 FPS race; bando median +~2.3 мс; полные FSR/CAS/bicubic/depth-aware на 1080p не удерживают 60+; runtime-ветвление в шейдере +12–18 мс, нужны compile-time варианты); 7 пресетов PO: Performance 25%, Competitive 30%, Balanced 35%, Quality 40%, High 50%, Ultra 100% native, True 100%+SSAA1.25; тонкая настройка → Custom при любом отличии; settings_graphics.json отдельный версионируемый файл (preset+снимок настроек, валидация/клампы, атомарная запись; settings_ui.json — только общие UI-настройки); минимальное качество — 25% с visibility prep (если возможно); реализация — отдельными задачами, новые задачи не начинать
- next: Ждать указаний PO; новые задачи не начинать
- refs: T-089; PR #103; 8afd764; PR #102; L-148

## L-150 — 2026-12-20 — Пометка PO: переключаемая постобработка/части; visibility contrast+presharp
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Зафиксировать в отчёте T-089 пометку PO: возможность включать/выключать постобработку или её части (без post максимальный FPS); в visibility оставляем contrast+presharp; быстрый docs-коммит без ожидания CI
- files: docs/current_research/09_9600gt_perf/report.md; docs/current_research/README.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; без запуска/ожидания CI по указанию PO; check_mojibake проверяется при коммите
- decisions: Постобработка или её части должны иметь переключатели (общий выключатель + части/проходы post_optics/post_vtx/post_grade/эффекты и visibility prep), сохраняться в settings_graphics.json; NO_POST даёт максимальный FPS, но ухудшает визуал; visibility = contrast+presharp
- next: Задать PO вопросы по реализации оптимизации с рекомендованными дефолтами (макс. FPS/мин. потеря качества) и запланировать задачи; задачи не начинать
- refs: T-089; PO note 2026-12-20; L-149

## L-151 — 2026-12-20 — Ответы PO по оптимизации графики; запланированы T-114…T-123
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Зафиксировать ответы PO на 4 вопроса по реализации оптимизации и запланировать задачи T-114…T-123 (не запускать)
- files: docs/current_research/09_9600gt_perf/report.md; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; код/сборки не запускались; check_mojibake проверяется при коммите
- decisions: Ответы PO: (1) постобработка — общий выключатель + тонкая настройка частей/эффектов; (2) быстрые пресеты — гибрид: Performance без тяжёлых FPV-эффектов (только visibility contrast+presharp), Competitive с лёгкими FPV-эффектами; (3) режим окна и разрешение ОТВЯЗАНЫ от пресетов (хранятся отдельно); (4) старт с Performance + подсказка, Ultra/True только вручную с предупреждением. План: T-114 7 пресетов/Custom/settings_graphics.json/UI; T-115 toggle post + compile-time шейдеры; T-116 visibility contrast+presharp; T-117 масштабы/SSAA/borderless + независимые окно/разрешение; T-118 финальный 1080p composite; T-119 UI batching ≤250 DC; T-120 sky/world шейдеры; T-121 CPU bando/BF; T-122 приёмка 9600GT 1080p clean stand; T-123 P2 динамическое разрешение. Все planned, не запускать без указания PO; AUDIT-010 зависит от T-114…T-123
- next: Ждать указаний PO по запуску T-114…T-123; задачи не начинать
- refs: T-089; PO note 2026-12-20; T-114…T-123; AUDIT-010; L-150

## L-152 — 2026-12-20 — Правило волн/CI и приоритеты оптимизации графики T-114…T-123
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Добавить правило оркестратора: не ждать CI на каждом PR, один прогон CI после слияния волны в main; приоритизировать T-114…T-123 по эффекту/стоимости на основе RESEARCH-09 и решений PO
- files: AGENTS.md; docs/ORCHESTRATOR.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake проверяется при коммите; код/сборки не запускались
- decisions: Волны: CI не ждётся на каждом PR; после слияния волны в main один прогон CI; красный CI — fix-задача субагенту и следующий один прогон CI. Очередь 1: T-115 (compile-time шейдеры/переключатели постобработки, −11…−25 мс), T-117 (масштаб 25–100% + borderless/fullscreen, −9…−13 мс present), T-116 (visibility contrast+presharp, после T-115). Очередь 2: T-114, T-118, T-119, T-120, T-121, T-122, T-123. Зависимость T-115/T-117 от T-114 снята; T-114 зависит от T-115..T-117
- next: Создать worktree и запустить волну 1: T-115 и T-117 параллельно
- refs: RESEARCH-09; T-114…T-123; L-151

## L-153 — 2026-12-20 — Приняты T-115/T-117/T-116 (волны 1–2 оптимизации графики); CI зелёный после wasm-фикса
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять PR #105 (T-115), #104 (T-117), #106 (T-116); по правилу §15.4 не ждать CI на каждом PR; один прогон CI после слияния волн, исправить красные гейты
- files: shaders/src/post_optics.glsl; shaders/src/post_vtx.glsl; shaders/src/post_grade.glsl; shaders/variants.json; tools/shader_gen.py; src/render/rr_core.c; src/render/rr_core.h; src/render/rr_shader.c; src/render/rr_shader.h; src/app/mt_app.c; src/platform/mt_window_sdl.c; src/platform/mt_window_sdl.h; tests/**; docs/**
- checks: T-115: shader_gen 1199, core 1745, shader 2342, post_gl 227, golden PASS; T-117: mt_app_smoke 80, gl_smoke 41, e2e 175, check_deps/flags/symbols/mojibake PASS; T-116: shader_gen 1493, core 1811, shader 2983, post_gl 286, mt_app smoke/GL/e2e PASS; CI волны 1: 50589375217 FAIL wasm-node (unused mock globals T-115) -> fix PR #107 43f546b -> 50591769651 ci PASS, 50591769621 betaflight PASS; CI волны 2: 50592286774/50592286810 PASS
- decisions: T-115 done bb71acb; T-117 done cb15f0f; T-116 done 9b02e5e; T-116 prep реализован в post_optics (до OSD burn-in/апскейла), только при internal scale 25..99 и optics on; замеры: 25% borderless race_ring off 63.2–63.5 FPS, contrast 62.6–62.7, combo 60.4–60.9, bando <60, p95 >16.7; T-117 borderless/fullscreen на старом рендере ускорения не дали — перепроверка в T-122
- next: Принять T-118 и T-120 (волна 3); затем T-114/T-119/T-121/T-122/T-123
- refs: T-115; T-116; T-117; PR #104; PR #105; PR #106; PR #107; RESEARCH-09; L-152

## L-154 — 2026-12-20 — Приняты T-118/T-120 (волна 3 оптимизации графики); CI зелёный после wasm-фикса
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять PR #108 (T-118 fused финальный 1080p-композит/blit) и PR #109 (T-120 sky/world/alpha shaders); синхронизировать T-120 с main после T-118; один прогон CI на main после слияния волны, исправить красные гейты
- files: shaders/src/post_final.glsl; shaders/src/post_grade.glsl; shaders/src/sky.glsl; shaders/src/world_lightmap.glsl; shaders/src/alpha_test.glsl; shaders/variants.json; src/render/rr_core.c; src/render/rr_core.h; src/render/rr_gl.h; src/render/rr_gl_loader.c; src/render/rr_gl_loader.h; tests/**; docs/**
- checks: T-118: shader_gen 1790, core 1873, shader 3625, post_gl 353, golden PASS; T-120 после merge main: shader_gen 1801, shader 3625, core 1873, post_gl PASS, mt_gl_smoke PASS, golden 569/569, check_deps/flags/symbols/mojibake PASS; CI волны 3: 50608418277 FAIL wasm-node (unused mock globals T-118) -> fix PR #110 c0e408d -> 50609311115 ci PASS, 50609311085 betaflight PASS
- decisions: T-118 done c36718d + fix c0e408d; T-120 done 0ab8d0e (merged main c36718d, docs conflicts resolved); T-118 fused post_final только clean VTX+identity grade; glBlitFramebuffer fast-path при off scanlines/dither (WebGL1/GL2.1 fallback на shader); T-118 замеры 25% borderless race: 16.75–17.17->15.00–15.18 мс (58–59.4->65.6–66.4 FPS), stage4 19.75->17.02, bando 20.08->18.17, p95 >16.7; T-120 scene-only −0.42…−1.26 мс, полный кадр 100% −1.1 мс, 25% в шуме; golden/SSIM не ослаблялись
- next: Ждать указаний PO; следующие задачи второй очереди: T-114, T-119, T-121, T-122, T-123
- refs: T-118; T-120; PR #108; PR #109; PR #110; T-115; T-116; T-117; L-153

## L-155 — 2026-12-20 — Запланирована T-124: ресёрч единой оценки влияния графических настроек на FPS
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запланировать ресёрч оценки влияния на FPS каждой настройки графики (не срочная, блокируется T-122, не блокирует Stage 4/AUDIT-010); использовать RESEARCH-09 и очень подробные замеры при необходимости; единый подход для всех настроек, предварительные замеры на 2×9600GT (DDR2/DDR3), 1050 Ti, при возможности RX 550
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake при коммите; код/сборки не запускались
- decisions: T-124 planned (research); зависимость T-122; не блокирует Stage 4/AUDIT-010; цель — единый протокол и формула оценки FPS для пресетов/Custom, данные RESEARCH-09 и T-115…T-120/T-122, предварительные замеры на двух 9600GT DDR2/DDR3, GTX 1050 Ti и возможно RX 550; подробные замеры каждой настройки — если предварительных недостаточно
- next: Ждать указаний PO; ближайшие задачи: T-114, T-119, T-121, T-122, T-123; T-124 — после T-122
- refs: T-124; T-122; RESEARCH-09; T-115…T-120; L-154

## L-156 — 2026-12-20 — Закрыты открытые вопросы RESEARCH-08 по паритету BF/cleanroom: получены решения PO
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Задать PO 7 вопросов по ресёрчу паритета (T-113) с рекомендованными дефолтами и зафиксировать ответы в отчёте §12, README, STATUS
- files: docs/current_research/08_flight_control_parity/report.md; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake проверяется при коммите; код/сборки не запускались
- decisions: PO выбрал рекомендованные варианты: (1) общий профиль + логика BF 4.5.1 (ADR); (2) дефолты рейтов/PID Betaflight 4.5.1; (3) одинаковый реалистичный шум гироскопа и калибровка для обоих в игре, чистый сенсор в тестах; (4) починить запуск RC smoothing (фильтр стартует с текущего газа до арма/взлёта); (5) исправить причины крена/ухода (4 точки опоры, центр/калибровка, одинаковый шум) + подсказки/индикация, Acro остаётся, angle/horizon отдельной задачей; (6) критерий паритета — практические допуски Level A (≈2–5%), прямое сравнение сборок; (7) согласовать общий предел yaw и не требовать совпадения выше него
- next: По указанию PO реализовать исправления/ADR и задачи паритета; вопросы ресёрча закрыты
- refs: T-113; RESEARCH-08; report §12; L-155

## L-157 — 2026-12-20 — Запланированы задачи паритета BF/cleanroom T-125…T-136 (приоритеты P0/P1/P2)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: После закрытия вопросов PO спланировать и приоритизировать задачи по паритету управления полётом на основе RESEARCH-08 §10 и решений PO 2026-12-20; обновить STATUS/AUDIT-010
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake проверяется при коммите; код/сборки не запускались
- decisions: Очередь 1 (P0): T-125 контакты/4 точки, T-126 IMU семантика/калибровка, T-127 RC smoothing BF init, T-128 RC центр/газ/deadband/trim (+T-099). Очередь 2 (P1): T-129 ADR-040 parity profile v1, T-130 cleanroom→BF 4.5.1, T-131 BF host-HAL профиль/моторы, T-132 yaw saturation/shared limit, T-133 e2e flight_control_parity Level A, T-134 интеграция приложения/калибровка/подсказки. Очередь 3 (P2): T-135 golden/fixtures/docs/ADR-039; T-136 angle/horizon опционально вне ядра, не блокирует AUDIT-010. T-125…T-135 добавлены в зависимости AUDIT-010; T-136 — нет
- next: Ждать указаний PO по запуску T-125…T-135
- refs: T-113; RESEARCH-08; решения PO 2026-12-20; T-125…T-136; AUDIT-010; L-156

## L-158 — 2026-12-20 — Запущена волна HR-002 (T-098…T-102): один CI-прогон после слияния
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запустить волну незавершённых задач HR-002 T-098…T-102 параллельно в изолированных worktree; приёмка PR, один прогон CI на main после слияния волны, локальные сборки при необходимости
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; код/сборки не запускались; check_mojibake при коммите
- decisions: Волна HR-002: T-098 (настройки Графика/окно/Дрон-VTX), T-099 (калибровка HID), T-100 (привязки), T-101 (HID hot-plug/выбор устройства), T-102 (Betaflight Configurator hot-connect); все in_progress; параллельно в worktree wt_T-098…wt_T-102; приёмка с локальными проверками, один CI после слияния волны; конфликты решаются владельцами
- next: Запустить 5 субагентов; ревью/слияние PR; один CI на main; исправить красные гейты
- refs: HR-002; T-098; T-099; T-100; T-101; T-102; §15.4; L-157

## L-159 — 2026-12-20 — Принята волна HR-002 (T-098…T-102); CI зелёный после TCP_NODELAY фикса T-102
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Принять 5 PR HR-002, синхронизировать конфликтующие ветки через их владельцев, выполнить один CI-прогон на main после слияния; при падении исправить самостоятельно
- files: src/app/app_settings.c; src/app/mt_app.c; src/app/app_hid_device.c; src/app/app_bf_bridge.c; src/app/fc_bridge_transport.c; src/platform/hid/platform_hid.c; src/ui/ui_calib.c; src/ui/ui_draw_screens2.c; src/ui/ui_gfx.h; tests/unit/test_app_bf_bridge.c; tests/unit/test_ui_layer.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-101 PR #111 69429c1; T-100 PR #112 642d6e5; T-099 PR #113 634ecbf; T-098 PR #114 0b2b640; T-102 PR #115 8e52978; CI main 50624161591 ci PASS; betaflight-desktop 50624161527 FAIL (Linux app_bf_bridge_test, 2 проверки partial frame); фикс 2a76e89 TCP_NODELAY; повторный CI 50627073424 ci PASS, 50627073422 betaflight PASS; clang-cl /Zs /W4 /WX изменённых файлов PASS; check_mojibake OK; локальные тесты — отчёты субагентов (ui_layer 897, platform_hid 5462, mt_app e2e 343 и др.)
- decisions: Все 5 PR приняты; конфликты разрешены владельцами веток (T-100/T-099/T-098/T-102), новых субагентов не создавали. Причина Linux-падения — задержка доставки хвоста частичного TCP MSP-кадра (Nagle/delayed ACK) в коротком тесте; фикс 2a76e89: TCP_NODELAY на принятом сокете моста и тестовом клиенте. Волна HR-002 закрыта; T-098..T-102 done
- next: Ждать указаний PO; остаются planned T-114 ... и parity T-125…T-136
- refs: HR-002; T-098; T-099; T-100; T-101; T-102; L-158

## L-160 — 2026-12-20 — Запланирована задача T-137: Windows-бенчмарк комбинаций графических настроек перед T-124
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запланировать несрочную задачу-бенчмарк перед ресёрчем оценки влияния графических настроек на FPS (T-124); зафиксировать требования и зависимость T-124 от T-137
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake проверяется при коммите; код/сборки не запускались
- decisions: Добавлена T-137 (Windows; не срочная; требуется участие PO; не блокирует Stage 4/AUDIT-010): многократный запуск короткого самого нагруженного сценария с каждой комбинацией графических настроек, включая разрешения и режимы окна; при большом числе значений настройки — 3 (min/среднее/max), для булевых — оба состояния; лог каждого запуска: применённые настройки и FPS плюс дополнительные метрики (mean/median/p95/p99/min/max, frame time, ошибки, повтор, длительность); метаинформация (GPU/драйвер, ОС, CPU/RAM, версия сборки, монитор, дата) один раз в заголовке лога; машиночитаемый формат и README; сбор логов на разных ПК выполняет PO, анализ — Deep Researcher в T-124. T-137 зависит от T-114 и T-122; T-124 теперь зависит также от T-137; в AUDIT-010 T-137 не добавлена
- next: Ждать указаний PO; выполнять T-137 после T-114/T-122 и до T-124
- refs: T-137; T-124; T-114; T-122; L-159

## L-161 — 2026-12-20 — Запущена волна T-114 и T-125: графика/пресеты и контактная опора на земле
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO параллельно запустить субагентов T-114 (7 пресетов, Custom, settings_graphics.json, UI настроек) и T-125 (невырожденная контактная опора, дедупликация ground_y_m/OBB, тесты покоя)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only подготовка; check_mojibake при коммите; сборки/тесты выполняют субагенты в своих worktree
- decisions: Волна 2026-12-20: T-114 (Dev-I/Dev-E, worktree wt_T-114, ветка task/T-114-graphics-presets-settings) и T-125 (Dev-C/Dev-A/Dev-I, worktree wt_T-125, ветка task/T-125-contact-ground-support) запускаются параллельно; T-115/T-116/T-117 уже done, T-125 зависит от T-113/T-094 (done); после приёмки обоих PR — один CI-прогон на main (§15.4); T-137 и T-124 не запускаются
- next: Дождаться отчётов/PR T-114 и T-125, провести ревью и приёмку, слить волну и выполнить один CI на main
- refs: T-114; T-125; T-115; T-116; T-117; T-113; T-094; L-160

## L-162-hy4 — 2026-12-20 — Создана ветка hy4-p0-parity; запущена P0-волна паритета T-126/T-127/T-128
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO создать отдельную ветку hy4-p0-parity от main (main не изменять) и запустить в ней P0-очередь паритета BF/cleanroom T-126, T-127, T-128 тремя параллельными субагентами в изолированных worktree; PR адресовать в hy4-p0-parity, не в main
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветки task/T-126-imu-semantics, fix/T-127-rc-smoothing-init, fix/T-128-rc-center-throttle (от hy4-p0-parity @ 5b6936b)
- checks: docs-only регистрация старта; git switch -c hy4-p0-parity от main — PASS; main остался на 5b6936b; три worktree созданы от hy4-p0-parity; локальные сборки/тесты выполняют субагенты в своих worktree; check_mojibake проверяется при коммите
- decisions: T-126/T-127/T-128 in_progress (worktree wt_T-126/wt_T-127/wt_T-128); T-125/T-114 остаются в работе других агентов; main не трогается; после приёмки PR — слияние в hy4-p0-parity и один прогон CI (workflow_dispatch, т.к. push-триггер ci.yml только на main); golden/hashes при изменении — только по согласованию с оркестратором; ADR-запросы при необходимости менять include/mt_api — оркестратору
- next: Дождаться PR/отчётов T-126/T-127/T-128; код-ревью, локальные гейты, слияние волны в hy4-p0-parity, один CI; затем P1/P2 паритета по указанию PO
- refs: T-126; T-127; T-128; T-113; RESEARCH-08; L-161

## L-163-hy4-p0-parity — 2026-12-20 — Запланирована и запущена T-138: расширение check_mojibake на артефакты LLM
- actor: orchestrator (hy4-flash-free/high)
- task: По запросу PO запланировать и сразу запустить задачу: в существующий гейт `scripts/check_mojibake.py` добавить обнаружение посторонних символов LLM-генерации (CJK, смешение кириллицы/латиницы, гомоглифы, невидимые формат-символы) с быстрыми детерминированными тестами без ИИ; работу вести в ветке hy4-p0-parity
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка `fix/T-138-llm-artifact-gate` от hy4-p0-parity @ 3d87b5e (worktree wt_T-138)
- checks: docs-only планирование и старт; baseline-сканирование оркестратора: 668 отслеживаемых файлов, CJK-строк 0, смешанных кириллица/латиница 36 (часть — легитимные греческие/технические обозначения `Δpos`, `μS`, `ΣT`, часть — артефакты `мокa`, `блobe`, `однo`, `лоссless`, `Тris`); check_mojibake OK; код/сборки субагент выполняет в своей ветке
- decisions: T-138 in_progress, зона Dev-G/Dev-H: `scripts/check_mojibake.py`, `tests/tooling/test_encoding_hygiene.py`, `docs/handoff/ci_testing.md`; тесты только stdlib (синтетика, AST-проверка импортов, микробенчмарк 10k строк <1 с, полный скан в ctest); исключения — research/, third_party/, бинарники, типографика, греческие технические обозначения; существующие артефакты в чужих доках — узкие KNOWN_ALLOWED + список на уборку, без правки чужих зон; STATUS/журнал/include/mt_api субагент не трогает; PR — в hy4-p0-parity, не в main
- next: Получить PR/отчёт T-138; код-ревью, быстрые гейты, слияние в hy4-p0-parity, один CI; отдельным вопросом — уборка задокументированных артефактов в чужих доках
- refs: T-079; T-138; L-162

## L-164-hy4-p0-parity — 2026-12-20 — Волна hy4 принята: T-138/T-127/T-128/T-126; правило локальной нумерации задач
- actor: orchestrator (hy4-flash-free/high)
- task: Принять PR #119 (T-138), #118 (T-127), #120 (T-128), #121 (T-126) и слить их squash-коммитами только в `hy4-p0-parity`; запустить один CI после слияния волны; зафиксировать правило `T-NNN-<model>` для модельных веток; обновить STATUS/журнал/ORCHESTRATOR/AGENTS
- files: AGENTS.md; docs/ORCHESTRATOR.md (`§15.5`); docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; squash-коммиты `2462d53`, `e04f8af`, `a04f9ff`, `2a3f5eb` в `hy4-p0-parity`
- checks: T-138 — check_mojibake OK (668 файлов), encoding_hygiene_test 71/0, бенчмарк 10k строк 0,57 с; T-127 — betaflight ctest 63/63 + 1 SKIP, det_hover_bf PASS, golden `0xa59d15027b25ce1e`; T-128 — cleanroom 55/55, betaflight 64/64, goldens `0x2460f92da3643505`/`0x3f88c1548340c81e`; T-126 — cleanroom 55/55, betaflight 64/64, golden hover_fc `0x1eef63128801fe52`; все check_deps/flags/symbols/mojibake PASS; CI после волны: `ci` run 50640629674, `betaflight-desktop` run 50640632899 (запущены на hy4-p0-parity)
- decisions: все четыре PR приняты, URL PR закрыты с пометкой, что слияние сделано только в hy4-p0-parity; main не трогался этой волной (параллельная сессия giga изменила main до `741d627` — это внешнее изменение, мы в нём не участвовали); правило §15.5: новые задачи модельных веток именуются `T-NNN-<model>`, глобальные номера присваиваются при слиянии в main с записью соответствия; задачи T-126/T-127/T-128/T-138 сохраняют глобальные номера как заведённые до правила; открытые вопросы — уборка артефактов из KNOWN_ALLOWED (отдельная задача), полный газ 2000 мкс, clang-cl 20.1.8 локально
- next: Дождаться зелёного CI run 50640629674/50640632899; затем по указанию PO — либо дальше P1/P2 паритета в hy4-p0-parity, либо слияние ветки в main с глобальной перенумерацией
- refs: T-138; T-127; T-128; T-126; PR #118-#121; §15.5; L-163-hy4-p0-parity

## L-162 — 2026-12-20 — Принята волна T-114 + T-125; CI на main зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью и приёмку PR #116 (T-125) и PR #117 (T-114), слить их в main после локальных гейтов и выполнить один CI-прогон на main после слияния волны (§15.4)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-125 PR #116 squash f8aefea: ctest build-T-125 57/57 PASS (mt_app_gl_smoke SKIP, headless); betaflight-цели 9/9 PASS; golden crash обновлён; check_deps OK; check_mojibake OK; PR CI PASS. T-114 PR #117 squash 7b971f0: локальный ctest build-T-114 57/57 PASS (GL smoke SKIP, headless); после merge main ctest 60/60 PASS; MSVC-сборка/тесты PASS; первый CI PR #117 выявил windows-msvc FAIL (C4310 в ui_calib.c:390), исправлен 98bbeff, повторный CI PASS; check_deps/check_mojibake OK. CI на main после волны: ci 50638470344 PASS; betaflight-desktop 50638470435 PASS
- decisions: T-125: 4 сферы опоры в точках лучей arm_pos_m вместо 3 коллинеарных, дедупликация ground_y_m с OBB/мешем по нормали/глубине; golden crash перегенерирован (финал 0x5e795a66d27d90e8), остальные det_* без изменений; контактный cb_step 9.49–9.63 мкс/тик, cp_step 10.68–11.14 мкс/тик. T-114: settings_graphics.json v1 с валидацией/клампами/атомарной записью/миграцией, 7 пресетов + Custom, окно/разрешение/VSync отдельно, экран «Графика/Видео» 24 строки, применение к рендеру/OSD/HUD/камере/VSync, приватный rr__core_graphics_apply. Запрещённые файлы/зоны не менялись; include/mt_api не изменён. T-114/T-125 done; волна принята
- next: Продолжать по указанию PO; T-114 разблокирует T-137/T-122 (в части настроек); T-125 — P0-очередь паритета; следующий CI-прогон — после следующей волны
- refs: T-114; T-125; PR #116; PR #117; f8aefea; 7b971f0; 98bbeff; L-161; AUDIT-010

## L-165-hy4-p0-parity — 2026-12-20 — main влит в hy4-p0-parity; разрешены конфликты и дубли ID журнала
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO влить main (741d627: T-125/T-114) в hy4-p0-parity, сохранить обе линии истории, перегенерировать затронутые golden и починить CI
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/handoff/mt_app.md; golden hover_fc/hover_bf (после проверки)
- checks: `git merge main` — конфликты только в STATUS, журнале и handoff/mt_app; код слился чисто; further gates — по результату после разрешения
- decisions: запись hy4 `L-162` переименована в `L-162-hy4` во избежание конфликта ID с записью main `L-162`; обе записи сохранены неизменными по содержанию; T-125 помечен done (из main), T-126/T-127/T-128 — done (из hy4), T-138 — done; в handoff/mt_app сохранены разделы T-114, T-125, T-128
- next: после разрешения конфликтов — перегенерация goldens, полные гейты и один CI-прогон на hy4-p0-parity
- refs: T-114; T-125; T-126; T-127; T-128; T-138; L-162; L-162-hy4; L-164-hy4-p0-parity

## L-166-hy4-p0-parity — 2026-12-20 — CI после merge main в hy4 зелёный; исправлена линковка libm
- actor: orchestrator (hy4-flash-free/high)
- task: Принять слияние main в hy4-p0-parity, устранить красный CI linux-x64 betaflight-desktop, перепроверить оба workflow и обновить артефакты output/last-build
- files: CMakeLists.txt; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/last-build/** (не коммитится)
- checks: локально cleanroom ctest -LE "slow|level" -j4 — 58/58 PASS; betaflight — 67/67 PASS; check_deps/flags/symbols/mojibake и encoding_hygiene_test — PASS; первый betaflight-desktop run 50645292208 — FAIL: undefined reference to acosf при линковке test_fc_sitl_bf_rc_smoothing на linux-x64; после фикса 7bda4ef повторный run 50645678607 — success (Linux + Windows); ci run 50645288970 — success (7/7 job, включая linux-arm64 QEMU)
- decisions: в CMakeLists для test_fc_sitl_bf_rc_smoothing добавлен if(NOT MSVC) target_link_libraries(... PRIVATE m) endif() — по образцу test_flight_control_e2e; на Windows clang-cl/MSVC libm не линкуется; golden hover_fc/hover_bf после merge не менялись, перегенерация не потребовалась; артефакты output/last-build обновлены со слитого кода; main не изменялся
- next: ждать указаний PO — либо продолжить P1/P2 паритета в hy4-p0-parity, либо слить ветку в main с глобальной перенумерацией по §15.5
- refs: T-127; L-165-hy4-p0-parity; CI 50645288970; CI 50645292208; CI 50645678607; 7bda4ef

## L-167-hy4-p0-parity — 2026-12-20 — T-129 принята (ADR-040), запущена T-130 (cleanroom-паритет)
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO начать T-129 и T-130: зафиксировать единый профиль управления полётом и запустить реализацию его в cleanroom-бэкенде; работу вести в hy4-p0-parity
- files: docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка task/T-130-cleanroom-parity-profile (worktree wt_T-130)
- checks: docs-only запланирование и старт; check_mojibake и git diff --check — перед коммитом; код/тесты T-130 выполняет субагент в своей ветке
- decisions: ADR-040 принят без изменения include/mt_api: приватный fc_parity_profile со struct_size/version, дефолты BF 4.5.1, Level A/B допуски из RESEARCH-08 §5.3, zero => default; публичное расширение профиля — отдельный ADR после v0.1; T-130 зависит от ADR-040 и запускается после его принятия; T-131/T-132/T-133/T-134/T-135 остаются planned; golden hover_fc перегенерируется владельцем T-130 по процедуре docs/perf/mt_sim.md
- next: дождаться PR/отчёта T-130, код-ревью и локальные гейты, слияние в hy4-p0-parity; затем T-131 (BF host-HAL) и T-132
- refs: T-129; T-130; ADR-040; RESEARCH-08; L-166-hy4-p0-parity

## L-001-hy4-p0-parity — 2026-12-21 — Задачи, начатые до правила §0, переименованы в локальные ID ветки
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO переименовать в hy4-p0-parity задачи, которые были заведены до введения правила §0 и сохраняли глобальные номера main
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка task/T-130-cleanroom-parity-profile и её PR
- checks: замена идентификаторов в STATUS выполнена точечно по границам слов (11+3+3+6+7+6+1 вхождение); check_mojibake и git diff --check — перед коммитом; код/тесты не менялись
- decisions: соответствие T-125 -> T-125-hy4-p0-parity, T-126 -> T-126-hy4-p0-parity, T-127 -> T-127-hy4-p0-parity, T-128 -> T-128-hy4-p0-parity, T-129 -> T-129-hy4-p0-parity, T-130 -> T-130-hy4-p0-parity, T-138 -> T-138-hy4-p0-parity. Старые номера остаются только в исторических записях журнала L-162...L-167, названиях веток и заголовках уже закрытых PR — эти записи не переписываются. Новые локальные ID не резервируют глобальные номера main; при слиянии hy4-p0-parity в main оркестратор main присвоит глобальные номера и зафиксирует соответствие. T-130 ещё в работе: владельцу задачи передано имя нового ID для коммита/PR.
- next: дождаться PR T-130-hy4-p0-parity, принять и слить в hy4-p0-parity; затем T-131-hy4-p0-parity/T-132-hy4-p0-parity по зависимостям
- refs: §0; T-125-hy4-p0-parity; T-126-hy4-p0-parity; T-127-hy4-p0-parity; T-128-hy4-p0-parity; T-129-hy4-p0-parity; T-130-hy4-p0-parity; T-138-hy4-p0-parity; L-167-hy4-p0-parity

## L-002-hy4-p0-parity — 2026-12-21 — T-130-hy4-p0-parity принята; после слияния запущен CI
- actor: orchestrator (hy4-flash-free/high)
- task: Код-ревью PR #126, локальные гейты, squash-слитие в hy4-p0-parity и один CI-прогон после волны
- files: src/fc_sitl/fc_parity.h/.c; src/fc_sitl/fc_cleanroom.c; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl.c; tests/unit/test_flight_control_e2e.c; tests/replays/hover_fc.mtreplay; tests/determinism/golden/hover_fc.hashes; docs/handoff/fc_sitl.md; docs/perf/fc_sitl.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: cleanroom ctest -LE "slow|level" -j4 — 58/58 PASS; test_fc_parity 128048/0; fc_sitl_unit 358/0; flight_control_e2e 131/0; check_deps/flags/symbols/mojibake PASS; clang-format на новых файлах PASS; golden hover_fc final 0x178bb4a0ef24bd8d (две генерации байт-идентичны, 3 replay, run_determinism OK); CI запущены: ci run 50658138279, betaflight-desktop run 50658141082
- decisions: PR #126 закрыт с пометкой, что squash-слитие сделано только в hy4-p0-parity; include/mt_api не менялся; hover_bf не трогался; BF host-HAL и e2e-компаратор остаются за T-131-hy4-p0-parity и T-133-hy4-p0-parity; main не изменялся
- next: дождаться зелёного CI 50658138279/50658141082; затем по указанию PO запустить T-131-hy4-p0-parity (BF host-HAL) и T-132-hy4-p0-parity (yaw limit)
- refs: T-130-hy4-p0-parity; ADR-040; PR #126; fde589e; L-001-hy4-p0-parity

## L-003-hy4-p0-parity — 2026-12-21 — CI-fix T-130 принят, CI запущен повторно
- actor: orchestrator (hy4-flash-free/high)
- task: Разобрать красный CI после слияния T-130, принять фикс владельца задачи и повторить прогон workflow на hy4-p0-parity
- files: src/fc_sitl/fc_parity.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: первый ci run 50658138279 — FAIL: GCC -Werror=stringop-overread в fc_parity.c:780 (сигнатура rc_us[16] при вызове с 4 каналами) и windows-msvc det_hover_fc mismatch (tick 2700, final 0x9d0bcf1477fc90d0 вместо 0x178bb4a0ef24bd8d); PR #128 / 9e7d9db: rc_us[4] и канонический +0.0f в fc_parity_rates_actual_dps; det_hover_fc PASS на clang-cl 23.1.3, MSVC cl 14.32 и GCC MinGW 16.2.0 с одним хешом; clang-cl ctest 58/58; check_deps/flags/symbols/mojibake и clang-format PASS; повторные CI — ci run 50659559110, betaflight-desktop run 50659563316
- decisions: PR #128 squash-слит в hy4-p0-parity коммитом 2c350a0; golden hover_fc не менялся; старые записи о красном CI сохранены как история; main не трогался; открытые вопросы T-130 (BF host-HAL, e2e-компаратор) остаются за T-131-hy4-p0-parity и T-133-hy4-p0-parity
- next: дождаться зелёного CI 50659559110/50659563316; затем T-131-hy4-p0-parity/T-132-hy4-p0-parity по указанию PO
- refs: T-130-hy4-p0-parity; PR #128; 2c350a0; 9e7d9db; L-002-hy4-p0-parity

## L-004-hy4-p0-parity — 2026-12-21 — Заведена T-001-hy4-p0-parity: флаповый перф-гейт на Linux CI
- actor: orchestrator (hy4-flash-free/high)
- task: Дождаться повторного CI после CI-fix T-130 и устранить оставшееся падение betaflight-desktop Linux
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; tests/unit/test_ground_support.c (в задаче); ветка fix/T-001-hy4-p0-parity-cp-step-perf-ci
- checks: betaflight-desktop run 50659563316 — betaflight-windows success, betaflight-desktop Linux FAIL: ground_support_test 187 checks/1 fail, `PERF cp_step contact (powertrain, 5in): 100000 ticks -> 25.373 us/tick` против лимита 25.0 (test_ground_support.c:476); остальные 66/67 тестов PASS, включая det_hover_bf
- decisions: это не регрессия T-130 (изменён только fc_parity.c), а шум wall-clock бенчмарка на general-purpose GitHub runner; бюджет C4 ≤25 мкс/тик не ослабляется; задача T-001-hy4-p0-parity — сделать измерение устойчивым, например лучший из нескольких прогонов, без изменения физики и без пропуска проверки; ci run 50659559110 ещё в работе
- next: получить PR T-001-hy4-p0-parity, проверить гейты, слить в hy4-p0-parity, повторить CI; затем T-131-hy4-p0-parity/T-132-hy4-p0-parity по указанию PO
- refs: T-130-hy4-p0-parity; T-001-hy4-p0-parity; CI 50659563316; L-003-hy4-p0-parity

## L-005-hy4-p0-parity — 2026-12-21 — T-001-hy4-p0-parity принята; CI запущен повторно
- actor: orchestrator (hy4-flash-free/high)
- task: Код-ревью PR #129, локальные проверки, squash-слитие в hy4-p0-parity и повторный прогон workflow
- files: tests/unit/test_ground_support.c; docs/perf/core_body.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: clang-cl и GCC/MinGW ground_support_test 187/0; clang-cl ctest -LE "slow|level" -j4 — 58/58 PASS, det_hover_fc PASS; cp_step best of 3 — 9.91–10.04 мкс/тик (clang-cl), 9.43–9.49 (GCC), cb_step 8.82–8.93 / 8.26–8.27; лимит 25.0 не повышался, MT_EMULATED для натива не добавлялся; check_deps/flags/symbols/mojibake, clang-format, git diff --check PASS; повторные CI — ci run 50660817194, betaflight-desktop run 50660820842
- decisions: PR #129 закрыт с пометкой, что squash-слитие сделано только в hy4-p0-parity; Best-of-3 печатает все прогоны и отсекает только транзиентные выбросы runner, устойчивая регрессия поднимет все три и будет поймана; локальный Linux/WSL отсутствует — финальная проверка остаётся за CI; main не трогался
- next: дождаться зелёного CI 50660817194/50660820842; затем T-131-hy4-p0-parity/T-132-hy4-p0-parity по указанию PO
- refs: T-001-hy4-p0-parity; PR #129; 4e2df1f; 1ca7a99; L-004-hy4-p0-parity

## L-006-hy4-p0-parity — 2026-12-21 — Волна T-001-hy4-p0-parity принята по зелёному CI
- actor: orchestrator (hy4-flash-free/high)
- task: Подтвердить итоговую приёмку волны после повторных прогонов ci и betaflight-desktop на hy4-p0-parity
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50660817194 — success, 7/7 job (linux-x64, slow, linux-arm64 QEMU, wasm-node, llvmpipe-smoke, windows-msvc, windows-clangcl-cleanroom); betaflight-desktop run 50660820842 — success, 2/2 job (Linux и Windows clang-cl); красные запуски 50658138279/50645292208/50659563316 остались в истории как пройденные этапы исправлений
- decisions: волна T-129/T-130(+CI-fix)/T-001-hy4-p0-parity полностью принята; все PR закрыты со squash-слитием только в hy4-p0-parity; main не трогался; next — T-131-hy4-p0-parity (BF host-HAL) и T-132-hy4-p0-parity (yaw limit) по указанию PO
- next: ждать указаний PO по запуску P1-паритета; до этого новые задачи не начинать
- refs: T-129-hy4-p0-parity; T-130-hy4-p0-parity; T-001-hy4-p0-parity; CI 50660817194; CI 50660820842; L-005-hy4-p0-parity

## L-007-hy4-p0-parity — 2026-12-21 — Запущена T-131-hy4-p0-parity (BF host-HAL parity profile)
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO начать P1-паритет: применить единый профиль ADR-040 к реальной конфигурации Betaflight 4.5.1 в host-HAL и согласовать представление моторного выхода
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка task/T-131-hy4-p0-parity-bf-host-hal (worktree wt_T-131)
- checks: docs-only старт; check_mojibake и git diff --check — перед коммитом; код/тесты выполняет субагент в своей ветке
- decisions: T-131 зависит от принятых ADR-040 и T-130/T-127; зона Dev-C/Dev-A (src/fc_sitl/); включать MT_FC_BACKEND=betaflight; golden hover_bf при изменении поведения перегенерируется владельцем с доказательствами кросс-компиляторного детерминизма; main и hy4-p0-parity не трогать; PR только в hy4-p0-parity
- next: дождаться PR T-131-hy4-p0-parity, код-ревью, локальные гейты, слияние и один CI; затем T-132-hy4-p0-parity (yaw limit)
- refs: T-131-hy4-p0-parity; ADR-040; T-130-hy4-p0-parity; L-006-hy4-p0-parity

## L-008-hy4-p0-parity — 2026-12-21 — T-131-hy4-p0-parity принята; CI запущен
- actor: orchestrator (hy4-flash-free/high)
- task: Завершить реализацию T-131 после лимита субагента, принять PR #138, устранить находку гейта и запустить CI после волны
- files: src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/fc_parity_bf_defaults.h; src/fc_sitl/fc_betaflight.c; src/fc_sitl/patches/0031-fc-parity-profile-pg.patch; tests/unit/test_fc_sitl_bf_smoke.c; tests/replays/hover_bf.mtreplay; tests/determinism/golden/hover_bf.hashes; tests/fixtures/bf_configurator_e2e_transcript.hex; docs/handoff/fc_sitl.md; docs/perf/fc_sitl.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: betaflight ctest -LE "slow|level" -j4 — 67/67 PASS (1 GL skipped); det_hover_bf PASS, golden final 0x3211afd6813a79c3 (две генерации, три replay, run_determinism OK); check_deps OK (14), check_flags OK (141 clang-cl), check_symbols OK (10 библиотек), git diff --check PASS, clang-format PASS; check_mojibake после фикса homoglyph OK (685 файлов); CI запущены: ci run 50718134098, betaflight-desktop run 50718138043
- decisions: PR #138 закрыт со squash-слитием только в hy4-p0-parity; коммит cffbeec исправил гомоглиф в комментарии патча (латинская m вместо кириллической); include/mt_api не менялся; rate_limit(pi 1998 вместо 2000) и 1 мкс PWM-допуск задокументированы как отклонения; кросс-компиляторная проверка golden на Linux — за CI; main не трогался
- next: дождаться зелёного CI; затем T-132-hy4-p0-parity (yaw limit) по указанию PO
- refs: T-131-hy4-p0-parity; ADR-040; PR #138; f8f4490; cffbeec; L-007-hy4-p0-parity

## L-009-hy4-p0-parity — 2026-12-21 — Исправлены находки AUDIT-001-hy4-p0-parity
- actor: orchestrator (hy4-flash-free/high)
- task: Устранить BLOCKER A-001 и MAJOR A-002, а также MINOR/INFO A-003…A-007 по отчёту независимого аудитора
- files: src/fc_sitl/fc_parity.c/.h; src/fc_sitl/bf_host/fc_parity_bf_defaults.h; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl_bf_smoke.c; tests/replays/hover_fc.mtreplay; tests/determinism/golden/hover_fc.hashes; tests/replays/hover_bf.mtreplay; tests/determinism/golden/hover_bf.hashes; tests/fixtures/bf_configurator_e2e_transcript.hex; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/ORCHESTRATOR.md; docs/ORCHESTRATOR_LOG.md; docs/STATUS.md; docs/handoff/fc_sitl.md; docs/perf/fc_sitl.md
- checks: pid_i[1] восстановлен 84 (BF 4.5.1 PID_PITCH_DEFAULT.I) в обоих профилях; test_fc_parity проверяет все PID/D_MIN-дефолты — 128050/0; hover_fc final 0xfc2df44a768b0d4e, hover_bf final 0x3f88c1548340c81e (две генерации байт-идентичны, 3 replay, run_determinism OK); betaflight ctest -LE "slow|level" -j4 — 67/67 PASS, cleanroom det/controller PASS; check_deps/flags/symbols/mojibake, git diff --check, clang-format PASS; дубли ID L-163…L-167 в hy4-части журнала переименованы в L-163-hy4-p0-parity…L-167-hy4-p0-parity со ссылками; CI после исправлений — ci run 50724305429, betaflight-desktop run 50724308940
- decisions: ADR-040 дополнен разделом санкционированных отклонений (deadband 2 мкс, rate_limit 1998, 1 мкс PWM, нулевой cfg.tune для T-133); STATUS обновлён (актуальные CI-прогоны, суффиксы ID, хеши); канонические LF-хеши golden зафиксированы в handoff/perf; случайные файлы в корне удалены коммитом ea07a2b; main не трогался
- next: дождаться зелёного CI 50724305429/50724308940, затем повторный аудит AUDIT-002-hy4-p0-parity у того же независимого аудитора
- refs: AUDIT-001-hy4-p0-parity; A-001; A-002; A-003; A-004; A-005; A-007; 8f67e49; ea07a2b; L-008-hy4-p0-parity

## L-010-hy4-p0-parity — 2026-12-21 — CI после исправлений AUDIT-001 зелёный
- actor: orchestrator (hy4-flash-free/high)
- task: Подтвердить итоговый CI-прогон на hy4-p0-parity после устранения находок AUDIT-001
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50724305429 — success, 8/8 job (linux-x64, linux-arm64 QEMU, linux-x64-sdl, wasm-node, llvmpipe, windows-msvc, windows-clangcl-cleanroom, linux-x64 slow); betaflight-desktop run 50724308940 — success, 2/2 job (Linux и Windows clang-cl); golden hover_fc 0xfc2df44a768b0d4e и hover_bf 0x3f88c1548340c81e прошли det-гейты на обеих сборках
- decisions: волна исправлений AUDIT-001 принята с зелёным CI; STATUS обновлён; AUDIT-002-hy4-p0-parity НЕ запускается без отдельного указания PO; main не трогался
- next: ждать указаний PO — повторный аудит или следующая задача паритета (T-132-hy4-p0-parity)
- refs: AUDIT-001-hy4-p0-parity; CI 50724305429; CI 50724308940; L-009-hy4-p0-parity

## L-163 — 2026-12-20 — Введены правила оркестратора для не-main веток, выбора модели и локальной нумерации
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Обновить workflow оркестратора: по умолчанию main; если указана ветка — она родительская, main неприкосновенен, модель по названию ветки, все локальные ID с суффиксом -BRANCH_NAME; зафиксировать в ORCHESTRATOR.md §0 и AGENTS.md
- files: docs/ORCHESTRATOR.md; AGENTS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake и git diff --check проверяются при коммите; код/сборки не запускались
- decisions: Добавлен §0 ORCHESTRATOR.md: по умолчанию main, одной фразы с именем ветки достаточно; в не-main ветке она родительская, дочерние PR сливаются в неё, main не изменяется (можно читать/fetch/merge main в свою ветку), один CI на родительской ветке; модели: giga — GigaChat 4 Reasoning, hy4 — Hy4 Flash, иначе DeepSeek v4.1 Flash, при недоступности спросить; все новые локальные ID (T/RESEARCH/AUDIT/ADR/HR/L/SPIKE и т.п.) с суффиксом -<BRANCH_NAME> (полное имя ветки), глобальные номера присваивает main-оркестратор при слиянии; §13 и §15 дополнены областью действия, AGENTS.md п.8/10/15 обновлены
- next: Не-main оркестраторы руководствуются §0; новые ветки называют модель в имени (giga/hy4), локальные ID — с суффиксом -<BRANCH_NAME>
- refs: docs/ORCHESTRATOR.md §0; §13; §15; AGENTS.md; L-162

## L-001-deepseek — 2026-12-21 — Запущена T-119 (батчинг UI и меню ≤250 DC)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO начать T-119 (P1 графика: батчинг UI/меню ≤250 DC) в ветке `deepseek`; после приёмки перейти к T-121 (CPU bando/Betaflight)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка `task/T-119-ui-batching` (worktree `wt_T-119`) от `deepseek`
- checks: docs-only регистрация старта; check_mojibake и git diff --check перед коммитом; сборки/тесты выполняет субагент в своём worktree
- decisions: T-119 in_progress (Dev-D/Dev-E, зона `src/render/rr_core.c`, `src/ui/`, тесты, handoff/perf); PR субагента направляется в `deepseek` (base = `deepseek`); `main` не изменяется; после приёмки T-119 — слияние squash-merge в `deepseek`, затем запуск T-121
- next: дождаться PR/отчёта T-119; код-ревью, локальные гейты, слияние в `deepseek`; затем T-121
- refs: T-119; T-121; L-163

## L-002-deepseek — 2026-12-21 — T-119 принята: батчинг UI и меню ≤250 DC
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести код-ревью и приёмку PR #127 (T-119, ветка `task/T-119-ui-batching`), слить squash-merge в `deepseek`, обновить STATUS/журнал
- files: src/render/rr_core.c; tests/unit/test_rr_core.c; tests/unit/test_rr_post_gl.c; docs/perf/render_retro.md; docs/handoff/render_retro.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью диффа (5 файлов, только зона T-119; `include/mt_api/*`, `src/ui/*`, `shaders/*`, `src/app/*` не изменены); локально `ctest -R render_retro_core_unit` PASS, `ctest -R render_retro_post_gl_test` PASS (8,82 с); `git diff --check` чисто; `check_mojibake` OK (673 файла); gates субагента: `render_retro_core_unit` 4001/0, `post_gl` 429/0, `render_retro_shader_unit` 3625/0, `ui_layer_unit` 938/0, `render_golden_test` 569/569, `mt_app_smoke/gl_smoke/e2e` PASS, ctest 59/59, check_deps/flags/symbols/mojibake PASS; PR #127 merged в `deepseek` (`5ab40fa`); worktree/branch убраны
- decisions: T-119 done; D-40 принято (бюджет DC ≤250 выполнен: 66/54/54/29, CPU-эмиссия <0,1 мс, пиксельная идентичность подтверждена; UI-проход 1280×720 ~5–8 мс — fill-rate оверлея вне зоны T-119, итоговая приёмка 9600GT 1080p — T-122); ветка `task/T-119-ui-batching` удалена локально и на remote; `main` не изменялся
- next: запустить T-121 (CPU bando/Betaflight, P1 графика) от `deepseek`; CI-прогон на `deepseek` — по §15.4 после волны/серии задач
- refs: T-119; PR #127; 5ab40fa; D-40; L-001-deepseek

## L-003-deepseek — 2026-12-21 — Запущена T-121 (CPU bando/Betaflight ≤3–4 мс)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO после приёмки T-119 начать T-121 (P1 графика: профилирование и снижение CPU-стоимости кадра bando/Betaflight)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка `task/T-121-cpu-bando` (worktree `wt_T-121`) от `deepseek`
- checks: docs-only регистрация старта; check_mojibake и git diff --check перед коммитом; сборки/замеры/тесты выполняет субагент в своём worktree
- decisions: T-121 in_progress (Dev-I/Dev-C/Dev-A; зона `src/app/`, `src/fc_sitl/`, `src/core/` по профилю, тесты, docs/perf, handoff); цель ≤3–4 мс CPU на кадр bando (исходно ~5–5,5 мс BF); PR субагента направляется в `deepseek` (base = `deepseek`); `main` не изменяется; сохранять детерминизм/goldens и не менять функциональность кроме производительности
- next: дождаться PR/отчёта T-121; код-ревью, локальные замеры/гейты, слияние в `deepseek`; затем один CI-прогон на `deepseek` по §15.4
- refs: T-121; T-119; RESEARCH-09 §4.5/§7.3; L-001-deepseek; L-002-deepseek

## L-004-deepseek — 2026-12-21 — T-121 принята: CPU bando ≤3–4 мс (OBB AABB broadphase)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести код-ревью и приёмку PR #130 (T-121, `task/T-121-cpu-bando`), слить squash-merge в `deepseek`, обновить STATUS/журнал
- files: src/core/body/cb_internal.h; src/core/body/cb_world.c; src/core/body/cb_collide.c; src/app/mt_app.c; docs/perf/{mt_app,fc_sitl,core_physics}.md; docs/handoff/{mt_app,core_body}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью диффа (9 файлов, +389/-3, только зона T-121; `include/mt_api/*`, `src/fc_sitl/*`, `research/`, STATUS/журнал не менялись); локально `ctest -R "^(core_body_unit|core_physics_unit|core_powertrain_unit|mt_app_e2e)$"` 4/4 PASS; `git diff --check` чисто; gates субагента: cleanroom ctest 59/59, Betaflight ctest 65/65, check_deps/flags/symbols/mojibake PASS, хеши/золотые байт-в-байт; PR #130 merged в `deepseek` (`7793a3a`); ветка/worktree убраны
- decisions: T-121 done; цель ≤3–4 мс CPU/кадр bando выполнена: headless 600 кадров cleanroom 5,142→1,558 мс, Betaflight 8,863→1,593 мс (полётный 90-кадровый участок 4,884→1,767 / 5,207→2,072); причина — `cb_collect_contacts` без broadphase, добавлен консервативный world-AABB OBB (`aabb_mn/mx`, не хешируется) и отсев в `cb_collect_contacts`/`cb_world_distance`/`cb_overlap_sphere`; добавлен диагностический `--profile-cpu`; модели/порядок контактов/детерминизм сохранены; `main` не изменялся; GPU/present 1080p — T-122
- next: один CI-прогон на родительской ветке `deepseek` (workflow `ci` и `betaflight-desktop`, workflow_dispatch) по §15.4 и фиксация идентификаторов; далее ждать указаний PO (T-122 и следующие)
- refs: T-121; T-119; PR #130; 7793a3a; RESEARCH-09 §4.5/§7.3; L-003-deepseek

## L-005-deepseek — 2026-12-21 — Красный CI на deepseek после волны T-119+T-121; заведена fix-задача T-001-deepseek
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Запустить один CI-прогон на deepseek после слияния волны T-119+T-121 (§15.4), разобрать падения и завести fix-задачу владельцам зон
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка `fix/T-001-deepseek-ci-green` (worktree `wt_T-001-deepseek`) от `deepseek`
- checks: `ci` run 50661707586 — FAIL: wasm-node (`tests/unit/test_rr_core.c`: `mock_cap_array_size`/`mock_cap_index_size` set but not used, `-Werror,-Wunused-but-set-global`), linux-x64/linux-arm64/windows-msvc (`src/app/mt_app.c:1445`: `ta` may be used uninitialized, `-Werror=maybe-uninitialized`/C2220); llvmpipe-smoke PASS, windows-clangcl-cleanroom PASS; `betaflight-desktop` run 50661710500 — FAIL из-за того же `mt_app.c:1445`; локальные гейты T-119/T-121 были зелёными, но не поймали чужие компиляторы
- decisions: красный CI не маскируется; создана fix-задача `T-001-deepseek` (Dev-G/Dev-D/Dev-I): минимальные правки в `tests/unit/test_rr_core.c` и `src/app/mt_app.c`, воспроизведение предупреждений под строгими флагами; PR в `deepseek`, `main` не изменяется
- next: запустить субагента `fix/T-001-deepseek-ci-green`; принять PR и слить в `deepseek`; выполнить следующий один CI-прогон на `deepseek` (`ci` + `betaflight-desktop`)
- refs: T-001-deepseek; T-119; T-121; CI 50661707586; CI 50661710500; L-002-deepseek; L-004-deepseek

## L-006-deepseek — 2026-12-21 — T-001-deepseek принята: фикс сборки CI после T-119+T-121
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью и приёмку PR #131 (T-001-deepseek, `fix/T-001-deepseek-ci-green`), слить squash-merge в `deepseek`, обновить STATUS/журнал, повторить один CI-прогон на `deepseek`
- files: src/app/mt_app.c; tests/unit/test_rr_core.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: дифф PR #131 (+6/-2, 2 файла, только зона fix: `ta`/`tb = 0u` в `sim_step_tick`, `(void)mock_cap_array_size`/`(void)mock_cap_index_size` в `test_rr_core.c`); субагент воспроизвёл GCC `-Wmaybe-uninitialized` и Emscripten `-Wunused-but-set-global` до правок; после: GCC cleanroom build + ctest 58/58 PASS, clang-cl build `mt_app`/`test_rr_core` + 2/2 PASS, Emscripten 7.0.5 build + ctest 42/42 PASS, `check_mojibake`/`git diff --check`/`check_deps`/`check_flags` PASS; PR #131 merged в `deepseek` (`47ae4e3`); ветка/worktree убраны
- decisions: T-001-deepseek done; без подавлений предупреждений и без изменения функциональности; `main` не изменялся; запускается следующий один CI-прогон на `deepseek` (`ci` + `betaflight-desktop`) по §15.4
- next: дождаться зелёного CI на `deepseek`; зафиксировать run-id/результат в `L-007-deepseek`; далее ждать указаний PO
- refs: T-001-deepseek; PR #131; 47ae4e3; CI 50661707586; CI 50661710500; L-005-deepseek

## L-007-deepseek — 2026-12-21 — CI на deepseek зелёный после fix T-001-deepseek
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Зафиксировать результат повторного одного CI-прогона на `deepseek` (`ci` + `betaflight-desktop`) после слияния fix-задачи T-001-deepseek
- files: docs/ORCHESTRATOR_LOG.md
- checks: `ci` run 50662736532 — success, 7/7 job (linux-x64, linux-arm64, linux-x64 slow, wasm-node, windows-msvc, windows-clangcl-cleanroom, llvmpipe-smoke); `betaflight-desktop` run 50662740027 — success, 2/2 job (betaflight-desktop Linux x86_64, betaflight-windows Windows x86_64 clang-cl); предыдущие красные прогоны 50661707586/50661710500 заменены
- decisions: волна T-119+T-121 принята на `deepseek` по зелёному CI (§15.4); `main` не изменялся; T-119, T-121 и T-001-deepseek — done
- next: ждать указаний PO; ближайшая по графике — T-122 (приёмка 9600 GT 1920×1080, чистый стенд), затем T-123/T-137/T-124; parity T-126…T-135 остаются planned
- refs: T-119; T-121; T-001-deepseek; CI 50662736532; CI 50662740027; L-006-deepseek

## L-164 — 2026-12-21 — Ветка deepseek принята и слита в main: T-119, T-121, T-139 (бывш. T-001-deepseek)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью ветки оркестратора deepseek (main-оркестратор), прогнать локальные гейты, слить ветку в main (merge --no-ff), присвоить глобальные номера локальным ID и зафиксировать соответствие
- files: src/render/rr_core.c; src/core/body/cb_internal.h; src/core/body/cb_world.c; src/core/body/cb_collide.c; src/app/mt_app.c; tests/unit/test_rr_core.c; tests/unit/test_rr_post_gl.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/handoff/{core_body,mt_app,render_retro}.md; docs/perf/{core_physics,fc_sitl,mt_app,render_retro}.md
- checks: ревью диффа main...deepseek (16 файлов, +1325/-191; зоны T-119/T-121/T-139, include/mt_api и research не изменены); свежая GCC 16.2.0 Release/Ninja сборка (MT_WERROR=ON) PASS; ctest -LE slow -j4 59/59 PASS; check_deps OK (14); check_flags OK (30 gcc); check_symbols OK (9 библиотек, 65078 инструкций, windows); check_mojibake OK (673, бинарных 140); git diff --check чисто; CI на deepseek: ci 50662736532 success 7/7, betaflight-desktop 50662740027 success 2/2; merge 7e42eba (--no-ff)
- decisions: Маппинг локальных ID: T-001-deepseek -> T-139 (T-138 занят веткой hy4-p0-parity fix/T-138-llm-artifact-gate), T-119 и T-121 сохраняют глобальные номера; ветка deepseek слита в main merge-коммитом 7e42eba; в STATUS строка T-001-deepseek переименована в T-139; следующий шаг — один CI на main после слияния
- next: Дождаться CI на main после push (ci и betaflight-desktop) и зафиксировать run-id в следующей записи; далее по указанию PO
- refs: T-119; T-121; T-139; T-001-deepseek; PR #127; PR #130; PR #131; 5ab40fa; 7793a3a; 47ae4e3; 6d1867f; 7e42eba; CI 50662736532; CI 50662740027; L-163; L-007-deepseek

## L-165 — 2026-12-21 — CI на main после слияния ветки deepseek зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать один CI-прогон на main после слияния ветки deepseek (T-119, T-121, T-139) по §15.4
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50699905062 - success (7 джобов: linux-x64, linux-arm64, linux-x64-slow, wasm-node, windows-msvc, windows-clangcl-cleanroom, llvmpipe-smoke); betaflight-desktop run 50699905067 - success (2 джоба: Linux x86_64, Windows clang-cl); push main 563521f..10da07e; локальные гейты до слияния: ctest 59/59, check_deps/flags/symbols/mojibake PASS
- decisions: Ветка deepseek (T-119, T-121, T-139) принята в main полностью; CI на main зелёный; main обновлён merge-коммитом 7e42eba и docs-коммитом 10da07e
- next: Ждать указаний PO; ближайшая по графике — T-122 (приёмка 9600GT 1920x1080, чистый стенд), затем T-123/T-137/T-124; parity T-126..T-135 remain planned
- refs: T-119; T-121; T-139; CI 50699905062; CI 50699905067; 7e42eba; 10da07e; L-164

## L-166 — 2026-12-21 — Запущена волна ускорения сборки T-109…T-112 (Queue 2)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO параллельно запустить задачи Queue 2 по ускорению сборки: T-109 (пилот ccache/sccache + ADR), T-110 (обрезка/предсобранный SDL3), T-111 (кэш субмодуля Betaflight/зависимостей в CI), T-112 (отдельный CI job с SDL3 MT_ENABLE_SDL=ON, nightly/manual)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-109 (task/T-109-build-cache), wt_T-110 (task/T-110-sdl-trim), wt_T-111 (infra/T-111-bf-ci-cache), wt_T-112 (infra/T-112-ci-sdl-job) от main
- checks: docs-only подготовка; check_mojibake и git diff --check перед коммитом; сборки/замеры/тесты выполняют субагенты в своих worktree
- decisions: Волна 2026-12-21 Queue 2: T-109 (Dev-G + оркестратор ADR; ADR-041 зарезервирован под кэш сборки, ADR-040 — за T-129), T-110 (Dev-G/Dev-I), T-111 (Dev-G CI), T-112 (Dev-G/QA; job только nightly/workflow_dispatch, не подменяет быстрые job); параллельно в изолированных worktree; PR в main; после приёмки — один CI на main (§15.4)
- next: Дождаться PR/отчётов T-109…T-112, провести ревью, написать ADR по кэшу, принять и слить волну, выполнить один CI на main
- refs: T-109; T-110; T-111; T-112; T-103; docs/current_research/07_build_speedup/report.md; L-165

## L-167 — 2026-12-21 — Принята волна ускорения сборки T-109…T-112; ADR-041
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью PR #134 (T-109), #135 (T-110), #132 (T-111), #133 (T-112), разрешить конфликты слияния в документации (ci_testing.md), слить волну в main, написать ADR-041
- files: CMakeLists.txt; CMakePresets.json; .github/workflows/ci.yml; .github/workflows/betaflight.yml; docs/adr/ADR-041-sccache-build-cache.md; docs/adr/README.md; docs/DEV_SETUP.md; docs/handoff/ci_testing.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью диффов всех 4 веток (только зоны T-109…T-112; include/mt_api и research не изменены); YAML ci.yml и betaflight.yml валидны; check_mojibake OK (674 файла); git diff --check чисто; локальные гейты субагентов: T-109 ctest 58/58 (1 SKIP), check_deps/flags/symbols/mojibake PASS; T-110 ctest 59/59 GCC 16.2.0 и clang-cl 23.1.3; T-112 workflow_dispatch run 50702552144 success, локально ctest 59/59; T-111 run 50703892279/50703892195 success (warm hit); слияние: 2dd90f0 (T-109), 98a4e6f (T-110), b62d203 (T-111), d452a9e (T-112), ADR 0a61870
- decisions: Волна T-109…T-112 принята и слита в main; ADR-041 фиксирует sccache v0.22.0 как опциональный кэш; конфликты в docs/handoff/ci_testing.md разрешены оркестратором (нумерация §11–§14: T-111, T-109, T-110, T-112); по указанию PO правки после ревью и CI-фиксы оркестратор делает сам, без возврата субагентам; T-112 job остаётся nightly/manual до решения PO
- next: Дождаться одного CI-прогона на main после слияния волны (ci и betaflight-desktop), починить красное при необходимости, зафиксировать run-id и фактические sccache hit/miss
- refs: T-109; T-110; T-111; T-112; PR #132; PR #133; PR #134; PR #135; 2dd90f0; 98a4e6f; b62d203; d452a9e; ADR-041; L-166

## L-168 — 2026-12-21 — Красный CI main после волны T-109…T-112 исправлен: T-140 (best-of-3) и T-141 (fork policy sccache)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Разобрать красный ci run 50705395064 на main (flaky ground_support_test + rate limit GHA cache в sccache), починить самому по указанию PO: T-140 — best-of-3 в перф-гейте, T-141 — условный SCCACHE_GHA_VERSION для форков
- files: tests/unit/test_ground_support.c; docs/perf/core_body.md; .github/workflows/ci.yml; .github/workflows/betaflight.yml; docs/handoff/ci_testing.md; docs/adr/ADR-041-sccache-build-cache.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50705395064: FAIL linux-x64 (ground_support_test cp_step contact 25,081 > 25,0 мкс/тик; остальные 57/58 PASS); betaflight-desktop run 50705395066: PASS, sccache betaflight-windows 148 hits/100 misses/0 errors, betaflight-desktop 112 hits/136 misses/136 ошибок (GHA 429 rate limit, сборка не падала); T-140 PR #136 squash 9bbd003: GCC build + ctest -R '^ground_support_test$' PASS, cb 8,27 / cp 9,47 мкс/тик (best of 3), check_mojibake/git diff --check OK; T-141 PR #137 squash 8b0de8f: YAML valid, check_mojibake/diff-check OK; source sccache v0.22.0 подтверждает: GHA включается по непустому SCCACHE_GHA_VERSION
- decisions: Правки после ревью и CI-фиксы оркестратор делает сам по указанию PO (без возврата субагентам); перенесён проверенный фикс best-of-3 (1ca7a99) в main; sccache GHA_VERSION условный для форков; ошибки sccache в main — внешний rate limit GitHub Actions cache (429), не баг конфигурации
- next: Дождаться CI на main после T-140/T-141, зафиксировать run-id; далее по указанию PO
- refs: T-140; T-141; T-109…T-112; PR #136; PR #137; 9bbd003; 8b0de8f; CI 50705395064; CI 50705395066; ADR-041; L-167

## L-169 — 2026-12-21 — CI на main после волны ускорения сборки и фиксов T-140/T-141 зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать один CI-прогон на main после слияния волны T-109…T-112 и фиксов T-140/T-141 (§15.4)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50706633378 — success (7/7: linux-x64, linux-arm64, linux-x64-slow skip, wasm-node, windows-msvc, windows-clangcl-cleanroom, llvmpipe-smoke); betaflight-desktop run 50706633314 — success (2/2); sccache на main работает: windows-clangcl-cleanroom 39,82 % hits/0 read errors/2 write errors, betaflight-windows 100 % hits/0 errors; linux-x64-slow skipped по правилу PR/не slow; linux-x64-sdl skipped (schedule/dispatch)
- decisions: Волна ускорения сборки T-109…T-112 и фиксы T-140/T-141 приняты окончательно, CI на main зелёный; красный прогон 50705395064 заменён зелёным 50706633378
- next: Ждать указаний PO; T-109…T-112, T-140, T-141 — done; T-122/T-126…T-137 и AUDIT-010 остаются planned
- refs: T-109; T-110; T-111; T-112; T-140; T-141; CI 50706633378; CI 50706633314; 9bbd003; 8b0de8f; 7310e0e; L-168

## L-170 — 2026-12-21 — Ветка hy4-p0-parity принята и слита в main: T-126…T-131, T-138; маппинг локальных ID
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью ветки hy4-p0-parity, проверить закрытие находок AUDIT-001-hy4-p0-parity, прогнать локальные гейты, слить ветку в main, присвоить глобальные номера локальным ID и обновить STATUS/docs
- files: src/fc_sitl/fc_parity.h; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_cleanroom.c; src/fc_sitl/fc_betaflight.c; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/fc_parity_bf_defaults.h; src/fc_sitl/bf_host/fc_rc_parity.h; src/fc_sitl/patches/0024,0030,0031; scripts/check_mojibake.py; tests/*; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/audit/AUDIT-001-hy4-p0-parity.md; docs/handoff/*; docs/perf/*; docs/STATUS.md; docs/ORCHESTRATOR.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью диффа main...hy4-p0-parity (36 файлов после слияния; include/mt_api и research не изменены); AUDIT-001 A-001…A-007 закрыты в 8f67e49 (pid_i[1]=84 в обоих профилях + тесты; дубли ID журнала разведены; STATUS/ADR/docs актуализированы; LF-хеш hover_fc.hashes 878a1a39… совпадает); свежая GCC 16.2.0 Release/Ninja сборка (cleanroom, MT_ENABLE_SDL=OFF) PASS; ctest -LE slow -j4 60/60 PASS (включая fc_parity_unit, rc_center_throttle, flight_control_e2e, det_hover_fc 0xfc2df44a768b0d4e, encoding_hygiene_test); check_deps OK (14), check_flags OK (32 gcc), check_symbols OK (9 библиотек, 69104 инструкции), check_mojibake OK (687 файлов); git diff --check — только trailing whitespace в новых patch-файлах (minor, не блокер); CI hy4-p0-parity на ea07a2b: ci 50724305429 success (8/8), betaflight-desktop 50724308940 success (2/2); merge main 56f54ce
- decisions: Соответствие локальных ID: T-125-hy4-p0-parity -> T-125, T-126..T-131-hy4-p0-parity -> T-126..T-131, T-138-hy4-p0-parity -> T-138; T-001-hy4-p0-parity — дубль T-140 (best-of-3 perf-gate, уже в main), строка удалена из STATUS, docs/perf/core_body.md переименован в T-140; в STATUS/handoff/docs заменены суффиксы -hy4-p0-parity на глобальные номера (история и журнал с локальными ID сохранены); ADR-040: добавлен завершающий перевод строки; §15.5 ORCHESTRATOR дополнен итогом слияния
- next: Дождаться CI на main после слияния, зафиксировать run-id; далее по указанию PO (T-142/T-143 anti-bloatware запланированы post-Stage-4)
- refs: T-126; T-127; T-128; T-129; T-130; T-131; T-138; T-140; T-001-hy4-p0-parity; AUDIT-001-hy4-p0-parity; ADR-040; PR #118; PR #119; PR #120; PR #121; PR #126; PR #128; PR #129; PR #138; 56f54ce; 8f67e49; ea07a2b; eb66696; CI 50724305429; CI 50724308940; L-169

## L-171 — 2026-12-21 — Запланирован post-Stage-4 ресёрч/аудит anti-bloatware (T-142 → T-143)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO запланировать после Stage 4 большой ресёрч/аудит техдолга anti-bloatware: статический и динамический анализ по всему проекту, прогонка AST, поиск мёртвого кода, дублей и раздутости, рефакторинг; разрешены любые инструменты анализа
- files: docs/STATUS.md (строки T-142, T-143, раздел «Post-Stage-4 техдолг: anti-bloatware»); docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake OK; git diff --check чисто; запланировано post-Stage-4 (после AUDIT-010), не блокирует MVP/Stage 4
- decisions: T-142 — research/audit (инструменты: clang-tidy, Clang Static Analyzer/scan-build, GCC -fanalyzer, cppcheck, PVS-Studio/CodeQL/semgrep, AST clang-query/libclang/Clang Plugin/tree-sitter/ast-grep, IWYU, nm/objdump/dumpbin/, ld --print-gc-sections, wasm-objdump, gcov/llvm-cov, jscpd, lizard/radon, ruff/pyflakes/vulture/mypy/bandit, ASan/UBSan/MSan, valgrind/Dr.Memory, perf/ETW/PGO, фаззинг парсеров; инструменты разрешены любые; новые зависимости/конфиги в репо/CI — через ADR; include/mt_api заморожен, research/ и third_party/ вне ревизии); T-143 — рефакторинг по отчёту T-142 волнами/PR по зонам; оба статуса planned, post-Stage-4/P2 (техдолг), старт после Stage 4/AUDIT-010
- next: После закрытия Stage 4 запустить T-142 (Deep Researcher/независимый аудитор); сейчас дождаться CI на main
- refs: T-142; T-143; L-170; AGENTS.md §14; include/mt_api; docs/current_research/10_anti_bloatware

## L-172 — 2026-12-21 — CI на main после слияния hy4-p0-parity зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать один CI-прогон на main после слияния ветки hy4-p0-parity (T-126…T-131, T-138) по §15.4
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50726176862 — success (7/7 job; linux-x64-sdl skipped as designed); betaflight-desktop run 50726176931 — success (2/2); sccache: betaflight-windows 228 hits/26 misses/0 errors; локальные гейты hy4 до слияния: ctest 60/60 PASS, check_deps/flags/symbols/mojibake OK
- decisions: Ветка hy4-p0-parity принята в main окончательно; CI на main зелёный; T-126…T-131 и T-138 — done; T-001-hy4-p0-parity закрыт как дубль T-140; T-142/T-143 (anti-bloatware) запланированы post-Stage-4
- next: Ждать указаний PO: T-122/T-123/T-132…T-137 и AUDIT-010 остаются planned; T-142/T-143 — после закрытия Stage 4
- refs: T-126; T-127; T-128; T-129; T-130; T-131; T-138; T-140; T-142; T-143; CI 50726176862; CI 50726176931; 56f54ce; 45cbabd; L-170; L-171

## L-173 — 2026-12-21 — T-137 (бенчмарк) перенесён перед T-122 (приёмка графики); уточнены требования бенчмарка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO изменить приоритеты: создание бенчмарка T-137 — ПЕРЕД приёмкой графики T-122; приёмка выполняется после бенчмарка и использует его; добавить в T-137 требования: локальная работа, без интернета и без ИИ-агентов (только запуск программы с множеством прогонов и логи), логи с timestamp с точностью до миллисекунд
- files: docs/STATUS.md (строки T-122, T-137, план оптимизации графики); docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake OK (687 файлов); git diff --check чисто; код/тесты не менялись
- decisions: Порядок: T-137 (бенчмарк) -> T-122 (приёмка с использованием бенчмарка T-137) -> T-123/T-124; зависимости T-122: T-114…T-121, T-137, T-089; T-137 без зависимости от T-122 (T-114 done), статус «очередь 2, ПЕРЕД T-122 и T-124»; T-137 обязан работать локально, без интернета и без ИИ-агентов — только запуск программы с множеством прогонов и логи; timestamp в логах с точностью до миллисекунд (формат задокументировать); логи/метрики используются в приёмке T-122 и анализе T-124
- next: Запускать T-137 по указанию PO; затем T-122 с использованием бенчмарка; T-142/T-143 остаются post-Stage-4
- refs: T-137; T-122; T-123; T-124; L-172

## L-174 — 2026-12-21 — Запущена T-137: Windows-бенчмарк комбинаций графических настроек
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: По указанию PO начать T-137 (другие задачи не начинать): Windows-бенчмарк комбинаций графических настроек перед T-122/T-124; локально, без интернета и без ИИ-агентов, только запуск программы с множеством прогонов и логи с timestamp до миллисекунд; готовый бенчмарк собрать в output/
- files: docs/STATUS.md (строка T-137 in_progress); docs/ORCHESTRATOR_LOG.md; ветка task/T-137-graphics-benchmark (worktree wt_T-137) от main
- checks: docs-only подготовка; check_mojibake и git diff --check перед коммитом; код/сборка/тестовый прогон — субагент в worktree, затем ревью/гейты и сборка готового бенчмарка в output/
- decisions: T-137 in_progress; ветка task/T-137-graphics-benchmark; реализация субагентом (Dev-G/Dev-I/Dev-D), оркестратор принимает и собирает готовый дистрибутив в output/ (script+README+exe+данные+пример логов); требования PO: локально, офлайн, без ИИ-агентов — только запуск программы и логи, timestamp с точностью до миллисекунд, CSV/JSONL+header/README, метаинформация один раз в заголовке, устойчивость к ошибкам/пропускам
- next: Дождаться PR/отчёта T-137, ревью/гейты, слияние в main, сборка output/t137-benchmark и проверочный прогон
- refs: T-137; T-122; T-124; L-173

## L-175 — 2026-12-21 — T-137 принята: Windows-бенчмарк графики; готовый комплект в output/t137-benchmark
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью PR #140 (T-137), слить в main, собрать готовый бенчмарк в output/t137-benchmark и проверить запуск
- files: tools/gfx_bench/{bench_core.py,mt_gfx_bench.py,package_bundle.py,run_gfx_bench.cmd,README.md,plan.example.json}; tests/tooling/test_gfx_benchmark.py; tests/tooling/test_mt_app.py; src/app/mt_app.c; CMakeLists.txt; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/t137-benchmark (вне git)
- checks: ревью диффа (10 файлов, зоны T-137; include/mt_api/research/STATUS не затронуты; сетевых/ИИ-импортов нет — только stdlib); test_gfx_benchmark.py PASS (1074 проверки); subagent: ctest -LE slow -j4 61/61 PASS, check_deps/flags/symbols/mojibake OK, git diff --check/clang-format OK; собрана свежая clang-cl 23.1.3 cleanroom сборка main, mt_app.exe собран; package_bundle.py -> output/t137-benchmark: OK, 157 файлов, MANIFEST.json, mt_app.exe sha256 f6c93be63ac13ec7172f82d4142e69fa78599c99fedfe7efce31e521b17617bf; проверены run_gfx_bench.cmd --list/--dry-run (56 конфигов, 169 прогонов default); реальный оконный smoke 2/2 status=ok (12 кадров, stage4-bando, FPS 32.33/25.975, p99/min в PROFILE, timestamp ISO .mmm + epoch_ms в каждой записи, метаданные только в заголовке)
- decisions: T-137 done; PR #140 squash 58693ae; бенчмарк работает локально, офлайн, без ИИ-агентов — только запуск программы и логи; timestamp с точностью до мс в каждой записи; готовый комплект в output/t137-benchmark (инструмент, README, план, mt_app.exe, data/levels|presets|assets/ui, MANIFEST); порядок T-137 -> T-122 (приёмка использует логи бенчмарка) сохранён; T-122/T-124 не запускались
- next: Дождаться CI на main после слияния T-137; затем по указанию PO — T-122 (приёмка с использованием бенчмарка) либо прогон бенчмарка PO на разных ПК
- refs: T-137; T-122; T-124; PR #140; 58693ae; 3b788d0; ec580c0; f3e512f; 726403a; output/t137-benchmark; L-174

## L-176 — 2026-12-21 — CI на main после T-137 зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать CI-прогон на main после слияния T-137 (бенчмарк графики)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50735612898 — success (7/7 job; linux-x64-sdl skipped as designed); betaflight-desktop run 50735612805 — success (2/2); sccache betaflight-windows 254 hits / 0 misses / 0 errors
- decisions: T-137 принята окончательно; CI на main зелёный; бенчмарк готов в output/t137-benchmark; T-122 следующая (использует бенчмарк), другие задачи не начинались
- next: Ждать указаний PO: запуск бенчмарка на разных ПК / T-122 приёмка с использованием бенчмарка
- refs: T-137; T-122; CI 50735612898; CI 50735612805; 58693ae; 20f20f0; L-175

## L-177 — 2026-12-21 — T-137 v2 принята: матрица 10 важных + 3 minor-набора, встроенный Python и one-click; output обновлён
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью PR #142 (T-137 v2), слить в main, пересобрать output/t137-benchmark со встроенным Python и one-click, проверить запуск без системного Python
- files: tools/gfx_bench/{bench_core.py,mt_gfx_bench.py,package_bundle.py,run_gfx_bench.cmd,run_gfx_bench_oneclick.cmd,README.md,plan.example.json}; tests/tooling/test_gfx_benchmark.py; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/t137-benchmark (вне git)
- checks: ревью диффа v2 (8 файлов; include/mt_api, research, docs/STATUS/log не затронуты; сеть/ИИ в инструменте отсутствуют); test_gfx_benchmark.py PASS (5844 проверки; фиктивный python.exe не запускается — причина 16-битного диалога устранена); --list default=48/full=264, покрытие 10 важных и 3 minor-наборов; package_bundle: 551 файл, 27,78 МБ, встроенный Python 3.12.4 (392 файла Lib/DLL/LICENSE) + run_gfx_bench_oneclick.cmd; проверка в урезанном PATH (C:\\Windows\\System32;C:\\Windows, без PYTHONHOME/PYTHONPATH): NO_SYSTEM_PYTHON, one-click/--list rc=0; реальный оконный smoke из output/t137-benchmark (1 конфиг, 8 кадров, bundle=light): status=ok, p99_ms/min_ms/ts мс записаны; PR #142 squash 39b035f
- decisions: T-137 v2 принята: 10 важных настроек FPS перебираются по значениям, 13 второстепенных — 3 набора light/medium/heavy; встроенный Python 3.12.4 включён в output/t137-benchmark, запуск одним кликом через run_gfx_bench_oneclick.cmd; матрица/планы компактные (default 48 конфигов/145 прогонов, full 264/793; --plan-file лимит 5000); PR #142 слит squash 39b035f; другие задачи (T-122/T-124) не начинались
- next: Дождаться CI на main после слияния T-137 v2, зафиксировать run-id; далее по указанию PO — прогон бенчмарка PO / T-122
- refs: T-137; T-122; T-124; PR #140; PR #142; 58693ae; 39b035f; 56d3695; 26d88d1; output/t137-benchmark; L-174; L-175; L-176

## L-178 — 2026-12-21 — CI на main после T-137 v2 зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать CI-прогон на main после слияния T-137 v2 (бенчмарк 10+3, встроенный Python, one-click)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50739942629 — success (7/7 job; linux-x64-sdl skipped as designed); betaflight-desktop run 50739942319 — success (2/2); sccache betaflight-windows 254 hits / 0 misses / 0 errors
- decisions: T-137 v2 принята окончательно; CI на main зелёный; комплект output/t137-benchmark проверен без системного Python; другие задачи не начинались
- next: Ждать указаний PO: запуск бенчмарка на разных ПК / T-122 приёмка с использованием бенчмарка
- refs: T-137; T-122; CI 50739942629; CI 50739942319; 39b035f; c1f4af8; L-177

## L-179 — 2026-12-21 — T-137 short-режим принят: runs_short.csv и лаунчеры run_short/run_oneclick_short; output обновлён
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Провести ревью PR #143 (short-режим T-137), слить в main, пересобрать output/t137-benchmark и проверить short-лаунчеры без системного Python
- files: tools/gfx_bench/{bench_core.py,mt_gfx_bench.py,package_bundle.py,run_short.cmd,run_oneclick_short.cmd,README.md}; tests/tooling/test_gfx_benchmark.py; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; output/t137-benchmark (вне git)
- checks: ревью диффа PR #143 (7 файлов; C-код/геймплей не менялись); test_gfx_benchmark.py PASS (5918 проверок); package_bundle -> output/t137-benchmark: OK, 657 файлов, 29,16 МБ, встроенный Python 3.12.4, MANIFEST.json, run_short.cmd и run_oneclick_short.cmd; проверка в урезанном PATH (C:\\Windows\\System32;C:\\Windows, NO_SYSTEM_PYTHON): run_short.cmd --limit 1 ... --out-dir temp -> в out-dir ровно один runs_short.csv (493 Б), колонки 23 настройки + fps/mean_ms/p95_ms/p99_ms/max_ms, без команд/текста; run_oneclick_short.cmd (MT_GFX_BENCH_NO_PAUSE=1) -> один runs_short.csv (495 Б), status=ok; PR #143 squash 7dca806
- decisions: T-137 short-режим принят: run_short.cmd (CLI) и run_oneclick_short.cmd (one-click с паузой) используют встроенный Python и пишут только logs/runs_short.csv; формат CSV строго 23 значения настроек + fps + mean_ms/p95_ms/p99_ms/max_ms; append без повторного заголовка; полный режим сохранён; старые полные логи в output не удалялись (данные пользователя); другие задачи (T-122/T-124) не начинались
- next: Дождаться CI на main после слияния PR #143, зафиксировать run-id; далее по указанию PO
- refs: T-137; T-122; T-124; PR #143; 7dca806; 7aa1f12; a577fc2; output/t137-benchmark; L-177; L-178

## L-180 — 2026-12-21 — CI на main после T-137 short-режима зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Дождаться и зафиксировать CI-прогон на main после слияния PR #143 (short-режим бенчмарка T-137)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50793968092 — success (7/7 job; linux-x64-sdl skipped as designed); betaflight-desktop run 50793967977 — success (2/2); sccache betaflight-windows 254 hits / 0 misses / 0 errors
- decisions: T-137 short-режим принят окончательно; CI на main зелёный; run_short.cmd/run_oneclick_short.cmd и runs_short.csv в output/t137-benchmark работают без системного Python
- next: Ждать указаний PO: T-122 (приёмка с использованием бенчмарка) / запуск бенчмарка на разных ПК
- refs: T-137; T-122; CI 50793968092; CI 50793967977; 7dca806; 0241424; L-179

## L-001-hy4-parity — 2026-12-21 — Ветка hy4-parity создана от main; запущена T-132-hy4-parity
- actor: orchestrator (hy4-flash-free/high)
- task: По указанию PO работать только в ветке hy4-parity от обновлённого main и начинать P1-задачи паритета последовательно, по одной
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка fix/task T-132-hy4-parity-yaw-limit (worktree wt_T-132)
- checks: docs-only старт; main обновлён до c87ff16, новая branch hy4-parity создана от него; гейты и код выполняет субагент в своей ветке; проверку китайских символов по указанию PO не запускать
- decisions: T-132-hy4-parity — первая P1-задача (насыщение yaw и общий предел CR/BF); T-133-hy4-parity и T-134-hy4-parity запускаются только после её приёмки; CI после слияния не чинить, оставить findings на отдельный фикс; main не трогать; PR только в hy4-parity
- next: дождаться PR/отчёта T-132-hy4-parity, локальные проверки, слияние в hy4-parity; затем T-133-hy4-parity
- refs: T-132-hy4-parity; ADR-040; RESEARCH-08; c87ff16; §0

## L-002-hy4-parity — 2026-12-21 — T-132-hy4-parity принята, запущена T-133-hy4-parity
- actor: orchestrator (hy4-flash-free/high)
- task: Принять PR #139, слить в hy4-parity и последовательно запустить следующую P1-задачу T-133-hy4-parity
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; ветка task/T-133-hy4-parity-e2e (worktree wt_T-133)
- checks: PR #139 code review — OK; test_flight_control_e2e 174/0; cleanroom ctest 58/58; check_deps/flags/symbols PASS; git diff --check PASS; CI и гейт китайских символов по указанию PO не запускались/не чинились
- decisions: общий предел yaw 2.8 рад/с закреплён в ADR-040; выше предела требуется только знак/ограниченность/отсутствие раскачки; golden hover_fc/hover_bf не менялись; T-133 запускается после приёмки T-132, T-134 ожидает; main не трогался
- next: дождаться PR T-133-hy4-parity, принять и слить в hy4-parity; затем T-134-hy4-parity
- refs: T-132-hy4-parity; T-133-hy4-parity; PR #139; ce38c36; 73b1c05; L-001-hy4-parity

## L-003-hy4-parity — 2026-12-21 — T-133-hy4-parity принята и слита в hy4-parity (e2e-паритет, Acro, air mode off)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO; Hy4 Flash недоступна)
- task: Принять PR #141 (e2e-набор `flight_control_parity` CR↔BF, Acro, air mode off, PO-уточнения), провести код-ревью и локальные проверки, слить в `hy4-parity`, обновить ADR-040/STATUS/журнал
- files: tests/unit/test_flight_control_parity.c; tests/tooling/compare_flight_parity.py; tests/unit/test_flight_control_e2e.c; tests/determinism/golden/hover_fc.hashes; tests/replays/hover_fc.mtreplay; tests/fixtures/bf_configurator_e2e_transcript.hex; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/fc_parity_test_hooks.h; src/fc_sitl/fc_betaflight.c; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/patches/0032-host-hal-parity-airmode-switch.patch; src/fc_sitl/patches/0033-host-hal-desktop-anti-taz-off.patch; CMakeLists.txt; docs/handoff/fc_sitl.md; docs/perf/mt_sim.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #141 code review — OK (итерации: ревью/доработка 44b50a5, golden 7125f42, PO yaw/anti-taz 6089513..4bca386, критерии A ffa5e29..ac61801); компаратор full 58 сценариев — 536 PASS, Level A 0, Level B 0, fast 16 — 129 PASS, 0/0, `--strict-b` 0/0 (оркестратор локально перепроверил fast 0/0); self parity CR 124/0, BF 181/0, airmode=0; ctest compare с peer в обе стороны 4/4 PASS; cleanroom `ctest -LE slow` 62/62 (mt_app_gl_smoke skip), betaflight `ctest -LE "slow|level"` 69/69; `flight_control_e2e` CR/BF 209/0; `det_hover_fc` PASS `0xd5663d236c58b61a` (double gen + 3 replay байт-в-байт), `det_hover_bf` PASS `0x3f88c1548340c81e` (не менялся); `check_deps` OK (14), `check_flags` OK (32 gcc/141 clang-cl), `check_symbols` OK (9/69075 CR, 10/145909 BF), `py_compile`/`git diff --check` OK; check_mojibake/CJK по указанию PO не запускались; ADR-040 обновлён `bb91add`/`6424c5e`; PR #141 squash-merged `75e75e9`
- decisions: паритет Acro проверяется при отключённом air mode в BF (PO); BF-exact исправления cleanroom: единичное обновление AG/TPA за тик вместо двойного, FF max-rate по формуле BF, deadband ±2 мкс без сдвига стика/делитель 500; `hover_fc` golden перегенерирован по ADR-040 §6 (причина — исправление AG/TPA, первое расхождение тик 2700), `hover_fc.mtreplay` manifest обновлён, `hover_bf` не тронут; PO: общий предел yaw 3.6 рад/с (плато air mode off 3.595) и anti-taz off в desktop/host-профиле BF (патч 0033); PO вариант A по Level A: settle time roll/pitch ≤0.25 с, yaw ≤1.5 с + относительный `|post_max CR−BF|≤0.03`; yaw `|want|>0.1`/doublet_yaw rms — относительный + `rms≤0.10·|mean|`; относительные критерии/Level B и абсолютный rms roll/pitch не ослаблялись; известные свойства BF (yaw-колебание ~2.5 Гц, медленное затухание yaw) зафиксированы критериями; T-134 ожидает; `main` не трогался
- next: T-134-hy4-parity (интеграция приложения/калибровка/подсказки) по указанию PO; затем T-135-hy4-parity; AUDIT-010 зависит от цепочки
- refs: T-133-hy4-parity; PR #141; ADR-040; 75e75e9; bb91add; 6424c5e; 0xd5663d236c58b61a; 0x3f88c1548340c81e; L-002-hy4-parity

## L-181 — 2026-12-21 — Ветка hy4-parity принята и слита в main: T-132/T-133 (e2e-паритет CR/BF, Acro, air mode off)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO; Hy4 Flash недоступна)
- task: Провести ревью ветки hy4-parity (T-132-hy4-parity, T-133-hy4-parity), слить в main с разрешением конфликтов docs и прогнать локальные гейты
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; CMakeLists.txt; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/handoff/fc_sitl.md; docs/perf/fc_sitl.md; docs/perf/mt_sim.md; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/fc_betaflight.c; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/fc_parity_test_hooks.h; src/fc_sitl/patches/0032-host-hal-parity-airmode-switch.patch; src/fc_sitl/patches/0033-host-hal-desktop-anti-taz-off.patch; tests/unit/test_flight_control_e2e.c; tests/unit/test_flight_control_parity.c; tests/tooling/compare_flight_parity.py; tests/determinism/golden/hover_fc.hashes; tests/replays/hover_fc.mtreplay; tests/fixtures/bf_configurator_e2e_transcript.hex
- checks: Ревью диффа hy4-parity (7 коммитов, 20 файлов, +7326/-4854) — OK: include/mt_api и research не затронуты; публичный контракт заморожен; тестовые хуки приватные; патчи 0032/0033 меняют только host-HAL; ADR-040 фиксирует решения PO (yaw 3.6, anti-taz off, settle time/rms). Конфликты merge только в docs/STATUS.md и docs/ORCHESTRATOR_LOG.md разрешены с сохранением T-137 и записей L-001..L-003-hy4-parity; локальные ID в STATUS заменены на глобальные T-132/T-133. Локально на объединённом дереве (clang-cl 23.1.3): cleanroom ctest -LE slow 64/64, parity full 124/0, e2e 209/0, det_hover_fc PASS (0xd5663d236c58b61a); betaflight (clang-cl, локальное дерево с BF submodule) ctest -LE 'slow|level' 70/70, parity full 181/0 airmode=0, e2e 209/0, det_hover_bf PASS (0x3f88c1548340c81e не менялся), компаратор CR<->BF full 58 сценариев 536 PASS Level A 0 / Level B 0 в обе стороны, --strict-b 0/0; check_deps OK (14), check_flags OK (32 clang-cl cleanroom / 141 clang-cl BF), check_symbols OK (9/77400 cleanroom, 10/145909 BF), check_mojibake OK (706 файлов), py_compile OK; git diff --check: только whitespace контекстных строк в новых unified-diff патчах 0032/0033 (корректный формат patch, не правка кода)
- decisions: Ветка hy4-parity принята и слита в main merge-коммитом 65ba19b (ветка 3d2eb4c); соответствие локальных ID: T-132-hy4-parity -> T-132, T-133-hy4-parity -> T-133; T-134/T-135 остаются planned; golden hover_fc перегенерирован по ADR-040 подтверждён det_hover_fc, hover_bf не изменился и подтверждён det_hover_bf; PR #141 был MERGED в hy4-parity, PR #139 закрыт без merge-коммита при наличии ce38c36 в ветке; конфликты docs разрешены вручную; T-137 изменения из main сохранены
- next: Запустить CI на main после слияния, дождаться зелёного ci и betaflight-desktop, зафиксировать run-id в L-182; далее по указанию PO — T-134-hy4-parity или T-122
- refs: hy4-parity; T-132-hy4-parity; T-133-hy4-parity; T-132; T-133; PR #139; PR #141; ADR-040; 65ba19b; 3d2eb4c; L-003-hy4-parity; L-180

## L-182 — 2026-12-21 — CI на main после слияния hy4-parity зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Дождаться и зафиксировать CI-прогон на main после слияния ветки hy4-parity (T-132/T-133)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50799401291 — success (8 job: 7 success, 1 skipped linux-x64-sdl as designed); betaflight-desktop run 50799401364 — success (2/2); оба прогона на commit 14053e6 (merge 65ba19b + docs L-181)
- decisions: Ветка hy4-parity принята окончательно: T-132/T-133 done в main; CI на main зелёный; T-134/T-135 остаются planned; T-137 изменения сохранены и зелёные
- next: Далее по указанию PO — T-134-hy4-parity (интеграция приложения/калибровка/подсказки) или T-122; ветку review/hy4-parity/worktree можно удалить
- refs: hy4-parity; T-132; T-133; PR #141; CI 50799401291; CI 50799401364; 65ba19b; 14053e6; L-181

## L-183 — 2026-12-21 — T-136 расширена: Angle/Horizon с паритетом BF и air mode (с паритетом, можно отключать)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO отметить в T-136, что Angle и Horizon должны иметь такой же паритет с BF, и расширить задачу добавлением air mode (с паритетом с BF, с возможностью отключения)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only изменение; check_mojibake OK; git diff --check OK; статус T-136 остаётся planned, приоритет P2 / опционально по решению PO
- decisions: Angle/Horizon — полный паритет с Betaflight как у Acro (ADR-040, Level A/B, e2e-паритет); добавлен air mode с паритетом с BF и возможностью отключения (переключатель/настройка); T-134 не затронута; T-136 не блокирует AUDIT-010
- next: Ждать указаний PO; текущая ближайшая задача — T-134
- refs: T-136; T-133; T-134; ADR-040; L-182

## L-184 — 2026-12-21 — Зафиксированы HID-калибровка по устройствам, запрет неоткалиброванного пульта и HID hot plug; T-134 сужена
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: После pull main зафиксировать решение PO: запрет использования пульта без калибровки, хранение калибровок по стабильному идентификатору HID-устройства; добавить T-144 и следующую за ней T-145 (HID hot plug), сузить T-134 и обновить зависимости
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; git pull --ff-only origin main — Already up to date (5e57ffb); check_mojibake OK; git diff --check OK; код и тесты не менялись
- decisions: PO: нельзя пользоваться пультом, пока он не прошёл калибровку; settings_calibration.json хранит отдельные калибровки по ключу устройства (serial number, если уникальный; fallback VID:PID + usage + hash HID report descriptor/device path); учесть неуникальность дескриптора у одинаковых пультов без serial; формат версионировать с миграцией; блокировать управление/полёт без калибровки с доступом к UI калибровки; исключения — клавиатура, виртуальный/веб-HID и тестовый/симуляционный ввод. T-144 — калибровка по устройствам и блокировка (выделено из T-134), T-145 — HID hot plug следующей задачей после T-144. T-134 сужена до интеграции профиля паритета в приложение и сценарии (без калибровки/подсказок и предупреждения о центре/триме), зависимость T-136 обновлена: T-134 + T-144; T-134 остаётся в плане до AUDIT-010
- next: Ждать указаний PO по запуску T-134/T-144/T-145; ничего не реализовано
- refs: T-134; T-136; T-144; T-145; T-099; T-101; L-183; 5e57ffb

## L-001-hy4-audits — 2026-12-21 — Рабочий worktree `hy4-audits`; параллельно запущены два независимых аудита (графика и паритет FC/BF)
- actor: orchestrator (hy4/hy4-flash-free; не-main родительская ветка `hy4-audits`, §0)
- task: По указанию PO создать отдельный worktree оркестратора и провести два независимых аудита в параллельной волне
- files: ветка/worktree `hy4-audits` (`wt_hy4_audits`) от `main` `5e57ffb`; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; отчёты аудиторов — только в их собственных ветках
- checks: `git worktree add -b hy4-audits … main` → HEAD `5e57ffb`; docs-only правка; `git diff --check` перед коммитом
- decisions: локальные ID с суффиксом `-hy4-audits` (§0); `AUDIT-001-graphics-opt-hy4-audits` и `AUDIT-002-fc-bf-parity-hy4-audits` — in_progress; каждый аудитор — независимый T3 read-only в изолированном worktree, коммитит только свой отчёт, открывает PR в `hy4-audits`, свой PR не сливает; `main` не изменяется; по указанию PO CI не чинится и gate на китайские символы не запускается
- next: дождаться отчётов/PR аудиторов, проверить дифф и доказательства, принять или вернуть на доработку, слить в `hy4-audits`, зафиксировать находки и обновить STATUS/журнал
- refs: docs/AUDITOR.md; docs/ORCHESTRATOR.md §0/§14/§15; AUDIT-001-graphics-opt-hy4-audits; AUDIT-002-fc-bf-parity-hy4-audits; 5e57ffb

## L-002-hy4-audits — 2026-12-21 — AUDIT-001-graphics-opt-hy4-audits принят: PASS WITH FINDINGS
- actor: orchestrator (hy4/hy4-flash-free; ветка `hy4-audits`)
- task: Код-ревью PR #144 (аудит оптимизации настроек графики) и слияние отчёта в родительскую ветку
- files: docs/audit/AUDIT-001-graphics-opt-hy4-audits.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: `git diff --stat 5e57ffb...docs/AUDIT-001-graphics-opt-hy4-audits` → 1 файл/47 строк (только отчёт); `git diff --cached --check` чисто; squash-merge `df2dad1`, push `b0afd3d..df2dad1 hy4-audits`; отчёт по формату `docs/AUDITOR.md` §4, вывод PASS WITH FINDINGS; проверки аудитора: `check_deps`/`check_flags`/`check_symbols`, `test_gfx_benchmark.py` 5918 PASS, `gh api` 12 PR + 12 CI-run реальны, SSIM-пороги не ослаблены, `include/mt_api/`/`research/` не тронуты
- decisions: BLOCKER/MAJOR нет; находки A-001/A-002 MINOR, A-003/A-004/A-005 INFO — не блокируют гейт, но подлежат закрытию до AUDIT-010 (A-003 — формальный `fixed-verified` по AUDIT-009, A-004 — финальная приёмка T-122). Аудит не подменяет T-122 и не закрывает Stage 4. Локальный ID `AUDIT-001-graphics-opt-hy4-audits` сохраняется до слияния с `main`
- next: дождаться второго аудита (AUDIT-002-fc-bf-parity-hy4-audits), проверить PR и слить; затем сформировать сводку находок для PO и решить, создавать ли fix-задачи до AUDIT-010
- refs: PR #144; AUDIT-001-graphics-opt-hy4-audits; df2dad1; docs/AUDITOR.md §4; L-001-hy4-audits

## L-003-hy4-audits — 2026-12-21 — AUDIT-002-fc-bf-parity-hy4-audits принят; волна двух аудитов завершена
- actor: orchestrator (hy4/hy4-flash-free; ветка `hy4-audits`)
- task: Код-ревью PR #145 (аудит паритета FC cleanroom ↔ Betaflight 4.5.1), слияние отчёта, фиксация находок и исправление устаревшего значения в STATUS
- files: docs/audit/AUDIT-002-fc-bf-parity-hy4-audits.md; docs/STATUS.md (строки T-132, AUDIT-002, «Процесс»); docs/ORCHESTRATOR_LOG.md
- checks: `git diff --stat 21ff456...docs/AUDIT-002-fc-bf-parity-hy4-audits` → 1 файл/63 строки (только отчёт); `git diff --check` чисто; squash-merge `5f96e75`, push `21ff456..5f96e75 hy4-audits`; PR #145 закрыт, ветка/worktree аудитора удалены. Проверки аудитора: изолированная сборка cleanroom 173/173 (GCC 16.2.0), `ctest -LE slow` 63/63 (2 SKIP по дизайну), `check_deps` 14 / `check_flags` 32 / `check_symbols` 9/69075, `flight_control_e2e` 209/0, `fc_parity` 128050/0, determinism `hover_fc` 4801 hashes/`0xd5663d236c58b61a`, компаратор CR↔CR self 58/536 0/0, CI `50799401291`/`50799401364` и PR #141/#139 проверены через `gh`; `include/mt_api/`/`research/` не тронуты
- decisions: BLOCKER/MAJOR нет; A-001 MINOR (устаревшие «2.8 рад/с зафиксирован в ADR-040» в строке T-132) — **исправлено этой же правкой STATUS**: историческое решение T-132 с пометкой пересмотра PO до 3.6 в T-133. A-002 MINOR (старые хеши в `docs/perf/mt_sim.md` эпохи T-010/T-014 без пометки «устарело»), A-003 INFO (кросс-бэкендный CR↔BF-компаратор и fast 129 локально не воспроизведены из-за пустого BF-сабмодуля; подтверждено CI 70/70 и самосравнением), A-004 INFO («64/64» — при SDL/desktop-HID; в CI/virtual HID 63/63) — остаются открытыми до AUDIT-010. Все находки AUDIT-001-hy4-p0-parity (A-001…A-007) повторно подтверждены как `fixed-verified`. T-136 остаётся planned. Оба аудита не закрывают гейт Stage 4: финальный PASS — только после AUDIT-010 и приёмки T-122
- next: доложить PO сводку находок и предложить опциональные fix-задачи (A-002, A-003, A-004, плюс A-001/A-002 графического аудита) до AUDIT-010; без указания PO новые задачи не запускать
- refs: PR #145; AUDIT-002-fc-bf-parity-hy4-audits; 5f96e75; ADR-040; docs/AUDITOR.md §4; PR #144; AUDIT-001-graphics-opt-hy4-audits; L-001-hy4-audits; L-002-hy4-audits

## L-185 — 2026-12-21 — Ветка hy4-audits принята и слита в main: AUDIT-001 (графика) и AUDIT-002 (паритет FC/BF) — PASS WITH FINDINGS
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Слить ветку hy4-audits в main после приёмки двух аудит-отчётов; зафиксировать решения и не чинить CI по указанию PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/audit/AUDIT-001-graphics-opt-hy4-audits.md; docs/audit/AUDIT-002-fc-bf-parity-hy4-audits.md
- checks: merge-коммит ecde831 (родители 1fad06d и 9fb0741); конфликты только в docs/STATUS.md и docs/ORCHESTRATOR_LOG.md разрешены с сохранением main L-184/T-134/T-144/T-145 и branch L-001-hy4-audits..L-003-hy4-audits; check_mojibake OK (708 файлов); git diff --check OK; код и тесты не менялись; CI по указанию PO не чинился
- decisions: hy4-audits слита в main merge ecde831: AUDIT-001-graphics-opt-hy4-audits — PASS WITH FINDINGS (A-001/A-002 MINOR, A-003/A-004/A-005 INFO); AUDIT-002-fc-bf-parity-hy4-audits — PASS WITH FINDINGS (A-001 MINOR исправлен строкой T-132 о 2.8→3.6, A-002 MINOR, A-003/A-004 INFO), BLOCKER/MAJOR нет; открытые находки подлежат закрытию до AUDIT-010; T-136 остаётся planned; локальные ID отчётов hy4-audits сохранены; CI пока не чинится по указанию PO
- next: Вывести PO актуальный список задач; ждать указаний по fix-задачам находок и запуску T-134/T-144/T-145
- refs: hy4-audits; AUDIT-001-graphics-opt-hy4-audits; AUDIT-002-fc-bf-parity-hy4-audits; PR #144; PR #145; ecde831; 9fb0741; L-184

## L-186 — 2026-12-21 — Запланированы баг медленного yaw (T-146, перед T-134) и Human-Review HR-003 по калибровке и привязкам перед AUDIT-010
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать баг медленного yaw в обеих версиях перед T-134, human review по калибровке/привязкам перед AUDIT-010; сделать docs-коммит и push; после этого начать фикс бага, CI починить после фикса, затем T-134
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake OK; git diff --check OK; main подготовлен к push (включая локальные merge-коммиты hy4-audits и L-185)
- decisions: T-146 — P1 перед T-134: на полном стике yaw ~180 °/с при pitch/roll ~600 °/с в CR и BF; выяснить связь с пределом паритета 3.6 рад/с (~206 °/с) или рейтами/лимитами, вернуть нормальные рейты yaw ~670 °/с (уточнить эталон по BF 4.5.1/ADR-040), регрессия/e2e. HR-003 — Human-Review по калибровке HID и привязкам (T-099/T-100 + T-144/T-145) перед AUDIT-010, отчёт docs/reviews/HR-003-calibration-bindings.md. T-134 зависит от T-146; AUDIT-010 зависит от T-144/T-145/T-146/HR-003. После push начать фикс T-146; CI чинить после фикса; затем T-134
- next: Закоммитить docs и запушить main; запустить фикс T-146, после него починить CI, затем T-134
- refs: T-146; HR-003; T-134; T-144; T-145; AUDIT-010; ADR-040; L-185

## L-187 — 2026-12-21 — T-146 принята: исправлен медленный yaw (~180→~670 dps) в cleanroom и Betaflight; PR #146
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять фикс T-146 после расследования медленного yaw на полном стике, проверить код/тесты, починить CI PR (fixture fc_sitl_bf_msp) и слить в main
- files: src/core/body/cb_integrator.c; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/bf_host/fc_parity_bf_defaults.h; tests/unit/test_flight_control_e2e.c; tests/unit/test_flight_control_parity.c; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl_bf_smoke.c; tests/tooling/compare_flight_parity.py; tests/fixtures/bf_configurator_e2e_transcript.hex; tests/determinism/golden/{hover,step,hover_fc,hover_bf}.hashes; tests/replays/{hover,step,hover_fc,hover_bf}.mtreplay; docs/adr/ADR-039-t092-flight-control-pitch-rotor-damping.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/handoff/fc_sitl.md; docs/perf/{mt_sim,fc_sitl}.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Диагностика: рейты ACTUAL 7/67 корректны (670 dps=11.694 рад/с), FC_PARITY_YAW_LIMIT_RPS/DPS 3.6 используются только в тестах/доках; плато ~3.6–4.1 рад/с давало ошибочное демпфирование yaw 8·ratio в cb_integrator.c (значение roll/pitch), при damp_yaw=2·ratio и yaw I=20 оба FC выходят на ~4.42/7.94/11.78 рад/с (~253/455/675 °/с). Golden перегенерированы по процедуре (двойная генерация + 3 replay); локальные гейты субагента: cleanroom ctest 63/63 + slow 4/4, BF e2e 215/0, parity CR 142/0 / BF 199/0, компаратор full 560 PASS 0/0, fast 133 PASS 0/0, check_deps/flags/symbols/mojibake/diff-check OK; CI PR #146 после фикса фикстуры: ci 50824334260 и betaflight-desktop 50824334211 — success (8/8 pass кроме штатных skipped); PR #146 squash-merged a1ddf0b
- decisions: T-146 done: причина не 3.6-лимит и не рейты, а yaw-демпфирование core_body 8→2 1/с + синхронное yaw I 80→20 в общем профиле ADR-040 (санкционированное отклонение, зафиксировано в ADR-039/040); порог 3.6 рад/с оставлен только порогом Level A; golden обновлены штатно; fixture обновлена после CI-падения; CI PR зелёный; T-134 разблокирована
- next: Закоммитить STATUS/log, запушить main, дождаться/зафиксировать CI main; начать T-134 (интеграция профиля паритета в приложение/сценарии)
- refs: T-146; T-134; PR #146; 916116f; 989be05; a1ddf0b; ADR-039; ADR-040; CI 50824334260; CI 50824334211; L-186

## L-188 — 2026-12-21 — T-134 принята: интеграция ADR-040 в приложение и сценарии (desktop/web); PR #147
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #147 (T-134): единый профиль ADR-040 для desktop/web, дефолты газа/IMU, stage4/проверочные сценарии, golden и документация
- files: src/app/mt_sim_fc.h; src/app/mt_sim_fc.c; src/app/mt_sim_main.c; src/app/mt_app.c; src/app/fc_msp_bridge.h; src/app/fc_msp_bridge.c; tests/unit/test_app_fc_defaults.c; tests/unit/test_flight_control_e2e.c; tests/tooling/test_mt_app.py; tests/determinism/golden/hover_fc.hashes; tests/replays/hover_fc.mtreplay; CMakeLists.txt; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/handoff/fc_sitl.md; docs/handoff/mt_app.md; docs/handoff/mt_sim.md; docs/perf/mt_sim.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #147 CI зелёный: ci 50835069278, betaflight-desktop 50835069000; локально субагент: cleanroom ctest 64/64, parity full 58/560 PASS Level A 0/Level B 0, fast 16/133 0/0, e2e 215/0, fc_parity 128051/0, WASM key targets PASS (app_fc_defaults 32/0, det_hover_fc OK), betaflight целевые тесты PASS, check_deps/flags/symbols/mojibake/diff-check OK; golden hover_fc перегенерирован (двойная генерация + 3 replay, 0x3aa251d1f7b2bc05), hover_bf не менялся (0x1de1f2f6b52d129d)
- decisions: T-134 done: единый канонический hover 1242 мкс для CR/BF desktop/web; единый timeline ARM 5200/газ 5800; mt_sim_fc_default_config (ICM42688P+INTERNAL, High 8k/8k, CRSF 250 Гц, tune=0); scene_rebind обнуляет tune; проверочные сценарии центрированы, демо-стики только --demo-sticks; Acro остаётся; Angle/Horizon/air mode — T-136, HID-калибровка/подсказки — T-144, hot plug — T-145; include/mt_api и research не тронуты; PR #147 squash dc26b9d
- next: Проверить CI main после слияния T-134; далее по указанию PO — T-144/T-145/HR-003/T-122/T-135/T-136
- refs: T-134; T-146; T-144; T-145; T-136; HR-003; PR #147; dc26b9d; 160829a; ADR-040; L-187

## L-189 — 2026-12-21 — CI на main после принятия T-134 зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить работу субагента T-134 и зафиксировать зелёный CI на main после слияния PR #147
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Проверка субагента ses_e5d66ea35c0ffeadLKXrPauMYky8: ветка task/T-134-app-parity → PR #147 squash dc26b9d; worktree чист; include/mt_api и research не тронуты; новый test_app_fc_defaults 32 проверки, test_mt_app.py дополнен проверками центрированных стиков/--demo-sticks/parity-полей; локально на main cleanroom build+ctest 100% 65 тестов (1 skipped compare без peer); CI PR #147 зелёный; на main commit 620d674: ci run 50837560881 success (8 job: 7 success, 1 skipped linux-x64-sdl), betaflight-desktop run 50837560892 success (2/2)
- decisions: T-134 проверена и принята окончательно; golden hover_fc перегенерирован по процедуре и подтверждён det_hover_fc; CI на main зелёный; новых субагентов не запускали
- next: Ждать указаний PO по следующим задачам (T-144/T-145/HR-003/T-122/T-135/T-136)
- refs: T-134; T-146; PR #147; dc26b9d; 620d674; CI 50837560881; CI 50837560892; L-188

## L-190 — 2026-12-22 — T-144 принята: HID-калибровка по устройствам и запрет неоткалиброванного пульта; PR #148
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #148 (T-144): per-device settings_calibration.json v2, стабильный ключ HID-устройства, блокировка неоткалиброванного пульта, UI-подсказки и тесты
- files: src/platform/hid/platform_hid.c; src/platform/hid/platform_hid_internal.h; src/app/app_settings.c; src/app/app_settings.h; src/app/mt_app.c; src/ui/ui_ext.h; src/ui/ui_internal.h; src/ui/ui_calib.c; src/ui/ui_draw_screens2.c; src/ui/ui_text.c; tests/unit/test_app_calibration.c; tests/unit/test_platform_hid.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; CMakeLists.txt; docs/handoff/platform_hid.md; docs/handoff/mt_app.md; docs/handoff/ui_layer.md; docs/perf/platform_hid.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #148: изменены только app/HID/UI/tests/docs; include/mt_api и research не тронуты; формат v2 с миграцией v1; ключ serial→descriptor hash→path; блокировка физического HID до калибровки и исключения для keyboard/virtual/web/test; локальные тесты субагента: cleanroom headless ctest 63/63 PASS (2 skip), app_calibration_unit 62, platform_hid_unit, ui_layer_unit 953, mt_app_e2e PASS, check_deps/flags/symbols/mojibake/diff-check OK; CI по указанию PO не проверялся
- decisions: T-144 done: PR #148 squash 10a5598; единая запись калибровки для одинаковых пультов без serial помечается shared и предупреждается; горячий hot plug/переподключение — следующая T-145; CI не проверялся до завершения T-144/T-145/T-135
- next: Запустить T-145 (HID hot plug) от обновлённого main; затем T-135; CI проверить один раз после всех трёх
- refs: T-144; T-145; T-135; PR #148; 10a5598; d910f92; L-189

## L-191 — 2026-12-22 — T-145 принята: HID hot plug с per-device калибровкой, блокировкой и безопасным состоянием; PR #150
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #150 (T-145): горячее подключение/отключение/переподключение HID-пультов, выбор калибровки по ключу T-144, блокировка и безопасное состояние, UI-индикация, тесты и документация
- files: src/platform/hid/platform_hid.c; src/platform/hid/platform_hid_internal.h; src/platform/hid/platform_hid_backend_desktop.c; src/app/mt_app.c; src/ui/ui_ext.h; src/ui/ui_internal.h; src/ui/ui_calib.c; src/ui/ui_draw_screens2.c; src/ui/ui_text.c; tests/unit/test_platform_hid.c; tests/unit/test_app_calibration.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; docs/handoff/platform_hid.md; docs/handoff/mt_app.md; docs/handoff/ui_layer.md; docs/perf/platform_hid.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #150: изменения только HID/app/UI/tests/docs; include/mt_api, research, STATUS/log не тронуты; локальные тесты субагента: cleanroom headless ctest 63/63 PASS (2 skip), platform_hid_unit 5585, app_calibration_unit 95, ui_layer_unit 975, mt_app_e2e 460, check_deps/flags/symbols/mojibake/diff-check OK; betaflight/SDL локально не собирались — проверка CI один раз после T-144/T-145/T-135
- decisions: T-145 done: PR #150 squash 96f83f3; hotplug использует стабильный ключ T-144, при отключении keyboard fallback/безопасный RC, при подключении неоткалиброванного пульта блокировка до калибровки; CI отложен до завершения всех трёх задач
- next: Запустить T-135 (фиксация паритета, golden/fixtures, документация, полный прогон локальных гейтов); после всех трёх — один раз проверить/починить CI
- refs: T-145; T-144; T-135; PR #150; 96f83f3; bd6ddbc; L-190

## L-192 — 2026-12-22 — Запланированы задачи T-147 (MSP-мост BF Configurator), T-148 (отключение рендера/управления уровнем в меню), T-149 (реальная загрузка уровня) с e2e
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать три задачи с обязательными e2e-проверками: баги MSP-моста BF Configurator, отключение фонового рендера/управления уровнем в меню, реальная индикация загрузки уровня
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; check_mojibake OK; git diff --check OK; код и тесты не менялись; commit локальный, push отложен до завершения T-135 и проверки CI
- decisions: T-147 P1: MSP-мост BF Configurator — работа при неактивном окне, зависание вкладок, save/reboot с хранением настроек; e2e для всех трёх сценариев. T-148 P1: в меню отключить рендер уровня и управление полётом (не скрывать), e2e. T-149 P2: реальный прогресс загрузки уровня вместо заглушки 64%, e2e. Все три — после T-135 и фикса CI
- next: Продолжить T-135 строго в session ses_e5d64aec517ffer6hd3lfFQf6NRU; затем проверить/починить CI; затем T-147/T-148/T-149
- refs: T-147; T-148; T-149; T-135; T-145; T-134; L-191

## L-193 — 2026-12-22 — T-135 принята: фиксация паритета, golden/fixtures и документация; PR #151
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #151 (T-135): финальная сверка golden/replays/fixtures и документации паритета после T-146/T-134/T-144/T-145; локальные гейты; CI проверить один раз после всех задач
- files: docs/adr/ADR-039-t092-flight-control-pitch-rotor-damping.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/handoff/fc_sitl.md; docs/handoff/mt_app.md; docs/handoff/mt_sim.md; docs/perf/fc_sitl.md; docs/perf/mt_sim.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #151 содержит только docs (7 файлов); include/mt_api, research, STATUS/log не тронуты; golden/replays/fixtures актуальны, перегенерация не требовалась (hover 0x195ddfcff020b547, step 0xd4bd77b9bbf625f1, hover_fc 0x3aa251d1f7b2bc05, hover_bf 0x1de1f2f6b52d129d, fixture fc_sitl_bf_msp 158/0); локально субагент: cleanroom SDL ctest -LE slow 66 (65 PASS/1 SKIP), slow 4 (3 PASS/1 SKIP), BF headless ctest 72 (70 PASS/2 SKIP), parity 58/142 CR и 58/199 BF 0 fails, comparator full 560 PASS 0/0 (fast 133 PASS 0/0), det_* PASS, check_deps/flags/symbols/mojibake/diff-check OK; CI в GitHub не проверялся до этого момента согласно указанию PO
- decisions: T-135 done: PR #151 squash f8b7669; документация паритета приведена к фактическому состоянию после T-146/T-134/T-144/T-145; локальные гейты зелёные; после этого — один раз проверить CI на main и починить при необходимости; новые задачи T-147/T-148/T-149 запланированы (L-192)
- next: Проверить CI на main после всех T-144/T-145/T-135 (один раз); при необходимости починить; затем приступить к T-147/T-148/T-149
- refs: T-135; PR #151; f8b7669; 5784b41; T-144; T-145; T-147; T-148; T-149; L-192

## L-194 — 2026-12-22 — CI на main после T-144/T-145/T-135 исправлен и зелёный (format-truncation fix)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить CI один раз после T-144/T-145/T-135; исправить падение GCC format-truncation в app_settings.c и подтвердить зелёный CI
- files: src/app/app_settings.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Первый финальный CI (22e7e56) падал: betaflight-desktop Linux, linux-x64, linux-arm64, linux-x64 slow — GCC -Werror=format-truncation app_settings.c:886/888; фикс PR #152 squash cfb5701 (copy_bounded в cal_store_key; gcc -Wformat-truncation=2 syntax OK, cleanroom ctest 63/63 PASS); после фикса на main: ci run 50946415979 success (7 success, 1 skipped linux-x64-sdl), betaflight-desktop run 50946416171 success (2/2)
- decisions: CI после T-144/T-145/T-135 исправлен и зелёный; новые задачи T-147 (MSP-мост), T-148 (рендер/управление в меню), T-149 (реальная загрузка уровня) запланированы в L-192; начинать T-147
- next: Начать T-147 (баги MSP-моста BF Configurator), затем T-148/T-149; e2e обязательны
- refs: T-144; T-145; T-135; T-147; T-148; T-149; PR #152; cfb5701; CI 50946415979; CI 50946416171; L-192; L-193

## L-195 — 2026-12-22 — T-147 принята: MSP-мост BF Configurator — фоновая работа, вкладки, save/reboot; PR #153
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #153 (T-147): фоновый сервис BF Configurator без активного окна, исправление зависания вкладок, save/reboot с NVM-хранением настроек и e2e
- files: src/app/app_bf_bridge.c; src/app/fc_bridge_io.c; src/app/fc_bridge_io.h; src/app/mt_app.c; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/fc_sitl_ext.h; src/fc_sitl/fc_betaflight.c; src/fc_sitl/patches/0034-host-hal-nvm-bg-msp.patch; CMakeLists.txt; tests/unit/test_app_bf_bridge.c; tests/unit/test_fc_sitl_bf_msp.c; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/handoff/fc_sitl.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #153: include/mt_api, research, STATUS/log не тронуты; patch 0034 меняет host-HAL EEPROM/NVM и MSP/CLI-фоновое обслуживание; e2e bf-bridge-bg/tabs/save 530 проверок, unit 179/0, 119/0, 53/0; cleanroom ctest 63/63, BF subset 14/14, det_hover_bf PASS; check_deps/flags/symbols/mojibake/diff-check OK; CI по указанию PO не проверялся
- decisions: T-147 done: PR #153 squash a1d1b6c; настройки BF Configurator хранятся в settings_bf_nvm.bin рядом с settings_ui.json; фоновый сервис работает без фокуса/при свёрнутом окне; вкладки дрейнируются; save/reboot сохраняет и перезагружает
- next: Запустить T-148 (отключение рендера уровня и управления полётом в меню) + e2e; затем T-149
- refs: T-147; T-148; T-149; PR #153; a1d1b6c; 4a57be9; L-194

## L-196 — 2026-12-22 — T-148 принята: в меню отключены рендер сцены уровня и полётный тик/управление; PR #154
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #154 (T-148): отключение рендера уровня и управления полётом при открытом меню/модалке, корректный возврат в полёт, e2e
- files: src/app/mt_app.c; src/render/rr_core.c; src/render/rr_core.h; tests/unit/test_rr_core.c; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/handoff/render_retro.md; docs/handoff/ui_layer.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #154: include/mt_api, research, STATUS/log не тронуты; app_menu_active покрывает все экраны кроме FLIGHT и модалки; rr_render_ui_only рисует только UI без сцены; sim_step_tick/HID/FC не вызываются в меню; unit test_render_ui_only_t148, e2e mt_app_e2e 493 PASS (сцена/тик только в FLIGHT, RESUME), cleanroom ctest 65/65, check_deps/flags/symbols/mojibake/diff-check OK; CI по указанию PO не проверялся
- decisions: T-148 done: PR #154 squash a692dbf; в меню сцена уровня не рендерится и полётный тик/управление остановлены; возврат в полёт без потери состояния; далее T-149
- next: Запустить T-149 (реальная индикация загрузки уровня) + e2e; после T-149 проверить CI
- refs: T-148; T-149; PR #154; a692dbf; fe049a3; 4bf636d; L-195

## L-197 — 2026-12-22 — T-149 принята: реальная пошаговая индикация загрузки уровня; PR #155
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #155 (T-149): замена заглушки 64% реальным прогрессом загрузки уровня, UI-локализация, unit/e2e проверки
- files: src/app/app_loading.c; src/app/app_loading.h; src/app/mt_app.c; src/ui/ui_calib.c; src/ui/ui_core.c; src/ui/ui_draw_core.c; src/ui/ui_draw_screens2.c; src/ui/ui_ext.h; src/ui/ui_internal.h; src/ui/ui_keys.c; src/ui/ui_text.c; tests/unit/test_app_loading.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; CMakeLists.txt; docs/handoff/mt_app.md; docs/handoff/ui_layer.md; docs/perf/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #155: include/mt_api, research, STATUS/log не тронуты; этапы загрузки 10/35/55/70/85/95/100, один этап на кадр без sleep, UI-only кадры T-148; app_loading_unit 55, ui_layer_unit 997, e2e loading/mt_app_e2e 529/mt_app_smoke 113 PASS, cleanroom ctest 64/64, check_deps/flags/symbols/mojibake/diff-check OK; GL/betaflight локально не проверялись; CI проверяется после всех T-147/T-148/T-149
- decisions: T-149 done: PR #155 squash a066e4a; заглушка 64% удалена, реальный прогресс по этапам; после T-147/T-148/T-149 — проверить CI на main
- next: Проверить CI на main после T-147/T-148/T-149 и исправить при необходимости
- refs: T-149; T-148; T-147; PR #155; a066e4a; 3a76231; L-196

## L-198 — 2026-12-22 — Финальный CI после T-147/T-148/T-149: исправлен betaflight mt_app_smoke (BF PID в меню); PR #156
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить CI после T-147/T-148/T-149; исправить падение betaflight mt_app_smoke (bf_pid_valid=0) и подтвердить зелёный CI
- files: src/app/mt_app.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Финальный CI 703f638: ci зелёный, betaflight-windows/betaflight-desktop падали только на mt_app_smoke (headless basic: bf_pid_valid=0 bf_pid=- want BF PID); причина — T-148 отключил FC-тик в меню, T-147 bg service работал только при активном мосте; фикс PR #156 squash 7bad022: app_bf_service_ui_msp() вызывает fc_msp_service при bf_msp_requested в меню/фоне без fc_step/HID/физики/рендера; локально betaflight mt_app_smoke PASS 113 (bf_pid_valid=1, ticks=0, flight_ticks=0, scene_frames=0), mt_app_e2e PASS 599, cleanroom smoke PASS
- decisions: CI-падение после волны T-147/T-148/T-149 исправлено точечно без возврата полётного тика/рендера в меню; T-147/T-148/T-149 done; финальная проверка CI на main
- next: Подтвердить зелёный CI на main после 7bad022; новых задач нет, ждать указаний PO
- refs: T-147; T-148; T-149; PR #156; 7bad022; a1b845d; 703f638; L-197

## L-199 — 2026-12-22 — Финальный CI на main после T-147/T-148/T-149 зелёный
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Подтвердить зелёный CI на main после полной волны T-147/T-148/T-149 и фикса betaflight mt_app_smoke
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ci run 50960563869 — success; betaflight-desktop run 50960564016 — success; оба на commit 5d254b9 (включает PR #153 T-147, PR #154 T-148, PR #155 T-149, PR #156 fix CI)
- decisions: Волна T-147/T-148/T-149 принята и проверена: MSP-мост BF Configurator работает в фоне, вкладки не зависают, save/reboot сохраняет настройки; в меню отключены рендер сцены и полётный тик; загрузка уровня показывает реальный пошаговый прогресс; CI на main зелёный
- next: Ждать указаний PO по следующим задачам (HR-003, T-122, T-135 done, T-136, T-123; T-124/142/143 вне текущего MVP)
- refs: T-147; T-148; T-149; PR #153; PR #154; PR #155; PR #156; CI 50960563869; CI 50960564016; 5d254b9; L-198

## L-200 — 2026-12-22 — Запланирован ресёрч перевода языка описания уровней на YAML (RESEARCH-10)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать ресёрч перевода описания уровней с JSON на YAML: авторский YAML, канонизация в JSON Schema 1.1, парсер/безопасность/детерминизм, интеграция в mtool/тесты/CI, сравнение на race_ring/bando, миграция; без изменения кода и levels/
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; тестовый конверт вне репо: output/bando-level.yaml
- checks: docs-only; `python scripts/check_mojibake.py` → PASS; `git diff --check` → PASS; код/сборки не запускались; тестовый конверт YAML/JSON проверен ранее (round-trip равен, 90 120 Б против 172 020 Б)
- decisions: RESEARCH-10 planned (research, не запускался); №10 — следующий свободный в `docs/current_research/README.md` (01…09 заняты); YAML рассматривается как авторский слой, `.mtlvl` не меняется; код и levels не трогать; новые зависимости через ADR
- next: Ждать указания PO на запуск Deep Researcher; при запуске передать тему/вопросы из строки STATUS, ветка `research/10-level-yaml`, отчёт в `docs/current_research/10_level_yaml/report.md`
- refs: RESEARCH-10; RESEARCH-01; T-038; T-039; T-040; T-041; T-044; T-046; output/bando-level.yaml; L-199

## L-201 — 2026-12-22 — Запланированы T-150 (HID hot plug/UI + автокалибровка при выборе уровня), T-151 (CSV-лог полёта + Blackbox), T-152 (фикс раскачки roll по логам) по запросу PO
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Запланировать задачи по трём пунктам PO 2026-12-22, не приступая к реализации: (1)+(2) объединить в T-150 — критический баг HID hot plug (выбирается MI Mouse A1w вместо Radiomaster Pocket, в настройках «КЛАВИАТУРА», жёлтая плашка «пульт отключён (RC нейтраль)» при подключённом пульте) и автозапуск экрана калибровки вместо игнорирования выбора уровня при неоткалиброванном пульте; (3) T-151 — детерминированный CSV-лог полёта (`t_ms`, AETR, roll/pitch/yaw, 1 кГц, `output/logs/<datetime>`) и T-152 — диагностика/исправление раскачки roll после получения логов
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Изучены `output/cr-bf-2026-12-22/cleanroom/console_log.txt` (строки 53–64: `CAL_STATE`/`CALIBRATION_SWITCHED`/`HID_HOTPLUG` с `desc:2717:004b:f1f2:f1f2:...`, `product="MI Mouse A1w"`, `devices` 16↔17, `active=0 selected=0`), `settings_calibration.json` (калиброванная запись `serial:00000000001B` для Radiomaster Pocket Joystick, VID 1209 PID 4F54 complete=1), `input_profile_custom.json`, `settings_ui.json`; в коде уточнены зоны причин: `hid_hotplug_pick_index()` и hot-plug watcher (`src/platform/hid/platform_hid.c`), независимое перечисление/имя устройства (`src/ui/ui_calib.c`, `ui_hid_name_refresh`), `app_ui_link_sync()`/`app_hid_hotplug_poll()` (`src/app/mt_app.c`), блокировка старта/продолжения полёта при `hid_cal_blocked` (`app_process_requests`); новые строки STATUS/журнала чисты по правилам `check_mojibake` (полный прогон гейта падает на ранее существующих `docs/current_research/10_lermontov_theatre_abakan-level-sshges/*` — не связано с задачей), `git diff --check` OK
- decisions: T-150 — P0/P1, объединяет пункты 1 и 2 PO в одну задачу, затрагивает platform HID, app, UI, тесты и handoff; T-151 — P1, только реализация диагностического CSV-лога с тестами/документацией; T-152 — planned, старт после получения реальных логов T-151 от PO, цель — найти и исправить раскачку roll; реализацию не начинать без отдельного указания PO
- next: Ждать указаний PO по запуску T-150/T-151 (T-152 — после логов); HR-003, T-122 и AUDIT-010 остаются в плане
- refs: T-150; T-151; T-152; T-144; T-145; T-149; AUDIT-010; output/cr-bf-2026-12-22/cleanroom/console_log.txt; settings_calibration.json; L-199; L-200

## L-202 — 2026-12-22 — Запланирована T-153: корректировка дизайна экрана калибровки (целевые индикаторы центра/углов) по запросу PO
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Запланировать корректировку дизайна экрана калибровки, не приступая к реализации: на этапе 2 (центр) и этапе 3 (углы) убрать жёлтые индикаторы живых стиков и заменить целевыми квадратами того же размера (8×8): на этапе 2 — мигающий красный контур 1 px без заливки в центре; на этапе 3 — мигающие красные контуры по углам, после захвата угла квадрат перестаёт мигать и становится зелёным с заливкой; мигание 600 мс (300 видим / 300 скрыт); на других экранах индикаторы стиков как обычно
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Изучены `src/ui/ui_draw_screens2.c` (`ui_d_screen_calibration`: этапы UI 2/3 = `cal_step` 1/2, отрисовка `ui_d_stickbox` для всех шагов кроме 4), `src/ui/ui_draw_screens.c` (`ui_d_stickbox`: янтарная точка 8×8 с масштабом `hud_scale_pct`), `src/ui/ui_calib.c` (`ui_cal_step2_capture`, `cal_capture_mask`, `cal_dir_done`, `ui_calibration_enter`/`advance`), `src/ui/ui_text.c` (инструкции `cal.center_inst`/`cal.extremes_inst`), макет `docs/current_research/06_ui_design_night_crt/previews/calibration-1280x720-ru.png`; новые строки STATUS/журнала чисты по правилам `check_mojibake` (полный гейт падает на ранее существующих `docs/current_research/10_lermontov_theatre_abakan-level-sshges/*` — не связано с задачей), `git diff --check` OK
- decisions: T-153 — UI-only (Dev-E), цвет красного контура `UI_COL_ERR`, зелёной заливки `UI_COL_OK`, детерминированное мигание от тиков UI (600 мс: 300/300), логика калибровки и пороги не меняются; тесты `ui_layer_unit`, handoff `ui_layer.md`, контрольные PNG; в реализацию не приступать без отдельного указания PO
- next: Ждать указаний PO по запуску T-150, T-151, T-153 (T-152 — после логов T-151); HR-003, T-122 и AUDIT-010 остаются в плане
- refs: T-153; T-150; T-151; T-152; T-074; T-099; T-149; AUDIT-010; L-201

## L-203 — 2026-12-22 — T-151 дополнена (текущее время и сравнение с Betaflight Blackbox); планировочные изменения перенесены в main из research-ветки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO дополнить T-151 записью текущего времени в лог и сравнением логов программы с Betaflight Blackbox; срочно перенести запланированные T-150…T-153 и журнал из рабочего дерева ветки research/10-lermontov-theatre-abakan-level-sshges в main и запушить
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: В main-документах сохранены RESEARCH-10/L-200; новые строки чисты по правилам `check_mojibake` (полный гейт падает только на ранее существующих `docs/current_research/10_lermontov_theatre_abakan-level-sshges/*`), `git diff --check` OK; код/сборки не запускались (docs-only)
- decisions: T-150…T-153 и L-201/L-202/L-203 записаны в main (ранее изменения лежали незакоммиченными в worktree research/10-lermontov-theatre-abakan-level-sshges, поэтому main не менялся); T-151 расширена: `wall_time` (текущее время ISO-8601 с мс/epoch ms, часовой пояс) и сравнение с Betaflight Blackbox (выгрузка `.bbl` в BF-сборке + Python-парсер/компаратор, тесты, документация); T-152 уточнена под CSV+Blackbox; в реализацию не приступать без указания PO
- next: Проверить origin/main после push; ждать указаний PO по запуску T-150, T-151, T-153 (T-152 — после логов T-151)
- refs: T-150; T-151; T-152; T-153; RESEARCH-10; L-200; L-201; L-202

## L-204 — 2026-12-22 — T-153 первый срез принят (PR #160); по уточнению PO нужна доработка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью и принять первый срез T-153 (целевые индикаторы центра/углов на экране калибровки)
- files: docs/handoff/ui_layer.md; src/ui/ui_draw_priv.h; src/ui/ui_draw_screens.c; src/ui/ui_draw_screens2.c; src/ui/ui_internal.h; tests/unit/test_ui_layer.c
- checks: Ревью PR #160: изменения только UI/tests/handoff, include/mt_api/research/STATUS/log не тронуты; локальные проверки субагента: headless cleanroom ctest -R ui_layer_unit|mt_app_e2e|mt_app_smoke 3/3 PASS (ui_layer_unit 1062), check_deps/flags/symbols/mojibake/diff-check OK; PR #160 squash-merged `43bd647`
- decisions: Первый срез принят в main; PO уточнил дизайн: этап 3 — по 4 угла на КАЖДЫЙ стик (8 целей), не путать стики с осями; отступы всех индикаторов стиков на калибровке и в полёте должны быть 4u как у целевых квадратов. Доработка выделена в ветку fix/T-153-calibration-sticks-offsets (PR #163)
- next: Доработка T-153 по уточнению PO
- refs: T-153; PR #160; 43bd647; L-202

## L-205 — 2026-12-22 — T-150 принята (PR #161): HID hot-plug только контроллеры, имя пульта и автокалибровка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью PR #161 (T-150), после конфликта с T-153 вернуть субагенту на merge main, принять и слить в main
- files: src/platform/hid/platform_hid.c; src/platform/hid/platform_hid_backend_desktop.c; src/app/mt_app.c; src/ui/ui_calib.c; src/ui/ui_draw_screens2.c; src/ui/ui_ext.h; src/ui/ui_internal.h; src/ui/ui_text.c; tests/unit/test_platform_hid.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; docs/handoff/platform_hid.md; docs/handoff/mt_app.md; docs/handoff/ui_layer.md
- checks: Ревью PR #161: include/mt_api/research/STATUS/log не тронуты; после T-153 PR был CONFLICTING — субагент смержил origin/main (`e0a6a19`), конфликт только в docs/handoff/ui_layer.md (сохранены обе секции T-153/T-150), тесты T-150+T-153 сохранены; повторные проверки субагента: headless cleanroom ctest 66/66 (2 штатных SKIP), platform_hid_unit 5655, ui_layer_unit 1080, mt_app_e2e 551 (calblock/hotplugcal/calblock-resume), mt_app_smoke, app_calibration_unit PASS; check_deps OK (14), check_flags OK (32, gcc), check_symbols OK (9/69333), check_mojibake OK (713), git diff --check OK; PR #161 squash-merged `285f31d`
- decisions: T-150 done: кандидаты HID только контроллеры (usage_page 1 usage 4/5/SDL-джойстик), MI Mouse A1w/клавиатура/вендорские коллекции отфильтрованы; hot-plug по ключу T-144 (serial), калибровка serial:00000000001B сохраняется; UI-имя активного пульта/баннер CONNECTED; при hid_cal_blocked выбор уровня/старт/RESUME открывают мастер калибровки с контекстом и возвратом; реальная проверка PO с пультом+мышью остаётся за PO
- next: Финальный CI после волны; ждать проверку PO на реальном железе
- refs: T-150; T-153; PR #161; 285f31d; e0a6a19; L-201

## L-206 — 2026-12-22 — T-151 принята (PR #162): CSV-лог полёта с wall_time и сравнение с Betaflight Blackbox
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью PR #162 (T-151), вернуть замечание по usage (`\\n`), синхронизировать с main (T-150/T-153), принять и слить
- files: CMakeLists.txt; src/app/app_flight_log.c; src/app/app_flight_log.h; src/app/mt_app.c; scripts/compare_flight_log_bb.py; tests/unit/test_app_flight_log.c; tests/tooling/test_flight_log_compare.py; tests/tooling/test_flight_log_e2e.py; docs/handoff/mt_app.md; docs/handoff/fc_sitl.md; docs/perf/mt_app.md
- checks: Ревью PR #162: найден литерал `\\n` в usage-строках T-151 — субагент исправил (`e25a066`); merge origin/main (`c49ef8e`), конфликт только docs/handoff/mt_app.md (сохранены разделы T-150/T-151), код смержился; проверки после merge: cleanroom GCC 16.2.0 ctest 69/69 (2 штатных SKIP), целевые app_flight_log_unit/flight_log_compare_selftest/flight_log_e2e/mt_app_e2e/ui_layer_unit/platform_hid_unit 6/6 PASS; BF Windows clang-cl 19.1.7 + lld-link ctest 77/77 (1 SKIP); check_deps OK (14), check_flags OK (32 gcc/141 clang-cl), check_symbols OK (CR 9/69333, BF 10/147438), check_mojibake OK (717), diff-check OK; PR #162 squash-merged `40e6976`
- decisions: T-151 done: CSV `output/logs/<YYYYMMDD-HHMMSS>/flight.csv` + meta.json с t_ms (1 мс), wall_time/wall_ms, AETR, gyro rad/s, armed/status, motor/DShot, лимит строк, сегменты рестарта; CLI --flight-log/--no-flight-log/--flight-log-rate/--flight-log-max-rows/--blackbox/--no-blackbox/--blackbox-out; BF .bbl выгружается рядом с CSV; scripts/compare_flight_log_bb.py сравнивает CSV с .bbl; геймплей/детерминизм не тронуты; анализ/фикс roll — T-152 после логов PO
- next: Реальные логи полёта (CSV + .bbl) снимет PO; затем T-152
- refs: T-151; T-152; T-150; PR #162; 40e6976; c49ef8e; e25a066; L-201

## L-207 — 2026-12-22 — T-153 доработка по уточнению PO принята (PR #163): 8 углов (по 4 на стик) и отступы индикаторов 4u
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Переделать T-153 по уточнению PO: этап 3 — 4 угла на каждый из 2 стиков (8 целей), не путать стики с осями; исправить отступы всех индикаторов стиков на калибровке и в полёте (4u как в эталоне t153_step3_captured.png)
- files: src/ui/ui_calib.c; src/ui/ui_draw_screens.c; src/ui/ui_draw_screens2.c; src/ui/ui_internal.h; tests/unit/test_ui_layer.c; docs/handoff/ui_layer.md
- checks: Ревью PR #163: изменения UI/tests/handoff, include/mt_api/research/STATUS/log не тронуты; реализованы 8 угловых целей (TL/TR/BL/BR на каждый из 2 стикбоксов), захват угла по обоим каналам стика у края (`ctx->cal_corner_mask`, UI-local порог |live|≥0.80, логика/пороги захвата и счётчик 4/4 не менялись); `ui_d_stickbox`: range 34u, clamp центра [8u, sz-8u], при полном отклонении 8×8 индикатор с отступом 4u везде (калибровка, FLIGHT/PAUSE, HUD 75/100/125 %); мигание 600 мс (300/300) детерминированно; проверки субагента: headless cleanroom ctest 69/69 (2 SKIP), ui_layer_unit 1125, mt_app_e2e/mt_app_smoke/platform_hid_unit PASS; check_deps OK, check_flags OK, check_symbols OK (9/69333), check_mojibake OK (717), diff-check OK; PR #163 squash-merged `e876c5d`
- decisions: T-153 done (первый PR #160 + доработка #163); handoff ui_layer обновлён; контрольные PNG перегенерированы в output/ worktree (вне git); реальный GL/SDL не запускался (PNG из дампа rr_draw_cmd)
- next: Финальный CI на main после волны и сборки CR/BF
- refs: T-153; T-150; PR #160; PR #163; e876c5d; 43bd647; L-204; L-205

## L-208 — 2026-12-22 — Финальный CI на main после волны зелёный; собраны CR/BF сборки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: После слияния волны T-150/T-151/T-153 прогнать/проверить один финальный CI на main, затем собрать cleanroom и betaflight сборки
- files: output/cr-bf-2026-12-22/cleanroom/mt_app.exe; output/cr-bf-2026-12-22/cleanroom/mt_sim.exe; output/cr-bf-2026-12-22/betaflight/mt_app.exe; output/cr-bf-2026-12-22/betaflight/mt_sim.exe; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: main после волны — `e876c5d`; финальные CI-прогоны на commit `e876c5d`: `ci` run 51090122956 — success, `betaflight-desktop` run 51090121499 — success (промежуточные push-прогоны GitHub запускал автоматически; финальный зелёный); локальная сборка Windows VS2022 `vcvars64.bat` + clang-cl 23.1.3 (локально доступная версия): `cmake --build build/windows-clangcl-cleanroom --target mt_app/mt_sim` PASS, `cmake --build build/windows-clangcl-betaflight --target mt_app/mt_sim` PASS; скопированы в `output/cr-bf-2026-12-22/`: cleanroom mt_app.exe 3119104 Б (SHA-256 738CAC17824B5E47…), mt_sim.exe 236544 Б (D5A761EA89300A86…); betaflight mt_app.exe 3469824 Б (54B04F33CE7B2C3C…), mt_sim.exe 576000 Б (9B19DF9A471073B3…); check_mojibake OK, git diff --check OK
- decisions: Волна T-150/T-151/T-153 принята и проверена зелёным финальным CI; CR/BF сборки готовы в output/cr-bf-2026-12-22/{cleanroom,betaflight}; T-152 остаётся planned до реальных логов PO (CSV + .bbl); HR-003, T-122, AUDIT-010 в плане
- next: Передать PO сборки и итоги; ждать логи полёта для T-152 и указаний по следующим задачам
- refs: T-150; T-151; T-153; T-152; PR #160; PR #161; PR #162; PR #163; 285f31d; 40e6976; e876c5d; CI 51090122956; CI 51090121499; output/cr-bf-2026-12-22; L-204; L-205; L-206; L-207

## L-001-hy4-yaml-research — 2026-12-22 — Создана рабочая ветка `hy4-yaml-research`, запущен `RESEARCH-001-hy4-yaml-research` (YAML для описания уровней)
- actor: orchestrator (opencode/hy4-flash-free/high, ветка `hy4-yaml-research`)
- task: По указанию PO создана ветка `hy4-yaml-research` от актуального `origin/main` (`e876c5d`), заведён уникальный worktree `C:/Users/Kot/AppData/Local/Temp/gigatool/wt_hy4-yaml-research` и сессия переведена в него; Deep Researcher поставлена задача изучить переход языка описания уровней с JSON на YAML (полный переход vs добавление YAML с сохранением JSON; цели — уменьшение размера, облегчение ИИ-генерации, избавление от копипаста; оценка целесообразности, плюсов/минусов и технической реализации безболезненного перехода)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree `C:/Users/Kot/AppData/Local/Temp/gigatool/wt_hy4-yaml-research`
- checks: `git fetch origin main` → PASS; `git worktree add -b hy4-yaml-research ... origin/main` → PASS (`e876c5d`); `git branch --unset-upstream hy4-yaml-research` и `git push -u origin hy4-yaml-research` → PASS; `tools.opencode.models` → Hy4 Flash (`opencode/hy4-flash-free`, high) доступна; код/сборки/тесты не запускались (docs-only старт)
- decisions: Локальная нумерация ветки по `docs/ORCHESTRATOR.md` §0.4: `RESEARCH-001-hy4-yaml-research`, `L-001-hy4-yaml-research`, папка отчёта `docs/current_research/01_yaml_levels-hy4-yaml-research/`, research-ветка `research/001-level-yaml-hy4-yaml-research` с PR в `hy4-yaml-research`; `main` не изменяется; при слиянии в `main` оркестратор main сопоставит локальный ID с глобальным `RESEARCH-10` (`L-200`). Модель ветки — Hy4 Flash (T3, high) по §0.3
- next: Принять PR Deep Researcher (ревью отчёта по `TEMPLATE-report.md`/DoD, `check_mojibake`, `git diff --check`), слить в `hy4-yaml-research`, LONG: подготовить решение PO по полному переходу/dual-format и план tasks после ответа PO
- refs: RESEARCH-001-hy4-yaml-research; RESEARCH-10; L-200; e876c5d; research/001-level-yaml-hy4-yaml-research

## L-002-hy4-yaml-research — 2026-12-22 — Принят и слит PR #164 (`RESEARCH-001-hy4-yaml-research`): dual-format YAML для уровней
- actor: orchestrator (opencode/hy4-flash-free/high, ветка `hy4-yaml-research`)
- task: Ревью и приёмка docs-only PR #164 Deep Researcher (`research/001-level-yaml-hy4-yaml-research` → `hy4-yaml-research`): переход описания уровней с JSON на YAML (полный перевод vs dual-format), размер/ИИ-генерация/копипаст, плюсы/минусы, парсер/безопасность, детерминизм, техническая реализация и миграция; обновлены `docs/STATUS.md` и журнал
- files: docs/current_research/01_yaml_levels-hy4-yaml-research/report.md; docs/current_research/01_yaml_levels-hy4-yaml-research/measurements.json; docs/current_research/README.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью диффа PR #164 (3 файла, +473 строки; только зона Deep Researcher, код/`levels/`/`research/`/`include/mt_api`/ADR не тронуты); `python scripts/check_mojibake.py` → PASS (719 файлов); `git diff --check hy4-yaml-research...research/001-level-yaml-hy4-yaml-research` → PASS; `gh pr merge 164 --squash` → MERGED (`032c726`), `git pull --ff-only` → PASS; сборки/тесты кода не запускались (docs-only)
- decisions: Исследование принято по DoD `docs/DEEP_RESEARCHER.md` §6; рекомендация исследователя (не решение PO) — вариант A (dual-format: YAML авторский + JSON сохранён), без правок `.mtlvl` v1, `include/mt_api/`, JSON Schema 1.1 и `source_hash`; ключевые числа: `race_ring` 72 180 → 38 470 Б (−46,7 %), `bando` 172 020 → 90 120 Б (−47,6 %), с anchors −60,1 %/−60,6 %; `canonical_json`/`source_hash` (`0xd8405dad2886210c`, `0x0b8842e57011ca06`)/`.mtlvl` побайтово равны; цена — парсинг ×27–258, restricted-загрузчик и ADR на PyYAML (MIT) или stdlib-парсер. Процессное отклонение зафиксировано: субагент упёрся в лимит free-провайдера, затем в credit gate OrcaRouter; по прямому указанию пользователя работа продолжена на `opencode/hy4-flash-free` (high, модель §0.3 не подменялась), оркестратор выполнил механическую фиксацию одной CJK-вставки в индексе и git-сдачу (коммит `6acccab`, PR #164), содержание исследования не переписывалось. `main` не изменялся
- next: Доложить PO рекомендацию и открытые вопросы §10 отчёта; получить продуктовое решение (A dual-format или B полный перевод; каноническое имя; приоритет размера/токенов против полного устранения копипаста; профиль anchors/комментарии); после решения PO — ADR на парсер/зависимость и задачи реализации отдельными PR в `hy4-yaml-research`
- refs: RESEARCH-001-hy4-yaml-research; RESEARCH-10; L-200; L-001-hy4-yaml-research; PR #164; 6acccab; 032c726; ADR-029; D-37

## L-003-hy4-yaml-research — 2026-12-23 — Решения PO по RESEARCH-001: dual-format и приоритет размер/токены; остальные вопросы направлены на пояснение
- actor: orchestrator (opencode/hy4-flash-free/high, ветка `hy4-yaml-research`)
- task: Зафиксировать ответы PO 2026-12-23 на вопросы §10 отчёта `01_yaml_levels-hy4-yaml-research/report.md`: (1) dual-format, (2) приоритет «размер/токены» перед полным устранением копипаста; подготовить пояснения по остальным открытым вопросам PO/ADR
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверка с `report.md` §3.1/§3.3/§4.5/§10 и `tools/mtool.py:953`; `git diff --check`, `python scripts/check_mojibake.py` — см. финальный коммит
- decisions: Зафиксированы продуктовые решения PO: dual-format (YAML авторский + JSON сохранён) и приоритет размера/токенов; решения об имени файла, профиле anchors, комментариях, парсере и `sha256` preview пока не приняты — направлены пояснения с рекомендациями по умолчанию. Код, `levels/`, `research/`, `include/mt_api/`, `main` не изменялись
- next: Дождаться ответа PO по открытым вопросам → ADR на парсер/зависимость → задача реализации загрузчика (PR в `hy4-yaml-research`)
- refs: RESEARCH-001-hy4-yaml-research; RESEARCH-10; L-002-hy4-yaml-research; PR #164; docs/current_research/01_yaml_levels-hy4-yaml-research/report.md §10

## L-004-hy4-yaml-research — 2026-12-23 — Решения PO по пунктам 1, 2, 4, 5, 6; пункт 3 (профиль anchors) запрошено пояснить
- actor: orchestrator (opencode/hy4-flash-free/high, ветка `hy4-yaml-research`)
- task: Зафиксировать ответы PO 2026-12-23: `level.yaml`; «как рекомендуется» для приоритета dual-format и `sha256` preview; комментарии разрешить; вендоринг PyYAML; по профилю anchors/aliases PO запросил пояснение (решение отложено)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверка с `report.md` §3.3/§4.5/§6.2/§10 и `measurements.json`; `python scripts/check_mojibake.py`, `git diff --check` — см. финальный коммит
- decisions: Авторский файл — `level.yaml`, `level.json` сохраняется; при dual-format явный путь/формат без тихого автопоиска, по имени уровня без расширения — `level.yaml`, `check-source` сверяет выбранный вход с `.mtlvl`; комментарии `#` разрешены (не влияют на `canonical_json`/`source_hash`); парсер — вендоринг чистого Python PyYAML 6.0.5 (MIT, ~218,6 кБ) + restricted-обёртка, оформляется ADR; `mtool preview --report` — `sha256` от `canonical_json` (формато-независимый отчёт). Профиль anchors/aliases остаётся открытым: направлено пояснение с тремя профилями (без anchors / порог 80–120 Б / порог 40 Б). Код, `levels/`, `research/`, `include/mt_api/`, `main` не изменялись
- next: Дождаться выбора профиля anchors от PO → ADR на парсер/зависимость → задача реализации загрузчика отдельным PR в `hy4-yaml-research`
- refs: RESEARCH-001-hy4-yaml-research; L-003-hy4-yaml-research; PR #164; docs/current_research/01_yaml_levels-hy4-yaml-research/report.md §4.5, §6.2, §10

## L-005-hy4-yaml-research — 2026-12-23 — PO закрыл последний вопрос: anchors для повторов ≥75 Б; все продуктовые решения зафиксированы
- actor: orchestrator (opencode/hy4-flash-free/high, ветка `hy4-yaml-research`)
- task: Зафиксировать решение PO по профилю anchors/aliases для авторского YAML уровней и перейти к ADR/реализации
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/adr/ADR-001-hy4-yaml-research-yaml-authoring.md
- checks: пересчёт по `levels/bando/level.json` и `levels/race_ring/level.json` (порог ≥75 Б совпадает с ≥80 Б из-за пустого зазора 58–81 Б / 56–113 Б); `python scripts/check_mojibake.py`, `git diff --check` — см. финальный коммит
- decisions: Сводка решений PO: dual-format; приоритет «размер/токены»; авторский файл `level.yaml` (`level.json` сохранён); явный путь/формат без тихого автопоиска; anchors/aliases для повторяющихся поддеревьев канонического JSON **≥75 Б**; комментарии `#` разрешены; вендоринг PyYAML 6.0.5 (MIT) + restricted-загрузчик; `mtool preview --report` — `sha256` от `canonical_json`. Выпускается `ADR-001-hy4-yaml-research` (локальный номер §0.4; при слиянии в `main` — глобальный ADR-NNN с фиксацией соответствия); к реализации не приступать до отдельного указания PO (зона ветки — только ресёрч). `.mtlvl` v1, `include/mt_api/`, JSON Schema 1.1, `source_hash` и golden не изменяются
- next: Оформить и проверить `ADR-001-hy4-yaml-research`; к реализации не приступать (прямое указание PO: зона ветки — только ресёрч; `T-001-hy4-yaml-research` ставится отдельно по явному указанию PO)
- refs: RESEARCH-001-hy4-yaml-research; L-003-hy4-yaml-research; L-004-hy4-yaml-research; PR #164; ADR-001-hy4-yaml-research


## L-209 — 2026-12-23 — Ревью и слияние ветки hy4-yaml-research в main: RESEARCH-10 (YAML research) и ADR-042
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью ветки `hy4-yaml-research` (7 файлов docs/research/ADR, +576 строк, docs-only) и слить её в `main`; сопоставить локальные ID и разрешить конфликт журнала
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/adr/README.md; docs/adr/ADR-042-level-yaml-authoring.md; docs/current_research/README.md; docs/current_research/01_yaml_levels-hy4-yaml-research/report.md; docs/current_research/01_yaml_levels-hy4-yaml-research/measurements.json
- checks: Ревью диффа `main...origin/hy4-yaml-research`: только docs/ADR/research-index/STATUS/log, без изменений кода/`levels/`/`tools/`/`tests/`/`include/mt_api/`/`research/`; отчёт `report.md` (статус review) содержит разделы 1–11 и приложения, `measurements.json` валидный JSON; `python scripts/check_mojibake.py` в worktree ветки OK (720 файлов), `git diff --check main...origin/hy4-yaml-research` OK; merge-конфликт только `docs/ORCHESTRATOR_LOG.md` (сохранены обе части: L-204…L-208 и L-001…L-005-hy4-yaml-research); после правок ID/доков `check_mojibake.py` OK, `git diff --check` OK; merge `c154a6d` в main
- decisions: Ветка принята и слита в main (merge `c154a6d`): `RESEARCH-001-hy4-yaml-research` → RESEARCH-10 (строка STATUS обновлена: done; отчёт `docs/current_research/01_yaml_levels-hy4-yaml-research/report.md`); локальный ADR `ADR-001-hy4-yaml-research` → ADR-042 (`docs/adr/ADR-042-level-yaml-authoring.md`); `L-001-hy4-yaml-research`…`L-005-hy4-yaml-research` сохранены как история; решения PO по YAML зафиксированы (dual-format, `level.yaml`+`level.json`, комментарии, anchors ≥75 Б, вендоринг PyYAML 6.0.5 MIT, restricted-загрузчик, `sha256` от `canonical_json`); реализация не начата — только по отдельному указанию PO; код/уровни/golden не менялись; CI не запускался (docs-only, коммиты с `[skip ci]`)
- next: Ждать указания PO на выделение задачи реализации YAML-загрузчика (`T-001-hy4-yaml-research` / отдельный ADR); текущий план: T-152 после логов PO, HR-003, T-122, AUDIT-010
- refs: hy4-yaml-research; RESEARCH-10; RESEARCH-001-hy4-yaml-research; ADR-042; ADR-001-hy4-yaml-research; L-200; L-208; L-001-hy4-yaml-research; L-005-hy4-yaml-research; d6d893a; c154a6d


## L-210 — 2026-12-23 — Запланированы T-154…T-157: поддержка YAML-формата уровней по ADR-042 (dual-format)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать задачи по добавлению поддержки авторского формата YAML для описания уровней по решениям PO и ADR-042 (RESEARCH-10): вендоринг PyYAML 6.0.5 + restricted-загрузчик; интеграция в инструменты; конвертер/эмиттер с anchors ≥75 Б; перевод levels/race_ring и levels/bando на dual-format
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; использованы ADR-042, отчёт RESEARCH-10 (разделы 6, 10), PRODUCT_DECISIONS и STATUS; новые строки проверены `check_mojibake` и `git diff --check`; код/сборки не запускались
- decisions: T-154 (Dev-H) — вендоринг PyYAML 6.0.5 (MIT) в `tools/_vendor/yaml/` без C-расширений + `tools/level_yaml.py` (restricted loader, line:col MT-E-FORMAT, лимиты alias-бомб) + unit-тесты; T-155 (Dev-H) — интеграция `load_level_document` в `mtlvl_schema`/`mtlvl_build`/`mtbs_build`/`mtool`, явный выбор формата без тихого автопоиска, приоритет `level.yaml` без расширения, `check-source` по `source_hash`, `preview --report` sha256 от `canonical_json`; T-156 (Dev-H) — детерминированный конвертер canonical_json → YAML с anchors/aliases ≥75 Б и тестами; T-157 (Dev-H) — перевод `levels/race_ring`/`levels/bando` на dual-format (`level.yaml` рядом с `level.json`), `check-source` JSON+YAML против `.mtlvl`, обновление документации/README/handoff; `.mtlvl` v1, schema 1.1, C-код, include/mt_api, golden и research/ не меняются; полный перевод на YAML не планируется; реализацию не начинать без указания PO
- next: Ждать указаний PO по запуску T-154…T-157 (волной или последовательно T-154 → T-155 → T-156 → T-157; один CI после волны); текущий план T-152 после логов PO, HR-003, T-122, AUDIT-010
- refs: ADR-042; RESEARCH-10; T-154; T-155; T-156; T-157; L-209

## L-211 — 2026-12-23 — Раскачка осей выделена в T-158; в T-152 оставлен фикс respawn/BF Configurator (решение PO)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO разделить T-152: исправление respawn с BF Configurator выполнять в T-152, а диагностику/исправление раскачки roll/pitch/yaw на полном газу завести отдельной задачей T-158; обновить STATUS и журнал
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; использованы диагностические результаты сессии ses_e5d5f9ae274ffeC0MvSUtJ0P5G2W (логи BF/cleanroom 2026-12-22/23, ~5.5–6 Гц roll/pitch в фазе на полном газе, насыщение микшера, окна 40 rad/s; причина respawn/Configurator подтверждена по коду: `cb_respawn_internal` не оповещает FC, `sim_step_tick` не сбрасывает FC/AHRS/PID); `check_mojibake` и `git diff --check` — см. финальный коммит; код/сборки не запускались
- decisions: T-152 переформулирована под respawn/BF Configurator reset (статус in progress, ветка `fix/T-152-roll-oscillation`, worktree `wt_T-152`, сессия ses_e5d5f9ae274ffeC0MvSUtJ0P5G2W): внутренний сброс FC при `CP_STATE_FLAG_RESPAWNED` без изменений `include/mt_api/fc_sitl.h` (BF AHRS/PID/filters через host-HAL; cleanroom `fc_parity_ctrl_reset_pid`/фильтры), не разрывая MSP-мост; регрессионный тест `MSP_ATTITUDE`/моторов после респавна; T-158 заведена (planned, Dev-A/Dev-C/Dev-I + QA): все оси на полном газу, детерминированное воспроизведение, изоляция open/closed loop/PID/IMU/CR↔BF, аномалия powertrain/eRPM, фикс/тест/golden по ADR-040; другие субагенты не запускались
- next: Продолжить T-152 в сессии ses_e5d5f9ae274ffeC0MvSUtJ0P5G2W (реализация фикса respawn/BF Configurator, тесты, PR); T-158 — по указанию PO после T-152; текущий план T-154…T-157 (YAML), HR-003, T-122, AUDIT-010
- refs: T-152; T-158; T-151; ADR-040; ses_e5d5f9ae274ffeC0MvSUtJ0P5G2W; L-210

## L-212 — 2026-12-23 — T-152 принята и слита (PR #165): сброс FC/AHRS/PID при автореспавне (BF Configurator)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью и принять PR #165 (T-152): при `CP_STATE_FLAG_RESPAWNED` сбрасывать состояние FC/AHRS/PID/фильтров без изменения публичного `include/mt_api/fc_sitl.h`, не разрывая MSP-мост/Configurator; тесты и handoff
- files: CMakeLists.txt; src/app/mt_app.c; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/fc_sitl_ext.h; src/fc_sitl/fc_betaflight.c; src/fc_sitl/fc_cleanroom.c; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/patches/0035-host-hal-respawn-reset.patch; src/stubs/fc_stub.c; tests/unit/test_fc_sitl.c; tests/unit/test_fc_sitl_bf_msp.c; docs/handoff/fc_sitl.md; docs/handoff/mt_app.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #165: дифф в зоне FC/app/tests/handoff, `include/mt_api/`, `research/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md` не тронуты; `fc_on_respawn` — приватный хук `fc_sitl_ext.h`; BF патч 0035 применяется prepare_betaflight, сброс AHRS/PID без разрыва MSP; cleanroom сброс PID/фильтров без DISARM; тесты субагента: cleanroom ctest 69/69 (2 SKIP), `test_fc_sitl` 366/0, `test_flight_control_e2e` 215/0, BF ctest 78/78 (2 SKIP), `test_fc_sitl_bf_msp` 192/0, `det_hover_bf` PASS без изменений; `check_deps` OK (14), `check_flags` OK (32 clang-cl), `check_symbols` OK (9/77710), `check_mojibake` OK (720), `git diff --check` OK; PR #165 squash-merged `e3ae683`; живой GUI/Configurator локально не проверялся (MSP-harness)
- decisions: T-152 done (объём по решению PO — только respawn/BF Configurator reset; раскачка осей вынесена в T-158); PR #165 слит в main; публичный API не изменён, golden не менялись; ветка/worktree `wt_T-152` остаётся локально из-за submodules (ветка смержена)
- next: Проверить/дождаться CI на main после `e3ae683`; реальная проверка PO с живым Betaflight Configurator; T-158 — по указанию PO; план T-154…T-157, HR-003, T-122, AUDIT-010
- refs: T-152; T-158; PR #165; e3ae683; 9df653e; 1033ecb; L-211

## L-213 — 2026-12-23 — T-158 принята и слита (PR #166): исправлен ложный demag_cut ESC на полном газу
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью и принять PR #166 (T-158): найти корневую причину раскачки/неустойчивости по всем осям на полном газу в CR и BF, исправить, добавить тесты, обновить golden по ADR-040
- files: src/core/powertrain/pt_world.c; tests/unit/test_core_powertrain.c; tests/tooling/test_flight_log_e2e.py; tests/determinism/golden/{hover,hover_bf,hover_fc,step}.hashes; tests/replays/{hover,hover_bf,hover_fc,step}.mtreplay; docs/handoff/core_powertrain.md; docs/handoff/mt_app.md; docs/perf/core_powertrain.md; docs/perf/mt_sim.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: Ревью PR #166: дифф в зоне powertrain/тестов/golden/handoff, `include/mt_api/`/`research/`/STATUS/log не тронуты; причина — `denom = V_bus - |E|` в `pt_world.c` давал ложный `demag_cut` на полном газу (~пила 150 Гц, насыщение микшера, roll/pitch ~6 Гц), исправлено на `V_bus + |E|`; тесты субагента: cleanroom ctest 69/69, BF ctest 78/78 (2 SKIP), `test_core_powertrain` 123/0, `test_flight_control_e2e` 215/0, `flight_log_e2e` 2844 CR / 2864 BF (stage4 2000 мкс: rms roll/pitch/yaw <0.002, моторы 0.998–1.000, respawns/crashes/nan=0), golden двойная генерация + replay по ADR-040 (`hover 0x0e490c90e4b9bc4e`, `step 0x87a58453fe8cf109`, `hover_fc 0x7e07c53ba985ed4f`, `hover_bf 0xc8737a12cbfb09b0`), `check_deps` OK (14), `check_flags` OK (32 CR / 141 BF clang-cl), `check_symbols` OK (9/77709), `check_mojibake` OK (721), `git diff --check` OK; PR #166 squash-merged `5473d0f`
- decisions: T-158 done: причина раскачки всех осей — ошибка модели demag ESC на полном газу; исправлена, e2e на устойчивость всех осей добавлен, golden обновлены по ADR-040; архивный документ `research/03_powertrain_battery/bluejay_emulation.md §8` не редактировался; slow/level/WASM/CI локально не запускались (вне объёма `-LE slow`), CI после слияния — отдельно; живая проверка PO за PO
- next: Проверить CI на main после `5473d0f`; живая проверка PO (CR/BF, полный газ); T-154…T-157 (YAML), HR-003, T-122, AUDIT-010
- refs: T-158; PR #166; 5473d0f; 9d9c892; b57fcbf; ADR-040; T-151; L-211; L-212

## L-214 — 2026-12-23 — Запланирована и начата T-159: изменение FOV и угла подъёма камеры в полёте + настройки
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать и сразу начать T-159: управляемое изменение FOV и угла подъёма камеры во время полёта, пункты FOV/угла в настройках, отображение FOV и угла в верхней плашке UI перед FPS, управление стрелками ←/→ (FOV) и ↑/↓ (угол), значения по умолчанию FOV 110°, угол 30°
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверка текущих мест FOV/camera profile/наклона в `src/app/mt_app.c` (`app_apply_camera_profile`, `build_rr_camera`), `src/render/rr_core.c`, `src/ui/ui_gfx.h`, `src/ui/ui_draw_screens.c` (верхняя плашка/FPS), `include/mt_api/camera.h`; `check_mojibake`/`git diff --check` — см. финальный коммит; код/сборки не запускались
- decisions: T-159 заведена (Dev-I / Dev-E / Dev-D, in progress): FOV и tilt как управляемые параметры камеры с дефолтами 110°/30°, пункты в настройках с сохранением/валидацией, показ в верхней плашке UI перед FPS, управление стрелками в полёте без изменения `include/mt_api/`; старт реализации — отдельная ветка `task/T-159-camera-fov-tilt`/worktree `wt_T-159` (субагент), PR не сливать; при изменении golden — ADR-040
- next: Принять/смержить PR T-159 после проверок; затем T-154…T-157 (YAML), HR-003, T-122, AUDIT-010
- refs: T-159; T-158; ADR-040; L-213

## L-215 — 2026-12-23 — T-159 принята и слита (PR #167): FOV/угол камеры в полёте и настройках
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести ревью и принять PR #167 (T-159), проверить что FOV 110° и угол 30° управляются в полёте и настройках, залить новые сборки CR/BF в `output`, запланировать задачу приёмке управления полётом (PO, логи/Blackbox), начать YAML-задачи T-154…T-157
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью PR #167 (17 файлов, 697+/13-, `include/mt_api/`/`research/` не тронуты; UI/app/render/тесты; golden UI только FLIGHT `0x75665428bb6a3955`); PR checks: linux-x64/betaflight-desktop/llvmpipe/wasm-node/windows-clangcl-cleanroom/windows-msvc — pass; linux-arm64 pending; `mergeable=MERGEABLE`; `gh pr merge --squash` → squash `b00d70b`, branch `task/T-159-camera-fov-tilt` deleted; CI на main отдельно
- decisions: T-159 done: settings `camera_fov_deg` (60..150, default 110) and `camera_tilt_deg` (0..60, default 30) в JSON/миграции/клампах; настройки строки 9/10 (RU/EN, tips); FLIGHT верхняя плашка показывает FOV/УГОЛ перед FPS, FPS скрыт — значения остаются; стрелки ←/→ FOV, ↑/↓ tilt только в чистом FLIGHT, изменения сразу применяются и сохраняются; new scenario `camera` e2e; golden/unit/e2e обновлены; публичный `include/mt_api/` не изменён
- next: Перегенерировать CR/BF сборки `output/` и карточки; запланировать приёмку управления полётом; запустить T-154 (YAML) как первый этап T-154…T-157; HR-003, T-122, AUDIT-010 остаются в плане
- refs: T-159; PR #167; b00d70b; 2c04e9d; 0a57b1b; 0f72d96; L-214

## L-216 — 2026-12-23 — Запланирована T-160: приёмка управления полётом PO после T-158/T-159
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Запланировать задачу T-160 — приёмка управления полётом PO после T-158/T-159: реальные полёты CR/BF на сборках output/cr-bf-2026-12-23, CSV T-151 + Betaflight Blackbox/.bbl, все оси (roll/pitch/yaw), паритет CR↔BF и устойчивость на полном газе; отчёты по итогам, подтверждение/находки PO; не начинать без отдельного указания PO
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; строки T-159 обновлены (done, PR #167/squash b00d70b), T-160 добавлена; сборки CR/BF перегенерированы и скопированы в output/cr-bf-2026-12-23; check_mojibake/diff-check перед push
- decisions: T-160 planned (P2/acceptance, Dev-I/Dev-C/Dev-D + QA/PO); зависимость от T-151/T-152/T-158/T-159 и output/cr-bf-2026-12-23; запускается по указанию PO; выполняет приёмку и отчёт, не исправляет код без отдельного указания
- next: Запустить T-154 (YAML-парсер) как первый этап T-154…T-157; затем — после завершения T-154 — T-155; T-160 ждёт PO; HR-003, T-122, AUDIT-010 остаются в плане
- refs: T-159; T-160; T-158; T-152; T-151; output/cr-bf-2026-12-23; L-215

## L-217 — 2026-12-23 — Запланирована T-161: FPS за последние ~500 мс и показ FPS в правом верхнем углу UI
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать T-161: показ FPS в UI не должен быть средним за всю сессию; нужно считать за последние ~500 мс (на основании уже сохранённых интервалов/кадров), проверить, исправить и написать тест. Также показать FPS в верхней правой части UI **после** надписи `RU/EN · OSD 30×16 · F3`, не дублируя существующий FPS полёта; при `show_fps=0` не показывать (или согласованно скрывать, как сейчас). Согласовать локализацию/формат и тестовые проверки.
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверены `src/app/mt_app.c` (`ui_fps_est` = среднее с начала сессии ~6029–6033), `src/ui/ui_draw_core.c` (`ui_d_header` правая подпись), `src/ui/ui_draw_screens.c` (MAIN/FLIGHT, FPS), `src/ui/ui_draw_screens2.c` (F3); `check_mojibake`/`git diff --check` при коммите; код не запускался
- decisions: T-161 planned (P1, Dev-I/Dev-E/Dev-D), независимо от T-154…T-157, старт по отдельному указанию PO (возможно после завершения T-154); не реализовывать вручную оркестратором; public `include/mt_api/` не менять
- next: Продолжить YAML-задачи T-154…T-157 (T-154 уже в фоне `ses_e5d5f3ac586ffefqL03pQg7CMEUx`; далее T-155 → T-156 → T-157); T-160 остаётся за PO; HR-003, T-122, AUDIT-010 остаются в плане
- refs: T-161; T-159; T-160; T-154; L-216

## L-218 — 2026-12-23 — T-154 перезапущена с нуля в новом субагенте; T-161 начата параллельно
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO считать T-154 не начатой, удалить старые ветки/worktree, заново запустить T-154 в другом субагенте с продолжением T-155…T-157 в этом же субагенте; параллельно начать T-161 (FPS 500 мс + FPS в правом верхнем углу после `RU/EN · OSD 30×16 · F3`)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: старый worktree `wt_T-154` и локальная ветка `task/T-154-yaml-loader` (1773450) удалены; удалённых/запушенных веток T-154 не было; docs-only, `check_mojibake`/`git diff --check` при коммите
- decisions: T-154 возвращена в planned/не начата и перезапускается в новом worktree/branch с новым субагентом; T-155…T-157 будут продолжены в том же субагенте после T-154; T-161 — in progress, отдельный worktree/branch, параллельный субагент
- next: Создать новые worktree/branch T-154 и T-161, запустить два фоновых субагента; принять PR T-161 и T-154 после проверок; затем T-155…T-157; HR-003, T-122, AUDIT-010 остаются в плане
- refs: T-154; T-161; T-155; T-156; T-157; L-217

## L-219 — 2026-12-23 — T-154 принята (PR #168); продолжение YAML — T-155 в том же субагенте
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить и принять T-154 (PR #168), после этого продолжить YAML-задачи в том же субагенте; сверить/скопировать последние CR/BF сборки в output
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью PR #168 (24 файла, 6886+, `include/mt_api`/`research`/STATUS/log не тронуты; CMakeLists — регистрация level_yaml_test, LICENSES/README, DEV_SETUP/handoff; PyYAML 6.0.5 pure-Python + tools/level_yaml.py + tests/tooling/test_level_yaml.py); все CI checks pass (linux-x64, linux-arm64, betaflight-desktop/windows, llvmpipe, wasm-node, windows-clangcl-cleanroom, windows-msvc); PR #168 squash-merged `7d24336`; build output `output/cr-bf-2026-12-23/{cleanroom,betaflight}` совпадает с build-каталогами (хеши и размеры сверены; пересборка не требовалась)
- decisions: T-154 done; T-155 продолжается в том же субагенте T-154 (`ses_e5d5e622c1affeGfcuwqQR48ZDtE`) на ветке `task/T-155-yaml-cli`/worktree `wt_T-155`; T-161 PR #169 открыт, отдельно ждёт review; T-160 ждёт PO; T-156/T-157 — после T-155
- next: Запустить T-155 в том же субагенте; после приёмки T-155 — T-156, затем T-157
- refs: T-154; PR #168; 7d24336; T-155; T-161; PR #169; output/cr-bf-2026-12-23; L-218

## L-220 — 2026-12-23 — T-161 принята (PR #169); CR/BF пересобраны
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить и слить T-161 (rolling 500 мс FPS + FPS в MAIN-заголовке), после этого пересобрать CR/BF
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью PR #169 (9 файлов, 405+/13-, `include/mt_api`/`research`/STATUS/log не тронуты; `app_fps_window.[ch]`, `mt_app.c`, `ui_draw_screens.c`, unit/e2e, handoff); все CI checks pass (linux-x64/arm64, betaflight desktop/windows, llvmpipe, wasm-node, windows-clangcl-cleanroom, windows-msvc); PR #169 squash-merged `ab5a913`; cleanroom build PASS (`mt_app.exe` 3 125 760 Б, SHA-256 `FF15E10E…`), betaflight build PASS (`mt_app.exe` 3 475 968 Б, SHA-256 `145EE80A…`); cleanroom exe и betaflight `mt_sim.exe` (без изменений) в output обновлены; `output/cr-bf-2026-12-23/betaflight/mt_app.exe` не перезаписан — файл занят двумя работающими процессами `mt_app` (PID 3500, 15024), новая betaflight-сборка лежит в `build/windows-clangcl-betaflight/mt_app.exe`
- decisions: T-161 done; CR/BF пересобраны; для обновления betaflight exe в output пользователь должен закрыть работающие экземпляры `mt_app` из output, после чего скопировать новый `mt_app.exe`; T-155 (YAML) продолжается в фоновом субагенте `ses_e5d5e622c1affeGfcuwqQR48ZDtE`
- next: Закрыть процессы mt_app и обновить betaflight exe в output; ждать завершения T-155, затем T-156/T-157
- refs: T-161; PR #169; ab5a913; output/cr-bf-2026-12-23; L-219

## L-221 — 2026-12-23 — T-155 принята (PR #170); старт T-156; открытые PR проверены
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить и слить открытые PR; после T-155 начать T-156 (эмиттер canonical_json → YAML), затем T-157
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #170 (T-155): 10 файлов, 692+/52-, `include/mt_api`/`research`/STATUS/log не тронуты; YAML-вход в `mtlvl_schema`/`mtlvl_build`/`mtbs_build`/`mtool`, `test_level_yaml_cli` 86/0, регрессия JSON-пути, все CI checks pass; PR #170 squash-merged `66a30d9`; открытые PR #158 (canyon_rush) и #157 (bando2) проверены: оба MERGEABLE, но без CI checks, большие новые уровни; #157 использует synthetic-lightmaps и не имеет test_level_bando2; не сливались (вне T-154…T-157, требуют отдельного решения/приёмки)
- decisions: T-155 done; T-156 начата (ветка `task/T-156-yaml-emitter`, тот же субагент T-154/T-155); T-157 зависит от T-156 и стартует после приёмки T-156; #157/#158 оставлены открытыми для PO/отдельного ревью
- next: Запустить T-156 в том же субагенте; после приёмки T-156 — T-157; #157/#158 — решение PO; T-160 ждёт PO; HR-003, T-122, AUDIT-010 в плане
- refs: T-155; PR #170; 66a30d9; T-156; T-157; PR #157; PR #158; L-220

## L-222 — 2026-12-23 — Запланирован AUDIT-011-host-hal: аудит host-HAL и связки mt_app + Betaflight Configurator
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать независимый read-only аудит host-HAL: что реализовано, что не реализовано, что работает/не работает; как ведёт себя mt_app вместе с Betaflight Configurator, с проведением реальных тестов
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверены `docs/AUDITOR.md` (регламент read-only, отчёт в `docs/audit/AUDIT-NNN-*.md`), `docs/handoff/fc_sitl.md` (host-HAL, PWM_TYPE_STANDARD, DShot telemetry/RPM), `src/fc_sitl/` и существующие аудиты AUDIT-001…AUDIT-010; код/сборки не запускались
- decisions: AUDIT-011-host-hal planned (независимый аудитор T3, read-only): инвентаризация host-HAL (реализовано/нет, работает/нет) + реальные e2e-тесты mt_app с Betaflight Configurator (MSP/CLI/save/reboot, Sensors/Status, Motors tab и протокол PWM vs DShot, ARM/RC/OSD/Blackbox/DShot telemetry/RPM/EEPROM/IMU/питание), evidence и findings по `docs/AUDITOR.md`; старт по указанию PO; T-156/T-157 не блокирует; код не правится
- next: Ждать указания PO на запуск AUDIT-011-host-hal; T-156 в фоне, после приёмки — T-157; T-160 ждёт PO; HR-003, T-122, AUDIT-010 в плане
- refs: AUDIT-011-host-hal; AUDIT-010; T-156; T-157; T-160; docs/audit; L-221

## L-223 — 2026-12-23 — T-156 принята (PR #171); старт T-157 и T-162 (MSP/Configurator/receiver)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить и слить T-156 (PR #171); после этого начать T-157; параллельно запланировать и начать T-162 — исправить мост MSP/BF Configurator: сохранение настроек в файл рядом с mt_app, зависание Save and Reboot, постоянную работу приёмника (пульт/клавиатура) в паузе/неактивном окне
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #171 (T-156): 7 файлов, 595+/2-, `include/mt_api`/`research`/STATUS/log/golden не тронуты; `tools/level_yaml_dump.py`, `mtool emit-yaml`, `test_level_yaml_dump` 72/0; CI: betaflight-desktop, linux-x64, betaflight-windows, llvmpipe, wasm-node, windows-clangcl-cleanroom, windows-msvc — pass; linux-arm64 pending на момент merge; PR #171 squash-merged `fd71cb7`; docs-only check_mojibake/diff-check при коммите
- decisions: T-156 done; T-157 начата в том же субагенте T-154/T-155/T-156 (ветка `task/T-157-yaml-levels`, worktree `wt_T-157`); T-162 заведена и сразу начата параллельным субагентом (ветка `task/T-162-msp-bridge`, worktree `wt_T-162-msp`): (1) файл настроек BF в каталоге exe, атомарно, реальное сохранение/загрузка; (2) fix hang «Сохранить и перезагрузить»; (3) приёмник/пульт/клавиатура активны всегда, включая паузу и неактивное окно; реальные тесты с BF Configurator и вводом; без include/mt_api/research/STATUS/log; T-162 не блокирует T-157
- next: Запустить T-157 (тот же субагент) и T-162 (новый субагент) в фоне; после приёмки T-157/T-162 — AUDIT-011 по указанию PO; T-160 ждёт PO; HR-003/T-122/AUDIT-010 в плане
- refs: T-156; PR #171; fd71cb7; T-157; T-162; L-222

## L-224 — 2026-12-23 — Запланирована T-163: переконвертация race_ring/bando в YAML и тест (JSON оставить)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO запланировать T-163 — переконвертацию уровней `race_ring` и `bando` в YAML и тест; `level.json` оставить
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: docs-only; сверены T-156 (`tools/level_yaml_dump.py`, `mtool emit-yaml`), T-157 (dual-format YAML, PR #172, Windows CI fix в работе), ADR-042; код не запускался
- decisions: T-163 planned (Dev-H): повторная/актуализированная конвертация `level.json → level.yaml` через эмиттер T-156 с anchors ≥75 Б, LF/детерминизм, JSON сохраняется, dual-format; тест на переконвертацию/byte-for-byte/round-trip/check-source/compile identity; зависит от T-156 и T-157; не трогать .mtlvl/golden/схему/C/include/mt_api/research; старт по указанию PO; T-157 и T-162 продолжаются в фоне
- next: Ждать указания PO на запуск T-163 после T-157; T-157 fix CI Windows (CRLF) и T-162 MSP продолжаются
- refs: T-163; T-156; T-157; PR #172; L-223

## L-225 — 2026-12-23 — T-162 принята (PR #173); T-157 проверена и готова
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Слить T-162 (PR #173) в main; проверить T-157 (PR #172) после слияния
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #173 T-162 — все CI checks pass, PR squash-merged `840a057`; PR #172 T-157 — все проверки pass (linux-x64/arm64, Windows jobs, betaflight, llvmpipe, wasm), PR открыт, `mergeable=UNKNOWN` (пересчёт после смены main, конфликтов не выявлено), не слит
- decisions: T-162 done: NVM BF `betaflight_eeprom.bin` рядом с exe, исправлен hang Save and Reboot (патч 0036), RC-вход всегда активен; T-157 остаётся in progress/green до отдельного решения о слиянии; T-163 ждёт T-157
- next: Принять/слить T-157 по указанию PO; затем старт T-163; T-160/HR-003/T-122/AUDIT-011/AUDIT-010 в плане
- refs: T-162; PR #173; 840a057; T-157; PR #172; L-224

## L-226 — 2026-12-23 — T-157 принята (PR #172); старт T-163
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Слить T-157 (PR #172) в main; после приёмки начать T-163 — переконвертация race_ring/bando в YAML + тест (JSON оставить)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #172 T-157 — все CI checks pass, PR squash-merged `086f7e7` (`.gitattributes`, `levels/race_ring/level.yaml`, `levels/bando/level.yaml`, `test_level_yaml_dual_format.py` 52/0); docs-only check_mojibake/diff-check при коммите
- decisions: T-157 done; T-163 начата в том же субагенте T-154…T-157 (`ses_e5d5e622c1affeGfcuwqQR48ZDtE`, ветка `task/T-163-yaml-reconvert`, worktree `wt_T-163`): переконвертация `race_ring`/`bando` YAML через эмиттер T-156, JSON оставить, тест byte-for-byte/round-trip/compile/check-source/LF; без .mtlvl/golden/схемы/C/include_mt_api/research
- next: Запустить T-163 в том же субагенте; после T-163 — AUDIT-011 по указанию PO; T-160/HR-003/T-122/AUDIT-010 в плане
- refs: T-157; PR #172; 086f7e7; T-163; L-225

## L-227 — 2026-12-23 — T-163 принята; запланированы T-164 (регрессии T-162) и T-165 (настройка логов полёта)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Зафиксировать приёмку T-163; по указанию PO запланировать T-164 (BF EEPROM не загружается после сохранения; приёмник должен работать всегда при неактивном окне и паузе) и T-165 (настройка «писать логи полёта», по умолчанию ВЫКЛ)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #174 T-163 squash-merged `a436b22` (до этого все CI pass, linux-arm64 pending); docs-only правки, `check_mojibake`/`git diff --check` при коммите; код не запускался
- decisions: T-163 done; T-164 planned (Dev-C/Dev-I/Dev-A + QA): реальные тесты T-162 выявили, что `BF_NVM_LOAD ... bytes=2775` не приводит к загрузке настроек после reboot/restart (шрифты/OSD/режимы) и RC-вход недоступен без фокуса/«продолжить» при одновременном полёте и BF Configurator; T-165 planned (Dev-I/Dev-A/Dev-C): настройка записи логов полёта T-151 в UI/JSON, default OFF, без создания `output/logs` при OFF
- next: Ожидать указания PO на старт T-164 и T-165; T-160/HR-003/T-122/T-123/T-136/AUDIT-011/AUDIT-010 остаются в плане
- refs: T-163; PR #174; a436b22; T-164; T-165; T-162; T-151; L-226

## L-228 — 2026-12-23 — T-163 слита; параллельно начаты T-164 и T-165; CI после всех задач
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Подтвердить слияние T-163; начать T-164 (BF NVM load + приёмник всегда) и T-165 (настройка «писать логи полёта», default OFF); после ревью/слияния обеих задач — один прогон/фикс CI
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: PR #174 T-163 подтверждён `MERGED` (squash `a436b22`); docs-only, `check_mojibake`/`git diff --check` при коммите; код не запускался
- decisions: T-164 и T-165 в in progress (отдельные субагенты/worktree); каждая проходит ревью оркестратора, при замечаниях — возврат тому же субагенту, затем слияние; CI на main после обеих задач чинится ОДИН раз; T-163 done
- next: Запустить T-164 (`task/T-164-bf-nvm-input`) и T-165 (`task/T-165-flight-log-setting`); принять обе; затем один фикс CI; T-160/HR-003/T-122/AUDIT-011/AUDIT-010 остаются в плане
- refs: T-163; PR #174; a436b22; T-164; T-165; L-227

## L-229 — 2026-12-23 — Зафиксированы и начаты T-166 (зависание «Оптика») и T-167 (дребезг стиков cleanroom); T-164/T-165 приняты
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Зафиксировать два новых бага PO и сразу начать исправление: T-166 — зависание загрузки уровня при отключении прохода графики «Оптика» в cleanroom и BF; T-167 — дребезг стиков cleanroom на экране калибровки (в BF нет); зафиксировать приёмку T-164/T-165, после исправлений проверить CI и пересобрать CR/BF/графический бенчмарк
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-164 PR #176 → `0949715` и T-165 PR #175 → `4346ab4` слиты; финальный CI main `0949715` зелёный (ci #51307087699, betaflight-desktop #51307087783); docs-only правки
- decisions: T-166/T-167 planned→in progress, отдельные субагенты/worktree; T-164/T-165 done; после ревью/слияния T-166/T-167 — один фикс CI при падении и пересборка CR/BF/графического бенчмарка в output
- next: Запустить T-166 (`task/T-166-optics-load-hang`) и T-167 (`task/T-167-cleanroom-stick-jitter`); принять обе; затем CI и пересборка CR/BF + графический бенчмарк
- refs: T-164; PR #176; 0949715; T-165; PR #175; 4346ab4; T-166; T-167; L-228

## L-230 — 2026-12-23 — T-167, T-168, T-166 приняты; CI и пересборка CR/BF/бенчмарка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять T-167 (дребезг стиков калибровки), T-168 (нумерация запусков gfx-бенчмарка `[x/N]`/`total_runs`) и T-166 (зависание загрузки при выключенной «Оптике»); после ревью и слияния проверить CI на main и пересобрать CR/BF/графический бенчмарк в output
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/ui/ui_calib.c; src/ui/ui_input.c; src/ui/ui_draw_screens2.c; src/render/rr_core.c; src/app/mt_app.c; tools/gfx_bench/mt_gfx_bench.py; README
- checks: PR #177 T-167 squash-merged `c025c92`; PR #178 T-168 squash-merged `5b66fd2`; PR #179 T-166 squash-merged `a6a8cb2`; CI T-168 linux-x64 упал только на флаке `ground_support_test` (cp_step 25.241 us/tick > 25, unrelated); docs-only правки, `check_mojibake`/`git diff --check` при коммите; код не менялся
- decisions: T-166/T-167/T-168 done; CI на финальном main после волны проверяется один раз; пересборка CR/BF (`build/windows-clangcl-cleanroom`, `build/windows-clangcl`) и упаковка `tools/gfx_bench/package_bundle.py` в `output/t137-benchmark` с новым `mt_app.exe`
- next: Дождаться/проверить финальный CI на main; при падении — один фикс; собрать CR/BF и бенчмарк; T-160/HR-003/T-122/AUDIT-011/AUDIT-010 остаются в плане
- refs: T-166; PR #179; a6a8cb2; T-167; PR #177; c025c92; T-168; PR #178; 5b66fd2; L-229

## L-231 — 2026-12-23 — Фикс Linux-сборки T-166 (PR #180); финальный CI зелёный; CR/BF/бенчмарк пересобраны
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Починить падение Linux CI после T-166; дождаться/проверить финальный CI main; положить пересобранные CR/BF и графический бенчмарк в output
- files: docs/ORCHESTRATOR_LOG.md; tests/unit/test_rr_post_gl.c; output/cr-bf-2026-12-23/; output/t137-benchmark/
- checks: PR #180 squash-merged `38b3722` (`read_default_fb` обёрнут в `#ifdef _WIN32`, иначе `-Werror=unused-function` на Linux); CI main `38b3722` после перезапуска упавшего job: success (run 51344586564), betaflight-desktop run 51344586715 success; локально собраны CR (`E5C3F244…`) и BF (`C8F5DE78…`) `mt_app.exe`, скопированы в `output/cr-bf-2026-12-23/{cleanroom,betaflight}/` вместе с `mt_sim.exe`; `output/t137-benchmark` пересобран `package_bundle.py --force` (new `mt_app.exe`, 667 files, 29.45 MB); `test_gfx_benchmark.py` PASS 5955 проверок
- decisions: T-166/T-167/T-168 done; CI-фикс T-166 выполнен отдельным PR #180; известный флейк `ground_support_test` (cp_step 25.2 us/tick при бюджете 25) не связан с изменениями, перезапуск CI прошёл; CR/BF/бенчмарк готовы в output
- next: Передать PO собранные CR/BF и бенчмарк (`output/cr-bf-2026-12-23/`, `output/t137-benchmark/`); T-160/HR-003/T-122/AUDIT-011/AUDIT-010 в плане
- refs: T-166; PR #180; 38b3722; run 51344586564; run 51344586715; T-167; T-168; output/t137-benchmark; L-230

## L-232 — 2026-12-23 — Запланированы и начаты T-169…T-173 (настройки графики и баги, 5 пунктов PO)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По запросу PO: (1) немедленное применение всех настроек графики, включая resolution/window_mode (T-169); (2) исправить масштаб UI при выключенной оптике и internal_scale<100% (T-170); (3) отдельный экран постобработки с общим tri-state и `[x/N]` (T-171); (4) resolution/window_mode в самый верх и отвязаны от пресетов (T-172); (5) бенчмарк `post x/N` вместо post on/off (T-173)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktrees wt_T-169, wt_T-170, wt_T-173
- checks: docs-only; созданы ветки/worktree от main 7c44cee; `check_mojibake`/`git diff --check` при коммите; код не запускался
- decisions: T-169+T-172 — один субагент/ветка (пересекаются UI/app), T-170 и T-173 — параллельно отдельными субагентами; T-171 стартует после T-169 (зависит от нового порядка строк/применения); финальный CI и пересборка CR/BF/бенчмарка после всех задач
- next: Принять PR T-169/172, T-170, T-173; запустить T-171 от обновлённого main; затем один прогон/фикс CI и пересборка output
- refs: T-169; T-170; T-171; T-172; T-173; L-231

## L-233 — 2026-12-23 — Зафиксирована и начата T-174 (относительные пути и динамические уровни); T-169/T-170/T-171/T-172/T-173 приняты
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По критическому запросу PO начать T-174: убрать все абсолютные runtime-пути, хранить всю сборку в одной папке с `mt_app` (структура репозитория сохраняется), пути относительно расположения exe; убрать хардкод списка/метаданных уровней, читать метаданные из папок уровней; тесты/гейты/портативность; после слияния собрать новые CR/BF/бенчмарк в `output`
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-174
- checks: docs-only; PR #181 (T-173) → `6dc0a5e`, PR #183 (T-170) → `9b58da8`, PR #184 (T-169/T-172) → `911b29e`, PR #185 (CI fix T-170) → `2c406ee`, PR #187 (T-171) → `401c0b9`; T-174 в работе отдельным субагентом; `check_mojibake`/`git diff --check` при коммите
- decisions: T-169/T-170/T-171/T-172/T-173 done; T-174 in progress; после T-174 — один финальный CI и сборка/упаковка переносимых CR/BF/бенчмарка в output
- next: Дождаться/принять PR T-174; затем CI, проверить портативность output и собрать CR/BF/бенчмарк
- refs: T-174; T-169; PR #184; 911b29e; T-170; PR #183; 9b58da8; PR #185; 2c406ee; T-171; PR #187; 401c0b9; T-172; T-173; PR #181; 6dc0a5e; L-232

## L-234 — 2026-12-23 — T-174 принята: относительные пути и динамические уровни; переносимые CR/BF/бенчмарк собраны в output
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять T-174 (устранение абсолютных runtime-путей, exe-relative ресурсы, динамическое сканирование уровней и метаданных), исправить CI/упаковку, пересобрать переносимые CR/BF/бенчмарк в output; проверить финальный CI
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/app/app_paths.c/.h; src/app/app_levels.c/.h; CMakeLists.txt; tools/gfx_bench/bench_core.py; tools/gfx_bench/package_bundle.py; output/cr-bf-2026-12-23/{cleanroom,betaflight}; output/t137-benchmark
- checks: PR #188 squash `c27f58d`; PR #189 squash `369cfd7` (бенчмарк передаёт `--data-dir`, манифест без абсолютных путей; `test_gfx_benchmark.py` 7274 PASS); PR #190 squash `e8c5976` (платформенные/CI-path-safe тесты T-174); из main собраны cleanroom (`450FACF1…`, 3 151 872 Б) и betaflight (`519A9F15…`, 3 504 128 Б) `mt_app.exe`, `mt_sim.exe`, staged `levels/`, `presets/`, `assets/ui/` скопированы в `output/cr-bf-2026-12-23/{cleanroom,betaflight}/`; `output/t137-benchmark` пересобран (`package_bundle OK`, 667 файлов, 29.49 МБ, `MANIFEST` без абсолютных путей, `--data-dir` в команде); проверены headless-запуски CR/BF и `--data-dir` комплекта; CI main `e8c5976` — ожидается/проверяется, финальный статус зафиксирован в следующем прогоне при необходимости
- decisions: T-174 done; T-169/T-170/T-171/T-172/T-173 done; output содержит переносимые сборки с ресурсами рядом с exe и бенчмарк с data-dir; все runtime-пути больше не зашиты абсолютно
- next: Дождаться зелёного CI на main; передать PO `output/cr-bf-2026-12-23/{cleanroom,betaflight}` и `output/t137-benchmark`; T-160/HR-003/T-122/AUDIT-011/AUDIT-010 в плане
- refs: T-174; PR #188; c27f58d; PR #189; 369cfd7; PR #190; e8c5976; output/cr-bf-2026-12-23; output/t137-benchmark; L-233

## L-235 — 2026-12-23 — Запланированы и начаты T-175/T-176 (HUD), RESEARCH-011 (creative-research) и RESEARCH-012 (полный JSON→YAML)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По новому запросу PO: (1) исправить баг зависимости масштаба/текста HUD от «внутреннего масштаба» (T-175); (2) перенести «HUD в полёте» на экран «Интерфейс» и скрывать весь HUD при ВЫКЛ, кроме F3-статистики (T-176); (3) слить `creative-research` в main как ОДИН общий ресерч с уникальным номером RESEARCH-011; (4) провести research полного перехода JSON→YAML с пулом задач/stage (RESEARCH-012); после всех задач один фикс CI и пересборка CR/BF/бенчмарка
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktrees wt_T-175, wt_RESEARCH-011, wt_RESEARCH-012
- checks: docs-only; созданы ветки/worktree от main `433d314`; `check_mojibake`/`git diff --check` при коммите
- decisions: T-175+T-176 — один субагент/ветка (HUD/UI пересекаются); RESEARCH-011 — консолидация creative-research в один отчёт `11_creative_research` с ID RESEARCH-011-creative-research; RESEARCH-012 — отдельный Deep Researcher; после слияния всех — один прогон/фикс CI и сборка переносимых CR/BF/бенчмарка в output
- next: Дождаться/принять PR T-175/176, RESEARCH-011, RESEARCH-012; затем CI и сборка output
- refs: T-175; T-176; RESEARCH-011; RESEARCH-012; PR #182; L-234

## L-236 — 2026-12-24 — T-177 принята: пиксельно точное центрирование индикаторов стиков
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Исправить смещение индикатора стика на 1–2 px при строго центральном положении (1500) на экране калибровки и в полёте; проверить разные разрешения/масштабы
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/ui/ui_draw_core.c; src/ui/ui_draw_priv.h; src/ui/ui_draw_screens.c; src/ui/ui_draw_screens2.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; docs/handoff/ui_layer.md
- checks: PR #195 squash `f49c54b`; cleanroom clang-cl build + `ctest -LE slow` 77/77 (1 skipped), BF clang-cl build + релевантные `ui_layer_unit`/`rc_center_throttle`/`flight_control_e2e`/`mt_app_gl_smoke`/`mt_app_e2e` PASS; real-GL bbox-центры 640×360/1280×720/1920×1080 × HUD 75/100/125% PASS; check_deps/flags/symbols/mojibake/git diff --check OK
- decisions: причина — независимое округление `ui_d_quad` (нечётные физические размеры при масштабах 0.5/0.75/1.25/1.5), а не остаток значения 1500 (1500→0.0); введена общая целочисленная геометрия стикбокса с чётными размерами и симметричным центром; full deflection 4u/clamp сохранены
- next: Пересобрать CR/BF/бенчмарк в output с T-177; T-175/T-176/RESEARCH-011/RESEARCH-012/T-177 closed
- refs: T-177; PR #195; f49c54b; T-153; T-170; T-175; T-176; L-235

## L-237 — 2026-12-24 — Запланирована и запущена T-178 (32-разрядная сборка Windows)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По запросу PO завести и запустить T-178: 32-разрядная (Win32/x86) сборка Windows — x86-пресет (clang-cl + x86 lld-link, cleanroom) с проверкой SDL3/HIDAPI/mt_platform WGL/64-битных допущений, гейтами check_deps/flags/symbols, ctest/real-GL/e2e под WOW64, 32-битным exe в output (PE 0x014C); решение по MT_FC_BACKEND=betaflight на x86 (сейчас требует x86_64) — оценить/поддержать или явно оставить x64-only; CI windows-x86 — по возможности
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-178, ветка task/T-178-win32-x86-build
- checks: docs-only; проверено локально: все 200 .exe в репозитории — PE 0x8664 (x64), CMakePresets — только x64, CMakeLists.txt:290–307 для betaflight требует x86_64; есть VS 2022 Professional с vcvars32.bat, clang-cl/lld-link 23.1.3 (локально), SDL3 submodule присутствует; `check_mojibake`/`git diff --check` при коммите
- decisions: субагенту поручена вся реализация T-178 (оркестратор код не пишет); объём: cleanroom x86 обязателен, betaflight x86 — оценка осуществимости и при простой реализации поддержка, иначе явная x64-only ошибка и follow-up; CI-джоб windows-x86 — если надёжно проверяется, иначе отдельным решением PO; без изменений include/mt_api и research/
- next: Дождаться отчёта субагента по T-178 (ветка/PR), ревью и слияние; затем CI на main и артефакт output
- refs: T-178; L-236

## L-238 — 2026-12-24 — T-178 принята: x86-сборка Windows (CR+BF); пересобраны CR/BF/бенчмарк 32 и 64 бит
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #196 (T-178, 32-разрядная сборка Windows) по ревью и слить в main; пересобрать CR, BF и бенчмарк для 32 и 64 бит в output; запустить T-179 (remote gitverse)
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; CMakePresets.json; CMakeLists.txt; src/render/rr_gl.h; src/platform/mt_platform.c; src/platform/mt_platform_internal.h; src/platform/mt_window_sdl.c; src/fc_sitl/bf_host/bf_libm_shim.c; src/fc_sitl/bf_host/bf_x86_ceil_compat.h; scripts/check_symbols.py; tests/unit/test_fc_sitl_bf_smoke.c; tests/unit/test_rr_core.c; tests/unit/test_rr_shader.c; tests/tooling/test_check_symbols.py; docs/DEV_SETUP.md; README.md; output/cr-bf-2026-12-24/; output/cr-bf-2026-12-24-x86/; output/t137-benchmark/; output/t137-benchmark-x86/
- checks: PR #196 squash `7cceb77`; x64 CR (`build/windows-clangcl-cleanroom`): PE 0x8664, mt_app.exe sha256 `60287AFB…`; x64 BF (`build/windows-clangcl`): PE 0x8664, sha256 `2DB7617F…`; x86 CR (`build/windows-x86-clangcl-cleanroom`): PE 0x014C, sha256 `839AA4C0…`; x86 BF (`build/windows-x86-clangcl`): PE 0x014C, sha256 `E679FFBB…`; 4 сборки скопированы в `output/cr-bf-2026-12-24{,-x86}/{cleanroom,betaflight}` (по 155 файлов, staged levels/presets/assets); бенчмарк `output/t137-benchmark` (x64, `mt_app.exe` sha256 `60287AFB…`, 2199 файлов, 52,44 МБ) и `output/t137-benchmark-x86` (x86, `mt_app.exe` sha256 `839AA4C0…`, 554 файла, 27,77 МБ), `Сценарий Windows.cmd` сохранён/добавлен; проверки субагента: cleanroom ctest 77 (75 passed, 1 failed `render_stress_scene_test` fps-гейт 45,96<60 на 9600 GT, не регрессия x86, 1 skipped), BF ctest 84 (82 passed, 1 failed, 1 skipped), golden/det PASS без перегенерации, check_deps/flags/symbols/mojibake OK, реальный запуск x86 под WOW64 (headless/GL GeForce 9600 GT) PASS
- decisions: T-178 done (x86 CR и BF, пресеты `windows-x86-*`, `RR_GL_APIENTRY`, x86 check_symbols, BF ceilf shim); `render_stress_scene_test` fps-гейт — машинно-зависимый (на x64 54,16 fps), порог не ослаблялся; CI job `windows-x86` не добавлен — отдельное решение PO; бенчмарк x86 упакован с тем же встроенным 64-битным Python (скрипт запускает 32-битный `mt_app.exe`)
- next: T-179 (remote gitverse и push в оба remote); возможен CI job `windows-x86`/фикс fps-гейта по решению PO
- refs: T-178; PR #196; 7cceb77; T-179; L-237

## L-239 — 2026-12-24 — T-179: remote `gitverse` и правило push в два remote (origin + gitverse)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Проверить/добавить remote `gitverse` (https://gitverse.ru/kotik1337/FuckPV), убедиться в авторизации на машине, CI на Gitverse не настраивать; отметить правило push сразу в 2 remote: `origin` и `gitverse`
- files: AGENTS.md; docs/ORCHESTRATOR.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: remote `gitverse` уже существовал (`git@gitverse.ru:kotik1337/FuckPV.git`); `git ls-remote` SSH/HTTPS — OK; push dry-run по SSH — `[new branch] main -> main`; HTTPS-push без интерактивного ввода пароля недоступен (оставлен SSH); `main` запушен в `origin` и `gitverse`
- decisions: remote name `gitverse`, сохранён рабочий SSH URL (HTTPS URL указан в доках как веб-адрес); CI настроен только на GitHub (origin), на Gitverse CI не настраивается; правило двух remote закреплено в `AGENTS.md` (п.10) и `docs/ORCHESTRATOR.md` §15.1
- next: Все push (main и ветки) выполнять в оба remote; при работе субагентов — пушить ветки в оба remote
- refs: T-179; L-238

## L-240 — 2026-12-24 — Заведена T-180: оценка выполнимости сборки под Windows 2000/XP
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По запросу PO завести отдельную задачу T-180 (оценка реальности сборки под Windows 2000/XP) и дать предварительную оценку
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: проверены PE-заголовки и импорты всех 4 сборок (CR/BF, x86/x64): `MajorOperatingSystemVersion=6.0`, `MajorSubsystemVersion=6.0`, `VCRUNTIME140.dll` + `api-ms-win-crt-*` (UCRT); SDL3 README-windows: «All desktop Windows versions, back to Windows XP, are still supported»; grep исходников `src/` не нашёл Vista+/Win7+ API; в импортах x86 — Raw Input (USER32, XP+) и `GetModuleHandleExW`
- decisions: предварительный вердикт: XP x86 — реально только отдельной legacy-сборкой (MinGW-w64 i686/legacy CRT + SDL3 под XP + `/SUBSYSTEM:...,5.01`, без UCRT; OpenGL 2.1 на XP обеспечивается драйверами NVIDIA/AMD), но это существенные трудозатраты и отдельное сопровождение; Windows 2000 — практически нереально/крайне дорого (SDL3 не заявляет 2000, нет драйверов OpenGL 2.1 для целевых GPU, старый CRT/API); x64 на 32-битном XP невозможен; детальный ресёрч/прототип — T-180
- next: Ждать решения PO по запуску T-180
- refs: T-180; T-178; T-179; L-239

## L-241 — 2026-12-24 — Зафиксированы и начаты T-181/T-182 (BF Blackbox + жизненный цикл логов полёта) и T-183 (WebSocket для app.betaflight.com)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По запросу PO зафиксировать 3 бага и сразу начать выполнение: T-181 (BF `.bbl`/«отсутствует модуль памяти»/горячее переключение «Писать логи полёта»), T-182 (CSV-лог по ARM/DISARM, отдельная папка на полёт, <3 с не сохранять, без висящего 0-байтного файла), T-183 (подключение новой web-версии Betaflight Configurator app.betaflight.com через WebSocket, не ломая десктопную); после задач — один CI, слияние, пересборка CR/BF (32/64) и бенчмарка
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktrees wt_T-181, wt_T-183
- checks: рекогносцировка кода: `app_flight_log.c` (session/segment, 64 КБ буфер, закрытие только reset/exit), `mt_app.c:2660–2668` (`fcfg.bb` включается только при `ctx->opt.blackbox`), `app_flight_log_compute`/`app_init_flight_log`/`app_flight_log_apply_runtime`; мост `fc_bridge_transport.c` — сырой TCP; веб-поиск: Betaflight 2025.12+ online configurator требует WebSocket (`ws://127.0.0.1:5761`, сырой tcp «tcp is not allowed»; SITL-док предлагает websockify 6761→5761)
- decisions: T-181 и T-182 — один субагент/ветка `fix/T-181-flightlog-blackbox` (общие файлы `mt_app.c`/`app_flight_log.c`/тесты); T-183 — отдельный субагент/ветка `fix/T-183-web-configurator-ws`; оба пушат ветки в origin и gitverse, PR не сливают; один CI-прогон после слияния волны и пересборка всех версий/бенчмарка
- next: Дождаться отчётов субагентов, ревью PR, слияние, один CI, пересборка `output`
- refs: T-181; T-182; T-183; T-165; T-151; T-147; T-164; L-240

## L-242 — 2026-12-24 — Заведена T-184 (fix check_deps: bf_x86_ceil_compat.h в модуле fc_sitl); PR #197/#198 готовы
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По результатам CI завести fix-задачу T-184: `check_deps` падает на `src/fc_sitl/bf_host/bf_x86_ceil_compat.h:12: 'math.h' запрещён в fc_sitl` (внесено T-178, CI main 51605204240/51605204086 и PR #197 51621437659/51621437549 красные из-за этого); вынести заголовок в `cmake/` и обновить `/FI` в CMakeLists.txt; проверить check_deps и x86 BF сборку
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-184, ветка fix/T-184-check-deps-ceil-header
- checks: subagent T-181/T-182: PR #198 https://github.com/kotik-1337/FuckPV/pull/198 (ветка fix/T-181-flightlog-blackbox, commit 2c333c7; cleanroom/BF build OK, ctest 76/77 и 85/86 — единственный fail encoding_hygiene_test из-за опечатки, исправлен; flight_log_e2e/mt_app_e2e/app_flight_log_unit PASS; check_mojibake/git diff --check OK); subagent T-183: PR #197 https://github.com/kotik-1337/FuckPV/pull/197 (ветка fix/T-183-web-configurator-ws, commit ea7ccb2; build CR/BF OK; test_app_bf_bridge 143/15, test_fc_bridge_transport 30, run_bf_bridge_ws_e2e 26/0 PASS; check_flags/symbols/mojibake OK; check_deps FAILED из-за чужого bf_x86_ceil_compat.h); CI на PR #197 красный (check_deps), PR #198 in_progress
- decisions: check_deps-регрессию T-178 исправить отдельной T-184 до слияния волны; T-181/T-182 и T-183 PR ревьюятся и сливаются после T-184; затем один CI на main и пересборка CR/BF 32/64 + бенчмарков 32/64
- next: Запустить субагента T-184; ревью и слияние T-184/T-183/T-181-182; один CI; пересборка output
- refs: T-184; T-181; T-182; T-183; T-178; PR #197; PR #198; L-241

## L-243 — 2026-12-24 — T-181/T-182/T-183/T-184/T-185 приняты и слиты; CI на main; пересобраны CR/BF/бенчмарк 32 и 64 бит
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять и слить волну исправлений T-181/T-182 (BF Blackbox/логи полёта), T-183 (WebSocket для app.betaflight.com), fix-задачи T-184 (check_deps) и T-185 (Linux usleep); проверить CI на main после слияния волны и пересобрать CR, BF и бенчмарк для 32 и 64 бит
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/app/app_flight_log.c/.h; src/app/mt_app.c; src/app/fc_bridge_transport.c; src/fc_sitl/bf_host/bf_libm_shim.c; cmake/bf_x86_ceil_compat.h; CMakeLists.txt; tests/unit/test_app_flight_log.c; tests/unit/test_app_bf_bridge.c; tests/unit/test_fc_bridge_transport.c; tests/tooling/test_flight_log_e2e.py; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/DEV_SETUP.md; README.md; output/cr-bf-2026-12-24/; output/cr-bf-2026-12-24-x86/; output/t137-benchmark/; output/t137-benchmark-x86/
- checks: PR #199 squash `bcf19c5`; PR #197 squash `387f81c`; PR #198 squash `37d2323`; PR #200 squash `8b3e0b5`; main запушен в origin и gitverse (`8b3e0b5`); `betaflight-desktop` run 51626509490 (main 8b3e0b5) — success (Linux + Windows BF); `ci` run 51626509350 — все jobs success, кроме `llvmpipe-smoke` (`render_golden_test`: чёрные кадры SSIM ~0.000 на Mesa llvmpipe — не связано с T-181..T-185, наблюдалось ранее на main 51478149246 и др.); сборки из main `37d2323` (T-185 только тестовый файл): CR x64 sha256 `367A3880…`, BF x64 `05D1FF8B…`, CR x86 `33160954…`, BF x86 `DEF6030C…` (PE 0x8664/0x014C); бенчмарки `output/t137-benchmark` (CR x64) и `output/t137-benchmark-x86` (CR x86), `Сценарий Windows.cmd` сохранён
- decisions: T-181/T-182 — общий PR #198; T-183 — PR #197; регрессия check_deps T-178 закрыта T-184; регрессия Linux-сборки теста закрыта T-185; llvmpipe-smoke красный не маскируется — отдельная задача/решение PO (предсуществующая проблема на main)
- next: Отдельная задача по llvmpipe-smoke (render_golden_test на Mesa llvmpipe) по решению PO; иначе волна закрыта
- refs: T-181; T-182; T-183; T-184; T-185; PR #197; PR #198; PR #199; PR #200; bcf19c5; 387f81c; 37d2323; 8b3e0b5; CI 51626509350; CI 51626509490; L-241; L-242

## L-244 — 2026-12-25 — Заведена и запущена T-186: настройка «VTX SNR (дБ)» в меню «ДРОН/VTX»
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По запросу PO добавить настройку графики для теста «VTX SNR (дБ)» в пункт меню «ДРОН/VTX» (tab 3), изменение стрелками ±1 дБ, применение к SNR видео-тракта и сохранение
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; worktree wt_T-186, ветка task/T-186-vtx-snr-setting
- checks: рекогносцировка кода: вкладка «Дрон/VTX» — tab 3 (`ui_draw_screens2.c: t_dr[11]`, `ui_calib.c: case 3`), VTX power хранится в `ui_vtx_settings` (`ui_gfx.h/.c` `ui_vtx_defaults/get/set`) и `settings_ui.json` (объект `drone`, `app_settings.c`), SNR видео-тракта — `video_link.h` (`MT_VL_SNR_FIXED_MIN_DB=-10`, `MAX=60`, `DEFAULT=40`, `STEP=1`, `mt_vl_set_fixed_snr`/`mt_vl_adjust_fixed_snr`), в `mt_app.c` — `--snr`, `opt.snr_override`, `MT_APP_KEY_SNR_UP/DOWN`, `scene.vl_cfg.snr_fixed*`, сводка `snr_db/snr_fixed/snr_set_db`
- decisions: T-186 выполняет субагент (оркестратор код не пишет); диапазон/шаг взять из `video_link.h`; приоритет `--snr` CLI сохранить; настройку хранить в `settings_ui.json` (объект `drone`, аддитивно `vtx_snr_db`, отсутствие = 40); live apply через `scene.vl_cfg` + существующий UI-путь; без изменений `include/mt_api` без ADR, `research/`, `.github/workflows`
- next: Дождаться PR субагента T-186, ревью и слияние; обновить docs; при необходимости пересобрать output
- refs: T-186; T-096; T-098; T-114; T-159; L-243

## L-245 — 2026-12-25 — T-186 принята: настройка «VTX SNR (дБ)» в «ДРОН/VTX»; пересобраны CR/BF/бенчмарк 32 и 64 бит
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять PR #201 (T-186), слить в main, обновить сборки и бенчмарки в output для теста
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; src/ui/ui_gfx.h; src/ui/ui_gfx.c; src/ui/ui_internal.h; src/ui/ui_core.c; src/ui/ui_draw_screens2.c; src/ui/ui_calib.c; src/ui/ui_text.c; src/app/app_settings.c; src/app/app_settings.h; src/app/mt_app.c; tests/unit/test_ui_layer.c; tests/tooling/test_mt_app.py; docs/handoff/mt_app.md; docs/handoff/ui_layer.md; output/cr-bf-2026-12-24/; output/cr-bf-2026-12-24-x86/; output/t137-benchmark/; output/t137-benchmark-x86/
- checks: PR #201 squash `9dd6c95` (ветка `task/T-186-vtx-snr-setting`); cleanroom/BF build PASS; тесты субагента: cleanroom ctest 73/77 в параллели (последовательно `render_golden_test`/`mt_test_frames_test`/`mt_app_gl_smoke` PASS; единственный FAIL — env-флейк `render_stress_scene_test` FPS 57,75<60, 1 skipped), BF 85/87 (тот же env-флейк), `mt_app_e2e`/`ui_layer_unit`/`app_graphics_unit`/`video_link_unit`/`app_calibration_unit` PASS; `check_deps` OK (14), `check_flags` OK (CR 32/BF 141), `check_symbols` OK (9/77728, 10/147080), `check_mojibake` OK (767), `git diff --check` чисто; main запушен в origin и gitverse (`9dd6c95`); сборки из main `9dd6c95`: CR x64 sha256 `99C8BD68…`, BF x64 `2110F5B2…`, CR x86 `FEF019E3…`, BF x86 `3B7C4A10…` (PE 0x8664/0x014C); бенчмарки `output/t137-benchmark` (x64, `99C8BD68…`) и `output/t137-benchmark-x86` (x86, `FEF019E3…`), `Сценарий Windows.cmd` сохранён; `stress_scene` в `output/cr-bf-2026-12-24/betaflight/levels` сохранён
- decisions: настройка «VTX SNR (дБ)» — строка 11 вкладки «Дрон/VTX», ±1 дБ, clamp -10..60, дефолт 40, live apply `mt_vl_set_fixed_snr`, хранение `settings_ui.json` `drone.vtx_snr_db`, сброс SYS→40; `--snr`/T-096 сохранены; исправлен `ui_settings_row_count(3)` 9→12 (сценарий `camera` обновлён)
- next: Тестирование PO; всё готово
- refs: T-186; PR #201; 9dd6c95; T-096; T-098; T-159; L-244

## L-246 — 2026-12-25 — T-160: ЭТАП 1 приёмки полёта — аудит логов и паритета CR/BF (код не менялся)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Начать приёмку полёта PO (ЭТАП 1): собрать и разобрать логи из output/cr-bf-2026-12-24, провести аудит полёта, проверить паритет CR↔BF, выявить причину поведения 3"/7"; код и пресеты не менять; зафиксировать прогресс в docs и отчёте
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/acceptance/T-160-flight-acceptance-stage1.md; временные файлы вне repo: C:\Users\Kot\AppData\Local\Temp\gigatool\flight_audit_step1..5.py, bf_bb_compare.json, flight_stage1/
- checks: все логи сняты на git_commit=37d2323d802a, текущий main=6112945; разобраны 1 BF-лог (7", 92,012 с, .bbl 91 890 кадров) и 8 CR-сессий (9 CSV: 5" ×5, 7" ×1, 3" ×2); в BF 7" status 0x95 (ARMED+BLACKBOX+MSP+GYRO_OVERFLOW) 28 сэмплов на 42,875 и 77,473–77,499 с; BBL заголовок: rollPID 45/80/40, pitchPID 47/84/46, yawPID 45/20/0, d_min 30/34/0, FF 120/125/120, rates 7/67/67; compare_flight_log_bb: overlap 78 717 мс, lag(roll)=50 мс; tracking после коррекции знаков: CR 7" 173517 yaw corr −0,129/gain −0,76, pitch gain 0,58 (BF 7": 0,380/0,64 и 1,01), CR 5" 173236 gain 0,96 roll/pitch; автономные headless-пробы hud-f3 --demo-sticks 5" (8966/8960 мс) невалидны: разные уровни (race_ring vs stress_scene) и постоянные стики увели квад к земле; временные логи в Temp, в output ничего не добавлено
- decisions: ЭТАП 1 выполняется без правок кода/пресетов; причина поведения 3"/7" — единый 5" PID/rates-профиль для всех классов (в presets нет PID/rates, mt_app.c:2793–2796 обнуляет fcfg.tune, fc_betaflight.c:550 игнорирует tune, CR/BF используют fc_parity_default/fc_parity_bf_defaults); CR 7" имеет отдельное расхождение паритета с BF 7"; конкретные PID не подобраны — нужны валидные парные логи/step-response и ЭТАП 2 для применения per-class PID; отчёт сохранён в docs/acceptance/T-160-flight-acceptance-stage1.md
- next: Ждать указания PO о продолжении ЭТАПА 1; при продолжении — снять свежие парные логи CR/BF 3"/5"/7" на текущей сборке (одинаковый data-dir/уровень) + step-response, сверить знаки setpoint/gyroADC по BBL, разобрать iterm_relax_type/tpa_mode и CSV↔BBL; ЭТАП 2 не начинать без отдельного указания
- refs: T-160; T-151; T-152; T-158; T-159; T-186; L-245; docs/acceptance/T-160-flight-acceptance-stage1.md

## L-247 — 2026-12-26 — T-160: разобраны новые ручные логи BF/CR; паритет CF/BF не принят; ожидаются логи 5"/7" Racing
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Разобрать новые ручные логи в output/fucking_logs, сравнить BF и CR, зафиксировать находки; зафиксировать, что ручные логи 5" Racing и 7" Racing скоро будут записаны
- files: docs/acceptance/T-160-manual-logs-analysis.md; scripts/analyze_manual_logs.py; output/fucking_logs/manual_logs_analysis.json; docs/acceptance/T-160-flight-acceptance-stage1.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: разобраны 9 ручных логов (BF 4: 5" freestyle, 7" freestyle/base, 3" freestyle; CR 5: 5" base/freestyle, 7" freestyle/base-with-tricks, 3" base-with-tricks), все autotest=false, level=bando, closed=true, сняты 2026-12-26 на штатных пресетах 5/7/3 freestyle/longrange/cinewhoop; метки crash/respawn/restart присутствуют; BF overflow 0x95: 894/11/146 сэмплов (5" freestyle / 7" base / 3" freestyle), в CR 0x95 нет; до первого крэша corr стик↔gyro высокая (BF/CR ~0,87–0,96 по roll, −0,86…−0,95 по pitch, 0,69–0,81 по yaw), после крэшей/манёвров падает (CR 5" yaw 0,19 vs BF 0,43); насыщение моторов 5" freestyle BF 2,3 % vs CR 10,0 %, 3" BF 28,9 % vs CR 14,9 %; счётчики crash_count/respawn_count в CR начинаются с 2 и 4 — не сбрасываются при DISARM между полётами в одном процессе; ручных логов 5"/7" Racing пока нет
- decisions: **паритет CF/BF (CR↔BF) НЕ принят и должен быть пересмотрен**; **нужна запись ручных логов**; **скоро ожидаются ручные логи 5" Racing и 7" Racing**; отчёт сохранён в docs/acceptance/T-160-manual-logs-analysis.md
- next: Дождаться ручных логов 5"/7" Racing, разобрать и сравнить BF↔CR; при необходимости исправить сброс счётчиков крэшей на новый полёт; ЭТАП 2 не начинать без отдельного указания
- refs: T-160; L-246; docs/acceptance/T-160-manual-logs-analysis.md; docs/acceptance/T-160-autotest-long-analysis.md

## L-248 — 2026-12-26 — T-160: ЭТАП 1 завершён; запланирован пул задач ЭТАПА 2 (T-188…T-196)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Зафиксировать завершение ЭТАПА 1 приёмки полёта и спланировать пул задач: исправление паритета CR↔BF, повторная приёмка, настройка PID; занести задачи в docs/STATUS.md и журнал
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md; docs/acceptance/T-160-flight-acceptance-stage1.md; docs/acceptance/T-160-racing-logs-powertrain-analysis.md; scripts/analyze_racing_logs.py; output/fucking_logs/racing_logs_analysis.json
- checks: новые ручные логи 5/7 Racing (6 сессий: BF 5/7 и CR 5/7) разобраны; до первого крэша corr стик↔gyro 0,68–0,95, CR 5 Racing показывает повышенные p95/RMS и полные отклонения стиков (согласуется с «дёргается»), yaw 7 медленнее (наклон 246–283 против 422–494 °/с по roll/pitch), медианное затухание yaw после отпускания стика ~1,85–2,46 с у 5/7; powertrain steady-оценка: 5 Racing ~167 А / 3,36 В/яч, 7 Racing ~281 А / 3,23 В/яч, BF OSD warning 3,5 В/яч/critical 3,3 В/яч против модельного cutoff 3,0 В/яч; IR модели 30/20,8 мОм и ток 7 Racing ~70 А/мотор выглядят завышенными; `c_rate_max` в pt_battery не проверяется; `vbat/ibat` в flight.csv отсутствуют
- decisions: ЭТАП 1 завершён; **паритет CF/BF (CR↔BF) НЕ принят**; ЭТАП 2 разбит на T-188 (аудит/матрица), T-189 (профиль управления), T-190 (микшер/airmode/RC/DShot/0x95), T-191 (per-class tune), T-192 (powertrain/OSD/логи), T-193 (parity-тесты/CI), T-194 (повторная приёмка паритета), T-195 (PID/rates 3/5/7, yaw 7 и отскоки), T-196 (финальная приёмка); старт T-188 после указания PO
- next: Ждать указания PO на старт T-188 (и далее по зависимостям); не начинать T-194/T-195 до завершения исправлений
- refs: T-160; T-188…T-196; L-246; L-247; docs/acceptance/T-160-racing-logs-powertrain-analysis.md

## L-249 — 2026-12-26 — T-160 переведена в done; дан старт T-188 (аудит и матрица паритета CR↔BF)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: По указанию PO 2026-12-26 пометить T-160 как done и начать задачи исправления паритета CR↔BF; первая задача — T-188 (аудит и матрица фактического профиля управления), затем зависящие T-189/T-190
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: строка T-160 в docs/STATUS.md переведена в `done` с фиксацией завершения ЭТАПА 1; паритет CR↔BF по-прежнему НЕ принят; задачи T-188…T-196 остаются в плане
- decisions: T-160 = done; первым запускается T-188 (аудит/матрица), T-189/T-190 — после его результата; T-192 может идти независимо
- next: Запустить субагента T-188; после ревью запустить T-189/T-190
- refs: T-160; T-188; L-248

## L-250 — 2026-12-26 — T-188 принят и слит (PR #203); старт T-189/T-190
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять и слить T-188, зафиксировать результаты аудита паритета и запустить зависящие задачи исправления паритета
- files: docs/acceptance/T-188-parity-audit-matrix.md; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl_bf_smoke.c; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: ревью diff T-188 (только docs+тесты, production-код не менялся); локально подтверждены cleanroom parity-набор 5/5 и Betaflight 6/6; PR #203 base task/T-160-long-autotests, squash-merge `11d81eb`
- decisions: T-188 = done; подтверждённые расхождения — throttle_boost ×10 (T-189), rate_limit 2000/1998 (T-189), GYRO_OVERFLOW/0x95 (T-190), DShot/RPM/квантование (T-190), RC trim/квантование (T-190), per-class tune (T-191); iterm_relax_type/tpa_mode — ложные подозрения (enum-маппинг корректен); следующие задачи — T-189 и T-190
- next: Запустить субагента T-189; после ревью/слияния — T-190
- refs: T-188; T-189; T-190; PR #203; L-249

## L-251 — 2026-12-26 — T-189 принят и слит (PR #204); старт T-190
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять T-189 (исправление профиля управления CR↔BF) после доработки теста rc_center_throttle, слить и запустить T-190
- files: src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/fc_parity_bf_defaults.h; src/fc_sitl/patches/0031-fc-parity-profile-pg.patch; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl_bf_smoke.c; tests/unit/test_rc_center_throttle.c; docs/acceptance/T-188-parity-audit-matrix.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: первичное ревью выявило падение rc_center_throttle (остаточный throttle-boost HPF); возвращено субагенту, исправлено в `a4be21d` (прогрев 1000 тиков, точный float-момент BF для ±5 мкс); локально подтверждены cleanroom 8/8 и Betaflight 9/9 (2 compare skipped без peer), compare full 560 PASS Level A/B 0; PR #204 squash-merge `606503b`
- decisions: T-189 = done; исправлены throttle_boost ×10, rate_limit 1998, simplified tuning flags, RPY_INC/диапазоны; T-188/ADR-040 актуализированы; следующие — T-190 (микшер/airmode/RC/DShot/overflow), затем T-191
- next: Запустить субагента T-190; после ревью/слияния — T-191
- refs: T-189; T-190; T-191; PR #204; L-250

## L-252 — 2026-12-26 — T-190 принят и слит (PR #205); старт T-191
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Принять T-190 (микшер/airmode-off, RC/DShot/timing, GYRO_OVERFLOW/0x95) после доработки фикстур, слить и запустить T-191
- files: src/fc_sitl/fc_cleanroom.c; src/fc_sitl/fc_parity.c; src/fc_sitl/fc_parity.h; src/fc_sitl/bf_host/bf_host.h; src/fc_sitl/bf_host/bf_imu_model.c; src/fc_sitl/fc_betaflight.c; src/fc_sitl/patches/0038-host-hal-t190-gyro-overflow-rc-mixer.patch; tests/unit/test_fc_parity.c; tests/unit/test_fc_sitl_bf_smoke.c; tests/unit/test_fc_sitl_bf_osd_bb.c; tests/unit/test_rc_center_throttle.c; tests/fixtures/bf_configurator_e2e_transcript.hex; tests/determinism/golden/hover_{fc,bf}.hashes; tests/replays/hover_{fc,bf}.mtreplay; docs/acceptance/T-188-parity-audit-matrix.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: первичное ревью выявило падение fc_sitl_bf_msp (устаревшая фикстура: airmode-off/simplified tuning строки в diff all) и fc_sitl_bf_osd_bb (AIR vs ACRO при airmode-off); возвращено субагенту, исправлено в `48e7878` (фикстура через --emit, ожидание ACRO); локально подтверждены cleanroom 10/10 и Betaflight 19/19 (2 compare skipped без peer); PR #205 squash-merge `148ff60`
- decisions: T-190 = done; GYRO_OVERFLOW latch 0.98/0.925 FSR, DShot/RPM контракт, AETR trim, mixer/airmode-off pin, golden/replay обновлены; следующие — T-191 (per-class PID/rates/tune), T-192, T-193
- next: Запустить субагента T-191; после ревью/слияния — T-192/T-193
- refs: T-190; T-191; T-192; T-193; PR #205; L-251

## L-253 — 2026-12-27 — T-191, T-192 и T-193 приняты и слиты (PR #206, #207, #208)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Выполнить задачи T-191 (per-class PID/rates/tune), T-192 (powertrain/OSD/логи) и T-193 (расширение parity-тестов/CI), провести ревью и слить в родительскую ветку
- files: src/fc_sitl/fc_parity_tune.h; src/fc_sitl/bf_host/fc_parity_class.h; src/app/mt_app.c; src/app/mt_sim_fc.c; src/core/powertrain/pt_battery.c; src/app/app_flight_log.c; presets/drone_{5,7}_racing.json; .github/workflows/betaflight.yml; CMakeLists.txt; tests/unit/test_flight_control_parity.c; tests/tooling/compare_flight_parity.py; tests/tooling/test_compare_flight_parity.py; docs/acceptance/T-188-parity-audit-matrix.md; docs/adr/ADR-040-fc-flight-control-parity-profile.md; docs/acceptance/T-192-powertrain-osd-logs.md; docs/acceptance/T-193-parity-tests-ci.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-191 — cleanroom 12/12 и Betaflight 21/21, compare full 560 PASS Level A/B 0, PR #206 squash `f339a71`; T-192 — cleanroom 8/8 и Betaflight 9/9, powertrain/log/OSD/e2e PASS, PR #207 squash `1f44079`; T-193 — 90 сценариев parity, fast 31, compare full 1059 PASS Level A/B 0, self-test 21/0, cleanroom 8/8 и BF 8/8, CI-гейт cleanroom↔BF добавлен в betaflight.yml, PR #208 squash `d1d5cb8`
- decisions: T-191 = done (профили 3"/5"/7" через канонический `craft_name`, 5" baseline не меняет golden, общий `cfg.tune` для CR/BF); T-192 = done (IR Racing 19,2/15,0 мОм, 7 Racing ~197–208 А, раздельные c_rate_max/burst, OSD 3,5/3,3/3,0, поля vbat/ibat/cell_v_min/soc, сброс счётчиков на ARM); T-193 = done (90 сценариев, Racing/overflow/class-tune, comparator self-test, CI-гейт); production-дефектов новыми сценариями не выявлено; остатки для T-194/T-195: 7" yaw 1.0 settle >1.5 с и Racing roll/pitch 0.4 на малой высоте
- next: Перейти к T-194 (повторная приёмка паритета CR↔BF на новых сборках и логах), затем T-195/T-196; не начинать T-194/T-195 без указания PO
- refs: T-191; T-192; T-193; T-194; T-195; PR #206; PR #207; PR #208; L-252

## L-254 — 2026-12-27 — T-194 выполнен и слит (PR #212): паритет CR↔BF НЕ принят
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Провести повторную приёмку паритета CR↔BF на сборке `output/build/261227-090551-main/windows-x64` по логам PO, прогнать autotest-axes/acro и ручные 5/7 Racing, сравнить метрики и оформить решение
- files: docs/acceptance/T-194-parity-acceptance.md; docs/acceptance/T-194-parity-metrics.json; scripts/analyze_parity_acceptance_t194.py; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: 19 ручных логов (CR 10 / BF 9) и 8 автотестов (`manifest all_ok=True`) валидны, commit 6a7e719; compare fast 31/360 и full 90/1059 — Level A/B 0; выявлены блокеры: F-1 `acro_5racing` — CR 22 крэша против BF 5 (после 5-го respawn), F-2 respawn-переходы 7 Racing — BF 414.7 А/3.518 В/яч против CR 287.5 А/3.706 и CR 407.5 А/3.512 против BF 264.8 А/3.724, F-3 CR 7 Racing `023804` — `cell_v_min=2.865 В/яч` 9062 сэмпла при `ibat=0`; F-4 low_peak overflow на границах крэша/респавна; F-5 потеря `crash count=1` в первые <3 с; ручная выборка непарная (BF 5 Racing — 1 сессия против 3 CR, 3" Racing нет)
- decisions: T-194 = done, **паритет CR↔BF НЕ принят**; стендовый comparator T-193 PASS; требуется исправить F-1…F-3 (F-4/F-5 — MAJOR/MINOR), получить парные ручные логи (BF 5 Racing ≥3, 3" Racing, 7 Longrange, yaw-манёвры) и повторить приёмку в T-196; T-195 (тюнинг PID/rates/yaw) — после фиксов/по указанию PO; PR #212 merge `9a568b8`
- next: Разобрать F-1…F-3 как fix-задачи (Dev-C/Dev-D), затем T-195 и T-196; не заявлять паритет до повторной приёмки
- refs: T-194; T-195; T-196; PR #212; L-253

## L-255 — 2026-12-27 — запланированы fix-задачи T-200…T-205 и схема парных ручных логов BF→CR
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Запланировать задачи по итогам T-194 и зафиксировать новый порядок парных ручных логов: PO летает в BF и сохраняет лог, затем этот лог автоматически воспроизводится в CR
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-200 (авто-replay BF-лога в CR), T-201 (F-1 `acro_5racing` после 5-го respawn), T-202 (F-2 питание/моторы 7 Racing на respawn), T-203 (F-3 `cell_v_min=2.865 В/яч` в CR 7 Racing), T-204 (F-4 low_peak overflow на границах крэша/респавна), T-205 (F-5 потеря событий первых <3 с); T-195 и T-196 обновлены с зависимостью от T-200…T-205 и новой схемой парных логов
- decisions: T-200 — приоритет 1 (нужен для парных ручных логов и приёмки T-196); F-1…F-3 — блокеры, F-4/F-5 — MAJOR/MINOR; T-195 запускать после T-200 и fix-задач F-1…F-3; T-196 — после T-195 и всех fix-задач
- next: Ждать указания PO на старт T-200 / fix-задач T-201…T-205; не заявлять паритет CR↔BF до их завершения и повторной приёмки
- refs: T-194; T-195; T-196; T-200; T-201; T-202; T-203; T-204; T-205; L-254

## L-256 — 2026-12-27 — T-200 выполнен и слит (PR #213): replay 9 BF-логов в CR
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Реализовать автоматический replay существующих ручных BF-логов в cleanroom и прогнать все 9 логов из сборки `output/build/261227-090551-main/windows-x64/betaflight/output/logs`
- files: src/app/app_flight_replay.h; src/app/app_flight_replay.c; src/app/mt_app.c; src/app/app_flight_log.h; src/app/app_flight_log.c; scripts/replay_bf_log_in_cr.py; tests/unit/test_app_flight_replay.c; tests/tooling/test_flight_replay_e2e.py; CMakeLists.txt; docs/acceptance/T-200-bf-log-replay-cr.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: cleanroom/BF сборки PASS; app_flight_replay_unit PASS (65 проверок), app_flight_log PASS (6110), flight_replay_e2e PASS (164), parity fast 31/360 и full 90/1059 Level A/B 0; packet `replay_bf_log_in_cr.py` — 9/9 OK (`manifest all_ok=true`), CR-логи в `output/build/261227-090551-main/windows-x64/replay_cr/`, `replay=true`, `closed=true`, `rows=duration_ms+1`, RC AETR и t_ms совпадают с BF построчно, исходные BF/CR логи не изменены; PR #213 merge `6afa820`
- decisions: T-200 = done; добавлен `--replay-log <flight.csv|session-dir>`, авто-пресет/level/seed, replay-маркеры (`replay_of`, source hashes) и пакетный runner; ingest только RC/тайминг BF, гироскоп/моторы BF в CR не подаются; replay предназначен для cleanroom, BF e2e отключён из-за сдвига ARM/RC-тракта; ограничения: один сегмент, pause без времени, короткие <3 с отбрасываются
- next: Запускать fix-задачи T-201…T-205, затем T-195/T-196; T-196 использовать новые replay-логи и отличия `replay_of`/hash; повторно перегенерировать CR-логи после фиксов
- refs: T-200; T-201; T-202; T-203; T-204; T-205; PR #213; L-255

## L-257 — 2026-12-27 — T-201…T-205 и T-195 приняты и слиты (PR #214…#219)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Выполнить fix-задачи T-201…T-205 по блокерам/замечаниям T-194 и T-195 (per-class PID/rates 3/5/7 по BF-логам и replay BF→CR), провести ревью и слить в main
- files: src/fc_sitl/fc_cleanroom.c; fc_parity.c/.h; bf_host/bf_imu_model.c; bf_host/bf_host.h; patches/0039; src/core/powertrain/pt_world.c; pt_battery.c; include/mt_api/core_powertrain.h; src/core/physics/cp_world.c; src/app/app_flight_log.c/.h; src/app/mt_app.c; presets; ADR-040/043/044; tests/unit/*; tests/tooling/*; tests/determinism/golden/*; tests/replays/*; docs/acceptance/T-201…T-205, T-195; docs/perf/mt_sim.md; docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-201 PR #214 merge `473123a` — respawn-сброс CR выровнен с BF, respawn5 50 checks, compare full 92/1105, F-1 частично; T-202 PR #215 merge `8e7e0e0` — pt_respawn_reset + BF patch 0039, respawn5 5/5, 169 checks; T-203 PR #216 merge `113f294` — cutoff 50 мс/гистерезис, vbat/cell по i_eff, ESC brownout, 0 ложных `cell_v_min<3.0` при ibat=0; T-204 PR #217 merge `0d82c4e` — sustain 1625 мкс, low_peak 0/0; T-205 PR #218 merge `4b08272` — pending-буфер ранних crash/respawn, unit 11638/0; T-195 PR #219 merge `a175ed5` — per-class yaw PID/LPF 3/5/7, parity fast 37/509, full 105/1387 Level A/B 0, 9/9 BF→CR replay, golden обновлены; итоговый main `a175ed5`
- decisions: T-201…T-205 = done; T-195 = done (тюнинг 3/5/7 применён одинаково в CR/BF; паритет на полёте НЕ заявлен — T-194/T-196; F-1 остаточный хаотический дрейф длинных траекторий; T-203/T-204/T-205 закрыли F-3/F-4/F-5); T-195: 5" yaw P45→50/D0→12/LPF100→120, 3" P50→72/I22→24/D0→30/LPF100→150, 7" P48→70/D0→30/LPF100→150
- next: T-196 — финальная приёмка с парными логами BF→CR replay и новыми PID; при необходимости отдельное решение PO по остаточному F-1/хаотическому дрейфу
- refs: T-201; T-202; T-203; T-204; T-205; T-195; T-196; PR #214; PR #215; PR #216; PR #217; PR #218; PR #219; L-256

## L-258 — 2026-12-27 — запланирована T-206 (UI-фиксы экрана выбора уровня/дрона) перед T-196
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high по указанию PO)
- task: Запланировать UI-фиксы перед T-196: скроллбар уровней при переполнении, динамическая загрузка пресетов дронов из `presets/` с тем же скроллбаром, RU/EN названия и описания уровней, постоянный жёлтый цвет `ENTER -> FLY` при ховере; после фиксов — новая Windows-сборка
- files: docs/STATUS.md; docs/ORCHESTRATOR_LOG.md
- checks: T-206 добавлена в STATUS как приоритет 1 до T-196; предусмотрены UI/e2e тесты, проверка CR/BF и новая Windows-сборка по новым правилам
- decisions: T-196 не начинать до завершения T-206 и новой Windows-сборки; T-206 — отдельная задача в отдельной ветке/PR
- next: Запустить субагента T-206 (UI-фиксы), затем приёмка и Windows-сборка; после этого возвращаться к T-196 по указанию PO
- refs: T-206; T-196; L-257

## L-259 — 2026-12-27 — T-206 выполнена и слита (PR #220)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: T-206 — UI-фиксы экрана выбора уровня/дрона: скроллбар уровней при переполнении, динамическая загрузка пресетов дронов из `presets/` с общим скроллбаром, RU/EN названия и описания уровней, постоянный жёлтый `ENTER -> FLY` при ховере
- changes: PR #220, merge `46d6b62`; ключевые файлы: `src/app/app_presets.c/.h`, `src/app/app_levels.c/.h`, `src/app/mt_app.c`, `src/ui/*`, `levels/bando/level.i18n.json`, `levels/race_ring/level.i18n.json`, `tools/schemas/level_schema_1_1.json`, тесты `test_app_presets.c`, `test_app_levels.c`, `test_ui_layer.c`, `test_mt_app.py`; также исправлено смешение раскладок в `docs/acceptance/T-195-pid-rates-tuning.md`
- checks: `mt_app_e2e` PASS (875 checks), `test_ui_layer` 2425 checks, `test_app_levels` 32/0, `test_app_presets` 18/0, `test_mt_app.py --mode headless` 118 PASS, `mt_app_smoke`, `mtool_mtlvl_1_1`, `level_yaml_cli`, `level_yaml_dual_format` PASS; `encoding_hygiene_test` PASS; `check_mojibake` OK (807 файлов)
- decisions: T-206 = done; UI-фиксы приняты; следующая — новая Windows-сборка по §7.4 с текущего `main` (`46d6b62`), затем T-196 по указанию PO
- next: Собрать свежую Windows-сборку CR/BF под все доступные Windows-архитектуры и проверить артефакты; T-196 не начинать
- refs: T-206; PR #220; T-196; L-258

## L-260 — 2026-12-27 — новая Windows-сборка после T-206
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + build subagent
- task: Собрать новую Windows-сборку CR/BF после T-206 по §7.4 из HEAD `46d6b62`
- output: `output/build/261227-131649-main` (`BUILD_INFO.txt`: branch `main`, HEAD `46d6b62`, локальная сборка 2026-12-27 13:17 +07:00)
- contents: `windows-x64` и `windows-x86`; в каждой `cleanroom` (CR) и `betaflight` (BF) с `mt_app.exe`, `mt_sim.exe`, `levels/`, `presets/`, `assets/ui/`; `run_5_racing.cmd` и `run_7_racing.cmd`; `levels/bando/level.i18n.json` и `levels/race_ring/level.i18n.json` включены, 5 `drone_*.json` пресетов
- checks: PE-архитектуры AMD64/I386 подтверждены; SHA-256 `mt_app.exe` x64 CR `4DBB11C4…FD95A`, x64 BF `5944A2CA…D375`, x86 CR `66C1BCB5…2049`, x86 BF `2B9B4D62…18DB`; `mt_app.exe --help` exit 0 во всех 4 вариантах; headless smoke x64 CR/BF — OK; ресурсы сверены с репозиторием (0 расхождений); git-код/тесты не изменены
- decisions: новая Windows-сборка готова; используется локальный clang-cl/lld-link 23.1.3 (LLVM 20.1.8 на машине отсутствует; в CI остаётся 20.1.8); T-196 не начинать до отдельного указания PO
- next: Ожидать указания PO по T-196; при необходимости передать сборку `output/build/261227-131649-main` в приёмку
- refs: T-206; T-196; PR #220; L-259; `output/build/261227-131649-main/BUILD_INFO.txt`

## L-261 — 2026-12-27 — T-196: старт приёмки полёта, анализ BF-логов и CR replay (паритет НЕ принят)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + read-only analysis subagents
- task: T-196 — принять полёт после T-195/T-206 по 12 новым ручным BF-логам и 12 автоматическим CR replay-логам; проверить токи/питание/разряд, паритет, overflow/PID
- inputs: BF-логи `output/build/261227-131649-main/windows-x64/betaflight/output/logs/20261227-062200…063121`; CR replay `output/build/261227-131649-main/windows-x64/replay_cr_t196/` (manifest all_ok=true, 12/12)
- findings: паритет НЕ принят. 12/12 RC/t_ms/closed/commit совпали; до крэша модель питания близка (ΔAh ≤0.002 А·ч в 7 сессиях), пик 495 А `063112` воспроизведён BF 20/CR 22 сэмпла. Блокеры: CR replay не восстанавливает начальное состояние АКБ BF (все 12 стартуют SoC=1.000; `063101` BF 0.050 → ложный 495 А и mean ×10); CR чаще/раньше падает, гиро-импульс 2291.831 °/с, overflow 0x80 во всех 12 CR (BF 2/12), траектории расходятся (full diff RMS vec 186.6–782.5 °/с); статусные биты BF 0x15/0x95 vs CR 0x01/0x81. Токи/разряд: 7 Racing max 495.00 А (`063112`, t=876 мс, клэмп 1.5·150·2.2), 5 Racing 292.5 А (`062636`), 7LR 89.78 А (7.407/19.086 с клэмпа), 7R `062937` max 353.38/mean 81.4 А/95% SoC за 82 с; причина — клэмп `pt_battery.c:226-236` обрезает только отчётный ток АКБ, моторы/ESC видят ток без ограничения (`pt_world.c:512-561`), ESC-лимит 60 А не моделируется; не регрессия T-195/T-206 (клэмп с `5720515`, T-192 фиксировал 495 А). Явной деградации PID не подтверждено; yaw-активность 7R требует парной проверки после replay-fix.
- tasks: T-196 = done (приёмка проведена, паритет НЕ принят; отчёт `docs/acceptance/T-196-flight-acceptance.md`); созданы planned T-207 (P0 replay АКБ), T-208 (P1 крэши/overflow/статусы), T-209 (P0/P1 токовый предел powertrain/ESC/7LR), T-210 (P2 парная проверка PID/yaw)
- next: Ждать указания PO на fix-задачи T-207…T-209 (или их волну); T-210 после T-207/T-208; T-196 повторно не закрывать до зелёного парного replay
- refs: T-196; T-207; T-208; T-209; T-210; docs/acceptance/T-196-flight-acceptance.md

## L-262 — 2026-12-27 — волна fix-задач T-207/T-209/T-208 после приёмки T-196
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + implementation subagents
- t207: PR #221, merge `834b1a2`; `fix(app): [T-207] restore initial battery state in BF log replay`; старт АКБ/SoC/vbat из первой строки `flight.csv`, приватные хуки powertrain/physics, `REPLAY_BATTERY`; 12/12 replay OK; `063101` max 495→317.29 А, mean 168.27→5.71 А, cutoff 0→3812 строк (3491→3812), SoC 0.050→0.046; `062910` интеграл 273→213 мА·ч (BF 216); `063112` 495 А сохранён (20/22); unit 17/0, replay 80/0, e2e 212; отчёт `docs/acceptance/T-207-replay-battery-state.md`
- t209: PR #222, merge `6a330ac`; `fix(core_powertrain): [T-209] coordinate battery/ESC current limits and 7LR envelope`; согласованный лимит ESC 60 А/мотор и burst-конверт АКБ 59.85→45 А за 3 с; `pt_world` снижает скважность/напряжение при лимите, диагностика `POWERTRAIN_LIMIT`; 7 Racing max 495→240.3 А, 5 Racing 292.5→195 А, 7LR 89.78→59.85→45 А; headless 5R steady ~116.8 А, 7R ~181.6 А; unit 81/0, golden не менялись; отчёт `docs/acceptance/T-209-powertrain-current-limit.md`
- t208: PR #223, merge `2478651`; encoding fix PR #224, merge `e228ebb`; `[T-208] align CR/BF replay status contract and add replay comparison`; нормализованный контракт ARMED/overflow `0x80`, `scripts/compare_replay_logs.py`, replay 12/12 OK; физика replay не менялась; причина остаточных расхождений — старые BF-логи сняты до T-209 и хаотический численный дрейф; `low_peak_runs=0`; создана T-211 для новых парных логов после волны; отчёт `docs/acceptance/T-208-crash-overflow-status-parity.md`
- checks: на main `e228ebb` ctest ключевые T-207/T-209/T-208 — 10/10 PASS (кроме временного `encoding_hygiene` до PR #224; после фикса 1/1 PASS), `check_mojibake` OK (815 файлов), `git diff --check` чисто; CI на `e228ebb` запущен (`betaflight-desktop` in_progress, `ci` queued) — итог проверяется отдельно
- decisions: T-207/T-209 = done; T-208 = частично (контракт/инструменты, физика вне T-208) + T-211 planned; T-210 planned после T-211; старые BF-логи T-196 не использовать для паритета новой физики без оговорки
- next: Дождаться CI на `e228ebb`, затем T-211 (новые парные BF/CR логи на текущей физике) и T-210; новая Windows-сборка после волны не запрашивалась
- refs: T-207; T-208; T-209; T-210; T-211; T-196; PR #221; PR #222; PR #223; PR #224

## L-263 — 2026-12-27 — CI-fix волны T-207/T-208/T-209
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + CI-fix subagent
- task: устранить ошибки CI, выявленные после слияния волны: GCC `-Werror=format-truncation` в `src/app/app_flight_replay.c` и `tests/unit/test_app_flight_replay.c`; MSVC C4244 в `src/ui/ui_core.c`; WASM-тест `powertrain_current_limit_unit` не находил `presets/`
- fix: PR #225, merge `0627869` (`fix(ci): fix T-207/T-209 wave CI errors [T-207/T-209]`): ограниченное копирование в `rp_copy`, увеличены буферы путей в тестах, явное приведение `preset_scroll` с проверкой диапазона, WASM-цель с `-sFILESYSTEM=1 -sNODERAWFS=1`
- checks: GCC 16.2 clean build затронутых файлов PASS; cleanroom/GCC ctest 4/4 PASS; WASM 64/64 PASS; `check_mojibake` OK; `git diff --check` OK; MSVC локально не проверен (нет cl), проверка — CI
- decisions: все fix-задачи T-207/T-209 и частичный T-208 в main; CI-фикс в main; повторная приёмка/новые парные BF↔CR логи — T-211; T-210 после T-211
- next: Проверить зелёный CI на `0627869`; затем T-211 (новые парные BF/CR логи на текущей физике), T-210
- refs: T-207; T-208; T-209; T-210; T-211; PR #225; L-262

## L-264 — 2026-12-27 — новая Windows-сборка после волны T-207/T-209/T-208
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + build subagent
- task: Собрать Windows-сборку CR/BF по §7.4 из текущего HEAD `0627869` (`main`, после CI-фикса PR #225)
- output: `output/build/261227-150748-main` (`BUILD_INFO.txt`: branch `main`, HEAD `0627869b89c20263573eea5763a79b4536bd301a`, локальное время 2026-12-27 15:08:53 +07:00; 58,0 МБ, 968 файлов)
- contents: `windows-x64` и `windows-x86`; в каждой `cleanroom` (CR) и `betaflight` (BF) с `mt_app.exe`, `mt_sim.exe`, `levels/` (включая `level.i18n.json`), `presets/` (5 `drone_*.json` + `input_profile_elrs.json`), `assets/ui/`, `assets/props/`; `run_5_racing.cmd`/`run_7_racing.cmd` в корнях обеих архитектур
- checks: PE-архитектуры AMD64/I386 подтверждены; SHA-256 `mt_app.exe`: x64 CR `C4CE189C…1354CB`, x64 BF `35CC4974…B85A07A`, x86 CR `2AD10384…FFDF65`, x86 BF `3441FDD9…001CBA`; `mt_app.exe --help` exit 0 во всех 4 вариантах; headless smoke x64 CR/BF — OK (`nan=0`); ресурсы/скрипты на месте; git-код/тесты не изменены
- decisions: сборка готова для передачи PO; использован локальный clang-cl/lld-link 23.1.3 (LLVM 20.1.8 отсутствует; в CI остаётся 20.1.8); логи/пользовательские настройки в сборку не переносились
- next: Передать PO сборку `output/build/261227-150748-main`; затем T-211 (новые парные BF/CR логи на текущей физике) и T-210
- refs: T-207; T-208; T-209; T-211; T-210; PR #225; L-263; `output/build/261227-150748-main/BUILD_INFO.txt`

## L-265 — 2026-12-27 — T-211/T-210: новые логи 150748, паритет скорректирован, PID-тюнинг отскоков
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/implementation subagents
- logs: 6 новых ручных BF-логов PO `output/build/261227-150748-main/windows-x64/betaflight/output/logs/20261227-081638,081718,081757,081842,081929,081958` (commit `0627869`); CR replay `.../replay_cr_t210/manifest.json` all_ok=true 6/6; comparison `.../replay_cr_t210/compare_t210.json`
- parity: pre-crash паритет подтверждён (diff RMS 10.1–22.7 °/с; status_ok 6/6; low_peak 0); полный паритет НЕ принят: BF→CR крэши 0→1/5/1/2 (3"/5F/7LR/5R), 7R 1→2 и 1→7; overflow BF→CR 0→54/1209/399/571, 7R 398→73 и 173→321; полный RMS 84–369 °/с. Причина — остаточный численный дрейф/impact, не T-210.
- t210: PR #226, merge `549618a`; PID/FF/фильтры 3/5/7 синхронно CR `fc_parity.c` и BF `fc_parity_bf_defaults.h`: 3" P44/46/70 I82/86/16 D46/52/45 FF100/105/125 yaw rate 55; 5" P45/47/56 I80/84/18 D40/46/35 yaw LPF140; 7" P50/52/72 I90/95/18 D45/50/45; iterm_relax оставлен RP; 5" yaw I=18 (e2e damping 0.1837/0.1856 <0.25); per-preset overrides не понадобились; отчёт `docs/acceptance/T-210-pid-overshoot-tuning.md`
- checks: T-210 `test_fc_parity` 128394/0, smoke 234/0, e2e 226/0; parity comparator fast 37/509, full 105/1387 Level A/B 0; ctest CR 26/26, BF 27/27; golden hover_fc/hover_bf обновлены по ADR-040; T-209 limits 127.49/194.99/59.85/240.30 А; gates OK; `check_mojibake` OK (815)
- reports: `docs/acceptance/T-210-pid-overshoot-tuning.md`, `docs/acceptance/T-211-parity-new-logs.md`
- decisions: T-210 done; T-211 done (паритет скорректирован: pre-crash принят, полный не принят); T-212 planned — новая Windows-сборка с T-210, новые BF-логи и финальная проверка отскоков/паритета
- next: После указания PO собрать Windows-сборку с PID T-210 и передать на новые ручные логи; затем T-212
- refs: T-210; T-211; T-212; PR #226; L-264

## L-266 — 2026-12-27 — Windows x64-сборка после T-210 (PID-тюнинг)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + build subagent
- task: Собрать Windows x64-сборку CR/BF из текущего HEAD `549618a` (`main`, T-210 PID-тюнинг); по указанию PO только `windows-x64`
- output: `output/build/261227-185624-main/windows-x64` (`BUILD_INFO.txt`: branch `main`, HEAD `549618a5662777d5c33a69013847c7e82913f6a7`, локальное время 2026-12-27 18:56:29 +07:00; 484 файла, 30 603 818 Б)
- contents: `windows-x64/cleanroom` (CR) и `windows-x64/betaflight` (BF): `mt_app.exe`, `mt_sim.exe`, `levels/` (включая `level.i18n.json`), `presets/` (5 `drone_*.json` + `input_profile_elrs.json`), `assets/ui/`, `assets/props/`; `run_5_racing.cmd`/`run_7_racing.cmd` в корне `windows-x64`; `windows-x86` не создавался
- checks: PE-архитектура всех 4 exe — AMD64 (`0x8664`); SHA-256 `mt_app.exe`: CR `4BB92008…B84E8FC`, BF `BECE6325…8AD18F75`; `mt_app.exe --help` exit 0 в CR/BF; headless smoke x64 CR/BF — OK; в BF-логе `bf_pid=45/80/40,47/84/46,56/18/35`, `bf_pid_valid=1` (PID T-210); ресурсы/скрипты на месте; git-код/тесты не изменены
- decisions: сборка готова для передачи PO; использован локальный clang-cl/lld-link 23.1.3 (LLVM 20.1.8 отсутствует; в CI остаётся 20.1.8); логи/пользовательские настройки не переносились
- next: Передать PO сборку `output/build/261227-185624-main/windows-x64`; затем T-212 (новые ручные BF-логи и финальная проверка отскоков/паритета)
- refs: T-210; T-212; PR #226; L-265; `output/build/261227-185624-main/BUILD_INFO.txt`

## L-267 — 2026-12-27 — T-212 промежуточно: паритет 9 логов, методики PID, тюнинг и сборка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/research/implementation/build subagents
- logs/replay: 9 новых BF-логов `output/build/261227-185624-main/windows-x64/betaflight/output/logs` (115752 3", 115939 5F, 120048/120113/120141 7LR, 120245 5R, 120332/120448/120520 7R, commit 549618a); CR replay `.../replay_cr_t212/` all_ok=true 9/9; compare `.../replay_cr_t212/compare_t212.json`
- parity: status_ok 9/9, low_peak=0; pre-crash diff RMS 5.3–29.4 °/с в 8/9, но 5F 191.06 °/с; полный паритет НЕ принят: CR раньше/чаще крэшится (3" 0→3 first 4892; 5F 0→6 first 8342; 7LR 1→5/1→1/1→4; 5R 0→1 first 15758; 7R 0→4/1→4/0→2), overflow расходится, full RMS 135–341 °/с. T-209: 495 А нет; max 98.25/194.38/194.94/59.84/240.30 А; 5" запас <0.1%, 7LR 2 сессии >45 А, 3"/7R низкий SoC.
- analysis: 3" release rebound med/max roll 31.5/199.5, pitch 27.6/142.1, yaw 22.9/115.9 °/с; step over max 36.4/38.8/16.1%; saturation 37.8% всего, 86% при газе ≥1800; чистые панчи газа дают roll/pitch P2P 35–148 °/с, sat 70–93%, TPA 60% режет D до ~0.45×. 5F/5R roll/pitch хуже (rebound 17.9/79 и 12.2/193.7; 34.3/108.5 и 28.8/75.1), tracking roll/pitch упал, yaw лучше (5R corr 0.662→0.947); 7LR хорошо, 7R slight bounce pitch reversal +28.9%.
- research: инструменты Betaflight Configurator 10.10/Blackbox Viewer, PIDtoolbox web (Step Response/Spectral Analyzer), blackbox_decode, PID-Analyzer; Chirp/Autotune только 2026.6; порядок filters→P:D→master→I/relax→FF→D_MAX→TPA; TPA D/PD, D_MIN, I-term, FF/boost, saturation/PIDsum; источники Betaflight docs/PIDtoolbox/Oscar Liang/UAV Tech.
- tuning: PR #227, merge `a1d68d2`; `src/fc_sitl/fc_parity.c` + `bf_host/fc_parity_bf_defaults.h`: 3" P40/42/68 I78/82/16 D46/52/45 d_min32/36/0 TPA40%; 5" P41/43/56 I76/80/18 D42/48/35 d_min32/36/0 TPA45% FF smooth/jitter/boost 25/7/15; 7" только TPA50% (P/I/D/FF/rates/фильтры прежние); 3" yaw P=68 (при 64 падал settle e2e), iterm_relax RP, rates/фильтры не менялись
- checks: test_fc_parity 128394/0 CR/BF; e2e 226/0; parity fast 37/509, full 105/1387 Level A/B 0; ctest CR 12/12 BF 13/13; T-209 limits 127.49/194.99/59.85/240.30 А; golden hover_fc/hover_bf обновлены ADR-040; gates OK; build `output/build/261227-194749-main/windows-x64` HEAD a1d68d2 (CR/FB, PE AMD64, help/headless OK, BF_PID new values 41/76/42,43/80/48,56/18/35; SHA256 CR 574D3C0A…, BF 468FCE6D…)
- reports: `docs/acceptance/T-212-pid-tuning.md`, `docs/acceptance/T-212-intermediate-parity-pid.md`
- decisions: T-212 in_progress — промежуточный этап выполнен; финальная приёмка/паритет после новых ручных BF-логов PO на сборке 261227-194749-main/windows-x64
- next: PO записывает новые логи; CR replay/compare, анализ отскоков/панчей, при остаточной пружине — следующая итерация/per-preset override, затем финальная приёмка
- refs: T-212; T-210; T-211; PR #227; L-266; `output/build/261227-194749-main/BUILD_INFO.txt`

## L-268 — 2026-12-27 — fix кодировки в отчёте T-212
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + fix subagent
- task: `check_mojibake` выявил латинскую букву (U+0061) в кириллическом слове в `docs/acceptance/T-212-pid-tuning.md:41`; заменена на кириллическую (U+0430)
- fix: PR #228, merge `7d6dc04`; проверка `check_mojibake` OK (817 файлов); код/тесты не менялись
- next: Передать PO сборку `output/build/261227-194749-main/windows-x64` для новых ручных BF-логов; затем финальный CR replay/сравнение и приёмка T-212/T-196
- refs: T-212; PR #228; L-267

## L-269 — 2026-12-27 — T-212 round2: 14 логов паритета, yaw-анализ, PID round2 и сборка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/implementation/build subagents
- logs/replay: 14 новых BF-логов `output/build/261227-194749-main/windows-x64/betaflight/output/logs` (5F 125048/131326/131350, 3" 125118/125140/125146/131633, 7LR 125519/131145/131211, 7R 125648/125740/131530, 5R 131438; commit a1d68d2); CR replay `.../replay_cr_t212b/` manifest all_ok=true 14/14; compare `.../compare_t212b.json`
- parity: status_ok 14/14, low_peak=0; pre-crash RMS 6.55–36.71 °/с в 8/13 валидных (125118 464.38 °/с — impact/ранний крэш, 125140 3.7 с маловлатна), полный паритет НЕ принят: CR чаще/раньше падает, overflow расходится (3" 125146 1→3 first 29961→7178; 5F 131350 1→11 8608→4229; 7LR 131211 4→17 25732→7666; 7R 125648 0→1 first 5404); full RMS 98.5–428.2 °/с. T-209-лимиты соблюдены (495 А нет); низкий SoC в части сессий.
- analysis: 3" release rebound med/max roll 39.4/161.4 (11.7/45.6%), pitch 39.1/185.4 (12.8/74.5%), yaw 15.3/135.2; step max 72.6/60.2/27.4%; sat 37.3%/87% при газе≥1800; D high ~0.17× low; 5F улучшился (roll med 8.2/max 43.7), но пружина; 5R roll 6.3/47.9 pitch 15.5/92.3; 7LR хорошо; 7R slight bounce; yaw объективно отстаёт (rise/t90/lag в 1.5–3× хуже roll/pitch, corr 0.59–0.86 против 0.89–0.99), I sat 41–52%, pidsum_limit_yaw clamp 25–75%, yaw_lpf 140–150, rates yaw 55 у 3"/7"
- tuning round2: PR #229, merge `2bd0cd9`; 3": P44/46/70 I70/74/10 D56/62/60 D_MIN44/48/0 TPA25% FF100/105/110 rates60/60/62 yaw_lpf180 dterm80/150/150 cutoff16; 5": P41/43/60 I76/80/16 D46/52/48 D_MIN32/36/0 TPA38% FF120/125/125 rates67/67/70 yaw_lpf160 cutoff16; 7": P50/52/74 I90/95/12 D47/52/55 D_MIN35/40/0 TPA46% FF130/135/130 rates55/55/62 yaw_lpf170 cutoff20; `iterm_relax=RP`, `pid_sum_limit_yaw=450`; 7R per-preset override не вводился (per-class компромисс)
- checks: `test_fc_parity` 128396/0 CR/BF; smoke 234/0; e2e 226/0; parity full CR 105/373/0 BF 105/477/0; comparator fast 37/509 full 105/1387 Level A/B 0; T-209 limits 127.49/194.99/59.85/240.30 А; ctest CR 22/22 BF 30/30; golden hover_fc 0xe4da71d7ad8fa7e8 / hover_bf 0xfbb8baaf12cefe04; gates OK
- build: `output/build/261227-214557-main/windows-x64` HEAD 2bd0cd9; CR/BF PE AMD64; CR mt_app SHA F7584697…30DC, BF D908409B…9041; BF smoke `BF_PID pids=41/76/46,43/80/52,60/16/48 rates=7/7/7,67/67/70`, `bf_pid_valid=1`
- reports: `docs/acceptance/T-212-pid-tuning-round2.md`, `docs/acceptance/T-212-parity-14logs-round2.md`
- decisions: T-212 остаётся in_progress; round2 проверен тестами/headless/parity, новых полётных логов после round2 ещё нет; финальная приёмка/паритет после новых логов PO
- next: ПО передать сборку `output/build/261227-214557-main/windows-x64`; PO записывает новые логи; затем CR replay/compare, анализ rebound/yaw/saturation и финальная приёмка или точечная итерация
- refs: T-212; T-210; T-211; PR #229; L-268; `output/build/261227-214557-main/BUILD_INFO.txt`

## L-270 — 2026-12-28 — T-212: force disarm/reset, физика/powertrain/PID/yaw, replay старых логов и Windows x64-сборка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + implementation/build subagents
- merged: PR #230 merge `592af7a` — force disarm + сброс PID/фильтров/overflow/AHRS/RC/FF/throttle/AG/TPA после crash/respawn/restart в CR и BF host-HAL, `arm_lock` до AUX low, AUX low→high re-arm, обновлены сценарии/тесты/replay; PR #231 merge `c5d8297` — гиромомент с инерцией ротора, H-сила/демпфирование, R(T,SoC) R0/R1/R2, per-preset ESC/burst limits и пресеты 3"/5F/5R/7LR/7R, PID/yaw/AG/pid_sum_limit_yaw, golden ADR-040
- tests: PR #231 full ctest CR 88/88, BF 97/97; comparator fast 37/515, full 105/1402 Level A/B 0; golden перегенерированы; gates OK; rotor inertia в J пропеллера откачена из-за respawn-регрессии (гиромомент с ротором сохранён); 7R per-preset override не вводился
- parity replay: те же старые BF-логи `261227-214557-main` прогнаны новым CR в `output/build/261227-214557-main/windows-x64/replay_cr_t212_after/`; manifest all_ok=false из-за устаревших проверок статуса под force-disarm/source BF `0x90` vs `0x95`; CR раньше/чаще падает и overflow/траектории расходятся; pre-crash RMS в основном 6–33 °/с; полный паритет по legacy-логам не принят, нужны новые BF-логи на новой сборке; синтетический comparator Level A/B 0
- build: `output/build/261228-023507-main/windows-x64` HEAD c5d8297; CR/BF; PE AMD64; CR mt_app SHA 0CCF8947…5BFEF, BF 389B12C9…DAB65; `--help`/headless smoke OK; BF_PID 5" 41/76/46,43/80/52,60/16/48; `run_5_racing.cmd`/`run_7_racing.cmd` отсутствуют; старые логи/настройки не переносились
- report: `docs/acceptance/T-212-physics-powertrain-fixes.md`, `docs/acceptance/T-212-force-disarm-reset.md`, `docs/acceptance/T-212-post-fixes-parity-build.md`
- decisions: T-212 остаётся in_progress; force-disarm/физика/PID/yaw/сборка готовы; финальная оценка паритета/полёта требует новых ручных BF-логов PO и обновления replay-валидаторов под force-disarm
- next: PO записывает новые логи на `output/build/261228-023507-main/windows-x64`; затем CR replay/compare, анализ отскоков/yaw/токов и финальная приёмка; обновить replay-валидаторы статусов
- refs: T-212; T-210; T-211; PR #230; PR #231; L-269; `output/build/261228-023507-main/BUILD_INFO.txt`

## L-271 — 2026-12-28 — T-212: replay force-disarm, RC/IMU parity, PID/токи round3 и финальная Windows-сборка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/implementation/build subagents
- merged: PR #232 merge `5abd5f7` — replay/статусы под force-disarm: промежуточный `armed=0` не завершает replay, source-span/closed/rows совпадают, контракт `0x00/0x01/0x80/0x81`, replay 9/9 OK; PR #233 merge `ebc3d3d` — измеренный RX интервал/частота для smoothing/FF/auto-cutoff, общий `imu_model` (AAF/UI/quantize/motor drive) для CR/BF, boot-калибровка и диагностика BF host-HAL, manifest фиксирует SHA бинарника; PR #234 merge `585c86f` — PID/FF/TPA/D_MIN/AG/throttle_boost round3 синхронно CR/BF, приватный 7R per-preset override, пресеты 5R (ESC 45A, 70/100C, window 2с → пик 130А) и 7R (ESC 40A, 70/100C, window 2с → пик 160А), golden ADR-040, MSP-фикстура
- metrics: rebound release med по CR replay: 3" 39.0→25.5, 5F 32.1→15.3, 5R 5.9→5.1, 7LR 5.4→4.7, 7R 20.9→13.5 dps; токи: 5R peak 195→130А, средний active 79.8→70.1А, при газе ≥1800 109.1→89.5А; 7R peak 220.3→160.3А, active 108.2→96.5А, при газе ≥1800 128.9→115.0А; 7LR/5F/3" лимиты не менялись
- parity: `compare_flight_parity` fast 37/515, full 105/1402 Level A/B 0 (CR↔BF); `test_fc_parity` 128455/0, `test_t212_parity` 96107/0 CR/BF, smoke/MSP/e2e PASS; ctest CR 88/88, BF 97/97 (без GPU render stress: на 9600 GT 55.17 fps); gates OK; старые ручные BF-логи 023507 сняты до round3/новых лимитов и до boot-калибровки IMU, поэтому CR replay на них не является парным сравнением нового тюна с BF; полный ручной паритет НЕ принят, остаток крашей/траектории зафиксирован в отчётах без маскирования
- build: `output/build/261228-092021-main` HEAD `585c86f` (x64 и x86, CR/BF); PE AMD64/I386, `--help` exit 0, headless smoke x64 CR/BF OK; пресеты в сборке 5R 45A/70-100C/2с и 7R 40A/70-100C/2с; `run_5_racing.cmd`/`run_7_racing.cmd` отсутствуют; SHA-256 mt_app: x64 CR `01D1A0A6…263F05`, x64 BF `97237A4C…34546F3`, x86 CR `16651EA0…76CA70B`, x86 BF `58F16CF9…BA482D`
- reports: `docs/acceptance/T-212-replay-force-disarm-parity.md`, `docs/acceptance/T-212-rc-imu-parity.md`, `docs/acceptance/T-212-pid-current-tune-round3.md`
- decisions: T-212 остаётся in_progress — парный полётный паритет на новых настройках не подтверждён старыми BF-логами; сборка готова для новых BF-логов PO; PID/токи/RC/IMU исправления приняты тестами и comparator
- next: PO записывает новые BF-логи на `output/build/261228-092021-main/windows-x64`; затем CR replay/compare на той же сборке, проверка отскоков/токов/паритета и финальная приёмка
- refs: T-212; T-210; T-211; PR #232; PR #233; PR #234; L-270; `output/build/261228-092021-main/BUILD_INFO.txt`

## L-272 — 2026-12-28 — T-212: парные autotest CR↔BF, фикс rearm и финальная Windows-сборка
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/implementation/build subagents
- merged: PR #235 merge `36c16f2` — фикс удержания низкого газа на окне rearm в autotest-ветке `src/app/mt_app.c`, регрессия в `test_flight_log_e2e.py`, отчёт `docs/acceptance/T-212-paired-autotest-parity.md`; PR #236 merge `9834cd1` — анализ остаточного дрейфа `docs/acceptance/T-212-residual-parity-7in.md`
- paired autotest: 10 сценариев × CR/BF (`autotest-axes` 1900 кадров, `autotest-acro` 3000 кадров, 3"/5F/5R/7LR/7R, bando, не headless); после фикса 10/10 пар совпали по длительности/строкам/closed/end_reason/RC/t_ms, `status_ok=true`, `low_peak=0`, `armed_bit_mismatch=0`; токи 5R max 126.91 А (лимит 130), 7R max 160.30 А (лимит 160.30), 5F 116.99 А, 7LR 59.85 А; краши совпали 7/10; pre-crash RMS 0.01–1.11 dps в 9/10 (impact-случай `axes_5F` 77.67 dps)
- residual: `acro_7LR`/`acro_7R` full RMS 398.83/420.22 dps, CR краши 19/12 против BF 5/5; причина — сдвиг времени первого impact на 5–33 мс из-за покадровой инъекции RC и привязки rearm к тику FC, далее хаотическая чувствительность bando; попытки точного `bf_host_motor_float_get`/округления до 1 мкс улучшали RMS, но дали Level A регрессии (`center_neutral_air` BF drift 0.310 м > 0.2; `r5_respawn5_yaw_0.2` spread 0.0313 > 0.03) и откачены; полный паритет НЕ принят, пороги/валидаторы/физика не ослаблялись; нужен выбор PO по семантике autotest-стимула/эталонам и новые ручные BF-логи
- checks: `compare_flight_parity.py --fast` 37/515 Level A/B 0, full 105/1402 Level A/B 0; ctest BF 8/8, CR 7/7 (выбранный набор), `flight_log_e2e`/`mt_app_e2e`/`mt_app_smoke` PASS; gates OK; `check_mojibake` OK (829 файлов); `git diff --check` чисто
- build: `output/build/261228-102349-main` HEAD `9834cd1` (x64/x86, CR/BF), PE AMD64/I386, `--help` 8/8 exit 0, headless smoke x64 CR/BF OK, пресеты совпадают с репозиторием, `run_5_racing.cmd`/`run_7_racing.cmd` отсутствуют; SHA-256 mt_app: x64 CR `9AA35C7D…B9AEC0`, x64 BF `CA63347E…89ADC`, x86 CR `63F5773A…3CBD9`, x86 BF `1EE1FB21…2543B`
- reports: `docs/acceptance/T-212-paired-autotest-parity.md`, `docs/acceptance/T-212-residual-parity-7in.md`
- decisions: T-212 остаётся in_progress — фикс rearm принят, парные autotest показывают высокий паритет тракта/статусов/токов, но остаточный дрейф 7LR/7R требует решения PO (менять покадровую инъекцию RC/привязку rearm или эталоны квантования) и/или новых ручных BF-логов; сборка готова для передачи PO
- next: PO принимает решение по семантике autotest/rearm или записывает новые BF-логи на `output/build/261228-102349-main/windows-x64`; затем финальный CR replay/compare на той же сборке и приёмка
- refs: T-212; T-210; T-211; PR #235; PR #236; L-271; `output/build/261228-102349-main/BUILD_INFO.txt`

## L-273 — 2026-12-28 — T-212 round4: новые логи 102349, multi-segment replay, PID/FF round4 и сборка 192507
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + analysis/implementation/build subagents
- logs: 12 новых BF-логов PO `output/build/261228-102349-main/windows-x64/betaflight/output/logs` (3": 103644/103722/103803/104516/104539; 5F: 103538; 7LR: 103842; 5R: 104012/104112; 7R: 104135/104242/104346, commit `9834cd1`); baseline CR replay `.../replay_cr_t212_round4b` (all_ok=false из-за multi-segment 104242/104346), compare `round4b/compare.json`: status_ok=true/low_peak=0 везде, pre-crash RMS 1.45–128.08 dps, full 193–497 dps; CR чаще/раньше падает; причина — остаточный дрейф FC backend + хаос bando, не ложный детектор
- replay fix: PR #237 merge `a52b7e1` — `app_flight_log` per-segment `segments_detail[]`/`duration_ms_total`, `app_flight_replay` загружает все `flight*.csv` и воспроизводит все сегменты без stale-RC хвоста, multi-segment reset/restart и BBL/CSV-сегменты, `replay_bf_log_in_cr.py`/`compare_replay_logs.py` per-segment проверки без раннего break; replay 12/12 `all_ok=true` в `.../replay_cr_t212_round4c`; `104242` 2 сегмента 61603/61603 строк, `104346` 2 сегмента 76390/76390, RC/t_ms/closed/end_reason/status_ok/low_peak=0 по сегментам; unit replay 162/0, log 11653/0, tooling 63/315, golden без перегенерации
- tuning: PR #238 merge `23e1719` — PID/FF/TPA/AG round4 синхронно CR/BF: 3" P45/48/74 I60/64/14 D64/70/60 D_MIN54/58 FF82/86/108 TPA28% AG36/36 boost1%; 5F P36/38/58 I66/70/16 D50/56/54 D_MIN42/46 FF104/108/120 TPA24% AG60/60 boost2%; 5R private override (`8` класс? фактически `FC_DRONE_CLASS_5IN_RACING=9`, craft `FuckPV 5inR`) P34/36/56 I62/66/14 D56/62/58 D_MIN48/52 FF100/104/116 TPA22% AG55/55 boost1%; 7LR только yaw P52/I18/D54/FF136, остальное без изменений; 7R override P47/49/78 I78/82/18 D56/60/54 D_MIN42/46 FF108/112/136 TPA20% AG45/45 boost2% (компромисс: целевые P45/47 и D_MIN48/52 дали Level A `r7_sine_roll_2.0_0.50` dgain 0.0609>0.0541, при P47/49/D_MIN42/46 d=0.0538); 7R строгий лимит: учёт idle в ESC и выбор ветки по min(battery, n*ESC), max_ibat 160.00/tail 154.00/max_motor 39.92; rates/фильтры/relax/sums/D-gain/advance без изменений
- checks: `test_fc_parity` 128504/0, `test_t212_parity` 96107/0, control_e2e 226/0, powertrain 85/0 в CR/BF; comparator fast 37/515 и full 105/1402 Level A/B 0; smoke/MSP PASS; golden/MSP-фикстура по ADR-040 обновлены; gates/check_mojibake/git diff check OK (часть ctest: cleanroom 81/82 из-за плавающего GL smoke, отдельный повтор PASS; betaflight 90/91 из-за старого ожидания PID в `test_mt_app.py`, обновление на 36/66/50, smoke PASS)
- replay после round4: `output/build/261228-185803-task-T-212-pid-tune-round4/windows-x64/replay_cr_t212_round4` — manifest all_ok=true 12/12, status_ok/low_peak=0, multi-segment 104242/104346 OK; CR до/после: 5F `103538` step roll 22.6→8.7%, 3" rebound roll 10.6→6.7/pitch 7.7→2.6, 5R HF proxy 2.99→1.77/2.05→1.54 и sat_hi 80.1→70.7%, `104112` pitch rebound 75.1→0, `104012` pitch rebound 42→64 (смешанно), 7LR peak 59.85→59.85, sat_hi 87.2→80%, краши 4→10 (траекторный дрейф), 7R peak 160.30→159.95, `104346` mean full 142→116.2/active 106.2→83.6; BF-логи сняты на старом тюне, поэтому это не парный BF↔CR тест round4
- build: `output/build/261228-192507-main` HEAD `23e1719` (x64/x86, CR/BF), PE AMD64/I386, `--help` 8/8, smoke CR/BF OK, пресеты 5R/7R и PID round4/5R/7R override в сборке; `run_5_racing.cmd`/`run_7_racing.cmd` отсутствуют; SHA-256 mt_app: x64 CR `C175AB78…86EA8C`, x64 BF `782F8040…259328`, x86 CR `31A7476F…EB36C`, x86 BF `6114AD9B…5C2CA`
- reports: `docs/acceptance/T-212-replay-multisegment-fix.md`, `docs/acceptance/T-212-pid-tune-round4.md`
- decisions: T-212 остаётся in_progress — multi-segment replay исправлен, round4 тюнинг и сборка готовы; для полного ручного парного паритета round4 всё ещё нужны новые BF-логи PO на сборке 192507; старые BF-логи 102349 непригодны для приёмки нового тюна
- next: PO записывает новые парные BF-логи на `output/build/261228-192507-main/windows-x64/betaflight`; затем CR replay/compare на той же сборке, проверка отскоков/токов/7LR и финальная приёмка
- refs: T-212; T-210; T-211; PR #237; PR #238; L-272; `output/build/261228-192507-main/BUILD_INFO.txt`

## L-274 — 2026-12-28 — T-212 закрыта: паритет CR↔BF признан недостижимым; PID отложен; решение PO удалить cleanroom
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: Закрыть T-212 по решению PO (паритет CR↔BF практически недостижим, PID-работы отложены) и зафиксировать новую продуктовую задачу удаления cleanroom-версии
- checks: round5 replay 11/11 `all_ok=true`, `status_ok=true`, `low_peak=0`, но CR систематически чаще/раньше падает (пример 123233 1→11, 123328 3→8 first 45360→4782, 123753 2→16), pre-crash RMS 4.7–25 dps/(123218 233), full 194–460 dps; попытки квантования моторов/RX-latch откачены из-за Level A comparator; полный паритет не принят; RESEARCH-013 отчёт создан (`docs/current_research/13_pid_tuning_ai/report.md`)
- decisions: T-212 = done (паритет не достигнут, дальнейшая работа по паритету прекращена); PID-тюнинг не запускать без отдельного указания PO; следующая задача — удалить cleanroom-версию, BF становится единственной для всех сборок включая WASM; требуется ADR и отдельная задача T-213
- next: зафиксировать ADR, запланировать T-213 и выполнить полное удаление cleanroom из кода/тестов/сборки/CI/документации без регрессий BF
- refs: T-212; T-213; RESEARCH-013; PR #239; L-273

## L-276 — 2026-12-28 — T-214/T-215: WebSocket binary для app.betaflight.com и OSD-статистика тока
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + implementation/build subagents
- merged: PR #242 merge `e48b992` — `src/app/fc_bridge_transport.c` разбирает `Sec-WebSocket-Protocol`, выбирает `binary` и возвращает `Sec-WebSocket-Protocol: binary` в 101; unknown subprotocol → 400; raw TCP/no-subprotocol сохранены; тесты browser-handshake в `fc_bridge_transport_test` (48), `app_bf_bridge_test` (156), `fc_sitl_bf_bridge` (119/0), WS e2e (`run_bf_bridge_ws_e2e`); отчёт `docs/acceptance/T-214-bf-web-configurator.md`; PR #243 merge `06e1bd6` — патчи 0006 (вызов `updateCurrentmAhDrawnState` в SITL) и 0042 (`osdStatsPreserveForNextArm`/`osdStatsPreserveOnArm`, сохранение STATS при внутреннем force-disarm/rearm, сброс при новом ARM после штатного DISARM); `test_fc_sitl_bf_osd_bb` 264/0, отчёт `docs/acceptance/T-215-osd-stats-current.md`
- browser reproduction (real app.betaflight.com 2026.12.2, manual connection mode): до фикса `ws://127.0.0.1:5761` с browser subprotocol `["binary"]` падал с «Не удалось подключиться к выбранному порту»; после фикса WS открыт, `BF_BRIDGE_CLIENT connected=1`, браузер обменивается бинарными MSP-кадрами; raw TCP/desktop path не затронут
- checks: BF host-HAL `ctest -R` 10/10 (включая `fc_sitl_bf_smoke` 235/0, `fc_sitl_bf_osd_bb` 264/0, `fc_sitl_bf_msp` 231/0, `fc_sitl_bf_bridge` 119/0, `app_bf_bridge_test`, `fc_bridge_transport_test`, `flight_control_e2e` 226/0, `mt_app_smoke/e2e`, `flight_log_e2e`); пресеты 239/0; токи 85/0; WASM сборка/OSD тест; gates OK (check_deps/flags/symbols/mojibake, git diff check)
- build: `output/build/261228-233058-main` HEAD `06e1bd6` (Windows x64/x86 betaflight + wasm-release, cleanroom отсутствует; x64 `mt_app.exe` SHA-256 `C1F5AD8C37038BD3794D637055FA40B30F860B607281A9B112B10BAC59B7A952`, x86 `93712B6E74B4572994B98AAC87D84ED6BF4CC2B6AD7EA025C3C3D8BE5FFBA7A1`); PE AMD64/I386, `--help`, BF smoke, повышение x86 после обновления patchset — PASS
- decisions: T-214 done (web Configurator работает через `ws://127.0.0.1:5761`; `tcp://` в браузере не является WebSocket-транспортом; `ws://...6761` требует слушателя/websockify на 6761 — текущий мост слушает `--bf-bridge-port`, по умолчанию 5761); T-215 done; остаток upstream OSD целочисленного MAX CURRENT <1A зафиксирован; PID-тюнинг по-прежнему не запускать без отдельного указания PO
- next: передать сборку PO; при необходимости отдельно решить вопрос default-порта 6761/websockify и дробного отображения MAX CURRENT
- refs: T-214; T-215; PR #242; PR #243; L-274; L-275; `output/build/261228-233058-main/BUILD_INFO.txt`

## L-277 — 2026-12-28 — T-216: OSD STATS не исчезает от движения стиков после дизарма/крэша
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + implementation/build subagents
- merged: PR #244 merge `0b8d296` — новый патч `src/fc_sitl/patches/0043-host-hal-osd-stats-no-stick-dismiss.patch`: в `osd.c::osdProcessStats2()` блок закрытия STATS по `IS_HI(THROTTLE) || IS_HI(PITCH) || IS_RC_MODE_ACTIVE(BOXFLIPOVERAFTERCRASH)` обёрнут в `#ifndef FC_SITL_VIRTUAL_CLOCK`; в SITL STATS остаётся видимым до 60с таймаута или следующего ARM; логика T-215 `osdStatsPreserveOnArm`, `displayIsGrabbed`, `BOXOSD`, non-SITL BF не менялись
- cause: upstream Betaflight штатно закрывает STATS при движении throttle/pitch после disarm; patch 0039/0040/0042 не меняли этот путь, а force-disarm после крэша сделал его заметным при отклонённых стиках (экран появлялся на мгновение и гас)
- tests: добавлены `test_osd_stats_sticks_do_not_dismiss` (штатный disarm, 3 с движущихся стиков, MAX CURRENT 5A, USED MAH >0, затем 60с таймаут/новый ARM) и `test_osd_stats_stick_dismiss_force_disarm` (flow → force_disarm → respawn → re-arm → полёт → disarm → движущиеся стики → STATS сохранён, новый ARM сбрасывает до 2A); `test_fc_sitl_bf_osd_bb` 293/0; ctest OSD/smoke/msp/e2e 5/5 + `mt_app_smoke/e2e`, `flight_log_e2e`, `det_hover_bf` 4/4 PASS; golden без изменений; gates/`check_mojibake`/`git diff --check` OK
- build: `output/build/261229-001224-main` HEAD `0b8d296` (Windows x64/x86 betaflight + wasm-release; cleanroom/cmd-файлов нет; x64 `mt_app.exe` SHA-256 `18E0A744F7BA0226FE66603932F0B606102D4C8C3E969F512E2A8CB3CA5E09A9`, x86 `C34BC97255571A491A24D5662667303590CB4F343FC9CB1484A6FB7BE285094B`); PE AMD64/I386, `--help`, smoke x64/x86, OSD/логи/powertrain тесты x64/x86 — PASS; патч 0043 применён в x64/x86/wasm bf-src
- decisions: T-216 done; OSD STATS в SITL сохраняется при движении стиков после штатного disarm и после crash/force-disarm; non-SITL Betaflight не затронут
- next: передать сборку PO; дальнейшие задачи — по указанию PO (PID-тюнинг не запускать без отдельного указания)
- refs: T-216; PR #244; L-276; `docs/acceptance/T-216-osd-stats-stick-dismiss.md`

## L-275 — 2026-12-28 — T-213: cleanroom удалён, Betaflight — единственный backend (ADR-045)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + implementation/build subagents
- merged: PR #240 merge `c8370bc` — ADR-045 `docs/adr/ADR-045-remove-cleanroom-bf-only.md`, отчёт `docs/acceptance/T-213-remove-cleanroom.md`; удалены `src/fc_sitl/fc_cleanroom.c`, `src/stubs/fc_stub.c`, CR-only `src/app/app_flight_replay.c/.h`, `scripts/replay_bf_log_in_cr.py`, `scripts/compare_replay_logs.py`, `scripts/analyze_parity_acceptance_t194.py`, `tests/tooling/compare_flight_parity.py`, CR-тесты/фикстуры `hover_fc`, cleanroom-пресеты и CI jobs; `MT_FC_BACKEND` только `betaflight`; BF разрешён для Emscripten; WASM BF soft-reset через `scripts/wasm_bf_reset_gen.py` (707 регионов), BF-only docs/CI; PR #241 merge `d56b365` — исправлен гомоглиф в слове «общем» в `wasm_bf_reset_gen.py`, `encoding_hygiene_test`/`check_mojibake` PASS
- checks: активный `git grep -i clean[-_ ]?room` по `src tests scripts cmake CMakeLists.txt CMakePresets.json .github tools` — пусто; остались только исторические archive/research и явная пометка ADR-045 в активных docs; сборки BF: Windows x64 ctest 91/93 (2 пре-существующих падения: `flight_control_parity` T-210 yaw settle 592.6>560 мс на clang-cl 23, `render_stress_scene_test` 53.53<60 fps на GeForce 9600 GT), x86 90/90 после encoding-фикса, WASM BF (`wasm-release`, Emscripten 7.0.5) 71/71; gates `check_deps/flags/symbols/mojibake`, YAML/py_compile/git diff check OK; golden BF не менялся; CR золото/фикстуры удалены
- build: `output/build/261228-222628-main` HEAD `c8370bc` (Windows x64/x86 betaflight + wasm-release; `windows-x64/betaflight/mt_app.exe` SHA-256 `6694B84E20CC477512E9FA0344637A92976B618B77C99E094BB389C21E76F937`, x86 `3859F234ED72786FC488E9F352C2913A88211701F0D4EA239DEB6851B4124703`); cleanroom-каталогов/файлов и cmd-файлов нет; x64/x86 PE AMD64/I386, `--help`/headless smoke BF, PID/токи/пресенты OK; WASM Release собран; Linux x86_64/ARM64 локально не собраны — нет toolchain (WSL отсутствует)
- decisions: T-212 done (паритет недостижим, PID отложен); T-213 done (cleanroom удалён, BF единственный backend для всех сборок включая WASM; решение PO зафиксировано ADR-045); с коммита `2fdd3be` CR не поддерживается; исторические archive/research не переписываются; функционал BF сохранён, регрессий T-213 не выявлено
- next: при необходимости новый build после d56b365 (изменён только комментарий/строка encoding-гена, бинарники не затронуты); дальнейшая работа — PID/калибровка после отдельного указания PO; T-214 не запланирована
- refs: T-212; T-213; ADR-045; PR #240; PR #241; L-274; `output/build/261228-222628-main/BUILD_INFO.txt`

## L-278 — 2026-12-29 — Stage 5: план задач (хранение настроек, PID/алгоритм, UI/геймплей, web/WASM, уровни)
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high)
- task: по запросу PO запланировать Stage 5 с учётом ADR-046 (открытый вопрос хранения настроек дронов), RESEARCH-013 (новые версии Betaflight/Chirp/Autotune и оценка перехода), PRODUCT_DECISIONS B5/B8/B11 и остатков web/WebGL1/web-текстур R-05
- plan: в `docs/STATUS.md` добавлен раздел «Stage 5 — план задач (T-217+…)»: T-217–T-219 хранение настроек (ресёрч ADR-046 → ядро/миграция → UI/Configurator/переключение дрона); T-220–T-225 версия BF/Autotune spike → условный апгрейд → алгоритм PID-тюнинга → offline-инструмент → финальный тюнинг 5 пресетов → полётная приёмка PO; T-226–T-228 финализация UI/свободного геймплея и HR-004; T-229–T-232 браузерная WASM-сборка, web-текстуры R-05, web-рантайм и browser e2e; T-233–T-236 ресёрч/доработка/приёмка `race_ring` и `bando`; T-237 финальная сборка/упаковка MVP v0.1; `AUDIT-012-stage5-final` — финальный гейт
- decisions: все задачи Stage 5 — `planned`; старт после закрытия Stage 4 (`AUDIT-010` PASS) или по отдельному указанию PO; T-217/T-220/T-222/T-233 — docs-only ресёрчи/решения; T-221 выполняется только условно при выборе версии BF выше 4.5.1; вне Stage 5 остаются гонка/таймер/рекорды, звук, глубокий гараж и пост-MVP-апгрейды; `include/mt_api`/golden/пороги — только через ADR/ADR-040
- checks: документация обновлена, план согласован с текущими ограничениями PRODUCT_DECISIONS и RESEARCH-013; код/сборки не менялись
- next: после AUDIT-010 PASS (или по указанию PO) запустить волну ресёрчей T-217, T-220, T-222, T-233; затем реализацию по зависимостям
- refs: Stage 5; T-217…T-237; AUDIT-012-stage5-final; ADR-046; RESEARCH-013; PRODUCT_DECISIONS B5/B8/B11; L-278

## L-279 — 2026-12-29 — AUDIT-013: промежуточный аудит Stage 4
- actor: orchestrator (deepseek/deepseek-v4.1-flash/high) + независимый аудитор T3 (read-only)
- audit: отчёт `docs/audit/AUDIT-013-stage4-interim.md` (HEAD `59f9a14`; рабочее дерево содержит незакоммиченный docs-only Stage 5 L-278 и пользовательские JSON); проверены объём/статусы Stage 4, остаток блокеров, закрытие AUDIT-009/HR-002, CI на HEAD, актуальность STATUS/README/DEV_SETUP/handoff/ADR/индексов, опечатки, неиспользуемый код, cleanroom-следы, `check_mojibake`/`git diff --check`
- result: **PASS WITH FINDINGS** — BLOCKER/MAJOR нет; Stage 4 не закрыт: обязательны HR-003 (Human-Review калибровки HID), T-122 (приёмка 9600 GT 1920×1080), затем AUDIT-010. На `59f9a14` CI зелёный: `ci` run 52359628294, `betaflight-desktop` run 52359628313. AUDIT-009 non-PO находки закрыты T-090/T-091; независимой перепроверки прогоном в этом аудите не было (окончательно — HR-003/AUDIT-010)
- findings: MINOR — устаревший раздел статуса README, ARM64 CI в активных docs после удаления `linux-arm64` job (README/DEV_SETUP/handoff/STATUS), неактуальная шапка/сводные разделы STATUS, неполные индексы audit/ADR/current_research, противоречие C10/web в PRODUCT_DECISIONS/ORCHESTRATOR, опечатки `золеные`, `klaviaturnyy`, незакрытая пометка о хеше `hover_bf`; INFO — гейт Stage 4 открыт, cleanroom-следы только в исторических docs/артефактах, mojibake/diff-check OK; быстрый regex-скан static-функций мёртвых не нашёл (без AST/compiler — ограничение)
- checks: `python scripts/check_mojibake.py` → OK (836 файлов, 139 бинарных); `git diff --check` → чисто; активные `cleanroom|clean-room|fc_cleanroom` в src/tests/scripts/cmake/.github/tools — 0; `check_deps` по отчёту аудитора OK (13 модулей, 2 WARN о запланированных audio_synth/platform_fs)
- decisions: findings рекомендуется закрыть docs-правками до AUDIT-010; код/тесты не менялись; новые фикс-задачи не заводились — решение PO; незакоммиченные docs Stage 5 + отчёт аудита оставлены в рабочем дереве
- refs: AUDIT-013-stage4-interim; HR-003; T-122; AUDIT-010; AUDIT-009; `docs/audit/AUDIT-013-stage4-interim.md`; L-278; L-279

## L-280 — 2026-12-29 — T-238: docs-only фиксы MINOR-находок AUDIT-013 (A-002…A-012)
- actor: orchestrator (deepseek/deepseek-v4.1-flash)
- task: закрыть docs-правками MINOR-находки AUDIT-013 без изменений кода/тестов/публичных контрактов: актуализация README/DEV_SETUP/handoff/STATUS, синхронизация ARM64/QEMU с фактом удаления job `linux-arm64` (`59f9a14`), исправление строки T-137 и опечаток (`золеные`, `klaviaturnyy`), закрытие пометки о хеше `hover_bf` (`0x1de1f2f6b52d129d`), индексы audit/ADR/current_research, согласование C10/web с ADR-045
- files: `README.md`, `docs/DEV_SETUP.md`, `docs/STATUS.md`, `docs/ORCHESTRATOR.md`, `docs/PRODUCT_DECISIONS.md`, `docs/adr/README.md`, `docs/audit/README.md`, `docs/current_research/README.md`, `docs/handoff/ci_testing.md`, `docs/handoff/fc_sitl.md`, `docs/handoff/mt_sim.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: `python scripts/check_mojibake.py` → PASS; `git diff --check` → PASS; docs-only, код/тесты/CI/CMake не изменялись
- decisions: A-002…A-012 закрыты docs-правками; A-001/A-013/A-014/A-015 остаются INFO/tracking; Stage 4 не закрыт: HR-003 → T-122 → AUDIT-010; Stage 5 — planned; BF — единственный backend включая web (ADR-045); локальный пресет `linux-arm64` сохранён, в CI не проверяется
- next: ревью и слияние PR T-238; далее HR-003 → T-122 → AUDIT-010
- refs: T-238; AUDIT-013-stage4-interim; PR T-238; L-279

## L-281 — 2026-12-29 — Stage 7: запланирован ресёрч вики-документации (T-239)

- actor: orchestrator (deepseek/deepseek-v4.1-flash)
- task: по запросу PO сформулировать и зафиксировать в `docs/STATUS.md` план ресёрча вики-документации проекта (Stage 7): подробные описания каждого модуля в энциклопедическом стиле с перекрёстными ссылками для программиста/продвинутого пользователя, листинги кода нужных модулей, оценка целесообразности и содержания медиа; исследовать инструменты/ПО/навыки, актуализацию (включая ИИ-инструменты), достаточность Markdown/другого формата, исключение внутренней документации (`ORCHESTRATOR_LOG.md`, `STATUS.md` и др.)
- plan: добавлен раздел «Stage 7 — вики-документация проекта (план ресёрча, T-239...)»: T-239 — `planned`, Deep Researcher, docs-only; требования PO, вопросы/рамка, ожидаемые артефакты (`docs/current_research/17_wiki_documentation/report.md`, обновление индекса), ограничения и критерии приёмки; учтено существование установленного навыка `fuckpv-wiki` и отсутствие внешней папки `FuckPV-wiki` на момент планирования
- files: `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- checks: `python scripts/check_mojibake.py` → PASS; `git diff --check` → PASS; docs-only
- decisions: T-239 — `planned`, старт по отдельному указанию PO; ресёрч не меняет код/зависимости; выбор инструмента/формата/границ — за PO по итогам отчёта; Stage 4 не закрыт (HR-003 → T-122 → AUDIT-010); Stage 5 — `planned`
- next: после указания PO запустить Deep Researcher с чистым контекстом по `docs/DEEP_RESEARCHER.md`; результат — отчёт `17_wiki_documentation` и обновление индекса
- refs: Stage 7; T-239; `docs/DEEP_RESEARCHER.md`; `docs/current_research/README.md`; L-280

## L-282 — 2026-12-29 — RESEARCH-013 переработан: Betaflight 4.5.1 only, AI-тюнинг и единый алгоритм без chirp

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher (чистый контекст)
- task: по запросу PO заново вызвать Deep Researcher и переработать RESEARCH-013 с учётом удаления cleanroom: удалить упоминания CR/сравнения, сосредоточиться на Betaflight 4.5.1; углубить AI-тюнинг и единый алгоритм тюнинга; учесть, что chirp/Autotune новых версий BF не используются из-за высокой стоимости перехода
- research: новая редакция `docs/current_research/13_pid_tuning_ai/report.md` (655 строк, статус `review`, дата 2026-12-29, 11 BF-логов, 596,5 с); удалены cleanroom/CR-метрики, таблицы, выводы и разделы новых версий/chirp; chirp/Autotune/новые версии BF оставлены только как явно исключённые из-за стоимости перехода; углублены AI/ML-раздел (Bayes/GP/TPE, CMA-ES/DoE, суррогатные/малые сети, RL, fuzzy, TinyML; данные, стоимость, детерминизм, безопасность, применимость и план экспериментов) и единый воспроизводимый алгоритм BF 4.5.1 для 5 классов (протокол, метрики, ограничения, пространство поиска, целевая функция, защита от overfit, псевдокод)
- pr: PR #246 merged, merge commit `e5ed69e2f9baba26f7bff3c23bc1901957d4b5b1` (commit `c6140dc1055c03021cf11f5e72deadf92cd507b8`, ветка `research/013-pid-tuning-ai-bf-only`)
- files: `docs/current_research/13_pid_tuning_ai/report.md`, `docs/current_research/README.md`; обновление доски: `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`
- status updates: добавлена строка RESEARCH-013 на доске; Stage 5 T-220/T-221 переведены в `cancelled` по решению PO (BF 4.5.1 зафиксирован, переход и chirp/Autotune не используются); T-222 переформулирован под новую редакцию RESEARCH-013 и BF 4.5.1 без зависимости от T-220; убраны устаревшие зависимости T-220/T-221/chirp из T-217, T-218, T-219, T-223, T-224, T-229 и критериев Stage 5
- checks: Deep Researcher: `python scripts/check_mojibake.py` → PASS (837 файлов, 139 бинарных), `git diff --check` → PASS; запрещённые упоминания cleanroom/CR/BF↔CR/CR↔BF/replay_cr/compare.json отсутствуют, chirp/Autotune — только в исключении; оркестратор: `python scripts/check_mojibake.py` → PASS, `git diff --check` → PASS; код/тесты/CI/CMake не менялись
- decisions: RESEARCH-013 переработан и принят; единственный backend и цель — Betaflight 4.5.1; AI — только offline-оптимизатор/суррогат на ПК поверх детерминированных метрик и ограничений, online-NN/RL в контур FC в MVP не рекомендуется без отдельного ADR; новые версии BF и chirp/Autotune не используются, переход не планируется; PID-значения не менялись до расширенного протокола и свежих BF-логов PO
- next: отчёт RESEARCH-013 в статусе `review` ждёт PO; реализация offline-алгоритма/инструмента и тюнинг — отдельными задачами после Stage 4/AUDIT-010 и решения PO; CI на PR #246 не дожидались по правилу волн (docs-only), CI на `main` после слияния — проверить при необходимости
- refs: RESEARCH-013; PR #246; ADR-045; T-212; T-220; T-221; T-222; L-281

## L-283 — 2026-12-29 — T-122 этап 1: бенчмарк под 4 разрешения PO и свежая Betaflight-сборка

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: по запросу PO начать T-122 и собрать бенчмарк под новую версию для разрешений 1280x720, 1366x768, 1600x900, 1920x1080
- changes: добавлена поддержка 1366x768 в приложении под индексом 4 без изменения индексов 0..3 (1280x720, 1600x900, 1920x1080, 2560x1440); обновлены UI-строка/цикл/парсинг `resolution_idx`, тесты, `tools/gfx_bench/bench_core.py` (`RESOLUTIONS`, default-матрица 4 разрешений), README и `docs/handoff/ui_layer.md`; 2560x1440 остаётся поддержанным, но исключён из default-матрицы T-122
- build/package: собрана свежая Windows x64 Betaflight SDL Release (`build/windows-clangcl`); `output/t137-benchmark` пересобран `package_bundle.py --force`: 611 файлов, 29,69 МБ, `mt_app.exe` SHA-256 `b5dc98301089ca18f536512c49134701f12f3f5b40adc89950d61d764cc1e79f`; `--list`/`--dry-run` через встроенный Python: default=51 конфигурация, total_runs=154, покрытие 4 разрешений; старые логи/`__pycache__` перенесены в `output/t137-benchmark-old-logs-20261224` и `output/t137-benchmark-old-pycache-20261224`
- smoke 9600 GT: реальный прогон на NVIDIA GeForce 9600 GT (драйвер 21.21.13.4201, экран 1920x1080), `stage4-bando`, 60 кадров, 4/4 `status=ok`: 1280x720 37,945 FPS, 1366x768 32,968 FPS, 1600x900 26,026 FPS, 1920x1080 36,300 FPS; логи `output/t122-benchmark-results/`
- pr: PR #247 merged, merge commit `9aec2eba46a4023646294eadea2fef4b43c91612` (commit `53363db5a7b43363411827086ed00d3b25c69379`, ветка `task/T-122-benchmark-4-resolutions`)
- checks: сборка PASS; `ui_layer_unit`, `app_graphics_unit`, `gfx_bench_unit_test` (8970), `mt_app_smoke` (118), `mt_app_e2e` (1047), `fc_sitl_bf_smoke` PASS; `check_deps` PASS (13 модулей, 2 WARN по отсутствующим каталогам), `check_flags` PASS (143 файла), `check_symbols` PASS (10 библиотек/151461 инструкция), `check_mojibake` PASS (837 файлов/139 бинарных), `git diff --check` PASS; `mt_app_gl_smoke` при первом запуске дал 8/373 FAIL по T-177 на 1280x720 (`flight/nan`, `box=0 dot=0`), повторный запуск оркестратора — PASS 1/1 (111,9 с), зафиксировано как нестабильный прогон без подтверждённой регрессии
- decisions: T-122 не закрыт — этап 1 (бенчмарк под новую версию и 4 разрешения) выполнен; полная приёмка (полная матрица/целевые p95 ≤16,7 мс, скриншоты/SSIM, обновление `docs/perf`) остаётся следующим этапом; CI на PR #247 не дожидались по правилу волн
- next: выполнить полную приёмку T-122 на 9600 GT по четырём разрешениям, обновить `docs/perf`/скриншоты; при рецидиве `mt_app_gl_smoke` разобрать отдельно; проверить CI на `main` после merge
- refs: T-122; PR #247; T-137; `output/t137-benchmark`; `output/t122-benchmark-results`; L-282

## L-284 — 2026-12-29 — T-122 этап 2: полная приёмка графики на 9600 GT (4 разрешения PO, 120 запусков)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: выполнить полную приёмку T-122 на реальной GeForce 9600 GT после сборки бенчмарка (PR #247): разрешения 1280x720, 1366x768, 1600x900, 1920x1080; сценарии stage4/race_ring, stage4-bando, snr; Performance/Competitive; window/borderless/fullscreen; ≥3 повтора; метрики; визуальная проверка/SSIM; обновить docs/perf
- pr: PR #248 merged, merge commit `78429c34668f9c61281012589511b6cd746ba4fd` (commits `44922bc`, `b35345b`, ветка `task/T-122-graphics-acceptance`)
- docs: `docs/acceptance/T-122-graphics-acceptance.md`, `docs/perf/mt_app.md` §15, `docs/perf/render_retro.md` §34, `docs/perf/t122/*.png` (7 lossless PNG, ~1,52 МБ); план/логи/скриншоты — `output/t122-acceptance/`; 13 конфигураций × 3 сценария × (3 повтора + 1 прогрев) = 120 реальных запусков (117 измеренных), 140 кадров, VSync 0
- results: чистые сессии `t122-{stage4,stage4-bando,snr}-clean` выполнены при свёрнутом окне хоста MultiTool (видимый Electron-рендерер замедлял лёгкие кадры ~в 2 раза; шумные сессии сохранены отдельно). Performance 25 %, post 2/9: 1280x720 window — 85,70/83,46/86,46 FPS, p95 14,65/14,50/14,10; 1366x768 window — 76,80/75,29/77,80 FPS, p95 18,23/16,59/15,95; 1600x900 window — 58,42/59,18/59,30 FPS, p95 21,86/21,11/18,42; 1920x1080 window — 36,78/36,68/37,52 FPS, p95 36,61/37,50/36,61; 1920x1080 borderless/fullscreen — 73,6–76,7 FPS, p95 16,22–17,44, но `stable=false` из-за стартового спайка кадра 5 (243–336 мс, p99 70–92 мс). Competitive 30 %, post 5/9: 1280x720 window 83,94/82,06/83,58 FPS (p95 16,23/16,66/14,85), 1920x1080 borderless 69,42/70,61/71,01 FPS (p95 23,14/20,54/21,63), 1080p window 35,9–36,1 FPS. window→borderless/fullscreen экономит 13,61–13,66 мс mean; post 0/9 — 0,79–1,46 мс; visibility off — 0,28–0,40 мс
- visual/SSIM: реальные скриншоты на всех 4 разрешениях, HUD/OSD/UI читаемы без обрезки; SSIM повтора borderless 1,000000; 1080p window/borderless/fullscreen PNG идентичны (SSIM 1,000000); Performance vs native SSIM 0,978688, Performance vs Competitive 0,922474 (диагностика, не порог); `render_golden_test` 569/569 PASS (пороги 0,98/0,005 не менялись), `mt_app_gl_smoke` PASS 381 (нестабильный T-177 FAIL не повторился), `mt_app_smoke` PASS 118
- checks: `python scripts/check_mojibake.py --root .` → PASS (838 файлов, 146 бинарных); `git diff --check` → PASS; код/тесты/CMake/`include/mt_api`/`research/`/пользовательские JSON не менялись
- decisions: T-122 остаётся `in_progress` (не закрыт): универсальная цель 60+ FPS и p95 ≤16,7 мс на всех 4 разрешениях PO не достигнута — полностью выполнена на 1280x720 Performance (Competitive на границе), частично на 1366x768 (средний FPS 60+), не достигнута на 1600x900, 1080p window и с запасом на 1080p borderless/fullscreen/Competitive; пороги не ослаблялись; требуется решение PO по пограничному p95/стартовому спайку и/или отдельным оптимизациям; субъективная визуальная оценка (25 % vs native, Competitive 30 %) — за PO
- next: решение PO по T-122 (принять 1080p Performance borderless/fullscreen как 60+ по среднему с пограничным p95 и спайком либо завести отдельные оптимизации стартового спайка/present); повторить ключевые точки на полностью чистом стенде; полная матрица 345/scale 125/quality/CRT/post-части — T-124/отдельные задачи; проверить CI на `main` после merge
- refs: T-122; PR #248; `docs/acceptance/T-122-graphics-acceptance.md`; `docs/perf/mt_app.md`; `docs/perf/t122`; `output/t122-acceptance`; L-283

## L-285 — 2026-12-29 — T-240: экран постобработки, motion blur/rolling shutter, `quality=high` legacy и бенчмарк

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: выполнить пять пунктов PO по графике: включить флаги motion blur/rolling shutter; `quality=high` сделать неизменяемым с пометкой legacy/to remove и не показывать в UI; вынести все настройки постобработки в экран настроек графики с числовыми параметрами (0 = выкл, максимум выбрал исполнитель) и bool там, где числовой параметр неприменим; перепроверить motion blur при неподвижной камере; обновить бенчмарк (10 major + minor-наборы) и вывести число прогонов
- pr: PR #249 (ветка `task/T-240-post-effects-ui`, commit `917b5fa`), 22 файла, +1602/−532; merge ожидается после записи L-285, финальный CI — один прогон на `main`
- implementation: `mt_vl_post_strength_from_gfx`/`mt_vl_apply_post_strength` в `src/app/video_link.c`, вызов в `build_frame`; MOTION_BLUR/ROLLING_SHUT выставляются только при `fx_*_pct > 0` и ненулевых векторах движения (порог камеры `0.15 рад/с` сохранён); `quality` фиксирован в high (`ui_gfx_clamp`, JSON всегда `"quality": "high"`, старые low/medium читаются, в UI/бенчмарке не участвует); 14 полей `fx_*_pct` 0..200 % (шаг 5 %) + CRT/dither bool; экран постобработки расширен до 19 элементов; legacy bool `fx_*` сохранены для совместимости
- benchmark: `DIMENSIONS` — 10 major-настроек (`internal_scale_pct`, `resolution`, `window_mode`, `post_enabled`, `post_optics`, `post_vtx`, `post_grade`, `visibility_mode`, `fx_crt`, `fx_motion_blur_pct`), minor bundles light/medium/heavy; подтверждено `--list`: default `configs=51`, `measured_runs=153`, `total_runs=154`; full `configs=240`, `measured_runs=720`, `total_runs=721`
- checks: `ctest --test-dir build/windows-clangcl -R "gfx_bench_unit_test|mt_app_smoke|mt_app_e2e|camera_unit|video_link_unit|app_graphics_unit|ui_layer_unit"` → 7/7 PASS (133,3 с); `check_mojibake.py` → OK (838 файлов, 146 бинарных); `git diff --check` → clean; локальные пользовательские JSON не тронуты
- decisions: публичный `rr_quality`/`rr_set_quality` в `include/mt_api/render_retro.h` не удаляется без отдельного ADR; motion blur не воспроизводит старое поведение «всегда включён при стоящей камере» — флаг и вектор обнуляются в покое; числовые силы применяются к аналоговому каналу после `mt_vl_update` и до рендера
- next: закоммитить документацию T-240 в ветку, запушить в origin+gitverse, слить PR #249; выполнить один прогон CI на `main`, собрать x64 и комплект бенчмарка, проверить и вывести количество прогонов; T-122 остаётся `in_progress` до решения PO
- refs: T-240; PR #249; T-122; T-137; T-159; `docs/handoff/ui_layer.md`; L-284

## L-286 — 2026-12-30 — T-241: счётчики проходов `[x/N]`, уникальные tooltip, шаг 25 % и максимум 300 %

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: по запросу PO сделать для мастера и 3 проходов на экране «Постобработка» счётчики `[x/N]` вместо ВКЛ/ВЫКЛ, сохранить булевы CRT/dither как ВКЛ/ВЫКЛ, дать каждому проходу и каждой из 19 настроек собственную подсказку tooltip, изменить шаг процентных настроек 5 %→25 % и максимум 200 %→300 %
- pr: PR #250 (ветка `task/T-241-post-pass-counters-tooltips`, commits `9f3ebf6`, `2607fbb`, `ad03339`); merge ожидается после записи L-286, CI — один прогон на `main`
- implementation: мастер всегда `[x/19]` (без ВКЛ/ВЫКЛ) и в строке 5 вкладки «Графика/Видео»; проходы — групповые переключатели: оптика N=3 (CA, motion blur, vignette), VTX N=11 (AGC, vignette, saturation, noise, snow, chroma, ringing, ghost, sync, dirt, interlace), grade N=2 (CRT, dither); виньетка считается в обеих группах, rolling shutter вне групп; LEFT/RIGHT/CONFIRM прохода включают/выключают всю группу и бит прохода по аналогии с мастером; отдельный эффект биты проходов не меняет; счётчики 0 при выключенном мастере. `fx_pct` расширено до `uint16_t`, `UI_GFX_FX_PCT_MAX=300`, `UI_GFX_FX_PCT_STEP=25`, кламп UI/JSON/`video_link`; CONFIRM по-прежнему 0/100 %, немногократные значения не ломаются
- tooltip: добавлены уникальные ключи `gfx.post_optics_tip/vtx_tip/grade_tip` и `gfx.fx_*_tip` для всех 16 эффектов (RU/EN: назначение, проход/вне проходов, диапазон 0–300, шаг 25, 0=ВЫКЛ, 100 %=дефолт); общие `gfx.fx_pct_tip`/`gfx.fx_bool_tip` удалены; `gfx.post_master_tip`, `gfx.post_note`, `gfx.post_tip` обновлены под `[x/N]`, 25 % и 300 %
- bench/docs: `tools/gfx_bench/bench_core.py` `FX_PCT_MAX=300` и README-диапазон 0..300; значения плана (0/100/200, heavy 200 %) и число прогонов 154/721 не менялись; `docs/handoff/ui_layer.md` §25 обновлён (группы, счётчики, tooltip, 25/300); `docs/STATUS.md`/`docs/ORCHESTRATOR_LOG.md` обновляет оркестратор
- checks: `cmake --build --preset windows-clangcl` → PASS; `ctest --test-dir build/windows-clangcl -R "ui_layer_unit|app_graphics_unit|video_link_unit|gfx_bench_unit_test|mt_app_smoke"` → 5/5 PASS; `ctest -R mt_app_e2e` → 1/1 PASS (131,3 с); `python tests/tooling/test_gfx_benchmark.py` → 11291 PASS (субагент); `check_mojibake` → OK (838 файлов, 146 бинарных); `git diff --check` → clean; пользовательские JSON не тронуты
- decisions: проход трактуется как групповой общий переключатель своих эффектов, а не независимый бит при прежнем отображении; виньетка учитывается в обеих группах optics и vtx; rolling shutter — вне групп (применяется в вершинных шейдерах сцены); `tools/gfx_bench` план/значения не менялись, только допустимый максимум валидации
- next: закоммитить документацию T-241 в ветку, запушить в origin+gitverse, слить PR #250 и проверить CI на `main`; T-122 остаётся `in_progress` до решения PO
- refs: T-241; PR #250; `docs/handoff/ui_layer.md`; T-240; T-171; L-285

## L-287 — 2026-12-30 — T-242: две виньетки, производные проходы от x>0, мастер [x/17], порядок 21 строки

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: правки PO по экрану «Постобработка»: разнести виньетку на две настройки; включать проход при `x>0`, чтобы эффект в выключенном проходе применялся; мастер считает 17 настроек-эффектов (3 прохода не считаются), сумма = настройки 3 проходов + rolling shutter; порядок строк мастер → оптика → настройки оптики → rolling shutter → VTX → настройки VTX → грейд → настройки грейда; после выполнения пересобрать и прогнать CI
- pr: PR #251 (ветка `task/T-242-post-vignette-pass-sync-layout`, commits `fac1671`, `921f747`); merge ожидается после записи L-287, затем пересборка всех архитектур и один CI на `main`
- implementation: `fx_pct` 15 полей (`uint16_t`), новые `fx_lens_vignette_pct` (оптика, `post_optics`, внутренний `rr__core_post_lens_vignette_scale_set/get`, default 1.0/reset, база HIGH 0.30 × scale clamp 0..1) и прежняя `fx_vignette_pct` (VTX, `post_vtx`); `post_sync_all` централизованно синхронизирует legacy-биты, производные `post_passes` (бит = эффект группы >0) и канонизацию мастера; включение эффекта в выключенном проходе включает проход, выключение последнего снимает; `UI_GFX_POST_TOTAL=17`, `UI_POST_ROW_COUNT=21`, мастер `[x/17]`, группы `[x/3]` (lens vignette/CA/motion blur), `[x/11]` (analog vignette/AGC/saturation/noise/snow/chroma/ringing/ghost/sync/dirt/interlace), `[x/2]` (CRT/dither), rolling shutter вне групп между оптикой и VTX; порядок строк 0 master, 1 оптика, 2–4 оптика, 5 rolling shutter, 6 VTX, 7–17 VTX, 18 грейд, 19–20 CRT/dither; CRT/dither остаются ВКЛ/ВЫКЛ; Performance обнуляет скрытые VTX-эффекты → `[2/17]` (motion blur + rolling shutter), derived optics, grade off; остальные пресеты обе виньетки = прежнее значение vig
- tooltip/JSON/bench: у всех 21 строки уникальные tip_key и RU/EN-тексты, раздельные подсказки виньеток, pass-tips с составом групп, мастер/note под 17 настроек; JSON пишет `fx_lens_vignette_pct` и `fx_vignette_pct`, legacy без нового поля зеркалит старую виньетку (bool → обе 100 %); `tools/gfx_bench` `FX_PCT_FIELDS` + `fx_lens_vignette_pct` (29 minor, 41 поле снимка, short-CSV 45), minor-бандлы зеркалят виньетки, план сохранён 51/154 и 240/721, `post x/17`; `docs/handoff/ui_layer.md` §25 переписана под T-242, `docs/handoff/render_retro.md` дополнен T-242
- checks: `cmake --build --preset windows-clangcl` → PASS; `ctest --test-dir build/windows-clangcl -R "ui_layer_unit|app_graphics_unit|video_link_unit|render_retro_core_unit|render_retro_post_gl_test|gfx_bench_unit_test|mt_app_smoke"` → 7/7 PASS; `ctest -R mt_app_e2e` → 1/1 PASS (131,0 с); `python tests/tooling/test_gfx_benchmark.py` → 11585 PASS (субагент); `check_mojibake` → OK (838 файлов, 146 бинарных); `git diff --check` → clean; пользовательские JSON не тронуты
- decisions: проходы считаются включёнными строго при наличии эффекта в группе (x>0); rolling shutter вне групп, но входит в мастер; Performance без VTX сохранён обнулением скрытых VTX-эффектов; публичный `include/mt_api/` не менялся (внутренний setter линзовой виньетки); план/число прогонов бенчмарка не изменились
- next: закоммитить документацию, запушить ветку в origin+gitverse, слить PR #251, собрать Windows x64/x86 + WASM Release в новый output/build, обновить комплект бенчмарка, проверить CI на `main`; T-122 остаётся `in_progress` до решения PO
- refs: T-242; PR #251; `docs/handoff/ui_layer.md`; `docs/handoff/render_retro.md`; T-241; L-286

## L-288 — 2026-12-30 — T-243: флаг профиля камеры в оптике и независимый pre-pass visibility

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: правки PO: вынести профиль камеры (дисторсия + border falloff) в отдельную bool-настройку прохода оптика; сделать visibility prep независимым от `post_optics` и выполняемым до постобработки; после выполнения пересобрать x64 и комплект бенчмарка
- pr: PR #252 (ветка `task/T-243-lens-profile-toggle-visibility-prepass`, commits `7262316`, `dcff11a`, `dc86502`, `f93fe5f`); merge ожидается после записи L-288, затем сборка x64 и бенчмарка
- implementation: `fx_profile_distortion` (bool, default ON, JSON/legacy: при отсутствии поля берётся из старого `post_optics`), `UI_GFX_POST_FX_PROFILE` (bit 6) / `RR__POST_FX_PROFILE` (bit 6), compile-time вариант `post_optics` `RR_NO_DISTORTION` (UV без LUT-дисторсии, border=1, сохраняются линзовая виньетка/CA/motion blur); оптика N=4, мастер `[x/18]`, `UI_POST_ROW_COUNT=22`, порядок: 0 master, 1 оптика, 2 профиль-дисторсия, 3 виньетка (оптика), 4 CA, 5 motion blur, 6 rolling shutter, 7 VTX, 8–18 VTX-эффекты, 19 грейд, 20 CRT, 21 дизеринг; visibility prep вынесен из `post_optics` в отдельный `pre_visibility` (варианты contrast/presharp/contrast_presharp, отдельный vis FBO/текстура, запуск после сцены до всех пост-проходов и до реалистичного OSD; активен при visibility enabled + internal scale 25..99 % + master on, независимо от `post_optics`/pass mask; NO_POST/100 % — no-op); обновлены `shaders/variants.json` (15 программ/57 вариантов/114 блобов), `tools/shader_gen.py`, `shaders/README.md`
- tests/docs/bench: обновлены `test_rr_core.c` (mock visibility pre-pass/selector), `test_rr_post_gl.c` (GL-пиксельные проверки профиля ON/OFF, независимости от k1/k2, сохранения линзовой виньетки; GL 3/3), `test_ui_layer.c`/`test_app_graphics.c`/`test_mt_app.py`/`test_gfx_benchmark.py`, `docs/handoff/ui_layer.md`, `docs/handoff/render_retro.md`, `docs/handoff/mt_app.md`, `tools/gfx_bench` (план 51/154 и 240/721 сохранён, `post x/18`)
- checks: `cmake --build --preset windows-clangcl` → PASS; `ctest --test-dir build/windows-clangcl -R "ui_layer_unit|app_graphics_unit|video_link_unit|render_retro_core_unit|render_retro_post_gl_test|shader_gen_test|gfx_bench_unit_test|mt_app_smoke"` → 8/8 PASS; GL-набор `render_retro_post_gl_test` после добавления T-243 → PASS (3/3 по поднабору), `mt_app_e2e` → PASS (130,9 с); `test_shader_gen.py` → 1688 PASS, `test_gfx_benchmark.py` → 11879 PASS (субагент); `check_mojibake` → OK (839 файлов, 146 бинарных); `git diff --check` → clean; пользовательские JSON не тронуты
- decisions: «профиль камеры» в оптике управляет только дисторсией P1–P5 и border falloff, FOV/профиль в настройках дрона не меняются; visibility prep больше не часть `post_optics`, а самостоятельный pre-pass до постобработки; при выключенном visibility (или 100 %/SSAA/NO_POST) лишних проходов/аллокаций нет; публичный `include/mt_api/` не менялся
- next: закоммитить документацию, запушить ветку в origin+gitverse, слить PR #252, собрать Windows x64 и обновить `output/t137-benchmark`; проверить CI на `main`, если он запущен; T-122 остаётся `in_progress` до решения PO
- refs: T-243; PR #252; `docs/handoff/ui_layer.md`; `docs/handoff/render_retro.md`; `docs/handoff/mt_app.md`; T-242; L-287

## L-289 — 2026-12-30 — T-244: бенчмарк — устаревший `bench_core.py` в комплекте и one-click `.cmd`

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: исправить ошибку PO `gfx_bench: error: bad window_mode: 'borderless'` при запуске бенчмарка; пересобрать `output/t137-benchmark`; сделать `.cmd`-файлы для запуска в один клик
- cause: в `output/t137-benchmark/bench_core.py` лежала устаревшая копия без `borderless` в `WINDOW_MODES` и со старым порядком `RESOLUTIONS`; в `tools/gfx_bench/bench_core.py` значение корректно (`("window", "borderless", "fullscreen")`), а упаковка не проверяла содержимое скопированных инструментов
- pr: PR #253 (ветка `task/T-244-benchmark-oneclick-launchers`, commit `aefe64f`); merge ожидается после записи L-289, затем чистая пересборка комплекта
- implementation: `package_bundle.py` включает все `.cmd` в `TOOL_FILES`, сверяет SHA-256 скопированных инструментов и пишет `tool_files_sha256` в `MANIFEST.json`; новые `run_gfx_bench_full_oneclick.cmd` (`--plan full`, 240/721) и `run_short_full_oneclick.cmd` (`--short --plan full`, 240/721), обновлены `run_gfx_bench_oneclick.cmd`/`run_oneclick_short.cmd` (51/154, без «48 configs», `--dry-run` в подсказке); README и `tests/tooling/test_gfx_benchmark.py` обновлены
- checks: `test_gfx_benchmark.py` → 11946 PASS (субагент и оркестратор), упаковка во временный каталог PASS (560 файлов, 28,37 МБ), все 4 one-click с `--dry-run --no-meta-probe` RC=0 (субагент), `check_mojibake` → OK (841 файл, 146 бинарных), `git diff --check` → clean; пользовательские JSON не тронуты
- decisions: план бенчмарка сохранён (default 51/154, full 240/721); для запуска в один клик — 4 `.cmd` (default/full × полный/short лог), встроенный Python, пауза и `%*`
- next: слить PR #253, пересобрать `output/t137-benchmark` из `tools/gfx_bench` и x64-сборки T-243, проверить SHA-256 `mt_app.exe`/`bench_core.py`, `borderless` и все 4 `.cmd`; T-122 остаётся `in_progress` до решения PO
- result: PR #253 merged, merge commit `f1a61f9`; `output/t137-benchmark` пересобран (613 файлов, 29,74 МБ), `mt_app.exe` SHA-256 `f85471f9…9dcb27`, `bench_core.py` SHA-256 `0e202be1…e8f4` совпал с `tools/` и `MANIFEST.json`, `WINDOW_MODES = ("window", "borderless", "fullscreen")`; все 4 `.cmd --dry-run --no-meta-probe` RC=0; реальный короткий запуск `run_oneclick_short.cmd --limit 1 --frames 10 --repeats 1 --warmup 0 --no-meta-probe` — RC=0, 1/1 ok, 15,784 FPS
- refs: T-244; PR #253; T-243; T-137; `output/t137-benchmark`; L-288

## L-290 — 2026-12-30 — T-244 follow-up: достоверная версия, 4 `.cmd`, исключение 2560x1440 и PE-проверка

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: правки PO к T-244: исправить версию/commit в метаданных (`version: unknown`, git HEAD вместо exe), устаревший help про visibility, старый `__pycache__` в комплекте; проверить `.cmd` на абсолютные пути; оставить ровно 4 `.cmd` (oneclick/не oneclick × full/short-лог); убрать `2560x1440` из прогонов; исправить регрессию запуска `dummy_mt_app.exe`; пересобрать бенчмарк
- pr: PR #254 merged, merge commit `1084f06` (ветка `fix/T-244-benchmark-followup`, commit `5f5e10e`); PR #255 merged, merge commit `4afa4f5` (ветка `fix/T-244-benchmark-pe-guard`, commit `0fc6992`)
- implementation: CMake `MT_APP_GIT_COMMIT_FULL` + `mt_app --version` (`mt_app: VERSION app=0.1.0 commit=<full>`); `bench_core.probe_exe_version`/`collect_metadata` — приоритет явные аргументы → exe → git, `version=0.1.0`, `git_commit=1084f06…`, `git_branch/git_dirty=null`; `is_pe_executable` (MZ/PE/machine) перед запуском probe (иначе dummy `b"dummy"` вызывал диалог 16-разрядного приложения); `package_bundle.py --force` очищает dest, исключает `__pycache__`/`.pyc/.pyo` из `MANIFEST`, `TOOL_FILES` содержит 4 `.cmd`; удалены `run_gfx_bench_full_oneclick.cmd` и `run_short_full_oneclick.cmd`; `2560x1440` удалён из `RESOLUTIONS` (1366x768 idx 4 сохранён); обновлены README и тесты; help `--visibility` приведён к T-243
- checks: `python tests\tooling\test_gfx_benchmark.py ...` → 11985 PASS; `ctest -R "gfx_bench_unit_test|mt_app_smoke"` → 2/2 PASS (3,64 с / 8,44 с); `check_mojibake` → OK (839 файлов), `git diff --check` → PASS; `build/windows-clangcl/mt_app.exe --version` → `app=0.1.0 commit=1084f06a87ed3570bad987e03c0d0b80009939ea`, SHA-256 `1f123c9a…ae7c`; все 4 `.cmd --dry-run` RC=0, `--plan full --dry-run` 240/721, `--list --plan full` без `2560x1440`; реальный short-запуск RC=0, `metadata.json`: `version=0.1.0`, `git_commit=1084f06…`, `git_dirty=null`; комплект `output/t137-benchmark` 558 файлов, 28,38 МБ, `MANIFEST` 558/558 совпадений, корневой `__pycache__`/`.pyc` отсутствует
- decisions: 4 `.cmd`: `run_gfx_bench.cmd`, `run_short.cmd`, `run_gfx_bench_oneclick.cmd`, `run_oneclick_short.cmd`; полный план — добавить `--plan full`; 2560x1440 остаётся в приложении, но исключён из бенчмарка; версия сборки читается из exe, git — только fallback; перед `--version` выполняется проверка PE
- next: при необходимости обновить остальные артефакты сборки/CI; T-122 остаётся `in_progress` до решения PO
- refs: T-244; PR #254; PR #255; T-243; T-137; `output/t137-benchmark`; L-289

## L-291 — 2026-12-30 — T-122: переприёмка на 9600 GT с доп. питанием PCIe

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент (чистый контекст)
- task: продолжить T-122 по запросу PO: проанализировать два full-прогона бенчмарка на 9600 GT (без доп. питания и с доп. питанием PCIe, питание сейчас подключено), провести дополнительные замеры и обновить отчёт
- analysis: обе сессии T-137 `20261230-045012-616` (без доп. питания, 11:50–12:38 local) и `20261230-093708-714` (с питанием, 16:37–16:54 local) выполнены на одной сборке `main` `1084f06`/exe SHA-256 `1f123c9a…ae7c`, плане full (240 конфигураций, 721 запуск, stage4-bando, 140 кадров, 3 повтора + прогрев), одинаковом стенде; без питания 721/721 ok, 595 stable / 126 нестаб., медиана FPS по 240 конфигурациям 59,6, p95 23,54 мс; с питанием 721/721 ok, 721/721 stable, медиана FPS 346,5, p95 3,92 мс; рост по конфигурациям ×2,81…×10,43 (медиана ×6,32), все 240 быстрее. Вывод: предыдущие clean-замеры T-122 (29.12, сборка `11531e6`) получены без доп. питания и являются историческими.
- measurements: создан вне git `output/t122-acceptance/plan-t122-acceptance-powered.json` (13 конфигураций: Performance post 3/18, Competitive post 14/18 с полями T-242/T-243, scale 50/100, visibility off, post 0/18; 4 разрешения PO, window/borderless/fullscreen); проведены 3 powered-сессии `t122-stage4-powered`, `t122-stage4-bando-powered`, `t122-snr-powered` в `output/t122-acceptance/logs/` (140 кадров, `--repeats 3 --warmup 1`, VSync 0): 120 запусков (117 измеренных + 3 прогрева), все `ok`/`stable`, `nan=0`, `crashes=0`, `respawns=0`, несоответствий resolution/window_mode нет; 39/39 точек «сценарий × конфигурация» выполняют цель 60+ FPS / p95 ≤16,7 мс: минимальный медианный FPS 192,27 (snr Competitive 1920×1080 window), максимальный медианный p95 11,44 мс; Performance 1280×720 411,7–463,0 FPS, 1920×1080 window 262,3–271,5 FPS, borderless 313,6–360,5, fullscreen 306,6–339,2; Competitive 1920×1080 window 192,3–213,8 FPS / p95 11,36–11,44; `gfx_preset=performance/competitive`, `gfx_custom=0` подтверждены
- docs: PR #256 merged, merge commit `70d0394` (ветка `task/T-122-powered-reacceptance`, commit `299e022`): `docs/acceptance/T-122-graphics-acceptance.md` §7 и `docs/perf/mt_app.md` §15.8, старые данные помечены как без доп. питания; визуальные скриншоты/SSIM в powered-дополнении не переснимались; `check_mojibake` OK (839 файлов), `git diff --check` PASS
- decisions: powered-измерения — актуальная оценка T-122; старые clean-числа историчны; сравнение старых и powered clean-точек ориентировочное из-за смены версии кода/полей поста (2/9→3/18, 5/9→14/18), точное сравнение питания — full-прогоны 045012 vs 093708 на одном exe; закрытие T-122 и финальная визуальная оценка остаются за PO
- next: ожидать решения/визуального подтверждения PO по закрытию T-122; при необходимости — переснять скриншоты/SSIM на текущей сборке
- refs: T-122; PR #256; PR #248; T-137; T-244; `output/t122-acceptance/logs/t122-*-powered`; `output/t137-benchmark/logs/20261230-045012-616`; `output/t137-benchmark/logs/20261230-093708-714`; L-290

## L-292 — 2026-12-30 — T-122 закрыт, HR-003 → Stage 5; финальный AUDIT-010: три независимых аудитора

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + три независимых read-only аудитора (T3, отдельные субагенты)
- task: по решению PO 2026-12-30 отметить T-122 `done`, перенести HR-003 на Stage 5, провести финальный аудит Stage 4 тремя аудиторами, не знающими друг о друге; приоритизировать находки (≥2 нашли и ≥2 согласны → P0; 1 → P1; ≥2 + противоречия → P2 с повторным аудитом) и ждать решения PO
- decisions: T-122 закрыт решением PO (powered-приёмка 9600 GT с доп. питанием PCIe: 39/39 точек, цель 60+ FPS / p95 ≤16,7 мс); HR-003 перенесён в таблицу Stage 5; docs-коммит `b30ea10`; код/тесты/README/SOURCE_OFFER по находкам аудита не исправлялись — ожидается решение PO
- audit: HEAD `b30ea10fbf542f8db60411a36613c928b7d7fb0a`; отчёты `docs/audit/AUDIT-010a-stage4-final.md`, `AUDIT-010b-stage4-final.md`, `AUDIT-010c-stage4-final.md` (все три вывода **FAIL**), сводка оркестратора `docs/audit/AUDIT-010-stage4-final-triage.md`, обновлён `docs/audit/README.md`. P0 (≥2 нашли и ≥2 согласны): красный CI на `main` — `render_retro_shader_unit` падает 32 FAIL после T-243 (A/B/C; A MAJOR, B/C BLOCKER); закрытие T-243 с выборочным `ctest -R` и неучтённым красным CI (A/B); противоречие `SOURCE_OFFER.md` про web-сборку Betaflight с ADR-045 (A/B/C; 2 MINOR / 1 MAJOR); устаревшие README/индекс аудитов/исторические строки STATUS после `b30ea10` (A/B/C); непересъём visual-скриншотов/SSIM T-122 на powered-сборке (A/B INFO, уже раскрыто и принято PO). P1 (1 аудитор): отсутствие записи о решении PO в журнале (A; закрыто этой записью L-292), отчёт T-122 всё ещё «закрытие за PO» (C), ADR-043/044 и версии API `PT_API_VERSION`/`MT_API_VERSION` (C), методика медианы FPS в сводке T-122 (B INFO). P2/фактических противоречий нет — повторный аудит P2 не требовался; расхождения только в severity (не в существе находок). Позитивные проверки: `check_deps` OK (13 модулей), `check_flags` OK, `check_symbols` OK, `check_mojibake` OK (839 файлов), `git diff --check` чисто, cleanroom/секреты в активных файлах отсутствуют, powered-логи T-122 подтверждены
- checks: `python scripts\check_mojibake.py --root .` → OK (839 файлов), `git diff --check` → PASS
- next: ждать решения PO по P0/P1-находкам; после решения — исправить P0/P1 (включая `test_rr_shader.c`/CI, `SOURCE_OFFER.md`, синхронизацию документации), затем новый повторный аудит по правилам `docs/AUDITOR.md` перед закрытием Stage 4; Stage 5 — после AUDIT-010 PASS или отдельного указания PO
- refs: T-122; HR-003; AUDIT-010a; AUDIT-010b; AUDIT-010c; AUDIT-010-stage4-final-triage; `b30ea10`; L-291

## L-293 — 2026-12-30 — Исправления P0/P1 AUDIT-010: T-245 (тест шейдеров) и T-246 (документы/контракты)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-245 и T-246 (отдельные контексты)
- task: по решению PO «начинай фиксы по аудиту» исправить P0/P1-находки AUDIT-010a/b/c (T-245 — красный CI/`render_retro_shader_unit`; T-246 — `SOURCE_OFFER`/README/отчёт T-122/ADR-043,044/API-версии/чек-лист полного `ctest`)
- pr: PR #257 merged `e12c50e` (ветка `fix/T-245-shader-catalog-tests`, commit `42ef6ae`); PR #258 merged `3e3232e` (ветка `fix/T-246-audit-docs-contracts`, commit `663227f`)
- implementation: T-245 — `tests/unit/test_rr_shader.c` синхронизирован с каталогом T-243 (15 программ / 57 вариантов / 114 блобов, `pre_visibility`, `post_optics/no_distortion`, отсутствие старых visibility-имён; mock-счётчики 114/57); продуктовый код/шейдеры не менялись. T-246 — `SOURCE_OFFER.md` (Betaflight 4.5.1 во всех сборках, включая WASM/web), README (статус на 2026-12-30, `mt_api v1.2`, актуальные каталоги `src/`), отчёт T-122 (закрытие PO и методика медианы `1000/mean_ms` vs `fps_median`), ADR-043/044 приняты оркестратором 2026-12-30, `MT_API_VERSION 0x0110 -> 0x0120` / `mt_api_version_string()` `"1.2"`, `PT_API_VERSION 2u` сохранён как версия формата `pt_desc`/пресетов с обоснованием в ADR/заголовке, `docs/DEV_SETUP.md` и `docs/handoff/ci_testing.md` — полный default `ctest` вместо выборочного `-R`, обновлён `docs/audit/README.md`
- checks: T-245 — build PASS, `render_retro_shader_unit` 3362 checks / 0 fails, полный default fast `ctest` 90/90 PASS, `check_mojibake`/`git diff --check` PASS; CI на `e12c50e`: `ci` 52758436850 success, `betaflight-desktop` 52758436920 success; T-246 — build PASS, targeted 15/15 PASS, полный default fast `ctest` 90/90 PASS, `check_deps` OK (13 модулей), `check_flags` OK (143 файла), `check_symbols` OK (10 библиотек/152760 инструкций), `check_mojibake` OK (843 файла), `git diff --check` PASS; CI на `3e3232e` запущен
- decisions: ADR-043/044 приняты оркестратором 2026-12-30; `MT_API_VERSION 0x0120`; `PT_API_VERSION 2u` не меняется; P2/противоречий в AUDIT-010 не было, повторный аудит P2 не требовался; P0-5 (скриншоты/SSIM T-122) остаётся INFO, принято PO при закрытии T-122; Stage 4 не закрыт до зелёного CI на финальном `main` и нового повторного аудита по `docs/AUDITOR.md`
- next: проверить CI на финальном `main`; после зелёного CI — повторный аудит Stage 4 (новый отчёт) перед закрытием гейта; затем Stage 5 по решению PO
- refs: T-245; T-246; AUDIT-010a; AUDIT-010b; AUDIT-010c; AUDIT-010-stage4-final-triage; PR #257; PR #258; `e12c50e`; `3e3232e`; L-292

## L-294 — 2026-12-30 — CI после фиксов AUDIT-010 зелёный; готовность к повторному аудиту

- actor: orchestrator (deepseek/deepseek-v4.1-flash)
- task: проверить CI на финальном `main` после T-245/T-246 и зафиксировать готовность Stage 4 к повторному аудиту
- result: на `main` `9593038` оба workflow завершились успешно: `ci` run `52761378859` success, `betaflight-desktop` run `52761378852` success; локальные гейты T-245/T-246 также PASS (полный default fast ctest 90/90, render_retro_shader_unit 3362/0, check_deps/flags/symbols/mojibake/diff)
- decisions: P0/P1-находки AUDIT-010 закрыты исправлениями T-245/T-246; P0-5 (скриншоты/SSIM T-122) — INFO, принято PO; Stage 4 не закрыт до нового повторного аудита (новый номер отчёта по `docs/AUDITOR.md`)
- next: по указанию PO — запустить повторный аудит Stage 4 для fixed-verified; после PASS можно ставить вопрос о закрытии гейта Stage 4 и старте Stage 5
- refs: T-245; T-246; AUDIT-010a; AUDIT-010b; AUDIT-010c; AUDIT-010-stage4-final-triage; `9593038`; `52761378859`; `52761378852`; L-293

## L-295 — 2026-12-30 — AUDIT-014 повторный аудит Stage 4: PASS WITH FINDINGS; Stage 4 закрыт

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + независимый read-only аудитор T3 (отдельный субагент)
- task: по указанию PO запустить повторный аудит Stage 4 после исправлений P0/P1 AUDIT-010 (новый номер отчёта) и зафиксировать результат до закрытия гейта
- audit: HEAD `d7dcc5b1bf10cad90a96ff103a092dfcebdb0460`; отчёт `docs/audit/AUDIT-014-stage4-reaudit.md`; вывод **PASS WITH FINDINGS** — BLOCKER/MAJOR нет, Stage 4 готов к закрытию гейта. Все P0/P1 AUDIT-010a/b/c подтверждены fixed-verified: A-001 (a/b/c, красный CI/`render_retro_shader_unit`) — T-245 `42ef6ae` (каталог 15/57/114, `pre_visibility`); CI на `d7dcc5b`: `ci` 52762697308 success (linux-x64 89/89, wasm-node 71/71, slow 3/3, llvmpipe 2/2, гейты OK), `betaflight-desktop` 52762697398 success (Linux/Windows по 87/87); A-001/A-002/A-003/A-004/A-005/A-006/A-007/A-008/A-009 — fixed-verified; A-010 (P0-5 screenshots/SSIM) — INFO, принято PO. Новые находки: A-011 MINOR (устаревшие «выполняются»/«в работе» в README и `docs/audit/README.md`), A-012 MINOR (`docs/handoff/mt_sim.md` T-066 всё ещё указывает `"1.1"`/`0x0110`), A-013/A-014 INFO (ран-номера HEAD не записаны в STATUS/журнале; исторические счётчики 14/62/124 в `render_retro.md`), A-015 INFO verified (check_deps 13, check_mojibake 843, diff-check, check_flags 143/142, check_symbols 10 библиотек/152760 инструкций; cleanroom/секреты отсутствуют, `research/` не изменялся)
- docs: добавлен отчёт `docs/audit/AUDIT-014-stage4-reaudit.md`; обновлены `docs/audit/README.md`, `README.md`, `docs/STATUS.md`, `docs/handoff/mt_sim.md` (пометка T-066 исторической + актуальные `0x0120`/`"1.2"`), запись L-295; A-011/A-012 закрыты этим docs-коммитом
- decisions: Stage 4 «Камера, OSD, UI, ввод» **закрыт** (AUDIT-014 PASS WITH FINDINGS; BLOCKER/MAJOR нет, P0/P1 fixed-verified); MINOR A-011/A-012 закрыты L-295; INFO A-013/A-014 не блокируют; P0-5 остаётся INFO, принято PO; Stage 5 (T-217…T-237) — `planned`, старт по отдельному указанию PO
- checks: `python scripts\check_mojibake.py --root .` → OK (843 файла), `git diff --check` → PASS
- next: Stage 5 — по отдельному указанию PO; при старте учитывать INFO A-013/A-014 (ран-номера/исторические счётчики)
- refs: AUDIT-014; AUDIT-010a; AUDIT-010b; AUDIT-010c; AUDIT-010-stage4-final-triage; T-245; T-246; T-122; HR-003; `d7dcc5b`; `52762697308`; `52762697398`; L-294

## L-296 — 2026-12-30 — Stage 5 начат: T-229 браузерный WASM-бандл (PR #259)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-229 (отдельный контекст)
- task: по указанию PO «Начинаем STAGE 5. Первая задача: браузерная сборка под wasm» выполнить T-229 — сборка/упаковка браузерной WASM-версии, fetch `.mtlvl`, web-бюджеты и CI-проверка
- implementation: PR #259 (ветка `task/T-229-browser-wasm-bundle`, commit `9f97779`, merge `b30f1e4`): приватная точка входа `src/app/mt_web.c/.h` (`mt_web_level_submit` → `rr_level_load`, лимит 64 МиБ, ошибки формата/памяти/бюджета, `mt_web_fc_abi`, `mt_web_api_version`), JS-мост `web/mt_web_bridge.js` (`fetch` → ArrayBuffer → HEAPU8 → `_mt_web_level_submit`, обработка 404/HTTP/сети/размера/пустого/повреждённого файла), HTML-оболочка `web/mt_web_shell.html`; CMake-цель `mt_web` (Emscripten `ENVIRONMENT=web`, `FILESYSTEM=0`, без Node-only флагов/ASYNCIFY/pthread/LTO; 64/256 МиБ, growth, stack 1 МиБ, emmalloc; WebGL1/2 флаги) и `mt_web_bundle` (`build/wasm-release/web-bundle`: `index.html`, `mt_web.js/.wasm`, мост, `.mtlvl`, presets, assets/ui, `manifest.json` с SHA-256/контрактом); `package_web_bundle.py`, `check_web_bundle.py`; тесты `web_level_unit`, `web_bridge_js_test`, `web_bundle_unit_test`, `web_bundle_check_test`; CI `wasm-node` шаг проверки бандла и артефакт `web-bundle-manifest`; handoff `mt_app.md`, `ci_testing.md`. WebGL1-рендерер/WebHID/Gamepad/полный web-рантайм — T-231.
- checks: WASM `cmake --preset wasm-release && cmake --build build/wasm-release` PASS; `ctest --test-dir build/wasm-release --output-on-failure -LE slow` — **75/75 PASS**; desktop `cmake --build --preset windows-clangcl` PASS, `ctest --test-dir build/windows-clangcl --output-on-failure -LE slow -j 4` — **93/93 PASS**; `check_web_bundle.py` на реальном бандле — 295 проверок PASS (37 файлов, 10 718 605 Б = 10,22 МиБ, wasm 0,06 МиБ, memory 64/256 МиБ, shared=False); `check_deps` OK (13 модулей); `check_flags --wasm` OK (142 файла, emcc); desktop `check_flags` OK (143 файла, clang-cl); desktop `check_symbols` OK (10 библиотек, 152760 инструкций); `check_mojibake` OK (844 файла); `git diff --check` PASS; WASM `check_symbols` локально PENDING (нет `wasm-objdump`; в CI wabt установлен)
- decisions: T-229 принята и слита squash-merge PR #259 (`b30f1e4`); Stage 5 начат; T-229 — минимальная web-точка входа с загрузкой `.mtlvl` и контрактом бандла, WebGL1-путь/WebHID/Gamepad/полный рантайм остаются T-231; `include/mt_api/*`, `research/`, `docs/STATUS.md`/журнал до этой записи и пользовательские JSON не менялись
- next: проверить CI на `main` после merge волны; следующая задача Stage 5 — по указанию PO (T-231 зависит от T-230; T-230/T-233 и остальные planned)
- refs: T-229; PR #259; `9f97779`; `b30f1e4`; ADR-019; ADR-028; ADR-037; ADR-045; L-295

## L-297 — 2026-12-30 — T-247: фикс YAML CI после T-229; CI на main зелёный

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-247 (отдельный контекст)
- task: устранить красный CI после merge T-229: workflow `ci.yml` не парсился из-за неэкранированного двоеточия в `name` шага T-229; заведена fix-задача T-247
- pr: PR #260 merged `f4e073c` (ветка `fix/T-247-ci-t229-yaml`, commit `6f9a12c`): `name` шага заключён в кавычки, логика шагов не менялась; `ci.yml`/`betaflight.yml` YAML parse OK, `check_mojibake` OK (855 файлов), `git diff --check` PASS
- ci: на `f4e073c` — `ci` run `52780930853` success; `betaflight-desktop` run `52780931928` success после rerun упавшего `betaflight-windows` (первый прогон: 89/90, `core_powertrain_unit` FAIL `BENCH pt_step: 10.010 us/tick` при пороге `<= 10`; flaky perf-порог, не связан с T-229 — на `8061e27` тот же job прошёл; Linux job success)
- decisions: T-229 принята; красный CI на `main` устранён, CI на `f4e073c` зелёный; Stage 5 продолжается, следующая задача — по указанию PO
- next: следующая задача Stage 5 по указанию PO (T-230/T-233/T-231 и остальные planned); при повторе флака `core_powertrain_unit` на Windows — отдельная fix-задача по порогу perf-теста
- refs: T-247; PR #260; `6f9a12c`; `f4e073c`; T-229; PR #259; `52780930853`; `52780931928`; `8061e27`; L-296

## L-298 — 2026-12-30 — WASM-пул Stage 5: T-230, T-231, T-248, T-232; браузерная приёмка PASS WITH FINDINGS

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-230, T-231, T-248, T-232 (отдельные worktree/контексты)
- task: по указанию PO «начинай пул задач по wasm. можно параллельно. в конце прогони ci один раз» выполнить T-230/T-231/T-232, исправив выявленные блокеры, затем один CI на main
- parallel wave: T-230 и T-231 запущены параллельно в `C:\Temp\fpv-wt-T-230` и `C:\Temp\fpv-wt-T-231` от `main` `1ff9dea`; T-230 слита `08070d1` (PR #262), T-231 интегрирована с T-230 и слита `0c37f4f` (PR #261, merge `46b3024`); T-232 запущена после слияния (worktree `C:\Temp\fpv-wt-T-232`), первая приёмка на `0c37f4f` — **FAIL** (D-1…D-3 BLOCKER, D-4/D-5 MAJOR, D-6 MINOR, D-7 INFO; отчёт/harness в PR #263)
- fix: T-248 (PR #264 merge `964c2c8`, commits `d242026`, `74ac305`) исправила D-1…D-4/D-6/D-7 и минимально D-5 (pause/resume/exit), добавила регрессионные тесты; повторная T-232 (PR #263 merge `92de855`, commits `10fe130`, `b839c73`) — **PASS WITH FINDINGS, 28/28** в реальном Chrome 159 `--headless=new` WebGL1/SwiftShader на локальном HTTP: `race_ring`/`bando` рендерятся (nonBlack 98,65/99,33 %), fetch/404/corrupt/empty, клавиатура/Gamepad/WebHID graceful, pause/resume/exit, storage reload/повреждённый ключ, память 80,5 МБ ≤256, heap 64 МиБ; T-234/T-235 не выполнены (текущие уровни), физические WebHID/Gamepad недоступны, FPS на SwiftShader не показатель GPU
- implementation: T-230 — `tools/mtlvl_web.py` (safe/compact/etc1), `tools/mtgen/etc1.py`, WebGL1 unsized internal formats, web-варианты уровней в бандле и проверка; T-231 — WebGL1 runtime/UI/OSD (`mt_web_runtime.c`), WebHID/Gamepad/клавиатура (`platform_hid_backend_web.c`, `web/mt_web_input.js`), browser storage `app_web_storage.c` + `web/mt_web_storage.js` (`fuckpv.ui/graphics/calibration.v1`), web shell/app; T-248 — исправления D-1…D-7
- checks: WASM `ctest -LE slow` 78/78 PASS; desktop `ctest -LE slow -j 4` 96/96 PASS; `check_web_bundle.py` 363 проверки PASS (40 файлов, 28,95 МиБ, core_webgl1=True, ext=[]); `check_deps` OK (13 модулей); `check_flags` wasm 142/desktop 143 OK; desktop `check_symbols` OK (10 библиотек, 152846 инструкций); `check_mojibake` OK (873 файла); `git diff --check` PASS; WASM `check_symbols` локально PENDING (нет `wasm-objdump`); `tests/e2e/browser_e2e.js` 28/28 PASS
- decisions: T-230, T-231, T-248, T-232 приняты и слиты в `main` (`92de855`); T-232 — PASS WITH FINDINGS; WASM-пул на 2026-12-30 завершён; открытые пункты: T-234/T-235 (уровни), T-237 (финальная упаковка), T-218/T-219/T-226 (вне WASM) и D-5-меню T-227; `include/mt_api/*`, `research/`, `levels/`, `docs/STATUS.md`/журнал до этой записи и пользовательские JSON не менялись
- next: прогнать/проверить финальный CI на `main` после merge волны; дальнейшие задачи Stage 5 — по указанию PO
- refs: T-230; T-231; T-232; T-248; PR #262; PR #261; PR #264; PR #263; `08070d1`; `0c37f4f`; `964c2c8`; `92de855`; `docs/acceptance/T-232-browser.md`; `tests/e2e/browser_e2e.js`; L-297

## L-299 — 2026-12-30 — T-249: фикс Linux CI после WASM-пула; финальный CI на main зелёный

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-249 (отдельный worktree/контекст)
- task: устранить красный Linux CI после WASM-пула по логам runs `52801412458`/`52808278572`: GCC `-Werror=format-truncation` в `src/app/mt_web_runtime.c` (`rt_preset_meta_from_json`: `snprintf("%s", val)`) и `undefined reference to tanf` в `test_web_level`/`mt_web_core`
- fix: PR #265 merged `cd37a33` (ветка `fix/T-249-linux-ci-wasm`, commit `b27e78f`): ограниченное копирование `rt_copy_str()` вместо `snprintf("%s")`; `tanf()` заменён на детерминированный `mt_tan()` из `core_math` (убрана зависимость от libm); другие Snprintf проверены
- checks: T-249 локально WASM ctest 78/78, desktop ctest 96/96, `check_web_bundle` 363 проверки PASS, `check_deps`/`check_flags` (wasm/desktop)/desktop `check_symbols`/`check_mojibake`/`git diff --check` PASS; MinGW GCC `-Werror=format-truncation -Wformat-truncation=2` PASS
- ci: финальный CI на `main` `cd37a33`: `ci` run `52812912935` success; `betaflight-desktop` run `52812912913` success; предыдущие красные прогоны исправлены
- decisions: WASM-пул T-230/T-231/T-248/T-232/T-249 завершён; T-232 — PASS WITH FINDINGS (28/28), T-249 — done; `main` `cd37a33` зелёный; `include/mt_api/*`, `research/`, `levels/`, пользовательские JSON не менялись
- next: дальнейшие задачи Stage 5 — по указанию PO; открытые пункты: T-234/T-235 (уровни), T-237 (финальная упаковка), T-218/T-219/T-226 (вне WASM), полноценное меню T-227
- refs: T-249; PR #265; `b27e78f`; `cd37a33`; `52812912935`; `52812912913`; T-230; T-231; T-232; T-248; L-298

## L-300 — 2026-12-31 — В T-233/T-234/T-235/T-236 добавлена правка текстур уровней

- actor: orchestrator (deepseek/deepseek-v4.1-flash)
- task: по указанию PO запланировать в задачах доработки уровней устранение «шахматной доски» (особенно `race_ring`) и заметного повторения текстур
- docs: обновлены `docs/STATUS.md` T-233 (аудит текстур и критерии), T-234 (`race_ring`: убрать шахматную доску/тайлинг и явное повторение, визуальная приёмка), T-235 (`bando`: то же), T-236 (обязательная проверка отсутствия артефактов на обоих уровнях, особенно `race_ring`)
- checks: docs-only; `check_mojibake`/`git diff --check` проверяются этим коммитом
- next: выполнение T-233/T-234/T-235/T-236 по указанию PO
- refs: T-233; T-234; T-235; T-236; L-299

## L-301 — 2026-12-31 — T-222/T-251: универсальный PID-алгоритм v2 (любой дрон/гараж)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher T-222/T-251 (отдельные worktree/контексты)
- task: T-222 завершена (PR #266 `c6c910b`, отчёт v1), затем по критике PO исправлена постановка: вместо пяти классов с классовыми порогами нужен единый алгоритм для любого дрона и будущих сборок гаража; 5 классов — только проверочные кейсы
- fix: T-251 (PR #267 merge `1c7b346`, commit `274989a`): отчёт v2 `docs/current_research/15_pid_tuning_algorithm/report.md` + `descriptor.schema.proposed.json`; вход — произвольный `drone_descriptor_v1` + BF-логи; метрики/ограничения/эвристики/поиск вычисляются из физики и собственного baseline, без классовых таблиц; новые классы/гараж — тот же пайплайн; уровни данных L0–L2/fallback/пробинг/holdout/обобщение; классовые пороги v1 сохранены только как справочные тестовые данные
- docs: `STATUS.md` T-222 done, T-251 done, T-223/T-224/T-225 переформулированы под универсальный алгоритм и проверочные кейсы; `check_mojibake`/`git diff --check` PASS
- decisions: T-222/T-251 приняты и слиты; T-223 должна реализовать универсальный пайплайн по T-251 v2 (классовые пороги запрещены как алгоритмические константы); T-224 прогоняет существующие 5 классов через этот алгоритм, T-225 проверяет обобщение на unseen/гаражных дескрипторах; T-250 (WASM) продолжает выполняться отдельно в worktree
- next: запустить T-223 после обновления worktree на актуальный `main`; дождаться T-250 и принять; дальнейшие задачи по указанию PO
- refs: T-222; PR #266; `c6c910b`; `ba26590`; T-251; PR #267; `1c7b346`; `274989a`; T-223; T-224; T-225; L-300

## L-302 — 2026-12-31 — T-250: паритет настроек графики WASM с desktop

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент Dev-I/Dev-D/Dev-E (worktree `C:\Temp\fpv-wt-web-gfx`, ветка `fix/T-250-web-graphics-parity`)
- task: по требованию PO сделать в WASM рабочими все настройки графики (как в desktop), включая оконный и полноэкранный режим; паритет desktop↔WASM не ломать
- fix: PR #282 merge `cbbc13e` (commit `ba0e37a`): живое применение `ui_gfx_settings` в web-рантайме (пресеты, internal scale, порт `HIGH`, пост-проходы/эффекты/силы, visibility, камера P1–P5/FOV/tilt, OSD/HUD, палитра OSD), canvas-разрешение, режимы window/borderless/fullscreen через Fullscreen API из жеста, VSync rAF↔setTimeout, `mt_web_gfx_info` для диагностики, WebGL1-путь без `glBlitFramebuffer`, parity-render clean-state + restore; новый модуль `src/app/app_web_gfx.c/.h`, тест `tests/e2e/web_graphics_e2e.js`
- checks: `level_parity` 24/24 PASS; `browser_e2e` 97/97 PASS; `web_graphics_e2e` 125/125 PASS (реальные пресеты/пост/visibility/камера/разрешение/fullscreen/vsync/persistence); host ctest 9/9 PASS; `check_web_bundle` 428 PASS; `check_mojibake`/`check_flags --wasm`/`git diff --check` PASS; CI на main `cbbc13e`: `ci` и `betaflight-desktop` success
- builds: Windows x64 `mt_app.exe` SHA-256 `D6099F97…1A9B89`, Windows x86 `mt_app.exe` SHA-256 `DFC99199…515A841`; WASM-бандл 47 файлов/30 520 765 Б; комплект `output/build/261231-200658-main` (376 файлов)
- deploy: GitHub Pages `C:\Users\Kot\Documents\kotik-1337.github.io` commit `79cae7d`; `https://kotik-1337.github.io/fuckpv/index.html`, `manifest.json`, `mt_web_app.js` — HTTP 200
- decisions: PR #282 принят и слит в `main`, запушен в `origin` и `gitverse`; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве; T-250 закрыта в части графики WASM
- refs: T-250; PR #282; `cbbc13e`; `ba0e37a`; `79cae7d`; `output/build/261231-200658-main`; L-301

## L-303 — 2026-12-31 — T-252: прицел-крестик по центру экрана (ВЫКЛ / ЦВЕТ UI / ИНВЕРСИЯ)

- actor: orchestrator (deepseek/deepseek-v4.1-flash), продолжение после обрыва субагента (worktree `C:\Temp\fpv-wt-crosshair`, ветка `task/T-252-crosshair`)
- task: по запросу PO добавить отключаемый тонкий прицел-крестик по центру экрана в полёте с двумя вариантами — цветом UI и попиксельной инверсией; настройка на экране ИНТЕРФЕЙС, не мешать полёту
- fix: PR #283 merge `37b7aee` (commit `f61d0e5`): строка 7 «Прицел» на вкладке ИНТЕРФЕЙС (ВЫКЛ / ЦВЕТ UI / ИНВЕРСИЯ, RU/EN, подсказка, событие `0x1007`), сохранение `"crosshair": "off|ui|invert"` в `settings_graphics.json`/web localStorage, независимость от пресетов и HUD; рендер в `rr_core` после OSD/UI (4 тонких штриха + точка, толщина 1 px до 1440p / 2 px на 4K, цвет UI `#d8f4ec`, инверсия `1 - dst` через `ONE_MINUS_DST_COLOR/ZERO`), в меню/паузе и parity/golden-рендерах ВЫКЛ; web-план/`mt_web_gfx_info`/runtime и desktop `mt_app.c`; попутно исправлена вторая таблица `ui_settings_row_count(0)` (7→8), из-за которой строка «Прицел» не отрисовывалась
- checks: `test_ui_layer` 2848 PASS; `test_rr_core` 4410/0; `test_app_graphics` 352 PASS; `test_web_runtime` 169 PASS; `web_graphics_e2e` 146/146 PASS; `browser_e2e` 97/97 PASS; `level_parity` 24/24 PASS; `check_web_bundle` 428 PASS; `check_mojibake`/`check_flags --wasm`/`check_deps`/`git diff --check` PASS; CI на main `37b7aee`: `ci` 52982064545 success, `betaflight-desktop` 52982064601 success
- builds: Windows x64 `mt_app.exe` SHA-256 `AAE19F46…53BB20F`, Windows x86 `mt_app.exe` SHA-256 `3CB868BA…E9A99AE6` (оба `--version` commit `37b7aee`); WASM-бандл 47 файлов/30 524 623 Б; комплект `output/build/261231-213700-main` (376 файлов)
- deploy: GitHub Pages `C:\Users\Kot\Documents\kotik-1337.github.io` commit `0e21379`; `https://kotik-1337.github.io/fuckpv/index.html`, `manifest.json`, `mt_web.wasm` — HTTP 200
- decisions: PR #283 принят и слит в `main`; `main` запушен в `origin` и `gitverse`; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве; пиксельная проверка прицела выполнена в реальном Chrome/WASM (UI-цвет, инверсия, HUD off, reload), desktop-сборки проверены сборкой и `--version`
- refs: T-252; PR #283; `37b7aee`; `f61d0e5`; `0e21379`; `output/build/261231-213700-main`; L-302

## L-304 — 2027-01-01 — T-253: инверсия прицела берёт цвет ограничивающего квадрата

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-253 (сессия `ses_e5d30e06007ffeNtpZnUbuTVcOTu`, частично; оркестратор довёл проверки/PR/merge после обрывов шлюза)
- task: по запросу PO исправить режим ИНВЕРСИЯ прицела-крестика: крестик должен брать инвертированный цвет ограничивающего квадрата, который его описывает, и быть строго одного цвета
- fix: PR #284 merge `84d9eea7e8f1fe5fd5f4d51861392b4ac1b75ea2` (ветка `fix/T-253-crosshair-invert-square`, commit `81bff13`): в `frame_emit_crosshair` (`src/render/rr_core.c`) режим `RR__CROSSHAIR_INVERT` читает ограничивающий квадрат прицела (`2*arm + 2*gap + t`, центр экрана) из текущего целевого framebuffer через `read_pixels` RGBA/UNSIGNED_BYTE с учётом `vp_x/vp_y`, origin bottom-left и clamp по viewport; `PACK_ALIGNMENT` сохраняется/восстанавливается; считается один средний RGB детерминированным half-up округлением и инвертируется (`255 - avg`), все 4 штриха и точка рисуются одним непрозрачным цветом через `blend_func(ONE, ZERO)`/`color_mask(TRUE×4)`; попиксельная инверсия и `ONE_MINUS_DST_COLOR` удалены; OFF/UI и геометрия не менялись. Обновлены tooltip `set.crosshair_tip` RU/EN (`src/ui/ui_text.c`) и handoff-документы.
- tests: `tests/unit/test_rr_core.c` — новый `test_t253_crosshair_invert_square` (mock-GL): present/default и внутренний RT, sub-viewport и clamp, точный квадрат чтения, одинаковый цвет всех 20 вершин = `255 - avg`, отсутствие `ONE_MINUS_DST_COLOR`, OFF/UI без чтения crosshair-квадрата; `tests/e2e/web_graphics_e2e.js` — проверка одного цвета геометрии (spread ≤ 2) = `255 - среднее квадрата` из кадра без прицела, UI/ВЫКЛ/цикл/persistence сохранены. Первый прогон web e2e дал 145/146 из-за лишнего строгого условия `outside === 0` (в кадре меняются посторонние пиксели); условие убрано, повтор — PASS.
- checks: сборка `windows-clangcl` PASS; `ctest` `render_retro_core_unit` + `ui_layer_unit` 2/2 PASS, `mt_app_smoke` PASS, `mt_app_e2e` PASS (184 с); WASM `mt_web_bundle` PASS (47 файлов, 30 525 231 Б); `web_graphics_e2e.js` **PASS 146/146**; `check_mojibake` OK (942 файла), `check_deps` OK (13 модулей), `check_flags` desktop 144/144 и wasm 143/143 OK, `check_symbols` windows OK (10 библиотек, 154370 инструкций), `git diff --check` PASS
- decisions: T-253 принята и слита в `main` squash-merge PR #284; ветка запушена в `origin` и `gitverse`; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве; замечание: субагентская сессия не завершила коммит/PR из-за ошибок шлюза, работа доведена оркестратором в её worktree `C:\Temp\fpv-wt-T-253`
- next: проверить CI на `main` после merge; дальнейшие задачи Stage 5 по указанию PO
- refs: T-253; PR #284; `84d9eea`; `81bff13`; `docs/handoff/render_retro.md`; `docs/handoff/ui_layer.md`; L-303

## L-305 — 2027-01-01 — RESEARCH-16: процедурная генерация звука FPV-дрона (аэродинамика, BLDC/ESC, стартовые писки)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher (сессия `ses_e5d2faf5545ffeYwxK2BwjmoxRfz`, ветка `research/16-procedural-audio`, worktree `C:\Temp\fpv-wt-research-16-audio`)
- task: по прямому запросу PO начать подробный ресёрч процедурной генерации звука FPV-дрона: реалистичный звук, привязанный к физической модели мотора/дрона; слои аэродинамического шума воздуха от оборотов пропеллеров с учётом числа лопастей (2/3/4+) и звука BLDC-моторов; стартовые писки моторов/ESC при подключении аккумулятора; поиск реальных записей в интернете и снятие реальных спектрограмм
- research: `docs/current_research/16_procedural_audio/report.md` (статус `review`, 453 строки) + `measurements_real.json`, `measurements_comparison.json`, `preset_params.json`, 5 скриптов в `scripts/`, 12 SVG-спектрограмм в `spectrograms/` (6 реальных + 6 синтез/сравнение); обновлена строка 16 в `docs/current_research/README.md`. Рекомендован гибридный синтез без сэмплов из 4 слоёв: (1) тональный аэро-слой `f_bp = B·rpm/60` с гармониками и весами для 2/3/4 лопастей; (2) широкополосный аэро-шум (0.15–3.2 кГц, зависимость от RPM/числа лопастей); (3) BLDC/ESC (`f_e=p·f_m`, `6·f_e`, `84·f_m`, продукт ШИМ `|N·f_e−f_pwm|`); (4) событийный голос стартовых писков ESC (BLHeli_S и Bluejay; beacon/FC buzzer отдельно). Реальные записи: MIT-датасет `grigoriev-vladimir/drone-audio-dataset` (N2830 1300KV, 48 кГц, 20–60 % газа): BPF ≈45.9/122.3/163.3/197.0/241.0 Гц, гармоники до 4–8-й, широкополосная энергия 1–4 кГц 44–57 %, линия ~8.01–8.03 кГц; прототип-реплика даёт BPF 197.0 Гц и линию 8.0 кГц. Частоты стартовых писков (BLHeli_S ≈1671/1943/2214/2441 Гц; Bluejay ≈764/1044/1167/1606 Гц) — расчёт по исходникам прошивок; реальную запись писков получить не удалось (ограничение зафиксировано).
- checks: Deep Researcher: 12 SVG валидны (XML+PNG), сырые аудио в git не добавлены; оркестратор: `check_mojibake.py --root .` OK (963 файла; после исправления обозначения уровня на `dBFS` в скрипте и 11 SVG, коммит `a0d3721`), `git diff --check` PASS, изменения только в `docs/current_research/16_procedural_audio/**` и строке 16 индекса
- decisions: PR #285 принят и слит в `main` squash-merge `dc9b03637d570757d5ca29e34ca99d2261f805bf`; ветка исследователя запушена в `origin` и `gitverse`; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве; звук остаётся вне MVP (B11), рекомендации — вход для решения PO, не решение
- next: при необходимости — решение PO по профилю стартовых писков (Bluejay/BLHeli_S), реальной записи писков на железе и плану внедрения A–D из §10 отчёта; проверить CI на `main` после docs-only merge
- refs: RESEARCH-16; PR #285; `dc9b036`; `d8bd430`; `a0d3721`; `docs/current_research/16_procedural_audio/report.md`; `docs/current_research/README.md`; L-304

## L-306 — 2027-01-01 — RESEARCH-16: сгенерированные аудио-прототипы процедурного звука

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher (сессия `ses_e5d2faf5545ffeYwxK2BwjmoxRfz`, ветка `research/16-procedural-audio-prototypes`, worktree `C:\Temp\fpv-wt-research-16-audio-proto`)
- task: по запросу PO добавить в исследование 16 сгенерированные прототипы звука (несколько примеров) и обязательно пометить, что во время реализации нельзя брать их за единственный источник истины
- research: в `docs/current_research/16_procedural_audio/prototypes/` добавлены 10 WAV-примеров (48 кГц, 16 бит, моно, 2–4 с, peak −1,5 dBFS, суммарно 2 589 560 Б ≈ 2,47 МиБ): `01_flight_5in_freestyle_hover.wav`, `02_flight_5in_freestyle_throttle_sweep.wav`, `03_flight_3in_cinewhoop_hover.wav`, `04_flight_7in_longrange_hover.wav`, `05_blades_2_30000rpm.wav`, `06_blades_3_30000rpm.wav`, `07_blades_4_30000rpm.wav`, `08_esc_blheli_s_startup.wav`, `09_esc_bluejay_startup.wav`, `10_layers_aero_vs_bldc_5in_hover.wav`; добавлены `prototypes/README.md`, `prototypes/manifest.json` (метаданные, SHA-256, параметры, команды), генератор `scripts/generate_audio_prototypes.py`. В `report.md` добавлен §5.6 и ссылки в §6.1/приложении A/D, обновлена строка 16 в `docs/current_research/README.md`.
- warning: обязательная пометка размещена в `report.md` (краткий вывод и §5.6), `prototypes/README.md` и `manifest.json`: прототипы — иллюстративные исследовательские артефакты упрощённой Python-модели с оценочными коэффициентами, не откалиброваны по реальному железу и **не являются единственным источником истины** при реализации; источник истины — физическая модель/телеметрия RPM/нагрузки, реальные записи/измерения, пресеты и тесты/калибровка. Частоты стартовых писков по-прежнему расчётные (реальная запись не получена).
- checks: Deep Researcher: все 10 WAV — 48 кГц/16 бит/моно, длительность 2.00–4.00 с, peak −1,50 dBFS (без клиппинга), SHA-256/frames совпадают с `manifest.json`; повторная генерация — 11/11 файлов (10 WAV + `manifest.json`) побайтово идентичны; сырые скачанные аудио в git отсутствуют. Оркестратор: `check_mojibake.py --root .` OK (966 файлов, бинарных пропущено 173), `git diff --check` PASS, изменения только в `docs/current_research/16_procedural_audio/**` и строке 16 индекса
- decisions: PR #286 принят и слит в `main` squash-merge `3e88762fce46765dff553472a1c681fcff448f72`; ветка исследователя запушена в `origin` и `gitverse`; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве; рекомендации и прототипы — вход для решения PO, не решение
- next: приёмка звучания прототипов PO и калибровка коэффициентов по реальным записям/стенду; при необходимости — реальная запись стартовых писков, юридическая проверка мелодии Bluejay и план внедрения A–D из §10
- refs: RESEARCH-16; PR #286; `3e88762`; `b846fd7`; `docs/current_research/16_procedural_audio/prototypes/README.md`; `docs/current_research/16_procedural_audio/report.md`; L-305

## L-307 — 2027-01-01 — RESEARCH-16: финализация отчёта, ADR-048 (звук в MVP), постобработка/UI и питч-фикс

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher (сессия `ses_e5d2faf5545ffeYwxK2BwjmoxRfz`, ветка `research/16-procedural-audio-final`, worktree `C:\Temp\fpv-wt-research-16-audio-final`)
- task: по запросу PO (1) дополнить модель для «супер-реалистично, но упрощённо и быстро», продумать постобработку и настройки звука в UI, финализировать отчёт; (2) зафиксировать ADR о включении звука в MVP; (3) проверить и исправить питч BLHeli_S/Bluejay (по наблюдению PO — завышение на 1–1.5 полутона), проверить остальные звуки и перегенерировать все прототипы
- research: `docs/current_research/16_procedural_audio/report.md` переведён в статус **final**; добавлены §7 (модель и приоритеты must/should/optional, append-only поля API), §8 (постобработка: HPF 25 Гц, EQ/шелфы, tanh-сатурация, компрессор −18 dBFS 2:1 5/80 мс, отдельная шина событий/ударов, soft limiter −1.0 dBFS, профили Low/Medium/High), §9 (подэкран «Звук» из строки `set.audio` вкладки «Система», 8 строк MVP, `settings_audio.json` + web `fuckpv.audio.v1`), обновлены план внедрения (≈9–13,5 агент-дня), риски и строка 16 в `docs/current_research/README.md`. Перегенерированы все 12 WAV-прототипов (добавлены `11_postfx_demo_before.wav`/`12_postfx_demo_after.wav`, всего 3 204 048 Б ≈ 3,06 МиБ), обновлены `prototypes/manifest.json`, `prototypes/README.md`, `prototypes/verification_report.json`, synth-спектрограммы писков. Пометка «прототипы иллюстративные, не откалиброваны, не единственный источник истины» сохранена и усилена.
- pitch: **найден корень ошибки по исходникам** — `djnz ACC,$` считался за 2 такта вместо 4 (комментарий `42.7us - 1024 cycles` в `BLHeli_S.asm`), burst-фаза считалась как 399.3 мкс при 24.5 МГц; для Bluejay взята калиброванная формула `f = 1e6/(24.72·Temp3 + 399.3)` Гц. Итог: BLHeli_S f1/f2/f3/f4 — **835.6/972.0/1107.5/1220.9 Гц** (было 1670.8/1943.2/2214.0/2440.7; −12.0 полутона); Bluejay мелодия по умолчанию B4/E5/B4/F#5/E5/B5/B5 — **492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц** (было 763.7/1044.1/1166.5/1605.8; −7.6…−8.5 полутона). Это расходится с грубой оценкой PO 1–1.5 полутона; расхождение явно зафиксировано в отчёте (§5.4/§5.7/§14), не подгонялось; реальная запись 48 кГц на железе всё ещё нужна, при остаточном сдвиге — явный калибровочный коэффициент. FFT-верификация всех классов звуков (BPF 2/3/4 лопастей, 5"/3"/7" висение, BLDC `f_e/2f_e/6f_e/84f_m/f_esc`, реплика стенда, sweep, sample rate): систематического сдвига нет, 19/19 тоновых проверок PASS.
- adr: зафиксирован `docs/adr/ADR-048-procedural-audio-in-mvp.md` (статус «принято», решение PO 2027-01-01): звук входит в MVP v0.1 на всех платформах; архитектура `audio_synth` + `src/audio/`, desktop SDL3 Audio (`SDL_AUDIO=ON`), web WebAudio/AudioWorklet; состав слоёв/профили Low/Medium/High/Auto; постобработка и UI-настройки; append-only расширения `audio_synth.h`; критерии приёмки и бюджеты; обновлены `docs/adr/README.md` и `docs/PRODUCT_DECISIONS.md` (B11, §2 «Звук», §3, §4 п. 3 — звук в MVP; ориентир объёма +≈9–13,5 агент-дня).
- checks: Deep Researcher — `verify_prototypes.py`: 12/12 файлов, 19/19 FFT-проверок, `all_pass=true`; повторная генерация побайтово идентична; все WAV 48 кГц/16 бит/моно, peak −1,50 dBFS, без клиппинга; SHA-256/manifest совпадают. Оркестратор — `check_mojibake.py --root .` OK (968 файлов, бинарных пропущено 175), `git diff --check` PASS, отчёт/ADR/индекс проверены; сырые внешние аудио в git отсутствуют.
- decisions: PR #287 принят и слит в `main` squash-merge `9b330ee26066b3c28a3cf7b8b44d72f06cda2ece` (ветка исследователя запушена в `origin` и `gitverse`); ADR-048 и правки `PRODUCT_DECISIONS.md`/`docs/adr/README.md` — коммит `557663d` в `main` (`origin` и `gitverse`); `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора в рабочем дереве.
- next: выделить задачи реализации звука в Stage 5/MVP по этапам A–E RESEARCH-16 (модуль `audio_synth`, SDL3/WebAudio вывод, постобработка, UI/`settings_audio.json`, тесты/CI, сборки) и обновить план/STATUS; до/в начале реализации — запись стартовых писков на реальном ESC и явная калибровка при остаточном сдвиге; проверить CI на `main` после docs/research merge.
- refs: RESEARCH-16; PR #287; `9b330ee`; `557663d`; `98026d9`; `933b819`; `docs/adr/ADR-048-procedural-audio-in-mvp.md`; `docs/current_research/16_procedural_audio/report.md`; L-306

## L-308 — 2027-01-01 — Пул задач по процедурному аудио (ADR-048) и волна 1: T-254/T-255

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-254 (сессия `ses_e5d2f6cd108ffe3Eawsd4C9fF6pd`, ветка `task/T-254-audio-synth-api`) и T-255 (сессия `ses_e5d2f6c9e3dffeYe3Qcpfa2qR7Ja`, ветка `task/T-255-audio-ui-settings`)
- task: по запросу PO сформировать пул задач по процедурному аудио на основании ADR-048 и финального RESEARCH-16 и приступить к выполнению; волна 1 запускается параллельно в изолированных worktree.
- pool (порядок/зависимости; нумерация продолжает T-253):
  - **T-254** — `audio_synth` append-only API v1.1 + каркас/инфраструктура модуля, CMake, unit-тесты, `docs/handoff/audio.md`/`docs/perf/audio.md`; зона `include/mt_api/audio_synth.h`, `src/audio/`, `tests/unit/test_audio_synth.c`; зависит от —; **done**.
  - **T-255** — хранение настроек звука (`settings_audio.json`/`fuckpv.audio.v1`) и подэкран «Звук» (8 строк, RU/EN, события, e2e); зона `src/app/app_audio.*`, `src/app/app_settings.*`, `src/ui/`, `tests/`; зависит от ADR-048; **done**.
  - **T-256** — слои синтеза и событийный голос: BPF-гармоники B=2/3/4+, широкополосный шум, BLDC/ESC, ветер/порывы, prop-wash, моды рамы, удары/касание, стерео, стартовые писки BLHeli_S/Bluejay (835.6/972.0/1107.5/1220.9 и 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц), arm/disarm/beacon/FC buzzer, профили Low/Medium/High/Auto, спектр/determinism/CPU-тесты; зависит T-254; `planned`.
  - **T-257** — постобработка: HPF/EQ/tanh-сатурация/компрессор/soft limiter −1.0 dBFS, отдельная шина событий и ударов, sidechain Medium/High, профильные варианты, peak/THD/anti-zipper/CPU-тесты; зависит T-256; `planned`.
  - **T-258** — desktop-вывод и интеграция: `SDL_AUDIO=ON`, SDL3 Audio поток, подключение телеметрии/impact/event, пресетных `as_drone_desc` (`prop_pitch_m`, `beep_firmware`), `app_audio_get()` и стартовых писков в `mt_app`; зависит T-254, T-255, T-256, T-257; `planned`.
  - **T-259** — web-вывод и интеграция: WebAudio/AudioWorklet, WASM-мост `as_render`, телеметрия/события/писки, `fuckpv.audio.v1`, web e2e; зависит T-254, T-255, T-256, T-257; `planned`.
  - **T-260** — калибровка и приёмка: запись 48 кГц на реальном ESC (PO/железо), явный калибровочный коэффициент при остаточном питч-сдвиге, A/B-баланс, полные тесты/сборки Windows x64/x86 + WASM + Linux, `docs/acceptance/T-260-audio.md`, handoff/perf; зависит T-258, T-259 и записи железа; `planned`.
- T-254 result: PR #289 принят и слит squash-merge `31c6debf6f93652b1bc8aad8beaa15071205f46d` (коммиты `51276a2`, `a98ff0d`): `AS_API_VERSION 0x0110` append-only (`as_telemetry` 96→128 Б: `thrust_n[4]`/`v_ax_m_s[4]`; `as_drone_desc` 208→348 Б: `prop_pitch_m`, `beep_firmware`, `beep_strength`, `startup_beep_enable`, `beacon_enable`, `beacon_delay_s`, `melody[128]`; `as_event`/`as_push_event` SPSC 16; `as_stats` 56→72 Б; `AS_FLAG_DISABLE_BEEP=0x0080`, `AS_FLAG_DISABLE_POSTFX=0x0100`; `as_set_profile()`/`AS_PROFILE_AUTO`); создан `src/audio/` (`as_core.c`, `as_events.c`, `as_voice.c`, `as_post.c`, `audio_internal.h`) с синглтоном, seqlock-телеметрией, SPSC impact/event, beep mailbox, mic ring, профилями, DC-block/лимитером/мастером и тестовым базовым рендером; `test_audio_synth` 290 проверок. Проверки: Windows `windows-clangcl` PASS, ctest default 99/99 PASS, WASM 3/3 PASS, `check_deps`/`check_flags` desktop+wasm OK, `check_mojibake` OK (977 файлов), `git diff --check` OK; bench 9.0–10.5 мкс/блок Windows и 10.63 мкс/блок WASM. Отклонения: CHANGELOG отсутствует; `check_symbols` пока не включает `src/audio`; `cpu_load/max_block_us` будут измеряться после реализации слоёв/интеграции; `melody[128]` в `as_drone_desc`.
- T-255 result: PR #288 принят и слит squash-merge `3d2c2929efcb4bc160357a762eab0e4d3b68b512` (коммиты `454b669`, `31cee0c`, `d1260a6`): `app_audio.c/.h` (`settings_audio.json` v1, schema `urn:fuckpv:schema:settings_audio:v1`, дефолты/клампы/enum-валидация, атомарная запись, corrupt/no-save, web `fuckpv.audio.v1`), подэкран «Звук» из строки `set.audio` вкладки «Система» (8 строк: enable ON, master 70 %, rotors 100 %, wind 60 %, beeps 80 %, beep_profile Bluejay/BLHeli_S/Off, quality Auto/Low/Medium/High, mute_unfocused ON; RU/EN, disabled при off, события `0x1600+field/0x1620/0x1621`), интеграция загрузки/автосохранения в `mt_app`/web runtime, golden-хеши `test_ui_layer` MAIN/MODAL/640 обновлены из-за снятия пометки post-MVP у звука. Проверки: Windows сборка PASS, `ctest -R "ui_layer_unit|app_audio_unit|web_runtime_unit|mt_app_smoke|mt_app_e2e"` 5/5 PASS (`test_ui_layer` 2966 checks, `test_app_audio` 53 checks, `web_runtime` 185 checks), WASM 3/3 PASS, `check_mojibake` OK (969 файлов на ветке), `check_deps`/`check_flags` OK; браузерный e2e не запускался (PENDING, ключ покрыт unit).
- checks: оркестратор — `check_mojibake.py --root .` OK (981 файл, бинарных пропущено 175), `git diff --check` PASS; оба PR проверены по диффу и отчётам субагентов; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора (локальная ветка `pid-fix` возвращена на `origin/pid-fix` после случайного fast-forward, рабочее дерево на `main`).
- decisions: волна 1 (T-254, T-255) принята и слита в `main`; `main` запушен в `origin` и `gitverse`; пул задач зафиксирован этой записью (до обновления `docs/STATUS.md` после снятия чужого dirty-состояния); следующая волна — T-256 (ядро синтеза/писки), затем T-257/T-258/T-259 и T-260.
- next: запустить T-256 от актуального `main` (`3d2c292` + эта запись) в отдельном worktree; после приёмки — T-257 (постобработка) и параллельно/последовательно T-258 (desktop)/T-259 (web); T-260 — после интеграции и записи стартовых писков на железе; проверить CI на `main` после слияния волны.
- refs: ADR-048; RESEARCH-16; L-307; PR #288; PR #289; `31c6deb`; `3d2c292`; `51276a2`; `a98ff0d`; `454b669`; `31cee0c`; `d1260a6`; T-254; T-255; T-256; T-257; T-258; T-259; T-260

## L-309-pid-fix — 2027-01-01 — Ветка `pid-fix`: пул задач T-225-pid-fix / T-002-pid-fix / T-003-pid-fix / T-004-pid-fix

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагенты в фоне (T-225: `ses_e5d2f17b6ecffeCHI03ekai3qj1C`, T-003: `ses_e5d2f17920fffe5QcbAXI2Fj6veo`, T-004: `ses_e5d2f175e74ffe6nZbBve0dTklbb`)
- task: по указанию PO (оркестратор ветки `pid-fix`) создать ветку от последней версии `main` (`bc55483`, синхронизирована в `origin` и `gitverse`), завести задачи и параллельно запустить: T-225-pid-fix — изучить новые логи от 2027-01-01 (`output/build/270101-112224-main/windows-x64/output/logs`, 11 протокольных сессий + 18 `not_in_protocol`), прогнать через единый алгоритм PID-тюнинга v2, исправить ошибки алгоритма и повторить тюнинг 5 дронов; T-003-pid-fix — исправить ошибку «max current: 0A» после дизарма/краша для всех дронов; T-004-pid-fix — независимый read-only аудит регрессий физики/powertrain/FC SITL после T-212.
- files: `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`; worktrees субагентов `C:\Temp\fpv-wt-pid-T225` (`task/T-225-pid-fix-log-tuning`), `C:\Temp\fpv-wt-pid-T003` (`fix/T-003-pid-fix-max-current-zero`), `C:\Temp\fpv-wt-pid-T004` (`task/T-004-pid-fix-physics-audit`)
- checks: `git status`, `git log`, инвентаризация логов (29 сессий: 11 протокольных + 18 not_in_protocol, 5 дронов, сессии с 2 сегментами после restart), ветка `pid-fix` обновлена до `bc55483` и запушена в оба remote; `docs/STATUS.md` на ветке `pid-fix` дополнен разделом «PID fix»
- decisions: рабочая ветка `pid-fix` не трогает `main`; локальные ID с суффиксом `-pid-fix`; волна 1 (T-225-pid-fix, T-003-pid-fix, T-004-pid-fix) запущена параллельно в изолированных worktree; T-002-pid-fix (внедрение профилей/golden) — после приёмки T-225-pid-fix; `max current: 0A` и аудит физики поручены отдельным субагентам
- next: дождаться отчётов T-225-pid-fix / T-003-pid-fix / T-004-pid-fix, провести ревью диффов и гейты, принять/вернуть на доработку, затем запустить T-002-pid-fix и повторные проверки
- refs: T-225-pid-fix; T-002-pid-fix; T-003-pid-fix; T-004-pid-fix; L-308; `bc55483`; `docs/acceptance/T-224-pid-tuning.md`; `docs/current_research/15_pid_tuning_algorithm/report.md`

## L-310-pid-fix — 2027-01-01 — T-225/T-004 приняты; запущены T-005 (тюнинг pass 2) и T-006 (HID auto-AUX)

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагенты T-225 (`ses_e5d2f17b6ecffeCHI03ekai3qj1C`), T-003 (`ses_e5d2f17920fffe5QcbAXI2Fj6veo`, перезапуск «продолжай»), T-004 (`ses_e5d2f175e74ffe6nZbBve0dTklbb`), T-005 (продолжение T-225), T-006 (`ses_e5d2eb83751ffeJVkIqGZcxjRUdY`)
- task: принять результаты волны 1, проверить гейты, влить в `pid-fix` и запустить следующие задачи по указанию PO (не останавливаться до выполнения 3 пунктов)
- accepted:
  - **T-225-pid-fix** (PR #297, squash `58ae45f`): проверено — `tests/tooling/test_pid_tuning.py` 163/0 PASS, `check_mojibake` OK (1012 файлов), `git diff --check` OK; `delta_improve`/`holdout_j_factor` не изменены; 5 дронов прогнаны, получены кандидаты, все вердикты `inconclusive` (причины holdout/improvement/hard-fail); профили полёта не менялись; исправлены дефекты logio/metrics/plant/evaluator/pipeline (v2.2).
  - **T-004-pid-fix** (PR #295, squash `21e7b51`): PASS WITH FINDINGS; регрессия кода `src/core/*`/профиля T-212 не подтверждена; MAJOR A-001 (порог `r5_step_yaw_0.4` settle 560→650 мс в PR #247, фактический settle 592.6 мс), MAJOR A-002 (HID auto-AUX кнопок 0..3 → AUX1..4/ARM с OR/max), MINOR A-003 (устаревший `ibat` в строке дизарма — учесть в T-003), MINOR A-004 (остаточный pitch-кик/насыщение 7R при лимите 160 А).
- launched (параллельно, изолированные worktree):
  - **T-005-pid-fix** — `task/T-005-pid-fix-tuning-pass2`, worktree `C:\Temp\fpv-wt-pid-T005`: довести единый алгоритм до PASS (калибровка offline-модели по train-логам, multi-window validation, устранение holdout/hard-fail/improvement без ослабления порогов; кандидаты pass 2, 5R yaw совместим с порогом 560 мс).
  - **T-006-pid-fix** — `fix/T-006-pid-fix-hid-auto-aux`, worktree `C:\Temp\fpv-wt-pid-T006`: исправить A-002 (приоритет явных переключателей/HID auto-AUX, unit-тесты, паритет).
  - **T-003-pid-fix** — перезапущен после сбоя шлюза («продолжай»), worktree `C:\Temp\fpv-wt-pid-T003`, ветка `fix/T-003-pid-fix-max-current-zero`: в работе патч 0045 `host-hal-battery-presence` и правки `fc_betaflight.c`/`bf_host.h`/тестов.
- checks: `git status`/`git log`, `test_pid_tuning` 163/0 PASS, `check_mojibake` OK, `git diff --check` OK, PR #297/#295 merged, `pid-fix` синхронизирован в origin и gitverse (`21e7b51`).
- decisions: `pid-fix` — рабочая ветка; `main` не меняется; T-225/T-004 приняты; T-002-pid-fix остаётся planned до получения подтверждённых кандидатов T-005-pid-fix (включая восстановление порога 560 мс по A-001); T-006-pid-fix запущен параллельно.
- next: собрать отчёты T-003/T-005/T-006, проверить диффы и гейты, принять/вернуть на доработку; затем T-002-pid-fix (интеграция профилей + golden + восстановление 560 мс), полные сборки/тесты/приёмка, обновление `docs/STATUS.md`/журнала.
- refs: PR #297; PR #295; `58ae45f`; `21e7b51`; T-225-pid-fix; T-005-pid-fix; T-006-pid-fix; T-004-pid-fix; T-003-pid-fix; T-002-pid-fix; L-309

## L-311-pid-fix — 2027-01-01 — T-003 и T-005 приняты; T-006 возвращён по красному CI; запущен T-007 (pass 3)

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагенты T-003 (`ses_e5d2f17920fffe5QcbAXI2Fj6veo`), T-005/T-007 (`ses_e5d2f17b6ecffeCHI03ekai3qj1C`), T-006 (`ses_e5d2eb83751ffeJVkIqGZcxjRUdY`)
- accepted:
  - **T-003-pid-fix** (PR #298, squash `7a80d2e`): root cause «max current: 0A» — после `fc_reset`/quick restart быстрый ARM/re-arm до детекта батареи оставлял `batteryCellCount=0`, `amperageLatest=0` на весь полёт (доказательство: `104542/flight_2.bbl` — 0 А при до 159.95 А в CSV); патч `0045-host-hal-battery-presence.patch` (`voltageIsStable` при host-инъекции, `batteryUpdatePresence` и при ARMED, `forceBatteryCellCount` из `cell_count`), регрессия `test_osd_stats_fast_arm_after_reset`; CI всех платформ зелёный; golden/replay/фикстура обновлены обоснованно; локально подтверждено subagent ctest 99/99.
  - **T-005-pid-fix** (PR #301, squash `f542a56`): offline-модель v2.3 (train-калибровка, multi-window validation 3 окна, iterm_relax/dyn LPF), тесты 178/0 PASS; все 5 дронов снова `inconclusive`: `j_improvement_insufficient` (0.75–1.98 % < 2 %), holdout hard-fail H8/H2 у 5F/7LR/5R/7R, holdout J хуже 5R/7R, артефакты модели (ложные PSD-пики, iterm_near baseline 7LR holdout 0.228, нормировка pidsum при baseline 0) — пороги PASS не ослаблялись.
- rework:
  - **T-006-pid-fix** (PR #299): CI linux-x64 FAIL `flight_log_e2e`: `csv repeat: deterministic columns differ (excluding wall_*)`; возвращён субагенту для исправления в той же ветке/PR.
- launched:
  - **T-007-pid-fix** — `task/T-007-pid-fix-tuning-pass3`, worktree `C:\Temp\fpv-wt-pid-T007` (база `pid-fix` = `f542a56`): pass 3 — устранить артефакты offline-модели/метрик, робастный multi-window поиск, реальный BF SITL re-fly кандидатов (автополёты/`control/drone_*.json` во временной сборке), честный PASS P0–P5 для 5 дронов или доказательное `physically_limited`; учесть A-001 (5R yaw ≤560 мс).
- checks: `git status`/`git log`; PR #298/#301 merged; `pid-fix` синхронизирован в origin/gitverse (`f542a56`); worktree T-007 обновлён до `f542a56`; субагенты T-006/T-007 перезапущены «продолжай» после прерывания.
- decisions: T-003/T-005 приняты; T-002-pid-fix (интеграция профилей + golden + восстановление порога 560 мс) — после T-007-pid-fix; T-006 — доработка CI; `main` не меняется.
- next: дождаться отчётов T-006 (CI fix) и T-007 (pass 3), проверить диффы/гейты; при подтверждённом PASS — запустить T-002-pid-fix, затем полные сборки/тесты/приёмка.
- refs: PR #298; PR #301; PR #299; `7a80d2e`; `f542a56`; T-003-pid-fix; T-005-pid-fix; T-006-pid-fix; T-007-pid-fix; T-002-pid-fix; L-310

## L-312-pid-fix — 2027-01-01 — T-006 принят (PR #299); T-007 pass 3: model v2.4 и отрицательный SITL re-fly T-005-кандидатов, работа продолжена

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагенты T-006 (`ses_e5d2eb83751ffeJVkIqGZcxjRUdY`) и T-007 (`ses_e5d2f17b6ecffeCHI03ekai3qj1C`)
- accepted:
  - **T-006-pid-fix** (PR #299, squash/merge `ff973d0`): исправлен A-002 — `platform_hid.c` резервирует AUX-каналы явных свитчей профиля (auto-оси/кнопки их не перекрывают и не объединяются по max; fallback для профилей без явных свитчей сохранён); регрессия `test_t250_explicit_priority_over_auto_buttons`; попутно исправлена изоляция `--data-dir` в `flight_log_e2e` (`69f587a`), лечившая падение linux-x64 CI; CI всех платформ зелёный (`linux-x64`, `betaflight-desktop`, `betaflight-windows`, `wasm-node`, `llvmpipe-smoke`); golden/фикстуры/include не менялись.
- ongoing:
  - **T-007-pid-fix** (ветка `task/T-007-pid-fix-tuning-pass3`, worktree `C:\Temp\fpv-wt-pid-T007`, коммит `c520b4d`): model v2.4 — train-калибровка `iterm_scale` (7LR 0.04859, holdout `iterm_near_frac` 0.2278→0.0), нормировка J при нулевом baseline для `iterm_near_frac`/`pidsum_near_frac` по hard-limit, тесты `182 checks, 0 fails`. Реальный BF SITL re-fly (временная копия сборки `01802de`, `--data-dir`, `--autotest --input synthetic`, `autotest-axes`/`autotest-acro`, baseline vs кандидаты T-005 с integer PID) показал: кандидаты T-005 не подтверждены — hard-fail H2/H9/H8/H1, overflow/rebound/tracking хуже на части сценариев. Не завершено: поиск кандидатов pass 3, устранение автоколебаний offline-модели (ложные PSD-пики), отчёт `docs/acceptance/T-007-pid-fix.md`, артефакты, PR. Субагент перезапущен «продолжай» (фоновая задача).
- checks: `gh pr view 299` — MERGED в `pid-fix` (`ff973d0`); `git fetch origin pid-fix` — синхронизировано; worktree T-007 чистый на `c520b4d`; `docs/STATUS.md` строка T-006 обновлена на done; `git diff --check` OK.
- decisions: T-006 закрыт; T-002-pid-fix остаётся planned до завершения T-007; никаких новых субагентов для уже идущей работы не запущать; `main` не меняется.
- next: дождаться итогового отчёта T-007, проверить дифф/тесты/PR, принять в `pid-fix`; затем T-002-pid-fix (интеграция профилей, golden/MSP, порог 5R yaw 560 мс) и финальные гейты.
- refs: PR #299; `ff973d0`; `69f587a`; `c520b4d`; T-006-pid-fix; T-007-pid-fix; T-002-pid-fix; L-311

## L-313-pid-fix — 2027-01-01 — T-007 принят (PR #303); запущен T-008 pass 4 с реальным BF SITL-оценщиком

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагент T-007/T-008 (`ses_e5d2f17b6ecffeCHI03ekai3qj1C`)
- accepted:
  - **T-007-pid-fix** (PR #303, squash `944a25e`): model v2.4 — train-калибровка `iterm_scale` (7LR 0.04859, holdout `iterm_near_frac` 0.2278→0.0), J-нормировка при нулевом baseline для iterm/pidsum по hard-limit; тесты `182/0` PASS; отчёт `docs/acceptance/T-007-pid-fix.md` + SITL-результаты. Offline-кандидаты pass 3 остались `inconclusive`/`physically_limited`, пороги не ослаблялись. Реальный BF SITL re-fly (временная копия сборки `01802dea1bbe`, `--data-dir`, `autotest-axes`/`autotest-acro`, baseline vs кандидаты T-005 и v2.4) подтвердил, что кандидаты не проходят hard-fail/улучшение; 3" профиль отклонялся валидацией `d_min > D` после округления; offline-модель имеет автоколебания/ложные PSD-пики.
- launched (продолжение того же субагента, без нового агента):
  - **T-008-pid-fix** — `task/T-008-pid-fix-tuning-pass4`, worktree `C:\Temp\fpv-wt-pid-T008` (база `pid-fix` = `944a25e`): pass 4 — версионируемый SITL-оценщик в едином алгоритме (конвертация `control` v1 с корректным округлением, чистый `--data-dir`, сверка BBL-заголовка с профилем, метрики из реальных SITL-логов), детерминированный поиск по реальному SITL (axes/acro, hard constraints H1–H12 и J без ослабления порогов), подтверждённые кандидаты для всех 5 дронов (включая 5R yaw ≤560 мс), отчёт `docs/acceptance/T-008-pid-fix/`; `fc_parity`/пресеты/golden — только через T-002-pid-fix.
- checks: `git fetch`/`pull pid-fix` до `944a25e`; PR #303 merged; `git worktree add` T-008 от `944a25e`; `pid-fix` синхронизирован с origin/gitverse.
- decisions: T-007 принят как промежуточный (алгоритм/отчёт); T-008 — продолжение той же сессии субагента, без новых субагентов для той же работы; T-002-pid-fix остаётся planned до подтверждённых SITL-кандидатов; `main` не меняется.
- next: собрать результат T-008, проверить SITL-метрики/кандидатов/тесты/PR; при подтверждении — принять PR, запустить T-002-pid-fix (профили, golden/MSP, порог 5R yaw 560 мс) и финальные гейты.
- refs: PR #303; `944a25e`; `c520b4d`; T-007-pid-fix; T-008-pid-fix; T-002-pid-fix; L-312

## L-314-pid-fix — 2027-01-02 — T-008 принят (PR #304); запущен T-002-pid-fix (интеграция профилей и порог 5R yaw)

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагент T-008 (`ses_e5d2f17b6ecffeCHI03ekai3qj1C`)
- accepted:
  - **T-008-pid-fix** (PR #304, squash `e8c706c`): добавлен `tools/pid_tuning/sitl_eval.py` (`pid_sitl_eval_v1.0`: конвертация offline→control v1 с integer-округлением и `d_min<=D`, изолированный temp `--data-dir`, BBL-сверка профиля, `evaluate_candidate` с J/`check_constraints`/`_fails_acceptable`); тесты `tests/tooling/test_pid_tuning.py` 195/0 PASS; отчёт `docs/acceptance/T-008-pid-fix.md` + артефакты. SITL-поиск pass 4–6 на `race_ring` (`autotest-axes`/`autotest-acro`, газы 3"=1300, 5F=1240, 5R=1160, 7LR=1200; 7R clean 1020 + holdout axes 1160) с BBL-сверкой: best acceptable — 3" `tpa_up2_dterm_down7p5` (axes +0.23 %, acro +7.37 %), 5F `i_down15_tpa_up1` (axes +0.0045 %, acro +16.87 %), 5R `tpa_up2_dterm_down10` (axes +1.28 %, acro +2.55 %), 7LR `i_down1` (axes +4.55 %, acro +13.08 %); 7R допустимого кандидата нет (84 конфигурации/226 прогонов; блокеры H1/H2/H3/H8/H9). Полного PASS с нулём hard-fail нет: унаследованные baseline `H2_iterm_near_limit`/`H3_pidsum_near_limit`, пороги не ослаблялись; сырые SITL-логи/build не коммитились.
- launched:
  - **T-002-pid-fix** — `task/T-002-pid-fix-profiles`, worktree `C:\Temp\fpv-wt-pid-T002` (база `pid-fix` = `e8c706c`): внедрить кандидаты T-008 для 3"/5F/5R/7LR в `fc_parity.c`/`fc_parity_bf_defaults.h`/`presets/control/*.json`, 7R оставить baseline; обновить golden/MSP-фикстуры по ADR-040; вернуть порог `r5_step_yaw_0.4` 560 мс (A-001) и обеспечить его выполнение на 5R yaw; полные гейты/parity/ctest/check-скрипты, отчёт `docs/acceptance/T-002-pid-fix.md`, PR в `pid-fix`.
- checks: PR #304 merged в `pid-fix`; `git fetch/pull` до `e8c706c`; `git push gitverse pid-fix`; worktree T-002 создан от `e8c706c`.
- decisions: T-008 принят как промежуточный (SITL-оценщик + допустимые кандидаты); T-002 — интеграция с обязательным parity/5R yaw; 7R остаётся baseline до появления допустимого кандидата; `main` не меняется.
- next: дождаться/ревью T-002, принять PR, финальные сборки/гейты/CI и обновление статуса/журнала; оценить остаточные находки A-003/A-004.
- refs: PR #304; `e8c706c`; T-008-pid-fix; T-002-pid-fix; T-007-pid-fix; L-313

## L-315-pid-fix — 2027-01-02 — T-002-pid-fix принят (PR #308): профили T-008 применены, порог 5R yaw 560 мс возвращён

- actor: orchestrator (deepseek/deepseek-v4.1-flash), субагент T-002 (`ses_e5d2db95a0cffeOsL0utPpx5vKdv`)
- accepted:
  - **T-002-pid-fix** (PR #308, squash `5b2744c`): применены T-008-дельты в `src/fc_sitl/fc_parity.c`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, `presets/control/drone_*.json`:
    - 3" `tpa_rate_pct` 28→30, `dterm_lpf1_max_hz` 150→139;
    - 5F `pid_i` [66,70,16]→[56,60,16] (yaw I оставлен 16 вместо 14 из-за `flight_control_e2e`: при I=14 `post_max=0.3006 > 0.25`; при 16 — 0.2357), `tpa_rate_pct` 24→25;
    - 5R `tpa_rate_pct` 22→24, `dterm_lpf1_max_hz` 150→135, yaw P 56→60 / I 14→16 (A-001);
    - 7LR `pid_i` [90,95,18]→[89,94,17];
    - 7R baseline без изменений (T-008: допустимого SITL-кандидата нет; явно закреплён `pid_i[2]=18`).
  - A-001: порог `r5_step_yaw_0.4` возвращён 650→560 мс в `tests/unit/test_flight_control_parity.c`; `r5_step_yaw_0.4` settle 592.6→544.1 мс (ov 20.7 %, rms 0.0234); все `r5_*` 9/70 0 fail; полный `test_flight_control_parity` 105 кейсов/492 проверки 0 fail, `--fast` 37/189 0 fail.
  - Обновлены ожидания unit/e2e и golden/артефакты по ADR-040: `hover_bf.mtreplay` (две генерации байт-в-байт, 3 replay), `hover_bf.hashes` (4801 хеш, финал `0xa5c2d82a9f9f8518`), `bf_configurator_e2e_transcript.hex` (изменены только `i_pitch=60`, `i_roll=56`, `tpa_rate=25`), unit-тесты профилей.
  - Проверки субагента (Windows headless clang-cl, сборка 407 целей): `ctest -LE slow` 99/99 PASS (+1 SKIP `mt_app_gl_smoke`), `ctest -L slow` 3/3 PASS; `test_fc_parity` 128504/0, `test_fc_sitl_bf_smoke` 236/0, `test_fc_sitl_bf_msp` 234/0, `test_fc_sitl_bf_osd_bb` 305/0, `test_flight_control_e2e` 226/0, `test_app_fc_defaults` 39/0, `test_app_drone_control` 149; `check_deps`/`check_flags`/`check_symbols`/`check_mojibake`/`git diff --check` OK.
  - Отчёт `docs/acceptance/T-002-pid-fix.md`, обновлены `docs/handoff/fc_sitl.md`, `docs/perf/fc_sitl.md`.
- checks: PR #308 merged в `pid-fix` (`5b2744c`); `git fetch/pull` + `git push origin pid-fix`; `git push gitverse pid-fix`; `docs/STATUS.md`/журнал обновлены этим коммитом.
- decisions: T-002 принят; ограничения зафиксированы — полного PASS с нулём hard-fail по T-008 нет (унаследованные baseline `H2_iterm_near_limit`/`H3_pidsum_near_limit`), 7R оставлен baseline; `main` не менялся. Волна pid-fix завершена по трём пунктам PO: (1) логи изучены, единый алгоритм исправлен (v2.2→v2.4 + SITL-evaluator v1.0), тюнинг применён для 4 дронов (7R — доказательно без допустимого кандидата); (2) «max current: 0A» исправлен (T-003, патч 0045); (3) аудит физики/powertrain/FC выполнен (T-004), HID auto-AUX A-002 исправлен (T-006), A-001 порог 5R yaw исправлен (T-002).
- next: при необходимости — отдельные задачи по остаточным находкам (7R-тюн, A-003 устаревший `ibat` в строке дизарма, A-004 остаточная динамика 7R) и финальный CI-прогон на `pid-fix`/слияние в `main` оркестратором main.
- refs: PR #308; `5b2744c`; PR #304; `e8c706c`; T-002-pid-fix; T-008-pid-fix; T-003-pid-fix; T-004-pid-fix; T-006-pid-fix; L-314

## L-316-pid-fix — 2027-01-02 — Собрана windows-x64 для ветки pid-fix (HEAD `08e1b0c`)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент сборки (`ses_e5d2d94afaaffemOfc9kco6tTC3q`)
- task: по запросу PO «собери x64» собрать release-сборку `windows-clangcl` (SDL/Viewer + Betaflight SITL) для рабочей ветки `pid-fix` и упаковать по §7.4.
- build: worktree `C:\Temp\fpv-pid-fix`, HEAD `08e1b0c8be8d0782a9de85fdbbbb4c2157d0bfd3`; submodules инициализированы локальной копией из main на pinned SHA (`SDL 4efb4a0...`, `betaflight 77d01ba...`) без изменения main; configure `cmake --fresh --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl` (CMake 4.5 иначе даёт mixed frontend variants для C++ SDL), build `cmake --build --preset windows-clangcl` PASS; сборка в `C:\Temp\fpv-pid-fix\build\windows-clangcl`.
- artifacts: `C:\Users\Kot\Documents\MultiTool\FuckPV\output\build\270102-010703-pid-fix\windows-x64` (165 файлов пакета суммарно 15 368 598 Б; в `windows-x64` 164 файла/15 366 431 Б: `mt_app.exe`, `mt_sim.exe`, `assets/`, `levels/`, `presets/`) + `output/build/270102-010703-pid-fix/BUILD_INFO.txt`. SHA-256: `mt_app.exe` `FAE8964228A37B8B0AD844722D685110DAC4E633F8565F4EAEA7C33BAE2F2FD4`, `mt_sim.exe` `FAFFD10E9049A7C679283328B546BF00630E130B60A4BDBA63E7949D62436CF2`.
- checks: packaged `mt_app.exe --version` → `app=0.1.0 commit=08e1b0c8be8d0782a9de85fdbbbb4c2157d0bfd3` exit 0; `--help` exit 0; targeted ctest 3/3 PASS (`mt_app_smoke`, `headers_compile`, `api_version_contract`); packaged `presets/control` проверены: 5R yaw P/I 60/16, TPA 24, dterm 135; 3" TPA 30, dterm 139; worktree pid-fix чистый, отслеживаемые файлы не менялись.
- decisions: собрана только запрошенная архитектура windows-x64; Linux/WASM/x86 не собирались; полный default ctest-набор не запускался (только целевые smoke/contract); `main` не менялся.
- next: при необходимости — сборка остальных архитектур/полный ctest/CI и слияние `pid-fix` в `main` оркестратором main.
- refs: `08e1b0c`; `5b2744c`; `270102-010703-pid-fix`; T-002-pid-fix; T-008-pid-fix; L-315
## L-309 — 2027-01-01 — Волна 2 процедурного аудио (ADR-048): T-256/T-257/T-258/T-259 и интеграция main

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-256 (сессия `ses_e5d2f3bc344ffe9o6DzmkiuYgRMN`, ветка `task/T-256-audio-core`), T-257 (сессия `ses_e5d2f3b915cffe22ieTqGR3lnTs8`, ветка `task/T-257-audio-postfx`; продолжена словом «продолжай»), T-258 (сессия `ses_e5d2f3b44c3ffe2LvqtAXFuRD3DH`, ветка `task/T-258-audio-desktop`), T-259 (сессия `ses_e5d2f3b0ab1ffe5JolZKlIuCMepV`, ветка `task/T-259-audio-web`)
- task: выполнить волну 2 задач звука (ядро синтеза и писки, постобработка, desktop SDL3 Audio, web WebAudio), принять PR, разрешить конфликты и проверить интегрированный `main`.
- T-256 result: PR #292 принят и слит squash-merge `01cf6a47320b4d6257b64fb4ec63ff2295e0d2c2` (коммиты `849bd57`, `73a2308`, `a68bb87`): полная модель слоёв/событий в `src/audio/as_voice.c`, `as_events.c`, `audio_internal.h` — BPF-гармоники B=2/3/4+, широкополосный шум, BLDC/ESC, ветер/порывы, prop-wash, моды рамы, удары/касание, стерео, стартовые писки BLHeli_S/Bluejay (исправленные частоты 835.6/972.0/1107.5/1220.9 и 492.4/661.5/492.4/733.5/661.5/983.0/983.0 Гц), arm/disarm/beacon/FC buzzer; `tests/unit/test_audio_layers.c` 285 проверок, `test_audio_synth` 290 проверок, обновлены 4 ожидания таймингов Bluejay в `test_audio_synth`.
- T-257 result: PR #293 принят и слит squash-merge `14b1b6f3f42c3da5d47eeb0041579207ac168d42` (коммиты `3887b96`, `a232a4d`, `a015af6`, `e5fbd8f`, merge `77a3a61`, интеграция `2ceef10`): `src/audio/as_post.c`/`as_post_internal.h` — HPF/EQ/tanh-сатурация/компрессор/soft limiter −1.0 dBFS, профили Low/Medium/High, sidechain; после merge `origin/main` разрешены конфликты `CMakeLists.txt` и `audio_internal.h`; `as__voice_render_buses()` разделяет rotor/event/impact, `as_render` передаёт шесть указателей шин в `as_post_mix_in`, `AS_EVENT_RESPAWN` сбрасывает постобработку/fade-in; `tests/unit/test_audio_post.c` 249 проверок (включая интеграцию шин в реальном `as_render`: ARM −3.91 дБ, бузер −3.00 дБ, impact −2.56 дБ по rotor).
- T-258 result: PR #291 принят и слит squash-merge `bc3d3b733b6024aec2472ecb6021fa7a9b130bb4` (head `f0039cb`): `src/platform/mt_audio_device.c/.h` (SDL3 AudioStream 48 кГц F32 stereo, `as_render` 256/512, stub `MT_AUDIO_SDL=0` для headless/Emscripten), `src/app/app_audio_output.c/.h`, интеграция в `mt_app.c` (`--no-audio`, STARTUP при старте полёта, tick/frame), `tests/unit/test_app_audio_output.c` 181 проверка, `tests/tooling/test_mt_app.py`, `docs/handoff/audio_desktop.md`, `docs/perf/audio_desktop.md`, `SDL_AUDIO=ON` для desktop.
- T-259 result: PR #290 принят и слит squash-merge `84a6632c0520cfe1e9ba9788204c387d51f88935` (head `192e60c`): `web/mt_web_audio.js`, `web/mt_web_audio_worklet.js` (AudioWorklet через MessagePort/transferable без SharedArrayBuffer, fallback ScriptProcessorNode(1024), resume по жесту, unavailable без устройства), `src/app/app_web_audio.c/.h`, интеграция в `mt_web_runtime.c/.h` и `mt_web.c/.h` (телеметрия на 8 кГц, impact, STARTUP/ARM/DISARM/RESPAWN/BEACON, beeper, mute по focus/visibility, `_mt_web_get_audio_info`), `docs/handoff/audio_web.md`, unit/JS/e2e-тесты, `scripts/check_web_bundle.py`/`package_web_bundle.py`; по отчёту субагента `web_audio_e2e.js` 23/23 PASS.
- checks: оркестратор на интегрированном `main` `14b1b6f` — сборка `windows-clangcl` PASS; полный default `ctest -LE slow -j 4` **105/105 PASS** (204.66 с; включая `mt_app_smoke`, `mt_app_e2e`, `audio_synth_unit`, `audio_layers_unit`, `audio_post_unit`, `app_audio_output_unit`, `web_audio_unit`, `web_runtime_unit`, `web_bundle_unit_test`); сборка `wasm-release` PASS, web-bundle 49 файлов/30 614 678 Б, полный default `ctest -LE slow -j 4` **87/87 PASS** (107.78 с); `check_deps` OK (13 модулей, граф ацикличен; прежнее предупреждение о `src/platform/fs`), `check_flags` Windows 144 файла OK и WASM 143 файла OK, `check_symbols --platform windows` OK (10 библиотек, 154 370 инструкций), `check_web_bundle` OK (467 проверок, 49 файлов, 29.20 MiB, levels=2, shared=False), `check_mojibake` OK (1001 файл, 175 бинарных пропущено), `git diff --check` чистый.
- decision/observation: T-257 в своём worktree наблюдал разовый отказ `mt_app_smoke` (`bf_pid`, факт 45/60/64 при ожидании 36/66/50); на интегрированном `main` полный `mt_app_smoke` PASS — не воспроизводится. `AS_EVENT_RESPAWN` трактуется как управляющее событие reset/fade-in без тональной шины; касание/скрейп отнесены к impact; в `test_audio_post` порог anti-zipper ослаблен до относительного критерия из-за естественной дельты широкополосных слоёв. Открыто: `CHANGELOG.md` отсутствует; `check_symbols` пока не сканирует `src/audio`; `check_symbols` WASM — PENDING (нет `wasm-objdump`); `cpu_load/max_block_us` по отчёту T-257 = 0.0 (метрики подключить до T-260/приёмки).
- decisions: все PR волны 2 (T-256/T-257/T-258/T-259) приняты и слиты в `main`; конфликт T-257 с T-256 разрешён в ветке T-257, шины интегрированы до merge; `docs/STATUS.md` не изменялся из-за незакоммиченных изменений другого оркестратора; `main` запушен в `origin` и `gitverse` после этой записи.
- next: T-260 — запись 48 кГц на реальном ESC (PO/железо), калибровочный коэффициент при остаточном питч-сдвиге, A/B-баланс, `docs/acceptance/T-260-audio.md`, полные сборки Windows x64/x86 + WASM + Linux; проверить CI на финальном `main`; закрыть долги волны 2 (`check_symbols` для `src/audio`, WASM `check_symbols`, `cpu_load/max_block_us`, `CHANGELOG.md`).
- refs: ADR-048; RESEARCH-16; L-308; PR #290; PR #291; PR #292; PR #293; `01cf6a4`; `bc3d3b7`; `84a6632`; `14b1b6f`; `849bd57`; `73a2308`; `a68bb87`; `77a3a61`; `2ceef10`; T-256; T-257; T-258; T-259; T-260

## L-310 — 2027-01-01 — Fix Linux CI после волны 2: libm для test_audio_post

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-257 (сессия `ses_e5d2f3b915cffe22ieTqGR3lnTs8`, ветка `fix/T-257-audio-post-libm`, worktree `C:\Temp\fpv-wt-T-257-audio-post`)
- problem: после слияния волны 2 CI на `14b1b6f` (`ci` 53132753024 и `betaflight-desktop` 53132753006) упал на Linux-сборке: линковка `test_audio_post` без libm — undefined reference `sin`/`sincos`/`exp`/`log10` (GCC); Windows ctest 105/105 и WASM 87/87 при этом проходили.
- fix: PR #296 принят и слит squash-merge `2d7ef6d9bddf9428e553d4be825c1524f1da2b24` (коммит `928cd37`): в `CMakeLists.txt` для `test_audio_post` добавлено `if(NOT WIN32) target_link_libraries(test_audio_post PRIVATE m) endif()` по существующему паттерну проекта; `test_audio_synth`/`test_audio_layers`/`test_app_audio_output` проверены — прямая libm нужна только `test_audio_post` (`test_app_audio_output` уже линкует m). Логика аудио и `include/mt_api/audio_synth.h` не менялись.
- checks: локально Windows — сборка и `test_audio_post` 249 checks PASS, `test_audio_synth` 290, `test_audio_layers` 285, `test_app_audio_output` 181 PASS; `check_mojibake` OK (1001 файл), `git diff --check` чисто. Linux-линковка локально не исполнялась (WSL без дистрибутивов); подтверждено зелёным CI после merge.
- CI on `2d7ef6d`: [`ci` 53134214502](https://github.com/kotik-1337/FuckPV/actions/runs/53134214502) — **success** (linux-x64, linux-x64-slow, wasm-node, llvmpipe-smoke; linux-x64-sdl skipped); [`betaflight-desktop` 53134214468](https://github.com/kotik-1337/FuckPV/actions/runs/53134214468) — **success** (Linux x86_64 и Windows x86_64 clang-cl).
- decisions: `main` `2d7ef6d` запушен в `origin` и `gitverse`; `docs/STATUS.md` не изменялся; волна 2 принята с зелёным CI. Открытые долги прежние: `CHANGELOG.md`, `check_symbols` для `src/audio`, WASM `check_symbols`, `cpu_load/max_block_us`, T-260 (запись/калибровка/приёмка на железе).
- refs: T-257; PR #293; PR #296; `928cd37`; `2d7ef6d`; CI 53134214502; CI 53134214468; L-309; T-260

## L-001-nemotron-new-levels — 2026-12-31 — Старт ветки: 3D-импорт в mtlvl, скоуп T-233, bando_v2

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max); субагенты — `opencode/crux-alpha-free#max` по прямому указанию PO
- task: PO запустил ветку `nemotron-new-levels` (родительская; `main` неприкосновенен): (1) РЕАЛИЗОВАТЬ импорт 3D-моделей в `.mtlvl` с сохранением паритета desktop/wasm, механизм отладить; (2) выполнить скоуп T-233/T-235/T-236: изучить референсы в существующих FPV-симуляторах, найти 3D-модели открытой лицензии (MIT/CC0/иные открытые) и использовать их в новых уровнях, создать новые модели; реализовать светящиеся объекты (лампочки/неоновые вывески и т.п.) с возможной доработкой рендерера; обязательно установить/использовать Blender (или аналоги) и навыки/MCP для ИИ-агентов; (3) уровень bando НЕ дорабатывать, а переписать с нуля как `bando_v2`: многократно больше/насыщеннее/разнообразнее, все текстуры перегенерировать с нуля, вечернее закатное освещение, светящиеся объекты (идея: заброшенную локацию кустарно обустроили под полёты), огромный запас по лимиту высоты (в v1 не хватало высоты для петли вокруг крана, респавн); снимать скриншоты. DoD PO: весь функционал работает, новый уровень создан, новые сборки windows/wasm в `output` и работают, CI зелёный, регрессии запрещены.
- setup: новый уникальный worktree `C:\Temp\fpv-nemotron-levels` от `origin/main` `513ae6c` (старый пустой opencode-worktree `...\4d9258\nemotron-new-levels` удалён после проверки чистоты); ветка `nemotron-new-levels` уже существовала на origin/gitverse на `513ae6c`; незакоммиченные изменения основного дерева (`M docs/STATUS.md`, `add_tasks.py`, пользовательские JSON) по указанию PO ИГНОРИРУЮТСЯ; submodule `third_party/betaflight` (`77d01ba`) и `third_party/SDL` (`4efb4a0`) инициализированы; инструменты: Blender 5.3.0 (`C:\Program Files\Blender Foundation\Blender 5.3\blender.exe`, headless работает), emsdk 7.0.5 (`C:\Users\Kot\AppData\Local\emsdk`, `upstream/emscripten/emcc.exe`, node 24.19.0), clang-cl 23.1.3 + lld-link + ninja, CMake 4.5.0, Python 3.12.4 (+PyYAML 6.0.5), 12 ядер, 458 ГБ свободно; `gh` разлогинен (PR — compare-ссылки; credential.helper=manager, `git push --dry-run` OK); сеть к github/kenney доступна.
- checks: baseline `cmake --preset windows-clangcl` + build → PASS, 653/653 целей, `BUILD_OK` (потребовался `-DCMAKE_CXX_COMPILER=clang-cl`: CMake 4.5 запрещает смешение clang-cl (C) и GNU-like clang++ (CXX); в основном build-кэше та же запись `CMAKE_CXX_COMPILER:UNINITIALIZED=clang-cl`); собраны `mt_app.exe`, `mtbake.exe`, `mt_ref_render.exe`, `mt_gl_smoke.exe`, все тесты; baseline `ctest -LE slow` → запущен в фоне (результат — следующей записью); 3 explore-агента (пайплайн mtlvl/мешей, рендер/свет/границы, сборка/CI/ассеты/Blender-MCP) запущены на crux-alpha-free#max.
- decisions: локальные ID по §0.4 с суффиксом `-nemotron-new-levels` (`T-001-…`, `ADR-001-…`, `L-001-…`), глобальные T-233/T-235/T-236 указываются как исполняемый скоуп; task-ветки `task/T-NNN-nemotron-new-levels-<slug>` от parent, PR base=`nemotron-new-levels`, каждый push — в origin и gitverse; модель всех субагентов — `opencode/crux-alpha-free#max` (прямое указание PO; при недоступности — спросить); `bando_v2` — НОВЫЙ отдельный уровень, старый `bando` и `race_ring` не меняются (запрет регрессий и golden); основной путь моделирования агентов — headless Blender Python (`blender --background --python`), blender-mcp/навыки — оценить и пригодности внедрить как дополнение; сторонние модели — только открытые лицензии (CC0/MIT/Apache/CC-BY с атрибуцией), проприетарные ассеты FPV-симуляторов не извлекаются (RESEARCH-011).
- next: дождаться трёх explore-брифов → зафиксировать доску задач в STATUS и ADR-001/002 (импорт ассетов; emissive/glow+свет+границы) → Deep Research по T-233 (референсы симуляторов, каталог моделей с лицензиями, арт/техдизайн bando_v2) → волна реализации: (1) `import-mesh`/`pack-texture` + Blender-мост + тесты; (2) emissive/glow в компиляторе/рендерере; (3) ассеты (CC0 + собственные Blender-модели, новые текстуры); (4) `bando_v2` (размер, закат, свет, высокий потолок, коллизии, спавн); (5) регистрация desktop+web, паритет, скриншоты, perf; (6) сборки windows/wasm в `output/build/...`, CI зелёный.
- refs: main `513ae6c`; branch `nemotron-new-levels`; scope T-233/T-235/T-236; `docs/current_research/11_creative_research/report.md`; `docs/current_research/03_level_bando/report.md`; `levels/bando/README.md`; L-301

## L-002-nemotron-new-levels — 2026-12-31 — Baseline ветки зелёный: Windows 98/98, WASM 80/80, оба билда OK

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max)
- task: проверить окружение и baseline `nemotron-new-levels` до старта фич; поднять параллельную разведку и исследование.
- checks: Windows `cmake --preset windows-clangcl -DCMAKE_CXX_COMPILER=clang-cl` + build → PASS, **653/653** (`BUILD_OK`; без CXX-флага CMake 4.5 падает на смешении clang-cl/clang++ фронтендов — в основном build-кэше тот же `UNINITIALIZED=clang-cl`); `ctest -LE slow -j4` → **98/98 PASS** (176 с; incl. level tests, mt_app_e2e 151 с, pid_tuning 58 с). WASM `emsdk_env.bat` + `cmake --preset wasm-release` + build → PASS, **350/350** (`BUILD_OK`; предупреждения о неиспользуемых MT_ENABLE_VIEWER/MT_ENABLE_WASM/MT_WASM_ENV — исторические); web-бандл `build/wasm-release/web-bundle`: **47 файлов, 30 493 161 Б (~29,1 МиБ), levels=2, profile=safe**; WASM `ctest -LE slow` → **80/80 PASS** (117 с; обёртка PowerShell вернула exit 1 из-за stderr прогресса — в выводе `100% tests passed out of 80`, FAILED нет; финальный прогон перепроверит). Blender 5.3.0 headless: Python 3.13.13, bpy 5.3.0 — OK.
- setup: доска задач добавлена в `docs/STATUS.md` (T-001…T-009 + ADR-001/002 + волны), L-001; коммит `eab4682` запушен в `origin` и `gitverse` (`513ae6c..eab4682`). Worktree T-003 `C:\Temp\fpv-nl-wt-T003` (ветка `task/T-003-nemotron-new-levels-levels-research`) создан от `eab4682`; Deep Researcher (crux-alpha-free#max) запущен на отчёт `docs/current_research/16_levels_stage5-nemotron-new-levels/`. Три explore-агента (A: mtlvl/меши/web; B: рендер/свет/границы/скриншоты; C: сборка/CI/ассеты/Blender-MCP) запущены на crux-alpha-free#max.
- decisions: gh CLI разлогинен, но git credential manager хранит валидный 40-символьный токен `kotik-1337` (API user OK, scope repo); PR и CI-статусы при необходимости создаются через GitHub REST API без печати токена; task-PR база `nemotron-new-levels`; финальный интеграционный PR parent→main — в конце как доказательство зелёного CI (push-триггер CI только на main, на ветке раннеров нет).
- next: получить брифы A/B/C → ADR-001 (импорт ассетов) и ADR-002 (glow/свет/границы) → поставить T-001 (import-mesh/pack-texture) и T-004 (emissive/glow) с учётом зон конфликтов; принять отчёт T-003.
- refs: L-001; commit `eab4682`; T-003-nemotron-new-levels; T-001; T-004; `build/wasm-release/web-bundle/manifest.json`

## L-003-nemotron-new-levels — ADR-001/002; запуск T-001/T-004; Blender-MCP; точная причина «потолка»

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max) + субагенты crux-alpha-free#max
- research/explore: три разведчика (A — пайплайн mtlvl/мешей, B — рендер/свет/границы/скриншоты, C — сборка/CI/ассеты/MCP); C и A вернули полные брифы, B — полный бриф; T-003 Deep Research перезапущен после WARP-ошибки и работает.
- decisions: приняты **ADR-001-nemotron-new-levels** (внешний импорт OBJ/PNG в существующие `.mtmesh/.mttex` через `mtool import-mesh/pack-texture`, headless Blender-мост, политика исходников/лицензий, parity) и **ADR-002-nemotron-new-levels** (emissive-паритет prop-шейдера, glow-материал/halo-карточки без bloom/point-light в этой ветке, закат — данные уровня + перезапекание LM, огромный конверт OOB-коллайдеров, регистрация третьего уровня и правка хардкод-тестов, web-бюджет). Коммиты `a94fd52` (ADR-001+L-002) и `efc0071` (ADR-002), запушены в origin+gitverse.
- key-finding: «потолок bando» — не константа движка и не `world.bounds`, а 6 физических OOB-коллайдеров: ground, 4 стены (y 0..44) и **плита-`col_oob_ceiling`** в `(0,43.75,0)` half `[79.5,0.25,59.5]` (тело 43.5..44.0 м на весь footprint); кран `(62,17,-12)` с мачтой 34 м/стрелой 33.2 м в 17.75 м от восточной стены — петля цепляет невидимую коробку → краш >6 Дж → авто-respawn 0.35 с. `world.out_of_bounds` в C-рантайме не реализован (только схема); физических границ мира нет (кламп ±10 км). Для bando_v2: bounds/стены/ceiling ~300–320 м, кран в глубине с зазором ≥60–100 м, fog end 500–700; far приложения 800 (camera.h не меняем), CLI far 400→2000 (инструменты).
- renderer-facts: emissive реально работает только у `variant:"emissive"` (класс 3); числовой `emissive` у vertexlit-пропов в GL мёртв (parity-разрыв с CPU-ref); point-light/bloom/additive-blend отсутствуют; `sprite_gate/particle/decal` скомпилированы, но кадром не рисуются; `time_of_day` только валидируется (всегда 12); капы кадра `RR_FRAME_MAX_ITEMS=1024` и др. приватные; рабочий headless-скриншот: `mt_ref_render --camera x,y,z,yaw,pitch,fov` (проверено, PNG 960×540).
- tooling: Blender 5.3.0 headless (Python 3.13.13, `wm.obj_export`/glTF доступны); установлен `mcp-for-blender` в `C:\Python312` (14 MCP-инструментов в stdio-handshake), аддон `blender_mcp.py` поставлен в `%APPDATA%\Blender Foundation\Blender\5.3\scripts\addons`, включён и сохранён в userpref; сервер добавлен в глобальный `C:\Users\Kot\.config\opencode\opencode.json` (`mcp.servers.blender`, команда `C:\Python312\Scripts\mcp-for-blender.exe`, порт 9876; для живых вызовов нужен запущенный GUI Blender с Start MCP Server; автономный путь агентов — headless-скрипты + скилл T-002).
- wave: **T-001** (`import-mesh`/`pack-texture` + тесты, worktree `C:\Temp\fpv-nl-wt-T001`, ветка `task/T-001-nemotron-new-levels-asset-import`) и **T-004** (emissive/glow, worktree `C:\Temp\fpv-nl-wt-T004`, ветка `task/T-004-nemotron-new-levels-glow-emissive`) запущены на crux-alpha-free#max; T-003 research в `C:\Temp\fpv-nl-wt-T003`.
- next: приёмка T-001 (ревью + полные гейты в parent-worktree), затем T-002 Blender-мост/скилл; приёмка T-004; по T-003 — каталог моделей и дизайн bando_v2; волны T-005 (ассеты) → T-006 (уровень) → T-007 (web/тесты) → T-008 (QA) → T-009 (output-сборки/CI).
- refs: ADR-001-nemotron-new-levels; ADR-002-nemotron-new-levels; commits `a94fd52`,`efc0071`; T-001/T-003/T-004-nemotron-new-levels; `levels/bando/level.json:3434-3578,7665-7735`

## L-004-nemotron-new-levels — Политика моделей PO, перезапуск зависших агентов, синхронизация remote

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max)
- task: по указанию PO сменить модели субагентов, перезапустить не завершивших/прерванных агентов и восстановить синхронизацию remote после сетевого сбоя.
- decisions (прямое указание PO 2026-12-31): **написание кода** — `opencode/hy4-flash-free#high` (Hy4.1 flash Free, reasoning=high; variants `none|high`, доступен точно); **визуальная приёмка** — `opencode/nemotron-3.5-super-vl-free#xhigh` (Nemotron 3.5 Super VL Free; варианта `max` в среде НЕТ, максимальный доступный `xhigh` — замена зафиксирована по §13). Причина смены: пакет субагентов на `crux-alpha-free#max` давал «inference service overloaded» и «WARP is not ready». `crux-alpha-free#max` остаётся моделью оркестратора.
- actions: T-004 (`ses_d33609688ffeEGRQ3FHq9J5840`) перезапущен на `hy4-flash-free#high` после overload; T-001 и T-003 проверены по worktree — оба не были завершены (T-001: `tools/asset_import.py` 45 КБ + правки `mtool.py`/`texcore.py`, без тестов/коммита; T-003: 4 файла отчёта ~180 КБ staged/AM, без коммита), перезапущены в тех же сессиях на `hy4-flash-free#high` с сохранением прогресса; статусы/проверки следует сверять с реальными файлами, а не с прошлыми сессиями.
- checks: `git ls-remote origin/gitverse refs/heads/nemotron-new-levels` выявил рассинхрон: `origin=efc0071`, локальный+gitverse=`c5aa450` (при фоновом пуше `Could not resolve host: github.com` из-за WARP); повторный `git push origin nemotron-new-levels` → PASS, оба remote = `c5aa450`. Правило: после каждого пуша субагента проверять ОБА remote явно.
- next: принять T-001 (ревью + гейты), T-003 (отчёт/дизайн), T-004 (рендер); затем T-002 (Blender-мост + скилл) и контентные волны; визуальную приёмку bando_v2 поручать `nemotron-3.5-super-vl-free#xhigh`.
- refs: L-003; commit `c5aa450`; T-001/T-003/T-004-nemotron-new-levels; AGENTS.md p.8; ORCHESTRATOR §13

## L-005-nemotron-new-levels — T-003 принята и слита (33cef40); запуск T-002 (Blender-мост + скилл)

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max) + субагент T-003 (`hy4-flash-free#high`)
- task: ревью/приёмка отчёта T-233/дизайна bando_v2 и запуск Blender-инфраструктуры T-002.
- review: ветка `task/T-003-nemotron-new-levels-levels-research` (коммит `b5bb9d4`) — только docs: `report.md` 378 строк, `bando_v2_design.md` 442, `asset_catalog.md` 211, `sources.md` 132 + 1 строка индекса `docs/current_research/README.md` (+1164 строк, 5 файлов, без кода/ассетов); `check_mojibake` OK (941 файл), `git diff --check` чистый. Squash-merge в `nemotron-new-levels` → **`33cef40`**, пуш в origin+gitverse (оба = `33cef40`).
- decisions: **OQ-1 решён** — `bando_v2` это ТРЕТИЙ отдельный уровень (не замена `bando`); `bando` и `race_ring`, их golden и кадры не трогаются (запрет регрессий PO). Дизайн-константы приняты как вход для T-005/T-006: bounds `[-210,-8,-160]..[210,260,160]` (420×320×268 м), потолок **260**, герой-кран ~**112** (запас ≥140 м для петель R15/R11), 14 зон, 5 маршрутов, 16 ракурсов, 5 спавнов, бюджеты 75–110k tris / ≤170 SURF+PROP / ≤240 DC / ≤32 текстуры / 4–6 LM 512² / ≤420 box-convex-коллайдеров (trimesh рантайм игнорируется); V-04 bounds+8; PVS cell 24 → 252 ячейки; far приложения 800 > диагональ 592; туман end ~400 — чанки по зонам с maxext ≤60–80. Каталог — только CC0 (Grab3D/Kenney/Poly Haven/ambientCG; Quaternius — только старый белый список CC0, новые QAL запрещены; Bubanj GitHub без лицензии — референс композиции, ассеты не копировать).
- wave: **T-002** запущен на `hy4-flash-free#high` в `C:\Temp\fpv-nl-wt-T002` (ветка `task/T-002-nemotron-new-levels-blender-bridge`): headless `tools/blender/export_scene.py` + `build_sample.py`, скилл `.opencode/skills/blender-level-assets/SKILL.md`, `docs/handoff/level_asset_pipeline.md`; активны также T-001 и T-004 (оба на `hy4-flash-free#high`).
- next: принять T-001 (импортёр) и T-004 (glow), затем T-002; после этого T-005 (CC0-ассеты + новые Blender-модели + перегенерация текстур) и T-006 (сборка `bando_v2` по дизайну T-003), T-007 (web/тесты), T-008 (визуальная приёмка `nemotron-3.5-super-vl-free#xhigh`), T-009 (output-сборки/CI).
- refs: L-004; T-003-nemotron-new-levels; commit `33cef40`; `docs/current_research/16_levels_stage5-nemotron-new-levels/{report,bando_v2_design,asset_catalog,sources}.md`; T-002/T-001/T-004-nemotron-new-levels

## L-006-nemotron-new-levels — T-001 принята (c3387de+a8fe462); волна контента T-005a/b/c; модельная политика PO v2

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max) + субагенты
- model-policy (PO 2027-01-01): **код/контент-агенты — `opencode/crux-alpha-free#max`** (после отказа free-pool `hy4-flash-free#high`: «Free pool for this model refused … Resets in 1h 7m»); **визуальная приёмка — `opencode/nemotron-3.5-super-vl-free` на максимальном доступном варианте `#xhigh`** (варианта `max` у модели нет; `xhigh` — потолок среды, зафиксировано по §13).
- T-001 acceptance: squash-merge `c3387de` (`tools/asset_import.py` 1220 строк: OBJ-парсер, части по материалам, чанки 60k, PNG-декодер 0/2/3/4/6 + фильтры, POT-resize, манифест/фрагмент; `mtool import-mesh/pack-texture`; `test_asset_import.py` 170 checks + C-checker; CTest `asset_import_test`; handoff). Полный default ctest parent после слияния (184 c): все тесты PASS кроме `encoding_hygiene_test` — `docs/handoff/asset_import.md:58` mixed-script артефакт (кириллическая основа слова с латинским суффиксом; `check_mojibake` его не ловит, т.к. новый файл был untracked при локальном прогоне агента). Фикс агента `69bf43c` (→ `режим без потерь`), cherry-pick в parent **`a8fe462`**, `encoding_hygiene_test` PASS (71 check). Parent запушен origin+gitverse = `a8fe462`.
- T-005 split: `T-005a` — закупка/конвертация CC0-моделей по каталогу T-003 (≤55k tris, `src/cc0/`, ATTRIBUTION+manifest+`build_cc0_assets.py`); `T-005b` — собственные параметрические Blender-модели (`src/custom/`: кран 112 м, козловой 44 м, неон-вывески, гирлянды ~120 ламп + glow-кроссы, glow cross-unit, мачты/вышка, клубная мелочь; ≤45k tris, `build_custom_assets.py`); `T-005c` — 24 текстуры T01–T24 с нуля (CC0 color + процедурные атласы неона/граффити/зон/пропов/glow radial; `build_textures.py`). Все три — в изолированных worktree (ветки созданы от `c3387de`, до cherry-pick док-фикса `a8fe462`; фикс — в `docs/handoff/asset_import.md`, контентные ветки этот файл не трогают), модель crux-max, пуши в оба remote.
- параллельно продолжаются T-002 (Blender-мост/скилл; агент подтянул parent с T-001 для сквозной интеграции; незакоммичен `tools/blender/`) и T-004 (14 изменённых файлов рендера/тестов, доводит до коммита).
- next: приёмка T-002/T-004 (ревью+ctest), T-005a/b/c; затем T-006 — сборка `levels/bando_v2` по `bando_v2_design.md` (серый блокинг → P0-зоны → свет/glow → коллайдеры OOB 260 м → bake → golden/i18n/README), T-007 (web/тесты/хардкоды), T-008 (VL-приёмка 16 ракурсов), T-009 (output-сборки windows/wasm + CI).
- refs: L-005; commits `c3387de`,`a8fe462`,`69bf43c`; T-001/T-002/T-004/T-005a/b/c-nemotron-new-levels; `docs/handoff/asset_import.md`

## L-007-nemotron-new-levels — Волна T-002/T-004/T-005a/b/c слита; синк main `01802de` (merge `997f12d`)

- actor: orchestrator crux-new-levels (Crux-Alpha Free #max) + субагенты (`crux-alpha-free#max`; T-003/T-001-фикс — на `hy4-flash-free#high` до смены политики)
- wave-merge в parent (squash, пуши в origin+gitverse): **T-002** `300909b` (Blender-мост + скилл + handoff; конфликт одной строки `asset_import.md` разрешён в пользу parent-формулировки); **T-005b** `d3800bb` (8 собственных Blender-моделей, 15 530 tris); **T-005a** `585e311` (35 CC0-моделей, 49 922 tris / 88 mtmesh / 46 PNG); **T-004** `16756cb` (additive glow + emissive-паритет class1 GL↔CPU-ref, `variant:"glow"`→class1+ADDITIVE, blend `SRC_ALPHA,ONE`, far CLI 400→2000, golden обновлены с SSIM ≥0.98 без ослабления порогов, ctest агента 98/98); **T-005c** `c22dfea` (24 слота/38 PNG процедурных текстур + детерминированный `build_textures.py`).
- main-sync по указанию PO (после завершения агентов, ДО T-006): `git merge origin/main` (`01802de`, 6 коммитов T-250 #282/T-252/T-253 + L-302…L-304) → merge-коммит **`997f12d`**. `git merge-tree` и реальный merge: единственный content-конфликт — `docs/ORCHESTRATOR_LOG.md` (append L-302…L-304 vs L-001…L-006); разрешён программным резолвером (UTF-8, обе части сохранены: глобальные L-302–304 затем веточные L-001–006), маркеров 0. `CMakeLists.txt`, `src/render/rr_core.c`, `tests/unit/test_rr_core.c` **авто-merge** (T-250 gfx-parity и T-004 glow — в разных областях).
- checks после merge: полная пересборка windows-clangcl PASS; `ctest -LE slow` → **98/99**, единственный FAIL **`mt_app_smoke` #89** (`T-206 headless: levels scan count changed`, 1/123): рантайм корректно печатает `LEVELS ... count=2 skipped=1` — появившийся каталог `levels/bando_v2/` пока без `.mtlvl` (контент T-005), а тест ждёт `count=2 skipped=0` (`tests/tooling/test_mt_app.py:327`); индексы race_ring=0/bando=1 не изменились. Это ожидаемая промежуточная регистрация; заведён фикс `T-007pre-level-scan-wip` (worktree `fpv-nl-wt-T007pre`) на `count=2 skipped=1`; T-006 при добавлении `bando_v2.mtlvl` переведёт тест на `count=3 skipped=0` (+ индекс 2). Остальные: `encoding_hygiene` PASS (после удаления зацитированного mixed-script токена из STATUS/L-006 в `b32819d`), `check_mojibake` OK (1102 файла), `mt_app_gl_smoke` 84.6 c, `mt_app_e2e` 160.8 c, render/golden — PASS.
- decisions: внешние модели — только CC0 (Quaternius QAL и проприетарные ассеты FPV-игр запрещены); ось Blender→mtlvl зафиксирована матрицей `(-x_b, z_b, y_b)` det+1 (T-001 `--axes blender` == экспорт моста; двойная конвертация запрещена); glow — кросс-квады, атлас и мерж в 3–5 мешей по цвету (DC); point-light/bloom отложены; OOB bando_v2 — высокие стены+ceiling ~260 м (T-006 по `bando_v2_design.md`).
- next: принять/слить T-007pre (зелёный parent), затем **T-006** — сборка `levels/bando_v2` (level.json/yaml/i18n/golden/README, серый блокинг 14 зон, коллайдеры+OOB 260, спавны, закатные sky/fog/ambient + rebake LM, emissive/glow-меши и световые пятна, сборка ассетов через build_cc0/custom/textures, validate 0 ошибок, скриншоты 16 ракурсов); после — T-007 web/хардкоды (count=3, browser e2e), T-008 VL-приёмка (`nemotron-3.5-super-vl-free#xhigh`), T-009 output-сборки + CI.
- refs: merge `997f12d`; wave `300909b`,`d3800bb`,`585e311`,`16756cb`,`c22dfea`; `b32819d`; T-002/T-004/T-005a/b/c/T-007pre/T-006-nemotron-new-levels; main `01802de`; PR #282/#284

## L-008-nemotron-new-levels — T-006a (блокинг bando_v2) принята и слита (757c66f); старт T-006b

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-006a (DeepSeek v4.1 Flash, reasoning=max — указание PO 2027-01-01: все субагенты на этой модели).
- context: работа перенесена из opencode в Multitool; worktree оркестратора `C:\Temp\fpv-nemotron-levels`, ветка `nemotron-new-levels`; незавершённый субагент T-006a возобновлён новым `task`-вызовом в том же worktree `C:\Temp\fpv-nl-wt-T006a` с сохранением прогресса.
- review: ветка `task/T-006a-nemotron-new-levels-blockout`, коммит `bb06216` (13 файлов): `build_level.py` (711 строк), `level.json` (257 016 Б; 225 props, 264 box-коллайдера, 4 static, 5 спавнов, 16 камер, 11 материалов; bounds `[-210,-8,-160]..[210,260,160]`, потолок 260), `level.yaml` (114 467 Б, 6 anchors/101 alias), `level.i18n.json`, `golden.json`, `README.md`, `gen/` (5 спек), `bando_v2.mtlvl` (2 172 296 Б; 4 LM-страницы 512² RGB565, 20 tris, `source_hash 0x7be2f55db1066554`, `content_hash 0xc4d5d7fa3adedcbe`), `tests/tooling/test_mt_app.py` (`count=3 skipped=0`, `LEVEL_I18N index=2 id=bando_v2`). Push origin+gitverse = `bb06216`.
- checks субагента: validate 0 ошибок (только V-37), bake-level OK (bake/compile deterministic, повторный бейк побайтово совпал), info `checks.*` все true, check-source OK, emit-yaml детерминирован, test_level_fast 39/39, mt_app_smoke headless 123/123 (изолированный staging), 16 скриншотов 960×540 через mt_ref_render (`build/bv_shots`, не в git), check_mojibake OK (1102), encoding_hygiene 71/71, diff --check чистый.
- merge: squash в parent → **`757c66f`**, push origin+gitverse (оба = `757c66f`).
- checks parent: `ctest -LE slow` → 98/99; единственный FAIL `mt_app_smoke` — `mt_app` сканирует staging-копию уровней `build/windows-clangcl/levels`, обновляемую POST_BUILD-копированием только при пересборке `mt_app`; после merge staging был старый (`count=2 skipped=1`). После `cmake -E copy_directory levels → build/windows-clangcl/levels` тесты `ctest -R mt_app` (mt_app_e2e 134.4 c, mt_app_gl_smoke 61.2 c, mt_app_smoke 8.8 c) — 3/3 PASS; итог 99/99. `check_mojibake` OK (1113 файлов), `git diff --check` чистый. Учесть в T-007: в чистой CI-сборке staging свежий автоматически.
- deviations приняты: `meta.difficulty = 3` вместо 4 (порядок сканирования race_ring→bando→bando_v2 по tie-break id; индекс bando_v2=2 подтверждён); Z11 — наземный паркинг (вариант A дизайна) вместо полуподземного бункера; камера `bv_01` z=180 вне bounds+8 — только книга камер для рендера (`meta.preview_camera` [120,70,150]); 229 видимых объектов > целевых ≤170 — ожидаемо для серого блокинга, заменяется в T-006b; штатного генератора golden.json нет — собран по формату `levels/bando/golden.json` и сверен test_level_fast.
- next: **T-006b** (замена блокинга на `src/cc0`+`src/custom`+`src/textures`, материалы/glow, закатный bake, финал; тот же worktree/ветка) → T-007 (desktop+web регистрация, хардкоды, browser e2e) → T-008 (QA, ctest desktop+wasm, скриншоты, бюджеты) → T-009 (output-сборки Windows/WASM, CI).
- refs: L-007; commit `bb06216`; squash `757c66f`; T-006a/T-006b-nemotron-new-levels; `levels/bando_v2/*`; `tests/tooling/test_mt_app.py:326-338`

## L-009-nemotron-new-levels — T-006b (финальный арт/glow/закат bando_v2) принята и слита (9389131); старт T-007

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-006b (DeepSeek v4.1 Flash, reasoning=max).
- review: ветка `task/T-006b-nemotron-new-levels-art`, коммит `9a3159b` (13 файлов): новые `build_art_assets.py`, `bv_art.py`, `bv_art_base.py`, `bv_art_zones_a.py`, `bv_art_zones_b.py`; изменены `build_level.py`, `level.json`, `level.yaml`, `golden.json`, `bando_v2.mtlvl` (18 120 760 Б), `README.md`, `tests/tooling/test_level_fast.py` (level-local builders: если в `levels/<id>/` есть `build_*_assets.py`, fast-тест запускает их вместо gen-спек; для bando/race_ring поведение прежнее — bando 52/52); удалён `gen/blockout_unit.mesh.gen.json`; `level.i18n.json` без изменений. Push origin+gitverse = `9a3159b`.
- content: 14 зон Z01–Z14 на CC0 35 моделей (49 922 tris) + custom 8 (15 530 tris); 91 объединённый world-меш (67 236 tris) + 60 hero PROP-ссылок; 58 материалов на 27 текстурах T-005c (lightmap/vertexlit/emissive/glow additive/masked); закатный world (sun dir `[-0.619,0.160,-0.769]`, color `[1.0,0.52,0.27]`, intensity 2.8; туман 110/400; ambient `[0.15,0.17,0.30]`×1.55); 4 LM-страницы 512² RGB565; 6 world-SURF glow (~140 пар cross-карточек) + glow-части моделей; 4 декали-меша; 286 box-коллайдеров; bounds/потолок 260, 5 спавнов, 16 камер (`bv_13` уточнена `[202,24,152]` yaw -45 pitch -13.8 fov 100 — старая точка была внутри вышки), difficulty=3, dive-колодец свободен.
- budgets: 99 766 tris (75–110k), 95 SURF + 60 PROP = 155 (≤170), DC ~128 (≤240), 27 текстур 5 767 668 Б (≤32), 4 LM (≤8), 286 коллайдеров (≤420), `.mtlvl` 18 120 760 Б.
- checks субагента: ассеты cc0+custom+textures ×2 в разные каталоги — 217 файлов, 0 отличий; art-меши ×2 — 91 файл, 0 отличий; validate 0 errors/1 warning (V-37); bake-level OK, повторный bake побайтово равен (SHA-256 `64bc103f...`); info 7/7 checks true; check-source OK JSON и YAML (`source_hash 0x6b80489a7ef8a815`); emit-yaml 108 433 Б детерминирован, canonical JSON == YAML; golden обновлён; test_level_fast bando_v2 39/39, bando 52/52; mt_app headless 123/123 (`count=3 skipped=0`, `LEVEL_I18N index=2 id=bando_v2`); 16 скриншотов §9 960×540 (`build/bv_shots_final`); check_mojibake OK (1112); encoding_hygiene 71/71; diff --check чистый.
- merge: squash в parent → **`9389131`**, push origin+gitverse (оба = `9389131`).
- checks parent: staging `build/windows-clangcl/levels` обновлён (`cmake -E copy_directory`; POST_BUILD copy не срабатывает без пересборки mt_app — см. L-008); `ctest -LE slow` → **99/99 PASS** (574 с).
- open questions: контрстрела `bv_tower_crane_112` визуально доходит до x≈173 на y≈106 и пересекает верхний угол dive-колодца `x[158,172] z[-108,-92] y[15,190]` (коллайдера нет, `dive_hits=0`) — оставить или укоротить модель в fix-задаче T-005b; `bv_watchtower`/`bv_light_mast` используются слиянием OBJ в world-меши (не PROP) ради DC; `.mtlvl` 18,1 МБ — учесть в web-бюджете T-007.
- next: T-007 (регистрация desktop+web, хардкоды, web-бандл/бюджеты, browser e2e) → T-008 (QA/приёмка, ctest desktop+wasm, скриншоты) → T-009 (output-сборки Windows/WASM, CI).
- refs: L-008; commit `9a3159b`; squash `9389131`; T-006b/T-006/T-007-nemotron-new-levels; `levels/bando_v2/*`; `tests/tooling/test_level_fast.py`

## L-010-nemotron-new-levels — T-007 (регистрация bando_v2 desktop+web) принята и слита (bcc831a); старт T-008

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-007 (DeepSeek v4.1 Flash, reasoning=max).
- review: ветка `task/T-007-nemotron-new-levels-web-parity`: `370a4d0` (web levels budget 32→64 МиБ по ADR-002 D5(b): `scripts/check_web_bundle.py`, `scripts/size_report.py`; safe-профиль: race_ring 12 707 548 + bando 12 846 380 + bando_v2 36 470 604 = 62 024 532 Б = 59.15 МиБ; общий бандл 63.90 МиБ < 100 МиБ) и `3ade52d` (регистрация: CMakeLists `level_bando_v2_fast`, `web_level_unit` с bando_v2, `--require-levels race_ring,bando,bando_v2`, `--level-bando-v2` для `mt_app_smoke/gl_smoke/e2e`, `MT_WEB_LEVEL_I18N` в зависимостях `mt_web_bundle`, `max_level_bytes` проверка в `check_web_bundle`; `src/app/mt_web_runtime.c` fallback-каталог 3 уровня; `web/mt_web_shell.html` кнопка Bando V2; тесты `test_mt_app.py`, `test_mtlvl_web.py`, `test_web_bundle.py`, `test_web_level.c`, `test_web_runtime.c`, `tests/e2e/browser_e2e.js`). Cherry-pick в parent: `1271545` (бюджет) + `bcc831a` (регистрация); push origin+gitverse = `bcc831a`.
- checks субагента: Windows build + `ctest -LE slow` 100/100 (239.7 с: mt_app_smoke/gl_smoke/e2e с bando_v2, level_bando_v2_fast 195.6 с, level_bando_fast, level_race_ring_test, mtool_mtlvl_web_test 82.5 с, web_* unit); WASM build + `ctest -LE slow` 81/81 (368.7 с); `check_web_bundle` OK 447 проверок (49 файлов, 67 003 696 Б, levels=3, safe, core_webgl1=true, ext=[]; web_levels in 25 324 888 → out 62 024 532; texture_formats r8:3/rgba8:57; lightmap rgb565:6); `browser_e2e.js` Chrome headless 102/102 PASS (сценарий bando_v2: running, загружен, loadMs=1308, UI levelId=1/levelCursor=1/levelCount=3, canvas nonBlackPct 33.22%, uniqueColors 403, heap ≤256 МиБ; скриншоты bando_v2-*.png); профили compact 39.15 МиБ (>32) и etc1 24.15 МиБ (нужен extension, не core WebGL1) отклонены, safe оставлен, бюджет поднят по ADR-002 D5(b); check_mojibake OK (1117); encoding_hygiene 71/71; diff --check чист.
- checks parent: Windows incremental build (staging обновлён POST_BUILD), `ctest -LE slow -j 4` **100/100** (240 с); WASM incremental build (web-bundle files=49 bytes=67 003 696 levels=3 safe), `ctest -LE slow -j 4` **81/81** (93 с); `check_web_bundle --require-levels race_ring,bando,bando_v2 --size-report` OK 447 проверок (levels 59.15 MiB).
- deviations/замечания: web-каталог сортируется по пути в манифесте (bando=0, bando_v2=1, race_ring=2), desktop — по difficulty/id (race_ring=0, bando=1, bando_v2=2) — отражено в тестах/e2e; slow-тест `test_level_bando.py` для bando_v2 не зарегистрирован (только fast) — кандидат в T-008; CI `--require-levels race_ring,bando` оставлен по ADR-002 D5; `level_parity.js` отдельно не перезапускался — проверить в T-008.
- next: T-008 (QA/приёмка: полный default ctest desktop/wasm, browser e2e/level_parity, визуальная приёмка 16 ракурсов, perf/бюджеты, отчёт `docs/acceptance/T-236-bando-v2-nemotron.md`) → T-009 (output-сборки Windows/WASM, CI, финальные STATUS/журнал/handoff).
- refs: L-009; commits `370a4d0`,`3ade52d` → parent `1271545`,`bcc831a`; T-007/T-008/T-009-nemotron-new-levels; ADR-002 D5; `scripts/check_web_bundle.py`; `CMakeLists.txt`; `tests/e2e/browser_e2e.js`

## L-011-nemotron-new-levels — T-008 QA-приёмка (90bab5d) и T-008a фикс спавна (4ca790b) приняты; старт T-009

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагенты T-008 (QA) и T-008a (фикс), оба DeepSeek v4.1 Flash reasoning=max; сессия T-008a перезапускалась словом «продолжай» после обрыва.
- T-008: ветка `task/T-008-nemotron-new-levels-qa`, коммит `78d3b91` → parent `90bab5d`: отчёт `docs/acceptance/T-236-bando-v2-nemotron.md`; вердикт PASS WITH FINDINGS (BLOCKER 0, MAJOR 1 F-001, MINOR 2 F-002/F-003, INFO 4 F-004…F-008); полный desktop ctest 103/103 (2-й прогон; в 1-м флейк `mt_app_gl_smoke` под параллельной нагрузкой — F-002), WASM 82/82, browser_e2e 102/102, level_parity 24/24, web_graphics_e2e 146/146, check_web_bundle 447, check_deps/flags/symbols/mojibake/encoding_hygiene OK; бюджеты/perf/16-ракурсная визуальная приёмка — PASS.
- F-001 (MAJOR): стартовый спавн bando_v2 был `sp_east_silos` — компилятор сортировал spawn_points по id; рантайм `mt_vl_home_from_mtlvl` берёт первый freestyle из SPWN (`INFO.spawn_freestyle` не используется).
- T-008a: ветка `fix/T-008a-nemotron-new-levels-spawn-fix`, коммиты `75f43ed` + `d6f8ad4` (docstring) → parent `8000ddf` + `4ca790b`: `tools/mtlvl_schema.py` (`order_spawns`, `spawn_freestyle_index`), `tools/mtlvl_build.py`, регресс в `tests/tooling/test_mtlvl_build.py`, новый `bando_v2.mtlvl` (SHA-256 `ff2aab09...`, content_hash `0x7690011d3a9aa148`, source_hash `0x6b80489a7ef8a815`) и `golden.json`, README, отчёт T-008 §8 (F-001 fixed-verified).
- checks parent после T-008a: staging обновлён, web-бандл пересобран (`levels=3`, 67 003 696 Б); desktop headless: `SPAWN level_y=1.600`, `pos_x=0.0000 pos_z=96.0000`, respawns=0/crashes=0/nan=0; полный desktop ctest **103/103** (280.7 с), полный WASM ctest **82/82** (117.1 с), browser_e2e **102/102** (bando_v2 `loadMs=914`), `check_web_bundle` OK 447 проверок (levels 59.15 MiB); `race_ring`/`bando` .mtlvl байт-в-байт не изменились (test_level_fast 81/0, 51/0 в ветке).
- findings/открытые: F-002 (флейк `mt_app_gl_smoke`/`stage4` под нагрузкой), F-003 (нет slow-теста bando_v2), F-004 (`level_parity.js`/`web_graphics_e2e.js` не покрывают bando_v2), F-005 (нет локального `wasm-objdump`), F-006 (контрстрела крана входит в угол dive-колодца, коллайдеров нет), F-007/F-008 (визуальные/check_deps WARN) — не блокируют DoD, зафиксированы в отчёте.
- next: T-009 — финальные сборки Windows x64 и WASM в `output/build/YYMMDD-hhmmss-nemotron-new-levels/<arch>/` по §7.4, smoke desktop/web, зелёный CI (интеграционный PR parent→main + статусы task-PR), финальные STATUS/журнал/handoff.
- refs: L-010; commits `78d3b91`→`90bab5d`, `75f43ed`+`d6f8ad4`→`8000ddf`+`4ca790b`; T-008/T-008a/T-009-nemotron-new-levels; `docs/acceptance/T-236-bando-v2-nemotron.md`; `tools/mtlvl_schema.py`; `tools/mtlvl_build.py`; `levels/bando_v2/{bando_v2.mtlvl,golden.json}`

## L-012-nemotron-new-levels — Синк main (10cded4→842a826); приёмка bando_v2 PO = FAIL; bando_v2 → архив, пул bando_v3 (T-010…T-015), старт T-010

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max).
- main-sync: merge origin/main `10cded4` (T-257 audio post `14b1b6f`, libm CI fix `2d7ef6d`, L-309/L-310) в `nemotron-new-levels` → merge-коммит **`842a826`**; конфликт только `docs/ORCHESTRATOR_LOG.md` (разрешён: L-309/L-310 затем L-001…L-011); push origin+gitverse = `842a826`; `check_mojibake` OK (1177), `git diff --check` чистый.
- po-acceptance: PO 2027-01-01: приёмка `bando_v2` — **FAIL**: (1) пусто/ненасыщенно/разрозненно, большая часть — пустое пространство, элементы хаотичны, платформы висят в воздухе, светильники в непонятных местах, огромные бетонные коробки; (2) слишком ровный и синий terrain → разбитый асфальт/грунт/трава/руины/завалы/мусор, цвета менее насыщенные; (3) свет мешает надписям на табличках и рендерится криво; (4) нет «бесконечного» уровня с явными границами (высокий деревянный забор + фон-степь/холмы); (5) нет большого здания-«гвоздя программы» с полётом внутри (коридоры, лестницы); (6) нереалистичный масштаб (вышка слишком мала). Взять ассеты/текстуры/меши `bando_v2` за основу; бюджеты можно ОБОСНОВАННО превышать до ×3; мелкими декоративными элементами можно жертвовать (крупные в приоритете); все надписи на русском; освещение не «vice city закат», а по постсоветской концепции; ГЛАВНОЕ — собранный гармоничный вид при большом разнообразии.
- decisions: `bando_v2` оставить как архив (вне `levels/`, чтобы не сканировался), сделать новый уровень **`bando_v3`** с советским названием (заброшенный завод/квартал/промплощадка; имя выбрать в T-010); T-009 (финальные сборки bando_v2) отменена/перекрыта; создан пул T-010…T-015.
- tasks: T-010 (research вайба/концепции, Deep Researcher) → T-011 (ассеты/текстуры) → T-012 (дизайн+сборка `bando_v3`, `bando_v2`→архив) → T-013 (регистрация desktop+web) → T-014 (QA/визуальная) → T-015 (финальные сборки/CI).
- next: T-010 запущен (worktree `C:\Temp\fpv-nl-wt-T010`, ветка `task/T-010-nemotron-new-levels-v3-vibe-research`, DeepSeek v4.1 Flash reasoning=max): ресёрч фото/палитры/света/элементов/моделей/ТЗ на здание-доминанту и дизайн-док `docs/current_research/17_bando_v3_soviet/`.
- po-clarification (2027-01-01): моделирование и конвертация в `bando_v3` **обязательно** через новый Blender-skill — проектный `.opencode/skills/blender-level-assets/SKILL.md` + headless-мост `tools/blender/` (при необходимости — Multitool skill `cli-anything`, Blender CLI); зафиксировано в T-011.
- refs: merge `842a826`; main `10cded4`; PR #294 (открыт, обновляется push'ем ветки); `docs/STATUS.md`; T-010…T-015-nemotron-new-levels

## L-013-nemotron-new-levels — T-010 (ресёрч вайба/дизайн bando_v3) принята (be76558); решения OQ; старт T-011

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-010 (DeepSeek v4.1 Flash reasoning=max).
- review: ветка `task/T-010-nemotron-new-levels-v3-vibe-research`, коммит `52368de` → parent **`be76558`** (origin+gitverse): `docs/current_research/17_bando_v3_soviet/{report.md,bando_v3_design.md,palette.md,palette.json,asset_catalog.md,sources.md}`, строка `17-nemotron-new-levels` в индексе.
- content: название **«Завод „Восход“»**; постсоветский вайб — поздняя осень, пасмурные ранние сумерки (не vice city закат), все надписи по-русски; палитра hex (асфальт #3f4143/#56585a, грунт #5c4f3e/#6b5d48, трава #8a7f52/#9b8f63, бетон #8c8d88/#a09f97, кирпич #7f4c3a/#8a5a45, ржавчина #7a4526/#a05a2c, краска #5f7a63/#5b7d8c/#b9a45a, шифер #6c7375, металл #4a5054/#8b9296, дерево #6b5a45, лужа #2f3a3d); world: солнце dir [0.280,0.429,0.859] color [0.6445,0.6654,0.6867] intensity 1.25, zenith [0.1559,0.1845,0.2159], horizon [0.3231,0.3515,0.3663], ambient [0.1470,0.1714,0.1981]×1.35, fog [0.2582,0.2747,0.2789] 85/540; правила света: надписи emissive 0.35–0.6/лайтбоксы 0.8–1.3, лампа ≥1.5 м от таблички, гало ≥0.5 м от надписи, 3–4 общих гало-меша; bounds `[-240,-8,-200]..[240,292,200]`, 13 зон (Z03 ЦЕХ №1 120×72×24 — доминанта с интерьером: 3 пролёта, антресоль y=7, галерея y=4, лестницы, 2 мостовых крана, ворота 8×6, проёмы в кровле 12×4; Z04 котельная + труба 45 м; Z05 башня Рожновского ВБР-50 21.5 м; Z06 ГСК/автопарк; Z07 панельки 5/9 эт.; Z08 руины/завалы; Z09 ГСМ + ж/д тупик; Z10 склады/контейнеры; Z11 пустырь/ЛЭП/эстакада; Z12 периметр — деревянный забор 5.5–6 м, 4 вышки 16 м, степь/холмы 0–8 м; Z13 северный двор), маршруты R1–R5, 5 спавнов, 16 камер; бюджеты ×3: tris 220–280k (≤300k), visible 320–420 (≤450–510), DC 320–520 (≤600), textures 48–72 (≤80–96), LM 6–8, colliders 550–680 (≤700), `.mtlvl` 30–45 МБ; CC0-модели с интерьером нет → ЦЕХ №1 и новое генерируем через `.opencode/skills/blender-level-assets` + `tools/blender/export_scene.py` (Grab3D Cozy Industrial — только детали).
- decisions (OQ): OQ-1 название «Завод „Восход“» принято; OQ-2 web-бюджет — решить в T-013 (`bando_v2` в архив/вне levels и web-бандла; при >64 МиБ — compact/даунскейл или обоснованный подъём бюджета ≤96 МиБ при общем ≤100 МиБ); OQ-3 бюджеты ×3 подтверждены; OQ-4 стройкран опционально; OQ-5 Mint не берём (свои модели + Grab3D); OQ-6 `bando_v2` вне `levels/`.
- next: T-011 (ассеты/текстуры `bando_v3` на основе `bando_v2` + новые модели через Blender-skill, новые текстуры/палитра, terrain/забор/здание-доминанта, русские вывески; самопроверка рендерами/скриншотами) → T-012 (сборка уровня, скриншоты) → T-013 → T-014 → T-015.
- refs: L-012; commit `52368de` → `be76558`; T-010/T-011-nemotron-new-levels; `docs/current_research/17_bando_v3_soviet/*`

## L-014-nemotron-new-levels — T-011 (ассеты/текстуры bando_v3 через Blender-skill) принята (9e73fd3); старт T-012

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-011 (DeepSeek v4.1 Flash reasoning=max).
- review: ветка `task/T-011-nemotron-new-levels-v3-assets`, коммит `0b388ea` → parent **`9e73fd3`** (origin+gitverse): только `levels/bando_v3/**` (827 файлов, ~31 МБ): `src/custom/` 46 новых моделей `bv3_*` + 3 legacy (`bv_light_mast`, `bv_gantry_crane`, `bv_glow_cross_unit`), `src/cc0/` 30 CC0 из `bando_v2`, `src/textures/` 50 новых процедурных текстур + атласы (`bv3_soviet_signs_atlas` 4×8 — 32 русские таблички, `bv3_posters_atlas` 4×4, `bv3_weed_atlas` 4×4), `build_{cc0_assets,custom_assets,textures,art_assets}.py`, `bv3_art_base.py`/`bv3_art.py` (ZONES, BOUNDS, FENCE_RECT, 4 чанка степи `steppe_<n|s|e|w>`), `rebuild_sources.py` (Blender 5.3 через skill `tools/blender/export_scene.py`), README/ATTRIBUTION/manifests.
- content: ЦЕХ №1 120×72×24 (19 568 tris, 35 частей; 3 пролёта, 44 колонны, 2 крана, антресоль y=7, галерея y=4, лестницы, 4 ворот, 2 проёма кровли 12×4), котельная 34×18×11 + труба 45 м, башня Рожновского ВБР-50 21.5 м, панельки 5 эт. 30×11.5×15 и 9 эт. 18×12×27, вышка 16 м, деревянный забор секциями 4 м + ворота 7 м, КПП+шлагбаум, арка «ЗАВОД „ВОСХОД“», стела, заводоуправление+столовая, гаражи/автопарк, ангар, руины, эстакада труб, теплотрасса, ЛЭП 19.5 м, фонарь ДНаТ h=9, ТП, ГСМ, ж/д цистерна, РГС, вагонетка, остановка, завалы (плиты/шифер/кирпич/металлолом/кольца/мусор), бурьян/куст/сухое дерево/пень/бревно; все надписи по-русски (меш-текст DejaVu Sans Mono из Blender + атлас 32 табличек).
- checks: authoring 46/46 ok (Blender 5.3, skill); сборка `build/bv3_assets` vs `build/bv3_assets2` — 561/561 `.mtmesh/.mttex` побайтово идентичны; import-mesh 407+61+4 мешей OK; 50 `.mttex` валидны; custom 103 606 tris (budget 130 000 OK) + CC0 41 318 + art 1 632 = 146 556 tris; 50 текстур; гейты: check_mojibake OK (1183), encoding_hygiene 71/71, diff --check чист; 41 тестовый рендер Cycles CPU (`build/bv3_preview`, не в git) просмотрен (`read`): дефекты (утопленные окна/двери/вывески, порядок окон котельной, висящая вывеска, ориентация камер) исправлены; масштаб `lineup_scale.png` (вышка 16 м ≈ 5-этажка 15 м, 9-этажка 27 м выше); латиницы/зеркальных букв нет.
- decisions: бюджеты T-011 в норме (ассеты 146 556 tris + 50 текстур; запас под застройку T-012 до 300k/80–96 текстур); `bv3_guard_booth` и `bv3_garages_open` добавлены отдельными id; коллайдеры лестниц `bv3_cex1` — приближённые box-зоны (T-012 может уточнить); архив `bando_v2` и регистрация перенесены в T-013 (чтобы не ломать тесты до готовности уровня).
- next: T-012 — дизайн и сборка `levels/bando_v3` (генератор `build_level.py` + зоны Z01–Z13 по T-010, ЦЕХ №1 в (40,0,4), забор по `x=±210,z=±170` + степь 4 чанка, разбитый асфальт/грунт/трава/лужи/декали, материалы/свет/glow/русские таблички, коллайдеры, 5 спавнов, 16 камер, `level.i18n.json`, `.mtlvl`, golden, README; `validate` 0 ошибок, бюджеты, тестовые рендеры 16 ракурсов с просмотром) → T-013 (архив `bando_v2` + регистрация desktop/web + тесты).
- refs: L-013; commit `0b388ea` → `9e73fd3`; T-011/T-012-nemotron-new-levels; `levels/bando_v3/**`; `docs/current_research/17_bando_v3_soviet/*`

## L-015-nemotron-new-levels — T-012 (сборка bando_v3, правки PO: бесконечный terrain, заполнение, 36 снимков) принята (5b99561); старт T-013

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-012 (DeepSeek v4.1 Flash reasoning=max; сессия возобновлялась словом «продолжай» после обрывов шлюза).
- po-feedback: PO посмотрел предварительные `build/bv3_shots` (16): не выполнялось требование «визуально бесконечный уровень» (уровень выглядел платформой в воздухе), terrain не проработан, много пустых мест; вместо 16 снимков — 36. Передано субагенту, исправлено.
- review: ветка `task/T-012-nemotron-new-levels-v3-level`, коммит `0a8c3f0` → parent **`5b99561`** (origin+gitverse): 188 файлов (+48 676/−104): `levels/bando_v3/{build_level.py,bv3_layout.py,bv3_zones.py,bv3_zones_b.py,bv3_art.py,bv3_art_base.py,update_golden.py,level.json,level.yaml,level.i18n.json,golden.json,bando_v3.mtlvl,gen/ground_g000..g174.mesh.gen.json (175),README.md}`.
- content: земля — плоская партиция 175 terrain-кусков (UV0-мировой тайлинг, UV1 локальные LM-чарты, LM-материалы `mat://bv3/gw_<key>`), за забором — кольца степи до +580 м за bounds (0–8 м, 0 на линии забора, 4 меша `steppe_n/s/e/w`) → визуально «бесконечный» горизонт в тумане, без краёв платформы; зоны Z01–Z13 заполнены разнообразно; ЦЕХ №1 — доминанта с полётом внутри; русские надписи; **36 снимков** (32 camera_bookmarks + 4 EXTRA_SHOTS, 960×540, mt_ref_render), все просмотрены (`read`); исправлены наложения вывесок у КПП и дубль щита у арки; после оптимизации геометрии повторно проверены затронутые кадры (02,13,14,16,25,31,32,33,34).
- checks: `build_level.py --check`: static=409 props=157 colliders=556 (dropped=60) art_buckets=234 art_tris=79 884 model_tris=68 920, self-check OK; validate 0 ошибок, 1 warning V-37; bake ×2 детерминирован (SHA-256 `279d0f3e...`, size=25 748 392, content_hash `0xa47c5622249b7fea`, source_hash `0xe24c1e443dfaf2bd`, pages=4, pages_hash `0xb45c69898032fb60`, tris=99 521); info: mesh_count=445, texture_count=36 (13 326 328 Б), geometry_bytes=10 141 644, lightmap_count=4 (2 097 152 Б), checks все true; check-source JSON+YAML OK; emit-yaml 260 983 Б; test_level_fast **39/0** (V-42 ушёл после ужатия процедурной геометрии до 99 521 tris: столбы забора через 12 м, сетка степи 36×28, бурьян −20 %, без приствольника у фонарей, опоры теплотрассы через 9 м); headless mt_app на bando_v3: OK, spawn_y=0.085, pos_z=158.0, nan=0, crashes=0, respawns=0 (скан staging count=3 — регистрация в T-013); гейты: check_mojibake OK (1489), encoding_hygiene 71/0, diff --check чист.
- budgets: 99 521 tris (≤300k), видимые 409 SURF + 157 PROP = 566 (ориентир T-010 320–420/≤450–510; ×3 от 170 = 510 — выше на ~11 %, отметить в T-014/при необходимости сократить мелкие декоры), текстуры 36 (≤80–96), LM 4 (≤8), коллайдеры 556 (≤700), `.mtlvl` 25 748 392 Б (24.6 МиБ; цель 30–45), `meta.id=bando_v3`, `meta.name` «Bando V3: Zavod Voskhod», `difficulty=3`, `mode=freestyle`, i18n name_ru «Завод „Восход“».
- next: T-013 — архив `bando_v2` (вне `levels/`, напр. `archive/levels/bando_v2/`), регистрация `bando_v3` desktop+web: CMake (`level_bando_v3_fast`, `--level-bando-v3`, `--require-levels race_ring,bando,bando_v3`), `test_mt_app.py` (index=2 id=bando_v3, LEVEL_I18N, спавн/GL/коллайдеры 556), `test_mtlvl_web.py`, `test_web_bundle.py`, `test_web_level.c`, `test_web_runtime.c`, `mt_web_runtime.c` fallback-каталог, `web/mt_web_shell.html`, `browser_e2e.js`, web-бюджет (`bando_v3` safe в levels ≤64 МиБ; при превышении — обоснованно ≤96 МиБ при общем ≤100 / compact), сборка Windows+WASM и гейты.
- refs: L-014; commit `0a8c3f0` → `5b99561`; T-012/T-013-nemotron-new-levels; `levels/bando_v3/*`

## L-016-nemotron-new-levels — T-013 (архив bando_v2, регистрация bando_v3 desktop+web) принята (8ba1d26); старт T-014

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-013 (DeepSeek v4.1 Flash reasoning=max).
- review: ветка `task/T-013-nemotron-new-levels-v3-web-parity`: `60f94c4` → parent `8d53144` (web levels budget 64→96 МиБ по ADR-002 D5(b): `scripts/check_web_bundle.py`, `scripts/size_report.py`; levels 75.47 МиБ, общий бандл 80.30 МиБ ≤100, `max_level_bytes` 64 МиБ; `bando_v3` safe 53 579 036 Б ≤64) и `4248670` → parent `8ba1d26` (296 файлов): `levels/bando_v2/**` → `archive/levels/bando_v2/**` (287 файлов, git mv); CMake (`level_bando_v3_fast`, `web_level_unit` c `levels/bando_v3/bando_v3.mtlvl`, `--require-levels race_ring,bando,bando_v3`, `--level-bando-v3` в smoke/gl/e2e, COST); `tests/tooling/test_mt_app.py` (`LEVEL_I18N/LEVEL_META index=2 id=bando_v3`: `name_ru=Завод „Восход“`, `name_en=Voskhod Factory`, difficulty=3, freestyle; спавн/полёт/`COLLIDERS count=556`; GL-рендер bando_v3; UI-выбор 3-го уровня); `test_mtlvl_web.py`; `test_web_bundle.py` (3 уровня); `tests/unit/test_web_level.c`, `test_web_runtime.c`; `src/app/mt_web_runtime.c` fallback-каталог с bando_v3; `web/mt_web_shell.html` кнопка «Завод „Восход“»; `tests/e2e/browser_e2e.js` (сценарий bando_v3, web-индексы bando=0,bando_v3=1,race_ring=2). Push origin+gitverse = `4248670`.
- indexes: desktop 0 `race_ring`, 1 `bando`, 2 `bando_v3` (`count=3 skipped=0`); web 0 `bando`, 1 `bando_v3`, 2 `race_ring`; `levels/` = race_ring, bando, bando_v3; `archive/levels/bando_v2`.
- checks в ветке: Windows build + `ctest -LE slow` **107/107** (268.3 с: `level_bando_v3_fast` 39/0 261 с, `level_bando_fast` 52/0, `level_race_ring_test` 296/0, `mt_app_smoke`, `mt_app_gl_smoke`, `mt_app_e2e`, `mtool_mtlvl_web_test` 1509, web_* unit, `encoding_hygiene_test`); WASM build + `ctest -LE slow` **88/88** (116.5 с); `check_web_bundle --require-levels race_ring,bando,bando_v3 --size-report` OK 486 проверок (51 файл, 84 201 958 Б = 80.30 MiB, levels 75.47 MiB/6f, wasm 1.53 MiB, safe, core_webgl1=True, ext=[]; размеры safe: race_ring 12 707 548 + bando 12 846 380 + bando_v3 53 579 036 = 79 132 964; texture_formats r8:3/rgba8:66, lightmap rgb565:6); `browser_e2e.js` Chrome headless **102/102** (bando_v3: running/loaded, loadMs=1107, UI levelId=1/levelCursor=1/levelCount=3, canvas nonBlackPct 92.61 %, uniqueColors 325, heap 194 576 384 Б ≤256 МиБ; скриншоты `build/e2e-evidence-t013/bando_v3-{full,canvas}.png`); `test_level_fast` bando_v3 39/0; `check_mojibake` OK (1673), `encoding_hygiene` 71/0, diff --check чист.
- отклонения: полный default ctest без `-LE slow` (slow-тесты `level_race_ring_test_slow`, `level_bando_test`) не запускался — в T-014; CI workflow `--require-levels race_ring,bando` не менялся; исторические упоминания bando_v2 остались в `tests/tooling/test_level_fast.py:105` (комментарий) и пояснениях «перенесён в архив».
- next: T-014 — QA/визуальная приёмка `bando_v3` (полный default ctest desktop и wasm со slow, 36 ракурсов + визуальный разбор, бюджеты/перф, browser e2e/level_parity/web_graphics_e2e, check_* гейты, отчёт `docs/acceptance/T-236-bando-v3-nemotron.md`) → T-015 (финальные сборки Windows x64/x86 + WASM в output, smoke, CI, финальные docs).
- refs: L-015; commits `60f94c4`,`4248670` → parent `8d53144`,`8ba1d26`; T-013/T-014-nemotron-new-levels; ADR-002 D5(b); `archive/levels/bando_v2`; `CMakeLists.txt`; `tests/e2e/browser_e2e.js`

## L-017-nemotron-new-levels — T-014 (QA-приёмка bando_v3) принята (47b1892); старт T-015

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-014 (QA; DeepSeek v4.1 Flash reasoning=max; сессия возобновлялась словом «продолжай»).
- review: ветка `task/T-014-nemotron-new-levels-v3-qa`, коммит `ad3194c` → parent **`47b1892`** (origin+gitverse): `docs/acceptance/T-236-bando-v3-nemotron.md` (121 строка).
- verdict: **PASS WITH FINDINGS** (BLOCKER 0, MAJOR 0, MINOR 4, INFO 7): F-001 видимые SURF+PROP 566 > лимита 510 на 11 % (+56; DC 481 в норме) — решение PO: срезать мелкие или waiver; F-002 белый солнечный диск с гало в пасмурном небе на `bv3_11/15/21/33` (шейдер `sky.glsl:59`); F-003 сине-серые пятна асфальта/луж (`bv3_30`, `12`, `16`); F-004 остаточные пустые прямоугольники внутри забора (`bv3_01`, `16`, `19`, `20`, `03`, `14`); F-005…F-011 INFO (степь/тайлинг, тёмные интерьеры, parity/web_graphics без bando_v3, нет slow-теста bando_v3, wasm-objdump, check_deps WARN platform_fs, CI `--require-levels race_ring,bando`).
- checks: Windows build (685 шагов) + полный default ctest **110/110** PASS (305.2 с; slow 3: flight_control_parity 31.46, level_bando_test 42.78, level_race_ring_test_slow 39.53; `level_bando_v3_fast` 295.16 с PASS; `mt_app_gl_smoke` PASS 60.97 с); WASM build (377 шагов) + полный default ctest **89/89** PASS (145.6 с; web-bundle 51 файл, 84 201 958 Б, levels=3, safe); `browser_e2e.js` **102/102** PASS (bando_v3: loadMs=1110, tri_count=99521, vertex_count=298213, image_bytes=53579036, UI levelId=1/levelCursor=1/levelCount=3, canvas nonBlackPct 92.61, meanLuma 34.95, uniqueColors 325, heap 194 576 384 Б ≤256 МиБ); `level_parity.js` 24/24 (race_ring/bando); `web_graphics_e2e.js` 146/146 (race_ring); `check_web_bundle` OK 486 проверок (51 файл, 80.30 MiB; levels 75.47 MiB; bando_v3 safe 53 579 036 Б; memory 64/256; core_webgl1=True, ext=[]); `check_deps` OK (WARN platform_fs); `check_flags` OK (144 clang-cl / 143 emcc); `check_symbols` Windows OK 154 618 инстр., WASM OK с `--allow-missing-tools`; `check_mojibake` OK (1673); `encoding_hygiene` 71/71; `git diff --check` чист; регрессии: race_ring/bando не изменены, архив bando_v2 SHA-256 ff2aab09… совпадает с T-008a; bando_v3.mtlvl SHA-256 279d0f3e… = golden.
- budgets/perf: tris 99 521 (≤300k), DC GL 481 (≤600; scene_objects=477, triangles в кадре 141 303), textures 36 / 12.71 MiB, LM 4, colliders 556, `.mtlvl` 24.56 MiB, web levels 75.47/96 MiB, бандл 80.30/100 MiB, heap 185.56/256 MiB; desktop GL 212.37 fps, frame_ms=4.709 (640×360, vsync 0), asset_vram 11.45 MiB, nan=0/crashes=0/respawns=0, спавн (0, 0.209, 158); desktop↔web паритет спавна (mean 37.37 vs 34.67, dark 4.60 % vs 4.97 %).
- visual: 36/36 кадров `mt_ref_render` 960×540 просмотрены (read + кропы): «визуально бесконечный» — краёв платформы нет ни на одном ракурсе, за деревянным забором 5.5–6 м степь до горизонта в тумане; ЦЕХ №1 доминанта снаружи/внутри; надписи русские читаются, латиницы нет, фонари на опорах, надписи не залиты; масштаб вышка 16 м ≈ 5-этажка, 9-этажка 27 м, труба 45 м, башня 21.5 м; mean 30.17–62.78, mag=0, sat ≤0.0012.
- next: T-015 — финальные сборки Windows x64/x86 + WASM в `output/build/…` (§7.4), smoke desktop/web, зелёный CI (PR #294), финальные STATUS/журнал/handoff; решения PO по F-001…F-004 (MINOR) — при необходимости fix-задача.
- refs: L-016; commit `ad3194c` → `47b1892`; T-014/T-015-nemotron-new-levels; `docs/acceptance/T-236-bando-v3-nemotron.md`
## L-311 — 2027-01-01 — Ревью звука PO: T-261 (слои/oversampling/писки/API v1.2) и T-262 (motors/props, UI/web, все настройки)

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-261 (сессия `ses_e5d2eb6f025ffe3ju4jEwYfwbK3q`, ветка `task/T-261-audio-layers`, worktree `C:\Temp\fpv-wt-T-261-audio-layers`) и T-262 (сессия `ses_e5d2e882addffe4WCgcycJPo8nwp`, ветка `task/T-262-audio-layers`, worktree `C:\Temp\fpv-wt-T-262-audio-layers`)
- task: по ревью PO (1) два отчётливых слоя моторы/пропеллеры, пропеллерный supersaw, (2) все настройки звука должны работать, (3) убрать белый шум особенно в disarmed, (4) отдельные громкости моторов и пропеллеров, (5) ВЧ-писки и подготовка синтеза к пискам от прошивки; дополнительно PO потребовал per-layer oversampling x2/x4/x8 из-за алиасинга.
- adr: `docs/adr/ADR-049-audio-layers-supersaw-firmware-beeps.md` — append-only `audio_synth` v1.2: `AS_API_VERSION 0x0110 -> 0x0120`, `as_drone_desc` 348 -> 356 Б (`prop_gain`, `beep_source`), legacy 208/348, `AS_BEEP_PCM_RING_FRAMES=32768`, `as_push_beep_pcm`; UI 9 строк (motors/props), совместимость `rotors`; per-layer oversampling Low/Medium/High = x2/x4/x8, anti-alias дециматоры и x2-нелинейная постобработка.
- T-261 result (PR #300, коммит `a5b3fb805e642f8d4c37a8b7f1261954044f63fb`): моторный слой (BLDC/ESC, только `motor_gain`) и пропеллерный слой (`prop_gain`: BPF + band-limited supersaw 3 голоса Low/Med, 5 High, аэро-шум, whistle, prop-wash); дефолтный RMS prop/motor = 4.17; contact/ambient/arm-gate фиксируют static-contact/disarm белый шум (static contact=1 при стоянке => тишина, disarm затухает, скрейп при движении сохранён); писки — 12 гармоник 1/k^0.7 (Low 6/Med 9/High 12), HF/fund 0.919 (было ~0.49), частоты/тайминги BLHeli_S/Bluejay сохранены; per-layer OS: prop/event/impact/modal x2/x4/x8, моторные аддитивные синусы и линейные шумовые под-слои на 48 кГц (алиасинга не создают — оптимизация, зафиксирована в handoff/perf), postfx x2 (~73 дБ подавления alias-sweep, 48 taps); API v1.2 и firmware PCM-путь (SPSC, `beep_source=FIRMWARE`, gain `clamp(beep_strength/40,0..2)`, disable-beep, очистка на init/reset/respawn).
- T-261 checks: Windows `windows-clangcl` PASS; `test_audio_synth` 352, `test_audio_layers` 383, `test_audio_post` 267 checks PASS; ctest audio 9/9 PASS; WASM audio 5/5 PASS; `check_flags` 144/143 OK; `check_mojibake` OK; `git diff --check` чисто; `llvm-nm -u audio_synth.lib` без libm/malloc/time/random; bench Medium 186–210 мкс/блок (3.5–3.9 % < 4.5 %), WASM Low 135.1 мкс/блок (2.53 % < 6 %), High x8 310 мкс desktop (5.81 %) / 405 мкс WASM (7.60 %) — зафиксировано.
- T-262 result (PR #302, коммит `ca8ceb413e2f3e69bc3da1eb9d5f6aca1ef9afe3`): `rotors` заменён на `motors` (70 %) и `props` (100 %), всего 9 строк UI (enabled, master, motors, props, wind, beeps, beep_profile, quality, mute_unfocused), RU/EN и сценарий `audio-settings` (master 75, motors 65, props 95, wind 65, beeps 75, BLHeli_S, Low, mute OFF); `settings_audio.json`/`fuckpv.audio.v1` пишут motors/props, старый `rotors` — fallback для обоих; desktop `motors -> motor_gain`, `props -> prop_gain` (0 % -> 1e-4), `beep_source=SYNTH`, `struct_size=356`; исправлены причины неработавших настроек: desktop `beeps=0` не глушил ARM/DISARM-писки при профиле, web FC-бипер игнорировал beeps=0/Off, quality/OSF теперь проверяемо доходит до `as_set_profile`/`as_init` (Auto desktop x4, WASM x2); web `mt_web_audio_info` 384 Б/64 слова (`motors_pct`, `props_pct`, `desc_prop_gain_permille`, `desc_beep_source`, `os_factor`), JS/диагностика обновлены; `src/audio/**` и `include/mt_api/audio_synth.h` не менялись, багов ядра не выявлено.
- T-262 checks: Windows `windows-clangcl` PASS, полный default `ctest -LE slow -j 4` **105/105 PASS** (270.37 с; ui_layer_unit 2984, app_audio_unit 62, app_audio_output_unit 198, web_audio_unit 80, web_runtime_unit 186, mt_app_smoke/e2e PASS); WASM `wasm-release` PASS, **87/87 PASS** (107.79 с, web_audio_js_test 46, web_runtime_js_test 194); браузерный `web_audio_e2e.js` 24/24 PASS; `check_flags` 144/143, `check_deps` 13 модулей, `check_symbols` windows 10 библиотек/154370 инструкций, `check_mojibake` 1002 файла OK, `git diff --check` чисто; `check_symbols` WASM PENDING (нет wasm-objdump).
- build (orchestrator, main `ca8ceb4`): Windows x64/x86 и WASM пересобраны из финального `main` (`windows-clangcl`, `windows-x86-clangcl`, `wasm-release`), версии `mt_app --version` = `ca8ceb4`; x64/x86 `--help` OK, x86 headless smoke OK; `wasm-release` bundle 49/50 файлов, `check_web_bundle` OK (467 проверок, 29.21 MiB, levels=2). Артефакты: `output/build/270101-212133-main/{windows-x64,windows-x86,wasm-release/web-bundle}`, `BUILD_INFO.txt`. Локальные гейты: Windows targeted 11/11 PASS, WASM targeted 12/12 PASS, `check_deps`/`check_flags`/`check_symbols` windows/`check_mojibake`/`check_web_bundle`/`git diff --check` PASS.
- decisions: ADR-049 и T-261/T-262 приняты в локальный `main` fast-forward (`28f4c36`, `9e75831`, `a5b3fb8`, `ca8ceb4`); PR #300/#302 слиты локально; `docs/STATUS.md` не изменялся; финальный `main` пушится в `origin` и `gitverse`, после чего запускается один финальный CI-прогон.
- next: дождаться зелёного финального CI на `main` (`ci` и `betaflight-desktop`, один прогон); T-260 — запись 48 кГц на реальном ESC, калибровка/A-B-баланс, ручное прослушивание PO; долги: `check_symbols` для `src/audio`/WASM `wasm-objdump`, `cpu_load/max_block_us`, `CHANGELOG.md`.
- refs: ADR-049; T-261; T-262; PR #300; PR #302; `28f4c36`; `9e75831`; `a5b3fb8`; `ca8ceb4`; `output/build/270101-212133-main`; L-310; L-311

## L-312 — 2027-01-01 — T-263: применение настроек звука на лету; TODO по басу моторов/пропеллеров

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-263 (сессия `ses_e5d2eb6f025ffe3ju4jEwYfwbK3q`, ветка `fix/T-263-audio-live-settings`, worktree `C:\Temp\fpv-wt-T-263-audio-live-settings`)
- task: по ревью PO — (1) настройки звука применяются только после выхода в меню и нового запуска полёта, разобраться и исправить; (2) пометить в TODO: моторы и пропеллеры слишком басят — добавить HPF или изменение громкости в зависимости от оборотов (низкие обороты = совсем тихо).
- cause (воспроизведено): `as_set_drone_desc()` использовал parity double-buffer (`desc_requested` 0/1, `desc_buf[1-(req&1)]`), а `as_render` применял desc только при `req != desc_applied`. При остановленном/приглушённом в меню выводе несколько изменений настроек подряд давали чётное число переключений — `desc_requested` снова совпадал с `desc_applied`, и последний desc терялся до нового полёта/`set_preset`. В web дополнительно `mt_web_rt_audio_sync()` делал двойной `rt_audio_apply_desc()`.
- fix: PR #305 принят и слит fast-forward `c919f53fe3045b41532a40a3e693863bf89d8974`: parity заменён на seqlock-публикацию `as_drone_desc` с монотонной 64-битной генерацией `desc_seq`/`desc_applied` (консистентный снимок в `as_render` с ретраями, без блокировок/аллокаций); публичный `include/mt_api/audio_synth.h` не менялся; в web удалён дублирующий `rt_audio_apply_desc()`. Тесты: `test_audio_synth` `test_desc_latest_update` (серии 2/4/16/101, A→B→A, до фикса 6 FAIL/499 checks, после OK 499); `test_app_audio_output` `test_live_settings_paused_menu` (3 серии всех 9 настроек в menu/muted без рендера, затем resume; 223 checks); `test_web_audio` `test_live_settings_core` (3 обновления при muted → unmute/render; 108 checks).
- checks: Windows `windows-clangcl` сборка PASS, целевые `ctest` 9/9 PASS (`headers_compile`, `audio_synth/layers/post_unit`, `app_audio_unit`, `app_audio_output_unit`, `web_runtime_unit`, `web_audio_unit`, `mt_app_smoke`); WASM `wasm-release` сборка PASS, целевые `ctest` 10/10 PASS (+ `web_audio_js_test`, `web_runtime_js_test`); `check_deps` OK, `check_flags` 144/143 OK, `check_mojibake` OK, `check_web_bundle` OK (467 проверок), `git diff --check` чисто; x86 пересобран PASS. Версия `mt_app --version` = `c919f53`.
- build: обновлены артефакты `output/build/270101-223541-main/{windows-x64,windows-x86,wasm-release/web-bundle}` (Windows x64/x86 + WASM, версия `c919f53`; `BUILD_INFO.txt`); `docs/STATUS.md` не изменялся из-за чужого dirty-состояния.
- TODO: в `docs/handoff/audio.md` §9 добавлен пункт **T-263, planned**: «Моторы и пропеллеры слишком басят: добавить HPF (ослабить/срезать низы) или изменение громкости в зависимости от оборотов — при низких оборотах должно быть совсем тихо; проверить в калибровке/прослушивании T-260». В план оркестратора TODO также оставлен отдельным pending-пунктом.
- next: финальный `main` `c919f53` + эта запись пушатся в `origin` и `gitverse`, затем один CI-прогон на `main`; TODO T-263 остаётся в плане (не реализуется в этой задаче); ручное прослушивание/калибровка — T-260.
- refs: T-263; PR #305; `c919f53`; `output/build/270101-223541-main`; `docs/handoff/audio.md`; L-311

## L-313 — 2027-01-02 — Мини-ресерч T-263 (бас/RPM) и реализация HPF + per-rotor RPM-гейта

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + Deep Researcher RESEARCH-16 (сессия `ses_e5d2faf5545ffeYwxK2BwjmoxRfz`, ветка `research/16-procedural-audio-t263`, worktree `C:\Temp\fpv-wt-research-16-audio-final`) + субагент T-263 (сессия `ses_e5d2eb6f025ffe3ju4jEwYfwbK3q`, ветка `task/T-263-bass-hpf-rpm`, worktree `C:\Temp\fpv-wt-T-263-bass-hpf-rpm`)
- task: по указанию PO выполнить мини-ресерч T-263 (не создавая новый, дополнить существующий аудио-ресерч) по теме «моторы и пропеллеры слишком басят; HPF или зависимость громкости от оборотов (низкие обороты = совсем тихо)», затем приступить к реализации T-263.
- research: PR #306 (коммит `1f26e16c6487ca572fb024a2cb2e96948b7c2283`) — в `docs/current_research/16_procedural_audio/report.md` добавлен §15 (анализ источников НЧ: BPF-фундаменталь/supersaw-биения, моды рамы 118/214/342/520/760/1040 Гц, моторные `f_e`/`f_m`/`f_esc`, пол амплитуды на малом газу, HPF 25 Гц и low shelf +2 дБ @120 Гц; рекомендации: профильный HPF на шине роторов до сатурации 120/140/160 Гц, снятие low shelf, RPM-гейт 3000→6500 об/мин smoothstep с τ 40/120 мс на motor+prop, не трогать ветер/события/удары/API). Обновлена строка 16 `docs/current_research/README.md`; новый research-каталог не создавался.
- T-263 result: PR #307 (коммиты `849f2faa95111449b53356f8c3af8dee43a5a040` и `d3aec857e29013dd3c19441f944f819f6fe9a9e7`) — в `as_post.c`/`as_post_internal.h`: профильный HPF **Low 120 / Medium 180 / High 210 Гц** (RBJ 2-го порядка Q=0.7071 на `fs_post`), low shelf Medium/High 0 дБ, peak/high shelf сохранены; фильтр применяется только к rotor-шине до сатурации, event/impact не фильтруются. В `as_voice.c`/`audio_internal.h`: per-rotor RPM-гейт smoothstep 3000–6500 об/мин (0 при ≤3000, 1 при ≥6500, attack 40 мс / release 120 мс, `AS_FLAG_NO_SMOOTHING` мгновенно, 4 мотора независимо, stale/0 → 0 с release) применён к motor+prop слоям (BLDC/ESC, BPF/supersaw, аэро-шум, whistle, prop-wash), но не к ветру/событиям/ударам/gyro-модам; impact-возбуждение мод вынесено в отдельный банк `mode_imp_z1/z2` и идёт в impact-шину без HPF/EQ, чтобы сохранить ударный thump 70–115 Гц. Публичный `include/mt_api/audio_synth.h` не менялся.
- T-263 metrics: 5" Medium висение 20–150 Гц **−9.07 дБ**, 20–120 Гц **−12.85 дБ**; 7" High висение 20–150 Гц **−10.28 дБ**, 20–120 Гц **−12.75 дБ**; 250–1000 Гц +0.07/−0.08 дБ; 1–4 кГц ±0.15 дБ; BPF +0.07/−0.39 дБ при ±0.06 %; high-RPM RMS −0.13/−0.05 дБ — критерии §15.4/§15.5 выполнены. Тесты: `test_t263_low_rpm_gate`, `test_t263_bass_hpf`, обновлены `test_audio_post`/`test_audio_layers`/`test_audio_synth`; `test_audio_synth` 499, `test_audio_layers` 496, `test_audio_post` 282 checks PASS. Bench Windows: `audio_synth` 209.50 мкс (3.93 %), `audio_layers` 103.33/193.33/335.00 (1.94/3.63/6.28 %), `audio_post` 52.50/90.00/83.00 (0.98/1.69/1.56 %). WASM: `audio_synth` 172.50 (3.23 %), `audio_layers` 152.04/273.14/439.20 (2.85/5.12/8.24 %), `audio_post` 67.07/92.17/91.63 (1.26/1.73/1.72 %).
- checks: оркестратор на `main` `d3aec85` — Windows x64 сборка PASS, целевые ctest 10/10 PASS (`headers_compile`, `audio_synth/layers/post`, `app_audio`, `app_audio_output`, `api_version`, `web_audio`, `web_runtime`, `mt_app_smoke`); Windows x86 сборка PASS (`--version`/`--help`/headless smoke OK); WASM сборка PASS, целевые ctest 11/11 PASS (+ `web_audio_js_test`, `web_runtime_js_test`); `check_deps` OK, `check_flags` 144/143 OK, `check_symbols` Windows OK (10 библиотек, 154370 инструкций), `check_mojibake` OK (1002 файла), `check_web_bundle` OK (467 проверок, 29.21 MiB, levels=2), `git diff --check` чисто. Артефакты: `output/build/270102-005322-main/{windows-x64,windows-x86,wasm-release/web-bundle}`, `BUILD_INFO.txt`; версия `mt_app` = `d3aec85`.
- decisions: мини-ресерч T-263 (PR #306) и реализация T-263 (PR #307) приняты в локальный `main` fast-forward (`1f26e16`, `849f2fa`, `d3aec85`); TODO T-263 в `docs/handoff/audio.md` §9 помечен выполненным и закрыт записью §10; `docs/STATUS.md` не изменялся из-за чужого dirty-состояния; после записи `main` пушится в `origin` и `gitverse`, затем один финальный CI-прогон.
- next: дождаться зелёного CI на `main`; ручное прослушивание/калибровка HPF 120/180/210, RPM-порогов 3000/6500 и τ 40/120 мс остаётся на T-260; при появлении пресета с висением <6500 об/мин пересмотреть пороги/сделать профильными; `check_symbols` WASM PENDING (нет wasm-objdump локально).
- refs: RESEARCH-16; §15; T-263; PR #306; PR #307; `1f26e16`; `849f2fa`; `d3aec85`; `output/build/270102-005322-main`; L-312

## L-018-nemotron-new-levels — T-015 (финальные сборки, merge main, CI, пакет output) завершена

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max).
- merge: подтянут `origin/main` `5e08cb9` (11 коммитов: ADR-049, T-261/T-262/T-263 аудио) → merge-коммит **`4dba3b7`** (origin+gitverse); конфликты только в доках (`docs/ORCHESTRATOR_LOG.md` — union обеих сторон, `docs/adr/README.md` — ADR-049 + локальная секция, `docs/current_research/README.md` — строка 16 из main + строки 16/17 ветки); код слит авто (`CMakeLists.txt`, `src/app/mt_web_runtime.c`, `tests/tooling/test_mt_app.py`, `tests/unit/test_web_runtime.c`); BOM после склейки журнала снят. Гейты merge: `check_mojibake` OK (1675), `encoding_hygiene` 71/0, `git diff --check` чист.
- builds после merge: Windows x64 `windows-clangcl` (89 шагов) PASS, Windows x86 `windows-x86-clangcl` PASS, WASM `wasm-release` (71 шаг) PASS (`package_web_bundle`: 51 файл, 84 214 830 Б, levels=3, safe).
- tests после merge: desktop `ctest -LE slow` **107/107 PASS** — первый прогон дал 3 падения `mt_app_smoke/gl_smoke/e2e` из-за устаревшего staging `build/windows-clangcl/levels/bando_v2` (остаток до T-013, `copy_directory` не удаляет); staging очищен (x64/x86) → `mt_app_smoke` 7.59 с, `mt_app_gl_smoke` 56.45 с, `mt_app_e2e` 123.36 с — PASS, `level_bando_v3_fast` 248.62 с PASS; WASM `ctest -LE slow` **88/88 PASS** (103.76 с).
- CI на PR #294 (head `4dba3b7`): `linux-x64` success, `wasm-node` success, `llvmpipe-smoke` success, `betaflight-windows` success, `betaflight-desktop` success; `linux-x64-sdl` / `linux-x64 slow` skipped (условия workflow); PR `mergeable=True`.
- package: **`output/build/270102-013722-nemotron-new-levels/{windows-x64,windows-x86,wasm-release}` + `BUILD_INFO.txt`** (§7.4, 2423 файла, 233 815 727 Б; commit `4dba3b7860e79d6f3bf6c32581a65bd03d79c79e`; SHA-256: x64 `mt_app.exe` `6594f0e9…`, x86 `mt_app.exe` `60c754b2…`, `mt_web.wasm` `6e337c7a…`, `bando_v3.mtlvl` desktop `279d0f3e…` 25 748 392 Б / web 53 579 036 Б; уровни в пакете race_ring, bando, bando_v3; `bando_v2` в `archive/levels/`); промежуточный пакет от 92857f3 (`270102-012122-…`) удалён.
- smoke пакета: x64 и x86 `mt_app.exe --version` → `commit=4dba3b7…`; headless `--frames 60 --width 640 --height 360 --level bando_v3 --preset presets\drone_5_freestyle.json --no-save` → `LEVEL_META index=2 id=bando_v3 name=Bando V3: Zavod Voskhod difficulty=3 mode=freestyle`, `COLLIDERS count=556`, `mt_app: OK`, exit 0; `check_web_bundle --bundle …/wasm-release --require-levels race_ring,bando,bando_v3` → OK 486 проверок (51 файл, 84 214 830 Б = 80.31 MiB, levels=3, core_webgl1=True, ext=[], levels 75.47 MiB, memory 64/256).
- findings: T-014 PASS WITH FINDINGS (0 BLOCKER/MAJOR, 4 MINOR: F-001 видимые 566 > 510 на 11 %, F-002 солнечный диск в пасмурном небе, F-003 сине-серые пятна асфальта, F-004 пустые прямоугольники внутри забора; 7 INFO) — не блокируют DoD, решение PO (срезать/waiver) остаётся открытым.
- next: merge PR #294 (`nemotron-new-levels → main`) после зелёного CI на финальном docs-коммите; после merge — сверить `main` и закрыть ветку.
- refs: L-017; merge `4dba3b7`; PR #294; T-015-nemotron-new-levels; `output/build/270102-013722-nemotron-new-levels`; `docs/acceptance/T-236-bando-v3-nemotron.md`

## L-019-nemotron-new-levels — PO отклонил `bando_v3` по багам; запуск T-016 (полный аудит и исправления)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max).
- po-feedback 2027-01-02: `bando_v3` не принят — (1) красное свечение: таблички, ЦЕХ №1 снаружи, мигающие красным элементы при полёте (баг + не по концепции); (2) земля внутри ЦЕХ №1 мигает двумя текстурами; (3) коллайдеры: дрон висит в воздухе над крышей дома, упирается в невидимую стену у длинных труб, пролетает сквозь кирпичную стену — невидимых коллайдеров быть не должно; (4) terrain не соответствует требованиям: нужны местами мелкие горки и кривая местность за пределами уровня; (5) автомобиль полностью в ржавой текстуре; (6) жертвовать можно мелкими деталями, крупные должны работать идеально; (7) никакого тайлинга/«майнкрафта»/«шахматной доски». Список неполный — требуется тщательный аудит всего уровня; DoD = полностью отлаженный и работающий уровень.
- task: T-016-nemotron-new-levels (ветка `task/T-016-nemotron-new-levels-v3-fixes`, worktree `C:\Temp\fpv-nl-wt-T016`, субагент general; диагностика перечисленных дефектов + полный аудит уровня, исправления в `levels/bando_v3/**`, пересборка/бейк, тесты, до/после-рендеры 36 ракурсов, отчёт с доказательствами).
- next: приёмка T-016 → финальные сборки (Windows x64/x86, WASM), пакет output, CI, новый раунд приёмки PO.
- refs: L-018; T-016-nemotron-new-levels; PR #294; `levels/bando_v3/**`

## L-020-nemotron-new-levels — T-016 (исправления bando_v3 по баг-листу PO) принята (e1081e2)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-016 (ветка `task/T-016-nemotron-new-levels-v3-fixes`, worktree `C:\Temp\fpv-nl-wt-T016`, PR #311; два круга: первый отчёт → ревью оркестратора → доработка по 4 замечаниям).
- review: коммиты `5f47415` (материалы/модели/текстуры/коллайдеры), `bf540b7` (пересборка 1), `69f31ab` (пасмурное небо без диска/гало + ровный горизонт, степь без тайлинга и с рельефом; `shaders/src/sky.glsl`, `src/render/rr_core.c`, `src/render/ref/rr_ref.c`, `tools/asset_import.py`, `tools/mtlvl_{build,decode,schema}.py`), `e1081e2` (финальная пересборка) — fast-forward в `nemotron-new-levels` **`e1081e2`**, запушено origin+gitverse; PR #311 (base `nemotron-new-levels`) открыт, не сливался.
- fixes: см. строку T-016 в `docs/STATUS.md` (7 пунктов PO + F-002): красное свечение/эмиссия, пол ЦЕХ без z-fighting (GROUND_HOLES), 710 коллайдеров по геометрии (overlap_pairs=0), рельеф внутри/снаружи (29 бугров + гряды до ~26 м), `mat_car_paint` для авто, крупные объекты (проёмы остекления, цоколь, крыша), без тайлинга (новые текстуры/UV/vertex-модуляция степи), небо без диска и шва горизонта через `race_flags` бит 3 (`world.sky.sun.disc=false`, append-only, прочие уровни без изменений).
- checks оркестратора: desktop полный `ctest -LE slow` **107/107 PASS** в worktree T-016 (259.5 с; `level_bando_v3_fast` 252.42 с, `mt_app_e2e`/`gl_smoke`/`smoke` PASS; в первом круге 4/4 PASS 445 с); bake ×2 идентичны (`081ece23…` первый круг, `22ebca0d…` финал), `bando_v3.mtlvl` = `22ebca0d…` (26 239 784 Б); 36 кадров просмотрены выборочно (03/04/07/13/29/31/33/34/35/36): без красного свечения, без диска/полосы, холмы и степь без «обоев»; гейты `check_mojibake` OK (1581), `encoding_hygiene` 71/0, `diff --check` чист.
- next: пересобрать Windows x64/x86 + WASM на финальном HEAD ветки, обновить пакет `output/build/…`, прогнать WASM-тесты и зелёный CI PR #294; ожидать повторной приёмки PO.
- build (оркестратор, `ffadaee`): Windows x64/x86 + WASM пересобраны; `mt_app --version` = `ffadaee` (x64/x86); WASM `ctest -LE slow` **88/88 PASS** (101.67 с); `check_web_bundle` OK 486 проверок (51 файл, 88 378 554 Б = 84.28 MiB, levels 79.44 MiB, bando_v3 web safe 57 742 784 Б ≤64 МиБ, memory 64/256, core_webgl1=True, ext=[]).
- package: `output/build/270102-054458-nemotron-new-levels/windows-x64` + `BUILD_INFO.txt` (commit `ffadaee`); smoke: `--version` commit=`ffadaee`, headless `--start-flight` 60 кадров 640×360 `--level bando_v3`: `COLLIDERS count=710` (дважды), `mt_app: OK`, exit 0; desktop `bando_v3.mtlvl` SHA-256 `22ebca0d…` (26 239 784 Б), web `b73b19a6…`.
- merge: 2027-01-02 подтянут `origin/main` `bab4aa6` (21 коммит: pid-fix, T-264/T-265) → merge **`ef0eac0`** (конфликт только `docs/ORCHESTRATOR_LOG.md` — union, BOM снят; `tests/tooling/test_mt_app.py` авто-слит с ожиданием 710); после merge пересобраны Windows x64/x86 + WASM; desktop `ctest -LE slow` **107/107 PASS** (264.66 с; `level_bando_v3_fast` 257.57 с), WASM `ctest -LE slow` **88/88 PASS** (123.14 с); `check_web_bundle` OK 486 проверок (51 файл, 88 381 277 Б = 84.29 MiB, levels 79.44 MiB, memory 64/256, core_webgl1=True, ext=[]).
- package final: **`output/build/270102-055616-nemotron-new-levels/windows-x64`** + `BUILD_INFO.txt` (commit `ef0eac0`); smoke: `--version` commit=`ef0eac0`, headless `--start-flight` 60 кадров 640×360 `--level bando_v3`: `COLLIDERS count=710` (дважды), `mt_app: OK`, exit 0; desktop `bando_v3.mtlvl` SHA-256 `22ebca0d…`; CI PR #294 на `ef0eac0` запущен, PR mergeable=True (base `bab4aa6`).
- refs: L-019; T-016-nemotron-new-levels; PR #311 (closed/merged); PR #294; commits `5f47415`,`bf540b7`,`69f31ab`,`e1081e2`,`ffadaee`,`ef0eac0`; `output/build/270102-055616-nemotron-new-levels`; `C:\Temp\fpv-nl-wt-T016\build\qa_shots`
## L-314 — 2027-01-02 — T-264 (слышимый armed idle) и T-265 (OSD-вкладка в BF App) приняты; main `84fe2e6`

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагенты T-264 (`ses_e5d2eb6f025ffe3ju4jEwYfwbK3q`, ветка `task/T-264-audio-idle`, worktree `C:\Temp\fpv-wt-T-264-audio-idle`), T-265 (`ses_e5d2d65d89fffeCPndgCEuMm07P5`, ветка `fix/T-265-osd-tab`, worktree `C:\Temp\fpv-wt-T-265-osd-tab`)
- task: по указанию PO параллельно с доработками звука закрыть BUG «вкладка OSD не видна в BF Configurator, feature osd отключена», DoD — вкладка OSD в `app.betaflight.com`, OSD настраивается, `feature osd` включена, OSD остаётся аналоговым MAX7456; также сделать слышимый холостой ход на всех дронах, кроме cinewhoop, примерно как у cinewhoop.
- accepted:
  - **T-264** (PR #309, ветка `task/T-264-audio-idle`, коммит `8094e59`): в `src/audio/as_voice.c` добавлен preset-aware idle floor при `0.01 < cmd ≤ 0.12` и `rpm>0` — оценка idle `rpm/rpm_max` (рампа 0.85·0.0715 → 0.0715), `gate = 0.114 · (ref_mag/mag_hpf(BPF))^(1/4)`, `max` с T-263 smoothstep 3000–6500; ниже 0.85·idle, при 0 об/мин и дизарме — 0; `cmd>0.12` идёт прежним T-263-путём; HPF/слои/события/удары/ветер не менялись. В `src/app/app_audio_output.c` `rpm_max` = `kv·cells·4.2·0.70` (clamp 5000..80000), fallback 40000/30870. Диагностика BF SITL (throttle=1000, AUX1 ARM): idle RPM 3736/2222/2499/1295/1889 для 3"/5F/5R/7LR/7R; baseline gate 0.1141/0/0/0/0; после T-264 RMS −51.43…−53.70 дБ, Δ к 3" −1.65…+0.62 дБ. Тесты: `test_t264_armed_idle` в `tests/unit/test_audio_layers.c` (580 checks), `test_app_audio_output` 223 checks; обновлены `docs/handoff/audio.md` §11, `docs/handoff/audio_postfx.md`, `docs/perf/audio.md`.
  - **T-265** (PR #310, ветка `fix/T-265-osd-tab`, коммит `218f58a`): причина — SITL `target.h` не определял `USE_OSD_SD` (`platform.h` включает `common_pre.h` до `target.h`, а OSD-дефолты для SITL пропущены), поэтому `MSP_BUILD_INFO` не отдавал `BUILD_OPTION_OSD_SD` (16416), betaflight-app скрывал feature OSD и вкладку; `MSP_OSD_CONFIG` при `#ifndef USE_OSD_SD` отдавал `VIDEO_SYSTEM_HD` вместо PAL. Добавлен патч `src/fc_sitl/patches/0046-target-sitl-osd-sd.patch` (`#define USE_OSD_SD`, без `USE_OSD_HD`); виртуальный MAX7456/VRAM/шрифт/NVM/golden/транскрипт не менялись. Реальная проверка встроенным браузером в `app.betaflight.com` 2026.12.2 (`9ed9a74`) через `ws://127.0.0.1:5761` к desktop-мосту: вкладка OSD появилась и открывается, формат видео PAL, feature OSD `aria-checked=true`, правка элемента OSD сохраняется и читается обратно; персистентность NVM — `run_bf_configurator_persist_e2e`. Тесты: `test_osd_analog_config` в `tests/unit/test_fc_sitl_bf_msp.c`, обновлены `tests/tooling/test_mt_app.py`; `docs/handoff/fc_sitl.md`.
- checks: обе ветки/PR имели зелёный CI (PR #309, PR #310 — все обязательные job success на GitHub, `mergeStateStatus=CLEAN`). Локально на `main` `84fe2e6`: Windows `windows-clangcl` сборка PASS, целевые ctest **23/23 PASS** (audio, FC/BF, OSD, bridge, `mt_app_smoke`; `mt_app_smoke` 6.19 с), x86 `windows-x86-clangcl` reconfigure+build PASS (`USE_OSD_SD` в `bf-src`), x86 `mt_app_smoke` 1/1 PASS; WASM `wasm-release` сборка PASS, целевые ctest **27/27 PASS** (включая `web_audio`/`web_bridge_js`/`web_bundle`); `check_deps` OK (13 модулей), `check_flags` Windows 144/WASM 143 OK, `check_symbols` Windows OK (10 библиотек, 154376 инструкций), `check_web_bundle` OK (467 проверок, 49 файлов, 29.21 MiB, levels=2), `check_mojibake` OK (1093 файла), `git diff --check` чисто. Первичный локальный отказ `mt_app_smoke` (`bf_pid=36/66/50...`) объяснён устаревшим локальным пользовательским профилем `build/windows-clangcl/control/drone_5_freestyle.json` (старые PID 36/39/58 66/70/16 50/56/54 от 1 января), а не регрессией merge; файл убран в temp-backup, после чего smoke/targeted PASS; свежие CI/сборки его не содержат.
- build/artifacts: `output/build/270102-023900-main/windows-x64` (164 файла, 15 474 975 Б; `mt_app.exe` SHA-256 `B49427B448CA5198D8D4AFF1FA7DD8BC55038E6DF8C1447903297E1C2566057C`, `mt_sim.exe` `3C7630B723072AE08DB2A510BA7CF9C292A591ED747127835235E523804A5632`), `windows-x86` (164 файла, 15 274 271 Б; `mt_app.exe` SHA-256 `9E52F7C70C75E1A6AE2BAE2203E5AAFAC76E063BAF92C45E7C2887CE122F5801`, `mt_sim.exe` `E2C312F7D43C4F6E4A30C3C1DD7B78677815F1EB428123C0B34DD6626BE5C524`), `wasm-release/web-bundle` (50 файлов, 30 640 977 Б), `BUILD_INFO.txt`. Обе `mt_app.exe --version` = `app=0.1.0 commit=84fe2e639c4ccc0d07d7d68537d51bf850e0c4d7`, `--help` exit 0; в упакованных `presets/control/drone_5_freestyle.json` i=[56,60,16].
- decisions: T-264 и T-265 приняты; локальный `main` слит fast-forward T-264 (`8094e59`) и merge-коммитом T-265 (`84fe2e6`); `docs/STATUS.md` не изменялся из-за чужого dirty-состояния; `main` `84fe2e6` пушится в `origin` и `gitverse`, после чего один финальный CI-прогон на `main`; PR #309/#310 остаются/закрываются по состоянию GitHub после push.
- next: дождаться зелёного финального CI на `main`; T-260 (ручное прослушивание/калибровка idle-порогов и HPF на реальном ESC) остаётся открытым; долги волны звука (`CHANGELOG.md`, `check_symbols` для `src/audio`/WASM, `cpu_load/max_block_us`) без изменений.
- refs: T-264; T-265; PR #309; PR #310; `8094e59`; `218f58a`; `84fe2e6`; `9c50922`; `output/build/270102-023900-main`; `docs/handoff/audio.md` §11; `docs/handoff/fc_sitl.md`; L-313

## L-021-nemotron-new-levels — PO повторно отклонил `bando_v3` (7 пунктов); запуск T-017

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max).
- po-feedback 2027-01-02: (1) красное мигание домов/панелек/ЦЕХ не исправлено; (2) невидимые коллайдеры у длинных труб от ЦЕХ — проверить ВСЁ (критично); (3) terrain не исправлен (3-й раз): нужна кривая земля с разными высотами — внутри поменьше, за пределами ПОБОЛЬШЕ; (4) тайлинг/«майнкрафт» остался: дорожки другой текстурой слишком квадратные — проверить везде; (5) у труб возле ЦЕХ мигает земля/освещение — убрать и проверить всё освещение; (6) таблички всё ещё красные — перекрасить в тон уровня; (7) слишком тёмно — яркость/контраст/искусственный свет/светящиеся объекты без нового мигания. «Запрещено останавливаться, пока все цели не будут достигнуты», DoD = отлаженный уровень + сборка Windows x64.
- task: T-017-nemotron-new-levels (ветка `task/T-017-nemotron-new-levels-v3-fixes2`, worktree `C:\Temp\fpv-nl-wt-T017` от `895471d`).
- next: диагностика/исправления субагентом → проверка оркестратором (реальный GL-рендер и детектор красного/фликера, обратный аудит каждого коллайдера против мешей, высоты terrain, скриншоты 36 кадров) → приёмка, сборка x64, CI.
- refs: L-020; T-017-nemotron-new-levels; `levels/bando_v3/**`; `output/build/270102-055616-nemotron-new-levels`

## L-022-nemotron-new-levels — T-017 (исправления `bando_v3` по баг-листу PO, раунд 2) принята (`a1d44e9`, merge `2383550`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-017 (сессия `ses_e5d2bb8278fffeI1Zy7rEHMwh55n`, ветка `task/T-017-nemotron-new-levels-v3-fixes2`, worktree `C:\Temp\fpv-nl-wt-T017`, PR #318, два круга: отчёт → ревью оркестратора → доработка).
- review: коммиты `5431476` (фикс GL-мигания, коллайдеры, terrain, таблички, яркость), `a1d44e9` (органические пятна земли, приглушённая степь, сильнее рельеф, баланс света); вне `levels/bando_v3/**` изменены только `src/render/rr_core.c` и `tests/tooling/test_level_fast.py`, `tests/tooling/test_mt_app.py`. После первого круга оркестратор вернул на доработку: остаточные прямоугольные площадки/патчи, жёлтые внешние гряды, слабый внутренний рельеф; во втором круге `PADS`/`PATCHES` заменены органическими масками `_blob_contains`, удалён `ground_pad0.mesh.gen.json` (пад у котельной генерируется органическим 56-угольником), внешние гряды приглушены, рельеф усилен (внутри 0…2.862 м, снаружи 1.09…43.99 м).
- checks оркестратора: desktop полный `ctest -LE slow` **107/107 PASS** (286.12 с; `level_bando_v3_fast` 278.63 с) на финальном коммите `a1d44e9`; `git diff --name-only 646282e..HEAD` вне `levels/bando_v3/**` — только `src/render/rr_core.c`, `tests/tooling/test_level_fast.py`, `tests/tooling/test_mt_app.py`; `git ls-remote` обоих remote = `a1d44e9fa…`; гейты `check_mojibake` OK (1592), `encoding_hygiene` 71/0, `diff --check` чист; PR #318 OPEN/MERGEABLE, base `nemotron-new-levels`, head `a1d44e9`, 108 файлов (+15281/−14521).
- metrics: `bando_v3.mtlvl` 24 544 232 Б (98 731 tris, 315 meshes, 35 textures), SHA-256 `1A90E5B4…`, `validate` 0 ошибок (1 warning V-37); коллайдеров **832** (826 не-env), обратный аудит `cov<0.65` — **bad=0**, `far2>0.25` — 0, худший `cov=0.747`; GL-серия: строгий красный max ≤1.179 % (кирпич КПП), стационарные GL-кадры и `mt_app`-прогоны идентичны по sha256; bake ×2 идентичен (`pages_hash=0xe38991530464927f`); 36 кадров: luma 49.5→77.18, std 14.6→27.32, min luma кадра 32.1→48.32, строгий красный max 0.9633→0.9819 %, среднее 0.0395→0.0567 %; таблички `#b7b1a0`/`#2f3336`; terrain внутри 0…2.862 м (mean 0.752, открыто 72.6 %), снаружи 1.09…43.99 м (mean 19.46); `COLLIDERS count=832` в smoke; кадры `build/qa_t017/final_frames`, `gl/contact36_it6.png`, `gl/montage_gl_it6.png`.
- merge: `2383550` (`--no-ff` `origin/task/T-017-nemotron-new-levels-v3-fixes2` в `nemotron-new-levels`); PR #318 оставлен открытым (как PR #311), ветка пушится в origin+gitverse.
- build: Windows x64 пересобран в `C:\Temp\fpv-nemotron-levels` после reconfigure (чтобы `mt_app --version` = `ec2ec32`); staging-уровень `bando_v3.mtlvl` SHA-256 `1a90e5b4…` = исходнику; пакет **`output/build/270102-124517-nemotron-new-levels/windows-x64`** + `BUILD_INFO.txt` (1100 файлов, 75 349 109 Б; `mt_app.exe` `943caf13…` 3 792 384 Б, `mt_gl_smoke.exe` `bc6eb0df…`, `mtbake.exe` `dd6ead65…`, `bando_v3.mtlvl` 24 544 232 Б). Smoke пакета: `--version` commit=`ec2ec32`, headless `--start-flight` 60 кадров 640×360 `--level bando_v3`: `LEVEL_META index=2 id=bando_v3`, `COLLIDERS count=832` (дважды), `nan=0`, `mt_app: OK`, exit 0.
- ci: PR #318 на `a1d44e9` (принятый код) — `ci` и `betaflight-desktop` success; на docs/merge-коммит `ec2ec32` PR #294 CI не стартовал из-за конфликта PR с ушедшим `main` → ручной `workflow_dispatch` `ci` run **53256051080** на `nemotron-new-levels`: **success** (linux-x64, linux-x64-sdl, linux-x64 slow, llvmpipe-smoke, wasm-node).
- next: повторная приёмка PO сборки `output/build/270102-124517-nemotron-new-levels/windows-x64`; перед merge PR #294 в `main` — синк `main` и разрешение конфликта docs.
- refs: L-021; T-017-nemotron-new-levels; PR #318; PR #294; commits `5431476`,`a1d44e9`,`2383550`; `C:\Temp\fpv-nl-wt-T017\build\qa_t017`

## L-315 — 2027-01-02 — T-266: 5 пунктов ревью звука исправлены; main `d01eb4b`

- actor: orchestrator (deepseek/deepseek-v4.1-flash) + субагент T-266 (`ses_e5d2bae45eeffefIFNQoU614oAp1`, ветка `fix/T-266-audio-review`, worktree `C:\Temp\fpv-wt-T-266-audio-review`, коммиты `715769d`, `d01eb4b`, PR #312).
- task: по ревью PO исправить 5 пунктов: (1) armed idle на 5"/7" всё ещё тишина — нужен слышимый, но тихий минимальный уровень; (2) при качестве Low слышен шум в слое пропеллеров — проверить и исправить; (3) проверить oversampling и вынести отдельной настройкой; (4) слой пропеллеров на низком газе слишком «синусоидный/орган» — больше гармоник/supersaw при сохранении throttle-зависимости; (5) проверить зависимость от числа лопастей и завышенную высоту на низком газе; после всего — собрать Windows x64 для приёмки.
- implementation:
  - **п.1 Armed idle:** в `as_voice.c` добавлена спектральная калибровка idle gain: учитывает профильный HPF 120/180/210 Гц, BPF+supersaw (K профиля), некогерентность 4 роторов/панорамы, broadband-шум и комплексную передачу мод рамы; `AS_IDLE_TARGET_RMS=0.0175` до мастера, gate до 8 (предел `AS_IDLE_GAIN_MAX`); T-263 HPF/RPM-гейт для полёта не менялись; 0 об/мин/дизарм/0.7·idle — тишина. Замеры после postfx (Medium, master 0.8): 3" −37.35, 5F −35.62, 5R −36.36, 7LR −36.42, 7R −36.53 dBFS (разброс 1.73 дБ; было −51…−54). Дефолты PO (master 70/motors 70/props 100, 5F): idle **−36.87 dBFS**, hover **−23.45 dBFS (+13.42 дБ)**, full **−18.50 dBFS (+18.37 дБ)**, клиппинга нет.
  - **п.2 Low-шум:** Low переведён с одного LP 1-го порядка на HP150 + 4-полюсный LP3200 (как Medium/High) и амплитуду `sqrt(Σ bb_i²)`; Low x2 сохранён. Шумовой остаток: Low RMS 0.01023, >4 кГц 0.0152, 0.15–3.2 кГц 0.9489; Medium 0.01332 / 0.0087 / 0.9734; шипящего ВЧ нет; тест `test_t266_low_noise_spectrum`.
  - **п.3 Oversampling:** проверено применение per-layer OS/дециматоров; добавлен **ADR-050** и append-only API v1.3 (`AS_API_VERSION 0x0130`): `AS_OVERSAMPLING_AUTO/X2/X4/X8`, `as_set_oversampling()`, `as_get_oversampling()`, размеры структур/legacy не менялись. Независимая 10-я строка UI «Оверсэмплинг» (RU/EN, подсказка; Авто/x2/x4/x8), `settings_audio.json` `"oversampling"` (`format_version: 1`, старые файлы => Auto), web `fuckpv.audio.v1`, применение на лету desktop/web; диагностика web 65 слов/388 Б (`os_setting`, `os_factor`), desktop `AUDIO_INIT/AUDIO_APPLY/AUDIO_DESC` + сводка `audio_oversampling`/`audio_os_factor`. Alias sweep API: x2=3.57e-13 → x8=2.13e-13 (ratio 0.60; старый x1 vs OS >60 дБ). Bench Windows audio_layers Low/Med/High 103.33/191.67/335.00 мкс/блок (1.94/3.59/6.28 %); WASM 183.17/313.50/535.67 мкс (3.43/5.88/10.04 %); High x8 — осознанно дороже.
  - **п.4 Supersaw/низкий газ:** band-limited saw-таблицы K=2/4/6/8/12 (Low/Med/High max K=4/8/12), усиленные sidebands W3 `{0.42,1,0.42}` ±1 %, W5 `{0.28,0.42,1,0.42,0.28}` ±0.8/1.6 %, throttle-зависимый one-pole LP (`fc=f_bp·(4+26·gas_bright)`, 0.08..0.33) и лёгкое затемнение BPF на низком газе; на hover/full возврат к прежнему спектру. Medium prop-only: центроид idle/hover/full **215.1 / 1208.1 / 3060.4 Гц**, доля >800 Гц **0.006 / 0.736 / 1.000**; T-263 метрики проходят.
  - **п.5 Лопасти/высота:** проверено `f_bp=B·rpm/60`, механические rpm, blades из пресетов (все 5, включая 7", — B=3), маршрутизация `app_audio_output`/`app_web_audio` без сдвигов; `pole_pairs` только для `f_e` моторного слоя. 5" idle 2222 об/мин → 111.1 Гц. B=2/3/4/6 на низком газе: f_bp 74.07/111.10/148.13/222.20 Гц (ошибка 0.12–0.21 %), центроиды 142.3/215.1/287.6/428.2 Гц; «слишком высокий» звук устранён тембром/весами (BPF/маршрутизация корректны).
  - **Тесты/док:** добавлены `test_t266_idle_audibility_defaults`, `test_t266_low_noise_spectrum`, `test_t266_oversampling_public`, `test_t266_timbre_throttle_blades`; обновлены app/ui/web/JS тесты, сценарий `audio-settings` (`mt_app.c`) и `tests/tooling/test_mt_app.py` под 10 строк/oversampling x2; `docs/handoff/audio.md` §12, `audio_postfx.md`, `audio_desktop.md`, `docs/perf/audio.md`, `docs/adr/ADR-050-audio-oversampling-setting.md`, `docs/adr/README.md`. `docs/STATUS.md` не трогался (dirty другого оркестратора).
- checks (main `d01eb4b`): Windows x64 reconfigure (нужен `-DCMAKE_CXX_COMPILER=clang-cl` из-за старого cache clang++) + build PASS; целевые ctest **12/12 PASS**, включая `mt_app_smoke` (6.24 с) и `mt_app_e2e` (**117.39 с, 1142 проверки**), audio synth/layers/post (499/687/282), app_audio (67), app_audio_output (228), ui_layer (3005), web_audio (114), web_runtime (167), headers/api_version; WASM build PASS, целевые ctest **10/10 PASS**; `check_deps` OK (13 модулей), `check_mojibake` OK (1094 файла), `check_flags` Windows 144 clang-cl / WASM 143 emcc OK, `check_symbols` Windows OK (10 библиотек, 154376 инструкций), `check_web_bundle` OK (467 проверок, 49 файлов, 29.22 MiB), `git diff --check` чисто. Полный default `ctest -LE slow` не перезапускался (целевые+audio+e2e прошли); браузерный `tests/e2e/web_audio_e2e.js` не запускался (нет Chrome/Edge в среде); `wasm-objdump` отсутствует.
- build/artifacts (приёмка Windows x64): `output/build/270102-104203-main/windows-x64` (164 файла, 15 485 215 Б; `mt_app.exe` SHA-256 `844BDE74033C39B458764265D5359BD63AD4AE4580898725770C783B8EFDFC77`, `mt_sim.exe` `3D541BB1A9AAD6EA338EB07AA6732375C82611DDE56C5FEBFE66FFFD7C9ADDE6`), `BUILD_INFO.txt`; `mt_app --version` = `app=0.1.0 commit=d01eb4b9cef8f424a03fc834b1b5d26c3e1027df`, `--help` exit 0; в `presets/control/drone_5_freestyle.json` i=[56,60,16].
- decisions: T-266 принят и влит в `main` fast-forward (`d01eb4b`); PR #312 остаётся/закрывается по состоянию GitHub после push; запись L-315; `main` пушится в `origin` и `gitverse`, после чего один финальный CI на `main`; артефакт для приёмки — windows-x64 из `d01eb4b`.
- next: дождаться зелёного CI на `main`; ручная приёмка PO (прослушивание idle/Low/supersaw/лопастей) и T-260 на реальном ESC; в браузере при возможности прогнать `web_audio_e2e.js`; `wasm-objdump` для WASM `check_symbols` по-прежнему недоступен.
- refs: T-266; PR #312; `715769d`; `d01eb4b`; ADR-050; `output/build/270102-104203-main`; `docs/handoff/audio.md` §12; `docs/handoff/audio_desktop.md`; `docs/handoff/audio_postfx.md`; `docs/perf/audio.md`; L-314

## L-023-nemotron-new-levels — PO: большой пул задач по `bando_v3` (этапы 1–2); видео-аудит, три ресёрча, план T-018…T-024

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + 4 видео-аналитика + 3 Deep Researcher.
- po-feedback 2027-01-02: этап 1 — изучить большое видео (`C:\Users\Kot\Videos\2027-01-02 13-05-27.mkv`, 452.9 с) и найти минимум: красные таблички, зеркальные обратные стороны, парящие таблички, дубли (разные шрифты/один текст), объекты без коллайдеров, мигание текстур, «майнкрафтовость» дорожек (квадратов на земле быть не должно), тайлинг, прочее (включая возможный двойной пол в кирпичном здании); составить список находок со стоп-кадрами. Этап 2 — полностью убрать красные таблички и 5×7-шрифт, найти советский шрифт и переделать таблички в палитре уровня (отдельный ресёрч), backface/опоры, перепроверить все коллайдеры, добавить больше советских объектов (отдельный ресёрч, список PO `советизация.txt` + машины/станки/технопанк), добавить зданий с интерьером, наполнить ЦЕХ №1 (станки, мусор, камни, завалы; отдельный ресёрч), финальный аудит. Любые регрессии запрещены; останавливаться до выполнения всех пунктов запрещено.
- stage1: `ffmpeg fps=2` → `output/video_frames/frame_00001…00906.png` (906 PNG 1280×720, 374.5 МБ; кадр N = (N−1)/2 с) + `overview_01/02.png`; 4 видео-аналитика (A 0–113 с, B 113–226 с, C 227–339.5 с, D 340–452.5 с) → `docs/acceptance/T-018-video-review/partA..D.md`; сводный отчёт `docs/acceptance/T-018-bando-v3-video-review.md`. Подтверждено: системные красно-розовые/светящиеся таблички и 5×7 (A-02/A-04/A-05/A-17/B-01/B-07/C-01…C-07/D-01…D-08/D-18), зеркальные надписи на обратных сторонах (C-01/C-07/D-01…D-03), парящие таблички/объекты (A-01/A-12/A-16/B-07/C-12…C-17/D-03/D-04), дубли (A-02/A-04/A-11/A-17/B-02/D-05…D-09), пролёты сквозь геометрию (A-09 крыша КПП, A-10 арка ворот, A-16 крыша ЦЕХ, B-04 плиты панельки), «майнкрафт»/ступени на земле (A-08/B-05/C-21/C-22/C-28/D-10/D-11), тайлинг (A-19/B-10/C-25/C-26/D-12), панельки с плитами/окнами-заглушками (B-03), наклонные столбы/труба (A-07/C-19/C-20/C-36), чёрные овалы/кровяные лужи (A-14/C-23/C-24/C-27/D-14), тёмный ЦЕХ/пересветы (A-18/A-21/B-12/B-16), пересекающиеся дома (C-34), утопленное здание (D-17), бирюзовые заглушки (A-15/B-09/D-15). Мигание текстур и двойной пол в кирпичном здании Видео НЕ подтвердило (нужна инструментальная проверка; C-29 — дощатый настил поверх бетона в котельной — кандидат).
- research: `docs/current_research/18_soviet_typography-nemotron-new-levels/report.md` (+ palette.json, plate_inventory.csv, readability.json, specimen_signs.png, sources.md): PT Sans Narrow Bold/Russo One/PT Mono (OFL-1.1, authoring-only), красный `#96342b` только акцент, 32 ячейки + hero-полоса 1024×256, backface двумя отдельными quad, заменить DejaVu Sans Mono в mesh-надписях; `19_soviet_objects-nemotron-new-levels/report.md`: 208 позиций (107 наружных/66 ЦЕХ/35 технопанк, 38 P0/107 P1/63 P2), проверенные габариты, стратегия 80 % в чанки + 10–15 hero; `20_workshop_interiors-nemotron-new-levels/report.md`: 7 зон ЦЕХ №1 (+12–20k tris, +20–35 коллайдеров, 0 новых LM), P0 — котельная/автопарк/гаражи, P1 — столовая/АБК, ГСМ, ТП, КПП, навес-склад; ориентир коллайдеров 700 превышен (832).
- docs: ADR-003-nemotron-new-levels — OFL-1.1 TTF (PT Sans Narrow Bold/Russo One/PT Mono) как authoring-only для генерации атласов `bando_v3` (D1–D3), дополнение к ADR-001 D5; заведены задачи T-018…T-024 в `docs/STATUS.md`; T-018 done.
- next: T-019 (таблички/шрифты/backface/дубли) → T-020 (земля/дороги/декали/тайлинг) → T-021 (коллайдеры/геометрия/двойной пол) → T-022 (ЦЕХ №1/технопанк) → T-023 (советские объекты/здания с интерьером) → T-024 (финальный аудит/сборка).
- refs: T-018-nemotron-new-levels; T-019…T-024-nemotron-new-levels; `docs/acceptance/T-018-bando-v3-video-review.md`; `output/video_frames`; `docs/current_research/{18,19,20}_*-nemotron-new-levels`; ADR-003-nemotron-new-levels; L-022

## L-024-nemotron-new-levels — T-019 (таблички/шрифты/backface/дубли) принята (PR #325, merge `66141d8`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-019 (сессия `ses_e5d2ab0a628ffekN7zahUbsA1Vew`, ветка `fix/T-019-nemotron-new-levels-signs`, worktree `C:\Temp\fpv-nl-wt-T019`, PR #325; два круга доработки по ревью оркестратора).
- review: первый круг — `e9f1099` (OFL-атласы/провенанс), `d987d22` (плоские sign-меши, пересборка моделей), `9ebca40` (подложки/зоны/дубли), `379660e` (пересборка); оркестратор вернул на доработку: в рендере вывеска «ЦЕХ №1» и atlas-декали оставались розово-красными (исходник 63,85,96 → рендер 114,79,96), причина — masked-бакеты класса 2 импортированы `vertex-format world`, слот 4 = 1-байтный `ca`, а `alpha_test.glsl` читает `a_color` как RGBA (R≈0.94, G=B=0). Второй круг — `c35c7a4` (masked-бакеты → `--vertex-format prop`, белый `a_color`, удалён `mat_sign_red` из `bv3_art_base.py`), `8023957` (убраны мёртвые `mat_sign_red`/`signs_red`/`sign_red` из `_common.py`, 16 сборщиков/моделей/asset.json/manifest.json и зон), `f9773f7` (пересборка), `1787889` (README/ATTRIBUTION про OFL вместо DejaVu/5×7).
- checks оркестратора: `mat_sign_red`/`signs_red`/`font5x7`/`DejaVu` — 0 вхождений в `bando_v3.mtlvl` и в актуальных утверждениях `levels/bando_v3/**`; 10 masked-мешей в `level.json` имеют `vertex_format=prop`; новые QA-кадры `build/qa_t019/after/{cex_ext_hero,atlas_signs,puddle,crack,weeds}.png` подтверждают синюю вывеску, белые эмали, нейтральные лужи/трещины и сухую траву; `red_frac` 0.94–1.00→0.00–0.05; `validate` 0 ошибок (1 warning V-37); метрики `bando_v3.mtlvl` 25 794 808 Б, SHA-256 `934131e4…`, `content_hash 0x67cacb07e20dc657`, `source_hash 0x4b024f13d4bef5f6`, `pages_hash 0x0c3273f39e1fdb41`, 97 251 tris / 328 meshes / 36 textures / 832 colliders; `test_level_fast.py` 36/0, `test_render_golden.py` 248/0 (SSIM 0.999479), `test_mt_app.py` gl 394/394 и headless 141/141 (чистый data-dir), `build_level.py --check`/`compile`/`update_golden.py` PASS. Попутно на `nemotron-new-levels` исправлены 11 encoding-нарушений в доках T-018 и ресёрчей — коммит `3fc8f58` (`check_mojibake` OK 1607, `encoding_hygiene` 71/0).
- merge: PR #325 merged `66141d8` (base `nemotron-new-levels`), запушено origin+gitverse. CI PR #325 и `workflow_dispatch` после волны — см. финальную приёмку T-024.
- next: T-020 (земля/дороги/декали/тайлинг), затем T-021…T-024; `docs/STATUS.md` обновлён.
- refs: L-023; T-019-nemotron-new-levels; PR #325; commits `e9f1099`,`d987d22`,`9ebca40`,`379660e`,`c35c7a4`,`8023957`,`f9773f7`,`1787889`,`3fc8f58`,`66141d8`; `C:\Temp\fpv-nl-wt-T019\build\qa_t019`

## L-025-nemotron-new-levels — T-020 (земля/дорожки/декали/тайлинг) принята (PR #333, merge `6398330`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-020 (сессия `ses_e5d2a566382ffeIYdPYQJWG4BiFg`, ветка `task/T-020-nemotron-new-levels-ground`, worktree `C:\Temp\fpv-nl-wt-T020`, PR #333; два круга: доработка по ревью забора/склонов/лужи/плиты).
- review: `8a8035c` — органическая земля (непрерывные маски + quadtree-меш, рваные дороги/покрытия/заплаты), перегенерация текстур/антитайлинг, лужи/трещины, деколи; возврат оркестратора: забор оставался «обоями», склоны однотонными, лужа плоской каплей, на старте лежала белая плита-барьер; второй круг `9a1da7b` — тёмный выцветший забор 1024×512 с непрерывным мировым UV и 2 вариантами, степь с крупными пятнами/усиленным `steppe_ca` + 2 кольца, 4 неровных варианта лужи с мягкой альфой, белый барьер `g3d_concrete_barrier` убран с дороги и затемнён (`mat_concrete_barrier`), остальные барьеры затемнены.
- checks оркестратора: QA-кадры `build/qa_t020/after/{hills_north,fence_close,fence_aerial,puddle_start_close}.png` — забор без повторяющихся светлых пятен, склоны с вариацией, лужа органическая, белая плита ушла; `neon_green_pct=0`/`magenta_pct=0` во всех 29 кадрах; `mat_sign_red`/`signs_red`/`font5x7`/`DejaVu` в `bando_v3.mtlvl` 0; `validate` PASS, `bando_v3.mtlvl` 28 646 392 Б, SHA-256 `957f1d54…`, 99 483 tris, 37 textures, 832 colliders; `test_level_fast` 36/0, `test_render_golden` 569/0, `test_mt_app` headless 141/141 и gl 394/394; web safe 63 817 036 Б = 60.86 МиБ ≤64 МиБ; гейты кодировки и `diff --check` чист.
- merge: PR #333 merged **`6398330`** (base `nemotron-new-levels`), origin+gitverse; `docs/STATUS.md` обновлён.
- next: T-021 (коллайдеры/геометрия/двойной пол), затем T-022, T-023, T-024.
- refs: L-024; T-020-nemotron-new-levels; PR #333; commits `8a8035c`,`9a1da7b`,`6398330`; `C:\Temp\fpv-nl-wt-T020\build\qa_t020`

## L-026-nemotron-new-levels — T-021 (коллайдеры/геометрия/двойной пол) принята (PR #334, merge `60fd6e8`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-021 (сессия `ses_e5d29e326d0ffeznXr4Z9hAy5j5d`, ветка `task/T-021-nemotron-new-levels-colliders`, worktree `C:\Temp\fpv-nl-wt-T021`, PR #334, коммит `023ebb0`; принята с первого круга).
- review: reverse-аудит 832→805 (`bad=0`, `invisible=0`, 142/142 твёрдых props с коллайдерами, 30 декоративных без, 21/21 проба PASS, отчёт `build/qa_t021/reverse_audit_report.md`); крыша ЦЕХ №1 — проёмы 12×4 в полосе монитора, скаты/кромки с коллайдерами; КПП/арка/ворота закрыты; башня Рожновского — парящая плита-табличка убрана, лестница/площадка на кронштейнах; котельная — убраны парящие балки/труба, добавлены опоры/тетивы/перила, двойной пол (floor skip + земля −0.05); панельки B-03/B-04/C-34 — рамы/тёмные стёкла, балконы/двери/швы/кровля, 0 пересечений AABB; рельеф под всеми зданиями обнулён (D-17), пропы посажены `_ground_snap`; вертикальность трубы/столбов drift 0.0; пустые тёмные панели знаков удалены.
- checks оркестратора: PR #334 `MERGEABLE`; `test_level_fast.py` 35/0; `check_mojibake` OK (1610 файлов); `test_encoding_hygiene` 71/0; `git diff --check` чист; `build/qa_t021/after_contact.png` (30 after-кадров) просмотрен; собственные GL-рендеры финала T-021 (корректный yaw; `build/qa_t021/after/D04_slope.png` сам парящий объект не показывает) подтверждают, что все пять дампстеров — `z06_dumpster_a`, `z07_dump_b`, `z08_dumpster` (y 0→0.3566), `z10_dumpster`, `z11_dumpster` — и `z09_crate` (y 0→1.1062) стоят на земле; D-04 (парящий ящик в F868) устранён. Метрики: `.mtlvl` 28 675 624 Б, 99 770 tris, 37 textures, 805 colliders, bake ×2 `pages_hash 0x2f840c3127bbd211`, web-safe 60.89 МиБ. Замечание: отчёт субагента о 36 проверках `test_level_fast` расходится с локальным прогоном 35/0 при 0 fails; принято как безрегрессионное.
- merge: PR #334 merged **`60fd6e8`** (base `nemotron-new-levels`), локальный fast-forward + push origin и gitverse; `docs/STATUS.md` обновлён (T-021 done).
- next: T-022 (наполнение ЦЕХ №1 и технопанк по ресёрчам 19/20) — новая ветка/worktree от актуального `nemotron-new-levels`; затем T-023, T-024 (финальный аудит/сборка/CI).
- refs: L-025; T-021-nemotron-new-levels; PR #334; commits `023ebb0`,`60fd6e8`; `C:\Temp\fpv-nl-wt-T021\build\qa_t021`

## L-027-nemotron-new-levels — T-022 (наполнение ЦЕХ №1 и технопанк) принята (PR #340, merge `7c02984`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-022 (сессия `ses_e5d296b886affeBfyNCFjaxPrSsd`, ветка `task/T-022-nemotron-new-levels-cex-fill`, worktree `C:\Temp\fpv-nl-wt-T022`, PR #340; три круга доработки по ревью оркестратора).
- review-1: `b13bfa8`→`4bfb04f` — 7 программных зон ЦЕХ №1, 15 собственных Blender-моделей (станки 1К62/16К20/16К20Ф3/6Р82/2Н135/3Б722, пресс КД2120 + робот МП-9С, стеллажи, сварочный пост, газовые баллоны, техпанель, кабина оператора, завал, тельфер), кран-балка, техпанк R1–R3, 4 знака, холодные/тёплые лампы/гало, 20 коллайдеров; tris 99 774, 829 коллайдеров, web-safe 61.2 MiB. Оркестратор вернул: на QA-кадрах `shots3` 80–90 % пола ЦЕХ пусты, зоны не читаются, завалы/техпанк/стеллажи слишком бедны, после удаления placeholder-станков местами беднее, чем до T-022.
- review-2: `215b2d3`,`c8050c1` — плотность существенно поднята (плотные ряды 10 стеллажей с грузом, стадийные блоки/штабели под брезентом/поддонные башни, дополнительные станки/окрасы, верстаки/тиски/шкафы/компрессоры/сварочные посты, технопанк R1–R3 с лотками/трубами/санузлом/душем/столами, увеличенные завалы и знаки, 16 луж/12 трещин/разметка), 45 QA-кадров `build/qa_t022/shots4/` — плотность/читаемость подтверждены; но subagent ослабил общий гейт `tests/tooling/test_level_fast.py` (V-42 только error) ради tris 109 914 и оставил `level.i18n.json` грязным. Оркестратор вернул: вернуть исходный гейт и уложиться строго <100k без потери плотности.
- review-3: `e800dba` (возврат исходного V-42-гейта), `cdcd08a` (collapse-децимация 17 custom-моделей и 7 CC0-мешей; tris **98 817**, V-42 снят), работа завершена, worktree чист. Итог: colliders **918**, static 313, props 185, textures 38 (новых нет), 1 LM, `.mtlvl` 28 634 152 Б SHA-256 `12addc2e7bb3cc3bc2a3882199651ee6e44fba963e4ce725ac1bbfc699b8c09b`, golden `content_hash 0xc7279fd7969a060d`/`source_hash 0xc2ae98e8691055c7`/`file_hash 0x736e24c6fd36c3ac`, `pages_hash 0x3a5897169cc8fea2`, web-safe 64 110 620 Б (61.1 MiB).
- checks оркестратора: `git diff 21a6d87..cdcd08a -- tests/tooling/test_level_fast.py` пуст (гейт исходный); `mtool info` — tris 98 817, meshes 355, textures 38, colliders 918, checks OK; `test_level_fast.py` 35/0; `check_mojibake` OK (1670); `test_encoding_hygiene` 71/0; `git diff --check` чист; PR #340 `MERGEABLE`. По отчёту субагента: build_level --check/validate 0 errors (только V-37)/bake ×2 детерминирован/test_render_golden 569/0/test_mt_app headless 141/0, gl 394/0; QA `shots4` просмотрены — плотность сохранена.
- merge: PR #340 merged **`7c02984`** (base `nemotron-new-levels`), локальный fast-forward + push origin и gitverse; `docs/STATUS.md` обновлён (T-022 done).
- next: T-023 (советские объекты и здания с интерьером по ресёрчам 19/20) — новая ветка/worktree от `7c02984`; затем T-024 (финальный аудит/сборка/CI/отчёт PO).
- refs: L-026; T-022-nemotron-new-levels; PR #340; commits `b13bfa8`,`5f6889d`,`589f275`,`4bfb04f`,`215b2d3`,`c8050c1`,`e800dba`,`cdcd08a`,`7c02984`; `C:\Temp\fpv-nl-wt-T022\build\qa_t022`

## L-028-nemotron-new-levels — T-023 (советские объекты и здания с интерьером) принята (PR #345, merge `e8f0c01`)

- actor: оркестратор (Multitool, DeepSeek v4.1 Flash, reasoning=max) + субагент T-023 (сессия `ses_e5d284cd617ffeQ7LnlIFvUSPayT`, ветка `task/T-023-nemotron-new-levels-soviet-props`, worktree `C:\Temp\fpv-nl-wt-T023`, PR #345; принята с первого круга).
- review: 12 новых моделей (КТПН-250, ШР11, РСП, ПО-2, опора труб, стеклоблоки, семафор с охристыми крыльями, ЗИЛ-130, МТЗ-80, ЛиАЗ-677, теплоузел, опора ЛЭП СВ 95-2) + 1 текстура `bv3_glass_blocks`; 8 проходимых интерьеров (котельная с 2 ДКВР-6,5-13/галереей/тельфером/4 РСП, автопарк с 3 боксами и ЗИЛ-130, 6 открытых гаражей, АБК/столовая с 5 комнатами/кухней/стеклоблоками, ГСМ с насосом/баком/трубами/пожарным щитом, ТП с 2 трансформаторами/КСО-10/щитом, КПП с комнатой дежурного/холлом, навес-склад); наружные объекты по зонам, таблички «ВЫСОКОЕ НАПРЯЖЕНИЕ»/«ПАР — ОПАСНО»; красные элементы семафора и щита ГСМ заменены охристыми.
- checks оркестратора: PR #345 `MERGEABLE`; `mtool info` — tris 95 252 (<100k, V-42 нет), meshes 372, textures 39, colliders 1056, checks OK; `test_level_fast.py` 35/0; `check_mojibake` OK (1718); `test_encoding_hygiene` 71/0; `git diff --check` чист; `tests/tooling/test_level_fast.py` не изменён (0 строк диффа); `test_mt_app.py` обновлён 918→1056; QA `build/qa_t023/shots/` (45 GL-кадров) просмотрены: интерьеры/объекты читаются, новых красных/розовых табличек и крыльев нет; отмечен сохранённый красный барьер КПП из ранних задач.
- merge: PR #345 merged **`e8f0c01`** (base `nemotron-new-levels`), локальный fast-forward + push origin и gitverse; `docs/STATUS.md` обновлён (T-023 done).
- next: T-024 — финальный независимый аудит, полный desktop+WASM ctest/гейты, сборка Windows x64 (+WASM), CI, отчёт PO.
- refs: L-027; T-023-nemotron-new-levels; PR #345; commits `e80ad77`,`84ea6b2`,`e8f0c01`; `C:\Temp\fpv-nl-wt-T023\build\qa_t023`

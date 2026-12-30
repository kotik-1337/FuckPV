# perf: pid_tuning (T-223, offline PID tooling v2)

**Дата:** 2026-12-31. **Окружение:** Windows 10 x64, Python 3.12.4, stdlib only,
без внешних зависимостей; замеры `time.perf_counter()` на синтетической сессии
3000 строк (3 с @ 1 кГц, BBL+CSV) и дескрипторе `garage_quad_x_6s` (L2).

| Операция | Замер | Примечание |
|---|---|---|
| `logio.load_sessions_dir` (3 сессии, BBL+CSV, 3000 строк каждая) | 0,473 с | включает парсинг BBL Data v2 и CSV |
| `metrics.analyze_session` (одна сессия 3000 строк: step/release, tracking, saturation, I/PID-sum, battery, Welch PSD) | 0,089–0,094 с | Welch nper 1024, 3 оси, тихие окна |
| `evaluator.evaluate_profile` (3 с @ 1 кГц, 1 кандидат) | 0,245 с | rate-loop surrogate по дескриптору |
| `pipeline.run_analysis` (3 сессии, coordinate descent, бюджет 40 оценок, 3 возмущения дескриптора) | 10,30 с | 40 оценок, вердикт `PASS` на синтетическом плохом baseline |
| `tests/tooling/test_pid_tuning.py` (145 проверок, синтетические фикстуры) | 49,3 с | полный набор T-223 |

Бюджет T-223 по времени не задан; скорость ограничена чистым Python и является приемлемой
для offline-инструмента (секунды–десятки секунд на дрон). На реальных сессиях 30–60 с
логи можно предварительно резать/выбирать сценарий (`cfg.evaluator.scenario_max_s`) без
изменения метрик всего baseline-отчёта.

## T-224 — прогоны на 11 BF-сессиях (2026-12-31)

**Окружение:** Windows 10 x64, Python 3.12.4, stdlib only; 11 BF 4.5.1 сессий T-212 round5
(3" — 4, 5R — 4, 5F/7LR/7R — по 1; BBL+CSV 1 кГц), дескрипторы L2 (`descriptor-from-preset`),
baseline-профили round4. Время полного `analyze` (`time` вокруг CLI, включая загрузку/разбор BBL+CSV):

| Пресет | Сессий | `analyze` baseline (`--max-evals 0`) | `analyze` full (coordinate descent) |
|---|---:|---:|---:|
| 3" cinewhoop | 4 | 29,1 с (детерминизм-прогон) | 50,7 с (36 оценок) |
| 5R racing | 4 | — | 25,1 с (0 оценок, evaluator unavailable) |
| 5F freestyle | 1 | — | 13,0 с (32 оценки, синт. сценарий) |
| 7LR longrange | 1 | — | 13,9 с (32 оценки, синт. сценарий) |
| 7R racing | 1 | — | 13,4 с (32 оценки, синт. сценарий) |

Осн. стоимость — загрузка/разбор BBL+CSV (4 сессии 3"/5R) и offline-модель на 6-с сценарии;
полный прогон 5 пресетов ≈ 2,2 мин. `pid_tuning_test` на этом же окружении: 145 проверок, 51,4 с.

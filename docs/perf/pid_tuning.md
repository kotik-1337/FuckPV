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

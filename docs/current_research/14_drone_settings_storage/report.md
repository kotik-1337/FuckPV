# 14 — Хранение настроек дронов (T-217, ADR-046): сравнение вариантов, применение на лету, архитектура и миграция

**Роль:** Deep Researcher
**Дата:** 2026-12-31
**Статус:** review
**Якоря:** `docs/adr/ADR-045-remove-cleanroom-bf-only.md`, `docs/adr/ADR-046-ui-betaflight-settings-projection.md`, `docs/adr/ADR-040-fc-flight-control-parity-profile.md`, `docs/PRODUCT_DECISIONS.md`, `docs/STATUS.md` (T-217…T-219, T-224, T-225, T-231, T-250), `src/app/mt_app.c`, `src/app/app_settings.c/.h`, `src/app/app_graphics.c/.h`, `src/app/app_hid_device.c`, `src/app/app_web_storage.c/.h`, `src/app/app_bf_bridge.c/.h`, `src/app/mt_web.c`, `src/app/mt_web_runtime.c`, `src/fc_sitl/fc_betaflight.c`, `src/fc_sitl/fc_parity.c/.h`, `src/fc_sitl/bf_host/bf_host.h`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, `src/fc_sitl/patches/0031…0043`, `src/app/mt_sim_fc.c`, `src/app/app_presets.c`, `presets/drone_*.json`, `docs/handoff/mt_app.md`, `docs/handoff/fc_sitl.md`, `docs/handoff/web_runtime.md`, `docs/current_research/13_pid_tuning_ai/report.md`, `docs/current_research/15_pid_tuning_algorithm/report.md`, исходники Betaflight 4.5.1 `msp.c`/`cli.c`/`pid.h`/`controlrate_profile.*`/`pg.h` (GitHub, 2026-12-31).
**Рабочая папка:** `docs/current_research/14_drone_settings_storage/`

Краткий вывод: рекомендуется **гибридный вариант** — единый общий EEPROM/NVM Betaflight 4.5.1 (`betaflight_eeprom.bin`, формат `MTBF`) остаётся единственным runtime-источником истины для всех настроек дрона и общих привязок/режимов/RC/OSD, а PID/рейты/фильтры/TPA/AG/FF и связанные управляющие параметры каждого дрона хранятся в **версионируемом per-drone JSON-профиле управления** (`format_version: 1`) как шаблон/снимок для переключения дрона, миграции и бэкапа. При выборе дрона профиль применяется к реальным PG Betaflight **на лету, без reboot**, через host-HAL/MSP-путь с переинициализацией фильтров/PID/RC (`pidInitConfig`, `pidInitFilters`, `gyroInitFilters`, `initRcProcessing`) и сохраняется в общий EEPROM; изменения из UI/Configurator всегда идут в BF, а JSON синхронизируется из BF (BF — приоритетный источник при конфликте). Вариант «отдельный EEPROM на пресет» отклоняется для MVP из-за дублирования общих привязок и усложнения Configurator/миграции; BF PID/rate profiles и localStorage/внешнее хранилище допустимы только как вспомогательные механизмы.

---

## 1. Вопросы и рамка исследования

- **Тема:** T-217 — ресёрч хранения настроек дронов (ADR-046): выбор модели хранения PID/рейтов/фильтров/TPA/AG и связанных параметров управления для разных дронов при единственном общем Betaflight NVM, механизм применения при переключении дрона, совместимость с Betaflight Configurator 10.x и BF 4.5.1, миграция/бэкап/сброс, путь к T-218/T-219 и ограничения web/T-250.
- **Вопросы:**
  1. Сравнить варианты хранения: отдельный EEPROM/снимок на пресет; общий EEPROM Betaflight + PID/рейты/фильтры/TPA/AG в JSON с применением через CLI/MSP; гибридные и иные варианты (BF PID/rate profiles, overlay поверх общего EEPROM, внешнее хранилище, версионируемые снапшоты, localStorage в web).
  2. Проверить применение настроек на лету без reboot; общие привязки/аппаратные настройки; совместимость с Betaflight Configurator 10.x; миграцию/бэкап/сброс; совместимость с BF 4.5.1; поведение при переключении дронов и будущих сборках гаража/новых классах; ограничения web/T-250 localStorage и путь к T-218/T-219.
  3. Дать рекомендуемую архитектуру хранения и миграции, схему данных/версионирование, единый источник истины (BF vs JSON), точки интеграции с UI/Configurator/переключением дрона, риски и критерии приёмки для T-218/T-219; подготовить ADR (проект `docs/adr/ADR-047-drone-settings-storage.md`).
  4. Оформить отчёт по шаблону Deep Researcher, обновить индекс `docs/current_research/README.md`, перечислить PO-вопросы.
- **Входит в рамки:** анализ существующего кода хранения настроек и BF NVM; разбор поведения BF 4.5.1 MSP/CLI и PG; сравнение альтернатив; предложение схемы/архитектуры/миграции/критериев приёмки T-218/T-219; project ADR.
- **Не входит:** изменение кода, тестов, пресетов, ассетов, `research/`, `include/mt_api/`, `docs/STATUS.md`, `docs/ORCHESTRATOR_LOG.md`, чужих документов; сборка/прототипирование на host-HAL; проверка реального GUI и физического пульта; принятие решения за PO/оркестратор; обновление Betaflight выше 4.5.1.
- **Метод:** прочитаны регламенты и ADR, текущий код и патчи host-HAL, handoff-документы, пресеты и фикстуры/логи доказательств; выполнены read-only поиски по репозиторию; сверены ключевые места исходников Betaflight 4.5.1 на GitHub (тег `4.5.1`, дата обращения 2026-12-31); проверки docs-only: `check_mojibake`, `git diff --check`. Внешние исходники использованы только для подтверждения поведения MSP/CLI/PG; проектное поведение подтверждено патчами и тестами репозитория.

## 2. Выводы

| Вывод | Значение/факт | Источник |
|---|---|---|
| Единственный FC backend | Betaflight 4.5.1 SITL на desktop и WASM; cleanroom удалён | ADR-045, `docs/STATUS.md` |
| UI — представление BF | Для управляющих дроном настроек единственный источник истины — конфигурация BF; локальная независимая копия недопустима | ADR-046 §1–3 |
| Текущий EEPROM один на всё приложение | `betaflight_eeprom.bin` рядом с `mt_app.exe` (`APP_BF_NVM_FILE`), формат `MTBF` (заголовок 16 Б, записи `[pgn, version, flags, size, data]`, CRC16-CCITT), размер 32768 Б; базовый снимок ~2775 Б | `src/app/mt_app.c:842-1003`, `src/fc_sitl/patches/0034-host-hal-nvm-bg-msp.patch`, `docs/handoff/mt_app.md` T-162, `docs/handoff/evidence/T-162/mt_app-real-configurator.log` |
| Запись NVM | Только явное сохранение: CLI `save`/`defaults`, `MSP_EEPROM_WRITE`, `MSP_SET_OSD_CANVAS`; атомарная запись `.tmp` + rename/MoveFileEx; отключается `--no-save` и headless без `--settings` | патчи 0034, 0037; `mt_app.c:892-1003` |
| Загрузка NVM | `loadEEPROM()` восстанавливает PG по `pgn`/`version`; при валидном NVM `bf_boot` читает parity из PG (`bf_host_parity_readback`), иначе применяет `cfg->parity` (`bf_host_parity_apply`) | патч 0034; `fc_betaflight.c`, `bf_host.h` |
| PID/рейты сейчас в коде, не в пресетах | `presets/drone_*.json` (`format_version: 2`, `kind: pt_drone`) содержат физику/силовую/видео/лимиты, но не PID/рейты/фильтры; PID/рейты/фильтры задаются `fc_parity_default_for_class()` и `bf_host_parity_default_for_class()` по 5 классам; класс выводится из диаметра пропа/числа моторов | grep `presets/*.json`; `src/fc_sitl/fc_parity.c:42-235`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h:21-232`, `src/app/mt_sim_fc.c:77-101` |
| UI пока только читает PID/рейты | `mt_app.c` парсит ответы `MSP_PID` (112) и `MSP_RC_TUNING` (111) в `bf_pid_raw`/`bf_rc_rates` для строки «Дрон/VTX»; пути записи из UI в BF нет | `src/app/mt_app.c:760-815`, `docs/handoff/mt_app.md` (Q13) |
| Применение на лету без reboot подтверждено для BF 4.5.1 | `MSP_SET_PID` → `pidInitConfig(currentPidProfile)`; `MSP_SET_RC_TUNING` → `initRcProcessing()`; `MSP_SET_FILTER_CONFIG` → `validateAndFixGyroConfig()`, `gyroInitFilters()`, `pidInitFilters()`; `MSP_SET_PID_ADVANCED` → `pidInitConfig`, `initEscEndpoints`, `mixerInitProfile`; `MSP_SELECT_SETTING` → `changePidProfile`/`changeControlRateProfile`; `MSP_EEPROM_WRITE` → `writeEEPROM()+readEEPROM()` | Betaflight 4.5.1 `src/main/msp/msp.c` (GitHub, 2026-12-31), `controlrate_profile.c`, `pid.h` |
| CLI `save` делает reboot, `set` — нет | `cliSave()` = `writeEEPROM()` + `cliReboot()`; `cliSetVar()` пишет PG в памяти без переинициализации фильтров; для полного набора полей и без reboot нужен host-HAL/MSP-путь или новый apply-hook | Betaflight 4.5.1 `src/main/cli/cli.c`; патчи 0031/0034 |
| MSP покрывает не все поля ADR-040 | `MSP_SET_PID_ADVANCED` не содержит, например, `tpa_low_rate/breakpoint/always`, `anti_gravity_cutoff_hz/p_gain`; часть полей (`rc_smoothing`, `midrc/mincheck`, моторные концы) — в других MSP-командах или CLI; полный профиль применяется host-HAL PG-записью или CLI `set` | Betaflight 4.5.1 `msp.c`; ADR-040 словарь; `bf_host_parity_apply` (патч 0031) |
| Configurator 10.x совместим с общим NVM | Реальный BF Configurator 10.9.0 по `tcp://127.0.0.1:5761`: PID-вкладка → «Сохранить» → `BF_NVM_SAVED ... bytes=2775 ok=1` / `BF_NVM_LOAD`; «Сохранить и перезагрузить» → `BF_BRIDGE_REBOOT requested=1`, переподключение работает | `docs/handoff/mt_app.md` T-162; `docs/handoff/evidence/T-162/mt_app-real-configurator.log` |
| Web-хранилище настроек | localStorage-адаптер `app_web_storage.c` с ключами `fuckpv.ui.v1`, `fuckpv.graphics.v1`, `fuckpv.calibration.v1`; лимит значения в JS 65536 Б, при недоступном localStorage — память; настольные форматы не меняются | `src/app/app_web_storage.h`, `web/mt_web_storage.js`, `docs/handoff/web_runtime.md` |
| Web не сохраняет BF NVM | В `mt_web_runtime.c`/`mt_web.c` нет регистрации `fc_nvm_backend`; кэш NVM в `fc_betaflight.c` живёт в памяти и очищается на холодном старте; после перезагрузки страницы BF-настройки не восстанавливаются (кроме заново применённых дефолтов/профиля) | grep `fc_nvm` в `src/app` (только `mt_app.c`); `fc_betaflight.c:205-212` |
| Файлы настроек desktop | `settings_ui.json` (v1), `settings_graphics.json` (v1), `settings_calibration.json` (v2), профиль HID; атомарная запись; пути от каталога `mt_app` (T-174) | `src/app/app_settings.c`, `app_graphics.c`, `app_paths.c`, handoff `mt_app.md` |
| Готового механизма синхронизации JSON↔BF нет | В коде нет per-drone control JSON, нет применения профиля при смене дрона (смена дрона меняет физику/класс и пересоздаёт FC-контекст с parity по классу) | `mt_app.c` (`app_preset_prepare`, `scene_rebind`, `app_scene_commit`), `mt_sim_fc.c` |

## 3. Альтернативы и сравнение

Критерии: **ЕИ** — единый источник истины (ADR-046); **Общ** — общие привязки/режимы/RC/OSD; **Дубл** — отсутствие дублирования; **Лету** — применение без reboot; **Conf** — совместимость с Configurator 10.x и `diff all`; **Мигр** — миграция/бэкап/сброс; **Тест** — тестируемость/детерминизм; **Web** — применимость в web (WASM/localStorage); **Гараж** — масштабирование на новые дроны/классы.

| Вариант | ЕИ | Общ | Дубл | Лету | Conf | Мигр | Тест | Web | Гараж | Риск | Вердикт |
|---|---|---|---|---|---|---|---|---|---|---|---|
| **A. Отдельный EEPROM/снимок `MTBF` на каждый пресет** | BF в активном снимке; при переключении подмена всего NVM | плохо: привязки/режимы/RC/OSD дублируются и расходятся | высокое: N файлов с общей частью | подмена NVM требует перезагрузки FC-контекста или сложной пересборки PG; без reboot не гарантируется | Configurator видит только активный снимок; непонятно, какой файл «главный»; ручные правки в файл не попадают | сложная: N файлов, выбор активного, сброс каждого, бэкап | проще изоляция, но много комбинаций | плохо: localStorage и квота, N снимков по ~2,8 КБ × N | плохо: растёт число файлов и дублирование | высокий: расхождение общих настроек и потеря правок Configurator | **Отклонить для MVP** (допустимо как экспорт/бэкап полного NVM) |
| **B. Общий EEPROM + PID/рейты/фильтры/TPA/AG в JSON, применение через CLI/MSP** | формально BF, но JSON становится вторым редактируемым источником | хорошо: общие настройки в одном EEPROM | среднее: JSON дублирует значения BF, нужна синхронизация | MSP: да для PID/рейтов/фильтров; CLI `set` без переинициализации, `save` — reboot | да, если значения пишутся в PG и сохраняются; Configurator-правки надо ловить | средняя: JSON версионируется, но конфликт «JSON vs BF» не решён | хорошо: JSON схема/валидация | да, через localStorage-адаптер | да: новый дрон = новый JSON | средний: устаревший JSON, перетирание правок Configurator | **Принять как основу, уточнив роль JSON (вариант C)** |
| **C. Гибрид: общий EEPROM (источник истины runtime) + per-drone overlay JSON (шаблон/снимок) + live apply в PG + синхронизация из BF** | **BF — единственный источник истины в runtime**; JSON — версионируемый шаблон/снимок и вход переключения дрона | **да**: привязки/AUX/RC-маппинг/OSD/телеметрия/Blackbox/Serial/Features остаются в общем EEPROM и не входят в overlay | нет второй редактируемой базы: UI читает BF; JSON обновляется из BF при сохранении/переключении | **да**: host-HAL/MSP-путь + `pidInitConfig`/`pidInitFilters`/`gyroInitFilters`/`initRcProcessing`, без reboot; откат при ошибке | **да**: значения в реальных PG, `diff all` и Configurator видят активный профиль; общий EEPROM валиден как `MTBF` | управляемая: миграция существующего NVM + генерация профилей из дефолтов класса; бэкап/сброс | высокая: чистая схема/валидация/round-trip/детерминизм | да: в web JSON в localStorage, применяется в in-memory BF при старте/смене дрона | **да**: новый дрон = новый JSON + запись `drone_id`; новые классы без правок кода | средний: нужен строгий allowlist полей и правило конфликтов (BF wins) | **Рекомендуется** |
| **D. Только BF PID/rate profiles как слоты дронов** | BF — источник истины | общие настройки в EEPROM | нет JSON-дублирования | `MSP_SELECT_SETTING` переключает профили на лету | Configurator видит профили, но UX слотов неочевиден; имена профилей ограничены 8 символами | миграция простая, но масштаб ограничен числом слотов | средняя: зависит от слотов и глобальных фильтров | ограничено теми же слотами | **плохо**: `PID_PROFILE_COUNT`/`CONTROL_RATE_PROFILE_COUNT` малы (оценка: 3/6; точное число не проверено), а гироскопические фильтры (`gyroConfig`) общие для всех профилей; garage > слотов | высокий: смешение глобальных и профильных настроек, путаница в Configurator | **Не как основа**; допустимо как внутренний слот активного дрона |
| **E. Внешнее хранилище/БД как главный источник** | нарушает ADR-046 | возможно | высокое | требует импорта в BF | Configurator-правки теряются/конфликтуют | сложная | внешняя зависимость | плохо | масштабируемо | высокий | **Отклонить**; допустимо только как место бэкапов/экспорта |
| **F. localStorage в web (T-250)** | только транспорт для JSON-настроек web; BF-настройки в памяти | web-аналог общего слоя | ограничение по квоте | применяется при старте/смене дрона | Configurator в web не подключён (мост desktop) | версии ключей `fuckpv.*.v1` | тестируется Node/browser e2e | нативный | ограничено лимитом ключа 64 КБ | средний: потеря при очистке хранилища, приватный режим | **Использовать как адаптер для вариант C в web** |

Дополнительные наблюдения по альтернативам:

- **Вариант A** ближе всего к «одна прошивка — один FC — один EEPROM» отдельного реального дрона, но в симуляторе один пилот и одни привязки пульта; дублирование общих настроек в N снимках противоречит ADR-046 (нет единого источника для общих привязок) и усложняет Configurator (правки в активном файле не попадают в другие). Полный `MTBF`-снимок полезен как формат бэкапа/экспорта, но не как основная модель.
- **Вариант B** буквально («JSON — главный источник, BF — производный») даёт риск устаревшего JSON и перетирания правок Configurator. Тот же набор данных работает надёжно, если JSON — **шаблон/снимок**, а runtime-истина — BF (вариант C). Критичный подвопрос — полный охват полей через MSP/CLI: `MSP_SET_PID`/`MSP_SET_RC_TUNING`/`MSP_SET_FILTER_CONFIG`/`MSP_SET_PID_ADVANCED` покрывают большинство полей ADR-040 и переинициализируют фильтры/PID/RC на лету, но не все (например, `tpa_low_*`, `anti_gravity_cutoff_hz`, `anti_gravity_p_gain`); для полноты нужен host-HAL apply-hook с записью в PG и переинициализацией (аналог `bf_host_parity_apply`, вызываемый не только в `bf_host_init`).
- **Вариант D** (BF PID/rate profiles) полезен как механизм хранения активного профиля в пределах одного EEPROM (Configurator умеет переключать профили через `MSP_SELECT_SETTING`), но ограничен малым числом слотов, общими гироскопическими фильтрами и отсутствием связи «слот → дрон». В варианте C можно писать значения активного дрона в активный слот `profile`/`rateprofile` (или зарезервировать слот 0 — вопрос PO), не делая слоты основной моделью.
- **Внешнее хранилище** (отдельные файлы/БД) как главный источник нарушает ADR-046; допустимо для бэкапов/экспорта `diff all` и JSON-архива.

## 4. Анализ/архитектура/механизмы

### 4.1. Что уже есть в проекте

1. **Betaflight — единственный backend (ADR-045).** Все сборки и web используют Betaflight 4.5.1 SITL; публичный `include/mt_api/` не меняется без ADR.
2. **Host-HAL NVM (T-147/T-162/T-164).**
   - Формат `MTBF` (патч `0034`): `"MTBF"`, `u16` версия формата (1), `u16 EEPROM_CONF_VERSION`, `u32` длина payload, `u32` число записей, записи `[u16 pgn, u8 version, u8 flags, u16 size, data]`, `u16 CRC16-CCITT 0xFFFF`; ёмкость `EEPROM_SIZE = 32768`.
   - `loadEEPROM()` читает снимок через `fc_nvm_load()`, восстанавливает записи `pgLoad()` только при совпадении версии PG; если применено 0 записей — снимок невалиден.
   - `writeConfigToEEPROM()` пишет только при `bf_host_nvm_user_save` (выставляется для `MSP_EEPROM_WRITE`/`MSP_SET_OSD_CANVAS`) или в `cliMode` (CLI `save`/`defaults`); служебные `writeEEPROM()` при инициализации датчиков игнорируются.
   - `mt_app` регистрирует файловый backend: `betaflight_eeprom.bin` рядом с `mt_app.exe` (T-162), атомарная запись `.tmp` + `MoveFileExA(REPLACE_EXISTING|WRITE_THROUGH)`/`rename`, лог `BF_NVM_LOAD/SAVED`; отключение `--no-save` и headless без `--settings`.
   - В `bf_boot` при загруженном NVM parity-профиль читается из PG (`bf_host_parity_readback`), иначе применяется канонический `cfg->parity` (`bf_host_parity_apply`). Это уже даёт правило «сохранённый BF важнее дефолтов кода».
   - Шрифт OSD хранится отдельно: `betaflight_osd_font.bin` (`MTFO` + len + CRC, патч 0034/0037, `fc_betaflight.c:130-203`).
3. **Настройки UI/симулятора** — отдельные файлы `settings_ui.json`, `settings_graphics.json`, `settings_calibration.json` v2, профиль HID; атомарная запись `.tmp` → rename (`app_settings.c`), пути от каталога `mt_app` (`app_paths.c`, T-174). Это локальные настройки UI/симулятора по ADR-046 §40–43; они не управляют дроном.
4. **Пресеты дронов** — `presets/drone_*.json` (`format_version: 2`, `kind: "pt_drone"`) с `body`, `powertrain`, `video_link`, `powertrain_limits`; PID/рейтов/фильтров в файлах нет. PID/рейты/фильтры/TPA/AG задаются в C: `fc_parity.c` (`fc_parity_default_for_class`) и `fc_parity_bf_defaults.h` (`bf_host_parity_default_for_class`) для классов 3", 5", 5" racing, 7", 7" racing; класс определяется в `mt_sim_fc.c` по диаметру пропа и числу моторов/racing-признаку. Это по сути уже «per-class JSON в коде», не привязанный к конкретному пресету.
5. **Переключение дрона** в `mt_app.c`: `app_preset_prepare()` читает пресет и `video_link`, `app_world_prepare()`/`app_scene_commit()` создают/пересоздают сцену и FC-контекст (`mt_sim_fc`), `scene_rebind()` делает то же при смене уровня/дрона. Общего EEPROM при этом не меняет: активный `betaflight_eeprom.bin` остаётся тем же, а parity-профиль берётся из NVM, если NVM валиден (иначе — дефолт класса). Значит, без изменений при переключении дрона BF продолжает работать с PID/рейтами предыдущего дрона или дефолтами класса — это и есть текущий разрыв, который закрывает T-218/T-219.
6. **UI «Дрон/VTX»** сейчас читает только `MSP_PID`/`MSP_RC_TUNING` для отображения (`bf_pid_raw`, `bf_rc_rates`), запись из UI отсутствует. Мост Configurator (`app_bf_bridge.c`, `127.0.0.1:5761`) уже даёт полный MSP/CLI-доступ к живому `fc_ctx`.
7. **Web (T-231/T-250).** `app_web_storage.c` сериализует/разбирает `ui_settings`, `ui_gfx_settings`, `hid_profile` и UI-local поля; ключи `fuckpv.ui.v1`, `fuckpv.graphics.v1`, `fuckpv.calibration.v1`; JS-адаптер `web/mt_web_storage.js` использует `localStorage`, лимит значения 65536 Б, fallback в память. BF NVM в web не регистрируется (только кэш в памяти `fc_betaflight.c`), поэтому после перезагрузки страницы настройки BF не переживают сессию; T-250 лишь расширил UI-local ключи.

### 4.2. Применение на лету без reboot (ответ на открытые подвопросы ADR-046 №1–2)

Проверено по исходникам Betaflight 4.5.1 (GitHub, 2026-12-31) и патчам/тестам проекта:

| Механизм BF 4.5.1 | Что меняет | Переинициализация | Reboot | Примечание |
|---|---|---|---|---|
| `MSP_SET_PID` | P/I/D текущего `pidProfile` | `pidInitConfig(currentPidProfile)` | нет | Применяется на лету; `F` сюда не входит |
| `MSP_SET_RC_TUNING` | рейты/экспо/`rate_limit`/`rates_type`/throttle limit текущего rate-профиля | `initRcProcessing()` | нет | Покрывает ACTUAL-рейты и лимиты |
| `MSP_SET_FILTER_CONFIG` | `gyroConfig` (LPF1/2, dyn LPF), фильтры `pidProfile`, dyn notch, RPM filter | `validateAndFixGyroConfig()`, `gyroInitFilters()`, `pidInitFilters(currentPidProfile)` | нет | Прямой путь для фильтров |
| `MSP_SET_PID_ADVANCED` | FF (F, boost, smooth, jitter, averaging, transition, max rate), D_MIN, `iterm_relax*`, AG gain (u16), `throttle_boost`, TPA (mode/rate/breakpoint), `vbat_sag`, `pidSum`/`iterm` лимиты и др. | `pidInitConfig`, `initEscEndpoints`, `mixerInitProfile` | нет | Не все поля ADR-040: нет `tpa_low_*`, `anti_gravity_cutoff_hz`, `anti_gravity_p_gain`, части фильтров/RC-smoothing |
| `MSP_SET_MOTOR_CONFIG` / прочие MSP_SET_* | моторные концы, часть RC/прочих PG | по реализации BF | нет | Покрытие конкретных полей ADR-040 требует отдельной проверки в T-218 |
| `MSP_SELECT_SETTING` / `MSP_COPY_PROFILE` | выбор/копирование PID- или rate-профиля | `changePidProfile`/`changeControlRateProfile`/`initRcProcessing` | нет | Ограничено числом слотов; фильтры гироскопа общие |
| `MSP_EEPROM_WRITE` | запись PG в EEPROM/NVM | `writeEEPROM()` + `readEEPROM()` | нет | В host-HAL сохраняет `MTBF`-файл (патч 0034/0037) |
| CLI `set <name> = <val>` | запись значения в PG в памяти (через `cliSetVar`) | нет | нет | Не переинициализирует фильтры/PID-конфиг; изменения действуют в RAM до выхода/перезапуска |
| CLI `save` | `writeEEPROM()` + `cliReboot()` | reboot | **да** (флаг `FC_STATUS_REBOOT_REQUIRED`; приложение делает `fc_reset`/перезагрузку NVM) | В проекте `fc_msp_service()`/`app_bf_bridge` обрабатывают reboot-флаг |
| `bf_host_parity_apply()` (проект, патч 0031) | запись всех полей ADR-040 в реальные PG (`pidProfile`, `controlRateProfile`, `gyroConfig`, `rxConfig`, `motorConfig`, `mixerConfig`) | вызывается в `bf_host_init` до `mixerInit`/`pidInit`/`gyroInitFilters` | требует переинициализации после вызова | Для live-применения нужен новый host-хук: запись + `validateAndFixGyroConfig`/`gyroInitFilters`/`pidInitFilters`/`pidInitConfig`/`initRcProcessing` без reboot |

Вывод: **применение PID/рейтов/фильтров/TPA/AG на лету без reboot технически возможно** (MSP-команды делают это штатно; host-HAL может повторить тот же путь записью в PG + переинициализация). CLI `set` без `save` не переинициализирует фильтры и не является полноценным механизмом live-apply, а CLI `save` по определению перезагружает FC. Для T-218/T-219 рекомендуется единый сервис применения: (а) предпочтительно — прямой host-HAL apply-hook для полного набора полей ADR-040 + переинициализация; (б) при необходимости совместимости с Configurator/внешними инструментами — те же значения видны в PG и `diff all`, сохранение через штатный `MSP_EEPROM_WRITE`/`writeEEPROM` (без reboot); (в) CLI `set`/`save` использовать как резервный/диагностический путь и для полного сброса (`defaults`).

### 4.3. Общие и per-drone настройки (ответ на подвопрос №4)

Разделение по критерию «меняется ли от дрона к дрону» и ADR-046 §36–43:

**Общие (хранятся только в общем EEPROM, не входят в per-drone overlay):**
- привязки/режимы: `MODE_RANGES`/AUX, BOX-режимы (ARM, AIRMODE, BEEPER, OSD, FLIP OVER AFTER CRASH и т.п.);
- маппинг каналов RC, протокол приёмника, failsafe, `serial`, features, hardware/board/gyro-device, OSD-конфигурация/телеметрия/Blackbox, VTX table/настройки, калибровки датчиков, `systemConfig`/имена;
- общий OSD-шрифт (`betaflight_osd_font.bin`), общие UI/графика/калибровка пульта (desktop-файлы).

**Per-drone overlay (профиль управления дроном, JSON):**
- PID: `pid[roll/pitch/yaw].P/I/D/F`, `d_min[3]`;
- PID advanced: `d_min_gain/advance`, `iterm_relax*`, `tpa_*` (включая `tpa_low_*`), `anti_gravity*`, `feedforward*`, `throttle_boost*`, `pidSumLimit*`, `itermLimit`, `yaw_lowpass_hz`, `vbat_sag_compensation`, `throttle_boost_cutoff`, `itermWindupPointPercent` и связанные поля ADR-040;
- rates: `rates_type = ACTUAL` (в проекте единый ACTUAL), `rc_rate[3]`, `rate[3]`, `expo[3]`, `rate_limit[3]` (текущий rate-профиль);
- фильтры: `gyro_lpf1_dyn_min/max_hz`, `gyro_lpf1_dyn_expo`, `gyro_lpf1_static_hz`, `gyro_lpf2_static_hz`, `dterm_lpf1_dyn_min/max_hz`, `dterm_lpf1_dyn_expo`, `dterm_lpf1_static_hz`, `dterm_lpf2_static_hz`, типы LPF/notch, dyn-notch/RPM-фильтр (если входят в профиль класса);
- моторные концы/поведение: `minthrottle`, `maxthrottle`, `mincommand`, `motor_idle`/RPM-зависимые параметры, если отличаются классом (например, 3" cinewhoop vs 7" LR), `motor_output_limit` (если используется);
- **спорные поля (решение PO):** `rc_smoothing_mode/auto_factor/cutoffs`, `rc_center_us`/`midrc`, `mincheck_us`, `rc_deadband_us`/тримы — по умолчанию предлагается считать общими (пилот/пульт), но `rc_smoothing` может зависеть от класса; `craft_name` — можно оставить общим или per-drone.

Жёсткое правило: overlay **не содержит** привязок, AUX, RC-маппинга, OSD, Blackbox, serial, features; применение overlay никогда не переписывает эти PG-группы.

### 4.4. Единый источник истины и конфликты (ответ на подвопрос №3)

- **В runtime источник истины — Betaflight (PG в памяти и общий EEPROM).** UI читает значения из BF (MSP/API FC) при открытии экрана/подключении/изменении; не хранит независимую «главную» копию PID/рейтов/фильтров в `settings_ui.json`.
- **Per-drone JSON** — версионируемый **шаблон и снимок** («профиль дрона по умолчанию» + последний сохранённый снимок для переключения/бэкапа/экспорта). Он не является источником для отображения текущих значений.
- **Изменение из UI:** UI → сервис применения → запись в PG BF + переинициализация (live) → сохранение в общий EEPROM (по политике: явное «Сохранить» или автосохранение — вопрос PO) → обновление снимка JSON активного дрона (атомарно; ошибка записи JSON не отменяет изменения в BF, логируется).
- **Изменение из Configurator/CLI:** меняет BF (PG и/или EEPROM). UI при следующем открытии/обновлении/после активности моста перечитывает BF и показывает актуальное; **BF является приоритетом**, устаревший JSON никогда не перетирает более свежие значения BF. Снимок JSON активного дрона обновляется из BF при явном сохранении/переключении дрона (или по кнопке «Сохранить профиль дрона»); при расхождении JSON и BF UI может показать предупреждение «профиль дрона отличается от текущих настроек BF» с выбором «взять из BF» / «применить профиль» — вопрос UX для PO.
- **Переключение дрона:** прочитать JSON целевого дрона → провалидировать → применить overlay в PG (live, с переинициализацией) → сохранить общий EEPROM → запомнить активный `drone_id` → обновить UI/OSD/телеметрию. Общие PG не трогаются. Если какой-то параметр требует reboot (вне allowlist) — переключение не должно молча менять общие настройки; либо запретить такой параметр в overlay, либо выполнить штатный сценарий перезагрузки FC с явным уведомлением (в MVP не требуется, если allowlist покрыт live-путём).

### 4.5. Совместимость с Betaflight Configurator 10.x и BF 4.5.1

- Значения overlay записываются в реальные PG, поэтому Configurator 10.x (подключение `tcp://127.0.0.1:5761`, проверено на 10.9.0) видит актуальные PID/рейты/фильтры; `diff all` отражает изменения; сохранение из Configurator (`MSP_EEPROM_WRITE`/«Сохранить и перезагрузить») пишет тот же `betaflight_eeprom.bin` (`MTBF`) и не ломает приложение (T-162/T-164).
- После внешних правок Configurator UI обязан перечитать BF (не показывать кэш).
- `MTBF` содержит `EEPROM_CONF_VERSION` и версии PG; при смене версии BF/структур PG несовместимые записи пропускаются (`pgLoad`), при нуле применённых — снимок считается невалидным. Для MVP версия BF зафиксирована 4.5.1 (PRODUCT_DECISIONS: апгрейд BF — post-MVP); миграция при будущем апгрейде — отдельная задача/ADR.
- Ограничение: не все поля ADR-040 доступны через legacy MSP-команды; для их live-применения нужен host-HAL apply-hook (см. §4.2) или CLI (`set` + переинициализация/`save` с reboot). DNS/внешние зависимости не требуются.

### 4.6. Web/T-250 и localStorage (путь к T-218/T-219)

- В web сейчас нет файловой системы и нет файлового backend BF NVM; `fc_betaflight.c` хранит NVM только в памяти (кэш живёт до конца процесса/холодного старта). `app_web_storage.c` хранит только UI/graphics/calibration (`fuckpv.*.v1`), лимит значения 65536 Б, fallback в память.
- Предлагаемый путь для web:
  - добавить версионированный ключ `fuckpv.drone_control.v1` (можно один активный профиль для MVP или карту `{drone_id: profile}` в пределах лимита; JSON профиля — порядка 1–3 КБ, запас большой) через тот же `app_web_storage`-адаптер;
  - при старте web: загрузить профиль активного дрона (или дефолт класса, если ключа нет) и применить его в in-memory BF до старта полёта; при смене дрона/сохранении — обновить ключ; при битом/переполненном ключе — не ронять приложение, использовать дефолт и предупреждение;
  - `settings_ui.json`-совместимые форматы не менять; T-250 localStorage-ключи не ломать (аддитивно).
- Ограничения web: нет постоянного доступа Configurator к web-сборке (мост — desktop), нет файла `betaflight_eeprom.bin`; поэтому в web «источник истины» — in-memory BF + JSON-профиль в localStorage как персистентный шаблон; общие привязки/режимы web задаются дефолтами/UI и живут в памяти сессии (если не добавлен отдельный механизм их сохранения — вопрос PO/объём MVP).

### 4.7. Будущий гараж и новые классы

Схема профиля не должна содержать имя класса как обязательное вычисляемое поле. `drone_id` — произвольный строковый идентификатор; профиль читается из `presets/` (поставляемые) или пользовательского каталога (гараж); новые классы/сборки добавляются файлом профиля без изменения кода, как и требует RESEARCH-15 (дескриптор платформы + профиль тюнинга). `class`/`name` — только метки/подсказки. Для гаражных дронов, у которых физика/дескриптор ещё не готовы, допускается профиль управления по умолчанию/копия ближайшего по физике, без автоматического выбора PID по имени класса.

## 5. Математика и алгоритмы

Специальной математики нет; ключевые формальные правила:

- **Канонический JSON и версия.** `format_version` — целое, увеличивается при несовместимом изменении; `schema_version` (в `$schema`) — URI `urn:fuckpv:schema:drone_control:v1`. Парсер: неизвестная мажорная версия → ошибка без применения (BF не меняется); отсутствующие необязательные поля → дефолт BF/класса; неизвестные ключи → игнорировать с предупреждением (forward-compatible), но не записывать в PG.
- **Ограничения значений.** Диапазоны — BF 4.5.1 CLI/PG-валидация (например, `rate_limit` 200..1998, PID P/I/D 0..255, F 0..2000, `rc_rate` 1..100, `expo` 0..100, `rate` 0..200/200 — по `ratesSettingLimits[RATES_TYPE_ACTUAL]`; `tpa_rate` 0..100, `tpa_breakpoint` 1000..2000, `anti_gravity_gain` 0..255 и т.д. — уточнить в T-218 по `settings.c` BF). Валидация при загрузке и при записи; ошибка → отказ/предупреждение, не частичная запись.
- **Применение overlay.** Функция `apply_profile(profile)`: для каждого поля allowlist — записать в соответствующий PG (или MSP-команду), затем вызвать переинициализаторы (`pidInitConfig`, `pidInitFilters`, `gyroInitFilters`, `validateAndFixGyroConfig`, `initRcProcessing`, при необходимости `mixerInitProfile`/`initEscEndpoints`), затем проверить readback (`bf_host_parity_readback`/MSP_GET_*): сравнение всех полей allowlist с профилем (допуск только для флоат-представлений/масштабов, иначе точное равенство целых). При ошибке — восстановить предыдущие значения из снимка/PG-копии и не писать EEPROM.
- **Снимок/конфликт.** `snapshot(BF) → profile` читает PG в формате профиля (round-trip). При старте: общий EEPROM уже содержит активный дрон; профиль активного дрона из JSON применяется только если EEPROM невалиден/пуст или явно выбран другой дрон; иначе BF считается актуальным (правило «BF wins»). Если в EEPROM активный дрон не совпадает с сохранённым `active_drone_id`, выполняется переключение на `active_drone_id`.
- **Детерминизм.** Применение одного и того же профиля из одинакового состояния PG даёт одинаковые значения и `fc_state_hash` (MSP/CLI-трафик сам по себе хеш не меняет — тест `test_msp_hash_invariant`); меняются только настройки, влияющие на поведение. Время/случайность в формате профиля не участвуют в вычислениях (метка `updated_at` — только метаданные, не влияет на сравнение).

## 6. Данные и форматы

### 6.1. Предлагаемая схема per-drone профиля (JSON, `format_version: 1`)

Расположение (предложение):
- поставляемые профили по умолчанию: `presets/control/<drone_id>.json` (или секция `control_profile` в `presets/drone_*.json` — вопрос PO; отдельный файл проще версионировать и не раздувать пресет физики);
- пользовательские/изменённые снимки: каталог данных рядом с `settings_ui.json`/`betaflight_eeprom.bin` (`drone_control_<drone_id>.json`), не перезаписываются обновлением приложения;
- web: ключ `fuckpv.drone_control.v1` в localStorage (один профиль или карта — см. §10 PO-вопросы).

Пример структуры (поля — в единицах BF 4.5.1; имена полей — по возможности совпадают с CLI BF и `fc_parity_profile` ADR-040):

```json
{
  "$schema": "urn:fuckpv:schema:drone_control:v1",
  "format_version": 1,
  "drone_id": "drone_5_freestyle",
  "name": "5\" Freestyle",
  "source": "preset",
  "profile_version": 1,
  "rates": {
    "rates_type": "ACTUAL",
    "rc_rate": [7, 7, 7],
    "rate": [67, 67, 70],
    "expo": [0, 0, 0],
    "rate_limit": [1998, 1998, 1998]
  },
  "pid": {
    "p": [36, 38, 58],
    "i": [66, 70, 16],
    "d": [50, 56, 54],
    "f": [104, 108, 120],
    "d_min": [42, 46, 0]
  },
  "pid_advanced": {
    "d_min_gain": 37,
    "d_min_advance": 20,
    "iterm_relax": "RP",
    "iterm_relax_type": "SETPOINT",
    "iterm_relax_cutoff_hz": 15,
    "tpa_mode": "D",
    "tpa_rate_pct": 24,
    "tpa_breakpoint_us": 1350,
    "tpa_low_rate_pct": 20,
    "tpa_low_breakpoint_us": 1050,
    "tpa_low_always": false,
    "anti_gravity_gain": 60,
    "anti_gravity_cutoff_hz": 5,
    "anti_gravity_p_gain": 60,
    "feedforward_smooth_pct": 32,
    "feedforward_jitter": 8,
    "feedforward_boost": 6,
    "feedforward_max_rate_pct": 90,
    "throttle_boost_pct": 2,
    "throttle_boost_cutoff_hz": 20,
    "pid_sum_limit": 500,
    "pid_sum_limit_yaw": 400,
    "iterm_limit": 400,
    "iterm_windup_pct": 85,
    "yaw_lpf_hz": 160,
    "vbat_sag_compensation": 0
  },
  "filters": {
    "gyro_lpf_min_hz": 200,
    "gyro_lpf_max_hz": 400,
    "gyro_lpf_expo": 5,
    "gyro_lpf2_hz": 250,
    "dterm_lpf_min_hz": 75,
    "dterm_lpf_max_hz": 150,
    "dterm_lpf_expo": 5,
    "dterm_lpf2_hz": 150
  },
  "motor": {
    "minthrottle_us": 1070,
    "maxthrottle_us": 2000,
    "mincommand_us": 1000
  },
  "notes": "Числовые значения в примере — иллюстрация структуры; фактические значения — из fc_parity_bf_defaults.h/ADR-040 на момент T-218."
}
```

Примечания к схеме:
- точные значения и полный перечень полей — в T-218; пример выше показывает группировку и единицы, а не утверждает конкретные числа (они должны быть синхронизированы с `fc_parity.c`/`fc_parity_bf_defaults.h`/ADR-040);
- `rates_type` в проекте фиксирован `ACTUAL` (ADR-040; `bf_host_parity_apply` отвергает иной тип), но поле хранится для явности и будущей совместимости;
- `pid_advanced`/`filters`/`motor` — только поля из allowlist; при отсутствии поля — дефолт BF/класса, при неизвестном ключе — предупреждение;
- в JSON не хранятся привязки/AUX/RC-маппинг/OSD/Blackbox/Serial/Features — они общие в EEPROM;
- `profile_version` — версия содержимого профиля (для истории/отката), `format_version` — версия формата; в T-218 предусмотреть сохранение предыдущей версии в резервном файле/секции для отката.

### 6.2. Формат общего EEPROM/NVM

Остаётся `MTBF` (патч 0034) без изменения: `betaflight_eeprom.bin` рядом с `mt_app.exe`, атомарная запись; в него попадает активный per-drone overlay (в соответствующих PG) и все общие настройки. Для миграции/бэкапа предусмотреть копирование файла (`betaflight_eeprom.bin.bak`/экспорт) перед первой записью T-218 и экспорт `diff all` через CLI как текстовый бэкап.

### 6.3. Хранение активного дрона и привязка к UI

Предлагается аддитивно добавить в `settings_ui.json` (или отдельный `settings_drone.json` — вопрос PO) поле `active_drone_id` (строка) без изменения `format_version: 1` (подход уже применён в T-176/T-250 для аддитивных полей). `ui_state.drone_preset_id` — индекс в списке пресетов, не стабильный идентификатор; для хранения нужен строковый `id` пресета (`drone_5_freestyle` и т.п.). При старте: прочитать `active_drone_id`, найти пресет/профиль, сверить с BF/EEPROM; при отсутствии — выбрать дефолтный пресет и записать id.

## 7. Производительность

- Объём профиля: ~1–3 КБ JSON; запись/чтение атомарным файлом или localStorage — единицы миллисекунд (не в горячем пути; при смене дрона/сохранении/старте). Лимит localStorage 65536 Б на значение (`web/mt_web_storage.js`) с запасом покрывает даже карту из десятков профилей; при хранении карты контролировать суммарный размер и при превышении — предупреждение/отказ с сохранением активного профиля.
- Применение overlay в PG — десятки–сотни присваиваний + переинициализация фильтров/PID (тот же порядок, что `MSP_SET_FILTER_CONFIG`/`MSP_SET_PID_ADVANCED`); на 8 кГц контуре это не влияет на бюджет кадра симуляции, выполняется в меню/паузе/при переключении дрона. Замеры в T-218/T-219: длительность применения < 5 мс (цель, не измерено в этом ресёрче; проверка — в тестах/профилировании).
- `MTBF`-снимок ~2,8 КБ (базовый PG-реестр); запись атомарная, как сейчас (T-162).
- Оперативной нагрузки на горячий путь полёта нет при условии, что live-apply выполняется вне полёта (меню/пауза/на земле); блокировка изменения настроек в ARM — вопрос PO/безопасности.

## 8. Детерминизм и надёжность

- **Детерминизм:** значения профиля — целые/перечисления BF; порядок применения фиксирован (сначала PID/rates/фильтры/advanced, затем переинициализация, затем readback). Одинаковый профиль из одинакового состояния PG даёт одинаковые PG и `fc_state_hash`; метаданные (`updated_at`, `source`, комментарии) в сравнение и хеш не входят. Тест `test_msp_hash_invariant` подтверждает, что MSP/CLI-трафик сам по себе не меняет хеш; тесты T-218 должны проверить, что применение профиля меняет хеш только при изменении значений.
- **Надёжность записи:** атомарная запись `.tmp` → rename (desktop) и обработка ошибок квоты/недоступности (web); битый JSON не применяется и не перезаписывает BF/EEPROM; неизвестная версия формата — ошибка без изменений BF. Перед переключением дрона сохранять снимок текущих PG (для отката), при ошибке применения — откат и ошибка пользователю.
- **Согласованность:** после записи в PG — обязательный readback и проверка; после сохранения — проверка существования/целостности `betaflight_eeprom.bin` (magic/CRC делается при загрузке, но факт записи логируется как `BF_NVM_SAVED ok=1`).
- **Восстановление после сбоя:** при повреждённом NVM host-HAL поднимает дефолты и перезаписывает файл при следующем сохранении; при повреждённом JSON профиля — использовать дефолт класса/пресета и предупреждение, не теряя общий EEPROM (общие привязки сохраняются).
- **Ограничение:** в web нет персистентного BF NVM; надёжность ограничена localStorage (очистка пользователем/приватный режим → потеря профиля, поведение — дефолт + предупреждение).

## 9. Риски

| Риск | Вероятность | Влияние | Смягчение |
|---|---|---|---|
| Расхождение JSON-профиля и фактических PG BF | Средняя | Среднее/высокое (неверные PID при переключении) | BF — источник истины; UI читает BF; снимок JSON обновляется из BF; readback и предупреждение о расхождении; никогда не применять устаревший JSON поверх более свежего BF без явного выбора |
| Правки Configurator не попадают в JSON и теряются при возврате к профилю | Средняя | Среднее | Обновлять снимок из BF при сохранении/переключении; показывать расхождение; предложить «Сохранить профиль из BF»/«Применить профиль» |
| Неполный охват полей ADR-040 через MSP; часть полей требует CLI/reboot | Средняя | Среднее | Host-HAL apply-hook с прямой записью в PG и переинициализацией; allowlist полей; тесты round-trip для каждого поля ADR-040; CLI только для сброса/диагностики |
| Изменение фильтров/PID на лету в полёте (ARMED) небезопасно/не штатно | Средняя | Высокое | Разрешать запись настроек только вне ARM (меню/пауза/на земле) или явно по решению PO; в SITL host-HAL сейчас разрешает save при ARMED (патч 0037) — для UI-пути ввести блокировку/предупреждение |
| Смена версии BF/EEPROM_CONF_VERSION делает старый NVM невалидным | Низкая (в MVP BF 4.5.1 зафиксирован) | Высокое (потеря настроек) | Бэкап `betaflight_eeprom.bin`/`diff all`; версия в `MTBF`; миграция — отдельная задача/ADR; при невалидном снимке — предупреждение и восстановление из JSON-профилей |
| Ошибка/повреждение при атомарной записи JSON/EEPROM | Низкая | Среднее | `.tmp` + rename, резервная копия предыдущей версии, проверка CRC/JSON при чтении, откат при ошибке применения |
| localStorage web: квота/очистка/приватный режим | Средняя | Среднее | Лимит 64 КБ на значение, компактный профиль, fallback в память с предупреждением, не хранить в ключе лишние данные |
| Смешение общих и per-drone настроек (потеря привязок при переключении) | Средняя | Высокое | Строгий allowlist overlay; тесты «общие привязки/AUX/OSD/RC-маппинг не меняются после переключения всех пресетов»; overlay не пишет общие PG |
| Некорректные значения/диапазоны (новые поля, другой класс) | Средняя | Среднее | Валидация по диапазонам BF 4.5.1/ADR-040, тесты границ, отказ без частичной записи |
| Путаница в Configurator из-за использования PID/rate profile slots | Низкая/средняя | Среднее | Не делать слоты основной моделью; писать в активный слот или зарезервировать слот 0 (решение PO); документировать в UI/README |
| Потеря текущих правок UI при смене дрона без сохранения | Средняя | Среднее | Автосохранение/подтверждение/сохранение снимка перед переключением; вопрос политики PO |
| Дублирование логики дефолтов в C и JSON (рассинхрон `fc_parity*` ↔ профили) | Средняя | Среднее | В T-218 сделать генерацию/проверку соответствия дефолтов классам и профилям (unit-тест сравнения readback), единый источник для новых классов — JSON/дескриптор |

## 10. Рекомендации и план проверки/внедрения

### 10.1. Рекомендуемая архитектура (вариант C)

1. **Единый общий EEPROM Betaflight 4.5.1** (`betaflight_eeprom.bin`, формат `MTBF`, без изменения формата в T-218, если не потребуется новое поле) — runtime-источник истины для активного дрона и общих настроек (привязки/режимы/AUX/RC-маппинг/OSD/телеметрия/Blackbox/Serial/Features/калибровки).
2. **Per-drone профиль управления (JSON, `format_version: 1`)** — версионируемый allowlist полей PID/рейтов/фильтров/TPA/AG/FF/моторных концов; поставляемые дефолты — для 3–5 существующих классов/пресетов (сгенерированы из текущих `fc_parity*` и синхронизированы тестом), пользовательские снимки — в каталоге данных. JSON не является независимой базой для отображения; это шаблон/снимок для переключения, миграции, бэкапа и гаражных сборок.
3. **Сервис применения** (модуль уровня app/fc_sitl, приватный, без изменения публичного `include/mt_api/` или с ADR при необходимости публичного API):
   - `read_profile_from_bf()` → профиль (через PG/readback или MSP GET);
   - `apply_profile_to_bf(profile)` → запись в PG (allowlist) + переинициализация фильтров/PID/RC + readback-проверка + откат при ошибке; без reboot;
   - `save_to_eeprom()` → `writeEEPROM`/`MSP_EEPROM_WRITE`-путь (без reboot; в host-HAL `bf_host_nvm_user_save`), атомарная запись файла;
   - `load/save_profile_json()` — схема/валидация/атомарная запись; web-вариант через `app_web_storage`-подобный адаптер/новый ключ.
   - Для host-HAL: расширить приватный интерфейс (аналог `bf_host_parity_apply`) функцией живого применения с переинициализацией; не меняя поведение при старте/ golden (патч-сет и `bf_sitl` контракт — отдельная проверка T-218, при изменении публичного ABI — ADR).
4. **Переключение дрона:** в `app_preset_prepare`/`scene_rebind`/`app_scene_commit` после загрузки пресета/создания FC: загрузить профиль целевого дрона (из поставляемых/пользовательских JSON), применить overlay к PG, сохранить EEPROM, запомнить `active_drone_id`; общие PG не менять. Если целевой профиль отсутствует — использовать дефолт класса (текущее поведение `fc_parity_default_for_class`) и создать/сохранить профиль-снимок.
5. **UI (T-219):** экран «Дрон/VTX» и будущие редакторы читают значения из BF (не из JSON); изменение → сервис применения → BF PG + переинициализация → сохранение (политика PO) → обновление снимка JSON; при внешних изменениях (мост Configurator) — перечитать BF при открытии/обновлении; показывать предупреждение о расхождении профиля и текущих BF-настроек. Нежелательные для изменения параметры (ADR-046 §5) остаются скрытыми/служебными.
6. **Configurator 10.x:** сохранить мост и совместимость `MTBF`; после правок Configurator UI перечитывает BF; общие/активные значения видны в `diff all`.
7. **Web (T-250/T-218):** версионированный ключ `fuckpv.drone_control.v1` (активный профиль или карта в пределах лимита) через существующий механизм `mt_web_storage.js`; применять профиль в in-memory BF при старте/смене дрона; сохранять изменения; при отсутствии/повреждении — дефолт класса + предупреждение. Настольные форматы не менять.
8. **Миграция/бэкап/сброс:**
   - при первом запуске T-218: резервная копия `betaflight_eeprom.bin` (например, `betaflight_eeprom.bin.bak`), снятие текущего PG-снимка активного дрона в JSON, генерация дефолтных профилей из `fc_parity*` с проверкой round-trip;
   - старые `settings_ui.json`/`settings_graphics.json`/`settings_calibration.json` и `input_profile` не меняются (аддитивное `active_drone_id` — по согласованию);
   - существующие пресеты без профиля продолжают работать (fallback на дефолт класса);
   - сброс профиля дрона — к дефолту класса/BF default (через apply/host-путь и сохранение); сброс всех настроек — штатный `defaults`/`fc_reset` с перезаписью NVM; экспорт/импорт JSON-профиля и копии `MTBF`/`diff all` — через UI/CLI-скрипт (T-218).
9. **Проект ADR:** `docs/adr/ADR-047-drone-settings-storage.md` (предложено; на решении PO/оркестратора), дополняет открытый вопрос ADR-046.

### 10.2. Критерии приёмки T-218 (хранение и миграция)

1. Схема `drone_control` v1 (JSON Schema/документ) и валидатор: диапазоны BF 4.5.1, обязательные/необязательные поля, обработка неизвестных ключей/версий; unit-тесты на валидные/невалидные/битые/неизвестную версию/граничные значения.
2. Модуль хранения профилей: чтение/запись атомарно, устойчивость к отсутствию/повреждению файла, отключение по `--no-save`, путь в каталоге данных; профили не перезаписывают пользовательские при обновлении; лог операций.
3. Дефолтные профили для 3–5 существующих пресетов синхронизированы с текущими `fc_parity.c`/`fc_parity_bf_defaults.h` (readback равен дефолтам класса/профиля), без изменения golden-хешей при неизменных настройках; unit/e2e-тест соответствия.
4. Миграция существующего `betaflight_eeprom.bin`: резервная копия создаётся, существующие настройки не теряются, старые форматы настроек читаются как раньше; повторный запуск идемпотентен.
5. API применения/чтения профиля: `apply_profile_to_bf` пишет все allowlist-поля в PG + переинициализирует фильтры/PID/RC + readback; `read_profile_from_bf` возвращает эквивалентный профиль (round-trip) для всех полей ADR-040; общие PG (привязки/AUX/RC-маппинг/OSD/Blackbox/Serial/Features) не изменяются.
6. Сброс/бэкап/экспорт/импорт: сброс к дефолту, восстановление из бэкапа, экспорт JSON и `diff all`; тесты ошибок/отката (частичная запись не остаётся, EEPROM не записан при ошибке).
7. Web-адаптер профиля (если включён в объём T-218/T-219): ключ `fuckpv.drone_control.v1`, квота/битый ключ/приватный режим, отсутствие регрессий существующих `fuckpv.*.v1`.
8. Документация: формат, пути хранения, миграция, ограничения; обновление handoff/README по регламенту задачи (не в этом ресёрче).

### 10.3. Критерии приёмки T-219 (UI/Configurator/переключение)

1. UI читает актуальные PID/рейты/фильтры из BF при открытии экрана/подключении/обновлении; после изменения в UI значение записывается в BF (PG/MSP), переинициализируется и сохраняется в EEPROM; UI показывает фактическое значение после readback, а не локальный кэш.
2. Внешнее изменение в Configurator/CLI отражается в UI после обновления/повторного открытия; устаревшая локальная копия не перетирает BF (тест: изменить Configurator → открыть UI → значение совпадает с BF).
3. Переключение дрона из UI: применяется профиль целевого дрона на лету без reboot (для allowlist полей); после переключения каждого пресета фактические PID/рейты/фильтры/TPA/AG в BF совпадают с профилем (readback), Configurator видит их; общие привязки/AUX/режимы/RC-маппинг/OSD остаются неизменными; при ошибке применения — откат и сообщение.
4. Перезапуск приложения не теряет настройки активного дрона и общий EEPROM; `betaflight_eeprom.bin` валиден (`MTBF`), Configurator подключается и видит `diff all`; «Сохранить»/«Сохранить и перезагрузить» в Configurator работают как раньше.
5. Web: профиль активного дрона из localStorage применяется при старте/смене дрона, изменения сохраняются, перезагрузка страницы восстанавливает; повреждённый/недоступный localStorage не роняет приложение (дефолт + предупреждение).
6. Нет независимой редактируемой копии BF-настроек в `settings_ui.json`/аналогичных файлах (контрактный тест/проверка); настройки UI/симулятора остаются локальными по ADR-046.
7. Тесты UI↔BF↔EEPROM (unit/e2e/Configurator-протокол/web), включая сценарий внешнего изменения и смены дрона; обновлены handoff/README/документация пользователя в объёме задачи.
8. Если PO решит иначе по live-применению/автосохранению — задокументировано отклонение и сценарий перезагрузки FC с тестом.

### 10.4. Пошаговый план проверки/внедрения

1. T-218: схема + модуль хранения + дефолтные профили + миграция/бэкап + host apply-hook (PG + переинициализация + readback) + unit/e2e.
2. T-219: UI-чтение/запись через сервис, переключение дрона, Configurator-совместимость, отсутствие кэша, web-адаптер, e2e UI↔BF↔EEPROM.
3. T-224/T-225 (после T-219): обновление профилей PID/фильтров из универсального алгоритма T-251/T-223 в выбранное хранилище и зеркала BF/дефолтов; приёмка полётов.
4. Обновление handoff/STATUS/журнал — оркестратором после приёмки (в этом ресёрче не меняются).

> Рекомендации — вход для решения оркестратора/product-owner, а не само решение. Проект ADR-047 подготовлен для решения PO.

### 10.5. Вопросы для product-owner (требуют решения до/в начале T-218)

1. **Границы per-drone:** включать ли в overlay `rc_smoothing*`, `midrc/rc_center`, `mincheck`, `rc_deadband/trim`, `minthrottle/maxthrottle/mincommand`, `craft_name`? Рекомендация: PID/рейты/фильтры/TPA/AG/FF + моторные концы — per-drone; привязки/AUX/RC-маппинг/OSD/Blackbox/Serial/Features — общие; `rc_smoothing` и `craft_name` — на решение PO (по умолчанию общие, кроме `minthrottle/maxthrottle/mincommand`).
2. **Политика сохранения из UI:** автосохранение в EEPROM при каждом изменении или явная кнопка «Сохранить»/«Применить» (и что происходит при смене дрона/выходе без сохранения)? Рекомендация: явное применение/сохранение с dirty-индикатором; при смене дрона — подтверждение/автосохранение снимка.
3. **Live-применение vs reboot:** подтверждаете ли live-применение allowlist-полей без reboot (рекомендуется, технически подтверждено) и запрет изменения настроек в ARM/в полёте? Какой сценарий для полей вне allowlist (запрет в overlay или штатный reboot FC с уведомлением)?
4. **Приоритет при конфликте BF vs JSON:** подтверждаете «BF wins» (JSON — шаблон/снимок, не перетирает BF) и нужно ли автоматически обновлять JSON после внешних правок Configurator или только по явному действию/при смене дрона?
5. **BF PID/rate profile slots:** писать активный профиль дрона в текущий активный слот или зарезервировать слот 0/именованный слот; нужно ли использовать несколько слотов BF для чего-либо ещё (например, эксперименты Configurator)?
6. **Расположение профилей:** отдельные файлы `presets/control/<id>.json` (поставляемые) + пользовательские в каталоге данных vs секция `control_profile` внутри `presets/drone_*.json`? Кто/что перезаписывает поставляемые профили при обновлении приложения?
7. **Web-объём:** хранить один активный профиль или карту всех пресетов в `localStorage`; допустимо ли отсутствие персистентного BF NVM в web (профиль применяется при старте) и какой UX при потере localStorage?
8. **Объём MVP:** нужны ли в T-218/T-219 все 5 существующих классов/пресетов и будущий гараж или в MVP достаточно 3 пресетов (3"/5F/7LR) с расширяемой схемой? Нужен ли импорт `diff all`/`dump` и автоматический бэкап NVM перед миграцией (рекомендуется да)?
9. **Идентификатор активного дрона:** добавлять `active_drone_id` в `settings_ui.json` аддитивно или в отдельный `settings_drone.json`? (Рекомендация: аддитивно в `settings_ui.json`, без смены `format_version`.)

## 11. Источники

**Проверенное:**

- `docs/adr/ADR-045-remove-cleanroom-bf-only.md` — Betaflight 4.5.1 единственный backend; WASM/desktop; NVM/публичный ABI не меняется.
- `docs/adr/ADR-046-ui-betaflight-settings-projection.md` — UI как представление BF; единый источник истины; границы настроек; открытый вопрос и подвопросы 1–6.
- `docs/adr/ADR-040-fc-flight-control-parity-profile.md` — словарь `fc_parity_profile` v1 (PID/рейты/фильтры/TPA/AG/RC/motor), ACTUAL-рейты, дефолты BF 4.5.1.
- `docs/PRODUCT_DECISIONS.md` — MVP: 3 пресета (3" cinewhoop, 5" freestyle, 7" long-range), 2 уровня, BF 4.5.1, web/WASM; гараж/тюнинг post-MVP.
- `docs/STATUS.md` — T-217…T-219, T-224/T-225, T-231, T-250 (описания и зависимости); T-231 done (PR #261), T-250 — в handoff web.
- `docs/handoff/mt_app.md` — T-147 (NVM, фоновый MSP/CLI), T-162 (перенос `betaflight_eeprom.bin` к exe, реальный Configurator 10.9.0, лог), T-164 (NVM/armed save, шрифт OSD), T-148/T-098 (UI «Дрон/VTX», чтение PID/рейтов), T-231/T-250 (storage).
- `docs/handoff/fc_sitl.md` — T-131/ADR-040, T-147 (MTBF, `loadEEPROM`/`writeConfigToEEPROM`, `bf_host_parity_readback`), T-162/0036, T-164/0037, T-231.
- `docs/handoff/web_runtime.md` — T-231/T-250: `app_web_storage.c`, ключи `fuckpv.ui.v1/graphics.v1/calibration.v1`, ограничения T-218/T-217/T-144.
- `docs/handoff/evidence/T-162/mt_app-real-configurator.log` — `betaflight_eeprom.bin` 2775 Б, `BF_NVM_SAVED ok=1`, `BF_PID pids=45/80/40,47/84/46,45/20/0 rates=7/7/7,67/67/67`, `BF_BRIDGE_REBOOT requested=1`, переподключение Configurator 10.9.0.
- `src/app/mt_app.c` — `APP_BF_NVM_FILE "betaflight_eeprom.bin"`, `APP_BF_OSD_FONT_FILE "betaflight_osd_font.bin"`, `app_bf_nvm_configure()` (отключение `--no-save`/headless без `--settings`), атомарная запись, парсинг `MSP_PID` (112)/`MSP_RC_TUNING` (111) в `bf_pid_raw`/`bf_rc_rates`, `app_preset_prepare`/`app_scene_commit`/`scene_rebind`, `preset_id_from_path` (drone ids).
- `src/app/app_bf_bridge.c/.h` — TCP-мост `127.0.0.1:5761`, `fc_msp_rx`/`fc_msp_poll`, сброс при `fc_reset`.
- `src/app/app_paths.c` — пути от каталога `mt_app` (T-174).
- `src/app/app_settings.c/.h`, `app_graphics.c`, `app_hid_device.c` — `settings_ui.json`, `settings_graphics.json`, `settings_calibration.json` v2, атомарная запись `.tmp`→rename.
- `src/app/app_web_storage.c/.h`, `web/mt_web_storage.js`, `src/app/mt_web_runtime.c` — ключи `fuckpv.*.v1`, лимит 65536 Б, fallback в память; отсутствие `fc_nvm` backend в web.
- `src/fc_sitl/fc_betaflight.c` — `g_nvm_cache`, `fc_nvm_load/store`, `fc_nvm_load_osd/store_osd`, `bf_nvm_cold_boot`; `fc_nvm_set_backend` только в `mt_app.c`.
- `src/fc_sitl/patches/0031-fc-parity-profile-pg.patch`, `0034-host-hal-nvm-bg-msp.patch`, `0036-host-hal-msp-reboot-return.patch`, `0037-host-hal-nvm-armed-rc-service.patch`, `0039`, `0040` — запись ADR-040 в PG, формат `MTBF`, правила сохранения/загрузки, `systemReset`/reboot-флаг, OSD font, `pidInitFilters`/`gyroInitFilters`.
- `src/fc_sitl/fc_parity.c/.h`, `src/fc_sitl/bf_host/fc_parity_bf_defaults.h`, `src/fc_sitl/bf_host/bf_host.h`, `src/app/mt_sim_fc.c` — дефолты PID/рейтов/фильтров по классам, `bf_host_parity_apply/readback`, выбор класса по пропу/моторам.
- `tests/unit/test_fc_sitl_bf_msp.c`, `tests/tooling/test_mt_app.py`, `tests/unit/test_fc_sitl_bf_bridge.c`, `docs/handoff/*` — тесты NVM/CLI save/reboot/Configurator, `test_msp_hash_invariant`, `bf-bridge-save`.
- Betaflight 4.5.1 (GitHub, дата обращения 2026-12-31):
  - `https://raw.githubusercontent.com/betaflight/betaflight/4.5.1/src/main/msp/msp.c` — `MSP_SELECT_SETTING` (`changePidProfile`/`changeControlRateProfile`), `MSP_COPY_PROFILE`, `MSP_SET_PID` (`pidInitConfig`), `MSP_SET_RC_TUNING` (`initRcProcessing`), `MSP_SET_FILTER_CONFIG` (`validateAndFixGyroConfig`, `gyroInitFilters`, `pidInitFilters`), `MSP_SET_PID_ADVANCED` (`pidInitConfig`, `initEscEndpoints`, `mixerInitProfile`), `MSP_EEPROM_WRITE` (`writeReadEeprom` = `writeEEPROM`+`readEEPROM`).
  - `https://raw.githubusercontent.com/betaflight/betaflight/4.5.1/src/main/cli/cli.c` — `cliSetVar` (запись PG в памяти), `cliSave` (`writeEEPROM` + `cliReboot`), `cliDefaults` (`resetConfig`, `writeUnmodifiedConfigToEEPROM`, `cliReboot`).
  - `https://raw.githubusercontent.com/betaflight/betaflight/4.5.1/src/main/flight/pid.h`, `.../fc/controlrate_profile.h`, `.../fc/controlrate_profile.c`, `.../pg/pg.h`, `.../pg/pg_ids.h`, `.../config/config.h` — структуры `pidProfile_t`/`controlRateConfig_t`, ACTUAL-рейты, PG-регистрация, `pgFind`/`pgLoad`/`pgStore`, наличие `PID_PROFILE_COUNT`/`CONTROL_RATE_PROFILE_COUNT` в BF.
- Команды проверки репозитория (read-only): `git status`, `git log -1`, grep/Select-String по `presets/*.json`, `src/app`, `src/fc_sitl`, `docs/handoff`, `docs/STATUS.md`, `docs/current_research/*`.

**Не проверено (оценка/предположение):**

- Точные значения `PID_PROFILE_COUNT` и `CONTROL_RATE_PROFILE_COUNT` в BF 4.5.1 (оценка по практике BF: 3 PID-профиля и 6 rate-профилей; в этом ресёрче не извлечены из исходников; проверить в T-218).
- Полный перечень MSP-команд BF 4.5.1 для `rc_smoothing`, `midrc/mincheck`, моторных концов и части advanced-полей (`tpa_low_*`, `anti_gravity_cutoff_hz/p_gain`) — не проверялось построчно; в T-218 сопоставить поля ADR-040 с MSP/CLI/PG и подтвердить тестами.
- Точные диапазоны всех полей из `cli/settings.c` BF 4.5.1 (в отчёте приведены известные из ADR-040/патчей; полный перечень — в T-218).
- Типичная квота `localStorage` в браузере (оценка: ~5 МиБ на origin; в репозитории проверен только лимит значения 65536 Б в `web/mt_web_storage.js`).
- Время применения overlay в PG и его влияние на кадр (оценка: <5 мс в меню/паузе; не измерялось, прототип не собирался).
- Поведение Configurator 10.x для всех вкладок при live-применении (проверены PID-вкладка/сохранение/reboot на 10.9.0 по логу T-162; фильтры/Failsafe/приёмник и другие вкладки — требуют проверки в T-219).
- Полнота персистентности общих настроек в web (нет файлового NVM; возможно, потребуется отдельный ключ localStorage для общих BF-настроек или ограничение сценария web) — вопрос PO/объём T-219.
- Числа `BF_NVM_SAVED bytes=2775` относятся к конкретному baseline-набору PG; при изменении PG-реестра/патчей размер изменится (проверяется тестами T-218).

## Приложения

- Проект ADR: `docs/adr/ADR-047-drone-settings-storage.md`.
- Индекс исследований: `docs/current_research/README.md` (строка 14).
- Ключевые пути кода для T-218/T-219: `src/app/mt_app.c` (NVM, переключение дрона, UI PID/рейты), `src/app/app_bf_bridge.c` (Configurator), `src/fc_sitl/fc_betaflight.c` (NVM API/кэш), `src/fc_sitl/patches/0031/0034/0037` (PG apply, MTBF, save), `src/fc_sitl/patches/0034` (`bf_host_parity_apply/readback`), `presets/drone_*.json`, `src/app/app_web_storage.c/.h`, `web/mt_web_storage.js`, `src/app/mt_web_runtime.c`.

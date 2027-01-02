# ADR-050 — Независимая настройка per-layer oversampling (`audio_synth` v1.3, T-266)

- **Статус:** принято (решение PO 2027-01-02 по ревью звука T-266).
- **База:** `main` `bab4aa6` (T-264/T-265, ADR-049).
- **Изменяет:** append-only контракт `include/mt_api/audio_synth.h` (v1.2 -> v1.3),
  UI-подэкран «Звук» и `settings_audio.json`/`fuckpv.audio.v1`.

## Контекст

- В T-261/ADR-049 per-layer oversampling был жёстко привязан к профилю качества:
  Low x2, Medium x4, High x8 (`as_profile_os_factor`). Пользователь не мог выбрать
  фактор отдельно от богатства синтеза (гармоники/моды/постобработка).
- PO требует вынести oversampling в отдельную пользовательскую настройку
  (`Auto / x2 / x4 / x8`) независимо от `quality`, сохранить обратную совместимость
  старых `settings_audio.json` (`format_version: 1`) и веб-хранилища, применять
  настройку на лету в desktop и web и отображать эффективный фактор в диагностике.
- Публичный заголовок `include/mt_api/audio_synth.h` допускает только append-only
  изменения; `as_config`/`as_drone_desc`/`as_stats` менять размеры нельзя.

## Решение

1. **Append-only API v1.3 (`AS_API_VERSION 0x0120 -> 0x0130`, `MT_API_VERSION` не
   меняется, размеры существующих структур не меняются).**
   - Константы: `AS_OVERSAMPLING_AUTO = 0` (по профилю, как раньше),
     `AS_OVERSAMPLING_X2 = 2`, `AS_OVERSAMPLING_X4 = 4`, `AS_OVERSAMPLING_X8 = 8`.
     `x1` остаётся внутренним тестовым hook (`as__g.os_override = 1`) и в публичный
     API/UI не входит (алиасинг, небезопасен как пользовательский режим).
   - `int as_set_oversampling(uint32_t factor)` — атомарно задаёт target (0/2/4/8;
     иное => `MT_ERR_INVALID`), применяется на границе следующего блока. Смена
     фактора пересчитывает anti-alias дециматоры слоёв, детерминированно
     масштабирует длительности/позиции активных event/beep-голосов (без кликов и
     потери событий).
   - `uint32_t as_get_oversampling(void)` — фактически применённый фактор
     последнего блока (2/4/8; 0 до `as_init`). Используется диагностикой.
   - `Auto` разрешается ядром по профилю: Low x2, Medium x4, High x8 (политика
     сохранена); `quality` по-прежнему отвечает за гармоники/моды/постобработку,
     oversampling — только за x-фактор синтезных слоёв. Нелинейная постобработка
     остаётся фиксированной x2 (ADR-049/п.2, `docs/perf/audio.md`).

2. **Настройка и UI.** В подэкран «Звук» добавляется 10-я строка `audio.oversampling`
   (ENUM: Авто / x2 / x4 / x8; по умолчанию Авто; RU/EN-ключи и подсказка).
   `settings_audio.json`: новый ключ `audio.oversampling` (`"auto"|"x2"|"x4"|"x8"`),
   `format_version` остаётся `1`; старые файлы без ключа получают `Auto`.
   Web `fuckpv.audio.v1` использует тот же JSON/парсер. Значение применяется на
   лету: desktop — `app_audio_output` вызывает `as_set_oversampling()`, web —
   `mt_web_runtime` вызывает его при синхронизации настроек; `quality` больше не
   монопольно задаёт фактор.

3. **Диагностика.** `mt_web_audio_info` расширяется полями `os_setting` (UI-значение
   0..3) и `os_factor` (фактически применённый x2/x4/x8; существующее поле
   сохранено). Desktop логирует выбранный UI-режим и целевой фактор
   (`oversampling`/`os_factor`) в `AUDIO_INIT`/`AUDIO_APPLY`/`AUDIO_DESC`, хранит
   его в `app_audio_mapping`, а в сводку `mt_app: OK` добавлены
   `audio_oversampling`/`audio_os_factor`; фактически применённый после блока
   фактор доступен через `as_get_oversampling()`.

4. **Проверки.** Unit-тесты: `as_set_oversampling` валидирует значения, `Auto`
   сохраняет прежнюю привязку к профилю, явные x2/x4/x8 видны в
   `as_get_oversampling()`/`as__g.os_factor_cur`, меняют CPU/aliasing (sweep),
   применяются на лету; `settings_audio.json` и web storage переживают
   save/load/reload и сохраняют `format_version: 1`; UI/app/web/JS/e2e проверяют
   строку, дефолт, шаг и применение. Legacy-размеры структур и прежние тесты
   контракта остаются валидными.

## Последствия

- `include/mt_api/audio_synth.h` расширен только новыми константами и функциями;
  существующие поля/функции/размеры не изменены.
- `src/audio/as_core.c`, `src/audio/as_voice.c`, `audio_internal.h`,
  `src/app/app_audio*`, `app_web_audio*`, `mt_web_runtime.c`, `src/ui/ui_*`,
  web JS и тесты обновляются согласованно; `docs/STATUS.md` не трогается.

## Связанные документы

- ADR-048 (звук в MVP), ADR-049 (слои/supersaw/per-layer oversampling v1.2),
  `docs/handoff/audio.md`, `docs/handoff/audio_postfx.md`, `docs/perf/audio.md`.

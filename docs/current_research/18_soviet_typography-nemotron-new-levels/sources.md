# Источники RESEARCH-018-nemotron-new-levels

**Дата обращения ко всем внешним источникам:** 2027-01-02 (если не указано иное).
**Статусы:** `[V]` — страница/файл открыты и проверены; `[S]` — использована поисковая выжимка или отдельная страница не открывалась целиком; `[E]` — оценка/предположение (не источник).
**Локальные файлы** прочитаны в worktree `C:\Temp\fpv-nemotron-levels`, ветка `nemotron-new-levels`, базовый коммит `7c7db8c`.

---

## 1. Локальные файлы (проверено чтением)

| Файл | Что подтверждено |
|---|---|
| `tools/mtgen/font5x7.py:1-7,116-146` | Собственный MIT 5×7; ASCII + А..Я/Ё; только прописные; lowercase→uppercase; детерминирован |
| `levels/bando_v3/src/textures/bv3_atlases.py:5-9,40-52,324-404` | 32 таблички 256×128 в атласе 4×8; `SIGN_CELLS`; палитра `P`; `plate_red` = `#b7b1a0`; `text_red` = `#2f3336`; локальные глифы; wear/rivets |
| `levels/bando_v3/src/textures/bv3_soviet_signs_atlas.png` | 1024×1024 RGBA (Pillow); визуально — 5×7 блоки, без советской эмалевой типографики |
| `levels/bando_v3/src/textures/bv3_posters_atlas.png` | 512×512 RGBA; бумажные объявления также 5×7 |
| `levels/bando_v3/src/textures/gen_bv3_textures.py:1200-1205` | Атлас 1024×1024, 32 таблички, «5x7 pixel font» |
| `levels/bando_v3/src/textures/ATTRIBUTION.md:11-16` | Все текстуры процедурные; пиксели CC0, код MIT; 5×7; все надписи русские |
| `levels/bando_v3/src/custom/_common.py:98-104,675-704,749-836` | `mat_sign_red #b23a2e`; `mat_sign_white_lit` emissive 0.95; `sign()`, `text()`; DejaVu Sans Mono из Blender; `max_height=0.62*height` |
| `levels/bando_v3/bv3_art_base.py:123-133,158-160,363-368` | `mat_sign_red #c7bfa8`; `mat_sign_white_lit` emissive 0.35; `decal_signs` masked без `two_sided`; `decal()` 4×8 |
| `levels/bando_v3/bv3_zones.py:76-81,230-231,392-413` | `sign_at`; комментарий об убранном дублирующем щите у арки (зеркальная обратная сторона); `ЦЕХ №1` 8×4 м |
| `levels/bando_v3/src/custom/bv3_gate_arch/build_bv3_gate_arch.py:49-54` | Две вывески 10.5×1.15 м на арке (yaw 0/180), отдельные панели/тексты |
| `levels/bando_v3/src/custom/bv3_stele/build_bv3_stele.py:40-48` | Две вывески 5.4×1.2 м на стеле (yaw 0/180) |
| `levels/bando_v3/README.md:259-260` | DejaVu Sans Mono — authoring-only, в репозиторий не копируется; атласы — 5×7 |
| `levels/bando_v3/level.json` | Материалы/камеры; `preview_camera.fov_h_deg=100`; камеры 90–100°; `mat_sign_white_lit.emissive=0.35` |
| `src/ui/ui_text.c:667-671` | Пользовательский FOV 60–150°, по умолчанию 110° |
| `docs/adr/ADR-001-nemotron-new-levels-asset-import.md:38-60` | Blender не зависимость CI; D5: разрешены CC0-1.0, MIT, Apache-2.0, CC-BY-4.0 и совместимые permissive (OFL не перечислен); провенанс CC0 обязателен |
| `docs/current_research/17_bando_v3_soviet/palette.json` | Исходная палитра sign_white `#d8d4c4`, sign_yellow `#c9a646`, sign_red `#b23a2e`; world/fog/ambient |
| `levels/bando_v3/src/textures/bv3_atlases.py` + Pillow | Подсчёт: 32 ячейки; 9 blue, 6 plate_red (бежевый), 5 white, 5 yellow, 4 green, 2 grey, 1 dark |
| `LICENSES/README.md:11-13` | UI-шрифты проекта — OFL 1.1; собственные модули MIT; продукт GPL-3.0-or-later |

---

## 2. ГОСТы и нормативные документы

| Документ | URL | Статус | Что проверено |
|---|---|---|---|
| ГОСТ 2.304-81 «Шрифты чертёжные» | https://meganorm.ru/Data2/1/4294850/4294850401.htm | [V] | Разд. 1–2: типы А/Б, `d=h/14`/`h/10`, наклон ~75°, размеры 2,5–40 мм, введён 01.01.82, заменил 2.304-68 |
| ГОСТ 2.304-81 (дубль) | https://docs.cntd.ru/document/1200003503 | [S] | Тот же текст, поисковая выжимка |
| ГОСТ 26.020-80 «Шрифты для средств измерений и автоматизации» | https://meganorm.ru/Data2/1/4294846/4294846525.htm | [V] | Назначение, алфавиты, цифры, начертания Пр3/Пр41/Пр5/ПрК5/Пр/5/ПрК/5, высоты 0,6–10 мм, плоская печать, даты введения |
| ГОСТ 26.008-85 «Шрифты для надписей, наносимых методом гравирования» | https://library-full.nadzor-info.ru/doc/60973 | [V] | Распространение на Пр3/Пр41, высоты 1,0–16/0,6–100 мм, 0,5H, H=16 мм на планках |
| ГОСТ 26.008-85 (дубль) | https://docs.cntd.ru/document/1200023631 | [S] | Подтверждение области применения и разрядов высот |
| ГОСТ 10807-78 «Знаки дорожные» | https://meganorm.ru/Data2/1/4294849/4294849191.htm | [V] | Соответствие Венской конвенции; шрифт в приложении 2; прописные/строчные; высота 75–500 мм; введён 01.01.80 |
| ГОСТ 10807-78: статус | https://base.garant.ru/182170 | [S] | «Не действует»; заменён ГОСТ Р 52290-2004 |
| ГОСТ Р 52290-2004 «Знаки дорожные» | https://krd.ru/uploads/files/2019/05/21/84542-gost-52290-2004.pdf | [S] | Приложения А–Е; приложение В «Шрифт на масштабной сетке», Г «Надписи на знаках индивидуального проектирования» |
| ГОСТ 12.4.026-2015 (табл. 1) | https://www.consultant.ru/document/cons_doc_LAW_207653/722ecd933388466801a6f3945b6740edbade6c95/ | [V] | Смысл сигнальных цветов: красный — опасность/запрет/пожарная техника; жёлтый — возможная опасность; зелёный — безопасность/эвакуация; синий — предписание/информация; контрастные цвета |
| ГОСТ 12.4.026-2015 (5.1) | https://www.consultant.ru/document/cons_doc_LAW_207653/789b5cd8920f355c475162a5ea5a0b24a8b20b3c/ | [V] | Область применения сигнальных цветов |
| ГОСТ 12.4.026-76 (СССР) | https://www.ruscable.ru/info/snip/Data1/4/4699/index.htm | [S] | Историческая семантика сигнальных цветов; введён с 01.01.1978 |
| ГОСТ 14202-69 «Трубопроводы промышленных предприятий» | https://sptg.ru/upload/iblock/81d/yefiijsjhlut5kdm25sr12547urdtb45.pdf | [S] | Табл. 1: вода — зелёный, пар — красный, воздух — синий, горючие газы — жёлтый |
| ГОСТ 6465-76 «Эмали ПФ-115» | https://meganorm.ru/Data2/1/4294845/4294845523.htm | [V] | Назначение, цвета; два слоя на загрунтованной поверхности: защитные свойства ~4 года, декоративные ~1 год в умеренном/холодном климате |
| ГОСТ 14192-96 «Маркировка грузов» | https://tmark.ru/img/speciallabel/uploads/pdf/GOST/14192.pdf | [S] | Приложение Г «Рекомендуемые очертания шрифта для нанесения маркировки»; способ — окраска по трафарету |
| ГОСТ 3489.6-71 «Гарнитура Плакатная» | https://files.stroyinf.ru/Data/424/42460.pdf | [S] | Для ручного набора; относится к группе рубленых; введена 01.01.1972 |
| ГОСТ Р 21.1101-2013 «СПДС» | https://xn--123-3ed8d.xn--p1ai/wp-content/uploads/2019/01/1.-GOST-R21-11-01-2013-SPDS.Trebovaniya-k-proektnoj-i-rabochej-dokumentatsii.pdf | [S] | 5.1.5: для графических документов — шрифты по ГОСТ 2.304 и др. |

---

## 3. История, типографика, фотоматериалы

| Материал | URL | Статус | Что взято |
|---|---|---|---|
| Москва, «Где эта улица, где этот дом: как развивалась в Москве уличная навигация», 10.01.2021 | https://www.mos.ru/news/item/85059073 | [V] | 1880-е — синие эмали с белыми буквами; советские — белая эмаль/чёрный шрифт; 1950-е — круглые белые; конец 1960-х — прямоугольные белые; конец 1970-х — молочные световые короба с синими буквами; 1980-е — массово; 2018 — синий/белый |
| М. Левченко, «Что такое советский леттеринг и как он появился», Afisha Daily, 07.10.2015 | https://daily.afisha.ru/archive/vozduh/technology/soviet-lettering | [V] | ОСТ 1337 (1930), 31 начертание, дефицит шрифтов и авторский леттеринг, каталоги 1960-х |
| Skillbox Media, «Серп и кегль: шрифты СССР» | https://skillbox.com/media/design/ussr-fonts | [V] | ОСТ 1337: 31 шрифт, семь серий; исторические гарнитуры |
| Tatlin, «Надписи на фасадах» | https://tatlin.ru/articles/nadpisi_na_fasadax | [V] | Фасадные надписи как часть архитектуры; Мельников; рукотворный нерегулярный шрифт |
| Учебное пособие «Архитектурный шрифт „Зодчий“» | https://e-univers.ru/upload/iblock/13c/6499gy6wd64kq27s3ztzpr68oa5iekb9.pdf | [S] | Геометрическое построение архитектурного шрифта по модулю |
| Куцын В. И. «Начертание шрифтов», 1950 | https://imwerden.de/pdf/kutsyn_nachertanie_shriftov_1950__ocr.pdf | [S] | Учебный материал по построению шрифтов |
| Чернихов Я. Г., Соболев Н. А. «Построение шрифтов» | https://djvu.online/file/IwxHliFd0wosu | [S] | История/методика построения шрифтов, архитектурные шрифты |
| Коллекционерус, коллекция «Таблички. СССР, Российская Империя» | https://collectionerus.ru/collections/tablichki/ | [V] | Каталог эмалированных табличек |
| Карточка «Не влезай убъет!» | https://collectionerus.ru/collections/tablichki/212/ | [V] | Металл, горячая эмаль; фото с черепом/молнией |
| Карточка «Запрещается курить» | https://collectionerus.ru/collections/tablichki/254/ | [V] | Металл, горячая эмаль, 1970-е; белая плашка, красно-оранжевый узкий шрифт |
| Карточка «Под напряжением, 240 вольт. Опасно для жизни.» | https://collectionerus.ru/collections/tablichki/273/ | [V] | Металл, горячая эмаль, 1980-е; белая плашка, чёрный текст, красная молния |
| Фото «Не принимать пищу на рабочем месте», «Осторожно! Опасность взрыва», «Берегись крана» | https://collectionerus.ru/collections/tablichki/ (подборка) | [V] | Визуальные признаки: белая эмаль, чёрный жирный узкий гротеск, красный тонкий круг/кант, сколы у болтов |

---

## 4. Шрифты и лицензии

| Шрифт/лицензия | URL | Статус | Что подтверждено |
|---|---|---|---|
| SIL OFL 1.1 (официальный текст) | https://openfontlicense.org/open-font-license-official-text/ | [V] | П. 1–5: запрет продажи шрифта отдельно; копирайт+OFL; RFN для Modified Version; производные под OFL; документы не подлежат OFL |
| OFL FAQ | https://openfontlicense.org/ofl-faq/ | [V] | Логотипы, плакаты, вывески, artwork, 3D-печать/лазерная резка не являются Font Software; вендоринг и модификация |
| PT Sans Narrow | https://raw.githubusercontent.com/google/fonts/main/ofl/ptsansnarrow/METADATA.pb ; https://fonts.google.com/specimen/PT+Sans+Narrow ; https://info.paratype.ru/shriftovaya-sistema-pt-sans-pt-serif-i-pt-mono | [V] | OFL; кириллица; ParaType; проект «Общественные шрифты РФ» к 300-летию гражданского шрифта; Bold есть |
| Russo One | https://raw.githubusercontent.com/google/fonts/main/ofl/russoone/METADATA.pb ; https://fonts.google.com/specimen/Russo+One | [V] | OFL; кириллица; Jovanny Lemonad; RFN «Russo»/«Russo One»; display |
| Cuprum | https://raw.githubusercontent.com/google/fonts/main/ofl/cuprum/METADATA.pb | [V] | OFL; кириллица; wght 400–700; RFN «Cuprum» |
| Oswald | https://raw.githubusercontent.com/google/fonts/main/ofl/oswald/METADATA.pb | [V] | OFL; кириллица; wght 200–700 |
| Roboto Condensed | https://raw.githubusercontent.com/google/fonts/main/ofl/robotocondensed/METADATA.pb | [V] | OFL; кириллица; wght 100–900 |
| PT Mono | https://raw.githubusercontent.com/google/fonts/main/ofl/ptmono/METADATA.pb | [V] | OFL; кириллица; моноширинный |
| Tektur | https://fonts.google.com/specimen/Tektur ; https://fonts-online.ru/fonts/tektur | [S] | OFL 1.1; кириллица; угловатый технический |
| Metrolog/Font.GOST2.304-81 | https://github.com/Metrolog/Font.GOST2.304-81 ; https://raw.githubusercontent.com/Metrolog/Font.GOST2.304-81/master/LICENSE ; https://raw.githubusercontent.com/Metrolog/Font.GOST2.304-81/master/NOTICE ; https://raw.githubusercontent.com/Metrolog/Font.GOST2.304-81/master/tex/sources/gost2-304/README.md | [V] | README: шрифтовые компоненты — SIL OFL 1.1; LICENSE и NOTICE репозитория — Apache-2.0; необходимо проверять конкретные файлы |
| shoorick/russian-road-sign-font | https://github.com/shoorick/russian-road-sign-font | [V] | Шрифт дорожных знаков СССР/РФ; в стандартах 420 глифов (ГОСТ 10807-78) и 140 глифов (ГОСТ Р 52290-2004); CC-BY-SA 3.0 |
| GNU Unifont | https://www.unifoundry.com/unifont | [S] | OFL 1.1 / GPL-2+ с font embedding exception с 13.0.04; 8/16×16 растровый |
| DejaVu Sans Mono license | https://www.fontsquirrel.com/license/dejavu-sans-mono | [S] | Bitstream Vera + public domain изменения; свободное использование |
| Pobeda (пример не-OFL) | https://fonts-online.ru/fonts/pobeda | [S] | Free for personal/commercial, но запрет модификации и платные исключения для ТВ/анимации |
| GOST 2.304-81 type A (ASCON) | https://ofont.ru/view/3370 | [S] | © ASCON, all rights reserved — не свободный |

---

## 5. Не проверено / оценки

- Все числа читаемости (`readability.json`) — расчёт по формуле проекции при идеальной ориентации; не измерение движка. Не учтены туман 85–540 м, аналоговый канал, наклон/дрожание, реальный размер букв в ячейках; проверить кадрами 960×540/1280×720 при FOV 95/100/110.
- Прирост памяти +1–2 МиБ на hero-текстуры — оценка для RGBA8 без сжатия; проверить `.mttex`/web-профиль.
- Проценты износа, сколов, потёков, красной площади — дизайн-цели; не замеры.
- Цвета знаков — sRGB-палитра Research-17 + визуальная оценка фото, без колориметрии эмали.
- Конкретные шрифты на фотографиях не атрибутированы; фото — визуальный референс.
- Обобщение «советские заводские таблички чаще всего…» — оценка по подборке, не статистика; единого ГОСТа вывесок не было.
- Юридическая трактовка OFL/ADR — практическая рекомендация, не формальное заключение; финальный legal review при релизе.
- Трудозатраты 1,5–3 агент-дня на собственный трафаретный шрифт — оценка.
- Предлагаемые размеры и форматы табличек — предложение; согласовать с существующими габаритами/камерами.
- Расхождение лицензий Metrolog (README OFL vs LICENSE Apache) — требует проверки конкретных файлов перед использованием.

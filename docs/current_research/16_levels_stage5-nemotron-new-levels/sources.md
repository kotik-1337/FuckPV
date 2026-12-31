# Источники Research-16 (ссылки, даты обращения, статус проверки)

**Дата всех внешних обращений:** 2026-12-31 (если в строке не указано иное).
**Метод:** `webfetch` (страницы/API) и `websearch`; прямые TCP/DNS из shell в среде агента недоступны (`urllib` → getaddrinfo failed), поэтому файлы не скачивались. Большие JSON API сохранялись инфраструктурой инструмента в локальный кеш и парсировались локально (только чтение).
**Обозначения:** ✅ открыто/проверено (контент получен); 🔎 поисковая выжимка (страница целиком не открывалась); ⚠️ сайт ответил 403/требует логина; 📁 локальный источник репозитория.

---

## 1. Репозиторий (первичные, проверено построчно)

| Источник | Что подтверждено |
|---|---|
| 📁 `docs/PRODUCT_DECISIONS.md` | B3/B5/B8/B9: два уровня MVP, WebGL1, ретро 2000–2005, бюджеты, RU/EN |
| 📁 `docs/ORCHESTRATOR.md` §0, §2–§6 | правила не-main ветки, инварианты, бюджеты 250 DC/150k/64 МиБ, DoD, роли |
| 📁 `docs/STATUS.md` («ВЕТКА nemotron-new-levels», строки 5–35) | доска T-001…T-009, волны W0–W6, ADR-001/002, скоуп T-233/T-235/T-236 |
| 📁 `docs/current_research/11_creative_research/report.md`, `mtlvl_gap_analysis.md` | G1–G12, отсутствие импортёра, бюджеты, лицензии редакторов, реверс |
| 📁 `docs/current_research/01_levels_common/report.md` §5 | бюджеты tris/DC/VRAM/LM, расчёт люкселей, F-*/V-проверки |
| 📁 `docs/current_research/03_level_bando/report.md` §4–§5 | зоны bando v1, приёмы, коллизии, текстуры, решения ADR-029 |
| 📁 `docs/current_research/02_level_race_ring/report.md` | арена 160×160/192×192, 6 ворот, петля 289.5 м, форматы маркеров |
| 📁 `docs/current_research/09_9600gt_perf/report.md` | DC 102/135, tris 7.0/12.9k, VRAM ~31.7–39 МиБ, пост 61–63 % кадра, пресеты |
| 📁 `docs/handoff/web_textures_levels.md` | web-профили, размеры bando/race, бюджет levels=32 МиБ, ETC1 |
| 📁 `levels/bando/level.json`, `golden.json`, `level.i18n.json`, `README.md` | фактические bounds/sky/fog/OOB/коллайдеры/секции/бюджеты/i18n |
| 📁 `tools/schemas/level_schema_1_1.json` | поля схемы 1.1 (emissive, flags, grid, sun, fog, OOB, camera/bookmarks, spawn, animation) |
| 📁 `tools/mtlvl_build.py` | форматы/лимиты/MAT/PVS/коллайдеры/анимации/размер текстур |
| 📁 `tools/mtlvl_schema.py` | V-04 (+8 м), V-11, trimesh-проверки, предупреждения |
| 📁 `tools/mtlvl_web.py`, `scripts/check_web_bundle.py` | web-профили и бюджет `levels=32` |
| 📁 `src/app/app_level_colliders.c` | box/convex only; trimesh type=2 пропускается |
| 📁 `src/app/mt_app.c`, `src/app/mt_web_runtime.c` | `time_of_day=12`; far 800 (полёт) и 400 (test-камера) |
| 📁 `src/render/rr_core.c` | PVS 8192, fog cull, sky/emissive uniform, blend, валидация TOD |
| 📁 `shaders/src/{prop_vertexlit,world_lightmap,sprite_gate,post_grade}.glsl`, `tools/shader_gen.py` | emissive/lightmap/sprite additive/отсутствие bloom; биндинги классов |
| 📁 `tools/mtbake/mtb_bake.c` | emissive как вклад в запекание LM |
| 📁 `include/mt_api/render_retro.h`, `include/mt_api/camera.h` | форматы вершин, far 400 в комментарии vs `MT_CAM_FAR_M=800` |
| 📁 `tools/mt_ref_render.c` (строка 8) | конвенция yaw: 0 = −Z, положительный → +X |

---

## 2. FPV-симуляторы и карты (легальное изучение)

| Источник | URL | Статус | Что взято |
|---|---|---|---|
| Velocidrone — Sceneries (офиц.) | https://velocidrone.com/sceneries | 🔎 выжимка поиска | «Bando — an abandoned desert town»; отдельная low-spec scenery с центральным полем для трек-дизайнеров; 40+ сцен |
| Velocidrone Desktop Manual (PDF) | https://velocidrone.com/downloads/VelociDroneManual.pdf (также https://velocidrone.co.uk/desktop_manual) | 🔎 | Track Editor, импорт `.trk`, scenery-фильтр |
| Velocidrone — FPV School (вторично) | https://fpvschool.com/simulators/velocidrone | 🔎 | ~2000+ объектов редактора, 40k+ треков (вторичная оценка) |
| Velocidrone Maps wiki (вторично) | https://fpvdrone.wiki/maps/velocidrone | 🔎 | различие scenery (окружение) и track (ворота) |
| Bubanj Bando GitHub — репозиторий | https://github.com/andrejrs/Bubanj-Bando---VelociDrone-custom-map | ✅ API repo | создан 2020-02-05, размер ~16.4 МБ, **license=null**, default branch `master`, 0 звёзд |
| — дерево файлов | https://api.github.com/repos/andrejrs/Bubanj-Bando---VelociDrone-custom-map/git/trees/master?recursive=1 | ✅ | только `README.md` (1371 Б), `bubanj.trk` (57 964 Б), 6 скриншотов 2.3–3.1 МБ; моделей/текстур/лицензии нет |
| — README raw | https://raw.githubusercontent.com/andrejrs/Bubanj-Bando---VelociDrone-custom-map/master/README.md | ✅ | автор Andrej; «Bubanj location (Kragujevac, Serbia)»; база `Empty Scene Day`; пустая карта для freestyle; импорт через Track Editor → Import Track |
| Liftoff — официальный сайт | https://www.liftoff-game.com/ | 🔎 | продукты и окружения, включая Bando City |
| Liftoff Steam Workshop (app 410340) | https://steamcommunity.com/workshop/browse/?appid=410340 | 🔎 | список официальных окружений: Liftoff Arena, Dubai Legends, Hannover, Paris Drone Festival, The Pit, The Green, Hall 26, Bardwell's Yard, **Bando City**, The Woodpecker, Short Circuit, Surtur, Permafrost, Rustline, Marina Bay; Workshop-треки Bando [2.0] Acro Race и др. |
| Liftoff Slipstream DLC | https://liftoff-game.com/our-products/liftoff-fpv-drone-racing/liftoff-slipstream-dlc | 🔎 | движущиеся машины в 5 окружениях incl. Bando City, Hangar C03 |
| Liftoff Bando City гайд (Steam) | https://steamcommunity.com/sharedfiles/filedetails/?id=2881931753 | 🔎 (из RESEARCH-03, 16.12.2026) | достижение Bando Dive — нырок в высокую шахту; трубы/стройка |
| Uncrashed Steam (app 1682970) | https://store.steampowered.com/app/1682970/Uncrashed_FPV_Drone_Simulator | 🔎 | Environment & Track Editor, Workshop, recreations of real-world bando |
| Uncrashed Workshop | https://steamcommunity.com/app/1682970/workshop/ | 🔎 | пользовательские окружения/трассы |
| Uncrashed Editor patch notes 2024-06-05 | https://steamdb.info/patchnotes/14613824 ; анонс https://store.steampowered.com/news/app/1682970/view/4149583904647629670 | 🔎 | дата релиза редактора |
| Uncrashed обзор (вторично) | https://fpvschool.com/simulators/uncrashed-fpv ; https://fpvdrone.wiki/simulators/uncrashed | 🔎 | ~22 000 предметов Workshop (вторично) |
| TRYP FPV / DRL / SkyDive | см. RESEARCH-011 §11 (проверено 2026-12-23) | 📁/🔎 | TRYP на UE5, редактор анонсирован; DRL — Unity; SkyDive без подтверждённых bando-карт |

**Юридическая заметка:** `bubanj.trk` и скриншоты репо без лицензии = «все права сохранены»; допустимо изучать композицию/масштаб по скриншотам как референс и пересобирать свою геометрию; извлекать/конвертировать содержимое `.trk` и ассеты Velocidrone нельзя (EULA + отсутствие лицензии). Общие правовые рамки реверса — RESEARCH-011 §3.2/§11.

---

## 3. Реальный Bubanj (Сербия) и этическая заметка

| Источник | URL | Статус | Факт |
|---|---|---|---|
| Туристическая организация Ниша — Memorial Park Bubanj | https://mobile.visitnis.org/en/sta-videti/atrakcije-i-muzeji/memorijalni-park-bubanj | 🔎 | холм Bubanj в 3 км от центра Ниша; место массовых казней; мемориал |
| Spomenik Database — Niš/Bubanj | https://www.spomenikdatabase.org/nis | 🔎 | мемориальный комплекс «Три кулака», +10 000 жертв |
| Научная статья (Univ. Novi Sad) | https://zbornik.gf.uns.ac.rs/doc/NS2016.075.pdf | 🔎 | военный комплекс: Cavalry/Artillery barracks, Turkish New Barracks у подножия Bubanj hill |
| Топонимы Ottoman Niš (Scindeks) | https://scindeks.ceon.rs/Article.aspx?artid=0354-32932403247R | 🔎 | New Barracks (Yenı Kışla) на холме Bubanj |
| Ср. Википедия — Стратиште на Бубњу | https://sr.wikipedia.org/sr-el/Стратиште_на_Бубњу | 🔎 | история мемориала |

**Расхождение:** README GitHub-карты говорит «Kragujevac», реальный исторический Bubanj — под Нишем; в Крагуевце есть мемориал Шумарице. Скорее всего, автор карты использовал название как жанровое/личную привязку. Для продукта это не важно: `bando_v2` — полностью вымышленный объект; **мемориал и скульптуру «Три кулака» не воспроизводить**, реальные военные казармы — только общая типология (ангары, плац, склады).

---

## 4. Открытые 3D-ассеты и текстуры

| Источник | URL/API | Статус | Лицензия |
|---|---|---|---|
| Poly Haven — модели API | https://api.polyhaven.com/assets?type=models | ✅ JSON (522 модели; кеш инструмента) | CC0 (https://polyhaven.com/license) |
| Poly Haven — текстуры API | https://api.polyhaven.com/assets?type=textures | ✅ JSON (879 текстур) | CC0 |
| Poly Haven — файлы модели (пример) | https://api.polyhaven.com/files/WetFloorSign_01 | ✅ | glTF/FBX/Blend/USD + 1/2/4K, прямые CDN URL + md5 |
| Poly Haven — страница ассета | `https://polyhaven.com/a/<id>` | 🔎 канон-паттерн (страницы отдельных id не открывались) | CC0 |
| Kenney — City Kit Industrial | https://kenney.nl/assets/city-kit-industrial | ✅ | CC0 |
| Kenney — Factory Kit | https://kenney.nl/assets/factory-kit | ✅ | CC0 |
| Kenney — Particle Pack | https://kenney.nl/assets/particle-pack | ✅ | CC0 |
| Kenney — Building Kit | https://kenney.nl/assets/building-kit | 🔎 | CC0 (политика Kenney) |
| Kenney — Light Masks / Smoke / Foliage | https://kenney.nl/assets/light-masks ; /smoke-particles ; /foliage-sprites | 🔎 (ссылки с проверенной страницы Particle Pack) | CC0 |
| Grab3D — Construction Crane | https://grab3d.com/models/buildings/construction-crane | ✅ | CC0 1.0; прямые `/dl/...`; LICENSE.txt + manifest |
| Grab3D — остальные модели Cozy Construction Kit | https://grab3d.com/kits/cozy-construction/ (ссылки на модели — со страницы крана) | 🔎 | CC0 |
| Quaternius — каталог лицензий сообщества | https://github.com/trebeljahr/quaternius-showcase/blob/main/LICENSES.md (raw проверен) | ✅ | таблица CC0-паков + предупреждение QAL (проверено источником 2026-10-10) |
| Quaternius — сайт | https://quaternius.com/ | 🔎 | CC0 для старых паков; QAL для новых — проверять страницу |
| ambientCG — API поиска | https://ambientcg.com/api/v2/full_json?q=corrugated&limit=8 | ✅ | CC0 (политика: https://docs.ambientcg.com/license — перепроверить) |
| ambientCG — страница ассета | `https://ambientcg.com/a/<AssetID>` (проверены CorrugatedSteel005/006A/007A/007B/009) | ✅ для ID из ответа API | CC0 |
| OpenGameArt — High Quality Industrial Pack | https://opengameart.org/content/high-quality-industrial-asset-pack | ⚠️ 403 для fetch-агента; 🔎 CC0 по CREDITS | CC0 |
| OpenGameArt — Modular Industrial Kit | https://opengameart.org/content/modular-industrial-kit | 🔎 | CC0 |
| OpenGameArt — 3TD Industrial Pack | https://opengameart.org/content/3td-industrial-pack | 🔎 | CC0 Public Domain (DAE) |
| OpenGameArt — Construction Site Kit | https://opengameart.org/content/construction-site-kit | 🔎 | CC0 |
| OpenGameArt — House Construction Site | https://opengameart.org/content/3d-house-construction-site-lowpoly-cc0 | 🔎 | CC0 |
| Mint.gg — контейнеры | https://mint.gg/free-3d-shipping-container-models | 🔎 | CC0 (заявлено; сверять манифест) |
| Mint.gg — industrial collection | https://mint.gg/free-3d-models/collection/industrial | 🔎 | CC0 |
| Sketchfab — поиск кранов | https://sketchfab.com/search?q=tower%20crane&type=models&features=downloadable | 🔎 (логин для скачивания) | фильтр CC0/CC-BY |
| Sketchfab — неон | https://sketchfab.com/search?q=neon%20sign&type=models&features=downloadable | 🔎 | то же |

---

## 5. FPV level-design: приёмы (источники для §report)

| Приём | Как применён в bando_v2 | Источник |
|---|---|---|
| 1. Сначала «интересные линии», потом декор; открытое пространство для выхода/аборта | 5 маршрутов R1–R5 с точками входа/выхода и зонами аварийного сброса; зона дайва под краном открыта | FPV Bible Freestyle Overview https://fpvbible.com/freestyle/overview 🔎; Power Dive (entry/exit/abort) https://fpvdrone.wiki/tricks/power-dive 🔎 |
| 2. Gap hits: окна, проёмы, трубы, коридоры с запасом, но читаемые | ангары с проёмами 14×10/12×9, люк 14×10, окна 2×1.5, коридоры контейнеров 3.0–3.4 м (шире старых 2.6) | RESEARCH-03 §4.4 (gap hits); Bando — Drones https://webiano.digital/knowledge-base/drones/fpv-flying/bando 🔎 |
| 3. Вертикаль: power loop вокруг столба/опоры/трубы/крана, dive-колодцы | петли вокруг мачты крана R15/стрелы R11/трубы/силоса; колодцы каркаса; дайв с y190 | Power Loop/Dive гайды: https://fpvware.com/blog/fpv-freestyle-tricks-tutorial.html ; https://blog.uavmodel.com/fpv-freestyle-trick-progression-power-loops-split-s-and-matty-flips-step-by-step-2026-guide 🔎 |
| 4. Читаемые доминанты-силуэты и «лестница высот» | кран 112 → труба 60 → силосы 38 → вышки 24 → ангары 18; видны со спавна и из любой зоны | RESEARCH-03 §4.1 (силуэты при HFOV 120°); Velocidrone Bando/sceneries 🔎 |
| 5. Минимум два выхода из каждого интерьера/колодца; никаких замкнутых ловушек | у ангаров сквозные порталы+люк+боковые двери; шахты каркаса сквозные сверху; бункер с рампой и выездом | RESEARCH-03 §4.3 (правило «без тупиков»); FPV Bible (open space nearby) |
| 6. Масштабные ориентиры и ритм укрытий: крупное → среднее → мелкое | зоны 40–130 м, здания 15–72 м, контейнеры 2.6 м, бочки 0.9 м, конусы; плотность нарастает к центру и контейнерам | RESEARCH-01 §5.1 (типовые размеры); RESEARCH-03 §4.5 |
| 7. Поток и связность: маршрут должен «сам вести» взглядом | центральный проспект, эстакада-мост, неон-кромки и стрелки; зоны нанизаны на кольцо R5 и диагональ R1 | Liftoff Bando City (трассы/достижения) 🔎; RESEARCH-03 §4.2 |
| 8. Контраст «интерьер/экстерьер» и смена освещения | тёмные цеха с холодными лампами → закатный двор с тёплым неоном; бункер как контрастная вставка | Velocidrone Bando (интерьер+экстерьер, RESEARCH-03 §4.4); Liftoff Hangar C03/Hall 26 🔎 |
| 9. Безопасные коридоры и границы: предупреждение до невидимой стены, буфер 8 м | OOB warning 8 м, respawn 7 с; видимый забор на 12–14 м внутри невидимых стен; вышки/мачты как предупреждение границы | схема `out_of_bounds`; RESEARCH-03 §4.3 |
| 10. Точки респавна и старта с обзором на 3 оси ориентиров | 5 спавнов; главный `(0,1.6,96)` видит ангары, трубу и кран; резервные по сторонам | RESEARCH-03 §4.1/§4.3; схема spawn_point |
| 11. Декор как навигация: цвет, свет, вывески, стрелки, hazard | цветовые семейства зон; неон-кромки маршрута; таблички зон; hazard на краях; световые пятна | RESEARCH-03 §4.4/§4.6; приёмы трек-дизайна Velocidrone (мануал) |
| 12. Реальные bando-пятна — это «заброшенка + самодельные элементы» (диваны, граффити, антенны, костры) | кустарный FPV-клуб Z01: диваны, столы, бумбокс, антенна, гирлянды, граффити, бочка-огонь | Bando definition https://webiano.digital/knowledge-base/drones/fpv-flying/bando ; https://prowhooper.com/fpv-glossary ; RESEARCH-03 §4.4 |

---

## 6. Недоступное/не проверено (честный статус)

- Прямое скачивание файлов и проверка md5 моделей/текстур не выполнялись (нет shell-сети; задача и не просила скачивать).
- OGA отдал 403 программному fetch (в браузере сайт доступен); лицензии OGA-паков подтверждены поисковыми выжимками и текстом их же CREDITS-коллекции, но страницы моделей открыть повторно на этапе T-005.
- Sketchfab не проверялся под логином; конкретные CC0-модели кранов/неона в каталог не включены — только поисковые ссылки.
- Состав и размеры карт Liftoff/Uncrashed/TRYP — по официальным описаниям и вторичным каталогам; клиент симуляторов не устанавливался.
- Точные значения закатной палитры и поведение glow на целевом GPU — оценка; проверка рендером в T-004/T-006.

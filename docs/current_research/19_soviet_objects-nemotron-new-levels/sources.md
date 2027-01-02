# Источники исследования 19 (`bando_v3`: советские объекты, станки, технопанк)

**Дата обращения ко всем внешним URL:** 2027-01-02.
**Статус:** `[V]` — страница открыта целиком (`webfetch`) и/или факт подтверждён однозначной справочной таблицей; `[S]` — поисковая выжимка страницы (страница целиком не открывалась: 403/429/таймаут или не требовалась); `[E]` — оценка, не внешний факт.

## Репозиторий (worktree `C:\Temp\fpv-nemotron-levels`, HEAD `7c7db8c`)

- `levels/bando_v3/golden.json` — 98 731 tris, 315 meshes, 35 текстур, 1 LM-страница, 832 коллайдера, 278 SURF + 160 PROP, `.mtlvl` 24 544 232 Б `[V]`.
- `levels/bando_v3/README.md`, `levels/bando_v3/bv3_zones*.py`, `levels/bando_v3/src/custom/**`, `levels/bando_v3/src/textures/**` — состав и генераторы уровня `[V]`.
- `docs/current_research/17_bando_v3_soviet/{report.md,bando_v3_design.md,asset_catalog.md,palette.md,palette.json,sources.md}` — зоны Z01–Z13, ЦЕХ №1, эталоны масштаба, свет/таблички `[V]`.
- `docs/STATUS.md` (T-016, T-017), `docs/ORCHESTRATOR_LOG.md` L-020…L-022 — баг-листы PO и исправления `[V]`.
- `docs/PRODUCT_DECISIONS.md`; `docs/DEEP_RESEARCHER.md`; `.opencode/skills/blender-level-assets/SKILL.md` `[V]`.
- Входной список PO: `C:\Users\Kot\Desktop\советизация.txt` — использован как чек-лист, не как источник истины `[V]`.

## Станки и оборудование

| URL | Что подтверждено | Статус |
|---|---|---|
| https://mehanit.ru/press/tehnicheskie-harakteristiki-tokarno-vintoreznogo-stana-1k62 | 1К62: габариты 2812×1166×1324 мм (РМЦ 1000), масса 2140 кг | `[V]` (открыт) |
| https://www.axissteel.ru/stanok-1k62 | 1К62: 2812/3200×1166×1324, 3035 кг (вариант) | `[S]` |
| https://ru.wikipedia.org/wiki/16%D0%9A20 | 16К20: длина 2505…3795, ширина 1190, высота 1500; масса 2835…3685 кг | `[S]` (429 при открытии) |
| https://ck-stroyavto.ru/stanki-po-metallu/tokarnye-stanki-po-metallu/tokarno-vintoreznye-stanki/stanok-tokarno-vintoreznyy-universalnyy-16k20 | 16К20 (РМЦ 1000): 2795×1190×1500, 3010 кг | `[S]` |
| https://mashinform.ru/frezernye-stanki/68/6r82.shtml | 6Р82: 2470×1950×1950, 3300 кг; стол 1250×320 | `[V]` (открыт) |
| https://stankopostavka.ru/stanok-frezernyy-gorizontalnyy-6r82-6r82m-stol-320kh1250mm | 6Р82М: 2,3×2,0×1,7, 2940 кг (расхождение) | `[S]` |
| https://www.russtanko.ru/good-232 | 2Н135: 1030×835×2535, 1200 кг | `[S]` |
| https://mashinform.ru/sverlilnye-stanki/21/2n135.shtml | 2Н135: Ø сверления 35, стол 450×500 | `[S]` |
| https://mashinform.ru/shlifovalnye-stanki/37/3b722.shtml | 3Б722: 3300×2020×2290, 7100 кг; стол 1000×320 | `[S]` |
| https://st-ok.ru/product/3b722-ploskoshlifovanyj-stanok | 3Б722: 3410×2020×2290, 6950 кг (вариант) | `[S]` |
| https://mashinform.ru/kpo/pressy-mehanicheskie/kd2120.shtml | КД2120: 100 кН, стол 240×360, ход 50 | `[S]` |
| https://kpo-z.ru/press-mehanicheskij-krivoshipnyj-kd2120-2 | КД2120: 965×1045×1790 мм | `[S]` |
| https://www.axissteel.ru/stanok-16k20f3 | 16К20Ф3: 3700×2260×1650, 4000 кг | `[S]` |
| https://rustan.ru/stanki/tokarnye/po-metallu/chpu/russia/ts16k20f3 | 16К20Ф3: 2220×1150×1500 (расхождение) | `[S]` |
| https://belstanok.ru/product/stanok-tokarnyy-16k20f3-s-chpu-article38183 | 16К20Ф3: ЧПУ «Электроника НЦ-31», 400/220 мм, 1000 мм, 12,5–1600 об/мин | `[S]` |
| https://studfile.net/preview/1196322/page:2 | «Электроника НЦ-31»: назначение, дискретность 0,01 мм | `[S]` |
| https://rusprommeb.ru/proizvodstvennaya-mebel/metallicheskie-verstaki/verstak-slesarnyj-vm-01 | Верстак слесарный ВМ-01: 1500×750×850 | `[S]` |

## Светильники, электрика, автоматика

| URL | Что подтверждено | Статус |
|---|---|---|
| https://www.nvo24.ru/catalog/svetotekhnika/promyshlennye_svetilniki/osveshchenie_prolyetov_i_tunneley/rsp05_400_001_b_a_ip20_471kh500_alyum_otrazh_s_otverst_bez_pra | РСП-05-400-001: Ø471×500, 1,9 кг | `[S]` |
| https://www.etm.ru/cat/nn/9703613 | РСП-05-400-002: Ø471×500, 2 кг | `[S]` |
| https://www.profsector.com/component/367552/... | РСП-11-500: высота 510 мм | `[S]` |
| https://energo-vector.ru/catalog/ulichnoe-osveshchenie/konsolnye-svetilniki/6012 | РКУ06-400: 575×297×256, 5,5 кг | `[S]` |
| https://files.stroyinf.ru/Data1/10/10272 | ВСН 294-72: типы ППД(ППР)-100/200/500, ППД2-500 (габариты не извлечены) | `[S]` |
| https://transformator-energum.ru/product/transformatornye-podstantsii/odnotransformatornye-podstantsii-ktp-10-6-0-4-kv/podstantsii-ktpn-naruzhnoy-ustanovki/podstantsiya-ktpn-250-6-0-4 | КТПН-250: 3020×2100×2400, 750 кг | `[S]` |
| https://ktptm.ru/products/podstanciya_ktpn-t-k-k_250-10-0-4_s_rvz_ili_vna_tupikovaya | КТПН-250: 2000×1800×2400 (вариант) | `[S]` |
| https://tszi.ru/catalog/kioskovye-2ktp/2ktpn-250.html | 2КТПН-250: 7100×1800×2100, 2700 кг | `[S]` |
| https://tszi.ru/catalog/tm/tm-250.html ; https://chebelektra.com/transformator/tm250 | ТМ-250: 1450×800×1285, 1230 кг (варианты) | `[S]` |
| https://elars.ru/products/2720 | ШР11-73505: 700×1600×350 | `[S]` |
| https://greenlayn.ru/e-shchit-vru-shr11-73701-shrs1-20-ip31-elektrospektr-vshr701-31.html | ШР11: 1600×300, ширина 500 | `[S]` |
| https://www.texenergo.ru/catalog/list.html/311011 | Рубильники РП/РС: 264×194×142 … 430×230×170 | `[S]` |
| https://www.ess-ltd.ru/elektro/rps-yabpvu.php | ЯБПВУ1: 374×335×164, 7 кг | `[S]` |
| https://energogradek.ru/files/uploads/Products/238042/passport-osm1.pdf | ОСМ1-0,63: серия, габариты в приложении А | `[S]` |
| https://www.vseinstrumenti.ru/product/transformator-elektrotehnik-osm1-0-63-u3-220-5-24-et640312-22757907 | ОСМ1-0,63: 165×170×105, 7,5 кг | `[S]` |
| https://static.chipdip.ru/lib/004/DOC001004417.pdf | РП-21: масса не более 0,035 кг | `[S]` |
| https://exponat-online.ru/exhibit/19298767 | ЭЦПУ-6030: 480×435×250 | `[S]` |
| https://robotopedia.ru/robot/mp-9s ; https://studfile.net/preview/13113366/page:2 | МП-9С: 0,2 кг, 150–180 мм, 30 мм, 120°, 32–40 кг, ЭЦПУ-6030 | `[S]` |
| https://studbooks.net/2572243/tovarovedenie/naznachenie_oblast_primeneniya_tehnicheskie_harakteristiki_itekar | «Универсал-5.02»: 5 кг, вылет 1100 мм, 500 кг, 4 степени | `[S]` |
| https://pnevmocilindr.ru/pnevmotsilindr-100-80-1 | Пневмоцилиндр 100×80 по ГОСТ 15608-81 | `[S]` |
| https://901561.ru/produkcija/ognetushiteli_i_komplektujushhie/poroshkovye/?id=5 ; https://yestc.ru/catalog/ognetushitel-poroshkovyj-op-5.html | ОП-5: Ø133×550 мм | `[S]` |
| https://pozh-profi.com/e-store/pozharnye_shchity/tproduct/204562264482-schit-pozharnii-metallicheskii-s-yaschik | Пожарный щит: 1200×800×30 / 1200×1000×30 | `[S]` |

## Строительные материалы, ЖБИ, ограждения, вода, тепло

| URL | Что подтверждено | Статус |
|---|---|---|
| https://betonproject.ru/products/pk-60-15-8 | ПК 60-15-8: 5980×1490×220, 2850 кг | `[S]` |
| https://steelborg.ru/product/betonnaya-plita/zhbplt-pk60-d-15-8atvta-5980h1490h220-mm | ПК 60-15-8: 5980×1490×220 | `[S]` |
| https://a-s-i.ru/zhbi/dorozhnyye-plity ; https://gbirf.ru/catalog/dorozhnye-plity | Дорожная плита 1П/2П 30.18: 3000×1750×170, 2200 кг | `[S]` |
| https://betonproject.ru/products/ks-15-9 | КС 15-9: внеш. Ø1680, внутр. 1500, h 890 | `[S]` |
| https://oz-gbi.ru/for-construction/zhelezobetonnyy-zabor/zabor-po-2-i-po-2m/zabor-po-2 | ПО-2: 2500×150×3000, 1311 кг | `[S]` |
| https://smk-1.ru/products/po2 | ПО-2: 2500×3000×150, ГОСТ 13015-2012 | `[S]` |
| https://prm.zavodgbk.su/company/articles/opory_sv_kharakteristiki | СВ 95-2: 9500×165×240, 750 кг | `[S]` |
| https://files.stroyinf.ru/Data2/1/4293835/4293835911.pdf | СВ110-5 длиной 11 м для ВЛ 10–35 кВ | `[S]` |
| https://files.stroyinf.ru/Data2/1/4294852/4294852935.pdf | ГОСТ 9272-81: стеклоблок 194×194×98, 2,8 кг | `[S]` |
| https://td-utk.ru/product/shifer-8-volnovoy-1750x1130x5-2mm-seryy ; https://bftech.ru/products/1750113058-gost-bfz | ГОСТ 30340-2012: шифер 1750×1130×5,2–5,8, шаг 150, высота 40, 23–25 кг | `[S]` |
| https://truba-v-ppu.ru/catalog/id/150 ; https://plprom.ru/trubj-ppu | Сталь 108/159/219 с оболочкой Ø180/280/315 | `[S]` |
| https://awstroy.ru/product/vodonapornaya-bashnya-rozhnovskogo-vbr-50-18-obem-50m3-vysota-18m ; https://egoza-tag.ru/water-tower-rozhnovsky | ВБР 50/18: объём 50 м³, высота 18–21,5 м; ВБР-50-15 — 21,5 м | `[S]` |
| https://moscow.petrovich.ru/product/625116 | Кирпич 250×120×65, 3,2 кг, ГОСТ 530-2012 | `[S]` |
| https://agropak.net/catalog/konteynery-musornye-baki/konteynerytko/kontejner-dlya-musora-1-1m3-siniy | Контейнер 1,1 м³: 1370×1120×1260 | `[S]` |
| https://www.verta-tara.com/catalog/bochki/... | Бочка 210 л: 585×585×878, 16 кг | `[S]` |
| https://tradeacons.com/catalog/gazovye-ballony/ballon-kislorodnyy-40-litrov-200-atm-pntz ; https://tehgazservis.ru/catalog/kislorodnye_ballony/kislorodnyy_ballon_40_l | Кислородный баллон 40 л: Ø219×1400–1430 | `[S]` |
| https://ekaterinburg.petrovich.ru/product/1163800 | Шифер 1750×1130×5,8, 8 волн, 24 кг | `[S]` |

## Транспорт, железная дорога, техника

| URL | Что подтверждено | Статус |
|---|---|---|
| https://ru.wikipedia.org/wiki/%D0%9B%D0%B8%D0%90%D0%97-677 | ЛиАЗ-677: 10 565×2500×3033 мм | `[S]` |
| https://moyakollektsiya.ru/model/paz-672m-nashi-avtobusy-%E2%84%967-lyubimecz-publiki | ПАЗ-672М: 7150×2440×2952 | `[S]` |
| https://www.opex.ru/press/articles/obzor-zil-130 | ЗИЛ-130: 6675×2500×2400 | `[S]` |
| https://studfile.net/preview/9841159/page:2 ; https://www.drom.ru/catalog/gaz/frame/gaz-53a | ГАЗ-53: 6395×2380×2190–2220 | `[S]` |
| https://www.drom.ru/catalog/lcv/kamaz/5320/362740 ; https://ru.wikipedia.org/wiki/%D0%9A%D0%90%D0%9C%D0%90%D0%97-5320 | КамАЗ-5320: 7435×2500×2630 (без тента) | `[S]` |
| https://www.drom.ru/catalog/uaz/469/specs/dimensions | УАЗ-469: 4025×1785×2050 | `[S]` |
| https://auto.ru/catalog/cars/ig/2715/specifications | ИЖ-2715: 4130×1590×1825 | `[S]` |
| https://www.drom.ru/catalog/compare/lada-2107-78749-vs-moskvitch-412-303966.html | ВАЗ-2107 4145×1620×1446; Москвич-412 4120×1550×1480 | `[S]` |
| https://ru.wikipedia.org/wiki/%D0%98%D0%B6_%D0%AE%D0%BF%D0%B8%D1%82%D0%B5%D1%80-5 | ИЖ Юпитер-5: 2200×810×1300 | `[S]` |
| https://moto-planeta.ru/motoural/nahiurali/14820-osnovnye-razlichiya-ural-m67-36-i-imz-8103-30-ural.html | Урал 8.103-30: 2490×1700×1100 | `[S]` |
| https://tehnopik.ru/spravochnik/gabarity-i-ves-traktorov | МТЗ-80 3815×1970×2780; Т-150К 5800×2400×3000–3200; К-700 7400×2880×3200–3700 | `[S]` |
| https://specsts.ru/ | МТЗ-82: 4120×1970×2800 | `[S]` |
| https://autoopt.ru/auto/encyclopedia/tractor/umz/mark/umz-6l | ЮМЗ-6: 4095×1884×2600/2460 | `[S]` |
| https://ru.wikipedia.org/wiki/%D0%A7%D0%9C%D0%AD3 ; https://eltroll2.ru/zd/teplovoz/CHME3.php | ЧМЭ3: 17 220×3120×4637 (без антенны) | `[S]` |
| https://lococom.ru/tem2 | ТЭМ2: 16 970×3120×4355 | `[S]` |
| https://glogist.ru/site/onlineAlbum/id/97?slug=4-osnaya-cisterna-dlya-benzina-i-nefti-s-obemom-kotla-60-m3-s-tormoznoj-ploshchadkoj | Цистерна 15-Ц863: рама 10 800, котёл 10 300×Ø2800, h 4597 | `[S]` |
| https://g-logistic.ru/modeli-vagonov-i-ikh-kharakteristiki | Полувагон 12 076×2876; платформа 13 300×2770 | `[S]` |
| https://www.vsp74.ru/articles/dlina-i-razmery-strelochnykh-perevodov ; https://promtekhnologiya.ru/info/articles/katalog-strelochnykh-perevodov/... | Р65 1/9 — 26 039 / 31 035 мм; 1/11 — 33 363 мм | `[S]` |
| https://victorymuseum.ru/encyclopedia/technic/zheleznodorozhnye-voyska-i-sooruzheniya/semafor-dvukrylyy-sssr | Семафор: мачта 10 937 мм, крыло 1750 мм, 659 кг | `[S]` |
| https://naberezhna.ru/product/ostanovochnyi-pavilon-avtobusnaia-ostanovka-om-8 | Остановочный павильон ОМ-8: 5000×2000×2600 | `[S]` |
| https://btkran.com/krany-mostovye/5-tonn/22-5-m | Мостовой кран 5 т, пролёт 22,5: мост 22,7×3,3×0,9, 5,2 т | `[S]` |
| https://www.avito.ru/moskva/oborudovanie_dlya_biznesa?q=... ; https://xn----7sbabu8aed6c1a1g.xn--p1ai/product/telfer-3t-n-12m | Тельфер 3 т: строительная высота 1058 мм, 310 кг | `[S]` |
| https://www.stanotex.ru/stanki-na-perfokartah | Перфоленты 5–8 дорожек, перфокарты — ручная подготовка программ ЧПУ | `[S]` |

## Оценки `[E]` (не проверялись внешними источниками)

- Габариты ДИП-200/300, гидропресса, гильотинных ножниц, листогиба, конвейера, компрессора, гидростанции, ресивера, гидроцилиндра, маслобака, самодельных устройств.
- Габариты реле РП-21, АП-50, ПВ-3, ТС-180/250, считывателя перфоленты, стойки НЦ-31, шкафа ШУ, местного освещения, пневмораспределителя.
- Диаметр/высота ППД-500 (тип подтверждён ВСН 294-72, размеры — оценка).
- Габариты «Восход»/«Минск», сельхозтехники (прицеп 2ПТС-4, сеялка, плуг), антенн, таксофона, киоска, сушилки, качелей, скамеек, урн, таксофона.
- Проектные бюджеты tris/DC/коллайдеров/текстур и трудоёмкость (§5, §7).
- Точные значения света/палитры для новых объектов (по Research-17/T-017, рендером не перепроверялись).

## Расхождения и ограничения

- **6Р82:** mashinform 2470×1950×1950/3300 кг vs stankopostavka 2300×2000×1700/2940 кг — использовать 2470×1950×1950 как более полный справочник, проверить на рендере.
- **16К20Ф3:** axissteel 3700×2260×1650/4000 кг vs rustan 2220×1150×1500/4400 кг — вероятно, разные исполнения/РМЦ; для игры взять 3,7×2,3×1,65 (с кожухом/стойкой) или уточнить по паспорту.
- **ТМ-250:** 1450×800×1285 (chebelektra) vs 1285×1242×1035 / 1205×1065×1540 (tszi) — отличаются исполнения; взять 1,45×0,8×1,29 как компактный масляный.
- Страницы Wikipedia при `webfetch` были недоступны (429/таймаут) — использованы поисковые выжимки `[S]`; точные значения желательно перепроверить при финальном моделировании.
- Внешние CC0-модели станков/техники не искались отдельно: Research-17 уже показал отсутствие профильных советских моделей; ставка на собственные примитивы/Blender.

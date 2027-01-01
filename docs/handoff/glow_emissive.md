# T-004-nemotron-new-levels — emissive parity and glow halos

**Статус:** реализовано в ветке `task/T-004-nemotron-new-levels-glow-emissive`
(2027-01-01). Публичный `include/mt_api/` не менялся; новые поля ABI не
добавлялись.

## Для автора уровня

### Обычный самосветящийся материал

- `variant: "emissive"` — старый полный bright/fullbright-материал класса 3
  (лампы `race_ring`). Его поведение и overbright сохранены без изменений.
- `variant: "vertexlit"` или `"prop"` с числовым `emissive` теперь тоже
  получает самосвет в GL и CPU-рефе. `emissive: 0` (по умолчанию) не меняет
  картинку; положительное значение добавляет `albedo * emissive` к
  освещённому цвету.

Пример:

```json
{
  "id": "lamp_surface",
  "variant": "vertexlit",
  "diffuse": "tex://textures/lamp.png",
  "tint": [1.0, 0.82, 0.55, 1.0],
  "emissive": 0.35
}
```

### Мягкое гало (`variant: "glow"`)

1. В Blender сделай одну плоскость или cross из двух плоскостей (1–2 квада),
   ориентированные вручную. Билбординга в движке нет.
2. Используй обычный prop-формат вершин `RR_VF_PROP` (32 Б): позиция, нормаль,
   RGBA-цвет, UV. Отдельный `RR_VF_SPRITE` (20 Б) для halo не нужен и не
   используется.
3. Текстура — RGBA radial-gradient: яркое тёплое ядро, плавный уход alpha в 0
   к краю. Несколько гало лучше атласить в одну текстуру и мержить в 1–2
   меша/чанка, чтобы не плодить draw calls.
4. Материал:

```json
{
  "id": "lamp_halo",
  "variant": "glow",
  "diffuse": "tex://textures/halo_atlas.png",
  "tint": [1.0, 0.72, 0.38, 0.9],
  "emissive": 1.7
}
```

Компилятор маппит `glow` в класс 1 (`RR_MAT_PROP_VERTEXLIT`) и канонический
флаг `MATL.flags = 16` (`ADDITIVE`). Рантайм дополнительно выставляет
внутренний приватный селектор `RR_SHADER_MATF_GLOW` (`1 << 13`), выбирает
вариант `prop_vertexlit_glow` и переводит материал в `TRANSPARENT`-проход.

Параметры кадра для glow:

- depth test включён (`LEQUAL`);
- depth write выключен;
- cull face выключен для transparent-прохода;
- сортировка transparent-объектов back-to-front сохранена;
- blend переключается на `SRC_ALPHA, ONE` для glow-батча и возвращается к
  `SRC_ALPHA, ONE_MINUS_SRC_ALPHA` после батча/прохода;
- glow не участвует в статическом merge (merge eligible только для PROPS и
  ALPHA_TEST), поэтому прозрачная сортировка не теряется.

Это additive-реализация (вариант A из ADR-002 D1). Обычный alpha-blend
остаётся для существующих transparent-материалов; fallback на alpha-blend не
потребовался, потому что additive-путь прошёл mock-GL, CPU-реф, реальный GL
(`GeForce 9600 GT`) и полный ctest.

## Формулы цвета

Обычный prop class 1 в `prop_vertexlit.glsl`:

```text
lit  = vertex/sun/ambient lighting
color = albedo.rgb * tint.rgb * (lit + u_emissive.rgb * u_emissive.a)
```

где `u_emissive = (1,1,1,material.emissive)`. При `emissive = 0` добавка
нулевая.

Class 3 (`RR_EMISSIVE`) сохранён как раньше:

```text
color = albedo.rgb * tint.rgb * u_emissive.rgb * u_emissive.a
```

Glow (`RR_GLOW`):

```text
color = albedo.rgb * tint.rgb * u_emissive.rgb * u_emissive.a
alpha = clamp(albedo.a * tint.a * (1 - fog), 0, 1)
```

CPU-реф `rr_ref.c` использует те же формулы. Для glow и additive-материалов
CPU-растеризатор не пишет depth и смешивает пиксель как
`dst += src.rgb * src.a`; для обычных материалов depth/запись цвета прежние.

## Изменения каталога шейдеров

- Добавлен вариант `prop_vertexlit/glow` с define `RR_GLOW`.
- Каталог: **15 программ / 58 вариантов / 116 блобов / 19 material bindings**
  (было 15 / 57 / 114 / 18).
- `RR_GLOW` define bit: `1 << 22`.
- Внутренний material flag `RR_SHADER_MATF_GLOW`: `1 << 13`; канонический
  `RR_SHADER_MATF_ADDITIVE` (`1 << 4`, MATL flag 16) остаётся внешним.
- `tools/mtlvl_build.py` и `tools/mtlvl_schema.py` знают `variant:"glow"`
  (`class=1`, flags=`16`).

## Дальность камеры в CLI

Локальный `far` поднят с 400 до **2000 м** в:

- `tools/mt_ref_render.c`;
- `tools/mt_gl_smoke.c`;
- `tools/mt_test_frames.c`.

Приложение и публичный `include/mt_api/camera.h` с `far=800` не менялись.

## Тесты

- `tests/unit/test_rr_shader.c`: новые счётчики 15/58/116/19, проверка
  `prop_vertexlit/glow`, биндинга class1 + `GLOW` и компиляции всех вариантов.
- `tests/unit/test_rr_core.c`: mock-GL проверяет:
  - class1 всегда биндит `u_emissive`; для синтетического материала по
    умолчанию значение `w=0`;
  - glow компилирует `RR_GLOW`-шейдер;
  - blend `SRC_ALPHA/ONE` включается ровно на glow-draw и после кадра
    восстанавливается `SRC_ALPHA/ONE_MINUS_SRC_ALPHA`;
  - depth/cull state восстанавливаются.
- `tests/unit/test_rr_ref.c`: in-memory патч синтетической фикстуры
  превращает prop в карточку с radial RGBA-текстурой; проверяются
  осветление от `emissive=2`, additive-засветка центра glow, спад к краю,
  alpha=255 и детерминизм.
- `tests/tooling/test_shader_gen.py`: счётчики и наличие новых битов/варианта
  обновлены.

## Golden-хеши

После изменения CLI `far 400 -> 2000` и восстановления emissive-паритета
для class1 CPU `rr_ref_hash` у части кадров изменились. SSIM GL/CPU остаётся
высоким, пороги `0.98` / `0.005` не ослаблялись.

Контрольный эксперимент со старым `far=400` на новом коде:

- synthetic `front_spawn` воспроизвёл старый хеш `0xa832ebec7f1b5922`;
- `race_ring/start_spawn` воспроизвёл старый хеш `0x00bcfd7d9cc37806`;
- `bando/start_spawn` дал `0x5a7fc1f0832e5a07` вместо старого
  `0xd1c5d61181fd6555`, то есть на bando дополнительно влияет восстановленный
  class1 emissive (`emissive=0.35` у хупов).

Следовательно, изменения synthetic/stress/race_ring хешей в основном вызваны
изменением depth-проекции `far` и точного хеша пикселей; bando — суммой
`far` и emissive-паритета. Обновлены только hash-поля:

- `tests/fixtures/rr_ref/golden_hashes.json`;
- `tests/fixtures/rr_ref/level_render_hashes.json`;
- `tests/fixtures/stress/stress_scene_golden.json`.

## Ручная визуальная проверка

Временный уровень и PNG лежат вне репозитория:

- уровень: `%TEMP%/opencode/t004_glow/glow_demo.mtlvl`;
- CPU: `%TEMP%/opencode/t004_glow/glow_demo_ref.png`;
- GL: `%TEMP%/opencode/t004_glow/glow_demo_gl.png`.

Кадр содержит слева обычный emissive-квад, справа — additive glow с мягким
радиальным ореолом. Команды:

```powershell
python C:\Users\Kot\AppData\Local\Temp\opencode\make_glow_demo.py
build\windows-clangcl\mt_ref_render.exe `
  --level C:\Users\Kot\AppData\Local\Temp\opencode\t004_glow\glow_demo.mtlvl `
  --camera 0,1.55,6.2,0,0,60 --width 960 --height 540 `
  --out C:\Users\Kot\AppData\Local\Temp\opencode\t004_glow\glow_demo_ref.png --force

build\windows-clangcl\mt_gl_smoke.exe `
  --level C:\Users\Kot\AppData\Local\Temp\opencode\t004_glow\glow_demo.mtlvl `
  --camera 0,1.55,6.2,0,0,60 `
  --out C:\Users\Kot\AppData\Local\Temp\opencode\t004_glow\glow_demo_gl.png
```

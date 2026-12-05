# Разведка: локация и ассеты для переработки города (плотность, убрать скамейки)

Агент: `recon-level` (только чтение). Дата: 2026-11-18, 03:52–04:03 МСК.
Все факты — с диска этого дерева (`C:\projects\games\sao_VR`), проверены в этом прогоне, если рядом не написано иное.
Ничего не собиралось, редактор/Blender не запускались, git не трогался. Единственный созданный файл — этот отчёт.

---

## 0. Короткий вывод (TL;DR)

| Вопрос | Ответ |
|---|---|
| Что собирает уровень | `Tools/city_build/ue_city_canon_level.py` (UE-python commandlet) из FBX, уже выгруженных `export_canon_ue.py` (headless Blender) |
| Акторов в уровне | **564 ровно** по `export/city_level_manifest.csv`: 470 чанков + 86 лендмарков + 4 света + 1 PPV + 2 тренировочных + 1 PlayerStart |
| Скамейки | **~2 049 + парки/площади**: 918 в плане (`city_plan.json`, `rest.kind=bench`) + 1 131 в декор-слое (`details_manifest.json`, `type=bench`) + ~24 в `PARK` + парные у фонтанов; всё это **запечено в чанк-меши**, отдельных акторов-скамеек нет |
| Как убрать | `city/details.py` (dispatch-таблица `_PROPS`, `"bench": _bench` — строка 1084) + `city/plan_build.py` (`_rest`, строки 841–926) + `city/park.py:39,71` → пересборка blend → экспорт → импорт |
| Паки на плотность улиц | `Fantastic_Village_Pack` (бочки/ящики/прилавки/заборы/мостовые), `StylizedProvencal` (бочки/ящики/телега/заборы/кусты/деревья/клумбы), `StyleHex_Studio` (деревья, кусты, трава, цветы, камни), `StylizedTreesByMayu` (части деревьев), `FreePack-RocksStylized` (камни); `UnrealBucket` — интерьер, для улицы почти не годится |
| Culling | **Нет ничего**: ни `CullDistanceVolume`, ни `MaxDrawDistance`, ни HLOD, ни WorldPartition (ни в `Config/*.ini`, ни в `Source`, ни в манифесте) |
| Замер | `USaoPerfSubsystem` уже пишет покадрово `drawcalls`/`primitives` в `Saved/Profiling/*.csv`; `stat scenerendering` читается глазами, файлом — `stat dumpframe` |

---

## 1. Как собирается уровень (пайплайн)

### 1.1 Фактические файлы (имена из задачи устарели)

| Имя из задачи | Реальность |
|---|---|
| `Tools/city_build/ue_city_level.py` | **не существует** (`Test-Path` → False). Канон Ø1 км строит `Tools/city_build/ue_city_canon_level.py` |
| `Tools/city_build/export_ue.py` | существует, но это экспортёр **старого Ø3 км** города; для канона его оборачивает `export_canon_ue.py` |
| `export/*.csv` | манифесты лежат в `Tools/city_build/export/`: `chunk_manifest.csv` (470 строк), `city_level_manifest.csv` (564 строки) |

Почему обёртка: `export_ue.py::ensure_city()` открывает `city_final.blend`, если тот есть (экспортировал бы старый город), и знает только коллекции чанков/LANDMARKS, теряя слои земли `STREETS` (47 объектов) и `BIG_TREES` (50) — см. docstring `export_canon_ue.py:1-21`.

### 1.2 Порядок запуска (дословно из docstring’ов)

1. **Экспорт из Blender** (headless, редактор Blender не нужен, живое окно не трогается) — `export_canon_ue.py`:
   ```
   blender -b Tools/city_build/city_1km.blend -P Tools/city_build/export_canon_ue.py
   ```
   Результат: `Tools/city_build/export/chunks/*.fbx` (**470 файлов, проверено**), `export/landmarks.fbx` (86 мешей), `export/chunk_manifest.csv`, LOD0/1/2 внутри каждого FBX.
2. **Импорт + сборка уровня** (Unreal commandlet; **редактор должен быть закрыт**) — `ue_city_canon_level.py:25-30`:
   ```
   & "C:/Program Files/Epic Games/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe" `
       "C:/projects/games/sao_VR/sao_VR.uproject" -run=pythonscript `
       -script="C:/projects/games/sao_VR/Tools/city_build/ue_city_canon_level.py" `
       -unattended -nosplash -stdout -UTF8Output -log
   ```
   Среда: **`SAO_MIRROR_Y=1`** — уровень собран с зеркалом (PlayerStart стоит на `+8000`, см. `ue_city_canon_level.py:55-62`; `detect_mirror()` может определить сам по пробнику `_axis_probe`).
   Что делает: импорт FBX → `/Game/SaoAssets/City/Town1km/<name>` (+`/Landmarks/<name>`), LOD-группы, complex-as-simple коллизия `BlockAll`, затем `load_level` → destroy → spawn по манифесту → `save_current_level`. `new_level()` в этом проекте возвращает False в `-run=pythonscript` (комментарий `:18-23`).
3. Запись результата: `Tools/city_build/export/city_level_manifest.csv` — «доказательство» состава уровня.
4. Карта подключена в `Config/DefaultEngine.ini:3-4` (`EditorStartupMap` и `GameDefaultMap` = `/Game/SaoAssets/City/L_TownOfBeginnings`).

### 1.3 Что реально попадает в `/Game/SaoAssets/City/L_TownOfBeginnings`

Из `export/city_level_manifest.csv` (проверено группировкой):

| kind | шт. | что |
|---|---|---|
| `city_chunk` | **470** | чанки 50×50 м + слои земли (`STREETS`, `BIG_TREES`, `AVE_*`, `PLAZA_*`, `FOUNTAIN*`, `AVENUE_*`) |
| `landmark` | **86** | `COLOSSEUM_REF`, `PALACE_HERO`, `PARK`, `PARTERRE_E/W`, `PL_FOUNTAIN_*` (22), `PL_GATE_*` (8), `PL_STATUE_*` (48) — геометрия запечена в мировых координатах, актор в (0,0,0) |
| `light` | 4 | `City_Sun` (movable, pitch −42, yaw 35, intensity 8), `City_SkyAtmosphere`, `City_SkyLight`, `City_Fog` |
| `postprocess` | 1 | `City_PPV` |
| `training` | 2 | `SaoTrainingPlatform` (7500,7500,5; экземпляр переопределён в плиту 16×16 м) и `SaoTargetDummy` (7500,7500,125) |
| `playerstart` | 1 | `PlayerStart_City` (7500, 8000, 130) |

Ассеты: `Content/SaoAssets/City/Town1km` — **475 uasset** = 470 мешей + `M_City_Flat`, `M_City_Textured`, `M_City_Leaf` + 2 MI (`MI_City_DummyWood`, `MI_City_PlatformSand`); `Town1km/Landmarks` — 248 файлов; `Town1km/Textures` — 33.

Тайлы: 20×20 по 50 м, центр тайла `(−475+50i, −475+50j)` м, канон Ø1 км (`city_plan.json.scale`: `diameter_m=1000, wall_r=500, city_r=470`).
Треугольники канона (`chunk_manifest.csv`, сумма): **LOD0 5 827 769**, LOD1 3 489 928, LOD2 631 116 (строк с нулём LOD0 нет).

**Важная деталь для LOD:** `LOD_DIST_M = (1200, 2500)` м (`ue_city_canon_level.py:63`) — это не работает: в 5.8 у `UStaticMesh` нет свойства `screen_size`, код ловит исключение и пишет WARN (`:138-172`). Реальные дистанции переключения LOD — авто-вычисленные импортёром (`auto_compute_lod_distances = True`, `:116`), в игре не проверялись.

---

## 2. Скамейки: где, сколько, как убирать

### 2.1 Ассеты-скамейки в `Content` (сами по себе в уровень **не** поставлены)

| Ассет | путь |
|---|---|
| `SM_PROP_bench_01`, `SM_PROP_bench_02` | `Content/Fantastic_Village_Pack/meshes/props/furniture/` (104/118 КБ) |
| `SM_PROP_stool_01/02` | там же (табуреты, не скамейки) |
| `SM_Bench`, `SM_Stool` | `Content/StylizedProvencal/Meshes/` |

Проверено: в `city_level_manifest.csv` нет ни одного актора с этими ассетами — уровень из 564 акторов состоит только из чанков/лендмарков/света/стенда. То есть скамейки, которые видит игрок, **запечены в чанк-меши** как процедурная геометрия.

### 2.2 Сколько их на самом деле (два независимых источника)

| Источник | Файл | Скамейки |
|---|---|---|
| План (расстановка «архитектора») | `Tools/city_build/city_plan.json` → `counts.rest = 963`, `rest_kinds` | **bench 918**, gazebo 19, well 14, hammock 12 |
| Декор-слой (прифасадный/дворовый/площадный) | `Tools/city_build/details_manifest.json` (`count=49 090`) | **bench 1 131** |
| Парк | `city/park.py:39,69-71` (`_bench` на каждую аллею) | 24 (строки плана `PARK`) — входят в 918 |
| Парные скамейки у фонтанов | `city/props.py:503` (`bench(...)` в `fountain`), `city/details.py:1616` | входят в оба слоя |

Итого в геометрии города порядка **2 000–2 100 скамеек** (918 план + 1 131 декор, пересечения по площадям возможны, точное уникальное число без запуска Blender не снимается — это единственная оценка в отчёте).

Для масштаба: декор-слой всего — 49 090 посадок (`pot 8397, lantern 6610, barrel 5033, crate 4018, planter 3209, bucket 2789, sack 2352, trellis 2253, woodpile 1608, wheel 1469, bench 1131, broom 1109, puddle 1097, …`), плюс 8 359 объектов плана = **≈57 449 посадок**, и все они живут **внутри чанк-мешей** (`city/details.py:9-11`: «новых объектов в сцене не появляется»).

### 2.3 Где расставлены (правила и координаты)

* План: 88 улиц/площадей, `items_per_10m_frontage = 1.43`, `frontage_m = 51 791`.
  Скамейки по роли улицы: **street 809**, **plaza 109**.
  Топ-10 улиц по скамейкам: `ST_X_M100_0` 39, `ST_Y_P100_0` 34, `ST_X_M200_0` 32, `ST_X_P200_1` 28, `ST_X_P100_0` 25, `PARK` 24, `ST_Y_M100_0` 23, `ST_Y_P200_1` 23, `ST_X_M350_0` 21, `ST_X_M250_0` 20.
  Точные координаты — `city_plan.json` → `streets[].items[]` с `"type":"rest","kind":"bench","at":"x y"` (метры, +Y север, центр города 0,0).
* Декор: `details_manifest.json` → `items[] = {type:"bench", at:[x,y], rot, street}` (те же метры).
* Парк: `city/park.py:69-71` — вдоль прогулочной оси, шаг `half*0.6`.
* У фонтанов: `city/props.py:503` — `benches` по кругу; в декор-слое кольцо с 12 м (`details.py:1616`).

Пример по стартовой зоне (план 75,−80): **7 скамеек в радиусе 30 м**, 15 в радиусе 60 м, 2 — внутри тренировочного двора 46×46 м (`details_manifest`, тип bench).

### 2.4 Как убрать (точки правки, все — генерация в Blender, не UE)

| Файл:строка | Что | Комментарий |
|---|---|---|
| `city/details.py:1084` | `"bench": _bench` в `_PROPS` | **единая точка**: убрать ключ → исчезнут все 1 131 декор-скамейки (функция рисуется только через `_put`, `:1108-1120`) |
| `city/details.py:496-505` | сама `_bench()` (24 грани) | можно оставить неиспользованной |
| `city/details.py:1812-1813` | отдельный `_bench(...)` + `_rec("bench", …)` у беседок | обойти, иначе останутся ~10–20 штук |
| `city/details.py:1004,1141,1168,1260,1550,1570,1594,1631,1634,1666,1695,1708,1947` | веса `("bench", w)` в таблицах выбора | если `_PROPS` ключ удалён, эти веса безопасно падают в `_put` → `return 0` (проверено чтением `:1108-1111`) |
| `city/props.py:447` `bench()` | геометрия скамьи | общая для план/парк/фонтан |
| `city/plan_build.py:841-850` | `_rest()` — план рисует 918 | ветка `kind == "bench"`, `props.bench(...)` |
| `city/plan_build.py:911-912`, `:926` | скамьи у колодцев/площадей | |
| `city/park.py:39,71` | парковые | |
| `city_plan.json` (и `city_plan_frozen.json`) | `counts.rest`/`rest_kinds.bench` | правится либо `plan_validate.py`, либо генератором плана; иначе аудит `street_audit.py:76` будет считать «пустое место» |

Порядок: правка → пересборка `city_1km.blend` (`city_1km.build_all(...)`, см. docstring `city_1km.py:1`) → `export_canon_ue.py` → `ue_city_canon_level.py` (раздел 1.2). **Только правка UE-уровня скамейки не уберёт** — они внутри мешей.

Замечание: удаление скамеек выигрыша по перфу почти не даёт (1 131 × 24 грани ≈ 27 тыс. треугольников из 5.83 млн) — это дизайн-правка, а не оптимизация.

---

## 3. Импортированные паки: что есть и что годится для плотности улиц

Размеры (проверено): `Fantastic_Village_Pack` 642 uasset / 1 214 МБ; `UnrealBucket` 535 / 2 475 МБ; `StylizedProvencal` 355 / 271 МБ; `StyleHex_Studio` 89 / 72 МБ; `StylizedTreesByMayu` 33 / 8 МБ; `FreePack-RocksStylized` 14 / 11 МБ.

### 3.1 Таблица «пак → меши» (только проверенные имена файлов)

| Пак | 10–20 имён | Для плотности улиц |
|---|---|---|
| **Fantastic_Village_Pack** (`meshes/props/**`) | `SM_PROP_barrel_01…08`, `SM_PROP_box_01…05`, `SM_PROP_basket_01…03`, `SM_PROP_bucket_01/02`, `SM_PROP_planks_01…03`, `SM_PROP_market_v01_01…v04_02` (8 прилавков), `SM_PROP_fence_v01_01…v04_03` (18), `SM_PROP_fence_door`, `SM_PROP_fence_door_gate`, `SM_PROP_bridge_wood_01…04`, `SM_PROP_railing_v01…v03`, `SM_PROP_wall_wood*`, `SM_PROP_watchtower_wood_01/02`, `SM_PROP_foundation_wood_01…05`, `SM_PROP_stairs_wood_01…03`, `SM_PROP_walkway_wood`, `SM_ENV_TREE_village_LOD0`, `SM_ENV_PLANT_grass_village`, `SM_BLD_body_v01_01` (+ окна/балконы/двери/дымоходы `SM_BLD_*`) | **главный набор**: бочки, ящики, корзины, вёдра, прилавки, заборы, мостки, стойки. Телег и фонарей-мешей нет |
| **StylizedProvencal** (`Meshes/`) | `SM_Barrel`, `SM_Barrel_Open`, `SM_Barrel_Top`, `SM_Crate_01…03`, `SM_Bench`, `SM_Stool`, `SM_Cart`, `SM_Wheel`, `SM_Fence_01/02`, `SM_Bush_01…04`, `SM_Tree_01…03`, `SM_Tree_Cypress`, `SM_Flower_01…03_a/b/c`, `SM_Flower_Pot`, `SM_Jar_01/02`, `SM_Shrine`, `SM_WoodenPlank_01…03`, `SM_WoodenBeam_01…05`, `SM_RoofTile_01…04` | **телега, колёса, бочки, ящики, заборы, кусты, кипарис** — лучший «деревенский» сет. Есть BP-варианты (`BP_PRE_Flower_Pot_*`) |
| **StyleHex_Studio** (`Free_Packs/FREE_Stylized_Forest_Sample/Meshes/`) | `SM_Tree_Birch_1/2`, `SM_Tree_Broadleaf_1/2`, `SM_Fol_Bush_1/2`, `SM_Fol_Flower_Clump_1…3`, `SM_Fol_Grass_Clump_1…5`, `SM_Stone_1…3`, `SM_Stone_Boulder_1` | **деревья целиком + кусты/трава/цветы** — лучший источник зелени для плотности; 18 мешей |
| **StylizedTreesByMayu** (`01_Trees/`) | `SM_Elm_Bark`, `SM_Elm_leaves`, `SM_Fir_bark`, `SM_Fir_leaf`, `SM_SphericalTree`, `SM_Willow`, `SM_Willow_Bark`, `SM_Treeit_Leaves`, `SM_Treeit_Leaves_2`, `SM_TreeLeaves_High`, `SM_Trunk`, `SM_Bark_02`, `SM_Pyramid_Cards_Leaves`, `SM_Pyramid_Spherical_Leaves`, `SM_Cross_Front_Cards_Leaves` | деревья **собраны из частей** (ствол/листва/карточки) — для массовой расстановки неудобно, для 3–5 геройских деревьев годится |
| **FreePack-RocksStylized** (`Meshes/`) | `SM_Rock_01…SM_Rock_011` (12) | камни/валуны для обочин, дворов, подпорных стенок |
| **UnrealBucket** (`Library/ArchViz/…`) | `SM_AntiqueVase`, `SM_Chair_01`, `SM_Chair` (Chair_02), `SM_ArmChair`, `SM_DiningChair`, `SM_Chandelier_01`, `SM_CoffeeGrinder`, `SM_ClassicConsole`, `SM_Grinder_Body/Drawer/Handle`, `SM_ForestInAJar` | интерьер/архвиз: для улицы почти не годится (кроме вазы/стула как мелочи у дома) |

### 3.2 Чего в паках НЕТ (не искать зря)

| Нужно | Факт |
|---|---|
| фонари/лампады мешами | нет ни в одном паке. Свет города — **процедурный**: `hero_chunk.py:867 lamp_post()`, `city/props.py` `lantern()`; план ставит 1 049 ламп, декор — 6 610 |
| вывески/таблички | мешей нет; `sign_board()` (`hero_chunk.py:908`), `_signpost`, `_chalkboard`, `_hotelsign` в `city/details.py` — процедурные |
| телеги | только `StylizedProvencal/SM_Cart` (+`SM_Wheel`); в FVP телег нет |
| клумбы | `SM_Flower_Pot`, `BP_PRE_Flower_Pot_*`, `SM_Fol_Flower_Clump_*`; сами клумбы — процедурные (`_flowerbed`, 723 шт. в декор-слое) |

Практический вывод: **всё, что реально нужно для плотности, уже импортировано** (`Fantastic_Village_Pack` + `StylizedProvencal` + `StyleHex`); новых ассетов покупать не требуется. Но ставить их отдельными акторами нельзя без роста draw calls — либо в декор-слой (запекание в чанк), либо через HISM/ISM.

---

## 4. Что видит игрок с `PlayerStart_City` (7500, 8000, 130)

### 4.1 Где он стоит

UE (7500, 8000) → план (75, −80) м (учтено зеркало Y). Ближайшие пространства (расстояние по отрезку, `city_plan.json.streets`):

| Пространство | id | расстояние | что это |
|---|---|---|---|
| площадь-кольцо Колизея | `ARENA_RING` | **14.3 м** | plaza, width 12 м, длина 124 м, **531 предмет** — самый плотный отрезок города |
| тренировочный двор | `SQ_TRAIN_1` | **23.5 м** | plaza 46×46 м, 17 предметов («Арена-двор у Колизея») |
| рыночная улица | `ST_X_P050_0` | 29.8 м | market, 9.2–10.4 м ширины, 119 предметов |
| вторая рыночная | `ST_Y_M050_1` | 32 м | market, 82 предмета |
| главный проспект | `AVE_Y_MINUS` / `AVE_X_PLUS` | 75.7 / 80.2 м | parade, 26 м ширины |
| площадь фонтана SE | `SQ_FOUNTAIN_SE` | 81.1 м | 68×68 м, рынок |

То есть старт — **внутри арены-двора у Колизея**, в 75–80 м к юго-востоку от центра. «Главная площадь» в смысле фонтанов/рынка — на 80–150 м, дворец (`scale.palace`, 126×83 м) — на (0, +186.7) м, парк — на (250, −330) м.

### 4.2 Где пусто (измерено)

| Радиус от старта | объектов плана | декор-слоя | домов | деревьев | скамеек | плотность (объектов / 100 м²) |
|---|---|---|---|---|---|---|
| 10 м | 3 | 0 | 0 | 0 | 0 | 0.95 (план) |
| 30 м | 43 | 67 | **0** | 10 | 7 | 1.52 + 2.37 |
| 60 м | 132 | 688 | 43 | 33 | 15 | 1.17 + 6.08 |
| 100 м | 327 | 1 745 | 104 | 84 | 36 | 1.04 + 5.55 |
| 150 м | 718 | 4 242 | 260 | 178 | 71 | 1.02 + 6.00 |

Выводы:
* **Пусто ровно во дворе**: квадрат 46×46 м (2 116 м²) — 17 объектов плана + **38** объектов декора, 0 домов, 0 скамеек в центре, в радиусе 10 м — 3 объекта и ни одного предмета декора. Это осознанная «арена» (утоптанный песок + частокол), но визуально это большая голая плита перед игроком.
* Сразу за двором — наоборот, очень плотно: `ARENA_RING` 531 предмет на 124 м (≈4.3 предмета/м погонный) и 6.08 объектов декора на 100 м² в радиусе 60 м. Контраст «голая арена → плотная набережная» — главная причина ощущения пустоты.
* Периферия города тоже пустая: тайлы на r≈450–500 (центры (500,−100), (−300,400), (400,−300), (−450,−100), (150,−450), (−100,−450)) содержат **1–3 объекта** — это кольцо у стены, застройки там нет.
* Средняя плотность декор-слоя по тайлам внутри r≤470: медиана **184** посадки на тайл 50×50 м (p25 132, p75 214, max 263) — то есть «нормальный» тайл уже плотный, а центр двора и внешнее кольцо — нет.

### 4.3 Скриншоты в `Tools/city_build/*.png` (перечислены по именам, не смотрел)

Все — рендеры Blender, не UE. По площади/улицам/стартовой зоне:
`city_plan.png`, `city_plan_frozen.png`, `final_city_plan.png`, `final_plan.png`, `chunks_plan.png` (генплан);
`1km_aerial.png`, `1km_color_aerial.png`, `final_city_aerial.png`, `chunks_main.png` (общие виды);
`1km_avenue.png`, `1km_street.png`, `1km_color_wide.png`, `final_city_street.png`, `final_street.png`, `final_street2.png`, `final_main.png`, `street_*` (улицы);
`colosseum_plaza.png`, `col_arena2.png`, `col_arena_eye.png`, `col_arena_top.png`, `col_from_arena.png`, `col_half_arena.png`, `col_half_hero.png`, `col_hero.png`, `col_in.png`, `col_out.png`, `final_colosseum.png` (арена/Колизей — стартовая зона);
`fountain_eye.png`, `fountain_view.png`, `fountain_check2.png`, `courtyard_view.png` (площадь фонтана / дворы);
`hero_street*.png`, `hero_facade_v1…v8.png`, `hero_composed.png` (фасады/плотность застройки);
`chunk_preview_street.png`, `chunk_view_1/2/3_top.png`, `chunk_preview_top.png` (чанки);
`compare_ref_vs_blender.png` (сверка с референсом).
Кадров из UE для города нет — только `Saved/Screens/*` прошлых проверок (HUD и т.п.).

---

## 5. Каллинг и производительность: что есть сейчас

### 5.1 `Config/DefaultEngine.ini` (проверено построчно)

| строка | ключ | значение |
|---|---|---|
| 3-4 | `EditorStartupMap` / `GameDefaultMap` | `/Game/SaoAssets/City/L_TownOfBeginnings` |
| 2 | `GlobalDefaultGameMode` | `/Script/sao_VR.SaoVRGameMode` |
| 20-22 | `r.ForwardShading` / `vr.InstancedStereo` / `r.AntiAliasingMethod` | `True` / `True` / `3` (MSAA) |
| 23-26 | `r.DefaultFeature.AutoExposure/AmbientOcclusion/MotionBlur` | все `False` |
| 31-39 | `r.Shadow.Virtual.Enable=0`, `r.DynamicGlobalIlluminationMethod=0`, `r.ReflectionMethod=0`, `r.RayTracing=False`, `r.AllowStaticLighting=True`, `r.GenerateMeshDistanceFields=True`, `r.Substrate=True`, `r.Substrate.ProjectGBufferFormat=0` | forward-профиль PCVR |
| 54 | `OcclusionPlugin=` | **пусто — аппаратного occlusion нет** |
| 73-79 | `r.ScreenPercentage=100`, `r.MSAACount=4`, `xr.SecondaryScreenPercentage.HMDRenderTarget=100`, `r.DynamicRes.OperationMode=0`, `r.VRS.Enable=0`, `r.VRS.EnableSoftware=0` | разрешение и сглаживание зафиксированы |

**Чего нет вообще** (grep по `Config/*.ini` + `Source/sao_VR/**` + манифест):
`CullDistanceVolume`, `MaxDrawDistance`, `r.ViewDistanceScale`, `HLOD`, `WorldPartition`, `r.LOD*`, `MinLOD`, `r.Shadow.CSM.MaxCascades` (кроме дефолта), расстояние дистанционного отсечения на акторах.

Следствие: каждый чанк-актор **никогда не отсекается по расстоянию** — вперёд-фрустум попадает всё, что геометрически в кадре, включая чанки в 470 м. Только frustum-каллинг и (отсутствующий) occlusion.

### 5.2 HLOD / WorldPartition / CullDistanceVolume

* HLOD — нет ни ассетов (`*_HLOD*` в `Content/SaoAssets/City` не найдено выборочно), ни `WorldPartitionHLOD` в ini/скрипте сборки.
* WorldPartition — уровень собран как обычная карта (`.umap` 898 271 байт, mtime 17.11 20:16); ни `bEnableWorldPartition`, ни `WorldPartitionSettings` нигде нет.
* `CullDistanceVolume` — ни одного актора: `city_level_manifest.csv` содержит только 6 `kind` (см. 1.3).
* LOD — 3 уровня на меш (LOD0/1/2), дистанции переключения заданы импортёром автоматически, из скрипта (`screen_size`) в 5.8 не задаются (`ue_city_canon_level.py:63,138-172`).
* Свет: `City_Sun` **movable** → все 556 чанк/лендмарк-мешей попадают в CSM-проход теней каждый кадр (при `r.AllowStaticLighting=True`, но без построенной освещённости).
* Материалы: 3 мастер-материала + 2 MI на весь город — потенциально мало секций на чанк; но в `CH_011_009.uasset` ссылок на `M_City_*` не найдено (в ассете только собственный путь и `H_Stone_Pave_OBJ`), т.е. **назначение материалов чанкам не подтверждено** — надо смотреть в редакторе (по памяти проекта меши были «flat grey», `ue_city_canon_level.py:350`).

### 5.3 `Source/sao_VR/Perf/SaoPerfSubsystem.*` — что умеет

`USaoPerfSubsystem : UTickableWorldSubsystem` (`SaoPerfSubsystem.h:27`), в обычной игре не тикает (`DoesSupportWorldType` — только Game/PIE, `:34-35`).

* Команды: **`SaoPerf.Start [label]`**, **`SaoPerf.Stop`**, **`SaoPerf.Status`** (`.cpp:66-79`).
* Запуск из командной строки (`.h:22-24`): `sao_VR.exe -nohmd -emulatestereo -SaoPerf -SaoPerfSeconds=30 -SaoPerfWarmup=5 -SaoPerfLabel=baseline` (+`-SaoPerfExit` — выход после замера, `.cpp:63`).
* Пишет `Saved/Profiling/SaoPerf_<label>_<stamp>_frames.csv` со столбцами
  **`frame, frame_ms, game_ms, render_ms, gpu_ms, drawcalls, primitives`** (`.cpp:335-346`: `GNumDrawCallsRHI[0]`, `GNumPrimitivesDrawnRHI[0]`) и `_summary.csv` (avg/median/p95/max/min, `:328`).
* GPU-время — `RHIGetGPUFrameCycles(0)` (`:239`).
* Есть готовый замер-эталон (но **не города**, а тестовой карты 14.11): `Saved/Profiling/SaoPerf_v7_committed_20261114_134136_summary.csv` → `frame_avg 7.16 мс`, первая строка frames: **130 drawcalls, 145 391 primitives**. Замеров города в `Saved/Profiling` нет (последние — 14.11).

### 5.4 Как читать `stat scenerendering` / `stat rhi` в прогоне

| Способ | Что даёт | Пригодность |
|---|---|---|
| `stat scenerendering` / `stat rhi` | оверлей на экране (Mesh draw calls, primitives, RHI memory) | только глазами/скриншотом, в CSV не попадает |
| **`SaoPerf.Start/Stop`** | drawcalls + primitives + frame/render/gpu ms покадрово в CSV | **основной путь**, уже в проекте |
| `stat dumpframe -ms=0.001 -root=initviews` | дамп кадра в лог/файл (`Engine\Source\Runtime\Core\Private\Stats\StatsCommand.cpp:1874`) | для разбора «почему столько draw calls» |
| `-csvCaptureFrames` + `-benchmark` | CSV по кадрам | альтернатива, не настроено |
| Playtest Rig (`Docs/playtest.md`) | `exec_command("SaoPerf.Start city")`, `wait(30)`, `exec_command("SaoPerf.Stop")`, `shot("start")` | **да** — API есть, `Tools/playtest/api.py`; статистику читаем из CSV, а не из оверлея |

Ответ на вопрос «можно ли читать stats через API»: **текст оверлея — нет** (он рисуется), **числа — да**, через `USaoPerfSubsystem` (draw calls/primitives/времена) и `stat dumpframe`; плюс `api.exec_command` позволяет дёргать любые консольные команды и `api.wait_for` — ждать строку в логе.

---

## 6. Бюджет draw calls и конкретный план

### 6.1 Инвентарь (для расчёта)

| Величина | Значение | Источник |
|---|---|---|
| Акторов-мешей | **556** (470 чанков + 86 лендмарков) | `city_level_manifest.csv` |
| Всего акторов | 564 | там же |
| Трисов LOD0 / LOD1 / LOD2 | 5.83 M / 3.49 M / 0.63 M | `chunk_manifest.csv` |
| Уникальных мешей | 556 (470 + 86) | `Town1km` (475 uasset) + `Landmarks` (248 файлов) |
| Материалов-мастеров | 3 (`M_City_Flat/Textured/Leaf`) + 2 MI | `Content/SaoAssets/City/Town1km` |
| Посадок в чанк-мешах | ≈57 449 (декор 49 090 + план 8 359) | `details_manifest.json`, `city_plan.json` |
| Culling volumes / HLOD / WP | 0 / 0 / 0 | ini, source, манифест |

Оценка draw calls (forward, instanced stereo — один проход на оба глаза):
* в 90°-фрустуме из 556 акторов оказывается ~25–35 % → **140–200** чанков/лендмарков;
* секций на меш: 1–3 (материалов мало, но фактическое назначение не подтверждено) → **140–600** базовых draw;
* тени CSM: `City_Sun` movable, все меши — кастеры; при 2–4 каскадах это ещё **×2–4** по дальним каскадам → суммарно **ожидаемо 500–2 000** draw calls и 0.8–2.5 M примитивов;
* VR-бюджет на 90 Гц — 11.1 мс на кадр, на Quest 3 через Link обычно целятся в ≤8–9 мс `render_ms`.

Это **оценка**, а не замер: замеров города нет (см. 5.3). Первым делом — измерить (6.3), потом резать.

### 6.2 План по объёмам (сначала дешёвое, без пересборки blend)

**Шаг 1 — дистанционное отсечение (даёт больше всего, ~1 вечер).**
Проверенное API 5.8:
* `UPrimitiveComponent::SetCullDistance(float)` — `Engine\Source\Runtime\Engine\Classes\Components\PrimitiveComponent.h:3022`;
* поля `LDMaxDrawDistance` (`:337`), `CachedMaxDrawDistance` (`:344`, «0 = не отсекать по расстоянию»), `bAllowCullDistanceVolume` (`:461`);
* `ACullDistanceVolume` + `FCullDistanceSizePair{Size, CullDistance}` — `Engine\Source\Runtime\Engine\Classes\Engine\CullDistanceVolume.h:16-52` (пара подбирается по диаметру bounding sphere примитива).

Предлагаемые числа (город 1 км, VR, LOD0/LOD1/LOD2 уже в мешах):

| Что | Cull distance | Почему |
|---|---|---|
| чанки-«начинка» (мелкий декор, LOD0 дома 50 м) | **25 000–30 000 uu (250–300 м)** | на 300 м 50-метровый чанк занимает ~9.5° — дальше читается LOD2 |
| чанки с крупными доминантами (ARENA_RING, площади, PALACE-чанки) | 45 000 uu (450 м) | силуэт нужен для ориентира |
| лендмарки (`COLOSSEUM_REF`, `PALACE_HERO`, `TOWN_HALL`, фонтаны) | **80 000 uu (800 м)**, без cull | это карта-ориентир, 86 мешей |
| `SaoTargetDummy`, `SaoTrainingPlatform` | не отсекать | геймплей в 5 м от старта |

Реализация — отдельный идемпотентный commandlet (по образцу `ue_city_canon_level.py`): пройти `EditorActorSubsystem.get_all_level_actors()`, для каждого `StaticMeshActor` вызвать `component.set_cull_distance(X)` (python-имя от `SetCullDistance`) по правилу «имя актора → класс расстояния», сохранить карту. Альтернатива без кода на акторах — 6–8 `ACullDistanceVolume` с парами `(Size 5000 → 30000)`, `(Size 20000 → 45000)`, но объёмы надо расставлять по секторам, и они не действуют на акторы с `LDMaxDrawDistance != 0`.

**Шаг 2 — тени (следующий по величине выигрыш).**
`City_Sun` movable и все чанки кастеры. Проверенные cvar: `r.Shadow.CSM.MaxCascades` (`SceneRendering.cpp:471`), `r.Shadow.MaxResolution` (`ShadowSetup.cpp:709`). Предложение: 2 каскада, `r.Shadow.MaxResolution=1024`, и **отключить `cast_shadow` у чанков дальше ~60 м** (или сделать `City_Sun` статическим и запечь — но тогда нужен light build на 5.8M трисов; для VR это правильнее, но дороже по времени).
Замечание: `r.Shadow.MaxCSMResolution` и `r.Shadow.DistanceScale` в исходниках 5.8 **не найдены** — не использовать.

**Шаг 3 — материал/секции (проверить, потом решать).**
Посмотреть в редакторе, сколько слотов у типового чанка и назначен ли `M_City_Textured`. Если слотов >1 на чанк и материалы разные — слить в один атлас/мастер (минус 1–2 draw на чанк = 150–300 кадров).

**Шаг 4 — плотность улиц (то, ради чего переработка).**
Добавлять **не акторами**, а: (а) в декор-слой `city/details.py` (бесплатно по draw calls — геометрия вливается в чанк-меш, `DETAILS.md:9-11`), либо (б) HISM/ISM-акторами по типам (1 draw на тип на чанк). Ориентир по количеству: сейчас двор 46×46 м имеет 17 предметов плана + 38 декора; для «плотно» нужно ~150–250 предметов на такой двор (прифасадный ряд с шагом 1.5–2.5 м, как в `DETAILS.md:38-42`), т.е. ×4–6 к текущему.
Материал для плотности — из раздела 3: FVP (бочки/ящики/прилавки/заборы), Provencal (телега, колёса, кусты, кипарис), StyleHex (деревья/кусты/трава).

**Шаг 5 — если после 1–4 всё ещё тяжело.**
Слияние чанков 2×2 в 100-метровые кластеры (**470 → ~120 акторов**) уменьшает draw calls, но ухудшает гранулярность отсечения; для VR предпочтительнее оставить 50 м + cull. HLOD в non-WP уровне в 5.8 — не путь (HLOD теперь часть World Partition); World Partition для 1 км города с 556 акторами — избыточен.

### 6.3 Как мерить (протокол прогона)

1. Сборка game/editor-таргета (не в этой задаче), запуск:
   ```
   UnrealEditor.exe C:\projects\games\sao_VR\sao_VR.uproject -game -nohmd -emulatestereo -windowed -resx=1280 -resy=720 `
     -ExecCmds="SaoPerf.Start city_start"
   ```
   либо через Playtest Rig: `exec_command("SaoPerf.Start city_start")`.
2. Маршрут (4 точки, по 15–20 с стоя/прохода): (1) PlayerStart 7500,8000,130 взгляд на север (арена/Колизей); (2) `ARENA_RING` y≈−8600, взгляд вдоль кольца; (3) `AVE_Y_MINUS` (x=0, y≈−8000) взгляд на площадь; (4) `SQ_FOUNTAIN_SE` (15000,−15000). Плюс проход по рыночной `ST_X_P050_0` (x≈5000).
3. `SaoPerf.Stop` → читать `Saved/Profiling/SaoPerf_city_<точка>_*_frames.csv`.
4. Критерии приёмки (предложение): `frame_ms median ≤ 11.1` (90 Гц) при `render_ms ≤ 9`; `drawcalls p95 ≤ 600`; `primitives p95 ≤ 1.5 M`; рост пиков на площади/арене — не более ×1.5 от стартовой точки.
5. Для «почему» — `stat dumpframe -ms=0.001 -root=initviews` (пишет в лог, `StatsCommand.cpp:1874`) + `stat scenerendering` на скриншоте (`api.shot()`).
6. До/после каждого шага плана — один и тот же маршрут и одно разрешение (иначе числа несравнимы); фиксировать `r.ScreenPercentage=100`, `xr.SecondaryScreenPercentage.HMDRenderTarget=100`, MSAA 4x (уже в ini).

---

## 7. Риски и что не проверено

1. **Замеров города нет** — все перф-числа в разделе 6 оценочные; сначала измерение, потом правки.
2. Точное число скамеек — оценка (918 план + 1 131 декор, пересечения возможны); для отчёта «до/после» надо снять `details_manifest.json` заново после пересборки (там будет точный список).
3. Назначение материалов чанкам **не подтверждено** (в `CH_011_009.uasset` ссылок на `M_City_*` нет). Проверить в редакторе до планирования шага 3.
4. Реальные дистанции LOD — авто импортёра, в игре не проверялись; при cull 250–300 м может оказаться, что чанк уходит в LOD2 слишком поздно/рано.
5. `MIRROR_Y`: пересборка уровня **обязана** идти с `SAO_MIRROR_Y=1`, иначе город зеркалится (PlayerStart уедет на −8000).
6. `city_plan.json` и `city_plan_frozen.json` идентичны по размеру (2 045 988 б) — при правке плана синхронизировать оба, иначе аудит `street_audit.py` и сборка разойдутся.
7. Правка блендер-сборки требует живого Blender/headless-прогона (`city_1km.build_all`) — это вне read-only задач recon-агента; здесь только точки правки.
8. `L_TownOfBeginnings.umap` пересохранён 17.11 20:16 (позже сборки 13:51) — перед правками стоит понять, что менялось (возможно, ручные правки в редакторе), иначе пересборка их сотрёт.

---

## 8. Быстрая шпаргалка «что где лежит»

| Что | Путь |
|---|---|
| Сборка blend | `Tools/city_build/city_1km.blend` (113 МБ, 17.11 13:02) + `city_1km.py` + пакет `Tools/city_build/city/*.py` |
| План города | `Tools/city_build/city_plan.json` (+ `city_plan_frozen.json`, `city_plan.md`) |
| Декор | `Tools/city_build/city/details.py`, манифест `Tools/city_build/details_manifest.json` |
| Экспорт | `Tools/city_build/export_canon_ue.py` → `Tools/city_build/export/chunks/*.fbx` (470), `landmarks.fbx`, `chunk_manifest.csv` |
| Импорт/сборка UE | `Tools/city_build/ue_city_canon_level.py` → `Content/SaoAssets/City/Town1km`, `L_TownOfBeginnings.umap`, `export/city_level_manifest.csv` |
| Отчёты предыдущих агентов | `Saved/city_recon_report.md`, `Saved/verify_report.md`, `Tools/city_build/REPORT_FINAL.md`, `DETAILS.md`, `STREETS_REPORT.md`, `VR_BUDGET.md` |
| Перф | `Source/sao_VR/Perf/SaoPerfSubsystem.{h,cpp}`, `Saved/Profiling/*.csv`, `Docs/PCVR-Performance.md` |
| Плейтест | `Docs/playtest.md`, `Docs/playtestrig_api_contract.md`, `Tools/playtest/` |
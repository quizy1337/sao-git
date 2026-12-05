# Recon: смерть в SAO, VR-melee, перф UE5, кабан, осколки

Дата: 2026-11-18. Источники проверялись вживую (SAO Wiki API, Sketchfab API, Poly Haven API, Fab, исходники UE 5.8.4).
Пометки: **[проверено]** — прочитано в источнике/коде; **[не проверено]** — не смотрел видео/не запускал; **[предложение]** — наше решение.

## 1. Эффект смерти в SAO

- **[проверено]** Эп. 14 (финал Aincrad): «the moment his HP dropped zero … before the system managed to delete Kirito, and the two **shattered into thousands of polygons**». В романе: тело «медленно разваливалось», время для Кирито замедлилось. — https://swordartonline.fandom.com/wiki/Sword_Art_Online_Episode_14
- **[проверено]** Эп. 1: Кляйн в западном поле у Города Начал убивает моба «Frenzy Boar» (свирепый кабан). — https://swordartonline.fandom.com/wiki/Sword_Art_Online_Episode_1
- **[проверено]** Кабан канона: длина 120 см, **синяя шерсть**, светящиеся красные глаза, плоское рыло, клыки. — https://swordartonline.fandom.com/wiki/Frenzy_Boar
- **[проверено]** Эп. 3: Сати гибнет в лабиринте 27-го этажа; канон вводит «End Phase» — **10 секунд**, пока мёртвого игрока ещё можно воскресить предметом. — https://swordartonline.fandom.com/wiki/Sword_Art_Online_Episode_3
- **[не проверено]** Цвет/звук/длительность по видео: видео не смотрел, таймкоды не подтверждаю. Словесный канон — только «рассыпается на тысячи полигонов».
- **[предложение]** Палитра: ядро #DFF7FF → #8FE3FF, кромка #4FB8E8, короткая вспышка #FFF3C4; звук — стеклянный «crunch» 0.4–0.6 с; длительность 0.6–0.9 с.

## 2. Урон в VR-melee

- **[проверено, код]** Мод Zandatsu для Blade & Sorcery (open source): порог `MinSwingSpeed = 7 м/с` (настройка 1–40, шаг 0.5), сравнение с `impactVelocity.magnitude`; отсечка по кромке: `|dot(swing_dir, edge)| < 0.5` (~60°) — режем только когда ведёт кромка; свип по позициям клинка между кадрами, потому что «на 7 м/с и 90 fps клинок прыгает ~8 см за кадр»; дебаунс `SameSwingSeconds`/`RecutDelay` + жёсткий пол **0.15 с**; скорость читается ДО удара (тяжёлый предмет гасит клинок за один шаг физики). — https://github.com/StainlssHalo0/Zandatsu-Blade-and-Sorcery
- **[проверено, обсуждение]** Ванильный B&S различает piercing / hacking / slashing; урон зависит от глубины проникновения и типа удара. — https://steamcommunity.com/app/629730/discussions/0/1842440600599833456/
- **[проверено]** Until You Fall — НЕ физика: полоса Guard, базовый урон оружия, лимит комбо; «широкие взмахи бьют сильнее» у части оружия; направление удара задаётся маркерами. — https://untilyoufall.fandom.com/wiki/Combat_Basics , https://steamcommunity.com/app/858260/discussions/0/2242175020583522168/
- Swordsman VR: физика оружия и брони (броня гасит/отражает), публичной формулы скорости нет. — https://thevrdimension.com/swordsman-the-interview/
- **[вывод]** Официальных порогов скорости ни у одной из трёх игр нет; единственные конкретные числа — в коде модов B&S (7 м/с, 0.15 с, 60° по кромке).

## 3. Оптимизация UE 5 для VR

- **[проверено]** Бюджет: чуть меньше **11 мс GPU** (reprojection), 500–1000 draw calls, 1–2 млн треугольников, ~2 мс композитора. — https://developers.meta.com/horizon/documentation/native/pc/dg-performance-guidelines/
- **[проверено]** Epic: инстансинг — «if one element of an instanced group is visible, the whole group will be drawn»; LOD обязателен. — https://dev.epicgames.com/documentation/unreal-engine/vr-performance-testing-in-unreal-engine
- **[проверено]** CullDistanceVolume: массив пар (размер, дистанция); у актора Min/Max Draw Distance; Current Max Draw Distance только читается (его задал volume). — https://dev.epicgames.com/documentation/unreal-engine/visibility-and-occlusion-culling-in-unreal-engine
- **[проверено, код 5.8]** `r.VisibilityTasksParallel` **не существует**; актуально `r.Visibility.TaskSchedule` (default 1 = async task graph, 0 = render thread) и `r.Visibility.FrustumCull.NumPrimitivesPerTask` (0 = auto). `vr.RoundRobinOcclusion` default **0**, для стерео включать. — SceneVisibility.cpp / SceneRendering.cpp UE 5.8.4
- **[проверено]** `r.HZBOcclusion=0` рекомендован для VR; страница Epic XR Best Practices — UE4-эпохи (`vr.PixelDensity` в 5.8 нет), ini оттуда копировать нельзя. — https://dev.epicgames.com/documentation/en-us/unreal-engine/xr-best-practices-in-unreal-engine
- **[проверено]** HLOD: объединяет Static Mesh Actors в прокси-меш по дистанции → меньше draw calls. — https://dev.epicgames.com/documentation/en-us/unreal-engine/hierarchical-level-of-detail-in-unreal-engine
- **[проверено]** Significance Manager — плагин + своя логика; сам по себе перф не улучшает. — https://dev.epicgames.com/documentation/unreal-engine/significance-manager-in-unreal-engine

## 4. Ассеты кабана

Sketchfab (API, downloadable, лицензия подтверждена):
- **Wild Boar - Male** — 22 875 faces, **73 анимации**, CC-BY, Dakta.Grower.Nzl — https://sketchfab.com/3d-models/wild-boar-male-12f708036ee4452b96c0352acb1c6fbf
- **Low Poly Wild Boar** — 2 308 faces, CC-BY, Hanabi_Map — https://sketchfab.com/3d-models/low-poly-wild-boar-c629c82f34754fd09230b2c9563296ac
- **Boar** — 2 226 faces, 5 анимаций, CC-BY, anru97580 — https://sketchfab.com/3d-models/boar-30e7851e9ab14d51aff4bcd7d93836bb

Poly Haven: 522 модели, в категории `creature` только `street_rat` — **кабана нет** (https://polyhaven.com/models).
Fab (платные, не бесплатные): **ROG Creatures: Boar** 30k трис, 2 версии, от $19.99; **Wild Boar - Male** с мобильной версией 2 700 трис, от $34.99; ещё есть Realistic Boar, Poly Art Boar, Medhue Boar. — https://www.fab.com/search?q=boar
Канон синий — готовые модели бурые, нужна перекраска.

## 5. «Растворение в осколки» без Niagara

- **[проверено, код 5.8]** `UProceduralMeshComponent::CreateMeshSection_LinearColor(..., bCreateCollision=false)`; в заголовке прямо: collision «adds significant cost». Пересборка секции каждый кадр — нагрузка на render thread; лучше один PMC на смерть или ISM с трансформами осколков.
- **[проверено, код 5.8]** `UMaterial::TwoSided` и `bIsThinSurface` — есть; `TranslucencySortPriority` / `TranslucencySortDistanceOffset` — на примитиве.
- Подводные камни: unlit-translucent не пишет глубину → сортировка ломается; two-sided удваивает шейдинг; Vertex Color + Unlit + Masked/Dither вместо транслюсента; тонмаппинг сдвигает цвет эмиссии — мерить по кадру.
- В forward-профиле проекта нет Nanite/Lumen/VSM — «осколки на Nanite» не вариант.
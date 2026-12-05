# Recon: шлейф, свечение, выпад, LOD, HP-пояс, слоты, рука

Дата: 2026-11-18. Режим: только чтение (сборка/редактор/git не запускались; факты — из файлов рабочего дерева).
Единицы UE: длина — см, скорость — см/с, время — с (`Source/sao_VR/Skills/SaoSkillTypes.h:125`).

## 1. Шлейф меча

- Класс — **процедурный меш**: `USaoBladeTrailComponent : UProceduralMeshComponent`, `Source/sao_VR/Skills/SaoBladeTrailComponent.h:23`. Тик — `TG_PostPhysics` (`.cpp:14`).
- Геометрия: фиксированный буфер `2 × max(MaxSamples,2)` вершин, `UpdateMeshSection` без пересоздания RHI (`.cpp:123-157`). На каждый сэмпл две точки: внутренняя и кончик (`.cpp:214-218`).
- **Длина — НЕ по всему лезвию**: `LengthFraction = 0.3333` — внешняя треть от кончика (`.h:60-65`); внутренняя точка = `Lerp(Base, Tip, 1-LengthFraction)` (`.cpp:214-215`), т.е. на 2/3 от пятки.
- **Порог скорости**: `MinTipSpeed = 200` по умолчанию (`.h:44-46`), но из ini приходит **250** (`Config/DefaultGame.ini:233` → `SaoSkillComponent.cpp:217,675`). Скорость — смещение кончика за кадр (`.cpp:79-84`); сэмпл пишется только при `LastTipSpeed >= MinTipSpeed` (`.cpp:90-92`).
- Жизнь/затухание: `SampleLifeTime = 0.13` дефолт / **0.09** из ini; `MaxSamples = 28`; `FadePower = 1.6` / **2.2** из ini (`DefaultGame.ini:234-236`).
- **Альфа/цвет**: вершинный цвет, RGB = серый `Fade*Brightness`, альфа = возраст^FadePower; передняя кромка ×`FrontEdgeAlpha=0.65`, внутренняя ×`InnerEdgeAlpha=0.06` (`.cpp:198-223`, `.h:67-76`). Материал — MID с параметрами **`TrailColor`** (vector) и **`TrailIntensity`** (scalar) (`.cpp:44-50`); материал `/Game/Skills/Materials/M_SaoTrail` (`SaoWeaponActor.cpp:25,80-84`). Цвет шлейфа = `IgnitionColor` оружия (белый), синхронизируется каждый кадр (`SaoWeaponActor.cpp:100-108,168-170`).
- Параметры в ini — только 4 ключа: `TrailMinTipSpeed`, `TrailLifeTime`, `TrailMaxSamples`, `TrailFadePower` (`[SaoVR.Skills]`, `DefaultGame.ini:233-236`; чтение `SaoSkillComponent.cpp:217-220`, применение `673-678`). `LengthFraction`, `InnerEdgeAlpha`, `FrontEdgeAlpha`, `Brightness`, `MaterialIntensity` — **только дефолты C++**, из ini не читаются.

## 2. Свечение лезвия

- MID создаётся в `ASaoWeaponActor::RefreshIgnitionMaterial()`: на слот `IgnitionMaterialSlot` (дефолт **1**, `SaoWeaponActor.h:141-146`) вешается `/Game/Skills/Materials/M_SaoBladeIgnition`, параметры: **`Ignition`** (scalar) и **`GlowColor`** (vector) (`SaoWeaponActor.cpp:321-350`).
- API: `SetIgnition(Alpha 0..1)` (`SaoWeaponActor.cpp:352-366`), `SetIgnitionColor` — пишет и в MID, и в шлейф (`368-381`), `FadeIgnitionOut(Duration)` (`383-387`).
- **Заряд**: на старте `SetIgnition(0)` (`SaoSkillChargeAbility.cpp:55`), по прогрессу `SetIgnition(Progress)` (`79-87`), на 100 % `SetIgnition(1.0)` + тег Armed + двойная вибрация (`106-132`).
- **Выпад**: `SetIgnition(1.0f)` при активации (`SaoSwordLungeAbility.cpp:79`); гашение `IgnitionFadeOutTime = 0.35` с (`SaoSkillTypes.h:183-185`, ini `DefaultGame.ini:229`).
- **Сейчас свечения на мече нет**: у Kirito sword 2 в ini `IgnitionSlot=-1` (`DefaultGame.ini:105-106`), код это применяет (`SaoSkillComponent.cpp:261-263,435-436`) — `RefreshIgnitionMaterial` выходит при слоте < 0 (`SaoWeaponActor.cpp:323-326`). Шлейф при этом работает (белый).
- **Цвета сейчас**: `IgnitionColor = FLinearColor::White` (`SaoWeaponActor.h:270`); из ini/кода цвет нигде не переопределяется → свечение и шлейф белые. Параметра с именем `Emissive` в коде нет — в материале могут быть свои имена, но ассет бинарный, без редактора не проверить; код управляет только `Ignition`/`GlowColor`.

## 3. Выпад (первый скилл): дальность/скорость

- `[SaoVR.Skills]` `Config/DefaultGame.ini:222-227`: **`LungeDistance=500`** (см = 5 м), **`LungeSpeed=6000`** (см/с = 60 м/с), `LungeHitboxWidthScale=2.0`.
- Дефолты в коде: `FSaoSkillSettings::LungeDistance = 500.0f`, `LungeSpeed = 6000.0f`, `LungeHitboxWidthScale = 2.0f` (`SaoSkillTypes.h:170-181`).
- Чтение: `SaoSkillComponent.cpp:211-213`. Масштаб — сантиметры и см/с; длительность = `LungeDistance / LungeSpeed` ≈ **0.083 с** (`SaoSwordLungeAbility.cpp:72-73`). Направление — горизонтальный forward по yaw HMD, Z выравнивается (`SaoSwordLungeAbility.cpp:66-70`).
- Прочие ключи секции: `ChargeDuration=1.5`, `FastExitSpeed` (дефолт 200), `SwingTipSpeed=260`, `ChargeHaptic*`, `IgnitionFadeOutTime=0.35`, `BladeDamage`, `GrabDistance=35`, `WeaponRest*` (`DefaultGame.ini:80-246`).

## 4. LOD: «20 метров для LOD1» — в текстовых файлах НЕ найдено

Проверено: `Config/DefaultEngine.ini` (нет LOD/Cull/ViewDistance-ключей), весь `Source/sao_VR` (нет `CullDistance`/`LODScreenSize`), `Docs/`, `Tools/`, `Plugins/`. Литерала «20 м для LOD1» нет.

Что есть фактически:
- Городские LOD-полосы: **`LOD_DIST_M = (1200.0, 2500.0)`** — `Tools/city_build/ue_import_city.py:43-44` и `Tools/city_build/ue_city_canon_level.py:63`.
- Применение: `mesh.set_editor_property("screen_size", sizes)` (`ue_city_canon_level.py:162-165`), но в UE 5.8 этого свойства больше нет — скрипт ловит исключение и пишет WARN, полосы **не применяются** (`ue_city_canon_level.py:166-172`). В UE 5.8 `FStaticMeshLODInfo::ScreenSize`/`bAutoComputeLODScreenSize` помечены deprecated (движок `Engine/Source/Runtime/Engine/Classes/Engine/StaticMesh.h:720-736`, `ComputeLODScreenSize` — `:966-967`), расстояния LOD считаются автоматически/по LOD-группе.
- LOD-группы и их screen size — `Engine/Config/BaseEngine.ini:2683` (`[StaticMeshLODSettings]`) и `:3600-3603` (LODGroups `ScreenSize 1.0/.3/.15/.1`). Переопределение групп возможно секцией `[StaticMeshLODSettings]` в `Config/DefaultEngine.ini`, но это группа, а не отдельный меш.
- Единственное «2000» в проекте — торможение персонажа (`VRPlayerPawn.cpp:145`) и дистанция CSM в `Docs/PCVR-Performance.md:81`; к LOD отношения не имеют.

Вывод: если «20 м» видно в редакторе, оно живёт **внутри `.uasset` статик-мешей** (per-mesh LOD), а не в Config/Source. Менять на 35 м нужно либо (а) `LOD_DIST_M` в двух скриптах + повторное применение к ассетам через редактор/MCP (сейчас скрипт это молча не делает), либо (б) per-asset LOD group/screen size через редактор, либо (в) проектную секцию `[StaticMeshLODSettings]` (группа `LevelArchitecture`) в `DefaultEngine.ini`.

## 5. HP-пояс над противником

- База — намеренно `UProceduralMeshComponent` (`SaoHealthBeltComponent.h:49`), видимая геометрия — дочерний `BeltVisual` (`UStaticMeshComponent`) с `SM_SaoHealthBar`, материалы `M_SaoHealthBar_Border`/`M_SaoHealthBar_Fill` (`.cpp:56-58,91-104`).
- **Привязка**: `HealthBelt->SetupAttachment(GetCapsuleComponent()); SetRelativeLocation(0)` — центр капсулы, т.е. середина роста (`Targets/SaoTargetDummy.cpp:408-411`; капсула r=30, half-height=100 — `:271`).
- **Ориентация**: тик `TG_PostUpdateWork` (`.cpp:80-82`); `UpdatePlayerFacing` берёт точку зрения первого PlayerController (`.cpp:286-295`) и считает yaw `ComputeBeltYawDegrees`: `Right = Up × Forward`, затем `RightYaw + 35°` (`.cpp:252-271`). Константа **`GPlayerSideBiasDeg = 35.0f`** (`.cpp:65`) — это и есть единственный «сдвиг/доворот»; отдельного смещения влево нет. Смещение сетки — `BeltVisual->SetRelativeLocation(ZeroVector)` (`.cpp:97`).
- **Масштаб**: внешний радиус меша = `Bounds.Origin.X + Extent.X`, высота = `2*Extent.Z`, масштаб = target/mesh (`.cpp:329-349`); числа: `BeltRadiusCm=50`, `ArcFraction=1/3`, `BeltHeightCm=10`, `BorderCm=1.5`, `bFaceLocalPlayer=true` (`.h:109-125`); ini `BeltRadiusCm=50`, `ArcFraction=0.333333`, `BeltHeightCm=10`, `BorderCm=1.5` (`DefaultGame.ini:265-268`). Дуга ≈ 104.7 см.
- **Заливка**: маска в материале, `Fill = HealthFraction` (`.cpp:401`), UV «ArcUV» запечён; заполнение убывает справа (`.cpp:20-24`, `DefaultGame.ini:263-264`). Цвет — `FillColor` по порогам 50/20 % (`.cpp:226-237`); `TrackColor`, `TrackOpacity`, `Glow`, `Softness` (`.cpp:67-72,401-406`).
- Цвета: «эталон» — поля `HealthyColor(0.02,0.78,0.24)`, `WoundedColor(1,0.7,0.02)`, `CriticalColor(0.8,0.005,0.002)` (`.h:139-147`); но самотест/`GetTierColorForFraction` использует другие константы `(0.03,0.85,0.30)`, `(1,0.78,0.04)`, `(1,0.05,0.03)` (`.cpp:49-51,239-250`). Расхождение — факт, стоит свести.
- **Другого HP-бара противника нет**: `HUD/SaoHealthHudWidget` — HP игрока (`SaoHealthHudWidget.h:18-19`); маркер враждебности — только ромб (`Hostility/SaoHostilityMarkerWidget.cpp:63-72`).

## 6. Слоты и скиллы

- 5 слотов заданы строками ini `+Slots=Имя|X,Y,Z|полуразмеры` (`DefaultGame.ini:183-187`): `Overhead (0,0,220)`, `RightShoulder (-15,32.5,155)`, `LeftShoulder (-15,-32.5,155)`, `RightHip (-5,32.5,90)`, `LeftHip (-5,-32.5,90)`, все кубы 60 см (half 30). Контракт: `RequiredSlotCount=5`, half 25–30, зазор 5–10 см (`DefaultGame.ini:192-196`).
- Разбор строк — `SaoSkillComponent.cpp:265-302`; дефолт без ini — один куб над головой (`SaoMotionSlotComponent.cpp:28-35`). Система координат: начало VROrigin (пол), поворот только yaw HMD, +X вперёд, +Y вправо, +Z вверх (`SaoSkillTypes.h:21-33`, `SaoMotionSlotComponent.cpp:145-172`). Слоты сейчас все **сзади** (X = −15/−5); «спереди» потребует положительного X.
- **События** (нативные теги, `SaoSkillTags.cpp:7-16`): `Sao.Skill.Slot.Entered`, `Sao.Skill.Slot.Exited` (EventMagnitude = скорость выхода, см/с), `Sao.Skill.Swing`, `Sao.Skill.Charged`; состояния `Sao.Skill.State.Charging`, `Sao.Skill.State.Armed`; теги способностей `Sao.Ability.Charge`, `Sao.Ability.Lunge`.
- Сенсор рассылает события только на смене состояния (`SaoMotionSlotComponent.cpp:185-200`); payload: Magnitude + OptionalObject = оружие, **имени слота в payload нет** (`:225-230`) — имя только в логе (`:237`).
- Способности: `USaoSkillChargeAbility` триггерится `Event_SlotEntered` + GameplayEvent (`SaoSkillChargeAbility.cpp:26-30`), копит `ChargeDuration`, ставит Armed (`:106-111`), на быстром выходе (≥ `FastExitSpeed`) шлёт `Event_Swing` (`:142-167`). `USaoSwordLungeAbility` требует Armed, блокирует сам себя (`SaoSwordLungeAbility.cpp:19-36`), тратит заряд (`:63`). Вибрация жёстко в **правую** руку (`SaoSkillAbilityBase.h:30-32`).
- **Добавить слоты** = только строки `+Slots=` (+ `RequiredSlotCount` под контракт самотеста); код менять не нужно. Но все слоты запускают один и тот же заряд: чтобы у слота был свой скилл, надо добавить имя слота в payload и отдельные теги/способности.
- **«Двойной удар» сейчас отсутствует.** Есть только двойной импульс вибрации готовности (`ReadyPulseGap=0.12`, `ReadyPulseScale=1.0`, `SaoSkillTypes.h:155-160`; реализация `SaoSkillChargeAbility.cpp:118-132`). Урон — одиночный оверлап хитбокса в окне взмаха (`SaoWeaponActor.cpp:130-136,156`), выпад один.

## 7. Рука и крепление оружия

- Меч **не прицеплен** к руке при спавне: отдельный актор в мире, лежит у правой руки (`SaoSkillComponent.cpp:358-359`; `WeaponRestX/Y/Z` — `DefaultGame.ini:156-158`). В руку попадает только грипом.
- Ввод: рост грипа через порог **0.6** → `SkillComponent->TryGrab(Hand)` (`VRPlayerPawn.cpp:2018-2030`); отпускание — `OnHandGripReset` → `ReleaseGrab` (`:2033-2047`).
- Проверка «дотянулся»: расстояние от контроллера до рукояти ≤ `GrabDistance` (ini 35 см, `DefaultGame.ini:154`; код `SaoSkillComponent.cpp:633-641`).
- Крепление: `AttachToComponent(HandComponent, SnapToTargetNotIncludingScale)` + снап-смещения из ini (`SnapGripOnGrab`, `GripSnap*` — `SaoWeaponActor.cpp:561-580`, `DefaultGame.ini:124-130`).
- Рука хранится в оружии: `bHeld/HeldHand`, `GetHeldHand()` (`SaoWeaponActor.h:83-85`; запись `SaoWeaponActor.cpp:557-559`). Узнать, в какой руке меч: `SkillComponent->GetWeapon()->GetHeldHand()` (или `GetHeldHand() != EControllerHand::Right`).
- Контроллеры: `LeftController`/`RightController` с motion source `"Left"`/`"Right"` (`VRPlayerPawn.cpp:159-165`), передаются в `SkillComponent->Initialize(...)` (`:399`); `GetHandController(Hand)` (`SaoSkillComponent.cpp:615-618`).
- Для свечения/вибрации/меню: свечение — на акторе оружия, рука не важна; вибрация сейчас игнорирует `HeldHand` (всегда Right, `SaoSkillAbilityBase.h:32`); меню — сенсорное, жест считается по каждой кисти отдельно (`Menu/SaoMenuHandGestureComponent`).

---

## Что менять

1. `Config/DefaultGame.ini:106` — `IgnitionSlot=-1` → `1` (или слот с эмиссивным материалом), иначе свечение лезвия физически не включается.
2. `Config/DefaultGame.ini:222-227` — `LungeDistance`/`LungeSpeed` (сейчас 500 см / 6000 см/с); при желании длиннее/быстрее — только эти ключи, пересборка не нужна.
3. `SaoWeaponActor.h:270` / `SetIgnitionColor` — задать цвет свечения (сейчас White); если нужен цвет из ini — добавить ключ `IgnitionColor*` в `[SaoVR.Skills]` + чтение в `SaoSkillComponent::LoadSettings` и вызов `SetIgnitionColor`.
4. `SaoBladeTrailComponent.h:60-84` — если нужен шлейф по всему лезвию: `LengthFraction` 0.3333 → 1.0; если нужен тюнинг из ini — вынести `LengthFraction`/`InnerEdgeAlpha`/`FrontEdgeAlpha`/`Brightness`/`MaterialIntensity` в `FSaoSkillSettings` + `LoadSettings`/`ApplySettingsToWeapon` (`SaoSkillComponent.cpp:217-220,673-678`).
5. LOD 35 м — нет текстового места «20 м»: менять `Tools/city_build/ue_import_city.py:44` и `Tools/city_build/ue_city_canon_level.py:63` (`LOD_DIST_M`) **и** применять к ассетам через редактор/MCP, т.к. в 5.8 `screen_size` не записывается (`ue_city_canon_level.py:166-172`); альтернатива — `[StaticMeshLODSettings]` в `Config/DefaultEngine.ini` (группа `LevelArchitecture`).
6. HP-пояс: сдвиг/угол — `Targets/SaoHealthBeltComponent.cpp:65` (`GPlayerSideBiasDeg=35`) и/или `BeltVisual->SetRelativeLocation` (`.cpp:97`, сейчас ноль); цветовые константы свести: `.h:139-147` против `.cpp:49-51`.
7. Слоты: новые — только строки `+Slots=` в `Config/DefaultGame.ini:183-187` (+ `RequiredSlotCount:192`); для разных скиллов на слот — расширить payload именем слота в `SaoMotionSlotComponent.cpp:225-230` и добавить теги/способности.
8. Вибрация по руке меча — `Skills/SaoSkillAbilityBase.h:30-32` (`HapticHand` заменить на `Weapon->GetHeldHand()` в `PlayHaptic`); сейчас при мече в левой руке вибрирует правая.
# Разведка: система урона `sao_VR` (UE 5.8.4)

**Дата:** 2026-11-18. **Режим:** только чтение (код, конфиг, дерево исходников). Ни один файл
`Source/`, `Config/`, `Content/` не изменён; сборка, редактор, PIE и git не запускались.
Все утверждения ниже — статический разбор кода; рантайм-проверки в этой сессии **не выполнялись**.

---

## 0. TL;DR (что важно знать до переписывания)

1. **Меч не использует штатный путь урона UE.** `ASaoWeaponActor` находит `UHealthComponent`
   у цели и вызывает `ApplyDamage` напрямую (`Source/sao_VR/Skills/SaoWeaponActor.cpp:701-709`).
   `AActor::TakeDamage`, `OnTakeAnyDamage`, `FDamageEvent` и `FHitResult` в этом пути **не участвуют**.
2. **Попадание — оверлап коробки, опрашиваемый каждый кадр** в окне 0.20 с после быстрого взмаха
   (`SaoWeaponActor.cpp:153-165`), урон фиксированный 25, не чаще 1 раза в 0.35 с по одной цели.
3. **Зон попадания нет.** У мишени коллизия — только капсула, все видимые части `NoCollision`
   (`Source/sao_VR/Targets/SaoTargetDummy.cpp:300,313,326,338,352,374`), скелетного меша нет
   (`Source/sao_VR/Hostility/SaoHostilityCharacter.cpp:40-45`). Никаких костей/сокетов/хитбоксов на голову,
   шею, предплечья не существует.
4. **Скорость клинка** считается в двух независимых местах, обе в **см/с**: кончик лезвия для урона
   (порог 260) и сенсор слотов — относительно игрока, со сглаживанием 0.05 с (порог 200).
5. Каталога `Source/sao_VR/Combat/` **нет** (есть только `Health`, `Hostility`, `HUD`, `Menu`, `Perf`,
   `Skills`, `Targets`). Ни одного `IMPLEMENT_*_AUTOMATION_TEST` в модуле нет.
6. Две несогласованные ветки урона: меч бьёт напрямую в `UHealthComponent`, моб — через
   `UGameplayStatics::ApplyDamage` (`Source/sao_VR/Hostility/SaoMobCharacter.cpp:176`).

---

## 1. Урон «от касания»: кто, чем, как часто

### 1.1 Поток вызова (меч)

| Шаг | Где | Что происходит |
|---|---|---|
| 1 | `SaoWeaponActor.cpp:116` | `ASaoWeaponActor::Tick` — единственный драйвер урона |
| 2 | `SaoWeaponActor.cpp:120-128` | Скорость кончика: `TipSpeed = Dist(Tip, PrevTip) / DeltaSeconds`, см/с |
| 3 | `SaoWeaponActor.cpp:133-136` | Если `TipSpeed >= SwingTipSpeedThreshold` → `LastSwingTime = Now` |
| 4 | `SaoWeaponActor.cpp:156` | `bDamageActive = bDamageForced \|\| (Now - LastSwingTime) <= SwingDamageWindow` |
| 5 | `SaoWeaponActor.cpp:159-164` | `BladeHitBox->GetOverlappingActors(...)` → `ApplyBladeHit` на каждого |
| 6 | `SaoWeaponActor.cpp:662-672` | `HandleBladeBeginOverlap` — тот же гейт, но по событию входа |
| 7 | `SaoWeaponActor.cpp:674-712` | `ApplyBladeHit`: дедуп по времени, поиск `UHealthComponent`, прямой урон |

### 1.2 `ApplyBladeHit` — точные строки

- отсев себя и владельца: `SaoWeaponActor.cpp:676-679`;
- дедуп: `TMap<TWeakObjectPtr<AActor>, double> LastDamageTimePerTarget`, сравнение
  `(Now - *LastTime) < DamageCooldownPerTarget` — `SaoWeaponActor.cpp:691-699`;
- цель обязана иметь `UHealthComponent`, иначе урона нет: `SaoWeaponActor.cpp:701-705`;
- запись времени и **прямой** вызов: `Health->ApplyDamage(DamagePerHit, this, GetInstigatorController())`
  — `SaoWeaponActor.cpp:707-709`;
- лог `Blade hit %s: %.1f damage (tip speed ...)` — `SaoWeaponActor.cpp:710-711`.

### 1.3 Частота и кратность

- Гейт «взмах = удар»: 260 см/с (`Config/DefaultGame.ini:209`), окно 0.20 с
  (`Source/sao_VR/Skills/SaoWeaponActor.h:186`), кулдаун по цели 0.35 с
  (`SaoWeaponActor.h:182`), урон 25 (`Config/DefaultGame.ini:227` → `SaoWeaponActor.h:178`).
- Максимум при непрерывных быстрых взмахах: **1 / 0.35 с ≈ 2.86 попадания/с ≈ 71 DPS**.
  Мишень 300 HP умирает за 12 попаданий (комментарий `Config/DefaultGame.ini:260`).
- На выпаде урон форсируется (`bDamageForced`, `SaoWeaponActor.cpp:445`) на время dash
  (`Source/sao_VR/Skills/SaoSwordLungeAbility.cpp:81`, снятие — `:131`), кулдаун остаётся тем же.
- Принудительный урон **не проверяет `IsHeld()`** в `Tick`: выпавшее/телепортированное оружие
  в течение окна 0.2 с может наносить урон (`SaoWeaponActor.cpp:156-165`).

### 1.4 События

- Своих делегатов у урона нет. Потребители видят только `UHealthComponent`:
  `OnDamaged` (`Source/sao_VR/Health/HealthComponent.h:79`, `HealthComponent.cpp:71`),
  `OnHealthChanged` (`HealthComponent.h:76`, `HealthComponent.cpp:70`), `OnDeath`
  (`HealthComponent.h:85`, `HealthComponent.cpp:75`).
- `OnTakeAnyDamage` на мече **не срабатывает** — это отличие от мобов.

### 1.5 Другие источники урона (для полноты)

| Источник | Путь | Строки |
|---|---|---|
| Моб бьёт игрока | `UGameplayStatics::ApplyDamage` → `AVRPlayerPawn::TakeDamage` → `HealthComponent` | `SaoMobCharacter.cpp:176`, `VRPlayerPawn.cpp:694-703` |
| Консоль `SaoHostility.Hit` | `UGameplayStatics::ApplyDamage` | `Source/sao_VR/Hostility/SaoHostilityWorldSubsystem.cpp:448` |
| Консоль `SaoTarget.Hit` | `ASaoTargetDummy::ApplyTestDamage` → прямой `ApplyDamage` | `SaoTargetDummy.cpp:114`, `:564-571` |
| Консоль `SaoHpDamage` | прямой `ApplyDamage` | `VRPlayerPawn.cpp:718-728` |
| Меч | прямой `ApplyDamage` | `SaoWeaponActor.cpp:709` |

Мобы/консоль идут штатным путём (через `TakeDamage`), меч и тест-урон — мимо. Единой точки нет.

---

## 2. `ASaoWeaponActor` — устройство меча

Файлы: `Source/sao_VR/Skills/SaoWeaponActor.h` (293 стр.), `.cpp` (712 стр.).

### 2.1 Компоненты

| Компонент | Тип | Строки | Настройка |
|---|---|---|---|
| `WeaponMesh` | `UStaticMeshComponent`, **корень актора** | `SaoWeaponActor.cpp:52-57` | `NoCollision`, overlap off, `Movable`; корень — из-за симуляции физики |
| `BladeHitBox` | `UBoxComponent`, ребёнок меша | `SaoWeaponActor.cpp:60-68` | `QueryOnly`, `ECC_WorldDynamic`, все каналы `Ignore`, только `ECC_Pawn` → `Overlap`, `GenerateOverlapEvents(true)`, скрыт |
| `Trail` | `USaoBladeTrailComponent : UProceduralMeshComponent` | `SaoWeaponActor.cpp:71-72`; `SaoBladeTrailComponent.h:22-23` | цепляется к мешу, геометрию строит по концам лезвия |
| `IgnitionDynamic` | `UMaterialInstanceDynamic` | `SaoWeaponActor.cpp:321-350` | MID на слот `IgnitionMaterialSlot` (по умолчанию 1, `SaoWeaponActor.h:143`); для текущего меча `IgnitionSlot=-1` (`Config/DefaultGame.ini:106`) — MID не создаётся |
| `USaoSkillComponent` | владелец | `Source/sao_VR/Skills/SaoSkillComponent.h:64` | спавн меча `SaoSkillComponent.cpp:348-351` |

### 2.2 Геометрия лезвия и форма хитбокса

- Пятка/кончик: либо явные точки `BladeBaseLocal`/`BladeTipLocal` (`SaoWeaponActor.h:152-162`),
  либо авто по самой длинной оси bounding box меша (`SaoWeaponActor.cpp:186-211`).
  Для текущего меча точки заданы из ini (`Config/DefaultGame.ini:93-101`), `bUseExplicitBladePoints=true`
  ставится в `SaoSkillComponent.cpp:402-405`.
- Длина: `BladeLength = Dist(Base, Tip)` — **в локальных единицах меша**, не в см
  (`SaoWeaponActor.cpp:216`). При `MeshScale=100` это ~1.012 → ~101 см в мире.
  Комментарий в шапке «Длина лезвия в мире, см» (`SaoWeaponActor.h:102-103`) **неверен**: в
  `SaoSkillComponent.cpp:451` длину умножают на `MeshScale` ещё раз.
- Коробка: центр — середина лезвия, поворот — `MakeFromX(Direction)` (локальная +X вдоль клинка),
  экстенты `(BladeLength/2, HitboxHalfWidth * HitboxWidthScale, HitboxHalfThickness)` —
  `SaoWeaponActor.cpp:228-244`.
- Единицы: коробка живёт в локальных единицах меша, поэтому ini-значения в см делят на масштаб:
  `Weapon->HitboxHalfWidth = HitboxWidthCm / MeshScale` (`SaoSkillComponent.cpp:407-416`).
  Дефолты кода: полуширина 4 см, полутолщина 3 см (`SaoSkillComponent.cpp:410-411`; ключей
  `HitboxHalfWidthCm`/`HitboxHalfThicknessCm` в `Config/DefaultGame.ini` **нет** — работает дефолт).
  Итог в мире: **101 × 8 × 6 см** (на выпаде ширина ×2 → 16 см, `Config/DefaultGame.ini:226`).
- В `SaoWeaponActor.cpp:242-244` `bUpdateOverlaps=true` — при смене формы оверлапы пересчитываются.

### 2.3 Тик, свип, скорость

- `Tick` (`SaoWeaponActor.cpp:116-175`) каждый кадр: скорость кончика → окно удара → опрос оверлапов →
  шлейф/свечение/дрожь. **Отдельного свипа между кадрами нет** — только текущий оверлап коробки.
- `GetTipSpeed()` — см/с по фактическому трансформу меша (`SaoWeaponActor.h:99-100`).
- `GetSamplingTransform()` — мировой трансформ **без визуальной дрожи** заряда, пересобирается из
  `MeshBaseRelative * Parent` (`SaoWeaponActor.cpp:247-261`). Используется **только сенсором слотов**
  (`SaoWeaponActor.cpp:285-300` → `SaoMotionSlotComponent.cpp:84-92`), для урона **не** применяется.
  Именно поэтому дрожь и телепорты попадают в скорость удара.
- Игнишн: `RefreshIgnitionMaterial` (321-350), `SetIgnition` (352-367), `SetIgnitionColor` (368-382),
  `FadeIgnitionOut` (383-388). Дрожь: `SetChargeShake`/`UpdateChargeShake` (389-433),
  амплитуда 1.1 см / 17 Гц (`Config/DefaultGame.ini:218-219`).
- Ширина на выпаде: `SetHitboxWidthScale` (434), `GetCurrentHitboxHalfWidth` (440).
- Порог: `SetDamageThresholds(float)` (657-660) — `FMath::Max(x, 1.0f)`.

### 2.4 Хват

- `TryGrabWith` (540-590), `ReleaseGrab` (591-612), `PlaceAtRest` (619-646),
  `GetGripPointWorld` (613), `MakeActorTransformForFrame` (485-502), `GetGripAlignmentQuat` (463-484).
- **`PrevTip`/`bHasPrevTip` при телепорте не сбрасываются** (поля `SaoWeaponActor.h:286-288`,
  используются в `SaoWeaponActor.cpp:122-128`): после `PlaceAtRest`/`TryGrabWith` первый кадр даёт
  огромную ложную скорость и открывает окно урона.

---

## 3. `UHealthComponent` — API урона/смерти/событий

Файлы: `Source/sao_VR/Health/HealthComponent.h` (242 стр. в .cpp).

| Элемент | Строка | Замечание |
|---|---|---|
| `FSaoHealthChanged(NewHealth, MaxHealth, Delta)` | `.h:13` | динамический мультикаст |
| `FSaoDamaged(DamageAmount, DamageCauser, InstigatorController)` | `.h:16` | срабатывает только на реальный урон |
| `FSaoHealed(HealAmount, NewHealth)` | `.h:19` | |
| `FSaoDeath(Killer, KillerController)` | `.h:22` | на клиенте Killer может быть nullptr |
| `MaxHealth` (по умолч. 100) | `.h:56-57` | `EditAnywhere` |
| `CurrentHealth` | `.h:60-61` | `ReplicatedUsing=OnRep_CurrentHealth` |
| `bIsDead` | `.h:64` | `ReplicatedUsing=OnRep_IsDead` |
| `bStartAtFullHealth` | `.h:68-69` | |
| `bInvulnerable` | `.h:72-73` | гейт в `ApplyDamage` |
| `OnHealthChanged` / `OnDamaged` / `OnHealed` / `OnDeath` | `.h:75-85` | `BlueprintAssignable` |
| `ApplyDamage(Amount, Causer, Instigator)` | `.h:95-96` | `BlueprintCallable, BlueprintAuthorityOnly`; возвращает снятое HP |
| `Heal` | `.h:99-100` | |
| `SetHealth` / `SetMaxHealth` / `Revive` / `ResetHealth` | `.h:102-116` | реализации `HealthComponent.cpp:106,135,174,190` |
| `GetHealth` / `GetMaxHealth` / `GetHealthPercent` | `.h:118-126` | `GetHealthPercent` — `HealthComponent.cpp:195` |

Реализация `ApplyDamage` (`HealthComponent.cpp:55-82`): гейт `!HasAuthority() || bIsDead || bInvulnerable ||
Amount<=0` (57-60); кламп к текущему HP (62-67); `BroadcastHealthChanged` + `OnDamaged` (70-71);
при 0 HP — `EnterDeath` (73-75, `:231`). Тика нет (`HealthComponent.cpp:14`), репликация заложена
(`:17, :46-53`), но сети в проекте нет.

Важно: `ApplyDamage` **не несёт** тип урона, зону, `FHitResult` — только число и «кто/чем».
`OnDamaged` слушает реакция мишени (`SaoTargetDummy.cpp:442 → 512-527`); HP-пояс подписан на
`OnHealthChanged` (`SaoHealthBeltComponent.cpp:196-207`).

---

## 4. Цели: из чего состоят и есть ли зоны

### 4.1 `ASaoTargetDummy : ASaoHostilityCharacter`

- Наследование и состав: `Source/sao_VR/Targets/SaoTargetDummy.h:32`; `HealthBelt` — `:47`.
- Капсула: `InitCapsuleSize(30.0f, 100.0f)` — радиус 30, полувысота 100 (рост 200 см)
  — `SaoTargetDummy.cpp:271`.
- `HitPivot` (ось качания от удара) на полу, `-100` от центра капсулы — `.cpp:290-292`.
- Видимые части (все `NoCollision`, `SetGenerateOverlapEvents(false)`):
  - торс, цилиндр 44 см × 80 см, z=140: `.cpp:294-303`;
  - ноги/стойка 16 см × 100 см: `.cpp:305-320`;
  - перекладина 160 см: `.cpp:321-333`;
  - голова 34 см: `.cpp:334-346`;
  - щит 70 см: `.cpp:347-359`;
  - «груша» `SM_PearDummy` (3 LOD), масштаб 1.14, поворот −68°, `NoCollision`: `.cpp:365-376`.
- **Коллизия только у капсулы** (`ACharacter`), зон/костей/сокетов нет.
- HP: 300 из ini (`SaoTargetDummy.cpp:448-459`; `Config/DefaultGame.ini:261`), автореспавн 3 с
  (`.cpp:286-287`; `:106-139` в `SaoHostilityCharacter.cpp`).
- Реакция на удар — затухающее качание по `OnDamaged`, амплитуда зависит от `Damage/MaxHealth`
  (`.cpp:512-527`).
- Тестовый урон: `ApplyTestDamage` (`.h:90`, `.cpp:564-571`) — прямой `ApplyDamage`.
- Консоль (`SaoTarget.*`): `Spawn / Hit / Status / Reset / SelfTest` — `.cpp:239-262`.

### 4.2 `USaoHealthBeltComponent`

- База намеренно `UProceduralMeshComponent` — смена базы ломает загрузку сохранённой карты
  (`SaoHealthBeltComponent.h:26-31`, объявление `:49`). **Не менять.**
- API: `BindHealthComponent` (`.h:66`), `SetHealthFraction` (`.h:70`), `GetHealthFraction` (`.h:71-74`),
  `GetBeltRadiusCm` (`.h:78`), `GetMeshRadiusCm` (`.h:82`), `GetTierColor` (`.h:90`),
  `ComputeBeltYawDegrees` (`.h:98`), `GetTierColorForFraction` (`.h:101`).
- Слушает `OnHealthChanged`, сама геометрию на урон не перестраивает (`SaoHealthBeltComponent.cpp:196-207`).
- Радиус 50 см, дуга 1/3, высота 10 см, порог 50/20 % — `Config/DefaultGame.ini:265-268`.

### 4.3 `ASaoHostilityCharacter` / `ASaoMobCharacter`

- База — `ACharacter`, капсула 34/88 (`SaoHostilityCharacter.cpp:23`), скелетный меш скрыт и без
  коллизии (`:40-45`), тело — цилиндр `NoCollision` (`:47-53`), HP 100 (`:61-62`).
- `TakeDamage` → `Super` + `HealthComponent->ApplyDamage` (`:85-95`) — вот здесь штатный путь работает.
- Смерть: скрыть, выключить коллизию капсулы, остановить движение, таймер респавна (`:106-121`);
  `Respawn` (`:123-139`).
- Моб: `ASaoMobCharacter : ASaoHostilityCharacter` (`SaoMobCharacter.h:20`); агресс 2500 см,
  дистанция удара 190 см, скорость 240 см/с, урон 8, интервал 1.6 с (`SaoMobCharacter.h:32-48`);
  удар — `UGameplayStatics::ApplyDamage` (`SaoMobCharacter.cpp:166-177`).

### 4.4 Как определить зону попадания сейчас

**Никак.** Точки попадания не вычисляются: `HandleBladeBeginOverlap` игнорирует `SweepResult`
(`SaoWeaponActor.cpp:662-664` — параметры `OtherComp`, `SweepResult` не используются), а опрос в `Tick`
даёт только актор. Даже высоту удара по капсуле сейчас никто не считает.

---

## 5. `AVRPlayerPawn` — оружие, руки, слоты, тест-команды

Файл: `Source/sao_VR/VRPlayerPawn.cpp` (2306 стр.), `.h` (532 стр.).

### 5.1 Как пешка знает про оружие/руки/слоты

| Что | Строка |
|---|---|
| Капсула 34/88 (как у человека) | `.cpp:136` |
| `VROrigin`, `VRCamera`, `LeftController`, `RightController` | `.h:183-194` |
| `HealthComponent` | `.cpp:184`; геттер `.h:95-96` |
| `SkillComponent` + `MotionSlots` создаются в конструкторе | `.cpp:171-172` |
| `SkillComponent->Initialize(ASC, LeftController, RightController, VROrigin, VRCamera, MotionSlots)` | `.cpp:399` |
| Захват: grip ≥ 0.6 → `TryGrab(Hand)` | `.cpp:2027-2029` |
| Отпускание: `ReleaseGrab(Hand)` | `.cpp:2045-2047` |
| `TakeDamage` → `Super` → `HealthComponent` | `.cpp:694-703` |

`USaoSkillComponent` — владелец меча: `GetWeapon` (`SaoSkillComponent.h:64`), `GetMotionSlots`
(`:66`), `GetSettings` (`:62`); спавн меча `SaoSkillComponent.cpp:348-351`; применение настроек
`ApplySettingsToWeapon` (`:663-680`); `PlaceWeaponAtRest` (`:580`).

### 5.2 Exec-команды (все на пешке, `UFUNCTION(Exec)`)

| Команда | Строка `.h` |
|---|---|
| `SaoSkillsStatus`, `SaoSkillsReload`, `SaoSkillsSelfTest` | 55-62 |
| `SaoMenuToggle`, `SaoMenuOpen`, `SaoMenuClose`, `SaoMenuTouch`, `SaoMenuDistance` | 75-91 |
| `SaoHpSet`, `SaoHpDamage`, `SaoHpHeal` | 105-112 |
| `SaoHudShow`, `SaoHudFloat`, `SaoHudStatus` | 115-124 |
| `SaoHandsPose`, `SaoHandsPoseLeft`, `SaoHandsPoseRight`, `SaoHandsCurl`, `SaoHandsStatus`, `SaoHandsSelfTest` | 127-155 |
| `SaoMenuSwipeTest`, `SaoMenuStatus`, `SaoMenuCloseDistance`, `SaoMenuDistanceTest` | 162-175 |

Плюс глобальные консольные команды:
- `SaoTarget.Spawn|Hit|Status|Reset|SelfTest` — `SaoTargetDummy.cpp:239-262`;
- `SaoHostility.*` — `SaoHostilityWorldSubsystem.cpp:635+`;
- `SaoSkillsSelfTest` — это **Exec на пешке**, не `FAutoConsoleCommand` (`VRPlayerPawn.h:61-62`,
  реализация `VRPlayerPawn.cpp:443-445`).

---

## 6. `Source/sao_VR/Combat/`

**Каталога нет.** Фактический список подкаталогов модуля: `Health`, `Hostility`, `HUD`, `Menu`, `Perf`,
`Skills`, `Targets`. Папка `Combat/` — чистое место под новую систему, конфликтов с существующим кодом нет.

---

## 7. Скорость клинка: где считается, единицы, пороги

Единицы UE — сантиметры и секунды, поэтому **все скорости в проекте в см/с**.

| Величина | Где считается | Формула/окно | Порог | Настройка |
|---|---|---|---|---|
| Скорость кончика (урон) | `SaoWeaponActor.cpp:120-128` | `Dist(Tip, PrevTip)/dt` по фактическому мешу | `SwingTipSpeed = 260` | `Config/DefaultGame.ini:209` → `SaoSkillTypes.h:143` → `SaoWeaponActor.cpp:657-660` |
| Скорость оружия (слоты) | `SaoMotionSlotComponent.cpp:145-169` | дельта якоря **относительно игрока**, `Lerp` с окном 0.05 с | `FastExitSpeed = 200` | `Config/DefaultGame.ini:201, 207`; `SaoSkillTypes.h:139`; гейт `SaoSkillChargeAbility.cpp:148` |
| Скорость кончика (шлейф) | `SaoBladeTrailComponent.cpp:80-94` | та же дельта кончика, свои сэмплы | `TrailMinTipSpeed = 250` | `Config/DefaultGame.ini:233`; перекрывает дефолт 200 (`SaoBladeTrailComponent.h:46`) через `SaoSkillComponent.cpp:673-679` |
| Скорость выпада | root motion | 6000 см/с, 500 см | — | `Config/DefaultGame.ini:223-224` |
| Скорость ходьбы (контекст) | `SaoHostilityCharacter.cpp:36` | 200 | — | — |

Почему две скорости не совпадают: сенсор слотов специально берёт **стабильный** трансформ без дрожи
(`SaoWeaponActor.cpp:247-261`), а урон и шлейф — фактический, с дрожью. На полном заряде дрожь
±1.1 см при 17 Гц даёт до ~117 см/с паразитной скорости на кадре — это существенно ниже порога 260,
но при низком FPS выбросы складываются.

---

## 8. Дыры и риски текущей реализации (что чинить при переписывании)

1. **Обход штатного урона.** Меч вызывает `UHealthComponent::ApplyDamage` напрямую
   (`SaoWeaponActor.cpp:709`): нет `OnTakeAnyDamage`, нет `FHitResult`/`FDamageEvent`, нельзя отличить
   зону/направление, нельзя навесить модификаторы. Мобы, наоборот, идут через `ApplyDamage`.
2. **Нет точки попадания.** Оверлап даёт только актор; даже высоту удара по капсуле никто не считает
   (`SaoWeaponActor.cpp:662-664`).
3. **Нет зон.** У мишени коллизия — только капсула, части `NoCollision`
   (`SaoTargetDummy.cpp:300,313,326,338,352,374`); скелетного меша нет
   (`SaoHostilityCharacter.cpp:40-45`). Голова/шея/предплечья геометрически недоступны.
4. **Урон не зависит от скорости** — только бинарный гейт 260 см/с, дальше всегда 25.
5. **Туннелирование.** Между кадрами свипа нет: при быстром взмахе коробка может «перепрыгнуть» цель,
   а цель, вошедшая в коробку в открытом окне, получает урон без реального прохода клинка
   (комментарий `SaoWeaponActor.cpp:153-155`).
6. **Кулдаун 0.35 с режет честные повторные удары** быстрее 0.35 с, при этом дедуп по времени, а не по
   взмаху; `TMap` времени попаданий не чистится (рост на убитых/удалённых акторах).
7. **Ложные взмахи:** `PrevTip` не сбрасывается при `PlaceAtRest`/`TryGrabWith`/`ReleaseGrab`
   (`SaoWeaponActor.cpp:122-128, 540-646`), дрожь заряда входит в скорость удара.
8. **Урон от выпавшего меча:** `Tick` не проверяет `IsHeld()` (`SaoWeaponActor.cpp:153-165`).
9. **Урон всем подряд:** нет проверки враждебности/команды — любой `Pawn` с `UHealthComponent`
   получает 25, включая потенциального союзника/игрока (сейчас соло, латентно).
10. **Ошибка документации:** `GetBladeLength()` описан как «в мире, см» (`SaoWeaponActor.h:102-103`),
    а возвращает локальные единицы (`SaoWeaponActor.cpp:216`); в `SaoSkillComponent.cpp:451` его
    повторно умножают на `MeshScale`.

---

## 9. Предлагаемый минимальный API (не ломая текущее)

Принцип: **новый каталог `Source/sao_VR/Combat/`**, старые классы получают только тонкие адаптеры.
`HealthComponent` не меняется. Состав сохранённых акторов не меняется (новый компонент создаётся в
рантайме, а не в CDO) — иначе риск «Serial size mismatch», как с поясом
(`SaoHealthBeltComponent.h:26-31`). Новых зависимостей модуля не нужно: хватает `Engine`/`GameplayStatics`.

### 9.1 `Source/sao_VR/Combat/SaoCombatTypes.h` (только данные, без логики)

```cpp
UENUM() enum class ESaoHitZone : uint8 { None, Head, Neck, Torso, LeftForearm, RightForearm, Legs };

USTRUCT() struct FSaoBladeSample          // снимок взмаха на кадр
{ FVector Tip, Base, TipVelocityCmS, PlaneNormal; float SpeedCmS; uint32 SwingId; double Time; };

USTRUCT() struct FSaoHitContext           // что посчитали в момент попадания
{ FVector HitLocation; FName HitBone; ESaoHitZone Zone; float ZoneMultiplier;
  float Coverage01; float SpeedCmS; uint32 SwingId; };

USTRUCT() struct FSaoCombatSettings       // секция [SaoVR.Combat]
{ float MinSwingSpeedCmS=260, FullSpeedCmS=900, MinSpeedMultiplier=0.6f, MaxSpeedMultiplier=1.4f;
  float HeadMultiplier=2.0f, NeckMultiplier=1.5f, TorsoMultiplier=1.0f,
        ForearmMultiplier=0.8f, LegsMultiplier=0.7f; bool bUseSkeletonBones=true; };
```

### 9.2 `USaoHitZoneComponent : UActorComponent` (`Combat/SaoHitZoneComponent.h/.cpp`)

- Зоны — список локальных примитивов: `{ ESaoHitZone Zone; FVector LocalCenter; FVector LocalExtent; float Multiplier; }`.
- `ESaoHitZone ResolveZone(const FVector& WorldPoint, FName BoneName = NAME_None) const;`
- `bool bUseSkeletonBones`: если у владельца есть `USkeletalMeshComponent` с мешем, зона берётся по
  имени кости (`head`, `neck_01`, `spine_03`, `lowerarm_l/r`, `thigh_l/r`), иначе — по локальным боксам.
- `void ConfigureHumanoidFromCapsule(float CapsuleHalfHeightCm);` — дефолтные зоны для текущих
  капсул (мишень 200 см: ноги 0-90, торс 90-160, шея 160-170, голова 170-200; руки — два бокса по бокам).
- Создаётся в `ASaoHostilityCharacter::PostInitializeComponents` через `NewObject` + `RegisterComponent`
  (не через `CreateDefaultSubobject`) — сохранённые акторы карты не затрагиваются.
- `ASaoTargetDummy` передаёт поправку под «грушу»: высота меша 1.14 × 175 см, поворот −68°
  (`SaoTargetDummy.cpp:371-373`) — калибровать зоны по bounding box меша, а не по капсуле.

### 9.3 `USaoCombatSubsystem : UWorldSubsystem` (`Combat/SaoCombatSubsystem.h/.cpp`)

Единая точка урона от оружия:

```cpp
float ApplyBladeHit(ASaoWeaponActor* Weapon, AActor* Victim, const FSaoHitContext& In);
// 1) дедуп по (SwingId, Victim) — один взмах = одно попадание (вместо таймера 0.35 с);
// 2) Damage = Weapon->DamagePerHit * SpeedMul(SpeedCmS) * ZoneMul * CoverageMul;
// 3) UGameplayStatics::ApplyDamage(Victim, Damage, Instigator, Weapon, UDamageType::StaticClass())
//    и, если TakeDamage вернул 0, а UHealthComponent есть — fallback на Health->ApplyDamage
//    (сохраняет поведение для нехарактерных акторов);
// 4) OnBladeHit.Broadcast(...) для VFX/звука/хаптики;
// 5) LoadSettings() из [SaoVR.Combat]; exec SaoCombat.Status|Reload|SelfTest.
```

`SpeedMul` — линейная кривая 0.6 (на 260 см/с) → 1.4 (на 900 см/с); `CoverageMul` пока 1.0
(поле есть, но в первой итерации не влияет), чтобы не менять баланс сразу.

### 9.4 Правки в существующих файлах (минимальные, аддитивные)

| Файл | Что | Строки-ориентиры |
|---|---|---|
| `SaoWeaponActor.h/.cpp` | поля `FVector PrevBaseWorld; uint32 SwingId;` + геттер `GetBladeSample(FSaoBladeSample&)`; `SwingId++` при пересечении порога вверх; сброс `PrevTip/PrevBase` в `PlaceAtRest`/`TryGrabWith`/`ReleaseGrab` | `:120-136`, `:540-646` |
| `SaoWeaponActor.cpp` | `ApplyBladeHit` (сигнатуру не менять) — считает `HitLocation` как ближайшую точку на отрезке `Base→Tip` к капсуле цели, спрашивает `USaoHitZoneComponent::ResolveZone`, зовёт подсистему | `:674-712` |
| `SaoWeaponActor.cpp` | скорость для урона брать через `GetSamplingTransform()` (стабильный трансформ), дрожь оставить визуалу | `:247-261` |
| `SaoWeaponActor.cpp` | в `Tick` — ранний выход при `!IsHeld()` | `:153-165` |
| `SaoHostilityCharacter.cpp` | создать `USaoHitZoneComponent` в `PostInitializeComponents` | новый метод |
| `SaoTargetDummy.cpp` | калибровка зон под `PearMesh` (bbox/поворот) | `:365-376`, `:448-459` |
| `Config/DefaultGame.ini` | новая секция `[SaoVR.Combat]` после `:272` (пороги скорости/множители зон), ключи `[SaoVR.Skills]` не трогать | — |
| `SaoSkillComponent.cpp` | опционально: `Settings.BladeDamage` остаётся базой, множители — в подсистеме | `:670-671` |

`UHealthComponent`, `USaoHealthBeltComponent`, `AVRPlayerPawn::TakeDamage` и `ASaoMobCharacter`
**не меняются**: их путь уже штатный.

### 9.5 Порядок внедрения (безопасный)

1. `SaoCombatTypes.h` + `USaoHitZoneComponent` (данные и зоны) — ничего не вызывает, поведение не меняется.
2. `USaoCombatSubsystem` с `bEnabled=false` (ini) и логом «что было бы» — проверка на мишени.
3. Включение: `ASaoWeaponActor::ApplyBladeHit` → подсистема; сравнить урон/смерть/реакцию мишени и моба.
4. Только после этого — кривая скорости и множители зон.

---

## 10. Что проверено и что нет

**Проверено (чтение кода/конфига):** все пути урона, устройство меча, `HealthComponent`, состав целей,
исполняемые команды, все пороги скорости, отсутствие `Combat/`, отсутствие автотестов.

**Не проверено:** рантайм (редактор/PIE/шлем не запускались — задача read-only), фактические размеры
хитбокса в мире (посчитаны арифметикой из ini: 101 × 8 × 6 см), поведение `bInvulnerable` на мишени,
влияние `MeshScale` на `GetBladeLength` в живом логе.

**Риски переписывания:**
- переход на `UGameplayStatics::ApplyDamage` включает `OnTakeAnyDamage` и модификаторы — потребители,
  которые сейчас на него не рассчитывают, могут среагировать дважды (проверить всех подписчиков
  событий `UHealthComponent`: пояс `SaoHealthBeltComponent.cpp:196-207` (OnHealthChanged) и
  реакция мишени `SaoTargetDummy.cpp:442` (OnDamaged));
- зоны по капсуле приблизительны для видимой «груши» (175 см × 1.14, поворот −68°) — нужна калибровка;
- множители зон меняют баланс (сейчас 12 ударов до смерти мишени, `Config/DefaultGame.ini:260`);
- нельзя менять базовый класс `USaoHealthBeltComponent` и состав компонентов сохранённых акторов;
- при добавлении `UCLASS`-файлов — полная сборка при закрытом редакторе (Live Coding ронял редактор
  на новых `UCLASS`, см. `AGENTS.md` §8).
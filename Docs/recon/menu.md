# Recon: меню, хаптика, коллизия панели, меч в руке

Дата: 2026-11-18 · Режим: только чтение (код не менялся, сборка/редактор/git не трогались)
Проект: `C:\projects\games\sao_VR` (UE 5.8.4, PCVR Quest Link, C++)

Все ссылки — `путь:строка` внутри `C:\projects\games\sao_VR\`.
Проверено: чтение исходников + существующие playtest-скрипты. **В шлеме не проверялось**, рантайм-замеров в этой сессии нет.

---

## 1. Как открывается меню

### 1.1 Коротко

Меню открывается **свайпом указательного пальца сверху вниз** любой рукой (обе считаются независимо).
Жест ловит `USaoMenuHandGestureComponent`, пешка получает делегат и вызывает `OpenMenuAt` — панель встаёт
в точку, где начался свайп. Лазера/луча нет, закрытие — только «отошёл на 0.5 м».
**Проверки «рука пустая» нет нигде.**

### 1.2 Путь вызова (полная цепочка)

| Шаг | Место |
|---|---|
| Компонент жеста создаётся | `Source/sao_VR/VRPlayerPawn.cpp:179` (`CreateDefaultSubobject<USaoMenuHandGestureComponent>`) |
| Источник кончика: кость `index_03_l` / `index_03_r` на видимой `UPoseableMeshComponent` | `Source/sao_VR/VRPlayerPawn.cpp:364-367` (после `AttachTemplateHands()`, `:355`) |
| Подписка пешки на свайп | `Source/sao_VR/VRPlayerPawn.cpp:341-344` (`MenuGesture->OnSwipeDown.AddUObject(this, &AVRPlayerPawn::HandleMenuSwipe)`) |
| Делегат объявлен с рукой | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.h:16` (`FOnSaoMenuSwipeDown, EControllerHand, FVector`) |
| Ввод «поза свайпа»: `IA_MenuGrip` (грип ≥ 0.6) **на обе руки** | `Source/sao_VR/VRPlayerPawn.cpp:798-802` (порог `:800`, клавиши `:801-802`) |
| `IA_MenuTrigger` (триггер ≥ 0.25, обе руки) — жест запрещён | `Source/sao_VR/VRPlayerPawn.cpp:804-808` |
| Флаги позы (один на обе руки) | `Source/sao_VR/VRPlayerPawn.h:439-440` (`bMenuGripHeld`, `bMenuTriggerHeld`) |
| Обработчики Started/Completed грипа/триггера | `Source/sao_VR/VRPlayerPawn.cpp:1232-1254` |
| `UpdateMenuSwipePose` → `MenuGesture->SetSwipePoseActive(bMenuGripHeld && !bMenuTriggerHeld)` | `Source/sao_VR/VRPlayerPawn.cpp:1256-1266` |
| Взвод/сброс состояния рук | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.cpp:31-51` |
| Тик компонента: **цикл по двум рукам независимо** | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.cpp:200-236` (комментарий о независимости `:223-224`) |
| Порог свайпа: ≥ 18 см вниз, ≤ 0.60 с, боковой снос ≤ 12 см | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.h:98`, `:103`, `:107` |
| Сэмпл кончика | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.cpp:68-107` |
| Детектор | `Source/sao_VR/Menu/SaoMenuHandGestureComponent.cpp:150` |
| Пешка: `HandleMenuSwipe(Hand, SwipeStart)` → `OpenMenuAt(SwipeStart, Trigger)` | `Source/sao_VR/VRPlayerPawn.cpp:1306-1321` (вызов `:1320`) |
| `AVRPlayerPawn::OpenMenuAt` → `Menu->OpenMenuAt(...)` | `Source/sao_VR/VRPlayerPawn.cpp:1323-1333` (вызов `:1327`) |
| `ASaoVRMenuActor::OpenMenuAt` (ставит панель в точку свайпа) | `Source/sao_VR/Menu/SaoVRMenuActor.cpp:85-108` |
| `ApplyOpen` (поворот к глазам, сброс янтаря, звук открытия) | `Source/sao_VR/Menu/SaoVRMenuActor.cpp:139-180` |
| Отладочный путь `SaoMenuOpen` (115 см вперёд, −5 см) | `Source/sao_VR/VRPlayerPawn.cpp:1402-1405` → `SaoVRMenuActor.cpp:76-83` |

### 1.3 Какая рука участвует и как определяется сторона

- Сторона задаётся **двумя независимыми состояниями** `Hands[2]` (`SaoMenuHandGestureComponent.h:134`),
  индекс — `HandIndex(EControllerHand)` / обратно `HandFromIndex` (`:110`, `:115`).
- Тик обходит обе руки (`SaoMenuHandGestureComponent.cpp:225-235`) и для каждой вызывает
  `DetectSwipeOnSample(Hands[Index], Hand, ...)`; рука, чей жест сработал, уходит в делегат.
- Комментарий прямо фиксирует: «раньше побеждала правая — левый жест игнорировался» (`:223-224`),
  т.е. **левая рука валидна**.
- Точка старта свайпа — кончик пальца той руки, которая свайпнула (`SampleHandWorld`,
  `SaoMenuHandGestureComponent.cpp:86`), поэтому панель появляется перед этой рукой.

### 1.4 Есть ли проверка «рука пустая»

**Нет.** Ни в детекторе, ни в `HandleMenuSwipe` (`VRPlayerPawn.cpp:1306-1321`), ни в
`AVRPlayerPawn::OpenMenuAt` (`:1323-1333`), ни в `ASaoVRMenuActor::OpenMenuAt`
(`SaoVRMenuActor.cpp:85-108`) нет обращений к оружию. Единственное упоминание оружия в пешке —
`SkillComponent->ReleaseGrab(Hand)` в обработчике грипа (`VRPlayerPawn.cpp:2047`).

Следствие: меч в руке меню не блокирует (см. §4).

---

## 2. Вибрация / хаптика: все вызовы

### 2.1 Инвентарь вызовов в `Source`

| # | Место | Что делает |
|---|---|---|
| 1 | `Source/sao_VR/Menu/SaoVRMenuActor.cpp:347` | `PC->PlayHapticEffect(HapticEffect, HapticHand, 1.0f, false)` — **нажатие кнопки меню** |
| 2 | `Source/sao_VR/Menu/SaoVRMenuActor.cpp:339-348` | `PlayPressHaptic()` — обёртка; эффект `HapticEffect` создан в `:313-337` (`BuildHapticEffect`, буфер амплитуд) |
| 3 | `Source/sao_VR/Menu/SaoVRMenuActor.h:119-127` | амплитуда 0.25 / 0.04 с / **`HapticHand = EControllerHand::Right`** |
| 4 | `Source/sao_VR/Skills/SaoSkillComponent.cpp:729-745` | `USaoSkillComponent::PlayHaptic(Hand, Scale)` → `PC->PlayHapticEffect(HapticEffect, Hand, ...)` (`:743`) |
| 5 | `Source/sao_VR/Skills/SaoSkillAbilityBase.cpp:85-90` | `USaoSkillAbilityBase::PlayHaptic(Scale)` → `Skills->PlayHaptic(HapticHand, Scale)` |
| 6 | `Source/sao_VR/Skills/SaoSkillAbilityBase.h:30-32` | `HapticHand = EControllerHand::Right` (UPROPERTY, **нигде не переприсваивается**) |
| 7 | `Source/sao_VR/Skills/SaoSkillChargeAbility.cpp:98-102` | пульс заряда (период 0.25 с, сила 0.15→0.85) |
| 8 | `Source/sao_VR/Skills/SaoSkillChargeAbility.cpp:121`, `:139` | «скилл готов» (ReadyPulse) |
| 9 | `Source/sao_VR/Skills/SaoSwordLungeAbility.cpp` | **хаптики нет** |

Плагин-перехватчик (`Plugins/PlaytestRig/Source/PlaytestRigHaptics/Private/PlaytestRigHapticsModule.cpp`):
`FPlaytestRigHapticDevice : IInputDevice, IHapticDevice` — `SetHapticFeedbackValues` `:101-124`,
`SetChannelValues` `:79-92`, `SetChannelValue` `:58-77`; сторона определяется по `Hand`/каналам
`LEFT_*/RIGHT_*` и пишется в лог `PlaytestRig: haptic side=left|right amplitude=...`
(`Plugins/PlaytestRig/Source/PlaytestRig/Private/PlaytestRig.cpp:290-302`), сводка — `Playtest.Haptics`
(`Plugins/PlaytestRig/Source/PlaytestRig/Private/PlaytestRigModule.cpp:150-157`).

### 2.2 Почему при нажатии левой рукой вибрирует ПРАВЫЙ контроллер

Цепочка (точные строки):

1. Пешка отдаёт кончики **как голые координаты**: `MenuActor->SetFingertips(MenuFingertipsBuffer)`
   — `Source/sao_VR/VRPlayerPawn.cpp:1165`; буфер объявлен `TArray<FVector>` —
   `Source/sao_VR/VRPlayerPawn.h:484`.
   Заполняется в порядке «сначала правая, потом левая, **только если кончик получен**»
   (`VRPlayerPawn.cpp:1153-1164`), т.е. при поднятой одной левой руке её кончик получает индекс 0 —
   восстановить руку по индексу нельзя.
2. Приёмник тоже теряет руку: `void ASaoVRMenuActor::SetFingertips(const TArray<FVector>& InTips)` —
   `Source/sao_VR/Menu/SaoVRMenuActor.cpp:199-202`, поле `TArray<FVector> Fingertips` —
   `Source/sao_VR/Menu/SaoVRMenuActor.h:176`.
3. Определение нажатия перебирает кончики без руки: `UpdatePoke` — `SaoVRMenuActor.cpp:350-417`,
   `for (const FVector& Tip : Fingertips)` — `:367` и `:394`, `:407`.
4. Нажатие фиксируется без руки: `SetPressedIndex(int32 NewIndex)` — `SaoVRMenuActor.cpp:276-294`,
   внутри `PlayPressHaptic();` — **`:290`**.
5. `PlayPressHaptic` берёт **жёстко заданную** руку: `SaoVRMenuActor.cpp:339-348`, строка **`:347`**
   `PC->PlayHapticEffect(HapticEffect, HapticHand, 1.0f, false);`, где
   `HapticHand = EControllerHand::Right` — `SaoVRMenuActor.h:127`.

**Итог:** вибрирует всегда правая рука, потому что `HapticHand` — константа по умолчанию (Right),
а информация о том, чей палец нажал, в меню вообще не доезжает. Это не «сбитая сторона», а
**отсутствие стороны** в API меню.

Дополнительно: при *открытии* меню вибрации нет вовсе — `ApplyOpen` играет только звук
(`SaoVRMenuActor.cpp:177`). Отладочное нажатие `SaoMenuTouch` идёт тем же путём
(`SaoVRMenuActor.cpp:456-470` → `:463`), поэтому тоже всегда правое (для отладки это нормально).

Проверка текущим тестом не ловится: `Tools/playtest/examples/haptics_check.py:35-36` проверяет лишь
факт вибрации и не сверяет `side` (и жмёт через `SaoMenuTouch`, т.е. заведомо правый путь).

---

## 3. Коллизия меню (твёрдость панели)

### 3.1 Как считается упор

`float ASaoVRMenuActor::GetPanelWallPushCm(const FVector& PointWorld)` — `Source/sao_VR/Menu/SaoVRMenuActor.cpp:221-250`:

- меню закрыто/закрывается → 0 (`:223-226`);
- точка переводится в локаль канвы: `Panel.InverseTransformPosition(PointWorld)` (`:230`);
  локальные единицы — «пиксели канвы» (1 px = `WidgetScale` см = 0.06 см, `SaoVRMenuActor.h:136`);
- область рельса: `HalfW = ButtonSize*0.5 + 20 = 80 px` (4.8 см), `HalfH = 2*ButtonPitch + ButtonSize*0.5 + 20 = 380 px` (22.8 см) — `:233-234`;
  вне области → 0 (`:237-241`);
- стена: `WallPx = PanelWallCm / Scale` = `0.4 / 0.06` ≈ **6.67 px** (`:244`);
- если `Local.X >= WallPx` → 0 (`:245-248`), иначе `return (WallPx - Local.X) * Scale` (`:249`).

Смещение кисти: `AVRPlayerPawn::ClampHandsToMenuPanel` — `Source/sao_VR/VRPlayerPawn.cpp:1715-1776`:
кисть сначала возвращается в базовую посадку (`SetRelativeLocation(BaseRel)` `:1738`), затем меряется
кость `index_03_l` / `index_03_r` (`:1752-1753`), push ограничен 20 см (`:1757`), мёртвая зона 0.05 см
(`:1758-1761`), смещение — вдоль `MenuActor->GetActorForwardVector() * PushCm` (`:1765-1770`).

Порядок в кадре: `UpdateHandGripPose` (`:1145`) → **`ClampHandsToMenuPanel()` (`:1149`)** →
кончики отдаются в меню уже с учётом упора (`:1151-1166`). То есть нажатие «видит» упор.

**Насколько панель от кисти:** `PanelWallCm = 0.4f см` — `Source/sao_VR/Menu/SaoVRMenuActor.h:79`.
Стена — виртуальная, на 0.4 см **в сторону игрока** от плоскости виджета (игрок на +X локали,
`CanvasToLocal` возвращает X=0 для плоскости панели — `SaoVRMenuActor.cpp:204-212`).
Собственной коллизии у виджета нет: `WidgetComponent->SetCollisionEnabled(NoCollision)` — `SaoVRMenuActor.cpp:35`.

Пороги нажатия: `PressDistanceCm = 1.2` (`SaoVRMenuActor.h:109`), `ReleaseDistanceCm = 2.2` (`:113`),
рабочий радиус `RadiusCm = ButtonSize*0.5*WidgetScale*RadiusFactor` = 120·0.5·0.06·0.85 = **3.06 см**
(`SaoVRMenuActor.cpp:359`), проверки `:370-379`, нажатие только при `PlaneDist <= PressDistanceCm`
(`:403-416`), отпускание — по `ReleaseDistanceCm` (`:390-402`).

### 3.2 Почему палец проходит сквозь меню

1. **Клампится origin кости, а не поверхность пальца.** Упор считается по позиции `index_03_*`
   (`VRPlayerPawn.cpp:1752-1753`) — это кость дистальной фаланги, её начало у ногтя. Видимая
   геометрия пальца (подушечка + ноготь + радиус кожи) торчит за эту точку ещё на ~0.7–1.5 см.
2. **Стена 0.4 см меньше любого пальца.** Даже если бы `index_03` была самой макушкой пальца,
   при радиусе подушечки ~0.7–1.0 см её поверхность всё равно уходит в панель на 0.3–0.6 см.
   Кнопка нарисована плоским кружком на плоскости виджета, поэтому «утопленный» палец читается как
   «палец прошёл сквозь меню».
3. Область упора — только прямоугольник рельса; вне него (например, при заходе пальцем сбоку
   по X) упора нет вообще (`SaoVRMenuActor.cpp:237-241`).

### 3.3 Что нужно, чтобы палец не проходил (сдвинуть коллизию ближе к игроку)

Сдвигать сам актор/виджет нельзя — виджет и есть видимая панель (`SetRelativeScale3D` на корне,
`SaoVRMenuActor.cpp:50`; плоскость локального X=0). Ближе к игроку двигается **виртуальная стена**,
т.е. растёт `PanelWallCm`:

1. замерить расстояние от origin `index_03_*` до торца пальца (ожидаемо 1.0–1.6 см) — это и есть
   минимум для `PanelWallCm`;
2. **обязательно поднять пороги нажатия**, иначе кнопки перестанут нажиматься: кончики, которые
   видит меню, — уже отодвинутые (`VRPlayerPawn.cpp:1151-1166`), `PlaneDist` будет равен стене, а
   нажатие требует `<= PressDistanceCm` (`SaoVRMenuActor.cpp:410`). Сейчас 0.4 < 1.2 — запас 0.8 см;
   при стене 1.4–1.6 см нажатие обязано стать ~2.0, отпускание ~3.0;
3. при желании добавить радиус пальца в сам расчёт (`GetPanelWallPushCm` → `PushCm + FingerRadiusCm`),
   а стену оставить на плоскости: тогда число живёт в одном месте и порог нажатия не зависит от геометрии.

---

## 4. Меч в руке

### 4.1 Спавн и крепление

| Что | Где |
|---|---|
| Спавн оружия | `USaoSkillComponent::SpawnWeapon` — `Source/sao_VR/Skills/SaoSkillComponent.cpp:337-…`, `SpawnActor` `:351` |
| К руке при спавне **не цепляется** | комментарий `SaoSkillComponent.cpp:358-359` |
| Меш/масштаб/геометрия клинка из ini | `SaoSkillComponent.cpp:362-380` |
| Стартовая поза: у **правой** руки либо на столе (`SpawnRestTable`) | `PlaceWeaponAtRest` — `SaoSkillComponent.cpp:580-612` (`:587-594`, `:596-608`) |
| Взять: `TryGrab(Hand)` → `Weapon->TryGrabWith(HandComponent, Hand)` | `SaoSkillComponent.cpp:620-650` (вызов `:643`) |
| Отпустить: `ReleaseGrab(Hand)` (только если рука совпадает) | `SaoSkillComponent.cpp:652-660` |
| Крепление к контроллеру | `ASaoWeaponActor::TryGrabWith` — `Source/sao_VR/Skills/SaoWeaponActor.cpp:540-…`, `bHeld = true` `:551` |
| Отпускание | `ASaoWeaponActor::ReleaseGrab` — `SaoWeaponActor.cpp:591-…` |
| Состояние | `IsHeld()` — `Source/sao_VR/Skills/SaoWeaponActor.h:83`; **`GetHeldHand()`** — `:85` |
| Ввод: грип ≥ 0.6 → попытка взять | `Source/sao_VR/VRPlayerPawn.cpp:2018-2031` (`:2027-2030`) |
| Ввод: грип отпущен → отпустить меч | `VRPlayerPawn.cpp:2033-2049` (`:2045-2048`) |
| Рука для хвата — любая | `USaoSkillComponent::GetHandController` — `SaoSkillComponent.cpp:615-618`; `TryGrab` без ограничения по руке `:620-643` |

Доступ к оружию снаружи: `USaoSkillComponent::GetWeapon()` публичный —
`Source/sao_VR/Skills/SaoSkillComponent.h:64`; компонент на пешке —
`Source/sao_VR/VRPlayerPawn.h:203` (публичный `VisibleAnywhere`).

> Устаревшие комментарии: `VRPlayerPawn.h:201` («оружие в правой руке») и
> `SaoSkillAbilityBase.h:30` («оружие сидит на правом контроллере») — код давно разрешает обе руки.

### 4.2 Можно ли открыть меню с мечом в руке сейчас

**Да, и это не только «не запрещено», а получается само:**

- блокировки нет (§1.4);
- с мечом в руке грип удерживается постоянно, значит `IA_MenuGrip` активен → `bMenuGripHeld = true`
  (`VRPlayerPawn.cpp:1232-1236`) → поза свайпа взведена (`:1256-1266`) — жест готов без
  дополнительного нажатия грипа;
- любое опускание руки на ≥18 см за ≤0.6 с (`SaoMenuHandGestureComponent.h:98`, `:103`) откроет меню,
  в том числе обычный замах мечом вниз.

### 4.3 Где проверять «в руке меч»

Готовая точка — `AVRPlayerPawn::HandleMenuSwipe(EControllerHand Hand, FVector SwipeStart)` —
`Source/sao_VR/VRPlayerPawn.cpp:1306`. Рука уже известна, остаётся условие:

```
SkillComponent && SkillComponent->GetWeapon()
  && SkillComponent->GetWeapon()->IsHeld()
  && SkillComponent->GetWeapon()->GetHeldHand() == Hand
```

(типы: `USaoSkillComponent::GetWeapon()` — `SaoSkillComponent.h:64`,
`IsHeld()` — `SaoWeaponActor.h:83`, `GetHeldHand()` — `SaoWeaponActor.h:85`.)

Альтернатива — в `AVRPlayerPawn::OpenMenuAt` (`:1323`), но туда руку придётся передавать параметром:
сейчас сигнатура `OpenMenuAt(const FVector&, const FString&)` (`VRPlayerPawn.h:70`).
Проверять в `ASaoVRMenuActor` **не надо**: актор не знает про оружие и не должен (он живёт в `Menu/`,
оружие — в `Skills/`).

---

## 5. Хаптика заряда/использования скилла и выбор руки

- **Система есть.** `USaoSkillChargeAbility` копит заряд и раз в `ChargeHapticPeriod` (0.25 с,
  `Config/DefaultGame.ini:211`) шлёт пульс: `SaoSkillChargeAbility.cpp:98-102`, сила линейно
  0.15→0.85 (`Config/DefaultGame.ini:212-213`, дефолты `SaoSkillTypes.h:147-153`); отдельные пульсы
  «готово» — `SaoSkillChargeAbility.cpp:121` и `:139`.
- **Рука выбирается никак.** `USaoSkillAbilityBase::HapticHand = EControllerHand::Right`
  (`Source/sao_VR/Skills/SaoSkillAbilityBase.h:30-32`) — UPROPERTY со значением по умолчанию,
  которое нигде не переприсваивается (поиск по `HapticHand` даёт только объявление и использование).
  `USaoSkillAbilityBase::PlayHaptic` (`SaoSkillAbilityBase.cpp:85-90`) передаёт именно его в
  `USaoSkillComponent::PlayHaptic(Hand, Scale)` (`SaoSkillComponent.cpp:729-745`, вызов `:743`).
- Итог: если игрок взял меч **левой** рукой, заряд всё равно вибрирует в правый контроллер —
  ровно та же болезнь, что у меню, но с другой стороны причины (константа вместо «где оружие»).
- `SaoSwordLungeAbility` хаптики не шлёт (ни заряда, ни выпа).
- Эффект берётся из ini: `HapticEffect=/Game/XRFramework/Haptics/PistolFireHapticEffect...`
  (`Config/DefaultGame.ini:239`), инициализация — `SaoSkillComponent.cpp:331-335`.

---

## 6. Exec-команды и самотесты для меню и рук

Все — `UFUNCTION(Exec)` на пешке `AVRPlayerPawn` (`Source/sao_VR/VRPlayerPawn.h`):

**Меню** (`VRPlayerPawn.h:76-91`, `:163-175`)
| Команда | Строка | Что делает |
|---|---|---|
| `SaoMenuToggle` | `:76` | открыть/закрыть |
| `SaoMenuOpen` | `:79` | открыть перед глазами (115 см, −5 см) |
| `SaoMenuClose` | `:82` | закрыть |
| `SaoMenuTouch <1..5>` | `:86` | отладочное нажатие кнопки (тот же путь + звук + вибрация) |
| `SaoMenuDistance <см>` | `:91` | дистанция открытия |
| `SaoMenuSwipeTest` | `:163` | синтетический свайп 25 см вниз |
| `SaoMenuStatus` | `:167` | visible/closing/дистанция/состояние жеста |
| `SaoMenuCloseDistance <см>` | `:171` | порог закрытия «отошёл» |
| `SaoMenuDistanceTest` | `:175` | тест дистанции |
| `SaoMenuDebugGeo` | `Source/sao_VR/Menu/SaoVRMenuActor.h:140` | вкл/выкл отладочные сферы центров кнопок (на **акторе**, не на пешке — из консоли достаётся только если exec-цепочка доходит до актора; `PlaytestRig` ищет команды по цепочке игрока, `PlaytestRig.cpp:407`) |

**Руки** (`VRPlayerPawn.h:128-155`)
| Команда | Строка |
|---|---|
| `SaoHandsPose <pitch> <yaw> <roll>` | `:128` |
| `SaoHandsPoseLeft <pitch> <yaw> <roll>` | `:132` |
| `SaoHandsPoseRight <pitch> <yaw> <roll>` | `:136` |
| `SaoHandsCurl <grip> <trigger>` | `:144` |
| `SaoHandsStatus` | `:148` |
| `SaoHandsSelfTest` | `:155` |

**Скиллы/оружие** (рядом, для проверки руки с мечом): `SaoSkillsStatus` `:56`, `SaoSkillsReload` `:59`,
`SaoSkillsSelfTest` `:62`.

**PlaytestRig** (второй, «человеческий» канал ввода и перехвата хаптики):
`Playtest.Status`, `Playtest.Haptics`, `Playtest.Head`, `Playtest.Hand L|R`, `Playtest.Axis`,
`Playtest.Key`, `Playtest.Pulse`, `Playtest.Run`, `Playtest.Reset`
(`Plugins/PlaytestRig/Source/PlaytestRig/Private/PlaytestRigModule.cpp:60-190`, сводка хаптики `:150-157`).
Готовые сценарии: `Tools/playtest/examples/menu_swipe.py` (жест правой рукой),
`Tools/playtest/examples/haptics_check.py` (факт вибрации), `Tools/playtest/examples/buttons_all.py`.

**Автотестов нет:** `IMPLEMENT_SIMPLE_AUTOMATION_TEST` / `IMPLEMENT_COMPLEX_AUTOMATION_TEST` /
`BEGIN_DEFINE_SPEC` в `Source/` не найдены; «самотесты» — это exec-команды с суффиксом `SelfTest`.

---

## Что менять

### Баг 1 — вибрирует не та рука (нажатие меню)

Причина: сторона пальца не доезжает до хаптики, `HapticHand` — константа Right
(`SaoVRMenuActor.h:127`), `PlayPressHaptic` вызывается безусловно (`SaoVRMenuActor.cpp:290`, `:347`).

| Файл | Правка |
|---|---|
| `Source/sao_VR/VRPlayerPawn.h:484` | буфер кончиков: `TArray<FVector>` → массив пар/структур `{EControllerHand Hand; FVector Location;}` (например `TArray<FSaoFingertip>` в `SaoMenuTypes.h`) |
| `Source/sao_VR/VRPlayerPawn.cpp:1153-1166` | заполнять с рукой явно для обеих рук (не «только если кончик получен»), руку не терять |
| `Source/sao_VR/Menu/SaoVRMenuActor.h:68`, `:176` | `SetFingertips(const TArray<FSaoFingertip>&)`, поле `Fingertips` того же типа; добавить `EControllerHand PressedHand = EControllerHand::Right` |
| `Source/sao_VR/Menu/SaoVRMenuActor.cpp:199-202` | приём нового типа |
| `Source/sao_VR/Menu/SaoVRMenuActor.cpp:350-417` | циклы `:367`, `:394`, `:407` — идти по `(Hand, Tip)`, запоминать руку лучшего контакта |
| `Source/sao_VR/Menu/SaoVRMenuActor.cpp:276-294` | `SetPressedIndex(int32 NewIndex, EControllerHand Hand)`; сохранять `PressedHand` при нажатии; `:290` → `PlayPressHaptic(PressedHand)` (`INDEX_NONE` — рука не нужна) |
| `Source/sao_VR/Menu/SaoVRMenuActor.cpp:339-348` | `PlayPressHaptic(EControllerHand Hand)` вместо поля; `:347` → `PlayHapticEffect(..., Hand, ...)`; `HapticHand` (`SaoVRMenuActor.h:127`) оставить только как руку для отладочных `DebugTouchButton`/`SaoMenuTouch` (`SaoVRMenuActor.cpp:456-470`) |
| `Tools/playtest/examples/haptics_check.py` | добавить проверку `PlaytestRig: haptic side=left` при нажатии левой рукой (сейчас тест сторону не сверяет, строки 31-41) |

### Баг 2 — меню открывается с мечом в руке

Причина: проверки «рука пустая» нет; при удерживаемом грипе поза свайпа взведена постоянно
(`VRPlayerPawn.cpp:1232-1236`, `:1256-1266`), жест ловит любое опускание руки на 18 см.

| Файл | Правка |
|---|---|
| `Source/sao_VR/VRPlayerPawn.cpp:1306-1321` (`HandleMenuSwipe`) | в начале: если `SkillComponent && SkillComponent->GetWeapon()->IsHeld() && GetHeldHand() == Hand` — залогировать `menu: swipe blocked, sword in <side> hand` и `return` (не открывать). Рука уже приходит параметром |
| *(опционально)* `Source/sao_VR/VRPlayerPawn.cpp:1256-1266` (`UpdateMenuSwipePose`) | не взводить позу для руки с мечом — тогда жест вообще не считается (но `bMenuGripHeld` общий на обе руки, поэтому проще и надёжнее правка в `HandleMenuSwipe`) |
| *(опционально)* `Source/sao_VR/Menu/SaoMenuHandGestureComponent.cpp:225-235` | если нужен «мягкий» вариант — передавать в сэмплирование признак «занята рука», а не блокировать постфактум |
| `Tools/playtest/examples/menu_swipe.py` | добавить кейс: взять меч (грип) и свайпнуть той же рукой → меню **не** открывается (`Menu opened` не появляется) |

### Баг 3 — палец проходит сквозь меню

Причина: стена 0.4 см (`SaoVRMenuActor.h:79`) отсчитывается от origin кости `index_03_*`
(`VRPlayerPawn.cpp:1752-1753`), т.е. не учитывает ни толщину пальца, ни выступ концевой фаланги.

| Файл | Правка |
|---|---|
| `Source/sao_VR/Menu/SaoVRMenuActor.h:79` | `PanelWallCm = 0.4f` → значение из замера (ориентир **1.4–1.6 см**; точное число померить по кости `index_03` в редакторе) |
| `Source/sao_VR/Menu/SaoVRMenuActor.h:109`, `:113` | `PressDistanceCm` 1.2 → **≈ `PanelWallCm + 0.4`** (2.0), `ReleaseDistanceCm` 2.2 → **≈ 3.0**; иначе нажатия исчезнут: кончики, которые видит меню, уже отодвинуты (`VRPlayerPawn.cpp:1151-1166`), а нажатие требует `PlaneDist <= PressDistanceCm` (`SaoVRMenuActor.cpp:410`) |
| *(лучше, чем крутить константы)* `Source/sao_VR/Menu/SaoVRMenuActor.cpp:221-250` | добавить `FingerRadiusCm` (UPROPERTY рядом с `PanelWallCm`) и возвращать `PushCm + FingerRadiusCm` (с ограничением по площади рельса как сейчас); тогда `PanelWallCm` остаётся «плоскость панели», а порог нажатия не зависит от толщины пальца |
| `Source/sao_VR/Menu/SaoVRMenuActor.cpp:233-241` | при желании расширить прямоугольник упора до всего холста (сейчас ±4.8 см по X и ±22.8 см по Y — за его краем пальца упора нет вовсе) |
| проверка | `SaoMenuDebugGeo` (`SaoVRMenuActor.h:140`) + `Playtest.Hand` подвести палец к кнопке и убедиться, что палец стоит на плоскости, а `SaoMenuTouch`/реальное нажатие всё ещё срабатывают |

### Баг 4 — определение руки с мечом для хаптики скилла

Причина: `USaoSkillAbilityBase::HapticHand = Right` (`SaoSkillAbilityBase.h:32`) — константа, хотя
оружие может быть в любой руке (`SaoSkillComponent.cpp:615-618`, `:620-643`).

| Файл | Правка |
|---|---|
| `Source/sao_VR/Skills/SaoSkillAbilityBase.cpp:85-90` | выбирать руку в момент вибрации: `ASaoWeaponActor* W = GetWeapon(); const EControllerHand Hand = (W && W->IsHeld()) ? W->GetHeldHand() : HapticHand;` затем `Skills->PlayHaptic(Hand, Scale)` |
| `Source/sao_VR/Skills/SaoSkillAbilityBase.h:30-32` | поправить комментарий («рука оружия, а не всегда правая») и оставить `HapticHand` как fallback для случая «оружие не в руке» |
| *(опционально)* `Source/sao_VR/Skills/SaoSkillComponent.cpp:729-745` | продублировать защиту на уровне компонента: `if (Hand == None) Hand = Weapon && Weapon->IsHeld() ? Weapon->GetHeldHand() : Right` — тогда мимо способностей тоже не промахнётся |
| проверка | `SaoSkillsSelfTest`; затем playtest: взять меч **левой** рукой, начать замах → `PlaytestRig: haptic side=left`, `Playtest.Haptics` показывает `last_side=left` |

---

## Приложение: риски и что не проверено

- **Не проверено в шлеме** — ни одна из четырёх правок не проверялась рантаймом (только чтение кода).
- Число «насколько палец выступает за `index_03`» — **оценка** (0.7–1.5 см по анатомии кисти);
  точное значение надо снять с меша `SKM_MannyXR_*` в редакторе, оно и задаст `PanelWallCm`.
- Правка `SaoVRMenuActor.h` (новое поле/смена типа `Fingertips`) меняет раскладку класса → по
  опыту проекта это **полная сборка editor-таргета при закрытом редакторе**, не Live Coding
  (AGENTS.md §8: Live Coding на правках заголовков с раскладкой ронял редактор).
- `HapticEffect` меню — `UHapticFeedbackEffect_Buffer`, создаётся в рантайме
  (`SaoVRMenuActor.cpp:313-337`); перехват сторон виден только через PlaytestRig, иначе вызов уходит
  в реальное XR-устройство.
- Закрытие меню при «отошёл» считается от `OpenEyeDistanceCm` (`SaoVRMenuActor.cpp:121-137`);
  смена `PanelWallCm`/порогов на это не влияет.
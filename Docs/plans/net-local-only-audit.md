# Net-аудит: «я единственный игрок» в `sao_VR`

**Задача:** перечислить всё, что предполагает «в мире один игрок / я — локальный игрок», до включения `bReplicates = true` на `AVRPlayerPawn`, и дать проверяемый порядок включения.
**Режим:** read-only. Ни один файл кода, конфига или ассета не изменён (этот документ — единственный артефакт).
**История версий:**
- v1 (2026-12-03 09:22 UTC) — исходный аудит дерева до правок.
- **v2 (09:40 UTC)** — сверено с фактически выкаченными гейтами (`pawn-gate`, `pawn-gate-2`, `net-owning`, damage-chokepoint). Строки перенумерованы по текущему дереву, закрытые пункты помечены, добавлены §5 (порядок включения) и §6 (проверка на двух клиентах).
- **v3 (10:56 UTC)** — после `pawn-gate-3`/`4` (кисти, меню, HUD и ветер ушли в `EnsureLocalViewInitialized`, `VRPlayerPawn.cpp` = 913 строк) и после `rpc-check`. §5 дополнен проверенным ответом про RPC на компоненте и предусловием «сначала серверный спавн оружия». **Номера строк в §1–§2 сдвинулись ещё раз — там ориентируйтесь на имена функций, а не на числа.**

**Дерево:** `c:\projects\games\sao_VR`, UE 5.8.4, `VRPlayerPawn.cpp` = 811 строк на момент сверки.
**Метод:** чтение файлов целиком + грепы по `Source/sao_VR/{Skills,HUD,Combat,Targets,Effects}` (`.cpp/.h`, рекурсивно). Непрочитанное помечено `unverified` и сведено в §8.

## 0. Что уже закрыто (не переделывать)

| было в v1 | сейчас | как закрыто |
|---|---|---|
| купол неба на каждой копии + `Destroy()` чужих `SaoSkyDome*` | **закрыто** | `VRPlayerPawn.cpp:183–193` — `SkyDomeComponent->Init` под `if (IsLocalViewerPawn())` |
| пост-процесс на каждой копии | **закрыто** | там же, `VRPlayerPawn.cpp:189–192` |
| `InitializeSkills()` → `SpawnWeapon` + `SpawnScabbard` + стол | **закрыто** | `VRPlayerPawn.cpp:209–212` → `EnsureSkillsInitialized()`; сам метод идемпотентен (`:241–252`), зовётся ещё из `PossessedBy` (`:304–307`) и `NotifyControllerChanged` (`:320–323`) |
| демо-цикл меню при `!bHasHmd` | **закрыто** | `VRPlayerPawn.cpp:198–201` |
| `EnsureWindEffect` (создание/привязка) | **закрыто частично** | `VRPlayerPawn.cpp:203–207`; но тик и меш компонента остались — см. §2, пункт 7 |
| haptics меню уходили «игроку 0» | **закрыто** | `Menu/SaoVRMenuActor.cpp:366–384`: `SaoNet::GetOwningPlayerController(this)` → если не `IsLocalController()`, то `SaoNet::GetLocalPlayerController` |
| урон без серверной проверки | **закрыто** (сам вызов) | `Combat/SaoDamage.cpp:27, 52, 76` — `HasAuthority()`; 13 мест переведены, см. отчёт verifier |
| резолв «чей это PC» | **закрыто** | `Net/SaoNet.cpp:12–63`; `GetFirstPlayerController` в `Source` больше нет |

Новый предикат: `AVRPlayerPawn::IsLocalViewerPawn()` — `VRPlayerPawn.h:239–241`, реализация `VRPlayerPawn.cpp:109–123` (`IsLocallyControlled()` **или** `GetNetMode() == NM_Standalone`). Правило на будущее: локальный вид гейтится **только** им, второй стиль гейта не вводить.

## 1. Главный вывод по вопросу из брифа

**В v1 — да, `BeginPlay` строил всё локальное на каждой копии. В v2 — уже нет для купола, пост-процесса, скиллов/оружия, демо-меню и создания ветра; осталось четыре создания локальных объектов и один тик.**

`AVRPlayerPawn::BeginPlay` (`VRPlayerPawn.cpp:125–213`), порядок и статус:

| строка | вызов | статус на 09:40 |
|---|---|---|
| 161–164 | `VRInput->Init(this)` | безвредно (только указатель) |
| 165–168 | `HandsComponent->Init(this)` → `AttachTemplateHands()` | **⛔ открыто**: 4 меш-компонента + AnimBP на каждую копию |
| 169–172 | `MenuComponent->Init(this)` | **⛔ открыто**: свайп-детектор тикает и читает локальный трекинг у каждой копии |
| 173–176 | `HudComponent->Init(this)` | ✅ закрыто внутри (`HUD/SaoHealthHudComponent.cpp:139`) |
| 177–180 | `DeathComponent->Init(this)` | **⛔ открыто**: подписка на `OnDeath` + предзагрузка Niagara у каждой копии |
| 183–193 | `SkyDome` + `PostProcess` Init | ✅ под `IsLocalViewerPawn()` |
| 198–201 | `StartFlatPreviewDemo()` | ✅ под `IsLocalViewerPawn()` |
| 203–207 | `EnsureWindEffect()` | ✅ под `IsLocalViewerPawn()` (тик — отдельно, §2.7) |
| 209–212 | `EnsureSkillsInitialized()` | ✅ под `IsLocalViewerPawn()` |

## 2. MUST GATE — 10 открытых мест

> **Статус после `pawn-gate-3` (10:18):** пункты 3 и 5 закрыты — `HandsComponent->Init` и `MenuComponent->Init` переехали в `EnsureLocalViewInitialized()` под `IsLocalViewerPawn()` (`VRPlayerPawn.cpp:262–295`, вызовы `:193`, `:349`, `:366`). Пункт 7 закрыт по тику (см. `Effects/SaoWindEffectComponent.cpp`, `BeginPlay`). Пункт 8 (`SetPlayerInputEnabled`) закрыт ранним выходом. Пункт 9 (static-лог) закрыт — `bWasAirborneLogged` стал полем пешки. Ниже — исходные формулировки v2 с прежними номерами строк; актуальные числа сдвинуты.

1. **`VRPlayerPawn.cpp:38` + `:697–811`** — `PrimaryActorTick.bCanEverTick = true`; `Tick` гоняет всю локальную оркестрацию на всех инстансах: локомоция по yaw камеры (`:711`), `TickMenu` (`:784–787`), `TickHands` (`:790–793`), `UpdateFingertips` (`:796–799`), `TickHud` и `UpdateWindEffect` (хвост после `:800`).
   *Что сделать:* разделить Tick на «локальный вид» (меню/кисти/HUD/ветер) под `IsLocallyControlled()` и «ввод → `AddMovementInput`» — это остаётся на owning-клиенте, движение на сервер везёт `UCharacterMovementComponent` (`ServerMove`), а не пешечный Tick.
2. **`VRPlayerPawn.cpp:60`** — `VRCamera->bLockToHmd = true` в конструкторе, то есть у каждой копии. В v1 помечено как главный непроверенный риск; флаг по-прежнему ставится всем.
   *Что сделать:* включать `bLockToHmd` только локальному павну (в `NotifyControllerChanged`/`PossessedBy`), чужим — поза из снапшота (`Net/SaoVRPoseSnapshot.h`).
3. **`VRPlayerPawn.cpp:165–168`** → `VR/SaoVRHandsComponent.cpp:129–137`, `:416–449` — `AttachTemplateHands()` создаёт 2×`USkeletalMeshComponent` + 2×`UPoseableMeshComponent` на каждый инстанс.
4. **`VR/SaoVRHandsComponent.cpp:498–505`** — видимость кисти = `UMotionControllerComponent::IsTracked()`; у remote-копии контроллеры локально не трекаются ⇒ кисти скрыты всегда (симптом «у чужого игрока нет рук»).
5. **`VRPlayerPawn.cpp:169–172`** → `Menu/SaoMenuHandGestureComponent.cpp:13–14, 68–107` — детектор свайпа тикает у всех и сэмплит локальную кость/`IHandTracker`.
6. **`VRPlayerPawn.cpp:177–180`** → `Combat/SaoPlayerDeathComponent.cpp:31–62` (подписка) и `:126–147` (`SpawnActor<ASaoDeathShards>`) — осколки как презентация должны спавниться только у локального зрителя, а глушение движения/скиллов (`:156–207`) остаётся серверным.
7. **`Effects/SaoWindEffectComponent.cpp:31–33, 205–333`** + `VRPlayerPawn.cpp:606–618` — компонент остался `CreateDefaultSubobject` с `bCanEverTick = true`; `UpdateWindEffect()` в Tick не загейчен, поэтому remote-копии продолжают строить процедурный меш каждый кадр. Гейт создания (`:203–207`) этого не лечит.
8. **`VRPlayerPawn.cpp:672–694`** — `SetPlayerInputEnabled` → `Cast<APlayerController>(GetController())` + `DisableInput/EnableInput`: исходит из «контроллер пешки = мой игрок». На сервере для remote-павна это PC клиента.
9. **`VRPlayerPawn.cpp:755–760`** — `static bool bWasAirborneLogged` с комментарием «Игрок в мире один, поэтому static безопасен»: при двух игроках лог начнёт врать (только диагностика).
10. **`Menu/SaoVRMenuComponent.cpp:204–227`** → `World->SpawnActor<ASaoVRMenuActor>` — спавн мирового актора из локального ввода без проверки авторитета. Должен остаться **клиентским** (`bReplicates=false`), но это надо зафиксировать явно, иначе при `bReplicates=true` на пешке кто-то «оптимизирует» его на сервер.

Отдельно, не гейт, а долг: `Skills/SaoSkillComponent.cpp:944–948` — `GetOwnerPlayerController()` резолвит PC по цепочке владельца вручную и **без** проверки `IsLocalController()` (питает вибрации `:965, :986`). На listen server серверный вызов для remote-павна просто гасится — косметика, не геймплей, но дублирует логику `SaoNet`.

## 3. MUST NOT REPLICATE — 13 пунктов косметики

1. `Combat/SaoHitMarkComponent.cpp:30–66, 108–185` — лента хитмарка; ориентация считается по камере owning-PC (`:118–125`, без PC — `ZeroVector`).
2. `Combat/SaoHitMarkComponent.cpp:50–58` — подгрузка материала при первом ударе.
3. `Combat/SaoBladeHitComponent.cpp:335–344` — вибрация на попадании (`Skills->PlayHaptic`).
4. `Skills/SaoSkillComponent.cpp:950–981` — вибрации заряд/готовность/удар.
5. `Skills/SaoSkillComponent.cpp:1003` — `UGameplayStatics::PlaySound2D`.
6. `Menu/SaoVRMenuActor.cpp:25–39, 49–56` — UMG-панель и её тик.
7. `Menu/SaoVRMenuActor.cpp:82, 187, 314` — звуки меню (`PlaySoundAtLocation`).
8. `Menu/SaoVRMenuActor.cpp:339–384` — haptic нажатия (адресация уже исправлена, реплицировать всё равно нельзя).
9. `Combat/SaoPlayerDeathComponent.cpp:126–147` — осколки смерти игрока.
10. `Combat/SaoMobDeathComponent.cpp:146–149, 232–235` — глитч-актор и осколки смерти моба.
11. `Skills/SaoCrossWaveActor.cpp:79, 150–195` — визуал волны (`bReplicates = false` уже стоит).
12. `Targets/SaoHealthBeltComponent.cpp:158–166, 278–313` — доворот пояса HP к локальной камере.
13. `Menu/SaoMenuAudio.cpp:31–126` — процедурный PCM-звук из WAV на каждой машине.

## 4. MUST BE AUTHORITY — 9 пунктов после chokepoint

Урон **сам по себе** закрыт: `SaoDamage::Apply/ApplyToComponent/HealToComponent` проверяют `HasAuthority()` (`Combat/SaoDamage.cpp:27, 52, 76`). Открыт *выбор* до вызова:

1. `Skills/SaoSkillComponent.cpp:444–458` — `SpawnWeapon()` (`SpawnActor<ASaoWeaponActor>`).
2. `Skills/SaoSkillComponent.cpp:654–668` — `SpawnScabbard()`.
3. `Skills/SaoSkillComponent.cpp:604–609` — стол под меч (`SpawnActor<AStaticMeshActor>`).
4. `Skills/SaoSkillComponent.cpp:686–721` — `PlaceWeaponAtRest` (позиция/состояние оружия).
5. `Skills/SaoSkillComponent.cpp:728–785` — `TryGrab`/`ReleaseGrab` по локальному грипу.
6. `Skills/SaoSkillComponent.cpp:1153–1161` — `SpawnActorDeferred<ASaoCrossWaveActor>` (внутри — урон).
7. `Skills/SaoCrossWaveActor.cpp:266–356` — свип урона волны + `RecordCrossStrikeHit`.
8. `Combat/SaoBladeHitComponent.cpp:52–144` — детект взмаха и свип клинка (источник попаданий), даже если финальный `Apply` (`:330`) уже под авторитетом.
9. `VRPlayerPawn.cpp:225` — `AbilitySystem->InitAbilityActorInfo(this, this)`: ASC живёт на пешке, а не на `PlayerState` (см. §5, шаг 9).

## 5. Порядок включения `bReplicates`

Один шаг — одно проверяемое изменение. Порядок выбран так, чтобы после каждого шага standalone оставался неотличим (в standalone `IsLocalViewerPawn()` == true, `IsLocallyControlled()` == true).

| # | шаг | файл(ы) | как проверить, что сделано |
|---|---|---|---|
| 1 | Гейт рук: `HandsComponent->Init` под `IsLocalViewerPawn()` | `VRPlayerPawn.cpp:165–168` | в логе строка `VR pawn hands (VR Template): L=… R=… animBP=…` (`VR/SaoVRHandsComponent.cpp:345–348`) появляется **один раз** за сессию на клиента, а не на каждую копию |
| 2 | Гейт меню-жеста: `MenuComponent->Init` под тот же предикат | `VRPlayerPawn.cpp:169–172` | `SaoMenuStatus` у чужого павна: `gesture: … pose=off`; у своего — `pose=off/grip` по грипу |
| 3 | Гейт презентации смерти: спавн осколков только локальному | `Combat/SaoPlayerDeathComponent.cpp:126–147`; вызов `:85–218` | у хоста `effects: player death shards spawned (count=…)` только для своей пешки; у клиента — только для своей |
| 4 | Разделить `Tick`: меню/кисти/HUD/ветер — под `IsLocallyControlled()`; ввод+`AddMovementInput` — оставить owning-клиенту; `UpdateWindEffect()` перенести в локальную часть | `VRPlayerPawn.cpp:697–811` | частота кадров у второго клиента не просела (замер по `stat unit`, название команды — `unverified` §8); движения/поворот в шлеме не изменились — сравнить `locomotion: loc=…` (`:745–747`) с текущим билдом |
| 5 | Ветер: выключить тик компонента у не-локальных | `VRPlayerPawn.cpp:606–618` / `Effects/SaoWindEffectComponent.cpp:31` | у remote-павна `ActiveStreakCount` остаётся 0; лог `effects: wind attached to VRCamera` только у локального |
| 6 | `bLockToHmd` — только локальному; поза чужих — из снапшота | `VRPlayerPawn.cpp:60` + `Net/SaoVRPoseSnapshot.h` | голова чужого аватара двигается за его клиентом, а не за вашим HMD — см. симптом «Голова чужого аватара» в §6 |
| 7 | Remote-аватар: чужим — простой аватар вместо 4 мешей кистей, оружие рисуется из реплики | `VR/SaoVRHandsComponent.cpp:129–137`; `Perf/SaoMPAvatarProxy.*` | у чужого павна в `World Outliner` нет `LeftHandSource/RightHandSource/LeftHandMesh/RightHandMesh`, есть прокси |
| 8 | Владелец оружия: спавн и `IsHeld` — на сервере, трансформ реплицируется. **Предусловие:** оружие должно спавниться сервером — сегодня его спавнит только локальный зритель (`VRPlayerPawn.cpp:216–220`), поэтому на сервере объекта нет и Server RPC некуда маршрутизировать | `Skills/SaoSkillComponent.cpp:444–458, 728–785`; `Skills/SaoWeaponActor.cpp:179` (одна строка `bReplicates = true` — она в замороженной зоне, см. `weapon-authority.md` §4); `Combat/SaoBladeHitComponent.cpp` | взять меч на клиенте: сервер видит `IsHeld = true`, второй клиент видит меч в этой руке; `Net/SaoNet.h:22` (`IsAuthority`) перестаёт быть неиспользуемым |
| 9 | Идентичность: решить `PlayerState` vs пешка. Сейчас ASC и HP на пешке (`VRPlayerPawn.cpp:225`, `HealthComponent`), при респавне пешки опыт/HP умрут вместе с ней | `VRPlayerPawn.*`, `Health/HealthComponent.*` | `SaoHpSet 50`, респавн/`Destroy` пешки → HP и способности на месте (сейчас — нет) |
| 10 | Сетевые настройки актора: `bReplicates = true`, `SetReplicateMovement(true)`, `NetUpdateFrequency ≈ 30–90`, `MinNetUpdateFrequency`, `NetCullDistanceSquared`, `bAlwaysRelevant = false`; поза — отдельным компонентом 25 Гц (как решено в `AGENTS.md §10.6`) | конструктор `VRPlayerPawn.cpp:36–107` + `Net/` | `stat net` [формулировка unverified] показывает ненулевой трафик на павна и нулевой на дальних; частота апдейтов соответствует настройке |
| 11 | Гигиена: убрать `static` из лога (`:760`), `SetPlayerInputEnabled` — по `IsLocallyControlled()` | `VRPlayerPawn.cpp:672–694, 755–760` | два клиента в воздухе одновременно → лог `jump: airborne/landed` по каждому павну, без «перемигивания» |
| 12 | Регресс standalone | всё | `-nohmd` прогон + `Playtest.Status`; набор `PASS` из `AGENTS.md §12` (2026-11-22) не изменился |

**Проверено для шага 8 (RPC на компоненте), источник — `Docs/plans/weapon-authority.md` §9, чтение исходников 5.8.4:**

- `UFUNCTION(Server)` на поддефолтном компоненте реплицируемого актора **работает**: `UActorComponent::GetFunctionCallspace`/`CallRemoteFunction` делегируют владельцу (`Private/Components/ActorComponent.cpp:1249–1275`), и `bReplicates` самого компонента на этом пути не читается.
- `SetIsReplicatedByDefault(true)` для прохождения RPC **не требуется** — он нужен для репликации свойств компонента; оставляем как явную регистрацию.
- Переопределять `ReplicateSubobjects` **не нужно** (`Private/ActorReplication.cpp:600–628`, `Private/DataChannel.cpp:4179–4234` — это про свойства).
- Условия: (1) реплицируется сам актор — у `ASaoWeaponActor` `bReplicates` сейчас не выставлен вообще, без этой строки RPC молча глотается (`RemoteRole == ROLE_None` → `Absorbed`, `Private/Actor.cpp:5652–5660`); (2) компонент — поддефолтный сабобъект из C++-конструктора с тем же именем на обеих сторонах (`Skills/SaoWeaponActor.cpp:210`), компонент, созданный в рантайме через `NewObject`, это условие не выполняет.
- Порядок поэтому такой: **сначала серверный спавн оружия, потом `bReplicates`**, иначе флаг создаёт видимость готовности, пока попадания по-прежнему не доходят.

## 6. Как проверить на двух клиентах (без packaged build)

**Запуск.** В редакторе: тулбар Play → *Number of Clients = 2*, *Net Mode = Play As Listen Server*, отдельное окно на клиента. `[формулировки PIE-меню — unverified, см. §8]`
Альтернатива без PIE: два процесса `UnrealEditor.exe <проект> -game` + `open 127.0.0.1` во втором `[unverified]`. Карта — `/Game/SaoAssets/City/L_TownOfBeginnings` (`Config/DefaultEngine.ini`).
Логи: у каждого процесса свой вывод; без `-abslog=<файл>` строки перемешиваются (это уже ловили, `AGENTS.md §12`, 2026-11-17).

**Проверяемые команды проекта** (все существуют в коде, вызывать в консоли того клиента, чей павн смотрим):

| команда | что показывает | где объявлена |
|---|---|---|
| `SaoHudStatus` | видимость плашки, материал, `parent=…`, отставание от шлема | `VRPlayerPawn.h:194` → `HUD/SaoHealthHudComponent.cpp:377–433` |
| `SaoMenuStatus` | `visible=`, `closing=`, `pose=`, `source=`, кончик пальца обеих рук | `VRPlayerPawn.h:156` → `Menu/SaoVRMenuComponent.cpp:415–432`, `Menu/SaoMenuHandGestureComponent.cpp:289–322` |
| `SaoMenuSwipeTest` | синтетический свайп 25 см: открылось/не открылось | `VRPlayerPawn.h:152` → `Menu/SaoVRMenuComponent.cpp:401–413` |
| `SaoHpSet 100` / `SaoHpDamage 50` | HP и, соответственно, пояс/плашка | `VRPlayerPawn.h:177, 180` |
| `SaoSkillsStatus` | заряд, слоты, оружие, состояние хвата | `VRPlayerPawn.h:103` → `Skills/SaoSkillComponent.cpp:259–268` |
| `SaoHandsStatus` | какие переменные AnimBP кистей видны и их значения | `VRPlayerPawn.h:220` |
| `Playtest.Status` | статус виртуального HMD/контроллеров (PlaytestRig) | `AGENTS.md §12` (2026-11-17) |

**Что смотреть и что считается PASS:**

| симптом | как увидеть | PASS |
|---|---|---|
| Два купола неба | `SaoMenuStatus` не поможет — смотреть `World Outliner` в PIE: акторы `SaoSkyDome*`; либо лог `SkyDome: unlit-купол …` (`Effects/SaoSkyDomeComponent.cpp:73`) | строка один раз на клиента; в мире один купол на зрителя |
| Два меча / меч не тот | `SaoSkillsStatus` у обоих клиентов; лог `Оружие …: меш …` (`Skills/SaoSkillComponent.cpp:532–534`) | у каждого павна один меч; у чужого он в чужой руке, а не в вашей |
| Меню открылось не у того | `SaoMenuStatus` на обоих: `visible=` | видимо только у того, кто свайпнул; у второго `visible=0` |
| Вибрация не в ту руку | физически + лог `Finger press on button N (left/right hand)` (`Menu/SaoVRMenuActor.cpp:316`) | вибрирует та рука, которой нажали; на сервере вибрации нет |
| У чужого игрока нет рук | визуально | руки чужого аватара видны и двигаются за его контроллерами (после шага 7 §5); до него — ожидаемо скрыты |
| Голова чужого аватара едет за вашим HMD | покрутить головой, смотреть на чужого | чужая голова неподвижна (или двигается за своим клиентом) — это и есть проверка шага 6 |
| Плашка HP у чужого игрока | визуально | висит только у своего павна; `SaoHudStatus` у чужого: `visible=0` |
| Урон проходит дважды | `SaoHpSet 100`, затем удар по мобу: лог `BLADE HIT … applied` (`Combat/SaoBladeHitComponent.cpp:351–352`) на каждом клиенте | серверная строка одна; клиент либо молчит, либо показывает 0 applied |

## 7. Что проверено и не является проблемой

- `CreateWidget` в `Source/sao_VR` — **0 совпадений**; `AddToViewport` — 0 вызовов (два совпадения — комментарии `HUD/SaoHealthHudComponent.cpp:23`, `HUD/SaoHealthHudWidget.h:181`). Весь UMG идёт через `UWidgetComponent::InitWidget`, поэтому «виджет создан на сервере» здесь невозможно в принципе.
- `GetFirstPlayerController` — 0 совпадений в `Source` (подтверждено и verifier'ом); `UGameplayStatics::GetPlayerController` — только внутри `Net/SaoNet.cpp:62`.
- `SaoNet::GetLocalPlayerController` (12 совпадений) — осознанный локальный путь для зрительских вещей: пояс HP (`Targets/SaoHealthBeltComponent.cpp:291`), консоли (`Combat/SaoCombatConsole.cpp:60, 207, 232, 536, 556, 573, 594`; `Effects/SaoEffectsConsole.cpp:30`), груша/мишень (`Targets/SaoSparringPear.cpp:80, 1162`; `Targets/SaoTargetDummy.cpp:62`).
- HUD полностью локальный по построению (`HUD/SaoHealthHudComponent.cpp:139, 283`).
- Карта ввода не утечёт: `Menu`/`VR/SaoVRInputComponent.cpp:203–213` выходит по `PC->GetLocalPlayer() == nullptr`.
- `Combat/SaoDamage.cpp` реально проверяет авторитет во всех трёх входах (`:27, 52, 76`), 13 мест переведены без свопов аргументов (отчёт verifier, #22).

## 8. Unverified (не подтверждено чтением)

- Поведение движка при `bLockToHmd = true` у камеры не-locally-controlled пешки: проверено только, что флаг ставится всем (`VRPlayerPawn.cpp:60`). Применяет ли XR-система позу HMD к чужим камерам — в `Engine/Source` не читал.
- Хвост `VRPlayerPawn.cpp` после строки 800 (`TickHud` и `UpdateWindEffect` в конце `Tick`) — файл длиннее лимита пофайлового чтения; сами вызовы подтверждены чтением v1, номера строк после вставок сдвинулись.
- `Skills/SaoSkillComponent.cpp` строки ~800–1203: известны из грепа (`PlayHapticEffectInternal` 950–981, `PlaySound2D` 1003, `SpawnActorDeferred` волны 1153–1161, `GetOwnerPlayerController` 944–948), но тела функций не читал.
- `Skills/SaoWeaponActor.cpp` целиком не читал (не входил в задачу: аудит про то, где локальный ввод порождает мировое состояние).
- `bReplicates` у `ASaoVRMenuActor`, `ASaoWeaponActor`, `ASaoScabbardActor`, `ASaoDeathShards` по их `.h` не подтверждён: явно прочитан только `ASaoCrossWaveActor` (`Skills/SaoCrossWaveActor.cpp:79` — `false`).
- `Menu/SaoMenuWidget.cpp`, `HUD/SaoHealthHudWidget.cpp`, `HUD/SaoHudArt.cpp`, `Menu/SaoMenuArt.cpp` — по грепу без `CreateWidget` и мировых мутаций, целиком не читались.
- **Формулировки редактора и движковые консольные команды** (`Number of Clients`, `Net Mode`, `stat net`, `open 127.0.0.1`) в этой сессии не сверены с исходниками движка: шелл был недоступен (ошибка валидации инструмента на каждом вызове), поэтому проверены только команды проекта (§6) и строки логов из кода. Перед прогоном сверить названия в своём 5.8-редакторе.
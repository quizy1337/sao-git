# Авторитет оружия: что должно быть верно до `bReplicates = true`

**Задача:** спроектировать единственную вещь, которая блокирует включение репликации пешки: кто владеет оружием, кто считает попадание и как это ложится на текущий код.
**Режим:** документация. `Source/` не изменён.
**Дерево:** `c:\projects\games\sao_VR`, UE 5.8.4. Строки сверены 2026-12-03 10:30–10:35 UTC, после сборки 10:26:51 (`VRPlayerPawn.cpp` = 913 строк).
**Связанные документы:** `Docs/plans/net-local-only-audit.md` (§2 MUST GATE, §5 порядок включения), `AGENTS.md §10.6` (план сети).

## 1. Почему это блокер

Три факта, которые вместе дают «попадания видны, урона нет»:

1. **Оружие спавнится только у локального зрителя.** `AVRPlayerPawn::BeginPlay` зовёт `EnsureSkillsInitialized()` строго под `IsLocalViewerPawn()` (`VRPlayerPawn.cpp:216–220`), а внутри — `USaoSkillComponent::Initialize` → `SpawnWeapon()` (`VRPlayerPawn.cpp:223–247`, спавн в `Skills/SaoSkillComponent.cpp:444–458`, ножны `:654–668`). Серверная копия чужой пешки оружия не получает вовсе: у неё не будет ни меча, ни ножен, ни стола.
2. **Урон отклоняется на клиенте.** `SaoDamage::Apply` возвращает 0 при `!Target->HasAuthority()` (`Combat/SaoDamage.cpp:26–32`), `ApplyToComponent` — при `!Owner->HasAuthority()` (`:49–57`). Это правильно и остаётся.
3. **Попадание считается там, где есть оружие, то есть на клиенте.** `USaoBladeHitComponent::TickComponent` (`Combat/SaoBladeHitComponent.cpp:52–144`) делает `OverlapMultiByChannel` и в `FinalizeTarget` зовёт `SaoDamage::Apply` (`:330–331`). На клиенте это вернёт 0, но `OnBladeHit.Broadcast` (`:354`) уже уйдёт: полоса, вибрация (`:335–344`), звук — всё сработает.

Отсюда симптом, который легко принять за «работает»: у атакующего клиента меч машет, полосы рисуются, рука вибрирует, а HP цели не меняется и у второго игрока меча вообще не видно. Плюс оружие сейчас не реплицируется: в конструкторе `ASaoWeaponActor` (`Skills/SaoWeaponActor.cpp:179–226`) нет `bReplicates`, нет `SetOwner`-релевантности, а `USaoBladeHitComponent` — обычный сабобжект актора оружия (`SaoWeaponActor.h:417–419`).

Ещё одна ловушка, которая станет видна сразу после включения: **кисти — не реплицируемые компоненты.** `USaoVRHandsComponent::AttachTemplateHands` создаёт `USkeletalMeshComponent` и `UPoseableMeshComponent` через `NewObject` + `RegisterComponent` (`VR/SaoVRHandsComponent.cpp:416–449`), и делает это только у локального зрителя (`VRPlayerPawn.cpp:271–274`). Значит на сервере у чужой пешки этих компонентов нет, и «прицепить серверный меч к кисти» невозможно. Прицеплять можно только к `LeftController`/`RightController` — это CDO-сабобъекты пешки (`VRPlayerPawn.cpp:64–70`), то есть реплицируются вместе с ней.

## 2. Кто владеет оружием: три варианта

Общая рамка: оружие — не только картинка. На нём висят вес в руке, дрожь заряда, столкновения клинка с миром, шлейф, хитбокс и свип попаданий (`Skills/SaoWeaponActor.h:315–375`, `SaoWeaponActor.cpp:364–421`). Поэтому «просто убрать актор с клиента» нельзя.

### (a) Серверное оружие, реплицируется всем

Сервер спавнит `ASaoWeaponActor` при инициализации скиллов, ставит `bReplicates = true`, `SetOwner(Pawn)`, `bNetUseOwnerRelevancy = true`, `bOnlyRelevantToOwner = false`, `SetReplicateMovement(true)`, и крепит его к `MotionController`, а не к кисти.

**Плюсы**
- Минимальная дельта к текущей архитектуре: «меч = актор с компонентами» остаётся, `USaoSkillComponent::GetWeapon()`, `USaoWeaponActor::IsHeld()`, кэш ладони (`VR/SaoVRHandsComponent.cpp:542–565`), проверка «меч в руке — свайп меню игнорируем» (`Menu/SaoVRMenuComponent.cpp:236–250`) продолжают работать без переделки.
- Второй игрок видит настоящий меч с настоящим шлейфом, а не заглушку.
- Свип и урон естественно переезжают на сервер: сервер владеет и актором, и его `USaoBladeHitComponent`.

**Минусы**
- Трафик: трансформ актора + вложенные компоненты при `NetUpdateFrequency` 30–60. На 8 игроков это заметно, но не смертельно.
- Вес/дрожь/столкновения считаются на сервере по позе руки, которую сервер получает с задержкой ~RTT/2 + 0.12 с интерполяции. Клинок «в руке» на сервере будет отставать от клиентской картинки; именно поэтому попадания должен подтверждать сервер по своим данным, а не по клиентскому трансформу.
- Нужен явный список «что не реплицировать»: шлейф, вибрация, MID свечения, хитмарк — локальные.

### (b) Оружие только на сервере как «логическая рука», клиент рисует визуал из позы

Сервер держит невидимый актор с геометрией лезвия и свипом; клиент рисует меч сам, из позы руки и `IsHeld`.

**Плюсы**
- Дешевле по трафику: гоняем не трансформ актора с компонентами, а уже существующий поток позы (`Net/SaoVRPoseSnapshot.h`, голова + две кисти, 25 Гц) плюс один бит «в руке».
- `ASaoRemoteAvatar` (`Net/SaoRemoteAvatar.cpp`) уже строится по интерполированной позе — визуал меча встраивается туда же.

**Минусы — и они тяжёлые**
- Ломается текущая связка «меч в руке = компонент на пешке». Переписать придётся:
  `Skills/SaoSkillComponent.cpp` (`GetWeapon`, `TryGrab`, `ReleaseGrab`, `TrySheathWeapon`, `PlaceWeaponAtRest`, `SpawnWeapon`, `SpawnScabbard` — `:444–458`, `:654–668`, `:686–721`, `:728–785`), `Skills/SaoScabbardActor.cpp` (весь хват/футляр), `Skills/SaoWeaponActor.cpp` (вес в руке, хитбокс, шлейф), `VR/SaoVRHandsComponent.cpp` (`UpdateSwordGripState`, блокировка сгиба пальцев при мече в руке, `GetHeldWeaponForHand`), `Menu/SaoVRMenuComponent.cpp:236–250`, `Targets/SaoSparringPear.cpp:816–817` (груша сама спавнит меч), `Combat/SaoBladeHitComponent.cpp` (свип переезжает с актора оружия на серверный «логический»), `Skills/SaoSkillSelfTestComponent.cpp` и консоли. Это не «поправить пару строк», это вторая реализация оружия.
- Все визуальные параметры (свечение, шлейф, дрожь) придётся продублировать в клиентском представлении и синхронизировать вручную.
- `IsHeld`/`HeldHand` становятся реплицируемым состоянием, а значит нужен `OnRep` и переходное состояние «взял, но ещё не подтверждено».

### (c) Гибрид: серверное оружие + локальный косметический дубль

Серверное оружие — источник истины для хвата и урона; у владельца остаётся локальный меч с полным весом/дрожью/шлейфом, а у остальных — упрощённая копия.

**Плюсы:** владелец не теряет тактильность и отзывчивость; остальные видят корректную позу.
**Минусы:** два экземпляра оружия и правило, кто из них «настоящий»; рассинхрон позиций нужно гасить, а не терпеть. Это самая дорогая по коду опция, и её имеет смысл делать только если (a) упрётся в задержку.

### Рекомендация

**(a) — серверное реплицируемое оружие, прицепленное к `MotionController`.** Причины: наименьшая дельта, все существующие механики владельца (вес, дрожь, шлейф, вибрация) остаются в одном месте, а второй игрок получает настоящую геометрию. Гибрид (c) держим в уме как оптимизацию после первых замеров; (b) отвергаем на этом шаге: он экономит трафик, но требует второй реализации оружия и трогает все файлы skills, которые сейчас нельзя трогать (§4).

Два обязательных уточнения к (a), без которых оно не заработает:
- Крепление только к `LeftController`/`RightController` (`VRPlayerPawn.cpp:64–70`) — кисти на сервере не существуют (`VR/SaoVRHandsComponent.cpp:416–449` вызывается лишь у локального зрителя, `VRPlayerPawn.cpp:271–274`).
- Релевантность: `bOnlyRelevantToOwner = false` нужен, чтобы меч видели другие; `bNetUseOwnerRelevancy = true` — чтобы он пропадал вместе с владельцем, а не висел в мире.

## 3. Поток удара

Модель — «клиент предлагает, сервер подтверждает». Не «сервер считает всё»: сервер не знает позу клиента точнее, чем в интерполяции 0.12 с (`Net/SaoVRPoseSnapshot.h`), и не может честно найти пересечение клинка с телом.

**Шаг 1 — клиент находит контакт (как сейчас).** `USaoBladeHitComponent::TickComponent` делает `OverlapMultiByChannel` (`Combat/SaoBladeHitComponent.cpp:97–102`), `SampleTarget` копит путь контакта (`:217–241`), `FinalizeTarget` считает покрытие, зону и `USaoDamageModel::EvaluateWithProfile` (`:318–325`). Это остаётся на клиенте: только там есть настоящая поза клинка.

**Шаг 2 — вместо урона уходит предложение.** В `FinalizeTarget` вызов `SaoDamage::Apply` (`:330–331`) заменяется одним вызовом шва (§4). Предложение — маленькая структура, **не** `FHitResult`:

```
FSaoHitProposal {
    uint16 SwingId;                 // номер взмаха, см. шаг 3
    AActor* Target;                 // UPROPERTY-указатель: в RPC едет ссылкой (NetGUID), на приёме проверяем IsValid
    FVector_NetQuantize10 ImpactPoint;  // самая глубокая точка контакта
    FVector_NetQuantize10 SwingDir;     // куда шёл клинок
    float PeakSpeedMps;             // Tracked.PeakSpeedMps
    float CoverageCm;               // MaxCoverageCm
    float HeightFraction;           // на клиенте; сервер пересчитает
    float ClientTimeSeconds;        // для проверки «не старьё»
}
```

Почему так: `FHitResult` тащит компонент, физический материал, нормаль, bone name — всё это серверу не нужно и всё это можно подделать. Точка + направление + время достаточно, чтобы сервер проверил дистанцию и пересчитал зону.

**Шаг 3 — где живёт `SwingId`.** На `USaoBladeHitComponent`, а не на оружии и не в скиллах: компонент уже знает начало взмаха (переход `bSwingActive` false→true, `:88–90`) и уже держит per-target кулдаун (`:167–175`, `:349`). Поле `uint16 SwingSerial`, инкремент на входе в новый взмах. Это единственный файл, который не входит в замороженный skills v2 (§4), поэтому счётчик не придётся переносить дважды.

**Шаг 4 — RPC.** `UFUNCTION(Server, Reliable) void ServerProposeHit(FSaoHitProposal Proposal)` на `USaoBladeHitComponent` (почему на компоненте, а не на оружии — §4 и оговорка в §6). Reliable, потому что потерянное предложение = потерянный урон, а объём мал: одно предложение на цель за взмах, кулдаун уже отсекает повторы. Валидация на сервере, в порядке возрастания цены:
1. `SaoNet::IsAuthority(this)` и `Proposal.Target` валиден (`Net/SaoNet.h:22`).
2. `Proposal.SwingId` не меньше последнего принятого для этого атакующего минус окно, и предложение не старше `MaxHitAgeSeconds` (0.5 с).
3. Расстояние от **серверного** отрезка клинка (`ASaoWeaponActor::GetCombatBladeSpanWorld`, `Skills/SaoWeaponActor.cpp:63–65`, реализация в `SaoWeaponActor.h:62–63`) до `ImpactPoint` не больше `Reach + 20 см`.
4. `HeightFraction` пересчитывается по серверной капсуле цели ровно той же формулой, что на клиенте (`SaoBladeHitComponent.cpp:326–331`), клиентское значение не используется.
5. Парирование и щит — по серверному состоянию: `USaoParrySubsystem::IsImmune` (`:286–294`) и `USaoShieldGuardComponent::BlocksPoint` (`:298–307`). Иначе неуязвимость будет клиентской и её обойдут.

Только после этого — `USaoDamageModel::EvaluateWithProfile` и `SaoDamage::Apply`. Вызов идёт из RPC-обработчика на сервере, не из `TakeDamage`, поэтому рекурсии нет.

**Дедуп — по `(Attacker, SwingId, Target)`.** Живёт на сервере, в том же компоненте: `TSet<TTuple<WeakObjectPtr<AActor>, uint16, WeakObjectPtr<AActor>>>` с таймстампом и TTL 2 с, с жёстким потолком (например 256 записей, вытеснение старейших). Существующие `LastHitTimePerTarget` (`:349`) и `HitActorsThisWave` (`SaoCrossWaveActor.cpp:130, :316`) остаются как клиентский/серверный кулдаун по частоте, но **авторитетным** считается только новый ledger: клиентский кулдаун подделывается одной строкой.

**Шаг 5 — обратная связь.** `OnBladeHit.Broadcast` (`:354`) остаётся клиентским: полоса, вибрация, звук рисуются сразу, не дожидаясь подтверждения. Если сервер отклонил — это косметический «фантомный» порез, который надо принимать осознанно (альтернатива — гасить полосу по ответу и получить задержку в руке, что для VR хуже).

**Волна (`ASaoCrossWaveActor`).** Она наносит урон в `SweepAndApplyWaveDamage` (`Skills/SaoCrossWaveActor.cpp:266–356`), то есть это не косметика. Спавн (`Skills/SaoSkillComponent.cpp:1153–1161`) должен стать серверным, а `bReplicates = false` в конструкторе (`SaoCrossWaveActor.cpp:79`) остаётся — клиентам волну показывает отдельная косметическая копия (или Niagara по Multicast), без урона.

**Легаси-путь.** `ASaoWeaponActor::ApplyBladeHit` (`Skills/SaoWeaponActor.cpp:1931–1974`) — старый контактный урон, по умолчанию выключен (`bUseLegacyContactDamage = false`, `SaoWeaponActor.h:269`). Его либо не трогаем, либо переводим на тот же шов; смешивать два пути нельзя.

## 4. Что переживёт skills v2 и минимальный шов

### Файлы, которые нельзя менять до завершения skills v2

По отчёту verifier (#22) в дереве лежит незакоммиченная переделка скиллов: `Skills/SaoSkillComponent.cpp` (~528 строк диффа), `Skills/SaoSkillTypes.h` (~362), `Skills/SaoWeaponActor.cpp` (~485), `VR/SaoVRHandsComponent.cpp` (~777), удалён `Skills/SaoAbilityTask_WatchSlotSequence.*`. Плюс давно неотслеживаемые `Combat/SaoParrySubsystem.*`, `Combat/SaoSparkBurst.*`, `Targets/SaoShieldGuardComponent.*`, файлы бейк-коммандлетов. Пока это не сведено и не собрано в отдельный коммит, считать замороженными:

- `Skills/SaoSkillComponent.h/.cpp`
- `Skills/SaoSkillTypes.h`
- `Skills/SaoWeaponActor.h/.cpp`
- `Skills/SaoSkillChargeAbility.*`, `SaoSwordLungeAbility.*`, `SaoCrossStrikeAbility.*`
- `Skills/SaoAbilityTask_*`
- `VR/SaoVRHandsComponent.*`
- `Targets/SaoSparringPear.*` (тоже в работе: груша сама спавнит меч, `SaoSparringPear.cpp:816–817`)

Практический вывод: **весь шов должен жить вне `Skills/`.** Если для сетевого урона понадобится правка `SaoSkillComponent.cpp` или `SaoWeaponActor.cpp` — это стоп-сигнал, значит шов выбран неправильно.

### Минимальный шов: `Combat/SaoHitAuthority.*`

Форма копирует уже принятый в проекте приём — `SaoDamage`: свободный неймспейс с одной функцией и никакой иерархии. Три изменения, все в `Combat/`:

1. **Новый `Combat/SaoHitProposal.h`** — `USTRUCT FSaoHitProposal` (см. §3 шаг 2). POD: числа, `FVector_NetQuantize10` и один `UPROPERTY() AActor* Target`; никакой логики.
2. **Новый `Combat/SaoHitAuthority.h/.cpp`** — неймспейс:
   ```
   namespace SaoHitAuthority
   {
       /** true — урон применён синхронно (standalone/сервер). false — предложение отправлено. */
       SAO_VR_API bool Propose(USaoBladeHitComponent* Source, const FSaoHitProposal& Proposal);
       /** Сервер: валидация + модель урона + SaoDamage::Apply. Возвращает нанесённый урон. */
       SAO_VR_API float Confirm(USaoBladeHitComponent* Source, const FSaoHitProposal& Proposal);
   }
   ```
   `Propose` в standalone/на сервере вызывает `Confirm` немедленно — поведение сегодняшнего дня сохраняется бит-в-бит. На клиенте (после появления `bReplicates`) — уходит в RPC.
3. **`Combat/SaoBladeHitComponent.h/.cpp`** — единственный существующий файл, который правится:
   - `SetIsReplicatedByDefault(true)` в конструкторе (компонент — сабобъект оружия, поедет вместе с ним; самого `ASaoWeaponActor` это не касается);
   - поле `uint16 SwingSerial`, инкремент на переходе `bSwingActive` false→true (`SaoBladeHitComponent.cpp:88–90`);
   - `UFUNCTION(Server, Reliable)`-обёртка, которая зовёт `SaoHitAuthority::Confirm`;
   - в `FinalizeTarget` один вызов `SaoDamage::Apply(...)` (`:330–331`) заменяется на `SaoHitAuthority::Propose(this, Proposal)`;
   - `OnBladeHit.Broadcast` (`:354`) остаётся ровно там же и в том же порядке.

Почему это переживёт v2: `Combat/SaoBladeHitComponent.*` не входит в замороженный список, а `Skills/` не трогается вообще. Когда v2 сведётся, способности продолжат звать те же `USaoSkillComponent`-методы, а урон уже будет идти через шов.

Дополнительно, тем же швом и без правок в `Skills/`: `FSaoOnHitConfirmed` (делегат на `USaoBladeHitComponent`) — чтобы позже, если понадобится, косметика реагировала на *подтверждённый* удар, а не на локальный. Сегодня он не нужен и остаётся пустым.

## 5. Критерии приёмки

Каждая проверка — наблюдаемая. «Выглядит правильно» критерием не считается. Все, кроме №8, требуют включённого `bReplicates` **на отдельной ветке**: без репликации половину из них физически не увидеть, поэтому порядок такой — сначала шов (§4) и серверный спавн оружия (§2a), потом ветка с репликацией, потом этот список.

| # | что должно быть верно | как проверить (наблюдаемо) |
|---|---|---|
| 1 | Сервер знает про оружие каждого игрока | на listen server в логе столько строк `Оружие …: меш …` (`Skills/SaoSkillComponent.cpp:532–534`), сколько игроков; у remote-пешки строка тоже есть |
| 2 | Оружие видно всем, а не только владельцу | игрок B видит меч в руке A; после `TryGrab` на A у B меч меняет положение не позже чем через 200 мс |
| 3 | Ввод в руку виден всем | A берёт/отпускает меч грипом: у B `IsHeld` меняется (визуально меч либо в руке, либо лежит), без «меча-призрака» в двух местах |
| 4 | Урон применяется ровно один раз | удар по мобу: **одна** строка `BLADE HIT … applied` (`Combat/SaoBladeHitComponent.cpp:351–352`) на сервере на пару (атакующий, взмах, цель); HP моба падает ровно на это число; на клиенте `applied` = 0 |
| 5 | Повторный контакт не «выедает» HP | держать клинок в теле 2 с: число попаданий не больше, чем позволяет `PerTargetCooldownSeconds` (`SaoBladeHitComponent.cpp:167–175`) |
| 6 | Подделанное предложение отклоняется | предложение с `ImpactPoint` в 10 м от серверного клинка не наносит урон; в логе — отказ валидации, а не «тишина» |
| 7 | Парирование и щит работают на сервере | A парирует B: урон не идёт никому в течение окна (`USaoParrySubsystem::IsImmune`, `SaoBladeHitComponent.cpp:286–294`); удар в щит не проходит (`SaoShieldGuardComponent`, `:298–307`) |
| 8 | Standalone не изменился | `-nohmd` прогон: `SaoSkillsStatus`, `SaoHandsStatus`, `SaoTarget.SelfTest` — те же PASS, что до правки; числа урона те же |
| 9 | Отключение клиента не оставляет меч в мире | убить клиента: его меч исчезает вместе с пешкой (следствие `bNetUseOwnerRelevancy`), в мире не остаётся «ничейного» актора |
| 10 | Стоимость измерена, а не предположена | один замер трафика на пару «игрок + его меч» и один замер кадра на 2 клиентах; числа записать в журнал `AGENTS.md §12` |

Пункты 1–3 проверяются до удара, 4–7 — на манекене (`ASaoTargetDummy`) и на мобе, 8 — обязателен перед любым коммитом, 9–10 — после первого успешного прогона.

## 6. Unverified

- **Репликация RPC на компоненте.** Утверждение «`SetIsReplicatedByDefault(true)` на `USaoBladeHitComponent` достаточно, чтобы `Server`-RPC с компонента работал, когда реплицируется актор оружия» в исходниках движка в этой сессии не проверялось. Если окажется иначе — RPC переезжает на `ASaoWeaponActor`, что означает правку `Skills/SaoWeaponActor.h`, то есть конфликт с заморозкой (§4). Это единственное место, где шов может потребовать трогать skills, и его надо проверить **до** начала работы.
- **`AActor*` в параметре Server-RPC** сериализуется ссылкой (NetGUID) — это стандартное поведение, но конкретную строку в `RepLayout`/`NetSerialization` я в этой сессии не открывал. Безопасный дефолт, если не подтвердится: передавать не актор, а `FVector_NetQuantize10 ImpactPoint` и находить цель на сервере по серверному свипу.
- **Крепление к `MotionController` при `bOnlyRelevantToOwner = false`.** Компоненты `LeftController`/`RightController` — CDO-сабобъекты пешки (`VRPlayerPawn.cpp:64–70`), но воспроизведётся ли `AttachParent` на чужих клиентах корректно (и не отвалится ли меч в мировые координаты), не проверялось.
- **`USaoParrySubsystem`** — по имени и вызовам это подсистема мира (`SaoBladeHitComponent.cpp:158`, `:286`), но её заголовок в этой сессии не читался. Если она клиентская, парирование придётся переносить на сервер отдельной задачей.
- **Точные `NetUpdateFrequency` / `NetCullDistanceSquared`** для оружия: числа в §2 — ориентир, а не замер. Меняются по результату пункта 10 приёмки.
- **Строки `Skills/SaoSkillComponent.cpp:1153–1161`** (спавн волны) известны по грепу и чтению v1; после переделки skills v2 номера сдвинутся, функцию искать по `SpawnActorDeferred<ASaoCrossWaveActor>`.
- **Влияние на кадр** от второго видимого меча со шлейфом не измерялось. `USaoBladeTrailComponent` и `USaoBladeHitComponent` тикают у каждого экземпляра; на 8 игроков это отдельный замер, а не следствие этого документа.
## 9. Проверено: RPC на компоненте

Проверено по исходникам установленной 5.8.4 (`C:\Program Files\Epic Games\UE_5.8\Engine\Source`), движок не запускался: ниже чтение кода, а не рантайм-тест.

**Вердикт: РАБОТАЕТ.** `UFUNCTION(Server, Reliable)` на поддефолтном `USaoBladeHitComponent` доходит до сервера; переносить RPC в `ASaoWeaponActor` не нужно. Два жёстких условия:

1. **Реплицируется сам актор.** `AActor::GetFunctionCallspace` возвращает `FunctionCallspace::Absorbed` при `RemoteRole == ROLE_None` (`Runtime/Engine/Private/Actor.cpp:5652-5660`). У `ASaoWeaponActor` `bReplicates` не выставлен вообще (грепом по `Skills/SaoWeaponActor.h/.cpp` — 0 совпадений), то есть **без этой правки RPC молча глотается** — это и есть тот «тихий no-op». Правка на одну строку живёт в `Skills/SaoWeaponActor.cpp` (конструктор, `:179`), то есть **в замороженной зоне**, и нужна она при любом варианте шва.
2. **Компонент — поддефолтный сабобъект из C++-конструктора с тем же именем на обеих сторонах.** Сейчас так и есть: `CreateDefaultSubobject<USaoBladeHitComponent>(TEXT("BladeHit"))` (`Skills/SaoWeaponActor.cpp:210`). Смысл условия — п.4-5 ниже.

`SetIsReplicatedByDefault(true)` — третий пункт, но **не про RPC**: `ActorComponent.cpp:3390-3401` (вне конструктора — `ensure` + `SetIsReplicated`), `bReplicates` через `GetIsReplicated()` (`Classes/Components/ActorComponent.h:637-639`) влияет только на `GetReplicationCondition()` (`:657`) и `IsSupportedForNetworking()` (`Private/Components/ActorComponent.cpp:2983-2986`). Для прохождения самого RPC по коду он не требуется; нужен для репликации свойств компонента и оставлен как явная регистрация.

Цепочка, которая это доказывает:

1. Стаб RPC → `ProcessEvent`: для `FUNC_Native` — `GetFunctionCallspace`, затем `CallRemoteFunction` (`Runtime/CoreUObject/Private/UObject/ScriptCore.cpp:2086-2092`).
2. У компонента оба делегируют владельцу: `UActorComponent::GetFunctionCallspace` → `MyOwner->GetFunctionCallspace` (`Private/Components/ActorComponent.cpp:1249-1258`), `CallRemoteFunction` → `Driver->ProcessRemoteFunction(MyOwner, Function, …, this)` (`:1261-1275`). **`bReplicates` компонента здесь не читается ни разу** — решает роль актора.
3. `UNetDriver::ProcessRemoteFunction` гейтит только «актор умирает / torn off» (`Private/NetDriver.cpp:8133-8143`); единственная проверка про сабобъект — `ensureMsgf(TestObject->IsSupportedForNetworking() || …)` (`:8152`), то есть `ensure`, а не `return`: отправку не блокирует.
4. `TargetObj = SubObject ? SubObject : Actor` (`:3135`) → `ProcessRemoteFunctionForChannelPrivate` (`:3186`). Здесь **не читаются ни `ReplicateSubobjects`, ни `ReplicatedComponentsInfo`**: `AActor::ReplicateSubobjects` (`Private/ActorReplication.cpp:600-628`) и `UActorChannel::ReplicateRegisteredSubObjects` (`Private/DataChannel.cpp:4179-4234`) — это про репликацию свойств. **Ответ на «нужно ли переопределять `ReplicateSubobjects`»: нет, не нужно.**
5. Заголовок контент-блока адресует компонент: `IsActor = (Obj == Actor)` → 0, затем `Bunch << Obj` (`Private/DataChannel.cpp:4666-4677`), для стабильного имени бит «stably named» (`:4683-4686`). Путь пишется как `Object->GetName()` относительно GUID аутера, то есть **имя компонента относительно актора** (`Private/PackageMapClient.cpp:959-976`, `:2568-2573`).
6. Клиент обязан найти этот компонент внутри актора: `if (Component && !SubObj->IsIn(Actor))` → ошибка (`Private/DataChannel.cpp:4868-4880`); для «stably named» при `SubObj == nullptr` блок просто отбрасывается (`:4910-4924`). Отсюда условие 2: если имя или класс компонента на клиенте не совпадут с серверными, RPC потеряется **без ошибки в игровом логе**.
7. Регистрация в списке — автоматическая, переопределять нечего: `AActor::ResetOwnedComponents` добавляет каждый owned-компонент с `GetIsReplicated()` в `ReplicatedComponents` и зовёт `AddComponentForReplication` (`Private/Actor.cpp:521-539`), тот заполняет `ReplicatedComponentsInfo` (`Private/ActorReplication.cpp:658-709`). На пути первого RPC список достраивается принудительно: `InitReplicatedComponentsList` + `Ch->ReplicateActor()` (`Private/NetDriver.cpp:3282-3290`).
8. Для сравнения — рабочая практика в этом же проекте: `USaoVRPoseComponent` с `(Server, Unreliable)` (`Net/SaoVRPoseComponent.h:73-74`) тоже поддефолтный сабобъект пешки (`VRPlayerPawn.cpp:130`), `SetIsReplicatedByDefault(true)` в его конструкторе (`Net/SaoVRPoseComponent.cpp:64`).

`unverified`:
- end-to-end в PIE не запускался; вывод только по коду движка.
- Компонент, созданный в рантайме (`NewObject` + `RegisterComponent`), условия 2 не выполняет: `UActorComponent::IsNameStableForNetworking` (`Private/Components/ActorComponent.cpp:2969-2981`) требует `bNetAddressable` либо поддефолтности. Для `BladeHit` неактуально, но «не пересоздавать компонент в рантайме» стоит записать как ограничение шва.
- Поведение при `bReplicates = true` на акторе, но `RemoteRole`, ещё не проставленном в момент вызова (актор только что заспавнен через `SpawnActorDeferred` до `FinishSpawning`) — по коду это даст `Absorbed`; проверять по месту спавна, а не надеяться.
## 10. Server RPC, когда объекта на сервере нет

Премиса верна: оружие спавнит только локальный зритель — `InitializeSkills()` вызывается под `IsLocalViewerPawn()` (`VRPlayerPawn.cpp:216`, комментарий «Оружие, ножны и стол спавнит InitializeSkills() — тоже только у локального игрока»), внутри `SpawnWeapon()` (`Skills/SaoSkillComponent.cpp:219` → `:458`, `Owner` = пешка, `:453`). У серверных копий чужих пешек объекта нет.

**Сегодня (`bReplicates` не выставлен), на клиенте.** `AActor::GetFunctionCallspace` доходит до последнего гейта и при `RemoteRole == ROLE_None` возвращает `Absorbed` — с предупреждением `Client is absorbing remote function %ls on actor %ls because RemoteRole is ROLE_None` (`Runtime/Engine/Private/Actor.cpp:5652-5660`, текст на `:5656`, категория `LogNet`). RPC не отправляется вообще, но в логе остаётся строка.

**После `bReplicates = true`.** `AActor::SetReplicates` ставит `RemoteRole = ROLE_SimulatedProxy` (`Private/Actor.cpp:4549`, `:4559`) — в том числе локально заспавненному на клиенте актору. Тогда callspace = `Remote` (`:5665`) → `UActorComponent::CallRemoteFunction` → `ProcessRemoteFunction` (`Private/Components/ActorComponent.cpp:1261-1275`) → на клиенте `bIsServer == false`, `Connection = Actor->GetNetConnection()` (через Owner→PC, `Actor.cpp:1967`), и канал не находится: `Ch = Connection->FindActorChannelRef(Actor)` → null, ветка `if (bIsServer)` не выполняется, срабатывает `if (!Ch) { return; }` (`Private/NetDriver.cpp:3175-3178`). **Тихий return: ни лога, ни ensure, ни ошибки**; пакет не собирается, сервер о вызове не узнает.

Сервер объект не «ищет» и не отклоняет — он не получает ни байта. `UActorChannel::ObjectHasReplicator` в 5.8 есть (`Classes/Engine/ActorChannel.h:432`, `Private/DataChannel.cpp:5531`), но на пути RPC не вызывается (в исходниках только объявление и определение); `No owning connection for actor …` (`NetDriver.cpp:8274`) тоже не срабатывает — до него не доходит, соединение через Owner есть.

**Вердикт: `bReplicates = true` на оружии до серверного спавна — no-op, и хуже no-op: он гасит единственное предупреждение, которое сейчас показывает, что удар никуда не уходит.** Серверный спавн оружия обязан идти первым и быть проверяемым отдельно; «галочка стоит, а удары не проходят» — ровно этот сценарий.

`unverified`: Iris выключен (в `Config/DefaultEngine.ini` нет `net.Iris.*`), разобрана legacy-ветка; при Iris путь иной (`NetDriver.cpp:8184-8210`) и не проверялся.
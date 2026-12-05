# Инвентарь и эффект поглощения предмета

**Статус:** бекенд + Niagara-эффект реализованы в C++, UI подменю пишется отдельно.
**Дата:** 2026-12-05.

## Что сделано

- `USaoInventoryComponent` на `AVRPlayerPawn`: хранение, проверки, события.
- `USaoInventoryItemComponent` на предмете: паспорт (GUID, имя, тип) и флаг «в инвентаре».
- Укладка встроена в отпускание грипа: `USaoSkillComponent::ReleaseGrab` сначала
  проверяет «предмет у открытого меню», и только потом отдаёт его в инвентарь.
- `ASaoInventoryAbsorbEffect`: Niagara-кристаллы рождаются на **реальной поверхности**
  меша предмета (`User.ItemMesh`, Static Mesh DI), держатся ~0.12 с и по спирали
  затягиваются в центр панели меню, уменьшаясь и затухая.
- Ассет: `/Game/SaoAssets/Effects/VFX/NS_SaoInventoryAbsorb`
  (запекается `-run=SaoInventoryVfxBake`, материал `M_SaoDeathShard`).

## API для подменю

```cpp
USaoInventoryComponent* Inv = Pawn->GetInventory();

// Подписка UI (native multicast, C++):
Inv->OnInventoryChanged.AddUObject(this, &UMyMenu::RefreshSlots);
Inv->OnItemStoring.AddLambda([](AActor* Item, ASaoVRMenuActor* Menu, const FVector& Target){ /* доп. VFX */ });

TArray<FSaoInventoryItemRecord> Items = Inv->GetItems(); // копия для отрисовки
int32 Count = Inv->GetItemCount();
int32 Cap   = Inv->GetCapacity();

// Вернуть предмет из инвентаря в мир:
AActor* Restored = nullptr;
const bool bOk = Inv->TryRetrieve(Items[0].ItemId, PlaceTransform, Restored);
```

`FSaoInventoryItemRecord` содержит `ItemId`, `DisplayName`, `ItemType`,
`ActorClass`, `PreviewMesh`, `Meshes` (снимок компонентов/материалов/трансформов),
`bIsWeapon`, `WeaponDamage`. Снимок сериализуем (`SaveGame`), но диск в этой
версии не пишется; живой актор возвращается тем же объектом.

Причины отказа: `ESaoInventoryStoreResult` (`OutsideMenuBounds`, `InventoryFull`,
`AlreadyStored`, `StillHeld`, `MenuUnavailable`, `SnapshotFailed` и т.д.),
последняя — `GetLastStoreResult()`.

## Правила укладки

1. Меню открыто и не закрывается.
2. Точка хвата предмета попадает в прямоугольник панели с запасом
   `MenuBoundsPaddingCm` (8 см) и по глубине `MenuDepthToleranceCm` (35 см).
3. Предмет имеет `USaoInventoryItemComponent` и не лежит уже в инвентаре.
4. Ёмкость не заполнена (по умолчанию 24).

При успехе: снимок → событие `OnItemStoring` (эффект снимает геометрию) →
парковка актора (скрыт, без тика/физики/коллизий) → флаг «в инвентаре» →
`OnInventoryChanged`.

Возврат: раскрытие парковки, установка трансформа, снятие флага, удаление записи.
При уничтожении пешки припаркованные акторы возвращаются в мир в сохранённую позу.

## Эффект

- Один Niagara-компонент на каждый видимый статик-меш предмета.
- Эмиттер **GPU-симуляция** (`GPUComputeSim`): Static Mesh DI сэмплирует меш без
  `Allow CPU Access`, поэтому ассеты оружия не меняются.
- `User.ItemMesh` переопределяется `UNiagaraFunctionLibrary::OverrideSystemUserVariableStaticMesh`.
- `User.AttractorPosition` — локальная точка центра меню, обновляется, пока панель движется.
- `User.Duration` (1.0 с), `User.ParticleCount` (1100), `User.ShardSize` (1.6 см).
- Синий HDR цвет `(0.10, 0.60, 2.50)`, mesh-рендерер `SM_SaoDeathShard`.

## Проверка

```powershell
# пересборка
& 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat' sao_VREditor Win64 Development -Project='C:\projects\games\sao_VR\sao_VR.uproject' -WaitMutex

# бейк ассета (реальный RHI, не -NullRHI)
& 'C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe' 'C:\projects\games\sao_VR\sao_VR.uproject' -run=SaoInventoryVfxBake -Reset -unattended -nosplash

# playtest
cd Tools\playtest
.\run_script.ps1 -Script scenarios\inventory_absorb.py -TimeoutSec 240
```

Консольные команды: `SaoInventoryStatus`, `SaoInventorySelfTest`, `SaoInventoryRetrieve`.

## Ограничения

- Диск/save инвентаря не реализованы: записи живут в памяти сессии.
- Возврат возможен только для живого актора; при внешнем `Destroy` запись со
  снимком остаётся, но восстановление актора не выполняется.
- Укладка сейчас подключена к системе хвата оружия (другого захвата в проекте нет);
  для нового пропа достаточно добавить `USaoInventoryItemComponent` и вызвать
  `TryStoreReleasedActor` из его собственного отпускания.
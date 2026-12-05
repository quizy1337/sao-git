#include "Inventory/SaoInventoryAbsorbEffect.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Menu/SaoVRMenuActor.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "SaoVRLog.h"

namespace SaoInventoryVfx
{
	const TCHAR* const SystemPath = TEXT("/Game/SaoAssets/Effects/VFX/NS_SaoInventoryAbsorb.NS_SaoInventoryAbsorb");
	const FString ItemMeshParam(TEXT("User.ItemMesh"));
	const FName TargetParam(TEXT("User.AttractorPosition"));
	const FName DurationParam(TEXT("User.Duration"));
	const FName CountParam(TEXT("User.ParticleCount"));
	const FName SizeParam(TEXT("User.ShardSize"));

	/** Отладка/съёмка: >0 заменяет секунды эффекта, чтобы успеть поймать кадр. */
	static TAutoConsoleVariable<float> CVarFxDuration(
		TEXT("Sao.Inventory.FxDuration"), 0.0f,
		TEXT("Inventory absorb: override effect duration in seconds (0 = default 1.2)."),
		ECVF_Cheat);

	/** Отладка/съёмка: >0 заменяет размер кристалла в см (0 = ShardSizeCm). */
	static TAutoConsoleVariable<float> CVarFxShardSize(
		TEXT("Sao.Inventory.FxShardSize"), 0.0f,
		TEXT("Inventory absorb: override crystal size in cm (0 = default 2.0)."),
		ECVF_Cheat);
}

ASaoInventoryAbsorbEffect::ASaoInventoryAbsorbEffect()
{
	// Тикает только короткая анимация: постоянного Tick у инвентаря нет.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	SystemAsset = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(SaoInventoryVfx::SystemPath));
}

UNiagaraSystem* ASaoInventoryAbsorbEffect::PreloadSystem()
{
	UNiagaraSystem* System = LoadObject<UNiagaraSystem>(nullptr, SaoInventoryVfx::SystemPath);
#if WITH_EDITOR
	if (IsValid(System) && System->HasOutstandingCompilationRequests(true))
	{
		System->WaitForCompilationComplete(true, false);
	}
#endif
	return System;
}

void ASaoInventoryAbsorbEffect::SpawnForItem(AActor* Item, ASaoVRMenuActor* Menu, const FVector& TargetWorld)
{
	if (!IsValid(Item) || !IsValid(Menu) || !Item->GetWorld())
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ASaoInventoryAbsorbEffect* Effect = Item->GetWorld()->SpawnActor<ASaoInventoryAbsorbEffect>(
		ASaoInventoryAbsorbEffect::StaticClass(), Item->GetActorLocation(), FRotator::ZeroRotator, Params);
	if (IsValid(Effect) && !Effect->InitFromItem(Item, Menu, TargetWorld))
	{
		UE_LOG(LogSaoVR, Warning,
			TEXT("[SaoInventory] absorb: поверхность/система недоступны для %s — предмет всё равно сохранён"),
			*Item->GetName());
		Effect->Destroy();
	}
}

bool ASaoInventoryAbsorbEffect::InitFromItem(AActor* Item, ASaoVRMenuActor* Menu, const FVector& TargetWorld)
{
	UNiagaraSystem* System = SystemAsset.LoadSynchronous();
	if (!IsValid(System) || !IsValid(Root))
	{
		return false;
	}

	TInlineComponentArray<UStaticMeshComponent*> Meshes(Item);
	int32 UsableMeshes = 0;
	for (const UStaticMeshComponent* Mesh : Meshes)
	{
		if (IsValid(Mesh) && Mesh->IsVisible() && IsValid(Mesh->GetStaticMesh()))
		{
			++UsableMeshes;
		}
	}
	if (UsableMeshes == 0)
	{
		return false;
	}

	const int32 CountPerMesh = FMath::Clamp(ParticleBudget / UsableMeshes, 64, 1800);
	const float DurationOverride = SaoInventoryVfx::CVarFxDuration.GetValueOnGameThread();
	const float EffectiveDuration = DurationOverride > 0.0f
		? FMath::Clamp(DurationOverride, 0.25f, 10.0f)
		: DurationSeconds;
	const float SizeOverride = SaoInventoryVfx::CVarFxShardSize.GetValueOnGameThread();
	const float EffectiveSize = SizeOverride > 0.0f
		? FMath::Clamp(SizeOverride, 0.5f, 12.0f)
		: ShardSizeCm;
	const FTransform EffectTransform = GetActorTransform();
	for (const UStaticMeshComponent* MeshComponent : Meshes)
	{
		if (!IsValid(MeshComponent) || !MeshComponent->IsVisible() || !IsValid(MeshComponent->GetStaticMesh()))
		{
			continue;
		}

		UNiagaraComponent* Niagara = NewObject<UNiagaraComponent>(this);
		Niagara->SetMobility(EComponentMobility::Movable);
		// Регистрируем ДО attach: у незарегистрированного компонента attach молча не срабатывает,
		// и частицы рождались бы в мировом нуле вместо поверхности предмета.
		AddInstanceComponent(Niagara);
		Niagara->RegisterComponent();
		Niagara->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
		Niagara->SetRelativeTransform(MeshComponent->GetComponentTransform().GetRelativeTransform(EffectTransform));

		const FVector TargetLocal = Niagara->GetComponentTransform().InverseTransformPosition(TargetWorld);
		Niagara->SetAsset(System);
		Niagara->SetAutoActivate(false);
		Niagara->SetAutoDestroy(false);
		Niagara->SetCastShadow(false);
		Niagara->SetVariableInt(SaoInventoryVfx::CountParam, CountPerMesh);
		Niagara->SetVariableFloat(SaoInventoryVfx::DurationParam, EffectiveDuration);
		Niagara->SetVariableFloat(SaoInventoryVfx::SizeParam, EffectiveSize);
		Niagara->SetVariableVec3(SaoInventoryVfx::TargetParam, TargetLocal);
		// Ключевое: система сэмплирует поверхность именно этого меша, а не bbox.
		UNiagaraFunctionLibrary::OverrideSystemUserVariableStaticMesh(
			Niagara, SaoInventoryVfx::ItemMeshParam, MeshComponent->GetStaticMesh());

		FBox LocalBounds = MeshComponent->GetStaticMesh()->GetBounds().GetBox();
		LocalBounds += TargetLocal;
		Niagara->SetSystemFixedBounds(LocalBounds.ExpandBy(40.0));
		Niagara->OnSystemFinished.AddUniqueDynamic(this, &ASaoInventoryAbsorbEffect::HandleSystemFinished);
#if WITH_EDITORONLY_DATA
		Niagara->bWaitForCompilationOnActivate = true;
#endif
		Niagara->Activate(true);

		Emitters.Add(Niagara);
		SurfaceParticleCount += CountPerMesh;
	}
	if (Emitters.IsEmpty())
	{
		return false;
	}

	TargetMenu = Menu;
	TargetInMenu = Menu->GetActorTransform().InverseTransformPosition(TargetWorld);
	LastTargetWorld = TargetWorld;
	SetActorTickEnabled(true);
	SetLifeSpan(EffectiveDuration + 0.6f);

	UE_LOG(LogSaoVR, Display, TEXT("[SaoInventory] absorb: item=%s emitters=%d particles=%d duration=%.2f size=%.2f origin=%s target=%s"),
		*Item->GetName(), Emitters.Num(), SurfaceParticleCount, EffectiveDuration, EffectiveSize,
		*Emitters[0]->GetComponentLocation().ToCompactString(), *TargetWorld.ToCompactString());
	return true;
}

void ASaoInventoryAbsorbEffect::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	const ASaoVRMenuActor* Menu = TargetMenu.Get();
	if (!Menu)
	{
		return;
	}
	const FVector Target = Menu->GetActorTransform().TransformPosition(TargetInMenu);
	if (Target.Equals(LastTargetWorld, 0.05))
	{
		return;
	}
	LastTargetWorld = Target;
	for (UNiagaraComponent* Niagara : Emitters)
	{
		if (IsValid(Niagara) && Niagara->IsActive())
		{
			Niagara->SetVariableVec3(
				SaoInventoryVfx::TargetParam, Niagara->GetComponentTransform().InverseTransformPosition(Target));
		}
	}
}

bool ASaoInventoryAbsorbEffect::HasActiveNiagara() const
{
	return GetLiveEmitterCount() > 0;
}

int32 ASaoInventoryAbsorbEffect::GetLiveEmitterCount() const
{
	int32 Live = 0;
	for (const UNiagaraComponent* Niagara : Emitters)
	{
		if (IsValid(Niagara) && IsValid(Niagara->GetAsset()) && Niagara->IsActive())
		{
			++Live;
		}
	}
	return Live;
}

void ASaoInventoryAbsorbEffect::HandleSystemFinished(UNiagaraComponent* /*FinishedComponent*/)
{
	// Акторы-эмиттеры живут до конца короткой анимации; разрушаем одним махом.
	if (!bFinished && GetLiveEmitterCount() == 0)
	{
		bFinished = true;
		Destroy();
	}
}

void ASaoInventoryAbsorbEffect::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (UNiagaraComponent* Niagara : Emitters)
	{
		if (IsValid(Niagara))
		{
			Niagara->Deactivate();
			Niagara->DestroyComponent();
		}
	}
	Emitters.Reset();
	Super::EndPlay(EndPlayReason);
}
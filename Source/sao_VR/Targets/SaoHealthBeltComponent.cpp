// Copyright Epic Games, Inc. All Rights Reserved.
//
// HP-пояс сущности: парящая дуга вокруг середины роста.
//
// Требование (quizy):
//   * висит на середине роста сущности;
//   * «летающий пояс» шириной 10 см, летает кольцом на радиусе 0.5 м и обгибает
//     1/3 кольца вокруг существа;
//   * всегда находится в правой части существа с точки зрения игрока;
//   * цвет по порогам HP: 100..50% — изумрудный, 50..20% — жёлтый, 20..0% — красный.
//
// Геометрия — сетка quizy (CurvedBarDONE.blend → /Game/HUD/SM_SaoHealthBar). Она
// заменила процедурную дугу 2026-11-17: у меша своя белая окантовка, зелёная
// заливка, «ступенька» по нижней кромке, а внутренняя полоса занимает 78°
// (0.65 * 120° = -35% длины дуги). Меш запечён так, что начало координат — центр дуги,
// середина дуги смотрит в +X, внешний радиус = 50 см, высота полосы = 10 см; поэтому
// ориентация (ComputeBeltYawDegrees) и ini-числа BeltRadiusCm/BeltHeightCm остались
// рабочими: компонент просто масштабирует сетку под них.
//
// Заливка — не геометрия, а маска в материале (/Game/HUD/M_SaoHealthBar_Fill):
// в меш запечён UV «ArcUV», где U идёт по углу вдоль дуги (0 — якорь заливки, тот
// самый конец, что был у процедурного пояса, 1 — противоположный), а материал
// сравнивает U с параметром Fill. Поэтому урон больше НЕ перестраивает сетку: в
// тике остаётся только доворот к игроку, а цвет порогов едет параметром FillColor.
//
// Важно про базу класса — см. комментарий в заголовке: база осталась
// UProceduralMeshComponent ради совместимости с уже сохранённым в карте L_XRTemplate
// объектом пояса (смена базового класса ломает загрузку карты), а рисует пояс
// дочерний UStaticMeshComponent BeltVisual.

#include "Targets/SaoHealthBeltComponent.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Health/HealthComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Net/SaoNet.h"
#include "UObject/ConstructorHelpers.h"

DEFINE_LOG_CATEGORY_STATIC(LogSaoHealthBelt, Log, All);

namespace
{
	// Цвета порогов для самотеста. Значения намеренно яркие: материал unlit, и в
	// forward-профиле проекта (без Lumen/тонмаппинга HDR-сцены) это читается как
	// «светящийся пояс». Дефолты свойств компонента чуть спокойнее — их правят из ini.
	const FLinearColor GHealthyTierColor(0.03f, 0.85f, 0.30f, 1.0f);
	const FLinearColor GWoundedTierColor(1.0f, 0.78f, 0.04f, 1.0f);
	const FLinearColor GCriticalTierColor(1.0f, 0.05f, 0.03f, 1.0f);

	// Сетка и материалы пояса. Жёсткие ссылки из конструктора (ConstructorHelpers),
	// а не мягкие пути: без этого ассеты не попали бы в cook — на них не ссылается
	// ни один blueprint.
	const TCHAR* const GBeltMeshPath = TEXT("/Game/HUD/SM_SaoHealthBar.SM_SaoHealthBar");
	const TCHAR* const GBorderMaterialPath = TEXT("/Game/HUD/M_SaoHealthBar_Border.M_SaoHealthBar_Border");
	const TCHAR* const GFillMaterialPath = TEXT("/Game/HUD/M_SaoHealthBar_Fill.M_SaoHealthBar_Fill");

	// Имена слотов приходят из FBX (material slots меша).
	const FName GBorderSlotName(TEXT("SaoBarBorder"));
	const FName GFillSlotName(TEXT("SaoBarFill"));

	const TCHAR* const GFillParam = TEXT("Fill");
	const TCHAR* const GSoftnessParam = TEXT("Softness");
	const TCHAR* const GTrackOpacityParam = TEXT("TrackOpacity");
	const TCHAR* const GGlowParam = TEXT("Glow");
	const TCHAR* const GFillColorParam = TEXT("FillColor");
	const TCHAR* const GTrackColorParam = TEXT("TrackColor");
}

USaoHealthBeltComponent::USaoHealthBeltComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.0f;
	// Камера HMD обновляется позже обычного тика: доворачиваем пояс после всех
	// обновлений трансформов, иначе дуга отстаёт от поворота головы на кадр.
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;

	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
	SetCastShadow(false);
	SetReceivesDecals(false);
	SetCanEverAffectNavigation(false);
	SetMobility(EComponentMobility::Movable);

	// Видимая геометрия: сетка пояса живёт на дочернем компоненте, потому что сам
	// пояс обязан остаться процедурным компонентом (см. шапку файла).
	BeltVisual = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BeltVisual"));
	if (BeltVisual)
	{
		BeltVisual->SetupAttachment(this);
		BeltVisual->SetRelativeLocation(FVector::ZeroVector);
		BeltVisual->SetRelativeRotation(FRotator::ZeroRotator);
		BeltVisual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BeltVisual->SetGenerateOverlapEvents(false);
		BeltVisual->SetCastShadow(false);
		BeltVisual->SetReceivesDecals(false);
		BeltVisual->SetCanEverAffectNavigation(false);
		BeltVisual->SetMobility(EComponentMobility::Movable);
	}

	static ConstructorHelpers::FObjectFinder<UStaticMesh> MeshFinder(GBeltMeshPath);
	if (MeshFinder.Succeeded())
	{
		BeltMesh = MeshFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> BorderFinder(GBorderMaterialPath);
	if (BorderFinder.Succeeded())
	{
		BorderMaterial = BorderFinder.Object;
	}

	static ConstructorHelpers::FObjectFinder<UMaterialInterface> FillFinder(GFillMaterialPath);
	if (FillFinder.Succeeded())
	{
		FillMaterial = FillFinder.Object;
	}
}

void USaoHealthBeltComponent::OnRegister()
{
	Super::OnRegister();

	// В сохранённой карте пояс приезжает вместе с секциями прежней процедурной дуги
	// (249 КБ на мишень). Они больше не нужны: видимую геометрию несёт BeltVisual.
	const int32 SavedSections = GetNumSections();
	if (SavedSections > 0)
	{
		ClearAllMeshSections();
		UE_LOG(LogSaoHealthBelt, Log, TEXT("%s: убрал %d секций процедурной дуги из сохранённых данных"),
			*GetName(), SavedSections);
	}

	// В редакторном мире BeginPlay не вызывается, а пояс хочется видеть «как в игре»
	// на любой доле HP — для этого есть PreviewFraction.
	HealthFraction = FMath::Clamp(PreviewFraction, 0.0f, 1.0f);

	ApplyBeltAssets();
	ApplyHealthToMaterial();
	UpdatePlayerFacing();
}

void USaoHealthBeltComponent::BeginPlay()
{
	Super::BeginPlay();

	UHealthComponent* OwnedHealth = GetOwner() ? GetOwner()->FindComponentByClass<UHealthComponent>() : nullptr;
	BindHealthComponent(OwnedHealth);

	ApplyBeltAssets();
	ApplyHealthToMaterial();
}

void USaoHealthBeltComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bFaceLocalPlayer)
	{
		UpdatePlayerFacing();
	}
}

#if WITH_EDITOR
void USaoHealthBeltComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	HealthFraction = FMath::Clamp(PreviewFraction, 0.0f, 1.0f);

	ApplyBeltAssets();
	ApplyHealthToMaterial();
}
#endif

void USaoHealthBeltComponent::BindHealthComponent(UHealthComponent* InHealthComponent)
{
	if (HealthComponent)
	{
		HealthComponent->OnHealthChanged.RemoveDynamic(this, &USaoHealthBeltComponent::HandleHealthChanged);
	}

	HealthComponent = InHealthComponent;

	if (HealthComponent)
	{
		HealthComponent->OnHealthChanged.AddDynamic(this, &USaoHealthBeltComponent::HandleHealthChanged);

		const float MaxHealth = HealthComponent->GetMaxHealth();
		SetHealthFraction(MaxHealth > 0.0f ? HealthComponent->GetHealth() / MaxHealth : 1.0f);
	}
	else
	{
		SetHealthFraction(1.0f);
	}
}

void USaoHealthBeltComponent::HandleHealthChanged(float NewHealth, float MaxHealth, float Delta)
{
	(void)Delta;
	SetHealthFraction(MaxHealth > 0.0f ? NewHealth / MaxHealth : 0.0f);
}

void USaoHealthBeltComponent::RefreshBeltVisual()
{
	ApplyBeltAssets();
	ApplyHealthToMaterial();
}

void USaoHealthBeltComponent::SetHealthFraction(float NewFraction)
{
	HealthFraction = FMath::Clamp(NewFraction, 0.0f, 1.0f);
	ApplyHealthToMaterial();
}

float USaoHealthBeltComponent::GetBeltRadiusCm() const
{
	return FMath::Max(5.0f, BeltRadiusCm);
}

float USaoHealthBeltComponent::ComputeArcLengthCm(float InRadiusCm, float InArcFraction)
{
	return 2.0f * PI * FMath::Max(1.0f, InRadiusCm) * FMath::Clamp(InArcFraction, 0.05f, 1.0f);
}

FLinearColor USaoHealthBeltComponent::GetTierColor() const
{
	if (HealthFraction >= 0.5f)
	{
		return HealthyColor;
	}
	if (HealthFraction >= 0.2f)
	{
		return WoundedColor;
	}
	return CriticalColor;
}

FLinearColor USaoHealthBeltComponent::GetTierColorForFraction(float Fraction)
{
	if (Fraction >= 0.5f)
	{
		return GHealthyTierColor;
	}
	if (Fraction >= 0.2f)
	{
		return GWoundedTierColor;
	}
	return GCriticalTierColor;
}

float USaoHealthBeltComponent::ComputeBeltYawDegrees(const FVector& EntityLocation, const FVector& PlayerLocation, float YawBiasDeg)
{
	FVector ToEntity = EntityLocation - PlayerLocation;
	ToEntity.Z = 0.0f;

	if (ToEntity.SizeSquared() < 1.0f)
	{
		return 0.0f;
	}

	const FVector Forward = ToEntity.GetSafeNormal();
	// Вектор «вправо» на экране: Up x Forward (UE: X вперёд, Y вправо, Z вверх).
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
	const float RightYaw = FMath::RadiansToDegrees(FMath::Atan2(Right.Y, Right.X));

	// Строго 90° (пояс точно справа) встаёт ребром к камере и уходит за правую
	// половину противника. Положительный доворот (+65°) поворачивает дугу по оси Z
	// влево (к фронту), оставляя её на том же кольце вокруг противника и делая
	// видимой целиком (>= 70%). Число — из ini [SaoVR.Targets].
	return FMath::UnwindDegrees(RightYaw + FMath::Clamp(YawBiasDeg, -80.0f, 80.0f));
}

void USaoHealthBeltComponent::UpdatePlayerFacing()
{
	if (!bFaceLocalPlayer)
	{
		return;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	APlayerController* PlayerController = SaoNet::GetLocalPlayerController(World);
	if (!PlayerController)
	{
		// Редакторный мир без игрока: оставляем позу из конструктора/актора.
		return;
	}

	FVector CameraLocation = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	PlayerController->GetPlayerViewPoint(CameraLocation, CameraRotation);
	(void)CameraRotation;

	const FVector EntityLocation = GetComponentLocation();
	FVector FlatDelta = EntityLocation - CameraLocation;
	FlatDelta.Z = 0.0f;
	if (FlatDelta.SizeSquared() < 4.0f)
	{
		return;
	}

	const float Yaw = ComputeBeltYawDegrees(EntityLocation, CameraLocation, BeltYawBiasDeg);
	SetWorldRotation(FRotator(0.0f, Yaw, 0.0f));
}

void USaoHealthBeltComponent::ApplyBeltAssets()
{
	if (!BeltVisual)
	{
		UE_LOG(LogSaoHealthBelt, Error, TEXT("%s: BeltVisual не создан"), *GetName());
		return;
	}

	if (!BeltMesh)
	{
		UE_LOG(LogSaoHealthBelt, Error, TEXT("%s: нет сетки пояса (%s)"), *GetName(), GBeltMeshPath);
		return;
	}

	if (BeltVisual->GetStaticMesh() != BeltMesh)
	{
		BeltVisual->SetStaticMesh(BeltMesh);
	}

	// Меш запечён так, что начало координат — центр дуги, середина дуги смотрит в +X:
	// поэтому внешний радиус = max.X, высота полосы = 2 * BoxExtent.Z. Отсюда масштаб,
	// который держит ini-числа BeltRadiusCm/BeltHeightCm рабочими.
	const FBoxSphereBounds MeshBounds = BeltMesh->GetBounds();
	MeshRadiusCm = static_cast<float>(MeshBounds.Origin.X + MeshBounds.BoxExtent.X);
	MeshHeightCm = static_cast<float>(2.0 * MeshBounds.BoxExtent.Z);

	const float TargetRadiusCm = GetBeltRadiusCm();
	const float TargetHeightCm = FMath::Max(0.5f, BeltHeightCm);

	if (MeshRadiusCm <= KINDA_SMALL_NUMBER || MeshHeightCm <= KINDA_SMALL_NUMBER)
	{
		UE_LOG(LogSaoHealthBelt, Error,
			TEXT("%s: вырожденные bounds сетки (радиус %.3f см, высота %.3f см)"),
			*GetName(), MeshRadiusCm, MeshHeightCm);
		return;
	}

	const float RadiusScale = TargetRadiusCm / MeshRadiusCm;
	const float HeightScale = TargetHeightCm / MeshHeightCm;
	BeltVisual->SetRelativeScale3D(FVector(RadiusScale, RadiusScale, HeightScale));

	// Слоты берём по именам из FBX (SaoBarBorder / SaoBarFill); индекс — запасной путь,
	// чтобы пояс не остался серым, если ассет переимпортируют с другими именами.
	const int32 BorderSlotIndex = [this]()
	{
		const int32 Index = BeltMesh->GetMaterialIndex(GBorderSlotName);
		return Index == INDEX_NONE ? 0 : Index;
	}();
	const int32 FillSlotIndex = [this]()
	{
		const int32 Index = BeltMesh->GetMaterialIndex(GFillSlotName);
		return Index == INDEX_NONE ? 1 : Index;
	}();

	if (BorderMaterial)
	{
		if (!BorderMID || BorderMID->Parent != BorderMaterial)
		{
			BorderMID = BeltVisual->CreateDynamicMaterialInstance(BorderSlotIndex, BorderMaterial);
		}
	}
	else
	{
		UE_LOG(LogSaoHealthBelt, Warning, TEXT("%s: нет материала окантовки (%s)"), *GetName(), GBorderMaterialPath);
	}

	if (FillMaterial)
	{
		if (!FillMID || FillMID->Parent != FillMaterial)
		{
			FillMID = BeltVisual->CreateDynamicMaterialInstance(FillSlotIndex, FillMaterial);
		}
	}
	else
	{
		UE_LOG(LogSaoHealthBelt, Warning, TEXT("%s: нет материала заливки (%s)"), *GetName(), GFillMaterialPath);
	}

	UE_LOG(LogSaoHealthBelt, Log,
		TEXT("%s: пояс %s — радиус %.2f см, высота %.2f см -> масштаб (%.4f %.4f %.4f); слоты border %d, fill %d; дуга %.2f см при радиусе %.1f см"),
		*GetName(), *BeltMesh->GetName(), MeshRadiusCm, MeshHeightCm,
		RadiusScale, RadiusScale, HeightScale, BorderSlotIndex, FillSlotIndex,
		ComputeArcLengthCm(TargetRadiusCm, ArcFraction), TargetRadiusCm);
}

void USaoHealthBeltComponent::ApplyHealthToMaterial()
{
	const FLinearColor TierColor = GetTierColor();

	if (FillMID)
	{
		FillMID->SetScalarParameterValue(GFillParam, HealthFraction);
		FillMID->SetScalarParameterValue(GSoftnessParam, EdgeSoftness);
		FillMID->SetScalarParameterValue(GTrackOpacityParam, TrackOpacity);
		FillMID->SetScalarParameterValue(GGlowParam, Glow);
		FillMID->SetVectorParameterValue(GFillColorParam, TierColor);
		FillMID->SetVectorParameterValue(GTrackColorParam, TrackColor);
	}

	if (BorderMID)
	{
		BorderMID->SetScalarParameterValue(GGlowParam, Glow);
	}
}

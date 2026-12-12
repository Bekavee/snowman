#include "FairyCage.h"

#include "WorldMaterials.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

int32 AFairyCage::FreedCount = 0;
int32 AFairyCage::CageCount = 0;

namespace
{
constexpr int32 CageBars = 14;
constexpr float CageRadius = 70.f;  // cm
constexpr float CageHeight = 210.f; // cm
}

AFairyCage::AFairyCage()
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Reach = 300.f;

	auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh, USceneComponent* Parent, const FVector& At, const FVector& Scale)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Mesh);
		C->SetRelativeLocation(At);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return C;
	};
	// Base and lid discs, then the bars around.
	Bars.Add(Part(TEXT("Base"), Cyl.Object, Root, FVector(0.f, 0.f, 6.f), FVector(1.7f, 1.7f, 0.12f)));
	Bars.Add(Part(TEXT("Lid"), Cyl.Object, Root, FVector(0.f, 0.f, CageHeight), FVector(1.7f, 1.7f, 0.1f)));
	Bars.Add(Part(TEXT("Ring"), Sphere.Object, Root, FVector(0.f, 0.f, CageHeight + 25.f), FVector(0.3f, 0.3f, 0.5f)));
	for (int32 I = 0; I < CageBars; ++I)
	{
		const float A = 2.f * PI * I / CageBars;
		Bars.Add(Part(*FString::Printf(TEXT("Bar%d"), I), Cyl.Object, Root,
			FVector(FMath::Cos(A) * CageRadius, FMath::Sin(A) * CageRadius, CageHeight * 0.5f), FVector(0.05f, 0.05f, CageHeight / 100.f)));
	}
	// The base blocks the player so you can't walk into the cage.
	Bars[0]->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Bars[0]->SetCollisionProfileName(TEXT("BlockAll"));

	Fairy = CreateDefaultSubobject<USceneComponent>(TEXT("Fairy"));
	Fairy->SetupAttachment(Root);
	Fairy->SetRelativeLocation(FVector(0.f, 0.f, 110.f));
	FairyBody = Part(TEXT("FairyBody"), Sphere.Object, Fairy, FVector::ZeroVector, FVector(0.12f, 0.12f, 0.22f));
	Wings.Add(Part(TEXT("WingL"), Sphere.Object, Fairy, FVector(-6.f, 12.f, 8.f), FVector(0.05f, 0.26f, 0.32f)));
	Wings.Add(Part(TEXT("WingR"), Sphere.Object, Fairy, FVector(-6.f, -12.f, 8.f), FVector(0.05f, 0.26f, 0.32f)));
	FairyLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FairyLight"));
	FairyLight->SetupAttachment(Fairy);
	FairyLight->SetIntensityUnits(ELightUnits::Candelas);
	FairyLight->SetIntensity(6.f);
	FairyLight->SetAttenuationRadius(900.f);
	FairyLight->SetCastShadows(false);
	FairyLight->SetVolumetricScatteringIntensity(0.5f);

	NameTag->SetRelativeLocation(FVector(0.f, 0.f, CageHeight + 70.f));
	NameTag->SetText(FText::FromString(TEXT("Caged Fairy")));
	NameTag->SetTextRenderColor(FColor(255, 170, 235));
}

void AFairyCage::BeginPlay()
{
	Super::BeginPlay();
	++CageCount;
	if (UMaterialInterface* Iron = snowman_world::BuildingMaterial())
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Iron, this);
		M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.10f, 0.09f, 0.09f));
		M->SetScalarParameterValue(TEXT("Tile"), 100.f);
		for (UStaticMeshComponent* B : Bars)
		{
			B->SetMaterial(0, M);
		}
	}
	if (UMaterialInterface* Glow = snowman_world::BeamMaterial())
	{
		UMaterialInstanceDynamic* Body = UMaterialInstanceDynamic::Create(Glow, this);
		Body->SetVectorParameterValue(TEXT("Color"), FairyColor * 4.f);
		FairyBody->SetMaterial(0, Body);
		UMaterialInstanceDynamic* Wing = UMaterialInstanceDynamic::Create(Glow, this);
		Wing->SetVectorParameterValue(TEXT("Color"), FLinearColor(FairyColor.R * 0.5f + 0.4f, FairyColor.G * 0.5f + 0.4f, FairyColor.B * 0.5f + 0.4f) * 0.9f);
		for (UStaticMeshComponent* W : Wings)
		{
			W->SetMaterial(0, Wing);
		}
	}
	FairyLight->SetLightColor(FairyColor);
	Clock = FMath::FRandRange(0.f, 10.f);
}

void AFairyCage::EndPlay(const EEndPlayReason::Type Reason)
{
	CageCount = FMath::Max(0, CageCount - 1);
	if (bFreed)
	{
		FreedCount = FMath::Max(0, FreedCount - 1);
	}
	Super::EndPlay(Reason);
}

FString AFairyCage::GetPrompt() const
{
	return bFreed ? FString() : FString(TEXT("Break the lock and free the fairy"));
}

void AFairyCage::Interact(ASnowmanPlayerController* User)
{
	if (bFreed)
	{
		return;
	}
	bFreed = true;
	FreedAt = Clock;
	++FreedCount;
	NameTag->SetText(FText::FromString(FString::Printf(TEXT("Fairy freed! (%d of %d)"), FreedCount, CageCount)));
	NameTag->SetTextRenderColor(FColor(255, 230, 140));
	// The bars fall away; the base stays.
	for (int32 I = 1; I < Bars.Num(); ++I)
	{
		Bars[I]->SetVisibility(false);
	}
	FairyLight->SetIntensity(30.f);
}

void AFairyCage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	// Wings flutter.
	const float Flap = FMath::Sin(Clock * 38.f) * 35.f;
	if (Wings.Num() == 2)
	{
		Wings[0]->SetRelativeRotation(FRotator(0.f, 0.f, Flap));
		Wings[1]->SetRelativeRotation(FRotator(0.f, 0.f, -Flap));
	}
	if (!bFreed)
	{
		// Flits around inside the cage, bumping the bars.
		Fairy->SetRelativeLocation(FVector(FMath::Sin(Clock * 1.3f) * 30.f, FMath::Cos(Clock * 1.7f) * 30.f, 110.f + FMath::Sin(Clock * 2.3f) * 30.f));
		Fairy->SetRelativeRotation(FRotator(0.f, Clock * 90.f, 0.f));
		return;
	}
	// Freed: spirals up and away, then fades.
	const float T = Clock - FreedAt;
	const float R = 80.f + T * 60.f;
	Fairy->SetRelativeLocation(FVector(FMath::Cos(T * 4.f) * R, FMath::Sin(T * 4.f) * R, 110.f + T * T * 120.f));
	Fairy->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(T * 4.f) + 90.f, 0.f));
	FairyLight->SetIntensity(FMath::Max(0.f, 30.f * (1.f - T / 6.f)));
	if (T > 6.f)
	{
		Fairy->SetVisibility(false, true);
	}
}

#include "FaePortal.h"

#include "SnowmanPlayerController.h"
#include "WorldMaterials.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr int32 PortalSparks = 12;
constexpr float GateRadius = 220.f; // cm
}

AFaePortal::AFaePortal()
{
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	PrimaryActorTick.bCanEverTick = true;
	Reach = 380.f;

	auto Part = [this](const TCHAR* Name, UStaticMesh* Mesh, const FVector& At, const FRotator& Rot, const FVector& Scale)
	{
		UStaticMeshComponent* C = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		C->SetupAttachment(Root);
		C->SetStaticMesh(Mesh);
		C->SetRelativeLocation(At);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(Scale);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		return C;
	};
	// Rune pillar: a tall carved stone with a glowing rune on its face.
	Pillar = Part(TEXT("Pillar"), Cube.Object, FVector(0.f, 0.f, 300.f), FRotator::ZeroRotator, FVector(1.3f, 1.3f, 6.f));
	Pillar->SetCastShadow(true);
	Rune = Part(TEXT("Rune"), Cube.Object, FVector(66.f, 0.f, 330.f), FRotator(0.f, 0.f, 45.f), FVector(0.04f, 0.55f, 0.55f));
	// Gate: a standing disc of shimmering light ringed with sparks.
	Disc = Part(TEXT("Disc"), Cyl.Object, FVector(0.f, 0.f, GateRadius + 30.f), FRotator(90.f, 0.f, 0.f), FVector(GateRadius / 50.f, GateRadius / 50.f, 0.06f)); // a standing disc facing +-X
	for (int32 I = 0; I < PortalSparks; ++I)
	{
		const float A = 2.f * PI * I / PortalSparks;
		Sparks.Add(Part(*FString::Printf(TEXT("Spark%d"), I), Sphere.Object, FVector(0.f, FMath::Cos(A) * GateRadius, GateRadius + 30.f + FMath::Sin(A) * GateRadius), FRotator::ZeroRotator, FVector(0.28f)));
	}
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(FVector(120.f, 0.f, 300.f));
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(0.f);
	Light->SetAttenuationRadius(2200.f);
	Light->SetCastShadows(false);
	Light->SetLightColor(FLinearColor(0.75f, 0.45f, 1.f));
}

void AFaePortal::BeginPlay()
{
	Super::BeginPlay();
	if (UMaterialInterface* Stone = snowman_world::BuildingMaterial())
	{
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Stone, this);
		M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.26f, 0.27f, 0.30f));
		M->SetScalarParameterValue(TEXT("Tile"), 150.f);
		Pillar->SetMaterial(0, M);
	}
	if (UMaterialInterface* Glow = snowman_world::BeamMaterial())
	{
		UMaterialInstanceDynamic* R = UMaterialInstanceDynamic::Create(Glow, this);
		R->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.8f, 0.4f, 2.2f));
		Rune->SetMaterial(0, R);
		UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Glow, this);
		D->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.25f, 0.12f, 0.45f));
		Disc->SetMaterial(0, D);
		UMaterialInstanceDynamic* S = UMaterialInstanceDynamic::Create(Glow, this);
		S->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.6f, 0.9f, 2.6f));
		for (UStaticMeshComponent* C : Sparks)
		{
			C->SetMaterial(0, S);
		}
	}
	if (Kind == EFaePortalKind::RuneStone)
	{
		// The pillar is solid; you touch it from the rune side.
		Pillar->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Pillar->SetCollisionProfileName(TEXT("BlockAll"));
	}
	bOpen = Kind == EFaePortalKind::Return;
	ShowKind();
	Clock = FMath::FRandRange(0.f, 10.f);
}

void AFaePortal::ShowKind()
{
	const bool bStone = Kind == EFaePortalKind::RuneStone;
	Pillar->SetVisibility(bStone);
	Rune->SetVisibility(bStone);
	Disc->SetVisibility(!bStone && bOpen);
	for (UStaticMeshComponent* C : Sparks)
	{
		C->SetVisibility(!bStone && bOpen);
	}
	Light->SetIntensity(bStone ? 8.f : (bOpen ? 60.f : 0.f));
	Light->SetRelativeLocation(bStone ? FVector(120.f, 0.f, 330.f) : FVector(0.f, 0.f, GateRadius + 30.f));
	NameTag->SetRelativeLocation(FVector(0.f, 0.f, bStone ? 680.f : GateRadius * 2.f + 90.f));
	NameTag->SetText(FText::FromString(bStone ? TEXT("Rune Stone") : Kind == EFaePortalKind::Gate ? TEXT("Fae Gate") : TEXT("Way Back")));
	NameTag->SetTextRenderColor(FColor(220, 170, 255));
	NameTag->SetVisibility(bStone || bOpen);
}

void AFaePortal::Open()
{
	if (!bOpen)
	{
		bOpen = true;
		ShowKind();
	}
}

FString AFaePortal::GetPrompt() const
{
	switch (Kind)
	{
	case EFaePortalKind::RuneStone:
		return GateToOpen && GateToOpen->IsOpen() ? FString() : FString(TEXT("Touch the rune and open the Fae Gate"));
	case EFaePortalKind::Gate:
		return bOpen ? FString(TEXT("Step through to the Fae Queen's hall")) : FString();
	default:
		return FString(TEXT("Return to the Fairy Glade"));
	}
}

FVector AFaePortal::GetFocusPoint() const
{
	return GetActorLocation() + FVector(0.f, 0.f, Kind == EFaePortalKind::RuneStone ? 200.f : GateRadius);
}

void AFaePortal::Interact(ASnowmanPlayerController* User)
{
	if (Kind == EFaePortalKind::RuneStone)
	{
		if (GateToOpen)
		{
			GateToOpen->Open();
		}
		Light->SetIntensity(30.f);
		return;
	}
	if (!bOpen || !User)
	{
		return;
	}
	if (APawn* Pawn = User->GetPawn())
	{
		Pawn->SetActorLocation(Destination, false, nullptr, ETeleportType::TeleportPhysics);
		User->SetControlRotation(FRotator(0.f, DestinationYaw, 0.f));
	}
}

void AFaePortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (Kind != EFaePortalKind::RuneStone && bOpen)
	{
		// Sparks wheel round the gate and the disc breathes.
		for (int32 I = 0; I < Sparks.Num(); ++I)
		{
			const float A = 2.f * PI * I / Sparks.Num() + Clock * 0.8f;
			Sparks[I]->SetRelativeLocation(FVector(0.f, FMath::Cos(A) * GateRadius, GateRadius + 30.f + FMath::Sin(A) * GateRadius));
		}
		const float Pulse = 1.f + 0.06f * FMath::Sin(Clock * 2.2f);
		Disc->SetRelativeScale3D(FVector(GateRadius / 50.f * Pulse, GateRadius / 50.f * Pulse, 0.06f));
		Light->SetIntensity(60.f * Pulse);
	}
}

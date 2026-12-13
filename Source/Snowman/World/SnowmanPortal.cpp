#include "SnowmanPortal.h"

#include "ProcMeshKit.h"
#include "UnderworldMaterials.h"

#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
// Shared by all portals so arriving on top of the other end can't bounce you back.
double GLastTeleport = -100.0;
} // namespace

ASnowmanPortal::ASnowmanPortal()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.f / 30.f;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	Frame = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Frame"));
	Frame->SetupAttachment(Root);
	Frame->bUseAsyncCooking = false;
	// No collision: you walk straight through the ring and over its base.
	Frame->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	Sheet = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Sheet"));
	Sheet->SetupAttachment(Root);
	Sheet->SetStaticMesh(Cylinder.Object);
	Sheet->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Sheet->SetCastShadow(false);

	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	Trigger->SetupAttachment(Root);
	Trigger->SetCollisionProfileName(TEXT("Trigger"));
	Trigger->SetGenerateOverlapEvents(true);

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetCastShadows(false);
}

void ASnowmanPortal::Setup(const FLinearColor& Color, const FVector& InDestination, float InDestinationYaw, float RadiusMeters)
{
	Destination = InDestination;
	DestinationYaw = InDestinationYaw;
	Radius = RadiusMeters;
	const double R = Radius;

	// Frame in local meters: a ring of dark stone standing upright (in the
	// actor's YZ plane), studded with glowing rune stones, on a stepped base.
	procmesh::FSection Stone, Runes;
	const FVector C(0.0, 0.0, R + 0.3); // ring's inner edge sits on the base
	Stone.Ring(C, FVector(0, 1, 0), FVector(0, 0, 1), R, R + 1.6, 2.2, 36, procmesh::Col(0.07f, 0.06f, 0.06f));
	for (int32 K = 0; K < 9; ++K)
	{
		const double A = 2.0 * PI * K / 9.0 + PI * 0.5;
		const FVector P = C + FVector(0.0, FMath::Cos(A) * (R + 0.8), FMath::Sin(A) * (R + 0.8));
		Runes.Box(P, FVector(1.3, 0.55, 0.55), 0.f, procmesh::Col(Color.R / 4.f, Color.G / 4.f, Color.B / 4.f, 1.f));
	}
	// A low base slab you walk over (no step to climb).
	Stone.Box(FVector(0.0, 0.0, 0.12), FVector(4.0, R + 3.0, 0.15), 0.f, procmesh::Col(0.09f, 0.08f, 0.075f), true);
	Stone.Commit(Frame, 0, false);
	Runes.Commit(Frame, 1, false);
	if (UMaterialInterface* M = snowman_underworld::CaveMaterial())
	{
		Frame->SetMaterial(0, M);
		Frame->SetMaterial(1, M);
	}

	// The swirling sheet: a flattened cylinder turned to face forward.
	// Engine cylinder: 1 m wide, 1 m tall, centered.
	Sheet->SetRelativeLocation(FVector(0.0, 0.0, C.Z * 100.0));
	Sheet->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	Sheet->SetRelativeScale3D(FVector(R * 2.0, R * 2.0, 0.3));
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LM, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color);
		Sheet->SetMaterial(0, MID);
	}

	Trigger->SetRelativeLocation(FVector(0.0, 0.0, C.Z * 100.0));
	Trigger->SetBoxExtent(FVector(150.0, R * 85.0, R * 85.0));
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ASnowmanPortal::OnEnter);

	Light->SetRelativeLocation(FVector(300.0, 0.0, C.Z * 100.0));
	Light->SetLightColor(Color);
	BaseIntensity = 500.f;
	Light->SetIntensity(BaseIntensity);
	Light->SetAttenuationRadius(R * 600.0);
}

void ASnowmanPortal::OnEnter(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	APawn* Pawn = Cast<APawn>(OtherActor);
	APlayerController* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!PC || !GetWorld())
	{
		return;
	}
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - GLastTeleport < 1.5)
	{
		return;
	}
	GLastTeleport = Now;
	const FRotator Facing(0.f, DestinationYaw, 0.f);
	Pawn->TeleportTo(Destination, Facing, false, true);
	PC->SetControlRotation(Facing);
}

void ASnowmanPortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	// A breathing glow, and the sheet shimmers in and out a little.
	Sheet->SetRelativeScale3D(FVector(Radius * 2.0, Radius * 2.0, 0.3) * (0.97f + 0.03f * FMath::Sin(Clock * 3.1f)));
	Light->SetIntensity(BaseIntensity * (0.8f + 0.2f * FMath::Sin(Clock * 2.3f)));
}

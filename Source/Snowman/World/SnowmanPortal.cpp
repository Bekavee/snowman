#include "SnowmanPortal.h"

#include "ProcMeshKit.h"
#include "UnderworldMaterials.h"

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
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

	VortexPivot = CreateDefaultSubobject<USceneComponent>(TEXT("VortexPivot"));
	VortexPivot->SetupAttachment(Root);
	for (TObjectPtr<UProceduralMeshComponent>* V : { &VortexA, &VortexB })
	{
		*V = CreateDefaultSubobject<UProceduralMeshComponent>(V == &VortexA ? TEXT("VortexA") : TEXT("VortexB"));
		(*V)->SetupAttachment(VortexPivot);
		(*V)->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		(*V)->SetCastShadow(false);
	}
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	Embers = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Embers"));
	Embers->SetupAttachment(Root);
	Embers->SetStaticMesh(Sphere.Object);
	Embers->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Embers->SetCastShadow(false);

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

	// Frame in local meters (the ring stands in the actor's YZ plane): a thick,
	// stepped stone ring with a raised inner lip and a bevelled outer band,
	// carved rune wedges around it, and two leaning standing stones.
	procmesh::FSection Stone, Runes;
	const FVector C(0.0, 0.0, R + 0.3); // the ring's inner edge sits on the base
	const FVector AY(0, 1, 0), AZ(0, 0, 1);
	const FColor Dark = procmesh::Col(0.10f, 0.085f, 0.08f), Mid = procmesh::Col(0.16f, 0.14f, 0.12f), Edge = procmesh::Col(0.22f, 0.19f, 0.17f);
	Stone.Ring(C, AY, AZ, R, R + 0.5, 3.0, 48, Edge);              // inner lip
	Stone.Ring(C, AY, AZ, R + 0.5, R + 1.7, 2.4, 48, Mid);         // main band
	Stone.Ring(C, AY, AZ, R + 1.7, R + 2.3, 1.6, 48, Dark);        // outer bevel
	const FLinearColor RuneLin = Color / FMath::Max3(Color.R, Color.G, Color.B);
	const FColor RuneC = procmesh::Col(RuneLin.R, RuneLin.G, RuneLin.B, 1.f);
	for (int32 K = 0; K < 12; ++K)
	{
		const double A = 2.0 * PI * K / 12.0 + PI * 0.5;
		const FVector Out = AY * FMath::Cos(A) + AZ * FMath::Sin(A);
		const FVector P = C + Out * (R + 1.1);
		// A glowing rune slot set into each face of the band.
		for (int32 F = -1; F <= 1; F += 2)
		{
			const FVector Face = P + FVector(F * 1.22, 0.0, 0.0);
			const FVector T = FVector::CrossProduct(Out, FVector(1, 0, 0)) * 0.22;
			Runes.Quad(Face - T - Out * 0.4, Face + T - Out * 0.4, Face + T + Out * 0.4, Face - T + Out * 0.4, RuneC, FVector(F, 0, 0));
		}
		// Stone teeth on the outer edge.
		if (K % 2 == 0)
		{
			const FVector Q = C + Out * (R + 2.2);
			Stone.Triangle(Q - FVector(0.8, 0, 0) + FVector::CrossProduct(Out, FVector(1, 0, 0)) * 0.6,
				Q + FVector(0.8, 0, 0) - FVector::CrossProduct(Out, FVector(1, 0, 0)) * 0.6, Q + Out * 1.4, Dark, Out);
			Stone.Triangle(Q + FVector(0.8, 0, 0) + FVector::CrossProduct(Out, FVector(1, 0, 0)) * 0.6,
				Q - FVector(0.8, 0, 0) - FVector::CrossProduct(Out, FVector(1, 0, 0)) * 0.6, Q + Out * 1.4, Dark, Out);
		}
	}
	// Leaning standing stones either side.
	for (int32 E = -1; E <= 1; E += 2)
	{
		Stone.Prism(FVector(0.0, E * (R + 3.4), 0.0), 0.9, 0.5, R * 1.3, 5, Mid, true, 10.f * E);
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

	// The well: a dark disc set back inside the ring, with a small hot core.
	// Engine cylinder: 1 m wide, 1 m tall, centered.
	Sheet->SetRelativeLocation(FVector(-40.0, 0.0, C.Z * 100.0));
	Sheet->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	Sheet->SetRelativeScale3D(FVector(R * 2.0, R * 2.0, 0.05));
	if (UMaterialInterface* GM = snowman_underworld::GlowSolidMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(GM, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color * 0.06f);
		Sheet->SetMaterial(0, MID);
	}

	// Vortex layers: spiral arms that brighten toward the middle. The pivot's
	// local Z points along the portal's facing, so spinning is a yaw.
	VortexPivot->SetRelativeLocation(FVector(0.0, 0.0, C.Z * 100.0));
	VortexPivot->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	auto Spiral = [&](UProceduralMeshComponent* Out, int32 Arms, double Twist, double Depth, float Bright)
	{
		procmesh::FSection Sec;
		constexpr int32 Steps = 24;
		for (int32 Arm = 0; Arm < Arms; ++Arm)
		{
			const double A0 = 2.0 * PI * Arm / Arms;
			for (int32 I = 0; I < Steps; ++I)
			{
				const double U0 = double(I) / Steps, U1 = double(I + 1) / Steps;
				auto At = [&](double U, double Side)
				{
					const double Rad = R * (0.05 + 0.95 * U);
					const double Ang = A0 + Twist * (1.0 - U) + Side * (0.35 * (1.0 - U) + 0.12);
					return FVector(FMath::Cos(Ang) * Rad, FMath::Sin(Ang) * Rad, Depth);
				};
				const float Heat = static_cast<float>(1.0 - U0);
				const FLinearColor L = FMath::Lerp(Color / FMath::Max3(Color.R, Color.G, Color.B), FLinearColor::White, Heat * 0.6f) * Bright;
				const FColor Cc = procmesh::Col(L.R, L.G, L.B, FMath::Clamp(0.35f + Heat * 0.65f, 0.f, 1.f));
				Sec.Quad(At(U0, -1.0), At(U1, -1.0), At(U1, 1.0), At(U0, 1.0), Cc, FVector::UpVector);
			}
		}
		Sec.Commit(Out, 0, false);
		if (UMaterialInterface* M = snowman_underworld::CaveMaterial())
		{
			Out->SetMaterial(0, M);
		}
	};
	Spiral(VortexA, 5, 3.2, 0.1, 1.f);
	Spiral(VortexB, 3, -2.4, -0.25, 0.7f);

	// Embers drifting in toward the middle.
	if (UMaterialInterface* GM = snowman_underworld::GlowSolidMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(GM, this);
		MID->SetVectorParameterValue(TEXT("Color"), Color * 1.5f);
		Embers->SetMaterial(0, MID);
	}
	EmberT.Init(FTransform::Identity, 48);
	Embers->AddInstances(EmberT, false, false);

	Trigger->SetRelativeLocation(FVector(0.0, 0.0, C.Z * 100.0));
	Trigger->SetBoxExtent(FVector(150.0, R * 85.0, R * 85.0));
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ASnowmanPortal::OnEnter);

	Light->SetRelativeLocation(FVector(300.0, 0.0, C.Z * 100.0));
	Light->SetLightColor(Color);
	BaseIntensity = 900.f;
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
	// Spin the vortex layers opposite ways, the inner one faster.
	VortexA->SetRelativeRotation(FRotator(0.f, Clock * 55.f, 0.f));
	VortexB->SetRelativeRotation(FRotator(0.f, -Clock * 32.f, 0.f));
	// Embers spiral in from the rim and vanish at the core.
	const float Cz = (Radius + 0.3f) * 100.f;
	for (int32 I = 0; I < EmberT.Num(); ++I)
	{
		const float Life = 3.f + (I % 5) * 0.4f;
		const float U = FMath::Fmod(Clock + I * 0.37f, Life) / Life; // 0 at the rim .. 1 at the core
		const float Ang = I * 2.39996f + U * 4.f;
		const float Rad = Radius * 100.f * (1.15f - U);
		const float Sz = 0.12f * (1.f - U * 0.7f);
		EmberT[I] = FTransform(FRotator::ZeroRotator, FVector(60.f * (1.f - U), FMath::Cos(Ang) * Rad, Cz + FMath::Sin(Ang) * Rad), FVector(Sz));
	}
	Embers->BatchUpdateInstancesTransforms(0, EmberT, false, true, false);
	Light->SetIntensity(BaseIntensity * (0.8f + 0.2f * FMath::Sin(Clock * 2.3f)));
}

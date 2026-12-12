#include "EncounterActor.h"

#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "SnowmanPlayerController.h"
#include "SnowmanVisuals.h"

namespace
{
constexpr float EnemyLineX = 400.f;   // enemies stand this far ahead of the ring center
constexpr float PlayerLineX = -790.f; // the player stands this far behind it
}

AEncounterActor::AEncounterActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Ring = CreateDefaultSubobject<USphereComponent>(TEXT("Ring"));
	Ring->InitSphereRadius(380.f);
	Ring->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Ring->SetGenerateOverlapEvents(true);
	RootComponent = Ring;

	auto MakeFigure = [this](const TCHAR* Name, float Y) -> USkeletalMeshComponent*
	{
		USkeletalMeshComponent* Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(Name);
		Mesh->SetupAttachment(Ring);
		// Mannequins face +Y; yaw 90 turns them toward -X, the player's side.
		Mesh->SetRelativeLocationAndRotation(FVector(EnemyLineX, Y, 0.f), FRotator(0.f, 90.f, 0.f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Mesh;
	};
	BruteBody = MakeFigure(TEXT("BruteBody"), -175.f);
	CallerBody = MakeFigure(TEXT("CallerBody"), 175.f);

	auto MakeGlow = [this](const TCHAR* Name, USkeletalMeshComponent* Figure) -> UPointLightComponent*
	{
		UPointLightComponent* Glow = CreateDefaultSubobject<UPointLightComponent>(Name);
		Glow->SetupAttachment(Figure);
		Glow->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
		Glow->SetIntensity(2500.f);
		Glow->SetAttenuationRadius(260.f);
		Glow->SetCastShadows(false);
		return Glow;
	};
	BruteGlow = MakeGlow(TEXT("BruteGlow"), BruteBody);
	CallerGlow = MakeGlow(TEXT("CallerGlow"), CallerBody);

	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Ring);
	Label->SetRelativeLocation(FVector(EnemyLineX, 0.f, 290.f));
	Label->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(32.f);
	Label->SetTextRenderColor(FColor(200, 230, 255));
	Label->SetText(FText::FromString(TEXT("Rimeborn Brute + Hollow Stormcaller")));
}

void AEncounterActor::BeginPlay()
{
	Super::BeginPlay();

	// Stand on the floor, wherever we were spawned.
	FHitResult Hit;
	const FVector Start = GetActorLocation() + FVector(0.f, 0.f, 300.f);
	FCollisionQueryParams Params(TEXT("EncounterFloor"), false, this);
	if (GetWorld()->LineTraceSingleByChannel(Hit, Start, Start - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, Params))
	{
		SetActorLocation(Hit.ImpactPoint);
	}

	// Bodies come from the Paragon heroes, picked from the spot so an encounter
	// always looks the same. Surface: brutes from the big heroes, casters from the
	// slight ones and the minion. Underground (IsUnderground, the cavern): demon
	// looks, Rampage or Grux as the beast and the Countess as the vampire witch,
	// with ember-red glow.
	using SnowmanVisuals::EBody;
	const FVector Spot = GetActorLocation();
	const uint32 Seed = GetTypeHash(FIntVector(FMath::FloorToInt(Spot.X / 100.f), FMath::FloorToInt(Spot.Y / 100.f), FMath::FloorToInt(Spot.Z / 100.f)));
	const bool bDemon = IsUnderground();
	static const EBody SurfaceBrutes[] = { EBody::Rampage, EBody::Grux, EBody::Kwang, EBody::Greystone };
	static const EBody SurfaceCasters[] = { EBody::Minion, EBody::Sparrow, EBody::Shinbi };
	static const EBody DemonBrutes[] = { EBody::Rampage, EBody::Grux };
	const EBody Brute = bDemon ? DemonBrutes[Seed % UE_ARRAY_COUNT(DemonBrutes)] : SurfaceBrutes[Seed % UE_ARRAY_COUNT(SurfaceBrutes)];
	const EBody Caller = bDemon ? EBody::Countess : SurfaceCasters[(Seed / 7) % UE_ARRAY_COUNT(SurfaceCasters)];
	// Rampage and Grux are huge; the others stand at about player size.
	auto BruteScale = [](EBody B) { return (B == EBody::Rampage || B == EBody::Grux) ? 0.75f : 0.95f; };
	SnowmanVisuals::ApplyBody(BruteBody, Brute, BruteScale(Brute), 0.f);
	SnowmanVisuals::ApplyBody(CallerBody, Caller, Caller == EBody::Minion ? 1.1f : 1.f, 0.f);
	for (USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
	{
		if (Body) Body->SetRelativeScale3D(Body->GetRelativeScale3D() * SnowmanVisuals::DuelBodyScale);
	}
	const FLinearColor Ember(1.f, 0.22f, 0.04f);
	BruteGlow->SetLightColor(bDemon ? Ember : SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone));
	CallerGlow->SetLightColor(bDemon ? Ember : SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm));
	SnowmanVisuals::AttachWeapon(BruteBody, GetWeapon(0), SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone));
	SnowmanVisuals::AttachWeapon(CallerBody, GetWeapon(1), SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm));
	BuildCircle();

	Ring->OnComponentBeginOverlap.AddDynamic(this, &AEncounterActor::OnRingOverlap);
	Ring->OnComponentEndOverlap.AddDynamic(this, &AEncounterActor::OnRingEndOverlap);
}

TArray<SnowmanDuel::Combatant> AEncounterActor::MakeEnemies() const
{
	return { SnowmanDuel::MakeRimebornBrute(), SnowmanDuel::MakeHollowStormcaller() };
}

USkeletalMeshComponent* AEncounterActor::GetFigure(int32 EnemyIndex) const
{
	return EnemyIndex == 0 ? BruteBody.Get() : EnemyIndex == 1 ? CallerBody.Get() : nullptr;
}

FTransform AEncounterActor::GetPlayerDuelSpot() const
{
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	return FTransform(Forward.Rotation(), GetActorLocation() + Forward * PlayerLineX);
}

void AEncounterActor::ResetFigures()
{
	SnowmanVisuals::ResetToLocomotion(BruteBody);
	SnowmanVisuals::ResetToLocomotion(CallerBody);
}

SnowmanVisuals::EWeapon AEncounterActor::GetWeapon(int32 EnemyIndex) const
{
	// Everyone casts with a wand; the stormcaller's is a fancier one.
	return EnemyIndex == 0 ? SnowmanVisuals::EWeapon::Common : SnowmanVisuals::EWeapon::Legendary;
}

UStaticMeshComponent* AEncounterActor::CirclePart(USceneComponent* Parent, const FVector& Loc, float Yaw, const FVector& Scale, const FLinearColor& Color, float Strength)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
	M->SetStaticMesh(SnowmanVisuals::ShapeMesh(SnowmanVisuals::EShape::Cube));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetupAttachment(Parent);
	M->SetRelativeLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
	M->SetRelativeScale3D(Scale);
	UMaterialInstanceDynamic* Mat = SnowmanVisuals::MakeGlow(this, Color, Strength * CircleGlow);
	M->SetMaterial(0, Mat);
	M->RegisterComponent();
	CircleMats.Add(Mat);
	CircleBaseStrength.Add(Strength);
	return M;
}

void AEncounterActor::BuildCircle()
{
	// The duel circle: two rings, a slowly turning band of runes, a star in the
	// middle and a small ring under each fighter's spot. All flat glowing bars.
	const float CenterX = (EnemyLineX + PlayerLineX) * 0.5f;
	CircleRoot = NewObject<USceneComponent>(this);
	CircleRoot->SetupAttachment(Ring);
	CircleRoot->SetRelativeLocation(FVector(CenterX, 0.f, 2.f));
	CircleRoot->RegisterComponent();
	RuneRing = NewObject<USceneComponent>(this);
	RuneRing->SetupAttachment(CircleRoot);
	RuneRing->RegisterComponent();

	const FLinearColor Ice(0.45f, 0.75f, 1.f);
	const FLinearColor Pale(0.8f, 0.9f, 1.f);
	auto RingOf = [&](USceneComponent* Parent, const FVector& Center, float Radius, int32 Pieces, float Width, const FLinearColor& Color, float Strength)
	{
		const float Seg = 2.f * PI * Radius / Pieces;
		for (int32 i = 0; i < Pieces; ++i)
		{
			const float A = 2.f * PI * i / Pieces;
			CirclePart(Parent, Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f), FMath::RadiansToDegrees(A) + 90.f,
				FVector(Seg / 100.f * 1.04f, Width, 0.02f), Color, Strength);
		}
	};
	RingOf(CircleRoot, FVector::ZeroVector, 925.f, 138, 0.09f, Ice, 3.f);
	RingOf(CircleRoot, FVector::ZeroVector, 825.f, 112, 0.04f, Pale, 2.f);
	for (int32 i = 0; i < 16; ++i)
	{
		const float A = 2.f * PI * i / 16;
		CirclePart(RuneRing, FVector(FMath::Cos(A) * 875.f, FMath::Sin(A) * 875.f, 0.f), FMath::RadiansToDegrees(A) + 45.f,
			FVector(0.2f, 0.2f, 0.02f), Pale, 4.f);
	}
	// Six-pointed star: two triangles.
	for (int32 t = 0; t < 2; ++t)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const float A0 = FMath::DegreesToRadians(90.f + t * 60.f + k * 120.f);
			const float A1 = FMath::DegreesToRadians(90.f + t * 60.f + (k + 1) * 120.f);
			const FVector V0(FMath::Cos(A0) * 350.f, FMath::Sin(A0) * 350.f, 0.f);
			const FVector V1(FMath::Cos(A1) * 350.f, FMath::Sin(A1) * 350.f, 0.f);
			CirclePart(RuneRing, (V0 + V1) * 0.5f, (V1 - V0).Rotation().Yaw, FVector(FVector::Dist(V0, V1) / 100.f, 0.04f, 0.02f), Ice, 2.f);
		}
	}
	// Fighter spots, in each side's class color.
	RingOf(CircleRoot, FVector(PlayerLineX - CenterX, 0.f, 1.f), 80.f, 20, 0.05f, SnowmanVisuals::ElementColor(SnowmanDuel::Element::Fire), 4.f);
	RingOf(CircleRoot, FVector(EnemyLineX - CenterX, -175.f, 1.f), 80.f, 20, 0.05f, SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone), 4.f);
	RingOf(CircleRoot, FVector(EnemyLineX - CenterX, 175.f, 1.f), 80.f, 20, 0.05f, SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm), 4.f);
}

void AEncounterActor::SetDueling(bool bOn)
{
	CircleTarget = bOn ? 1.6f : 0.5f;
}

void AEncounterActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (RuneRing)
	{
		RuneRing->AddRelativeRotation(FRotator(0.f, (CircleTarget > 1.f ? 14.f : 5.f) * DeltaSeconds, 0.f));
	}
	if (!FMath::IsNearlyEqual(CircleGlow, CircleTarget, 0.01f))
	{
		CircleGlow = FMath::FInterpTo(CircleGlow, CircleTarget, DeltaSeconds, 2.5f);
		for (int32 i = 0; i < CircleMats.Num(); ++i)
		{
			SnowmanVisuals::SetGlow(CircleMats[i], CircleBaseStrength[i] * CircleGlow);
		}
	}
}

void AEncounterActor::Cooldown(float Seconds)
{
	IgnoreUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

void AEncounterActor::IgnoreUntilPlayerLeaves()
{
	bWaitForExit = true;
}

void AEncounterActor::OnRingEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (bWaitForExit && Pawn && Pawn->IsPlayerControlled())
	{
		// Out of the ring: a short grace, then walking back in starts a duel again.
		bWaitForExit = false;
		Cooldown(2.f);
	}
}

void AEncounterActor::OnRingOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (bWaitForExit || GetWorld()->GetTimeSeconds() < IgnoreUntil)
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (ASnowmanPlayerController* PC = Pawn ? Cast<ASnowmanPlayerController>(Pawn->GetController()) : nullptr)
	{
		PC->StartDuel(this);
	}
}

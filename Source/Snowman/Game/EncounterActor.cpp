#include "EncounterActor.h"

#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "SnowmanPlayerController.h"
#include "SnowmanVisuals.h"

namespace
{
constexpr float EnemyLineX = 260.f;   // enemies stand this far ahead of the ring center
constexpr float PlayerLineX = -360.f; // the player stands this far behind it
}

AEncounterActor::AEncounterActor()
{
	PrimaryActorTick.bCanEverTick = false;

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
	BruteBody = MakeFigure(TEXT("BruteBody"), -140.f);
	CallerBody = MakeFigure(TEXT("CallerBody"), 140.f);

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

	// Ogre brute and elf stormcaller (cosmetic races, same as players get).
	SnowmanVisuals::ApplyRace(BruteBody, SnowmanVisuals::ERace::Ogre, 0.f);
	SnowmanVisuals::ApplyRace(CallerBody, SnowmanVisuals::ERace::Elf, 0.f);
	BruteGlow->SetLightColor(SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone));
	CallerGlow->SetLightColor(SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm));

	Ring->OnComponentBeginOverlap.AddDynamic(this, &AEncounterActor::OnRingOverlap);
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

void AEncounterActor::Cooldown(float Seconds)
{
	IgnoreUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

void AEncounterActor::OnRingOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (GetWorld()->GetTimeSeconds() < IgnoreUntil)
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (ASnowmanPlayerController* PC = Pawn ? Cast<ASnowmanPlayerController>(Pawn->GetController()) : nullptr)
	{
		PC->StartDuel(this);
	}
}

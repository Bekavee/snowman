#include "LootDrop.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "InteractionSystem.h"
#include "Looting.h"
#include "SnowmanPlayerController.h"
#include "SnowmanVisuals.h"

namespace
{
constexpr float FlightSeconds = 0.6f;
}

ALootDrop::ALootDrop()
{
	Reach = 200.f;
	GroundOffset = 18.f;

	Item = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Item"));
	Item->SetupAttachment(Root);
	Item->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	Beam = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Beam"));
	Beam->SetupAttachment(Root);
	Beam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Beam->SetCastShadow(false);

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetRelativeLocation(FVector(0.f, 0.f, 40.f));
	Light->SetCastShadows(false);
	Light->SetAttenuationRadius(300.f);

	NameTag->SetRelativeLocation(FVector(0.f, 0.f, 70.f));
	NameTag->SetWorldSize(18.f);
}

void ALootDrop::Init(const SnowmanLoot::Drop& InDrop)
{
	using namespace SnowmanVisuals;
	Drop = InDrop;
	const FLinearColor Color = SnowmanInteract::DropColor(Drop);
	const bool bRelic = Drop.What == SnowmanLoot::Drop::Kind::Gear && Drop.Rank == SnowmanLoot::Tier::Relic;
	const bool bLegendary = Drop.What == SnowmanLoot::Drop::Kind::Gear && Drop.Rank == SnowmanLoot::Tier::Legendary;

	// The thing itself: a coin stack, a rolled scroll, or a gear bundle.
	switch (Drop.What)
	{
	case SnowmanLoot::Drop::Kind::Gold:
		Item->SetStaticMesh(ShapeMesh(EShape::Cylinder));
		Item->SetRelativeScale3D(FVector(0.28f, 0.28f, 0.1f));
		Item->SetMaterial(0, MakeSolid(this, SnowmanInteract::GoldColor()));
		break;
	case SnowmanLoot::Drop::Kind::Spell:
		Item->SetStaticMesh(ShapeMesh(EShape::Cylinder));
		Item->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
		Item->SetRelativeScale3D(FVector(0.12f, 0.12f, 0.4f));
		Item->SetMaterial(0, MakeSolid(this, FLinearColor(0.93f, 0.86f, 0.68f)));
		break;
	default:
		Item->SetStaticMesh(ShapeMesh(EShape::Cube));
		Item->SetRelativeRotation(FRotator(0.f, 30.f, 45.f));
		Item->SetRelativeScale3D(FVector(0.26f));
		Item->SetMaterial(0, MakeGlow(this, Color, bRelic ? 6.f : bLegendary ? 4.f : 1.5f));
		break;
	}

	// Beam: taller and brighter for better loot, so you can spot a Relic across a field.
	const float BeamHeight = bRelic ? 18.f : bLegendary ? 9.f : 2.5f;
	Beam->SetStaticMesh(ShapeMesh(EShape::Cylinder));
	Beam->SetRelativeScale3D(FVector(bRelic ? 0.14f : 0.08f, bRelic ? 0.14f : 0.08f, BeamHeight));
	Beam->SetRelativeLocation(FVector(0.f, 0.f, BeamHeight * 50.f));
	Beam->SetMaterial(0, MakeGlow(this, Color, bRelic ? 3.f : 1.2f));

	Light->SetLightColor(Color);
	Light->SetIntensity(bRelic ? 9000.f : bLegendary ? 5000.f : 1500.f);

	NameTag->SetText(FText::FromString(SnowmanInteract::DropName(Drop)));
	NameTag->SetTextRenderColor(Color.ToFColor(true));
}

FVector ALootDrop::GroundAt(const FVector& Where) const
{
	FCollisionQueryParams Params(TEXT("LootGround"), true, this);
	FHitResult Hit;
	FVector Start(Where.X, Where.Y, 200000.f);
	for (int32 Try = 0; Try < 6; ++Try)
	{
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, FVector(Where.X, Where.Y, -200000.f), ECC_WorldStatic, Params))
		{
			return Where;
		}
		AActor* HitActor = Hit.GetActor();
		if (HitActor && (HitActor->IsA<APawn>() || HitActor->IsA<AInteractable>()))
		{
			Params.AddIgnoredActor(HitActor);
			continue;
		}
		return Hit.ImpactPoint + FVector(0.f, 0.f, GroundOffset);
	}
	return Where;
}

void ALootDrop::Launch(const FVector& Land, float Delay)
{
	bSnapToGround = false;
	bFlying = true;
	FlightDelay = Delay;
	FlightTime = 0.f;
	FlightFrom = GetActorLocation();
	FlightTo = GroundAt(Land);
	SetActorHiddenInGame(Delay > 0.f);
}

FString ALootDrop::GetPrompt() const
{
	return bFlying ? FString() : FString::Printf(TEXT("Pick up %s"), *SnowmanInteract::DropName(Drop));
}

void ALootDrop::Interact(ASnowmanPlayerController* User)
{
	if (!User || bFlying)
	{
		return;
	}
	const FString Line = SnowmanInteract::GiveDrop(User->GetProfile(), Drop);
	if (FInteractor* Interactor = User->GetInteractor())
	{
		Interactor->Toast(Line, SnowmanInteract::DropColor(Drop));
	}
	SnowmanVisuals::Burst(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 30.f), SnowmanInteract::DropColor(Drop), false);
	Destroy();
}

void ALootDrop::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (bFlying)
	{
		if (FlightDelay > 0.f)
		{
			FlightDelay -= DeltaSeconds;
			if (FlightDelay <= 0.f)
			{
				SetActorHiddenInGame(false);
			}
			return;
		}
		FlightTime += DeltaSeconds;
		const float T = FMath::Clamp(FlightTime / FlightSeconds, 0.f, 1.f);
		FVector P = FMath::Lerp(FlightFrom, FlightTo, T);
		P.Z += FMath::Sin(T * PI) * 180.f;
		SetActorLocation(P);
		if (T >= 1.f)
		{
			bFlying = false;
		}
		return;
	}
	// Bob and spin a little so loot catches the eye.
	Item->SetRelativeLocation(FVector(0.f, 0.f, 6.f + FMath::Sin(Age * 2.5f) * 6.f));
	Item->AddRelativeRotation(FRotator(0.f, 60.f * DeltaSeconds, 0.f));
}

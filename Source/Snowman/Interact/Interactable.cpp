#include "Interactable.h"

#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

AInteractable::AInteractable()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	NameTag = CreateDefaultSubobject<UTextRenderComponent>(TEXT("NameTag"));
	NameTag->SetupAttachment(Root);
	NameTag->SetHorizontalAlignment(EHTA_Center);
	NameTag->SetVerticalAlignment(EVRTA_TextCenter);
	NameTag->SetWorldSize(22.f);
	NameTag->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AInteractable::BeginPlay()
{
	Super::BeginPlay();
	if (bSnapToGround)
	{
		bGrounded = SnapToGround();
	}
}

bool AInteractable::SnapToGround()
{
	// Start very high: terrain peaks reach about 1.6 km.
	const FVector At = GetActorLocation();
	const FVector Start(At.X, At.Y, 200000.f);
	const FVector End(At.X, At.Y, -200000.f);
	FCollisionQueryParams Params(TEXT("InteractableGround"), true, this);
	FHitResult Hit;
	// Skip pawns and other loot so things don't stack on each other's heads.
	for (int32 Try = 0; Try < 6; ++Try)
	{
		if (!GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
		{
			return false;
		}
		AActor* HitActor = Hit.GetActor();
		if (HitActor && (HitActor->IsA<APawn>() || HitActor->IsA<AInteractable>()))
		{
			Params.AddIgnoredActor(HitActor);
			continue;
		}
		SetActorLocation(Hit.ImpactPoint + FVector(0.f, 0.f, GroundOffset));
		return true;
	}
	return false;
}

void AInteractable::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bSnapToGround && !bGrounded && SnapTimeLeft > 0.f)
	{
		SnapTimeLeft -= DeltaSeconds;
		bGrounded = SnapToGround();
	}
	// Name faces the camera.
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - NameTag->GetComponentLocation();
			NameTag->SetWorldRotation(FRotator(0.f, ToCam.Rotation().Yaw, 0.f));
		}
	}
}

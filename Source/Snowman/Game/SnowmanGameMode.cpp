#include "SnowmanGameMode.h"

#include "EncounterActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "SnowmanCharacter.h"
#include "SnowmanPlayerController.h"

ASnowmanGameMode::ASnowmanGameMode()
{
	DefaultPawnClass = ASnowmanCharacter::StaticClass();
	PlayerControllerClass = ASnowmanPlayerController::StaticClass();
}

void ASnowmanGameMode::StartPlay()
{
	Super::StartPlay();

	FVector Origin = FVector(0.f, 0.f, 100.f);
	FRotator Facing = FRotator::ZeroRotator;
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		Origin = It->GetActorLocation();
		Facing = FRotator(0.f, It->GetActorRotation().Yaw, 0.f);
		break;
	}
	const FVector Ahead = Origin + Facing.Vector() * 1200.f;
	// Facing away from the player, so the enemies stand on the far side of the ring.
	GetWorld()->SpawnActor<AEncounterActor>(FVector(Ahead.X, Ahead.Y, Origin.Z), Facing);
}

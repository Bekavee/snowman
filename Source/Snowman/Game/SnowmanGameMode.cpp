#include "SnowmanGameMode.h"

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
	// The first encounter is placed by the player controller once a race is
	// picked, in front of wherever the player actually spawned.
}

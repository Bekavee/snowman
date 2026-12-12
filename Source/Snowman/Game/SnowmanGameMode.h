#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SnowmanGameMode.generated.h"

// Prototype game mode: our explorer pawn and controller, plus one enemy
// encounter placed in front of the player start.
UCLASS()
class ASnowmanGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASnowmanGameMode();

protected:
	virtual void StartPlay() override;
};

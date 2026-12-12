#pragma once

#include "CoreMinimal.h"
#include "SnowmanGameMode.h"
#include "SnowmanWorldGameMode.generated.h"

class ASnowmanTerrain;

// The duel prototype's game mode, dropped into the open world terrain instead
// of the flat template floor. Launch with
//   ?game=/Script/Snowman.SnowmanWorldGameMode
// after the map name. Press F to toggle a fast fly mode for looking around
// (stand-in for flying mounts): Space up, Left Ctrl down, Shift faster.
// Weather (ASnowmanWeather) changes on its own; N skips to the next weather.
UCLASS()
class ASnowmanWorldGameMode : public ASnowmanGameMode
{
	GENERATED_BODY()

public:
	ASnowmanWorldGameMode();
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void StartPlay() override;

private:
	void ClearTemplateFloor();
	void TuneSkyAndFog();
	void PlacePlayers();

	UPROPERTY()
	TObjectPtr<ASnowmanTerrain> Terrain;

	bool bFlying = false;
	float PlacedTime = -1.f;
};

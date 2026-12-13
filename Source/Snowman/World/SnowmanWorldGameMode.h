#pragma once

#include "CoreMinimal.h"
#include "SnowmanGameMode.h"
#include "SWorldNav.h"
#include "SnowmanWorldGameMode.generated.h"

class ASnowmanTerrain;

// The duel prototype's game mode, dropped into the open world terrain instead
// of the flat template floor. Launch with
//   ?game=/Script/Snowman.SnowmanWorldGameMode
// after the map name. Press F to toggle a fast fly mode for looking around
// (stand-in for flying mounts): Space up, Left Ctrl down, Shift faster.
// Weather (ASnowmanWeather) changes on its own; N skips to the next weather.
// A compass, on-screen markers and edge arrows point to the cave, the floating
// island and the start camp; a tall beam of light marks the cave mouth.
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
	void SetupNavigation();
	void UpdateNavigation(APlayerController* PC, bool bHide);
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	struct FPlace
	{
		FString Label;
		FVector Where;
		FLinearColor Color;
		bool bUnderground = false; // shown only when you're underground (and vice versa)
	};
	TArray<FPlace> Places;
	TSharedPtr<FNavState> Nav;
	TSharedPtr<SWorldNav> NavWidget;

	UPROPERTY()
	TObjectPtr<ASnowmanTerrain> Terrain;

	bool bFlying = false;
	bool bWasAboveGround = true;   // last tick, for catching fast flight that tunnels into the ground
	float FlyScale = 3.f;          // Branden: fly 3x the original; -FlyScale=N to tune
	float PlacedTime = -1.f;
};

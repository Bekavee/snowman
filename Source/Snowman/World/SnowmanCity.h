#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanCity.generated.h"

class ASnowmanTerrain;
class UInstancedStaticMeshComponent;

// The city hub on its plateau north-east of the start: a ring wall with towers
// and a gate facing the start camp, a keep, streets of timber-and-plaster
// houses, and a cobbled plaza with a dueling arena in the middle. Built from
// basic shapes with world-aligned CC0 textures (Poly Haven) until real
// building models are in.
UCLASS()
class ASnowmanCity : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanCity();
	void Build(const ASnowmanTerrain& Terrain);

	// Where street lamps and arena braziers go (ground points, cm), for the lights.
	const TArray<FVector>& GetLampSpots() const { return LampSpots; }
	const TArray<FVector>& GetBrazierSpots() const { return BrazierSpots; }
	FVector GetArenaCenter() const { return ArenaCenter; }

private:
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;

	TArray<FVector> LampSpots;
	TArray<FVector> BrazierSpots;
	FVector ArenaCenter = FVector::ZeroVector;
};

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanScatter.generated.h"

class ASnowmanTerrain;
class UHierarchicalInstancedStaticMeshComponent;

// Scatters realistic nature models (CC0 Poly Haven trees, rocks, bushes, logs,
// imported by Tools/import_world_models.py) over the terrain: forests in the
// gloomy lowlands, rocks on slopes, undergrowth under the trees. Does nothing
// if the models haven't been imported yet.
UCLASS()
class ASnowmanScatter : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanScatter();
	void Build(const ASnowmanTerrain& Terrain);

private:
	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> ScatterLayers;
};

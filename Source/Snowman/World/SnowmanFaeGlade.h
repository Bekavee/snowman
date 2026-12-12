#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanFaeGlade.generated.h"

class ASnowmanTerrain;
class UInstancedStaticMeshComponent;
class UPointLightComponent;

// The Fairy Glade in the far north valley: glowing mushrooms, giant blossoms,
// blue crystals and a ring of standing stones, with fairies trapped in cages
// (free them with E) guarded by fairy mobs. Basic shapes with glow materials
// until real models are in.
UCLASS()
class ASnowmanFaeGlade : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanFaeGlade();
	void Build(const ASnowmanTerrain& Terrain);

private:
	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> Lights;
};

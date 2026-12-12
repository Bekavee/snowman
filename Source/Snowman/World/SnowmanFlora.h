#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanFlora.generated.h"

class ASnowmanTerrain;
class UHierarchicalInstancedStaticMeshComponent;

// Plant life across the open world, built from basic shapes so it works
// without any imported models: pine forests (snow-tipped up high), broadleaf
// trees, bushes and grass clumps, and dead twisted trees in the Haunted Forest.
// The Poly Haven models (SnowmanScatter) add to it once they're imported.
UCLASS()
class ASnowmanFlora : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanFlora();
	void Build(const ASnowmanTerrain& Terrain);

private:
	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Parts;
};

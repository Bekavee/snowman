#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanScatter.generated.h"

class ASnowmanTerrain;
class UHierarchicalInstancedStaticMeshComponent;

// Scatters realistic nature models (CC0 Poly Haven trees, rocks, bushes, logs,
// imported by Tools/import_world_models.py) over the terrain: forests in the
// gloomy lowlands, rocks on slopes, undergrowth under the trees, and grass
// near paths and meadows. Fab packs listed in Content/World/FabFolders.txt are
// used too (and replace Poly Haven for their kinds). Does nothing without models.
UCLASS()
class ASnowmanScatter : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanScatter();
	void Build(const ASnowmanTerrain& Terrain);

	// Whether real meshes of a kind were found (tree, deadtree, snowtree, rock,
	// bush, debris, grass, deadgrass); the basic flora steps aside for them.
	static bool Has(const TCHAR* Kind) { return KindsFound.Contains(FString(Kind)); }

private:
	static TSet<FString> KindsFound;

	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> ScatterLayers;
};

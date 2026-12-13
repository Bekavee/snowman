#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanScatter.generated.h"

class ASnowmanTerrain;
class UHierarchicalInstancedStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
namespace terrain { class Generator; }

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

// Grass that only exists around the player: the map is cut into 12 m cells,
// each with its own fixed tufts (seeded by the cell), and only the cells within
// about 40 m of the player are drawn. Moving refreshes the ring a row at a
// time. Dense where you look, free everywhere else. Dead grass in the Haunted
// Forest, flowers mixed into the green.
UCLASS()
class ASnowmanGrassField : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanGrassField();
	void Init(const ASnowmanTerrain& Terrain, const TArray<UStaticMesh*>& InGreen, const TArray<UStaticMesh*>& InDead, const TArray<UStaticMesh*>& InFlowers);
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FTuft { int32 Layer; FTransform Xf; };
	const TArray<FTuft>& CellTufts(const FIntPoint& Cell);
	void Refresh(const FIntPoint& Center);

	const terrain::Generator* Gen = nullptr;
	double BaseZ = 0.0;
	int32 NumGreen = 0, NumDead = 0, NumFlowers = 0;
	TMap<FIntPoint, TArray<FTuft>> Cache;
	FIntPoint LastCenter = FIntPoint(MAX_int32, MAX_int32);

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> GrassLayers; // green, then dead, then flowers
};

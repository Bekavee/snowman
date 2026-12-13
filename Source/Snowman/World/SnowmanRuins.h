#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanRuins.generated.h"

class ASnowmanTerrain;
class UHierarchicalInstancedStaticMeshComponent;

// Broken ruins scattered over the world, thickest around the start camp:
// tumbled keeps, colonnades, lone arches, wall stubs, floor slabs and rubble,
// in stone (sandstone in the desert, black stone in the Haunted Forest).
// About half the sites hide a loot chest, and more chests are tucked away in
// quiet corners of the wilds. Basic shapes with the CC0 stone wall texture.
UCLASS()
class ASnowmanRuins : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanRuins();
	void Build(const ASnowmanTerrain& Terrain);

	// Ruin site centers (meters), for flora and encounters to keep clear of.
	static const TArray<FVector2D>& Sites() { return SiteList; }
	static bool NearSite(double X, double Y, double Pad);

private:
	static TArray<FVector2D> SiteList;

	UPROPERTY()
	TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Parts;
};

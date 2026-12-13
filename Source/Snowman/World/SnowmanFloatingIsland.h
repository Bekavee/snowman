#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanFloatingIsland.generated.h"

class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
namespace terrain { class Generator; }

// A floating island high above the land: a grassy, hilly top on a jagged rock
// underside, built at runtime like the terrain. Reachable with fly mode for now
// (later: flying mounts). A waterfall pours off its rim into a pond below.
UCLASS()
class ASnowmanFloatingIsland : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanFloatingIsland();

	// Radius and underside depth in meters. Gen supplies noise and ground colors.
	void Build(const terrain::Generator& Gen, UMaterialInterface* Material, float RadiusM = 420.f, float DepthM = 300.f);

private:
	// The lake on top, its stream to the rim, the waterfall and the pool on the
	// ground (positions in island-local meters; GroundBaseZ: terrain actor Z, cm).
	void BuildWaterfall(const terrain::Generator& Gen, const TArray<FVector>& StreamLocal, const FVector& LakeLocal, float LakeRadius, double GroundBaseZ);

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> FallParts;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;
};

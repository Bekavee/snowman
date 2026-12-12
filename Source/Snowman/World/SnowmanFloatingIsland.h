#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanFloatingIsland.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
namespace terrain { class Generator; }

// A floating island high above the land: a grassy, hilly top on a jagged rock
// underside, built at runtime like the terrain. Reachable with fly mode for now
// (later: flying mounts).
UCLASS()
class ASnowmanFloatingIsland : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanFloatingIsland();

	// Radius and underside depth in meters. Gen supplies noise and ground colors.
	void Build(const terrain::Generator& Gen, UMaterialInterface* Material, float RadiusM = 260.f, float DepthM = 230.f);

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;
};

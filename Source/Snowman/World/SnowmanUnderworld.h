#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanUnderworld.generated.h"

class UInstancedStaticMeshComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;
namespace terrain { class CaveLayout; class Generator; }

// The cave and the world underneath: a tunnel from a mountainside near the
// start that slopes down into a hellish cavern far below the surface: obsidian
// and ash split by lava cracks, glowing hellfire spikes and a lava lake.
UCLASS()
class ASnowmanUnderworld : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanUnderworld();

	void Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);

private:
	void BuildTunnel(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void BuildCavern(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void PlaceCrystalsAndLights(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void SpawnDemons(const terrain::CaveLayout& Cave);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> CrystalsCyan;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> CrystalsViolet;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Lake;
};

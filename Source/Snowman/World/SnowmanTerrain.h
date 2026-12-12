#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TerrainGen.h"
#include "CaveLayout.h"
#include "SnowmanTerrain.generated.h"

class UProceduralMeshComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTexture2D;

DECLARE_LOG_CATEGORY_EXTERN(LogSnowmanWorld, Log, All);

// First-pass open world ground: hills and mountain ranges everywhere, built at
// runtime from TerrainGen (plain C++) into chunked procedural mesh sections with
// painted vertex colors, plus a lake surface. Placeholder until we move to a
// real Landscape with World Partition.
UCLASS()
class ASnowmanTerrain : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanTerrain();

	// Builds the mesh. Seed and cell size come from -TerrainSeed= / -TerrainCell= when given.
	void Build();

	// Ground height in Unreal units (cm) at a world XY, from the generator.
	float GroundZ(float X, float Y) const;

	// Weather on the ground: 0..1 wetness (rain), 0..1 snow cover on flat ground
	// above SnowLineZ (world Z in cm).
	void SetWeatherLook(float Wetness, float SnowCover, float SnowLineZ);

	const terrain::Generator* GetGenerator() const { return Gen.Get(); }
	const terrain::CaveLayout* GetCave() const { return Cave.Get(); }
	UMaterialInterface* GetGroundMaterial() const;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Ground;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Water;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GroundMID;

	UPROPERTY()
	TArray<TObjectPtr<UTexture2D>> GroundTextures;

	TUniquePtr<terrain::Generator> Gen;
	TUniquePtr<terrain::CaveLayout> Cave;
	bool bBuilt = false;
};

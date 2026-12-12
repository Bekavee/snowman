#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanUnderworld.generated.h"

class ASnowmanHellCastle;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;
namespace terrain { class CaveLayout; class Generator; }

// The cave and the world underneath. A short cave on a mountainside near the
// start holds a portal; it drops you on the west side of a vast hellish cavern
// far below the surface (4.8 km across, the roof 500+ m up). A causeway lined
// with braziers crosses rivers and lakes of lava toward a giant castle on the
// far side, lava geysers erupt across the floor, lavafalls pour down the far
// wall behind the castle, and demons and ghouls roam the rock.
UCLASS()
class ASnowmanUnderworld : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanUnderworld();

	void Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);

	virtual void Tick(float DeltaSeconds) override;

private:
	void BuildCave(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void BuildCavern(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void CookCollision();
	void BuildLavafalls(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void PlaceRocksAndSpikes(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void PlaceGeysers(const terrain::CaveLayout& Cave);
	void PlaceBraziers(const terrain::CaveLayout& Cave);
	void PlacePortals(const terrain::Generator& Gen, const terrain::CaveLayout& Cave);
	void SpawnDemons(const terrain::CaveLayout& Cave);
	UPointLightComponent* AddLight(const FVector& AtMeters, const FLinearColor& Color, float Candelas, float RadiusMeters);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> SpikesOrange;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> SpikesRed;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Spires;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> GeyserBlobs;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> GeyserVents;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Pillars;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> BrazierFlames;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Lake;

	UPROPERTY()
	TObjectPtr<ASnowmanHellCastle> Castle;

	struct FGeyser
	{
		FVector Base;        // Unreal units, at the vent
		float Period = 16.f; // seconds between eruptions
		float Offset = 0.f;
		float Power = 45.f;  // launch speed, m/s
		TObjectPtr<UPointLightComponent> Light;
	};
	TArray<FGeyser> Geysers;
	TArray<FTransform> BlobTransforms;
	TArray<FTransform> FlameBase;
	TArray<TObjectPtr<UPointLightComponent>> FlameLights;
	float Clock = 0.f;
	bool bBlobsHidden = false;
	int32 Lights = 0;
	int32 CavernSections = 0; // sections 0..N-1 are cave rock with collision
	float LightBoost = 2.f; // -HellLight=N overrides (2 looked right on the PC)

	static constexpr int32 BlobsPerGeyser = 26;
};

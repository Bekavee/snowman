#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TerrainGen.h"
#include "SnowmanElfVillage.generated.h"

class ASnowmanTerrain;
class ASnowmanWeather;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;

// The elven village in Sunmeadow: colossal ancient trees with platforms ringed
// around their trunks, spiral stairs and rope bridges between them, pale marble
// domed pavilions, a glowing moonwell plaza ringed by arches, a fenced paddock
// for the unicorn steeds, and the trickster folk's round mushroom-capped huts at
// the edge. Gold and teal lanterns glow and light up at night. Built from basic
// shapes with world-aligned CC0 textures (Poly Haven) until real models are in.
// Creatures themselves come from the Bright-theme encounters.
UCLASS()
class ASnowmanElfVillage : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanElfVillage();

	void Build(const ASnowmanTerrain& Terrain, ASnowmanWeather* InWeather);
	virtual void Tick(float DeltaSeconds) override;

	// Village center in meters (Sunmeadow), and the radius it covers (meters).
	static FVector2D Center() { return FVector2D(terrain::ZoneLayout::ElfX, terrain::ZoneLayout::ElfY); }
	static constexpr double RadiusM = terrain::ZoneLayout::ElfR;

	// Ground points (cm) in the paddock and around the plaza where ambient
	// creatures (unicorn steeds, chimeras, trickster folk) could stand.
	const TArray<FVector>& GetCreatureSpots() const { return CreatureSpots; }

private:
	void AddLight(const FVector& At, const FLinearColor& Color, float Candelas, float Radius);
	void UpdateLights(float Night);

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GoldGlowMat;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> TealGlowMat;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> WaterGlowMat;

	struct FVillageLight
	{
		TObjectPtr<UPointLightComponent> Light;
		float Base = 0.f;
	};
	TArray<FVillageLight> VillageLights;

	TArray<FVector> CreatureSpots;
	TWeakObjectPtr<ASnowmanWeather> WeatherRef;
	float SinceUpdate = 0.f;
	float LastNight = -1.f;
};

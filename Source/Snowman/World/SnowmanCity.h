#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanCity.generated.h"

class ASnowmanTerrain;
class ASnowmanWeather;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;

// The capital, a walled rain city on its plateau north-east of the start, about
// 1.2 km across. A high outer wall with 4 gatehouses (the main gate faces the
// start camp) rings a lower town of timber-framed houses 2 to 3 floors high
// with lit windows, a market square on the main avenue and a fountain park.
// An inner wall holds the stone upper town: a castle with a great tower at the
// back, a cathedral, a mage tower, and the central plaza with the Grand Arena
// (a colosseum for player duels) and six open sparring rings around it.
// Built from basic shapes with world-aligned CC0 textures (Poly Haven) until
// real building models are in. Rain over it comes from ASnowmanWeather.
UCLASS()
class ASnowmanCity : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanCity();
	void Build(const ASnowmanTerrain& Terrain);
	// Windows and arcane lights glow brighter at night.
	void SetWeather(ASnowmanWeather* InWeather) { WeatherRef = InWeather; }
	virtual void Tick(float DeltaSeconds) override;

	// Street lamp spots (unused while lantern posts are off) and braziers (ground points, cm).
	const TArray<FVector>& GetLampSpots() const { return LampSpots; }
	const TArray<FVector>& GetBrazierSpots() const { return BrazierSpots; }
	// Center of the Grand Arena floor, and of each open sparring ring (cm).
	FVector GetArenaCenter() const { return ArenaCenter; }
	const TArray<FVector>& GetSparringRings() const { return SparringRings; }

private:
	void UpdateGlow(float Night);

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> WindowGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> ArcaneGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> WaterGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GoldGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> PaleGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> EmberGlow;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> PoolGlow;

	// Street lantern lights: full strength at night, faint by day.
	struct FLanternLight
	{
		TObjectPtr<UPointLightComponent> Light;
		float Base = 0.f;
	};
	TArray<FLanternLight> LanternLights;

	TArray<FVector> LampSpots;
	TArray<FVector> BrazierSpots;
	TArray<FVector> SparringRings;
	FVector ArenaCenter = FVector::ZeroVector;
	TWeakObjectPtr<ASnowmanWeather> WeatherRef;
	float SinceUpdate = 0.f;
	float LastNight = -1.f;
};

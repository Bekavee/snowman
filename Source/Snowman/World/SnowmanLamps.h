#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanLamps.generated.h"

class ASnowmanCity;
class ASnowmanTerrain;
class ASnowmanWeather;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;

// Night lighting for the open world: lantern posts along the roads, campfires
// at the start camp and in the haunted forest (with ghost-green lanterns), and
// the city's street lamps and arena braziers. They light up at dusk and their
// glow shows through the night mist (volumetric fog). Campfires flicker.
UCLASS()
class ASnowmanLamps : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanLamps();
	void Build(const ASnowmanTerrain& Terrain, const ASnowmanCity* City, ASnowmanWeather* Weather);
	virtual void Tick(float DeltaSeconds) override;

private:
	void AddLantern(const FVector& Ground, bool bGhost);
	bool bLanternsOn = false;
	void AddCampfire(const FVector& Ground, float Size = 1.f);

	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Posts;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Lanterns;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> GhostLanterns;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Logs;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Stones;
	UPROPERTY()
	TObjectPtr<UInstancedStaticMeshComponent> Flames;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> LanternMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> GhostMat;
	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> FlameMat;

	struct FLamp
	{
		TObjectPtr<UPointLightComponent> Light;
		float Base = 0.f;
		bool bFire = false;
		float Phase = 0.f;
		float Last = -1.f;
	};
	TArray<FLamp> Lamps;
	TArray<FTransform> FlameBase;
	TWeakObjectPtr<ASnowmanWeather> Weather;
	const ASnowmanTerrain* TerrainRef = nullptr;
	float Time = 0.f;
};

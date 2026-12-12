#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanTemple.generated.h"

class ASnowmanTerrain;
class UInstancedStaticMeshComponent;
class UPointLightComponent;

// The desert temple (see terrain::TempleLayout): a stepped sandstone temple on
// a platform with a columned porch and front stairs, a torch-lit hall with a
// boss fight inside, and a ramp from the back of the hall down to a secret
// treasure lair under the sand with its own boss. Built from basic shapes with
// world-aligned CC0 textures until real models are in.
UCLASS()
class ASnowmanTemple : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanTemple();
	void Build(const ASnowmanTerrain& Terrain);
	virtual void Tick(float DeltaSeconds) override;

	// Boss duel spots (ground points, cm).
	FVector GetHallBossSpot() const { return HallBoss; }
	FVector GetLairBossSpot() const { return LairBoss; }

private:
	struct FFlame
	{
		TObjectPtr<UPointLightComponent> Light;
		float Base = 10.f;
		float Phase = 0.f;
	};

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> Lights;

	TArray<FFlame> Flames;
	FVector HallBoss = FVector::ZeroVector;
	FVector LairBoss = FVector::ZeroVector;
	float Clock = 0.f;
};

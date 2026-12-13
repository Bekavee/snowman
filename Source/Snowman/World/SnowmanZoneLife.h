#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanZoneLife.generated.h"

class ASnowmanTerrain;
class UAnimationAsset;
class USkeletalMeshComponent;

// Creatures that live in each zone of the open world: themed duel encounters
// in the Haunted Forest, Sunmeadow and the wilds, and the drake perched on
// Wyvern Peak with its boss fight beside it.
UCLASS()
class ASnowmanZoneLife : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanZoneLife();

	void Build(const ASnowmanTerrain& Terrain);

private:
	void SpawnZoneEncounters(const ASnowmanTerrain& Terrain);
	void SpawnWyvern(const ASnowmanTerrain& Terrain);
	void SpawnIslandEncounters();
	void Roar();
	void BackToIdle();

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Wyvern;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> IdleAnim;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> RoarAnim;

	FTimerHandle RoarTimer;
};

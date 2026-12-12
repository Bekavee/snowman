#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DuelCore.h"
#include "EncounterActor.generated.h"

class UPointLightComponent;
class USkeletalMeshComponent;
class USphereComponent;
class UTextRenderComponent;

// A group of enemies standing in the world. Walking into its ring starts a duel,
// and the duel plays out right here, with the enemies on the far side of the ring.
UCLASS()
class AEncounterActor : public AActor
{
	GENERATED_BODY()

public:
	AEncounterActor();

	// The enemies this encounter puts in the duel, in the same order as GetFigure.
	TArray<SnowmanDuel::Combatant> MakeEnemies() const;

	// The body of the Nth enemy (0-based), for animations and effects.
	USkeletalMeshComponent* GetFigure(int32 EnemyIndex) const;

	// Where the player stands during the duel, facing the enemies.
	FTransform GetPlayerDuelSpot() const;

	// Put everyone back on their feet after a lost duel.
	void ResetFigures();

	// After a lost duel the encounter ignores the player for a moment.
	void Cooldown(float Seconds);

protected:
	virtual void BeginPlay() override;

private:
	UFUNCTION()
	void OnRingOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Ring;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> BruteBody;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> CallerBody;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> BruteGlow;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> CallerGlow;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UTextRenderComponent> Label;

	float IgnoreUntil = 0.f;
};

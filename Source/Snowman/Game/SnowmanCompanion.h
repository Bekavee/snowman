// A small minion that follows the player around the world (Branden: "a little
// minion going"). Cosmetic for now: it trots after you, idles when you stop,
// and stays out of duels. Uses Epic's free Paragon Minion body.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanCompanion.generated.h"

class USkeletalMeshComponent;
class UAnimationAsset;

UCLASS()
class ASnowmanCompanion : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanCompanion();
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> IdleAnim;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> RunAnim;

	bool bRunning = false;
	float Yaw = 0.f;
};

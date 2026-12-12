#pragma once

#include "CoreMinimal.h"
#include "Interactable.h"
#include "FairyCage.generated.h"

class UMaterialInterface;
class UPointLightComponent;
class UStaticMeshComponent;

// An iron cage in the Fairy Glade with a glowing fairy trapped inside. Walk up
// and press E to break the lock: the bars drop and the fairy spirals up and
// away. Guards (fairy mobs) stand nearby.
UCLASS()
class AFairyCage : public AInteractable
{
	GENERATED_BODY()

public:
	AFairyCage();

	virtual FString GetPrompt() const override;
	virtual void Interact(ASnowmanPlayerController* User) override;
	virtual FVector GetFocusPoint() const override { return GetActorLocation() + FVector(0.f, 0.f, 120.f); }
	virtual void Tick(float DeltaSeconds) override;

	// The fairy's glow color (set before BeginPlay).
	FLinearColor FairyColor = FLinearColor(1.f, 0.45f, 0.9f);

	static int32 GetFreedCount() { return FreedCount; }
	static int32 GetCageCount() { return CageCount; }

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Bars;

	UPROPERTY()
	TObjectPtr<USceneComponent> Fairy;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> FairyBody;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Wings;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> FairyLight;

	bool bFreed = false;
	float Clock = 0.f;
	float FreedAt = 0.f;

	static int32 FreedCount;
	static int32 CageCount;
};

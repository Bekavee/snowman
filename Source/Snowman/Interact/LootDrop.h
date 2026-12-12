// One piece of loot lying on the ground: gold, a gear piece or a spell scroll.
// A colored beam shows its tier from far away (Relic beams are tall and orange).
// Press E next to it to pick it up into your backpack.
#pragma once

#include "CoreMinimal.h"
#include "Interactable.h"
#include "LootTable.h"
#include "LootDrop.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

UCLASS()
class ALootDrop : public AInteractable
{
	GENERATED_BODY()

public:
	ALootDrop();

	void Init(const SnowmanLoot::Drop& InDrop);
	// Fly in an arc from where it spawned to Land (snapped to the ground), after Delay seconds.
	void Launch(const FVector& Land, float Delay);

	virtual FString GetPrompt() const override;
	virtual void Interact(ASnowmanPlayerController* User) override;
	virtual FVector GetFocusPoint() const override { return GetActorLocation() + FVector(0.f, 0.f, 20.f); }
	virtual void Tick(float DeltaSeconds) override;

private:
	FVector GroundAt(const FVector& Where) const;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Item;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Beam;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	SnowmanLoot::Drop Drop;
	bool bFlying = false;
	float FlightDelay = 0.f;
	float FlightTime = 0.f;
	FVector FlightFrom = FVector::ZeroVector;
	FVector FlightTo = FVector::ZeroVector;
	float Age = 0.f;
};

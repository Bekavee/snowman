// Anything in the world you can use with the interact key (E): loot on the
// ground, chests, people. The player's FInteractor finds the nearest one in
// front of you and shows its prompt.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Interactable.generated.h"

class ASnowmanPlayerController;
class UTextRenderComponent;

UCLASS(Abstract)
class AInteractable : public AActor
{
	GENERATED_BODY()

public:
	AInteractable();

	// What the prompt says after "E", e.g. "Open Wooden Chest". Empty = can't use right now.
	virtual FString GetPrompt() const { return FString(); }
	virtual void Interact(ASnowmanPlayerController* User) {}
	// How close you need to be (cm, measured flat).
	float GetReach() const { return Reach; }
	// Where the prompt measures from and where the name floats.
	virtual FVector GetFocusPoint() const { return GetActorLocation() + FVector(0.f, 0.f, 50.f); }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

	// Drop onto whatever is below (terrain or floor). Called on BeginPlay and
	// again for a few seconds in case the ground streams in late.
	bool SnapToGround();

	// The floating name over the thing; turns to face the camera.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UTextRenderComponent> NameTag;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	float Reach = 260.f;
	float GroundOffset = 0.f; // added above the ground hit
	bool bSnapToGround = true;

private:
	float SnapTimeLeft = 3.f;
	bool bGrounded = false;
};

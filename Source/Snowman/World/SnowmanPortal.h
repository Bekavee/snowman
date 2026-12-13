#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanPortal.generated.h"

class UBoxComponent;
class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UPrimitiveComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;

// A standing ring of glowing stone with a swirling sheet of light inside it.
// Walk into it and you're moved to its destination (the cave portal drops you
// into the underworld; the one there brings you back up).
UCLASS()
class ASnowmanPortal : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanPortal();

	// Faces along the actor's forward vector. Destination is in Unreal units.
	void Setup(const FLinearColor& Color, const FVector& InDestination, float InDestinationYaw, float RadiusMeters = 7.f);

	virtual void Tick(float DeltaSeconds) override;

private:
	UFUNCTION()
	void OnEnter(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Frame;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Sheet;

	// Swirl: a pivot facing forward, with two spiral vortex layers spinning
	// opposite ways in front of a dark well, and embers drifting into it.
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USceneComponent> VortexPivot;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> VortexA;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> VortexB;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Embers;

	TArray<FTransform> EmberT;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UBoxComponent> Trigger;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	FVector Destination = FVector::ZeroVector;
	float DestinationYaw = 0.f;
	float Radius = 7.f;
	float Clock = 0.f;
	float BaseIntensity = 0.f;
};

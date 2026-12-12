#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanHellCastle.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UProceduralMeshComponent;

// The giant hellish castle at the far end of the underworld cavern: black
// basalt curtain walls with spiked battlements, eight towers, a gatehouse that
// faces the arrival portal, and a stepped keep with a central spire hundreds
// of meters tall. Windows burn orange, lava pours down the keep into the moat,
// and fires roar on the towers so it reads from kilometers away.
UCLASS()
class ASnowmanHellCastle : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanHellCastle();

	// Center of the castle on the ground (meters), and the ground height there.
	void Build(double CenterX, double CenterY, double GroundZ);

	// Where the gate opens (meters, on the ground) and where the keep door is.
	FVector GateSpot() const { return Gate; }
	FVector KeepDoorSpot() const { return KeepDoor; }

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UProceduralMeshComponent> Mesh;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UInstancedStaticMeshComponent> Flames;

	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> FireLights;

	TArray<FTransform> FlameBase;
	TArray<float> FireBaseIntensity;
	FVector Gate = FVector::ZeroVector;
	FVector KeepDoor = FVector::ZeroVector;
	float Clock = 0.f;
};

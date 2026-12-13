#pragma once

#include "CoreMinimal.h"
#include "Interactable.h"
#include "FaePortal.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

UENUM()
enum class EFaePortalKind : uint8
{
	RuneStone, // a rune pillar in the Fairy Glade: press E to wake the gate
	Gate,      // the shimmering gate at the glade's heart: press E to step through to the boss hall
	Return,    // the gate inside the boss hall: press E to go back to the glade
};

// The way into the Fae Queen's hall: touch any rune pillar around the glade's
// heart, the gate opens in the middle of the ring, step through to the hall
// floating high above the glade, where the boss waits. A return gate in the
// hall brings you back.
UCLASS()
class AFaePortal : public AInteractable
{
	GENERATED_BODY()

public:
	AFaePortal();

	// Set before FinishSpawning.
	EFaePortalKind Kind = EFaePortalKind::RuneStone;
	// Gate and Return: where stepping through puts you (world cm) and which way you face.
	FVector Destination = FVector::ZeroVector;
	float DestinationYaw = 0.f;
	// RuneStone: the gate it opens.
	UPROPERTY()
	TObjectPtr<AFaePortal> GateToOpen;

	void Open();
	bool IsOpen() const { return bOpen; }

	virtual FString GetPrompt() const override;
	virtual void Interact(ASnowmanPlayerController* User) override;
	virtual FVector GetFocusPoint() const override;
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void ShowKind();

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Pillar;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Rune;
	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Disc;
	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Sparks;
	UPROPERTY()
	TObjectPtr<UPointLightComponent> Light;

	bool bOpen = false;
	float Clock = 0.f;
};

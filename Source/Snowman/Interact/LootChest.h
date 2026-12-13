// A treasure chest. Press E to open it: the lid swings up, it glows, and its
// loot spills out onto the ground around it for you to pick up.
#pragma once

#include "CoreMinimal.h"
#include "Interactable.h"
#include "LootChest.generated.h"

class UPointLightComponent;
class UStaticMeshComponent;

UENUM()
enum class EChestKind : uint8 { Wooden, Gilded, Ancient, Armory }; // Ancient: test chest with the Cinderheart Relic; Armory: every armor piece (spawn camp)

UCLASS()
class ALootChest : public AInteractable
{
	GENERATED_BODY()

public:
	ALootChest();

	void SetKind(EChestKind InKind);

	virtual FString GetPrompt() const override;
	virtual void Interact(ASnowmanPlayerController* User) override;
	virtual FVector GetFocusPoint() const override { return GetActorLocation() + FVector(0.f, 0.f, 40.f); }
	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void Build();
	FString ChestName() const;

	UPROPERTY()
	TObjectPtr<USceneComponent> LidHinge;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Glow;

	EChestKind Kind = EChestKind::Wooden;
	bool bOpened = false;
	bool bSpilled = false;
	float OpenTime = 0.f;
	bool bBuilt = false;
};

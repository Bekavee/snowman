// A person in the world you can talk to with E. Some are spell trainers who
// teach you new spells for gold; learned spells go into your collection, so
// you can put them in a deck from the backpack (B, Deck tab).
#pragma once

#include "CoreMinimal.h"
#include "Interactable.h"
#include "SnowmanVisuals.h"
#include "NpcActor.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UPointLightComponent;

struct FTrainerSpell
{
	FString CardId;
	int32 Price = 0;
};

struct FNpcInfo
{
	FString Name;
	FString Title;                // shown under the name, e.g. "Storm Trainer"
	SnowmanVisuals::ERace Race = SnowmanVisuals::ERace::Human;
	SnowmanVisuals::EWeapon Wand = SnowmanVisuals::EWeapon::Common;
	// Townsfolk: a chosen hero body, build and outfit instead of the race's body.
	bool bCustomBody = false;
	SnowmanVisuals::EBody Body = SnowmanVisuals::EBody::Greystone;
	FVector BodyScale = FVector(1.f);
	int32 Look = 0;               // SnowmanVisuals::ApplyLook variant, 0 = default outfit
	bool bWand = true;            // shopkeepers and elves don't need a wand in hand
	TArray<FString> Greeting;     // one paragraph per line; the window cycles through them with "Tell me more"
	TArray<FTrainerSpell> Teaches; // empty = not a trainer
	int32 GiftGold = 0;           // handed over once, the first time you talk
	FString GiftLine;             // what they say when handing it over
};

UCLASS()
class ANpcActor : public AInteractable
{
	GENERATED_BODY()

public:
	ANpcActor();

	void SetInfo(const FNpcInfo& InInfo);
	const FNpcInfo& GetInfo() const { return Info; }
	bool IsTrainer() const { return Info.Teaches.Num() > 0; }

	// Gives the one-time gift if it hasn't been given; returns the gold amount.
	int32 TakeGift();
	bool HasGift() const { return Info.GiftGold > 0 && !bGiftGiven; }

	virtual FString GetPrompt() const override;
	virtual void Interact(ASnowmanPlayerController* User) override;
	virtual FVector GetFocusPoint() const override { return GetActorLocation() + FVector(0.f, 0.f, 100.f); }
	virtual void Tick(float DeltaSeconds) override;

	// Turn to look at someone while talking.
	void FaceToward(const FVector& Where);

protected:
	virtual void BeginPlay() override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> MarkerLight;

	UPROPERTY()
	TObjectPtr<UStaticMeshComponent> Marker;

	FNpcInfo Info;
	bool bGiftGiven = false;
	float Age = 0.f;
	float TargetYaw = 0.f;
	bool bTurning = false;
};

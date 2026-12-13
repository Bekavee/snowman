#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SnowmanVisuals.h"
#include "SnowmanPlayerController.generated.h"

class ACameraActor;
class AStatusAura;
struct FPlayerProfile;
class AEncounterActor;
class FDuelSession;
class USkeletalMeshComponent;
namespace SnowmanDuel { struct DuelEvent; }
class SDuelWidget;
class SWidget;
class FInteractor;

// Switches between exploring and dueling, and owns the duel screen.
UCLASS()
class ASnowmanPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASnowmanPlayerController();

	void StartDuel(AEncounterActor* Encounter);
	bool IsInDuel() const { return Session.IsValid(); }

	// Called by the duel screen's Leave button once the duel is over.
	void LeaveDuel();
	// Leave mid-duel; the enemies don't pull you back until you walk out of the ring.
	void FleeDuel();

	// Shakes the duel camera; big spell impacts call this.
	void AddShake(float Amount);

	// What the player owns (gold, gear, spells). Loot and trainers add to it.
	FPlayerProfile& GetProfile() const { return *Profile; }
	TSharedPtr<FPlayerProfile> GetProfilePtr() const { return Profile; }
	// The interact key (E): loot, chests, NPCs. See Interact/.
	FInteractor* GetInteractor() const { return Interactor.Get(); }

protected:
	virtual void BeginPlay() override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void ShowScreen();
	void HideScreen();
	void SpawnNextEncounter(FVector Near);
	void StageDuel(AEncounterActor* Encounter);
	void OnDuelEvent(const SnowmanDuel::DuelEvent& E);
	USkeletalMeshComponent* FigureFor(int32 CombatantIndex) const;
	FVector ChestOf(int32 CombatantIndex) const;
	FVector FeetOf(int32 CombatantIndex) const;
	FVector CastPointOf(int32 CombatantIndex) const;
	SnowmanVisuals::EWeapon WeaponFor(int32 CombatantIndex) const;
	// Test: -AutoCast=card,card... plays those cards in order.
	void TickAutoCast();
	// Test: -WalkTest walks into the test encounter, flees, and walks back in.
	void TickWalkTest();
	TWeakObjectPtr<class AEncounterActor> TestEncounter;
	int32 WalkStage = 0;
	float WalkSince = 0.f;
	// Cloth and anim budget: every second, far bodies stop simulating cloth.
	void UpdateBodyBudget();
	float BodyBudgetAt = 0.f;
	float FrameSum = 0.f;
	float FrameWorst = 0.f;
	int32 FrameCount = 0;
	TArray<FString> AutoCastIds;
	int32 AutoCastNext = 0;
	int32 AutoCastRound = -1;
	void SpawnAuras();
	void UpdateHover();
	void SyncAura(int32 CombatantIndex);
	void ClearAuras();
	void ToggleBackpack();
	// Puts the profile's wand and armor on the player's body.
	void ApplyLoadout();
	void SpawnFirstEncounter();
	void ShowRacePicker();
	void HideRacePicker();

	TSharedPtr<FDuelSession> Session;
	TSharedPtr<SWidget> Screen;
	TSharedPtr<SWidget> RacePicker;
	TWeakObjectPtr<AEncounterActor> ActiveEncounter;
	TWeakObjectPtr<ACameraActor> DuelCamera;
	bool bDuelScaled = false;
	bool bFleeing = false; // player mesh enlarged for the duel ring
	uint32 DuelCount = 0;
	TArray<TWeakObjectPtr<AStatusAura>> Auras;
	TSharedPtr<FPlayerProfile> Profile;
	TSharedPtr<SWidget> Backpack;
	TSharedPtr<FInteractor> Interactor;
	float ShakeAmount = 0.f;
	FVector CameraBase = FVector::ZeroVector;
	// Cast push-in: the camera eases a little toward the circle while a spell plays.
	FVector CameraFocus = FVector::ZeroVector;
	float PushAmount = 0.f;
	float PushTarget = 0.f;
	double PushUntil = 0.0;
	// One slow-motion beat per Legendary card, on its first hit.
	bool bLegendarySlowmoArmed = false;
	void LegendaryImpact();
};

// The interact key (E) and everything around it: finding what's in front of
// you, the "E  Open chest" prompt, the loot feed and gold counter, and the NPC
// talk / spell trainer window. The player controller owns one FInteractor and
// ticks it while you're exploring.
#pragma once

#include "CoreMinimal.h"

class AInteractable;
class ANpcActor;
class ASnowmanPlayerController;
class SWidget;
class SInteractHud;
class SNpcWindow;

class FInteractor : public TSharedFromThis<FInteractor>
{
public:
	explicit FInteractor(ASnowmanPlayerController* InOwner);
	~FInteractor();

	// bExploring: no duel, menu or picker is up, so E may be used.
	void Tick(float DeltaSeconds, bool bExploring);

	// A line in the loot feed (bottom right), fades after a few seconds.
	void Toast(const FString& Line, const FLinearColor& Color);

	void OpenNpc(ANpcActor* Npc);
	void CloseWindow();
	bool IsWindowOpen() const { return Window.IsValid(); }

	// Places a small test camp near the player: a wooden and a gilded chest,
	// some loot on the ground, a villager with a gift and a spell trainer.
	void SpawnTestCamp();

	// Beaten enemies drop their spoils where they stood.
	void DropDuelSpoils(const FVector& Where);

	// For the HUD.
	FString GetPrompt() const { return Prompt; }
	bool IsHudShown() const { return bHudShown; }
	int32 GetGold() const;
	struct FToast { FString Line; FLinearColor Color; float Age = 0.f; };
	const TArray<FToast>& GetToasts() const { return Toasts; }

	void Shutdown();

private:
	AInteractable* FindFocus() const;
	void ShowHud();

	TWeakObjectPtr<ASnowmanPlayerController> Owner;
	TWeakObjectPtr<AInteractable> Focus;
	TSharedPtr<SInteractHud> Hud;
	TSharedPtr<SNpcWindow> Window;
	FString Prompt;
	TArray<FToast> Toasts;
	bool bCampSpawned = false;
	bool bHudShown = false;
};

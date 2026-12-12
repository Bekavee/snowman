// Runs one duel in the game: the 20 second plan timer, the player's picks,
// and playing back each round's events one at a time for the UI.
#pragma once

#include "CoreMinimal.h"
#include "DuelCore.h"

class FDuelSession
{
public:
	FDuelSession(const SnowmanDuel::Combatant& Player, const TArray<SnowmanDuel::Combatant>& Enemies, uint32 Seed);

	void Tick(float DeltaSeconds);

	// Player input from the duel screen.
	void ClickCard(int32 HandIndex);   // INDEX_NONE for the Relic card
	void ClickCombatant(int32 Index);  // picks a target while targeting
	void CancelTargeting();
	void Pass();

	// Which fighter the mouse is over in the 3D view (INDEX_NONE for none).
	void SetHover(int32 Index) { HoverIndex = Index; }
	int32 GetHover() const { return HoverIndex; }

	// What the screen shows.
	const SnowmanDuel::Duel& GetDuel() const { return Duel; }
	int32 GetPlayerIndex() const { return PlayerIndex; }
	int32 GetShownHp(int32 Index) const { return ShownHp.IsValidIndex(Index) ? ShownHp[Index] : 0; }
	float GetTimeLeft() const { return TimeLeft; }
	bool IsPlanning() const { return !bPlayingBack && Duel.GetPhase() == SnowmanDuel::Phase::Plan; }
	bool IsTargeting() const { return bTargeting; }
	bool IsFinished() const { return !bPlayingBack && Duel.GetPhase() != SnowmanDuel::Phase::Plan; }
	bool IsVictory() const { return Duel.GetPhase() == SnowmanDuel::Phase::Victory; }
	bool IsValidTarget(int32 Index) const;
	const TArray<FString>& GetLog() const { return Log; }
	const FString& GetHint() const { return Hint; }
	int32 GetHighlightedCombatant() const { return Highlight; }

	// Called as each event is shown, so the world can animate it.
	TFunction<void(const SnowmanDuel::DuelEvent&)> OnEventShown;

	// The card being played right now, shown big on the caster's side.
	const FString& GetSpotlightCard() const { return SpotlightCard; }
	int32 GetSpotlightCaster() const { return SpotlightCaster; }
	float GetSpotlightAge() const { return SpotlightAge; }

	// Bumped on every change, so the screen knows when to rebuild.
	uint32 GetVersion() const { return Version; }

private:
	void Submit(const SnowmanDuel::Choice& Choice);
	void AddLog(const FString& Line);

	SnowmanDuel::Duel Duel;
	int32 PlayerIndex = 0;
	TArray<int32> ShownHp;          // health as of the event being shown
	TArray<SnowmanDuel::DuelEvent> Queue;
	int32 QueuePos = 0;
	float EventTimer = 0.f;
	bool bPlayingBack = false;
	float TimeLeft = SnowmanDuel::TurnSeconds;

	bool bTargeting = false;
	SnowmanDuel::Choice PendingChoice;

	TArray<FString> Log;
	FString Hint;
	int32 Highlight = INDEX_NONE;
	uint32 Version = 1;

	FString SpotlightCard;
	int32 SpotlightCaster = INDEX_NONE;
	float SpotlightAge = 0.f;

	int32 HoverIndex = INDEX_NONE;
};

// Everything on a fighter, in plain words. Short: one compact line of tags for
// above their head. Long: one line per effect, for the hover box.
FString DescribeStatus(const SnowmanDuel::Combatant& C, bool bLong);

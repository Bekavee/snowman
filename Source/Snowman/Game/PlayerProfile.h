// What the player owns and has equipped: card collection, deck, wand and Relic
// chest. The backpack edits it; each duel builds the player's fighter from it.
#pragma once

#include "CoreMinimal.h"
#include "DuelCore.h"
#include "SnowmanVisuals.h"

enum class EGearSlot : uint8 { Hat, Arms, Chest, Legs };
enum class EGearTier : uint8 { Common, Legendary, Relic };

struct FGearItem
{
	FString Id;
	FString Name;
	EGearSlot Slot;
	EGearTier Tier;
	FString RelicEffect; // Relic pieces only: the duel effect id (see RelicArmorName)
	int32 Health = 0;    // added to max health
	int32 Damage = 0;    // flat damage added to each card hit
	int32 ResistPct = 0; // percent less damage taken from card hits
	bool bLootOnly = false; // not owned at start; found in chests and drops (Interact/)
};

// Totals for the Character tab and the duel.
struct FCharacterStats
{
	int32 BaseHealth = 0;
	int32 Health = 0;
	int32 Damage = 0;
	int32 ResistPct = 0;
};

// Every armor piece in the game so far.
const TArray<FGearItem>& GearCatalog();
const FGearItem* FindGear(const FString& Id);
const TCHAR* GearSlotName(EGearSlot Slot);
const TCHAR* GearTierName(EGearTier Tier);

// A spell deck (Deck 1, Deck 2, ...): an item you own and equip, holding your duel spells.
struct FCup
{
	FString Name;
	TArray<FString> Cards; // card ids, repeats allowed
	int32 MaxCards = 20;   // each deck item holds its own amount
};

struct FPlayerProfile
{
	static constexpr int32 MinDeck = 3;
	// Deck rules: copies allowed of one spell.
	static constexpr int32 MaxCopiesOwnClass = 4;
	static constexpr int32 MaxCopiesOtherClass = 2;
	SnowmanDuel::Element Class = SnowmanDuel::Element::Fire;
	int32 MaxCopiesOf(const FString& Id) const;

	TMap<FString, int32> Collection;      // card id -> copies owned
	TArray<FCup> Cups;                    // Cups owned
	int32 EquippedCup = 0;                // index into Cups; one is always equipped
	// The equipped Cup's spells (what the duel uses and the Cup tab edits).
	TArray<FString>& Deck() { return Cups[EquippedCup].Cards; }
	const TArray<FString>& Deck() const { return Cups[EquippedCup].Cards; }
	int32 MaxDeck() const { return Cups[EquippedCup].MaxCards; }
	// Weapons owned and equipped, by SnowmanWeapons id (Game/WeaponBuilder.h).
	// Cosmetic only. Everyone starts with the Ashwood Wand equipped.
	TArray<FString> Weapons;
	FString WeaponId = TEXT("ashwood_wand");
	SnowmanVisuals::EWeapon WeaponTier() const;
	TArray<FString> Gear;                 // armor pieces owned
	TMap<EGearSlot, FString> Equipped;    // slot -> item id
	int32 Gold = 0;                       // from loot; spent at spell trainers (Interact/)

	// Equips a piece (only one Relic armor piece at a time) or unequips it.
	bool ToggleGear(const FString& Id, FString& OutWhy);
	FString RelicArmorEffect() const;

	FPlayerProfile();

	int32 CountInDeck(const FString& Id) const;
	// Returns false and a reason when the card can't go in.
	bool AddToDeck(const FString& Id, FString& OutWhy);
	bool RemoveFromDeck(const FString& Id, FString& OutWhy);

	// Only a Relic weapon grants a Legendary card. A Relic whose own card is
	// built uses it; otherwise the player picks one of RelicSpells().
	FString RelicSpell = TEXT("sunfall");
	static const TArray<FString>& RelicSpells();
	FString RelicCardForWand() const;
	bool RelicCardIsPicked() const;

	static constexpr int32 BaseHealth = 900;
	FCharacterStats Stats() const;

	SnowmanDuel::Combatant MakeCombatant() const;
};

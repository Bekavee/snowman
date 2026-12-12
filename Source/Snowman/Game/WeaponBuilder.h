// The weapon set (design doc "Snowman weapon set v1"): 9 weapon types, each
// with a Common, a Legendary and a Relic. Weapons are cosmetic only: they
// change the look, the grip and the cast animation, never damage or speed.
// Only Relic weapons grant a Legendary card.
//
// Every weapon is built in code from engine basic shapes with lit metal, wood,
// bone and stone materials plus glowing parts in the wielder's class color,
// so it needs no downloaded assets. Swap in real meshes later per weapon.
#pragma once

#include "CoreMinimal.h"
#include "SnowmanVisuals.h"

class USceneComponent;
class USkeletalMeshComponent;

namespace SnowmanWeapons
{
using SnowmanVisuals::EWeapon;     // tier: Common, Legendary, Relic
using SnowmanVisuals::EWeaponType;

// How a weapon type casts. The duel thread maps each style to a cast montage.
enum class ECastStyle : uint8
{
	Flick,       // Wand: quick flick; big = overhead draw then thrust
	StaffSlam,   // Staff: sweep the head; big = raise high, slam the butt into the ground
	Raise,       // Scepter: raise it like a torch; big = hold it skyward
	PalmPush,    // Orb: push the palm forward; big = orb rises over the head
	Read,        // Tome: book opens, pages flip; big = pages tear free and circle
	RuneTrace,   // Spellblade: trace a rune with the tip; big = drive the blade into the ground
	Slash,       // Sickle: slash the air; big = spin and carve a circle
	Punch,       // Gauntlet: punch forward; big = fists together, then the ground
	LanternLift, // Lantern: lift it, a wisp leaves; big = open the door, light pours out
};

struct FWeaponDef
{
	const TCHAR* Id;
	EWeaponType Type;
	EWeapon Tier;
	const TCHAR* Name;
	const TCHAR* Blurb;
	// Relic only: the Legendary card it grants (display name), and the duel
	// card id when that card exists in the card library. Empty id = not built
	// yet, so the player's picked Relic card is used instead.
	const TCHAR* LegendaryCard = TEXT("");
	const TCHAR* CardId = TEXT("");
};

const TArray<FWeaponDef>& All();
const FWeaponDef* Find(const FString& Id);
// The weapon of a type and tier (every pair exists).
const FWeaponDef& Default(EWeaponType Type, EWeapon Tier);
const TCHAR* TypeName(EWeaponType Type);
const TCHAR* TierName(EWeapon Tier);
constexpr int32 NumTypes = 9;

ECastStyle CastStyleFor(EWeaponType Type);
bool IsTwoHanded(EWeaponType Type);

// Builds the weapon on a body (right hand; gauntlets on both hands), replacing
// any earlier one. Glow is the wielder's class color. Returns the tip, where
// spells leave from (tagged SnowmanWeaponTip). Unknown ids fall back to the
// Common wand.
USceneComponent* Attach(USkeletalMeshComponent* Body, const FString& Id, const FLinearColor& Glow);
}

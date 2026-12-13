#pragma once

#include "CoreMinimal.h"

// Every named mob type in the world (about 200), built as variants of the
// creature bodies we have: each has a body kind (the same names the
// wildlife log uses: "troll", "ghoul", ...), a home region, a level range
// (cap 50; the start is easy, the Peak, the floating island and the
// underworld are hard mode), a size multiplier, an aura color and an element.
// Regenerate with Tools/make_mob_roster.py.
namespace MobRoster
{
enum class ERegion : uint8 { Wilds, Bright, Fae, Haunted, Desert, Peak, Island, Underworld };

struct FMobType
{
	const TCHAR* Name;
	const TCHAR* Kind;
	ERegion Region;
	int32 MinLevel;
	int32 MaxLevel;
	float Scale;
	FLinearColor Aura;
	const TCHAR* Element;
	bool bHostile;
};

const TArray<FMobType>& All();
// The types of one body kind that live in a region (may be empty).
TArray<const FMobType*> Find(const TCHAR* Kind, ERegion Region);
// Look a type up by its display name (as tagged on encounters: "Mob:<Name>").
const FMobType* Named(const FString& Name);
} // namespace MobRoster

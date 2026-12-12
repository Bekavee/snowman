// Turning loot rolls into the player's stuff, and spilling them on the ground.
#pragma once

#include "CoreMinimal.h"
#include "LootTable.h"

struct FPlayerProfile;
class UWorld;

namespace SnowmanInteract
{
// Beam and text color for a gear tier.
FLinearColor TierColor(SnowmanLoot::Tier T);
FLinearColor GoldColor();

// "Ember Crown (Legendary)", "34 gold", "Spell: Grit".
FString DropName(const SnowmanLoot::Drop& D);
FLinearColor DropColor(const SnowmanLoot::Drop& D);

// Puts a drop into the profile. Returns the line for the loot feed.
// Gear you already own is salvaged into gold instead.
FString GiveDrop(FPlayerProfile& Profile, const SnowmanLoot::Drop& D);

// Learns a spell: you get as many copies as one deck may hold (4 for your
// class, 2 for another). Returns how many new copies were added.
int32 LearnSpell(FPlayerProfile& Profile, const FString& CardId);
bool KnowsSpell(const FPlayerProfile& Profile, const FString& CardId);

// Throws the drops out of a spot so they land around it, ready to pick up.
void SpillLoot(UWorld* World, const FVector& From, const std::vector<SnowmanLoot::Drop>& Drops, float Radius = 220.f);

// Fresh random seed for a roll.
uint32 NewSeed();
}

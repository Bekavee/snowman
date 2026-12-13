#pragma once

#include "CoreMinimal.h"

class UWorld;

// People who live in the settlements: shopkeepers at the city's market stalls and
// shop doors, and elves in the elf village. They are ordinary talk-to NPCs
// (ANpcActor, E to talk) with a name, a trade and a few lines each.
namespace snowman_town
{
enum class EFolk : uint8
{
	StallKeeper, // behind a market stall counter
	Shopkeeper,  // at a shop door in the city
	Elf,         // elf village resident
};

struct FFolkSpot
{
	FVector At = FVector::ZeroVector; // ground point (cm)
	float Yaw = 0.f;                   // facing
	EFolk Kind = EFolk::Shopkeeper;
};

// Spawns one NPC per spot. Seed keeps names and trades stable between runs.
int32 SpawnFolk(UWorld* World, const TArray<FFolkSpot>& Spots, int32 Seed);
}

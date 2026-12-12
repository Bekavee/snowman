// g++ -std=c++17 -I Source/Snowman/Interact Tests/LootTableTests.cpp Source/Snowman/Interact/LootTable.cpp && ./a.out
#include "LootTable.h"
#include <cassert>
#include <cstdio>

using namespace SnowmanLoot;

int main()
{
	std::mt19937 Rng(1234);
	const int N = 200000;
	int Counts[3] = {};
	for (int i = 0; i < N; ++i) Counts[(int)RollTier(Rng, 0.12, 0.02)]++;
	const double Relic = Counts[2] / (double)N, Leg = Counts[1] / (double)N;
	std::printf("Relic %.4f Legendary %.4f Common %.4f\n", Relic, Leg, Counts[0] / (double)N);
	assert(Relic > 0.017 && Relic < 0.023);
	assert(Leg > 0.11 && Leg < 0.13);

	// Every chest gives gold; gear ids come from the right pool.
	int Pieces = 0, Relics = 0, Scrolls = 0;
	for (int i = 0; i < 20000; ++i)
	{
		auto Drops = Roll(WoodenChest(), Rng);
		assert(!Drops.empty() && Drops[0].What == Drop::Kind::Gold);
		assert(Drops[0].Gold >= 15 && Drops[0].Gold <= 40);
		for (const Drop& D : Drops)
		{
			if (D.What == Drop::Kind::Gear) { Pieces++; assert(!D.Id.empty()); if (D.Rank == Tier::Relic) { Relics++; assert(D.Id == "cinderheart"); } }
			if (D.What == Drop::Kind::Spell) Scrolls++;
		}
	}
	std::printf("Wooden chest: %.2f pieces/chest, Relic in %.2f%% of chests, scroll in %.1f%%\n", Pieces / 20000.0, Relics / 200.0, Scrolls / 200.0);

	// Empty Relic pool falls back to Legendary.
	Table T; T.GoldMax = 0; T.GearRolls = 50; T.RelicChance = 1.0; T.Legendary = { "x" };
	for (const Drop& D : Roll(T, Rng)) assert(D.Rank == Tier::Legendary && D.Id == "x");
	// Test tables: spoils always drop one Common piece; the Ancient Chest always has the Relic.
	for (int i = 0; i < 1000; ++i)
	{
		int Gear = 0;
		for (const Drop& D : Roll(DuelSpoils(), Rng)) if (D.What == Drop::Kind::Gear) { Gear++; assert(D.Rank == Tier::Common); }
		assert(Gear == 1);
		bool bRelic = false;
		for (const Drop& D : Roll(RelicTestChest(), Rng)) bRelic |= (D.Id == "cinderheart" && D.Rank == Tier::Relic);
		assert(bRelic);
	}
	std::puts("ok");
	return 0;
}

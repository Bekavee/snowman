// Loot rolls in plain C++17 with no Unreal types, so drop rates can be tested
// outside the engine (Tests/LootTableTests.cpp). The Unreal side turns each
// Drop into something lying on the ground that you pick up with E.
#pragma once

#include <random>
#include <string>
#include <vector>

namespace SnowmanLoot
{
// Gear tiers (Branden): Common, Legendary, Relic. Relics are rare.
enum class Tier : unsigned char { Common, Legendary, Relic };

struct Drop
{
	enum class Kind : unsigned char { Gear, Gold, Spell };
	Kind What = Kind::Gold;
	std::string Id; // gear id or card id; empty for gold
	Tier Rank = Tier::Common;
	int Gold = 0;
};

// One kind of loot source: a chest, an enemy group, a boss.
struct Table
{
	std::string Name;
	int GoldMin = 0;
	int GoldMax = 0;
	int GearRolls = 1;         // how many gear pieces it tries to drop
	double GearChance = 1.0;   // chance each roll drops anything at all
	double LegendaryChance = 0.15; // per gear piece that drops
	double RelicChance = 0.02;     // per gear piece that drops (checked before Legendary)
	std::vector<std::string> Common;
	std::vector<std::string> Legendary;
	std::vector<std::string> Relic;
	std::vector<std::string> Spells; // rare spell scrolls (learned on pickup)
	double SpellChance = 0.0;
	std::vector<Drop> Guaranteed; // always dropped, on top of the rolls
};

Tier RollTier(std::mt19937& Rng, double LegendaryChance, double RelicChance);

// Rolls a table. Gold first (if any), then gear, then maybe a spell scroll.
// A tier with no items in the table falls back to the next lower tier.
std::vector<Drop> Roll(const Table& T, std::mt19937& Rng);

// The tables the prototype uses. Gear ids match GearCatalog() in PlayerProfile.cpp.
const Table& WoodenChest();   // the common chest around camps
const Table& GildedChest();   // rarer chest, better odds
const Table& DuelSpoils();    // what a beaten enemy group drops
const Table& RelicTestChest(); // test: always holds the Cinderheart Relic

const char* TierName(Tier T);
}

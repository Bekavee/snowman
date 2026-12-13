#include "LootTable.h"

namespace SnowmanLoot
{
namespace
{
const std::string& Pick(const std::vector<std::string>& From, std::mt19937& Rng)
{
	std::uniform_int_distribution<size_t> D(0, From.size() - 1);
	return From[D(Rng)];
}
}

Tier RollTier(std::mt19937& Rng, double LegendaryChance, double RelicChance)
{
	std::uniform_real_distribution<double> U(0.0, 1.0);
	const double R = U(Rng);
	if (R < RelicChance) return Tier::Relic;
	if (R < RelicChance + LegendaryChance) return Tier::Legendary;
	return Tier::Common;
}

std::vector<Drop> Roll(const Table& T, std::mt19937& Rng)
{
	std::vector<Drop> Out;
	std::uniform_real_distribution<double> U(0.0, 1.0);
	if (T.GoldMax > 0)
	{
		std::uniform_int_distribution<int> G(T.GoldMin, T.GoldMax);
		Drop D;
		D.What = Drop::Kind::Gold;
		D.Gold = G(Rng);
		Out.push_back(D);
	}
	for (int i = 0; i < T.GearRolls; ++i)
	{
		if (U(Rng) >= T.GearChance) continue;
		Tier Rank = RollTier(Rng, T.LegendaryChance, T.RelicChance);
		// Fall back a tier if this table has nothing at the rolled one.
		if (Rank == Tier::Relic && T.Relic.empty()) Rank = Tier::Legendary;
		if (Rank == Tier::Legendary && T.Legendary.empty()) Rank = Tier::Common;
		const std::vector<std::string>& Pool = Rank == Tier::Relic ? T.Relic : Rank == Tier::Legendary ? T.Legendary : T.Common;
		if (Pool.empty()) continue;
		Drop D;
		D.What = Drop::Kind::Gear;
		D.Rank = Rank;
		D.Id = Pick(Pool, Rng);
		Out.push_back(D);
	}
	for (const Drop& D : T.Guaranteed) Out.push_back(D);
	if (!T.Spells.empty() && U(Rng) < T.SpellChance)
	{
		Drop D;
		D.What = Drop::Kind::Spell;
		D.Id = Pick(T.Spells, Rng);
		Out.push_back(D);
	}
	return Out;
}

namespace
{
const std::vector<std::string> CommonGear = { "travelers_hood", "wool_wraps", "patched_tunic", "trail_breeches", "iron_helm", "chain_sleeves", "chain_hauberk", "iron_greaves" };
const std::vector<std::string> LegendaryGear = { "stormglass_circlet", "ironbark_bracers", "ember_crown", "steel_vambraces", "flamebound_greaves", "gravewarden_hood", "bonegrip_gauntlets", "sandstrider_wraps", "abyssal_plate", "faewoven_mantle", "frostwing_crown" };
const std::vector<std::string> RelicGear = { "cinderheart" };
const std::vector<std::string> ScrollSpells = { "grit", "static_field", "static_charge" };
}

const Table& WoodenChest()
{
	static const Table T = [] {
		Table t;
		t.Name = "Wooden Chest";
		t.GoldMin = 15; t.GoldMax = 40;
		t.GearRolls = 2; t.GearChance = 0.75;
		t.LegendaryChance = 0.12; t.RelicChance = 0.02; // guess: 2% Relic per piece
		t.Common = CommonGear; t.Legendary = LegendaryGear; t.Relic = RelicGear;
		t.Spells = ScrollSpells; t.SpellChance = 0.15;
		return t;
	}();
	return T;
}

const Table& GildedChest()
{
	static const Table T = [] {
		Table t;
		t.Name = "Gilded Chest";
		t.GoldMin = 60; t.GoldMax = 120;
		t.GearRolls = 3; t.GearChance = 0.9;
		t.LegendaryChance = 0.30; t.RelicChance = 0.06;
		t.Common = CommonGear; t.Legendary = LegendaryGear; t.Relic = RelicGear;
		t.Spells = ScrollSpells; t.SpellChance = 0.35;
		return t;
	}();
	return T;
}

const Table& DuelSpoils()
{
	static const Table T = [] {
		Table t;
		t.Name = "Spoils";
		t.GoldMin = 10; t.GoldMax = 30;
		// Testing (Branden): always one random Common piece. Real odds later:
		// GearChance 0.6, LegendaryChance 0.10, RelicChance 0.01.
		t.GearRolls = 1; t.GearChance = 1.0;
		t.LegendaryChance = 0.0; t.RelicChance = 0.0;
		t.Common = CommonGear; t.Legendary = LegendaryGear; t.Relic = RelicGear;
		return t;
	}();
	return T;
}

const Table& RelicTestChest()
{
	static const Table T = [] {
		Table t;
		t.Name = "Ancient Chest";
		t.GoldMin = 50; t.GoldMax = 80;
		t.GearRolls = 0;
		Drop Relic;
		Relic.What = Drop::Kind::Gear;
		Relic.Id = "cinderheart";
		Relic.Rank = Tier::Relic;
		t.Guaranteed = { Relic };
		return t;
	}();
	return T;
}

const char* TierName(Tier T)
{
	switch (T)
	{
	case Tier::Legendary: return "Legendary";
	case Tier::Relic: return "Relic";
	default: return "Common";
	}
}
}

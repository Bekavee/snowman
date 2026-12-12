// Rules tests for the duel core, built outside Unreal:
//   g++ -std=c++17 -O1 -I Source/Snowman/Duel Tests/DuelCoreTests.cpp Source/Snowman/Duel/DuelCore.cpp -o duel_tests
#include "DuelCore.h"

#include <cstdio>
#include <cstdlib>

using namespace SnowmanDuel;

static int Failures = 0;
#define CHECK(Cond) do { if (!(Cond)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #Cond); ++Failures; } } while (0)

static Combatant Dummy(const char* Name, Team Side, int Hp, std::vector<std::string> Hand)
{
	Combatant C;
	C.Name = Name; C.Side = Side; C.Hp = C.MaxHp = Hp;
	C.Deck = Hand; // Start() deals these into the hand
	return C;
}

// A duel with one player holding Hand and one enemy that has nothing to play.
static Duel Setup(std::vector<std::string> Hand, int Focus = 20, int EnemyHp = 5000)
{
	Duel D(7);
	D.AddCombatant(Dummy("P", Team::Players, 1000, Hand));
	D.AddCombatant(Dummy("E", Team::Enemies, EnemyHp, {}));
	D.Start();
	const_cast<Combatant&>(D.Get(0)).Focus = Focus;
	return D;
}

static int IndexOf(const Duel& D, int Who, const std::string& Id)
{
	const auto& H = D.Get(Who).Hand;
	for (int i = 0; i < (int)H.size(); ++i) if (H[i] == Id) return i;
	return -1;
}

static void Play(Duel& D, const std::string& Id, int Target = 1)
{
	D.SubmitChoice(0, {ChoiceKind::PlayHand, IndexOf(D, 0, Id), Target});
	D.ResolveRound();
}

int main()
{
	// Every card's rank is 1 to 7, and its cost equals its rank.
	{
		Duel D = Setup({});
		for (const auto& [Id, Card] : CardLibrary::Get().All())
		{
			CHECK(Card.Rank >= MinRank && Card.Rank <= MaxRank);
			CHECK(D.CostFor(0, Card) == Card.Rank);
		}
	}
	// Live card text shows damage with gear damage and buffs added.
	{
		Duel D = Setup({});
		const CardDef* Bolt = CardLibrary::Get().Find("ember_bolt");
		CHECK(Bolt && D.LiveCardText(0, *Bolt) == Bolt->Text);
		Combatant& P = const_cast<Combatant&>(D.Get(0));
		P.GearDamage = 10;
		P.Buffs.push_back({"t", "Test", 50, Element::Neutral});
		std::string Why;
		CHECK(D.LiveCardText(0, *Bolt, &Why) == "150 damage.");
		CHECK(!Why.empty());
	}
	// Hand is capped at 8 and refills by 1 a round.
	{
		Duel D(1);
		D.AddCombatant(MakeFireWarden());
		D.AddCombatant(Dummy("E", Team::Enemies, 5000, {}));
		D.Start();
		CHECK(D.Get(0).Hand.size() == 8);
		D.SubmitChoice(0, {ChoiceKind::PlayHand, 0, 1});
		D.ResolveRound();
		CHECK(D.Get(0).Hand.size() == 8);
	}
	// Rank 0 cards are free, and Meditate banks an extra Focus.
	{
		Duel D = Setup({"cinder_flick", "meditate"}, 0);
		Play(D, "cinder_flick");
		CHECK(D.Get(1).Hp == 5000 - 40);
		CHECK(D.Get(0).Focus == 1);
		Play(D, "meditate");
		CHECK(D.Get(0).Focus == 3);
	}
	// Not enough Focus means the play is rejected and becomes a pass.
	{
		Duel D = Setup({"flame_lance"}, 2);
		std::string Why;
		CHECK(!D.IsValidChoice(0, {ChoiceKind::PlayHand, 0, 1}, &Why));
		Play(D, "flame_lance");
		CHECK(D.Get(1).Hp == 5000);
		CHECK(D.Get(0).Focus == 3); // passed: kept 2, gained 1
	}
	// Focus is spent by rank.
	{
		Duel D = Setup({"flame_lance"}, 5);
		Play(D, "flame_lance");
		CHECK(D.Get(0).Focus == 5 - 3 + 1);
		CHECK(D.Get(1).Hp == 5000 - 230);
	}
	// The same buff does not stack with itself.
	{
		Duel D = Setup({"stoke", "stoke", "ember_bolt"});
		Play(D, "stoke");
		Play(D, "stoke");
		CHECK(D.Get(0).Buffs.size() == 1);
		Play(D, "ember_bolt");
		CHECK(D.Get(1).Hp == 5000 - 117); // 90 * 1.30
		CHECK(D.Get(0).Buffs.empty());    // used up by the hit
	}
	// Different buffs stack (Stoke + a Neutral test buff), then weakness, in order.
	{
		Duel D = Setup({"stoke", "scorch", "ember_bolt"});
		const_cast<Combatant&>(D.Get(0)).Buffs.push_back({"test", "Test", 20, Element::Neutral});
		Play(D, "stoke");
		Play(D, "scorch");
		Play(D, "ember_bolt");
		// 90 * 1.50 = 135, then * 1.25 = 168
		CHECK(D.Get(1).Hp == 5000 - 168);
		CHECK(D.Get(1).Weaknesses.empty());
	}
	// A buff only feeds hits of its element.
	{
		Duel D = Setup({"static_charge", "ember_bolt"});
		Play(D, "static_charge");
		Play(D, "ember_bolt");
		CHECK(D.Get(1).Hp == 5000 - 90);
		CHECK(D.Get(0).Buffs.size() == 1);
	}
	// Shields are hit before health.
	{
		Duel D = Setup({"flame_lance"});
		const_cast<Combatant&>(D.Get(1)).Shields.push_back({"bulwark", "Bulwark", 100, Element::Neutral});
		Play(D, "flame_lance");
		CHECK(D.Get(1).Hp == 5000 - 130);
		CHECK(D.Get(1).Shields.empty());
	}
	// Burns tick in upkeep and grow: Kindle 40, 60, 80, 100.
	{
		Duel D = Setup({"kindle"});
		Play(D, "kindle");
		CHECK(D.Get(1).Hp == 5000 - 40);
		for (int i = 0; i < 4; ++i) D.ResolveRound();
		CHECK(D.Get(1).Hp == 5000 - 40 - 60 - 80 - 100);
		CHECK(D.Get(1).Burns.empty());
	}
	// Negative aura on the enemy adds to every hit, burns included, then fades.
	{
		Duel D = Setup({"smolder", "ember_bolt"});
		Play(D, "smolder");
		CHECK(D.Get(1).NegativeAura.has_value());
		Play(D, "ember_bolt");
		CHECK(D.Get(1).Hp == 5000 - 99); // 90 * 1.10
		for (int i = 0; i < 3; ++i) D.ResolveRound();
		CHECK(!D.Get(1).NegativeAura.has_value());
	}
	// A new global replaces the old one.
	{
		Duel D = Setup({"heat_wave", "ember_bolt"});
		Play(D, "heat_wave");
		CHECK(D.GetGlobal() && D.GetGlobal()->Id == "heat_wave");
		Play(D, "ember_bolt");
		CHECK(D.Get(1).Hp == 5000 - 112); // 90 * 1.25
	}
	// Wildfire copies burns to the target's allies.
	{
		Duel D(3);
		D.AddCombatant(Dummy("P", Team::Players, 1000, {"kindle", "wildfire"}));
		D.AddCombatant(Dummy("E1", Team::Enemies, 5000, {}));
		D.AddCombatant(Dummy("E2", Team::Enemies, 5000, {}));
		D.Start();
		const_cast<Combatant&>(D.Get(0)).Focus = 20;
		Play(D, "kindle", 1);
		Play(D, "wildfire", 1);
		CHECK(D.Get(2).Burns.size() == 1);
	}
	// Relic card: reusable after RelicCooldownRounds, never in the hand count.
	{
		Duel D(5);
		Combatant P = MakeFireWarden();
		D.AddCombatant(P);
		D.AddCombatant(Dummy("E", Team::Enemies, 5000, {}));
		D.Start();
		const_cast<Combatant&>(D.Get(0)).Focus = 20;
		D.SubmitChoice(0, {ChoiceKind::PlayRelic, -1, 1});
		D.ResolveRound();
		CHECK(D.RelicWait(0) > 0);
		CHECK(D.Get(1).Hp < 5000);
		CHECK(!D.IsValidChoice(0, {ChoiceKind::PlayRelic, -1, 1}));
		for (int r = 0; r < RelicCooldownRounds && D.RelicWait(0) > 0; ++r)
		{
			D.SubmitChoice(0, {});
			D.ResolveRound();
		}
		CHECK(D.RelicWait(0) == 0);
		CHECK(D.IsValidChoice(0, {ChoiceKind::PlayRelic, -1, 1}));
	}
	// Stun: the stunned side loses its next action.
	{
		Duel D(9);
		D.AddCombatant(Dummy("P", Team::Players, 1000, {"ember_bolt"}));
		Combatant E = Dummy("E", Team::Enemies, 5000, {"quake"});
		D.AddCombatant(E);
		D.Start();
		const_cast<Combatant&>(D.Get(1)).Focus = 4;
		D.ResolveRound(); // enemy quakes
		CHECK(D.Get(0).Stunned);
		CHECK(!D.IsValidChoice(0, {ChoiceKind::PlayHand, 0, 1}));
		D.ResolveRound();
		CHECK(!D.Get(0).Stunned);
	}

	// Balance check: the AI plays the Warden against both enemies.
	{
		int Wins = 0, Rounds = 0, Longest = 0;
		const int Runs = 500;
		for (int Seed = 1; Seed <= Runs; ++Seed)
		{
			Duel D(Seed);
			D.AddCombatant(MakeFireWarden());
			D.AddCombatant(MakeRimebornBrute());
			D.AddCombatant(MakeHollowStormcaller());
			D.Start();
			while (D.GetPhase() == Phase::Plan && D.GetRound() < 60)
			{
				D.SubmitChoice(0, D.SuggestChoice(0));
				D.ResolveRound();
			}
			CHECK(D.GetPhase() != Phase::Plan);
			Wins += D.GetPhase() == Phase::Victory;
			Rounds += D.GetRound();
			Longest = std::max(Longest, D.GetRound());
		}
		std::printf("AI Warden vs Brute + Stormcaller: %d%% wins, %.1f rounds on average, longest %d\n",
			Wins * 100 / Runs, double(Rounds) / Runs, Longest);
	}

	std::printf(Failures ? "%d check(s) failed\n" : "All checks passed\n", Failures);
	return Failures ? 1 : 0;
}

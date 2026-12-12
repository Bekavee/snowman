#include "DuelCore.h"
#include <cctype>

#include <algorithm>
#include <set>

namespace SnowmanDuel
{
// ---------------------------------------------------------------------------
// Names
// ---------------------------------------------------------------------------
const char* RelicArmorName(const std::string& Id)
{
	return Id == "cinderheart" ? "Cinderheart Chestpiece" : "";
}

const char* RelicArmorText(const std::string& Id)
{
	return Id == "cinderheart" ? "Your burns explode instantly for 150%." : "";
}

const char* ElementName(Element E)
{
	switch (E)
	{
	case Element::Fire: return "Fire";
	case Element::Storm: return "Storm";
	case Element::Nature: return "Nature";
	case Element::Stone: return "Stone";
	default: return "Neutral";
	}
}

const char* CardTypeName(CardType T)
{
	switch (T)
	{
	case CardType::Strike: return "Strike";
	case CardType::Burn: return "Burn";
	case CardType::Heal: return "Heal";
	case CardType::Buff: return "Buff";
	case CardType::Weakness: return "Weakness";
	case CardType::Shield: return "Shield";
	case CardType::Aura: return "Aura";
	case CardType::Global: return "Global";
	default: return "Control";
	}
}

bool CardDef::NeedsEnemyTarget() const
{
	for (const Effect& E : Effects)
		if (E.Target == TargetRule::OneEnemy) return true;
	return false;
}

bool CardDef::NeedsAllyTarget() const
{
	for (const Effect& E : Effects)
		if (E.Target == TargetRule::OneAlly) return true;
	return false;
}

int Combatant::ShieldTotal() const
{
	int Total = 0;
	for (const Shield& S : Shields) Total += S.Amount;
	return Total;
}

// ---------------------------------------------------------------------------
// Card library: the cards of the first slice. All numbers are first guesses.
// ---------------------------------------------------------------------------
namespace
{
Effect Fx(EffectKind Kind, TargetRule Target)
{
	Effect E;
	E.Kind = Kind;
	E.Target = Target;
	return E;
}
Effect DmgFx(TargetRule T, int Amount) { Effect E = Fx(EffectKind::Damage, T); E.Amount = Amount; return E; }
Effect BurnFx(TargetRule T, int PerRound, int Rounds, int Growth) { Effect E = Fx(EffectKind::Burn, T); E.Amount = PerRound; E.Rounds = Rounds; E.Growth = Growth; return E; }
Effect HealFx(TargetRule T, int Amount) { Effect E = Fx(EffectKind::Heal, T); E.Amount = Amount; return E; }
Effect BuffFx(int Percent, Element Filter) { Effect E = Fx(EffectKind::Buff, TargetRule::Self); E.Percent = Percent; E.Filter = Filter; return E; }
Effect WeakFx(TargetRule T, int Percent, Element Filter) { Effect E = Fx(EffectKind::Weakness, T); E.Percent = Percent; E.Filter = Filter; return E; }
Effect ShieldFx(TargetRule T, int Amount, Element Filter = Element::Neutral) { Effect E = Fx(EffectKind::Shield, T); E.Amount = Amount; E.Filter = Filter; return E; }
Effect AuraFx(TargetRule T, int Rounds, int Percent, int PerRound, int Discount = 0)
{
	Effect E = Fx(EffectKind::Aura, T);
	E.Rounds = Rounds; E.Percent = Percent; E.Amount = PerRound; E.FocusDiscount = Discount;
	return E;
}
Effect FocusFx(int Amount) { Effect E = Fx(EffectKind::GainFocus, TargetRule::Self); E.Amount = Amount; return E; }
Effect GlobalFx(int Percent, Element Filter) { Effect E = Fx(EffectKind::Global, TargetRule::Self); E.Percent = Percent; E.Filter = Filter; return E; }
}

void CardLibrary::Add(CardDef Card)
{
	Card.Rank = std::clamp(Card.Rank, MinRank, MaxRank);
	Cards[Card.Id] = std::move(Card);
}

CardLibrary::CardLibrary()
{
	using T = TargetRule;
	// Fire: damage over time
	Add({"ember_bolt", "Fireball", "90 damage.", Element::Fire, CardType::Strike, 1, false, {DmgFx(T::OneEnemy, 90)}});
	Add({"kindle", "Lava Pool", "Burn 40 a round, +20 each round. 4 rounds.", Element::Fire, CardType::Burn, 2, false, {BurnFx(T::OneEnemy, 40, 4, 20)}});
	Add({"scorch", "Scorch", "Target takes +25% from its next Fire hit.", Element::Fire, CardType::Weakness, 0, false, {WeakFx(T::OneEnemy, 25, Element::Fire)}});
	Add({"stoke", "Red Fury", "Your next Fire hit +30%.", Element::Fire, CardType::Buff, 0, false, {BuffFx(30, Element::Fire)}});
	Add({"flame_lance", "Greater Fireball", "230 damage.", Element::Fire, CardType::Strike, 3, false, {DmgFx(T::OneEnemy, 230)}});
	Add({"smolder", "Smolder", "Enemies take +10% damage. 4 rounds.", Element::Fire, CardType::Aura, 3, false, {AuraFx(T::AllEnemies, 4, 10, 0)}});
	Add({"heat_wave", "Heat Wave", "All Fire damage +25%.", Element::Fire, CardType::Global, 4, false, {GlobalFx(25, Element::Fire)}});
	Add({"wildfire", "Wildfire", "Spread the target's burns to all enemies, then 60 damage to all.", Element::Fire, CardType::Burn, 5, false,
		{Fx(EffectKind::SpreadBurns, T::OneEnemy), DmgFx(T::AllEnemies, 60)}});
	Add({"inferno", "Fire Rain", "200 damage to all. Burn 50 a round, 3 rounds.", Element::Fire, CardType::Strike, 6, false,
		{DmgFx(T::AllEnemies, 200), BurnFx(T::AllEnemies, 50, 3, 0)}});
	Add({"ash_ward", "Fire Shield", "Shield 250.", Element::Fire, CardType::Shield, 2, false, {ShieldFx(T::Self, 250)}});

 	Add({"cinder_flick", "Cinder Flick", "40 damage.", Element::Fire, CardType::Strike, 0, false, {DmgFx(T::OneEnemy, 40)}});

	// Neutral
	Add({"meditate", "Focus", "+1 Focus.", Element::Neutral, CardType::Buff, 0, false, {FocusFx(1)}});
	Add({"mend", "Regenerate", "Heal 220.", Element::Neutral, CardType::Heal, 2, false, {HealFx(T::Self, 220)}});

	// Relic weapon card (Legendary, reusable after a cooldown, not in the deck)
	Add({"sunfall", "Sunfall", "300 damage to all. Burn 60 a round, 3 rounds.", Element::Fire, CardType::Strike, 5, true,
		{DmgFx(T::AllEnemies, 300), BurnFx(T::AllEnemies, 60, 3, 0)}});
	Add({"fire_demon", "Fire Demon", "260 damage to all. Burn 50 a round, 3 rounds.", Element::Fire, CardType::Strike, 5, true,
		{DmgFx(T::AllEnemies, 260), BurnFx(T::AllEnemies, 50, 3, 0)}});

	// Stone (enemy): tank
	Add({"boulder_toss", "Boulder Toss", "150 damage.", Element::Stone, CardType::Strike, 2, false, {DmgFx(T::OneEnemy, 150)}});
	Add({"bulwark", "Deflect", "Shield 300.", Element::Stone, CardType::Shield, 3, false, {ShieldFx(T::Self, 300)}});
	Add({"quake", "Quake", "Stun all enemies for 1 round.", Element::Stone, CardType::Control, 4, false, {Fx(EffectKind::Stun, T::AllEnemies)}});
	Add({"crush", "Ground Slam", "330 damage.", Element::Stone, CardType::Strike, 5, false, {DmgFx(T::OneEnemy, 330)}});
	Add({"pebble", "Stone Throw", "50 damage.", Element::Stone, CardType::Strike, 0, false, {DmgFx(T::OneEnemy, 50)}});
	Add({"grit", "Rage", "Your next Stone hit +30%.", Element::Stone, CardType::Buff, 0, false, {BuffFx(30, Element::Stone)}});

	// Storm (enemy): area burst
	Add({"spark", "Lightning Strike", "110 damage.", Element::Storm, CardType::Strike, 1, false, {DmgFx(T::OneEnemy, 110)}});
	Add({"static_pop", "Zap", "45 damage.", Element::Storm, CardType::Strike, 0, false, {DmgFx(T::OneEnemy, 45)}});
	Add({"static_charge", "Charge Up", "Your next Storm hit +30%.", Element::Storm, CardType::Buff, 0, false, {BuffFx(30, Element::Storm)}});
	Add({"chain_lightning", "Lightning Storm", "260 damage to all.", Element::Storm, CardType::Strike, 5, false, {DmgFx(T::AllEnemies, 260)}});
	Add({"thunderstorm", "Storm Call", "All Storm damage +25%.", Element::Storm, CardType::Global, 6, false, {GlobalFx(25, Element::Storm)}});
	Add({"static_field", "Static Field", "Target takes +25% from its next Storm hit.", Element::Storm, CardType::Weakness, 0, false, {WeakFx(T::OneEnemy, 25, Element::Storm)}});

}

const CardLibrary& CardLibrary::Get()
{
	static CardLibrary Instance;
	return Instance;
}

const CardDef* CardLibrary::Find(const std::string& Id) const
{
	auto It = Cards.find(Id);
	return It == Cards.end() ? nullptr : &It->second;
}

// ---------------------------------------------------------------------------
// Ready-made combatants
// ---------------------------------------------------------------------------
namespace
{
std::vector<std::string> Repeat(std::initializer_list<std::pair<const char*, int>> Counts)
{
	std::vector<std::string> Out;
	for (const auto& [Id, N] : Counts)
		for (int i = 0; i < N; ++i) Out.emplace_back(Id);
	return Out;
}
}

Combatant MakeFireWarden()
{
	Combatant C;
	C.Name = "Warden";
	C.Side = Team::Players;
	C.Class = Element::Fire;
	C.Hp = C.MaxHp = 1100;
	C.Deck = Repeat({{"cinder_flick", 2}, {"meditate", 1}, {"ember_bolt", 2}, {"kindle", 2}, {"scorch", 1}, {"stoke", 1}, {"flame_lance", 1},
		{"inferno", 1}, {"smolder", 1}, {"wildfire", 1}, {"ash_ward", 1}, {"mend", 1}}); // 15 cards
	C.RelicCard = "sunfall";
	return C;
}

Combatant MakeRimebornBrute()
{
	Combatant C;
	C.Name = "Rimeborn Brute";
	C.Side = Team::Enemies;
	C.Class = Element::Stone;
	C.Hp = C.MaxHp = 650;
	C.Deck = Repeat({{"pebble", 2}, {"boulder_toss", 3}, {"bulwark", 2}, {"quake", 1}, {"crush", 2}, {"grit", 2}});
	return C;
}

Combatant MakeHollowStormcaller()
{
	Combatant C;
	C.Name = "Hollow Stormcaller";
	C.Side = Team::Enemies;
	C.Class = Element::Storm;
	C.Hp = C.MaxHp = 450;
	C.Deck = Repeat({{"static_pop", 2}, {"spark", 3}, {"static_charge", 2}, {"static_field", 2}, {"chain_lightning", 2}, {"thunderstorm", 1}});
	return C;
}

// ---------------------------------------------------------------------------
// Duel
// ---------------------------------------------------------------------------
Duel::Duel(uint32_t Seed) : Rng(Seed) {}

int Duel::AddCombatant(Combatant C)
{
	Combatants.push_back(std::move(C));
	return static_cast<int>(Combatants.size()) - 1;
}

void Duel::Start()
{
	Round = 1;
	CurrentPhase = Phase::Plan;
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
	{
		Combatant& C = Combatants[i];
		std::shuffle(C.Deck.begin(), C.Deck.end(), Rng);
		C.Focus = StartingFocus;
		Draw(i, HandSize);
	}
	StartEvents.push_back({EventKind::RoundStart, -1, -1, Round, "", "Round 1"});
}

void Duel::Draw(int Who, int Count)
{
	Combatant& C = Combatants[Who];
	for (int i = 0; i < Count && static_cast<int>(C.Hand.size()) < HandSize; ++i)
	{
		if (C.Deck.empty())
		{
			if (C.Discard.empty()) return;
			C.Deck.swap(C.Discard);
			std::shuffle(C.Deck.begin(), C.Deck.end(), Rng);
		}
		C.Hand.push_back(C.Deck.back());
		C.Deck.pop_back();
	}
}

int Duel::CostFor(int Who, const CardDef& Card) const
{
	const Combatant& C = Combatants[Who];
	int Discount = C.PositiveAura ? C.PositiveAura->FocusDiscount : 0;
	return std::max(0, Card.Rank - Discount);
}

bool Duel::IsValidChoice(int Who, const Choice& Ch, std::string* Why) const
{
	auto Fail = [Why](const std::string& Reason) { if (Why) *Why = Reason; return false; };
	if (CurrentPhase != Phase::Plan) return Fail("The duel is over.");
	if (Who < 0 || Who >= static_cast<int>(Combatants.size())) return Fail("No such combatant.");
	const Combatant& C = Combatants[Who];
	if (!C.Alive()) return Fail("Defeated combatants can't act.");
	if (Ch.Kind == ChoiceKind::Pass) return true;
	if (C.Stunned) return Fail("Stunned: you can only pass this round.");

	const CardDef* Card = nullptr;
	if (Ch.Kind == ChoiceKind::PlayHand)
	{
		if (Ch.HandIndex < 0 || Ch.HandIndex >= static_cast<int>(C.Hand.size())) return Fail("No card in that slot.");
		Card = CardLibrary::Get().Find(C.Hand[Ch.HandIndex]);
	}
	else
	{
		if (C.RelicCard.empty()) return Fail("You have no Relic card.");
		if (RelicWait(Who) > 0) return Fail("Your Relic card is ready again in " + std::to_string(RelicWait(Who)) + " round(s).");
		Card = CardLibrary::Get().Find(C.RelicCard);
	}
	if (!Card) return Fail("Unknown card.");
	if (CostFor(Who, *Card) > C.Focus) return Fail("Not enough Focus.");

	auto ValidTarget = [&](bool WantEnemy)
	{
		if (Ch.TargetIndex < 0 || Ch.TargetIndex >= static_cast<int>(Combatants.size())) return false;
		const Combatant& T = Combatants[Ch.TargetIndex];
		return T.Alive() && (IsEnemyOf(Who, Ch.TargetIndex) == WantEnemy);
	};
	if (Card->NeedsEnemyTarget() && !ValidTarget(true)) return Fail("Pick an enemy to target.");
	if (Card->NeedsAllyTarget() && !ValidTarget(false)) return Fail("Pick an ally to target.");
	return true;
}

void Duel::SubmitChoice(int Who, const Choice& C)
{
	Pending[Who] = IsValidChoice(Who, C) ? C : Choice{};
}

bool Duel::AllPlayersSubmitted() const
{
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		if (Combatants[i].Side == Team::Players && Combatants[i].Alive() && !Pending.count(i)) return false;
	return true;
}

int Duel::FirstLiving(Team Side) const
{
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		if (Combatants[i].Side == Side && Combatants[i].Alive()) return i;
	return -1;
}

std::vector<int> Duel::ResolveTargets(int Who, TargetRule Rule, int Chosen) const
{
	const Team Mine = Combatants[Who].Side;
	const Team Theirs = Mine == Team::Players ? Team::Enemies : Team::Players;
	std::vector<int> Out;
	auto AllOf = [&](Team Side)
	{
		for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
			if (Combatants[i].Side == Side && Combatants[i].Alive()) Out.push_back(i);
	};
	auto OneOf = [&](Team Side)
	{
		// If the chosen target died before this card resolved, retarget.
		if (Chosen >= 0 && Chosen < static_cast<int>(Combatants.size()) && Combatants[Chosen].Alive() && Combatants[Chosen].Side == Side)
			Out.push_back(Chosen);
		else if (int First = FirstLiving(Side); First >= 0)
			Out.push_back(First);
	};
	switch (Rule)
	{
	case TargetRule::OneEnemy: OneOf(Theirs); break;
	case TargetRule::AllEnemies: AllOf(Theirs); break;
	case TargetRule::Self: if (Combatants[Who].Alive()) Out.push_back(Who); break;
	case TargetRule::OneAlly: OneOf(Mine); break;
	case TargetRule::AllAllies: AllOf(Mine); break;
	}
	return Out;
}

// Attacker bonus percent for a hit of this element, and which buffs it uses.
static int AttackBonus(const Combatant& A, Element Elem, const std::optional<GlobalEffect>& Global, std::vector<std::string>* UsedBuffs)
{
	int Bonus = 0;
	for (const Modifier& M : A.Buffs)
	{
		if (M.Filter == Element::Neutral || M.Filter == Elem)
		{
			Bonus += M.Percent;
			if (UsedBuffs) UsedBuffs->push_back(M.Id);
		}
	}
	if (A.PositiveAura) Bonus += A.PositiveAura->Percent;
	if (Global && (Global->Filter == Element::Neutral || Global->Filter == Elem)) Bonus += Global->Percent;
	return Bonus;
}

static int TakenBonus(const Combatant& T, Element Elem, std::vector<std::string>* UsedWeak)
{
	int Bonus = -T.GearResistPct;
	for (const Modifier& M : T.Weaknesses)
	{
		if (M.Filter == Element::Neutral || M.Filter == Elem)
		{
			Bonus += M.Percent;
			if (UsedWeak) UsedWeak->push_back(M.Id);
		}
	}
	if (T.NegativeAura) Bonus += T.NegativeAura->Percent;
	return Bonus;
}

static int Scale(int Base, int Percent) { return std::max(0, Base * (100 + Percent) / 100); }

int Duel::PreviewDamage(int Attacker, int Target, int Base, Element Elem) const
{
	// Damage order: base, attacker buffs, target weaknesses (shields come after).
	int Dmg = Scale(Base + Combatants[Attacker].GearDamage, AttackBonus(Combatants[Attacker], Elem, Global, nullptr));
	return Scale(Dmg, TakenBonus(Combatants[Target], Elem, nullptr));
}

std::string Duel::LiveCardText(int Who, const CardDef& Card, std::string* Breakdown) const
{
	std::string Text = Card.Text;
	if (Breakdown) Breakdown->clear();
	if (Who < 0 || Who >= (int)Combatants.size()) return Text;
	const Combatant& A = Combatants[Who];
	const int Bonus = AttackBonus(A, Card.Elem, Global, nullptr);
	size_t From = 0;
	for (const Effect& E : Card.Effects)
	{
		if (E.Kind != EffectKind::Damage) continue;
		const int Final = Scale(E.Amount + A.GearDamage, Bonus);
		// Swap the first whole-number match of the base amount after the last swap.
		const std::string Base = std::to_string(E.Amount);
		size_t At = From;
		while ((At = Text.find(Base, At)) != std::string::npos)
		{
			const bool DigitBefore = At > 0 && std::isdigit((unsigned char)Text[At - 1]);
			const bool DigitAfter = At + Base.size() < Text.size() && std::isdigit((unsigned char)Text[At + Base.size()]);
			if (!DigitBefore && !DigitAfter) break;
			At += Base.size();
		}
		if (At == std::string::npos) continue;
		const std::string Now = std::to_string(Final);
		Text.replace(At, Base.size(), Now);
		From = At + Now.size();
		if (Breakdown && Final != E.Amount)
		{
			std::string Line = Base;
			if (A.GearDamage) Line += " + " + std::to_string(A.GearDamage) + " gear";
			if (Bonus) Line += std::string(Bonus > 0 ? ", +" : ", ") + std::to_string(Bonus) + "% buffs";
			Line += " = " + Now;
			if (!Breakdown->empty()) *Breakdown += "\n";
			*Breakdown += Line;
		}
	}
	return Text;
}

void Duel::DealRaw(int Source, int Target, int Amount, Element Elem, bool AbsorbByShields, const std::string& Label, const std::string& CardId, std::vector<DuelEvent>& Out)
{
	Combatant& T = Combatants[Target];
	if (!T.Alive() || Amount <= 0) return;
	int Absorbed = 0;
	if (AbsorbByShields)
	{
		// Element shields that match go first, then general shields.
		for (int Pass = 0; Pass < 2 && Amount > 0; ++Pass)
		{
			for (Shield& S : T.Shields)
			{
				const bool Matches = Pass == 0 ? (S.Filter != Element::Neutral && S.Filter == Elem) : S.Filter == Element::Neutral;
				if (!Matches || Amount <= 0) continue;
				const int Take = std::min(S.Amount, Amount);
				S.Amount -= Take;
				Amount -= Take;
				Absorbed += Take;
			}
		}
		T.Shields.erase(std::remove_if(T.Shields.begin(), T.Shields.end(), [](const Shield& S) { return S.Amount <= 0; }), T.Shields.end());
	}
	T.Hp = std::max(0, T.Hp - Amount);
	std::string Text = T.Name + " takes " + std::to_string(Amount) + " from " + Label;
	if (Absorbed > 0) Text += " (" + std::to_string(Absorbed) + " absorbed by shields)";
	Out.push_back({EventKind::Damage, Source, Target, Amount, CardId, Text + "."});
	if (!T.Alive())
		Out.push_back({EventKind::Death, Source, Target, 0, "", T.Name + " is defeated."});
}

void Duel::DealHit(int Attacker, int Target, int Base, Element Elem, const std::string& CardId, std::vector<DuelEvent>& Out)
{
	Combatant& T = Combatants[Target];
	std::vector<std::string> UsedWeak;
	int Dmg = Scale(Base + Combatants[Attacker].GearDamage, AttackBonus(Combatants[Attacker], Elem, Global, nullptr));
	Dmg = Scale(Dmg, TakenBonus(T, Elem, &UsedWeak));
	// Matching weaknesses are used up by this hit.
	T.Weaknesses.erase(std::remove_if(T.Weaknesses.begin(), T.Weaknesses.end(),
		[&](const Modifier& M) { return std::find(UsedWeak.begin(), UsedWeak.end(), M.Id) != UsedWeak.end(); }), T.Weaknesses.end());
	const CardDef* Card = CardLibrary::Get().Find(CardId);
	DealRaw(Attacker, Target, Dmg, Elem, true, Card ? Card->Name : CardId, CardId, Out);
}

void Duel::HealTarget(int Source, int Target, int Amount, const std::string& Label, const std::string& CardId, std::vector<DuelEvent>& Out)
{
	Combatant& T = Combatants[Target];
	if (!T.Alive()) return;
	const int Healed = std::min(Amount, T.MaxHp - T.Hp);
	T.Hp += Healed;
	Out.push_back({EventKind::Heal, Source, Target, Healed, CardId, T.Name + " heals " + std::to_string(Healed) + " from " + Label + "."});
}

template <typename TItem>
static void AddOrRefresh(std::vector<TItem>& List, TItem Item)
{
	// The same effect never stacks with itself: a second copy replaces the first.
	for (TItem& Existing : List)
	{
		if (Existing.Id == Item.Id) { Existing = std::move(Item); return; }
	}
	List.push_back(std::move(Item));
}

void Duel::ApplyEffect(int Who, int Target, const CardDef& Card, const Effect& E, std::vector<DuelEvent>& Out)
{
	Combatant& T = Combatants[Target];
	if (!T.Alive()) return;
	auto Status = [&](const std::string& Text) { Out.push_back({EventKind::Status, Who, Target, 0, Card.Id, Text}); };

	switch (E.Kind)
	{
	case EffectKind::Damage:
		DealHit(Who, Target, E.Amount, Card.Elem, Card.Id, Out);
		break;
	case EffectKind::Burn:
	{
		const Burn B{Card.Id, Card.Name, E.Amount, E.Rounds, E.Growth, Card.Elem};
		if (Combatants[Who].RelicArmor == "cinderheart" && IsEnemyOf(Who, Target))
		{
			// Cinderheart: the whole burn goes off at once, at 150%.
			int Total = 0;
			for (int k = 0; k < B.RoundsLeft; ++k) Total += B.Damage + k * B.Growth;
			Status(Card.Name + " detonates on " + T.Name + "!");
			DealRaw(Who, Target, Total * DetonatePercent / 100, Card.Elem, true, Card.Name + " (detonated)", Card.Id, Out);
			break;
		}
		AddOrRefresh(T.Burns, B);
		Status(T.Name + " is burning (" + Card.Name + ").");
		break;
	}
	case EffectKind::Heal:
		HealTarget(Who, Target, E.Amount, Card.Name, Card.Id, Out);
		break;
	case EffectKind::Buff:
		AddOrRefresh(T.Buffs, Modifier{Card.Id, Card.Name, E.Percent, E.Filter});
		Status(T.Name + " gains " + Card.Name + ".");
		break;
	case EffectKind::Weakness:
		AddOrRefresh(T.Weaknesses, Modifier{Card.Id, Card.Name, E.Percent, E.Filter});
		Status(T.Name + " is weakened by " + Card.Name + ".");
		break;
	case EffectKind::Shield:
		AddOrRefresh(T.Shields, Shield{Card.Id, Card.Name, E.Amount, E.Filter});
		Status(T.Name + " gains a " + std::to_string(E.Amount) + " shield.");
		break;
	case EffectKind::Aura:
	{
		Aura A{Card.Id, Card.Name, E.Percent, E.Amount, E.FocusDiscount, E.Rounds, Card.Elem};
		if (IsEnemyOf(Who, Target)) { A.FocusDiscount = 0; T.NegativeAura = A; }
		else T.PositiveAura = A;
		Status(T.Name + " is under " + Card.Name + " for " + std::to_string(E.Rounds) + " rounds.");
		break;
	}
	case EffectKind::Global:
		Global = GlobalEffect{Card.Id, Card.Name, E.Percent, E.Filter};
		Out.push_back({EventKind::Status, Who, -1, 0, Card.Id, Card.Name + " now covers the ring."});
		break;
	case EffectKind::Stun:
		if (Round <= T.StunImmuneUntilRound) { Status(T.Name + " shrugs off the stun."); break; }
		T.Stunned = true;
		Status(T.Name + " is stunned.");
		break;
	case EffectKind::SpreadBurns:
		for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		{
			if (i == Target || !Combatants[i].Alive() || Combatants[i].Side != T.Side) continue;
			for (const Burn& B : T.Burns) AddOrRefresh(Combatants[i].Burns, B);
		}
		Status(T.Burns.empty() ? T.Name + " has no burns to spread." : Card.Name + " spreads " + T.Name + "'s burns.");
		break;
	case EffectKind::Dispel:
		T.Buffs.clear(); T.Shields.clear(); T.PositiveAura.reset();
		Status(T.Name + " is dispelled.");
		break;
	case EffectKind::GainFocus:
		T.Focus = std::min(FocusBank, T.Focus + E.Amount);
		Status(T.Name + " gains " + std::to_string(E.Amount) + " Focus.");
		break;
	case EffectKind::Cleanse:
		T.Weaknesses.clear(); T.Burns.clear(); T.NegativeAura.reset();
		Status(T.Name + " is cleansed.");
		break;
	}
}

void Duel::Act(int Who, const Choice& Ch, std::vector<DuelEvent>& Out)
{
	Combatant& C = Combatants[Who];
	if (!C.Alive()) return;
	if (C.Stunned)
	{
		C.Stunned = false;
		C.StunImmuneUntilRound = Round + 1;
		Out.push_back({EventKind::Info, Who, -1, 0, "", C.Name + " is stunned and loses the turn."});
		return;
	}
	if (Ch.Kind == ChoiceKind::Pass || !IsValidChoice(Who, Ch))
	{
		Out.push_back({EventKind::Info, Who, -1, 0, "", C.Name + " passes."});
		return;
	}

	std::string CardId;
	if (Ch.Kind == ChoiceKind::PlayHand)
	{
		CardId = C.Hand[Ch.HandIndex];
		C.Hand.erase(C.Hand.begin() + Ch.HandIndex);
		C.Discard.push_back(CardId);
	}
	else
	{
		CardId = C.RelicCard;
		C.RelicReadyRound = Round + RelicCooldownRounds;
	}
	const CardDef& Card = *CardLibrary::Get().Find(CardId);
	C.Focus -= CostFor(Who, Card);
	Out.push_back({EventKind::CardPlayed, Who, Ch.TargetIndex, Card.Rank, Card.Id, C.Name + " plays " + Card.Name + "."});

	// Buffs that match the card's element are used up by this card, after every
	// target is hit, so an area card gets the bonus on each enemy.
	std::vector<std::string> UsedBuffs;
	bool Hits = false;
	for (const Effect& E : Card.Effects) Hits |= E.Kind == EffectKind::Damage;
	if (Hits) AttackBonus(C, Card.Elem, Global, &UsedBuffs);

	for (const Effect& E : Card.Effects)
		for (int Target : ResolveTargets(Who, E.Target, Ch.TargetIndex))
			ApplyEffect(Who, Target, Card, E, Out);

	Combatant& After = Combatants[Who];
	After.Buffs.erase(std::remove_if(After.Buffs.begin(), After.Buffs.end(),
		[&](const Modifier& M) { return std::find(UsedBuffs.begin(), UsedBuffs.end(), M.Id) != UsedBuffs.end(); }), After.Buffs.end());
}

void Duel::Upkeep(std::vector<DuelEvent>& Out)
{
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
	{
		Combatant& C = Combatants[i];
		if (!C.Alive()) continue;

		// Burns tick: shields still absorb, negative auras still add.
		for (Burn& B : C.Burns)
		{
			const int Dmg = Scale(B.Damage, (C.NegativeAura ? C.NegativeAura->Percent : 0)
				+ (Global && (Global->Filter == Element::Neutral || Global->Filter == B.Elem) ? Global->Percent : 0));
			DealRaw(-1, i, Dmg, B.Elem, true, B.Name, B.Id, Out);
			B.Damage += B.Growth;
			--B.RoundsLeft;
		}
		if (!C.Alive()) continue;
		C.Burns.erase(std::remove_if(C.Burns.begin(), C.Burns.end(), [](const Burn& B) { return B.RoundsLeft <= 0; }), C.Burns.end());

		if (C.NegativeAura)
		{
			if (C.NegativeAura->PerRound > 0) DealRaw(-1, i, C.NegativeAura->PerRound, C.NegativeAura->Elem, true, C.NegativeAura->Name, C.NegativeAura->Id, Out);
			if (--C.NegativeAura->RoundsLeft <= 0)
			{
				Out.push_back({EventKind::Status, -1, i, 0, C.NegativeAura->Id, C.NegativeAura->Name + " fades from " + C.Name + "."});
				C.NegativeAura.reset();
			}
		}
		if (!C.Alive()) continue;
		if (C.PositiveAura)
		{
			if (C.PositiveAura->PerRound > 0) HealTarget(-1, i, C.PositiveAura->PerRound, C.PositiveAura->Name, C.PositiveAura->Id, Out);
			if (--C.PositiveAura->RoundsLeft <= 0)
			{
				Out.push_back({EventKind::Status, -1, i, 0, C.PositiveAura->Id, C.PositiveAura->Name + " fades from " + C.Name + "."});
				C.PositiveAura.reset();
			}
		}

		// +1 Focus a round, played or passed; unspent Focus carries over, up to the bank.
		C.Focus = std::min(FocusBank, C.Focus + FocusPerRound);
		Draw(i, 1);
	}
}

void Duel::CheckEnd(std::vector<DuelEvent>& Out)
{
	if (CurrentPhase != Phase::Plan) return;
	if (FirstLiving(Team::Enemies) < 0)
	{
		CurrentPhase = Phase::Victory;
		Out.push_back({EventKind::Result, -1, -1, 1, "", "Victory!"});
	}
	else if (FirstLiving(Team::Players) < 0)
	{
		CurrentPhase = Phase::Defeat;
		Out.push_back({EventKind::Result, -1, -1, 0, "", "Defeat."});
	}
}

Choice Duel::SuggestChoice(int Who) const
{
	const Combatant& C = Combatants[Who];
	Choice Best;
	if (!C.Alive() || C.Stunned) return Best;

	// Target: the living opponent with the least health.
	int Foe = -1;
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		if (IsEnemyOf(Who, i) && Combatants[i].Alive() && (Foe < 0 || Combatants[i].Hp < Combatants[Foe].Hp)) Foe = i;
	if (Foe < 0) return Best;

	const bool Hurt = C.Hp * 100 < C.MaxHp * 45;
	int BestScore = 0;
	auto Consider = [&](const CardDef& Card, Choice Ch)
	{
		Ch.TargetIndex = Card.NeedsAllyTarget() ? Who : Foe;
		if (!IsValidChoice(Who, Ch)) return;
		int Score = Card.Rank * 10;
		switch (Card.Type)
		{
		case CardType::Heal: Score = Hurt ? 200 : 0; break;
		case CardType::Shield: Score = C.Shields.empty() ? (Hurt ? 150 : Score) : 0; break;
		case CardType::Global: Score = (Global && Global->Id == Card.Id) ? 0 : Score; break;
		case CardType::Buff:
			Score = std::any_of(C.Buffs.begin(), C.Buffs.end(), [&](const Modifier& M) { return M.Id == Card.Id; }) ? 0 : 15;
			break;
		case CardType::Weakness:
			Score = std::any_of(Combatants[Foe].Weaknesses.begin(), Combatants[Foe].Weaknesses.end(), [&](const Modifier& M) { return M.Id == Card.Id; }) ? 0 : 12;
			break;
		case CardType::Aura: Score = Combatants[Foe].NegativeAura ? 0 : Score; break;
		case CardType::Burn:
			if (Card.Effects[0].Kind == EffectKind::SpreadBurns && Combatants[Foe].Burns.empty()) Score = 5;
			break;
		default: break;
		}
		if (Card.Type == CardType::Strike && Score < 6) Score = 6; // free pokes are better than nothing
		if (Card.Effects[0].Kind == EffectKind::GainFocus) Score = 8;
		if (Card.Legendary) Score += 20;
		if (C.RelicArmor == "cinderheart" && std::any_of(Card.Effects.begin(), Card.Effects.end(), [](const Effect& E) { return E.Kind == EffectKind::Burn; })) Score += 30;
		if (Score > BestScore) { BestScore = Score; Best = Ch; }
	};

	for (int h = 0; h < static_cast<int>(C.Hand.size()); ++h)
		if (const CardDef* Card = CardLibrary::Get().Find(C.Hand[h])) Consider(*Card, Choice{ChoiceKind::PlayHand, h, -1});
	if (!C.RelicCard.empty() && RelicWait(Who) == 0)
		if (const CardDef* Card = CardLibrary::Get().Find(C.RelicCard)) Consider(*Card, Choice{ChoiceKind::PlayRelic, -1, -1});

	// Saving up: if a much bigger card is one or two rounds away, spend nothing
	// now (free cards don't cost Focus, so those are still fine to play).
	if (!Hurt && Best.Kind != ChoiceKind::Pass)
	{
		const CardDef* Picked = CardLibrary::Get().Find(Best.Kind == ChoiceKind::PlayRelic ? C.RelicCard : C.Hand[Best.HandIndex]);
		const int PickedCost = Picked ? CostFor(Who, *Picked) : 0;
		for (const std::string& Id : C.Hand)
		{
			const CardDef* Big = CardLibrary::Get().Find(Id);
			if (!Big || Big->Type == CardType::Heal || Big->Type == CardType::Shield) continue;
			const int BigCost = CostFor(Who, *Big);
			if (PickedCost > 0 && BigCost > C.Focus && BigCost <= C.Focus + 2 && Big->Rank * 10 >= BestScore + 20)
				return Choice{};
		}
	}
	return Best;
}

std::vector<DuelEvent> Duel::ResolveRound()
{
	std::vector<DuelEvent> Out;
	if (CurrentPhase != Phase::Plan) return Out;

	// Enemies decide now, from the same state the players planned against.
	std::map<int, Choice> Picks = Pending;
	for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		if (Combatants[i].Side == Team::Enemies) Picks[i] = SuggestChoice(i);
	Pending.clear();

	// Reveal and resolve: players first, then enemies (guess; the doc leaves
	// player-first vs initiative open).
	for (Team Side : {Team::Players, Team::Enemies})
	{
		for (int i = 0; i < static_cast<int>(Combatants.size()); ++i)
		{
			if (Combatants[i].Side != Side) continue;
			Act(i, Picks.count(i) ? Picks[i] : Choice{}, Out);
			CheckEnd(Out);
			if (CurrentPhase != Phase::Plan) return Out;
		}
	}

	Upkeep(Out);
	CheckEnd(Out);
	if (CurrentPhase == Phase::Plan)
	{
		++Round;
		Out.push_back({EventKind::RoundStart, -1, -1, Round, "", "Round " + std::to_string(Round)});
	}
	return Out;
}

} // namespace SnowmanDuel

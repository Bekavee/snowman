// Snowman card duel rules. Plain C++17 with no Unreal types, so the rules can be
// tested outside the engine and then driven by the Unreal layer (FDuelSession).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace SnowmanDuel
{
constexpr int HandSize = 8;          // confirmed
constexpr int MinRank = 0;           // rank 0 cards are free openers
constexpr int MaxRank = 7;           // confirmed
constexpr int TurnSeconds = 20;      // confirmed: plan timer, enforced by the Unreal layer
// Focus (mana): you gain 1 Focus every round, whether you play a card or pass,
// so big cards take saving up (Branden's rule). Rank 0 cards cost nothing.
constexpr int StartingFocus = 1;     // guess
constexpr int FocusPerRound = 1;     // confirmed
constexpr int FocusBank = 10;        // guess: most Focus you can hold

enum class Element : uint8_t { Neutral, Fire, Storm, Nature, Stone };
enum class Team : uint8_t { Players, Enemies };

// What a card is shown as in the UI (its main effect).
enum class CardType : uint8_t { Strike, Burn, Heal, Buff, Weakness, Shield, Aura, Global, Control };

enum class EffectKind : uint8_t
{
	Damage,      // Amount damage
	Burn,        // Amount per round for Rounds, growing by Growth each tick
	Heal,        // Amount health
	Buff,        // +Percent to the holder's next hit of Filter element (Neutral = any)
	Weakness,    // target takes +Percent from the next hit of Filter element
	Shield,      // absorbs Amount; Filter element only, or anything if Neutral
	Aura,        // lasting effect for Rounds: positive on allies, negative on enemies
	Global,      // ring-wide: +Percent to all Filter damage, until replaced
	Stun,        // target skips its next action
	SpreadBurns, // copy every burn on the target to all of its allies
	Dispel,      // remove buffs, shields and positive aura from the target
	Cleanse,     // remove weaknesses, burns and negative aura from the target
	GainFocus,   // the target gains Amount Focus
};

enum class TargetRule : uint8_t { OneEnemy, AllEnemies, Self, OneAlly, AllAllies };

struct Effect
{
	EffectKind Kind = EffectKind::Damage;
	TargetRule Target = TargetRule::OneEnemy;
	int Amount = 0;
	int Rounds = 0;
	int Growth = 0;
	int Percent = 0;
	Element Filter = Element::Neutral;
	int FocusDiscount = 0; // aura only: cards cost this much less (min 1)
};

struct CardDef
{
	std::string Id;
	std::string Name;
	std::string Text;
	Element Elem = Element::Neutral;
	CardType Type = CardType::Strike;
	int Rank = 1; // Focus cost equals rank
	bool Legendary = false;
	std::vector<Effect> Effects;

	// The card asks the player to pick an enemy or an ally.
	bool NeedsEnemyTarget() const;
	bool NeedsAllyTarget() const;
};

struct Burn { std::string Id; std::string Name; int Damage = 0; int RoundsLeft = 0; int Growth = 0; Element Elem = Element::Fire; };
struct Modifier { std::string Id; std::string Name; int Percent = 0; Element Filter = Element::Neutral; };
struct Shield { std::string Id; std::string Name; int Amount = 0; Element Filter = Element::Neutral; };
struct Aura
{
	std::string Id; std::string Name;
	int Percent = 0;        // positive: +damage dealt. negative: +damage taken
	int PerRound = 0;       // positive: heal per round. negative: damage per round
	int FocusDiscount = 0;  // positive only
	int RoundsLeft = 0;
	Element Elem = Element::Neutral;
};
struct GlobalEffect { std::string Id; std::string Name; int Percent = 0; Element Filter = Element::Neutral; };

struct Combatant
{
	std::string Name;
	Team Side = Team::Players;
	Element Class = Element::Neutral;
	int Hp = 0;
	int MaxHp = 0;
	int Level = 0;   // 1-50 for creatures (shown only in duels); 0 = not shown
	int Focus = 0;

	std::vector<std::string> Deck;    // draw pile, back = top
	std::vector<std::string> Hand;    // up to HandSize
	std::vector<std::string> Discard;

	// Relic weapon card: outside the deck, always in hand, with a cooldown of
	// RelicCooldownRounds after each use.
	std::string RelicCard;
	int RelicReadyRound = 0; // the round it can be played again

	// Relic chest piece (one at a time). "cinderheart": burns you put on an
	// enemy explode at once for 150% of their full damage instead of ticking.
	std::string RelicArmor;

	// From equipped gear: flat damage added to each card hit, and percent
	// less damage taken from card hits.
	int GearDamage = 0;
	int GearResistPct = 0;

	std::vector<Modifier> Buffs;      // different buffs stack, same id refreshes
	std::vector<Modifier> Weaknesses; // same rule
	std::vector<Shield> Shields;
	std::vector<Burn> Burns;
	std::optional<Aura> PositiveAura; // one of each kind; a new one replaces the old
	std::optional<Aura> NegativeAura;
	bool Stunned = false;
	int StunImmuneUntilRound = 0; // no stun-locks: after losing a turn, immune for a round

	bool Alive() const { return Hp > 0; }
	int ShieldTotal() const;
};

enum class ChoiceKind : uint8_t { Pass, PlayHand, PlayRelic };

struct Choice
{
	ChoiceKind Kind = ChoiceKind::Pass;
	int HandIndex = -1;    // for PlayHand
	int TargetIndex = -1;  // index into Combatants, for cards that need a target
};

enum class Phase : uint8_t { Plan, Victory, Defeat };

enum class EventKind : uint8_t { Info, CardPlayed, Damage, Heal, Status, Death, RoundStart, Result };

struct DuelEvent
{
	EventKind Kind = EventKind::Info;
	int Source = -1;
	int Target = -1;
	int Value = 0;
	std::string CardId; // the card (or burn/aura) behind this event, when there is one
	std::string Text;
};

class CardLibrary
{
public:
	static const CardLibrary& Get();
	const CardDef* Find(const std::string& Id) const;
	const std::map<std::string, CardDef>& All() const { return Cards; }

private:
	CardLibrary();
	void Add(CardDef Card);
	std::map<std::string, CardDef> Cards;
};

class Duel
{
public:
	explicit Duel(uint32_t Seed = 1);

	// Setup. Call AddCombatant for everyone, then Start.
	int AddCombatant(Combatant C);
	void Start();

	// Planning. Players submit choices (a timeout is a Pass). Enemy choices are
	// made by the AI inside ResolveRound. Picks stay hidden until the reveal.
	bool IsValidChoice(int Who, const Choice& C, std::string* Why = nullptr) const;
	void SubmitChoice(int Who, const Choice& C);
	bool AllPlayersSubmitted() const;

	// Reveal and resolve: players act, then enemies, then upkeep. Returns the
	// events of this round in order, for the UI to animate.
	std::vector<DuelEvent> ResolveRound();

	// Queries
	Phase GetPhase() const { return CurrentPhase; }
	int GetRound() const { return Round; }
	// Rounds until a combatant's Relic card can be played again (0 = ready).
	int RelicWait(int Who) const { return std::max(0, Combatants[Who].RelicReadyRound - Round); }
	const std::vector<Combatant>& GetCombatants() const { return Combatants; }
	const Combatant& Get(int Who) const { return Combatants[Who]; }
	const std::optional<GlobalEffect>& GetGlobal() const { return Global; }
	int CostFor(int Who, const CardDef& Card) const;
	const std::vector<DuelEvent>& GetStartEvents() const { return StartEvents; }

	// The AI's pick for anyone: used for enemies, and for an auto-play button.
	Choice SuggestChoice(int Who) const;

	// Damage a card hit would do before shields, for previews and tests.
	int PreviewDamage(int Attacker, int Target, int Base, Element Elem) const;

	// The card's rules text with its damage numbers as they would hit right now
	// for this caster: base + gear damage, then their buffs, aura and the global
	// effect. Target weaknesses and resist are not included. Breakdown (optional)
	// gets a short "how we got there" line, empty when nothing changes.
	std::string LiveCardText(int Who, const CardDef& Card, std::string* Breakdown = nullptr) const;

private:
	void Act(int Who, const Choice& C, std::vector<DuelEvent>& Out);
	void ApplyEffect(int Who, int Target, const CardDef& Card, const Effect& E, std::vector<DuelEvent>& Out);
	void DealHit(int Attacker, int Target, int Base, Element Elem, const std::string& CardId, std::vector<DuelEvent>& Out);
	void DealRaw(int Source, int Target, int Amount, Element Elem, bool AbsorbByShields, const std::string& Label, const std::string& CardId, std::vector<DuelEvent>& Out);
	void HealTarget(int Source, int Target, int Amount, const std::string& Label, const std::string& CardId, std::vector<DuelEvent>& Out);
	void Upkeep(std::vector<DuelEvent>& Out);
	void Draw(int Who, int Count);
	void CheckEnd(std::vector<DuelEvent>& Out);
	std::vector<int> ResolveTargets(int Who, TargetRule Rule, int Chosen) const;
	int FirstLiving(Team Side) const;
	bool IsEnemyOf(int A, int B) const { return Combatants[A].Side != Combatants[B].Side; }

	std::vector<Combatant> Combatants;
	std::map<int, Choice> Pending;
	std::optional<GlobalEffect> Global;
	Phase CurrentPhase = Phase::Plan;
	int Round = 0;
	std::mt19937 Rng;
	std::vector<DuelEvent> StartEvents;
};

// Ready-made combatants for the first playable slice.
Combatant MakeFireWarden();
Combatant MakeRimebornBrute();
Combatant MakeHollowStormcaller();

constexpr int DetonatePercent = 150;
constexpr int RelicCooldownRounds = 3; // Branden may tune this
const char* RelicArmorName(const std::string& Id);
const char* RelicArmorText(const std::string& Id);
const char* ElementName(Element E);
const char* CardTypeName(CardType T);

} // namespace SnowmanDuel

#include "DuelSession.h"
#include "SpellFx.h"

using namespace SnowmanDuel;

namespace
{
constexpr float SecondsPerEvent = 1.1f;   // a card play: cast, travel, impact
constexpr float SpotlightSeconds = 1.4f;
constexpr int32 MaxLogLines = 9;
}

FDuelSession::FDuelSession(const Combatant& Player, const TArray<Combatant>& Enemies, uint32 Seed)
	: Duel(Seed)
{
	PlayerIndex = Duel.AddCombatant(Player);
	for (const Combatant& Enemy : Enemies)
	{
		Duel.AddCombatant(Enemy);
	}
	Duel.Start();

	for (const Combatant& C : Duel.GetCombatants())
	{
		ShownHp.Add(C.Hp);
	}
	AddLog(TEXT("The duel begins. Pick a card before the timer runs out."));
}

void FDuelSession::AddLog(const FString& Line)
{
	Log.Add(Line);
	while (Log.Num() > MaxLogLines)
	{
		Log.RemoveAt(0);
	}
}

void FDuelSession::Tick(float DeltaSeconds)
{
	if (!SpotlightCard.IsEmpty())
	{
		SpotlightAge += DeltaSeconds;
		if (SpotlightAge > SpotlightSeconds)
		{
			SpotlightCard.Reset();
			SpotlightCaster = INDEX_NONE;
			++Version;
		}
	}

	if (bPlayingBack)
	{
		EventTimer -= DeltaSeconds;
		while (EventTimer <= 0.f && bPlayingBack)
		{
			if (QueuePos >= Queue.Num())
			{
				// Playback done: show the true state and start the next plan phase.
				bPlayingBack = false;
				Highlight = INDEX_NONE;
				for (int32 i = 0; i < ShownHp.Num(); ++i)
				{
					ShownHp[i] = Duel.Get(i).Hp;
				}
				TimeLeft = TurnSeconds;
				++Version;
				break;
			}

			const DuelEvent& E = Queue[QueuePos++];
			if (E.Kind == EventKind::Damage && ShownHp.IsValidIndex(E.Target))
			{
				ShownHp[E.Target] = FMath::Max(0, ShownHp[E.Target] - E.Value);
			}
			else if (E.Kind == EventKind::Heal && ShownHp.IsValidIndex(E.Target))
			{
				ShownHp[E.Target] = FMath::Min(Duel.Get(E.Target).MaxHp, ShownHp[E.Target] + E.Value);
			}
			Highlight = E.Source;
			if (E.Kind == EventKind::CardPlayed)
			{
				SpotlightCard = UTF8_TO_TCHAR(E.CardId.c_str());
				SpotlightCaster = E.Source;
				SpotlightAge = 0.f;
			}
			AddLog(UTF8_TO_TCHAR(E.Text.c_str()));
			if (OnEventShown)
			{
				OnEventShown(E);
			}
			// Card plays get a longer beat, small status lines a shorter one.
			// Big spells get as long as their field animation needs to land.
			float Beat = (E.Kind == EventKind::CardPlayed || E.Kind == EventKind::Result) ? SecondsPerEvent : SecondsPerEvent * 0.4f;
			if (E.Kind == EventKind::CardPlayed)
			{
				if (const CardDef* Played = CardLibrary::Get().Find(E.CardId))
				{
					Beat = SpellFx::LeadTime(*Played, SecondsPerEvent);
				}
			}
			EventTimer += Beat;
			++Version;
		}
		return;
	}

	if (!IsPlanning())
	{
		return;
	}

	TimeLeft -= DeltaSeconds;
	if (TimeLeft <= 0.f)
	{
		TimeLeft = 0.f;
		AddLog(TEXT("Time's up: you pass."));
		Submit(Choice{});
	}
}

bool FDuelSession::IsValidTarget(int32 Index) const
{
	if (!bTargeting)
	{
		return false;
	}
	Choice Test = PendingChoice;
	Test.TargetIndex = Index;
	return Duel.IsValidChoice(PlayerIndex, Test);
}

void FDuelSession::ClickCard(int32 HandIndex)
{
	if (!IsPlanning())
	{
		return;
	}

	Choice C;
	C.Kind = HandIndex == INDEX_NONE ? ChoiceKind::PlayRelic : ChoiceKind::PlayHand;
	C.HandIndex = HandIndex;

	const Combatant& Me = Duel.Get(PlayerIndex);
	const std::string& Id = HandIndex == INDEX_NONE ? Me.RelicCard : Me.Hand[HandIndex];
	const CardDef* Card = CardLibrary::Get().Find(Id);
	if (!Card)
	{
		return;
	}

	if (Card->NeedsEnemyTarget() || Card->NeedsAllyTarget())
	{
		TArray<int32> Targets;
		for (int32 i = 0; i < static_cast<int32>(Duel.GetCombatants().size()); ++i)
		{
			Choice Test = C;
			Test.TargetIndex = i;
			if (Duel.IsValidChoice(PlayerIndex, Test))
			{
				Targets.Add(i);
			}
		}
		// With only one valid target, skip the targeting step.
		if (Targets.Num() == 1)
		{
			C.TargetIndex = Targets[0];
		}
		else if (Targets.Num() > 1)
		{
			bTargeting = true;
			PendingChoice = C;
			Hint = FString::Printf(TEXT("Pick a target for %s."), UTF8_TO_TCHAR(Card->Name.c_str()));
			++Version;
			return;
		}
	}

	std::string Why;
	if (!Duel.IsValidChoice(PlayerIndex, C, &Why))
	{
		Hint = UTF8_TO_TCHAR(Why.c_str());
		++Version;
		return;
	}
	Submit(C);
}

void FDuelSession::ClickCombatant(int32 Index)
{
	if (!bTargeting || !IsValidTarget(Index))
	{
		return;
	}
	Choice C = PendingChoice;
	C.TargetIndex = Index;
	bTargeting = false;
	Submit(C);
}

void FDuelSession::CancelTargeting()
{
	bTargeting = false;
	Hint.Reset();
	++Version;
}

void FDuelSession::Pass()
{
	if (IsPlanning())
	{
		Submit(Choice{});
	}
}

void FDuelSession::Submit(const Choice& InChoice)
{
	bTargeting = false;
	Hint.Reset();
	Duel.SubmitChoice(PlayerIndex, InChoice);
	Queue = TArray<DuelEvent>();
	for (const DuelEvent& E : Duel.ResolveRound())
	{
		Queue.Add(E);
	}
	QueuePos = 0;
	EventTimer = 0.f;
	bPlayingBack = true;
	++Version;
}

FString DescribeStatus(const SnowmanDuel::Combatant& C, bool bLong)
{
	using namespace SnowmanDuel;
	auto S = [](const std::string& X) { return FString(UTF8_TO_TCHAR(X.c_str())); };
	auto Elem = [](Element E) { return E == Element::Neutral ? FString() : FString(UTF8_TO_TCHAR(ElementName(E))) + TEXT(" "); };
	TArray<FString> Lines;
	if (C.Stunned) Lines.Add(bLong ? FString(TEXT("Stunned: skips the next turn.")) : FString(TEXT("STUN")));
	for (const Shield& X : C.Shields)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: shield absorbs %d more %sdamage."), *S(X.Name), X.Amount, *Elem(X.Filter)) : FString::Printf(TEXT("Shield %d"), X.Amount));
	for (const Modifier& X : C.Buffs)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: next %shit deals +%d%%."), *S(X.Name), *Elem(X.Filter), X.Percent) : FString::Printf(TEXT("+%d%% %s"), X.Percent, *Elem(X.Filter).TrimEnd()));
	for (const Modifier& X : C.Weaknesses)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: takes +%d%% from the next %shit."), *S(X.Name), X.Percent, *Elem(X.Filter)) : FString::Printf(TEXT("Weak %d%%"), X.Percent));
	for (const Burn& X : C.Burns)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: burning for %d a round, %d round(s) left%s."), *S(X.Name), X.Damage, X.RoundsLeft, X.Growth ? *FString::Printf(TEXT(", +%d each round"), X.Growth) : TEXT(""))
			: FString::Printf(TEXT("Burn %d x%d"), X.Damage, X.RoundsLeft));
	if (C.PositiveAura)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: aura, %d round(s) left."), *S(C.PositiveAura->Name), C.PositiveAura->RoundsLeft) : S(C.PositiveAura->Name));
	if (C.NegativeAura)
		Lines.Add(bLong ? FString::Printf(TEXT("%s: takes +%d%% damage from every hit, %d round(s) left."), *S(C.NegativeAura->Name), FMath::Abs(C.NegativeAura->Percent), C.NegativeAura->RoundsLeft)
			: FString::Printf(TEXT("Hex %d"), C.NegativeAura->RoundsLeft));
	if (bLong)
	{
		if (!C.RelicArmor.empty())
			Lines.Add(FString::Printf(TEXT("Relic: %s. %s"), UTF8_TO_TCHAR(RelicArmorName(C.RelicArmor)), UTF8_TO_TCHAR(RelicArmorText(C.RelicArmor))));
		const FString Head = FString::Printf(TEXT("%s   %d / %d HP"), *S(C.Name), C.Hp, C.MaxHp);
		if (Lines.Num() == 0) Lines.Add(TEXT("No effects."));
		return Head + TEXT("\n") + FString::Join(Lines, TEXT("\n"));
	}
	return FString::Join(Lines, TEXT("  "));
}

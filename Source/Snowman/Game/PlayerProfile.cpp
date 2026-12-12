#include "PlayerProfile.h"

const TArray<FGearItem>& GearCatalog()
{
	// Every piece gives +2% damage (Branden). Common set: +200 health, +7% resist (base 900 health).
	static const TArray<FGearItem> All = {
		{ TEXT("leather_cap"), TEXT("Leather Cap"), EGearSlot::Hat, EGearTier::Common, TEXT(""), 40, 2, 2 },
		{ TEXT("leather_bracers"), TEXT("Leather Bracers"), EGearSlot::Arms, EGearTier::Common, TEXT(""), 30, 2, 0 },
		{ TEXT("padded_vest"), TEXT("Padded Vest"), EGearSlot::Chest, EGearTier::Common, TEXT(""), 80, 2, 3 },
		{ TEXT("leather_leggings"), TEXT("Leather Leggings and Boots"), EGearSlot::Legs, EGearTier::Common, TEXT(""), 50, 2, 2 },
		{ TEXT("ember_crown"), TEXT("Ember Crown"), EGearSlot::Hat, EGearTier::Legendary, TEXT(""), 80, 2, 2 },
		{ TEXT("steel_vambraces"), TEXT("Steel Vambraces"), EGearSlot::Arms, EGearTier::Legendary, TEXT(""), 60, 2, 2 },
		{ TEXT("flamebound_greaves"), TEXT("Flamebound Greaves"), EGearSlot::Legs, EGearTier::Legendary, TEXT(""), 100, 2, 5 },
		{ TEXT("cinderheart"), TEXT("Cinderheart Chestpiece"), EGearSlot::Chest, EGearTier::Relic, TEXT("cinderheart"), 120, 2, 3 },
	};
	return All;
}

const FGearItem* FindGear(const FString& Id)
{
	return GearCatalog().FindByPredicate([&](const FGearItem& G) { return G.Id == Id; });
}

const TCHAR* GearSlotName(EGearSlot Slot)
{
	switch (Slot)
	{
	case EGearSlot::Hat: return TEXT("Hat");
	case EGearSlot::Arms: return TEXT("Arms");
	case EGearSlot::Chest: return TEXT("Chest");
	default: return TEXT("Legs and boots");
	}
}

const TCHAR* GearTierName(EGearTier Tier)
{
	switch (Tier)
	{
	case EGearTier::Legendary: return TEXT("Legendary");
	case EGearTier::Relic: return TEXT("Relic");
	default: return TEXT("Common");
	}
}

bool FPlayerProfile::ToggleGear(const FString& Id, FString& OutWhy)
{
	const FGearItem* Item = FindGear(Id);
	if (!Item || !Gear.Contains(Id)) { OutWhy = TEXT("You don't have that."); return false; }
	if (Equipped.FindRef(Item->Slot) == Id)
	{
		Equipped.Remove(Item->Slot);
		return true;
	}
	if (Item->Tier == EGearTier::Relic)
	{
		// One Relic armor piece at a time: swap out any other Relic.
		for (auto It = Equipped.CreateIterator(); It; ++It)
		{
			const FGearItem* Other = FindGear(It.Value());
			if (Other && Other->Tier == EGearTier::Relic) It.RemoveCurrent();
		}
	}
	Equipped.Add(Item->Slot, Id);
	return true;
}

FString FPlayerProfile::RelicArmorEffect() const
{
	for (const auto& Pair : Equipped)
	{
		const FGearItem* Item = FindGear(Pair.Value);
		if (Item && Item->Tier == EGearTier::Relic) return Item->RelicEffect;
	}
	return FString();
}

FPlayerProfile::FPlayerProfile()
{
	// Starter collection: the Warden's deck plus a few spares to swap in.
	Collection = {
		{ TEXT("cinder_flick"), 3 }, { TEXT("meditate"), 2 }, { TEXT("ember_bolt"), 3 }, { TEXT("kindle"), 3 },
		{ TEXT("scorch"), 2 }, { TEXT("stoke"), 2 }, { TEXT("flame_lance"), 2 }, { TEXT("inferno"), 1 },
		{ TEXT("smolder"), 1 }, { TEXT("wildfire"), 1 }, { TEXT("ash_ward"), 2 }, { TEXT("mend"), 2 }, { TEXT("heat_wave"), 1 },
	};
	for (const std::string& Id : SnowmanDuel::MakeFireWarden().Deck)
	{
		Deck.Add(UTF8_TO_TCHAR(Id.c_str()));
	}
	Wands = { SnowmanVisuals::EWeapon::Common, SnowmanVisuals::EWeapon::Legendary, SnowmanVisuals::EWeapon::Relic };
	for (const FGearItem& G : GearCatalog())
	{
		Gear.Add(G.Id);
	}
	// Start in the common set; the Relic chest waits in the backpack.
	Equipped = { { EGearSlot::Hat, TEXT("leather_cap") }, { EGearSlot::Arms, TEXT("leather_bracers") },
		{ EGearSlot::Chest, TEXT("padded_vest") }, { EGearSlot::Legs, TEXT("leather_leggings") } };
}

int32 FPlayerProfile::CountInDeck(const FString& Id) const
{
	int32 N = 0;
	for (const FString& C : Deck)
	{
		N += (C == Id) ? 1 : 0;
	}
	return N;
}

bool FPlayerProfile::AddToDeck(const FString& Id, FString& OutWhy)
{
	const int32 Owned = Collection.FindRef(Id);
	const int32 In = CountInDeck(Id);
	if (Deck.Num() >= MaxDeck) { OutWhy = FString::Printf(TEXT("Deck is full (%d cards)."), MaxDeck); return false; }
	if (In >= Owned) { OutWhy = TEXT("You don't own another copy."); return false; }
	if (In >= MaxCopies) { OutWhy = FString::Printf(TEXT("Max %d copies of a card."), MaxCopies); return false; }
	Deck.Add(Id);
	return true;
}

bool FPlayerProfile::RemoveFromDeck(const FString& Id, FString& OutWhy)
{
	if (Deck.Num() <= MinDeck) { OutWhy = FString::Printf(TEXT("A deck needs at least %d cards."), MinDeck); return false; }
	const int32 Index = Deck.Find(Id);
	if (Index == INDEX_NONE) { OutWhy = TEXT("That card isn't in your deck."); return false; }
	Deck.RemoveAt(Index);
	return true;
}

FString FPlayerProfile::RelicCardForWand() const
{
	return Wand == SnowmanVisuals::EWeapon::Relic ? FString(TEXT("sunfall")) : FString();
}

FCharacterStats FPlayerProfile::Stats() const
{
	FCharacterStats S;
	S.BaseHealth = S.Health = BaseHealth;
	for (const auto& Pair : Equipped)
	{
		if (const FGearItem* Item = FindGear(Pair.Value))
		{
			S.Health += Item->Health;
			S.DamagePct += Item->DamagePct;
			S.ResistPct += Item->ResistPct;
		}
	}
	return S;
}

SnowmanDuel::Combatant FPlayerProfile::MakeCombatant() const
{
	SnowmanDuel::Combatant C = SnowmanDuel::MakeFireWarden();
	C.Deck.clear();
	for (const FString& Id : Deck)
	{
		C.Deck.push_back(TCHAR_TO_UTF8(*Id));
	}
	C.RelicCard = TCHAR_TO_UTF8(*RelicCardForWand());
	C.RelicArmor = TCHAR_TO_UTF8(*RelicArmorEffect());
	const FCharacterStats S = Stats();
	C.Hp = C.MaxHp = S.Health;
	C.GearDamagePct = S.DamagePct;
	C.GearResistPct = S.ResistPct;
	return C;
}

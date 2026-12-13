#include "PlayerProfile.h"
#include "WeaponBuilder.h"

const TArray<FGearItem>& GearCatalog()
{
	// Every piece gives +2 damage (Branden). Common set: +200 health, +7% resist (base 900 health).
	static const TArray<FGearItem> All = {
		{ TEXT("leather_cap"), TEXT("Leather Cap"), EGearSlot::Hat, EGearTier::Common, TEXT(""), 40, 2, 2 },
		{ TEXT("leather_bracers"), TEXT("Leather Bracers"), EGearSlot::Arms, EGearTier::Common, TEXT(""), 30, 2, 0 },
		{ TEXT("padded_vest"), TEXT("Padded Vest"), EGearSlot::Chest, EGearTier::Common, TEXT(""), 80, 2, 3 },
		{ TEXT("leather_leggings"), TEXT("Leather Leggings and Boots"), EGearSlot::Legs, EGearTier::Common, TEXT(""), 50, 2, 2 },
		{ TEXT("ember_crown"), TEXT("Ember Crown"), EGearSlot::Hat, EGearTier::Legendary, TEXT(""), 80, 2, 2 },
		{ TEXT("steel_vambraces"), TEXT("Steel Vambraces"), EGearSlot::Arms, EGearTier::Legendary, TEXT(""), 60, 2, 2 },
		{ TEXT("flamebound_greaves"), TEXT("Flamebound Greaves"), EGearSlot::Legs, EGearTier::Legendary, TEXT(""), 100, 2, 5 },
		{ TEXT("cinderheart"), TEXT("Cinderheart Chestpiece"), EGearSlot::Chest, EGearTier::Relic, TEXT("cinderheart"), 120, 2, 3 },
		// Loot-only pieces: found in chests and on beaten enemies (see Interact/LootTable.cpp).
		{ TEXT("travelers_hood"), TEXT("Traveler's Hood"), EGearSlot::Hat, EGearTier::Common, TEXT(""), 45, 2, 2, true },
		{ TEXT("wool_wraps"), TEXT("Wool Wraps"), EGearSlot::Arms, EGearTier::Common, TEXT(""), 35, 2, 1, true },
		{ TEXT("patched_tunic"), TEXT("Patched Tunic"), EGearSlot::Chest, EGearTier::Common, TEXT(""), 90, 2, 2, true },
		{ TEXT("trail_breeches"), TEXT("Trail Breeches and Boots"), EGearSlot::Legs, EGearTier::Common, TEXT(""), 55, 2, 2, true },
		{ TEXT("stormglass_circlet"), TEXT("Stormglass Circlet"), EGearSlot::Hat, EGearTier::Legendary, TEXT(""), 70, 2, 4, true },
		{ TEXT("ironbark_bracers"), TEXT("Ironbark Bracers"), EGearSlot::Arms, EGearTier::Legendary, TEXT(""), 75, 2, 3, true },
		// More armor (Branden, 2026-12-13): a plain iron set, then Legendary pieces from each zone.
		{ TEXT("iron_helm"), TEXT("Iron Helm"), EGearSlot::Hat, EGearTier::Common, TEXT(""), 55, 2, 3, true },
		{ TEXT("chain_sleeves"), TEXT("Chainmail Sleeves"), EGearSlot::Arms, EGearTier::Common, TEXT(""), 40, 2, 2, true },
		{ TEXT("chain_hauberk"), TEXT("Chain Hauberk"), EGearSlot::Chest, EGearTier::Common, TEXT(""), 100, 2, 3, true },
		{ TEXT("iron_greaves"), TEXT("Iron Greaves and Sabatons"), EGearSlot::Legs, EGearTier::Common, TEXT(""), 60, 2, 3, true },
		{ TEXT("gravewarden_hood"), TEXT("Gravewarden Hood"), EGearSlot::Hat, EGearTier::Legendary, TEXT(""), 85, 2, 4, true },
		{ TEXT("bonegrip_gauntlets"), TEXT("Bonegrip Gauntlets"), EGearSlot::Arms, EGearTier::Legendary, TEXT(""), 70, 2, 4, true },
		{ TEXT("sandstrider_wraps"), TEXT("Sandstrider Wraps"), EGearSlot::Legs, EGearTier::Legendary, TEXT(""), 90, 2, 4, true },
		{ TEXT("abyssal_plate"), TEXT("Abyssal Plate"), EGearSlot::Chest, EGearTier::Legendary, TEXT(""), 150, 2, 6, true },
		{ TEXT("faewoven_mantle"), TEXT("Fae-Woven Mantle"), EGearSlot::Chest, EGearTier::Legendary, TEXT(""), 110, 2, 5, true },
		{ TEXT("frostwing_crown"), TEXT("Frostwing Crown"), EGearSlot::Hat, EGearTier::Legendary, TEXT(""), 120, 2, 6, true },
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
		{ TEXT("cinder_flick"), 4 }, { TEXT("ember_bolt"), 4 }, { TEXT("kindle"), 4 }, { TEXT("scorch"), 4 },
		{ TEXT("stoke"), 3 }, { TEXT("flame_lance"), 3 }, { TEXT("inferno"), 2 }, { TEXT("smolder"), 2 },
		{ TEXT("wildfire"), 2 }, { TEXT("ash_ward"), 3 }, { TEXT("heat_wave"), 2 },
		// Spells from other classes (max 2 copies in a Cup).
		{ TEXT("meditate"), 3 }, { TEXT("mend"), 3 }, { TEXT("spark"), 3 }, { TEXT("static_pop"), 3 },
		{ TEXT("boulder_toss"), 3 }, { TEXT("pebble"), 3 }, { TEXT("bulwark"), 2 },
	};
	FCup Ember{ TEXT("Deck 1"), {}, 20 };
	for (const std::string& Id : SnowmanDuel::MakeFireWarden().Deck)
	{
		Ember.Cards.Add(UTF8_TO_TCHAR(Id.c_str()));
	}
	FCup Spark{ TEXT("Deck 2"), {}, 16 };
	for (const TPair<const TCHAR*, int32>& P : { TPair<const TCHAR*, int32>(TEXT("cinder_flick"), 2), TPair<const TCHAR*, int32>(TEXT("ember_bolt"), 2),
		TPair<const TCHAR*, int32>(TEXT("kindle"), 2), TPair<const TCHAR*, int32>(TEXT("spark"), 2), TPair<const TCHAR*, int32>(TEXT("static_pop"), 2),
		TPair<const TCHAR*, int32>(TEXT("meditate"), 1), TPair<const TCHAR*, int32>(TEXT("mend"), 2), TPair<const TCHAR*, int32>(TEXT("flame_lance"), 1),
		TPair<const TCHAR*, int32>(TEXT("scorch"), 1) })
	{
		for (int32 i = 0; i < P.Value; ++i) Spark.Cards.Add(P.Key);
	}
	FCup Third{ TEXT("Deck 3"), Ember.Cards, 24 };
	Cups = { Ember, Spark, Third };
	EquippedCup = 0;
	// Prototype: own the whole weapon set so every look can be tried. Later the
	// Legendary and Relic weapons come from loot like armor.
	for (const SnowmanWeapons::FWeaponDef& W : SnowmanWeapons::All())
	{
		Weapons.Add(W.Id);
	}
	for (const FGearItem& G : GearCatalog())
	{
		// New characters own only the Common set; Legendary and Relic pieces are looted (Branden, 2026-12-12).
		if (!G.bLootOnly && G.Tier == EGearTier::Common)
		{
			Gear.Add(G.Id);
		}
	}
	// Start in the common set.
	Equipped = { { EGearSlot::Hat, TEXT("leather_cap") }, { EGearSlot::Arms, TEXT("leather_bracers") },
		{ EGearSlot::Chest, TEXT("padded_vest") }, { EGearSlot::Legs, TEXT("leather_leggings") } };
}

int32 FPlayerProfile::CountInDeck(const FString& Id) const
{
	int32 N = 0;
	for (const FString& C : Deck())
	{
		N += (C == Id) ? 1 : 0;
	}
	return N;
}

bool FPlayerProfile::AddToDeck(const FString& Id, FString& OutWhy)
{
	const int32 Owned = Collection.FindRef(Id);
	const int32 In = CountInDeck(Id);
	const int32 Max = MaxCopiesOf(Id);
	if (Deck().Num() >= MaxDeck()) { OutWhy = FString::Printf(TEXT("This deck is full (it holds %d cards)."), MaxDeck()); return false; }
	if (In >= Max)
	{
		OutWhy = Max == MaxCopiesOwnClass ? FString::Printf(TEXT("Max %d copies of a spell from your class."), Max)
			: FString::Printf(TEXT("Max %d copies of a spell from another class."), Max);
		return false;
	}
	if (In >= Owned) { OutWhy = TEXT("You don't own another copy."); return false; }
	Deck().Add(Id);
	return true;
}

int32 FPlayerProfile::MaxCopiesOf(const FString& Id) const
{
	const SnowmanDuel::CardDef* Card = SnowmanDuel::CardLibrary::Get().Find(TCHAR_TO_UTF8(*Id));
	return Card && Card->Elem == Class ? MaxCopiesOwnClass : MaxCopiesOtherClass;
}

bool FPlayerProfile::RemoveFromDeck(const FString& Id, FString& OutWhy)
{
	if (Deck().Num() <= MinDeck) { OutWhy = FString::Printf(TEXT("A deck needs at least %d cards."), MinDeck); return false; }
	const int32 Index = Deck().Find(Id);
	if (Index == INDEX_NONE) { OutWhy = TEXT("That spell isn't in your deck."); return false; }
	Deck().RemoveAt(Index);
	return true;
}

const TArray<FString>& FPlayerProfile::RelicSpells()
{
	static const TArray<FString> All = { TEXT("sunfall"), TEXT("fire_demon") };
	return All;
}

SnowmanVisuals::EWeapon FPlayerProfile::WeaponTier() const
{
	const SnowmanWeapons::FWeaponDef* W = SnowmanWeapons::Find(WeaponId);
	return W ? W->Tier : SnowmanVisuals::EWeapon::Common;
}

bool FPlayerProfile::RelicCardIsPicked() const
{
	const SnowmanWeapons::FWeaponDef* W = SnowmanWeapons::Find(WeaponId);
	return W && W->Tier == SnowmanVisuals::EWeapon::Relic && FString(W->CardId).IsEmpty();
}

FString FPlayerProfile::RelicCardForWand() const
{
	const SnowmanWeapons::FWeaponDef* W = SnowmanWeapons::Find(WeaponId);
	if (!W || W->Tier != SnowmanVisuals::EWeapon::Relic)
	{
		return FString();
	}
	return FString(W->CardId).IsEmpty() ? RelicSpell : FString(W->CardId);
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
			S.Damage += Item->Damage;
			S.ResistPct += Item->ResistPct;
		}
	}
	return S;
}

SnowmanDuel::Combatant FPlayerProfile::MakeCombatant() const
{
	SnowmanDuel::Combatant C = SnowmanDuel::MakeFireWarden();
	C.Deck.clear();
	for (const FString& Id : Deck())
	{
		C.Deck.push_back(TCHAR_TO_UTF8(*Id));
	}
	C.RelicCard = TCHAR_TO_UTF8(*RelicCardForWand());
	C.RelicArmor = TCHAR_TO_UTF8(*RelicArmorEffect());
	const FCharacterStats S = Stats();
	C.Hp = C.MaxHp = S.Health;
	C.GearDamage = S.Damage;
	C.GearResistPct = S.ResistPct;
	return C;
}

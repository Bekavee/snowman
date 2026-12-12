#include "Looting.h"

#include "DuelCore.h"
#include "Engine/World.h"
#include "LootDrop.h"
#include "PlayerProfile.h"
#include "SnowmanVisuals.h"

namespace SnowmanInteract
{
FLinearColor TierColor(SnowmanLoot::Tier T)
{
	switch (T)
	{
	case SnowmanLoot::Tier::Legendary: return FLinearColor(1.f, 0.72f, 0.15f);
	case SnowmanLoot::Tier::Relic: return FLinearColor(1.f, 0.38f, 0.06f);
	default: return FLinearColor(0.85f, 0.9f, 1.f);
	}
}

FLinearColor GoldColor() { return FLinearColor(1.f, 0.85f, 0.25f); }

static const SnowmanDuel::CardDef* FindCard(const FString& Id)
{
	return SnowmanDuel::CardLibrary::Get().Find(TCHAR_TO_UTF8(*Id));
}

FString DropName(const SnowmanLoot::Drop& D)
{
	const FString Id = UTF8_TO_TCHAR(D.Id.c_str());
	switch (D.What)
	{
	case SnowmanLoot::Drop::Kind::Gold:
		return FString::Printf(TEXT("%d gold"), D.Gold);
	case SnowmanLoot::Drop::Kind::Spell:
	{
		const SnowmanDuel::CardDef* Card = FindCard(Id);
		return FString::Printf(TEXT("Spell scroll: %s"), Card ? UTF8_TO_TCHAR(Card->Name.c_str()) : *Id);
	}
	default:
	{
		const FGearItem* Item = FindGear(Id);
		return Item ? FString::Printf(TEXT("%s (%s)"), *Item->Name, GearTierName(Item->Tier)) : Id;
	}
	}
}

FLinearColor DropColor(const SnowmanLoot::Drop& D)
{
	switch (D.What)
	{
	case SnowmanLoot::Drop::Kind::Gold: return GoldColor();
	case SnowmanLoot::Drop::Kind::Spell:
	{
		const SnowmanDuel::CardDef* Card = FindCard(UTF8_TO_TCHAR(D.Id.c_str()));
		return SnowmanVisuals::ElementColor(Card ? Card->Elem : SnowmanDuel::Element::Neutral);
	}
	default: return TierColor(D.Rank);
	}
}

bool KnowsSpell(const FPlayerProfile& Profile, const FString& CardId)
{
	return Profile.Collection.FindRef(CardId) >= Profile.MaxCopiesOf(CardId);
}

int32 LearnSpell(FPlayerProfile& Profile, const FString& CardId)
{
	const int32 Have = Profile.Collection.FindRef(CardId);
	const int32 Want = Profile.MaxCopiesOf(CardId);
	if (Have >= Want)
	{
		return 0;
	}
	Profile.Collection.Add(CardId, Want);
	return Want - Have;
}

FString GiveDrop(FPlayerProfile& Profile, const SnowmanLoot::Drop& D)
{
	const FString Id = UTF8_TO_TCHAR(D.Id.c_str());
	switch (D.What)
	{
	case SnowmanLoot::Drop::Kind::Gold:
		Profile.Gold += D.Gold;
		return FString::Printf(TEXT("+%d gold"), D.Gold);
	case SnowmanLoot::Drop::Kind::Spell:
	{
		const int32 Added = LearnSpell(Profile, Id);
		if (Added == 0)
		{
			Profile.Gold += 25;
			return FString::Printf(TEXT("%s: already known, sold for 25 gold"), *DropName(D));
		}
		const SnowmanDuel::CardDef* Card = FindCard(Id);
		return FString::Printf(TEXT("Learned %s from the scroll (%d copies added to your spells)"), Card ? UTF8_TO_TCHAR(Card->Name.c_str()) : *Id, Added);
	}
	default:
	{
		const FGearItem* Item = FindGear(Id);
		if (!Item)
		{
			return FString();
		}
		if (Profile.Gear.Contains(Id))
		{
			const int32 Value = Item->Tier == EGearTier::Relic ? 300 : Item->Tier == EGearTier::Legendary ? 80 : 15;
			Profile.Gold += Value;
			return FString::Printf(TEXT("%s: duplicate, salvaged for %d gold"), *DropName(D), Value);
		}
		Profile.Gear.Add(Id);
		return FString::Printf(TEXT("Looted %s, it's in your backpack"), *DropName(D));
	}
	}
}

void SpillLoot(UWorld* World, const FVector& From, const std::vector<SnowmanLoot::Drop>& Drops, float Radius)
{
	if (!World || Drops.empty())
	{
		return;
	}
	const float Start = FMath::FRandRange(0.f, 2.f * PI);
	for (int32 i = 0; i < (int32)Drops.size(); ++i)
	{
		const float A = Start + 2.f * PI * i / Drops.size() + FMath::FRandRange(-0.3f, 0.3f);
		const float R = Radius * FMath::FRandRange(0.7f, 1.1f);
		const FVector Land = From + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ALootDrop* Loot = World->SpawnActor<ALootDrop>(From + FVector(0.f, 0.f, 60.f), FRotator::ZeroRotator, Params))
		{
			Loot->Init(Drops[i]);
			Loot->Launch(Land, 0.15f * i);
		}
	}
}

uint32 NewSeed()
{
	return static_cast<uint32>(FDateTime::Now().GetTicks() & 0xffffffff) ^ static_cast<uint32>(FMath::Rand());
}
}

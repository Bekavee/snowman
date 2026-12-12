#include "SBackpack.h"

#include "DuelCore.h"
#include "PlayerProfile.h"
#include "SDuelWidget.h"
#include "SnowmanVisuals.h"
#include "WeaponBuilder.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

using namespace SnowmanDuel;

namespace
{
const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

TSharedRef<STextBlock> Text(const FString& S, float Size, bool bBold = false, FLinearColor Color = FLinearColor::White)
{
	return SNew(STextBlock).Text(FText::FromString(S)).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size))).ColorAndOpacity(Color).AutoWrapText(true);
}

TSharedRef<SWidget> Section(const FString& Title, TSharedRef<SWidget> Body)
{
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.06f, 0.07f, 0.11f, 0.95f)).Padding(12.f)
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)[Text(Title, 16.f, true, FLinearColor(1.f, 0.8f, 0.4f))]
		+ SVerticalBox::Slot().AutoHeight()[Body]
	];
}

TSharedRef<SWidget> Button(const FString& Label, FLinearColor Color, TFunction<void()> OnClick, bool bEnabled = true)
{
	return SNew(SButton)
		.ButtonColorAndOpacity(Color)
		.IsEnabled(bEnabled)
		.HAlign(HAlign_Center)
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		[
			Text(Label, 12.f, true, FLinearColor::White)
		];
}
}

void SBackpack::Construct(const FArguments& InArgs)
{
	Profile = InArgs._Profile;
	OnClose = InArgs._OnClose;
	OnWandChanged = InArgs._OnWandChanged;
	if (const SnowmanWeapons::FWeaponDef* W = Profile.IsValid() ? SnowmanWeapons::Find(Profile->WeaponId) : nullptr)
	{
		WeaponTypeFilter = static_cast<uint8>(W->Type); // open on the equipped weapon's type
	}
	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()[SNew(SImage).Image(White()).ColorAndOpacity(FLinearColor(0.f, 0.f, 0.02f, 0.65f))]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SAssignNew(Content, SBox).WidthOverride(1560.f).HeightOverride(860.f)
		]
	];
	Rebuild();
}

FReply SBackpack::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::B || Key == EKeys::Escape)
	{
		OnClose.ExecuteIfBound();
		return FReply::Handled();
	}
	if (Key == EKeys::Right || Key == EKeys::E || Key == EKeys::Left || Key == EKeys::Q)
	{
		Cycle(Key == EKeys::Right || Key == EKeys::E ? 1 : -1);
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

const TCHAR* SBackpack::TabName(ETab T)
{
	switch (T)
	{
	case ETab::Deck: return TEXT("Deck");
	case ETab::Character: return TEXT("Character");
	default: return TEXT("Backpack");
	}
}

void SBackpack::Cycle(int32 Dir)
{
	const int32 N = static_cast<int32>(ETab::Count);
	Tab = static_cast<ETab>(((static_cast<int32>(Tab) + Dir) % N + N) % N);
	Message.Reset();
	Rebuild();
}

TSharedRef<SWidget> SBackpack::MakeArrow(bool bRight)
{
	const int32 N = static_cast<int32>(ETab::Count);
	const ETab Next = static_cast<ETab>(((static_cast<int32>(Tab) + (bRight ? 1 : -1)) % N + N) % N);
	const FString Label = bRight ? FString::Printf(TEXT("%s  >"), TabName(Next)) : FString::Printf(TEXT("<  %s"), TabName(Next));
	return SNew(SBox).WidthOverride(220.f).HeightOverride(46.f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(FLinearColor(0.2f, 0.28f, 0.45f))
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		.ToolTipText(FText::FromString(bRight ? TEXT("Next tab (E or Right arrow)") : TEXT("Previous tab (Q or Left arrow)")))
		.OnClicked_Lambda([this, bRight]() { Cycle(bRight ? 1 : -1); return FReply::Handled(); })
		[
			Text(Label, 16.f, true)
		]
	];
}

void SBackpack::Rebuild()
{
	if (!Profile.IsValid() || !Content.IsValid())
	{
		return;
	}
	TSharedRef<SWidget> Body = SNullWidget::NullWidget;
	switch (Tab)
	{
	case ETab::Deck:
		Body = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 16.f, 0.f)[SNew(SBox).WidthOverride(300.f)[MakeDeckInfo()]]
			+ SHorizontalBox::Slot().FillWidth(1.f)[MakeCards()];
		break;
	case ETab::Character:
		Body = SNew(SBox).HAlign(HAlign_Center).Padding(0.f, 10.f)[SNew(SBox).WidthOverride(760.f)[MakeCharacter()]];
		break;
	default:
		Body = SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 16.f, 0.f)[MakeWands()]
			+ SHorizontalBox::Slot().FillWidth(1.4f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)[MakeCupSlot()]
				+ SVerticalBox::Slot().AutoHeight()[MakeGear()]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 8.f)[Text(Message.IsEmpty() ? FString(TEXT(" ")) : Message, 13.f, true, FLinearColor(1.f, 0.7f, 0.3f))]
			];
		break;
	}

	// Little dots under the title: which tab of how many.
	TSharedRef<SHorizontalBox> Dots = SNew(SHorizontalBox);
	for (int32 i = 0; i < static_cast<int32>(ETab::Count); ++i)
	{
		const bool bOn = i == static_cast<int32>(Tab);
		Dots->AddSlot().AutoWidth().Padding(4.f, 0.f)
		[
			SNew(SBox).WidthOverride(bOn ? 22.f : 10.f).HeightOverride(6.f)
			[
				SNew(SImage).Image(White()).ColorAndOpacity(bOn ? FLinearColor(1.f, 0.8f, 0.4f) : FLinearColor(0.4f, 0.45f, 0.55f))
			]
		];
	}

	Content->SetContent(
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.02f, 0.025f, 0.04f, 0.97f)).Padding(18.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)[MakeArrow(false)]
				+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text(TabName(Tab), 30.f, true)]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f)[Dots]
					+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Text(TEXT("B or Esc to close"), 11.f, false, FLinearColor(0.6f, 0.65f, 0.75f))]
				]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Top)[MakeArrow(true)]
			]
			+ SVerticalBox::Slot().FillHeight(1.f)[Body]
		]);
}

TSharedRef<SWidget> SBackpack::MakeCupSlot()
{
	TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
	for (int32 i = 0; i < Profile->Cups.Num(); ++i)
	{
		const bool bOn = Profile->EquippedCup == i;
		const FCup& Cup = Profile->Cups[i];
		Row->AddSlot().FillWidth(1.f).Padding(0.f, 0.f, 6.f, 0.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bOn ? FLinearColor(0.85f, 0.45f, 0.15f) : FLinearColor(0.15f, 0.18f, 0.26f))
			.ToolTipText(FText::FromString(TEXT("Click to equip. Change its spells on the Deck tab.")))
			.OnClicked_Lambda([this, i]()
			{
				Profile->EquippedCup = i;
				Message.Reset();
				Rebuild();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(Cup.Name + (bOn ? TEXT("  (equipped)") : TEXT("")), 14.f, true)]
				+ SVerticalBox::Slot().AutoHeight()[Text(FString::Printf(TEXT("%d / %d spells"), Cup.Cards.Num(), Cup.MaxCards), 11.f, false, FLinearColor(0.85f, 0.9f, 1.f))]
			]
		];
	}
	return Section(TEXT("Deck (your spells)"), Row);
}

TSharedRef<SWidget> SBackpack::MakeDeckInfo()
{
	const int32 DeckCount = Profile->Deck().Num();
	const bool bDeckOk = DeckCount >= FPlayerProfile::MinDeck && DeckCount <= Profile->MaxDeck();
	return Section(FString::Printf(TEXT("Editing: %s"), *Profile->Cups[Profile->EquippedCup].Name), SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Text(FString::Printf(TEXT("%d / %d cards"), DeckCount, Profile->MaxDeck()), 22.f, true, bDeckOk ? FLinearColor::White : FLinearColor(1.f, 0.4f, 0.3f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Text(FString::Printf(TEXT("This deck holds %d to %d spells (each deck has its own max). Up to %d copies of a spell from your class, %d of a spell from another class."), FPlayerProfile::MinDeck, Profile->MaxDeck(), FPlayerProfile::MaxCopiesOwnClass, FPlayerProfile::MaxCopiesOtherClass), 12.f, false, FLinearColor(0.75f, 0.8f, 0.9f))]
		+ SVerticalBox::Slot().AutoHeight()[Text(Message.IsEmpty() ? FString(TEXT(" ")) : Message, 13.f, true, FLinearColor(1.f, 0.7f, 0.3f))]);
}

TSharedRef<SWidget> SBackpack::MakeCharacter()
{
	const FCharacterStats S = Profile->Stats();
	auto Row = [](const FString& Label, const FString& Value, const FString& Note, FLinearColor Color) -> TSharedRef<SWidget>
	{
		return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.08f, 0.09f, 0.14f, 1.f)).Padding(FMargin(16.f, 12.f))
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(Label, 20.f, true)]
				+ SVerticalBox::Slot().AutoHeight()[Text(Note, 12.f, false, FLinearColor(0.7f, 0.75f, 0.85f))]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[SNew(STextBlock).Text(FText::FromString(Value)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 30)).ColorAndOpacity(Color)]
		];
	};
	const FString Relic = Profile->RelicArmorEffect();
	const FString RelicLine = Relic.IsEmpty() ? FString(TEXT("None equipped"))
		: FString(UTF8_TO_TCHAR(RelicArmorName(TCHAR_TO_UTF8(*Relic)))) + TEXT(": ") + UTF8_TO_TCHAR(RelicArmorText(TCHAR_TO_UTF8(*Relic)));
	const FString RelicCard = Profile->RelicCardForWand();
	FString CardLine = TEXT("Legendary card: none (needs a Relic weapon)");
	if (!RelicCard.IsEmpty())
	{
		const CardDef* Def = CardLibrary::Get().Find(TCHAR_TO_UTF8(*RelicCard));
		const FString Name = Def ? FString(UTF8_TO_TCHAR(Def->Name.c_str())) : RelicCard;
		CardLine = FString::Printf(TEXT("Legendary card: %s, usable every %d rounds"), *Name, RelicCooldownRounds);
	}
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)[Text(TEXT("Fire Warden"), 16.f, true, FLinearColor(1.f, 0.55f, 0.2f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Row(TEXT("Health"), FString::FromInt(S.Health),
			FString::Printf(TEXT("%d base + %d from armor"), S.BaseHealth, S.Health - S.BaseHealth), FLinearColor(0.4f, 1.f, 0.5f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Row(TEXT("Damage"), FString::Printf(TEXT("+%d"), S.Damage),
			TEXT("Added to every spell that hits"), FLinearColor(1.f, 0.6f, 0.3f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Row(TEXT("Resist"), FString::Printf(TEXT("%d%%"), S.ResistPct),
			TEXT("Less damage taken from enemy spells"), FLinearColor(0.5f, 0.75f, 1.f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Row(TEXT("Gold"), FString::FromInt(Profile->Gold),
			TEXT("From loot. Spend it at spell trainers"), FLinearColor(1.f, 0.82f, 0.25f))]
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 12.f, 0.f, 0.f)
		[
			Section(TEXT("Relics"), SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(TEXT("Armor: ") + RelicLine, 13.f, false)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)[Text(CardLine, 13.f, false)])
		];
}

TSharedRef<SWidget> SBackpack::MakeWands()
{
	using namespace SnowmanWeapons;
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	const FWeaponDef* Equipped = Find(Profile->WeaponId);

	// Weapon type filter: one small button per type, in rows.
	TSharedRef<SWrapBox> Types = SNew(SWrapBox).UseAllottedSize(true);
	for (int32 t = 0; t < NumTypes; ++t)
	{
		const EWeaponType Type = static_cast<EWeaponType>(t);
		const bool bOn = WeaponTypeFilter == t;
		const bool bWorn = Equipped && Equipped->Type == Type;
		Types->AddSlot().Padding(0.f, 0.f, 4.f, 4.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bOn ? FLinearColor(0.3f, 0.55f, 1.f) : FLinearColor(0.15f, 0.18f, 0.26f))
			.OnClicked_Lambda([this, t]() { WeaponTypeFilter = static_cast<uint8>(t); Rebuild(); return FReply::Handled(); })
			[
				Text(FString(TypeName(Type)) + (bWorn ? TEXT(" *") : TEXT("")), 12.f, true)
			]
		];
	}
	Box->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)[Types];

	for (const FWeaponDef& W : All())
	{
		if (static_cast<uint8>(W.Type) != WeaponTypeFilter || !Profile->Weapons.Contains(W.Id))
		{
			continue;
		}
		const FString Id = W.Id;
		const bool bOn = Profile->WeaponId == Id;
		const FLinearColor TierColor = W.Tier == SnowmanVisuals::EWeapon::Relic ? FLinearColor(1.f, 0.78f, 0.18f)
			: W.Tier == SnowmanVisuals::EWeapon::Legendary ? FLinearColor(0.75f, 0.45f, 1.f) : FLinearColor(0.85f, 0.85f, 0.85f);
		FString Extra;
		if (W.Tier == SnowmanVisuals::EWeapon::Relic)
		{
			Extra = FString(W.CardId).IsEmpty()
				? FString::Printf(TEXT(" Legendary card: %s (coming soon; pick a stand-in below)."), W.LegendaryCard)
				: FString::Printf(TEXT(" Legendary card: %s."), W.LegendaryCard);
		}
		Box->AddSlot().AutoHeight().Padding(0.f, 3.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bOn ? FLinearColor(0.3f, 0.55f, 1.f) : FLinearColor(0.15f, 0.18f, 0.26f))
			.OnClicked_Lambda([this, Id]()
			{
				Profile->WeaponId = Id;
				Message.Reset();
				OnWandChanged.ExecuteIfBound();
				Rebuild();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(FString::Printf(TEXT("%s  (%s)%s"), W.Name, TierName(W.Tier), bOn ? TEXT("  - equipped") : TEXT("")), 14.f, true, TierColor)]
				+ SVerticalBox::Slot().AutoHeight()[Text(FString(W.Blurb) + Extra, 11.f, false, FLinearColor(0.85f, 0.9f, 1.f))]
			]
		];
	}
	if (Profile->RelicCardIsPicked())
	{
		// This Relic's own card isn't built yet: pick a stand-in Legendary card.
		TSharedRef<SHorizontalBox> Picks = SNew(SHorizontalBox);
		for (const FString& Id : FPlayerProfile::RelicSpells())
		{
			const CardDef* Def = CardLibrary::Get().Find(TCHAR_TO_UTF8(*Id));
			const bool bOn = Profile->RelicSpell == Id;
			Picks->AddSlot().FillWidth(1.f).Padding(0.f, 0.f, 6.f, 0.f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bOn ? FLinearColor(0.95f, 0.7f, 0.15f) : FLinearColor(0.2f, 0.17f, 0.1f))
				.HAlign(HAlign_Center)
				.ToolTipText(FText::FromString(Def ? FString(UTF8_TO_TCHAR(Def->Text.c_str())) : Id))
				.OnClicked_Lambda([this, Id]() { Profile->RelicSpell = Id; Rebuild(); return FReply::Handled(); })
				[
					Text(Def ? FString(UTF8_TO_TCHAR(Def->Name.c_str())) : Id, 13.f, true)
				]
			];
		}
		Box->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 4.f)[Text(TEXT("Relic Legendary card (stand-in)"), 12.f, true, FLinearColor(1.f, 0.82f, 0.3f))];
		Box->AddSlot().AutoHeight()[Picks];
	}
	return Section(TEXT("Weapon (looks only)"), Box);
}

TSharedRef<SWidget> SBackpack::MakeGear()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (EGearSlot Slot : { EGearSlot::Hat, EGearSlot::Arms, EGearSlot::Chest, EGearSlot::Legs })
	{
		Box->AddSlot().AutoHeight().Padding(0.f, 6.f, 0.f, 2.f)[Text(GearSlotName(Slot), 12.f, true, FLinearColor(0.7f, 0.75f, 0.85f))];
		for (const FString& Id : Profile->Gear)
		{
			const FGearItem* Item = FindGear(Id);
			if (!Item || Item->Slot != Slot)
			{
				continue;
			}
			const bool bOn = Profile->Equipped.FindRef(Slot) == Id;
			const FLinearColor TierColor = Item->Tier == EGearTier::Relic ? FLinearColor(1.f, 0.78f, 0.18f) : Item->Tier == EGearTier::Legendary ? FLinearColor(0.75f, 0.45f, 1.f) : FLinearColor(0.85f, 0.85f, 0.85f);
			FString Line = FString::Printf(TEXT("%s  (%s)%s"), *Item->Name, GearTierName(Item->Tier), bOn ? TEXT("  - equipped") : TEXT(""));
			TArray<FString> Bits;
			if (Item->Health) Bits.Add(FString::Printf(TEXT("+%d health"), Item->Health));
			if (Item->Damage) Bits.Add(FString::Printf(TEXT("+%d damage"), Item->Damage));
			if (Item->ResistPct) Bits.Add(FString::Printf(TEXT("+%d%% resist"), Item->ResistPct));
			if (Bits.Num()) Line += FString(TEXT("\n")) + FString::Join(Bits, TEXT(", "));
			if (!Item->RelicEffect.IsEmpty())
			{
				Line += FString(TEXT("\n")) + UTF8_TO_TCHAR(RelicArmorText(TCHAR_TO_UTF8(*Item->RelicEffect)));
			}
			Box->AddSlot().AutoHeight().Padding(0.f, 1.f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bOn ? FLinearColor(0.3f, 0.5f, 0.9f) : FLinearColor(0.13f, 0.15f, 0.22f))
				.OnClicked_Lambda([this, Id]()
				{
					FString Why;
					Message = Profile->ToggleGear(Id, Why) ? FString() : Why;
					OnWandChanged.ExecuteIfBound();
					Rebuild();
					return FReply::Handled();
				})
				[
					Text(Line, 12.f, true, TierColor)
				]
			];
		}
	}
	return Section(TEXT("Armor (click to equip or take off)"), SNew(SBox).MaxDesiredHeight(640.f)[SNew(SScrollBox) + SScrollBox::Slot()[Box]]);
}

TSharedRef<SWidget> SBackpack::MakeCards()
{
	TSharedRef<SWrapBox> Wrap = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(10.f, 12.f));
	TArray<FString> Ids;
	Profile->Collection.GetKeys(Ids);
	Ids.Sort([](const FString& A, const FString& B)
	{
		const CardDef* CA = CardLibrary::Get().Find(TCHAR_TO_UTF8(*A));
		const CardDef* CB = CardLibrary::Get().Find(TCHAR_TO_UTF8(*B));
		return (CA ? CA->Rank : 0) != (CB ? CB->Rank : 0) ? (CA ? CA->Rank : 0) < (CB ? CB->Rank : 0) : A < B;
	});
	for (const FString& Id : Ids)
	{
		const CardDef* Card = CardLibrary::Get().Find(TCHAR_TO_UTF8(*Id));
		if (!Card || static_cast<uint8>(Card->Elem) != SpellFilter)
		{
			continue;
		}
		const int32 Owned = Profile->Collection.FindRef(Id);
		const int32 In = Profile->CountInDeck(Id);
		Wrap->AddSlot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[MakeCardFace(*Card, Card->Rank, FString::Printf(TEXT("Own %d"), Owned), 0.85f, In == 0)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 0.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(34.f)[Button(TEXT("-"), FLinearColor(0.5f, 0.2f, 0.2f), [this, Id]()
				{
					FString Why;
					Message = Profile->RemoveFromDeck(Id, Why) ? FString() : Why;
					Rebuild();
				}, In > 0)]]
				+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)[Text(FString::Printf(TEXT("In deck %d / %d"), In, Profile->MaxCopiesOf(Id)), 12.f, true, In > 0 ? FLinearColor(0.5f, 1.f, 0.6f) : FLinearColor(0.6f, 0.6f, 0.65f))]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(34.f)[Button(TEXT("+"), FLinearColor(0.2f, 0.5f, 0.25f), [this, Id]()
				{
					FString Why;
					Message = Profile->AddToDeck(Id, Why) ? FString() : Why;
					Rebuild();
				}, In < Owned)]]
			]
		];
	}
	// Class bar: one button per class, showing how many of its spells you own.
	TSharedRef<SHorizontalBox> Bar = SNew(SHorizontalBox);
	for (Element E : { Element::Fire, Element::Storm, Element::Nature, Element::Stone, Element::Neutral })
	{
		int32 Kinds = 0;
		for (const FString& Id : Ids)
		{
			const CardDef* C = CardLibrary::Get().Find(TCHAR_TO_UTF8(*Id));
			Kinds += (C && C->Elem == E) ? 1 : 0;
		}
		const bool bOn = static_cast<uint8>(E) == SpellFilter;
		const FLinearColor Col = E == Element::Neutral ? FLinearColor(0.5f, 0.5f, 0.55f) : SnowmanVisuals::ElementColor(E);
		const FString Name = E == Element::Neutral ? FString(TEXT("Any class")) : FString(UTF8_TO_TCHAR(ElementName(E)));
		Bar->AddSlot().AutoWidth().Padding(0.f, 0.f, 8.f, 0.f)
		[
			SNew(SBox).MinDesiredWidth(150.f).HeightOverride(44.f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(bOn ? Col : Col * 0.35f)
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				.OnClicked_Lambda([this, E]() { SpellFilter = static_cast<uint8>(E); Rebuild(); return FReply::Handled(); })
				[
					Text(FString::Printf(TEXT("%s (%d)"), *Name, Kinds), 15.f, true, bOn ? FLinearColor::White : FLinearColor(0.8f, 0.8f, 0.85f))
				]
			]
		];
	}
	return Section(TEXT("Spells by class, cheapest first. + / - to fill your deck"), SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)[Bar]
		+ SVerticalBox::Slot().AutoHeight()[SNew(SBox).HeightOverride(640.f)[SNew(SScrollBox) + SScrollBox::Slot()[Wrap]]]);
}

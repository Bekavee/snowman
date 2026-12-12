#include "SBackpack.h"

#include "DuelCore.h"
#include "PlayerProfile.h"
#include "SDuelWidget.h"
#include "SnowmanVisuals.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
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
	if (InKeyEvent.GetKey() == EKeys::B || InKeyEvent.GetKey() == EKeys::Escape)
	{
		OnClose.ExecuteIfBound();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SBackpack::Rebuild()
{
	if (!Profile.IsValid() || !Content.IsValid())
	{
		return;
	}
	const int32 DeckCount = Profile->Deck.Num();
	const bool bDeckOk = DeckCount >= FPlayerProfile::MinDeck && DeckCount <= FPlayerProfile::MaxDeck;
	Content->SetContent(
		SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.02f, 0.025f, 0.04f, 0.97f)).Padding(18.f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 12.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.f)[Text(TEXT("Backpack"), 30.f, true)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(TEXT("B or Esc to close"), 13.f, false, FLinearColor(0.7f, 0.75f, 0.85f))]
			]
			+ SVerticalBox::Slot().FillHeight(1.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 16.f, 0.f)
				[
					SNew(SBox).WidthOverride(380.f)
					[
						SNew(SVerticalBox)
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)[MakeWands()]
						+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)[MakeGear()]
						+ SVerticalBox::Slot().AutoHeight()
						[
							Section(TEXT("Deck"), SNew(SVerticalBox)
								+ SVerticalBox::Slot().AutoHeight()[Text(FString::Printf(TEXT("%d / %d cards"), DeckCount, FPlayerProfile::MaxDeck), 22.f, true, bDeckOk ? FLinearColor::White : FLinearColor(1.f, 0.4f, 0.3f))]
								+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)[Text(FString::Printf(TEXT("At least %d cards, at most %d copies of any card."), FPlayerProfile::MinDeck, FPlayerProfile::MaxCopies), 12.f, false, FLinearColor(0.75f, 0.8f, 0.9f))]
								+ SVerticalBox::Slot().AutoHeight()[Text(Message.IsEmpty() ? FString(TEXT(" ")) : Message, 13.f, true, FLinearColor(1.f, 0.7f, 0.3f))])
						]
					]
				]
				+ SHorizontalBox::Slot().FillWidth(1.f)[MakeCards()]
			]
		]);
}

TSharedRef<SWidget> SBackpack::MakeWands()
{
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	for (const SnowmanVisuals::FWeaponInfo& Info : SnowmanVisuals::Weapons())
	{
		if (!Profile->Wands.Contains(Info.Weapon))
		{
			continue;
		}
		const SnowmanVisuals::EWeapon W = Info.Weapon;
		const bool bOn = Profile->Wand == W;
		const FString Extra = W == SnowmanVisuals::EWeapon::Relic ? FString(TEXT(" Grants the Legendary card Sunfall.")) : FString();
		Box->AddSlot().AutoHeight().Padding(0.f, 3.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bOn ? FLinearColor(0.3f, 0.55f, 1.f) : FLinearColor(0.15f, 0.18f, 0.26f))
			.OnClicked_Lambda([this, W]()
			{
				Profile->Wand = W;
				Message.Reset();
				OnWandChanged.ExecuteIfBound();
				Rebuild();
				return FReply::Handled();
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Text(FString(Info.Name) + (bOn ? TEXT("  (equipped)") : TEXT("")), 14.f, true)]
				+ SVerticalBox::Slot().AutoHeight()[Text(FString(Info.Blurb) + Extra, 11.f, false, FLinearColor(0.85f, 0.9f, 1.f))]
			]
		];
	}
	return Section(TEXT("Wand (looks only)"), Box);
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
	return Section(TEXT("Armor (click to equip or take off)"), SNew(SBox).MaxDesiredHeight(380.f)[SNew(SScrollBox) + SScrollBox::Slot()[Box]]);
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
		if (!Card)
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
				+ SHorizontalBox::Slot().FillWidth(1.f).HAlign(HAlign_Center).VAlign(VAlign_Center)[Text(FString::Printf(TEXT("In deck %d"), In), 12.f, true, In > 0 ? FLinearColor(0.5f, 1.f, 0.6f) : FLinearColor(0.6f, 0.6f, 0.65f))]
				+ SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(34.f)[Button(TEXT("+"), FLinearColor(0.2f, 0.5f, 0.25f), [this, Id]()
				{
					FString Why;
					Message = Profile->AddToDeck(Id, Why) ? FString() : Why;
					Rebuild();
				}, In < Owned)]]
			]
		];
	}
	return Section(TEXT("Cards: + / - to build your deck"), SNew(SBox).HeightOverride(700.f)[SNew(SScrollBox) + SScrollBox::Slot()[Wrap]]);
}

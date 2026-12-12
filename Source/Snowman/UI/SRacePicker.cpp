#include "SRacePicker.h"

#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

void SRacePicker::Construct(const FArguments& InArgs)
{
	OnPicked = InArgs._OnPicked;
	const FSlateBrush* White = FCoreStyle::Get().GetBrush("WhiteBrush");

	const FLinearColor Off(0.18f, 0.24f, 0.36f);
	const FLinearColor On(0.3f, 0.55f, 1.f);
	auto Choice = [&](const TCHAR* Name, const TCHAR* Blurb, TFunction<bool()> IsOn, TFunction<void()> Pick) -> TSharedRef<SWidget>
	{
		return SNew(SBox).WidthOverride(200.f).HeightOverride(150.f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity_Lambda([IsOn, On, Off]() { return IsOn() ? On : Off; })
			.ContentPadding(FMargin(14.f))
			.OnClicked_Lambda([Pick]() { Pick(); return FReply::Handled(); })
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(STextBlock).Text(FText::FromString(Name)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 22)).ColorAndOpacity(FLinearColor::White)
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
				[
					SNew(STextBlock).Text(FText::FromString(Blurb)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.85f, 0.9f, 1.f)).AutoWrapText(true)
				]
			]
		];
	};

	TSharedRef<SHorizontalBox> RaceRow = SNew(SHorizontalBox);
	for (const SnowmanVisuals::FRaceInfo& Info : SnowmanVisuals::Races())
	{
		const SnowmanVisuals::ERace R = Info.Race;
		RaceRow->AddSlot().AutoWidth().Padding(8.f)[Choice(Info.Name, Info.Blurb, [this, R]() { return Race == R; }, [this, R]() { Race = R; })];
	}
	TSharedRef<SHorizontalBox> WeaponRow = SNew(SHorizontalBox);
	for (const SnowmanVisuals::FWeaponInfo& Info : SnowmanVisuals::Weapons())
	{
		const SnowmanVisuals::EWeapon W = Info.Weapon;
		WeaponRow->AddSlot().AutoWidth().Padding(8.f)[Choice(Info.Name, Info.Blurb, [this, W]() { return Weapon == W; }, [this, W]() { Weapon = W; })];
	}
	auto Heading = [](const TCHAR* Text)
	{
		return SNew(STextBlock).Text(FText::FromString(Text)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 20)).ColorAndOpacity(FLinearColor(0.8f, 0.9f, 1.f));
	};
	TSharedRef<SVerticalBox> Choices = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Heading(TEXT("Race"))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[RaceRow]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 14.f, 0.f, 0.f)[Heading(TEXT("Wand (looks only)"))]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[WeaponRow]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 22.f, 0.f, 0.f)
		[
			SNew(SBox).WidthOverride(260.f).HeightOverride(60.f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(1.f, 0.55f, 0.15f))
				.HAlign(HAlign_Center).VAlign(VAlign_Center)
				.OnClicked_Lambda([this]()
				{
					OnPicked.ExecuteIfBound(Race, Weapon);
					return FReply::Handled();
				})
				[
					SNew(STextBlock).Text(FText::FromString(TEXT("Begin"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 24)).ColorAndOpacity(FLinearColor::White)
				]
			]
		];

	ChildSlot
	[
		SNew(SOverlay)
		+ SOverlay::Slot()
		[
			SNew(SImage).Image(White).ColorAndOpacity(FLinearColor(0.f, 0.01f, 0.04f, 0.6f))
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("Create your character"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 34)).ColorAndOpacity(FLinearColor::White)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 6.f, 0.f, 18.f)
			[
				SNew(STextBlock).Text(FText::FromString(TEXT("Looks only. Every race can play every class. (Placeholder bodies until the real race models are in.)"))).Font(FCoreStyle::GetDefaultFontStyle("Regular", 13)).ColorAndOpacity(FLinearColor(0.7f, 0.75f, 0.85f))
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				Choices
			]
		]
	];
}

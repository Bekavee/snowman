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

	TSharedRef<SHorizontalBox> Choices = SNew(SHorizontalBox);
	for (const SnowmanVisuals::FRaceInfo& Info : SnowmanVisuals::Races())
	{
		const SnowmanVisuals::ERace Race = Info.Race;
		Choices->AddSlot().AutoWidth().Padding(10.f)
		[
			SNew(SBox).WidthOverride(200.f).HeightOverride(170.f)
			[
				SNew(SButton)
				.ButtonColorAndOpacity(FLinearColor(0.25f, 0.4f, 0.7f))
				.ContentPadding(FMargin(14.f))
				.OnClicked_Lambda([this, Race]()
				{
					OnPicked.ExecuteIfBound(Race);
					return FReply::Handled();
				})
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(STextBlock).Text(FText::FromString(Info.Name)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 22)).ColorAndOpacity(FLinearColor::White)
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
					[
						SNew(STextBlock).Text(FText::FromString(Info.Blurb)).Font(FCoreStyle::GetDefaultFontStyle("Regular", 12)).ColorAndOpacity(FLinearColor(0.85f, 0.9f, 1.f)).AutoWrapText(true)
					]
				]
			]
		];
	}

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
				SNew(STextBlock).Text(FText::FromString(TEXT("Choose your race"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 34)).ColorAndOpacity(FLinearColor::White)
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

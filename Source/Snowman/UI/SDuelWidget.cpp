#include "SDuelWidget.h"

#include "CardArt.h"
#include "DuelSession.h"
#include "SnowmanVisuals.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"

using namespace SnowmanDuel;

namespace
{
FString Str(const std::string& S) { return UTF8_TO_TCHAR(S.c_str()); }

// Card frames are colored by class. Cards costing 5+ are purple; Legendary (Relic) cards are always gold.
FLinearColor FrameColor(const CardDef& Card)
{
	if (Card.Legendary)
	{
		return FLinearColor(1.f, 0.78f, 0.18f);
	}
	if (Card.Rank >= 5)
	{
		// Big spells (5 Focus and up) get a purple frame.
		return FLinearColor(0.62f, 0.25f, 1.f);
	}
	switch (Card.Elem)
	{
	case Element::Fire: return FLinearColor(1.f, 0.42f, 0.05f);
	case Element::Storm: return FLinearColor(0.45f, 0.4f, 1.f);
	case Element::Nature: return FLinearColor(0.3f, 0.75f, 0.2f);
	case Element::Stone: return FLinearColor(0.55f, 0.4f, 0.26f);
	default: return FLinearColor(0.6f, 0.62f, 0.66f);
	}
}

const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }
const FSlateBrush* NoBrush() { return FCoreStyle::Get().GetBrush("NoBorder"); }
FSlateFontInfo Font(float Size, bool bBold = false) { return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size)); }

TSharedRef<STextBlock> Label(const FString& Text, float Size = 12.f, bool bBold = false, FLinearColor Color = FLinearColor::White, bool bWrap = true)
{
	return SNew(STextBlock).Text(FText::FromString(Text)).Font(Font(Size, bBold)).ColorAndOpacity(Color).AutoWrapText(bWrap);
}

TSharedRef<SWidget> Panel(const TSharedRef<SWidget>& Content, float Alpha = 0.7f, float Pad = 10.f)
{
	return SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.01f, 0.02f, 0.05f, Alpha)).Padding(Pad)[Content];
}

// A flat health bar: dark track, solid fill.
TSharedRef<SWidget> HpBar(float Fraction, const FLinearColor& Fill, float Height)
{
	static FProgressBarStyle Style = []()
	{
		FSlateBrush Track = *FCoreStyle::Get().GetBrush("WhiteBrush");
		Track.TintColor = FSlateColor(FLinearColor(0.02f, 0.02f, 0.03f, 0.9f));
		const FSlateBrush Solid = *FCoreStyle::Get().GetBrush("WhiteBrush");
		return FProgressBarStyle().SetBackgroundImage(Track).SetFillImage(Solid).SetMarqueeImage(Solid);
	}();
	return SNew(SBox).HeightOverride(Height)
	[
		SNew(SProgressBar).Style(&Style).Percent(FMath::Clamp(Fraction, 0.f, 1.f)).FillColorAndOpacity(Fill)
	];
}

FString StatusLine(const Combatant& C)
{
	TArray<FString> Parts;
	if (C.Stunned) Parts.Add(TEXT("STUNNED"));
	if (C.ShieldTotal() > 0) Parts.Add(FString::Printf(TEXT("Shield %d"), C.ShieldTotal()));
	for (const Modifier& M : C.Buffs) Parts.Add(FString::Printf(TEXT("+%d%% %s"), M.Percent, *Str(M.Name)));
	for (const Modifier& M : C.Weaknesses) Parts.Add(FString::Printf(TEXT("Weak %d%% (%s)"), M.Percent, *Str(M.Name)));
	for (const Burn& B : C.Burns) Parts.Add(FString::Printf(TEXT("Burn %d x%d"), B.Damage, B.RoundsLeft));
	if (C.PositiveAura) Parts.Add(FString::Printf(TEXT("Aura: %s (%d)"), *Str(C.PositiveAura->Name), C.PositiveAura->RoundsLeft));
	if (C.NegativeAura) Parts.Add(FString::Printf(TEXT("Hex: %s (%d)"), *Str(C.NegativeAura->Name), C.NegativeAura->RoundsLeft));
	return Parts.Num() ? FString::Join(Parts, TEXT(" | ")) : FString(TEXT(" "));
}

// One card, drawn at any size. S scales everything (1 = hand size, 150 x 215).
TSharedRef<SWidget> CardFace(const CardDef& Card, int32 Cost, const FString& Footer, float S, bool bDim)
{
	const FLinearColor Elem = SnowmanVisuals::ElementColor(Card.Elem);
	const FLinearColor Rare = FrameColor(Card);
	const FSlateBrush* Art = CardArt::Get(Str(Card.Id));

	TSharedRef<SWidget> ArtWidget = Art
		? StaticCastSharedRef<SWidget>(SNew(SImage).Image(Art))
		: StaticCastSharedRef<SWidget>(SNew(SBorder).BorderImage(White()).BorderBackgroundColor(Elem * 0.6f).HAlign(HAlign_Center).VAlign(VAlign_Center)
			[
				Label(FString(UTF8_TO_TCHAR(ElementName(Card.Elem))).ToUpper(), 16.f * S, true, FLinearColor(1.f, 1.f, 1.f, 0.8f), false)
			]);

	return SNew(SBox).WidthOverride(150.f * S).HeightOverride(215.f * S)
	[
		SNew(SBorder)
		.BorderImage(White())
		.BorderBackgroundColor(Rare)
		.Padding((Card.Legendary ? 5.f : 3.f) * S)
		.ColorAndOpacity(bDim ? FLinearColor(0.45f, 0.45f, 0.5f, 1.f) : FLinearColor::White)
		[
			SNew(SBorder)
			.BorderImage(White())
			.BorderBackgroundColor(FLinearColor(0.03f, 0.035f, 0.05f, 1.f) + Rare * 0.09f)
			.Padding(0.f)
			[
				SNew(SVerticalBox)
				// Rank gem and name
				+ SVerticalBox::Slot().AutoHeight().Padding(4.f * S)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(SBox).WidthOverride(24.f * S).HeightOverride(24.f * S)
						[
							SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.15f, 0.45f, 1.f)).HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f)
							[
								Label(FString::FromInt(Cost), 13.f * S, true, FLinearColor::White, false)
							]
						]
					]
					+ SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center).Padding(5.f * S, 0.f, 0.f, 0.f)
					[
						Label(Str(Card.Name), 12.f * S, true, FLinearColor::White)
					]
				]
				// Art
				+ SVerticalBox::Slot().AutoHeight().Padding(4.f * S, 0.f)
				[
					SNew(SBox).HeightOverride(80.f * S)[ArtWidget]
				]
				// Element and type
				+ SVerticalBox::Slot().AutoHeight().Padding(5.f * S, 3.f * S, 5.f * S, 0.f)
				[
					Label(FString::Printf(TEXT("%s %s"), UTF8_TO_TCHAR(ElementName(Card.Elem)), UTF8_TO_TCHAR(CardTypeName(Card.Type))), 9.f * S, true, Elem, false)
				]
				// Rules text
				+ SVerticalBox::Slot().FillHeight(1.f).Padding(5.f * S, 2.f * S)
				[
					SNew(SBox).VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text(FText::FromString(Str(Card.Text)))
						.Font(Font(11.f * S, true))
						.ColorAndOpacity(FLinearColor(0.95f, 0.96f, 1.f))
						.Justification(ETextJustify::Center)
						.AutoWrapText(true)
					]
				]
				// Footer: hotkey and class (or Legendary)
				+ SVerticalBox::Slot().AutoHeight().Padding(5.f * S, 0.f, 5.f * S, 3.f * S)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().FillWidth(1.f)[Label(Footer, 8.f * S, false, FLinearColor(0.6f, 0.65f, 0.75f), false)]
					+ SHorizontalBox::Slot().AutoWidth()[Label(Card.Legendary ? TEXT("LEGENDARY") : UTF8_TO_TCHAR(ElementName(Card.Elem)), 8.f * S, true, Rare, false)]
				]
			]
		]
	];
}
}

TSharedRef<SWidget> MakeCardFace(const CardDef& Card, int32 Cost, const FString& Footer, float S, bool bDim)
{
	return CardFace(Card, Cost, Footer, S, bDim);
}

void SDuelWidget::Construct(const FArguments& InArgs)
{
	Session = InArgs._Session;
	OnLeave = InArgs._OnLeave;
	OnFlee = InArgs._OnFlee;
	ChildSlot
	[
		SAssignNew(Content, SBox)
	];
	Rebuild();
}

void SDuelWidget::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
	TSharedPtr<FDuelSession> S = Session.Pin();
	if (S.IsValid() && S->GetVersion() != BuiltVersion)
	{
		Rebuild();
	}
}

FReply SDuelWidget::OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent)
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	if (!S.IsValid())
	{
		return FReply::Unhandled();
	}
	const FKey Key = InKeyEvent.GetKey();
	static const FKey Numbers[] = { EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Numbers); ++i)
	{
		if (Key == Numbers[i] && i < static_cast<int32>(S->GetDuel().Get(S->GetPlayerIndex()).Hand.size()))
		{
			S->ClickCard(i);
			return FReply::Handled();
		}
	}
	if (Key == EKeys::R) { S->ClickCard(INDEX_NONE); return FReply::Handled(); }
	if (Key == EKeys::SpaceBar) { S->Pass(); return FReply::Handled(); }
	if (Key == EKeys::Escape) { S->CancelTargeting(); return FReply::Handled(); }
	if (Key == EKeys::Enter && S->IsFinished()) { OnLeave.ExecuteIfBound(); return FReply::Handled(); }
	if (Key == EKeys::X && !S->IsFinished()) { OnFlee.ExecuteIfBound(); return FReply::Handled(); }
	return FReply::Unhandled();
}

void SDuelWidget::Rebuild()
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	if (!S.IsValid() || !Content.IsValid())
	{
		return;
	}
	BuiltVersion = S->GetVersion();
	const Duel& D = S->GetDuel();

	TSharedRef<SHorizontalBox> Enemies = SNew(SHorizontalBox);
	for (int32 i = 0; i < static_cast<int32>(D.GetCombatants().size()); ++i)
	{
		if (D.Get(i).Side == Team::Enemies)
		{
			Enemies->AddSlot().AutoWidth().Padding(8.f, 0.f)
			[
				SNew(SBox).ToolTipText(FText::FromString(DescribeStatus(D.Get(i), true)))[MakeCombatantPanel(i)]
			];
		}
	}

	TSharedRef<SHorizontalBox> Hand = SNew(SHorizontalBox);
	const Combatant& Me = D.Get(S->GetPlayerIndex());
	for (int32 i = 0; i < static_cast<int32>(Me.Hand.size()); ++i)
	{
		Hand->AddSlot().AutoWidth().Padding(3.f, 0.f)[MakeCard(i)];
	}
	if (!Me.RelicCard.empty())
	{
		Hand->AddSlot().AutoWidth().Padding(14.f, 0.f, 3.f, 0.f)[MakeCard(INDEX_NONE)];
	}

	TWeakPtr<FDuelSession> Weak = Session;
	TWeakPtr<SDuelWidget> WeakSelf = SharedThis(this);
	const FString GlobalText = D.GetGlobal()
		? FString::Printf(TEXT("Global: %s (+%d%% %s)"), *Str(D.GetGlobal()->Name), D.GetGlobal()->Percent, UTF8_TO_TCHAR(ElementName(D.GetGlobal()->Filter)))
		: FString(TEXT("Global: none"));

	Content->SetContent(
		SNew(SOverlay)
		// Top: round and global on the left, enemies in the middle.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top).Padding(24.f)
		[
			Panel(
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Label(FString::Printf(TEXT("Round %d"), D.GetRound()), 18.f, true, FLinearColor::White, false)]
				+ SVerticalBox::Slot().AutoHeight()[Label(GlobalText, 11.f, false, FLinearColor(0.8f, 0.85f, 1.f), false)])
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Top).Padding(0.f, 20.f, 0.f, 0.f)
		[
			Enemies
		]
		// Right: the combat log.
		+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Center).Padding(0.f, 0.f, 24.f, 120.f)
		[
			SNew(SBox).WidthOverride(400.f)[MakeLog()]
		]
		// The card being played, big, on the caster's side of the screen.
		+ SOverlay::Slot().HAlign(HAlign_Fill).VAlign(VAlign_Center).Padding(0.f, 0.f, 0.f, 140.f)
		[
			MakeSpotlight()
		]
		// Over the middle of the circle: the timer, your hand, then Pass and Flee.
		// The hand hides while the round's spells play out.
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(0.f, 60.f, 0.f, 0.f)
		[
			SNew(SVerticalBox)
			.Visibility_Lambda([Weak]()
			{
				TSharedPtr<FDuelSession> P = Weak.Pin();
				return P.IsValid() && P->IsPlanning() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
			})
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Font(Font(64.f, true))
				.ShadowOffset(FVector2D(2.f, 2.f))
				.ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.85f))
				.ColorAndOpacity_Lambda([Weak]()
				{
					TSharedPtr<FDuelSession> P = Weak.Pin();
					return FSlateColor((P.IsValid() && P->GetTimeLeft() <= 5.f) ? FLinearColor(1.f, 0.3f, 0.2f) : FLinearColor(1.f, 0.85f, 0.3f));
				})
				.Text_Lambda([Weak]()
				{
					TSharedPtr<FDuelSession> P = Weak.Pin();
					return P.IsValid() ? FText::AsNumber(FMath::CeilToInt(P->GetTimeLeft())) : FText::GetEmpty();
				})
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 2.f, 0.f, 8.f)
			[
				S->GetHint().IsEmpty() ? Label(TEXT("Click a card to cast it"), 14.f, true, FLinearColor(0.9f, 0.9f, 0.95f), false)
					: Label(S->GetHint(), 15.f, true, FLinearColor(1.f, 0.85f, 0.3f), false)
			]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)[Hand]
			+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 14.f, 0.f, 0.f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 120.f, 0.f)
				[
					SNew(SBox).WidthOverride(170.f).HeightOverride(46.f)
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.75f, 0.55f, 0.15f))
						.HAlign(HAlign_Center).VAlign(VAlign_Center)
						.OnClicked_Lambda([Weak]() { if (TSharedPtr<FDuelSession> P = Weak.Pin()) P->Pass(); return FReply::Handled(); })
						[
							Label(TEXT("PASS  [Space]"), 16.f, true, FLinearColor::Black, false)
						]
					]
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SBox).WidthOverride(170.f).HeightOverride(46.f)
					[
						SNew(SButton)
						.ButtonColorAndOpacity(FLinearColor(0.6f, 0.16f, 0.12f))
						.HAlign(HAlign_Center).VAlign(VAlign_Center)
						.OnClicked_Lambda([this]() { OnFlee.ExecuteIfBound(); return FReply::Handled(); })
						[
							Label(TEXT("FLEE  [X]"), 16.f, true, FLinearColor::White, false)
						]
					]
				]
			]
		]
		// Bottom left: your health, Focus and effects.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Bottom).Padding(24.f, 0.f, 0.f, 24.f)
		[
			SNew(SBox).ToolTipText(FText::FromString(DescribeStatus(D.Get(S->GetPlayerIndex()), true)))[MakePlayerBar()]
		]
		+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
		[
			MakeResult()
		]
		// Hover box: what's on the fighter under the mouse in the 3D view.
		+ SOverlay::Slot().HAlign(HAlign_Left).VAlign(VAlign_Top)
		[
			SNew(SBox)
			.Visibility_Lambda([Weak]()
			{
				TSharedPtr<FDuelSession> P = Weak.Pin();
				return (P.IsValid() && P->GetHover() != INDEX_NONE) ? EVisibility::HitTestInvisible : EVisibility::Collapsed;
			})
			.RenderTransform_Lambda([WeakSelf]() -> TOptional<FSlateRenderTransform>
			{
				TSharedPtr<SDuelWidget> Me = WeakSelf.Pin();
				if (!Me.IsValid()) return FSlateRenderTransform();
				const FVector2D Local = Me->GetTickSpaceGeometry().AbsoluteToLocal(FSlateApplication::Get().GetCursorPos());
				return FSlateRenderTransform(Local + FVector2D(22.f, 18.f));
			})
			[
				SNew(SBorder)
				.BorderImage(White())
				.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.92f))
				.Padding(12.f)
				[
					SNew(STextBlock)
					.Font(Font(13.f, true))
					.ColorAndOpacity(FLinearColor(1.f, 0.92f, 0.7f))
					.Text_Lambda([Weak]()
					{
						TSharedPtr<FDuelSession> P = Weak.Pin();
						if (!P.IsValid() || P->GetHover() == INDEX_NONE) return FText::GetEmpty();
						return FText::FromString(DescribeStatus(P->GetDuel().Get(P->GetHover()), true));
					})
				]
			]
		]);
}

TSharedRef<SWidget> SDuelWidget::MakeSpotlight()
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	const CardDef* Card = S->GetSpotlightCard().IsEmpty() ? nullptr : CardLibrary::Get().Find(std::string(TCHAR_TO_UTF8(*S->GetSpotlightCard())));
	if (!Card || S->GetSpotlightCaster() < 0)
	{
		return SNullWidget::NullWidget;
	}
	const bool bPlayerSide = S->GetDuel().Get(S->GetSpotlightCaster()).Side == Team::Players;
	const FString Caster = Str(S->GetDuel().Get(S->GetSpotlightCaster()).Name);
	TWeakPtr<FDuelSession> Weak = Session;

	return SNew(SBox)
		.HAlign(bPlayerSide ? HAlign_Left : HAlign_Right)
		.Padding(bPlayerSide ? FMargin(180.f, 0.f, 0.f, 0.f) : FMargin(0.f, 0.f, 480.f, 0.f))
		[
			SNew(SBorder)
			.BorderImage(NoBrush())
			.Padding(0.f)
			.RenderTransformPivot(FVector2D(0.5f, 0.5f))
			.RenderTransform_Lambda([Weak, bPlayerSide]()
			{
				// Pops out from the caster's edge, overshoots a little, settles.
				TSharedPtr<FDuelSession> P = Weak.Pin();
				const float T = P.IsValid() ? FMath::Clamp(P->GetSpotlightAge() / 0.25f, 0.f, 1.f) : 1.f;
				const float Scale = FMath::Lerp(0.4f, 1.f, T) + FMath::Sin(T * PI) * 0.12f;
				const float Slide = (1.f - T) * (bPlayerSide ? -260.f : 260.f);
				return TOptional<FSlateRenderTransform>(FSlateRenderTransform(Scale, FVector2D(Slide, 0.f)));
			})
			.ColorAndOpacity_Lambda([Weak]()
			{
				TSharedPtr<FDuelSession> P = Weak.Pin();
				const float Age = P.IsValid() ? P->GetSpotlightAge() : 0.f;
				const float Alpha = Age < 1.1f ? 1.f : FMath::Clamp(1.f - (Age - 1.1f) / 0.3f, 0.f, 1.f);
				return FLinearColor(1.f, 1.f, 1.f, Alpha);
			})
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 6.f)
				[
					Panel(Label(Caster, 14.f, true, FLinearColor::White, false), 0.7f, 6.f)
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					CardFace(*Card, Card->Rank, TEXT(""), 1.55f, false)
				]
			]
		];
}

TSharedRef<SWidget> SDuelWidget::MakeCombatantPanel(int32 Index)
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	const Combatant& C = S->GetDuel().Get(Index);
	const int32 Hp = S->GetShownHp(Index);
	const bool bTargetable = S->IsValidTarget(Index);
	const bool bActing = S->GetHighlightedCombatant() == Index;
	TWeakPtr<FDuelSession> Weak = Session;

	FLinearColor Frame = SnowmanVisuals::ElementColor(C.Class) * 0.3f;
	Frame.A = 0.85f;
	if (bActing) Frame = FLinearColor(0.9f, 0.8f, 0.3f, 0.95f);
	if (bTargetable) Frame = FLinearColor(1.f, 0.25f, 0.2f, 0.95f);
	if (Hp <= 0) Frame = FLinearColor(0.1f, 0.1f, 0.1f, 0.7f);

	return SNew(SBox).WidthOverride(260.f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(Frame)
		.IsEnabled(bTargetable)
		.OnClicked_Lambda([Weak, Index]()
		{
			if (TSharedPtr<FDuelSession> P = Weak.Pin()) P->ClickCombatant(Index);
			return FReply::Handled();
		})
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Label(C.Level > 0 ? FString::Printf(TEXT("%s  LVL %d  (%s)"), *Str(C.Name), C.Level, UTF8_TO_TCHAR(ElementName(C.Class))) : FString::Printf(TEXT("%s  (%s)"), *Str(C.Name), UTF8_TO_TCHAR(ElementName(C.Class))), 13.f, true)]
			+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f)
			[
				HpBar(C.MaxHp > 0 ? float(Hp) / float(C.MaxHp) : 0.f, FLinearColor(0.85f, 0.15f, 0.15f), 12.f)
			]
			+ SVerticalBox::Slot().AutoHeight()[Label(Hp > 0 ? FString::Printf(TEXT("%d / %d    Focus %d"), Hp, C.MaxHp, C.Focus) : FString(TEXT("Defeated")), 11.f)]
			+ SVerticalBox::Slot().AutoHeight()[Label(StatusLine(C), 10.f, false, FLinearColor(1.f, 0.85f, 0.6f))]
			+ SVerticalBox::Slot().AutoHeight()[Label(bTargetable ? TEXT("Click to target") : TEXT(" "), 10.f, true, FLinearColor::White, false)]
		]
	];
}

TSharedRef<SWidget> SDuelWidget::MakePlayerBar()
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	const int32 Me = S->GetPlayerIndex();
	const Combatant& C = S->GetDuel().Get(Me);
	const int32 Hp = S->GetShownHp(Me);

	return Panel(
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 16.f, 0.f)
		[
			SNew(SBox).WidthOverride(320.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[Label(FString::Printf(TEXT("%s  (Fire)   %d / %d"), *Str(C.Name), Hp, C.MaxHp), 14.f, true)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f)
				[
					HpBar(C.MaxHp > 0 ? float(Hp) / float(C.MaxHp) : 0.f, FLinearColor(0.2f, 0.8f, 0.3f), 14.f)
				]
				+ SVerticalBox::Slot().AutoHeight()[Label(StatusLine(C), 11.f, false, FLinearColor(1.f, 0.85f, 0.6f))]
				+ SVerticalBox::Slot().AutoHeight()
				[
					Label(C.RelicArmor.empty() ? FString(TEXT(" ")) : FString::Printf(TEXT("Relic: %s. %s"), UTF8_TO_TCHAR(RelicArmorName(C.RelicArmor)), UTF8_TO_TCHAR(RelicArmorText(C.RelicArmor))),
						10.f, true, FLinearColor(1.f, 0.78f, 0.18f))
				]
			]
		]
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 16.f, 0.f)
		[
			Label(FString::Printf(TEXT("Focus %d"), C.Focus), 22.f, true, FLinearColor(0.4f, 0.75f, 1.f), false)
		], 0.75f, 10.f);
}

TSharedRef<SWidget> SDuelWidget::MakeCard(int32 HandIndex)
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	const Duel& D = S->GetDuel();
	const int32 Me = S->GetPlayerIndex();
	const Combatant& C = D.Get(Me);
	const bool bRelic = HandIndex == INDEX_NONE;
	const CardDef* Card = CardLibrary::Get().Find(bRelic ? C.RelicCard : C.Hand[HandIndex]);
	if (!Card)
	{
		return SNullWidget::NullWidget;
	}

	const int32 Cost = D.CostFor(Me, *Card);
	// Show damage as it would hit right now: gear damage, buffs and auras included.
	CardDef Shown = *Card;
	std::string Why;
	Shown.Text = D.LiveCardText(Me, *Card, &Why);
	const FString Tip = Why.empty() ? FString() : FString(TEXT("Damage now: ")) + UTF8_TO_TCHAR(Why.c_str()) + TEXT("\n(before enemy resist)");
	const int32 RelicWait = bRelic ? D.RelicWait(Me) : 0;
	const bool bUsable = S->IsPlanning() && RelicWait == 0 && Cost <= C.Focus && !C.Stunned;
	TWeakPtr<FDuelSession> Weak = Session;
	const FString Footer = bRelic ? (RelicWait > 0 ? FString::Printf(TEXT("Ready in %d"), RelicWait) : FString(TEXT("[R]"))) : FString::Printf(TEXT("[%d]"), HandIndex + 1);

	// Hovering a card pops it up a little toward the player. It grows from its
	// bottom edge, so the card never slides out from under the mouse.
	TSharedPtr<SBox> Holder;
	TSharedRef<float> Pop = MakeShared<float>(0.f);
	SAssignNew(Holder, SBox)
		.Visibility(EVisibility::Visible)
		.ToolTipText(FText::FromString(Tip))
		.RenderTransformPivot(FVector2D(0.5f, 1.f))
		[
			SNew(SButton)
			.ButtonStyle(&FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("NoBorder"))
			.ContentPadding(FMargin(0.f))
			.IsEnabled(bUsable)
			.OnClicked_Lambda([Weak, HandIndex]()
			{
				if (TSharedPtr<FDuelSession> P = Weak.Pin()) P->ClickCard(HandIndex);
				return FReply::Handled();
			})
			[
				CardFace(Shown, Cost, Footer, 1.f, !bUsable)
			]
		];
	TWeakPtr<SBox> WeakHolder = Holder;
	Holder->SetRenderTransform(TAttribute<TOptional<FSlateRenderTransform>>::CreateLambda([WeakHolder, Pop]() -> TOptional<FSlateRenderTransform>
	{
		const TSharedPtr<SBox> H = WeakHolder.Pin();
		const float Target = (H.IsValid() && H->IsHovered()) ? 1.f : 0.f;
		*Pop = FMath::FInterpTo(*Pop, Target, FSlateApplication::Get().GetDeltaTime(), 14.f);
		return FSlateRenderTransform(1.f + 0.2f * *Pop);
	}));
	return Holder.ToSharedRef();
}

TSharedRef<SWidget> SDuelWidget::MakeLog()
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	TSharedRef<SVerticalBox> Box = SNew(SVerticalBox);
	const TArray<FString>& Lines = S->GetLog();
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		const float Fade = 0.45f + 0.55f * float(i + 1) / float(Lines.Num());
		Box->AddSlot().AutoHeight().Padding(0.f, 2.f)[Label(Lines[i], 12.f, i == Lines.Num() - 1, FLinearColor(1.f, 1.f, 1.f, Fade))];
	}
	return Panel(Box, 0.55f, 10.f);
}

TSharedRef<SWidget> SDuelWidget::MakeResult()
{
	TSharedPtr<FDuelSession> S = Session.Pin();
	if (!S->IsFinished())
	{
		return SNullWidget::NullWidget;
	}
	const bool bWon = S->IsVictory();
	return Panel(
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
		[
			Label(bWon ? TEXT("Victory") : TEXT("Defeat"), 40.f, true, bWon ? FLinearColor(1.f, 0.8f, 0.3f) : FLinearColor(0.9f, 0.3f, 0.3f), false)
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f)
		[
			Label(bWon ? TEXT("The enemies fall. Card drops are coming next.") : TEXT("You fall back to regroup."), 14.f, false, FLinearColor::White, false)
		]
		+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 12.f, 0.f, 0.f)
		[
			SNew(SButton)
			.OnClicked_Lambda([this]() { OnLeave.ExecuteIfBound(); return FReply::Handled(); })
			[
				Label(TEXT("Back to exploring  [Enter]"), 16.f, true, FLinearColor::Black, false)
			]
		], 0.92f, 32.f);
}

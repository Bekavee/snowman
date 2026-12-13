#include "InteractionSystem.h"

#include "DuelCore.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "Camera/PlayerCameraManager.h"
#include "InputCoreTypes.h"
#include "Interactable.h"
#include "LootChest.h"
#include "LootDrop.h"
#include "Looting.h"
#include "NpcActor.h"
#include "PlayerProfile.h"
#include "SDuelWidget.h"
#include "SnowmanPlayerController.h"
#include "SnowmanVisuals.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
constexpr float ToastSeconds = 5.f;
constexpr int32 MaxToasts = 6;

const FSlateBrush* White() { return FCoreStyle::Get().GetBrush("WhiteBrush"); }

TSharedRef<STextBlock> Text(const FString& S, float Size, bool bBold = false, FLinearColor Color = FLinearColor::White, bool bWrap = false)
{
	return SNew(STextBlock).Text(FText::FromString(S)).Font(FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", FMath::RoundToInt(Size)))
		.ColorAndOpacity(Color).AutoWrapText(bWrap).ShadowOffset(FVector2D(1.f, 1.f)).ShadowColorAndOpacity(FLinearColor(0.f, 0.f, 0.f, 0.8f));
}

TSharedRef<SWidget> Button(const FString& Label, FLinearColor Color, TFunction<void()> OnClick, bool bEnabled = true)
{
	return SNew(SBox).MinDesiredWidth(150.f).HeightOverride(40.f)
	[
		SNew(SButton)
		.ButtonColorAndOpacity(Color)
		.IsEnabled(bEnabled)
		.HAlign(HAlign_Center).VAlign(VAlign_Center)
		.OnClicked_Lambda([OnClick]() { OnClick(); return FReply::Handled(); })
		[
			Text(Label, 14.f, true)
		]
	];
}
}

// ---------------------------------------------------------------------------
// HUD: prompt at the bottom middle, loot feed bottom right, gold top right.

class SInteractHud : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SInteractHud) {}
		SLATE_ARGUMENT(TWeakPtr<FInteractor>, Interactor)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Interactor = InArgs._Interactor;
		ChildSlot
		[
			SNew(SOverlay)
			.Visibility_Lambda([this]() { TSharedPtr<FInteractor> I = Interactor.Pin(); return I.IsValid() && I->IsHudShown() ? EVisibility::HitTestInvisible : EVisibility::Collapsed; })
			// Prompt.
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 170.f)
			[
				SNew(SBorder)
				.BorderImage(White())
				.BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.75f))
				.Padding(FMargin(14.f, 8.f))
				.Visibility_Lambda([this]() { return GetPrompt().IsEmpty() ? EVisibility::Collapsed : EVisibility::HitTestInvisible; })
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
					[
						SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.95f, 0.85f, 0.45f)).Padding(FMargin(10.f, 2.f))
						[
							SNew(STextBlock).Text(FText::FromString(TEXT("E"))).Font(FCoreStyle::GetDefaultFontStyle("Bold", 18)).ColorAndOpacity(FLinearColor(0.05f, 0.04f, 0.02f))
						]
					]
					+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
					[
						SNew(STextBlock)
						.Text_Lambda([this]() { return FText::FromString(GetPrompt()); })
						.Font(FCoreStyle::GetDefaultFontStyle("Bold", 18))
						.ShadowOffset(FVector2D(1.f, 1.f))
					]
				]
			]
			// Gold.
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Top).Padding(0.f, 20.f, 24.f, 0.f)
			[
				SNew(STextBlock)
				.Text_Lambda([this]() { TSharedPtr<FInteractor> I = Interactor.Pin(); return FText::FromString(FString::Printf(TEXT("Gold  %d"), I.IsValid() ? I->GetGold() : 0)); })
				.Font(FCoreStyle::GetDefaultFontStyle("Bold", 20))
				.ColorAndOpacity(SnowmanInteract::GoldColor())
				.ShadowOffset(FVector2D(1.f, 1.f))
			]
			// Loot feed.
			+ SOverlay::Slot().HAlign(HAlign_Right).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 24.f, 140.f)
			[
				SAssignNew(Feed, SVerticalBox)
			]
		];
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);
		TSharedPtr<FInteractor> I = Interactor.Pin();
		if (!I.IsValid() || !Feed.IsValid())
		{
			return;
		}
		const TArray<FInteractor::FToast>& Toasts = I->GetToasts();
		Feed->ClearChildren();
		for (const FInteractor::FToast& T : Toasts)
		{
			const float Alpha = FMath::Clamp((ToastSeconds - T.Age) / 1.f, 0.f, 1.f);
			FLinearColor C = T.Color;
			C.A = Alpha;
			Feed->AddSlot().AutoHeight().HAlign(HAlign_Right).Padding(0.f, 3.f)
			[
				SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.65f * Alpha)).Padding(FMargin(10.f, 5.f))
				[
					SNew(STextBlock).Text(FText::FromString(T.Line)).Font(FCoreStyle::GetDefaultFontStyle("Bold", 15)).ColorAndOpacity(C)
				]
			];
		}
	}

private:
	FString GetPrompt() const
	{
		TSharedPtr<FInteractor> I = Interactor.Pin();
		return I.IsValid() ? I->GetPrompt() : FString();
	}

	TWeakPtr<FInteractor> Interactor;
	TSharedPtr<SVerticalBox> Feed;
};

// ---------------------------------------------------------------------------
// NPC window: talk, take a gift, and (for trainers) learn spells.

class SNpcWindow : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNpcWindow) {}
		SLATE_ARGUMENT(TWeakObjectPtr<ANpcActor>, Npc)
		SLATE_ARGUMENT(TSharedPtr<FPlayerProfile>, Profile)
		SLATE_ARGUMENT(TWeakPtr<FInteractor>, Interactor)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		Npc = InArgs._Npc;
		Profile = InArgs._Profile;
		Interactor = InArgs._Interactor;
		ChildSlot
		[
			SNew(SOverlay)
			+ SOverlay::Slot()[SNew(SImage).Image(White()).ColorAndOpacity(FLinearColor(0.f, 0.f, 0.02f, 0.35f))]
			+ SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(0.f, 0.f, 0.f, 60.f)
			[
				SAssignNew(Content, SBox).WidthOverride(1100.f)
			]
		];
		// The first talk hands over any gift.
		if (ANpcActor* N = Npc.Get(); N && Profile.IsValid() && N->HasGift())
		{
			const int32 Gift = N->TakeGift();
			Profile->Gold += Gift;
			GiftLine = N->GetInfo().GiftLine;
			if (TSharedPtr<FInteractor> I = Interactor.Pin())
			{
				I->Toast(FString::Printf(TEXT("+%d gold from %s"), Gift, *N->GetInfo().Name), SnowmanInteract::GoldColor());
			}
		}
		Rebuild();
	}

	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override
	{
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Escape || Key == EKeys::E)
		{
			Close();
			return FReply::Handled();
		}
		return FReply::Unhandled();
	}

private:
	void Close()
	{
		if (TSharedPtr<FInteractor> I = Interactor.Pin())
		{
			I->CloseWindow();
		}
	}

	void Rebuild()
	{
		ANpcActor* N = Npc.Get();
		if (!N || !Content.IsValid())
		{
			Close();
			return;
		}
		const FNpcInfo& Info = N->GetInfo();
		const FLinearColor NameColor = N->IsTrainer() ? FLinearColor(0.55f, 0.8f, 1.f) : FLinearColor(1.f, 0.85f, 0.5f);

		TSharedRef<SVerticalBox> Body = SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom)[Text(Info.Name, 24.f, true, NameColor)]
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Bottom).Padding(12.f, 0.f, 0.f, 3.f)[Text(Info.Title, 15.f, false, FLinearColor(0.8f, 0.8f, 0.85f))]
				+ SHorizontalBox::Slot().FillWidth(1.f)
				+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Text(FString::Printf(TEXT("Gold  %d"), Profile->Gold), 16.f, true, SnowmanInteract::GoldColor())]
			];

		if (bTrainerPage)
		{
			BuildTrainer(*Body, Info);
		}
		else
		{
			const int32 GreetIndex = Page - (GiftLine.IsEmpty() ? 0 : 1);
			const FString Line = GreetIndex < 0 ? GiftLine : Info.Greeting.IsValidIndex(GreetIndex) ? Info.Greeting[GreetIndex] : FString(TEXT("Well met."));
			Body->AddSlot().AutoHeight().Padding(0.f, 12.f)[Text(Line, 17.f, false, FLinearColor::White, true)];
			TSharedRef<SHorizontalBox> Buttons = SNew(SHorizontalBox);
			if (Page + 1 < LineCount(Info))
			{
				Buttons->AddSlot().AutoWidth().Padding(0.f, 0.f, 10.f, 0.f)[Button(TEXT("Tell me more"), FLinearColor(0.25f, 0.3f, 0.45f), [this]() { ++Page; Rebuild(); })];
			}
			if (N->IsTrainer())
			{
				Buttons->AddSlot().AutoWidth().Padding(0.f, 0.f, 10.f, 0.f)[Button(TEXT("Teach me a spell"), FLinearColor(0.2f, 0.4f, 0.75f), [this]() { bTrainerPage = true; Message.Reset(); Rebuild(); })];
			}
			Buttons->AddSlot().AutoWidth()[Button(TEXT("Goodbye"), FLinearColor(0.35f, 0.2f, 0.2f), [this]() { Close(); })];
			Body->AddSlot().AutoHeight()[Buttons];
		}

		Content->SetContent(
			SNew(SBorder).BorderImage(White()).BorderBackgroundColor(FLinearColor(0.05f, 0.06f, 0.1f, 0.94f)).Padding(20.f)
			[
				Body
			]);
	}

	// Gift line (if any) comes first, then the greeting lines.
	int32 LineCount(const FNpcInfo& Info) const
	{
		return Info.Greeting.Num() + (GiftLine.IsEmpty() ? 0 : 1);
	}

	void BuildTrainer(SVerticalBox& Body, const FNpcInfo& Info)
	{
		using namespace SnowmanDuel;
		Body.AddSlot().AutoHeight().Padding(0.f, 8.f)[Text(TEXT("Learned spells go into your collection: open the backpack (B), Deck tab, to put them in a deck."), 14.f, false, FLinearColor(0.75f, 0.8f, 0.9f), true)];
		TSharedRef<SHorizontalBox> Row = SNew(SHorizontalBox);
		for (const FTrainerSpell& Spell : Info.Teaches)
		{
			const CardDef* Card = CardLibrary::Get().Find(TCHAR_TO_UTF8(*Spell.CardId));
			if (!Card)
			{
				continue;
			}
			const bool bKnown = SnowmanInteract::KnowsSpell(*Profile, Spell.CardId);
			const bool bAfford = Profile->Gold >= Spell.Price;
			const FString Footer = bKnown ? FString(TEXT("Known")) : FString::Printf(TEXT("%d gold"), Spell.Price);
			const FString CardId = Spell.CardId;
			const int32 Price = Spell.Price;
			Row->AddSlot().AutoWidth().Padding(0.f, 0.f, 14.f, 0.f)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()[MakeCardFace(*Card, Card->Rank, Footer, 1.0f, bKnown)]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.f, 6.f, 0.f, 0.f)
				[
					Button(bKnown ? TEXT("Known") : FString::Printf(TEXT("Learn (%d)"), Price), bAfford && !bKnown ? FLinearColor(0.2f, 0.55f, 0.3f) : FLinearColor(0.25f, 0.25f, 0.28f),
						[this, CardId, Price]() { Learn(CardId, Price); }, !bKnown && bAfford)
				]
			];
		}
		Body.AddSlot().AutoHeight().Padding(0.f, 6.f)[SNew(SScrollBox).Orientation(Orient_Horizontal) + SScrollBox::Slot()[Row]];
		if (!Message.IsEmpty())
		{
			Body.AddSlot().AutoHeight().Padding(0.f, 4.f)[Text(Message, 15.f, true, FLinearColor(0.6f, 1.f, 0.6f))];
		}
		Body.AddSlot().AutoHeight().Padding(0.f, 8.f, 0.f, 0.f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 10.f, 0.f)[Button(TEXT("Back"), FLinearColor(0.25f, 0.3f, 0.45f), [this]() { bTrainerPage = false; Rebuild(); })]
			+ SHorizontalBox::Slot().AutoWidth()[Button(TEXT("Goodbye"), FLinearColor(0.35f, 0.2f, 0.2f), [this]() { Close(); })]
		];
	}

	void Learn(const FString& CardId, int32 Price)
	{
		if (!Profile.IsValid() || Profile->Gold < Price || SnowmanInteract::KnowsSpell(*Profile, CardId))
		{
			return;
		}
		Profile->Gold -= Price;
		const int32 Added = SnowmanInteract::LearnSpell(*Profile, CardId);
		const SnowmanDuel::CardDef* Card = SnowmanDuel::CardLibrary::Get().Find(TCHAR_TO_UTF8(*CardId));
		const FString Name = Card ? UTF8_TO_TCHAR(Card->Name.c_str()) : *CardId;
		Message = FString::Printf(TEXT("You learned %s. %d copies added to your spells."), *Name, Added);
		if (TSharedPtr<FInteractor> I = Interactor.Pin())
		{
			I->Toast(FString::Printf(TEXT("Learned %s"), *Name), Card ? SnowmanVisuals::ElementColor(Card->Elem) : FLinearColor::White);
		}
		Rebuild();
	}

	TWeakObjectPtr<ANpcActor> Npc;
	TSharedPtr<FPlayerProfile> Profile;
	TWeakPtr<FInteractor> Interactor;
	TSharedPtr<SBox> Content;
	FString GiftLine;
	FString Message;
	int32 Page = 0;
	bool bTrainerPage = false;
};

// ---------------------------------------------------------------------------

FInteractor::FInteractor(ASnowmanPlayerController* InOwner)
	: Owner(InOwner)
{
}

FInteractor::~FInteractor()
{
	Shutdown();
}

void FInteractor::Shutdown()
{
	if (GEngine && GEngine->GameViewport)
	{
		if (Hud.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Hud.ToSharedRef());
		if (Window.IsValid()) GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	}
	Hud.Reset();
	Window.Reset();
}

int32 FInteractor::GetGold() const
{
	const ASnowmanPlayerController* PC = Owner.Get();
	return PC ? PC->GetProfile().Gold : 0;
}

void FInteractor::ShowHud()
{
	if (Hud.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	Hud = SNew(SInteractHud).Interactor(AsShared());
	GEngine->GameViewport->AddViewportWidgetContent(Hud.ToSharedRef(), 5);
}

void FInteractor::Toast(const FString& Line, const FLinearColor& Color)
{
	if (Line.IsEmpty())
	{
		return;
	}
	Toasts.Add({ Line, Color, 0.f });
	while (Toasts.Num() > MaxToasts)
	{
		Toasts.RemoveAt(0);
	}
	UE_LOG(LogSnowman, Log, TEXT("Loot: %s"), *Line);
}

AInteractable* FInteractor::FindFocus() const
{
	ASnowmanPlayerController* PC = Owner.Get();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Pawn)
	{
		return nullptr;
	}
	const FVector Me = Pawn->GetActorLocation();
	const FVector Look = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation().Vector().GetSafeNormal2D() : Pawn->GetActorForwardVector();
	AInteractable* Best = nullptr;
	float BestScore = TNumericLimits<float>::Max();
	for (TActorIterator<AInteractable> It(PC->GetWorld()); It; ++It)
	{
		AInteractable* Thing = *It;
		if (Thing->IsHidden() || Thing->GetPrompt().IsEmpty())
		{
			continue;
		}
		const FVector To = Thing->GetFocusPoint() - Me;
		const float Flat = To.Size2D();
		if (Flat > Thing->GetReach() || FMath::Abs(To.Z) > 260.f)
		{
			continue;
		}
		// Prefer what you're looking at, then what's closest.
		const float Facing = FVector::DotProduct(Look, To.GetSafeNormal2D());
		const float Score = Flat * (1.6f - Facing);
		if (Score < BestScore)
		{
			BestScore = Score;
			Best = Thing;
		}
	}
	return Best;
}

void FInteractor::Tick(float DeltaSeconds, bool bExploring)
{
	ShowHud();
	for (int32 i = Toasts.Num() - 1; i >= 0; --i)
	{
		Toasts[i].Age += DeltaSeconds;
		if (Toasts[i].Age > ToastSeconds)
		{
			Toasts.RemoveAt(i);
		}
	}
	ASnowmanPlayerController* PC = Owner.Get();
	bHudShown = bExploring && !Window.IsValid();
	if (!PC || !bExploring || Window.IsValid())
	{
		Prompt.Reset();
		Focus.Reset();
		return;
	}
	AInteractable* Thing = FindFocus();
	Focus = Thing;
	Prompt = Thing ? Thing->GetPrompt() : FString();
	if (Thing && PC->WasInputKeyJustPressed(EKeys::E))
	{
		Thing->Interact(PC);
	}
}

void FInteractor::OpenNpc(ANpcActor* Npc)
{
	ASnowmanPlayerController* PC = Owner.Get();
	if (!PC || !Npc || Window.IsValid() || !GEngine || !GEngine->GameViewport)
	{
		return;
	}
	Window = SNew(SNpcWindow).Npc(Npc).Profile(PC->GetProfilePtr()).Interactor(AsShared());
	GEngine->GameViewport->AddViewportWidgetContent(Window.ToSharedRef(), 16);
	PC->SetIgnoreMoveInput(true);
	PC->SetIgnoreLookInput(true);
	PC->bShowMouseCursor = true;
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Window);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	PC->SetInputMode(Mode);
	Prompt.Reset();
}

void FInteractor::CloseWindow()
{
	ASnowmanPlayerController* PC = Owner.Get();
	if (!Window.IsValid())
	{
		return;
	}
	if (GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Window.ToSharedRef());
	}
	Window.Reset();
	if (PC)
	{
		PC->ResetIgnoreMoveInput();
		PC->ResetIgnoreLookInput();
		PC->bShowMouseCursor = false;
		PC->SetInputMode(FInputModeGameOnly());
	}
}

void FInteractor::DropDuelSpoils(const FVector& Where)
{
	ASnowmanPlayerController* PC = Owner.Get();
	if (!PC)
	{
		return;
	}
	std::mt19937 Rng(SnowmanInteract::NewSeed());
	SnowmanInteract::SpillLoot(PC->GetWorld(), Where, SnowmanLoot::Roll(SnowmanLoot::DuelSpoils(), Rng), 160.f);
}

void FInteractor::SpawnTestCamp()
{
	ASnowmanPlayerController* PC = Owner.Get();
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (bCampSpawned || !Pawn)
	{
		return;
	}
	bCampSpawned = true;
	UWorld* World = PC->GetWorld();
	const FRotator Facing(0.f, Pawn->GetActorRotation().Yaw, 0.f);
	const FVector Fwd = Facing.Vector();
	const FVector Right = FRotationMatrix(Facing).GetUnitAxis(EAxis::Y);
	const FVector Me = Pawn->GetActorLocation();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto At = [&](float Forward, float Side) { return Me + Fwd * Forward + Right * Side; };
	auto FacingPlayer = [&](const FVector& From) { return FRotator(0.f, (Me - From).Rotation().Yaw, 0.f); };

	// Loot lying right in front of you, to try picking up.
	{
		using SnowmanLoot::Drop;
		const Drop Ground[] = {
			{ Drop::Kind::Gold, "", SnowmanLoot::Tier::Common, 25 },
			{ Drop::Kind::Gear, "travelers_hood", SnowmanLoot::Tier::Common, 0 },
			{ Drop::Kind::Gear, "stormglass_circlet", SnowmanLoot::Tier::Legendary, 0 },
		};
		const FVector Spots[] = { At(350.f, -120.f), At(420.f, 40.f), At(330.f, 170.f) };
		for (int32 i = 0; i < 3; ++i)
		{
			if (ALootDrop* Loot = World->SpawnActor<ALootDrop>(Spots[i], FRotator::ZeroRotator, Params))
			{
				Loot->Init(Ground[i]);
			}
		}
	}

	// The camp sits off to the left, clear of the enemies ahead.
	const FVector Camp = At(300.f, -900.f);
	if (ALootChest* Chest = World->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), FTransform(FacingPlayer(Camp + Fwd * 200.f), Camp + Fwd * 200.f)))
	{
		Chest->SetKind(EChestKind::Wooden);
		Chest->FinishSpawning(FTransform(FacingPlayer(Camp + Fwd * 200.f), Camp + Fwd * 200.f));
	}
	const FVector GildedAt = Camp + Fwd * 450.f - Right * 250.f;
	if (ALootChest* Chest = World->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), FTransform(FacingPlayer(GildedAt), GildedAt)))
	{
		Chest->SetKind(EChestKind::Gilded);
		Chest->FinishSpawning(FTransform(FacingPlayer(GildedAt), GildedAt));
	}

	// Test chest that always holds the Cinderheart Relic.
	const FVector AncientAt = Camp + Fwd * 550.f + Right * 150.f;
	if (ALootChest* Chest = World->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), FTransform(FacingPlayer(AncientAt), AncientAt)))
	{
		Chest->SetKind(EChestKind::Ancient);
		Chest->FinishSpawning(FTransform(FacingPlayer(AncientAt), AncientAt));
	}

	// Armory chest: every armor piece in the game spills out (Branden, 2026-12-13).
	const FVector ArmoryAt = Camp + Fwd * 300.f + Right * 420.f;
	if (ALootChest* Chest = World->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), FTransform(FacingPlayer(ArmoryAt), ArmoryAt)))
	{
		Chest->SetKind(EChestKind::Armory);
		Chest->FinishSpawning(FTransform(FacingPlayer(ArmoryAt), ArmoryAt));
	}

	auto SpawnNpc = [&](const FVector& Where, const FNpcInfo& Info)
	{
		const FTransform T(FacingPlayer(Where), Where);
		if (ANpcActor* Npc = World->SpawnActorDeferred<ANpcActor>(ANpcActor::StaticClass(), T))
		{
			Npc->SetInfo(Info);
			Npc->FinishSpawning(T);
		}
	};

	FNpcInfo Elder;
	Elder.Name = TEXT("Old Maren");
	Elder.Title = TEXT("Camp Elder");
	Elder.Race = SnowmanVisuals::ERace::Dwarf;
	Elder.GiftGold = 100;
	Elder.GiftLine = TEXT("Another wanderer! You look half starved and twice as broke. Here, take this purse. Every spell worth casting costs coin to learn.");
	Elder.Greeting = {
		TEXT("Chests turn up all over these hills. Most hold coin and plain gear. Now and then one holds something Legendary, gold as sunrise."),
		TEXT("And Relics... I've seen one, once. A beam of orange light you could spot from the next valley. They're rare, but every beast and chest has a chance."),
		TEXT("If you want new spells, talk to the trainers by the fire. Bring gold."),
	};
	SpawnNpc(Camp - Fwd * 100.f + Right * 150.f, Elder);

	FNpcInfo Storm;
	Storm.Name = TEXT("Vessa Thunderhand");
	Storm.Title = TEXT("Storm Trainer");
	Storm.Race = SnowmanVisuals::ERace::Elf;
	Storm.Wand = SnowmanVisuals::EWeapon::Legendary;
	Storm.Greeting = {
		TEXT("Storm magic hits everything at once. It doesn't linger like your fire does. One crack and the whole field feels it."),
	};
	Storm.Teaches = { { TEXT("static_charge"), 20 }, { TEXT("static_field"), 20 }, { TEXT("chain_lightning"), 120 }, { TEXT("thunderstorm"), 150 } };
	SpawnNpc(Camp + Fwd * 100.f - Right * 300.f, Storm);

	FNpcInfo Stone;
	Stone.Name = TEXT("Borin Deepstone");
	Stone.Title = TEXT("Stone Trainer");
	Stone.Race = SnowmanVisuals::ERace::Ogre;
	Stone.Greeting = {
		TEXT("Stone is patience. Hold the line, then crush them when they tire."),
	};
	Stone.Teaches = { { TEXT("grit"), 20 }, { TEXT("quake"), 90 }, { TEXT("crush"), 120 } };
	SpawnNpc(Camp - Fwd * 150.f - Right * 250.f, Stone);

	Toast(TEXT("A camp lies to your left. Walk up to things and press E."), FLinearColor(0.85f, 0.9f, 1.f));
}

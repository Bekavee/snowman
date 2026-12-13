#include "SnowmanPlayerController.h"
#include <algorithm>
#include "Misc/App.h"

#include "DuelSession.h"
#include "EncounterActor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "SDuelWidget.h"
#include "SRacePicker.h"
#include "SnowmanCharacter.h"
#include "SnowmanVisuals.h"
#include "SpellFx.h"
#include "PlayerProfile.h"
#include "SBackpack.h"
#include "WeaponBuilder.h"
#include "DuelCore.h"
#include "Camera/CameraActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#include "Misc/Paths.h"
#include "InteractionSystem.h"
#include "UObject/UObjectIterator.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "EngineUtils.h"

ASnowmanPlayerController::ASnowmanPlayerController()
{
	Profile = MakeShared<FPlayerProfile>();
	PrimaryActorTick.bCanEverTick = true;
}

void ASnowmanPlayerController::StartDuel(AEncounterActor* Encounter)
{
	if (IsInDuel() || !Encounter)
	{
		return;
	}
	ActiveEncounter = Encounter;
	SnowmanDuel::Combatant Me = Profile->MakeCombatant();
	// Test: -AutoCast=stoke,scorch,kindle fills the deck with those cards and
	// plays them in order (each once its Focus is there), passing otherwise.
	AutoCastIds.Reset();
	AutoCastNext = 0;
	AutoCastRound = -1;
	FString AutoCast;
	if (FParse::Value(FCommandLine::Get(), TEXT("AutoCast="), AutoCast, false))
	{
		AutoCast.ParseIntoArray(AutoCastIds, TEXT(","));
		if (AutoCastIds.Num() > 0)
		{
			Me.Deck.clear();
			for (int32 i = 0; i < 24; ++i)
			{
				Me.Deck.push_back(TCHAR_TO_UTF8(*AutoCastIds[i % AutoCastIds.Num()]));
			}
		}
	}
	Session = MakeShared<FDuelSession>(Me, Encounter->MakeEnemies(), static_cast<uint32>(FDateTime::Now().GetTicks() & 0xffffffff) + DuelCount++);
	TWeakObjectPtr<ASnowmanPlayerController> WeakSelf(this);
	Session->OnEventShown = [WeakSelf](const SnowmanDuel::DuelEvent& E)
	{
		if (WeakSelf.IsValid())
		{
			WeakSelf->OnDuelEvent(E);
		}
	};

	// Freeze exploring and hand the mouse to the duel screen.
	SetIgnoreMoveInput(true);
	SetIgnoreLookInput(true);
	if (ACharacter* Char = Cast<ACharacter>(GetPawn()))
	{
		// Stand still on the duel spot for the whole duel.
		Char->GetCharacterMovement()->StopMovementImmediately();
		Char->GetCharacterMovement()->DisableMovement();
	}
	StageDuel(Encounter);
	Encounter->SetDueling(true);
	SpawnAuras();
	// Everyone in the circle squares up with their own intro (level start or a taunt).
	if (ACharacter* Char = Cast<ACharacter>(GetPawn()))
	{
		SnowmanVisuals::PlayIntro(Char->GetMesh());
	}
	for (int32 i = 0; i < 2; ++i)
	{
		SnowmanVisuals::PlayIntro(Encounter->GetFigure(i));
	}

	bShowMouseCursor = true;
	FInputModeUIOnly Mode;
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);

	ShowScreen();
}

void ASnowmanPlayerController::UpdateBodyBudget()
{
	// Cloth (Paragon capes and skirts) cost ~21 ms a frame across the world's
	// ~350 cloth bodies. Only bodies near the camera, the player and the duel
	// fighters simulate it; everything else also animates only when on screen,
	// at a reduced rate with distance.
	FVector Eye;
	FRotator EyeRot;
	GetPlayerViewPoint(Eye, EyeRot);
	const APawn* Me = GetPawn();
	const float NearSq = FMath::Square(3000.f);   // covers the duel ring from the high duel camera
	int32 Live = 0, Paused = 0;
	for (TObjectIterator<USkeletalMeshComponent> It; It; ++It)
	{
		USkeletalMeshComponent* Body = *It;
		if (!Body->IsRegistered() || Body->GetWorld() != GetWorld())
		{
			continue;
		}
		const bool bMine = Me && Body->GetOwner() == Me;
		if (!bMine && !Body->bEnableUpdateRateOptimizations)
		{
			Body->bEnableUpdateRateOptimizations = true;
			Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		}
		const USkeletalMesh* Mesh = Body->GetSkeletalMeshAsset();
		if (!Mesh || !Mesh->HasActiveClothingAssets())
		{
			continue;
		}
		const bool bNear = bMine || FVector::DistSquared(Body->GetComponentLocation(), Eye) < NearSq;
		if (bNear && Body->IsClothingSimulationSuspended())
		{
			Body->ResumeClothingSimulation();
		}
		else if (!bNear && !Body->IsClothingSimulationSuspended())
		{
			Body->SuspendClothingSimulation();
		}
		(bNear ? Live : Paused)++;
	}
	static int32 LastLive = -1;
	if (Live != LastLive)
	{
		LastLive = Live;
		UE_LOG(LogTemp, Verbose, TEXT("Body budget: %d cloth bodies live, %d paused"), Live, Paused);
	}
}

void ASnowmanPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	if (GetWorld()->GetTimeSeconds() >= BodyBudgetAt)
	{
		BodyBudgetAt = GetWorld()->GetTimeSeconds() + 1.f;
		UpdateBodyBudget();
	}
	// B opens the backpack while exploring (the backpack closes itself with B or Esc).
	const bool bTalking = Interactor.IsValid() && Interactor->IsWindowOpen();
	if (!Session.IsValid() && !RacePicker.IsValid() && !Backpack.IsValid() && !bTalking && WasInputKeyJustPressed(EKeys::B))
	{
		ToggleBackpack();
	}
	// E uses whatever is in front of you: loot, chests, people.
	if (Interactor.IsValid())
	{
		Interactor->Tick(DeltaTime, !Session.IsValid() && !RacePicker.IsValid() && !Backpack.IsValid());
	}
	TickWalkTest();
	// Test: -LogFrameTime logs the average and worst frame time every 5 s.
	static const bool bLogFrames = FParse::Param(FCommandLine::Get(), TEXT("LogFrameTime"));
	if (bLogFrames)
	{
		FrameSum += FApp::GetDeltaTime();
		FrameWorst = FMath::Max(FrameWorst, (float)FApp::GetDeltaTime());
		++FrameCount;
		if (FrameSum >= 5.f)
		{
			UE_LOG(LogTemp, Warning, TEXT("FrameTime: avg %.1f ms (%.0f fps), worst %.1f ms over %d frames at %.0f s"),
				1000.f * FrameSum / FrameCount, FrameCount / FrameSum, 1000.f * FrameWorst, FrameCount, GetWorld()->GetTimeSeconds());
			FrameSum = 0.f; FrameWorst = 0.f; FrameCount = 0;
		}
	}
	if (Session.IsValid())
	{
		Session->Tick(DeltaTime);
		UpdateHover();
		TickAutoCast();
		// Between rounds, show exactly what's on everyone.
		if (Session->IsPlanning() || Session->IsFinished())
		{
			for (int32 i = 0; i < Auras.Num(); ++i)
			{
				SyncAura(i);
			}
		}
	}
	if (ACameraActor* Cam = DuelCamera.Get())
	{
		// Ease toward the circle during a cast, back out after it.
		if (PushTarget > 0.f && GetWorld()->GetTimeSeconds() > PushUntil)
		{
			PushTarget = 0.f;
		}
		PushAmount = FMath::FInterpTo(PushAmount, PushTarget, DeltaTime, PushTarget > PushAmount ? 1.6f : 2.2f);
		FVector Pos = CameraBase + (CameraFocus - CameraBase) * PushAmount;
		if (ShakeAmount > 0.2f)
		{
			Pos += FMath::VRand() * ShakeAmount;
			ShakeAmount = FMath::FInterpTo(ShakeAmount, 0.f, DeltaTime, 7.f);
		}
		else
		{
			ShakeAmount = 0.f;
		}
		Cam->SetActorLocation(Pos);
	}
}

void ASnowmanPlayerController::LegendaryImpact()
{
	// A heavy shake and a short slow-motion beat (0.4x for 0.15 s of real time).
	bLegendarySlowmoArmed = false;
	ShakeAmount = FMath::Max(ShakeAmount, 32.f);
	UWorld* World = GetWorld();
	UGameplayStatics::SetGlobalTimeDilation(World, 0.4f);
	TWeakObjectPtr<UWorld> WeakWorld(World);
	FTimerHandle Handle;
	// Timers run in dilated time: 0.06 s at 0.4x is 0.15 s on the clock.
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakWorld]()
	{
		if (WeakWorld.IsValid())
		{
			UGameplayStatics::SetGlobalTimeDilation(WeakWorld.Get(), 1.f);
		}
	}), 0.06f, false);
}

void ASnowmanPlayerController::AddShake(float Amount)
{
	ShakeAmount = FMath::Min(40.f, ShakeAmount + Amount);
}

void ASnowmanPlayerController::FleeDuel()
{
	bFleeing = true;
	LeaveDuel();
	bFleeing = false;
}

void ASnowmanPlayerController::LeaveDuel()
{
	// Never leave the world in slow motion.
	UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.f);
	if (!Session.IsValid())
	{
		return;
	}
	const bool bWon = Session->IsFinished() && Session->IsVictory();
	UE_LOG(LogTemp, Warning, TEXT("Duel left at %.1f s (finished %d, won %d, fled %d)"), GetWorld()->GetTimeSeconds(),
		Session->IsFinished() ? 1 : 0, bWon ? 1 : 0, bFleeing ? 1 : 0);
	ClearAuras();
	Session.Reset();
	HideScreen();

	ResetIgnoreMoveInput();
	ResetIgnoreLookInput();
	bShowMouseCursor = false;
	SetInputMode(FInputModeGameOnly());

	if (APawn* MyPawn = GetPawn())
	{
		SetViewTargetWithBlend(MyPawn, 0.6f, VTBlend_Cubic);
		if (ACharacter* Char = Cast<ACharacter>(MyPawn))
		{
			SnowmanVisuals::ResetToLocomotion(Char->GetMesh());
			Char->GetCharacterMovement()->StopMovementImmediately();
			Char->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			if (bDuelScaled)
			{
				Char->GetMesh()->SetRelativeScale3D(Char->GetMesh()->GetRelativeScale3D() / SnowmanVisuals::DuelBodyScale);
				bDuelScaled = false;
			}
		}
	}
	if (ACameraActor* Cam = DuelCamera.Get())
	{
		Cam->SetLifeSpan(1.f);
	}
	DuelCamera.Reset();

	AEncounterActor* Encounter = ActiveEncounter.Get();
	ActiveEncounter.Reset();
	if (!Encounter)
	{
		return;
	}
	Encounter->SetDueling(false);
	if (bWon)
	{
		// Beaten enemies leave; a new group shows up somewhere nearby.
		const FVector Where = Encounter->GetActorLocation();
		// They leave their spoils behind on the ground.
		if (Interactor.IsValid())
		{
			const FTransform Spot = Encounter->GetPlayerDuelSpot();
			Interactor->DropDuelSpoils(FMath::Lerp(Where, Spot.GetLocation(), 0.35f));
		}
		Encounter->Destroy();
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateUObject(this, &ASnowmanPlayerController::SpawnNextEncounter, Where), 3.f, false);
	}
	else
	{
		// Lost or fled: step back out of the ring and get some grace.
		if (bFleeing)
		{
			Encounter->IgnoreUntilPlayerLeaves();
		}
		else
		{
			Encounter->Cooldown(4.f);
		}
		Encounter->ResetFigures();
		if (APawn* MyPawn = GetPawn())
		{
			// Step out of the ring onto the real ground (never inside a hill, which
			// would fling the character across the map).
			const FVector Away = (MyPawn->GetActorLocation() - Encounter->GetActorLocation()).GetSafeNormal2D();
			const FVector Ground = AEncounterActor::GroundAt(GetWorld(), Encounter->GetActorLocation() + Away * 1100.f, MyPawn);
			MyPawn->SetActorLocation(Ground + FVector(0.f, 0.f, MyPawn->GetSimpleCollisionHalfHeight() + 5.f), false, nullptr, ETeleportType::ResetPhysics);
		}
	}
}

void ASnowmanPlayerController::SpawnNextEncounter(FVector Near)
{
	// Try a few spots around and keep the flattest, so the ring isn't on a cliff.
	const FVector From = GetPawn() ? GetPawn()->GetActorLocation() : Near;
	FVector Where = Near;
	float Best = TNumericLimits<float>::Max();
	const float Start = FMath::FRandRange(0.f, 2.f * PI);
	for (int32 i = 0; i < 8; ++i)
	{
		const float Angle = Start + i * PI / 4.f;
		const FVector Candidate = AEncounterActor::GroundAt(GetWorld(), Near + FVector(FMath::Cos(Angle) * 1400.f, FMath::Sin(Angle) * 1400.f, 0.f));
		const float Bumps = AEncounterActor::Unevenness(GetWorld(), Candidate, Candidate - From);
		if (Bumps < Best)
		{
			Best = Bumps;
			Where = Candidate;
		}
	}
	Where.Z += 20.f;
	// Face away from the player so the enemies end up on the far side of the ring.
	const FRotator Facing(0.f, (Where - From).Rotation().Yaw, 0.f);
	GetWorld()->SpawnActor<AEncounterActor>(Where, Facing);
}

void ASnowmanPlayerController::ShowScreen()
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	TWeakObjectPtr<ASnowmanPlayerController> WeakThis(this);
	Screen = SNew(SDuelWidget)
		.Session(Session)
		.OnLeave(FSimpleDelegate::CreateLambda([WeakThis]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->LeaveDuel();
			}
		}))
		.OnFlee(FSimpleDelegate::CreateLambda([WeakThis]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->FleeDuel();
			}
		}));
	GEngine->GameViewport->AddViewportWidgetContent(Screen.ToSharedRef(), 10);
	FSlateApplication::Get().SetKeyboardFocus(Screen);
}

void ASnowmanPlayerController::HideScreen()
{
	if (Screen.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Screen.ToSharedRef());
	}
	Screen.Reset();
}

void ASnowmanPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	HideScreen();
	Session.Reset();
	if (Interactor.IsValid())
	{
		Interactor->Shutdown();
		Interactor.Reset();
	}
	Super::EndPlay(EndPlayReason);
}

void ASnowmanPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// Build the glow material now so its shaders are ready by the first spell.
	SnowmanVisuals::GlowMaterial();
	SnowmanVisuals::WarmEffects();
	if (!IsLocalController())
	{
		return;
	}
	Interactor = MakeShared<FInteractor>(this);
	// Test capture: -ShotAt=8,15,22 saves the game's own screenshots at those
	// seconds (Saved/Screenshots), -QuitAfter=30 closes the game. Off unless passed.
	FString ShotAt;
	if (FParse::Value(FCommandLine::Get(), TEXT("ShotAt="), ShotAt, false))
	{
		TArray<FString> Times;
		ShotAt.ParseIntoArray(Times, TEXT(","));
		for (const FString& T : Times)
		{
			const float Seconds = FCString::Atof(*T);
			FTimerHandle Handle;
			GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Seconds]()
			{
				FScreenshotRequest::RequestScreenshot(FPaths::ScreenShotDir() / FString::Printf(TEXT("SnowmanTest_%03d.png"), FMath::RoundToInt(Seconds)), true, false);
			}), FMath::Max(0.1f, Seconds), false);
		}
	}
	float QuitAfter = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("QuitAfter="), QuitAfter) && QuitAfter > 0.f)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([]() { FPlatformMisc::RequestExit(false, TEXT("QuitAfter")); }), QuitAfter, false);
	}
	// Test shortcut: -AutoBegin [-Race=Elf] [-Weapon=Relic|kingsbane] [-AutoDuel] skips the
	// creation screen (and with -AutoDuel starts the first duel right away).
	if (FParse::Param(FCommandLine::Get(), TEXT("AutoBegin")))
	{
		FString RaceName, WeaponName;
		FParse::Value(FCommandLine::Get(), TEXT("Race="), RaceName);
		FParse::Value(FCommandLine::Get(), TEXT("Weapon="), WeaponName);
		SnowmanVisuals::ERace Race = SnowmanVisuals::ERace::Human;
		SnowmanVisuals::EWeapon Weapon = SnowmanVisuals::EWeapon::Common;
		for (const SnowmanVisuals::FRaceInfo& Info : SnowmanVisuals::Races())
		{
			if (RaceName.Equals(Info.Name, ESearchCase::IgnoreCase)) Race = Info.Race;
		}
		for (const SnowmanVisuals::FWeaponInfo& Info : SnowmanVisuals::Weapons())
		{
			if (!WeaponName.IsEmpty() && FString(Info.Name).StartsWith(WeaponName, ESearchCase::IgnoreCase)) Weapon = Info.Weapon;
		}
		if (ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(GetPawn()))
		{
			Char->SetRace(Race);
		}
		Profile->WeaponId = SnowmanWeapons::Default(SnowmanVisuals::EWeaponType::Wand, Weapon).Id;
		if (const SnowmanWeapons::FWeaponDef* ById = SnowmanWeapons::Find(WeaponName))
		{
			Profile->WeaponId = ById->Id; // any weapon by id, e.g. -Weapon=ferryman_light
		}
		ApplyLoadout();
		SetInputMode(FInputModeGameOnly());
		SpawnFirstEncounter();
		return;
	}
	ShowRacePicker();
}

void ASnowmanPlayerController::ShowRacePicker()
{
	// Human only for now (Branden, 2026-12-13): no race pick, start straight in
	// as a human with the common wand.
	if (ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(GetPawn()))
	{
		Char->SetRace(SnowmanVisuals::ERace::Human);
	}
	Profile->WeaponId = SnowmanWeapons::Default(SnowmanVisuals::EWeaponType::Wand, SnowmanVisuals::EWeapon::Common).Id;
	ApplyLoadout();
	SetInputMode(FInputModeGameOnly());
	SpawnFirstEncounter();
	if (true) return;
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	TWeakObjectPtr<ASnowmanPlayerController> WeakThis(this);
	RacePicker = SNew(SRacePicker)
		.OnPicked_Lambda([WeakThis](SnowmanVisuals::ERace Race, SnowmanVisuals::EWeapon Weapon)
		{
			if (ASnowmanPlayerController* PC = WeakThis.Get())
			{
				if (ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(PC->GetPawn()))
				{
					Char->SetRace(Race);
				}
				PC->Profile->WeaponId = SnowmanWeapons::Default(SnowmanVisuals::EWeaponType::Wand, Weapon).Id;
				PC->ApplyLoadout();
				PC->HideRacePicker();
				PC->SpawnFirstEncounter();
			}
		});
	GEngine->GameViewport->AddViewportWidgetContent(RacePicker.ToSharedRef(), 20);
	bShowMouseCursor = true;
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(RacePicker);
	SetInputMode(Mode);
}

void ASnowmanPlayerController::HideRacePicker()
{
	if (RacePicker.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(RacePicker.ToSharedRef());
	}
	RacePicker.Reset();
	bShowMouseCursor = false;
	SetInputMode(FInputModeGameOnly());
}

void ASnowmanPlayerController::StageDuel(AEncounterActor* Encounter)
{
	APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		return;
	}
	// Player steps onto their side of the ring, facing the enemies.
	const FTransform Spot = Encounter->GetPlayerDuelSpot();
	const float HalfHeight = MyPawn->GetSimpleCollisionHalfHeight();
	MyPawn->SetActorLocationAndRotation(Spot.GetLocation() + FVector(0.f, 0.f, HalfHeight + 2.f), Spot.GetRotation(), false, nullptr, ETeleportType::TeleportPhysics);
	SetControlRotation(Spot.Rotator());
	if (ACharacter* Char = Cast<ACharacter>(MyPawn); Char && !bDuelScaled)
	{
		// Bigger bodies in the ring so the fight reads from the high camera.
		Char->GetMesh()->SetRelativeScale3D(Char->GetMesh()->GetRelativeScale3D() * SnowmanVisuals::DuelBodyScale);
		bDuelScaled = true;
	}

	// A camera off the player's shoulder that frames both sides of the ring.
	const FVector Forward = Spot.GetRotation().GetForwardVector();
	const FVector Right = Spot.GetRotation().GetRightVector();
	// High over the players' side, looking down across the whole circle so every
	// socket, both teams and the cards over the middle are in view.
	const FVector Center = Encounter->GetActorLocation() + FVector(0.f, 0.f, 40.f) + Forward * 120.f;
	const FVector CamPos = Encounter->GetActorLocation() - Forward * 1500.f - Right * 120.f + FVector(0.f, 0.f, 1250.f);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ACameraActor* Cam = GetWorld()->SpawnActor<ACameraActor>(CamPos, (Center - CamPos).Rotation(), Params))
	{
		DuelCamera = Cam;
		CameraBase = CamPos;
		CameraFocus = Center;
		ShakeAmount = 0.f;
		PushAmount = PushTarget = 0.f;
		SetViewTargetWithBlend(Cam, 0.8f, VTBlend_Cubic);
	}
}

USkeletalMeshComponent* ASnowmanPlayerController::FigureFor(int32 CombatantIndex) const
{
	if (!Session.IsValid() || CombatantIndex < 0)
	{
		return nullptr;
	}
	if (CombatantIndex == Session->GetPlayerIndex())
	{
		const ACharacter* Char = Cast<ACharacter>(GetPawn());
		return Char ? Char->GetMesh() : nullptr;
	}
	const AEncounterActor* Encounter = ActiveEncounter.Get();
	// Enemies are added to the duel right after the player, in figure order.
	return Encounter ? Encounter->GetFigure(CombatantIndex - Session->GetPlayerIndex() - 1) : nullptr;
}

FVector ASnowmanPlayerController::ChestOf(int32 CombatantIndex) const
{
	if (const USkeletalMeshComponent* Mesh = FigureFor(CombatantIndex))
	{
		return Mesh->GetComponentLocation() + FVector(0.f, 0.f, 110.f * Mesh->GetComponentScale().Z);
	}
	UE_LOG(LogSnowman, Warning, TEXT("No body for combatant %d"), CombatantIndex);
	return GetPawn() ? GetPawn()->GetActorLocation() : FVector::ZeroVector;
}

void ASnowmanPlayerController::OnDuelEvent(const SnowmanDuel::DuelEvent& E)
{
	using namespace SnowmanDuel;
	using namespace SnowmanVisuals;

	const CardDef* Card = E.CardId.empty() ? nullptr : CardLibrary::Get().Find(E.CardId);
	// Burn and aura ticks carry their card's id too, so they get its color.
	const FLinearColor Color = ElementColor(Card ? Card->Elem : Element::Neutral);
	UWorld* World = GetWorld();

	switch (E.Kind)
	{
	case EventKind::CardPlayed:
	{
		// Caster side: the weapon's cast animation, a burst at the weapon, then
		// the spell plays out on the field.
		const bool bBig = Card && (Card->Rank >= 5 || Card->Legendary);
		SnowmanVisuals::EWeaponType CastType = SnowmanVisuals::EWeaponType::Wand;
		if (Session.IsValid() && E.Source == Session->GetPlayerIndex())
		{
			if (const ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(GetPawn()))
			{
				if (const SnowmanWeapons::FWeaponDef* Def = SnowmanWeapons::Find(Char->GetWeaponId()))
				{
					CastType = Def->Type;
				}
			}
		}
		PlayCast(FigureFor(E.Source), WeaponFor(E.Source), bBig, CastType);
		// A slow push-in while the spell plays (further for big spells).
		if (Card)
		{
			PushTarget = bBig ? 0.12f : 0.06f;
			PushUntil = World->GetTimeSeconds() + SpellFx::LeadTime(*Card, 1.f) + 0.3f;
			bLegendarySlowmoArmed = Card->Legendary;
		}
		Burst(World, CastPointOf(E.Source), Color, false);
		if (Card && Session.IsValid())
		{
			const Duel& D = Session->GetDuel();
			TArray<SpellFx::FTarget> Targets;
			auto AddTarget = [&](int32 i) { Targets.Add({ FeetOf(i), ChestOf(i) }); };
			TargetRule Rule = Card->Effects.empty() ? TargetRule::Self : Card->Effects.front().Target;
			if (Rule == TargetRule::AllEnemies || Rule == TargetRule::AllAllies)
			{
				const int32 Count = (int32)D.GetCombatants().size();
				for (int32 i = 0; i < Count; ++i)
				{
					const bool bEnemy = D.Get(E.Source).Side != D.Get(i).Side;
					if (D.Get(i).Alive() && bEnemy == (Rule == TargetRule::AllEnemies))
					{
						AddTarget(i);
					}
				}
			}
			else if (Rule == TargetRule::Self)
			{
				AddTarget(E.Source);
			}
			else
			{
				AddTarget(E.Target >= 0 ? E.Target : E.Source);
			}
			SpellFx::Play(World, *Card, WeaponFor(E.Source), Color, CastPointOf(E.Source), FeetOf(E.Source), Targets);
		}
		break;
	}
	case EventKind::Damage:
		// Target side: the impact, a hit reaction and the number.
		if (Session.IsValid() && Session->GetDuel().Get(E.Target).Alive())
		{
			PlayOneShot(FigureFor(E.Target), EAnim::HitReact);
		}
		Burst(World, ChestOf(E.Target), Color, true, FString::Printf(TEXT("-%d"), E.Value));
		SyncAura(E.Target);
		if (Card && Card->Legendary && bLegendarySlowmoArmed)
		{
			LegendaryImpact();
		}
		break;
	case EventKind::Heal:
		Burst(World, ChestOf(E.Target), ElementColor(Element::Nature), false, FString::Printf(TEXT("+%d"), E.Value));
		SyncAura(E.Target);
		break;
	case EventKind::Status:
		if (E.Target >= 0)
		{
			SyncAura(E.Target);
		}
		break;
	case EventKind::Death:
		PlayOneShot(FigureFor(E.Target), EAnim::Death, true);
		break;
	default:
		break;
	}
}

FVector ASnowmanPlayerController::FeetOf(int32 CombatantIndex) const
{
	if (const USkeletalMeshComponent* Mesh = FigureFor(CombatantIndex))
	{
		// Mannequin origins sit at the feet (fairies hover a little above).
		return Mesh->GetComponentLocation();
	}
	return ChestOf(CombatantIndex) - FVector(0.f, 0.f, 100.f);
}

FVector ASnowmanPlayerController::CastPointOf(int32 CombatantIndex) const
{
	if (const USkeletalMeshComponent* Mesh = FigureFor(CombatantIndex))
	{
		TArray<USceneComponent*> ChildComps;
		Mesh->GetChildrenComponents(true, ChildComps);
		for (const USceneComponent* Child : ChildComps)
		{
			if (Child && Child->ComponentHasTag(TEXT("SnowmanWeaponTip")))
			{
				return Child->GetComponentLocation();
			}
		}
	}
	return ChestOf(CombatantIndex) + FVector(0.f, 0.f, 30.f);
}

SnowmanVisuals::EWeapon ASnowmanPlayerController::WeaponFor(int32 CombatantIndex) const
{
	if (Session.IsValid() && CombatantIndex == Session->GetPlayerIndex())
	{
		if (const ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(GetPawn()))
		{
			return Char->GetWeapon();
		}
	}
	else if (const AEncounterActor* Encounter = ActiveEncounter.Get(); Encounter && Session.IsValid())
	{
		return Encounter->GetWeapon(CombatantIndex - Session->GetPlayerIndex() - 1);
	}
	return SnowmanVisuals::EWeapon::Common;
}

void ASnowmanPlayerController::UpdateHover()
{
	// Which fighter is under the mouse? Project each body to the screen and
	// test the cursor against a box from their feet to the top of their head.
	int32 Best = INDEX_NONE;
	TSharedPtr<SWidget> ViewportWidget = (GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetGameViewportWidget() : nullptr;
	if (ViewportWidget.IsValid())
	{
		const FGeometry Geo = ViewportWidget->GetTickSpaceGeometry();
		const FVector2D Mouse = Geo.AbsoluteToLocal(FSlateApplication::Get().GetCursorPos()) * Geo.Scale;
		float BestDist = TNumericLimits<float>::Max();
		const int32 Count = (int32)Session->GetDuel().GetCombatants().size();
		for (int32 i = 0; i < Count; ++i)
		{
			const USkeletalMeshComponent* Body = FigureFor(i);
			if (!Body) continue;
			const FVector Feet = Body->GetComponentLocation();
			const FVector Head = Feet + FVector(0.f, 0.f, 185.f * Body->GetComponentScale().Z);
			FVector2D F, H;
			if (!ProjectWorldLocationToScreen(Feet, F) || !ProjectWorldLocationToScreen(Head, H)) continue;
			const float HalfWidth = FMath::Max(40.f, FMath::Abs(F.Y - H.Y) * 0.3f);
			const float CenterX = (F.X + H.X) * 0.5f;
			if (Mouse.Y < H.Y - 20.f || Mouse.Y > F.Y + 10.f || FMath::Abs(Mouse.X - CenterX) > HalfWidth) continue;
			const float Dist = FMath::Abs(Mouse.X - CenterX);
			if (Dist < BestDist) { BestDist = Dist; Best = i; }
		}
	}
	Session->SetHover(Best);
}

void ASnowmanPlayerController::ApplyLoadout()
{
	ASnowmanCharacter* Char = Cast<ASnowmanCharacter>(GetPawn());
	if (!Char)
	{
		return;
	}
	Char->SetWeaponId(Profile->WeaponId);
	for (EGearSlot Slot : { EGearSlot::Hat, EGearSlot::Arms, EGearSlot::Chest, EGearSlot::Legs })
	{
		const FGearItem* Item = FindGear(Profile->Equipped.FindRef(Slot));
		const FLinearColor Accent = (Item && Item->Tier == EGearTier::Relic) ? FLinearColor(1.f, 0.45f, 0.08f) : FLinearColor(0.75f, 0.45f, 1.f);
		SnowmanVisuals::AttachArmor(Char->GetMesh(), (int32)Slot, Item ? (int32)Item->Tier : -1, Accent);
	}
}

void ASnowmanPlayerController::ToggleBackpack()
{
	if (!GEngine || !GEngine->GameViewport)
	{
		return;
	}
	if (Backpack.IsValid())
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(Backpack.ToSharedRef());
		Backpack.Reset();
		ResetIgnoreMoveInput();
		ResetIgnoreLookInput();
		bShowMouseCursor = false;
		SetInputMode(FInputModeGameOnly());
		return;
	}
	TWeakObjectPtr<ASnowmanPlayerController> WeakThis(this);
	Backpack = SNew(SBackpack)
		.Profile(Profile)
		.OnClose_Lambda([WeakThis]() { if (WeakThis.IsValid()) WeakThis->ToggleBackpack(); })
		.OnWandChanged_Lambda([WeakThis]() { if (WeakThis.IsValid()) WeakThis->ApplyLoadout(); });
	GEngine->GameViewport->AddViewportWidgetContent(Backpack.ToSharedRef(), 15);
	SetIgnoreMoveInput(true);
	SetIgnoreLookInput(true);
	bShowMouseCursor = true;
	FInputModeUIOnly Mode;
	Mode.SetWidgetToFocus(Backpack);
	Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
	SetInputMode(Mode);
}

void ASnowmanPlayerController::SpawnAuras()
{
	ClearAuras();
	if (!Session.IsValid())
	{
		return;
	}
	const int32 Count = (int32)Session->GetDuel().GetCombatants().size();
	for (int32 i = 0; i < Count; ++i)
	{
		AStatusAura* Aura = nullptr;
		if (USkeletalMeshComponent* Body = FigureFor(i))
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Aura = GetWorld()->SpawnActor<AStatusAura>(Body->GetComponentLocation(), FRotator::ZeroRotator, Params);
			if (Aura)
			{
				Aura->Follow(Body);
			}
		}
		Auras.Add(Aura);
	}
}

void ASnowmanPlayerController::SyncAura(int32 CombatantIndex)
{
	using namespace SnowmanDuel;
	if (!Session.IsValid() || !Auras.IsValidIndex(CombatantIndex))
	{
		return;
	}
	AStatusAura* Aura = Auras[CombatantIndex].Get();
	if (!Aura)
	{
		return;
	}
	const Combatant& C = Session->GetDuel().Get(CombatantIndex);
	auto Tint = [](Element E, const FLinearColor& Neutral) { return E == Element::Neutral ? Neutral : SnowmanVisuals::ElementColor(E); };
	FStatusLook Look;
	if (C.Alive())
	{
		const FLinearColor Gold(1.f, 0.82f, 0.3f), Violet(0.65f, 0.2f, 1.f), Pale(0.75f, 0.9f, 1.f);
		for (const Modifier& M : C.Buffs) Look.Blades.Add(Tint(M.Filter, Gold));
		for (const Modifier& M : C.Weaknesses) Look.Cracks.Add(Tint(M.Filter, Violet));
		Look.Shields = (int32)C.Shields.size();
		if (!C.Shields.empty()) Look.ShieldColor = Tint(C.Shields.front().Filter, Pale);
		Look.Burns = (int32)C.Burns.size();
		Look.bBlessing = C.PositiveAura.has_value();
		if (Look.bBlessing && C.PositiveAura->Percent > 0 && C.PositiveAura->PerRound <= 0) Look.BlessColor = FLinearColor(1.f, 0.55f, 0.15f); // damage aura
		Look.bHex = C.NegativeAura.has_value();
		Look.bStun = C.Stunned;
		// Nameplate over the head: name, health, then any effects.
		const FString Effects = DescribeStatus(C, false);
		const FString Title = C.Level > 0 ? FString::Printf(TEXT("%s  LVL %d"), UTF8_TO_TCHAR(C.Name.c_str()), C.Level) : FString(UTF8_TO_TCHAR(C.Name.c_str()));
		Look.Tags = FString::Printf(TEXT("%s\n%d / %d"), *Title, Session->GetShownHp(CombatantIndex), C.MaxHp)
			+ (Effects.IsEmpty() ? FString() : FString(TEXT("\n")) + Effects);
	}
	Aura->SetLook(Look);
}

void ASnowmanPlayerController::ClearAuras()
{
	for (const TWeakObjectPtr<AStatusAura>& Aura : Auras)
	{
		if (Aura.IsValid())
		{
			Aura->Destroy();
		}
	}
	Auras.Reset();
}

void ASnowmanPlayerController::SpawnFirstEncounter()
{
	APawn* MyPawn = GetPawn();
	if (!MyPawn)
	{
		return;
	}
	// A small camp with chests, loot and trainers to try the interact key on.
	if (Interactor.IsValid())
	{
		Interactor->SpawnTestCamp();
	}
	// 15 m ahead of the player, facing away so the enemies stand on the far side.
	const FRotator Facing(0.f, MyPawn->GetActorRotation().Yaw, 0.f);
	const FVector Where = MyPawn->GetActorLocation() + Facing.Vector() * 1500.f;
	if (AEncounterActor* Encounter = GetWorld()->SpawnActor<AEncounterActor>(Where, Facing))
	{
		Encounter->Cooldown(2.f);
		TestEncounter = Encounter;
		// Test: -WalkTest walks into these enemies at 6 s, flees 6 s into the
		// duel, steps back out, then walks in again.
		WalkStage = FParse::Param(FCommandLine::Get(), TEXT("WalkTest")) ? 1 : 0;
		if (FParse::Param(FCommandLine::Get(), TEXT("AutoDuel")))
		{
			TWeakObjectPtr<AEncounterActor> Weak(Encounter);
			FTimerHandle Handle;
			GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this, Weak]()
			{
				if (Weak.IsValid() && !IsInDuel())
				{
					StartDuel(Weak.Get());
				}
			}), 1.5f, false);
		}
	}
}

void ASnowmanPlayerController::TickAutoCast()
{
	if (AutoCastIds.Num() == 0 || !Session.IsValid() || !Session->IsPlanning())
	{
		return;
	}
	const SnowmanDuel::Duel& D = Session->GetDuel();
	if (Session->IsTargeting())
	{
		for (int32 i = 0; i < (int32)D.GetCombatants().size(); ++i)
		{
			if (i != Session->GetPlayerIndex() && Session->IsValidTarget(i))
			{
				Session->ClickCombatant(i);
				return;
			}
		}
		if (Session->IsValidTarget(Session->GetPlayerIndex()))
		{
			Session->ClickCombatant(Session->GetPlayerIndex());
		}
		return;
	}
	// Leave a moment of each plan phase on screen, then act once per round.
	if (D.GetRound() == AutoCastRound || Session->GetTimeLeft() > SnowmanDuel::TurnSeconds - 1.5f)
	{
		return;
	}
	AutoCastRound = D.GetRound();
	const int32 Me = Session->GetPlayerIndex();
	const SnowmanDuel::Combatant& C = D.Get(Me);
	// The next listed card that's in hand: play it once its Focus is there
	// (wait for Focus rather than skip it); cards not in hand are skipped.
	for (int32 k = 0; k < AutoCastIds.Num(); ++k)
	{
		const int32 Idx = (AutoCastNext + k) % AutoCastIds.Num();
		const std::string Want = TCHAR_TO_UTF8(*AutoCastIds[Idx]);
		const int32 h = (int32)(std::find(C.Hand.begin(), C.Hand.end(), Want) - C.Hand.begin());
		if (h >= (int32)C.Hand.size())
		{
			continue;
		}
		const SnowmanDuel::CardDef* Card = SnowmanDuel::CardLibrary::Get().Find(Want);
		if (Card && D.CostFor(Me, *Card) <= C.Focus)
		{
			UE_LOG(LogTemp, Warning, TEXT("AutoCast: round %d plays %s at %.1f s"), D.GetRound(), *AutoCastIds[Idx], GetWorld()->GetTimeSeconds());
			AutoCastNext = Idx + 1;
			Session->ClickCard(h);
			return;
		}
		break;
	}
	UE_LOG(LogTemp, Warning, TEXT("AutoCast: round %d passes (focus %d) at %.1f s"), D.GetRound(), C.Focus, GetWorld()->GetTimeSeconds());
	Session->Pass();
}

void ASnowmanPlayerController::TickWalkTest()
{
	if (WalkStage == 0 || !TestEncounter.IsValid() || !GetPawn())
	{
		return;
	}
	const float Now = GetWorld()->GetTimeSeconds();
	APawn* Me = GetPawn();
	const FVector To = (TestEncounter->GetActorLocation() - Me->GetActorLocation()).GetSafeNormal2D();
	auto Next = [this, Now](int32 Stage, const TCHAR* What)
	{
		WalkStage = Stage;
		WalkSince = Now;
		UE_LOG(LogTemp, Warning, TEXT("WalkTest: %s at %.1f s"), What, Now);
	};
	switch (WalkStage)
	{
	case 1: if (Now > 6.f) Next(2, TEXT("walking in")); break;
	case 2:
		if (IsInDuel()) { Next(3, TEXT("duel started")); break; }
		Me->AddMovementInput(To, 1.f);
		if (FMath::Fmod(Now, 2.f) < GetWorld()->GetDeltaSeconds())
		{
			UE_LOG(LogTemp, Warning, TEXT("WalkTest: %.0f cm from the encounter (tick %d) at %.1f s"),
				FVector::Dist(Me->GetActorLocation(), TestEncounter->GetActorLocation()), TestEncounter->IsActorTickEnabled() ? 1 : 0, Now);
		}
		break;
	case 3: if (Now - WalkSince > 6.f) { Next(4, TEXT("fleeing")); FleeDuel(); } break;
	case 4:
		if (IsInDuel()) break;
		Me->AddMovementInput(-To, 1.f);
		if (Now - WalkSince > 3.5f) Next(5, TEXT("walking back in"));
		break;
	case 5:
		if (IsInDuel()) { Next(6, TEXT("duel started again")); break; }
		Me->AddMovementInput(To, 1.f);
		if (Now - WalkSince > 12.f) Next(6, TEXT("no second duel after 12 s"));
		break;
	default: break;
	}
}

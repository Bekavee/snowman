#include "SnowmanWorldGameMode.h"

#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "SnowmanFloatingIsland.h"
#include "SnowmanUnderworld.h"
#include "SnowmanScatter.h"
#include "SnowmanCity.h"
#include "SnowmanElfVillage.h"
#include "SnowmanLamps.h"
#include "SnowmanZoneLife.h"
#include "SnowmanWildlife.h"
#include "SnowmanTemple.h"
#include "SnowmanFaeGlade.h"
#include "TimerManager.h"
#include "FairyCage.h"
#include "SnowmanFlora.h"
#include "SnowmanRuins.h"
#include "CaveLayout.h"
#include "EncounterActor.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "WorldMaterials.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Engine/HitResult.h"
#include "CollisionQueryParams.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "Components/SkyLightComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "SnowmanPlayerController.h"

ASnowmanWorldGameMode::ASnowmanWorldGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
}

void ASnowmanWorldGameMode::StartPlay()
{
	ClearTemplateFloor();
	Terrain = GetWorld()->SpawnActor<ASnowmanTerrain>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (Terrain)
	{
		Terrain->Build();
	}
	// A floating island about 1.1 km up, in view of the start meadow.
	if (Terrain && Terrain->GetGenerator())
	{
		if (ASnowmanFloatingIsland* Island = GetWorld()->SpawnActor<ASnowmanFloatingIsland>(FVector(terrain::ZoneLayout::IslandX * 100.0, terrain::ZoneLayout::IslandY * 100.0, terrain::ZoneLayout::IslandZ * 100.0), FRotator::ZeroRotator))
		{
			Island->Build(*Terrain->GetGenerator(), Terrain->GetGroundMaterial());
		}
	}
	// Broken ruins and hidden chests (before the plants, which keep clear of them).
	if (Terrain && Terrain->GetGenerator())
	{
		if (ASnowmanRuins* Ruins = GetWorld()->SpawnActor<ASnowmanRuins>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Ruins->Build(*Terrain);
		}
	}
	// Trees, rocks and undergrowth (if the free models have been imported).
	if (Terrain)
	{
		if (ASnowmanScatter* Scatter = GetWorld()->SpawnActor<ASnowmanScatter>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Scatter->Build(*Terrain);
		}
	}
	// The cave and the underground world.
	if (Terrain && Terrain->GetCave())
	{
		if (ASnowmanUnderworld* Under = GetWorld()->SpawnActor<ASnowmanUnderworld>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Under->Build(*Terrain->GetGenerator(), *Terrain->GetCave());
		}
	}
	// The city hub.
	ASnowmanCity* City = Terrain ? GetWorld()->SpawnActor<ASnowmanCity>(FVector::ZeroVector, FRotator::ZeroRotator) : nullptr;
	if (City)
	{
		City->Build(*Terrain);
	}
	TuneSkyAndFog();
	ASnowmanWeather* Weather = GetWorld()->SpawnActor<ASnowmanWeather>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (Weather)
	{
		Weather->Init(Terrain);
	}
	if (City)
	{
		City->SetWeather(Weather);
	}
	// The elf village in Sunmeadow.
	if (Terrain)
	{
		if (ASnowmanElfVillage* Elves = GetWorld()->SpawnActor<ASnowmanElfVillage>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Elves->Build(*Terrain, Weather);
		}
	}
	// Lanterns, campfires and street lamps for the nights.
	if (Terrain)
	{
		if (ASnowmanLamps* Lamps = GetWorld()->SpawnActor<ASnowmanLamps>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Lamps->Build(*Terrain, City, Weather);
		}
	}
	// The desert temple, its hall boss and the secret lair below it.
	if (Terrain)
	{
		if (ASnowmanTemple* Temple = GetWorld()->SpawnActor<ASnowmanTemple>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Temple->Build(*Terrain);
		}
	}
	// Trees, bushes, grass, and dead trees in the Haunted Forest.
	if (Terrain)
	{
		if (ASnowmanFlora* Flora = GetWorld()->SpawnActor<ASnowmanFlora>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Flora->Build(*Terrain);
		}
	}
	// The Fairy Glade with its caged fairies.
	if (Terrain)
	{
		if (ASnowmanFaeGlade* Glade = GetWorld()->SpawnActor<ASnowmanFaeGlade>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Glade->Build(*Terrain);
		}
	}
	// Themed encounters in each zone and the drake on Wyvern Peak.
	if (Terrain)
	{
		if (ASnowmanZoneLife* Life = GetWorld()->SpawnActor<ASnowmanZoneLife>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Life->Build(*Terrain);
		}
	}
	// Drakes in the sky and creatures roaming every zone (-Wildlife=0 turns it off).
	if (Terrain)
	{
		if (ASnowmanWildlife* Wild = GetWorld()->SpawnActor<ASnowmanWildlife>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Wild->Build(*Terrain);
		}
	}
	Super::StartPlay();
	PlacePlayers();
	SetupNavigation();
}

void ASnowmanWorldGameMode::SetupNavigation()
{
	Places.Reset();
	if (Terrain && Terrain->GetCave())
	{
		const terrain::CaveLayout& Cave = *Terrain->GetCave();
		const terrain::V3 E = Cave.Entrance();
		const FVector Mouth = FVector(E.X, E.Y, E.Z + 8.0) * 100.0;
		Places.Add({ TEXT("Cave"), Mouth, FLinearColor(1.f, 0.55f, 0.15f), false });
		// Underground: the portal back up, and the castle across the cavern.
		Places.Add({ TEXT("Way out"), FVector(Cave.ReturnX(), Cave.ArrivalY(), Cave.CavernFloor(Cave.ReturnX(), Cave.ArrivalY()) + 8.0) * 100.0, FLinearColor(0.6f, 0.9f, 1.f), true });
		Places.Add({ TEXT("Hell Castle"), FVector(Cave.CastleX(), Cave.CastleY(), Cave.CavernFloor(Cave.CastleX(), Cave.CastleY()) + 60.0) * 100.0, FLinearColor(1.f, 0.3f, 0.15f), true });

		// A tall beam of light over the cave mouth, visible from across the map.
		if (UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
		{
			AActor* Beacon = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform(Mouth));
			CaveBeacon = Beacon;
			UStaticMeshComponent* Beam = NewObject<UStaticMeshComponent>(Beacon);
			Beacon->SetRootComponent(Beam);
			Beam->SetStaticMesh(Cylinder);
			Beam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Beam->SetCastShadow(false);
			Beam->RegisterComponent();
			// The engine cylinder is 1 m wide and 1 m tall, centered: 6 m wide, 1.5 km tall.
			Beam->SetWorldLocationAndRotation(Mouth + FVector(0.f, 0.f, 75000.f), FRotator::ZeroRotator);
			Beam->SetWorldScale3D(FVector(6.f, 6.f, 1500.f));
			if (UMaterialInterface* BeamMat = snowman_world::BeamMaterial())
			{
				UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BeamMat, Beacon);
				MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.2f, 0.45f, 0.08f));
				Beam->SetMaterial(0, MID);
			}
		}
	}
	Places.Add({ TEXT("Floating Island"), FVector(terrain::ZoneLayout::IslandX * 100.0, terrain::ZoneLayout::IslandY * 100.0, terrain::ZoneLayout::IslandZ * 100.0 + 2000.0), FLinearColor(0.55f, 0.8f, 1.f), false });
	if (Terrain && Terrain->GetGenerator())
	{
		using ZL = terrain::ZoneLayout;
		auto At = [this](double XM, double YM, double UpM) { return FVector(XM * 100.0, YM * 100.0, Terrain->GroundZ(XM * 100.0, YM * 100.0) + UpM * 100.0); };
		Places.Add({ TEXT("City"), At(ZL::CityX, ZL::CityY, 20.0), FLinearColor(1.f, 0.85f, 0.45f), false });
		Places.Add({ TEXT("Wyvern Peak"), At(ZL::PeakX, ZL::PeakY, 10.0), FLinearColor(1.f, 0.4f, 0.3f), false });
		Places.Add({ TEXT("Haunted Forest"), At(ZL::HauntedX, ZL::HauntedY, 10.0), FLinearColor(0.6f, 1.f, 0.75f), false });
		{
			using TL = terrain::TempleLayout;
			Places.Add({ TEXT("Desert Temple"), At(TL::X, TL::Y, TL::Ground + 30.0), FLinearColor(1.f, 0.78f, 0.45f), false });
		}
		Places.Add({ TEXT("Fairy Glade"), At(ZL::FaeX, ZL::FaeY, 10.0), FLinearColor(0.85f, 0.6f, 1.f), false });
		Places.Add({ TEXT("Sunmeadow"), At(ZL::BrightX, ZL::BrightY, 10.0), FLinearColor(1.f, 0.95f, 0.5f), false });
		Places.Add({ TEXT("Elf Village"), At(ZL::ElfX, ZL::ElfY, 10.0), FLinearColor(0.55f, 1.f, 0.9f), false });
	}
	Places.Add({ TEXT("Start camp"), FVector(0.f, 0.f, 200.f), FLinearColor(0.95f, 0.95f, 0.85f), false });

	Nav = MakeShared<FNavState>();
	if (GEngine && GEngine->GameViewport)
	{
		NavWidget = SNew(SWorldNav).State(Nav);
		GEngine->GameViewport->AddViewportWidgetContent(NavWidget.ToSharedRef(), 5);
	}
}

void ASnowmanWorldGameMode::EndPlay(const EEndPlayReason::Type Reason)
{
	if (NavWidget.IsValid() && GEngine && GEngine->GameViewport)
	{
		GEngine->GameViewport->RemoveViewportWidgetContent(NavWidget.ToSharedRef());
	}
	NavWidget.Reset();
	Super::EndPlay(Reason);
}

void ASnowmanWorldGameMode::UpdateNavigation(APlayerController* PC, bool bHide)
{
	if (!Nav.IsValid())
	{
		return;
	}
	Nav->bVisible = !bHide && PC && PC->PlayerCameraManager;
	Nav->Markers.Reset();
	if (!Nav->bVisible)
	{
		return;
	}
	const FVector Cam = PC->PlayerCameraManager->GetCameraLocation();
	const float CamYaw = PC->PlayerCameraManager->GetCameraRotation().Yaw;
	Nav->HeadingDeg = FMath::UnwindDegrees(CamYaw);
	if (Nav->HeadingDeg < 0.f)
	{
		Nav->HeadingDeg += 360.f;
	}
	int32 SX = 0, SY = 0;
	PC->GetViewportSize(SX, SY);
	Nav->ViewportSize = FVector2D(SX, SY);
	const bool bUnder = Terrain && Cam.Z < Terrain->GroundZ(Cam.X, Cam.Y) - 500.f;
	for (const FPlace& Place : Places)
	{
		if (Place.bUnderground != bUnder)
		{
			continue;
		}
		const FVector To = Place.Where - Cam;
		FNavMarker M;
		M.Label = Place.Label;
		M.Color = Place.Color;
		M.Meters = static_cast<float>(To.Size2D() / 100.0);
		if (M.Meters < 12.f)
		{
			continue; // you're there
		}
		M.RelYaw = FMath::UnwindDegrees(static_cast<float>(To.Rotation().Yaw) - CamYaw);
		FVector2D Screen;
		if (PC->ProjectWorldLocationToScreen(Place.Where, Screen, false) && Screen.X >= 0.0 && Screen.Y >= 0.0 && Screen.X <= SX && Screen.Y <= SY)
		{
			M.bOnScreen = true;
			M.Screen = Screen;
		}
		Nav->Markers.Add(M);
	}
}

void ASnowmanWorldGameMode::ClearTemplateFloor()
{
	// The template map's floor is the only static mesh actor in it.
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		It->Destroy();
	}
}

void ASnowmanWorldGameMode::TuneSkyAndFog()
{
	// Darker, moodier look: a low amber sun near dusk, long shadows, and cool
	// blue-grey mist that pools in the valleys while the peaks stay clear.
	for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
	{
		It->SetActorRotation(FRotator(-11.f, -135.f, 0.f));
		if (UDirectionalLightComponent* Sun = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			Sun->SetLightColor(FLinearColor(1.f, 0.66f, 0.42f));
			Sun->SetIntensity(4.5f);
		}
		break;
	}
	for (TActorIterator<ASkyLight> It(GetWorld()); It; ++It)
	{
		if (USkyLightComponent* Sky = It->GetLightComponent())
		{
			Sky->SetIntensity(0.55f);
			Sky->SetLightColor(FLinearColor(0.7f, 0.78f, 1.f));
		}
		break;
	}
	for (TActorIterator<AExponentialHeightFog> It(GetWorld()); It; ++It)
	{
		UExponentialHeightFogComponent* Fog = It->GetComponent();
		Fog->SetFogDensity(0.02f);
		Fog->SetFogHeightFalloff(0.07f); // thick near the valley floor, thin by the peaks (halves every ~150 m)
		Fog->SetFogInscatteringColor(FLinearColor(0.10f, 0.13f, 0.19f));
		Fog->SetStartDistance(30000.f); // clear up close, haze only far out
		Fog->SetFogMaxOpacity(0.85f);
		break;
	}
}

void ASnowmanWorldGameMode::PlacePlayers()
{
	if (!Terrain)
	{
		return;
	}
	// -Start=Cave (outside the cave mouth), Underworld (at the portal arrival), Castle (by its gate), Temple, Lair or Island.
	FString Start;
	FParse::Value(FCommandLine::Get(), TEXT("Start="), Start);
	bool bPlacedAny = false;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr)
		{
			FVector At = Pawn->GetActorLocation();
			At.Z = Terrain->GroundZ(At.X, At.Y) + 120.f;
			const terrain::CaveLayout* Cave = Terrain->GetCave();
			if (Cave && Start.Equals(TEXT("Cave"), ESearchCase::IgnoreCase))
			{
				const terrain::V3 E = Cave->Entrance();
				const float X = (E.X - Cave->DirX() * 40.0) * 100.0, Y = (E.Y - Cave->DirY() * 40.0) * 100.0;
				At = FVector(X, Y, Terrain->GroundZ(X, Y) + 150.f);
				It->Get()->SetControlRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(Cave->DirY(), Cave->DirX())), 0.f));
			}
			else if (Cave && (Start.Equals(TEXT("Underworld"), ESearchCase::IgnoreCase) || Start.Equals(TEXT("Castle"), ESearchCase::IgnoreCase)))
			{
				// -Start=Underworld: where the cave portal drops you, facing the castle.
				// -Start=Castle: on the causeway just outside the castle gate.
				const bool bCastle = Start.Equals(TEXT("Castle"), ESearchCase::IgnoreCase);
				const double X = bCastle ? Cave->CastleX() - terrain::CaveLayout::MoatOuter - 80.0 : Cave->ArrivalX() + 25.0;
				const double Y = Cave->ArrivalY() + (bCastle ? Cave->CausewayBend(X) : 0.0);
				At = FVector(X, Y, Cave->CavernFloor(X, Y) + 2.0) * 100.0;
				It->Get()->SetControlRotation(FRotator(0.f, 0.f, 0.f));
			}
			else if (Start.Equals(TEXT("Temple"), ESearchCase::IgnoreCase) || Start.Equals(TEXT("Lair"), ESearchCase::IgnoreCase))
			{
				// -Start=Temple: at the foot of the front stairs. -Start=Lair: inside the lair door.
				using TL = terrain::TempleLayout;
				const bool bLair = Start.Equals(TEXT("Lair"), ESearchCase::IgnoreCase);
				const double LX = bLair ? TL::RampEndX() - TL::LairWall - 4.0 : TL::BaseHalf + 20.0;
				const double LZ = bLair ? TL::LairFloor + 1.5 : 1.5;
				double WX, WY;
				TL::ToWorld(LX, 0.0, WX, WY);
				At = FVector(WX * 100.0, WY * 100.0, (bLair ? (TL::Ground + LZ) * 100.0 : Terrain->GroundZ(WX * 100.0, WY * 100.0) + 150.0));
				It->Get()->SetControlRotation(FRotator(0.f, FMath::RadiansToDegrees(TL::Yaw()) + 180.f, 0.f));
			}
			else if (Start.Equals(TEXT("Glade"), ESearchCase::IgnoreCase))
			{
				// -Start=Glade: 4 m from the first fairy cage, facing it. With
				// -FreeCageAt=N the player frees it (as if pressing E) after N s.
				for (TActorIterator<AFairyCage> Cage(GetWorld()); Cage; ++Cage)
				{
					const FVector C = Cage->GetActorLocation();
					At = C + FVector(-400.f, 0.f, 150.f);
					At.Z = Terrain->GroundZ(At.X, At.Y) + 150.f;
					It->Get()->SetControlRotation(FRotator(-10.f, 0.f, 0.f));
					float FreeAt = 0.f;
					if (FParse::Value(FCommandLine::Get(), TEXT("FreeCageAt="), FreeAt) && FreeAt > 0.f)
					{
						TWeakObjectPtr<AFairyCage> WeakCage(*Cage);
						TWeakObjectPtr<APlayerController> WeakPC(It->Get());
						FTimerHandle Handle;
						GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [WeakCage, WeakPC]()
						{
							if (WeakCage.IsValid())
							{
								UE_LOG(LogTemp, Warning, TEXT("FreeCageAt: freeing %s"), *WeakCage->GetName());
								WeakCage->Interact(Cast<ASnowmanPlayerController>(WeakPC.Get()));
							}
						}), FreeAt, false);
					}
					break;
				}
			}
			else if (Start.Equals(TEXT("City"), ESearchCase::IgnoreCase) || Start.Equals(TEXT("Elves"), ESearchCase::IgnoreCase))
			{
				// -Start=City: on the main avenue just inside the main gate. -Start=Elves: outside the elf village gate. Facing in.
				using ZL = terrain::ZoneLayout;
				const bool bCity = Start.Equals(TEXT("City"), ESearchCase::IgnoreCase);
				const double CX = bCity ? ZL::CityX : ZL::ElfX, CY = bCity ? ZL::CityY : ZL::ElfY;
				const double Len = FMath::Max(FMath::Sqrt(CX * CX + CY * CY), 1.0);
				// Walk in from the start distance until nothing stands over the spot (no roof, wall or tower).
				for (double Out = bCity ? 480.0 : ZL::ElfR + 25.0; Out > 0.0; Out -= 10.0)
				{
					const double X = (CX - CX / Len * Out) * 100.0, Y = (CY - CY / Len * Out) * 100.0;
					const float GZ = Terrain->GroundZ(X, Y);
					At = FVector(X, Y, GZ + 150.0);
					FHitResult Hit;
					FCollisionQueryParams Q(TEXT("StartSpot"), false, Pawn);
					const bool bBlocked = GetWorld()->LineTraceSingleByChannel(Hit, FVector(X, Y, GZ + 6000.0), FVector(X, Y, GZ - 100.0), ECC_Visibility, Q)
						&& Hit.ImpactPoint.Z > GZ + 300.0;
					if (!bBlocked)
					{
						break;
					}
				}
				It->Get()->SetControlRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(CY, CX)), 0.f));
			}
			else if (Start.Equals(TEXT("Haunted"), ESearchCase::IgnoreCase) || Start.Equals(TEXT("Desert"), ESearchCase::IgnoreCase) || Start.Equals(TEXT("Peak"), ESearchCase::IgnoreCase))
			{
				// Test starts in the middle of a zone, facing north.
				using ZL = terrain::ZoneLayout;
				const bool bH = Start.Equals(TEXT("Haunted"), ESearchCase::IgnoreCase), bD = Start.Equals(TEXT("Desert"), ESearchCase::IgnoreCase);
				const double X = (bH ? ZL::HauntedX : bD ? ZL::DesertX : ZL::PeakX) * 100.0;
				const double Y = (bH ? ZL::HauntedY : bD ? ZL::DesertY : ZL::PeakY) * 100.0;
				At = FVector(X, Y, Terrain->GroundZ(X, Y) + 150.0);
			}
			else if (Start.Equals(TEXT("Island"), ESearchCase::IgnoreCase))
			{
				// On the island top (its surface is 0 to 30 m above the island origin).
				At = AEncounterActor::GroundAt(GetWorld(), FVector(terrain::ZoneLayout::IslandX * 100.0, terrain::ZoneLayout::IslandY * 100.0, terrain::ZoneLayout::IslandZ * 100.0 + 2400.0), Pawn) + FVector(0.f, 0.f, 150.f);
			}
			Pawn->SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics);
			// Test camera: -LookYaw=deg (0 = east, 90 = north... engine yaw) and -LookPitch=deg (up is positive).
			float LookYaw = 0.f, LookPitch = 0.f;
			const bool bYaw = FParse::Value(FCommandLine::Get(), TEXT("LookYaw="), LookYaw);
			const bool bPitch = FParse::Value(FCommandLine::Get(), TEXT("LookPitch="), LookPitch);
			if (bYaw || bPitch)
			{
				FRotator R = It->Get()->GetControlRotation();
				if (bYaw) R.Yaw = LookYaw;
				if (bPitch) R.Pitch = LookPitch;
				It->Get()->SetControlRotation(R);
			}
			UE_LOG(LogSnowmanWorld, Log, TEXT("Placed player at %s (Start=%s)"), *At.ToString(), *Start);
			bPlacedAny = true;
		}
	}
	// Only count it once a pawn really was placed: the pawn can spawn after
	// StartPlay, and Tick retries until then (otherwise -Start= was ignored).
	if (bPlacedAny)
	{
		PlacedTime = GetWorld()->GetTimeSeconds();
	}
}

void ASnowmanWorldGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	ACharacter* Hero = PC ? Cast<ACharacter>(PC->GetPawn()) : nullptr;
	if (!Hero || !Terrain)
	{
		return;
	}
	UCharacterMovementComponent* Move = Hero->GetCharacterMovement();

	// The pawn can appear after StartPlay; make sure it starts on the ground once.
	if (PlacedTime < 0.f)
	{
		PlacePlayers();
	}

	// World keys and markers are off while a menu has the mouse or a duel is running.
	const ASnowmanPlayerController* SPC = Cast<ASnowmanPlayerController>(PC);
	const bool bBusy = PC->bShowMouseCursor || (SPC && SPC->IsInDuel());
	UpdateNavigation(PC, bBusy);
	// The cave beam is for finding the cave from afar; up close (or in a duel)
	// it's just a white wall in your face.
	if (AActor* Beacon = CaveBeacon.Get())
	{
		const float Near = FVector::Dist2D(Hero->GetActorLocation(), Beacon->GetActorLocation());
		Beacon->SetActorHiddenInGame(bBusy || Near < 25000.f);
	}
	if (bBusy)
	{
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		bFlying = !bFlying;
		Move->SetMovementMode(bFlying ? MOVE_Flying : MOVE_Falling);
		FParse::Value(FCommandLine::Get(), TEXT("FlyScale="), FlyScale);
		FlyScale = FMath::Clamp(FlyScale, 1.f, 200.f);
		Move->BrakingDecelerationFlying = 4000.f * FlyScale;
		if (!bFlying) { Move->MaxAcceleration = 2048.f; Move->Velocity = FVector::ZeroVector; }
	}
	if (bFlying)
	{
		const bool bFast = PC->IsInputKeyDown(EKeys::LeftShift);
		// 3x fly speed (120 m/s, Shift 360 m/s). The whole world is
		// built at start (no streaming), so the only risks are flying through
		// the ground between frames (the sweep handles that) and off the edge.
		Move->MaxFlySpeed = (bFast ? 12000.f : 4000.f) * FlyScale;
		Move->MaxAcceleration = (bFast ? 20000.f : 8000.f) * FlyScale;
		FVector P = Hero->GetActorLocation();
		const float Half = Terrain->GetGenerator() ? float(Terrain->GetGenerator()->GetParams().SizeMeters * 50.0) - 2000.f : 400000.f;
		bool bMoved = false;
		// Surface only: the underworld cavern (1.4 km down) has its own walls.
		if (P.Z > -50000.f && (FMath::Abs(P.X) > Half || FMath::Abs(P.Y) > Half))
		{
			P.X = FMath::Clamp(P.X, -Half, Half);
			P.Y = FMath::Clamp(P.Y, -Half, Half);
			bMoved = true;
		}
		// No ground pop here: under the surface is often legit (the cave and the
		// underworld), and at 3x speed the movement sweep already stops you on
		// hills. (A pop here sent F in the cave up to the overworld.)
		if (bMoved)
		{
			Hero->SetActorLocation(P, false, nullptr, ETeleportType::TeleportPhysics);
		}
		float Up = 0.f;
		Up += PC->IsInputKeyDown(EKeys::SpaceBar) ? 1.f : 0.f;
		Up -= PC->IsInputKeyDown(EKeys::LeftControl) ? 1.f : 0.f;
		if (Up != 0.f)
		{
			Hero->AddMovementInput(FVector::UpVector, Up);
		}
	}
}

#include "SnowmanWorldGameMode.h"

#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "SnowmanFloatingIsland.h"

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
		if (ASnowmanFloatingIsland* Island = GetWorld()->SpawnActor<ASnowmanFloatingIsland>(FVector(260000.f, -190000.f, 110000.f), FRotator::ZeroRotator))
		{
			Island->Build(*Terrain->GetGenerator(), Terrain->GetGroundMaterial());
		}
	}
	TuneSkyAndFog();
	if (ASnowmanWeather* Weather = GetWorld()->SpawnActor<ASnowmanWeather>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		Weather->Init(Terrain);
	}
	Super::StartPlay();
	PlacePlayers();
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
		Fog->SetStartDistance(4000.f);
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
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr)
		{
			const FVector At = Pawn->GetActorLocation();
			Pawn->SetActorLocation(FVector(At.X, At.Y, Terrain->GroundZ(At.X, At.Y) + 120.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
	}
	PlacedTime = GetWorld()->GetTimeSeconds();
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
	if (PlacedTime < 0.f || (GetWorld()->GetTimeSeconds() - PlacedTime < 1.f && Hero->GetActorLocation().Z < Terrain->GroundZ(Hero->GetActorLocation().X, Hero->GetActorLocation().Y) - 50.f))
	{
		PlacePlayers();
	}

	// Fly mode is off while a menu or duel has the mouse.
	if (PC->bShowMouseCursor)
	{
		return;
	}
	if (PC->WasInputKeyJustPressed(EKeys::F))
	{
		bFlying = !bFlying;
		Move->SetMovementMode(bFlying ? MOVE_Flying : MOVE_Falling);
		Move->BrakingDecelerationFlying = 4000.f;
	}
	if (bFlying)
	{
		const bool bFast = PC->IsInputKeyDown(EKeys::LeftShift);
		Move->MaxFlySpeed = bFast ? 12000.f : 4000.f;
		Move->MaxAcceleration = bFast ? 20000.f : 8000.f;
		float Up = 0.f;
		Up += PC->IsInputKeyDown(EKeys::SpaceBar) ? 1.f : 0.f;
		Up -= PC->IsInputKeyDown(EKeys::LeftControl) ? 1.f : 0.f;
		if (Up != 0.f)
		{
			Hero->AddMovementInput(FVector::UpVector, Up);
		}
	}
}

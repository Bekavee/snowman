#include "SnowmanLamps.h"

#include "SnowmanCity.h"
#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
const FLinearColor WarmLight(1.f, 0.62f, 0.3f);
const FLinearColor GhostLight(0.35f, 1.f, 0.7f);
const FLinearColor FireLight(1.f, 0.5f, 0.18f);
}

ASnowmanLamps::ASnowmanLamps()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanLamps::Build(const ASnowmanTerrain& Terrain, const ASnowmanCity* City, ASnowmanWeather* InWeather)
{
	Weather = InWeather;
	TerrainRef = &Terrain;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sphere = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UStaticMesh* Cone = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	auto Make = [this](UStaticMesh* Mesh, UMaterialInterface* Mat, bool bShadow)
	{
		UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
		C->SetupAttachment(RootComponent);
		C->SetStaticMesh(Mesh);
		if (Mat)
		{
			C->SetMaterial(0, Mat);
		}
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(bShadow);
		C->RegisterComponent();
		return C;
	};
	UMaterialInterface* Building = snowman_world::BuildingMaterial();
	UMaterialInstanceDynamic* WoodMat = Building ? UMaterialInstanceDynamic::Create(Building, this) : nullptr;
	if (WoodMat) { WoodMat->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.16f, 0.11f, 0.07f)); }
	UMaterialInstanceDynamic* StoneMat = Building ? UMaterialInstanceDynamic::Create(Building, this) : nullptr;
	if (StoneMat) { StoneMat->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.25f, 0.24f, 0.23f)); }
	if (UMaterialInterface* Glow = snowman_world::BeamMaterial())
	{
		LanternMat = UMaterialInstanceDynamic::Create(Glow, this);
		GhostMat = UMaterialInstanceDynamic::Create(Glow, this);
		FlameMat = UMaterialInstanceDynamic::Create(Glow, this);
	}
	Posts = Make(Cylinder, WoodMat, true);
	Lanterns = Make(Sphere, LanternMat, false);
	GhostLanterns = Make(Sphere, GhostMat, false);
	Logs = Make(Cylinder, WoodMat, true);
	Stones = Make(Sphere, StoneMat, true);
	Flames = Make(Cone, FlameMat, false);
	(void)Cube;

	const terrain::Generator* Gen = Terrain.GetGenerator();
	auto GroundAt = [&Terrain](double XM, double YM) { return FVector(XM * 100.0, YM * 100.0, Terrain.GroundZ(XM * 100.0, YM * 100.0)); };

	// Start camp: a campfire and a ring of lanterns.
	AddCampfire(GroundAt(14.0, 9.0), 1.3f);
	for (int32 I = 0; I < 6; ++I)
	{
		const double A = I * PI / 3.0 + 0.3;
		AddLantern(GroundAt(FMath::Cos(A) * 38.0, FMath::Sin(A) * 38.0), false);
	}

	// Lantern roads from the start camp to each place.
	TArray<FVector2D> Destinations = {
		FVector2D(terrain::ZoneLayout::CityX, terrain::ZoneLayout::CityY),
		FVector2D(terrain::ZoneLayout::BrightX, terrain::ZoneLayout::BrightY),
		FVector2D(terrain::ZoneLayout::HauntedX, terrain::ZoneLayout::HauntedY),
		FVector2D(terrain::ZoneLayout::PeakX * 0.7, terrain::ZoneLayout::PeakY * 0.7),
		// Up to the foot of the desert temple's front stairs.
		FVector2D(terrain::TempleLayout::X, terrain::TempleLayout::Y) * (1.0 - 75.0 / FVector2D(terrain::TempleLayout::X, terrain::TempleLayout::Y).Size()),
	};
	if (const terrain::CaveLayout* Cave = Terrain.GetCave())
	{
		Destinations.Add(FVector2D(Cave->Entrance().X - Cave->DirX() * 25.0, Cave->Entrance().Y - Cave->DirY() * 25.0));
	}
	for (const FVector2D& To : Destinations)
	{
		const FVector2D Dir = To.GetSafeNormal();
		const FVector2D Side(-Dir.Y, Dir.X);
		const double Len = To.Size() - terrain::ZoneLayout::CityR * (To.Equals(FVector2D(terrain::ZoneLayout::CityX, terrain::ZoneLayout::CityY)) ? 1.0 : 0.0);
		int32 N = 0;
		for (double D = 60.0; D < Len - 20.0; D += 75.0, ++N)
		{
			const FVector2D P = Dir * D + Side * ((N & 1) ? 5.0 : -5.0);
			if (Gen && Gen->Height(P.X, P.Y) < Gen->GetParams().WaterLevel + 1.0)
			{
				continue;
			}
			const bool bGhost = Gen && Gen->Zones(P.X, P.Y).Haunted > 0.5;
			AddLantern(GroundAt(P.X, P.Y), bGhost);
		}
	}

	// Haunted forest camps.
	FRandomStream Rng(31337);
	for (int32 I = 0; I < 7; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), R = Rng.FRandRange(150.f, 950.f);
		const double X = terrain::ZoneLayout::HauntedX + FMath::Cos(A) * R, Y = terrain::ZoneLayout::HauntedY + FMath::Sin(A) * R;
		AddCampfire(GroundAt(X, Y), 1.f);
		AddLantern(GroundAt(X + 7.0, Y + 3.0), true);
		AddLantern(GroundAt(X - 6.0, Y - 5.0), true);
	}

	// City street lamps and arena braziers.
	if (City)
	{
		for (const FVector& P : City->GetLampSpots())
		{
			AddLantern(P, false);
		}
		for (const FVector& P : City->GetBrazierSpots())
		{
			AddCampfire(P + FVector(0, 0, 160.0), 0.7f);
		}
	}
	Flames->AddInstances(FlameBase, false, true);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Lamps: %d lights"), Lamps.Num());
}

void ASnowmanLamps::AddLantern(const FVector& Ground, bool bGhost)
{
	// Lantern posts are off (Branden found them useless and annoying); campfires
	// and braziers carry the night lighting.
	if (!bLanternsOn)
	{
		return;
	}
	Posts->AddInstance(FTransform(FRotator::ZeroRotator, Ground + FVector(0, 0, 160.0), FVector(0.14, 0.14, 3.2)), true);
	Posts->AddInstance(FTransform(FRotator(90.0, 0.0, 0.0), Ground + FVector(30.0, 0, 300.0), FVector(0.08, 0.08, 0.7)), true);
	const FVector LampAt = Ground + FVector(55.0, 0, 268.0);
	(bGhost ? GhostLanterns : Lanterns)->AddInstance(FTransform(FRotator::ZeroRotator, LampAt, FVector(0.32)), true);

	UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
	Light->SetupAttachment(RootComponent);
	Light->RegisterComponent();
	Light->SetWorldLocation(LampAt);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetLightColor(bGhost ? GhostLight : WarmLight);
	Light->SetAttenuationRadius(1800.f);
	Light->SetCastShadows(false);
	Light->SetVolumetricScatteringIntensity(3.f);
	Lamps.Add({ Light, bGhost ? 6.f : 8.f, false, 0.f });
}

void ASnowmanLamps::AddCampfire(const FVector& Ground, float Size)
{
	for (int32 I = 0; I < 5; ++I)
	{
		const double Yaw = I * 72.0;
		Logs->AddInstance(FTransform(FRotator(70.0, Yaw, 0.0), Ground + FRotator(0, Yaw, 0).RotateVector(FVector(-20.0 * Size, 0, 30.0 * Size)), FVector(0.14, 0.14, 0.9) * Size), true);
	}
	for (int32 I = 0; I < 10; ++I)
	{
		const double Yaw = I * 36.0;
		Stones->AddInstance(FTransform(FRotator(0, Yaw, 0), Ground + FRotator(0, Yaw, 0).RotateVector(FVector(70.0 * Size, 0, 5.0)), FVector(0.3, 0.25, 0.2) * Size), true);
	}
	for (int32 I = 0; I < 3; ++I)
	{
		const FVector Off(FMath::Cos(I * 2.1) * 12.0 * Size, FMath::Sin(I * 2.1) * 12.0 * Size, (40.0 + I * 8.0) * Size);
		FlameBase.Add(FTransform(FRotator::ZeroRotator, Ground + Off, FVector(0.35, 0.35, 0.75 - I * 0.12) * Size));
	}
	UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
	Light->SetupAttachment(RootComponent);
	Light->RegisterComponent();
	Light->SetWorldLocation(Ground + FVector(0, 0, 120.0 * Size));
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetLightColor(FireLight);
	Light->SetAttenuationRadius(2600.f * Size);
	Light->SetCastShadows(false);
	Light->SetVolumetricScatteringIntensity(4.f);
	Lamps.Add({ Light, 28.f * Size, true, static_cast<float>(Lamps.Num()) * 1.7f });
}

void ASnowmanLamps::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Time += DeltaSeconds;
	const float Night = Weather.IsValid() ? Weather->GetNightAmount() : 1.f;
	// Campfires burn all day (dimmer in daylight); lanterns light up at dusk.
	if (LanternMat) { LanternMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.6f, 1.5f, 0.55f) * (0.1f + 0.9f * Night)); }
	if (GhostMat) { GhostMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.5f, 2.2f, 1.4f) * (0.15f + 0.85f * Night)); }
	if (FlameMat) { FlameMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.2f, 1.1f, 0.2f) * (0.9f + 0.1f * FMath::Sin(Time * 17.f))); }
	for (FLamp& L : Lamps)
	{
		if (!L.Light)
		{
			continue;
		}
		float I = L.Base * (L.bFire ? (0.35f + 0.65f * Night) : Night);
		if (L.bFire)
		{
			I *= 0.85f + 0.1f * FMath::Sin(Time * 9.f + L.Phase) + 0.05f * FMath::Sin(Time * 23.f + L.Phase * 2.f);
		}
		// Only touch lights whose brightness really changed (cheap at dusk/dawn).
		if (L.bFire || FMath::Abs(I - L.Last) > L.Base * 0.03f)
		{
			L.Light->SetIntensity(I);
			L.Light->SetVisibility(I > 0.05f);
			L.Last = I;
		}
	}
	// Flames lick up and down.
	for (int32 F = 0; F < FlameBase.Num(); ++F)
	{
		FTransform X = FlameBase[F];
		const float S = 1.f + 0.15f * FMath::Sin(Time * 11.f + F * 1.3f);
		X.SetScale3D(X.GetScale3D() * FVector(1.0, 1.0, S));
		Flames->UpdateInstanceTransform(F, X, true, F == FlameBase.Num() - 1, false);
	}
}

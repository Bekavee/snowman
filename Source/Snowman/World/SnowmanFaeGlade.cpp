#include "SnowmanFaeGlade.h"

#include "EncounterActor.h"
#include "FairyCage.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class EFaeShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };
enum class EFaeLook : uint8 { Stem, Stone, Bark, CapTeal, CapViolet, CapPink, Crystal, Petal, Count };

struct FFaeLookInfo { bool bGlow; FLinearColor Color; };
const FFaeLookInfo FaeLooks[] = {
	{ false, FLinearColor(0.62f, 0.58f, 0.50f) },  // mushroom stems
	{ false, FLinearColor(0.30f, 0.32f, 0.30f) },  // standing stones
	{ false, FLinearColor(0.22f, 0.17f, 0.13f) },  // blossom stalks
	{ true, FLinearColor(0.15f, 1.6f, 1.4f) },     // teal caps
	{ true, FLinearColor(0.9f, 0.35f, 2.0f) },     // violet caps
	{ true, FLinearColor(2.0f, 0.45f, 1.2f) },     // pink caps
	{ true, FLinearColor(0.35f, 0.9f, 2.6f) },     // crystals
	{ true, FLinearColor(1.4f, 0.8f, 1.6f) },      // giant blossom petals
};
const FLinearColor FairyColors[] = {
	FLinearColor(1.f, 0.45f, 0.9f), FLinearColor(0.45f, 0.85f, 1.f), FLinearColor(0.7f, 1.f, 0.5f), FLinearColor(1.f, 0.85f, 0.4f),
};
constexpr float FaeUU = 100.f;
} // namespace

ASnowmanFaeGlade::ASnowmanFaeGlade()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanFaeGlade::Build(const ASnowmanTerrain& Terrain)
{
	if (!Terrain.GetGenerator())
	{
		return;
	}
	using L = terrain::ZoneLayout;
	const terrain::Generator& Gen = *Terrain.GetGenerator();
	const double Water = Gen.GetParams().WaterLevel;
	UStaticMesh* Meshes[static_cast<int32>(EFaeShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
	};
	UMaterialInterface* Mats[static_cast<int32>(EFaeLook::Count)] = {};
	for (int32 I = 0; I < static_cast<int32>(EFaeLook::Count); ++I)
	{
		UMaterialInterface* Base = FaeLooks[I].bGlow ? snowman_world::BeamMaterial() : snowman_world::BuildingMaterial();
		if (!Base) continue;
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
		M->SetVectorParameterValue(FaeLooks[I].bGlow ? TEXT("Color") : TEXT("Tint"), FaeLooks[I].Color);
		if (!FaeLooks[I].bGlow) M->SetScalarParameterValue(TEXT("Tile"), 150.f);
		Mats[I] = M;
	}

	TMap<int32, TArray<FTransform>> Pieces;
	auto Add = [&Pieces](EFaeShape S, EFaeLook Look, const FTransform& Xf) { Pieces.FindOrAdd(static_cast<int32>(S) * 16 + static_cast<int32>(Look)).Add(Xf); };
	auto Ground = [&](double X, double Y) { return FVector(X * FaeUU, Y * FaeUU, Terrain.GetActorLocation().Z + Gen.Height(X, Y) * FaeUU); };
	auto AddLight = [&](const FVector& At, const FLinearColor& Color, float Candelas, float Radius)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->RegisterComponent();
		Light->SetWorldLocation(At);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(Radius);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(1.f);
		Lights.Add(Light);
	};
	auto Mushroom = [&](const FVector& At, double Size, EFaeLook Cap, double Yaw)
	{
		const double H = Size * 1.6;
		Add(EFaeShape::Cylinder, EFaeLook::Stem, FTransform(FRotator(0.0, Yaw, 0.0), At + FVector(0, 0, H * 50.0), FVector(Size * 0.22, Size * 0.22, H)));
		Add(EFaeShape::Sphere, Cap, FTransform(FRotator(0.0, Yaw, 0.0), At + FVector(0, 0, H * 100.0), FVector(Size, Size, Size * 0.45)));
	};
	auto Usable = [&](double X, double Y)
	{
		const double H = Gen.Height(X, Y);
		if (H < Water + 2.0 || Gen.Zones(X, Y).Fae < 0.45) return false;
		double Bump = 0.0;
		for (const FVector2D& O : { FVector2D(6, 0), FVector2D(-6, 0), FVector2D(0, 6), FVector2D(0, -6) })
		{
			Bump = FMath::Max(Bump, FMath::Abs(Gen.Height(X + O.X, Y + O.Y) - H));
		}
		return Bump < 3.0;
	};

	FRandomStream Rng(777);
	const EFaeLook Caps[] = { EFaeLook::CapTeal, EFaeLook::CapViolet, EFaeLook::CapPink };
	// Mushroom clusters, each with its own soft light.
	int32 Clusters = 0;
	for (int32 Try = 0; Try < 400 && Clusters < 40; ++Try)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand()) * 0.95;
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (!Usable(X, Y)) continue;
		const EFaeLook Cap = Caps[Rng.RandHelper(3)];
		const int32 N = 4 + Rng.RandHelper(6);
		for (int32 I = 0; I < N; ++I)
		{
			const double OX = X + Rng.FRandRange(-6.f, 6.f), OY = Y + Rng.FRandRange(-6.f, 6.f);
			const double Size = I == 0 ? Rng.FRandRange(2.5f, 4.5f) : Rng.FRandRange(0.4f, 1.6f);
			Mushroom(Ground(OX, OY), Size, Cap, Rng.FRandRange(0.f, 360.f));
		}
		AddLight(Ground(X, Y) + FVector(0, 0, 350.0), FaeLooks[static_cast<int32>(Cap)].Color * 0.5f, 12.f, 2200.f);
		++Clusters;
	}
	// Small glowing mushrooms scattered everywhere.
	for (int32 I = 0; I < 1400; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand());
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (Gen.Zones(X, Y).Fae < 0.4 || Gen.Height(X, Y) < Water + 1.0) continue;
		Mushroom(Ground(X, Y), Rng.FRandRange(0.15f, 0.5f), Caps[Rng.RandHelper(3)], Rng.FRandRange(0.f, 360.f));
	}
	// Giant blossoms: a tall stalk and an open cup of glowing petals.
	for (int32 I = 0, Made = 0; I < 200 && Made < 30; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand()) * 0.9;
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (!Usable(X, Y)) continue;
		const FVector At = Ground(X, Y);
		const double H = Rng.FRandRange(3.f, 7.f);
		Add(EFaeShape::Cylinder, EFaeLook::Bark, FTransform(FRotator(Rng.FRandRange(-8.f, 8.f), 0.0, Rng.FRandRange(-8.f, 8.f)), At + FVector(0, 0, H * 50.0), FVector(0.25, 0.25, H)));
		for (int32 P = 0; P < 6; ++P)
		{
			const double PA = 60.0 * P + Rng.FRandRange(0.f, 20.f);
			const FRotator Rot(0.0, PA, 40.0);
			const FVector Off = FRotator(0.0, PA, 0.0).RotateVector(FVector(0.0, 70.0, 0.0));
			Add(EFaeShape::Sphere, EFaeLook::Petal, FTransform(Rot, At + FVector(0, 0, H * 100.0 + 30.0) + Off, FVector(0.25, 1.4, 0.7)));
		}
		Add(EFaeShape::Sphere, EFaeLook::CapPink, FTransform(FRotator::ZeroRotator, At + FVector(0, 0, H * 100.0 + 20.0), FVector(0.5)));
		++Made;
	}
	// Blue crystal clusters on the slopes.
	for (int32 I = 0, Made = 0; I < 300 && Made < 25; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * Rng.FRandRange(0.5f, 1.05f);
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (Gen.Zones(X, Y).Fae < 0.3) continue;
		const FVector At = Ground(X, Y);
		for (int32 C = 0; C < 5; ++C)
		{
			const double S = Rng.FRandRange(0.6f, 2.2f);
			Add(EFaeShape::Cone, EFaeLook::Crystal, FTransform(FRotator(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-30.f, 30.f)),
				At + FVector(Rng.FRandRange(-150.f, 150.f), Rng.FRandRange(-150.f, 150.f), S * 40.0), FVector(S * 0.6, S * 0.6, S * 1.8)));
		}
		if (Made % 3 == 0) AddLight(At + FVector(0, 0, 250.0), FLinearColor(0.3f, 0.6f, 1.f), 10.f, 1800.f);
		++Made;
	}
	// Fairy ring of standing stones at the heart of the glade.
	{
		const FVector Heart = Ground(L::FaeX, L::FaeY);
		for (int32 I = 0; I < 9; ++I)
		{
			const double A = 2.0 * PI * I / 9;
			const FVector P = Ground(L::FaeX + FMath::Cos(A) * 22.0, L::FaeY + FMath::Sin(A) * 22.0);
			Add(EFaeShape::Cube, EFaeLook::Stone, FTransform(FRotator(Rng.FRandRange(-6.f, 6.f), FMath::RadiansToDegrees(A), 0.0), P + FVector(0, 0, 220.0), FVector(1.2, 2.2, 5.5)));
		}
		for (int32 I = 0; I < 60; ++I)
		{
			const double A = 2.0 * PI * I / 60;
			Mushroom(Ground(L::FaeX + FMath::Cos(A) * 15.0, L::FaeY + FMath::Sin(A) * 15.0), 0.35, EFaeLook::CapTeal, 0.0);
		}
		AddLight(Heart + FVector(0, 0, 600.0), FLinearColor(0.6f, 0.5f, 1.f), 30.f, 4000.f);
	}
	for (TPair<int32, TArray<FTransform>>& It : Pieces)
	{
		const int32 Shape = It.Key / 16, Look = It.Key % 16;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Look]) ISM->SetMaterial(0, Mats[Look]);
		const bool bSolid = Look == static_cast<int32>(EFaeLook::Stone) || Look == static_cast<int32>(EFaeLook::Stem);
		ISM->SetCollisionEnabled(bSolid ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
		if (bSolid) ISM->SetCollisionProfileName(TEXT("BlockAll"));
		ISM->SetCastShadow(!FaeLooks[Look].bGlow);
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Parts.Add(ISM);
	}

	// Caged fairies around the glade, each guarded by a fairy-mob fight nearby.
	int32 Cages = 0;
	for (int32 Try = 0; Try < 300 && Cages < 8; ++Try)
	{
		const double A = 2.0 * PI * (Cages + Rng.FRandRange(0.f, 0.6f)) / 8.0;
		const double D = L::FaeR * Rng.FRandRange(0.3f, 0.75f);
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (!Usable(X, Y)) continue;
		const FTransform At(FRotator::ZeroRotator, Ground(X, Y) + FVector(0, 0, 20.0));
		if (AFairyCage* Cage = GetWorld()->SpawnActorDeferred<AFairyCage>(AFairyCage::StaticClass(), At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			Cage->FairyColor = FairyColors[Cages % UE_ARRAY_COUNT(FairyColors)];
			Cage->FinishSpawning(At);
		}
		// Guards 25 m toward the glade's heart, facing the cage.
		const FVector2D ToHeart = FVector2D(L::FaeX - X, L::FaeY - Y).GetSafeNormal();
		const double GX = X + ToHeart.X * 25.0, GY = Y + ToHeart.Y * 25.0;
		const FTransform GuardAt(FRotator(0.0, FMath::RadiansToDegrees(FMath::Atan2(-ToHeart.Y, -ToHeart.X)), 0.0), Ground(GX, GY) + FVector(0, 0, 100.0));
		if (AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), GuardAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			E->Theme = AEncounterActor::ETheme::Fae;
			E->Tags.Add(TEXT("CageGuard"));
			E->FinishSpawning(GuardAt);
		}
		++Cages;
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Fairy Glade: %d mushroom clusters, %d caged fairies, %d lights"), Clusters, Cages, Lights.Num());
}

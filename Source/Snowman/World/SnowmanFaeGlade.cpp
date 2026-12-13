#include "SnowmanFaeGlade.h"

#include "EncounterActor.h"
#include "FaePortal.h"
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
enum class EFaeLook : uint8 { Stem, Stone, Bark, CapTeal, CapViolet, CapPink, Crystal, Petal, Firefly, Orb, PondGlow, LilyPad, Window, Count };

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
	{ true, FLinearColor(3.0f, 2.6f, 0.6f) },      // fireflies
	{ true, FLinearColor(2.2f, 1.6f, 0.9f) },      // floating fairy lantern orbs
	{ true, FLinearColor(0.05f, 0.35f, 0.4f) },    // softly glowing pond water
	{ false, FLinearColor(0.10f, 0.28f, 0.08f) },  // lily pads
	{ true, FLinearColor(2.4f, 1.3f, 0.4f) },      // warm windows of the mushroom houses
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
	for (int32 Try = 0; Try < 700 && Clusters < 60; ++Try)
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
		AddLight(Ground(X, Y) + FVector(0, 0, 350.0), FaeLooks[static_cast<int32>(Cap)].Color * 0.5f, 25.f, 2800.f);
		++Clusters;
	}
	// Small glowing mushrooms scattered everywhere.
	for (int32 I = 0; I < 2200; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand());
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (Gen.Zones(X, Y).Fae < 0.4 || Gen.Height(X, Y) < Water + 1.0) continue;
		Mushroom(Ground(X, Y), Rng.FRandRange(0.15f, 0.5f), Caps[Rng.RandHelper(3)], Rng.FRandRange(0.f, 360.f));
	}
	// Giant blossoms: a tall stalk and an open cup of glowing petals.
	for (int32 I = 0, Made = 0; I < 300 && Made < 45; ++I)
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
	for (int32 I = 0, Made = 0; I < 400 && Made < 35; ++I)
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
		AddLight(Heart + FVector(0, 0, 600.0), FLinearColor(0.6f, 0.5f, 1.f), 70.f, 6000.f);
	}
	// --- Life: fireflies, floating lantern orbs, flower beds, ponds and mushroom houses.
	for (int32 I = 0; I < 3000; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand());
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (Gen.Zones(X, Y).Fae < 0.35) continue;
		Add(EFaeShape::Sphere, EFaeLook::Firefly, FTransform(FRotator::ZeroRotator, Ground(X, Y) + FVector(0, 0, Rng.FRandRange(40.f, 450.f)), FVector(Rng.FRandRange(0.05f, 0.1f))));
	}
	for (int32 I = 0, Made = 0; I < 300 && Made < 70; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand()) * 0.9;
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (Gen.Zones(X, Y).Fae < 0.45) continue;
		const FVector At = Ground(X, Y) + FVector(0, 0, Rng.FRandRange(500.f, 1100.f));
		Add(EFaeShape::Sphere, EFaeLook::Orb, FTransform(FRotator::ZeroRotator, At, FVector(Rng.FRandRange(0.6f, 1.2f))));
		if (Made % 4 == 0) AddLight(At, FLinearColor(1.f, 0.75f, 0.45f), 30.f, 3000.f);
		++Made;
	}
	for (int32 I = 0, Made = 0; I < 600 && Made < 160; ++I)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * FMath::Sqrt(Rng.FRand());
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (!Usable(X, Y)) continue;
		const EFaeLook Head = Caps[Rng.RandHelper(3)];
		for (int32 F = 0; F < 14; ++F)
		{
			const FVector At = Ground(X + Rng.FRandRange(-3.f, 3.f), Y + Rng.FRandRange(-3.f, 3.f));
			const double H = Rng.FRandRange(0.3f, 0.8f);
			Add(EFaeShape::Cylinder, EFaeLook::Bark, FTransform(FRotator::ZeroRotator, At + FVector(0, 0, H * 50.0), FVector(0.03, 0.03, H)));
			Add(EFaeShape::Sphere, Head, FTransform(FRotator::ZeroRotator, At + FVector(0, 0, H * 100.0), FVector(0.14, 0.14, 0.1)));
		}
		++Made;
	}
	int32 Ponds = 0;
	for (int32 Try = 0; Try < 400 && Ponds < 4; ++Try)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * Rng.FRandRange(0.25f, 0.7f);
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		const double R = Rng.FRandRange(10.f, 18.f);
		double Lo = Gen.Height(X, Y), Hi = Lo;
		for (int32 K = 0; K < 8; ++K)
		{
			const double Hk = Gen.Height(X + FMath::Cos(K * PI / 4.0) * R, Y + FMath::Sin(K * PI / 4.0) * R);
			Lo = FMath::Min(Lo, Hk);
			Hi = FMath::Max(Hi, Hk);
		}
		if (Hi - Lo > 1.0 || Gen.Zones(X, Y).Fae < 0.5 || Lo < Water + 1.0) continue;
		const FVector C(X * FaeUU, Y * FaeUU, Terrain.GetActorLocation().Z + (Lo + 0.15) * FaeUU);
		Add(EFaeShape::Cylinder, EFaeLook::PondGlow, FTransform(FRotator::ZeroRotator, C, FVector(R * 2.0, R * 2.0, 0.2)));
		for (int32 K = 0; K < 14; ++K)
		{
			const double PA = Rng.FRandRange(0.f, 2.f * PI), PD = R * Rng.FRandRange(0.2f, 0.85f);
			const FVector P = C + FVector(FMath::Cos(PA) * PD * 100.0, FMath::Sin(PA) * PD * 100.0, 12.0);
			Add(EFaeShape::Cylinder, EFaeLook::LilyPad, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 360.f), 0.0), P, FVector(1.0, 1.0, 0.03)));
			if (K % 3 == 0) Add(EFaeShape::Sphere, EFaeLook::CapPink, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, 12.0), FVector(0.25, 0.25, 0.18)));
		}
		AddLight(C + FVector(0, 0, 300.0), FLinearColor(0.3f, 0.9f, 1.f), 25.f, 2500.f);
		++Ponds;
	}
	int32 Houses = 0;
	for (int32 Try = 0; Try < 400 && Houses < 7; ++Try)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = L::FaeR * Rng.FRandRange(0.3f, 0.8f);
		const double X = L::FaeX + FMath::Cos(A) * D, Y = L::FaeY + FMath::Sin(A) * D;
		if (!Usable(X, Y)) continue;
		// A giant mushroom someone lives in: door, round windows, a chimney of moss.
		const FVector At = Ground(X, Y);
		const double Yaw = FMath::RadiansToDegrees(FMath::Atan2(L::FaeY - Y, L::FaeX - X));
		const FRotator Face(0.0, Yaw, 0.0);
		const double S = Rng.FRandRange(5.f, 7.f);
		Add(EFaeShape::Cylinder, EFaeLook::Stem, FTransform(Face, At + FVector(0, 0, S * 60.0), FVector(S * 0.75, S * 0.75, S * 1.2)));
		Add(EFaeShape::Sphere, Caps[Houses % 3], FTransform(Face, At + FVector(0, 0, S * 125.0), FVector(S * 1.6, S * 1.6, S * 0.7)));
		Add(EFaeShape::Cube, EFaeLook::Bark, FTransform(Face, At + Face.RotateVector(FVector(S * 37.0, 0.0, 110.0)), FVector(0.2, 1.1, 2.2)));
		for (const double Side : { -1.0, 1.0 })
		{
			Add(EFaeShape::Sphere, EFaeLook::Window, FTransform(Face, At + Face.RotateVector(FVector(S * 36.0, Side * S * 22.0, S * 75.0)), FVector(0.12, 0.7, 0.7)));
		}
		AddLight(At + Face.RotateVector(FVector(S * 60.0, 0.0, 200.0)), FLinearColor(1.f, 0.6f, 0.3f), 20.f, 1800.f);
		++Houses;
	}

	// --- The Fae Queen's hall, floating high above the glade (reached through the Fae Gate).
	const FVector Heart = Ground(L::FaeX, L::FaeY);
	const FVector Hall(L::FaeX * FaeUU, L::FaeY * FaeUU, Terrain.GetActorLocation().Z + 2600.0 * FaeUU);
	{
		constexpr double HallR = 40.0, WallH = 20.0;
		// Floor, a ring of wall stones, a roof, and pillars inside.
		Add(EFaeShape::Cylinder, EFaeLook::Stone, FTransform(FRotator::ZeroRotator, Hall - FVector(0, 0, 100.0), FVector(HallR * 2.0 + 4.0, HallR * 2.0 + 4.0, 2.0)));
		for (int32 I = 0; I < 40; ++I)
		{
			const double A = 2.0 * PI * I / 40;
			Add(EFaeShape::Cube, EFaeLook::Stone, FTransform(FRotator(0.0, FMath::RadiansToDegrees(A), 0.0),
				Hall + FVector(FMath::Cos(A) * HallR * 100.0, FMath::Sin(A) * HallR * 100.0, WallH * 50.0), FVector(2.0, 6.6, WallH)));
		}
		Add(EFaeShape::Cylinder, EFaeLook::Stone, FTransform(FRotator::ZeroRotator, Hall + FVector(0, 0, WallH * 100.0 + 50.0), FVector(HallR * 2.0 + 4.0, HallR * 2.0 + 4.0, 1.0)));
		for (int32 I = 0; I < 8; ++I)
		{
			const double A = 2.0 * PI * I / 8 + 0.2;
			const FVector P = Hall + FVector(FMath::Cos(A) * 2800.0, FMath::Sin(A) * 2800.0, 0.0);
			Add(EFaeShape::Cylinder, EFaeLook::Stem, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, WallH * 50.0), FVector(2.2, 2.2, WallH)));
			Add(EFaeShape::Sphere, Caps[I % 3], FTransform(FRotator::ZeroRotator, P + FVector(0, 0, 280.0), FVector(1.4, 1.4, 0.7)));
			for (int32 C = 0; C < 3; ++C)
			{
				Add(EFaeShape::Cone, EFaeLook::Crystal, FTransform(FRotator(Rng.FRandRange(-25.f, 25.f), Rng.FRandRange(0.f, 360.f), 0.0), P + FVector(Rng.FRandRange(-300.f, 300.f), Rng.FRandRange(-300.f, 300.f), 60.0), FVector(0.8, 0.8, 2.2)));
			}
			AddLight(P + FVector(0, 0, 900.0), FLinearColor(0.75f, 0.55f, 1.f), 120.f, 5000.f);
		}
		// A dais for the queen.
		Add(EFaeShape::Cylinder, EFaeLook::Stone, FTransform(FRotator::ZeroRotator, Hall + FVector(0, 0, 10.0), FVector(16.0, 16.0, 0.4)));
		AddLight(Hall + FVector(0, 0, 1500.0), FLinearColor(0.9f, 0.75f, 1.f), 250.f, 7000.f);
		for (int32 I = 0; I < 400; ++I)
		{
			const double A = Rng.FRandRange(0.f, 2.f * PI), D = Rng.FRandRange(500.f, HallR * 95.0);
			Add(EFaeShape::Sphere, EFaeLook::Firefly, FTransform(FRotator::ZeroRotator, Hall + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, Rng.FRandRange(100.f, 1500.f)), FVector(0.08)));
		}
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

	// The Fae Gate at the heart of the ring, woken by any of four rune stones around it.
	{
		const FVector Entry = Hall + FVector(-3200.0, 0.0, 150.0);
		const FTransform GateAt(FRotator(0.f, 0.f, 0.f), Heart + FVector(0, 0, 10.0));
		AFaePortal* Gate = GetWorld()->SpawnActorDeferred<AFaePortal>(AFaePortal::StaticClass(), GateAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Gate)
		{
			Gate->Kind = EFaePortalKind::Gate;
			Gate->Destination = Entry;
			Gate->DestinationYaw = 0.f;
			Gate->FinishSpawning(GateAt);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			const double A = 2.0 * PI * I / 4 + PI / 4.0;
			const double X = L::FaeX + FMath::Cos(A) * 30.0, Y = L::FaeY + FMath::Sin(A) * 30.0;
			// The rune faces the gate.
			const FTransform StoneAt(FRotator(0.0, FMath::RadiansToDegrees(A) + 180.0, 0.0), Ground(X, Y));
			if (AFaePortal* Stone = GetWorld()->SpawnActorDeferred<AFaePortal>(AFaePortal::StaticClass(), StoneAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
			{
				Stone->Kind = EFaePortalKind::RuneStone;
				Stone->GateToOpen = Gate;
				Stone->FinishSpawning(StoneAt);
			}
		}
		// The way back, just inside the hall's wall behind where you arrive.
		const FTransform BackAt(FRotator(0.f, 0.f, 0.f), Hall + FVector(-3700.0, 0.0, 0.0));
		if (AFaePortal* Back = GetWorld()->SpawnActorDeferred<AFaePortal>(AFaePortal::StaticClass(), BackAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			Back->Kind = EFaePortalKind::Return;
			Back->Destination = Ground(L::FaeX + 26.0, L::FaeY) + FVector(0.0, 0.0, 150.0);
			Back->DestinationYaw = 180.f;
			Back->FinishSpawning(BackAt);
		}
		// The boss: the Fae Queen's ring on the dais (hard mode).
		const FTransform BossAt(FRotator(0.f, 180.f, 0.f), Hall + FVector(0, 0, 120.0));
		if (AEncounterActor* Boss = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), BossAt, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			Boss->Theme = AEncounterActor::ETheme::Fae;
			Boss->Tags.Add(TEXT("FaeBoss"));
			Boss->Tags.Add(TEXT("HardZone"));
			Boss->FinishSpawning(BossAt);
		}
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
	UE_LOG(LogSnowmanWorld, Log, TEXT("Fairy Glade: %d mushroom clusters, %d ponds, %d mushroom houses, %d caged fairies, %d lights"), Clusters, Ponds, Houses, Cages, Lights.Num());
}

#include "SnowmanCity.h"

#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "SnowmanTownsfolk.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/PointLightComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
enum class ECityShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };

enum class ECitySurface : uint8
{
	Stone, Plaster, Roof, Wood, Cobble, Slate, Timber, Marble, Sandstone,
	ClothRed, ClothBlue, ClothGreen, Iron,
	GlowWindow, GlowArcane, GlowWater, GlowGold, GlowPale, GlowEmber, GlowPool,
	Count
};

// Solid pieces block and cast shadows; Loose pieces don't collide; Detail
// pieces don't collide either and are culled past a few hundred meters.
enum class ECityKind : uint8 { Solid, Loose, Detail };

struct FCitySurfaceInfo
{
	const TCHAR* Slot; // texture slot in Content/WorldTextures, or nullptr for tint only
	float Tile;
	FLinearColor Tint;
};
const FCitySurfaceInfo CitySurfaces[] = {
	{ TEXT("stonewall"), 350.f, FLinearColor(0.42f, 0.41f, 0.39f) },  // Stone
	{ TEXT("plaster"), 300.f, FLinearColor(0.52f, 0.47f, 0.39f) },    // Plaster
	{ TEXT("roof"), 250.f, FLinearColor(0.36f, 0.19f, 0.13f) },       // Roof (clay tiles)
	{ TEXT("wood"), 200.f, FLinearColor(0.28f, 0.19f, 0.12f) },       // Wood
	{ TEXT("cobble"), 300.f, FLinearColor(0.38f, 0.36f, 0.34f) },     // Cobble
	{ TEXT("slate"), 220.f, FLinearColor(0.16f, 0.17f, 0.19f) },      // Slate (dark roofs)
	{ TEXT("timber"), 150.f, FLinearColor(0.12f, 0.08f, 0.05f) },     // Timber (dark beams)
	{ TEXT("marble"), 300.f, FLinearColor(0.62f, 0.60f, 0.56f) },     // Marble
	{ TEXT("sandstone"), 300.f, FLinearColor(0.55f, 0.46f, 0.34f) },  // Sandstone (arena sand)
	{ nullptr, 100.f, FLinearColor(0.30f, 0.04f, 0.03f) },            // ClothRed
	{ nullptr, 100.f, FLinearColor(0.04f, 0.07f, 0.20f) },            // ClothBlue
	{ nullptr, 100.f, FLinearColor(0.06f, 0.16f, 0.06f) },            // ClothGreen
	{ nullptr, 100.f, FLinearColor(0.05f, 0.05f, 0.055f) },           // Iron
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowWindow (beam material)
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowArcane
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowWater
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowGold (lanterns)
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowPale (cathedral quarter lanterns)
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowEmber (arena quarter lanterns)
	{ nullptr, 100.f, FLinearColor::Black },                          // GlowPool (soft light pools under lanterns)
};
static_assert(UE_ARRAY_COUNT(CitySurfaces) == static_cast<int32>(ECitySurface::Count), "one entry per surface");

bool IsCityGlow(ECitySurface S)
{
	return S == ECitySurface::GlowWindow || S == ECitySurface::GlowArcane || S == ECitySurface::GlowWater
		|| S == ECitySurface::GlowGold || S == ECitySurface::GlowPale || S == ECitySurface::GlowEmber || S == ECitySurface::GlowPool;
}

int32 CityPieceKey(ECityShape Shape, ECitySurface Surf, ECityKind Kind)
{
	return (static_cast<int32>(Shape) * 32 + static_cast<int32>(Surf)) * 4 + static_cast<int32>(Kind);
}

// City plan (meters). Angles are relative to the main gate's direction.
constexpr double OuterWallThick = 5.0, OuterWallH = 16.0;
constexpr double ArenaFloorR = 30.0, ArenaOuterR = 52.0;
} // namespace

ASnowmanCity::ASnowmanCity()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.5f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanCity::Build(const ASnowmanTerrain& Terrain)
{
	using L = terrain::ZoneLayout;
	UStaticMesh* Meshes[static_cast<int32>(ECityShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
	};

	// Materials: textured building surfaces, flat-tinted cloth and iron, and glows.
	UMaterialInterface* Mats[static_cast<int32>(ECitySurface::Count)] = {};
	if (UMaterialInterface* Base = snowman_world::BuildingMaterial())
	{
		for (int32 I = 0; I < static_cast<int32>(ECitySurface::Count); ++I)
		{
			if (IsCityGlow(static_cast<ECitySurface>(I)))
			{
				continue;
			}
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Tint"), CitySurfaces[I].Tint);
			M->SetScalarParameterValue(TEXT("Tile"), CitySurfaces[I].Tile);
			float Avg = 0.18f;
			UTexture2D* Tex = CitySurfaces[I].Slot ? snowman_world::LoadWorldTexture(CitySurfaces[I].Slot, Avg) : nullptr;
			if (Tex)
			{
				M->SetTextureParameterValue(TEXT("Tex"), Tex);
				M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
				// Keep the texture's own brightness near the tint's.
				const FLinearColor& T = CitySurfaces[I].Tint;
				const float Lum = T.R * 0.3f + T.G * 0.59f + T.B * 0.11f;
				M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f) * FMath::Clamp(Lum / (2.f * Avg), 0.2f, 2.f));
			}
			else
			{
				M->SetScalarParameterValue(TEXT("HasTex"), 0.f);
			}
			Mats[I] = M;
		}
	}
	if (UMaterialInterface* Glow = snowman_world::BeamMaterial())
	{
		WindowGlow = UMaterialInstanceDynamic::Create(Glow, this);
		ArcaneGlow = UMaterialInstanceDynamic::Create(Glow, this);
		WaterGlow = UMaterialInstanceDynamic::Create(Glow, this);
		Mats[static_cast<int32>(ECitySurface::GlowWindow)] = WindowGlow;
		Mats[static_cast<int32>(ECitySurface::GlowArcane)] = ArcaneGlow;
		Mats[static_cast<int32>(ECitySurface::GlowWater)] = WaterGlow;
		GoldGlow = UMaterialInstanceDynamic::Create(Glow, this);
		PaleGlow = UMaterialInstanceDynamic::Create(Glow, this);
		EmberGlow = UMaterialInstanceDynamic::Create(Glow, this);
		Mats[static_cast<int32>(ECitySurface::GlowGold)] = GoldGlow;
		Mats[static_cast<int32>(ECitySurface::GlowPale)] = PaleGlow;
		Mats[static_cast<int32>(ECitySurface::GlowEmber)] = EmberGlow;
		if (UMaterialInterface* Pool = snowman_world::PoolMaterial())
		{
			PoolGlow = UMaterialInstanceDynamic::Create(Pool, this);
			Mats[static_cast<int32>(ECitySurface::GlowPool)] = PoolGlow;
		}
		UpdateGlow(0.f);
	}

	TMap<int32, TArray<FTransform>> Pieces;
	// Basic shapes are 1 m (100 cm) across and centered on their pivot, so the scale is in meters.
	auto Put = [&Pieces](ECityShape Shape, ECitySurface Surf, const FVector& CenterCm, const FRotator& Rot, const FVector& SizeM, ECityKind Kind)
	{
		if (IsCityGlow(Surf))
		{
			Kind = ECityKind::Loose;
		}
		Pieces.FindOrAdd(CityPieceKey(Shape, Surf, Kind)).Add(FTransform(Rot, CenterCm, SizeM));
	};

	const FVector Center(L::CityX * 100.0, L::CityY * 100.0, 0.0);
	const double GateYaw = FMath::RadiansToDegrees(FMath::Atan2(-L::CityY, -L::CityX)); // main gate faces the start camp
	auto Grd = [&Terrain](const FVector& P) { return static_cast<double>(Terrain.GroundZ(P.X, P.Y)); };
	// A point in a local frame (meters) at Origin turned by Yaw.
	auto Local = [](const FVector& Origin, double Yaw, double LX, double LY)
	{
		return Origin + FRotator(0.0, Yaw, 0.0).RotateVector(FVector(LX * 100.0, LY * 100.0, 0.0));
	};

	// BoxP W (local X) x D (local Y) x H meters, bottom at BottomZ (cm).
	auto BoxP = [&Put](ECitySurface Surf, const FVector& P, double W, double D, double H, double Yaw, double BottomZ, ECityKind Kind = ECityKind::Solid)
	{
		Put(ECityShape::Cube, Surf, FVector(P.X, P.Y, BottomZ + H * 50.0), FRotator(0.0, Yaw, 0.0), FVector(W, D, H), Kind);
	};
	// BoxP standing on the ground at P (sunk a little so slopes don't show a gap).
	auto GBox = [&BoxP, &Grd](ECitySurface Surf, const FVector& P, double W, double D, double H, double Yaw, ECityKind Kind = ECityKind::Solid)
	{
		BoxP(Surf, P, W, D, H + 0.8, Yaw, Grd(P) - 80.0, Kind);
	};
	auto Cyl = [&Put](ECitySurface Surf, const FVector& P, double Dia, double H, double BottomZ, ECityKind Kind = ECityKind::Solid)
	{
		Put(ECityShape::Cylinder, Surf, FVector(P.X, P.Y, BottomZ + H * 50.0), FRotator::ZeroRotator, FVector(Dia, Dia, H), Kind);
	};
	auto Cone = [&Put](ECitySurface Surf, const FVector& P, double Dia, double H, double BottomZ, ECityKind Kind = ECityKind::Solid)
	{
		Put(ECityShape::Cone, Surf, FVector(P.X, P.Y, BottomZ + H * 50.0), FRotator::ZeroRotator, FVector(Dia, Dia, H), Kind);
	};
	// Gable roof with its ridge along local X: a cube turned 45 degrees and half sunk into the walls.
	auto Roof = [&Put](ECitySurface Surf, const FVector& P, double W, double D, double EaveZ, double Yaw)
	{
		const double S = D / FMath::Sqrt(2.0);
		Put(ECityShape::Cube, Surf, FVector(P.X, P.Y, EaveZ), FRotator(0.0, Yaw, 45.0), FVector(W, S, S), ECityKind::Solid);
	};
	// Round tower with a machicolation ring, a pointed roof and a few lit slits.
	FRandomStream Rng(1701);
	auto Tower = [&](const FVector& P, double Dia, double H, ECitySurface RoofSurf, double BaseZ = -1.0e9)
	{
		const double Z0 = BaseZ > -1.0e8 ? BaseZ - 80.0 : Grd(P) - 80.0;
		const double Top = Z0 + (H + 0.8) * 100.0;
		Cyl(ECitySurface::Stone, P, Dia, H + 0.8, Z0);
		Cyl(ECitySurface::Stone, P, Dia + 1.4, 1.6, Top - 160.0);
		Cone(RoofSurf, P, Dia * 1.3, Dia * 1.15, Top);
		for (int32 I = 0; I < 3; ++I)
		{
			const double A = Rng.FRandRange(0.f, 360.f);
			const FVector At = P + FRotator(0.0, A, 0.0).RotateVector(FVector(Dia * 50.0 + 3.0, 0.0, 0.0));
			if (Rng.FRand() < 0.6f)
			{
				BoxP(ECitySurface::GlowWindow, At, 0.15, 0.6, 1.6, A, Z0 + Rng.FRandRange(0.35f, 0.8f) * H * 100.0);
			}
		}
	};
	// Brazier on a stone pillar whose base sits LiftM meters above the ground; the lamps actor adds the fire.
	auto Brazier = [&](const FVector& P, double LiftM)
	{
		const double Z = Grd(P) + LiftM * 100.0;
		BoxP(ECitySurface::Stone, P, 1.2, 1.2, 1.6 + (LiftM > 0.0 ? 0.0 : 0.8), 0.0, Z - (LiftM > 0.0 ? 0.0 : 80.0));
		Cyl(ECitySurface::Iron, P, 1.7, 0.45, Z + 150.0);
		BrazierSpots.Add(FVector(P.X, P.Y, Z));
	};
	// Hanging cloth banner on a wall face (Out = unit direction the face looks toward).
	auto Banner = [&](const FVector& P, double Yaw, double TopZ, ECitySurface Cloth, double H = 7.0)
	{
		BoxP(Cloth, P, 0.12, 2.4, H, Yaw, TopZ - H * 100.0, ECityKind::Loose);
		BoxP(ECitySurface::Iron, P, 0.2, 2.8, 0.2, Yaw, TopZ, ECityKind::Detail);
	};

	// Where shopkeepers stand (spawned at the end).
	TArray<snowman_town::FFolkSpot> StallFolk, ShopFolk;
	// Areas that ordinary houses keep out of (xy cm, radius cm).
	TArray<TPair<FVector, double>> Keepouts;
	auto KeepOut = [&Keepouts](const FVector& P, double RM) { Keepouts.Add({ P, RM * 100.0 }); };
	auto IsKeptOut = [&Keepouts](const FVector& P, double PadM)
	{
		for (const TPair<FVector, double>& K : Keepouts)
		{
			if (FVector::Dist2D(P, K.Key) < K.Value + PadM * 100.0)
			{
				return true;
			}
		}
		return false;
	};
	// City plan frame (meters): U runs from the palace out toward the main gate, V to its left.
	auto UV = [&Local, &Center, GateYaw](double U, double V) { return Local(Center, GateYaw, U, V); };
	// Point RM meters from Origin at RelDeg degrees from the main gate's direction.
	auto PolarAt = [GateYaw](const FVector& Origin, double RM, double RelDeg)
	{
		const double A = FMath::DegreesToRadians(GateYaw + RelDeg);
		return FVector(Origin.X + FMath::Cos(A) * RM * 100.0, Origin.Y + FMath::Sin(A) * RM * 100.0, 0.0);
	};

	// ---- Outer wall: an uneven twelve-sided ring of straight walls ---------------------------
	// Corners sit between the four gate axes, so each gate is in the middle of a straight run.
	constexpr int32 WallCorners = 12;
	double CornerRel[WallCorners], CornerR[WallCorners];
	{
		FRandomStream WallRng(77);
		for (int32 K = 0; K < WallCorners; ++K)
		{
			CornerRel[K] = 15.0 + K * 30.0 + WallRng.FRandRange(-6.f, 6.f);
			CornerR[K] = WallRng.FRandRange(565.f, 628.f);
		}
	}
	// Distance (m) from the center to the wall along a direction (degrees from the gate axis).
	auto WallRadiusAt = [&CornerRel, &CornerR](double RelDeg)
	{
		const double Rel = FMath::UnwindDegrees(RelDeg - CornerRel[0]) + CornerRel[0] + (FMath::UnwindDegrees(RelDeg - CornerRel[0]) < 0.0 ? 360.0 : 0.0);
		int32 K = 0;
		for (int32 I = 0; I < WallCorners; ++I)
		{
			const double A0 = CornerRel[I], A1 = I + 1 < WallCorners ? CornerRel[I + 1] : CornerRel[0] + 360.0;
			if (Rel >= A0 && Rel < A1)
			{
				K = I;
				break;
			}
		}
		const int32 K1 = (K + 1) % WallCorners;
		const double AX = FMath::Cos(FMath::DegreesToRadians(CornerRel[K])) * CornerR[K], AY = FMath::Sin(FMath::DegreesToRadians(CornerRel[K])) * CornerR[K];
		const double BX = FMath::Cos(FMath::DegreesToRadians(CornerRel[K1])) * CornerR[K1], BY = FMath::Sin(FMath::DegreesToRadians(CornerRel[K1])) * CornerR[K1];
		const double DX = FMath::Cos(FMath::DegreesToRadians(RelDeg)), DY = FMath::Sin(FMath::DegreesToRadians(RelDeg));
		const double EX = BX - AX, EY = BY - AY;
		const double Den = DX * EY - DY * EX;
		return FMath::Abs(Den) < 1e-6 ? CornerR[K] : (AX * EY - AY * EX) / Den;
	};
	auto InsideWalls = [&WallRadiusAt](double U, double V, double MarginM)
	{
		return FMath::Sqrt(U * U + V * V) < WallRadiusAt(FMath::RadiansToDegrees(FMath::Atan2(V, U))) - MarginM;
	};
	const double GateRel[4] = { 0.0, 90.0, 180.0, 270.0 };
	const double GateHalf[4] = { 14.0, 10.0, 10.0, 10.0 };
	FVector GateAt[4];
	for (int32 G = 0; G < 4; ++G)
	{
		GateAt[G] = PolarAt(Center, WallRadiusAt(GateRel[G]), GateRel[G]);
	}
	auto NearGate = [&GateAt, &GateHalf](const FVector& P, double PadM)
	{
		for (int32 G = 0; G < 4; ++G)
		{
			if (FVector::Dist2D(P, GateAt[G]) < (GateHalf[G] + PadM) * 100.0)
			{
				return true;
			}
		}
		return false;
	};
	for (int32 K = 0; K < WallCorners; ++K)
	{
		const int32 K1 = (K + 1) % WallCorners;
		const FVector A = PolarAt(Center, CornerR[K], CornerRel[K]);
		const FVector B = PolarAt(Center, CornerR[K1], CornerRel[K1]);
		const FVector Edge = B - A;
		const double LenM = Edge.Size() / 100.0;
		const FVector Dir = Edge.GetSafeNormal2D();
		FVector Out(Dir.Y, -Dir.X, 0.0);
		if ((((A + B) * 0.5) - Center).X * Out.X + (((A + B) * 0.5) - Center).Y * Out.Y < 0.0)
		{
			Out = -Out;
		}
		const double NormalYaw = FMath::RadiansToDegrees(FMath::Atan2(Out.Y, Out.X));
		const int32 NumSegs = FMath::Max(1, FMath::CeilToInt32(LenM / 8.0));
		const double SegLen = LenM / NumSegs;
		for (int32 I = 0; I < NumSegs; ++I)
		{
			const FVector P = A + Dir * (I + 0.5) * SegLen * 100.0;
			if (NearGate(P, SegLen * 0.5))
			{
				continue;
			}
			GBox(ECitySurface::Stone, P, OuterWallThick, SegLen * 1.04, OuterWallH, NormalYaw);
			const double TopZ = Grd(P) + OuterWallH * 100.0;
			BoxP(ECitySurface::Stone, P + Out * (OuterWallThick * 50.0 - 50.0), 1.0, SegLen * 0.45, 1.8, NormalYaw, TopZ);
			BoxP(ECitySurface::Stone, P - Out * (OuterWallThick * 50.0 - 40.0), 0.8, SegLen * 1.04, 1.0, NormalYaw, TopZ, ECityKind::Loose);
		}
		if (!NearGate(A, 12.0))
		{
			Tower(A, 15.0, 30.0, ECitySurface::Slate);
		}
		for (int32 T = 1; T <= 2; ++T)
		{
			const FVector P = A + Edge * (T / 3.0);
			if (!NearGate(P, 12.0))
			{
				Tower(P, 11.0, 24.0, ECitySurface::Slate);
			}
		}
	}
	// Gatehouses where the four avenues meet the wall.
	for (int32 G = 0; G < 4; ++G)
	{
		const FVector Mid = GateAt[G];
		const double Yaw = GateYaw + GateRel[G];
		const FVector Out = FRotator(0.0, Yaw, 0.0).Vector();
		const FVector Tan = FRotator(0.0, Yaw + 90.0, 0.0).Vector();
		const double TowerDia = G == 0 ? 17.0 : 14.0, TowerH = G == 0 ? 36.0 : 30.0;
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector TP = Mid + Tan * S * (GateHalf[G] + TowerDia * 0.5 - 1.0) * 100.0;
			Tower(TP, TowerDia, TowerH, ECitySurface::Slate);
			Banner(TP + Out * (TowerDia * 50.0 + 15.0), Yaw, Grd(TP) + (TowerH - 4.0) * 100.0, G == 0 ? ECitySurface::ClothRed : ECitySurface::ClothBlue, 9.0);
			// Short wall stubs join the towers to the wall runs on either side.
			GBox(ECitySurface::Stone, Mid + Tan * S * (GateHalf[G] + TowerDia + 2.0) * 100.0, OuterWallThick, 8.0, OuterWallH, Yaw);
		}
		const double G0 = Grd(Mid);
		BoxP(ECitySurface::Stone, Mid, OuterWallThick + 3.0, GateHalf[G] * 2.0 + 4.0, 7.0, Yaw, G0 + 1300.0);
		BoxP(ECitySurface::Iron, Mid + Out * 120.0, 0.4, GateHalf[G] * 2.0, 3.0, Yaw, G0 + 1000.0, ECityKind::Loose);
		BoxP(ECitySurface::Stone, Mid, OuterWallThick + 3.0, GateHalf[G] * 2.0 + 4.0, 1.8, Yaw, G0 + 2000.0);
		for (int32 S = -1; S <= 1; S += 2)
		{
			Brazier(Mid - Out * 1400.0 + Tan * S * (GateHalf[G] - 2.0) * 100.0, 0.0);
		}
	}

	// ---- The palace on its terrace in the middle of the city ---------------------------------
	constexpr double SquareHalf = 100.0;   // palace square, bounded by the first ring of streets
	constexpr double TerraceHalf = 62.0, TerraceH = 4.5;
	{
		const double G0 = Grd(Center);
		const double Top = G0 + TerraceH * 100.0;
		BoxP(ECitySurface::Cobble, Center, SquareHalf * 2.0 + 8.0, SquareHalf * 2.0 + 8.0, 0.9, GateYaw, G0 - 70.0);
		GBox(ECitySurface::Stone, Center, TerraceHalf * 2.0, TerraceHalf * 2.0, TerraceH, GateYaw);
		BoxP(ECitySurface::Cobble, Center, TerraceHalf * 2.0 - 0.4, TerraceHalf * 2.0 - 0.4, 0.1, GateYaw, Top);
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const double SideYaw = GateYaw + Side * 90.0;
			// Broad stairs up the middle of each side.
			for (int32 I = 0; I < 9; ++I)
			{
				const double D = TerraceHalf + (8 - I) * 1.2 + 0.6;
				GBox(ECitySurface::Stone, Local(Center, SideYaw, D, 0.0), 1.2, 24.0, TerraceH * (I + 1) / 9.0, SideYaw);
			}
			// Parapet along the edge, open at the stairs.
			for (double T = -TerraceHalf + 3.0; T < TerraceHalf; T += 6.0)
			{
				if (FMath::Abs(T) < 14.0)
				{
					continue;
				}
				BoxP(ECitySurface::Stone, Local(Center, SideYaw, TerraceHalf - 0.5, T), 1.0, 6.0, 1.2, SideYaw, Top);
			}
			if (Side == 0 || Side == 2)
			{
				for (int32 S = -1; S <= 1; S += 2)
				{
					Brazier(Local(Center, SideYaw, TerraceHalf - 2.0, S * 14.5), TerraceH);
				}
			}
			// Statues on plinths at the square's corners.
			const FVector St = Local(Center, SideYaw + 45.0, (SquareHalf - 18.0) * 1.414, 0.0);
			GBox(ECitySurface::Stone, St, 3.0, 3.0, 3.0, SideYaw);
			Cyl(ECitySurface::Marble, St, 1.4, 3.4, Grd(St) + 300.0);
			Put(ECityShape::Sphere, ECitySurface::Marble, St + FVector(0, 0, Grd(St) + 720.0), FRotator::ZeroRotator, FVector(1.0, 1.0, 1.0), ECityKind::Solid);
		}
		// Great hall with a steep slate roof and tall lit windows.
		const FVector Hall = UV(-6.0, 0.0);
		BoxP(ECitySurface::Stone, Hall, 56.0, 40.0, 26.0, GateYaw, Top);
		Roof(ECitySurface::Slate, Hall, 58.0, 42.0, Top + 2600.0, GateYaw);
		for (int32 I = 0; I < 7; ++I)
		{
			for (int32 S = -1; S <= 1; S += 2)
			{
				BoxP(ECitySurface::GlowWindow, Local(Hall, GateYaw, -24.0 + I * 8.0, S * 20.08), 1.4, 0.15, 7.0, GateYaw, Top + 1200.0);
			}
		}
		// Front wing facing the main avenue, with a great door and banners.
		const FVector Wing = UV(30.0, 0.0);
		BoxP(ECitySurface::Stone, Wing, 14.0, 32.0, 18.0, GateYaw, Top);
		Roof(ECitySurface::Slate, Wing, 33.0, 15.0, Top + 1800.0, GateYaw + 90.0);
		BoxP(ECitySurface::Wood, UV(37.1, 0.0), 0.3, 6.0, 9.0, GateYaw, Top, ECityKind::Loose);
		Put(ECityShape::Cylinder, ECitySurface::GlowWindow, UV(37.1, 0.0) + FVector(0, 0, Top + 1350.0), FRotator(90.0, GateYaw, 0.0), FVector(5.0, 5.0, 0.2), ECityKind::Loose);
		for (int32 S = -1; S <= 1; S += 2)
		{
			Banner(UV(37.2, S * 9.0), GateYaw, Top + 1650.0, ECitySurface::ClothRed, 10.0);
			Tower(UV(26.0, S * 22.0), 10.0, 46.0, ECitySurface::Slate, Top);
		}
		// Corner towers and the great tower at the back: the tallest thing in the city.
		for (int32 C = 0; C < 4; ++C)
		{
			Tower(UV((C & 1) ? 54.0 : -54.0, (C & 2) ? 54.0 : -54.0), 12.0, 30.0, ECitySurface::Slate, Top);
		}
		const FVector GreatT = UV(-42.0, 0.0);
		Tower(GreatT, 26.0, 84.0, ECitySurface::Slate, Top);
		for (int32 H = 0; H < 5; ++H)
		{
			for (int32 I = 0; I < 8; ++I)
			{
				const double A = I * 45.0 + H * 22.5;
				BoxP(ECitySurface::GlowWindow, GreatT + FRotator(0.0, A, 0.0).RotateVector(FVector(1303.0, 0.0, 0.0)), 0.15, 1.0, 2.6, A, Top + (30.0 + H * 11.0) * 100.0);
			}
		}
		// Small fountains in the square, either side of the main avenue.
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector F = UV(82.0, S * 40.0);
			const double FZ = Grd(F);
			Cyl(ECitySurface::Stone, F, 9.0, 1.3, FZ - 80.0);
			Cyl(ECitySurface::GlowWater, F, 8.0, 0.06, FZ + 50.0);
			Cyl(ECitySurface::Marble, F, 1.0, 3.6, FZ);
			Cyl(ECitySurface::Marble, F, 3.0, 0.5, FZ + 260.0);
		}
	}

	// ---- The Grand Arena and the sparring rings, in their own district -----------------------
	{
		const FVector AO = UV(-250.0, 250.0);
		KeepOut(AO, 104.0);
		const double G0 = Grd(AO);
		ArenaCenter = FVector(AO.X, AO.Y, G0 + 40.0);
		Cyl(ECitySurface::Cobble, AO, 204.0, 0.9, G0 - 80.0);
		Cyl(ECitySurface::Sandstone, AO, ArenaFloorR * 2.0, 0.3, G0 + 10.0);
		auto ArenaRing = [&](double RM, double Thick, double H, double BottomZ, int32 NumSegs, bool bEntranceGaps, ECitySurface Surf, ECityKind Kind)
		{
			const double Len = 2.0 * PI * RM / NumSegs;
			for (int32 I = 0; I < NumSegs; ++I)
			{
				const double Rel = 360.0 * I / NumSegs;
				if (bEntranceGaps && FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Rel)) * RM) < 4.5 + Len * 0.5)
				{
					continue; // two entrances, on the gate side and the far side
				}
				BoxP(Surf, PolarAt(AO, RM, Rel), Thick, Len * 1.05, H, GateYaw + Rel, BottomZ, Kind);
			}
		};
		ArenaRing(ArenaFloorR + 1.0, 1.4, 3.2 + 0.8, G0 - 80.0, 64, true, ECitySurface::Stone, ECityKind::Solid);
		for (int32 T = 0; T < 8; ++T)
		{
			ArenaRing(ArenaFloorR + 3.0 + T * 2.1, 2.3, 3.2 + (T + 1) * 1.5 + 0.8, G0 - 80.0, 64, true, ECitySurface::Stone, ECityKind::Solid);
		}
		ArenaRing(ArenaOuterR - 1.4, 1.0, 16.3, G0 - 80.0, 72, true, ECitySurface::Stone, ECityKind::Solid);
		constexpr int32 Piers = 56;
		for (int32 I = 0; I < Piers; ++I)
		{
			const double Rel = 360.0 * (I + 0.5) / Piers;
			if (FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Rel)) * ArenaOuterR) < 4.5)
			{
				continue; // the two grand entrances
			}
			GBox(ECitySurface::Stone, PolarAt(AO, ArenaOuterR, Rel), 2.4, 2.6, 22.0, GateYaw + Rel);
		}
		ArenaRing(ArenaOuterR, 2.6, 1.3, G0 + 750.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
		ArenaRing(ArenaOuterR, 2.6, 1.3, G0 + 1500.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
		ArenaRing(ArenaOuterR, 3.4, 1.6, G0 + 2200.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
		for (int32 I = 0; I < 12; ++I)
		{
			const double Rel = 15.0 + I * 30.0;
			const FVector P = PolarAt(AO, ArenaOuterR + 0.6, Rel);
			Cyl(ECitySurface::Iron, P, 0.3, 9.0, G0 + 2380.0, ECityKind::Detail);
			BoxP(I % 2 ? ECitySurface::ClothBlue : ECitySurface::ClothRed, P + FRotator(0.0, GateYaw + Rel + 90.0, 0.0).Vector() * 130.0, 2.4, 0.1, 4.0, GateYaw + Rel + 90.0, G0 + 2850.0, ECityKind::Loose);
		}
		for (int32 I = 0; I < 6; ++I)
		{
			Brazier(PolarAt(AO, ArenaFloorR + 1.0, 30.0 + I * 60.0), 3.2);
		}
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 T = -1; T <= 1; T += 2)
			{
				Brazier(PolarAt(AO, ArenaOuterR + 5.0, S * 180.0 + T * 8.0), 0.0);
			}
		}
		// Open sparring rings for player duels around the arena.
		for (int32 I = 0; I < 6; ++I)
		{
			const double Rel = 30.0 + I * 60.0;
			const FVector P = PolarAt(AO, 86.0, Rel);
			const double Z = Grd(P);
			Cyl(ECitySurface::Sandstone, P, 18.0, 1.2, Z - 80.0);
			Cyl(ECitySurface::Stone, P, 19.0, 1.1, Z - 80.0);
			SparringRings.Add(FVector(P.X, P.Y, Z + 40.0));
			for (int32 K = 1; K < 12; ++K)
			{
				const double A = GateYaw + Rel + 180.0 + K * 30.0;
				GBox(ECitySurface::Stone, P + FRotator(0.0, A, 0.0).RotateVector(FVector(980.0, 0.0, 0.0)), 0.7, 0.7, 1.3, A);
			}
			Brazier(PolarAt(AO, 98.0, Rel), 0.0);
		}
	}

	// ---- Cathedral ------------------------------------------------------------------------------
	{
		const FVector O = UV(190.0, -270.0);
		const double Yaw = GateYaw + 90.0; // local +X (the front) faces the main avenue
		KeepOut(O, 50.0);
		const double G0 = Grd(O);
		GBox(ECitySurface::Stone, O, 64.0, 36.0, 14.0, Yaw);
		Roof(ECitySurface::Slate, O, 64.0, 38.0, G0 + 1400.0, Yaw);
		GBox(ECitySurface::Stone, O, 70.0, 22.0, 28.0, Yaw);
		Roof(ECitySurface::Slate, O, 71.0, 24.0, G0 + 2800.0, Yaw);
		const FVector Tr = Local(O, Yaw, -12.0, 0.0);
		GBox(ECitySurface::Stone, Tr, 20.0, 54.0, 25.0, Yaw);
		Roof(ECitySurface::Slate, Tr, 55.0, 21.0, G0 + 2500.0, Yaw + 90.0);
		const FVector Apse = Local(O, Yaw, -35.0, 0.0);
		Cyl(ECitySurface::Stone, Apse, 22.0, 24.0, G0 - 80.0);
		Cone(ECitySurface::Slate, Apse, 24.0, 12.0, G0 + 2320.0);
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector Sp = Local(O, Yaw, 32.0, S * 13.0);
			GBox(ECitySurface::Stone, Sp, 11.0, 11.0, 50.0, Yaw);
			Cone(ECitySurface::Slate, Sp, 13.0, 28.0, G0 + 5000.0);
			BoxP(ECitySurface::GlowWindow, Local(O, Yaw, 37.6, S * 13.0), 0.2, 1.6, 6.0, Yaw, G0 + 3400.0);
		}
		Put(ECityShape::Cylinder, ECitySurface::GlowWindow, Local(O, Yaw, 35.1, 0.0) + FVector(0, 0, G0 + 1900.0), FRotator(90.0, Yaw, 0.0), FVector(8.0, 8.0, 0.25), ECityKind::Loose);
		BoxP(ECitySurface::Wood, Local(O, Yaw, 35.1, 0.0), 0.4, 5.0, 8.0, Yaw, G0, ECityKind::Loose);
		for (int32 I = 0; I < 8; ++I)
		{
			const double X = -27.0 + I * 7.5;
			for (int32 S = -1; S <= 1; S += 2)
			{
				BoxP(ECitySurface::GlowWindow, Local(O, Yaw, X, S * 11.08), 1.3, 0.15, 6.0, Yaw, G0 + 1700.0);
				BoxP(ECitySurface::GlowWindow, Local(O, Yaw, X, S * 18.08), 1.1, 0.15, 4.0, Yaw, G0 + 500.0);
				GBox(ECitySurface::Stone, Local(O, Yaw, X + 3.7, S * 19.5), 1.8, 3.0, 12.0, Yaw);
			}
		}
	}

	// ---- Mage tower -----------------------------------------------------------------------------
	{
		const FVector O = UV(-300.0, -250.0);
		KeepOut(O, 26.0);
		const double G0 = Grd(O);
		Cyl(ECitySurface::Stone, O, 26.0, 1.6, G0 - 80.0);
		Cyl(ECitySurface::Stone, O, 22.0, 12.0, G0 - 80.0);
		Cyl(ECitySurface::Marble, O, 13.0, 84.0, G0 - 80.0);
		for (int32 H = 0; H < 3; ++H)
		{
			const double Z = G0 + (32.0 + H * 22.0) * 100.0;
			Cyl(ECitySurface::Stone, O, 18.0 - H * 1.5, 0.8, Z);
			Cyl(ECitySurface::GlowArcane, O, 13.4, 0.25, Z + 250.0);
		}
		Cone(ECitySurface::Slate, O, 17.0, 24.0, G0 + 8320.0);
		Put(ECityShape::Sphere, ECitySurface::GlowArcane, O + FVector(0, 0, G0 + 11200.0), FRotator::ZeroRotator, FVector(5.0, 5.0, 5.0), ECityKind::Loose);
		for (int32 I = 0; I < 6; ++I)
		{
			const double A = I * 60.0 + 15.0;
			GBox(ECitySurface::Stone, O + FRotator(0.0, A, 0.0).RotateVector(FVector(1700.0, 0.0, 0.0)), 1.4, 1.4, 7.0, A);
			for (int32 K = 0; K < 4; ++K)
			{
				const double B = A + K * 15.0;
				BoxP(ECitySurface::GlowArcane, O + FRotator(0.0, B, 0.0).RotateVector(FVector(652.0, 0.0, 0.0)), 0.15, 0.6, 2.4, B, G0 + (16.0 + K * 16.0 + I * 2.0) * 100.0);
			}
		}
	}

	// ---- Market square on the main avenue -----------------------------------------------------
	{
		const FVector O = UV(330.0, 0.0);
		const double Yaw = GateYaw; // local X runs along the avenue, out toward the gate
		KeepOut(O, 52.0);
		const double G0 = Grd(O);
		BoxP(ECitySurface::Cobble, O, 92.0, 74.0, 0.9, Yaw, G0 - 70.0);
		const ECitySurface Cloths[3] = { ECitySurface::ClothRed, ECitySurface::ClothBlue, ECitySurface::ClothGreen };
		for (int32 IX = 0; IX < 7; ++IX)
		{
			for (int32 IY = 0; IY < 4; ++IY)
			{
				const double LX = -36.0 + IX * 12.0;
				const double LY = (IY < 2 ? -1.0 : 1.0) * (IY % 2 == 0 ? 17.0 : 28.0);
				const double Face = LY < 0.0 ? 1.0 : -1.0; // counters face the avenue
				const FVector P = Local(O, Yaw, LX, LY);
				const double Z = Grd(P);
				for (int32 C = 0; C < 4; ++C)
				{
					BoxP(ECitySurface::Timber, Local(O, Yaw, LX + ((C & 1) ? 1.8 : -1.8), LY + ((C & 2) ? 1.3 : -1.3)), 0.22, 0.22, 2.9, Yaw, Z - 30.0, ECityKind::Detail);
				}
				BoxP(ECitySurface::Wood, Local(O, Yaw, LX, LY + Face * 0.9), 3.4, 1.0, 1.05, Yaw, Z - 20.0);
				if ((IX + IY) % 2 == 0)
				{
					// The stall keeper stands behind the counter, facing the avenue.
					const FVector KeeperAt = Local(O, Yaw, LX + 0.6, LY - Face * 0.3);
					StallFolk.Add({ FVector(KeeperAt.X, KeeperAt.Y, Grd(KeeperAt)), static_cast<float>(Yaw + (Face > 0.0 ? 90.0 : -90.0)), snowman_town::EFolk::StallKeeper });
				}
				Put(ECityShape::Cube, Cloths[Rng.RandRange(0, 2)], P + FVector(0, 0, Z + 280.0), FRotator(0.0, Yaw, 10.0 * Face), FVector(4.2, 3.4, 0.12), ECityKind::Loose);
				for (int32 K = 0; K < 3; ++K)
				{
					const FVector G = Local(O, Yaw, LX + Rng.FRandRange(-1.5f, 1.5f), LY - Face * Rng.FRandRange(0.f, 1.f));
					if (Rng.FRand() < 0.5f)
					{
						BoxP(ECitySurface::Wood, G, 0.7, 0.7, 0.6, Yaw + Rng.FRandRange(0.f, 40.f), Z - 10.0, ECityKind::Detail);
					}
					else
					{
						Cyl(ECitySurface::Wood, G, 0.7, 1.0, Z - 10.0, ECityKind::Detail);
					}
				}
			}
		}
		for (int32 C = 0; C < 4; ++C)
		{
			Brazier(Local(O, Yaw, (C & 1) ? 43.0 : -43.0, (C & 2) ? 34.0 : -34.0), 0.0);
		}
	}

	// ---- Fountain park -------------------------------------------------------------------------
	{
		const FVector O = UV(250.0, 270.0);
		KeepOut(O, 34.0);
		const double G0 = Grd(O);
		Cyl(ECitySurface::Cobble, O, 64.0, 0.9, G0 - 70.0);
		Cyl(ECitySurface::Stone, O, 15.0, 1.4, G0 - 80.0);
		Cyl(ECitySurface::GlowWater, O, 13.6, 0.08, G0 + 60.0);
		for (int32 I = 0; I < 16; ++I)
		{
			const double A = I * 22.5;
			BoxP(ECitySurface::Stone, O + FRotator(0.0, A, 0.0).RotateVector(FVector(720.0, 0.0, 0.0)), 0.6, 3.0, 0.5, A, G0 + 60.0);
		}
		Cyl(ECitySurface::Marble, O, 1.6, 5.5, G0);
		Cyl(ECitySurface::Marble, O, 4.4, 0.6, G0 + 380.0);
		Cyl(ECitySurface::GlowWater, O, 4.0, 0.06, G0 + 441.0);
		for (int32 I = 0; I < 8; ++I)
		{
			const double A = I * 45.0 + 22.5;
			GBox(ECitySurface::Wood, O + FRotator(0.0, A, 0.0).RotateVector(FVector(1500.0, 0.0, 0.0)), 0.7, 3.0, 0.5, A);
		}
	}

	// ---- Houses and shops ------------------------------------------------------------------------
	// One building: a stone ground floor, timber-framed plaster upper floors that
	// jut out a little, a steep gable roof, a door and windows on the street side
	// (+Y or -Y in its own frame), some lit at night. Shops add an awning, a
	// hanging sign, a lit shop window and goods out front.
	auto House = [&](const FVector& P, double Yaw, double W, double D, int32 Floors, double StreetSide, bool bStoneTown, bool bShop)
	{
		const double Z0 = Grd(P);
		constexpr double GroundH = 3.6, FloorH = 3.2;
		const double UpperH = (Floors - 1) * FloorH;
		const double TopZ = Z0 + (GroundH + UpperH) * 100.0;
		const bool bStone = bStoneTown ? Rng.FRand() < 0.55f : Rng.FRand() < 0.15f;
		GBox(ECitySurface::Stone, P, W, D, GroundH, Yaw);
		const double UW = W + 0.7, UD = D + 0.7;
		if (Floors > 1)
		{
			BoxP(bStone ? ECitySurface::Stone : ECitySurface::Plaster, P, UW, UD, UpperH, Yaw, Z0 + GroundH * 100.0);
			if (!bStone)
			{
				for (int32 F = 0; F < Floors - 1; ++F)
				{
					BoxP(ECitySurface::Timber, P, UW + 0.2, UD + 0.2, 0.3, Yaw, Z0 + (GroundH + F * FloorH) * 100.0 - 10.0, ECityKind::Loose);
				}
				for (int32 C = 0; C < 4; ++C)
				{
					BoxP(ECitySurface::Timber, Local(P, Yaw, ((C & 1) ? 0.5 : -0.5) * UW, ((C & 2) ? 0.5 : -0.5) * UD), 0.35, 0.35, UpperH, Yaw, Z0 + GroundH * 100.0, ECityKind::Detail);
				}
				for (double X = -UW * 0.5 + 2.4; X < UW * 0.5 - 1.0; X += 2.4)
				{
					BoxP(ECitySurface::Timber, Local(P, Yaw, X, StreetSide * (UD * 0.5 + 0.05)), 0.22, 0.12, UpperH, Yaw, Z0 + GroundH * 100.0, ECityKind::Detail);
				}
			}
		}
		const ECitySurface RoofSurf = bStoneTown ? ECitySurface::Slate : (Rng.FRand() < 0.55f ? ECitySurface::Roof : ECitySurface::Slate);
		Roof(RoofSurf, P, UW + 0.8, UD + 0.8, TopZ, Yaw);
		if (Rng.FRand() < 0.4f)
		{
			BoxP(ECitySurface::Stone, Local(P, Yaw, Rng.FRandRange(-0.35f, 0.35f) * W, -StreetSide * D * 0.2), 1.1, 1.1, D * 0.5 + 1.8, Yaw, TopZ - 50.0);
		}
		const double FaceY = StreetSide * (D * 0.5 + 0.08);
		const double DoorX = bShop ? -W * 0.3 : Rng.FRandRange(-0.3f, 0.3f) * W;
		BoxP(ECitySurface::Wood, Local(P, Yaw, DoorX, FaceY), 1.4, 0.2, 2.5, Yaw, Z0, ECityKind::Detail);
		if (bShop)
		{
			// Wide shop window, striped awning, hanging sign and goods by the door.
			const double WinX = W * 0.15;
			BoxP(ECitySurface::Timber, Local(P, Yaw, WinX, FaceY), W * 0.45 + 0.3, 0.16, 2.0, Yaw, Z0 + 75.0, ECityKind::Detail);
			BoxP(ECitySurface::GlowWindow, Local(P, Yaw, WinX, FaceY + StreetSide * 0.05), W * 0.45, 0.12, 1.7, Yaw, Z0 + 90.0);
			const ECitySurface Cloth = Rng.FRand() < 0.4f ? ECitySurface::ClothRed : (Rng.FRand() < 0.5f ? ECitySurface::ClothBlue : ECitySurface::ClothGreen);
			Put(ECityShape::Cube, Cloth, Local(P, Yaw, 0.0, FaceY + StreetSide * 1.0) + FVector(0, 0, Z0 + 320.0), FRotator(0.0, Yaw, -StreetSide * 18.0), FVector(W - 0.6, 2.2, 0.1), ECityKind::Loose);
			const FVector Sign = Local(P, Yaw, W * 0.5 - 0.6, FaceY + StreetSide * 1.1);
			BoxP(ECitySurface::Iron, Sign, 0.1, 1.5, 0.1, Yaw + 90.0, Z0 + 440.0, ECityKind::Detail);
			BoxP(ECitySurface::Wood, Local(P, Yaw, W * 0.5 - 0.6, FaceY + StreetSide * 1.5), 0.1, 1.1, 0.75, Yaw + 90.0, Z0 + 355.0, ECityKind::Detail);
			for (int32 K = 0; K < 2; ++K)
			{
				const FVector G = Local(P, Yaw, DoorX + (K == 0 ? -1.6 : 1.6), FaceY + StreetSide * 0.8);
				if (Rng.FRand() < 0.5f)
				{
					BoxP(ECitySurface::Wood, G, 0.8, 0.8, 0.7, Yaw + Rng.FRandRange(0.f, 30.f), Z0 - 10.0, ECityKind::Detail);
				}
				else
				{
					Cyl(ECitySurface::Wood, G, 0.75, 1.05, Z0 - 10.0, ECityKind::Detail);
				}
			}
		}
		for (int32 F = bShop ? 1 : 0; F < Floors; ++F)
		{
			const double FaceF = F == 0 ? FaceY : StreetSide * (UD * 0.5 + 0.08);
			const double BaseZ = Z0 + (F == 0 ? 1.0 : GroundH + (F - 1) * FloorH + 0.9) * 100.0;
			for (double X = -W * 0.5 + 1.6; X < W * 0.5 - 1.2; X += 2.7)
			{
				if (F == 0 && FMath::Abs(X - DoorX) < 1.6)
				{
					continue;
				}
				BoxP(ECitySurface::Timber, Local(P, Yaw, X, FaceF), 1.1, 0.14, 1.5, Yaw, BaseZ - 5.0, ECityKind::Detail);
				if (Rng.FRand() < (bShop ? 0.45f : 0.32f))
				{
					BoxP(ECitySurface::GlowWindow, Local(P, Yaw, X, FaceF + StreetSide * 0.04), 0.8, 0.12, 1.2, Yaw, BaseZ + 10.0);
				}
			}
		}
	};

	// Streets on a grid every 50 m (the two avenues through the palace square are wider).
	// Each block between them is ringed with buildings facing its four streets, with a
	// yard in the middle. Buildings facing an avenue or the palace square are shops.
	constexpr double Grid = 50.0;
	auto StreetHalfAt = [](double Line) { return FMath::Abs(Line) < 1.0 ? 9.0 : 5.0; };
	int32 Houses = 0, Shops = 0;
	for (int32 IU = -13; IU < 13; ++IU)
	{
		for (int32 IV = -13; IV < 13; ++IV)
		{
			const double LU0 = IU * Grid, LU1 = LU0 + Grid, LV0 = IV * Grid, LV1 = LV0 + Grid;
			const double CU = (LU0 + LU1) * 0.5, CV = (LV0 + LV1) * 0.5;
			if (FMath::Abs(CU) < SquareHalf && FMath::Abs(CV) < SquareHalf)
			{
				continue; // the palace square
			}
			if (!InsideWalls(CU, CV, -10.0) || Rng.FRand() < 0.05f)
			{
				continue; // outside, or a little open square
			}
			// Block edges (inside the street and a 2 m walk).
			const double U0 = LU0 + StreetHalfAt(LU0) + 2.0, U1 = LU1 - StreetHalfAt(LU1) - 2.0;
			const double V0 = LV0 + StreetHalfAt(LV0) + 2.0, V1 = LV1 - StreetHalfAt(LV1) - 2.0;
			const double D = FMath::Min(11.0, (FMath::Min(U1 - U0, V1 - V0)) * 0.5 - 3.0);
			const double DistC = FMath::Sqrt(CU * CU + CV * CV);
			const bool bStoneTown = DistC < 260.0;
			// The four sides: street line, whether it runs along U, and which way is out.
			struct FSide { double Line; bool bAlongU; double OutSign; };
			const FSide Sides[4] = { { LV0, true, -1.0 }, { LV1, true, 1.0 }, { LU0, false, -1.0 }, { LU1, false, 1.0 } };
			for (const FSide& Side : Sides)
			{
				const bool bAvenue = FMath::Abs(Side.Line) < 1.0;
				// Faces the palace square across the street?
				const double Across = Side.Line + Side.OutSign * Grid * 0.5;
				const bool bFacesSquare = FMath::Abs(Side.Line) < SquareHalf + 1.0 && FMath::Abs(Side.Line) > SquareHalf - 1.0
					&& (Side.bAlongU ? (FMath::Abs(CU) < SquareHalf && FMath::Abs(Across) < SquareHalf) : (FMath::Abs(CV) < SquareHalf && FMath::Abs(Across) < SquareHalf));
				// Run from Start to End along the side, inset at the ends so corners don't overlap.
				const double Start = Side.bAlongU ? U0 : V0 + D;
				const double End = Side.bAlongU ? U1 : V1 - D;
				const double Row = Side.bAlongU ? (Side.OutSign < 0.0 ? V0 + D * 0.5 : V1 - D * 0.5) : (Side.OutSign < 0.0 ? U0 + D * 0.5 : U1 - D * 0.5);
				// Building frame: local X along the run; StreetSide says whether +Y or -Y is the street.
				const double RunYaw = GateYaw + (Side.bAlongU ? 0.0 : 90.0);
				const double StreetSide = Side.bAlongU ? Side.OutSign : -Side.OutSign;
				double At = Start;
				while (At < End - 6.0)
				{
					const double W = FMath::Min(static_cast<double>(Rng.FRandRange(7.f, 12.f)), End - At);
					const double Mid = At + W * 0.5;
					At += W + Rng.FRandRange(0.f, 1.2f);
					const double HU = Side.bAlongU ? Mid : Row, HV = Side.bAlongU ? Row : Mid;
					const FVector P = UV(HU, HV);
					if (!InsideWalls(HU, HV, OuterWallThick + 8.0 + D * 0.7) || IsKeptOut(P, D * 0.7) || NearGate(P, 20.0))
					{
						continue;
					}
					const bool bShop = bAvenue || bFacesSquare || Rng.FRand() < 0.15f;
					const int32 Floors = bStoneTown ? Rng.RandRange(3, 4) : Rng.RandRange(2, 3);
					const double HouseYaw = RunYaw + Rng.FRandRange(-1.f, 1.f);
					House(P, HouseYaw, W - 0.2, D, Floors, StreetSide, bStoneTown, bShop);
					if (bShop && (bFacesSquare || bAvenue))
					{
						// The shopkeeper waits beside the door (the door is at -0.3 W), facing the street.
						const FVector KeeperAt = Local(P, HouseYaw, -(W - 0.2) * 0.3 + 1.5, StreetSide * (D * 0.5 + 1.3));
						ShopFolk.Add({ FVector(KeeperAt.X, KeeperAt.Y, Grd(KeeperAt)), static_cast<float>(HouseYaw + (StreetSide > 0.0 ? 90.0 : -90.0)), snowman_town::EFolk::Shopkeeper });
					}
					++Houses;
					Shops += bShop ? 1 : 0;
				}
			}
		}
	}

	// ---- Street lanterns ---------------------------------------------------------------------------
	// Wrought-iron posts with a curled arm and a hanging glowing crystal, along every street.
	// Each quarter has its own light: amber across most of the city, ember red around the
	// arena, violet near the mage tower, pale moon-white by the cathedral. Lanterns on the
	// avenues and around the palace square also carry a real light; the rest only glow.
	{
		float LanternCd = 600.f;
		FParse::Value(FCommandLine::Get(), TEXT("CityLanternCd="), LanternCd);
		const FVector ArenaQ = UV(-250.0, 250.0), MageQ = UV(-300.0, -250.0), ChurchQ = UV(190.0, -270.0);
		auto QuarterGlow = [&](const FVector& P, FLinearColor& OutLight)
		{
			if (FVector::Dist2D(P, ArenaQ) < 16000.0) { OutLight = FLinearColor(1.f, 0.42f, 0.16f); return ECitySurface::GlowEmber; }
			if (FVector::Dist2D(P, MageQ) < 13000.0) { OutLight = FLinearColor(0.7f, 0.45f, 1.f); return ECitySurface::GlowArcane; }
			if (FVector::Dist2D(P, ChurchQ) < 13000.0) { OutLight = FLinearColor(0.75f, 0.85f, 1.f); return ECitySurface::GlowPale; }
			OutLight = FLinearColor(1.f, 0.68f, 0.36f);
			return ECitySurface::GlowGold;
		};
		auto AddLanternLight = [&](const FVector& At, const FLinearColor& Color, float Cd)
		{
			// Everything is set before the light is registered; no shadows, no volumetric fog.
			UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
			Light->SetupAttachment(RootComponent);
			Light->SetMobility(EComponentMobility::Movable);
			Light->SetCastShadows(false);
			Light->SetVolumetricScatteringIntensity(0.f);
			Light->SetIntensityUnits(ELightUnits::Candelas);
			Light->SetIntensity(0.f);
			Light->SetLightColor(Color);
			Light->SetAttenuationRadius(1800.f);
			Light->SetWorldLocation(At);
			Light->RegisterComponent();
			LanternLights.Add({ Light, Cd });
		};
		// One lantern at ground point P; its arm reaches toward ArmDir (unit, horizontal).
		auto Lantern = [&](const FVector& P, const FVector& ArmDir, bool bLight)
		{
			const double Z = Grd(P);
			const double ArmYaw = FMath::RadiansToDegrees(FMath::Atan2(ArmDir.Y, ArmDir.X));
			FLinearColor LightColor;
			const ECitySurface Glow = QuarterGlow(P, LightColor);
			BoxP(ECitySurface::Stone, P, 0.55, 0.55, 0.7, ArmYaw, Z - 20.0, ECityKind::Detail);
			Cyl(ECitySurface::Iron, P, 0.18, 4.5, Z - 20.0);
			Cone(ECitySurface::Iron, P, 0.35, 0.5, Z + 430.0, ECityKind::Detail);
			const FVector Tip = P + ArmDir * 85.0;
			BoxP(ECitySurface::Iron, P + ArmDir * 42.0, 0.9, 0.07, 0.07, ArmYaw, Z + 410.0, ECityKind::Detail);
			BoxP(ECitySurface::Iron, P + ArmDir * 20.0, 0.5, 0.06, 0.06, ArmYaw, Z + 385.0, ECityKind::Detail);
			Cone(ECitySurface::Iron, Tip, 0.6, 0.3, Z + 385.0, ECityKind::Detail);
			// The crystal: two glowing cones point to point, hanging under the cap.
			Put(ECityShape::Cone, Glow, Tip + FVector(0, 0, Z + 360.0), FRotator::ZeroRotator, FVector(0.6, 0.6, 0.5), ECityKind::Loose);
			Put(ECityShape::Cone, Glow, Tip + FVector(0, 0, Z + 310.0), FRotator(180.0, 0.0, 0.0), FVector(0.6, 0.6, 0.5), ECityKind::Loose);
			// A warm pool of light on the street below: a flattened sphere with a soft
			// radial falloff (PoolMaterial), brightest under the lamp.
			const FVector PoolAt = P + ArmDir * 120.0;
			Put(ECityShape::Sphere, ECitySurface::GlowPool, PoolAt + FVector(0, 0, Grd(PoolAt) + 4.0), FRotator::ZeroRotator, FVector(9.0, 9.0, 0.04), ECityKind::Loose);
			if (bLight)
			{
				AddLanternLight(Tip + FVector(0, 0, Z + 260.0), LightColor, LanternCd);
			}
		};
		auto LanternOk = [&](double U, double V)
		{
			if (FMath::Abs(U) < TerraceHalf + 14.0 && FMath::Abs(V) < TerraceHalf + 14.0)
			{
				return false; // terrace and its stairs
			}
			return InsideWalls(U, V, OuterWallThick + 6.0) && !IsKeptOut(UV(U, V), 2.0) && !NearGate(UV(U, V), 6.0);
		};
		int32 NumLanterns = 0;
		constexpr double Spacing = 24.0;
		for (int32 IL = -13; IL <= 13; ++IL)
		{
			const double Line = IL * Grid;
			const double Off = StreetHalfAt(Line) + 0.6;
			const bool bAvenue = FMath::Abs(Line) < 1.0;
			const bool bSquareEdge = FMath::Abs(FMath::Abs(Line) - SquareHalf) < 1.0;
			for (int32 Dir = 0; Dir < 2; ++Dir) // streets along U, then along V
			{
				int32 N = 0;
				for (double T = -650.0; T <= 650.0; T += Spacing, ++N)
				{
					const double Side = (N % 2 == 0) ? 1.0 : -1.0; // alternate sides of the street
					const double U = Dir == 0 ? T : Line + Side * Off;
					const double V = Dir == 0 ? Line + Side * Off : T;
					if (!LanternOk(U, V))
					{
						continue;
					}
					// The arm reaches out over the street.
					const FVector Arm = (UV(Dir == 0 ? U : Line, Dir == 0 ? Line : V) - UV(U, V)).GetSafeNormal2D();
					const bool bOnSquare = bSquareEdge && FMath::Abs(T) < SquareHalf;
					const bool bLight = (bAvenue || bOnSquare) && N % 3 == 0;
					Lantern(UV(U, V), Arm, bLight);
					++NumLanterns;
				}
			}
		}
		// Rings of lit lanterns around the landmarks of each quarter.
		struct FRingSpot { FVector At; double RadiusM; int32 Count; };
		const FRingSpot LandmarkRings[] = { { ArenaQ, 108.0, 8 }, { MageQ, 30.0, 4 }, { ChurchQ, 52.0, 4 }, { UV(330.0, 0.0), 52.0, 4 } };
		for (const FRingSpot& RS : LandmarkRings)
		{
			for (int32 I = 0; I < RS.Count; ++I)
			{
				const double A = 360.0 * (I + 0.5) / RS.Count;
				const FVector P = PolarAt(RS.At, RS.RadiusM, A);
				Lantern(P, (RS.At - P).GetSafeNormal2D(), true);
				++NumLanterns;
			}
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("City lanterns: %d, %d with lights (%.0f cd)"), NumLanterns, LanternLights.Num(), LanternCd);
	}
	LastNight = -1.f; // the next tick sets every glow and light for the time of day

	// Shopkeepers: every other market stall, and up to 16 shops spread around the
	// palace square and the avenues (each is a full character, so keep the count modest).
	TArray<snowman_town::FFolkSpot> Folk = StallFolk;
	constexpr int32 MaxShopFolk = 16;
	const int32 NumShopFolk = FMath::Min(MaxShopFolk, ShopFolk.Num());
	for (int32 I = 0; I < NumShopFolk; ++I)
	{
		Folk.Add(ShopFolk[(I * ShopFolk.Num()) / NumShopFolk]);
	}
	snowman_town::SpawnFolk(GetWorld(), Folk, 1701);

	// ---- Make the instanced meshes ------------------------------------------------------------
	for (TPair<int32, TArray<FTransform>>& It : Pieces)
	{
		const int32 Kind = It.Key % 4;
		const int32 Surf = (It.Key / 4) % 32;
		const int32 Shape = It.Key / 4 / 32;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Surf])
		{
			ISM->SetMaterial(0, Mats[Surf]);
		}
		const bool bGlow = IsCityGlow(static_cast<ECitySurface>(Surf));
		if (Kind == static_cast<int32>(ECityKind::Solid))
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCollisionProfileName(TEXT("BlockAll"));
		}
		else
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (Kind == static_cast<int32>(ECityKind::Detail))
		{
			ISM->SetCullDistances(0, 45000);
		}
		ISM->SetCastShadow(!bGlow);
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Parts.Add(ISM);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("City built: %d buildings (%d shops), %d braziers, %d sparring rings, %d mesh groups"), Houses, Shops, BrazierSpots.Num(), SparringRings.Num(), Parts.Num());
}

void ASnowmanCity::UpdateGlow(float Night)
{
	LastNight = Night;
	if (WindowGlow) { WindowGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.2f, 1.25f, 0.5f) * (0.06f + 0.94f * Night)); }
	if (ArcaneGlow) { ArcaneGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.3f, 0.55f, 2.8f) * (0.3f + 0.7f * Night)); }
	if (WaterGlow) { WaterGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.4f, 0.55f) * (0.4f + 0.6f * Night)); }
	const float Lantern = 0.12f + 0.88f * Night;
	// Lamp heads are bright enough to bloom; pools and halos are faint additive washes.
	if (GoldGlow) { GoldGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(14.f, 7.5f, 2.6f) * Lantern); }
	if (PaleGlow) { PaleGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(7.f, 9.f, 12.f) * Lantern); }
	if (EmberGlow) { EmberGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(15.f, 4.5f, 1.f) * Lantern); }
	if (PoolGlow) { PoolGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.32f, 0.13f, 0.03f) * Night); }
	const float LightScale = 0.05f + 0.95f * Night;
	for (FLanternLight& L : LanternLights)
	{
		if (L.Light)
		{
			L.Light->SetIntensity(L.Base * LightScale);
		}
	}
}

void ASnowmanCity::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Night = WeatherRef.IsValid() ? WeatherRef->GetNightAmount() : 0.f;
	if (FMath::Abs(Night - LastNight) > 0.02f)
	{
		UpdateGlow(Night);
	}
}

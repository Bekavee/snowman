#include "SnowmanCity.h"

#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class ECityShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };

enum class ECitySurface : uint8
{
	Stone, Plaster, Roof, Wood, Cobble, Slate, Timber, Marble, Sandstone,
	ClothRed, ClothBlue, ClothGreen, Iron,
	GlowWindow, GlowArcane, GlowWater,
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
};
static_assert(UE_ARRAY_COUNT(CitySurfaces) == static_cast<int32>(ECitySurface::Count), "one entry per surface");

bool IsCityGlow(ECitySurface S)
{
	return S == ECitySurface::GlowWindow || S == ECitySurface::GlowArcane || S == ECitySurface::GlowWater;
}

int32 CityPieceKey(ECityShape Shape, ECitySurface Surf, ECityKind Kind)
{
	return (static_cast<int32>(Shape) * 32 + static_cast<int32>(Surf)) * 4 + static_cast<int32>(Kind);
}

// City plan (meters). Angles are relative to the main gate's direction.
constexpr double OuterWallR = 620.0, OuterWallThick = 5.0, OuterWallH = 16.0;
constexpr double InnerWallR = 260.0, InnerWallThick = 4.0, InnerWallH = 12.0;
constexpr double PlazaR = 112.0;
constexpr double ArenaFloorR = 30.0, ArenaOuterR = 52.0;
constexpr double AvenueHalf = 13.0, StreetHalf = 6.5, AlleyHalf = 4.0;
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
	// Ground point at RM meters from the city center, RelDeg degrees from the main gate's direction.
	auto Polar = [&Center, GateYaw](double RM, double RelDeg)
	{
		const double A = FMath::DegreesToRadians(GateYaw + RelDeg);
		return FVector(Center.X + FMath::Cos(A) * RM * 100.0, Center.Y + FMath::Sin(A) * RM * 100.0, 0.0);
	};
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
	auto Tower = [&](const FVector& P, double Dia, double H, ECitySurface RoofSurf)
	{
		const double Z0 = Grd(P) - 80.0;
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
	// Streets: 8 radial streets (the main avenue toward the gate is wide), plus
	// alleys halfway between them in the lower town.
	auto OnStreet = [](double RM, double RelDeg, double PadM)
	{
		for (int32 K = 0; K < 16; ++K)
		{
			const bool bAlley = (K & 1) != 0;
			if (bAlley && RM < InnerWallR + 6.0)
			{
				continue;
			}
			const double Half = K == 0 ? AvenueHalf : (bAlley ? AlleyHalf : StreetHalf);
			const double Off = FMath::DegreesToRadians(FMath::UnwindDegrees(RelDeg - K * 22.5));
			if (FMath::Abs(FMath::Sin(Off) * RM) < Half + PadM && FMath::Cos(Off) > 0.0)
			{
				return true;
			}
		}
		return false;
	};

	// ---- Outer wall with four gatehouses -------------------------------------------------
	const double GateRel[4] = { 0.0, 90.0, 180.0, 270.0 };
	const double GateHalf[4] = { 16.0, 10.0, 10.0, 10.0 };
	auto NearGate = [&](double RM, double RelDeg, double PadM)
	{
		for (int32 G = 0; G < 4; ++G)
		{
			const double Off = FMath::DegreesToRadians(FMath::UnwindDegrees(RelDeg - GateRel[G]));
			if (FMath::Abs(FMath::Sin(Off) * RM) < GateHalf[G] + PadM && FMath::Cos(Off) > 0.0)
			{
				return true;
			}
		}
		return false;
	};
	{
		const int32 NumSegs = FMath::RoundToInt(2.0 * PI * OuterWallR / 8.0);
		const double Len = 2.0 * PI * OuterWallR / NumSegs;
		for (int32 I = 0; I < NumSegs; ++I)
		{
			const double Rel = 360.0 * I / NumSegs;
			if (NearGate(OuterWallR, Rel, Len * 0.5))
			{
				continue;
			}
			const FVector P = Polar(OuterWallR, Rel);
			GBox(ECitySurface::Stone, P, OuterWallThick, Len * 1.04, OuterWallH, GateYaw + Rel);
			const double TopZ = Grd(P) + OuterWallH * 100.0;
			BoxP(ECitySurface::Stone, Polar(OuterWallR + OuterWallThick * 0.5 - 0.5, Rel), 1.0, Len * 0.45, 1.8, GateYaw + Rel, TopZ);
			BoxP(ECitySurface::Stone, Polar(OuterWallR - OuterWallThick * 0.5 + 0.4, Rel), 0.8, Len * 1.04, 1.0, GateYaw + Rel, TopZ, ECityKind::Loose);
		}
		for (int32 I = 0; I < 36; ++I)
		{
			const double Rel = 5.0 + I * 10.0;
			if (!NearGate(OuterWallR, Rel, 14.0))
			{
				Tower(Polar(OuterWallR, Rel), 12.0, 26.0, ECitySurface::Slate);
			}
		}
		for (int32 G = 0; G < 4; ++G)
		{
			const double Yaw = GateYaw + GateRel[G];
			const FVector Mid = Polar(OuterWallR, GateRel[G]);
			const FVector Tan = FRotator(0.0, Yaw + 90.0, 0.0).Vector();
			const FVector Out = FRotator(0.0, Yaw, 0.0).Vector();
			const double TowerDia = G == 0 ? 17.0 : 14.0, TowerH = G == 0 ? 36.0 : 30.0;
			for (int32 S = -1; S <= 1; S += 2)
			{
				const FVector TP = Mid + Tan * S * (GateHalf[G] + TowerDia * 0.5 - 1.0) * 100.0;
				Tower(TP, TowerDia, TowerH, ECitySurface::Slate);
				Banner(TP + Out * (TowerDia * 50.0 + 15.0), Yaw, Grd(TP) + (TowerH - 4.0) * 100.0, G == 0 ? ECitySurface::ClothRed : ECitySurface::ClothBlue, 9.0);
			}
			const double G0 = Grd(Mid);
			// Gate arch: lintel block, a raised portcullis and a parapet over it.
			BoxP(ECitySurface::Stone, Mid, OuterWallThick + 3.0, GateHalf[G] * 2.0 + 4.0, 7.0, Yaw, G0 + 1300.0);
			BoxP(ECitySurface::Iron, Mid + Out * 120.0, 0.4, GateHalf[G] * 2.0, 3.0, Yaw, G0 + 1000.0, ECityKind::Loose);
			BoxP(ECitySurface::Stone, Mid, OuterWallThick + 3.0, GateHalf[G] * 2.0 + 4.0, 1.8, Yaw, G0 + 2000.0);
			// Braziers just inside the gate.
			for (int32 S = -1; S <= 1; S += 2)
			{
				Brazier(Polar(OuterWallR - 14.0, GateRel[G]) + Tan * S * (GateHalf[G] - 2.0) * 100.0, 0.0);
			}
		}
	}

	// ---- Castle at the back of the upper town ------------------------------------------
	{
		const double Rel = 180.0, Yaw = GateYaw + Rel; // local +X points away from the plaza
		const FVector O = Polar(205.0, Rel);
		KeepOut(O, 82.0);
		constexpr double Half = 52.0, WallH = 18.0;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const double SideYaw = Yaw + Side * 90.0;
			const int32 N = 13;
			for (int32 I = 0; I < N; ++I)
			{
				const double T = -Half + (I + 0.5) * (2.0 * Half / N);
				if (Side == 2 && FMath::Abs(T) < 7.0)
				{
					continue; // gate toward the plaza
				}
				const FVector P = Local(O, SideYaw, Half, T);
				GBox(ECitySurface::Stone, P, 4.0, 2.0 * Half / N * 1.04, WallH, SideYaw);
				BoxP(ECitySurface::Stone, Local(O, SideYaw, Half + 1.5, T), 1.0, 3.6, 1.8, SideYaw, Grd(P) + WallH * 100.0);
			}
			Tower(Local(O, SideYaw, Half, Half), 15.0, 34.0, ECitySurface::Slate);
		}
		const FVector GateAt = Local(O, Yaw, -Half, 0.0);
		BoxP(ECitySurface::Stone, GateAt, 7.0, 18.0, 6.0, Yaw, Grd(GateAt) + 1000.0);
		for (int32 S = -1; S <= 1; S += 2)
		{
			Tower(Local(O, Yaw, -Half - 2.0, S * 10.5), 10.0, 26.0, ECitySurface::Slate);
			Brazier(Local(O, Yaw, -Half - 9.0, S * 8.0), 0.0);
			Banner(Local(O, Yaw, -Half - 2.2, S * 4.0), Yaw + 180.0, Grd(GateAt) + 1650.0, ECitySurface::ClothRed, 6.0);
		}
		// Great hall with a steep slate roof and lit windows.
		const FVector Hall = Local(O, Yaw, 8.0, 0.0);
		GBox(ECitySurface::Stone, Hall, 40.0, 30.0, 24.0, Yaw);
		Roof(ECitySurface::Slate, Hall, 42.0, 32.0, Grd(Hall) + 2400.0, Yaw);
		for (int32 I = 0; I < 6; ++I)
		{
			for (int32 S = -1; S <= 1; S += 2)
			{
				BoxP(ECitySurface::GlowWindow, Local(O, Yaw, -10.0 + I * 7.0, S * 15.08), 1.3, 0.15, 5.0, Yaw, Grd(Hall) + 1200.0);
			}
		}
		// Great tower behind the hall: the tallest thing in the city.
		const FVector GreatT = Local(O, Yaw, 36.0, 0.0);
		Tower(GreatT, 24.0, 78.0, ECitySurface::Slate);
		for (int32 H = 0; H < 4; ++H)
		{
			for (int32 I = 0; I < 8; ++I)
			{
				const double A = I * 45.0 + H * 22.5;
				BoxP(ECitySurface::GlowWindow, GreatT + FRotator(0.0, A, 0.0).RotateVector(FVector(1203.0, 0.0, 0.0)), 0.15, 1.0, 2.6, A, Grd(GreatT) + (30.0 + H * 12.0) * 100.0);
			}
		}
		for (int32 S = -1; S <= 1; S += 2)
		{
			Tower(Local(O, Yaw, -12.0, S * 17.0), 9.0, 46.0, ECitySurface::Slate);
			Tower(Local(O, Yaw, 28.0, S * 17.0), 9.0, 40.0, ECitySurface::Slate);
		}
	}

	// ---- Cathedral ------------------------------------------------------------------------
	{
		const double Rel = 112.5;
		const FVector O = Polar(188.0, Rel);
		const double Yaw = GateYaw + Rel + 180.0; // local +X faces the plaza (the front)
		KeepOut(O, 50.0);
		const double G0 = Grd(O);
		GBox(ECitySurface::Stone, O, 64.0, 36.0, 14.0, Yaw);                     // aisles
		Roof(ECitySurface::Slate, O, 64.0, 38.0, G0 + 1400.0, Yaw);
		GBox(ECitySurface::Stone, O, 70.0, 22.0, 28.0, Yaw);                     // nave
		Roof(ECitySurface::Slate, O, 71.0, 24.0, G0 + 2800.0, Yaw);
		const FVector Tr = Local(O, Yaw, -12.0, 0.0);                        // transept
		GBox(ECitySurface::Stone, Tr, 20.0, 54.0, 25.0, Yaw);
		Roof(ECitySurface::Slate, Tr, 55.0, 21.0, G0 + 2500.0, Yaw + 90.0);
		const FVector Apse = Local(O, Yaw, -35.0, 0.0);
		Cyl(ECitySurface::Stone, Apse, 22.0, 24.0, G0 - 80.0);
		Cone(ECitySurface::Slate, Apse, 24.0, 12.0, G0 + 2320.0);
		// Twin spires on the front.
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector Sp = Local(O, Yaw, 32.0, S * 13.0);
			GBox(ECitySurface::Stone, Sp, 11.0, 11.0, 50.0, Yaw);
			Cone(ECitySurface::Slate, Sp, 13.0, 28.0, G0 + 5000.0);
			BoxP(ECitySurface::GlowWindow, Local(O, Yaw, 37.6, S * 13.0), 0.2, 1.6, 6.0, Yaw, G0 + 3400.0);
		}
		// Rose window and front door.
		Put(ECityShape::Cylinder, ECitySurface::GlowWindow, Local(O, Yaw, 35.1, 0.0) + FVector(0, 0, G0 + 1900.0), FRotator(90.0, Yaw, 0.0), FVector(8.0, 8.0, 0.25), ECityKind::Loose);
		BoxP(ECitySurface::Wood, Local(O, Yaw, 35.1, 0.0), 0.4, 5.0, 8.0, Yaw, G0, ECityKind::Loose);
		// Tall clerestory windows and buttresses down both sides.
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

	// ---- Mage tower -----------------------------------------------------------------------
	{
		const double Rel = 247.5;
		const FVector O = Polar(182.0, Rel);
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

	// ---- Central plaza, the Grand Arena and the sparring rings -----------------------------
	{
		KeepOut(Center, PlazaR);
		const double G0 = Grd(Center);
		ArenaCenter = FVector(Center.X, Center.Y, G0 + 40.0);
		Cyl(ECitySurface::Cobble, Center, PlazaR * 2.0, 0.9, G0 - 80.0);
		Cyl(ECitySurface::Sandstone, Center, ArenaFloorR * 2.0, 0.3, G0 + 10.0);
		auto ArenaRing = [&](double RM, double Thick, double H, double BottomZ, int32 NumSegs, bool bEntranceGaps, ECitySurface Surf, ECityKind Kind)
		{
			const double Len = 2.0 * PI * RM / NumSegs;
			for (int32 I = 0; I < NumSegs; ++I)
			{
				const double Rel = 360.0 * I / NumSegs;
				if (bEntranceGaps)
				{
					const double Off = FMath::DegreesToRadians(Rel);
					if (FMath::Abs(FMath::Sin(Off) * RM) < 4.5 + Len * 0.5)
					{
						continue; // entrances on the gate side and the castle side
					}
				}
				BoxP(Surf, Polar(RM, Rel), Thick, Len * 1.05, H, GateYaw + Rel, BottomZ, Kind);
			}
		};
		// Podium wall, eight tiers of stone seating, the back wall, then the arcade.
		ArenaRing(ArenaFloorR + 1.0, 1.4, 3.2 + 0.8, G0 - 80.0, 64, true, ECitySurface::Stone, ECityKind::Solid);
		for (int32 T = 0; T < 8; ++T)
		{
			ArenaRing(ArenaFloorR + 3.0 + T * 2.1, 2.3, 3.2 + (T + 1) * 1.5 + 0.8, G0 - 80.0, 64, true, ECitySurface::Stone, ECityKind::Solid);
		}
		ArenaRing(ArenaOuterR - 1.4, 1.0, 16.3, G0 - 80.0, 72, true, ECitySurface::Stone, ECityKind::Solid);
		{
			const int32 Piers = 56;
			for (int32 I = 0; I < Piers; ++I)
			{
				const double Rel = 360.0 * (I + 0.5) / Piers;
				if (FMath::Abs(FMath::Sin(FMath::DegreesToRadians(Rel)) * ArenaOuterR) < 4.5)
				{
					continue; // the two grand entrances
				}
				GBox(ECitySurface::Stone, Polar(ArenaOuterR, Rel), 2.4, 2.6, 22.0, GateYaw + Rel);
			}
			ArenaRing(ArenaOuterR, 2.6, 1.3, G0 + 750.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
			ArenaRing(ArenaOuterR, 2.6, 1.3, G0 + 1500.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
			ArenaRing(ArenaOuterR, 3.4, 1.6, G0 + 2200.0, Piers, false, ECitySurface::Stone, ECityKind::Solid);
			for (int32 I = 0; I < 12; ++I)
			{
				const double Rel = 15.0 + I * 30.0;
				const FVector P = Polar(ArenaOuterR + 0.6, Rel);
				Cyl(ECitySurface::Iron, P, 0.3, 9.0, G0 + 2380.0, ECityKind::Detail);
				BoxP(I % 2 ? ECitySurface::ClothBlue : ECitySurface::ClothRed, Polar(ArenaOuterR + 0.6, Rel) + FRotator(0.0, GateYaw + Rel + 90.0, 0.0).Vector() * 130.0, 2.4, 0.1, 4.0, GateYaw + Rel + 90.0, G0 + 2850.0, ECityKind::Loose);
			}
		}
		for (int32 I = 0; I < 6; ++I)
		{
			Brazier(Polar(ArenaFloorR + 1.0, 30.0 + I * 60.0), 3.2);
		}
		for (int32 S = 0; S < 2; ++S)
		{
			for (int32 T = -1; T <= 1; T += 2)
			{
				Brazier(Polar(ArenaOuterR + 5.0, S * 180.0 + T * 8.0), 0.0);
			}
		}
		// Open sparring rings for player duels around the plaza.
		for (int32 I = 0; I < 6; ++I)
		{
			const double Rel = 30.0 + I * 60.0;
			const FVector P = Polar(88.0, Rel);
			const double Z = Grd(P);
			Cyl(ECitySurface::Sandstone, P, 18.0, 1.2, Z - 80.0);
			Cyl(ECitySurface::Stone, P, 19.0, 1.1, Z - 80.0);
			SparringRings.Add(FVector(P.X, P.Y, Z + 40.0));
			for (int32 K = 0; K < 12; ++K)
			{
				if (K == 0)
				{
					continue; // way in, facing the arena
				}
				const double A = GateYaw + Rel + 180.0 + K * 30.0;
				GBox(ECitySurface::Stone, P + FRotator(0.0, A, 0.0).RotateVector(FVector(980.0, 0.0, 0.0)), 0.7, 0.7, 1.3, A);
			}
			Brazier(Polar(100.0, Rel), 0.0);
		}
	}

	// ---- Market square on the main avenue ---------------------------------------------------
	{
		const FVector O = Polar(385.0, 0.0);
		const double Yaw = GateYaw; // local X runs along the avenue, out toward the gate
		KeepOut(O, 60.0);
		KeepOut(Local(O, Yaw, -58.0, 30.0), 18.0);
		const double G0 = Grd(O);
		BoxP(ECitySurface::Cobble, O, 92.0, 74.0, 0.9, Yaw, G0 - 70.0);
		const ECitySurface Cloths[3] = { ECitySurface::ClothRed, ECitySurface::ClothBlue, ECitySurface::ClothGreen };
		for (int32 IX = 0; IX < 7; ++IX)
		{
			for (int32 IY = 0; IY < 4; ++IY)
			{
				const double LX = -36.0 + IX * 12.0;
				const double LY = (IY < 2 ? -1.0 : 1.0) * (IY % 2 == 0 ? 19.0 : 30.0);
				const double Face = LY < 0.0 ? 1.0 : -1.0; // counters face the avenue
				const FVector P = Local(O, Yaw, LX, LY);
				const double Z = Grd(P);
				for (int32 C = 0; C < 4; ++C)
				{
					const FVector Post = Local(O, Yaw, LX + ((C & 1) ? 1.8 : -1.8), LY + ((C & 2) ? 1.3 : -1.3));
					BoxP(ECitySurface::Timber, Post, 0.22, 0.22, 2.9, Yaw, Z - 30.0, ECityKind::Detail);
				}
				BoxP(ECitySurface::Wood, Local(O, Yaw, LX, LY + Face * 0.9), 3.4, 1.0, 1.05, Yaw, Z - 20.0);
				Put(ECityShape::Cube, Cloths[Rng.RandRange(0, 2)], Local(O, Yaw, LX, LY) + FVector(0, 0, Z + 280.0), FRotator(0.0, Yaw, 10.0 * Face), FVector(4.2, 3.4, 0.12), ECityKind::Loose);
				for (int32 K = 0; K < 3; ++K)
				{
					if (Rng.FRand() < 0.5f)
					{
						BoxP(ECitySurface::Wood, Local(O, Yaw, LX + Rng.FRandRange(-1.5f, 1.5f), LY - Face * Rng.FRandRange(0.f, 1.f)), 0.7, 0.7, 0.6, Yaw + Rng.FRandRange(0.f, 40.f), Z - 10.0, ECityKind::Detail);
					}
					else
					{
						Cyl(ECitySurface::Wood, Local(O, Yaw, LX + Rng.FRandRange(-1.5f, 1.5f), LY - Face * Rng.FRandRange(0.f, 1.f)), 0.7, 1.0, Z - 10.0, ECityKind::Detail);
					}
				}
			}
		}
		for (int32 C = 0; C < 4; ++C)
		{
			Brazier(Local(O, Yaw, (C & 1) ? 43.0 : -43.0, (C & 2) ? 34.0 : -34.0), 0.0);
		}
		// Covered market hall at the inner end.
		const FVector HallAt = Local(O, Yaw, -58.0, 30.0);
		GBox(ECitySurface::Stone, HallAt, 18.0, 26.0, 10.0, Yaw);
		Roof(ECitySurface::Roof, HallAt, 27.0, 19.0, Grd(HallAt) + 1000.0, Yaw + 90.0);
	}

	// ---- Fountain park -----------------------------------------------------------------------
	{
		const FVector O = Polar(410.0, 67.5);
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
		for (int32 I = 0; I < 4; ++I)
		{
			const double A = I * 90.0;
			const FVector P = O + FRotator(0.0, A, 0.0).RotateVector(FVector(2300.0, 0.0, 0.0));
			GBox(ECitySurface::Stone, P, 2.2, 2.2, 2.4, A);
			Cyl(ECitySurface::Marble, P, 1.2, 2.6, Grd(P) + 240.0);
			Put(ECityShape::Sphere, ECitySurface::Marble, P + FVector(0, 0, Grd(P) + 560.0), FRotator::ZeroRotator, FVector(0.9, 0.9, 0.9), ECityKind::Solid);
		}
	}

	// ---- Inner wall around the upper town ---------------------------------------------------
	{
		const int32 NumSegs = FMath::RoundToInt(2.0 * PI * InnerWallR / 7.0);
		const double Len = 2.0 * PI * InnerWallR / NumSegs;
		for (int32 I = 0; I < NumSegs; ++I)
		{
			const double Rel = 360.0 * I / NumSegs;
			const FVector P = Polar(InnerWallR, Rel);
			if (OnStreet(InnerWallR, Rel, 1.5 + Len * 0.5) || IsKeptOut(P, 0.0))
			{
				continue;
			}
			GBox(ECitySurface::Stone, P, InnerWallThick, Len * 1.04, InnerWallH, GateYaw + Rel);
			BoxP(ECitySurface::Stone, Polar(InnerWallR + InnerWallThick * 0.5 - 0.5, Rel), 1.0, Len * 0.45, 1.6, GateYaw + Rel, Grd(P) + InnerWallH * 100.0);
		}
		for (int32 K = 0; K < 8; ++K)
		{
			for (int32 S = -1; S <= 1; S += 2)
			{
				// A tower each side of every street gate.
				const double Half = K == 0 ? AvenueHalf : StreetHalf;
				const double Rel = K * 45.0 + S * FMath::RadiansToDegrees((Half + 6.0) / InnerWallR);
				const FVector P = Polar(InnerWallR, Rel);
				if (!IsKeptOut(P, 4.0))
				{
					Tower(P, 9.0, 19.0, ECitySurface::Slate);
				}
			}
		}
	}

	// ---- Houses ------------------------------------------------------------------------------
	// One house: a stone ground floor, timber-framed plaster upper floors that
	// jut out a little, a steep gable roof, a door and windows on the street
	// side (+Y or -Y in its own frame), some lit at night.
	auto House = [&](const FVector& P, double Yaw, double W, double D, int32 Floors, double StreetSide, bool bUpperTown)
	{
		const double Z0 = Grd(P);
		constexpr double GroundH = 3.6, FloorH = 3.2;
		const double UpperH = (Floors - 1) * FloorH;
		const double TopZ = Z0 + (GroundH + UpperH) * 100.0;
		const bool bStone = bUpperTown ? Rng.FRand() < 0.6f : Rng.FRand() < 0.15f;
		GBox(ECitySurface::Stone, P, W, D, GroundH, Yaw);
		const double UW = W + 0.7, UD = D + 0.7;
		if (Floors > 1)
		{
			BoxP(bStone ? ECitySurface::Stone : ECitySurface::Plaster, P, UW, UD, UpperH, Yaw, Z0 + GroundH * 100.0);
			if (!bStone)
			{
				// Timber frame: floor beams, corner posts and studs on the street face.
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
		const ECitySurface RoofSurf = bUpperTown ? ECitySurface::Slate : (Rng.FRand() < 0.55f ? ECitySurface::Roof : ECitySurface::Slate);
		Roof(RoofSurf, P, UW + 0.8, UD + 0.8, TopZ, Yaw);
		if (Rng.FRand() < 0.4f)
		{
			const double CX = Rng.FRandRange(-0.35f, 0.35f) * W;
			BoxP(ECitySurface::Stone, Local(P, Yaw, CX, -StreetSide * D * 0.2), 1.1, 1.1, D * 0.5 + 1.8, Yaw, TopZ - 50.0);
		}
		// Door and windows on the street face.
		const double FaceY = StreetSide * (D * 0.5 + 0.08);
		const double DoorX = Rng.FRandRange(-0.3f, 0.3f) * W;
		BoxP(ECitySurface::Wood, Local(P, Yaw, DoorX, FaceY), 1.4, 0.2, 2.5, Yaw, Z0, ECityKind::Detail);
		for (int32 F = 0; F < Floors; ++F)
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
				if (Rng.FRand() < 0.32f)
				{
					BoxP(ECitySurface::GlowWindow, Local(P, Yaw, X, FaceF + StreetSide * 0.04), 0.8, 0.12, 1.2, Yaw, BaseZ + 10.0);
				}
			}
		}
	};

	struct FBand { double R0, R1; };
	const FBand Bands[] = {
		{ PlazaR + 6.0, 168.0 }, { 168.0, 218.0 }, { 218.0, InnerWallR - 4.0 },
		{ InnerWallR + 6.0, 314.0 }, { 314.0, 362.0 }, { 362.0, 410.0 }, { 410.0, 458.0 },
		{ 458.0, 506.0 }, { 506.0, 554.0 }, { 554.0, OuterWallR - 8.0 },
	};
	int32 Houses = 0;
	for (const FBand& B : Bands)
	{
		const bool bUpperTown = B.R1 <= InnerWallR;
		const double Avail = B.R1 - B.R0 - 8.0; // a 4 m lane along each ring street
		const int32 Rows = Avail >= 20.0 ? 2 : 1;
		for (int32 Row = 0; Row < Rows; ++Row)
		{
			const double MaxD = FMath::Min(12.0, Rows == 2 ? Avail * 0.5 - 2.0 : Avail);
			// Row 0 lines the inner street (front faces the center, +Y); row 1 the outer one.
			const double StreetSide = Row == 0 ? 1.0 : -1.0;
			const double RowR = Row == 0 ? B.R0 + 4.0 + MaxD * 0.5 : B.R1 - 4.0 - MaxD * 0.5;
			double Arc = Rng.FRandRange(0.f, 10.f);
			const double Circ = 2.0 * PI * RowR;
			while (Arc < Circ - 6.0)
			{
				const double W = Rng.FRandRange(8.f, 13.f);
				const double Gap = Rng.FRandRange(0.5f, 2.5f);
				const double Rel = (Arc + W * 0.5) / RowR * 180.0 / PI;
				Arc += W + Gap;
				const double D = FMath::Max(7.0, MaxD - Rng.FRandRange(0.f, 3.f));
				const double R = RowR + (Row == 0 ? (D - MaxD) * 0.5 : (MaxD - D) * 0.5) + Rng.FRandRange(-0.8f, 0.8f);
				const FVector P = Polar(R, Rel);
				if (OnStreet(R, Rel, W * 0.5 + 1.0) || NearGate(R, Rel, W * 0.5 + 6.0) || IsKeptOut(P, FMath::Max(W, D) * 0.6) || Rng.FRand() < 0.05f)
				{
					continue;
				}
				const int32 Floors = bUpperTown ? Rng.RandRange(3, 4) : (R > 540.0 ? Rng.RandRange(2, 3) : Rng.RandRange(2, 4));
				House(P, GateYaw + Rel + 90.0 + Rng.FRandRange(-2.5f, 2.5f), W, D, Floors, StreetSide, bUpperTown);
				++Houses;
			}
		}
	}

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
	UE_LOG(LogSnowmanWorld, Log, TEXT("City built: %d houses, %d braziers, %d sparring rings, %d mesh groups"), Houses, BrazierSpots.Num(), SparringRings.Num(), Parts.Num());
}

void ASnowmanCity::UpdateGlow(float Night)
{
	LastNight = Night;
	if (WindowGlow) { WindowGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.2f, 1.25f, 0.5f) * (0.06f + 0.94f * Night)); }
	if (ArcaneGlow) { ArcaneGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.3f, 0.55f, 2.8f) * (0.3f + 0.7f * Night)); }
	if (WaterGlow) { WaterGlow->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.08f, 0.4f, 0.55f) * (0.4f + 0.6f * Night)); }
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

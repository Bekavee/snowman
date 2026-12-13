#include "SnowmanElfVillage.h"

#include "SnowmanTerrain.h"
#include "SnowmanWeather.h"
#include "SnowmanTownsfolk.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
enum class EElfShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };
enum class EElfSurface : uint8 { Marble, Bark, Wood, Slate, Cobble, Timber, Leaf, LeafGold, Plaster, Count };
enum class EElfGlow : uint8 { Gold, Teal, Water, Count };

struct FElfSurfaceInfo
{
	const TCHAR* Slot; // empty = tint only
	float Tile;
	FLinearColor Tint;
	bool bCollide;
};
const FElfSurfaceInfo ElfSurfaces[] = {
	{ TEXT("marble"), 300.f, FLinearColor(0.62f, 0.60f, 0.55f), true },
	{ TEXT("bark"), 400.f, FLinearColor(0.20f, 0.16f, 0.12f), true },
	{ TEXT("wood"), 200.f, FLinearColor(0.36f, 0.26f, 0.17f), true },
	{ TEXT("slate"), 250.f, FLinearColor(0.20f, 0.22f, 0.25f), true },
	{ TEXT("cobble"), 300.f, FLinearColor(0.45f, 0.43f, 0.40f), true },
	{ TEXT("timber"), 200.f, FLinearColor(0.20f, 0.14f, 0.10f), true },
	{ TEXT(""), 400.f, FLinearColor(0.05f, 0.13f, 0.045f), false },
	{ TEXT(""), 400.f, FLinearColor(0.32f, 0.20f, 0.035f), false },
	{ TEXT("plaster"), 300.f, FLinearColor(0.50f, 0.45f, 0.36f), true },
};
static_assert(UE_ARRAY_COUNT(ElfSurfaces) == static_cast<int32>(EElfSurface::Count), "one entry per surface");

const FLinearColor ElfGoldLight(1.f, 0.72f, 0.38f);
const FLinearColor ElfTealLight(0.35f, 0.95f, 1.f);

// Tilt the Z axis of a shape toward compass yaw YawDeg by TiltDeg from vertical.
FRotator ElfTilted(double YawDeg, double TiltDeg)
{
	return FRotator(-TiltDeg, YawDeg, 0.0);
}
FVector ElfDir(double YawDeg)
{
	const double A = FMath::DegreesToRadians(YawDeg);
	return FVector(FMath::Cos(A), FMath::Sin(A), 0.0);
}
} // namespace

ASnowmanElfVillage::ASnowmanElfVillage()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanElfVillage::AddLight(const FVector& At, const FLinearColor& Color, float Candelas, float Radius)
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
	Light->SetAttenuationRadius(Radius);
	Light->SetWorldLocation(At);
	Light->RegisterComponent();
	// -ElfLightScale=N multiplies every village light (default 2) for tuning on the PC.
	static float Scale = -1.f;
	if (Scale < 0.f)
	{
		Scale = 2.f;
		FParse::Value(FCommandLine::Get(), TEXT("ElfLightScale="), Scale);
	}
	VillageLights.Add({ Light, Candelas * Scale });
}

void ASnowmanElfVillage::Build(const ASnowmanTerrain& Terrain, ASnowmanWeather* InWeather)
{
	WeatherRef = InWeather;

	UStaticMesh* Meshes[static_cast<int32>(EElfShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
	};

	// Textured, lit surfaces.
	UMaterialInstanceDynamic* Mats[static_cast<int32>(EElfSurface::Count)] = {};
	if (UMaterialInterface* Base = snowman_world::BuildingMaterial())
	{
		for (int32 I = 0; I < static_cast<int32>(EElfSurface::Count); ++I)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Tint"), ElfSurfaces[I].Tint);
			M->SetScalarParameterValue(TEXT("Tile"), ElfSurfaces[I].Tile);
			float Avg = 0.18f;
			UTexture2D* Tex = ElfSurfaces[I].Slot[0] != 0 ? snowman_world::LoadWorldTexture(ElfSurfaces[I].Slot, Avg) : nullptr;
			if (Tex)
			{
				M->SetTextureParameterValue(TEXT("Tex"), Tex);
				M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
				// Keep the texture's own brightness near the tint's.
				const FLinearColor& T = ElfSurfaces[I].Tint;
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
	// Glowing surfaces (unlit additive).
	if (UMaterialInterface* Glow = snowman_world::BeamMaterial())
	{
		GoldGlowMat = UMaterialInstanceDynamic::Create(Glow, this);
		TealGlowMat = UMaterialInstanceDynamic::Create(Glow, this);
		WaterGlowMat = UMaterialInstanceDynamic::Create(Glow, this);
	}

	TMap<int32, TArray<FTransform>> Pieces; // key = shape * 16 + surface
	TMap<int32, TArray<FTransform>> Glows;  // key = shape * 16 + glow
	auto Add = [&Pieces](EElfShape Shape, EElfSurface Surf, const FTransform& Xf)
	{
		Pieces.FindOrAdd(static_cast<int32>(Shape) * 16 + static_cast<int32>(Surf)).Add(Xf);
	};
	auto AddGlow = [&Glows](EElfShape Shape, EElfGlow Kind, const FTransform& Xf)
	{
		Glows.FindOrAdd(static_cast<int32>(Shape) * 16 + static_cast<int32>(Kind)).Add(Xf);
	};

	const FVector2D VM = Center();
	const FVector VC(VM.X * 100.0, VM.Y * 100.0, 0.0);
	auto Ground = [&Terrain](double XCm, double YCm) { return static_cast<double>(Terrain.GroundZ(XCm, YCm)); };
	// A point RM meters from the village center toward compass yaw AngDeg (Z = 0).
	auto Polar = [&VC](double RM, double AngDeg) { return VC + ElfDir(AngDeg) * RM * 100.0; };
	auto OnGround = [&Ground](FVector P, double LiftM = 0.0)
	{
		P.Z = Ground(P.X, P.Y) + LiftM * 100.0;
		return P;
	};
	// Box W x D x H meters whose base sits at P (cm, Z included), rotated by Yaw.
	auto BoxAt = [&Add](EElfSurface Surf, const FVector& P, double W, double D, double H, double Yaw)
	{
		Add(EElfShape::Cube, Surf, FTransform(FRotator(0.0, Yaw, 0.0), P + FVector(0, 0, H * 50.0), FVector(W, D, H)));
	};
	// Upright cylinder of diameter Dia and height H meters whose base sits at P.
	auto CylAt = [&Add](EElfSurface Surf, const FVector& P, double Dia, double H)
	{
		Add(EElfShape::Cylinder, Surf, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, H * 50.0), FVector(Dia, Dia, H)));
	};
	// A box spanning from A to B (cm) with cross-section W x T meters.
	auto Beam = [&Add](EElfSurface Surf, const FVector& A, const FVector& B, double W, double T, double Stretch = 1.0)
	{
		const FVector D = B - A;
		const double Len = D.Size() / 100.0 * Stretch;
		if (Len < 0.01)
		{
			return;
		}
		const FRotator R = D.Rotation();
		Add(EElfShape::Cube, Surf, FTransform(R, (A + B) * 0.5, FVector(Len, W, T)));
	};
	// A glowing lantern orb (radius ~0.35 m) hanging on a short chain under Top.
	auto HangLantern = [&](const FVector& Top, double ChainM, EElfGlow Kind)
	{
		Add(EElfShape::Cylinder, EElfSurface::Timber, FTransform(FRotator::ZeroRotator, Top - FVector(0, 0, ChainM * 50.0), FVector(0.05, 0.05, ChainM)));
		AddGlow(EElfShape::Sphere, Kind, FTransform(FRotator::ZeroRotator, Top - FVector(0, 0, ChainM * 100.0 + 30.0), FVector(0.7)));
	};
	// A slim marble lantern post with a glowing orb on top.
	auto LanternPost = [&](const FVector& GroundP, EElfGlow Kind)
	{
		CylAt(EElfSurface::Marble, GroundP - FVector(0, 0, 30.0), 0.35, 3.2);
		Add(EElfShape::Cone, EElfSurface::Marble, FTransform(FRotator(180.0, 0.0, 0.0), GroundP + FVector(0, 0, 310.0), FVector(0.7, 0.7, 0.4)));
		AddGlow(EElfShape::Sphere, Kind, FTransform(FRotator::ZeroRotator, GroundP + FVector(0, 0, 345.0), FVector(0.55)));
	};
	// A stone arch over a path: two pillars and a semicircle, spanning
	// SpanM across Lat (unit, horizontal), base at P.
	auto Arch = [&](const FVector& P, const FVector& Lat, double SpanM, double PillarM, EElfSurface Surf)
	{
		const double HalfSpan = SpanM * 0.5;
		const FVector PathDir = FVector::CrossProduct(Lat, FVector::UpVector).GetSafeNormal();
		const FVector PillarA = OnGround(P + Lat * HalfSpan * 100.0, -0.4);
		const FVector PillarB = OnGround(P - Lat * HalfSpan * 100.0, -0.4);
		const double Spring = FMath::Max(PillarA.Z, PillarB.Z) + PillarM * 100.0;
		CylAt(Surf, PillarA, 0.9, (Spring - PillarA.Z) / 100.0);
		CylAt(Surf, PillarB, 0.9, (Spring - PillarB.Z) / 100.0);
		const FVector Mid(P.X, P.Y, Spring);
		constexpr int32 ArcSegs = 9;
		for (int32 S = 0; S < ArcSegs; ++S)
		{
			const double Phi = PI * (S + 0.5) / ArcSegs;
			const FVector At = Mid + Lat * FMath::Cos(Phi) * HalfSpan * 100.0 + FVector::UpVector * FMath::Sin(Phi) * HalfSpan * 100.0;
			const FVector Tangent = (-Lat * FMath::Sin(Phi) + FVector::UpVector * FMath::Cos(Phi)).GetSafeNormal();
			const FRotator R = FRotationMatrix::MakeFromXY(Tangent, PathDir).Rotator();
			const double SegLen = PI * HalfSpan / ArcSegs * 1.15;
			Add(EElfShape::Cube, Surf, FTransform(R, At, FVector(SegLen, 0.9, 0.7)));
		}
		// A keystone lantern under the crown.
		HangLantern(Mid + FVector(0, 0, HalfSpan * 100.0 - 40.0), 0.8, EElfGlow::Gold);
	};

	const double GateYaw = FMath::RadiansToDegrees(FMath::Atan2(-VM.Y, -VM.X)); // toward the start camp
	FRandomStream Rng(5150);

	// ---------------------------------------------------------------- Moonwell plaza
	const FVector PlazaAt = OnGround(VC);
	// Paved disc, thick and sunk so it meets uneven ground.
	Add(EElfShape::Cylinder, EElfSurface::Marble, FTransform(FRotator::ZeroRotator, PlazaAt + FVector(0, 0, -80.0), FVector(52.0, 52.0, 2.0)));
	Add(EElfShape::Cylinder, EElfSurface::Cobble, FTransform(FRotator::ZeroRotator, PlazaAt + FVector(0, 0, -78.0), FVector(44.0, 44.0, 2.0)));
	// The well: a raised marble rim around a glowing pool, and a crystal spire.
	for (int32 I = 0; I < 32; ++I)
	{
		const double A = 360.0 * I / 32;
		const FVector RimP = PlazaAt + ElfDir(A) * 800.0;
		BoxAt(EElfSurface::Marble, RimP - FVector(0, 0, 20.0), 0.8, 1.75, 1.0, A);
	}
	AddGlow(EElfShape::Cylinder, EElfGlow::Water, FTransform(FRotator::ZeroRotator, PlazaAt + FVector(0, 0, 45.0), FVector(15.6, 15.6, 0.04)));
	CylAt(EElfSurface::Marble, PlazaAt - FVector(0, 0, 20.0), 2.2, 1.6);
	AddGlow(EElfShape::Cone, EElfGlow::Teal, FTransform(FRotator::ZeroRotator, PlazaAt + FVector(0, 0, 140.0 + 350.0), FVector(1.4, 1.4, 7.0)));
	AddGlow(EElfShape::Sphere, EElfGlow::Teal, FTransform(FRotator::ZeroRotator, PlazaAt + FVector(0, 0, 900.0), FVector(1.1)));
	AddLight(PlazaAt + FVector(0, 0, 450.0), ElfTealLight, 40.f, 3200.f);
	// Ring of arches around the plaza, one over each path out.
	constexpr int32 NumTrees = 6;
	constexpr double TreeRingM = 82.0;
	TArray<double> PathYaws;
	for (int32 I = 0; I < NumTrees; ++I)
	{
		PathYaws.Add(GateYaw + I * 60.0); // between the trees; the first is the gate road
	}
	for (const double PY : PathYaws)
	{
		const FVector P = Polar(27.0, PY);
		Arch(P, ElfDir(PY + 90.0), 6.0, 5.5, EElfSurface::Marble);
	}
	for (int32 I = 0; I < 12; ++I)
	{
		const double A = GateYaw + 15.0 + I * 30.0;
		LanternPost(OnGround(Polar(21.0, A)), (I % 2) ? EElfGlow::Teal : EElfGlow::Gold);
	}
	for (int32 I = 0; I < 6; ++I)
	{
		CreatureSpots.Add(OnGround(Polar(16.0, GateYaw + 60.0 + I * 48.0)));
	}
	// Elves living in the village (spawned at the end): around the moonwell first.
	TArray<snowman_town::FFolkSpot> ElfFolk;
	for (int32 I = 0; I < 4; ++I)
	{
		const double A = GateYaw + 30.0 + I * 90.0;
		ElfFolk.Add({ OnGround(Polar(12.5, A)), static_cast<float>(A + 180.0), snowman_town::EFolk::Elf });
	}

	// Paths: cobbled strips from the plaza out along each path yaw.
	auto PathTo = [&](double Yaw, double FromM, double ToM, double WidthM)
	{
		for (double R = FromM; R < ToM; R += 5.0)
		{
			const FVector A = OnGround(Polar(R, Yaw), 0.03);
			const FVector B = OnGround(Polar(FMath::Min(R + 5.0, ToM), Yaw), 0.03);
			const FVector Down(0, 0, 25.0);
			Beam(EElfSurface::Cobble, A - Down, B - Down, WidthM, 0.5, 1.12);
		}
	};
	PathTo(GateYaw, 24.0, RadiusM, 6.0);
	for (double R = 45.0; R < RadiusM - 10.0; R += 32.0)
	{
		const FVector Side = ElfDir(GateYaw + 90.0) * 450.0;
		LanternPost(OnGround(Polar(R, GateYaw) + Side), EElfGlow::Gold);
		LanternPost(OnGround(Polar(R, GateYaw) - Side), EElfGlow::Gold);
	}
	// The village gate facing the start camp: tall marble pylons and an arch.
	{
		const FVector G = Polar(RadiusM - 12.0, GateYaw);
		const FVector Lat = ElfDir(GateYaw + 90.0);
		Arch(G, Lat, 12.0, 9.0, EElfSurface::Marble);
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector PylonP = OnGround(G + Lat * (S * 900.0), -0.5);
			CylAt(EElfSurface::Marble, PylonP, 1.6, 16.0);
			Add(EElfShape::Cone, EElfSurface::Slate, FTransform(FRotator::ZeroRotator, PylonP + FVector(0, 0, 1600.0 + 200.0), FVector(2.2, 2.2, 4.0)));
			HangLantern(PylonP + FVector(0, 0, 1350.0) + (VC - G).GetSafeNormal2D() * 120.0, 0.6, EElfGlow::Teal);
		}
		AddLight(OnGround(G, 6.0), ElfGoldLight, 18.f, 2200.f);
	}

	// ---------------------------------------------------------------- Colossal trees
	struct FTreeInfo
	{
		FVector Base;     // ground at trunk center (cm)
		double Dia = 10.0;
		double Height = 70.0;
		double Yaw = 0.0; // compass yaw from the village center
	};
	TArray<FTreeInfo> Trees;
	const double Levels[3] = { 12.0, 26.0, 40.0 };
	constexpr double PlatW = 6.0;     // platform ring width (m)
	constexpr double RampOff = 8.0;   // ramp center radius beyond the trunk surface (m)
	constexpr double RampW = 2.4;
	constexpr double RampSlopeDeg = 28.0;
	constexpr double RampGapDeg = 40.0;

	for (int32 TI = 0; TI < NumTrees; ++TI)
	{
		FTreeInfo T;
		T.Yaw = GateYaw + 30.0 + TI * 60.0;
		T.Dia = Rng.FRandRange(8.f, 14.f);
		T.Height = Rng.FRandRange(62.f, 90.f);
		T.Base = OnGround(Polar(TreeRingM + Rng.FRandRange(-6.f, 6.f), T.Yaw));
		Trees.Add(T);
	}

	for (int32 TI = 0; TI < Trees.Num(); ++TI)
	{
		const FTreeInfo& T = Trees[TI];
		const double TR = T.Dia * 0.5; // trunk radius (m)
		const FVector B = T.Base;

		// Trunk in three tapering pieces, sunk into the ground.
		CylAt(EElfSurface::Bark, B - FVector(0, 0, 200.0), T.Dia, T.Height * 0.45 + 2.0);
		CylAt(EElfSurface::Bark, B + FVector(0, 0, T.Height * 45.0 - 50.0), T.Dia * 0.82, T.Height * 0.32 + 1.0);
		CylAt(EElfSurface::Bark, B + FVector(0, 0, T.Height * 77.0 - 50.0), T.Dia * 0.62, T.Height * 0.23 + 1.0);
		// Flared roots.
		for (int32 R = 0; R < 8; ++R)
		{
			const double RY = R * 45.0 + Rng.FRandRange(-12.f, 12.f);
			const double RootLen = T.Dia * Rng.FRandRange(0.8f, 1.1f);
			const FVector RootAt = B + ElfDir(RY) * (TR + RootLen * 0.25) * 100.0 + FVector(0, 0, 80.0);
			Add(EElfShape::Cylinder, EElfSurface::Bark, FTransform(ElfTilted(RY, 58.0), RootAt, FVector(T.Dia * 0.28, T.Dia * 0.28, RootLen)));
		}
		// Branches and canopy: big boughs out and up, each ending in layered leaf clusters.
		for (int32 Br = 0; Br < 6; ++Br)
		{
			const double BY = T.Yaw + Br * 60.0 + Rng.FRandRange(-20.f, 20.f);
			const double StartH = FMath::Max(T.Height * Rng.FRandRange(0.6f, 0.8f), Levels[2] + 6.0);
			const double Len = Rng.FRandRange(16.f, 26.f);
			const double Tilt = Rng.FRandRange(50.f, 68.f);
			const FVector Axis = ElfTilted(BY, Tilt).RotateVector(FVector::UpVector);
			const FVector From = B + FVector(0, 0, StartH * 100.0);
			Add(EElfShape::Cylinder, EElfSurface::Bark, FTransform(ElfTilted(BY, Tilt), From + Axis * Len * 50.0, FVector(T.Dia * 0.22, T.Dia * 0.22, Len)));
			const FVector Tip = From + Axis * Len * 100.0;
			for (int32 C = 0; C < 3; ++C)
			{
				const double S = Rng.FRandRange(14.f, 22.f);
				const FVector Off(Rng.FRandRange(-500.f, 500.f), Rng.FRandRange(-500.f, 500.f), Rng.FRandRange(-150.f, 350.f));
				const EElfSurface LeafKind = Rng.FRand() < 0.18f ? EElfSurface::LeafGold : EElfSurface::Leaf;
				Add(EElfShape::Sphere, LeafKind, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 180.f), 0.0), Tip + Off, FVector(S, S * 0.8, S * 0.42)));
			}
		}
		for (int32 C = 0; C < 4; ++C)
		{
			const double S = Rng.FRandRange(26.f, 38.f);
			const FVector Off(Rng.FRandRange(-700.f, 700.f), Rng.FRandRange(-700.f, 700.f), (T.Height + Rng.FRandRange(-4.f, 4.f)) * 100.0);
			Add(EElfShape::Sphere, C == 0 ? EElfSurface::LeafGold : EElfSurface::Leaf, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 180.f), 0.0), B + Off, FVector(S, S * 0.85, S * 0.38)));
		}

		// Spiral ramps outside the platforms. Work backward so the top ramp
		// lands facing outward from the village; bridges run roughly sideways.
		const double RampR = TR + RampOff;                                       // meters
		const double RunPerM = 1.0 / FMath::Tan(FMath::DegreesToRadians(RampSlopeDeg)); // horizontal per rise
		double RampStart[3], RampEnd[3];
		double EndAng = T.Yaw;
		for (int32 K = 2; K >= 0; --K)
		{
			const double Rise = Levels[K] - (K > 0 ? Levels[K - 1] : 0.0);
			const double SpanDeg = FMath::RadiansToDegrees(Rise * RunPerM / RampR);
			RampEnd[K] = EndAng;
			RampStart[K] = EndAng - SpanDeg;
			EndAng = RampStart[K] - RampGapDeg;
		}
		// Railing gaps on each platform (yaw, half-width deg).
		TArray<TPair<double, double>> Gaps[3];
		const double LandingHalfDeg = FMath::RadiansToDegrees(2.0 / (TR + PlatW));
		for (int32 K = 0; K < 3; ++K)
		{
			Gaps[K].Add({ RampEnd[K], LandingHalfDeg });
			if (K + 1 < 3)
			{
				Gaps[K].Add({ RampStart[K + 1], LandingHalfDeg });
			}
		}
		// The top ring also opens toward both neighbors for the rope bridges.
		for (int32 N = -1; N <= 1; N += 2)
		{
			const FVector ToNext = Trees[(TI + N + Trees.Num()) % Trees.Num()].Base - B;
			Gaps[2].Add({ FMath::RadiansToDegrees(FMath::Atan2(ToNext.Y, ToNext.X)), LandingHalfDeg });
		}
		for (int32 K = 0; K < 3; ++K)
		{
			const double Z0 = (K > 0 ? Levels[K - 1] : -0.3);
			const double Span = RampEnd[K] - RampStart[K];
			const int32 NumSegs = FMath::Max(4, FMath::CeilToInt32(Span / 12.0));
			const double Step = Span / NumSegs;
			const double SegLen = FMath::DegreesToRadians(Step) * RampR;
			const double SegRise = (Levels[K] - Z0) / NumSegs;
			const double Pitch = FMath::RadiansToDegrees(FMath::Atan2(SegRise, SegLen));
			for (int32 S = 0; S < NumSegs; ++S)
			{
				const double A = RampStart[K] + Step * (S + 0.5);
				const double Zm = Z0 + SegRise * (S + 0.5);
				const FRotator Rot(Pitch, A + 90.0, 0.0);
				const FVector At = B + ElfDir(A) * RampR * 100.0 + FVector(0, 0, Zm * 100.0 - 20.0);
				const double Slant = FMath::Sqrt(SegLen * SegLen + SegRise * SegRise);
				Add(EElfShape::Cube, EElfSurface::Wood, FTransform(Rot, At, FVector(Slant * 1.12, RampW, 0.4)));
				// Outer handrail (local -Y points away from the trunk).
				Add(EElfShape::Cube, EElfSurface::Timber, FTransform(Rot, At + Rot.RotateVector(FVector(0.0, -RampW * 50.0 + 8.0, 70.0)), FVector(Slant * 1.12, 0.14, 1.0)));
				// A support strut down to the bark every few steps.
				if (S % 3 == 1)
				{
					const FVector Inner = B + ElfDir(A) * (TR - 0.3) * 100.0 + FVector(0, 0, (Zm - 3.0) * 100.0);
					Beam(EElfSurface::Timber, At - FVector(0, 0, 20.0), Inner, 0.3, 0.3);
				}
			}
			// Landings joining the ramp ends to the platform rings.
			auto Landing = [&](double Yaw, double ZM)
			{
				const FVector In = B + ElfDir(Yaw) * (TR + PlatW - 0.6) * 100.0 + FVector(0, 0, ZM * 100.0 - 20.0);
				const FVector Out = B + ElfDir(Yaw) * (RampR + 0.4) * 100.0 + FVector(0, 0, ZM * 100.0 - 20.0);
				Add(EElfShape::Cube, EElfSurface::Wood, FTransform(FRotator(0.0, Yaw, 0.0), (In + Out) * 0.5, FVector((Out - In).Size() / 100.0 + 0.6, RampW + 0.6, 0.4)));
			};
			Landing(RampEnd[K], Levels[K]);
			if (K > 0)
			{
				Landing(RampStart[K], Levels[K - 1]);
			}
		}

		// Platform rings with railings and hanging lanterns.
		for (int32 K = 0; K < 3; ++K)
		{
			const double Z = Levels[K];
			const double TrunkHere = TR * (Z > T.Height * 0.45 ? 0.82 : 1.0);
			const double Inner = TrunkHere - 0.6;
			const double Outer = TR + PlatW;
			const double MidR = (Inner + Outer) * 0.5;
			const EElfSurface Deck = (K == 1) ? EElfSurface::Marble : EElfSurface::Wood;
			constexpr int32 PlatSegs = 28;
			for (int32 S = 0; S < PlatSegs; ++S)
			{
				const double A = 360.0 * S / PlatSegs;
				const FVector At = B + ElfDir(A) * MidR * 100.0 + FVector(0, 0, Z * 100.0 - 25.0);
				const double Tan = 2.0 * PI * Outer / PlatSegs * 1.08;
				Add(EElfShape::Cube, Deck, FTransform(FRotator(0.0, A, 0.0), At, FVector(Outer - Inner, Tan, 0.5)));
				// Curved timber brace under the deck.
				if (S % 4 == 0)
				{
					const FVector Under = B + ElfDir(A) * (TrunkHere - 0.2) * 100.0 + FVector(0, 0, (Z - 4.0) * 100.0);
					Beam(EElfSurface::Timber, B + ElfDir(A) * (Outer - 0.6) * 100.0 + FVector(0, 0, Z * 100.0 - 50.0), Under, 0.35, 0.35);
				}
			}
			// Railing: posts and rails around the edge, open at ramp landings and bridges.
			constexpr int32 RailSegs = 36;
			for (int32 S = 0; S < RailSegs; ++S)
			{
				const double A0 = 360.0 * S / RailSegs, A1 = 360.0 * (S + 1) / RailSegs;
				const double AM = (A0 + A1) * 0.5;
				bool bOpen = false;
				for (const TPair<double, double>& G : Gaps[K])
				{
					if (FMath::Abs(FMath::UnwindDegrees(AM - G.Key)) < G.Value + 360.0 / RailSegs * 0.5)
					{
						bOpen = true;
						break;
					}
				}
				if (bOpen)
				{
					continue;
				}
				const FVector P0 = B + ElfDir(A0) * (Outer - 0.15) * 100.0 + FVector(0, 0, Z * 100.0);
				const FVector P1 = B + ElfDir(A1) * (Outer - 0.15) * 100.0 + FVector(0, 0, Z * 100.0);
				Add(EElfShape::Cylinder, EElfSurface::Timber, FTransform(FRotator::ZeroRotator, P0 + FVector(0, 0, 55.0), FVector(0.16, 0.16, 1.1)));
				Beam(EElfSurface::Timber, P0 + FVector(0, 0, 105.0), P1 + FVector(0, 0, 105.0), 0.12, 0.12, 1.02);
				Beam(EElfSurface::Timber, P0 + FVector(0, 0, 55.0), P1 + FVector(0, 0, 55.0), 0.08, 0.08, 1.02);
			}
			// Lanterns hanging under the deck edge.
			for (int32 L = 0; L < 6; ++L)
			{
				const double A = L * 60.0 + 30.0 + K * 20.0;
				HangLantern(B + ElfDir(A) * (Outer - 0.8) * 100.0 + FVector(0, 0, Z * 100.0 - 50.0), 1.2, (L + K) % 2 ? EElfGlow::Teal : EElfGlow::Gold);
			}
			// A small domed pavilion on the middle ring, against the trunk.
			if (K == 1)
			{
				const double PY = T.Yaw + 180.0; // facing the plaza
				const FVector PC = B + ElfDir(PY) * (TrunkHere + 2.6) * 100.0 + FVector(0, 0, Z * 100.0);
				for (int32 ColIdx = 0; ColIdx < 4; ++ColIdx)
				{
					const FVector CP = PC + ElfDir(PY + 45.0 + ColIdx * 90.0) * 200.0;
					CylAt(EElfSurface::Marble, CP, 0.35, 3.6);
				}
				CylAt(EElfSurface::Marble, PC + FVector(0, 0, 360.0), 5.2, 0.5);
				Add(EElfShape::Sphere, EElfSurface::Slate, FTransform(FRotator::ZeroRotator, PC + FVector(0, 0, 410.0), FVector(4.8, 4.8, 3.2)));
			}
		}
		// One warm light on the lowest ring.
		AddLight(B + ElfDir(T.Yaw + 180.0) * (TR + PlatW) * 100.0 + FVector(0, 0, Levels[0] * 100.0 - 150.0), ElfGoldLight, 14.f, 2000.f);
	}

	// ---------------------------------------------------------------- Rope bridges at the top level
	for (int32 TI = 0; TI < Trees.Num(); ++TI)
	{
		const FTreeInfo& TA = Trees[TI];
		const FTreeInfo& TB = Trees[(TI + 1) % Trees.Num()];
		const FVector Dir = (TB.Base - TA.Base).GetSafeNormal2D();
		const FVector From = TA.Base + Dir * (TA.Dia * 0.5 + PlatW - 0.8) * 100.0 + FVector(0, 0, Levels[2] * 100.0 - 20.0);
		const FVector To = TB.Base - Dir * (TB.Dia * 0.5 + PlatW - 0.8) * 100.0 + FVector(0, 0, Levels[2] * 100.0 - 20.0);
		const double LenM = FVector::Dist(From, To) / 100.0;
		const int32 NumSegs = FMath::Max(6, FMath::CeilToInt32(LenM / 1.6));
		const double Sag = FMath::Min(LenM * 0.03, 2.0) * 100.0;
		auto BridgeAt = [&](double T01)
		{
			return FMath::Lerp(From, To, T01) - FVector(0, 0, Sag * 4.0 * T01 * (1.0 - T01));
		};
		for (int32 S = 0; S < NumSegs; ++S)
		{
			const FVector P0 = BridgeAt(static_cast<double>(S) / NumSegs);
			const FVector P1 = BridgeAt(static_cast<double>(S + 1) / NumSegs);
			const FRotator R = (P1 - P0).Rotation();
			const FVector Mid = (P0 + P1) * 0.5;
			const double SegM = (P1 - P0).Size() / 100.0;
			Add(EElfShape::Cube, EElfSurface::Wood, FTransform(R, Mid, FVector(SegM * 0.86, 2.0, 0.22)));
			for (int32 Side = -1; Side <= 1; Side += 2)
			{
				const FVector Rope = R.RotateVector(FVector(0.0, Side * 105.0, 105.0));
				Add(EElfShape::Cube, EElfSurface::Timber, FTransform(R, Mid + Rope, FVector(SegM * 1.04, 0.07, 0.07)));
				if (S % 2 == 0)
				{
					Add(EElfShape::Cube, EElfSurface::Timber, FTransform(R, Mid + R.RotateVector(FVector(0.0, Side * 105.0, 52.0)), FVector(0.06, 0.06, 1.05)));
				}
			}
			if (S == NumSegs / 2)
			{
				HangLantern(Mid + R.RotateVector(FVector(0.0, 105.0, 105.0)) - FVector(0, 0, 10.0), 0.6, EElfGlow::Teal);
			}
		}
	}

	// ---------------------------------------------------------------- Marble pavilions between the trees
	const double PavilionYaws[] = { GateYaw + 60.0, GateYaw + 120.0, GateYaw - 60.0, GateYaw - 120.0 };
	for (const double PY : PavilionYaws)
	{
		const FVector P = OnGround(Polar(170.0, PY), -0.6);
		// Stepped base.
		CylAt(EElfSurface::Marble, P - FVector(0, 0, 60.0), 19.0, 1.2);
		CylAt(EElfSurface::Marble, P, 16.0, 1.2);
		const FVector Floor = P + FVector(0, 0, 120.0);
		constexpr int32 Cols = 10;
		constexpr double ColH = 8.5;
		for (int32 C = 0; C < Cols; ++C)
		{
			const FVector CP = Floor + ElfDir(PY + 360.0 * (C + 0.5) / Cols) * 650.0;
			CylAt(EElfSurface::Marble, CP, 0.75, ColH);
			CylAt(EElfSurface::Marble, CP + FVector(0, 0, ColH * 100.0 - 30.0), 1.2, 0.4); // capital
			CylAt(EElfSurface::Marble, CP, 1.1, 0.4);                                     // plinth
		}
		// Drum, dome and spire.
		const FVector DrumAt = Floor + FVector(0, 0, ColH * 100.0);
		CylAt(EElfSurface::Marble, DrumAt, 15.0, 4.0);
		CylAt(EElfSurface::Slate, DrumAt + FVector(0, 0, 380.0), 15.6, 0.4);
		Add(EElfShape::Sphere, EElfSurface::Slate, FTransform(FRotator::ZeroRotator, DrumAt + FVector(0, 0, 400.0), FVector(14.0, 14.0, 7.5)));
		Add(EElfShape::Cone, EElfSurface::Marble, FTransform(FRotator::ZeroRotator, DrumAt + FVector(0, 0, 400.0 + 375.0 + 250.0), FVector(1.2, 1.2, 5.0)));
		AddGlow(EElfShape::Sphere, EElfGlow::Gold, FTransform(FRotator::ZeroRotator, DrumAt + FVector(0, 0, 400.0 + 375.0 + 520.0), FVector(0.6)));
		// A teal lantern hanging in the middle, and a reading stone under it.
		HangLantern(DrumAt, 2.4, EElfGlow::Teal);
		ElfFolk.Add({ Floor + ElfDir(PY + 180.0) * 300.0, static_cast<float>(PY + 180.0), snowman_town::EFolk::Elf });
		BoxAt(EElfSurface::Marble, Floor, 1.6, 1.0, 1.0, PY);
		AddLight(DrumAt - FVector(0, 0, 320.0), ElfTealLight, 16.f, 1800.f);
		PathTo(PY, 24.0, 163.0, 3.0);
		for (double R = 105.0; R < 160.0; R += 26.0)
		{
			const FVector Side = ElfDir(PY + 90.0) * 260.0;
			LanternPost(OnGround(Polar(R, PY) + Side), EElfGlow::Teal);
			LanternPost(OnGround(Polar(R, PY) - Side), EElfGlow::Gold);
		}
	}

	// ---------------------------------------------------------------- Paddock for the unicorn steeds
	{
		const double PaddockYaw = GateYaw + 180.0;
		const FVector PC = Polar(280.0, PaddockYaw);
		constexpr double FenceR = 46.0;
		const double OpenYaw = PaddockYaw + 180.0; // gate toward the village
		constexpr int32 Posts = 56;
		for (int32 I = 0; I < Posts; ++I)
		{
			const double A0 = 360.0 * I / Posts, A1 = 360.0 * (I + 1) / Posts;
			if (FMath::Abs(FMath::UnwindDegrees((A0 + A1) * 0.5 - OpenYaw)) < 6.0)
			{
				continue;
			}
			const FVector P0 = OnGround(PC + ElfDir(A0) * FenceR * 100.0);
			const FVector P1 = OnGround(PC + ElfDir(A1) * FenceR * 100.0);
			CylAt(EElfSurface::Timber, P0 - FVector(0, 0, 40.0), 0.22, 1.9);
			Beam(EElfSurface::Wood, P0 + FVector(0, 0, 120.0), P1 + FVector(0, 0, 120.0), 0.12, 0.18, 1.04);
			Beam(EElfSurface::Wood, P0 + FVector(0, 0, 65.0), P1 + FVector(0, 0, 65.0), 0.12, 0.18, 1.04);
		}
		// Gate posts with lanterns, a water trough, a hay shelter.
		for (int32 S = -1; S <= 1; S += 2)
		{
			const FVector GP = OnGround(PC + ElfDir(OpenYaw + S * 6.5) * FenceR * 100.0, -0.4);
			CylAt(EElfSurface::Marble, GP, 0.6, 3.4);
			AddGlow(EElfShape::Sphere, EElfGlow::Gold, FTransform(FRotator::ZeroRotator, GP + FVector(0, 0, 370.0), FVector(0.5)));
		}
		const FVector Trough = OnGround(PC + ElfDir(PaddockYaw + 40.0) * 1500.0);
		BoxAt(EElfSurface::Marble, Trough - FVector(0, 0, 20.0), 5.0, 1.4, 0.9, PaddockYaw + 40.0);
		AddGlow(EElfShape::Cube, EElfGlow::Water, FTransform(FRotator(0.0, PaddockYaw + 40.0, 0.0), Trough + FVector(0, 0, 72.0), FVector(4.6, 1.0, 0.02)));
		const FVector Shelter = OnGround(PC + ElfDir(PaddockYaw) * 2300.0);
		for (int32 C = 0; C < 4; ++C)
		{
			const FVector CP = Shelter + FRotator(0.0, PaddockYaw, 0.0).RotateVector(FVector((C & 1) ? 400.0 : -400.0, (C & 2) ? 300.0 : -300.0, -30.0));
			CylAt(EElfSurface::Timber, CP, 0.35, 4.2);
		}
		Add(EElfShape::Cube, EElfSurface::Slate, FTransform(FRotator(0.0, PaddockYaw, 8.0), Shelter + FVector(0, 0, 420.0), FVector(9.6, 7.6, 0.35)));
		AddLight(OnGround(PC, 5.0), ElfGoldLight, 10.f, 2500.f);
		for (int32 I = 0; I < 5; ++I)
		{
			CreatureSpots.Add(OnGround(PC + ElfDir(PaddockYaw + 30.0 + I * 72.0) * (I == 0 ? 600.0 : 1800.0)));
		}
		PathTo(PaddockYaw, 24.0, 280.0 - FenceR, 3.0);
		for (double R = 110.0; R < 280.0 - FenceR; R += 30.0)
		{
			LanternPost(OnGround(Polar(R, PaddockYaw) + ElfDir(PaddockYaw + 90.0) * 260.0), EElfGlow::Gold);
		}
	}

	// ---------------------------------------------------------------- Trickster folk's huts at the edge
	{
		int32 Huts = 0;
		for (int32 I = 0; I < 26; ++I)
		{
			const double HY = GateYaw + (I < 13 ? 1.0 : -1.0) * (50.0 + (I % 13) * 8.5) + Rng.FRandRange(-2.f, 2.f);
			const FVector P = OnGround(Polar(Rng.FRandRange(318.f, 362.f), HY), -0.3);
			const double Dia = Rng.FRandRange(4.f, 6.f);
			const double WallH = Rng.FRandRange(2.2f, 2.9f);
			CylAt(Rng.FRand() < 0.5f ? EElfSurface::Plaster : EElfSurface::Cobble, P, Dia, WallH);
			// Mushroom-cap roof: a wide flattened dome on a short stem of thatch.
			const double Cap = Dia * 1.55;
			Add(EElfShape::Sphere, I % 3 == 0 ? EElfSurface::LeafGold : EElfSurface::Slate,
				FTransform(FRotator::ZeroRotator, P + FVector(0, 0, WallH * 100.0 + 40.0), FVector(Cap, Cap, Dia * 0.85)));
			Add(EElfShape::Cone, EElfSurface::Timber, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, WallH * 100.0 + Dia * 42.0 + 60.0), FVector(0.5, 0.5, 1.2)));
			// Round door facing the village center, and a tiny window glow.
			const FVector In = (VC - P).GetSafeNormal2D();
			const double DoorYaw = FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X));
			BoxAt(EElfSurface::Wood, P + In * (Dia * 50.0 - 5.0), 0.3, 1.1, 1.7, DoorYaw);
			AddGlow(EElfShape::Sphere, EElfGlow::Gold, FTransform(FRotator::ZeroRotator, P + FRotator(0.0, DoorYaw + 50.0, 0.0).RotateVector(FVector(Dia * 50.0, 0.0, 150.0)), FVector(0.35)));
			++Huts;
		}
		for (int32 S = -1; S <= 1; S += 2)
		{
			AddLight(OnGround(Polar(340.0, GateYaw + S * 75.0), 4.0), ElfGoldLight, 12.f, 2600.f);
			AddLight(OnGround(Polar(340.0, GateYaw + S * 125.0), 4.0), ElfGoldLight, 12.f, 2600.f);
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("Elf village: %d trees, %d huts"), Trees.Num(), Huts);
	}

	// ---------------------------------------------------------------- Elven homes and outer ancient trees
	{
		// Angles (yaw) kept clear: the paths, the pavilions and the paddock.
		auto Clear = [&](double Yaw, double PadDeg)
		{
			for (const double PY : PathYaws)
			{
				if (FMath::Abs(FMath::UnwindDegrees(Yaw - PY)) < 7.0 + PadDeg) { return false; }
			}
			for (const double PY : PavilionYaws)
			{
				if (FMath::Abs(FMath::UnwindDegrees(Yaw - PY)) < 9.0 + PadDeg) { return false; }
			}
			return FMath::Abs(FMath::UnwindDegrees(Yaw - (GateYaw + 180.0))) > 16.0 + PadDeg;
		};
		// Footprints already taken (center, radius in cm), so homes and trees never overlap.
		TArray<TPair<FVector, double>> Taken;
		auto Free = [&Taken](const FVector& P, double RadM)
		{
			for (const TPair<FVector, double>& K : Taken)
			{
				if (FVector::Dist2D(P, K.Key) < K.Value + RadM * 100.0)
				{
					return false;
				}
			}
			return true;
		};
		// Slender marble tower-homes with steep slate roofs and lit windows.
		int32 Homes = 0;
		for (int32 I = 0; I < 400 && Homes < 32; ++I)
		{
			const double HY = GateYaw + Rng.FRandRange(0.f, 360.f);
			const double HR = Rng.FRandRange(200.f, 300.f);
			const FVector P = OnGround(Polar(HR, HY), -0.6);
			if (!Clear(HY, 4.0) || !Free(P, 12.0))
			{
				continue;
			}
			Taken.Add({ P, 1200.0 });
			const double Dia = Rng.FRandRange(6.5f, 8.5f);
			const double H1 = Rng.FRandRange(7.f, 10.f);
			CylAt(EElfSurface::Marble, P, Dia, H1);
			CylAt(EElfSurface::Marble, P + FVector(0, 0, H1 * 100.0), Dia * 0.78, 3.6);
			CylAt(EElfSurface::Slate, P + FVector(0, 0, H1 * 100.0 - 10.0), Dia + 0.8, 0.35);
			Add(EElfShape::Cone, EElfSurface::Slate, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, (H1 + 3.6) * 100.0 + Dia * 60.0), FVector(Dia * 0.95, Dia * 0.95, Dia * 1.2)));
			AddGlow(EElfShape::Sphere, EElfGlow::Gold, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, (H1 + 3.6) * 100.0 + Dia * 120.0 + 40.0), FVector(0.45)));
			const FVector In = (VC - P).GetSafeNormal2D();
			const double DoorYaw = FMath::RadiansToDegrees(FMath::Atan2(In.Y, In.X));
			BoxAt(EElfSurface::Wood, P + In * (Dia * 50.0 - 5.0) + FVector(0, 0, 60.0), 0.3, 1.5, 2.7, DoorYaw);
			for (int32 W = 0; W < 4; ++W)
			{
				const double WY = DoorYaw + 50.0 + W * 70.0;
				const double WZ = (W % 2 ? H1 * 0.65 : H1 + 1.6) * 100.0;
				const double WR = (W % 2 ? Dia : Dia * 0.78) * 50.0 + 4.0;
				AddGlow(EElfShape::Cube, EElfGlow::Gold, FTransform(FRotator(0.0, WY, 0.0), P + FRotator(0.0, WY, 0.0).RotateVector(FVector(WR, 0.0, WZ)), FVector(0.12, 0.7, 1.4)));
			}
			LanternPost(OnGround(P + In * (Dia * 50.0 + 250.0) + FRotator(0.0, DoorYaw + 90.0, 0.0).RotateVector(FVector(180.0, 0.0, 0.0))), EElfGlow::Gold);
			if (Homes % 4 == 0)
			{
				AddLight(P + In * (Dia * 50.0 + 300.0) + FVector(0, 0, 350.0), ElfGoldLight, 10.f, 2000.f);
			}
			if (Homes % 4 == 1)
			{
				ElfFolk.Add({ OnGround(P + In * (Dia * 50.0 + 220.0)), static_cast<float>(DoorYaw), snowman_town::EFolk::Elf });
			}
			++Homes;
		}
		// Ancient trees on the outer ring: no platforms, just huge trunks and crowns.
		int32 Outer = 0;
		for (int32 I = 0; I < 400 && Outer < 22; ++I)
		{
			const double TY = GateYaw + Rng.FRandRange(0.f, 360.f);
			const FVector B = OnGround(Polar(Rng.FRandRange(205.f, 305.f), TY));
			if (!Clear(TY, 3.0) || !Free(B, 16.0))
			{
				continue;
			}
			Taken.Add({ B, 1600.0 });
			const double Dia = Rng.FRandRange(4.5f, 7.f);
			const double Height = Rng.FRandRange(38.f, 55.f);
			CylAt(EElfSurface::Bark, B - FVector(0, 0, 150.0), Dia, Height * 0.6);
			CylAt(EElfSurface::Bark, B + FVector(0, 0, Height * 60.0 - 200.0), Dia * 0.7, Height * 0.4);
			for (int32 R = 0; R < 6; ++R)
			{
				const double RY = R * 60.0 + Rng.FRandRange(-15.f, 15.f);
				const FVector RootAt = B + ElfDir(RY) * (Dia * 0.5 + Dia * 0.2) * 100.0 + FVector(0, 0, 60.0);
				Add(EElfShape::Cylinder, EElfSurface::Bark, FTransform(ElfTilted(RY, 60.0), RootAt, FVector(Dia * 0.26, Dia * 0.26, Dia * 0.9)));
			}
			for (int32 C = 0; C < 4; ++C)
			{
				const double S = Rng.FRandRange(16.f, 26.f);
				const FVector Off(Rng.FRandRange(-500.f, 500.f), Rng.FRandRange(-500.f, 500.f), (Height - 4.0 + C * 2.5) * 100.0);
				Add(EElfShape::Sphere, Rng.FRand() < 0.2f ? EElfSurface::LeafGold : EElfSurface::Leaf, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 180.f), 0.0), B + Off, FVector(S, S * 0.85, S * 0.4)));
			}
			HangLantern(B + ElfDir(TY + 180.0) * (Dia * 50.0 + 120.0) + FVector(0, 0, 900.0), 1.0, Outer % 2 ? EElfGlow::Teal : EElfGlow::Gold);
			++Outer;
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("Elf village: %d homes, %d outer trees"), Homes, Outer);
	}

	// ---------------------------------------------------------------- Make the components
	int32 Total = 0;
	for (TPair<int32, TArray<FTransform>>& It : Pieces)
	{
		const int32 Shape = It.Key / 16, Surf = It.Key % 16;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Surf])
		{
			ISM->SetMaterial(0, Mats[Surf]);
		}
		if (ElfSurfaces[Surf].bCollide)
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCollisionProfileName(TEXT("BlockAll"));
		}
		else
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Total += It.Value.Num();
		Parts.Add(ISM);
	}
	UMaterialInstanceDynamic* GlowMats[static_cast<int32>(EElfGlow::Count)] = { GoldGlowMat, TealGlowMat, WaterGlowMat };
	for (TPair<int32, TArray<FTransform>>& It : Glows)
	{
		const int32 Shape = It.Key / 16, Kind = It.Key % 16;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Meshes[Shape]);
		if (GlowMats[Kind])
		{
			ISM->SetMaterial(0, GlowMats[Kind]);
		}
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCastShadow(false);
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Total += It.Value.Num();
		Parts.Add(ISM);
	}
	UpdateLights(WeatherRef.IsValid() ? WeatherRef->GetNightAmount() : 1.f);
	snowman_town::SpawnFolk(GetWorld(), ElfFolk, 5150);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Elf village built: %d pieces, %d lights"), Total, VillageLights.Num());
}

void ASnowmanElfVillage::UpdateLights(float Night)
{
	LastNight = Night;
	const float LightScale = 0.12f + 0.88f * Night;
	for (FVillageLight& L : VillageLights)
	{
		if (L.Light)
		{
			L.Light->SetIntensity(L.Base * LightScale);
		}
	}
	if (GoldGlowMat) { GoldGlowMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.4f, 1.45f, 0.55f) * (0.25f + 0.75f * Night)); }
	if (TealGlowMat) { TealGlowMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.45f, 1.9f, 2.2f) * (0.25f + 0.75f * Night)); }
	if (WaterGlowMat) { WaterGlowMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.12f, 0.55f, 0.7f) * (0.35f + 0.65f * Night)); }
}

void ASnowmanElfVillage::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SinceUpdate += DeltaSeconds;
	if (SinceUpdate < 0.5f)
	{
		return;
	}
	SinceUpdate = 0.f;
	const float Night = WeatherRef.IsValid() ? WeatherRef->GetNightAmount() : 1.f;
	if (FMath::Abs(Night - LastNight) > 0.02f)
	{
		UpdateLights(Night);
	}
}

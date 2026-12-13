#include "SnowmanTemple.h"

#include "EncounterActor.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class ETempleShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };
enum class ETempleSurface : uint8 { Sandstone, DarkStone, Gold, Wood, Lapis, Red, Teal, Cloth, Clay, FlameWarm, FlameGhost, Count };

struct FTempleSurfaceInfo
{
	const TCHAR* Slot; // texture slot (nullptr: flat tint)
	float Tile;
	FLinearColor Tint;
};
const FTempleSurfaceInfo TempleSurfaces[] = {
	{ TEXT("sandstone"), 400.f, FLinearColor(0.60f, 0.46f, 0.31f) },
	{ TEXT("sandstone"), 350.f, FLinearColor(0.28f, 0.22f, 0.17f) },
	{ nullptr, 100.f, FLinearColor(0.95f, 0.68f, 0.22f) },
	{ TEXT("wood"), 200.f, FLinearColor(0.30f, 0.20f, 0.12f) },
	{ nullptr, 100.f, FLinearColor(0.07f, 0.16f, 0.45f) },   // lapis paint
	{ nullptr, 100.f, FLinearColor(0.50f, 0.11f, 0.07f) },   // red ochre paint
	{ nullptr, 100.f, FLinearColor(0.10f, 0.42f, 0.40f) },   // turquoise paint
	{ nullptr, 100.f, FLinearColor(0.55f, 0.07f, 0.06f) },   // crimson banners
	{ nullptr, 100.f, FLinearColor(0.52f, 0.30f, 0.17f) },   // clay pottery
	{ nullptr, 100.f, FLinearColor(3.0f, 1.2f, 0.3f) },
	{ nullptr, 100.f, FLinearColor(0.4f, 2.2f, 1.4f) },
};
constexpr float TempleUU = 100.f;
constexpr double TS = terrain::TempleLayout::Scale;
} // namespace

ASnowmanTemple::ASnowmanTemple()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanTemple::Build(const ASnowmanTerrain& Terrain)
{
	using TL = terrain::TempleLayout;
	const double BaseZ = Terrain.GetActorLocation().Z + TL::Ground * TempleUU;
	const double YawDeg = FMath::RadiansToDegrees(TL::Yaw());

	UStaticMesh* Meshes[static_cast<int32>(ETempleShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
	};
	UMaterialInterface* Mats[static_cast<int32>(ETempleSurface::Count)] = {};
	UMaterialInterface* Building = snowman_world::BuildingMaterial();
	UMaterialInterface* Glow = snowman_world::BeamMaterial();
	for (int32 I = 0; I < static_cast<int32>(ETempleSurface::Count); ++I)
	{
		const FTempleSurfaceInfo& Info = TempleSurfaces[I];
		const bool bFlame = I >= static_cast<int32>(ETempleSurface::FlameWarm);
		UMaterialInterface* Base = bFlame ? Glow : Building;
		if (!Base)
		{
			continue;
		}
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
		if (bFlame)
		{
			M->SetVectorParameterValue(TEXT("Color"), Info.Tint);
		}
		else
		{
			M->SetVectorParameterValue(TEXT("Tint"), Info.Tint);
			M->SetScalarParameterValue(TEXT("Tile"), Info.Tile);
			float Avg = 0.18f;
			if (Info.Slot)
			{
				if (UTexture2D* Tex = snowman_world::LoadWorldTexture(Info.Slot, Avg))
				{
					M->SetTextureParameterValue(TEXT("Tex"), Tex);
					M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
					const float Lum = Info.Tint.R * 0.3f + Info.Tint.G * 0.59f + Info.Tint.B * 0.11f;
					M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f) * FMath::Clamp(Lum / (2.f * Avg), 0.2f, 2.f));
				}
			}
		}
		Mats[I] = M;
	}

	TMap<int32, TArray<FTransform>> Pieces; // key = shape * 16 + surface
	// Pieces are given in design units; the whole temple is scaled up by TS.
	auto Add = [&Pieces](ETempleShape Shape, ETempleSurface Surf, const FTransform& Xf)
	{
		FTransform Scaled = Xf;
		Scaled.SetScale3D(Xf.GetScale3D() * TS);
		Pieces.FindOrAdd(static_cast<int32>(Shape) * 16 + static_cast<int32>(Surf)).Add(Scaled);
	};
	// Temple-local meters (z relative to the temple ground) to world cm.
	auto W = [&](double LX, double LY, double LZ)
	{
		double WX, WY;
		TL::ToWorld(LX * TS, LY * TS, WX, WY);
		return FVector(WX * TempleUU, WY * TempleUU, BaseZ + LZ * TS * TempleUU);
	};
	const FRotator Facing(0.0, YawDeg, 0.0);
	// Axis-aligned box in the temple frame.
	auto Box = [&](ETempleSurface Surf, double X0, double X1, double Y0, double Y1, double Z0, double Z1)
	{
		Add(ETempleShape::Cube, Surf, FTransform(Facing, W((X0 + X1) * 0.5, (Y0 + Y1) * 0.5, (Z0 + Z1) * 0.5),
			FVector(FMath::Abs(X1 - X0), FMath::Abs(Y1 - Y0), FMath::Abs(Z1 - Z0))));
	};
	auto Column = [&](ETempleSurface Surf, double X, double Y, double Z0, double Z1, double Dia)
	{
		Add(ETempleShape::Cylinder, Surf, FTransform(Facing, W(X, Y, (Z0 + Z1) * 0.5), FVector(Dia, Dia, Z1 - Z0)));
	};
	// A slab whose center line runs from A to B (local meters), sloped.
	auto Beam = [&](ETempleSurface Surf, const FVector& A, const FVector& B, double Width, double Thick)
	{
		const FVector WA = W(A.X, A.Y, A.Z), WB = W(B.X, B.Y, B.Z);
		const FVector D = WB - WA;
		Add(ETempleShape::Cube, Surf, FTransform(D.Rotation(), (WA + WB) * 0.5, FVector(D.Size() / TempleUU / TS, Width, Thick)));
	};
	auto AddLight = [&](const FVector& At, const FLinearColor& Color, float Candelas, float Radius, bool bFlicker)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->RegisterComponent();
		Light->SetWorldLocation(At);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(Radius * TS);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(2.f);
		Lights.Add(Light);
		if (bFlicker)
		{
			Flames.Add({ Light, Candelas, FMath::FRandRange(0.f, 100.f) });
		}
	};
	const FLinearColor TorchColor(1.f, 0.55f, 0.22f);
	const FLinearColor GhostColor(0.35f, 1.f, 0.7f);
	// Wall torch: bracket, flame and a flickering light, at a local point.
	auto Torch = [&](double X, double Y, double Z, double FaceY)
	{
		Box(ETempleSurface::Wood, X - 0.15, X + 0.15, Y - 0.15, Y + 0.15, Z - 0.9, Z);
		Add(ETempleShape::Cone, ETempleSurface::FlameWarm, FTransform(Facing, W(X, Y, Z + 0.35), FVector(0.3, 0.3, 0.7)));
		AddLight(W(X, Y + FaceY * 0.6, Z + 0.6), TorchColor, 10.f, 1600.f, true);
	};
	auto Brazier = [&](double X, double Y, double Z, bool bGhost)
	{
		Column(ETempleSurface::DarkStone, X, Y, Z, Z + 1.0, 0.5);
		Column(ETempleSurface::Gold, X, Y, Z + 1.0, Z + 1.4, 1.4);
		Add(ETempleShape::Cone, bGhost ? ETempleSurface::FlameGhost : ETempleSurface::FlameWarm,
			FTransform(Facing, W(X, Y, Z + 2.1), FVector(1.0, 1.0, 1.5)));
		AddLight(W(X, Y, Z + 2.6), bGhost ? GhostColor : TorchColor, bGhost ? 30.f : 40.f, 2600.f, true);
	};

	const double BH = (TL::BaseHalf / TS), BT = (TL::BaseTop / TS), HW = (TL::HoleHalfW / TS);
	const double HH = (TL::HallHalf / TS), HT = (TL::HallWall / TS), Top = BT + (TL::HallHeight / TS);

	// --- Platform, split around the channel the ramp runs through.
	Box(ETempleSurface::Sandstone, -BH, BH, HW, BH, -3.0, BT);
	Box(ETempleSurface::Sandstone, -BH, BH, -BH, -HW, -3.0, BT);
	Box(ETempleSurface::Sandstone, (TL::HoleX1 / TS), BH, -HW, HW, -3.0, BT);
	Box(ETempleSurface::Sandstone, -BH, (TL::HoleX0 / TS), -HW, HW, BT - 1.0, BT);
	// A lower step around the platform's foot.
	Box(ETempleSurface::Sandstone, BH, BH + 2.0, -BH - 2.0, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH - 2.0, -BH, -BH - 2.0, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH, BH, BH, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH, BH, -BH - 2.0, -BH, -3.0, 1.5);
	// Front stairs: real 30 cm steps (the character can step 45 cm) after scaling.
	const int32 Steps = FMath::CeilToInt(BT * TS / 0.3);
	for (int32 I = 0; I < Steps; ++I)
	{
		Box(ETempleSurface::Sandstone, BH, BH + 12.0 - 12.0 / Steps * I, -8.0, 8.0, -1.0, BT / Steps * (I + 1));
	}
	// Obelisks either side of the stairs.
	for (const double Side : { -14.0, 14.0 })
	{
		Box(ETempleSurface::Sandstone, BH + 14.0, BH + 16.0, Side - 1.0, Side + 1.0, -1.0, 14.0);
		Add(ETempleShape::Cone, ETempleSurface::Gold, FTransform(Facing, W(BH + 15.0, Side, 14.75), FVector(2.0, 2.0, 1.5)));
	}

	// --- Hall walls, with the front door.
	Box(ETempleSurface::Sandstone, -HH, -HH + HT, -HH, HH, BT, Top);
	Box(ETempleSurface::Sandstone, -HH, HH, HH - HT, HH, BT, Top);
	Box(ETempleSurface::Sandstone, -HH, HH, -HH, -HH + HT, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, 4.5, HH - HT, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, -HH + HT, -4.5, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, -4.5, 4.5, BT + 10.0, Top);
	// Roof and the stepped tiers above it.
	Box(ETempleSurface::Sandstone, -HH - 2.0, HH + 2.0, -HH - 2.0, HH + 2.0, Top, Top + 2.0);
	double TierZ = Top + 2.0;
	for (const double Half : { 23.0, 17.0, 11.0 })
	{
		Box(ETempleSurface::Sandstone, -Half, Half, -Half, Half, TierZ, TierZ + 4.0);
		TierZ += 4.0;
	}
	Box(ETempleSurface::Sandstone, -5.0, 5.0, -5.0, 5.0, TierZ, TierZ + 6.0);
	Box(ETempleSurface::Gold, -6.0, 6.0, -6.0, 6.0, TierZ + 6.0, TierZ + 7.0);
	// Porch: columns and a beam over them.
	for (const double Y : { -18.0, -12.0, -6.0, 6.0, 12.0, 18.0 })
	{
		Column(ETempleSurface::Sandstone, 33.0, Y, BT, Top, 2.2);
	}
	Box(ETempleSurface::Sandstone, 30.5, 35.5, -21.0, 21.0, Top, Top + 2.0);
	Torch(HH + 0.4, 6.0, BT + 5.0, 0.0);
	Torch(HH + 0.4, -6.0, BT + 5.0, 0.0);

	// --- Inside the hall: columns, torches, braziers, a railing round the ramp.
	for (const double X : { -15.0, -5.0, 5.0, 15.0 })
	{
		Column(ETempleSurface::Sandstone, X, 19.0, BT, Top, 2.4);
		Column(ETempleSurface::Sandstone, X, -19.0, BT, Top, 2.4);
	}
	for (const double X : { -20.0, -8.0, 4.0, 16.0 })
	{
		Torch(X, HH - HT - 0.3, BT + 6.0, -1.0);
		Torch(X, -HH + HT + 0.3, BT + 6.0, 1.0);
	}
	Brazier(5.0, 12.0, BT, false);
	Brazier(5.0, -12.0, BT, false);
	Box(ETempleSurface::DarkStone, (TL::HoleX0 / TS), (TL::HoleX1 / TS), HW, HW + 0.6, BT, BT + 1.1);
	Box(ETempleSurface::DarkStone, (TL::HoleX0 / TS), (TL::HoleX1 / TS), -HW - 0.6, -HW, BT, BT + 1.1);
	Box(ETempleSurface::DarkStone, (TL::HoleX0 / TS) - 0.6, (TL::HoleX0 / TS), -HW - 0.6, HW + 0.6, BT, BT + 1.4);
	HallBoss = W(5.0, 0.0, BT + 0.05);

	// --- The ramp down to the lair: floor, walls and ceiling along a slope.
	const double EndX = (TL::RampEndX() / TS);
	const double Theta = FMath::Atan(TL::RampSlope);
	const FVector Up(-FMath::Sin(Theta), 0.0, FMath::Cos(Theta)); // slope normal (local)
	auto RampAt = [&](double X) { return FVector(X, 0.0, (TL::RampFloor(X * TS) / TS)); };
	const double RW = (TL::RampHalfW / TS), RH = (TL::RampHeight / TS);
	Beam(ETempleSurface::DarkStone, RampAt((TL::HoleX1 / TS) + 0.5) - Up * 0.5, RampAt(EndX) - Up * 0.5, RW * 2.0 + 2.0, 1.0);
	for (const double Side : { -1.0, 1.0 })
	{
		const FVector Off(0.0, Side * (RW + 0.5), 0.0);
		Beam(ETempleSurface::DarkStone, RampAt((TL::HoleX0 / TS)) + Up * (RH * 0.5) + Off, RampAt(EndX) + Up * (RH * 0.5) + Off, 1.0, RH + 2.0);
	}
	Beam(ETempleSurface::DarkStone, RampAt((TL::HoleX0 / TS)) + Up * (RH + 0.5), RampAt(EndX) + Up * (RH + 0.5), RW * 2.0 + 2.0, 1.0);
	int32 TorchN = 0;
	for (double X = (TL::HoleX0 / TS) - 12.0; X > EndX + 6.0; X -= 16.0, ++TorchN)
	{
		const double Side = (TorchN & 1) ? 1.0 : -1.0;
		const FVector P = RampAt(X) + Up * 3.2 + FVector(0.0, Side * (RW - 0.3), 0.0);
		Torch(P.X, P.Y, P.Z, -Side);
	}

	// --- The secret lair.
	const double CX = (TL::LairCenterX() / TS), LH = (TL::LairHalf / TS), LW = (TL::LairWall / TS), LF = (TL::LairFloor / TS);
	const double LTop = LF + (TL::LairHeight / TS);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, LH + LW, LF - 2.0, LF);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX - LH, -LH - LW, LH + LW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, LH, LH + LW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, -LH, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, RW, LH, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, -LH, -RW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, -RW, RW, LF + RH, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, LH + LW, LTop, LTop + 2.0);
	for (const double PX : { -15.0, 15.0 })
	{
		for (const double PY : { -15.0, 15.0 })
		{
			Column(ETempleSurface::Sandstone, CX + PX, PY, LF, LTop, 3.0);
			Brazier(CX + PX + (PX > 0 ? -2.5 : 2.5), PY + (PY > 0 ? -2.5 : 2.5), LF, true);
		}
	}
	// The sealed sarcophagus on its dais, and the hoard around it.
	Box(ETempleSurface::Sandstone, CX - 27.0, CX - 19.0, -6.0, 6.0, LF, LF + 1.5);
	Box(ETempleSurface::Gold, CX - 24.5, CX - 21.5, -1.2, 1.2, LF + 1.5, LF + 2.8);
	FRandomStream Rng(9001);
	for (const double Side : { -1.0, 1.0 })
	{
		const double HX = CX - 23.0, HY = Side * 21.0;
		for (int32 I = 0; I < 40; ++I)
		{
			const double R = FMath::Sqrt(Rng.FRand()) * 5.0, A = Rng.FRandRange(0.f, 2.f * PI);
			const double PX = HX + FMath::Cos(A) * R, PY = HY + FMath::Sin(A) * R;
			const double S = (1.0 - R / 6.0) * 1.6 + 0.2;
			Add(ETempleShape::Sphere, ETempleSurface::Gold, FTransform(Facing, W(PX, PY, LF + S * 0.3), FVector(S, S, S * 0.6)));
		}
		for (int32 I = 0; I < 3; ++I)
		{
			const double PX = HX + 6.0 - I * 4.0, PY = HY + Side * 5.5;
			Box(ETempleSurface::Wood, PX - 0.8, PX + 0.8, PY - 0.55, PY + 0.55, LF, LF + 1.0);
			Box(ETempleSurface::Gold, PX - 0.85, PX + 0.85, PY - 0.6, PY + 0.6, LF + 1.0, LF + 1.15);
		}
		AddLight(W(HX, HY, LF + 4.0), FLinearColor(1.f, 0.75f, 0.3f), 25.f, 1500.f, false);
	}
	LairBoss = W(CX + 3.0, 0.0, LF + 0.05);

	// --- Color and detail: painted bands, gilded trim, banners, statues,
	// pottery, a floor inlay and fallen ruins around the court.
	{
		const double O = HH + 0.12; // just proud of the outer wall faces
		for (const TPair<double, ETempleSurface>& Band : { TPair<double, ETempleSurface>(Top - 2.0, ETempleSurface::Lapis), TPair<double, ETempleSurface>(Top - 3.2, ETempleSurface::Red), TPair<double, ETempleSurface>(Top - 3.6, ETempleSurface::Gold) })
		{
			const double Z0 = Band.Key, Z1 = Band.Key + (Band.Value == ETempleSurface::Gold ? 0.4 : 1.2);
			Box(Band.Value, -O, O, O - 0.3, O, Z0, Z1);
			Box(Band.Value, -O, O, -O, -O + 0.3, Z0, Z1);
			Box(Band.Value, -O, -O + 0.3, -O, O, Z0, Z1);
			Box(Band.Value, O - 0.3, O, 4.6, O, Z0, Z1);
			Box(Band.Value, O - 0.3, O, -O, -4.6, Z0, Z1);
		}
		// Gilded trim on every tier edge, turquoise on the roof edge.
		Box(ETempleSurface::Teal, -HH - 2.1, HH + 2.1, -HH - 2.1, HH + 2.1, Top + 1.7, Top + 2.1);
		double TrimZ = Top + 2.0;
		for (const double Half : { 23.0, 17.0, 11.0 })
		{
			TrimZ += 4.0;
			Box(ETempleSurface::Gold, -Half - 0.1, Half + 0.1, -Half - 0.1, Half + 0.1, TrimZ - 0.35, TrimZ);
		}
		// Door frame: gold posts and a lapis lintel with a gold sun disc.
		Box(ETempleSurface::Gold, HH, HH + 0.4, 4.5, 5.5, BT, BT + 10.5);
		Box(ETempleSurface::Gold, HH, HH + 0.4, -5.5, -4.5, BT, BT + 10.5);
		Box(ETempleSurface::Lapis, HH, HH + 0.4, -5.5, 5.5, BT + 10.0, BT + 12.0);
		Add(ETempleShape::Cylinder, ETempleSurface::Gold, FTransform(Facing + FRotator(90.0, 0.0, 0.0), W(HH + 0.5, 0.0, BT + 13.6), FVector(2.4, 2.4, 0.2)));
		// Column capitals and bases.
		for (const double Y : { -18.0, -12.0, -6.0, 6.0, 12.0, 18.0 })
		{
			Column(ETempleSurface::Teal, 33.0, Y, Top - 1.4, Top, 3.0);
			Column(ETempleSurface::Gold, 33.0, Y, Top - 1.8, Top - 1.4, 2.6);
			Column(ETempleSurface::Red, 33.0, Y, BT, BT + 0.8, 2.8);
		}
		for (const double X : { -15.0, -5.0, 5.0, 15.0 })
		{
			for (const double Y : { -19.0, 19.0 })
			{
				Column(ETempleSurface::Teal, X, Y, Top - 1.4, Top, 3.2);
				Column(ETempleSurface::Red, X, Y, BT, BT + 0.8, 3.0);
			}
		}
		// Long crimson banners on the front wall and inside the hall.
		for (const double Y : { -13.0, 13.0, -22.0, 22.0 })
		{
			Box(ETempleSurface::Cloth, HH + 0.15, HH + 0.3, Y - 1.5, Y + 1.5, Top - 12.0, Top - 4.0);
			Box(ETempleSurface::Gold, HH + 0.15, HH + 0.35, Y - 1.6, Y + 1.6, Top - 4.0, Top - 3.7);
		}
		for (const double X : { -14.0, -2.0, 10.0 })
		{
			Box(ETempleSurface::Cloth, X - 1.2, X + 1.2, HH - HT - 0.15, HH - HT, Top - 11.0, Top - 2.0);
			Box(ETempleSurface::Cloth, X - 1.2, X + 1.2, -HH + HT, -HH + HT + 0.15, Top - 11.0, Top - 2.0);
		}
		// Floor inlay under the hall's fight: gold ring, lapis field, red star.
		Column(ETempleSurface::Gold, 5.0, 0.0, BT, BT + 0.03, 20.0);
		Column(ETempleSurface::Lapis, 5.0, 0.0, BT, BT + 0.05, 18.4);
		for (int32 I = 0; I < 4; ++I)
		{
			Add(ETempleShape::Cube, ETempleSurface::Red, FTransform(Facing + FRotator(0.0, 45.0 * I, 0.0), W(5.0, 0.0, BT + 0.06), FVector(15.0, 1.2, 0.04)));
		}
		// Guardian statues either side of the stairs: plinth, robed body, head, gold crown.
		for (const double Side : { -11.5, 11.5 })
		{
			const double SX = BH + 7.0;
			Box(ETempleSurface::Sandstone, SX - 2.0, SX + 2.0, Side - 2.0, Side + 2.0, -1.0, 2.0);
			Box(ETempleSurface::Sandstone, SX - 1.0, SX + 1.0, Side - 1.4, Side + 1.4, 2.0, 7.5);
			Box(ETempleSurface::Lapis, SX + 0.95, SX + 1.05, Side - 1.2, Side + 1.2, 5.0, 7.3);
			Add(ETempleShape::Sphere, ETempleSurface::Sandstone, FTransform(Facing, W(SX, Side, 8.4), FVector(1.6, 1.5, 1.9)));
			Add(ETempleShape::Cone, ETempleSurface::Gold, FTransform(Facing, W(SX, Side, 10.0), FVector(1.5, 1.5, 1.6)));
		}
		// Pottery: urns by the stairs, in the hall corners and in the lair.
		auto Urn = [&](double X, double Y, double Z, double S)
		{
			Add(ETempleShape::Sphere, ETempleSurface::Clay, FTransform(Facing, W(X, Y, Z + 0.45 * S), FVector(0.9 * S, 0.9 * S, 1.0 * S)));
			Column(ETempleSurface::Clay, X, Y, Z + 0.8 * S, Z + 1.25 * S, 0.45 * S);
			Column(ETempleSurface::Red, X, Y, Z + 0.35 * S, Z + 0.5 * S, 0.93 * S);
		};
		for (const double Y : { -9.5, 9.5 })
		{
			Urn(BH + 1.5, Y, BT, 1.2);
			Urn(BH + 3.0, Y * 1.1, 0.0, 1.0);
		}
		for (const double X : { -22.0, 22.0 })
		{
			for (const double Y : { -22.0, 22.0 })
			{
				Urn(X, Y, BT, 1.4);
				Urn(X + (X > 0 ? -1.6 : 1.6), Y, BT, 0.9);
			}
		}
		// Fallen ruins in the sand around the court.
		FRandomStream Ruin(4711);
		for (int32 I = 0; I < 14; ++I)
		{
			const double A = Ruin.FRandRange(0.f, 2.f * PI), R = Ruin.FRandRange(58.f, 78.f);
			const double X = FMath::Cos(A) * R, Y = FMath::Sin(A) * R;
			if (X > 40.0 && FMath::Abs(Y) < 20.0) continue; // keep the approach clear
			if (I % 2 == 0)
			{
				Column(ETempleSurface::Sandstone, X, Y, -1.0, Ruin.FRandRange(2.f, 7.f), 2.2);
			}
			else
			{
				Add(ETempleShape::Cylinder, ETempleSurface::Sandstone, FTransform(Facing + FRotator(0.0, Ruin.FRandRange(0.f, 180.f), 90.0), W(X, Y, 0.6), FVector(2.0, 2.0, Ruin.FRandRange(4.f, 8.f))));
			}
		}
		// Lair: turquoise inlay lines on the walls and gold on the pillars.
		const double LXc = (TL::LairCenterX() / TS);
		Box(ETempleSurface::FlameGhost, LXc - (TL::LairHalf / TS) + 0.05, LXc - (TL::LairHalf / TS) + 0.15, -(TL::LairHalf / TS), (TL::LairHalf / TS), (TL::LairFloor / TS) + 6.0, (TL::LairFloor / TS) + 6.25);
		Box(ETempleSurface::FlameGhost, LXc - (TL::LairHalf / TS), LXc + (TL::LairHalf / TS), (TL::LairHalf / TS) - 0.15, (TL::LairHalf / TS) - 0.05, (TL::LairFloor / TS) + 6.0, (TL::LairFloor / TS) + 6.25);
		Box(ETempleSurface::FlameGhost, LXc - (TL::LairHalf / TS), LXc + (TL::LairHalf / TS), -(TL::LairHalf / TS) + 0.05, -(TL::LairHalf / TS) + 0.15, (TL::LairFloor / TS) + 6.0, (TL::LairFloor / TS) + 6.25);
		for (const double PX : { -15.0, 15.0 })
		{
			for (const double PY : { -15.0, 15.0 })
			{
				Column(ETempleSurface::Gold, LXc + PX, PY, (TL::LairFloor / TS) + (TL::LairHeight / TS) - 1.2, (TL::LairFloor / TS) + (TL::LairHeight / TS), 3.6);
				Column(ETempleSurface::Lapis, LXc + PX, PY, (TL::LairFloor / TS), (TL::LairFloor / TS) + 1.0, 3.4);
			}
		}
		for (const double Y : { -8.0, 8.0 })
		{
			Urn(LXc - 18.0, Y, (TL::LairFloor / TS), 1.3);
		}
	}

	// --- Turn the pieces into instanced meshes.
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
		const bool bFlame = Surf >= static_cast<int32>(ETempleSurface::FlameWarm);
		if (bFlame)
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetCastShadow(false);
		}
		else
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCollisionProfileName(TEXT("BlockAll"));
		}
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Parts.Add(ISM);
	}

	// --- Boss fights: one in the hall, one in the lair. Both face away from
	// where the player comes in, so the enemies stand deeper inside.
	for (const TPair<FVector, FName>& Spot : { TPair<FVector, FName>(HallBoss, TEXT("TempleBoss")), TPair<FVector, FName>(LairBoss, TEXT("LairBoss")) })
	{
		const FTransform Where(FRotator(0.0, YawDeg + 180.0, 0.0), Spot.Key + FVector(0.f, 0.f, 50.f));
		AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (E)
		{
			E->Theme = AEncounterActor::ETheme::Desert;
			E->Tags.Add(Spot.Value);
			E->FinishSpawning(Where);
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Desert temple built at (%.0f, %.0f) m; ramp to the lair ends %.0f m behind the hall"), TL::X, TL::Y, -EndX);
}

void ASnowmanTemple::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (FFlame& F : Flames)
	{
		if (F.Light)
		{
			const float N = 0.82f + 0.12f * FMath::Sin(Clock * 9.f + F.Phase) + 0.06f * FMath::Sin(Clock * 23.f + F.Phase * 1.7f);
			F.Light->SetIntensity(F.Base * N);
		}
	}
}

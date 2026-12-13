#include "SnowmanFlora.h"

#include "SnowmanRuins.h"
#include "SnowmanScatter.h"

#include "CaveLayout.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"

namespace
{
enum class EFloraShape : uint8 { Cylinder, Cone, Sphere, Cube, Count };
enum class EFloraLook : uint8 { Bark, DeadBark, PineDark, PineLight, Leaf, LeafBright, LeafAutumn, Bush, Grass, GrassDry, SnowCap, Rock, MossRock, Grave, Cactus, Bone, Sandstone, Gold, Chest, Ice, Frozen, GhostFlame, BlueFlame, BogWater, Reed, Count };
const FLinearColor FloraTints[] = {
	FLinearColor(0.22f, 0.15f, 0.10f),  // bark
	FLinearColor(0.16f, 0.15f, 0.15f),  // dead grey bark
	FLinearColor(0.06f, 0.16f, 0.08f),  // dark pine
	FLinearColor(0.10f, 0.22f, 0.10f),  // lighter pine
	FLinearColor(0.16f, 0.30f, 0.09f),  // leaves
	FLinearColor(0.24f, 0.45f, 0.10f),  // vivid leaves (Sunmeadow)
	FLinearColor(0.42f, 0.24f, 0.07f),  // a few autumn trees
	FLinearColor(0.12f, 0.24f, 0.08f),  // bushes
	FLinearColor(0.18f, 0.32f, 0.10f),  // grass
	FLinearColor(0.34f, 0.32f, 0.16f),  // dry grass
	FLinearColor(0.85f, 0.88f, 0.92f),  // snow on pines
	FLinearColor(0.30f, 0.29f, 0.28f),  // grey rock
	FLinearColor(0.20f, 0.24f, 0.15f),  // mossy rock
	FLinearColor(0.24f, 0.24f, 0.25f),  // weathered gravestones
	FLinearColor(0.20f, 0.32f, 0.16f),  // cactus green
	FLinearColor(0.78f, 0.74f, 0.64f),  // bleached bones
	FLinearColor(0.58f, 0.40f, 0.25f),  // sandstone rocks
	FLinearColor(1.20f, 0.85f, 0.25f),  // treasure gold (glows a little)
	FLinearColor(0.30f, 0.19f, 0.10f),  // buried chests
	FLinearColor(0.35f, 0.65f, 1.10f),  // ice shell (additive, see-through)
	FLinearColor(0.10f, 0.12f, 0.16f),  // creature frozen inside
	FLinearColor(0.45f, 1.00f, 0.55f),  // sickly green graveyard lantern flame
	FLinearColor(0.25f, 0.55f, 1.00f),  // eerie blue will-o'-wisp fire
	FLinearColor(0.025f, 0.04f, 0.03f), // black-green bog water
	FLinearColor(0.20f, 0.22f, 0.12f),  // dead reeds and cattails
};
// Looks drawn with the additive glow material instead of the lit one.
bool IsGlowLook(int32 Look) { return Look == static_cast<int32>(EFloraLook::Ice) || Look == static_cast<int32>(EFloraLook::Gold) || Look == static_cast<int32>(EFloraLook::GhostFlame) || Look == static_cast<int32>(EFloraLook::BlueFlame); }
// Cull distances (cm): grass close, bushes mid, trees far.
constexpr float GrassCull = 4500.f, BushCull = 15000.f, TreeCull = 60000.f;
constexpr float FloraUU = 100.f;
}

ASnowmanFlora::ASnowmanFlora()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static); // its instanced parts are static
}

void ASnowmanFlora::Build(const ASnowmanTerrain& Terrain)
{
	const terrain::Generator* Gen = Terrain.GetGenerator();
	if (!Gen)
	{
		return;
	}
	const terrain::CaveLayout* Cave = Terrain.GetCave();
	const terrain::Params& P = Gen->GetParams();
	UStaticMesh* Meshes[static_cast<int32>(EFloraShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
	};
	UMaterialInterface* Mats[static_cast<int32>(EFloraLook::Count)] = {};
	if (UMaterialInterface* Base = snowman_world::BuildingMaterial())
	{
		UMaterialInterface* Glow = snowman_world::BeamMaterial();
		for (int32 I = 0; I < static_cast<int32>(EFloraLook::Count); ++I)
		{
			if (IsGlowLook(I) && Glow)
			{
				UMaterialInstanceDynamic* G = UMaterialInstanceDynamic::Create(Glow, this);
				G->SetVectorParameterValue(TEXT("Color"), FloraTints[I] * (I == static_cast<int32>(EFloraLook::Ice) ? 0.35f : (I == static_cast<int32>(EFloraLook::GhostFlame) || I == static_cast<int32>(EFloraLook::BlueFlame)) ? 4.f : 0.6f));
				Mats[I] = G;
				continue;
			}
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Tint"), FloraTints[I]);
			M->SetScalarParameterValue(TEXT("Tile"), 100.f);
			Mats[I] = M;
		}
	}
	struct FBucket { TArray<FTransform> Xf; float Cull = TreeCull; bool bSolid = false; };
	TMap<int32, FBucket> Buckets;
	auto Add = [&Buckets](EFloraShape S, EFloraLook L, const FTransform& Xf, float Cull, bool bSolid)
	{
		FBucket& B = Buckets.FindOrAdd(static_cast<int32>(S) * 64 + static_cast<int32>(L));
		B.Xf.Add(Xf);
		B.Cull = Cull;
		B.bSolid |= bSolid;
	};
	const double BaseZ = Terrain.GetActorLocation().Z;
	auto At = [&](double X, double Y, double Up) { return FVector(X * FloraUU, Y * FloraUU, BaseZ + (Gen->Height(X, Y) + Up) * FloraUU); };

	FRandomStream Rng(P.Seed ^ 0xF10Au);
	auto Pine = [&](double X, double Y, double H, bool bSnow)
	{
		const double Height = Rng.FRandRange(9.f, 22.f) * (H > 450.0 ? 0.75 : 1.0);
		const double Width = Height * Rng.FRandRange(0.32f, 0.42f);
		const FVector Foot = At(X, Y, -0.3);
		Add(EFloraShape::Cylinder, EFloraLook::Bark, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, Height * 25.0), FVector(Width * 0.09, Width * 0.09, Height * 0.5)), TreeCull, true);
		const EFloraLook Needles = Rng.FRand() < 0.5f ? EFloraLook::PineDark : EFloraLook::PineLight;
		for (int32 Tier = 0; Tier < 3; ++Tier)
		{
			const double T = Tier / 3.0;
			const double TierW = Width * (1.0 - T * 0.55), TierH = Height * 0.42;
			const FVector C = Foot + FVector(0, 0, (Height * (0.3 + T * 0.27) + TierH * 0.5) * 100.0);
			Add(EFloraShape::Cone, Needles, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 360.f), 0.0), C, FVector(TierW, TierW, TierH)), TreeCull, false);
			if (bSnow)
			{
				// Snow lying on each tier of branches.
				Add(EFloraShape::Cone, EFloraLook::SnowCap, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 360.f), 0.0), C + FVector(0, 0, TierH * 18.0), FVector(TierW * 0.86, TierW * 0.86, TierH * 0.62)), TreeCull, false);
			}
		}
		if (bSnow)
		{
			Add(EFloraShape::Cone, EFloraLook::SnowCap, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, Height * 92.0), FVector(Width * 0.42, Width * 0.42, Height * 0.2)), TreeCull, false);
		}
	};
	auto Broadleaf = [&](double X, double Y, EFloraLook Leaves)
	{
		const double Height = Rng.FRandRange(7.f, 14.f);
		const FVector Foot = At(X, Y, -0.3);
		Add(EFloraShape::Cylinder, EFloraLook::Bark, FTransform(FRotator(Rng.FRandRange(-4.f, 4.f), 0.0, Rng.FRandRange(-4.f, 4.f)), Foot + FVector(0, 0, Height * 30.0), FVector(0.55, 0.55, Height * 0.6)), TreeCull, true);
		const double Crown = Height * Rng.FRandRange(0.45f, 0.6f);
		for (int32 B = 0; B < 4; ++B)
		{
			const FVector Off(Rng.FRandRange(-0.3f, 0.3f) * Crown * 100.0, Rng.FRandRange(-0.3f, 0.3f) * Crown * 100.0, (Height * 0.72 + Rng.FRandRange(-0.1f, 0.25f) * Crown) * 100.0);
			const double S = Crown * Rng.FRandRange(0.6f, 0.9f);
			Add(EFloraShape::Sphere, Leaves, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 360.f), 0.0), Foot + Off, FVector(S, S, S * 0.8)), TreeCull, false);
		}
	};
	auto DeadTree = [&](double X, double Y)
	{
		const double Height = Rng.FRandRange(8.f, 17.f);
		const FVector Foot = At(X, Y, -0.3);
		const FRotator Lean(Rng.FRandRange(-9.f, 9.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-9.f, 9.f));
		const FVector Up = Lean.RotateVector(FVector::UpVector);
		Add(EFloraShape::Cone, EFloraLook::DeadBark, FTransform(Lean, Foot + Up * Height * 50.0, FVector(0.9, 0.9, Height)), TreeCull, true);
		// Crooked bare branches reaching out and up.
		const int32 N = 4 + Rng.RandHelper(4);
		for (int32 B = 0; B < N; ++B)
		{
			const double Along = Rng.FRandRange(0.35f, 0.85f) * Height;
			const double Len = Rng.FRandRange(2.5f, 6.f) * (1.0 - Along / Height * 0.5);
			const FRotator Dir(Rng.FRandRange(15.f, 55.f) - 90.f, Rng.FRandRange(0.f, 360.f), 0.f);
			const FVector Axis = Dir.RotateVector(FVector::UpVector * -1.0);
			const FVector Root = Foot + Up * Along * 100.0;
			Add(EFloraShape::Cylinder, EFloraLook::DeadBark, FTransform(FRotationMatrix::MakeFromZ(Axis).Rotator(), Root + Axis * Len * 50.0, FVector(0.14, 0.14, Len)), TreeCull, false);
			// A twig off the end.
			const FVector Tip = Root + Axis * Len * 100.0;
			const FVector Twig = (Axis + FVector(Rng.FRandRange(-0.8f, 0.8f), Rng.FRandRange(-0.8f, 0.8f), 0.6f)).GetSafeNormal();
			Add(EFloraShape::Cylinder, EFloraLook::DeadBark, FTransform(FRotationMatrix::MakeFromZ(Twig).Rotator(), Tip + Twig * Len * 20.0, FVector(0.06, 0.06, Len * 0.4)), BushCull, false);
		}
	};
	auto Bush = [&](double X, double Y, EFloraLook Look)
	{
		const double S = Rng.FRandRange(1.f, 2.6f);
		Add(EFloraShape::Sphere, Look, FTransform(FRotator(0.0, Rng.FRandRange(0.f, 360.f), 0.0), At(X, Y, S * 0.25), FVector(S * 1.2, S, S * 0.65)), BushCull, false);
	};
	auto GrassClump = [&](double X, double Y, EFloraLook Look)
	{
		const FVector Foot = At(X, Y, 0.0);
		for (int32 B = 0; B < 2; ++B)
		{
			const double H = Rng.FRandRange(0.35f, 0.8f);
			Add(EFloraShape::Cone, Look, FTransform(FRotator(Rng.FRandRange(-14.f, 14.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-14.f, 14.f)),
				Foot + FVector(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(-30.f, 30.f), H * 50.0), FVector(0.12, 0.05, H)), GrassCull, false);
		}
	};

	// Boulders: lumpy clusters of squashed, tilted spheres half sunk in the ground.
	auto Boulder = [&](double X, double Y, double Size, EFloraLook Look)
	{
		const FVector Foot = At(X, Y, 0.0);
		const int32 N = 1 + Rng.RandHelper(3);
		for (int32 I = 0; I < N; ++I)
		{
			const double S = Size * Rng.FRandRange(0.5f, 1.f);
			const FVector Off(Rng.FRandRange(-0.5f, 0.5f) * Size * 100.0, Rng.FRandRange(-0.5f, 0.5f) * Size * 100.0, S * 15.0);
			Add(EFloraShape::Sphere, Look, FTransform(FRotator(Rng.FRandRange(-25.f, 25.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-25.f, 25.f)), Foot + Off,
				FVector(S * Rng.FRandRange(0.9f, 1.4f), S * Rng.FRandRange(0.7f, 1.1f), S * Rng.FRandRange(0.45f, 0.75f))), TreeCull, S > 1.2);
		}
	};
	TArray<FVector> GraveLights;
	// Graveyards in the Haunted Forest: crooked headstones in loose rows.
	auto Graveyard = [&](double X, double Y)
	{
		const double Yaw = Rng.FRandRange(0.f, 360.f);
		const FVector2D Row = FVector2D(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
		const FVector2D Col(-Row.Y, Row.X);
		for (int32 R = 0; R < 4; ++R)
		{
			for (int32 C = 0; C < 6; ++C)
			{
				if (Rng.FRand() < 0.25f) continue;
				const FVector2D P = FVector2D(X, Y) + Row * (C * 3.0 - 7.5) + Col * (R * 4.0 - 6.0) + FVector2D(Rng.FRandRange(-0.6f, 0.6f), Rng.FRandRange(-0.6f, 0.6f));
				const double H = Rng.FRandRange(0.9f, 1.7f);
				Add(EFloraShape::Cube, EFloraLook::Grave, FTransform(FRotator(Rng.FRandRange(-12.f, 12.f), Yaw + Rng.FRandRange(-10.f, 10.f), Rng.FRandRange(-10.f, 10.f)),
					At(P.X, P.Y, H * 0.4), FVector(0.25, Rng.FRandRange(0.7f, 1.0f), H)), BushCull, true);
			}
		}
		// Scary lanterns: crooked iron posts at two corners, each with a caged
		// green ghost flame hanging from an arm. One faint light per graveyard.
		for (int32 Corner = 0; Corner < 2; ++Corner)
		{
			const FVector2D P = FVector2D(X, Y) + Row * (Corner == 0 ? -10.5 : 10.5) + Col * (Corner == 0 ? -8.0 : 8.0);
			const FVector Foot = At(P.X, P.Y, -0.2);
			const FRotator Lean(Rng.FRandRange(-6.f, 6.f), Yaw, Rng.FRandRange(-6.f, 6.f));
			const FVector Top = Foot + Lean.RotateVector(FVector(0, 0, 330.0));
			const FVector ArmDir = Lean.RotateVector(FVector(1, 0, 0));
			Add(EFloraShape::Cylinder, EFloraLook::DeadBark, FTransform(Lean, Foot + Lean.RotateVector(FVector(0, 0, 165.0)), FVector(0.12, 0.12, 3.3)), BushCull * 2.f, true);
			Add(EFloraShape::Cube, EFloraLook::DeadBark, FTransform(Lean, Top + ArmDir * 45.0, FVector(1.0, 0.08, 0.08)), BushCull * 2.f, false);
			const FVector Hang = Top + ArmDir * 85.0 - FVector(0, 0, 45.0);
			Add(EFloraShape::Cube, EFloraLook::Grave, FTransform(FRotator(0.0, Yaw + 20.0, 0.0), Hang, FVector(0.32, 0.32, 0.45)), BushCull * 2.f, false);
			Add(EFloraShape::Cone, EFloraLook::Grave, FTransform(FRotator(0.0, Yaw, 0.0), Hang + FVector(0, 0, 32.0), FVector(0.38, 0.38, 0.2)), BushCull * 2.f, false);
			Add(EFloraShape::Sphere, EFloraLook::GhostFlame, FTransform(FRotator::ZeroRotator, Hang, FVector(0.2, 0.2, 0.3)), TreeCull, false);
			if (Corner == 0)
			{
				GraveLights.Add(Hang);
			}
		}
	};

	// Haunted Forest: old skeletons, skulls, eerie blue fires and black bogs.
	TArray<FVector> BlueLights;
	auto Skeleton = [&](double X, double Y)
	{
		const double Yaw = Rng.FRandRange(0.f, 360.f);
		const FRotator R(0.0, Yaw, 0.0);
		const FVector Foot = At(X, Y, 0.05);
		auto Pt = [&](double Fwd, double Side, double Up) { return Foot + R.RotateVector(FVector(Fwd, Side, Up)); };
		// Lying on its back: skull, spine, ribs, pelvis, arms and legs.
		Add(EFloraShape::Sphere, EFloraLook::Bone, FTransform(R, Pt(85.0, 0.0, 10.0), FVector(0.22, 0.18, 0.2)), BushCull, false);
		Add(EFloraShape::Cylinder, EFloraLook::Bone, FTransform(R + FRotator(90.0, 0.0, 0.0), Pt(35.0, 0.0, 6.0), FVector(0.05, 0.05, 0.75)), BushCull, false);
		for (int32 I = 0; I < 5; ++I)
		{
			for (const double Side : { -1.0, 1.0 })
			{
				Add(EFloraShape::Cylinder, EFloraLook::Bone, FTransform(R + FRotator(0.0, 0.0, Side * 70.0), Pt(55.0 - I * 7.0, Side * 10.0, 12.0), FVector(0.035, 0.035, 0.28 - I * 0.02)), BushCull, false);
			}
		}
		Add(EFloraShape::Sphere, EFloraLook::Bone, FTransform(R, Pt(-5.0, 0.0, 6.0), FVector(0.32, 0.22, 0.12)), BushCull, false);
		for (const double Side : { -1.0, 1.0 })
		{
			Add(EFloraShape::Cylinder, EFloraLook::Bone, FTransform(R + FRotator(90.0, Side * Rng.FRandRange(10.f, 40.f), 0.0), Pt(40.0, Side * 28.0, 4.0), FVector(0.04, 0.04, 0.6)), BushCull, false);
			Add(EFloraShape::Cylinder, EFloraLook::Bone, FTransform(R + FRotator(90.0, Side * Rng.FRandRange(0.f, 15.f), 0.0), Pt(-48.0, Side * 12.0, 4.0), FVector(0.05, 0.05, 0.85)), BushCull, false);
		}
		// Sometimes a rusted sword beside it.
		if (Rng.FRand() < 0.4f)
		{
			Add(EFloraShape::Cube, EFloraLook::Grave, FTransform(R + FRotator(0.0, 25.0, 0.0), Pt(20.0, 45.0, 3.0), FVector(1.0, 0.06, 0.02)), BushCull, false);
		}
	};
	auto Skulls = [&](double X, double Y)
	{
		const int32 N = 2 + Rng.RandHelper(5);
		for (int32 I = 0; I < N; ++I)
		{
			const double DX = Rng.FRandRange(-1.5f, 1.5f), DY = Rng.FRandRange(-1.5f, 1.5f);
			Add(EFloraShape::Sphere, EFloraLook::Bone, FTransform(FRotator(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-20.f, 20.f)),
				At(X + DX, Y + DY, 0.08), FVector(0.22, 0.17, 0.19)), BushCull, false);
		}
	};
	auto BlueFire = [&](double X, double Y)
	{
		// A ring of black stones with a cold blue flame dancing over it.
		const FVector Foot = At(X, Y, 0.0);
		for (int32 I = 0; I < 6; ++I)
		{
			const double A = I * PI / 3.0;
			Add(EFloraShape::Sphere, EFloraLook::Rock, FTransform(FRotator::ZeroRotator, Foot + FVector(FMath::Cos(A) * 70.0, FMath::Sin(A) * 70.0, 5.0), FVector(0.35, 0.3, 0.22)), BushCull, false);
		}
		Add(EFloraShape::Cone, EFloraLook::BlueFlame, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, 70.0), FVector(0.7, 0.7, 1.3)), TreeCull, false);
		Add(EFloraShape::Sphere, EFloraLook::BlueFlame, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, 35.0), FVector(0.8, 0.8, 0.45)), TreeCull, false);
		if (BlueLights.Num() < 45)
		{
			BlueLights.Add(Foot + FVector(0, 0, 120.0));
		}
	};
	// A still black pool in a flat hollow, ringed by dead reeds, with a wisp over it.
	auto Bog = [&](double X, double Y) -> bool
	{
		const double R = Rng.FRandRange(6.f, 14.f);
		double Lo = Gen->Height(X, Y), Hi = Lo;
		for (int32 I = 0; I < 8; ++I)
		{
			const double A = I * PI / 4.0, H = Gen->Height(X + FMath::Cos(A) * R, Y + FMath::Sin(A) * R);
			Lo = FMath::Min(Lo, H);
			Hi = FMath::Max(Hi, H);
		}
		if (Hi - Lo > 0.9)
		{
			return false;
		}
		const double WaterZ = BaseZ + (Lo + 0.12) * FloraUU;
		Add(EFloraShape::Cylinder, EFloraLook::BogWater, FTransform(FRotator::ZeroRotator, FVector(X * FloraUU, Y * FloraUU, WaterZ), FVector(R * 2.0, R * 1.7 * 1.0, 0.2)), BushCull * 2.f, false);
		const int32 Reeds = 10 + Rng.RandHelper(10);
		for (int32 I = 0; I < Reeds; ++I)
		{
			const double A = Rng.FRandRange(0.f, 2.f * PI), D = R * Rng.FRandRange(0.85f, 1.1f);
			const double RX = X + FMath::Cos(A) * D, RY = Y + FMath::Sin(A) * D * 0.85, RH = Rng.FRandRange(0.8f, 1.8f);
			Add(EFloraShape::Cylinder, EFloraLook::Reed, FTransform(FRotator(Rng.FRandRange(-10.f, 10.f), 0.0, Rng.FRandRange(-10.f, 10.f)), At(RX, RY, RH * 0.5), FVector(0.04, 0.04, RH)), GrassCull * 2.f, false);
			if (Rng.FRand() < 0.4f)
			{
				Add(EFloraShape::Cylinder, EFloraLook::DeadBark, FTransform(FRotator::ZeroRotator, At(RX, RY, RH + 0.1), FVector(0.09, 0.09, 0.3)), GrassCull * 2.f, false);
			}
		}
		if (Rng.FRand() < 0.5f)
		{
			Add(EFloraShape::Sphere, EFloraLook::GhostFlame, FTransform(FRotator::ZeroRotator, FVector(X * FloraUU, Y * FloraUU, WaterZ + 150.0), FVector(0.18)), TreeCull, false);
		}
		return true;
	};

	// Desert life: saguaro-like cacti, bleached bones, sandstone rocks, and
	// patches of half-buried treasure.
	auto Cactus = [&](double X, double Y)
	{
		const double H = Rng.FRandRange(3.f, 8.f);
		const FVector Foot = At(X, Y, -0.2);
		Add(EFloraShape::Cylinder, EFloraLook::Cactus, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, H * 50.0), FVector(0.6, 0.6, H)), BushCull * 2.f, true);
		Add(EFloraShape::Sphere, EFloraLook::Cactus, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, H * 100.0), FVector(0.6)), BushCull * 2.f, false);
		const int32 Arms = Rng.RandHelper(3);
		for (int32 A = 0; A < Arms; ++A)
		{
			const double Yaw = Rng.FRandRange(0.f, 360.f), AH = H * Rng.FRandRange(0.35f, 0.6f), Out = 0.9, Up = Rng.FRandRange(1.2f, 2.4f);
			const FVector Side = FRotator(0.0, Yaw, 0.0).Vector();
			Add(EFloraShape::Cylinder, EFloraLook::Cactus, FTransform(FRotator(90.0, Yaw, 0.0), Foot + FVector(0, 0, AH * 100.0) + Side * Out * 50.0, FVector(0.4, 0.4, Out)), BushCull * 2.f, false);
			Add(EFloraShape::Cylinder, EFloraLook::Cactus, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, (AH + Up * 0.5) * 100.0) + Side * Out * 100.0, FVector(0.42, 0.42, Up)), BushCull * 2.f, false);
			Add(EFloraShape::Sphere, EFloraLook::Cactus, FTransform(FRotator::ZeroRotator, Foot + FVector(0, 0, (AH + Up) * 100.0) + Side * Out * 100.0, FVector(0.42)), BushCull * 2.f, false);
		}
	};
	auto Bones = [&](double X, double Y)
	{
		const FVector Foot = At(X, Y, 0.1);
		// A ribcage arching out of the sand and a skull.
		const double Yaw = Rng.FRandRange(0.f, 360.f);
		for (int32 R = 0; R < 6; ++R)
		{
			const FVector Along = FRotator(0.0, Yaw, 0.0).Vector() * (R * 45.0 - 110.0);
			Add(EFloraShape::Cylinder, EFloraLook::Bone, FTransform(FRotator(0.0, Yaw, 70.0), Foot + Along + FVector(0, 0, 60.0), FVector(0.1, 0.1, 1.6 - FMath::Abs(R - 2.5) * 0.2)), BushCull, false);
		}
		Add(EFloraShape::Sphere, EFloraLook::Bone, FTransform(FRotator(0.0, Yaw, 0.0), Foot + FRotator(0.0, Yaw, 0.0).Vector() * 200.0 + FVector(0, 0, 25.0), FVector(0.7, 0.5, 0.45)), BushCull, false);
	};
	auto Treasure = [&](double X, double Y)
	{
		for (int32 I = 0; I < 18; ++I)
		{
			const double R = FMath::Sqrt(Rng.FRand()) * 4.0, A = Rng.FRandRange(0.f, 2.f * PI);
			const double S = (1.0 - R / 5.0) * 1.2 + 0.2;
			Add(EFloraShape::Sphere, EFloraLook::Gold, FTransform(FRotator::ZeroRotator, At(X + FMath::Cos(A) * R, Y + FMath::Sin(A) * R, S * 0.05), FVector(S, S, S * 0.35)), BushCull, false);
		}
		// A chest half sunk in the sand, tilted, lid ajar.
		const FRotator Tilt(Rng.FRandRange(-18.f, 18.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-12.f, 12.f));
		const FVector C = At(X + 2.5, Y + 1.0, 0.2);
		Add(EFloraShape::Cube, EFloraLook::Chest, FTransform(Tilt, C, FVector(1.4, 0.9, 0.8)), BushCull, true);
		Add(EFloraShape::Cube, EFloraLook::Chest, FTransform(Tilt + FRotator(25.0, 0.0, 0.0), C + Tilt.RotateVector(FVector(-20.0, 0.0, 55.0)), FVector(1.45, 0.95, 0.15)), BushCull, false);
	};
	// Wyvern Peak: creatures frozen in blocks of ice (a dark shape seen through glowing ice).
	auto IceBlock = [&](double X, double Y)
	{
		const double S = Rng.FRandRange(2.5f, 4.5f);
		const FRotator Rot(Rng.FRandRange(-8.f, 8.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-8.f, 8.f));
		const FVector C = At(X, Y, S * 0.35);
		// The frozen thing: hunched body, head and a raised arm.
		Add(EFloraShape::Sphere, EFloraLook::Frozen, FTransform(Rot, C, FVector(S * 0.35, S * 0.3, S * 0.5)), BushCull * 2.f, false);
		Add(EFloraShape::Sphere, EFloraLook::Frozen, FTransform(Rot, C + Rot.RotateVector(FVector(0.0, 0.0, S * 32.0)), FVector(S * 0.18)), BushCull * 2.f, false);
		Add(EFloraShape::Cylinder, EFloraLook::Frozen, FTransform(Rot + FRotator(0.0, 0.0, 35.0), C + Rot.RotateVector(FVector(0.0, S * 18.0, S * 25.0)), FVector(S * 0.07, S * 0.07, S * 0.45)), BushCull * 2.f, false);
		Add(EFloraShape::Cube, EFloraLook::Ice, FTransform(Rot, C, FVector(S * 0.8, S * 0.7, S)), BushCull * 2.f, true);
	};

	// Once the real CC0 models are imported (SnowmanScatter places them), the
	// basic-shape trees and bushes in the plain wilds step back to a few.
	// Real meshes (Poly Haven, or Branden's Fab packs via SnowmanScatter) replace the basic shapes kind by kind.
	const bool bRealModels = ASnowmanScatter::Has(TEXT("tree")) || FPaths::FileExists(FPaths::ProjectContentDir() / TEXT("World/PolyHaven/manifest.txt"));
	const bool bRealDeadTrees = ASnowmanScatter::Has(TEXT("deadtree"));
	const bool bRealSnowTrees = ASnowmanScatter::Has(TEXT("snowtree"));
	const bool bRealGrass = ASnowmanScatter::Has(TEXT("grass"));
	const bool bRealDeadGrass = ASnowmanScatter::Has(TEXT("deadgrass"));
	const double WildsKeep = bRealModels ? 0.0 : 1.0; // real CC0 trees replace the cone trees
	// Basic cone grass is the biggest instance count; real grass models replace most of it.
	const double GrassKeep = bRealGrass ? 0.0 : bRealModels ? 0.35 : 1.0;
	const double Half = P.SizeMeters * 0.5 - 250.0;
	constexpr double Cell = 12.0;
	int32 Trees = 0, Dead = 0, Bushes = 0, Grass = 0;
	for (double Y = -Half; Y < Half; Y += Cell)
	{
		for (double X = -Half; X < Half; X += Cell)
		{
			const double JX = X + Rng.FRandRange(-0.45f, 0.45f) * Cell, JY = Y + Rng.FRandRange(-0.45f, 0.45f) * Cell;
			const double H = Gen->Height(JX, JY);
			if (H < P.WaterLevel + 1.5 || JX * JX + JY * JY < 60.0 * 60.0)
			{
				continue;
			}
			const terrain::ZoneWeights Z = Gen->Zones(JX, JY);
			if (Z.City > 0.12 || Z.Fae > 0.5)
			{
				continue;
			}
			if (ASnowmanRuins::NearSite(JX, JY, 20.0) || terrain::ZoneLayout::InPond(JX, JY, 4.0))
			{
				continue; // the ruins stand in their own clearings
			}
			if (Z.Desert > 0.3)
			{
				double TLX0, TLY0;
				terrain::TempleLayout::ToLocal(JX, JY, TLX0, TLY0);
				if (TLX0 * TLX0 + TLY0 * TLY0 < 170.0 * 170.0 || Gen->TrailDistance(JX, JY) < 8.0)
				{
					continue;
				}
				const float R = Rng.FRand();
				// Treasure lands: one patch of the desert is strewn with lost hoards.
				const double Hoard = Gen->Fbm(JX / 260.0 + 70.0, JY / 260.0 - 30.0, 2);
				if (R < 0.012f) { Cactus(JX, JY); ++Bushes; }
				else if (R < 0.016f) { Bones(JX, JY); }
				else if (R < 0.016f + (Hoard > 0.2 ? 0.02f : 0.002f)) { Treasure(JX, JY); }
				else if (R < 0.045f) { Boulder(JX, JY, Rng.FRandRange(0.8f, 3.f), EFloraLook::Sandstone); }
				else if (R < 0.07f) { Bush(JX, JY, EFloraLook::GrassDry); }
				continue;
			}
			double TLX, TLY;
			terrain::TempleLayout::ToLocal(JX, JY, TLX, TLY);
			if (TLX * TLX + TLY * TLY < 170.0 * 170.0)
			{
				continue;
			}
			if (Cave && FVector2D::Distance(FVector2D(JX, JY), FVector2D(Cave->Entrance().X, Cave->Entrance().Y)) < 45.0)
			{
				continue;
			}
			// The elf village has its own colossal trees: only grass grows between them.
			if (terrain::ZoneLayout::InElfVillage(JX, JY))
			{
				if (Rng.FRand() < 0.35f) { GrassClump(JX, JY, EFloraLook::Grass); ++Grass; }
				continue;
			}
			// Keep the dirt trails open.
			if (Gen->TrailDistance(JX, JY) < terrain::Generator::TrailHalfWidth + 3.0)
			{
				continue;
			}
			const double DX = (Gen->Height(JX + 3.0, JY) - Gen->Height(JX - 3.0, JY)) / 6.0;
			const double DY = (Gen->Height(JX, JY + 3.0) - Gen->Height(JX, JY - 3.0)) / 6.0;
			const double Slope = 1.0 - 1.0 / FMath::Sqrt(DX * DX + DY * DY + 1.0);
			if (Slope > 0.45)
			{
				continue;
			}
			const double Forest = FMath::SmoothStep(-0.2, 0.3, Gen->Fbm(JX / 650.0 + 12.0, JY / 650.0 - 4.0, 3));
			const float Roll = Rng.FRand();
			if (!bRealModels && Rng.FRand() < 0.012f + 0.03f * FMath::SmoothStep(0.2, 0.6, Slope))
			{
				Boulder(JX, JY, Rng.FRandRange(0.8f, 3.5f), H < 350.0 && Z.Haunted < 0.3 ? EFloraLook::MossRock : EFloraLook::Rock);
			}
			if (Z.Haunted > 0.45)
			{
				if (Slope < 0.2 && Rng.FRand() < 0.0012f) { Graveyard(JX, JY); }
				const float Extra = Rng.FRand();
				if (Extra < 0.004f) { Skeleton(JX, JY); }
				else if (Extra < 0.009f) { Skulls(JX, JY); }
				else if (Extra < 0.0105f) { BlueFire(JX, JY); }
				else if (Extra < 0.0135f && Slope < 0.08) { Bog(JX, JY); }
				if (!bRealDeadTrees && Roll < 0.07) { DeadTree(JX, JY); ++Dead; }
				else if (Roll < 0.085) { Bush(JX, JY, EFloraLook::GrassDry); ++Bushes; }
				else if (!bRealDeadGrass && Roll < 0.085 + 0.12 * (bRealModels ? 0.35 : 1.0)) { GrassClump(JX, JY, EFloraLook::GrassDry); ++Grass; }
				continue;
			}
			if (Z.Bright > 0.45)
			{
				if (!bRealModels && Roll < 0.035) { Broadleaf(JX, JY, EFloraLook::LeafBright); ++Trees; }
				else if (!bRealModels && Roll < 0.08) { Bush(JX, JY, EFloraLook::LeafBright); ++Bushes; }
				else if (Roll < 0.08 + 0.15 * GrassKeep) { GrassClump(JX, JY, EFloraLook::Grass); ++Grass; }
				continue;
			}
			// Wyvern Peak and the high snowfields: snow-laden pines and frozen creatures.
			if (Z.Peak > 0.3 || H > 560.0)
			{
				if (!bRealSnowTrees && H < 900.0 && Slope < 0.35 && Roll < 0.07f) { Pine(JX, JY, H, true); ++Trees; }
				else if (Slope < 0.25 && Roll < 0.074f) { IceBlock(JX, JY); }
				continue;
			}
			const double Alpine = FMath::SmoothStep(380.0, 620.0, H);
			// The start area is a full, lush wood around the camp meadow.
			const double Near = 1.0 - FMath::SmoothStep(250.0, 1100.0, FMath::Sqrt(JX * JX + JY * JY));
			const double Keep = WildsKeep, GKeep = FMath::Lerp(GrassKeep, 1.0, Near);
			const double Wood = FMath::Max(Forest, Near * 0.8);
			const double TreeChance = (0.04 + Wood * 0.22) * (1.0 - Alpine * 0.7) * (Slope < 0.3 ? 1.0 : 0.3) * Keep;
			if (Roll < TreeChance)
			{
				const bool bPine = H > 260.0 || Rng.FRand() < 0.6f;
				if (bPine) Pine(JX, JY, H, H > 420.0);
				else Broadleaf(JX, JY, Rng.FRand() < 0.12f ? EFloraLook::LeafAutumn : EFloraLook::Leaf);
				++Trees;
			}
			else if (Roll < TreeChance + 0.06 * (1.0 - Alpine) * Keep)
			{
				Bush(JX, JY, EFloraLook::Bush);
				++Bushes;
			}
			else if (Roll < TreeChance + 0.06 + 0.1 * GKeep * (1.0 - Alpine))
			{
				GrassClump(JX, JY, H > 300.0 ? EFloraLook::GrassDry : EFloraLook::Grass);
				++Grass;
			}
		}
	}

	for (TPair<int32, FBucket>& It : Buckets)
	{
		const int32 Shape = It.Key / 64, Look = It.Key % 64;
		UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		HISM->SetupAttachment(RootComponent);
		HISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Look]) HISM->SetMaterial(0, Mats[Look]);
		HISM->SetMobility(EComponentMobility::Static);
		HISM->SetCullDistances(static_cast<int32>(It.Value.Cull * 0.8f), static_cast<int32>(It.Value.Cull));
		HISM->SetCastShadow(It.Value.Cull > BushCull); // only trees and rocks cast shadows (perf)
		if (It.Value.bSolid)
		{
			HISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			HISM->SetCollisionProfileName(TEXT("BlockAll"));
		}
		else
		{
			HISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		HISM->RegisterComponent();
		HISM->AddInstances(It.Value.Xf, false, true);
		Parts.Add(HISM);
	}
	for (const FVector& L : BlueLights)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetWorldLocation(L);
		Light->SetLightColor(FLinearColor(0.3f, 0.55f, 1.f));
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(90.f);
		Light->SetAttenuationRadius(2000.f);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(0.6f);
		Light->RegisterComponent();
	}
	for (const FVector& L : GraveLights)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetWorldLocation(L);
		Light->SetLightColor(FLinearColor(0.45f, 1.f, 0.55f));
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(60.f);
		Light->SetAttenuationRadius(2200.f);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(0.4f);
		Light->RegisterComponent();
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Flora: %d trees, %d dead trees, %d bushes, %d grass clumps, %d graveyards with lanterns"), Trees, Dead, Bushes, Grass, GraveLights.Num());
}

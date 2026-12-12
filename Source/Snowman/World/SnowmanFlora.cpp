#include "SnowmanFlora.h"

#include "CaveLayout.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class EFloraShape : uint8 { Cylinder, Cone, Sphere, Cube, Count };
enum class EFloraLook : uint8 { Bark, DeadBark, PineDark, PineLight, Leaf, LeafBright, LeafAutumn, Bush, Grass, GrassDry, SnowCap, Rock, MossRock, Grave, Count };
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
};
// Cull distances (cm): grass close, bushes mid, trees far.
constexpr float GrassCull = 9000.f, BushCull = 30000.f, TreeCull = 150000.f;
constexpr float FloraUU = 100.f;
}

ASnowmanFlora::ASnowmanFlora()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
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
		for (int32 I = 0; I < static_cast<int32>(EFloraLook::Count); ++I)
		{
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
		FBucket& B = Buckets.FindOrAdd(static_cast<int32>(S) * 16 + static_cast<int32>(L));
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
		for (int32 B = 0; B < 3; ++B)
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
	};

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
			if (Z.City > 0.12 || Z.Desert > 0.3 || Z.Fae > 0.5)
			{
				continue;
			}
			double TLX, TLY;
			terrain::TempleLayout::ToLocal(JX, JY, TLX, TLY);
			if (TLX * TLX + TLY * TLY < 120.0 * 120.0)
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
			if (Rng.FRand() < 0.012f + 0.03f * FMath::SmoothStep(0.2, 0.6, Slope))
			{
				Boulder(JX, JY, Rng.FRandRange(0.8f, 3.5f), H < 350.0 && Z.Haunted < 0.3 ? EFloraLook::MossRock : EFloraLook::Rock);
			}
			if (Z.Haunted > 0.45)
			{
				if (Slope < 0.2 && Rng.FRand() < 0.0012f) { Graveyard(JX, JY); }
				if (Roll < 0.22) { DeadTree(JX, JY); ++Dead; }
				else if (Roll < 0.24) { Bush(JX, JY, EFloraLook::GrassDry); ++Bushes; }
				else if (Roll < 0.45) { GrassClump(JX, JY, EFloraLook::GrassDry); ++Grass; }
				continue;
			}
			if (Z.Bright > 0.45)
			{
				if (Roll < 0.035) { Broadleaf(JX, JY, EFloraLook::LeafBright); ++Trees; }
				else if (Roll < 0.08) { Bush(JX, JY, EFloraLook::LeafBright); ++Bushes; }
				else if (Roll < 0.5) { GrassClump(JX, JY, EFloraLook::Grass); ++Grass; }
				continue;
			}
			if (H > 720.0)
			{
				continue; // bare rock and snow up high
			}
			const double Alpine = FMath::SmoothStep(380.0, 620.0, H);
			const double TreeChance = (0.04 + Forest * 0.22) * (1.0 - Alpine * 0.7) * (Slope < 0.3 ? 1.0 : 0.3);
			if (Roll < TreeChance)
			{
				const bool bPine = H > 260.0 || Rng.FRand() < 0.6f;
				if (bPine) Pine(JX, JY, H, H > 560.0);
				else Broadleaf(JX, JY, Rng.FRand() < 0.12f ? EFloraLook::LeafAutumn : EFloraLook::Leaf);
				++Trees;
			}
			else if (Roll < TreeChance + 0.06 * (1.0 - Alpine))
			{
				Bush(JX, JY, EFloraLook::Bush);
				++Bushes;
			}
			else if (Roll < TreeChance + 0.06 + 0.3 * (1.0 - Alpine))
			{
				GrassClump(JX, JY, H > 300.0 ? EFloraLook::GrassDry : EFloraLook::Grass);
				++Grass;
			}
		}
	}

	for (TPair<int32, FBucket>& It : Buckets)
	{
		const int32 Shape = It.Key / 16, Look = It.Key % 16;
		UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		HISM->SetupAttachment(RootComponent);
		HISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Look]) HISM->SetMaterial(0, Mats[Look]);
		HISM->SetMobility(EComponentMobility::Static);
		HISM->SetCullDistances(static_cast<int32>(It.Value.Cull * 0.8f), static_cast<int32>(It.Value.Cull));
		HISM->SetCastShadow(It.Value.Cull > GrassCull);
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
	UE_LOG(LogSnowmanWorld, Log, TEXT("Flora: %d trees, %d dead trees, %d bushes, %d grass clumps"), Trees, Dead, Bushes, Grass);
}

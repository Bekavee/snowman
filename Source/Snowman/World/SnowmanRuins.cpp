#include "SnowmanRuins.h"

#include "CaveLayout.h"
#include "LootChest.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

TArray<FVector2D> ASnowmanRuins::SiteList;

namespace
{
enum class ERuinShape : uint8 { Cube, Cylinder, Count };
enum class ERuinStone : uint8 { Stone, Moss, Sand, Dark, Count };
struct FRuinStoneInfo { const TCHAR* Slot; FLinearColor Tint; };
const FRuinStoneInfo RuinStones[] = {
	{ TEXT("stonewall"), FLinearColor(0.32f, 0.31f, 0.29f) }, // weathered grey stone
	{ TEXT("stonewall"), FLinearColor(0.20f, 0.24f, 0.15f) }, // moss-grown blocks
	{ TEXT("sandstone"), FLinearColor(0.55f, 0.40f, 0.26f) }, // desert sandstone
	{ TEXT("stonewall"), FLinearColor(0.20f, 0.20f, 0.21f) }, // dark haunted stone (texture still reads)
};
constexpr float RuinUU = 100.f;
constexpr float RuinCull = 70000.f;
} // namespace

ASnowmanRuins::ASnowmanRuins()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
}

bool ASnowmanRuins::NearSite(double X, double Y, double Pad)
{
	for (const FVector2D& S : SiteList)
	{
		if (FVector2D::DistSquared(S, FVector2D(X, Y)) < Pad * Pad)
		{
			return true;
		}
	}
	return false;
}

void ASnowmanRuins::Build(const ASnowmanTerrain& Terrain)
{
	const terrain::Generator* Gen = Terrain.GetGenerator();
	UWorld* World = GetWorld();
	if (!Gen || !World)
	{
		return;
	}
	SiteList.Reset();
	const terrain::CaveLayout* Cave = Terrain.GetCave();
	const terrain::Params& P = Gen->GetParams();
	const double BaseZ = Terrain.GetActorLocation().Z;

	UStaticMesh* Meshes[static_cast<int32>(ERuinShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
	};
	UMaterialInterface* Mats[static_cast<int32>(ERuinStone::Count)] = {};
	if (UMaterialInterface* Base = snowman_world::BuildingMaterial())
	{
		for (int32 I = 0; I < static_cast<int32>(ERuinStone::Count); ++I)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Tint"), RuinStones[I].Tint);
			M->SetScalarParameterValue(TEXT("Tile"), 250.f);
			float Avg = 0.18f;
			if (UTexture2D* Tex = snowman_world::LoadWorldTexture(RuinStones[I].Slot, Avg))
			{
				M->SetTextureParameterValue(TEXT("Tex"), Tex);
				M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
				const FLinearColor& T = RuinStones[I].Tint;
				const float Lum = T.R * 0.3f + T.G * 0.59f + T.B * 0.11f;
				// Keep the texture's detail, steer its brightness and hue to the tint.
				M->SetVectorParameterValue(TEXT("Tint"), T * (FMath::Clamp(Lum / (2.f * Avg), 0.2f, 2.f) / FMath::Max(Lum, 0.01f)));
			}
			Mats[I] = M;
		}
	}

	TMap<int32, TArray<FTransform>> Pieces; // key = shape * 8 + stone
	FRandomStream Rng(P.Seed ^ 0x2B1A5u);

	// --- Site layout helpers. Local meters: X forward (the entrance side), Y left.
	FVector2D C;
	double Cs = 1.0, Sn = 0.0, YawDeg = 0.0;
	ERuinStone Stone = ERuinStone::Stone;
	auto ToWorld = [&](double LX, double LY) { return FVector2D(C.X + LX * Cs - LY * Sn, C.Y + LX * Sn + LY * Cs); };
	// On the floating island the ground is the island's own mesh, found by a trace.
	bool bOnIsland = false;
	auto GroundCm = [&](double WX, double WY) -> FVector
	{
		if (bOnIsland)
		{
			FHitResult Hit;
			const FVector From(WX * RuinUU, WY * RuinUU, (terrain::ZoneLayout::IslandZ + 150.0) * RuinUU);
			if (World->LineTraceSingleByChannel(Hit, From, From - FVector(0, 0, 300.0 * RuinUU), ECC_WorldStatic))
			{
				return Hit.ImpactPoint;
			}
		}
		return FVector(WX * RuinUU, WY * RuinUU, BaseZ + Gen->Height(WX, WY) * RuinUU);
	};
	auto PickStone = [&]() { return (Stone == ERuinStone::Stone && Rng.FRand() < 0.3f) ? ERuinStone::Moss : Stone; };
	auto Add = [&](ERuinShape Shape, const FTransform& Xf)
	{
		Pieces.FindOrAdd(static_cast<int32>(Shape) * 8 + static_cast<int32>(PickStone())).Add(Xf);
	};
	// A block standing on the ground at local (LX, LY): size in meters, sunk a little.
	auto Block = [&](double LX, double LY, double SX, double SY, double SZ, double ExtraYaw = 0.0, double Tilt = 0.0)
	{
		const FVector2D W = ToWorld(LX, LY);
		const FVector G = GroundCm(W.X, W.Y);
		Add(ERuinShape::Cube, FTransform(FRotator(Tilt, YawDeg + ExtraYaw, Tilt * 0.5), G + FVector(0, 0, (SZ * 0.5 - 0.25) * RuinUU), FVector(SX, SY, SZ)));
	};
	auto Pillar = [&](double LX, double LY, double H, double R)
	{
		const FVector2D W = ToWorld(LX, LY);
		const FVector G = GroundCm(W.X, W.Y);
		Add(ERuinShape::Cube, FTransform(FRotator(0.0, YawDeg, 0.0), G + FVector(0, 0, 0.15 * RuinUU), FVector(R * 2.6, R * 2.6, 0.6)));
		Add(ERuinShape::Cylinder, FTransform(FRotator(Rng.FRandRange(-2.f, 2.f), 0.0, Rng.FRandRange(-2.f, 2.f)), G + FVector(0, 0, H * 0.5 * RuinUU), FVector(R * 2.0, R * 2.0, H)));
	};
	auto Toppled = [&](double LX, double LY, double Len, double R)
	{
		const FVector2D W = ToWorld(LX, LY);
		const FVector G = GroundCm(W.X, W.Y);
		Add(ERuinShape::Cylinder, FTransform(FRotator(90.0, YawDeg + Rng.FRandRange(-60.f, 60.f), 0.0), G + FVector(0, 0, R * 0.8 * RuinUU), FVector(R * 2.0, R * 2.0, Len)));
	};
	auto Rubble = [&](double LX, double LY, int32 N, double Spread)
	{
		for (int32 I = 0; I < N; ++I)
		{
			const double S = Rng.FRandRange(0.3f, 0.95f);
			const FVector2D W = ToWorld(LX + Rng.FRandRange(-Spread, Spread), LY + Rng.FRandRange(-Spread, Spread));
			Add(ERuinShape::Cube, FTransform(FRotator(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-30.f, 30.f)),
				GroundCm(W.X, W.Y) + FVector(0, 0, S * 0.2 * RuinUU), FVector(S * 1.3, S, S * 0.8)));
		}
	};
	// A broken wall from A to B (local meters), jagged top, with gaps and an optional doorway.
	auto WallRun = [&](FVector2D A, FVector2D B, double MaxH, double DoorAt = -1.0)
	{
		const double Len = FVector2D::Distance(A, B);
		const FVector2D Dir = (B - A) / FMath::Max(Len, 0.01);
		const double WallYaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
		double H = MaxH * Rng.FRandRange(0.4f, 1.f);
		for (double T = 0.8; T < Len; T += 1.6)
		{
			H = FMath::Clamp(H + Rng.FRandRange(-1.1f, 1.1f), 0.5, MaxH);
			if ((DoorAt >= 0.0 && FMath::Abs(T - DoorAt) < 1.4) || Rng.FRand() < 0.12f)
			{
				continue;
			}
			const FVector2D Q = A + Dir * T;
			Block(Q.X, Q.Y, 1.65, 0.9, H, WallYaw);
			if (Rng.FRand() < 0.25f)
			{
				// A loose block perched on the broken top.
				const FVector2D W = ToWorld(Q.X, Q.Y);
				Add(ERuinShape::Cube, FTransform(FRotator(Rng.FRandRange(-12.f, 12.f), YawDeg + WallYaw + Rng.FRandRange(-20.f, 20.f), 0.0),
					GroundCm(W.X, W.Y) + FVector(0, 0, (H + 0.1) * RuinUU), FVector(0.8, 0.7, 0.5)));
			}
		}
		if (Rng.FRand() < 0.7f)
		{
			// Fallen stones at the foot of the wall.
			const FVector2D Mid = (A + B) * 0.5 + FVector2D(-Dir.Y, Dir.X) * 1.8;
			Rubble(Mid.X, Mid.Y, 5, Len * 0.35);
		}
	};
	auto Slabs = [&](double HX, double HY)
	{
		for (double X = -HX + 1.0; X < HX; X += 2.0)
		{
			for (double Y = -HY + 1.0; Y < HY; Y += 2.0)
			{
				if (Rng.FRand() < 0.3f) continue;
				Block(X, Y, 1.92, 1.92, 0.5, Rng.FRandRange(-3.f, 3.f), Rng.FRand() < 0.2f ? Rng.FRandRange(-6.f, 6.f) : 0.0);
			}
		}
	};
	int32 Chests = 0;
	auto Chest = [&](double LX, double LY, double FaceLX, double FaceLY, bool bWorldSpot = false)
	{
		const FVector2D W = bWorldSpot ? FVector2D(LX, LY) : ToWorld(LX, LY);
		const FVector2D F = bWorldSpot ? FVector2D(FaceLX, FaceLY) : ToWorld(FaceLX, FaceLY);
		const FVector At = GroundCm(W.X, W.Y) + FVector(0, 0, 5.f);
		const FTransform Xf(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(F.Y - W.Y, F.X - W.X)), 0.f), At);
		if (ALootChest* Box = World->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), Xf))
		{
			Box->SetKind(Rng.FRand() < 0.22f ? EChestKind::Gilded : EChestKind::Wooden);
			Box->FinishSpawning(Xf);
			++Chests;
		}
	};

	// --- The four kinds of ruin.
	auto Keep = [&]()
	{
		const double H = 7.0, MaxH = Rng.FRandRange(3.5f, 6.f);
		WallRun(FVector2D(H, -H), FVector2D(H, H), MaxH, H); // front, with the doorway
		WallRun(FVector2D(-H, -H), FVector2D(-H, H), MaxH);
		WallRun(FVector2D(-H, H), FVector2D(H, H), MaxH);
		if (Rng.FRand() < 0.6f) WallRun(FVector2D(-H, -H), FVector2D(H, -H), MaxH * 0.6); // side half fallen
		for (const FVector2D& K : { FVector2D(H, H), FVector2D(H, -H), FVector2D(-H, H), FVector2D(-H, -H) })
		{
			Block(K.X, K.Y, 1.5, 1.5, MaxH + Rng.FRandRange(-1.5f, 1.5f));
		}
		Slabs(H - 1.0, H - 1.0);
		Rubble(H + 4.0, -3.0, 8, 3.0);
		if (Rng.FRand() < 0.55f) Chest(-H + 1.6, -H + 1.6, 0.0, 0.0); // tucked in the back corner
	};
	auto Colonnade = [&]()
	{
		for (int32 Row = -1; Row <= 1; Row += 2)
		{
			double PrevH = 0.0;
			for (int32 I = 0; I < 5; ++I)
			{
				const double X = -8.0 + I * 4.0, Y = Row * 4.0;
				const float Roll = Rng.FRand();
				double Hh = 0.0;
				if (Roll < 0.15f) { Toppled(X + 2.0, Y + Row * 2.5, Rng.FRandRange(3.f, 5.5f), 0.45); Pillar(X, Y, 0.6, 0.45); }
				else if (Roll < 0.55f) { Hh = Rng.FRandRange(0.8f, 2.8f); Pillar(X, Y, Hh, 0.45); }
				else { Hh = Rng.FRandRange(5.f, 6.2f); Pillar(X, Y, Hh, 0.45); }
				if (Hh > 4.9 && PrevH > 4.9)
				{
					// A lintel still spanning two standing columns.
					const FVector2D W = ToWorld(X - 2.0, Y);
					Add(ERuinShape::Cube, FTransform(FRotator(0.0, YawDeg, 0.0), GroundCm(W.X, W.Y) + FVector(0, 0, (FMath::Min(Hh, PrevH) + 0.3) * RuinUU), FVector(4.6, 1.1, 0.7)));
				}
				PrevH = Hh;
			}
		}
		Slabs(10.0, 5.0);
		Rubble(0.0, 0.0, 10, 8.0);
		if (Rng.FRand() < 0.45f) Chest(-10.5, 0.0, 0.0, 0.0); // at the far end, behind the steps
	};
	auto Arch = [&]()
	{
		const double Ph = Rng.FRandRange(5.f, 6.5f);
		Block(0.0, -2.6, 1.3, 1.3, Ph);
		Block(0.0, 2.6, 1.3, 1.3, Ph);
		if (Rng.FRand() < 0.6f)
		{
			const FVector2D W = ToWorld(0.0, 0.0);
			Add(ERuinShape::Cube, FTransform(FRotator(0.0, YawDeg + 90.0, 0.0), GroundCm(W.X, W.Y) + FVector(0, 0, (Ph + 0.45) * RuinUU), FVector(6.6, 1.4, 0.9)));
		}
		else
		{
			// The lintel lies broken in front of the arch.
			Block(2.5, -1.0, 1.4, 3.2, 0.9, 70.0, 8.0);
			Block(3.2, 2.0, 1.4, 2.6, 0.9, 110.0, -6.0);
		}
		WallRun(FVector2D(0.0, 3.4), FVector2D(-1.0, 10.0), Ph * 0.7);
		WallRun(FVector2D(0.0, -3.4), FVector2D(-1.5, -9.0), Ph * 0.5);
		Rubble(1.0, 0.0, 7, 4.0);
		if (Rng.FRand() < 0.5f) Chest(-2.2, 6.5, 0.0, 6.5); // behind the wall stub
	};
	auto Tower = [&]()
	{
		const double R = 3.4;
		for (int32 I = 0; I < 14; ++I)
		{
			if (I == 3 || Rng.FRand() < 0.1f) continue; // the way in, and fallen blocks
			const double A = I * 2.0 * PI / 14.0;
			Block(FMath::Cos(A) * R, FMath::Sin(A) * R, 1.6, 0.9, Rng.FRandRange(1.f, 5.f), FMath::RadiansToDegrees(A) + 90.0);
		}
		WallRun(FVector2D(0.0, R + 0.5), FVector2D(0.0, R + 12.0), 3.5);
		WallRun(FVector2D(R + 0.5, 0.0), FVector2D(R + 11.0, 0.0), 2.8);
		Rubble(-5.0, -3.0, 9, 3.5);
		if (Rng.FRand() < 0.6f) Chest(-1.0, 0.0, 1.0, 0.0); // inside the tower stump
	};

	// --- Pick the sites: a ring of ruins around the start camp, then the wider world.
	auto SiteOK = [&](double X, double Y) -> bool
	{
		const double H = Gen->Height(X, Y);
		if (H < P.WaterLevel + 2.0 || X * X + Y * Y < 160.0 * 160.0)
		{
			return false;
		}
		const terrain::ZoneWeights Z = Gen->Zones(X, Y);
		if (Z.Haunted > 0.4 && Rng.FRand() < 0.7f)
		{
			return false; // only a few ruins in the Haunted Forest, it has its graveyards
		}
		if (Z.City > 0.05 || Z.Fae > 0.4 || Z.Peak > 0.4 || terrain::ZoneLayout::InElfVillage(X, Y, 40.0))
		{
			return false;
		}
		double TX, TY;
		terrain::TempleLayout::ToLocal(X, Y, TX, TY);
		if (TX * TX + TY * TY < 250.0 * 250.0)
		{
			return false;
		}
		if (Cave && FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave->Entrance().X, Cave->Entrance().Y)) < 160.0)
		{
			return false;
		}
		if (Gen->TrailDistance(X, Y) < 16.0 || NearSite(X, Y, 160.0) || terrain::ZoneLayout::InPond(X, Y, 40.0))
		{
			return false;
		}
		for (const FVector2D& O : { FVector2D(11, 0), FVector2D(-11, 0), FVector2D(0, 11), FVector2D(0, -11), FVector2D(8, 8), FVector2D(-8, -8) })
		{
			if (FMath::Abs(Gen->Height(X + O.X, Y + O.Y) - H) > 3.0)
			{
				return false;
			}
		}
		return true;
	};
	auto PlaceSite = [&](double X, double Y)
	{
		const terrain::ZoneWeights Z = Gen->Zones(X, Y);
		Stone = Z.Desert > 0.3 ? ERuinStone::Sand : Z.Haunted > 0.4 ? ERuinStone::Dark : ERuinStone::Stone;
		C = FVector2D(X, Y);
		const double Yaw = Rng.FRandRange(0.f, 2.f * PI);
		Cs = FMath::Cos(Yaw);
		Sn = FMath::Sin(Yaw);
		YawDeg = FMath::RadiansToDegrees(Yaw);
		switch (Rng.RandHelper(4))
		{
		case 0: Keep(); break;
		case 1: Colonnade(); break;
		case 2: Arch(); break;
		default: Tower(); break;
		}
		SiteList.Add(C);
	};
	int32 NearCount = 0;
	for (int32 Try = 0; Try < 3000 && NearCount < 12; ++Try)
	{
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = Rng.FRandRange(220.f, 1300.f);
		const double X = FMath::Cos(A) * D, Y = FMath::Sin(A) * D;
		if (SiteOK(X, Y)) { PlaceSite(X, Y); ++NearCount; }
	}
	const double Half = P.SizeMeters * 0.5 - 350.0;
	int32 FarCount = 0;
	for (int32 Try = 0; Try < 8000 && FarCount < 55; ++Try)
	{
		const double X = Rng.FRandRange(-Half, Half), Y = Rng.FRandRange(-Half, Half);
		if (X * X + Y * Y < 1300.0 * 1300.0) continue;
		if (SiteOK(X, Y)) { PlaceSite(X, Y); ++FarCount; }
	}

	// --- Ruins on the floating island (built before us, so its collision is there).
	{
		using L = terrain::ZoneLayout;
		bOnIsland = true;
		int32 IslandSites = 0;
		for (int32 Try = 0; Try < 200 && IslandSites < 5; ++Try)
		{
			const double A = (IslandSites + Rng.FRandRange(0.f, 0.7f)) * 2.0 * PI / 5.0, D = L::IslandR * Rng.FRandRange(0.2f, 0.55f);
			const double X = L::IslandX + FMath::Cos(A) * D, Y = L::IslandY + FMath::Sin(A) * D;
			if (NearSite(X, Y, 110.0) || FVector2D::Distance(FVector2D(X, Y), FVector2D(L::IslandX, L::IslandY)) < 60.0)
			{
				continue; // keep the island's middle open (the -Start=Island landing spot)
			}
			PlaceSite(X, Y);
			++IslandSites;
		}
		bOnIsland = false;
	}

	// --- Hidden chests in quiet corners: away from trails, half hidden by a few stones.
	int32 Hidden = 0;
	for (int32 Try = 0; Try < 6000 && Hidden < 36; ++Try)
	{
		const bool bNear = Hidden < 6;
		const double A = Rng.FRandRange(0.f, 2.f * PI), D = bNear ? Rng.FRandRange(250.f, 1100.f) : Rng.FRandRange(300.f, Half);
		const double X = FMath::Cos(A) * D, Y = FMath::Sin(A) * D;
		if (FMath::Abs(X) > Half || FMath::Abs(Y) > Half) continue;
		const double H = Gen->Height(X, Y);
		const terrain::ZoneWeights Z = Gen->Zones(X, Y);
		if (H < P.WaterLevel + 2.0 || Z.City > 0.05 || terrain::ZoneLayout::InElfVillage(X, Y, 30.0) || terrain::ZoneLayout::InPond(X, Y, 20.0) || Gen->TrailDistance(X, Y) < 45.0 || NearSite(X, Y, 60.0))
		{
			continue;
		}
		double TX, TY;
		terrain::TempleLayout::ToLocal(X, Y, TX, TY);
		if (TX * TX + TY * TY < 150.0 * 150.0) continue;
		if (Cave && FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave->Entrance().X, Cave->Entrance().Y)) < 160.0) continue; // clear of the cave outcrop
		if (FMath::Abs(Gen->Height(X + 3.0, Y) - H) > 1.2 || FMath::Abs(Gen->Height(X, Y + 3.0) - H) > 1.2) continue;
		Stone = Z.Desert > 0.3 ? ERuinStone::Sand : Z.Haunted > 0.4 ? ERuinStone::Dark : ERuinStone::Stone;
		C = FVector2D(X, Y);
		const double Yaw = Rng.FRandRange(0.f, 2.f * PI);
		Cs = FMath::Cos(Yaw);
		Sn = FMath::Sin(Yaw);
		YawDeg = FMath::RadiansToDegrees(Yaw);
		// A low ring of stones the chest hides behind.
		Block(1.6, 0.0, 0.9, 2.4, 1.0, 0.0, 6.0);
		Block(0.4, 1.5, 1.6, 0.8, 0.8, 20.0, -5.0);
		Rubble(0.8, -1.2, 3, 0.8);
		Chest(-0.6, 0.0, -3.0, 0.0);
		++Hidden;
	}

	for (TPair<int32, TArray<FTransform>>& It : Pieces)
	{
		const int32 Shape = It.Key / 8, Look = It.Key % 8;
		UHierarchicalInstancedStaticMeshComponent* HISM = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
		HISM->SetupAttachment(RootComponent);
		HISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Look]) HISM->SetMaterial(0, Mats[Look]);
		HISM->SetMobility(EComponentMobility::Static);
		HISM->SetCullDistances(static_cast<int32>(RuinCull * 0.8f), static_cast<int32>(RuinCull));
		HISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		HISM->SetCollisionProfileName(TEXT("BlockAll"));
		HISM->RegisterComponent();
		HISM->AddInstances(It.Value, false, true);
		Parts.Add(HISM);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Ruins: %d sites (%d near the start), %d chests (%d hidden in the wilds)"), SiteList.Num(), NearCount, Chests, Hidden);
}

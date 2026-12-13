#include "SnowmanScatter.h"

TSet<FString> ASnowmanScatter::KindsFound;

#include "SnowmanRuins.h"

#include "CaveLayout.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"

#include <algorithm>
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Modules/ModuleManager.h"

namespace
{
struct FKindRule
{
	const TCHAR* Kind;
	double Spacing;   // meters between candidate spots
	int32 Max;        // instance cap for this kind
	float CullCm;     // draw distance
	bool bCollide;
};

const FKindRule Rules[] = {
	{ TEXT("tree"), 16.0, 14000, 45000.f, false },
	{ TEXT("rock"), 30.0, 8000, 35000.f, true },
	{ TEXT("bush"), 12.0, 8000, 5000.f, false },
	{ TEXT("debris"), 45.0, 2000, 15000.f, true },
	{ TEXT("deadtree"), 16.0, 6000, 45000.f, false },
	{ TEXT("snowtree"), 18.0, 6000, 45000.f, false },
	// Grass, dead grass and flowers are not scattered map-wide: ASnowmanGrassField
	// draws them only around the player.
};
constexpr double GrassCell = 12.0;   // meters
constexpr int32 GrassRing = 3;       // cells each way: about 40 m of grass around you
constexpr int32 TuftsPerCell = 110;
constexpr float GrassCullCm = 4200.f;
} // namespace

ASnowmanScatter::ASnowmanScatter()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static); // its instanced parts are static
}

void ASnowmanScatter::Build(const ASnowmanTerrain& Terrain)
{
	const terrain::Generator* Gen = Terrain.GetGenerator();
	const terrain::CaveLayout* Cave = Terrain.GetCave();
	if (!Gen)
	{
		return;
	}
	const double Start = FPlatformTime::Seconds();
	TMap<FString, TArray<UStaticMesh*>> ByKind;
	// Heavy scans only draw well through Nanite; skip a heavy mesh without it.
	auto Usable = [](UStaticMesh* Mesh, const FString& Path)
	{
		const int32 Tris = Mesh->GetNumTriangles(0);
		if (!Mesh->HasValidNaniteData() && Tris > 60000)
		{
			UE_LOG(LogSnowmanWorld, Warning, TEXT("World model %s skipped: %d triangles and no Nanite data"), *Path, Tris);
			return false;
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("World model %s: %d triangles, Nanite %s"), *Path, Tris, Mesh->HasValidNaniteData() ? TEXT("on") : TEXT("off"));
		return true;
	};

	// 1) CC0 Poly Haven models (Tools/import_world_models.py writes the manifest).
	const FString Manifest = FPaths::ProjectContentDir() / TEXT("World/PolyHaven/manifest.txt");
	TArray<FString> Lines;
	if (FFileHelper::LoadFileToStringArray(Lines, *Manifest))
	{
		for (const FString& Line : Lines)
		{
			FString Kind, Path;
			if (Line.TrimStartAndEnd().Split(TEXT(" "), &Kind, &Path))
			{
				if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path))
				{
					if (Usable(Mesh, Path)) ByKind.FindOrAdd(Kind).Add(Mesh);
				}
				else
				{
					UE_LOG(LogSnowmanWorld, Warning, TEXT("World model missing: %s"), *Path);
				}
			}
		}
	}
	else
	{
		UE_LOG(LogSnowmanWorld, Log, TEXT("No Poly Haven models (%s)."), *Manifest);
	}

	// 2) Fab packs from Branden's library: Content/World/FabFolders.txt lists
	//    "<kind> </Game/folder> [name filter]" per line (# for comments). Every
	//    static mesh under a folder (recursive) whose name contains the filter
	//    joins that kind, and a kind with Fab meshes uses only those (they
	//    replace the Poly Haven ones). Kinds: tree, rock, bush, debris, grass.
	{
		const FString FabList = FPaths::ProjectContentDir() / TEXT("World/FabFolders.txt");
		TArray<FString> FabLines;
		if (FFileHelper::LoadFileToStringArray(FabLines, *FabList))
		{
			IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			TMap<FString, TArray<UStaticMesh*>> FabByKind;
			TMap<FString, TArray<TArray<FAssetData>>> CandidatesByKind;
			for (const FString& Raw : FabLines)
			{
				const FString Line = Raw.TrimStartAndEnd();
				if (Line.IsEmpty() || Line.StartsWith(TEXT("#")))
				{
					continue;
				}
				TArray<FString> Parts;
				Line.ParseIntoArrayWS(Parts);
				if (Parts.Num() < 2)
				{
					continue;
				}
				const FString& Kind = Parts[0];
				FString Folder = Parts[1];
				Folder.RemoveFromEnd(TEXT("/"));
				const FString Filter = Parts.Num() > 2 ? Parts[2] : FString();
				Registry.ScanPathsSynchronous({ Folder }, false);
				FARFilter F;
				F.PackagePaths.Add(FName(*Folder));
				F.bRecursivePaths = true;
				F.ClassPaths.Add(UStaticMesh::StaticClass()->GetClassPathName());
				TArray<FAssetData> Found;
				Registry.GetAssets(F, Found);
				// Name filter, and skip impostor cards and collision helpers that come with tree packs.
				Found.RemoveAll([&Filter](const FAssetData& A)
				{
					const FString Name = A.AssetName.ToString();
					return (!Filter.IsEmpty() && !Name.Contains(Filter)) || Name.Contains(TEXT("Billboard")) || Name.Contains(TEXT("Impostor")) || Name.Contains(TEXT("Imposter")) || Name.StartsWith(TEXT("UCX_"));
				});
				FRandomStream Pick(0xFAB + Folder.Len());
				for (int32 I = Found.Num() - 1; I > 0; --I)
				{
					Found.Swap(I, Pick.RandRange(0, I));
				}
				UE_LOG(LogSnowmanWorld, Log, TEXT("Fab %s: %d candidate meshes in %s"), *Kind, Found.Num(), *Folder);
				CandidatesByKind.FindOrAdd(Kind).Add(MoveTemp(Found));
			}
			// At most 16 variants per kind, taken in turn from each of its folders
			// (so a big folder can't crowd out the others), the same each run.
			for (TPair<FString, TArray<TArray<FAssetData>>>& It : CandidatesByKind)
			{
				TArray<UStaticMesh*>& Out = FabByKind.FindOrAdd(It.Key);
				TArray<int32> Next;
				Next.SetNumZeroed(It.Value.Num());
				bool bAny = true;
				while (Out.Num() < 16 && bAny)
				{
					bAny = false;
					for (int32 L = 0; L < It.Value.Num() && Out.Num() < 16; ++L)
					{
						while (Next[L] < It.Value[L].Num())
						{
							const FAssetData& A = It.Value[L][Next[L]++];
							bAny = true;
							if (UStaticMesh* Mesh = Cast<UStaticMesh>(A.GetAsset()))
							{
								if (Usable(Mesh, A.GetObjectPathString()))
								{
									Out.Add(Mesh);
									break;
								}
							}
						}
					}
				}
				UE_LOG(LogSnowmanWorld, Log, TEXT("Fab %s: %d meshes from %d folders"), *It.Key, Out.Num(), It.Value.Num());
				if (Out.Num() == 0)
				{
					FabByKind.Remove(It.Key);
				}
			}
			for (TPair<FString, TArray<UStaticMesh*>>& It : FabByKind)
			{
				ByKind.Add(It.Key, It.Value);
			}
		}
	}
	KindsFound.Reset();
	for (const TPair<FString, TArray<UStaticMesh*>>& It : ByKind)
	{
		KindsFound.Add(It.Key);
	}
	if (ByKind.Num() == 0)
	{
		UE_LOG(LogSnowmanWorld, Log, TEXT("No world models; the basic flora stands in."));
		return;
	}

	const terrain::Params& P = Gen->GetParams();
	const double Half = P.SizeMeters * 0.5 - 300.0; // skip the outer wall of peaks
	const FVector Base = Terrain.GetActorLocation();
	FRandomStream Rng(P.Seed ^ 0x5CA77E2u);
	int32 Total = 0;

	for (const FKindRule& Rule : Rules)
	{
		const TArray<UStaticMesh*>* AllMeshes = ByKind.Find(Rule.Kind);
		if (!AllMeshes || AllMeshes->Num() == 0)
		{
			continue;
		}
		// At most 16 variants per kind (a pack can hold 100+ grass meshes; each
		// variant is its own draw batch and costs load time).
		TArray<UStaticMesh*> Picked = *AllMeshes;
		for (int32 I = Picked.Num() - 1; I > 0; --I)
		{
			Picked.Swap(I, Rng.RandRange(0, I));
		}
		Picked.SetNum(FMath::Min(Picked.Num(), 16));
		const TArray<UStaticMesh*>* Meshes = &Picked;
		TArray<TArray<FTransform>> PerMesh;
		PerMesh.SetNum(Meshes->Num());
		// Gather every candidate first and trim to the cap afterwards, so the cap
		// thins the whole map evenly (it used to fill rows from the south edge and
		// leave the north, including the start area, bare). Spots near the start
		// camp are always kept.
		struct FCandidate { int32 Mesh; FTransform Xf; bool bNear; };
		TArray<FCandidate> Candidates;
		const FString KindName(Rule.Kind);
		// Grid candidates, or (spacing 0, for grass) random spots, twice the cap.
		const bool bRandom = Rule.Spacing <= 0.0;
		const int32 GridN = bRandom ? 0 : FMath::CeilToInt(2.0 * Half / Rule.Spacing);
		const int64 SampleCount = bRandom ? static_cast<int64>(Rule.Max) * 2 : static_cast<int64>(GridN) * GridN;
		// Kinds that only grow in one zone sample only that zone's disc.
		const bool bHauntedOnly = KindName == TEXT("deadgrass");
		using ZL = terrain::ZoneLayout;
		for (int64 Sample = 0; Sample < SampleCount; ++Sample)
		{
			{
				double JX, JY;
				if (bRandom && bHauntedOnly)
				{
					const double A = Rng.FRandRange(0.f, 2.f * PI), D = (ZL::HauntedR + 200.0) * FMath::Sqrt(Rng.FRand());
					JX = ZL::HauntedX + FMath::Cos(A) * D;
					JY = ZL::HauntedY + FMath::Sin(A) * D;
				}
				else if (bRandom)
				{
					JX = Rng.FRandRange(-Half, Half);
					JY = Rng.FRandRange(-Half, Half);
				}
				else
				{
					JX = -Half + static_cast<double>(Sample % GridN) * Rule.Spacing + Rng.FRandRange(-0.45f, 0.45f) * Rule.Spacing;
					JY = -Half + static_cast<double>(Sample / GridN) * Rule.Spacing + Rng.FRandRange(-0.45f, 0.45f) * Rule.Spacing;
				}
				const double H = Gen->Height(JX, JY);
				if (H < P.WaterLevel + 1.5 || JX * JX + JY * JY < 70.0 * 70.0)
				{
					continue; // lakes and the start meadow stay clear
				}
				const terrain::ZoneWeights ZW = Gen->Zones(JX, JY);
				// Cheap per-kind rejects before the costly checks below.
				if ((KindName == TEXT("deadtree") || bHauntedOnly) ? ZW.Haunted <= 0.35
					: KindName == TEXT("snowtree") ? (H >= 900.0 || !(ZW.Peak > 0.3 || H > 450.0))
					: KindName == TEXT("grass") ? (ZW.Haunted >= 0.45 || ZW.Peak >= 0.4 || H >= 560.0)
					: (KindName == TEXT("tree") || KindName == TEXT("bush")) ? H >= 480.0
					: false)
				{
					continue;
				}
				if (ZW.City > 0.15 || ZW.Desert > 0.35 || terrain::ZoneLayout::InElfVillage(JX, JY, 10.0) || Gen->TrailDistance(JX, JY) < terrain::Generator::TrailHalfWidth + 3.0)
				{
					continue; // the city plateau has its own buildings
				}
				if (ASnowmanRuins::NearSite(JX, JY, 20.0) || terrain::ZoneLayout::InPond(JX, JY, 6.0))
				{
					continue; // keep the ruins clear
				}
				if (Cave && (Cave->InTunnel(JX, JY, H, -12.0) || Cave->InTunnel(JX, JY, H - 6.0, -12.0)))
				{
					continue; // keep the cave mouth open
				}
				const double DX = (Gen->Height(JX + 3.0, JY) - H) / 3.0;
				const double DY = (Gen->Height(JX, JY + 3.0) - H) / 3.0;
				const double Slope = 1.0 - 1.0 / FMath::Sqrt(DX * DX + DY * DY + 1.0);
				const bool bNeedsForest = KindName == TEXT("tree") || KindName == TEXT("bush") || KindName == TEXT("debris");
				const double Forest = bNeedsForest ? FMath::SmoothStep(-0.15, 0.35, Gen->Fbm(JX / 650.0 + 12.0, JY / 650.0 - 4.0, 3)) * 0.8 + Gen->Gloom(JX, JY, H) * 0.5 : 0.0;
				// The start area is a lush wood around the camp meadow.
				const double Near = 1.0 - FMath::SmoothStep(250.0, 1100.0, FMath::Sqrt(JX * JX + JY * JY));
				const terrain::ZoneWeights& Z = ZW;
				const bool bSnowy = Z.Peak > 0.3 || H > 450.0;
				double Chance = 0.0;
				if (KindName == TEXT("deadtree"))
				{
					Chance = (Z.Haunted > 0.35 && Slope < 0.35) ? 0.4 * Z.Haunted : 0.0;
				}
				else if (KindName == TEXT("snowtree"))
				{
					Chance = (bSnowy && H < 900.0 && Slope < 0.4) ? 0.3 : 0.0;
				}
				else if (KindName == TEXT("grass"))
				{
					Chance = (Z.Haunted < 0.45 && Z.Peak < 0.4 && H < 560.0 && Slope < 0.35) ? 0.9 : 0.0;
				}
				else if (KindName == TEXT("deadgrass"))
				{
					Chance = (Z.Haunted > 0.4 && Slope < 0.4) ? 0.9 : 0.0;
				}
				else if (KindName == TEXT("tree") && ((Has(TEXT("deadtree")) && Z.Haunted > 0.4) || (Has(TEXT("snowtree")) && bSnowy)))
				{
					Chance = 0.0; // those areas get their own trees
				}
				else if (KindName == TEXT("tree"))
				{
					// Real trees everywhere below the snowline now (the cone trees are gone), thick in woods,
					// scattered groves in Sunmeadow, a full wood near the start.
					Chance = (H < 480.0 && Slope < 0.3) ? FMath::Max3(Forest * 0.7, Near * 0.6, 0.12 + Z.Bright * 0.15) * (1.0 - FMath::SmoothStep(380.0, 480.0, H)) : 0.0;
				}
				else if (KindName == TEXT("rock"))
				{
					Chance = (H < 700.0) ? 0.06 + FMath::SmoothStep(0.15, 0.45, Slope) * 0.5 : 0.02;
				}
				else if (KindName == TEXT("bush"))
				{
					Chance = (H < 450.0 && Slope < 0.35) ? FMath::Max(Forest * 0.45, Near * 0.5) + 0.04 : 0.0;
				}
				else
				{
					Chance = (H < 450.0 && Slope < 0.3) ? Forest * 0.35 : 0.0;
				}
				if (Rng.FRand() >= Chance)
				{
					continue;
				}
				const bool bRock = KindName == TEXT("rock");
				const bool bGrass = KindName.EndsWith(TEXT("grass"));
				const float Scale = bRock ? Rng.FRandRange(0.6f, 2.8f) : bGrass ? Rng.FRandRange(0.8f, 1.3f) : Rng.FRandRange(0.75f, 1.35f);
				FRotator Rot(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
				if (bRock || KindName == TEXT("debris"))
				{
					// Lean with the ground.
					Rot.Pitch = FMath::RadiansToDegrees(FMath::Atan(DX)) * -0.7f;
					Rot.Roll = FMath::RadiansToDegrees(FMath::Atan(DY)) * 0.7f;
				}
				else
				{
					Rot.Pitch = Rng.FRandRange(-3.f, 3.f);
					Rot.Roll = Rng.FRandRange(-3.f, 3.f);
				}
				const double Sink = bRock ? 0.3 * Scale : bGrass ? 0.05 : 0.4;
				const FVector At = Base + FVector(JX, JY, H - Sink) * 100.0;
				Candidates.Add({ Rng.RandRange(0, Meshes->Num() - 1), FTransform(Rot, At, FVector(Scale)), Near > 0.3 });
			}
		}
		// Near-start spots first, the rest shuffled, then cut to the cap.
		for (int32 I = Candidates.Num() - 1; I > 0; --I)
		{
			Candidates.Swap(I, Rng.RandRange(0, I));
		}
		std::stable_partition(Candidates.GetData(), Candidates.GetData() + Candidates.Num(), [](const FCandidate& C) { return C.bNear; });
		const int32 Placed = FMath::Min(Candidates.Num(), Rule.Max);
		for (int32 I = 0; I < Placed; ++I)
		{
			PerMesh[Candidates[I].Mesh].Add(Candidates[I].Xf);
		}
		for (int32 M = 0; M < Meshes->Num(); ++M)
		{
			if (PerMesh[M].Num() == 0)
			{
				continue;
			}
			UHierarchicalInstancedStaticMeshComponent* Layer = NewObject<UHierarchicalInstancedStaticMeshComponent>(this);
			Layer->SetupAttachment(RootComponent);
			Layer->SetStaticMesh((*Meshes)[M]);
			Layer->SetMobility(EComponentMobility::Static);
			Layer->SetCullDistances(0, static_cast<int32>(Rule.CullCm));
			Layer->SetCollisionEnabled(Rule.bCollide ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
			Layer->SetCastShadow(Rule.CullCm > 30000.f); // only trees and rocks cast shadows (perf)
			Layer->WorldPositionOffsetDisableDistance = 3000; // leaves stop swaying beyond 30 m
			Layer->RegisterComponent();
			Layer->AddInstances(PerMesh[M], false, true);
			ScatterLayers.Add(Layer);
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("Scatter: %d %s from %d models"), Placed, Rule.Kind, Meshes->Num());
		Total += Placed;
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Scatter done: %d instances in %.1f s"), Total, FPlatformTime::Seconds() - Start);

	// Grass around the player.
	const TArray<UStaticMesh*> NoMeshes;
	const TArray<UStaticMesh*>* GreenGrass = ByKind.Find(TEXT("grass"));
	const TArray<UStaticMesh*>* DeadGrass = ByKind.Find(TEXT("deadgrass"));
	const TArray<UStaticMesh*>* Flowers = ByKind.Find(TEXT("flower"));
	if (GreenGrass || DeadGrass)
	{
		if (ASnowmanGrassField* Field = GetWorld()->SpawnActor<ASnowmanGrassField>(FVector::ZeroVector, FRotator::ZeroRotator))
		{
			Field->Init(Terrain, GreenGrass ? *GreenGrass : NoMeshes, DeadGrass ? *DeadGrass : NoMeshes, Flowers ? *Flowers : NoMeshes);
		}
	}
}

ASnowmanGrassField::ASnowmanGrassField()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.2f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanGrassField::Init(const ASnowmanTerrain& Terrain, const TArray<UStaticMesh*>& InGreen, const TArray<UStaticMesh*>& InDead, const TArray<UStaticMesh*>& InFlowers)
{
	Gen = Terrain.GetGenerator();
	BaseZ = Terrain.GetActorLocation().Z;
	auto AddLayers = [this](const TArray<UStaticMesh*>& Meshes, int32 MaxVariants)
	{
		int32 Made = 0;
		for (UStaticMesh* Mesh : Meshes)
		{
			if (!Mesh || Made >= MaxVariants) continue;
			UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
			ISM->SetupAttachment(RootComponent);
			ISM->SetStaticMesh(Mesh);
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetCastShadow(false);
			ISM->SetCullDistances(static_cast<int32>(GrassCullCm * 0.75f), static_cast<int32>(GrassCullCm));
			ISM->WorldPositionOffsetDisableDistance = 2000;
			ISM->RegisterComponent();
			GrassLayers.Add(ISM);
			++Made;
		}
		return Made;
	};
	// Few variants: each is a draw batch, and a ring of grass doesn't need many.
	NumGreen = AddLayers(InGreen, 6);
	NumDead = AddLayers(InDead, 4);
	NumFlowers = AddLayers(InFlowers, 4);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Grass field: %d green, %d dead, %d flower variants, %d m around the player"), NumGreen, NumDead, NumFlowers, static_cast<int32>(GrassCell * (GrassRing + 0.5)));
}

const TArray<ASnowmanGrassField::FTuft>& ASnowmanGrassField::CellTufts(const FIntPoint& Cell)
{
	if (const TArray<FTuft>* Found = Cache.Find(Cell))
	{
		return *Found;
	}
	TArray<FTuft>& Tufts = Cache.Add(Cell);
	const double CX = (Cell.X + 0.5) * GrassCell, CY = (Cell.Y + 0.5) * GrassCell;
	const terrain::ZoneWeights Z = Gen->Zones(CX, CY);
	const double HC = Gen->Height(CX, CY);
	const bool bDead = Z.Haunted > 0.45;
	if (Z.City > 0.15 || Z.Desert > 0.35 || Z.Peak > 0.4 || HC > 560.0 || HC < Gen->GetParams().WaterLevel + 1.0 || (bDead ? NumDead : NumGreen) == 0)
	{
		return Tufts; // no grass on the city plateau, sand, snow or in water
	}
	FRandomStream Rng(static_cast<int32>((static_cast<uint32>(Cell.X) * 73856093u) ^ (static_cast<uint32>(Cell.Y) * 19349663u)));
	Tufts.Reserve(TuftsPerCell);
	for (int32 I = 0; I < TuftsPerCell; ++I)
	{
		const double X = Cell.X * GrassCell + Rng.FRand() * GrassCell, Y = Cell.Y * GrassCell + Rng.FRand() * GrassCell;
		if (Gen->TrailDistance(X, Y) < terrain::Generator::TrailHalfWidth || terrain::ZoneLayout::InPond(X, Y) || terrain::ZoneLayout::InElfVillage(X, Y) || ASnowmanRuins::NearSite(X, Y, 9.0))
		{
			continue; // bare dirt on the trails, water, and the ruins' floors
		}
		int32 Layer;
		if (bDead) Layer = NumGreen + Rng.RandHelper(NumDead);
		else if (NumFlowers > 0 && Rng.FRand() < 0.12f) Layer = NumGreen + NumDead + Rng.RandHelper(NumFlowers);
		else Layer = Rng.RandHelper(NumGreen);
		const double H = Gen->Height(X, Y);
		const float S = Rng.FRandRange(0.8f, 1.3f);
		Tufts.Add({ Layer, FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), FVector(X * 100.0, Y * 100.0, BaseZ + (H - 0.08) * 100.0), FVector(S)) });
	}
	return Tufts;
}

void ASnowmanGrassField::Refresh(const FIntPoint& Center)
{
	TArray<TArray<FTransform>> PerLayer;
	PerLayer.SetNum(GrassLayers.Num());
	for (int32 DY = -GrassRing; DY <= GrassRing; ++DY)
	{
		for (int32 DX = -GrassRing; DX <= GrassRing; ++DX)
		{
			for (const FTuft& T : CellTufts(Center + FIntPoint(DX, DY)))
			{
				PerLayer[T.Layer].Add(T.Xf);
			}
		}
	}
	for (int32 L = 0; L < GrassLayers.Num(); ++L)
	{
		GrassLayers[L]->ClearInstances();
		GrassLayers[L]->AddInstances(PerLayer[L], false, true);
	}
	// Forget cells we've walked well away from.
	for (auto It = Cache.CreateIterator(); It; ++It)
	{
		if (FMath::Abs(It.Key().X - Center.X) > GrassRing + 3 || FMath::Abs(It.Key().Y - Center.Y) > GrassRing + 3)
		{
			It.RemoveCurrent();
		}
	}
}

void ASnowmanGrassField::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!Gen || !Pawn || GrassLayers.Num() == 0)
	{
		return;
	}
	const FVector At = Pawn->GetActorLocation();
	const double GroundM = Gen->Height(At.X / 100.0, At.Y / 100.0);
	// Underground (the underworld) or high up flying: no grass to draw.
	if ((At.Z - BaseZ) / 100.0 < GroundM - 30.0 || (At.Z - BaseZ) / 100.0 > GroundM + 150.0)
	{
		if (LastCenter.X != MAX_int32)
		{
			for (UInstancedStaticMeshComponent* L : GrassLayers) L->ClearInstances();
			LastCenter = FIntPoint(MAX_int32, MAX_int32);
		}
		return;
	}
	const FIntPoint Center(FMath::FloorToInt(At.X / 100.0 / GrassCell), FMath::FloorToInt(At.Y / 100.0 / GrassCell));
	if (Center != LastCenter)
	{
		LastCenter = Center;
		Refresh(Center);
	}
}

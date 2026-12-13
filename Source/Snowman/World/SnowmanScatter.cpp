#include "SnowmanScatter.h"

#include "SnowmanRuins.h"

#include "CaveLayout.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"

#include <algorithm>
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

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
	{ TEXT("tree"), 14.0, 26000, 70000.f, false },
	{ TEXT("rock"), 26.0, 11000, 50000.f, true },
	{ TEXT("bush"), 10.0, 20000, 9000.f, false },
	{ TEXT("debris"), 40.0, 2500, 25000.f, true },
};
} // namespace

ASnowmanScatter::ASnowmanScatter()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static); // its instanced parts are static
	RootComponent->SetMobility(EComponentMobility::Static);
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
	const FString Manifest = FPaths::ProjectContentDir() / TEXT("World/PolyHaven/manifest.txt");
	TArray<FString> Lines;
	if (!FFileHelper::LoadFileToStringArray(Lines, *Manifest))
	{
		UE_LOG(LogSnowmanWorld, Log, TEXT("No world models yet (%s). Run Tools/fetch_world_models.ps1 then Tools/import_world_models.py."), *Manifest);
		return;
	}
	TMap<FString, TArray<UStaticMesh*>> ByKind;
	for (const FString& Line : Lines)
	{
		FString Kind, Path;
		if (Line.TrimStartAndEnd().Split(TEXT(" "), &Kind, &Path))
		{
			if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path))
			{
				// Poly Haven scans can be millions of triangles: only Nanite can
				// draw thousands of those. A heavy mesh without Nanite data is skipped.
				const int32 Tris = Mesh->GetNumTriangles(0);
				if (!Mesh->HasValidNaniteData() && Tris > 60000)
				{
					UE_LOG(LogSnowmanWorld, Warning, TEXT("World model %s skipped: %d triangles and no Nanite data"), *Path, Tris);
					continue;
				}
				UE_LOG(LogSnowmanWorld, Log, TEXT("World model %s: %d triangles, Nanite %s"), *Path, Tris, Mesh->HasValidNaniteData() ? TEXT("on") : TEXT("off"));
				ByKind.FindOrAdd(Kind).Add(Mesh);
			}
			else
			{
				UE_LOG(LogSnowmanWorld, Warning, TEXT("World model missing: %s"), *Path);
			}
		}
	}

	const terrain::Params& P = Gen->GetParams();
	const double Half = P.SizeMeters * 0.5 - 300.0; // skip the outer wall of peaks
	const FVector Base = Terrain.GetActorLocation();
	FRandomStream Rng(P.Seed ^ 0x5CA77E2u);
	int32 Total = 0;

	for (const FKindRule& Rule : Rules)
	{
		const TArray<UStaticMesh*>* Meshes = ByKind.Find(Rule.Kind);
		if (!Meshes || Meshes->Num() == 0)
		{
			continue;
		}
		TArray<TArray<FTransform>> PerMesh;
		PerMesh.SetNum(Meshes->Num());
		// Gather every candidate first and trim to the cap afterwards, so the cap
		// thins the whole map evenly (it used to fill rows from the south edge and
		// leave the north, including the start area, bare). Spots near the start
		// camp are always kept.
		struct FCandidate { int32 Mesh; FTransform Xf; bool bNear; };
		TArray<FCandidate> Candidates;
		const FString KindName(Rule.Kind);
		for (double Y = -Half; Y < Half; Y += Rule.Spacing)
		{
			for (double X = -Half; X < Half; X += Rule.Spacing)
			{
				const double JX = X + Rng.FRandRange(-0.45f, 0.45f) * Rule.Spacing;
				const double JY = Y + Rng.FRandRange(-0.45f, 0.45f) * Rule.Spacing;
				const double H = Gen->Height(JX, JY);
				if (H < P.WaterLevel + 1.5 || JX * JX + JY * JY < 70.0 * 70.0)
				{
					continue; // lakes and the start meadow stay clear
				}
				if (Gen->Zones(JX, JY).City > 0.15 || Gen->Zones(JX, JY).Desert > 0.35 || terrain::ZoneLayout::InElfVillage(JX, JY, 10.0) || Gen->TrailDistance(JX, JY) < terrain::Generator::TrailHalfWidth + 3.0)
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
				const double DX = (Gen->Height(JX + 3.0, JY) - Gen->Height(JX - 3.0, JY)) / 6.0;
				const double DY = (Gen->Height(JX, JY + 3.0) - Gen->Height(JX, JY - 3.0)) / 6.0;
				const double Slope = 1.0 - 1.0 / FMath::Sqrt(DX * DX + DY * DY + 1.0);
				const double Forest = FMath::SmoothStep(-0.15, 0.35, Gen->Fbm(JX / 650.0 + 12.0, JY / 650.0 - 4.0, 3)) * 0.8 + Gen->Gloom(JX, JY, H) * 0.5;
				// The start area is a lush wood around the camp meadow.
				const double Near = 1.0 - FMath::SmoothStep(250.0, 1100.0, FMath::Sqrt(JX * JX + JY * JY));
				double Chance = 0.0;
				if (KindName == TEXT("tree"))
				{
					// Real trees everywhere below the snowline now (the cone trees are gone), thick in woods,
					// scattered groves in Sunmeadow, a full wood near the start.
					Chance = (H < 480.0 && Slope < 0.3) ? FMath::Max3(Forest * 0.7, Near * 0.6, 0.12 + Gen->Zones(JX, JY).Bright * 0.15) * (1.0 - FMath::SmoothStep(380.0, 480.0, H)) : 0.0;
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
				const float Scale = bRock ? Rng.FRandRange(0.6f, 2.8f) : Rng.FRandRange(0.75f, 1.35f);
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
				const double Sink = bRock ? 0.3 * Scale : 0.4;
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
			Layer->SetCastShadow(Rule.CullCm > 20000.f); // small bushes and debris skip shadows (perf)
			Layer->RegisterComponent();
			Layer->AddInstances(PerMesh[M], false, true);
			ScatterLayers.Add(Layer);
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("Scatter: %d %s from %d models"), Placed, Rule.Kind, Meshes->Num());
		Total += Placed;
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Scatter done: %d instances in %.1f s"), Total, FPlatformTime::Seconds() - Start);
}

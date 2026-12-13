#include "SnowmanZoneLife.h"

#include "SnowmanRuins.h"

#include "CaveLayout.h"
#include "EncounterActor.h"
#include "SnowmanTerrain.h"
#include "SpellFx.h"
#include "TerrainGen.h"

#include "Animation/AnimationAsset.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
constexpr float ZoneLifeUU = 100.f; // cm per meter
constexpr float ZoneLifeWyvernScale = 0.6f;

// The idle loop sits next to the fly and roar loops with the same naming.
FString ZoneLifeIdlePath()
{
	return FString(SpellFx::DragonFlyPath).Replace(TEXT("fly_loop"), TEXT("idle_loop"));
}

using EZoneTheme = AEncounterActor::ETheme;

AEncounterActor* SpawnZoneEncounter(UWorld* World, const FVector& At, float Yaw, EZoneTheme Theme, FName Tag = NAME_None)
{
	const FTransform Where(FRotator(0.f, Yaw, 0.f), At);
	AEncounterActor* E = World->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (E)
	{
		E->Theme = Theme;
		if (!Tag.IsNone()) E->Tags.Add(Tag);
		E->FinishSpawning(Where);
	}
	return E;
}
} // namespace

ASnowmanZoneLife::ASnowmanZoneLife()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanZoneLife::Build(const ASnowmanTerrain& Terrain)
{
	if (!Terrain.GetGenerator())
	{
		return;
	}
	SpawnZoneEncounters(Terrain);
	SpawnWyvern(Terrain);
	SpawnIslandEncounters();
}

void ASnowmanZoneLife::SpawnZoneEncounters(const ASnowmanTerrain& Terrain)
{
	using terrain::Zone;
	using L = terrain::ZoneLayout;
	const terrain::Generator& Gen = *Terrain.GetGenerator();
	const double Water = Gen.GetParams().WaterLevel;
	FVector2D Cave(1e9, 1e9);
	if (const terrain::CaveLayout* C = Terrain.GetCave())
	{
		Cave = FVector2D(C->Entrance().X, C->Entrance().Y);
	}

	struct FZonePlan { EZoneTheme Theme; Zone Where; double X, Y, R; int32 Count; };
	const FZonePlan Plans[] = {
		{ EZoneTheme::Haunted, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR, 26 },
		{ EZoneTheme::Bright, Zone::Bright, L::BrightX, L::BrightY, L::BrightR, 16 },
		{ EZoneTheme::Wilds, Zone::Wilds, 0.0, 0.0, 2600.0, 18 },
		{ EZoneTheme::Desert, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 20 },
		{ EZoneTheme::Fae, Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 8 },
		{ EZoneTheme::Peak, Zone::Peak, L::PeakX, L::PeakY, L::PeakR, 6 },
	};

	FRandomStream Rng(4242);
	TArray<FVector2D> Taken;
	int32 Counts[6] = { 0, 0, 0, 0, 0, 0 };
	for (int32 PlanIndex = 0; PlanIndex < UE_ARRAY_COUNT(Plans); ++PlanIndex)
	{
		const FZonePlan& Plan = Plans[PlanIndex];
		for (int32 Try = 0; Try < 1500 && Counts[PlanIndex] < Plan.Count; ++Try)
		{
			const double A = Rng.FRandRange(0.f, 2.f * PI);
			const double D = Plan.R * FMath::Sqrt(Rng.FRandRange(0.04f, 0.85f));
			const FVector2D P(Plan.X + FMath::Cos(A) * D, Plan.Y + FMath::Sin(A) * D);
			if (Gen.ZoneAt(P.X, P.Y) != Plan.Where || Gen.Zones(P.X, P.Y).City > 0.02 || terrain::ZoneLayout::InElfVillage(P.X, P.Y, 20.0))
			{
				continue;
			}
			// Keep the temple court clear (its bosses are inside).
			if (FVector2D::Distance(P, FVector2D(terrain::TempleLayout::X, terrain::TempleLayout::Y)) < 230.0)
			{
				continue;
			}
			// Not inside a ruin.
			if (ASnowmanRuins::NearSite(P.X, P.Y, 40.0))
			{
				continue;
			}
			// Keep the start meadow and the cave mouth clear.
			if (P.Size() < 380.0 || FVector2D::Distance(P, Cave) < 90.0)
			{
				continue;
			}
			const double H = Gen.Height(P.X, P.Y);
			if (H < Water + 3.0)
			{
				continue;
			}
			// Duel circles need fairly level ground (9 m ring).
			double Bump = 0.0;
			for (const FVector2D& O : { FVector2D(12, 0), FVector2D(-12, 0), FVector2D(0, 12), FVector2D(0, -12) })
			{
				Bump = FMath::Max(Bump, FMath::Abs(Gen.Height(P.X + O.X, P.Y + O.Y) - H));
			}
			if (Bump > 4.0)
			{
				continue;
			}
			bool bFar = true;
			for (const FVector2D& Q : Taken)
			{
				bFar &= FVector2D::Distance(P, Q) > 180.0;
			}
			if (!bFar)
			{
				continue;
			}
			if (SpawnZoneEncounter(GetWorld(), FVector(P.X * ZoneLifeUU, P.Y * ZoneLifeUU, (H + 1.0) * ZoneLifeUU), Rng.FRandRange(0.f, 360.f), Plan.Theme))
			{
				Taken.Add(P);
				++Counts[PlanIndex];
			}
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Zone encounters: %d haunted, %d sunmeadow, %d wilds, %d desert, %d fairy, %d peak"), Counts[0], Counts[1], Counts[2], Counts[3], Counts[4], Counts[5]);
}

void ASnowmanZoneLife::SpawnWyvern(const ASnowmanTerrain& Terrain)
{
	using L = terrain::ZoneLayout;
	const terrain::Generator& Gen = *Terrain.GetGenerator();

	// Find the flattest high spot on the summit ledge for the drake's perch,
	// and a second level spot beside it for the boss duel.
	FVector2D Perch(L::PeakX, L::PeakY);
	const double Top = Gen.PeakTop();
	const FVector2D Toward = FVector2D(-L::PeakX, -L::PeakY).GetSafeNormal(); // faces the start camp
	FVector2D Ring = Perch + Toward * 22.0;
	double BestRing = 1e9;
	for (int32 I = 0; I < 24; ++I)
	{
		const double A = 2.0 * PI * I / 24;
		for (const double D : { 18.0, 24.0, 30.0 })
		{
			const FVector2D P = Perch + FVector2D(FMath::Cos(A), FMath::Sin(A)) * D;
			const double Drop = Top - Gen.Height(P.X, P.Y);
			// Prefer the side facing the start camp, then level ground.
			const double Score = FMath::Abs(Drop) * 2.0 - FVector2D::DotProduct(FVector2D(FMath::Cos(A), FMath::Sin(A)), Toward) * 3.0;
			if (Drop < 6.0 && Score < BestRing)
			{
				BestRing = Score;
				Ring = P;
			}
		}
	}
	const FVector RingAt(Ring.X * ZoneLifeUU, Ring.Y * ZoneLifeUU, (Gen.Height(Ring.X, Ring.Y) + 1.0) * ZoneLifeUU);
	const FVector2D Look = (Ring - Perch).GetSafeNormal();
	const float LookYaw = FMath::RadiansToDegrees(FMath::Atan2(Look.Y, Look.X));
	SpawnZoneEncounter(GetWorld(), RingAt, LookYaw + 180.f, EZoneTheme::Peak, TEXT("WhiteDragon")); // the white dragon boss

	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DragonMeshPath);
	if (!Mesh)
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Wyvern Peak: drake mesh not found at %s; only the boss ring is placed"), SpellFx::DragonMeshPath);
		return;
	}
	IdleAnim = LoadObject<UAnimationAsset>(nullptr, *ZoneLifeIdlePath());
	RoarAnim = LoadObject<UAnimationAsset>(nullptr, SpellFx::DragonRoarPath);

	Wyvern = NewObject<USkeletalMeshComponent>(this, TEXT("Wyvern"));
	Wyvern->SetupAttachment(RootComponent);
	Wyvern->SetSkeletalMesh(Mesh);
	Wyvern->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Wyvern->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Wyvern->bCastDynamicShadow = true;
	Wyvern->RegisterComponent();
	Wyvern->SetWorldLocationAndRotation(FVector(Perch.X * ZoneLifeUU, Perch.Y * ZoneLifeUU, Top * ZoneLifeUU),
		FRotator(0.f, LookYaw + SpellFx::DragonMeshYaw, 0.f));
	Wyvern->SetWorldScale3D(FVector(ZoneLifeWyvernScale));
	// Branden: one dragon on the Peak, the white boss in its ring. The perched
	// drake stood 18 m away and showed up inside that duel, so it stays hidden.
	Wyvern->SetVisibility(false);
	BackToIdle();
	UE_LOG(LogSnowmanWorld, Log, TEXT("Wyvern Peak: drake perched at (%.0f, %.0f, %.0f) m, boss ring at (%.0f, %.0f) m"),
		Perch.X, Perch.Y, Top, Ring.X, Ring.Y);
}

void ASnowmanZoneLife::BackToIdle()
{
	if (!Wyvern)
	{
		return;
	}
	if (IdleAnim)
	{
		Wyvern->PlayAnimation(IdleAnim, true);
	}
	else if (UAnimationAsset* Fly = LoadObject<UAnimationAsset>(nullptr, SpellFx::DragonFlyPath))
	{
		Wyvern->PlayAnimation(Fly, true); // no idle imported: hover in place
	}
	if (RoarAnim)
	{
		GetWorldTimerManager().SetTimer(RoarTimer, this, &ASnowmanZoneLife::Roar, FMath::FRandRange(12.f, 22.f), false);
	}
}

void ASnowmanZoneLife::Roar()
{
	if (!Wyvern || !RoarAnim)
	{
		return;
	}
	Wyvern->PlayAnimation(RoarAnim, false);
	const UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(RoarAnim);
	const float Len = Seq ? Seq->GetPlayLength() : 3.f;
	GetWorldTimerManager().SetTimer(RoarTimer, this, &ASnowmanZoneLife::BackToIdle, FMath::Max(Len, 0.5f), false);
}

// Hard-mode fights on the floating island (tag "FloatingIsland": 2.5x HP,
// +40 damage, see AEncounterActor::MakeEnemies). The island sits at the
// position the game mode spawns it at, about 420 m in radius.
void ASnowmanZoneLife::SpawnIslandEncounters()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	using L = terrain::ZoneLayout;
	const FVector Island(L::IslandX * 100.0, L::IslandY * 100.0, L::IslandZ * 100.0);
	// A different mix of foes than the lowlands.
	const EZoneTheme Themes[] = { EZoneTheme::Peak, EZoneTheme::Demon, EZoneTheme::Haunted, EZoneTheme::Fae };
	FRandomStream Rng(0x15A1Du);
	constexpr int32 Count = 8;
	for (int32 I = 0; I < Count; ++I)
	{
		float A = 0.f;
		FVector At = Island;
		for (int32 Try = 0; Try < 12; ++Try)
		{
			A = (I + Rng.FRandRange(-0.35f, 0.35f)) * 2.f * PI / Count;
			const float R = Rng.FRandRange(8000.f, 23000.f); // within about 55% of the 420 m radius, clear of the rim
			At = Island + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 2400.f);
			if (!ASnowmanRuins::NearSite(At.X / 100.0, At.Y / 100.0, 40.0))
			{
				break; // not inside an island ruin
			}
		}
		const FTransform Where(FRotator(0.f, FMath::RadiansToDegrees(A) + 180.f, 0.f), At);
		AEncounterActor* E = World->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (E)
		{
			E->Theme = Themes[I % UE_ARRAY_COUNT(Themes)];
			E->Tags.Add(TEXT("FloatingIsland"));
			E->FinishSpawning(Where);
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Floating Island: %d hard-mode encounters"), Count);
}

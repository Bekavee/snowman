#include "SpellFx.h"

#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimSequence.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Kismet/GameplayStatics.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "TimerManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "SnowmanPlayerController.h"

using namespace SnowmanDuel;
using SnowmanVisuals::EShape;
using SnowmanVisuals::EWeapon;
using SpellFx::ESpell;

namespace
{
FVector Up() { return FVector::UpVector; }

FRotator FromZ(const FVector& Dir) { return FRotationMatrix::MakeFromZ(Dir.GetSafeNormal()).Rotator(); }

UNiagaraSystem* NiagaraSystem(bool bBig)
{
	static TWeakObjectPtr<UNiagaraSystem> Cache[2];
	TWeakObjectPtr<UNiagaraSystem>& Slot = Cache[bBig ? 1 : 0];
	if (!Slot.IsValid())
	{
		Slot = LoadObject<UNiagaraSystem>(nullptr, bBig
			? TEXT("/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion.SimpleExplosion")
			: TEXT("/Niagara/DefaultAssets/Templates/Systems/RadialBurst.RadialBurst"));
		if (Slot.IsValid()) Slot->AddToRoot();   // never reloaded mid-duel
	}
	return Slot.Get();
}

bool HasEffect(const CardDef& Card, EffectKind Kind)
{
	for (const Effect& E : Card.Effects)
	{
		if (E.Kind == Kind)
		{
			return true;
		}
	}
	return false;
}

// Keeps the dragon's up vector pointing at the sky whatever way it flies.
void Frame(const FVector& Tangent, FVector& OutT, FVector& OutSide, FVector& OutUp)
{
	OutT = Tangent.GetSafeNormal();
	if (OutT.IsNearlyZero())
	{
		OutT = FVector::ForwardVector;
	}
	OutSide = FVector::CrossProduct(Up(), OutT).GetSafeNormal();
	if (OutSide.IsNearlyZero())
	{
		OutSide = FVector::RightVector;
	}
	OutUp = FVector::CrossProduct(OutT, OutSide).GetSafeNormal();
	if (OutUp.Z < 0.f)
	{
		OutUp = -OutUp;
		OutSide = -OutSide;
	}
}
}

namespace SpellFx
{
FPlan PlanFor(const CardDef& Card)
{
	const std::string& Id = Card.Id;
	if (Id == "fire_demon") return { ESpell::Demon, 2.6f, true };
	if (Card.Legendary)
	{
		return { ESpell::Dragon, 1.6f, true };   // every Legendary brings the dragon
	}
	if (Id == "inferno") return { ESpell::Comet, 1.3f, true };       // a rain of fireballs
	if (Id == "crush") return { ESpell::Comet, 1.3f, true };         // a boulder from the sky
	if (Id == "flame_lance") return { ESpell::Lance, 0.85f, true };
	if (Id == "boulder_toss") return { ESpell::Rock, 0.9f, true };
	if (Id == "pebble") return { ESpell::Rock, 0.7f, false };
	if (Id == "kindle") return { ESpell::Campfire, 1.4f, false };
	if (Id == "wildfire") return { ESpell::FireTrail, 1.2f, true };
	if (Id == "ember_bolt") return { ESpell::Imp, 1.2f, false };
	if (Id == "meditate") return { ESpell::Lotus, 0.8f, false };
	if (Id == "thunderstorm") return { ESpell::Storm, 1.2f, true };
	if (Id == "heat_wave") return { ESpell::Sun, 1.1f, true };
	if (Id == "quake") return { ESpell::Quake, 0.8f, true };
	if (Card.Elem == Element::Storm && HasEffect(Card, EffectKind::Damage))
	{
		return { ESpell::Lightning, 0.75f, Card.Rank >= 5 };
	}
	if (HasEffect(Card, EffectKind::Heal)) return { ESpell::Sprout, 1.0f, Card.Rank >= 4 };
	switch (Card.Type)
	{
	case CardType::Buff: return { ESpell::Totem, 0.9f, false };
	case CardType::Weakness: return { ESpell::Brand, 0.7f, false };
	case CardType::Shield: return { ESpell::Walls, 0.8f, false };
	case CardType::Aura: return { ESpell::Hex, 0.7f, false };
	case CardType::Global: return { ESpell::Sun, 1.1f, true };
	default: break;
	}
	for (const Effect& E : Card.Effects)
	{
		if (E.Target == TargetRule::OneEnemy || E.Target == TargetRule::AllEnemies)
		{
			return { ESpell::Bolt, 0.8f, Card.Rank >= 5 };
		}
	}
	return {};
}

float LeadTime(const CardDef& Card, float Default)
{
	const FPlan Plan = PlanFor(Card);
	return (Plan.Kind == ESpell::None ? Default : FMath::Max(0.9f, Plan.ImpactAt + 0.15f)) / SpellSpeed;
}

void Play(UWorld* World, const CardDef& Card, EWeapon Weapon, const FLinearColor& Color, const FVector& CastFrom, const FVector& CasterFeet,
	const TArray<FTarget>& Targets)
{
	if (!World)
	{
		return;
	}
	// Bigger cards look bigger: rank 0 is 0.75x, rank 7 is about 1.3x.
	const float Power = 0.75f + 0.08f * Card.Rank;
	// Most attacks (bolts, lances, rocks, summons) rise out of the middle of the
	// duel circle and fly at the enemy, not out of the wand.
	FVector RingMid = CasterFeet;
	if (Targets.Num() > 0)
	{
		FVector Sum = FVector::ZeroVector;
		for (const FTarget& T : Targets) Sum += T.Feet;
		RingMid = FMath::Lerp(CasterFeet, Sum / Targets.Num(), 0.45f);
		RingMid.Z = CasterFeet.Z;
	}
	auto FromCenter = [](ESpell Kind)
	{
		return Kind == ESpell::Bolt || Kind == ESpell::Lance || Kind == ESpell::Rock || Kind == ESpell::Imp
			|| Kind == ESpell::Campfire || Kind == ESpell::FireTrail || Kind == ESpell::Demon;
	};
	auto Spawn = [&](ESpell Kind, const TArray<FTarget>& Hit, float ImpactAt, bool bBig)
	{
		const bool bMid = FromCenter(Kind);
		const FVector Feet = bMid ? RingMid : CasterFeet;
		const FVector Src = bMid ? RingMid + FVector(0.f, 0.f, 110.f) : CastFrom;
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ASpellCinematic* Fx = World->SpawnActor<ASpellCinematic>(Feet, FRotator::ZeroRotator, Params))
		{
			Fx->CustomTimeDilation = SpellSpeed;
			Fx->Init(Kind, Weapon, Color, Src, Feet, Hit, ImpactAt, bBig, Power);
		}
	};

	// Every cast: a sigil lights up under the caster.
	Spawn(ESpell::Sigil, {}, 0.f, Card.Rank >= 5 || Card.Legendary);

	const FPlan Plan = PlanFor(Card);
	if (Plan.Kind == ESpell::None || Targets.Num() == 0)
	{
		return;
	}
	if (FromCenter(Plan.Kind))
	{
		// The circle's center lights up where the spell comes out.
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ASpellCinematic* Fx = World->SpawnActor<ASpellCinematic>(RingMid, FRotator::ZeroRotator, Params))
		{
			Fx->CustomTimeDilation = SpellSpeed;
			Fx->Init(ESpell::Sigil, Weapon, Color, RingMid, RingMid, {}, 0.f, true, Power);
		}
	}
	// Paragon effects for this card (real fire, lightning, rocks, shields). When
	// they exist they are the spell; the shape-built version is only a fallback.
	if (PlayParagonFx(World, Card, Plan, FromCenter(Plan.Kind) ? RingMid + FVector(0.f, 0.f, 110.f) : CastFrom, Targets, Power))
	{
		return;
	}
	// Companion pieces: clouds over lightning, a dark cloud for hexes, the heal
	// pillar after the sprout, a shockwave after the sun, flames after the trail.
	if (Plan.Kind == ESpell::Lightning || Plan.Kind == ESpell::Hex)
	{
		for (const FTarget& T : Targets)
		{
			Spawn(ESpell::Cloud, { T }, Plan.ImpactAt, Plan.Kind == ESpell::Hex);
		}
	}
	if (Plan.Kind == ESpell::Storm)
	{
		FTarget Over;
		Over.Feet = Over.Chest = (CasterFeet + Targets[0].Feet) * 0.5f;
		Spawn(ESpell::Cloud, { Over }, Plan.ImpactAt + 0.6f, false);
	}
	if (Plan.Kind == ESpell::Sprout) Spawn(ESpell::Bloom, Targets, Plan.ImpactAt, Plan.bBig);
	if (Plan.Kind == ESpell::Sun) Spawn(ESpell::Wave, Targets, Plan.ImpactAt, true);
	if (Plan.Kind == ESpell::FireTrail) Spawn(ESpell::Flames, Targets, Plan.ImpactAt, true);
	if (Plan.Kind == ESpell::Walls) Spawn(ESpell::Barrier, Targets, Plan.ImpactAt, false);
	if (Card.Id == "inferno")
	{
		// A rain of fireballs: several per target, a beat apart, around ImpactAt.
		for (int32 i = 0; i < Targets.Num(); ++i)
		{
			for (int32 k = 0; k < 3; ++k)
			{
				FTarget T = Targets[i];
				if (k > 0)
				{
					const FVector Jitter(FMath::FRandRange(-160.f, 160.f), FMath::FRandRange(-160.f, 160.f), 0.f);
					T.Feet += Jitter;
					T.Chest += Jitter;
				}
				Spawn(ESpell::Comet, { T }, Plan.ImpactAt - 0.35f + 0.18f * k + 0.07f * i, k == 0);
			}
		}
		return;
	}
	if (Card.Id == "cinder_flick")
	{
		// Three little embers.
		for (int32 k = 0; k < 3; ++k)
		{
			Spawn(ESpell::Bolt, Targets, Plan.ImpactAt - 0.2f + 0.1f * k, false);
		}
		return;
	}
	if (Plan.Kind == ESpell::Comet || Plan.Kind == ESpell::Bolt || Plan.Kind == ESpell::Rock || Plan.Kind == ESpell::Lance)
	{
		// One per target, a beat apart, landing around ImpactAt.
		for (int32 i = 0; i < Targets.Num(); ++i)
		{
			Spawn(Plan.Kind, { Targets[i] }, Plan.ImpactAt + 0.08f * i, Plan.bBig);
		}
		return;
	}
	Spawn(Plan.Kind, Targets, Plan.ImpactAt, Plan.bBig);
}
}

ASpellCinematic::ASpellCinematic()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Root);
	Light->SetUsingAbsoluteLocation(true);
	Light->SetCastShadows(false);
	Light->SetIntensity(0.f);
	Light->SetAttenuationRadius(1400.f);
}

void ASpellCinematic::Init(ESpell InKind, EWeapon InWeapon, const FLinearColor& InColor, const FVector& InFrom, const FVector& InCasterFeet,
	const TArray<SpellFx::FTarget>& InTargets, float InImpactAt, bool bInBig, float InPower)
{
	Power = InPower;
	Kind = InKind;
	Weapon = InWeapon;
	Color = InColor;
	From = InFrom;
	CasterFeet = InCasterFeet;
	Targets = InTargets;
	ImpactAt = InImpactAt;
	bBig = bInBig;
	Rng.Initialize(FMath::Rand());
	Light->SetLightColor(Color);

	switch (Kind)
	{
	case ESpell::Dragon: SetupDragon(); break;
	case ESpell::Comet: SetupComet(); break;
	case ESpell::Lightning:
	case ESpell::Storm: SetupLightning(); break;
	case ESpell::Quake: SetupQuake(); break;
	case ESpell::Bloom: SetupBloom(); break;
	case ESpell::Bolt: SetupBolt(); break;
	case ESpell::Sigil: SetupSigil(); break;
	case ESpell::Rock: SetupRock(); break;
	case ESpell::Lance: SetupLance(); break;
	case ESpell::Flames: SetupFlames(); break;
	case ESpell::Swirl: SetupSwirl(); break;
	case ESpell::Brand: SetupBrand(); break;
	case ESpell::Barrier: SetupBarrier(); break;
	case ESpell::Hex: SetupHex(); break;
	case ESpell::Wave: SetupWave(); break;
	case ESpell::Debris: SetupDebris(); break;
	case ESpell::Cloud: SetupCloud(); break;
	case ESpell::Campfire: SetupCampfire(); break;
	case ESpell::Imp: SetupImp(); break;
	case ESpell::Totem: SetupTotem(); break;
	case ESpell::Walls: SetupWalls(); break;
	case ESpell::Sprout: SetupSprout(); break;
	case ESpell::Lotus: SetupLotus(); break;
	case ESpell::Sun: SetupSun(); break;
	case ESpell::FireTrail: SetupFireTrail(); break;
	case ESpell::Demon: SetupDemon(); break;
	default: Duration = 0.f; break;
	}
	SetLifeSpan((Duration + 0.5f) / FMath::Max(0.1f, CustomTimeDilation)); // lifespan runs on real time
}

void ASpellCinematic::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	DeltaTime = DeltaSeconds;
	Age += DeltaSeconds;
	switch (Kind)
	{
	case ESpell::Dragon: TickDragon(); break;
	case ESpell::Comet: TickComet(); break;
	case ESpell::Lightning:
	case ESpell::Storm: TickLightning(); break;
	case ESpell::Quake: TickQuake(); break;
	case ESpell::Bloom: TickBloom(); break;
	case ESpell::Bolt: TickBolt(); break;
	case ESpell::Sigil: TickSigil(); break;
	case ESpell::Rock: TickRock(); break;
	case ESpell::Lance: TickLance(); break;
	case ESpell::Flames: TickFlames(); break;
	case ESpell::Swirl: TickSwirl(); break;
	case ESpell::Brand: TickBrand(); break;
	case ESpell::Barrier: TickBarrier(); break;
	case ESpell::Hex: TickHex(); break;
	case ESpell::Wave: TickWave(); break;
	case ESpell::Debris: TickDebris(); break;
	case ESpell::Cloud: TickCloud(); break;
	case ESpell::Campfire: TickCampfire(); break;
	case ESpell::Imp: TickImp(); break;
	case ESpell::Totem: TickTotem(); break;
	case ESpell::Walls: TickWalls(); break;
	case ESpell::Sprout: TickSprout(); break;
	case ESpell::Lotus: TickLotus(); break;
	case ESpell::Sun: TickSun(); break;
	case ESpell::FireTrail: TickFireTrail(); break;
	case ESpell::Demon: TickDemon(); break;
	default: break;
	}
	if (Age >= Duration)
	{
		Destroy();
	}
}

// ---- helpers ----

int32 ASpellCinematic::AddPart(EShape Shape, const FLinearColor& C, float Strength, bool bSolid)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
	M->SetStaticMesh(SnowmanVisuals::ShapeMesh(Shape));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetupAttachment(Root);
	M->SetUsingAbsoluteLocation(true);
	M->SetUsingAbsoluteRotation(true);
	M->SetUsingAbsoluteScale(true);
	M->SetWorldScale3D(FVector(0.001f));
	UMaterialInstanceDynamic* Mat = bSolid ? SnowmanVisuals::MakeSolid(this, C) : SnowmanVisuals::MakeGlow(this, C, Strength);
	M->SetMaterial(0, Mat);
	M->SetCastShadow(bSolid);
	M->RegisterComponent();
	Parts.Add(M);
	Mats.Add(Mat);
	return Parts.Num() - 1;
}

void ASpellCinematic::Place(int32 Part, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
{
	if (Parts.IsValidIndex(Part) && Parts[Part])
	{
		Parts[Part]->SetWorldLocationAndRotation(Loc, Rot);
		Parts[Part]->SetWorldScale3D(Scale.ComponentMax(FVector(0.001f)));
	}
}

void ASpellCinematic::Beam(int32 Part, const FVector& A, const FVector& B, float Thickness)
{
	const float Len = FVector::Dist(A, B);
	Place(Part, (A + B) * 0.5f, FromZ(B - A), FVector(Thickness / 100.f, Thickness / 100.f, Len / 100.f));
}

void ASpellCinematic::Glow(int32 Part, float Strength)
{
	if (Mats.IsValidIndex(Part))
	{
		SnowmanVisuals::SetGlow(Mats[Part], Strength);
	}
}

void ASpellCinematic::Show(int32 Part, bool bVisible)
{
	if (Parts.IsValidIndex(Part) && Parts[Part])
	{
		Parts[Part]->SetVisibility(bVisible);
	}
}

void ASpellCinematic::Shake(float Amount)
{
	if (ASnowmanPlayerController* PC = Cast<ASnowmanPlayerController>(GetWorld()->GetFirstPlayerController()))
	{
		PC->AddShake(Amount * Power);
	}
}

void ASpellCinematic::Spark(const FVector& Where, const FLinearColor& C, bool bSparkBig, float Scale)
{
	if (UNiagaraSystem* System = NiagaraSystem(bSparkBig))
	{
		if (UNiagaraComponent* Fx = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), System, Where, FRotator::ZeroRotator, FVector(Scale)))
		{
			Fx->SetVariableLinearColor(TEXT("User.Color"), C);
		}
	}
}

FVector ASpellCinematic::Bez(float T) const
{
	T = FMath::Clamp(T, 0.f, 1.f);
	const float U = 1.f - T;
	return P0 * (U * U * U) + P1 * (3.f * U * U * T) + P2 * (3.f * U * T * T) + P3 * (T * T * T);
}

FVector ASpellCinematic::Center() const
{
	if (Targets.Num() == 0)
	{
		return From;
	}
	FVector Sum = FVector::ZeroVector;
	for (const SpellFx::FTarget& T : Targets)
	{
		Sum += T.Chest;
	}
	return Sum / Targets.Num();
}

// ---- Dragon: flies in from behind the enemies, hovers over them breathing
// fire, then climbs away. Big and solid, with glowing eyes, belly and breath.

namespace
{
constexpr float DragonSize = 2.4f;
constexpr int32 DragonSegments = 22;
constexpr float DragonSpacing = 68.f;
constexpr float DragonArrive = 1.1f;   // seconds to reach the hover spot
constexpr float DragonLeave = 2.5f;    // starts leaving
constexpr float DragonGone = 3.4f;
}

FVector ASpellCinematic::DragonHead(float T, FVector& OutFwd) const
{
	// P0 far behind the enemies, P1/P2 shape the swoop, P3 the hover spot,
	// Offsets[0] the exit point, Offsets[1] the direction to face while hovering.
	if (T < DragonArrive)
	{
		const float U = FMath::SmoothStep(0.f, 1.f, T / DragonArrive);
		const FVector A = Bez(U);
		FVector Ahead = Bez(FMath::Min(1.f, U + 0.02f));
		OutFwd = (Ahead - A).GetSafeNormal();
		if (U > 0.85f)
		{
			OutFwd = FMath::Lerp(OutFwd, Offsets[1], (U - 0.85f) / 0.15f).GetSafeNormal();
		}
		return A;
	}
	if (T < DragonLeave)
	{
		OutFwd = Offsets[1];
		return P3 + FVector(0.f, 0.f, 25.f * FMath::Sin(T * 3.2f));
	}
	const float U = FMath::Clamp((T - DragonLeave) / (DragonGone - DragonLeave), 0.f, 1.f);
	const FVector A = FMath::Lerp(P3, Offsets[0], U * U);
	OutFwd = FMath::Lerp(Offsets[1], (Offsets[0] - P3).GetSafeNormal(), FMath::Min(1.f, U * 3.f)).GetSafeNormal();
	return A;
}

void ASpellCinematic::SetupDragon()
{
	Duration = DragonGone + 0.2f;
	USkeletalMesh* DragonMesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DragonMeshPath);
	const FVector C = Center();
	const FVector Dir = (C - From).GetSafeNormal2D();       // caster -> enemies
	const FVector Side = FVector::CrossProduct(Up(), Dir).GetSafeNormal();
	P0 = C + Dir * 2600.f + Side * 1400.f + Up() * 1500.f;
	P1 = C + Dir * 1800.f - Side * 600.f + Up() * 900.f;
	P2 = C + Dir * 900.f - Side * 500.f + Up() * 500.f;
	P3 = C + Dir * 520.f + Up() * 430.f;                    // hover behind and above the enemies
	Offsets.Add(C + Dir * 900.f + Side * 1800.f + Up() * 2200.f);
	Offsets.Add((-Dir + FVector(0.f, 0.f, -0.45f)).GetSafeNormal()); // face the fight, head down

	const FLinearColor Scale(0.32f, 0.03f, 0.02f);
	const FLinearColor Horn(0.9f, 0.8f, 0.6f);
	const FLinearColor Ember(1.f, 0.35f, 0.04f);
	const FLinearColor Wing(0.18f, 0.02f, 0.02f);
	PartA = AddPart(EShape::Sphere, Scale, 0.f, true);                    // +0 head
	AddPart(EShape::Cone, Scale, 0.f, true);                              // +1 upper jaw
	AddPart(EShape::Cone, Scale * 0.8f, 0.f, true);                       // +2 lower jaw
	AddPart(EShape::Cone, Horn, 0.f, true);                               // +3 horn
	AddPart(EShape::Cone, Horn, 0.f, true);                               // +4 horn
	AddPart(EShape::Sphere, FLinearColor(1.f, 0.9f, 0.2f), 60.f);         // +5 eye
	AddPart(EShape::Sphere, FLinearColor(1.f, 0.9f, 0.2f), 60.f);         // +6 eye
	AddPart(EShape::Cube, Wing, 0.f, true);                               // +7 wing
	AddPart(EShape::Cube, Wing, 0.f, true);                               // +8 wing
	AddPart(EShape::Cube, Ember, 2.f);                                    // +9 wing glow
	AddPart(EShape::Cube, Ember, 2.f);                                    // +10 wing glow
	AddPart(EShape::Sphere, Ember, 8.f);                                  // +11 mouth glow
	PartB = AddPart(EShape::Cone, FLinearColor(1.f, 0.5f, 0.06f), 12.f);  // breath
	PartC = AddPart(EShape::Cone, FLinearColor(1.f, 0.9f, 0.5f), 20.f);   // breath core
	Show(PartB, false);
	Show(PartC, false);
	if (DragonMesh)
	{
		// A real animated dragon: hide the shape parts except the breath.
		for (int32 i = 0; i < Parts.Num(); ++i)
		{
			if (i != PartB && i != PartC) Show(i, false);
		}
		Creature = NewObject<USkeletalMeshComponent>(this, TEXT("Dragon"));
		Creature->SetupAttachment(Root);
		Creature->SetSkeletalMesh(DragonMesh);
		Creature->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Creature->RegisterComponent();
		// Breath comes out of the head (or jaw) bone.
		const FReferenceSkeleton& Ref = DragonMesh->GetRefSkeleton();
		for (int32 b = 0; b < Ref.GetNum(); ++b)
		{
			const FString N = Ref.GetBoneName(b).ToString().ToLower();
			if (N.Contains(TEXT("jaw")) || (MouthBone.IsNone() && N.Contains(TEXT("head"))))
			{
				MouthBone = Ref.GetBoneName(b);
			}
		}
		Light->SetLightColor(FLinearColor(1.f, 0.35f, 0.04f));
		Light->SetAttenuationRadius(2600.f);
		return;
	}
	for (int32 i = 0; i < DragonSegments; ++i)
	{
		Group.Add(AddPart(EShape::Sphere, Scale, 0.f, true));             // body
		Group.Add(AddPart(EShape::Sphere, Ember, 3.f));                   // glowing belly
		Group.Add(AddPart(EShape::Cone, Horn * 0.6f, 0.f, true));         // spine spike
	}
	PartD = AddPart(EShape::Cone, Scale, 0.f, true);                      // tail tip

	FVector Fwd;
	const FVector Head = DragonHead(0.f, Fwd);
	for (int32 i = 0; i < DragonSegments; ++i)
	{
		Chain.Add(Head - Fwd * DragonSpacing * DragonSize * 0.5f * (i + 1));
	}
	Light->SetLightColor(Ember);
	Light->SetAttenuationRadius(2600.f);
}

void ASpellCinematic::TickDragon()
{
	if (Creature)
	{
		TickMeshDragon();
		return;
	}
	const float S = DragonSize * FMath::Clamp(Age / 0.25f, 0.f, 1.f) * FMath::Clamp((Duration - Age) / 0.2f, 0.f, 1.f);
	FVector Fwd;
	const FVector H = DragonHead(Age, Fwd);
	FVector T, Side, U;
	Frame(Fwd, T, Side, U);
	const FRotator HeadRot = FRotationMatrix::MakeFromXZ(T, U).Rotator();
	const bool bBreathing = Age > DragonArrive + 0.05f && Age < DragonLeave - 0.1f && Targets.Num() > 0;
	const float Jaw = bBreathing ? 0.45f : 0.08f;

	Place(PartA, H, HeadRot, FVector(1.15f, 0.75f, 0.65f) * S);
	const FVector Snout = H + T * 60.f * S;
	Place(PartA + 1, Snout + U * 8.f * S, FRotationMatrix::MakeFromZ((T - U * Jaw * 0.3f).GetSafeNormal()).Rotator(), FVector(0.55f, 0.55f, 1.f) * S);
	Place(PartA + 2, Snout - U * 14.f * S, FRotationMatrix::MakeFromZ((T - U * Jaw).GetSafeNormal()).Rotator(), FVector(0.45f, 0.45f, 0.85f) * S);
	const FVector HornDir = (-T * 0.8f + U * 0.6f).GetSafeNormal();
	Place(PartA + 3, H + (U * 28.f + Side * 22.f - T * 25.f) * S + HornDir * 30.f * S, FromZ(HornDir), FVector(0.14f, 0.14f, 0.7f) * S);
	Place(PartA + 4, H + (U * 28.f - Side * 22.f - T * 25.f) * S + HornDir * 30.f * S, FromZ(HornDir), FVector(0.14f, 0.14f, 0.7f) * S);
	Place(PartA + 5, H + (T * 30.f + U * 16.f + Side * 24.f) * S, FRotator::ZeroRotator, FVector(0.11f) * S);
	Place(PartA + 6, H + (T * 30.f + U * 16.f - Side * 24.f) * S, FRotator::ZeroRotator, FVector(0.11f) * S);
	const FVector Mouth = Snout + T * 50.f * S - U * 4.f * S;
	Place(PartA + 11, Mouth, FRotator::ZeroRotator, FVector(bBreathing ? 0.35f : 0.12f) * S);

	// Body: a chain that trails the head and sways.
	FVector Prev = H - T * 55.f * S;
	for (int32 i = 0; i < Chain.Num(); ++i)
	{
		FVector D = (Chain[i] - Prev);
		D.Z -= 4.f; // a little droop
		D = D.GetSafeNormal();
		if (D.IsNearlyZero()) D = -T;
		Chain[i] = Prev + D * DragonSpacing * S * 0.5f;
		Chain[i] += Side * FMath::Sin(Age * 4.f - i * 0.45f) * 3.f * S;
		Prev = Chain[i];
		const float F = float(i) / (Chain.Num() - 1);
		const float R = FMath::Lerp(0.85f, 0.22f, F) * S;
		Place(Group[i * 3], Chain[i], FRotator::ZeroRotator, FVector(R));
		Place(Group[i * 3 + 1], Chain[i] - U * 22.f * R, FRotator::ZeroRotator, FVector(R * 0.7f, R * 0.7f, R * 0.45f));
		Place(Group[i * 3 + 2], Chain[i] + U * 42.f * R, FromZ(U - D * 0.6f), FVector(0.18f, 0.18f, 0.5f) * R);
	}
	{
		const int32 L = Chain.Num() - 1;
		const FVector TailDir = (Chain[L] - Chain[L - 1]).GetSafeNormal();
		Place(PartD, Chain[L] + TailDir * 30.f * S, FromZ(TailDir), FVector(0.3f, 0.3f, 0.9f) * S);
	}

	// Wings off the shoulders, flapping.
	{
		const FVector Base = Chain[2];
		FVector T2, S2, U2;
		Frame(Chain[1] - Chain[3], T2, S2, U2);
		const float A = FMath::Sin(Age * (bBreathing ? 6.f : 9.f)) * 0.7f + 0.15f;
		const FVector YL = S2 * FMath::Cos(A) + U2 * FMath::Sin(A);
		const FVector YR = -S2 * FMath::Cos(A) + U2 * FMath::Sin(A);
		const FVector WingScale = FVector(1.7f, 3.8f, 0.05f) * S;
		Place(PartA + 7, Base + YL * 190.f * S, FRotationMatrix::MakeFromXY(T2, YL).Rotator(), WingScale);
		Place(PartA + 8, Base + YR * 190.f * S, FRotationMatrix::MakeFromXY(T2, YR).Rotator(), WingScale);
		// Glowing veins along the leading edge.
		Place(PartA + 9, Base + YL * 190.f * S + T2 * 75.f * S, FRotationMatrix::MakeFromXY(T2, YL).Rotator(), FVector(0.08f, 3.7f, 0.07f) * S);
		Place(PartA + 10, Base + YR * 190.f * S + T2 * 75.f * S, FRotationMatrix::MakeFromXY(T2, YR).Rotator(), FVector(0.08f, 3.7f, 0.07f) * S);
	}

	Light->SetWorldLocation(H - U * 100.f);
	Light->SetIntensity((bBreathing ? 220000.f : 60000.f) * (S / DragonSize));

	Show(PartB, bBreathing);
	Show(PartC, bBreathing);
	if (bBreathing)
	{
		// Sweep the fire across the enemy line.
		const float Sweep = (Age - DragonArrive) / (DragonLeave - DragonArrive);
		FVector Aim = Targets[0].Feet;
		if (Targets.Num() > 1)
		{
			const float P = (0.5f - 0.5f * FMath::Cos(Sweep * 2.f * PI)) * (Targets.Num() - 1);
			const int32 K = FMath::Min(FMath::FloorToInt(P), Targets.Num() - 2);
			Aim = FMath::Lerp(Targets[K].Feet, Targets[K + 1].Feet, P - K);
		}
		Aim.Z += 20.f;
		const float Len = FVector::Dist(Mouth, Aim);
		const float W = 2.2f + 0.4f * FMath::Sin(Age * 37.f);
		Place(PartB, (Mouth + Aim) * 0.5f, FromZ(Mouth - Aim), FVector(W, W, Len / 100.f));
		Place(PartC, Mouth + (Aim - Mouth) * 0.35f, FromZ(Mouth - Aim), FVector(W * 0.35f, W * 0.35f, Len * 0.7f / 100.f));
		Glow(PartB, 9.f + 5.f * FMath::Sin(Age * 29.f));
		if (Age >= NextTrail)
		{
			NextTrail = Age + 0.07f;
			Spark(Aim + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), 0.f), FLinearColor(1.f, 0.4f, 0.05f), true, 1.3f);
		}
		Shake(0.6f);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(1.f, 0.35f, 0.05f), true, 2.6f);
		}
		Shake(22.f);
	}
}

// ---- Comet: falls from high behind the caster and explodes on the target ----

void ASpellCinematic::SetupComet()
{
	Duration = ImpactAt + 0.9f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	const FVector Dir = (Tg.Feet - CasterFeet).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(Up(), Dir).GetSafeNormal();
	P0 = Tg.Feet - Dir * 1300.f + Side * Rng.FRandRange(-450.f, 450.f) + Up() * 2400.f;
	P3 = Tg.Feet + Up() * 40.f;

	const bool bStone = Color.R < 0.9f; // Stone is a dusty tan, Fire is bright orange
	const FLinearColor Core = bStone ? FLinearColor(0.35f, 0.22f, 0.12f) : FLinearColor(1.f, 0.85f, 0.5f);
	const FLinearColor Heat(1.f, 0.4f, 0.06f);
	PartA = AddPart(EShape::Sphere, Core, bStone ? 1.5f : 14.f); // core
	PartB = AddPart(EShape::Sphere, Heat, 2.f);                    // halo
	PartC = AddPart(EShape::Cone, Heat, 4.f);                      // tail
	PartD = AddPart(EShape::Cylinder, Color, 4.f);                 // shockwave
	Show(PartD, false);
	Light->SetLightColor(Heat);
	Light->SetAttenuationRadius(1600.f);
}

void ASpellCinematic::TickComet()
{
	const float Fall = 0.85f;
	const float Start = ImpactAt - Fall;
	const float Scale = bBig ? 1.6f : 1.f;
	if (Age < Start)
	{
		return;
	}
	if (Age < ImpactAt)
	{
		const float T = FMath::Pow((Age - Start) / Fall, 1.6f);
		const FVector Pos = FMath::Lerp(P0, P3, T);
		const FVector Vel = (P3 - P0).GetSafeNormal();
		const float Wobble = 1.f + 0.08f * FMath::Sin(Age * 50.f);
		Place(PartA, Pos, FRotator(Age * 400.f, Age * 300.f, 0.f), FVector(1.1f * Scale));
		Place(PartB, Pos, FRotator::ZeroRotator, FVector(1.7f * Scale * Wobble));
		const float TailLen = 520.f * Scale;
		Place(PartC, Pos - Vel * TailLen * 0.5f, FromZ(-Vel), FVector(1.5f * Scale, 1.5f * Scale, TailLen / 100.f));
		Light->SetWorldLocation(Pos);
		Light->SetIntensity(70000.f * Scale);
		if (Age >= NextTrail)
		{
			NextTrail = Age + 0.06f;
			Spark(Pos - Vel * 80.f, FLinearColor(1.f, 0.45f, 0.08f), false, 0.8f * Scale);
		}
		return;
	}
	if (!bImpacted)
	{
		bImpacted = true;
		Show(PartA, false);
		Show(PartB, false);
		Show(PartC, false);
		Show(PartD, true);
		Spark(P3, FLinearColor(1.f, 0.4f, 0.06f), true, 2.6f * Scale);
		for (int32 i = 0; i < 3; ++i)
		{
			Spark(P3 + FVector(Rng.FRandRange(-120.f, 120.f), Rng.FRandRange(-120.f, 120.f), 20.f), Color, true, 1.2f * Scale);
		}
		Shake(bBig ? 26.f : 14.f);
	}
	// Shockwave ring spreading over the ground.
	const float T = FMath::Clamp((Age - ImpactAt) / 0.7f, 0.f, 1.f);
	const float Radius = FMath::Lerp(60.f, 650.f * Scale, FMath::Sqrt(T));
	Place(PartD, P3 - FVector(0.f, 0.f, 35.f), FRotator::ZeroRotator, FVector(Radius / 50.f, Radius / 50.f, 0.04f));
	Glow(PartD, 4.f * (1.f - T));
	Light->SetWorldLocation(P3 + FVector(0.f, 0.f, 120.f));
	Light->SetIntensity(140000.f * Scale * (1.f - T) * (1.f - T));
}

// ---- Lightning: bolts out of the sky. Storm: a thunderstorm over the whole ring ----

void ASpellCinematic::SetupLightning()
{
	const FLinearColor BoltColor = FMath::Lerp(Color, FLinearColor(0.85f, 0.9f, 1.f), 0.55f);
	auto AddStrike = [&](const FVector& Ground, const FVector& Chest, float At, bool bHits)
	{
		FStrike S;
		S.Ground = Ground;
		S.Chest = Chest;
		S.At = At;
		S.bHitsTarget = bHits;
		S.FirstPart = Parts.Num();
		for (int32 i = 0; i < 14; ++i) // 10 main segments + 4 fork segments
		{
			const int32 P = AddPart(EShape::Cylinder, BoltColor, 40.f);
			Show(P, false);
		}
		S.SigilPart = AddPart(EShape::Cylinder, Color, 3.f);
		Strikes.Add(S);
	};
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		AddStrike(Targets[i].Feet, Targets[i].Chest, ImpactAt + 0.1f * i, true);
	}
	if (Kind == ESpell::Storm)
	{
		// Extra strikes scattered over the ring.
		const FVector C = Center();
		for (int32 i = 0; i < 7; ++i)
		{
			const FVector G = FVector(C.X + Rng.FRandRange(-550.f, 550.f), C.Y + Rng.FRandRange(-550.f, 550.f), Targets.Num() ? Targets[0].Feet.Z : C.Z);
			AddStrike(G, G + FVector(0.f, 0.f, 90.f), ImpactAt - 0.7f + i * 0.2f, false);
		}
	}
	float Last = ImpactAt;
	for (const FStrike& S : Strikes)
	{
		Last = FMath::Max(Last, S.At);
	}
	Duration = Last + 0.6f;
	Light->SetLightColor(BoltColor);
	Light->SetAttenuationRadius(2200.f);
}

void ASpellCinematic::JitterBolt(const FStrike& S)
{
	const FVector Top = S.Ground + FVector(Rng.FRandRange(-250.f, 250.f), Rng.FRandRange(-250.f, 250.f), 2000.f);
	const float Thick = bBig ? 14.f : 9.f;
	FVector Prev = Top;
	FVector ForkFrom = Top;
	for (int32 i = 1; i <= 10; ++i)
	{
		const float F = float(i) / 10.f;
		FVector Next = FMath::Lerp(Top, S.Ground, F);
		if (i < 10)
		{
			Next += FVector(Rng.FRandRange(-70.f, 70.f), Rng.FRandRange(-70.f, 70.f), 0.f) * (1.f - F * 0.5f);
		}
		Beam(S.FirstPart + i - 1, Prev, Next, Thick * (1.2f - F * 0.5f));
		if (i == 4)
		{
			ForkFrom = Next;
		}
		Prev = Next;
	}
	// A fork that peters out to the side.
	FVector FPrev = ForkFrom;
	const FVector ForkDir = FVector(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), -1.6f).GetSafeNormal();
	for (int32 i = 0; i < 4; ++i)
	{
		const FVector FNext = FPrev + ForkDir * 140.f + FVector(Rng.FRandRange(-50.f, 50.f), Rng.FRandRange(-50.f, 50.f), 0.f);
		Beam(S.FirstPart + 10 + i, FPrev, FNext, Thick * 0.5f);
		FPrev = FNext;
	}
}

void ASpellCinematic::TickLightning()
{
	float Flash = 0.f;
	FVector FlashAt = Center();
	for (FStrike& S : Strikes)
	{
		// Charge: a ring glows under the target first.
		const float Charge = FMath::Clamp(1.f - (S.At - Age) / 0.45f, 0.f, 1.f);
		const float Since = Age - S.At;
		const float SigilFade = Since > 0.f ? FMath::Clamp(1.f - Since / 0.4f, 0.f, 1.f) : 1.f;
		const float R = FMath::Lerp(20.f, 110.f, Charge);
		Place(S.SigilPart, S.Ground + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(R / 50.f, R / 50.f, 0.02f));
		Glow(S.SigilPart, 3.f * Charge * SigilFade);

		const bool bLive = Since >= 0.f && Since < 0.38f;
		for (int32 i = 0; i < 14; ++i)
		{
			Show(S.FirstPart + i, bLive);
		}
		if (!bLive)
		{
			continue;
		}
		if (Age >= S.NextJitter)
		{
			S.NextJitter = Age + 0.11f;
			JitterBolt(S);
			if (Since < 0.05f)
			{
				Spark(S.Chest, Color, S.bHitsTarget, S.bHitsTarget ? 1.6f : 0.9f);
				Spark(S.Ground, FLinearColor(0.85f, 0.9f, 1.f), false, 1.2f);
				Shake(S.bHitsTarget ? (bBig ? 16.f : 10.f) : 5.f);
			}
		}
		const float Strength = 45.f * (1.f - Since / 0.38f) * (0.6f + 0.4f * FMath::Sin(Age * 90.f));
		for (int32 i = 0; i < 14; ++i)
		{
			Glow(S.FirstPart + i, Strength);
		}
		if (1.f - Since / 0.38f > Flash)
		{
			Flash = 1.f - Since / 0.38f;
			FlashAt = S.Ground + FVector(0.f, 0.f, 350.f);
		}
	}
	Light->SetWorldLocation(FlashAt);
	Light->SetIntensity(Flash > 0.f ? 260000.f * Flash * (FMath::FRand() > 0.3f ? 1.f : 0.3f) : 0.f);
}

// ---- Quake: shockwaves roll out from the caster, stone spikes burst under the targets ----

void ASpellCinematic::SetupQuake()
{
	Duration = ImpactAt + 1.f;
	const FLinearColor Rock(0.75f, 0.45f, 0.2f);
	constexpr int32 RingPieces = 36;
	for (int32 r = 0; r < 3; ++r)
	{
		for (int32 i = 0; i < RingPieces; ++i)
		{
			Group.Add(AddPart(EShape::Cube, Rock, 3.f));
		}
	}
	PartA = Parts.Num();
	for (const SpellFx::FTarget& Tg : Targets)
	{
		for (int32 i = 0; i < 6; ++i)
		{
			AddPart(EShape::Cone, FLinearColor(0.55f, 0.35f, 0.18f), 1.6f);
			Offsets.Add(Tg.Feet + FVector(Rng.FRandRange(-80.f, 80.f), Rng.FRandRange(-80.f, 80.f), 0.f));
		}
	}
	Light->SetLightColor(Rock);
}

void ASpellCinematic::TickQuake()
{
	constexpr int32 RingPieces = 36;
	for (int32 r = 0; r < 3; ++r)
	{
		const float T = FMath::Clamp((Age - 0.1f - r * 0.15f) / 0.9f, 0.f, 1.f);
		const float Radius = FMath::Lerp(40.f, 1000.f, T);
		const float Seg = 2.f * PI * Radius / RingPieces;
		for (int32 i = 0; i < RingPieces; ++i)
		{
			const int32 P = Group[r * RingPieces + i];
			const float A = 2.f * PI * i / RingPieces;
			const FVector Pos = CasterFeet + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 4.f + 12.f * FMath::Sin(T * PI));
			Place(P, Pos, FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f), FVector(Seg / 100.f * 1.05f, 0.12f, 0.1f));
			Glow(P, T > 0.f ? 4.f * (1.f - T) : 0.f);
		}
	}
	// Spikes: up fast, hold, sink.
	const float S = Age - ImpactAt;
	const float Height = S < 0.f ? 0.f : S < 0.12f ? S / 0.12f : S < 0.55f ? 1.f : FMath::Max(0.f, 1.f - (S - 0.55f) / 0.3f);
	for (int32 i = 0; i < Offsets.Num(); ++i)
	{
		const float H = Height * (1.4f + 0.5f * ((i * 37) % 5) / 4.f);
		const FVector Tilt = FVector((i % 3) - 1.f, ((i / 3) % 3) - 1.f, 4.f);
		Place(PartA + i, Offsets[i] + FVector(0.f, 0.f, H * 50.f - 10.f), FromZ(Tilt), FVector(0.55f, 0.55f, FMath::Max(H, 0.01f)));
	}
	if (!bImpacted && S >= 0.f)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Feet + FVector(0.f, 0.f, 30.f), Color, true, 1.6f);
		}
		Shake(22.f);
	}
	Light->SetWorldLocation(CasterFeet + FVector(0.f, 0.f, 200.f));
	Light->SetIntensity(S >= 0.f && S < 0.5f ? 60000.f * (1.f - S / 0.5f) : 0.f);
}

// ---- Bloom: a column of healing light with petals spiralling up ----

void ASpellCinematic::SetupBloom()
{
	Duration = ImpactAt + 1.f;
	const FLinearColor Green(0.3f, 1.f, 0.4f);
	const FLinearColor Gold(1.f, 0.85f, 0.4f);
	PartA = AddPart(EShape::Cylinder, Green, 2.5f); // pillar
	PartB = AddPart(EShape::Cylinder, Gold, 3.f);   // ground ring
	for (int32 i = 0; i < 12; ++i)
	{
		Group.Add(AddPart(EShape::Sphere, i % 2 ? Gold : Green, 8.f));
	}
	Light->SetLightColor(Green);
}

void ASpellCinematic::TickBloom()
{
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	const float Rise = FMath::Clamp((Age - (ImpactAt - 0.5f)) / 0.4f, 0.f, 1.f);
	const float Fade = FMath::Clamp(1.f - (Age - ImpactAt - 0.3f) / 0.6f, 0.f, 1.f);
	const float Height = 900.f * Rise;
	const float Scale = bBig ? 1.3f : 1.f;
	Place(PartA, Tg.Feet + FVector(0.f, 0.f, Height * 0.5f), FRotator::ZeroRotator, FVector(1.6f * Scale, 1.6f * Scale, Height / 100.f));
	Glow(PartA, 2.5f * Fade);
	const float RingR = FMath::Lerp(40.f, 140.f, Rise) * Scale;
	Place(PartB, Tg.Feet + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(RingR / 50.f, RingR / 50.f, 0.02f));
	Glow(PartB, 3.f * Fade);
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float Phase = Age * 3.f + i * (2.f * PI / Group.Num());
		const float Z = FMath::Fmod(Age * 260.f + i * 60.f, 700.f);
		const FVector Pos = Tg.Feet + FVector(FMath::Cos(Phase) * 90.f * Scale, FMath::Sin(Phase) * 90.f * Scale, Z);
		Place(Group[i], Pos, FRotator::ZeroRotator, FVector(0.12f * Rise));
		Glow(Group[i], 8.f * Fade);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(Tg.Chest, FLinearColor(0.3f, 1.f, 0.4f), false, 1.6f);
	}
	Light->SetWorldLocation(Tg.Feet + FVector(0.f, 0.f, 200.f));
	Light->SetIntensity(40000.f * Rise * Fade);
}

// ---- Bolt: an ordinary spell, a dart of light from the wand ----
// Every wand casts the same way. Fancier wands only dress the dart up:
// Legendary adds a brighter, thicker streak, Relic adds circling motes.

void ASpellCinematic::SetupBolt()
{
	Duration = ImpactAt + 0.3f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = From;
	P3 = Tg.Chest;
	const float Scale = bBig ? 1.5f : 1.f;
	const bool bFancy = Weapon != EWeapon::Common;
	PartA = AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor::White, 0.4f), bFancy ? 22.f : 16.f);
	PartB = AddPart(EShape::Cylinder, Color, bFancy ? 9.f : 6.f);
	if (Weapon == EWeapon::Relic)
	{
		for (int32 i = 0; i < 3; ++i)
		{
			Group.Add(AddPart(EShape::Sphere, FLinearColor(1.f, 0.8f, 0.3f), 14.f));
		}
	}
	Light->SetIntensity(15000.f * Scale);
	Light->SetAttenuationRadius(600.f);
}

void ASpellCinematic::TickBolt()
{
	const float Scale = bBig ? 1.5f : 1.f;
	const float Start = ImpactAt - 0.35f;
	const float T = FMath::Clamp((Age - Start) / (ImpactAt - Start), 0.f, 1.f);
	// A slight arc so it reads as thrown, not a laser.
	const FVector Pos = FMath::Lerp(P0, P3, T) + FVector(0.f, 0.f, 60.f * FMath::Sin(T * PI));
	const bool bFlying = Age >= Start && !bImpacted;
	const FVector Dir = (P3 - P0).GetSafeNormal();
	const float Thick = (Weapon == EWeapon::Common ? 7.f : 11.f) * Scale;
	Show(PartA, bFlying);
	Show(PartB, bFlying);
	Place(PartA, Pos, FRotator::ZeroRotator, FVector(0.18f * Scale));
	Beam(PartB, Pos - Dir * 170.f * Scale, Pos, Thick);
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float A = Age * 18.f + i * 2.1f;
		Show(Group[i], bFlying);
		Place(Group[i], Pos + FVector(FMath::Cos(A), FMath::Sin(A), FMath::Sin(A * 0.5f)) * 30.f * Scale, FRotator::ZeroRotator, FVector(0.06f));
	}
	Light->SetWorldLocation(Pos);
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (int32 i = 0; i < Parts.Num(); ++i)
		{
			Show(i, false);
		}
		Spark(P3, Color, true, 1.2f * Scale);
		Light->SetIntensity(0.f);
		Shake(bBig ? 8.f : 4.f);
	}
}

// ---- Sigil: a glowing ring with runes under the caster while they cast ----

void ASpellCinematic::SetupSigil()
{
	Duration = 1.1f;
	constexpr int32 Pieces = 28;
	for (int32 i = 0; i < Pieces; ++i)
	{
		Group.Add(AddPart(EShape::Cube, Color, 4.f));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		Group.Add(AddPart(EShape::Cube, FMath::Lerp(Color, FLinearColor::White, 0.4f), 6.f));
	}
}

void ASpellCinematic::TickSigil()
{
	constexpr int32 Pieces = 28;
	const float In = FMath::Clamp(Age / 0.2f, 0.f, 1.f);
	const float Out = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	const float Radius = (bBig ? 130.f : 95.f) * (0.6f + 0.4f * In);
	const float Spin = Age * (bBig ? 120.f : 80.f);
	const float Seg = 2.f * PI * Radius / Pieces;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const bool bRune = i >= Pieces;
		const int32 k = bRune ? i - Pieces : i;
		const float A = FMath::DegreesToRadians(bRune ? -Spin + k * 60.f : Spin + k * (360.f / Pieces));
		const float R = bRune ? Radius * 0.72f : Radius;
		const FVector Pos = CasterFeet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 3.f);
		if (bRune)
		{
			Place(Group[i], Pos, FRotator(0.f, FMath::RadiansToDegrees(A) + 45.f, 0.f), FVector(0.16f, 0.16f, 0.02f) * In);
		}
		else
		{
			Place(Group[i], Pos, FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f), FVector(Seg / 100.f * 0.8f, 0.06f, 0.02f));
		}
		Glow(Group[i], (bRune ? 6.f : 4.f) * In * Out);
	}
}

// ---- Rock: a spinning boulder lobbed at the target ----

void ASpellCinematic::SetupRock()
{
	Duration = ImpactAt + 0.6f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = From + FVector(0.f, 0.f, 40.f);
	P3 = Tg.Chest;
	const FLinearColor Rock(0.32f, 0.24f, 0.16f);
	PartA = AddPart(EShape::Sphere, Rock, 0.f, true);
	for (int32 i = 0; i < 4; ++i)
	{
		Group.Add(AddPart(EShape::Cube, Rock * 0.8f, 0.f, true)); // jagged bits stuck to it
	}
	PartB = AddPart(EShape::Cylinder, FLinearColor(0.75f, 0.6f, 0.4f), 3.f); // dust ring
	Show(PartB, false);
}

void ASpellCinematic::TickRock()
{
	const float Scale = bBig ? 1.f : 0.45f;
	const float Start = ImpactAt - 0.6f;
	if (Age < ImpactAt)
	{
		const float T = FMath::Clamp((Age - Start) / (ImpactAt - Start), 0.f, 1.f);
		const FVector Pos = FMath::Lerp(P0, P3, T) + FVector(0.f, 0.f, 320.f * Scale * FMath::Sin(T * PI));
		const FRotator Spin(Age * 520.f, Age * 300.f, 0.f);
		const bool bVisible = Age >= Start;
		Show(PartA, bVisible);
		Place(PartA, Pos, Spin, FVector(0.9f, 0.8f, 0.75f) * Scale);
		for (int32 i = 0; i < Group.Num(); ++i)
		{
			Show(Group[i], bVisible);
			const FVector Off = Spin.RotateVector(FVector(FMath::Cos(i * 1.6f), FMath::Sin(i * 1.6f), (i % 2) ? 0.4f : -0.4f) * 38.f * Scale);
			Place(Group[i], Pos + Off, Spin + FRotator(i * 40.f, i * 25.f, 0.f), FVector(0.35f) * Scale);
		}
		return;
	}
	if (!bImpacted)
	{
		bImpacted = true;
		Show(PartA, false);
		for (int32 P : Group) Show(P, false);
		Show(PartB, true);
		Spark(P3, FLinearColor(0.75f, 0.6f, 0.4f), true, 1.8f * Scale + 0.4f);
		Shake(bBig ? 14.f : 5.f);
	}
	const float T = FMath::Clamp((Age - ImpactAt) / 0.5f, 0.f, 1.f);
	const float R = FMath::Lerp(40.f, 300.f * Scale + 60.f, FMath::Sqrt(T));
	Place(PartB, Targets.Num() ? Targets[0].Feet + FVector(0.f, 0.f, 3.f) : P3, FRotator::ZeroRotator, FVector(R / 50.f, R / 50.f, 0.03f));
	Glow(PartB, 3.f * (1.f - T));
}

// ---- Lance: a spear of fire thrown straight through the target ----

void ASpellCinematic::SetupLance()
{
	Duration = ImpactAt + 0.7f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = From;
	P3 = Tg.Chest;
	PartA = AddPart(EShape::Cone, FLinearColor(1.f, 0.45f, 0.06f), 10.f);  // spear head + shaft
	PartB = AddPart(EShape::Cylinder, FLinearColor(1.f, 0.9f, 0.6f), 25.f); // white-hot core
	PartC = AddPart(EShape::Cylinder, FLinearColor(1.f, 0.35f, 0.05f), 4.f); // impact ring
	Show(PartC, false);
	Light->SetLightColor(FLinearColor(1.f, 0.45f, 0.1f));
}

void ASpellCinematic::TickLance()
{
	const float Start = ImpactAt - 0.32f;
	const FVector Dir = (P3 - P0).GetSafeNormal();
	if (Age < ImpactAt)
	{
		// Forms at the wand first, then flies.
		const float Form = FMath::Clamp(Age / FMath::Max(0.01f, Start), 0.f, 1.f);
		const float T = FMath::Clamp((Age - Start) / (ImpactAt - Start), 0.f, 1.f);
		const FVector Tip = FMath::Lerp(P0 + Dir * 60.f, P3, T * T);
		const float Len = 260.f * Form;
		Place(PartA, Tip - Dir * Len * 0.5f, FromZ(Dir), FVector(0.32f * Form, 0.32f * Form, Len / 100.f));
		Beam(PartB, Tip - Dir * Len * 0.9f, Tip - Dir * 20.f, 8.f * Form);
		Light->SetWorldLocation(Tip);
		Light->SetIntensity(40000.f * Form);
		if (T > 0.f && Age >= NextTrail)
		{
			NextTrail = Age + 0.04f;
			Spark(Tip - Dir * Len, FLinearColor(1.f, 0.45f, 0.06f), false, 0.8f);
		}
		return;
	}
	if (!bImpacted)
	{
		bImpacted = true;
		Show(PartA, false);
		Show(PartB, false);
		Show(PartC, true);
		Spark(P3, FLinearColor(1.f, 0.4f, 0.05f), true, 2.f);
		Spark(P3 + Dir * 120.f, FLinearColor(1.f, 0.7f, 0.3f), true, 1.2f);
		Shake(12.f);
	}
	const float T = FMath::Clamp((Age - ImpactAt) / 0.6f, 0.f, 1.f);
	const float R = FMath::Lerp(30.f, 260.f, FMath::Sqrt(T));
	Place(PartC, P3, FromZ(Dir), FVector(R / 50.f, R / 50.f, 0.03f));
	Glow(PartC, 5.f * (1.f - T));
	Light->SetWorldLocation(P3);
	Light->SetIntensity(90000.f * (1.f - T) * (1.f - T));
}

// ---- Flames: fire bursts up out of the ground around each target ----

void ASpellCinematic::SetupFlames()
{
	Duration = ImpactAt + 0.9f;
	for (const SpellFx::FTarget& Tg : Targets)
	{
		for (int32 i = 0; i < 9; ++i)
		{
			const float A = 2.f * PI * i / 9.f;
			const float R = (i == 0) ? 0.f : 70.f;
			Offsets.Add(Tg.Feet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f));
			Group.Add(AddPart(EShape::Cone, i % 2 ? FLinearColor(1.f, 0.55f, 0.08f) : FLinearColor(1.f, 0.28f, 0.03f), 8.f));
		}
	}
	Light->SetLightColor(FLinearColor(1.f, 0.4f, 0.08f));
}

void ASpellCinematic::TickFlames()
{
	const float Rise = FMath::Clamp((Age - (ImpactAt - 0.25f)) / 0.25f, 0.f, 1.f);
	const float Fade = FMath::Clamp(1.f - (Age - ImpactAt - 0.3f) / 0.5f, 0.f, 1.f);
	const float Scale = bBig ? 1.3f : 1.f;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const bool bCenter = (i % 9) == 0;
		const float Flicker = 0.8f + 0.35f * FMath::Sin(Age * 23.f + i * 1.7f);
		const float H = (bCenter ? 2.6f : 1.4f) * Rise * Fade * Flicker * Scale;
		const float W = (bCenter ? 0.75f : 0.4f) * Scale;
		Place(Group[i], Offsets[i] + FVector(0.f, 0.f, H * 50.f), FRotator(FMath::Sin(Age * 9.f + i) * 6.f, 0.f, FMath::Cos(Age * 7.f + i) * 6.f), FVector(W, W, FMath::Max(0.01f, H)));
		Glow(Group[i], 8.f * Fade);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(1.f, 0.4f, 0.05f), true, 1.4f * Scale);
		}
		Shake(6.f);
	}
	Light->SetWorldLocation(Center());
	Light->SetIntensity(70000.f * Rise * Fade);
}

// ---- Swirl: motes of light spiral up around the caster (buffs, Focus) ----

void ASpellCinematic::SetupSwirl()
{
	Duration = 1.3f;
	PartA = AddPart(EShape::Cylinder, Color, 3.f);
	for (int32 i = 0; i < 14; ++i)
	{
		Group.Add(AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor::White, (i % 3) * 0.25f), 14.f));
	}
}

void ASpellCinematic::TickSwirl()
{
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	const float Fade = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float Lag = i * 0.045f;
		const float T = FMath::Clamp((Age - Lag) / 0.9f, 0.f, 1.f);
		const float A = T * 4.f * PI + i * 0.9f;
		const float R = FMath::Lerp(110.f, 30.f, T);
		Place(Group[i], Tg.Feet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 10.f + T * 210.f), FRotator::ZeroRotator, FVector(0.09f * (T > 0.f ? 1.f : 0.f)));
		Glow(Group[i], 14.f * Fade);
	}
	const float RR = FMath::Lerp(40.f, 120.f, FMath::Clamp(Age / 0.3f, 0.f, 1.f));
	Place(PartA, Tg.Feet + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(RR / 50.f, RR / 50.f, 0.02f));
	Glow(PartA, 3.f * Fade);
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(Tg.Chest + FVector(0.f, 0.f, 60.f), Color, false, 1.f);
	}
}

// ---- Brand: a burning rune drops onto the target (weaknesses) ----

void ASpellCinematic::SetupBrand()
{
	Duration = ImpactAt + 0.5f;
	const FLinearColor Mark = FMath::Lerp(Color, FLinearColor(0.7f, 0.2f, 1.f), 0.35f);
	for (int32 i = 0; i < 6; ++i)
	{
		Group.Add(AddPart(EShape::Cube, Mark, 10.f)); // two triangles = a star
	}
	PartA = AddPart(EShape::Cylinder, Mark, 4.f);   // ring around it
}

void ASpellCinematic::TickBrand()
{
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	const float T = FMath::Clamp(Age / ImpactAt, 0.f, 1.f);
	const float Fade = FMath::Clamp((Duration - Age) / 0.3f, 0.f, 1.f);
	const FVector C = Tg.Chest + FVector(0.f, 0.f, FMath::Lerp(320.f, 40.f, T * T));
	const float Spin = Age * 400.f;
	const float R = 55.f;
	for (int32 t = 0; t < 2; ++t)
	{
		for (int32 k = 0; k < 3; ++k)
		{
			const float A0 = FMath::DegreesToRadians(Spin + t * 60.f + k * 120.f);
			const float A1 = FMath::DegreesToRadians(Spin + t * 60.f + (k + 1) * 120.f);
			const FVector V0 = C + FVector(FMath::Cos(A0) * R, FMath::Sin(A0) * R, 0.f);
			const FVector V1 = C + FVector(FMath::Cos(A1) * R, FMath::Sin(A1) * R, 0.f);
			const int32 P = Group[t * 3 + k];
			Place(P, (V0 + V1) * 0.5f, (V1 - V0).Rotation(), FVector(FVector::Dist(V0, V1) / 100.f, 0.05f, 0.03f));
			Glow(P, 10.f * Fade);
		}
	}
	Place(PartA, C, FRotator::ZeroRotator, FVector(R * 1.25f / 50.f, R * 1.25f / 50.f, 0.015f));
	Glow(PartA, 4.f * Fade);
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(Tg.Chest, Color, false, 1.3f);
		Shake(3.f);
	}
}

// ---- Barrier: a shield bubble snaps up around the target ----

void ASpellCinematic::SetupBarrier()
{
	Duration = ImpactAt + 0.6f;
	PartA = AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor(1.f, 0.9f, 0.6f), 0.4f), 2.f);
	for (int32 i = 0; i < 6; ++i)
	{
		Group.Add(AddPart(EShape::Cube, Color, 6.f)); // plates that fly in and lock together
	}
}

void ASpellCinematic::TickBarrier()
{
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	const FVector C = Tg.Feet + FVector(0.f, 0.f, 100.f);
	const float T = FMath::Clamp(Age / ImpactAt, 0.f, 1.f);
	const float Pop = Age < ImpactAt ? 0.f : FMath::Clamp((Age - ImpactAt) / 0.15f, 0.f, 1.f);
	const float Fade = FMath::Clamp((Duration - Age) / 0.35f, 0.f, 1.f);
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float A = 2.f * PI * i / Group.Num() + Age * 3.f;
		const float R = FMath::Lerp(320.f, 120.f, T);
		const FVector P = C + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, FMath::Sin(A * 2.f) * 30.f);
		Show(Group[i], Pop < 1.f);
		Place(Group[i], P, FRotator(0.f, FMath::RadiansToDegrees(A), 0.f), FVector(0.05f, 0.5f, 0.7f));
	}
	const float S = Pop * (1.f + 0.2f * FMath::Sin(Pop * PI));
	Place(PartA, C, FRotator::ZeroRotator, FVector(1.6f, 1.6f, 2.2f) * S);
	Glow(PartA, (1.f + 4.f * (1.f - Pop)) * Fade);
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(C, Color, false, 1.2f);
	}
}

// ---- Hex: dark rings and spikes rise under each enemy (negative auras) ----

void ASpellCinematic::SetupHex()
{
	Duration = ImpactAt + 0.8f;
	const FLinearColor Dark(0.55f, 0.1f, 0.85f);
	for (const SpellFx::FTarget& Tg : Targets)
	{
		Offsets.Add(Tg.Feet);
		Group.Add(AddPart(EShape::Cylinder, Dark, 4.f));
		for (int32 i = 0; i < 6; ++i)
		{
			Group.Add(AddPart(EShape::Cone, FMath::Lerp(Dark, Color, 0.3f), 5.f));
		}
	}
}

void ASpellCinematic::TickHex()
{
	const float T = FMath::Clamp((Age - (ImpactAt - 0.4f)) / 0.4f, 0.f, 1.f);
	const float Fade = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	for (int32 k = 0; k < Offsets.Num(); ++k)
	{
		const int32 Base = k * 7;
		const float R = FMath::Lerp(20.f, 120.f, T);
		Place(Group[Base], Offsets[k] + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(R / 50.f, R / 50.f, 0.02f));
		Glow(Group[Base], 4.f * Fade);
		for (int32 i = 0; i < 6; ++i)
		{
			const float A = 2.f * PI * i / 6.f - Age * 2.f;
			const FVector P = Offsets[k] + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
			const float H = T * Fade * 1.1f;
			Place(Group[Base + 1 + i], P + FVector(0.f, 0.f, H * 50.f), FRotator::ZeroRotator, FVector(0.18f, 0.18f, FMath::Max(0.01f, H)));
		}
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(0.55f, 0.1f, 0.85f), false, 1.2f);
		}
	}
}

// ---- Wave: a ring of power rolls out across the whole field (globals) ----

void ASpellCinematic::SetupWave()
{
	Duration = ImpactAt + 0.8f;
	for (int32 i = 0; i < 48; ++i)
	{
		Group.Add(AddPart(EShape::Cube, Color, 6.f));
	}
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(3000.f);
}

void ASpellCinematic::TickWave()
{
	const float T = FMath::Clamp(Age / (ImpactAt + 0.5f), 0.f, 1.f);
	const float R = FMath::Lerp(60.f, 1500.f, T);
	const float Seg = 2.f * PI * R / Group.Num();
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float A = 2.f * PI * i / Group.Num();
		const FVector P = CasterFeet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 20.f + 40.f * FMath::Sin(T * PI));
		Place(Group[i], P, FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f), FVector(Seg / 100.f * 1.05f, 0.1f, 0.8f * (1.f - T) + 0.05f));
		Glow(Group[i], 6.f * (1.f - T));
	}
	Light->SetWorldLocation(CasterFeet + FVector(0.f, 0.f, 400.f));
	Light->SetIntensity(120000.f * FMath::Sin(T * PI));
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Shake(6.f);
	}
}

// ---- Status aura: what's on a fighter, shown around them until it wears off ----
// Buffs are glowing blades hovering around the upper body, weaknesses dark
// shards over the head, shields a bubble with spinning ward rings, a positive
// aura rising pillars of light, a negative aura a dark swirl. Each pops in with
// a flash when it lands and carries its own light so it reads at night.

namespace
{
float StatusPop(float T)
{
	if (T < 0.18f) return FMath::InterpEaseOut(0.f, 1.35f, T / 0.18f, 2.f);
	if (T < 0.4f) return FMath::Lerp(1.35f, 1.f, (T - 0.18f) / 0.22f);
	return 1.f;
}
}

AStatusAura::AStatusAura()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
	TagText = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Tags"));
	TagText->SetupAttachment(Root);
	TagText->SetHorizontalAlignment(EHTA_Center);
	TagText->SetVerticalAlignment(EVRTA_TextBottom);
	TagText->SetWorldSize(36.f); // readable from the high duel camera
	TagText->SetTextRenderColor(FColor(255, 225, 150));
}

int32 AStatusAura::Add(EShape Shape, const FLinearColor& C, float Strength)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
	M->SetStaticMesh(SnowmanVisuals::ShapeMesh(Shape));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetupAttachment(Root);
	UMaterialInstanceDynamic* Mat = SnowmanVisuals::MakeGlow(this, C, Strength);
	M->SetMaterial(0, Mat);
	M->SetVisibility(false);
	M->RegisterComponent();
	Parts.Add(M);
	Mats.Add(Mat);
	return Parts.Num() - 1;
}

void AStatusAura::Tint(int32 Part, const FLinearColor& C)
{
	if (Mats.IsValidIndex(Part) && Mats[Part])
	{
		Mats[Part]->SetVectorParameterValue(TEXT("Color"), C);
	}
}

void AStatusAura::Show(const TArray<int32>& Pieces, bool bOn)
{
	for (int32 P : Pieces) Parts[P]->SetVisibility(bOn);
}

void AStatusAura::Place(int32 Part, const FVector& Loc, const FRotator& Rot, const FVector& Scale)
{
	Parts[Part]->SetRelativeLocationAndRotation(Loc, Rot);
	Parts[Part]->SetRelativeScale3D(Scale);
}

UPointLightComponent* AStatusAura::MakeLight(const FLinearColor& Color)
{
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetupAttachment(Root);
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(0.f);
	L->SetAttenuationRadius(420.f);
	L->SetCastShadows(false);
	L->SetVolumetricScatteringIntensity(0.f);
	L->SetLightColor(Color);
	L->RegisterComponent();
	return L;
}

void AStatusAura::Follow(USkeletalMeshComponent* InBody)
{
	Body = InBody;
	for (int32 i = 0; i < MaxMarks; ++i)
	{
		BladeParts[i].Add(Add(EShape::Cube, FLinearColor::White, 9.f));  // blade
		BladeParts[i].Add(Add(EShape::Cube, FLinearColor::White, 5.f));  // guard
		BladeParts[i].Add(Add(EShape::Cone, FLinearColor::White, 14.f)); // tip
		CrackParts[i].Add(Add(EShape::Cone, FLinearColor(0.02f, 0.f, 0.04f), 0.f)); // dark core
		CrackParts[i].Add(Add(EShape::Cone, FLinearColor::White, 7.f));             // glowing rim
	}
	Bubble = Add(EShape::Sphere, FLinearColor::White, 0.3f);
	for (int32 r = 0; r < 3; ++r)
	{
		for (int32 i = 0; i < 22; ++i) ShieldRings[r].Add(Add(EShape::Cube, FLinearColor::White, 7.f));
	}
	for (int32 i = 0; i < 6; ++i) Pillars.Add(Add(EShape::Cylinder, FLinearColor::White, 5.f));
	for (int32 i = 0; i < 14; ++i) Motes.Add(Add(EShape::Sphere, FLinearColor::White, 14.f));
	for (int32 i = 0; i < 24; ++i) BlessRing.Add(Add(EShape::Cube, FLinearColor::White, 5.f));
	for (int32 i = 0; i < 9; ++i) Flames.Add(Add(EShape::Cone, FLinearColor(1.f, 0.4f, 0.05f), 9.f));
	for (int32 i = 0; i < 18; ++i) HexRing.Add(Add(EShape::Cube, FLinearColor(0.55f, 0.1f, 0.85f), 6.f));
	for (int32 i = 0; i < 10; ++i) HexMotes.Add(Add(EShape::Sphere, FLinearColor(0.45f, 0.05f, 0.75f), 8.f));
	for (int32 i = 0; i < 3; ++i) Stars.Add(Add(EShape::Sphere, FLinearColor(1.f, 0.95f, 0.3f), 14.f));

	const FLinearColor LightCols[KCount] = { FLinearColor(1.f, 0.8f, 0.3f), FLinearColor(0.6f, 0.2f, 1.f), FLinearColor(0.6f, 0.85f, 1.f),
		FLinearColor(0.4f, 1.f, 0.5f), FLinearColor(0.5f, 0.1f, 0.9f), FLinearColor(1.f, 0.45f, 0.1f) };
	for (int32 k = 0; k < KCount; ++k)
	{
		Lights.Add(MakeLight(LightCols[k]));
		UFXSystemComponent* Loop = nullptr;
		const TCHAR* Path = SpellFx::StatusLoopFx[k];
		if (Path && *Path)
		{
			UObject* Asset = LoadObject<UObject>(nullptr, Path);
			if (UNiagaraSystem* Sys = Cast<UNiagaraSystem>(Asset))
			{
				UNiagaraComponent* N = NewObject<UNiagaraComponent>(this);
				N->SetAsset(Sys);
				Loop = N;
			}
			else if (UParticleSystem* PS = Cast<UParticleSystem>(Asset))
			{
				UParticleSystemComponent* P = NewObject<UParticleSystemComponent>(this);
				P->SetTemplate(PS);
				Loop = P;
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("StatusLoopFx %d not found: %s"), k, Path);
			}
			if (Loop)
			{
				Loop->SetAutoActivate(false);
				Loop->SetupAttachment(Root);
				Loop->RegisterComponent();
			}
		}
		Loops.Add(Loop);
	}
}

void AStatusAura::Toggle(EKind Kind, bool bOn, const FLinearColor& Color)
{
	if (bOn && !bOnNow[Kind])
	{
		OnSince[Kind] = Age;
		// A flash where it lands, so you see the moment it's applied.
		if (const USkeletalMeshComponent* B = Body.Get())
		{
			if (UNiagaraSystem* Sys = NiagaraSystem(false))
			{
				const float H = 180.f * B->GetComponentScale().Z;
				if (UNiagaraComponent* Fx = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Sys, B->GetComponentLocation() + FVector(0.f, 0.f, H * 0.55f), FRotator::ZeroRotator, FVector(0.8f)))
				{
					Fx->SetColorParameter(TEXT("Color"), Color);
				}
			}
		}
	}
	bOnNow[Kind] = bOn;
	if (Lights.IsValidIndex(Kind) && Lights[Kind])
	{
		Lights[Kind]->SetLightColor(Color);
		if (!bOn) Lights[Kind]->SetIntensity(0.f);
	}
	if (Loops.IsValidIndex(Kind) && Loops[Kind])
	{
		if (bOn)
		{
			Loops[Kind]->SetColorParameter(TEXT("Color"), Color);
			if (!Loops[Kind]->IsActive()) Loops[Kind]->Activate(true);
		}
		else if (Loops[Kind]->IsActive())
		{
			Loops[Kind]->Deactivate();
		}
	}
}

void AStatusAura::SetLook(const FStatusLook& Look)
{
	Current = Look;
	for (int32 i = 0; i < MaxMarks; ++i)
	{
		const bool bBlade = i < Look.Blades.Num();
		Show(BladeParts[i], bBlade);
		if (bBlade) for (int32 P : BladeParts[i]) Tint(P, Look.Blades[i]);
		const bool bCrack = i < Look.Cracks.Num();
		Show(CrackParts[i], bCrack);
		if (bCrack) Tint(CrackParts[i][1], Look.Cracks[i]);
	}
	Parts[Bubble]->SetVisibility(Look.Shields > 0);
	Tint(Bubble, Look.ShieldColor);
	for (int32 r = 0; r < 3; ++r)
	{
		Show(ShieldRings[r], r < Look.Shields);
		for (int32 P : ShieldRings[r]) Tint(P, Look.ShieldColor);
	}
	Show(Pillars, Look.bBlessing);
	Show(Motes, Look.bBlessing);
	Show(BlessRing, Look.bBlessing);
	for (int32 P : Pillars) Tint(P, Look.BlessColor);
	for (int32 P : Motes) Tint(P, Look.BlessColor);
	for (int32 P : BlessRing) Tint(P, Look.BlessColor);
	for (int32 i = 0; i < Flames.Num(); ++i) Parts[Flames[i]]->SetVisibility(i < FMath::Min(Look.Burns * 3, Flames.Num()));
	Show(HexRing, Look.bHex);
	Show(HexMotes, Look.bHex);
	Show(Stars, Look.bStun);

	Toggle(KBlades, Look.Blades.Num() > 0, Look.Blades.Num() > 0 ? Look.Blades[0] : FLinearColor::White);
	Toggle(KCracks, Look.Cracks.Num() > 0, Look.Cracks.Num() > 0 ? Look.Cracks[0] : FLinearColor::White);
	Toggle(KShield, Look.Shields > 0, Look.ShieldColor);
	Toggle(KBless, Look.bBlessing, Look.BlessColor);
	Toggle(KHex, Look.bHex, FLinearColor(0.5f, 0.1f, 0.9f));
	Toggle(KBurn, Look.Burns > 0, FLinearColor(1.f, 0.45f, 0.1f));

	TagText->SetText(FText::FromString(Look.Tags));
	TagText->SetVisibility(!Look.Tags.IsEmpty());
}

void AStatusAura::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const USkeletalMeshComponent* B = Body.Get();
	if (!B)
	{
		Destroy();
		return;
	}
	const FVector Feet = B->GetComponentLocation();
	const float Height = 180.f * B->GetComponentScale().Z;
	const float W = FMath::Max(0.7f, B->GetComponentScale().X);
	SetActorLocation(Feet);
	if (Lights.Num() < KCount) return;
	auto PopOf = [&](EKind K) { return StatusPop(Age - OnSince[K]); };
	auto Frac = [](float X) { return X - FMath::FloorToFloat(X); };

	// Buff blades: hover in a slow halo around the shoulders, point up, bob.
	{
		const int32 N = FMath::Min(Current.Blades.Num(), MaxMarks);
		const float S = PopOf(KBlades) * W;
		for (int32 i = 0; i < N; ++i)
		{
			const float A = Age * 0.7f + 2.f * PI * i / N;
			const float Z = Height * 0.78f + FMath::Sin(Age * 2.2f + i * 1.7f) * 10.f;
			const FVector C(FMath::Cos(A) * 78.f * W, FMath::Sin(A) * 78.f * W, Z);
			const FRotator R(0.f, FMath::RadiansToDegrees(A), 0.f);
			Place(BladeParts[i][0], C, R, FVector(0.03f, 0.11f, 0.6f) * S);
			Place(BladeParts[i][1], C - FVector(0.f, 0.f, 30.f * S), R, FVector(0.05f, 0.32f, 0.05f) * S);
			Place(BladeParts[i][2], C + FVector(0.f, 0.f, 36.f * S), R, FVector(0.11f, 0.11f, 0.14f) * S);
		}
		if (Lights[KBlades]) { Lights[KBlades]->SetRelativeLocation(FVector(0.f, 0.f, Height * 0.8f)); if (N > 0) Lights[KBlades]->SetIntensity(160.f + 60.f * N + 300.f * FMath::Max(0.f, PopOf(KBlades) - 1.f)); }
	}
	// Weakness shards: dark cones pointing down over the head, drifting slowly.
	{
		const int32 N = FMath::Min(Current.Cracks.Num(), MaxMarks);
		const float S = PopOf(KCracks) * W;
		for (int32 i = 0; i < N; ++i)
		{
			const float A = -Age * 0.5f + 2.f * PI * i / N;
			const float R = N > 1 ? 42.f * W : 0.f;
			const FVector C(FMath::Cos(A) * R, FMath::Sin(A) * R, Height + 50.f + FMath::Sin(Age * 3.f + i) * 7.f);
			const FRotator Rot(180.f, Age * 60.f + i * 40.f, 0.f);
			Place(CrackParts[i][0], C, Rot, FVector(0.2f, 0.2f, 0.34f) * S);
			Place(CrackParts[i][1], C + FVector(0.f, 0.f, 3.f), Rot, FVector(0.27f, 0.27f, 0.42f) * S);
		}
		if (Lights[KCracks]) { Lights[KCracks]->SetRelativeLocation(FVector(0.f, 0.f, Height + 40.f)); if (N > 0) Lights[KCracks]->SetIntensity(90.f + 30.f * N); }
	}
	// Shield: a faint bubble with spinning ward rings, one per shield.
	if (Current.Shields > 0)
	{
		const float S = PopOf(KShield);
		const FVector Mid(0.f, 0.f, Height * 0.52f);
		const float Pulse = 1.f + 0.03f * FMath::Sin(Age * 4.f);
		Place(Bubble, Mid, FRotator::ZeroRotator, FVector(1.55f * W, 1.55f * W, Height / 82.f) * Pulse * S);
		for (int32 r = 0; r < FMath::Min(Current.Shields, 3); ++r)
		{
			const FQuat Q = FQuat(FRotator(25.f + r * 55.f, Age * (60.f + r * 25.f) * (r % 2 ? -1.f : 1.f) + r * 60.f, 0.f));
			const float Rad = (88.f + r * 8.f) * W * S;
			const int32 Count = ShieldRings[r].Num();
			const float Seg = 2.f * PI * Rad / Count;
			for (int32 i = 0; i < Count; ++i)
			{
				const float A = 2.f * PI * i / Count;
				const FVector P = Mid + Q.RotateVector(FVector(FMath::Cos(A) * Rad, FMath::Sin(A) * Rad, 0.f));
				const FRotator Rot = (Q * FQuat(FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f))).Rotator();
				// Gaps every few segments read as runes on the ring.
				const float Len = (i % 4 == 3) ? 0.25f : 0.8f;
				Place(ShieldRings[r][i], P, Rot, FVector(Seg / 100.f * Len, 0.035f, 0.02f));
			}
		}
		if (Lights[KShield]) { Lights[KShield]->SetRelativeLocation(Mid); Lights[KShield]->SetIntensity(140.f + 80.f * Current.Shields); }
	}
	// Positive aura: pillars of light rising and fading, motes spiralling up, a ring at the feet.
	if (Current.bBlessing)
	{
		const float S = PopOf(KBless);
		for (int32 i = 0; i < Pillars.Num(); ++i)
		{
			const float P = Frac(Age * 0.55f + i / float(Pillars.Num()));
			const float A = 2.f * PI * i / Pillars.Num() + Age * 0.3f;
			const float H = Height * 1.35f * P;
			Place(Pillars[i], FVector(FMath::Cos(A) * 88.f * W, FMath::Sin(A) * 88.f * W, H * 0.5f), FRotator::ZeroRotator,
				FVector(0.07f * (1.f - P) * S + 0.01f, 0.07f * (1.f - P) * S + 0.01f, FMath::Max(H, 1.f) / 100.f));
		}
		for (int32 i = 0; i < Motes.Num(); ++i)
		{
			const float P = Frac(Age * 0.35f + i / float(Motes.Num()));
			const float A = Age * 2.f + i * 2.4f;
			const float R = 62.f * W * (1.f - 0.4f * P);
			Place(Motes[i], FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, P * Height * 1.3f), FRotator::ZeroRotator, FVector((0.07f * (1.f - P) + 0.02f) * S));
		}
		const int32 Count = BlessRing.Num();
		const float Rad = 98.f * W * S;
		for (int32 i = 0; i < Count; ++i)
		{
			const float A = 2.f * PI * i / Count + Age * 0.8f;
			Place(BlessRing[i], FVector(FMath::Cos(A) * Rad, FMath::Sin(A) * Rad, 4.f), FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f),
				FVector(2.f * PI * Rad / Count / 100.f * 0.7f, 0.06f, 0.03f));
		}
		if (Lights[KBless]) { Lights[KBless]->SetRelativeLocation(FVector(0.f, 0.f, Height * 0.35f)); Lights[KBless]->SetIntensity(220.f + 40.f * FMath::Sin(Age * 3.f)); }
	}
	// Negative aura: a dark ring turning the other way and motes sinking into the ground.
	if (Current.bHex)
	{
		const float S = PopOf(KHex);
		const int32 Count = HexRing.Num();
		const float Rad = 105.f * W * S;
		for (int32 i = 0; i < Count; ++i)
		{
			const float A = 2.f * PI * i / Count - Age * 1.4f;
			Place(HexRing[i], FVector(FMath::Cos(A) * Rad, FMath::Sin(A) * Rad, 5.f), FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f),
				FVector(2.f * PI * Rad / Count / 100.f * 0.6f, 0.07f, 0.03f));
		}
		for (int32 i = 0; i < HexMotes.Num(); ++i)
		{
			const float P = Frac(Age * 0.4f + i / float(HexMotes.Num()));
			const float A = -Age * 1.5f + i * 2.1f;
			Place(HexMotes[i], FVector(FMath::Cos(A) * 70.f * W, FMath::Sin(A) * 70.f * W, Height * 1.2f * (1.f - P)), FRotator::ZeroRotator, FVector(0.06f * S));
		}
		if (Lights[KHex]) { Lights[KHex]->SetRelativeLocation(FVector(0.f, 0.f, Height * 0.3f)); Lights[KHex]->SetIntensity(120.f); }
	}
	// Burns: flickering flames licking up from the feet, more for more burns.
	if (Current.Burns > 0)
	{
		const int32 N = FMath::Min(Current.Burns * 3, Flames.Num());
		for (int32 i = 0; i < N; ++i)
		{
			const float A = 2.f * PI * i / N + Age * 0.4f;
			const float H = (0.6f + 0.3f * FMath::Sin(Age * 17.f + i * 2.3f)) * W;
			Place(Flames[i], FVector(FMath::Cos(A) * 45.f * W, FMath::Sin(A) * 45.f * W, H * 50.f + Height * 0.12f * (i % 3)), FRotator::ZeroRotator, FVector(0.22f * W, 0.22f * W, H));
		}
		if (Lights[KBurn]) { Lights[KBurn]->SetRelativeLocation(FVector(0.f, 0.f, Height * 0.25f)); Lights[KBurn]->SetIntensity(150.f + 70.f * FMath::Sin(Age * 23.f) + 40.f * N); }
	}
	TagText->SetRelativeLocation(FVector(0.f, 0.f, Height + (Current.Cracks.Num() > 0 ? 110.f : 70.f)));
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - TagText->GetComponentLocation();
			TagText->SetWorldRotation(FRotator(0.f, ToCam.Rotation().Yaw, 0.f));
		}
	}
	for (int32 i = 0; i < Stars.Num(); ++i)
	{
		const float A = Age * 5.f + i * (2.f * PI / 3.f);
		Place(Stars[i], FVector(FMath::Cos(A) * 40.f, FMath::Sin(A) * 40.f, Height + 25.f), FRotator::ZeroRotator, FVector(0.11f));
	}
}

// ==== Summons: things that burst out of the circle and act ====

FVector ASpellCinematic::FightDir() const
{
	const FVector D = (Center() - CasterFeet).GetSafeNormal2D();
	return D.IsNearlyZero() ? FVector::ForwardVector : D;
}

void ASpellCinematic::Debris(const FVector& Where, const FLinearColor& C, float Amount)
{
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ASpellCinematic* Fx = GetWorld()->SpawnActor<ASpellCinematic>(Where, FRotator::ZeroRotator, Params))
	{
		Fx->CustomTimeDilation = CustomTimeDilation;
		Fx->Init(ESpell::Debris, Weapon, C, Where, Where, {}, 0.f, false, Amount);
	}
}

// ---- Debris: rocks and dirt thrown out of the ground, falling back with gravity ----

void ASpellCinematic::SetupDebris()
{
	Duration = 1.2f;
	const int32 Count = FMath::RoundToInt(8.f + 6.f * Power);
	const FLinearColor Dirt(0.28f, 0.22f, 0.16f);
	for (int32 i = 0; i < Count; ++i)
	{
		Group.Add(AddPart(EShape::Cube, i % 3 == 0 ? FMath::Lerp(Dirt, Color, 0.4f) : Dirt, 0.f, true));
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		const float Out = Rng.FRandRange(120.f, 380.f) * Power;
		Offsets.Add(FVector(FMath::Cos(A) * Out, FMath::Sin(A) * Out, Rng.FRandRange(450.f, 950.f) * FMath::Sqrt(Power)));
	}
	PartA = AddPart(EShape::Cylinder, FLinearColor(0.7f, 0.6f, 0.45f), 2.5f); // dust ring
	PartB = AddPart(EShape::Cylinder, FLinearColor(0.08f, 0.06f, 0.05f), 0.f, true); // crack in the ground
	Spark(CasterFeet + FVector(0.f, 0.f, 30.f), FLinearColor(0.7f, 0.6f, 0.45f), true, 0.9f * Power);
}

void ASpellCinematic::TickDebris()
{
	const float G = -2200.f;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const FVector V = Offsets[i];
		FVector P = CasterFeet + FVector(V.X * Age, V.Y * Age, V.Z * Age + 0.5f * G * Age * Age);
		P.Z = FMath::Max(P.Z, CasterFeet.Z + 5.f);
		const float Shrink = FMath::Clamp((Duration - Age) / 0.35f, 0.f, 1.f);
		const float Size = (0.12f + 0.1f * ((i * 7) % 5) / 4.f) * Power * Shrink;
		Place(Group[i], P, FRotator(Age * (300.f + i * 40.f), Age * (200.f + i * 25.f), 0.f), FVector(Size));
	}
	const float T = FMath::Clamp(Age / 0.6f, 0.f, 1.f);
	const float R = FMath::Lerp(30.f, 260.f * Power, FMath::Sqrt(T));
	Place(PartA, CasterFeet + FVector(0.f, 0.f, 4.f), FRotator::ZeroRotator, FVector(R / 50.f, R / 50.f, 0.05f));
	Glow(PartA, 2.5f * (1.f - T));
	const float CrackFade = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	Place(PartB, CasterFeet + FVector(0.f, 0.f, 1.f), FRotator::ZeroRotator, FVector(1.6f * Power, 1.6f * Power, 0.01f) * CrackFade);
}

// ---- Cloud: a churning cloud gathers over the target (storms, hexes) ----

void ASpellCinematic::SetupCloud()
{
	Duration = ImpactAt + 0.9f;
	const FLinearColor Grey = bBig ? FLinearColor(0.12f, 0.04f, 0.16f) : FLinearColor(0.16f, 0.17f, 0.2f);
	for (int32 i = 0; i < 10; ++i)
	{
		Group.Add(AddPart(EShape::Sphere, Grey * (0.8f + 0.1f * (i % 3)), 0.f, true));
		Offsets.Add(FVector(Rng.FRandRange(-130.f, 130.f), Rng.FRandRange(-130.f, 130.f), Rng.FRandRange(-25.f, 35.f)));
	}
	PartA = AddPart(EShape::Sphere, bBig ? FLinearColor(0.6f, 0.1f, 0.9f) : Color, 3.f); // inner flicker
	Light->SetLightColor(bBig ? FLinearColor(0.6f, 0.1f, 0.9f) : Color);
	Light->SetAttenuationRadius(900.f);
}

void ASpellCinematic::TickCloud()
{
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	const FVector C = Tg.Feet + FVector(0.f, 0.f, bBig ? 330.f : 520.f);
	const float In = FMath::Clamp(Age / 0.35f, 0.f, 1.f);
	const float Out = FMath::Clamp((Duration - Age) / 0.45f, 0.f, 1.f);
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const FVector Churn(FMath::Sin(Age * 1.7f + i) * 18.f, FMath::Cos(Age * 1.3f + i * 2.f) * 18.f, FMath::Sin(Age * 2.1f + i * 0.5f) * 10.f);
		const float S = (1.1f + 0.4f * ((i * 3) % 4) / 3.f) * In * Out * (bBig ? 0.9f : 1.f);
		Place(Group[i], C + Offsets[i] + Churn, FRotator::ZeroRotator, FVector(S, S, S * 0.6f));
	}
	const float Flick = FMath::FRand() > 0.85f ? 1.f : 0.15f;
	Place(PartA, C, FRotator::ZeroRotator, FVector(1.5f, 1.5f, 0.7f) * In * Out);
	Glow(PartA, 6.f * Flick * In * Out);
	Light->SetWorldLocation(C);
	Light->SetIntensity(30000.f * Flick * In * Out);
}

// ---- Campfire (Kindle): bursts out of the ground, flares, leaps and slams the enemy ----

void ASpellCinematic::SetupCampfire()
{
	Duration = ImpactAt + 1.7f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = CasterFeet + FightDir() * 230.f;
	P3 = Tg.Feet;
	for (int32 i = 0; i < 4; ++i) Group.Add(AddPart(EShape::Cylinder, FLinearColor(0.7f, 0.12f, 0.02f), 2.5f));   // ember-cracked logs 0-3
	for (int32 i = 0; i < 6; ++i) Group.Add(AddPart(EShape::Sphere, FLinearColor(1.f, 0.3f, 0.03f), 4.f));         // lava rocks 4-9
	for (int32 i = 0; i < 7; ++i) Group.Add(AddPart(EShape::Cone, i == 0 ? FLinearColor(1.f, 0.9f, 0.5f) : i % 2 ? FLinearColor(1.f, 0.55f, 0.08f) : FLinearColor(0.95f, 0.12f, 0.02f), i == 0 ? 16.f : 10.f)); // flames 10-16
	for (int32 i = 0; i < 6; ++i) Group.Add(AddPart(EShape::Sphere, FLinearColor(1.f, 0.75f, 0.25f), 22.f)); // embers 17-22
	Group.Add(AddPart(EShape::Cylinder, FLinearColor(1.f, 0.42f, 0.04f), 12.f));  // lava pool 23
	Group.Add(AddPart(EShape::Cylinder, FLinearColor(0.35f, 0.04f, 0.01f), 1.5f)); // cooling crust 24
	for (int32 i = 0; i < 6; ++i) Group.Add(AddPart(EShape::Sphere, FLinearColor(1.f, 0.65f, 0.15f), 14.f)); // bubbles 25-30
	Light->SetLightColor(FLinearColor(1.f, 0.45f, 0.1f));
	Light->SetAttenuationRadius(1200.f);
	Debris(P0, FLinearColor(1.f, 0.4f, 0.05f), Power);
}

void ASpellCinematic::TickCampfire()
{
	const float S = Power * 1.2f;
	const float Leap = 0.75f;
	FVector Base;
	float Tilt = 0.f;
	if (Age < 0.3f)
	{
		Base = P0 + FVector(0.f, 0.f, FMath::Lerp(-80.f, 0.f, Age / 0.3f));
	}
	else if (Age < Leap)
	{
		Base = P0;
	}
	else if (Age < ImpactAt)
	{
		const float T = (Age - Leap) / (ImpactAt - Leap);
		Base = FMath::Lerp(P0, P3, T) + FVector(0.f, 0.f, 380.f * S * FMath::Sin(T * PI));
		Tilt = T * 360.f;
	}
	else
	{
		Base = P3 - FVector(0.f, 0.f, FMath::Clamp((Age - ImpactAt - 0.4f) / 0.4f, 0.f, 1.f) * 80.f);
	}
	const FRotator Spin(0.f, Tilt, 0.f);
	const float Flare = (Age > 0.3f && Age < Leap) ? 1.f + 0.6f * FMath::Sin((Age - 0.3f) / (Leap - 0.3f) * PI) : 1.f;
	for (int32 i = 0; i < 4; ++i)
	{
		const float Yaw = i * 45.f + Tilt;
		const FVector Axis = FRotator(55.f, Yaw, 0.f).Vector();
		Place(Group[i], Base + FVector(0.f, 0.f, 25.f * S), FromZ(Axis), FVector(0.13f, 0.13f, 0.9f) * S);
	}
	for (int32 i = 0; i < 6; ++i)
	{
		const float A = 2.f * PI * i / 6.f + FMath::DegreesToRadians(Tilt);
		Place(Group[4 + i], Base + FVector(FMath::Cos(A), FMath::Sin(A), 0.05f) * 55.f * S, FRotator::ZeroRotator, FVector(0.28f, 0.28f, 0.2f) * S);
	}
	for (int32 i = 0; i < 7; ++i)
	{
		const float A = 2.f * PI * i / 7.f;
		const float R = (i == 0) ? 0.f : 18.f * S;
		const float H = (i == 0 ? 1.6f : 1.0f) * Flare * S * (0.8f + 0.3f * FMath::Sin(Age * 21.f + i * 1.9f));
		Place(Group[10 + i], Base + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 30.f * S + H * 45.f), FRotator(FMath::Sin(Age * 11.f + i) * 8.f, 0.f, 0.f), FVector(0.35f * S, 0.35f * S, H));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		const float Z = FMath::Fmod(Age * 220.f + i * 45.f, 260.f);
		const float A = Age * 2.f + i;
		Place(Group[17 + i], Base + FVector(FMath::Cos(A) * 30.f, FMath::Sin(A) * 30.f, 60.f + Z) * FVector(S, S, 1.f), FRotator::ZeroRotator, FVector(0.05f * S));
	}
	// Lava pool spreading where it lands, bubbling, then cooling.
	{
		const float Spread = Age < ImpactAt ? 0.f : FMath::Clamp((Age - ImpactAt) / 0.35f, 0.f, 1.f);
		const float Cool = FMath::Clamp((Duration - Age) / 0.6f, 0.f, 1.f);
		const float Rad = 170.f * S * FMath::InterpEaseOut(0.f, 1.f, Spread, 2.f);
		Show(Group[23], Spread > 0.f);
		Show(Group[24], Spread > 0.f);
		Place(Group[24], P3 + FVector(0.f, 0.f, 2.f), FRotator::ZeroRotator, FVector(Rad * 2.3f / 100.f, Rad * 2.3f / 100.f, 0.03f));
		Place(Group[23], P3 + FVector(0.f, 0.f, 4.f), FRotator(0.f, Age * 20.f, 0.f), FVector(Rad * 2.f / 100.f * Cool, Rad * 2.f / 100.f * Cool, 0.03f));
		Glow(Group[23], (10.f + 4.f * FMath::Sin(Age * 9.f)) * Cool);
		for (int32 i = 0; i < 6; ++i)
		{
			const float P = FMath::Fmod(Age * 1.6f + i / 6.f, 1.f);
			const float A = i * 1.9f;
			const float Rr = Rad * 0.6f * ((i % 3) + 1) / 3.f;
			Show(Group[25 + i], Spread > 0.5f && Cool > 0.f);
			Place(Group[25 + i], P3 + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, 6.f + 10.f * FMath::Sin(P * PI)), FRotator::ZeroRotator, FVector(0.14f * S * FMath::Sin(P * PI) * Cool + 0.001f));
		}
	}
	Light->SetWorldLocation(Base + FVector(0.f, 0.f, 120.f));
	Light->SetIntensity(60000.f * Flare * S);
	if (Age >= Leap && Age < ImpactAt && Age >= NextTrail)
	{
		NextTrail = Age + 0.05f;
		Spark(Base + FVector(0.f, 0.f, 40.f), FLinearColor(1.f, 0.45f, 0.08f), false, 0.9f * S);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(P3 + FVector(0.f, 0.f, 60.f), FLinearColor(1.f, 0.4f, 0.05f), true, 2.4f * S);
		Spark(Targets.Num() ? Targets[0].Chest : P3, FLinearColor(1.f, 0.7f, 0.25f), true, 1.4f * S);
		Debris(P3, FLinearColor(1.f, 0.4f, 0.05f), Power);
		Shake(16.f);
	}
}

// ---- Fire imp (Ember Bolt): crawls out of the ground, loops, dives into the enemy ----

void ASpellCinematic::SetupImp()
{
	Duration = ImpactAt + 0.3f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = CasterFeet + FightDir() * 200.f;
	P3 = Tg.Chest;
	PartA = AddPart(EShape::Sphere, FLinearColor(1.f, 0.4f, 0.05f), 7.f);     // body
	AddPart(EShape::Sphere, FLinearColor(1.f, 0.55f, 0.1f), 7.f);             // +1 head
	AddPart(EShape::Cone, FLinearColor(0.1f, 0.03f, 0.02f), 0.f, true);       // +2 horn
	AddPart(EShape::Cone, FLinearColor(0.1f, 0.03f, 0.02f), 0.f, true);       // +3 horn
	AddPart(EShape::Sphere, FLinearColor(1.f, 1.f, 0.5f), 50.f);              // +4 eye
	AddPart(EShape::Sphere, FLinearColor(1.f, 1.f, 0.5f), 50.f);              // +5 eye
	AddPart(EShape::Cube, FLinearColor(0.35f, 0.05f, 0.02f), 0.f, true);      // +6 wing
	AddPart(EShape::Cube, FLinearColor(0.35f, 0.05f, 0.02f), 0.f, true);      // +7 wing
	AddPart(EShape::Cone, FLinearColor(1.f, 0.3f, 0.03f), 6.f);               // +8 tail flame
	Light->SetLightColor(FLinearColor(1.f, 0.45f, 0.1f));
	Light->SetAttenuationRadius(700.f);
	Debris(P0, FLinearColor(1.f, 0.4f, 0.05f), 0.7f * Power);
}

void ASpellCinematic::TickImp()
{
	const float S = 0.9f * Power;
	const float Loop = 0.35f, Dive = 0.8f;
	FVector Pos, Fwd;
	if (Age < Loop)
	{
		Pos = P0 + FVector(0.f, 0.f, FMath::Lerp(-40.f, 160.f, Age / Loop));
		Fwd = FightDir();
	}
	else if (Age < Dive)
	{
		const float A = (Age - Loop) / (Dive - Loop) * 2.f * PI;
		const FVector Side = FVector::CrossProduct(Up(), FightDir());
		Pos = P0 + FVector(0.f, 0.f, 160.f + 60.f * FMath::Sin(A)) + Side * 90.f * FMath::Sin(A) - FightDir() * 60.f * (1.f - FMath::Cos(A));
		Fwd = (Side * FMath::Cos(A) + FightDir() * FMath::Sin(A) + FVector(0.f, 0.f, 0.3f * FMath::Cos(A))).GetSafeNormal();
	}
	else
	{
		const float T = FMath::Clamp((Age - Dive) / (ImpactAt - Dive), 0.f, 1.f);
		const FVector Start = P0 + FVector(0.f, 0.f, 160.f);
		Pos = FMath::Lerp(Start, P3, T * T) + FVector(0.f, 0.f, 120.f * FMath::Sin(T * PI));
		Fwd = (P3 - Start).GetSafeNormal();
	}
	FVector T, Side, U;
	Frame(Fwd, T, Side, U);
	const bool bAlive = !bImpacted;
	for (int32 i = 0; i <= 8; ++i) Show(PartA + i, bAlive);
	Place(PartA, Pos, FRotationMatrix::MakeFromXZ(T, U).Rotator(), FVector(0.45f, 0.35f, 0.4f) * S);
	const FVector Head = Pos + (T * 30.f + U * 18.f) * S;
	Place(PartA + 1, Head, FRotator::ZeroRotator, FVector(0.3f) * S);
	Place(PartA + 2, Head + (U * 14.f + Side * 9.f) * S, FromZ(U - T * 0.4f), FVector(0.06f, 0.06f, 0.22f) * S);
	Place(PartA + 3, Head + (U * 14.f - Side * 9.f) * S, FromZ(U - T * 0.4f), FVector(0.06f, 0.06f, 0.22f) * S);
	Place(PartA + 4, Head + (T * 12.f + U * 3.f + Side * 7.f) * S, FRotator::ZeroRotator, FVector(0.05f) * S);
	Place(PartA + 5, Head + (T * 12.f + U * 3.f - Side * 7.f) * S, FRotator::ZeroRotator, FVector(0.05f) * S);
	const float Flap = FMath::Sin(Age * 30.f) * 0.8f;
	const FVector YL = Side * FMath::Cos(Flap) + U * FMath::Sin(Flap);
	const FVector YR = -Side * FMath::Cos(Flap) + U * FMath::Sin(Flap);
	Place(PartA + 6, Pos + YL * 35.f * S, FRotationMatrix::MakeFromXY(T, YL).Rotator(), FVector(0.35f, 0.6f, 0.03f) * S);
	Place(PartA + 7, Pos + YR * 35.f * S, FRotationMatrix::MakeFromXY(T, YR).Rotator(), FVector(0.35f, 0.6f, 0.03f) * S);
	Place(PartA + 8, Pos - T * 40.f * S, FromZ(-T), FVector(0.2f, 0.2f, 0.6f) * S);
	Light->SetWorldLocation(Pos);
	Light->SetIntensity(bAlive ? 25000.f * S : 0.f);
	if (bAlive && Age >= NextTrail)
	{
		NextTrail = Age + 0.06f;
		Spark(Pos - T * 40.f * S, FLinearColor(1.f, 0.45f, 0.08f), false, 0.5f * S);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(P3, FLinearColor(1.f, 0.4f, 0.05f), true, 1.6f * S);
		Shake(9.f);
	}
}

// ---- Totem (buffs): a carved pillar rises beside the caster and pours power in ----

void ASpellCinematic::SetupTotem()
{
	Duration = ImpactAt + 0.8f;
	const FVector Side = FVector::CrossProduct(Up(), FightDir());
	P0 = CasterFeet + Side * 150.f - FightDir() * 30.f;
	PartA = AddPart(EShape::Cube, FLinearColor(0.3f, 0.27f, 0.24f), 0.f, true); // pillar
	for (int32 i = 0; i < 3; ++i) Group.Add(AddPart(EShape::Cube, Color, 6.f));     // glowing bands
	PartB = AddPart(EShape::Sphere, Color, 12.f);                                    // orb on top
	PartC = AddPart(EShape::Cylinder, FMath::Lerp(Color, FLinearColor::White, 0.4f), 14.f); // beam to caster
	Show(PartC, false);
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(700.f);
	Debris(P0, Color, 0.7f * Power);
}

void ASpellCinematic::TickTotem()
{
	const float S = Power;
	const float Rise = FMath::Clamp(Age / 0.35f, 0.f, 1.f);
	const float Sink = FMath::Clamp((Age - ImpactAt - 0.25f) / 0.45f, 0.f, 1.f);
	const float H = 220.f * S;
	const FVector Base = P0 + FVector(0.f, 0.f, -H + H * Rise - H * Sink);
	Place(PartA, Base + FVector(0.f, 0.f, H * 0.5f), FRotator(0.f, Age * 40.f, 0.f), FVector(0.4f, 0.4f, H / 100.f) * FVector(S, S, 1.f));
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		Place(Group[i], Base + FVector(0.f, 0.f, H * (0.25f + 0.25f * i)), FRotator(0.f, Age * 40.f, 0.f), FVector(0.43f * S, 0.43f * S, 0.05f));
		Glow(Group[i], 6.f * (0.6f + 0.4f * FMath::Sin(Age * 8.f + i)));
	}
	const FVector Orb = Base + FVector(0.f, 0.f, H + 30.f * S);
	Place(PartB, Orb, FRotator::ZeroRotator, FVector(0.4f * S * (1.f + 0.1f * FMath::Sin(Age * 12.f))));
	const bool bPour = Age > 0.45f && Age < ImpactAt + 0.15f;
	Show(PartC, bPour);
	if (bPour)
	{
		Beam(PartC, Orb, From, (10.f + 5.f * FMath::Sin(Age * 40.f)) * S);
	}
	Light->SetWorldLocation(Orb);
	Light->SetIntensity(30000.f * Rise * (1.f - Sink));
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(From, Color, true, 1.1f * S);
		Shake(4.f);
	}
}

// ---- Walls (shields): slabs of stone or ash burst up around the caster ----

// Shields. Stone: a curved brick wall builds itself course by course between
// you and the enemy, glowing runes along the top, then crumbles. Fire (and the
// other elements, in their colors): a ring of flames erupts all around you.
namespace
{
bool IsStoneColor(const FLinearColor& C) { return FMath::Abs(C.R - 0.75f) < 0.1f && FMath::Abs(C.G - 0.65f) < 0.1f && FMath::Abs(C.B - 0.5f) < 0.1f; }
constexpr int32 WallSections = 5, WallRows = 6, WallCols = 3, FlameCols = 24;
}

void ASpellCinematic::SetupWalls()
{
	const bool bStone = IsStoneColor(Color);
	Light->SetLightColor(bStone ? FMath::Lerp(Color, FLinearColor(1.f, 0.8f, 0.45f), 0.5f) : Color);
	Light->SetAttenuationRadius(1100.f);
	if (bStone)
	{
		Duration = ImpactAt + 1.5f;
		const FLinearColor Shades[3] = { FLinearColor(0.42f, 0.36f, 0.3f), FLinearColor(0.5f, 0.44f, 0.36f), FLinearColor(0.34f, 0.29f, 0.25f) };
		for (int32 Sec = 0; Sec < WallSections; ++Sec)
		{
			for (int32 Row = 0; Row < WallRows; ++Row)
			{
				for (int32 Col = 0; Col < WallCols; ++Col)
				{
					Group.Add(AddPart(EShape::Cube, Shades[(Sec + Row * 2 + Col) % 3], 0.f, true));
					Offsets.Add(FVector(-70.f + Sec * 35.f, Row, Col));
				}
			}
		}
		for (int32 Sec = 0; Sec < WallSections; ++Sec)
		{
			Group.Add(AddPart(EShape::Cube, Color * 1.2f, 9.f)); // rune band along the top
			Group.Add(AddPart(EShape::Cube, Color, 5.f));        // glowing seam at the base
			const FVector D = FightDir().RotateAngleAxis(-70.f + Sec * 35.f, Up());
			Debris(CasterFeet + D * 170.f, Color, 0.4f * Power);
		}
	}
	else
	{
		Duration = ImpactAt + 1.6f;
		const FLinearColor Deep = Color.R > 0.9f && Color.G < 0.5f ? FLinearColor(0.9f, 0.08f, 0.02f) : Color * 0.8f;
		const FLinearColor Core = FMath::Lerp(Color, FLinearColor(1.f, 0.95f, 0.7f), 0.6f);
		for (int32 i = 0; i < FlameCols; ++i)
		{
			Group.Add(AddPart(EShape::Cone, i % 2 ? Deep : Color, 9.f)); // outer flame
			Group.Add(AddPart(EShape::Cone, Core, 16.f));               // hot core
		}
		for (int32 i = 0; i < 24; ++i) Group.Add(AddPart(EShape::Cube, Color, 8.f));   // burning ring on the ground
		for (int32 i = 0; i < 18; ++i) Group.Add(AddPart(EShape::Sphere, Core, 22.f)); // embers
		Spark(CasterFeet + FVector(0.f, 0.f, 60.f), Color, true, 1.4f * Power);
	}
}

void ASpellCinematic::TickWalls()
{
	const float S = Power;
	if (IsStoneColor(Color))
	{
		const float Fall = FMath::Clamp((Age - (Duration - 0.6f)) / 0.6f, 0.f, 1.f);
		const float BW = 44.f * S, BH = 24.f * S, BD = 28.f * S;
		const int32 NB = Offsets.Num();
		for (int32 i = 0; i < NB; ++i)
		{
			const float Ang = Offsets[i].X;
			const int32 Row = (int32)Offsets[i].Y, Col = (int32)Offsets[i].Z;
			const FVector D = FightDir().RotateAngleAxis(Ang, Up());
			const FVector T(-D.Y, D.X, 0.f);
			const float Rise = FMath::Clamp((Age - Row * 0.07f - (Ang + 70.f) / 140.f * 0.12f) / 0.14f, 0.f, 1.f);
			Show(Group[i], Rise > 0.f && Fall < 1.f);
			const float X = (Col - 1 + (Row % 2 ? 0.5f : 0.f)) * (BW + 2.f);
			FVector P = CasterFeet + D * 170.f * S + T * X + FVector(0.f, 0.f, BH * 0.5f + Row * (BH + 1.5f) - (1.f - Rise) * 50.f);
			P += D * Fall * 140.f * (Row + 1) / WallRows - FVector(0.f, 0.f, 380.f * Fall * Fall);
			const FRotator Rot = FRotationMatrix::MakeFromXZ(D, Up()).Rotator() + FRotator(-Fall * 70.f * (Row + 1) / WallRows, Fall * 40.f * (Col - 1), 0.f);
			Place(Group[i], P, Rot, FVector(BD, BW, BH) / 100.f * (1.f - 0.4f * Fall));
		}
		const float Top = FMath::Clamp((Age - WallRows * 0.07f - 0.1f) / 0.2f, 0.f, 1.f) * (1.f - Fall);
		for (int32 Sec = 0; Sec < WallSections; ++Sec)
		{
			const FVector D = FightDir().RotateAngleAxis(-70.f + Sec * 35.f, Up());
			const FRotator Rot = FRotationMatrix::MakeFromXZ(D, Up()).Rotator();
			const FVector Base = CasterFeet + D * 170.f * S;
			Show(Group[NB + Sec * 2], Top > 0.f);
			Show(Group[NB + Sec * 2 + 1], Age > 0.05f && Fall < 1.f);
			Place(Group[NB + Sec * 2], Base + D * 2.f + FVector(0.f, 0.f, WallRows * (BH + 1.5f) + 3.f), Rot, FVector(BD / 100.f * 1.05f, (3.f * BW) / 100.f * Top, 0.04f));
			Place(Group[NB + Sec * 2 + 1], Base + FVector(0.f, 0.f, 3.f), Rot, FVector(BD / 100.f * 1.4f, 3.4f * BW / 100.f, 0.03f));
			Glow(Group[NB + Sec * 2], (8.f + 3.f * FMath::Sin(Age * 6.f + Sec)) * (1.f - Fall));
		}
		Light->SetWorldLocation(CasterFeet + FightDir() * 120.f + FVector(0.f, 0.f, 200.f));
		Light->SetIntensity(30000.f * Top + 10000.f);
		if (!bImpacted && Age >= ImpactAt)
		{
			bImpacted = true;
			Shake(9.f);
		}
		if (Fall > 0.f && Fall < 0.1f && Age >= NextTrail)
		{
			NextTrail = Duration;
			Debris(CasterFeet + FightDir() * 170.f, Color, 0.6f * Power);
		}
		return;
	}
	// Ring of flames, erupting in a sweep around the caster, then sinking away.
	const float Sink = FMath::Clamp((Duration - Age) / 0.45f, 0.f, 1.f);
	const float R = 135.f * S;
	for (int32 i = 0; i < FlameCols; ++i)
	{
		const float A = 2.f * PI * i / FlameCols + Age * 0.6f;
		const float Up01 = FMath::Clamp((Age - float(i) / FlameCols * 0.35f) / 0.18f, 0.f, 1.f);
		const float Flick = 0.75f + 0.25f * FMath::Sin(Age * 19.f + i * 2.7f) + 0.1f * FMath::Sin(Age * 41.f + i);
		const float H = 2.3f * S * Up01 * Sink * Flick * (i % 3 == 0 ? 1.25f : 1.f);
		const FVector P = CasterFeet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.f);
		const FRotator Lean(FMath::Sin(Age * 7.f + i) * 7.f, FMath::RadiansToDegrees(A), 0.f);
		Show(Group[i * 2], H > 0.02f);
		Show(Group[i * 2 + 1], H > 0.02f);
		Place(Group[i * 2], P + FVector(0.f, 0.f, H * 50.f), Lean, FVector(0.42f * S, 0.42f * S, FMath::Max(H, 0.01f)));
		Place(Group[i * 2 + 1], P + FVector(0.f, 0.f, H * 32.f), Lean, FVector(0.2f * S, 0.2f * S, FMath::Max(H * 0.62f, 0.01f)));
	}
	const int32 RingStart = FlameCols * 2;
	for (int32 i = 0; i < 24; ++i)
	{
		const float A = 2.f * PI * i / 24;
		const float On = FMath::Clamp(Age / 0.3f, 0.f, 1.f) * Sink;
		Place(Group[RingStart + i], CasterFeet + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 3.f), FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f),
			FVector(2.f * PI * R / 24 / 100.f * 0.9f * On, 0.12f, 0.03f));
	}
	for (int32 i = 0; i < 18; ++i)
	{
		const float P = FMath::Fmod(Age * 0.9f + i / 18.f, 1.f);
		const float A = 2.f * PI * i / 18 + Age;
		Place(Group[RingStart + 24 + i], CasterFeet + FVector(FMath::Cos(A) * R * (1.f + 0.2f * P), FMath::Sin(A) * R * (1.f + 0.2f * P), 40.f + P * 320.f * S),
			FRotator::ZeroRotator, FVector(0.05f * (1.f - P) * Sink + 0.005f));
	}
	Light->SetWorldLocation(CasterFeet + FVector(0.f, 0.f, 150.f));
	Light->SetIntensity((45000.f + 12000.f * FMath::Sin(Age * 23.f)) * Sink * FMath::Clamp(Age / 0.3f, 0.f, 1.f));
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Shake(7.f);
	}
}

// ---- Sprout (heals): a little tree bursts up and blooms ----

void ASpellCinematic::SetupSprout()
{
	Duration = ImpactAt + 1.f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ CasterFeet, From };
	P0 = Tg.Feet + FightDir() * 110.f;
	PartA = AddPart(EShape::Cylinder, FLinearColor(0.25f, 0.15f, 0.07f), 0.f, true); // trunk
	for (int32 i = 0; i < 7; ++i) Group.Add(AddPart(EShape::Sphere, FLinearColor(0.12f, 0.45f, 0.12f) * (0.8f + 0.1f * (i % 3)), 0.f, true));
	for (int32 i = 0; i < 6; ++i) Group.Add(AddPart(EShape::Sphere, i % 2 ? FLinearColor(1.f, 0.5f, 0.8f) : FLinearColor(1.f, 0.9f, 0.4f), 16.f));
	Debris(P0, FLinearColor(0.3f, 0.8f, 0.3f), 0.6f * Power);
}

void ASpellCinematic::TickSprout()
{
	const float S = Power;
	const float Grow = FMath::Clamp(Age / 0.6f, 0.f, 1.f);
	const float Leave = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	const float H = 200.f * S * FMath::SmoothStep(0.f, 1.f, Grow) * Leave;
	Place(PartA, P0 + FVector(0.f, 0.f, H * 0.5f), FRotator(FMath::Sin(Age * 2.f) * 3.f, 0.f, 0.f), FVector(0.18f * S, 0.18f * S, FMath::Max(0.01f, H / 100.f)));
	const float Pop = FMath::Clamp((Age - 0.45f) / 0.3f, 0.f, 1.f) * Leave;
	for (int32 i = 0; i < 7; ++i)
	{
		const float A = 2.f * PI * i / 7.f;
		const FVector Off = (i == 0) ? FVector(0.f, 0.f, 50.f) : FVector(FMath::Cos(A) * 55.f, FMath::Sin(A) * 55.f, 15.f + (i % 2) * 25.f);
		const float B = 1.f + 0.15f * FMath::Sin(Pop * PI);
		Place(Group[i], P0 + FVector(0.f, 0.f, H) + Off * S, FRotator::ZeroRotator, FVector(0.75f * S * Pop * B));
	}
	for (int32 i = 0; i < 6; ++i)
	{
		const float A = 2.f * PI * i / 6.f + 0.4f;
		const FVector Off(FMath::Cos(A) * 70.f, FMath::Sin(A) * 70.f, 40.f + (i % 3) * 15.f);
		Place(Group[7 + i], P0 + FVector(0.f, 0.f, H) + Off * S, FRotator::ZeroRotator, FVector(0.1f * S * FMath::Clamp((Age - 0.7f) / 0.2f, 0.f, 1.f) * Leave));
	}
}

// ---- Lotus (Meditate): petals open under the caster and lift a glow into them ----

void ASpellCinematic::SetupLotus()
{
	Duration = 1.4f;
	for (int32 i = 0; i < 8; ++i) Group.Add(AddPart(EShape::Sphere, i % 2 ? FLinearColor(0.6f, 0.75f, 1.f) : FLinearColor(0.9f, 0.6f, 1.f), 5.f));
	PartA = AddPart(EShape::Sphere, FLinearColor(0.7f, 0.85f, 1.f), 18.f);
}

void ASpellCinematic::TickLotus()
{
	const float Open = FMath::Clamp(Age / 0.5f, 0.f, 1.f);
	const float Fade = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	for (int32 i = 0; i < 8; ++i)
	{
		const float A = 2.f * PI * i / 8.f + Age * 0.6f;
		const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
		const float Pitch = FMath::Lerp(80.f, 15.f, Open);
		const FVector Dir = (Out * FMath::Cos(FMath::DegreesToRadians(Pitch)) + Up() * FMath::Sin(FMath::DegreesToRadians(Pitch))).GetSafeNormal();
		Place(Group[i], CasterFeet + Dir * 45.f + FVector(0.f, 0.f, 6.f), FRotationMatrix::MakeFromX(Dir).Rotator(), FVector(0.9f, 0.35f, 0.06f) * Fade);
		Glow(Group[i], 5.f * Fade);
	}
	const float Lift = FMath::Clamp((Age - 0.4f) / 0.5f, 0.f, 1.f);
	Place(PartA, FMath::Lerp(CasterFeet + FVector(0.f, 0.f, 20.f), From, Lift), FRotator::ZeroRotator, FVector(0.25f * Fade));
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(From, FLinearColor(0.6f, 0.75f, 1.f), false, 1.f);
	}
}

// ---- Sun (globals): a blazing sun rises over the circle before the wave rolls out ----

void ASpellCinematic::SetupSun()
{
	Duration = ImpactAt + 0.8f;
	PartA = AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor(1.f, 0.9f, 0.5f), 0.5f), 10.f);
	PartB = AddPart(EShape::Sphere, Color, 1.5f);
	for (int32 i = 0; i < 12; ++i) Group.Add(AddPart(EShape::Cone, Color, 6.f)); // rays
	Light->SetLightColor(Color);
	Light->SetAttenuationRadius(3500.f);
}

void ASpellCinematic::TickSun()
{
	const FVector C = (CasterFeet + Center()) * 0.5f;
	const float Rise = FMath::Clamp(Age / 0.7f, 0.f, 1.f);
	const float Fade = FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f);
	const FVector Pos = C + FVector(0.f, 0.f, FMath::Lerp(-100.f, 650.f, FMath::SmoothStep(0.f, 1.f, Rise)));
	const float S = Power * Fade * (1.f + (Age > ImpactAt - 0.15f && Age < ImpactAt + 0.1f ? 0.3f : 0.f));
	Place(PartA, Pos, FRotator::ZeroRotator, FVector(1.6f * S));
	Place(PartB, Pos, FRotator::ZeroRotator, FVector(2.6f * S * (1.f + 0.05f * FMath::Sin(Age * 10.f))));
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float A = 2.f * PI * i / Group.Num() + Age * 0.8f;
		const FVector Dir(FMath::Cos(A), 0.f, FMath::Sin(A));
		const FVector D = FRotationMatrix(FRotationMatrix::MakeFromX(FightDir()).Rotator()).TransformVector(FVector(0.f, Dir.X, Dir.Z));
		Place(Group[i], Pos + D * 150.f * S, FromZ(D), FVector(0.25f, 0.25f, 1.2f + 0.3f * FMath::Sin(Age * 9.f + i)) * S);
	}
	Light->SetWorldLocation(Pos);
	Light->SetIntensity(150000.f * Rise * Fade);
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Spark(Pos, Color, true, 2.f * Power);
		Shake(8.f);
	}
}

// ---- Fire trail (Wildfire): flames race along the ground from the caster to each enemy ----

void ASpellCinematic::SetupFireTrail()
{
	Duration = ImpactAt + 0.7f;
	constexpr int32 Steps = 12;
	for (const SpellFx::FTarget& Tg : Targets)
	{
		const FVector A = CasterFeet + FightDir() * 120.f;
		for (int32 i = 0; i < Steps; ++i)
		{
			const float F = float(i + 1) / Steps;
			const FVector Side = FVector::CrossProduct(Up(), (Tg.Feet - A).GetSafeNormal2D());
			Offsets.Add(FMath::Lerp(A, Tg.Feet, F) + Side * FMath::Sin(F * 9.f) * 35.f);
			Group.Add(AddPart(EShape::Cone, i % 2 ? FLinearColor(1.f, 0.55f, 0.08f) : FLinearColor(1.f, 0.25f, 0.03f), 8.f));
		}
	}
	Light->SetLightColor(FLinearColor(1.f, 0.45f, 0.1f));
	Light->SetAttenuationRadius(1500.f);
}

void ASpellCinematic::TickFireTrail()
{
	constexpr int32 Steps = 12;
	const float Run = ImpactAt - 0.2f;
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float F = float(i % Steps + 1) / Steps;
		const float Lit = 0.15f + F * Run;
		const float Since = Age - Lit;
		const float H = Since < 0.f ? 0.f : FMath::Clamp(Since / 0.12f, 0.f, 1.f) * FMath::Clamp(1.f - (Since - 0.5f) / 0.4f, 0.f, 1.f);
		const float Flick = 0.8f + 0.3f * FMath::Sin(Age * 25.f + i * 2.1f);
		Place(Group[i], Offsets[i] + FVector(0.f, 0.f, H * 45.f * Power), FRotator::ZeroRotator, FVector(0.4f, 0.4f, FMath::Max(0.01f, H * 1.2f * Flick)) * Power);
		if (Since >= 0.f && Since < DeltaTime + 0.001f && i % 3 == 0)
		{
			Spark(Offsets[i], FLinearColor(1.f, 0.45f, 0.08f), false, 0.7f);
		}
	}
	Light->SetWorldLocation((CasterFeet + Center()) * 0.5f + FVector(0.f, 0.f, 150.f));
	Light->SetIntensity(60000.f * FMath::Clamp(Age / 0.3f, 0.f, 1.f) * FMath::Clamp((Duration - Age) / 0.4f, 0.f, 1.f));
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		Shake(10.f);
	}
}


// ---- Fire Demon (Relic Legendary): a winged demon bursts out of the circle,
// ---- hovers over the enemies, then slams down in a firestorm ----

namespace
{
// The demon's mesh: the expected path first, then any skeletal mesh under /Game
// with "Demon" in its name (wherever the FBX ends up imported), and the idle
// animation next to it. Looked up once.
struct FDemonAssets
{
	USkeletalMesh* Mesh = nullptr;
	UAnimSequence* Idle = nullptr;
};
const FDemonAssets& FindDemon()
{
	static TWeakObjectPtr<USkeletalMesh> CachedMesh;
	static TWeakObjectPtr<UAnimSequence> CachedIdle;
	static bool bSearched = false;
	static FDemonAssets Out;
	if (bSearched)
	{
		Out.Mesh = CachedMesh.Get();
		Out.Idle = CachedIdle.Get();
		return Out;
	}
	bSearched = true;
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DemonMeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	UAnimSequence* Idle = LoadObject<UAnimSequence>(nullptr, SpellFx::DemonIdlePath, nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh)
	{
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Found;
		Registry.GetAssetsByClass(USkeletalMesh::StaticClass()->GetClassPathName(), Found, true);
		for (const FAssetData& A : Found)
		{
			const FString Name = A.AssetName.ToString();
			const FString Package = A.PackageName.ToString();
			if (Name.Contains(TEXT("Demon")) && Package.StartsWith(TEXT("/Game/")) && !Package.StartsWith(TEXT("/Game/Paragon")))
			{
				Mesh = Cast<USkeletalMesh>(A.GetAsset());
				if (Mesh)
				{
					UE_LOG(LogSnowman, Log, TEXT("Fire Demon mesh found at %s (expected %s)"), *A.GetObjectPathString(), SpellFx::DemonMeshPath);
					if (!Idle)
					{
						TArray<FAssetData> Anims;
						Registry.GetAssetsByPath(A.PackagePath, Anims, true);
						for (const FAssetData& B : Anims)
						{
							if (B.AssetClassPath == UAnimSequence::StaticClass()->GetClassPathName() && B.AssetName.ToString().Contains(TEXT("Idle")))
							{
								Idle = Cast<UAnimSequence>(B.GetAsset());
								break;
							}
						}
					}
					break;
				}
			}
		}
	}
	CachedMesh = Mesh;
	CachedIdle = Idle;
	Out.Mesh = Mesh;
	Out.Idle = Idle;
	return Out;
}
}

void ASpellCinematic::SetupDemon()
{
	const FDemonAssets& Demon = FindDemon();
	USkeletalMesh* Mesh = Demon.Mesh;
	if (!Mesh)
	{
		// Asset not imported on this machine: the dragon stands in.
		Kind = SpellFx::ESpell::Dragon;
		ImpactAt = FMath::Min(ImpactAt, 1.6f);
		SetupDragon();
		return;
	}
	Duration = ImpactAt + 1.3f;
	Creature = NewObject<USkeletalMeshComponent>(this, TEXT("Demon"));
	Creature->SetupAttachment(Root);
	Creature->SetSkeletalMesh(Mesh);
	Creature->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Creature->SetCastShadow(true);
	Creature->RegisterComponent();
	if (UAnimSequence* Idle = Demon.Idle)
	{
		Creature->PlayAnimation(Idle, true);
	}
	P0 = CasterFeet + FightDir() * 320.f;                 // where it bursts out of the circle
	P3 = Center() + FVector(0.f, 0.f, 260.f) - FightDir() * 120.f; // hover spot over the enemies
	Light->SetLightColor(FLinearColor(1.f, 0.35f, 0.06f));
	Light->SetAttenuationRadius(1600.f);
	Debris(P0, FLinearColor(1.f, 0.35f, 0.05f), 1.4f * Power);
	Spark(P0, FLinearColor(1.f, 0.4f, 0.05f), true, 2.2f);
	Shake(8.f);
}

void ASpellCinematic::TickDemon()
{
	if (!Creature)
	{
		return;
	}
	const float Rise = 0.8f;                 // climbs out of the ground
	const float Fly = ImpactAt - 0.45f;      // reaches the hover spot
	const float Slam = ImpactAt;             // hits the ground
	const FVector Ground = Center() - FightDir() * 60.f;
	FVector Pos;
	float Pitch = 0.f;
	if (Age < Rise)
	{
		const float T = FMath::SmoothStep(0.f, 1.f, Age / Rise);
		Pos = P0 + FVector(0.f, 0.f, FMath::Lerp(-420.f, 120.f, T));
	}
	else if (Age < Fly)
	{
		const float T = FMath::SmoothStep(0.f, 1.f, (Age - Rise) / FMath::Max(0.1f, Fly - Rise));
		const FVector A = P0 + FVector(0.f, 0.f, 120.f);
		Pos = FMath::Lerp(A, P3, T) + FVector(0.f, 0.f, 180.f * FMath::Sin(T * PI) + 25.f * FMath::Sin(Age * 5.f));
		Pitch = -10.f * FMath::Sin(T * PI);
	}
	else if (Age < Slam)
	{
		const float T = (Age - Fly) / (Slam - Fly);
		Pos = FMath::Lerp(P3, Ground, T * T);
		Pitch = -25.f * T;
	}
	else
	{
		const float T = FMath::Clamp((Age - Slam) / (Duration - Slam), 0.f, 1.f);
		Pos = FMath::Lerp(Ground, Ground + FVector(0.f, 0.f, 700.f) - FightDir() * 300.f, FMath::SmoothStep(0.f, 1.f, FMath::Max(0.f, T - 0.25f) / 0.75f));
	}
	const float Grow = FMath::Clamp(Age / 0.3f, 0.f, 1.f) * FMath::Clamp((Duration - Age) / 0.35f, 0.f, 1.f);
	const float Yaw = FightDir().Rotation().Yaw + SpellFx::DemonYawOffset;
	Creature->SetWorldLocationAndRotation(Pos, FRotator(Pitch, Yaw, 0.f));
	Creature->SetWorldScale3D(FVector(SpellFx::DemonScale * Power * FMath::Max(0.01f, Grow)));
	Light->SetWorldLocation(Pos + FVector(0.f, 0.f, 150.f));
	Light->SetIntensity(90000.f * Grow * (bImpacted && Age < Slam + 0.3f ? 3.f : 1.f));
	// Embers and flames pour off it while it flies.
	if (Grow > 0.2f && Age >= NextTrail)
	{
		NextTrail = Age + 0.07f;
		const FVector Off(Rng.FRandRange(-90.f, 90.f), Rng.FRandRange(-90.f, 90.f), Rng.FRandRange(40.f, 260.f));
		Spark(Pos + Off, FLinearColor(1.f, Rng.FRandRange(0.25f, 0.5f), 0.04f), false, 0.7f);
	}
	if (!bImpacted && Age >= Slam)
	{
		bImpacted = true;
		Spark(Ground, FLinearColor(1.f, 0.35f, 0.05f), true, 3.f);
		Debris(Ground, FLinearColor(1.f, 0.3f, 0.04f), 2.f * Power);
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(1.f, 0.4f, 0.05f), true, 1.8f);
		}
		Shake(18.f);
	}
}

// ---- The animated dragon mesh: same flight path as the built one, with a
// ---- roar while it hovers and breathes fire over the enemies ----

void ASpellCinematic::TickMeshDragon()
{
	FVector Fwd;
	const FVector H = DragonHead(Age, Fwd);
	const float Grow = FMath::Clamp(Age / 0.25f, 0.f, 1.f) * FMath::Clamp((Duration - Age) / 0.25f, 0.f, 1.f);
	const bool bBreathing = Age > DragonArrive + 0.05f && Age < DragonLeave - 0.1f && Targets.Num() > 0;
	const int32 Want = bBreathing ? 1 : 0;
	if (Want != CreatureAnim)
	{
		CreatureAnim = Want;
		if (UAnimSequence* Anim = LoadObject<UAnimSequence>(nullptr, Want == 1 ? SpellFx::DragonRoarPath : SpellFx::DragonFlyPath))
		{
			Creature->PlayAnimation(Anim, Want == 0);
		}
	}
	FRotator Rot = Fwd.Rotation();
	Rot.Yaw += SpellFx::DragonMeshYaw;
	Creature->SetWorldLocationAndRotation(H, Rot);
	Creature->SetWorldScale3D(FVector(SpellFx::DragonMeshScale * FMath::Max(0.01f, Grow)));
	const FVector Mouth = MouthBone.IsNone() ? H + Fwd * 250.f * SpellFx::DragonMeshScale : Creature->GetBoneLocation(MouthBone);
	Light->SetWorldLocation(Mouth);
	Light->SetIntensity((bBreathing ? 220000.f : 50000.f) * Grow);
	Show(PartB, bBreathing);
	Show(PartC, bBreathing);
	if (bBreathing)
	{
		// Sweep the fire across the enemy line.
		const float Sweep = (Age - DragonArrive) / (DragonLeave - DragonArrive);
		FVector Aim = Targets[0].Feet;
		if (Targets.Num() > 1)
		{
			const float P = (0.5f - 0.5f * FMath::Cos(Sweep * 2.f * PI)) * (Targets.Num() - 1);
			const int32 K = FMath::Min(FMath::FloorToInt(P), Targets.Num() - 2);
			Aim = FMath::Lerp(Targets[K].Feet, Targets[K + 1].Feet, P - K);
		}
		Aim.Z += 20.f;
		const float Len = FVector::Dist(Mouth, Aim);
		const float W = 2.2f + 0.4f * FMath::Sin(Age * 37.f);
		Place(PartB, (Mouth + Aim) * 0.5f, FromZ(Mouth - Aim), FVector(W, W, Len / 100.f));
		Place(PartC, Mouth + (Aim - Mouth) * 0.35f, FromZ(Mouth - Aim), FVector(W * 0.35f, W * 0.35f, Len * 0.7f / 100.f));
		Glow(PartB, 9.f + 5.f * FMath::Sin(Age * 29.f));
		if (Age >= NextTrail)
		{
			NextTrail = Age + 0.07f;
			Spark(Aim + FVector(FMath::FRandRange(-60.f, 60.f), FMath::FRandRange(-60.f, 60.f), 0.f), FLinearColor(1.f, 0.4f, 0.05f), true, 1.3f);
			Spark(Mouth, FLinearColor(1.f, 0.55f, 0.1f), false, 0.8f);
		}
		Shake(0.6f);
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(1.f, 0.35f, 0.05f), true, 2.6f);
		}
		Shake(14.f);
	}
}

// ---- Paragon effects (Epic's free Paragon packs on Fab) ----------------------
// Per card: Cast at the spell's source, Travel flying to each target, AtTarget
// on the target's feet just before the hit, Impact on its chest at the hit, and
// Linger on its feet for a few seconds after. Missing assets are skipped.
namespace
{
#define PFX(Pack, Path, Name) TEXT("/Game/Paragon" Pack "/FX/Particles/" Path "/" Name "." Name)
const TCHAR* FxMuzzle = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_Fireball_MuzzleFlash");
const TCHAR* FxFireball = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_Fireball_Projectile");
const TCHAR* FxFireHit = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_FireBall_CharacterImpact");
const TCHAR* FxFireBlast = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_Fireball_WorldImpact");
const TCHAR* FxLava = PFX("Minions", "Buffs/Buff_Red/FX", "P_Buff_Red_AttackLava");
const TCHAR* FxFlames = PFX("Grux", "Abilities/Stampede/FX", "P_Stampede_Intro_Flames");
const TCHAR* FxEmbers = PFX("Kwang", "Abilities/Ultimate/FX", "P_Kwang_Ult_Embers");
const TCHAR* FxAuraEmbers = PFX("Rampage", "Abilities/JungleKing/FX", "P_Rampage_E_embers");
const TCHAR* FxShieldOn = PFX("Minions", "SharedGameplay/States/Shield", "P_Shield_Activated");
const TCHAR* FxShieldLoop = PFX("Minions", "SharedGameplay/States/Shield", "p_ShieldLoop");
const TCHAR* FxDeflect = PFX("Greystone", "Greystone/Abilities/Deflect/FX", "P_Greystone_Deflect_Looping");
const TCHAR* FxFocus = PFX("Sparrow", "Sparrow/Abilities/Ultimate/FX", "P_SparrowBuff");
const TCHAR* FxHeal = PFX("Minions", "PlayerBuffs", "P_DroppedBuff_HealthRegen");
const TCHAR* FxRockThrow = PFX("Rampage", "Abilities/RipNToss/FX", "P_Rampge_Rock_Throw");
const TCHAR* FxRock = PFX("Rampage", "Abilities/RipNToss/FX", "P_Rampage_Rock_Flying");
const TCHAR* FxRockHit = PFX("Rampage", "Abilities/RipNToss/FX", "P_Rampage_Rock_HitCharacter");
const TCHAR* FxSmash = PFX("Greystone", "Greystone/Abilities/LeapAOE/FX", "P_Greystone_LeapAOE_GroundSmash");
const TCHAR* FxShockwave = PFX("Grux", "Abilities/Primary/FX", "P_Grux_Melee_ShockwaveImpact");
const TCHAR* FxRoarWave = PFX("Grux", "Abilities/Ultimate/FX", "P_Execute_Roar_Shockwave");
const TCHAR* FxPowerLoop = PFX("Grux", "Abilities/Ultimate/FX", "P_ExecuteBuff_Loop");
const TCHAR* FxLightning = PFX("Kwang", "Abilities/Ultimate/FX", "P_Kwang_Ult_Lightning");
const TCHAR* FxZap = PFX("Kwang", "Abilities/LightStrike/FX", "P_LightStrikeImpact");
const TCHAR* FxCharge = PFX("Kwang", "Abilities/Ultimate/FX", "P_Kwang_Ult_ArmCharge");
const TCHAR* FxZapBurst = PFX("Kwang", "Abilities/LightStrike/FX", "P_Kwang_LightStrike_Burst");
// Cast flashes, buffs and lingering pieces.
const TCHAR* FxFireBuildUp = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_Fireball_MuzzleFlash_BuildUp");
const TCHAR* FxFireScorch = PFX("Minions", "Minions/Dragon/FX", "P_Dragon_FireBall_Miss");
const TCHAR* FxRedSmoke = PFX("Minions", "Buffs/Buff_Red/FX", "P_Buff_Red_HeadSmoke");
const TCHAR* FxRedSummon = PFX("Minions", "Buffs/Buff_Red/FX", "P_Buff_Red_SpawnFX");
const TCHAR* FxRedSmash = PFX("Minions", "Buffs/Buff_Red/FX", "P_Buff_Red_BigSmash_Impact");
const TCHAR* FxGetRed = PFX("Minions", "PlayerBuffs", "P_CarriedBuff_Received_Red");
const TCHAR* FxRedAura = PFX("Minions", "PlayerBuffs", "P_CarriedBuff_Mid_RedBuff");
const TCHAR* FxGetGreen = PFX("Minions", "PlayerBuffs", "P_CarriedBuff_Received_Green");
const TCHAR* FxGetBlue = PFX("Minions", "PlayerBuffs", "P_CarriedBuff_Received_Blue");
const TCHAR* FxGetGold = PFX("Minions", "PlayerBuffs", "P_CarriedBuff_Received_Gold");
const TCHAR* FxRingWave = PFX("Minions", "Minions/Prime_Helix/Abilities/SpecialAttack2/FX", "P_PH_Shockwave");
const TCHAR* FxFistSlam = PFX("Minions", "Minions/Prime_Helix/Abilities/SpecialAttack3/FX", "P_Prime_Ground_Fist_Impact");
const TCHAR* FxFireCast = PFX("Grux", "Abilities/Stampede/FX", "P_Stampede_Cast");
const TCHAR* FxRippleStart = PFX("Grux", "Abilities/RipplingSmash/FX", "P_RipplingSmash_Aligned_Initial");
const TCHAR* FxRipple = PFX("Grux", "Abilities/RipplingSmash/FX", "p_RipplingSmash_SegmentFX");
const TCHAR* FxCrater = PFX("Grux", "Abilities/Ultimate/FX/Rework", "P_GruxUlt_GroundInteraction");
const TCHAR* FxEnrage = PFX("Rampage", "Abilities/Ultimate/FX", "P_Enrage_Cast");
const TCHAR* FxRockDust = PFX("Rampage", "Abilities/RipNToss/FX", "P_Rampage_Rock_HitWorld");
const TCHAR* FxSmashArc = PFX("Rampage", "Abilities/Lunge/FX", "P_Rampage_SmashArc");
const TCHAR* FxStoneGlow = PFX("Greystone", "Greystone/Abilities/Ultimate/FX", "P_Greystone_Ultimate_Glow_Activate");
const TCHAR* FxStoneSparks = PFX("Greystone", "Greystone/Abilities/Primary/FX", "P_Greystone_Primary_Sparks");
const TCHAR* FxStormChargeUp = PFX("Kwang", "Abilities/Ultimate/FX", "P_Kwang_Ult_Chargeup");
const TCHAR* FxZapSmall = PFX("Kwang", "Abilities/Primary/FX", "P_Kwang_Primary_Impact");
const TCHAR* FxZapHold = PFX("Kwang", "Abilities/LightStrike/FX", "P_Kwang_LightStrike_Burst_Holding");
const TCHAR* FxStormBuff = PFX("Kwang", "Abilities/LightStrike/FX", "P_KwangBuff");
#undef PFX

struct FCardFx
{
	const char* Id;
	const TCHAR* Cast;     // at the spell's source as it leaves
	const TCHAR* Travel;   // flies from the source to each target (replaces the shape bolt)
	const TCHAR* AtTarget; // on the target's feet just before the hit
	const TCHAR* Impact;   // on the target's chest at the hit
	const TCHAR* Linger;   // on the target's feet after the hit
	float Scale;
	float LingerTime;      // seconds the linger piece keeps going
};
// Legendaries, the comets (inferno, crush) and the quake keep their cinematics:
// no Travel there, so the Paragon pieces join the shapes instead of replacing them.
const FCardFx CardFx[] = {
	// Fire
	{ "ember_bolt", FxMuzzle, FxFireball, nullptr, FxFireHit, FxFireScorch, 1.f, 1.5f },
	{ "cinder_flick", FxMuzzle, FxFireball, nullptr, FxFireHit, nullptr, 0.6f, 0.f },
	{ "flame_lance", FxFireBuildUp, FxFireball, nullptr, FxFireBlast, FxFlames, 1.4f, 2.5f },
	{ "kindle", FxFireCast, nullptr, FxLava, FxFireHit, FxFlames, 1.f, 4.f },
	{ "scorch", FxMuzzle, nullptr, nullptr, FxFireHit, FxFireScorch, 0.8f, 2.5f },
	{ "stoke", FxFireBuildUp, nullptr, nullptr, FxGetRed, FxRedAura, 1.f, 3.f },
	{ "smolder", FxFireCast, nullptr, nullptr, FxAuraEmbers, FxRedSmoke, 1.f, 4.f },
	{ "heat_wave", FxEnrage, nullptr, nullptr, FxRingWave, FxEmbers, 1.3f, 3.f },
	{ "wildfire", FxFireCast, nullptr, FxLava, FxFireBlast, FxFlames, 1.2f, 4.f },
	{ "inferno", FxFireBuildUp, nullptr, FxLava, FxFireBlast, FxFlames, 1.3f, 4.f },
	{ "sunfall", FxFireBuildUp, nullptr, FxLava, FxFireBlast, FxFlames, 1.5f, 4.f },
	{ "fire_demon", FxRedSummon, nullptr, FxRedSmash, FxFireBlast, FxFlames, 1.5f, 4.f },
	{ "ash_ward", FxFireCast, nullptr, FxAuraEmbers, FxShieldOn, FxShieldLoop, 1.f, 3.f },
	// Neutral
	{ "meditate", FxGetBlue, nullptr, nullptr, FxGetGold, FxFocus, 1.f, 3.f },
	{ "mend", FxGetGreen, nullptr, nullptr, FxGetGreen, FxHeal, 1.2f, 3.f },
	// Stone
	{ "pebble", FxRockThrow, FxRock, nullptr, FxRockHit, nullptr, 0.6f, 0.f },
	{ "boulder_toss", FxRockThrow, FxRock, nullptr, FxRockHit, FxRockDust, 1.f, 1.5f },
	{ "crush", FxSmashArc, nullptr, FxFistSlam, FxSmash, FxCrater, 1.3f, 2.5f },
	{ "quake", FxRippleStart, nullptr, FxShockwave, FxRoarWave, FxRipple, 1.f, 2.5f },
	{ "bulwark", FxStoneGlow, nullptr, nullptr, FxShieldOn, FxDeflect, 1.f, 3.f },
	{ "grit", FxStoneSparks, nullptr, nullptr, FxGetGold, FxPowerLoop, 1.f, 3.f },
	// Storm
	{ "spark", FxZapSmall, nullptr, FxLightning, FxZap, nullptr, 1.f, 0.f },
	{ "static_pop", FxZapSmall, nullptr, nullptr, FxZap, nullptr, 0.7f, 0.f },
	{ "chain_lightning", FxStormChargeUp, nullptr, FxLightning, FxZap, FxZapHold, 1.2f, 1.5f },
	{ "thunderstorm", FxStormChargeUp, nullptr, FxLightning, FxZapBurst, FxEmbers, 1.4f, 3.f },
	{ "static_field", FxZapSmall, nullptr, nullptr, FxZapBurst, FxZapHold, 1.f, 2.5f },
	{ "static_charge", FxCharge, nullptr, nullptr, FxStormBuff, FxCharge, 1.f, 3.f },
};

UFXSystemAsset* LoadFx(const TCHAR* Path)
{
	if (!Path)
	{
		return nullptr;
	}
	static TMap<FString, TWeakObjectPtr<UFXSystemAsset>> Cache;
	if (TWeakObjectPtr<UFXSystemAsset>* Found = Cache.Find(Path))
	{
		if (Found->IsValid())
		{
			return Found->Get();
		}
	}
	UFXSystemAsset* Asset = LoadObject<UFXSystemAsset>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
	Cache.Add(Path, Asset);
	return Asset;
}

UFXSystemComponent* SpawnFx(UWorld* World, UFXSystemAsset* Asset, const FVector& Where, const FRotator& Rot, float Scale)
{
	if (!World || !Asset)
	{
		return nullptr;
	}
	if (UParticleSystem* PS = Cast<UParticleSystem>(Asset))
	{
		return UGameplayStatics::SpawnEmitterAtLocation(World, PS, Where, Rot, FVector(Scale), true);
	}
	if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(Asset))
	{
		return UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, NS, Where, Rot, FVector(Scale));
	}
	return nullptr;
}

// Runs Fn after Seconds of real time (spell timings are in slowed spell time).
void After(UWorld* World, float Seconds, TFunction<void(UWorld*)> Fn)
{
	if (Seconds <= 0.01f)
	{
		Fn(World);
		return;
	}
	TWeakObjectPtr<UWorld> Weak(World);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak, Fn]()
	{
		if (Weak.IsValid())
		{
			Fn(Weak.Get());
		}
	}), Seconds, false);
}

void SpawnFor(UWorld* World, UFXSystemAsset* Asset, const FVector& Where, const FRotator& Rot, float Scale, float Life)
{
	if (UFXSystemComponent* C = SpawnFx(World, Asset, Where, Rot, Scale))
	{
		TWeakObjectPtr<UFXSystemComponent> WeakC(C);
		After(World, Life, [WeakC](UWorld*) { if (WeakC.IsValid()) WeakC->Deactivate(); });
	}
}
}

namespace SpellFx
{
bool PlayParagonFx(UWorld* World, const CardDef& Card, const FPlan& Plan, const FVector& Src, const TArray<FTarget>& Targets, float Power)
{
	const FCardFx* Fx = nullptr;
	for (const FCardFx& E : CardFx)
	{
		if (Card.Id == E.Id)
		{
			Fx = &E;
			break;
		}
	}
	if (!World || !Fx)
	{
		return false;
	}
	UFXSystemAsset* CastFx = LoadFx(Fx->Cast);
	UFXSystemAsset* Travel = LoadFx(Fx->Travel);
	UFXSystemAsset* AtTarget = LoadFx(Fx->AtTarget);
	UFXSystemAsset* Impact = LoadFx(Fx->Impact);
	UFXSystemAsset* Linger = LoadFx(Fx->Linger);
	const float Scale = Fx->Scale * Power;
	const float HitAt = Plan.ImpactAt / SpellSpeed;
	if (CastFx)
	{
		SpawnFor(World, CastFx, Src, FRotator::ZeroRotator, Scale, 1.5f);
	}
	for (const FTarget& T : Targets)
	{
		if (Travel)
		{
			const float Start = HitAt * 0.35f;
			const FVector To = T.Chest;
			After(World, Start, [Travel, Src, To, Scale, Dur = HitAt - Start](UWorld* W)
			{
				FActorSpawnParameters P;
				P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				if (AFxAssetBolt* Bolt = W->SpawnActor<AFxAssetBolt>(Src, (To - Src).Rotation(), P))
				{
					Bolt->Launch(Travel, Src, To, Dur, Scale);
				}
			});
		}
		if (AtTarget)
		{
			const FVector Feet = T.Feet;
			After(World, FMath::Max(0.f, HitAt - 0.15f), [AtTarget, Feet, Scale](UWorld* W) { SpawnFor(W, AtTarget, Feet, FRotator::ZeroRotator, Scale, 1.5f); });
		}
		if (Impact)
		{
			const FVector Chest = T.Chest;
			const FRotator Rot = (T.Chest - Src).Rotation();
			After(World, HitAt, [Impact, Chest, Rot, Scale](UWorld* W) { SpawnFor(W, Impact, Chest, Rot, Scale, 2.f); });
		}
		if (Linger)
		{
			const FVector Feet = T.Feet;
			const float LingerTime = Fx->LingerTime > 0.f ? Fx->LingerTime : 2.5f;
			After(World, HitAt, [Linger, Feet, Scale, LingerTime](UWorld* W) { SpawnFor(W, Linger, Feet, FRotator::ZeroRotator, Scale, LingerTime); });
		}
	}
	// Any real effect replaces the shape-built version (shapes stay only as the
	// fallback when a card's assets are missing). The dragon and the demon are
	// creatures, not shapes, so their cinematics keep playing alongside.
	const bool bAny = CastFx || Travel || AtTarget || Impact || Linger;
	// The brick wall / ring of flames (shields) and the lava pool (Kindle) are
	// built pieces Branden likes, so the Paragon effect plays alongside them.
	return bAny && Plan.Kind != ESpell::Dragon && Plan.Kind != ESpell::Demon
		&& Plan.Kind != ESpell::Walls && Plan.Kind != ESpell::Campfire;
}
}

AFxAssetBolt::AFxAssetBolt()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AFxAssetBolt::Launch(UFXSystemAsset* InTravel, const FVector& InFrom, const FVector& InTo, float InDuration, float InScale)
{
	From = InFrom;
	To = InTo;
	Duration = FMath::Max(0.15f, InDuration);
	if (UParticleSystem* PS = Cast<UParticleSystem>(InTravel))
	{
		Trail = UGameplayStatics::SpawnEmitterAttached(PS, RootComponent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, FVector(InScale));
	}
	else if (UNiagaraSystem* NS = Cast<UNiagaraSystem>(InTravel))
	{
		Trail = UNiagaraFunctionLibrary::SpawnSystemAttached(NS, RootComponent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, FVector(InScale), EAttachLocation::KeepRelativeOffset, true, ENCPoolMethod::None);
	}
}

void AFxAssetBolt::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / Duration, 0.f, 1.f);
	// A shallow arc so it reads as thrown, not slid.
	const FVector Loc = FMath::Lerp(From, To, T) + FVector(0.f, 0.f, 120.f * FMath::Sin(PI * T));
	SetActorLocationAndRotation(Loc, (To - From).Rotation());
	if (T >= 1.f && !bArrived)
	{
		bArrived = true;
		if (Trail)
		{
			Trail->Deactivate();
		}
		SetLifeSpan(1.5f);
	}
}
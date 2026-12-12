#include "SpellFx.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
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
	// Every Legendary (Relic) card brings the drake.
	if (Card.Legendary || Id == "inferno")
	{
		return { ESpell::Dragon, 1.9f, true };
	}
	if (Id == "flame_lance" || Id == "wildfire" || Id == "crush" || Id == "boulder_toss")
	{
		return { ESpell::Comet, Id == "boulder_toss" ? 1.0f : 1.3f, Id == "crush" || Id == "wildfire" };
	}
	if (Id == "thunderstorm")
	{
		return { ESpell::Storm, 1.2f, true };
	}
	if (Card.Elem == Element::Storm && HasEffect(Card, EffectKind::Damage))
	{
		return { ESpell::Lightning, 0.75f, Card.Rank >= 5 };
	}
	if (Id == "quake")
	{
		return { ESpell::Quake, 0.8f, true };
	}
	if (HasEffect(Card, EffectKind::Heal))
	{
		return { ESpell::Bloom, 0.8f, Card.Rank >= 4 };
	}
	// Anything else aimed at an enemy flies there in the weapon's style.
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
	return Plan.Kind == ESpell::None ? Default : FMath::Max(0.9f, Plan.ImpactAt + 0.15f);
}

void Play(UWorld* World, const CardDef& Card, EWeapon Weapon, const FLinearColor& Color, const FVector& CastFrom, const FVector& CasterFeet,
	const TArray<FTarget>& Targets)
{
	if (!World)
	{
		return;
	}
	auto Spawn = [&](ESpell Kind, const TArray<FTarget>& Hit, float ImpactAt, bool bBig)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ASpellCinematic* Fx = World->SpawnActor<ASpellCinematic>(CasterFeet, FRotator::ZeroRotator, Params))
		{
			Fx->Init(Kind, Weapon, Color, CastFrom, CasterFeet, Hit, ImpactAt, bBig);
		}
	};

	// Every cast: a sigil lights up under the caster.
	Spawn(ESpell::Sigil, {}, 0.f, Card.Rank >= 5 || Card.Legendary);

	const FPlan Plan = PlanFor(Card);
	if (Plan.Kind == ESpell::None || Targets.Num() == 0)
	{
		return;
	}
	if (Plan.Kind == ESpell::Comet || Plan.Kind == ESpell::Bolt)
	{
		// One comet or bolt per target, a beat apart, landing around ImpactAt.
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
	const TArray<SpellFx::FTarget>& InTargets, float InImpactAt, bool bInBig)
{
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
	default: Duration = 0.f; break;
	}
	SetLifeSpan(Duration + 0.5f);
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
	default: break;
	}
	if (Age >= Duration)
	{
		Destroy();
	}
}

// ---- helpers ----

int32 ASpellCinematic::AddPart(EShape Shape, const FLinearColor& C, float Strength)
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
	UMaterialInstanceDynamic* Mat = SnowmanVisuals::MakeGlow(this, C, Strength);
	M->SetMaterial(0, Mat);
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
		PC->AddShake(Amount);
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

// ---- Dragon: dives out of the sky, strafes the enemy line breathing fire, climbs away ----

void ASpellCinematic::SetupDragon()
{
	Duration = ImpactAt * 2.f + 0.2f;
	const FVector C = Center();
	const FVector Dir = (C - From).GetSafeNormal2D();
	const FVector Side = FVector::CrossProduct(Up(), Dir).GetSafeNormal();
	P0 = From + Side * 900.f - Dir * 300.f + Up() * 1600.f;
	P1 = C + Side * 650.f + Dir * 50.f + Up() * -60.f;
	P2 = C - Side * 650.f + Dir * 50.f + Up() * -60.f;
	P3 = C - Side * 900.f + Dir * 700.f + Up() * 1600.f;

	const FLinearColor Body(1.f, 0.18f, 0.03f);
	const FLinearColor Wing(0.6f, 0.06f, 0.02f);
	PartA = AddPart(EShape::Sphere, Body, 4.f);                          // head
	AddPart(EShape::Cone, FLinearColor(1.f, 0.35f, 0.05f), 4.f);         // snout
	AddPart(EShape::Cone, FLinearColor(1.f, 0.8f, 0.4f), 3.f);           // horns
	AddPart(EShape::Cone, FLinearColor(1.f, 0.8f, 0.4f), 3.f);
	AddPart(EShape::Sphere, FLinearColor(1.f, 0.95f, 0.3f), 40.f);       // eyes
	AddPart(EShape::Sphere, FLinearColor(1.f, 0.95f, 0.3f), 40.f);
	AddPart(EShape::Cube, Wing, 2.f);                                    // wings
	AddPart(EShape::Cube, Wing, 2.f);
	PartB = AddPart(EShape::Cone, FLinearColor(1.f, 0.5f, 0.08f), 10.f); // fire breath
	Show(PartB, false);
	constexpr int32 Segments = 18;
	for (int32 i = 0; i < Segments; ++i)
	{
		const float F = float(i) / (Segments - 1);
		Group.Add(AddPart(EShape::Sphere, FMath::Lerp(Body, FLinearColor(1.f, 0.55f, 0.1f), F), FMath::Lerp(3.5f, 6.f, F)));
	}
	Light->SetAttenuationRadius(1800.f);
}

void ASpellCinematic::TickDragon()
{
	const float Flight = ImpactAt * 2.f;
	const float T = Age / Flight;
	const float Grow = FMath::Clamp(T / 0.12f, 0.f, 1.f) * FMath::Clamp((1.f - T) / 0.1f, 0.f, 1.f);
	const float Size = 1.4f * Grow;

	const FVector H = Bez(T);
	FVector Fwd, Side, U;
	Frame(Bez(T + 0.01f) - Bez(T - 0.01f), Fwd, Side, U);

	// Head, snout, horns, eyes.
	Place(PartA, H, FRotationMatrix::MakeFromXZ(Fwd, U).Rotator(), FVector(1.3f, 0.8f, 0.65f) * Size);
	Place(PartA + 1, H + Fwd * 75.f * Size - U * 8.f * Size, FromZ(Fwd), FVector(0.5f, 0.5f, 0.9f) * Size);
	const FVector HornDir = (-Fwd * 0.75f + U * 0.65f).GetSafeNormal();
	Place(PartA + 2, H + (U * 32.f + Side * 24.f - Fwd * 25.f + HornDir * 25.f) * Size, FromZ(HornDir), FVector(0.14f, 0.14f, 0.65f) * Size);
	Place(PartA + 3, H + (U * 32.f - Side * 24.f - Fwd * 25.f + HornDir * 25.f) * Size, FromZ(HornDir), FVector(0.14f, 0.14f, 0.65f) * Size);
	Place(PartA + 4, H + (Fwd * 38.f + U * 18.f + Side * 26.f) * Size, FRotator::ZeroRotator, FVector(0.13f) * Size);
	Place(PartA + 5, H + (Fwd * 38.f + U * 18.f - Side * 26.f) * Size, FRotator::ZeroRotator, FVector(0.13f) * Size);

	// Body follows the head along the same path.
	for (int32 i = 0; i < Group.Num(); ++i)
	{
		const float F = float(i) / (Group.Num() - 1);
		const float St = T - (i + 1) * 0.016f;
		const float Wave = FMath::Sin(Age * 9.f - i * 0.7f) * 18.f * F;
		const FVector Pos = Bez(St) + U * Wave;
		Place(Group[i], Pos, FRotator::ZeroRotator, FVector(FMath::Lerp(0.95f, 0.22f, F)) * Size);
	}

	// Wings flap off the shoulders.
	{
		const float S2 = T - 3 * 0.016f;
		const FVector Base = Bez(S2);
		FVector T2, Side2, U2;
		Frame(Bez(S2 + 0.01f) - Bez(S2 - 0.01f), T2, Side2, U2);
		const float A = FMath::Sin(Age * 11.f) * 0.65f;
		const FVector YL = Side2 * FMath::Cos(A) + U2 * FMath::Sin(A);
		const FVector YR = -Side2 * FMath::Cos(A) + U2 * FMath::Sin(A);
		Place(PartA + 6, Base + YL * 190.f * Size, FRotationMatrix::MakeFromXY(T2, YL).Rotator(), FVector(1.6f, 3.6f, 0.06f) * Size);
		Place(PartA + 7, Base + YR * 190.f * Size, FRotationMatrix::MakeFromXY(T2, YR).Rotator(), FVector(1.6f, 3.6f, 0.06f) * Size);
	}

	Light->SetWorldLocation(H);
	Light->SetIntensity(90000.f * Grow);

	// Fire breath while it passes over the targets.
	const bool bBreathing = T > 0.34f && T < 0.64f && Targets.Num() > 0;
	Show(PartB, bBreathing);
	if (bBreathing)
	{
		const SpellFx::FTarget* Aim = &Targets[0];
		for (const SpellFx::FTarget& Tg : Targets)
		{
			if (FVector::DistSquared2D(Tg.Feet, H) < FVector::DistSquared2D(Aim->Feet, H))
			{
				Aim = &Tg;
			}
		}
		const FVector Mouth = H + Fwd * 110.f * Size;
		const FVector Hit = Aim->Feet + FVector(0.f, 0.f, 30.f);
		const float Len = FVector::Dist(Mouth, Hit);
		// Cone tip at the mouth, wide end on the ground.
		Place(PartB, (Mouth + Hit) * 0.5f, FromZ(Mouth - Hit), FVector(1.6f + 0.3f * FMath::Sin(Age * 40.f), 1.6f, Len / 100.f));
		Glow(PartB, 8.f + 4.f * FMath::Sin(Age * 33.f));
		if (Age >= NextTrail)
		{
			NextTrail = Age + 0.09f;
			Spark(Hit, FLinearColor(1.f, 0.4f, 0.05f), false, 1.2f);
		}
	}
	if (!bImpacted && Age >= ImpactAt)
	{
		bImpacted = true;
		for (const SpellFx::FTarget& Tg : Targets)
		{
			Spark(Tg.Chest, FLinearColor(1.f, 0.35f, 0.05f), true, 2.2f);
		}
		Shake(18.f);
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

// ---- Bolt: an ordinary spell in the weapon's style ----

void ASpellCinematic::SetupBolt()
{
	Duration = ImpactAt + 0.3f;
	const SpellFx::FTarget Tg = Targets.Num() ? Targets[0] : SpellFx::FTarget{ From, From };
	P0 = From;
	P3 = Tg.Chest;
	const float Scale = bBig ? 1.5f : 1.f;
	switch (Weapon)
	{
	case EWeapon::Staff:
		// A big orb with motes circling it.
		PartA = AddPart(EShape::Sphere, Color, 8.f);
		for (int32 i = 0; i < 3; ++i)
		{
			Group.Add(AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor::White, 0.5f), 12.f));
		}
		break;
	case EWeapon::Wand:
		// A small fast dart with a streak behind it.
		PartA = AddPart(EShape::Sphere, FMath::Lerp(Color, FLinearColor::White, 0.4f), 16.f);
		PartB = AddPart(EShape::Cylinder, Color, 6.f);
		break;
	case EWeapon::Blade:
		// A crescent wave skimming the ground.
		for (int32 i = 0; i < 7; ++i)
		{
			Group.Add(AddPart(EShape::Cube, Color, 6.f));
		}
		break;
	}
	Light->SetIntensity(15000.f * Scale);
	Light->SetAttenuationRadius(600.f);
}

void ASpellCinematic::TickBolt()
{
	const float Scale = bBig ? 1.5f : 1.f;
	FVector Pos = P0;
	float Start = 0.f;
	switch (Weapon)
	{
	case EWeapon::Staff:
	{
		// Rises over the caster, then drops onto the target.
		Start = 0.15f;
		const float RiseEnd = ImpactAt * 0.45f;
		const FVector Over = P0 + FVector(0.f, 0.f, 220.f);
		if (Age < RiseEnd)
		{
			Pos = FMath::Lerp(P0, Over, FMath::Clamp((Age - Start) / (RiseEnd - Start), 0.f, 1.f));
		}
		else
		{
			const float T = FMath::Clamp((Age - RiseEnd) / (ImpactAt - RiseEnd), 0.f, 1.f);
			Pos = FMath::Lerp(Over, P3, T * T) + FVector(0.f, 0.f, 260.f * FMath::Sin(T * PI));
		}
		const float Grow = FMath::Clamp((Age - Start) / 0.2f, 0.f, 1.f);
		Place(PartA, Pos, FRotator::ZeroRotator, FVector(0.45f * Scale * Grow));
		for (int32 i = 0; i < Group.Num(); ++i)
		{
			const float A = Age * 14.f + i * 2.1f;
			Place(Group[i], Pos + FVector(FMath::Cos(A), FMath::Sin(A), FMath::Sin(A * 0.5f)) * 45.f * Scale, FRotator::ZeroRotator, FVector(0.09f * Grow));
		}
		break;
	}
	case EWeapon::Wand:
	{
		Start = ImpactAt - 0.3f;
		const float T = FMath::Clamp((Age - Start) / (ImpactAt - Start), 0.f, 1.f);
		Pos = FMath::Lerp(P0, P3, T);
		const bool bFlying = Age >= Start;
		Show(PartA, bFlying);
		Show(PartB, bFlying);
		const FVector Dir = (P3 - P0).GetSafeNormal();
		Place(PartA, Pos, FRotator::ZeroRotator, FVector(0.18f * Scale));
		Beam(PartB, Pos - Dir * 160.f * Scale, Pos, 7.f * Scale);
		break;
	}
	case EWeapon::Blade:
	{
		// Leaves from the caster's feet and races along the ground.
		Start = ImpactAt - 0.5f;
		const FVector A = FVector(P0.X, P0.Y, CasterFeet.Z + 60.f);
		const float T = FMath::Clamp((Age - Start) / (ImpactAt - Start), 0.f, 1.f);
		Pos = FMath::Lerp(A, P3, T);
		const FVector Dir = (P3 - A).GetSafeNormal2D();
		const FVector Side = FVector::CrossProduct(Up(), Dir).GetSafeNormal();
		const bool bFlying = Age >= Start;
		for (int32 i = 0; i < Group.Num(); ++i)
		{
			const float F = (float(i) / (Group.Num() - 1)) * 2.f - 1.f; // -1..1 across the crescent
			const FVector P = Pos + Side * F * 110.f * Scale - Dir * (F * F) * 60.f * Scale;
			Show(Group[i], bFlying);
			Place(Group[i], P, FRotationMatrix::MakeFromXZ(Side, Up()).Rotator(), FVector(0.4f * Scale, 0.05f, (1.f - FMath::Abs(F) * 0.6f) * 0.9f * Scale));
		}
		break;
	}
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

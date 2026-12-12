// Big on-field spell animations: a fire drake diving from the sky, comets,
// lightning strikes, quakes and healing light. Built from glowing engine shapes,
// Niagara bursts and lights, so they need no art assets yet. Real models and
// effects can replace each one later without touching the duel rules.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DuelCore.h"
#include "SnowmanVisuals.h"
#include "SpellFx.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class UStaticMeshComponent;

namespace SpellFx
{
enum class ESpell : uint8 { None, Bolt, Dragon, Comet, Lightning, Storm, Quake, Bloom, Sigil, Rock, Lance, Flames, Swirl, Brand, Barrier, Hex, Wave, Debris, Cloud, Campfire, Imp, Totem, Walls, Sprout, Lotus, Sun, FireTrail, Demon };

struct FPlan
{
	ESpell Kind = ESpell::None;
	float ImpactAt = 0.f; // seconds after the card is played
	bool bBig = false;
};

struct FTarget
{
	FVector Feet = FVector::ZeroVector;
	FVector Chest = FVector::ZeroVector;
};

// How fast spell animations play: 1 = original speed, lower = slower and
// easier to follow. Slows the field effects, the cast animation and the
// duel's wait for the hit together.
constexpr float SpellSpeed = 0.6f;

// Fire Demon summon (Relic Legendary card "fire_demon"): PolyReady "Infernal
// Dragon Demon" from Fab, free, idle animation only. Paths are where the PC
// imports it; if the mesh is missing the card falls back to the dragon.
inline const TCHAR* DemonMeshPath = TEXT("/Game/PolyReady/InfernalDragonDemon/SK_InfernalDragonDemon.SK_InfernalDragonDemon");
inline const TCHAR* DemonIdlePath = TEXT("/Game/PolyReady/InfernalDragonDemon/A_InfernalDragonDemon_Idle.A_InfernalDragonDemon_Idle");
constexpr float DemonScale = 1.6f;      // tune to the mesh's import size
constexpr float DemonYawOffset = -90.f; // turns the mesh's forward toward the enemies

// The Legendary dragon: free Ashwing Drake Lite (Literock Studios). If the mesh
// is missing, the code-built dragon flies instead.
inline const TCHAR* DragonMeshPath = TEXT("/Game/Characters/Dragon/Ashwing/Ashwing_Drake_Lite/SkeletalMeshes/Ashwing_Drake_Lite.Ashwing_Drake_Lite");
inline const TCHAR* DragonFlyPath = TEXT("/Game/Characters/Dragon/Ashwing/Ashwing_Drake_Lite/SkeletalMeshes/Ashwing_Drake_Litefly_loop.Ashwing_Drake_Litefly_loop");
inline const TCHAR* DragonRoarPath = TEXT("/Game/Characters/Dragon/Ashwing/Ashwing_Drake_Lite/SkeletalMeshes/Ashwing_Drake_Literoar.Ashwing_Drake_Literoar");
constexpr float DragonMeshScale = 0.45f;  // about a 5 m wingspan
constexpr float DragonMeshYaw = 0.f;      // mesh faces +X, the flight direction

// Which field animation a card gets. The duel waits for ImpactAt before it
// shows the card's damage, so numbers land with the hit.
FPlan PlanFor(const SnowmanDuel::CardDef& Card);

// Seconds the duel playback should wait after a card is played.
float LeadTime(const SnowmanDuel::CardDef& Card, float Default);
// Plays the card's Paragon effects (see the table in SpellFx.cpp). True when they
// fully replace the shape-built version.
bool PlayParagonFx(UWorld* World, const SnowmanDuel::CardDef& Card, const FPlan& Plan, const FVector& Src, const TArray<FTarget>& Targets, float Power);

// Plays a card's animation: a sigil under the caster, then the spell itself.
void Play(UWorld* World, const SnowmanDuel::CardDef& Card, SnowmanVisuals::EWeapon Weapon, const FLinearColor& Color,
	const FVector& CastFrom, const FVector& CasterFeet, const TArray<FTarget>& Targets);
}

UCLASS()
class ASpellCinematic : public AActor
{
	GENERATED_BODY()

public:
	ASpellCinematic();
	void Init(SpellFx::ESpell InKind, SnowmanVisuals::EWeapon InWeapon, const FLinearColor& InColor, const FVector& InFrom,
		const FVector& InCasterFeet, const TArray<SpellFx::FTarget>& InTargets, float InImpactAt, bool bInBig, float InPower = 1.f);
	virtual void Tick(float DeltaSeconds) override;

private:
	struct FStrike
	{
		FVector Ground;
		FVector Chest;
		float At = 0.f;
		bool bHitsTarget = false;
		int32 FirstPart = 0;
		int32 SigilPart = 0;
		float NextJitter = 0.f;
	};

	int32 AddPart(SnowmanVisuals::EShape Shape, const FLinearColor& Color, float Strength, bool bSolid = false);
	void Place(int32 Part, const FVector& Loc, const FRotator& Rot, const FVector& Scale);
	void Beam(int32 Part, const FVector& A, const FVector& B, float Thickness);
	void Glow(int32 Part, float Strength);
	void Show(int32 Part, bool bVisible);
	void Shake(float Amount);
	void Spark(const FVector& Where, const FLinearColor& C, bool bBig, float Scale);

	void SetupDragon();
	void TickDragon();
	void SetupComet();
	void TickComet();
	void SetupLightning();
	void TickLightning();
	void JitterBolt(const FStrike& S);
	void SetupQuake();
	void TickQuake();
	void SetupBloom();
	void TickBloom();
	void SetupBolt();
	void TickBolt();
	void SetupSigil();
	void TickSigil();
	void SetupRock();
	void TickRock();
	void SetupLance();
	void TickLance();
	void SetupFlames();
	void TickFlames();
	void SetupSwirl();
	void TickSwirl();
	void SetupBrand();
	void TickBrand();
	void SetupBarrier();
	void TickBarrier();
	void SetupHex();
	void TickHex();
	void SetupWave();
	void TickWave();
	FVector DragonHead(float T, FVector& OutFwd) const;
	void SetupDebris();
	void TickDebris();
	void SetupCloud();
	void TickCloud();
	void SetupCampfire();
	void TickCampfire();
	void SetupImp();
	void TickImp();
	void SetupTotem();
	void TickTotem();
	void SetupWalls();
	void TickWalls();
	void SetupSprout();
	void TickSprout();
	void SetupLotus();
	void TickLotus();
	void SetupSun();
	void TickSun();
	void SetupFireTrail();
	void TickFireTrail();
	void SetupDemon();
	void TickDemon();
	void TickMeshDragon();
	// Spawns rocks and dust flying out of the ground at a spot.
	void Debris(const FVector& Where, const FLinearColor& C, float Amount);
	FVector FightDir() const;

	FVector Bez(float T) const;
	FVector Center() const;

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Creature; // Fire Demon or the dragon
	int32 CreatureAnim = -1; // which animation is playing (mesh dragon)
	FName MouthBone;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;

	SpellFx::ESpell Kind = SpellFx::ESpell::None;
	SnowmanVisuals::EWeapon Weapon = SnowmanVisuals::EWeapon::Common;
	FLinearColor Color = FLinearColor::White;
	FVector From = FVector::ZeroVector;
	FVector CasterFeet = FVector::ZeroVector;
	TArray<SpellFx::FTarget> Targets;
	float ImpactAt = 1.f;
	bool bBig = false;
	float Power = 1.f; // grows with card cost

	float Age = 0.f;
	float Duration = 2.f;
	float DeltaTime = 0.f;
	bool bImpacted = false;
	float NextTrail = 0.f;
	FRandomStream Rng;

	// Dragon path control points, comet start, strikes, misc part indexes.
	FVector P0, P1, P2, P3;
	TArray<FStrike> Strikes;
	TArray<int32> Group;   // segments, ring pieces, petals...
	TArray<FVector> Offsets;
	TArray<FVector> Chain;  // dragon body, head to tail
	int32 PartA = -1, PartB = -1, PartC = -1, PartD = -1;
};

// Lasting effects on a fighter while a status is on them: a ring and motes for
// buffs, a mark over the head for weaknesses, a bubble for shields, flames for
// burns, a dark ring for hexes, circling stars for stuns.
// What a fighter has on them right now, drawn around their body until it ends.
struct FStatusLook
{
	TArray<FLinearColor> Blades;  // one floating blade per damage buff
	TArray<FLinearColor> Cracks;  // one dark shard per weakness
	int32 Shields = 0;            // shield bubble with one spinning ward ring per shield (max 3)
	FLinearColor ShieldColor = FLinearColor::White;
	int32 Burns = 0;
	bool bBlessing = false;       // positive aura: rising light pillars and motes
	FLinearColor BlessColor = FLinearColor(0.35f, 1.f, 0.45f);
	bool bHex = false;            // negative aura: dark swirl and sinking motes
	bool bStun = false;
	FString Tags;                 // nameplate text over their head
};

namespace SpellFx
{
// Optional looping Niagara systems per status kind (Blades, Cracks, Shield,
// Blessing, Hex, Burn), e.g. free Paragon FX. Empty = shapes and lights only.
// Niagara or Cascade both work (the Paragon packs are Cascade).
inline const TCHAR* StatusLoopFx[6] = {
	TEXT("/Game/ParagonGrux/FX/Particles/Abilities/Ultimate/FX/P_ExecuteBuff_Loop.P_ExecuteBuff_Loop"),                    // Blades: red battle glow
	TEXT("/Game/ParagonMinions/FX/Particles/PlayerBuffs/P_CarriedBuff_Mid_BlackBuff.P_CarriedBuff_Mid_BlackBuff"),           // Cracks: dark wisps
	TEXT("/Game/ParagonGreystone/FX/Particles/Greystone/Abilities/Deflect/FX/P_Greystone_Deflect_Looping.P_Greystone_Deflect_Looping"), // Shield
	TEXT("/Game/ParagonMinions/FX/Particles/PlayerBuffs/P_CarriedBuff_GoldBuff.P_CarriedBuff_GoldBuff"),                     // Blessing: gold
	TEXT("/Game/ParagonMinions/FX/Particles/PlayerBuffs/P_CarriedBuff_Mid_PurpleBuff.P_CarriedBuff_Mid_PurpleBuff"),         // Hex: purple
	TEXT("/Game/ParagonRampage/FX/Particles/Abilities/Ultimate/FX/P_Enrage_Looping.P_Enrage_Looping") };                    // Burn

}

UCLASS()
class AStatusAura : public AActor
{
	GENERATED_BODY()

public:
	AStatusAura();
	void Follow(USkeletalMeshComponent* Body);
	void SetLook(const FStatusLook& Look);
	virtual void Tick(float DeltaSeconds) override;

	static constexpr int32 MaxMarks = 6;
	enum EKind : uint8 { KBlades, KCracks, KShield, KBless, KHex, KBurn, KCount };

private:
	int32 Add(SnowmanVisuals::EShape Shape, const FLinearColor& Color, float Strength);
	void Tint(int32 Part, const FLinearColor& Color);
	void Show(const TArray<int32>& Pieces, bool bOn);
	void Place(int32 Part, const FVector& Loc, const FRotator& Rot, const FVector& Scale);
	UPointLightComponent* MakeLight(const FLinearColor& Color);
	void Toggle(EKind Kind, bool bOn, const FLinearColor& Color);

	UPROPERTY()
	TObjectPtr<USceneComponent> Root;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> Mats;

	UPROPERTY()
	TObjectPtr<class UTextRenderComponent> TagText;

	UPROPERTY()
	TArray<TObjectPtr<UPointLightComponent>> Lights; // one per EKind

	UPROPERTY()
	TArray<TObjectPtr<class UFXSystemComponent>> Loops; // one per EKind, may be null (Niagara or Cascade)

	TWeakObjectPtr<USkeletalMeshComponent> Body;
	FStatusLook Current;
	float Age = 0.f;
	float OnSince[KCount] = {};
	bool bOnNow[KCount] = {};
	TArray<int32> BladeParts[MaxMarks]; // blade, guard, tip
	TArray<int32> CrackParts[MaxMarks]; // dark core, glowing rim
	TArray<int32> ShieldRings[3];
	TArray<int32> Pillars, Motes, BlessRing, Flames, HexRing, HexMotes, Stars;
	int32 Bubble = -1;
};

// Carries a Paragon projectile effect from the caster to a target on a shallow arc.
UCLASS()
class AFxAssetBolt : public AActor
{
	GENERATED_BODY()
public:
	AFxAssetBolt();
	void Launch(class UFXSystemAsset* InTravel, const FVector& InFrom, const FVector& InTo, float InDuration, float InScale);
	virtual void Tick(float DeltaSeconds) override;
private:
	UPROPERTY()
	TObjectPtr<class UFXSystemComponent> Trail;
	FVector From = FVector::ZeroVector;
	FVector To = FVector::ZeroVector;
	float Duration = 1.f;
	float Age = 0.f;
	bool bArrived = false;
};
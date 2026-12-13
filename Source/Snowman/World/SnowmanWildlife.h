#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SnowmanWildlife.generated.h"

class ASnowmanTerrain;
class UAnimationAsset;
class USkeletalMesh;
class USkeletalMeshComponent;
class USceneComponent;
class AEncounterActor;
namespace terrain { class Generator; class CaveLayout; }

// World life that isn't a duel: drakes flying across the sky and creatures
// roaming each zone (ogres, orcs, trolls, cyclopes, leprechaun folk, unicorns).
// Bodies are found at runtime in whatever free packs are imported (Paragon,
// PolyReady, the Ashwing drake, the template mannequin), so a new pack dropped
// into Content is picked up without code changes. Missing kinds are skipped
// with a log line. Turn it all off with -Wildlife=0.

// One creature walking around its home spot: idle a while, walk somewhere
// nearby, repeat. Follows the terrain height from the generator, no traces.
UCLASS()
class AWildCreature : public AActor
{
	GENERATED_BODY()

public:
	AWildCreature();

	struct FSetup
	{
		USkeletalMesh* Mesh = nullptr;
		TArray<USkeletalMesh*> Parts; // extra pieces of a split model, posed by Mesh
		UAnimationAsset* Idle = nullptr;
		UAnimationAsset* Walk = nullptr;
		float Scale = 1.f;
		float MeshYaw = -90.f;   // turns the mesh's forward to the actor's +X
		float WalkSpeed = 150.f; // cm/s at Scale 1
		float RoamRadius = 3000.f;
		float ViewDistance = 40000.f;
		FVector2D Home = FVector2D::ZeroVector; // cm
		float Hover = 0.f;       // cm above the ground (ghosts)
		float Bob = 0.f;         // cm of slow up-and-down drift
		bool bGlide = false;     // moves even without a walk clip (ghosts, the shrine, code-built bodies)
		bool bHostile = false;   // charges the player and starts a duel on contact
		uint8 Theme = 0;         // AEncounterActor::ETheme of that duel
		float AggroRange = 1800.f; // cm
		// Lives on something other than the terrain (the floating island): find
		// the ground by tracing down around this height (cm), only onto Surface.
		float TraceTopZ = 0.f;
		TWeakObjectPtr<AActor> Surface;
		// Which named mob this is (MobRoster), tagged onto its duel as
		// "Mob:<Name>" and "Lvl:<N>" for the duel to show and scale.
		FString MobName;
		int32 MinLevel = 1, MaxLevel = 1;
		// Lives in the underworld cavern: ground from the cave floor, stays on dry rock.
		const terrain::CaveLayout* Cave = nullptr;
	};
	void Init(const terrain::Generator* InGen, const FSetup& InSetup, int32 Seed);

	USkeletalMeshComponent* GetBody() const { return Body; }

	// Ticking and animation on or off (ASnowmanWildlife decides by distance).
	void SetAwake(bool bAwake);
	// Never ticks or animates (the frozen ones).
	void MakeStatic();
	bool IsEngaged() const { return bEngaged; }
	// How close the player must be for this one to tick: past its aggro range
	// with room to spare, more for big ones seen from afar.
	float WakeRange() const { return FMath::Max(7000.f, Setup.AggroRange * 1.6f); }

	virtual void Tick(float DeltaSeconds) override;

protected:
	bool IsWalking() const { return bWalking; }
	float Clock = 0.f;

public:
	// Components that flap like wings (rolled back and forth each tick).
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Wings;

protected:

private:
	void StartIdle();
	void StartWalk();
	// Hostile creatures: charge when the player comes close, start a duel on contact.
	bool UpdateHostile(float DeltaSeconds, FVector& Here);
	void Engage(class ASnowmanPlayerController* PC, const APawn* Player);
	double GroundZ(double X, double Y) const;
	bool Walkable(double X, double Y) const;
	bool PathClear(const FVector2D& Here, const FVector2D& Fwd, float DeltaSeconds);

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> IdleAnim;

	UPROPERTY()
	TObjectPtr<UAnimationAsset> WalkAnim;

	const terrain::Generator* Gen = nullptr;
	FSetup Setup;
	FRandomStream Rng;
	FVector2D Target = FVector2D::ZeroVector;
	float Yaw = 0.f;
	float StateTime = 0.f;
	bool bWalking = false;
	bool bChasing = false;
	bool bStatic = false;
	bool bAwakeNow = true;
	bool bAheadOk = true;
	float CheckIn = 0.f;
	bool bEngaged = false;
	float RespawnAt = 0.f;
	TWeakObjectPtr<AEncounterActor> Fight;
};

// A swarm of fairy lights fluttering about a glade: glowing motes drifting
// on lazy loops around a center, with one soft light.
UCLASS()
class AWildSprites : public AActor
{
	GENERATED_BODY()

public:
	AWildSprites();
	void Init(const FVector& CenterCm, const FLinearColor& Color, int32 Count);
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Motes;

	TArray<FVector> Seeds;
	FVector Center = FVector::ZeroVector;
	float Clock = 0.f;
};

// A desert lizard built from shapes (no free realistic model yet): a long
// low body whose spine and tail sway as it skitters, legs stepping.
UCLASS()
class AWildLizard : public AWildCreature
{
	GENERATED_BODY()

public:
	void BuildBody(const FLinearColor& Skin);
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Spine;

	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Legs;

	float Gait = 0.f;
};

// A drake on a long loop through the sky, banking into the turn and rising
// over mountains.
UCLASS()
class AWildDrake : public AActor
{
	GENERATED_BODY()

public:
	AWildDrake();

	struct FFlight
	{
		FVector2D Center = FVector2D::ZeroVector; // m
		FVector2D Radii = FVector2D(800, 500);   // m
		float Tilt = 0.f;                         // ellipse rotation, degrees
		float Speed = 26.f;                       // m/s along the path
		float Clearance = 110.f;                  // m above the ground under it
		float Phase = 0.f;                        // start angle, radians
	};
	void Init(const terrain::Generator* InGen, USkeletalMesh* Mesh, UAnimationAsset* Fly, float Scale, float MeshYaw, const FFlight& InFlight);

	virtual void Tick(float DeltaSeconds) override;

private:
	FVector2D PathAt(double Angle) const;

	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	const terrain::Generator* Gen = nullptr;
	FFlight Flight;
	double Angle = 0.0;
	double Altitude = 0.0; // m, smoothed
	float MeshYawOffset = 0.f;
	float Bank = 0.f;
};

// A serpent of living magma that swims in loops through a lava lake, its
// glowing coils arching out of the surface and diving back in.
UCLASS()
class AWildLavaSerpent : public AActor
{
	GENERATED_BODY()

public:
	AWildLavaSerpent();
	void Init(const FVector& CenterCm, float RadiusCm, float LavaZCm, float Size, float Speed);
	virtual void Tick(float DeltaSeconds) override;
	// Lie coiled on the ground at the center instead of swimming, reared up
	// and facing FaceYaw (a worm guarding a duel ring).
	void Coil(float FaceYaw);

private:
	UPROPERTY()
	TArray<TObjectPtr<USceneComponent>> Segments;

	FVector Center = FVector::ZeroVector;
	float Radius = 3000.f;
	float LavaZ = 0.f;
	float Size = 1.f;
	float Speed = 0.2f; // radians per second along the loop
	float Angle = 0.f;
	float Clock = 0.f;
	bool bCoiled = false;
	float Face = 0.f;
};

// A demon that slowly rises out of the lava, glares around, and sinks back.
UCLASS()
class AWildLavaDemon : public AActor
{
	GENERATED_BODY()

public:
	AWildLavaDemon();
	bool Init(USkeletalMesh* Mesh, UAnimationAsset* Idle, float Scale, float MeshYaw, bool bBurning, const FVector& AtCm, float LavaZCm, float Yaw);
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY()
	TObjectPtr<USkeletalMeshComponent> Body;

	UPROPERTY()
	TObjectPtr<class UPointLightComponent> Glow;

	FVector Base = FVector::ZeroVector;
	float LavaZ = 0.f;
	float Height = 1000.f; // cm the body rises above the lava
	float Clock = 0.f;
	float Cycle = 30.f;
};

UCLASS()
class ASnowmanWildlife : public AActor
{
	GENERATED_BODY()

public:
	ASnowmanWildlife();

	void Build(const ASnowmanTerrain& Terrain);

private:
	void SpawnDrakes(const terrain::Generator& Gen);
	void SpawnRoamers(const ASnowmanTerrain& Terrain);
	void SpawnLavaLife(const ASnowmanTerrain& Terrain);

public:
	virtual void Tick(float DeltaSeconds) override;

private:
	TArray<TWeakObjectPtr<AWildCreature>> Creatures;
};

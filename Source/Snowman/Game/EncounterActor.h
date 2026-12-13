#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DuelCore.h"
#include "SnowmanVisuals.h"
#include "EncounterActor.generated.h"

class UMaterialInstanceDynamic;
class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class USphereComponent;
class UTextRenderComponent;

// A group of enemies standing in the world. Walking into its ring starts a duel,
// and the duel plays out right here, with the enemies on the far side of the ring.
UCLASS()
class AEncounterActor : public AActor
{
	GENERATED_BODY()

public:
	AEncounterActor();

	// The enemies this encounter puts in the duel, in the same order as GetFigure.
	TArray<SnowmanDuel::Combatant> MakeEnemies() const;

	// The body of the Nth enemy (0-based), for animations and effects.
	USkeletalMeshComponent* GetFigure(int32 EnemyIndex) const;

	// Where the player stands during the duel, facing the enemies.
	FTransform GetPlayerDuelSpot() const;
	// Ground height under a point (hills, cave floors). Searches a tall range on
	// the surface and a short one underground so cave ceilings aren't hit.
	static FVector GroundAt(const UWorld* World, const FVector& Point, const AActor* Ignore = nullptr);
	// How uneven the ground is between the player's spot and the enemy line here.
	static float Unevenness(const UWorld* World, const FVector& Center, const FVector& Forward);

	// Put everyone back on their feet after a lost duel.
	void ResetFigures();

	// After a lost duel the encounter ignores the player for a moment.
	// Which kind of creatures this fight uses (set before BeginPlay: spawn with
	// SpawnActorDeferred, set Theme, then FinishSpawning). Underground fights
	// count as Demon automatically.
	enum class ETheme : uint8 { Wilds, Demon, Haunted, Bright, Peak, Desert, Fae };
	ETheme Theme = ETheme::Wilds;
	ETheme GetTheme() const { return IsUnderground() ? ETheme::Demon : Theme; }

	// Deep under the surface (inside the cavern): enemies use the demon/ghoul looks.
	bool IsUnderground() const { return GetActorLocation().Z < -10000.f; }
	void Cooldown(float Seconds);
	// After fleeing: no pull back in until the player has walked out of the ring.
	void IgnoreUntilPlayerLeaves();

	// The weapon the Nth enemy casts with.
	SnowmanVisuals::EWeapon GetWeapon(int32 EnemyIndex) const;

	// A roaming creature that charged the player: the duel shows that exact
	// creature (its mesh, materials, size and idle) instead of theme bodies.
	// Call between SpawnActorDeferred and FinishSpawning. Enemy 1 becomes a
	// smaller packmate of the same kind.
	void SetCreatureLook(const USkeletalMeshComponent* From, float InMeshYaw, class UAnimationAsset* InIdle);

	// The duel circle glows brighter while a duel is on.
	void SetDueling(bool bOn);
	// How big each enemy stands relative to a normal fighter (by theme and boss tags).
	float EnemyScale(int32 EnemyIndex) const;
	float Darkness() const;

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void ApplyCreatureLook();
	UPROPERTY()
	TObjectPtr<class USkeletalMesh> LookMesh;
	UPROPERTY()
	TArray<TObjectPtr<class UMaterialInterface>> LookMaterials;
	UPROPERTY()
	TObjectPtr<class UMaterialInterface> LookOverlay;
	UPROPERTY()
	TObjectPtr<class UAnimationAsset> LookIdle;
	struct FLookPart { TObjectPtr<class UStaticMesh> Mesh; TArray<TObjectPtr<class UMaterialInterface>> Materials; FTransform Rel; };
	TArray<FLookPart> LookParts;
	struct FLookSkin { TObjectPtr<class USkeletalMesh> Mesh; TArray<TObjectPtr<class UMaterialInterface>> Materials; FTransform Rel; };
	TArray<FLookSkin> LookSkins;   // split models: extra skeletal pieces posed by the body   // shape add-ons (lizard body, shrine, hats); assets held by the creature
	bool bHasLook = false;
	float LookScale = 1.f;
	float LookYaw = -90.f;

	UFUNCTION()
	void OnRingEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex);

	UFUNCTION()
	void OnRingOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Ring;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Aggro;
	static constexpr float AggroRadius = 320.f;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> BruteBody;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USkeletalMeshComponent> CallerBody;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> BruteGlow;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> CallerGlow;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> ArenaLight;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> FillLight;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UTextRenderComponent> Label;

	void BuildCircle();
	void ClearCircle();

	UPROPERTY()
	TArray<TObjectPtr<UStaticMeshComponent>> CircleParts;
	void DrapeOnGround(UStaticMeshComponent* M, float HalfLength);
	bool bFlatCircle = true;
	UStaticMeshComponent* CirclePart(USceneComponent* Parent, const FVector& Loc, float Yaw, const FVector& Scale, const FLinearColor& Color, float Strength);

	UPROPERTY()
	TObjectPtr<USceneComponent> CircleRoot;

	UPROPERTY()
	TObjectPtr<USceneComponent> RuneRing;

	UPROPERTY()
	TArray<TObjectPtr<UMaterialInstanceDynamic>> CircleMats;

	TArray<float> CircleBaseStrength;
	float IgnoreUntil = 0.f;
	bool bWaitForExit = false;
	float CircleGlow = 0.5f;
	float CircleTarget = 0.5f;
};

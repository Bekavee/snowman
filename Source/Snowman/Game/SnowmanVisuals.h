// Placeholder visuals built from engine and template content: the Unreal
// mannequin with its animations, Niagara bursts, and light flashes with
// floating numbers. Everything is loaded by path so the prototype needs no
// Blueprint setup; missing assets are skipped with a log line.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DuelCore.h"
#include "SnowmanVisuals.generated.h"

class UAnimSequenceBase;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UPointLightComponent;
class USceneComponent;
class UStaticMesh;
class USkeletalMeshComponent;
class UTextRenderComponent;

DECLARE_LOG_CATEGORY_EXTERN(LogSnowman, Log, All);

namespace SnowmanVisuals
{
// Manny/Quinn: Unreal mannequins, the last resort. Knight..Rogue are old ids kept
// for saved data; they map onto Paragon heroes (Greystone, Grux, Shinbi, Sparrow).
enum class EBody : uint8 { Manny, Quinn, Knight, Barbarian, Mage, Rogue,
	// Epic's free Paragon heroes (Fab), with the mannequin anims retargeted onto them.
	Greystone, Countess, Kwang, Sparrow, Shinbi, Grux, Rampage, Minion };
enum class EAnim : uint8 { Attack, ChargedAttack, HitReact, Death };
enum class ERace : uint8 { Human, Elf, Dwarf, Ogre, Fairy };
// Weapon tier. Weapons are cosmetic: tier and type only change the look,
// grip and cast animation. The full weapon set (type + tier) is in WeaponBuilder.h.
enum class EWeapon : uint8 { Common, Legendary, Relic };
enum class EWeaponType : uint8 { Wand, Staff, Scepter, Orb, Tome, Spellblade, Sickle, Gauntlet, Lantern };
enum class EShape : uint8 { Sphere, Cube, Cylinder, Cone };

struct FWeaponInfo
{
	EWeapon Weapon;
	const TCHAR* Name;
	const TCHAR* Blurb;
};

// Wand looks, by tier. They never change damage, speed or anything else.
const TArray<FWeaponInfo>& Weapons();

// Engine basic shapes (100 units across, pivot in the middle, cone tip at +Z).
UStaticMesh* ShapeMesh(EShape Shape);

// An unlit, additive glow material with Color and Strength parameters, built
// in code the first time it's asked for. Null if it can't be built (then
// MakeGlow falls back to the plain basic-shape material).
UMaterialInterface* GlowMaterial();
UMaterialInstanceDynamic* MakeGlow(UObject* Outer, const FLinearColor& Color, float Strength);
// Solid lit color for a skinned body (replaces its textures).
UMaterialInstanceDynamic* MakeSolidSkin(UObject* Outer, const FLinearColor& Color);
// A plain lit, opaque material in a color (for solid things like the dragon's body or rocks).
UMaterialInstanceDynamic* MakeSolid(UObject* Outer, const FLinearColor& Color);
void SetGlow(UMaterialInstanceDynamic* Mat, float Strength);

// Builds a weapon in the hand of a body, replacing any earlier one. Returns
// the tip, where spells leave from. The tier-only form builds that tier's wand;
// the id form builds any weapon from SnowmanWeapons::All().
USceneComponent* AttachWeapon(USkeletalMeshComponent* Body, EWeapon Weapon, const FLinearColor& Glow);
USceneComponent* AttachWeapon(USkeletalMeshComponent* Body, const FString& WeaponId, const FLinearColor& Glow);

// Placeholder armor built from shapes on the body's bones. Slot: 0 hat, 1 arms,
// 2 chest, 3 legs and boots. Tier: 0 common, 1 legendary, 2 relic. Tier < 0 removes it.
void AttachArmor(USkeletalMeshComponent* Body, int32 Slot, int32 Tier, const FLinearColor& Accent);

// Cast animation (the same for every wand). Big = rank 5 and up, or a Legendary card.
// Type picks the clip weight from SnowmanWeapons::CastStyleFor: StaffSlam,
// Punch and Slash always use the heavy (ultimate) clip, Flick, Raise and Read
// the light one unless the card is big.
void PlayCast(USkeletalMeshComponent* Mesh, EWeapon Weapon, bool bBig, EWeaponType Type = EWeaponType::Wand);

struct FRaceInfo
{
	ERace Race;
	const TCHAR* Name;
	const TCHAR* Blurb;
	EBody Body;
	FVector Scale;
	float Hover;
};

// Cosmetic races. Any race can play any class.
const TArray<FRaceInfo>& Races();

// Sets the mannequin body and proportions for a race. FeetZ is where the
// mesh's feet sit relative to its parent (for a character, minus the capsule half height).
void ApplyRace(USkeletalMeshComponent* Mesh, ERace Race, float FeetZ);

// Same as ApplyRace for a body that isn't a playable race (enemies).
void ApplyBody(USkeletalMeshComponent* Mesh, EBody Body, float Scale, float FeetZ);

// Outfit variants of a Paragon body, found at runtime in the hero's pack
// (<hero>/Skins/<Skin>/: a skin mesh on the same skeleton, or skin materials
// matched slot by slot). NumLooks counts them for the mesh's current hero.
// ApplyLook(Mesh, N) wears variant N-1 (wrapping); 0 keeps the default outfit.
int32 NumLooks(const USkeletalMeshComponent* Mesh);
void ApplyLook(USkeletalMeshComponent* Mesh, int32 Look);

// Gives a skeletal mesh component the mannequin body and its walk/idle anim blueprint.
void SetupMannequin(USkeletalMeshComponent* Mesh, EBody Body);

// Plays a one-off animation, then returns to the anim blueprint (or holds the
// last frame, for deaths).
void PlayOneShot(USkeletalMeshComponent* Mesh, EAnim Anim, bool bHoldLastFrame = false);

// Back to the walk/idle anim blueprint after a held death pose.
void ResetToLocomotion(USkeletalMeshComponent* Mesh);

// The hero's duel-intro clip (level start or a taunt), if it has one.
void PlayIntro(USkeletalMeshComponent* Mesh);

FLinearColor ElementColor(SnowmanDuel::Element E);

// Fighters in the duel ring are drawn this much bigger than in the world.
constexpr float DuelBodyScale = 1.3f;

// A burst of particles plus a colored flash at a spot. Big = card impacts.
// Loads the spell burst effects at game start so they never load or compile mid-duel.
void WarmEffects();
void Burst(UWorld* World, const FVector& Where, const FLinearColor& Color, bool bBig, const FString& FloatingText = FString());
}

// Short-lived light flash with an optional rising number above it.
UCLASS()
class AFxFlash : public AActor
{
	GENERATED_BODY()

public:
	AFxFlash();
	void Init(const FLinearColor& Color, float Intensity, const FString& Text, float Life);
	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPointLightComponent> Light;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UTextRenderComponent> Number;

	float Age = 0.f;
	float Lifetime = 1.f;
	float StartIntensity = 0.f;
};

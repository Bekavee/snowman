#include "SnowmanVisuals.h"
#include "SpellFx.h"
#include "WeaponBuilder.h"

#include "Animation/AnimInstance.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimClassInterface.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Misc/CommandLine.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

DEFINE_LOG_CATEGORY(LogSnowman);

namespace
{
const TCHAR* MannequinRoot = TEXT("/Game/Characters/Mannequins");

template <typename T>
T* LoadCached(const FString& Path)
{
	static TMap<FString, TWeakObjectPtr<UObject>> Cache;
	if (TWeakObjectPtr<UObject>* Found = Cache.Find(Path))
	{
		if (Found->IsValid())
		{
			return Cast<T>(Found->Get());
		}
	}
	T* Loaded = LoadObject<T>(nullptr, *Path);
	if (!Loaded)
	{
		UE_LOG(LogSnowman, Warning, TEXT("Missing asset: %s"), *Path);
	}
	else
	{
		// Keep it loaded for the whole session: a weak cache let garbage
		// collection drop effects between spells, so they were reloaded and
		// recompiled in the middle of a duel (the lead on the duel crashes).
		Loaded->AddToRoot();
	}
	Cache.Add(Path, Loaded);
	return Loaded;
}

// Epic's free Paragon heroes (Fab). Their packs live in /Game/Paragon*/ and the
// mannequin anims retargeted onto each one in /Game/Characters/Paragon/<Name>/.
const TCHAR* ParagonRoot = TEXT("/Game/Characters/Paragon");
struct FParagonBody
{
	SnowmanVisuals::EBody Body;
	const TCHAR* Name;
	const TCHAR* Mesh;
	const TCHAR* Abp;     // the hero's own anim blueprint (locomotion from its own clips), or null
	const TCHAR* AnimDir; // where the hero's own clips are (searched by name)
};
const FParagonBody ParagonBodies[] = {
	{ SnowmanVisuals::EBody::Greystone, TEXT("Greystone"), TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Meshes/Greystone.Greystone"),
		TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Greystone_AnimBlueprint.Greystone_AnimBlueprint_C"), TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Animations") },
	{ SnowmanVisuals::EBody::Countess, TEXT("Countess"), TEXT("/Game/ParagonCountess/Characters/Heroes/Countess/Meshes/SM_Countess.SM_Countess"),
		TEXT("/Game/ParagonCountess/Characters/Heroes/Countess/Countess_AnimBlueprint.Countess_AnimBlueprint_C"), TEXT("/Game/ParagonCountess/Characters/Heroes/Countess/Animations") },
	{ SnowmanVisuals::EBody::Kwang, TEXT("Kwang"), TEXT("/Game/ParagonKwang/Characters/Heroes/Kwang/Meshes/Kwang_GDC.Kwang_GDC"),
		TEXT("/Game/ParagonKwang/Characters/Heroes/Kwang/Animations/Kwang_AnimBlueprint.Kwang_AnimBlueprint_C"), TEXT("/Game/ParagonKwang/Characters/Heroes/Kwang/Animations") },
	{ SnowmanVisuals::EBody::Sparrow, TEXT("Sparrow"), TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Meshes/Sparrow.Sparrow"),
		TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Sparrow_AnimBlueprint.Sparrow_AnimBlueprint_C"), TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Animations") },
	{ SnowmanVisuals::EBody::Shinbi, TEXT("Shinbi"), TEXT("/Game/ParagonShinbi/Characters/Heroes/Shinbi/Meshes/Shinbi.Shinbi"),
		TEXT("/Game/ParagonShinbi/Characters/Heroes/Shinbi/Shinbi_AnimBlueprint.Shinbi_AnimBlueprint_C"), TEXT("/Game/ParagonShinbi/Characters/Heroes/Shinbi/Animations") },
	{ SnowmanVisuals::EBody::Grux, TEXT("Grux"), TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Meshes/Grux.Grux"),
		TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Grux_AnimBlueprint.Grux_AnimBlueprint_C"), TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Animations") },
	{ SnowmanVisuals::EBody::Rampage, TEXT("Rampage"), TEXT("/Game/ParagonRampage/Characters/Heroes/Rampage/Meshes/Rampage.Rampage"),
		TEXT("/Game/ParagonRampage/Characters/Heroes/Rampage/Rampage_AnimBlueprint.Rampage_AnimBlueprint_C"), TEXT("/Game/ParagonRampage/Characters/Heroes/Rampage/Animations") },
	// No anim blueprint of its own: walks with the retargeted mannequin set, acts with its own clips.
	{ SnowmanVisuals::EBody::Minion, TEXT("Minion"), TEXT("/Game/ParagonMinions/Characters/Minions/Dusk_Minions/Meshes/Minion_Lane_Ranged_Dusk.Minion_Lane_Ranged_Dusk"),
		nullptr, TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Animations/Ranged") },
};

const FParagonBody* ParagonFor(const USkeletalMeshComponent* Mesh)
{
	const USkeletalMesh* Skel = Mesh ? Cast<USkeletalMesh>(Mesh->GetSkinnedAsset()) : nullptr;
	if (!Skel)
	{
		return nullptr;
	}
	const FString Path = Skel->GetPathName();
	for (const FParagonBody& P : ParagonBodies)
	{
		if (Path == P.Mesh)
		{
			return &P;
		}
	}
	// An outfit (skin) mesh from the hero's own pack: <hero>/Skins/<Skin>/...
	for (const FParagonBody& P : ParagonBodies)
	{
		const FString Base(P.Mesh);
		const int32 Cut = Base.Find(TEXT("/Meshes/"));
		if (Cut > 0 && Path.StartsWith(Base.Left(Cut) + TEXT("/Skins/")))
		{
			return &P;
		}
	}
	return nullptr;
}

// What a hero is doing, mapped onto its own Paragon clips.
enum class EHeroClip : uint8 { CastSmall, CastBig, HitReact, Death, Intro };

// Candidate clip names per action, best first (the packs name things differently).
TArray<const TCHAR*> ClipNames(EHeroClip Clip)
{
	switch (Clip)
	{
	case EHeroClip::CastSmall:
		return { TEXT("Ability_Q"), TEXT("Q_Ability"), TEXT("Ability_Q_Throw"), TEXT("Attack_PrimaryA"), TEXT("Primary_Attack_A_Normal"),
			TEXT("PrimaryAttack_A_Slow"), TEXT("Primary_Fire_Med"), TEXT("PrimaryMelee_B_Slow"), TEXT("PrimaryAttack_LA"),
			TEXT("Ability_AttackWolves_Cast_R"), TEXT("Attack_Melee_A"), TEXT("Fire_A"), TEXT("Cast") };
	case EHeroClip::CastBig:
		return { TEXT("Ability_Ultimate"), TEXT("Ultimate_Roar"), TEXT("Ability_R"), TEXT("R_Ability_Slow_Fire"), TEXT("Ability_CirclingWolves"),
			TEXT("Ability_Enrage_Start"), TEXT("Ability_E"), TEXT("Fire_B"), TEXT("Cast") };
	case EHeroClip::HitReact:
		return { TEXT("HitReact_Front"), TEXT("Hitreact_Fwd"), TEXT("HitReact_Fwd"), TEXT("HitReact_Front_A") };
	case EHeroClip::Death:
		return { TEXT("Death"), TEXT("Death_A"), TEXT("Death_Fwd"), TEXT("Death_Bwd"), TEXT("Death_Front_A") };
	case EHeroClip::Intro:
		return { TEXT("LevelStart"), TEXT("LevelStart_Alt"), TEXT("Emote_Taunt_BringItOn_T1"), TEXT("Emote_Master_BattleCry_T3"),
			TEXT("Emote_Master_Roar_T3"), TEXT("Emote_RallyUp"), TEXT("Aggro_Transition_A") };
	}
	return {};
}

// The hero's own clip for an action, on the mesh's own skeleton, or null.
UAnimSequence* HeroClip(const USkeletalMeshComponent* Mesh, EHeroClip Clip)
{
	const FParagonBody* Hero = ParagonFor(Mesh);
	if (!Hero || !Hero->AnimDir)
	{
		return nullptr;
	}
	// Every clip in the hero's folder, by lower-case name (found once per folder).
	static TMap<FString, TMap<FString, FSoftObjectPath>> Folders;
	TMap<FString, FSoftObjectPath>* Clips = Folders.Find(Hero->AnimDir);
	if (!Clips)
	{
		Clips = &Folders.Add(Hero->AnimDir);
		IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
		TArray<FAssetData> Found;
		Registry.GetAssetsByPath(FName(Hero->AnimDir), Found, false);
		for (const FAssetData& A : Found)
		{
			if (A.AssetClassPath == UAnimSequence::StaticClass()->GetClassPathName())
			{
				Clips->Add(A.AssetName.ToString().ToLower(), A.GetSoftObjectPath());
			}
		}
	}
	const USkeletalMesh* Skel = Cast<USkeletalMesh>(Mesh->GetSkinnedAsset());
	for (const TCHAR* Name : ClipNames(Clip))
	{
		if (const FSoftObjectPath* Path = Clips->Find(FString(Name).ToLower()))
		{
			UAnimSequence* Seq = Cast<UAnimSequence>(Path->TryLoad());
			if (Seq && Skel && Seq->GetSkeleton() == Skel->GetSkeleton())
			{
				return Seq;
			}
		}
	}
	return nullptr;
}

// The name of the slot node in a body's anim blueprint (the hero blueprints use
// their own), read off the compiled class once.
FName SlotFor(const UAnimInstance* Anims)
{
	static TMap<TWeakObjectPtr<const UClass>, FName> Cache;
	const UClass* Class = Anims ? Anims->GetClass() : nullptr;
	if (!Class)
	{
		return TEXT("DefaultSlot");
	}
	if (const FName* Found = Cache.Find(Class))
	{
		return *Found;
	}
	FName Slot = TEXT("DefaultSlot");
	if (const IAnimClassInterface* AnimClass = IAnimClassInterface::GetFromClass(Class))
	{
		const UObject* Defaults = Class->GetDefaultObject();
		for (const FStructProperty* Prop : AnimClass->GetAnimNodeProperties())
		{
			if (Prop && Prop->Struct && Prop->Struct->IsChildOf(FAnimNode_Slot::StaticStruct()))
			{
				Slot = Prop->ContainerPtrToValuePtr<FAnimNode_Slot>(Defaults)->SlotName;
				break;
			}
		}
	}
	UE_LOG(LogSnowman, Log, TEXT("Anim slot for %s: %s"), *Class->GetName(), *Slot.ToString());
	Cache.Add(Class, Slot);
	return Slot;
}

// Plays a one-off clip through the body's slot with a soft blend in and out.
// Hold keeps the last pose (deaths). MaxSeconds speeds up clips that run long.
void PlayClip(USkeletalMeshComponent* Mesh, UAnimSequenceBase* Clip, float Rate, bool bHold = false, float MaxSeconds = 0.f)
{
	UAnimInstance* Anims = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anims || !Clip)
	{
		return;
	}
	if (MaxSeconds > 0.f && Rate > 0.f && Clip->GetPlayLength() / Rate > MaxSeconds)
	{
		Rate = Clip->GetPlayLength() / MaxSeconds;
	}
	// Ability clips carry root motion; ignore it so fighters stay on their spot.
	Anims->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
	if (UAnimMontage* Montage = Anims->PlaySlotAnimationAsDynamicMontage(Clip, SlotFor(Anims), 0.2f, bHold ? 0.f : 0.25f, Rate))
	{
		Montage->bEnableAutoBlendOut = !bHold;
	}
}

// Where a body's retargeted anims live. Unset (no suffix) means the mannequin's own.
struct FRig
{
	FString Dir;
	const TCHAR* Suffix = nullptr;
	bool IsSet() const { return Suffix != nullptr; }
};

FRig ParagonRig(const TCHAR* Name)
{
	return { FString::Printf(TEXT("%s/%s"), ParagonRoot, Name), TEXT("_PG") };
}

FRig RigFor(const USkeletalMeshComponent* Mesh)
{
	const FParagonBody* Hero = ParagonFor(Mesh);
	return Hero ? ParagonRig(Hero->Name) : FRig();
}

UClass* AnimBlueprintClass(const FRig& Rig = FRig())
{
	if (Rig.IsSet())
	{
		return LoadCached<UClass>(FString::Printf(TEXT("%s/ABP_Unarmed%s.ABP_Unarmed%s_C"), *Rig.Dir, Rig.Suffix, Rig.Suffix));
	}
	return LoadCached<UClass>(FString::Printf(TEXT("%s/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C"), MannequinRoot));
}

// Mannequin anim path (relative to MannequinRoot) to the asset for this body.
UAnimSequenceBase* LoadAnimFor(const FString& Name, const FRig& Rig)
{
	const FString Asset = FPaths::GetBaseFilename(Name);
	if (Rig.IsSet())
	{
		return LoadCached<UAnimSequenceBase>(FString::Printf(TEXT("%s/%s%s.%s%s"), *Rig.Dir, *Asset, Rig.Suffix, *Asset, Rig.Suffix));
	}
	return LoadCached<UAnimSequenceBase>(FString::Printf(TEXT("%s/%s.%s"), MannequinRoot, *Name, *Asset));
}

UAnimSequenceBase* PickAnim(SnowmanVisuals::EAnim Anim, const FRig& Rig)
{
	using SnowmanVisuals::EAnim;
	TArray<FString, TInlineAllocator<4>> Names;
	switch (Anim)
	{
	case EAnim::Attack:
		Names = { TEXT("Anims/Unarmed/Attack/MM_Attack_01"), TEXT("Anims/Unarmed/Attack/MM_Attack_02"), TEXT("Anims/Unarmed/Attack/MM_Attack_03") };
		break;
	case EAnim::ChargedAttack:
		Names = { TEXT("Anims/Unarmed/Attack/MM_ChargedAttack") };
		break;
	case EAnim::HitReact:
		Names = { TEXT("Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_01"), TEXT("Anims/Rifle/HitReact/MM_HitReact_Front_Lgt_02"), TEXT("Anims/Rifle/HitReact/MM_HitReact_Front_Med_01") };
		break;
	case EAnim::Death:
		Names = { TEXT("Anims/Death/MM_Death_Front_01"), TEXT("Anims/Death/MM_Death_Back_01") };
		break;
	}
	return LoadAnimFor(Names[FMath::RandRange(0, Names.Num() - 1)], Rig);
}

UAnimSequenceBase* AnimByName(const TCHAR* Name, const FRig& Rig)
{
	return LoadAnimFor(FString::Printf(TEXT("Anims/Unarmed/Attack/%s"), Name), Rig);
}

}

namespace SnowmanVisuals
{
void SetupMannequin(USkeletalMeshComponent* Mesh, EBody Body)
{
	if (!Mesh)
	{
		return;
	}
	// Old body ids (from the retired cartoon set) map onto Paragon heroes.
	switch (Body)
	{
	case EBody::Knight: Body = EBody::Greystone; break;
	case EBody::Barbarian: Body = EBody::Grux; break;
	case EBody::Mage: Body = EBody::Shinbi; break;
	case EBody::Rogue: Body = EBody::Sparrow; break;
	// The mannequins are only the last resort, when no Paragon hero is installed.
	case EBody::Manny: Body = EBody::Greystone; break;
	case EBody::Quinn: Body = EBody::Sparrow; break;
	default: break;
	}
	// The wanted hero first, then the closest heroes that are installed.
	const bool bBig = Body == EBody::Grux || Body == EBody::Rampage || Body == EBody::Kwang;
	const bool bSlight = Body == EBody::Sparrow || Body == EBody::Shinbi || Body == EBody::Countess;
	TArray<EBody, TInlineAllocator<5>> Order = { Body };
	if (bBig) Order.Append({ EBody::Grux, EBody::Rampage, EBody::Kwang, EBody::Greystone });
	else if (bSlight) Order.Append({ EBody::Sparrow, EBody::Shinbi, EBody::Countess, EBody::Greystone });
	else if (Body == EBody::Minion) Order.Append({ EBody::Countess, EBody::Grux });
	else Order.Append({ EBody::Greystone, EBody::Kwang, EBody::Grux });
	for (EBody Want : Order)
	{
		for (const FParagonBody& P : ParagonBodies)
		{
			if (P.Body != Want)
			{
				continue;
			}
			USkeletalMesh* Skel = LoadObject<USkeletalMesh>(nullptr, P.Mesh, nullptr, LOAD_NoWarn | LOAD_Quiet);
			// The hero's own anim blueprint (its own idle, jog and jump clips) first,
			// the retargeted mannequin set second.
			UClass* AnimClass = (Skel && P.Abp) ? LoadObject<UClass>(nullptr, P.Abp, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
			if (Skel && !AnimClass)
			{
				AnimClass = AnimBlueprintClass(ParagonRig(P.Name));
			}
			if (Skel && AnimClass)
			{
				Mesh->SetSkeletalMesh(Skel);
				Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				Mesh->SetAnimInstanceClass(AnimClass);
				return;
			}
		}
	}
	// No Paragon hero installed at all: the plain mannequin, the last resort.
	if (bSlight)
	{
		Body = EBody::Quinn;
	}
	const TCHAR* MeshName = Body == EBody::Quinn ? TEXT("SKM_Quinn_Simple") : TEXT("SKM_Manny_Simple");
	if (USkeletalMesh* Skel = LoadCached<USkeletalMesh>(FString::Printf(TEXT("%s/Meshes/%s.%s"), MannequinRoot, MeshName, MeshName)))
	{
		Mesh->SetSkeletalMesh(Skel);
	}
	if (UClass* AnimClass = AnimBlueprintClass())
	{
		Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Mesh->SetAnimInstanceClass(AnimClass);
	}
}

void PlayOneShot(USkeletalMeshComponent* Mesh, EAnim Anim, bool bHoldLastFrame)
{
	// A roaming creature's own body in a duel: its skeleton has none of the
	// hero or mannequin clips, so it just keeps its idle.
	if (!Mesh || Mesh->ComponentHasTag(TEXT("CreatureLook")))
	{
		return;
	}
	// The hero's own clip first, the retargeted mannequin clip if it has none.
	EHeroClip Clip = EHeroClip::CastSmall;
	switch (Anim)
	{
	case EAnim::Attack: Clip = EHeroClip::CastSmall; break;
	case EAnim::ChargedAttack: Clip = EHeroClip::CastBig; break;
	case EAnim::HitReact: Clip = EHeroClip::HitReact; break;
	case EAnim::Death: Clip = EHeroClip::Death; break;
	}
	UAnimSequenceBase* Sequence = HeroClip(Mesh, Clip);
	if (!Sequence)
	{
		Sequence = PickAnim(Anim, RigFor(Mesh));
	}
	// Deaths hold their last pose until the duel resets them. The hero blueprints
	// only have an upper-body slot, so a death there plays on the whole body
	// outside the blueprint (ResetToLocomotion puts the blueprint back).
	if (bHoldLastFrame && Sequence)
	{
		UAnimInstance* Anims = Mesh->GetAnimInstance();
		if (!Anims || SlotFor(Anims) != FName(TEXT("DefaultSlot")))
		{
			Mesh->PlayAnimation(Sequence, false);
			return;
		}
	}
	PlayClip(Mesh, Sequence, 1.f, bHoldLastFrame, Anim == EAnim::HitReact ? 1.2f : 0.f);
}

void PlayIntro(USkeletalMeshComponent* Mesh)
{
	if (Mesh && Mesh->ComponentHasTag(TEXT("CreatureLook"))) return;
	if (UAnimSequenceBase* Clip = HeroClip(Mesh, EHeroClip::Intro))
	{
		PlayClip(Mesh, Clip, 1.f, false, 2.5f);
	}
}

void ResetToLocomotion(USkeletalMeshComponent* Mesh)
{
	if (!Mesh || Mesh->ComponentHasTag(TEXT("CreatureLook")))
	{
		return;
	}
	if (Mesh->GetAnimationMode() == EAnimationMode::AnimationBlueprint)
	{
		// Release held deaths and any one-off, blending back into idle.
		if (UAnimInstance* Anims = Mesh->GetAnimInstance())
		{
			Anims->StopAllMontages(0.25f);
		}
		return;
	}
	const FParagonBody* Hero = ParagonFor(Mesh);
	UClass* AnimClass = (Hero && Hero->Abp) ? LoadObject<UClass>(nullptr, Hero->Abp, nullptr, LOAD_NoWarn | LOAD_Quiet) : nullptr;
	if (!AnimClass)
	{
		AnimClass = AnimBlueprintClass(RigFor(Mesh));
	}
	if (AnimClass)
	{
		Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
		Mesh->SetAnimInstanceClass(AnimClass);
	}
}

const TArray<FRaceInfo>& Races()
{
	// Cosmetic only. Placeholder bodies are the mannequin with different
	// proportions until real race models are in.
	static const TArray<FRaceInfo> All = {
		{ ERace::Human, TEXT("Human"), TEXT("Adaptable folk of the lowland towns."), EBody::Greystone, FVector(1.f, 1.f, 1.f), 0.f },
		{ ERace::Elf, TEXT("Elf"), TEXT("Tall, slender wanderers of the old forests."), EBody::Sparrow, FVector(1.f, 1.f, 1.04f), 0.f },
		{ ERace::Dwarf, TEXT("Dwarf"), TEXT("Short, broad and stubborn as the mountain."), EBody::Kwang, FVector(0.95f, 0.95f, 0.82f), 0.f },
		{ ERace::Ogre, TEXT("Ogre"), TEXT("Huge and heavy, with a temper to match."), EBody::Grux, FVector(0.8f, 0.8f, 0.8f), 0.f },
		{ ERace::Fairy, TEXT("Fairy"), TEXT("Tiny, quick and always hovering just off the ground."), EBody::Shinbi, FVector(0.8f, 0.8f, 0.8f), 45.f },
	};
	return All;
}

void ApplyRace(USkeletalMeshComponent* Mesh, ERace Race, float FeetZ)
{
	if (!Mesh)
	{
		return;
	}
	for (const FRaceInfo& Info : Races())
	{
		if (Info.Race == Race)
		{
			SetupMannequin(Mesh, Info.Body);
			Mesh->SetRelativeScale3D(Info.Scale);
			FVector Loc = Mesh->GetRelativeLocation();
			Loc.Z = FeetZ + Info.Hover;
			Mesh->SetRelativeLocation(Loc);
			return;
		}
	}
}

void ApplyBody(USkeletalMeshComponent* Mesh, EBody Body, float Scale, float FeetZ)
{
	if (!Mesh)
	{
		return;
	}
	SetupMannequin(Mesh, Body);
	Mesh->SetRelativeScale3D(FVector(Scale));
	FVector Loc = Mesh->GetRelativeLocation();
	Loc.Z = FeetZ;
	Mesh->SetRelativeLocation(Loc);
}

const TArray<FWeaponInfo>& Weapons()
{
	static const TArray<FWeaponInfo> All = {
		{ EWeapon::Common, TEXT("Common Wand"), TEXT("Plain wood with a glowing tip.") },
		{ EWeapon::Legendary, TEXT("Legendary Wand"), TEXT("Silver bands and a bright crystal. Looks only.") },
		{ EWeapon::Relic, TEXT("Relic Wand"), TEXT("Gold-wrapped, with a floating gem and sparks. Looks only.") },
	};
	return All;
}

UStaticMesh* ShapeMesh(EShape Shape)
{
	switch (Shape)
	{
	case EShape::Cube: return LoadCached<UStaticMesh>(TEXT("/Engine/BasicShapes/Cube.Cube"));
	case EShape::Cylinder: return LoadCached<UStaticMesh>(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	case EShape::Cone: return LoadCached<UStaticMesh>(TEXT("/Engine/BasicShapes/Cone.Cone"));
	default: return LoadCached<UStaticMesh>(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	}
}

UMaterialInterface* GlowMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	// Built in code so the prototype needs no material assets. This only works
	// in editor builds (how the prototype runs today); a packaged game will
	// need a real material asset with the same two parameters.
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanGlow"));
	Mat->BlendMode = BLEND_Additive;
	Mat->SetShadingModel(MSM_Unlit);
	Mat->TwoSided = true;
	// Used on instanced meshes (lamps, flames) and as an overlay on skinned
	// bodies (the white dragon frost sheen); without these flags those fall
	// back to the grey default material.
	Mat->bUsedWithInstancedStaticMeshes = true;
	Mat->bUsedWithSkeletalMesh = true;

	UMaterialExpressionVectorParameter* ColorParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
	ColorParam->ParameterName = TEXT("Color");
	ColorParam->DefaultValue = FLinearColor::White;
	UMaterialExpressionScalarParameter* StrengthParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
	StrengthParam->ParameterName = TEXT("Strength");
	StrengthParam->DefaultValue = 3.f;
	UMaterialExpressionMultiply* Mul = NewObject<UMaterialExpressionMultiply>(Mat);
	Mul->A.Connect(0, ColorParam);
	Mul->B.Connect(0, StrengthParam);

	for (UMaterialExpression* Expr : TArray<UMaterialExpression*>{ ColorParam, StrengthParam, Mul })
	{
		Expr->Material = Mat;
		Mat->GetExpressionCollection().AddExpression(Expr);
	}
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Mul);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	if (!Cached.IsValid())
	{
		UE_LOG(LogSnowman, Warning, TEXT("Glow material unavailable; effects use the plain shape material."));
	}
	return Cached.Get();
}

// Plain lit, solid color for skinned bodies (the white dragon's hide).
UMaterialInstanceDynamic* MakeSolidSkin(UObject* Outer, const FLinearColor& Color)
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (!Cached.IsValid() && !bTried)
	{
		bTried = true;
#if WITH_EDITOR
		UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanSolidSkin"));
		Mat->bUsedWithSkeletalMesh = true;
		UMaterialExpressionVectorParameter* ColorParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
		ColorParam->ParameterName = TEXT("Color");
		ColorParam->DefaultValue = FLinearColor::White;
		ColorParam->Material = Mat;
		Mat->GetExpressionCollection().AddExpression(ColorParam);
		Mat->GetEditorOnlyData()->BaseColor.Connect(0, ColorParam);
		Mat->GetEditorOnlyData()->Roughness.Constant = 0.55f;
		Mat->PreEditChange(nullptr);
		Mat->PostEditChange();
		Cached.Reset(Mat);
#endif
	}
	if (!Cached.IsValid())
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Cached.Get(), Outer);
	MID->SetVectorParameterValue(TEXT("Color"), Color);
	return MID;
}

UMaterialInstanceDynamic* MakeGlow(UObject* Outer, const FLinearColor& Color, float Strength)
{
	UMaterialInterface* Parent = GlowMaterial();
	if (!Parent)
	{
		Parent = LoadCached<UMaterialInterface>(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	}
	UMaterialInstanceDynamic* Mat = Parent ? UMaterialInstanceDynamic::Create(Parent, Outer) : nullptr;
	if (Mat)
	{
		Mat->SetVectorParameterValue(TEXT("Color"), Color);
		Mat->SetScalarParameterValue(TEXT("Strength"), Strength);
	}
	return Mat;
}

UMaterialInstanceDynamic* MakeSolid(UObject* Outer, const FLinearColor& Color)
{
	UMaterialInterface* Parent = LoadCached<UMaterialInterface>(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	UMaterialInstanceDynamic* Mat = Parent ? UMaterialInstanceDynamic::Create(Parent, Outer) : nullptr;
	if (Mat)
	{
		Mat->SetVectorParameterValue(TEXT("Color"), Color);
	}
	return Mat;
}

void SetGlow(UMaterialInstanceDynamic* Mat, float Strength)
{
	if (Mat)
	{
		Mat->SetScalarParameterValue(TEXT("Strength"), Strength);
	}
}

USceneComponent* AttachWeapon(USkeletalMeshComponent* Body, EWeapon Weapon, const FLinearColor& Glow)
{
	return SnowmanWeapons::Attach(Body, SnowmanWeapons::Default(EWeaponType::Wand, Weapon).Id, Glow);
}

USceneComponent* AttachWeapon(USkeletalMeshComponent* Body, const FString& WeaponId, const FLinearColor& Glow)
{
	return SnowmanWeapons::Attach(Body, WeaponId, Glow);
}

void AttachArmor(USkeletalMeshComponent* Body, int32 Slot, int32 Tier, const FLinearColor& Accent)
{
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	if (!Owner)
	{
		return;
	}
	const FName Tag(*FString::Printf(TEXT("SnowmanArmor%d"), Slot));
	TArray<USceneComponent*> Old;
	Owner->GetComponents<USceneComponent>(Old);
	for (USceneComponent* C : Old)
	{
		if (C->ComponentHasTag(Tag))
		{
			C->DestroyComponent();
		}
	}
	// Paragon bodies wear their own outfits; the shape pieces only fit the mannequin.
	if (Tier < 0 || RigFor(Body).IsSet())
	{
		return;
	}
	// Leather, steel, gold. Legendary and Relic pieces get a glowing trim.
	const FLinearColor Base = Tier == 0 ? FLinearColor(0.25f, 0.15f, 0.08f) : Tier == 1 ? FLinearColor(0.55f, 0.58f, 0.65f) : FLinearColor(0.85f, 0.6f, 0.15f);
	auto Piece = [&](FName Bone, EShape Shape, const FVector& Loc, const FVector& Scale, bool bTrim)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner);
		M->ComponentTags.Add(Tag);
		M->SetStaticMesh(ShapeMesh(Shape));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(!bTrim);
		M->SetupAttachment(Body, Bone);
		M->SetRelativeLocation(Loc);
		M->SetRelativeScale3D(Scale);
		M->SetMaterial(0, bTrim ? MakeGlow(M, Accent, Tier == 2 ? 8.f : 4.f) : MakeSolid(M, Base));
		M->RegisterComponent();
	};
	const bool bTrim = Tier > 0;
	// Unreal's mannequin bones point along +X on the left side and -X on the right.
	switch (Slot)
	{
	case 0: // hat
		Piece(TEXT("head"), EShape::Sphere, FVector(12.f, 2.f, 0.f), FVector(0.3f, 0.27f, 0.27f), false);
		Piece(TEXT("head"), EShape::Cylinder, FVector(5.f, 2.f, 0.f), FVector(0.36f, 0.36f, 0.03f) * FVector(1.f, 1.f, 1.f), false);
		if (bTrim) Piece(TEXT("head"), EShape::Cone, FVector(28.f, 2.f, 0.f), FVector(0.1f, 0.1f, 0.18f), true);
		break;
	case 1: // arms
		Piece(TEXT("lowerarm_l"), EShape::Sphere, FVector(14.f, 0.f, 0.f), FVector(0.3f, 0.12f, 0.12f), false);
		Piece(TEXT("lowerarm_r"), EShape::Sphere, FVector(-14.f, 0.f, 0.f), FVector(0.3f, 0.12f, 0.12f), false);
		Piece(TEXT("upperarm_l"), EShape::Sphere, FVector(2.f, 0.f, 0.f), FVector(0.17f, 0.16f, 0.16f), false);
		Piece(TEXT("upperarm_r"), EShape::Sphere, FVector(-2.f, 0.f, 0.f), FVector(0.17f, 0.16f, 0.16f), false);
		if (bTrim)
		{
			Piece(TEXT("lowerarm_l"), EShape::Sphere, FVector(24.f, 0.f, 0.f), FVector(0.05f, 0.13f, 0.13f), true);
			Piece(TEXT("lowerarm_r"), EShape::Sphere, FVector(-24.f, 0.f, 0.f), FVector(0.05f, 0.13f, 0.13f), true);
		}
		break;
	case 2: // chest
		Piece(TEXT("spine_03"), EShape::Sphere, FVector(4.f, -5.f, 0.f), FVector(0.36f, 0.32f, 0.38f), false);
		Piece(TEXT("spine_01"), EShape::Sphere, FVector(0.f, -4.f, 0.f), FVector(0.3f, 0.26f, 0.33f), false);
		if (bTrim) Piece(TEXT("spine_03"), EShape::Sphere, FVector(4.f, -18.f, 0.f), FVector(0.08f, 0.04f, 0.08f), true);
		break;
	default: // legs and boots
		Piece(TEXT("calf_l"), EShape::Sphere, FVector(20.f, 0.f, 0.f), FVector(0.42f, 0.14f, 0.14f), false);
		Piece(TEXT("calf_r"), EShape::Sphere, FVector(-20.f, 0.f, 0.f), FVector(0.42f, 0.14f, 0.14f), false);
		Piece(TEXT("thigh_l"), EShape::Sphere, FVector(22.f, 0.f, 0.f), FVector(0.45f, 0.18f, 0.18f), false);
		Piece(TEXT("thigh_r"), EShape::Sphere, FVector(-22.f, 0.f, 0.f), FVector(0.45f, 0.18f, 0.18f), false);
		Piece(TEXT("foot_l"), EShape::Sphere, FVector(4.f, 0.f, 0.f), FVector(0.24f, 0.14f, 0.14f), false);
		Piece(TEXT("foot_r"), EShape::Sphere, FVector(-4.f, 0.f, 0.f), FVector(0.24f, 0.14f, 0.14f), false);
		if (bTrim)
		{
			Piece(TEXT("calf_l"), EShape::Sphere, FVector(2.f, 0.f, 0.f), FVector(0.12f, 0.15f, 0.15f), true);
			Piece(TEXT("calf_r"), EShape::Sphere, FVector(-2.f, 0.f, 0.f), FVector(0.12f, 0.15f, 0.15f), true);
		}
		break;
	}
}

void PlayCast(USkeletalMeshComponent* Mesh, EWeapon Weapon, bool bBig, EWeaponType Type)
{
	if (!Mesh)
	{
		return;
	}
	// Heavy weapons (staff slam, gauntlet punch, sickle slash) swing the big
	// clip even on small cards, played faster and cut shorter.
	using SnowmanWeapons::ECastStyle;
	const ECastStyle Style = SnowmanWeapons::CastStyleFor(Type);
	const bool bHeavy = Style == ECastStyle::StaffSlam || Style == ECastStyle::Punch || Style == ECastStyle::Slash;
	if (bHeavy && !bBig)
	{
		if (UAnimSequenceBase* Heavy = HeroClip(Mesh, EHeroClip::CastBig))
		{
			PlayClip(Mesh, Heavy, 1.45f * SpellFx::SpellSpeed, false, 1.6f);
			return;
		}
	}
	// The hero's own ability clip: a big one (ultimate, R) for rank 5+ and
	// Legendary cards, a quick one (Q, primary) for the rest. Kept within the
	// spell's lead time, and slowed with the spells.
	UAnimSequenceBase* Clip = HeroClip(Mesh, bBig ? EHeroClip::CastBig : EHeroClip::CastSmall);
	float Rate = (bBig ? 1.f : 1.2f) * SpellFx::SpellSpeed;
	if (!Clip)
	{
		Clip = AnimByName(bBig ? TEXT("MM_ChargedAttack") : TEXT("MM_Attack_01"), RigFor(Mesh));
		Rate = (bBig ? 0.95f : 1.4f) * SpellFx::SpellSpeed;
	}
	PlayClip(Mesh, Clip, Rate, false, bBig ? 2.4f : 1.4f);
}

FLinearColor ElementColor(SnowmanDuel::Element E)
{
	using SnowmanDuel::Element;
	switch (E)
	{
	case Element::Fire: return FLinearColor(1.f, 0.35f, 0.05f);
	case Element::Storm: return FLinearColor(0.55f, 0.45f, 1.f);
	case Element::Nature: return FLinearColor(0.25f, 1.f, 0.35f);
	case Element::Stone: return FLinearColor(0.75f, 0.65f, 0.5f);
	default: return FLinearColor(0.8f, 0.85f, 1.f);
	}
}

void WarmEffects()
{
	for (const TCHAR* Path : { TEXT("/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion.SimpleExplosion"),
		TEXT("/Niagara/DefaultAssets/Templates/Systems/RadialBurst.RadialBurst") })
	{
		UNiagaraSystem* Sys = LoadCached<UNiagaraSystem>(Path);
#if WITH_EDITORONLY_DATA
		// Loading alone leaves the compile deferred until the first spell spawns
		// it, so it still compiled mid-duel: finish it here, at game start.
		if (Sys) Sys->WaitForCompilationComplete(false, false);
#endif
	}
}

void Burst(UWorld* World, const FVector& Where, const FLinearColor& Color, bool bBig, const FString& FloatingText)
{
	if (!World)
	{
		return;
	}
	const TCHAR* SystemPath = bBig
		? TEXT("/Niagara/DefaultAssets/Templates/Systems/SimpleExplosion.SimpleExplosion")
		: TEXT("/Niagara/DefaultAssets/Templates/Systems/RadialBurst.RadialBurst");
	if (UNiagaraSystem* System = LoadCached<UNiagaraSystem>(SystemPath))
	{
		if (UNiagaraComponent* Fx = UNiagaraFunctionLibrary::SpawnSystemAtLocation(World, System, Where, FRotator::ZeroRotator, FVector(bBig ? 1.f : 0.6f)))
		{
			Fx->SetVariableLinearColor(TEXT("User.Color"), Color);
		}
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AFxFlash* Flash = World->SpawnActor<AFxFlash>(Where, FRotator::ZeroRotator, Params))
	{
		Flash->Init(Color, bBig ? 60000.f : 20000.f, FloatingText, bBig ? 1.2f : 0.8f);
	}
}
}

AFxFlash::AFxFlash()
{
	PrimaryActorTick.bCanEverTick = true;

	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetAttenuationRadius(700.f);
	Light->SetCastShadows(false);
	RootComponent = Light;

	Number = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Number"));
	Number->SetupAttachment(Light);
	Number->SetHorizontalAlignment(EHTA_Center);
	Number->SetWorldSize(48.f);
	Number->SetRelativeLocation(FVector(0.f, 0.f, 30.f));
}

void AFxFlash::Init(const FLinearColor& Color, float Intensity, const FString& Text, float Life)
{
	Light->SetLightColor(Color);
	Light->SetIntensity(Intensity);
	StartIntensity = Intensity;
	Lifetime = Life;
	Number->SetText(FText::FromString(Text));
	Number->SetTextRenderColor(Color.ToFColor(true));
	Number->SetVisibility(!Text.IsEmpty());
}

void AFxFlash::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	const float T = FMath::Clamp(Age / Lifetime, 0.f, 1.f);
	Light->SetIntensity(StartIntensity * (1.f - T) * (1.f - T));
	Number->AddRelativeLocation(FVector(0.f, 0.f, 35.f * DeltaSeconds));

	// Keep the number facing the camera.
	if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
	{
		if (PC->PlayerCameraManager)
		{
			const FVector ToCam = PC->PlayerCameraManager->GetCameraLocation() - Number->GetComponentLocation();
			Number->SetWorldRotation(ToCam.Rotation());
		}
	}
	if (Age >= Lifetime)
	{
		Destroy();
	}
}

// ---------------------------------------------------------------------------
// Outfit variants (Paragon skins), for townsfolk and anyone else who should not
// all look alike. Each hero pack keeps its skins in <hero>/Skins/<Skin>/: some
// are whole meshes on the hero's skeleton, others only new materials.
namespace
{
struct FHeroLook
{
	FString Name;
	FSoftObjectPath Mesh;              // a skin mesh on the same skeleton, or empty
	TArray<FSoftObjectPath> Materials; // material-only skin
};

const TArray<FHeroLook>& LooksFor(const USkeletalMesh* Base)
{
	static TMap<FString, TArray<FHeroLook>> Cache;
	static const TArray<FHeroLook> None;
	if (!Base)
	{
		return None;
	}
	FString Dir = FPaths::GetPath(Base->GetPackage()->GetName()); // .../<Hero>/Meshes
	if (Dir.EndsWith(TEXT("/Meshes")))
	{
		Dir = FPaths::GetPath(Dir);
	}
	if (Dir.Contains(TEXT("/Skins/")))
	{
		Dir = Dir.Left(Dir.Find(TEXT("/Skins/")));
	}
	if (const TArray<FHeroLook>* Found = Cache.Find(Dir))
	{
		return *Found;
	}
	TArray<FHeroLook>& Looks = Cache.Add(Dir);
	const FString SkinRoot = Dir + TEXT("/Skins/");
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FAssetData> Assets;
	Registry.GetAssetsByPath(FName(*(Dir + TEXT("/Skins"))), Assets, true);
	const FString SkeletonPath = Base->GetSkeleton() ? Base->GetSkeleton()->GetPathName() : FString();
	TMap<FString, int32> BySkin;
	for (const FAssetData& A : Assets)
	{
		const FString Pkg = A.PackagePath.ToString();
		if (!Pkg.StartsWith(SkinRoot))
		{
			continue;
		}
		FString Skin = Pkg.Mid(SkinRoot.Len());
		Skin.Split(TEXT("/"), &Skin, nullptr);
		const bool bMesh = A.AssetClassPath == USkeletalMesh::StaticClass()->GetClassPathName();
		const bool bMat = A.AssetClassPath == UMaterialInstanceConstant::StaticClass()->GetClassPathName();
		if (!bMesh && !bMat)
		{
			continue;
		}
		if (bMesh)
		{
			// Only meshes the hero's anim blueprint can drive.
			const FString Skel = A.GetTagValueRef<FString>(FName(TEXT("Skeleton")));
			if (SkeletonPath.IsEmpty() || !Skel.Contains(SkeletonPath))
			{
				continue;
			}
		}
		int32* Idx = BySkin.Find(Skin);
		if (!Idx)
		{
			Idx = &BySkin.Add(Skin, Looks.Num());
			Looks.AddDefaulted_GetRef().Name = Skin;
		}
		FHeroLook& L = Looks[*Idx];
		if (bMesh)
		{
			if (L.Mesh.IsNull() || A.AssetName.ToString().Len() < L.Mesh.GetAssetName().Len())
			{
				L.Mesh = A.GetSoftObjectPath();
			}
		}
		else
		{
			L.Materials.Add(A.GetSoftObjectPath());
		}
	}
	Looks.RemoveAll([](const FHeroLook& L) { return L.Mesh.IsNull() && L.Materials.Num() == 0; });
	Looks.Sort([](const FHeroLook& A, const FHeroLook& B) { return A.Name < B.Name; });
	UE_LOG(LogSnowman, Log, TEXT("Looks: %d outfit variants under %s"), Looks.Num(), *SkinRoot);
	return Looks;
}

// Words of a material name, lower case, minus the usual prefixes.
TArray<FString> LookWords(const FString& Name)
{
	TArray<FString> Words;
	Name.ToLower().ParseIntoArray(Words, TEXT("_"));
	Words.RemoveAll([](const FString& W) { return W == TEXT("m") || W == TEXT("mi") || W == TEXT("mat") || W == TEXT("inst") || W == TEXT("mic"); });
	return Words;
}
}

namespace SnowmanVisuals
{
int32 NumLooks(const USkeletalMeshComponent* Mesh)
{
	return Mesh ? LooksFor(Cast<USkeletalMesh>(Mesh->GetSkinnedAsset())).Num() : 0;
}

void ApplyLook(USkeletalMeshComponent* Mesh, int32 Look)
{
	USkeletalMesh* Base = Mesh ? Cast<USkeletalMesh>(Mesh->GetSkinnedAsset()) : nullptr;
	if (!Base || Look <= 0)
	{
		return;
	}
	const TArray<FHeroLook>& Looks = LooksFor(Base);
	if (Looks.Num() == 0)
	{
		return;
	}
	const FHeroLook& L = Looks[(Look - 1) % Looks.Num()];
	if (!L.Mesh.IsNull())
	{
		USkeletalMesh* Skin = Cast<USkeletalMesh>(L.Mesh.TryLoad());
		if (Skin && Skin->GetSkeleton() == Base->GetSkeleton())
		{
			Mesh->SetSkeletalMesh(Skin, false);
			return;
		}
	}
	// Material-only skin: each slot takes the skin material with the same parent
	// whose name shares the most words with the slot's current material.
	TArray<UMaterialInstance*> Mats;
	for (const FSoftObjectPath& P : L.Materials)
	{
		if (UMaterialInstance* M = Cast<UMaterialInstance>(P.TryLoad()))
		{
			Mats.Add(M);
		}
	}
	int32 Swapped = 0;
	for (int32 Slot = 0; Slot < Mesh->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* Cur = Mesh->GetMaterial(Slot);
		if (!Cur)
		{
			continue;
		}
		const UMaterialInstance* CurInst = Cast<UMaterialInstance>(Cur);
		const UMaterialInterface* CurParent = CurInst ? CurInst->Parent.Get() : Cur;
		const TArray<FString> CurWords = LookWords(Cur->GetName());
		UMaterialInstance* Best = nullptr;
		int32 BestScore = 0;
		for (UMaterialInstance* M : Mats)
		{
			int32 Score = M->Parent.Get() == CurParent ? 100 : 0;
			for (const FString& W : LookWords(M->GetName()))
			{
				Score += CurWords.Contains(W) ? 10 : 0;
			}
			if (Score > BestScore)
			{
				BestScore = Score;
				Best = M;
			}
		}
		if (Best && BestScore >= 110)
		{
			Mesh->SetMaterial(Slot, Best);
			++Swapped;
		}
	}
	UE_LOG(LogSnowman, Verbose, TEXT("Look %s: %d slots swapped"), *L.Name, Swapped);
}
}

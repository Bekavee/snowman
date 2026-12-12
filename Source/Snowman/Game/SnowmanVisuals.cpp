#include "SnowmanVisuals.h"
#include "SpellFx.h"

#include "Animation/AnimInstance.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Animation/AnimSequenceBase.h"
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
	Cache.Add(Path, Loaded);
	return Loaded;
}

const TCHAR* KayKitRoot = TEXT("/Game/Characters/KayKit");
const FName KayKitPartTag(TEXT("SnowmanKayKitPart"));

// The KayKit character a component shows ("Knight", ...), or empty for the mannequin.
// KayKit bodies are <Name>_Body plus head/arm/leg parts that follow its pose.
FString KayKitName(const USkeletalMeshComponent* Mesh)
{
	const USkeletalMesh* Skel = Mesh ? Cast<USkeletalMesh>(Mesh->GetSkinnedAsset()) : nullptr;
	if (!Skel || !Skel->GetPathName().StartsWith(KayKitRoot))
	{
		return FString();
	}
	FString Name = Skel->GetName();
	Name.RemoveFromEnd(TEXT("_Body"));
	return Name;
}

// Epic's free Paragon heroes (Fab). Their packs live in /Game/Paragon*/ and the
// mannequin anims retargeted onto each one in /Game/Characters/Paragon/<Name>/.
const TCHAR* ParagonRoot = TEXT("/Game/Characters/Paragon");
struct FParagonBody
{
	SnowmanVisuals::EBody Body;
	const TCHAR* Name;
	const TCHAR* Mesh;
};
const FParagonBody ParagonBodies[] = {
	{ SnowmanVisuals::EBody::Greystone, TEXT("Greystone"), TEXT("/Game/ParagonGreystone/Characters/Heroes/Greystone/Meshes/Greystone.Greystone") },
	{ SnowmanVisuals::EBody::Countess, TEXT("Countess"), TEXT("/Game/ParagonCountess/Characters/Heroes/Countess/Meshes/SM_Countess.SM_Countess") },
	{ SnowmanVisuals::EBody::Kwang, TEXT("Kwang"), TEXT("/Game/ParagonKwang/Characters/Heroes/Kwang/Meshes/Kwang_GDC.Kwang_GDC") },
	{ SnowmanVisuals::EBody::Sparrow, TEXT("Sparrow"), TEXT("/Game/ParagonSparrow/Characters/Heroes/Sparrow/Meshes/Sparrow.Sparrow") },
	{ SnowmanVisuals::EBody::Shinbi, TEXT("Shinbi"), TEXT("/Game/ParagonShinbi/Characters/Heroes/Shinbi/Meshes/Shinbi.Shinbi") },
	{ SnowmanVisuals::EBody::Grux, TEXT("Grux"), TEXT("/Game/ParagonGrux/Characters/Heroes/Grux/Meshes/Grux.Grux") },
	{ SnowmanVisuals::EBody::Rampage, TEXT("Rampage"), TEXT("/Game/ParagonRampage/Characters/Heroes/Rampage/Meshes/Rampage.Rampage") },
	{ SnowmanVisuals::EBody::Minion, TEXT("Minion"), TEXT("/Game/ParagonMinions/Characters/Minions/Dusk_Minions/Meshes/Minion_Lane_Ranged_Dusk.Minion_Lane_Ranged_Dusk") },
};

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
	const FString KK = KayKitName(Mesh);
	if (!KK.IsEmpty())
	{
		return { FString::Printf(TEXT("%s/Anims/%s"), KayKitRoot, *KK), TEXT("_KK") };
	}
	const USkeletalMesh* Skel = Mesh ? Cast<USkeletalMesh>(Mesh->GetSkinnedAsset()) : nullptr;
	if (Skel)
	{
		const FString Path = Skel->GetPathName();
		for (const FParagonBody& P : ParagonBodies)
		{
			if (Path == P.Mesh)
			{
				return ParagonRig(P.Name);
			}
		}
	}
	return FRig();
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
void ClearKayKitParts(USkeletalMeshComponent* Mesh)
{
	AActor* Owner = Mesh ? Mesh->GetOwner() : nullptr;
	if (!Owner)
	{
		return;
	}
	TArray<USceneComponent*> Comps;
	Owner->GetComponents<USceneComponent>(Comps);
	for (USceneComponent* C : Comps)
	{
		if (C->ComponentHasTag(KayKitPartTag) && C->GetAttachParent() == Mesh)
		{
			C->DestroyComponent();
		}
	}
}

// How a weapon sits in the hand. Weapon parts are modeled with +Z as the long
// axis from the grip. Tunable from the command line for quick checks:
// -WeaponGrip=P/Y/R (degrees; FParse stops at commas).
FRotator WeaponGrip()
{
	static FRotator Grip = []()
	{
		FRotator R(0.f, 90.f, 0.f);
		FString Value;
		if (FParse::Value(FCommandLine::Get(), TEXT("WeaponGrip="), Value))
		{
			TArray<FString> P;
			Value.ParseIntoArray(P, TEXT("/"));
			if (P.Num() == 3)
			{
				R = FRotator(FCString::Atof(*P[0]), FCString::Atof(*P[1]), FCString::Atof(*P[2]));
			}
		}
		return R;
	}();
	return Grip;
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
	// The KayKit cartoon bodies are retired; old ids map onto Paragon heroes.
	switch (Body)
	{
	case EBody::Knight: Body = EBody::Greystone; break;
	case EBody::Barbarian: Body = EBody::Grux; break;
	case EBody::Mage: Body = EBody::Shinbi; break;
	case EBody::Rogue: Body = EBody::Sparrow; break;
	default: break;
	}
	const TCHAR* KKName = nullptr;
	ClearKayKitParts(Mesh);
	// The wanted hero first, then the closest heroes that are installed.
	const bool bBig = Body == EBody::Grux || Body == EBody::Rampage || Body == EBody::Kwang;
	const bool bSlight = Body == EBody::Sparrow || Body == EBody::Shinbi || Body == EBody::Countess;
	TArray<EBody, TInlineAllocator<5>> Order = { Body };
	if (bBig) Order.Append({ EBody::Grux, EBody::Rampage, EBody::Kwang, EBody::Greystone });
	else if (bSlight) Order.Append({ EBody::Sparrow, EBody::Shinbi, EBody::Countess, EBody::Greystone });
	else if (Body == EBody::Minion) Order.Append({ EBody::Countess, EBody::Grux });
	else if (Body != EBody::Manny && Body != EBody::Quinn) Order.Append({ EBody::Greystone, EBody::Kwang, EBody::Grux });
	for (EBody Want : Order)
	{
		for (const FParagonBody& P : ParagonBodies)
		{
			if (P.Body != Want)
			{
				continue;
			}
			USkeletalMesh* Skel = LoadObject<USkeletalMesh>(nullptr, P.Mesh, nullptr, LOAD_NoWarn | LOAD_Quiet);
			UClass* AnimClass = Skel ? AnimBlueprintClass(ParagonRig(P.Name)) : nullptr;
			if (Skel && AnimClass)
			{
				Mesh->SetSkeletalMesh(Skel);
				Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
				Mesh->SetAnimInstanceClass(AnimClass);
				return;
			}
		}
	}
	// No Paragon hero installed at all: the plain mannequin (never KayKit).
	if (bSlight)
	{
		Body = EBody::Quinn;
	}	if (KKName)
	{
		// KayKit Adventurers (CC0, Kay Lousberg), imported from glTF: one skeletal
		// mesh per body part, plus hats and capes as static meshes on their own bones.
		const FString Dir = FString::Printf(TEXT("%s/%s/%s"), KayKitRoot, KKName, KKName);
		auto SkelPath = [&](const TCHAR* Part) { return FString::Printf(TEXT("%s/SkeletalMeshes/%s_%s.%s_%s"), *Dir, KKName, Part, KKName, Part); };
		USkeletalMesh* Skel = LoadCached<USkeletalMesh>(SkelPath(TEXT("Body")));
		UClass* AnimClass = AnimBlueprintClass(FRig{ FString::Printf(TEXT("%s/Anims/%s"), KayKitRoot, KKName), TEXT("_KK") });
		AActor* Owner = Mesh->GetOwner();
		if (Skel && AnimClass && Owner)
		{
			Mesh->SetSkeletalMesh(Skel);
			Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			Mesh->SetAnimInstanceClass(AnimClass);
			for (const TCHAR* Part : { TEXT("Head"), TEXT("ArmLeft"), TEXT("ArmRight"), TEXT("LegLeft"), TEXT("LegRight") })
			{
				if (USkeletalMesh* PartMesh = LoadCached<USkeletalMesh>(SkelPath(Part)))
				{
					USkeletalMeshComponent* C = NewObject<USkeletalMeshComponent>(Owner);
					C->ComponentTags.Add(KayKitPartTag);
					C->SetSkeletalMesh(PartMesh);
					C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C->SetupAttachment(Mesh);
					C->RegisterComponent();
					C->SetLeaderPoseComponent(Mesh);
				}
			}
			for (const TCHAR* Piece : { TEXT("Helmet"), TEXT("Hat"), TEXT("Cape") })
			{
				const FString Name = FString::Printf(TEXT("%s_%s"), KKName, Piece);
				if (Mesh->GetBoneIndex(*Name) == INDEX_NONE)
				{
					continue;
				}
				const FString Path = FString::Printf(TEXT("%s/StaticMeshes/%s.%s"), *Dir, *Name, *Name);
				if (UStaticMesh* SM = LoadObject<UStaticMesh>(nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet))
				{
					UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Owner);
					C->ComponentTags.Add(KayKitPartTag);
					C->SetStaticMesh(SM);
					C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C->SetupAttachment(Mesh, *Name);
					C->RegisterComponent();
				}
			}
			return;
		}
		// Fall back to the mannequin if the KayKit assets aren't there.
		Body = (Body == EBody::Mage || Body == EBody::Rogue) ? EBody::Quinn : EBody::Manny;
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
	UAnimSequenceBase* Sequence = PickAnim(Anim, RigFor(Mesh));
	if (!Mesh || !Sequence)
	{
		return;
	}
	if (bHoldLastFrame)
	{
		// Deaths: play outside the anim blueprint so the last pose holds.
		Mesh->PlayAnimation(Sequence, false);
		return;
	}
	// ABP_Unarmed has a full-body DefaultSlot, so one-offs blend over locomotion.
	if (UAnimInstance* Anims = Mesh->GetAnimInstance())
	{
		// The attack clips carry root motion; ignore it so fighters stay on their spot.
		Anims->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
		Anims->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.12f, 0.2f, 1.f);
	}
}

void ResetToLocomotion(USkeletalMeshComponent* Mesh)
{
	if (Mesh && Mesh->GetAnimationMode() != EAnimationMode::AnimationBlueprint)
	{
		if (UClass* AnimClass = AnimBlueprintClass(RigFor(Mesh)))
		{
			Mesh->SetAnimationMode(EAnimationMode::AnimationBlueprint);
			Mesh->SetAnimInstanceClass(AnimClass);
		}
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
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	if (!Owner)
	{
		return nullptr;
	}
	static const FName WeaponTag(TEXT("SnowmanWeapon"));
	TArray<USceneComponent*> Old;
	Owner->GetComponents<USceneComponent>(Old);
	for (USceneComponent* C : Old)
	{
		if (C->ComponentHasTag(WeaponTag) && C->GetAttachParent() == Body)
		{
			TArray<USceneComponent*> Children;
			C->GetChildrenComponents(true, Children);
			for (USceneComponent* Child : Children)
			{
				Child->DestroyComponent();
			}
			C->DestroyComponent();
		}
	}

	USceneComponent* Root = NewObject<USceneComponent>(Owner);
	Root->ComponentTags.Add(WeaponTag);
	Root->SetupAttachment(Body, TEXT("hand_r"));
	Root->SetRelativeRotation(WeaponGrip());
	Root->RegisterComponent();

	auto Part = [&](EShape Shape, const FVector& Loc, const FVector& Scale, const FLinearColor& Color, float Strength)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner);
		M->SetStaticMesh(ShapeMesh(Shape));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->SetupAttachment(Root);
		M->SetRelativeLocation(Loc);
		M->SetRelativeScale3D(Scale);
		M->SetMaterial(0, MakeGlow(M, Color, Strength));
		M->RegisterComponent();
	};
	const FLinearColor Wood(0.16f, 0.08f, 0.03f);
	const FLinearColor Silver(0.6f, 0.65f, 0.75f);
	const FLinearColor Gold(1.f, 0.72f, 0.2f);
	float TipZ = 34.f;
	switch (Weapon)
	{
	case EWeapon::Common:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 12.f), FVector(0.025f, 0.025f, 0.42f), Wood, 0.6f);
		Part(EShape::Sphere, FVector(0.f, 0.f, 34.f), FVector(0.07f), Glow, 8.f);
		break;
	case EWeapon::Legendary:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 14.f), FVector(0.028f, 0.028f, 0.48f), Wood * 0.6f, 0.6f);
		Part(EShape::Cylinder, FVector(0.f, 0.f, 4.f), FVector(0.036f, 0.036f, 0.03f), Silver, 2.f);
		Part(EShape::Cylinder, FVector(0.f, 0.f, 24.f), FVector(0.036f, 0.036f, 0.03f), Silver, 2.f);
		Part(EShape::Cone, FVector(0.f, 0.f, 42.f), FVector(0.07f, 0.07f, 0.14f), Glow, 14.f);
		TipZ = 46.f;
		break;
	case EWeapon::Relic:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 14.f), FVector(0.03f, 0.03f, 0.5f), FLinearColor(0.05f, 0.03f, 0.06f), 0.6f);
		for (int32 i = 0; i < 4; ++i)
		{
			Part(EShape::Cylinder, FVector(0.f, 0.f, 0.f + i * 9.f), FVector(0.04f, 0.04f, 0.025f), Gold, 3.f);
		}
		Part(EShape::Cone, FVector(0.f, 0.f, 38.f), FVector(0.06f, 0.06f, 0.08f), Gold, 3.f);
		Part(EShape::Sphere, FVector(0.f, 0.f, 50.f), FVector(0.09f), Glow, 22.f);
		Part(EShape::Sphere, FVector(0.f, 0.f, 50.f), FVector(0.16f), Gold, 1.2f);
		TipZ = 50.f;
		break;
	}
	USceneComponent* Tip = NewObject<USceneComponent>(Owner);
	Tip->ComponentTags.Add(TEXT("SnowmanWeaponTip"));
	Tip->SetupAttachment(Root);
	Tip->SetRelativeLocation(FVector(0.f, 0.f, TipZ));
	Tip->RegisterComponent();
	return Tip;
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
	// KayKit and Paragon bodies wear their own outfits; the shape pieces only fit the mannequin.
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

void PlayCast(USkeletalMeshComponent* Mesh, EWeapon Weapon, bool bBig)
{
	UAnimInstance* Anims = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anims)
	{
		return;
	}
	// The attack clips carry root motion; ignore it so the caster stays in the circle.
	Anims->SetRootMotionMode(ERootMotionMode::IgnoreRootMotion);
	// Same for every wand: a quick flick, or a bigger two-handed cast for big spells.
	const TCHAR* Name = bBig ? TEXT("MM_ChargedAttack") : TEXT("MM_Attack_01");
	const float Rate = (bBig ? 0.95f : 1.4f) * SpellFx::SpellSpeed;
	if (UAnimSequenceBase* Sequence = AnimByName(Name, RigFor(Mesh)))
	{
		Anims->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.1f, 0.2f, Rate);
	}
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

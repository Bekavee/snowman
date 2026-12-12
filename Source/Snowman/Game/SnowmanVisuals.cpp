#include "SnowmanVisuals.h"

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

UClass* AnimBlueprintClass()
{
	return LoadCached<UClass>(FString::Printf(TEXT("%s/Anims/Unarmed/ABP_Unarmed.ABP_Unarmed_C"), MannequinRoot));
}

UAnimSequenceBase* PickAnim(SnowmanVisuals::EAnim Anim)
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
	const FString& Name = Names[FMath::RandRange(0, Names.Num() - 1)];
	const FString Asset = FPaths::GetBaseFilename(Name);
	return LoadCached<UAnimSequenceBase>(FString::Printf(TEXT("%s/%s.%s"), MannequinRoot, *Name, *Asset));
}

UAnimSequenceBase* AnimByName(const TCHAR* Name)
{
	const FString Path = FString::Printf(TEXT("Anims/Unarmed/Attack/%s"), Name);
	return LoadCached<UAnimSequenceBase>(FString::Printf(TEXT("%s/%s.%s"), MannequinRoot, *Path, Name));
}

// How a weapon sits in the hand. Weapon parts are modeled with +Z as the long
// axis from the grip. Tunable from the command line for quick checks:
// -WeaponGrip=P/Y/R (degrees; FParse stops at commas).
FRotator WeaponGrip()
{
	static FRotator Grip = []()
	{
		FRotator R(0.f, 0.f, -90.f);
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
	UAnimSequenceBase* Sequence = PickAnim(Anim);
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
		Anims->PlaySlotAnimationAsDynamicMontage(Sequence, TEXT("DefaultSlot"), 0.12f, 0.2f, 1.f);
	}
}

void ResetToLocomotion(USkeletalMeshComponent* Mesh)
{
	if (Mesh && Mesh->GetAnimationMode() != EAnimationMode::AnimationBlueprint)
	{
		if (UClass* AnimClass = AnimBlueprintClass())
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
		{ ERace::Human, TEXT("Human"), TEXT("Adaptable folk of the lowland towns."), EBody::Manny, FVector(1.f, 1.f, 1.f), 0.f },
		{ ERace::Elf, TEXT("Elf"), TEXT("Tall, slender wanderers of the old forests."), EBody::Quinn, FVector(0.92f, 0.92f, 1.1f), 0.f },
		{ ERace::Dwarf, TEXT("Dwarf"), TEXT("Short, broad and stubborn as the mountain."), EBody::Manny, FVector(1.25f, 1.25f, 0.72f), 0.f },
		{ ERace::Ogre, TEXT("Ogre"), TEXT("Huge and heavy, with a temper to match."), EBody::Manny, FVector(1.5f, 1.5f, 1.35f), 0.f },
		{ ERace::Fairy, TEXT("Fairy"), TEXT("Tiny, quick and always hovering just off the ground."), EBody::Quinn, FVector(0.55f, 0.55f, 0.55f), 45.f },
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

const TArray<FWeaponInfo>& Weapons()
{
	static const TArray<FWeaponInfo> All = {
		{ EWeapon::Staff, TEXT("Staff"), TEXT("Slow, heavy casts. Spells rise as a big orb, then fall on the target.") },
		{ EWeapon::Wand, TEXT("Wand"), TEXT("Quick flicks. Spells fly straight and fast.") },
		{ EWeapon::Blade, TEXT("Spellblade"), TEXT("Sweeping slashes. Spells race along the ground as a cutting wave.") },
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
	const FLinearColor Steel(0.5f, 0.55f, 0.62f);
	float TipZ = 0.f;
	switch (Weapon)
	{
	case EWeapon::Staff:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 45.f), FVector(0.05f, 0.05f, 1.75f), Wood, 0.6f);
		Part(EShape::Sphere, FVector(0.f, 0.f, 138.f), FVector(0.22f), Glow, 6.f);
		Part(EShape::Cone, FVector(0.f, 0.f, 122.f), FVector(0.14f, 0.14f, 0.18f), Steel, 0.8f);
		TipZ = 138.f;
		break;
	case EWeapon::Wand:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 12.f), FVector(0.025f, 0.025f, 0.42f), Wood, 0.6f);
		Part(EShape::Sphere, FVector(0.f, 0.f, 34.f), FVector(0.07f), Glow, 10.f);
		TipZ = 34.f;
		break;
	case EWeapon::Blade:
		Part(EShape::Cylinder, FVector(0.f, 0.f, 0.f), FVector(0.04f, 0.04f, 0.22f), Wood, 0.6f);
		Part(EShape::Cube, FVector(0.f, 0.f, 12.f), FVector(0.06f, 0.26f, 0.04f), Steel, 0.8f);
		Part(EShape::Cube, FVector(0.f, 0.f, 62.f), FVector(0.025f, 0.12f, 0.95f), Steel, 1.f);
		Part(EShape::Cube, FVector(0.f, 0.f, 62.f), FVector(0.03f, 0.05f, 0.9f), Glow, 5.f);
		TipZ = 110.f;
		break;
	}
	USceneComponent* Tip = NewObject<USceneComponent>(Owner);
	Tip->ComponentTags.Add(TEXT("SnowmanWeaponTip"));
	Tip->SetupAttachment(Root);
	Tip->SetRelativeLocation(FVector(0.f, 0.f, TipZ));
	Tip->RegisterComponent();
	return Tip;
}

void PlayCast(USkeletalMeshComponent* Mesh, EWeapon Weapon, bool bBig)
{
	UAnimInstance* Anims = Mesh ? Mesh->GetAnimInstance() : nullptr;
	if (!Anims)
	{
		return;
	}
	const TCHAR* Name = TEXT("MM_Attack_01");
	float Rate = 1.f;
	switch (Weapon)
	{
	case EWeapon::Staff:
		// Overhead slam for everything; big spells wind up slower.
		Name = TEXT("MM_ChargedAttack");
		Rate = bBig ? 0.85f : 1.25f;
		break;
	case EWeapon::Wand:
		// Fast flicks.
		Name = bBig ? TEXT("MM_Attack_03") : TEXT("MM_Attack_01");
		Rate = bBig ? 1.1f : 1.45f;
		break;
	case EWeapon::Blade:
		// Wide slashes.
		Name = bBig ? TEXT("MM_ChargedAttack") : (FMath::RandBool() ? TEXT("MM_Attack_02") : TEXT("MM_Attack_03"));
		Rate = bBig ? 1.f : 1.1f;
		break;
	}
	if (UAnimSequenceBase* Sequence = AnimByName(Name))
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

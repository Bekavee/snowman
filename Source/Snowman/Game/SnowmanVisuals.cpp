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

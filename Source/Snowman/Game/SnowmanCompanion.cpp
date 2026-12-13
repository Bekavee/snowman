#include "SnowmanCompanion.h"

#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "SnowmanPlayerController.h"

namespace
{
const TCHAR* MinionMesh = TEXT("/Game/ParagonMinions/Characters/Minions/Dusk_Minions/Meshes/Minion_Lane_Ranged_Dusk.Minion_Lane_Ranged_Dusk");
const TCHAR* MinionAnims = TEXT("/Game/ParagonMinions/Characters/Minions/Down_Minions/Animations/Ranged");
constexpr float MinionScale = 0.55f;          // about knee to hip height on the player
constexpr float MeshYaw = -90.f;       // Paragon meshes face +Y

// Best idle and run clip in the minion's anim folder, by name.
void FindClips(UAnimationAsset*& OutIdle, UAnimationAsset*& OutRun)
{
	IAssetRegistry& Reg = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Reg.ScanPathsSynchronous({ FString(MinionAnims) }, false);
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(MinionAnims));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(UAnimSequence::StaticClass()->GetClassPathName());
	TArray<FAssetData> Found;
	Reg.GetAssets(Filter, Found);
	int32 IdleBest = -1, RunBest = -1;
	for (const FAssetData& A : Found)
	{
		const FString N = A.AssetName.ToString();
		const int32 I = N.Contains(TEXT("Idle")) ? (N.Contains(TEXT("Combat")) ? 1 : 2) : -1;
		const int32 R = N.Contains(TEXT("Jog_Fwd")) || N.Contains(TEXT("Run_Fwd")) ? 3 : N.Contains(TEXT("Jog")) || N.Contains(TEXT("Run")) ? 2 : N.Contains(TEXT("Walk")) ? 1 : -1;
		if (I > IdleBest) { IdleBest = I; OutIdle = Cast<UAnimationAsset>(A.GetAsset()); }
		if (R > RunBest && !N.Contains(TEXT("Bwd")) && !N.Contains(TEXT("Left")) && !N.Contains(TEXT("Right"))) { RunBest = R; OutRun = Cast<UAnimationAsset>(A.GetAsset()); }
	}
}
}

ASnowmanCompanion::ASnowmanCompanion()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->bCastDynamicShadow = true;
}

void ASnowmanCompanion::BeginPlay()
{
	Super::BeginPlay();
	if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, MinionMesh, nullptr, LOAD_NoWarn | LOAD_Quiet))
	{
		Body->SetSkeletalMesh(Mesh);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("Companion: minion mesh missing (%s)"), MinionMesh);
		SetActorHiddenInGame(true);
		return;
	}
	Body->SetWorldScale3D(FVector(MinionScale));
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	UAnimationAsset* I = nullptr;
	UAnimationAsset* R = nullptr;
	FindClips(I, R);
	IdleAnim = I;
	RunAnim = R;
	if (IdleAnim) Body->PlayAnimation(IdleAnim, true);
	UE_LOG(LogTemp, Log, TEXT("Companion: minion follows the player (idle %s, run %s)"),
		IdleAnim ? *IdleAnim->GetName() : TEXT("none"), RunAnim ? *RunAnim->GetName() : TEXT("none"));
}

void ASnowmanCompanion::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	APawn* Hero = PC ? PC->GetPawn() : nullptr;
	if (!Hero)
	{
		return;
	}
	// Hidden during duels so it never stands in the circle.
	const ASnowmanPlayerController* SPC = Cast<ASnowmanPlayerController>(PC);
	const bool bDuel = SPC && SPC->IsInDuel();
	SetActorHiddenInGame(bDuel);
	if (bDuel)
	{
		return;
	}

	// Trot to a spot behind and to the left of the player.
	const FVector Fwd = Hero->GetActorForwardVector().GetSafeNormal2D();
	const FVector Right = FVector::CrossProduct(FVector::UpVector, Fwd);
	const FVector Goal = Hero->GetActorLocation() - Fwd * 160.f - Right * 110.f;
	FVector P = GetActorLocation();
	FVector To = Goal - P;
	To.Z = 0.f;
	const float Dist = To.Size();
	if (Dist > 4000.f || FMath::Abs(Goal.Z - P.Z) > 1500.f)
	{
		P = Goal;   // fell far behind (flying, portals): catch up at once
	}
	else if (Dist > 60.f)
	{
		const float Speed = FMath::Clamp(Dist * 3.f, 300.f, 2400.f);
		P += To.GetSafeNormal() * FMath::Min(Dist, Speed * DeltaSeconds);
		Yaw = FMath::FixedTurn(Yaw, To.Rotation().Yaw, 540.f * DeltaSeconds);
	}
	else
	{
		Yaw = FMath::FixedTurn(Yaw, Hero->GetActorRotation().Yaw, 180.f * DeltaSeconds);
	}

	// Feet on whatever is below (ground, street, cave floor).
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("CompanionFloor"), false, this);
	Params.AddIgnoredActor(Hero);
	const float HeroFeet = Hero->GetActorLocation().Z - 90.f;
	if (GetWorld()->LineTraceSingleByChannel(Hit, FVector(P.X, P.Y, HeroFeet + 300.f), FVector(P.X, P.Y, HeroFeet - 600.f), ECC_WorldStatic, Params))
	{
		P.Z = Hit.ImpactPoint.Z;
	}
	else
	{
		P.Z = HeroFeet;
	}
	SetActorLocationAndRotation(P, FRotator(0.f, Yaw + MeshYaw, 0.f));

	const bool bRun = Dist > 60.f;
	if (bRun != bRunning)
	{
		bRunning = bRun;
		if (UAnimationAsset* Clip = bRun && RunAnim ? RunAnim.Get() : IdleAnim.Get())
		{
			Body->PlayAnimation(Clip, true);
		}
	}
}

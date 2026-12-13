#include "NpcActor.h"

#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/Pawn.h"
#include "InteractionSystem.h"
#include "SnowmanPlayerController.h"

ANpcActor::ANpcActor()
{
	Reach = 300.f;
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);
	// Mannequins face +Y; turn them to face the actor's forward (+X).
	Body->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	MarkerLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("MarkerLight"));
	MarkerLight->SetupAttachment(Root);
	MarkerLight->SetRelativeLocation(FVector(0.f, 0.f, 250.f));
	MarkerLight->SetIntensity(2500.f);
	MarkerLight->SetAttenuationRadius(250.f);
	MarkerLight->SetCastShadows(false);

	NameTag->SetRelativeLocation(FVector(0.f, 0.f, 215.f));
	NameTag->SetWorldSize(24.f);
}

void ANpcActor::BeginPlay()
{
	Super::BeginPlay();
	if (Info.bCustomBody)
	{
		SnowmanVisuals::ApplyBody(Body, Info.Body, 1.f, 0.f);
		SnowmanVisuals::ApplyLook(Body, Info.Look);
		Body->SetRelativeScale3D(Info.BodyScale);
		NameTag->SetRelativeLocation(FVector(0.f, 0.f, 215.f * Info.BodyScale.Z));
	}
	else
	{
		SnowmanVisuals::ApplyRace(Body, Info.Race, 0.f);
	}
	if (Info.bWand)
	{
		SnowmanVisuals::AttachWeapon(Body, Info.Wand, IsTrainer() ? FLinearColor(0.5f, 0.75f, 1.f) : FLinearColor(1.f, 0.85f, 0.5f));
	}

	// A floating marker over their head: a spinning book-like block for trainers, a gem for others.
	Marker = NewObject<UStaticMeshComponent>(this);
	Marker->SetStaticMesh(SnowmanVisuals::ShapeMesh(IsTrainer() ? SnowmanVisuals::EShape::Cube : SnowmanVisuals::EShape::Sphere));
	Marker->SetupAttachment(Root);
	Marker->SetRelativeLocation(FVector(0.f, 0.f, 255.f));
	Marker->SetRelativeScale3D(IsTrainer() ? FVector(0.22f, 0.16f, 0.06f) : FVector(0.14f));
	const FLinearColor MarkColor = IsTrainer() ? FLinearColor(0.45f, 0.7f, 1.f) : FLinearColor(1.f, 0.85f, 0.3f);
	Marker->SetMaterial(0, SnowmanVisuals::MakeGlow(this, MarkColor, 3.f));
	Marker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Marker->SetCastShadow(false);
	Marker->RegisterComponent();
	MarkerLight->SetLightColor(MarkColor);
	TargetYaw = GetActorRotation().Yaw;
}

void ANpcActor::SetInfo(const FNpcInfo& InInfo)
{
	Info = InInfo;
	NameTag->SetText(FText::FromString(Info.Title.IsEmpty() ? Info.Name : FString::Printf(TEXT("%s\n<%s>"), *Info.Name, *Info.Title)));
	NameTag->SetTextRenderColor(IsTrainer() ? FColor(140, 200, 255) : FColor(255, 225, 140));
}

int32 ANpcActor::TakeGift()
{
	if (!HasGift())
	{
		return 0;
	}
	bGiftGiven = true;
	return Info.GiftGold;
}

FString ANpcActor::GetPrompt() const
{
	return FString::Printf(TEXT("Talk to %s"), *Info.Name);
}

void ANpcActor::Interact(ASnowmanPlayerController* User)
{
	if (FInteractor* Interactor = User ? User->GetInteractor() : nullptr)
	{
		if (const APawn* Pawn = User->GetPawn())
		{
			FaceToward(Pawn->GetActorLocation());
		}
		Interactor->OpenNpc(this);
	}
}

void ANpcActor::FaceToward(const FVector& Where)
{
	TargetYaw = (Where - GetActorLocation()).Rotation().Yaw;
	bTurning = true;
}

void ANpcActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Age += DeltaSeconds;
	if (Marker)
	{
		Marker->SetRelativeLocation(FVector(0.f, 0.f, 255.f + FMath::Sin(Age * 2.f) * 8.f));
		Marker->AddRelativeRotation(FRotator(0.f, 70.f * DeltaSeconds, 0.f));
	}
	if (bTurning)
	{
		FRotator R = GetActorRotation();
		R.Yaw = FMath::FixedTurn(R.Yaw, TargetYaw, 240.f * DeltaSeconds);
		SetActorRotation(R);
		bTurning = !FMath::IsNearlyEqual(FRotator::NormalizeAxis(R.Yaw - TargetYaw), 0.f, 0.5f);
	}
}

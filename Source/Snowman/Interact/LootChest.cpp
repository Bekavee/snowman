#include "LootChest.h"
#include "PlayerProfile.h"

#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "Looting.h"
#include "SnowmanVisuals.h"

ALootChest::ALootChest()
{
	Reach = 260.f;
	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Root);
	Glow->SetRelativeLocation(FVector(0.f, 0.f, 80.f));
	Glow->SetIntensity(0.f);
	Glow->SetAttenuationRadius(450.f);
	Glow->SetCastShadows(false);
	NameTag->SetRelativeLocation(FVector(0.f, 0.f, 130.f));
}

void ALootChest::SetKind(EChestKind InKind)
{
	Kind = InKind;
	if (bBuilt)
	{
		return;
	}
	NameTag->SetText(FText::FromString(ChestName()));
}

FString ALootChest::ChestName() const
{
	return Kind == EChestKind::Armory ? TEXT("Armory Chest (every armor piece)") : Kind == EChestKind::Ancient ? TEXT("Ancient Chest") : Kind == EChestKind::Gilded ? TEXT("Gilded Chest") : TEXT("Wooden Chest");
}

void ALootChest::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

void ALootChest::Build()
{
	using namespace SnowmanVisuals;
	bBuilt = true;
	const bool bAncient = Kind == EChestKind::Ancient || Kind == EChestKind::Armory;
	const bool bGilded = Kind == EChestKind::Gilded || bAncient;
	const FLinearColor Wood = bAncient ? FLinearColor(0.08f, 0.07f, 0.07f) : bGilded ? FLinearColor(0.35f, 0.08f, 0.06f) : FLinearColor(0.33f, 0.19f, 0.09f);
	const FLinearColor Trim = bAncient ? FLinearColor(1.f, 0.38f, 0.06f) : bGilded ? FLinearColor(1.f, 0.75f, 0.2f) : FLinearColor(0.45f, 0.45f, 0.5f);

	auto Part = [this](USceneComponent* Parent, const FVector& Loc, const FVector& Scale, UMaterialInterface* Mat, EShape Shape = EShape::Cube, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
		M->SetStaticMesh(ShapeMesh(Shape));
		M->SetupAttachment(Parent);
		M->SetRelativeLocationAndRotation(Loc, Rot);
		M->SetRelativeScale3D(Scale);
		M->SetMaterial(0, Mat);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->RegisterComponent();
		return M;
	};
	UMaterialInterface* WoodMat = MakeSolid(this, Wood);
	UMaterialInterface* TrimMat = bGilded ? static_cast<UMaterialInterface*>(MakeGlow(this, Trim, 1.2f)) : MakeSolid(this, Trim);

	// Body: 90 x 60 x 50 cm box with metal bands.
	Part(Root, FVector(0.f, 0.f, 25.f), FVector(0.9f, 0.6f, 0.5f), WoodMat);
	for (float X : { -35.f, 35.f })
	{
		Part(Root, FVector(X, 0.f, 25.f), FVector(0.06f, 0.62f, 0.52f), TrimMat);
	}
	// Lid on a hinge along the back edge.
	LidHinge = NewObject<USceneComponent>(this);
	LidHinge->SetupAttachment(Root);
	LidHinge->SetRelativeLocation(FVector(0.f, 30.f, 50.f));
	LidHinge->RegisterComponent();
	Part(LidHinge, FVector(0.f, -30.f, 10.f), FVector(0.9f, 0.6f, 0.2f), WoodMat);
	Part(LidHinge, FVector(0.f, -30.f, 20.f), FVector(0.3f, 0.3f, 0.9f), WoodMat, EShape::Cylinder, FRotator(0.f, 0.f, 90.f));
	for (float X : { -35.f, 35.f })
	{
		Part(LidHinge, FVector(X, -30.f, 12.f), FVector(0.06f, 0.62f, 0.24f), TrimMat);
	}
	// Lock plate on the front.
	Part(Root, FVector(0.f, -31.f, 45.f), FVector(0.12f, 0.03f, 0.14f), MakeGlow(this, Trim, 2.f));

	// Glow inside, shown when opened.
	Glow->SetLightColor(bGilded ? FLinearColor(1.f, 0.7f, 0.25f) : FLinearColor(1.f, 0.85f, 0.55f));
	NameTag->SetText(FText::FromString(ChestName()));
	NameTag->SetTextRenderColor(Trim.ToFColor(true));
}

FString ALootChest::GetPrompt() const
{
	return bOpened ? FString() : FString::Printf(TEXT("Open %s"), *ChestName());
}

void ALootChest::Interact(ASnowmanPlayerController* User)
{
	if (bOpened)
	{
		return;
	}
	bOpened = true;
	OpenTime = 0.f;
	NameTag->SetText(FText::FromString(ChestName() + TEXT(" (empty)")));
	NameTag->SetTextRenderColor(FColor(150, 150, 150));
}

void ALootChest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bOpened || !LidHinge)
	{
		return;
	}
	OpenTime += DeltaSeconds;
	// Lid swings back 110 degrees over half a second, light swells.
	const float T = FMath::Clamp(OpenTime / 0.5f, 0.f, 1.f);
	const float Ease = 1.f - FMath::Pow(1.f - T, 3.f);
	LidHinge->SetRelativeRotation(FRotator(0.f, 0.f, 110.f * Ease));
	Glow->SetIntensity(FMath::Max(0.f, 12000.f * FMath::Sin(FMath::Clamp(OpenTime / 2.5f, 0.f, 1.f) * PI)));
	if (!bSpilled && OpenTime > 0.35f)
	{
		bSpilled = true;
		std::mt19937 Rng(SnowmanInteract::NewSeed());
		const SnowmanLoot::Table& Table = Kind == EChestKind::Ancient ? SnowmanLoot::RelicTestChest() : Kind == EChestKind::Gilded ? SnowmanLoot::GildedChest() : SnowmanLoot::WoodenChest();
		std::vector<SnowmanLoot::Drop> Drops = SnowmanLoot::Roll(Table, Rng);
		if (Kind == EChestKind::Armory)
		{
			// Every armor piece in the game, to look them all over (Branden).
			Drops.clear();
			for (const FGearItem& G : GearCatalog())
			{
				SnowmanLoot::Drop D;
				D.What = SnowmanLoot::Drop::Kind::Gear;
				D.Id = TCHAR_TO_UTF8(*G.Id);
				D.Rank = G.Tier == EGearTier::Relic ? SnowmanLoot::Tier::Relic : G.Tier == EGearTier::Legendary ? SnowmanLoot::Tier::Legendary : SnowmanLoot::Tier::Common;
				Drops.push_back(D);
			}
		}
		SnowmanVisuals::Burst(GetWorld(), GetActorLocation() + FVector(0.f, 0.f, 60.f), Kind == EChestKind::Gilded ? FLinearColor(1.f, 0.7f, 0.2f) : FLinearColor(1.f, 0.9f, 0.6f), true);
		SnowmanInteract::SpillLoot(GetWorld(), GetActorLocation(), Drops, Kind == EChestKind::Armory ? 520.f : 200.f);
	}
}

#include "EncounterActor.h"

#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "SnowmanPlayerController.h"
#include "SnowmanVisuals.h"
#include "EngineUtils.h"
#include "SnowmanWeather.h"
#include "SpellFx.h"
#include "Animation/AnimSequence.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace
{
// Fighter sockets: 5 per side on an arc around the ring center (the actor).
// Players on the near side (-X), enemies on the far side (+X).
constexpr float SocketRadius = 620.f;
constexpr float SocketAngles[5] = { -52.f, -26.f, 0.f, 26.f, 52.f };
constexpr int32 PlayerSocket = 4;                  // sockets fill right to left (as seen from the camera); you take the first
constexpr int32 EnemySockets[2] = { 0, 1 };        // enemies stand diagonally across from you (far left)
FVector SocketPos(bool bEnemy, int32 Index)
{
	const float A = FMath::DegreesToRadians((bEnemy ? 0.f : 180.f) + SocketAngles[Index] * (bEnemy ? 1.f : -1.f));
	return FVector(FMath::Cos(A) * SocketRadius, FMath::Sin(A) * SocketRadius, 0.f);
}
}

AEncounterActor::AEncounterActor()
{
	PrimaryActorTick.bCanEverTick = true;

	Ring = CreateDefaultSubobject<USphereComponent>(TEXT("Ring"));
	Ring->InitSphereRadius(900.f); // the circle's size; no longer the trigger
	Ring->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Ring->SetGenerateOverlapEvents(false);
	RootComponent = Ring;

	// Walking into the enemies starts the fight: a small zone around them, not
	// the whole (hidden) circle.
	Aggro = CreateDefaultSubobject<USphereComponent>(TEXT("Aggro"));
	Aggro->SetupAttachment(Ring);
	Aggro->InitSphereRadius(AggroRadius);
	Aggro->SetRelativeLocation((SocketPos(true, EnemySockets[0]) + SocketPos(true, EnemySockets[1])) * 0.5f + FVector(0.f, 0.f, 90.f));
	Aggro->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Aggro->SetGenerateOverlapEvents(true);

	auto MakeFigure = [this](const TCHAR* Name, int32 Socket) -> USkeletalMeshComponent*
	{
		USkeletalMeshComponent* Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(Name);
		Mesh->SetupAttachment(Ring);
		// Mannequins face +Y; turn each one to face the ring's center.
		const FVector P = SocketPos(true, Socket);
		Mesh->SetRelativeLocationAndRotation(P, FRotator(0.f, (-P).Rotation().Yaw - 90.f, 0.f));
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		return Mesh;
	};
	BruteBody = MakeFigure(TEXT("BruteBody"), EnemySockets[0]);
	CallerBody = MakeFigure(TEXT("CallerBody"), EnemySockets[1]);

	auto MakeGlow = [this](const TCHAR* Name, USkeletalMeshComponent* Figure) -> UPointLightComponent*
	{
		UPointLightComponent* Glow = CreateDefaultSubobject<UPointLightComponent>(Name);
		Glow->SetupAttachment(Figure);
		Glow->SetRelativeLocation(FVector(0.f, 0.f, 120.f));
		Glow->SetIntensity(2500.f);
		Glow->SetAttenuationRadius(260.f);
		Glow->SetCastShadows(false);
		Glow->SetVolumetricScatteringIntensity(0.2f);
		return Glow;
	};
	BruteGlow = MakeGlow(TEXT("BruteGlow"), BruteBody);
	CallerGlow = MakeGlow(TEXT("CallerGlow"), CallerBody);

	// Soft overhead light so night duels stay readable. Off until a duel starts.
	ArenaLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("ArenaLight"));
	ArenaLight->SetupAttachment(Ring);
	ArenaLight->SetRelativeLocation(FVector(0.f, 0.f, 900.f));
	ArenaLight->SetIntensityUnits(ELightUnits::Candelas);
	ArenaLight->SetIntensity(0.f);
	ArenaLight->SetAttenuationRadius(2200.f);
	ArenaLight->SetSourceRadius(300.f);
	ArenaLight->SetLightColor(FLinearColor(1.f, 0.93f, 0.82f));
	ArenaLight->SetCastShadows(false);
	ArenaLight->SetVolumetricScatteringIntensity(0.f);

	// Fill light from the camera side, so the enemies' faces (they face the
	// center, toward the camera) are lit and not silhouettes.
	FillLight = CreateDefaultSubobject<UPointLightComponent>(TEXT("FillLight"));
	FillLight->SetupAttachment(Ring);
	FillLight->SetRelativeLocation(FVector(-800.f, 0.f, 700.f));
	FillLight->SetIntensityUnits(ELightUnits::Candelas);
	FillLight->SetIntensity(0.f);
	FillLight->SetAttenuationRadius(3200.f);
	FillLight->SetSourceRadius(200.f);
	FillLight->SetLightColor(FLinearColor(0.85f, 0.9f, 1.f));
	FillLight->SetCastShadows(false);
	FillLight->SetVolumetricScatteringIntensity(0.f);


	Label = CreateDefaultSubobject<UTextRenderComponent>(TEXT("Label"));
	Label->SetupAttachment(Ring);
	Label->SetRelativeLocation(FVector(SocketRadius, 0.f, 330.f));
	Label->SetRelativeRotation(FRotator(0.f, 180.f, 0.f));
	Label->SetHorizontalAlignment(EHTA_Center);
	Label->SetWorldSize(32.f);
	Label->SetTextRenderColor(FColor(200, 230, 255));
	Label->SetText(FText::FromString(TEXT("Rimeborn Brute + Hollow Stormcaller")));
}

void AEncounterActor::BeginPlay()
{
	Super::BeginPlay();
	// Wyvern Peak holds one fight only: the white dragon (Branden, 2026-12-13).
	if (Theme == ETheme::Peak && !ActorHasTag(TEXT("WhiteDragon")) && !IsUnderground())
	{
		Destroy();
		return;
	}

	// Stand on the floor, wherever we were spawned (hills included). If the spot is
	// too uneven (ZoneLife and others spawn us directly), slide to the flattest
	// nearby spot so half the circle doesn't sink under a rising slope.
	SetActorLocation(GroundAt(GetWorld(), GetActorLocation(), this));
	{
		const FVector Fwd = GetActorForwardVector();
		float Best = Unevenness(GetWorld(), GetActorLocation(), Fwd);
		if (Best > 120.f)
		{
			FVector BestLoc = GetActorLocation();
			// Stay close: a big jump can carry the circle away from the fight the
			// player just walked into. Draping handles the rest of the slope.
			for (float Dist : { 500.f, 1000.f })
			{
				for (int32 i = 0; i < 8; ++i)
				{
					const float A = FMath::DegreesToRadians(45.f * i);
					const FVector Try = GroundAt(GetWorld(), GetActorLocation() + FVector(FMath::Cos(A), FMath::Sin(A), 0.f) * Dist, this);
					if (FMath::Abs(Try.Z - GetActorLocation().Z) > 300.f) continue;
					const float U = Unevenness(GetWorld(), Try, Fwd);
					if (U < Best) { Best = U; BestLoc = Try; }
				}
				if (Best <= 60.f) break;
			}
			SetActorLocation(BestLoc);
		}
	}

	// Bodies come from the Paragon heroes, picked from the spot so an encounter
	// always looks the same, by the zone's theme (GetTheme; underground is Demon).
	// Sevarog, Khaimera and Morigesh aren't installed yet: once they are, they
	// join Demon/Haunted. Until then each theme uses the closest installed heroes.
	using SnowmanVisuals::EBody;
	const FVector Spot = GetActorLocation();
	const uint32 Seed = GetTypeHash(FIntVector(FMath::FloorToInt(Spot.X / 100.f), FMath::FloorToInt(Spot.Y / 100.f), FMath::FloorToInt(Spot.Z / 100.f)));
	const ETheme Zone = GetTheme();
	auto Pick = [Seed](std::initializer_list<EBody> Pool, uint32 Salt) { return Pool.begin()[(Seed / Salt) % Pool.size()]; };
	EBody Brute = EBody::Rampage;
	EBody Caller = EBody::Minion;
	FLinearColor ZoneGlow = FLinearColor::Transparent; // transparent: element colors
	switch (Zone)
	{
	case ETheme::Demon:   // hellish beasts and the vampire witch, ember light
		Brute = Pick({ EBody::Rampage, EBody::Grux }, 1);
		Caller = EBody::Countess;   // no robot minions in hell (Branden)
		ZoneGlow = FLinearColor(1.f, 0.22f, 0.04f);
		break;
	case ETheme::Haunted: // ghouls and wraiths: the dusk minion and the Countess, sickly green light
		Brute = Pick({ EBody::Minion, EBody::Grux }, 1);
		Caller = EBody::Countess;
		ZoneGlow = FLinearColor(0.35f, 1.f, 0.55f);
		break;
	case ETheme::Bright:  // Sunmeadow: chimeras, unicorn knights and leprechaun tricksters
		// No unicorn or leprechaun models are installed: Rampage or Grux stand in
		// for the chimera, the shining Greystone for the unicorn knight, and a
		// small Minion (scaled down below) or Sparrow for the trickster.
		Brute = Pick({ EBody::Rampage, EBody::Grux, EBody::Greystone }, 1);
		Caller = Pick({ EBody::Minion, EBody::Sparrow }, 7);
		ZoneGlow = FLinearColor(1.f, 0.85f, 0.45f);
		break;
	case ETheme::Peak:    // the wyvern peak: Rampage or Grux as the boss, icy light
		Brute = Pick({ EBody::Rampage, EBody::Grux }, 1);
		Caller = Pick({ EBody::Kwang, EBody::Greystone }, 7);
		ZoneGlow = FLinearColor(0.55f, 0.8f, 1.f);
		break;
	case ETheme::Desert:  // mummies, sand wraiths and the scorpion queen, sandy light
		// Closest installed looks: the armored dusk Minion as the mummy, Rampage as
		// the scorpion-like beast, the hooded Countess or Shinbi as the sand wraith.
		Brute = Pick({ EBody::Minion, EBody::Rampage }, 1);
		Caller = Pick({ EBody::Countess, EBody::Shinbi }, 7);
		ZoneGlow = FLinearColor(1.f, 0.7f, 0.3f);
		break;
	case ETheme::Fae:     // Fairy Glade: thorn dryads, wild sprites and moth-winged fae
		// Closest installed looks: Grux or the Minion as the bark-skinned dryad,
		// Shinbi or Sparrow as the sprite; each is lit in its own color below.
		Brute = Pick({ EBody::Grux, EBody::Minion }, 1);
		Caller = Pick({ EBody::Shinbi, EBody::Sparrow }, 7);
		ZoneGlow = FLinearColor(0.75f, 0.35f, 1.f);
		if (ActorHasTag(TEXT("FaeBoss")))
		{
			// The Fae Queen's hall: the Countess as the evil queen, towering, with
			// Shinbi as her blighted handmaiden.
			Brute = EBody::Countess;
			Caller = EBody::Shinbi;
		}
		break;
	default:              // Wilds: the normal pool
		Brute = Pick({ EBody::Rampage, EBody::Grux, EBody::Kwang, EBody::Greystone }, 1);
		Caller = Pick({ EBody::Minion, EBody::Sparrow, EBody::Shinbi }, 7);
		break;
	}
	// Rampage and Grux are huge; the others stand at about player size.
	auto BruteScale = [](EBody B) { return (B == EBody::Rampage || B == EBody::Grux) ? 0.75f : 0.95f; };
	// The temple and lair bosses stand about 1.4x bigger.
	// Fairy cage guards about 1.15x.
	// (Boss size now comes from EnemyScale; only cage guards get a small bump.)
	const float BossScale = ActorHasTag(TEXT("CageGuard")) ? 1.15f : 1.f;
	SnowmanVisuals::ApplyBody(BruteBody, Brute, BruteScale(Brute) * BossScale, 0.f);
	// In Sunmeadow the Minion is the leprechaun-like trickster: knee-high.
	const float CallerSize = Caller == EBody::Minion ? (Zone == ETheme::Bright ? 0.7f : 1.1f) : 1.f;
	SnowmanVisuals::ApplyBody(CallerBody, Caller, CallerSize * BossScale, 0.f);
	// Monster size on top of the body's own scale: brutes about 2x the player,
	// casters 1.5x, bosses up to 2.8x, fairy sprites small (see EnemyScale).
	if (BruteBody) BruteBody->SetRelativeScale3D(BruteBody->GetRelativeScale3D() * SnowmanVisuals::DuelBodyScale * EnemyScale(0));
	if (CallerBody) CallerBody->SetRelativeScale3D(CallerBody->GetRelativeScale3D() * SnowmanVisuals::DuelBodyScale * EnemyScale(1));
	// Each enemy's feet on the ground under it so nobody floats or sinks on a
	// slope (after ApplyBody, which resets the height).
	for (USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
	{
		if (!Body) continue;
		const FVector Feet = GroundAt(GetWorld(), Body->GetComponentLocation(), this);
		FVector Rel = Body->GetRelativeLocation();
		Rel.Z = FMath::Clamp(Feet.Z - GetActorLocation().Z, -250.f, 250.f);
		Body->SetRelativeLocation(Rel);
	}
	// Wyvern Peak boss: the brute becomes a pale white drake hovering over the
	// ring, frost sheen on top of the Ashwing mesh.
	if (ActorHasTag(TEXT("WhiteDragon")) && BruteBody)
	{
		if (USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DragonMeshPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			BruteBody->SetSkeletalMesh(Mesh);
			BruteBody->SetRelativeScale3D(FVector(1.4f));   // about a 15 m wingspan
			FRotator Rot = BruteBody->GetRelativeRotation();
			Rot.Yaw += SpellFx::DragonMeshYaw;
			BruteBody->SetRelativeRotation(Rot);
			if (UAnimSequence* Loop = LoadObject<UAnimSequence>(nullptr, SpellFx::DragonFlyPath, nullptr, LOAD_NoWarn | LOAD_Quiet))
			{
				BruteBody->SetAnimationMode(EAnimationMode::AnimationSingleNode);
				BruteBody->PlayAnimation(Loop, true);
			}
			// Solid pale hide (an additive overlay made it see-through).
			if (UMaterialInstanceDynamic* Hide = SnowmanVisuals::MakeSolidSkin(this, FLinearColor(0.82f, 0.88f, 0.95f)))
			{
				for (int32 m = 0; m < BruteBody->GetNumMaterials(); ++m)
				{
					BruteBody->SetMaterial(m, Hide);
				}
			}
			BruteBody->SetOverlayMaterial(nullptr);
			BruteBody->AddRelativeLocation(FVector(0.f, 0.f, 300.f));
		}
		// Nothing else in this ring: no second fighter.
		if (CallerBody)
		{
			CallerBody->SetVisibility(false, true);
		}
		if (CallerGlow)
		{
			CallerGlow->SetVisibility(false);
		}
	}
	const bool bZoneGlow = ZoneGlow.A > 0.f;
	BruteGlow->SetLightColor(bZoneGlow ? ZoneGlow : SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone));
	CallerGlow->SetLightColor(bZoneGlow ? ZoneGlow : SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm));
	if (Zone == ETheme::Bright)
	{
		// Chimera in fiery amber, the trickster in clover green.
		BruteGlow->SetLightColor(FLinearColor(1.f, 0.6f, 0.25f));
		CallerGlow->SetLightColor(FLinearColor(0.35f, 1.f, 0.35f));
	}
	if (Zone == ETheme::Fae)
	{
		// Bark-brown warm light on the dryad, green or violet on the sprite.
		BruteGlow->SetLightColor(FLinearColor(0.85f, 0.5f, 0.2f));
		CallerGlow->SetLightColor((Seed & 1) ? FLinearColor(0.3f, 1.f, 0.45f) : FLinearColor(0.75f, 0.35f, 1.f));
	}
	// The Fae Queen glows a poisonous violet.
	if (ActorHasTag(TEXT("FaeBoss")))
	{
		for (USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
		{
			if (Body) Body->SetOverlayMaterial(SnowmanVisuals::MakeGlow(this, FLinearColor(0.7f, 0.15f, 1.f), 0.45f));
		}
	}
	// Hell demons burn from within: an ember sheen over the body.
	if (GetTheme() == ETheme::Demon && !bHasLook)
	{
		for (USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
		{
			if (Body) Body->SetOverlayMaterial(SnowmanVisuals::MakeGlow(this, FLinearColor(1.f, 0.28f, 0.05f), 0.35f));
		}
	}
	if (bHasLook)
	{
		ApplyCreatureLook();
	}
	else
	{
		SnowmanVisuals::AttachWeapon(BruteBody, GetWeapon(0), SnowmanVisuals::ElementColor(SnowmanDuel::Element::Stone));
		SnowmanVisuals::AttachWeapon(CallerBody, GetWeapon(1), SnowmanVisuals::ElementColor(SnowmanDuel::Element::Storm));
	}
	// The circle is built only when a fight starts here and torn down after, so
	// the dozens of idle encounters in the world cost nothing to draw.

	Aggro->OnComponentBeginOverlap.AddDynamic(this, &AEncounterActor::OnRingOverlap);
	Aggro->OnComponentEndOverlap.AddDynamic(this, &AEncounterActor::OnRingEndOverlap);
	// Cheap when far: ~130 rings sit around the world. Bodies only animate when
	// on screen (at a reduced rate further out) and vanish past 150 m, and so
	// do their glow lights and nameplate.
	for (USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
	{
		if (!Body) continue;
		Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
		Body->bEnableUpdateRateOptimizations = true;
		Body->SetCachedMaxDrawDistance(15000.f);
	}
	for (UPointLightComponent* L : { BruteGlow.Get(), CallerGlow.Get() })
	{
		if (L) L->SetMaxDrawDistance(12000.f);
	}
	if (Label) Label->SetCachedMaxDrawDistance(12000.f);
	// The nameplate over the pair shows who you'll actually fight (the same
	// names the duel uses), not the old placeholder pair.
	if (Label)
	{
		const TArray<SnowmanDuel::Combatant> Foes = MakeEnemies();
		FString Names;
		for (const SnowmanDuel::Combatant& F : Foes)
		{
			Names += (Names.IsEmpty() ? TEXT("") : TEXT(" + ")) + FString(UTF8_TO_TCHAR(F.Name.c_str()));
		}
		Label->SetText(FText::FromString(Names));
	}
	// The circle stays hidden until a duel starts here.
	CircleGlow = 0.f;
	CircleTarget = 0.f;
}

void AEncounterActor::SetCreatureLook(const USkeletalMeshComponent* From, float InMeshYaw, UAnimationAsset* InIdle)
{
	if (!From)
	{
		return;
	}
	// Shape add-ons under the body (lizards and shrines are built from these;
	// leprechaun hats, island monster auras), frozen in their current pose.
	LookParts.Reset();
	LookSkins.Reset();
	TArray<USceneComponent*> Attached;
	From->GetChildrenComponents(true, Attached);
	for (USceneComponent* C : Attached)
	{
		if (const USkeletalMeshComponent* SK = Cast<USkeletalMeshComponent>(C))
		{
			if (SK->GetSkeletalMeshAsset() && SK->IsVisible())
			{
				FLookSkin Skin;
				Skin.Mesh = SK->GetSkeletalMeshAsset();
				for (int32 m = 0; m < SK->GetNumMaterials(); ++m)
				{
					Skin.Materials.Add(SK->GetMaterial(m));
				}
				Skin.Rel = SK->GetComponentTransform().GetRelativeTransform(From->GetComponentTransform());
				LookSkins.Add(Skin);
			}
			continue;
		}
		const UStaticMeshComponent* SM = Cast<UStaticMeshComponent>(C);
		if (!SM || !SM->GetStaticMesh() || !SM->IsVisible())
		{
			continue;
		}
		FLookPart Part;
		Part.Mesh = SM->GetStaticMesh();
		for (int32 m = 0; m < SM->GetNumMaterials(); ++m)
		{
			Part.Materials.Add(SM->GetMaterial(m));
		}
		Part.Rel = SM->GetComponentTransform().GetRelativeTransform(From->GetComponentTransform());
		LookParts.Add(Part);
	}
	bHasLook = From->GetSkeletalMeshAsset() != nullptr || LookParts.Num() > 0 || LookSkins.Num() > 0;
	if (!bHasLook)
	{
		return;
	}
	LookMesh = From->GetSkeletalMeshAsset();
	LookMaterials.Reset();
	for (int32 i = 0; i < From->GetNumMaterials(); ++i)
	{
		LookMaterials.Add(From->GetMaterial(i));
	}
	LookOverlay = From->GetOverlayMaterial();
	LookIdle = InIdle;
	LookScale = From->GetComponentScale().X;
	LookYaw = InMeshYaw;
}

void AEncounterActor::ApplyCreatureLook()
{
	for (int32 i = 0; i < 2; ++i)
	{
		USkeletalMeshComponent* Body = i == 0 ? BruteBody.Get() : CallerBody.Get();
		if (!Body)
		{
			continue;
		}
		Body->SetAnimInstanceClass(nullptr);
		Body->SetSkeletalMesh(LookMesh);
		for (int32 m = 0; m < LookMaterials.Num(); ++m)
		{
			Body->SetMaterial(m, LookMaterials[m]);
		}
		Body->SetOverlayMaterial(LookOverlay);
		Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
		if (LookIdle)
		{
			Body->PlayAnimation(LookIdle, true);
		}
		Body->ComponentTags.AddUnique(TEXT("CreatureLook"));
		for (const FLookSkin& K : LookSkins)
		{
			USkeletalMeshComponent* Piece = NewObject<USkeletalMeshComponent>(this);
			Piece->SetSkeletalMesh(K.Mesh);
			for (int32 m = 0; m < K.Materials.Num(); ++m)
			{
				Piece->SetMaterial(m, K.Materials[m]);
			}
			Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Piece->SetupAttachment(Body);
			Piece->SetRelativeTransform(K.Rel);
			Piece->ComponentTags.AddUnique(TEXT("CreatureLook"));
			Piece->RegisterComponent();
			Piece->SetLeaderPoseComponent(Body);
		}
		for (const FLookPart& P : LookParts)
		{
			UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
			M->SetStaticMesh(P.Mesh);
			for (int32 m = 0; m < P.Materials.Num(); ++m)
			{
				M->SetMaterial(m, P.Materials[m]);
			}
			M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			M->SetupAttachment(Body);
			M->SetRelativeTransform(P.Rel);
			M->RegisterComponent();
		}
		// Same size as the creature that charged you; its packmate a bit smaller.
		Body->SetWorldScale3D(FVector(LookScale * (i == 0 ? 1.f : 0.8f)));
		// Paragon bodies are set up for -90; turn by the creature's own offset.
		FRotator Rot = Body->GetRelativeRotation();
		Rot.Yaw += LookYaw + 90.f;
		Body->SetRelativeRotation(Rot);
		const FVector Feet = GroundAt(GetWorld(), Body->GetComponentLocation(), this);
		FVector Rel = Body->GetRelativeLocation();
		Rel.Z = FMath::Clamp(Feet.Z - GetActorLocation().Z, -250.f, 250.f);
		Body->SetRelativeLocation(Rel);
	}
}

float AEncounterActor::EnemyScale(int32 EnemyIndex) const
{
	// Monsters tower over you: brutes (ogres, orcs, mummies, demons) about 2x the
	// player, casters about 1.5x. Fairy-folk stay small; bosses are huge.
	const bool bBrute = EnemyIndex == 0;
	if (ActorHasTag(TEXT("HellLord")) || ActorHasTag(TEXT("LairBoss")) || ActorHasTag(TEXT("LavaWyrm"))) return bBrute ? 2.8f : 2.0f;
	if (ActorHasTag(TEXT("TempleBoss")) || ActorHasTag(TEXT("CastleGate"))) return bBrute ? 2.4f : 1.8f;
	if (ActorHasTag(TEXT("FaeBoss"))) return bBrute ? 2.8f : 1.1f;
	switch (GetTheme())
	{
	case ETheme::Fae: return bBrute ? 1.5f : 0.7f;   // thorn dryad, tiny wild sprite
	case ETheme::Bright: return bBrute ? 1.4f : 0.9f;
	case ETheme::Peak: return bBrute ? 2.2f : 1.5f;
	case ETheme::Demon: return bBrute ? 2.7f : 2.1f;   // hell demons tower over you
	default: return bBrute ? 2.0f : 1.5f;
	}
}

TArray<SnowmanDuel::Combatant> AEncounterActor::MakeEnemies() const
{
	TArray<SnowmanDuel::Combatant> Enemies = { SnowmanDuel::MakeRimebornBrute(), SnowmanDuel::MakeHollowStormcaller() };
	if (Theme == ETheme::Desert)
	{
		// Desert: a mummy bruiser and a sand wraith caster (same decks for now).
		Enemies[0].Name = "Tomb Mummy";
		Enemies[1].Name = "Sand Wraith";
		// The two temple bosses hit harder and last longer.
		const bool bLair = ActorHasTag(TEXT("LairBoss"));
		if (bLair || ActorHasTag(TEXT("TempleBoss")))
		{
			Enemies[0].Name = bLair ? "Sepulcher King" : "Temple Colossus";
			Enemies[1].Name = bLair ? "Dune Scorpion Queen" : "High Sand Priest";
			for (SnowmanDuel::Combatant& E : Enemies)
			{
				E.Hp = E.MaxHp = FMath::RoundToInt(E.MaxHp * (bLair ? 2.6f : 1.9f));
				E.GearDamage += bLair ? 40 : 20;
			}
		}
	}
	if (GetTheme() == ETheme::Demon)
	{
		// Underworld: endgame hard mode (Branden). Everything down here hits
		// hard and has a lot of health; the lava wyrms, the castle gate guards
		// and the Hell Lord before the keep door are tougher still.
		Enemies[0].Name = "Cinder Demon";
		Enemies[1].Name = "Grave Ghoul";
		float HpScale = 2.5f;
		int32 ExtraDamage = 40;
		if (ActorHasTag(TEXT("LavaWyrm")))
		{
			Enemies[0].Name = "Magma Wyrm";
			Enemies[1].Name = "Cinder Hatchling";
			HpScale = 3.5f;
			ExtraDamage = 55;
		}
		else if (ActorHasTag(TEXT("CastleGate")))
		{
			Enemies[0].Name = "Gate Fiend";
			Enemies[1].Name = "Bone Warden";
			HpScale = 4.f;
			ExtraDamage = 70;
		}
		else if (ActorHasTag(TEXT("HellLord")))
		{
			Enemies[0].Name = "The Hell Lord";
			Enemies[1].Name = "Ghoul Matriarch";
			HpScale = 6.f;
			ExtraDamage = 100;
		}
		for (SnowmanDuel::Combatant& E : Enemies)
		{
			E.Hp = E.MaxHp = FMath::RoundToInt(E.MaxHp * HpScale);
			E.GearDamage += ExtraDamage;
		}
	}
	if (Theme == ETheme::Fae)
	{
		// Fairy Glade: a thorn dryad bruiser and a wild sprite caster. Cage guards
		// (they keep the fairies locked up) are a notch tougher.
		Enemies[0].Name = "Thorn Dryad";
		Enemies[1].Name = "Wild Sprite";
		if (ActorHasTag(TEXT("CageGuard")))
		{
			Enemies[1].Name = "Mothwing Jailer";
			for (SnowmanDuel::Combatant& E : Enemies) { E.Hp = E.MaxHp = FMath::RoundToInt(E.MaxHp * 1.3f); E.GearDamage += 10; }
		}
	}
	// A named mob from the roster (tag "Mob:<Name>"): the duel uses its name.
	FString MobName;
	int32 TagLevel = 0;
	for (const FName& T : Tags)
	{
		const FString S = T.ToString();
		if (S.StartsWith(TEXT("Mob:"))) MobName = S.Mid(4);
		else if (S.StartsWith(TEXT("Lvl:"))) TagLevel = FCString::Atoi(*S.Mid(4));
	}
	if (!MobName.IsEmpty())
	{
		Enemies[0].Name = TCHAR_TO_UTF8(*MobName);
		if (Enemies.Num() > 1) Enemies[1].Name = TCHAR_TO_UTF8(*(TEXT("Young ") + MobName));
	}
	// The evil Fae Queen in her hall above the glade (reached through the Fae Gate).
	if (ActorHasTag(TEXT("FaeBoss")))
	{
		Enemies[0].Name = "Morwen, the Thorn Queen";
		if (Enemies.Num() > 1) Enemies[1].Name = "Blightwing Handmaiden";
		for (int32 i = 0; i < Enemies.Num(); ++i)
		{
			SnowmanDuel::Combatant& E = Enemies[i];
			E.Hp = E.MaxHp = FMath::RoundToInt(E.MaxHp * (i == 0 ? 4.5f : 2.f));
			E.GearDamage += i == 0 ? 50 : 30;
			E.Level = i == 0 ? 35 : 33;
		}
		return Enemies;
	}
	// Frostwing, the white wyrm on top of Wyvern Peak: a real boss fight.
	if (ActorHasTag(TEXT("WhiteDragon")))
	{
		// Alone: just the big white dragon (Branden, 2026-12-13).
		Enemies.SetNum(1);
		SnowmanDuel::Combatant& E = Enemies[0];
		E.Name = "Frostwing, the White Wyrm";
		E.Hp = E.MaxHp = FMath::RoundToInt(E.MaxHp * 7.f);
		E.GearDamage += 80;
		E.Level = 45;
		return Enemies;
	}
	// Difficulty by place, Elden Ring style: easy near the start camp (the world
	// origin), harder the farther you roam, and hard mode on Wyvern Peak and the
	// floating island (the underworld has its own hard mode above).
	if (GetTheme() != ETheme::Demon)
	{
		float HpScale = 1.f;
		int32 ExtraDamage = 0;
		const float DistM = FVector2D(GetActorLocation()).Size() / 100.f;
		if (GetTheme() == ETheme::Peak || ActorHasTag(TEXT("FloatingIsland")) || ActorHasTag(TEXT("HardZone")))
		{
			if (MobName.IsEmpty()) for (SnowmanDuel::Combatant& E : Enemies) E.Name = (GetTheme() == ETheme::Peak ? "Peak " : "Sky ") + E.Name;
			HpScale = 2.5f;
			ExtraDamage = 40;
		}
		else if (DistM < 900.f)
		{
			HpScale = 0.75f;   // tutorial ring around the camp
			ExtraDamage = -10;
		}
		else if (DistM > 2000.f)
		{
			HpScale = 1.3f;
			ExtraDamage = 15;
		}
		if (TagLevel > 0)
		{
			// Roster mobs scale with their own level: about 0.8x health at
			// level 1 up to 3x at 50.
			HpScale = 0.75f + 0.045f * TagLevel;
			ExtraDamage = FMath::RoundToInt(-10.f + 1.6f * TagLevel);
		}
		for (SnowmanDuel::Combatant& E : Enemies)
		{
			E.Hp = E.MaxHp = FMath::Max(50, FMath::RoundToInt(E.MaxHp * HpScale));
			E.GearDamage += ExtraDamage;
		}
	}
	// Levels 1-50, shown only in duels as "LVL N". Easy near camp, rising with
	// distance; the hard zones and bosses sit near the cap.
	{
		const float DistM = FVector2D(GetActorLocation()).Size() / 100.f;
		int32 Level;
		if (ActorHasTag(TEXT("HellLord"))) Level = 50;
		else if (ActorHasTag(TEXT("CastleGate"))) Level = 45;
		else if (ActorHasTag(TEXT("LavaWyrm"))) Level = 42;
		else if (GetTheme() == ETheme::Demon) Level = 38;
		else if (ActorHasTag(TEXT("LairBoss"))) Level = 32;
		else if (GetTheme() == ETheme::Peak || ActorHasTag(TEXT("FloatingIsland")) || ActorHasTag(TEXT("HardZone"))) Level = 30;
		else if (ActorHasTag(TEXT("TempleBoss"))) Level = 25;
		else if (DistM < 900.f) Level = 1 + FMath::FloorToInt(DistM / 300.f);
		else if (DistM < 2000.f) Level = 4 + FMath::FloorToInt((DistM - 900.f) / 110.f);
		else Level = FMath::Min(25, 15 + FMath::FloorToInt((DistM - 2000.f) / 150.f));
		if (TagLevel > 0) Level = TagLevel;   // the roster's level for this mob
		Level = FMath::Clamp(Level, 1, 50);
		for (int32 i = 0; i < Enemies.Num(); ++i) Enemies[i].Level = FMath::Max(1, Level - (i == 0 ? 0 : 1));
	}
	return Enemies;
}

USkeletalMeshComponent* AEncounterActor::GetFigure(int32 EnemyIndex) const
{
	return EnemyIndex == 0 ? BruteBody.Get() : EnemyIndex == 1 ? CallerBody.Get() : nullptr;
}

FTransform AEncounterActor::GetPlayerDuelSpot() const
{
	const FVector Forward = GetActorForwardVector().GetSafeNormal2D();
	return FTransform(Forward.Rotation(), GroundAt(GetWorld(), GetActorTransform().TransformPosition(SocketPos(false, PlayerSocket)), this));
}

FVector AEncounterActor::GroundAt(const UWorld* World, const FVector& Point, const AActor* Ignore)
{
	if (!World) return Point;
	FCollisionQueryParams ShortParams(TEXT("EncounterFloorNear"), false, Ignore);
	FHitResult Near;
	// Floor just below the point first, so rooms with roofs (the desert temple
	// hall) and chambers under the ground (its lair) find their own floor
	// instead of the roof or the surface above.
	if (World->LineTraceSingleByChannel(Near, Point + FVector(0.f, 0.f, 300.f), Point - FVector(0.f, 0.f, 3000.f), ECC_WorldStatic, ShortParams))
	{
		return Near.ImpactPoint;
	}
	const bool bUnder = Point.Z < -10000.f;
	const float Up = bUnder ? 400.f : 30000.f;
	const float Down = bUnder ? 3000.f : 30000.f;
	FCollisionQueryParams Params(TEXT("EncounterFloor"), false, Ignore);
	FHitResult Hit;
	if (World->LineTraceSingleByChannel(Hit, Point + FVector(0.f, 0.f, Up), Point - FVector(0.f, 0.f, Down), ECC_WorldStatic, Params))
	{
		return Hit.ImpactPoint;
	}
	return Point;
}

float AEncounterActor::Unevenness(const UWorld* World, const FVector& Center, const FVector& Forward)
{
	const FVector F = Forward.GetSafeNormal2D();
	const FVector R(-F.Y, F.X, 0.f);
	float Lo = TNumericLimits<float>::Max(), Hi = -TNumericLimits<float>::Max();
	for (const FVector& P : { Center, Center - F * SocketRadius, Center + F * SocketRadius + R * 300.f, Center + F * SocketRadius - R * 300.f, Center - R * 600.f, Center + R * 600.f })
	{
		const float Z = GroundAt(World, P).Z;
		Lo = FMath::Min(Lo, Z);
		Hi = FMath::Max(Hi, Z);
	}
	return Hi - Lo;
}

void AEncounterActor::ResetFigures()
{
	SnowmanVisuals::ResetToLocomotion(BruteBody);
	SnowmanVisuals::ResetToLocomotion(CallerBody);
}

SnowmanVisuals::EWeapon AEncounterActor::GetWeapon(int32 EnemyIndex) const
{
	// Everyone casts with a wand; the stormcaller's is a fancier one.
	return EnemyIndex == 0 ? SnowmanVisuals::EWeapon::Common : SnowmanVisuals::EWeapon::Legendary;
}

UStaticMeshComponent* AEncounterActor::CirclePart(USceneComponent* Parent, const FVector& Loc, float Yaw, const FVector& Scale, const FLinearColor& Color, float Strength)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
	M->SetStaticMesh(SnowmanVisuals::ShapeMesh(SnowmanVisuals::EShape::Cube));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(false);
	M->SetupAttachment(Parent);
	M->SetRelativeLocationAndRotation(Loc, FRotator(0.f, Yaw, 0.f));
	M->SetRelativeScale3D(Scale);
	UMaterialInstanceDynamic* Mat = SnowmanVisuals::MakeGlow(this, Color, Strength * CircleGlow);
	M->SetMaterial(0, Mat);
	M->RegisterComponent();
	DrapeOnGround(M, Scale.X * 50.f);
	CircleMats.Add(Mat);
	CircleBaseStrength.Add(Strength);
	CircleParts.Add(M);
	return M;
}

void AEncounterActor::DrapeOnGround(UStaticMeshComponent* M, float HalfLength)
{
	// Lay one glowing bar on the ground under it, tilted along the slope, so the
	// circle follows hills instead of half of it disappearing into the terrain.
	UWorld* World = GetWorld();
	if (!World || !M) return;
	const FVector W = M->GetComponentLocation();
	const FVector Dir = M->GetForwardVector().GetSafeNormal2D();
	FCollisionQueryParams Params(TEXT("CircleDrape"), false, this);
	auto FloorZ = [&](const FVector& P) -> float
	{
		FHitResult Hit;
		if (World->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 900.f), P - FVector(0.f, 0.f, 900.f), ECC_WorldStatic, Params))
		{
			return Hit.ImpactPoint.Z;
		}
		return P.Z;
	};
	const float Z0 = FloorZ(W - Dir * HalfLength);
	const float Z1 = FloorZ(W + Dir * HalfLength);
	const float ZC = FloorZ(W);
	const float Pitch = FMath::RadiansToDegrees(FMath::Atan2(Z1 - Z0, FMath::Max(2.f * HalfLength, 1.f)));
	M->SetWorldLocationAndRotation(FVector(W.X, W.Y, FMath::Max(ZC, 0.5f * (Z0 + Z1)) + 5.f),
		FRotator(Pitch, M->GetComponentRotation().Yaw, 0.f));
}

void AEncounterActor::BuildCircle()
{
	// Runes turn only on flat ground; on a slope they stay laid on the hill.
	bFlatCircle = Unevenness(GetWorld(), GetActorLocation(), GetActorForwardVector()) < 40.f;
	// The duel circle: two rings, a slowly turning band of runes, a star in the
	// middle and a small ring under each fighter's spot. All flat glowing bars.
	const float CenterX = 0.f;
	CircleRoot = NewObject<USceneComponent>(this);
	CircleRoot->SetupAttachment(Ring);
	CircleRoot->SetRelativeLocation(FVector(CenterX, 0.f, 2.f));
	CircleRoot->RegisterComponent();
	RuneRing = NewObject<USceneComponent>(this);
	RuneRing->SetupAttachment(CircleRoot);
	RuneRing->RegisterComponent();

	const FLinearColor Ice(0.45f, 0.75f, 1.f);
	const FLinearColor Pale(0.8f, 0.9f, 1.f);
	auto RingOf = [&](USceneComponent* Parent, const FVector& Center, float Radius, int32 Pieces, float Width, const FLinearColor& Color, float Strength)
	{
		const float Seg = 2.f * PI * Radius / Pieces;
		for (int32 i = 0; i < Pieces; ++i)
		{
			const float A = 2.f * PI * i / Pieces;
			CirclePart(Parent, Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f), FMath::RadiansToDegrees(A) + 90.f,
				FVector(Seg / 100.f * 1.04f, Width, 0.02f), Color, Strength);
		}
	};
	RingOf(CircleRoot, FVector::ZeroVector, 925.f, 96, 0.07f, Ice, 3.f);
	RingOf(CircleRoot, FVector::ZeroVector, 825.f, 84, 0.03f, Pale, 1.5f);
	for (int32 i = 0; i < 16; ++i)
	{
		const float A = 2.f * PI * i / 16;
		CirclePart(RuneRing, FVector(FMath::Cos(A) * 875.f, FMath::Sin(A) * 875.f, 0.f), FMath::RadiansToDegrees(A) + 45.f,
			FVector(0.2f, 0.2f, 0.02f), Pale, 4.f);
	}
	// A ring under each fighter only (empty sockets stay clear): warm for your
	// side, the enemy's element color for theirs.
	{
		const FVector P = SocketPos(false, PlayerSocket) + FVector(0.f, 0.f, 1.f);
		const FLinearColor Mine(0.3f, 0.95f, 0.35f);
		RingOf(CircleRoot, P, 115.f, 28, 0.07f, Mine, 3.f);
		RingOf(CircleRoot, P, 95.f, 24, 0.025f, Mine, 2.f);
	}
	for (int32 k = 0; k < 2; ++k)
	{
		const FLinearColor C = SnowmanVisuals::ElementColor(k == 0 ? SnowmanDuel::Element::Stone : SnowmanDuel::Element::Storm);
		const FVector P = SocketPos(true, EnemySockets[k]) + FVector(0.f, 0.f, 1.f);
		RingOf(CircleRoot, P, 115.f, 28, 0.07f, C, 3.f);
		RingOf(CircleRoot, P, 95.f, 24, 0.025f, C, 2.f);
	}
}

void AEncounterActor::ClearCircle()
{
	for (UStaticMeshComponent* M : CircleParts) if (M) M->DestroyComponent();
	CircleParts.Reset();
	CircleMats.Reset();
	CircleBaseStrength.Reset();
	if (RuneRing) RuneRing->DestroyComponent();
	if (CircleRoot) CircleRoot->DestroyComponent();
	RuneRing = nullptr;
	CircleRoot = nullptr;
}

float AEncounterActor::Darkness() const
{
	// 0 in full daylight, 1 at night or underground. No weather (plain duel map) = day.
	if (IsUnderground()) return 1.f;
	for (TActorIterator<ASnowmanWeather> It(GetWorld()); It; ++It)
	{
		return FMath::Clamp(It->GetNightAmount(), 0.f, 1.f);
	}
	return 0.f;
}

void AEncounterActor::SetDueling(bool bOn)
{
	// In daylight the circle is a subtle etched glow and the duel lights stay
	// off; they only come up as it gets dark, so nothing flashbangs by day.
	const float Dark = Darkness();
	CircleTarget = bOn ? FMath::Lerp(0.35f, 1.3f, Dark) : 0.f;
	// The world label overlaps the fighters' own nameplates during the duel.
	if (Label)
	{
		Label->SetVisibility(!bOn);
	}
	if (bOn)
	{
		// Appears out of nothing when the fight starts and glows up.
		CircleGlow = 0.f;
		if (!CircleRoot) BuildCircle();
		for (int32 i = 0; i < CircleMats.Num(); ++i) SnowmanVisuals::SetGlow(CircleMats[i], 0.f);
		CircleRoot->SetVisibility(true, true);
	}
	if (ArenaLight) ArenaLight->SetIntensity(bOn ? 1200.f * Dark : 0.f);
	if (FillLight) FillLight->SetIntensity(bOn ? 700.f * Dark : 0.f);
	for (UPointLightComponent* Glow : { BruteGlow.Get(), CallerGlow.Get() })
	{
		if (Glow) { Glow->SetIntensity(bOn ? FMath::Lerp(200.f, 1600.f, Dark) : 2500.f); Glow->SetAttenuationRadius(bOn ? 450.f : 260.f); }
	}
}

void AEncounterActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Far from the player nothing here needs a per-frame tick.
	{
		const APlayerController* PCFar = GetWorld()->GetFirstPlayerController();
		const APawn* PFar = PCFar ? PCFar->GetPawn() : nullptr;
		const bool bFar = PFar && FVector::DistSquared(PFar->GetActorLocation(), GetActorLocation()) > FMath::Square(10000.f) && CircleTarget <= 0.f && CircleGlow <= 0.f;
		SetActorTickInterval(bFar ? 0.25f : 0.f);
	}
	// After fleeing, the player must step clear of the enemies before they can
	// start this fight again (they may never have been inside the zone).
	if (bWaitForExit)
	{
		const APawn* P = GetWorld()->GetFirstPlayerController() ? GetWorld()->GetFirstPlayerController()->GetPawn() : nullptr;
		if (!P || FVector::Dist2D(P->GetActorLocation(), Aggro->GetComponentLocation()) > AggroRadius + 250.f)
		{
			bWaitForExit = false;
			Cooldown(2.f);
		}
	}
	// Walking into the enemies starts the fight. Checked by distance as well as
	// by overlap, so it works however the encounter or the player got placed.
	else if (GetWorld()->GetTimeSeconds() >= IgnoreUntil && Aggro)
	{
		APlayerController* PCBase = GetWorld()->GetFirstPlayerController();
		const APawn* P = PCBase ? PCBase->GetPawn() : nullptr;
		if (P)
		{
			// Near the middle of the pair, or right up against either enemy: the
			// bigger monsters (2x and up) block the player's capsule before it
			// can reach the middle, so their own bodies count too.
			const FVector Me = P->GetActorLocation();
			const FVector D = Me - Aggro->GetComponentLocation();
			const FVector C = Me - GetActorLocation(); // the circle's centre counts too
			bool bNear = (D.SizeSquared2D() < FMath::Square(AggroRadius) && FMath::Abs(D.Z) < 400.f)
				|| (C.SizeSquared2D() < FMath::Square(AggroRadius) && FMath::Abs(C.Z) < 400.f);
			for (const USkeletalMeshComponent* Body : { BruteBody.Get(), CallerBody.Get() })
			{
				if (bNear || !Body) continue;
				const float Reach = 250.f + 120.f * Body->GetComponentScale().X;
				const FVector B = Me - Body->GetComponentLocation();
				bNear = B.SizeSquared2D() < FMath::Square(Reach) && FMath::Abs(B.Z) < 600.f;
			}
			if (bNear)
			{
				if (ASnowmanPlayerController* PC = Cast<ASnowmanPlayerController>(PCBase))
				{
					if (!PC->IsInDuel()) PC->StartDuel(this);
				}
			}
		}
	}
	if (RuneRing && bFlatCircle)
	{
		RuneRing->AddRelativeRotation(FRotator(0.f, (CircleTarget > 1.f ? 14.f : 5.f) * DeltaSeconds, 0.f));
	}
	if (!FMath::IsNearlyEqual(CircleGlow, CircleTarget, 0.01f))
	{
		CircleGlow = FMath::FInterpTo(CircleGlow, CircleTarget, DeltaSeconds, CircleTarget > 0.f ? 3.5f : 5.f);
		if (CircleTarget <= 0.f && CircleGlow < 0.03f && CircleRoot)
		{
			CircleGlow = 0.f;
			ClearCircle();
		}
		for (int32 i = 0; i < CircleMats.Num(); ++i)
		{
			SnowmanVisuals::SetGlow(CircleMats[i], CircleBaseStrength[i] * CircleGlow);
		}
	}
}

void AEncounterActor::Cooldown(float Seconds)
{
	IgnoreUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

void AEncounterActor::IgnoreUntilPlayerLeaves()
{
	bWaitForExit = true;
}

void AEncounterActor::OnRingEndOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp, int32 OtherBodyIndex)
{
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (bWaitForExit && Pawn && Pawn->IsPlayerControlled())
	{
		// Out of the ring: a short grace, then walking back in starts a duel again.
		bWaitForExit = false;
		Cooldown(2.f);
	}
}

void AEncounterActor::OnRingOverlap(UPrimitiveComponent* OverlappedComponent, AActor* OtherActor, UPrimitiveComponent* OtherComp,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	if (bWaitForExit || GetWorld()->GetTimeSeconds() < IgnoreUntil)
	{
		return;
	}
	const APawn* Pawn = Cast<APawn>(OtherActor);
	if (ASnowmanPlayerController* PC = Pawn ? Cast<ASnowmanPlayerController>(Pawn->GetController()) : nullptr)
	{
		PC->StartDuel(this);
	}
}

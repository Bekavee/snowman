#include "SnowmanWildlife.h"

#include "CaveLayout.h"
#include "EncounterActor.h"
#include "SnowmanPlayerController.h"
#include "SnowmanElfVillage.h"
#include "SnowmanFloatingIsland.h"
#include "MobRoster.h"
#include "SnowmanTerrain.h"
#include "SnowmanVisuals.h"
#include "SpellFx.h"
#include "TerrainGen.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSequenceBase.h"
#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#endif

namespace
{
constexpr double WildUU = 100.0; // cm per meter

// ---------------------------------------------------------------------------
// Materials for skinned bodies (the shared glow/solid ones aren't flagged for
// skeletal meshes, which would recompile shaders mid-game). Editor builds only,
// like every runtime material in the prototype.

UMaterialInterface* SkinMaterial(bool bGhost)
{
	static TStrongObjectPtr<UMaterialInterface> Cached[2];
	static bool bTried[2] = { false, false };
	const int32 I = bGhost ? 1 : 0;
	if (Cached[I].IsValid() || bTried[I])
	{
		return Cached[I].Get();
	}
	bTried[I] = true;
#if WITH_EDITOR
	using snowman_world::NewExpr;
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), bGhost ? TEXT("M_SnowmanSkinGhost") : TEXT("M_SnowmanSkinSolid"));
	Mat->bUsedWithSkeletalMesh = true;
	UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(0.5f, 0.5f, 0.5f);
	if (bGhost)
	{
		// Faint in the middle, bright at the silhouette edges, like a spirit.
		Mat->BlendMode = BLEND_Additive;
		Mat->SetShadingModel(MSM_Unlit);
		Mat->TwoSided = true;
		UMaterialExpressionFresnel* Rim = NewExpr<UMaterialExpressionFresnel>(Mat);
		Rim->Exponent = 2.5f;
		UMaterialExpressionMultiply* RimScaled = NewExpr<UMaterialExpressionMultiply>(Mat);
		RimScaled->A.Connect(0, Rim);
		RimScaled->ConstB = 1.6f;
		UMaterialExpressionAdd* Base = NewExpr<UMaterialExpressionAdd>(Mat);
		Base->A.Connect(0, RimScaled);
		Base->ConstB = 0.12f;
		UMaterialExpressionMultiply* Out = NewExpr<UMaterialExpressionMultiply>(Mat);
		Out->A.Connect(0, Color);
		Out->B.Connect(0, Base);
		Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Out);
	}
	else
	{
		Mat->GetEditorOnlyData()->BaseColor.Connect(0, Color);
		Mat->GetEditorOnlyData()->Roughness.Constant = 0.85f;
	}
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached[I].Reset(Mat);
#endif
	return Cached[I].Get();
}

UMaterialInstanceDynamic* SkinMat(UObject* Outer, bool bGhost, const FLinearColor& Color)
{
	UMaterialInterface* Parent = SkinMaterial(bGhost);
	UMaterialInstanceDynamic* M = Parent ? UMaterialInstanceDynamic::Create(Parent, Outer) : nullptr;
	if (M)
	{
		M->SetVectorParameterValue(TEXT("Color"), Color);
	}
	return M;
}

void PaintBody(USkeletalMeshComponent* Body, bool bGhost, const FLinearColor& Color)
{
	if (UMaterialInstanceDynamic* M = SkinMat(Body, bGhost, Color))
	{
		for (int32 I = 0; I < Body->GetNumMaterials(); ++I)
		{
			Body->SetMaterial(I, M);
		}
	}
}

// ---------------------------------------------------------------------------
// Finding bodies and animations in whatever packs are imported.

IAssetRegistry& Registry()
{
	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	if (AR.IsLoadingAssets())
	{
		AR.SearchAllAssets(true);
	}
	return AR;
}

TArray<FAssetData> AssetsUnder(const TCHAR* Root, UClass* Class)
{
	// A -game run doesn't scan content on its own, so the registry can be
	// empty there: scan each pack's folder once, synchronously.
	static TSet<FString> Scanned;
	if (!Scanned.Contains(Root))
	{
		Scanned.Add(Root);
		Registry().ScanPathsSynchronous({ FString(Root) }, false);
	}
	FARFilter Filter;
	Filter.PackagePaths.Add(FName(Root));
	Filter.bRecursivePaths = true;
	Filter.ClassPaths.Add(Class->GetClassPathName());
	Filter.bRecursiveClasses = true;
	TArray<FAssetData> Out;
	Registry().GetAssets(Filter, Out);
	return Out;
}

// The best skeletal mesh under Root whose name has Keyword (exact name wins,
// Prefer breaks ties, alternate skins lose).
USkeletalMesh* FindMesh(const TCHAR* Root, const TCHAR* Keyword, const TCHAR* Prefer)
{
	const FAssetData* Best = nullptr;
	int32 BestScore = 0;
	const TArray<FAssetData> Meshes = AssetsUnder(Root, USkeletalMesh::StaticClass());
	for (const FAssetData& A : Meshes)
	{
		const FString Name = A.AssetName.ToString();
		if (!Name.Contains(Keyword))
		{
			continue;
		}
		const FString Path = A.PackagePath.ToString();
		int32 Score = Name.Equals(Keyword, ESearchCase::IgnoreCase) ? 100 : 50;
		if (Prefer && Name.Contains(Prefer))
		{
			Score += 10;
		}
		if (Path.Contains(TEXT("/Skins/")) || Path.Contains(TEXT("Separated")) || Path.Contains(TEXT("/Weapon")) || Name.Contains(TEXT("Physics")) || Name.Contains(TEXT("LOD")))
		{
			Score -= 30;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = &A;
		}
	}
	return Best ? Cast<USkeletalMesh>(Best->GetAsset()) : nullptr;
}

bool HasAny(const FString& N, std::initializer_list<const TCHAR*> Words)
{
	for (const TCHAR* W : Words)
	{
		if (N.Contains(W))
		{
			return true;
		}
	}
	return false;
}

// Emotes, lobby poses and weapon-specific clips (Paragon's "Skywalk",
// the mannequin's pistol set) look wrong on a creature wandering around.
bool OddClip(const FString& N)
{
	return HasAny(N, { TEXT("Emote"), TEXT("Skywalk"), TEXT("Sky"), TEXT("Pistol"), TEXT("Rifle"), TEXT("Lobby"), TEXT("Taunt"),
		TEXT("Dance"), TEXT("Recall"), TEXT("Spawn"), TEXT("Death"), TEXT("Stun"), TEXT("Hit"), TEXT("Attack"), TEXT("Ability"),
		TEXT("Cinematic"), TEXT("Level"), TEXT("Victory"), TEXT("Defeat"), TEXT("Montage"), TEXT("Ironsights"), TEXT("ADS") });
}

int32 WalkScore(const FString& N)
{
	if (OddClip(N) || HasAny(N, { TEXT("Start"), TEXT("Stop"), TEXT("Pivot"), TEXT("Turn"), TEXT("Lean"), TEXT("Additive"), TEXT("_AO"),
			TEXT("Bwd"), TEXT("Back"), TEXT("Left"), TEXT("Right"), TEXT("_Lt"), TEXT("_Rt"), TEXT("_Bk"), TEXT("Jump"),
			TEXT("Land"), TEXT("Strafe"), TEXT("Pose"), TEXT("Injured") }))
	{
		return -1;
	}
	if (N.Contains(TEXT("Walk_Fwd")) || N.EndsWith(TEXT("Walk_F")) || N.EndsWith(TEXT("Walk"))) return 100;
	if (N.Contains(TEXT("Jog_Fwd")) || N.EndsWith(TEXT("Jog_F"))) return 90;
	if (N.Contains(TEXT("Walk"))) return 60;
	if (N.Contains(TEXT("Jog"))) return 50;
	if (N.Contains(TEXT("Run_Fwd"))) return 40;
	if (N.Contains(TEXT("Run"))) return 30;
	return -1;
}

int32 IdleScore(const FString& N)
{
	if (!N.Contains(TEXT("Idle")) || OddClip(N) || HasAny(N, { TEXT("Turn"), TEXT("Additive"), TEXT("_AO"), TEXT("Pose"), TEXT("Jump"), TEXT("Crouch") }))
	{
		return -1;
	}
	if (N.EndsWith(TEXT("Idle")) || N.EndsWith(TEXT("Idle_Loop")) || N.EndsWith(TEXT("idle_loop"))) return 100;
	if (HasAny(N, { TEXT("Combat"), TEXT("Lobby"), TEXT("Emote") })) return 40;
	return 70;
}

struct FFoundAnims
{
	UAnimationAsset* Idle = nullptr;
	UAnimationAsset* Walk = nullptr;
	float WalkSpeed = 0.f; // cm/s at scale 1, guessed from the clip's name
};

FFoundAnims FindAnims(const TCHAR* Root, const USkeletalMesh* Mesh)
{
	FFoundAnims Out;
	const USkeleton* Skel = Mesh ? Mesh->GetSkeleton() : nullptr;
	if (!Skel)
	{
		return Out;
	}
	const FString SkelPath = Skel->GetPathName();
	const FAssetData* BestIdle = nullptr;
	const FAssetData* BestWalk = nullptr;
	const FAssetData* AnyClip = nullptr; // for packs whose single clip isn't named Idle

	int32 IdleBest = -1, WalkBest = -1;
	const TArray<FAssetData> Anims = AssetsUnder(Root, UAnimSequence::StaticClass());
	for (const FAssetData& A : Anims)
	{
		FString Tag;
		if (A.GetTagValue(FName(TEXT("Skeleton")), Tag) && !Tag.Contains(SkelPath))
		{
			continue;
		}
		const FString N = A.AssetName.ToString();
		if (!AnyClip && !OddClip(N))
		{
			AnyClip = &A;
		}
		const int32 I = IdleScore(N);
		const int32 W = WalkScore(N);
		if (I > IdleBest) { IdleBest = I; BestIdle = &A; }
		if (W > WalkBest) { WalkBest = W; BestWalk = &A; }
	}
	if (BestIdle && IdleBest >= 0)
	{
		Out.Idle = Cast<UAnimationAsset>(BestIdle->GetAsset());
	}
	else if (AnyClip && AnyClip != BestWalk)
	{
		Out.Idle = Cast<UAnimationAsset>(AnyClip->GetAsset());
	}
	if (BestWalk && WalkBest >= 0)
	{
		Out.Walk = Cast<UAnimationAsset>(BestWalk->GetAsset());
		const FString N = BestWalk->AssetName.ToString();
		Out.WalkSpeed = N.Contains(TEXT("Walk")) ? 160.f : N.Contains(TEXT("Jog")) ? 380.f : 550.f;
	}
	return Out;
}

// ---------------------------------------------------------------------------
// Creature kinds and where their bodies come from. The first source that is
// imported wins, so a proper free model (PolyReady, or anything put under
// /Game/Creatures) replaces the Paragon stand-ins as soon as it's there.

enum class EKind : uint8 { Ogre, Orc, Troll, Cyclops, Leprechaun, Unicorn, Wraith, Ghoul, Banshee, Shrine, Lizard, Mummy, Sentinel, StoneGiant,
	Zombie, Skeleton, Fairy, HellBrute, HellSorcerer, PlagueReaper, Chitin, MushroomDemon,
	Grimhound, Spider, Centaur, Reptilian, SakuraDragon, Swordfiend, Sorceress, DragonDemon, Count };

const TCHAR* KindName(EKind K)
{
	switch (K)
	{
	case EKind::Ogre: return TEXT("ogre");
	case EKind::Orc: return TEXT("orc");
	case EKind::Troll: return TEXT("troll");
	case EKind::Cyclops: return TEXT("cyclops");
	case EKind::Leprechaun: return TEXT("leprechaun");
	case EKind::Unicorn: return TEXT("unicorn");
	case EKind::Wraith: return TEXT("wraith");
	case EKind::Ghoul: return TEXT("ghoul");
	case EKind::Banshee: return TEXT("banshee");
	case EKind::Shrine: return TEXT("walking shrine");
	case EKind::Lizard: return TEXT("lizard");
	case EKind::Mummy: return TEXT("mummy");
	case EKind::Sentinel: return TEXT("sky sentinel");
	case EKind::StoneGiant: return TEXT("stone giant");
	case EKind::Zombie: return TEXT("zombie");
	case EKind::Skeleton: return TEXT("skeleton");
	case EKind::Fairy: return TEXT("evil fairy");
	case EKind::HellBrute: return TEXT("hell brute");
	case EKind::HellSorcerer: return TEXT("hell sorcerer");
	case EKind::PlagueReaper: return TEXT("plague reaper");
	case EKind::Chitin: return TEXT("chitin stalker");
	case EKind::MushroomDemon: return TEXT("mushroom demon");
	case EKind::Grimhound: return TEXT("grimhound");
	case EKind::Spider: return TEXT("demonic spider");
	case EKind::Centaur: return TEXT("centaur");
	case EKind::Reptilian: return TEXT("reptilian");
	case EKind::SakuraDragon: return TEXT("blossom drake");
	case EKind::Swordfiend: return TEXT("swordfiend");
	case EKind::Sorceress: return TEXT("draconic sorceress");
	case EKind::DragonDemon: return TEXT("dragon demon");
	default: return TEXT("?");
	}
}

// How a stand-in body is dressed up: kept as is, made a glowing see-through
// ghost, painted as rotting flesh, or turned into a leprechaun.
enum class ELook : uint8 { Natural, Ghost, Rot, Leprechaun, Wraps, Stone, Bone, Fire, Fairy };

// Fit: if set, the scale is chosen so the model stands this many meters
// tall (for packs whose import size we don't know). Parts: the model was
// imported as several skeletal meshes sharing one skeleton (Sketchfab-style
// "Object_6", "Object_8"...); all of them are shown, following the first.
struct FSource { const TCHAR* Root; const TCHAR* Keyword; const TCHAR* Prefer; float Scale; float MeshYaw; ELook Look; float Fit = 0.f; bool bParts = false; };

TArray<FSource> SourcesFor(EKind K)
{
	// A proper model under /Game/Creatures/<Kind> or a free PolyReady pack
	// always comes first and keeps its own textures.
	const ELook N = ELook::Natural;
	switch (K)
	{
	case EKind::Ogre:
		return { { TEXT("/Game/Creatures"), TEXT("Ogre"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Ogre"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonGrux"), TEXT("Grux"), nullptr, 2.2f, -90.f, N } };
	case EKind::Orc:
		return { { TEXT("/Game/Creatures"), TEXT("Orc"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Orc"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonMinions"), TEXT("Melee"), TEXT("Dusk"), 1.7f, -90.f, N }, { TEXT("/Game/ParagonGrux"), TEXT("Grux"), nullptr, 1.6f, -90.f, N } };
	case EKind::Troll:
		return { { TEXT("/Game/Creatures"), TEXT("Troll"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Troll"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonRampage"), TEXT("Rampage"), nullptr, 2.4f, -90.f, N } };
	case EKind::Cyclops:
		return { { TEXT("/Game/Fab/Creatures/Cyclops"), TEXT("Object"), nullptr, 1.f, -90.f, N, 5.5f, true },
			{ TEXT("/Game/Creatures"), TEXT("Cyclops"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Cyclops"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonRampage"), TEXT("Rampage"), nullptr, 3.0f, -90.f, N } };
	case EKind::Leprechaun:
		return { { TEXT("/Game/Creatures"), TEXT("Leprechaun"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/Characters/Mannequins"), TEXT("SKM_Manny"), TEXT("Simple"), 0.45f, -90.f, ELook::Leprechaun } };
	case EKind::Unicorn:
		return { { TEXT("/Game/Creatures"), TEXT("Unicorn"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Unicorn"), nullptr, 1.f, -90.f, N } };
	case EKind::Wraith:
		return { { TEXT("/Game/Creatures"), TEXT("Wraith"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Reaper"), TEXT("Abyssal"), 1.f, -90.f, N },
			{ TEXT("/Game/ParagonGreystone"), TEXT("Greystone"), nullptr, 1.6f, -90.f, ELook::Ghost } };
	case EKind::Ghoul:
		return { { TEXT("/Game/Creatures"), TEXT("Ghoul"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Revenant"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/PolyReady"), TEXT("Skeleton"), TEXT("Undead"), 1.f, -90.f, N },
			{ TEXT("/Game/ParagonMinions"), TEXT("Melee"), TEXT("Dusk"), 1.5f, -90.f, ELook::Rot } };
	case EKind::Banshee:
		return { { TEXT("/Game/Creatures"), TEXT("Banshee"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonCountess"), TEXT("Countess"), nullptr, 1.4f, -90.f, ELook::Ghost } };
	case EKind::Mummy:
		return { { TEXT("/Game/Creatures"), TEXT("Mummy"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Mummy"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/Characters/Mannequins"), TEXT("SKM_Manny"), TEXT("Simple"), 1.3f, -90.f, ELook::Wraps } };
	case EKind::Sentinel:
		return { { TEXT("/Game/Creatures"), TEXT("Sentinel"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/Fab/Creatures/GiangDemon"), TEXT("Giang"), nullptr, 1.f, -90.f, N, 4.5f },
			{ TEXT("/Game/Monster"), TEXT("SKM_Monster"), nullptr, 1.f, -90.f, N, 3.6f } };
	case EKind::StoneGiant:
		return { { TEXT("/Game/Creatures"), TEXT("Golem"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Golem"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/ParagonRampage"), TEXT("Rampage"), nullptr, 3.4f, -90.f, ELook::Stone } };
	// Free PolyReady samples first (claimed on Fab), stand-ins after.
	case EKind::Zombie:
		return { { TEXT("/Game/Creatures"), TEXT("Zombie"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Zombie"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/Characters/Mannequins"), TEXT("SKM_Manny"), TEXT("Simple"), 1.15f, -90.f, ELook::Rot } };
	case EKind::Skeleton:
		return { { TEXT("/Game/SkeletonsFree"), TEXT(""), TEXT("Skeleton"), 1.f, -90.f, N, 1.95f },
			{ TEXT("/Game/PolyReady/UndeadSkeleton"), TEXT(""), TEXT("Skeleton"), 1.f, -90.f, N, 1.95f },
			{ TEXT("/Game/Creatures"), TEXT("Skeleton"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Skeleton"), TEXT("Undead"), 1.2f, -90.f, N },
			{ TEXT("/Game/Characters/Mannequins"), TEXT("SKM_Quinn"), TEXT("Simple"), 1.15f, -90.f, ELook::Bone } };
	case EKind::Fairy:
		return { { TEXT("/Game/Creatures"), TEXT("Fairy"), nullptr, 1.f, -90.f, N },
			{ TEXT("/Game/Characters/Mannequins"), TEXT("SKM_Quinn"), TEXT("Simple"), 0.4f, -90.f, ELook::Fairy } };
	case EKind::HellBrute:
		return { { TEXT("/Game/Fab/Creatures/GiangDemon"), TEXT("Giang"), nullptr, 1.f, -90.f, N, 6.f },
			{ TEXT("/Game/Creatures"), TEXT("Demon"), nullptr, 1.f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Bull"), TEXT("Demon"), 1.6f, -90.f, N },
			{ TEXT("/Game/ParagonRampage"), TEXT("Rampage"), nullptr, 2.6f, -90.f, ELook::Fire } };
	case EKind::HellSorcerer:
		return { { TEXT("/Game/PolyReady/AbyssalReaper"), TEXT(""), TEXT("Reaper"), 1.f, -90.f, N, 3.2f },
			{ TEXT("/Game/PolyReady"), TEXT("Ram"), TEXT("Sorcerer"), 1.5f, -90.f, N },
			{ TEXT("/Game/ParagonCountess"), TEXT("Countess"), nullptr, 1.7f, -90.f, ELook::Fire } };
	case EKind::PlagueReaper:
		return { { TEXT("/Game/PolyReady"), TEXT("Corvus"), nullptr, 1.4f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Reaper"), TEXT("Abyssal"), 1.4f, -90.f, N } };
	case EKind::Chitin:
		return { { TEXT("/Game/PolyReady"), TEXT("Chitin"), nullptr, 1.4f, -90.f, N }, { TEXT("/Game/PolyReady"), TEXT("Xerath"), nullptr, 1.4f, -90.f, N } };
	case EKind::MushroomDemon:
		return { { TEXT("/Game/PolyReady/MushroomDemon"), TEXT(""), nullptr, 1.f, -90.f, N, 2.4f }, { TEXT("/Game/PolyReady"), TEXT("Mushroom"), nullptr, 1.3f, -90.f, N } };
	case EKind::Grimhound:
		return { { TEXT("/Game/Fab/Creatures/Grimhound"), TEXT("Object"), nullptr, 1.f, -90.f, N, 1.7f, true } };
	case EKind::Spider:
		return { { TEXT("/Game/PolyReady/DemonicSpider"), TEXT(""), nullptr, 1.f, -90.f, N, 1.8f } };
	case EKind::Centaur:
		return { { TEXT("/Game/Kentaur"), TEXT("SK_kentaur"), TEXT("without_weapon"), 1.f, -90.f, N, 2.7f } };
	case EKind::Reptilian:
		return { { TEXT("/Game/Reptilian_monster"), TEXT(""), nullptr, 1.f, -90.f, N, 2.6f } };
	case EKind::SakuraDragon:
		return { { TEXT("/Game/SakuraDragon"), TEXT(""), nullptr, 1.f, -90.f, N, 4.5f } };
	case EKind::Swordfiend:
		return { { TEXT("/Game/Monster"), TEXT("SKM_Monster"), nullptr, 1.f, -90.f, N, 2.5f } };
	case EKind::Sorceress:
		return { { TEXT("/Game/Fab/Creatures/DraconicSorceress"), TEXT("Object"), nullptr, 1.f, -90.f, N, 2.3f, true } };
	case EKind::DragonDemon:
		return { { TEXT("/Game/PolyReady/InfernalDragonDemon"), TEXT(""), nullptr, 1.f, -90.f, N, 5.f } };
	default:
		return {}; // the shrine and the lizards are built from shapes
	}
}

struct FKindBody
{
	USkeletalMesh* Mesh = nullptr;
	TArray<USkeletalMesh*> Parts;
	FFoundAnims Anims;
	float Scale = 1.f;
	float MeshYaw = -90.f;
	ELook Look = ELook::Natural;
};

FKindBody ResolveKind(EKind K)
{
	for (const FSource& S : SourcesFor(K))
	{
		USkeletalMesh* Mesh = FindMesh(S.Root, S.Keyword, S.Prefer);
		if (!Mesh)
		{
			continue;
		}
		FKindBody B;
		B.Mesh = Mesh;
		B.Anims = FindAnims(S.Root, Mesh);
		B.Scale = S.Scale;
		FBox Box = Mesh->GetBounds().GetBox();
		if (S.bParts && Mesh->GetSkeleton())
		{
			for (const FAssetData& A : AssetsUnder(S.Root, USkeletalMesh::StaticClass()))
			{
				USkeletalMesh* Part = Cast<USkeletalMesh>(A.GetAsset());
				if (Part && Part != Mesh && Part->GetSkeleton() == Mesh->GetSkeleton())
				{
					B.Parts.Add(Part);
					Box += Part->GetBounds().GetBox();
				}
			}
		}
		if (S.Fit > 0.f && Box.GetSize().Z > 1.f)
		{
			B.Scale = S.Fit * 100.f / Box.GetSize().Z;
		}
		B.MeshYaw = S.MeshYaw;
		B.Look = S.Look;
		if (!B.Anims.Idle && !B.Anims.Walk)
		{
			UE_LOG(LogSnowmanWorld, Warning, TEXT("Wildlife: %s mesh %s has no idle or walk clip, trying the next source"), KindName(K), *Mesh->GetPathName());
			continue;
		}
		UE_LOG(LogSnowmanWorld, Log, TEXT("Wildlife: %s = %s +%d parts, scale %.2f (idle %s, walk %s)"), KindName(K), *Mesh->GetPathName(), B.Parts.Num(), B.Scale,
			B.Anims.Idle ? *B.Anims.Idle->GetName() : TEXT("none"), B.Anims.Walk ? *B.Anims.Walk->GetName() : TEXT("none"));
		return B;
	}
	if (K != EKind::Shrine && K != EKind::Lizard)
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Wildlife: no body found for %s; skipped"), KindName(K));
	}
	return FKindBody();
}

// ---------------------------------------------------------------------------
// Placement.

bool GoodGround(const terrain::Generator& Gen, double X, double Y)
{
	const double H = Gen.Height(X, Y);
	if (H < Gen.GetParams().WaterLevel + 2.0 || Gen.Zones(X, Y).City > 0.02)
	{
		return false;
	}
	if (FVector2D::Distance(FVector2D(X, Y), FVector2D(terrain::TempleLayout::X, terrain::TempleLayout::Y)) < 130.0)
	{
		return false;
	}
	double Bump = 0.0;
	for (const FVector2D& O : { FVector2D(6, 0), FVector2D(-6, 0), FVector2D(0, 6), FVector2D(0, -6) })
	{
		Bump = FMath::Max(Bump, FMath::Abs(Gen.Height(X + O.X, Y + O.Y) - H));
	}
	return Bump < 4.0;
}

UStaticMeshComponent* AddShape(AActor* Owner, USceneComponent* Parent, SnowmanVisuals::EShape Shape, const FVector& Loc, const FRotator& Rot,
	const FVector& Scale, UMaterialInterface* Mat, bool bShadow = true)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner);
	M->SetStaticMesh(SnowmanVisuals::ShapeMesh(Shape));
	M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	M->SetCastShadow(bShadow);
	M->SetupAttachment(Parent);
	M->SetRelativeLocationAndRotation(Loc, Rot);
	M->SetRelativeScale3D(Scale);
	M->SetMaterial(0, Mat);
	M->RegisterComponent();
	return M;
}

void Decorate(AActor* Owner, USkeletalMeshComponent* Body, ELook Look)
{
	using namespace SnowmanVisuals;
	switch (Look)
	{
	case ELook::Ghost:
	{
		// A see-through, faintly glowing spirit: pale green-white, additive.
		const FLinearColor Pale = FMath::FRand() < 0.5f ? FLinearColor(0.45f, 0.95f, 0.75f) : FLinearColor(0.6f, 0.75f, 1.1f);
		PaintBody(Body, true, Pale);
		Body->SetCastShadow(false);
		break;
	}
	case ELook::Rot:
		PaintBody(Body, false, FLinearColor(0.07f, 0.075f, 0.055f));
		break;
	case ELook::Wraps:
		// Old linen wrappings, dusty and stained.
		PaintBody(Body, false, FLinearColor(0.36f, 0.3f, 0.21f));
		break;
	case ELook::Stone:
		PaintBody(Body, false, FLinearColor(0.2f, 0.2f, 0.21f));
		break;
	case ELook::Bone:
		PaintBody(Body, false, FLinearColor(0.5f, 0.46f, 0.37f));
		// Dark eye sockets with a cold glow.
		for (const float S : { 1.f, -1.f })
		{
			AddShape(Owner, Body, EShape::Sphere, FVector(S * 3.5f, 9.f, 163.f), FRotator::ZeroRotator, FVector(0.03f), MakeGlow(Owner, FLinearColor(0.4f, 0.9f, 1.f), 6.f), false);
		}
		break;
	case ELook::Fire:
		PaintBody(Body, true, FLinearColor(2.4f, 0.5f, 0.06f));
		Body->SetCastShadow(false);
		break;
	case ELook::Fairy:
	{
		// A wicked little fae: dark violet glow, wide glassy wings that flap.
		PaintBody(Body, true, FLinearColor(0.9f, 0.25f, 1.3f));
		Body->SetCastShadow(false);
		AWildCreature* C = Cast<AWildCreature>(Owner);
		for (const float S : { 1.f, -1.f })
		{
			USceneComponent* Hinge = NewObject<USceneComponent>(Owner);
			Hinge->SetupAttachment(Body);
			Hinge->SetRelativeLocation(FVector(S * 6.f, -10.f, 135.f));
			Hinge->RegisterComponent();
			AddShape(Owner, Hinge, EShape::Sphere, FVector(S * 45.f, -8.f, 15.f), FRotator(0.f, 0.f, S * -15.f), FVector(0.85f, 0.04f, 0.5f),
				MakeGlow(Owner, FLinearColor(0.7f, 0.3f, 1.f), 1.2f), false);
			AddShape(Owner, Hinge, EShape::Sphere, FVector(S * 32.f, -8.f, -22.f), FRotator(0.f, 0.f, S * 20.f), FVector(0.55f, 0.04f, 0.35f),
				MakeGlow(Owner, FLinearColor(0.5f, 0.2f, 0.9f), 1.f), false);
			if (C)
			{
				C->Wings.Add(Hinge);
			}
		}
		break;
	}
	case ELook::Leprechaun:
	{
		// Mannequin stand-in: a dark green coat, a tall buckled hat and a ginger
		// beard, placed in the body's own space (Z up, face toward +Y).
		PaintBody(Body, false, FLinearColor(0.06f, 0.24f, 0.07f));
		const FLinearColor HatGreen(0.02f, 0.08f, 0.025f);
		const FRotator R = FRotator::ZeroRotator;
		AddShape(Owner, Body, EShape::Cylinder, FVector(0, 2, 184), R, FVector(0.44f, 0.44f, 0.025f), MakeSolid(Owner, HatGreen));
		AddShape(Owner, Body, EShape::Cylinder, FVector(0, 2, 199), R, FVector(0.25f, 0.25f, 0.3f), MakeSolid(Owner, HatGreen));
		AddShape(Owner, Body, EShape::Cylinder, FVector(0, 2, 188), R, FVector(0.26f, 0.26f, 0.05f), MakeSolid(Owner, FLinearColor(0.02f, 0.015f, 0.01f)));
		AddShape(Owner, Body, EShape::Cube, FVector(0, 14.5f, 188), R, FVector(0.06f, 0.01f, 0.05f), MakeGlow(Owner, FLinearColor(1.f, 0.7f, 0.15f), 1.5f), false);
		AddShape(Owner, Body, EShape::Cone, FVector(0, 11, 150), FRotator(180.f, 0.f, 0.f), FVector(0.17f, 0.12f, 0.26f), MakeSolid(Owner, FLinearColor(0.45f, 0.12f, 0.03f)));
		break;
	}
	default:
		break;
	}
}

// The walking shrine: a weathered stone shrine on long black legs, a red glow
// in its niche and guttering candles on its roof. It lurches between graves.
void BuildShrine(AActor* Owner, USceneComponent* Body)
{
	using namespace SnowmanVisuals;
	UMaterialInterface* Stone = MakeSolid(Owner, FLinearColor(0.11f, 0.105f, 0.1f));
	UMaterialInterface* Dark = MakeSolid(Owner, FLinearColor(0.012f, 0.01f, 0.01f));
	UMaterialInterface* Moss = MakeSolid(Owner, FLinearColor(0.05f, 0.07f, 0.035f));
	const FRotator R = FRotator::ZeroRotator;
	// Legs: four spindly limbs splayed out under the base.
	for (int32 I = 0; I < 4; ++I)
	{
		const float A = 45.f + 90.f * I;
		const FVector Out(FMath::Cos(FMath::DegreesToRadians(A)), FMath::Sin(FMath::DegreesToRadians(A)), 0.f);
		const FRotator Tilt = FRotationMatrix::MakeFromZ(FVector(-Out.X * 0.45f, -Out.Y * 0.45f, 1.f)).Rotator();
		AddShape(Owner, Body, EShape::Cylinder, Out * 70.f + FVector(0, 0, 110), Tilt, FVector(0.07f, 0.07f, 2.4f), Dark);
	}
	AddShape(Owner, Body, EShape::Cube, FVector(0, 0, 240), R, FVector(1.5f, 1.5f, 0.35f), Stone);
	AddShape(Owner, Body, EShape::Cube, FVector(0, 0, 350), R, FVector(1.1f, 1.1f, 1.9f), Stone);
	AddShape(Owner, Body, EShape::Cube, FVector(0, 0, 452), R, FVector(1.5f, 1.5f, 0.18f), Moss);
	AddShape(Owner, Body, EShape::Cone, FVector(0, 0, 500), FRotator(0.f, 45.f, 0.f), FVector(1.25f, 1.25f, 0.8f), Stone);
	// The niche glows red from inside, facing forward (+X).
	AddShape(Owner, Body, EShape::Cube, FVector(52, 0, 360), R, FVector(0.08f, 0.55f, 0.9f), MakeGlow(Owner, FLinearColor(1.f, 0.08f, 0.03f), 3.f), false);
	for (const FVector& C : { FVector(55, 40, 470), FVector(55, -40, 470), FVector(-40, 50, 470) })
	{
		AddShape(Owner, Body, EShape::Cylinder, C, R, FVector(0.06f, 0.06f, 0.18f), MakeSolid(Owner, FLinearColor(0.5f, 0.47f, 0.4f)));
		AddShape(Owner, Body, EShape::Sphere, C + FVector(0, 0, 14), R, FVector(0.05f, 0.05f, 0.09f), MakeGlow(Owner, FLinearColor(1.f, 0.45f, 0.12f), 4.f), false);
	}
	UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
	L->SetupAttachment(Body);
	L->SetRelativeLocation(FVector(120, 0, 360));
	L->SetLightColor(FLinearColor(1.f, 0.15f, 0.06f));
	L->SetIntensity(5000.f);
	L->SetAttenuationRadius(1400.f);
	L->SetCastShadows(false);
	L->RegisterComponent();
}

// A creature frozen solid inside a block of ice, its pose held mid-step.
void EncaseInIce(AActor* Owner, USkeletalMeshComponent* Body)
{
	using namespace SnowmanVisuals;
	const USkeletalMesh* Mesh = Body->GetSkeletalMeshAsset();
	if (!Mesh)
	{
		return;
	}
	const FBoxSphereBounds B = Mesh->GetBounds();
	const FVector Size = B.BoxExtent * 2.f * FVector(1.25f, 1.25f, 1.12f) / 100.f;
	const FVector Center = B.Origin;
	AddShape(Owner, Body, EShape::Cube, Center, FRotator(0.f, FMath::FRandRange(-8.f, 8.f), FMath::FRandRange(-3.f, 3.f)), Size,
		MakeGlow(Owner, FLinearColor(0.3f, 0.55f, 0.8f), 0.32f), false);
	AddShape(Owner, Body, EShape::Cube, Center, FRotator::ZeroRotator, Size * 0.97f, MakeGlow(Owner, FLinearColor(0.6f, 0.8f, 1.f), 0.08f), false);
	AddShape(Owner, Body, EShape::Cube, FVector(Center.X, Center.Y, 10.f), FRotator(0.f, 20.f, 0.f), FVector(Size.X * 1.3f, Size.Y * 1.3f, 0.25f),
		MakeSolid(Owner, FLinearColor(0.55f, 0.65f, 0.75f)));
}

// Half-buried treasure in the desert: a dark chest and a spill of glowing gold.
void TreasurePile(AActor* Owner, const FVector& At, float Yaw)
{
	using namespace SnowmanVisuals;
	USceneComponent* Root = Owner->GetRootComponent();
	const FTransform T(FRotator(0.f, Yaw, 0.f), At);
	auto Put = [&](EShape Shape, const FVector& Loc, const FRotator& Rot, const FVector& Scale, UMaterialInterface* Mat, bool bShadow)
	{
		UStaticMeshComponent* M = AddShape(Owner, Root, Shape, FVector::ZeroVector, FRotator::ZeroRotator, Scale, Mat, bShadow);
		M->SetWorldLocationAndRotation(T.TransformPosition(Loc), T.TransformRotation(Rot.Quaternion()));
		M->SetWorldScale3D(Scale);
	};
	Put(EShape::Cube, FVector(0, 0, 18), FRotator(8.f, 0.f, 12.f), FVector(1.1f, 0.7f, 0.6f), MakeSolid(Owner, FLinearColor(0.09f, 0.05f, 0.025f)), true);
	Put(EShape::Cube, FVector(-10, 0, 52), FRotator(-35.f, 0.f, 12.f), FVector(1.1f, 0.7f, 0.12f), MakeSolid(Owner, FLinearColor(0.07f, 0.04f, 0.02f)), true);
	Put(EShape::Sphere, FVector(60, 25, 2), FRotator::ZeroRotator, FVector(1.3f, 1.0f, 0.22f), MakeGlow(Owner, FLinearColor(1.f, 0.7f, 0.2f), 1.6f), false);
	Put(EShape::Sphere, FVector(5, 0, 40), FRotator::ZeroRotator, FVector(0.9f, 0.55f, 0.15f), MakeGlow(Owner, FLinearColor(1.f, 0.72f, 0.2f), 2.f), false);
}

MobRoster::ERegion RegionOf(terrain::Zone Z)
{
	using MobRoster::ERegion;
	switch (Z)
	{
	case terrain::Zone::Bright: return ERegion::Bright;
	case terrain::Zone::Fae: return ERegion::Fae;
	case terrain::Zone::Haunted: return ERegion::Haunted;
	case terrain::Zone::Desert: return ERegion::Desert;
	case terrain::Zone::Peak: return ERegion::Peak;
	default: return ERegion::Wilds;
	}
}

// Pick a named variant of this kind for the region (falling back to any
// region), size it, and give hostile ones a faint aura at their feet in the
// variant's color.
void ApplyVariant(AWildCreature::FSetup& S, const TCHAR* Kind, MobRoster::ERegion Region, FRandomStream& Rng)
{
	TArray<const MobRoster::FMobType*> Types = MobRoster::Find(Kind, Region);
	if (Types.Num() == 0)
	{
		for (const MobRoster::FMobType& T : MobRoster::All())
		{
			if (FCString::Stricmp(T.Kind, Kind) == 0)
			{
				Types.Add(&T);
			}
		}
	}
	if (Types.Num() == 0)
	{
		return;
	}
	const MobRoster::FMobType* T = Types[Rng.RandHelper(Types.Num())];
	S.MobName = T->Name;
	S.MinLevel = T->MinLevel;
	S.MaxLevel = T->MaxLevel;
	S.Scale *= T->Scale;
}

void AddAura(AActor* Owner, USkeletalMeshComponent* Body, const FString& MobName)
{
	const MobRoster::FMobType* T = MobRoster::Named(MobName);
	if (!T || !T->bHostile)
	{
		return;
	}
	AddShape(Owner, Body, SnowmanVisuals::EShape::Sphere, FVector(0, 0, 3), FRotator::ZeroRotator, FVector(1.6f, 1.6f, 0.03f),
		SnowmanVisuals::MakeGlow(Owner, T->Aura, 0.35f), false);
}

// Bones where the ghouls feed: skulls, ribs and scattered long bones.
void Remains(AActor* Owner, const terrain::Generator& Gen, const FVector2D& AtM, FRandomStream& Rng)
{
	using namespace SnowmanVisuals;
	UMaterialInterface* Bone = MakeSolid(Owner, FLinearColor(0.42f, 0.38f, 0.3f));
	UMaterialInterface* Hole = MakeSolid(Owner, FLinearColor(0.01f, 0.01f, 0.01f));
	USceneComponent* Root = Owner->GetRootComponent();
	auto Put = [&](EShape Shape, const FVector& At, const FRotator& Rot, const FVector& Scale, UMaterialInterface* Mat)
	{
		UStaticMeshComponent* M = AddShape(Owner, Root, Shape, FVector::ZeroVector, FRotator::ZeroRotator, Scale, Mat);
		M->SetWorldLocationAndRotation(At, Rot);
		M->SetWorldScale3D(Scale);
	};
	for (int32 I = 0; I < 5; ++I)
	{
		const FVector2D P = AtM + FVector2D(Rng.FRandRange(-9.f, 9.f), Rng.FRandRange(-9.f, 9.f));
		const FVector G(P.X * WildUU, P.Y * WildUU, Gen.Height(P.X, P.Y) * WildUU);
		const float Yaw = Rng.FRandRange(0.f, 360.f);
		const FRotator R(0.f, Yaw, Rng.FRandRange(-20.f, 20.f));
		// Skull: cranium, jaw, two dark sockets.
		Put(EShape::Sphere, G + FVector(0, 0, 11), R, FVector(0.22f, 0.19f, 0.2f), Bone);
		Put(EShape::Cube, G + R.RotateVector(FVector(8, 0, 3)), R, FVector(0.12f, 0.13f, 0.06f), Bone);
		Put(EShape::Sphere, G + R.RotateVector(FVector(9, 4, 13)), R, FVector(0.05f, 0.05f, 0.05f), Hole);
		Put(EShape::Sphere, G + R.RotateVector(FVector(9, -4, 13)), R, FVector(0.05f, 0.05f, 0.05f), Hole);
		// A few long bones and a curve of ribs.
		for (int32 B = 0; B < 3; ++B)
		{
			const FVector O(Rng.FRandRange(-90.f, 90.f), Rng.FRandRange(-90.f, 90.f), 3.f);
			Put(EShape::Cylinder, G + O, FRotator(90.f, Rng.FRandRange(0.f, 360.f), 0.f), FVector(0.05f, 0.05f, 0.45f), Bone);
		}
		if (I % 2 == 0)
		{
			for (int32 Rib = 0; Rib < 5; ++Rib)
			{
				Put(EShape::Cylinder, G + R.RotateVector(FVector(-40.f - Rib * 9.f, 30.f, 8.f)), FRotator(70.f, Yaw + 90.f, 0.f), FVector(0.03f, 0.03f, 0.35f), Bone);
			}
		}
	}
}

// A black pot brimming with glowing gold where a leprechaun band camps.
void PotOfGold(AActor* Owner, const FVector& At)
{
	using namespace SnowmanVisuals;
	auto Piece = [&](EShape Shape, const FVector& Loc, const FVector& Scale, UMaterialInterface* Mat)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner);
		M->SetStaticMesh(ShapeMesh(Shape));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetupAttachment(Owner->GetRootComponent());
		M->SetWorldLocation(At + Loc);
		M->SetWorldScale3D(Scale);
		M->SetMaterial(0, Mat);
		M->RegisterComponent();
	};
	Piece(EShape::Sphere, FVector(0, 0, 32), FVector(0.75f, 0.75f, 0.62f), MakeSolid(Owner, FLinearColor(0.015f, 0.015f, 0.018f)));
	Piece(EShape::Cylinder, FVector(0, 0, 62), FVector(0.62f, 0.62f, 0.06f), MakeSolid(Owner, FLinearColor(0.02f, 0.02f, 0.022f)));
	Piece(EShape::Sphere, FVector(0, 0, 66), FVector(0.56f, 0.56f, 0.2f), MakeGlow(Owner, FLinearColor(1.f, 0.72f, 0.18f), 2.5f));
	UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
	L->SetupAttachment(Owner->GetRootComponent());
	L->SetWorldLocation(At + FVector(0, 0, 110));
	L->SetLightColor(FLinearColor(1.f, 0.72f, 0.3f));
	L->SetIntensity(2500.f);
	L->SetAttenuationRadius(900.f);
	L->SetCastShadows(false);
	L->RegisterComponent();
}

APawn* PlayerPawn(const UWorld* World)
{
	const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
	return PC ? PC->GetPawn() : nullptr;
}
} // namespace

// ===========================================================================
// AWildCreature

AWildCreature::AWildCreature()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Body->bEnableUpdateRateOptimizations = true; // fewer anim updates further away
	PrimaryActorTick.bStartWithTickEnabled = false; // ASnowmanWildlife wakes the ones near the player
	Body->bCastDynamicShadow = true;
}

void AWildCreature::Init(const terrain::Generator* InGen, const FSetup& InSetup, int32 Seed)
{
	Gen = InGen;
	Setup = InSetup;
	Rng.Initialize(Seed);
	IdleAnim = Setup.Idle;
	WalkAnim = Setup.Walk;

	// The body is the root: the mesh's own facing (MeshYaw) is folded into the
	// actor's yaw every tick.
	Body->SetSkeletalMesh(Setup.Mesh);
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Body->SetWorldScale3D(FVector(Setup.Scale));
	for (USkeletalMesh* Part : Setup.Parts)
	{
		USkeletalMeshComponent* P = NewObject<USkeletalMeshComponent>(this);
		P->SetupAttachment(Body);
		P->SetSkeletalMesh(Part);
		P->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		P->SetLeaderPoseComponent(Body);
		P->RegisterComponent();
	}
	Body->SetCachedMaxDrawDistance(Setup.ViewDistance);

	Yaw = Rng.FRandRange(0.f, 360.f);
	Clock = Rng.FRandRange(0.f, 10.f);
	SetActorLocationAndRotation(FVector(Setup.Home.X, Setup.Home.Y, GroundZ(Setup.Home.X, Setup.Home.Y) + Setup.Hover), FRotator(0.f, Yaw + Setup.MeshYaw, 0.f));
	if (Rng.FRand() < 0.5f && (WalkAnim || Setup.bGlide))
	{
		StartWalk();
	}
	else
	{
		StartIdle();
	}
	if (const UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(Body->GetSingleNodeInstance() ? IdleAnim.Get() : nullptr))
	{
		Body->SetPosition(Rng.FRandRange(0.f, Seq->GetPlayLength()), false); // don't all breathe in step
	}
}

namespace
{
// Ground on a specific actor under (X, Y), tracing down from around TopZ.
bool SurfaceAt(const UWorld* World, const AActor* Surface, double X, double Y, float TopZ, double& OutZ)
{
	if (!World || !Surface)
	{
		return false;
	}
	FHitResult Hit;
	FCollisionQueryParams Params(TEXT("WildSurface"), true);
	if (World->LineTraceSingleByChannel(Hit, FVector(X, Y, TopZ + 20000.0), FVector(X, Y, TopZ - 40000.0), ECC_WorldStatic, Params)
		&& Hit.GetActor() == Surface)
	{
		OutZ = Hit.ImpactPoint.Z;
		return true;
	}
	return false;
}
} // namespace

double AWildCreature::GroundZ(double X, double Y) const
{
	if (Setup.Cave)
	{
		return Setup.Cave->CavernFloor(X / WildUU, Y / WildUU) * WildUU;
	}
	if (Setup.Surface.IsValid())
	{
		double Z;
		return SurfaceAt(GetWorld(), Setup.Surface.Get(), X, Y, Setup.TraceTopZ, Z) ? Z : GetActorLocation().Z - Setup.Hover;
	}
	return Gen ? Gen->Height(X / WildUU, Y / WildUU) * WildUU : GetActorLocation().Z;
}

bool AWildCreature::PathClear(const FVector2D& Here, const FVector2D& Fwd, float DeltaSeconds)
{
	// The ground check samples terrain noise several times, so look 3 m
	// ahead a few times a second instead of every step.
	CheckIn -= DeltaSeconds;
	if (CheckIn <= 0.f)
	{
		CheckIn = 0.4f;
		const FVector2D Ahead = Here + Fwd * 300.f;
		bAheadOk = Walkable(Ahead.X, Ahead.Y);
	}
	return bAheadOk;
}

void AWildCreature::SetAwake(bool bAwake)
{
	if (bStatic || bAwake == bAwakeNow)
	{
		return;
	}
	bAwakeNow = bAwake;
	SetActorTickEnabled(bAwake);
	Body->bPauseAnims = !bAwake;
}

void AWildCreature::MakeStatic()
{
	bStatic = true;
	SetActorTickEnabled(false);
	Body->Stop();
}

bool AWildCreature::Walkable(double X, double Y) const
{
	if (Setup.Cave)
	{
		const double MX = X / WildUU, MY = Y / WildUU;
		return Setup.Cave->InCavern(MX, MY) && Setup.Cave->CavernFloor(MX, MY) > terrain::CaveLayout::LavaLevel + 0.5;
	}
	if (Setup.Surface.IsValid())
	{
		double Z;
		// Stay on the island and off its steep edges.
		return SurfaceAt(GetWorld(), Setup.Surface.Get(), X, Y, Setup.TraceTopZ, Z) && FMath::Abs(Z - GetActorLocation().Z + Setup.Hover) < 300.0;
	}
	return Gen && GoodGround(*Gen, X / WildUU, Y / WildUU);
}

void AWildCreature::StartIdle()
{
	bWalking = false;
	if (!IdleAnim && !Setup.bGlide)
	{
		StartWalk(); // walk-only creature: keep moving
		return;
	}
	if (IdleAnim)
	{
		Body->PlayAnimation(IdleAnim, true);
	}
	StateTime = Rng.FRandRange(4.f, 13.f);
}

void AWildCreature::StartWalk()
{
	const float Speed = Setup.WalkSpeed * Setup.Scale;
	if ((!WalkAnim && !Setup.bGlide) || Speed <= 0.f)
	{
		if (IdleAnim)
		{
			Body->PlayAnimation(IdleAnim, true);
		}
		bWalking = false;
		StateTime = 1e6f; // only an idle clip: stand and breathe
		return;
	}
	const FVector Here = GetActorLocation();
	for (int32 Try = 0; Try < 10; ++Try)
	{
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		const float D = Setup.RoamRadius * FMath::Sqrt(Rng.FRand());
		const FVector2D P = Setup.Home + FVector2D(FMath::Cos(A), FMath::Sin(A)) * D;
		if (FVector2D::Distance(P, FVector2D(Here)) > 400.f && Walkable(P.X, P.Y))
		{
			Target = P;
			bWalking = true;
			if (WalkAnim)
			{
				Body->PlayAnimation(WalkAnim, true);
			}
			StateTime = FVector2D::Distance(P, FVector2D(Here)) / Speed * 1.6f + 3.f;
			return;
		}
	}
	if (IdleAnim)
	{
		Body->PlayAnimation(IdleAnim, true);
	}
	bWalking = false;
	StateTime = Rng.FRandRange(3.f, 6.f);
}

void AWildCreature::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 I = 0; I < Wings.Num(); ++I)
	{
		const float Side = (I % 2 == 0) ? 1.f : -1.f;
		Wings[I]->SetRelativeRotation(FRotator(0.f, 0.f, Side * (20.f + 35.f * FMath::Sin(Clock * 22.f))));
	}
	FVector Here = GetActorLocation();
	if (Setup.bHostile && UpdateHostile(DeltaSeconds, Here))
	{
		return;
	}
	StateTime -= DeltaSeconds;
	if (bWalking)
	{
		const FVector2D To = Target - FVector2D(Here);
		if (To.Size() < 120.f || StateTime <= 0.f)
		{
			StartIdle();
		}
		else
		{
			const float Want = FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X));
			Yaw = FMath::FixedTurn(Yaw, Want, 110.f * DeltaSeconds);
			const FVector2D Fwd(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
			const FVector2D Next = FVector2D(Here) + Fwd * Setup.WalkSpeed * Setup.Scale * DeltaSeconds;
			if (PathClear(FVector2D(Here), Fwd, DeltaSeconds))
			{
				Here = FVector(Next.X, Next.Y, Here.Z);
			}
			else
			{
				StartIdle();
			}
		}
	}
	else if (StateTime <= 0.f)
	{
		StartWalk();
	}
	Here.Z = GroundZ(Here.X, Here.Y) + Setup.Hover + Setup.Bob * FMath::Sin(Clock * 0.9f);
	SetActorLocationAndRotation(Here, FRotator(0.f, Yaw + Setup.MeshYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
}

bool AWildCreature::UpdateHostile(float DeltaSeconds, FVector& Here)
{
	UWorld* World = GetWorld();
	const float Now = World->GetTimeSeconds();
	APlayerController* RawPC = World->GetFirstPlayerController();
	ASnowmanPlayerController* PC = Cast<ASnowmanPlayerController>(RawPC);
	const APawn* Player = RawPC ? RawPC->GetPawn() : nullptr;

	if (bEngaged)
	{
		// Clear the fight's ring once the duel is over and the player has moved
		// on, then come back to life at home a while later.
		AEncounterActor* E = Fight.Get();
		const bool bInDuel = PC && PC->IsInDuel();
		if (E && !bInDuel && (!Player || FVector::Dist2D(Player->GetActorLocation(), E->GetActorLocation()) > 3000.f))
		{
			E->Destroy();
			Fight = nullptr;
			RespawnAt = Now + 90.f;
		}
		else if (!E && RespawnAt <= 0.f)
		{
			RespawnAt = Now + 90.f;
		}
		if (!Fight.IsValid() && RespawnAt > 0.f && Now >= RespawnAt)
		{
			bEngaged = false;
			RespawnAt = 0.f;
			SetActorHiddenInGame(false);
			Here = FVector(Setup.Home.X, Setup.Home.Y, GroundZ(Setup.Home.X, Setup.Home.Y) + Setup.Hover);
			SetActorLocation(Here);
			StartIdle();
		}
		return true;
	}
	if (!PC || !Player || PC->IsInDuel())
	{
		if (bChasing)
		{
			bChasing = false;
			StartIdle();
		}
		return false;
	}
	const FVector2D Me(Here);
	const FVector2D You(Player->GetActorLocation());
	const float Dist = FVector2D::Distance(Me, You);
	const float FromHome = FVector2D::Distance(Me, Setup.Home);
	if (!bChasing)
	{
		if (Dist > Setup.AggroRange)
		{
			return false;
		}
		bChasing = true;
		bWalking = true;
		if (WalkAnim)
		{
			Body->PlayAnimation(WalkAnim, true);
			Body->SetPlayRate(1.4f);
		}
	}
	// Give up when the player outruns it or it strays far from home.
	if (Dist > Setup.AggroRange * 2.f || FromHome > Setup.RoamRadius + 6000.f)
	{
		bChasing = false;
		Body->SetPlayRate(1.f);
		Target = Setup.Home;
		StateTime = FromHome / FMath::Max(Setup.WalkSpeed * Setup.Scale, 50.f) + 5.f;
		if (WalkAnim)
		{
			Body->PlayAnimation(WalkAnim, true);
		}
		return false;
	}
	if (Dist < 380.f + 70.f * Setup.Scale)
	{
		Engage(PC, Player);
		return true;
	}
	// Charge straight at the player.
	const FVector2D To = You - Me;
	const float Want = FMath::RadiansToDegrees(FMath::Atan2(To.Y, To.X));
	Yaw = FMath::FixedTurn(Yaw, Want, 240.f * DeltaSeconds);
	const FVector2D Fwd(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)));
	const FVector2D Next = Me + Fwd * FMath::Max(Setup.WalkSpeed * Setup.Scale, 150.f) * 1.5f * DeltaSeconds;
	if (PathClear(Me, Fwd, DeltaSeconds))
	{
		Here = FVector(Next.X, Next.Y, Here.Z);
	}
	Here.Z = GroundZ(Here.X, Here.Y) + Setup.Hover + Setup.Bob * FMath::Sin(Clock * 0.9f);
	SetActorLocationAndRotation(Here, FRotator(0.f, Yaw + Setup.MeshYaw, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
	return true;
}

void AWildCreature::Engage(ASnowmanPlayerController* PC, const APawn* Player)
{
	// The ring goes down between the two of them, the player on the near side
	// facing the creature's side.
	const FVector From = Player->GetActorLocation();
	FVector Dir = GetActorLocation() - From;
	Dir.Z = 0.f;
	Dir = Dir.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		Dir = Player->GetActorForwardVector().GetSafeNormal2D();
	}
	const FVector C = From + Dir * 450.f;
	const FTransform Where(Dir.Rotation(), FVector(C.X, C.Y, GroundZ(C.X, C.Y) + 100.f));
	AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
		ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!E)
	{
		return;
	}
	E->Theme = (AEncounterActor::ETheme)Setup.Theme;
	if (!Setup.MobName.IsEmpty())
	{
		E->Tags.Add(FName(*(TEXT("Mob:") + Setup.MobName)));
		E->Tags.Add(FName(*FString::Printf(TEXT("Lvl:%d"), FMath::RandRange(Setup.MinLevel, FMath::Max(Setup.MinLevel, Setup.MaxLevel)))));
	}
	// The duel shows this exact creature (Branden: "the enemy I'm fighting").
	E->SetCreatureLook(Body, Setup.MeshYaw, Setup.Idle);
	E->FinishSpawning(Where);
	bChasing = false;
	bWalking = false;
	bEngaged = true;
	RespawnAt = 0.f;
	Fight = E;
	Body->SetPlayRate(1.f);
	SetActorHiddenInGame(true);
	PC->StartDuel(E);
}

// ===========================================================================
// AWildDrake

AWildDrake::AWildDrake()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Body->bCastDynamicShadow = true;
}

FVector2D AWildDrake::PathAt(double A) const
{
	const FVector2D Local(FMath::Cos(A) * Flight.Radii.X, FMath::Sin(A) * Flight.Radii.Y);
	return Flight.Center + Local.GetRotated(Flight.Tilt);
}

void AWildDrake::Init(const terrain::Generator* InGen, USkeletalMesh* Mesh, UAnimationAsset* Fly, float Scale, float MeshYaw, const FFlight& InFlight)
{
	Gen = InGen;
	Flight = InFlight;
	Angle = Flight.Phase;
	MeshYawOffset = MeshYaw;
	Body->SetSkeletalMesh(Mesh);
	Body->SetWorldScale3D(FVector(Scale));
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	if (Fly)
	{
		Body->PlayAnimation(Fly, true);
		Body->SetPlayRate(0.85f); // big wings beat slower
		if (const UAnimSequenceBase* Seq = Cast<UAnimSequenceBase>(Fly))
		{
			Body->SetPosition(FMath::FRandRange(0.f, Seq->GetPlayLength()), false);
		}
	}
	const FVector2D P = PathAt(Angle);
	Altitude = (Gen ? FMath::Max(Gen->Height(P.X, P.Y), Gen->GetParams().WaterLevel) : 0.0) + Flight.Clearance;
	Tick(0.f);
}

void AWildDrake::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Gen)
	{
		return;
	}
	const double MeanR = 0.5 * (Flight.Radii.X + Flight.Radii.Y);
	const double Step = Flight.Speed * DeltaSeconds / FMath::Max(MeanR, 1.0);
	const float PrevYaw = GetActorRotation().Yaw - MeshYawOffset;
	Angle += Step;

	const double Dir = Flight.Speed >= 0.f ? 1.0 : -1.0;
	const FVector2D P = PathAt(Angle);
	const FVector2D Tangent = (PathAt(Angle + Dir * 0.002) - P).GetSafeNormal();

	// Look ahead so the drake climbs before a ridge, not into it.
	double Ground = Gen->GetParams().WaterLevel;
	for (const double Ahead : { 0.0, 120.0, 260.0 })
	{
		const FVector2D Q = P + Tangent * Ahead;
		Ground = FMath::Max(Ground, Gen->Height(Q.X, Q.Y));
	}
	const double Want = Ground + Flight.Clearance;
	const double OldAlt = Altitude;
	Altitude = FMath::FInterpTo(Altitude, Want, DeltaSeconds, Want > Altitude ? 0.6f : 0.25f);
	const double Climb = DeltaSeconds > 0.f ? (Altitude - OldAlt) / DeltaSeconds : 0.0;

	const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(Tangent.Y, Tangent.X));
	const float Pitch = FMath::Clamp(FMath::RadiansToDegrees(FMath::Atan2(Climb, FMath::Abs(Flight.Speed))), -18.f, 22.f);
	const float YawRate = DeltaSeconds > 0.f ? FMath::FindDeltaAngleDegrees(PrevYaw, Yaw) / DeltaSeconds : 0.f;
	Bank = FMath::FInterpTo(Bank, FMath::Clamp(YawRate * 2.5f, -32.f, 32.f), DeltaSeconds, 1.5f);

	SetActorLocationAndRotation(FVector(P.X * WildUU, P.Y * WildUU, Altitude * WildUU), FRotator(Pitch, Yaw + MeshYawOffset, Bank));
}

// ===========================================================================
// ASnowmanWildlife

ASnowmanWildlife::ASnowmanWildlife()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.25f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanWildlife::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	// Only creatures near the player tick and animate (a few dozen at most);
	// everything else stands frozen. One cheap distance pass four times a second.
	const APawn* P = PlayerPawn(GetWorld());
	if (!P)
	{
		return;
	}
	const FVector At = P->GetActorLocation();
	for (int32 I = Creatures.Num() - 1; I >= 0; --I)
	{
		AWildCreature* C = Creatures[I].Get();
		if (!C)
		{
			Creatures.RemoveAtSwap(I);
			continue;
		}
		const float Range = C->WakeRange();
		C->SetAwake(C->IsEngaged() || FVector::DistSquared2D(C->GetActorLocation(), At) < Range * Range);
	}
}

void ASnowmanWildlife::Build(const ASnowmanTerrain& Terrain)
{
	int32 On = 1;
	FParse::Value(FCommandLine::Get(), TEXT("-Wildlife="), On);
	if (!On || !Terrain.GetGenerator())
	{
		return;
	}
	SpawnDrakes(*Terrain.GetGenerator());
	SpawnRoamers(Terrain);
	SpawnLavaLife(Terrain);
	for (TActorIterator<AWildCreature> It(GetWorld()); It; ++It)
	{
		Creatures.Add(*It);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Wildlife: %d creatures, only those near the player tick"), Creatures.Num());
}

void ASnowmanWildlife::SpawnDrakes(const terrain::Generator& Gen)
{
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DragonMeshPath);
	if (!Mesh)
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Wildlife: drake mesh not found at %s; no dragons in the sky"), SpellFx::DragonMeshPath);
		return;
	}
	UAnimationAsset* Fly = LoadObject<UAnimationAsset>(nullptr, SpellFx::DragonFlyPath);

	using L = terrain::ZoneLayout;
	struct FPlan { AWildDrake::FFlight Flight; float Scale; };
	const FPlan Plans[] = {
		// Circling above the start camp, so the first thing you see is a dragon.
		{ { FVector2D(160, 90), FVector2D(620, 420), 15.f, 24.f, 85.f, 0.0f }, 1.3f },
		// A huge one sweeping the whole map.
		{ { FVector2D(0, 0), FVector2D(3000, 2150), 25.f, 36.f, 170.f, 2.0f }, 2.2f },
		{ { FVector2D(0, 0), FVector2D(2400, 2900), -40.f, -31.f, 140.f, 4.4f }, 1.6f },
		// Over the Haunted Forest, the desert and Sunmeadow.
		{ { FVector2D(L::HauntedX, L::HauntedY), FVector2D(1100, 700), -30.f, 28.f, 120.f, 3.0f }, 1.5f },
		{ { FVector2D(L::DesertX, L::DesertY), FVector2D(800, 600), 10.f, -26.f, 120.f, 0.5f }, 1.4f },
		{ { FVector2D(L::BrightX, L::BrightY), FVector2D(1000, 760), 50.f, 25.f, 190.f, 5.0f }, 1.5f },
	};
	int32 Made = 0;
	for (const FPlan& Plan : Plans)
	{
		AWildDrake* D = GetWorld()->SpawnActor<AWildDrake>(AWildDrake::StaticClass(), FTransform::Identity);
		if (D)
		{
			D->Init(&Gen, Mesh, Fly, Plan.Scale, SpellFx::DragonMeshYaw, Plan.Flight);
			++Made;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Wildlife: %d drakes in the sky"), Made);
}

void ASnowmanWildlife::SpawnRoamers(const ASnowmanTerrain& Terrain)
{
	using terrain::Zone;
	using L = terrain::ZoneLayout;
	const terrain::Generator& Gen = *Terrain.GetGenerator();

	FKindBody Bodies[(int32)EKind::Count];
	for (int32 K = 0; K < (int32)EKind::Count; ++K)
	{
		Bodies[K] = ResolveKind((EKind)K);
	}

	// Bands per zone: kind, where, how many bands, members per band, roam radius (m).
	// Zone::City stands for "any zone" (the cities themselves are always kept clear).
	struct FBand { EKind Kind; Zone Where; double X, Y, R; int32 Bands; int32 Members; float Roam; };
	const FBand Plans[] = {
		// A taste of the world within sight of the start camp.
		{ EKind::Orc, Zone::City, 120, 70, 25, 1, 3, 35.f },
		{ EKind::Leprechaun, Zone::City, -95, 85, 15, 1, 3, 18.f },
		{ EKind::Unicorn, Zone::City, 70, -130, 20, 1, 2, 30.f },
		{ EKind::Ogre, Zone::City, -140, -100, 20, 1, 1, 40.f },
		{ EKind::Troll, Zone::City, -60, -210, 25, 1, 2, 35.f },
		{ EKind::Cyclops, Zone::City, 260, 190, 40, 1, 1, 60.f },
		// The Haunted Forest: wraiths and banshees drifting through the dead
		// woods, ghoul packs, walking shrines, and a few trolls.
		{ EKind::Wraith, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 10, 1, 45.f },
		{ EKind::Banshee, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 9, 1, 50.f },
		{ EKind::Ghoul, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 14, 3, 35.f },
		{ EKind::Zombie, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 14, 4, 30.f },
		{ EKind::Skeleton, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 12, 3, 35.f },
		{ EKind::PlagueReaper, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 4, 1, 50.f },
		{ EKind::Grimhound, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 8, 3, 60.f },
		{ EKind::Spider, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 7, 2, 35.f },
		{ EKind::Shrine, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.8, 3, 1, 60.f },
		{ EKind::Troll, Zone::Haunted, L::HauntedX, L::HauntedY, L::HauntedR * 0.9, 3, 2, 50.f },
		// Sunmeadow, the bright whimsical side: leprechaun folk and unicorn herds.
		{ EKind::Leprechaun, Zone::Bright, L::BrightX, L::BrightY, L::BrightR * 0.9, 6, 3, 25.f },
		{ EKind::Unicorn, Zone::Bright, L::BrightX, L::BrightY, L::BrightR * 0.9, 5, 3, 60.f },
		// The wilds between zones: orc warbands, lone ogres, a few cyclopes.
		{ EKind::Orc, Zone::Wilds, 0, 0, 2600, 6, 3, 45.f },
		{ EKind::Swordfiend, Zone::Wilds, 0, 0, 2600, 5, 2, 50.f },
		{ EKind::Centaur, Zone::Wilds, 0, 0, 2600, 4, 3, 70.f },
		{ EKind::Reptilian, Zone::Wilds, 0, 0, 2600, 3, 2, 50.f },
		{ EKind::Ogre, Zone::Wilds, 0, 0, 2600, 4, 1, 60.f },
		{ EKind::Cyclops, Zone::Wilds, 0, 0, 2600, 2, 1, 80.f },
		// Wyvern Peak belongs to its white dragon alone (Branden): no roamers there.
		// The desert: big lizards skittering over the dunes, orc raiders, a cyclops.
		{ EKind::Lizard, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 12, 2, 50.f },
		{ EKind::Mummy, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 6, 3, 30.f },
		{ EKind::Chitin, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 5, 2, 45.f },
		{ EKind::Reptilian, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 7, 2, 50.f },
		{ EKind::Orc, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 4, 3, 45.f },
		{ EKind::Cyclops, Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 1, 1, 80.f },
		// The Fairy Glade: unicorns.
		{ EKind::Unicorn, Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 3, 2, 40.f },
		// Evil fairies swarming the glade, and mushroom demons if claimed.
		{ EKind::Fairy, Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 9, 3, 30.f },
		{ EKind::MushroomDemon, Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 5, 2, 30.f },
		{ EKind::Sorceress, Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 3, 1, 35.f },
		{ EKind::SakuraDragon, Zone::Bright, L::BrightX, L::BrightY, L::BrightR * 0.9, 3, 1, 80.f },
		{ EKind::Centaur, Zone::Bright, L::BrightX, L::BrightY, L::BrightR * 0.9, 5, 3, 70.f },
	};

	// Branden wants every area full of mobs: scale the band counts (-WildDensity=).
	float Density = 1.7f;
	FParse::Value(FCommandLine::Get(), TEXT("-WildDensity="), Density);

	FRandomStream Rng(9177);
	TArray<FVector2D> Taken;
	auto FindSpot = [&](Zone Where, double X, double Y, double R, double Sep, bool bAnyZone, double MinHeight, FVector2D& Out) -> bool
	{
		for (int32 Try = 0; Try < 400; ++Try)
		{
			const double A = Rng.FRandRange(0.f, 2.f * PI);
			const double D = R * FMath::Sqrt(Rng.FRand());
			const FVector2D P(X + FMath::Cos(A) * D, Y + FMath::Sin(A) * D);
			if (!GoodGround(Gen, P.X, P.Y) || (!bAnyZone && Gen.ZoneAt(P.X, P.Y) != Where) || Gen.Height(P.X, P.Y) < MinHeight)
			{
				continue;
			}
			// Leave the spawn meadow and the trails to the player; spread bands out.
			if (P.Size() < 55.0 || terrain::ZoneLayout::InElfVillage(P.X, P.Y, 30.0) || Gen.TrailDistance(P.X, P.Y) < terrain::Generator::TrailEdge + 4.0)
			{
				continue;
			}
			bool bFar = true;
			for (const FVector2D& Q : Taken)
			{
				bFar &= FVector2D::Distance(P, Q) > Sep;
			}
			if (bFar)
			{
				Taken.Add(P);
				Out = P;
				return true;
			}
		}
		return false;
	};

	int32 Counts[(int32)EKind::Count] = {};
	for (const FBand& Plan : Plans)
	{
		const FKindBody& B = Bodies[(int32)Plan.Kind];
		const bool bBuilt = Plan.Kind == EKind::Shrine || Plan.Kind == EKind::Lizard;
		if (Plan.Kind == EKind::Sentinel || Plan.Kind == EKind::StoneGiant)
		{
			continue; // island only, placed below
		}
		if (!B.Mesh && !bBuilt)
		{
			continue;
		}
		const bool bShowcase = Plan.Where == Zone::City;
		const int32 Bands = bShowcase ? Plan.Bands : FMath::Max(1, FMath::RoundToInt(Plan.Bands * Density));
		for (int32 Band = 0; Band < Bands; ++Band)
		{
			FVector2D P;
			if (!FindSpot(Plan.Where, Plan.X, Plan.Y, Plan.R, bShowcase ? 40.0 : 95.0, bShowcase, -1e9, P))
			{
				break;
			}
			if (Plan.Kind == EKind::Ghoul)
			{
				Remains(this, Gen, P, Rng);
			}
			if (Plan.Kind == EKind::Leprechaun)
			{
				PotOfGold(this, FVector(P.X * WildUU, P.Y * WildUU, Gen.Height(P.X, P.Y) * WildUU));
			}
			for (int32 M = 0; M < Plan.Members; ++M)
			{
				AWildCreature::FSetup S;
				S.Mesh = B.Mesh;
				S.Parts = B.Parts;
				S.Idle = B.Anims.Idle;
				S.Walk = B.Anims.Walk;
				S.Scale = B.Scale * Rng.FRandRange(0.92f, 1.08f);
				S.MeshYaw = B.MeshYaw;
				S.WalkSpeed = B.Anims.WalkSpeed;
				S.RoamRadius = Plan.Roam * WildUU;
				S.ViewDistance = 30000.f;
				S.Home = (P + FVector2D(Rng.FRandRange(-6.f, 6.f), Rng.FRandRange(-6.f, 6.f))) * WildUU;
				{
					using T = AEncounterActor::ETheme;
					const Zone Z = Gen.ZoneAt(S.Home.X / WildUU, S.Home.Y / WildUU);
					const T Theme = Z == Zone::Haunted ? T::Haunted : Z == Zone::Bright ? T::Bright : Z == Zone::Peak ? T::Peak
						: Z == Zone::Desert ? T::Desert : Z == Zone::Fae ? T::Fae : T::Wilds;
					S.Theme = (uint8)Theme;
					// Everything roaming wants a fight, except unicorns and the leprechaun folk.
					S.bHostile = Plan.Kind != EKind::Unicorn && Plan.Kind != EKind::Leprechaun;
					S.AggroRange = Plan.Kind == EKind::Cyclops ? 2600.f : 1800.f;
					ApplyVariant(S, KindName(Plan.Kind), bShowcase ? MobRoster::ERegion::Wilds : RegionOf(Z), Rng);
				}
				switch (Plan.Kind)
				{
				case EKind::Cyclops: S.ViewDistance = 90000.f; break;
				case EKind::Leprechaun: S.ViewDistance = 25000.f; break;
				case EKind::Fairy: S.bGlide = true; S.WalkSpeed = 260.f; S.Hover = 140.f; S.Bob = 50.f; S.ViewDistance = 25000.f; break;
				case EKind::Wraith: S.bGlide = true; S.WalkSpeed = 90.f; S.Hover = 45.f; S.Bob = 25.f; break;
				case EKind::Banshee: S.bGlide = true; S.WalkSpeed = 120.f; S.Hover = 110.f; S.Bob = 45.f; break;
				case EKind::Shrine: S.bGlide = true; S.WalkSpeed = 45.f; S.Bob = 12.f; S.MeshYaw = 0.f; S.Scale = Rng.FRandRange(1.3f, 1.7f); S.ViewDistance = 60000.f; break;
				case EKind::Lizard: S.bGlide = true; S.WalkSpeed = 260.f; S.MeshYaw = 0.f; S.Scale = Rng.FRandRange(1.3f, 2.0f); S.ViewDistance = 30000.f; break;
				default: break;
				}
				AWildCreature* C = Plan.Kind == EKind::Lizard
					? GetWorld()->SpawnActor<AWildLizard>(AWildLizard::StaticClass(), FTransform::Identity)
					: GetWorld()->SpawnActor<AWildCreature>(AWildCreature::StaticClass(), FTransform::Identity);
				if (!C)
				{
					continue;
				}
				C->Init(&Gen, S, Rng.RandHelper(1 << 30));
				if (Plan.Kind == EKind::Shrine)
				{
					BuildShrine(C, C->GetBody());
				}
				else if (AWildLizard* Liz = Cast<AWildLizard>(C))
				{
					Liz->BuildBody(Rng.FRand() < 0.5f ? FLinearColor(0.26f, 0.19f, 0.1f) : FLinearColor(0.17f, 0.15f, 0.09f));
				}
				else
				{
					Decorate(C, C->GetBody(), B.Look);
				}
				AddAura(C, C->GetBody(), S.MobName);
				++Counts[(int32)Plan.Kind];
			}
		}
	}

	// Frozen creatures in blocks of ice high on Wyvern Peak, poses held mid-step.
	int32 Frozen = 0;
	const EKind FrozenKinds[] = { EKind::Troll, EKind::Ogre, EKind::Orc, EKind::Cyclops, EKind::Ghoul, EKind::Wraith };
	// Off for now: Branden wants nothing on the Peak but the white dragon.
	for (int32 I = 0; I < 0; ++I)
	{
		const FKindBody& B = Bodies[(int32)FrozenKinds[I % UE_ARRAY_COUNT(FrozenKinds)]];
		FVector2D P;
		if (!B.Mesh || !(FindSpot(Zone::Peak, L::PeakX, L::PeakY, L::PeakR, 60.0, false, 300.0, P) || FindSpot(Zone::Peak, L::PeakX, L::PeakY, L::PeakR, 60.0, false, -1e9, P)))
		{
			continue;
		}
		AWildCreature::FSetup S;
		S.Mesh = B.Mesh;
		S.Parts = B.Parts;
		S.Idle = B.Anims.Walk ? B.Anims.Walk : B.Anims.Idle;
		S.Scale = FMath::Min(B.Scale, 2.4f);
		S.MeshYaw = B.MeshYaw;
		S.Home = P * WildUU;
		S.ViewDistance = 50000.f;
		if (AWildCreature* C = GetWorld()->SpawnActor<AWildCreature>(AWildCreature::StaticClass(), FTransform::Identity))
		{
			C->Init(&Gen, S, Rng.RandHelper(1 << 30));
			C->MakeStatic();
			EncaseInIce(C, C->GetBody());
			++Frozen;
		}
	}

	// The elf village: unicorn steeds in the paddock and trickster folk around
	// the moonwell plaza. Peaceful, they stay close to their spots.
	int32 Villagers = 0;
	for (TActorIterator<ASnowmanElfVillage> It(GetWorld()); It; ++It)
	{
		const TArray<FVector>& Spots = It->GetCreatureSpots();
		for (int32 I = 0; I < Spots.Num(); ++I)
		{
			const bool bPaddock = I >= 6; // the village lists 6 plaza spots, then the paddock
			const EKind Kind = bPaddock ? EKind::Unicorn : EKind::Leprechaun;
			const FKindBody& B = Bodies[(int32)Kind];
			if (!B.Mesh || (!bPaddock && I % 2 == 1))
			{
				continue;
			}
			AWildCreature::FSetup S;
			S.Mesh = B.Mesh;
			S.Parts = B.Parts;
			S.Idle = B.Anims.Idle;
			S.Walk = B.Anims.Walk;
			S.Scale = B.Scale * Rng.FRandRange(0.94f, 1.06f);
			S.MeshYaw = B.MeshYaw;
			S.WalkSpeed = B.Anims.WalkSpeed;
			S.RoamRadius = bPaddock ? 700.f : 500.f;
			S.ViewDistance = 30000.f;
			S.Home = FVector2D(Spots[I]);
			if (AWildCreature* C = GetWorld()->SpawnActor<AWildCreature>(AWildCreature::StaticClass(), FTransform::Identity))
			{
				C->Init(&Gen, S, Rng.RandHelper(1 << 30));
				Decorate(C, C->GetBody(), B.Look);
				++Villagers;
			}
		}
	}

	// The floating island: bigger, harder monsters than below. Sky sentinels
	// and stone giants walking its meadows (found by tracing onto the island).
	int32 Islanders = 0;
	for (TActorIterator<ASnowmanFloatingIsland> It(GetWorld()); It; ++It)
	{
		AActor* Island = *It;
		const FVector Mid = Island->GetActorLocation();
		FVector Origin, Extent;
		Island->GetActorBounds(false, Origin, Extent);
		const float IslandR = FMath::Min(Extent.X, Extent.Y);
		const float TopZ = Origin.Z + Extent.Z;
		struct FIslandBand { EKind Kind; int32 Count; };
		const FIslandBand IslandPlans[] = { { EKind::Sentinel, 8 }, { EKind::StoneGiant, 4 }, { EKind::Troll, 3 } };
		for (const FIslandBand& IP : IslandPlans)
		{
			const FKindBody& B = Bodies[(int32)IP.Kind];
			if (!B.Mesh)
			{
				continue;
			}
			for (int32 N = 0, Try = 0; N < IP.Count && Try < 200; ++Try)
			{
				const float A = Rng.FRandRange(0.f, 2.f * PI);
				const float D = IslandR * 0.65f * FMath::Sqrt(Rng.FRand());
				const FVector2D P(Mid.X + FMath::Cos(A) * D, Mid.Y + FMath::Sin(A) * D);
				double Z;
				if (!SurfaceAt(GetWorld(), Island, P.X, P.Y, TopZ, Z))
				{
					continue;
				}
				AWildCreature::FSetup S;
				S.Mesh = B.Mesh;
				S.Parts = B.Parts;
				S.Idle = B.Anims.Idle;
				S.Walk = B.Anims.Walk;
				S.Scale = B.Scale * (IP.Kind == EKind::Troll ? 1.25f : 1.f) * Rng.FRandRange(0.95f, 1.1f);
				S.MeshYaw = B.MeshYaw;
				S.WalkSpeed = B.Anims.WalkSpeed;
				S.RoamRadius = IslandR * 0.35f;
				S.ViewDistance = 90000.f;
				S.Home = P;
				S.Surface = Island;
				S.TraceTopZ = TopZ;
				S.bHostile = true;
				S.Theme = (uint8)AEncounterActor::ETheme::Peak; // hard mode
				S.AggroRange = 2400.f;
				ApplyVariant(S, KindName(IP.Kind), MobRoster::ERegion::Island, Rng);
				if (AWildCreature* C = GetWorld()->SpawnActor<AWildCreature>(AWildCreature::StaticClass(), FTransform::Identity))
				{
					C->Init(&Gen, S, Rng.RandHelper(1 << 30));
					Decorate(C, C->GetBody(), B.Look);
					AddAura(C, C->GetBody(), S.MobName);
					++Islanders;
					++N;
				}
			}
		}
	}

	// The Fairy Glade: swarms of fairy lights drifting between the trees.
	int32 Swarms = 0;
	const FLinearColor FaeColors[] = { FLinearColor(0.5f, 0.85f, 1.f), FLinearColor(1.f, 0.55f, 0.9f), FLinearColor(0.7f, 1.f, 0.6f), FLinearColor(1.f, 0.85f, 0.45f) };
	for (int32 I = 0; I < 14; ++I)
	{
		FVector2D P;
		if (FindSpot(Zone::Fae, L::FaeX, L::FaeY, L::FaeR, 45.0, false, -1e9, P))
		{
			if (AWildSprites* W = GetWorld()->SpawnActor<AWildSprites>(AWildSprites::StaticClass(), FTransform::Identity))
			{
				W->Init(FVector(P.X * WildUU, P.Y * WildUU, Gen.Height(P.X, P.Y) * WildUU + 180.0), FaeColors[I % UE_ARRAY_COUNT(FaeColors)], 14);
				++Swarms;
			}
		}
	}

	// Treasure half-buried in the dunes.
	int32 Treasure = 0;
	for (int32 I = 0; I < 8; ++I)
	{
		FVector2D P;
		if (FindSpot(Zone::Desert, L::DesertX, L::DesertY, L::DesertR, 90.0, false, -1e9, P))
		{
			TreasurePile(this, FVector(P.X * WildUU, P.Y * WildUU, Gen.Height(P.X, P.Y) * WildUU - 15.0), Rng.FRandRange(0.f, 360.f));
			++Treasure;
		}
	}

	FString Summary;
	for (int32 K = 0; K < (int32)EKind::Count; ++K)
	{
		Summary += FString::Printf(TEXT("%s%d %s"), K ? TEXT(", ") : TEXT(""), Counts[K], KindName((EKind)K));
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Wildlife roaming: %s; %d frozen in ice, %d treasure piles, %d elf village creatures, %d on the floating island, %d fairy swarms"),
		*Summary, Frozen, Treasure, Villagers, Islanders, Swarms);
}

// ===========================================================================
// AWildLizard

void AWildLizard::BuildBody(const FLinearColor& Skin)
{
	using namespace SnowmanVisuals;
	USceneComponent* Root = GetBody();
	UMaterialInterface* Hide = MakeSolid(this, Skin);
	UMaterialInterface* Belly = MakeSolid(this, Skin * 1.6f);
	UMaterialInterface* Dark = MakeSolid(this, Skin * 0.5f);
	// Head to tail tip along -X. Sizes in cm for a 2.4 m desert monitor.
	struct FSeg { float Length, Width, Height; UMaterialInterface* Mat; EShape Shape; };
	const FSeg Segs[] = {
		{ 26, 16, 11, Hide, EShape::Sphere },  // head
		{ 18, 13, 11, Hide, EShape::Sphere },  // neck
		{ 30, 26, 17, Hide, EShape::Sphere },  // chest
		{ 30, 28, 17, Hide, EShape::Sphere },  // belly
		{ 26, 20, 13, Dark, EShape::Sphere },  // hips
		{ 28, 13, 9, Hide, EShape::Sphere },   // tail
		{ 28, 9, 7, Dark, EShape::Sphere },
		{ 28, 6, 5, Hide, EShape::Sphere },
		{ 26, 4, 3, Dark, EShape::Sphere },
	};
	for (const FSeg& G : Segs)
	{
		Spine.Add(AddShape(this, Root, G.Shape, FVector::ZeroVector, FRotator::ZeroRotator, FVector(G.Length * 1.35f, G.Width, G.Height) / 100.f, G.Mat));
	}
		// Eyes on the head (offsets are in the head's squashed space, so the eye
	// keeps its own round size).
	for (const float Side : { 1.f, -1.f })
	{
		UStaticMeshComponent* Eye = AddShape(this, Spine[0], EShape::Sphere, FVector(23, Side * 37, 30), FRotator::ZeroRotator, FVector(0.035f),
			MakeGlow(this, FLinearColor(0.9f, 0.6f, 0.1f), 1.2f), false);
		Eye->SetUsingAbsoluteScale(true);
		Eye->SetWorldScale3D(FVector(0.035f * GetActorScale3D().X));
	}
	// Legs at the chest and the hips, splayed out sideways.
	for (const int32 Seg : { 2, 4 })
	{
		for (const float Side : { 1.f, -1.f })
		{
			USceneComponent* Hip = NewObject<USceneComponent>(this);
			Hip->SetupAttachment(Root);
			Hip->RegisterComponent();
			AddShape(this, Hip, EShape::Cylinder, FVector(0, Side * 16, -6), FRotator(0.f, 0.f, Side * 55.f), FVector(0.07f, 0.07f, 0.32f), Belly);
			AddShape(this, Hip, EShape::Sphere, FVector(4, Side * 30, -16), FRotator::ZeroRotator, FVector(0.14f, 0.09f, 0.04f), Dark);
			Hip->ComponentTags.Add(Seg == 2 ? TEXT("Front") : TEXT("Back"));
			Legs.Add(Hip);
		}
	}
	Tick(0.f);
}

void AWildLizard::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Spine.Num() == 0)
	{
		return;
	}
	const bool bMoving = IsWalking();
	Gait += DeltaSeconds * (bMoving ? 11.f : 1.5f);
	const float Sway = bMoving ? 9.f : 1.5f;
	// Lay the segments head to tail, each swaying a little later than the last.
	float X = 70.f;
	const float BodyZ = 18.f;
	TArray<FVector> Points;
	for (int32 I = 0; I < Spine.Num(); ++I)
	{
		const float Weight = FMath::Abs(I - 3) / 3.f + 0.3f; // middle sways least, tail most
		const float Y = Sway * Weight * FMath::Sin(Gait - I * 0.7f);
		const float Z = BodyZ - FMath::Max(0, I - 5) * 3.f;
		Points.Add(FVector(X, Y, Z));
		X -= 24.f;
	}
	for (int32 I = 0; I < Spine.Num(); ++I)
	{
		const FVector Ahead = I == 0 ? Points[0] + (Points[0] - Points[1]) : Points[I - 1];
		const FVector Dir = (Ahead - Points[I]).GetSafeNormal();
		Spine[I]->SetRelativeLocationAndRotation(Points[I], Dir.Rotation());
	}
	for (int32 I = 0; I < Legs.Num(); ++I)
	{
		const bool bFront = Legs[I]->ComponentHasTag(TEXT("Front"));
		const FVector At = Points[bFront ? 2 : 4];
		// Diagonal pairs step together.
		const float Phase = ((I == 0 || I == 3) ? 0.f : PI);
		Legs[I]->SetRelativeLocationAndRotation(At, FRotator(0.f, (bMoving ? 35.f : 4.f) * FMath::Sin(Gait + Phase), 0.f));
	}
}

// ===========================================================================
// Lava life in the underworld

void ASnowmanWildlife::SpawnLavaLife(const ASnowmanTerrain& Terrain)
{
	const terrain::CaveLayout* Cave = Terrain.GetCave();
	if (!Cave)
	{
		return;
	}
	using C = terrain::CaveLayout;
	const double Lava = C::LavaLevel;
	const float LavaZ = float(Lava * WildUU);
	// Deep enough lava everywhere along a loop, and clear of the causeway.
	auto LoopInLava = [&](double X, double Y, double R) -> bool
	{
		for (int32 I = 0; I < 16; ++I)
		{
			const double A = 2.0 * PI * I / 16;
			for (const double D : { R - 5.0, R + 5.0 })
			{
				const double PX = X + FMath::Cos(A) * D, PY = Y + FMath::Sin(A) * D;
				if (!Cave->InCavern(PX, PY) || Cave->CavernFloor(PX, PY) > Lava - 0.3 || Cave->OnCauseway(PX, PY, 6.0))
				{
					return false;
				}
			}
		}
		return true;
	};

	FRandomStream Rng(6661);
	int32 Serpents = 0;
	// One great serpent patrols the moat around the castle walls.
	const double MoatR = 0.5 * (C::MoatInner + C::MoatOuter);
	if (AWildLavaSerpent* S = GetWorld()->SpawnActor<AWildLavaSerpent>(AWildLavaSerpent::StaticClass(), FTransform::Identity))
	{
		S->Init(FVector(Cave->CastleX() * WildUU, Cave->CastleY() * WildUU, LavaZ), float(MoatR * WildUU), LavaZ, 1.8f, 0.05f);
		++Serpents;
	}
	// More in the lava lakes, favoring the ones you can see from the causeway.
	TArray<FVector2D> Taken;
	for (int32 Try = 0; Try < 6000 && Serpents < 12; ++Try)
	{
		const double X = Cave->CenterX + Rng.FRandRange(float(-C::HalfSize * 0.85), float(C::HalfSize * 0.85));
		const double Y = Cave->CenterY + Rng.FRandRange(float(-C::HalfSize * 0.85), float(C::HalfSize * 0.85));
		const double R = Rng.FRandRange(14.f, 32.f);
		const double FromPath = FMath::Abs(Y - Cave->CenterY - Cave->CausewayBend(X));
		if (FromPath > (Try < 3000 ? 400.0 : 2000.0) || FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave->CastleX(), Cave->CastleY())) < C::MoatOuter + 60.0)
		{
			continue;
		}
		bool bFar = true;
		for (const FVector2D& Q : Taken)
		{
			bFar &= FVector2D::Distance(Q, FVector2D(X, Y)) > 160.0;
		}
		if (!bFar || !LoopInLava(X, Y, R))
		{
			continue;
		}
		if (AWildLavaSerpent* S = GetWorld()->SpawnActor<AWildLavaSerpent>(AWildLavaSerpent::StaticClass(), FTransform::Identity))
		{
			const float Dir = Rng.FRand() < 0.5f ? 1.f : -1.f;
			S->Init(FVector(X * WildUU, Y * WildUU, LavaZ), float(R * WildUU), LavaZ, Rng.FRandRange(0.9f, 1.4f), Dir * Rng.FRandRange(0.12f, 0.2f));
			Taken.Add(FVector2D(X, Y));
			++Serpents;
		}
	}

	// Demons rising out of the lava within sight of the causeway: the Infernal
	// Dragon Demon if it's imported, else a giant Rampage burning from within.
	USkeletalMesh* DemonMesh = LoadObject<USkeletalMesh>(nullptr, SpellFx::DemonMeshPath);
	UAnimationAsset* DemonIdle = DemonMesh ? LoadObject<UAnimationAsset>(nullptr, SpellFx::DemonIdlePath) : nullptr;
	float DemonScale = SpellFx::DemonScale * 2.2f;
	float DemonYaw = SpellFx::DemonYawOffset;
	bool bBurning = false;
	if (!DemonMesh)
	{
		DemonMesh = FindMesh(TEXT("/Game/ParagonRampage"), TEXT("Rampage"), nullptr);
		DemonIdle = DemonMesh ? FindAnims(TEXT("/Game/ParagonRampage"), DemonMesh).Idle : nullptr;
		DemonScale = 3.6f;
		DemonYaw = -90.f;
		bBurning = true;
	}
	int32 Demons = 0;
	for (int32 Try = 0; Try < 3000 && Demons < 4; ++Try)
	{
		const double X = Cave->CenterX + Rng.FRandRange(float(-C::HalfSize * 0.6), float(C::HalfSize * 0.5));
		const double Side = Rng.FRand() < 0.5f ? 1.0 : -1.0;
		const double Y = Cave->CenterY + Cave->CausewayBend(X) + Side * Rng.FRandRange(90.f, 220.f);
		if (!LoopInLava(X, Y, 14.0))
		{
			continue;
		}
		bool bFar = true;
		for (const FVector2D& Q : Taken)
		{
			bFar &= FVector2D::Distance(Q, FVector2D(X, Y)) > 120.0;
		}
		if (!bFar)
		{
			continue;
		}
		// Face the causeway.
		const float Yaw = Side > 0.0 ? -90.f : 90.f;
		AWildLavaDemon* D = GetWorld()->SpawnActor<AWildLavaDemon>(AWildLavaDemon::StaticClass(), FTransform::Identity);
		if (D && D->Init(DemonMesh, DemonIdle, DemonScale, DemonYaw, bBurning, FVector(X * WildUU, Y * WildUU, LavaZ), LavaZ, Yaw))
		{
			Taken.Add(FVector2D(X, Y));
			++Demons;
		}
		else if (D)
		{
			D->Destroy();
			break; // no demon mesh imported
		}
	}
	// Demons walking the dry rock along the causeway: big hell brutes and
	// sorcerers (free PolyReady demons once claimed; burning stand-ins until then).
	int32 Fiends = 0;
	for (const EKind Kind : { EKind::HellBrute, EKind::HellSorcerer, EKind::DragonDemon, EKind::Spider })
	{
		const FKindBody B = ResolveKind(Kind);
		if (!B.Mesh)
		{
			continue;
		}
		for (int32 N = 0, Try = 0; N < 14 && Try < 4000; ++Try)
		{
			const double X = Cave->CenterX + Rng.FRandRange(float(-C::HalfSize * 0.75), float(C::HalfSize * 0.45));
			const double Y = Cave->CenterY + Cave->CausewayBend(X) + Rng.FRandRange(-160.f, 160.f);
			if (!Cave->InCavern(X, Y) || Cave->CavernFloor(X, Y) < Lava + 1.0)
			{
				continue;
			}
			bool bFar = true;
			for (const FVector2D& Q : Taken)
			{
				bFar &= FVector2D::Distance(Q, FVector2D(X, Y)) > 70.0;
			}
			if (!bFar)
			{
				continue;
			}
			AWildCreature::FSetup S;
			S.Mesh = B.Mesh;
			S.Parts = B.Parts;
			S.Idle = B.Anims.Idle;
			S.Walk = B.Anims.Walk;
			S.Scale = B.Scale * Rng.FRandRange(0.95f, 1.1f);
			S.MeshYaw = B.MeshYaw;
			S.WalkSpeed = B.Anims.WalkSpeed;
			S.RoamRadius = 3500.f;
			S.ViewDistance = 80000.f;
			S.Home = FVector2D(X, Y) * WildUU;
			S.Cave = Cave;
			S.bHostile = true;
			S.Theme = (uint8)AEncounterActor::ETheme::Demon;
			S.AggroRange = 2200.f;
			ApplyVariant(S, KindName(Kind), MobRoster::ERegion::Underworld, Rng);
			if (AWildCreature* Cr = GetWorld()->SpawnActor<AWildCreature>(AWildCreature::StaticClass(), FTransform::Identity))
			{
				Cr->Init(nullptr, S, Rng.RandHelper(1 << 30));
				Decorate(Cr, Cr->GetBody(), B.Look);
				AddAura(Cr, Cr->GetBody(), S.MobName);
				Taken.Add(FVector2D(X, Y));
				++N;
				++Fiends;
			}
		}
	}

	// Lava worms coiled on dry rock by the lava, each guarding a duel ring:
	// walk up to one to fight it.
	int32 Worms = 0;
	for (int32 Try = 0; Try < 6000 && Worms < 4; ++Try)
	{
		const double X = Cave->CenterX + Rng.FRandRange(float(-C::HalfSize * 0.7), float(C::HalfSize * 0.4));
		const double Side = Rng.FRand() < 0.5f ? 1.0 : -1.0;
		const double Y = Cave->CenterY + Cave->CausewayBend(X) + Side * Rng.FRandRange(60.f, 260.f);
		if (!Cave->InCavern(X, Y) || Cave->OnCauseway(X, Y, 20.0))
		{
			continue;
		}
		// Dry, level rock for the ring, with lava close by for the worm to have come from.
		const double H = Cave->CavernFloor(X, Y);
		bool bOk = H > Lava + 1.0;
		bool bLavaNear = false;
		for (int32 I = 0; I < 8 && bOk; ++I)
		{
			const double A = 2.0 * PI * I / 8;
			const double Near = Cave->CavernFloor(X + FMath::Cos(A) * 12.0, Y + FMath::Sin(A) * 12.0);
			bOk &= Near > Lava + 0.5 && FMath::Abs(Near - H) < 3.0;
			bLavaNear |= Cave->CavernFloor(X + FMath::Cos(A) * 45.0, Y + FMath::Sin(A) * 45.0) < Lava;
		}
		bool bFar = true;
		for (const FVector2D& Q : Taken)
		{
			bFar &= FVector2D::Distance(Q, FVector2D(X, Y)) > 150.0;
		}
		if (!bOk || !bLavaNear || !bFar)
		{
			continue;
		}
		const float FaceCauseway = Side > 0.0 ? -90.f : 90.f;
		const FVector Ring(X * WildUU, Y * WildUU, (H + 1.0) * WildUU);
		const FTransform Where(FRotator(0.f, FaceCauseway + 180.f, 0.f), Ring);
		if (AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			E->Theme = AEncounterActor::ETheme::Demon;
			const TArray<const MobRoster::FMobType*> WormTypes = MobRoster::Find(TEXT("lava worm"), MobRoster::ERegion::Underworld);
			if (WormTypes.Num() > 0)
			{
				const MobRoster::FMobType* T = WormTypes[Rng.RandHelper(WormTypes.Num())];
				E->Tags.Add(FName(*(FString(TEXT("Mob:")) + T->Name)));
				E->Tags.Add(FName(*FString::Printf(TEXT("Lvl:%d"), Rng.RandRange(T->MinLevel, T->MaxLevel))));
			}
			E->FinishSpawning(Where);
		}
		// The worm lies coiled just beyond the enemies' side of the ring.
		const FVector2D Away = FVector2D(0.0, -Side);
		const FVector2D Coil = FVector2D(X, Y) + Away * 14.0;
		if (AWildLavaSerpent* W = GetWorld()->SpawnActor<AWildLavaSerpent>(AWildLavaSerpent::StaticClass(), FTransform::Identity))
		{
			W->Init(FVector(Coil.X * WildUU, Coil.Y * WildUU, Cave->CavernFloor(Coil.X, Coil.Y) * WildUU), 450.f, LavaZ, 1.3f, 0.f);
			W->Coil(FaceCauseway);
			Taken.Add(FVector2D(X, Y));
			++Worms;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Wildlife underworld: %d lava serpents, %d lava demons, %d lava worm duels, %d walking demons"), Serpents, Demons, Worms, Fiends);
}

AWildLavaSerpent::AWildLavaSerpent()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AWildLavaSerpent::Init(const FVector& CenterCm, float RadiusCm, float LavaZCm, float InSize, float InSpeed)
{
	using namespace SnowmanVisuals;
	Center = CenterCm;
	Radius = RadiusCm;
	LavaZ = LavaZCm;
	Size = InSize;
	Speed = InSpeed;
	Angle = FMath::FRandRange(0.f, 2.f * PI);
	Clock = FMath::FRandRange(0.f, 20.f);
	SetActorLocation(Center);

	UMaterialInterface* Crust = MakeSolid(this, FLinearColor(0.035f, 0.02f, 0.015f));
	UMaterialInterface* Molten = MakeGlow(this, FLinearColor(1.f, 0.32f, 0.04f), 4.f);
	UMaterialInterface* Eye = MakeGlow(this, FLinearColor(1.f, 0.85f, 0.3f), 12.f);
	constexpr int32 Count = 22;
	for (int32 I = 0; I < Count; ++I)
	{
		const float T = float(I) / (Count - 1);
		const float W = (I == 0 ? 1.15f : FMath::Lerp(1.f, 0.3f, T)) * 1.6f; // meters across
		USceneComponent* Seg = NewObject<USceneComponent>(this);
		Seg->SetupAttachment(RootComponent);
		Seg->RegisterComponent();
		Seg->SetRelativeScale3D(FVector(Size));
		// Glowing molten body under a cracked dark crust on the back.
		AddShape(this, Seg, EShape::Sphere, FVector::ZeroVector, FRotator::ZeroRotator, FVector(W * 1.3f, W, W * 0.95f), Molten, false);
		AddShape(this, Seg, EShape::Sphere, FVector(0, 0, W * 22.f), FRotator::ZeroRotator, FVector(W * 1.2f, W * 0.85f, W * 0.55f), Crust);
		if (I % 2 == 0 && I > 0 && I < Count - 4)
		{
			AddShape(this, Seg, EShape::Cone, FVector(0, 0, W * 48.f), FRotator(-25.f, 0.f, 0.f), FVector(W * 0.25f, W * 0.15f, W * 0.55f), Crust);
		}
		if (I == 0)
		{
			// Horns and blazing eyes on the head.
			for (const float S : { 1.f, -1.f })
			{
				AddShape(this, Seg, EShape::Cone, FVector(-30.f, S * 45.f, 60.f), FRotator(-55.f, 0.f, S * 20.f), FVector(0.22f, 0.22f, 0.9f), Crust);
				AddShape(this, Seg, EShape::Sphere, FVector(60.f, S * 42.f, 30.f), FRotator::ZeroRotator, FVector(0.22f, 0.22f, 0.16f), Eye, false);
			}
			UPointLightComponent* L = NewObject<UPointLightComponent>(this);
			L->SetupAttachment(Seg);
			L->SetRelativeLocation(FVector(0, 0, 250));
			L->SetLightColor(FLinearColor(1.f, 0.4f, 0.1f));
			L->SetIntensity(30000.f);
			L->SetAttenuationRadius(3500.f);
			L->SetCastShadows(false);
			L->RegisterComponent();
		}
		Segments.Add(Seg);
	}
	Tick(0.f);
}

void AWildLavaSerpent::Coil(float FaceYaw)
{
	bCoiled = true;
	Face = FaceYaw;
	Tick(0.f);
}

void AWildLavaSerpent::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	if (bCoiled)
	{
		// Body in a spiral on the ground, the front third reared up, swaying,
		// head facing Face.
		const int32 N = Segments.Num();
		const int32 Rear = N / 3;
		const float Sway = FMath::Sin(Clock * 0.8f) * 12.f;
		for (int32 I = 0; I < N; ++I)
		{
			FVector P;
			FRotator R;
			if (I < Rear)
			{
				// Rising neck: from the coil up to the head, curving toward Face.
				const float T = 1.f - float(I) / Rear; // 1 at the head
				const float Yaw = Face + Sway * T;
				const FVector Fwd = FRotator(0.f, Yaw, 0.f).Vector();
				P = Center + Fwd * (T * 180.f * Size) + FVector(0, 0, (60.f + T * 420.f + FMath::Sin(Clock * 1.3f) * 25.f * T) * Size);
				R = FRotator(I == 0 ? -20.f : 55.f * T, Yaw, 0.f);
			}
			else
			{
				const float T = float(I - Rear) / FMath::Max(1, N - Rear);
				const float A = FMath::DegreesToRadians(Face) + T * 2.f * PI * 1.4f;
				const float Rad = Radius * (1.f - 0.55f * T);
				P = Center + FVector(FMath::Cos(A) * Rad, FMath::Sin(A) * Rad, 45.f * Size);
				R = FRotator(0.f, FMath::RadiansToDegrees(A) + 90.f, 0.f);
			}
			Segments[I]->SetWorldLocationAndRotation(P, R);
		}
		return;
	}
	Angle += Speed * DeltaSeconds;
	const float Dir = Speed >= 0.f ? 1.f : -1.f;
	const float Spacing = 130.f * Size / Radius; // radians between segments
	// A slow wave runs down the body: the head surfaces and dives, the coils follow.
	for (int32 I = 0; I < Segments.Num(); ++I)
	{
		const float A = Angle - Dir * Spacing * I;
		const FVector P = Center + FVector(FMath::Cos(A) * Radius, FMath::Sin(A) * Radius, 0.f);
		const float Wave = FMath::Sin(Clock * 0.6f - I * 0.45f);
		const float Z = LavaZ + Size * (Wave * 260.f - 40.f);
		const FVector Tangent(-FMath::Sin(A) * Dir, FMath::Cos(A) * Dir, 0.f);
		const float Slope = -FMath::Cos(Clock * 0.6f - I * 0.45f) * 0.6f;
		const FRotator Rot = FRotationMatrix::MakeFromX(Tangent + FVector(0, 0, Slope)).Rotator();
		Segments[I]->SetWorldLocationAndRotation(FVector(P.X, P.Y, Z), Rot);
	}
}

AWildLavaDemon::AWildLavaDemon()
{
	PrimaryActorTick.bCanEverTick = true;
	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
	Glow = CreateDefaultSubobject<UPointLightComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Body);
	Glow->SetLightColor(FLinearColor(1.f, 0.3f, 0.06f));
	Glow->SetAttenuationRadius(4000.f);
	Glow->SetCastShadows(false);
}

bool AWildLavaDemon::Init(USkeletalMesh* Mesh, UAnimationAsset* Idle, float Scale, float MeshYaw, bool bBurning, const FVector& AtCm, float LavaZCm, float Yaw)
{
	if (!Mesh)
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Wildlife: no demon or Rampage mesh; no lava demons"));
		return false;
	}
	Body->SetSkeletalMesh(Mesh);
	Body->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	if (Idle)
	{
		Body->PlayAnimation(Idle, true);
	}
	if (bBurning)
	{
		PaintBody(Body, true, FLinearColor(2.2f, 0.55f, 0.08f)); // a silhouette of fire
	}
	Body->SetWorldScale3D(FVector(Scale));
	Height = Mesh->GetBounds().BoxExtent.Z * 2.f * Scale;
	Base = AtCm;
	LavaZ = LavaZCm;
	Cycle = FMath::FRandRange(26.f, 40.f);
	Clock = FMath::FRandRange(0.f, Cycle);
	Glow->SetRelativeLocation(FVector(0, 0, 150.f / Scale));
	SetActorRotation(FRotator(0.f, Yaw + MeshYaw, 0.f));
	Tick(0.f);
	return true;
}

void AWildLavaDemon::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock = FMath::Fmod(Clock + DeltaSeconds, Cycle);
	// Under 40% of the cycle, rise over 5 s, stand ~35%, sink over 5 s.
	const float Up = FMath::Clamp((Clock - 0.4f * Cycle) / 5.f, 0.f, 1.f) * FMath::Clamp((Cycle - Clock) / 5.f, 0.f, 1.f);
	const float Ease = FMath::SmoothStep(0.f, 1.f, Up);
	// Fully under, the top of the head sits a little below the lava; risen, the
	// body is out to the waist.
	const float Z = LavaZ - Height * 1.05f + Ease * Height * 0.62f;
	SetActorLocation(FVector(Base.X, Base.Y, Z));
	Body->SetVisibility(Ease > 0.01f);
	Glow->SetIntensity(Ease * 60000.f);
}

// ===========================================================================
// AWildSprites

AWildSprites::AWildSprites()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void AWildSprites::Init(const FVector& CenterCm, const FLinearColor& Color, int32 Count)
{
	using namespace SnowmanVisuals;
	Center = CenterCm;
	SetActorLocation(Center);
	UMaterialInterface* Glow = MakeGlow(this, Color, 6.f);
	for (int32 I = 0; I < Count; ++I)
	{
		UStaticMeshComponent* M = AddShape(this, RootComponent, EShape::Sphere, FVector::ZeroVector, FRotator::ZeroRotator, FVector(0.06f), Glow, false);
		Motes.Add(M);
		// Per mote: orbit radius, height, speed.
		Seeds.Add(FVector(FMath::FRandRange(150.f, 700.f), FMath::FRandRange(-120.f, 250.f), FMath::FRandRange(0.25f, 0.7f) * (FMath::FRand() < 0.5f ? -1.f : 1.f)));
	}
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetupAttachment(RootComponent);
	L->SetLightColor(Color);
	L->SetIntensity(4000.f);
	L->SetAttenuationRadius(1600.f);
	L->SetCastShadows(false);
	L->RegisterComponent();
	Clock = FMath::FRandRange(0.f, 50.f);
}

void AWildSprites::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (int32 I = 0; I < Motes.Num(); ++I)
	{
		const FVector& S = Seeds[I];
		const float A = Clock * S.Z + I * 1.7f;
		const float R = S.X * (0.8f + 0.2f * FMath::Sin(Clock * 0.9f + I));
		const FVector P(FMath::Cos(A) * R, FMath::Sin(A * 1.3f) * R, S.Y + 60.f * FMath::Sin(Clock * 2.1f + I * 0.6f));
		Motes[I]->SetRelativeLocation(P);
		// Twinkle.
		Motes[I]->SetRelativeScale3D(FVector(0.04f + 0.03f * (0.5f + 0.5f * FMath::Sin(Clock * 6.f + I * 2.3f))));
	}
}

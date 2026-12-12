#include "WeaponBuilder.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "GameFramework/Actor.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace SnowmanWeapons
{
using SnowmanVisuals::EShape;

const TArray<FWeaponDef>& All()
{
	static const TArray<FWeaponDef> Defs = {
		{ TEXT("ashwood_wand"), EWeaponType::Wand, EWeapon::Common, TEXT("Ashwood Wand"), TEXT("Smoke-dark wood, a leather wrap, a dim ember tip.") },
		{ TEXT("graveiron_wand"), EWeaponType::Wand, EWeapon::Legendary, TEXT("Grave-Iron Wand"), TEXT("Black iron around a bone core. The glow leaks out of a crack.") },
		{ TEXT("wyrmtooth"), EWeaponType::Wand, EWeapon::Relic, TEXT("Wyrmtooth"), TEXT("A single curved drake fang bound in old gold."), TEXT("Wyrm's Breath"), TEXT("sunfall") },

		{ TEXT("pilgrim_staff"), EWeaponType::Staff, EWeapon::Common, TEXT("Pilgrim's Staff"), TEXT("A knotted walking staff with an iron foot and a hanging charm.") },
		{ TEXT("stormspire"), EWeaponType::Staff, EWeapon::Legendary, TEXT("Stormspire"), TEXT("A tall iron staff split into two prongs. Arcs crawl between them.") },
		{ TEXT("hollow_oak"), EWeaponType::Staff, EWeapon::Relic, TEXT("The Hollow Oak"), TEXT("A living branch. A light beats inside its hollow knot."), TEXT("Heartwood") },

		{ TEXT("warden_rod"), EWeaponType::Scepter, EWeapon::Common, TEXT("Warden's Rod"), TEXT("A short flanged iron rod, the badge of road wardens.") },
		{ TEXT("sunken_crown"), EWeaponType::Scepter, EWeapon::Legendary, TEXT("Sunken Crown Scepter"), TEXT("A drowned king's scepter: barnacled gold, a cracked sapphire.") },
		{ TEXT("last_light"), EWeaponType::Scepter, EWeapon::Relic, TEXT("Last Light of Varrow"), TEXT("A tarnished scepter holding a caged star."), TEXT("Dawnbreak") },

		{ TEXT("clouded_glass"), EWeaponType::Orb, EWeapon::Common, TEXT("Clouded Glass"), TEXT("A smoky glass orb with a faint swirl inside.") },
		{ TEXT("eye_of_mire"), EWeaponType::Orb, EWeapon::Legendary, TEXT("Eye of the Mire"), TEXT("A dark green orb with a slit pupil.") },
		{ TEXT("moonshard"), EWeaponType::Orb, EWeapon::Relic, TEXT("Moonshard"), TEXT("A jagged shard of a moon, orbited by dust."), TEXT("Eclipse") },

		{ TEXT("field_journal"), EWeaponType::Tome, EWeapon::Common, TEXT("Field Journal"), TEXT("A worn leather book with loose pages tucked in.") },
		{ TEXT("chained_codex"), EWeaponType::Tome, EWeapon::Legendary, TEXT("Chained Codex"), TEXT("An iron-bound book on a heavy chain.") },
		{ TEXT("the_unwritten"), EWeaponType::Tome, EWeapon::Relic, TEXT("The Unwritten"), TEXT("Blank pages that fill with burning script as you cast."), TEXT("Rewrite") },

		{ TEXT("runed_shortsword"), EWeaponType::Spellblade, EWeapon::Common, TEXT("Runed Shortsword"), TEXT("A plain soldier's blade with one scratched rune.") },
		{ TEXT("oathbreaker"), EWeaponType::Spellblade, EWeapon::Legendary, TEXT("Oathbreaker"), TEXT("A long blade, snapped and re-forged. The break still glows.") },
		{ TEXT("kingsbane"), EWeaponType::Spellblade, EWeapon::Relic, TEXT("Kingsbane"), TEXT("A black longsword. Runes crawl along its edge."), TEXT("Execute") },

		{ TEXT("harvest_sickle"), EWeaponType::Sickle, EWeapon::Common, TEXT("Harvest Sickle"), TEXT("A farm tool with a sharpened edge.") },
		{ TEXT("witchreap"), EWeaponType::Sickle, EWeapon::Legendary, TEXT("Witchreap"), TEXT("A long blackened sickle hung with bone charms.") },
		{ TEXT("crescent_hunt"), EWeaponType::Sickle, EWeapon::Relic, TEXT("Crescent of the Hunt"), TEXT("A silver crescent that floats beside your hand."), TEXT("Reaping Moon") },

		{ TEXT("brawler_wraps"), EWeaponType::Gauntlet, EWeapon::Common, TEXT("Brawler's Wraps"), TEXT("Leather wraps with iron studs.") },
		{ TEXT("forgefist"), EWeaponType::Gauntlet, EWeapon::Legendary, TEXT("Forgefist"), TEXT("Heavy dwarven gauntlets with a furnace grate in each palm.") },
		{ TEXT("colossus_hands"), EWeaponType::Gauntlet, EWeapon::Relic, TEXT("Hands of the Colossus"), TEXT("Stone gauntlets carved from a titan's statue."), TEXT("Titan Grip") },

		{ TEXT("road_lantern"), EWeaponType::Lantern, EWeapon::Common, TEXT("Road Lantern"), TEXT("A dented iron lantern on a short pole. Lights the way at night.") },
		{ TEXT("soul_lantern"), EWeaponType::Lantern, EWeapon::Legendary, TEXT("Soul Lantern"), TEXT("Bone and glass around a trapped, whispering wisp.") },
		{ TEXT("ferryman_light"), EWeaponType::Lantern, EWeapon::Relic, TEXT("Ferryman's Light"), TEXT("A tall hooked pole with a lantern of cold blue fire."), TEXT("Crossing") },
	};
	return Defs;
}

const FWeaponDef* Find(const FString& Id)
{
	for (const FWeaponDef& D : All())
	{
		if (Id.Equals(D.Id, ESearchCase::IgnoreCase))
		{
			return &D;
		}
	}
	return nullptr;
}

const FWeaponDef& Default(EWeaponType Type, EWeapon Tier)
{
	for (const FWeaponDef& D : All())
	{
		if (D.Type == Type && D.Tier == Tier)
		{
			return D;
		}
	}
	return All()[0];
}

const TCHAR* TypeName(EWeaponType Type)
{
	switch (Type)
	{
	case EWeaponType::Staff: return TEXT("Staff");
	case EWeaponType::Scepter: return TEXT("Scepter");
	case EWeaponType::Orb: return TEXT("Orb");
	case EWeaponType::Tome: return TEXT("Tome");
	case EWeaponType::Spellblade: return TEXT("Spellblade");
	case EWeaponType::Sickle: return TEXT("Sickle");
	case EWeaponType::Gauntlet: return TEXT("Gauntlets");
	case EWeaponType::Lantern: return TEXT("Lantern");
	default: return TEXT("Wand");
	}
}

const TCHAR* TierName(EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Legendary: return TEXT("Legendary");
	case EWeapon::Relic: return TEXT("Relic");
	default: return TEXT("Common");
	}
}

ECastStyle CastStyleFor(EWeaponType Type)
{
	switch (Type)
	{
	case EWeaponType::Staff: return ECastStyle::StaffSlam;
	case EWeaponType::Scepter: return ECastStyle::Raise;
	case EWeaponType::Orb: return ECastStyle::PalmPush;
	case EWeaponType::Tome: return ECastStyle::Read;
	case EWeaponType::Spellblade: return ECastStyle::RuneTrace;
	case EWeaponType::Sickle: return ECastStyle::Slash;
	case EWeaponType::Gauntlet: return ECastStyle::Punch;
	case EWeaponType::Lantern: return ECastStyle::LanternLift;
	default: return ECastStyle::Flick;
	}
}

bool IsTwoHanded(EWeaponType Type)
{
	return Type == EWeaponType::Staff || Type == EWeaponType::Gauntlet;
}

namespace
{
// A lit material with Color, Metallic and Roughness parameters, built in code
// (editor builds only, like the glow material). Falls back to the plain shape
// material through SnowmanVisuals::MakeSolid.
UMaterialInterface* SurfaceMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanWeaponSurface"));
	UMaterialExpressionVectorParameter* ColorParam = NewObject<UMaterialExpressionVectorParameter>(Mat);
	ColorParam->ParameterName = TEXT("Color");
	ColorParam->DefaultValue = FLinearColor::Gray;
	UMaterialExpressionScalarParameter* MetalParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
	MetalParam->ParameterName = TEXT("Metallic");
	MetalParam->DefaultValue = 0.f;
	UMaterialExpressionScalarParameter* RoughParam = NewObject<UMaterialExpressionScalarParameter>(Mat);
	RoughParam->ParameterName = TEXT("Roughness");
	RoughParam->DefaultValue = 0.6f;
	for (UMaterialExpression* Expr : TArray<UMaterialExpression*>{ ColorParam, MetalParam, RoughParam })
	{
		Expr->Material = Mat;
		Mat->GetExpressionCollection().AddExpression(Expr);
	}
	Mat->GetEditorOnlyData()->BaseColor.Connect(0, ColorParam);
	Mat->GetEditorOnlyData()->Metallic.Connect(0, MetalParam);
	Mat->GetEditorOnlyData()->Roughness.Connect(0, RoughParam);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

struct FSurface
{
	FLinearColor Color;
	float Metallic;
	float Roughness;
};

// Dark, worn palette: the glow is the only saturated thing on a weapon.
const FSurface AshWood{ FLinearColor(0.035f, 0.03f, 0.026f), 0.f, 0.85f };
const FSurface OldWood{ FLinearColor(0.08f, 0.045f, 0.025f), 0.f, 0.8f };
const FSurface Leather{ FLinearColor(0.07f, 0.04f, 0.025f), 0.f, 0.7f };
const FSurface BlackIron{ FLinearColor(0.05f, 0.05f, 0.055f), 1.f, 0.45f };
const FSurface Steel{ FLinearColor(0.42f, 0.43f, 0.45f), 1.f, 0.3f };
const FSurface Rust{ FLinearColor(0.2f, 0.1f, 0.06f), 0.6f, 0.75f };
const FSurface OldGold{ FLinearColor(0.55f, 0.38f, 0.12f), 1.f, 0.4f };
const FSurface DullGold{ FLinearColor(0.38f, 0.28f, 0.1f), 1.f, 0.65f };
const FSurface Silver{ FLinearColor(0.62f, 0.63f, 0.66f), 1.f, 0.22f };
const FSurface Tarnish{ FLinearColor(0.3f, 0.29f, 0.26f), 1.f, 0.55f };
const FSurface Bone{ FLinearColor(0.5f, 0.45f, 0.36f), 0.f, 0.6f };
const FSurface Stone{ FLinearColor(0.16f, 0.15f, 0.14f), 0.f, 0.9f };
const FSurface Barnacle{ FLinearColor(0.22f, 0.24f, 0.2f), 0.f, 0.95f };
const FSurface SmokeGlass{ FLinearColor(0.05f, 0.05f, 0.06f), 0.2f, 0.05f };
const FSurface MireGlass{ FLinearColor(0.02f, 0.06f, 0.03f), 0.2f, 0.08f };
const FSurface Sapphire{ FLinearColor(0.02f, 0.04f, 0.15f), 0.3f, 0.05f };
const FSurface Parchment{ FLinearColor(0.45f, 0.4f, 0.3f), 0.f, 0.9f };
const FSurface MoonRock{ FLinearColor(0.5f, 0.52f, 0.56f), 0.3f, 0.5f };

// Builds parts under one root. Sizes are in centimeters (basic shapes are 100 across).
struct FKit
{
	AActor* Owner = nullptr;
	USceneComponent* Root = nullptr;
	FLinearColor Glow;

	UStaticMeshComponent* Part(EShape Shape, const FVector& Loc, const FVector& Size, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Owner);
		M->SetStaticMesh(SnowmanVisuals::ShapeMesh(Shape));
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetCastShadow(false);
		M->SetupAttachment(Root);
		M->SetRelativeLocation(Loc);
		M->SetRelativeRotation(Rot);
		M->SetRelativeScale3D(Size / 100.f);
		M->RegisterComponent();
		return M;
	}
	void Solid(EShape Shape, const FSurface& S, const FVector& Loc, const FVector& Size, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* M = Part(Shape, Loc, Size, Rot);
		M->SetCastShadow(true);
		UMaterialInterface* Parent = SurfaceMaterial();
		UMaterialInstanceDynamic* Mat = Parent ? UMaterialInstanceDynamic::Create(Parent, M) : nullptr;
		if (Mat)
		{
			Mat->SetVectorParameterValue(TEXT("Color"), S.Color);
			Mat->SetScalarParameterValue(TEXT("Metallic"), S.Metallic);
			Mat->SetScalarParameterValue(TEXT("Roughness"), S.Roughness);
		}
		M->SetMaterial(0, Mat ? Mat : SnowmanVisuals::MakeSolid(M, S.Color));
	}
	void Lit(EShape Shape, float Strength, const FVector& Loc, const FVector& Size, const FRotator& Rot = FRotator::ZeroRotator)
	{
		LitColor(Shape, Glow, Strength, Loc, Size, Rot);
	}
	void LitColor(EShape Shape, const FLinearColor& Color, float Strength, const FVector& Loc, const FVector& Size, const FRotator& Rot = FRotator::ZeroRotator)
	{
		UStaticMeshComponent* M = Part(Shape, Loc, Size, Rot);
		M->SetMaterial(0, SnowmanVisuals::MakeGlow(M, Color, Strength));
	}

	// Shortcuts. Z is the weapon's long axis, from the grip.
	void Rod(const FSurface& S, float Z0, float Z1, float D, float X = 0.f)
	{
		Solid(EShape::Cylinder, S, FVector(X, 0.f, (Z0 + Z1) * 0.5f), FVector(D, D, Z1 - Z0));
	}
	void Ring(const FSurface& S, float Z, float D, float H = 1.2f)
	{
		Solid(EShape::Cylinder, S, FVector(0.f, 0.f, Z), FVector(D, D, H));
	}
	void Ball(const FSurface& S, const FVector& Loc, float D)
	{
		Solid(EShape::Sphere, S, Loc, FVector(D));
	}
	void GlowBall(const FVector& Loc, float D, float Strength)
	{
		Lit(EShape::Sphere, Strength, Loc, FVector(D));
	}
	// A rod between two points.
	void Strut(const FSurface& S, const FVector& A, const FVector& B, float D)
	{
		const FVector Dir = B - A;
		const FRotator Rot = FRotationMatrix::MakeFromZ(Dir.GetSafeNormal()).Rotator();
		Solid(EShape::Cylinder, S, (A + B) * 0.5f, FVector(D, D, Dir.Size()), Rot);
	}
	// A curved flat blade in the X-Z plane, from angle A0 to A1 (degrees,
	// counter-clockwise from +X), Width across the curve, Thick along Y.
	void Arc(const FSurface* S, float GlowStrength, const FVector& Center, float Radius, float A0, float A1, int32 Segments, float Width, float Thick, bool bTaper)
	{
		const float Step = (A1 - A0) / Segments;
		const float SegLen = FMath::Abs(FMath::DegreesToRadians(Step)) * Radius * 1.15f;
		for (int32 i = 0; i < Segments; ++i)
		{
			const float A = A0 + Step * (i + 0.5f);
			const float Rad = FMath::DegreesToRadians(A);
			const FVector Loc = Center + FVector(FMath::Cos(Rad), 0.f, FMath::Sin(Rad)) * Radius;
			const float W = bTaper ? Width * FMath::Lerp(1.f, 0.25f, float(i) / Segments) : Width;
			const FRotator Rot(A + 90.f, 0.f, 0.f);
			if (S)
			{
				Solid(EShape::Cube, *S, Loc, FVector(SegLen, Thick, W), Rot);
			}
			else
			{
				Lit(EShape::Cube, GlowStrength, Loc, FVector(SegLen, Thick, W), Rot);
			}
		}
	}
	// A small square lantern cage centered at Loc, with a glowing heart.
	void Lantern(const FSurface& Frame, const FVector& Loc, float Size, const FLinearColor& Fire, float Strength)
	{
		const float H = Size * 1.3f;
		for (int32 i = 0; i < 4; ++i)
		{
			const float X = (i & 1) ? Size * 0.5f : -Size * 0.5f;
			const float Y = (i & 2) ? Size * 0.5f : -Size * 0.5f;
			Solid(EShape::Cylinder, Frame, Loc + FVector(X, Y, 0.f), FVector(0.8f, 0.8f, H));
		}
		Solid(EShape::Cube, Frame, Loc - FVector(0.f, 0.f, H * 0.5f), FVector(Size + 1.5f, Size + 1.5f, 1.2f));
		Solid(EShape::Cone, Frame, Loc + FVector(0.f, 0.f, H * 0.5f + Size * 0.3f), FVector(Size + 1.5f, Size + 1.5f, Size * 0.6f));
		LitColor(EShape::Sphere, Fire, Strength, Loc, FVector(Size * 0.55f));
		LitColor(EShape::Cube, Fire, Strength * 0.08f, Loc, FVector(Size * 0.95f, Size * 0.95f, H * 0.95f));
	}
	// A real light, so the lantern lights the road at night.
	void Light(const FVector& Loc, const FLinearColor& Color, float Candelas, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(Owner);
		L->SetupAttachment(Root);
		L->SetRelativeLocation(Loc);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candelas);
		L->SetLightColor(Color);
		L->SetAttenuationRadius(Radius);
		L->SetCastShadows(false);
		L->SetVolumetricScatteringIntensity(3.f);
		L->RegisterComponent();
	}
};

// Same grip as the old wand: +Z is the long axis from the hand. Tunable with -WeaponGrip=P/Y/R.
FRotator Grip()
{
	static FRotator R = []()
	{
		FRotator Out(0.f, 90.f, 0.f);
		FString Value;
		if (FParse::Value(FCommandLine::Get(), TEXT("WeaponGrip="), Value))
		{
			TArray<FString> P;
			Value.ParseIntoArray(P, TEXT("/"));
			if (P.Num() == 3)
			{
				Out = FRotator(FCString::Atof(*P[0]), FCString::Atof(*P[1]), FCString::Atof(*P[2]));
			}
		}
		return Out;
	}();
	return R;
}

// Each builder returns the tip (relative to its root).
FVector BuildWand(FKit& K, EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Common:
		K.Rod(AshWood, -2.f, 34.f, 2.4f);
		K.Rod(Leather, -3.f, 9.f, 3.f);
		K.Ball(AshWood, FVector(0.f, 0.f, -3.5f), 3.2f);
		K.Solid(EShape::Cone, AshWood, FVector(0.f, 0.f, 35.5f), FVector(2.4f, 2.4f, 4.f));
		K.GlowBall(FVector(0.f, 0.f, 36.f), 2.6f, 5.f);
		return FVector(0.f, 0.f, 37.f);
	case EWeapon::Legendary:
		K.Rod(BlackIron, -2.f, 40.f, 2.8f);
		K.Rod(Bone, 10.f, 36.f, 1.4f, 1.0f);
		K.Lit(EShape::Cube, 10.f, FVector(1.45f, 0.f, 23.f), FVector(0.3f, 0.7f, 18.f));
		K.Ball(BlackIron, FVector(0.f, 0.f, -3.5f), 4.f);
		K.Ring(Steel, 9.f, 3.6f);
		K.Solid(EShape::Cone, BlackIron, FVector(0.f, 0.f, 43.f), FVector(3.f, 3.f, 6.f));
		K.GlowBall(FVector(0.f, 0.f, 44.f), 2.4f, 12.f);
		return FVector(0.f, 0.f, 46.f);
	default: // Wyrmtooth
		K.Rod(Leather, -3.f, 11.f, 3.2f);
		for (int32 i = 0; i < 3; ++i)
		{
			K.Ring(OldGold, -2.f + i * 6.5f, 3.9f, 1.4f);
		}
		K.Solid(EShape::Cone, Bone, FVector(0.f, 0.f, 26.f), FVector(5.f, 4.f, 30.f), FRotator(6.f, 0.f, 0.f));
		K.Solid(EShape::Cone, Bone, FVector(0.6f, 0.f, 40.f), FVector(2.4f, 2.f, 8.f), FRotator(12.f, 0.f, 0.f));
		K.Lit(EShape::Cube, 16.f, FVector(1.2f, 0.f, 26.f), FVector(0.4f, 1.f, 16.f), FRotator(6.f, 0.f, 0.f));
		K.GlowBall(FVector(0.f, 0.f, 12.f), 4.2f, 14.f);
		K.GlowBall(FVector(1.5f, 0.f, 45.f), 3.f, 20.f);
		return FVector(1.5f, 0.f, 46.f);
	}
}

FVector BuildStaff(FKit& K, EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Common:
		K.Rod(OldWood, -75.f, 96.f, 3.6f);
		K.Rod(Rust, -81.f, -73.f, 4.f);
		K.Ball(OldWood, FVector(0.6f, 0.f, 22.f), 4.8f);
		K.Ball(OldWood, FVector(-0.6f, 0.f, 58.f), 4.6f);
		K.Ball(OldWood, FVector(0.f, 0.f, 97.f), 5.4f);
		K.Strut(Leather, FVector(2.f, 0.f, 90.f), FVector(5.f, 0.f, 80.f), 0.4f);
		K.Ball(Bone, FVector(5.f, 0.f, 78.f), 3.f);
		K.GlowBall(FVector(0.f, 0.f, 101.f), 3.f, 5.f);
		return FVector(0.f, 0.f, 102.f);
	case EWeapon::Legendary:
		K.Rod(BlackIron, -80.f, 88.f, 3.2f);
		K.Solid(EShape::Cone, BlackIron, FVector(0.f, 0.f, -84.f), FVector(3.2f, 3.2f, 8.f), FRotator(180.f, 0.f, 0.f));
		for (float Z : { 0.f, 30.f, 60.f })
		{
			K.Ring(Steel, Z, 4.4f, 1.6f);
		}
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, 0.f, 89.f), FVector(16.f, 3.f, 3.f));
		K.Solid(EShape::Cone, BlackIron, FVector(-7.f, 0.f, 104.f), FVector(2.6f, 2.6f, 30.f), FRotator(0.f, 0.f, 0.f));
		K.Solid(EShape::Cone, BlackIron, FVector(7.f, 0.f, 104.f), FVector(2.6f, 2.6f, 30.f));
		for (int32 i = 0; i < 3; ++i)
		{
			K.Lit(EShape::Cube, 14.f, FVector(0.f, 0.f, 96.f + i * 6.f), FVector(13.f - i * 2.f, 0.4f, 0.4f), FRotator(i * 9.f - 9.f, 0.f, 0.f));
		}
		K.GlowBall(FVector(-7.f, 0.f, 119.f), 2.f, 16.f);
		K.GlowBall(FVector(7.f, 0.f, 119.f), 2.f, 16.f);
		return FVector(0.f, 0.f, 104.f);
	default: // The Hollow Oak
		K.Rod(OldWood, -80.f, 84.f, 4.6f);
		K.Strut(OldWood, FVector(0.f, 0.f, 76.f), FVector(-6.f, 1.f, 108.f), 2.2f);
		K.Strut(OldWood, FVector(0.f, 0.f, 76.f), FVector(6.f, -1.f, 110.f), 2.2f);
		K.Strut(OldWood, FVector(0.f, 0.f, 76.f), FVector(0.f, 6.f, 112.f), 2.f);
		K.Strut(OldWood, FVector(0.f, 0.f, -60.f), FVector(3.f, 2.f, -84.f), 2.f);
		K.Strut(OldWood, FVector(0.f, 0.f, -60.f), FVector(-3.f, -2.f, -84.f), 2.f);
		K.Solid(EShape::Sphere, OldWood, FVector(0.f, 0.f, 96.f), FVector(10.f, 10.f, 14.f));
		K.GlowBall(FVector(0.f, 0.f, 100.f), 9.f, 20.f);
		K.GlowBall(FVector(0.f, 0.f, 100.f), 14.f, 1.5f);
		return FVector(0.f, 0.f, 100.f);
	}
}

FVector BuildScepter(FKit& K, EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Common:
		K.Rod(BlackIron, -5.f, 42.f, 3.f);
		K.Rod(Leather, -4.f, 8.f, 3.4f);
		for (int32 i = 0; i < 4; ++i)
		{
			K.Solid(EShape::Cube, BlackIron, FVector(0.f, 0.f, 44.f), FVector(1.2f, 9.f, 10.f), FRotator(0.f, i * 45.f, 0.f));
		}
		K.Ball(BlackIron, FVector(0.f, 0.f, 50.f), 4.f);
		K.GlowBall(FVector(0.f, 0.f, 52.f), 1.8f, 4.f);
		return FVector(0.f, 0.f, 52.f);
	case EWeapon::Legendary:
		K.Rod(DullGold, -5.f, 40.f, 3.f);
		K.Ring(DullGold, 42.f, 10.f, 2.f);
		for (int32 i = 0; i < 5; ++i)
		{
			const float A = FMath::DegreesToRadians(i * 72.f);
			K.Solid(EShape::Cone, DullGold, FVector(FMath::Cos(A) * 4.5f, FMath::Sin(A) * 4.5f, 47.f), FVector(1.6f, 1.6f, 7.f));
		}
		K.Ball(Sapphire, FVector(0.f, 0.f, 46.f), 6.f);
		K.GlowBall(FVector(0.f, 0.f, 46.f), 3.f, 10.f);
		K.Ball(Barnacle, FVector(1.6f, 0.f, 18.f), 2.2f);
		K.Ball(Barnacle, FVector(-1.4f, 0.8f, 27.f), 1.8f);
		K.Ball(Barnacle, FVector(0.4f, -4.f, 42.f), 1.6f);
		return FVector(0.f, 0.f, 49.f);
	default: // Last Light of Varrow
		K.Rod(Tarnish, -5.f, 44.f, 3.2f);
		K.Ring(Tarnish, 45.f, 7.f, 1.6f);
		for (int32 i = 0; i < 6; ++i)
		{
			const float A = FMath::DegreesToRadians(i * 60.f);
			const FVector Low(FMath::Cos(A) * 3.f, FMath::Sin(A) * 3.f, 45.f);
			const FVector Mid(FMath::Cos(A) * 6.f, FMath::Sin(A) * 6.f, 53.f);
			K.Strut(Tarnish, Low, Mid, 0.8f);
			K.Strut(Tarnish, Mid, FVector(0.f, 0.f, 62.f), 0.8f);
		}
		K.Solid(EShape::Cone, Tarnish, FVector(0.f, 0.f, 64.f), FVector(2.f, 2.f, 5.f));
		K.LitColor(EShape::Sphere, FLinearColor(1.f, 0.92f, 0.75f), 30.f, FVector(0.f, 0.f, 53.f), FVector(5.f));
		K.GlowBall(FVector(0.f, 0.f, 53.f), 10.f, 3.f);
		return FVector(0.f, 0.f, 53.f);
	}
}

FVector BuildOrb(FKit& K, EWeapon Tier)
{
	// The orb hovers just past the palm.
	switch (Tier)
	{
	case EWeapon::Common:
		K.Ball(SmokeGlass, FVector(0.f, 0.f, 14.f), 10.f);
		K.GlowBall(FVector(0.f, 0.f, 14.f), 5.f, 4.f);
		K.Lit(EShape::Cube, 3.f, FVector(0.f, 0.f, 14.f), FVector(7.f, 0.3f, 0.5f), FRotator(30.f, 20.f, 0.f));
		return FVector(0.f, 0.f, 14.f);
	case EWeapon::Legendary:
		K.Ball(MireGlass, FVector(0.f, 0.f, 15.f), 12.f);
		K.Lit(EShape::Sphere, 14.f, FVector(5.4f, 0.f, 15.f), FVector(1.2f, 1.2f, 7.f));
		K.GlowBall(FVector(0.f, 0.f, 15.f), 7.f, 2.f);
		return FVector(0.f, 0.f, 15.f);
	default: // Moonshard
		K.Solid(EShape::Cone, MoonRock, FVector(0.f, 0.f, 17.f), FVector(7.f, 5.f, 18.f), FRotator(10.f, 0.f, 15.f));
		K.Solid(EShape::Cone, MoonRock, FVector(1.f, 0.f, 13.f), FVector(5.f, 4.f, 12.f), FRotator(170.f, 30.f, -20.f));
		K.Solid(EShape::Cone, MoonRock, FVector(-1.5f, 1.f, 17.f), FVector(3.f, 3.f, 10.f), FRotator(60.f, 0.f, 40.f));
		K.GlowBall(FVector(0.f, 0.f, 16.f), 5.f, 20.f);
		for (int32 i = 0; i < 7; ++i)
		{
			const float A = FMath::DegreesToRadians(i * 51.f);
			K.GlowBall(FVector(FMath::Cos(A) * 11.f, FMath::Sin(A) * 11.f, 16.f + FMath::Sin(A * 3.f) * 3.f), 0.9f, 8.f);
		}
		return FVector(0.f, 0.f, 16.f);
	}
}

FVector BuildTome(FKit& K, EWeapon Tier)
{
	// Book held flat-side out from the hand: thickness along X, spine along Z.
	switch (Tier)
	{
	case EWeapon::Common:
		K.Solid(EShape::Cube, Leather, FVector(0.f, 0.f, 11.f), FVector(4.5f, 15.f, 20.f));
		K.Solid(EShape::Cube, Parchment, FVector(0.f, 0.6f, 11.f), FVector(3.6f, 14.8f, 19.f));
		K.Solid(EShape::Cube, Parchment, FVector(0.f, 3.f, 21.5f), FVector(0.2f, 7.f, 5.f), FRotator(0.f, 0.f, 12.f));
		K.Lit(EShape::Cube, 3.f, FVector(2.3f, 0.f, 12.f), FVector(0.2f, 4.f, 4.f), FRotator(0.f, 0.f, 45.f));
		return FVector(2.f, 0.f, 22.f);
	case EWeapon::Legendary:
		K.Solid(EShape::Cube, Leather, FVector(0.f, 0.f, 13.f), FVector(5.5f, 17.f, 23.f));
		K.Solid(EShape::Cube, Parchment, FVector(0.f, 0.8f, 13.f), FVector(4.4f, 16.8f, 22.f));
		for (int32 i = 0; i < 4; ++i)
		{
			K.Solid(EShape::Cube, BlackIron, FVector(0.f, (i & 1) ? 7.5f : -7.5f, (i & 2) ? 23.f : 3.f), FVector(6.2f, 3.f, 3.f));
		}
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, -8.6f, 13.f), FVector(6.2f, 1.2f, 23.f));
		K.Lit(EShape::Sphere, 10.f, FVector(2.9f, 0.f, 13.f), FVector(0.3f, 6.f, 6.f));
		for (int32 i = 0; i < 5; ++i)
		{
			K.Solid(EShape::Cylinder, BlackIron, FVector(0.f, -9.f, 1.f - i * 3.2f), FVector(2.4f, 2.4f, 0.6f), FRotator(90.f, (i & 1) ? 90.f : 0.f, 0.f));
		}
		return FVector(3.f, 0.f, 26.f);
	default: // The Unwritten, floating open
		K.Solid(EShape::Cube, Leather, FVector(0.f, -8.f, 18.f), FVector(1.2f, 16.f, 22.f), FRotator(0.f, -25.f, 0.f));
		K.Solid(EShape::Cube, Leather, FVector(0.f, 8.f, 18.f), FVector(1.2f, 16.f, 22.f), FRotator(0.f, 25.f, 0.f));
		K.Solid(EShape::Cube, Parchment, FVector(1.f, -7.6f, 18.f), FVector(1.2f, 15.f, 21.f), FRotator(0.f, -25.f, 0.f));
		K.Solid(EShape::Cube, Parchment, FVector(1.f, 7.6f, 18.f), FVector(1.2f, 15.f, 21.f), FRotator(0.f, 25.f, 0.f));
		for (int32 i = 0; i < 4; ++i)
		{
			K.Lit(EShape::Cube, 12.f, FVector(2.f, -7.f, 24.f - i * 3.5f), FVector(0.2f, 10.f - (i % 2) * 3.f, 0.5f), FRotator(0.f, -25.f, 0.f));
			K.Lit(EShape::Cube, 12.f, FVector(2.f, 7.f, 24.f - i * 3.5f), FVector(0.2f, 9.f + (i % 2) * 2.f, 0.5f), FRotator(0.f, 25.f, 0.f));
		}
		K.Solid(EShape::Cube, Parchment, FVector(-6.f, 14.f, 34.f), FVector(0.2f, 8.f, 10.f), FRotator(20.f, 30.f, 15.f));
		K.Solid(EShape::Cube, Parchment, FVector(4.f, -16.f, 32.f), FVector(0.2f, 7.f, 9.f), FRotator(-15.f, -40.f, 10.f));
		K.Lit(EShape::Cube, 6.f, FVector(-6.f, 14.f, 34.f), FVector(0.4f, 8.6f, 10.6f), FRotator(20.f, 30.f, 15.f));
		K.GlowBall(FVector(4.f, 0.f, 18.f), 4.f, 6.f);
		return FVector(4.f, 0.f, 26.f);
	}
}

FVector BuildSpellblade(FKit& K, EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Common:
		K.Rod(Leather, -6.f, 8.f, 3.f);
		K.Ball(Steel, FVector(0.f, 0.f, -7.f), 4.f);
		K.Solid(EShape::Cube, Steel, FVector(0.f, 0.f, 9.f), FVector(2.5f, 16.f, 2.5f));
		K.Solid(EShape::Cube, Steel, FVector(0.f, 0.f, 36.f), FVector(0.8f, 5.f, 52.f));
		K.Solid(EShape::Cone, Steel, FVector(0.f, 0.f, 65.f), FVector(0.8f, 5.f, 6.f));
		K.Lit(EShape::Cube, 4.f, FVector(0.5f, 0.f, 20.f), FVector(0.2f, 1.5f, 3.f));
		return FVector(0.f, 0.f, 66.f);
	case EWeapon::Legendary:
		K.Rod(Leather, -8.f, 12.f, 3.2f);
		K.Ball(BlackIron, FVector(0.f, 0.f, -9.f), 4.6f);
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, 0.f, 13.f), FVector(3.f, 21.f, 3.f));
		K.Solid(EShape::Cube, Steel, FVector(0.f, 0.f, 33.f), FVector(0.9f, 6.f, 38.f));
		K.Solid(EShape::Cube, Steel, FVector(0.f, 0.3f, 70.f), FVector(0.9f, 6.f, 34.f), FRotator(0.f, 0.f, 2.f));
		K.Solid(EShape::Cone, Steel, FVector(0.f, 0.9f, 90.f), FVector(0.9f, 6.f, 7.f), FRotator(0.f, 0.f, 2.f));
		K.Lit(EShape::Cube, 16.f, FVector(0.f, 0.f, 52.5f), FVector(1.1f, 6.4f, 0.8f), FRotator(0.f, 0.f, 12.f));
		return FVector(0.f, 1.f, 92.f);
	default: // Kingsbane
		K.Rod(Leather, -10.f, 14.f, 3.2f);
		K.Solid(EShape::Cone, BlackIron, FVector(0.f, 0.f, -12.f), FVector(4.f, 4.f, 5.f), FRotator(180.f, 0.f, 0.f));
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, -6.f, 14.f), FVector(3.f, 12.f, 3.f), FRotator(0.f, 0.f, -18.f));
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, 6.f, 14.f), FVector(3.f, 12.f, 3.f), FRotator(0.f, 0.f, 18.f));
		K.GlowBall(FVector(0.f, 0.f, 15.f), 3.f, 14.f);
		K.Solid(EShape::Cube, BlackIron, FVector(0.f, 0.f, 56.f), FVector(1.f, 6.5f, 80.f));
		K.Solid(EShape::Cone, BlackIron, FVector(0.f, 0.f, 100.f), FVector(1.f, 6.5f, 8.f));
		for (int32 i = 0; i < 7; ++i)
		{
			K.Lit(EShape::Cube, 14.f, FVector(0.6f, 0.f, 24.f + i * 10.f), FVector(0.2f, 1.4f, 3.f), FRotator(0.f, 0.f, (i % 2) ? 20.f : -20.f));
			K.Lit(EShape::Cube, 14.f, FVector(-0.6f, 0.f, 29.f + i * 10.f), FVector(0.2f, 1.2f, 2.4f));
		}
		return FVector(0.f, 0.f, 103.f);
	}
}

FVector BuildSickle(FKit& K, EWeapon Tier)
{
	switch (Tier)
	{
	case EWeapon::Common:
		K.Rod(OldWood, -5.f, 22.f, 3.f);
		K.Ring(Rust, 22.f, 3.4f, 2.f);
		K.Arc(&Rust, 0.f, FVector(10.f, 0.f, 24.f), 10.f, 180.f, -20.f, 9, 3.4f, 0.5f, true);
		return FVector(10.f, 0.f, 34.f);
	case EWeapon::Legendary:
		K.Rod(OldWood, -7.f, 38.f, 3.f);
		K.Ring(BlackIron, 38.f, 3.6f, 2.f);
		K.Arc(&BlackIron, 0.f, FVector(14.f, 0.f, 40.f), 14.f, 180.f, -40.f, 12, 4.2f, 0.6f, true);
		K.Arc(nullptr, 6.f, FVector(14.f, 0.f, 40.f), 12.f, 170.f, -20.f, 10, 0.5f, 0.8f, false);
		for (int32 i = 0; i < 3; ++i)
		{
			const FVector Top(0.f, 0.f, 34.f - i * 2.f);
			const FVector Bottom(2.f + i * 1.5f, (i - 1) * 2.f, 22.f - i * 3.f);
			K.Strut(Leather, Top, Bottom, 0.4f);
			K.Ball(Bone, Bottom, 2.2f);
		}
		return FVector(14.f, 0.f, 54.f);
	default: // Crescent of the Hunt, floating beside the hand
		K.Arc(&Silver, 0.f, FVector(0.f, 0.f, 20.f), 12.f, -70.f, 250.f, 18, 3.6f, 0.6f, false);
		K.Arc(nullptr, 14.f, FVector(0.f, 0.f, 20.f), 10.f, -60.f, 240.f, 16, 0.6f, 0.9f, false);
		K.GlowBall(FVector(FMath::Cos(FMath::DegreesToRadians(-70.f)) * 12.f, 0.f, 20.f + FMath::Sin(FMath::DegreesToRadians(-70.f)) * 12.f), 2.f, 16.f);
		K.GlowBall(FVector(FMath::Cos(FMath::DegreesToRadians(250.f)) * 12.f, 0.f, 20.f + FMath::Sin(FMath::DegreesToRadians(250.f)) * 12.f), 2.f, 16.f);
		return FVector(0.f, 0.f, 32.f);
	}
}

// Gauntlets are built with +X along the forearm toward the fingers (Sign 1).
FVector BuildGauntlet(FKit& K, EWeapon Tier, float Sign)
{
	const float S = Sign;
	switch (Tier)
	{
	case EWeapon::Common:
		K.Solid(EShape::Cube, Leather, FVector(S * 5.f, 0.f, 0.f), FVector(10.f, 9.f, 5.5f));
		K.Solid(EShape::Cylinder, Leather, FVector(-S * 4.f, 0.f, 0.f), FVector(8.f, 8.f, 8.f), FRotator(90.f, 0.f, 0.f));
		for (int32 i = 0; i < 3; ++i)
		{
			K.Ball(BlackIron, FVector(S * 9.5f, (i - 1) * 2.8f, 2.4f), 1.6f);
		}
		K.Lit(EShape::Cube, 3.f, FVector(S * 10.5f, 0.f, 0.f), FVector(0.5f, 8.f, 1.f));
		return FVector(S * 11.f, 0.f, 0.f);
	case EWeapon::Legendary:
		K.Solid(EShape::Cube, BlackIron, FVector(S * 5.f, 0.f, 0.f), FVector(14.f, 12.f, 8.f));
		K.Solid(EShape::Cylinder, BlackIron, FVector(-S * 6.f, 0.f, 0.f), FVector(12.f, 12.f, 12.f), FRotator(90.f, 0.f, 0.f));
		K.Solid(EShape::Cylinder, OldGold, FVector(-S * 0.5f, 0.f, 0.f), FVector(12.6f, 12.6f, 1.5f), FRotator(90.f, 0.f, 0.f));
		for (int32 i = 0; i < 4; ++i)
		{
			K.Ball(Steel, FVector(S * 11.f, (i - 1.5f) * 2.8f, 2.5f), 3.f);
		}
		K.Lit(EShape::Cube, 14.f, FVector(S * 5.f, 0.f, -4.2f), FVector(6.f, 6.f, 0.4f));
		for (int32 i = 0; i < 3; ++i)
		{
			K.Solid(EShape::Cube, BlackIron, FVector(S * 5.f, (i - 1) * 2.f, -4.5f), FVector(6.5f, 0.6f, 0.6f));
		}
		return FVector(S * 13.f, 0.f, 0.f);
	default: // Hands of the Colossus
		K.Solid(EShape::Cube, Stone, FVector(S * 5.f, 0.f, 0.f), FVector(16.f, 14.f, 10.f), FRotator(0.f, 0.f, 3.f));
		K.Solid(EShape::Cylinder, Stone, FVector(-S * 7.f, 0.f, 0.f), FVector(15.f, 15.f, 14.f), FRotator(90.f, 0.f, 0.f));
		for (int32 i = 0; i < 4; ++i)
		{
			K.Ball(Stone, FVector(S * 12.5f, (i - 1.5f) * 3.4f, 2.f), 4.6f);
		}
		K.Lit(EShape::Cube, 16.f, FVector(S * 4.f, 0.f, 5.1f), FVector(12.f, 0.5f, 0.3f), FRotator(0.f, 25.f, 0.f));
		K.Lit(EShape::Cube, 16.f, FVector(-S * 7.f, 0.f, 7.6f), FVector(0.4f, 10.f, 0.3f));
		K.Lit(EShape::Cube, 16.f, FVector(S * 6.f, 7.1f, 0.f), FVector(8.f, 0.3f, 0.5f), FRotator(20.f, 0.f, 0.f));
		return FVector(S * 15.f, 0.f, 0.f);
	}
}

FVector BuildLantern(FKit& K, EWeapon Tier)
{
	const FLinearColor Warm(1.f, 0.62f, 0.3f);
	switch (Tier)
	{
	case EWeapon::Common:
	{
		K.Rod(OldWood, -22.f, 52.f, 2.6f);
		K.Solid(EShape::Cube, Rust, FVector(4.f, 0.f, 52.f), FVector(9.f, 1.2f, 1.2f));
		K.Strut(Rust, FVector(8.f, 0.f, 52.f), FVector(8.f, 0.f, 46.f), 0.5f);
		const FVector At(8.f, 0.f, 40.f);
		const FLinearColor Fire = FMath::Lerp(Warm, K.Glow, 0.25f);
		K.Lantern(Rust, At, 7.f, Fire, 10.f);
		K.Light(At, Fire, 25.f, 1500.f);
		return At;
	}
	case EWeapon::Legendary:
	{
		K.Rod(BlackIron, -24.f, 56.f, 2.4f);
		K.Solid(EShape::Cube, BlackIron, FVector(5.f, 0.f, 56.f), FVector(11.f, 1.2f, 1.2f));
		K.Strut(BlackIron, FVector(10.f, 0.f, 56.f), FVector(10.f, 0.f, 50.f), 0.5f);
		const FVector At(10.f, 0.f, 42.f);
		const FLinearColor Wisp = FMath::Lerp(FLinearColor(0.7f, 0.85f, 1.f), K.Glow, 0.4f);
		K.Lantern(Bone, At, 8.f, Wisp, 14.f);
		K.Ball(Bone, At - FVector(0.f, 0.f, 8.5f), 4.f);
		K.Light(At, Wisp, 22.f, 1500.f);
		return At;
	}
	default: // Ferryman's Light: cold blue fire, always
	{
		const FLinearColor Cold(0.35f, 0.6f, 1.f);
		K.Rod(OldWood, -75.f, 100.f, 3.2f);
		K.Solid(EShape::Cone, BlackIron, FVector(0.f, 0.f, -79.f), FVector(3.2f, 3.2f, 8.f), FRotator(180.f, 0.f, 0.f));
		K.Arc(&BlackIron, 0.f, FVector(9.f, 0.f, 100.f), 9.f, 180.f, -10.f, 9, 1.6f, 1.6f, false);
		K.Strut(BlackIron, FVector(18.f, 0.f, 98.f), FVector(18.f, 0.f, 90.f), 0.6f);
		const FVector At(18.f, 0.f, 82.f);
		K.Lantern(BlackIron, At, 8.5f, Cold, 18.f);
		K.Light(At, Cold, 30.f, 1800.f);
		return At;
	}
	}
}

void ClearOld(USkeletalMeshComponent* Body)
{
	static const FName WeaponTag(TEXT("SnowmanWeapon"));
	TArray<USceneComponent*> Old;
	Body->GetOwner()->GetComponents<USceneComponent>(Old);
	for (USceneComponent* C : Old)
	{
		if (IsValid(C) && C->ComponentHasTag(WeaponTag) && C->GetAttachParent() == Body)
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
}

USceneComponent* MakeRoot(USkeletalMeshComponent* Body, FName Socket, const FRotator& Rot, float Scale)
{
	USceneComponent* Root = NewObject<USceneComponent>(Body->GetOwner());
	Root->ComponentTags.Add(TEXT("SnowmanWeapon"));
	Root->SetupAttachment(Body, Socket);
	Root->SetRelativeRotation(Rot);
	Root->SetRelativeScale3D(FVector(Scale));
	Root->RegisterComponent();
	return Root;
}

// The hand bone on any skeleton: the UE mannequin and Paragon use hand_r/hand_l,
// other rigs differ, so fall back to any non-IK bone that looks like a hand.
FName FindHand(USkeletalMeshComponent* Body, bool bRight)
{
	const TCHAR* Known[] = { bRight ? TEXT("hand_r") : TEXT("hand_l"), bRight ? TEXT("Hand_R") : TEXT("Hand_L"),
		bRight ? TEXT("r_hand") : TEXT("l_hand"), bRight ? TEXT("RightHand") : TEXT("LeftHand") };
	for (const TCHAR* Name : Known)
	{
		if (Body->GetBoneIndex(Name) != INDEX_NONE)
		{
			return Name;
		}
	}
	for (int32 i = 0; i < Body->GetNumBones(); ++i)
	{
		const FName BoneName = Body->GetBoneName(i);
		const FString L = BoneName.ToString().ToLower();
		if (!L.Contains(TEXT("hand")) || L.StartsWith(TEXT("ik")))
		{
			continue;
		}
		const bool bR = L.EndsWith(TEXT("_r")) || L.StartsWith(TEXT("r_")) || L.Contains(TEXT("right"));
		const bool bL = L.EndsWith(TEXT("_l")) || L.StartsWith(TEXT("l_")) || L.Contains(TEXT("left"));
		if ((bRight && bR) || (!bRight && bL))
		{
			return BoneName;
		}
	}
	UE_LOG(LogSnowman, Warning, TEXT("Weapon: no %s hand bone on %s; attaching to the body."), bRight ? TEXT("right") : TEXT("left"), *GetNameSafe(Body->GetSkeletalMeshAsset()));
	return NAME_None;
}

// Weapons are sized for the UE mannequin (forearm about 26 cm). Bigger rigs
// (Paragon heroes) get bigger weapons so they don't vanish in a huge fist.
float WeaponScaleFor(USkeletalMeshComponent* Body, FName Hand)
{
	const USkeletalMesh* Mesh = Body->GetSkeletalMeshAsset();
	if (!Mesh || Hand.IsNone())
	{
		return 1.f;
	}
	const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
	const int32 Index = Ref.FindBoneIndex(Hand);
	if (Index == INDEX_NONE)
	{
		return 1.f;
	}
	const float Forearm = Ref.GetRefBonePose()[Index].GetLocation().Size();
	float Scale = Forearm > 1.f ? Forearm / 26.f : 1.f;
	float Override = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("WeaponScale="), Override) && Override > 0.f)
	{
		Scale *= Override;
	}
	return FMath::Clamp(Scale, 0.7f, 2.5f);
}

// Hero meshes (Paragon) carry their own weapon (Greystone's sword). Hide those
// bones so the built weapon is the only one in hand.
void HideBuiltInWeapons(USkeletalMeshComponent* Body)
{
	static const TCHAR* Words[] = { TEXT("weapon"), TEXT("sword"), TEXT("blade"), TEXT("shield"), TEXT("bow"), TEXT("staff"),
		TEXT("gun"), TEXT("axe"), TEXT("hammer"), TEXT("spear"), TEXT("dagger"), TEXT("knife"), TEXT("mace"), TEXT("club"), TEXT("scythe"), TEXT("wand") };
	for (int32 i = 0; i < Body->GetNumBones(); ++i)
	{
		const FName BoneName = Body->GetBoneName(i);
		const FString L = BoneName.ToString().ToLower();
		if (L.StartsWith(TEXT("ik")) || L.Contains(TEXT("elbow")) || L.Contains(TEXT("shoulder")))
		{
			continue; // IK helpers aren't skinned; "elbow" contains "bow", shoulder blades aren't blades
		}
		for (const TCHAR* W : Words)
		{
			if (L.Contains(W))
			{
				if (!Body->IsBoneHiddenByName(BoneName))
				{
					Body->HideBoneByName(BoneName, EPhysBodyOp::PBO_None);
					UE_LOG(LogSnowman, Log, TEXT("Weapon: hid the mesh's own weapon bone %s"), *BoneName.ToString());
				}
				break;
			}
		}
	}
}

// Every rig orients its hand bones differently, so instead of a fixed grip the
// weapon is aimed in world space once the body is in its idle pose: staffs and
// lanterns stand nearly upright, one-hand weapons lean forward, gauntlets
// follow the forearm. The hand then carries it through every animation.
void Align(USceneComponent* Root, USkeletalMeshComponent* Body, FName Hand, EWeaponType Type)
{
	AActor* Owner = Body->GetOwner();
	if (!Root || !Owner)
	{
		return;
	}
	const FVector Fwd = Owner->GetActorForwardVector();
	const FVector Up = FVector::UpVector;
	if (Type == EWeaponType::Gauntlet)
	{
		const FName Parent = Hand.IsNone() ? NAME_None : Body->GetParentBone(Hand);
		FVector Along = Fwd;
		if (!Parent.IsNone())
		{
			const FVector D = Body->GetBoneLocation(Hand) - Body->GetBoneLocation(Parent);
			if (D.SizeSquared() > 1.f)
			{
				Along = D.GetSafeNormal();
			}
		}
		Root->SetWorldRotation(FRotationMatrix::MakeFromXZ(Along, Up).Rotator());
		return;
	}
	const float Lean = (Type == EWeaponType::Staff || Type == EWeaponType::Lantern) ? 10.f
		: (Type == EWeaponType::Orb || Type == EWeaponType::Tome) ? 0.f : 35.f;
	const float Rad = FMath::DegreesToRadians(Lean);
	const FVector Dir = Up * FMath::Cos(Rad) + Fwd * FMath::Sin(Rad);
	Root->SetWorldRotation(FRotationMatrix::MakeFromZX(Dir, Fwd).Rotator());
}

void AlignNowAndLater(USceneComponent* Root, USkeletalMeshComponent* Body, FName Hand, EWeaponType Type)
{
	FString FixedGrip;
	if (FParse::Value(FCommandLine::Get(), TEXT("WeaponGrip="), FixedGrip))
	{
		return; // a fixed grip was asked for on the command line
	}
	Align(Root, Body, Hand, Type);
	UWorld* World = Body->GetWorld();
	if (!World)
	{
		return;
	}
	// Again once the idle animation has posed the hand.
	TWeakObjectPtr<USceneComponent> WeakRoot(Root);
	TWeakObjectPtr<USkeletalMeshComponent> WeakBody(Body);
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([WeakRoot, WeakBody, Hand, Type]()
	{
		if (WeakRoot.IsValid() && WeakBody.IsValid())
		{
			Align(WeakRoot.Get(), WeakBody.Get(), Hand, Type);
		}
	}), 0.3f, false);
}
}

USceneComponent* Attach(USkeletalMeshComponent* Body, const FString& Id, const FLinearColor& Glow)
{
	AActor* Owner = Body ? Body->GetOwner() : nullptr;
	if (!Owner)
	{
		return nullptr;
	}
	ClearOld(Body);
	HideBuiltInWeapons(Body);
	const FWeaponDef* Def = Find(Id);
	if (!Def)
	{
		Def = &All()[0];
	}

	FKit K;
	K.Owner = Owner;
	K.Glow = Glow;
	FVector TipAt = FVector::ZeroVector;
	const FName RightHand = FindHand(Body, true);
	const float Scale = WeaponScaleFor(Body, RightHand);
	if (Def->Type == EWeaponType::Gauntlet)
	{
		// Both hands. Built with +X along the forearm toward the fingers.
		const FName LeftHand = FindHand(Body, false);
		K.Root = MakeRoot(Body, LeftHand, FRotator::ZeroRotator, Scale * 1.3f);
		BuildGauntlet(K, Def->Tier, 1.f);
		AlignNowAndLater(K.Root, Body, LeftHand, Def->Type);
		K.Root = MakeRoot(Body, RightHand, FRotator::ZeroRotator, Scale * 1.3f);
		TipAt = BuildGauntlet(K, Def->Tier, 1.f);
		AlignNowAndLater(K.Root, Body, RightHand, Def->Type);
	}
	else
	{
		K.Root = MakeRoot(Body, RightHand, Grip(), Scale);
		switch (Def->Type)
		{
		case EWeaponType::Staff: TipAt = BuildStaff(K, Def->Tier); break;
		case EWeaponType::Scepter: TipAt = BuildScepter(K, Def->Tier); break;
		case EWeaponType::Orb: TipAt = BuildOrb(K, Def->Tier); break;
		case EWeaponType::Tome: TipAt = BuildTome(K, Def->Tier); break;
		case EWeaponType::Spellblade: TipAt = BuildSpellblade(K, Def->Tier); break;
		case EWeaponType::Sickle: TipAt = BuildSickle(K, Def->Tier); break;
		case EWeaponType::Lantern: TipAt = BuildLantern(K, Def->Tier); break;
		default: TipAt = BuildWand(K, Def->Tier); break;
		}
		AlignNowAndLater(K.Root, Body, RightHand, Def->Type);
	}

	USceneComponent* Tip = NewObject<USceneComponent>(Owner);
	Tip->ComponentTags.Add(TEXT("SnowmanWeaponTip"));
	Tip->SetupAttachment(K.Root);
	Tip->SetRelativeLocation(TipAt);
	Tip->RegisterComponent();
	return Tip;
}
}

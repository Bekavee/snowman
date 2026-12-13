#include "SnowmanFloatingIsland.h"

#include "TerrainGen.h"
#include "WorldMaterials.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"

#include "ProceduralMeshComponent.h"

namespace
{
constexpr float UU = 100.f; // cm per meter
constexpr int32 Rings = 36;
constexpr int32 Segs = 96;

struct FMeshBuild
{
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<FColor> Colors;
	TArray<int32> Tris;

	// Adds a triangle facing roughly along Want (Unreal front faces are the
	// reverse of the math right-hand order), accumulating smooth normals.
	void Tri(int32 A, int32 B, int32 C, const FVector& Want)
	{
		const FVector Math = FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]);
		if (FVector::DotProduct(Math, Want) > 0.f)
		{
			Swap(B, C);
		}
		Tris.Append({ A, B, C });
		const FVector Face = -FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]);
		Normals[A] += Face;
		Normals[B] += Face;
		Normals[C] += Face;
	}

	int32 Add(const FVector& P, const FColor& Col)
	{
		Normals.Add(FVector::ZeroVector);
		Colors.Add(Col);
		return Verts.Add(P);
	}

	void Finish()
	{
		for (FVector& N : Normals)
		{
			N = N.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		}
	}
};

FColor ToColor(const terrain::Rgb& C)
{
	return FColor(static_cast<uint8>(FMath::Clamp(C.R, 0.f, 1.f) * 255.f + 0.5f),
		static_cast<uint8>(FMath::Clamp(C.G, 0.f, 1.f) * 255.f + 0.5f),
		static_cast<uint8>(FMath::Clamp(C.B, 0.f, 1.f) * 255.f + 0.5f));
}
} // namespace

ASnowmanFloatingIsland::ASnowmanFloatingIsland()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Island"));
	Mesh->bUseAsyncCooking = false;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	RootComponent = Mesh;
}

void ASnowmanFloatingIsland::Build(const terrain::Generator& Gen, UMaterialInterface* Material, float RadiusM, float DepthM)
{
	const FVector Origin = GetActorLocation() / UU; // meters, for noise lookups
	auto EdgeRadius = [&](float Angle)
	{
		return RadiusM * static_cast<float>(0.82 + 0.3 * Gen.Fbm(FMath::Cos(Angle) * 1.6 + 50.0, FMath::Sin(Angle) * 1.6 - 20.0, 3));
	};
	auto TopHeight = [&](float X, float Y, float R01)
	{
		const double Hills = Gen.Fbm((Origin.X + X) / 90.0, (Origin.Y + Y) / 90.0, 4) * 18.0;
		// Rounded top that drops off at the rim.
		return static_cast<float>(Hills * (1.0 - R01 * R01) + 12.0 * (1.0 - R01 * R01) - 6.0 * FMath::Pow(R01, 6.f));
	};

	// Top: grass and rock, lit like the ground below.
	FMeshBuild Top;
	const int32 Center = Top.Add(FVector(0.f, 0.f, TopHeight(0.f, 0.f, 0.f)) * UU, ToColor(Gen.Color(Origin.X, Origin.Y, 120.0, 0.0)));
	TArray<FVector2D> RimXY;
	for (int32 R = 1; R <= Rings; ++R)
	{
		const float R01 = static_cast<float>(R) / Rings;
		for (int32 S = 0; S < Segs; ++S)
		{
			const float A = 2.f * PI * S / Segs;
			const float Rad = EdgeRadius(A) * R01;
			const float X = FMath::Cos(A) * Rad, Y = FMath::Sin(A) * Rad;
			const float Z = TopHeight(X, Y, R01);
			const double Slope = FMath::Clamp(R01 > 0.9f ? (R01 - 0.9f) * 5.f : 0.f, 0.f, 1.f) * 0.6;
			Top.Add(FVector(X, Y, Z) * UU, ToColor(Gen.Color(Origin.X + X, Origin.Y + Y, 120.0 + Z, Slope)));
			if (R == Rings)
			{
				RimXY.Add(FVector2D(X, Y));
			}
		}
	}
	auto TopIdx = [](int32 R, int32 S) { return 1 + (R - 1) * Segs + (S % Segs); };
	for (int32 S = 0; S < Segs; ++S)
	{
		Top.Tri(Center, TopIdx(1, S), TopIdx(1, S + 1), FVector::UpVector);
	}
	for (int32 R = 1; R < Rings; ++R)
	{
		for (int32 S = 0; S < Segs; ++S)
		{
			Top.Tri(TopIdx(R, S), TopIdx(R + 1, S), TopIdx(R + 1, S + 1), FVector::UpVector);
			Top.Tri(TopIdx(R, S), TopIdx(R + 1, S + 1), TopIdx(R, S + 1), FVector::UpVector);
		}
	}
	Top.Finish();

	// Underside: a jagged rock cone hanging down to a point, darker toward the tip.
	static const terrain::Rgb RockHi{ 0.36f, 0.30f, 0.25f };
	static const terrain::Rgb RockLo{ 0.16f, 0.15f, 0.18f };
	FMeshBuild Bottom;
	for (int32 R = 0; R <= Rings; ++R) // R = 0 is the rim, R = Rings the tip
	{
		const float T = static_cast<float>(R) / Rings;
		for (int32 S = 0; S < Segs; ++S)
		{
			const FVector2D Rim = RimXY[S];
			const float A = 2.f * PI * S / Segs;
			const float Shrink = FMath::Pow(1.f - T, 0.75f);
			const float Jag = static_cast<float>(Gen.Fbm(A * 2.5 + 7.0, T * 6.0, 4)) * 0.22f * (R > 0 ? 1.f : 0.f);
			const float X = Rim.X * Shrink * (1.f + Jag), Y = Rim.Y * Shrink * (1.f + Jag);
			const float RimZ = TopHeight(Rim.X, Rim.Y, 1.f);
			const float Z = RimZ - DepthM * FMath::Pow(T, 0.9f) * static_cast<float>(1.0 + 0.25 * Gen.Fbm(A * 1.3 + 30.0, 4.0, 2));
			const float Shade = FMath::Clamp(T * 1.2f, 0.f, 1.f);
			const terrain::Rgb C{ FMath::Lerp(RockHi.R, RockLo.R, Shade), FMath::Lerp(RockHi.G, RockLo.G, Shade), FMath::Lerp(RockHi.B, RockLo.B, Shade) };
			Bottom.Add(FVector(X, Y, Z) * UU, ToColor(C));
		}
	}
	auto BotIdx = [](int32 R, int32 S) { return R * Segs + (S % Segs); };
	for (int32 R = 0; R < Rings; ++R)
	{
		for (int32 S = 0; S < Segs; ++S)
		{
			const float A = 2.f * PI * (S + 0.5f) / Segs;
			const FVector Out = FVector(FMath::Cos(A), FMath::Sin(A), -0.6f);
			Bottom.Tri(BotIdx(R, S), BotIdx(R + 1, S), BotIdx(R + 1, S + 1), Out);
			Bottom.Tri(BotIdx(R, S), BotIdx(R + 1, S + 1), BotIdx(R, S + 1), Out);
		}
	}
	Bottom.Finish();

	const TArray<FVector2D> NoUV;
	const TArray<FProcMeshTangent> NoTangents;
	Mesh->CreateMeshSection(0, Top.Verts, Top.Tris, Top.Normals, NoUV, Top.Colors, NoTangents, true);
	Mesh->CreateMeshSection(1, Bottom.Verts, Bottom.Tris, Bottom.Normals, NoUV, Bottom.Colors, NoTangents, true);
	if (Material)
	{
		Mesh->SetMaterial(0, Material);
		Mesh->SetMaterial(1, Material);
	}

	// The waterfall leaves the rim on the side facing the pond.
	using L = terrain::ZoneLayout;
	const float FallA = FMath::Atan2(static_cast<float>(L::PondY - Origin.Y), static_cast<float>(L::PondX - Origin.X));
	const float LipR = EdgeRadius(FallA) * 0.985f;
	const FVector Lip(FMath::Cos(FallA) * LipR, FMath::Sin(FallA) * LipR, TopHeight(FMath::Cos(FallA) * LipR, FMath::Sin(FallA) * LipR, 0.985f));
	BuildWaterfall(Gen, Lip, 0.0);
}

void ASnowmanFloatingIsland::BuildWaterfall(const terrain::Generator& Gen, const FVector& LipLocal, double GroundBaseZ)
{
	using L = terrain::ZoneLayout;
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sph = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* Glow = snowman_world::BeamMaterial();
	UMaterialInterface* Lit = snowman_world::BuildingMaterial();
	if (!Cyl || !Sph)
	{
		return;
	}
	auto MakeISM = [&](UStaticMesh* M, UMaterialInterface* Base, const TCHAR* Param, const FLinearColor& C)
	{
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(M);
		if (Base)
		{
			UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Base, this);
			Mat->SetVectorParameterValue(Param, C);
			ISM->SetMaterial(0, Mat);
		}
		ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		ISM->SetCastShadow(false);
		ISM->RegisterComponent();
		FallParts.Add(ISM);
		return ISM;
	};
	UInstancedStaticMeshComponent* Water = MakeISM(Cyl, Glow, TEXT("Color"), FLinearColor(0.20f, 0.32f, 0.42f));
	UInstancedStaticMeshComponent* Foam = MakeISM(Sph, Glow, TEXT("Color"), FLinearColor(0.30f, 0.36f, 0.40f));
	UInstancedStaticMeshComponent* Pond = MakeISM(Cyl, Lit, TEXT("Tint"), FLinearColor(0.02f, 0.06f, 0.09f));

	const FVector Top = GetActorLocation() + LipLocal * UU;
	const double PondZ = GroundBaseZ + Gen.PondFloor() * UU;
	const FVector Bottom(L::PondX * UU, L::PondY * UU, PondZ);
	const FVector Down = Bottom - Top;
	const FRotator Along = Down.Rotation() + FRotator(90.0, 0.0, 0.0); // cylinder axis is local Z
	const double Len = Down.Size() / UU;
	// A few overlapping sheets of falling water, widest in the middle of the drop.
	for (int32 I = 0; I < 4; ++I)
	{
		const double W = 7.0 + I * 3.0;
		const FVector Off(FMath::Sin(I * 1.7) * 150.0, FMath::Cos(I * 2.3) * 150.0, 0.0);
		Water->AddInstance(FTransform(Along, (Top + Bottom) * 0.5 + Off, FVector(W, W * 0.55, Len)), true);
	}
	// White water at the lip, spray and mist where it lands.
	for (int32 I = 0; I < 6; ++I)
	{
		Foam->AddInstance(FTransform(FRotator::ZeroRotator, Top + FVector(FMath::Sin(double(I)) * 400.0, FMath::Cos(double(I)) * 400.0, -150.0 - I * 80.0), FVector(9.0, 9.0, 5.0)), true);
	}
	for (int32 I = 0; I < 8; ++I)
	{
		const double A = I * PI / 4.0;
		Foam->AddInstance(FTransform(FRotator::ZeroRotator, Bottom + FVector(FMath::Cos(A) * 900.0, FMath::Sin(A) * 900.0, 300.0 + (I % 3) * 250.0), FVector(18.0, 18.0, 9.0)), true);
	}
	Foam->AddInstance(FTransform(FRotator::ZeroRotator, Bottom + FVector(0, 0, 200.0), FVector(30.0, 30.0, 6.0)), true);
	// The pond: dark still water filling the bowl under the fall.
	Pond->AddInstance(FTransform(FRotator::ZeroRotator, Bottom - FVector(0, 0, 30.0), FVector(L::PondR * 2.0, L::PondR * 2.0, 0.2)), true);
}

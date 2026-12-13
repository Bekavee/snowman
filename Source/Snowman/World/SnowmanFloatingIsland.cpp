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
	// A lake on top, on the side facing the pool below; a stream runs from it to
	// the rim and pours off as the waterfall.
	using L = terrain::ZoneLayout;
	const float FallA = FMath::Atan2(static_cast<float>(L::PondY - Origin.Y), static_cast<float>(L::PondX - Origin.X));
	const FVector2D FallDir(FMath::Cos(FallA), FMath::Sin(FallA));
	const FVector2D LakeC = FallDir * (EdgeRadius(FallA) * 0.55f);
	constexpr float LakeR = 55.f, LakeShore = 35.f, LakeLevel = 4.f;
	auto TopHeight = [&](float X, float Y, float R01)
	{
		const double Hills = Gen.Fbm((Origin.X + X) / 90.0, (Origin.Y + Y) / 90.0, 4) * 18.0;
		// Rounded top that drops off at the rim.
		float H = static_cast<float>(Hills * (1.0 - R01 * R01) + 12.0 * (1.0 - R01 * R01) - 6.0 * FMath::Pow(R01, 6.f));
		const float D = FVector2D::Distance(FVector2D(X, Y), LakeC);
		if (D < LakeR + LakeShore)
		{
			const float Bed = D < LakeR ? LakeLevel - 0.6f - 3.5f * (1.f - (D / LakeR) * (D / LakeR)) : LakeLevel + 0.3f;
			H = FMath::Lerp(H, Bed, 1.f - FMath::SmoothStep(LakeR, LakeR + LakeShore, D));
		}
		return H;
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

	// The stream: from the lake's edge to the rim, following the ground.
	const float LipR = EdgeRadius(FallA) * 0.985f;
	TArray<FVector> Stream;
	const float StreamFrom = EdgeRadius(FallA) * 0.55f + LakeR - 4.f;
	for (float Rr = StreamFrom; Rr <= LipR; Rr += 6.f)
	{
		const FVector2D P = FallDir * Rr;
		Stream.Add(FVector(P.X, P.Y, TopHeight(P.X, P.Y, Rr / EdgeRadius(FallA)) + 0.35f));
	}
	BuildWaterfall(Gen, Stream, FVector(LakeC.X, LakeC.Y, LakeLevel), LakeR, 0.0);
}

void ASnowmanFloatingIsland::BuildWaterfall(const terrain::Generator& Gen, const TArray<FVector>& StreamLocal, const FVector& LakeLocal, float LakeRadius, double GroundBaseZ)
{
	using L = terrain::ZoneLayout;
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cyl = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	UStaticMesh* Sph = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	UMaterialInterface* Glow = snowman_world::BeamMaterial();
	UMaterialInterface* Lit = snowman_world::BuildingMaterial();
	if (!Cube || !Cyl || !Sph || StreamLocal.Num() == 0)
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
	// Lit water, not glowing: deep blue still water, paler white-blue falling water.
	UInstancedStaticMeshComponent* Still = MakeISM(Cyl, Lit, TEXT("Tint"), FLinearColor(0.025f, 0.07f, 0.10f));
	UInstancedStaticMeshComponent* Flow = MakeISM(Cube, Lit, TEXT("Tint"), FLinearColor(0.10f, 0.17f, 0.21f));
	UInstancedStaticMeshComponent* Fall = MakeISM(Cube, Lit, TEXT("Tint"), FLinearColor(0.42f, 0.52f, 0.58f));
	UInstancedStaticMeshComponent* Foam = MakeISM(Sph, Lit, TEXT("Tint"), FLinearColor(0.62f, 0.68f, 0.72f));
	UInstancedStaticMeshComponent* Mist = MakeISM(Sph, Glow, TEXT("Color"), FLinearColor(0.02f, 0.025f, 0.03f));

	const FVector Base = GetActorLocation();
	// The lake on the island.
	Still->AddInstance(FTransform(FRotator::ZeroRotator, Base + LakeLocal * UU, FVector(LakeRadius * 2.f + 4.f, LakeRadius * 2.f + 4.f, 0.1f)), true);
	// The stream to the rim.
	for (int32 I = 0; I + 1 < StreamLocal.Num(); ++I)
	{
		const FVector A = Base + StreamLocal[I] * UU, B = Base + StreamLocal[I + 1] * UU;
		const FVector D = B - A;
		Flow->AddInstance(FTransform(D.Rotation(), (A + B) * 0.5, FVector(D.Size() / UU + 1.0, 7.0, 0.15)), true);
	}
	// The fall: wide sheets of water from the lip down to the pool.
	const FVector Top = Base + StreamLocal.Last() * UU;
	const double PoolZ = GroundBaseZ + Gen.PondFloor() * UU;
	const FVector Bottom(L::PondX * UU, L::PondY * UU, PoolZ);
	const FVector Down = Bottom - Top;
	const FVector Across = FVector::CrossProduct(Down.GetSafeNormal(), FVector::UpVector).GetSafeNormal();
	const FRotator Along = Down.Rotation();
	const double Len = Down.Size() / UU;
	for (int32 I = 0; I < 3; ++I)
	{
		// Sheet: long along the drop, wide across it, thin front to back; offset sheets give it body.
		const FVector Off = Across * ((I - 1) * 350.0) + FVector(0, 0, I * -900.0);
		const FTransform Xf(Along + FRotator(0.0, 0.0, 90.0), (Top + Bottom) * 0.5 + Off, FVector(Len, 1.2 + I * 0.4, 9.0 - I * 2.0));
		Fall->AddInstance(Xf, true);
	}
	// White water at the lip and where it lands, a soft mist over the pool.
	for (int32 I = 0; I < 5; ++I)
	{
		Foam->AddInstance(FTransform(FRotator::ZeroRotator, Top + Across * ((I - 2) * 250.0) - FVector(0, 0, 80.0), FVector(4.0, 4.0, 2.0)), true);
	}
	for (int32 I = 0; I < 14; ++I)
	{
		const double A = I * 2.0 * PI / 14.0, R = 700.0 + (I % 3) * 350.0;
		Foam->AddInstance(FTransform(FRotator::ZeroRotator, Bottom + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 40.0), FVector(7.0, 7.0, 1.4)), true);
	}
	Mist->AddInstance(FTransform(FRotator::ZeroRotator, Bottom + FVector(0, 0, 500.0), FVector(28.0, 28.0, 10.0)), true);
	// The giant pool under the fall.
	Still->AddInstance(FTransform(FRotator::ZeroRotator, Bottom - FVector(0, 0, 40.0), FVector(L::PondR * 2.0, L::PondR * 2.0, 0.2)), true);
}

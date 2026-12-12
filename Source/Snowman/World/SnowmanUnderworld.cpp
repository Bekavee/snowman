#include "SnowmanUnderworld.h"

#include "CaveLayout.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "EncounterActor.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#endif

namespace
{
constexpr float UU = 100.f;

// Cave rock: vertex color is the surface color, vertex alpha is how much it glows.
UMaterialInterface* CaveMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	using snowman_world::NewExpr;
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanCave"));
	Mat->TwoSided = true; // the tunnel mouth is seen from outside too
	UMaterialExpressionVertexColor* VC = NewExpr<UMaterialExpressionVertexColor>(Mat);
	UMaterialExpressionPower* Linear = NewExpr<UMaterialExpressionPower>(Mat);
	Linear->Base.Connect(0, VC);
	Linear->ConstExponent = 2.2f;
	UMaterialExpressionMultiply* Glow = NewExpr<UMaterialExpressionMultiply>(Mat);
	Glow->A.Connect(0, Linear);
	Glow->B.Connect(4, VC); // alpha
	UMaterialExpressionMultiply* GlowStrong = NewExpr<UMaterialExpressionMultiply>(Mat);
	GlowStrong->A.Connect(0, Glow);
	GlowStrong->ConstB = 6.f;
	Mat->GetEditorOnlyData()->BaseColor.Connect(0, Linear);
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, GlowStrong);
	Mat->GetEditorOnlyData()->Roughness.Constant = 0.85f;
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

// Plain unlit glow with a Color parameter (crystals, lake).
UMaterialInterface* GlowSolidMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	using snowman_world::NewExpr;
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanGlowSolid"));
	Mat->SetShadingModel(MSM_Unlit);
	Mat->bUsedWithInstancedStaticMeshes = true;
	UMaterialExpressionVectorParameter* Color = NewExpr<UMaterialExpressionVectorParameter>(Mat);
	Color->ParameterName = TEXT("Color");
	Color->DefaultValue = FLinearColor(0.2f, 2.f, 2.f);
	Mat->GetEditorOnlyData()->EmissiveColor.Connect(0, Color);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	return Cached.Get();
}

FColor Col(float R, float G, float B, float Glow = 0.f)
{
	auto Q = [](float V) { return static_cast<uint8>(FMath::Clamp(V, 0.f, 1.f) * 255.f + 0.5f); };
	return FColor(Q(R), Q(G), Q(B), Q(Glow));
}

FColor Mix(const FColor& A, const FColor& B, float T)
{
	T = FMath::Clamp(T, 0.f, 1.f);
	auto L = [T](uint8 X, uint8 Y) { return static_cast<uint8>(FMath::RoundToInt(X + (Y - X) * T)); };
	return FColor(L(A.R, B.R), L(A.G, B.G), L(A.B, B.B), L(A.A, B.A));
}

struct FSection
{
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<FColor> Colors;
	TArray<int32> Tris;

	void Tri(int32 A, int32 B, int32 C, const FVector& Want)
	{
		const FVector Math = FVector::CrossProduct(Verts[B] - Verts[A], Verts[C] - Verts[A]);
		if (FVector::DotProduct(Math, Want) > 0.f)
		{
			Swap(B, C);
		}
		Tris.Append({ A, B, C });
	}
};
} // namespace

ASnowmanUnderworld::ASnowmanUnderworld()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Cave"));
	Mesh->bUseAsyncCooking = false;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	RootComponent = Mesh;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	auto MakeCrystals = [this, &Cone](const TCHAR* Name)
	{
		UInstancedStaticMeshComponent* C = CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
		C->SetupAttachment(Mesh);
		C->SetStaticMesh(Cone.Object);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		return C;
	};
	CrystalsCyan = MakeCrystals(TEXT("CrystalsCyan"));
	CrystalsViolet = MakeCrystals(TEXT("CrystalsViolet"));
	Lake = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lake"));
	Lake->SetupAttachment(Mesh);
	Lake->SetStaticMesh(Plane.Object);
	Lake->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lake->SetCastShadow(false);
}

void ASnowmanUnderworld::Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	BuildTunnel(Gen, Cave);
	BuildCavern(Gen, Cave);
	PlaceCrystalsAndLights(Gen, Cave);
	SpawnDemons(Cave);
	if (UMaterialInterface* M = CaveMaterial())
	{
		Mesh->SetMaterial(0, M);
		Mesh->SetMaterial(1, M);
		Mesh->SetMaterial(2, M);
	}
	const terrain::V3 E = Cave.Entrance();
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld built: cave mouth at (%.0f, %.0f) m, height %.0f m; tunnel %d m long; cavern centered at (%.0f, %.0f) m"),
		E.X, E.Y, E.Z, static_cast<int32>(Cave.Path().size() * terrain::CaveLayout::Step), Cave.CenterX, Cave.CenterY);
}

void ASnowmanUnderworld::BuildTunnel(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	using terrain::CaveLayout;
	const std::vector<terrain::V3>& Path = Cave.Path();
	const FVector Side(-Cave.DirY(), Cave.DirX(), 0.0);

	// Cross-section: arch from right to left over the top, then the floor back.
	TArray<FVector2D> Shape; // (lateral, up) in meters
	constexpr int32 ArchSteps = 20;
	for (int32 I = 0; I <= ArchSteps; ++I)
	{
		const double Phi = PI * I / ArchSteps;
		Shape.Add(FVector2D(FMath::Cos(Phi) * CaveLayout::HalfWidth, FMath::Sin(Phi) * CaveLayout::Height));
	}
	constexpr int32 FloorSteps = 6;
	for (int32 I = 1; I < FloorSteps; ++I)
	{
		Shape.Add(FVector2D(-CaveLayout::HalfWidth + 2.0 * CaveLayout::HalfWidth * I / FloorSteps, 0.0));
	}
	const int32 Ring = Shape.Num();

	const FColor Mouth = Col(0.30f, 0.25f, 0.21f);
	const FColor Deep = Col(0.10f, 0.06f, 0.05f);      // scorched basalt further down
	const FColor Vein = Col(1.00f, 0.36f, 0.06f, 0.8f); // glowing lava cracks
	FSection S;
	const int32 N = static_cast<int32>(Path.size());
	for (int32 R = 0; R < N; ++R)
	{
		const terrain::V3& P = Path[R];
		const float Depth = FMath::Clamp(R / 60.f, 0.f, 1.f);
		for (int32 K = 0; K < Ring; ++K)
		{
			const FVector2D LU = Shape[K];
			// Rough walls: push in and out a little.
			const double Bump = (K <= ArchSteps) ? Gen.Fbm(R * 0.35 + K * 0.9, K * 0.4 - R * 0.1, 3) * 1.6 : 0.0;
			const FVector2D Off = LU + LU.GetSafeNormal() * Bump;
			const FVector Pos = (FVector(P.X, P.Y, P.Z) + Side * Off.X + FVector(0.0, 0.0, Off.Y)) * UU;
			S.Verts.Add(Pos);
			FColor C = Mix(Mouth, Deep, Depth);
			if (K > ArchSteps)
			{
				C = Mix(C, Col(0.08f, 0.07f, 0.07f), 0.5f); // darker floor
			}
			const double V = Gen.Fbm(R * 0.25 + 300.0, K * 0.6, 2);
			if (Depth > 0.3f && V > 0.32 && K <= ArchSteps)
			{
				C = Vein;
			}
			S.Colors.Add(C);
			const FVector Center = FVector(P.X, P.Y, P.Z + CaveLayout::Height * 0.45) * UU;
			S.Normals.Add((Center - Pos).GetSafeNormal());
		}
	}
	for (int32 R = 0; R + 1 < N; ++R)
	{
		const FVector Center = FVector(Path[R].X, Path[R].Y, Path[R].Z + CaveLayout::Height * 0.45) * UU;
		for (int32 K = 0; K < Ring; ++K)
		{
			const int32 A = R * Ring + K, B = R * Ring + (K + 1) % Ring;
			const int32 C = A + Ring, D = B + Ring;
			S.Tri(A, C, D, Center - S.Verts[A]);
			S.Tri(A, D, B, Center - S.Verts[A]);
		}
	}
	Mesh->CreateMeshSection(0, S.Verts, S.Tris, S.Normals, TArray<FVector2D>(), S.Colors, TArray<FProcMeshTangent>(), true);
}

void ASnowmanUnderworld::BuildCavern(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	using terrain::CaveLayout;
	constexpr double Cell = 8.0;
	const int32 Side = static_cast<int32>(2.0 * CaveLayout::HalfSize / Cell) + 1;
	const double X0 = Cave.CenterX - CaveLayout::HalfSize, Y0 = Cave.CenterY - CaveLayout::HalfSize;

	for (int32 Pass = 0; Pass < 2; ++Pass) // 0 floor, 1 ceiling
	{
		const bool bCeil = Pass == 1;
		FSection S;
		S.Verts.Reserve(Side * Side);
		TArray<double> Hs;
		Hs.SetNumUninitialized(Side * Side);
		for (int32 Y = 0; Y < Side; ++Y)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const double WX = X0 + X * Cell, WY = Y0 + Y * Cell;
				Hs[Y * Side + X] = bCeil ? Cave.CavernCeiling(WX, WY) : Cave.CavernFloor(WX, WY);
			}
		}
		auto H = [&](int32 X, int32 Y) { return Hs[FMath::Clamp(Y, 0, Side - 1) * Side + FMath::Clamp(X, 0, Side - 1)]; };
		for (int32 Y = 0; Y < Side; ++Y)
		{
			for (int32 X = 0; X < Side; ++X)
			{
				const double WX = X0 + X * Cell, WY = Y0 + Y * Cell;
				const double Hv = H(X, Y);
				const double DX = (H(X + 1, Y) - H(X - 1, Y)) / (2.0 * Cell);
				const double DY = (H(X, Y + 1) - H(X, Y - 1)) / (2.0 * Cell);
				FVector Nrm = FVector(-DX, -DY, 1.0).GetSafeNormal();
				if (bCeil)
				{
					Nrm = -Nrm;
				}
				S.Verts.Add(FVector(WX, WY, Hv) * UU);
				S.Normals.Add(Nrm);

				FColor C;
				if (bCeil)
				{
					// Soot-black basalt with a few smouldering ember specks.
					C = Col(0.06f, 0.045f, 0.04f);
					if (Gen.Fbm(WX / 6.0 + 900.0, WY / 6.0, 2) > 0.47)
					{
						C = Col(1.0f, 0.25f, 0.04f, 0.7f);
					}
				}
				else
				{
					// Hellish floor: obsidian and ash, split by glowing lava cracks.
					C = Col(0.07f, 0.04f, 0.035f);
					const double Ash = Gen.Fbm(WX / 70.0 + 400.0, WY / 70.0 - 200.0, 3);
					if (Ash > 0.1)
					{
						C = Mix(C, Col(0.20f, 0.17f, 0.15f), static_cast<float>((Ash - 0.1) * 4.0));
					}
					const double Crack = FMath::Abs(Gen.Fbm(WX / 55.0 - 600.0, WY / 55.0 + 120.0, 3));
					if (Crack < 0.035)
					{
						C = Col(1.0f, 0.33f, 0.05f, static_cast<float>(1.0 - Crack / 0.035) * 0.9f);
					}
					const double Scorch = Gen.Fbm(WX / 300.0 - 50.0, WY / 300.0 + 80.0, 2);
					if (Scorch > 0.25)
					{
						C = Mix(C, Col(0.35f, 0.08f, 0.03f, 0.25f), static_cast<float>((Scorch - 0.25) * 3.0));
					}
				}
				S.Colors.Add(C);
			}
		}
		const FVector Want = bCeil ? FVector::DownVector : FVector::UpVector;
		for (int32 Y = 0; Y + 1 < Side; ++Y)
		{
			for (int32 X = 0; X + 1 < Side; ++X)
			{
				const int32 V0 = Y * Side + X, V1 = V0 + 1, V2 = V0 + Side, V3 = V2 + 1;
				// Skip cells the tunnel passes through, and ceiling cells that are sealed shut.
				const double CX = X0 + (X + 0.5) * Cell, CY = Y0 + (Y + 0.5) * Cell;
				const double CZ = (Hs[V0] + Hs[V3]) * 0.5;
				if (Cave.InTunnel(CX, CY, CZ, 1.5))
				{
					continue;
				}
				S.Tri(V0, V2, V1, Want);
				S.Tri(V1, V2, V3, Want);
			}
		}
		Mesh->CreateMeshSection(1 + Pass, S.Verts, S.Tris, S.Normals, TArray<FVector2D>(), S.Colors, TArray<FProcMeshTangent>(), true);
	}
}

void ASnowmanUnderworld::PlaceCrystalsAndLights(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	using terrain::CaveLayout;
	UMaterialInterface* Glow = GlowSolidMaterial();
	if (Glow)
	{
		UMaterialInstanceDynamic* Cyan = UMaterialInstanceDynamic::Create(Glow, this);
		Cyan->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.6f, 0.9f, 0.08f)); // hellfire orange
		CrystalsCyan->SetMaterial(0, Cyan);
		UMaterialInstanceDynamic* Violet = UMaterialInstanceDynamic::Create(Glow, this);
		Violet->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.6f, 0.12f, 0.05f)); // blood red
		CrystalsViolet->SetMaterial(0, Violet);
		UMaterialInstanceDynamic* LakeMat = UMaterialInstanceDynamic::Create(Glow, this);
		LakeMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(4.f, 0.9f, 0.1f)); // lava
		Lake->SetMaterial(0, LakeMat);
	}

	// A lava lake filling the low parts of the cavern floor.
	Lake->SetWorldLocation(FVector(Cave.CenterX, Cave.CenterY, CaveLayout::FloorBase - 12.0) * UU);
	Lake->SetWorldScale3D(FVector(CaveLayout::HalfSize * 2.0, CaveLayout::HalfSize * 2.0, 1.0)); // plane is 1 m

	FRandomStream Rng(4242);
	TArray<FTransform> Cyan, Violet;
	int32 Lights = 0;
	auto AddLight = [this, &Lights](const FVector& At, const FLinearColor& Color, float Intensity, float Radius)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetupAttachment(Mesh);
		L->RegisterComponent();
		L->SetWorldLocation(At);
		L->SetLightColor(Color);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Intensity);
		L->SetAttenuationRadius(Radius);
		L->SetCastShadows(false);
		++Lights;
	};
	for (int32 I = 0; I < 320; ++I)
	{
		const double X = Cave.CenterX + Rng.FRandRange(-CaveLayout::HalfSize + 150.0, CaveLayout::HalfSize - 150.0);
		const double Y = Cave.CenterY + Rng.FRandRange(-CaveLayout::HalfSize + 150.0, CaveLayout::HalfSize - 150.0);
		const double Z = Cave.CavernFloor(X, Y);
		if (Cave.CavernCeiling(X, Y) - Z < 20.0 || Z < CaveLayout::FloorBase - 12.0)
		{
			continue; // too low a ceiling, or under the lake
		}
		const bool bViolet = Gen.Fbm(X / 400.0, Y / 400.0, 2) > 0.05;
		const int32 Count = Rng.RandRange(3, 7);
		const float Size = Rng.FRandRange(1.f, 3.5f); // meters
		for (int32 K = 0; K < Count; ++K)
		{
			const FVector At = FVector(X + Rng.FRandRange(-3.f, 3.f), Y + Rng.FRandRange(-3.f, 3.f), Z - 0.5) * UU;
			const FRotator Tilt(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-30.f, 30.f));
			const float S = Size * Rng.FRandRange(0.4f, 1.f);
			(bViolet ? Violet : Cyan).Add(FTransform(Tilt, At, FVector(S * 0.3f, S * 0.3f, S * 2.2f)));
		}
		if (I % 10 == 0)
		{
			AddLight(FVector(X, Y, Z + 4.0) * UU, bViolet ? FLinearColor(1.f, 0.12f, 0.04f) : FLinearColor(1.f, 0.45f, 0.1f), 60.f, 6000.f);
		}
	}
	CrystalsCyan->AddInstances(Cyan, false);
	CrystalsViolet->AddInstances(Violet, false);

	// Faint ember glow down the tunnel so it's never pitch black.
	const std::vector<terrain::V3>& Path = Cave.Path();
	for (size_t I = 25; I < Path.size(); I += 20)
	{
		AddLight(FVector(Path[I].X, Path[I].Y, Path[I].Z + 6.0) * UU, FLinearColor(1.f, 0.35f, 0.08f), 10.f, 3500.f);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d crystals, %d lights"), Cyan.Num() + Violet.Num(), Lights);
}

void ASnowmanUnderworld::SpawnDemons(const terrain::CaveLayout& Cave)
{
	using terrain::CaveLayout;
	// Demon and ghoul encounters on the cavern floor (they get underworld looks
	// because they spawn below the surface). One waits near the tunnel's end.
	FRandomStream Rng(666);
	const terrain::V3 End = Cave.Path().back();
	TArray<FVector2D> Spots;
	Spots.Add(FVector2D(End.X + Cave.DirX() * 60.0, End.Y + Cave.DirY() * 60.0));
	for (int32 Try = 0; Try < 200 && Spots.Num() < 10; ++Try)
	{
		const FVector2D P(Cave.CenterX + Rng.FRandRange(-CaveLayout::HalfSize + 250.0, CaveLayout::HalfSize - 250.0),
			Cave.CenterY + Rng.FRandRange(-CaveLayout::HalfSize + 250.0, CaveLayout::HalfSize - 250.0));
		bool bFar = true;
		for (const FVector2D& Q : Spots)
		{
			bFar &= FVector2D::Distance(P, Q) > 250.0;
		}
		const double Z = Cave.CavernFloor(P.X, P.Y);
		if (bFar && Z > CaveLayout::FloorBase - 8.0 && Cave.CavernCeiling(P.X, P.Y) - Z > 30.0)
		{
			Spots.Add(P);
		}
	}
	int32 Spawned = 0;
	for (const FVector2D& P : Spots)
	{
		const FVector At(P.X * UU, P.Y * UU, (Cave.CavernFloor(P.X, P.Y) + 1.0) * UU);
		const FRotator Facing(0.f, Rng.FRandRange(0.f, 360.f), 0.f);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (GetWorld()->SpawnActor<AEncounterActor>(At, Facing, Params))
		{
			++Spawned;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d demon encounters"), Spawned);
}

#include "SnowmanTerrain.h"

#include "TerrainGen.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformTime.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/StrongObjectPtr.h"
#if WITH_EDITOR
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionVertexColor.h"
#endif

DEFINE_LOG_CATEGORY(LogSnowmanWorld);

namespace
{
constexpr float MetersToUU = 100.f;
constexpr int32 ChunkCells = 128;

// Lit material that shows the painted vertex colors. Built in code like the
// duel effects' glow material, so it only exists in editor builds (how the
// prototype runs today). A packaged game needs a real asset.
UMaterialInterface* GroundMaterial()
{
	static TStrongObjectPtr<UMaterialInterface> Cached;
	static bool bTried = false;
	if (Cached.IsValid() || bTried)
	{
		return Cached.Get();
	}
	bTried = true;
#if WITH_EDITOR
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanGround"));
	UMaterialExpressionVertexColor* VC = NewObject<UMaterialExpressionVertexColor>(Mat);
	UMaterialExpressionConstant* Gamma = NewObject<UMaterialExpressionConstant>(Mat);
	Gamma->R = 2.2f; // vertex colors are stored as sRGB bytes
	UMaterialExpressionPower* Pow = NewObject<UMaterialExpressionPower>(Mat);
	Pow->Base.Connect(0, VC);
	Pow->Exponent.Connect(0, Gamma);
	UMaterialExpressionConstant* Rough = NewObject<UMaterialExpressionConstant>(Mat);
	Rough->R = 0.92f;
	for (UMaterialExpression* Expr : TArray<UMaterialExpression*>{ VC, Gamma, Pow, Rough })
	{
		Expr->Material = Mat;
		Mat->GetExpressionCollection().AddExpression(Expr);
	}
	Mat->GetEditorOnlyData()->BaseColor.Connect(0, Pow);
	Mat->GetEditorOnlyData()->Roughness.Connect(0, Rough);
	Mat->PreEditChange(nullptr);
	Mat->PostEditChange();
	Cached.Reset(Mat);
#endif
	if (!Cached.IsValid())
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Ground material unavailable; terrain uses the plain shape material."));
	}
	return Cached.Get();
}
} // namespace

ASnowmanTerrain::ASnowmanTerrain()
{
	PrimaryActorTick.bCanEverTick = false;

	Ground = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ground"));
	Ground->bUseAsyncCooking = false; // collision must exist before the player lands
	Ground->SetCollisionProfileName(TEXT("BlockAll"));
	Ground->bUseComplexAsSimpleCollision = true;
	Ground->SetCastShadow(true);
	RootComponent = Ground;

	Water = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Water"));
	Water->SetupAttachment(Ground);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	if (Plane.Succeeded())
	{
		Water->SetStaticMesh(Plane.Object);
	}
	Water->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Water->SetCastShadow(false);
}

void ASnowmanTerrain::BeginPlay()
{
	Super::BeginPlay();
	Build();
}

float ASnowmanTerrain::GroundZ(float X, float Y) const
{
	if (!Gen)
	{
		return GetActorLocation().Z;
	}
	const FVector Local = GetActorTransform().InverseTransformPosition(FVector(X, Y, 0.f));
	return GetActorLocation().Z + static_cast<float>(Gen->Height(Local.X / MetersToUU, Local.Y / MetersToUU)) * MetersToUU;
}

void ASnowmanTerrain::Build()
{
	if (bBuilt)
	{
		return;
	}
	bBuilt = true;
	const double Start = FPlatformTime::Seconds();

	terrain::Params P;
	uint32 Seed = P.Seed;
	if (FParse::Value(FCommandLine::Get(), TEXT("TerrainSeed="), Seed))
	{
		P.Seed = Seed;
	}
	float Cell = 0.f;
	if (FParse::Value(FCommandLine::Get(), TEXT("TerrainCell="), Cell) && Cell >= 2.f)
	{
		P.CellMeters = Cell;
	}
	Gen = MakeUnique<terrain::Generator>(P);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Building terrain (seed %u, cell %.0f m)..."), P.Seed, P.CellMeters);

	std::vector<float> Heights;
	Gen->BuildHeights(Heights);
	const int32 N = Gen->VertsPerSide();
	const double CellM = P.CellMeters;
	auto H = [&](int32 X, int32 Y)
	{
		X = FMath::Clamp(X, 0, N - 1);
		Y = FMath::Clamp(Y, 0, N - 1);
		return static_cast<double>(Heights[static_cast<size_t>(Y) * N + X]);
	};

	UMaterialInterface* Mat = GroundMaterial();
	const int32 Cells = N - 1;
	const int32 Chunks = FMath::DivideAndRoundUp(Cells, ChunkCells);
	int32 Section = 0;
	// Kept outside the loop so the last chunk can be re-sent once with collision (see below).
	TArray<FVector> Verts;
	TArray<FVector> Normals;
	TArray<FVector2D> UVs;
	TArray<FColor> Colors;
	TArray<int32> Tris;
	for (int32 CY = 0; CY < Chunks; ++CY)
	{
		for (int32 CX = 0; CX < Chunks; ++CX)
		{
			const int32 X0 = CX * ChunkCells, Y0 = CY * ChunkCells;
			const int32 X1 = FMath::Min(X0 + ChunkCells, Cells), Y1 = FMath::Min(Y0 + ChunkCells, Cells);
			const int32 W = X1 - X0 + 1, D = Y1 - Y0 + 1;

			Verts.Reset();
			Normals.Reset();
			UVs.Reset();
			Colors.Reset();
			Tris.Reset();
			Verts.Reserve(W * D);
			Normals.Reserve(W * D);
			UVs.Reserve(W * D);
			Colors.Reserve(W * D);
			Tris.Reserve((W - 1) * (D - 1) * 6);

			for (int32 Y = Y0; Y <= Y1; ++Y)
			{
				for (int32 X = X0; X <= X1; ++X)
				{
					const double WX = Gen->GridToWorld(X), WY = Gen->GridToWorld(Y);
					const double Hv = H(X, Y);
					const double DX = (H(X + 1, Y) - H(X - 1, Y)) / (2.0 * CellM);
					const double DY = (H(X, Y + 1) - H(X, Y - 1)) / (2.0 * CellM);
					const FVector Nrm = FVector(-DX, -DY, 1.0).GetSafeNormal();
					const terrain::Rgb C = Gen->Color(WX, WY, Hv, 1.0 - Nrm.Z);

					Verts.Add(FVector(WX, WY, Hv) * MetersToUU);
					Normals.Add(Nrm);
					UVs.Add(FVector2D(WX / 4.0, WY / 4.0)); // one UV tile per 4 m, for future textures
					Colors.Add(FColor(
						static_cast<uint8>(FMath::Clamp(C.R, 0.f, 1.f) * 255.f + 0.5f),
						static_cast<uint8>(FMath::Clamp(C.G, 0.f, 1.f) * 255.f + 0.5f),
						static_cast<uint8>(FMath::Clamp(C.B, 0.f, 1.f) * 255.f + 0.5f)));
				}
			}
			for (int32 Y = 0; Y < D - 1; ++Y)
			{
				for (int32 X = 0; X < W - 1; ++X)
				{
					const int32 V0 = Y * W + X, V1 = V0 + 1, V2 = V0 + W, V3 = V2 + 1;
					// Unreal front faces: this order faces +Z.
					Tris.Append({ V0, V2, V1, V1, V2, V3 });
				}
			}
			// No collision yet: every section created with collision rebuilds the
			// collision of all sections so far, which made startup hang.
			Ground->CreateMeshSection(Section, Verts, Tris, Normals, UVs, Colors, TArray<FProcMeshTangent>(), false);
			if (Mat)
			{
				Ground->SetMaterial(Section, Mat);
			}
			++Section;
		}
	}

	// Collision for the whole terrain, cooked once: flag every section, then
	// re-send the last one with collision on to trigger a single rebuild.
	const double CollisionStart = FPlatformTime::Seconds();
	if (Section > 0)
	{
		for (int32 I = 0; I < Section - 1; ++I)
		{
			if (FProcMeshSection* Sec = Ground->GetProcMeshSection(I))
			{
				Sec->bEnableCollision = true;
			}
		}
		Ground->CreateMeshSection(Section - 1, Verts, Tris, Normals, UVs, Colors, TArray<FProcMeshTangent>(), true);
		if (Mat)
		{
			Ground->SetMaterial(Section - 1, Mat);
		}
	}
	const double CollisionSeconds = FPlatformTime::Seconds() - CollisionStart;

	// One flat lake surface; it only shows where the ground dips below it.
	const float Size = static_cast<float>(P.SizeMeters) * MetersToUU;
	Water->SetRelativeLocation(FVector(0.f, 0.f, static_cast<float>(P.WaterLevel) * MetersToUU));
	Water->SetRelativeScale3D(FVector(Size / 100.f, Size / 100.f, 1.f)); // the engine plane is 1 m
	if (UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		UMaterialInstanceDynamic* WaterMat = UMaterialInstanceDynamic::Create(Base, this);
		WaterMat->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.02f, 0.28f, 0.36f));
		Water->SetMaterial(0, WaterMat);
	}

	UE_LOG(LogSnowmanWorld, Log, TEXT("Terrain built: seed %u, %d x %d vertices, %d sections, %.0f m wide, %.1f s (collision %.1f s)"),
		P.Seed, N, N, Section, P.SizeMeters, FPlatformTime::Seconds() - Start, CollisionSeconds);
}

#include "SnowmanTerrain.h"

#include "TerrainGen.h"
#include "WorldTextures.h"
#include "Engine/Texture2D.h"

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
#include "RuntimeMaterial.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDistance.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionConstant.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDivide.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPower.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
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
	using snowman_world::NewExpr;
	UMaterial* Mat = NewObject<UMaterial>(GetTransientPackage(), TEXT("M_SnowmanGround"));

	// Painted vertex colors (stored as sRGB bytes).
	UMaterialExpressionVertexColor* VC = NewExpr<UMaterialExpressionVertexColor>(Mat);
	UMaterialExpressionPower* Linear = NewExpr<UMaterialExpressionPower>(Mat);
	Linear->Base.Connect(0, VC);
	// 1.6 instead of the exact 2.2 lifts the dark forest palette (a 2.2 curve put
	// the greens at 1-2% albedo, which went pitch black at night).
	Linear->ConstExponent = 1.6f;

	// Real ground photos (CC0, Poly Haven) add fine detail on top of the painted
	// colors: forest floor on flat ground, rock on slopes (projected sideways on
	// cliffs), snow where the paint is white. Fades out with distance.
	UTexture* DefaultTex = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/DefaultTexture.DefaultTexture"));
	auto TexParam = [Mat, DefaultTex](const TCHAR* Name)
	{
		UMaterialExpressionTextureObjectParameter* T = NewExpr<UMaterialExpressionTextureObjectParameter>(Mat);
		T->ParameterName = Name;
		T->Texture = DefaultTex;
		T->SamplerType = SAMPLERTYPE_Color;
		return T;
	};
	auto ScalarParam = [Mat](const TCHAR* Name, float Default)
	{
		UMaterialExpressionScalarParameter* P = NewExpr<UMaterialExpressionScalarParameter>(Mat);
		P->ParameterName = Name;
		P->DefaultValue = Default;
		return P;
	};
	UMaterialExpressionCameraPositionWS* CamPos = NewExpr<UMaterialExpressionCameraPositionWS>(Mat);
	UMaterialExpressionWorldPosition* DetailPos = NewExpr<UMaterialExpressionWorldPosition>(Mat);
	UMaterialExpressionDistance* CamDist = NewExpr<UMaterialExpressionDistance>(Mat);
	CamDist->A.Connect(0, CamPos);
	CamDist->B.Connect(0, DetailPos);
	UMaterialExpressionVertexNormalWS* DetailNormal = NewExpr<UMaterialExpressionVertexNormalWS>(Mat);
	UMaterialExpressionCustom* Detail = NewExpr<UMaterialExpressionCustom>(Mat);
	Detail->OutputType = CMOT_Float3;
	Detail->Description = TEXT("GroundDetail");
	Detail->Code = TEXT(R"HLSL(
float3 n = normalize(N);
float slope = 1.0 - saturate((n.z - 0.72) / 0.18);
float2 uvG = WP.xy / 450.0;
float3 g = Texture2DSample(GrassTex, GrassTexSampler, uvG).rgb / max(GAvg, 0.01);
g = lerp(g, Texture2DSample(GrassTex, GrassTexSampler, uvG * 0.137 + 0.31).rgb / max(GAvg, 0.01), 0.35);
float3 an = abs(n);
float2 uvR = (an.z > max(an.x, an.y)) ? WP.xy : ((an.x > an.y) ? WP.yz : WP.xz);
float3 r = Texture2DSample(RockTex, RockTexSampler, uvR / 900.0).rgb / max(RAvg, 0.01);
float3 s = Texture2DSample(SnowTex, SnowTexSampler, uvG * 0.6).rgb / max(SAvg, 0.01);
float lumVC = dot(VC, float3(0.3, 0.59, 0.11));
float snowy = saturate((lumVC - 0.3) * 5.0);
float3 tex = lerp(lerp(g, r, slope), s, snowy);
float m = dot(tex, float3(0.3, 0.59, 0.11));
float3 detail = lerp(float3(m, m, m), tex, 0.35);
float fade = saturate(1.0 - Dist / 15000.0) * HasTex;
return VC * lerp(float3(1, 1, 1), detail, fade * 0.9);
)HLSL");
	Detail->Inputs.Reset();
	auto AddInput = [Detail](const TCHAR* Name, UMaterialExpression* From)
	{
		FCustomInput In;
		In.InputName = Name;
		In.Input.Connect(0, From);
		Detail->Inputs.Add(In);
	};
	AddInput(TEXT("VC"), Linear);
	AddInput(TEXT("N"), DetailNormal);
	AddInput(TEXT("WP"), DetailPos);
	AddInput(TEXT("Dist"), CamDist);
	AddInput(TEXT("GrassTex"), TexParam(TEXT("GrassTex")));
	AddInput(TEXT("RockTex"), TexParam(TEXT("RockTex")));
	AddInput(TEXT("SnowTex"), TexParam(TEXT("SnowTex")));
	AddInput(TEXT("GAvg"), ScalarParam(TEXT("GrassAvg"), 0.18f));
	AddInput(TEXT("RAvg"), ScalarParam(TEXT("RockAvg"), 0.18f));
	AddInput(TEXT("SAvg"), ScalarParam(TEXT("SnowAvg"), 0.18f));
	AddInput(TEXT("HasTex"), ScalarParam(TEXT("HasTextures"), 0.f));

	// Wetness (rain): darker and shinier ground.
	UMaterialExpressionScalarParameter* Wet = NewExpr<UMaterialExpressionScalarParameter>(Mat);
	Wet->ParameterName = TEXT("Wetness");
	Wet->DefaultValue = 0.f;
	UMaterialExpressionLinearInterpolate* Darken = NewExpr<UMaterialExpressionLinearInterpolate>(Mat);
	Darken->ConstA = 1.f;
	Darken->ConstB = 0.55f;
	Darken->Alpha.Connect(0, Wet);
	UMaterialExpressionMultiply* WetColor = NewExpr<UMaterialExpressionMultiply>(Mat);
	WetColor->A.Connect(0, Detail);
	WetColor->B.Connect(0, Darken);
	UMaterialExpressionLinearInterpolate* Rough = NewExpr<UMaterialExpressionLinearInterpolate>(Mat);
	Rough->ConstA = 0.92f;
	Rough->ConstB = 0.3f;
	Rough->Alpha.Connect(0, Wet);

	// Snow settling on flat ground above a snow line that drops during snowstorms.
	UMaterialExpressionScalarParameter* SnowLine = NewExpr<UMaterialExpressionScalarParameter>(Mat);
	SnowLine->ParameterName = TEXT("SnowLine");
	SnowLine->DefaultValue = 1000000.f; // cm; above everything = no extra snow
	UMaterialExpressionScalarParameter* SnowCover = NewExpr<UMaterialExpressionScalarParameter>(Mat);
	SnowCover->ParameterName = TEXT("SnowCover");
	SnowCover->DefaultValue = 0.f;
	UMaterialExpressionWorldPosition* WorldPos = NewExpr<UMaterialExpressionWorldPosition>(Mat);
	UMaterialExpressionComponentMask* WorldZ = NewExpr<UMaterialExpressionComponentMask>(Mat);
	WorldZ->Input.Connect(0, WorldPos);
	WorldZ->R = 0; WorldZ->G = 0; WorldZ->B = 1; WorldZ->A = 0;
	UMaterialExpressionSubtract* AboveLine = NewExpr<UMaterialExpressionSubtract>(Mat);
	AboveLine->A.Connect(0, WorldZ);
	AboveLine->B.Connect(0, SnowLine);
	UMaterialExpressionDivide* LineBlend = NewExpr<UMaterialExpressionDivide>(Mat);
	LineBlend->A.Connect(0, AboveLine);
	LineBlend->ConstB = 8000.f; // fades in over 80 m of height
	UMaterialExpressionSaturate* LineMask = NewExpr<UMaterialExpressionSaturate>(Mat);
	LineMask->Input.Connect(0, LineBlend);
	UMaterialExpressionVertexNormalWS* Normal = NewExpr<UMaterialExpressionVertexNormalWS>(Mat);
	UMaterialExpressionComponentMask* Up = NewExpr<UMaterialExpressionComponentMask>(Mat);
	Up->Input.Connect(0, Normal);
	Up->R = 0; Up->G = 0; Up->B = 1; Up->A = 0;
	UMaterialExpressionSaturate* UpSat = NewExpr<UMaterialExpressionSaturate>(Mat);
	UpSat->Input.Connect(0, Up);
	UMaterialExpressionPower* Flat = NewExpr<UMaterialExpressionPower>(Mat);
	Flat->Base.Connect(0, UpSat);
	Flat->ConstExponent = 6.f; // only fairly flat ground holds snow
	UMaterialExpressionMultiply* SnowA = NewExpr<UMaterialExpressionMultiply>(Mat);
	SnowA->A.Connect(0, LineMask);
	SnowA->B.Connect(0, Flat);
	UMaterialExpressionMultiply* SnowAlpha = NewExpr<UMaterialExpressionMultiply>(Mat);
	SnowAlpha->A.Connect(0, SnowA);
	SnowAlpha->B.Connect(0, SnowCover);
	UMaterialExpressionConstant3Vector* SnowWhite = NewExpr<UMaterialExpressionConstant3Vector>(Mat);
	SnowWhite->Constant = FLinearColor(0.62f, 0.68f, 0.78f);
	UMaterialExpressionLinearInterpolate* Final = NewExpr<UMaterialExpressionLinearInterpolate>(Mat);
	Final->A.Connect(0, WetColor);
	Final->B.Connect(0, SnowWhite);
	Final->Alpha.Connect(0, SnowAlpha);

	Mat->GetEditorOnlyData()->BaseColor.Connect(0, Final);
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
	Cave = MakeUnique<terrain::CaveLayout>(*Gen);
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

	UMaterialInterface* Mat = nullptr;
	if (UMaterialInterface* Base = GroundMaterial())
	{
		GroundMID = UMaterialInstanceDynamic::Create(Base, this);
		Mat = GroundMID;
		// Ground photo textures, if Tools/fetch_world_textures.ps1 has been run.
		int32 Found = 0;
		const TPair<const TCHAR*, const TCHAR*> Slots[] = { { TEXT("grass"), TEXT("Grass") }, { TEXT("rock"), TEXT("Rock") }, { TEXT("snow"), TEXT("Snow") } };
		for (const TPair<const TCHAR*, const TCHAR*>& Slot : Slots)
		{
			float Avg = 0.18f;
			if (UTexture2D* Tex = snowman_world::LoadWorldTexture(Slot.Key, Avg))
			{
				GroundTextures.Add(Tex);
				GroundMID->SetTextureParameterValue(FName(FString(Slot.Value) + TEXT("Tex")), Tex);
				GroundMID->SetScalarParameterValue(FName(FString(Slot.Value) + TEXT("Avg")), Avg);
				++Found;
			}
		}
		GroundMID->SetScalarParameterValue(TEXT("HasTextures"), Found == 3 ? 1.f : 0.f);
	}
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
					// Cut the cave mouth: drop cells inside the tunnel (shrunk a little so
					// the ground overlaps the tunnel walls and leaves no gaps).
					const FVector Mid = (Verts[V0] + Verts[V3]) * (0.5 / MetersToUU);
					if (Cave->InTunnel(Mid.X, Mid.Y, Mid.Z, 2.0) || terrain::TempleLayout::CutsGround(Mid.X, Mid.Y, 4.0))
					{
						continue;
					}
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

void ASnowmanTerrain::SetWeatherLook(float Wetness, float SnowCover, float SnowLineZ)
{
	if (GroundMID)
	{
		GroundMID->SetScalarParameterValue(TEXT("Wetness"), Wetness);
		GroundMID->SetScalarParameterValue(TEXT("SnowCover"), SnowCover);
		GroundMID->SetScalarParameterValue(TEXT("SnowLine"), SnowLineZ);
	}
}

UMaterialInterface* ASnowmanTerrain::GetGroundMaterial() const
{
	return GroundMID;
}

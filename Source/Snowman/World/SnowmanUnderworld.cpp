#include "SnowmanUnderworld.h"

#include "CaveLayout.h"
#include "EncounterActor.h"
#include "ProcMeshKit.h"
#include "SnowmanHellCastle.h"
#include "SnowmanHellRuins.h"
#include "SnowmanPortal.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "UnderworldMaterials.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

using procmesh::Col;
using procmesh::Mix;
using terrain::CaveLayout;

namespace
{
constexpr double UU = 100.0;
constexpr double Gravity = 9.8;  // m/s^2
constexpr float EruptSeconds = 3.5f;

// Cheap deterministic 0..1 hash for per-blob randomness.
float Hash(int32 A, int32 B)
{
	const float S = FMath::Sin(A * 12.9898f + B * 78.233f) * 43758.5453f;
	return S - FMath::FloorToFloat(S);
}

UInstancedStaticMeshComponent* MakeISM(AActor* Owner, USceneComponent* Parent, const TCHAR* Name, UStaticMesh* Mesh, bool bShadow)
{
	UInstancedStaticMeshComponent* C = Owner->CreateDefaultSubobject<UInstancedStaticMeshComponent>(Name);
	C->SetupAttachment(Parent);
	C->SetStaticMesh(Mesh);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(bShadow);
	return C;
}
} // namespace

ASnowmanUnderworld::ASnowmanUnderworld()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Cave"));
	Mesh->bUseAsyncCooking = false;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	RootComponent = Mesh;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Plane(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sphere(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	SpikesOrange = MakeISM(this, Mesh, TEXT("SpikesOrange"), Cone.Object, false);
	SpikesRed = MakeISM(this, Mesh, TEXT("SpikesRed"), Cone.Object, false);
	Spires = MakeISM(this, Mesh, TEXT("Spires"), Cone.Object, true);
	Spires->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Spires->SetCollisionProfileName(TEXT("BlockAll"));
	GeyserBlobs = MakeISM(this, Mesh, TEXT("GeyserBlobs"), Sphere.Object, false);
	GeyserVents = MakeISM(this, Mesh, TEXT("GeyserVents"), Cylinder.Object, false);
	Pillars = MakeISM(this, Mesh, TEXT("Pillars"), Cube.Object, true);
	Pillars->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Pillars->SetCollisionProfileName(TEXT("BlockAll"));
	BrazierFlames = MakeISM(this, Mesh, TEXT("BrazierFlames"), Cone.Object, false);
	CreatureBody = MakeISM(this, Mesh, TEXT("CreatureBody"), Sphere.Object, false);
	CreatureGlow = MakeISM(this, Mesh, TEXT("CreatureGlow"), Sphere.Object, false);
	CoilBody = MakeISM(this, Mesh, TEXT("CoilBody"), Sphere.Object, true);
	CoilGlow = MakeISM(this, Mesh, TEXT("CoilGlow"), Sphere.Object, false);
	Lake = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Lake"));
	Lake->SetupAttachment(Mesh);
	Lake->SetStaticMesh(Plane.Object);
	Lake->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Lake->SetCastShadow(false);
}

UPointLightComponent* ASnowmanUnderworld::AddLight(const FVector& AtMeters, const FLinearColor& Color, float Candelas, float RadiusMeters)
{
	UPointLightComponent* L = NewObject<UPointLightComponent>(this);
	L->SetupAttachment(Mesh);
	L->RegisterComponent();
	L->SetWorldLocation(AtMeters * UU);
	L->SetLightColor(Color);
	L->SetIntensityUnits(ELightUnits::Candelas);
	L->SetIntensity(Candelas * LightBoost);
	L->SetAttenuationRadius(RadiusMeters * UU);
	L->SetCastShadows(false);
	++Lights;
	return L;
}

void ASnowmanUnderworld::Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	// -HellLight=N scales every underworld light (tuning without a rebuild).
	FParse::Value(FCommandLine::Get(), TEXT("HellLight="), LightBoost);
	const double Start = FPlatformTime::Seconds();
	BuildCave(Gen, Cave);
	BuildCavern(Gen, Cave);
	BuildLavafalls(Gen, Cave);
	// Every mesh section exists now (each new section re-cooks all collision so far).
	CookCollision();
	PlaceRocksAndSpikes(Gen, Cave);
	FindLavaEdges(Cave);
	PlaceGeysers(Cave);
	PlaceBraziers(Cave);
	PlaceLavaCreatures(Cave);
	PlacePortals(Gen, Cave);

	// The castle on the far side, in view from the arrival point.
	Castle = GetWorld()->SpawnActor<ASnowmanHellCastle>(FVector::ZeroVector, FRotator::ZeroRotator);
	if (Castle)
	{
		Castle->Build(Cave.CastleX(), Cave.CastleY(), Cave.CavernFloor(Cave.CastleX(), Cave.CastleY()));
	}
	// Ruined bridges over the broken causeway, ruins and hidden chests.
	if (ASnowmanHellRuins* Ruins = GetWorld()->SpawnActor<ASnowmanHellRuins>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		Ruins->Build(Gen, Cave);
	}
	SpawnDemons(Cave);

	const terrain::V3 E = Cave.Entrance();
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld built in %.1f s: cave mouth at (%.0f, %.0f) m, height %.0f m; cavern %.0f m wide at (%.0f, %.0f), floor %.0f m; %d lights, %d geysers"),
		FPlatformTime::Seconds() - Start, E.X, E.Y, E.Z, CaveLayout::HalfSize * 2.0, Cave.CenterX, Cave.CenterY, CaveLayout::FloorBase, Lights, Geysers.Num());
}

void ASnowmanUnderworld::BuildCave(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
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
	const FColor Deep = Col(0.13f, 0.08f, 0.06f);       // scorched rock toward the portal
	const FColor Vein = Col(1.00f, 0.36f, 0.06f, 0.6f); // glowing cracks near the portal
	procmesh::FSection S;
	const int32 N = static_cast<int32>(Path.size());
	auto RingPos = [&](int32 R, int32 K)
	{
		const terrain::V3& P = Path[R];
		const FVector2D LU = Shape[K];
		// Rough walls: push in and out a little.
		const double Bump = (K <= ArchSteps) ? Gen.Fbm(R * 0.35 + K * 0.9, K * 0.4 - R * 0.1, 3) * 1.6 : 0.0;
		const FVector2D Off = LU + LU.GetSafeNormal() * Bump;
		return FVector(P.X, P.Y, P.Z) + Side * Off.X + FVector(0.0, 0.0, Off.Y);
	};
	for (int32 R = 0; R < N; ++R)
	{
		const terrain::V3& P = Path[R];
		const float Depth = FMath::Clamp(R / float(FMath::Max(N - 1, 1)), 0.f, 1.f);
		const FVector Center(P.X, P.Y, P.Z + CaveLayout::Height * 0.45);
		for (int32 K = 0; K < Ring; ++K)
		{
			const FVector Pos = RingPos(R, K);
			S.Verts.Add(Pos);
			FColor C = Mix(Mouth, Deep, Depth);
			if (K > ArchSteps)
			{
				C = Mix(C, Col(0.08f, 0.07f, 0.07f), 0.5f); // darker floor
			}
			if (Depth > 0.5f && Gen.Fbm(R * 0.5 + 300.0, K * 0.6, 2) > 0.3 && K <= ArchSteps)
			{
				C = Vein;
			}
			S.Colors.Add(C);
			S.Normals.Add((Center - Pos).GetSafeNormal());
		}
	}
	for (int32 R = 0; R + 1 < N; ++R)
	{
		const FVector Center(Path[R].X, Path[R].Y, Path[R].Z + CaveLayout::Height * 0.45);
		for (int32 K = 0; K < Ring; ++K)
		{
			const int32 A = R * Ring + K, B = R * Ring + (K + 1) % Ring;
			const int32 C = A + Ring, D = B + Ring;
			// Front faces point into the cave (toward the center line).
			const FVector Want = Center - S.Verts[A];
			for (const FIntVector& T : { FIntVector(A, C, D), FIntVector(A, D, B) })
			{
				const FVector Math = FVector::CrossProduct(S.Verts[T.Y] - S.Verts[T.X], S.Verts[T.Z] - S.Verts[T.X]);
				if (FVector::DotProduct(Math, Want) > 0.0)
				{
					S.Tris.Append({ T.X, T.Z, T.Y });
				}
				else
				{
					S.Tris.Append({ T.X, T.Y, T.Z });
				}
			}
		}
	}
	// The outcrop: a thick, lumpy rock hill built over the whole cave on open
	// ground (nothing is cut out of the terrain). Its foot is buried in the
	// ground, a front face frames the mouth, and a rock ramp leads up to the
	// cave floor.
	{
		const FVector Dir(Cave.DirX(), Cave.DirY(), 0.0);
		auto Outer = [&](int32 R, int32 K)
		{
			const terrain::V3& P = Path[R];
			const FVector2D LU = Shape[K];
			const double Hump = FMath::Sin(PI * FMath::Clamp((R + 1.0) / (N + 1.0), 0.0, 1.0));
			const double T = 6.0 + 7.0 * Hump + Gen.Fbm(R * 0.45 + 50.0, K * 0.35, 3) * 3.5;
			const FVector2D Nrm2 = FVector2D(LU.X / (CaveLayout::HalfWidth * CaveLayout::HalfWidth), LU.Y / (CaveLayout::Height * CaveLayout::Height)).GetSafeNormal();
			const FVector2D Off = LU + Nrm2 * T;
			FVector W = FVector(P.X, P.Y, P.Z) + Side * Off.X + FVector(0.0, 0.0, Off.Y);
			if (K == 0 || K == ArchSteps)
			{
				W.Z = Gen.Height(W.X, W.Y) - 1.5; // foot buried in the ground
			}
			return W;
		};
		const FColor RockA = Col(0.24f, 0.21f, 0.18f), RockB = Col(0.15f, 0.13f, 0.12f), Moss = Col(0.16f, 0.20f, 0.11f);
		auto RockColor = [&](int32 R, int32 K)
		{
			FColor C = Mix(RockA, RockB, static_cast<float>(0.5 + 0.5 * Gen.Fbm(R * 0.9 + 3.0, K * 0.8, 2)));
			if (K > ArchSteps / 3 && K < ArchSteps * 2 / 3 && Gen.Fbm(R * 0.6, K * 0.6 + 40.0, 2) > 0.1)
			{
				C = Mix(C, Moss, 0.6f); // moss on top
			}
			return C;
		};
		for (int32 K = 0; K < ArchSteps; ++K)
		{
			for (int32 R = 0; R + 1 < N; ++R)
			{
				const FVector A = Outer(R, K), B = Outer(R, K + 1), Cc = Outer(R + 1, K + 1), D = Outer(R + 1, K);
				const FVector Center(Path[R].X, Path[R].Y, Path[R].Z + CaveLayout::Height * 0.3);
				S.Quad(A, B, Cc, D, RockColor(R, K), (A + Cc) * 0.5 - Center);
			}
			// Front face joining the inner arch to the outer rock.
			S.Quad(RingPos(0, K), RingPos(0, K + 1), Outer(0, K + 1), Outer(0, K), RockColor(0, K), -Dir);
			// Back of the hill.
			const terrain::V3& PB = Path[N - 1];
			const FVector Tip = FVector(PB.X, PB.Y, PB.Z + CaveLayout::Height * 0.4) + Dir * 16.0;
			S.Triangle(Outer(N - 1, K), Outer(N - 1, K + 1), Tip, RockColor(N - 1, K), Dir);
		}
		// Rock ramp from the ground up to the cave floor in front of the mouth.
		{
			const terrain::V3& P0 = Path[0];
			const FVector Top(P0.X, P0.Y, P0.Z - 0.02);
			const FVector FootXY = FVector(P0.X, P0.Y, 0.0) - Dir * 16.0;
			const double HalfW = CaveLayout::HalfWidth - 1.0;
			auto Ground = [&Gen](const FVector& V) { return FVector(V.X, V.Y, Gen.Height(V.X, V.Y) - 0.25); };
			const FVector TL = Top - Side * HalfW, TR = Top + Side * HalfW;
			const FVector FL = Ground(FootXY - Side * HalfW), FR = Ground(FootXY + Side * HalfW);
			const FColor RampC = Col(0.20f, 0.17f, 0.15f);
			S.Quad(TL, TR, FR, FL, RampC, FVector::UpVector);
			for (int32 E = -1; E <= 1; E += 2)
			{
				const FVector T0 = E < 0 ? TL : TR, F0 = E < 0 ? FL : FR;
				S.Quad(T0, F0, Ground(F0), Ground(T0) - FVector(0, 0, 1.0), RampC, Side * E);
			}
		}
	}

	// Back wall: a rock cap closing the cave behind the portal.
	{
		const terrain::V3& P = Path.back();
		const FVector Back(P.X, P.Y, P.Z + CaveLayout::Height * 0.45);
		const FVector Dir(Cave.DirX(), Cave.DirY(), 0.0);
		for (int32 K = 0; K < Ring; ++K)
		{
			const FVector A = RingPos(N - 1, K), B = RingPos(N - 1, (K + 1) % Ring);
			S.Triangle(A, B, Back + Dir * 2.0, Deep, -Dir);
		}
	}
	S.Commit(Mesh, 0, false);

	// Ember glow by the portal so the cave reads from the mouth.
	const terrain::V3& P = Path[FMath::Max(N - 3, 0)];
	AddLight(FVector(P.X, P.Y, P.Z + 8.0), FLinearColor(1.f, 0.3f, 0.06f), 120.f, 60.f);
}

void ASnowmanUnderworld::BuildCavern(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	const double X0 = Cave.CenterX - CaveLayout::HalfSize, Y0 = Cave.CenterY - CaveLayout::HalfSize;
	int32 Section = 1;

	// Floor (10 m cells) and roof (20 m cells), in square chunks of 120 cells.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		const bool bCeil = Pass == 1;
		const double Cell = bCeil ? 20.0 : 10.0;
		const int32 Cells = static_cast<int32>(2.0 * CaveLayout::HalfSize / Cell);
		constexpr int32 Chunk = 120;
		auto H = [&](int32 X, int32 Y)
		{
			const double WX = X0 + X * Cell, WY = Y0 + Y * Cell;
			return bCeil ? Cave.CavernCeiling(WX, WY) : Cave.CavernFloor(WX, WY);
		};
		for (int32 CY = 0; CY < Cells; CY += Chunk)
		{
			for (int32 CX = 0; CX < Cells; CX += Chunk)
			{
				const int32 NX = FMath::Min(Chunk, Cells - CX) + 1, NY = FMath::Min(Chunk, Cells - CY) + 1;
				// Heights with a one-cell border for normals.
				TArray<double> Hs;
				Hs.SetNumUninitialized((NX + 2) * (NY + 2));
				for (int32 Y = -1; Y <= NY; ++Y)
				{
					for (int32 X = -1; X <= NX; ++X)
					{
						Hs[(Y + 1) * (NX + 2) + (X + 1)] = H(CX + X, CY + Y);
					}
				}
				auto Hv = [&](int32 X, int32 Y) { return Hs[(Y + 1) * (NX + 2) + (X + 1)]; };
				TArray<FVector> Verts, Normals;
				TArray<FColor> Colors;
				TArray<int32> Tris;
				Verts.Reserve(NX * NY);
				for (int32 Y = 0; Y < NY; ++Y)
				{
					for (int32 X = 0; X < NX; ++X)
					{
						const double WX = X0 + (CX + X) * Cell, WY = Y0 + (CY + Y) * Cell;
						const double Z = Hv(X, Y);
						const double DX = (Hv(X + 1, Y) - Hv(X - 1, Y)) / (2.0 * Cell);
						const double DY = (Hv(X, Y + 1) - Hv(X, Y - 1)) / (2.0 * Cell);
						FVector Nrm = FVector(-DX, -DY, 1.0).GetSafeNormal();
						Verts.Add(FVector(WX, WY, Z) * UU);
						Normals.Add(bCeil ? -Nrm : Nrm);
						FColor C;
						if (bCeil)
						{
							// Soot-black basalt with smouldering ember veins.
							C = Col(0.10f, 0.07f, 0.06f);
							if (Gen.Fbm(WX / 9.0 + 900.0, WY / 9.0, 2) > 0.45)
							{
								C = Col(1.0f, 0.25f, 0.04f, 0.5f);
							}
						}
						else
						{
							// Obsidian and ash, split by glowing cracks, hot crust by the lava.
							C = Col(0.14f, 0.09f, 0.075f);
							const double Ash = Gen.Fbm(WX / 70.0 + 400.0, WY / 70.0 - 200.0, 3);
							if (Ash > 0.1)
							{
								C = Mix(C, Col(0.30f, 0.25f, 0.22f), static_cast<float>((Ash - 0.1) * 4.0));
							}
							const double Crack = FMath::Abs(Gen.Fbm(WX / 55.0 - 610.0, WY / 55.0 + 130.0, 3));
							if (Crack < 0.03)
							{
								C = Col(1.0f, 0.33f, 0.05f, static_cast<float>(1.0 - Crack / 0.03) * 0.8f);
							}
							if (Cave.OnCauseway(WX, WY, -4.0))
							{
								C = Col(0.22f, 0.19f, 0.17f); // worn dark flagstones
							}
							const double AboveLava = Z - CaveLayout::LavaLevel;
							if (AboveLava < 8.0)
							{
								// Rock by the lava is lit orange and its crust glows.
								C = Mix(Col(1.0f, 0.3f, 0.04f, 0.9f), Mix(C, Col(0.6f, 0.22f, 0.08f, 0.15f), 0.6f), static_cast<float>(FMath::Max(AboveLava, 0.0) / 8.0));
							}
						}
						Colors.Add(C);
					}
				}
				const FVector Want = bCeil ? FVector::DownVector : FVector::UpVector;
				for (int32 Y = 0; Y + 1 < NY; ++Y)
				{
					for (int32 X = 0; X + 1 < NX; ++X)
					{
						const int32 V0 = Y * NX + X, V1 = V0 + 1, V2 = V0 + NX, V3 = V2 + 1;
						for (const FIntVector& T : { FIntVector(V0, V2, V1), FIntVector(V1, V2, V3) })
						{
							const FVector Math = FVector::CrossProduct(Verts[T.Y] - Verts[T.X], Verts[T.Z] - Verts[T.X]);
							if (FVector::DotProduct(Math, Want) > 0.0)
							{
								Tris.Append({ T.X, T.Z, T.Y });
							}
							else
							{
								Tris.Append({ T.X, T.Y, T.Z });
							}
						}
					}
				}
				// No collision yet: each section created with collision re-cooks all
				// sections so far. Collision is cooked once below.
				Mesh->CreateMeshSection(Section++, Verts, Tris, Normals, TArray<FVector2D>(), Colors, TArray<FProcMeshTangent>(), false);
			}
		}
	}

	CavernSections = Section;

	// The lava sea: one flat surface that shows wherever the floor dips below it.
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.6f, 0.5f, 0.05f));
		Lake->SetMaterial(0, MID);
	}
	Lake->SetWorldLocation(FVector(Cave.CenterX, Cave.CenterY, CaveLayout::LavaLevel) * UU);
	Lake->SetWorldScale3D(FVector(CaveLayout::HalfSize * 2.0, CaveLayout::HalfSize * 2.0, 1.0)); // plane is 1 m
}

void ASnowmanUnderworld::CookCollision()
{
	// Collision for the cave and the whole cavern, cooked once: flag every
	// section, then re-send the last one with collision on.
	const double CollisionStart = FPlatformTime::Seconds();
	for (int32 I = 0; I < CavernSections - 1; ++I)
	{
		if (FProcMeshSection* Sec = Mesh->GetProcMeshSection(I))
		{
			Sec->bEnableCollision = true;
		}
	}
	if (FProcMeshSection* Last = Mesh->GetProcMeshSection(CavernSections - 1))
	{
		TArray<FVector> V, Nr;
		TArray<FColor> Cl;
		TArray<int32> Tr;
		for (const FProcMeshVertex& PV : Last->ProcVertexBuffer)
		{
			V.Add(PV.Position);
			Nr.Add(PV.Normal);
			Cl.Add(PV.Color);
		}
		for (uint32 Idx : Last->ProcIndexBuffer)
		{
			Tr.Add(static_cast<int32>(Idx));
		}
		Mesh->CreateMeshSection(CavernSections - 1, V, Tr, Nr, TArray<FVector2D>(), Cl, TArray<FProcMeshTangent>(), true);
	}
	if (UMaterialInterface* M = snowman_underworld::CaveMaterial())
	{
		for (int32 I = 0; I < CavernSections; ++I)
		{
			Mesh->SetMaterial(I, M);
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d cavern sections, collision %.1f s"), CavernSections - 1, FPlatformTime::Seconds() - CollisionStart);

}

void ASnowmanUnderworld::BuildLavafalls(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	// Molten curtains pouring from the roof. The biggest hang on the far east
	// wall right behind the castle, so it stands black against them.
	procmesh::FSection Falls;
	FRandomStream Rng(7331);
	auto Fall = [&](double X, double Y, double Width, const FVector2D& Facing)
	{
		const double Top = Cave.CavernCeiling(X, Y) - 1.0;
		const double Bottom = FMath::Min(Cave.CavernFloor(X, Y), CaveLayout::LavaLevel + 2.0) - 2.0;
		if (Top - Bottom < 40.0)
		{
			return false;
		}
		const FVector Out(Facing.X, Facing.Y, 0.0);
		const FVector Along(-Facing.Y, Facing.X, 0.0);
		const FVector C(X, Y, 0.0);
		// Slightly wider at the bottom as it spreads.
		Falls.Quad(C - Along * Width * 0.5 + FVector(0, 0, Top), C + Along * Width * 0.5 + FVector(0, 0, Top),
			C + Along * Width * 0.7 + Out * 10.0 + FVector(0, 0, Bottom), C - Along * Width * 0.7 + Out * 10.0 + FVector(0, 0, Bottom), FColor::White, Out);
		AddLight(FVector(X, Y, Bottom + 25.0) + Out * 30.0, FLinearColor(1.f, 0.32f, 0.05f), 1500.f, 350.f);
		return true;
	};
	int32 Count = 0;
	for (int32 I = 0; I < 9; ++I)
	{
		const double Y = Cave.CastleY() + (I - 4) * 160.0 + Rng.FRandRange(-40.f, 40.f);
		for (double X = Cave.CenterX + CaveLayout::HalfSize - 120.0; X > Cave.CastleX() + 500.0; X -= 40.0)
		{
			if (Fall(X, Y, Rng.FRandRange(30.f, 70.f), FVector2D(-1.0, 0.0)))
			{
				++Count;
				break;
			}
		}
	}
	// More around the other walls, facing the middle.
	for (int32 I = 0; I < 14; ++I)
	{
		const double A = 2.0 * PI * (I + Rng.FRand() * 0.5) / 14.0;
		const FVector2D Dir(FMath::Cos(A), FMath::Sin(A));
		if (Dir.X > 0.6)
		{
			continue; // the east wall already has its own
		}
		for (double D = CaveLayout::HalfSize * 1.3; D > 900.0; D -= 40.0)
		{
			const double X = Cave.CenterX + Dir.X * D, Y = Cave.CenterY + Dir.Y * D;
			if (Cave.InCavern(X, Y) && Fall(X, Y, Rng.FRandRange(20.f, 45.f), -Dir))
			{
				++Count;
				break;
			}
		}
	}
	const int32 FallSection = Mesh->GetNumSections();
	Falls.Commit(Mesh, FallSection, false);
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.4f, 0.75f, 0.07f));
		Mesh->SetMaterial(FallSection, MID);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d lavafalls"), Count);
}

void ASnowmanUnderworld::PlaceRocksAndSpikes(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	using snowman_underworld::GlowSolidMaterial;
	if (UMaterialInterface* Glow = GlowSolidMaterial())
	{
		UMaterialInstanceDynamic* Orange = UMaterialInstanceDynamic::Create(Glow, this);
		Orange->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.f, 0.75f, 0.07f)); // hellfire orange
		SpikesOrange->SetMaterial(0, Orange);
		UMaterialInstanceDynamic* Red = UMaterialInstanceDynamic::Create(Glow, this);
		Red->SetVectorParameterValue(TEXT("Color"), FLinearColor(2.2f, 0.1f, 0.04f)); // blood red
		SpikesRed->SetMaterial(0, Red);
	}
	if (UMaterialInterface* RockM = snowman_underworld::RockMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RockM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.09f, 0.055f, 0.045f));
		Spires->SetMaterial(0, MID);
	}

	// Keep-clear test: the causeway, arrival platform and castle grounds.
	auto Clear = [&Cave](double X, double Y, double Margin)
	{
		const double AD = FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.ArrivalX(), Cave.ArrivalY()));
		const double CD = FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.CastleX(), Cave.CastleY()));
		return !Cave.OnCauseway(X, Y, Margin) && AD > 120.0 + Margin && CD > CaveLayout::MoatOuter + 60.0 + Margin;
	};

	FRandomStream Rng(4242);
	const double Span = CaveLayout::HalfSize - 120.0;
	// Huge black rock spires rising from the floor, for scale.
	TArray<FTransform> SpireT;
	for (int32 I = 0; I < 900 && SpireT.Num() < 380; ++I)
	{
		const double X = Cave.CenterX + Rng.FRandRange(-Span, Span), Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		if (!Clear(X, Y, 40.0))
		{
			continue;
		}
		const double Z = Cave.CavernFloor(X, Y);
		const double Room = Cave.CavernCeiling(X, Y) - Z;
		if (Room < 80.0)
		{
			continue;
		}
		const double Hgt = FMath::Min<double>(Rng.FRandRange(25.f, 150.f), Room * 0.6);
		const double W = Hgt * Rng.FRandRange(0.18f, 0.32f);
		// Engine cone: 1 m wide and tall with its pivot in the middle.
		SpireT.Add(FTransform(FRotator(Rng.FRandRange(-4.f, 4.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-4.f, 4.f)),
			FVector(X, Y, Z + Hgt * 0.5 - 3.0) * UU, FVector(W, W * Rng.FRandRange(0.7f, 1.f), Hgt)));
	}
	Spires->AddInstances(SpireT, false, true);

	// Clusters of glowing hellfire spikes.
	TArray<FTransform> Orange, Red;
	for (int32 I = 0; I < 420; ++I)
	{
		const double X = Cave.CenterX + Rng.FRandRange(-Span, Span), Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		const double Z = Cave.CavernFloor(X, Y);
		if (!Clear(X, Y, 8.0) || Z < CaveLayout::LavaLevel + 1.0 || Cave.CavernCeiling(X, Y) - Z < 30.0)
		{
			continue;
		}
		const bool bRed = Gen.Fbm(X / 400.0, Y / 400.0, 2) > 0.05;
		const int32 Count = Rng.RandRange(3, 7);
		const float Size = Rng.FRandRange(1.5f, 5.f); // meters
		for (int32 K = 0; K < Count; ++K)
		{
			const FVector At = FVector(X + Rng.FRandRange(-4.f, 4.f), Y + Rng.FRandRange(-4.f, 4.f), Z - 0.5) * UU;
			const FRotator Tilt(Rng.FRandRange(-30.f, 30.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-30.f, 30.f));
			const float S = Size * Rng.FRandRange(0.4f, 1.f);
			(bRed ? Red : Orange).Add(FTransform(Tilt, At, FVector(S * 0.3f, S * 0.3f, S * 2.2f)));
		}
		if (I % 12 == 0)
		{
			AddLight(FVector(X, Y, Z + 6.0), bRed ? FLinearColor(1.f, 0.12f, 0.04f) : FLinearColor(1.f, 0.45f, 0.1f), 120.f, 90.f);
		}
	}
	SpikesOrange->AddInstances(Orange, false, true);
	SpikesRed->AddInstances(Red, false, true);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d rock spires, %d hellfire spikes"), SpireT.Num(), Orange.Num() + Red.Num());
}

void ASnowmanUnderworld::PlaceGeysers(const terrain::CaveLayout& Cave)
{
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* Blob = UMaterialInstanceDynamic::Create(LM, this);
		Blob->SetVectorParameterValue(TEXT("Color"), FLinearColor(4.5f, 1.1f, 0.1f));
		GeyserBlobs->SetMaterial(0, Blob);
		UMaterialInstanceDynamic* Vent = UMaterialInstanceDynamic::Create(LM, this);
		Vent->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.f, 0.6f, 0.06f));
		GeyserVents->SetMaterial(0, Vent);
	}
	// Some geysers right beside the causeway for the walk to the castle, the
	// rest scattered across the cavern (many out in the lava lakes).
	FRandomStream Rng(9119);
	TArray<FTransform> Vents;
	const double Span = CaveLayout::HalfSize - 250.0;
	for (int32 Try = 0; Try < 2000 && Geysers.Num() < 44; ++Try)
	{
		double X, Y;
		if (Geysers.Num() < 14)
		{
			X = Rng.FRandRange(Cave.ArrivalX() + 150.0, Cave.CastleX() - 420.0);
			const double Off = Rng.FRandRange(55.f, 220.f) * (Rng.FRand() < 0.5f ? -1.0 : 1.0);
			Y = Cave.ArrivalY() + Cave.CausewayBend(X) + Off;
		}
		else
		{
			X = Cave.CenterX + Rng.FRandRange(-Span, Span);
			Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		}
		if (Cave.OnCauseway(X, Y, 25.0) || FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.CastleX(), Cave.CastleY())) < CaveLayout::MoatOuter + 40.0
			|| FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.ArrivalX(), Cave.ArrivalY())) < 140.0)
		{
			continue;
		}
		bool bFar = true;
		for (const FGeyser& G : Geysers)
		{
			bFar &= FVector2D::Distance(FVector2D(X, Y), FVector2D(G.Base.X / UU, G.Base.Y / UU)) > 90.0;
		}
		if (!bFar)
		{
			continue;
		}
		const double Z = FMath::Max(Cave.CavernFloor(X, Y), CaveLayout::LavaLevel);
		if (Cave.CavernCeiling(X, Y) - Z < 150.0)
		{
			continue;
		}
		FGeyser G;
		G.Base = FVector(X, Y, Z) * UU;
		G.Period = Rng.FRandRange(13.f, 24.f);
		G.Offset = Rng.FRandRange(0.f, 24.f);
		G.Power = Rng.FRandRange(32.f, 52.f);
		G.Light = AddLight(FVector(X, Y, Z + 12.0), FLinearColor(1.f, 0.38f, 0.06f), 300.f, 160.f);
		Geysers.Add(G);
		// Glowing vent: a flat molten disc on the ground (engine cylinder is 1 m).
		Vents.Add(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 0.2) * UU, FVector(9.0, 9.0, 0.5)));
	}
	GeyserVents->AddInstances(Vents, false, true);
	BlobTransforms.Init(FTransform(FQuat::Identity, FVector(0.0, 0.0, CaveLayout::FloorBase * UU), FVector::ZeroVector), Geysers.Num() * BlobsPerGeyser);
	GeyserBlobs->AddInstances(BlobTransforms, false, true);
}

void ASnowmanUnderworld::PlaceBraziers(const terrain::CaveLayout& Cave)
{
	if (UMaterialInterface* RockM = snowman_underworld::RockMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RockM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.1f, 0.07f, 0.06f));
		Pillars->SetMaterial(0, MID);
	}
	if (UMaterialInterface* GM = snowman_underworld::GlowSolidMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(GM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(4.f, 1.1f, 0.12f));
		BrazierFlames->SetMaterial(0, MID);
	}
	// Fire braziers line both edges of the causeway, all the way to the gate.
	TArray<FTransform> PillarT;
	int32 Index = 0;
	for (double X = Cave.ArrivalX() + 90.0; X < Cave.CastleX() - CaveLayout::MoatInner; X += 60.0, ++Index)
	{
		if (Cave.NearBreak(X, 10.0))
		{
			continue; // the ruined bridges have no braziers
		}
		for (int32 E = -1; E <= 1; E += 2)
		{
			const double Y = Cave.ArrivalY() + Cave.CausewayBend(X) + E * (Cave.CausewayHalfW(X) - 4.0);
			const double Z = Cave.CavernFloor(X, Y);
			// Engine cube: 1 m, centered.
			PillarT.Add(FTransform(FRotator(0.f, 45.f, 0.f), FVector(X, Y, Z + 3.0) * UU, FVector(2.2, 2.2, 6.0)));
			PillarT.Add(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 6.3) * UU, FVector(3.4, 3.4, 0.6)));
			FlameBase.Add(FTransform(FRotator::ZeroRotator, FVector(X, Y, Z + 8.6) * UU, FVector(2.4, 2.4, 4.4)));
			if ((Index + (E > 0 ? 1 : 0)) % 2 == 0)
			{
				FlameLights.Add(AddLight(FVector(X, Y, Z + 10.0), FLinearColor(1.f, 0.45f, 0.12f), 220.f, 75.f));
			}
		}
	}
	Pillars->AddInstances(PillarT, false, true);
	BrazierFlames->AddInstances(FlameBase, false, true);
}

void ASnowmanUnderworld::PlacePortals(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	const FVector Dir(Cave.DirX(), Cave.DirY(), 0.0);
	const float InYaw = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
	const terrain::V3 Back = Cave.Path().back();
	const terrain::V3 Mouth = Cave.Entrance();

	// Underworld side: you arrive facing east, straight at the castle.
	const double AX = Cave.ArrivalX() + 25.0, AY = Cave.ArrivalY();
	const FVector Arrival = FVector(AX, AY, Cave.CavernFloor(AX, AY) + 1.5) * UU;
	// Surface side: you come back out in front of the cave mouth, facing away from it.
	const double SX = Mouth.X - Dir.X * 30.0, SY = Mouth.Y - Dir.Y * 30.0;
	const FVector Surface = FVector(SX, SY, Gen.Height(SX, SY) + 2.0) * UU;

	// The cave portal stands near the back wall, facing the mouth.
	const FVector CaveSpot = FVector(Back.X - Dir.X * 16.0, Back.Y - Dir.Y * 16.0, Back.Z) * UU;
	if (ASnowmanPortal* Down = GetWorld()->SpawnActor<ASnowmanPortal>(CaveSpot, FRotator(0.f, InYaw + 180.f, 0.f)))
	{
		Down->Setup(FLinearColor(3.f, 0.5f, 0.06f), Arrival, 0.f, 4.5f);
	}
	// The way back: behind the arrival point, glowing cold blue.
	const double RX = Cave.ReturnX(), RY = Cave.ArrivalY();
	if (ASnowmanPortal* Up = GetWorld()->SpawnActor<ASnowmanPortal>(FVector(RX, RY, Cave.CavernFloor(RX, RY)) * UU, FRotator(0.f, 0.f, 0.f)))
	{
		Up->Setup(FLinearColor(0.4f, 1.2f, 3.f), Surface, InYaw + 180.f, 7.f);
	}
	AddLight(FVector(AX, AY, Cave.CavernFloor(AX, AY) + 15.0), FLinearColor(1.f, 0.5f, 0.2f), 400.f, 120.f);
}

void ASnowmanUnderworld::SpawnDemons(const terrain::CaveLayout& Cave)
{
	// Demons and ghouls: some on the causeway itself (you fight your way to the
	// castle), more roaming the rock, two guarding the gate and the Hell Lord
	// before the keep door.
	struct FSpot { FVector2D P; FName Tag; };
	TArray<FSpot> Spots;
	FRandomStream Rng(666);
	const double Run = Cave.CastleX() - CaveLayout::MoatOuter - 60.0 - (Cave.ArrivalX() + 260.0);
	for (int32 I = 0; I < 8; ++I)
	{
		double X = Cave.ArrivalX() + 260.0 + Run * I / 7.0;
		if (Cave.NearBreak(X, 30.0))
		{
			X += CaveLayout::BreakHalf + 45.0;
		}
		Spots.Add({ FVector2D(X, Cave.ArrivalY() + Cave.CausewayBend(X) + (I % 2 ? 12.0 : -12.0)), NAME_None });
	}
	const double Span = CaveLayout::HalfSize - 300.0;
	for (int32 Try = 0; Try < 3000 && Spots.Num() < 60; ++Try)
	{
		const FVector2D P(Cave.CenterX + Rng.FRandRange(-Span, Span), Cave.CenterY + Rng.FRandRange(-Span, Span));
		bool bFar = !Cave.OnCauseway(P.X, P.Y, 40.0)
			&& FVector2D::Distance(P, FVector2D(Cave.CastleX(), Cave.CastleY())) > CaveLayout::MoatOuter + 80.0
			&& FVector2D::Distance(P, FVector2D(Cave.ArrivalX(), Cave.ArrivalY())) > 200.0;
		for (const FSpot& Q : Spots)
		{
			bFar &= FVector2D::Distance(P, Q.P) > 170.0;
		}
		const double Z = Cave.CavernFloor(P.X, P.Y);
		if (bFar && Z > CaveLayout::LavaLevel + 4.0 && Cave.CavernCeiling(P.X, P.Y) - Z > 40.0)
		{
			Spots.Add({ P, NAME_None });
		}
	}
	if (Castle)
	{
		const FVector G = Castle->GateSpot();
		Spots.Add({ FVector2D(G.X, G.Y - 16.0), TEXT("CastleGate") });
		Spots.Add({ FVector2D(G.X - 40.0, G.Y + 16.0), TEXT("CastleGate") });
		const FVector K = Castle->KeepDoorSpot();
		Spots.Add({ FVector2D(K.X, K.Y), TEXT("HellLord") });
	}
	int32 Spawned = 0;
	for (const FSpot& S : Spots)
	{
		const FVector At(S.P.X * UU, S.P.Y * UU, (Cave.CavernFloor(S.P.X, S.P.Y) + 1.0) * UU);
		// Causeway and castle fights face back toward the arrival point.
		const bool bWest = S.Tag != NAME_None || Cave.OnCauseway(S.P.X, S.P.Y, 5.0);
		const FTransform T(FRotator(0.f, bWest ? 180.f : Rng.FRandRange(0.f, 360.f), 0.f), At);
		if (AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			E->Theme = AEncounterActor::ETheme::Demon;
			if (S.Tag != NAME_None)
			{
				E->Tags.Add(S.Tag);
			}
			E->FinishSpawning(T);
			++Spawned;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d demon encounters"), Spawned);
}

void ASnowmanUnderworld::FindLavaEdges(const terrain::CaveLayout& Cave)
{
	// Lava cells (20 m grid) that touch dry rock, thinned to one per 40 m.
	constexpr double Cell = 20.0;
	const int32 N = static_cast<int32>(2.0 * CaveLayout::HalfSize / Cell);
	const double X0 = Cave.CenterX - CaveLayout::HalfSize, Y0 = Cave.CenterY - CaveLayout::HalfSize;
	TArray<double> Hs;
	Hs.SetNumUninitialized(N * N);
	for (int32 Y = 0; Y < N; ++Y)
	{
		for (int32 X = 0; X < N; ++X)
		{
			Hs[Y * N + X] = Cave.CavernFloor(X0 + X * Cell, Y0 + Y * Cell);
		}
	}
	TSet<int64> Taken;
	for (int32 Y = 1; Y + 1 < N; ++Y)
	{
		for (int32 X = 1; X + 1 < N; ++X)
		{
			if (Hs[Y * N + X] >= CaveLayout::LavaLevel)
			{
				continue;
			}
			int32 DryX = -1, DryY = -1;
			for (const FIntPoint& D : { FIntPoint(1, 0), FIntPoint(-1, 0), FIntPoint(0, 1), FIntPoint(0, -1) })
			{
				if (Hs[(Y + D.Y) * N + X + D.X] > CaveLayout::LavaLevel + 1.0)
				{
					DryX = X + D.X;
					DryY = Y + D.Y;
				}
			}
			if (DryX < 0)
			{
				continue;
			}
			const int64 Key = (int64(X / 2) << 32) | int64(Y / 2);
			if (Taken.Contains(Key))
			{
				continue;
			}
			Taken.Add(Key);
			LavaEdges.Add(FVector(X0 + X * Cell, Y0 + Y * Cell, CaveLayout::LavaLevel + 5.0) * UU);
			ShorePoints.Add(FVector(X0 + DryX * Cell, Y0 + DryY * Cell, Hs[DryY * N + DryX]));
		}
	}
	// The causeway edges glow too (it crosses lava all the way).
	for (double X = Cave.ArrivalX() + 60.0; X < Cave.CastleX() - CaveLayout::MoatInner; X += 45.0)
	{
		for (int32 E = -1; E <= 1; E += 2)
		{
			const double Y = Cave.ArrivalY() + Cave.CausewayBend(X) + E * (Cave.CausewayHalfW(X) + 10.0);
			if (Cave.CavernFloor(X, Y) < CaveLayout::LavaLevel)
			{
				LavaEdges.Add(FVector(X, Y, CaveLayout::LavaLevel + 5.0) * UU);
			}
		}
	}
	// The pool of lights that follows the camera.
	for (int32 I = 0; I < 72; ++I)
	{
		UPointLightComponent* L = AddLight(FVector(Cave.CenterX, Cave.CenterY, CaveLayout::FloorBase), FLinearColor(1.f, 0.38f, 0.07f), 2000.f, 45.f);
		L->SetVisibility(false);
		LavaPool.Add(L);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d lava edge points"), LavaEdges.Num());
}

void ASnowmanUnderworld::UpdateLavaLights(const FVector& Cam)
{
	// Move the pool to the lava edges nearest the camera.
	TArray<TPair<double, int32>> Near;
	Near.Reserve(LavaEdges.Num());
	const double MaxD2 = FMath::Square(900.0 * UU);
	for (int32 I = 0; I < LavaEdges.Num(); ++I)
	{
		const double D2 = FVector::DistSquared2D(LavaEdges[I], Cam);
		if (D2 < MaxD2)
		{
			Near.Add({ D2, I });
		}
	}
	Near.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	for (int32 I = 0; I < LavaPool.Num(); ++I)
	{
		UPointLightComponent* L = LavaPool[I];
		if (!L)
		{
			continue;
		}
		if (I < Near.Num())
		{
			L->SetWorldLocation(LavaEdges[Near[I].Value]);
			L->SetVisibility(true);
		}
		else
		{
			L->SetVisibility(false);
		}
	}
}

void ASnowmanUnderworld::PlaceLavaCreatures(const terrain::CaveLayout& Cave)
{
	if (UMaterialInterface* RockM = snowman_underworld::RockMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RockM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.07f, 0.03f, 0.02f)); // cooled crust
		CreatureBody->SetMaterial(0, MID);
	}
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(5.f, 1.4f, 0.12f));
		CreatureGlow->SetMaterial(0, MID);
	}
	FRandomStream Rng(8086);
	auto Deep = [&Cave](double X, double Y) { return Cave.CavernFloor(X, Y) < CaveLayout::LavaLevel - 2.0; };
	// Lava serpents: they leap out of lava pools and rivers in long arcs.
	const double Span = CaveLayout::HalfSize - 200.0;
	for (int32 Try = 0; Try < 6000 && Creatures.Num() < 18; ++Try)
	{
		double X, Y;
		if (Creatures.Num() < 4)
		{
			// A few right beside the causeway so you see them on the walk in.
			X = Rng.FRandRange(Cave.ArrivalX() + 200.0, Cave.CastleX() - CaveLayout::CastleR);
			Y = Cave.ArrivalY() + Cave.CausewayBend(X) + Rng.FRandRange(45.f, 160.f) * (Rng.FRand() < 0.5f ? -1.0 : 1.0);
		}
		else
		{
			X = Cave.CenterX + Rng.FRandRange(-Span, Span);
			Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		}
		const float Ang = Rng.FRandRange(0.f, 6.2831853f);
		const FVector Dir(FMath::Cos(Ang), FMath::Sin(Ang), 0.0);
		const float Length = Rng.FRandRange(35.f, 70.f);
		if (!Deep(X, Y) || !Deep(X + Dir.X * Length * 0.5, Y + Dir.Y * Length * 0.5) || !Deep(X - Dir.X * Length * 0.5, Y - Dir.Y * Length * 0.5)
			|| Cave.OnCauseway(X, Y, 15.0))
		{
			continue;
		}
		FCreature C;
		C.Center = FVector(X, Y, CaveLayout::LavaLevel) * UU;
		C.Dir = Dir;
		C.Length = Length;
		C.Arc = Length * Rng.FRandRange(0.25f, 0.45f);
		C.Period = Rng.FRandRange(9.f, 18.f);
		C.Offset = Rng.FRandRange(0.f, 18.f);
		C.Size = Length * Rng.FRandRange(0.06f, 0.09f);
		C.Segs = 20;
		Creatures.Add(C);
	}
	// The leviathan: a colossal serpent forever circling the castle moat,
	// its back humps breaking the lava.
	{
		FCreature C;
		C.bLeviathan = true;
		C.Center = FVector(Cave.CastleX(), Cave.CastleY(), CaveLayout::LavaLevel) * UU;
		C.Radius = (CaveLayout::MoatInner + CaveLayout::MoatOuter) * 0.5;
		C.Size = 9.f;
		C.Segs = 70;
		C.Period = static_cast<float>(2.0 * PI * C.Radius / 9.0); // swims at 9 m/s
		Creatures.Add(C);
	}
	for (FCreature& C : Creatures)
	{
		C.FirstBody = BodyTransforms.Num();
		C.FirstGlow = GlowTransforms.Num();
		BodyTransforms.AddDefaulted(C.Segs);
		GlowTransforms.AddDefaulted(2 + C.Segs / 2); // two eyes + spine embers
		C.Light = AddLight(FVector(C.Center / UU), FLinearColor(1.f, 0.4f, 0.08f), C.bLeviathan ? 2500.f : 900.f, C.bLeviathan ? 160.f : 90.f);
	}
	for (FTransform& T : BodyTransforms) { T.SetScale3D(FVector::ZeroVector); }
	for (FTransform& T : GlowTransforms) { T.SetScale3D(FVector::ZeroVector); }
	CreatureBody->AddInstances(BodyTransforms, false, true);
	CreatureGlow->AddInstances(GlowTransforms, false, true);

	// Magma wyrm fights on lava shores (hard).
	int32 Wyrms = 0;
	for (int32 Try = 0; Try < 800 && Wyrms < 12 && ShorePoints.Num() > 0; ++Try)
	{
		const FVector P = ShorePoints[Rng.RandRange(0, ShorePoints.Num() - 1)];
		if (Cave.OnCauseway(P.X, P.Y, 40.0) || FVector2D::Distance(FVector2D(P), FVector2D(Cave.ArrivalX(), Cave.ArrivalY())) < 250.0
			|| FVector2D::Distance(FVector2D(P), FVector2D(Cave.CastleX(), Cave.CastleY())) < CaveLayout::MoatOuter + 60.0
			|| Cave.CavernCeiling(P.X, P.Y) - P.Z < 40.0)
		{
			continue;
		}
		// The wyrm itself lies coiled on the rock between the fight and the lava.
		const FVector Coil = FVector(P.X, P.Y, P.Z) + Rng.GetUnitVector().GetSafeNormal2D() * 14.0;
		const float CoilR = Rng.FRandRange(4.f, 6.f);
		const float Thick = Rng.FRandRange(1.6f, 2.2f);
		const float Spin = Rng.FRandRange(0.f, 6.2831853f);
		constexpr int32 Segs = 30;
		for (int32 K = 0; K < Segs; ++K)
		{
			const float U = float(K) / (Segs - 1);              // 0 tail .. 1 head
			const float A = Spin + U * 6.2831853f * 1.6f;
			const float R = FMath::Lerp(CoilR, CoilR * 0.25f, U);
			const float Rise = U > 0.82f ? (U - 0.82f) / 0.18f : 0.f; // head rears up
			FVector At = Coil + FVector(FMath::Cos(A) * R, FMath::Sin(A) * R, 0.0);
			At.Z = Cave.CavernFloor(At.X, At.Y) + Thick * 0.7 + Rise * 7.0;
			const float Sz = Thick * FMath::Lerp(0.45f, 1.1f, FMath::Min(U * 1.6f, 1.f)) * (K == Segs - 1 ? 1.25f : 1.f);
			const FVector Tangent(-FMath::Sin(A), FMath::Cos(A), Rise > 0.f ? 0.8f : 0.f);
			CoilBase.Add(FTransform(Tangent.Rotation(), At * UU, FVector(Sz * 1.5f, Sz, Sz * 0.85f)));
		}
		CoilHeads.Add(CoilBase.Num() - 1);
		const FTransform T(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), FVector(P.X, P.Y, P.Z + 1.0) * UU);
		if (AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), T, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn))
		{
			E->Theme = AEncounterActor::ETheme::Demon;
			E->Tags.Add(TEXT("LavaWyrm"));
			E->FinishSpawning(T);
			++Wyrms;
		}
	}
	if (UMaterialInterface* RockM = snowman_underworld::RockMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(RockM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.09f, 0.035f, 0.02f));
		CoilBody->SetMaterial(0, MID);
	}
	CoilGlow->SetMaterial(0, CreatureGlow->GetMaterial(0));
	CoilBody->AddInstances(CoilBase, false, true);
	// Eyes and molten seams along each coiled body.
	TArray<FTransform> Embers;
	for (int32 I = 0; I < CoilBase.Num(); ++I)
	{
		const FTransform& B = CoilBase[I];
		const FVector S3 = B.GetScale3D();
		if (CoilHeads.Contains(I))
		{
			const FVector F = B.GetRotation().GetForwardVector(), R = B.GetRotation().GetRightVector();
			for (int32 E = -1; E <= 1; E += 2)
			{
				Embers.Add(FTransform(FRotator::ZeroRotator, B.GetLocation() + (F * 0.55f + R * (0.32f * E) + FVector::UpVector * 0.3f) * S3.Y * UU, FVector(S3.Y * 0.2f)));
			}
		}
		else if (I % 2 == 0)
		{
			Embers.Add(FTransform(FRotator::ZeroRotator, B.GetLocation() + FVector::UpVector * S3.Z * 0.42f * UU, FVector(S3.Y * 0.25f, S3.Y * 0.25f, S3.Y * 0.4f)));
		}
	}
	CoilGlow->AddInstances(Embers, false, true);
	for (int32 H : CoilHeads)
	{
		AddLight(CoilBase[H].GetLocation() / UU + FVector(0, 0, 4.0), FLinearColor(1.f, 0.35f, 0.07f), 600.f, 50.f);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Underworld: %d lava serpents, 1 leviathan, %d magma wyrm fights (coiled on the rock)"), Creatures.Num() - 1, Wyrms);
}

void ASnowmanUnderworld::UpdateLavaCreatures()
{
	const FVector Up = FVector::UpVector;
	for (int32 CI = 0; CI < Creatures.Num(); ++CI)
	{
		const FCreature& C = Creatures[CI];
		// Each segment: position, heading, thickness, and whether it shows.
		auto Hide = [&](int32 Seg) { BodyTransforms[C.FirstBody + Seg].SetScale3D(FVector::ZeroVector); };
		FVector HeadPos = FVector::ZeroVector, HeadFwd = FVector::ForwardVector;
		float HeadSize = 0.f;
		bool bHeadOut = false;
		TArray<FVector, TInlineAllocator<80>> Pos;
		Pos.SetNum(C.Segs);
		TArray<bool, TInlineAllocator<80>> Shown;
		Shown.Init(false, C.Segs);
		if (C.bLeviathan)
		{
			const float Phase = static_cast<float>(2.0 * PI * (Clock / C.Period));
			for (int32 S = 0; S < C.Segs; ++S)
			{
				const float A = Phase - S * 0.022f;
				const float Wave = FMath::Sin(Clock * 1.3f - S * 0.32f);
				const FVector P = C.Center + FVector(FMath::Cos(A) * C.Radius, FMath::Sin(A) * C.Radius, Wave * 4.5f - 2.f) * UU;
				Pos[S] = P;
				Shown[S] = P.Z > C.Center.Z - C.Size * 0.6f * UU;
			}
		}
		else
		{
			const float T = FMath::Fmod(Clock + C.Offset, C.Period);
			constexpr float LeapSeconds = 5.f;
			const float Head = T / LeapSeconds * 1.6f; // head runs ahead, tail follows
			for (int32 S = 0; S < C.Segs; ++S)
			{
				const float U = Head - S * (0.6f / C.Segs);
				if (U < 0.f || U > 1.f || T > LeapSeconds * 1.2f)
				{
					Pos[S] = C.Center;
					continue;
				}
				Pos[S] = C.Center + (C.Dir * (U - 0.5f) * C.Length + Up * (FMath::Sin(static_cast<float>(PI) * U) * C.Arc - 1.f)) * UU;
				Shown[S] = true;
			}
		}
		for (int32 S = 0; S < C.Segs; ++S)
		{
			if (!Shown[S])
			{
				Hide(S);
				continue;
			}
			const FVector Next = S > 0 ? Pos[S - 1] : (S + 1 < C.Segs ? Pos[S] * 2.0 - Pos[S + 1] : Pos[S] + FVector::ForwardVector);
			const FVector Fwd = (Next - Pos[S]).GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
			// Thick behind the head, tapering to the tail.
			const float Taper = S == 0 ? 1.15f : FMath::Lerp(1.f, 0.35f, float(S) / C.Segs);
			const float Sz = C.Size * Taper;
			BodyTransforms[C.FirstBody + S] = FTransform(Fwd.Rotation(), Pos[S], FVector(Sz * 1.5f, Sz, Sz * 0.9f));
			if (S == 0)
			{
				HeadPos = Pos[S];
				HeadFwd = Fwd;
				HeadSize = Sz;
				bHeadOut = true;
			}
		}
		// Glowing eyes on the head, ember spines along the back.
		const FVector Right = FVector::CrossProduct(Up, HeadFwd).GetSafeNormal();
		for (int32 E = 0; E < 2; ++E)
		{
			FTransform& G = GlowTransforms[C.FirstGlow + E];
			if (!bHeadOut)
			{
				G.SetScale3D(FVector::ZeroVector);
				continue;
			}
			const FVector At = HeadPos + (HeadFwd * 0.55f + Right * (E ? 0.35f : -0.35f) + Up * 0.3f) * HeadSize * UU;
			G = FTransform(FRotator::ZeroRotator, At, FVector(HeadSize * 0.18f));
		}
		for (int32 K = 0; K < C.Segs / 2; ++K)
		{
			const int32 S = 1 + K * 2;
			FTransform& G = GlowTransforms[C.FirstGlow + 2 + K];
			if (S >= C.Segs || !Shown[S])
			{
				G.SetScale3D(FVector::ZeroVector);
				continue;
			}
			const FVector Sc = BodyTransforms[C.FirstBody + S].GetScale3D();
			G = FTransform(FRotator::ZeroRotator, Pos[S] + Up * Sc.Z * 0.45f * UU, FVector(Sc.Y * 0.28f, Sc.Y * 0.28f, Sc.Y * 0.45f));
		}
		if (C.Light)
		{
			C.Light->SetVisibility(bHeadOut);
			if (bHeadOut)
			{
				C.Light->SetWorldLocation(HeadPos + Up * HeadSize * 2.f * UU);
			}
		}
	}
	if (BodyTransforms.Num() > 0)
	{
		CreatureBody->BatchUpdateInstancesTransforms(0, BodyTransforms, true, true, true);
		CreatureGlow->BatchUpdateInstancesTransforms(0, GlowTransforms, true, true, true);
	}
}

void ASnowmanUnderworld::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	// Only animate while the player is down here.
	const APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
	const bool bHere = PC && PC->PlayerCameraManager && PC->PlayerCameraManager->GetCameraLocation().Z < (CaveLayout::FloorBase + 900.0) * UU;
	if (!bHere)
	{
		if (!bBlobsHidden && BlobTransforms.Num() > 0)
		{
			for (FTransform& T : BlobTransforms)
			{
				T.SetScale3D(FVector::ZeroVector);
			}
			GeyserBlobs->BatchUpdateInstancesTransforms(0, BlobTransforms, true, true, true);
			bBlobsHidden = true;
		}
		return;
	}
	bBlobsHidden = false;
	PoolTimer -= DeltaSeconds;
	if (PoolTimer <= 0.f)
	{
		PoolTimer = 0.3f;
		UpdateLavaLights(PC->PlayerCameraManager->GetCameraLocation());
	}
	UpdateLavaCreatures();

	// Lava geysers: every so often a vent erupts and throws molten blobs high
	// into the air that arc back down.
	for (int32 GI = 0; GI < Geysers.Num(); ++GI)
	{
		const FGeyser& G = Geysers[GI];
		const float Cycle = (Clock + G.Offset) / G.Period;
		const int32 CycleIndex = FMath::FloorToInt(Cycle);
		const float T = (Cycle - CycleIndex) * G.Period; // seconds into this cycle
		for (int32 B = 0; B < BlobsPerGeyser; ++B)
		{
			const int32 Seed = GI * 131 + B;
			const float Launch = EruptSeconds * B / BlobsPerGeyser;
			const float Age = T - Launch;
			const float Up = G.Power * (0.55f + 0.45f * Hash(Seed, CycleIndex));
			const float Flight = 2.f * Up / Gravity;
			FTransform& Out = BlobTransforms[GI * BlobsPerGeyser + B];
			if (Age < 0.f || Age > Flight)
			{
				Out.SetScale3D(FVector::ZeroVector);
				continue;
			}
			const float Ang = 6.2831853f * Hash(Seed + 7, CycleIndex);
			const float Side = G.Power * 0.16f * Hash(Seed + 13, CycleIndex);
			const FVector P = G.Base + FVector(FMath::Cos(Ang) * Side * Age, FMath::Sin(Ang) * Side * Age, Up * Age - 0.5f * Gravity * Age * Age) * UU;
			const float Size = (1.2f + 2.4f * Hash(Seed + 21, CycleIndex)) * (1.f - 0.5f * Age / Flight);
			Out.SetLocation(P);
			Out.SetScale3D(FVector(Size, Size, Size * 1.3f));
		}
		if (G.Light)
		{
			const float Erupting = FMath::Clamp(1.f - (T - EruptSeconds) / 4.f, 0.f, 1.f);
			G.Light->SetIntensity(300.f * LightBoost * (0.3f + 2.2f * Erupting) * (0.9f + 0.1f * FMath::Sin(Clock * 13.f + GI)));
		}
	}
	if (BlobTransforms.Num() > 0)
	{
		GeyserBlobs->BatchUpdateInstancesTransforms(0, BlobTransforms, true, true, true);
	}

	// Brazier flames flicker.
	TArray<FTransform> Flames = FlameBase;
	for (int32 I = 0; I < Flames.Num(); ++I)
	{
		const float N = 0.8f + 0.2f * FMath::Sin(Clock * 10.f + I * 2.1f) * FMath::Sin(Clock * 6.1f + I);
		Flames[I].SetScale3D(FlameBase[I].GetScale3D() * FVector(1.f, 1.f, N * 1.15f));
	}
	if (Flames.Num() > 0)
	{
		BrazierFlames->BatchUpdateInstancesTransforms(0, Flames, true, true, true);
	}
	for (int32 I = 0; I < FlameLights.Num(); ++I)
	{
		if (FlameLights[I])
		{
			FlameLights[I]->SetIntensity(220.f * LightBoost * (0.85f + 0.15f * FMath::Sin(Clock * 11.f + I * 1.3f)));
		}
	}
}

#include "SnowmanCity.h"

#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class EShape : uint8 { Cube, Cylinder, Cone };
enum class ESurface : uint8 { Stone, Plaster, Roof, Wood, Cobble, Count };

struct FSurfaceInfo
{
	const TCHAR* Slot;
	float Tile;
	FLinearColor Tint;
};
const FSurfaceInfo Surfaces[] = {
	{ TEXT("stonewall"), 350.f, FLinearColor(0.50f, 0.48f, 0.45f) },
	{ TEXT("plaster"), 300.f, FLinearColor(0.56f, 0.51f, 0.43f) },
	{ TEXT("roof"), 250.f, FLinearColor(0.42f, 0.24f, 0.17f) },
	{ TEXT("wood"), 200.f, FLinearColor(0.33f, 0.23f, 0.15f) },
	{ TEXT("cobble"), 300.f, FLinearColor(0.44f, 0.42f, 0.39f) },
};
} // namespace

ASnowmanCity::ASnowmanCity()
{
	PrimaryActorTick.bCanEverTick = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanCity::Build(const ASnowmanTerrain& Terrain)
{
	using L = terrain::ZoneLayout;
	UStaticMesh* Meshes[3] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
	};
	UMaterialInstanceDynamic* Mats[static_cast<int32>(ESurface::Count)] = {};
	if (UMaterialInterface* Base = snowman_world::BuildingMaterial())
	{
		for (int32 I = 0; I < static_cast<int32>(ESurface::Count); ++I)
		{
			UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Tint"), Surfaces[I].Tint);
			M->SetScalarParameterValue(TEXT("Tile"), Surfaces[I].Tile);
			float Avg = 0.18f;
			if (UTexture2D* Tex = snowman_world::LoadWorldTexture(Surfaces[I].Slot, Avg))
			{
				M->SetTextureParameterValue(TEXT("Tex"), Tex);
				M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
				// Keep the texture's own brightness near the tint's.
				const float Lum = Surfaces[I].Tint.R * 0.3f + Surfaces[I].Tint.G * 0.59f + Surfaces[I].Tint.B * 0.11f;
				M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f) * FMath::Clamp(Lum / (2.f * Avg), 0.2f, 2.f));
			}
			Mats[I] = M;
		}
	}

	TMap<int32, TArray<FTransform>> Pieces; // key = shape * 16 + surface
	auto Add = [&Pieces](EShape Shape, ESurface Surf, const FTransform& Xf)
	{
		Pieces.FindOrAdd(static_cast<int32>(Shape) * 16 + static_cast<int32>(Surf)).Add(Xf);
	};
	const FVector Center(L::CityX * 100.0, L::CityY * 100.0, 0.0);
	auto Ground = [&Terrain](double XCm, double YCm) { return static_cast<double>(Terrain.GroundZ(XCm, YCm)); };
	auto Polar = [&Center](double RM, double AngDeg)
	{
		const double A = FMath::DegreesToRadians(AngDeg);
		return FVector(Center.X + FMath::Cos(A) * RM * 100.0, Center.Y + FMath::Sin(A) * RM * 100.0, 0.0);
	};
	// Box of size W x D x H meters standing on the ground at P, rotated by Yaw.
	auto Box = [&](ESurface Surf, FVector P, double W, double D, double H, double Yaw, double Lift = 0.0)
	{
		P.Z = Ground(P.X, P.Y) - 50.0 + Lift * 100.0;
		Add(EShape::Cube, Surf, FTransform(FRotator(0.0, Yaw, 0.0), P + FVector(0, 0, H * 50.0), FVector(W, D, H)));
	};
	auto Tower = [&](FVector P, double Dia, double H)
	{
		P.Z = Ground(P.X, P.Y) - 50.0;
		Add(EShape::Cylinder, ESurface::Stone, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, H * 50.0), FVector(Dia, Dia, H)));
		Add(EShape::Cone, ESurface::Roof, FTransform(FRotator::ZeroRotator, P + FVector(0, 0, H * 100.0 + Dia * 0.9 * 50.0), FVector(Dia * 1.2, Dia * 1.2, Dia * 0.9)));
	};

	const double GateYaw = FMath::RadiansToDegrees(FMath::Atan2(-L::CityY, -L::CityX)); // faces the start camp
	constexpr double WallR = 300.0;

	// Ring wall with crenellations, open at the gate.
	constexpr int32 Segs = 150;
	for (int32 I = 0; I < Segs; ++I)
	{
		const double Ang = 360.0 * I / Segs;
		if (FMath::Abs(FMath::UnwindDegrees(Ang - GateYaw)) < 3.2)
		{
			continue;
		}
		const FVector P = Polar(WallR, Ang);
		const double Len = 2.0 * PI * WallR / Segs * 1.06;
		Box(ESurface::Stone, P, 4.0, Len, 12.0, Ang);
		if (I % 2 == 0)
		{
			Box(ESurface::Stone, Polar(WallR + 1.5, Ang), 1.0, Len * 0.5, 1.6, Ang, 12.0);
		}
	}
	for (int32 I = 0; I < 12; ++I)
	{
		Tower(Polar(WallR, GateYaw + 15.0 + I * 30.0), 11.0, 22.0);
	}
	Tower(Polar(WallR, GateYaw - 4.5), 14.0, 26.0);
	Tower(Polar(WallR, GateYaw + 4.5), 14.0, 26.0);
	// Gate arch beam.
	Box(ESurface::Stone, Polar(WallR, GateYaw), 5.0, 36.0, 4.0, GateYaw, 10.0);

	// Keep at the back of the city.
	const FVector KeepAt = Polar(175.0, GateYaw + 180.0);
	Box(ESurface::Stone, KeepAt, 34.0, 46.0, 26.0, GateYaw);
	for (int32 C = 0; C < 4; ++C)
	{
		const FVector Off = FRotator(0.0, GateYaw, 0.0).RotateVector(FVector((C & 1 ? 17.0 : -17.0) * 100.0, (C & 2 ? 23.0 : -23.0) * 100.0, 0.0));
		Tower(KeepAt + Off, 10.0, 36.0);
	}

	// Plaza and dueling arena.
	ArenaCenter = FVector(Center.X, Center.Y, Ground(Center.X, Center.Y));
	Add(EShape::Cylinder, ESurface::Cobble, FTransform(FRotator::ZeroRotator, ArenaCenter + FVector(0, 0, 10.0), FVector(110.0, 110.0, 0.4)));
	for (int32 I = 0; I < 28; ++I)
	{
		const double Ang = 360.0 * I / 28;
		if (FMath::Abs(FMath::UnwindDegrees(Ang - GateYaw)) < 8.0)
		{
			continue; // arena entrance
		}
		Box(ESurface::Stone, Polar(19.0, Ang), 1.2, 4.6, 1.3, Ang);
	}
	for (int32 I = 0; I < 4; ++I)
	{
		const FVector B = Polar(22.0, GateYaw + 45.0 + I * 90.0);
		BrazierSpots.Add(FVector(B.X, B.Y, Ground(B.X, B.Y)));
		Box(ESurface::Stone, B, 1.2, 1.2, 1.6, 0.0);
	}

	// Streets and houses.
	auto NearStreet = [GateYaw](double RM, double Ang)
	{
		for (int32 K = 0; K < 8; ++K)
		{
			const double Off = FMath::DegreesToRadians(FMath::UnwindDegrees(Ang - (GateYaw + K * 45.0)));
			if (FMath::Abs(FMath::Sin(Off) * RM) < 8.0 && FMath::Cos(Off) > 0.0)
			{
				return true;
			}
		}
		return false;
	};
	FRandomStream Rng(1701);
	int32 Houses = 0;
	for (double R = 78.0; R < WallR - 25.0; R += 33.0)
	{
		const double Step = FMath::RadiansToDegrees(17.0 / R);
		for (double Ang = 0.0; Ang < 360.0; Ang += Step)
		{
			const double A = Ang + Rng.FRandRange(-0.25f, 0.25f) * Step;
			const FVector P = Polar(R + Rng.FRandRange(-3.f, 3.f), A);
			if (NearStreet(R, A) || FVector::Dist2D(P, KeepAt) < 45.0 * 100.0 || Rng.FRand() < 0.12f)
			{
				continue;
			}
			const double W = Rng.FRandRange(8.f, 13.f), D = Rng.FRandRange(7.f, 10.f), H = Rng.FRandRange(5.f, 8.5f);
			const double Yaw = A + 90.0; // long side along the street ring
			const ESurface Walls = Rng.FRand() < 0.25f ? ESurface::Stone : ESurface::Plaster;
			Box(Walls, P, W, D, H, Yaw);
			// Gable roof: a cube turned 45 degrees about its long axis, half sunk into the walls.
			const double S = (D + 1.2) / FMath::Sqrt(2.0);
			FVector RoofAt = P;
			RoofAt.Z = Ground(P.X, P.Y) - 50.0 + H * 100.0;
			Add(EShape::Cube, ESurface::Roof, FTransform(FRotator(0.0, Yaw, 45.0), RoofAt, FVector(W + 1.0, S, S)));
			// Door frame toward the city center, and some chimneys.
			const FVector Inward = (Center - P).GetSafeNormal2D();
			Box(ESurface::Wood, P + Inward * (D * 50.0 + 5.0), 0.4, 1.6, 2.4, Yaw);
			if (Rng.FRand() < 0.35f)
			{
				Box(ESurface::Stone, P + FRotator(0.0, Yaw, 0.0).RotateVector(FVector(W * 30.0, 0.0, 0.0)), 1.2, 1.2, H + D * 0.55 + 1.5, Yaw);
			}
			++Houses;
		}
	}
	// Street lamps down each street.
	for (int32 K = 0; K < 8; ++K)
	{
		for (double R = 62.0; R < WallR - 15.0; R += 42.0)
		{
			const FVector P = Polar(R, GateYaw + K * 45.0) + FRotator(0.0, GateYaw + K * 45.0 + 90.0, 0.0).RotateVector(FVector(600.0, 0.0, 0.0));
			LampSpots.Add(FVector(P.X, P.Y, Ground(P.X, P.Y)));
		}
	}
	// Road lamps leading out of the gate.
	for (double R = WallR + 20.0; R < WallR + 260.0; R += 45.0)
	{
		const FVector P = Polar(R, GateYaw) + FRotator(0.0, GateYaw + 90.0, 0.0).RotateVector(FVector(700.0, 0.0, 0.0));
		LampSpots.Add(FVector(P.X, P.Y, Ground(P.X, P.Y)));
	}

	for (TPair<int32, TArray<FTransform>>& It : Pieces)
	{
		const int32 Shape = It.Key / 16, Surf = It.Key % 16;
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(this);
		ISM->SetupAttachment(RootComponent);
		ISM->SetStaticMesh(Meshes[Shape]);
		if (Mats[Surf])
		{
			ISM->SetMaterial(0, Mats[Surf]);
		}
		ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		ISM->SetCollisionProfileName(TEXT("BlockAll"));
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Parts.Add(ISM);
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("City built: %d houses, %d lamps"), Houses, LampSpots.Num());
}

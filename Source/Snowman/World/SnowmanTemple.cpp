#include "SnowmanTemple.h"

#include "EncounterActor.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "WorldMaterials.h"
#include "WorldTextures.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
enum class ETempleShape : uint8 { Cube, Cylinder, Cone, Sphere, Count };
enum class ETempleSurface : uint8 { Sandstone, DarkStone, Gold, Wood, FlameWarm, FlameGhost, Count };

struct FTempleSurfaceInfo
{
	const TCHAR* Slot; // texture slot (nullptr: flat tint)
	float Tile;
	FLinearColor Tint;
};
const FTempleSurfaceInfo TempleSurfaces[] = {
	{ TEXT("sandstone"), 400.f, FLinearColor(0.60f, 0.46f, 0.31f) },
	{ TEXT("sandstone"), 350.f, FLinearColor(0.28f, 0.22f, 0.17f) },
	{ nullptr, 100.f, FLinearColor(0.95f, 0.68f, 0.22f) },
	{ TEXT("wood"), 200.f, FLinearColor(0.30f, 0.20f, 0.12f) },
	{ nullptr, 100.f, FLinearColor(3.0f, 1.2f, 0.3f) },
	{ nullptr, 100.f, FLinearColor(0.4f, 2.2f, 1.4f) },
};
constexpr float TempleUU = 100.f;
} // namespace

ASnowmanTemple::ASnowmanTemple()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 0.05f;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

void ASnowmanTemple::Build(const ASnowmanTerrain& Terrain)
{
	using TL = terrain::TempleLayout;
	const double BaseZ = Terrain.GetActorLocation().Z + TL::Ground * TempleUU;
	const double YawDeg = FMath::RadiansToDegrees(TL::Yaw());

	UStaticMesh* Meshes[static_cast<int32>(ETempleShape::Count)] = {
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone")),
		LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")),
	};
	UMaterialInterface* Mats[static_cast<int32>(ETempleSurface::Count)] = {};
	UMaterialInterface* Building = snowman_world::BuildingMaterial();
	UMaterialInterface* Glow = snowman_world::BeamMaterial();
	for (int32 I = 0; I < static_cast<int32>(ETempleSurface::Count); ++I)
	{
		const FTempleSurfaceInfo& Info = TempleSurfaces[I];
		const bool bFlame = I >= static_cast<int32>(ETempleSurface::FlameWarm);
		UMaterialInterface* Base = bFlame ? Glow : Building;
		if (!Base)
		{
			continue;
		}
		UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
		if (bFlame)
		{
			M->SetVectorParameterValue(TEXT("Color"), Info.Tint);
		}
		else
		{
			M->SetVectorParameterValue(TEXT("Tint"), Info.Tint);
			M->SetScalarParameterValue(TEXT("Tile"), Info.Tile);
			float Avg = 0.18f;
			if (Info.Slot)
			{
				if (UTexture2D* Tex = snowman_world::LoadWorldTexture(Info.Slot, Avg))
				{
					M->SetTextureParameterValue(TEXT("Tex"), Tex);
					M->SetScalarParameterValue(TEXT("HasTex"), 1.f);
					const float Lum = Info.Tint.R * 0.3f + Info.Tint.G * 0.59f + Info.Tint.B * 0.11f;
					M->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.f, 1.f, 1.f) * FMath::Clamp(Lum / (2.f * Avg), 0.2f, 2.f));
				}
			}
		}
		Mats[I] = M;
	}

	TMap<int32, TArray<FTransform>> Pieces; // key = shape * 16 + surface
	auto Add = [&Pieces](ETempleShape Shape, ETempleSurface Surf, const FTransform& Xf)
	{
		Pieces.FindOrAdd(static_cast<int32>(Shape) * 16 + static_cast<int32>(Surf)).Add(Xf);
	};
	// Temple-local meters (z relative to the temple ground) to world cm.
	auto W = [&](double LX, double LY, double LZ)
	{
		double WX, WY;
		TL::ToWorld(LX, LY, WX, WY);
		return FVector(WX * TempleUU, WY * TempleUU, BaseZ + LZ * TempleUU);
	};
	const FRotator Facing(0.0, YawDeg, 0.0);
	// Axis-aligned box in the temple frame.
	auto Box = [&](ETempleSurface Surf, double X0, double X1, double Y0, double Y1, double Z0, double Z1)
	{
		Add(ETempleShape::Cube, Surf, FTransform(Facing, W((X0 + X1) * 0.5, (Y0 + Y1) * 0.5, (Z0 + Z1) * 0.5),
			FVector(FMath::Abs(X1 - X0), FMath::Abs(Y1 - Y0), FMath::Abs(Z1 - Z0))));
	};
	auto Column = [&](ETempleSurface Surf, double X, double Y, double Z0, double Z1, double Dia)
	{
		Add(ETempleShape::Cylinder, Surf, FTransform(Facing, W(X, Y, (Z0 + Z1) * 0.5), FVector(Dia, Dia, Z1 - Z0)));
	};
	// A slab whose center line runs from A to B (local meters), sloped.
	auto Beam = [&](ETempleSurface Surf, const FVector& A, const FVector& B, double Width, double Thick)
	{
		const FVector WA = W(A.X, A.Y, A.Z), WB = W(B.X, B.Y, B.Z);
		const FVector D = WB - WA;
		Add(ETempleShape::Cube, Surf, FTransform(D.Rotation(), (WA + WB) * 0.5, FVector(D.Size() / TempleUU, Width, Thick)));
	};
	auto AddLight = [&](const FVector& At, const FLinearColor& Color, float Candelas, float Radius, bool bFlicker)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(RootComponent);
		Light->RegisterComponent();
		Light->SetWorldLocation(At);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetLightColor(Color);
		Light->SetAttenuationRadius(Radius);
		Light->SetCastShadows(false);
		Light->SetVolumetricScatteringIntensity(2.f);
		Lights.Add(Light);
		if (bFlicker)
		{
			Flames.Add({ Light, Candelas, FMath::FRandRange(0.f, 100.f) });
		}
	};
	const FLinearColor TorchColor(1.f, 0.55f, 0.22f);
	const FLinearColor GhostColor(0.35f, 1.f, 0.7f);
	// Wall torch: bracket, flame and a flickering light, at a local point.
	auto Torch = [&](double X, double Y, double Z, double FaceY)
	{
		Box(ETempleSurface::Wood, X - 0.15, X + 0.15, Y - 0.15, Y + 0.15, Z - 0.9, Z);
		Add(ETempleShape::Cone, ETempleSurface::FlameWarm, FTransform(Facing, W(X, Y, Z + 0.35), FVector(0.3, 0.3, 0.7)));
		AddLight(W(X, Y + FaceY * 0.6, Z + 0.6), TorchColor, 10.f, 1600.f, true);
	};
	auto Brazier = [&](double X, double Y, double Z, bool bGhost)
	{
		Column(ETempleSurface::DarkStone, X, Y, Z, Z + 1.0, 0.5);
		Column(ETempleSurface::Gold, X, Y, Z + 1.0, Z + 1.4, 1.4);
		Add(ETempleShape::Cone, bGhost ? ETempleSurface::FlameGhost : ETempleSurface::FlameWarm,
			FTransform(Facing, W(X, Y, Z + 2.1), FVector(1.0, 1.0, 1.5)));
		AddLight(W(X, Y, Z + 2.6), bGhost ? GhostColor : TorchColor, bGhost ? 30.f : 40.f, 2600.f, true);
	};

	const double BH = TL::BaseHalf, BT = TL::BaseTop, HW = TL::HoleHalfW;
	const double HH = TL::HallHalf, HT = TL::HallWall, Top = BT + TL::HallHeight;

	// --- Platform, split around the channel the ramp runs through.
	Box(ETempleSurface::Sandstone, -BH, BH, HW, BH, -3.0, BT);
	Box(ETempleSurface::Sandstone, -BH, BH, -BH, -HW, -3.0, BT);
	Box(ETempleSurface::Sandstone, TL::HoleX1, BH, -HW, HW, -3.0, BT);
	Box(ETempleSurface::Sandstone, -BH, TL::HoleX0, -HW, HW, BT - 1.0, BT);
	// A lower step around the platform's foot.
	Box(ETempleSurface::Sandstone, BH, BH + 2.0, -BH - 2.0, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH - 2.0, -BH, -BH - 2.0, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH, BH, BH, BH + 2.0, -3.0, 1.5);
	Box(ETempleSurface::Sandstone, -BH, BH, -BH - 2.0, -BH, -3.0, 1.5);
	// Front stairs: 20 steps of 30 cm (the character can step 45 cm).
	for (int32 I = 0; I < 20; ++I)
	{
		Box(ETempleSurface::Sandstone, BH, BH + 12.0 - 0.6 * I, -8.0, 8.0, -1.0, 0.3 * (I + 1));
	}
	// Obelisks either side of the stairs.
	for (const double Side : { -14.0, 14.0 })
	{
		Box(ETempleSurface::Sandstone, BH + 14.0, BH + 16.0, Side - 1.0, Side + 1.0, -1.0, 14.0);
		Add(ETempleShape::Cone, ETempleSurface::Gold, FTransform(Facing, W(BH + 15.0, Side, 14.75), FVector(2.0, 2.0, 1.5)));
	}

	// --- Hall walls, with the front door.
	Box(ETempleSurface::Sandstone, -HH, -HH + HT, -HH, HH, BT, Top);
	Box(ETempleSurface::Sandstone, -HH, HH, HH - HT, HH, BT, Top);
	Box(ETempleSurface::Sandstone, -HH, HH, -HH, -HH + HT, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, 4.5, HH - HT, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, -HH + HT, -4.5, BT, Top);
	Box(ETempleSurface::Sandstone, HH - HT, HH, -4.5, 4.5, BT + 10.0, Top);
	// Roof and the stepped tiers above it.
	Box(ETempleSurface::Sandstone, -HH - 2.0, HH + 2.0, -HH - 2.0, HH + 2.0, Top, Top + 2.0);
	double TierZ = Top + 2.0;
	for (const double Half : { 23.0, 17.0, 11.0 })
	{
		Box(ETempleSurface::Sandstone, -Half, Half, -Half, Half, TierZ, TierZ + 4.0);
		TierZ += 4.0;
	}
	Box(ETempleSurface::Sandstone, -5.0, 5.0, -5.0, 5.0, TierZ, TierZ + 6.0);
	Box(ETempleSurface::Gold, -6.0, 6.0, -6.0, 6.0, TierZ + 6.0, TierZ + 7.0);
	// Porch: columns and a beam over them.
	for (const double Y : { -18.0, -12.0, -6.0, 6.0, 12.0, 18.0 })
	{
		Column(ETempleSurface::Sandstone, 33.0, Y, BT, Top, 2.2);
	}
	Box(ETempleSurface::Sandstone, 30.5, 35.5, -21.0, 21.0, Top, Top + 2.0);
	Torch(HH + 0.4, 6.0, BT + 5.0, 0.0);
	Torch(HH + 0.4, -6.0, BT + 5.0, 0.0);

	// --- Inside the hall: columns, torches, braziers, a railing round the ramp.
	for (const double X : { -15.0, -5.0, 5.0, 15.0 })
	{
		Column(ETempleSurface::Sandstone, X, 19.0, BT, Top, 2.4);
		Column(ETempleSurface::Sandstone, X, -19.0, BT, Top, 2.4);
	}
	for (const double X : { -20.0, -8.0, 4.0, 16.0 })
	{
		Torch(X, HH - HT - 0.3, BT + 6.0, -1.0);
		Torch(X, -HH + HT + 0.3, BT + 6.0, 1.0);
	}
	Brazier(5.0, 12.0, BT, false);
	Brazier(5.0, -12.0, BT, false);
	Box(ETempleSurface::DarkStone, TL::HoleX0, TL::HoleX1, HW, HW + 0.6, BT, BT + 1.1);
	Box(ETempleSurface::DarkStone, TL::HoleX0, TL::HoleX1, -HW - 0.6, -HW, BT, BT + 1.1);
	Box(ETempleSurface::DarkStone, TL::HoleX0 - 0.6, TL::HoleX0, -HW - 0.6, HW + 0.6, BT, BT + 1.4);
	HallBoss = W(5.0, 0.0, BT + 0.05);

	// --- The ramp down to the lair: floor, walls and ceiling along a slope.
	const double EndX = TL::RampEndX();
	const double Theta = FMath::Atan(TL::RampSlope);
	const FVector Up(-FMath::Sin(Theta), 0.0, FMath::Cos(Theta)); // slope normal (local)
	auto RampAt = [&](double X) { return FVector(X, 0.0, TL::RampFloor(X)); };
	const double RW = TL::RampHalfW, RH = TL::RampHeight;
	Beam(ETempleSurface::DarkStone, RampAt(TL::HoleX1 + 0.5) - Up * 0.5, RampAt(EndX) - Up * 0.5, RW * 2.0 + 2.0, 1.0);
	for (const double Side : { -1.0, 1.0 })
	{
		const FVector Off(0.0, Side * (RW + 0.5), 0.0);
		Beam(ETempleSurface::DarkStone, RampAt(TL::HoleX0) + Up * (RH * 0.5) + Off, RampAt(EndX) + Up * (RH * 0.5) + Off, 1.0, RH + 2.0);
	}
	Beam(ETempleSurface::DarkStone, RampAt(TL::HoleX0) + Up * (RH + 0.5), RampAt(EndX) + Up * (RH + 0.5), RW * 2.0 + 2.0, 1.0);
	int32 TorchN = 0;
	for (double X = TL::HoleX0 - 12.0; X > EndX + 6.0; X -= 16.0, ++TorchN)
	{
		const double Side = (TorchN & 1) ? 1.0 : -1.0;
		const FVector P = RampAt(X) + Up * 3.2 + FVector(0.0, Side * (RW - 0.3), 0.0);
		Torch(P.X, P.Y, P.Z, -Side);
	}

	// --- The secret lair.
	const double CX = TL::LairCenterX(), LH = TL::LairHalf, LW = TL::LairWall, LF = TL::LairFloor;
	const double LTop = LF + TL::LairHeight;
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, LH + LW, LF - 2.0, LF);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX - LH, -LH - LW, LH + LW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, LH, LH + LW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, -LH, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, RW, LH, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, -LH, -RW, LF, LTop);
	Box(ETempleSurface::DarkStone, CX + LH, CX + LH + LW, -RW, RW, LF + RH, LTop);
	Box(ETempleSurface::DarkStone, CX - LH - LW, CX + LH + LW, -LH - LW, LH + LW, LTop, LTop + 2.0);
	for (const double PX : { -15.0, 15.0 })
	{
		for (const double PY : { -15.0, 15.0 })
		{
			Column(ETempleSurface::Sandstone, CX + PX, PY, LF, LTop, 3.0);
			Brazier(CX + PX + (PX > 0 ? -2.5 : 2.5), PY + (PY > 0 ? -2.5 : 2.5), LF, true);
		}
	}
	// The sealed sarcophagus on its dais, and the hoard around it.
	Box(ETempleSurface::Sandstone, CX - 27.0, CX - 19.0, -6.0, 6.0, LF, LF + 1.5);
	Box(ETempleSurface::Gold, CX - 24.5, CX - 21.5, -1.2, 1.2, LF + 1.5, LF + 2.8);
	FRandomStream Rng(9001);
	for (const double Side : { -1.0, 1.0 })
	{
		const double HX = CX - 23.0, HY = Side * 21.0;
		for (int32 I = 0; I < 40; ++I)
		{
			const double R = FMath::Sqrt(Rng.FRand()) * 5.0, A = Rng.FRandRange(0.f, 2.f * PI);
			const double PX = HX + FMath::Cos(A) * R, PY = HY + FMath::Sin(A) * R;
			const double S = (1.0 - R / 6.0) * 1.6 + 0.2;
			Add(ETempleShape::Sphere, ETempleSurface::Gold, FTransform(Facing, W(PX, PY, LF + S * 0.3), FVector(S, S, S * 0.6)));
		}
		for (int32 I = 0; I < 3; ++I)
		{
			const double PX = HX + 6.0 - I * 4.0, PY = HY + Side * 5.5;
			Box(ETempleSurface::Wood, PX - 0.8, PX + 0.8, PY - 0.55, PY + 0.55, LF, LF + 1.0);
			Box(ETempleSurface::Gold, PX - 0.85, PX + 0.85, PY - 0.6, PY + 0.6, LF + 1.0, LF + 1.15);
		}
		AddLight(W(HX, HY, LF + 4.0), FLinearColor(1.f, 0.75f, 0.3f), 25.f, 1500.f, false);
	}
	LairBoss = W(CX + 3.0, 0.0, LF + 0.05);

	// --- Turn the pieces into instanced meshes.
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
		const bool bFlame = Surf >= static_cast<int32>(ETempleSurface::FlameWarm);
		if (bFlame)
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ISM->SetCastShadow(false);
		}
		else
		{
			ISM->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			ISM->SetCollisionProfileName(TEXT("BlockAll"));
		}
		ISM->RegisterComponent();
		ISM->AddInstances(It.Value, false, true);
		Parts.Add(ISM);
	}

	// --- Boss fights: one in the hall, one in the lair. Both face away from
	// where the player comes in, so the enemies stand deeper inside.
	for (const TPair<FVector, FName>& Spot : { TPair<FVector, FName>(HallBoss, TEXT("TempleBoss")), TPair<FVector, FName>(LairBoss, TEXT("LairBoss")) })
	{
		const FTransform Where(FRotator(0.0, YawDeg + 180.0, 0.0), Spot.Key + FVector(0.f, 0.f, 50.f));
		AEncounterActor* E = GetWorld()->SpawnActorDeferred<AEncounterActor>(AEncounterActor::StaticClass(), Where, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (E)
		{
			E->Theme = AEncounterActor::ETheme::Desert;
			E->Tags.Add(Spot.Value);
			E->FinishSpawning(Where);
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Desert temple built at (%.0f, %.0f) m; ramp to the lair ends %.0f m behind the hall"), TL::X, TL::Y, -EndX);
}

void ASnowmanTemple::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	for (FFlame& F : Flames)
	{
		if (F.Light)
		{
			const float N = 0.82f + 0.12f * FMath::Sin(Clock * 9.f + F.Phase) + 0.06f * FMath::Sin(Clock * 23.f + F.Phase * 1.7f);
			F.Light->SetIntensity(F.Base * N);
		}
	}
}

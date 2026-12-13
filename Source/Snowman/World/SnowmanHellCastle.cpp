#include "SnowmanHellCastle.h"

#include "ProcMeshKit.h"
#include "SnowmanTerrain.h"
#include "UnderworldMaterials.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"

using procmesh::Col;
using procmesh::Mix;

namespace
{
// Castle palette: soot-black basalt, darker iron trim, blood-red accents,
// and windows that burn like a forge.
const FColor Basalt = Col(0.10f, 0.075f, 0.07f);
const FColor Trim = Col(0.05f, 0.04f, 0.04f);
const FColor Blood = Col(0.22f, 0.05f, 0.035f);
const FColor Window = Col(1.0f, 0.42f, 0.08f, 1.0f);
const FColor EyeRed = Col(1.0f, 0.12f, 0.04f, 1.0f);
const FColor Ember = Col(1.0f, 0.25f, 0.05f, 0.9f);

// Wall dimensions (meters).
constexpr double WallR = 200.0;    // towers stand on this octagon
constexpr double WallH = 50.0;
constexpr double WallThick = 12.0;
constexpr double TowerR = 18.0;
constexpr double TowerH = 92.0;
constexpr double GateHalfW = 13.0;
constexpr double GateH = 34.0;
// Keep: three stepped tiers, set back from the gate.
constexpr double KeepX = 40.0;
// Everything above is laid out at 1x, then the finished castle is scaled up
// around its center (Branden wanted it bigger).
constexpr double CastleScale = 1.6;
} // namespace

ASnowmanHellCastle::ASnowmanHellCastle()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickInterval = 1.f / 30.f;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Castle"));
	Mesh->bUseAsyncCooking = false;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	RootComponent = Mesh;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));
	Flames = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Flames"));
	Flames->SetupAttachment(Mesh);
	Flames->SetStaticMesh(Cone.Object);
	Flames->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flames->SetCastShadow(false);
}

void ASnowmanHellCastle::Build(double CX, double CY, double GZ)
{
	procmesh::FSection Rock, Glow, Lava;
	const FVector O(CX, CY, GZ);
	auto L = [&O](double X, double Y, double Z) { return O + FVector(X, Y, Z); };
	TArray<FVector> FireSpots; // tops that get a roaring fire (meters)

	// Row after row of burning window slits on a flat face. The face's outward
	// normal is Out, its horizontal axis Along; Z0..Z1 is the height band
	// above the castle's ground (FaceCenter's own Z is ignored).
	FRandomStream Rng(1666);
	auto Windows = [&](const FVector& FaceCenter, const FVector& Along, const FVector& Out, double HalfLen, double Z0, double Z1, double Spacing, double RowGap)
	{
		for (double Z = Z0; Z <= Z1; Z += RowGap)
		{
			for (double S = -HalfLen + Spacing * 0.5; S <= HalfLen - Spacing * 0.5; S += Spacing)
			{
				if (Rng.FRand() < 0.3f)
				{
					continue; // dark rooms
				}
				const FVector C = FVector(FaceCenter.X, FaceCenter.Y, O.Z + Z) + Along * S + Out * 0.4;
				const FVector A = Along * 1.1, U(0.0, 0.0, 3.4);
				Glow.Quad(C - A - U, C + A - U, C + A + U, C - A + U, Window, Out);
				// Pointed top on each slit.
				Glow.Triangle(C - A + U, C + A + U, C + U * 1.5, Window, Out);
			}
		}
	};
	auto BoxWithWindows = [&](const FVector& Center, const FVector& Half, double Spacing, double RowGap, const FColor& C)
	{
		Rock.Box(Center, Half, 0.f, C);
		const double Z0 = Center.Z - O.Z - Half.Z + 10.0, Z1 = Center.Z - O.Z + Half.Z - 10.0;
		const FVector Base(Center.X, Center.Y, 0.0);
		Windows(Base + FVector(Half.X, 0, 0), FVector(0, 1, 0), FVector(1, 0, 0), Half.Y, Z0, Z1, Spacing, RowGap);
		Windows(Base - FVector(Half.X, 0, 0), FVector(0, 1, 0), FVector(-1, 0, 0), Half.Y, Z0, Z1, Spacing, RowGap);
		Windows(Base + FVector(0, Half.Y, 0), FVector(1, 0, 0), FVector(0, 1, 0), Half.X, Z0, Z1, Spacing, RowGap);
		Windows(Base - FVector(0, Half.Y, 0), FVector(1, 0, 0), FVector(0, -1, 0), Half.X, Z0, Z1, Spacing, RowGap);
	};
	// Spiked battlements along a wall top from A to B (meters, at height Z).
	auto Battlements = [&](const FVector& A, const FVector& B, double Thick)
	{
		const FVector D = (B - A).GetSafeNormal2D();
		const FVector Side(-D.Y, D.X, 0.0);
		const double Len = FVector::Dist2D(A, B);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
		for (double S = 3.0; S < Len - 2.0; S += 6.5)
		{
			for (int32 E = -1; E <= 1; E += 2)
			{
				const FVector P = A + D * S + Side * (E * (Thick * 0.5 - 1.0));
				Rock.Box(P + FVector(0, 0, 2.5), FVector(1.6, 1.0, 2.5), Yaw, Trim);
				if (E == -1 && FMath::Fmod(S, 13.0) < 6.5)
				{
					// Iron spikes leaning out over the outside face.
					Rock.Prism(P + FVector(0, 0, 5.0), 0.7, 0.0, 7.0, 4, Blood);
				}
			}
		}
	};

	// ---- Curtain wall and its towers (octagon, a flat side faces the gate, -X).
	TArray<FVector> TowerAt;
	for (int32 K = 0; K < 8; ++K)
	{
		const double A = FMath::DegreesToRadians(22.5 + 45.0 * K);
		TowerAt.Add(FVector(FMath::Cos(A) * WallR, FMath::Sin(A) * WallR, 0.0));
	}
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector A = TowerAt[K], B = TowerAt[(K + 1) % 8];
		const FVector Mid = (A + B) * 0.5;
		const FVector D = (B - A).GetSafeNormal2D();
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
		const double Len = FVector::Dist2D(A, B) - TowerR * 1.4;
		const bool bGateSide = Mid.X < -WallR * 0.8;
		if (bGateSide)
		{
			// Split around the gate, with a heavy lintel and portcullis above it.
			const double Piece = (Len * 0.5 - GateHalfW);
			for (int32 E = -1; E <= 1; E += 2)
			{
				const FVector PC = Mid + D * (E * (GateHalfW + Piece * 0.5));
				Rock.Box(L(PC.X, PC.Y, WallH * 0.5), FVector(Piece * 0.5, WallThick * 0.5, WallH * 0.5), Yaw, Basalt);
			}
			Rock.Box(L(Mid.X, Mid.Y, (GateH + WallH) * 0.5 + 4.0), FVector(GateHalfW + 2.0, WallThick * 0.5 + 1.5, (WallH - GateH) * 0.5 + 4.0), Yaw, Trim);
			// Raised portcullis teeth glowing at the tips.
			for (double S = -GateHalfW + 2.0; S <= GateHalfW - 2.0; S += 3.0)
			{
				const FVector P = Mid + D * S + FVector(-WallThick * 0.5 - 0.5, 0, 0);
				Rock.Box(L(P.X, P.Y, GateH + 2.0), FVector(0.5, 0.5, 4.0), Yaw, Trim);
				Glow.Prism(L(P.X, P.Y, GateH - 4.0), 0.6, 0.0, -2.5, 4, Ember, false);
			}
			// Gatehouse towers flanking the opening, flat-topped with fires.
			for (int32 E = -1; E <= 1; E += 2)
			{
				const FVector GT = Mid + D * (E * (GateHalfW + 9.0)) + FVector(-8.0, 0, 0);
				Rock.Prism(L(GT.X, GT.Y, 0.0), 11.0, 9.5, 74.0, 8, Basalt, true, 22.5f);
				Rock.Prism(L(GT.X, GT.Y, 74.0), 12.5, 12.5, 6.0, 8, Trim, true, 22.5f);
				for (int32 S = 0; S < 8; ++S)
				{
					const double SA = FMath::DegreesToRadians(45.0 * S);
					Rock.Prism(L(GT.X + FMath::Cos(SA) * 11.0, GT.Y + FMath::Sin(SA) * 11.0, 80.0), 1.2, 0.0, 6.0, 4, Blood);
				}
				FireSpots.Add(L(GT.X, GT.Y, 80.0));
				Windows(L(GT.X - 10.0, GT.Y, 0.0), FVector(0, 1, 0), FVector(-1, 0, 0), 3.0, 20.0, 64.0, 4.0, 14.0);
			}
			Gate = L(Mid.X - 30.0, Mid.Y, 0.0);
		}
		else
		{
			Rock.Box(L(Mid.X, Mid.Y, WallH * 0.5), FVector(Len * 0.5, WallThick * 0.5, WallH * 0.5), Yaw, Basalt);
		}
		// Blood-red band under the battlements.
		Rock.Box(L(Mid.X, Mid.Y, WallH - 3.0), FVector(Len * 0.5, WallThick * 0.5 + 0.6, 1.2), Yaw, Blood);
		Battlements(L(A.X, A.Y, WallH) + D * TowerR * 0.7, L(B.X, B.Y, WallH) - D * TowerR * 0.7, WallThick);
	}
	for (int32 K = 0; K < 8; ++K)
	{
		const FVector T = TowerAt[K];
		const double H = TowerH + (K % 2) * 18.0;
		Rock.Prism(L(T.X, T.Y, 0.0), TowerR, TowerR * 0.88, H, 8, Basalt, true, 22.5f);
		Rock.Prism(L(T.X, T.Y, H), TowerR + 3.0, TowerR + 3.0, 7.0, 8, Trim, true, 22.5f); // overhanging top
		Rock.Prism(L(T.X, T.Y, H - 8.0), TowerR * 0.9, TowerR + 3.0, 8.0, 8, Trim, false, 22.5f);
		if (K % 2 == 0)
		{
			// Needle roof with a glowing ember tip.
			Rock.Prism(L(T.X, T.Y, H + 7.0), TowerR + 1.5, 0.0, 70.0, 8, Mix(Basalt, Blood, 0.3f), true, 22.5f);
			Glow.Prism(L(T.X, T.Y, H + 70.0), 1.4, 0.0, 9.0, 4, EyeRed);
		}
		else
		{
			// Flat top with a roaring fire and spiked crown.
			for (int32 S = 0; S < 8; ++S)
			{
				const double SA = FMath::DegreesToRadians(22.5 + 45.0 * S);
				Rock.Prism(L(T.X + FMath::Cos(SA) * (TowerR + 1.5), T.Y + FMath::Sin(SA) * (TowerR + 1.5), H + 7.0), 1.6, 0.0, 9.0, 4, Blood);
			}
			FireSpots.Add(L(T.X, T.Y, H + 7.0));
		}
		// Window slits facing outward.
		const FVector Out = FVector(T.X, T.Y, 0.0).GetSafeNormal();
		const FVector Along(-Out.Y, Out.X, 0.0);
		Windows(FVector(O.X, O.Y, 0.0) + T + Out * (TowerR * 0.9), Along, Out, 3.0, 25.0, H - 15.0, 4.0, 16.0);
	}

	// ---- The keep: three stepped tiers.
	const FVector T1(KeepX, 0.0, 60.0), T1H(70.0, 55.0, 60.0);
	const FVector T2(KeepX + 5.0, 0.0, 120.0 + 45.0), T2H(50.0, 40.0, 45.0);
	const FVector T3(KeepX + 8.0, 0.0, 210.0 + 35.0), T3H(30.0, 24.0, 35.0);
	BoxWithWindows(L(T1.X, T1.Y, T1.Z), T1H, 10.0, 18.0, Basalt);
	BoxWithWindows(L(T2.X, T2.Y, T2.Z), T2H, 9.0, 16.0, Basalt);
	BoxWithWindows(L(T3.X, T3.Y, T3.Z), T3H, 8.0, 14.0, Mix(Basalt, Blood, 0.15f));
	// Battlements around each tier's roof.
	for (const TPair<FVector, FVector>& Tier : { TPair<FVector, FVector>(T1, T1H), TPair<FVector, FVector>(T2, T2H) })
	{
		const FVector C = Tier.Key, H = Tier.Value;
		const double Z = C.Z + H.Z;
		const FVector Corners[4] = { L(C.X - H.X, C.Y - H.Y, Z), L(C.X + H.X, C.Y - H.Y, Z), L(C.X + H.X, C.Y + H.Y, Z), L(C.X - H.X, C.Y + H.Y, Z) };
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector A = Corners[K], B = Corners[(K + 1) % 4];
			const FVector Inward = (FVector(O.X + C.X, O.Y + C.Y, Z) - (A + B) * 0.5).GetSafeNormal2D();
			Battlements(A + Inward * 2.0, B + Inward * 2.0, 4.0);
		}
	}
	// Corner towers on the first and second tiers.
	for (int32 SX = -1; SX <= 1; SX += 2)
	{
		for (int32 SY = -1; SY <= 1; SY += 2)
		{
			const FVector A = L(T1.X + SX * (T1H.X - 6.0), SY * (T1H.Y - 6.0), 0.0);
			Rock.Prism(A, 13.0, 11.0, 175.0, 8, Basalt, true, 22.5f);
			Rock.Prism(A + FVector(0, 0, 175.0), 14.0, 0.0, 65.0, 8, Mix(Basalt, Blood, 0.3f), true, 22.5f);
			Glow.Prism(A + FVector(0, 0, 237.0), 1.2, 0.0, 8.0, 4, EyeRed);
			const FVector B = L(T2.X + SX * (T2H.X - 4.0), SY * (T2H.Y - 4.0), 210.0);
			Rock.Prism(B, 8.0, 7.0, 45.0, 8, Basalt, true, 22.5f);
			Rock.Prism(B + FVector(0, 0, 45.0), 9.0, 0.0, 48.0, 8, Mix(Basalt, Blood, 0.3f), true, 22.5f);
		}
	}
	// Central spire: a black needle that nearly touches the cavern roof.
	const FVector SpireBase = L(T3.X, T3.Y, T3.Z + T3H.Z);
	Rock.Prism(SpireBase, 16.0, 13.0, 70.0, 8, Basalt, true, 22.5f);
	Rock.Prism(SpireBase + FVector(0, 0, 70.0), 17.5, 17.5, 5.0, 8, Trim, true, 22.5f);
	Rock.Prism(SpireBase + FVector(0, 0, 75.0), 16.0, 0.0, 135.0, 8, Mix(Basalt, Blood, 0.35f), true, 22.5f);
	Windows(SpireBase + FVector(-14.5, 0, 0), FVector(0, 1, 0), FVector(-1, 0, 0), 4.0, SpireBase.Z - O.Z + 8.0, SpireBase.Z - O.Z + 60.0, 4.0, 12.0);
	Glow.Prism(SpireBase + FVector(0, 0, 205.0), 2.0, 0.0, 14.0, 4, EyeRed);
	// Needle spires rising from the first tier's roof.
	for (int32 K = 0; K < 10; ++K)
	{
		const double A = 2.0 * PI * K / 10.0;
		const FVector P = L(T1.X + FMath::Cos(A) * 60.0, FMath::Sin(A) * 46.0, 120.0);
		if (FMath::Abs(P.X - O.X - T2.X) < T2H.X + 2.0 && FMath::Abs(P.Y - O.Y) < T2H.Y + 2.0)
		{
			continue;
		}
		Rock.Prism(P, 3.5, 0.0, 45.0 + 20.0 * (K % 3), 6, Mix(Basalt, Blood, 0.25f));
	}

	// The great burning eye: a round window high on the keep's front, toward the gate.
	{
		const FVector EyeC = L(T2.X - T2H.X - 0.6, 0.0, T2.Z + 10.0);
		Rock.Ring(EyeC + FVector(-0.4, 0, 0), FVector(0, 1, 0), FVector(0, 0, 1), 15.0, 20.0, 2.5, 32, Trim);
		Glow.Ring(EyeC, FVector(0, 1, 0), FVector(0, 0, 1), 0.0, 15.0, 0.8, 32, EyeRed);
		// Slit pupil.
		Rock.Box(EyeC + FVector(-0.9, 0, 0), FVector(0.3, 2.2, 12.0), 0.f, Trim);
	}
	// The keep door: a tall glowing archway facing the gate.
	{
		const double DX = O.X + T1.X - T1H.X - 0.5;
		const FVector A(DX, O.Y - 9.0, O.Z), B(DX, O.Y + 9.0, O.Z), C(DX, O.Y + 9.0, O.Z + 28.0), D(DX, O.Y - 9.0, O.Z + 28.0);
		Glow.Quad(A, B, C, D, Col(1.0f, 0.3f, 0.05f, 1.0f), FVector(-1, 0, 0));
		Glow.Triangle(D, C, FVector(DX, O.Y, O.Z + 38.0), Col(1.0f, 0.3f, 0.05f, 1.0f), FVector(-1, 0, 0));
		Rock.Box(FVector(DX - 2.0, O.Y - 11.0, O.Z + 20.0), FVector(2.0, 2.0, 20.0), 0.f, Trim);
		Rock.Box(FVector(DX - 2.0, O.Y + 11.0, O.Z + 20.0), FVector(2.0, 2.0, 20.0), 0.f, Trim);
		// Steps up to it.
		for (int32 S = 0; S < 4; ++S)
		{
			Rock.Box(FVector(DX - 6.0 - S * 3.0, O.Y, O.Z + 0.5 - S * 0.25), FVector(3.0 + S * 3.0, 14.0, 0.5), 0.f, Trim);
		}
		KeepDoor = FVector(DX - 45.0, O.Y, O.Z);
	}
	// Lava pours from the second tier down the keep's flanks.
	for (int32 E = -1; E <= 1; E += 2)
	{
		for (int32 F = 0; F < 2; ++F)
		{
			const double X0 = O.X + KeepX - 30.0 + F * 50.0, X1 = X0 + 14.0;
			const double Y = O.Y + E * (T1H.Y + 0.7);
			Lava.Quad(FVector(X0, Y, O.Z), FVector(X1, Y, O.Z), FVector(X1, Y, O.Z + 120.0), FVector(X0, Y, O.Z + 120.0), FColor::White, FVector(0, E, 0));
			// Spill pool at the bottom.
			Lava.Quad(FVector(X0 - 4.0, Y, O.Z + 0.3), FVector(X1 + 4.0, Y, O.Z + 0.3), FVector(X1 + 8.0, Y + E * 16.0, O.Z + 0.3), FVector(X0 - 8.0, Y + E * 16.0, O.Z + 0.3), FColor::White, FVector::UpVector);
		}
	}

	// Scale the whole castle up around its center.
	auto Sc = [&O](const FVector& V) { return O + (V - O) * CastleScale; };
	for (procmesh::FSection* Sec : { &Rock, &Glow, &Lava })
	{
		for (FVector& V : Sec->Verts)
		{
			V = Sc(V);
		}
	}
	for (FVector& F : FireSpots)
	{
		F = Sc(F);
	}
	Gate = Sc(Gate);
	KeepDoor = Sc(KeepDoor);

	Rock.Commit(Mesh, 0, true);
	Glow.Commit(Mesh, 1, false);
	Lava.Commit(Mesh, 2, false);
	if (UMaterialInterface* M = snowman_underworld::CaveMaterial())
	{
		Mesh->SetMaterial(0, M);
		Mesh->SetMaterial(1, M);
	}
	if (UMaterialInterface* LM = snowman_underworld::LavaMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(LM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(3.2f, 0.7f, 0.07f));
		Mesh->SetMaterial(2, MID);
	}

	// Fires: a flickering flame cone and an orange light on each fire spot.
	float Boost = 2.f; // -HellLight=N overrides (2 looked right on the PC)
	FParse::Value(FCommandLine::Get(), TEXT("HellLight="), Boost);
	if (UMaterialInterface* GM = snowman_underworld::GlowSolidMaterial())
	{
		UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(GM, this);
		MID->SetVectorParameterValue(TEXT("Color"), FLinearColor(4.f, 1.1f, 0.12f));
		Flames->SetMaterial(0, MID);
	}
	auto AddLight = [this](const FVector& AtM, const FLinearColor& Color, float Candelas, float RadiusM)
	{
		UPointLightComponent* Light = NewObject<UPointLightComponent>(this);
		Light->SetupAttachment(Mesh);
		Light->RegisterComponent();
		Light->SetWorldLocation(AtM * 100.0);
		Light->SetLightColor(Color);
		Light->SetIntensityUnits(ELightUnits::Candelas);
		Light->SetIntensity(Candelas);
		Light->SetAttenuationRadius(RadiusM * 100.f);
		Light->SetCastShadows(false);
		return Light;
	};
	for (const FVector& F : FireSpots)
	{
		// Engine cone: 1 m wide and tall, pivot at its middle.
		const FTransform T(FRotator::ZeroRotator, (F + FVector(0, 0, 7.0 * CastleScale)) * 100.0, FVector(9.0, 9.0, 14.0) * CastleScale);
		FlameBase.Add(T);
		FireLights.Add(AddLight(F + FVector(0, 0, 14.0 * CastleScale), FLinearColor(1.f, 0.42f, 0.1f), 900.f * Boost, 220.f));
		FireBaseIntensity.Add(900.f * Boost);
	}
	Flames->AddInstances(FlameBase, false, true);

	// Up-lights from the lava moat and the bailey so the walls and keep read
	// against the dark from far away.
	for (int32 K = 0; K < 10; ++K)
	{
		const double A = 2.0 * PI * K / 10.0;
		AddLight(Sc(O + FVector(FMath::Cos(A) * 260.0, FMath::Sin(A) * 260.0, 4.0)), FLinearColor(1.f, 0.3f, 0.06f), 4000.f * Boost, 650.f);
	}
	AddLight(Sc(L(-60.0, 0.0, 30.0)), FLinearColor(1.f, 0.35f, 0.08f), 5000.f * Boost, 480.f);
	AddLight(Sc(L(KeepX, 0.0, 330.0)), FLinearColor(1.f, 0.15f, 0.05f), 6000.f * Boost, 800.f);
	UE_LOG(LogSnowmanWorld, Log, TEXT("Hell castle built at (%.0f, %.0f) m: %d rock tris, %d window tris, %d fires"),
		CX, CY, Rock.Tris.Num() / 3, Glow.Tris.Num() / 3, FireSpots.Num());
}

void ASnowmanHellCastle::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Clock += DeltaSeconds;
	// Flicker the fires (cheap enough to do every frame: a dozen instances).
	for (int32 I = 0; I < FlameBase.Num(); ++I)
	{
		const float N = 0.82f + 0.18f * FMath::Sin(Clock * 9.f + I * 1.7f) * FMath::Sin(Clock * 5.3f + I);
		FTransform T = FlameBase[I];
		T.SetScale3D(FlameBase[I].GetScale3D() * FVector(1.f, 1.f, N * 1.15f));
		Flames->UpdateInstanceTransform(I, T, true, I == FlameBase.Num() - 1, true);
		if (FireLights.IsValidIndex(I) && FireLights[I])
		{
			FireLights[I]->SetIntensity(FireBaseIntensity[I] * N);
		}
	}
}

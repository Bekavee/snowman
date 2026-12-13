#include "SnowmanHellRuins.h"

#include "CaveLayout.h"
#include "LootChest.h"
#include "ProcMeshKit.h"
#include "SnowmanTerrain.h"
#include "TerrainGen.h"
#include "UnderworldMaterials.h"

#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "ProceduralMeshComponent.h"

using procmesh::Col;
using procmesh::Mix;
using terrain::CaveLayout;

namespace
{
const FColor Stone = Col(0.20f, 0.15f, 0.13f);
const FColor DarkStone = Col(0.12f, 0.09f, 0.08f);
const FColor Scorched = Col(0.30f, 0.12f, 0.07f);
const FColor Rune = Col(1.0f, 0.35f, 0.06f, 1.0f);
} // namespace

ASnowmanHellRuins::ASnowmanHellRuins()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UProceduralMeshComponent>(TEXT("Ruins"));
	Mesh->bUseAsyncCooking = false;
	Mesh->bUseComplexAsSimpleCollision = true;
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	RootComponent = Mesh;
}

void ASnowmanHellRuins::Build(const terrain::Generator& Gen, const terrain::CaveLayout& Cave)
{
	procmesh::FSection Rock, Glow;
	FRandomStream Rng(31337);
	struct FChestSpot { FVector At; float Yaw; EChestKind Kind; };
	TArray<FChestSpot> Chests;
	auto Floor = [&Cave](double X, double Y) { return Cave.CavernFloor(X, Y); };
	auto Shade = [&Rng](const FColor& C) { return Mix(C, Rng.FRand() < 0.5f ? FColor::Black : Scorched, Rng.FRandRange(0.f, 0.35f)); };

	// ---- Ruined bridges over the gaps in the causeway. The middle lane always
	// holds; the edges have crumbled away and their blocks lie in the lava.
	const double Flat = CaveLayout::FloorBase + 7.0; // causeway top
	for (int32 B = 0; B < CaveLayout::NumBreaks; ++B)
	{
		const double BX = Cave.BreakX(B);
		const double CY = Cave.ArrivalY() + Cave.CausewayBend(BX);
		const double X0 = BX - CaveLayout::BreakHalf - 8.0, X1 = BX + CaveLayout::BreakHalf + 8.0;
		constexpr double Tile = 4.0;
		const double HalfW = FMath::Min(Cave.CausewayHalfW(BX) + 4.0, CaveLayout::CauseHalfW);
		// The surviving lane wanders a little across the span.
		const double LaneShift = Rng.FRandRange(-4.f, 4.f);
		for (double X = X0; X < X1; X += Tile)
		{
			for (double Y = -HalfW + Tile * 0.5; Y < HalfW; Y += Tile)
			{
				const bool bLane = FMath::Abs(Y - LaneShift) < 4.5;
				const bool bOverGap = FMath::Abs(X + Tile * 0.5 - BX) < CaveLayout::BreakHalf + 1.0;
				const float Keep = bLane ? 1.f : (bOverGap ? 0.22f : 0.6f) - float(FMath::Abs(Y) / HalfW) * 0.3f;
				if (Rng.FRand() > Keep)
				{
					// Fallen into the lava below.
					if (bOverGap && Rng.FRand() < 0.6f)
					{
						Rock.Box(FVector(X + Tile * 0.5 + Rng.FRandRange(-3.f, 3.f), CY + Y + Rng.FRandRange(-3.f, 3.f), CaveLayout::LavaLevel + Rng.FRandRange(-0.5f, 1.2f)),
							FVector(Tile * 0.45, Tile * 0.4, 1.3), Rng.FRandRange(0.f, 360.f), Shade(DarkStone));
					}
					continue;
				}
				const double Sag = bOverGap ? Rng.FRandRange(0.f, 0.35f) : 0.0;
				Rock.Box(FVector(X + Tile * 0.5, CY + Y, Flat - 1.2 - Sag), FVector(Tile * 0.5 - 0.05, Tile * 0.5 - 0.05, 1.25), Rng.FRandRange(-1.5f, 1.5f), Shade(Stone), true);
				// Parapet stubs along whatever outer edge survived.
				if (FMath::Abs(Y) > HalfW - Tile && Rng.FRand() < 0.7f)
				{
					const double H = Rng.FRandRange(0.6f, 2.8f);
					Rock.Box(FVector(X + Tile * 0.5, CY + Y + FMath::Sign(Y) * 1.4, Flat + H * 0.5), FVector(Tile * 0.5 - 0.2, 0.6, H * 0.5), 0.f, Shade(DarkStone));
				}
			}
		}
		// Arched piers on both sides of the gap.
		for (int32 E = -1; E <= 1; E += 2)
		{
			const double PX = BX + E * (CaveLayout::BreakHalf + 1.5);
			for (double Y = -HalfW + 6.0; Y <= HalfW - 6.0; Y += 12.0)
			{
				Rock.Box(FVector(PX, CY + Y, (Flat - 2.4 + CaveLayout::LavaLevel - 6.0) * 0.5), FVector(2.2, 2.6, (Flat - 2.4 - CaveLayout::LavaLevel + 6.0) * 0.5), 0.f, Shade(DarkStone));
			}
		}
		// Glowing cracks across the deck.
		for (int32 K = 0; K < 6; ++K)
		{
			const FVector C(BX + Rng.FRandRange(-12.f, 12.f), CY + Rng.FRandRange(-6.f, 6.f), Flat + 0.06);
			const float A = Rng.FRandRange(0.f, 6.28f);
			const FVector D(FMath::Cos(A) * 2.5, FMath::Sin(A) * 2.5, 0.0), W(-D.Y * 0.06, D.X * 0.06, 0.0);
			Glow.Quad(C - D - W, C + D - W, C + D + W, C - D + W, Rune, FVector::UpVector);
		}
	}

	// ---- Rubble, toppled pillars and sunken slabs all along the causeway.
	for (double X = Cave.ArrivalX() + 140.0; X < Cave.CastleX() - CaveLayout::MoatOuter; X += 16.0)
	{
		if (Cave.NearBreak(X, 4.0))
		{
			continue;
		}
		const double CY = Cave.ArrivalY() + Cave.CausewayBend(X);
		const double W = Cave.CausewayHalfW(X);
		const int32 Count = Rng.RandRange(0, 3);
		for (int32 K = 0; K < Count; ++K)
		{
			const double Y = CY + Rng.FRandRange(0.45f, 0.95f) * W * (Rng.FRand() < 0.5f ? -1.0 : 1.0);
			const double Sz = Rng.FRandRange(0.6f, 2.2f);
			Rock.Box(FVector(X + Rng.FRandRange(-6.f, 6.f), Y, Flat + Sz * 0.4), FVector(Sz, Sz * 0.8, Sz * 0.6), Rng.FRandRange(0.f, 360.f), Shade(DarkStone));
		}
		if (Rng.FRand() < 0.18f)
		{
			// A broken pillar stump at the edge, its top half lying beside it.
			const double Y = CY + (W - 3.0) * (Rng.FRand() < 0.5f ? -1.0 : 1.0);
			const double H = Rng.FRandRange(2.f, 7.f);
			Rock.Prism(FVector(X, Y, Flat - 0.2), 1.4, 1.3, H, 8, Shade(Stone), true);
			Rock.Box(FVector(X + 4.0, Y - FMath::Sign(Y - CY) * 3.0, Flat + 1.1), FVector(4.0, 1.2, 1.1), Rng.FRandRange(-40.f, 40.f), Shade(Stone));
		}
		if (Rng.FRand() < 0.12f)
		{
			// A cracked, sunken slab with lava glowing through the crack.
			const FVector C(X, CY + Rng.FRandRange(-8.f, 8.f), Flat - 0.35);
			Rock.Box(C, FVector(3.5, 2.5, 0.4), Rng.FRandRange(0.f, 360.f), Shade(Scorched));
			Glow.Quad(C + FVector(-3.0, -0.15, 0.42), C + FVector(3.0, -0.15, 0.42), C + FVector(3.0, 0.15, 0.42), C + FVector(-3.0, 0.15, 0.42), Rune, FVector::UpVector);
		}
	}

	// ---- Ruin sites across the cavern.
	auto Usable = [&](double X, double Y, double Margin)
	{
		const double Z = Floor(X, Y);
		return Z > CaveLayout::LavaLevel + 2.0 && !Cave.OnCauseway(X, Y, Margin)
			&& FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.CastleX(), Cave.CastleY())) > CaveLayout::MoatOuter + 40.0
			&& FVector2D::Distance(FVector2D(X, Y), FVector2D(Cave.ArrivalX(), Cave.ArrivalY())) > 90.0
			&& Cave.CavernCeiling(X, Y) - Z > 50.0;
	};
	const double Span = CaveLayout::HalfSize - 250.0;
	int32 Sites = 0;
	for (int32 Try = 0; Try < 3000 && Sites < 75; ++Try)
	{
		double X, Y;
		if (Sites < 12)
		{
			// Some right off the causeway (the side away from the lava river).
			X = Rng.FRandRange(Cave.ArrivalX() + 120.0, Cave.CastleX() - CaveLayout::CastleR);
			Y = Cave.ArrivalY() + Cave.CausewayBend(X) - Rng.FRandRange(55.f, 110.f);
		}
		else
		{
			X = Cave.CenterX + Rng.FRandRange(-Span, Span);
			Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		}
		if (!Usable(X, Y, 25.0) || !Usable(X + 12.0, Y, 25.0) || !Usable(X - 12.0, Y, 25.0) || !Usable(X, Y + 12.0, 25.0) || !Usable(X, Y - 12.0, 25.0))
		{
			continue;
		}
		const double Z = Floor(X, Y);
		const float Yaw = Rng.FRandRange(0.f, 360.f);
		const FVector Fwd(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.0);
		const FVector Side(-Fwd.Y, Fwd.X, 0.0);
		const FVector Base(X, Y, Z - 0.5);
		switch (Rng.RandRange(0, 3))
		{
		case 0: // Broken colonnade with a fallen column.
		{
			const int32 N = Rng.RandRange(4, 7);
			for (int32 I = 0; I < N; ++I)
			{
				for (int32 E = -1; E <= 1; E += 2)
				{
					const FVector P = Base + Fwd * (I - N * 0.5) * 9.0 + Side * (E * 6.0);
					const bool bWhole = Rng.FRand() < 0.35f;
					const double H = bWhole ? 15.0 : Rng.FRandRange(2.f, 11.f);
					Rock.Box(P + FVector(0, 0, 0.6), FVector(2.0, 2.0, 0.6), Yaw, Shade(DarkStone));
					Rock.Prism(P + FVector(0, 0, 1.2), 1.3, 1.2, H, 8, Shade(Stone), true);
					if (bWhole)
					{
						Rock.Box(P + FVector(0, 0, H + 1.9), FVector(1.9, 1.9, 0.7), Yaw, Shade(DarkStone));
					}
				}
			}
			Rock.Box(Base + Side * 14.0 + FVector(0, 0, 1.3), FVector(6.5, 1.2, 1.2), Yaw + Rng.FRandRange(-30.f, 30.f), Shade(Stone));
			if (Rng.FRand() < 0.35f)
			{
				Chests.Add({ Base + FVector(0, 0, 0.5) + Fwd * (N * 0.5 * 9.0 - 4.0), Yaw + 180.f, EChestKind::Wooden });
			}
			break;
		}
		case 1: // Crumbling walls around a hidden corner.
		{
			for (int32 Wall = 0; Wall < 2; ++Wall)
			{
				const FVector Dir = Wall == 0 ? Fwd : Side;
				const double Len = Rng.FRandRange(16.f, 26.f);
				for (double S = 0.0; S < Len; S += 3.0)
				{
					if (Wall == 0 && S > Len * 0.4 && S < Len * 0.4 + 4.0)
					{
						continue; // doorway
					}
					const double H = FMath::Max(1.0, 9.0 - S * Rng.FRandRange(0.f, 0.4f) + Rng.FRandRange(-2.f, 1.f));
					const FVector P = Base + Dir * (S + 1.5);
					Rock.Box(P + FVector(0, 0, H * 0.5), FVector(1.5, 1.1, H * 0.5), FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X)), Shade(Stone));
				}
			}
			// Rubble.
			for (int32 K = 0; K < 6; ++K)
			{
				const FVector P = Base + Fwd * Rng.FRandRange(-6.f, 18.f) + Side * Rng.FRandRange(-6.f, 18.f);
				const double S = Rng.FRandRange(0.5f, 1.4f);
				Rock.Box(P + FVector(0, 0, S * 0.5), FVector(S, S * 0.8, S * 0.6), Rng.FRandRange(0.f, 360.f), Shade(DarkStone));
			}
			Chests.Add({ Base + FVector(0, 0, 0.5) + (Fwd + Side) * 3.5, Yaw + 225.f, Rng.FRand() < 0.6f ? EChestKind::Gilded : EChestKind::Wooden });
			break;
		}
		case 2: // Collapsed gateway: two pillars and half a lintel.
		{
			for (int32 E = -1; E <= 1; E += 2)
			{
				const FVector P = Base + Side * (E * 7.0);
				const double H = E < 0 ? 18.0 : Rng.FRandRange(6.f, 12.f);
				Rock.Box(P + FVector(0, 0, H * 0.5), FVector(2.2, 2.2, H * 0.5), Yaw, Shade(Stone));
				Glow.Box(P + FVector(0, 0, H * 0.55) - Fwd * 2.25, FVector(0.08, 0.5, 2.0), Yaw, Rune);
			}
			Rock.Box(Base - Side * 3.0 + FVector(0, 0, 19.5), FVector(2.4, 7.0, 1.5), Yaw, Shade(DarkStone));
			Rock.Box(Base + Side * 6.0 + Fwd * 5.0 + FVector(0, 0, 1.4), FVector(2.4, 6.0, 1.4), Yaw + 70.f, Shade(DarkStone));
			break;
		}
		default: // Rune obelisk, cracked and leaning on its plinth.
		{
			Rock.Box(Base + FVector(0, 0, 1.0), FVector(5.0, 5.0, 1.0), Yaw, Shade(DarkStone));
			const double H = Rng.FRandRange(14.f, 26.f);
			Rock.Prism(Base + FVector(0, 0, 2.0), 2.4, 1.0, H, 4, Shade(Stone), true, Yaw);
			Rock.Prism(Base + FVector(0, 0, 2.0 + H), 1.0, 0.0, 3.0, 4, Shade(Stone), true, Yaw);
			for (double Z2 = 4.0; Z2 < H - 2.0; Z2 += 3.0)
			{
				const double R = FMath::Lerp(2.4, 1.0, (Z2 - 2.0) / H) + 0.05;
				for (int32 Face = 0; Face < 4; ++Face)
				{
					const double A = FMath::DegreesToRadians(Yaw + 45.0 + Face * 90.0);
					const FVector N(FMath::Cos(A), FMath::Sin(A), 0.0);
					const FVector P = Base + N * R * 0.71 + FVector(0, 0, Z2);
					const FVector T(-N.Y * 0.35, N.X * 0.35, 0.0);
					Glow.Quad(P - T - FVector(0, 0, 0.8), P + T - FVector(0, 0, 0.8), P + T + FVector(0, 0, 0.8), P - T + FVector(0, 0, 0.8), Rune, N);
				}
			}
			break;
		}
		}
		++Sites;
	}

	// ---- Half-fallen bridges over lava rivers and pools elsewhere.
	int32 Bridges = 0;
	for (int32 Try = 0; Try < 4000 && Bridges < 10; ++Try)
	{
		const double X = Cave.CenterX + Rng.FRandRange(-Span, Span), Y = Cave.CenterY + Rng.FRandRange(-Span, Span);
		if (!Usable(X, Y, 40.0))
		{
			continue;
		}
		const float Ang = Rng.FRandRange(0.f, 6.2831853f);
		const FVector D(FMath::Cos(Ang), FMath::Sin(Ang), 0.0);
		// Walk until the lava starts, then until dry rock again.
		double LavaIn = -1.0, LavaOut = -1.0;
		for (double S = 2.0; S < 110.0; S += 2.0)
		{
			const bool bLava = Floor(X + D.X * S, Y + D.Y * S) < CaveLayout::LavaLevel;
			if (bLava && LavaIn < 0.0) LavaIn = S;
			if (!bLava && LavaIn > 0.0) { LavaOut = S; break; }
		}
		if (LavaIn < 0.0 || LavaOut < 0.0 || LavaOut - LavaIn < 18.0 || LavaIn > 40.0
			|| !Usable(X + D.X * (LavaOut + 4.0), Y + D.Y * (LavaOut + 4.0), 40.0))
		{
			continue;
		}
		const FVector A(X + D.X * (LavaIn - 6.0), Y + D.Y * (LavaIn - 6.0), 0.0);
		const FVector B(X + D.X * (LavaOut + 6.0), Y + D.Y * (LavaOut + 6.0), 0.0);
		const double DeckZ = FMath::Max(Floor(A.X, A.Y), Floor(B.X, B.Y)) + 2.0;
		const double Len = FVector::Dist2D(A, B);
		const float Yaw = FMath::RadiansToDegrees(Ang);
		// The middle has fallen in: each side ends in a jagged stub.
		const double Gap0 = Len * Rng.FRandRange(0.35f, 0.5f), Gap1 = Gap0 + Rng.FRandRange(5.f, 9.f);
		for (double S = 0.0; S < Len; S += 3.0)
		{
			if (S > Gap0 && S < Gap1)
			{
				Rock.Box(A + D * S + FVector(Rng.FRandRange(-2.f, 2.f), Rng.FRandRange(-2.f, 2.f), CaveLayout::LavaLevel + 0.5), FVector(1.5, 2.5, 1.0), Yaw + Rng.FRandRange(-40.f, 40.f), Shade(DarkStone));
				continue;
			}
			const double Jag = (FMath::Abs(S - Gap0) < 4.0 || FMath::Abs(S - Gap1) < 4.0) ? Rng.FRandRange(-0.6f, 0.f) : 0.0;
			Rock.Box(A + D * (S + 1.5) + FVector(0, 0, DeckZ - 0.8 + Jag), FVector(1.5, 3.2 + Jag, 0.8), Yaw, Shade(Stone), true);
			Rock.Box(A + D * (S + 1.5) + FVector(0, 0, DeckZ + 0.6) + FVector(-D.Y, D.X, 0.0) * 3.0, FVector(1.5, 0.35, 0.6), Yaw, Shade(DarkStone));
			if (FMath::Fmod(S, 12.0) < 3.0)
			{
				Rock.Box(A + D * (S + 1.5) + FVector(0, 0, (DeckZ - 1.6 + CaveLayout::LavaLevel - 4.0) * 0.5), FVector(1.4, 2.2, (DeckZ - 1.6 - CaveLayout::LavaLevel + 4.0) * 0.5), Yaw, Shade(DarkStone));
			}
		}
		// A reward for whoever dares the far stub.
		if (Bridges % 2 == 0)
		{
			Chests.Add({ A + D * (Gap0 - 2.0) + FVector(0, 0, DeckZ), Yaw + 180.f, EChestKind::Gilded });
		}
		++Bridges;
	}

	Rock.Commit(Mesh, 0, true);
	Glow.Commit(Mesh, 1, false);
	if (UMaterialInterface* M = snowman_underworld::CaveMaterial())
	{
		Mesh->SetMaterial(0, M);
		Mesh->SetMaterial(1, M);
	}

	// ---- Hidden chests.
	int32 Placed = 0;
	for (const FChestSpot& C : Chests)
	{
		const FVector At = C.At * 100.0 + FVector(0, 0, 5.0);
		const FTransform T(FRotator(0.f, C.Yaw, 0.f), At);
		if (ALootChest* Chest = GetWorld()->SpawnActorDeferred<ALootChest>(ALootChest::StaticClass(), T))
		{
			Chest->SetKind(C.Kind);
			Chest->FinishSpawning(T);
			++Placed;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Hell ruins: %d sites, %d broken bridges, %d causeway bridges, %d hidden chests"), Sites, Bridges, CaveLayout::NumBreaks, Placed);
}

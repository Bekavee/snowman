#include "CaveLayout.h"

#include <algorithm>
#include <cmath>

namespace terrain
{
namespace
{
double Smooth(double E0, double E1, double V)
{
	double T = (V - E0) / (E1 - E0);
	T = T < 0.0 ? 0.0 : (T > 1.0 ? 1.0 : T);
	return T * T * (3.0 - 2.0 * T);
}
} // namespace

CaveLayout::CaveLayout(const Generator& InGen)
	: Gen(InGen)
{
	// Find flat open ground 500-1600 m from the start for a free-standing rocky
	// outcrop: the cave and its rock are built as their own mesh, so nothing is
	// cut out of the terrain. The mouth faces back toward the start camp.
	double BestScore = 1e18, EX = 900.0, EY = 0.0, BestTop = 0.0;
	const double Pi = 3.14159265358979323846;
	for (int A = 0; A < 144; ++A)
	{
		const double Ang = A * 2.0 * Pi / 144.0;
		const double UX = std::cos(Ang), UY = std::sin(Ang);
		for (double D = 500.0; D <= 1600.0; D += 20.0)
		{
			const double X = UX * D, Y = UY * D;
			const ZoneWeights Z = Gen.Zones(X, Y);
			if (Z.Haunted > 0.15 || Z.City > 0.05 || Z.Desert > 0.05 || Z.Fae > 0.05 || Z.Peak > 0.15)
			{
				continue;
			}
			// Footprint: the cave plus its rock shell all round.
			double Lo = 1e9, Hi = -1e9;
			for (double In = -8.0; In <= CaveDepth + 16.0; In += 6.0)
			{
				for (double Lat = -(HalfWidth + 12.0); Lat <= HalfWidth + 12.0; Lat += 6.0)
				{
					const double H = Gen.Height(X + UX * In - UY * Lat, Y + UY * In + UX * Lat);
					Lo = std::min(Lo, H);
					Hi = std::max(Hi, H);
				}
			}
			if (Lo < 3.0 || Hi > 200.0 || Hi - Lo > 4.0)
			{
				continue;
			}
			const double Score = std::fabs(D - 950.0) + (Hi - Lo) * 150.0;
			if (Score < BestScore)
			{
				BestScore = Score;
				EX = X;
				EY = Y;
				DX = UX;
				DY = UY;
				BestTop = Hi;
			}
		}
	}

	// Path: a short level cave into the outcrop; the portal waits at its back.
	// The rock floor sits just above the highest ground under the footprint.
	const double H0 = BestScore < 1e17 ? BestTop + 0.15 : Gen.Height(EX, EY);
	double X = EX, Y = EY;
	for (double Run = 0.0; Run <= CaveDepth; Run += Step)
	{
		Floor.push_back({ X, Y, H0 });
		X += DX * Step;
		Y += DY * Step;
	}
	// The cavern lies deep under the middle of the map.
	CenterX = 0.0;
	CenterY = 0.0;
	MinX = MaxX = Floor[0].X;
	MinY = MaxY = Floor[0].Y;
	for (const V3& P : Floor)
	{
		MinX = std::min(MinX, P.X); MaxX = std::max(MaxX, P.X);
		MinY = std::min(MinY, P.Y); MaxY = std::max(MaxY, P.Y);
	}
}

bool CaveLayout::InCavern(double X, double Y) const
{
	return std::fabs(X - CenterX) < HalfSize && std::fabs(Y - CenterY) < HalfSize;
}

double CaveLayout::CavernFloor(double X, double Y) const
{
	double H = FloorBase + Gen.Fbm(X / 300.0 + 77.0, Y / 300.0 - 41.0, 4) * 45.0 + Gen.Fbm(X / 40.0, Y / 40.0, 2) * 2.5;
	// Rivers of lava winding through the rock: narrow channels cut below the lava line.
	const double River = std::fabs(Gen.Fbm(X / 420.0 - 600.0, Y / 420.0 + 120.0, 3));
	H -= 40.0 * (1.0 - Smooth(0.012, 0.03, River));
	// Rock rises toward the walls so the edges climb into crags.
	const double EdgeDist = HalfSize - std::max(std::fabs(X - CenterX), std::fabs(Y - CenterY));
	H += 160.0 * (1.0 - Smooth(0.0, 380.0, EdgeDist));

	// Flat ground for the castle and the arrival point, and a raised causeway
	// over the lava between them.
	const double CD = std::sqrt((X - CastleX()) * (X - CastleX()) + (Y - CastleY()) * (Y - CastleY()));
	const double AD = std::sqrt((X - ArrivalX()) * (X - ArrivalX()) + (Y - ArrivalY()) * (Y - ArrivalY()));
	const double Flat = FloorBase + 8.0;
	H = H + (Flat - H) * (1.0 - Smooth(CastleR, CastleR + 120.0, CD));
	H = H + (Flat - H) * (1.0 - Smooth(60.0, 120.0, AD));
	const bool bOnCauseway = OnCauseway(X, Y, 0.0);
	if (X > ArrivalX() && X < CastleX())
	{
		// Crumbled edges: the lava has eaten into the sides in places. The
		// sides drop steeply so the broken edge reads.
		const double Off = std::fabs(Y - ArrivalY() - CausewayBend(X));
		const double W = CausewayHalfW(X);
		H = std::max(H, H + (Flat - 1.0 - H) * (1.0 - Smooth(W, W + 6.0, Off)));
	}
	// A lava river alongside the causeway, flowing into the moat.
	if (X > ArrivalX() + 250.0 && X < CastleX() - MoatInner + 10.0)
	{
		const double RY = Y - ArrivalY() - CausewayBend(X) - RiverOffset - Gen.Fbm(X / 150.0, 9.0, 2) * 12.0;
		const double Edge = RiverHalfW - std::fabs(RY);
		if (Edge > 0.0)
		{
			H = std::min(H, Flat - 30.0 * Smooth(0.0, 6.0, Edge));
		}
	}
	// Gaps where the lava has broken through the causeway, joined to the river.
	if (X > ArrivalX() && X < CastleX())
	{
		const double Side = Y - ArrivalY() - CausewayBend(X);
		for (int I = 0; I < NumBreaks; ++I)
		{
			const double Edge = BreakHalf - std::fabs(X - BreakX(I));
			if (Edge > 0.0 && Side > -CauseHalfW - 30.0 && Side < RiverOffset)
			{
				H = std::min(H, Flat - 30.0 * Smooth(0.0, 5.0, Edge));
			}
		}
	}
	// A lava moat rings the castle; the causeway bridges it on the west side.
	if (CD > MoatInner && CD < MoatOuter && !bOnCauseway)
	{
		const double Edge = std::min(CD - MoatInner, MoatOuter - CD);
		H = std::min(H, Flat - 30.0 * Smooth(0.0, 12.0, Edge));
	}
	return H;
}

double CaveLayout::CausewayHalfW(double X) const
{
	// Ragged, chewed edges: between 15 m and the full half width.
	const double Bite = std::max(0.0, std::min(1.0, Gen.Fbm(X / 38.0 + 17.0, 5.0, 3) * 2.8));
	return CauseHalfW - 15.0 * Bite;
}

double CaveLayout::BreakX(int I) const
{
	static constexpr double At[NumBreaks] = { 0.14, 0.27, 0.40, 0.53, 0.66, 0.80 };
	return ArrivalX() + (CastleX() - CastleR - ArrivalX()) * At[I];
}

bool CaveLayout::NearBreak(double X, double Margin) const
{
	for (int I = 0; I < NumBreaks; ++I)
	{
		if (std::fabs(X - BreakX(I)) < BreakHalf + Margin)
		{
			return true;
		}
	}
	return false;
}

double CaveLayout::CausewayBend(double X) const
{
	return Gen.Fbm(X / 200.0, 3.0, 2) * 20.0;
}

bool CaveLayout::OnCauseway(double X, double Y, double Margin) const
{
	return X > ArrivalX() && X < CastleX() && std::fabs(Y - ArrivalY() - CausewayBend(X)) < CausewayHalfW(X) + Margin;
}

double CaveLayout::CavernCeiling(double X, double Y) const
{
	const double EdgeDist = HalfSize - std::max(std::fabs(X - CenterX), std::fabs(Y - CenterY));
	const double Wall = Smooth(0.0, 450.0, EdgeDist);
	double Room = 330.0 + 300.0 * (0.5 + 0.5 * Gen.Fbm(X / 700.0 - 13.0, Y / 700.0 + 9.0, 3));
	// Stalactites: huge spikes hanging down.
	double Spike = Gen.Fbm(X / 45.0 + 5.0, Y / 45.0 + 3.0, 2);
	Spike = Spike > 0.25 ? (Spike - 0.25) * 400.0 : 0.0;
	// A vast dome over the castle and a clear view down the causeway to it.
	const double CD = std::sqrt((X - CastleX()) * (X - CastleX()) + (Y - CastleY()) * (Y - CastleY()));
	const double Dome = 1.0 - Smooth(CastleR + 100.0, CastleR + 650.0, CD);
	const double View = OnCauseway(X, Y, 260.0) ? 1.0 : 0.0;
	Room = std::max(Room, 520.0);
	Room = Room + (1080.0 - Room) * Dome;
	Spike *= (1.0 - Dome) * (1.0 - 0.85 * View);
	const double Clear = std::max(0.0, Room * Wall - Spike * Wall);
	return CavernFloor(X, Y) + std::max(Clear, 0.0);
}

bool CaveLayout::InTunnel(double X, double Y, double Z, double Margin) const
{
	const double Pad = HalfWidth + Step;
	if (X < MinX - Pad || X > MaxX + Pad || Y < MinY - Pad || Y > MaxY + Pad)
	{
		return false;
	}
	// Along-tunnel position picks the floor point; lateral and vertical give the arch test.
	const double Along = (X - Floor[0].X) * DX + (Y - Floor[0].Y) * DY;
	const int Idx = static_cast<int>(std::lround(Along / Step));
	if (Idx < 0 || Idx >= static_cast<int>(Floor.size()))
	{
		return false;
	}
	const V3& P = Floor[Idx];
	const double Lat = -(X - P.X) * DY + (Y - P.Y) * DX;
	const double Up = Z - P.Z;
	const double HW = HalfWidth - Margin, HH = Height - Margin;
	if (HW <= 0.0 || HH <= 0.0 || Up < -2.0)
	{
		return false;
	}
	return (Lat * Lat) / (HW * HW) + (Up * Up) / (HH * HH) < 1.0;
}
} // namespace terrain

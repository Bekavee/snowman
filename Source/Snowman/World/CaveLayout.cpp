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
	// Find a mountainside 700-1600 m from the start: steep enough to read as a
	// cliff face, low enough to walk to, with mountain rising behind it.
	double BestScore = 1e18, EX = 900.0, EY = 0.0;
	const double Pi = 3.14159265358979323846;
	for (int A = 0; A < 72; ++A)
	{
		const double Ang = A * 2.0 * Pi / 72.0;
		for (double D = 700.0; D <= 1600.0; D += 25.0)
		{
			const double X = std::cos(Ang) * D, Y = std::sin(Ang) * D;
			const double H = Gen.Height(X, Y);
			const double GX = (Gen.Height(X + 4.0, Y) - Gen.Height(X - 4.0, Y)) / 8.0;
			const double GY = (Gen.Height(X, Y + 4.0) - Gen.Height(X, Y - 4.0)) / 8.0;
			const double Slope = std::sqrt(GX * GX + GY * GY);
			if (H < 20.0 || H > 220.0 || Slope < 0.45 || Slope > 1.2)
			{
				continue;
			}
			const double UX = GX / Slope, UY = GY / Slope;
			// Mountain must keep rising into the slope for a good while.
			bool bCovered = true;
			for (double In = 40.0; In <= 400.0; In += 40.0)
			{
				if (Gen.Height(X + UX * In, Y + UY * In) < H + In * 0.35)
				{
					bCovered = false;
					break;
				}
			}
			if (!bCovered)
			{
				continue;
			}
			const double Score = std::fabs(D - 950.0) + std::fabs(Slope - 0.7) * 200.0;
			if (Score < BestScore)
			{
				BestScore = Score;
				EX = X;
				EY = Y;
				DX = UX;
				DY = UY;
			}
		}
	}

	// Path: level for 40 m into the mountain, then down at about 17 degrees
	// until it reaches the cavern floor.
	const double H0 = Gen.Height(EX, EY);
	CenterX = EX + DX * (40.0 + (H0 - FloorBase) / 0.3 + 700.0);
	CenterY = EY + DY * (40.0 + (H0 - FloorBase) / 0.3 + 700.0);
	double X = EX, Y = EY, Z = H0, Run = 0.0;
	Floor.push_back({ X, Y, Z });
	for (int I = 0; I < 2000; ++I)
	{
		X += DX * Step;
		Y += DY * Step;
		Run += Step;
		if (Run > 40.0)
		{
			Z -= Step * 0.3;
		}
		const bool bInCave = InCavern(X, Y);
		const double Bottom = bInCave ? CavernFloor(X, Y) : FloorBase;
		if (Z <= Bottom)
		{
			Z = Bottom;
			Floor.push_back({ X, Y, Z });
			// A little more so the tunnel opens fully into the cavern.
			for (int J = 0; J < 6; ++J)
			{
				X += DX * Step;
				Y += DY * Step;
				Floor.push_back({ X, Y, CavernFloor(X, Y) });
			}
			break;
		}
		Floor.push_back({ X, Y, Z });
	}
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
	return FloorBase + Gen.Fbm(X / 300.0 + 77.0, Y / 300.0 - 41.0, 4) * 30.0 + Gen.Fbm(X / 40.0, Y / 40.0, 2) * 2.0;
}

double CaveLayout::CavernCeiling(double X, double Y) const
{
	const double EdgeDist = HalfSize - std::max(std::fabs(X - CenterX), std::fabs(Y - CenterY));
	const double Wall = Smooth(0.0, 220.0, EdgeDist);
	const double Room = 70.0 + 110.0 * (0.5 + 0.5 * Gen.Fbm(X / 500.0 - 13.0, Y / 500.0 + 9.0, 3));
	// Stalactites: sharp spikes hanging down.
	double Spike = Gen.Fbm(X / 22.0 + 5.0, Y / 22.0 + 3.0, 2);
	Spike = Spike > 0.25 ? (Spike - 0.25) * 90.0 : 0.0;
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

#include "TerrainGen.h"

#include <algorithm>
#include <cmath>

namespace terrain
{
namespace
{
double Clamp01(double V) { return V < 0.0 ? 0.0 : (V > 1.0 ? 1.0 : V); }
double Smooth(double E0, double E1, double V)
{
	const double T = Clamp01((V - E0) / (E1 - E0));
	return T * T * (3.0 - 2.0 * T);
}
double Lerp(double A, double B, double T) { return A + (B - A) * T; }
Rgb Mix(const Rgb& A, const Rgb& B, double T)
{
	const float F = static_cast<float>(Clamp01(T));
	return { A.R + (B.R - A.R) * F, A.G + (B.G - A.G) * F, A.B + (B.B - A.B) * F };
}
double Fade(double T) { return T * T * T * (T * (T * 6.0 - 15.0) + 10.0); }
} // namespace

Generator::Generator(const Params& InParams)
	: P(InParams)
{
	// Seeded shuffle (xorshift) of 0..255, doubled to avoid index wrapping.
	uint32_t S = P.Seed * 2654435761u + 0x9E3779B9u;
	if (S == 0) S = 1;
	int Base[256];
	for (int I = 0; I < 256; ++I) Base[I] = I;
	for (int I = 255; I > 0; --I)
	{
		S ^= S << 13; S ^= S >> 17; S ^= S << 5;
		const int J = static_cast<int>(S % static_cast<uint32_t>(I + 1));
		std::swap(Base[I], Base[J]);
	}
	for (int I = 0; I < 512; ++I) Perm[I] = Base[I & 255];
}

double Generator::Noise(double X, double Y) const
{
	const double FX = std::floor(X), FY = std::floor(Y);
	const int XI = static_cast<int>(FX) & 255, YI = static_cast<int>(FY) & 255;
	const double XF = X - FX, YF = Y - FY;
	auto Grad = [](int H, double DX, double DY)
	{
		// 8 gradient directions
		switch (H & 7)
		{
		case 0: return DX + DY;
		case 1: return -DX + DY;
		case 2: return DX - DY;
		case 3: return -DX - DY;
		case 4: return DX * 1.4142;
		case 5: return -DX * 1.4142;
		case 6: return DY * 1.4142;
		default: return -DY * 1.4142;
		}
	};
	const int AA = Perm[Perm[XI] + YI], AB = Perm[Perm[XI] + YI + 1];
	const int BA = Perm[Perm[XI + 1] + YI], BB = Perm[Perm[XI + 1] + YI + 1];
	const double U = Fade(XF), V = Fade(YF);
	const double X1 = Lerp(Grad(AA, XF, YF), Grad(BA, XF - 1.0, YF), U);
	const double X2 = Lerp(Grad(AB, XF, YF - 1.0), Grad(BB, XF - 1.0, YF - 1.0), U);
	return Lerp(X1, X2, V) * 0.75;
}

double Generator::Fbm(double X, double Y, int Octaves, double Lacunarity, double Gain) const
{
	double Sum = 0.0, Amp = 1.0, Norm = 0.0;
	for (int O = 0; O < Octaves; ++O)
	{
		// Rotate each octave a little so grid artifacts don't line up.
		Sum += Noise(X + O * 17.13, Y - O * 9.71) * Amp;
		Norm += Amp;
		const double NX = X * 0.8 - Y * 0.6, NY = X * 0.6 + Y * 0.8;
		X = NX * Lacunarity;
		Y = NY * Lacunarity;
		Amp *= Gain;
	}
	return Sum / Norm;
}

double Generator::Ridged(double X, double Y, int Octaves) const
{
	double Sum = 0.0, Amp = 0.5, Weight = 1.0, Norm = 0.0;
	for (int O = 0; O < Octaves; ++O)
	{
		double N = 1.0 - std::fabs(Noise(X + O * 31.7, Y + O * 13.3) * 1.3);
		N = Clamp01(N);
		N *= N;
		N *= Weight;
		Weight = Clamp01(N * 1.8);
		Sum += N * Amp;
		Norm += Amp;
		const double NX = X * 0.8 - Y * 0.6, NY = X * 0.6 + Y * 0.8;
		X = NX * 2.03;
		Y = NY * 2.03;
		Amp *= 0.5;
	}
	return Clamp01(Sum / Norm * 1.25);
}

double Generator::MountainMask(double X, double Y) const
{
	// Most of the land is mountainous; low patches between ranges become valleys.
	// Never fully zero: even the gentlest areas get craggy foothills.
	return 0.3 + 0.7 * Smooth(-0.3, 0.3, Fbm(X / 3000.0 + 40.0, Y / 3000.0 - 12.0, 3));
}

double Generator::Height(double X, double Y) const
{
	// Domain warp makes ranges wind and branch instead of forming blobs.
	const double WX = X + Fbm(X * 0.00035 + 5.2, Y * 0.00035 + 1.3, 3) * 750.0;
	const double WY = Y + Fbm(X * 0.00035 - 3.7, Y * 0.00035 + 8.1, 3) * 750.0;

	const double Dist = std::sqrt(X * X + Y * Y);
	// Keep the big peaks back from the start point so it opens onto a valley.
	const double NearSpawn = 0.25 + 0.75 * Smooth(P.SpawnRadius + 200.0, P.SpawnRadius + 1400.0, Dist);
	const double Mask = MountainMask(WX, WY) * NearSpawn;

	const double Hills = Fbm(WX / 900.0, WY / 900.0, 5) * P.HillHeight * 1.6;
	const double Rough = Fbm(WX / 180.0, WY / 180.0, 3) * 14.0 * (0.6 + Mask);
	const double Ridge = Ridged(WX / 1500.0, WY / 1500.0, 6);
	const double Mountains = std::pow(Ridge, 1.5) * P.MountainHeight * Mask;
	double H = Hills + Rough + Mountains;

	// A ring of high peaks hides the edge of the map.
	const double Half = P.SizeMeters * 0.5;
	// Rounded-square distance with a wobble so the wall doesn't read as a box.
	const double EX = std::fabs(X) / Half, EY = std::fabs(Y) / Half;
	const double Edge = std::pow(std::pow(EX, 6.0) + std::pow(EY, 6.0), 1.0 / 6.0) + Fbm(X / 1200.0, Y / 1200.0, 2) * 0.08;
	H += Smooth(0.82, 1.0, Edge) * P.MountainHeight * (0.6 + 0.6 * Ridge);

	// Gentle meadow at the start point, at height 0.
	const double Meadow = Fbm(X / 90.0, Y / 90.0, 2) * 1.0;
	const double T = Smooth(P.SpawnRadius, P.SpawnRadius + P.SpawnBlend, Dist);
	return Lerp(Meadow, H, T);
}

Rgb Generator::Color(double X, double Y, double H, double Slope) const
{
	// Darker, moodier high-fantasy palette (Branden: "more World of Warcraft, darker
	// atmosphere"): deep forest greens and olive, earthy dirt, slate cliffs.
	static const Rgb Forest{ 0.13f, 0.26f, 0.10f };
	static const Rgb Moss{ 0.22f, 0.34f, 0.13f };
	static const Rgb Olive{ 0.34f, 0.35f, 0.15f };
	static const Rgb Pine{ 0.09f, 0.20f, 0.13f };
	static const Rgb Heath{ 0.30f, 0.30f, 0.20f };   // dry upland grass
	static const Rgb Dirt{ 0.30f, 0.22f, 0.15f };
	static const Rgb BrownRock{ 0.34f, 0.29f, 0.25f };
	static const Rgb Slate{ 0.27f, 0.28f, 0.31f };
	static const Rgb Snow{ 0.80f, 0.84f, 0.90f };
	static const Rgb Mud{ 0.26f, 0.23f, 0.16f };

	const double A = Fbm(X / 700.0 + 3.0, Y / 700.0, 3) * 0.5 + 0.5;
	const double B = Fbm(X / 260.0 - 7.0, Y / 260.0 + 2.0, 2) * 0.5 + 0.5;
	const double Fine = Fbm(X / 40.0 + 11.0, Y / 40.0 - 5.0, 2) * 0.5 + 0.5;

	// Patchy greens: dark pine stands, moss, olive clearings.
	Rgb C = Mix(Pine, Forest, Smooth(0.3, 0.55, A));
	C = Mix(C, Moss, Smooth(0.5, 0.75, B) * 0.8);
	C = Mix(C, Olive, Smooth(0.62, 0.85, A * 0.6 + B * 0.4) * 0.7);
	// Worn dirt patches and a little fine grain so it doesn't look flat-painted.
	C = Mix(C, Dirt, Smooth(0.68, 0.82, Fine * 0.5 + B * 0.5) * 0.55);
	const float Grain = static_cast<float>(0.88 + Fine * 0.24);
	C = { C.R * Grain, C.G * Grain, C.B * Grain };
	// Upland heath above the valleys.
	C = Mix(C, Heath, Smooth(260.0, 520.0, H + (B - 0.5) * 80.0));

	// Cliffs: brown rock low, cold slate high; steeper faces get darker.
	const Rgb Rock = Mix(BrownRock, Slate, Smooth(150.0, 650.0, H + B * 120.0));
	const double Cliff = Smooth(0.26, 0.48, Slope + (B - 0.5) * 0.08);
	C = Mix(C, Rock, Cliff);
	const float Shade = static_cast<float>(1.0 - Smooth(0.5, 0.9, Slope) * 0.35);
	C = { C.R * Shade, C.G * Shade, C.B * Shade };

	// Snow caps, which slide off steep faces.
	const double SnowLine = 620.0 + (A - 0.5) * 160.0;
	const double SnowAmt = Smooth(SnowLine, SnowLine + 90.0, H) * (1.0 - Smooth(0.5, 0.75, Slope));
	C = Mix(C, Snow, SnowAmt);

	// Some regions are much darker (deep woods), and it gets a little brighter up high.
	const float Dim = static_cast<float>((1.0 - 0.45 * Gloom(X, Y, H)) * (1.0 + 0.12 * Smooth(300.0, 700.0, H)));
	C = { C.R * Dim, C.G * Dim, C.B * Dim };

	// Muddy lake shores.
	C = Mix(C, Mud, (1.0 - Smooth(P.WaterLevel + 1.5, P.WaterLevel + 6.0, H)) * (1.0 - Cliff));
	C = { std::min(C.R, 1.0f), std::min(C.G, 1.0f), std::min(C.B, 1.0f) };
	return C;
}

double Generator::Gloom(double X, double Y, double H) const
{
	const double Region = Smooth(0.0, 0.35, Fbm(X / 2200.0 - 21.0, Y / 2200.0 + 33.0, 3));
	return Region * (1.0 - Smooth(60.0, 380.0, H));
}

int Generator::VertsPerSide() const
{
	return static_cast<int>(std::lround(P.SizeMeters / P.CellMeters)) + 1;
}

double Generator::GridToWorld(int I) const
{
	return -P.SizeMeters * 0.5 + I * P.CellMeters;
}

void Generator::BuildHeights(std::vector<float>& Out) const
{
	const int N = VertsPerSide();
	Out.resize(static_cast<size_t>(N) * N);
	for (int Y = 0; Y < N; ++Y)
	{
		const double WY = GridToWorld(Y);
		for (int X = 0; X < N; ++X)
		{
			Out[static_cast<size_t>(Y) * N + X] = static_cast<float>(Height(GridToWorld(X), WY));
		}
	}
}
} // namespace terrain

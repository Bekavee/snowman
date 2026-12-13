#include "TerrainGen.h"

#include <algorithm>
#include <cmath>
#include <queue>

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
	PondRim = Height(ZoneLayout::PondX, ZoneLayout::PondY) - 2.0;
	bPond = true;
	BuildTrails();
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

ZoneWeights Generator::Zones(double X, double Y) const
{
	using L = ZoneLayout;
	// Wobbly borders so zones don't look like circles.
	const double Wob = Fbm(X / 700.0 + 61.0, Y / 700.0 - 17.0, 2) * 0.18;
	auto Disc = [&](double CX, double CY, double R, double Soft)
	{
		const double D = std::sqrt((X - CX) * (X - CX) + (Y - CY) * (Y - CY)) / R + Wob;
		return 1.0 - Smooth(1.0 - Soft, 1.0 + Soft, D);
	};
	ZoneWeights W;
	W.Haunted = Disc(L::HauntedX, L::HauntedY, L::HauntedR, 0.25);
	W.Bright = Disc(L::BrightX, L::BrightY, L::BrightR, 0.25);
	W.Peak = Disc(L::PeakX, L::PeakY, L::PeakR, 0.2);
	const double CD = std::sqrt((X - L::CityX) * (X - L::CityX) + (Y - L::CityY) * (Y - L::CityY));
	W.City = 1.0 - Smooth(L::CityR, L::CityR + 250.0, CD);
	W.Desert = Disc(L::DesertX, L::DesertY, L::DesertR, 0.25);
	W.Fae = Disc(L::FaeX, L::FaeY, L::FaeR, 0.3);
	return W;
}

Zone Generator::ZoneAt(double X, double Y) const
{
	const ZoneWeights W = Zones(X, Y);
	double Best = 0.5;
	Zone Z = Zone::Wilds;
	if (W.City > Best) { Best = W.City; Z = Zone::City; }
	if (W.Peak > Best) { Best = W.Peak; Z = Zone::Peak; }
	if (W.Haunted > Best) { Best = W.Haunted; Z = Zone::Haunted; }
	if (W.Bright > Best) { Best = W.Bright; Z = Zone::Bright; }
	if (W.Desert > Best) { Best = W.Desert; Z = Zone::Desert; }
	if (W.Fae > Best) { Best = W.Fae; Z = Zone::Fae; }
	return Z;
}

double Generator::PeakTop() const
{
	return Height(ZoneLayout::PeakX, ZoneLayout::PeakY);
}

double Generator::Height(double X, double Y) const
{
	// Domain warp makes ranges wind and branch instead of forming blobs.
	const double WX = X + Fbm(X * 0.00035 + 5.2, Y * 0.00035 + 1.3, 3) * 750.0;
	const double WY = Y + Fbm(X * 0.00035 - 3.7, Y * 0.00035 + 8.1, 3) * 750.0;

	const double Dist = std::sqrt(X * X + Y * Y);
	// Keep the big peaks back from the start point so it opens onto a valley.
	const double NearSpawn = 0.25 + 0.75 * Smooth(P.SpawnRadius + 200.0, P.SpawnRadius + 1400.0, Dist);
	const ZoneWeights Z = Zones(X, Y);
	// Haunted forest and bright meadows are rolling lowlands; the city sits on a plateau.
	const double Mask = MountainMask(WX, WY) * NearSpawn * (1.0 - 0.55 * Z.Haunted) * (1.0 - 0.75 * Z.Bright) * (1.0 - Z.City) * (1.0 - 0.85 * Z.Fae);

	const double Hills = Fbm(WX / 900.0, WY / 900.0, 5) * P.HillHeight * 1.6 * (1.0 - 0.35 * Z.Bright) * (1.0 - 0.6 * Z.Fae);
	const double Rough = Fbm(WX / 180.0, WY / 180.0, 3) * 14.0 * (0.6 + Mask);
	const double Ridge = Ridged(WX / 1500.0, WY / 1500.0, 6);
	const double Mountains = std::pow(Ridge, 1.5) * P.MountainHeight * Mask;
	double H = Hills + Rough + Mountains;

	// Wyvern Peak: one huge mountain with a flat ledge on top for the wyvern.
	{
		using L = ZoneLayout;
		const double D = std::sqrt((X - L::PeakX) * (X - L::PeakX) + (Y - L::PeakY) * (Y - L::PeakY));
		const double Cone = std::pow(std::max(0.0, 1.0 - D / L::PeakR), 1.7);
		double Peak = L::PeakHeight * Cone * (0.85 + 0.3 * Ridge) + Ridge * 120.0 * Cone;
		const double Ledge = L::PeakHeight * 0.93;
		if (Peak > Ledge)
		{
			Peak = Ledge + (Peak - Ledge) * 0.04; // flat summit
		}
		H = std::max(H, H * (1.0 - Cone) + Peak + 200.0 * Cone);
	}

	// Desert: wind-combed dunes with a few sandstone mesas, and a flat
	// court around the temple.
	if (Z.Desert > 0.0)
	{
		const double Ph = (X * 0.8 + Y * 0.6) / 55.0 + Fbm(X / 320.0 + 9.0, Y / 320.0 - 4.0, 3) * 3.0;
		const double Crest = std::pow(1.0 - std::fabs(std::sin(Ph)), 1.6);
		const double Dunes = Crest * 9.0 * (0.55 + 0.45 * Fbm(X / 600.0 - 2.0, Y / 600.0 + 6.0, 2)) + Fbm(X / 480.0, Y / 480.0, 3) * 14.0;
		const double MesaN = Ridged(X / 900.0 + 13.0, Y / 900.0 - 7.0, 3);
		const double Mesa = Smooth(0.62, 0.68, MesaN) * (45.0 + 25.0 * Fbm(X / 200.0, Y / 200.0, 2));
		double DH = ZoneLayout::DesertGround + Dunes + Mesa;
		double TX, TY;
		TempleLayout::ToLocal(X, Y, TX, TY);
		const double TD = std::sqrt(TX * TX + TY * TY);
		DH = Lerp(DH, TempleLayout::Ground, 1.0 - Smooth(TempleLayout::FlatR, TempleLayout::FlatBlend, TD));
		H = Lerp(H, DH, Smooth(0.0, 0.75, Z.Desert));
	}

	// A pond under the floating island's waterfall: a flat rim and a shallow bowl.
	if (bPond)
	{
		const double PD = std::sqrt((X - ZoneLayout::PondX) * (X - ZoneLayout::PondX) + (Y - ZoneLayout::PondY) * (Y - ZoneLayout::PondY));
		const double Bowl = PD < ZoneLayout::PondR ? -3.0 * (1.0 - (PD / ZoneLayout::PondR) * (PD / ZoneLayout::PondR)) : 0.0;
		H = Lerp(H, PondRim + Bowl, 1.0 - Smooth(ZoneLayout::PondR, ZoneLayout::PondR + 45.0, PD));
	}

	// City plateau.
	H = Lerp(H, ZoneLayout::CityGround + Fbm(X / 60.0, Y / 60.0, 2) * 0.4, Z.City);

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

	// Zones.
	const ZoneWeights Z = Zones(X, Y);
	if (Z.Haunted > 0.0)
	{
		// Dead, grey-brown ground with a sickly purple tint.
		const float Lum = C.R * 0.3f + C.G * 0.59f + C.B * 0.11f;
		Rgb Dead{ Lum * 0.95f, Lum * 0.9f, Lum * 0.85f };
		Dead = Mix(Dead, Rgb{ 0.20f, 0.17f, 0.12f }, Smooth(0.45, 0.7, B) * 0.6);
		Dead = Mix(Dead, Rgb{ 0.17f, 0.13f, 0.19f }, Smooth(0.55, 0.8, A) * 0.5);
		C = Mix(C, Dead, Z.Haunted * 0.85);
	}
	if (Z.Bright > 0.0 && Cliff < 0.5)
	{
		// Vivid emerald meadows sprinkled with wildflowers.
		Rgb Vivid = Mix(Rgb{ 0.22f, 0.55f, 0.14f }, Rgb{ 0.45f, 0.66f, 0.18f }, Smooth(0.4, 0.7, B));
		const double Flowers = Fbm(X / 9.0 + 3.3, Y / 9.0 - 8.1, 2);
		const double Kind = Fbm(X / 120.0 - 40.0, Y / 120.0 + 7.0, 2);
		const Rgb Petal = Kind < -0.15 ? Rgb{ 0.95f, 0.55f, 0.75f } : Kind < 0.0 ? Rgb{ 0.98f, 0.86f, 0.30f } : Kind < 0.15 ? Rgb{ 0.95f, 0.95f, 0.92f } : Rgb{ 0.62f, 0.48f, 0.95f };
		Vivid = Mix(Vivid, Petal, Smooth(0.25, 0.45, Flowers) * 0.75);
		C = Mix(C, Vivid, Z.Bright * (1.0 - Cliff * 2.0) * 0.9);
	}
	if (Z.City > 0.0)
	{
		// Packed earth and worn cobbles across the plateau.
		const Rgb Cobble = Mix(Rgb{ 0.40f, 0.38f, 0.35f }, Rgb{ 0.33f, 0.28f, 0.22f }, Smooth(0.4, 0.7, Fine));
		C = Mix(C, Cobble, Smooth(0.5, 0.95, Z.City));
	}

	if (Z.Fae > 0.0 && Cliff < 0.6)
	{
		// Fairy Glade: deep blue-green moss with violet patches and specks of
		// bright blue and pink blossoms.
		Rgb Moss2 = Mix(Rgb{ 0.12f, 0.30f, 0.27f }, Rgb{ 0.20f, 0.38f, 0.17f }, Smooth(0.35, 0.7, B)); // saturated mossy green to teal
		Moss2 = Mix(Moss2, Rgb{ 0.34f, 0.22f, 0.50f }, Smooth(0.5, 0.82, A) * 0.65);
		const double Bloom = Fbm(X / 7.0 - 1.1, Y / 7.0 + 4.4, 2);
		const Rgb Petal = Fbm(X / 90.0 + 5.0, Y / 90.0, 2) < 0.0 ? Rgb{ 0.45f, 0.70f, 1.0f } : Rgb{ 1.0f, 0.55f, 0.85f };
		Moss2 = Mix(Moss2, Petal, Smooth(0.28, 0.45, Bloom) * 0.8);
		C = Mix(C, Moss2, Z.Fae * (1.0 - Cliff * 1.5) * 0.92);
	}
	if (Z.Desert > 0.0)
	{
		// Pale gold sand with ochre ripples; sandstone on mesa cliffs.
		Rgb Sand = Mix(Rgb{ 0.70f, 0.55f, 0.36f }, Rgb{ 0.60f, 0.43f, 0.27f }, Smooth(0.35, 0.75, A * 0.5 + B * 0.5));
		Sand = Mix(Sand, Rgb{ 0.76f, 0.62f, 0.43f }, Smooth(0.55, 0.85, Fine) * 0.5);
		const Rgb Sandstone = Mix(Rgb{ 0.55f, 0.36f, 0.22f }, Rgb{ 0.45f, 0.30f, 0.20f }, Smooth(0.4, 0.7, B));
		Sand = Mix(Sand, Sandstone, Smooth(0.2, 0.42, Slope));
		C = Mix(C, Sand, Smooth(0.0, 0.7, Z.Desert));
	}

	// Dirt trails, with worn grass along the edges.
	{
		const double TD = TrailDistance(X, Y);
		if (TD < TrailEdge)
		{
			const Rgb Trail = Mix(Rgb{ 0.36f, 0.28f, 0.19f }, Rgb{ 0.42f, 0.36f, 0.27f }, Smooth(0.3, 0.7, Fine));
			const double Core = 1.0 - Smooth(TrailHalfWidth * 0.6, TrailHalfWidth + 1.5, TD + (Fine - 0.5) * 2.0);
			const double Worn = (1.0 - Smooth(TrailHalfWidth, TrailEdge, TD)) * 0.45;
			C = Mix(C, Trail, std::max(Core, Worn) * (1.0 - Cliff) * (1.0 - Z.City));
		}
	}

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
	const ZoneWeights Z = Zones(X, Y);
	double Region = Smooth(0.0, 0.35, Fbm(X / 2200.0 - 21.0, Y / 2200.0 + 33.0, 3));
	Region = std::max(Region, Z.Haunted * 0.9) * (1.0 - Z.Bright) * (1.0 - Z.City) * (1.0 - Z.Desert);
	return Region * (1.0 - Smooth(60.0, 380.0, H) * (1.0 - Z.Haunted * 0.7));
}

double TempleLayout::Yaw()
{
	return std::atan2(-Y, -X);
}

void TempleLayout::ToLocal(double WX, double WY, double& LX, double& LY)
{
	const double C = std::cos(Yaw()), S = std::sin(Yaw());
	const double DX = WX - X, DY = WY - Y;
	LX = DX * C + DY * S;
	LY = -DX * S + DY * C;
}

void TempleLayout::ToWorld(double LX, double LY, double& WX, double& WY)
{
	const double C = std::cos(Yaw()), S = std::sin(Yaw());
	WX = X + LX * C - LY * S;
	WY = Y + LX * S + LY * C;
}

bool TempleLayout::CutsGround(double WX, double WY, double Margin)
{
	double LX, LY;
	ToLocal(WX, WY, LX, LY);
	// The ramp passes through ground level where its floor is 0..RampHeight+1 below it.
	const double XHi = HoleX1 + (0.0 - BaseTop) / RampSlope;                    // floor at ground
	const double XLo = HoleX1 + (-(RampHeight + 1.0) - BaseTop) / RampSlope;    // ceiling at ground
	return LX > XLo - Margin && LX < XHi + Margin && std::fabs(LY) < HoleHalfW + Margin;
}

void Generator::BuildTrails()
{
	// Route on a coarse grid with A*: walking cost grows with slope, water is
	// nearly impassable, and cells an earlier trail already uses are cheap, so
	// later trails join the trunk and branch off where they must.
	const double Half = P.SizeMeters * 0.5 - 400.0;
	constexpr double G = 32.0;
	const int N = static_cast<int>(2.0 * Half / G) + 1;
	auto ToW = [&](int I) { return -Half + I * G; };
	std::vector<float> H(static_cast<size_t>(N) * N);
	for (int Y = 0; Y < N; ++Y)
		for (int X = 0; X < N; ++X)
			H[static_cast<size_t>(Y) * N + X] = static_cast<float>(Height(ToW(X), ToW(Y)));
	std::vector<unsigned char> Used(static_cast<size_t>(N) * N, 0);
	auto CellOf = [&](double W) { return std::max(0, std::min(N - 1, static_cast<int>(std::lround((W + Half) / G)))); };

	double FX, FY;
	TempleLayout::ToWorld(TempleLayout::BaseHalf + 30.0, 0.0, FX, FY);
	const double CityDist = std::sqrt(ZoneLayout::CityX * ZoneLayout::CityX + ZoneLayout::CityY * ZoneLayout::CityY);
	const double PeakDist = std::sqrt(ZoneLayout::PeakX * ZoneLayout::PeakX + ZoneLayout::PeakY * ZoneLayout::PeakY);
	struct Target { double X, Y; };
	const Target Targets[] = {
		{ ZoneLayout::CityX * (1.0 - (ZoneLayout::CityR + 60.0) / CityDist), ZoneLayout::CityY * (1.0 - (ZoneLayout::CityR + 60.0) / CityDist) },
		{ ZoneLayout::FaeX, ZoneLayout::FaeY - ZoneLayout::FaeR * 0.4 },
		{ ZoneLayout::HauntedX + 500.0, ZoneLayout::HauntedY },
		{ FX, FY },
		{ ZoneLayout::BrightX - 300.0, ZoneLayout::BrightY + 200.0 },
		{ ZoneLayout::PeakX * (1.0 - ZoneLayout::PeakR * 0.75 / PeakDist), ZoneLayout::PeakY * (1.0 - ZoneLayout::PeakR * 0.75 / PeakDist) },
	};
	const int Start = CellOf(0.0) + CellOf(0.0) * N;
	for (const Target& T : Targets)
	{
		const int Goal = CellOf(T.X) + CellOf(T.Y) * N;
		std::vector<double> Cost(static_cast<size_t>(N) * N, 1e30);
		std::vector<int> From(static_cast<size_t>(N) * N, -1);
		using QE = std::pair<double, int>;
		std::priority_queue<QE, std::vector<QE>, std::greater<QE>> Open;
		Cost[Start] = 0.0;
		Open.push({ 0.0, Start });
		const double GX = ToW(Goal % N), GY = ToW(Goal / N);
		while (!Open.empty())
		{
			const int C = Open.top().second;
			Open.pop();
			if (C == Goal) break;
			const int CX = C % N, CY = C / N;
			for (int DY = -1; DY <= 1; ++DY)
				for (int DX = -1; DX <= 1; ++DX)
				{
					if (!DX && !DY) continue;
					const int NX = CX + DX, NY = CY + DY;
					if (NX < 0 || NY < 0 || NX >= N || NY >= N) continue;
					const int NI = NY * N + NX;
					const double Step = G * ((DX && DY) ? 1.4142 : 1.0);
					const double Rise = std::fabs(H[NI] - H[C]) / Step;
					double W = Step * (1.0 + 40.0 * Rise * Rise + (Rise > 0.6 ? 400.0 : 0.0));
					if (H[NI] < P.WaterLevel + 1.0) W *= 30.0;
					if (H[NI] > 450.0) W *= 3.0;
					if (Used[NI]) W *= 0.35;
					const double NC = Cost[C] + W;
					if (NC < Cost[NI])
					{
						Cost[NI] = NC;
						From[NI] = C;
						const double HX = ToW(NX) - GX, HY = ToW(NY) - GY;
						Open.push({ NC + std::sqrt(HX * HX + HY * HY) * 0.35, NI });
					}
				}
		}
		if (From[Goal] < 0 && Goal != Start) continue;
		std::vector<double> Pts;
		for (int C = Goal; C >= 0; C = From[C])
		{
			Used[C] = 1;
			Pts.push_back(ToW(C % N));
			Pts.push_back(ToW(C / N));
			if (C == Start) break;
		}
		// Chaikin smoothing, then a gentle meander so it doesn't look gridded.
		for (int Pass = 0; Pass < 3; ++Pass)
		{
			std::vector<double> S;
			S.push_back(Pts[0]); S.push_back(Pts[1]);
			for (size_t I = 0; I + 3 < Pts.size(); I += 2)
			{
				S.push_back(Pts[I] * 0.75 + Pts[I + 2] * 0.25); S.push_back(Pts[I + 1] * 0.75 + Pts[I + 3] * 0.25);
				S.push_back(Pts[I] * 0.25 + Pts[I + 2] * 0.75); S.push_back(Pts[I + 1] * 0.25 + Pts[I + 3] * 0.75);
			}
			S.push_back(Pts[Pts.size() - 2]); S.push_back(Pts.back());
			Pts.swap(S);
		}
		for (size_t I = 2; I + 2 < Pts.size(); I += 2)
		{
			Pts[I] += Fbm(Pts[I] / 90.0 + 31.0, Pts[I + 1] / 90.0, 2) * 6.0;
			Pts[I + 1] += Fbm(Pts[I] / 90.0, Pts[I + 1] / 90.0 - 17.0, 2) * 6.0;
		}
		Trails.push_back(Pts);
	}

	BucketsPerSide = static_cast<int>(P.SizeMeters / BucketSize) + 1;
	TrailBuckets.assign(static_cast<size_t>(BucketsPerSide) * BucketsPerSide, {});
	const double Reach = TrailEdge + 2.0;
	for (const std::vector<double>& T : Trails)
	{
		for (size_t I = 0; I + 3 < T.size(); I += 2)
		{
			const int Id = static_cast<int>(TrailSegs.size());
			TrailSegs.push_back({ T[I], T[I + 1], T[I + 2], T[I + 3] });
			const double X0 = std::min(T[I], T[I + 2]) - Reach, X1 = std::max(T[I], T[I + 2]) + Reach;
			const double Y0 = std::min(T[I + 1], T[I + 3]) - Reach, Y1 = std::max(T[I + 1], T[I + 3]) + Reach;
			for (int BY = static_cast<int>((Y0 + P.SizeMeters * 0.5) / BucketSize); BY <= static_cast<int>((Y1 + P.SizeMeters * 0.5) / BucketSize); ++BY)
				for (int BX = static_cast<int>((X0 + P.SizeMeters * 0.5) / BucketSize); BX <= static_cast<int>((X1 + P.SizeMeters * 0.5) / BucketSize); ++BX)
					if (BX >= 0 && BY >= 0 && BX < BucketsPerSide && BY < BucketsPerSide)
						TrailBuckets[static_cast<size_t>(BY) * BucketsPerSide + BX].push_back(Id);
		}
	}
}

double Generator::TrailDistance(double X, double Y) const
{
	if (BucketsPerSide == 0) return 1e9;
	const int BX = static_cast<int>((X + P.SizeMeters * 0.5) / BucketSize), BY = static_cast<int>((Y + P.SizeMeters * 0.5) / BucketSize);
	if (BX < 0 || BY < 0 || BX >= BucketsPerSide || BY >= BucketsPerSide) return 1e9;
	double Best = 1e9;
	for (const int Id : TrailBuckets[static_cast<size_t>(BY) * BucketsPerSide + BX])
	{
		const Seg& S = TrailSegs[Id];
		const double VX = S.BX - S.AX, VY = S.BY - S.AY;
		const double L2 = VX * VX + VY * VY;
		const double T = L2 > 0.0 ? Clamp01(((X - S.AX) * VX + (Y - S.AY) * VY) / L2) : 0.0;
		const double DX = X - (S.AX + VX * T), DY = Y - (S.AY + VY * T);
		Best = std::min(Best, DX * DX + DY * DY);
	}
	return std::sqrt(Best);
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

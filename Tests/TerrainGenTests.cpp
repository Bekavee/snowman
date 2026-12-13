// g++ -std=c++17 -I Source/Snowman/World Tests/TerrainGenTests.cpp Source/Snowman/World/TerrainGen.cpp Source/Snowman/World/CaveLayout.cpp && ./a.out
#include "TerrainGen.h"
#include "CaveLayout.h"

#include <cmath>
#include <cstdio>

static int Failures = 0;
#define CHECK(Cond) do { if (!(Cond)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #Cond); ++Failures; } } while (0)

int main()
{
	terrain::Params P;
	P.CellMeters = 32.0; // coarse is enough for shape checks
	terrain::Generator G(P), Same(P);

	// Deterministic for a seed, different for another seed.
	CHECK(G.Height(1234.5, -987.0) == Same.Height(1234.5, -987.0));
	terrain::Params Other = P; Other.Seed = 7;
	CHECK(G.Height(1234.5, -987.0) != terrain::Generator(Other).Height(1234.5, -987.0));

	// Spawn meadow is flat and near height 0.
	for (double A = 0; A < 6.28; A += 0.5)
	{
		CHECK(std::fabs(G.Height(std::cos(A) * 150.0, std::sin(A) * 150.0)) < 2.0);
	}

	// Rough everywhere: mountains well above the hills, the map edge walled in.
	std::vector<float> H;
	G.BuildHeights(H);
	const int N = G.VertsPerSide();
	CHECK(N == 257);
	float Hi = -1e9f, Lo = 1e9f;
	int Above300 = 0;
	for (float V : H) { Hi = V > Hi ? V : Hi; Lo = V < Lo ? V : Lo; Above300 += V > 300.f; }
	CHECK(Hi > 900.f && Hi < 3000.f);
	CHECK(Lo > -300.f);
	CHECK(Above300 > static_cast<int>(H.size()) / 10);
	double EdgeMean = 0;
	for (int I = 0; I < N; ++I) EdgeMean += H[I];
	CHECK(EdgeMean / N > 400.0);

	// Colors stay in range.
	const terrain::Rgb C = G.Color(10, 20, 900, 0.1);
	CHECK(C.R >= 0 && C.R <= 1 && C.G >= 0 && C.G <= 1 && C.B >= 0 && C.B <= 1);
	CHECK(C.B > 0.75f); // snow up high

	// Cave: mouth on a walkable-distance mountainside, tunnel always under the
	// ground, cavern ceiling always below the surface, tunnel ends in the cavern.
	{
		terrain::Params Full;
		terrain::Generator CG(Full);
		terrain::CaveLayout Cave(CG);
		const terrain::V3 E = Cave.Entrance();
		const double D = std::sqrt(E.X * E.X + E.Y * E.Y);
		CHECK(D > 450.0 && D < 1700.0);
		const auto& Path = Cave.Path();
		CHECK(Path.size() > 8);
		// Free-standing outcrop: the cave floor sits on flat ground, never under it.
		for (size_t I = 0; I < Path.size(); ++I)
		{
			const double G = CG.Height(Path[I].X, Path[I].Y);
			CHECK(G <= Path[I].Z && G > Path[I].Z - 4.5);
		}
		for (double X = -2300; X <= 2300; X += 100)
			for (double Y = -2300; Y <= 2300; Y += 100)
			{
				const double WX = Cave.CenterX + X, WY = Cave.CenterY + Y;
				CHECK(Cave.CavernCeiling(WX, WY) < CG.Height(WX, WY) - 20.0);
				CHECK(Cave.CavernCeiling(WX, WY) >= Cave.CavernFloor(WX, WY));
			}
		// Arrival, castle and the causeway between them stay above the lava, with lots of headroom.
		for (double T = 0.0; T <= 1.0; T += 0.05)
		{
			const double X = Cave.ArrivalX() + (Cave.CastleX() - Cave.ArrivalX()) * T;
			const double CY = Cave.ArrivalY() + Cave.CausewayBend(X);
			if (Cave.NearBreak(X, 1.0))
			{
				CHECK(Cave.CavernFloor(X, CY) < terrain::CaveLayout::LavaLevel); // broken: lava runs through
				continue;
			}
			CHECK(Cave.CavernFloor(X, CY) > terrain::CaveLayout::LavaLevel + 2.0);
			CHECK(Cave.CavernCeiling(X, Cave.ArrivalY()) - Cave.CavernFloor(X, Cave.ArrivalY()) > 150.0);
			CHECK(Cave.OnCauseway(X, CY, 0.0) || T == 0.0 || T >= 1.0);
		}
		for (int I = 0; I < terrain::CaveLayout::NumBreaks; ++I)
		{
			const double X = Cave.BreakX(I);
			CHECK(Cave.CavernFloor(X, Cave.ArrivalY() + Cave.CausewayBend(X)) < terrain::CaveLayout::LavaLevel);
			CHECK(Cave.CavernFloor(X + 30.0, Cave.ArrivalY() + Cave.CausewayBend(X + 30.0)) > terrain::CaveLayout::LavaLevel + 2.0);
		}
		// Huge dome over the castle, and a lava moat around its walls.
		CHECK(Cave.CavernCeiling(Cave.CastleX(), Cave.CastleY()) - Cave.CavernFloor(Cave.CastleX(), Cave.CastleY()) > 1000.0);
		CHECK(Cave.CavernFloor(Cave.CastleX(), Cave.CastleY() + 415.0) < terrain::CaveLayout::LavaLevel);
		CHECK(Cave.CavernFloor(Cave.CastleX() - 415.0, Cave.CastleY()) > terrain::CaveLayout::LavaLevel + 2.0); // bridge
		CHECK(Cave.InTunnel(Path[5].X, Path[5].Y, Path[5].Z + 5.0));
		CHECK(!Cave.InTunnel(Path[5].X, Path[5].Y, Path[5].Z + 40.0));
	}

	std::printf(Failures ? "%d failures\n" : "all terrain tests passed\n", Failures);
	return Failures ? 1 : 0;
}

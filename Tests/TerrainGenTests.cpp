// g++ -std=c++17 -I Source/Snowman/World Tests/TerrainGenTests.cpp Source/Snowman/World/TerrainGen.cpp && ./a.out
#include "TerrainGen.h"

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

	std::printf(Failures ? "%d failures\n" : "all terrain tests passed\n", Failures);
	return Failures ? 1 : 0;
}

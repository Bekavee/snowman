// Writes the terrain height grid and colors to raw files for Tools/terrain_preview/render.py.
// g++ -O2 -std=c++17 -I Source/Snowman/World Tools/terrain_preview/dump.cpp Source/Snowman/World/TerrainGen.cpp -o /tmp/terrain_dump
#include "TerrainGen.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

int main(int Argc, char** Argv)
{
	terrain::Params P;
	if (Argc > 1) P.Seed = static_cast<uint32_t>(std::strtoul(Argv[1], nullptr, 10));
	if (Argc > 2) P.CellMeters = std::atof(Argv[2]);
	const char* OutDir = Argc > 3 ? Argv[3] : ".";
	terrain::Generator G(P);
	std::vector<float> H;
	G.BuildHeights(H);
	const int N = G.VertsPerSide();
	std::vector<float> Rgb(static_cast<size_t>(N) * N * 3);
	float Lo = 1e9f, Hi = -1e9f;
	for (int Y = 0; Y < N; ++Y)
		for (int X = 0; X < N; ++X)
		{
			auto At = [&](int XX, int YY) { XX = XX < 0 ? 0 : (XX >= N ? N - 1 : XX); YY = YY < 0 ? 0 : (YY >= N ? N - 1 : YY); return H[static_cast<size_t>(YY) * N + XX]; };
			const double DX = (At(X + 1, Y) - At(X - 1, Y)) / (2.0 * P.CellMeters);
			const double DY = (At(X, Y + 1) - At(X, Y - 1)) / (2.0 * P.CellMeters);
			const double Nz = 1.0 / std::sqrt(DX * DX + DY * DY + 1.0);
			const float Hv = H[static_cast<size_t>(Y) * N + X];
			const terrain::Rgb C = G.Color(G.GridToWorld(X), G.GridToWorld(Y), Hv, 1.0 - Nz);
			float* O = &Rgb[(static_cast<size_t>(Y) * N + X) * 3];
			O[0] = C.R; O[1] = C.G; O[2] = C.B;
			Lo = Hv < Lo ? Hv : Lo; Hi = Hv > Hi ? Hv : Hi;
		}
	char Path[512];
	std::snprintf(Path, sizeof Path, "%s/heights.f32", OutDir);
	FILE* F = std::fopen(Path, "wb"); std::fwrite(H.data(), 4, H.size(), F); std::fclose(F);
	std::snprintf(Path, sizeof Path, "%s/colors.f32", OutDir);
	F = std::fopen(Path, "wb"); std::fwrite(Rgb.data(), 4, Rgb.size(), F); std::fclose(F);
	std::printf("%d %f %f %f\n", N, P.CellMeters, Lo, Hi);
	return 0;
}

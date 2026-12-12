#pragma once

// Plain C++ terrain generator (no Unreal types) so it can be unit tested and
// previewed outside the engine. Units are meters; X/Y are centered on 0.
#include <cstdint>
#include <vector>

namespace terrain
{
struct Params
{
	uint32_t Seed = 1337;
	double SizeMeters = 8192.0;   // width and depth of the playable square
	double CellMeters = 8.0;      // vertex spacing
	double HillHeight = 110.0;    // rolling hills everywhere
	double MountainHeight = 750.0; // ridged ranges on top of the hills
	double SpawnRadius = 220.0;   // flat-ish meadow around the start point
	double SpawnBlend = 650.0;    // how far the meadow fades back into hills
	double WaterLevel = -40.0;    // lakes fill basins below this height
};

struct Rgb { float R, G, B; }; // sRGB, 0..1

class Generator
{
public:
	explicit Generator(const Params& InParams);

	const Params& GetParams() const { return P; }

	// Raw height in meters at a world position (meters). Height 0 is the spawn meadow.
	double Height(double X, double Y) const;

	// Painted ground color for a point, given its height and slope (0 flat, 1 vertical).
	Rgb Color(double X, double Y, double H, double Slope) const;

	// Grid sampling helpers: vertices per side, and the world position of a grid index.
	int VertsPerSide() const;
	double GridToWorld(int I) const;

	// Fills a full height grid (row major, Y outer) of VertsPerSide()^2 samples.
	void BuildHeights(std::vector<float>& Out) const;

	// Fractal noise, about -1..1 (also used by the floating island).
	double Fbm(double X, double Y, int Octaves, double Lacunarity = 2.0, double Gain = 0.5) const;

	// 0..1: how gloomy (darker) the ground is here. Low forested regions are
	// darker; it lifts toward the mountains.
	double Gloom(double X, double Y, double H) const;

private:
	double Noise(double X, double Y) const;              // gradient noise, about -1..1
	double Ridged(double X, double Y, int Octaves) const; // 0..1, sharp crests
	double MountainMask(double X, double Y) const;        // 0..1, where ranges rise

	Params P;
	int Perm[512];
};
} // namespace terrain

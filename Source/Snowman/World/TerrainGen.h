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

// Distinct regions of the map.
enum class Zone { Wilds, Haunted, Bright, Peak, City, Desert, Fae };

// How strongly each zone applies at a point, 0..1 (soft borders).
struct ZoneWeights { double Haunted = 0, Bright = 0, Peak = 0, City = 0, Desert = 0, Fae = 0; };

// Zone centers in meters (map is centered on the start camp at 0,0).
struct ZoneLayout
{
	static constexpr double HauntedX = -2300, HauntedY = -200, HauntedR = 1500;   // dark haunted forest, west
	static constexpr double BrightX = 2300, BrightY = -1300, BrightR = 1500;      // bright magical meadows, east (under the floating island)
	static constexpr double PeakX = -1500, PeakY = 2500, PeakR = 1250;             // Wyvern Peak, north-west
	static constexpr double PeakHeight = 1900;                                    // extra height at the summit
	static constexpr double CityX = 1400, CityY = 1700, CityR = 650;              // city hub plateau, north-east
	static constexpr double CityGround = 40;                                      // plateau height
	static constexpr double DesertX = -2100, DesertY = -2850, DesertR = 950;      // dune desert, south-west
	static constexpr double DesertGround = 20;                                    // base height of the dunes
	static constexpr double FaeX = 500, FaeY = 3050, FaeR = 800;                  // Fairy Glade, far north valley
	static constexpr double ElfX = 2000, ElfY = -800, ElfR = 380;                 // elf village in Sunmeadow (ASnowmanElfVillage)
	static bool InElfVillage(double X, double Y, double Pad = 0.0) { return (X - ElfX) * (X - ElfX) + (Y - ElfY) * (Y - ElfY) < (ElfR + Pad) * (ElfR + Pad); }
};

// The sunken temple in the middle of the desert. Its own frame: origin at the
// temple's center on the flattened ground (height TempleLayout::Ground), +X
// points out of the front door toward the start camp, +Y to the left, meters.
// A ramp leaves a hole in the back of the hall floor and runs down along -X
// to a secret lair under the sand.
struct TempleLayout
{
	static constexpr double X = ZoneLayout::DesertX, Y = ZoneLayout::DesertY;
	static constexpr double Ground = ZoneLayout::DesertGround;
	static constexpr double FlatR = 80, FlatBlend = 150;   // flattened ground around it
	static constexpr double BaseHalf = 44, BaseTop = 6;    // stone platform under the hall
	static constexpr double HallHalf = 28, HallWall = 3, HallHeight = 16;
	static constexpr double HoleX0 = -21, HoleX1 = -11, HoleHalfW = 5; // ramp opening in the hall floor
	static constexpr double RampSlope = 0.5, RampHalfW = 4, RampHeight = 5;
	static constexpr double LairFloor = -60;               // relative to Ground
	static constexpr double LairHalf = 30, LairHeight = 16, LairWall = 3;

	// Facing yaw (radians) of the front door: toward the start camp.
	static double Yaw();
	static void ToLocal(double WX, double WY, double& LX, double& LY);
	static void ToWorld(double LX, double LY, double& WX, double& WY);
	// Ramp floor height (relative to Ground) at local X, for X between the hole and the lair.
	static double RampFloor(double LX) { return BaseTop + RampSlope * (LX - HoleX1); }
	// Local X where the ramp reaches the lair floor (the lair's front wall).
	static double RampEndX() { return HoleX1 + LairFloor / RampSlope - BaseTop / RampSlope; }
	static double LairCenterX() { return RampEndX() - LairWall - LairHalf; }
	// Where the ground mesh must be cut so the ramp can pass under the surface
	// (all of it inside the platform's footprint, so the hole never shows).
	static bool CutsGround(double WX, double WY, double Margin);
};

class Generator
{
public:
	explicit Generator(const Params& InParams);

	const Params& GetParams() const { return P; }

	// Raw height in meters at a world position (meters). Height 0 is the spawn meadow.
	double Height(double X, double Y) const;

	ZoneWeights Zones(double X, double Y) const;
	Zone ZoneAt(double X, double Y) const;
	// Height of Wyvern Peak's flat summit ledge (meters).
	double PeakTop() const;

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

	// Dirt trails: they leave the start camp, wind through the valleys (routed
	// around steep ground and water) and split off toward each zone, sharing
	// the trunk where they can. Distance in meters to the nearest trail center.
	double TrailDistance(double X, double Y) const;
	static constexpr double TrailHalfWidth = 4.0;  // packed dirt
	static constexpr double TrailEdge = 9.0;       // worn grass fades out by here
	const std::vector<std::vector<double>>& TrailLines() const { return Trails; } // x,y pairs

private:
	void BuildTrails();
	std::vector<std::vector<double>> Trails;            // each trail: x0,y0,x1,y1,...
	std::vector<std::vector<int>> TrailBuckets;         // segment ids per bucket
	struct Seg { double AX, AY, BX, BY; };
	std::vector<Seg> TrailSegs;
	static constexpr double BucketSize = 64.0;
	int BucketsPerSide = 0;

	double Noise(double X, double Y) const;              // gradient noise, about -1..1
	double Ridged(double X, double Y, int Octaves) const; // 0..1, sharp crests
	double MountainMask(double X, double Y) const;        // 0..1, where ranges rise

	Params P;
	int Perm[512];
};
} // namespace terrain

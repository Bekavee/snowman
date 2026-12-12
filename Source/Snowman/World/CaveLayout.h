#pragma once

// Plain C++ layout of the cave and the underground world (no Unreal types).
// A tunnel opens on a mountainside near the start, runs into the mountain and
// slopes down into a huge cavern far below the surface. Units are meters.
#include "TerrainGen.h"

#include <vector>

namespace terrain
{
struct V3 { double X, Y, Z; };

class CaveLayout
{
public:
	explicit CaveLayout(const Generator& InGen);

	// Tunnel cross-section: an arch HalfWidth wide each side and Height tall
	// above the floor line. Path points are on the floor line, every Step meters.
	static constexpr double HalfWidth = 14.0;
	static constexpr double Height = 15.0;
	static constexpr double Step = 4.0;

	const std::vector<V3>& Path() const { return Floor; }
	V3 Entrance() const { return Floor.front(); }
	double DirX() const { return DX; }
	double DirY() const { return DY; }

	// Cavern: an axis-aligned square around CenterX/Y, HalfSize wide each side.
	double CenterX = 0.0, CenterY = 0.0;
	static constexpr double HalfSize = 1200.0;
	static constexpr double FloorBase = -300.0;

	double CavernFloor(double X, double Y) const;
	double CavernCeiling(double X, double Y) const; // equals the floor at the walls
	bool InCavern(double X, double Y) const;

	// True when a point is inside the tunnel, with the arch shrunk by Margin
	// meters (used to cut the terrain and cavern surfaces where the tunnel passes).
	bool InTunnel(double X, double Y, double Z, double Margin = 0.0) const;

private:
	const Generator& Gen;
	std::vector<V3> Floor;
	double DX = 1.0, DY = 0.0;
	double MinX = 0, MaxX = 0, MinY = 0, MaxY = 0; // tunnel bounds for quick rejects
};
} // namespace terrain

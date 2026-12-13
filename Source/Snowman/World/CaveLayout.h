#pragma once

// Plain C++ layout of the cave and the underground world (no Unreal types).
// A rocky outcrop stands on open ground near the start; a short cave runs into
// it, and a portal at its back
// takes you down to a huge hellish cavern far below the surface, with a giant
// castle across from where you arrive. Units are meters.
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

	// How deep the cave runs into the mountain (level floor) before the portal.
	static constexpr double CaveDepth = 46.0;

	// Cavern: an axis-aligned square around CenterX/Y, HalfSize wide each side,
	// reached only through the portal. Roomy: hundreds of meters to the roof.
	double CenterX = 0.0, CenterY = 0.0;
	static constexpr double HalfSize = 2400.0;
	static constexpr double FloorBase = -1400.0;
	static constexpr double LavaLevel = FloorBase - 12.0;

	// Where the portal drops you (on the west side, facing east) and where the
	// hell castle stands (east side, in view from the arrival point).
	double ArrivalX() const { return CenterX - 1750.0; }
	double ArrivalY() const { return CenterY; }
	double ReturnX() const { return ArrivalX() - 30.0; } // portal back to the surface
	double CastleX() const { return CenterX + 1150.0; }
	double CastleY() const { return CenterY; }
	static constexpr double CastleR = 520.0;   // flat ground under the castle
	static constexpr double CauseHalfW = 30.0; // raised path from arrival to castle
	static constexpr double MoatInner = 380.0, MoatOuter = 450.0; // lava ring around the castle walls

	// The causeway's sideways wiggle at X, and whether a point is on it
	// (widened by Margin meters).
	double CausewayBend(double X) const;

	// The causeway is broken: lava cuts across it in a few places, each spanned
	// by a ruined stone bridge (built by ASnowmanHellRuins). A lava river runs
	// alongside it toward the castle moat.
	static constexpr int NumBreaks = 6;
	static constexpr double BreakHalf = 15.0;  // half length of each gap
	static constexpr double RiverOffset = 85.0, RiverHalfW = 16.0;
	double BreakX(int I) const;
	double CausewayHalfW(double X) const; // ragged: 15 m to CauseHalfW
	bool NearBreak(double X, double Margin) const;
	bool OnCauseway(double X, double Y, double Margin) const;

	double CavernFloor(double X, double Y) const;
	double CavernCeiling(double X, double Y) const; // equals the floor at the walls
	bool InCavern(double X, double Y) const;

	// True when a point is inside the tunnel, with the arch shrunk by Margin
	// meters (used to cut the terrain and cavern surfaces where the tunnel passes).
	bool InTunnel(double X, double Y, double Z, double Margin = 0.0) const;

	// Whether the terrain surface should be cut away here. Never, now: the cave
	// is a free-standing rocky outcrop on flat ground (kept for the terrain's call).
	static constexpr double ShellCut = 5.0;
	bool CutsGround(double, double, double) const { return false; } // the outcrop sits on the ground; nothing is cut

private:
	const Generator& Gen;
	std::vector<V3> Floor;
	double DX = 1.0, DY = 0.0;
	double MinX = 0, MaxX = 0, MinY = 0, MaxY = 0; // tunnel bounds for quick rejects
};
} // namespace terrain

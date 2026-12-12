#pragma once

// Materials built in code for the underworld (editor builds only, like the rest
// of the prototype's runtime materials; a packaged game needs real assets).
#include "CoreMinimal.h"

class UMaterialInterface;

namespace snowman_underworld
{
// Rock for procedural meshes: vertex color is the surface color, vertex alpha
// is how much it glows (lava cracks, castle windows). Two-sided.
UMaterialInterface* CaveMaterial();
// Unlit glow with a Color parameter.
UMaterialInterface* GlowSolidMaterial();
// Molten lava: unlit, Color parameter, slowly pulsing and rippling across the world.
UMaterialInterface* LavaMaterial();
// Plain lit rock with a Color parameter (rock spires, brazier pillars).
UMaterialInterface* RockMaterial();
} // namespace snowman_underworld

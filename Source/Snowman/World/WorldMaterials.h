#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

namespace snowman_world
{
// Unlit additive glow with a "Color" vector parameter (light beams). Editor builds only.
UMaterialInterface* BeamMaterial();

// Lit, world-aligned (triplanar) textured material for buildings and props,
// usable on instanced meshes. Parameters: Tex (texture), Tile (cm per repeat),
// Tint (color; used alone when HasTex is 0), HasTex (0/1). Editor builds only.
UMaterialInterface* BuildingMaterial();

// Unlit additive soft round glow for a flattened Sphere mesh lying on the ground:
// brightest in the middle, fading smoothly to nothing at the rim (light pools under
// lanterns). "Color" vector parameter. Usable on instanced meshes. Editor builds only.
UMaterialInterface* PoolMaterial();
}

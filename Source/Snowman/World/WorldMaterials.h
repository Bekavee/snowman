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
}

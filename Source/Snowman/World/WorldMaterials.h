#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

namespace snowman_world
{
// Unlit additive glow with a "Color" vector parameter (light beams). Editor builds only.
UMaterialInterface* BeamMaterial();
}

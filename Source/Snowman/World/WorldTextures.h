#pragma once

#include "CoreMinimal.h"

class UTexture2D;

namespace snowman_world
{
// Loads Content/WorldTextures/<Slot>_diff.jpg (fetched by Tools/fetch_world_textures.ps1)
// into a texture with a full mip chain, so it doesn't shimmer at a distance.
// OutAvgLuma is the image's average linear brightness. Returns null if missing.
UTexture2D* LoadWorldTexture(const FString& Slot, float& OutAvgLuma);
}

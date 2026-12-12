// Loads card pictures from Content/CardArt/<card id>.png at runtime, so new art
// can be dropped in without importing it in the editor.
#pragma once

#include "CoreMinimal.h"

struct FSlateBrush;

namespace CardArt
{
// The picture for a card, or nullptr when there is no file for it.
const FSlateBrush* Get(const FString& CardId);
}

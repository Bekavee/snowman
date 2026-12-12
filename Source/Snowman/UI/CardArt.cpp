#include "CardArt.h"

#include "Brushes/SlateImageBrush.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
struct FLoadedArt
{
	TStrongObjectPtr<UTexture2D> Texture;
	TSharedPtr<FSlateBrush> Brush;
};
}

namespace CardArt
{
const FSlateBrush* Get(const FString& CardId)
{
	static TMap<FString, FLoadedArt> Cache;
	if (const FLoadedArt* Found = Cache.Find(CardId))
	{
		return Found->Brush.Get();
	}

	FLoadedArt& Entry = Cache.Add(CardId);
	const FString Path = FPaths::ProjectContentDir() / TEXT("CardArt") / (CardId + TEXT(".png"));
	if (!FPaths::FileExists(Path))
	{
		return nullptr;
	}
	if (UTexture2D* Texture = FImageUtils::ImportFileAsTexture2D(Path))
	{
		Entry.Texture.Reset(Texture);
		Entry.Brush = MakeShared<FSlateBrush>();
		Entry.Brush->SetResourceObject(Texture);
		Entry.Brush->ImageSize = FVector2D(Texture->GetSizeX(), Texture->GetSizeY());
		Entry.Brush->DrawAs = ESlateBrushDrawType::Image;
	}
	return Entry.Brush.Get();
}
}

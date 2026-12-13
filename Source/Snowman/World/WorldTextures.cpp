#include "WorldTextures.h"

#include "Engine/Texture2D.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SnowmanTerrain.h"

namespace snowman_world
{
UTexture2D* LoadWorldTexture(const FString& Slot, float& OutAvgLuma)
{
	OutAvgLuma = 0.18f;
	// Branden's Fab packs first: Content/World/FabTextures.txt maps a slot to a
	// texture asset, "<slot> </Game/Pack/T_Name.T_Name> [average brightness]".
	{
		TArray<FString> Lines;
		if (FFileHelper::LoadFileToStringArray(Lines, *(FPaths::ProjectContentDir() / TEXT("World/FabTextures.txt"))))
		{
			for (const FString& Raw : Lines)
			{
				TArray<FString> Parts;
				Raw.TrimStartAndEnd().ParseIntoArrayWS(Parts);
				if (Parts.Num() >= 2 && !Parts[0].StartsWith(TEXT("#")) && Parts[0] == Slot)
				{
					if (UTexture2D* Asset = LoadObject<UTexture2D>(nullptr, *Parts[1]))
					{
						OutAvgLuma = Parts.Num() > 2 ? FCString::Atof(*Parts[2]) : 0.2f;
						UE_LOG(LogSnowmanWorld, Log, TEXT("World texture %s from Fab: %s"), *Slot, *Parts[1]);
						return Asset;
					}
					UE_LOG(LogSnowmanWorld, Warning, TEXT("Fab texture for %s not found: %s"), *Slot, *Parts[1]);
				}
			}
		}
	}
	const FString Path = FPaths::ProjectContentDir() / TEXT("WorldTextures") / (Slot + TEXT("_diff.jpg"));
	if (!FPaths::FileExists(Path))
	{
		UE_LOG(LogSnowmanWorld, Log, TEXT("World texture %s not found (%s); run Tools/fetch_world_textures.ps1"), *Slot, *Path);
		return nullptr;
	}
	FImage Image;
	if (!FImageUtils::LoadImage(*Path, Image))
	{
		UE_LOG(LogSnowmanWorld, Warning, TEXT("Could not read %s"), *Path);
		return nullptr;
	}
	Image.ChangeFormat(ERawImageFormat::BGRA8, EGammaSpace::sRGB);
	int32 W = static_cast<int32>(Image.SizeX), H = static_cast<int32>(Image.SizeY);
	TArray<FColor> Level(Image.AsBGRA8().GetData(), W * H);

	// Average linear brightness, from a sparse sample.
	double Sum = 0.0;
	int32 Count = 0;
	for (int32 I = 0; I < Level.Num(); I += 37)
	{
		const FLinearColor L = FLinearColor::FromSRGBColor(Level[I]);
		Sum += L.R * 0.3 + L.G * 0.59 + L.B * 0.11;
		++Count;
	}
	OutAvgLuma = Count > 0 ? FMath::Max(static_cast<float>(Sum / Count), 0.01f) : 0.18f;

	UTexture2D* Tex = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
	if (!Tex)
	{
		return nullptr;
	}
	Tex->SRGB = true;
	FTexturePlatformData* PD = Tex->GetPlatformData();
	{
		FTexture2DMipMap& Mip0 = PD->Mips[0];
		void* Data = Mip0.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Level.GetData(), Level.Num() * sizeof(FColor));
		Mip0.BulkData.Unlock();
	}
	// Box-filtered mip chain.
	while (W > 1 || H > 1)
	{
		const int32 NW = FMath::Max(W / 2, 1), NH = FMath::Max(H / 2, 1);
		TArray<FColor> Next;
		Next.SetNumUninitialized(NW * NH);
		for (int32 Y = 0; Y < NH; ++Y)
		{
			for (int32 X = 0; X < NW; ++X)
			{
				const int32 X0 = FMath::Min(X * 2, W - 1), X1 = FMath::Min(X * 2 + 1, W - 1);
				const int32 Y0 = FMath::Min(Y * 2, H - 1), Y1 = FMath::Min(Y * 2 + 1, H - 1);
				const FColor& A = Level[Y0 * W + X0];
				const FColor& B = Level[Y0 * W + X1];
				const FColor& C = Level[Y1 * W + X0];
				const FColor& D = Level[Y1 * W + X1];
				Next[Y * NW + X] = FColor((A.R + B.R + C.R + D.R + 2) / 4, (A.G + B.G + C.G + D.G + 2) / 4, (A.B + B.B + C.B + D.B + 2) / 4, 255);
			}
		}
		FTexture2DMipMap* Mip = new FTexture2DMipMap(NW, NH, 1);
		PD->Mips.Add(Mip);
		void* Data = Mip->BulkData.Lock(LOCK_READ_WRITE);
		Data = Mip->BulkData.Realloc(static_cast<int64>(Next.Num()) * sizeof(FColor));
		FMemory::Memcpy(Data, Next.GetData(), Next.Num() * sizeof(FColor));
		Mip->BulkData.Unlock();
		Level = MoveTemp(Next);
		W = NW;
		H = NH;
	}
	Tex->UpdateResource();
	UE_LOG(LogSnowmanWorld, Log, TEXT("World texture %s loaded (%dx%d, %d mips, avg %.3f)"), *Slot, Image.SizeX, Image.SizeY, PD->Mips.Num(), OutAvgLuma);
	return Tex;
}
} // namespace snowman_world

#include "SWorldNav.h"

#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

namespace
{
FString Distance(float Meters)
{
	return Meters >= 1000.f ? FString::Printf(TEXT("%.1f km"), Meters / 1000.f) : FString::Printf(TEXT("%d m"), FMath::RoundToInt(Meters));
}

void Box(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const FSlateBrush* Brush, FVector2f Pos, FVector2f Size, const FLinearColor& Color)
{
	FSlateDrawElement::MakeBox(Out, Layer, G.ToPaintGeometry(Size, FSlateLayoutTransform(Pos)), Brush, ESlateDrawEffect::None, Color);
}

void Text(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, const FString& S, FVector2f Pos, int32 Size, const FLinearColor& Color, bool bShadow = true)
{
	const FSlateFontInfo Font = FCoreStyle::GetDefaultFontStyle("Bold", Size);
	if (bShadow)
	{
		FSlateDrawElement::MakeText(Out, Layer, G.ToPaintGeometry(FVector2f(400.f, 40.f), FSlateLayoutTransform(Pos + FVector2f(1.5f, 1.5f))), S, Font, ESlateDrawEffect::None, FLinearColor(0.f, 0.f, 0.f, 0.85f));
	}
	FSlateDrawElement::MakeText(Out, Layer + 1, G.ToPaintGeometry(FVector2f(400.f, 40.f), FSlateLayoutTransform(Pos)), S, Font, ESlateDrawEffect::None, Color);
}

// Diamond outline centered on Pos.
void Diamond(FSlateWindowElementList& Out, int32 Layer, const FGeometry& G, FVector2f Pos, float R, const FLinearColor& Color, float Thick)
{
	TArray<FVector2f> Pts = { Pos + FVector2f(0, -R), Pos + FVector2f(R, 0), Pos + FVector2f(0, R), Pos + FVector2f(-R, 0), Pos + FVector2f(0, -R) };
	FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), Pts, ESlateDrawEffect::None, Color, true, Thick);
}
} // namespace

void SWorldNav::Construct(const FArguments& InArgs)
{
	State = InArgs._State;
	SetVisibility(EVisibility::HitTestInvisible);
}

int32 SWorldNav::OnPaint(const FPaintArgs& Args, const FGeometry& G, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& Out, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	if (!State.IsValid() || !State->bVisible)
	{
		return LayerId;
	}
	const FVector2f Size(G.GetLocalSize());
	// Viewport pixels to this widget's units (they differ with DPI scaling).
	const float PxToLocal = State->ViewportSize.X > 1.0 ? Size.X / static_cast<float>(State->ViewportSize.X) : 1.f;

	// Compass strip.
	const float BarW = FMath::Min(640.f, Size.X * 0.5f), BarH = 30.f;
	const FVector2f BarPos((Size.X - BarW) * 0.5f, 18.f);
	Box(Out, LayerId, G, &White, BarPos, FVector2f(BarW, BarH), FLinearColor(0.f, 0.f, 0.f, 0.45f));
	const float Span = 100.f; // degrees shown each side of center
	static const TCHAR* Dirs[] = { TEXT("N"), TEXT("NE"), TEXT("E"), TEXT("SE"), TEXT("S"), TEXT("SW"), TEXT("W"), TEXT("NW") };
	for (int32 D = 0; D < 360; D += 15)
	{
		const float Rel = FMath::UnwindDegrees(static_cast<float>(D) - State->HeadingDeg);
		if (FMath::Abs(Rel) > Span)
		{
			continue;
		}
		const float X = BarPos.X + BarW * 0.5f + Rel / Span * BarW * 0.5f;
		const bool bMajor = D % 45 == 0;
		Box(Out, LayerId + 1, G, &White, FVector2f(X - 1.f, BarPos.Y + (bMajor ? 2.f : 18.f)), FVector2f(2.f, bMajor ? 8.f : 10.f), FLinearColor(1.f, 1.f, 1.f, 0.6f));
		if (bMajor)
		{
			Text(Out, LayerId + 2, G, Dirs[D / 45], FVector2f(X - 6.f, BarPos.Y + 8.f), 11, FLinearColor(0.95f, 0.92f, 0.8f));
		}
	}
	Box(Out, LayerId + 3, G, &White, FVector2f(BarPos.X + BarW * 0.5f - 1.f, BarPos.Y - 4.f), FVector2f(2.f, BarH + 8.f), FLinearColor(1.f, 0.85f, 0.4f, 0.9f));

	const FVector2f Center = Size * 0.5f;
	for (const FNavMarker& M : State->Markers)
	{
		const FString Label = FString::Printf(TEXT("%s  %s"), *M.Label, *Distance(M.Meters));

		// On the compass.
		if (FMath::Abs(M.RelYaw) <= Span)
		{
			const float X = BarPos.X + BarW * 0.5f + M.RelYaw / Span * BarW * 0.5f;
			Diamond(Out, LayerId + 4, G, FVector2f(X, BarPos.Y + BarH * 0.5f), 7.f, M.Color, 3.f);
		}

		if (M.bOnScreen)
		{
			// Marker over the place itself.
			const FVector2f P = FVector2f(M.Screen) * PxToLocal;
			Diamond(Out, LayerId + 4, G, P, 11.f, M.Color, 3.f);
			Text(Out, LayerId + 5, G, Label, P + FVector2f(16.f, -10.f), 14, M.Color);
		}
		else
		{
			// Arrow at the screen edge, pointing toward it.
			const float A = FMath::DegreesToRadians(M.RelYaw);
			const FVector2f Dir(FMath::Sin(A), -FMath::Cos(A)); // 0 = up the screen, + = right
			const FVector2f Edge(Size.X * 0.5f - 70.f, Size.Y * 0.5f - 70.f);
			const float T = FMath::Min(FMath::Abs(Dir.X) > 1e-3f ? Edge.X / FMath::Abs(Dir.X) : 1e6f, FMath::Abs(Dir.Y) > 1e-3f ? Edge.Y / FMath::Abs(Dir.Y) : 1e6f);
			const FVector2f Tip = Center + Dir * T;
			const FVector2f Side(-Dir.Y, Dir.X);
			TArray<FVector2f> Arrow = { Tip - Dir * 26.f + Side * 14.f, Tip, Tip - Dir * 26.f - Side * 14.f, Tip - Dir * 16.f, Tip - Dir * 26.f + Side * 14.f };
			FSlateDrawElement::MakeLines(Out, LayerId + 4, G.ToPaintGeometry(), Arrow, ESlateDrawEffect::None, M.Color, true, 4.f);
			const FVector2f LabelAt = Tip - Dir * 48.f + FVector2f(Dir.X < 0.f ? 4.f : -120.f, -8.f);
			Text(Out, LayerId + 5, G, Label, LabelAt, 13, M.Color);
		}
	}
	return LayerId + 6;
}

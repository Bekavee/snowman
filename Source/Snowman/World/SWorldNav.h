#pragma once

#include "CoreMinimal.h"
#include "Brushes/SlateColorBrush.h"
#include "Widgets/SLeafWidget.h"

// One place shown on the compass and on screen.
struct FNavMarker
{
	FString Label;
	FLinearColor Color = FLinearColor::White;
	FVector2D Screen = FVector2D::ZeroVector; // viewport pixels, valid when bOnScreen
	bool bOnScreen = false;
	float Meters = 0.f;
	float RelYaw = 0.f; // degrees from where the camera faces, -180..180 (+ = to the right)
};

struct FNavState
{
	TArray<FNavMarker> Markers;
	float HeadingDeg = 0.f; // camera yaw, 0 = +X (north on our map)
	FVector2D ViewportSize = FVector2D(1920.0, 1080.0);
	bool bVisible = true;
};

// World navigation overlay: a compass strip at the top with markers, labels with
// distance over places that are on screen, and arrows at the screen edge that
// point to places that are behind or beside you.
class SWorldNav : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SWorldNav) {}
		SLATE_ARGUMENT(TSharedPtr<FNavState>, State)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
		FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(100.0, 100.0); }

private:
	TSharedPtr<FNavState> State;
	FSlateColorBrush White = FSlateColorBrush(FLinearColor::White);
};

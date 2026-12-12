// Start-of-game screen: pick a cosmetic race. Any race can play any class.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "SnowmanVisuals.h"

DECLARE_DELEGATE_OneParam(FOnRacePicked, SnowmanVisuals::ERace);

class SRacePicker : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRacePicker) {}
		SLATE_EVENT(FOnRacePicked, OnPicked)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }

private:
	FOnRacePicked OnPicked;
};

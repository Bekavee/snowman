// Start-of-game screen: pick a cosmetic race and a weapon. Any race can play any class.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "SnowmanVisuals.h"

DECLARE_DELEGATE_TwoParams(FOnRacePicked, SnowmanVisuals::ERace, SnowmanVisuals::EWeapon);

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
	SnowmanVisuals::ERace Race = SnowmanVisuals::ERace::Human;
	SnowmanVisuals::EWeapon Weapon = SnowmanVisuals::EWeapon::Common;
};

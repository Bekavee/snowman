// The backpack (B): wands, the Relic chest and the card collection with a deck builder.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

struct FPlayerProfile;
class SBox;

DECLARE_DELEGATE(FOnBackpackEvent);

class SBackpack : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SBackpack) {}
		SLATE_ARGUMENT(TSharedPtr<FPlayerProfile>, Profile)
		SLATE_EVENT(FOnBackpackEvent, OnClose)
		SLATE_EVENT(FOnBackpackEvent, OnWandChanged) // wand or armor changed: refresh the body
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void Rebuild();
	TSharedRef<SWidget> MakeWands();
	TSharedRef<SWidget> MakeGear();
	TSharedRef<SWidget> MakeCards();

	TSharedPtr<FPlayerProfile> Profile;
	FOnBackpackEvent OnClose;
	FOnBackpackEvent OnWandChanged;
	TSharedPtr<SBox> Content;
	FString Message;
};

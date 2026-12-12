// The backpack (B), in tabs cycled with the arrows at the top: Backpack (weapons and
// armor), Deck (spells) and Character (health, damage, resist).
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
	enum class ETab : uint8 { Backpack, Deck, Character, Count };
	void Rebuild();
	void Cycle(int32 Dir);
	static const TCHAR* TabName(ETab T);
	TSharedRef<SWidget> MakeArrow(bool bRight);
	TSharedRef<SWidget> MakeDeckInfo();
	TSharedRef<SWidget> MakeCupSlot();
	TSharedRef<SWidget> MakeCharacter();
	TSharedRef<SWidget> MakeWands();
	TSharedRef<SWidget> MakeGear();
	TSharedRef<SWidget> MakeCards();

	TSharedPtr<FPlayerProfile> Profile;
	FOnBackpackEvent OnClose;
	FOnBackpackEvent OnWandChanged;
	TSharedPtr<SBox> Content;
	FString Message;
	ETab Tab = ETab::Backpack;
	uint8 WeaponTypeFilter = 0; // SnowmanVisuals::EWeaponType shown in the weapon list
	uint8 SpellFilter = 1; // SnowmanDuel::Element shown on the Deck tab (starts on Fire)
};

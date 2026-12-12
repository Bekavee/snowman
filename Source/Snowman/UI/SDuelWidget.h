// The duel screen, built in Slate so the prototype needs no widget assets.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class FDuelSession;
namespace SnowmanDuel { struct CardDef; }

// One card face at any size (S = 1 is hand size, 150 x 215). Shared with the backpack.
TSharedRef<SWidget> MakeCardFace(const SnowmanDuel::CardDef& Card, int32 Cost, const FString& Footer, float S, bool bDim);
class SBox;

class SDuelWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDuelWidget) {}
		SLATE_ARGUMENT(TSharedPtr<FDuelSession>, Session)
		SLATE_EVENT(FSimpleDelegate, OnLeave)
		SLATE_EVENT(FSimpleDelegate, OnFlee)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;
	virtual bool SupportsKeyboardFocus() const override { return true; }
	virtual FReply OnKeyDown(const FGeometry& MyGeometry, const FKeyEvent& InKeyEvent) override;

private:
	void Rebuild();
	TSharedRef<SWidget> MakeCombatantPanel(int32 Index);
	TSharedRef<SWidget> MakeCard(int32 HandIndex);
	TSharedRef<SWidget> MakePlayerBar();
	TSharedRef<SWidget> MakeLog();
	TSharedRef<SWidget> MakeResult();
	TSharedRef<SWidget> MakeSpotlight();

	TWeakPtr<FDuelSession> Session;
	FSimpleDelegate OnLeave;
	FSimpleDelegate OnFlee;
	TSharedPtr<SBox> Content;
	uint32 BuiltVersion = 0;
};

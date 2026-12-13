#include "SnowmanTownsfolk.h"

#include "Engine/World.h"
#include "NpcActor.h"
#include "SnowmanTerrain.h"

namespace
{
struct FTrade
{
	const TCHAR* Title;
	const TCHAR* Line1;
	const TCHAR* Line2;
};

const FTrade CityTrades[] = {
	{ TEXT("Blacksmith"), TEXT("Steel's dear since the roads went bad. Everything I forge goes to the palace guard first."), TEXT("Come back when my shelves aren't bare. I'll have something with an edge on it.") },
	{ TEXT("Armorer"), TEXT("Plate, mail, boiled leather. If it stops a blade, I've stitched or hammered it."), TEXT("The arena fighters keep me in business. Half of them come back with my work in pieces.") },
	{ TEXT("Alchemist"), TEXT("Mind the green flasks. And the blue ones. Actually, mind all of them."), TEXT("The rain gets into everything here. My powders clump if I so much as look at a cloud.") },
	{ TEXT("Baker"), TEXT("Rye loaves, honey buns, pies with whatever the hunters bring in. Mostly mutton. Mostly."), TEXT("The lanterns on this street were lit by my grandmother's grandmother, they say. I don't believe it either.") },
	{ TEXT("Fishmonger"), TEXT("Fresh from the lakes this morning. Well. Yesterday morning."), TEXT("Don't buy eels near the Haunted Forest. They glow, and not in the good way.") },
	{ TEXT("Spice Merchant"), TEXT("Ember pepper from the desert, frost mint from the peaks. A pinch of each and you'll see the moons in daylight."), TEXT("The desert caravans stopped coming. Something in the sand, they say.") },
	{ TEXT("Clothier"), TEXT("Cloaks for the rain, silks for the palace, and wool for everyone in between."), TEXT("Red sells best. Something about the arena crowds.") },
	{ TEXT("Jeweler"), TEXT("Gems from under the mountains. Some of them hum at night. I charge extra for those."), TEXT("A Relic? No, no. Those don't pass through shops. You bleed for those.") },
	{ TEXT("Fletcher"), TEXT("Arrows straight as the king's avenue. Straighter, honestly."), TEXT("The wyvern on the peak took my brother's cart. I'd pay well to see it brought down.") },
	{ TEXT("Herbalist"), TEXT("Moss from the Fairy Glade, roots from the elf woods. Good for wounds, better for tea."), TEXT("The elves won't trade with just anyone. Bring them something living, not something dead.") },
	{ TEXT("Tanner"), TEXT("Hides from the wilds. Bring me pelts and I'll pay in coin, not promises."), TEXT("Smell? What smell?") },
	{ TEXT("Candlemaker"), TEXT("Every lantern in this city burns wax or crystal. Guess which one I sell."), TEXT("The crystal lamps are the mage tower's doing. Never needs trimming, they say. Bad for business.") },
	{ TEXT("Cartographer"), TEXT("Maps of the whole realm. Mostly accurate. The underworld ones are guesswork."), TEXT("They say there's a castle down below. Burning. Huge. I'll draw it once someone comes back to describe it.") },
	{ TEXT("Innkeeper"), TEXT("Warm beds, hot stew, and stories louder than the rain."), TEXT("Duelists drink free on the nights they win in the arena. Lose, and you pay double.") },
};

const FTrade ElfTrades[] = {
	{ TEXT("Grove Warden"), TEXT("Walk softly. The great trees remember every footstep."), TEXT("The bridges up there are older than your city's walls. They have never once fallen.") },
	{ TEXT("Moonwell Keeper"), TEXT("The well catches the blue moon's light and keeps it. Drink, and you'll dream of stars."), TEXT("When the red moon rises full, the water goes still. We do not speak during those nights.") },
	{ TEXT("Steed Tender"), TEXT("The unicorns let you near if your hands are empty and your heart is quiet."), TEXT("Never cut a unicorn's mane. Never. Not even a little.") },
	{ TEXT("Loremaster"), TEXT("Every pavilion holds a story carved in its stone. Read them slowly."), TEXT("The cards you fight with are older than any of us. Some say they choose their owners.") },
	{ TEXT("Bowyer"), TEXT("Elm for the limbs, moonsilk for the string. A bow should sing, not snap."), TEXT("The trickster folk at the edge of the village keep stealing my arrows. They return them painted.") },
	{ TEXT("Weaver"), TEXT("Moonsilk is spun at night. In daylight it frays."), TEXT("The fairy folk of the glade send us thread in spring. We send them honey.") },
	{ TEXT("Healer"), TEXT("Sit. Breathe. The forest mends what it can."), TEXT("Nature magic does not strike. It restores. Remember that, if you choose that path.") },
	{ TEXT("Scout"), TEXT("Chimeras have been seen past the meadows. Lion, goat, serpent, all at once."), TEXT("If you find one sleeping, let it sleep.") },
	{ TEXT("Elder"), TEXT("Few outsiders find this place. Fewer are welcome. You seem... tolerable."), TEXT("The floating island above the meadow was once tethered here. Something cut it loose.") },
};

const TCHAR* HumanFirst[] = { TEXT("Aldric"), TEXT("Brenna"), TEXT("Cormac"), TEXT("Della"), TEXT("Edwin"), TEXT("Freya"), TEXT("Garrick"), TEXT("Hilde"), TEXT("Ivo"), TEXT("Jessa"), TEXT("Konrad"), TEXT("Liesl"), TEXT("Marten"), TEXT("Nell"), TEXT("Osric"), TEXT("Petra"), TEXT("Roland"), TEXT("Sabine"), TEXT("Tobin"), TEXT("Wynn") };
const TCHAR* HumanLast[] = { TEXT("Ashford"), TEXT("Brightwater"), TEXT("Coldbrook"), TEXT("Dunmore"), TEXT("Fairweather"), TEXT("Greaves"), TEXT("Hollins"), TEXT("Marsh"), TEXT("Redfern"), TEXT("Thorne"), TEXT("Vance"), TEXT("Wick") };
const TCHAR* ElfFirst[] = { TEXT("Aelith"), TEXT("Caelan"), TEXT("Elowen"), TEXT("Faelar"), TEXT("Ilyra"), TEXT("Lirael"), TEXT("Naeris"), TEXT("Sylvar"), TEXT("Thalion"), TEXT("Vaelis"), TEXT("Yllan"), TEXT("Seren") };
const TCHAR* ElfLast[] = { TEXT("of the Third Bough"), TEXT("Moonwhisper"), TEXT("Dawnleaf"), TEXT("Silverbark"), TEXT("Starbrook"), TEXT("of the Quiet Root") };
} // namespace

namespace snowman_town
{
int32 SpawnFolk(UWorld* World, const TArray<FFolkSpot>& Spots, int32 Seed)
{
	if (!World)
	{
		return 0;
	}
	FRandomStream Rng(Seed);
	int32 Count = 0;
	// Bodies: every installed Paragon hero that passes for a townsperson, each in
	// a different outfit from its pack's skins (successive uses of a hero take the
	// next outfit), with its own height and build. The deck is reshuffled when
	// it runs out and never repeats a hero twice in a row.
	using SnowmanVisuals::EBody;
	const TArray<EBody> CityBodies = { EBody::Greystone, EBody::Greystone, EBody::Greystone, EBody::Countess, EBody::Countess,
		EBody::Kwang, EBody::Kwang, EBody::Sparrow, EBody::Sparrow, EBody::Shinbi, EBody::Shinbi, EBody::Grux };
	const TArray<EBody> ElfBodies = { EBody::Sparrow, EBody::Sparrow, EBody::Sparrow, EBody::Shinbi, EBody::Shinbi, EBody::Shinbi,
		EBody::Countess, EBody::Countess };
	TArray<EBody> CityDeck, ElfDeck;
	TMap<EBody, int32> NextLook;
	EBody LastBody = EBody::Manny;
	auto Draw = [&Rng, &LastBody](TArray<EBody>& Deck, const TArray<EBody>& Pool)
	{
		if (Deck.Num() == 0)
		{
			Deck = Pool;
			for (int32 I = Deck.Num() - 1; I > 0; --I)
			{
				Deck.Swap(I, Rng.RandRange(0, I));
			}
		}
		int32 DeckAt = Deck.Num() - 1;
		for (int32 I = Deck.Num() - 1; I >= 0 && Deck[DeckAt] == LastBody; --I)
		{
			DeckAt = I;
		}
		const EBody Got = Deck[DeckAt];
		Deck.RemoveAt(DeckAt);
		LastBody = Got;
		return Got;
	};
	int32 CityTrade = Rng.RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(CityTrades)) - 1), ElfTrade = 0;
	for (const FFolkSpot& Spot : Spots)
	{
		FNpcInfo Info;
		const FTrade* Trade = nullptr;
		if (Spot.Kind == EFolk::Elf)
		{
			Trade = &ElfTrades[ElfTrade++ % static_cast<int32>(UE_ARRAY_COUNT(ElfTrades))];
			Info.Name = FString::Printf(TEXT("%s %s"), ElfFirst[Rng.RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(ElfFirst)) - 1)], ElfLast[Rng.RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(ElfLast)) - 1)]);
			Info.Race = SnowmanVisuals::ERace::Elf;
			Info.Body = Draw(ElfDeck, ElfBodies);
			// Elves run tall and slender.
			const float W = Rng.FRandRange(0.88f, 0.98f);
			Info.BodyScale = FVector(W, W, Rng.FRandRange(1.02f, 1.1f));
		}
		else
		{
			Trade = &CityTrades[CityTrade++ % static_cast<int32>(UE_ARRAY_COUNT(CityTrades))];
			Info.Name = FString::Printf(TEXT("%s %s"), HumanFirst[Rng.RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(HumanFirst)) - 1)], HumanLast[Rng.RandRange(0, static_cast<int32>(UE_ARRAY_COUNT(HumanLast)) - 1)]);
			Info.Race = SnowmanVisuals::ERace::Human;
			Info.Body = Draw(CityDeck, CityBodies);
			const float W = Rng.FRandRange(0.92f, 1.12f) * (Info.Body == EBody::Grux ? 0.82f : 1.f);
			Info.BodyScale = FVector(W, W, Rng.FRandRange(0.93f, 1.07f) * (Info.Body == EBody::Grux ? 0.82f : 1.f));
		}
		Info.bCustomBody = true;
		Info.bWand = false;
		Info.Look = NextLook.FindOrAdd(Info.Body)++;
		Info.Title = Trade->Title;
		Info.Greeting = { Trade->Line1, Trade->Line2 };
		const FTransform T(FRotator(0.f, Spot.Yaw, 0.f), Spot.At);
		if (ANpcActor* Npc = World->SpawnActorDeferred<ANpcActor>(ANpcActor::StaticClass(), T))
		{
			Npc->SetInfo(Info);
			Npc->FinishSpawning(T);
			++Count;
		}
	}
	UE_LOG(LogSnowmanWorld, Log, TEXT("Townsfolk: %d spawned"), Count);
	return Count;
}
}

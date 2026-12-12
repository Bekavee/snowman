# Snowman

Prototype of a third person, card-duel looter MMO, built in Unreal Engine 5.8 (C++, no Blueprints yet).

- `Source/Snowman/Duel/` - the duel rules in plain C++ (no Unreal types). Tests: `Tests/DuelCoreTests.cpp`
  (`g++ -std=c++17 -I Source/Snowman/Duel Tests/DuelCoreTests.cpp Source/Snowman/Duel/DuelCore.cpp`).
- `Source/Snowman/Game/` - explorer character, enemy encounters, duel staging and effects.
- `Source/Snowman/UI/` - Slate screens: duel, race picker, card art loader.
- `Content/CardArt/` - card pictures, loaded at runtime by card id. See CREDITS.txt for licenses.
- `Content/Characters/Mannequins/` - Epic's mannequin from the engine templates (placeholder bodies). Not in git: copy it from
  `<Engine>/Templates/TemplateResources/High/Characters/Content/Mannequins`.

Build: `<Engine>\Engine\Build\BatchFiles\Build.bat SnowmanEditor Win64 Development -Project="<path>\Snowman.uproject" -WaitMutex`

## World (terrain)

- `Source/Snowman/World/TerrainGen.*` - terrain generator in plain C++ (hills, ridged mountain ranges, painted colors).
  Tests: `g++ -std=c++17 -I Source/Snowman/World Tests/TerrainGenTests.cpp Source/Snowman/World/TerrainGen.cpp`.
- `Source/Snowman/World/SnowmanTerrain.*` - builds the 8 km terrain at runtime as procedural mesh chunks, plus a lake surface.
- `Source/Snowman/World/SnowmanWorldGameMode.*` - the normal game mode on the terrain. Launch:
  `UnrealEditor.exe Snowman.uproject /Engine/Maps/Templates/Template_Default?game=/Script/Snowman.SnowmanWorldGameMode -game -windowed`
  F toggles fly mode (Space up, Left Ctrl down, Shift fast). `-TerrainSeed=N` makes a different world.
- `Source/Snowman/World/SnowmanWeather.*` - changing weather (clear, overcast, rain, storm with lightning, snowfall).
  Rain turns to snow high in the mountains, ground gets wet, snow settles. N = next weather, `-Weather=Rain|Storm|Snow|Overcast|Clear`.
  Also day/night (20 min day, starts at dusk): two moons, stars, night mist. T = +3 hours, `-Time=<hour>`, `-DayMinutes=<n>`.
- `Source/Snowman/World/SnowmanFloatingIsland.*` - floating island about 1.1 km up, northeast-ish of the start (reach it with fly mode).
- `Source/Snowman/World/CaveLayout.*`, `SnowmanUnderworld.*` - cave mouth on a mountainside about 950 m from the start, a 1.5 km tunnel
  down to a hellish cavern 300 m underground (obsidian, lava cracks, hellfire spikes, lava lake, falling embers). `-Start=Cave|Underworld|Island` spawns you there.
- `Source/Snowman/World/SWorldNav.*` - compass, on-screen markers with distance, edge arrows (cave, floating island, start camp; "Way out" underground).
  A tall orange light beam marks the cave mouth.
- Zones (`terrain::ZoneLayout` in TerrainGen.h): Haunted Forest (west), Sunmeadow (east, under the island), Wyvern Peak (north-west),
  City hub (north-east). `SnowmanCity` builds the city, `SnowmanLamps` the lanterns, campfires and street lamps.
- `Tools/fetch_world_textures.ps1` - downloads CC0 ground photo textures (Poly Haven) into `Content/WorldTextures/` (gitignored);
  the terrain blends them over its painted colors when present.
- `Tools/fetch_world_models.ps1` + `Tools/import_world_models.py` - CC0 Poly Haven trees, rocks, bushes, logs: download, then import
  (`UnrealEditor-Cmd.exe Snowman.uproject -run=pythonscript -script=<abs path>/Tools/import_world_models.py`).
  `SnowmanScatter` places them over the terrain at startup. Imported assets are gitignored (PC only).
- `Tools/terrain_preview/` - renders preview pictures of the terrain without Unreal.

## Interaction (loot, chests, NPCs, spell trainers)

- `Source/Snowman/Interact/LootTable.*` - loot rolls in plain C++ (Common / Legendary / Relic odds, gold, spell scrolls).
  Tests: `g++ -std=c++17 -I Source/Snowman/Interact Tests/LootTableTests.cpp Source/Snowman/Interact/LootTable.cpp`.
- `Interactable` (base), `LootDrop` (loot on the ground with a tier-colored beam), `LootChest` (opens and spills loot),
  `NpcActor` (talk, one-time gifts, spell trainers). `InteractionSystem` is the E key, the prompt, loot feed, gold and NPC window.
- Press E next to something to use it. Picked-up gear goes into the backpack (duplicates are salvaged for gold).
  Learned spells go into the collection, so they can be put in a deck on the backpack's Deck tab.
- A test camp spawns to the left of the start: a Wooden and a Gilded chest, loot in front of you, Old Maren (gift of
  100 gold) and two trainers (Storm and Stone). Beaten enemy groups drop spoils on the ground.

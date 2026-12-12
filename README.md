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
- `Tools/terrain_preview/` - renders preview pictures of the terrain without Unreal.

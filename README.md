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

import sys
# region: (levels, aura rgb, element)
R = {
 'Wilds':     ((1,10),  (0.55,0.45,0.25),'Earth'),
 'Bright':    ((5,15),  (0.95,0.8,0.35),'Nature'),
 'Fae':       ((10,20), (0.6,0.9,1.0),'Nature'),
 'Haunted':   ((15,28), (0.35,0.9,0.75),'Shadow'),
 'Desert':    ((20,32), (1.0,0.6,0.2),'Fire'),
 'Peak':      ((30,42), (0.6,0.8,1.0),'Frost'),
 'Island':    ((38,48), (0.7,0.6,1.0),'Storm'),
 'Underworld':((42,50), (1.0,0.25,0.05),'Fire'),
}
# kind -> region -> names (each name is one mob type)
K = {
 'ogre': {
  'Wilds':['Hill Ogre','Bog Ogre','Ogre Brute','Ogre Bonecrusher','Stumpjaw Ogre'],
  'Haunted':['Gravecaller Ogre','Rotgut Ogre','Hollow-Eyed Ogre'],
  'Desert':['Dune Ogre','Sunscorched Ogre','Ogre Slaver'],
  'Peak':['Frost Ogre','Rimehide Ogre','Ogre Avalanche-Lord'],
  'Underworld':['Cinder Ogre','Ogre Hellwarden'],
 },
 'orc': {
  'Wilds':['Orc Raider','Orc Skirmisher','Orc Axeman','Orc Scout','Orc Warcaller','Orc Bloodsworn'],
  'Bright':['Orc Poacher','Orc Trapper','Orc Horse-Thief'],
  'Haunted':['Orc Gravedigger','Deathmarked Orc','Orc Hexblade'],
  'Desert':['Sand Orc Raider','Orc Sunreaver','Orc Dune-Rider','Orc Slavemaster','Orc Scorpion-Tamer'],
  'Peak':['Frostfang Orc','Orc Icebreaker','Orc Peak-Warden'],
  'Underworld':['Ashborn Orc','Orc Pit-Fighter','Orc Brimstone Zealot'],
 },
 'troll': {
  'Wilds':['River Troll','Moss Troll','Bridge Troll','Cave Troll'],
  'Haunted':['Bog Troll','Fen Troll','Barrow Troll','Rot Troll'],
  'Desert':['Sand Troll','Ash Troll'],
  'Peak':['Snow Troll','Ice Troll','Crag Troll','Glacier Troll'],
  'Island':['Sky Troll','Stormhide Troll','Cloudbreaker Troll'],
  'Underworld':['Magma Troll','Hellbog Troll'],
 },
 'cyclops': {
  'Wilds':['Wandering Cyclops','Cyclops Herder'],
  'Desert':['Cyclops of the Dunes','Sunblind Cyclops'],
  'Peak':['Frost Cyclops','Cyclops Stonehurler','Elder Cyclops'],
  'Island':['Storm Cyclops','Thunder-Eye Cyclops'],
  'Underworld':['Forge Cyclops','Cyclops Hellsmith'],
 },
 'wraith': {
  'Haunted':['Wraith','Hollow Wraith','Bound Wraith','Lantern Wraith','Wraith of the Mire','Grave Wraith','Weeping Wraith'],
  'Desert':['Sand Wraith','Tomb Wraith'],
  'Peak':['Frost Wraith','Whiteout Wraith'],
  'Underworld':['Ember Wraith','Wraith of Cinders'],
 },
 'ghoul': {
  'Haunted':['Ghoul','Grave Ghoul','Bone Gnawer','Ghoul Packleader','Barrow Ghoul','Swamp Ghoul','Corpse Eater','Ghoul Matron'],
  'Desert':['Dune Ghoul','Tomb Ghoul','Sun-Dried Ghoul'],
  'Peak':['Frozen Ghoul','Ice-Bitten Ghoul'],
  'Underworld':['Charred Ghoul','Ghoul of the Pit','Ash Ghoul'],
 },
 'banshee': {
  'Haunted':['Banshee','Keening Banshee','Veiled Banshee','Banshee of the Fen','Mourning Bride'],
  'Fae':['Fallen Fae Banshee','Moonless Banshee'],
  'Peak':['Snow Banshee','Howling Banshee'],
 },
 'walking shrine': {
  'Haunted':['Walking Shrine','Bleeding Shrine','Shrine of Hungry Candles','Pilgrim-Eater Shrine'],
  'Desert':['Sun Shrine','Shrine of the Buried King'],
  'Underworld':['Hellfire Shrine','Shrine of Chains'],
 },
 'lizard': {
  'Desert':['Dune Monitor','Sand Skink','Spitting Lizard','Scorchback Lizard','Dune Basilisk','Glassback Lizard','Ironscale Lizard','Desert Drakeling'],
  'Wilds':['Marsh Lizard','Rock Lizard'],
  'Underworld':['Magma Salamander','Cinder Lizard','Obsidian Basilisk'],
  'Haunted':['Bog Newt','Grave Lizard'],
 },
 'mummy': {
  'Desert':['Mummy','Tomb Guardian','Mummy Priest','Wrapped Sentinel','Sun-Cursed Mummy','Mummified Noble','Mummy Archivist','Embalmed Hound-Keeper'],
  'Haunted':['Bog Mummy','Peat-Wrapped Dead'],
 },
 'sky sentinel': {
  'Island':['Sky Sentinel','Cloud Warden','Aether Sentinel','Tempest Guard','Sentinel of the Spire','Stormcaller Sentinel'],
  'Peak':['Summit Sentinel','Rime Sentinel'],
 },
 'stone giant': {
  'Island':['Stone Giant','Floating-Rock Giant','Skystone Colossus','Rune-Carved Giant'],
  'Peak':['Mountain Giant','Granite Giant','Frostcap Giant'],
  'Wilds':['Hill Giant'],
  'Underworld':['Basalt Giant','Obsidian Colossus'],
 },
 'leprechaun': {
  'Bright':['Leprechaun Trickster','Leprechaun Cobbler','Gold-Hoarder Leprechaun','Leprechaun Prankster','Clover Thief'],
  'Fae':['Fae Trickster','Mischief-Maker'],
 },
 'unicorn': {
  'Bright':['Meadow Unicorn','Silver Unicorn','Unicorn Foal'],
  'Fae':['Moon Unicorn','Glade Unicorn','Starmane Unicorn'],
 },
 'lava worm': {
  'Underworld':['Lava Worm','Magma Wyrm','Cinder Burrower','Lava Leviathan','Molten Serpent','Ash Crawler'],
 },
}

extra = {
 'ogre': {'Bright':['Meadow Ogre','Flower-Crusher Ogre'], 'Fae':['Ogre Fae-Hunter']},
 'troll': {'Bright':['Brook Troll','Thornback Troll'], 'Fae':['Thorn Troll','Briar Troll']},
 'lizard': {'Bright':['Sunbask Lizard','Meadow Skink'], 'Fae':['Glimmer Newt','Fae Salamander']},
 'ghoul': {'Wilds':['Roadside Ghoul','Starved Ghoul']},
 'wraith': {'Fae':['Dusk Wraith','Will-o-Wraith']},
 'stone giant': {'Bright':['Standing-Stone Giant']},
 'cyclops': {'Bright':['Shepherd Cyclops'], 'Haunted':['Blind Cyclops','Gravehill Cyclops']},
 'sky sentinel': {'Underworld':['Fallen Sentinel']},
 'mummy': {'Underworld':['Burnt Mummy']},
 'orc': {'Fae':['Orc Glade-Burner']},
}
for k,v in extra.items():
    for r,n in v.items():
        K[k].setdefault(r,[]).extend(n)

more = {
 'zombie': {'Haunted':['Zombie','Shambling Corpse','Bloated Zombie','Drowned Zombie','Plague Zombie','Zombie Gravekeeper','Swamp Walker','Headless Wanderer'], 'Wilds':['Roadside Corpse']},
 'skeleton': {'Haunted':['Skeleton Warrior','Skeleton Archer','Rattling Bones','Skeleton Knight','Barrow Skeleton','Bonecaller'], 'Desert':['Sun-Bleached Skeleton','Tomb Skeleton'], 'Underworld':['Burning Skeleton']},
 'evil fairy': {'Fae':['Wicked Pixie','Thorn Sprite','Nightshade Fairy','Fae Hexer','Bloodwing Pixie','Glimmer Thief','Moth Fairy','Fae Queen\'s Wasp']},
 'hell brute': {'Underworld':['Hell Brute','Pit Fiend','Brimstone Bull','Chain Demon','Gatebreaker','Demon of the Bridge']},
 'hell sorcerer': {'Underworld':['Hell Sorcerer','Flame Witch','Ram Warlock','Ember Priestess','Soulburner']},
 'plague reaper': {'Haunted':['Plague Reaper','Crow Herald','Carrion Prophet']},
 'chitin stalker': {'Desert':['Chitin Stalker','Dune Scuttler','Sand Burrower','Glass Mantis']},
 'mushroom demon': {'Fae':['Mushroom Demon','Sporefiend','Toadstool Horror']},
}
for k,v in more.items():
    K.setdefault(k,{})
    for r,n in v.items():
        K[k].setdefault(r,[]).extend(n)

packs = {
 'grimhound': {'Haunted':['Grimhound','Grave Hound','Hellhound Whelp','Barghest','Black Shuck']},
 'demonic spider': {'Haunted':['Tomb Spider','Widow of the Fen','Bone Weaver'], 'Underworld':['Demonic Spider','Brimstone Broodmother']},
 'centaur': {'Wilds':['Centaur Outrider','Centaur Spearman','Wild Centaur'], 'Bright':['Meadow Centaur','Centaur Huntress','Centaur Elder']},
 'reptilian': {'Wilds':['Marsh Reptilian','Scaled Brute'], 'Desert':['Reptilian Warrior','Sandscale Hunter','Reptilian Shaman','Basilisk-Kin']},
 'blossom drake': {'Bright':['Blossom Drake','Petalwing Drake','Elder Blossom Drake']},
 'swordfiend': {'Wilds':['Swordfiend','Bandit Fiend','Fiend Duelist','Rusted Blade Fiend']},
 'draconic sorceress': {'Fae':['Draconic Sorceress','Scaled Enchantress','Dragonblood Witch']},
 'dragon demon': {'Underworld':['Infernal Dragon Demon','Ashwing Fiend','Hellspawn Drake']},
}
for k,v in packs.items():
    K.setdefault(k,{})
    for r,n in v.items():
        K[k].setdefault(r,[]).extend(n)
friendly = {'leprechaun','unicorn'}
rows=[]
for kind, regs in K.items():
    for reg, names in regs.items():
        (lo,hi),aura,el = R[reg]
        n=len(names)
        for i,name in enumerate(names):
            # spread levels across the region band; later names are tougher
            a = lo + (hi-lo)*i//max(n,1)
            b = min(hi, a + max(2,(hi-lo)//max(n-1,1)+1))
            scale = 1.0 + 0.25*i/max(n-1,1)
            rows.append((name,kind,reg,a,b,scale,aura,el,kind not in friendly))
out=sys.argv[1]
with open(out+'/MobRoster.cpp','w') as f:
    f.write('// Generated by Tools/make_mob_roster.py (python Tools/make_mob_roster.py Source/Snowman/World). Each row is\n// one named creature: which body kind it uses, where it lives, its level\n// range, size multiplier, aura color and element.\n#include "MobRoster.h"\n\nnamespace MobRoster\n{\nconst TArray<FMobType>& All()\n{\n\tstatic const TArray<FMobType> Types = {\n')
    for (name,kind,reg,a,b,scale,aura,el,host) in rows:
        f.write('\t\t{ TEXT("%s"), TEXT("%s"), ERegion::%s, %d, %d, %.2ff, FLinearColor(%.2ff, %.2ff, %.2ff), TEXT("%s"), %s },\n' % (name,kind,reg,a,b,scale,aura[0],aura[1],aura[2],el,'true' if host else 'false'))
    f.write('\t};\n\treturn Types;\n}\n\nTArray<const FMobType*> Find(const TCHAR* Kind, ERegion Region)\n{\n\tTArray<const FMobType*> Out;\n\tfor (const FMobType& T : All())\n\t{\n\t\tif (T.Region == Region && FCString::Stricmp(T.Kind, Kind) == 0)\n\t\t{\n\t\t\tOut.Add(&T);\n\t\t}\n\t}\n\treturn Out;\n}\n\nconst FMobType* Named(const FString& Name)\n{\n\tfor (const FMobType& T : All())\n\t{\n\t\tif (Name.Equals(T.Name, ESearchCase::IgnoreCase))\n\t\t{\n\t\t\treturn &T;\n\t\t}\n\t}\n\treturn nullptr;\n}\n} // namespace MobRoster\n')
print(len(rows), sum(1 for r in rows if r[8]))

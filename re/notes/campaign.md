# Campaigns and the end-of-game scores (`src/h3/campaign/*`, tests `tests/difftest/diff_campaign.cpp`)

Addresses are GOG (ENG HD in parentheses). homm3-decomp's `src/customcampaign.cpp`, `campaignbrief.h`,
`customcampaign.h`, `hiscore.cpp` and `kb.cpp` (scores) are the source.

## Campaign files (`campaign_file.*`, `Diff_Campaign_Files`)

`TCampaignBrief::CampaignHeaderStruct` (0x5c): +0 file error, +4 file name, +0x14 version, +0x18 region map, +0x1c
name, +0x2c description, +0x3c `vector<ScenarioStruct*>`, +0x4c data, +0x50 stream, +0x54 variable difficulty, +0x58
music. `load` 0x488880 (0x4883c0): the file in the `maps` directory (`chdir("maps")`, open, `chdir("..")` — the second
chdir runs even when the first failed, so the current directory moves up), else the bitmap LOD resource. The first gzip
member: version (below 4: error 2), region map (u8), name (empty: genrltxt line 509), description, variable difficulty
(i8), music (i8 from version 5, else 0x25); then `g_campaignMapTraits[region].m_numRegions` (0x663538, 0x10 each, +8)
scenario records. The maps start where the stream stands after the header's TGzInflateBuf is destroyed: it reads the
source in 512-byte windows (Windows' GZ_WINDOW_SIZE) and puts back what inflate did not consume, so the position is the
member's end (with its 8-byte trailer) only when the last underflow the readers caused reached the stream end. Each
scenario's offset is the running position; a scenario with a map (size > 0) adds its compressed size.

`ScenarioStruct` (0xa8): +0 name, +0x10 offset, +0x14 map data size, +0x18 prerequisites (`vector<u8>`, one per
scenario from a little-endian bit word of (n + 7) / 8 bytes), +0x28 region text, +0x38 colour, +0x39 difficulty,
+0x3c / +0x40 prologue / epilogue (`MapTextStruct`: video u8, audio u8, subtitles), +0x44 the five keep flags (xp,
primary skills, secondary skills, spellbook, artifacts: bits 0..4 of one byte), +0x4c the crossover hero counts [8],
+0x6c the placeholders, +0x7c `bitset<145>` crossover creatures (19 bytes), +0x90 `bitset<144>` crossover artifacts
(18 bytes; before version 6, 17 bytes of 129 bits), +0xa4 the start option (type byte 1 bonuses, 2 crossover heroes, 3
starting heroes, else none). Bonus option: player u8, count u8, then per bonus a type byte and its fields (spell /
scroll: hero i16, spell u8; creature: hero i16, creature i16, count u16; building: u8; artifact: hero i16, artifact
i16; primary: hero i16, 4 x i8; secondary: hero i16, skill u8, level u8; resource: i8, i32). A type past 7 leaves the
bonus pointer uninitialized (refused). Crossover option: count u8, pairs (player i8, scenario i8). Hero option: count
i8 (signed: a negative count loops ~2^32 times, refused), (player i8, hero i16). Strings: `readLengthPrefixedString`.
After each map header (`loadMapHeader` 0x487d30: `NewSMapHeader::read(file, which)` into one header reused for all
scenarios): the bonus option's building bonuses take `g_eventBuildingIds[town][b]` (0x6888c0) for the player slot's main
town (+0x10 of the slot), the placeholders are copied and the crossover hero counts are the slots' default placeholders
(+0x30). A building bonus's town field (+4) stays as the heap had it until then.

The 14 campaigns of the installed LODs (64 scenarios, 60 maps, 165 bonuses) load identically.

## Scores (`score.*`, `Diff_Campaign_Scores`)

- `game::getLocalPlayerGamePos` 0x4cea20: hot seat (protocol 3): g_netLocalGamePos when a human 0..7, else the last
  human (7 down to 0, else 0); otherwise g_localGamePos.
- `game::getBaseMapScore` 0x4f3e30: `this`'s date, but the player through the global game: 200 + 25 (g_grailOwner is the
  local player) + 25 (g_normalVictory) − (turn + 10) / (towns + 5), in 16 bits (signed byte town count).
- `game::getMapScore` 0x4f3eb0: `ftol(float(base) * g_mapScoreDifficultyFactor[difficulty])` (0x67f558; the x87 product
  of two floats is exact), 16 bits.
- `highScoreManager::getMonType` 0x4e9830 (__fastcall score, type): a campaign score (type 0) / 5, then the first row of
  `g_highScoreCreatureTable` (0x67f1fc, i16 [118][2]) whose limit is not below it gives the rating's creature.
- `SCampaign::getScore` 0x48b200: `((total + n / 2) / n) * 5` over the completed scenarios with a score ≥ 0;
  `getTotalTime` 0x48b280: their days.
- Not ported (UI): `addScoreToHighScore` (its name dialog), `HiScore.dat`, the congratulation screen.

## The won scenario (`campaign_state.*`, `Diff_Campaign_CompleteMap`)

`SCampaign` (game +0x1f458, 0x7c): +0 cheater, +1 secret unlocked, +2 current map (i8), +4 current campaign (= game
+0x1f45c), +8 regions, +0xc crossover pool (i8), +0x10 briefing choice, +0x14 file name, +0x24 completed[21], +0x3c
`vector<vector<hero>>` crossover heroes, +0x4c `vector<vector<type_artifact>>`, +0x5c `vector<CampaignScenarioInfo>`
(0x14: completed, days, score, pool index, completion order), +0x6c `vector<int>` assigned heroes. `hero` is not POD:
`m_customName` is a `std::string` at +0x3da that every copy duplicates.

`completeCurrentMap` 0x489820: days, completed, map score, order (one past the highest); a new pool the first time; the
assigned heroes leave the pools (from the last pool, the last match); the first human player's heroes and town garrisons
join the scenario's pool (campaign 7 map 6 also hero 155, campaign 18 map 7 heroes 27, 102, 148, 96 when not the
player's); the pool's artifacts cleared; a completed campaign is marked, campaigns 7..12 unlock the secret one with a
score of 350 without cheats; then `pruneCrossoverHeroes` 0x489e20: the heroes the remaining scenarios place by
placeholder are kept, then as many of the strongest (`CrossoverHeroStronger`: heroPower = getPrimarySkillTotal +
secondary levels, then + experience, then id; VC6's sort) as the largest crossover count of a remaining scenario that
uses the pool (`canUseCrossoverPool`: prerequisites met and a choice's pool index; the crossover option: its choices'
scenarios' pools), the rest leave their worn and carried artifacts in the pool. The pool queries read the GLOBAL game's
campaign. `getAvailableScenarios` 0x488f00 marks scenarios without a map completed.

## Start bonuses (`campaign_bonus.*`, `Diff_Campaign_Bonuses`)

`getCampaignBonusHero` 0x4840d0: −3 the strongest (heroPower; the first of equals), −2 the first, −1 none, else that
hero if the player owns it. Spell: addSpell (learned and available); scroll and artifact: `giveArtifact`; creature:
on campaign 1 map 0 and campaign 3 map 1 the first town of the creature's faction (`game::getAlignment`: RoE base
elementals have none) gets it, else the hero, else any of the player's heroes, else any town (`armyGroup::add`);
building: on campaign 1 map 3 building 0 in every town, else the slot's main town (the castle point's bit fields) or
the first town, an upgraded dwelling (≥ 0x25) also gets its base 7 below (`buildBuilding(b, 0, 0)`); primary skills:
`setPrimarySkill(getPrimarySkill + bonus)` (the getter's 0..99 / 1 floor, stored as a byte); secondary: only when the
hero's level is not above it — giveSS when unknown, else the level set; resources: one, −3 wood and ore, −2 the four
rare ones. `TCampaignStartBonusOption::apply`: the bonus at the briefing choice (unsigned).

## The scenario start (`campaign_start.*`, `Diff_Campaign_Start`)

`SCampaign::doPreLoadCustomization` 0x486440: every pool hero (pools and heroes from the last) to the tavern pool
(availability 0x40, game +0x4df18), then `game::rehomeCampaignHeroSetup` for each: a map setup (`HeroExtra`, game +0xa4,
0x334 each) whose location (+0x301, a type_point: x the signed low 10 bits) is placed moves to
`getNewHeroId(owner, 18, native, the hero's class)` (none: x := -1): the setup copied by HeroExtra's implicit
assignment — member by member, so the padding bytes (+0x01..03, +0x1b, +0x23, +0x39..3b, +0x307, +0x31d..31f,
+0x331..333) keep the target's values and the biography string (+0x308) is assigned —, the new id (+4), the portrait
(+0x21) when it was the old hero, the old setup's x := -1, the new hero owned by the setup's owner, the old one in the
tavern pool. `ScenarioStruct::giveCrossoverArtifacts` 0x487900: the option's player and pool for the briefing choice;
the pool's artifacts plus those of its heroes still in the tavern pool, each in the scenario's crossover plane offered
to the player's heroes in turn (`giveArtifact`), then the option's `apply`. `SCampaign::applyBriefingChoice` 0x48b2e0:
the choice, the assigned heroes cleared, player 2's town type (game +0x1f6b0) Inferno on campaign 0 map 2 and
Inferno / Dungeon by the choice on campaign 4 map 2.

## The heroes placed by newMap (`campaign_place.*`, `Diff_Campaign_ScenarioStart`)

`ScenarioStruct::placeCrossoverHeroes` 0x487290 (newMap's callback after processOnMapHeroes): the start option's
player (vtable +0x20) and pool (+0x14) for the briefing choice, the pool index stored in the current scenario's result
(results[currentMap], unchecked), then nothing more without placeholders (game +0x1fc14). The placeholders are copied and
sorted by their power byte (+0xc, signed, descending; VC6's sort 0x48eec0). **The power byte of a named placeholder is
the map reader's uninitialized stack byte** (readObject reads it only for hero 0xff): the model has 0, and the test
writes 0 into the image's named placeholders before the call (a thunk on newMap's CALL). A local copy of the pool's
heroes; each named placeholder drops its hero from the copy (the last match) and, when `findCrossoverHero` (the last
pool first, its last hero first) finds it in the campaign, gets that pool record; then, if the copy is not empty, the
option player's unnamed placeholders take the copy's heroes from the front. A loss condition of type 1 whose cell
(game +0x1f8f8.., the header +0x8c/+0x90/+0x94) is not a hero's entrance: the placeholder whose trigger is that cell
gets placeStartingHero and the function returns. Last, an option player without heroes gets placeStartingHero on **the
last placeholder a loop looked at** (the loop variable outlives the loops: the last of the sorted list, or the one the
second loop broke at, or the last of the loss loop).

`initializeCrossoverHero` 0x486590: the game's record of the source's id (order := 0); campaign 9 maps 0..1 clear the
scenario's creature plane (+0x7c, 5 dwords) when results 0 or 1 are completed (a change to the scenario itself);
experience (+0x51, +0x55); primary skills: the first **16** worn artifacts taken off (kept), the source's 16 worn,
the four skills := the source's getPrimarySkill (inlined: ≤ 99, below 1 → 0 / 0 / 1 / 1), all 16 off again, the kept
ones back; secondary skills (+0x101, +0xc9, +0xe5); findTrigger of the placeholder's object, z the object's byte +6,
the placeholder's owner, class, name (strcpy), portrait, patrol off (+0x46 := −1, +0x44 := 0xff); in a campaign
(g_inCampaign 0x69774c): 8/3 hero 151 gets portrait 153 and +4 attack and defense (clamped 0..99 first), 7/6..7 hero
155 a patrol of 10 around its cell; the army initialized and the source's stacks of the creature plane added
(armyGroup::add; a creature past 144 throws), none: setRandomHeroArmies; the spellbook (cleared, the source's learned
spells added; without kept artifacts a source book and an empty book slot equip the book with slot −1); artifacts:
kept — all 19 off, the source's 19 on, the backpack emptied (count byte, last index) and the source's added; not kept
— the source's worn and carried ones of the artifact plane (an id past 143 throws); gender (+0x3d5); a custom
biography: getBiography's C string assigned (+0x3d9 := 1); spell points (getMaxMana) and movement; one step west off a
town entrance (the cell left of the 10-bit x, when that x is not negative); the owner's list (unchecked), obscureCell,
heroOwner, heroMayBeHiredBy, setVisibility(scouting radius, 1), and m_assignedCarryover.push_back(id).

`placeStartingHero` 0x487020: a named placeholder's hero re-homed (rehomeCampaignHeroSetup), an unnamed one
getStartingHeroId(town type of the owner, owner); heroMaybe if unset; hero::initialize(id), order 0, the trigger cell
and owner, setRandomHeroArmies, movement (no spell points), the west step and the same tail without the assigned list.

The pool records (`HeroBytes`) carry the custom name's text apart from the record's bytes (`biography`): the copies the
original makes duplicate the string. `WireNewMapCampaign` sets newMap's three callbacks (answering with
map::kNotReproduced, -2, not the campaign's -1).

`Diff_Campaign_ScenarioStart`: newMap on the campaigns' own maps (the gzip member at each scenario's offset) with the
image's ScenarioStruct and ours, random progress per scenario; and whole campaigns played in order: each start
compared, then completeCurrentMap on both sides from the game newMap left, its SCampaign carried into the next start.
Sampled: 174 starts, 58 scenarios won (44 after an earlier one), 6 refused (placeCrossoverHeroes: a crossover option with
choice −1 reads its list at −1; newMap's end: giveCrossoverArtifacts' refusals).

## Not ported yet

The campaign UI, the high-score table and its file.

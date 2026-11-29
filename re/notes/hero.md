# The hero's own mechanics (hero block, 2026-10-24)

Where each part of a hero's mechanics lives (ported and diff-tested against the GOG image), and what is still open.

## Already ported before this block (other modules)
- Experience, level-ups, skill offers and the AI's choice: `src/h3/game/hero_level.*` (checkLevel, getSkillAward,
  aiChooseSecondarySkill, getSkillValue, wantsSkill, giveExperience, getExperience).
- Movement points: `hero_state.*` (getMobility with Logistics, Navigation, the specialties, artifacts, lighthouses).
- Mana regeneration (Mysticism, the mana artifacts, Wizard's Well, the mage guild): `src/h3/adv/new_day.cpp`.
- Scouting radius: `hero_level.*` (ScoutingRadius = hero::getVisibility).
- Combat factors (Archery, Offence, Armorer, Resistance, First Aid, Eagle Eye, Necromancy, Learning, Diplomacy's
  surrender cost, Sorcery/specialty spell bonuses, creature specialties' stat bonuses): `src/h3/combat/*`.
- Estates: `src/h3/adv/economy.*` (H3Hero::GetGeneratedGold).
- Equip / backpack / giveArtifact / removeArtifact / updateSpellList: `hero_state.*`, `hero_level.*`,
  `src/h3/map/newmap_tail.*` (the owner branches of giveArtifact).

## Added in this block
- `src/h3/game/hero_skills.*`: setSS, takeSS, getNthSS, giveResource, getPrimarySkillTotal, getEquippedArtifacts,
  getNumberInBackpack, getLastBackpackIndex, rotateBackpackLeft/Right, getHighestSchool, getMobilityFrame,
  getManaFrame, visitedArena/setVisitedArena, getIdentifyLevel, isInIdentifyRange. Test `Diff_HeroSkills`.
- `src/h3/game/hero_artifacts.*`: hasCombinationArtifactComponents, assembleCombinationArtifact,
  disassembleCombinationArtifact, offerCombinationArtifactAssembly. Test `Diff_HeroCombinations` (the question
  through a patched normalDialog, answered both ways; real and synthetic artifact tables).
- `src/h3/game/hero_meeting.*`: exchangeSpells (Scholar), with the message's text and icons. Test
  `Diff_HeroExchangeSpells` (extendedDialog patched to a recorder, genrltxt replaced by numbered lines).
- `src/h3/adv/hero_meeting.*`: aiFriendlyHeroMeeting. Test `Diff_AiFriendlyHeroMeeting` (user maps after newMap).
- `src/h3/map/newmap_tail.*` GiveArtifactToHero: giveArtifact's notify branch for the last part of a combination
  (the computer player assembles it, the local player is asked: OwnedArtifactContext::localPlayer / askAssembly).
  Test `Diff_NewMapTail_HeroArtifacts` (normalDialog patched, answered both ways).
- `hero_level.*` checkLevel: the local human's level-up window (HeroLevelWorld::levelUpWindow). Test
  `Diff_HeroLevelUpWindow` (TLevelUpWindow's constructor, doModal, destructor and launchSample patched).

## Findings (the original's behaviour, ported)
- getEquippedArtifacts(true) always returns 0: the war-machine flag is and-ed into the condition (`!countWarMachines
  && ...`), so the "count war machines" form counts nothing. It skips the spellbook (artifact 0) too.
- getNthSS compares the display place as an unsigned byte (a negative n never matches).
- takeSS compares the other skills' places as unsigned bytes.
- assembleCombinationArtifact walks the body slots from 18 down while parts remain; with a part not worn it reads
  before the body slots (refused). Its parts set is a bitset<144>: a body artifact id outside 0..143 throws.
- offerCombinationArtifactAssembly sets the combination's bit before asking; a combination artifact in the slot sets
  its own bit and asks nothing.
- exchangeSpells: the hero of the higher Scholar teaches; each side learns spells up to min(Scholar + 1, its own Wisdom
  + 2); the spells are listed (and the message shown) only when the current player is a local human.
- checkLevel's human window: a timeout (9999) lets the AI choose weighing the army; any answer other than 2010 / 2011
  learns nothing. game::isLocalHuman is false for owners past 7 (no read outside the players).

## UI
- The hero exchange window's clicks (swapManager: handleMonster, handleArtifactClick, handleBackpackClick, swapMons)
  are ported in `src/h3/ui/screens/hero_meeting.*` (Diff_HeroMeeting); a human's meeting on the map opens it through
  VisitWindows::HeroSwap (re/notes/object_visits.md). Still open: getMoraleDescription / getLuckDescription texts.

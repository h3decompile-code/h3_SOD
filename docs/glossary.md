# Glossary: original names to domain names

The naming dictionary for the mod version's refactoring (`docs/architecture-plan.md`, phase 5 and section 3.5). The
port follows homm3-decomp's names (the original's classes and functions); the refactored code uses the domain names
below. Every refactored function keeps its original in one line (`// orig: hero::getMobility 0x4e4c00`, GOG address),
so the diff tests and homm3-decomp stay traceable. This file is the one place where a name is decided: add a row
before using a new domain name, and keep one name per concept.

Columns: **original** = homm3-decomp's class / function (GOG exe); **port today** = our C++ name in the frozen code;
**domain** = the name in the refactored code (namespace by layer, section 3 of the plan).

## 1. Layers and namespaces

| Layer (plan section 3) | Namespace | Today's folders that move there |
|---|---|---|
| core | `h3::core` | `h3/core` (RNG, CRT emulation), logging |
| content | `h3::content` | the tables of `h3/game` (creatures, spells, artifacts, heroes, towns), `h3/res` (LOD, DEF, PCX, texts) |
| compat | `h3::compat` | `combat::OorRead`, `ExtendSpecialtiesPastTable`, `town::kOriginalFaults`, `res/exe_image` |
| model | `h3::model` | the records of `h3/game` (`HeroState`, `TownState`), `h3/map` (`FullMap`, `MapCell`, `PlayerState`), `h3/play/game_state` |
| rules | `h3::rules::{adventure, town, hero, combat, ai, rmg, campaign}` | `h3/adv`, `h3/town`, `h3/combat`, `h3/rmg`, `h3/campaign`, the logic of `h3/play` |
| io | `h3::io` | `h3/map/h3m_*` (map codec), `h3/save`, `h3/net` (protocol) |
| control | `h3::control` | `--script`, the test harness hooks |
| mods | `h3::mods` | `h3/mod` (HD / SoD_SP options) |
| presentation | `h3::ui` | `h3/ui/**` |
| platform | `h3::app` (`src/app`) | `src/app` |

## 2. Classes and records

| Original (homm3-decomp) | Port today | Domain (refactored) | Notes |
|---|---|---|---|
| `game` | `play::GameState` (+ `map::FullMap`, globals) | `model::Game` | the whole game: map, players, heroes, towns, date |
| `NewfullMap` | `map::FullMap` | `model::AdventureMap` | cells, objects, size, levels |
| `NewmapCell` | `map::MapCell` | `model::MapCell` | terrain, river, road, object links, flags |
| `CObject` / `type_obscuring_object` | `map::MapObject` | `model::MapObject` | an object on the map; `type_obscuring_object` = its drawn part |
| `playerData` | `map::PlayerState` | `model::Player` | resources, heroes list, towns list, AI flags |
| `hero` / `H3Hero` | `game::HeroState` (0x492 bytes) | `model::Hero` (facade), `model::HeroRecord` (classic storage) | |
| `town` | `game::TownState` | `model::Town`, `model::TownRecord` | |
| `armyGroup` / `H3Army` | `map::Army`, `int32_t types[7]/counts[7]` | `model::Army` | the 7 slots of creatures of a hero, town, garrison, monster |
| `army` (combat) | `combat::BattleStack` | `model::BattleStack` | one stack on the battlefield |
| `combatManager` (logic) | `combat::Battle` | `rules::combat::Battle` | battle state and rules |
| `combatManager` (screen) | `ui::combat::CombatManager` | `ui::BattleScreen` | drawing, animation, input of a battle |
| `advManager` (logic) | `adv::*` free functions, `AdvContext`, `*World` structs | `rules::adventure::*` (movement, visits, calendar) | the advManager class is split by domain |
| `advManager` (screen) | `ui::advmap::AdvWindow`, `AdvMapView` | `ui::AdventureScreen` | map view, panels, input |
| `searchArray` | `adv::pathfinder`, `PathCell` | `rules::adventure::PathFinder`, `PathNode` | hero movement search |
| `combatSearch` / `CombatSearch` | `combat::CombatSearch`, `CombatPathCell` | `rules::combat::HexPathFinder` | stack movement search |
| `townManager` | `ui::screens::TownManager` | `ui::TownScreen` | the town screen; town rules go to `rules::town` |
| `type_AI_player` | `adv::AiPlayer` | `rules::ai::AdventureAi` | the computer player's turn |
| `type_AI_spellcaster` | `combat::AiSpellcaster` | `rules::ai::BattleSpellAi` | the battle AI's spell choice |
| `GameTime` / date fields | `GameDate` | `model::Date` (day / week / month) | |
| `generator` (RMG) | `rmg::Generator` | `rules::rmg::Generator` | |
| `type_random_map` | `rmg::*Template*` | `content::RmgTemplate` | |
| `SCampaign` / `CampaignHeaderStruct` | `campaign::Campaign`, `CampaignState` | `rules::campaign::Campaign`, `io::CampaignFile` | |
| `NewSMapHeader` / `ScenarioStruct` | `map::MapHeader` | `model::ScenarioInfo` | name, size, players, conditions |
| `VictoryConditionStruct` | victory fields of `MapHeader` | `model::VictoryCondition`, `model::LossCondition` | |
| `type_quest` (+ `type_*_quest`) | `map::Quest`, `QuestState` | `model::Quest` (one variant per kind) | seer huts, quest guards |
| `TSeerHut` / `TQuestGuard` | `map::QuestGuard`, seer-hut fields | `model::SeerHut`, `model::QuestGuard` | |
| `SavedGameHeader` | `save::*` | `io::SaveHeader` | |
| `CDPlay`, `CDPlayHeroes`, `CDPlayLobby` | `net::DPlay`, `DPlayHeroes`, `DPlayLobby` | `io::net::Session`, `io::net::GameChannel`, `io::net::Lobby` | |
| `CNetMsgHandler` | `net::NetMsgHandler` | `io::net::MessageHandler` | |
| `soundManager` | `av::SoundManager` | `app::Audio` (calls), `content::SoundSet` | |
| `BinkManager` / `SmackManager` | `av::VideoPlayer` | `app::Video` | |
| `ResourceManager` | `res::ResourceCache`, `LodSet` | `content::Resources` (VFS) | |
| `LODFile` | `res::LodArchive` | `content::LodArchive` | |
| `CSprite` / `CSpriteFrame` | `res::Def`, `DefFrame` | `content::Sprite`, `SpriteFrame` | |
| `Bitmap816` / `Bitmap16` | `res::Pcx8`, `ui::Bitmap16` | `content::Image8`, `ui::Surface` | the surface becomes 16 / 32-bit (plan 3.9) |
| `font` | `res::Font` | `content::Font` | |
| `heroWindowManager` | `ui::WindowManager` | `ui::WindowManager` | kept |
| `heroWindow` / `CHeroWindowEx` | `ui::Window` / `WindowEx` | `ui::Window` | |
| `widget`, `textWidget`, `iconWidget` | `ui::Widget`, `TextWidget`, `IconWidget` | kept | |
| `mouseManager` | `ui::advmap::MouseManager` | `ui::Cursor` | |
| `inputManager` | `ui::InputManager` | `app::Input` | |
| `executive` | `ui::Executive` | `app::MainLoop` | |
| `H3Main` / `oldmain` | `app::App`, `oldmain.cpp` | `app::Game` | |
| `CTurnDuration` | `adv::turn_duration` | `rules::adventure::TurnTimer` | |
| `CChatManager` | `ui::ChatManager` | `ui::Chat` | |
| `TOverviewWindow`, `TViewWorldWindow`, ... `T*Window` | `ui::screens::*Window` | `ui::*Window` (drop the `T`) | |
| `t_memory_file`, `TGzFile`, `TGzInflateBuf` | `MemoryFile`, `GzReader`, `GzInflateBuf` | `io::MemoryFile`, `io::GzReader` | |

## 3. Common functions

| Original | Domain | Notes |
|---|---|---|
| `hero::getMobility` | `Hero::MovementPoints()` (pipeline, plan 3.5) | |
| `hero::calcMobility` / new-day movement | `rules::hero::DailyMovementPoints()` | |
| `hero::getPrimarySkill` / `getSkillLevel` | `Hero::PrimarySkill(kind)`, `Hero::SkillLevel(skill)` | |
| `hero::addExperience` / `checkLevelUp` | `rules::hero::GainExperience()`, `LevelUp()` | |
| `hero::getSpellPower`, `getSpellCost` | `rules::hero::SpellPower()`, `SpellCost()` | |
| `advManager::moveHero` | `rules::adventure::MoveHero()` | |
| `advManager::doEvent` / visit handlers | `rules::adventure::Visit<ObjectType>()` (one handler per object type) | |
| `game::newDay`, `newWeek`, `newMonth` | `rules::adventure::StartDay()`, `StartWeek()`, `StartMonth()` | |
| `game::nextPlayer` | `rules::adventure::NextPlayer()` | |
| `game::checkVictory` | `rules::adventure::CheckVictory()` | |
| `town::getGrowth` | `rules::town::WeeklyGrowth()` (pipeline) | |
| `town::build` | `rules::town::Build()` | |
| `armyGroup::getCreatureTotal` | `Army::Count(CreatureId)` | |
| `armyGroup::addCreatures`, `merge` | `Army::Add()`, `Army::Merge()` | |
| `combatManager::doCombat` | `rules::combat::RunBattle()` | |
| `army::getDamage` / `combatManager::damage` | `rules::combat::Damage()` (pipeline) | |
| `army::canShoot`, `canMove` | `BattleStack::CanShoot()`, `CanMove()` | |
| `searchArray::processSearch` | `PathFinder::Search()` | |
| `NewfullMap::getCell` | `AdventureMap::Cell(point)` | |
| `Random(lo, hi)` (the game's `rand`) | `core::GameRng::Range(lo, hi)` | the original's stream; mods use another stream (plan 3.1) |

## 4. Naming rules

1. **Code style.** Types, functions and methods `CamelCase`; variables, parameters and members `camelBack`, private
   members of classes with a trailing `_`; constants and enumerators `kCamelCase`; namespaces `lower_case`
   (`.clang-tidy` checks this; `docs/coding-style.md`).
2. **Domain words, not decompiler words.** No `type_`, `T`, `C`, `New` prefixes, no `Struct` / `Union` suffixes, no
   `unk48` / `field_1c` / `dword` names: a field whose meaning is unknown gets `unknownAtXxx` with its offset and a
   comment, and is renamed when its meaning is found.
3. **Queries are nouns or questions,** commands are verbs: `hero.MovementPoints()`, `town.HasBuilt(b)`,
   `stack.CanShoot()`, `army.Add(...)`. No `Get` prefix on queries; `Is` / `Has` / `Can` on booleans.
4. **Ids are typed:** `CreatureId`, `SpellId`, `ArtifactId`, `HeroId`, `TownType`, `BuildingId`, `ObjectType`,
   `SecondarySkill`, `PrimarySkill`, `Terrain`, `Resource`, `PlayerColor` (plan 3.2). Enumerators by the game's English
   names (`CreatureId::Pikeman`, `ObjectType::SeerHut`); values equal the original numbers.
5. **Counts come from `Limits`:** `limits.players`, `limits.heroes`, `limits.armySlots`, `limits.wornSlots`,
   `limits.backpackSlots`, `limits.townsPerPlayer`, `limits.mapSize` (plan 3.4). No `8`, `156`, `7` in the rules; the
   literal audit flags them (`re/audit/literals.csv`, column `limit`).
6. **Records vs facade:** a layout-true record (the classic storage) is `XxxRecord` with fields named by meaning and
   `static_assert(offsetof(...))` on its offsets; the facade the rules use is `Xxx` (`HeroRecord` / `Hero`).
7. **Pipelines and events** (plan 3.5) are named after the value or action: `MovementPointsModifiers`,
   `OnVisitObject`, `OnBattleStart`; the original computation is `XxxBase()`.
8. **Original quirks** kept for compatibility: a named constant or function with `Quirk` in its name only when the
   behaviour is surprising (`kQuirkSpecialtyPastTable`), plus a row in `compat/quirks.csv`.
9. **Traceability:** one `// orig: <class>::<function> <GOG address>` line per refactored function (several lines when
   it merges several originals); addresses nowhere else outside `tests/` and `compat`.
10. **English game terms** as in the English game's texts (Seer's Hut, Garrison, Creature Bank, Primary Skill),
    even where the decompilation uses another word.

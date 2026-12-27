#pragma once
// Game data that earlySetup 0x4edce0 (0x4ed9e0) loads with a chain of loaders (re/notes/texts.md §1): trait tables
// and texts in the original's order, with the same resource cache behaviour: texts and the walls.txt/HeroSpec.txt
// tables stay in the cache, trait tables are freed, functions 5–8 are called twice, objnames.txt is taken once more by
// the object type loader. Preparation before the chain (SetPath, ResourceManager::Open, mode selection) is the caller's
// concern: the ResourceContext is already set up.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/game/adventure_data.h"
#include "h3/game/artifacts.h"
#include "h3/game/combat_data.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"
#include "h3/game/spells.h"
#include "h3/game/texts.h"
#include "h3/game/town_data.h"
#include "h3/res/exe_image.h"
#include "h3/res/loader.h"

namespace h3::game {

// Addresses of static data in the exe (default is ENG HD, the reference; Rus() is for diff tests).
struct ExeLayout {
    uint32_t creatureTable = 0x6703b8;
    uint32_t heroTable = 0x679dd0;
    uint32_t heroClassTable = 0x67d868;
    uint32_t heroSpecialtyTable = 0x678420;
    uint32_t spellTable = 0x6854a0;
    uint32_t wallTable = 0x66d848;
    ArtifactExeData artifacts;
    CreatureBankExeData banks;
    ObjectTypeExeData objectTypes;
    TextExeData texts;
    static ExeLayout Rus();
};

struct GameDatabase;
// akHeroTraits[picture].m_small / m_large_portrait_name: nullptr outside the exe's 163 rows (the original reads past
// the table there).
const char* HeroPortraitName(const GameDatabase& db, int32_t picture, bool large);
// The same with the rows past the table (heroes.h PortraitKind): rows 0..162 are names, 163..255 what the original
// finds there; anything else (or no past rows loaded) is Fault.
PortraitRef HeroPortraitAt(const GameDatabase& db, int32_t picture, bool large);
// akSpellTraits[spell].m_name as the original reads it unchecked (QR1-T2): rows 0..80 the loaded names, 81..255 the
// exe's static data past the table (heroes.h StaticNameAt; row 88's name is the run-time g_sacrificeLastIndex:
// Fault); anything else Fault.
PortraitRef SpellNameAt(const GameDatabase& db, int32_t spell);
constexpr int kSpellRowsWithPast = 256;

struct GameDatabase {
    std::vector<CreatureInfo> creatures;
    std::vector<ArtifactInfo> artifacts;
    std::vector<ArtifactSlot> artifactSlots;
    std::vector<SpellInfo> spells;
    std::vector<PortraitRef> spellNamesPast;  // rows 81..255 past akSpellTraits (SpellNameAt)
    std::vector<HeroInfo> heroes;
    std::vector<HeroPortrait> heroPortraits;  // the portraits of akHeroTraits' 163 rows (heroes.h)
    std::vector<HeroPortraitPast> heroPortraitsPast;  // rows 163..255 past the table (ExtendPortraitsPastTable)
    std::vector<HeroClassInfo> heroClasses;
    std::vector<SecondarySkillText> secondarySkills;
    std::vector<BallisticsLevel> ballistics;
    MovementTable movement;
    BuildingCosts buildingCosts;
    std::vector<WallSection> walls;
    std::vector<CreatureAnimation> creatureAnimations;
    std::vector<HeroSpecialty> heroSpecialties;
    // The exe's rows 156..255 after the table (numbers only): a hacked hero id byte past the heroes (game::viewArmy).
    std::vector<HeroSpecialty> heroSpecialtiesPast;
    std::vector<CreatureBankSetup> creatureBanks;
    std::vector<ObjectTypeTraits> objectTypes;
    GameTexts texts;
    // Tables the original keeps in the cache after a successful load (their cells are the wall and specialty texts).
    res::TextTableResource* wallsTxt = nullptr;
    res::TextTableResource* heroSpecTxt = nullptr;
};

// Chain steps in order (numbers as in texts.md §1).
enum class EarlySetupStep : int {
    GeneralText = 1, CustomCampaignText, SeerHutText, MineEventText, AdventureEventText, ArtifactEventText, RandomSignText,
    RandomTavernText, CampaignRegionNames, HighScoreDefaults, TerrainNames, AdvObjNames, ResourceNames, MineNames, PlayerColors,
    PrimaryStatNames, SecondarySkillLevelNames, CreatureBanks, CreatureGeneratorNames, AdventureEventText2, ArtifactEventText2,
    RandomSignText2, RandomTavernText2, Creatures, ObjectTypes, Artifacts, Spells, Heroes, HeroClasses, Ballistics,
    SecondarySkills, BuildingCosts, VCDescriptions, LCDescriptions, TurnDuration, ExtraInfo, Walls, HelpText,
    CreatureAnimations, NeutralBuildingText, SpecialBuildingText, DwellingText, TownNameText, HeroSpecialties, HeroBioText,
    CastleText, TavernText, HallText, TownText, OverviewText, HeroText, CampaignDialogText, CreditsText, TentColorText,
    WinSetupText, ArrayText, CampaignMusic, Last = CampaignMusic
};

// One step (as the corresponding original function; the original does not check the result of #25 — here true).
// *threw (when given) is set when the original throws out of the step instead of returning: #25
// (InitializeAdvObjectTypeTraitsTable) without objnames.txt throws TRuntimeError, which nothing catches (the process
// dies); the result is then false.
bool RunEarlySetupStep(EarlySetupStep step, res::ResourceContext& ctx, const res::ExeImage& exe, const ExeLayout& layout,
                       GameDatabase& db, bool* threw = nullptr);
// The whole chain of steps 1..57; stops at the first false (the original calls shutDown "Initialization failed!"),
// *failed gets the step; *threw is set when that step throws in the original (no shutDown: the process dies).
// mapTraits also runs initializeCampaignMapTraitsTable (in the original after the chain, the result is ignored).
bool LoadEarlySetupData(res::ResourceContext& ctx, const res::ExeImage& exe, const ExeLayout& layout, GameDatabase& db,
                        bool mapTraits = true, EarlySetupStep* failed = nullptr, bool* threw = nullptr);

}  // namespace h3::game

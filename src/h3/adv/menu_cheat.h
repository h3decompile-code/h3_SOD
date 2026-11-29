#pragma once
// The Windows menu bar's game commands: handleAppSpecificMenuCommands GOG 0x4f4350 (appCommand GOG 0x4f8060's default
// arm, h3/ui/menubar.h): Exit, the debug menu's force victory / defeat and "view all", the cheat menus (reveal the
// map, movement, resources, a creature, a secondary skill, an artifact, spells) and the combat menu's toggles, kills
// and obstacles. markGameAsCheated is inlined. The screen calls and the Windows calls are the caller's (hooks).
#include <cstdint>
#include <functional>
#include <vector>

#include "h3/game/hero_state.h"
#include "h3/game/spells.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/town_setup.h"

namespace h3::adv {

// The menu commands' ids (the menu resources 0x6e..0x71 of the exe).
enum MenuCommand : int32_t {
    kMenuForceVictory = 0x9c7b,
    kMenuForceDefeat = 0x9c7c,
    kMenuToggleViewAll = 0x9c7e,
    kMenuExit = 0x9ccc,
    kMenuReveal = 0x9ccd,
    kMenuMovement = 0x9cce,
    kMenuResources = 0x9cd0,
    kMenuArmyFirst = 0xa028,  // + creature type, up to kMenuArmyLast (exclusive)
    kMenuArmyLast = 0xa0b9,
    kMenuSecondaryFirst = 0xa410,  // + skill * 4 + level
    kMenuSecondaryLast = 0xa480,
    kMenuArtifactFirst = 0xafc8,  // + artifact
    kMenuArtifactLast = 0xb058,
    kMenuSpellAll = 0xb3b0,          // 0xb3b1..0xb3b4 a school's bit, 0xb3b5..0xb3b9 a level
    kMenuSpellLast = 0xb415,
    kMenuCombatNoSpellLimit = 0xb798,  // the combat manager's debug flags (+0x13d74..+0x13d76)
    kMenuCombatKillOpposing = 0xb799,
    kMenuCombatKillActing = 0xb79a,
    kMenuCombatShowHidden = 0xb79b,
    kMenuCombatShowBlocked = 0xb79c,
    kMenuCombatRebuildObstacles = 0xb79d,
    kMenuCombatNothing = 0xb79e,
};

// What handleAppSpecificMenuCommands reads and writes besides the game.
struct MenuCheatWorld {
    map::NewMapGame* game = nullptr;
    int32_t currentPlayer = -1;  // g_currentPlayer [0x69ccb0] (-1: NULL; the arms that read through it refuse)
    int32_t localPlayer = 0;     // g_netLocalGamePos [0x69cca8]: the reveal's player
    // isWieldingArtifact; its spells (akSpellTraits): the school bits (+0x1c) and the level (+0x18) of spells 0..69.
    const game::HeroTables* tables = nullptr;
    map::OwnedArtifactContext* artifacts = nullptr;    // giveArtifact (the caller fills it for the hero the arm gives to)
    map::TownWorld* towns = nullptr;                   // setVisibility
    uint8_t* cheater = nullptr;          // game+0x1f69c (m_isCheater)
    uint8_t* campaignCheater = nullptr;  // game+0x1f458's m_isCheater when g_inCampaign [0x69774c] (else null)
    uint8_t* viewAll = nullptr;          // advManager::m_debugViewAll (+0x3d)
    // The combat manager g_combatManager [0x6993d0] (always there in the game): its status (+0x34) active, the acting
    // side (+0x132c0), its two heroes (+0x53cc; null: none), the debug flags (+0x13d74, three bytes) and
    // m_backgroundDrawn (+0x53b8).
    bool combatActive = false;
    int32_t combatSide = 0;
    game::HeroState* combatHeroes[2] = {nullptr, nullptr};
    uint8_t* combatDebugFlags = nullptr;
    int32_t* combatBackgroundDrawn = nullptr;
    // PostMessageA(g_hwndApp, WM_CLOSE, 0, 0).
    std::function<void()> postClose;
    // CheckMenuItem(g_activeMenu, id, MF_CHECKED 8 / MF_UNCHECKED 0).
    std::function<void(uint32_t id, uint32_t flags)> checkMenuItem;
    // checkEndGame(1 / 2) GOG 0x4f2ce0: 0 or kNotReproduced. Unset: refused.
    std::function<int(int32_t forceWin)> checkEndGame;
    // advManager::reseed(0, 0) GOG 0x40ec80, updateRadar(1, 1, 0, 0, 0) GOG 0x413790, completeDraw(0) GOG 0x40f870,
    // updateScreen(0, 0) GOG 0x40f270, updBottomView(1, 1, 1) GOG 0x415de0.
    std::function<void()> reseed, updateRadar, completeDraw, updateScreen, updateBottomView;
    // m_advWindow->updateResourceDisplay(1, 1) GOG 0x403f00; unset: m_advWindow (+0x44) is null (not called).
    std::function<void()> updateResourceDisplay;
    // combatManager::cheatKillSide(side) GOG 0x4693a0 (combat::CheatKillSide: `cheated` set when it marks the game,
    // which this function then does), placeAllObstacles() GOG 0x466a70 (combat::PlaceAllObstacles): 0 or
    // kNotReproduced; unset: refused. drawFrame(1, 0, 0, 0, 1, 0) GOG 0x494440.
    std::function<int(int32_t side, bool& cheated)> cheatKillSide;
    std::function<int()> placeAllObstacles;
    std::function<void()> drawFrame;
};

// handleAppSpecificMenuCommands GOG 0x4f4350 (idItem): the result (0 or 1, what appCommand returns) in *result, or
// kNotReproduced (refused names the step). See the enum for the arms; an id no arm takes returns 1.
int HandleAppSpecificMenuCommands(int32_t id, MenuCheatWorld& w, int32_t* result, const char** refused = nullptr);

}  // namespace h3::adv

// The end-to-end test from the main menu (e2e_menu_stand.h, re/notes/e2e_menu.md): the image's own oldmain and our
// h3_game App run the same scripted input from the main menu through the lobby into the game; after every step the
// screens (pixel for pixel), the normalDialog calls with their arguments and, once a game exists, the whole game state
// (wholecmp) are compared. Each case runs in a child process (Zz_E2EMenuCase), started by Diff_E2EMenu with a time
// limit.
// windows.h without the macros that rename the game's methods.
#include "app/win.h"

#include <algorithm>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <array>
#include <cstring>
#include <deque>
#include <filesystem>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/recorder.h"
#include "difftest/combat_stand.h"
#include "difftest/e2e_menu_stand.h"
#include "difftest/e2e_monkey.h"
#include "difftest/e2e_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/save_stand.h"
#include "difftest/whole_compare.h"
#include "difftest/rng_trace.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_io.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_read.h"
#include "h3/res/lod.h"
#include "test.h"

using namespace e2emenu;

namespace {

namespace fs = std::filesystem;

// The cases: a test map (copied alone into the stand's maps folder, so the lobby selects it), or the random
// map; the script: kJourney (A Hard Journey's first day by hand: a hover, a walk and a pickup, the chest's choice, the
// town and hero screens), kBattle (a visible battle against a guard, by hand and in auto combat, to the map), then
// `days` turns ended (the computers' turns between; H3_FULL: fullDays). advanced: the
// lobby's advanced options are shown and changed (the difficulty, the first seat's town and bonus). begin: false - the
// lobby only (the random map: the original's generator reads uninitialized memory, re/notes/rmg.md, so the same seed
// gives another map in the image; re/notes/e2e_menu.md). The days are limited where an open divergence follows
// (re/notes/e2e_menu.md, "Open").
struct Case {
    const char* map;  // null: the random map's panel
    enum Script { kJourney, kDays, kSaveLoad, kRestart, kCampaign, kBattle, kWin, kLose, kCampaignMenu, kMenuPaths, kHotSeat,
                  kCampaignAb, kCampaignEnds, kTutorial, kCampaignRestart, kCustomEnd } script;
    bool advanced, begin;
    int days, fullDays;
    bool optIn = false;  // run only when H3_E2E_MENU_ONLY names it (an open divergence; re/notes/e2e_menu.md, "Open")
    // UI round 7: HD Mod's compatibility pack as DATA\h3ab_bmp.lod (SetAbBitmapPack; the case is skipped without it)
    // and a campaign file of the LODs copied into the stand's maps folder (the custom campaigns' list).
    bool abPack = false;
    const char* customCampaign = nullptr;
    // UI round 13: the map is copied with its name emptied (the header's name length 0): the scenario's name stays a
    // string never allocated, which showCongrats(1) takes as the land's name (its c_str "" arms).
    bool noName = false;
    // Coverage round 24 (kBattle only): the hero gets basic Tactics in both games before the walk; 1: its tactics
    // toggle (hero +0x48 bit 1, set by hero::initialize) kept - combatManager::open's placement phase, the
    // placement help (normalDialogTimeOut, genrltxt's placement help) and getControl's placement bar; 2: the toggle
    // cleared - open's placement cancelled for the human side (GOG 0x462d00 / 0x462d0d); 3: Christian keeps no
    // Tactics and a computer player's hero, given basic Tactics, is moved next to him (restoreCell, the position,
    // obscureCell on both sides) and attacked: the computer side places its stacks while the human's wait and
    // placement buttons are dimmed (open's GOG 0x462ed0 / 0x462ee5).
    int tactics = 0;
    // Coverage round 25 (kBattle only): Christian's army becomes one pikeman, he learns Fire Wall (30 spell points) in
    // both games; in the battle he casts it two hexes ahead of the pikeman, which then walks through it and dies: the
    // human side's last stack ends the battle on its own walk (processNextAction's move arm: checkWin after moveTo,
    // resetMouse for a human side - GOG 0x479142..0x47917f). 1: the case stops at the results window (checkWin's
    // doVictory still open); 2 (opt-in): the results window and the defeat message are closed, so that checkWin returns
    // into processNextAction's tails - the screen under the defeat message differs in the bottom view's animation
    // frame, cov24's open "retreat's message frame" (re/notes/cov25-logic.md).
    int fireWall = 0;
    // UI round 17 (kSaveLoad only): the save is rewritten in both games folders before the load with its current
    // player (SavedGameHeader::m_currentPlayer) a computer seat in play: game::load sets g_netLocalGamePos to it, and
    // advManager::open takes its computer-player arms (turnOnAIMusic, setNoDialogMenus(0), showComputerScreen;
    // GOG 0x4074b1 / 0x4074bc / 0x4074c3 / 0x407575) and shows the computer's "player's turn" box (the case ends there).
    bool computerSave = false;
    // Coverage round 28 (kBattle only): "gosolo" typed into the chat on the first day (CAdventurMapChatEdit::sendChat
    // GOG 0x4022e0: g_goSolo 1, g_soloPos the local player, the preferences handed over to unattended play). The
    // next message of advManager::main takes its solo arm: the seat's human and local flags off around
    // philAI::doAI(g_netLocalGamePos), the computer plays the rest of the human's turn, then the computers'; the next
    // day nextPlayer's solo question (genrltxt) hands the seat back (its OK). The walk into the zombie is not made.
    bool goSolo = false;
    // oor-battle (kBattle only): the zombie's cell becomes cursed ground in both games (the template of the monster
    // object drawn there typed 0x15, so getSpecialTerrain finds it) and a computer's hero, moved onto it, gets one
    // creature of type -596 (a hacked army's slot: re/notes/uitest22-battle.md); Christian attacks him: the visible
    // battle with the stack (army::initialize reads the exe's row, loadResources draws ah03_.def), case 2's manual
    // moves. It stops before the computer's first turn: against a computer's hero its stacks' AI diverges with or
    // without the stack (re/notes/cov24-logic.md, "Open"; without it from the walk's step on). H3_E2E_OOR_TYPE puts
    // another type in the slot (-1: none).
    bool oor = false;
    // oor-close-player (kSaveLoad only): the save is rewritten in both games folders with its current player
    // (SavedGameHeader::m_currentPlayer, an int) set to this value outside 0..7 before the single scenario load:
    // game::load puts it into g_netLocalGamePos unchecked and the game runs a player record laid over the game
    // object (re/notes/oor-close-player.md). INT_MIN: not used. H3_E2E_OOR_PLAYER overrides the value.
    int oorPlayer = INT_MIN;
    // combat-result (kBattle only; 2026-11-30, a won battle in h3_game ended in "does not reproduce this yet: doCombat:
    // the combat screen"): battles played to their end through the results window, the level-up and the messages
    // after it, in both games. 1: five pixies in Christian's first empty slot; the first stack to act (the pixies,
    // speed 7) flies to the next hex of its row (44 pixels: army::fly's flap loop runs no time - ours refused it), then
    // auto combat. 2: Christian gets expert Necromancy: the raised skeletons and doCombat's necromancy message. 3: the
    // placement phase of Case::tactics 1 (set it too), then auto combat instead of stopping after it. 4 (parity P4): the
    // quick combat option on in both games (g_config +0x24): the battle runs hidden (combatManager::isQuickCombat, the
    // computer plays the human's stacks), then the results window; h3_game had fought it on the screen. 5 (R-1): a
    // computer's hero with nine backpack artifacts, beaten by the combat chat's nwcredpill: the looted artifacts' pages.
    // 6 (H-1): the host-only fixes of sub-block 1 on Christian's first turns: F5..F8 (processCombatMsg, setCombatGrid's
    // writePrefs) and the options window after them, a right click on each bar button (processRightSelect's help),
    // a plain line and a cheat (nwcthereisnospoon) in the combat chat (sendChat), Land Mine (the zombies walk into the
    // mines on their turn: checkLandmine) and Chain Lightning (hidePointer / showPointer around the bolts) cast from the
    // spell book, then auto combat to the end. 7 (R-4): the map's victory rewritten to acquiring the spell book
    // (artifact 0) and Christian's book taken in both games; nwcthereisnospoon in the combat chat gives it back
    // (hero::giveArtifact's checkForArtifactWin: checkEndGame inside the battle, its victory message), nwcredpill ends
    // the battle, the won game leaves the turn: the congratulations and the high scores.
    int battleKind = 0;
    // heroes-invisible: the map revealed after the start messages (nwcwhatisthematrix typed into the chat), so the
    // computers' heroes walk where the local player sees them: each step is shown (getMoveShowIt) and the walking hero,
    // off its cell, drawn as the cursor. Ours once took every computer's move as blacked out (the context's
    // blackoutComputer left at 1, g_config's 0 never copied): the heroes vanished while they moved. The cases' hero
    // steps (Side::moves) are compared at every step.
    bool reveal = false;
    // Parity P2 (re/notes/parity-p2.md): the monkey player (e2e_monkey.h) after the game's start - `monkeySteps`
    // steps of seeded input (H3_FULL: monkeyFullSteps; H3_E2E_MONKEY_SEED / H3_E2E_MONKEY_STEPS override), stopped at
    // the first divergence, whose step list is written for a replay (H3_E2E_REPLAY) and the minimizer.
    uint64_t monkeySeed = 0;
    int monkeySteps = 0, monkeyFullSteps = 0;
    int quickCombat = 0;  // the registry's "Quick Combat" (both sides): the computers' and the human's quick battles
    // An open finding of parity P2 (re/notes/parity-p2.md) that makes this case's host effects differ: their
    // differences are reported as known, not failed (H3_E2E_STRICT=1 fails them).
    const char* effectsOpen = nullptr;
    // A regression repro of parity P2: a minimized step list (tests/difftest/e2e_repros/<file>) replayed after the
    // game's start, as H3_E2E_REPLAY does.
    const char* replayFile = nullptr;
    // R-6 (q7-combat): the end of the game decided by checkEndGame(0) from inside a command of the human's turn, run to
    // the main menu in both games. 1 (kBattle): the loss "lose the hero" set to Christian (map header +0x7c type 1,
    // +0x98 his id); he retreats from the zombies: heroLoses' heroKilled, checkEndGame, the defeat. 2 (kDays): the
    // victory "acquire the artifact" set to the nearest free artifact lying on the map around the current hero, who
    // walks to it: hero::giveArtifact's checkForArtifactWin, checkEndGame, the victory. 3 (kBattle): the victory
    // "defeat the hero" set to a computer's hero moved next to Christian (as case 51's); nwcredpill in the combat chat
    // beats him: doCombat's hero-defeat victory and checkEndGame, the victory.
    int endGame = 0;
    // AI-8 (re/tasks/combat.md; battleKind 8, Diff_E2EAiBattles): the zombie two cells east becomes `aiType` creatures
    // (a seeded count, never fleeing, no joining) and Christian learns Magic Arrow; in the visible battle his stacks act
    // by a seeded script (scriptSeed: attacks and shots at a random point of an enemy's hex, steps to random hexes,
    // wait, defend, Magic Arrow at an enemy once a round), the computer plays the monsters; after the script's actions
    // auto combat ends the battle, then its windows are closed and the map compared.
    int aiType = -1;
    int scriptSeed = 0;
};

// A case with an open finding of its host effects (Case::effectsOpen).
Case WithOpen(Case c, const char* finding) {
    c.effectsOpen = finding;
    return c;
}

// A case run only when H3_E2E_MENU_ONLY names it.
Case OptIn(Case c) {
    c.optIn = true;
    return c;
}

// An end-of-game case (Case::endGame): the map, how it begins, the kind.
Case EndGameCase(const char* map, Case::Script script, int kind) {
    Case c{map, script, false, true, 0, 0};
    c.endGame = kind;
    return c;
}

// A repro case: the map, how it begins, the step list's file in tests/difftest/e2e_repros.
Case ReplayCase(const char* map, Case::Script script, const char* file, int quickCombat = 0) {
    Case c{map, script, false, true, 0, 0};
    c.replayFile = file;
    c.quickCombat = quickCombat;
    return c;
}

// A monkey case: the map, how it begins (kDays: a single scenario; kHotSeat: two humans), the seed and the steps.
Case MonkeyCase(const char* map, Case::Script script, uint64_t seed, int steps, int fullSteps, int quickCombat = 0,
                bool optIn = false) {
    Case c{map, script, false, true, 0, 0, optIn};
    c.monkeySeed = seed;
    c.monkeySteps = steps;
    c.monkeyFullSteps = fullSteps;
    c.quickCombat = quickCombat;
    return c;
}
const Case kCases[] = {
    {"A Hard Journey.h3m", Case::kJourney, false, true, 2, 6},
    {"Ina the mage.h3m", Case::kDays, true, true, 0, 0},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0},
    {nullptr, Case::kDays, false, false, 0, 0},
    // Saved from the game (S: the save window, its default name), then L: g_gameCommand 102, oldmain's load arm (the
    // game type window, the lobby's load list) and the loaded game's day.
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 1, 2},
    // The system options' restart: g_gameCommand 107, oldmain's restart arm (resetGame, the setup kept, newMap).
    {"A Hard Journey.h3m", Case::kRestart, false, true, 1, 2},
    // The first RoE campaign from the menu (the campaign window, its first bonus, Begin), each of its three scenarios
    // won at once by the nwcredpill cheat (checkEndGame(1)), oldmain's end of the game (completeCurrentMap, the won
    // scenario's save with saveGame(1) - the overwrite question from the second on -, the next scenario's briefing),
    // the next scenario begun; after the last, the campaign's congratulations, the high scores and the next set's
    // campaign window left. The map is not used.
    {"A Hard Journey.h3m", Case::kCampaign, false, false, 1, 1},
    // A single scenario won at once (nwcredpill): the victory message, oldmain's end of the game - showCongrats(1)
    // with congratsWait, addScoreToHighScore's name dialog, the high scores - and the main menu again.
    {"A Hard Journey.h3m", Case::kWin, false, true, 0, 0},
    // ... and lost at once (nwcbluepill): the defeat message, lostGame, the main menu.
    {"A Hard Journey.h3m", Case::kLose, false, true, 0, 0},
    // The campaign menus without a scenario begun: doCampaignWindow's set chooser (a plate's help, every set but
    // Armageddon's Blade), the campaign windows and briefings cancelled, the custom campaigns, back to the menu.
    {"A Hard Journey.h3m", Case::kCampaignMenu, false, false, 0, 0},
    // Round 9: oldmain's inlined doNewGame / doLoadGame arms the other cases do not take: the multiplayer window
    // cancelled, the tutorial (the stand has no maps	utorial.tut, as the reference install: resetGame, the tutorial's
    // setup, newMap failing, genrltxt 743), the game type window left; the load game type window's single, campaign,
    // tutorial and multiplayer choices with the load list or the multiplayer window cancelled; the high scores and the
    // credits from the main menu.
    {"A Hard Journey.h3m", Case::kMenuPaths, false, false, 0, 0},
    // UI round 5: the hot seat - the multiplayer window's hot seat, a second name, the lobby with two humans seated,
    // begin: advManager::open's hot seat arm (the first player's blackout and "player's turn" box,
    // game::waitForPlayer), then each turn's end hands over to the other human through nextPlayer's waitForPlayer
    // (the blackout screen) and to the computers through showComputerScreen. One day. (The computers' visible moves
    // move the view on both sides since heroes-invisible: animateMove's frames are drawn for them as in moveHero;
    // before, app's ComputerStep put the origin back - re/notes/heroes-invisible.md.)
    Case{"RUS/Arrogance.h3m", Case::kHotSeat, false, true, 1, 1},
    // UI round 7: the Armageddon's Blade set (doCampaignWindow's AB arm: TCampaignWindow(1, 1) with the pack's
    // pictures), its first campaign chosen (the pack's ab.h3c fails to load: the damaged file's message); then the custom campaigns by their plate's click (one in the
    // list: good1.h3c), accepted and its briefing cancelled, accepted again and begun (doCampaignWindow returns 1 from
    // the custom arm), the scenario's start messages.
    {"A Hard Journey.h3m", Case::kCampaignAb, false, false, 0, 0, false, true, "good1.h3c"},
    // Coverage round 17: oldmain's campaign arms the first RoE campaign does not take. The first campaign begun and
    // won scenario by scenario. Before its congratulations
    // the campaigns 1, 2, 4 and 5 are marked completed in both games (SCampaign +0x24, as a player who finished them
    // before has it), so the next RoE window offers the third campaign (Song for the Father): won to its end -
    // the carried heroes of its scenarios, then oldmain's arm of campaign 3 (playFramedVideo 32 "IntroRim.pcx",
    // showCongrats(0), the high scores, the main menu).
    {"A Hard Journey.h3m", Case::kCampaignEnds, false, false, 0, 0},
    // Coverage round 17: doNewGame's tutorial arm with a tutorial map (the reference install has none: the stand copies
    // the case's map as maps\tutorial.tut): resetGame, the tutorial's setup, newMap succeeding (incProgressBar twice),
    // the tutorial game's start and a day.
    {"RUS/Good Witch, Bad Witch.h3m", Case::kTutorial, false, false, 1, 1},
    // Coverage round 17 (opt-in: H3_E2E_MENU_ONLY=15, an open divergence): the first RoE campaign's first scenario
    // restarted from the system options - oldmain's RESTART_ID arm inside a campaign (game::resetGame with the
    // campaign's scenario and setup, the progress bar) - then won and its save made. The game states and dialogs
    // match; 5 pixels of the map behind the restarted scenario's start messages differ (the image draws an object's
    // edge at (460..462, 402..403) where ours shows the water: re/notes/cov17-logic.md).
    {"A Hard Journey.h3m", Case::kCampaignRestart, false, false, 0, 0, true},
    // UI round 13: a single scenario won at once (as kWin) over the map copied without its name: showCongrats(1)'s
    // land name from a map header whose name was never allocated (GOG 0x4f40b8, the high score's 0x4f4233).
    {"A Hard Journey.h3m", Case::kWin, false, true, 0, 0, false, false, nullptr, true},
    // Coverage round 24: the visible battle with Tactics (see Case::tactics).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 1},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 2},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 3},
    // Coverage round 25: the walk through the hero's own Fire Wall (see Case::fireWall).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 1},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, true, false, nullptr, false, 0, 2},
    // UI round 17: the save loaded with a computer as its current player (see Case::computerSave).
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, true},
    // Coverage round 28 (opt-in: H3_E2E_MENU_ONLY=23, an open divergence): "gosolo" on the first day (see
    // Case::goSolo). h3_game does not port the solo mode yet: advManager::main's solo arm never runs (the input world
    // has no g_goSolo / g_soloPos / g_netLocalGamePos), the preferences are not handed over, and the computer's turn for
    // the human's seat with nextPlayer's solo question is not wired (re/notes/cov28-logic.md).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, true, false, nullptr, false, 0, 0, false, true},
    // oor-battle: the visible battle with a -596 stack on cursed ground (see Case::oor).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     true},
    // oor-close-player: the save loaded with its current player outside 0..7 (see Case::oorPlayer): the original faults
    // in advManager::open, ours refuses the load. 8 and -1: updateHeroLocator over the overlaid record's hero ids (the
    // m_towns vector's heap pointers, the world map's fields); 9: drawAdventureMapGems' frame 9.
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false, false, 8},
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false, false, -1},
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false, false, 9},
    // ... and as a hot seat's save (the computerSave case's), loaded through the multiplayer window: -370's record is
    // a local human (waitForPlayer's flag, frame -370), -365's a computer (showComputerScreen's bottom view). (9 is not
    // a case: waitForPlayer's sprintf of the overlaid name - hero 1's bytes, ~600 characters - smashes the image's
    // stack, the process cannot survive it.)
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, true, false, false, -370},
    {"A Hard Journey.h3m", Case::kSaveLoad, false, true, 0, 0, false, false, nullptr, false, 0, 0, true, false, false, -365},
    // combat-result: battles played to their end (see Case::battleKind): a flier's one-hex flight, a necromancer, the
    // placement phase.
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 1},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 2},
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 1, 0, false, false,
     false, INT_MIN, 3},
    // heroes-invisible: the journey on a revealed map (Case::reveal): the computers' walks shown and their heroes drawn.
    {"A Hard Journey.h3m", Case::kJourney, false, true, 2, 6, false, false, nullptr, false, 0, 0, false, false, false,
     INT_MIN, 0, true},
    // parity P4: the same battle as a quick combat (Case::battleKind 4): both games fight it hidden under the
    // executive's loop, one action per pass (C34: the retaliation's 150 ms delay and doCombat's pointer).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 4},
    // heroes-invisible, allies (opt-in: H3_E2E_MENU_ONLY=35, an open divergence): Ina the mage seats the human on
    // player 1, allied with the computer player 2 (the map's teams); the map revealed, two days: the ally's walks are
    // shown and drawn as the enemies' (getMoveShowIt has no team arm), the view follows them - the hero steps and the
    // pixels match. Open: after the computers' turns some underground heroes' destZ is 1 in the image, 0 in ours.
    // aiMakeMove's HeroDestination is left uninitialized but for x -1 (type_point() {}): with no destination
    // chosen its z is the stack's leftover, written to m_pathTargetZ (ours: 0x3ff, z 0; re/notes/heroes-invisible.md).
    {"Ina the mage.h3m", Case::kDays, false, true, 2, 4, true, false, nullptr, false, 0, 0, false, false, false,
     INT_MIN, 0, true},
    // ... and a hot seat on Arrogance Allied: humans 0 and 1, each with a computer ally (5 and 6), two days: the
    // handovers between the humans and the allies' turns. The computers' shown contexts set the elevation button's
    // image (setHeroContext's setElevationToggleImage, redrawAdvScreen(0, 0) when it changed): ours once kept the
    // old one on the second day.
    Case{"RUS/Arrogance Allied.h3m", Case::kHotSeat, false, true, 2, 2},
    // ... the same with nwcwhatisthematrix typed into the chat (opt-in: H3_E2E_MENU_ONLY=37, an open divergence):
    // sendChat takes no cheat in a hot seat (g_game->isMultiplayer; ours once revealed the map). Open: the chat
    // line sent in a hot seat leaves the computer's screen's sky at another frame (re/notes/heroes-invisible.md).
    {"RUS/Arrogance Allied.h3m", Case::kHotSeat, false, true, 2, 2, true, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 0, true},
    // Parity P2: the monkey player (Case::monkeySeed). A single scenario, a hot seat of two humans (a playtest's
    // release-1 game: a random map, players 0 and 1 human), a random map's file played as a scenario with quick combat,
    // a battle map: cases 38-41. The sample's seeds play their steps alike; 39 (seed 2) diverges at step 65 (F19, after
    // F18's fix) and stays opt-in; 40 is sampled since q7-p2 (F17, checkCastSpell's mobilize; re/notes/q7-p2.md).
    MonkeyCase("A Hard Journey.h3m", Case::kDays, 1, 60, 400),
    MonkeyCase("RUS/Arrogance.h3m", Case::kHotSeat, 2, 60, 400, 0, true),
    MonkeyCase("../Random_Maps/random_map_1.h3m", Case::kDays, 3, 40, 400, 1),
    MonkeyCase("RUS/Knee Deep in the Dead.h3m", Case::kDays, 11, 40, 300),
    // Parity P2's minimized repros (tests/difftest/e2e_repros): regression cases of the fixed findings, in the sample.
    // 42: a route clicked on an object: the image keeps the rollover text ("Fountain of Youth (not visited)"); ours
    // once cleared it (F11: doAdvCommand's window redraw).
    ReplayCase("RUS/Knee Deep in the Dead.h3m", Case::kDays, "route_rollover.steps"),
    // 43: the hero clicked twice (a one-step walk): the screen keeps animateMove's last frame; ours once redrew the
    // standing hero (F12).
    ReplayCase("A Hard Journey.h3m", Case::kDays, "hero_facing.steps"),
    // 44: the hot seat's kingdom overview, Enter, Enter: hero 5 and the town's visiting hero once differed (F13: the
    // overview's demobilize past the input's copy).
    ReplayCase("RUS/Arrogance.h3m", Case::kHotSeat, "hotseat_hero_screen.steps"),
    // 45: the hot seat's save, then a route: half the screen once differed (F14).
    ReplayCase("RUS/Arrogance.h3m", Case::kHotSeat, "hotseat_save_route.steps"),
    // 46 (opt-in: H3_E2E_MENU_ONLY=46): the view of the world on a map without an underground: the original's level
    // button test reads the new window's m_origin.m_z before it is set (heap memory: the sun button shown or not by
    // what the allocation held; F15, not a port bug).
    OptIn(ReplayCase("RUS/Knee Deep in the Dead.h3m", Case::kDays, "view_world_level_button.steps")),
    // 47: F13 in a single scenario (minimized from case 38 seed 4's 26 steps): the kingdom overview, Enter, end turn,
    // Escape, dig.
    ReplayCase("A Hard Journey.h3m", Case::kDays, "kingdom_enter_single.steps"),
    // 48: F16 - the hot seat, end turn twice: the waitForPlayer screen after the computers' turns shows the map
    // shrouded (ours once drew the map again at its origin: g_completeDrawEnabled was not ours' draw flag) and the
    // new day's bottom view (doAI's updBottomView was missing).
    ReplayCase("RUS/Arrogance.h3m", Case::kHotSeat, "hotseat_computer_handover.steps"),
    // 49: F17 - the RMG file with quick combat, two turns, the save window: the image lists AUTOSAVE (ours did not
    // autosave at a human's turn end).
    ReplayCase("../Random_Maps/random_map_1.h3m", Case::kDays, "rmg_save_window.steps", 1),
    // 50 (DI-Q7-7): a custom campaign (good1.h3c from the LODs: selectCampaign's index 20) won to its end: the
    // congratulations, the high scores and the main menu - the original never reruns the finished game there.
    {"A Hard Journey.h3m", Case::kCustomEnd, false, false, 0, 0, false, false, "good1.h3c"},
    // 51 (R-1, q7-combat): a computer's hero with nine backpack artifacts moved next to Christian (as case 19's, no
    // Tactics) and attacked; nwcredpill in the combat chat wins the battle on Christian's first turn. doVictory's
    // showLootedArtifacts shows two pages, each after its pickup sample's roll: the samples (host effects), the
    // pages (extended dialogs) and the RNG in the game state compared after each page (Case::battleKind 5).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 5},
    // 52 (H-1, q7-combat): the host-only fixes of sub-block 1 in Christian's battle against the zombies (Case::battleKind
    // 6): option keys, bar help, combat chat, Land Mine and Chain Lightning, then auto combat to the end.
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 6},
    // 53 (R-4, q7-combat): the combat cheat's spell book on a map won by acquiring it: checkEndGame inside the battle
    // (Case::battleKind 7).
    {"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0, false, false, nullptr, false, 0, 0, false, false,
     false, INT_MIN, 7},
    // 54..56 (R-6, q7-combat): checkEndGame from inside the human's commands (Case::endGame): the hero lost by a
    // retreat on a "lose the hero" map, the victory artifact picked up on the map, the victory hero beaten.
    EndGameCase("RUS/Knee Deep in the Dead.h3m", Case::kBattle, 1),
    // (A generated map with a free artifact four cells from the start hero; its name's Russian words, "by default",
    // in the ANSI code page's bytes: fs::path reads a char string so.)
    EndGameCase("../Random_Maps/Lucifer 2024.12.19 20;02 \xef\xee \xf3\xec\xee\xeb\xf7\xe0\xed\xe8\xfe.h3m", Case::kDays, 2),
    EndGameCase("RUS/Knee Deep in the Dead.h3m", Case::kBattle, 3),
    // 57: F18 - the hot seat's save, end turn, Enter, Enter, a click on the bottom bar under Bob's event message, Enter:
    // doNewTurn's setHeroContext queues a mouse move (forceMouseMove) that the same executive loop hands to
    // advManager::main, whose checkScreenScroll scrolls the view south (the pointer at y 594) and demobilizes the hero
    // (ours lost the move: no hook in the turn's context, and a flush when the next turn's loop began).
    ReplayCase("RUS/Arrogance.h3m", Case::kHotSeat, "hotseat_save_town_hero.steps"),
    // 58: L1-03 - Christian walks on day 1, the turn ends, and on day 2 (after the computers' turns) the pointer
    // passes over a grid of cells: setInitialMapOrigin's reseed(0, 0) in doNewTurn's newTurnScreen clears
    // m_seedingValid, so the first hover searches again; ours once kept the flag and hovered on the old search.
    ReplayCase("A Hard Journey.h3m", Case::kDays, "new_day_hover.steps"),
};
constexpr size_t kCaseCount = sizeof kCases / sizeof kCases[0];

// AI-8: the creature types a wandering monster can be (0..144 without the unused rows 122, 124, 126, 128; the war
// machines 145..149 are not monsters), each in two battles (two script seeds): 282 cases, run as the child cases
// kAiBattleBase + k of Zz_E2EMenuCase.
constexpr size_t kAiBattleBase = 1000;
std::vector<int> AiBattleTypes() {
    std::vector<int> v;
    for (int t = 0; t < 145; ++t)
        if (t != 122 && t != 124 && t != 126 && t != 128) v.push_back(t);
    return v;
}
size_t AiBattleCount() { return 2 * AiBattleTypes().size(); }
Case AiBattleCase(size_t k) {
    const std::vector<int> types = AiBattleTypes();
    Case c{"RUS/Knee Deep in the Dead.h3m", Case::kBattle, false, true, 0, 0};
    c.battleKind = 8;
    c.aiType = types[k % types.size()];
    c.scriptSeed = int(k / types.size());
    return c;
}

// UI round 17 (Case::computerSave): the save the case made (the image's games folder; its first .GM1 that is not one
// of the broken ones) read and made a hot-seat save: a second seat in play human (the map header's maximum of humans
// 2, the seat's slot open to humans, the player's human flag +0xe2), its current player a third seat in play left to
// the computer; written to both sides' games folders as .GM2 (the .GM1 removed). A single player's load seats the human
// on the saved current player; the hot seat's load keeps the saved humans, so the game opens on the computer's seat.
void ComputerCurrentSave(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path from;
    for (const auto& e : fs::directory_iterator(fs::path(root) / "games", ec)) {
        const std::string n = e.path().filename().string();
        if (e.is_regular_file() && n.rfind("bad_", 0) != 0 && e.path().extension() == ".GM1") from = e.path();
    }
    if (from.empty()) return;
    h3::save::SaveGameState st;
    {
        h3::res::GzReader gz;  // closed before the file is written again
        if (!gz.Open(from.string())) return;
        if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::Plain, st, nullptr,
                                    nullptr) != 0)
            return;
    }
    std::vector<int> others;
    for (int p = 0; p < 8; ++p) {
        const size_t sl = h3::map::kSlotOffset + h3::map::kSlotSize * size_t(p);
        const bool inPlay = st.mapInfo.raw[sl] || st.mapInfo.raw[sl + 1];
        if (inPlay && !st.isDead[size_t(p)] && st.players[size_t(p)].raw[0xe2] == 0) others.push_back(p);
    }
    std::printf("  the save: current player %d, %zu computer seats in play\n",st.currentPlayer, others.size());
    if (others.size() < 2) return;
    const int human = others[0], computer = others[1];
    st.mapInfo.raw[0x08] = 2;  // CMapHeaderData::m_maxHumans (the multiplayer load lists 2 and more)
    st.mapInfo.raw[h3::map::kSlotOffset + h3::map::kSlotSize * size_t(human)] = 1;  // canBeHuman
    st.players[size_t(human)].raw[0xe2] = 1;
    st.currentPlayer = computer;
    std::printf("  the save made a hot seat's: seat %d human, the current player %d\n",human, computer);
    savetest::Recording rec;
    savetest::OurFile f(rec);
    if (h3::save::SaveGameData(st, f) != 0) return;
    fs::path to = from.filename();
    to.replace_extension(".GM2");
    for (const fs::path dir : {fs::path(root) / "games", fs::path(root) / "ours" / "games"}) {
        fs::remove(dir / from.filename(), ec);
        h3::res::GzWriter w;
        if (!w.Open((dir / to).string(), "wb6")) continue;
        w.Write(rec.data.data(), unsigned(rec.data.size()));
        w.Close();
    }
}

// oor-close-player (Case::oorPlayer): the case's save (as ComputerCurrentSave finds it) rewritten with its current
// player `value`, under the same name in both sides' games folders.
void OorPlayerSave(const std::string& root, int value) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path from;
    for (const auto& e : fs::directory_iterator(fs::path(root) / "games", ec)) {
        const std::string n = e.path().filename().string();
        if (e.is_regular_file() && n.rfind("bad_", 0) != 0 &&
            (e.path().extension() == ".GM1" || e.path().extension() == ".GM2"))  // (.GM2: ComputerCurrentSave's)
            from = e.path();
    }
    if (from.empty()) return;
    h3::save::SaveGameState st;
    {
        h3::res::GzReader gz;  // closed before the file is written again
        if (!gz.Open(from.string())) return;
        if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::Plain, st, nullptr,
                                    nullptr) != 0)
            return;
    }
    std::printf("  the save: current player %d, rewritten as %d\n", st.currentPlayer, value);
    st.currentPlayer = value;
    savetest::Recording rec;
    savetest::OurFile f(rec);
    if (h3::save::SaveGameData(st, f) != 0) return;
    for (const fs::path dir : {fs::path(root) / "games", fs::path(root) / "ours" / "games"}) {
        h3::res::GzWriter w;
        if (!w.Open((dir / from.filename()).string(), "wb6")) continue;
        w.Write(rec.data.data(), unsigned(rec.data.size()));
        w.Close();
    }
}

std::string Env(const char* n) {
    const char* v = std::getenv(n);
    return v ? v : "";
}

void SavePpm(const std::string& path, const uint16_t* screen) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6 800 600 255\n");
    for (int i = 0; i < 800 * 600; ++i) {
        const uint16_t p = screen[i];
        const uint8_t rgb[3] = {uint8_t((p >> 11) << 3), uint8_t(((p >> 5) & 63) << 2), uint8_t((p & 31) << 3)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

// newMap's towns are copies of one town::town object made on the stack (processOnMapTowns' resize): the fields its
// constructor leaves are that stack's bytes, in every town alike. newMap writes most of them; what it leaves -
// m_threateningHeroes (+0x03), a neutral town's +0x32, portalCount and the mage guild's slots past guildSpells[level] + 1 of each level - is the original's undefined
// state (the stack of the image's run). Ours takes the image's, as the newMap stands do with the town prototype.
void AdoptTownGarbage(const uint8_t* g, h3::play::GameState& st, const h3::game::TownConstants& c) {
    uint32_t first = 0, last = 0;
    std::memcpy(&first, g + 0x21610 + 4, 4);
    std::memcpy(&last, g + 0x21610 + 8, 4);
    const size_t n = first && last > first ? (last - first) / h3::game::kTownStateSize : 0;
    std::vector<h3::game::TownState>& towns = st.game.towns;
    for (size_t i = 0; i < n && i < towns.size(); ++i) {
        h3::game::TownState img;
        h3::game::TownFromBytes(reinterpret_cast<const uint8_t*>(uintptr_t(first)) + i * h3::game::kTownStateSize, img);
        h3::game::TownState& t = towns[i];
        t.portalCount = img.portalCount;
        t.unk03 = img.unk03;  // m_threateningHeroes: town::town does not initialize it
        // +0x32: town::town leaves it, claimTown clears it: a town no one owns keeps the prototype's stack byte.
        if (t.owner == -1) t.unk32 = img.unk32;
        for (int level = 1; level <= h3::game::kGuildLevelCount; ++level)
            for (int slot = c.guildSpells[level] + 1; slot < h3::game::kGuildSlotCount; ++slot)
                if (slot >= 0) t.spells[level - 1][slot] = img.spells[level - 1][slot];
    }
}

// A campaign scenario's newMap: the map header is the briefing's copy of a stack NewSMapHeader
// (CampaignHeaderStruct::loadScenario into TCampaignBrief's local, then select's g_game->m_mapHeader = preview), so its
// undefined bytes are that stack's (the bytes game::load leaves too: e2etest::UndefinedHeaderByte); and the hero
// setups' type_point m_location (+0x301) keeps the bits outside x / y / z (word +0x301 bits 10..15, word +0x303 bits
// 14..15) from newMap's reader frame, which lies deeper in the stack under the briefing than under the lobby.
void AdoptCampaignGarbage(const uint8_t* g, h3::map::NewMapGame& game) {
    for (size_t off = 0; off < 0x2d0; ++off)
        if (e2etest::UndefinedHeaderByte(off)) game.map.header.raw[off] = g[0x1f86c + off];
    h3::map::ScenarioState& sc = game.map.scenario;
    for (int i = 0; i < 156; ++i) {
        uint8_t* e = sc.heroSetups.data() + size_t(i) * h3::map::kHeroSetupSize;
        const uint8_t* img = g + 0xa4 + size_t(i) * h3::map::kHeroSetupSize;
        e[0x302] = uint8_t((e[0x302] & 0x03) | (img[0x302] & 0xfc));
        e[0x304] = uint8_t((e[0x304] & 0x3f) | (img[0x304] & 0xc0));
    }
}

// The comparison after a step: "" when alike.
struct Checker {
    Stand& s;
    std::string shots = Env("H3_E2E_SHOTS");  // a folder: the screens of each step that differs (PPM)
    int step = 0;
    int bad = 0;
    int adopted = 0;       // the game (App::gamesMade) whose garbage (newMap's or game::load's) ours took from the image
    int aligned = 0;       // the animation tick's alignments
    int knownSteps = 0;    // steps whose host effects differed only by the open findings (CompareHostEffects)
    const char* effectsOpen = nullptr;  // Case::effectsOpen
    bool briefSinceGame = false;  // a campaign briefing was open since the game was made (newMap or a load)

    // The whole game state once both sides have one (ours: newMap or a load made it).
    std::string State() {
        if (!s.app->gameReady) return {};
        uint8_t* g = s.ImageGame();
        if (!g) return "no image game";
        if (adopted != s.app->gamesMade) {
            if (s.app->loadedGame) {
                // What game::load leaves as its allocations had them (the heroes' and boats' position bits, the
                // objects' random byte, the header's stack bytes, ...), as Diff_E2E_* adopt after a load.
                h3::save::SaveGameState img;
                savetest::ReadImageGame(g, img);
                e2etest::AdoptHeroBits(img, s.app->state);
                s.app->state.rest.extras.boatPositionBits = img.extras.boatPositionBits;
                e2etest::AdoptLoadGarbage(g, s.app->state.game);
            } else {
                // What newMap leaves as the stack had it (the heroes' and boats' position bits, the lists' packed
                // points, ...): e2etest::AdoptGarbage, as the E2E tests do after newMap.
                e2etest::AdoptGarbage(g, s.app->state);
                AdoptTownGarbage(g, s.app->state, s.app->data.townConstants);
            }
            adopted = s.app->gamesMade;
            briefSinceGame = false;
        }
        // Every briefing shown copies a stack header into the game again (the next scenario's after a win; after a
        // loaded game too, once a briefing has run over it: a scored campaign scenario's save loaded).
        for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow)
            if (dynamic_cast<h3::ui::menu::CampaignBrief*>(w)) briefSinceGame = true;
        if (s.app->state.game.campaign && (!s.app->loadedGame || briefSinceGame))
            AdoptCampaignGarbage(g, s.app->state.game);
        // ADV-F42: the save window (S) with a save's row selected: setCurrentMap / updateGameVars copy the row's map
        // header into the game (NewSMapHeader::assignData), and getHeaders read every save into one stack row
        // (GameSelectionHeadersStruct temp), whose header SavedGameHeader::load leaves partly as the stack had it
        // (the other condition types' data: UndefinedHeaderByte, as Diff_MainMenu's load and save modes). Closing
        // the window puts the game's own header back (backupGameHeaders(g_game, g_saveHeader)).
        for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow)
            if (auto* lw = dynamic_cast<h3::ui::menu::LobbyWindow*>(w))
                if (lw->saveMode && lw->currentMap != -1)
                    for (size_t off = 0; off < 0x2d0; ++off)
                        if (e2etest::UndefinedHeaderByte(off))
                            s.app->state.game.map.header.raw[off] = g[0x1f86c + off];
        // AI-01 (re/notes/q4-adv-ai.md): a hero whose target was lost (x -1 on both sides) keeps the inner moveHero's
        // uninitialised HeroDestination z: the stack dword stopCursor, demobilizeCurrHero, town::swapHeroes,
        // armyGroup::merge, doQuickView, ... (and the host's own calls) left there - a heap pointer's bits, no model.
        // Nothing reads it while x is -1: the image's z is taken from ours.
        for (size_t i = 0; i < s.app->state.game.heroes.size(); ++i) {
            const h3::game::HeroState& h = s.app->state.game.heroes[i];
            uint8_t* ih = g + 0x21620 + i * h3::game::kHeroStateSize;
            int32_t imageDestX = 0;
            std::memcpy(&imageDestX, ih + 0x35, 4);
            if (h.destX == -1 && imageDestX == -1) std::memcpy(ih + 0x3d, &h.destZ, 2);
        }
        wholecmp::Options wo;
        if (std::getenv("H3_E2E_ALLDIFFS")) wo.maxDiffs = 64;
        return wholecmp::CompareGame(g, s.app->state, wo);
    }

    // The visible battle (while ours runs its combat manager): the image's combatManager (g_combatManager) against our
    // battle serialized over a copy of it (combat_stand::SerializeBattle: every field the model holds; what it does
    // not hold is the image's own), the update rectangle and the containers left out, the spell queues by content.
    std::string BattleDiff() {
        if (!s.app->battle) return {};
        const uint8_t* cm = reinterpret_cast<const uint8_t*>(
            uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(0x6993d0u))));  // g_combatManager (GOG)
        if (!cm) return "no image combat manager";
        using namespace h3::combat;
        const h3::combat::Battle& b = *s.app->battle;
        std::vector<uint8_t> expect(cm, cm + kCombatManagerSize);
        combat_stand::SerializeBattle(b, expect.data(), uint32_t(uintptr_t(cm)));
        std::string out;
        int shown = 0;
        // What the model does not hold, with the reasons: the creature record's text and resource pointers (+0x7c,
        // +0x80, +0x88..+0x93: opaque handles in the model) and the stack's loaded pictures and sounds
        // (+0x164..+0x18f); a hex's dead lists past their count (+0x20 side, +0x2e index, +0x3c second hex, 14 each:
        // never written by the original, its heap's old bytes).
        auto modelled = [&](uint32_t off) {
            if (off >= combat_stand::ca::kCmSquares && off < combat_stand::ca::kCmSquares + kHexCount * combat_stand::ca::kSquareSize) {
                const uint32_t cell = (off - combat_stand::ca::kCmSquares) / combat_stand::ca::kSquareSize;
                const uint32_t in = (off - combat_stand::ca::kCmSquares) % combat_stand::ca::kSquareSize;
                const int32_t count = b.dead[cell].count;
                for (uint32_t list : {0x20u, 0x2eu, 0x3cu})
                    if (in >= list && in < list + uint32_t(kDeadPerHex) && int32_t(in - list) >= count) return false;
            }
            if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
                const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
                if ((in >= 0x7c && in < 0x84) || (in >= 0x88 && in < 0x94) || (in >= 0x164 && in < 0x190)) return false;
            }
            return true;
        };
        for (uint32_t off = 0; off < kCombatManagerSize; ++off) {
            if (expect[off] == cm[off] || !modelled(off)) continue;
            if (off >= combat_stand::ca::kCmUpdateRect && off < combat_stand::ca::kCmUpdateRect + 16) continue;
            if (off >= 0x545c && off < 0x547c) continue;    // the Eagle Eye sets (containers)
            if (off >= 0x13d5c && off < 0x13d68) continue;  // the obstacle vector
            if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
                const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
                if (in >= kSpellQueueOffset && in < kSpellQueueOffset + kSpellQueueSize) continue;
                if (in >= kStackVectorsOffset && in < kStackVectorsOffset + kStackVectorsSize) continue;
                if (shown++ < 6) {
                    const uint32_t flat = (off - kStacksOffset) / kBattleStackSize;
                    char tmp[96];
                    std::snprintf(tmp, sizeof tmp, "stack[%u][%u]+%x %02x/%02x ", flat / 21, flat % 21, in, cm[off],
                                  expect[off]);
                    out += tmp;
                }
                continue;
            }
            if (shown++ < 6) {
                char tmp[64];
                std::snprintf(tmp, sizeof tmp, "cm+%x %02x/%02x ", off, cm[off], expect[off]);
                out += tmp;
            }
        }
        if (shown > 6) out += "(" + std::to_string(shown) + " bytes)";
        if (std::getenv("H3_E2E_BATTLE_DUMP") && shown) {
            auto dump = [&](const char* name, uint32_t off, int n) {
                out += std::string(" ") + name + ":";
                for (int k = 0; k < n; k += 4) {
                    uint32_t a = 0, e = 0;
                    std::memcpy(&a, cm + off + k, 4);
                    std::memcpy(&e, expect.data() + off + k, 4);
                    char tmp[40];
                    std::snprintf(tmp, sizeof tmp, " %x/%x", a, e);
                    out += tmp;
                }
            };
            dump("17c4", 0x17c4, 0x1c);
            dump("53fc", 0x53fc, 8);
            for (int st : {0, 4, 5, 21}) {
                const uint32_t base = kStacksOffset + uint32_t(st) * uint32_t(kBattleStackSize);
                out += " s" + std::to_string(st);
                dump("c", base + 0xc, 4);
                dump("3c", base + 0x3c, 8);
                dump("7c", base + 0x7c, 0x1c);
                dump("fc", base + 0xfc, 4);
                dump("164", base + 0x164, 0x28);
                dump("454", base + 0x454, 4);
            }
        }
        if (std::getenv("H3_E2E_BATTLE_ALL") && shown) {  // every differing range
            uint32_t from = 0;
            bool open = false;
            for (uint32_t off = 0; off <= kCombatManagerSize; ++off) {
                const bool d = off < kCombatManagerSize && expect[off] != cm[off];
                if (d && !open) from = off, open = true;
                if (!d && open) {
                    open = false;
                    char tmp[64];
                    if (from >= kStacksOffset && from < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize)
                        std::snprintf(tmp, sizeof tmp, " s%u+%x..%x", (from - kStacksOffset) / uint32_t(kBattleStackSize),
                                      (from - kStacksOffset) % uint32_t(kBattleStackSize),
                                      (off - kStacksOffset) % uint32_t(kBattleStackSize));
                    else
                        std::snprintf(tmp, sizeof tmp, " %x..%x", from, off);
                    out += tmp;
                }
            }
        }
        return out;
    }

    std::string Frame() {
        const uint16_t* a = s.image.screen.data();
        const uint16_t* b = s.app->platform.Pixels();
        int n = 0, l = 800, t = 600, r = -1, bt = -1;
        for (int y = 0; y < 600; ++y)
            for (int x = 0; x < 800; ++x)
                if (a[y * 800 + x] != b[y * 800 + x]) {
                    ++n;
                    l = std::min(l, x), t = std::min(t, y), r = std::max(r, x), bt = std::max(bt, y);
                }
        if (!n) return {};
        char m[120];
        std::snprintf(m, sizeof m, "%d pixels differ in [%d,%d]-[%d,%d]", n, l, t, r, bt);
        return m;
    }

    bool Check(const char* what) {
        ++step;
        std::string d;
        auto add = [&d](const std::string& s) {
            if (!s.empty()) d += (d.empty() ? "" : "; ") + s;
        };
        if (s.image.finished != s.ours.finished)
            add("finished: image " + (s.image.finished ? s.image.end : "no") + ", ours " +
                (s.ours.finished ? s.ours.end : "no"));
        // The adventure map's animation tick: the original's walk and the computers' visible moves animate each step
        // (moveHero's frames: not ported, re/notes/app.md), so the tick may drift in those steps. It is aligned to the
        // image's (and our map redrawn) before the screens are compared; each alignment is reported.
        std::string note;
        // (Not once the image has faulted: its adventure manager is what it was at the fault - oor-close-player's
        // overlaid current player faulted again here, in drawAdventureMapGems, outside the image's guard.)
        if (!s.image.finished && s.app->mapAnimCounter && s.app->redrawMapAlone) {
            const uint8_t* adv = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(0x699268))));
            int32_t imageTick = 0;
            if (adv) std::memcpy(&imageTick, adv + 0x100, 4);
            if (adv && imageTick != *s.app->mapAnimCounter) {
                note = "animation tick aligned (image " + std::to_string(imageTick) + ", ours " +
                       std::to_string(*s.app->mapAnimCounter) + ")";
                *s.app->mapAnimCounter = imageTick;
                // Both maps drawn again at that tick, with the windows over the adventure window drawn after them:
                // the image's advManager::completeDraw(origin, 0, 1) 0x40f3f0 and heroWindow::drawWindow(0, all)
                // 0x5ff020 of each window after m_advWindow (+0x44) in the window manager's list (+0x50, next +8).
                uint32_t origin = 0;
                std::memcpy(&origin, adv + 0xe4, 4);
                auto sx = [](uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); };
                void* advp = const_cast<uint8_t*>(adv);
                ref::CallThis<void>(0x40f3f0u, advp, sx(origin, 10), sx(origin >> 16, 10), sx(origin >> 26, 4), 0, 1);
                const uint32_t wm = *reinterpret_cast<const uint32_t*>(uintptr_t(0x699280));
                uint32_t advWindow = 0;
                std::memcpy(&advWindow, adv + 0x44, 4);
                bool above = false;
                for (uint32_t w = *reinterpret_cast<const uint32_t*>(uintptr_t(wm + 0x50)); w;
                     w = *reinterpret_cast<const uint32_t*>(uintptr_t(w + 8))) {
                    if (above) ref::CallThis<void>(0x5ff020u, reinterpret_cast<void*>(uintptr_t(w)), 0, -65535, 65535);
                    if (w == advWindow) above = true;
                }
                s.app->redrawMapAlone();
                ++aligned;
            }
        }
        const std::string f = Frame();
        if (!f.empty()) add("screen: " + f);
        // The replay viewer's redraw leaves the shield over the radar where the game shows it (m_heroLogoShowing +0x38c).
        if (f.empty() && !s.image.finished && !s.ours.finished && s.app->redrawMapView) {
            const uint8_t* adv = reinterpret_cast<const uint8_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(0x699268))));
            int32_t shield = 0;
            if (adv) std::memcpy(&shield, adv + 0x38c, 4);
            if (shield) {
                // Only there: between two players' turns the map is black in the game, the viewer shows it.
                uint16_t* const ours = s.app->platform.Pixels();
                const std::vector<uint16_t> before(ours, ours + 800 * 600);
                s.app->redrawMapView();
                int other = 0;
                for (int y = 26; y < 26 + 144; ++y)
                    for (int x = 630; x < 630 + 144; ++x) other += ours[y * 800 + x] != before[size_t(y * 800 + x)];
                std::copy(before.begin(), before.end(), ours);
                if (other) add("the radar after the viewer's redraw: " + std::to_string(other) + " pixels differ");
                note += std::string(note.empty() ? "" : "; ") + "the shield compared after the viewer's redraw";
            }
        }
        // The CRT rand (the original has one; ours: the game's, earlySetup's before the game).
        const uint32_t imageRand = s.ImageRandState(), ourRand = s.app->state.game.rng.State();
        if (!rngtrace::Compare(s.app->state.game.rng, "e2e step")) add("rand trace: " + rngtrace::LastReport());
        if (imageRand != ourRand)
            add("rand: image " + std::to_string(imageRand) + " ours " + std::to_string(ourRand) + " (earlySetup's " +
                std::to_string(s.app->data.rng.State()) + ")");
        if (!s.image.finished && !s.ours.finished) {
            const std::string w = State();
            if (!w.empty()) add("state: " + w);
            const std::string bt = BattleDiff();
            if (!bt.empty()) add("battle: " + bt);
        }
        if (s.image.dialogs.size() != s.ours.dialogs.size()) {
            add("dialogs: image " + std::to_string(s.image.dialogs.size()) + ", ours " +
                std::to_string(s.ours.dialogs.size()));
        }
        // Ours never asks for a box the player cannot leave (App::RunNormalDialog refuses it after the hook).
        for (size_t i = 0; i < s.ours.dialogs.size(); ++i)
            if (!s.ours.dialogs[i].extended && !h3::ui::NormalDialogClosable(s.ours.dialogs[i].type))
                add("ours dialog " + std::to_string(i) + " has no button: " + s.ours.dialogs[i].Describe());
        for (size_t i = 0; i < std::min(s.image.dialogs.size(), s.ours.dialogs.size()); ++i)
            if (!(s.image.dialogs[i] == s.ours.dialogs[i]))
                add("dialog " + std::to_string(i) + ": image " + s.image.dialogs[i].Describe() + " / ours " +
                    s.ours.dialogs[i].Describe());
        // The heroes' steps of the step (the human's walks, the computers' turns): shown or not, the walking hero drawn
        // or not. A computer's hero walking where the local player sees it was once hidden on our side (the context's
        // blackoutComputer never followed g_config): the screens at the waits matched, the walks between them did not.
        if (s.image.moves != s.ours.moves) {
            size_t i = 0;
            while (i < s.image.moves.size() && i < s.ours.moves.size() && s.image.moves[i] == s.ours.moves[i]) ++i;
            add("hero steps: image " + std::to_string(s.image.moves.size()) + ", ours " +
                std::to_string(s.ours.moves.size()) + "; first difference at " + std::to_string(i) + ": image " +
                (i < s.image.moves.size() ? s.image.moves[i] : std::string("-")) + " / ours " +
                (i < s.ours.moves.size() ? s.ours.moves[i] : std::string("-")));
        }
        // Parity P2: the host effects (sound, music and video requests, the dialogs' answers, the pointer) and ours'
        // refusals.
        std::string known;
        const std::string effects = CompareHostEffects(s.image, s.ours, &known);
        if (!effects.empty() && effectsOpen && !std::getenv("H3_E2E_STRICT"))
            known += (known.empty() ? "" : "; ") + std::string(effectsOpen) + " (" + effects + ")";
        else
            add(effects);
        add(RefusalFailure(s.image, s.ours));
        if (!known.empty()) {
            ++knownSteps;
            std::printf("    known: %s\n", known.c_str());
        }
        std::printf("  [e2e] step %d %s: image %s (polls %llu, blits %d), ours %s (polls %llu, blits %d)%s%s\n", step,
                    what, s.image.finished ? ("finished: " + s.image.end).c_str() : "waiting",
                    (unsigned long long)s.image.polls, s.image.blits,
                    s.ours.finished ? ("finished: " + s.ours.end).c_str() : "waiting",
                    (unsigned long long)s.ours.polls, s.ours.blits, d.empty() ? "" : "\n    DIFF: ", d.c_str());
        if (!note.empty()) std::printf("    note: %s\n", note.c_str());
        if (s.image.clock != s.ours.clock)
            std::printf("    note: the clocks: image %u, ours %u\n", s.image.clock, s.ours.clock);
        if (std::getenv("H3_E2E_TRACE") && s.app->gameReady) {
            const uint8_t* g = s.ImageGame();
            uint32_t first = 0, last = 0;
            std::memcpy(&first, g + 0x4e7ac + 4, 4);
            std::memcpy(&last, g + 0x4e7ac + 8, 4);
            std::map<uint32_t, int> types;
            for (uint32_t q = first; q && q < last; q += 4) ++types[*reinterpret_cast<const uint32_t*>(uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(q))))];
            if (const char* hv = std::getenv("H3_E2E_HERO")) {
                const int id = std::atoi(hv);
                const h3::game::HeroState& h = s.app->state.game.heroes[size_t(id)];
                uint8_t ib[h3::game::kHeroStateSize];
                h3::game::HeroToBytes(h, ib);
                const uint8_t* img = g + 0x21620 + size_t(id) * h3::game::kHeroStateSize;
                h3::game::HeroState ih;
                h3::game::HeroFromBytes(img, ih);
                std::printf("    hero %d: image at %d,%d,%d dest %d,%d,%d owner %d move %d; ours at %d,%d,%d dest %d,%d,%d owner %d move %d\n",
                            id, ih.x, ih.y, ih.z, ih.destX, ih.destY, ih.destZ, ih.owner, ih.movement, h.x, h.y, h.z,
                            h.destX, h.destY, h.destZ, h.owner, h.movement);
            }
            std::printf("    image records:");
            for (const auto& t : types) std::printf(" %06x x%d", t.first, t.second);
            if (const uint32_t adv = *reinterpret_cast<const uint32_t*>(uintptr_t(0x699268)))  // advManager +0x20c
                std::printf("\n    curHeroMobile: image %d ours %d", *reinterpret_cast<const int32_t*>(uintptr_t(adv + 0x20c)),
                            s.app->curHeroMobile ? int(*s.app->curHeroMobile) : -1);
            std::printf("\n    ours: shroud %zu, show hero %zu, play %zu\n", s.app->state.game.shroudRecords.size(),
                        s.app->state.game.showHeroRecords.size(), s.app->state.game.playRecords.size());
        }
        if (std::getenv("H3_E2E_TRACE")) {
            int windows = 0;
            for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow) ++windows;
            std::printf("    ours: dialog nest %d, windows %d\n", s.app->ui.dialogNestCount, windows);
        }
        if (!s.image.moves.empty() || !s.ours.moves.empty())
            std::printf("    hero steps: image %zu, ours %zu\n", s.image.moves.size(), s.ours.moves.size());
        for (const Dialog& dl : s.image.dialogs) std::printf("    image dialog: %s\n", dl.Describe().c_str());
        for (const Dialog& dl : s.ours.dialogs) std::printf("    ours dialog: %s\n", dl.Describe().c_str());
        for (const std::string& c : s.image.calls) std::printf("    image: %s\n", c.c_str());
        for (const std::string& c : s.ours.calls) std::printf("    ours: %s\n", c.c_str());
        if (!d.empty() || std::getenv("H3_E2E_EFFECTS")) {
            for (const std::string& e : s.image.effects) std::printf("    image effect: %s\n", e.c_str());
            for (const std::string& e : s.ours.effects) std::printf("    ours effect: %s\n", e.c_str());
            for (const std::string& e : s.ours.refusals) std::printf("    ours refusal: %s\n", e.c_str());
        }
        if ((!d.empty() || std::getenv("H3_E2E_SHOTS_ALL")) && !shots.empty()) {
            SavePpm(shots + "/step" + std::to_string(step) + "_image.ppm", s.image.screen.data());
            SavePpm(shots + "/step" + std::to_string(step) + "_ours.ppm", s.app->platform.Pixels());
        }
        if (!d.empty()) ++bad;
        return d.empty();
    }
};

std::string MakeRoot(const Case& c) {
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / ("h3_e2e_menu_" + std::to_string(GetCurrentProcessId()));
    fs::remove_all(dir, ec);
    for (const char* sub : {"maps", "games", "random_maps"}) fs::create_directories(dir / sub, ec);
    if (c.map && !c.noName)
        fs::copy_file(fs::path(test::OriginalDir()) / "Maps" / fs::path(c.map),
                      dir / "maps" / fs::path(c.map).filename(), ec);
    if (ec) return {};
    if (c.map && c.noName) {
        // The decompressed map with the name's length (after the version, the hero flag, the size and the underground
        // flag) set to 0 and its bytes dropped, compressed again.
        h3::map::GzMapFile in;
        if (!in.Open((fs::path(test::OriginalDir()) / "Maps" / fs::path(c.map)).string())) return {};
        std::vector<uint8_t> v;
        uint8_t buf[4096];
        for (int n; (n = in.Read(buf, int(sizeof buf))) > 0;) v.insert(v.end(), buf, buf + n);
        const size_t at = 4 + 1 + 4 + 1;
        if (v.size() < at + 4) return {};
        uint32_t len = 0;
        std::memcpy(&len, v.data() + at, 4);
        if (at + 4 + len > v.size()) return {};
        v.erase(v.begin() + ptrdiff_t(at + 4), v.begin() + ptrdiff_t(at + 4 + len));
        std::memset(v.data() + at, 0, 4);
        h3::res::GzWriter w;
        if (!w.Open((dir / "maps" / fs::path(c.map).filename()).string(), "wb6")) return {};
        w.Write(v.data(), unsigned(v.size()));
        w.Close();
    }
    if (c.script == Case::kTutorial)
        fs::copy_file(fs::path(test::OriginalDir()) / "Maps" / fs::path(c.map), dir / "maps" / "tutorial.tut", ec);
    if (ec) return {};
    if (c.customCampaign) {
        // The campaign file from the game's archives (H3bitmap.lod holds the RoE / SoD campaigns).
        h3::res::LodArchive lod;
        std::vector<uint8_t> bytes;
        const int at = lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod") ? lod.FindIndex(c.customCampaign) : -1;
        if (at < 0 || !lod.Read(at, bytes)) return {};
        std::FILE* out = std::fopen((dir / "maps" / c.customCampaign).string().c_str(), "wb");
        if (!out) return {};
        std::fwrite(bytes.data(), 1, bytes.size(), out);
        std::fclose(out);
    }
    return dir.string();
}

// ADV-F43: philAI::doAI's danger map is new long[mapSize] (GOG 0x525e80), cleared only when a hero other than the
// current one moves: a current hero that moves first - after a hot-seat save loaded on a computer's turn open's
// setHeroContext makes m_heroes[0] current - searches with the block as the heap left it. The image's blocks are
// copied as they come from operator new (doAI's call patched), in order, and ours reads them through
// App::aiUninitializedDanger (each doAI asks once, before its first move).
std::deque<std::vector<uint8_t>> g_dangerBlocks;
void* __cdecl DangerNew(uint32_t size) {
    void* p = ref::CallCdecl<void*>(ref::Addr{0x617492, 0x616532}, size);  // operator new
    if (p) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        g_dangerBlocks.emplace_back(b, b + size);
    }
    return p;
}
bool TakeDangerBlock(std::vector<int32_t>& v) {
    if (g_dangerBlocks.empty()) return false;
    const std::vector<uint8_t> b = std::move(g_dangerBlocks.front());
    g_dangerBlocks.pop_front();
    if (b.size() != v.size() * sizeof(int32_t)) return false;
    std::memcpy(v.data(), b.data(), b.size());
    return true;
}

}  // namespace

// One case in this process (started by Diff_E2EMenu with H3_E2E_MENU_CASE).
TEST(Zz_E2EMenuCase) {
    const std::string which = Env("H3_E2E_MENU_CASE");
    if (which.empty()) SKIP("run by Diff_E2EMenu");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const size_t caseIndex = size_t(std::atoi(which.c_str()));
    const bool aiBattle = caseIndex >= kAiBattleBase && caseIndex < kAiBattleBase + AiBattleCount();
    if (caseIndex >= kCaseCount && !aiBattle) SKIP("no such case");
    Case c = aiBattle ? AiBattleCase(caseIndex - kAiBattleBase) : kCases[caseIndex];
    // H3_E2E_MAP: another test map for this case's script (a path under Maps).
    const std::string mapOverride = Env("H3_E2E_MAP");
    if (!mapOverride.empty()) c.map = mapOverride.c_str();
    std::printf("  case %zu: %s\n", caseIndex, c.map ? c.map : "a random map");
    // The process's own folder: the stand makes the image's current directory its temporary folder (removed at the
    // end), so the monkey's step lists are written relative to this one.
    const fs::path startDir = fs::current_path();
    const std::string root = MakeRoot(c);
    CHECK(!root.empty());
    if (root.empty()) return;
    int bad = 0;
    {
        Stand s(root);
        CHECK(s.Ok());
        if (!s.Ok()) return;
        if (c.quickCombat) s.registryDwords.push_back({"Quick Combat", uint32_t(c.quickCombat)});
        if (!s.Start()) {
            std::printf("  start: %s\n", s.Error().c_str());
            CHECK(false);
            return;
        }
        // ADV-F43: doAI's danger blocks from the image to ours (see DangerNew).
        g_dangerBlocks.clear();
        const nmtest::CallPatch dangerPatch(ref::Addr{0x526360, 0}, ref::Addr{0x617492, 0x616532}, 0, 0x362,
                                            reinterpret_cast<const void*>(&DangerNew));
        CHECK(dangerPatch.Ok());
        s.app->aiUninitializedDanger = TakeDangerBlock;
        Checker ch{s};
        ch.effectsOpen = c.effectsOpen;
        ch.Check("main menu");
        auto live = [&] { return !s.image.finished && !s.ours.finished; };
        auto step = [&](const char* what, const std::vector<Input>& in) {
            if (!live()) return false;
            s.Step(in);
            return ch.Check(what);
        };
        // A dialog of ours is open (the adventure screen itself is an executive's loop: no dialog nesting).
        auto dialogOpen = [&] { return s.app->ui.dialogNestCount > 0; };
        // R-6 (Case::endGame): the game ended inside a command - its messages closed (the artifact's, the victory's or
        // the defeat's), then a won game's congratulations, the high score's name and the high scores, a lost game's
        // last screen; the main menu again, ours with the game over.
        const int gamesEndedBefore = s.app->gamesEnded;
        auto endOfGame = [&](bool win) {
            for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("the end message closed", Key(0x1c));
            if (win) {
                step("a key on the congratulations", Key(0x1c));
                step("the high score's name: a letter", Key(0x1e));
                step("the high score's name taken", Key(0x1c));
                step("the high scores closed", Key(0x01));
            } else {
                step("a key on the defeat", Key(0x1c));
            }
            step("the main menu again", Move(400, 300));
            // oldmain's end of the game ran once (App::EndOfGame: the turn's g_gameOver).
            const bool ended = s.app->gamesEnded == gamesEndedBefore + 1;
            std::printf("  [e2e] R-6: ours %s\n", ended ? "ended the game" : "DID NOT END THE GAME");
            if (!ended) ++ch.bad;
        };
        // The cheat code typed into the adventure window's chat (Tab opens it, Enter sends it).
        auto type = [&](const char* what, const char* text) {
            static const std::map<char, int> kScan = {{'a', 0x1e}, {'b', 0x30}, {'c', 0x2e}, {'d', 0x20}, {'e', 0x12},
                                                      {'i', 0x17}, {'l', 0x26}, {'n', 0x31}, {'p', 0x19}, {'r', 0x13},
                                                      {'u', 0x16}, {'w', 0x11}, {'g', 0x22}, {'o', 0x18},
                                                      {'s', 0x1f}, {'h', 0x23}, {'t', 0x14}, {'m', 0x32},
                                                      {'x', 0x2d}};
            std::vector<Input> in;
            for (const char* c = text; *c; ++c) {
                const std::vector<Input> k = Key(kScan.at(*c));
                in.insert(in.end(), k.begin(), k.end());
            }
            step(what, in);
        };
        step("new game", Click(643, 65));
        if (c.script == Case::kCampaign) {
            step("campaign", Click(646, 298));
            step("the RoE campaigns", Click(637, 181));
            step("the first campaign", Click(190, 130));
            // The briefing flashes the scenarios' regions six times (125 ms each) and ignores the input meanwhile.
            step("the regions flash", Move(500, 480));
            step("the regions flash", Move(502, 482));
            step("over the first bonus", Move(505, 487));
            step("the first bonus", Click(505, 487));
            step("the first bonus again", Click(505, 487));
            step("over Begin", Move(549, 556));
            step("begin the scenario", Click(549, 556));
            for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            // Each scenario won at once and saved, the next one begun from its briefing (its regions flash again),
            // until the campaign is complete: the congratulations, the high scores and the next set's window.
            for (int won = 0; won < 3 && live(); ++won) {
                // (A restart here - oldmain's campaign RESTART_ID arm - draws the visible hero at another frame
                // behind the next start messages now and then: the animation tick the stand aligns after a restart;
                // left out, re/notes/e2e_menu.md "Open".)
                step("the chat", Key(0x0f));
                type("nwcredpill typed", "nwcredpill");
                step("sent: the victory", Key(0x1c));
                // The second scenario starts without a town: checkPlayerLoss's "last town" warning comes first.
                if (won == 1) step("the last town's warning closed", Key(0x1c));
                step("the victory message closed", Key(0x1c));
                step("the won scenario saved", Click(497, 555));
                // From the second save on, the file exists: the overwrite question first.
                if (won > 0) step("the overwrite accepted", Key(0x1c));
                step("the saved message closed", Key(0x1c));
                if (won == 2) break;  // the campaign is complete
                step("the briefing", Key(0x1c));
                step("the regions flash", Move(500, 480));
                step("the regions flash", Move(502, 482));
                step("over the next scenario's bonus", Move(505, 487));
                step("the next scenario's bonus", Click(505, 487));
                step("the next scenario's bonus again", Click(505, 487));
                step("over Begin", Move(549, 556));
                step("begin the next scenario", Click(549, 556));
                for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            }
            // The campaign complete: showCongrats(0) with addScoreToHighScore's name, the high scores, then the next
            // set's campaign window (doCampaignWindow(false, 0)) left: the main menu.
            step("the congratulations closed", Key(0x1c));
            step("the high score's name entered", Key(0x1c));
            step("the high scores closed", Key(0x1c));
            step("the next campaign window left", Key(0x01));
            step("the main menu", Move(400, 300));
            // The last won scenario's save loaded: its map is scored already (runGame skipped with
            // g_gameResultCampaignMapScored), the campaign complete: oldmain shows the next set's campaign window.
            step("load game", Key(0x26));
            step("load: campaign", Key(0x2e));
            step("load the won scenario's save", Click(497, 555));
            for (int k = 0; k < 3 && live(); ++k) step("after the scored load: a key", Key(0x1c));
            step("the campaign window left", Key(0x01));
            step("the main menu again", Move(400, 300));
        }
        if (c.script == Case::kCampaignEnds || c.script == Case::kCampaignRestart || c.script == Case::kCustomEnd) {
            // Our windows open now (the image's mirror them; the screens are compared after every step).
            const auto opened = [&](auto pred) {
                for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow)
                    if (pred(w)) return true;
                return false;
            };
            const auto inSave = [&] {
                return opened([](h3::ui::Window* w) { return dynamic_cast<h3::ui::menu::LobbyWindow*>(w) != nullptr; });
            };
            const auto inBrief = [&] {
                return opened([](h3::ui::Window* w) { return dynamic_cast<h3::ui::menu::CampaignBrief*>(w) != nullptr; });
            };
            const auto inCampaignWindow = [&] {
                return opened([](h3::ui::Window* w) { return dynamic_cast<h3::ui::menu::CampaignWindow*>(w) != nullptr; });
            };
            const auto inMainMenu = [&] {
                return opened([](h3::ui::Window* w) { return dynamic_cast<h3::ui::menu::MainMenu*>(w) != nullptr; });
            };
            // The campaigns a player finished before (the RoE window's rule: 1 and 5 open the third campaign), marked
            // in both games once the first campaign is complete, before its next campaign window is built.
            // The SoD set's rule: 13..16 open 17, 17 opens 18 (marked once the SoD campaign 15 is complete).
            const auto markCompleted = [&] {
                bool all = !s.app->campaignState.results.empty();
                for (const auto& r : s.app->campaignState.results) all = all && r.completed;
                const int cur = s.app->campaignState.currentCampaign;
                if (!all || c.script != Case::kCampaignEnds || (cur != 0 && cur != 15)) return;
                const std::vector<int> marks = cur == 0 ? std::vector<int>{1, 2, 4, 5} : std::vector<int>{13, 14, 16, 17};
                if (s.app->campaignState.completed[size_t(marks[0])]) return;
                uint8_t* const completed = s.ImageGame() + 0x1f458 + 0x24;  // SCampaign::m_completed
                for (int i : marks) {
                    completed[i] = 1;
                    s.app->campaignState.completed[size_t(i)] = 1;
                }
                s.app->SyncCampaignRecord();
                std::printf("  [e2e] campaigns %d, %d, %d, %d marked completed\n", marks[0], marks[1], marks[2], marks[3]);
            };
            // The briefing: its regions flash six times (125 ms each, the input ignored), the first bonus, Begin.
            const auto openBrief = [&]() -> h3::ui::menu::CampaignBrief* {
                for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow)
                    if (auto* b = dynamic_cast<h3::ui::menu::CampaignBrief*>(w)) return b;
                return nullptr;
            };
            const auto beginFromBrief = [&](const char* what) {
                step("the regions flash", Move(500, 480));
                step("the regions flash", Move(502, 482));
                step("over the first bonus", Move(505, 487));
                step("the first bonus", Click(505, 487));
                step("the first bonus again", Click(505, 487));
                step("over Begin", Move(549, 556));
                step(what, Click(549, 556));
                // A briefing whose selected scenario cannot begin (Begin stays disabled: a choice of the next
                // scenarios, as Unholy Alliance's after its fifth): the first available scenario's region, its first
                // bonus, Begin.
                if (h3::ui::menu::CampaignBrief* b = openBrief(); live() && b && b->campaign) {
                    const auto& regions = s.app->briefTables.maps[size_t(b->campaign->regionMap)].regions;
                    for (size_t i = 0; i < b->scenarios.size() && i < regions.size(); ++i) {
                        if (!b->scenarios[i].available) continue;
                        step("an available scenario's region", Click(regions[i].x + 10, regions[i].y + 10));
                        step("its first bonus", Click(505, 487));
                        step("over Begin", Move(549, 556));
                        step(what, Click(549, 556));
                        break;
                    }
                }
                for (int k = 0; k < 8 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            };
            // The scenario won at once (nwcredpill), its messages closed, the won scenario saved (the overwrite
            // question from the second save on), the saved message; true when the next scenario's briefing opened.
            const auto winScenario = [&](int scenario) {
                std::printf("  [e2e] campaign %d scenario %d\n", s.app->campaignState.currentCampaign, scenario);
                step("the chat", Key(0x0f));
                type("nwcredpill typed", "nwcredpill");
                step("sent: the victory", Key(0x1c));
                for (int k = 0; k < 6 && live() && !inSave(); ++k) step("a message closed", Key(0x1c));
                if (!inSave()) {
                    std::printf("  [e2e] no save window after the victory\n");
                    ++ch.bad;
                    return false;
                }
                step("the won scenario saved", Click(497, 555));
                // The overwrite question, the saved message; after the last scenario the congratulations, the high
                // score's name and the high scores, then the next campaign window or the main menu. The completed
                // campaigns are marked once the save window is gone (it restores the game's header on its close).
                for (int k = 0; k < 6 && live() && !inBrief() && !inCampaignWindow() && !inMainMenu(); ++k) {
                    if (!inSave()) markCompleted();
                    step("a message closed", Key(0x1c));
                }
                return live() && inBrief();
            };
            if (c.script == Case::kCampaignEnds) {
                // doNewGame's multiplayer arm with its lobby left: the hot seat's names, the lobby cancelled
                // (doMultiPlayerLobby 0: the game type window again).
                step("multiplayer", Key(0x32));
                step("hot seat", Click(578, 157));
                step("the second name's edit", Click(420, 217));
                std::vector<Input> name = Key(0x30);  // "BOB"
                for (int scan : {0x18, 0x30}) {
                    const std::vector<Input> k = Key(scan);
                    name.insert(name.end(), k.begin(), k.end());
                }
                step("the second name typed", name);
                step("the names accepted", Click(345, 450));
                step("the hot seat lobby cancelled", Key(0x01));
            }
            if (c.script == Case::kCustomEnd) {
                // DI-Q7-7: a custom campaign (selectCampaign's index 20, g_campaignOrdinalLast) won to its end. The
                // end-of-game arm's not-scored branch shows the congratulations and the high scores, then
                // `cmp [esi+4],0x14; jz 0x4eff2b`: the main menu, without testing the stale dialogReturn.
                step("campaign", Click(646, 298));
                step("the custom campaigns", Click(638, 413));
                step("the custom campaign begun", Click(497, 555));
                beginFromBrief("begin the custom campaign");
                for (int scenario = 0; scenario < 8 && live() && winScenario(scenario); ++scenario)
                    beginFromBrief("begin the next scenario");
                for (int k = 0; k < 4 && live() && !inMainMenu(); ++k) step("after the last scenario: a key", Key(0x1c));
                step("the main menu", Move(400, 300));
                if (!inMainMenu()) {
                    std::printf("  [e2e] not at the main menu after the custom campaign\n");
                    ++ch.bad;
                }
                // OORR-Q7-3: the campaign's last save loaded - scored and complete, campaign 20. runGame's scored arm
                // shows the bar the load left (g_progressCount 20 drawn), sets g_defeatedAllPlayers 2 and unloads it;
                // the end of the game skips doCampaignWindow for the last campaign index and tests the load window's
                // stale dialogReturn (not CANCEL): runGame again, now with no bar - loadbar.pcx and loadprog.def
                // loaded (GOG 0x4efcc1 / 0x4efccb / 0x4efcda), the count reset to 0, the empty bar drawn. The
                // original loops so for ever with no input poll; each side is ended at its third runGame entry and
                // the two rounds' bars are compared (ours stops after a hundred rounds: the only deviation).
                struct Round {
                    std::vector<std::string> log;
                };
                Round imageRounds, ourRounds;
                const int runGamesBefore = s.image.runGames, ourRunGamesBefore = s.ours.runGames;
                s.onRunGame = [&](Side& side, bool blit) {
                    const bool image = &side == &s.image;
                    Round& r = image ? imageRounds : ourRounds;
                    const int round = side.runGames - (image ? runGamesBefore : ourRunGamesBefore);
                    if (!blit) {
                        if (round >= 3) FinishSide(side, "the scored runGame loop: round 3 entered");
                        return;
                    }
                    int32_t count = 0, defeated = 0;
                    bool bar = false, dots = false;
                    const uint16_t* px = nullptr;
                    if (image) {
                        std::memcpy(&count, reinterpret_cast<const void*>(uintptr_t(0x699574)), 4);
                        std::memcpy(&defeated, reinterpret_cast<const void*>(uintptr_t(0x699510)), 4);
                        bar = *reinterpret_cast<const uint32_t*>(uintptr_t(0x69956c)) != 0;
                        dots = *reinterpret_cast<const uint32_t*>(uintptr_t(0x699570)) != 0;
                        px = s.image.screen.data();
                    } else {
                        count = s.app->loadingBar.count;
                        defeated = s.app->state.defeatedAllPlayers;
                        bar = s.app->loadingBar.loadBar != nullptr;
                        dots = s.app->loadingBar.dots != nullptr;
                        px = s.app->platform.Pixels();
                    }
                    uint32_t hash = 2166136261u;
                    for (int i = 0; i < 800 * 600; ++i) hash = (hash ^ px[i]) * 16777619u;
                    char b[200];
                    std::snprintf(b, sizeof b, "round %d: count %d bar %d dots %d defeated %d dialogReturn %d screen %08x",
                                  round, count, int(bar), int(dots), defeated,
                                  image ? s.ImageDialogReturn() : s.OursDialogReturn(), hash);
                    r.log.push_back(b);
                };
                step("load game", Key(0x26));
                step("load: campaign", Key(0x2e));
                step("load the last scenario's save", Click(497, 555));
                for (int k = 0; k < 3 && live(); ++k) step("after the scored load: a key", Key(0x1c));
                s.onRunGame = nullptr;
                const bool bothLooped = s.image.finished && s.ours.finished && s.image.end == s.ours.end &&
                                        s.image.end == "the scored runGame loop: round 3 entered";
                for (const std::string& l : imageRounds.log) std::printf("  [e2e] OORR-Q7-3 image %s\n", l.c_str());
                for (const std::string& l : ourRounds.log) std::printf("  [e2e] OORR-Q7-3 ours  %s\n", l.c_str());
                if (!bothLooped || imageRounds.log.size() != 2 || imageRounds.log != ourRounds.log) {
                    std::printf("  [e2e] OORR-Q7-3: the scored runGame rounds differ (image end \"%s\", ours \"%s\")\n",
                                s.image.end.c_str(), s.ours.end.c_str());
                    ++ch.bad;
                }
            }
            if (c.script != Case::kCustomEnd) {
            step("campaign", Click(646, 298));
            step("the RoE campaigns", Click(637, 181));
            step("the first campaign", Click(190, 130));
            beginFromBrief("begin the scenario");
            }
            if (c.script == Case::kCampaignRestart) {
                // oldmain's restart arm in a campaign (g_inCampaign: game::resetGame with the campaign's scenario).
                step("the system options", Key(0x18));
                step("restart", Click(455, 437));
                step("yes: to oldmain's restart arm", Key(0x1c));
                for (int k = 0; k < 8 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
                winScenario(0);
            }
            for (int scenario = 0; c.script == Case::kCampaignEnds && scenario < 8 && live() && winScenario(scenario); ++scenario)
                beginFromBrief("begin the next scenario");
            if (c.script == Case::kCampaignEnds) {
                const auto playCampaign = [&](const char* what, int x, int y, int scenarios) {
                    step(what, Click(x, y));
                    beginFromBrief("begin the campaign");
                    for (int scenario = 0; scenario < scenarios && live() && winScenario(scenario); ++scenario)
                        beginFromBrief("begin the next scenario");
                };
                playCampaign("the third campaign", 130, 470, 10);
                // Campaign 3 complete: its video (none plays in the stands), the congratulations, the high scores,
                // the main menu (winScenario's last messages).
                step("the main menu", Move(400, 300));
                if (!inMainMenu()) {
                    std::printf("  [e2e] not at the main menu after the third campaign\n");
                    ++ch.bad;
                }
                // The third campaign's last save loaded: scored and complete, so oldmain opens the RoE window
                // (doCampaignWindow(false, 0)): the secret campaign 6 (open after 3) chosen, its briefing cancelled
                // (the window again), chosen again and won to its end - oldmain's scored arm's briefing loop.
                // The load game type window first: the campaign list cancelled (doLoadGame's campaign arm with
                // pickLoadGame 0: the type window again), the multiplayer window cancelled (its arm's
                // doMultiPlayerWindow 0); then the campaign list again.
                step("load game", Key(0x26));
                step("load: campaign", Key(0x2e));
                step("load: the campaign list cancelled", Key(0x01));
                step("load: multiplayer", Key(0x32));
                step("load: the multiplayer window cancelled", Key(0x01));
                step("load: campaign", Key(0x2e));
                step("load the third campaign's save", Click(497, 555));
                for (int k = 0; k < 4 && live() && !inCampaignWindow(); ++k) step("after the scored load: a key", Key(0x1c));
                step("the secret campaign", Click(504, 470));
                step("its briefing's regions flash", Move(500, 480));
                step("its briefing cancelled", Key(0x01));
                playCampaign("the secret campaign again", 504, 470, 10);
                // Then the SoD set from the main menu: campaign 15 won to its end (oldmain's arm of a campaign of
                // set 2: the next window is the SoD one), 13, 14, 16 and 17 marked, campaign 18 begun (its scenarios'
                // carried heroes from the pools of campaigns the game marked but never played).
                for (int k = 0; k < 4 && live() && !inMainMenu(); ++k) step("to the main menu: Esc", Key(0x01));
                step("new game", Click(643, 65));
                step("campaign", Click(646, 298));
                step("the SoD set", Key(0x1f));
                playCampaign("the SoD campaign 15", 190, 130, 10);
                // Campaign 18's first five scenarios (its sixth is a choice of scenarios the script does not make).
                playCampaign("the SoD campaign 18", 130, 470, 5);
            }
        }
        if (c.script == Case::kCampaignMenu) {
            step("campaign", Click(646, 298));
            step("the SoD plate's help", RightDown(634, 67));
            step("the help closed", RightUp(634, 67));
            step("the RoE set", Key(0x13));
            step("the RoE campaigns cancelled", Key(0x01));
            step("the SoD set", Key(0x1f));
            step("the first SoD campaign", Click(190, 130));
            step("the briefing's regions flash", Move(500, 480));
            step("the briefing cancelled", Key(0x01));
            // UI round 20: the Escape above leaves the briefing open (as the custom one's in kCampaignAb): its Cancel
            // button closes it - back at the SoD window, which the Escape below leaves.
            step("the briefing's regions flash", Move(502, 482));
            step("the briefing's regions flash", Move(504, 484));
            step("the briefing's regions flash", Move(506, 486));
            step("the briefing cancelled by its button", Click(697, 556));
            step("the SoD campaigns cancelled", Key(0x01));
            // UI round 20: the RoE set by its plate, its first campaign chosen and
            // the briefing cancelled by its button: doCampaignWindow's RoE loop back to the RoE window (GOG 0x4f0342),
            // then that window cancelled (back at the set chooser).
            step("the RoE campaigns", Click(637, 181));
            step("the first RoE campaign", Click(190, 130));
            step("the RoE briefing's regions flash", Move(500, 480));
            step("the RoE briefing's regions flash", Move(502, 482));
            step("the RoE briefing's regions flash", Move(504, 484));
            step("the RoE briefing's regions flash", Move(506, 486));
            step("the RoE briefing cancelled", Click(697, 556));
            step("the RoE campaigns cancelled again", Key(0x01));
            // A custom campaign accepted (the list's selected row: doCampaignWindow's briefing TCampaignBrief(1, 0)),
            // its briefing cancelled - back at the set chooser -, then the custom campaigns again, cancelled.
            step("the custom campaigns", Key(0x2e));
            step("a custom campaign accepted", Key(0x1c));
            step("its briefing's regions flash", Move(500, 480));
            step("its briefing cancelled", Key(0x01));
            step("the custom campaigns again", Key(0x2e));
            step("the custom campaigns cancelled", Key(0x01));
            step("the set chooser left", Key(0x01));
            // DI-Q7-8: doCampaignWindow's 0 clears g_inCampaign (GOG 0x4eed09), so Single Scenario opens the normal
            // scenario list, not the campaign one.
            step("single scenario after the campaigns", Click(649, 65));
            step("the scenario list cancelled", Key(0x01));
            step("the game type window left", Key(0x01));
        }
        if (c.script == Case::kCampaignAb) {
            step("campaign", Click(646, 298));
            step("the AB set", Click(638, 301));
            // The pack's ab.h3c does not load (SCampaign::selectCampaign's failure: the damaged file's message).
            step("the first AB campaign", Click(190, 130));
            step("the damaged file's message closed", Key(0x1c));
            step("the AB campaigns cancelled", Key(0x01));
            // The custom campaigns (the plate's click), the list's first row begun (its Begin button: acceptSelection,
            // TCampaignBrief(1, 0)) and the briefing cancelled; again, and the scenario begun from the briefing (its
            // first bonus, then Begin).
            step("the custom campaigns", Click(638, 413));
            step("the custom campaign begun", Click(497, 555));
            step("its briefing's regions flash", Move(500, 480));
            step("its briefing cancelled", Key(0x01));
            // UI round 13: the Escape above leaves the briefing open (its screens showed it): its Cancel button
            // (624, 536) closes it - doCampaignWindow's custom arm with the briefing cancelled (GOG 0x4f03db); then
            // the custom campaigns' window left by Escape (its m_dialogReturn 0: 0x4f03f1).
            step("its briefing cancelled by its button", Click(697, 556));
            step("the custom campaigns (to leave)", Click(638, 413));
            step("the custom campaigns left", Key(0x01));
            step("the custom campaigns again", Click(638, 413));
            step("the custom campaign begun again", Click(497, 555));
            step("the regions flash", Move(500, 480));
            step("the regions flash", Move(502, 482));
            step("over the first bonus", Move(496, 470));
            step("the first bonus", Click(496, 470));
            step("the first bonus again", Click(496, 470));
            step("over Begin", Move(549, 556));
            step("begin the custom campaign's scenario", Click(549, 556));
            for (int k = 0; k < 8 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            step("the map", Move(400, 300));
            for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
        }
        if (c.script == Case::kHotSeat) {
            step("multiplayer", Key(0x32));
            step("hot seat", Click(578, 157));          // TMultiPlayerWindow is centred: its hot seat button
            step("the second name's edit", Click(420, 217));
            std::vector<Input> name = Key(0x30);           // "BOB"
            for (int scan : {0x18, 0x30}) {
                const std::vector<Input> k = Key(scan);
                name.insert(name.end(), k.begin(), k.end());
            }
            step("the second name typed", name);
            step("the names accepted", Click(345, 450));
        }
        if (c.script == Case::kTutorial) {
            step("tutorial", Key(0x14));
            for (int k = 0; k < 6 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
        }
        if (c.script == Case::kMenuPaths) {
            step("multiplayer", Key(0x32));
            step("the multiplayer window cancelled", Key(0x01));
            step("tutorial", Key(0x14));
            for (int k = 0; k < 2 && live() && dialogOpen(); ++k) step("the missing tutorial's message closed", Key(0x1c));
            step("the game type window left", Key(0x01));
            step("load game", Key(0x26));
            step("load: single", Key(0x1f));
            step("load: the list cancelled", Key(0x01));
            step("load: the no-saves message closed", Key(0x1c));  // the stand's games folder is empty
            step("load: campaign", Key(0x2e));
            step("load: the campaign list cancelled", Key(0x01));
            step("load: the no-saves message closed", Key(0x1c));  // the stand's games folder is empty
            step("load: tutorial", Key(0x14));
            step("load: the tutorial list cancelled", Key(0x01));
            step("load: the no-saves message closed", Key(0x1c));  // the stand's games folder is empty
            step("load: multiplayer", Key(0x32));
            step("load: the multiplayer window cancelled", Key(0x01));
            step("the load game type window left", Key(0x01));
            step("the high scores", Key(0x23));
            step("the high scores closed", Key(0x01));
            step("the credits", Key(0x2e));
            step("the credits stopped", Key(0x01));
        }
        if (c.script != Case::kCampaign && c.script != Case::kCampaignMenu && c.script != Case::kMenuPaths &&
            c.script != Case::kHotSeat && c.script != Case::kCampaignAb && c.script != Case::kCampaignEnds &&
            c.script != Case::kTutorial && c.script != Case::kCampaignRestart && c.script != Case::kCustomEnd)
            step("single scenario", Click(649, 65));
        if (!c.map) step("the random map's options", Click(514, 115));  // Begin from this panel generates the map
        if (c.advanced && Env("H3_E2E_NO_ADVANCED").empty()) {
            step("advanced options", Click(514, 519));
            step("difficulty 3 (expert)", Click(617, 479));
            step("the first seat's town: next", Click(231, 156));
            step("the first seat's bonus: next", Click(383, 156));
        }
        if (c.begin) step("begin", Click(497, 555));
        // The first day's messages (events, a scenario's text).
        for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
        if (c.reveal) {
            step("the chat line for the cheat", Key(0x0f));  // Tab
            type("nwcwhatisthematrix typed", "nwcwhatisthematrix");
            step("the map revealed", Key(0x1c));           // Enter: the cheat
        }
        if (!Env("H3_E2E_FIND_GUARDS").empty() && s.app->gameReady) {
            const auto& g = s.app->state.game;
            const auto& body = g.map.map.body;
            for (size_t i = 0; i < g.heroes.size(); ++i) {
                const auto& h = g.heroes[i];
                if (h.owner != 0) continue;
                std::printf("  hero %zu at %d,%d,%d book %d\n", i, h.x, h.y, h.z, h.bodyArtifacts[17].id == 0 ? 1 : 0);
                for (int dy = -7; dy <= 7; ++dy)
                    for (int dx = -9; dx <= 9; ++dx) {
                        const int x = h.x + dx, y = h.y + dy;
                        if (x < 0 || y < 0 || x >= body.size || y >= body.size) continue;
                        const auto& cell = body.cells[(size_t(h.z) * body.size + y) * body.size + x];
                        if (cell.objectType == 54)
                            std::printf("    monster %d at %+d,%+d\n", cell.objectSubtype, dx, dy);
                    }
            }
        }
        if (c.script == Case::kJourney) {
            step("hover", Move(344, 344));                  // the pointer over the sulfur: the rollover line
            // The chat line (re/notes/chatline.md): Tab opens the edit over the rollover bar (y 556); while it has the
            // focus processKeyPress ignores the keys (H typed is not the next hero) and setRolloverText leaves the bar
            // alone, so the hovers over the map keep the edit drawn (advManager GOG 0x408c40 / 0x40b150 test
            // m_advWindow->m_chatEdit->m_hasFocus first).
            step("the chat line", Key(0x0f));              // Tab
            step("chat: h typed", Key(0x23));
            step("chat: hover over the chest", Move(344, 280));
            step("chat: i typed", Key(0x17));
            step("chat: hover over the hero", Move(312, 312));
            step("chat: hover over the sulfur", Move(344, 344));
            step("the chat line closed", Key(0x01));       // Escape
            step("hover over the chest", Move(344, 280));
            step("route to the sulfur", Click(344, 344));
            step("walk to the sulfur", Click(344, 344));    // the bottom view's resource message
            step("route to the chest", Click(344, 280));
            step("the chest's choice", Click(344, 280));    // gold or experience (normalDialog type 7)
            step("the gold chosen", Click(335, 345));
            step("the chest taken", Click(400, 445));
            // MC-Q8-2: the town screen entered with the pointer over the map (the chest's cell, where the hero now
            // stands) and closed: executive::callManager's return (the default bottom view, the menu, forceNewHover at
            // the pointer: the rollover line and the pointer's frame on the screens) and advManager's fields.
            step("hover over the hero at the chest", Move(344, 280));
            step("next town", Key(0x14));                   // T: the town the context
            step("the town screen", Key(0x1c));             // Enter: town::view
            step("the town screen closed", Key(0x01));      // Escape
            if (live() && s.app->advReturnFields) {
                const uint8_t* adv = reinterpret_cast<const uint8_t*>(
                    uintptr_t(*reinterpret_cast<const uint32_t*>(uintptr_t(0x699268))));  // advManager (GOG)
                if (adv) {
                    static const uint32_t kOffsets[5] = {0x394, 0x398, 0xec, 0xf0, 0x40};
                    static const char* const kNames[5] = {"bottom view", "its override", "hover x", "hover y",
                                                          "command"};
                    const std::array<int32_t, 5> ours = s.app->advReturnFields();
                    std::string d;
                    for (int k = 0; k < 5; ++k) {
                        int32_t image = 0;
                        std::memcpy(&image, adv + kOffsets[k], 4);
                        if (image != ours[size_t(k)])
                            d += std::string(d.empty() ? "" : ", ") + kNames[k] + " image " + std::to_string(image) +
                                 " ours " + std::to_string(ours[size_t(k)]);
                    }
                    std::printf("  MC-Q8-2: the town screen's return: %s\n", d.empty() ? "alike" : d.c_str());
                    if (!d.empty()) ++ch.bad;
                }
            }
            step("next hero", Key(0x23));                   // H
            step("the hero screen", Key(0x1c));
            step("the hero screen closed", Key(0x01));
            // heroes-invisible: the view scrolled with the hero the context (mobile, drawn as the cursor at the view's
            // centre): processKeyPress's Ctrl+keypad arm, screenScroll's demobilizeCurrHero(0, 0) puts the hero back
            // on its cell before the origin moves. Ours once left the hook empty: the hero stayed mobile and was drawn
            // at the centre of the scrolled view, away from its cell. H first: the hero screen demobilized the hero,
            // setHeroContext mobilizes it again.
            step("the hero the context again", Key(0x23));  // H
            step("the view scrolled east", Key(0x4d, 4));   // Ctrl+Right
            step("the view scrolled south", Key(0x50, 4));  // Ctrl+Down
            step("hover after the scroll", Move(344, 344));
        }
        if (c.script == Case::kSaveLoad) {
            step("route to the sulfur", Click(344, 344));
            step("walk to the sulfur", Click(344, 344));
            step("the save window", Key(0x1f));             // S: saveGame(0)
            // UI round 16: the Save button's help (the save mode's CAdvPopup handler takes the right click:
            // TSingleSelectionWindow::windowHandler's early return, GOG 0x587da0).
            step("the save button's help", RightDown(497, 555));
            step("its help closed", RightUp(497, 555));
            step("saved", Click(497, 555));                 // Save: saveValid of the default name
            step("the saved message closed", Key(0x1c));
            // Round 7: broken saves next to the good one, in both sides' games folders: the load window reads every
            // file's header by name (SavedGameHeader::load(0): its failing arms with the file it opened itself) and
            // must list only the good save on both sides. A version past 42, one between the RoE and AB ranges, a
            // file shorter than the magic, a header that ends after the version block.
            for (const char* sub : {"\\games", "\\ours\\games"}) {
                auto put = [&](const char* name, const std::string& bytes) {
                    if (FILE* f = std::fopen((root + sub + "\\" + name).c_str(), "wb")) {
                        std::fwrite(bytes.data(), 1, bytes.size(), f);
                        std::fclose(f);
                    }
                };
                const std::string magic("H3SVG\0\0\0", 8);
                auto dword = [](uint32_t v) { return std::string(reinterpret_cast<const char*>(&v), 4); };
                put("bad_new.GM1", magic + dword(43) + std::string(64, '\0'));
                put("bad_old.GM1", magic + dword(20) + std::string(64, '\0'));
                put("bad_cut.GM1", "H3S");
                put("bad_hdr.GM1", magic + dword(42) + dword(2) + std::string(32, '\0'));
            }
            if (c.computerSave) ComputerCurrentSave(root);
            if (c.oorPlayer != INT_MIN) {
                // H3_E2E_DUMP_GAME=<file>: the image's game object before the load (the overlaid records' analysis).
                if (!Env("H3_E2E_DUMP_GAME").empty() && s.ImageGame()) {
                    if (std::FILE* f = std::fopen(Env("H3_E2E_DUMP_GAME").c_str(), "wb")) {
                        std::fwrite(s.ImageGame(), 1, 0x4e000, f);
                        std::fclose(f);
                    }
                }
                const std::string v = Env("H3_E2E_OOR_PLAYER");
                OorPlayerSave(root, v.empty() ? c.oorPlayer : std::atoi(v.c_str()));
            }
            step("load game?", Key(0x26));                  // L: "load a game?"
            step("yes: to oldmain's load arm", Key(0x1c));
            if (c.computerSave) {  // the load game type window's multiplayer, the hot seat with a second name
                step("load: multiplayer", Key(0x32));
                step("hot seat", Click(578, 157));
                step("the second name's edit", Click(420, 217));
                std::vector<Input> name = Key(0x30);  // "BOB"
                for (int scan : {0x18, 0x30}) {
                    const std::vector<Input> k = Key(scan);
                    name.insert(name.end(), k.begin(), k.end());
                }
                step("the second name typed", name);
                step("the names accepted", Click(345, 450));
            } else {
                step("single scenario (load)", Click(649, 65));
            }
            if (c.oorPlayer != INT_MIN) {
                // oor-close-player: the original faults in advManager::open (a sprite frame read past an 8-frame
                // sprite's heap array, or earlier over the overlaid record); ours refuses the load with a message
                // and starts no game. The screens are not compared after the image's fault.
                s.Step(Click(497, 555));
                const bool imageFault = s.image.finished && s.image.end.rfind("fault", 0) == 0;
                const bool oursRefused = !s.ours.finished && !s.app->gameReady && dialogOpen();
                std::printf("  [e2e] the load: image %s, ours %s\n", s.image.finished ? s.image.end.c_str() : "running",
                            oursRefused ? "refused" : "did not refuse");
                if (!imageFault || !oursRefused) ++ch.bad;
                // H3_E2E_OOR_CONTINUE (the sweep, re/notes/oor-close-player.md): an image still running is driven on
                // alone - its messages closed, the turn ended and its question answered - and its end is reported
                // (with H3_COVERAGE the hits tell whether nextPlayer was reached).
                if (!Env("H3_E2E_OOR_CONTINUE").empty()) {
                    const std::vector<std::vector<Input>> script = {Key(0x1c), Key(0x1c), Key(0x1c), Click(711, 372),
                                                                    Key(0x1c), Key(0x1c), Key(0x1c), Key(0x1c)};
                    for (size_t k = 0; k < script.size() && !s.image.finished; ++k) s.Step(script[k]);
                    std::printf("  [e2e] continued: image %s\n", s.image.finished ? s.image.end.c_str() : "running");
                }
            } else {
                step("load the save", Click(497, 555));
            }
            // computerSave: closing the computer's "player's turn" box runs the computers' turns up to the human's
            // (ADV-F43: doAI's uninitialized danger blocks come from the image, see DangerNew; open's setHeroContext
            // redraws for the other level). The cases with an overlaid current player (oorPlayer) end on the box
            // unless H3_E2E_CS_PLAY=1.
            const bool closeBox = !c.computerSave || c.oorPlayer == INT_MIN || !Env("H3_E2E_CS_PLAY").empty();
            for (int k = 0; k < 4 && closeBox && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
        }
        if (c.script == Case::kRestart) {
            step("route to the sulfur", Click(344, 344));
            step("walk to the sulfur", Click(344, 344));
            // DI-Q8-10: each player's name a short name over a longer one ("Bob\0xander\0..." and the like) on both
            // sides: the restart's strcpy keeps the bytes resetGame wrote after the NUL (compared below, all 21).
            auto nameAt = [&](int p) { return s.ImageGame() + 0x20ad0 + size_t(p) * 0x168 + 0xcc; };
            // The image's names before (put back after the comparison: later tests in the process read them).
            std::array<std::array<uint8_t, 21>, 8> before{};
            const bool crafted = s.app->gameReady;
            if (crafted)
                for (int p = 0; p < 8; ++p) {
                    std::memcpy(before[size_t(p)].data(), nameAt(p), 21);
                    char n[21] = {};
                    std::snprintf(n, sizeof n, "B%d", p);
                    std::memcpy(n + 3, "xandersonxander", 15);
                    std::memcpy(nameAt(p), n, 21);
                    std::memcpy(s.app->state.game.players[size_t(p)].name.data(), n, 21);
                }
            step("the system options", Key(0x18));          // O
            step("restart", Click(455, 437));
            step("yes: to oldmain's restart arm", Key(0x1c));
            for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            if (s.app->gameReady && !s.image.finished)
                for (int p = 0; p < 8; ++p)
                    if (std::memcmp(nameAt(p), s.app->state.game.players[size_t(p)].name.data(), 21) != 0) {
                        std::printf("  [e2e] restart: player %d's 21 name bytes differ\n", p);
                        ++ch.bad;
                    }
            if (crafted && !s.image.finished)
                for (int p = 0; p < 8; ++p) {
                    std::memcpy(nameAt(p), before[size_t(p)].data(), 21);
                    if (s.app->gameReady) std::memcpy(s.app->state.game.players[size_t(p)].name.data(), before[size_t(p)].data(), 21);
                }
            // A hover only: a route left pending over the end of the turn shows the move button enabled on the next
            // day in the original, dimmed in ours (the human turn's start; re/notes/e2e_menu.md, "Open").
            step("hover over the sulfur", Move(344, 344));
        }
        if (c.script == Case::kBattle) {
            // Knee Deep in the Dead: Christian (with a spell book) between four zombies two cells away; the one to
            // the east is attacked from the adventure map, the battle is played on the combat screen.
            int attackX = 376, attackY = 280;  // the screen point attacked: the zombie two cells east
            if ((c.tactics == 3 || c.battleKind == 5 || c.endGame == 3) && s.app->gameReady) {
                h3::play::GameState& st = s.app->state;
                auto& body = st.game.map.map.body;
                int own = -1, enemy = -1;
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    const h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner == 0 && own < 0) own = int(i);  // the current hero: lifted off its cell (invisible)
                    if (!h.isVisible) continue;
                    if (h.owner > 0 && h.owner < 8 && enemy < 0 && h.objectTypeUnder != 98) enemy = int(i);
                }
                auto cellAt = [&](int x, int y, int z) -> h3::map::MapCell& {
                    return body.cells[size_t((int64_t(z) * body.size + y) * body.size + x)];
                };
                if (own >= 0 && enemy >= 0) {
                    h3::game::HeroState& o = st.game.heroes[size_t(own)];
                    h3::game::HeroState& e = st.game.heroes[size_t(enemy)];
                    const int tx = o.x + 1, ty = o.y, tz = o.z;  // between Christian and the zombie
                    const h3::map::MapCell& to = cellAt(tx, ty, tz);
                    if (tx < body.size && to.objectType == 0 && to.terrain != 8 && to.terrain != 9) {
                        uint8_t* const ih = s.ImageGame() + 0x21620 + size_t(enemy) * 0x492;
                        ref::CallThis<void>(ref::Addr{0x4d7950, 0}, static_cast<void*>(ih));  // restoreCell
                        const int16_t pos[3] = {int16_t(tx), int16_t(ty), int16_t(tz)};
                        std::memcpy(ih, pos, 6);
                        ref::CallThis<void>(ref::Addr{0x4d7840, 0}, static_cast<void*>(ih), 0x22, enemy);  // obscureCell
                        // Ours: type_obscuring_object::restoreCell / obscureCell (h3/adv/pathfinder.cpp's Search).
                        h3::map::MapCell& from = cellAt(e.x, e.y, e.z);
                        from.objectType = e.objectTypeUnder;
                        from.flags = uint16_t((from.flags & 0xefff) | (e.objectBelowFlag & 1) << 12);
                        from.setup = e.objectBelowSetup;
                        e.x = int16_t(tx);
                        e.y = int16_t(ty);
                        e.z = int16_t(tz);
                        e.mixedPosition = uint32_t(tx & 0x3ff) | uint32_t(ty & 0x3ff) << 16 | uint32_t(tz & 0xf) << 26;
                        h3::map::MapCell& at = cellAt(tx, ty, tz);
                        e.objectTypeUnder = at.objectType;
                        e.objectBelowFlag = uint8_t((at.flags >> 12) & 1);
                        e.objectBelowSetup = at.setup;
                        at.flags |= 0x1000;
                        at.objectType = 0x22;
                        at.setup = uint32_t(e.id);
                        if (c.battleKind == 5) {
                            // R-1: nine artifacts in the computer's hero's backpack (hero +0x1d4, 8 bytes each; the
                            // count at +0x3d4): looted, they fill two pages of showLootedArtifacts.
                            for (int k = 0; k < 9; ++k) {
                                const int32_t art = 7 + k, none = -1;
                                e.backpack[e.backpackCount] = {art, none};
                                std::memcpy(ih + 0x1d4 + 8 * size_t(e.backpackCount), &art, 4);
                                std::memcpy(ih + 0x1d4 + 8 * size_t(e.backpackCount) + 4, &none, 4);
                                ++e.backpackCount;
                            }
                            ih[0x3d4] = e.backpackCount;
                        } else if (c.endGame == 3) {
                            // R-6: the victory "defeat the hero" (header +0x30 type 5, +0x64 the hero's id).
                            uint8_t* const header = s.ImageGame() + 0x1f86c;
                            const int32_t id = e.id;
                            st.game.map.header.raw[0x30] = header[0x30] = 5;
                            std::memcpy(st.game.map.header.raw.data() + 0x64, &id, 4);
                            std::memcpy(header + 0x64, &id, 4);
                        } else if (e.secSkill[19] == 0) {
                            e.secSkill[19] = 1;
                            e.secSkillPosition[19] = int8_t(++e.secSkillCount);
                            ih[0xc9 + 19] = 1;
                            ih[0xe5 + 19] = uint8_t(e.secSkillCount);
                            std::memcpy(ih + 0x101, &e.secSkillCount, 4);
                        }
                        attackX = 344;
                        std::printf("  [e2e] hero %d (player %d) moved next to hero %d, %s\n", enemy, e.owner, own,
                                    c.battleKind == 5 ? "nine backpack artifacts"
                                    : c.endGame == 3  ? "the victory: defeat him"
                                                      : "Tactics 1");
                    }
                }
            }
            if ((c.tactics == 1 || c.tactics == 2) && s.app->gameReady) {
                h3::play::GameState& st = s.app->state;
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    uint8_t* const img = s.ImageGame() + 0x21620 + i * 0x492;
                    if (h.secSkill[19] == 0) {
                        h.secSkill[19] = 1;
                        h.secSkillPosition[19] = int8_t(++h.secSkillCount);
                        img[0xc9 + 19] = 1;
                        img[0xe5 + 19] = uint8_t(h.secSkillCount);
                        std::memcpy(img + 0x101, &h.secSkillCount, 4);
                    }
                    if (c.tactics == 2) {
                        h.unk48 = uint8_t(h.unk48 & ~2);
                        img[0x48] = uint8_t(img[0x48] & ~2);
                    }
                    std::printf("  [e2e] hero %zu: Tactics 1, toggle %d\n", i, (h.unk48 >> 1) & 1);
                }
            }
            if (c.goSolo && s.app->gameReady) {
                step("the chat", Key(0x0f));
                type("gosolo typed", "gosolo");
                step("sent: gosolo", Key(0x1c));
                // The computer's turn for the human's seat and the computers' turns (moves of the pointer only), the
                // new day's solo question and messages answered.
                int answered = 0;
                for (int k = 0; k < 40 && live() && answered < 4; ++k) {
                    const bool d = dialogOpen();
                    answered += d;
                    step(d ? "a dialog answered" : "the solo turn goes on", d ? Key(0x1c) : Move(400 + k % 2, 300));
                }
                step("the map after the solo turn", Move(400, 300));
            }
            if (c.fireWall && s.app->gameReady) {
                h3::play::GameState& st = s.app->state;
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    uint8_t* const img = s.ImageGame() + 0x21620 + i * 0x492;
                    for (int k = 0; k < 7; ++k) {
                        h.armyTypes[k] = k == 0 ? 0 : -1;  // one pikeman
                        h.armyCounts[k] = k == 0 ? 1 : 0;
                    }
                    std::memcpy(img + 0x91, h.armyTypes, sizeof h.armyTypes);
                    std::memcpy(img + 0xad, h.armyCounts, sizeof h.armyCounts);
                    h.learnedSpells[13] = h.availableSpells[13] = 1;  // Fire Wall
                    img[0x3ea + 13] = img[0x430 + 13] = 1;
                    h.spellPoints = 30;
                    std::memcpy(img + 0x18, &h.spellPoints, 2);
                    std::printf("  [e2e] hero %zu: one pikeman, Fire Wall, 30 spell points\n", i);
                }
            }
            if (c.battleKind == 6 && s.app->gameReady) {  // H-1: Land Mine and Chain Lightning, 60 spell points
                h3::play::GameState& st = s.app->state;
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    uint8_t* const img = s.ImageGame() + 0x21620 + i * 0x492;
                    for (int sp : {11, 19}) {  // Land Mine, Chain Lightning
                        h.learnedSpells[sp] = h.availableSpells[sp] = 1;
                        img[0x3ea + sp] = img[0x430 + sp] = 1;
                    }
                    h.spellPoints = 60;
                    std::memcpy(img + 0x18, &h.spellPoints, 2);
                    constexpr int kFireMagic = 14;  // expert: eight mines
                    if (h.secSkill[kFireMagic] == 0) {
                        h.secSkillPosition[kFireMagic] = int8_t(++h.secSkillCount);
                        img[0xe5 + kFireMagic] = uint8_t(h.secSkillCount);
                        std::memcpy(img + 0x101, &h.secSkillCount, 4);
                    }
                    h.secSkill[kFireMagic] = 3;
                    img[0xc9 + kFireMagic] = 3;
                    std::printf("  [e2e] hero %zu: Land Mine, Chain Lightning, 60 spell points, expert Fire Magic\n", i);
                }
            }
            if (c.endGame == 1 && s.app->gameReady) {
                // R-6: the loss "lose the hero" (header +0x7c type 1, +0x98 the hero's id) set to Christian.
                h3::play::GameState& st = s.app->state;
                uint8_t* const header = s.ImageGame() + 0x1f86c;
                for (const h3::game::HeroState& h : st.game.heroes) {
                    if (h.owner != 0) continue;
                    const int32_t id = h.id;
                    st.game.map.header.raw[0x7c] = header[0x7c] = 1;
                    std::memcpy(st.game.map.header.raw.data() + 0x98, &id, 4);
                    std::memcpy(header + 0x98, &id, 4);
                    std::printf("  [e2e] hero %d: the loss: lose this hero\n", id);
                    break;
                }
            }
            if (c.battleKind == 7 && s.app->gameReady) {
                // R-4: the victory condition "acquire the artifact" (map header +0x30 type 0, +0x34 artifact 0: the
                // spell book; game +0x1f86c the image's header) and Christian's book (body slot 17, hero +0x12d) taken.
                h3::play::GameState& st = s.app->state;
                uint8_t* const header = s.ImageGame() + 0x1f86c;
                const int32_t book = 0;
                st.game.map.header.raw[0x30] = header[0x30] = 0;
                std::memcpy(st.game.map.header.raw.data() + 0x34, &book, 4);
                std::memcpy(header + 0x34, &book, 4);
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    uint8_t* const img = s.ImageGame() + 0x21620 + i * 0x492;
                    const int32_t none = -1;
                    h.bodyArtifacts[17].id = h.bodyArtifacts[17].extra = none;
                    std::memcpy(img + 0x12d + 8 * 17, &none, 4);
                    std::memcpy(img + 0x12d + 8 * 17 + 4, &none, 4);
                    std::printf("  [e2e] hero %zu: the spell book taken; the victory: acquire the spell book\n", i);
                }
            }
            // Case::battleKind 4: the quick combat option in both games (put back after the case).
            int32_t* const imageQuick = At<int32_t>(ref::Addr{0x6987cc, 0x6977ec});  // g_config.m_quickCombat
            const int32_t savedImageQuick = *imageQuick;
            int32_t& oursQuick = s.app->data.early.startup.prefs.config.quickCombat;
            const int32_t savedOursQuick = oursQuick;
            if (c.battleKind == 4) {
                *imageQuick = 1;
                oursQuick = 1;
                std::printf("  [e2e] quick combat on in both games\n");
            }
            if ((c.battleKind == 1 || c.battleKind == 2) && s.app->gameReady) {
                h3::play::GameState& st = s.app->state;
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    uint8_t* const img = s.ImageGame() + 0x21620 + i * 0x492;
                    if (c.battleKind == 1) {
                        int k = 0;
                        while (k < 6 && h.armyTypes[k] != -1) ++k;
                        h.armyTypes[k] = 118;  // pixies (one-hex fliers, as in the reported battle)
                        h.armyCounts[k] = 5;
                        std::memcpy(img + 0x91, h.armyTypes, sizeof h.armyTypes);
                        std::memcpy(img + 0xad, h.armyCounts, sizeof h.armyCounts);
                        std::printf("  [e2e] hero %zu: five pixies in slot %d\n", i, k);
                    } else {
                        constexpr int kNecromancy = 12;
                        if (h.secSkill[kNecromancy] == 0) {
                            h.secSkillPosition[kNecromancy] = int8_t(++h.secSkillCount);
                            img[0xe5 + kNecromancy] = uint8_t(h.secSkillCount);
                            std::memcpy(img + 0x101, &h.secSkillCount, 4);
                        }
                        h.secSkill[kNecromancy] = 3;
                        img[0xc9 + kNecromancy] = 3;
                        std::printf("  [e2e] hero %zu: expert Necromancy\n", i);
                    }
                }
            }
            if (c.battleKind == 8 && s.app->gameReady) {
                // AI-8: the zombie's cell (two cells east of Christian) holds aiType creatures now (the cell's subtype
                // and data: a seeded count, disposition 15 and never fleeing, no message - the monsters always fight),
                // in both games; Christian learns Magic Arrow with 40 spell points.
                h3::play::GameState& st = s.app->state;
                auto& body = st.game.map.map.body;
                uint8_t* const ig = s.ImageGame();
                const uint8_t* const fm = ig + h3mtest::o::kFullMap;
                uint32_t cellsAt = 0;
                std::memcpy(&cellsAt, fm + 0xd0, 4);
                std::mt19937 rc(uint32_t(c.aiType) * 0x9e3779b9u + uint32_t(c.scriptSeed) * 7919u + 1u);
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    const int zx = h.x + 2, zy = h.y, zz = h.z;
                    const size_t q = size_t((int64_t(zz) * body.size + zy) * body.size + zx);
                    if (zx >= body.size || q >= body.cells.size() || body.cells[q].objectType != 0x36) {
                        std::printf("  [e2e] FAIL: no monster two cells east of hero %zu\n", i);
                        break;
                    }
                    h3::map::MapCell& cell = body.cells[q];
                    uint8_t* const ic = reinterpret_cast<uint8_t*>(uintptr_t(cellsAt)) + q * 0x26;
                    const uint32_t count = 1 + rc() % 12;
                    cell.setup = count | 15u << 12 | 0x20000u;  // count, disposition 15, never flees
                    cell.objectSubtype = int16_t(c.aiType);
                    std::memcpy(ic, &cell.setup, 4);
                    std::memcpy(ic + 0x22, &cell.objectSubtype, 2);
                    uint8_t* const img = ig + 0x21620 + i * 0x492;
                    constexpr int kMagicArrow = 15;
                    h.learnedSpells[kMagicArrow] = h.availableSpells[kMagicArrow] = 1;
                    img[0x3ea + kMagicArrow] = img[0x430 + kMagicArrow] = 1;
                    h.spellPoints = 40;
                    std::memcpy(img + 0x18, &h.spellPoints, 2);
                    std::printf("  [e2e] AI-8: %u creatures of type %d at (%d, %d, %d); hero %zu: Magic Arrow, 40 spell "
                                "points; script seed %d\n", count, c.aiType, zx, zy, zz, i, c.scriptSeed);
                    break;
                }
            }
            if (c.oor && s.app->gameReady) {
                h3::play::GameState& st = s.app->state;
                auto& body = st.game.map.map.body;
                auto& objects = st.game.map.map.objects;
                uint8_t* const ig = s.ImageGame();
                const uint8_t* const fm = ig + h3mtest::o::kFullMap;
                auto u32 = [](const uint8_t* p) {
                    uint32_t v;
                    std::memcpy(&v, p, 4);
                    return v;
                };
                for (size_t i = 0; i < st.game.heroes.size(); ++i) {
                    h3::game::HeroState& h = st.game.heroes[i];
                    if (h.owner != 0) continue;
                    // The zombie two cells east: the monster object's template typed cursed ground.
                    const int zx = h.x + 2, zy = h.y, zz = h.z;
                    const size_t q = size_t((int64_t(zz) * body.size + zy) * body.size + zx);
                    if (zx >= body.size || q >= body.cells.size()) break;
                    h3::map::MapCell& cell = body.cells[q];
                    const uint8_t* const ic = reinterpret_cast<const uint8_t*>(uintptr_t(u32(fm + 0xd0))) + q * 0x26;
                    const uint8_t* const draws = reinterpret_cast<const uint8_t*>(uintptr_t(u32(ic + 0x12)));
                    const uint8_t* const iobjects = reinterpret_cast<const uint8_t*>(uintptr_t(u32(fm + 0x14)));
                    uint8_t* const itemplates = reinterpret_cast<uint8_t*>(uintptr_t(u32(fm + 4)));
                    for (size_t d = 0; d < cell.draws.size(); ++d) {
                        const uint16_t object = cell.draws[d].object;
                        uint16_t iobject, itemplate;
                        std::memcpy(&iobject, draws + 4 * d, 2);
                        if (object >= objects.objects.size() || iobject != object) continue;
                        const uint16_t t = objects.objects[object].templateIndex;
                        std::memcpy(&itemplate, iobjects + 12 * size_t(object) + 8, 2);
                        if (t >= objects.templates.size() || itemplate != t || objects.templates[t].type != 0x36) continue;
                        objects.templates[t].type = 0x15;
                        const int32_t cursed = 0x15;
                        std::memcpy(itemplates + 0x44 * size_t(t) + 0x38, &cursed, 4);
                        std::printf("  [e2e] cell (%d, %d, %d): the monster's template %u typed cursed ground\n", zx, zy,
                                    zz, unsigned(t));
                    }
                    // A computer's hero moved onto the zombie's cell (restoreCell, the position, obscureCell on both
                    // sides, as Case::tactics 3 does) with one creature of type -596 in an empty slot (the last one
                    // when none is empty): the original's pathfinder faults on such an army of the moving hero
                    // (armyGroup::getNativeTerrain GOG 0x44c5de reads g_townNativeTerrain at the row's town, a pointer),
                    // so the stack is the defender's; the computer has not moved yet on the first day.
                    int enemy = -1;
                    for (size_t j = 0; j < st.game.heroes.size(); ++j) {
                        const h3::game::HeroState& e = st.game.heroes[j];
                        if (e.isVisible && e.owner > 0 && e.owner < 8 && e.objectTypeUnder != 98) {
                            enemy = int(j);
                            break;
                        }
                    }
                    if (enemy < 0) break;
                    h3::game::HeroState& e = st.game.heroes[size_t(enemy)];
                    uint8_t* const ih = ig + 0x21620 + size_t(enemy) * 0x492;
                    ref::CallThis<void>(ref::Addr{0x4d7950, 0}, static_cast<void*>(ih));  // restoreCell
                    const int16_t pos[3] = {int16_t(zx), int16_t(zy), int16_t(zz)};
                    std::memcpy(ih, pos, 6);
                    ref::CallThis<void>(ref::Addr{0x4d7840, 0}, static_cast<void*>(ih), 0x22, enemy);  // obscureCell
                    h3::map::MapCell& from = body.cells[size_t((int64_t(e.z) * body.size + e.y) * body.size + e.x)];
                    from.objectType = e.objectTypeUnder;
                    from.flags = uint16_t((from.flags & 0xefff) | (e.objectBelowFlag & 1) << 12);
                    from.setup = e.objectBelowSetup;
                    e.x = int16_t(zx);
                    e.y = int16_t(zy);
                    e.z = int16_t(zz);
                    e.mixedPosition = uint32_t(zx & 0x3ff) | uint32_t(zy & 0x3ff) << 16 | uint32_t(zz & 0xf) << 26;
                    e.objectTypeUnder = cell.objectType;
                    e.objectBelowFlag = uint8_t((cell.flags >> 12) & 1);
                    e.objectBelowSetup = cell.setup;
                    cell.flags |= 0x1000;
                    cell.objectType = 0x22;
                    cell.setup = uint32_t(e.id);
                    int k = 0;
                    while (k < 6 && e.armyTypes[k] != -1) ++k;
                    if (!Env("H3_E2E_OOR_TYPE").empty()) {  // another type in the slot (-1: none; the comparison runs)
                        const int32_t other = std::atoi(Env("H3_E2E_OOR_TYPE").c_str());
                        if (other == -1) break;
                        e.armyTypes[k] = other;
                        e.armyCounts[k] = 1;
                        std::memcpy(ih + 0x91 + 4 * k, &e.armyTypes[k], 4);
                        std::memcpy(ih + 0xad + 4 * k, &e.armyCounts[k], 4);
                        break;
                    }
                    e.armyTypes[k] = -596;
                    e.armyCounts[k] = 1;
                    std::memcpy(ih + 0x91 + 4 * k, &e.armyTypes[k], 4);
                    std::memcpy(ih + 0xad + 4 * k, &e.armyCounts[k], 4);
                    std::printf("  [e2e] hero %d (player %d) moved onto the zombie's cell, slot %d holds one creature of "
                                "type -596\n", enemy, e.owner, k);
                    break;
                }
            }
            // combat-result: the zombie's cell (two cells east of Christian) and his experience before the battle.
            int ownHero = -1, zombieX = 0, zombieY = 0, zombieZ = 0;
            int32_t expBefore = 0;
            if (c.battleKind && s.app->gameReady)
                for (size_t i = 0; i < s.app->state.game.heroes.size(); ++i) {
                    const h3::game::HeroState& h = s.app->state.game.heroes[i];
                    if (h.owner != 0) continue;
                    ownHero = int(i), zombieX = h.x + 2, zombieY = h.y, zombieZ = h.z, expBefore = h.experience;
                    break;
                }
            const int battlesAtWalk = s.app->battlesFought;  // a quick combat is fought on the walk
            if (!c.goSolo) {
            step("route to the zombie", Click(attackX, attackY));
            step("walk into the zombie", Click(attackX, attackY));
            if (c.battleKind == 4) {
                // The quick combat runs under the executive's loop, one action per pass, the input polled between
                // them (callManager GOG 0x4b0c70): it takes steps of the stand, like auto combat, until the results
                // window; the pointer only moves meanwhile.
                for (int k = 0; k < 400 && live() && !dialogOpen() && s.app->battle; ++k)
                    step("the quick combat goes on", Move(400 + k % 2, 300));
            } else {
                for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a prompt answered", Key(0x1c));
            }
            if (c.tactics == 1) {
                // The placement phase: the help closed above (its OK), a stack moved to an empty hex of the
                // placement columns (row 5, column 2), the placement's wait (Space), then its end (the bar's second
                // button).
                step("placement: the pointer over the field", Move(400, 300));
                step("placement: a stack moved", Click(36 + 44 * 2, 107 + 42 * 5));
                step("placement: the pointer over the moved stack", Move(36 + 44 * 2 + 2, 107 + 42 * 5 + 2));
                step("placement: wait", Key(0x39));
                step("placement: done", Click(518, 578));
                for (int k = 0; k < 2 && live() && dialogOpen(); ++k) step("a prompt answered", Key(0x1c));
            }
            step("the pointer over the field", Move(400, 300));
            step("the pointer over a zombie", Move(710, 180));
            // The hexes: row r, column c at (36 + 44 c + (r even ? 22 : 0), 107 + 42 r).
            auto hex = [&](const char* what, int row, int col) {
                return step(what, Click(36 + 44 * col + (row % 2 ? 0 : 22), 107 + 42 * row));
            };
            if (c.fireWall) {
                // The pikeman stands at row 5, column 1: the spell book, Fire Wall (the book's first icon), its target
                // two hexes ahead, then the walk through it to column 5. The battle ends on the walk.
                step("the spell book", Click(668, 578));
                step("Fire Wall chosen", Click(90 + 117 + 39, 2 + 89 + 32));
                step("the pointer over the target", Move(36 + 44 * 3 + 2, 107 + 42 * 5 + 2));
                hex("Fire Wall cast", 5, 3);
                step("the pointer over the walk's end", Move(36 + 44 * 5 + 2, 107 + 42 * 5 + 2));
                hex("the pikeman walks through the wall", 5, 5);
                // Case 20 stops at the lost battle's results window; case 21 closes it and the defeat message.
                if (c.fireWall == 2) {
                    step("the results window closed", Key(0x1c));
                    for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
                    step("a key on the defeat", Key(0x1c));
                    step("the main menu again", Move(400, 300));
                }
            } else if (c.battleKind == 1) {
                // The acting stack (the pixies, speed 7) flies to the next hex of its row: one hex, no flap loop.
                const h3::combat::Battle* b = s.app->battle;
                if (b && b->currentMonSide == 0 && b->currentMonIndex >= 0) {
                    const int32_t p = b->At({0, int8_t(b->currentMonIndex)}).position;
                    const int row = p / 17, col = p % 17 + 1;
                    std::printf("  [e2e] stack 0/%d (type %d) from hex %d to %d\n", b->currentMonIndex,
                                b->At({0, int8_t(b->currentMonIndex)}).type, p, p + 1);
                    step("the pointer over the next hex", Move(36 + 44 * col + (row % 2 ? 0 : 22) + 2, 107 + 42 * row + 2));
                    hex("the pixies fly one hex", row, col);
                } else {
                    std::printf("  [e2e] FAIL: no stack of the human side acts first\n");
                    ++ch.bad;
                }
            } else if (c.battleKind == 5) {
                // R-1: nwcredpill in the combat chat (Tab, the code, Enter): checkCombatCheatCode's cheatKillSide of
                // the other side; the battle is won before the computer's first turn (its AI is not compared here).
                step("the combat chat", Key(0x0f));
                type("nwcredpill typed in the combat", "nwcredpill");
                step("sent: the other side killed", Key(0x1c));
            } else if (c.battleKind == 6) {
                // H-1. F5..F8: processCombatMsg's option keys (setCombatGrid and the others, g_config + writePrefs);
                // the options window shows the boxes as set, closed again.
                for (int f = 0; f < 4; ++f) step("an option key (F5..F8)", Key(0x3f + f));
                step("the options window", Click(3 + 23, 578));
                step("the options window closed", Key(0x1c));
                // A right click on each bar button: processRightSelect's help, a popup centred by getQuickviewSize.
                for (int x : {3, 54, 105, 156, 645, 696, 747}) step("a bar button's help", Click(x + 23, 578, true));
                // The combat chat: a plain line (sendChat; the cheat comes after the spells, it fills the book).
                step("the combat chat", Key(0x0f));
                type("a line typed in the combat", "hello");
                step("the line sent", Key(0x1c));
                // Land Mine (the book's first icon) on the field; the zombies' walks cross the mines (checkLandmine).
                step("the spell book", Click(668, 578));
                step("Land Mine chosen", Click(90 + 117 + 39, 2 + 89 + 32));
                for (int k = 0; k < 2 && live() && dialogOpen(); ++k) step("a prompt answered", Key(0x1c));
                // Every stack defends for three rounds: the zombies come over the field and its mines.
                const int32_t round = s.app->battle ? s.app->battle->turnNumber : 0;
                for (int k = 0; k < 60 && live() && !dialogOpen() && s.app->battle && s.app->battle->turnNumber < round + 3; ++k)
                    step("defend", Click(772, 578));
                std::printf("  [e2e] round %d -> %d\n", round, s.app->battle ? s.app->battle->turnNumber : -1);
                // Next round: Chain Lightning (the book's second icon, right of the first) at a zombie.
                step("the spell book again", Click(668, 578));
                step("Chain Lightning chosen", Click(90 + 117 + 39 + 84, 2 + 89 + 32));
                // The target: the first zombie stack still standing (its hex: row p / 17, column p % 17).
                int zx = 710, zy = 180;
                if (const h3::combat::Battle* b = s.app->battle)
                    for (const h3::combat::BattleStack& z : b->stacks[1])
                        if (z.count > 0 && z.position >= 0) {
                            const int row = z.position / 17, col = z.position % 17;
                            zx = 36 + 44 * col + (row % 2 ? 0 : 22) + 2;
                            zy = 107 + 42 * row + 2;
                            std::printf("  [e2e] Chain Lightning at the zombies on hex %d\n", z.position);
                            break;
                        }
                step("the pointer over a zombie", Move(zx, zy));
                step("Chain Lightning cast", Click(zx, zy));
                // checkCombatCheatCode's third code: 999 spell points and every spell for the acting side's hero.
                step("the combat chat for a cheat", Key(0x0f));
                type("a cheat typed in the combat", "nwcthereisnospoon");
                step("the cheat sent", Key(0x1c));
            } else if (c.endGame == 1) {
                // R-6: the retreat (the bar's third button) and its question; the results window of the lost battle.
                step("the retreat", Click(105 + 23, 578));
                for (int k = 0; k < 2 && live() && dialogOpen() && s.app->battle; ++k) step("the retreat confirmed", Key(0x1c));
            } else if (c.endGame == 3) {
                step("the combat chat", Key(0x0f));
                type("nwcredpill typed in the combat", "nwcredpill");
                step("sent: the hero beaten", Key(0x1c));
            } else if (c.battleKind == 7) {
                // R-4: the spell book given back by the cheat wins the game inside the battle (its message), then
                // nwcredpill ends the battle.
                step("the combat chat for the book", Key(0x0f));
                type("the book's cheat typed", "nwcthereisnospoon");
                step("the book's cheat sent", Key(0x1c));
                for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("the victory message closed", Key(0x1c));
                step("the combat chat again", Key(0x0f));
                type("nwcredpill typed in the won game", "nwcredpill");
                step("sent: the zombies killed", Key(0x1c));
            } else if (c.battleKind == 8) {
                // AI-8: Christian's stacks by the seeded script, the computer's monsters between his turns (the
                // pointer moves while they act); a message or a window in the battle is closed (Enter, then Escape).
                std::mt19937 rs(uint32_t(c.scriptSeed) * 0x85ebca6bu + uint32_t(c.aiType) * 0x9e3779b9u + 8u);
                const auto hexPoint = [](int32_t p) {
                    const int row = p / 17, col = p % 17;
                    return std::array<int, 2>{36 + 44 * col + (row % 2 ? 0 : 22), 107 + 42 * row};
                };
                int human = 0, waits = 0, polls = 0, closed = 0, roundCast = -1;
                int kinds[5] = {};  // attack or shot, step, wait, defend, Magic Arrow
                for (int k = 0; k < 600 && live() && s.app->battle && human < 30; ++k) {
                    if (dialogOpen()) {
                        const int nest = s.app->ui.dialogNestCount;
                        step("a window in the battle: Enter", Key(0x1c));
                        if (live() && s.app->ui.dialogNestCount >= nest && dialogOpen())
                            step("a window in the battle: Escape", Key(0x01));
                        ++closed;
                        continue;
                    }
                    const h3::combat::Battle& b = *s.app->battle;
                    if (b.currentMonSide != 0 || b.currentMonIndex < 0) {
                        step("the computer's stack acts", Move(400 + k % 2, 300));
                        ++polls;
                        continue;
                    }
                    std::vector<int32_t> enemies;
                    for (const h3::combat::BattleStack& z : b.stacks[1])
                        if (z.count > 0 && z.position >= 0 && z.position < 187) enemies.push_back(z.position);
                    int pick = int(rs() % 12);
                    if (pick == 11 && (roundCast == b.turnNumber || enemies.empty())) pick = 0;
                    if (pick <= 6 && enemies.empty()) pick = 7;
                    ++human;
                    if (pick <= 4) {  // an attack or a shot: a point of an enemy's hex (the side it is hit from)
                        const auto pt = hexPoint(enemies[rs() % enemies.size()]);
                        const int x = pt[0] + int(rs() % 29) - 14, y = pt[1] + int(rs() % 29) - 14;
                        step("the pointer over an enemy", Move(x, y));
                        step("the stack attacks (or shoots)", Click(x, y));
                        ++kinds[0];
                    } else if (pick <= 6) {  // a step: a random hex (out of reach: nothing happens)
                        const auto pt = hexPoint(int32_t(17 * (rs() % 11) + 1 + rs() % 15));
                        step("the pointer over a hex", Move(pt[0] + 2, pt[1] + 2));
                        step("the stack moves", Click(pt[0] + 2, pt[1] + 2));
                        ++kinds[1];
                    } else if (pick <= 8) {
                        step("wait", Click(718, 578));
                        ++kinds[2];
                        ++waits;
                    } else if (pick <= 10) {
                        step("defend", Click(772, 578));
                        ++kinds[3];
                    } else {  // Magic Arrow (the book's only spell: its first icon) at an enemy
                        roundCast = b.turnNumber;
                        const auto pt = hexPoint(enemies[rs() % enemies.size()]);
                        step("the spell book", Click(668, 578));
                        step("Magic Arrow chosen", Click(90 + 117 + 39, 2 + 89 + 32));
                        step("the pointer over the target", Move(pt[0] + 2, pt[1] + 2));
                        step("Magic Arrow cast", Click(pt[0] + 2, pt[1] + 2));
                        ++kinds[4];
                    }
                }
                std::printf("  [e2e] AI-8: %d scripted actions (attacks/shots %d, steps %d, waits %d, defends %d, "
                            "Magic Arrow %d), %d polls while the computer acted, %d windows closed\n", human, kinds[0],
                            kinds[1], kinds[2], kinds[3], kinds[4], polls, closed);
                // The rest of the battle in auto combat (the computer plays both sides).
                // The game turns auto combat off on its own at times (combatManager's autoCombat 0 on the human's
                // turn): it is turned on again, at most 20 times.
                int autoAgain = 0;
                if (live() && s.app->battle && !dialogOpen()) {
                    step("auto combat", Click(180, 578));
                    for (int k = 0; k < 300 && live() && !dialogOpen() && s.app->battle; ++k) {
                        const h3::combat::Battle& b = *s.app->battle;
                        if (!b.autoCombat && b.currentMonSide == 0 && b.currentMonIndex >= 0 && autoAgain < 20) {
                            step("auto combat again", Click(180, 578));
                            ++autoAgain;
                            continue;
                        }
                        step("auto combat goes on", Move(400 + k % 2, 300));
                    }
                }
                if (autoAgain) std::printf("  [e2e] AI-8: auto combat turned on again %d times\n", autoAgain);
                // The results window, a level-up (Enter keeps it open when there are two skills: the first one and
                // OK), the messages after the battle.
                for (int k = 0; k < 8 && live() && dialogOpen(); ++k) {
                    const int nest = s.app->ui.dialogNestCount;
                    step("a window after the battle: Enter", Key(0x1c));
                    if (live() && dialogOpen() && s.app->ui.dialogNestCount >= nest) {
                        step("the level-up: the first skill", Click(205 + 124 + 22, 65 + 326 + 22));
                        step("the level-up accepted", Click(205 + 296 + 32, 65 + 413 + 15));
                    }
                }
                step("the map after the battle", Move(400, 300));
                const std::string state = ch.State();
                std::printf("  [e2e] AI-8: the battle %s (winner %d), the whole game %s\n",
                            s.app->battle ? "STILL RUNS" : "over", s.app->lastBattleWinner,
                            state.empty() ? "equal to the image's" : ("DIFFERS: " + state).c_str());
                if (s.app->battle || !state.empty()) ++ch.bad;
            } else if (c.battleKind == 2 || c.battleKind == 4) {
                // The necromancer goes straight to auto combat; the quick combat was fought on the walk.
            } else if (c.tactics == 1) {
                // After the placement: the first stack waits, the others defend until the waiting one's turn
                // comes back in the wait phase (getControl's dimmed wait button, GOG 0x478780).
                step("wait", Click(718, 578));
                for (int k = 0; k < 10 && live() && !dialogOpen() && s.app->battle; ++k) step("defend", Click(772, 578));
            } else {
                hex("the swordsmen move", 3, 4);
                step("the archers aim at a zombie (the damage estimate)", Move(718, 191));
                hex("the archers shoot", 2, 15);
                step("the spell book (no spells)", Click(668, 578));
                step("the spell book closed", Key(0x01));
                step("wait", Click(718, 578));
                step("defend", Click(772, 578));
            }
            // The placement cases end in the battle: its rest (auto combat, the results, the level-up) is case 2's.
            // Against the computer's hero auto combat and the retreat's message diverge (re/notes/cov24-logic.md,
            // "Open").
            const int battlesBefore = s.app->battlesFought;
            if (c.endGame) {
                // R-6: the results window, Christian's level-up after a won battle, then the end of the game's messages
                // and screens to the main menu (endOfGame).
                step("the results window closed", Key(0x1c));
                if (c.endGame == 3) {
                    // The beaten hero's artifacts (showLootedArtifacts' pages), then Christian's level-up.
                    for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a looted artifacts page closed", Key(0x1c));
                    step("the level-up: the first skill", Click(205 + 124 + 22, 65 + 326 + 22));
                    step("the level-up accepted", Click(205 + 296 + 32, 65 + 413 + 15));
                }
                endOfGame(c.endGame != 1);
            } else if (c.battleKind == 7) {
                // The results, Christian's level-up, then the game won in the battle ends after it: the high score's
                // name, the high scores, the main menu.
                step("the results window closed", Key(0x1c));
                step("the level-up: the first skill", Click(205 + 124 + 22, 65 + 326 + 22));
                step("the level-up accepted: the game ends", Click(205 + 296 + 32, 65 + 413 + 15));
                step("the high score's name: a letter", Key(0x1e));
                step("the high score's name taken", Key(0x1c));
                step("the high scores closed", Key(0x01));
                step("the main menu again", Move(400, 300));
            } else if ((c.tactics != 1 || c.battleKind == 3) && c.tactics != 3 && !c.fireWall && !c.oor &&
                       c.battleKind != 8) {
                if (c.battleKind != 4 && c.battleKind != 5) {
                    step("auto combat", Click(180, 578));
                    // The computer plays both sides while the pointer only moves (a key or a click would stop it).
                    for (int k = 0; k < 80 && live() && !dialogOpen() && s.app->battle; ++k)
                        step("auto combat goes on", Move(400 + k % 2, 300));
                }
                step("the results window closed", Key(0x1c));
                // R-1: showLootedArtifacts' pages (each: launchSample("pickup%02d.82M", sRandom(1, 7)), then
                // extendedDialog): ours draws both rolls before the first page is shown.
                if (c.battleKind == 5)
                    for (int k = 0; k < 2 && live() && dialogOpen(); ++k) step("a looted artifacts page closed", Key(0x1c));
                // Christian's level-up (TLevelUpWindow at 205, 65): the first skill, then OK.
                step("the level-up: the first skill", Click(205 + 124 + 22, 65 + 326 + 22));
                step("the level-up accepted", Click(205 + 296 + 32, 65 + 413 + 15));
                // Case 51: the beaten hero (moved by the stand next to Christian) leaves the map through heroLoses'
                // draw and fizzle (task R-5 in re/tasks/combat.md).
                for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
                step("the map after the battle", Move(400, 300));
                step("the hero's screen after the battle", Key(0x23));  // H: the next hero
                step("the hero screen", Key(0x1c));
                step("the hero screen closed", Key(0x01));
            }
            if (c.battleKind && c.battleKind != 8) {
                // The battle ended with a result h3_game's doCombat took (no "does not reproduce" message): won by the
                // human side.
                const int before = c.battleKind == 4 ? battlesAtWalk : battlesBefore;
                const bool won = s.app->battlesFought == before + 1 && s.app->lastBattleWinner == 0;
                std::printf("  [e2e] %s: battles %d -> %d, winner %d\n", won ? "the battle won" : "FAIL: the battle",
                            battlesBefore, s.app->battlesFought, s.app->lastBattleWinner);
                if (!won) ++ch.bad;
                // doCombat's combatFinished ran: the zombie is gone from its cell, the hero gained experience, and the
                // whole game (the object layer, the heroes with their armies, experience and positions) equals the
                // image's (the steps compare it too; here it is required once more after the battle's last message).
                if (ownHero >= 0 && s.app->gameReady) {
                    const auto& body = s.app->state.game.map.map.body;
                    const size_t q = size_t((int64_t(zombieZ) * body.size + zombieY) * body.size + zombieX);
                    const bool gone = c.battleKind == 5 || (q < body.cells.size() && body.cells[q].objectType != 0x36);
                    const h3::game::HeroState& h = s.app->state.game.heroes[size_t(ownHero)];
                    const std::string state = ch.State();
                    std::printf("  [e2e] after the battle: the zombie's cell (%d, %d, %d) %s, experience %d -> %d, "
                                "army %d x%d / %d x%d, the whole game %s\n",
                                zombieX, zombieY, zombieZ, gone ? "emptied" : "STILL HOLDS THE MONSTER", expBefore,
                                h.experience, h.armyTypes[0], h.armyCounts[0], h.armyTypes[1], h.armyCounts[1],
                                state.empty() ? "equal to the image's" : ("DIFFERS: " + state).c_str());
                    if (!gone || h.experience <= expBefore || !state.empty()) ++ch.bad;
                }
            }
            *imageQuick = savedImageQuick;
            oursQuick = savedOursQuick;
            }  // !c.goSolo
        }
        if (c.endGame == 2 && s.app->gameReady) {
            // R-6: the nearest free artifact (object 5, setup bit 31 and the price bits clear) within nine cells of the
            // current hero on its level, seen in the adventure view (m_radarOrigin: the view's top left cell at
            // (8, 8), 32 pixels a cell); the victory "acquire the artifact" set to it (header +0x30 type 0, +0x34).
            h3::play::GameState& st = s.app->state;
            const auto& body = st.game.map.map.body;
            uint32_t origin = 0;
            std::memcpy(&origin, reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(ref::Addr{0x6992b8, 0x6982e0}))) + 0xe4, 4);
            const int ox = int32_t(origin << 22) >> 22, oy = int32_t(origin << 6) >> 22;
            const h3::game::HeroState* own = nullptr;
            for (const h3::game::HeroState& h : st.game.heroes)
                if (h.owner == st.currentPlayer && !own) own = &h;
            int best = -1, bx = 0, by = 0, art = -1;
            if (own) std::printf("  [e2e] R-6: the hero %d at (%d, %d, %d)\n", own->id, own->x, own->y, own->z);
            for (int dy = -8; own && dy <= 8; ++dy)
                for (int dx = -9; dx <= 9; ++dx) {
                    const int x = own->x + dx, y = own->y + dy;
                    if (x < 0 || y < 0 || x >= body.size || y >= body.size) continue;
                    if (x - ox < 0 || x - ox > 17 || y - oy < 0 || y - oy > 16) continue;
                    const h3::map::MapCell& cell = body.cells[size_t((int64_t(own->z) * body.size + y) * body.size + x)];
                    if (cell.objectType == 5)
                        std::printf("  [e2e] R-6: an artifact %d at (%d, %d), setup 0x%x\n", cell.objectSubtype, x, y,
                                    cell.setup);
                    if (cell.objectType != 5 || (cell.setup >> 31) || (cell.setup & 0xf)) continue;
                    const int d = std::max(std::abs(dx), std::abs(dy));
                    if (best < 0 || d < best) best = d, bx = x, by = y, art = cell.objectSubtype;
                }
            std::printf("  [e2e] R-6: the view's origin (%d, %d); the artifact %d at (%d, %d), %d cells away\n", ox, oy,
                        art, bx, by, best);
            if (best < 0) {
                std::printf("  [e2e] FAIL: no free artifact around the hero\n");
                ++ch.bad;
            } else {
                uint8_t* const header = s.ImageGame() + 0x1f86c;
                st.game.map.header.raw[0x30] = header[0x30] = 0;
                std::memcpy(st.game.map.header.raw.data() + 0x34, &art, 4);
                std::memcpy(header + 0x34, &art, 4);
                const int px = 8 + 32 * (bx - ox) + 16, py = 8 + 32 * (by - oy) + 16;
                step("route to the artifact", Click(px, py));
                step("walk to the artifact", Click(px, py));
                endOfGame(true);
            }
        }
        if (c.script == Case::kWin || c.script == Case::kLose) {
            const bool win = c.script == Case::kWin;
            step("the chat", Key(0x0f));
            type(win ? "nwcredpill typed" : "nwcbluepill typed", win ? "nwcredpill" : "nwcbluepill");
            step(win ? "sent: the victory" : "sent: the defeat", Key(0x1c));
            for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("the end message closed", Key(0x1c));
            if (win) {
                step("a key on the congratulations", Key(0x1c));
                step("the high score's name: a letter", Key(0x1e));
                step("the high score's name taken", Key(0x1c));
                step("the high scores closed", Key(0x01));
            } else {
                step("a key on the defeat", Key(0x1c));
            }
            step("the main menu again", Move(400, 300));
        }
        const int days = !c.begin && c.script != Case::kTutorial ? 0 : test::Full() ? c.fullDays : c.days;
        for (int d = 0; d < days && live(); ++d) {
            step("end turn", Click(711, 372));
            // "Heroes can still move" (yes), then the computers' turns; the new day's messages.
            for (int k = 0; k < 6 && live() && dialogOpen(); ++k) step("a dialog answered", Key(0x1c));
            std::printf("  [e2e] day %d/%d/%d\n", s.app->state.game.date.month, s.app->state.game.date.week,
                        s.app->state.game.date.day);
        }
        // Parity P2: the monkey player, or a replay of a recorded step list (H3_E2E_REPLAY).
        std::string replay = Env("H3_E2E_REPLAY");
        if (replay.empty() && c.replayFile) replay = std::string(H3_E2E_REPROS_DIR) + "/" + c.replayFile;
        if ((c.monkeySteps > 0 || !replay.empty()) && live() && s.app->gameReady) {
            std::vector<e2emonkey::Step> played, script;
            if (!replay.empty()) {
                std::string text;
                if (std::FILE* f = std::fopen((startDir / fs::path(replay)).string().c_str(), "rb")) {
                    char buf[4096];
                    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, n);
                    std::fclose(f);
                }
                CHECK(e2emonkey::Parse(text, &script));
                std::printf("  [e2e] replay: %zu steps from %s\n", script.size(), replay.c_str());
            }
            const uint64_t seed = Env("H3_E2E_MONKEY_SEED").empty()
                                      ? c.monkeySeed
                                      : std::strtoull(Env("H3_E2E_MONKEY_SEED").c_str(), nullptr, 0);
            int steps = test::Full() ? c.monkeyFullSteps : c.monkeySteps;
            if (!Env("H3_E2E_MONKEY_STEPS").empty()) steps = std::atoi(Env("H3_E2E_MONKEY_STEPS").c_str());
            if (!replay.empty()) steps = int(script.size());
            e2emonkey::Options mo;
            mo.hotSeat = c.script == Case::kHotSeat;
            e2emonkey::Monkey monkey(seed, mo);
            std::printf("  [e2e] monkey: seed %llu, %d steps after step %d\n", (unsigned long long)seed, steps, ch.step);
            const int badBefore = ch.bad;
            int k = 0;
            for (; k < steps && live() && s.app->gameReady; ++k) {
                const e2emonkey::Step st = replay.empty() ? monkey.Next(*s.app) : script[size_t(k)];
                played.push_back(st);
                if (!step(st.what.c_str(), st.in)) break;  // the first divergence: the sides differ from here on
                if (k % 25 == 24)
                    std::printf("  [e2e] monkey step %d, day %d/%d/%d, player %d\n", k + 1,
                                s.app->state.game.date.month, s.app->state.game.date.week, s.app->state.game.date.day,
                                s.app->state.currentPlayer);
            }
            std::printf("  [e2e] monkey: %d steps played, %s; %d steps with known open host effects\n", k,
                        ch.bad > badBefore ? "DIVERGED" : "alike", ch.knownSteps);
            // The step list (the case's beginning is fixed by the case): replayed with H3_E2E_REPLAY, minimized by
            // tools/scripts/e2e_minimize.py.
            if (ch.bad > badBefore || !Env("H3_E2E_MONKEY_SAVE").empty()) {
                const fs::path dir = Env("H3_E2E_MONKEY_OUT").empty() ? startDir / "e2e_monkey"
                                                                       : startDir / fs::path(Env("H3_E2E_MONKEY_OUT"));
                std::error_code mec;
                fs::create_directories(dir, mec);
                const fs::path out =
                    dir / ("case" + Env("H3_E2E_MENU_CASE") + "_seed" + std::to_string(seed) + ".steps");
                if (std::FILE* f = std::fopen(out.string().c_str(), "wb")) {
                    const std::string text = "# case " + Env("H3_E2E_MENU_CASE") + " seed " + std::to_string(seed) +
                                             "\n" + e2emonkey::Serialize(played);
                    std::fwrite(text.data(), 1, text.size(), f);
                    std::fclose(f);
                    std::printf("  [e2e] monkey steps written: %s\n", out.string().c_str());
                }
            }
        }
        if (const app::Recorder* recorder = s.app->recorder.get()) {
            size_t files = 0;
            std::error_code fec;
            for (const auto& e : fs::directory_iterator(fs::path(root) / "ours" / "recorded", fec)) files += e.path().extension() == ".h3r";
            std::printf("  [e2e] recorded: %d inputs, %zu games\n", recorder->Given(), files);
            // 1 and 12 end where the map opens; 3 and 9 begin no game.
            const std::string k = Env("H3_E2E_MENU_CASE");
            if (s.app->gamesMade) CHECK(files > 0 && (recorder->Given() > 0 || k == "1" || k == "12"));
            else CHECK(k == "3" || k == "9");
        }
        bad = ch.bad;
    }
    std::error_code ec;
    if (Env("H3_E2E_KEEP").empty()) fs::remove_all(root, ec);
    CHECK_EQ(bad, 0);
}

// Every case in its own child process, with a time limit.
namespace {

// The child program of the case runs (Diff_E2EMenu, Diff_E2EAiBattles): a copy of this program without
// IMAGE_DLLCHARACTERISTICS_NX_COMPAT: with DEP on (the program is linked /NXCOMPAT) Windows refuses the SEH handlers of
// the image (it is not a loaded module), and the whole game throws and catches C++ exceptions (a missing archive, the
// force-feedback mouse, ...). DEP's policy on this machine is OptIn, so the copy runs without it. This process is the
// harness's reserved child (ref::RunInReservedChild): the case's program must reserve the image's addresses itself, so
// H3_DIFFTEST_CHILD is cleared while the cases run.
struct CaseChildren {
    fs::path exe;
    bool ok = false, hadChildFlag = false;
    char childFlag[8] = {};
    DWORD limitMs = 600000;
    CaseChildren() {
        char selfPath[MAX_PATH];
        GetModuleFileNameA(nullptr, selfPath, MAX_PATH);
        std::error_code ec;
        exe = fs::temp_directory_path(ec) / ("h3_e2e_child_" + std::to_string(GetCurrentProcessId()) + ".exe");
        std::FILE* in = std::fopen(selfPath, "rb");
        std::vector<uint8_t> bytes;
        if (in) {
            uint8_t buf[65536];
            for (size_t n; (n = std::fread(buf, 1, sizeof buf, in)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
            std::fclose(in);
        }
        uint32_t pe = 0;
        if (bytes.size() > 0x40) std::memcpy(&pe, bytes.data() + 0x3c, 4);
        const size_t at = size_t(pe) + 24 + 70;  // IMAGE_OPTIONAL_HEADER32::DllCharacteristics
        if (at + 2 > bytes.size()) return;
        bytes[at + 1] &= uint8_t(~0x01);  // 0x0100 NX_COMPAT (the high byte of the word)
        std::FILE* out = std::fopen(exe.string().c_str(), "wb");
        if (!out) return;
        std::fwrite(bytes.data(), 1, bytes.size(), out);
        std::fclose(out);
        ok = true;
        limitMs = DWORD(std::atoi(Env("H3_E2E_MENU_LIMIT").empty() ? "600" : Env("H3_E2E_MENU_LIMIT").c_str())) * 1000;
        hadChildFlag = GetEnvironmentVariableA("H3_DIFFTEST_CHILD", childFlag, sizeof childFlag) != 0;
        SetEnvironmentVariableA("H3_DIFFTEST_CHILD", nullptr);
    }
    ~CaseChildren() {
        SetEnvironmentVariableA("H3_E2E_MENU_CASE", nullptr);
        if (hadChildFlag) SetEnvironmentVariableA("H3_DIFFTEST_CHILD", childFlag);
        std::error_code ec;
        fs::remove(exe, ec);
    }
    // Case `index` of Zz_E2EMenuCase in a child process: its exit code (0 passed). `limitScale` multiplies the time
    // limit (the computerSave case plays the computers' turns: three times the limit). H3_E2E_MENU_LIMIT: seconds
    // of CPU time (600).
    DWORD Run(size_t index, const char* label, DWORD limitScale = 1) const {
        SetEnvironmentVariableA("H3_E2E_MENU_CASE", std::to_string(index).c_str());
        std::string cmd = std::string("\"") + exe.string() + "\" --gog Zz_E2EMenuCase";
        STARTUPINFOA si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        // The limit is CPU time of the case's processes (the child and the reserved child it restarts itself in, one
        // job), not wall time: the suite runs at Idle priority, and under other sessions' load a case of 45 s of CPU
        // took more than 600 s of wall time (master 2026-12-15: cases 30 and 32 killed in the middle of auto
        // combat). A case whose processes wait without running is cut at eight times the limit of wall time.
        HANDLE job = CreateJobObjectA(nullptr, nullptr);
        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi)) {
            if (job) CloseHandle(job);
            return 1;
        }
        if (job && !AssignProcessToJobObject(job, pi.hProcess)) CloseHandle(job), job = nullptr;
        ResumeThread(pi.hThread);
        const uint64_t limit = uint64_t(limitMs) * limitScale, wallLimit = limit * 8;
        const ULONGLONG start = GetTickCount64();
        auto cpuMs = [&]() -> uint64_t {
            JOBOBJECT_BASIC_ACCOUNTING_INFORMATION a{};
            if (job && QueryInformationJobObject(job, JobObjectBasicAccountingInformation, &a, sizeof a, nullptr))
                return uint64_t(a.TotalUserTime.QuadPart + a.TotalKernelTime.QuadPart) / 10000;
            FILETIME c, e, k, u;  // no job: the child's own times
            if (!GetProcessTimes(pi.hProcess, &c, &e, &k, &u)) return 0;
            return ((uint64_t(k.dwHighDateTime) << 32 | k.dwLowDateTime) + (uint64_t(u.dwHighDateTime) << 32 | u.dwLowDateTime)) / 10000;
        };
        DWORD code = 1;
        while (WaitForSingleObject(pi.hProcess, 2000) == WAIT_TIMEOUT) {
            const uint64_t cpu = cpuMs(), wall = GetTickCount64() - start;
            if (cpu < limit && wall < wallLimit) continue;
            std::printf("  case %zu (%s): time limit (%llu s of CPU, %llu s of wall time), killed\n", index, label,
                        static_cast<unsigned long long>(cpu / 1000), static_cast<unsigned long long>(wall / 1000));
            if (job) TerminateJobObject(job, 9);
            TerminateProcess(pi.hProcess, 9);
            WaitForSingleObject(pi.hProcess, 5000);
            break;
        }
        GetExitCodeProcess(pi.hProcess, &code);
        if (job) CloseHandle(job);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        std::printf("  case %zu (%s): exit %lu\n", index, label, code);
        return code;
    }
};

}  // namespace

TEST(Diff_E2EMenu) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    CaseChildren children;
    CHECK(children.ok);
    if (!children.ok) return;
    int failed = 0;
    for (size_t k = 0; k < kCaseCount; ++k) {
        if (!test::InPart(k)) continue;  // the suite runner's split: each case is its own process
        if (!Env("H3_E2E_MENU_ONLY").empty() && size_t(std::atoi(Env("H3_E2E_MENU_ONLY").c_str())) != k) continue;
        if (kCases[k].optIn && Env("H3_E2E_MENU_ONLY").empty()) {
            std::printf("  case %zu: opt-in (H3_E2E_MENU_ONLY=%zu), skipped\n", k, k);
            continue;
        }
        const DWORD limitScale = kCases[k].computerSave && kCases[k].oorPlayer == INT_MIN ? 3 : 1;
        if (children.Run(k, kCases[k].map ? kCases[k].map : "a random map", limitScale) != 0) ++failed;
    }
    CHECK_EQ(failed, 0);
}

// Split by case across the suite runner's workers (every case runs in a child process of its own).
TEST_PARTS(Diff_E2EMenu);

// The recorder changes nothing in the game it records: whole cases against the original again, with our side's game recorded - the same
// checks after every step (the state, the generator, the screen, sounds and dialogs, the clock's reads). Only the recorder's own random
// numbers are off (Recorder, ownNumbers): with them a battle draws other numbers than a game not recorded, by design.
// A new game with the walks, battles on the screen, a game saved and loaded, a campaign; H3_FULL: every case.
TEST(Diff_E2ERecorded) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    constexpr size_t kSample[] = {0, 2, 4, 6, 17};
    CaseChildren children;
    CHECK(children.ok);
    if (!children.ok) return;
    SetEnvironmentVariableA("H3_E2E_RECORD", "1");
    int failed = 0;
    for (size_t k = 0; k < kCaseCount; ++k) {
        if (!test::InPart(k) || kCases[k].optIn) continue;
        if (!test::Full() && std::find(std::begin(kSample), std::end(kSample), k) == std::end(kSample)) continue;
        if (!Env("H3_E2E_MENU_ONLY").empty() && size_t(std::atoi(Env("H3_E2E_MENU_ONLY").c_str())) != k) continue;
        if (children.Run(k, kCases[k].map ? kCases[k].map : "a random map", kCases[k].computerSave ? 3 : 1) != 0) ++failed;
    }
    SetEnvironmentVariableA("H3_E2E_RECORD", nullptr);
    CHECK_EQ(failed, 0);
}
TEST_PARTS(Diff_E2ERecorded);

// AI-8 (re/tasks/combat.md): the computer's monsters against a human who plays by a seeded script, on the combat
// screen (Case::aiType): every creature type a wandering monster can be, two battles each (H3_FULL: all 282; the
// sample: every 47th case, six battles; H3_AI8_STRIDE / H3_AI8_FROM select other strides).
// The state, the RNG, the screen and the host effects after every step (the E2E checker), the whole game after the
// battle. H3_AI8_ONLY=<k> runs case k alone.
TEST(Diff_E2EAiBattles) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    CaseChildren children;
    CHECK(children.ok);
    if (!children.ok) return;
    const size_t count = AiBattleCount();
    const size_t stride = test::Full() ? 1 : size_t(std::max(1, std::atoi(Env("H3_AI8_STRIDE").empty() ? "47" : Env("H3_AI8_STRIDE").c_str())));
    const bool only = !Env("H3_AI8_ONLY").empty();
    const size_t from = only ? size_t(std::atoi(Env("H3_AI8_ONLY").c_str())) : size_t(std::atoi(Env("H3_AI8_FROM").c_str()));
    std::vector<size_t> ks;
    for (size_t k = only ? from : from % stride; k < count; k += stride) {
        if (only && k != from) break;
        ks.push_back(k);
    }
    // AI-12's finding, always in the sample: k 91, the ogre mage (type 91) casting Bloodlust - its shot sample
    // ("ogrmshot.82m", army::loadResources GOG 0x43d9f0) before the spell's own.
    if (!only && stride > 1 && std::find(ks.begin(), ks.end(), size_t(91)) == ks.end()) ks.push_back(91);
    int failed = 0, run = 0;
    size_t item = 0;  // the selected cases' running number: the suite runner's parts split them evenly
    for (const size_t k : ks) {
        if (!test::InPart(item++)) continue;
        const Case c = AiBattleCase(k);
        const std::string label = "type " + std::to_string(c.aiType) + ", seed " + std::to_string(c.scriptSeed);
        ++run;
        if (children.Run(kAiBattleBase + k, label.c_str()) != 0) ++failed;
    }
    std::printf("  %d battles, %d failed\n", run, failed);
    CHECK_EQ(failed, 0);
}

TEST_PARTS(Diff_E2EAiBattles);

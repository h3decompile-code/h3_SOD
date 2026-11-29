// The end-to-end test from the main menu (e2e_menu_stand.h, re/notes/e2e_menu.md): the image's own oldmain and our
// h3_game App run the same scripted input from the main menu through the lobby into the game; after every step the
// screens (pixel for pixel), the normalDialog calls with their arguments and, once a game exists, the whole game state
// (wholecmp) are compared. Each case runs in a child process (Zz_E2EMenuCase), started by Diff_E2EMenu with a time
// limit.
// windows.h without the macros that rename the game's methods.
#include "app/win.h"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "app/app.h"
#include "difftest/combat_stand.h"
#include "difftest/e2e_menu_stand.h"
#include "difftest/e2e_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/ref_image.h"
#include "difftest/save_stand.h"
#include "difftest/whole_compare.h"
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
                  kCampaignAb, kCampaignEnds, kTutorial, kCampaignRestart } script;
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
};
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
    // (the blackout screen) and to the computers through showComputerScreen. One day: the computers' visible moves
    // move the image's view (moveHero's frames, not ported: app's ComputerStep puts the origin back), so the next
    // day's handover shows another part of the map (re/notes/e2e_menu.md, "Open").
    {"RUS/Arrogance.h3m", Case::kHotSeat, false, true, 1, 1},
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
};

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
    h3::res::GzReader gz;
    if (!gz.Open(from.string())) return;
    h3::save::SaveGameState st;
    if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::Plain, st, nullptr,
                                nullptr) != 0)
        return;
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
    if (h3::save::SaveGame(st, f) != 0) return;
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
    h3::res::GzReader gz;
    if (!gz.Open(from.string())) return;
    h3::save::SaveGameState st;
    if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::Plain, st, nullptr,
                                nullptr) != 0)
        return;
    std::printf("  the save: current player %d, rewritten as %d\n", st.currentPlayer, value);
    st.currentPlayer = value;
    savetest::Recording rec;
    savetest::OurFile f(rec);
    if (h3::save::SaveGame(st, f) != 0) return;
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
        if (!s.image.finished && s.app->mapAnimCounter && s.app->redrawMapView) {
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
                s.app->redrawMapView();
                ++aligned;
            }
        }
        const std::string f = Frame();
        if (!f.empty()) add("screen: " + f);
        // The CRT rand (the original has one; ours: the game's, earlySetup's before the game).
        const uint32_t imageRand = s.ImageRandState(), ourRand = s.app->state.game.rng.State();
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
            std::printf("\n    ours: shroud %zu, show hero %zu, play %zu\n", s.app->state.game.shroudRecords.size(),
                        s.app->state.game.showHeroRecords.size(), s.app->state.game.playRecords.size());
        }
        if (std::getenv("H3_E2E_TRACE")) {
            int windows = 0;
            for (h3::ui::Window* w = s.app->wm->headWindow; w; w = w->nextWindow) ++windows;
            std::printf("    ours: dialog nest %d, windows %d\n", s.app->ui.dialogNestCount, windows);
        }
        for (const Dialog& dl : s.image.dialogs) std::printf("    image dialog: %s\n", dl.Describe().c_str());
        for (const Dialog& dl : s.ours.dialogs) std::printf("    ours dialog: %s\n", dl.Describe().c_str());
        for (const std::string& c : s.image.calls) std::printf("    image: %s\n", c.c_str());
        for (const std::string& c : s.ours.calls) std::printf("    ours: %s\n", c.c_str());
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

}  // namespace

// One case in this process (started by Diff_E2EMenu with H3_E2E_MENU_CASE).
TEST(Zz_E2EMenuCase) {
    const std::string which = Env("H3_E2E_MENU_CASE");
    if (which.empty()) SKIP("run by Diff_E2EMenu");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    const size_t caseIndex = size_t(std::atoi(which.c_str()));
    if (caseIndex >= sizeof kCases / sizeof kCases[0]) SKIP("no such case");
    Case c = kCases[caseIndex];
    // H3_E2E_MAP: another test map for this case's script (a path under Maps).
    const std::string mapOverride = Env("H3_E2E_MAP");
    if (!mapOverride.empty()) c.map = mapOverride.c_str();
    std::printf("  case %zu: %s\n", caseIndex, c.map ? c.map : "a random map");
    const std::string root = MakeRoot(c);
    CHECK(!root.empty());
    if (root.empty()) return;
    int bad = 0;
    {
        Stand s(root);
        CHECK(s.Ok());
        if (!s.Ok()) return;
        if (!s.Start()) {
            std::printf("  start: %s\n", s.Error().c_str());
            CHECK(false);
            return;
        }
        Checker ch{s};
        ch.Check("main menu");
        auto live = [&] { return !s.image.finished && !s.ours.finished; };
        auto step = [&](const char* what, const std::vector<Input>& in) {
            if (!live()) return false;
            s.Step(in);
            return ch.Check(what);
        };
        // A dialog of ours is open (the adventure screen itself is an executive's loop: no dialog nesting).
        auto dialogOpen = [&] { return s.app->ui.dialogNestCount > 0; };
        // The cheat code typed into the adventure window's chat (Tab opens it, Enter sends it).
        auto type = [&](const char* what, const char* text) {
            static const std::map<char, int> kScan = {{'a', 0x1e}, {'b', 0x30}, {'c', 0x2e}, {'d', 0x20}, {'e', 0x12},
                                                      {'i', 0x17}, {'l', 0x26}, {'n', 0x31}, {'p', 0x19}, {'r', 0x13},
                                                      {'u', 0x16}, {'w', 0x11}, {'g', 0x22}, {'o', 0x18},
                                                      {'s', 0x1f}};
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
        if (c.script == Case::kCampaignEnds || c.script == Case::kCampaignRestart) {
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
            step("campaign", Click(646, 298));
            step("the RoE campaigns", Click(637, 181));
            step("the first campaign", Click(190, 130));
            beginFromBrief("begin the scenario");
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
            c.script != Case::kTutorial && c.script != Case::kCampaignRestart)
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
            step("next town", Key(0x14));                   // T: the town the context
            step("the town screen", Key(0x1c));             // Enter: town::view
            step("the town screen closed", Key(0x01));      // Escape
            step("next hero", Key(0x23));                   // H
            step("the hero screen", Key(0x1c));
            step("the hero screen closed", Key(0x01));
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
            // (computerSave: the case ends on the computer's "player's turn" box; closing it runs the computers'
            // turns, which differ after this load - an open divergence, re/notes/uitest17.md)
            for (int k = 0; k < 4 && !c.computerSave && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
        }
        if (c.script == Case::kRestart) {
            step("route to the sulfur", Click(344, 344));
            step("walk to the sulfur", Click(344, 344));
            step("the system options", Key(0x18));          // O
            step("restart", Click(455, 437));
            step("yes: to oldmain's restart arm", Key(0x1c));
            for (int k = 0; k < 4 && live() && dialogOpen(); ++k) step("a start message closed", Key(0x1c));
            // A hover only: a route left pending over the end of the turn shows the move button enabled on the next
            // day in the original, dimmed in ours (the human turn's start; re/notes/e2e_menu.md, "Open").
            step("hover over the sulfur", Move(344, 344));
        }
        if (c.script == Case::kBattle) {
            // Knee Deep in the Dead: Christian (with a spell book) between four zombies two cells away; the one to
            // the east is attacked from the adventure map, the battle is played on the combat screen.
            int attackX = 376, attackY = 280;  // the screen point attacked: the zombie two cells east
            if (c.tactics == 3 && s.app->gameReady) {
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
                        if (e.secSkill[19] == 0) {
                            e.secSkill[19] = 1;
                            e.secSkillPosition[19] = int8_t(++e.secSkillCount);
                            ih[0xc9 + 19] = 1;
                            ih[0xe5 + 19] = uint8_t(e.secSkillCount);
                            std::memcpy(ih + 0x101, &e.secSkillCount, 4);
                        }
                        attackX = 344;
                        std::printf("  [e2e] hero %d (player %d) moved next to hero %d, Tactics 1\n", enemy, e.owner, own);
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
            if (!c.goSolo) {
            step("route to the zombie", Click(attackX, attackY));
            step("walk into the zombie", Click(attackX, attackY));
            for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a prompt answered", Key(0x1c));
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
            if (c.tactics != 1 && c.tactics != 3 && !c.fireWall && !c.oor) {
                step("auto combat", Click(180, 578));
                // The computer plays both sides while the pointer only moves (a key or a click would stop it).
                for (int k = 0; k < 80 && live() && !dialogOpen() && s.app->battle; ++k)
                    step("auto combat goes on", Move(400 + k % 2, 300));
                step("the results window closed", Key(0x1c));
                // Christian's level-up (TLevelUpWindow at 205, 65): the first skill, then OK.
                step("the level-up: the first skill", Click(205 + 124 + 22, 65 + 326 + 22));
                step("the level-up accepted", Click(205 + 296 + 32, 65 + 413 + 15));
                for (int k = 0; k < 3 && live() && dialogOpen(); ++k) step("a message closed", Key(0x1c));
                step("the map after the battle", Move(400, 300));
                step("the hero's screen after the battle", Key(0x23));  // H: the next hero
                step("the hero screen", Key(0x1c));
                step("the hero screen closed", Key(0x01));
            }
            }  // !c.goSolo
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
        bad = ch.bad;
    }
    std::error_code ec;
    if (Env("H3_E2E_KEEP").empty()) fs::remove_all(root, ec);
    CHECK_EQ(bad, 0);
}

// Every case in its own child process, with a time limit.
TEST(Diff_E2EMenu) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    if (!fs::exists(fs::path(test::OriginalDir()) / "Data" / "H3bitmap.lod")) SKIP("no game data");
    char selfPath[MAX_PATH];
    GetModuleFileNameA(nullptr, selfPath, MAX_PATH);
    // The child is a copy of this program without IMAGE_DLLCHARACTERISTICS_NX_COMPAT: with DEP on (the program is
    // linked /NXCOMPAT) Windows refuses the SEH handlers of the image (it is not a loaded module), and the whole game
    // throws and catches C++ exceptions (a missing archive, the force-feedback mouse, ...). DEP's policy on this machine
    // is OptIn, so the copy runs without it.
    std::error_code ec;
    const fs::path childExe = fs::temp_directory_path(ec) / ("h3_e2e_child_" + std::to_string(GetCurrentProcessId()) + ".exe");
    {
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
        CHECK(at + 2 <= bytes.size());
        if (at + 2 > bytes.size()) return;
        bytes[at + 1] &= uint8_t(~0x01);  // 0x0100 NX_COMPAT (the high byte of the word)
        std::FILE* out = std::fopen(childExe.string().c_str(), "wb");
        CHECK(out != nullptr);
        if (!out) return;
        std::fwrite(bytes.data(), 1, bytes.size(), out);
        std::fclose(out);
    }
    const std::string self = childExe.string();
    const int cases = int(sizeof kCases / sizeof kCases[0]);
    const DWORD limitMs = DWORD(std::atoi(Env("H3_E2E_MENU_LIMIT").empty() ? "600" : Env("H3_E2E_MENU_LIMIT").c_str())) * 1000;
    int failed = 0;
    // This process is the harness's reserved child (ref::RunInReservedChild): the case's program must reserve the
    // image's addresses itself.
    char childFlag[8] = {};
    const bool hadChildFlag = GetEnvironmentVariableA("H3_DIFFTEST_CHILD", childFlag, sizeof childFlag) != 0;
    SetEnvironmentVariableA("H3_DIFFTEST_CHILD", nullptr);
    for (int k = 0; k < cases; ++k) {
        if (!Env("H3_E2E_MENU_ONLY").empty() && std::atoi(Env("H3_E2E_MENU_ONLY").c_str()) != k) continue;
        if (kCases[k].optIn && Env("H3_E2E_MENU_ONLY").empty()) {
            std::printf("  case %d: opt-in (H3_E2E_MENU_ONLY=%d), skipped\n", k, k);
            continue;
        }
        SetEnvironmentVariableA("H3_E2E_MENU_CASE", std::to_string(k).c_str());
        std::string cmd = std::string("\"") + self + "\" --gog Zz_E2EMenuCase";
        STARTUPINFOA si{};
        si.cb = sizeof si;
        PROCESS_INFORMATION pi{};
        if (!CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
            CHECK(false);
            continue;
        }
        DWORD code = 1;
        if (WaitForSingleObject(pi.hProcess, limitMs) == WAIT_TIMEOUT) {
            std::printf("  case %d (%s): time limit, killed\n", k, kCases[k].map ? kCases[k].map : "a random map");
            TerminateProcess(pi.hProcess, 9);
            WaitForSingleObject(pi.hProcess, 5000);
        }
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        std::printf("  case %d (%s): exit %lu\n", k, kCases[k].map ? kCases[k].map : "a random map", code);
        if (code != 0) ++failed;
    }
    SetEnvironmentVariableA("H3_E2E_MENU_CASE", nullptr);
    if (hadChildFlag) SetEnvironmentVariableA("H3_DIFFTEST_CHILD", childFlag);
    fs::remove(childExe, ec);
    CHECK_EQ(failed, 0);
}

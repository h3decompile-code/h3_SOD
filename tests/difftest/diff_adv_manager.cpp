// The adventure manager's input (h3/adv/adv_manager.h, GOG only): after newMap has made the same game on both sides, the
// image's own advManager::main (with processKeyPress, processSelect, processDeSelect, processMapSelect and
// processRadarSelect running for real) and the port take the same random message over the same random state - the
// local and current players, their current heroes and towns, the advManager's fields, the options, the windows'
// answers. Every function the handlers call is trapped on the image's side and recorded with its arguments (the game's
// queries answer from a shared script); the port's host records the same. Compared: the call records, the result, the
// rewritten message, the advManager's fields, g_gameCommand, the visibility bit and the heroes' targets and sleep.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_plus_watch.h"
#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/adv/adv_manager.h"
#include "h3/map/h3m_random.h"
#include "h3/mod/options.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip.h"
#include "test.h"

using namespace h3::adv;

namespace {

namespace am {  // GOG addresses
constexpr uistand::GogAddr kMain = 0x4087b0;
// Trapped functions.
constexpr uistand::GogAddr kIsExpired = 0x557aa0, kDialogTimeOut = 0x4f6530, kClearDuration = 0x557d60, kNextPlayer = 0x4c6fe0;
constexpr uistand::GogAddr kCheckScreenScroll = 0x419820, kTime = 0x4f82e0, kSwitchMusic = 0x59a1e0, kEnvOrigin = 0x4183d0;
constexpr uistand::GogAddr kRightSelect = 0x402e70, kProcessHover = 0x40e360, kDoAI = 0x525e80, kDoEvent = 0x4aaaa0;
constexpr uistand::GogAddr kWmBroadcast = 0x602370, kCompleteDraw = 0x40f3f0, kWmUpdateScreen = 0x602bd0;
constexpr uistand::GogAddr kProcessMessage = 0x4f7fb0, kSetHeroContext = 0x417b20, kSetTownContext = 0x417830;
constexpr uistand::GogAddr kScreenScroll = 0x4195c0, kValidMove = 0x481be0, kHidePointer = 0x50d540, kMoveHero = 0x4805e0;
constexpr uistand::GogAddr kUpdateHeroLocator = 0x403560, kShowPointer = 0x50d5b0, kStopCursor = 0x47f7d0;
constexpr uistand::GogAddr kMouseCoords = 0x50d500, kUpdBottomView = 0x415de0, kIsMobile = 0x4e5f30, kShowRoute = 0x418dd0;
constexpr uistand::GogAddr kUpdateHeroLocators = 0x4032e0, kHasMobileHero = 0x4bab90, kClearStatus = 0x5fef60;
constexpr uistand::GogAddr kSetStatus = 0x5feed0, kProcessSearch = 0x40ec90, kViewPuzzle = 0x41a7f0, kViewWorld = 0x5fbf90;
constexpr uistand::GogAddr kIsMultiplayer = 0x4cec90, kNormalDialog = 0x4f6570, kVideoPause = 0x5977a0;
constexpr uistand::GogAddr kVideoResume = 0x597850, kSaveGame = 0x418160, kSetPointer = 0x50cca0, kScenInfo = 0x513740;
constexpr uistand::GogAddr kNextTown = 0x4bab40, kDoAdvCommand = 0x407b80, kQuestLog = 0x52e430, kHeroKnob = 0x403220;
constexpr uistand::GogAddr kTownKnob = 0x403280, kNextHero = 0x4baa40, kSleepImage = 0x403cc0, kAdvOptions = 0x41ab00;
constexpr uistand::GogAddr kSysOptions = 0x41ac00, kTrimSounds = 0x41a1e0, kOverview = 0x51e8d0, kDemobilize = 0x417680;
constexpr uistand::GogAddr kTownView = 0x5be210, kRedraw = 0x417420, kFadeScreen = 0x602c50, kCastSpell = 0x41c2f0;
constexpr uistand::GogAddr kElevationImage = 0x403c40, kQuickInfo = 0x4137c0, kHeroQuick = 0x416590, kGarrisonQuick = 0x416f80;
constexpr uistand::GogAddr kTownQuick = 0x4167a0, kMonsterQuick = 0x417150, kUpdateRadar = 0x412c40, kGetEvent = 0x4ec590;
// Globals.
constexpr uistand::GogAddr kGame = 0x6994e8, kGameOver = 0x6972b8, kGameCommand = 0x6976d8, kForceSwitchMusic = 0x699544;
constexpr uistand::GogAddr kNoSound = 0x699290, kMusicVolume = 0x698760, kGoSolo = 0x691209, kSoloPos = 0x69120c;
constexpr uistand::GogAddr kNetLocalGamePos = 0x69cca8, kDebugLevel = 0x6989c8, kAiHeroMoveActive = 0x69ccd4;
constexpr uistand::GogAddr kLowMemory = 0x699560, kShowRouteOption = 0x698774, kMoveReminder = 0x698778;
constexpr uistand::GogAddr kCurWatchPlayer = 0x69778c, kForegroundApp = 0x6783d0, kGeneralText = 0x6a5d5c;
constexpr uistand::GogAddr kSearchArray = 0x699284, kMouseManager = 0x699260, kOverviewAction = 0x6985c0;
constexpr uistand::GogAddr kOverviewTown = 0x69873c, kTerrainMusic = 0x678330, kTileVision = 0x6989f8;
// Game object offsets.
constexpr uint32_t kHeroes = 0x21620, kHeroSize = 0x492, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614;
constexpr uint32_t kTownSize = 0x168, kTutorial = 0x1f69d, kTeams = 0x1f879, kLevels = 0x1fc48;
constexpr size_t kPathRecord = 0x1e, kCellSize = 0x26;
}  // namespace am

using uistand::At;
uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}
template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

// The script both sides answer the game's queries from (the same draws in the same order).
struct Script {
    std::mt19937 r;
    int Between(int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
};
Script g_script;
std::vector<std::string> g_log;
uint32_t g_time = 0;
int g_mouseX = 0, g_mouseY = 0;
std::vector<std::array<int32_t, 8>> g_events;  // getEvent's messages (raw 32 bytes)
size_t g_eventAt = 0;
std::vector<int32_t> g_mapCells;  // the cells moveHero / doAdvCommand may return
int32_t g_dialogAnswers[3] = {0x7805, 0x7806, 0x6f};

void Log(const char* name, std::initializer_list<int64_t> args = {}) {
    std::string s = name;
    for (int64_t a : args) s += " " + std::to_string(a);
    g_log.push_back(s);
}
void LogText(const char* name, const char* text, int type) {
    g_log.push_back(std::string(name) + " '" + (text ? text : "(null)") + "' " + std::to_string(type));
}

uint32_t PointMask(uint32_t p) { return p & kPointMask; }  // x, y, z (the other bits are a stack local's)

// What the scripted queries answer.
int32_t ScriptCell() { return g_mapCells.empty() || g_script.Between(0, 2) ? -1 : g_mapCells[g_script.r() % g_mapCells.size()]; }
uint32_t ScriptPoint() { return MakePoint(g_script.Between(-1, 40), g_script.Between(-1, 40), g_script.Between(0, 1)); }
int32_t DialogAnswer() { return g_dialogAnswers[g_script.Between(0, 2)]; }

// --- the image's side ---
uint8_t* g_game = nullptr;
uint8_t* g_adv = nullptr;
uint8_t* g_wm = nullptr;
uint8_t* CellsBase() { return reinterpret_cast<uint8_t*>(uintptr_t(Get32(reinterpret_cast<uint8_t*>(uintptr_t(Get32(g_adv + 0x5c))) + 0xd0))); }
int64_t CellIndexOf(const void* c) { return c ? (int64_t(uintptr_t(c)) - int64_t(uintptr_t(CellsBase()))) / int64_t(am::kCellSize) : -1; }
void* CellPtr(int32_t i) { return i < 0 ? nullptr : CellsBase() + size_t(i) * am::kCellSize; }
int64_t HeroIndexOf(const void* h) { return h ? (int64_t(uintptr_t(h)) - int64_t(uintptr_t(g_game + am::kHeroes))) / am::kHeroSize : -1; }
int64_t PlayerIndexOf(const void* p) { return (int64_t(uintptr_t(p)) - int64_t(uintptr_t(g_game + am::kPlayers))) / am::kPlayerSize; }
int64_t TownIndexOf(const void* t) {
    return t ? (int64_t(uintptr_t(t)) - int64_t(Get32(g_game + am::kTowns))) / am::kTownSize : -1;
}
void SetDialogReturn(int32_t v) { std::memcpy(g_wm + 0x38, &v, 4); }

bool g_turnExpired = false;
uint8_t __fastcall RIsExpired(void*, void*) { return g_turnExpired; }
void __fastcall RDialogTimeOut(const char* text, int type, int, int, int, int, int, int, int, int, int, int) {
    LogText("dialogTimeOut", text, type);
}
void __fastcall RClearDuration(void*, void*) { Log("clearDuration"); }
void __fastcall RNextPlayer(void*, void*) { Log("nextPlayer"); }
void __fastcall RCheckScreenScroll(void*, void*) { Log("checkScreenScroll"); }
uint32_t __stdcall RTime() {
    Log("time");
    return g_time += 37;
}
void __fastcall RSwitchMusic(void*, void*, int m) { Log("switchAmbientMusic", {m}); }
void __fastcall REnvOrigin(void*, void*, uint32_t p, int reset) { Log("setEnvironmentOrigin", {PointMask(p), reset}); }
uint8_t __fastcall RRightSelect(void*, void*, const int32_t* msg) {
    const int v = g_script.Between(0, 1);
    Log("processRightSelect", {msg[2], v});
    return uint8_t(v);
}
int __fastcall RProcessHover(void*, void*, int x, int y) {
    const int v = g_script.Between(0, 2);
    Log("processHover", {x, y, v});
    return v;
}
void __fastcall RDoAI(void*, void*, int p) { Log("doAI", {p}); }
void __fastcall RDoEvent(void*, void*, void* cell, uint32_t p) { Log("doEvent", {CellIndexOf(cell), PointMask(p)}); }
int __fastcall RWmBroadcast(void*, void*, int m, int c, int id, int f) {
    Log("broadcast", {m, c, id, f});
    return 0;
}
void __fastcall RCompleteDraw(void*, void*, int x, int y, int z, int force, int bv) {
    Log("completeDraw", {x, y, z, force & 0xff, bv & 0xff});
}
void __fastcall RWmUpdateScreen(void*, void*, int x, int y, int w, int h) { Log("wmUpdateScreen", {x, y, w, h}); }
void __stdcall RProcessMessage() { Log("process1WindowsMessage"); }
void __fastcall RSetHeroContext(void*, void*, int h, int inMove, int waiting, int draw) {
    Log("setHeroContext", {h, inMove, waiting & 0xff, draw & 0xff});
}
void __fastcall RSetTownContext(void*, void*, int t, int waiting, int update) {
    Log("setTownContext", {t, waiting & 0xff, update & 0xff});
}
void __fastcall RScreenScroll(void*, void*, int dir, int change) { Log("screenScroll", {dir, change}); }
int __fastcall RValidMove(void*, void*, const void* hero, int dir, int withEvent, int normal) {
    const int v = g_script.Between(0, 1);
    Log("validMove", {HeroIndexOf(hero), dir, withEvent, normal, v});
    return v;
}
void __fastcall RHidePointer(void*, void*) { Log("hidePointer"); }
void* __fastcall RMoveHero(void*, void*, int dir, int standEnd, uint32_t* trigger, int*, int, int*, int) {
    const int32_t cell = ScriptCell();
    const uint32_t t = ScriptPoint();
    Log("moveHero", {dir, standEnd & 0xff, cell, t});
    *trigger = t;
    return CellPtr(cell);
}
void __fastcall RUpdateHeroLocator(void*, void*, int a, int b, int c) { Log("updateHeroLocator", {a, b & 0xff, c & 0xff}); }
void __fastcall RShowPointer(void*, void*, int f) { Log("showPointer", {f & 0xff}); }
void __fastcall RStopCursor(void*, void*, int s) { Log("stopCursor", {s & 0xff}); }
void __fastcall RMouseCoords(void*, void*, int* x, int* y) {
    Log("mouseCoords");
    *x = g_mouseX;
    *y = g_mouseY;
}
void __fastcall RUpdBottomView(void*, void*, int a, int b, int c) { Log("updBottomView", {a & 0xff, b & 0xff, c & 0xff}); }
uint8_t __fastcall RIsMobile(const void* hero, void*) {
    const int v = g_script.Between(0, 1);
    Log("isMobile", {HeroIndexOf(hero), v});
    return uint8_t(v);
}
void __fastcall RShowRoute(void*, void*, int a, int b, int c) { Log("showRoute", {a, b, c}); }
void __fastcall RUpdateHeroLocators(void*, void*, int a, int b, int c) {
    Log("updateHeroLocators", {a, b & 0xff, c & 0xff});
}
uint8_t __fastcall RHasMobileHero(const void* player, void*) {
    const int v = g_script.Between(0, 1);
    Log("hasMobileHero", {PlayerIndexOf(player), v});
    return uint8_t(v);
}
int __fastcall RClearStatus(void*, void*, int id, int st) {
    Log("widgetClearStatus", {id, st});
    return 0;
}
int __fastcall RSetStatus(void*, void*, int id, int st) {
    Log("widgetSetStatus", {id, st});
    return 0;
}
int __fastcall RProcessSearch(void*, void*, int x, int y, int z) {
    Log("processSearch", {x, y, z});
    return 0;
}
void __fastcall RViewPuzzle(void*, void*) { Log("viewPuzzle"); }
void __fastcall RViewWorld(void*, void*, int a, int b) { Log("viewWorld", {a, b}); }
uint8_t __fastcall RIsMultiplayer(void*, void*) {
    const int v = g_script.Between(0, 3) == 0;
    Log("isMultiplayer", {v});
    return uint8_t(v);
}
void __fastcall RNormalDialog(const char* text, int type, int, int, int, int, int, int, int, int, int, int) {
    const int32_t v = DialogAnswer();
    LogText("normalDialog", text, type);
    g_log.back() += " -> " + std::to_string(v);
    SetDialogReturn(v);
}
void __cdecl RVideoPause() { Log("videoPause"); }
void __cdecl RVideoResume() { Log("videoResume"); }
uint8_t __fastcall RSaveGame(int win) {
    Log("saveGame", {win & 0xff});
    return 0;
}
void __fastcall RSetPointer(void*, void*, int f, int set) { Log("setPointer", {f, set}); }
void __fastcall RScenInfo(void*, void*) {
    const int32_t v = DialogAnswer();
    Log("showScenInfo", {v});
    SetDialogReturn(v);
}
int __fastcall RNextTown(const void* player, void*) {
    const int v = g_script.Between(-1, 3);
    Log("nextTown", {PlayerIndexOf(player), v});
    return v;
}
int __fastcall RNextHero(const void* player, void*) {
    const int v = g_script.Between(-1, 3);
    Log("nextHero", {PlayerIndexOf(player), v});
    return v;
}
void* __fastcall RDoAdvCommand(void*, void*, uint32_t* trigger) {
    const int32_t cell = ScriptCell();
    const uint32_t t = ScriptPoint();
    Log("doAdvCommand", {int32_t(Get32(g_adv + 0x40)), cell, t});
    *trigger = t;
    return CellPtr(cell);
}
void __fastcall RQuestLog(int player) { Log("doQuestLog", {player}); }
void __fastcall RHeroKnob(void*, void*, int up) { Log("doHeroKnob", {up & 0xff}); }
void __fastcall RTownKnob(void*, void*, int up) { Log("doTownKnob", {up & 0xff}); }
void __fastcall RSleepImage(void*, void*, int i) { Log("setSleepImage", {i}); }
void __fastcall RAdvOptions(void*, void*) {
    const int32_t v = DialogAnswer();
    Log("doAdventureOptions", {v});
    SetDialogReturn(v);
}
uint8_t __fastcall RSysOptions(void*, void*) {
    const int v = g_script.Between(0, 1);
    Log("doSystemOptions", {v});
    return uint8_t(v);
}
void __fastcall RTrimSounds(void*, void*, int m) { Log("trimLoopingSounds", {m}); }
void __fastcall ROverview(void*, void*) {
    const int32_t action = g_script.Between(0, 2), town = g_script.Between(-1, 2);
    Log("overview", {action, town});
    At<int32_t>(am::kOverviewAction) = action;
    At<int32_t>(am::kOverviewTown) = town;
}
void __fastcall RDemobilize(void*, void*, int w, int d) { Log("demobilizeCurrHero", {w & 0xff, d & 0xff}); }
void __fastcall RTownView(const void* town, void*, int faded) { Log("townView", {TownIndexOf(town), faded}); }
void __fastcall RRedraw(void*, void*, int a, int b) { Log("redrawAdvScreen", {a & 0xff, b & 0xff}); }
void __fastcall RFadeScreen(void*, void*, int a, int b, int c) { Log("fadeScreen", {a, b, c & 0xff}); }
void __fastcall RCastSpell(void*, void*) { Log("checkCastSpell"); }
uint8_t __fastcall RElevationImage(void*, void*, int level) {
    Log("setElevationToggleImage", {level});
    return 0;
}
// HD's own calls: the bottom panel drawn anew, and the keys it asks Windows for (the message's here).
void __fastcall RHdDrawPanel(void*, void*, int) { Log("hdDrawPanel"); }
// What the keys of HD.SoD and HD.Suits open (the call 0x4089dc); each is compared by a test of its own.
void __cdecl RHdGuild() { Log("hdThievesGuild"); }
void __stdcall RHdMarket(void*) { Log("hdMarketplace"); }
void __stdcall RHdMenu(int x, int y) { Log("hdMenu", {x, y}); }
void __stdcall RHdWear(int suit, const uint8_t* hero, int others) {
    Log("hdWearSuit", {int((hero - (g_game + am::kHeroes)) / ptrdiff_t(am::kHeroSize)), suit, others == 0});
}
void __fastcall RHdHeroPanel(void*, void*, int) {}  // updBottomViewHero: a part of the host's HdWearSuit
void __cdecl RHdClick() {}                          // so is the click
int g_hdQualifier = 0;
int __cdecl RHdKeyDown(int vk) {
    const int mask = vk == VK_LSHIFT ? h3::ui::kModShift : vk == VK_LCONTROL ? h3::ui::kModControl : h3::ui::kModAlt;
    return (g_hdQualifier & mask) != 0;
}
void __fastcall RQuickInfo(void*, void*, int x, int y, int z) { Log("quickInfo", {x, y, z}); }
void __fastcall RHeroQuick(void*, void*, int h, int x, int y, int s) { Log("heroQuickView", {h, x, y, s & 0xff}); }
void __fastcall RGarrisonQuick(void*, void*, int i, int x, int y) { Log("garrisonQuickView", {i, x, y}); }
void __fastcall RTownQuick(void*, void*, int t, int x, int y, int s) { Log("townQuickView", {t, x, y, s & 0xff}); }
void __fastcall RMonsterQuick(void*, void*, const void* cell, int x, int y) {
    Log("monsterQuickView", {CellIndexOf(cell), x, y});
}
void __fastcall RUpdateRadar(void*, void*, uint32_t p, int a, int b, int c, int d, int e) {
    Log("updateRadar", {PointMask(p), a & 0xff, b & 0xff, c & 0xff, d & 0xff, e & 0xff});
}
int32_t* __fastcall RGetEvent(void*, void*, int32_t* out) {
    std::array<int32_t, 8> e{};
    if (g_eventAt < g_events.size()) e = g_events[g_eventAt++];
    else e[0] = 0x10;  // the drag ends
    Log("getEvent", {e[0]});
    std::memcpy(out, e.data(), 32);
    return out;
}
void __fastcall RMouseMain(void*, void*, const int32_t* msg) { Log("mouseMain", {msg[0], msg[1], msg[2]}); }
uint32_t g_mouseVtable[8];
// A network message handler's stand-in (advManager +0x38, coverage round 22): main calls its second virtual
// function, checkHandleNet(0, 0).
void __fastcall RCheckHandleNet(void*, void*, int, int) { Log("checkHandleNet"); }
uint32_t g_netHandlerVtable[8];
uint8_t g_netHandlerFake[0x20];
alignas(4) uint8_t g_mouseFake[0x80];
alignas(4) uint8_t g_searchFake[0x70];
alignas(4) uint8_t g_chatEdit[0x80];
alignas(4) uint8_t g_generalFake[0x40];
std::vector<const char*> g_generalLines;

// --- the port's side ---
class TestHost : public AdvInputHost {
public:
    std::vector<uint8_t>* pathCells = nullptr;
    int mapWidth = 0, mapHeight = 0;
    bool IsMultiplayer() override {
        const int v = g_script.Between(0, 3) == 0;
        Log("isMultiplayer", {v});
        return v;
    }
    bool HasMobileHero(int32_t player) override {
        const int v = g_script.Between(0, 1);
        Log("hasMobileHero", {player, v});
        return v;
    }
    int32_t NextHero(int32_t player) override {
        const int v = g_script.Between(-1, 3);
        Log("nextHero", {player, v});
        return v;
    }
    int32_t NextTown(int32_t player) override {
        const int v = g_script.Between(-1, 3);
        Log("nextTown", {player, v});
        return v;
    }
    bool IsMobile(int32_t hero) override {
        const int v = g_script.Between(0, 1);
        Log("isMobile", {hero, v});
        return v;
    }
    int ValidMove(int32_t hero, int32_t dir) override {
        const int v = g_script.Between(0, 1);
        Log("validMove", {hero, dir, 0, 1, v});
        return v;
    }
    bool PathVisited(uint32_t p) override {
        const size_t i = (size_t(PointZ(p)) * 2 * size_t(mapHeight) + size_t(PointY(p))) * size_t(mapWidth) + size_t(PointX(p));
        return ((*pathCells)[i * am::kPathRecord + 4] & 1) != 0;
    }
    bool HasSearchArray() override { return true; }
    void TurnExpiredDialog(const char* text) override { LogText("dialogTimeOut", text, 1); }
    void ClearTurnDuration() override { Log("clearDuration"); }
    void NextPlayer() override { Log("nextPlayer"); }
    void CheckHandleNet() override { Log("checkHandleNet"); }
    void DoAI(int32_t p) override { Log("doAI", {p}); }
    void CheckScreenScroll() override { Log("checkScreenScroll"); }
    void SwitchAmbientMusic(int32_t m) override { Log("switchAmbientMusic", {m}); }
    void SetEnvironmentOrigin(uint32_t p, int32_t reset) override { Log("setEnvironmentOrigin", {PointMask(p), reset}); }
    uint32_t Time() override {
        Log("time");
        return g_time += 37;
    }
    void CompleteDraw(int x, int y, int z, bool force, bool bv) override { Log("completeDraw", {x, y, z, force, bv}); }
    void WmUpdateScreen(int x, int y, int w, int h) override { Log("wmUpdateScreen", {x, y, w, h}); }
    void ProcessMessage() override { Log("process1WindowsMessage"); }
    void HdDrawPanel() override { Log("hdDrawPanel"); }
    void HdThievesGuild() override { Log("hdThievesGuild"); }
    void HdMarketplace() override { Log("hdMarketplace"); }
    void HdMenu(int x, int y) override { Log("hdMenu", {x, y}); }
    void HdWearSuit(int32_t hero, int suit, bool keepOthers) override {
        Log("hdWearSuit", {hero, suit, keepOthers});
        HdDrawPanel();
    }
    void Broadcast(int m, int c, int id, int f) override { Log("broadcast", {m, c, id, f}); }
    void WidgetSetStatus(int id, int st) override { Log("widgetSetStatus", {id, st}); }
    void WidgetClearStatus(int id, int st) override { Log("widgetClearStatus", {id, st}); }
    void UpdateRadar(uint32_t p, int a, int b, int c, int d, int e) override {
        Log("updateRadar", {PointMask(p), a, b, c, d, e});
    }
    void RedrawAdvScreen(int a, int b) override { Log("redrawAdvScreen", {a, b}); }
    void FadeScreen(int a, int b, int c) override { Log("fadeScreen", {a, b, c}); }
    void UpdBottomView(int a, int b, int c) override { Log("updBottomView", {a, b, c}); }
    void UpdateHeroLocator(int a, int b, int c) override { Log("updateHeroLocator", {a, b, c}); }
    void UpdateHeroLocators(int a, int b, int c) override { Log("updateHeroLocators", {a, b, c}); }
    void SetSleepImage(int i) override { Log("setSleepImage", {i}); }
    void SetElevationToggleImage(int l) override { Log("setElevationToggleImage", {l}); }
    void DoHeroKnob(bool up) override { Log("doHeroKnob", {up}); }
    void DoTownKnob(bool up) override { Log("doTownKnob", {up}); }
    bool ProcessRightSelect(const h3::ui::Message& msg) override {
        const int v = g_script.Between(0, 1);
        Log("processRightSelect", {msg.codeY, v});
        return v;
    }
    int ProcessHover(int x, int y) override {
        const int v = g_script.Between(0, 2);
        Log("processHover", {x, y, v});
        return v;
    }
    void MouseCoords(int& x, int& y) override {
        Log("mouseCoords");
        x = g_mouseX;
        y = g_mouseY;
    }
    void HidePointer() override { Log("hidePointer"); }
    void ShowPointer(int f) override { Log("showPointer", {f}); }
    void SetPointer(int f, int set) override { Log("setPointer", {f, set}); }
    void MouseMain(const h3::ui::Message& m) override { Log("mouseMain", {m.id, m.codeX, m.codeY}); }
    h3::ui::Message GetEvent() override {
        std::array<int32_t, 8> e{};
        if (g_eventAt < g_events.size()) e = g_events[g_eventAt++];
        else e[0] = 0x10;
        Log("getEvent", {e[0]});
        h3::ui::Message m;
        m.id = e[0], m.codeX = e[1], m.codeY = e[2], m.qualifier = e[3], m.mouseX = e[4], m.mouseY = e[5];
        m.extra = e[6];
        return m;
    }
    int32_t NormalDialog(const char* text, int type) override {
        const int32_t v = DialogAnswer();
        LogText("normalDialog", text, type);
        g_log.back() += " -> " + std::to_string(v);
        return v;
    }
    void VideoPause() override { Log("videoPause"); }
    void VideoResume() override { Log("videoResume"); }
    void SetHeroContext(int32_t h, int32_t inMove, bool waiting, bool draw) override {
        Log("setHeroContext", {h, inMove, waiting, draw});
    }
    void SetTownContext(int32_t t, bool waiting, bool update) override { Log("setTownContext", {t, waiting, update}); }
    AdvInputState* state = nullptr;
    int32_t DoAdvCommand(uint32_t& trigger) override {
        const int32_t cell = ScriptCell();
        const uint32_t t = ScriptPoint();
        Log("doAdvCommand", {state->advCommand, cell, t});
        trigger = t;
        return cell;
    }
    void DoEvent(int32_t cell, uint32_t p) override { Log("doEvent", {cell, PointMask(p)}); }
    void ShowRoute(int a, int b, int c) override { Log("showRoute", {a, b, c}); }
    void StopCursor(bool s) override { Log("stopCursor", {s}); }
    void DemobilizeCurrHero(bool w, bool d) override { Log("demobilizeCurrHero", {w, d}); }
    void ScreenScroll(int dir, int change) override { Log("screenScroll", {dir, change}); }
    int32_t MoveHero(int32_t dir, bool standEnd, uint32_t& trigger) override {
        const int32_t cell = ScriptCell();
        const uint32_t t = ScriptPoint();
        Log("moveHero", {dir, standEnd, cell, t});
        trigger = t;
        return cell;
    }
    void ProcessSearch(int x, int y, int z) override { Log("processSearch", {x, y, z}); }
    void ViewPuzzle() override { Log("viewPuzzle"); }
    void ViewWorld(int a, int b) override { Log("viewWorld", {a, b}); }
    void SaveGame(bool win) override { Log("saveGame", {win}); }
    int32_t ShowScenInfo() override {
        const int32_t v = DialogAnswer();
        Log("showScenInfo", {v});
        return v;
    }
    void QuestLog(int32_t p) override { Log("doQuestLog", {p}); }
    int32_t AdventureOptions() override {
        const int32_t v = DialogAnswer();
        Log("doAdventureOptions", {v});
        return v;
    }
    bool SystemOptions() override {
        const int v = g_script.Between(0, 1);
        Log("doSystemOptions", {v});
        return v;
    }
    void TrimLoopingSounds(int m) override { Log("trimLoopingSounds", {m}); }
    void Overview(int32_t& action, int32_t& town) override {
        action = g_script.Between(0, 2);
        town = g_script.Between(-1, 2);
        Log("overview", {action, town});
    }
    void ViewTown(int32_t t, int faded) override { Log("townView", {t, faded}); }
    void CheckCastSpell() override { Log("checkCastSpell"); }
    void QuickInfo(int x, int y, int z) override { Log("quickInfo", {x, y, z}); }
    void HeroQuickView(int32_t h, int x, int y, bool s) override { Log("heroQuickView", {h, x, y, s}); }
    void TownQuickView(int32_t t, int x, int y, bool s) override { Log("townQuickView", {t, x, y, s}); }
    void GarrisonQuickView(int32_t i, int x, int y) override { Log("garrisonQuickView", {i, x, y}); }
    void MonsterQuickView(int32_t cell, int x, int y) override { Log("monsterQuickView", {cell, x, y}); }
};

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// A random message the adventure screen may get.
std::array<int32_t, 8> RandomMessage(std::mt19937& r) {
    std::array<int32_t, 8> m{};
    static const int keys[] = {0x01, 0x14, 0x17, 0x19, 0x1c, 0x1f, 0x20, 0x26, 0x2f, 0x31, 0x39, 0x47, 0x48, 0x49,
                               0x4b, 0x4d, 0x4f, 0x50, 0x51, 0x12, 0x23, 0x02};
    static const int ids[] = {0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 17, 19, 30, 31, 32, 34, 36, 37, 39,
                              41, 43, 2, 20, 38, 200, 2000, 2100, 2200, 1999};
    static const int quals[] = {0, 0, 0, 4, 8, 0x200, 0x200, 1};
    const int kind = Between(r, 0, 9);
    m[3] = quals[r() % 8];
    m[4] = Between(r, 600, 790);
    m[5] = Between(r, 0, 190);
    if (r() % 3 == 0) {
        m[4] = Between(r, 0, 599);
        m[5] = Between(r, 0, 599);
    }
    if (kind == 0) {
        m[0] = 0;
    } else if (kind <= 3) {
        m[0] = 1;
        m[1] = keys[r() % (sizeof keys / sizeof keys[0])];
    } else if (kind == 4) {
        m[0] = 4;
    } else if (kind == 9) {
        m[0] = r() % 2 ? 8 : 0x40;
    } else {
        m[0] = 0x200;
        static const int codes[] = {12, 12, 13, 13, 14, 10};
        m[1] = codes[r() % 6];
        m[2] = ids[r() % (sizeof ids / sizeof ids[0])];
        if (r() % 3 == 0) {  // the map (a click or a right click)
            m[1] = r() % 3 ? 12 : 14;
            m[2] = r() % 4 ? 0 : 37;
        } else if (r() % 8 == 0) {  // the radar
            m[1] = 12;
            m[2] = 1;
        }
    }
    return m;
}

}  // namespace

TEST(Diff_AdvManagerInput) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    const std::string gameDir = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = test::Sample(h3mtest::MapFiles(gameDir), 4);
    if (maps.empty()) SKIP("no maps");
    nmtest::Stand s;
    if (!s.ok) SKIP("no game data");
    nmtest::Session session(s);
    advstand::Stand as(s);
    if (!as.Ok()) {
        test::Fail(__FILE__, __LINE__, "the view's DEFs or the stand");
        return;
    }
    if (!h3::mod::Current().hd.extAdvMgr) h3::ui::SetLongLists(false);  // HD's surface with the original's lists
    // genrltxt.txt as the image's g_generalText (a stand-in object: +0x20 the lines).
    const h3::res::TextFile* general = s.db.texts.File(h3::game::TextFileId::General).res
                                           ? &s.db.texts.File(h3::game::TextFileId::General).res->text
                                           : nullptr;
    if (!general) {
        test::Fail(__FILE__, __LINE__, "genrltxt.txt");
        return;
    }
    std::vector<std::string> generalLines;
    for (size_t i = 0; i < general->Count(); ++i) generalLines.push_back(general->Line(i));
    for (const std::string& l : generalLines) g_generalLines.push_back(l.c_str());
    nmtest::Put32(g_generalFake + 0x20, uint32_t(uintptr_t(g_generalLines.data())));

    // An option run on the HD stand: our options must not ask the image's isMultiplayer, which this test records.
    // SoD_SP's own keys ask it too: the image has its hook on the keys replaced (HdAdv_* compare them).
    const auto probe = h3::mod::MultiplayerProbe();
    const h3::mod::Options optionsOfRun = h3::mod::Current();
    h3::mod::MultiplayerProbe() = nullptr;
    std::vector<std::unique_ptr<advstand::SavedGlobal>> saved;
    for (uint32_t a : {am::kGameOver, am::kGameCommand, am::kForceSwitchMusic, am::kNoSound, am::kMusicVolume,
                       am::kSoloPos, am::kNetLocalGamePos, am::kDebugLevel, am::kAiHeroMoveActive, am::kLowMemory,
                       am::kShowRouteOption, am::kMoveReminder, am::kCurWatchPlayer, am::kGeneralText, am::kSearchArray,
                       am::kMouseManager, am::kOverviewAction, am::kOverviewTown})
        saved.push_back(std::make_unique<advstand::SavedGlobal>(a, 4));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(am::kGoSolo, 1));
    saved.push_back(std::make_unique<advstand::SavedGlobal>(am::kForegroundApp, 1));
    const uint32_t imageSearch = At<uint32_t>(am::kSearchArray), imageMouse = At<uint32_t>(am::kMouseManager);

    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    auto jump = [&](uint32_t at, auto* to) {
        patches.push_back(std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, reinterpret_cast<const void*>(to))));
    };
    auto trap = [&] {
        jump(am::kIsExpired, &RIsExpired);
        jump(am::kDialogTimeOut, &RDialogTimeOut);
        jump(am::kClearDuration, &RClearDuration);
        jump(am::kNextPlayer, &RNextPlayer);
        jump(am::kCheckScreenScroll, &RCheckScreenScroll);
        jump(am::kTime, &RTime);
        jump(am::kSwitchMusic, &RSwitchMusic);
        jump(am::kEnvOrigin, &REnvOrigin);
        jump(am::kRightSelect, &RRightSelect);
        jump(am::kProcessHover, &RProcessHover);
        jump(am::kDoAI, &RDoAI);
        jump(am::kDoEvent, &RDoEvent);
        jump(am::kWmBroadcast, &RWmBroadcast);
        jump(am::kCompleteDraw, &RCompleteDraw);
        jump(am::kWmUpdateScreen, &RWmUpdateScreen);
        jump(am::kProcessMessage, &RProcessMessage);
        jump(am::kSetHeroContext, &RSetHeroContext);
        jump(am::kSetTownContext, &RSetTownContext);
        jump(am::kScreenScroll, &RScreenScroll);
        jump(am::kValidMove, &RValidMove);
        jump(am::kHidePointer, &RHidePointer);
        jump(am::kMoveHero, &RMoveHero);
        jump(am::kUpdateHeroLocator, &RUpdateHeroLocator);
        jump(am::kShowPointer, &RShowPointer);
        jump(am::kStopCursor, &RStopCursor);
        jump(am::kMouseCoords, &RMouseCoords);
        jump(am::kUpdBottomView, &RUpdBottomView);
        jump(am::kIsMobile, &RIsMobile);
        jump(am::kShowRoute, &RShowRoute);
        jump(am::kUpdateHeroLocators, &RUpdateHeroLocators);
        jump(am::kHasMobileHero, &RHasMobileHero);
        jump(am::kClearStatus, &RClearStatus);
        jump(am::kSetStatus, &RSetStatus);
        jump(am::kProcessSearch, &RProcessSearch);
        jump(am::kViewPuzzle, &RViewPuzzle);
        jump(am::kViewWorld, &RViewWorld);
        jump(am::kIsMultiplayer, &RIsMultiplayer);
        jump(am::kNormalDialog, &RNormalDialog);
        jump(am::kVideoPause, &RVideoPause);
        jump(am::kVideoResume, &RVideoResume);
        jump(am::kSaveGame, &RSaveGame);
        jump(am::kSetPointer, &RSetPointer);
        jump(am::kScenInfo, &RScenInfo);
        jump(am::kNextTown, &RNextTown);
        jump(am::kDoAdvCommand, &RDoAdvCommand);
        jump(am::kQuestLog, &RQuestLog);
        jump(am::kHeroKnob, &RHeroKnob);
        jump(am::kTownKnob, &RTownKnob);
        jump(am::kNextHero, &RNextHero);
        jump(am::kSleepImage, &RSleepImage);
        jump(am::kAdvOptions, &RAdvOptions);
        jump(am::kSysOptions, &RSysOptions);
        jump(am::kTrimSounds, &RTrimSounds);
        jump(am::kOverview, &ROverview);
        jump(am::kDemobilize, &RDemobilize);
        jump(am::kTownView, &RTownView);
        jump(am::kRedraw, &RRedraw);
        jump(am::kFadeScreen, &RFadeScreen);
        jump(am::kCastSpell, &RCastSpell);
        jump(am::kElevationImage, &RElevationImage);
        jump(am::kQuickInfo, &RQuickInfo);
        jump(am::kHeroQuick, &RHeroQuick);
        jump(am::kGarrisonQuick, &RGarrisonQuick);
        jump(am::kTownQuick, &RTownQuick);
        jump(am::kMonsterQuick, &RMonsterQuick);
        jump(am::kUpdateRadar, &RUpdateRadar);
        jump(am::kGetEvent, &RGetEvent);
        if (ref::CurrentBuild() == ref::Build::Eng) {
            constexpr uint32_t kDrawPanel = 0x402bc0, kHdKeyDownRva = 0x4eb0;  // ENG; in HD_SOD.dll
            jump(kDrawPanel, &RHdDrawPanel);
            if (const uint32_t hd = uint32_t(reinterpret_cast<uintptr_t>(GetModuleHandleA("HD_SOD.dll")))) {
                DWORD protection = 0;
                VirtualProtect(reinterpret_cast<void*>(uintptr_t(hd + kHdKeyDownRva)), 16, PAGE_EXECUTE_READWRITE, &protection);
                jump(hd + kHdKeyDownRva, &RHdKeyDown);
                constexpr uint32_t kGuildRva = 0xcab00, kMarketRva = 0xca980, kMenuRva = 0x1b490, kWearRva = 0xafcd0,
                                   kClickRva = 0x5a30;
                const std::pair<uint32_t, const void*> keys[] = {
                    {kGuildRva, reinterpret_cast<const void*>(&RHdGuild)}, {kMarketRva, reinterpret_cast<const void*>(&RHdMarket)},
                    {kMenuRva, reinterpret_cast<const void*>(&RHdMenu)},   {kWearRva, reinterpret_cast<const void*>(&RHdWear)},
                    {kClickRva, reinterpret_cast<const void*>(&RHdClick)}};
                for (const auto& [rva, to] : keys) {
                    VirtualProtect(reinterpret_cast<void*>(uintptr_t(hd + rva)), 16, PAGE_EXECUTE_READWRITE, &protection);
                    patches.push_back(std::make_unique<uistand::BytePatch>(hd + rva, uistand::Jump(hd + rva, to)));
                }
                constexpr uint32_t kUpdBottomViewHero = 0x4163b0;  // ENG
                jump(kUpdBottomViewHero, &RHdHeroPanel);
            }
        }
    };
    for (uint32_t& e : g_mouseVtable) e = uint32_t(uintptr_t(&RMouseMain));
    for (uint32_t& e : g_netHandlerVtable) e = uint32_t(uintptr_t(&RCheckHandleNet));
    nmtest::Put32(g_netHandlerFake, uint32_t(uintptr_t(g_netHandlerVtable)));
    nmtest::Put32(g_mouseFake, uint32_t(uintptr_t(g_mouseVtable)));
    nmtest::Put32(as.refAdvWindow + 0x58, uint32_t(uintptr_t(g_chatEdit)));

    const h3::ui::ScreenLayout& lay = as.world.layout;
    uint8_t* g = s.ls->g;
    g_game = g;
    g_adv = s.adv.data();
    g_wm = as.refWm;
    const uint8_t* terrainMusic = reinterpret_cast<const uint8_t*>(uintptr_t(am::kTerrainMusic));
    h3::map::NewMapGame game;
    std::map<std::string, int> counts, calls;
    int bad = 0, mapsRun = 0, cases = 0, teamsDiffer = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && bad < 10; ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::string name = maps[mi].filename().string();
        if (const char* only = std::getenv("H3_NEWMAP_ONLY"); only && name.find(only) == std::string::npos) continue;
        patches.clear();
        h3::mod::Current() = optionsOfRun;
        At<uint32_t>(am::kSearchArray) = imageSearch;
        At<uint32_t>(am::kMouseManager) = imageMouse;
        nmtest::MapRun run(s, session, game, mi, name, gz.Data());
        if (run.Run() != nmtest::MapRun::kRan || !run.Compare(false).empty()) {
            ++counts["maps skipped (newMap)"];
            continue;
        }
        ++mapsRun;
        h3::mod::Current().sodsp.loaded = false;
        as.BindMap(game);
        // playerData::nextTown on the image's own code (before the traps) against ours.
        {
            std::mt19937 rt(uint32_t(mi * 31 + 1));
            for (int k = 0; k < 40; ++k) {
                const int p = Between(rt, 0, 7), cur = Between(rt, 0, 7);
                uint8_t* curRec = nmtest::PlayerAt(g, cur);
                const int8_t savedTown = int8_t(curRec[0x3f]);
                const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                int8_t town = int8_t(Between(rt, -1, 6));
                if (pt.count > 0 && rt() % 2) town = pt.towns[rt() % uint32_t(pt.count)];
                curRec[0x3f] = uint8_t(town);
                game.players[size_t(cur)].currentTown = town;
                const uint32_t savedCur = At<uint32_t>(advstand::g::kCurrentPlayer);
                At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(curRec));
                const int theirs = ref::CallThis<int>(am::kNextTown, static_cast<void*>(nmtest::PlayerAt(g, p)));
                const int ours = NextTown(game, p, cur);
                At<uint32_t>(advstand::g::kCurrentPlayer) = savedCur;
                curRec[0x3f] = uint8_t(savedTown);
                game.players[size_t(cur)].currentTown = savedTown;
                ++counts["nextTown"];
                if (theirs != ours) fail(name + ": nextTown " + std::to_string(theirs) + "/" + std::to_string(ours));
            }
        }
        trap();
        At<uint32_t>(am::kSearchArray) = uint32_t(uintptr_t(g_searchFake));
        At<uint32_t>(am::kMouseManager) = uint32_t(uintptr_t(g_mouseFake));
        At<uint32_t>(am::kGeneralText) = uint32_t(uintptr_t(g_generalFake));
        const int size = game.map.map.body.size;
        const int levels = game.map.map.body.underground ? 2 : 1;
        std::vector<uint8_t> pathCells(size_t(levels) * 2 * size_t(size) * size_t(size) * am::kPathRecord);
        nmtest::Put32(g_searchFake + 0x24, uint32_t(uintptr_t(pathCells.data())));
        std::mt19937 r(uint32_t(mi * 9157 + 3));
        g_mapCells.clear();
        for (int k = 0; k < 6; ++k) g_mapCells.push_back(int32_t(r() % game.map.map.body.cells.size()));
        // The cells of the objects the map click and right click tell apart.
        std::vector<uint32_t> objectCells;
        for (size_t i = 0; i < game.map.map.body.cells.size(); ++i) {
            const int32_t t = game.map.map.body.cells[i].objectType;
            if (t == 33 || t == 34 || t == 54 || t == 87 || t == 98 || (t != 0 && r() % 50 == 0)) {
                const int x = int(i % size_t(size)), y = int(i / size_t(size) % size_t(size)),
                          z = int(i / (size_t(size) * size_t(size)));
                objectCells.push_back(MakePoint(x, y, z));
            }
        }
        std::vector<int32_t> mapHeroes;
        for (const h3::game::HeroState& h : game.heroes)
            if (h.z >= 0 && h.owner >= 0 && h.owner < 8) mapHeroes.push_back(h.id);
        std::vector<size_t> heroCells;  // the hero cells (type 34) of the map, for the crash cases
        for (size_t i = 0; i < game.map.map.body.cells.size(); ++i)
            if (game.map.map.body.cells[i].objectType == 34) heroCells.push_back(i);
        AdvInputWorld w;
        w.game = &game;
        w.mapWidth = w.mapHeight = size;
        w.levels = g[am::kLevels] + 1;
        for (int p = 0; p < 8; ++p) {
            w.teams[size_t(p)] = int8_t(g[am::kTeams + p]);
            if (w.teams[size_t(p)] != int8_t(game.map.header.U8(0x0d + size_t(p)))) ++teamsDiffer;
        }
        w.terrainMusic = terrainMusic;
        w.general = g_generalLines.data();
        w.generalCount = g_generalLines.size();
        w.radar = {int16_t(630 + lay.dx), 26, 144, 144};
        std::mt19937 edgeR(uint32_t(mi * 2917 + 41));
        const int perMap = test::Full() ? 600 : 200;
        for (int k = 0; k < perMap && bad < 10; ++k) {
            const std::string where = name + " case " + std::to_string(k);
            // The players: the local one human and local (mostly), the current one the local one (mostly).
            const int local = Between(r, 0, 7);
            const int current = r() % 4 ? local : Between(r, 0, 7);
            std::array<std::array<uint8_t, 2>, 8> savedFlags{};
            std::array<std::pair<int32_t, int8_t>, 8> savedCurrent{};
            for (int p = 0; p < 8; ++p) {
                uint8_t* pr = nmtest::PlayerAt(g, p);
                savedFlags[size_t(p)] = {pr[0xe1], pr[0xe2]};
                savedCurrent[size_t(p)] = {int32_t(Get32(pr + 4)), int8_t(pr[0x3f])};
                const bool loc = p == local ? r() % 6 != 0 : r() % 4 == 0;
                const bool hum = p == local || p == current ? r() % 12 != 0 : r() % 3 == 0;
                pr[0xe1] = loc;
                pr[0xe2] = hum;
                w.isLocal[size_t(p)] = loc;
                game.players[size_t(p)].human = hum;
            }
            // The current heroes and towns of the two players.
            for (int p : {local, current}) {
                uint8_t* pr = nmtest::PlayerAt(g, p);
                h3::map::PlayerState& ps = game.players[size_t(p)];
                int32_t hero = -1;
                if (ps.heroCount > 0 && r() % 5 != 0) hero = ps.heroes[size_t(r() % uint32_t(ps.heroCount))];
                else if (!mapHeroes.empty() && r() % 3 == 0) hero = mapHeroes[r() % mapHeroes.size()];
                ps.currentHero = hero;
                nmtest::Put32(pr + 4, uint32_t(hero));
                const h3::map::PlayerTowns& pt = game.playerTowns[size_t(p)];
                int8_t town = -1;
                if (pt.count > 0 && r() % 3 == 0) town = pt.towns[size_t(r() % uint32_t(pt.count))];
                ps.currentTown = town;
                pr[0x3f] = uint8_t(town);
            }
            At<uint32_t>(advstand::g::kCurrentPlayer) = uint32_t(uintptr_t(nmtest::PlayerAt(g, current)));
            At<int32_t>(advstand::g::kLocalGamePos) = local;
            At<int32_t>(advstand::g::kNetProtocol) = 0;
            At<int32_t>(advstand::g::kRemoteOn) = 0;
            w.localPlayer = local;
            w.currentPlayer = current;
            // The heroes the handlers may change: their targets and sleep (saved to restore).
            struct HeroSave {
                int32_t id, destX, destY;
                int16_t destZ;
                uint8_t sleeping;
            };
            std::vector<HeroSave> heroSaves;
            for (int p : {local, current}) {
                const int32_t id = game.players[size_t(p)].currentHero;
                if (id < 0) continue;
                h3::game::HeroState& h = game.heroes[size_t(id)];
                heroSaves.push_back({id, h.destX, h.destY, h.destZ, h.isSleeping});
                if (r() % 2) {
                    h.destX = Between(r, -1, size - 1);
                    h.destY = Between(r, -1, size - 1);
                }
                h.isSleeping = uint8_t(r() % 4 == 0);
                uint8_t* ih = g + am::kHeroes + size_t(id) * am::kHeroSize;
                nmtest::Put32(ih + 0x35, uint32_t(h.destX));
                nmtest::Put32(ih + 0x39, uint32_t(h.destY));
                std::memcpy(ih + 0x3d, &h.destZ, 2);
                ih[0x11c] = h.isSleeping;
            }
            // The state.
            AdvInputState st;
            st.status = r() % 20 == 0 ? 2 : 1;
            st.advCommand = Between(r, -1, 8);
            st.showRoute = r() % 2;
            st.seedingValid = r() % 2;
            st.lastTerrain = Between(r, 0, 9);
            st.radarOrigin = MakePoint(Between(r, -lay.viewCX, size - 1 - lay.viewCX), Between(r, -lay.viewCY, size - 1 - lay.viewCY),
                                       Between(r, 0, levels - 1));
            const int32_t heroForHover = game.players[size_t(local)].currentHero;
            if (heroForHover >= 0 && r() % 2) {
                const h3::game::HeroState& h = game.heroes[size_t(heroForHover)];
                st.radarOrigin = MakePoint(h.x - lay.viewCX, h.y - lay.viewCY, h.z);
            }
            st.lastMapHover = MakePoint(PointX(st.radarOrigin) + Between(r, -1, lay.viewW),
                                        PointY(st.radarOrigin) + Between(r, -1, lay.viewH + 1), PointZ(st.radarOrigin));
            if (heroForHover >= 0 && r() % 4 == 0) {
                const h3::game::HeroState& h = game.heroes[size_t(heroForHover)];
                st.lastMapHover = MakePoint(h.x + Between(r, -1, 1), h.y + Between(r, -1, 1), h.z);
            } else if (!objectCells.empty() && r() % 2) {
                const uint32_t at = objectCells[r() % objectCells.size()];
                st.lastMapHover = at;
                if (r() % 2) st.radarOrigin = MakePoint(PointX(at) - lay.viewCX, PointY(at) - lay.viewCY, PointZ(at));
            }
            // A crash case (its own stream, one case in 25 on a map with hero cells): a hacked save's hero cell whose
            // data is -1, left-clicked while the local player's current hero stands on the other level.
            // processMapSelect's getHero(-1) is NULL and the owner's read faults (GOG 0x40aa55); ours refuses.
            std::mt19937 rc(uint32_t(mi * 7919 + size_t(k) * 104729 + 11));
            bool crashCase = !heroCells.empty() && rc() % 25 == 0;
            size_t crashCell = 0;
            uint32_t crashSetup = 0;
            if (crashCase) {
                crashCell = heroCells[rc() % heroCells.size()];
                const int cz = int(crashCell / (size_t(size) * size_t(size)));
                std::vector<int32_t> others;
                for (int32_t id : mapHeroes)
                    if (game.heroes[size_t(id)].z != cz) others.push_back(id);
                if (others.empty()) crashCase = false;
                if (crashCase) {
                    const int32_t hero = others[rc() % others.size()];
                    h3::map::PlayerState& lp = game.players[size_t(local)];
                    lp.currentHero = hero;
                    nmtest::Put32(nmtest::PlayerAt(g, local) + 4, uint32_t(hero));
                    const int x = int(crashCell % size_t(size)), y = int(crashCell / size_t(size) % size_t(size));
                    st.lastMapHover = MakePoint(x, y, cz);
                    st.radarOrigin = MakePoint(x - lay.viewCX, y - lay.viewCY, cz);
                    h3::map::MapCell& c = game.map.map.body.cells[crashCell];
                    crashSetup = c.setup;
                    c.setup = 0xffffffffu;
                    uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x1fc40)) + crashCell * 0x26;
                    std::memcpy(ic, &c.setup, 4);
                }
            }
            // Coverage round 22 (its own stream, one case in four, not with the crash case): an aimed case.
            //  0: the town list's button of the local player's current town (processSelect: doAdvCommand(VIEW_TOWN),
            //     GOG 0x409997, 0x4099a9) with the animation timer near the time (the inlined updateScreen's 180 ms
            //     floor, 0x40997f);
            //  1: a deselect on the help band (2000..2200) with the bottom view overridden (2, 1 or 3) or the type 2
            //     (processDeSelect 0x409ff5, 0x40a005, 0x40a019);
            //  2: the adventure options' button released (the script's answers: restart (0x6f), then accept: the
            //     game command 0x6b and the exit, 0x409cec);
            //  3: a left click on the map at one of the local player's heroes, its current town or a shipyard with no
            //     current hero (processMapSelect's setHeroContext 0x40aa7c..0x40aa9f, doAdvCommand(VIEW_TOWN) 0x40aac4,
            //     the shipyard's doAdvCommand 0x40ab66 / 0x40ab71);
            //  4: a network message handler at the advManager's +0x38 (main's checkHandleNet, 0x408857).
            std::mt19937 ra(uint32_t(mi * 104729 + size_t(k) * 7919 + 22));
            int aim = !crashCase && ra() % 4 == 0 ? int(ra() % 5) : -1;
            std::array<int32_t, 8> aimRaw{};
            if (aim == 0) {
                if (game.playerTowns[size_t(local)].count <= 0) aim = -1;  // the button and the town: below
            } else if (aim == 1) {
                static const int32_t kOverride[] = {2, 1, 3, 0};
                st.bottomViewOverride = kOverride[ra() % 4];
                st.bottomViewType = st.bottomViewOverride == 0 ? 2 : Between(ra, 0, 3);
                aimRaw = {0x200, 13, 2000 + Between(ra, 0, 200), 0, 700, 300, 0, 0};
            } else if (aim == 2) {
                aimRaw = {0x200, 13, 9, 0, 700, 300, 0, 0};
            } else if (aim == 3) {
                // The candidates: the local player's heroes' cells, its towns' entrances, the shipyards.
                std::vector<std::pair<size_t, int>> cand;  // cell, kind (0 hero, 1 town, 2 shipyard)
                for (size_t i = 0; i < game.map.map.body.cells.size(); ++i) {
                    const h3::map::MapCell& c = game.map.map.body.cells[i];
                    if (c.objectType == 34 && c.setup < game.heroes.size() && game.heroes[c.setup].owner == local)
                        cand.push_back({i, 0});
                    else if (c.objectType == 98 && (c.flags & 0x1000) && c.setup < game.towns.size())
                        cand.push_back({i, 1});
                    else if (c.objectType == 87 && (c.flags & 0x1000))
                        cand.push_back({i, 2});
                }
                if (cand.empty()) {
                    aim = -1;
                } else {
                    const auto [ci, kind] = cand[ra() % cand.size()];
                    const int x = int(ci % size_t(size)), y = int(ci / size_t(size) % size_t(size)),
                              z = int(ci / (size_t(size) * size_t(size)));
                    h3::map::PlayerState& lp = game.players[size_t(local)];
                    lp.currentHero = -1;
                    nmtest::Put32(nmtest::PlayerAt(g, local) + 4, uint32_t(-1));
                    if (kind == 1 && ra() % 3) {  // the clicked town the local player's current one
                        lp.currentTown = int8_t(game.map.map.body.cells[ci].setup);
                        nmtest::PlayerAt(g, local)[0x3f] = uint8_t(lp.currentTown);
                    }
                    st.lastMapHover = MakePoint(x, y, z);
                    st.radarOrigin = MakePoint(x - lay.viewCX, y - lay.viewCY, z);
                    aimRaw = {0x200, 12, 0, 0, 300, 300, 0, 0};
                }
            }
            // The hover cell seen by the local player or not (both sides' tile vision).
            int64_t visionAt = -1;
            uint16_t savedVision = 0;
            if (PointX(st.lastMapHover) >= 0 && PointY(st.lastMapHover) >= 0 && PointX(st.lastMapHover) < size &&
                PointY(st.lastMapHover) < size) {
                visionAt = (int64_t(size) * PointZ(st.lastMapHover) + PointY(st.lastMapHover)) * size + PointX(st.lastMapHover);
                std::vector<uint8_t>& tv = game.map.map.body.tileVision;
                savedVision = uint16_t(tv[size_t(visionAt) * 2] | tv[size_t(visionAt) * 2 + 1] << 8);
                uint16_t v = savedVision;
                if (r() % 3) v = uint16_t(r() % 4 ? v | (1u << local) : v & ~(1u << local));
                if (crashCase || aim == 3) v = uint16_t(v | (1u << local));
                tv[size_t(visionAt) * 2] = uint8_t(v);
                tv[size_t(visionAt) * 2 + 1] = uint8_t(v >> 8);
                reinterpret_cast<uint16_t*>(uintptr_t(At<uint32_t>(am::kTileVision)))[visionAt] = v;
            }
            st.lastHoverX = Between(r, -1, lay.viewW);
            st.lastHoverY = Between(r, -1, lay.viewH + 1);
            st.animCtr = Between(r, 0, 1000);
            st.animCtrPaused = r() % 5 == 0;
            st.cursorFrameCount = Between(r, 0, 5);
            st.curHeroMobile = r() % 2;
            st.debugViewAll = r() % 8 == 0;
            st.bottomViewType = Between(r, 0, 3);
            st.bottomViewOverride = r() % 2 ? 0 : Between(r, 0, 3);
            st.bottomViewDeadline = r();
            g_time = r() % 100000;
            st.animationTimer = g_time + Between(r, -400, 400);
            st.gameCommand = Between(r, 0, 3);
            st.forceSwitchMusic = r() % 3 == 0 ? g_time - uint32_t(Between(r, 0, 9000)) : 0;
            st.mapVisibilityBit = uint8_t(r());
            w.gameOver = r() % 25 == 0;
            g_turnExpired = r() % 30 == 0;
            w.turnExpired = g_turnExpired;
            w.foregroundApp = r() % 4 != 0;
            w.noSound = r() % 4 == 0;
            w.musicVolume = r() % 3 ? Between(r, 1, 9) : 0;
            w.goSolo = r() % 15 == 0;
            w.soloPos = r() % 2 ? local : Between(r, 0, 7);
            w.netLocalGamePos = r() % 4 ? local : Between(r, 0, 7);
            w.debugLevel = r() % 6 == 0;
            w.aiHeroMoveActive = r() % 2;
            w.lowMemory = r() % 4 == 0;
            w.showRouteOption = r() % 2;
            w.moveReminder = r() % 4 != 0;
            w.curWatchPlayer = r() % 4 ? local : Between(r, -1, 7);
            w.chatHasFocus = r() % 15 == 0;
            w.tutorial = r() % 10 == 0;
            const int32_t heroCount = game.players[size_t(local)].heroCount;
            w.topHero = heroCount > 5 && r() % 2 ? Between(r, 0, heroCount - 5) : 0;
            const int32_t townCount = game.playerTowns[size_t(local)].count;
            w.topTown = townCount > 5 && r() % 2 ? Between(r, 0, townCount - 5) : 0;
            // The search cell under the hover: visited half the time.
            std::fill(pathCells.begin(), pathCells.end(), uint8_t(0));
            if (PointX(st.lastMapHover) >= 0 && PointY(st.lastMapHover) >= 0 && PointX(st.lastMapHover) < size &&
                PointY(st.lastMapHover) < size && r() % 2) {
                const size_t i = (size_t(PointZ(st.lastMapHover)) * 2 * size_t(size) + size_t(PointY(st.lastMapHover))) *
                                     size_t(size) + size_t(PointX(st.lastMapHover));
                pathCells[i * am::kPathRecord + 4] = 1;
            }
            g_mouseX = Between(r, 0, lay.w - 1);
            g_mouseY = Between(r, 0, lay.h - 1);
            std::array<int32_t, 8> raw = RandomMessage(r);
            raw[4] += lay.dx;  // the radar is at the right edge
            if (raw[0] == 0x200 && raw[1] == 12 && raw[2] == 1 && edgeR() % 2) {  // the radar's edges and corners
                const auto edge = [&] { return edgeR() % 2 ? Between(edgeR, 0, 22) : 143 - Between(edgeR, 0, 22); };
                raw[4] = w.radar.x + (edgeR() % 3 ? edge() : Between(edgeR, 0, 143));
                raw[5] = w.radar.y + (edgeR() % 3 ? edge() : Between(edgeR, 0, 143));
                raw[3] = 0;
                ++counts["the radar's edges"];
            }
            // The town rows' numbers with HD's long lists (no widget has the original's 32..36 then).
            if (const int row = h3::ui::AdvLists().TownSlot(raw[2]); raw[0] == 0x200 && row >= 0)
                raw[2] = h3::ui::Lists().town0 + row;
            w.netMsgHandler = aim == 4;
            if (crashCase) {  // a left click on the map
                raw = {0x200, 12, 0, 0, 300, 300, 0, 0};
                st.status = 1;
                w.gameOver = false;
                w.chatHasFocus = false;
            }
            if (aim >= 0) {  // the aimed case (above): the input reaches the handlers
                if (aim == 0) {  // a button of the shown list (w.topTown drawn above) made the current town's
                    const h3::map::PlayerTowns& pt = game.playerTowns[size_t(local)];
                    const int slot = Between(ra, 0, std::min(4, int(pt.count) - 1 - w.topTown));
                    const int8_t town = pt.towns[size_t(w.topTown + slot)];
                    game.players[size_t(local)].currentTown = town;
                    nmtest::PlayerAt(g, local)[0x3f] = uint8_t(town);
                    aimRaw = {0x200, 12, h3::ui::Lists().town0 + slot, 0, 700, 300, 0, 0};
                    st.animationTimer = g_time + uint32_t(Between(ra, -120, 60));
                }
                if (aim <= 3) raw = aimRaw;
                st.status = 1;
                w.gameOver = false;
                g_turnExpired = false;
                w.turnExpired = false;
                w.goSolo = false;
                w.chatHasFocus = false;
                game.players[size_t(current)].human = 1;
                nmtest::PlayerAt(g, current)[0xe2] = 1;
                ++counts["cov22 aimed " + std::to_string(aim)];
            }
            // ADV-F27 (its own stream, one case in ten without another aimed case): SPACE with the local player's
            // current hero past the map's edge (a hacked save: x -2, -1, the width or the width + 1, both sides),
            // the current player a local human. processKeyPress's getCell(heroPoint) takes the invalid-point arm
            // (GOG 0x408dd4): cell (0,0,0), which is made a trigger (flag 0x1000, both sides) one time in two, so
            // doEvent(cell 0, the hero's point) runs or the key does nothing. Put back with the case.
            std::mt19937 rsp(uint32_t(mi * 15485863 + size_t(k) * 32452843 + 27));
            const int32_t spaceHero = game.players[size_t(local)].currentHero;
            const bool spaceCase = !crashCase && aim < 0 && spaceHero >= 0 && rsp() % 10 == 0;
            int16_t spaceX = 0;
            uint16_t cell0Was = 0, imageCell0Was = 0;
            uint8_t* imageCell0 = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x1fc40));
            if (spaceCase) {
                h3::game::HeroState& h = game.heroes[size_t(spaceHero)];
                spaceX = h.x;
                static const int kOff[4] = {-2, -1, 0, 1};
                const int o = kOff[rsp() % 4];
                h.x = int16_t(o < 0 ? o : size + o);
                uint8_t* ih = g + am::kHeroes + size_t(spaceHero) * am::kHeroSize;
                std::memcpy(ih, &h.x, 2);
                h3::map::MapCell& c0 = game.map.map.body.cells[0];
                cell0Was = c0.flags;
                std::memcpy(&imageCell0Was, imageCell0 + 0x0c, 2);
                if (rsp() % 2) {
                    c0.flags = uint16_t(c0.flags | 0x1000);
                    const uint16_t f = uint16_t(imageCell0Was | 0x1000);
                    std::memcpy(imageCell0 + 0x0c, &f, 2);
                }
                uint8_t* pr = nmtest::PlayerAt(g, current);
                pr[0xe1] = 1;
                pr[0xe2] = 1;
                w.isLocal[size_t(current)] = 1;
                game.players[size_t(current)].human = 1;
                raw = {1, 0x39, 0, 0, 700, 300, 0, 0};
                st.status = 1;
                w.gameOver = false;
                g_turnExpired = false;
                w.turnExpired = false;
                w.chatHasFocus = false;
                ++counts[std::string("ADV-F27 SPACE off the map") + ((game.map.map.body.cells[0].flags & 0x1000) ? " (cell 0 a trigger)" : "")];
            }
            // The keys of HD.SoD and HD.Suits (their own stream): R, G, B, F5 and the costumes' digits.
            std::mt19937 rk(uint32_t(mi * 49979687 + size_t(k) * 86028121 + 5));
            if (ref::CurrentBuild() == ref::Build::Eng && raw[0] == 1 && !crashCase && aim < 0 && !spaceCase && rk() % 2) {
                static const int kHdKeys[] = {0x13, 0x22, 0x30, 0x3f, 0x02, 0x03, 0x06, 0x0a, 0x0b, 0x0c};
                static const int kHdQualifiers[] = {0, 0, 0, h3::ui::kModShift, h3::ui::kModControl};
                raw[1] = kHdKeys[rk() % std::size(kHdKeys)];
                raw[3] = kHdQualifiers[rk() % std::size(kHdQualifiers)];
                ++counts["HD's keys"];
            }
            // HD+'s Space rule (HD+.MapRules, its handler 0x0109d7e0), a stream of its own: SPACE with the local
            // player's hero on the entrance of a town: of nobody, of any player; with or without a visiting hero, a
            // garrison hero, troops. Put back with the case.
            std::mt19937 rst(uint32_t(mi * 15485863 + size_t(k) * 32452843 + 0x39));
            const bool townSpace = !crashCase && aim < 0 && !spaceCase && spaceHero >= 0 && !game.towns.empty() &&
                                   rst() % 12 == 0;
            const size_t townAt = townSpace ? rst() % game.towns.size() : 0;
            std::optional<h3::game::TownState> townWas;
            std::array<int16_t, 3> heroWas{};
            const auto putTown = [&](const h3::game::TownState& t, const std::array<int16_t, 3>& at) {
                uint8_t* it = reinterpret_cast<uint8_t*>(uintptr_t(Get32(g + 0x21614))) + townAt * 0x168;
                it[1] = uint8_t(t.owner);
                nmtest::Put32(it + 0x0c, uint32_t(t.garrisonHero));
                nmtest::Put32(it + 0x10, uint32_t(t.visitingHero));
                for (int i = 0; i < 7; ++i) {
                    nmtest::Put32(it + 0xe0 + 4 * i, uint32_t(t.garrisonTypes[i]));
                    nmtest::Put32(it + 0xfc + 4 * i, uint32_t(t.garrisonCounts[i]));
                }
                h3::game::HeroState& h = game.heroes[size_t(spaceHero)];
                h.x = at[0], h.y = at[1], h.z = at[2];
                std::memcpy(g + am::kHeroes + size_t(spaceHero) * am::kHeroSize, at.data(), 6);
            };
            if (townSpace) {
                h3::game::TownState& t = game.towns[townAt];
                const h3::game::HeroState& h = game.heroes[size_t(spaceHero)];
                townWas = t;
                heroWas = {h.x, h.y, h.z};
                if (rst() % 4 != 0) t.owner = int8_t(int(rst() % 9) - 1);
                t.visitingHero = rst() % 4 == 0 ? spaceHero : -1;
                t.garrisonHero = rst() % 3 == 0 ? int32_t(rst() % 156) : -1;
                for (int i = 0; i < 7; ++i) t.garrisonTypes[i] = -1, t.garrisonCounts[i] = 0;
                if (rst() % 2) t.garrisonTypes[rst() % 7] = 3, t.garrisonCounts[rst() % 7] = 5;
                putTown(t, {uint8_t(t.x), uint8_t(t.y), uint8_t(t.z)});
                uint8_t* pr = nmtest::PlayerAt(g, current);
                pr[0xe1] = 1;
                pr[0xe2] = 1;
                w.isLocal[size_t(current)] = 1;
                game.players[size_t(current)].human = 1;
                raw = {1, 0x39, 0, 0, 700, 300, 0, 0};
                st.status = 1;
                w.gameOver = false;
                g_turnExpired = false;
                w.turnExpired = false;
                w.chatHasFocus = false;
                ++counts["SPACE at a town"];
            }
            g_events.clear();
            for (int e = Between(r, 0, 6); e > 0; --e) {
                std::array<int32_t, 8> ev{};
                ev[0] = r() % 3 == 0 ? 0 : r() % 4 == 0 ? 8 : 4;
                ev[1] = Between(r, 600, 790) + lay.dx;
                ev[2] = Between(r, 10, 190);
                ev[4] = ev[1];
                ev[5] = ev[2];
                g_events.push_back(ev);
            }
            const uint32_t scriptSeed = r();

            // Ours.
            const uint32_t time0 = g_time;
            g_log.clear();
            g_eventAt = 0;
            g_script.r.seed(scriptSeed);
            TestHost host;
            host.pathCells = &pathCells;
            host.mapWidth = host.mapHeight = size;
            AdvInputState mine = st;
            host.state = &mine;
            AdvInputWorld wOurs = w;
            h3::ui::Message msg;
            msg.id = raw[0], msg.codeX = raw[1], msg.codeY = raw[2], msg.qualifier = raw[3];
            msg.mouseX = raw[4], msg.mouseY = raw[5], msg.extra = raw[6];
            const int ours = AdvMain(mine, wOurs, host, msg);
            const std::vector<std::string> ourLog = g_log;
            // The heroes' fields after ours, then back for the image.
            struct HeroAfter {
                int32_t destX, destY;
                int16_t destZ;
                uint8_t sleeping;
            };
            std::vector<HeroAfter> ourHeroes;
            for (const HeroSave& hs : heroSaves) {
                const h3::game::HeroState& h = game.heroes[size_t(hs.id)];
                ourHeroes.push_back({h.destX, h.destY, h.destZ, h.isSleeping});
            }
            std::array<uint8_t, 8> ourHuman{};
            for (int p = 0; p < 8; ++p) ourHuman[size_t(p)] = game.players[size_t(p)].human;
            auto restore = [&] {
                if (townSpace) {
                    game.towns[townAt] = *townWas;
                    putTown(*townWas, heroWas);
                }
                if (spaceCase) {
                    h3::game::HeroState& h = game.heroes[size_t(spaceHero)];
                    h.x = spaceX;
                    std::memcpy(g + am::kHeroes + size_t(spaceHero) * am::kHeroSize, &h.x, 2);
                    game.map.map.body.cells[0].flags = cell0Was;
                    std::memcpy(imageCell0 + 0x0c, &imageCell0Was, 2);
                }
                if (crashCase) {
                    h3::map::MapCell& c = game.map.map.body.cells[crashCell];
                    c.setup = crashSetup;
                    uint8_t* ic = const_cast<uint8_t*>(h3mtest::Ptr(g + 0x1fc40)) + crashCell * 0x26;
                    std::memcpy(ic, &c.setup, 4);
                }
                if (visionAt >= 0) {
                    std::vector<uint8_t>& tv = game.map.map.body.tileVision;
                    tv[size_t(visionAt) * 2] = uint8_t(savedVision);
                    tv[size_t(visionAt) * 2 + 1] = uint8_t(savedVision >> 8);
                    reinterpret_cast<uint16_t*>(uintptr_t(At<uint32_t>(am::kTileVision)))[visionAt] = savedVision;
                }
                for (int p = 0; p < 8; ++p) {
                    uint8_t* pr = nmtest::PlayerAt(g, p);
                    pr[0xe1] = savedFlags[size_t(p)][0];
                    pr[0xe2] = savedFlags[size_t(p)][1];
                    game.players[size_t(p)].human = savedFlags[size_t(p)][1];
                    nmtest::Put32(pr + 4, uint32_t(savedCurrent[size_t(p)].first));
                    pr[0x3f] = uint8_t(savedCurrent[size_t(p)].second);
                    game.players[size_t(p)].currentHero = savedCurrent[size_t(p)].first;
                    game.players[size_t(p)].currentTown = savedCurrent[size_t(p)].second;
                }
                for (auto it = heroSaves.rbegin(); it != heroSaves.rend(); ++it) {
                    h3::game::HeroState& h = game.heroes[size_t(it->id)];
                    h.destX = it->destX, h.destY = it->destY, h.destZ = it->destZ, h.isSleeping = it->sleeping;
                    uint8_t* ih = g + am::kHeroes + size_t(it->id) * am::kHeroSize;
                    nmtest::Put32(ih + 0x35, uint32_t(h.destX));
                    nmtest::Put32(ih + 0x39, uint32_t(h.destY));
                    std::memcpy(ih + 0x3d, &h.destZ, 2);
                    ih[0x11c] = h.isSleeping;
                }
            };
            const bool crashHit = crashCase && mine.refused &&
                                  std::strcmp(mine.refused, "processMapSelect: a hero cell's hero past the heroes") == 0;
            if (mine.refused && !crashHit) {
                ++counts[std::string("refused: ") + mine.refused];
                restore();
                continue;
            }

            // The image's.
            g_time = time0;
            g_log.clear();
            g_eventAt = 0;
            g_script.r.seed(scriptSeed);
            uint8_t* adv = g_adv;
            nmtest::Put32(adv + 0x34, uint32_t(st.status));
            nmtest::Put32(adv + 0x38, aim == 4 ? uint32_t(uintptr_t(g_netHandlerFake)) : 0u);
            adv[0x3d] = st.debugViewAll;
            nmtest::Put32(adv + 0x40, uint32_t(st.advCommand));
            nmtest::Put32(adv + 0x4c, uint32_t(st.showRoute));
            nmtest::Put32(adv + 0x50, uint32_t(st.seedingValid));
            nmtest::Put32(adv + 0x58, uint32_t(st.lastTerrain));
            nmtest::Put32(adv + 0xe4, st.radarOrigin);
            nmtest::Put32(adv + 0xe8, st.lastMapHover);
            nmtest::Put32(adv + 0xec, uint32_t(st.lastHoverX));
            nmtest::Put32(adv + 0xf0, uint32_t(st.lastHoverY));
            nmtest::Put32(adv + 0x100, uint32_t(st.animCtr));
            adv[0x104] = st.animCtrPaused;
            nmtest::Put32(adv + 0x200, uint32_t(st.cursorFrameCount));
            adv[0x20c] = st.curHeroMobile;
            nmtest::Put32(adv + 0x394, uint32_t(st.bottomViewType));
            nmtest::Put32(adv + 0x398, uint32_t(st.bottomViewOverride));
            nmtest::Put32(adv + 0x39c, st.bottomViewDeadline);
            At<uint32_t>(advstand::g::kTimers) = st.animationTimer;
            At<int32_t>(am::kGameCommand) = st.gameCommand;
            At<uint32_t>(am::kForceSwitchMusic) = st.forceSwitchMusic;
            At<uint8_t>(advstand::g::kVisibilityBit) = st.mapVisibilityBit;
            At<int32_t>(am::kGameOver) = w.gameOver;
            At<uint8_t>(am::kForegroundApp) = w.foregroundApp;
            At<int32_t>(am::kNoSound) = w.noSound;
            At<int32_t>(am::kMusicVolume) = w.musicVolume;
            At<uint8_t>(am::kGoSolo) = w.goSolo;
            At<int32_t>(am::kSoloPos) = w.soloPos;
            At<int32_t>(am::kNetLocalGamePos) = w.netLocalGamePos;
            At<int32_t>(am::kDebugLevel) = w.debugLevel;
            At<int32_t>(am::kAiHeroMoveActive) = w.aiHeroMoveActive;
            At<int32_t>(am::kLowMemory) = w.lowMemory;
            At<int32_t>(am::kShowRouteOption) = w.showRouteOption;
            At<int32_t>(am::kMoveReminder) = w.moveReminder;
            At<int32_t>(am::kCurWatchPlayer) = w.curWatchPlayer;
            hdopt::HdPlusWatch();
            g_chatEdit[0x6d] = w.chatHasFocus;
            const uint8_t savedTutorial = g[am::kTutorial];
            g[am::kTutorial] = w.tutorial;
            nmtest::Put32(as.refAdvWindow + 0x64, uint32_t(w.topHero));
            nmtest::Put32(as.refAdvWindow + 0x68, uint32_t(w.topTown));
            g_hdQualifier = raw[3];
            alignas(4) int32_t imageMsg[8];
            std::memcpy(imageMsg, raw.data(), 32);
            int theirs = 0;
            if (crashHit) {
                const uint32_t fault = throwcatch::CallGuarded(
                    [&] { theirs = ref::CallThis<int>(am::kMain, static_cast<void*>(adv), imageMsg); });
                g[am::kTutorial] = savedTutorial;
                restore();
                ++counts["crash cases (a hero cell -1 clicked: the image faulted, ours refused)"];
                if (fault != EXCEPTION_ACCESS_VIOLATION)
                    fail(where + ": a hero cell -1 clicked: ours refused, the image's fault " + std::to_string(fault));
                continue;
            }
            const bool ran = Guarded([&] { theirs = ref::CallThis<int>(am::kMain, static_cast<void*>(adv), imageMsg); });
            g[am::kTutorial] = savedTutorial;
            ++cases;
            if (!ran) {
                restore();
                fail(where + ": the image's main faulted (message " + std::to_string(raw[0]) + " " +
                     std::to_string(raw[1]) + " " + std::to_string(raw[2]) + ")");
                continue;
            }
            ++counts[raw[0] == 0x200 ? "widget " + std::to_string(raw[1]) : "message " + std::to_string(raw[0])];
            {
                std::map<std::string, int> seen;
                for (const std::string& c : g_log) seen[c.substr(0, c.find(' '))] = 1;
                for (const auto& [c, n] : seen) calls[c] += n;
            }
            std::string d;
            if (g_log != ourLog) {
                size_t i = 0;
                while (i < g_log.size() && i < ourLog.size() && g_log[i] == ourLog[i]) ++i;
                d = "call " + std::to_string(i) + ": '" + (i < g_log.size() ? g_log[i] : "(end)") + "' / '" +
                    (i < ourLog.size() ? ourLog[i] : "(end)") + "'";
                if (std::getenv("H3_TRACE")) {
                    for (const std::string& c : g_log) std::printf("    image: %s\n", c.c_str());
                    for (const std::string& c : ourLog) std::printf("    ours:  %s\n", c.c_str());
                }
            } else if (theirs != ours) {
                d = "result " + std::to_string(theirs) + "/" + std::to_string(ours);
            } else if (imageMsg[0] != msg.id || imageMsg[1] != msg.codeX) {
                d = "the message after";
            } else if (int32_t(Get32(adv + 0x40)) != mine.advCommand) {
                d = "advCommand";
            } else if (int32_t(Get32(adv + 0x4c)) != mine.showRoute || int32_t(Get32(adv + 0x50)) != mine.seedingValid) {
                d = "showRoute / seedingValid";
            } else if (Get32(adv + 0xe4) != mine.radarOrigin) {
                d = "radarOrigin";
            } else if (int32_t(Get32(adv + 0xec)) != mine.lastHoverX || int32_t(Get32(adv + 0xf0)) != mine.lastHoverY) {
                d = "lastHover";
            } else if (int32_t(Get32(adv + 0x100)) != mine.animCtr || At<uint32_t>(advstand::g::kTimers) != mine.animationTimer ||
                       int32_t(Get32(adv + 0x200)) != mine.cursorFrameCount) {
                d = "the animation";
            } else if (int32_t(Get32(adv + 0x398)) != mine.bottomViewOverride || Get32(adv + 0x39c) != mine.bottomViewDeadline) {
                d = "the bottom view";
            } else if (At<int32_t>(am::kGameCommand) != mine.gameCommand || At<uint32_t>(am::kForceSwitchMusic) != mine.forceSwitchMusic ||
                       At<uint8_t>(advstand::g::kVisibilityBit) != mine.mapVisibilityBit) {
                d = "the globals";
            } else {
                for (int p = 0; p < 8 && d.empty(); ++p)
                    if (nmtest::PlayerAt(g, p)[0xe2] != ourHuman[size_t(p)] ||
                        nmtest::PlayerAt(g, p)[0xe1] != wOurs.isLocal[size_t(p)])
                        d = "player " + std::to_string(p) + "'s flags";
                for (size_t i = 0; i < heroSaves.size() && d.empty(); ++i) {
                    const uint8_t* ih = g + am::kHeroes + size_t(heroSaves[i].id) * am::kHeroSize;
                    int16_t z;
                    std::memcpy(&z, ih + 0x3d, 2);
                    if (int32_t(Get32(ih + 0x35)) != ourHeroes[i].destX || int32_t(Get32(ih + 0x39)) != ourHeroes[i].destY ||
                        z != ourHeroes[i].destZ || ih[0x11c] != ourHeroes[i].sleeping)
                        d = "hero " + std::to_string(heroSaves[i].id) + "'s target or sleep";
                }
            }
            restore();
            if (!d.empty())
                fail(where + " (message " + std::to_string(raw[0]) + " " + std::to_string(raw[1]) + " " +
                     std::to_string(raw[2]) + " q " + std::to_string(raw[3]) + "): " + d);
        }
    }
    patches.clear();
    std::printf("  adventure manager input: %d maps, %d cases (teams differing from the header: %d)\n", mapsRun, cases,
                teamsDiffer);
    for (const auto& [why, n] : counts) std::printf("    %s: %d\n", why.c_str(), n);
    std::string line = "    cases calling:";
    for (const auto& [c, n] : calls) line += " " + c + " " + std::to_string(n) + ",";
    std::printf("%s\n", line.c_str());
    CHECK(mapsRun > 0);
    CHECK(cases > 0);
    h3::mod::MultiplayerProbe() = probe;
    h3::mod::Current() = optionsOfRun;
}

// playerData::init (map::InitPlayerData): the image's on a player record filled with a pattern against ours on the
// same record (the shared model's fields read from it, the rest kept as the save's record), compared whole: all 0x168
// bytes but the shipyards' vector, which must be empty on both sides.
TEST(Diff_PlayerDataInit) {
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG (or the HD stand) only");
    constexpr uistand::GogAddr kInit = 0x4b9e20;
    std::vector<const char*> lines(470, "");
    lines[469] = "Player";
    alignas(4) static uint8_t text[0x40] = {};
    nmtest::Put32(text + 0x20, uint32_t(uintptr_t(lines.data())));
    advstand::SavedGlobal savedText(am::kGeneralText, 4);
    At<uint32_t>(am::kGeneralText) = uint32_t(uintptr_t(text));
    std::mt19937 r(7);
    int cases = 0;
    for (int k = 0; k < 50; ++k) {
        alignas(8) uint8_t rec[0x168];
        for (uint8_t& b : rec) b = uint8_t(r());
        std::memset(rec + 0x8c, 0, 16);  // the shipyards' vector: empty
        std::array<uint8_t, 0x168> ours;
        std::memcpy(ours.data(), rec, sizeof rec);
        h3::map::PlayerState p;
        h3::map::PlayerTowns t;
        h3::adv::VisitState::Player v;
        h3::play::GetPlayerRecord(ours, p, t, v);
        h3::map::InitPlayerData(p, t, lines[469], &v, &ours);
        h3::play::PutPlayerRecord(p, t, v, ours);
        ref::CallThis<void>(kInit, static_cast<void*>(rec));
        ++cases;
        std::string d;
        uint32_t begin, end;
        std::memcpy(&begin, rec + 0x90, 4);
        std::memcpy(&end, rec + 0x94, 4);
        if (!p.shipyards.empty() || begin != end) d = "shipyards not empty";
        for (size_t i = 0; i < sizeof rec && d.empty(); ++i) {
            if (i >= 0x8c && i < 0x9c) continue;
            if (rec[i] != ours[i]) {
                char tmp[64];
                std::snprintf(tmp, sizeof tmp, "+0x%zx: image %02x ours %02x", i, rec[i], ours[i]);
                d = tmp;
            }
        }
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(k) + ": " + d);
            return;
        }
    }
    std::printf("  playerData::init: %d records alike (whole)\n", cases);
}

// HD+'s patches 0x409c84 and 0x409d68 (Options::Hd::plus): the end-turn button asks for the watched player's mobile heroes,
// the next-hero button takes the watched player's next hero. The original's on both the player in turn. (HD's own code at
// the two places: HdPlus_AdvButtons on the HD stand.)
TEST(HdPlus_AdvButtonsOurs) {
    const h3::mod::Options saved = h3::mod::Current();
    static h3::map::NewMapGame game;
    TestHost host;
    AdvInputWorld w;
    w.game = &game;
    std::vector<const char*> lines(470, "");
    w.general = lines.data(), w.generalCount = lines.size();
    for (int plus = 0; plus < 2; ++plus)
        for (int current = 0; current < 8; ++current)
            for (int watched = 0; watched < 8; ++watched) {
                h3::mod::Current().hd.plus = plus != 0;
                w.currentPlayer = current, w.curWatchPlayer = watched, w.localPlayer = watched;
                for (const auto& [button, call] : {std::pair<int, const char*>{kAdvEndTurnId, "hasMobileHero"},
                                                   std::pair<int, const char*>{kAdvNextHeroId, "nextHero"}}) {
                    AdvInputState s;
                    g_log.clear();
                    h3::ui::Message msg;
                    msg.codeY = button;
                    uint32_t trigger = 0;
                    int32_t cell = -1;
                    ProcessDeSelect(s, w, host, msg, trigger, cell);
                    const std::string want = std::string(call) + " " + std::to_string(plus ? watched : current) + " ";
                    const bool found = std::any_of(g_log.begin(), g_log.end(), [&](const std::string& l) { return l.rfind(want, 0) == 0; });
                    CHECK(found);
                    if (!found) return void(h3::mod::Current() = saved);
                }
            }
    h3::mod::Current() = saved;
}

// Block B3 part 1: HD's adventure manager on the HD stand (re/notes/hd_mod.md "Block B3 part 1"). HD_SOD.dll's handlers
// of advManager::processSelect, processDeSelect and processRightSelect (HD.UI.Ext.AdvMgr bit 1) take a random click over
// a stand-in game; ours (h3/adv/hd_adv_input.h) takes the same click over the same game. Compared: whether the click was
// taken or left to the original, the armies, the chosen stack, the lists' order, the hero's daily movement, and the calls
// made in their order (the panel, the redraw, the split and the army window with their arguments).
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "h3/adv/hd_adv_input.h"
#include "h3/adv/sodsp_adv_input.h"
#include "h3/adv/sodsp_find.h"
#include "h3/content/text.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/mod/number_text.h"
#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_town_portal.h"
#include "h3/ui/screens/sodsp_find_window.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
namespace adv = h3::adv;
namespace ui = h3::ui;

// ENG addresses.
constexpr uint32_t kCreaturesPtr = 0x6747b0, kWindowManager = 0x6992d0, kGeneralText = 0x6a5dc4, kGamePtr = 0x699538,
                   kCurrentPlayerPtr = 0x69ccfc, kAdvManager = 0x6992b8;
constexpr uint32_t kCreatureSize = 0x74, kCreatureLevel = 4, kCreatureSpeed = 0x50;
// The image's records.
constexpr size_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kHeroes = 0x21620, kHeroSize = 0x492, kTowns = 0x21614,
                 kTownSize = 0x168;
constexpr size_t kHeroMax = 0x49, kHeroArmy = 0x91;
constexpr size_t kAdvWindow = 0x44, kTopHero = 0x64, kTopTown = 0x68, kBottomType = 0x394;
// HD_SOD.dll.
constexpr uint32_t kSelectRva = 0x1c290, kDeSelectRva = 0x1bef0, kRightRva = 0x1ccf0, kKeyRva = 0x4eb0, kSlotRva = 0x1145d8,
                   kResXRva = 0x1167e0, kGrowXRva = 0x116b2c, kTierTableRva = 0x119ebc, kBuildTiersRva = 0xca400,
                   kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4, kPlaceXRva = 0x114600, kPlaceYRva = 0x1145dc;
constexpr int32_t kYes = 0x7805, kNo = 0x7806, kMobility = 1777;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
int32_t* HdVar(const char* name) {
    uint8_t* m = HdSod();
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + kVarGetRva)(*reinterpret_cast<void**>(m + kVarStoreRva), name);
}
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
template <class T>
T& HdAt(uint32_t rva) {
    return *reinterpret_cast<T*>(HdSod() + rva);
}
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class T>
void Put(uint8_t* p, T v) {
    std::memcpy(p, &v, sizeof v);
}
template <class T>
T Get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

struct Keep {
    std::vector<std::pair<int32_t*, int32_t>> saved;
    void Set(int32_t* p, int32_t v) { saved.push_back({p, *p}), *p = v; }
    ~Keep() {
        for (auto it = saved.rbegin(); it != saved.rend(); ++it) *it->first = it->second;
    }
};

std::string ArmyText(const int32_t* t, const int32_t* n) {
    std::string s;
    for (int i = 0; i < 7; ++i) s += " " + std::to_string(t[i]) + "x" + std::to_string(n[i]);
    return s;
}
// What the split window and the army window do to the army, alike on both sides.
void Split(int32_t* t, int32_t* n, int from, int to) {
    if (n[from] < 2) return;
    t[to] = t[from];
    n[to] = std::max(n[to], 0) + 1, --n[from];
}
void Dismiss(int32_t* t, int32_t* n, int slot) { t[slot] = -1, n[slot] = 0; }

using Log = std::vector<std::string>;
std::string Join(const Log& l) {
    std::string s;
    for (const std::string& e : l) s += (s.empty() ? "" : "; ") + e;
    return s;
}
std::string N(const char* name, std::initializer_list<int> args) {
    std::string s = name;
    for (int a : args) s += " " + std::to_string(a);
    return s;
}

class Host : public adv::AdvInputHost {
public:
    Log log;
    bool yes = false, dismiss = false;
    const std::vector<h3::game::CreatureInfo>* creatures = nullptr;
    bool mode1 = false;
    void UpdBottomView(int a, int b, int c) override { log.push_back(N("updBottomView", {a, b, c})); }
    void RedrawAdvScreen(int a, int b) override { log.push_back(N("redraw", {a, b})); }
    void ShowRoute(int a, int b, int c) override { log.push_back(N("showRoute", {a, b, c})); }
    h3::town::hdqam::Context HdQuickArmy() override {
        h3::town::hdqam::Context c;
        c.creatures = creatures;
        c.mode1 = mode1;
        c.askDismiss = [this] { return log.push_back("ask"), yes; };
        return c;
    }
    void HdSplitArmy(const h3::town::ArmyRef& a, int from, int to) override {
        log.push_back(N("split", {from, to}));
        Split(a.types, a.counts, from, to);
    }
    void HdViewArmy(const h3::town::ArmyRef& a, int slot, int hero, bool showDismiss, bool right) override {
        log.push_back(N("viewArmy", {slot, hero, showDismiss, right}));
        if (dismiss && !right) Dismiss(a.types, a.counts, slot);
    }
    int32_t HdMobility(int32_t hero) override { return log.push_back(N("mobility", {hero})), kMobility; }
    void HdPanelFrame(int slot) override {
        const adv::HdPanelCell c = adv::HdPanelFrameAt(slot);
        log.push_back(N("frame", {c.x, c.y}));
    }
    void HdDrawPanel() override { log.push_back("panel"); }
    bool multiplayer = false;
    adv::SodSpQuickSaves* saves = nullptr;
    const h3::map::NewMapGame* game = nullptr;
    std::string defaultPrefix;
    void SodSpQuickSave() override {
        const std::string name = saves->Next(defaultPrefix, game->date.month, game->date.week, game->date.day);
        log.push_back(name.empty() ? "too late" : "save " + name + "; chat");
    }
    void SodSpQuickLoad() override { log.push_back("quick load"); }
    void SodSpNameQuickSaves() override { log.push_back("name"); }
    void SodSpOptions(bool colours) override { log.push_back(colours ? "colours" : "options"); }
    std::function<std::optional<int32_t>(h3::mod::SodSpFind&, std::string&)> find;
    std::function<void(const std::string&, int)> box;
    std::optional<int32_t> SodSpFind(h3::mod::SodSpFind& f, std::string& name) override {
        return find ? find(f, name) : std::nullopt;
    }
    bool IsMultiplayer() override { return multiplayer; }
    // Nothing else is asked for here.
    bool HdAskDig() override { return log.push_back("ask to dig"), yes; }
    void HdThievesGuild() override { log.push_back("guild"); }
    void HdMarketplace() override { log.push_back("market"); }
    void HdMenu(int x, int y) override { log.push_back(N("menu", {x, y})); }
    bool HasMobileHero(int32_t) override { return {}; }
    int32_t NextHero(int32_t) override { return {}; }
    int32_t NextTown(int32_t) override { return {}; }
    bool IsMobile(int32_t) override { return {}; }
    int ValidMove(int32_t, int32_t) override { return {}; }
    bool PathVisited(uint32_t) override { return {}; }
    bool HasSearchArray() override { return {}; }
    void TurnExpiredDialog(const char*) override { }
    void ClearTurnDuration() override { }
    void NextPlayer() override { }
    void CheckHandleNet() override { }
    void DoAI(int32_t) override { }
    void CheckScreenScroll() override { }
    void SwitchAmbientMusic(int32_t) override { }
    void SetEnvironmentOrigin(uint32_t, int32_t) override { }
    uint32_t Time() override { return {}; }
    void CompleteDraw(int, int, int, bool, bool) override { }
    void WmUpdateScreen(int, int, int, int) override { }
    void ProcessMessage() override { }
    void Broadcast(int, int, int, int) override { }
    void WidgetSetStatus(int, int) override { }
    void WidgetClearStatus(int, int) override { }
    void UpdateRadar(uint32_t, int, int, int, int, int) override { }
    void FadeScreen(int, int, int) override { }
    void UpdateHeroLocator(int, int, int) override { }
    void UpdateHeroLocators(int, int, int) override { }
    void SetSleepImage(int) override { }
    void SetElevationToggleImage(int) override { }
    void DoHeroKnob(bool) override { }
    void DoTownKnob(bool) override { }
    bool ProcessRightSelect(const ui::Message&) override { return {}; }
    int ProcessHover(int, int) override { return {}; }
    void MouseCoords(int&, int&) override { }
    void HidePointer() override { }
    void ShowPointer(int) override { }
    void SetPointer(int a, int b) override { log.push_back(N("pointer", {a, b})); }
    void MouseMain(const ui::Message&) override { }
    ui::Message GetEvent() override { return {}; }
    int32_t NormalDialog(const char* text, int type) override {
        if (box) box(text, type);
        return 0;
    }
    void VideoPause() override { }
    void VideoResume() override { }
    void SetHeroContext(int32_t, int32_t, bool, bool) override { }
    void SetTownContext(int32_t, bool, bool) override { }
    int32_t DoAdvCommand(uint32_t&) override { return {}; }
    void DoEvent(int32_t, uint32_t) override { }
    void StopCursor(bool) override { }
    void DemobilizeCurrHero(bool a, bool b) override { log.push_back(N("demobilize", {a, b})); }
    void ScreenScroll(int, int) override { }
    int32_t MoveHero(int32_t, bool, uint32_t&) override { return {}; }
    void ProcessSearch(int, int, int) override { }
    void ViewPuzzle() override { }
    void ViewWorld(int, int) override { }
    void SaveGame(bool) override { }
    int32_t ShowScenInfo() override { return {}; }
    void QuestLog(int32_t) override { }
    int32_t AdventureOptions() override { return {}; }
    bool SystemOptions() override { return {}; }
    void TrimLoopingSounds(int) override { }
    void Overview(int32_t&, int32_t&) override { }
    void ViewTown(int32_t, int) override { }
    void CheckCastSpell() override { }
    void QuickInfo(int, int, int) override { }
    void HeroQuickView(int32_t, int, int, bool) override { }
    void TownQuickView(int32_t, int, int, bool) override { }
    void GarrisonQuickView(int32_t, int, int) override { }
    void MonsterQuickView(int32_t, int, int) override { }
};

struct Records {
    std::vector<uint8_t> game = std::vector<uint8_t>(0x60000, 0), towns, adv = std::vector<uint8_t>(0x400, 0),
                         advWindow = std::vector<uint8_t>(0x100, 0), wm = std::vector<uint8_t>(0x100, 0);
    uint8_t* Player(int p) { return &game[kPlayers + kPlayerSize * size_t(p)]; }
    uint8_t* Hero(int h) { return &game[kHeroes + kHeroSize * size_t(h)]; }
    void Build(const h3::map::NewMapGame& g) {
        towns.assign(std::max<size_t>(1, g.towns.size()) * kTownSize, 0);
        for (size_t i = 0; i < g.towns.size(); ++i) h3::game::TownToBytes(g.towns[i], &towns[i * kTownSize]);
        Put(&game[kTowns], U(towns.data()));
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = Player(p);
            const h3::map::PlayerState& s = g.players[size_t(p)];
            e[0] = uint8_t(p), e[1] = uint8_t(s.heroCount);
            Put(e + 4, int32_t(s.currentHero));
            std::memcpy(e + 8, s.heroes.data(), sizeof s.heroes);
            e[0x3e] = uint8_t(g.playerTowns[size_t(p)].count), e[0x3f] = uint8_t(s.currentTown);
            std::memcpy(e + 0x40, g.playerTowns[size_t(p)].towns.data(), 48);
        }
        for (int h = 0; h < 8; ++h) {
            const h3::game::HeroState& s = g.heroes[size_t(h)];
            Put(Hero(h) + kHeroMax, s.maxMovement);
            std::memcpy(Hero(h) + kHeroArmy, s.armyTypes, 28);
            std::memcpy(Hero(h) + kHeroArmy + 28, s.armyCounts, 28);
        }
    }
};

void RandomArmy(std::mt19937& r, int32_t* t, int32_t* n) {
    const int base = int(r() % 140), kinds = 1 + int(r() % 3), fill = int(r() % 8);
    for (int i = 0; i < 7; ++i) {
        const bool empty = int(r() % 7) >= fill;
        t[i] = empty ? -1 : base + int(r() % uint32_t(kinds));
        n[i] = empty ? 0 : 1 + int(r() % 20);
    }
}

}  // namespace

TEST(HdAdv_PanelAndLists) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    hd::OriginalWith original({});
    if (HdAt<uint32_t>(kTierTableRva) == 0) reinterpret_cast<void(__cdecl*)()>(HdSod() + kBuildTiersRva)();
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().hd.extAdvMgr = true;
    const ui::ScreenLayout savedLayout = ui::Layout();
    const bool savedLong = ui::Lists().Long();
    Keep keep;
    Records rec;
    // The creatures of HD's quick army keys and the dismiss question's text.
    std::mt19937 r(5301);
    std::vector<uint8_t> table(size_t(h3::game::kCreatureCount + 4) * kCreatureSize, 0), text(0x40, 0);
    std::vector<h3::game::CreatureInfo> creatures(h3::game::kCreatureCount);
    for (size_t i = 0; i < creatures.size(); ++i) {
        creatures[i].level = int32_t(r() % 7), creatures[i].speed = int32_t(r() % 12);
        Put(&table[i * kCreatureSize + kCreatureLevel], creatures[i].level);
        Put(&table[i * kCreatureSize + kCreatureSpeed], creatures[i].speed);
    }
    std::vector<const char*> lines(40, "line");
    Put(&text[0x20], U(lines.data()));
    Put(&text[0x24], U(lines.data() + lines.size()));
    auto global = [&](uint32_t at, const void* p) { keep.Set(&At<int32_t>(at), int32_t(U(p))); };
    global(kCreaturesPtr, table.data());
    global(kGeneralText, text.data());
    global(kWindowManager, rec.wm.data());
    global(kGamePtr, rec.game.data());
    global(kAdvManager, rec.adv.data());
    global(kCurrentPlayerPtr, nullptr);
    Put(&rec.adv[kAdvWindow], U(rec.advWindow.data()));
    keep.Set(&HdAt<int32_t>(kSlotRva), -1);
    keep.Set(&HdAt<int32_t>(kPlaceXRva), HdAt<int32_t>(kPlaceXRva));
    keep.Set(&HdAt<int32_t>(kPlaceYRva), HdAt<int32_t>(kPlaceYRva));
    keep.Set(&HdAt<int32_t>(kResXRva), 800);
    keep.Set(&HdAt<int32_t>(kGrowXRva), 0);
    for (const char* v : {"HD.AdvMgr.ID15", "HD.AdvMgr.ID20", "HD.AdvMgr.ID25", "HD.AdvMgr.ID32", "HD.AdvMgr.ID39",
                          "HD.AdvMgr.HeroList.L", "HD.AdvMgr.TownList.L", "HD.Option.ArmyMngMode"})
        keep.Set(HdVar(v), *HdVar(v));

    // The image's functions, noted.
    calltrap::Traps traps;
    Log hdLog;
    int local = 0, qualifier = 0;
    bool yes = false, dismiss = false;
    auto note = [&](uint32_t at, int args, const char* name) {
        traps.Add(at, args, Conv::Callee, [&hdLog, args, name](const Call& c) {
            std::string s = name;
            for (int i = 0; i < args; ++i) s += " " + std::to_string(c.I(i));
            hdLog.push_back(s);
            return 0u;
        });
    };
    auto heroOf = [&](uint32_t p) { return p ? int((p - U(rec.Hero(0))) / kHeroSize) : -1; };
    traps.Add(0x4ce670, 0, Conv::Callee, [&](const Call&) { return U(rec.Player(local)); });
    note(0x415d40, 3, "updBottomView");
    note(0x417380, 2, "redraw");
    note(0x418d30, 3, "showRoute");
    traps.Add(0x402bc0, 1, Conv::Callee, [&](const Call&) { return hdLog.push_back("panel"), 0u; });
    traps.Add(0x40ebe0, 2, Conv::Callee, [](const Call&) { return 0u; });  // reseed: ours clears the seeding's mark
    traps.Add(0x4e5000, 0, Conv::Callee, [&](const Call& c) {
        hdLog.push_back(N("mobility", {heroOf(c.ecx)}));
        return uint32_t(kMobility);
    });
    traps.Add(0x4f6c00, 10, Conv::Callee, [&](const Call&) {
        hdLog.push_back("ask");
        Put(&rec.wm[0x38], yes ? kYes : kNo);
        return 0u;
    });
    traps.Add(0x449b60, 5, Conv::Callee, [&](const Call& c) {
        hdLog.push_back(N("split", {c.I(0), c.I(2)}));
        int32_t* a = reinterpret_cast<int32_t*>(uintptr_t(c.ecx));
        Split(a, a + 7, c.I(0), c.I(2));
        return 0u;
    });
    traps.Add(0x4c6910, 8, Conv::Callee, [&](const Call& c) {
        hdLog.push_back(N("viewArmy", {c.I(1), heroOf(c.A(2)), c.I(6), c.I(7)}));
        int32_t* a = reinterpret_cast<int32_t*>(uintptr_t(c.A(0)));
        if (dismiss && !c.I(7)) Dismiss(a, a + 7, c.I(1));
        return 0u;
    });
    // The frame: tradesel.pcx got, drawn, disposed of.
    std::vector<void*> pcxVt(8, nullptr);
    pcxVt[1] = traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; });
    void** pcx = pcxVt.data();
    traps.Add(0x55aa10, 0, Conv::Callee, [&](const Call&) { return U(&pcx); });
    traps.Add(0x44fa80, 8, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("frame", {c.I(5), c.I(6)})), 0u; });
    traps.Add(0x603190, 4, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(0x5ff5b0, 1, Conv::Callee, [](const Call&) { return 0u; });
    // The keys HD asks Windows for: the message's.
    DWORD protection = 0;
    VirtualProtect(HdSod() + kKeyRva, 16, PAGE_EXECUTE_READWRITE, &protection);
    traps.Add(U(HdSod() + kKeyRva), 1, Conv::Callee, [&](const Call& c) {
        const uint32_t vk = c.A(0);
        return uint32_t(vk == VK_LSHIFT ? qualifier & ui::kModShift : vk == VK_LCONTROL ? qualifier & ui::kModControl
                                                                                        : qualifier & ui::kModAlt) != 0
                   ? 1u
                   : 0u;
    });
    int passed = 0;
    void* vt[16] = {};
    void* selectOriginal = traps.Thunk(4, Conv::Callee, [&](const Call&) { return ++passed, 7u; });
    int handler = 0;
    void* rightOriginal = traps.Thunk(2, Conv::Callee, [&](const Call&) { return ++passed, 7u; });
    void* deselectOriginal = traps.Thunk(4, Conv::Callee, [&](const Call&) { return ++passed, 7u; });
    vt[0x2c / 4] = traps.Thunk(1, Conv::Callee, [&](const Call&) {
        return U(handler == 0 ? selectOriginal : handler == 1 ? deselectOriginal : rightOriginal);
    });
    void* hook = vt;

    h3::map::NewMapGame g;
    int bad = 0, cases = 0, taken = 0, moved = 0, reordered = 0, dismissed = 0, guarded = 0;
    const int n = test::Cases(12000);
    for (int c = 0; c < n && bad < 10; ++c) {
        // The case: a player with heroes and towns, the panel, the click.
        const bool longLists = r() % 2 != 0;
        const int width = longLists ? 1707 : 800, height = longLists ? 1067 : 600;
        ui::SetLayout(width, height);
        ui::SetLongLists(longLists);
        const ui::AdvLists& l = ui::Lists();
        HdAt<int32_t>(kResXRva) = width, HdAt<int32_t>(kGrowXRva) = width - 800;
        *HdVar("HD.AdvMgr.ID15") = l.portrait0, *HdVar("HD.AdvMgr.ID20") = l.movement0, *HdVar("HD.AdvMgr.ID25") = l.mana0;
        *HdVar("HD.AdvMgr.ID32") = l.town0, *HdVar("HD.AdvMgr.ID39") = l.locator0;
        *HdVar("HD.AdvMgr.HeroList.L") = l.heroes, *HdVar("HD.AdvMgr.TownList.L") = l.towns;
        local = int(r() % 8);
        const int current = r() % 6 ? local : (local + 1) % 8;
        g = h3::map::NewMapGame();
        g.heroes.resize(8), g.towns.resize(10);
        h3::map::PlayerState& p = g.players[size_t(local)];
        h3::map::PlayerTowns& own = g.playerTowns[size_t(local)];
        p.heroes.fill(-1);
        p.heroCount = int8_t(r() % 9);
        for (int i = 0; i < p.heroCount; ++i) p.heroes[size_t(i)] = i;
        p.currentHero = p.heroCount && r() % 5 ? int32_t(r() % uint32_t(p.heroCount)) : -1;
        for (size_t i = 0; i < 8; ++i) {
            RandomArmy(r, g.heroes[i].armyTypes, g.heroes[i].armyCounts);
            g.heroes[i].maxMovement = 1500;
        }
        own.count = int8_t(1 + r() % 10);
        for (size_t i = 0; i < g.towns.size(); ++i) {
            g.towns[i].owner = int8_t(r() % 5 ? local : (local + 1) % 8);
            g.towns[i].garrisonHero = r() % 3 ? -1 : int32_t(r() % 8);
            g.towns[i].visitingHero = -1;
            RandomArmy(r, g.towns[i].garrisonTypes, g.towns[i].garrisonCounts);
            own.towns[i] = int8_t(i);
        }
        p.currentTown = int8_t(r() % 10);
        adv::AdvInputState s;
        s.bottomViewType = r() % 8 == 0 ? int32_t(r() % 7) : 3 + int32_t(r() % 2);
        s.hdPanelSlot = r() % 3 ? int(r() % 7) : -1;
        adv::AdvInputWorld w;
        w.game = &g;
        w.localPlayer = local, w.currentPlayer = current;
        w.topHero = 0, w.topTown = int(r() % 3);
        // A chosen stack is a filled one, as a click leaves it.
        const int32_t* shown = nullptr;
        if (s.bottomViewType == 3 && p.currentHero >= 0) shown = g.heroes[size_t(p.currentHero)].armyTypes;
        if (s.bottomViewType == 4) {
            const h3::game::TownState& t = g.towns[size_t(p.currentTown)];
            shown = t.garrisonHero >= 0 ? g.heroes[size_t(t.garrisonHero)].armyTypes : t.garrisonTypes;
        }
        if (s.hdPanelSlot != -1 && (!shown || shown[s.hdPanelSlot] == -1)) s.hdPanelSlot = -1;
        ui::Message msg;
        msg.id = ui::kMsgWidget;
        static const int kQualifiers[] = {0, 0, 0, 1, 1, 4, 5, 0x20, 0x20, 0x21, 0x24, 0x25, 2};
        qualifier = msg.qualifier = kQualifiers[r() % 13];
        const int where = int(r() % 10);
        msg.codeY = where < 7 ? 1998 + int(r() % 28) : where == 7 ? l.town0 + int(r() % uint32_t(l.towns))
                                                    : where == 8 ? l.portrait0 + int(r() % uint32_t(l.heroes))
                                                                 : int(r() % 70);
        msg.mouseX = width - 800 + 0x266 + int(r() % 176);
        msg.mouseY = (longLists ? 464 : 400) + int(r() % 170);
        handler = int(r() % 8);
        handler = handler < 6 ? 0 : handler - 5;
        yes = r() % 2 != 0, dismiss = r() % 2 != 0;
        Host host;
        host.creatures = &creatures;
        host.yes = yes, host.dismiss = dismiss;
        host.mode1 = h3::mod::Current().hd.quickArmyMode = r() % 2 != 0;
        *HdVar("HD.Option.ArmyMngMode") = host.mode1 ? 1 : 0;

        // HD's lists without a key, and its switch of the five small buttons, are the original's code written again (C1).
        const bool townRow = l.TownSlot(msg.codeY) >= 0;
        const bool heroRow = l.PortraitSlot(msg.codeY) >= 0 || l.LocatorSlot(msg.codeY) >= 0;
        const bool rows = townRow || heroRow;
        const int keys = ui::kModShift | ui::kModControl | ui::kModAlt;
        const bool small = msg.codeY >= 0x3f && msg.codeY <= 0x43;
        if (rows && (handler != 0 || !(qualifier & (heroRow ? int(ui::kModAlt) : keys)))) continue;
        if (small && handler != 0) continue;
        // HD exchanges an empty row of the towns' list (and loses a town); ours does not.
        if (townRow && w.topTown + l.TownSlot(msg.codeY) >= own.count) {
            const auto before = own.towns;
            CHECK(adv::HdSelect(s, w, host, msg) && own.towns == before);
            ++guarded;
            continue;
        }

        rec.Build(g);
        Put(&rec.adv[kBottomType], int32_t(s.bottomViewType));
        Put(&rec.advWindow[kTopHero], 0);
        Put(&rec.advWindow[kTopTown], int32_t(w.topTown));
        At<uint32_t>(kCurrentPlayerPtr) = U(rec.Player(current));
        HdAt<int32_t>(kSlotRva) = s.hdPanelSlot;
        HdAt<int32_t>(kPlaceXRva) = HdAt<int32_t>(kPlaceYRva) = -1;
        int32_t raw[8] = {msg.id, msg.codeX, msg.codeY, msg.qualifier, msg.mouseX, msg.mouseY, 0, 0};
        uint32_t trigger = 0, cell = 0;
        hdLog.clear();
        passed = 0;
        const h3::map::NewMapGame before = g;
        const int beforeSlot = s.hdPanelSlot;
        bool ours = false;
        if (handler == 0) {
            using F = uint32_t(__stdcall*)(void*, void*, void*, void*, void*);
            reinterpret_cast<F>(HdSod() + kSelectRva)(&hook, rec.adv.data(), raw, &trigger, &cell);
            ours = adv::HdSelect(s, w, host, msg);
        } else if (handler == 1) {
            using F = uint32_t(__stdcall*)(void*, void*, void*, void*, void*, void*);
            reinterpret_cast<F>(HdSod() + kDeSelectRva)(&hook, rec.adv.data(), raw, &trigger, &cell, &cell);
            ours = adv::HdDeSelect(s, w, host, msg);
        } else {
            using F = uint32_t(__stdcall*)(void*, void*, void*);
            reinterpret_cast<F>(HdSod() + kRightRva)(&hook, rec.adv.data(), raw);
            ours = adv::HdRightSelect(s, w, host, msg);
        }
        if (s.refused) {
            ++guarded;
            continue;
        }
        ++cases;
        std::string d;
        if (ours != (passed == 0)) d += " taken HD " + std::to_string(passed == 0) + " ours " + std::to_string(ours);
        if (hdLog != host.log) d += " calls HD [" + Join(hdLog) + "] ours [" + Join(host.log) + "]";
        if (handler != 2 && HdAt<int32_t>(kSlotRva) != s.hdPanelSlot)
            d += " slot HD " + std::to_string(HdAt<int32_t>(kSlotRva)) + " ours " + std::to_string(s.hdPanelSlot);
        bool armies = false;
        for (int h = 0; h < 8; ++h) {
            const auto& hs = g.heroes[size_t(h)];
            int32_t a[14];
            std::memcpy(a, rec.Hero(h) + kHeroArmy, sizeof a);
            if (ArmyText(a, a + 7) != ArmyText(hs.armyTypes, hs.armyCounts))
                d += " hero " + std::to_string(h) + " HD" + ArmyText(a, a + 7) + " ours" + ArmyText(hs.armyTypes, hs.armyCounts);
            if (Get<int32_t>(rec.Hero(h) + kHeroMax) != hs.maxMovement) d += " movement";
            armies |= ArmyText(hs.armyTypes, hs.armyCounts) !=
                      ArmyText(before.heroes[size_t(h)].armyTypes, before.heroes[size_t(h)].armyCounts);
        }
        for (size_t i = 0; i < g.towns.size(); ++i) {
            const auto& t = g.towns[i];
            const int32_t* a = reinterpret_cast<const int32_t*>(&rec.towns[i * kTownSize + 0xe0]);
            if (ArmyText(a, a + 7) != ArmyText(t.garrisonTypes, t.garrisonCounts))
                d += " town " + std::to_string(i) + " HD" + ArmyText(a, a + 7) + " ours" + ArmyText(t.garrisonTypes, t.garrisonCounts);
            armies |= ArmyText(t.garrisonTypes, t.garrisonCounts) !=
                      ArmyText(before.towns[i].garrisonTypes, before.towns[i].garrisonCounts);
        }
        if (std::memcmp(rec.Player(local) + 8, p.heroes.data(), sizeof p.heroes)) d += " the heroes' list";
        if (std::memcmp(rec.Player(local) + 0x40, own.towns.data(), 48)) d += " the towns' list";
        // The windows' place.
        const std::string all = Join(hdLog);
        const bool split = all.find("split") != std::string::npos, view = all.find("viewArmy") != std::string::npos;
        if ((split || view) && (HdAt<int32_t>(kPlaceXRva) != width - 0x202 || HdAt<int32_t>(kPlaceYRva) != (split ? 0x107 : 0x121)))
            d += " place " + std::to_string(HdAt<int32_t>(kPlaceXRva)) + "," + std::to_string(HdAt<int32_t>(kPlaceYRva));
        taken += ours, moved += armies;
        dismissed += dismiss && view && armies;
        reordered += p.heroes != before.players[size_t(local)].heroes || own.towns != before.playerTowns[size_t(local)].towns;
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " handler " + std::to_string(handler) + " id " +
                                               std::to_string(msg.codeY) + " qualifier " + std::to_string(qualifier) + " view " +
                                               std::to_string(s.bottomViewType) + " slot " + std::to_string(beforeSlot) + ":" + d);
    }
    ui::SetLayout(savedLayout.w, savedLayout.h);
    ui::SetLongLists(savedLong);
    h3::mod::Current() = savedOptions;
    std::printf("HdAdv_PanelAndLists: %d cases, %d taken, %d changed an army, %d dismissed, %d reordered a list, %d guarded\n",
                cases, taken, moved, dismissed, reordered, guarded);
    CHECK_EQ(bad, 0);
    CHECK(taken > cases / 5 && moved > cases / 40 && dismissed > 0 && reordered > cases / 60 && guarded < cases / 10);
}

// HD.UI.Ext.TownPortalDlg: HD's window itself (HD_SOD 0x01036ce0) against ours over the same towns and the same clicks on
// the rows, the scroll bar and the buttons: the screens, the updates, the chosen town, the towns' visitors and the
// places shown on the radar (0x412ba0).
TEST(HdAdv_TownPortalWindow) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using h3::ui::Message;
    using h3::ui::screens::HdTownPortalWindow;
    constexpr uint32_t kWindowRva = 0x36ce0, kChosenRva = 0x1145c8, kTownsRva = 0x11a238, kHdPlusRva = 0x1167dc,
                       kViewXRva = 0x1168c0, kViewYRva = 0x116884, kUpdateRadar = 0x412ba0, kTeams = 0x1f879,
                       kViewOrigin = 0xe4, kTownName = 0xc4, kHeaderTeams = 0x0d, kTownVisitor = 0x10;
    constexpr int kX = (800 - 0x145) / 2, kY = (600 - 0x237) / 2, kCastleGate = 22, kInferno = 3;
    // The window's own pictures are files of HD's Common folder: HD's loader hooks stay (hd_diff_resources.cpp), with a
    // disk path that has nothing of its own, and ours gets the same folder.
    constexpr uint32_t kSetPath = 0x55a800, kPathString = 0x69e528;
    const bool pictures = scrstand::Screens::pictures != nullptr;  // (whole pictures: the stage has HD's code and files)
    std::optional<hd::OriginalWith> original;
    if (!pictures) original.emplace(std::vector<uint32_t>{0x55aa10, 0x55b22a, 0x55ca26, 0x619691});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    const std::string common = hd::HdDir() + "\\_HD3_Data\\Common", noFolder = common + "\\no such folder\\";
    h3::res::FileOverlay overlay;
    // the stand's folders in HD's order (hd_diff_resources.cpp)
    for (const char* folder : {"\\Common", "\\Common\\Fix.Cosmetic", "\\Common\\Rus.Fonts", "\\Compability\\#sod_en",
                               "\\Packs\\ExchangeHeroesCastle", "\\Packs\\SoD_SP"})
        overlay.AddFolder(hd::HdDir() + "\\_HD3_Data" + folder);
    struct DiskMode {
        h3::res::ResourceContext& ctx;
        h3::res::ResourceContext saved = ctx;
        uint8_t path[16];
        ~DiskMode() {
            ref::SetRefMode(saved.mode);
            std::memcpy(reinterpret_cast<void*>(uintptr_t(kPathString)), path, 16);
            ctx = saved;
        }
    } disk{s.st.ctx};
    std::memcpy(disk.path, reinterpret_cast<void*>(uintptr_t(kPathString)), 16);
    if (!pictures) {
        std::memset(reinterpret_cast<void*>(uintptr_t(kPathString + 4)), 0, 12);
        ref::CallFast<void>(kSetPath, noFolder.c_str());
        ref::SetRefMode(3);
        s.st.ctx.mode = 3, s.st.ctx.diskPrefix = noFolder, s.st.ctx.overlay = &overlay;
    }
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().hd.townPortalDlg = h3::mod::Current().hd.commonFiles = true;
    Keep keep;
    std::vector<uint8_t> advManager(0x400, 0);
    s.st.SetGlobal(kAdvManager, U(advManager.data()));
    calltrap::Traps traps;
    std::vector<uint32_t> hdRadar;
    traps.Add(kUpdateRadar, 6, Conv::Callee, [&](const Call& c) { return hdRadar.push_back(c.A(0)), 0u; });
    std::mt19937 r(0x70b7);
    auto between = [&](int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); };
    int bad = 0, cases = 0, chosen = 0, gates = 0, scrolled = 0, refused = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 6; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {}, g.playerTowns = {}, g.towns.clear();
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        for (int p = 0; p < 8; ++p) g.map.header.raw[kHeaderTeams + size_t(p)] = uint8_t(r() % 3);
        const int count = r() % 8 == 0 ? 0 : between(1, r() % 3 == 0 ? 30 : 12);
        h3::map::PlayerTowns& own = g.playerTowns[size_t(local)];
        for (int k = 0; k < count; ++k) {
            h3::game::TownState t;
            t.type = uint8_t(r() % 3 == 0 ? kInferno : r() % 9);
            t.number = uint8_t(k);
            t.owner = int8_t(r() % 3 ? local : int(r() % 9) - 1);
            t.x = uint8_t(10 + 2 * k), t.y = uint8_t(12 + r() % 40), t.z = int8_t(r() % 2);
            if (r() % 2) t.builtIncluded |= h3::game::BuildingBit(kCastleGate);
            if (r() % 2) t.built |= h3::game::BuildingBit(7), t.builtIncluded |= h3::game::BuildingBit(7);
            t.visitingHero = r() % 4 == 0 ? int32_t(r() % 156) : -1;
            t.name = "Town " + std::to_string(r() % 1000);
            if (t.owner == local && own.count < 48) own.towns[size_t(own.count++)] = int8_t(k);
            g.towns.push_back(t);
        }
        g.players[size_t(local)].townCount = own.count;
        h3::map::PlayerState& me = g.players[size_t(local)];
        me.currentHero = r() % 4 ? int32_t(r() % 8) : -1;
        if (me.currentHero >= 0 && g.heroes.size() > 8 && count && r() % 2) {
            const h3::game::TownState& t = g.towns[r() % g.towns.size()];
            h3::game::HeroState& h = g.heroes[size_t(me.currentHero)];
            h.x = t.x, h.y = t.y, h.z = t.z;
        }
        const bool gate = r() % 3 == 0;
        // `<HD+> = 1`: the Castle Gate's list goes on with the allies' towns. The pictures' stage has the copy's value.
        Keep plus;
        if (!pictures) h3::mod::Current().hd.plus = r() % 2;
        plus.Set(&HdAt<int32_t>(kHdPlusRva), h3::mod::Current().hd.plus);
        s.SetPlayers(local, local, local);
        s.SyncGame();
        for (int p = 0; p < 8; ++p) s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(p)] = uint8_t(p);
        for (int p = 0; p < 8; ++p) s.refGame[kTeams + size_t(p)] = g.map.header.raw[kHeaderTeams + size_t(p)];
        std::vector<std::vector<char>> names;
        for (size_t i = 0; i < g.towns.size(); ++i) {
            const std::string& v = g.towns[i].name;
            names.emplace_back(v.size() + 2, '\0');
            std::memcpy(names.back().data() + 1, v.data(), v.size());
            uint8_t* at = s.RefTown(int(i)) + kTownName;
            std::memset(at, 0, 16);
            Put(at + 4, U(names.back().data() + 1));
            Put(at + 8, uint32_t(v.size())), Put(at + 12, uint32_t(v.size()));
        }
        Put(&advManager[kViewOrigin], uint32_t(0x12345));
        s.Reset(uint32_t(r()));
        // HD keeps the box's picture per player: a player's colours are the same in every case.
        if (!pictures) {
            std::mt19937 colours(uint32_t(0xc0105 + local));
            for (int i = 0; i < 256; ++i) s.st.playerPalette[size_t(i)] = uint16_t(colours());
            for (auto& b : s.st.playerPalette24) b = uint8_t(colours());
            std::memcpy(s.st.refPlayerPalette + 0x1c, s.st.playerPalette.data(), 0x200);
            std::memcpy(s.st.refPlayerPalette24 + 0x1c, s.st.playerPalette24.data(), 0x300);
        }
        Message lost;
        lost.id = h3::ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = between(0, 10); i > 0; --i) {
            Message m;
            const int what = int(r() % 10);
            if (what < 6)
                m.mouseX = kX + between(0x20, 0x120), m.mouseY = kY + 0xa3 + between(0, 9 * 32 - 1);
            else if (what < 8)
                m.mouseX = kX + between(0x115, 0x124), m.mouseY = kY + 0xa3 + between(0, 9 * 32 - 1), ++scrolled;
            else if (what == 8)
                m.mouseX = kX + between(0x20, 0x5f), m.mouseY = kY + between(0x1e3, 0x200);
            else
                m.mouseX = between(0, 799), m.mouseY = between(0, 599);
            m.codeX = m.mouseX, m.codeY = m.mouseY;
            for (int id : {h3::ui::kMsgMouseMove, h3::ui::kMsgLeftDown, h3::ui::kMsgLeftUp}) m.id = id, s.Post(m);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        hdRadar.clear();
        reinterpret_cast<void(__stdcall*)(int)>(HdSod() + kWindowRva)(gate ? 1 : 0);
        const int row = HdAt<int32_t>(kChosenRva);
        int theirs = -1;
        if (row >= 0)
            theirs = At<int8_t>(At<uint32_t>(HdAt<uint32_t>(kTownsRva) + 4 * uint32_t(row)));
        uistand::g_clock = clock0;
        s.world.refused = false;
        std::vector<uint32_t> radar;
        int mine;
        {
            std::vector<int> towns = gate ? h3::ui::screens::HdCastleGateTowns(s.world) : h3::ui::screens::HdTownPortalTowns(s.world);
            HdTownPortalWindow w(s.world, gate, std::move(towns));
            w.showOnRadar = [&](int town) {
                if (town < 0) return radar.push_back(0x12345);
                const h3::game::TownState& t = g.towns[size_t(town)];
                radar.push_back((uint32_t(uint8_t(t.y) - HdAt<int32_t>(kViewYRva)) & 0x3ff) << 16 |
                                (uint32_t(uint8_t(t.x) - HdAt<int32_t>(kViewXRva)) & 0x3ff) | (uint32_t(uint8_t(t.z)) & 0xf) << 26);
            };
            mine = w.Run();
        }
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases, chosen += mine >= 0, gates += gate;
        // The window's id in the manager's dialogReturn is not compared: HD's caller reads the chosen row only.
        std::memcpy(s.st.refWm + 0x38, &s.st.wm->dialogReturn, 4);
        std::string d = s.Compare();
        if (!d.empty() && std::getenv("H3_PROBE_OUT")) {
            d += " local " + std::to_string(local) + " HD's rows " + std::to_string(HdAt<int32_t>(kTownsRva + 4)) + " teams";
            for (int p = 0; p < 8; ++p) d += " " + std::to_string(g.map.header.raw[kHeaderTeams + size_t(p)]) + "/" + std::to_string(s.refGame[kTeams + size_t(p)]);
            for (const h3::game::TownState& t : g.towns) d += " [" + t.name + " " + std::to_string(int8_t(t.owner)) + "]";
        }
        if (d.empty() && theirs != mine) d = "town " + std::to_string(theirs) + "/" + std::to_string(mine);
        if (d.empty() && hdRadar != radar)
            d = "radar " + std::to_string(hdRadar.size()) + "/" + std::to_string(radar.size());
        for (size_t i = 0; d.empty() && i < g.towns.size(); ++i)
            if (Get<int32_t>(s.RefTown(int(i)) + kTownVisitor) != g.towns[i].visitingHero) d = "a town's visitor";
        if (!d.empty())  // debugging (H3_BLIT_SHOTS + H3_PROBE_OUT): both sides' first screens, 800 x 600 words
            if (const char* out = std::getenv("H3_PROBE_OUT"); out && !s.st.refShots.empty() && !s.st.myShots.empty())
                for (int k = 0; k < 2; ++k)
                    if (FILE* f = std::fopen((std::string(out) + std::to_string(c) + (k ? "_our.raw" : "_hd.raw")).c_str(), "wb")) {
                        const std::vector<uint16_t>& shot = (k ? s.st.myShots : s.st.refShots)[0];
                        std::fwrite(shot.data(), 2, shot.size(), f);
                        std::fclose(f);
                    }
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (gate ? " gate" : " portal") + " towns " +
                                               std::to_string(count) + ": " + d);
    }
    h3::mod::Current() = savedOptions;
    std::printf("HdAdv_TownPortalWindow: %d windows (%d castle gates, %d not reproduced), %d towns chosen, %d differ\n", cases,
                gates, refused, chosen, bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > 20 && chosen > 0 && scrolled > 0);
}

// HD's keys of the adventure screen (the call of processKeyPress 0x4089dc -> 0x0101d850) and its question before a whole day
// of digging (processSearch 0x40ebf0 -> 0x0101ac00), run over a stand-in game: what each calls, HD.DimDoor.ShowRect, and
// whether the original digs. HD answers a key only when the original took it.
TEST(HdAdv_KeysAndDig) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kKeysRva = 0x1d850, kDigRva = 0x1ac00, kGuildRva = 0xcab00, kMarketRva = 0xca980, kMenuRva = 0x1b490;
    constexpr uint32_t kKeysCall = 0x4089dc, kSearch = 0x40ebf0, kKeyPress = 0x408ba0;
    constexpr uint32_t kSetPointer = 0x50cea0, kRedraw = 0x417380, kLocalPlayer = 0x4ce670, kNormalDialog = 0x4f6c00;
    constexpr size_t kHeroMovement = 0x4d;
    // The two places go to HD: the call no longer to the original, a jump at the function's entry.
    CHECK_EQ(int(At<uint8_t>(kKeysCall)), 0xe8);
    CHECK(kKeysCall + 5 + At<uint32_t>(kKeysCall + 1) != kKeyPress);
    CHECK_EQ(int(At<uint8_t>(kSearch)), 0xe9);
    calltrap::Traps traps;
    Log hdLog;
    Records rec;
    bool yes = false;
    int local = 0, taken = 0;
    traps.Add(kSetPointer, 2, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("pointer", {c.I(0), c.I(1)})), 0u; });
    traps.Add(kRedraw, 2, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("redraw", {c.I(0) & 0xff, c.I(1) & 0xff})), 0u; });
    traps.Add(kLocalPlayer, 0, Conv::Callee, [&](const Call&) { return U(rec.Player(local)); });
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call&) {
        Put(&rec.wm[0x38], yes ? kYes : kNo);
        return hdLog.push_back("ask to dig"), 0u;
    });
    DWORD old = 0;
    for (uint32_t rva : {kGuildRva, kMarketRva, kMenuRva}) VirtualProtect(HdSod() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(HdSod() + kGuildRva), 0, Conv::Cdecl, [&](const Call&) { return hdLog.push_back("guild"), 0u; });
    traps.Add(U(HdSod() + kMarketRva), 1, Conv::Callee, [&](const Call&) { return hdLog.push_back("market"), 0u; });
    traps.Add(U(HdSod() + kMenuRva), 2, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("menu", {c.I(0), c.I(1)})), 0u; });
    void* key = traps.Thunk(4, Conv::Callee, [&](const Call&) { return uint32_t(taken); });
    void* dig = traps.Thunk(3, Conv::Callee, [&](const Call&) { return hdLog.push_back("dig"), 5u; });
    void* original = key;
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(original); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[16] = {vtable};
    Keep keep;
    keep.Set(&At<int32_t>(kGamePtr), int32_t(U(rec.game.data())));
    keep.Set(&At<int32_t>(kCurrentPlayerPtr), 0);
    keep.Set(&At<int32_t>(kWindowManager), int32_t(U(rec.wm.data())));
    keep.Set(&At<int32_t>(kAdvManager), int32_t(U(rec.adv.data())));
    int32_t* rect = HdVar("HD.DimDoor.ShowRect");
    keep.Set(rect, 0);
    const bool savedRect = h3::mod::HdDimDoorRect();
    h3::map::NewMapGame g;
    g.heroes.resize(8);
    std::mt19937 r(0x1d850);
    using Keys = int(__stdcall*)(void*, void*, ui::Message*, int, int, int);
    using Dig = int(__stdcall*)(void*, void*, int, int, int);
    int bad = 0, counts[4] = {}, asked = 0, dug = 0;
    const int n = test::Cases(8000);
    for (int c = 0; c < n && bad < 6; ++c) {
        local = int(r() % 2);
        const int current = int(r() % 2);
        g.players[size_t(local)].currentHero = r() % 5 ? int(r() % 8) : -1;
        for (int h = 0; h < 8; ++h) {
            g.heroes[size_t(h)].maxMovement = 1500 + 10 * int(r() % 20);
            g.heroes[size_t(h)].movement = r() % 2 ? g.heroes[size_t(h)].maxMovement : int(r() % 1500);
        }
        rec.Build(g);
        for (int h = 0; h < 8; ++h) Put(rec.Hero(h) + kHeroMovement, g.heroes[size_t(h)].movement);
        At<int32_t>(kCurrentPlayerPtr) = int32_t(U(rec.Player(current)));
        yes = r() % 2;
        Host host;
        host.yes = yes;
        adv::AdvInputWorld w;
        w.game = &g, w.localPlayer = local, w.currentPlayer = current;
        *rect = int(r() % 2);
        h3::mod::HdDimDoorRect() = *rect != 0;
        hdLog.clear();
        std::string d;
        if (c % 2) {
            constexpr int kKeys[] = {0x13, 0x22, 0x30, 0x3f};
            ui::Message m;
            m.id = ui::kMsgKeyDown;
            m.codeX = r() % 5 ? kKeys[r() % 4] : int(r() % 0x60);
            m.mouseX = int(r() % 800), m.mouseY = int(r() % 600);
            taken = r() % 6 ? 1 + int(r() % 2) : 0;
            original = key;
            const int result = reinterpret_cast<Keys>(HdSod() + kKeysRva)(hook, rec.adv.data(), &m, 0, 0, 0);
            if (result != taken) d += " result";
            if (taken) adv::HdKeyPressed(w, host, m);
            for (int i = 0; i < 4; ++i) counts[i] += taken && m.codeX == kKeys[i];
            if (!d.empty() || hdLog != host.log || (*rect != 0) != h3::mod::HdDimDoorRect()) d += " key " + std::to_string(m.codeX);
        } else {
            original = dig;
            const int result = reinterpret_cast<Dig>(HdSod() + kDigRva)(hook, rec.adv.data(), -1, 0, 0);
            if (adv::HdMayDig(w, host)) host.log.push_back("dig"), ++dug;
            if (result != (!host.log.empty() && host.log.back() == "dig" ? 5 : 1)) d += " result " + std::to_string(result);
            asked += !host.log.empty() && host.log[0] == "ask to dig";
            if (hdLog != host.log) d += " dig";
        }
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + d + ": HD [" + Join(hdLog) + "] " + std::to_string(*rect) +
                                               " ours [" + Join(host.log) + "] " + std::to_string(h3::mod::HdDimDoorRect()));
    }
    h3::mod::HdDimDoorRect() = savedRect;
    std::printf("HdAdv_KeysAndDig: %d cases; R %d, G %d, B %d, F5 %d; %d times asked, %d dug; %d differ\n", n, counts[0], counts[1],
                counts[2], counts[3], asked, dug, bad);
    CHECK_EQ(bad, 0);
    CHECK(counts[0] > 50 && counts[1] > 50 && counts[2] > 50 && counts[3] > 50 && asked > 50 && dug > 50);
}

// SoD_SP's keys of the adventure screen (its handler 0x10006250 of the call 0x4089dc, whenever the pack is loaded): F9, Shift
// + F9 and Ctrl + F9, F12 and Ctrl + F12 (the option windows) and the digits, single player and not, over random dates: the saves' names, the load list's key and
// the hero's movement and route.
TEST(HdAdv_SodSpKeys) {
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kHandlerRva = 0x6250, kQuickLoadRva = 0x67abc, kPrefixRva = 0x67ac8, kOwnNumbersRva = 0x67ae8,
                       kDefaultNumbersRva = 0x68a88, kNameWindowRva = 0x8920, kFindMeRva = 0x6597c, kDefaultPrefixRva = 0x67498;
    constexpr uint32_t kIsMultiplayer = 0x4ce950, kSaveGame = 0x4beb60, kChat = 0x553c40, kNormalDialog = 0x4f6c00,
                       kGetMobility = 0x4e5000, kGetHero = 0x4317d0, kDate = 0x1f63e, kCurrentPlayerPtr = 0x69ccfc,
                       kGameType = 0x69779c, kSeedTo = 0x419400, kShowRoute = 0x418d30, kHeroDest = 0x35;
    constexpr size_t kNumberBytes = 4000;
    constexpr int kKeyF9 = 0x43, kKeyL = 0x26;
    auto dllAt = [&](uint32_t rva) { return dll + rva; };
    hd::OriginalWith original({});
    calltrap::Traps traps;
    Log hdLog;
    bool multiplayer = false;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    traps.Add(kSaveGame, 5, Conv::Callee, [&](const Call& c) {
        std::string line = std::string("save ") + reinterpret_cast<const char*>(uintptr_t(c.A(0)));
        if (c.A(1) != 1 || c.A(2) != 1 || c.A(3) != 1 || c.A(4) != 0) line += " (other flags)";
        hdLog.push_back(line + "; chat");
        return 1u;
    });
    int chats = 0;
    traps.Add(kChat, 3, Conv::Cdecl, [&](const Call&) { return ++chats, 0u; });
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call&) { return hdLog.push_back("too late"), 0u; });
    traps.Add(kGetMobility, 0, Conv::Callee, [&](const Call& c) { return hdLog.push_back("mobility"), (void)c, uint32_t(kMobility); });
    traps.Add(kSeedTo, 1, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kShowRoute, 3, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("showRoute", {c.I(0), c.I(1), c.I(2)})), 0u; });
    DWORD old = 0;
    VirtualProtect(dllAt(kNameWindowRva), 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(dllAt(kNameWindowRva)), 0, Conv::Callee, [&](const Call&) { return hdLog.push_back("name"), 0u; });
    constexpr uint32_t kOptionsRva = 0x33bc0, kColoursRva = 0x34a80;
    constexpr int kKeyF12 = 0x58;
    int windows = 0;
    for (uint32_t rva : {kOptionsRva, kColoursRva}) {
        VirtualProtect(dllAt(rva), 16, PAGE_EXECUTE_READWRITE, &old);
        traps.Add(U(dllAt(rva)), 0, Conv::Callee,
                  [&, rva](const Call&) { return ++windows, hdLog.push_back(rva == kOptionsRva ? "options" : "colours"), 0u; });
    }
    void* originalKey = traps.Thunk(4, Conv::Callee, [](const Call&) { return 1u; });
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(originalKey); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[16] = {vtable};
    Records rec;
    Keep keep;
    keep.Set(&At<int32_t>(kGamePtr), int32_t(U(rec.game.data())));
    keep.Set(&At<int32_t>(kCurrentPlayerPtr), int32_t(U(rec.Player(0))));
    keep.Set(&At<int32_t>(kGameType), 0);
    keep.Set(&At<int32_t>(kAdvManager), int32_t(U(rec.adv.data())));
    keep.Set(reinterpret_cast<int32_t*>(dllAt(kFindMeRva)), 0);
    keep.Set(reinterpret_cast<int32_t*>(dllAt(kQuickLoadRva)), 0);
    std::memset(dllAt(kOwnNumbersRva), 0, kNumberBytes), std::memset(dllAt(kDefaultNumbersRva), 0, kNumberBytes);
    std::memset(dllAt(kPrefixRva), 0, 32);
    // the pack's own word for the names (std::string of the DLL: the text in place, or its pointer past 15 characters)
    const uint8_t* text = dllAt(kDefaultPrefixRva);
    const std::string word = Get<uint32_t>(text + 20) > 15 ? reinterpret_cast<const char*>(uintptr_t(Get<uint32_t>(text)))
                                                          : reinterpret_cast<const char*>(text);
    h3::map::NewMapGame g;
    g.heroes.resize(8);
    adv::SodSpQuickSaves saves;
    std::mt19937 r(0xf9);
    using Handler = int(__stdcall*)(void*, void*, ui::Message*, int, int, int);
    int bad = 0, saved = 0, loads = 0, late = 0;
    const int n = test::Cases(4000);
    for (int c = 0; c < n && bad < 6; ++c) {
        if (r() % 60 == 0) {
            const std::string prefix = r() % 3 ? "p" + std::to_string(r() % 3) : "";
            // what the name window does on OK: a changed prefix starts its numbers anew
            if (prefix != reinterpret_cast<const char*>(dllAt(kPrefixRva))) std::memset(dllAt(kOwnNumbersRva), 0, kNumberBytes);
            std::memcpy(dllAt(kPrefixRva), prefix.c_str(), prefix.size() + 1);
            saves.SetPrefix(prefix);
        }
        multiplayer = r() % 8 == 0;
        g.date.day = uint16_t(1 + r() % 7), g.date.week = uint16_t(1 + r() % 4);
        g.date.month = uint16_t(r() % 4 ? 1 + r() % 2 : 70 + r() % 4);
        g.players[0].currentHero = r() % 4 ? 0 : -1;
        h3::game::HeroState& h = g.heroes[0];
        h.maxMovement = 1500, h.destX = int16_t(r() % 2 ? 5 : -1), h.destY = h.destX;
        rec.Build(g);
        Put(rec.Hero(0) + kHeroDest, int32_t(h.destX));
        Put(&rec.game[kDate], g.date.day), Put(&rec.game[kDate + 2], g.date.week), Put(&rec.game[kDate + 4], g.date.month);
        ui::Message m;
        m.id = ui::kMsgKeyDown;
        m.codeX = r() % 3 ? (r() % 4 ? kKeyF9 : kKeyF12) : int(r() % 0x10);
        constexpr int kQualifiers[] = {0, 0, 0, ui::kModShift, ui::kModControl, ui::kModAlt, ui::kModShift | ui::kModControl};
        m.qualifier = kQualifiers[r() % std::size(kQualifiers)];
        const ui::Message sent = m;
        hdLog.clear();
        *reinterpret_cast<int32_t*>(dllAt(kQuickLoadRva)) = 0;
        reinterpret_cast<Handler>(dllAt(kHandlerRva))(hook, rec.adv.data(), &m, 0, 0, 0);
        const bool hdLoad = *reinterpret_cast<int32_t*>(dllAt(kQuickLoadRva)) == 1 && m.codeX == kKeyL;
        if (hdLoad) hdLog.push_back("quick load");
        Host host;
        host.saves = &saves, host.game = &g, host.multiplayer = multiplayer, host.defaultPrefix = word;
        adv::AdvInputState s;
        adv::AdvInputWorld w;
        w.game = &g;
        const bool load = adv::SodSpKeyBefore(s, w, host, sent).has_value();
        if (!load) adv::SodSpKeyAfter(s, w, host, sent.codeX);
        for (std::string& e : host.log)
            if (e.rfind("mobility", 0) == 0) e = "mobility";
        std::string d;
        if (Join(host.log) != Join(hdLog)) d = "calls SoD_SP [" + Join(hdLog) + "] ours [" + Join(host.log) + "]";
        if (d.empty() && Get<int32_t>(rec.Hero(0) + kHeroMax) != h.maxMovement) d = "the movement";
        if (d.empty() && load != hdLoad) d = "the load list";
        if (!hdLog.empty()) saved += hdLog[0].rfind("save", 0) == 0, late += hdLog[0] == "too late", loads += hdLoad;
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " key " + std::to_string(sent.codeX) + " qualifier " +
                                               std::to_string(sent.qualifier) + ": " + d);
    }
    std::printf("HdAdv_SodSpKeys: %d keys, %d saves (%d messages), %d too late, %d quick loads, %d differ\n", n, saved, chats, late,
                loads, bad);
    CHECK_EQ(bad, 0);
    CHECK(saved > 100 && saved == chats && late > 0 && loads > 0 && windows > 50);
}

// SoD_SP's handler 0x10006670 of processSelect's call 0x4089ab: clicks on the widgets of the lower right panel with random
// keys held, armies (stacks without creatures among them), turns and panels. Compared: whether the original gets the
// click, the answer, and the route counted and shown anew behind it.
TEST(HdAdv_SodSpPanelSelect) {
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kHandlerRva = 0x6670, kGetHero = 0x4317d0, kLocal = 0x4ce670, kSeedTo = 0x419400, kShowRoute = 0x418d30,
                       kHoverTile = 0x44a750, kHeroDest = 0x35, kSeedingValid = 0x50;
    constexpr int kFirst = 0x7db, kHeroPanel = 3, kOriginal = 7;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    Records rec;
    Keep keep;
    Log hdLog;
    h3::map::NewMapGame g;
    g.heroes.resize(8);
    int local = 0, originals = 0;
    bool changes = false;
    const auto change = [&](int32_t* counts) { counts[2] += 1; };
    traps.Add(kLocal, 0, Conv::Callee, [&](const Call&) { return U(rec.Player(local)); });
    traps.Add(kHoverTile, 0, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kGetHero, 1, Conv::Callee, [&](const Call& c) { return c.I(0) < 0 ? 0u : U(rec.Hero(c.I(0))); });
    traps.Add(kSeedTo, 1, Conv::Callee, [&](const Call&) { return hdLog.push_back("seed"), 0u; });
    traps.Add(kShowRoute, 3, Conv::Callee, [&](const Call& c) { return hdLog.push_back(N("showRoute", {c.I(0), c.I(1), c.I(2)})), 0u; });
    void* select = traps.Thunk(3, Conv::Callee, [&](const Call&) {
        ++originals;
        if (changes) change(reinterpret_cast<int32_t*>(rec.Hero(0) + kHeroArmy + 28));
        return uint32_t(kOriginal);
    });
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(select); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[16] = {vtable};
    keep.Set(&At<int32_t>(kGamePtr), int32_t(U(rec.game.data())));
    keep.Set(&At<int32_t>(kAdvManager), int32_t(U(rec.adv.data())));
    keep.Set(&At<int32_t>(kCurrentPlayerPtr), 0);
    using Handler = int(__stdcall*)(void*, void*, ui::Message*, int, int);
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().sodsp.loaded = true;
    std::mt19937 r(0x6670);
    int bad = 0, eaten = 0, routes = 0;
    const int n = test::Cases(6000);
    for (int c = 0; c < n && bad < 6; ++c) {
        local = int(r() % 2);
        const int current = r() % 6 ? local : 1 - local;
        At<uint32_t>(kCurrentPlayerPtr) = U(rec.Player(current));
        g.players[size_t(local)].currentHero = r() % 8 ? 0 : -1;
        g.players[size_t(1 - local)].currentHero = -1;
        h3::game::HeroState& h = g.heroes[0];
        for (int i = 0; i < 7; ++i) {
            h.armyTypes[i] = r() % 4 ? int32_t(r() % 100) : -1;
            h.armyCounts[i] = r() % 3 ? int32_t(1 + r() % 9) : int32_t(r() % 2) - 1;
        }
        h.destX = int16_t(r() % 3 ? int(r() % 6) : -1), h.destY = h.destX, h.destZ = 0;
        rec.Build(g);
        Put(rec.Hero(0) + kHeroDest, int32_t(h.destX));
        adv::AdvInputState s;
        s.bottomViewType = r() % 8 ? kHeroPanel : int(r() % 6);
        s.seedingValid = 1;
        Put(&rec.adv[kBottomType], s.bottomViewType), Put(&rec.adv[kSeedingValid], int32_t(1));
        ui::Message m;
        m.id = ui::kMsgWidget, m.codeX = r() % 10 ? ui::kEvSelect : ui::kEvRightSelect;
        m.codeY = kFirst - 1 + int(r() % 15);
        constexpr int kQualifiers[] = {0, 1, 4, 5, 0x20, 0x21, 0x24, 0x25, 0x200, 0x201};
        m.qualifier = kQualifiers[r() % std::size(kQualifiers)];
        changes = r() % 5 == 0;
        hdLog.clear(), originals = 0;
        const ui::Message sent = m;
        const int theirs = reinterpret_cast<Handler>(dll + kHandlerRva)(hook, rec.adv.data(), &m, 0, 0);
        // Ours as AdvMain calls it.
        Host host;
        adv::AdvInputWorld w;
        w.game = &g, w.localPlayer = local, w.currentPlayer = current;
        int ours = kOriginal, passed = 1;
        if (sent.codeX == ui::kEvSelect) {
            const adv::SodSpPanelSelect panel(s, w, sent);
            if (panel.Eats()) {
                ours = 0, passed = 0;
            } else {
                if (changes) change(h.armyCounts);
                panel.After(s, host);
            }
        }
        const bool seeded = !hdLog.empty() && hdLog[0] == "seed";
        if (seeded) hdLog.erase(hdLog.begin()), ++routes;
        eaten += originals == 0;
        std::string d;
        if (theirs != ours || originals != passed) d = "the answer " + std::to_string(theirs) + "/" + std::to_string(ours);
        else if (Join(hdLog) != Join(host.log)) d = "calls SoD_SP [" + Join(hdLog) + "] ours [" + Join(host.log) + "]";
        else if (Get<int32_t>(&rec.adv[kSeedingValid]) != s.seedingValid) d = "the route's search kept";
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " widget " + std::to_string(sent.codeY) + " qualifier " +
                                               std::to_string(sent.qualifier) + ": " + d);
    }
    h3::mod::Current() = savedOptions;
    std::printf("HdAdv_SodSpPanelSelect: %d clicks, %d eaten, %d routes counted anew, %d differ\n", n, eaten, routes, bad);
    CHECK_EQ(bad, 0);
    CHECK(eaten > 20 && routes > 100);
}

// The adventure screen's texts, each made by the mods' own handler and by ours: SoD_SP's numbers (the resource bar, a box's icon,
// a quest's resources), its coordinates and the way's cost in the status line; HD's artifact names, the movement points of a
// hero of the list and of its movement bar.
TEST(HdAdv_Texts) {
    uint8_t* pack = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!pack || !HdSod()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    constexpr uint32_t kRightSelectCall = 0x408955;  // advManager::main's processRightSelect
    hd::OriginalWith original({0x55aa10, 0x55b22a, 0x55ca26, 0x619691, kRightSelectCall});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("game data only");
    constexpr uint32_t kBarRva = 0xae20, kIconRva = 0xa7d0, kQuestRva = 0xa880, kCoordinatesRva = 0xa3d0, kHeldRva = 0x66670,
                       kNumbersOptionRva = 0x66693, kCoordinatesOptionRva = 0x6669b;
    constexpr uint32_t kArtifactRva = 0xb5280, kHoverRva = 0xbd4c0;
    constexpr uint32_t kText = 0x697428, kIsMultiplayer = 0x4ce950, kGetCell = 0x4086d0, kGetHero = 0x4317d0, kSeedTo = 0x419400,
                       kPathCell = 0x42ecc0, kLocalPlayer = 0x4ce670, kHitWidget = 0x5ff970, kClassName = 0x4d91e0,
                       kBroadcast = 0x5ff400, kUpdateScreen = 0x603190, kDialog = 0x4f6c00, kLastHover = 0x65f228,
                       kArtifactTraits = 0x660b68, kObjectNames = 0x6a7a68;
    constexpr size_t kCostAt = 0x18, kNewmap = 0x5c, kNewmapSize = 0xd4, kHoverPoint = 0xe8;
    auto& texts = h3::content::Texts();
    const std::string language = texts.Language(), gameLanguage = texts.GameLanguage();
    texts.SetGameLanguage("ru");
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);  // <checkout>/build/<configuration>/tests/h3_hdstand.exe
    std::string folder = exe;
    for (int up = 0; up < 4; ++up) folder = folder.substr(0, folder.find_last_of("\\/"));
    texts.LoadFolder(h3::content::kCoreOwner, folder + "\\lang");
    CHECK(texts.Find(h3::content::kCoreOwner, "hd.movement.line") != nullptr);
    // the language the text of HD's own is in: ours is compared in the same one
    auto speak = [&](const char* theirs) {
        const bool russian = std::any_of(theirs, theirs + std::strlen(theirs), [](char c) { return uint8_t(c) >= 0x80; });
        texts.SetLanguage(russian ? "ru" : "en");
    };
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().sodsp.loaded = h3::mod::Current().sodsp.resourcesFormat = h3::mod::Current().sodsp.adventureCoordinates = true;
    h3::mod::Current().hd.textColors = h3::mod::Current().hd.advMovementHints = true;
    pack[kNumbersOptionRva] = pack[kCoordinatesOptionRva] = 1;
    calltrap::Traps traps;
    Records rec;
    Keep keep;
    std::mt19937 r(0x7e57);
    std::vector<uint8_t> newmap(0x200, 0), cellBytes(0x40, 0), path(0x40, 0);
    uint8_t* shownHero = nullptr;
    int widget = -1;
    std::string box;
    int boxType = 0;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kGetCell, 3, Conv::Callee, [&](const Call&) { return U(cellBytes.data()); });
    traps.Add(kGetHero, 1, Conv::Callee, [&](const Call&) { return U(shownHero); });
    traps.Add(kSeedTo, 1, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kPathCell, 2, Conv::Callee, [&](const Call&) { return U(path.data()); });
    traps.Add(kLocalPlayer, 0, Conv::Callee, [&](const Call&) { return U(rec.Player(0)); });
    traps.Add(kHitWidget, 2, Conv::Callee, [&](const Call&) { return uint32_t(widget); });
    traps.Add(kClassName, 0, Conv::Callee, [](const Call&) { return U("Knight"); });
    traps.Add(kBroadcast, 4, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kUpdateScreen, 4, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kDialog, 10, Conv::Callee, [&](const Call& c) {
        box = reinterpret_cast<const char*>(uintptr_t(c.ecx)), boxType = int(c.edx);
        return 0u;
    });
    void* nothing = traps.Thunk(4, Conv::Callee, [](const Call&) { return 0u; });
    void* draw = traps.Thunk(3, Conv::Callee, [](const Call&) { return 0u; });
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(nothing); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[32] = {vtable};
    char* text = &At<char>(kText);
    using LoHook = int(__stdcall*)(void*, void*);
    int bad = 0, commas = 0, priced = 0, moved = 0, named = 0;
    auto check = [&](const std::string& what, const std::string& theirs, const std::string& mine) {
        if (theirs != mine && ++bad <= 8) test::Fail(__FILE__, __LINE__, what + ": the mod \"" + theirs + "\" ours \"" + mine + "\"");
    };
    const int n = test::Cases(4000);
    for (int c = 0; c < n; ++c) {
        // --- the numbers
        static const int32_t kEdges[] = {0, 1, 999, 1000, 1001, 9999, 10000, 999999, 1000000, 1000999, 99999999, 100000000,
                                         999999999, 1000000000, 1234567890, 2147483647, -1, -999, -1000, -1234567};
        const int32_t v = c < int(std::size(kEdges)) ? kEdges[c] : int32_t(r()) >> (r() % 31);
        struct GameString {
            uint32_t allocator = 0;
            const char* data = nullptr;
            uint32_t size = 0, capacity = 0;
        } made;
        uint32_t frame[16] = {}, context[16] = {};
        frame[2] = uint32_t(v);
        context[4] = U(frame);
        std::strcpy(text, "-");
        const bool bar = reinterpret_cast<LoHook>(pack + kBarRva)(hook, context) == 0;
        check("bar " + std::to_string(v), bar ? text : "original",
              v > h3::mod::kSodSpPlainNumber ? h3::mod::SodSpBarNumber(v) : "original");
        frame[0] = U(&made);
        const bool icon = reinterpret_cast<LoHook>(pack + kIconRva)(hook, context) == 0;
        check("icon " + std::to_string(v), icon ? std::string(made.data, made.size) : "original",
              v > h3::mod::kSodSpPlainNumber ? h3::mod::SodSpCommas(v) : "original");
        made = {}, frame[3] = U("Wood");
        const bool quest = v > 0 && reinterpret_cast<LoHook>(pack + kQuestRva)(hook, context) == 0;
        check("quest " + std::to_string(v), quest ? std::string(made.data, made.size) : "original",
              v > h3::mod::kSodSpPlainNumber ? h3::mod::SodSpCommas(v) + " Wood" : "original");
        commas += bar && icon && quest;

        // --- the status line of a map's cell
        h3::map::NewMapGame g;
        g.heroes.resize(8);
        h3::game::HeroState& h = g.heroes[0];
        h.id = 0;
        const int size = 36 * (1 + int(r() % 4));
        const h3::ui::advmap::Point at = h3::ui::advmap::Point::Make(int(r() % 160) - 4, int(r() % 160) - 4, int(r() % 2));
        h.x = int16_t(r() % 5 ? r() % 144 : uint32_t(at.x)), h.y = int16_t(r() % 5 ? r() % 144 : uint32_t(at.y));
        h.z = int16_t(r() % 4 ? at.z : 1 - at.z);
        if (r() % 3 == 0) h.flags |= 0x40000;
        h.movement = int32_t(r() % 3000), h.maxMovement = int32_t(r() % 3000);
        std::snprintf(h.name, sizeof h.name, "Hero%d", int(r() % 100));
        g.players[0].currentHero = r() % 6 ? 0 : -1;
        rec.Build(g);
        Put(rec.Hero(0), int16_t(h.x)), Put(rec.Hero(0) + 2, int16_t(h.y)), Put(rec.Hero(0) + 4, int16_t(h.z));
        std::memcpy(rec.Hero(0) + 0x23, h.name, sizeof h.name), Put(rec.Hero(0) + 0x4d, h.movement), Put(rec.Hero(0) + 0x49, h.maxMovement);
        Put(rec.Hero(0) + 0x105, uint32_t(h.flags));
        shownHero = g.players[0].currentHero == 0 ? rec.Hero(0) : nullptr;
        h3::map::MapCell cell;
        static const int kTypes[] = {8, 0x22, 0x55, 3, 5, 0, 54};
        cell.terrain = uint8_t(r() % 2 ? 8 : r() % 10);
        cell.objectType = int16_t(kTypes[r() % std::size(kTypes)]);
        cell.objectSubtype = int16_t(r() % 129);
        cell.flags = uint16_t(r());
        cellBytes[4] = cell.terrain, Put(&cellBytes[0xc], cell.flags);
        Put(&cellBytes[0x1e], int16_t(cell.objectType)), Put(&cellBytes[0x22], int16_t(cell.objectSubtype));
        const bool visited = r() % 4 != 0, alt = r() % 2;
        const uint16_t cost = uint16_t(r() % 5000);
        path[4] = visited, Put(&path[kCostAt], cost);
        Put(&newmap[kNewmapSize], int32_t(size));
        Put(rec.adv.data() + kNewmap, U(newmap.data()));
        Put(rec.adv.data() + kHoverPoint, uint32_t(at.x & 0x3ff) | uint32_t(at.y & 0x3ff) << 16 | uint32_t(at.z & 1) << 26);
        Keep now;
        now.Set(&At<int32_t>(kAdvManager), int32_t(U(rec.adv.data())));
        now.Set(&At<int32_t>(kGamePtr), int32_t(U(rec.game.data())));
        now.Set(&At<int32_t>(kCurrentPlayerPtr), int32_t(U(rec.Player(0))));
        *reinterpret_cast<int32_t*>(pack + kHeldRva) = alt ? 0x20 : int(r() % 2);
        std::strcpy(text, "Forest");
        reinterpret_cast<LoHook>(pack + kCoordinatesRva)(hook, context);
        const std::string line = text;
        speak(text);
        h3::ui::advmap::AdvMapWorld w;
        w.game = &g, w.mapWidth = size, w.localPlayer = 0, w.currentHero = g.players[0].currentHero;
        h3::ui::advmap::HoverWorld hover;
        hover.altHeld = alt;
        hover.movementCost = [&](h3::ui::advmap::Point) { return visited ? std::optional<int32_t>(cost) : std::nullopt; };
        check("cell " + std::to_string(c) + " terrain " + std::to_string(cell.terrain) + " type " + std::to_string(cell.objectType) + " flags " + std::to_string(cell.flags) + " boat " + std::to_string((h.flags & 0x40000) != 0), line, h3::ui::advmap::SodSpRolloverText("Forest", w, hover, cell, at));
        priced += line.find("Forest") == std::string::npos;

        // --- HD's artifact on the map
        context[3] = U(cellBytes.data()), context[7] = context[8] = 0;
        std::strcpy(text, "-");
        const bool artifact = reinterpret_cast<LoHook>(HdSod() + kArtifactRva)(hook, context) == 0;
        CHECK_EQ(artifact, cell.objectType == 5);
        if (artifact) {
            const char* name = At<const char*>(At<uint32_t>(kArtifactTraits) + 0x20u * uint32_t(cell.objectSubtype));
            check("artifact " + std::to_string(cell.objectSubtype), text,
                  std::string(At<const char*>(kObjectNames)) + " (" + (name ? name : "(null)") + ")");
            ++named;
        }

        // --- HD's movement points
        rec.Build(g);
        std::memcpy(rec.Hero(0) + 0x23, h.name, sizeof h.name), Put(rec.Hero(0) + 0x4d, h.movement), Put(rec.Hero(0) + 0x49, h.maxMovement);
        Put(rec.Player(0) + 8, int32_t(0));  // the list's first hero
        std::vector<uint8_t> window(0x100, 0), edit(0x100, 0), rollover(0x40, 0);
        void* windowTable[8] = {};
        windowTable[0x14 / 4] = draw;
        Put(window.data(), U(windowTable)), Put(&window[0x58], U(edit.data())), Put(&window[0x60], U(rollover.data()));
        now.Set(&At<int32_t>(kLastHover), -5);
        widget = *HdVar(c % 2 ? "HD.AdvMgr.ID20" : "HD.AdvMgr.ID15");
        std::strcpy(text, "-");
        reinterpret_cast<int(__stdcall*)(void*, void*, int, int)>(HdSod() + kHoverRva)(hook, window.data(), 0, 0);
        const std::string hint = text;
        speak(text);
        char start[128];
        std::snprintf(start, sizeof start, s.world.General(16), h.name, "Knight");
        check("movement line", hint, start + h3::content::CoreGameText("hd.movement.line", {{"now", std::to_string(h.movement)},
                                                                                             {"max", std::to_string(h.maxMovement)}}));
        ui::Message m;
        m.codeY = *HdVar("HD.AdvMgr.ID20");
        box.clear();
        // Through the call in the image, as HD.TE hooks it (its handler 0x010bd8a0).
        ref::CallThis<int>(ref::Addr{kRightSelectCall + 5 + At<uint32_t>(kRightSelectCall + 1), 0},
                           static_cast<void*>(window.data()), static_cast<void*>(&m));
        std::string shown;  // the game's text drawing leaves out a carriage return
        for (char ch : box)
            if (ch != '\r') shown += ch;
        check("movement box", shown + std::to_string(boxType),
              h.name + std::string("\n\n") + h3::content::CoreGameText("hd.movement.box", {{"now", std::to_string(h.movement)},
                                                                                          {"max", std::to_string(h.maxMovement)}}) + "4");
        moved += !box.empty();
    }
    h3::mod::Current() = savedOptions;
    texts.SetLanguage(language), texts.SetGameLanguage(gameLanguage);
    std::printf("HdAdv_Texts: %d rounds, %d numbers with commas, %d ways priced, %d artifacts, %d boxes, %d differ\n", n, commas, priced,
                named, moved, bad);
    CHECK_EQ(bad, 0);
    CHECK(commas > 0 && priced > 0 && named > 0 && moved > 0);
}

// HD.UI.MapGrid's handler (0x01037ce0) with the game's own darkening on a random 16-bit picture, at several screen sizes,
// on and off, against ours.
TEST(HdAdv_MapGrid) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kGridRva = 0x37ce0, kGrowWRva = 0x116b2c, kGrowHRva = 0x1168a4, kScreenAt = 0x40;
    hd::OriginalWith original({});
    uistand::PrepareImageDecoders();  // the 565 masks
    std::mt19937 r(0x6d1d);
    int bad = 0, changed = 0;
    const bool saved = h3::mod::HdDrawMapGrid();
    for (const auto& [w, h] : {std::pair{800, 600}, {1024, 768}, {1280, 720}, {1366, 768}, {1707, 1067}, {1920, 1080}})
        for (int on = 0; on < 2; ++on) {
            std::vector<uint16_t> theirs(size_t(w) * size_t(h));
            for (uint16_t& p : theirs) p = uint16_t(r());
            const std::vector<uint16_t> before = theirs;
            ui::Bitmap16 mine(w, h);
            for (int y = 0; y < h; ++y) std::memcpy(mine.Map(0, y), &before[size_t(y) * size_t(w)], size_t(w) * 2);
            uistand::RefBitmap screen;
            screen.Set(w, h, w * 2, theirs.data());
            std::vector<uint8_t> manager(0x80, 0);
            Put(&manager[kScreenAt], U(screen.raw));
            Keep keep;
            keep.Set(&At<int32_t>(kWindowManager), int32_t(U(manager.data())));
            keep.Set(&HdAt<int32_t>(kGrowWRva), w - 800), keep.Set(&HdAt<int32_t>(kGrowHRva), h - 600);
            keep.Set(HdVar("HD.DrawMapGrid"), on);
            void* hook[32] = {};
            uint32_t context[16] = {};
            reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + kGridRva)(hook, context);
            h3::mod::HdDrawMapGrid() = on != 0;
            ui::advmap::DrawMapGrid(mine, w - 800, h - 600);
            int differ = 0;
            for (int y = 0; y < h; ++y) differ += std::memcmp(mine.Map(0, y), &theirs[size_t(y) * size_t(w)], size_t(w) * 2) != 0;
            changed += theirs != before;
            CHECK_EQ(theirs != before, on != 0);
            if (differ && ++bad)
                test::Fail(__FILE__, __LINE__, std::to_string(w) + "x" + std::to_string(h) + (on ? " on: " : " off: ") +
                                                   std::to_string(differ) + " rows differ");
        }
    h3::mod::HdDrawMapGrid() = saved;
    std::printf("HdAdv_MapGrid: %d grids drawn, %d differ\n", changed, bad);
    CHECK_EQ(bad, 0);
}

// ---- SoD_SP's search on the map (Ctrl + F) ----

namespace {
constexpr uint32_t kFindState = 0x65978, kFindWindow = 0x131c0, kFindSearch = 0x11ea0, kFindShow = 0x11d80, kFindName = 0x120e0,
                   kFindTexts = 0x674f8, kFindTextSize = 0x18, kFeatureBytes = 0x666d8, kDoModalThunk = 0x398e0;
uint8_t* SodSp() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")); }
int32_t& FindField(uint32_t at) { return *reinterpret_cast<int32_t*>(SodSp() + kFindState + at); }

// Our texts of the search (lang/) in the language of the pack's own (std::string of the DLL), which they must equal.
class FindTexts {
public:
    FindTexts() {
        static const char* const kKeys[] = {"everywhere", "everywhereHint", "object", "stop", "events", "found", "tellNone",
                                            "tellNoneHint", "none"};
        h3::content::Texts().LoadFolder(h3::content::kCoreOwner, std::string(H3_REPO_DIR) + "/lang");
        for (const char* language : {"en", "ru"}) {
            h3::content::Texts().SetLanguage(language), h3::content::Texts().SetGameLanguage(language);
            std::string d;
            for (size_t i = 0; i < std::size(kKeys); ++i) {
                const uint8_t* t = SodSp() + kFindTexts + kFindTextSize * i;
                const std::string theirs = Get<uint32_t>(t + 20) > 15 ? reinterpret_cast<const char*>(uintptr_t(Get<uint32_t>(t)))
                                                                      : reinterpret_cast<const char*>(t);
                const std::string ours = h3::content::CoreGameText(std::string("sodsp.find.") + kKeys[i]);
                if (theirs != ours) d += std::string(" ") + kKeys[i] + " [" + theirs + "] / [" + ours + "]";
            }
            difference += std::string(language) + ":" + d + "; ";
            same = d.empty();
            if (same) break;
        }
    }
    ~FindTexts() { h3::content::Texts() = saved; }
    h3::content::TextStore saved = h3::content::Texts();
    bool same = false;
    std::string difference;
};

// SoD_SP is on for ours while a test lives.
struct FindOptions {
    const h3::mod::Options saved = h3::mod::Current();
    FindOptions() { h3::mod::Current().sodsp.loaded = h3::mod::Current().hd.commonFiles = true; }
    ~FindOptions() { h3::mod::Current() = saved; }
};
// The status bar's picture is HD's loose file: HD's own loader reads it before the test takes HD's patches out, then the
// image's GetBitmap816 gives it while a StatusPicture lives.
constexpr uint32_t kGetBitmap816 = 0x55aa10;
void* StatusPictureOfHd() {
    hd::OriginalWith loader({kGetBitmap816});
    scrstand::Screens s;  // the image's archives
    static void* const kept =
        s.Ok() ? reinterpret_cast<void*(__fastcall*)(const char*)>(uintptr_t(kGetBitmap816))("HD_TStat.pcx") : nullptr;
    return kept;
}
class StatusPicture {
public:
    explicit StatusPicture(void* picture) {
        picture_ = static_cast<uint8_t*>(picture);
        std::memcpy(entry_, At(), 5);
        const uint32_t to = U(reinterpret_cast<const void*>(&Serve)) - (kGetBitmap816 + 5);
        jump_[0] = 0xe9;
        std::memcpy(jump_ + 1, &to, 4);
        DWORD old = 0;
        VirtualProtect(At(), 5, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(At(), jump_, 5);
    }
    ~StatusPicture() { std::memcpy(At(), entry_, 5); }

private:
    static uint8_t* At() { return reinterpret_cast<uint8_t*>(uintptr_t(kGetBitmap816)); }
    static void* __fastcall Serve(const char* name) {
        constexpr size_t kReferences = 0x18;
        if (picture_ && _stricmp(name, "HD_TStat.pcx") == 0) {
            int32_t n;
            std::memcpy(&n, picture_ + kReferences, 4), ++n, std::memcpy(picture_ + kReferences, &n, 4);
            return picture_;
        }
        std::memcpy(At(), entry_, 5);
        void* r = reinterpret_cast<void*(__fastcall*)(const char*)>(uintptr_t(kGetBitmap816))(name);
        std::memcpy(At(), jump_, 5);
        return r;
    }
    static inline uint8_t* picture_ = nullptr;
    static inline uint8_t entry_[5], jump_[5];
};
// The two pictures of SoD_SP.lod in the image's cache: the archive stands in for its first sprite archive while they
// load (ours opens the archive itself).
std::string FindArchive() { return hd::HdDir() + "\\_HD3_Data\\Packs\\SoD_SP\\SoD_SP.lod"; }
bool LoadFindSprites() {
    constexpr int kMode = 1;  // Armageddon's Blade and Shadow of Death
    constexpr uint32_t kGetSprite = 0x55c9c0, kLodArrayOperand = 0x559396;
    const int modeWas = ref::RefMode();
    uint8_t* lod = reinterpret_cast<uint8_t*>(uintptr_t(
        At<uint32_t>(kLodArrayOperand) + ref::addr::kLodStride * h3::res::LodSet::ListItem(kMode, h3::res::LodList::Sprites, 0)));
    uint8_t was[ref::addr::kLodStride];
    std::memcpy(was, lod, sizeof was);
    ref::CallThis<void*>(ref::addr::kLodCreate, lod, "SoD_SP.lod");
    ref::CallThis<int>(ref::addr::kLodLoad, lod + 4, FindArchive().c_str(), 0);
    ref::SetRefMode(kMode);
    const auto get = reinterpret_cast<void*(__fastcall*)(const char*)>(uintptr_t(kGetSprite));
    const bool there = get("FindMe.def") && get("FMEvent.def");
    ref::SetRefMode(modeWas);
    std::memcpy(lod, was, sizeof was);
    return there;
}

// The port's names as the game sets them up.
struct FindNames {
    ui::advmap::HoverTexts texts;
    std::vector<std::string> banks;
    bool ok = false;
    explicit FindNames(const h3::game::GameDatabase& db) {
        ok = ui::advmap::HoverTextsFrom(db.texts, texts);
        texts.spells = &db.spells;
        for (const auto& b : db.creatureBanks) banks.push_back(b.name);
        texts.bankNames = &banks;
    }
};
std::vector<int> FindIds() {
    using W = ui::screens::SodSpFindWindow;
    std::vector<int> ids = {0, 1, 0x64, 0x102, 999, W::kEverywhere, 1001, W::kTellNone, W::kEvents, W::kOk};
    for (int i = 0; i < W::kObjects; ++i) ids.push_back(W::kObject0 + i);
    return ids;
}
// The session's search as the DLL has it.
std::string FindStateDiff(const h3::mod::SodSpFind& f) {
    const uint32_t from = uint32_t(FindField(0x28)), to = uint32_t(FindField(0x2c));
    std::string d;
    const auto check = [&](const char* name, int theirs, int ours) {
        if (theirs != ours) d += std::string(" ") + name + " " + std::to_string(theirs) + "/" + std::to_string(ours);
    };
    check("everywhere", FindField(0), f.everywhere), check("browsing", FindField(4), f.browsing);
    check("findMe", FindField(8), h3::mod::SodSpSessionState().findMe), check("tellNone", FindField(0xc), f.tellNone);
    check("type", FindField(0x10), f.type), check("chosen", FindField(0x14), f.chosen), check("subtype", FindField(0x18), f.subtype);
    check("count", FindField(0x1c), f.count), check("at", FindField(0x20), f.at);
    check("found", int((to - from) / 4), int(f.found.size()));
    if (d.empty() && !f.found.empty() && std::memcmp(reinterpret_cast<void*>(uintptr_t(from)), f.found.data(), to - from) != 0)
        d = " the found places";
    return d;
}
// The click's sample (0x1003b380 plays it by the game's sound manager, which the stand has not).
void TrapClick(calltrap::Traps& traps, int& clicks) {
    constexpr uint32_t kClick = 0x3b380;
    DWORD old = 0;
    VirtualProtect(SodSp() + kClick, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(SodSp() + kClick), 0, Conv::Callee, [&clicks](const Call&) { return ++clicks, 0u; });
}
void ClearFind() {
    for (uint32_t at : {0u, 4u, 8u, 0x1cu, 0x20u}) FindField(at) = 0;
    for (uint32_t at : {0xcu, 0x10u, 0x14u, 0x18u}) FindField(at) = -1;
    FindField(0x2c) = FindField(0x28);
    h3::mod::SodSpSessionState().find = {}, h3::mod::SodSpSessionState().findMe = 0;
}
}  // namespace

// The window: every picture's name and kind, then random input to 0x100131c0 and ours. The search itself is a number the
// test gives.
TEST(HdAdv_SodSpFindWindow) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    using ui::screens::SodSpFindWindow;
    const FindOptions options;
    const bool pictures = scrstand::Screens::pictures != nullptr;  // (whole pictures: the stage has the mods' code and files)
    void* const status = pictures ? nullptr : StatusPictureOfHd();
    std::optional<hd::OriginalWith> original;
    if (!pictures) original.emplace(std::vector<uint32_t>{});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    CHECK(pictures || status != nullptr);
    std::optional<StatusPicture> picture;
    if (!pictures) picture.emplace(status);
    h3::res::FileOverlay common;  // the status bar's picture for ours
    common.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
    if (!pictures) s.st.ctx.overlay = &common;
    CHECK(LoadFindSprites());
    FindNames names(s.port.db);
    CHECK(names.ok);
    const FindTexts texts;
    if (!texts.same) test::Fail(__FILE__, __LINE__, texts.difference);
    ClearFind();
    SodSp()[kFeatureBytes] = 0, h3::mod::SodSpSessionState().features[0] = 0;
    int badNames = 0;
    for (int id : FindIds()) {
        const std::string theirs = reinterpret_cast<const char*(__fastcall*)(int)>(SodSp() + kFindName)(id);
        const bool object = id >= SodSpFindWindow::kObject0 && id < SodSpFindWindow::kObject0 + SodSpFindWindow::kObjects;
        const std::string ours = ui::screens::SodSpFindName(names.texts, id);
        if ((object || id <= 999) && theirs != ours && ++badNames)
            test::Fail(__FILE__, __LINE__, "name " + std::to_string(id) + ": " + theirs + " / " + ours);
    }
    calltrap::Traps traps;
    int found = 0, clicks = 0;
    DWORD old = 0;
    for (uint32_t at : {kFindSearch, kFindShow}) VirtualProtect(SodSp() + at, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(SodSp() + kFindSearch), 0, Conv::Callee, [&](const Call&) { return uint32_t(found); });
    traps.Add(U(SodSp() + kFindShow), 0, Conv::Callee, [](const Call&) { return 0u; });
    TrapClick(traps, clicks);
    std::mt19937 r(0x131c0);
    const auto between = [&](int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); };
    constexpr int kX = (800 - 0x1f2) >> 1, kY = (600 - 0x25f) >> 1;
    int bad = 0, cases = 0, refused = 0;
    std::map<int, int> chosen;
    const int n = test::Cases(300);
    for (int c = 0; c < n && bad < 6; ++c) {
        s.world.playerIsLocal = {};
        const int local = int(r() % 8);
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        ui::Message lost;
        lost.id = ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = between(1, 9); i > 0; --i) {
            ui::Message m;
            const int what = int(r() % 10), button = int(r() % 4);
            if (what < 5) m.mouseX = kX + between(0x13, 0x1de), m.mouseY = kY + between(0x23, 0x20f);
            else if (what < 9) m.mouseX = kX + std::array{0x13, 0x43, 0x1a3, 0xd8}[size_t(button)] + between(0, 0x1d), m.mouseY = kY + between(0x21f, 0x236);
            else m.mouseX = between(0, 799), m.mouseY = between(0, 599);
            m.codeX = m.mouseX, m.codeY = m.mouseY;
            m.id = ui::kMsgMouseMove, s.Post(m);
            const int click = int(r() % 6);
            if (click < 2 || what >= 5) m.id = ui::kMsgLeftDown, s.Post(m), m.id = ui::kMsgLeftUp, s.Post(m);
            else if (click == 2) m.qualifier = ui::kModRight, m.id = ui::kMsgRightDown, s.Post(m), m.id = ui::kMsgRightUp, s.Post(m);
        }
        s.escapeWhenDone = true;
        s.escapeKey = 0x1c;  // the OK button's key
        const uint32_t clock0 = uint32_t(r());
        found = int(r() % 3);
        uistand::g_clock = clock0;
        clicks = 0;
        const int clicksWere = s.st.host.clickSounds;
        reinterpret_cast<void(__cdecl*)()>(SodSp() + kFindWindow)();
        uistand::g_clock = clock0;
        s.world.refused = false;
        Host host;
        const int pointerFrame = At<int32_t>(At<uint32_t>(0x6992b0) + 0x50), pointerSet = At<int32_t>(At<uint32_t>(0x6992b0) + 0x4c);
        host.find = [&](h3::mod::SodSpFind& f, std::string& name) -> std::optional<int32_t> {
            SodSpFindWindow(s.world, f, names.texts, FindArchive()).Run(pointerFrame, pointerSet);
            if (f.type == -1) return std::nullopt;
            name = ui::screens::SodSpFindName(names.texts, f.chosen);
            return found;
        };
        host.box = [&](const std::string& text, int type) {
            ui::screens::NormalDialogArgs a;
            a.text = text, a.type = type;
            s.host.NormalDialog(a);
        };
        adv::AdvInputState state;
        adv::AdvInputWorld w;
        w.game = &s.game;
        adv::SodSpFindOnMap(state, w, host);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases, ++chosen[FindField(0x10)];
        std::memcpy(s.st.refWm + 0x38, &s.st.wm->dialogReturn, 4);  // nobody reads it
        // Every window of SoD_SP pauses the video while it is open; the adventure map plays none.
        s.refCalls.erase(std::remove_if(s.refCalls.begin(), s.refCalls.end(),
                                        [](const std::string& call) { return call == "videoPause" || call == "videoResume"; }),
                         s.refCalls.end());
        std::string d = s.Compare();
        if (d.empty()) d = FindStateDiff(h3::mod::SodSpSessionState().find);
        if (d.empty() && clicks != s.st.host.clickSounds - clicksWere)
            d = "clicks " + std::to_string(clicks) + "/" + std::to_string(s.st.host.clickSounds - clicksWere);
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    if (!pictures) s.st.ctx.overlay = nullptr;
    ClearFind();
    std::printf("HdAdv_SodSpFindWindow: %d windows (%d not reproduced), %d kinds of objects chosen, %d nothing, %d differ, %d names differ\n",
                cases, refused, int(chosen.size()) - 1, chosen[-1], bad, badNames);
    CHECK_EQ(bad, 0);
    CHECK_EQ(badNames, 0);
    CHECK(cases > n / 2 && chosen.size() > 10 && chosen[-1] > 0);
}

// The search over random maps and the keys that go through what was found (the key handler 0x10006250).
TEST(HdAdv_SodSpFind) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    using ui::screens::SodSpFindWindow;
    constexpr uint32_t kHandlerRva = 0x6250;
    constexpr size_t kCellSize = 0x26, kDwellingSize = 0x5c;
    constexpr int kSize = 36;
    const FindOptions options;
    hd::OriginalWith original({});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    CHECK(LoadFindSprites());
    FindNames names(s.port.db);
    const FindTexts texts;
    if (!texts.same) test::Fail(__FILE__, __LINE__, texts.difference);
    ClearFind();
    std::vector<uint8_t> advManager(0x400, 0), mouse(0x100, 0);
    s.st.SetGlobal(kAdvManager, U(advManager.data()));
    s.st.SetGlobal(0x6992b0, U(mouse.data()));
    calltrap::Traps traps;
    Log log;
    int id = 0, windows = 0;
    bool multiplayer = false;
    DWORD old = 0;
    VirtualProtect(SodSp() + kDoModalThunk, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(SodSp() + kDoModalThunk), 1, Conv::Callee, [&](const Call& c) {
        ++windows;
        if (id) {
            ui::Message m;
            m.id = ui::kMsgWidget, m.codeX = ui::kEvDeselect, m.codeY = id;
            reinterpret_cast<int(__thiscall*)(void*, ui::Message*)>(SodSp() + 0x13bd0)(reinterpret_cast<void*>(uintptr_t(c.ecx)), &m);
        }
        return 0u;
    });
    int clicks = 0;
    TrapClick(traps, clicks);
    traps.Add(0x50cea0, 2, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(0x4ce950, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    traps.Add(0x4175e0, 2, Conv::Callee, [&](const Call& c) { return log.push_back(N("demobilize", {c.I(0), c.I(1)})), 0u; });
    traps.Add(0x417380, 2, Conv::Callee, [&](const Call& c) { return log.push_back(N("redraw", {c.I(0), c.I(1)})), 0u; });
    std::vector<int32_t> keys;
    void* originalKey = traps.Thunk(4, Conv::Callee, [&](const Call&) { return keys.push_back(1), 1u; });
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(originalKey); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[16] = {vtable};
    using Handler = int(__stdcall*)(void*, void*, ui::Message*, int, int, int);

    std::mt19937 r(0x11ea0);
    int bad = 0, searches = 0, none = 0, steps = 0, ended = 0, kinds = 0;
    int64_t objects = 0;
    std::map<int, int> foundOf;
    h3::map::NewMapGame& g = s.game;
    if (g.heroes.size() < 156) g.heroes.resize(156);
    std::vector<uint8_t> cells, dwellings;
    const int n = test::Cases(1200);
    for (int c = 0; c < n && bad < 6; ++c) {
        // A map crowded with one kind of object, some with a hero on them.
        id = r() % 12 == 0 ? 0 : SodSpFindWindow::kObject0 + int(r() % SodSpFindWindow::kObjects);
        const ui::screens::SodSpFindKind kind = ui::screens::SodSpFindKindOf(id);
        ++kinds;
        const int local = int(r() % 8);
        s.world.playerIsLocal = {}, s.world.playerIsLocal[size_t(local)] = 1;
        h3::map::MapBody& b = g.map.map.body;
        b.size = kSize, b.underground = uint8_t(r() % 2);
        g.map.scenario.mapWidth = g.map.scenario.mapHeight = kSize;
        const size_t count = size_t(kSize * kSize) * (b.underground + 1u);
        b.cells.assign(count, {});
        b.tileVision.assign(count * 2, 0);
        auto& dw = g.map.map.objects.dwellings;
        dw.assign(8, {});
        for (auto& d : dw) d.creatures[0] = int32_t(r() % 145);
        for (auto& h : g.heroes) h.objectTypeUnder = r() % 2 ? kind.type : int32_t(r() % 220), h.objectBelowSetup = int32_t(r() % 8);
        const uint32_t density = r() % 5 == 0 ? 2000 : 30;
        for (size_t i = 0; i < count; ++i) {
            h3::map::MapCell& cell = b.cells[i];
            b.tileVision[i * 2] = uint8_t(r());
            const uint32_t what = r() % density;
            cell.objectType = what == 0 ? kind.type : what == 1 ? 0x22 : int32_t(r() % 232);
            if (cell.objectType < 0) cell.objectType = 0;
            cell.objectSubtype = int16_t(cell.objectType == 5 ? r() % 144 : int(r() % 10) - 1);
            cell.setup = cell.objectType == 0x22 ? (r() % 9 ? r() % 156 : 0xffffffffu) : r() % 8;
            cell.flags = uint16_t(r());
        }
        g.grail.present = r() % 2;
        g.grail.x = int16_t(r() % kSize), g.grail.y = int16_t(r() % kSize), g.grail.z = uint8_t(r() % (b.underground + 1u));
        s.SetPlayers(local, local, local);
        s.SyncGame();
        cells.assign(count * kCellSize, 0);
        for (size_t i = 0; i < count; ++i) {
            uint8_t* p = &cells[i * kCellSize];
            Put(p, b.cells[i].setup), Put(p + 0xc, b.cells[i].flags);
            Put(p + 0x1e, b.cells[i].objectType), Put(p + 0x22, b.cells[i].objectSubtype);
        }
        dwellings.assign(dw.size() * kDwellingSize, 0);
        for (size_t i = 0; i < dw.size(); ++i) std::memcpy(&dwellings[i * kDwellingSize + 4], dw[i].creatures, 16);
        Put(s.refGame + 0x1fc40, U(cells.data())), Put(s.refGame + 0x1fc44, int32_t(kSize)), s.refGame[0x1fc48] = b.underground;
        Put(s.refGame + 0x4e39c, U(dwellings.data()));
        Put(s.refGame + 0x1f690, uint16_t(g.grail.x)), Put(s.refGame + 0x1f692, uint16_t(g.grail.y));
        s.refGame[0x1f694] = uint8_t(g.grail.z), s.refGame[0x1f696] = g.grail.present;
        s.Reset(uint32_t(r()));

        h3::mod::SodSpSession& session = h3::mod::SodSpSessionState();
        FindField(0) = session.find.everywhere = r() % 2;
        FindField(0xc) = session.find.tellNone = r() % 4 ? int32_t(r() % 2) : -1;
        SodSp()[kFeatureBytes] = session.features[0] = uint8_t(r() % 10 == 0);
        adv::AdvInputState state;
        state.radarOrigin = adv::MakePoint(int(r() % 60) - 12, int(r() % 60) - 12, int(r() % 2));
        state.lastMapHover = r() % 6 ? adv::MakePoint(int(r() % 60) - 12, int(r() % 60) - 12, int(r() % 2)) : r();
        Put(&advManager[0xe4], state.radarOrigin), Put(&advManager[0xe8], state.lastMapHover);
        adv::AdvInputWorld w;
        w.game = &g, w.localPlayer = w.netLocalGamePos = local, w.mapWidth = w.mapHeight = kSize;
        Host host;
        bool refused = false;
        host.box = [&](const std::string& text, int type) {
            ui::screens::NormalDialogArgs a;
            a.text = text, a.type = type;
            s.host.NormalDialog(a);
        };
        int myWindows = 0;
        host.find = [&](h3::mod::SodSpFind& f, std::string& name) -> std::optional<int32_t> {
            ++myWindows;
            f.chosen = id ? id : f.chosen, f.type = kind.type, f.subtype = kind.subtype;
            if (f.type == -1) return std::nullopt;
            name = ui::screens::SodSpFindName(names.texts, id);
            adv::SodSpFindWorld fw;
            fw.game = &g, fw.mapSize = kSize, fw.localPlayer = local;
            fw.creatures = &s.port.db.creatures, fw.artifacts = &s.port.db.artifacts;
            const std::optional<int32_t> found = adv::SodSpFindObjects(fw, f);
            refused = !found;
            return found;
        };
        for (int k = 0, last = 1 + int(r() % 10); k < last && bad < 6; ++k) {
            constexpr int kKeys[] = {0x48, 0x4d, 0x4b, 0x50, 0x4d, 0x4d, 0x50, 0x01, 0x21, 0x1e, 0x39};
            ui::Message m;
            m.id = ui::kMsgKeyDown;
            m.codeX = k == 0 ? 0x21 : kKeys[r() % std::size(kKeys)];
            m.qualifier = k == 0 ? int(ui::kModControl) : r() % 6 ? 0 : int(r() % 0x40);
            multiplayer = r() % 12 == 0;
            host.multiplayer = multiplayer;
            const ui::Message sent = m;
            keys.clear(), log.clear(), host.log.clear();
            windows = myWindows = 0;
            const int theirs = reinterpret_cast<Handler>(SodSp() + kHandlerRva)(hook, advManager.data(), &m, 0, 0, 0);
            const std::optional<int> done = adv::SodSpKeyBefore(state, w, host, sent);
            std::string d = FindStateDiff(session.find);
            if (keys.empty() != done.has_value()) d += " the key goes on " + std::to_string(keys.size()) + "/" + std::to_string(!done);
            if (done && *done != theirs) d += " result " + std::to_string(theirs) + "/" + std::to_string(*done);
            if (Join(log) != Join(host.log)) d += " calls [" + Join(log) + "] / [" + Join(host.log) + "]";
            if (windows != myWindows) d += " windows " + std::to_string(windows) + "/" + std::to_string(myWindows);
            if (!(s.refDialogs == s.host.dialogs))
                d += " boxes " + (s.refDialogs.empty() ? "-" : s.refDialogs.back().text) + " / " +
                     (s.host.dialogs.empty() ? "-" : s.host.dialogs.back().text);
            if (Get<uint32_t>(&advManager[0xe4]) != state.radarOrigin) d += " the view";
            if (Get<uint32_t>(&advManager[0xe8]) != state.lastMapHover) d += " the cell under the pointer";
            if (std::memcmp(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(0x698a48))), b.tileVision.data(), b.tileVision.size()) != 0)
                d += " the charted cells";
            if (k == 0 && windows && id) {
                ++searches, objects += FindField(0x1c), none += FindField(0x1c) == 0;
                foundOf[kind.type] += FindField(0x1c);
            }
            steps += done.has_value(), ended += done && !session.find.browsing;
            s.refDialogs.clear(), s.host.dialogs.clear();
            if (refused) d += " (refused)";
            if (!d.empty() && ++bad)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " id " + std::to_string(id) + " key " + std::to_string(k) +
                                                   " code " + std::to_string(sent.codeX) + " qualifier " +
                                                   std::to_string(sent.qualifier) + ":" + d);
        }
        ClearFind();
    }
    int empty = 0;
    for (const auto& [type, found] : foundOf) empty += found == 0;
    Put(s.refGame + 0x1fc40, 0u), Put(s.refGame + 0x4e39c, 0u);
    SodSp()[kFeatureBytes] = h3::mod::SodSpSessionState().features[0] = 0;
    std::printf("HdAdv_SodSpFind: %d searches (%d found nothing), %lld objects of %d types, %d keys while browsing, %d of them the end, %d differ\n",
                searches, none, static_cast<long long>(objects), int(foundOf.size()) - empty, steps, ended, bad);
    CHECK_EQ(bad, 0);
    CHECK(searches > n / 2 && none > 0 && steps > n / 2 && ended > 0 && foundOf.size() > size_t(empty) + 40);
}

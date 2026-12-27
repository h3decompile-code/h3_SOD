#pragma once
// The HD stand of the town screens' tests (hd_diff_town.cpp, hd_diff_town_panel.cpp, hd_diff_town_layout.cpp): the
// addresses, a stand-in for HD's hook objects, our side without the GOG image, random games, the stand-in town
// manager of the image with the game functions HD's handlers call trapped.
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <map>
#include <string>
#include <typeinfo>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "h3/game/town_data.h"
#include "h3/mod/options.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/screens/garrison_window.h"
#include "h3/ui/screens/town_screen.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
namespace qam = h3::town::hdqam;

// ENG addresses (the stand's image).
constexpr uint32_t kCreaturesPtr = 0x6747b0;  // the creature table pointer (0x74 per creature: +4 level, +0x50 speed)
constexpr uint32_t kCreatureLimit = 0x5c8047; // the dword HD compares creature ids with
constexpr uint32_t kWindowManager = 0x6992d0; // heroWindowManager* (+0x38: the dialog's return)
constexpr uint32_t kGeneralText = 0x6a5dc4;   // GENRLTXT's table (+0x1c its vector: +0x20 begin, +0x24 end)
constexpr uint32_t kNormalDialog = 0x4f6c00;
constexpr uint32_t kTownManager = 0x69954c;
constexpr uint32_t kCreatureSize = 0x74, kCreatureLevel = 4, kCreatureSpeed = 0x50;
constexpr int32_t kYes = 0x7805;
// HD_SOD.dll (image base 0x01000000) relative addresses.
constexpr uint32_t kDispatchRva = 0xc9e40, kAllButOneRva = 0xc95d0, kExchangeRva = 0xc8a90, kTierTableRva = 0x119ebc;
constexpr uint32_t kBuildTiersRva = 0xca400, kVarGetRva = 0x4b30, kVarStoreRva = 0x1167c4;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }

int32_t* HdVar(const char* name) {
    uint8_t* m = HdSod();
    void* store = *reinterpret_cast<void**>(m + kVarStoreRva);
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + kVarGetRva)(store, name);
}
template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
uint32_t& HdAt(uint32_t rva) { return *reinterpret_cast<uint32_t*>(HdSod() + rva); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }

// H3Army: seven types, seven counts (0x38 bytes). Padding around it: HD may read the word before it (types[-2]).
struct ImageArmy {
    int32_t pad[4] = {};
    int32_t types[7] = {};
    int32_t counts[7] = {};
    int32_t tail[4] = {};
};

struct Saved {
    Saved() {
        for (uint32_t a : {kCreaturesPtr, kWindowManager, kGeneralText}) image.push_back({a, At<uint32_t>(a)});
        mode = *HdVar("HD.Option.ArmyMngMode");
    }
    ~Saved() {
        for (auto& v : image) At<uint32_t>(v.first) = v.second;
        *HdVar("HD.Option.ArmyMngMode") = mode;
    }
    std::vector<std::pair<uint32_t, uint32_t>> image;
    int32_t mode = 0;
};

std::string ArmyText(const int32_t* t, const int32_t* n) {
    std::string s;
    for (int i = 0; i < 7; ++i) s += " " + std::to_string(t[i]) + "x" + std::to_string(n[i]);
    return s;
}

// A random army: few creature kinds so that stacks repeat, empty slots, stacks of one and of zero.
void RandomArmy(std::mt19937& r, int32_t* t, int32_t* n, int kinds) {
    const int base = int(r() % 140);
    const int fill = int(r() % 8);
    for (int i = 0; i < 7; ++i) {
        const bool empty = int(r() % 7) >= fill;
        t[i] = empty ? -1 : base + int(r() % uint32_t(kinds));
        const int k = int(r() % 10);
        n[i] = empty ? (r() % 8 == 0 ? int32_t(r() % 3) : 0) : k == 0 ? 1 : k == 1 ? 0 : k == 2 ? 2 : int32_t(r() % 40);
    }
}

}  // namespace

namespace {
// A HiHook stand-in: its vtable's GetDefaultFunc (+0x2c, stdcall(hook)) returns `original`.
struct FakeHook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    FakeHook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return U(original); });
        vtable = slots.data();
    }
};
}  // namespace

// --- The town manager's and the garrison window's hooks: click scripts ---
// HD's handlers (0x0100f670 main, 0x010109b0 setArmyCommand, 0x01010c60 doCommand, 0x010105f0 the garrison windows',
// 0x0100c870 the panel's texts) run over a stand-in townManager (the strips, the town and hero records, the player
// lists), the original behind them and the game functions they call trapped; ours run on a real TownManager /
// GarrisonWindow opened over the same game. Compared: whether the original ran (then ours equals our original handler
// on the message HD passes on), the return, the armies, the selection, the hero moves, the windows opened.
namespace h3::ui::screens {
struct HdTownTestAccess {
    static int MainOriginal(TownManager& m, Message& msg) { return m.MainOriginal(msg); }
    static bool SetArmy(TownManager& m, bool split) { return m.HdSetArmyCommand(split); }
    static bool DoCommand(TownManager& m, int c) { return m.HdDoCommand(c); }
    static std::optional<int> Plus(TownManager& m, const Message& msg) { return m.HdPlusMain(msg); }
    static int WindowOriginal(GarrisonBaseWindow& w, Message& msg) { return w.WindowHandlerOriginal(msg); }
    static bool SetArmy(GarrisonBaseWindow& w, bool split) { return w.HdSetArmyCommand(split); }
    static bool DoCommand(GarrisonBaseWindow& w, int c) { return w.HdDoCommand(c); }
};
}  // namespace h3::ui::screens

namespace {
namespace sc = h3::ui::screens;
using Access = sc::HdTownTestAccess;
using h3::ui::Message;

constexpr uint32_t kMainRva = 0xf670, kSetArmyRva = 0x109b0, kDoCommandRva = 0x10c60, kGarrisonRva = 0x105f0,
                   kBonusRva = 0xc870, kPanelTextRva = 0xc680, kGrowthRva = 0x116b08;
constexpr uint32_t kGamePtr = 0x699538, kNetLocal = 0x69ccf4, kCurrentPlayerPtr = 0x69ccfc;
constexpr uint32_t kTownCmdMove = 0x6a5e04, kTownCmdMerge = 0x6a5df4;  // towncmd.txt lines 6 and 2
constexpr uint32_t kThievesWindow = 0x6aa694, kMkCount = 0x6aab00, kMkHero = 0x6aaae0;
constexpr int kEdge = 36;

// Our side alone (the stands of the screens' tests need the GOG image).
struct OursOnly {
    uistand::Stand st;
    scrstand::PortData* port = nullptr;
    scrstand::TestHost host;
    h3::map::NewMapGame game;
    sc::ScreenWorld world;
    std::vector<std::string> windows;  // the windows opened over the screen (their class names)
    bool ok = false;
    OursOnly() {
        const std::string dataDir = test::OriginalDir() + "/Data";
        st.lods.Open(dataDir);
        if (!st.lods.Lod(0).IsOpen()) return;
        st.ctx.cache = &st.cache;
        st.ctx.lods = &st.lods;
        st.ctx.mode = 3;
        const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
        h3::ui::Bitmap16::masks = {fmt.rMask, fmt.gMask, fmt.bMask};
        st.ui.host = &st.host;
        st.ui.res = &st.ctx;
        st.ui.blend = h3::res::BlendMasks::FromFormat(fmt);
        st.ui.systemPalette = &st.systemPalette;
        st.ui.playerPalette = &st.playerPalette;
        st.ui.playerPalette24 = &st.playerPalette24;
        st.input = std::make_unique<h3::ui::InputManager>(st.host);
        st.input->Open(1);
        st.ui.input = st.input.get();
        st.wm = std::make_unique<h3::ui::WindowManager>(st.ui);
        st.wm->screen = std::make_unique<h3::ui::Bitmap16>(0, 0);
        st.wm->screen->Reference(800, 600, 1600, st.myScreen.data());
        st.wm->status = 1;
        st.ui.wm = st.wm.get();
        port = &scrstand::LoadPortData(st);
        if (!port->ok) return;
        host.wm = st.wm.get();
        host.ui = &st.host;
        host.game = &game;
        host.world = &world;
        world.ui = &st.ui;
        world.host = &host;
        world.game = &game;
        world.db = &port->db;
        world.townConstants = &port->townConstants;
        world.heroTables = &port->heroTables;
        world.combatConstants = &port->combatConstants;
        world.attackConstants = &port->attackConstants;
        world.levelConstants = &port->levelConstants;
        world.buildingMasks = &port->buildingMasks;
        ok = true;
    }
};
OursOnly* g_ours = nullptr;
h3::ui::Window* g_base = nullptr;  // the screen's own window: a window over it gets Escapes
int g_escapes = 0;
void EscapePump() {
    OursOnly& o = *g_ours;
    if (o.st.input->head != o.st.input->tail) return;
    if (h3::ui::Window* w = o.st.wm->tailWindow; w && w != g_base) {
        const std::string n = typeid(*w).name();
        if (o.windows.empty() || o.windows.back() != n) o.windows.push_back(n);
    }
    Message m;
    m.id = g_escapes++ % 2 ? h3::ui::kMsgKeyUp : h3::ui::kMsgKeyDown;
    m.codeX = h3::ui::kKeyEscape;
    o.st.input->Post(m);
}

struct GameCase {
    std::vector<h3::game::TownState> towns;
    std::vector<h3::game::HeroState> heroes;
    decltype(h3::map::NewMapGame::players) players;
    decltype(h3::map::NewMapGame::playerTowns) playerTowns;
};
GameCase Save(const h3::map::NewMapGame& g) { return {g.towns, g.heroes, g.players, g.playerTowns}; }
void Load(h3::map::NewMapGame& g, const GameCase& c) {
    g.towns = c.towns;
    g.heroes = c.heroes;
    g.players = c.players;
    g.playerTowns = c.playerTowns;
}
std::string GameArmies(const h3::map::NewMapGame& g, int town, int h1, int h2) {
    const auto& t = g.towns[size_t(town)];
    std::string s = "garrison" + ArmyText(t.garrisonTypes, t.garrisonCounts);
    for (int h : {h1, h2})
        if (h >= 0) s += " hero" + ArmyText(g.heroes[size_t(h)].armyTypes, g.heroes[size_t(h)].armyCounts);
    return s;
}

// A selection of a manager: which strip (0 none, 1 the garrison's, 2 the hero's) and slot, for curr, src, dest.
struct Selection {
    int strip[3] = {}, index[3] = {-2, -2, -2}, current[2] = {-2, -2};
    std::string Text() const {
        std::string s;
        for (int k = 0; k < 3; ++k) s += " " + std::to_string(strip[k]) + ":" + std::to_string(index[k]);
        return s + " current " + std::to_string(current[0]) + " " + std::to_string(current[1]);
    }
};
template <class M>
void Put(M& m, const Selection& s) {
    sc::Strip* p[3] = {nullptr, m.garrisonStrip.get(), m.heroStrip.get()};
    m.currStrip = p[s.strip[0]], m.currIndex = s.index[0];
    m.srcStrip = p[s.strip[1]], m.srcIndex = s.index[1];
    m.destStrip = p[s.strip[2]], m.destIndex = s.index[2];
    m.garrisonStrip->current = s.current[0], m.heroStrip->current = s.current[1];
}
template <class M>
Selection Get(const M& m) {
    const auto which = [&](const sc::Strip* p) { return !p ? 0 : p == m.garrisonStrip.get() ? 1 : 2; };
    Selection s;
    s.strip[0] = which(m.currStrip), s.index[0] = m.currIndex;
    s.strip[1] = which(m.srcStrip), s.index[1] = m.srcIndex;
    s.strip[2] = which(m.destStrip), s.index[2] = m.destIndex;
    s.current[0] = m.garrisonStrip->current, s.current[1] = m.heroStrip->current;
    return s;
}

// The image's side: g_townManager with its strips over the records of a game.
struct ImageManager {
    std::vector<uint8_t> game, towns, mgr, strips;
    int town = 0;
    template <class T>
    T& M(uint32_t off) { return *reinterpret_cast<T*>(&mgr[off]); }
    uint8_t* StripAt(int k) { return &strips[size_t(k) * 0x100]; }  // 1 the garrison's, 2 the hero's
    uint8_t* Hero(int id) { return &game[h3::game::kGameHeroes + size_t(id) * h3::game::kHeroStateSize]; }
    uint8_t* Town(int id) { return &towns[size_t(id) * h3::game::kTownStateSize]; }
    ImageManager() : game(0x50000, 0), mgr(0x200, 0), strips(0x400, 0) {}
    // group: the garrison strip's army (nullptr: the town's garrison record), own: the strips as ours hold them.
    template <class Mgr>
    void Build(const h3::map::NewMapGame& g, int townId, const Mgr& m, int32_t* topArmy) {
        town = townId;
        towns.assign(g.towns.size() * h3::game::kTownStateSize, 0);
        for (size_t i = 0; i < g.towns.size(); ++i) h3::game::TownToBytes(g.towns[i], Town(int(i)));
        *reinterpret_cast<uint32_t*>(&game[0x21614]) = U(towns.data());
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = &game[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * size_t(p)];
            e[0x3e] = uint8_t(g.playerTowns[size_t(p)].count);
            std::memcpy(e + 0x40, g.playerTowns[size_t(p)].towns.data(), 48);
        }
        std::fill(mgr.begin(), mgr.end(), uint8_t(0));
        std::fill(strips.begin(), strips.end(), uint8_t(0));
        if (townId >= 0) M<uint32_t>(0x38) = U(Town(townId));
        for (int k = 1; k <= 2; ++k) {
            const sc::Strip* s = k == 1 ? m.garrisonStrip.get() : m.heroStrip.get();
            uint8_t* p = StripAt(k);
            *reinterpret_cast<int32_t*>(p + 0x24) = s->pos;
            *reinterpret_cast<int32_t*>(p + 0x28) = s->owner;
            if (s->hero != -1) {
                herotest::WriteHero(Hero(s->hero), g.heroes[size_t(s->hero)]);
                *reinterpret_cast<uint32_t*>(p + 0x74) = U(Hero(s->hero));
            }
            if (s->group)
                *reinterpret_cast<uint32_t*>(p + 0x6c) =
                    s->hero != -1 ? U(Hero(s->hero) + 0x91) : topArmy ? U(topArmy) : U(Town(townId) + 0xe0);
            M<uint32_t>(k == 1 ? 0x11c : 0x120) = U(p);
        }
    }
    void PutSelection(const Selection& s) {
        const uint32_t p[3] = {0, U(StripAt(1)), U(StripAt(2))};
        for (uint32_t k = 0; k < 3; ++k) M<uint32_t>(0x124 + 8 * k) = p[s.strip[k]], M<int32_t>(0x128 + 8 * k) = s.index[k];
        *reinterpret_cast<int32_t*>(StripAt(1) + 0x2c) = s.current[0];
        *reinterpret_cast<int32_t*>(StripAt(2) + 0x2c) = s.current[1];
    }
    Selection GetSelection() {
        Selection s;
        for (uint32_t k = 0; k < 3; ++k) {
            const uint32_t p = M<uint32_t>(0x124 + 8 * k);
            s.strip[k] = p == 0 ? 0 : p == U(StripAt(1)) ? 1 : 2;
            s.index[k] = M<int32_t>(0x128 + 8 * k);
        }
        s.current[0] = *reinterpret_cast<int32_t*>(StripAt(1) + 0x2c);
        s.current[1] = *reinterpret_cast<int32_t*>(StripAt(2) + 0x2c);
        return s;
    }
    std::string Army(int k) {
        const uint32_t p = *reinterpret_cast<uint32_t*>(StripAt(k) + 0x6c);
        if (!p) return " none";
        const int32_t* t = reinterpret_cast<const int32_t*>(uintptr_t(p));
        return ArmyText(t, t + 7);
    }
};
std::string StripArmy(const sc::Strip* s) { return s && s->group ? ArmyText(s->group->types, s->group->counts) : " none"; }

// The game functions HD's handlers call, recorded; the globals they read.
struct ImageCalls {
    std::vector<std::string> events;
    int originals = 0;
    int32_t local = 0, current = 0;
    int32_t answer = 0;
    std::vector<uint8_t> wm = std::vector<uint8_t>(0x100, 0), text = std::vector<uint8_t>(0x40, 0);
    std::vector<const char*> lines = std::vector<const char*>(40, "line");
    std::vector<uint8_t> creatures;
    std::vector<uint32_t> widgets;  // GetWidget's answers by id - kBonusText0
    int32_t hover = -1;
    std::vector<std::pair<uint32_t, uint32_t>> saved;
    ImageManager image;
    calltrap::Traps traps;
    std::vector<void*> widgetVt = std::vector<void*>(32, nullptr), thievesVt = std::vector<void*>(32, nullptr);
    std::vector<std::array<uint32_t, 0x20>> widgetObj = std::vector<std::array<uint32_t, 0x20>>(9);
    std::vector<std::string> widgetText = std::vector<std::string>(9);
    std::array<void**, 1> thievesObj{};
    std::vector<void*> windowObj = std::vector<void*>(32, nullptr);

    explicit ImageCalls(const scrstand::PortData& port) {
        for (uint32_t a : {kGamePtr, kNetLocal, kCurrentPlayerPtr, kTownCmdMove, kTownCmdMerge, kTownManager, kThievesWindow,
                           kCreaturesPtr, kWindowManager, kGeneralText})
            saved.push_back({a, At<uint32_t>(a)});
        At<uint32_t>(kGamePtr) = U(image.game.data());
        At<uint32_t>(kTownManager) = U(image.mgr.data());
        At<uint32_t>(kWindowManager) = U(wm.data());
        *reinterpret_cast<uint32_t*>(&text[0x20]) = U(lines.data());
        *reinterpret_cast<uint32_t*>(&text[0x24]) = U(lines.data() + lines.size());
        At<uint32_t>(kGeneralText) = U(text.data());
        At<uint32_t>(kTownCmdMove) = U(sc::TextLine(port.db.texts, h3::game::TextFileId::TownCommand, 6));
        At<uint32_t>(kTownCmdMerge) = U(sc::TextLine(port.db.texts, h3::game::TextFileId::TownCommand, 2));
        creatures.assign(size_t(h3::game::kCreatureCount + 4) * kCreatureSize, 0);
        for (size_t i = 0; i < size_t(h3::game::kCreatureCount); ++i) {
            const auto& c = port.db.creatures[i];
            const uint32_t plural = U(c.namePlural.c_str());
            std::memcpy(&creatures[i * kCreatureSize + kCreatureLevel], &c.level, 4);
            std::memcpy(&creatures[i * kCreatureSize + 0x18], &plural, 4);
            std::memcpy(&creatures[i * kCreatureSize + kCreatureSpeed], &c.speed, 4);
        }
        At<uint32_t>(kCreaturesPtr) = U(creatures.data());
        const auto note = [&](uint32_t at, int args, const char* name) {
            traps.Add(at, args, Conv::Callee, [this, name](const Call&) {
                if (name) events.push_back(name);
                return 0u;
            });
        };
        traps.Add(0x4ce6e0, 0, Conv::Callee, [this](const Call&) { return uint32_t(local); });
        traps.Add(0x4ce670, 0, Conv::Callee, [this](const Call&) { return PlayerAt(local); });
        note(0x5aa0c0, 2, nullptr);  // strip::drawIcons
        note(0x602930, 4, nullptr);  // broadcastMessage
        note(0x603190, 4, nullptr);  // updateScreen
        note(0x559170, 2, nullptr);  // TResourceDisplay::update
        note(0x5d5550, 0, "to garrison");
        note(0x5d5620, 0, "from garrison");
        note(0x5be850, 0, "swap");
        traps.Add(0x5c7210, 0, Conv::Callee, [this](const Call&) {  // newStrips: the same two objects
            image.M<uint32_t>(0x11c) = U(image.StripAt(1));
            image.M<uint32_t>(0x120) = U(image.StripAt(2));
            return 0u;
        });
        traps.Add(0x60b0f0, 0, Conv::Cdecl, [](const Call&) { return 0u; });  // operator delete
        traps.Add(0x617492, 0, Conv::Cdecl, [this](const Call&) { return U(&thievesObj); });
        note(0x5ea530, 0, "market");
        thievesVt[0] = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
        thievesVt[0x18 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call&) { return events.push_back("thieves"), 0u; });
        thievesObj[0] = thievesVt.data();
        traps.Add(0x5c8590, 1, Conv::Callee, [this](const Call&) { return U(&thievesObj); });
        traps.Add(kNormalDialog, 10, Conv::Callee, [this](const Call&) {
            events.push_back("dialog");
            *reinterpret_cast<int32_t*>(&wm[0x38]) = answer;
            return 0u;
        });
        // The widgets HD asks for: the panel's texts (0xac..0xb3) and the status line (0x97, the ninth).
        widgetVt[0x34 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call& c) {
            const size_t k = size_t(reinterpret_cast<std::array<uint32_t, 0x20>*>(uintptr_t(c.ecx)) - widgetObj.data());
            widgetText[k] = reinterpret_cast<const char*>(uintptr_t(c.A(0)));
            return 0u;
        });
        for (size_t k = 0; k < widgetObj.size(); ++k) {
            widgetObj[k].fill(0), widgetObj[k][0] = U(widgetVt.data());
            widgetObj[k][1] = U(windowObj.data());  // the window (FUN_010cb6b0 adds its place)
        }
        traps.Add(0x5ff5b0, 1, Conv::Callee, [this](const Call& c) {
            const int id = c.I(0);
            return id >= 0xac && id < 0xb4 ? U(&widgetObj[size_t(id - 0xac)]) : id == 0x97 ? U(&widgetObj[8]) : 0u;
        });
        traps.Add(0x5ff970, 2, Conv::Callee, [this](const Call&) { return uint32_t(hover); });
        static std::vector<void*> windowVt(32, nullptr);
        windowVt[0x14 / 4] = traps.Thunk(3, Conv::Callee, [](const Call&) { return 0u; });
        windowObj[0] = windowVt.data();
    }
    ~ImageCalls() {
        for (auto& v : saved) At<uint32_t>(v.first) = v.second;
    }
    uint32_t PlayerAt(int p) {
        return U(&image.game[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * size_t(p)]);
    }
    void Start(int localPlayer, int netLocal, int currentPlayer) {
        local = localPlayer, current = currentPlayer;
        At<int32_t>(kNetLocal) = netLocal;
        At<uint32_t>(kCurrentPlayerPtr) = PlayerAt(currentPlayer);
        image.M<uint32_t>(0x118) = U(windowObj.data());
        events.clear();
        originals = 0;
    }
};

// HD's own "original function" returns: the thunk behind FakeHook.
constexpr int kOriginalReturn = 1;

// A game of one or two towns of the local player with up to two heroes; few creature kinds, so that stacks repeat.
void RandomGame(std::mt19937& r, OursOnly& o, int local) {
    h3::map::NewMapGame& g = o.game;
    g.players = {};
    g.playerTowns = {};
    g.playerCount = 8;
    for (auto& p : g.players) {
        p.tavernHeroes = {-1, -1};
        p.heroes.fill(-1);
        for (auto& v : p.resources) v = 5000;
    }
    for (size_t i = 0; i < g.heroes.size(); ++i) g.heroes[i] = h3::game::HeroState(), g.heroes[i].id = int(i);
    o.world.playerIsLocal = {};
    o.world.playerIsLocal[size_t(local)] = 1;
    g.players[size_t(local)].human = 1;
    g.towns.clear();
    const int kinds = 1 + int(r() % 3);
    const int townCount = 1 + int(r() % 3);
    for (int ti = 0; ti < townCount; ++ti) {
        h3::game::TownState t;
        t.number = uint8_t(ti);
        t.type = uint8_t(r() % 9);
        t.owner = int8_t(ti == 0 && r() % 12 == 0 ? (local + 1) % 8 : local);
        t.x = uint8_t(5 + ti * 5), t.y = 9;
        t.name = "Town";
        t.built = h3::game::BuildingBit(10);
        for (int b : {5, 14, 22})
            if (r() % 2) t.built |= h3::game::BuildingBit(b);
        for (int b = 30; b < 44; ++b)
            if (r() % 3 == 0) t.built |= h3::game::BuildingBit(b);
        t.builtIncluded = t.built;
        for (int b = 37; b < 44; ++b)
            if (t.built & h3::game::BuildingBit(b)) t.builtIncluded |= h3::game::BuildingBit(b - 7);
        for (auto& k : t.recruits) k = int16_t(r() % 5 == 0 ? 0 : r() % 90);
        if (t.type == 5) {
            t.portalCreature = int32_t(r() % 100);
            t.portalCount = int16_t(r() % 40);
        }
        for (int k = 0; k < 7; ++k) t.garrisonTypes[k] = -1;
        if (ti == 0) RandomArmy(r, t.garrisonTypes, t.garrisonCounts, kinds);
        const auto hero = [&](int id, int owner) {
            h3::game::HeroState& h = g.heroes[size_t(id)];
            h.owner = int8_t(owner);
            std::snprintf(h.name, sizeof h.name, "Hero%d", id);
            RandomArmy(r, h.armyTypes, h.armyCounts, kinds);
            h.x = t.x, h.y = t.y, h.z = 0;
            auto& pl = g.players[size_t(owner)];
            pl.heroes[size_t(pl.heroCount++)] = id;
            return id;
        };
        if (ti == 0 && r() % 3 == 0) t.garrisonHero = hero(3, t.owner);
        if (ti == 0 && r() % 3) t.visitingHero = hero(8, r() % 6 ? int(t.owner) : (local + 2) % 8);
        g.towns.push_back(t);
        const int owner = t.owner;
        auto& pt = g.playerTowns[size_t(owner)];
        pt.towns[size_t(pt.count++)] = int8_t(ti);
        g.players[size_t(owner)].townCount = pt.count;
    }
}
// A selection the screens can hold: curr and src name a filled slot of a strip with an army (selectArmy's doSelect),
// dest any slot of such a strip (armyCommand leaves without a group). `garrison`: the garrison window's top strip is the
// town's own troops, the town screen's the garrison hero's when there is one.
Selection RandomSelection(std::mt19937& r, const h3::map::NewMapGame& g, bool garrison) {
    const h3::game::TownState& t = g.towns[0];
    const int32_t* army[3] = {nullptr, t.garrisonTypes, nullptr};
    if (!garrison && t.garrisonHero != -1) army[1] = g.heroes[size_t(t.garrisonHero)].armyTypes;
    if (t.visitingHero != -1) army[2] = g.heroes[size_t(t.visitingHero)].armyTypes;
    Selection s;
    if (r() % 3 == 0) return s;
    for (int k = 0; k < 3; ++k) {
        if (r() % 4 == 0) continue;
        const int strip = 1 + int(r() % 2), slot = int(r() % 7);
        if (!army[strip] || (k < 2 && army[strip][slot] == -1)) continue;
        s.strip[k] = strip, s.index[k] = slot;
    }
    s.current[0] = s.strip[1] == 1 ? s.index[1] : -2;
    s.current[1] = s.strip[1] == 2 ? s.index[1] : -2;
    return s;
}
// The contexts the town screen's hero moves, purchases and market read.
struct Contexts {
    h3::map::OwnedArtifactContext art;
    h3::game::HeroWorld hw;
    h3::town::RecruitWorld rw;
    h3::adv::OwnershipContext own;
    h3::adv::TownBuyContext buy;
    h3::town::ServicesWorld sw;
    h3::town::MarketWorld mw;
    h3::town::Market market;
    sc::TownScreenWorld tw;
    h3::Random rng;
    std::vector<std::pair<int, int>> meetings;
    Contexts(OursOnly& o, int local, int current) : hw(h3::map::HeroWorldOf(o.game, false)) {
        auto& g = o.game;
        art.tables = &o.port->heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = current;
        art.localPlayer = local;
        rw.game = &g;
        rw.creatures = &o.port->db.creatures;
        rw.tables = &o.port->heroTables;
        rw.localPlayer = local;
        rw.currentPlayer = current;
        rw.artifacts = &art;
        rw.rng = &rng;
        own.tables = &o.port->heroTables;
        own.townConstants = &o.port->townConstants;
        own.localPlayer = local;
        own.activePlayer = true;
        own.checkEndGame = [] { return 0; };
        buy.own = &own;
        buy.costs = &o.port->db.buildingCosts;
        buy.effectMessage = [](int32_t, int32_t, int32_t, int32_t) {};
        sw.game = &g;
        sw.buy = &buy;
        sw.artifacts = &art;
        sw.currentPlayer = current;
        sw.currentLocalHuman = o.world.LocalHuman(current);
        sw.localPlayer = local;
        mw.game = &g;
        mw.currentPlayer = current;
        mw.localPlayer = local;
        mw.tables = &o.port->heroTables;
        mw.artifacts = &art;
        tw.recruit = &rw;
        tw.services = &sw;
        tw.market = &mw;
        tw.marketState = &market;
        tw.artifacts = &art;
        tw.heroSwap = [this](int a, int b) { meetings.push_back({a, b}); };
    }
};
OursOnly* Ours() {
    static OursOnly* o = new OursOnly();  // the stand's resources stay for the process
    g_ours = o;
    if (!o->ok) return nullptr;
    o->st.host.pump = &EscapePump;
    if (o->game.map.map.body.cells.empty()) {
        o->game.heroes.resize(h3::game::kHeroCount);
        h3::map::InitMapBody(o->game.map.map.body, kEdge, 0);
    }
    return o;
}
struct HdFields {
    h3::mod::Options saved = h3::mod::Current();
    HdFields() {
        h3::mod::Current().hd.extTownMgr = true;
    }
    ~HdFields() { h3::mod::Current() = saved; }
};
std::string MsgText(const Message& m) {
    char b[80];
    std::snprintf(b, sizeof b, "msg %x %x %x %x", m.id, m.codeX, m.codeY, m.qualifier);
    return b;
}
// A click, a key or a wheel turn of the scripts. `garrison`: the garrison window's widget ids.
Message RandomMessage(std::mt19937& r, bool garrison) {
    Message m;
    static const int kQualifiers[] = {0, 1, 4, 5, 0x20, 0x21, 0x24, 0x25, 0x200, 0x201, 3};
    const uint32_t k = r() % 16;
    if (k < 11) {
        m.id = 0x200;
        m.codeX = r() % 12 == 0 ? 13 : 12;
        const int row = int(r() % 2), cell = int(r() % 8);
        m.codeY = cell == 7 ? (garrison ? (row ? 0x7c : 100) : (row ? 0x7d : 0x7b)) : (row ? 0x8c : 0x73) + cell;
        m.qualifier = kQualifiers[r() % 11];
        return m;
    }
    static const int kKeys[] = {0x22, 0x30, 0x44, 0x39, 0x12};
    if (k < 15 || garrison) {
        m.codeX = kKeys[r() % 5];
        m.id = m.codeX == 0x39 || (m.codeX != 0x12 && r() % 5 == 0) ? 2 : 1;
        return m;
    }
    m.id = 0x20a;
    m.codeX = r() % 2 ? 1 : -1;
    return m;
}
// The images of our message for HD's handler and back.
struct RawMessage {
    int32_t v[8];
    explicit RawMessage(const Message& m) : v{m.id, m.codeX, m.codeY, m.qualifier, m.mouseX, m.mouseY, m.extra, 0} {}
    Message Back(Message m) const {
        m.id = v[0], m.codeX = v[1], m.codeY = v[2], m.qualifier = v[3];
        return m;
    }
};
}  // namespace

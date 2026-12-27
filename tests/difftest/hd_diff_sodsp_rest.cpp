// The rest of SoD_SP's small functions on the HD stand (re/notes/hd_mod.md "SoD_SP's remaining small functions"): its
// handlers called alone against ours. The sites with a whole diff test run there with SoD_SP's hooks kept
// (hdopt::LoadedInjections: the dialogs, the sliders, View World, the hover text, the damage estimate, the markets...).
#include <functional>

#include "difftest/hd_options.h"
#include "difftest/hd_town_stand.h"
#undef DialogBox  // the window class of h3/ui/dialog.h
#include "h3/adv/adv_cheat.h"
#include "h3/adv/menu_cheat.h"
#include "h3/mod/sodsp_state.h"
#include "h3/res/snd.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/quick_views.h"

namespace h3::ui::screens {
struct SodSpTownTestAccess {
    static bool Eats(TownManager& m, const Message& msg) { return m.SodSpEatsClick(msg); }
    static bool Upgrade(TownManager& m, int cell) { return m.SodSpUpgradeClick(cell); }
    static void Guild(TownManager& m) { m.DoMageGuild(); }
    static void Extra(TownManager& m) { m.SetupExtraStuff(); }
    static void Command(GarrisonBaseWindow& w, int c) { w.DoCommand(c); }
};
}  // namespace h3::ui::screens

namespace {
using SodSpAccess = h3::ui::screens::SodSpTownTestAccess;
constexpr int kGarrisonViewHero = 4;  // garrison_window.cpp's kViewHero
namespace game = h3::game;

uint8_t* SodSp() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")); }
template <class F>
F SodSpAt(uint32_t rva) { return reinterpret_cast<F>(SodSp() + rva); }

// The registers a LoHook's handler gets.
struct HookContext {
    int32_t eax = 0, ecx = 0, edx = 0, ebx = 0, esp = 0, ebp = 0, esi = 0, edi = 0;
    uint32_t next = 0;
    uint32_t flags = 0;
};
using LoHandler = int(__stdcall*)(void*, HookContext*);
constexpr uint32_t kZeroFlag = 0x40;
constexpr uint32_t kIsMultiplayer = 0x4ce950;

struct SavedOptions {
    hdopt::OwnMode mode;
    h3::mod::Options options = h3::mod::Current();
    h3::mod::SodSpSession session = h3::mod::SodSpSessionState();
    hdopt::SodSpGameState theirs = hdopt::SodSpGameState::Capture();
    bool multiplayer = h3::mod::Multiplayer();
    SavedOptions() {
        h3::mod::Current() = h3::mod::Options{};
        h3::mod::Current().sodsp.loaded = true;
    }
    ~SavedOptions() {
        h3::mod::Current() = options;
        h3::mod::SodSpSessionState() = session;
        h3::mod::Multiplayer() = multiplayer;
        theirs.Apply();
    }
};

uint32_t CallTarget(uint32_t site) {
    return At<uint8_t>(site) == 0xe8 ? site + 5 + At<uint32_t>(site + 1) : 0;
}
}  // namespace

// The options that choose between the original and HD+'s function (OriginalRNG, CreaturesSplit, CloneBug, BerserkAI):
// without HD+ (out of scope) the site's own call target is the original function, so both states run the same.
TEST(HdSodSp_HdPlusChoosers) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    constexpr uint32_t kSeedRandom = 0x50c7b0, kDamageClone = 0x446960;
    CHECK_EQ(CallTarget(0x4ac2d6), kSeedRandom);
    CHECK_EQ(CallTarget(0x4abba9), kSeedRandom);
    CHECK_EQ(CallTarget(0x5a70c1), kDamageClone);
    calltrap::Traps traps;
    bool multiplayer = false;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    std::vector<int32_t> seen;
    int jumped = 0;
    traps.Add(kDamageClone, 3, Conv::Callee, [&](const Call& c) {
        seen = {int32_t(c.ecx), c.I(0), c.I(1), c.I(2)};
        return 77u;
    });
    traps.Add(kSeedRandom, 0, Conv::Callee, [&](const Call& c) {
        seen = {int32_t(c.ecx)};
        return 33u;
    });
    // BerserkAI's LoHook 0x4b352f goes on at 0x4b3537 only where the original's `test dl, dl` does.
    constexpr uint32_t kCombatManager = 0x699420;
    std::vector<uint8_t> manager(0x14000, 0), army(0x600, 0);
    const uint32_t savedManager = At<uint32_t>(kCombatManager), armyAt = U(army.data());
    At<uint32_t>(kCombatManager) = U(manager.data());
    std::memcpy(&manager[0x132c8], &armyAt, 4);
    void* vtable[24] = {};
    void* lo[24] = {vtable};
    uint8_t* const options = hdopt::SodSpOption(0);
    constexpr int kCreaturesSplit = 8, kOriginalRandom = 9, kBerserk = 10, kClone = 26;
    std::mt19937 r(0x5a70);
    for (int c = 0; c < 200; ++c) {
        multiplayer = r() % 4 == 0;
        const bool on = r() % 2;
        for (int k : {kCreaturesSplit, kOriginalRandom, kBerserk, kClone}) options[k] = on;
        FakeHook clone(traps, reinterpret_cast<void*>(uintptr_t(kDamageClone)));
        FakeHook seed(traps, reinterpret_cast<void*>(uintptr_t(kSeedRandom)));
        const int32_t stackAt = int32_t(r()), hex = int32_t(r() % 187), arg = int32_t(r());
        seen.clear();
        CHECK_EQ(SodSpAt<int(__stdcall*)(void*, int32_t, int32_t, int32_t, int32_t)>(0x170a0)(&clone, stackAt, hex, 0, 0), 77);
        CHECK(seen == (std::vector<int32_t>{stackAt, hex, 0, 0}));
        for (uint32_t handler : {0xa350u, 0xa6a0u}) {
            seen.clear();
            SodSpAt<void(__stdcall*)(void*, int32_t)>(handler)(&seed, arg);
            CHECK(seen == std::vector<int32_t>{arg});
        }
        HookContext ctx;
        ctx.edx = int32_t(r() << 1 | (r() % 2)) & (r() % 2 ? ~0xff : ~0);
        army[0x284] = uint8_t(r() % 2), manager[0x54a6] = uint8_t(r() % 2);
        const uint8_t dl = uint8_t(ctx.edx);
        if (SodSpAt<LoHandler>(0xc6d0)(lo, &ctx) == 0) {
            CHECK_EQ(ctx.next, 0x4b3537u);
            CHECK_EQ(int(dl), 0);
            ++jumped;
        }
    }
    At<uint32_t>(kCombatManager) = savedManager;
    CHECK(jumped > 0);
}

// The two resets: the end of a game (LoHook 0x4f051b) and game::newMap (LoHook 0x4bfb30) over random states.
TEST(HdSodSp_SessionResets) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    std::vector<uint8_t> traits(0xe80, 0);
    const uint32_t savedTraits = At<uint32_t>(hdopt::SodSpGameState::kTraits);
    At<uint32_t>(hdopt::SodSpGameState::kTraits) = U(traits.data());
    void* vtable[24] = {};
    void* hook[24] = {vtable};
    std::mt19937 r(0x4f05);
    for (int c = 0; c < 400; ++c) {
        hdopt::SodSpGameState s;
        for (uint8_t& o : s.options) o = uint8_t(r() % 2);
        for (uint8_t& l : s.session.locks) l = uint8_t(r() % 3);
        for (uint8_t& f : s.session.features) f = uint8_t(r() % 2);
        s.session.experienceMarkers = r() % 8;
        s.session.eventBugHero = int32_t(r() % 158) - 1;
        s.session.saveVersion = int32_t(r());
        s.session.extended = uint8_t(r() % 2);
        for (int32_t& q : s.session.quickSpells) q = int32_t(r());
        s.session.findMe = int32_t(r() % 3);
        s.session.fusionTraits = uint8_t(r() % 2);
        s.Apply(true);
        s.SetOurs(false);
        h3::mod::Current().sodsp.heroFusion = s.options[hdopt::SodSpGameState::kHeroFusion] != 0;
        HookContext ctx;
        const bool start = r() % 2;
        CHECK_EQ(SodSpAt<LoHandler>(start ? 0xdee0 : 0xda40)(hook, &ctx), 1);
        h3::mod::SodSpSession& ours = h3::mod::SodSpSessionState();
        if (start)
            h3::mod::SodSpResetOnGameStart(ours);
        else
            h3::mod::SodSpResetOnGameEnd(ours);
        const hdopt::SodSpGameState after = hdopt::SodSpGameState::Capture();
        hdopt::SodSpGameState mine = after;
        mine.session = ours;
        const std::string d = after.Diff(mine);
        if (!d.empty()) {
            test::Fail(__FILE__, __LINE__, std::string(start ? "start: " : "end: ") + d);
            break;
        }
    }
    At<uint32_t>(hdopt::SodSpGameState::kTraits) = savedTraits;
}

// The map maker's features that switch the cheats off: the chat's codes (0x402450) and the menu's commands (0x4f49e0).
TEST(HdSodSp_CheatFeatures) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int runs = 0;
    FakeHook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++runs, 5u; }));
    uint8_t* const features = SodSp() + hdopt::SodSpGameState::kFeatures;
    int blocked = 0;
    for (int mask = 0; mask < 8; ++mask) {
        for (size_t i = 0; i < 3; ++i) {
            features[i] = uint8_t(mask >> i & 1);
            h3::mod::SodSpSessionState().features[i] = features[i];
        }
        runs = 0;
        SodSpAt<void(__stdcall*)(void*, void*)>(0x18280)(&hook, nullptr);
        // Ours goes on past the feature: it refuses for want of a current player.
        h3::map::NewMapGame g;
        h3::adv::AdvCheatWorld w;
        w.game = &g;
        std::string line = "nwcshrubbery";
        const char* why = nullptr;
        const bool ran = h3::adv::CheckAdvCheatCode(line, w, &why) != 0;
        CHECK_EQ(ran, runs != 0);
        blocked += !ran;
        for (int id : {0x9ccc, 0x9ccd, 0x9cce, 0x9cd0, 0xa028, 0xa410, 0xafc8, 0xb3b0, 0xb79e, 1, -1}) {
            runs = 0;
            const int theirs = SodSpAt<int(__stdcall*)(void*, int)>(0x18350)(&hook, id);
            h3::adv::MenuCheatWorld mw;
            mw.game = &g;
            int32_t result = -7;
            const int r = h3::adv::HandleAppSpecificMenuCommands(id, mw, &result, &why);
            const bool refusedByFeature = r == 0 && result == 1 && id != 0x9ccc && (mask & 4);
            CHECK_EQ(refusedByFeature, runs == 0);
            if (runs == 0) CHECK_EQ(theirs, 1);
        }
    }
    CHECK_EQ(blocked, 4);
}

// The adventure window's menus (HiHook 0x40755f on advManager::open's isMultiplayer call).
TEST(HdSodSp_PlainMenus) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    bool multiplayer = false;
    FakeHook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); }));
    for (int feature = 0; feature < 2; ++feature)
        for (int mp = 0; mp < 2; ++mp) {
            multiplayer = mp != 0;
            SodSp()[hdopt::SodSpGameState::kFeatures + h3::mod::kFeatureNoCheatMenus] = uint8_t(feature);
            h3::mod::SodSpSessionState().features[h3::mod::kFeatureNoCheatMenus] = uint8_t(feature);
            const bool theirs = SodSpAt<uint8_t(__stdcall*)(void*)>(0x182e0)(&hook) != 0;
            CHECK_EQ(h3::mod::PlainMenus(multiplayer), theirs);
        }
}

// Ctrl + right click on a hero of the map (HiHook 0x40a716): the box with the hero's name and biography, the custom one
// or the table's; without Ctrl the usual quick view.
TEST(HdSodSp_Biography) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    SavedOptions saved;
    hd::OriginalWith original({});
    int32_t& state = *reinterpret_cast<int32_t*>(SodSp() + 0x66670);
    const int32_t savedState = state;
    constexpr uint32_t kHeroBiosRef = 0x4d92ba;  // the instruction's operand: akHeroBiographies
    std::vector<uint8_t> raw(0x492, 0);
    std::vector<std::string> bios(+size_t{game::kHeroCount});
    std::vector<const char*> table(+size_t{game::kHeroCount});
    calltrap::Traps traps;
    std::string box;
    int views = 0, boxes = 0, bad = 0;
    traps.Add(0x4317d0, 1, Conv::Callee, [&](const Call&) { return U(raw.data()); });
    traps.Add(0x4f6c00, 10, Conv::Callee, [&](const Call& c) {
        box = reinterpret_cast<const char*>(uintptr_t(c.ecx));
        return ++boxes, 0u;
    });
    FakeHook hook(traps, traps.Thunk(4, Conv::Callee, [&](const Call&) { return ++views, 0u; }));
    std::mt19937 r(0x40a7);
    RandomGame(r, o, 0);
    for (int id = 0; id < game::kHeroCount; ++id) {
        game::HeroState& h = o.game.heroes[size_t(id)];
        h.customBio = false;
        bios[size_t(id)] = sc::SodSpHeroBiography(o.world, h);  // HeroBios.txt's line, as the exe's table has it
        table[size_t(id)] = bios[size_t(id)].c_str();
    }
    const uint32_t tableAt = U(table.data());
    uistand::BytePatch patch(kHeroBiosRef, {uint8_t(tableAt), uint8_t(tableAt >> 8), uint8_t(tableAt >> 16), uint8_t(tableAt >> 24)});
    for (int id = 0; id < game::kHeroCount; ++id)
        for (int custom = 0; custom < 3; ++custom)
            for (int keys : {0, 4, 5, 0x20}) {
                game::HeroState& h = o.game.heroes[size_t(id)];
                h.customBio = custom != 0;
                h.biography = custom == 2 ? "" : "Own biography\nof " + std::to_string(id);
                std::fill(raw.begin(), raw.end(), uint8_t(0));
                const std::string name = game::HeroNameText(h);
                std::memcpy(&raw[0x23], name.c_str(), std::min<size_t>(name.size(), 12));
                raw[0x3d9] = uint8_t(custom != 0);
                const char* text = h.biography.c_str();
                const int32_t length = int32_t(h.biography.size());
                std::memcpy(&raw[0x3de], &text, 4), std::memcpy(&raw[0x3e2], &length, 4);
                state = keys;
                views = boxes = 0;
                box.clear();
                SodSpAt<void(__stdcall*)(void*, void*, int, int, int, int)>(0xd2f0)(&hook, nullptr, id, 0, 0, 1);
                const bool ctrl = (keys & 4) != 0;
                CHECK_EQ(boxes, ctrl ? 1 : 0);
                CHECK_EQ(views, ctrl ? 0 : 1);
                if (ctrl && box != sc::SodSpBiographyBox(o.world, h) && ++bad < 6)
                    test::Fail(__FILE__, __LINE__, "hero " + std::to_string(id) + ": " + box);
            }
    state = savedState;
    CHECK_EQ(bad, 0);
}

// EventBug's hero during giveBlackBoxReward (HiHook 0x4a0c1a): SoD_SP's value inside the call and after it.
TEST(HdSodSp_EventBugHero) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int32_t& theirs = *reinterpret_cast<int32_t*>(SodSp() + hdopt::SodSpGameState::kEventBugHero);
    int32_t inside = -9;
    FakeHook hook(traps, traps.Thunk(6, Conv::Callee, [&](const Call&) { return inside = theirs, 0u; }));
    std::vector<uint8_t> hero(0x492, 0);
    for (int option = 0; option < 2; ++option)
        for (int id : {0, 1, 155}) {
            *hdopt::SodSpOption(hdopt::kEventBug) = uint8_t(option);
            std::memcpy(&hero[0x1a], &id, 4);
            theirs = -1;
            SodSpAt<void(__stdcall*)(void*, void*, const char*, void*, void*, int, int, void*)>(0x105e0)(
                &hook, nullptr, "", hero.data(), nullptr, 0, 1, nullptr);
            CHECK_EQ(inside, option ? -1 : id);  // ours: Visit::MapEvent
            CHECK_EQ(theirs, -1);
        }
    CHECK_EQ(h3::mod::SodSpSession().eventBugHero, -1);
}

// The town screen's clicks: a slot whose creature has no troops (main's HiHook 0x5d3640) and the upgrade with A held
// (main's LoHook 0x5d45fd), over random games.
TEST(HdSodSp_TownClicks) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    SavedOptions saved;
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    // The creature table's town and costs, which the shared stand leaves out.
    const std::vector<game::CreatureInfo>& creatures = o.port->db.creatures;
    for (size_t i = 0; i < size_t(game::kCreatureCount); ++i) {
        std::memcpy(&image.creatures[i * kCreatureSize], &creatures[i].town, 4);
        std::memcpy(&image.creatures[i * kCreatureSize + 0x20], creatures[i].cost, 28);
    }
    int redraws = 0;
    image.traps.Add(0x5d5930, 0, Conv::Callee, [&](const Call&) { return 0u; });
    image.traps.Add(0x5d5810, 0, Conv::Callee, [&](const Call&) { return ++redraws, 0u; });
    bool multiplayer = false;
    image.traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    FakeHook hook(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++image.originals, 0u; }));
    // The handler's GetKeyState('A') (0x10002a5b): the stand answers, else a key the player presses meanwhile changes it.
    static bool keyA = false;
    void*& slot = *SodSpAt<void**>(0x55138);
    void* const savedSlot = slot;
    DWORD protection = 0;
    VirtualProtect(&slot, sizeof slot, PAGE_READWRITE, &protection);
    slot = reinterpret_cast<void*>(static_cast<SHORT(WINAPI*)(int)>([](int key) -> SHORT { return key == 'A' && keyA ? SHORT(0x8000) : SHORT(0); }));
    std::mt19937 r(0x5d45);
    int bad = 0, eaten = 0, upgraded = 0, refusedPay = 0, cases = 0;
    const int n = test::Cases(4000);
    for (int c = 0; c < n && bad < 8; ++c) {
        const int local = int(r() % 8), current = r() % 10 == 0 ? (local + 1) % 8 : local;
        RandomGame(r, o, local);
        game::TownState& t = o.game.towns[0];
        const auto mix = [&](int32_t* types, int32_t* counts) {
            for (int k = 0; k < 7; ++k) {
                if (r() % 4 == 0) continue;
                types[k] = r() % 9 == 0 ? 0x38 : int32_t(t.type) * 14 + int32_t(r() % 14);
                counts[k] = r() % 6 == 0 ? int32_t(r() % 3) - 1 : 1 + int32_t(r() % 30);
            }
        };
        mix(t.garrisonTypes, t.garrisonCounts);
        for (int h : {t.garrisonHero, t.visitingHero})
            if (h >= 0) mix(o.game.heroes[size_t(h)].armyTypes, o.game.heroes[size_t(h)].armyCounts);
        for (int b = 37; b < 44; ++b)
            if (r() % 2) t.built |= game::BuildingBit(b), t.builtIncluded |= game::BuildingBit(b);
        for (int32_t& v : o.game.players[size_t(current)].resources) v = r() % 5 == 0 ? int32_t(r() % 4) : int32_t(r() % 20000);
        o.world.localPlayer = o.world.watchPlayer = o.world.netLocalPlayer = local;
        o.world.currentPlayer = current;
        o.world.townToView = 0;
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        multiplayer = r() % 8 == 0;
        h3::mod::Multiplayer() = multiplayer;
        const bool held = r() % 8 != 0;
        uistand::g_heldKey = held ? 'A' : 0;
        keyA = held;
        Contexts ctx(o, local, current);
        o.world.refused = o.world.crashed = false;
        sc::TownManager m(o.world, ctx.tw);
        m.Open();
        g_base = &m.Window();
        image.image.Build(o.game, 0, m, nullptr);
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(image.PlayerAt(p)));
            e[0] = uint8_t(p);
            std::memcpy(e + 0x9c, o.game.players[size_t(p)].resources.data(), 28);
        }
        image.Start(local, local, current);
        std::string d;
        // The eaten click.
        Message msg = RandomMessage(r, false);
        RawMessage raw(msg);
        const int hdRet = SodSpAt<int(__stdcall*)(void*, void*, void*)>(0x7090)(&hook, image.image.mgr.data(), raw.v);
        const bool eats = SodSpAccess::Eats(m, msg);
        if (eats != (image.originals == 0)) d += " eats " + std::to_string(eats) + " " + MsgText(msg);
        if (eats && hdRet != 1) d += " return";
        eaten += eats;
        // The upgrade.
        const int cell = r() % 4 == 0 ? (r() % 2 ? 0x7b : 0x7d) : int((r() % 2 ? 0x73 : 0x8c) + r() % 7);
        HookContext regs;
        regs.edi = cell, regs.ecx = int32_t(U(image.image.mgr.data()));
        regs.esi = regs.ecx;
        redraws = 0;
        const int ran = SodSpAt<LoHandler>(0x2a10)(&hook, &regs);
        const int32_t before = o.game.players[size_t(current)].resources[6];
        const bool mine = SodSpAccess::Upgrade(m, cell);
        if (mine != (ran == 0) || (ran == 0 && (regs.next != 0x5d460f || redraws != 1)))
            d += " upgraded " + std::to_string(mine) + " theirs " + std::to_string(ran == 0);
        for (int k = 1; k <= 2; ++k) {
            const sc::Strip* s = k == 1 ? m.garrisonStrip.get() : m.heroStrip.get();
            if (s->group && StripArmy(s) != image.image.Army(k)) d += " army" + StripArmy(s) + " theirs" + image.image.Army(k);
        }
        if (std::memcmp(reinterpret_cast<uint8_t*>(uintptr_t(image.PlayerAt(current))) + 0x9c,
                        o.game.players[size_t(current)].resources.data(), 28) != 0)
            d += " resources";
        upgraded += mine;
        refusedPay += held && !mine && before < 500;
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt);
        m.Close();
        g_base = nullptr;
        ++cases;
        if (!d.empty() && ++bad)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " cell " + std::to_string(cell) + ":" + d);
    }
    slot = savedSlot;
    VirtualProtect(&slot, sizeof slot, protection, &protection);
    uistand::g_heldKey = 0;
    std::printf("HdSodSp_TownClicks: %d cases, %d clicks eaten, %d upgrades, %d for want of gold, %d differ\n", cases, eaten,
                upgraded, refusedPay, bad);
    CHECK_EQ(bad, 0);
    CHECK(eaten > 0 && upgraded > 0);
}

// The guild without a spell book (LoHooks 0x5cea83 after "cannot afford", 0x5ceacb after the refusal): the window opens
// in a single-player game. And the garrison's "view hero" with no slot chosen (LoHook 0x5d52bf).
TEST(HdSodSp_GuildWithoutBook) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    bool multiplayer = false;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    void* vtable[24] = {};
    void* hook[24] = {vtable};
    std::mt19937 r(0x5cea);
    int opened = 0, closed = 0;
    for (int c = 0; c < 60; ++c) {
        const int local = int(r() % 8);
        RandomGame(r, o, local);
        game::TownState& t = o.game.towns[0];
        t.owner = int8_t(local);
        t.garrisonHero = -1, t.visitingHero = 8;
        o.game.heroes[8].owner = int8_t(local);
        t.built |= game::BuildingBit(0), t.builtIncluded |= game::BuildingBit(0);
        const bool poor = r() % 2;
        o.game.players[size_t(local)].resources[6] = poor ? 100 : 5000;
        o.world.localPlayer = o.world.watchPlayer = o.world.netLocalPlayer = o.world.currentPlayer = local;
        o.world.townToView = 0;
        multiplayer = r() % 2;
        h3::mod::Multiplayer() = multiplayer;
        HookContext ctx;
        ctx.flags = kZeroFlag;  // the question's answer was no
        SodSpAt<LoHandler>(poor ? 0x14c30 : 0x14cb0)(hook, &ctx);
        const bool theirs = ctx.next == 0x5ceaf9;
        Contexts contexts(o, local, local);
        o.world.refused = o.world.crashed = false;
        sc::TownManager m(o.world, contexts.tw);
        m.Open();
        g_base = &m.Window();
        o.windows.clear();
        o.host.dialogs.clear();
        o.host.answers.assign(4, 0x7806);
        o.st.input->head = o.st.input->tail = 0;
        SodSpAccess::Guild(m);
        const bool mine = std::any_of(o.windows.begin(), o.windows.end(),
                                      [](const std::string& w) { return w.find("Guild") != std::string::npos; });
        CHECK_EQ(mine, theirs);
        CHECK_EQ(int(o.host.dialogs.size()), 1);
        (mine ? opened : closed)++;
        m.Close();
        g_base = nullptr;
    }
    CHECK(opened > 0 && closed > 0);

    // 0x5d52bf: eax is m_destStrip, the manager in esi.
    std::vector<uint8_t> manager(0x200, 0);
    const uint32_t heroStrip = 0x1234560;
    std::memcpy(&manager[0x120], &heroStrip, 4);
    for (int32_t dest : {0, 0x777770}) {
        HookContext ctx;
        ctx.eax = dest, ctx.esi = int32_t(U(manager.data()));
        CHECK_EQ(SodSpAt<LoHandler>(0x4430)(hook, &ctx), 1);
        CHECK_EQ(ctx.eax, dest ? dest : int32_t(heroStrip));
    }
    RandomGame(r, o, 1);
    o.game.towns[0].visitingHero = 8;
    o.world.localPlayer = o.world.watchPlayer = o.world.netLocalPlayer = o.world.currentPlayer = 1;
    int32_t top[14] = {-1, -1, -1, -1, -1, -1, -1};
    sc::GarrisonManager gm;
    sc::GarrisonWindow w(o.world, gm, 8, 1, h3::town::ArmyRef{top, top + 7});
    o.world.refused = o.world.crashed = false;
    o.host.calls.clear();
    gm.destStrip = nullptr;
    SodSpAccess::Command(w, kGarrisonViewHero);
    CHECK(!o.world.crashed && !o.world.refused);
    CHECK(!o.host.calls.empty() && o.host.calls[0] == "heroView 8 1 0 0");  // then the map drawn again
}

// TurboAnimation's delays at every combat speed: a summoned stack's appearing (addArmy's call, HiHook 0x479bed) and a
// spell's effect on a hex (0x496590).
TEST(HdSodSp_TurboDelays) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int fizzle = -1, effect = -1;
    FakeHook atFizzle(traps, traps.Thunk(5, Conv::Callee, [&](const Call& c) { return fizzle = c.I(4), 0u; }));
    FakeHook atEffect(traps, traps.Thunk(4, Conv::Callee, [&](const Call& c) { return effect = c.I(2), 0u; }));
    int32_t& speed = At<int32_t>(0x69883c);
    const int32_t savedSpeed = speed;
    for (int on = 0; on < 2; ++on)
        for (int v : {-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, INT32_MAX, INT32_MIN})
            for (int delay : {75, 0, 1, 100, 1000, -1, -75, INT32_MAX}) {
                *hdopt::SodSpOption(hdopt::kTurboAnimation) = uint8_t(on);
                h3::mod::Current().sodsp.turboAnimation = on != 0;
                speed = v;
                SodSpAt<void(__stdcall*)(void*, void*, int, int, int, int, int)>(0xc1d0)(&atFizzle, nullptr, 1, 2, 3, 4, delay);
                SodSpAt<void(__stdcall*)(void*, void*, int, int, int, int)>(0xc140)(&atEffect, nullptr, 1, 2, delay, 0);
                CHECK_EQ(h3::mod::TurboDelay(delay, v), fizzle);
                CHECK_EQ(h3::mod::TurboDelay(delay, v), effect);
            }
    speed = savedSpeed;
}

// The buildings' cheat (setupExtraStuff's LoHook 0x5c380c): the dwellings SoD_SP builds first. Ours with a town whose
// type may build nothing, so that only those are built.
TEST(HdSodSp_CheatDwellings) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    SavedOptions saved;
    hd::OriginalWith original({});
    void* vtable[24] = {};
    void* hook[24] = {vtable};
    const game::TownConstants* const constants = o.world.townConstants;
    game::TownConstants none = *constants;
    for (auto& mask : none.allowed) mask = 0;
    std::mt19937 r(0x5c38);
    int built = 0, differ = 0;
    for (int c = 0; c < 200; ++c) {
        const int local = int(r() % 8);
        RandomGame(r, o, local);
        game::TownState& t = o.game.towns[0];
        t.owner = int8_t(local);
        for (int b = 30; b < game::kBuildingCount; ++b) {
            t.built &= ~game::BuildingBit(b), t.builtIncluded &= ~game::BuildingBit(b);
            if (r() % 3 == 0) t.built |= game::BuildingBit(b), t.builtIncluded |= game::BuildingBit(b);
        }
        std::vector<int> theirs, mine;
        uint64_t image = t.builtIncluded;
        {
            calltrap::Traps traps;
            traps.Add(0x4305a0, 2, Conv::Callee, [&](const Call& call) {
                CHECK_EQ(call.I(1) & 0xff, 1);  // the mask with the buildings a building includes
                return uint32_t((image & game::BuildingBit(call.I(0))) != 0);
            });
            traps.Add(0x5bf1e0, 3, Conv::Callee, [&](const Call& call) {
                CHECK_EQ(call.I(1) & 0xff, 0);
                CHECK_EQ(call.I(2) & 0xff, 0);
                theirs.push_back(call.I(0));
                return 0u;
            });
            std::vector<uint8_t> manager(0x40, 0);  // its town at +0x38 only passes through
            HookContext ctx;
            ctx.ecx = int32_t(U(manager.data()));
            CHECK_EQ(SodSpAt<LoHandler>(0xfe70)(hook, &ctx), 1);
        }
        o.world.localPlayer = o.world.watchPlayer = o.world.netLocalPlayer = o.world.currentPlayer = local;
        o.world.townToView = 0;
        Contexts contexts(o, local, local);
        contexts.tw.buildAllBuildings = false;
        o.world.refused = o.world.crashed = false;
        sc::TownManager m(o.world, contexts.tw);
        m.Open();
        g_base = &m.Window();
        const uint64_t before = t.builtIncluded;
        contexts.tw.buildAllBuildings = true;
        o.world.townConstants = &none;
        SodSpAccess::Extra(m);
        o.world.townConstants = constants;
        CHECK(!o.world.refused && !o.world.crashed);
        // (buildBuilding's own consequences for the town's other buildings are its own tests')
        for (int b = 30; b < game::kBuildingCount; ++b)
            if (~before & t.builtIncluded & game::BuildingBit(b)) mine.push_back(b);
        if (mine != theirs && ++differ < 6) {
            std::string text = "case " + std::to_string(c) + ": SoD_SP";
            for (int b : theirs) text += " " + std::to_string(b);
            text += ", ours";
            for (int b : mine) text += " " + std::to_string(b);
            test::Fail(__FILE__, __LINE__, text);
        }
        built += int(mine.size());
        m.Close();
        g_base = nullptr;
    }
    std::printf("  %d dwellings built\n", built);
    CHECK_EQ(differ, 0);
    CHECK(built > 0);
}

// The gift past the most (LoHook 0x5eda0a): the sum SoD_SP leaves over random and boundary amounts; the windows'
// arithmetic itself is Diff_TownMarket's.
TEST(HdSodSp_GiftOverflow) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    void* vtable[24] = {};
    void* hook[24] = {vtable};
    const int32_t values[] = {0, 1, 100, -1, -100, INT32_MAX, INT32_MAX - 1, INT32_MIN, INT32_MIN + 5, 0x40000000};
    int capped = 0;
    for (int32_t have : values)
        for (int32_t gift : values) {
            int32_t theirs = have;
            HookContext ctx;
            ctx.eax = int32_t(U(&theirs)), ctx.edx = gift;
            if (SodSpAt<LoHandler>(0xe5a0)(hook, &ctx) == 1) theirs = int32_t(uint32_t(theirs) + uint32_t(gift));
            else ++capped;
            h3::map::NewMapGame g;
            g.players[1].resources[3] = have;
            h3::town::Market m;
            h3::town::MarketWorld w;
            w.game = &g;
            w.currentPlayer = 0;
            m.selected = 3, m.left = 0, m.rightAmount = gift;
            m.recipients[0] = 1;
            if (h3::town::GiveExecute(m, w) != 0) continue;
            CHECK_EQ(g.players[1].resources[3], theirs);
        }
    CHECK(capped > 0);
}

// The garrison's quick view (HiHook 0x530db8): the level of the exact numbers with Alt alone held, in a single-player
// game, unless the map maker forbids it.
TEST(HdSodSp_GarrisonAlt) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    bool multiplayer = false;
    int level = -1;
    traps.Add(kIsMultiplayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(multiplayer); });
    FakeHook hook(traps, traps.Thunk(2, Conv::Callee, [&](const Call& c) { return level = c.I(1), 0u; }));
    int32_t& state = *reinterpret_cast<int32_t*>(SodSp() + 0x66670);
    const int32_t savedState = state;
    uint8_t& feature = SodSp()[hdopt::SodSpGameState::kFeatures + h3::mod::kFeatureNoAltDetails];
    for (int keys : {0, 0x20, 0x21, 0x24, 4, 1})
        for (int forbidden = 0; forbidden < 2; ++forbidden)
            for (int mp = 0; mp < 2; ++mp)
                for (int shown = 0; shown < 4; ++shown) {
                    state = keys, feature = uint8_t(forbidden), multiplayer = mp != 0;
                    SodSpAt<void(__stdcall*)(void*, void*, void*, int)>(0x23780)(&hook, nullptr, nullptr, shown);
                    h3::mod::SodSpSessionState().features[h3::mod::kFeatureNoAltDetails] = feature;
                    h3::mod::Multiplayer() = multiplayer;
                    CHECK_EQ(sc::GarrisonViewLevel(shown, keys), level);
                }
    state = savedState;
}

// The sound archives (loadSoundHeaders' HiHook 0x5987a0 sorts the directories, GetSoundFile's LoHook 0x55c46c searches
// them by halves): every name of the game's archives is found as our linear search finds it.
TEST(HdSodSp_SoundSearch) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    SavedOptions saved;
    hd::OriginalWith original({});
    constexpr uint32_t kArrays[] = {0x69d898, 0x69d89c, 0x69d8a0}, kCounts[] = {0x69e5f8, 0x69e5fc, 0x69e5f4};
    std::vector<h3::res::SndEntry> theirs[3];
    std::vector<h3::res::SndEntry> ours[3];
    const char* const names[] = {"/Data/Heroes3.snd", "/Data/h3ab_ahd.snd"};
    std::vector<std::pair<uint32_t, uint32_t>> globals;
    for (int i = 0; i < 3; ++i) {
        if (i < 2) {
            h3::res::SndArchive a;
            if (!a.Open(test::OriginalDir() + names[i])) SKIP("no sound archives");
            ours[i] = theirs[i] = a.Entries();
        }
        for (uint32_t at : {kArrays[i], kCounts[i]}) globals.push_back({at, At<uint32_t>(at)});
        At<uint32_t>(kArrays[i]) = U(theirs[i].data());
        At<uint32_t>(kCounts[i]) = uint32_t(theirs[i].size());
    }
    calltrap::Traps traps;
    FakeHook hook(traps, traps.Thunk(0, Conv::Callee, [](const Call&) { return 1u; }));
    CHECK_EQ(int(SodSpAt<uint8_t(__stdcall*)(void*)>(0x101a0)(&hook)), 1);
    int found = 0, bad = 0, moved = 0;
    for (int i = 0; i < 2; ++i)
        for (size_t j = 0; j < ours[i].size(); ++j) {
            const auto nameOf = [](const h3::res::SndEntry& e) { return std::string(e.name, strnlen(e.name, sizeof e.name)); };
            const std::string name = nameOf(ours[i][j]);
            size_t first = 0;
            while (_stricmp(nameOf(ours[i][first]).c_str(), name.c_str()) != 0) ++first;
            uint32_t entries = U(theirs[i].data()), slot = U(&entries);
            std::vector<uint32_t> frame(32, 0);
            frame[31 - 12] = U(name.c_str());  // [ebp - 0x30]
            HookContext ctx;
            ctx.ecx = int32_t(theirs[i].size());
            ctx.esi = int32_t(U(&slot));
            ctx.ebp = int32_t(U(&frame[31]));
            slot = U(&entries);
            CHECK_EQ(SodSpAt<LoHandler>(0x10270)(&hook, &ctx), 0);
            const bool ok = ctx.next == 0x55c4af && size_t(ctx.edi) < theirs[i].size() &&
                            theirs[i][size_t(ctx.edi)].offset == ours[i][first].offset &&
                            theirs[i][size_t(ctx.edi)].size == ours[i][first].size;
            if (!ok && ++bad < 6) test::Fail(__FILE__, __LINE__, name);
            found += ok;
            moved += ok && size_t(ctx.edi) != first;
        }
    for (const auto& [at, v] : globals) At<uint32_t>(at) = v;
    std::printf("HdSodSp_SoundSearch: %d sounds found, %d at another place of the sorted list, %d differ\n", found, moved, bad);
    CHECK_EQ(bad, 0);
}

// SoD_SP.Development at a map's start (HiHook 0x4c2145 on loadMap's NewSMapHeader::read, handler 0x10010010): the
// version still in the game's mapInfo picks an RoE or an AB game; then the header is read as before.
TEST(HdSodSp_DevelopmentMapKind) {
    if (!SodSp()) SKIP("SoD_SP.dll not loaded");
    CHECK(hd::ChainOwners(0x4c2145) == std::vector<std::string>{"SoD_SP"});
    SavedOptions saved;
    hd::OriginalWith original({});
    constexpr uint32_t kGamePtr = 0x699538, kDevelopmentByte = 0x6666d, kAnswer = 0x51;
    constexpr size_t kMapKind = 0x1f698;
    std::vector<uint8_t> image(0x4e7d0, 0);
    const uint32_t savedGame = At<uint32_t>(kGamePtr);
    uint8_t& option = SodSp()[kDevelopmentByte];
    const uint8_t savedOption = option;
    calltrap::Traps traps;
    std::array<uint32_t, 8> header{};
    std::vector<uint32_t> seen;
    FakeHook hook(traps, traps.Thunk(2, Conv::Callee, [&](const Call& c) {
        seen = {c.ecx, c.A(0), c.A(1)};
        return kAnswer;
    }));
    std::mt19937 r(0x4c2145);
    int changed = 0, bad = 0;
    for (int c = 0; c < 600 && bad < 4; ++c) {
        static const int32_t kVersions[] = {0, -1, 0x0d, 0x0e, 0x0f, 0x14, 0x15, 0x16, 0x1b, 0x1c, 0x1d, 0x1f, 0x33};
        const int32_t version = kVersions[r() % std::size(kVersions)], kind = r() % 8 ? int32_t(r() % 3) : int32_t(r());
        const bool on = r() % 2;
        option = on;
        h3::mod::Current().sodsp.development = on;
        header[0] = uint32_t(version);
        std::memcpy(&image[kMapKind], &kind, 4);
        const uint32_t a = r(), b = r();
        seen.clear();
        At<uint32_t>(kGamePtr) = U(image.data());
        const uint32_t answer =
            SodSpAt<uint32_t(__stdcall*)(void*, void*, uint32_t, uint32_t)>(0x10010)(&hook, header.data(), a, b);
        At<uint32_t>(kGamePtr) = savedGame;
        int32_t theirs = 0;
        std::memcpy(&theirs, &image[kMapKind], 4);
        const bool same = theirs == h3::mod::SodSpDevelopmentMapKind(kind, version) && answer == kAnswer &&
                          seen == std::vector<uint32_t>{U(header.data()), a, b};
        changed += theirs != kind;
        if (!same) test::Fail(__FILE__, __LINE__, "version " + std::to_string(version) + " kind " + std::to_string(kind)), ++bad;
    }
    option = savedOption;
    CHECK(changed > 0);
}

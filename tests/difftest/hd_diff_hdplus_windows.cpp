// HD+'s own handlers on the windows and the texts (Options::Hd::plus) that share a hook chain with others or end outside
// the game, called alone against ours: the town's clicks (0x01099400), the look at a hero (0x01099a20), the colours of
// game.pal (0x0104f890), a click on a web address (0x01076000), the watched player's record (0x01098840). The
// rest runs in the ordinary diff tests with H3_HD_OPTIONS=HD+.Windows=1 (re/notes/hd_mod.md "HD+: the town and the
// other windows").
#include "difftest/hd_town_stand.h"
#include "h3/mod/hdplus.h"
#include "h3/res/loader.h"
#include "h3/ui/screens/quest_log.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"

namespace {
constexpr uint32_t kTownMainRva = 0x99400, kHeroViewRva = 0x99a20, kPaletteRva = 0x4f890, kAddressRva = 0x76000,
                   kWatchedRva = 0x118a04;

// A module's import replaced for a scope: the handler's calls of Windows are recorded, never made.
class Import {
public:
    Import(uint8_t* module, const char* function, void* stand) {
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(module);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(module + dos->e_lfanew);
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(module + dir.VirtualAddress); d->Name; ++d) {
            const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA*>(module + d->OriginalFirstThunk);
            auto* slots = reinterpret_cast<IMAGE_THUNK_DATA*>(module + d->FirstThunk);
            for (; names->u1.AddressOfData; ++names, ++slots) {
                if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
                const auto* name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(module + names->u1.AddressOfData);
                if (std::strcmp(name->Name, function) == 0) slot_ = reinterpret_cast<uint32_t*>(&slots->u1.Function);
            }
        }
        if (slot_) saved_ = *slot_, Write(U(stand));
    }
    ~Import() {
        if (slot_) Write(saved_);
    }
    Import(const Import&) = delete;
    Import& operator=(const Import&) = delete;
    explicit operator bool() const { return slot_ != nullptr; }

private:
    void Write(uint32_t v) {
        DWORD old = 0;
        VirtualProtect(slot_, 4, PAGE_READWRITE, &old);
        *slot_ = v;
        VirtualProtect(slot_, 4, old, &old);
    }
    uint32_t* slot_ = nullptr;
    uint32_t saved_ = 0;
};
// The injections a test keeps, without those of H3_HD_DROP (the proof that the test needs them).
std::vector<uint32_t> Kept(std::vector<uint32_t> keep) {
    if (const char* drop = std::getenv("H3_HD_DROP"))
        keep.erase(std::remove(keep.begin(), keep.end(), uint32_t(std::strtoul(drop, nullptr, 16))), keep.end());
    return keep;
}
struct PlusField {
    h3::mod::Options saved = h3::mod::Current();
    explicit PlusField(bool on = true) { h3::mod::Current().hd.plus = on; }
    ~PlusField() { h3::mod::Current() = saved; }
};
}  // namespace

// townManager::main's link: clicks on every building of every town type, one's own turn and not, the visiting hero
// one's own, an ally's or none, the mouse in the window and beside it.
TEST(HdPlus_TownClicks) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    PlusField plus;
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    FakeHook hook(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++image.originals, 7u; }));
    int strips = 0;
    image.traps.Add(0x5aa0c0, 2, Conv::Callee, [&](const Call& c) { return strips += c.I(0) == 1 && c.I(1) == -1, 0u; });
    std::vector<int> shown;
    image.traps.Add(0x603190, 4, Conv::Callee, [&](const Call& c) { return shown.push_back(c.I(2) * 10000 + c.I(3)), 0u; });
    using Handler = int32_t(__stdcall*)(void*, void*, void*);
    const Handler handler = reinterpret_cast<Handler>(HdSod() + kTownMainRva);
    std::mt19937 r(0x99400);
    int bad = 0, eaten = 0, dropped = 0, passed = 0;
    const int n = test::Cases(3000);
    for (int c = 0; c < n && bad < 10; ++c) {
        const int local = int(r() % 8), current = r() % 2 ? (local + 1 + int(r() % 7)) % 8 : local;
        RandomGame(r, o, local);
        o.world.localPlayer = o.world.watchPlayer = local;
        o.world.currentPlayer = current;
        o.world.townToView = 0;
        h3::game::TownState& t = o.game.towns[0];
        static const int kTypes[] = {3, 4, 6, 8};
        if (r() % 3) t.type = uint8_t(kTypes[r() % 4]);
        if (t.owner != local && o.game.playerTowns[size_t(local)].count == 0) continue;
        if (t.visitingHero >= 0 && r() % 2) o.game.heroes[size_t(t.visitingHero)].owner = int8_t((local + 1 + r() % 7) % 8);
        const Selection sel = RandomSelection(r, o.game, false);
        Message msg;
        msg.id = r() % 10 ? 0x200 : int(r() % 5);
        msg.codeX = r() % 6 ? 12 : 13;
        static const int kCodes[] = {0x11, 0x15, 0xd, 7, 0x16, 0x17, 0xe, 0x10};
        msg.codeY = r() % 4 ? kCodes[r() % 8] : int(r() % 0x34) - 2;
        msg.mouseX = int(r() % 900) - 20, msg.mouseY = int(r() % 700) - 20;
        Contexts ctx(o, local, current);
        o.world.refused = false;
        sc::TownManager m(o.world, ctx.tw);
        m.Open();
        Put(m, sel);
        image.image.Build(o.game, 0, m, nullptr);
        image.image.PutSelection(sel);
        image.Start(local, local, current);
        const auto word = [](int v) { return reinterpret_cast<void*>(uintptr_t(uint32_t(v))); };
        image.windowObj[0x18 / 4] = word(m.Window().x), image.windowObj[0x1c / 4] = word(m.Window().y);
        image.windowObj[0x20 / 4] = word(m.Window().width), image.windowObj[0x24 / 4] = word(m.Window().height);
        strips = 0, shown.clear();
        RawMessage raw(msg);
        const int32_t hdRet = handler(&hook, image.image.mgr.data(), raw.v);
        const std::optional<int> mine = Access::Plus(m, msg);
        std::string d;
        if (mine.has_value() == (image.originals != 0)) d += mine ? " ours eats it" : " HD eats it";
        if (mine && *mine != hdRet) d += " return";
        if (Get(m).Text() != image.image.GetSelection().Text()) d += " selection" + Get(m).Text() + " HD" + image.image.GetSelection().Text();
        if (strips != 0 && (strips != 2 || shown != std::vector<int>{8000600})) d += " HD draws otherwise";
        dropped += strips == 2, eaten += mine && !strips, passed += !mine;
        m.Close();
        if (!d.empty())
            ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " " + MsgText(msg) + " town " + std::to_string(t.type) +
                                                      " local " + std::to_string(local) + " current " + std::to_string(current) + d);
    }
    std::printf("HdPlus_TownClicks: %d eaten, %d dropped the selection, %d passed on\n", eaten, dropped, passed);
    CHECK_EQ(bad, 0);
    CHECK(eaten > 20 && dropped > 50 && passed > 50);
}

// heroView's link: which heroes' screens open.
TEST(HdPlus_HeroView) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    PlusField plus;
    h3::mod::Current().sodsp.loaded = false;  // the link alone
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    FakeHook hook(image.traps, image.traps.Thunk(2, Conv::Callee, [&](const Call&) { return ++image.originals, 7u; }));
    using Handler = int32_t(__stdcall*)(void*, int32_t, int32_t, int32_t, int32_t);
    const Handler handler = reinterpret_cast<Handler>(HdSod() + kHeroViewRva);
    std::mt19937 r(0x99a20);
    int bad = 0, open = 0, closed = 0;
    for (int c = 0; c < 400 && bad < 10; ++c) {
        const int local = int(r() % 8), hero = r() % 10 ? int(r() % h3::game::kHeroCount) : -1;
        const int owner = r() % 4 == 0 ? -1 : r() % 2 ? local : int(r() % 8);
        if (hero >= 0) {
            o.game.heroes[size_t(hero)] = h3::game::HeroState();
            o.game.heroes[size_t(hero)].owner = int8_t(owner);
            herotest::WriteHero(image.image.Hero(hero), o.game.heroes[size_t(hero)]);
        }
        image.Start(local, local, local);
        handler(&hook, hero, 0, 0, 0);
        int windows = 0;
        sc::HeroViewFrame f;
        f.game = &o.game;
        f.tables = &o.port->heroTables;
        f.currentPlayer = f.localPlayer = local;
        f.trimLoopingSounds = [](int) {};
        f.demobilizeCurrHero = [] { return 0; };
        f.window = [&] { return ++windows, 0; };
        f.reseed = [] {};
        f.dismissed = [](int, bool) { return 0; };
        sc::HeroViewFramed(f, hero, 0, false);
        open += windows, closed += !windows;
        if (windows != image.originals)
            ++bad, test::Fail(__FILE__, __LINE__, "hero " + std::to_string(hero) + " of " + std::to_string(owner) + " looked at by " +
                                                      std::to_string(local) + ": windows " + std::to_string(windows) + " HD " +
                                                      std::to_string(image.originals));
    }
    CHECK_EQ(bad, 0);
    CHECK(open > 50 && closed > 50);
}

// heroView 0x4e1a70 with the running chain of both mods, HD+'s link (0x01099a20) and SoD_SP's (0x10023810), as the mods
// load: called directly, through SoD_SP's look at a hero (0x10022990) and through its hook of the battle's right click
// (0x100236d0). Whose hero's window opens, in one's own turn and in another's.
TEST(HdPlus_HeroViewChain) {
    auto* sodSp = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!HdSod() || !sodSp) SKIP("HD_SOD.dll and SoD_SP.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    constexpr uint32_t kHeroView = 0x4e1a70, kLookRva = 0x22990, kBattleClickRva = 0x236d0, kHeldKeysRva = 0x66670,
                       kNoAltDetailsRva = 0x666e2, kKeptOriginalRva = 0x69e08;
    constexpr uint32_t kAltHeld = 0x20, kCombatHeroes = 0x4fdc, kHeroCell = 0xfc, kMouseManager = 0x6992b0;
    const std::vector<std::string> owners = hd::ChainOwners(kHeroView);
    std::printf("HdPlus_HeroViewChain: the links, the outer first:");
    for (const std::string& name : owners) std::printf(" %s", name.c_str());
    std::printf("\n");
    if (std::find(owners.begin(), owners.end(), "HD+") == owners.end()) SKIP("a copy without HD+");
    CHECK(owners == (std::vector<std::string>{"SoD_SP", "HD+"}));
    PlusField plus;
    h3::mod::Current().sodsp.loaded = true;
    hd::OriginalWith original({kHeroView});
    ImageCalls image(*o.port);
    calltrap::Traps traps;  // over the image's: its operator new is trapped twice
    int opened = 0;
    std::vector<void*> windowVt(32, nullptr);
    windowVt[0] = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
    windowVt[0x18 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++opened, 0u; });  // doModal
    traps.Add(0x41a140, 1, Conv::Callee, [](const Call&) { return 0u; });  // trimLoopingSounds
    traps.Add(0x4de980, 0, Conv::Callee, [&](const Call& c) {              // THeroScreenWindow's constructor
        *reinterpret_cast<uint32_t*>(uintptr_t(c.ecx)) = U(windowVt.data());
        return c.ecx;
    });
    std::vector<uint8_t> window(0x200, 0), combat(0x5400, 0), mouse(0x100, 0);
    traps.Add(0x617492, 0, Conv::Cdecl, [&](const Call&) { return U(window.data()); });
    traps.Add(0x5ffff0, 0, Conv::Callee, [](const Call&) { return 0u; });  // setWinText
    traps.Add(0x4e1cc0, 0, Conv::Callee, [](const Call&) { return 0u; });  // setupHeroView
    traps.Add(0x4baa40, 0, Conv::Callee, [](const Call&) { return 0u; });  // isLocalHuman
    traps.Add(0x40ebe0, 2, Conv::Callee, [](const Call&) { return 0u; });  // reseed
    traps.Add(0x4e4c00, 1, Conv::Callee, [](const Call&) { return 1500u; });  // getMobility(on water)
    traps.Add(0x4ba6a0, 1, Conv::Callee, [](const Call&) { return 0u; });  // the hero's place in the player's list
    traps.Add(0x50cea0, 2, Conv::Callee, [](const Call&) { return 0u; });  // setPointer
    traps.Add(0x4ce950, 0, Conv::Callee, [](const Call&) { return 0u; });  // isMultiplayer
    int passedOn = 0;
    FakeHook click(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++passedOn, 0u; }));
    void* const forward = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
    for (void*& slot : click.slots)
        if (!slot) slot = forward;
    uint32_t& kept = *reinterpret_cast<uint32_t*>(sodSp + kKeptOriginalRva);
    uint32_t& keys = *reinterpret_cast<uint32_t*>(sodSp + kHeldKeysRva);
    uint8_t& noDetails = sodSp[kNoAltDetailsRva];
    const uint32_t keptWas = kept, keysWas = keys, mouseWas = At<uint32_t>(kMouseManager);
    const uint8_t noDetailsWas = noDetails;
    kept = 0, keys = kAltHeld, noDetails = 0;  // SoD_SP asks its hook again for the original
    At<uint32_t>(kMouseManager) = U(mouse.data());
    enum Way { kCall, kLook, kBattle, kWays };
    static const char* const kWayNames[kWays] = {"heroView", "SoD_SP's look", "the battle's right click"};
    std::array<std::array<int, 3>, kWays> theirs{}, cases{};  // by the hero's owner: this player, another, nobody
    std::mt19937 r(0x4e1a70);
    int bad = 0;
    for (int c = 0; c < 600; ++c) {
        const int local = int(r() % 8), current = r() % 2 ? local : int(r() % 8), hero = int(r() % h3::game::kHeroCount);
        const int whose = int(r() % 3), way = int(r() % kWays);
        const int owner = whose == 0 ? local : whose == 1 ? (local + 1 + int(r() % 7)) % 8 : -1;
        h3::game::HeroState& h = o.game.heroes[size_t(hero)];
        h = h3::game::HeroState();
        h.id = hero, h.owner = int8_t(owner);
        uint8_t* const record = image.image.Hero(hero);
        herotest::WriteHero(record, h);
        image.Start(local, local, current);
        opened = 0;
        if (way == kCall) {
            ref::CallFast<int>(ref::Addr{kHeroView, 0}, hero, 0, 0, 0);
        } else if (way == kLook) {
            reinterpret_cast<void(__fastcall*)(void*, void*)>(sodSp + kLookRva)(record, nullptr);
        } else {
            const int side = int(r() % 2);
            *reinterpret_cast<uint32_t*>(&combat[kCombatHeroes + 4 * (kHeroCell + size_t(side))]) = U(record);
            reinterpret_cast<int(__stdcall*)(void*, void*, int)>(sodSp + kBattleClickRva)(&click, combat.data(), int(kHeroCell) + side);
        }
        int windows = 0;
        sc::HeroViewFrame f;
        f.game = &o.game;
        f.tables = &o.port->heroTables;
        f.currentPlayer = current, f.localPlayer = local, f.viewOnly = way != kCall;
        f.trimLoopingSounds = [](int) {};
        f.demobilizeCurrHero = [] { return 0; };
        f.window = [&] { return ++windows, 0; };
        f.reseed = [] {};
        f.dismissed = [](int, bool) { return 0; };
        sc::HeroViewFramed(f, hero, 0, false);
        ++cases[size_t(way)][size_t(whose)], theirs[size_t(way)][size_t(whose)] += opened;
        if (windows != opened && ++bad < 10)
            test::Fail(__FILE__, __LINE__, std::string(kWayNames[way]) + ": hero of " + std::to_string(owner) + ", local " +
                                               std::to_string(local) + ", in turn " + std::to_string(current) + ": windows " +
                                               std::to_string(windows) + ", the mods " + std::to_string(opened));
    }
    kept = keptWas, keys = keysWas, noDetails = noDetailsWas;
    At<uint32_t>(kMouseManager) = mouseWas;
    for (int way = 0; way < kWays; ++way)
        std::printf("  %s: opened own %d of %d, another's %d of %d, nobody's %d of %d\n", kWayNames[way], theirs[size_t(way)][0],
                    cases[size_t(way)][0], theirs[size_t(way)][1], cases[size_t(way)][1], theirs[size_t(way)][2], cases[size_t(way)][2]);
    CHECK_EQ(passedOn, 0);
    CHECK_EQ(bad, 0);
}

// The four network waits HD.TE makes unsigned: the compare and the jump behind it as they stand in the image, taken for
// random differences of two clocks, against ours.
TEST(HdPlus_NetWaits) {
    struct Site {
        uint32_t compare, jump, interval;  // interval: ours, with "not longer than" as "shorter than one more"
    };
    constexpr Site kSites[] = {{0x555216, 0x55521b, 200}, {0x5555b4, 0x5555b9, 1001}, {0x555621, 0x555626, 3000}, {0x578e40, 0x578e43, 75}};
    std::vector<uint32_t> keep;
    for (const Site& s : kSites) keep.push_back(s.jump);
    hd::OriginalWith original(Kept(keep));
    PlusField plus;
    std::mt19937 r(0x55521b);
    int bad = 0, past = 0, still = 0;
    for (const Site& s : kSites) {
        const uint8_t* compare = reinterpret_cast<const uint8_t*>(uintptr_t(s.compare));
        const uint8_t* jump = reinterpret_cast<const uint8_t*>(uintptr_t(s.jump));
        uint32_t limit = compare[2];  // 83 f8 imm8, or 3d imm32
        if (compare[0] == 0x3d) std::memcpy(&limit, compare + 1, 4);
        const int condition = (jump[0] == 0x0f ? jump[1] : jump[0]) & 0xf;
        for (int k = 0; k < 4000; ++k) {
            const uint32_t elapsed = k % 2 ? uint32_t(r()) : r() % (limit * 2) + (k % 4 ? 0 : 0x80000000u);
            bool skips = false;
            if (condition == 0x2) skips = elapsed < limit;
            else if (condition == 0x6) skips = elapsed <= limit;
            else if (condition == 0xc) skips = int32_t(elapsed) < int32_t(limit);
            else if (condition == 0xe) skips = int32_t(elapsed) <= int32_t(limit);
            else ++bad;
            (skips ? still : past)++;
            bad += skips != h3::mod::WaitsStill(elapsed, s.interval);
        }
    }
    CHECK_EQ(bad, 0);
    CHECK(past > 1000 && still > 1000);
}

// The quest log's constructor with wzx_HW's hook on it (0x52dda0, HW_SOD 0x10004d80): the keys of its exit button.
TEST(HdPlus_QuestLogEscape) {
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    constexpr uint32_t kConstructor = 0x52dda0, kGetWidget = 0x5ff5b0, kKeysBegin = 0x4c, kKeysEnd = 0x50;
    hd::OriginalWith original(Kept({kConstructor}));
    PlusField plus;
    std::vector<uint8_t> window(0x200, 0);
    ref::CallThis<void*>(ref::Addr{kConstructor, 0}, static_cast<void*>(window.data()));
    const uint8_t* exit = ref::CallThis<const uint8_t*>(ref::Addr{kGetWidget, 0}, static_cast<void*>(window.data()), sc::QuestLogWindow::kExit);
    CHECK(exit != nullptr);
    if (!exit) return;
    const int32_t* begin = *reinterpret_cast<const int32_t* const*>(exit + kKeysBegin);
    const int32_t* end = *reinterpret_cast<const int32_t* const*>(exit + kKeysEnd);
    const std::vector<int> theirs(begin, end);
    sc::QuestLogWorld log;
    sc::QuestLogWindow mine(o.world, log);
    const auto* button = static_cast<const h3::ui::Button*>(mine.GetWidget(sc::QuestLogWindow::kExit));
    CHECK(button->hotKeys == theirs);
    CHECK_EQ(theirs.size(), size_t(2));
}

// The palette game.pal and another, as HD's handler leaves the image's object, in 16 bits and in 32.
TEST(HdPlus_TextColours) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    constexpr uint32_t kGetPalette = 0x55b5f0;
    hd::OriginalWith original(Kept({kGetPalette}));
    calltrap::Traps traps;
    constexpr uint32_t kEntries = 0x1c, kWide = 0x218, kKind = 0x14, kWidePalette = 0x61, kDepthAt = 0x5fa22b;
    std::vector<uint8_t> palette(0x300);
    std::vector<uint32_t> wide(256);
    FakeHook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return U(palette.data()); }));
    const auto handler = reinterpret_cast<void*(__stdcall*)(void*, const char*)>(HdSod() + kPaletteRva);
    DWORD old = 0;
    uint8_t& depth = At<uint8_t>(kDepthAt);
    VirtualProtect(&depth, 1, PAGE_EXECUTE_READWRITE, &old);
    const uint8_t savedDepth = depth;
    int changed = 0;
    for (const char* name : {"game.pal", "GAME.PAL", "players.pal"}) {
        PlusField off(false);
        // The original's palette from a cache of its own.
        h3::res::ResourceCache plainCache, plusCache;
        h3::res::ResourceContext plainCtx = o.st.ctx, plusCtx = o.st.ctx;
        plainCtx.cache = &plainCache, plusCtx.cache = &plusCache;
        const auto* plain = h3::res::LoadPalette565(plainCtx, name);
        h3::mod::Current().hd.plus = true;
        const auto* mine = h3::res::LoadPalette565(plusCtx, name);
        CHECK(plain && mine);
        if (!plain || !mine) continue;
        std::memcpy(&palette[kEntries], plain->colors.data(), 512);
        std::copy(plain->colors.deep.begin(), plain->colors.deep.end(), wide.begin());
        *reinterpret_cast<uint32_t*>(&palette[kKind]) = kWidePalette;
        *reinterpret_cast<uint32_t*>(&palette[kWide]) = U(wide.data());
        depth = 4;
        handler(&hook, name);
        const uint16_t* narrow = reinterpret_cast<const uint16_t*>(&palette[kEntries]);
        for (size_t i = 0; i < 256; ++i) {
            if (i < 0xfe) CHECK_EQ(int(mine->colors[i]), int(narrow[i]));  // (the address of the wide colours lies over the last two)
            CHECK_EQ(mine->colors.deep[i] & 0xffffffu, wide[i] & 0xffffffu);
            changed += mine->colors[i] != plain->colors[i];
        }
        // The game's own function with HD's hook on it (the palette object of the image's cache).
        const uint8_t* image = ref::CallFast<const uint8_t*>(ref::Addr{kGetPalette, 0}, name);
        CHECK(image != nullptr);
        if (!image) continue;
        const uint16_t* got = reinterpret_cast<const uint16_t*>(image + kEntries);
        // (the entries that are HD's: the others hang on the pixel format, which the image does not have set here)
        for (size_t i = 0; i < 0xfe; ++i)
            if (mine->colors[i] != plain->colors[i]) CHECK_EQ(int(mine->colors[i]), int(got[i]));
    }
    depth = savedDepth;
    VirtualProtect(&depth, 1, old, &old);
    CHECK(changed >= 2 * 10);
}

namespace {
std::vector<std::string> g_system;  // what HD's handler asks of Windows
BOOL WINAPI StandShowWindow(HWND, int how) { return g_system.push_back("show " + std::to_string(how)), TRUE; }
void WINAPI StandKey(BYTE key, BYTE, DWORD flags, ULONG_PTR) { g_system.push_back("key " + std::to_string(key) + " " + std::to_string(flags)); }
HINSTANCE WINAPI StandExecute(HWND, LPCSTR verb, LPCSTR file, LPCSTR, LPCSTR, INT) {
    g_system.push_back(std::string(verb) + " " + file);
    return nullptr;
}
}  // namespace

// textWidget::main's link: presses along texts with an address, two of them, one in braces, https before http, none.
TEST(HdPlus_WebAddress) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    PlusField plus;
    constexpr uint32_t kTextWidgetMain = 0x5bc860;
    hd::OriginalWith original(Kept({kTextWidgetMain}));
    calltrap::Traps traps;
    int originals = 0;
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 7u; }));
    Import show(HdSod(), "ShowWindow", &StandShowWindow), key(HdSod(), "keybd_event", &StandKey),
        execute(HdSod(), "ShellExecuteA", &StandExecute);
    CHECK(show && key && execute);
    if (!show || !key || !execute) return;  // never the real ones
    constexpr uint32_t kClickSample = 0x694df4;
    const uint32_t savedSample = At<uint32_t>(kClickSample);
    At<uint32_t>(kClickSample) = 0;
    struct Host : uistand::UiStandHost {
        std::vector<std::string> opened;
        void OpenWebAddress(const std::string& address) override { opened.push_back(address); }
    } host;
    h3::ui::UiHost* const savedHost = o.st.ui.host;
    o.st.ui.host = &host;
    using Handler = int32_t(__stdcall*)(void*, void*, void*);
    const Handler handler = reinterpret_cast<Handler>(HdSod() + kAddressRva);
    static const char* const kTexts[] = {"http://heroes.example/maps", "See http://a.example/x for more", "{Map} by A {https://b.example}, 2003",
                                         "https://one.example http://two.example/ end", "no address here, http:/x", "", "http://", "x\nhttp://c.example\ny"};
    std::mt19937 r(0x76000);
    int bad = 0, opened = 0, cases = 0;
    for (const char* text : kTexts)
        for (const char* fontName : {"smalfont.fnt", "medfont.fnt"})
            for (int c = 0; c < 400 && bad < 10; ++c, ++cases) {
                h3::ui::Window window(o.st.ui, int(r() % 200), int(r() % 200), 600, 400, 1);
                auto widget = std::make_unique<h3::ui::TextWidget>(o.st.ui, int(r() % 100), int(r() % 100), 60 + int(r() % 340), 20, text,
                                                                   fontName, 1, 5, 0, 0, 8);
                h3::ui::TextWidget* w = window.Own(std::move(widget));
                window.AddWidget(w, -1);
                w->status = int16_t(r() % 8 ? 6 : r() % 8);
                Message msg;
                msg.id = r() % 10 ? 8 : int(r() % 0x20);
                msg.mouseX = window.x + w->x - 5 + int(r() % uint32_t(w->width + 10));
                msg.mouseY = window.y + w->y - 3 + int(r() % 26);
                // The image's widget: its window, place, status, text and the font with its widths.
                std::array<uint32_t, 0x20> parent{}, raw{};
                parent[6] = uint32_t(window.x), parent[7] = uint32_t(window.y);
                uint8_t* b = reinterpret_cast<uint8_t*>(raw.data());
                raw[1] = U(parent.data());
                *reinterpret_cast<uint16_t*>(b + 0x16) = uint16_t(w->status);
                *reinterpret_cast<int16_t*>(b + 0x18) = int16_t(w->x), *reinterpret_cast<int16_t*>(b + 0x1a) = int16_t(w->y);
                *reinterpret_cast<uint16_t*>(b + 0x1c) = uint16_t(w->width), *reinterpret_cast<uint16_t*>(b + 0x1e) = uint16_t(w->height);
                raw[0x34 / 4] = U(text);
                static std::vector<uint8_t> font(0x1100);
                std::memcpy(&font[0x1c], &w->font->Spec(), 0x1020);
                raw[0x40 / 4] = U(font.data());
                originals = 0;
                g_system.clear();
                host.opened.clear();
                RawMessage m(msg);
                handler(&hook, raw.data(), m.v);
                w->Main(msg);
                std::vector<std::string> want;
                if (!host.opened.empty()) want = {"show 11", "key 91 0", "key 77 0", "key 77 2", "key 91 2", "open " + host.opened[0]};
                opened += !host.opened.empty();
                if (g_system != want || originals != int(want.empty()))
                    ++bad, test::Fail(__FILE__, __LINE__, std::string(text) + " at " + std::to_string(msg.mouseX - window.x - w->x) + ": ours " +
                                                              (want.empty() ? "nothing" : want.back()) + ", HD " +
                                                              (g_system.empty() ? "nothing" : g_system.back()));
                if (want.empty() || c % 8 != 0) continue;
                g_system.clear();  // the same press through the game's function, with HD's hook on it
                RawMessage again(msg);
                again.v[0] = 8;
                ref::CallThis<int32_t>(ref::Addr{kTextWidgetMain, 0}, static_cast<void*>(raw.data()), static_cast<void*>(again.v));
                if (g_system != want) ++bad, test::Fail(__FILE__, __LINE__, std::string(text) + ": the game's function opens nothing");
            }
    At<uint32_t>(kClickSample) = savedSample;
    o.st.ui.host = savedHost;
    std::printf("HdPlus_WebAddress: %d cases, %d opened\n", cases, opened);
    CHECK_EQ(bad, 0);
    CHECK(opened > 200);
}

namespace {
uint32_t g_watchStack = 0, g_watchSite = 0;
// Into the game's code at a hook's place and out again behind the bytes it covers (the registers are the caller's).
__declspec(naked) void WatchLanding() {
    __asm {
        mov esp, g_watchStack
        popad
        ret
    }
}
uint32_t g_record = 0;
__declspec(naked) void RecordLanding() {
    __asm {
        mov g_record, ecx
        mov esp, g_watchStack
        popad
        ret
    }
}
__declspec(naked) void EnterWatchSite() {
    __asm {
        pushad
        mov g_watchStack, esp
        sub esp, 64
        jmp g_watchSite
    }
}
}  // namespace

// The four places a single-player game changes g_curWatchPlayer at (a save's load, the first player, the next player, the
// lobby's places): the record HD+'s patches read follows it.
TEST(HdPlus_WatchedPlayer) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!Ours()) SKIP("no game data");
    hd::OriginalWith original(Kept({0x4bd8c4, 0x4c0393, 0x4c73f5, 0x588a3b}));
    constexpr uint32_t kGame = 0x699538, kWatch = 0x6977dc, kPlayers = 0x20ad0, kPlayerSize = 0x168;
    struct Site {
        uint32_t at, behind;  // the hook, the first instruction it leaves alone
    };
    static const Site kSites[] = {{0x4bd8c4, 0x4bd8ca}, {0x4c0393, 0x4c0399}, {0x4c73f5, 0x4c73fa}, {0x588a3b, 0x588a43}};
    uint32_t& pointer = *reinterpret_cast<uint32_t*>(HdSod() + kWatchedRva);
    const uint32_t savedPointer = pointer, savedGame = At<uint32_t>(kGame), savedWatch = At<uint32_t>(kWatch);
    const uint32_t savedPlayer = At<uint32_t>(0x69d860);
    static std::vector<uint8_t> game(0x30000);
    At<uint32_t>(kGame) = U(game.data());
    for (const Site& s : kSites) {
        uint8_t* at = reinterpret_cast<uint8_t*>(uintptr_t(s.behind));
        uint8_t saved[5];
        std::memcpy(saved, at, 5);
        DWORD old = 0;
        VirtualProtect(at, 5, PAGE_EXECUTE_READWRITE, &old);
        at[0] = 0xe9;
        const uint32_t distance = U(&WatchLanding) - s.behind - 5;
        std::memcpy(at + 1, &distance, 4);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
        for (uint32_t player = 0; player < 8; ++player) {
            At<uint32_t>(kWatch) = player;
            pointer = 0;
            g_watchSite = s.at;
            EnterWatchSite();
            CHECK_EQ(pointer, U(game.data()) + kPlayers + player * kPlayerSize);
        }
        std::memcpy(at, saved, 5);
        VirtualProtect(at, 5, old, &old);
        FlushInstructionCache(GetCurrentProcess(), at, 5);
    }
    pointer = savedPointer, At<uint32_t>(kGame) = savedGame, At<uint32_t>(kWatch) = savedWatch;
    At<uint32_t>(0x69d860) = savedPlayer;
}

// The same for the two patches of the adventure map's buttons: the record the end-turn button asks for its mobile heroes
// (0x409c84) and the next-hero button for the next one (0x409d68). Ours: HdPlus_AdvButtonsOurs.
TEST(HdPlus_AdvButtons) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (!Ours()) SKIP("no game data");
    hd::OriginalWith original(Kept({0x409c84, 0x409d68}));
    constexpr uint32_t kCurrentRecord = 0x69ccfc;
    struct Site {
        uint32_t from, function;  // the read of the player's record, the function called with it
    };
    static const Site kSites[] = {{0x409c82, 0x4ba850}, {0x409d66, 0x4ba700}};
    uint32_t& pointer = *reinterpret_cast<uint32_t*>(HdSod() + kWatchedRva);
    const uint32_t savedPointer = pointer, savedCurrent = At<uint32_t>(kCurrentRecord);
    static uint8_t inTurn[0x168], watched[0x168];
    pointer = U(watched), At<uint32_t>(kCurrentRecord) = U(inTurn);
    for (const Site& s : kSites) {
        uistand::BytePatch out(s.function, uistand::Jump(s.function, reinterpret_cast<const void*>(&RecordLanding)));
        g_watchSite = s.from;
        g_record = 0;
        EnterWatchSite();
        CHECK_EQ(g_record, U(watched));
    }
    pointer = savedPointer, At<uint32_t>(kCurrentRecord) = savedCurrent;
}

// wzx_HW's part on a text field's keys (HW_SOD 0x10020420, called first by its HiHook on textEntryWidget::main): every
// message id and key with every digit key of the numeric pad held and with none.
namespace {
int g_heldPadKey = 0;
SHORT WINAPI PadKeyState(int key) { return key == g_heldPadKey ? SHORT(0xff80) : 0; }  // (as Windows answers: the module tests the bit 0x80)
struct PadHost : uistand::UiStandHost {
    bool VirtualKeyHeld(int key) override { return key == g_heldPadKey; }
};
}  // namespace

TEST(HdPlus_NumpadDigits) {
    uint8_t* module = reinterpret_cast<uint8_t*>(GetModuleHandleA("HW_SOD.dll"));
    if (!module) SKIP("HW_SOD.dll not loaded");
    if (!Ours()) SKIP("no game data");
    constexpr uint32_t kPadRva = 0x20420;
    Import keyState(module, "GetKeyState", reinterpret_cast<void*>(&PadKeyState));
    CHECK(bool(keyState));
    const auto handler = reinterpret_cast<void(__fastcall*)(int32_t*)>(module + kPadRva);
    PadHost host;
    int cases = 0, changed = 0, bad = 0;
    for (int held = 0x5f; held <= 0x70; ++held)
        for (int id : {0x1, 0x2, 0x4, 0x8, 0x200})
            for (int key = 0; key < 0x80; ++key) {
                g_heldPadKey = held;
                int32_t theirs[8] = {id, key, 1, 2, 3, 4, 5, 6};
                handler(theirs);
                h3::ui::Message m;
                m.id = id, m.codeX = key, m.codeY = 1, m.qualifier = 2;
                h3::ui::HdNumpadDigit(m, host);
                ++cases;
                changed += theirs[1] != key;
                const int32_t others[6] = {theirs[2], theirs[3], theirs[4], theirs[5], theirs[6], theirs[7]};
                static const int32_t kUntouched[6] = {1, 2, 3, 4, 5, 6};
                const bool same = theirs[0] == m.id && theirs[1] == m.codeX && std::memcmp(others, kUntouched, sizeof others) == 0;
                if (!same && bad++ < 30) std::printf("  held %x, message %x key %x: HD's %x, ours %x\n", held, id, key, theirs[1], m.codeX);
            }
    std::printf("HdPlus_NumpadDigits: %d keys, %d changed\n", cases, changed);
    CHECK_EQ(bad, 0);
    CHECK(changed > 100);
}

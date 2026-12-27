// HD+'s and wzx_HW's rules on the adventure map (Options::Hd::mapRules; re/notes/hd_mod.md "The map rules of HD+ and
// wzx_HW"): the handlers no whole diff test reaches, called alone against ours. The rest runs in whole diff tests with
// H3_HD_OPTIONS=HD+.MapRules=0|1 and HD+.AiRules=0|1.
#include <algorithm>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_marks.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "h3/adv/adv_cheat.h"
#include "h3/adv/adv_ids.h"
#include "h3/map/newmap.h"
#include "h3/play/human_turn.h"
#include "h3/rmg/generator.h"
#include "h3/save/hd_tail.h"
#include "test.h"

namespace {
using calltrap::Call;
using calltrap::Conv;

template <class T>
T& Mem(uint32_t at) { return *reinterpret_cast<T*>(uintptr_t(at)); }
uint32_t Addr(const void* p) { return uint32_t(uintptr_t(p)); }
template <class F>
F HdAt(uint32_t rva) { return reinterpret_cast<F>(hdmarks::Hd() + rva); }

struct Hook {  // a HiHook stand-in: the default function its handler asks for
    void** vtable = nullptr;
    void* slots[16] = {};
    Hook(calltrap::Traps& traps, void* original) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return Addr(original); });
        vtable = slots;
    }
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;
};

struct Rules {  // our options for the test, put back at the end
    h3::mod::Options was = h3::mod::Current();
    explicit Rules(bool on) {
        h3::mod::Current() = {};
        h3::mod::Current().hd.mapRules = on;
    }
    ~Rules() { h3::mod::Current() = was; }
    Rules(const Rules&) = delete;
    Rules& operator=(const Rules&) = delete;
};

// Whether the image goes to this handler of HD_SOD.dll from the site: the site's jump to patcher_x86's bridge, and the
// bridge's push, call or jump of the handler.
bool HandlerAt(uint32_t site, uint32_t rva) {
    const uint8_t* at = &Mem<uint8_t>(site);
    if (*at != 0xe9) return false;
    const uint8_t* bridge = at + 5 + *reinterpret_cast<const int32_t*>(at + 1);
    const uint32_t handler = Addr(hdmarks::Hd() + rva);
    constexpr int kBridgeSize = 0x100;
    for (int i = 0; i < kBridgeSize; ++i) {
        const uint32_t word = *reinterpret_cast<const uint32_t*>(bridge + i + 1);
        if (bridge[i] == 0x68 && word == handler) return true;
        if ((bridge[i] == 0xe8 || bridge[i] == 0xe9) && Addr(bridge + i + 5) + word == handler) return true;
    }
    return false;
}

constexpr uint32_t kGamePointer = 0x699538, kPlayers = 0x20ad0, kPlayerSize = 0x168, kHeroes = 0x21620, kHeroSize = 0x492;
constexpr size_t kGameSize = 0x4e7d0;

// Stretches of the image's own code, entered in the middle with the registers and the frame they expect.
uint32_t g_enter, g_esi, g_edi, g_ecx;

// The rest of advManager::dimensionDoor from g_enter to its `ret 4` (a frame of its own, the SEH link kept).
#pragma warning(push)
#pragma warning(disable : 4740)
__declspec(naked) void __cdecl RunDoor(int /*level*/) {
    __asm {
        push dword ptr [esp + 4]
        push offset back
        push ebp
        mov ebp, esp
        sub esp, 100h
        mov eax, fs:[0]
        mov [ebp - 0Ch], eax
        push ebx
        push esi
        push edi
        mov esi, g_esi
        mov edi, g_edi
        jmp dword ptr [g_enter]
    back:
        ret
    }
}
// townGate's loop over the towns from g_enter; its end jumps to GateEnd, which gives the town chosen ([ebp - 18h]).
__declspec(naked) int __cdecl RunGate(int /*the best distance*/) {
    __asm {
        push ebp
        mov ebp, esp
        sub esp, 100h
        push ebx
        push esi
        push edi
        mov esi, g_esi
        xor edi, edi
        mov ecx, g_ecx
        jmp dword ptr [g_enter]
    }
}
__declspec(naked) void GateEnd() {
    __asm {
        mov eax, [ebp - 18h]
        pop edi
        pop esi
        pop ebx
        mov esp, ebp
        pop ebp
        ret
    }
}
#pragma warning(pop)
}  // namespace

// The cheat word (0x402450, handler 0x0109a2c0): which cheats the original is given and the hero's Fly.
TEST(HdMapRules_Cheat) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    hd::OriginalWith original({});
    calltrap::Traps traps;
    std::vector<uint8_t> game(kGameSize);
    const uint32_t gameWas = Mem<uint32_t>(kGamePointer);
    struct Line {  // the game's std::string: its characters at +4
        uint32_t alloc = 0;
        char* text = nullptr;
        uint32_t size = 0, capacity = 0;
    };
    std::vector<std::string> asked;
    Line line;
    Hook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call& c) {
        asked.push_back(reinterpret_cast<const Line*>(uintptr_t(c.ecx))->text);
        return 0u;
    }));
    // std::string::assign(text, size): the words HD puts into the line.
    std::vector<char> buffer(64);
    traps.Add(0x404180, 2, Conv::Callee, [&](const Call& c) {
        const char* from = reinterpret_cast<const char*>(uintptr_t(c.A(0)));
        std::copy(from, from + c.A(1), buffer.begin());
        buffer[c.A(1)] = 0;
        return c.ecx;
    });
    int current = 0;
    traps.Add(0x4ce670, 0, Conv::Callee, [&](const Call&) { return Addr(game.data()) + kPlayers + uint32_t(current) * kPlayerSize; });
    int flown = 0;
    for (const char* word : {"nwctheone", "NWCTheOne", "nwctheone ", "nwcneo", "", "x"})
        for (const int hero : {-1, 0, 77, 155})
            for (const bool boat : {false, true}) {
                current = (hero + 1) % 8;
                std::fill(game.begin(), game.end(), uint8_t(0));
                std::memcpy(game.data() + kPlayers + size_t(current) * kPlayerSize + 4, &hero, 4);
                constexpr int32_t kNoFly = -1;
                const uint32_t flags = boat ? 0x40000u : 0u;
                if (hero >= 0) {
                    uint8_t* h = game.data() + kHeroes + size_t(hero) * kHeroSize;
                    std::memcpy(h + 0x105, &flags, 4);
                    std::memcpy(h + 0x112, &kNoFly, 4);
                }
                asked.clear();
                std::strcpy(buffer.data(), word);
                line.text = buffer.data();
                line.size = uint32_t(std::strlen(word));
                Mem<uint32_t>(kGamePointer) = Addr(game.data());
                HdAt<void(__stdcall*)(void*, void*)>(0x9a2c0)(&hook, &line);
                Mem<uint32_t>(kGamePointer) = gameWas;
                int32_t theirs = kNoFly;
                if (hero >= 0) std::memcpy(&theirs, game.data() + kHeroes + size_t(hero) * kHeroSize + 0x112, 4);

                // Ours: the same words one after another through the original must leave the same game as the one word.
                Rules on(true);
                const auto run = [&](const std::vector<std::string>& words, h3::map::NewMapGame& g, uint8_t& cheater) {
                    g.heroes.resize(h3::game::kHeroCount);
                    g.players[size_t(current)].currentHero = hero;
                    if (hero >= 0) {
                        g.heroes[size_t(hero)].flags = flags;
                        g.heroes[size_t(hero)].flyPower = kNoFly;
                    }
                    h3::adv::AdvCheatWorld w;
                    w.game = &g;
                    w.currentPlayer = current;
                    w.cheater = &cheater;
                    std::string why;
                    for (std::string s : words) {
                        const char* refused = nullptr;
                        if (h3::adv::CheckAdvCheatCode(s, w, &refused) != 0) why += refused ? refused : "refused";
                    }
                    return why;
                };
                h3::map::NewMapGame a, b;
                uint8_t cheatA = 0, cheatB = 0;
                const std::string whyA = run({word}, a, cheatA);
                run(asked, b, cheatB);
                const bool all = _stricmp(word, "nwctheone") == 0;
                CHECK_EQ(asked.size(), all ? size_t(3) : size_t(1));
                CHECK_EQ(cheatA, cheatB);
                // (ours stops at the first cheat that needs a world this test has not; the words are compared below)
                if (hero >= 0) {
                    CHECK(std::memcmp(a.heroes[size_t(hero)].armyTypes, b.heroes[size_t(hero)].armyTypes, 28) == 0);
                    if (whyA.empty()) {
                        CHECK_EQ(a.heroes[size_t(hero)].flyPower, theirs);
                    }
                    if (!boat && all) {
                        CHECK_EQ(theirs, 3);
                        ++flown;
                    }
                }
                if (all) {
                    CHECK(asked[0] == "nwctrinity" && asked[1] == "nwcnebuchadnezzar" && asked[2] == "nwcwhatisthematrix");
                }
            }
    CHECK_EQ(flown, 6);
}

// What the last game leaves in a new one (0x4bee60, handler 0x01098600).
TEST(HdMapRules_NewGameReset) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int asked = 0;
    Hook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return uint32_t(++asked); }));
    std::mt19937 r(0x4bee60);
    for (int c = 0; c < 40; ++c) {
        std::vector<uint8_t> game(kGameSize);
        for (uint8_t& b : game) b = uint8_t(1 + r() % 255);
        constexpr uint32_t kInfoFlags = 0x4e344, kKeymasters = 0x4e364;
        for (const bool on : {false, true}) {
            Rules rules(on);
            h3::map::NewMapGame g;
            auto& kinds = g.visits.infoFlags;
            auto& keys = g.visits.keymasters;
            std::memcpy(kinds.data(), game.data() + kInfoFlags, kinds.size());
            std::memcpy(keys.data(), game.data() + kKeymasters, keys.size());
            std::vector<uint8_t> theirs = game;
            if (on) HdAt<void(__stdcall*)(void*, void*)>(0x98600)(&hook, theirs.data());
            h3::map::ApplyOrigData(h3::map::OrigData{}, g);
            CHECK(std::memcmp(kinds.data(), theirs.data() + kInfoFlags, kinds.size()) == 0);
            CHECK(std::memcmp(keys.data(), theirs.data() + kKeymasters, keys.size()) == 0);
        }
    }
    CHECK_EQ(asked, 40);
}

// HD+'s part of a saved game: its writer against our reader, our writer against its reader, tails cut and of other kinds.
TEST(HdMapRules_SaveTail) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    std::mt19937 r(0x4be0b0);
    int read = 0, refused = 0;
    const std::vector<uint8_t> noChunk(4, 0);  // wzx_HW's chunk without blocks, which its own loader takes first
    const auto joined = [&](const std::vector<uint8_t>& tail) {
        std::vector<uint8_t> all = noChunk;
        all.insert(all.end(), tail.begin(), tail.end());
        return all;
    };
    for (int c = 0; c < 200; ++c) {
        std::vector<uint8_t> marks(c % 7 == 0 ? 0 : r() % 40);
        for (uint8_t& b : marks) b = uint8_t(r());
        // Ours to theirs: a new tail and one changed in place.
        const std::vector<uint8_t> made = h3::save::WriteHdMarks({}, marks, uint8_t(c % 8));
        CHECK(std::equal(noChunk.begin(), noChunk.end(), made.begin()));
        const std::vector<uint8_t> tail(made.begin() + 4, made.end());
        hdmarks::Set({9, 9, 9});
        CHECK_EQ(hdmarks::Load(tail), tail.size());
        std::vector<uint8_t> theirs = hdmarks::Marks();
        theirs.resize(std::max(theirs.size(), marks.size()));
        std::vector<uint8_t> mine = marks;
        mine.resize(theirs.size());  // (HD's array may keep zeros behind the marks)
        CHECK(theirs == mine);
        // Theirs to ours.
        const std::vector<uint8_t> saved = hdmarks::Save();
        CHECK(h3::save::ReadHdMarks(joined(saved)) == hdmarks::Marks());
        CHECK(h3::save::ReadHdMarks(saved) == hdmarks::Marks());
        const std::vector<uint8_t> back = h3::save::WriteHdMarks(joined(saved), hdmarks::Marks(), saved[saved.size() - 5 - hdmarks::Marks().size()]);
        CHECK(back == joined(saved));
        // A tail with a timer, another version, another magic, cut anywhere: read or not as HD does.
        std::vector<uint8_t> odd = {'H', 'D', '3', 0};
        const uint32_t versions[] = {0x33931f, 0x339320, 0x3d09db, 0x3d09dc, 5600000, 0};
        const uint32_t version = versions[r() % 6];
        const auto put = [&odd](const void* p, size_t n) {
            const uint8_t* b = static_cast<const uint8_t*>(p);
            odd.insert(odd.end(), b, b + n);
        };
        put(&version, 4);
        const uint8_t timer = uint8_t(r() % 3);
        odd.push_back(timer);
        if (timer)
            for (int i = 0; i < 11 + (version >= 0x3d09dc); ++i) {
                const uint32_t v = r();
                put(&v, 4);
            }
        const uint32_t wait = r() % 2, count = uint32_t(marks.size());
        put(&wait, 4);
        odd.push_back(uint8_t(r() % 8));
        put(&count, 4);
        put(marks.data(), marks.size());
        if (r() % 6 == 0) odd[r() % 4] ^= 0x20;
        if (r() % 3 == 0) odd.resize(r() % odd.size());
        hdmarks::Set({9, 9, 9});
        hdmarks::Load(odd);
        std::vector<uint8_t> ours = h3::save::ReadHdMarks(joined(odd));
        theirs = hdmarks::Marks();
        const size_t n = std::max(ours.size(), theirs.size());
        ours.resize(n);
        theirs.resize(n);
        CHECK(ours == theirs);
        ++(std::any_of(theirs.begin(), theirs.end(), [](uint8_t b) { return b != 0; }) ? read : refused);
    }
    hdmarks::Set({});
    std::printf("  200 tails each way; of the odd ones %d read, %d not\n", read, refused);
    CHECK(read > 20 && refused > 20);
}

// advManager::open (0x4074bb, handler 0x01099ac0; 0x407550, handler 0x01099b00): the first hover waits for the view's
// place (App's OpenScreen does the same after InitialOrigin; tests/unit has no window for it, the x64 smoke has).
// Before it 0x406f60 (handler 0x0109a290): m_debugViewAll (+0x3d) cleared once the screen is open.
TEST(HdMapRules_OpenHover) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    CHECK(HandlerAt(0x406f60, 0x9a290));
    CHECK(HandlerAt(0x4074bb, 0x99ac0));
    CHECK(HandlerAt(0x407550, 0x99b00));
    hd::OriginalWith original({});
    {
        calltrap::Traps open;
        std::vector<uint8_t> manager(0x400, 5);
        const Hook hook(open, open.Thunk(1, Conv::Callee, [&manager](const Call&) {
            manager[0x3d] = 1;
            return 1u;
        }));
        CHECK_EQ(HdAt<int(__stdcall*)(const void*, void*, int)>(0x9a290)(&hook, manager.data(), 0), 1);
        CHECK_EQ(int(manager[0x3d]), 0);
        CHECK(std::count(manager.begin(), manager.end(), uint8_t(5)) == std::ptrdiff_t(manager.size() - 1));
    }
    calltrap::Traps traps;
    std::vector<uint32_t> adv(0x100, 7);
    uint32_t context[16] = {};
    context[0x0c / 4] = Addr(adv.data());
    CHECK_EQ(HdAt<uint32_t(__stdcall*)(void*, void*)>(0x99ac0)(nullptr, context), 0u);
    CHECK_EQ(context[0x20 / 4], 0x407510u);  // past the game's own hover
    CHECK_EQ(adv[0xe4 / 4], 0u);
    CHECK_EQ(adv[0xe8 / 4], 0u);
    for (const bool human : {false, true}) {
        int hovers = 0, screens = 0;
        uint32_t last = 0;
        traps.Add(0x4baa40, 0, Conv::Callee, [&](const Call&) { return uint32_t(human); });
        traps.Add(0x50d700, 2, Conv::Callee, [&](const Call& c) {
            Mem<int32_t>(c.A(0)) = 300;
            Mem<int32_t>(c.A(1)) = 200;
            return 0u;
        });
        traps.Add(0x40e2c0, 2, Conv::Callee, [&](const Call& c) {
            hovers += c.I(0) == 300 && c.I(1) == 200;
            last = adv[0xec / 4];
            return 0u;
        });
        traps.Add(0x4ca270, 0, Conv::Callee, [&](const Call&) { return uint32_t(++screens); });
        HdAt<uint32_t(__stdcall*)(void*, void*)>(0x99b00)(nullptr, context);
        CHECK_EQ(hovers, int(human));
        CHECK_EQ(screens, int(!human));
        if (human) CHECK_EQ(last, 0xffffffffu);
    }
}

// A random map's witch hut (type_witch_hut::write 0x5345a0): the skills it may teach, HD+'s and the original's (the
// whole generator is compared on the GOG exe only).
TEST(HdMapRules_RandomMapWitchHut) {
    constexpr uint32_t kWrite = 0x5345a0, kSite = 0x534624;
    calltrap::Traps traps;
    for (const bool on : {true, false}) {
        hd::OriginalWith original(on ? std::vector<uint32_t>{kSite} : std::vector<uint32_t>{});
        const Rules rules(on);
        std::vector<uint8_t> written;
        void* fileVtable[8] = {};
        fileVtable[2] = traps.Thunk(2, Conv::Callee, [&written](const Call& c) {
            const uint8_t* b = reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0)));
            written.insert(written.end(), b, b + c.A(1));
            return c.A(1);
        });
        void* file = fileVtable;
        uint32_t properties[4] = {}, hut[8] = {0, Addr(properties), 3, 4, 1};
        for (const int version : {0, 1, 2}) {
            written.clear();
            reinterpret_cast<void(__thiscall*)(void*, void*, int)>(uintptr_t(kWrite))(hut, &file, version);
            CHECK_EQ(written.size(), size_t(version >= 1 ? 16 : 12));
            uint32_t skills = 0;
            if (version >= 1) std::memcpy(&skills, written.data() + 12, 4);
            if (version >= 1) CHECK_EQ(skills, h3::rmg::WitchHutSkills());
        }
    }
}

// Dimension Door onto a cell it refuses costs nothing, and the next cast costs as ever: wzx_HW's hook 0x41d3a4 puts a
// jump over the cost (0x41d40d), 0x41d4c3 takes it away again (missing, every later cast would be free).
TEST(HdMapRules_DimensionDoorCost) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kRefused = 0x41d3a4, kCost = 0x41d40d, kLeave = 0x41d4c3;
    uint8_t costWas[8];
    std::memcpy(costWas, &Mem<uint8_t>(kCost), sizeof costWas);
    for (const bool on : {false, true}) {
        hd::OriginalWith original(on ? std::vector<uint32_t>{kRefused, kLeave} : std::vector<uint32_t>{});
        calltrap::Traps traps;
        int paid = 0;
        traps.Add(0x4ce630, 1, Conv::Callee, [](const Call&) { return 0u; });  // isLocalHuman: no message
        traps.Add(0x4136f0, 5, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x4e5210, 0, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x4e54b0, 3, Conv::Callee, [](const Call&) { return 25u; });  // the spell's cost
        traps.Add(0x4d9540, 1, Conv::Callee, [&paid](const Call& c) { paid += c.I(0); return 0u; });
        traps.Add(0x403560, 3, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x40ebe0, 2, Conv::Callee, [](const Call&) { return 0u; });
        std::vector<uint8_t> hero(kHeroSize), adv(0x400);
        g_esi = Addr(hero.data());
        g_edi = Addr(adv.data());
        constexpr int32_t kMovement = 1500, kExpertCost = 200;
        std::memcpy(hero.data() + 0x4d, &kMovement, 4);
        const auto left = [&hero] {
            int32_t m;
            std::memcpy(&m, hero.data() + 0x4d, 4);
            return m;
        };
        int32_t movement = kMovement;
        int casts = 0;
        for (const uint32_t from : {kRefused, kCost, kRefused, kRefused, kCost, kCost}) {
            g_enter = from;
            RunDoor(3);
            if (from == kCost || !on) {
                movement -= kExpertCost;
                ++casts;
            }
            CHECK_EQ(left(), movement);
            CHECK_EQ(int(hero[0x10d]), casts);
            CHECK_EQ(paid, 25 * casts);
        }
        DWORD old;
        VirtualProtect(&Mem<uint8_t>(kCost), sizeof costWas, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(&Mem<uint8_t>(kCost), costWas, sizeof costWas);
        FlushInstructionCache(GetCurrentProcess(), &Mem<uint8_t>(kCost), sizeof costWas);
    }
}

// Town Portal below the advanced level takes the nearest town; wzx_HW's hooks (0x41d8eb: the distance compared,
// 0x41d901: the one kept) add 3 for the other level. The image's own loop over random towns against ours.
TEST(HdMapRules_TownGateNearest) {
    if (!hdmarks::Hd()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kLoop = 0x41d7a6, kEnd = 0x41d915, kCompared = 0x41d8eb, kKept = 0x41d901;
    constexpr uint32_t kTowns = 0x21614, kTeams = 0x1f879;
    constexpr size_t kTownSize = 0x168;
    std::vector<uint8_t> game(kGameSize);
    const uint32_t gameWas = Mem<uint32_t>(kGamePointer);
    int otherLevel = 0;
    for (const bool on : {false, true}) {
        hd::OriginalWith original(on ? std::vector<uint32_t>{kCompared, kKept} : std::vector<uint32_t>{});
        const Rules rules(on);
        uistand::BytePatch end(kEnd, uistand::Jump(kEnd, reinterpret_cast<void*>(&GateEnd)));
        std::mt19937 r(0x41d8eb);
        for (int c = 0; c < 4000; ++c) {
            h3::game::HeroState h;
            h.owner = int8_t(r() % 8);
            // (close together, so that the 3 decides often)
            h.x = int16_t(20 + r() % 5), h.y = int16_t(20 + r() % 5), h.z = int16_t(r() % 2);
            std::vector<uint8_t> hero(kHeroSize), towns(kTownSize * (1 + r() % 6));
            std::memcpy(hero.data(), &h.x, 2), std::memcpy(hero.data() + 2, &h.y, 2), std::memcpy(hero.data() + 4, &h.z, 2);
            hero[0x22] = uint8_t(h.owner);
            for (int p = 0; p < 8; ++p) game[kTeams + size_t(p)] = uint8_t(r() % 3);
            int ours = -1, nearest = INT32_MAX;
            for (size_t i = 0; i * kTownSize < towns.size(); ++i) {
                h3::game::TownState t;
                t.owner = int8_t(int(r() % 9) - 1);
                t.x = uint8_t(20 + r() % 5), t.y = uint8_t(20 + r() % 5), t.z = uint8_t(r() % 2);
                uint8_t* b = towns.data() + i * kTownSize;
                b[1] = uint8_t(t.owner), b[5] = uint8_t(t.x), b[6] = uint8_t(t.y), b[7] = uint8_t(t.z);
                if (t.owner < 0 || game[kTeams + size_t(t.owner)] != game[kTeams + size_t(h.owner)]) continue;
                const int d = h3::play::TownGateDistance(h, t);
                if (d < nearest) nearest = d, ours = int(i), otherLevel += on && t.z != h.z;
            }
            const uint32_t range[2] = {Addr(towns.data()), Addr(towns.data() + towns.size())};
            std::memcpy(game.data() + kTowns, range, sizeof range);
            g_enter = kLoop;
            g_esi = Addr(hero.data());
            g_ecx = Addr(game.data());
            Mem<uint32_t>(kGamePointer) = g_ecx;
            const int theirs = RunGate(0);
            Mem<uint32_t>(kGamePointer) = gameWas;
            CHECK_EQ(theirs, ours);
        }
    }
    CHECK(otherLevel > 500);
}

// HD+'s handlers behind SoD_SP's options and HD.TE's invited hero, called alone against ours (h3/mod/hdplus.h,
// h3/mod/hd_invite.h; re/notes/hd_mod.md "HD+ behind SoD_SP's options"). The rest runs in whole diff tests with
// H3_HD_OPTIONS=HdPlus=1,<option>=0|1 and HD.UI.Tavern.InviteHero=1.
#include <csetjmp>
#include <cstring>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/ai_turn_stand.h"
#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "h3/combat/cast_spell.h"
#include "h3/core/random.h"
#include "h3/mod/hd_invite.h"
#include "h3/mod/hdplus.h"
#include "test.h"

namespace {
using calltrap::Call;
using calltrap::Conv;

constexpr uint32_t kGamePointer = 0x699538, kMapSize = 0x6783c8, kRemoteOn = 0x69959c, kProtocol = 0x698a40;
constexpr uint32_t kSeedRandom = 0x50c7b0, kRandom = 0x50c7c0, kRand = 0x61842c, kLocalPlayer = 0x4ce6e0;
constexpr uint32_t kMapNameAt = 0x1fb40;  // game::mapHeader's name: a std::string's pointer

template <class T>
T& Mem(uint32_t at) { return *reinterpret_cast<T*>(uintptr_t(at)); }
uint32_t Addr(const void* p) { return uint32_t(uintptr_t(p)); }
uint8_t* Module(const char* name) { return reinterpret_cast<uint8_t*>(GetModuleHandleA(name)); }
uint8_t* Hd() { return Module("HD_SOD.dll"); }
uint8_t* SodSp() { return Module("SoD_SP.dll"); }
template <class F>
F HdAt(uint32_t rva) { return reinterpret_cast<F>(Hd() + rva); }
template <class F>
F SodSpAt(uint32_t rva) { return reinterpret_cast<F>(SodSp() + rva); }

// A HiHook stand-in: the default function and the return address its handler asks for.
struct Hook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    uint32_t returnAddress = 0;
    Hook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return Addr(original); });
        slots[0x34 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call&) { return returnAddress; });
        vtable = slots.data();
    }
    Hook(const Hook&) = delete;
    Hook& operator=(const Hook&) = delete;
};

// The options, the game's mode and the bytes the handlers read; all put back at the end.
class State {
public:
    State() : options_(h3::mod::Current()), stream_(h3::mod::HdPlusStream()), invite_(h3::mod::HdInvite()) {
        std::memcpy(bytes_, hdopt::SodSpOption(0), sizeof bytes_);
        for (size_t i = 0; i < std::size(kWords); ++i) words_[i] = Mem<uint32_t>(kWords[i]);
        probe_ = h3::mod::MultiplayerProbe();
        h3::mod::MultiplayerProbe() = &hdopt::ImageIsMultiplayer;
        h3::mod::Current() = {};
        h3::mod::Current().sodsp.loaded = h3::mod::Current().sodsp.hdPlus = true;
    }
    ~State() {
        std::memcpy(hdopt::SodSpOption(0), bytes_, sizeof bytes_);
        for (size_t i = 0; i < std::size(kWords); ++i) Mem<uint32_t>(kWords[i]) = words_[i];
        h3::mod::MultiplayerProbe() = probe_;
        h3::mod::Current() = options_;
        h3::mod::HdPlusStream() = stream_;
        h3::mod::HdInvite() = invite_;
    }
    State(const State&) = delete;
    State& operator=(const State&) = delete;
    // 0 single player, 1 a remote game, 2 the hot seat.
    static void Mode(int mode) {
        Mem<uint32_t>(kRemoteOn) = mode == 1;
        Mem<uint32_t>(kProtocol) = mode == 2 ? 3 : 0;
    }
    // HD Mod without SoD_SP: HD+ is on by itself, and the options' last values must not matter.
    static void SodSpLoaded(bool on) {
        h3::mod::Current().sodsp.loaded = h3::mod::Current().sodsp.hdPlus = on;
        h3::mod::Current().hd.plus = true;
    }
    // HD Mod without SoD_SP: no gate stands before HD+'s handlers.
    static void HdModAlone() {
        h3::mod::Current().sodsp = {};
        h3::mod::Current().hd.loaded = h3::mod::Current().hd.plus = true;
    }
    static void Option(int index, bool h3::mod::Options::SodSp::*field, bool on) {
        *hdopt::SodSpOption(index) = on;
        h3::mod::Current().sodsp.*field = on;
    }

private:
    static constexpr uint32_t kWords[] = {kGamePointer, kMapSize, kRemoteOn, kProtocol, 0x6987cc};
    h3::mod::Options options_;
    h3::Random stream_;
    h3::mod::HdInviteState invite_;
    uint8_t bytes_[hdopt::kSodSpOptionCount];
    uint32_t words_[std::size(kWords)];
    std::remove_reference_t<decltype(h3::mod::MultiplayerProbe())> probe_{};
};

// The image's calls of `target` in the game's code: the original's bytes in force.
std::vector<uint32_t> CallsOf(uint32_t target) {
    constexpr uint32_t kCode = 0x401000, kCodeEnd = 0x639000;
    std::vector<uint32_t> out;
    for (uint32_t at = kCode; at + 5 <= kCodeEnd; ++at)
        if (Mem<uint8_t>(at) == 0xe8 && at + 5 + Mem<uint32_t>(at + 1) == target) out.push_back(at);
    return out;
}
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}
bool Ready() { return Hd() && SodSp() && hdopt::HdPlusRandState(); }

// HD+'s sites of random (ShownStream) - the list in h3/mod/hdplus.h, and combatManager::open's first sound 0x4626cf,
// where SoD_SP's own hook makes the call.
const std::set<uint32_t>& ShownSites() {
    static const std::set<uint32_t> sites = {0x4626cf, 0x462c3a, 0x4798ac, 0x47847d, 0x4789db, 0x478b4f,
                                             0x478c59, 0x478d2b, 0x4794a6, 0x4eb256, 0x4eb3cc, 0x5998f8,
                                             0x5a570c, 0x5a5788, 0x5a61f2, 0x5a6262, 0x5a6283, 0x5a62aa};
    return sites;
}

jmp_buf g_out;
}  // namespace

// Which calls of random and rand HD+ answers from its own generator: every call in the game's code tried; and the
// numbers themselves (its Range 0x010cae00 over its own rand).
TEST(HdPlus_RandomSites) {
    if (!Ready()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    State state;
    hd::OriginalWith original({});
    calltrap::Traps traps;
    int asked = 0;
    Hook hook(traps, traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++asked, 7u; }));
    uint32_t& theirs = *hdopt::HdPlusRandState();
    const uint32_t saved = theirs;
    std::mt19937 r(0x50c7);
    std::set<uint32_t> own;
    int calls = 0, bad = 0;
    h3::Random mine;
    for (uint32_t site : CallsOf(kRandom)) {
        ++calls;
        hook.returnAddress = site + 5;
        bool diverted = false;
        for (int k = 0; k < 40; ++k) {
            const int lo = int(r() % 50) - 10, hi = lo + int(r() % 60) - (r() % 8 == 0 ? 20 : 0);
            const uint32_t seed = r();
            asked = 0, theirs = seed;
            mine.Seed(seed);
            const int got = HdAt<int(__stdcall*)(void*, int, int)>(0x988f0)(&hook, lo, hi);
            if (asked) {
                CHECK_EQ(got, 7);
                CHECK_EQ(theirs, seed);
                continue;
            }
            diverted = true;
            const int want = mine.Range(lo, hi);
            if ((got != want || theirs != mine.State()) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, Hex(site) + " Range(" + std::to_string(lo) + ", " + std::to_string(hi) + "): " +
                                                   std::to_string(got) + " vs " + std::to_string(want));
        }
        if (diverted) own.insert(site);
        if (site == 0x4626cf) {  // the opening sound: HD+'s site when SoD_SP's hook does not make the call
            h3::Random game;
            State::SodSpLoaded(false);
            CHECK_EQ(&h3::mod::OpeningSoundStream(game) == &h3::mod::HdPlusStream(), diverted);
            State::SodSpLoaded(true);
            CHECK(&h3::mod::OpeningSoundStream(game) == &game);
        }
    }
    std::set<uint32_t> seeded;
    for (uint32_t site : CallsOf(kRand)) {
        hook.returnAddress = site + 5;
        asked = 0;
        const uint32_t seed = theirs = r();
        mine.Seed(seed);
        const int got = HdAt<int(__cdecl*)(void*)>(0x98870)(&hook);
        if (asked) continue;
        seeded.insert(site);
        CHECK_EQ(got, mine.Next());
        CHECK_EQ(theirs, mine.State());
    }
    theirs = saved;
    std::printf("  %d calls of random, %d from HD+'s generator; of rand %d\n", calls, int(own.size()), int(seeded.size()));
    CHECK(own == ShownSites());
    CHECK(seeded == std::set<uint32_t>{0x50b3df});
}

// SoD_SP's gates over them (LoHooks 0x1000a1d0 and 0x1000a5c0): CombatObstacles for random, OriginalRNG for rand.
TEST(HdPlus_Gates) {
    if (!Ready()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    State state;
    hd::OriginalWith original({kRandom, kRand});
    void* vtable[24] = {};
    void* hook[24] = {vtable};
    h3::Random game;
    using S = h3::mod::Options::SodSp;
    for (int mode = 0; mode < 3; ++mode)
        for (int bits = 0; bits < 4; ++bits) {
            State::Mode(mode);
            State::Option(hdopt::kCombatObstacles, &S::combatObstacles, bits & 1);
            State::Option(hdopt::kOriginalRng, &S::originalRng, bits & 2);
            uint32_t stack[16] = {};
            for (uint32_t handler : {0xa1d0u, 0xa5c0u}) {
                uint32_t context[10] = {};
                context[4] = Addr(stack);
                const bool goesOn = SodSpAt<int(__stdcall*)(void*, uint32_t*)>(handler)(hook, context) != 0;
                const h3::Random& ours = handler == 0xa1d0u ? h3::mod::ShownStream(game) : h3::mod::SafeStream(game);
                CHECK_EQ(&ours == &h3::mod::HdPlusStream(), goesOn);
            }
            // Without SoD_SP there is no gate: HD+'s handlers are reached in every mode.
            State::SodSpLoaded(false);
            CHECK(&h3::mod::ShownStream(game) == &h3::mod::HdPlusStream());
            CHECK(&h3::mod::SafeStream(game) == &h3::mod::HdPlusStream());
            CHECK(h3::mod::HdPlusInPlaceOf(&S::berserkAi) && h3::mod::HdPlusInPlaceOf(&S::cloneBug));
            State::SodSpLoaded(true);
        }
    // Without SoD_SP HD+'s handlers have no gate: every game draws from its stream.
    State::HdModAlone();
    for (int mode = 0; mode < 3; ++mode) {
        State::Mode(mode);
        CHECK(&h3::mod::ShownStream(game) == &h3::mod::HdPlusStream());
        CHECK(&h3::mod::SafeStream(game) == &h3::mod::HdPlusStream());
        CHECK(h3::mod::HdPlusInPlaceOf(&S::berserkAi) && h3::mod::HdPlusInPlaceOf(&S::cloneBug));
    }
}

// The seeds of the map's battles through SoD_SP's gate and HD+'s handler: a creature bank's (0x4abba9), a wandering
// monster's (0x4ac2d6) and doCombat's own (0x4ad160, up to HD+'s srand, where the call ends).
// `alone`: HD Mod without SoD_SP, HD+'s handlers called straight.
static void Seeds(bool alone) {
    if (!Ready()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    State state;
    if (alone) State::HdModAlone();
    hd::OriginalWith original({});
    std::vector<uint8_t> game(kMapNameAt + 0x100, 0);
    Mem<uint32_t>(kGamePointer) = Addr(game.data());
    using S = h3::mod::Options::SodSp;
    constexpr uint32_t kBank = 0x4abba9, kMonster = 0x4ac2d6, kHdSrand = 0xda44d;
    calltrap::Traps traps;
    std::vector<uint32_t> gameSeeds;
    traps.Add(kSeedRandom, 0, Conv::Callee, [&](const Call& c) { return gameSeeds.push_back(c.ecx), 0u; });
    Hook inner(traps, reinterpret_cast<void*>(uintptr_t(kSeedRandom)));
    Hook outer(traps, traps.Thunk(0, Conv::Callee, [&](const Call& c) {
        HdAt<void(__stdcall*)(void*, uint32_t)>(0x89c20)(&inner, c.ecx);
        return 0u;
    }));
    // doCombat: HD+'s handler takes the hook, the manager and ten arguments.
    constexpr int kArguments = 10, kPoint = 0, kDefender = 3, kTown = 4, kDefendingHero = 5, kSeed = 7;
    // At its srand the handler's own arguments lie this many words above the call's: it has put the defender's there.
    constexpr int kHandlerArguments = 49, kOwner = 0x22;
    static uint32_t reachedPoint, reachedDefender;
    Hook innerCombat(traps, nullptr);
    Hook outerCombat(traps, traps.Thunk(kArguments, Conv::Callee, [&](const Call& c) {
        using F = int(__stdcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint32_t, uint32_t, uint32_t);
        return uint32_t(HdAt<F>(0x89da0)(&innerCombat, c.ecx, c.A(0), c.A(1), c.A(2), c.A(3), c.A(4), c.A(5), c.A(6), c.A(7),
                                         c.A(8), c.A(9)));
    }));
    uint32_t streamSeed = 0;
    DWORD protection = 0;
    VirtualProtect(Hd() + kHdSrand, 5, PAGE_EXECUTE_READWRITE, &protection);  // the DLL's code, not the image's
    traps.Add(Addr(Hd() + kHdSrand), 1, Conv::Cdecl, [&](const Call& c) -> uint32_t {
        streamSeed = c.A(0);
        reachedPoint = c.A(kHandlerArguments + kPoint), reachedDefender = c.A(kHandlerArguments + kDefender);
        longjmp(g_out, 1);
    });
    std::mt19937 r(0x4abba9);
    int changed = 0, made = 0;
    static int c;
    for (c = 0; c < test::Cases(4000); ++c) {
        static char name[64];
        const int length = int(r() % 40);
        for (int k = 0; k < length; ++k) name[k] = char(1 + r() % 255);
        name[length] = 0;
        std::memset(name + length, 0, sizeof name - size_t(length));
        const char* at = name;
        std::memcpy(&game[kMapNameAt], &at, 4);
        const int32_t size = int32_t(36 * (1 + r() % 7));
        Mem<int32_t>(kMapSize) = size;
        State::Mode(r() % 3 ? 0 : int(1 + r() % 2));
        if (!alone) {
            State::Option(hdopt::kOriginalRng, &S::originalRng, r() % 2);
            State::Option(hdopt::kCreaturesSplit, &S::creaturesSplit, r() % 2);
        }
        for (uint32_t site : {kBank, kMonster}) {
            const uint32_t seed = r();
            gameSeeds.clear();
            inner.returnAddress = site + 5;
            using F = void(__stdcall*)(void*, uint32_t);
            if (alone) HdAt<F>(0x89c20)(&inner, seed);
            else SodSpAt<F>(site == kBank ? 0xa6a0 : 0xa350)(&outer, seed);
            const uint32_t mine = h3::mod::PlaceSeed(seed, site == kBank ? &S::originalRng : &S::creaturesSplit, name, size);
            CHECK_EQ(int(gameSeeds.size()), 1);
            if (gameSeeds.size() != 1) return;
            CHECK_EQ(gameSeeds[0], mine);
            changed += mine != seed;
        }
        const int32_t x = int32_t(r() % 252), y = int32_t(r() % 252), z = int32_t(r() % 2);
        const int32_t seed = r() % 2 ? -1 : int32_t(r());
        uint32_t a[kArguments] = {};
        a[kPoint] = uint32_t(x) | uint32_t(y) << 16 | uint32_t(z) << 26;
        uint8_t leftHero[0x492] = {};
        a[1] = Addr(leftHero);
        // The defender: a monster, a town of one player with a hero of the same or another in it, a hero alone.
        uint8_t rightHero[0x492] = {};
        const int32_t townOwner = int32_t(r() % 9) - 1, heroOwner = int32_t(r() % 9) - 1;
        const bool hero = r() % 2 != 0;
        rightHero[kOwner] = uint8_t(int8_t(heroOwner));
        a[kDefender] = uint32_t(townOwner);
        a[kTown] = r() % 2 ? Addr(leftHero) : 0u;
        a[kDefendingHero] = hero ? Addr(rightHero) : 0u;
        a[kSeed] = uint32_t(seed);
        gameSeeds.clear();
        static bool ran;
        ran = false;
        if (setjmp(g_out) == 0) {
            using F = int(__stdcall*)(void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                      uint32_t, uint32_t, uint32_t);
            (alone ? HdAt<F>(0x89da0) : SodSpAt<F>(0xa2b0))(alone ? &innerCombat : &outerCombat, 0, a[0], a[1],
                                                            a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
        } else {
            ran = true;
        }
        CHECK(ran);
        if (!ran) return;
        h3::Random mineGame;
        mineGame.Seed(12345);
        bool seeded = false;
        h3::mod::SeedBattle(seed, x, y, z, name, size, mineGame, seeded);
        CHECK_EQ(int(gameSeeds.size()), int(seeded));
        if (seeded && gameSeeds.size() == 1) CHECK_EQ(gameSeeds[0], mineGame.State());
        CHECK_EQ(streamSeed, h3::mod::HdPlusStream().State());
        CHECK_EQ(reachedPoint, a[kPoint]);
        CHECK_EQ(int32_t(reachedDefender), h3::mod::DefendingPlayer(townOwner, hero, heroOwner));
        made += seeded;
        if (test::Current().failures > 5) return;
    }
    std::printf("  %d battles' seeds changed by the map, %d made of the place\n", changed, made);
    CHECK(changed > 0 && made > 0);
}
TEST(HdPlus_Seeds) { Seeds(false); }
TEST(HdPlus_SeedsHdModAlone) { Seeds(true); }

// The cells HD+ does not give a clone (canFit's call in mirrorImage, HiHook 0x5a70c1) for every place, direction and
// width of the source and every cell; the others are left to the original's canFit.
TEST(HdPlus_CloneCells) {
    if (!Ready()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    State state;
    hd::OriginalWith original({});
    constexpr uint32_t kCombatManager = 0x699420, kAdjacency = 0x13468;
    constexpr size_t kPosition = 0x38, kOrientation = 0x44, kFlags = 0x84, kArmySize = 0x548;
    std::vector<uint8_t> manager(kAdjacency + 0x1000, 0), army(kArmySize, 0);
    const uint32_t savedManager = Mem<uint32_t>(kCombatManager);
    Mem<uint32_t>(kCombatManager) = Addr(manager.data());
    calltrap::Traps traps;
    bool asked = false;
    Hook hook(traps, traps.Thunk(3, Conv::Callee, [&](const Call&) { return asked = true, 1u; }));
    static h3::combat::Battle b;
    std::mt19937 r(0x5a70c1);
    int taken = 0, bad = 0;
    for (int32_t position = 0; position < h3::combat::kHexCount; ++position) {
        for (int16_t& n : b.adjacency) n = int16_t(int(r() % 188) - 1);
        std::memcpy(&manager[kAdjacency], b.adjacency.data(), sizeof b.adjacency);
        for (int form = 0; form < 4; ++form) {
            h3::combat::BattleStack s;
            s.position = position;
            s.orientation = form & 1;
            s.info.flags = form & 2 ? uint32_t(h3::combat::kDoubleWide) : 0u;
            std::memcpy(&army[kPosition], &s.position, 4);
            std::memcpy(&army[kOrientation], &s.orientation, 4);
            std::memcpy(&army[kFlags], &s.info.flags, 4);
            for (int32_t hex = 0; hex < h3::combat::kHexCount; ++hex) {
                asked = false;
                HdAt<int(__stdcall*)(void*, void*, int32_t, int32_t, int32_t*)>(0x9d630)(&hook, army.data(), hex, 0, nullptr);
                const bool ours = h3::combat::HdPlusOwnCells(b, s, hex);
                taken += ours;
                if (ours == asked && bad++ < 5)
                    test::Fail(__FILE__, __LINE__, "a stack at " + std::to_string(position) + " form " +
                                                       std::to_string(form) + ", cell " + std::to_string(hex) + ": HD+ " +
                                                       (asked ? "asks" : "refuses"));
            }
        }
    }
    Mem<uint32_t>(kCombatManager) = savedManager;
    std::printf("  %d cells taken\n", taken);
    CHECK(taken > 0);
    CHECK_EQ(bad, 0);
}

// HD.TE's hero in place of getNewHeroId's when a hired one leaves the tavern (HiHook 0x4c83b1).
TEST(HdPlus_InvitedRecruit) {
    if (!Ready()) SKIP("HD_SOD.dll or SoD_SP.dll not loaded");
    State state;
    hd::OriginalWith original({});
    h3::mod::Current().hd.inviteHero = true;
    constexpr uint32_t kList = 0x119cd0, kIndex = 0x114930;
    int32_t*& list = *reinterpret_cast<int32_t**>(Hd() + kList);
    int32_t& index = *reinterpret_cast<int32_t*>(Hd() + kIndex);
    int32_t* const savedList = list;
    const int32_t savedIndex = index;
    std::vector<int32_t> heroes(20);
    calltrap::Traps traps;
    int local = 0;
    traps.Add(kLocalPlayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(local); });
    Hook hook(traps, traps.Thunk(4, Conv::Callee, [](const Call&) { return uint32_t(-1); }));
    std::mt19937 r(0x4c83);
    int invited = 0;
    for (int c = 0; c < 2000; ++c) {
        State::Mode(r() % 4 ? 0 : int(1 + r() % 2));
        for (int32_t& h : heroes) h = int32_t(r() % 156);
        list = heroes.data();
        index = int32_t(r() % 21) - 1;
        h3::mod::HdInvite().heroes = heroes;
        h3::mod::HdInvite().index = index;
        local = int(r() % 8);
        const int player = r() % 2 ? local : int(r() % 8);
        // SoD_SP's feature 3 has no word here.
        const int theirs = HdAt<int(__stdcall*)(void*, int, int, int, int, int)>(0xbfbb0)(&hook, 0, player, 18, 0, 18);
        const int mine = h3::mod::HdInvitedRecruit(player, local);
        CHECK_EQ(mine, theirs);
        invited += mine >= 0;
    }
    list = savedList, index = savedIndex;
    CHECK(invited > 0);
}

// The option runs' doCombat (HdPlus=1). HD+'s whole handler runs the postponed parts too (the turn timer, the replay,
// the battle saver: the stand's process ends in it), so the entry asks SoD_SP's gate and HD+'s handler for the seed only
// - their own code up to HD+'s srand, as in HdPlus_Seeds - and the original runs with it.
namespace {
constexpr uint32_t kDoCombatEntry = 0x4ad160, kGateDoCombat = 0xa2b0, kPlusDoCombat = 0x89da0, kPlusSrand = 0xda44d;
constexpr uint32_t kGateMarks = 0x66678;  // bit 0: the gate showed HD+ 0xbad4d for "no seed" (OriginalRNG on)
using HandlerFn = int(__stdcall*)(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                  uint32_t, uint32_t, uint32_t);
using DoCombatFn = int(__fastcall*)(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                    uint32_t, uint32_t, uint32_t);
uint8_t* g_original = nullptr;  // the entry's first instructions and a jump behind them
jmp_buf g_seeded;
uint32_t g_streamSeed = 0;

struct PlainHook {
    void** vtable;
    void* original;
};
void* __stdcall DefaultOf(PlainHook* hook) { return hook->original; }
uint32_t __stdcall NoReturnAddress(PlainHook*) { return 0; }
PlainHook& PlusHook() {
    static void* slots[16] = {};
    slots[0x2c / 4] = reinterpret_cast<void*>(&DefaultOf);
    slots[0x34 / 4] = reinterpret_cast<void*>(&NoReturnAddress);
    static PlainHook hook = {slots, nullptr};
    return hook;
}
int __fastcall PlusLink(void* self, void*, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4, uint32_t a5,
                        uint32_t a6, uint32_t a7, uint32_t a8, uint32_t a9) {
    return HdAt<HandlerFn>(kPlusDoCombat)(&PlusHook(), self, a0, a1, a2, a3, a4, a5, a6, a7, a8, a9);
}
void __cdecl StopAtSrand(uint32_t seed) {
    g_streamSeed = seed;
    longjmp(g_seeded, 1);
}
int32_t SeedOfHandlers(void* self, const uint32_t (&a)[10]) {
    static PlainHook gate = {PlusHook().vtable, reinterpret_cast<void*>(&PlusLink)};
    aiturn::EntryPatch srand(Hd() + kPlusSrand, reinterpret_cast<const void*>(&StopAtSrand));
    if (setjmp(g_seeded) == 0)
        SodSpAt<HandlerFn>(kGateDoCombat)(&gate, self, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
    return int32_t(g_streamSeed);
}
int __fastcall SeededDoCombat(void* self, void* edx, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, uint32_t a4,
                              uint32_t a5, uint32_t a6, uint32_t a7, uint32_t a8, uint32_t a9) {
    const uint32_t a[10] = {a0, a1, a2, a3, a4, a5, a6, a7, a8, a9};
    int32_t seed = SeedOfHandlers(self, a);
    *hdopt::HdPlusRandState() = uint32_t(seed);
    // The gate's second link (0x1000dde0) gives the original its -1 back and takes the gate's mark off.
    uint32_t& marks = *SodSpAt<uint32_t*>(kGateMarks);
    if (marks & 1) seed = -1;
    marks &= ~1u;
    return reinterpret_cast<DoCombatFn>(g_original)(self, edx, a0, a1, a2, a3, a4, a5, a6, uint32_t(seed), a8, a9);
}
}  // namespace

bool hdopt::InstallHdPlusBattleSeed() {
    static const uint8_t kEntry[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};  // push ebp; mov ebp, esp; push -1
    uint8_t* at = reinterpret_cast<uint8_t*>(uintptr_t(kDoCombatEntry));
    if (!Ready() || std::memcmp(at, kEntry, sizeof kEntry) != 0) return false;
    const auto jump = [](uint8_t* from, const void* to) {
        from[0] = 0xe9;
        const int32_t rel = int32_t(uintptr_t(to) - (uintptr_t(from) + 5));
        std::memcpy(from + 1, &rel, 4);
    };
    if (!g_original) {
        g_original = static_cast<uint8_t*>(VirtualAlloc(nullptr, 16, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_original) return false;
        std::memcpy(g_original, kEntry, sizeof kEntry);
        jump(g_original + sizeof kEntry, at + sizeof kEntry);
    }
    uint8_t bytes[5];
    bytes[0] = 0xe9;
    const int32_t rel = int32_t(uintptr_t(&SeededDoCombat) - (uintptr_t(at) + 5));
    std::memcpy(bytes + 1, &rel, 4);
    hdopt::WriteCode(kDoCombatEntry, bytes);
    return true;
}

// The HD stand's own pieces for the option blocks (re/tasks/hd.md HD-S1..S3): SoD_SP's direct writes switched with
// the patch modes, SoD_SP's per-game state (hdopt::SodSpGameState) and HD's lobby record for the random map
// generator's prison hero (hdopt::LobbyHeroes) - each checked against the image and against ours.
// lobby.h before windows.h (its DialogBox macro).
#include "h3/ui/menu/lobby.h"

#include <windows.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "h3/map/h3m_io.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/rmg/generator.h"
#include "test.h"

namespace {

std::string HdExe() { return hd::HdDir() + "\\_HD3_Data\\Heroes3.exe"; }
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}
bool Holds(uint32_t at, const std::vector<uint8_t>& bytes) {
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t(at)), bytes.data(), bytes.size()) == 0;
}

// A TAbstractFile over bytes for NewSMapHeader::readString (vtable slot 1 = read), as diff_h3m.cpp's MemoryMapFile.
struct ImageFile : h3::map::MapFile {
    std::vector<uint8_t> data;
    size_t pos = 0;
    explicit ImageFile(std::vector<uint8_t> d) : data(std::move(d)) {}
    int Read(void* out, int n) override {
        const size_t take = pos + size_t(n) <= data.size() ? size_t(n) : data.size() - pos;
        std::memcpy(out, data.data() + pos, take);
        pos += take;
        return int(take);
    }
};
// VC6 std::string of the image.
struct VcString {
    uint8_t alloc = 0, pad[3] = {};
    char* ptr = nullptr;
    uint32_t len = 0, res = 0;
};
constexpr ref::Addr kReadString = {0x4c5cd0, 0};  // fastcall NewSMapHeader::readString(file, std::string*) -> int

}  // namespace

// HD-S1: after UseOriginal every site of re/patchmap/sodsp_direct_writes.csv holds the file's bytes (the image's code
// shows no difference from the file there), a kept site SoD_SP's bytes as in the game, after UseHd the bytes LoadHd
// left (on the stand SoD_SP's installers do not take effect, hd_stand.h); a probe of one site class in both states:
// readString's ">= 0xffff" check (0x4c5d0b), which SoD_SP's write turns off (such a string is read whole).
TEST(HdStand_DirectWrites) {
    int inForce = 0;
    const int count = hd::DirectWriteCount(&inForce);
    if (count == 0) SKIP("no direct writes recorded (SoD_SP not loaded?)");
    const std::vector<hd::DirectWrite> writes = hd::DirectWrites();
    int modelled = 0, modelledLoaded = 0;
    for (const hd::DirectWrite& w : writes) {
        modelled += !w.sodsp.empty();
        modelledLoaded += !w.sodsp.empty() && w.option == "SoD_SP.loaded";
    }
    std::printf("  %d direct-write sites (%d modelled: SoD_SP's constant bytes), %d differ from the file after LoadHd "
                "(other modules' injections over them)\n", count, modelled, inForce);
    if (std::getenv("H3_HD_DIRECT_LIST"))
        for (const hd::DirectWrite& w : writes) {
            std::printf("  %08x %-22s file", w.address, w.option.c_str());
            for (uint8_t b : w.original) std::printf(" %02x", b);
            std::printf(" | loaded");
            for (uint8_t b : w.loaded) std::printf(" %02x", b);
            std::printf(" | sodsp");
            for (uint8_t b : w.sodsp) std::printf(" %02x", b);
            std::printf("\n");
        }
    NEED_AT_LEAST("sites recorded", count, 85);  // 100 rows, 85 distinct sites
    NEED_AT_LEAST("sites modelled", modelled, 60);
    {
        hd::OriginalWith original;
        for (const hd::DirectWrite& w : writes)
            if (!Holds(w.address, w.original)) test::Fail(__FILE__, __LINE__, "not the file's bytes at " + Hex(w.address));
        const auto diffs = hd::ImageDiffs(HdExe(), 0x401000, 0x700000);
        for (const auto& [b, e] : diffs)
            for (const hd::DirectWrite& w : writes)
                if (w.address < e && b < w.address + w.original.size())
                    test::Fail(__FILE__, __LINE__, "the image differs from the file at " + Hex(w.address));
        std::printf("  the original mode: %d ranges of the code differ from the file, none at a direct write\n",
                    int(diffs.size()));
        // Each modelled site kept alone: SoD_SP's bytes there, the file's everywhere else. Where another module's
        // injection sits at the same address (the 8 sites that differ after LoadHd), keeping the address keeps the
        // injection too and its bytes win, as after LoadHd (the module loaded later wrote over SoD_SP's).
        int underInjection = 0;
        for (const hd::DirectWrite& w : writes) {
            if (w.sodsp.empty()) continue;
            CHECK_EQ(hd::UseOriginal({w.address}), 1);
            if (w.loaded != w.original && Holds(w.address, w.loaded)) {
                ++underInjection;
                continue;
            }
            if (!Holds(w.address, w.sodsp)) test::Fail(__FILE__, __LINE__, "not SoD_SP's bytes at " + Hex(w.address));
        }
        std::printf("  each modelled site kept alone: SoD_SP's bytes, %d under an injection at the same address\n",
                    underInjection);
        hd::UseOriginal();
        // readString with a 0x10000-byte string: the original refuses it (nothing of the body consumed), SoD_SP reads it.
        std::vector<uint8_t> bytes(4 + 0x10000, 'a');
        const uint32_t len = 0x10000;
        std::memcpy(bytes.data(), &len, 4);
        auto probe = [&](int& result, size_t& consumed) {
            ImageFile f(bytes);
            VcString vs;
            result = ref::CallFast<int>(kReadString, static_cast<h3::map::MapFile*>(&f), static_cast<void*>(&vs));
            consumed = f.pos;
        };
        int off = 0, on = 0;
        size_t offPos = 0, onPos = 0;
        probe(off, offPos);
        // Ours without and with SoD_SP loaded (A2: the direct write is ported) against the image without and with it.
        const bool wasLoaded = h3::mod::Current().sodsp.loaded;
        auto ourProbe = [&](bool loaded, int image, size_t imagePos) {
            h3::mod::Current().sodsp.loaded = loaded;
            ImageFile f(bytes);
            std::string str;
            bool undefined = false;
            const int ours = h3::map::ReadString(f, str, &undefined);
            CHECK_EQ(image, ours);
            CHECK_EQ(imagePos, f.pos);
            h3::mod::Current().sodsp.loaded = wasLoaded;
        };
        ourProbe(false, off, offPos);
        CHECK_EQ(hd::UseOriginal({0x4c5d0b}), 1);
        probe(on, onPos);
        ourProbe(true, on, onPos);
        std::printf("  readString(0x10000 bytes): the original %d (%u read), with SoD_SP's write %d (%u read)\n", off,
                    unsigned(offPos), on, unsigned(onPos));
        CHECK(offPos != onPos);
        CHECK_EQ(hd::UseOriginal(hd::DirectWritesOf("SoD_SP.loaded")), modelledLoaded);
    }
    for (const hd::DirectWrite& w : writes)
        if (!Holds(w.address, w.loaded)) test::Fail(__FILE__, __LINE__, "not LoadHd's bytes at " + Hex(w.address));
    CHECK_EQ(int(hd::DirectWritesOf("FixTurretBug").size()), 3);
    CHECK_EQ(int(hd::DirectWritesOf("FixCreaturesOverflow").size()), 4);
    CHECK_EQ(int(hd::DirectWritesOf("BerserkAI").size()), 2);
}

// HD-S2: the state helper's signatures, capture and apply on the image, ours alike (SetOurs), a case's start state
// undoing what a game left (locks, markers, ...) on both sides, a kept session keeping it, and game::save's rand sync.
TEST(HdStand_SodSpGameState) {
    std::string why;
    if (!hdopt::SodSpGameState::Module()) SKIP("SoD_SP.dll not loaded");
    CHECK(hdopt::SodSpGameState::Check(&why));
    if (!why.empty()) std::printf("  %s\n", why.c_str());
    using G = hdopt::SodSpGameState;
    const G saved = G::Capture();
    const h3::mod::SodSpSession oursSaved = h3::mod::SodSpSessionState();
    const uint32_t oursRand = h3::mod::SodSpRandState();
    const h3::mod::Options oursOptions = h3::mod::Current();
    h3::mod::Current().sodsp.loaded = true;  // ours as an option run: the option fields follow the bytes
    const G start = G::Start();
    std::printf("  start: locks[0] %d, extended %d, version 0x%x, markers %u, rand 0x%08x, fusion %s\n",
                start.session.locks[0], start.session.extended, unsigned(start.session.saveVersion),
                unsigned(start.session.experienceMarkers), unsigned(start.randState),
                start.fusionKnown ? "read" : "not loaded");
    // A "game" changes everything SoD_SP keeps: the map's locks force options, the markers, the event's version...
    std::mt19937 r(4242);
    int cases = test::Cases(400), leaks = 0, kept = 0;
    for (int c = 0; c < cases; ++c) {
        G game = start;
        for (auto& l : game.session.locks) l = uint8_t(r() % 3);
        for (int i = 0; i < hdopt::kSodSpOptionCount; ++i)
            if (game.session.locks[size_t(i)] != h3::mod::SodSpSession::kNotLocked)
                game.options[i] = game.session.locks[size_t(i)];
        for (auto& f : game.session.features) f = uint8_t(r() % 2);
        game.session.experienceMarkers = r() % 8;
        game.session.eventBugHero = int32_t(r() % 156);
        game.session.saveVersion = int32_t(r() % 2 ? 0x1229ab : 0);
        game.session.extended = uint8_t(r() % 2);
        for (auto& q : game.session.quickSpells) q = int32_t(r() % 70) - 1;
        game.session.findMe = int32_t(r() % 3) - 1;
        game.randState = r();
        game.Apply();
        game.SetOurs(true);
        // Applied state read back from the image, and ours equal to it.
        if (std::string d = G::Capture().Diff(game); !d.empty() && leaks++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": applied state read back differs: " + d);
        if (std::string d = G::Ours(game).Diff(game); !d.empty() && leaks++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": ours differs from the image: " + d);
        // A session-keeping case: everything stays.
        hdopt::BeginSodSpCase(true);
        if (G::Capture().Diff(game).empty()) ++kept;
        // The next case: the start state on both sides.
        hdopt::BeginSodSpCase();
        if (std::string d = G::Capture().Diff(start); !d.empty() && leaks++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image keeps the game's " + d);
        if (std::string d = G::Ours(start).Diff(start); !d.empty() && leaks++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": ours keeps the game's " + d);
    }
    CHECK_EQ(kept, cases);
    // game::save's sync: SoD_SP's rand in the image and ours give the same draws from the seed (the event's noise).
    for (int c = 0; c < 50; ++c) {
        const uint32_t seed = r();
        hdopt::SetSodSpSaveSeed(seed);
        hdopt::SyncSodSpSaveRand();
        h3::mod::SodSpBeginSave();
        auto rnd = reinterpret_cast<int(__cdecl*)()>(G::At(0x4132a));
        for (int k = 0; k < 60; ++k) {
            const int theirs = rnd(), ours = h3::mod::SodSpRand();
            if (theirs != ours && leaks++ < 5) test::Fail(__FILE__, __LINE__, "SoD_SP rand after the save seed");
        }
    }
    std::printf("  %d cases: %d differences or leaks into the next case, %d kept sessions kept the game's state\n", cases,
                leaks, kept);
    CHECK_EQ(leaks, 0);
    h3::mod::Current() = oursOptions;
    saved.Apply();
    h3::mod::SodSpSessionState() = oursSaved;
    h3::mod::SodSpRandState() = oursRand;
}

// HD-S3: HD.Fix.RMG.StartingHeroInPrison's three hooks against ours with the lobby record set per case: the lobby's
// handler (+0x34870) against LobbyRecordedHero, generateToFile's exclusion (+0x348c0) and selectPrisonHero (0x54b5f0)
// kept (on) and undone (off: the original) against SelectPrisonHeroFrom, the image's rand against ours. The generator
// tests that call generateToFile are GOG-only (they skip on the ENG stand); this test reaches the same three functions.
TEST(HdStand_RmgPrisonHero) {
    hdopt::LobbyHeroes lobby;
    std::string why;
    if (!hdopt::HdLobbyRecord(&why)) SKIP(why.c_str());
    HMODULE hdsod = GetModuleHandleA("HD_SOD.dll");
    const uintptr_t base = reinterpret_cast<uintptr_t>(hdsod);
    const std::vector<uint32_t> hooks = {0x54b5f0, 0x54c4db, 0x586634};
    auto exclusion = reinterpret_cast<int(__stdcall*)(void*, void*)>(base + hdopt::kHdExclusionHandler);
    auto lobbyHook = reinterpret_cast<int(__stdcall*)(void*, void*)>(base + hdopt::kHdLobbyHandler);
    constexpr ref::Addr kSelectPrisonHero = {0x54b5f0, 0};  // thiscall type_random_map_generator::selectPrisonHero
    constexpr ref::Addr kSrand = {0x61841f, 0};
    constexpr uint32_t kGenVersion = 0x8, kGenDisabled = 0xf88;
    const h3::mod::Options savedOptions = h3::mod::Current();
    std::mt19937 r(5409);
    const int cases = test::Cases(4000);
    int bad = 0, differ = 0, none = 0;
    for (int c = 0; c < cases && bad < 5; ++c) {
        const bool on = c % 2 == 1;
        hd::OriginalWith mode(on ? hooks : std::vector<uint32_t>{});
        h3::mod::Current().hd.fixRmgStartingHeroInPrison = on;
        // The lobby: a seat's hero index (-1, a slot of the 16, or past them into the record) and its heroes.
        h3::ui::menu::LobbyPlayer p;
        p.heroIndex = r() % 4 == 0 ? -1 : int(r() % 20);
        for (int& h : p.availableHeroes) h = int(r() % 156);
        p.startBonusIndex = int(r() % 156);
        p.playerPos = int(r() % 8);
        p.color = int(r() % 8);
        const int seat = int(r() % 8);
        hdopt::LobbyRecord record = hdopt::LobbyHeroes::ForCase(uint32_t(c));
        lobby.Set(record);
        if (on) {
            struct Context {
                uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, ret;
            } ctx{uint32_t(uintptr_t(&p)), uint32_t(seat), 0, 0, 0, 0, 0, 0, 0};
            CHECK_EQ(lobbyHook(nullptr, &ctx), 1);
            int32_t ours = -2;
            CHECK(h3::ui::menu::LobbyRecordedHero(p, ours));
            record[size_t(seat)] = ours;
            if (lobby.Image() != record && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the lobby's record differs");
            lobby.Set(record);
            CHECK_EQ(exclusion(nullptr, nullptr), 1);
        }
        // The generator: the disabled heroes (some of every density), the map version.
        std::vector<uint8_t> gen(0x1100, 0);
        uint8_t disabled[h3::rmg::kRmgHeroCount] = {};
        const unsigned density = r() % 4 == 0 ? 100 : r() % 101;
        for (uint8_t& d : disabled) d = uint8_t(r() % 100 < density);
        const int32_t version = int32_t(r() % 3);
        std::memcpy(&gen[kGenVersion], &version, 4);
        std::memcpy(&gen[kGenDisabled], disabled, sizeof disabled);
        uint8_t disabledBefore[h3::rmg::kRmgHeroCount];
        std::memcpy(disabledBefore, disabled, sizeof disabled);
        const uint32_t seed = r();
        ref::CallCdecl<void>(kSrand, seed);
        const int32_t theirs = ref::CallThis<int32_t>(kSelectPrisonHero, static_cast<void*>(gen.data()));
        const uint32_t theirRand = hdopt::ImageRandState();
        h3::Random rng;
        rng.Seed(seed);
        uint8_t excluded[h3::rmg::kRmgHeroCount] = {};
        h3::rmg::PrisonExclusionFrom(h3::mod::RmgLobbyHeroes(), excluded);
        const int32_t ours = h3::rmg::SelectPrisonHeroFrom(disabled, version, rng, on ? excluded : nullptr);
        if ((theirs != ours || theirRand != rng.State() || std::memcmp(&gen[kGenDisabled], disabled, sizeof disabled)) &&
            bad++ < 5)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (on ? " (on)" : " (off)") + ": hero " +
                                               std::to_string(theirs) + " vs " + std::to_string(ours));
        if (on) {
            // What the original would have chosen from the same state: the option's effect.
            h3::Random plain;
            plain.Seed(seed);
            differ += h3::rmg::SelectPrisonHeroFrom(disabledBefore, version, plain, nullptr) != ours;
            none += ours == -1;
        }
    }
    h3::mod::Current() = savedOptions;
    std::printf("  %d cases (half with the three hooks kept): the hook chose another hero than the original in %d, no hero "
                "in %d\n", cases, differ, none);
    NEED_AT_LEAST("cases where the option changed the hero", differ, 1);
    CHECK_EQ(bad, 0);
}

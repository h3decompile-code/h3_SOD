// Branch coverage round 8 (logic tier): direct cases for gaps of re/audit/branch_gaps.csv that the larger stands do
// not reach. Each test names the rows it is for.

#include <windows.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>

#include "difftest/coverage.h"
#include "difftest/hero_stand.h"
#include "difftest/throw_catch.h"
#include "h3/adv/adv_spells.h"
#include "h3/campaign/campaign_place.h"
#include "h3/campaign/campaign_start.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_heroes.h"
#include "test.h"

using namespace herotest;
using h3mtest::At;

namespace {
namespace c8 {
constexpr ref::Addr kPlaceStartingHero = {0x486b40, 0};  // thiscall ScenarioStruct::placeStartingHero(placeholder)
constexpr ref::Addr kGetStartingHeroId = {0x4bb0c0, 0};  // thiscall game::getStartingHeroId(townType, player, 0)
constexpr uint32_t kHeroOwner = 0x4df18, kHeroMayBeHired = 0x4dfb4, kTownType = 0x1f6b0, kHeroMaybe = 0x1f844;
}  // namespace c8

// Fills the stack below the caller with v (the callee's uninitialized locals read it).
__declspec(noinline) void FillStack(uint8_t v) {
    volatile uint8_t buf[0x3000];
    for (size_t i = 0; i < sizeof buf; ++i) buf[i] = v;
}

// The image's placeholder record (NewfullMap +0xA0, 0x10 bytes): object pointer, owner byte, hero id, power byte.
struct ImagePlaceholder {
    uint32_t object;
    uint8_t owner;
    uint8_t pad[3];
    int32_t hero;
    uint8_t power;
    uint8_t pad2[3];
};
static_assert(sizeof(ImagePlaceholder) == 0x10, "placeholder");

__declspec(noinline) void PlaceStartingHeroOnFilledStack(ImagePlaceholder* ph, uint8_t pattern) {
    FillStack(pattern);
    ref::CallThis<void>(c8::kPlaceStartingHero, static_cast<void*>(nullptr), ph);
}
}  // namespace

// The crash row TCampaignBrief::ScenarioStruct::placeStartingHero GOG 0x487082 (getHero(-1)'s NULL arm).
// An unnamed placeholder (hero -1) takes getStartingHeroId(the owner's town type, owner); when no hero is free for the
// owner in either pass (every heroOwner taken, or the owner's bit cleared in heroMayBeHiredBy), getStartingHeroId
// returns element Random(1, 0) - 1 = 0 of its stack array, never written: the stack's earlier bytes. With the stack
// filled with 0xFF that is -1 and the original goes on with getHero(-1) = NULL into hero::initialize: an access
// violation. Ours (map::StartingHeroId returns -1 for the empty list, PlaceStartingHero refuses) must refuse. The
// entry blocks run before the frames are allocated are marked reached first (cov::Visit): a coverage int3 there would
// write the exception's context over the pattern.
TEST(Diff_Cov8_PlaceStartingHeroNoFreeHero) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(80801);
    uint8_t* g = s.g;
    std::array<uint8_t, h3::game::kHeroCount> savedOwner;
    std::array<int32_t, h3::game::kHeroCount> savedHired;
    std::array<int32_t, 8> savedTown, savedMaybe;
    std::memcpy(savedOwner.data(), g + c8::kHeroOwner, savedOwner.size());
    std::memcpy(savedHired.data(), g + c8::kHeroMayBeHired, sizeof savedHired);
    std::memcpy(savedTown.data(), g + c8::kTownType, sizeof savedTown);
    std::memcpy(savedMaybe.data(), g + c8::kHeroMaybe, sizeof savedMaybe);
    int bad = 0, faults = 0;
    const int cases = test::Cases(16);
    for (int it = 0; it < cases && bad < 4; ++it) {
        const int owner = int(r() % 8);
        h3::map::NewMapGame game;
        h3::map::ScenarioState& sc = game.map.scenario;
        for (int i = 0; i < h3::game::kHeroCount; ++i) {
            // Kind 0: every hero taken (owner byte 0..7 or the tavern pool 0x40); kind 1: free heroes nobody of this
            // owner may hire.
            if (it % 2 == 0) {
                sc.heroOwner[size_t(i)] = uint8_t(r() % 3 == 0 ? 0x40 : r() % 8);
                sc.heroMayBeHiredBy[size_t(i)] = int32_t(r() & 0xff);
            } else {
                sc.heroOwner[size_t(i)] = 0xFF;
                sc.heroMayBeHiredBy[size_t(i)] = int32_t((r() & 0xff) & ~(1u << owner));
            }
        }
        for (int p = 0; p < 8; ++p) {
            game.start.townType[size_t(p)] = int32_t(r() % 9);
            game.start.heroMaybe[size_t(p)] = r() % 2 ? -1 : int32_t(r() % h3::game::kHeroCount);
        }
        std::memcpy(g + c8::kHeroOwner, sc.heroOwner.data(), sc.heroOwner.size());
        std::memcpy(g + c8::kHeroMayBeHired, sc.heroMayBeHiredBy.data(), sizeof savedHired);
        std::memcpy(g + c8::kTownType, game.start.townType.data(), sizeof savedTown);
        std::memcpy(g + c8::kHeroMaybe, game.start.heroMaybe.data(), sizeof savedMaybe);

        h3::map::HeroPlaceholder ph;
        ph.owner = uint8_t(owner);
        ph.hero = -1;
        h3::map::HeroPlacement hp;
        h3::campaign::StartContext c;
        const int ours = h3::campaign::PlaceStartingHero(game, ph, hp, c);

        ImagePlaceholder iph{};
        iph.owner = uint8_t(owner);
        iph.hero = -1;
        cov::Visit(uint32_t(c8::kPlaceStartingHero));
        cov::Visit(uint32_t(c8::kPlaceStartingHero) + 0x18);  // the hero -1 arm up to the call
        cov::Visit(uint32_t(c8::kGetStartingHeroId));
        const uint32_t fault = throwcatch::CallGuarded([&] { PlaceStartingHeroOnFilledStack(&iph, 0xFF); });
        faults += fault != 0;
        const int32_t maybe = *reinterpret_cast<int32_t*>(g + c8::kHeroMaybe + 4 * size_t(owner));
        if (ours != h3::campaign::kNotReproduced || fault != EXCEPTION_ACCESS_VIOLATION ||
            maybe != game.start.heroMaybe[size_t(owner)]) {
            ++bad;
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(it) + " owner " + std::to_string(owner) + ": ours " +
                           std::to_string(ours) + ", image fault 0x" + std::to_string(fault) + " heroMaybe " +
                           std::to_string(maybe) + " / " + std::to_string(game.start.heroMaybe[size_t(owner)]));
        }
    }
    std::memcpy(g + c8::kHeroOwner, savedOwner.data(), savedOwner.size());
    std::memcpy(g + c8::kHeroMayBeHired, savedHired.data(), sizeof savedHired);
    std::memcpy(g + c8::kTownType, savedTown.data(), sizeof savedTown);
    std::memcpy(g + c8::kHeroMaybe, savedMaybe.data(), sizeof savedMaybe);
    std::printf("  %d cases, %d image faults\n", cases, faults);
    CHECK_EQ(bad, 0);
}

namespace {
namespace c8t {
constexpr ref::Addr kRecordTeleport = {0x49cbc0, 0x49d0d0};       // thiscall game::recordTeleport(hero*, point), ret 8
constexpr ref::Addr kLocalGamePos = {0x69ccf4, 0x69bd18};  // g_netLocalGamePos (the record's player byte)
constexpr ref::Addr kFree = {0x60b0f0, 0x60a190};  // cdecl operator delete
constexpr uint32_t kRecords = 0x4e7ac, kHeroes = 0x21620, kHeroSize = 0x492;
uint32_t U32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
void Put(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
}  // namespace c8t
}  // namespace

// game::recordTeleport's push_back into the records vector (game +0x4e7ac: first +4, last +8, end +0xc) in the states
// the play stands never leave it in: a vector never allocated (the growth from no buffer: 0x49d020), a full buffer of
// one record (the doubling's "at least 1" arm) and a full buffer of 2..64 (doubled: 0x49d015), besides spare room. The
// image's pushed record against ours (adv::TeleportRecord: player, hero, the source's x / y / z bits, the facing twice,
// the destination); the old record pointers kept in order, one more.
TEST(Diff_Cov8_RecordTeleportGrowth) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(80802);
    uint8_t* g = s.g;
    uint8_t* vec = g + c8t::kRecords;
    uint8_t savedVec[16];
    std::memcpy(savedVec, vec, 16);
    int32_t* localPos = At<int32_t>(c8t::kLocalGamePos);
    const int32_t savedPos = *localPos;
    int bad = 0, kinds[4] = {};
    const int cases = test::Cases(64);
    for (int it = 0; it < cases && bad < 4; ++it) {
        const int kind = it % 4;
        const size_t n = kind == 0 ? 0 : kind == 1 ? 1 : 2 + r() % 63;
        const size_t cap = kind == 3 ? n + 1 + r() % 4 : n;
        uint8_t* buf = nullptr;
        if (kind != 0) buf = static_cast<uint8_t*>(ref::CallCdecl<void*>(hs::kNew, unsigned(cap * 4)));
        for (size_t i = 0; i < n; ++i) c8t::Put(buf + 4 * i, 0x10000u + uint32_t(i) * 0x18);
        c8t::Put(vec + 4, uint32_t(uintptr_t(buf)));
        c8t::Put(vec + 8, uint32_t(uintptr_t(buf + 4 * n)));
        c8t::Put(vec + 12, uint32_t(uintptr_t(buf + 4 * cap)));
        const int32_t hero = int32_t(r() % h3::game::kHeroCount);
        uint8_t* ih = g + c8t::kHeroes + c8t::kHeroSize * size_t(hero);
        // The hero's position and facing at random (any bits: the record keeps x / y / z bits).
        const int16_t pos[3] = {int16_t(r()), int16_t(r()), int16_t(r() % 3 ? r() % 2 : r())};
        std::memcpy(ih, pos, 4);
        ih[4] = uint8_t(pos[2]);
        ih[0x47] = uint8_t(r());
        uint8_t raw[h3::game::kHeroStateSize];
        std::memcpy(raw, ih, sizeof raw);
        h3::game::HeroState h;
        h3::game::HeroFromBytes(raw, h);
        const uint8_t player = uint8_t(r() % 9);
        *localPos = player;
        const uint32_t point = uint32_t(r());
        const h3::map::PlayRecord ours = h3::adv::TeleportRecord(h, hero, player, point);
        ref::CallThis<void>(c8t::kRecordTeleport, static_cast<void*>(g), static_cast<void*>(ih), point);
        ++kinds[kind];
        const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(c8t::U32(vec + 4)));
        const uint8_t* last = reinterpret_cast<const uint8_t*>(uintptr_t(c8t::U32(vec + 8)));
        std::string why;
        if (size_t(last - first) != 4 * (n + 1)) why = "size " + std::to_string((last - first) / 4);
        for (size_t i = 0; i < n && why.empty(); ++i)
            if (c8t::U32(first + 4 * i) != 0x10000u + uint32_t(i) * 0x18) why = "old record " + std::to_string(i);
        uint8_t* rec = why.empty() ? reinterpret_cast<uint8_t*>(uintptr_t(c8t::U32(first + 4 * n))) : nullptr;
        if (rec) {
            const bool same = rec[4] == ours.player && c8t::U32(rec + 8) == uint32_t(uintptr_t(ih)) &&
                              ((c8t::U32(rec + 0xc) ^ ours.move.source) & 0x3fff03ffu) == 0 &&
                              rec[0x10] == ours.move.restoreFacing && rec[0x11] == ours.move.direction &&
                              c8t::U32(rec + 0x12) == ours.move.destination && ours.move.hero == hero;
            if (!same) why = "the record";
            ref::CallCdecl<void>(c8t::kFree, static_cast<void*>(rec));
        }
        if (!why.empty() && bad++ < 4)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " kind " + std::to_string(kind) + ": " + why);
        ref::CallCdecl<void>(c8t::kFree, reinterpret_cast<void*>(uintptr_t(c8t::U32(vec + 4))));
    }
    std::memcpy(vec, savedVec, 16);
    *localPos = savedPos;
    std::printf("  never allocated %d, full of one %d, full of more %d, spare room %d\n", kinds[0], kinds[1], kinds[2],
                kinds[3]);
    CHECK_EQ(bad, 0);
}

// Branch coverage round 15 (logic tier): direct cases for gaps of re/audit/branch_gaps.csv that the larger stands do
// not reach. Each test names the rows it is for.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include "difftest/coverage.h"
#include "difftest/hero_stand.h"
#include "test.h"

using namespace herotest;

namespace {
namespace c15 {
constexpr ref::Addr kRecordClaimMine = {0x49bc00, 0};    // thiscall game::recordClaimMine(id, owner) (GOG 0x49bf90)
constexpr ref::Addr kRecordClaimTown = {0x49be00, 0};    // thiscall game::recordClaimTown(id, owner) (GOG 0x49c190)
constexpr ref::Addr kRecordEraseObject = {0x49c000, 0};  // thiscall game::recordEraseObject(cell*, point) (GOG 0x49c390)
constexpr ref::Addr kRecordMove = {0x49c9c0, 0};         // thiscall game::recordMove(hero*, dir, point) (GOG 0x49cd50)

constexpr ref::Addr kFree = {0x60b0f0, 0x60a190};        // cdecl operator delete
constexpr uint32_t kRecords = 0x4e7ac, kMines = 0x4e388, kHeroes = 0x21620, kTowns = 0x21610;
constexpr size_t kCompared = 12;  // the bytes of a record compared: the vtable, the player byte (+4; +5..+7 are the
                                  // allocation's padding, undefined) and the first member (+8)
uint32_t U32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
void Put(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
}  // namespace c15
}  // namespace

// game::recordClaimMine / recordClaimTown / recordEraseObject / recordMove: the push_back into the event records
// (game +0x4e7ac) in the states the play stands never leave it in - a vector never allocated (the first record of
// the process's first game: recordEraseObject 0x49c411 / 0x49c41a), a full buffer of one record (the doubling's "at
// least 1" arm: 0x49c046, 0x49c253, 0x49ce11) and a full buffer of more - as Diff_Cov8_RecordTeleportGrowth does for
// recordTeleport. The record pushed in each state must be the one the same call pushes into a vector with spare room
// (the records' contents are compared by the play stands; here the growth, which our std::vector model has no arm
// of), and the old record pointers stay in order.
TEST(Diff_Cov15_RecordGrowth) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* g = s.g;
    uint8_t* vec = g + c15::kRecords;
    uint8_t savedVec[16], savedMines[16], savedTowns[16];
    std::memcpy(savedVec, vec, 16);
    std::memcpy(savedMines, g + c15::kMines, 16);
    std::memcpy(savedTowns, g + c15::kTowns, 16);
    // Four towns for recordClaimTown's getTown (the stand's game has none).
    std::vector<uint8_t> towns(4 * 0x168, 0);
    c15::Put(g + c15::kTowns + 4, uint32_t(uintptr_t(towns.data())));
    c15::Put(g + c15::kTowns + 8, uint32_t(uintptr_t(towns.data() + towns.size())));
    c15::Put(g + c15::kTowns + 12, uint32_t(uintptr_t(towns.data() + towns.size())));
    // One mine for recordClaimMine to read its position from.
    std::vector<uint8_t> mine(0x40, 0);
    c15::Put(g + c15::kMines + 4, uint32_t(uintptr_t(mine.data())));
    c15::Put(g + c15::kMines + 8, uint32_t(uintptr_t(mine.data() + 0x40)));
    c15::Put(g + c15::kMines + 12, uint32_t(uintptr_t(mine.data() + 0x40)));
    std::vector<uint8_t> cell(0x40, 0x5a);
    uint8_t* hero = g + c15::kHeroes;
    std::mt19937 r(151515);
    const char* names[4] = {"recordClaimMine", "recordClaimTown", "recordEraseObject", "recordMove"};
    auto call = [&](int which, uint32_t a, uint32_t b) {
        switch (which) {
        case 0: ref::CallThis<void>(c15::kRecordClaimMine, static_cast<void*>(g), int32_t(0), int32_t(a % 8)); break;
        case 1: ref::CallThis<void>(c15::kRecordClaimTown, static_cast<void*>(g), int32_t(a % 4), int32_t(b % 8)); break;
        case 2: ref::CallThis<void>(c15::kRecordEraseObject, static_cast<void*>(g), static_cast<void*>(cell.data()), b); break;
        default: ref::CallThis<void>(c15::kRecordMove, static_cast<void*>(g), static_cast<void*>(hero), int32_t(a % 8), b); break;
        }
    };
    int bad = 0, cases = 0;
    for (int which = 0; which < 4; ++which)
        for (int kind = 0; kind < 3; ++kind) {
            const uint32_t a = r(), b = r();
            // The reference: the same call with spare room.
            uint8_t* spare = static_cast<uint8_t*>(ref::CallCdecl<void*>(hs::kNew, 16u));
            c15::Put(vec + 4, uint32_t(uintptr_t(spare)));
            c15::Put(vec + 8, uint32_t(uintptr_t(spare)));
            c15::Put(vec + 12, uint32_t(uintptr_t(spare + 16)));
            call(which, a, b);
            uint8_t* refRec = reinterpret_cast<uint8_t*>(uintptr_t(c15::U32(spare)));
            std::vector<uint8_t> expect(refRec, refRec + c15::kCompared);
            ref::CallCdecl<void>(c15::kFree, static_cast<void*>(refRec));
            ref::CallCdecl<void>(c15::kFree, static_cast<void*>(spare));
            // The state: never allocated, a full buffer of one, a full buffer of 2..9.
            const size_t n = kind == 0 ? 0 : kind == 1 ? 1 : 2 + r() % 8;
            uint8_t* buf = kind == 0 ? nullptr : static_cast<uint8_t*>(ref::CallCdecl<void*>(hs::kNew, unsigned(n * 4)));
            for (size_t i = 0; i < n; ++i) c15::Put(buf + 4 * i, 0x20000u + uint32_t(i) * 0x18);
            c15::Put(vec + 4, uint32_t(uintptr_t(buf)));
            c15::Put(vec + 8, uint32_t(uintptr_t(buf + 4 * n)));
            c15::Put(vec + 12, uint32_t(uintptr_t(buf + 4 * n)));
            call(which, a, b);
            ++cases;
            const uint8_t* first = reinterpret_cast<const uint8_t*>(uintptr_t(c15::U32(vec + 4)));
            const uint8_t* last = reinterpret_cast<const uint8_t*>(uintptr_t(c15::U32(vec + 8)));
            std::string why;
            if (!first || size_t(last - first) != 4 * (n + 1)) why = "size";
            for (size_t i = 0; i < n && why.empty(); ++i)
                if (c15::U32(first + 4 * i) != 0x20000u + uint32_t(i) * 0x18) why = "old record " + std::to_string(i);
            if (why.empty()) {
                uint8_t* rec = reinterpret_cast<uint8_t*>(uintptr_t(c15::U32(first + 4 * n)));
                if (std::memcmp(rec, expect.data(), 5) != 0 || std::memcmp(rec + 8, expect.data() + 8, c15::kCompared - 8) != 0)
                    why = "the record";
                ref::CallCdecl<void>(c15::kFree, static_cast<void*>(rec));
            }
            if (!why.empty() && bad++ < 4)
                test::Fail(__FILE__, __LINE__, std::string(names[which]) + " kind " + std::to_string(kind) + ": " + why);
            if (first) ref::CallCdecl<void>(c15::kFree, const_cast<void*>(static_cast<const void*>(first)));
        }
    std::memcpy(vec, savedVec, 16);
    std::memcpy(g + c15::kMines, savedMines, 16);
    std::memcpy(g + c15::kTowns, savedTowns, 16);
    std::printf("  %d pushes into a never-allocated, full-of-one or full event record vector\n", cases);
    CHECK_EQ(bad, 0);
}

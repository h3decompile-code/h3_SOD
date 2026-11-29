// Branch coverage round 21, the adventure side: direct cases for test rows of re/audit/branch_gaps.csv that the larger
// stands do not reach (re/notes/cov21-adv.md). Each test names the rows it is for.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/combat_stand.h"
#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_targets.h"

using namespace combat_stand;

namespace {
namespace c21 {
constexpr ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};  // searchArray* g_searchArray
constexpr ref::Addr kFindCombatPath = {0x4b3160, 0};  // thiscall sa::(army*, side, dest, bool, maxCost, speed) GOG 0x4b3400
constexpr ref::Addr kSeedCombat = {0x4b2b00, 0};      // thiscall sa::seedCombatPosition(army*, group, limit, bool, speed)
                                                      // (GOG 0x4b2da0)
constexpr ref::Addr kMarkTeleport = {0x4b2d50, 0};    // thiscall sa::markTeleport(army*, group) (GOG 0x4b2ff0)
constexpr ref::Addr kSearchClose = {0x4b1260, 0};     // thiscall sa::close() (GOG 0x4b1500)
constexpr ref::Addr kMapWidth = {0x6783c8, 0};        // i32 g_mapWidth, g_mapHeight at +4
constexpr uint32_t kCmObstacles = 0x13d58;            // combatManager: the obstacles' vector (begin at +4)
}  // namespace c21
}  // namespace

// The combat searches' lazy initialization: seedCombatPosition, markTeleport and findCombatPath each start with
// `if (m_cellData == 0) init();` (GOG 0x4b2db3, 0x4b3005, 0x4b3531: searchArray::init 0x4b1460 frees and allocates the
// cell array for the map size and the moat bytes). The global search array is NULL-celled after a map load until its
// first search; the combat stands start with it initialised. Here every image call runs on a search array whose cell
// and moat pointers are NULL (the map size set to 36 x 36, so init allocates at least 187 cells), and the result is
// compared with ours (which owns its arrays: implicit.csv) as Diff_CombatAttack_Path compares it: the result, the
// whole combat manager, the cells' defined bits; for findCombatPath also the path and the moat bytes. One search in
// six goes to the stack's own hex: with no target (+0x10 -1) its walk back makes no step and the never allocated path
// vector answers "empty" through its NULL begin (GOG 0x4b3b61).
TEST(Diff_Cov21_CombatSearchInit) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    uint8_t* sa = ImageNew(0x100);
    uint32_t* pfSlot = At<uint32_t>(c21::kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    int32_t* dims = At<int32_t>(c21::kMapWidth);
    const int32_t savedW = dims[0], savedH = dims[1];
    dims[0] = 36;
    dims[1] = 36;
    std::mt19937 r(2121);
    Counter find, seed, teleport;
    int refused = 0, inits = 0;
    for (int it = 0; it < test::Cases(1500); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.tacticsPhase = uint8_t(r() % 8 == 0);
        b.moatSecond = uint8_t(r() % 3 == 0);
        if (r() % 3 == 0) b.field.hasMoat = 1;
        b.obstacles.resize(1 + r() % 5);
        for (Battle::Obstacle& o : b.obstacles) {
            o.ownerSide = int8_t(r() % 3) - 1;
            o.triggered = uint8_t(r() % 3 == 0);
        }
        for (int i = 0; i < kHexCount; ++i) b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                st.info.speed = int32_t(r() % 12);
                if (r() % 5 == 0) st.info.flags ^= 1u << 1;  // flyer
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                st.slowEffect = 0.5f;
                if (r() % 2) st.targetSide = int32_t(r() % 2);
            }
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        const uint32_t op = uint32_t(it % 3);
        const int32_t side = r() % 4 ? ControllingSide(b.At(self)) : int32_t(r() % 2);
        int32_t dest = int32_t(r() % kHexCount);
        if (r() % 2) {
            const StackRef t = PickStack(r, b, 1 - self.side);
            if (!t.Null()) dest = b.At(t).position;
        }
        // findCombatPath to the stack's own hex with no target (+0x10 -1) and the path vector never allocated: the
        // walk back makes no step and the empty path's begin is NULL (GOG 0x4b3b61).
        if (r() % 6 == 0) dest = b.At(self).position;
        const bool tactics = r() % 8 == 0;
        const int32_t limit = r() % 3 ? int32_t(r() % 30) : int32_t(r() % 6);
        const int32_t speed = r() % 3 ? -1 : int32_t(r() % 10);
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        for (size_t o = 0; o < b.obstacles.size(); ++o) {
            obs[o * 0x18 + 9] = uint8_t(b.obstacles[o].ownerSide);
            obs[o * 0x18 + 0xa] = b.obstacles[o].triggered;
        }
        Put32(s.cm + c21::kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + c21::kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        Put32(s.cm + c21::kCmObstacles + 12, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        const auto dropObstacles = [&] {
            ref::CallCdecl<void>(ca::kFree, obs);
            for (uint32_t o : {4u, 8u, 12u}) Put32(s.cm + c21::kCmObstacles + o, 0);
        };
        World ours = w;
        CombatSearch q;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        std::optional<bool> ro;
        switch (op) {
        case 0: ro = FindCombatPath(ours.b, q, self, side, dest, tactics, limit, speed, pk); break;
        case 1: ro = SeedCombatPosition(ours.b, q, self, side, limit, tactics, speed, pk, c); break;
        default: ro = MarkTeleport(ours.b, q, self, side, c); break;
        }
        if (!ro) {
            ++refused;
            dropObstacles();
            continue;
        }
        // The image's search array: no cells, no moat bytes, an empty open list and path.
        std::memset(sa, 0, 0x100);
        const std::vector<uint8_t> snapshot = Snapshot(s);
        uint8_t* e = s.Stack(self);
        uint8_t ri = 1;
        Counter* k = &find;
        std::string what = "type " + Str(b.At(self).type) + " ";
        switch (op) {
        case 0:
            ri = ref::CallThis<uint8_t>(c21::kFindCombatPath, Vp(sa), Vp(e), side, dest, uint8_t(tactics), limit, speed);
            what += "findCombatPath";
            break;
        case 1:
            ref::CallThis<void>(c21::kSeedCombat, Vp(sa), Vp(e), side, limit, uint32_t(tactics), speed);
            what += "seedCombatPosition";
            k = &seed;
            break;
        default:
            ref::CallThis<void>(c21::kMarkTeleport, Vp(sa), Vp(e), side);
            what += "markTeleport";
            k = &teleport;
            break;
        }
        const uint8_t* cells = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(sa + 0x24)));
        const uint8_t* moat = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(sa + 0x68)));
        std::string d = DiffWorld(s, ours, snapshot);
        if (!cells || !moat) d += "init did not allocate ";
        else ++inits;
        if (op == 0 && uint8_t(*ro) != ri) d += "result " + Str(ri) + "/" + Str(*ro) + " ";
        if (op != 2) {  // markTeleport writes the reached cells only (the rest is the new array's garbage)
            for (int h = 0; h < kHexCount && d.empty() && cells; ++h) {
                const uint8_t* cc = cells + h * 0x1e;
                const CombatPathCell& o = q.cells[size_t(h)];
                uint16_t cost;
                std::memcpy(&cost, cc + 0x18, 2);
                if ((U32At(cc) & 0x03ff03ffu) != o.pos || (U32At(cc + 4) & 0xfc00f001u) != o.flags || cost != o.cost)
                    d += "cell " + Str(h) + " ";
            }
            if (d.empty() && moat && std::memcmp(moat, q.moat.data(), kHexCount) != 0) d += "moat ";
        }
        if (op == 0 && d.empty()) {
            std::vector<int32_t> ipath;
            for (uint32_t p = U32At(sa + 0x4c), pe = U32At(sa + 0x50); p && p != pe; p += 4)
                ipath.push_back(int32_t((*At<uint32_t>(p) - uint32_t(uintptr_t(cells))) / 0x1e));
            if (ipath != q.path) d += "path ";
        }
        k->Check(d.empty(), what + ": " + d);
        // Free what init and the search allocated (close frees the cells and the moat; the vectors' storage too).
        ref::CallThis<void>(c21::kSearchClose, Vp(sa));
        for (uint32_t off : {0x3cu, 0x4cu})
            if (const uint32_t p = U32At(sa + off)) ref::CallCdecl<void>(ca::kFree, reinterpret_cast<void*>(uintptr_t(p)));
        std::memset(sa, 0, 0x100);
        dropObstacles();
    }
    dims[0] = savedW;
    dims[1] = savedH;
    *pfSlot = savedPf;
    std::printf("  findCombatPath %d, seedCombatPosition %d, markTeleport %d after a lazy init (%d inits), refused %d\n",
                find.runs, seed.runs, teleport.runs, inits, refused);
    CHECK(inits > 0);
    for (const Counter* c : {&find, &seed, &teleport}) CHECK_EQ(c->bad, 0);
}

// Diff tests of a hidden battle's paths, movement, obstacles and the siege (h3/combat/combat_path, movement, siege)
// on the shared stand (combat_stand.h).
#include "difftest/combat_stand.h"

using namespace combat_stand;

// The battlefield pathfinder (h3/combat/combat_path): searchArray::findCombatPath (directly with random sides,
// tactics, limits and speeds, and through army::findPath / army::validPath) on random battles with moats (both
// rows, sieges, the gate), quicksand and landmine cells, flyers, devils and double-wide stacks, enemies to attack;
// then getTravelTime. Compared: the result, the whole combat manager (the squares' attack marks), the search's cells
// (the defined bits), open list and path, the moat array.
TEST(Diff_CombatAttack_Path) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};  // searchArray*
    const ref::Addr kFindCombatPath = {0x4b3160, 0x4b3230};  // thiscall sa::(army*, side, dest, bool, maxCost, speed)
    const ref::Addr kFindPath = {0x523ec0, 0x523d00};        // thiscall army::(dest, int, bool, bool) -> u8
    const ref::Addr kValidPath = {0x523f60, 0x523da0};       // thiscall army::(dest, bool) -> u8
    const ref::Addr kTravelTime = {0x4b3c80, 0x4b3d50};      // thiscall sa::(army*, hex) -> int
    constexpr uint32_t kCmObstacles = 0x13d58;
    // A searchArray of our own in the image: the cell array (187 records used), the moat bytes.
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(606);
    Counter direct, viaFind, viaValid, travel;
    int refused = 0, found = 0, paths = 0, marks = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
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
        for (int i = 0; i < kHexCount; ++i)
            b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                st.info.speed = int32_t(r() % 12);
                if (r() % 5 == 0) st.info.flags ^= 1u << 1;  // flyer
                if (r() % 12 == 0) st.type = r() % 2 ? 0x36 : 0x37;
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                st.slowEffect = 0.5f;
                if (r() % 2) st.targetSide = int32_t(r() % 2);
            }
        const uint32_t op = r() % 3;
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        int32_t dest = int32_t(r() % kHexCount);
        if (r() % 2) {
            const StackRef t = PickStack(r, b, 1 - self.side);
            if (!t.Null()) dest = b.At(t).position;
        }
        if (r() % 20 == 0) dest = int32_t(r() % 2 ? -1 : 200);
        const int32_t side = r() % 4 ? ControllingSide(b.At(self)) : int32_t(r() % 2);
        const bool tactics = r() % 8 == 0;
        const int32_t maxCost = r() % 3 ? int32_t(r() % 30) : int32_t(r() % 6);
        const int32_t speed = r() % 3 ? -1 : int32_t(r() % 10);
        const bool anySpeed = r() % 4 == 0;
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            obs[k * 0x18 + 9] = uint8_t(b.obstacles[k].ownerSide);
            obs[k * 0x18 + 0xa] = b.obstacles[k].triggered;
        }
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        Put32(s.cm + kCmObstacles + 12, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        // The image's search starts from garbage (as after an adventure search): the cells and the moat.
        for (int k = 0; k < kHexCount * 0x1e; ++k) cells[k] = uint8_t(r());
        for (int k = 0; k < 256; ++k) moat[k] = uint8_t(r() % 2);
        // One search in four from an empty open list without storage (net-leftovers): pushCombatPoint's push_back
        // then grows the vector (0x4b3d6d) instead of reusing the capacity an earlier search left. Its own stream.
        if ((uint32_t(it) * 2654435761u >> 10) % 4 == 0) {
            if (const uint32_t old = U32At(sa + 0x3c)) ref::CallCdecl<void>(ref::Addr{0x60b0f0, 0} /* GOG 0x60ab30 */, reinterpret_cast<void*>(uintptr_t(old)));
            Put32(sa + 0x3c, 0), Put32(sa + 0x40, 0), Put32(sa + 0x44, 0);
        }
        World ours = w;
        CombatSearch q;
        std::optional<bool> ro;
        switch (op) {
        case 0: ro = FindCombatPath(ours.b, q, self, side, dest, tactics, maxCost, speed, pk); break;
        case 1: ro = FindPath(ours.b, q, self, dest, anySpeed, pk); break;
        default: ro = ValidPath(ours.b, q, self, dest, pk); break;
        }
        if (!ro) {
            ++refused;
            ref::CallCdecl<void>(ca::kFree, obs);
            Put32(s.cm + kCmObstacles + 4, 0);
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        uint8_t* e = s.Stack(self);
        uint8_t ri = 0;
        Counter* k = &direct;
        std::string what = "type " + Str(b.At(self).type) + " dest " + Str(dest) + " ";
        switch (op) {
        case 0:
            ri = ref::CallThis<uint8_t>(kFindCombatPath, Vp(sa), Vp(e), side, dest, uint8_t(tactics), maxCost, speed);
            what += "findCombatPath";
            break;
        case 1:
            ri = ref::CallThis<uint8_t>(kFindPath, Vp(e), dest, 0, uint8_t(anySpeed), 0);
            what += "findPath";
            k = &viaFind;
            break;
        default:
            ri = ref::CallThis<uint8_t>(kValidPath, Vp(e), dest, 0);
            what += "validPath";
            k = &viaValid;
            break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        if (uint8_t(*ro) != ri) d += "result " + Str(ri) + "/" + Str(*ro) + " ";
        // findPath and validPath return before the search for a destination outside the field.
        const bool searched = op == 0 || (dest >= 0 && dest < kHexCount);
        // The searched cells: the hex, reached flag, direction and steps, the cost; the found cell's parent.
        for (int h = 0; h < kHexCount && d.empty() && searched; ++h) {
            const uint8_t* c = cells + h * 0x1e;
            const CombatPathCell& o = q.cells[size_t(h)];
            uint16_t cost;
            std::memcpy(&cost, c + 0x18, 2);
            const bool same = (U32At(c) & 0x03ff03ffu) == o.pos && (U32At(c + 4) & 0xfc00f001u) == o.flags &&
                              cost == o.cost;
            if (!same) d += "cell " + Str(h) + " ";
        }
        const uint32_t ob = U32At(sa + 0x3c), oe = U32At(sa + 0x40);
        const size_t openCount = ob ? (oe - ob) / 0x1e : 0;
        if (!searched) {
        } else if (openCount != q.open.size()) {
            d += "open count " + Str(int64_t(openCount)) + "/" + Str(int64_t(q.open.size())) + " ";
        } else {
            for (size_t i = 0; i < openCount; ++i) {
                const uint8_t* c = reinterpret_cast<const uint8_t*>(uintptr_t(ob + i * 0x1e));
                uint16_t cost;
                std::memcpy(&cost, c + 0x18, 2);
                const CombatPathCell& o = q.open[i];
                if ((U32At(c) & 0x03ff03ffu) != o.pos || (U32At(c + 4) & 0xfc00f001u) != o.flags || cost != o.cost) {
                    d += "open " + Str(int64_t(i)) + " ";
                    break;
                }
            }
        }
        std::vector<int32_t> ipath;
        for (uint32_t p = U32At(sa + 0x4c), pe = U32At(sa + 0x50); p && p != pe; p += 4)
            ipath.push_back(int32_t((*At<uint32_t>(p) - uint32_t(uintptr_t(cells))) / 0x1e));
        if (searched && ipath != q.path) d += "path ";
        if (!q.path.empty() && b.At(self).targetSide != -1 && *ro) {
            const uint8_t* c = cells + q.path.front() * 0x1e;
            if ((U32At(c + 8) & 0x03ff03ffu) != q.cells[size_t(q.path.front())].parent) d += "parent ";
        }
        if (searched && std::memcmp(moat, q.moat.data(), kHexCount) != 0) d += "moat ";
        k->Check(d.empty(), what + ": " + d);
        if (*ro) ++found;
        paths += int(q.path.size());
        for (uint8_t v : ours.b.availableLeft) marks += v;
        // The travel time to a few cells.
        if (d.empty() && searched && StackSpeed(ours.b.At(self)) != 0) {
            for (int t = 0; t < 3; ++t) {
                const int32_t h = int32_t(r() % kHexCount);
                const std::optional<int32_t> ot = TravelTime(q, ours.b.At(self), h);
                const int32_t it2 = ref::CallThis<int32_t>(kTravelTime, Vp(sa), Vp(e), h);
                travel.Check(ot && *ot == it2, "travel time " + Str(it2) + "/" + Str(ot.value_or(-99)));
            }
        }
        ref::CallCdecl<void>(ca::kFree, obs);
        Put32(s.cm + kCmObstacles + 4, 0);
        Put32(s.cm + kCmObstacles + 8, 0);
        Put32(s.cm + kCmObstacles + 12, 0);
    }
    *pfSlot = savedPf;
    std::printf("  findCombatPath %d, findPath %d, validPath %d (found %d, path cells %d, attack marks %d), "
                "travel time %d, refused %d\n",
                direct.runs, viaFind.runs, viaValid.runs, found, paths, marks, travel.runs, refused);
    for (const Counter* c : {&direct, &viaFind, &viaValid, &travel}) CHECK_EQ(c->bad, 0);
}

// Moving stacks (h3/combat/movement): the grid bookkeeping, the castle gate (lower, raise, should lower), one step
// of a walk, the traversal marks and removeAura on random battles with sieges, gates and aura links.
TEST(Diff_CombatAttack_Movement) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kPlace = {0x4683a0, 0x468950};        // thiscall cm::(army*, hex)
    const ref::Addr kRemove = {0x468310, 0x4688c0};       // thiscall cm::(army*)
    const ref::Addr kShouldLower = {0x466d10, 0x4672c0};  // thiscall cm::(army*, hex) -> u8
    const ref::Addr kLower = {0x466da0, 0x467350};        // thiscall cm::()
    const ref::Addr kRaise = {0x466ec0, 0x467470};        // thiscall cm::()
    const ref::Addr kTraversal = {0x46a100, 0x46a6b0};    // thiscall cm::(army*)
    const ref::Addr kWalk = {0x43edd0, 0x43f650};         // thiscall army::(dir, bool, bool)
    const ref::Addr kRemoveAura = {0x43e970, 0x43f1f0};   // thiscall army::()
    std::mt19937 r(707);
    Counter place, remove, should, lower, raise, traversal, walk, aura;
    int refused = 0, steps = 0, opened = 0, closed = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        Put32(s.Game() + ca::kMapKind, uint32_t(r() % 3));
        if (r() % 2) {
            b.field.siege = 1;
            b.field.hasTown = true;
            b.field.siegeKind = r() % 2 ? 3 : 1;
            b.field.townType = uint8_t(r() % 2 ? kFortress : r() % 9);
            w.town[4] = b.field.townType;
            for (int32_t h : {kGateOuter, kGateInner, kGateFront})
                if (r() % 2 && b.field.cellSide[size_t(h)] < 0) b.dead[size_t(h)].count = 0;
        }
        for (uint8_t& t : b.traversed) t = uint8_t(r() % 3 == 0);
        const uint32_t op = r() % 8;
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        if (r() % 3 == 0) b.stacks[size_t(self.side)][size_t(self.index)].spellDuration[kSpellHypnotize] = int32_t(r() % 2);
        int32_t hex = int32_t(r() % kHexCount);
        if (r() % 3 == 0) hex = std::array<int32_t, 3>{kGateOuter, kGateInner, kGateFront}[r() % 3];
        const int32_t dir = int32_t(r() % 6);
        WriteWorld(s, w);
        World ours = w;
        bool ok = true;
        uint8_t oursValue = 0;
        switch (op) {
        case 0: ok = PlaceInGrid(ours.b, self, hex); break;
        case 1: ok = RemoveFromGrid(ours.b, self); break;
        case 2: oursValue = ShouldLowerDoor(ours.b, ours.b.At(self), hex); break;
        case 3: ok = LowerDoor(ours.b); break;
        case 4: ok = TestRaiseDoor(ours.b); break;
        case 5: ok = BeginObstacleTraversal(ours.b, self); break;
        case 6: ok = Walk(ours.b, self, dir); break;
        default: ok = RemoveAura(ours.b, self); break;
        }
        if (!ok) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        uint8_t* e = s.Stack(self);
        uint8_t imageValue = 0;
        Counter* k = &place;
        std::string what = "type " + Str(b.At(self).type) + " ";
        switch (op) {
        case 0: ref::CallThis<void>(kPlace, Vp(s.cm), Vp(e), hex); what += "place"; break;
        case 1: ref::CallThis<void>(kRemove, Vp(s.cm), Vp(e)); k = &remove; what += "remove"; break;
        case 2:
            imageValue = ref::CallThis<uint8_t>(kShouldLower, Vp(s.cm), Vp(e), hex);
            k = &should;
            what += "shouldLowerDoor";
            break;
        case 3: ref::CallThis<void>(kLower, Vp(s.cm)); k = &lower; what += "lowerDoor"; break;
        case 4: ref::CallThis<void>(kRaise, Vp(s.cm)); k = &raise; what += "testRaiseDoor"; break;
        case 5: ref::CallThis<void>(kTraversal, Vp(s.cm), Vp(e)); k = &traversal; what += "beginObstacleTraversal"; break;
        case 6: ref::CallThis<void>(kWalk, Vp(e), dir, uint8_t(r() % 2), uint8_t(r() % 2)); k = &walk; what += "walk"; break;
        default: ref::CallThis<void>(kRemoveAura, Vp(e)); k = &aura; what += "removeAura"; break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        if (imageValue != oursValue) d += "result " + Str(imageValue) + "/" + Str(oursValue) + " ";
        k->Check(d.empty(), what + ": " + d);
        if (op == 6) ++steps;
        if (w.b.field.siegeKind == 3 && ours.b.field.siegeKind == 1) ++opened;
        if (w.b.field.siegeKind == 1 && ours.b.field.siegeKind == 3) ++closed;
    }
    std::printf("  place %d, remove %d, shouldLowerDoor %d, lowerDoor %d (opened %d), testRaiseDoor %d (closed %d), "
                "traversal %d, walk %d, removeAura %d, refused %d\n",
                place.runs, remove.runs, should.runs, lower.runs, opened, raise.runs, closed, traversal.runs, walk.runs,
                aura.runs, refused);
    for (const Counter* c : {&place, &remove, &should, &lower, &raise, &traversal, &walk, &aura}) CHECK_EQ(c->bad, 0);
}

// The obstacles walking stacks meet (h3/combat/movement): checkObstacleAttacks with fire walls, land mines and the
// moat (with powEffect and the phoenix's rebirth), removeObstacle, checkRebirth, ResurrectTarget and removeCorpse,
// on random battles with obstacles of random templates and owners.
TEST(Diff_CombatAttack_Obstacles) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kRemoveCorpse = {0x5a7630, 0x5a7770};   // thiscall cm::(square*, side, index)
    const ref::Addr kResurrect = {0x5a7870, 0x5a79b0};      // thiscall cm::(army*, hitPoints, temporary)
    const ref::Addr kRebirth = {0x469020, 0x4695d0};        // thiscall cm::()
    const ref::Addr kRemoveObstacle = {0x466710, 0x466cc0}; // thiscall cm::(index)
    const ref::Addr kObstacleAttacks = {0x46a150, 0x46a700};  // thiscall cm::(army*, bool) -> u8
    constexpr uint32_t kCmObstacles = 0x13d58;
    std::mt19937 r(808);
    h3::Random rng;
    Counter corpse, resurrect, rebirth, removeOb, attacks, rngs;
    int refused = 0, hits = 0, reborn = 0, removed = 0;
    std::vector<FakeObstacleDef> defs(8);
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.obstacles.resize(1 + r() % 6);
        for (Battle::Obstacle& o : b.obstacles) {
            o.present = r() % 8 != 0;
            o.anchor = uint8_t(r() % kHexCount);
            o.ownerSide = int8_t(r() % 2);
            o.triggered = uint8_t(r() % 4 == 0);
            o.damage = int32_t(r() % 200);
            o.duration = int32_t((it + (&o - b.obstacles.data())) % 4) - 1;
            o.cells.resize(r() % 4);
            for (int8_t& c : o.cells) c = int8_t(int32_t(r() % 7) - 3);
        }
        for (int i = 0; i < kHexCount; ++i) b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
        const uint32_t op = r() % 5;
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        BattleStack& st = b.At(self);
        // Fire walls, land mines and the moat under the stack.
        for (int32_t h : {st.position, SecondHex(st)}) {
            if (h < 0 || h >= kHexCount) continue;
            if (r() % 2) b.field.obstacleBits[size_t(h)] |= 0x10;
            if (r() % 2) b.field.obstacleBits[size_t(h)] |= 0x08;
            if (r() % 3 == 0) b.traversed[size_t(h)] = 1;
        }
        if (r() % 3 == 0) {
            b.field.hasMoat = 1;
            b.field.hasTown = r() % 6 != 0;
            b.field.siegeKind = int32_t(r() % 4);
        }
        // Phoenixes that died, with charges.
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < b.stackCount[size_t(side)]; ++i)
                if (r() % 6 == 0) {
                    BattleStack& p = b.stacks[size_t(side)][size_t(i)];
                    p.type = 0x83;
                    p.info.flags |= kStackGone;
                    p.info.spellCharges = int32_t(r() % 3);
                    p.startCount = int32_t(r() % 23);
                    p.count = 0;
                }
        const int32_t hex = int32_t(r() % kHexCount);
        const int32_t corpseSide = int32_t(r() % 3) - 1, corpseIndex = int32_t(r() % 21);
        const int32_t amount = int32_t(r() % 500);
        const int32_t obIndex = int32_t(r() % (b.obstacles.size() + 1));
        WriteWorld(s, w);
        // The image's obstacles: DEF stand-ins and templates (count +6, offsets +8).
        std::vector<std::vector<uint8_t>> infos(b.obstacles.size());
        uint8_t* obs = ImageNew((b.obstacles.size() + 1) * 0x18);  // one more: HD+ writes past the last at a bad index
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            const Battle::Obstacle& o = b.obstacles[k];
            infos[k].assign(8 + o.cells.size() + 4, 0);
            infos[k][6] = uint8_t(o.cells.size());
            std::memcpy(infos[k].data() + 8, o.cells.data(), o.cells.size());
            defs[k].released = 0;
            uint8_t* e = obs + k * 0x18;
            Put32(e, o.present ? uint32_t(uintptr_t(&defs[k])) : 0);
            Put32(e + 4, uint32_t(uintptr_t(infos[k].data())));
            e[8] = o.anchor;
            e[9] = uint8_t(o.ownerSide);
            e[0xa] = o.triggered;
            Put32(e + 0xc, uint32_t(o.damage));
            Put32(e + 0x10, uint32_t(o.duration));
        }
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        World ours = w;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        std::optional<bool> ro = true;
        switch (op) {
        case 0: ro = RemoveCorpse(ours.b, hex, corpseSide, corpseIndex); break;
        case 1: ro = ResurrectTarget(ours.b, self, amount); break;
        case 2: ro = CheckRebirth(ours.b, rng); break;
        case 3: ro = RemoveObstacle(ours.b, obIndex); break;
        default: {
            const std::optional<bool> v = CheckObstacleAttacks(ours.b, self, c, pk, rng);
            ro = v.has_value();
            if (v && *v) ++hits;
            break;
        }
        }
        if (!ro || !*ro) {
            ++refused;
            ref::CallCdecl<void>(ca::kFree, obs);
            Put32(s.cm + kCmObstacles + 4, 0);
            Put32(s.cm + kCmObstacles + 8, 0);
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        Counter* k = &corpse;
        std::string what = "type " + Str(b.At(self).type) + " ";
        switch (op) {
        case 0:
            ref::CallThis<void>(kRemoveCorpse, Vp(s.cm), Vp(s.cm + ca::kCmSquares + size_t(hex) * ca::kSquareSize),
                                corpseSide, corpseIndex);
            what += "removeCorpse";
            break;
        case 1: ref::CallThis<void>(kResurrect, Vp(s.cm), Vp(e), amount, 0); k = &resurrect; what += "resurrect"; break;
        case 2: ref::CallThis<void>(kRebirth, Vp(s.cm)); k = &rebirth; what += "checkRebirth"; break;
        case 3: ref::CallThis<void>(kRemoveObstacle, Vp(s.cm), obIndex); k = &removeOb; what += "removeObstacle"; break;
        default:
            ref::CallThis<uint8_t>(kObstacleAttacks, Vp(s.cm), Vp(e), uint8_t(0));
            k = &attacks;
            what += "checkObstacleAttacks";
            break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        for (size_t q = 0; q < b.obstacles.size(); ++q) {
            const bool present = U32At(obs + q * 0x18) != 0;
            if (present != ours.b.obstacles[q].present) d += "obstacle " + Str(int64_t(q)) + " ";
            if (int32_t(U32At(obs + q * 0x18 + 0x10)) != ours.b.obstacles[q].duration) d += "duration " + Str(int64_t(q)) + " ";
            if (b.obstacles[q].present && !present && defs[q].released != 1) d += "release ";
        }
        k->Check(d.empty(), what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        for (size_t q = 0; q < b.obstacles.size(); ++q) removed += b.obstacles[q].present && !ours.b.obstacles[q].present;
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i)
                reborn += (b.stacks[size_t(side)][size_t(i)].info.flags & kStackGone) &&
                          !(ours.b.stacks[size_t(side)][size_t(i)].info.flags & kStackGone);
        ref::CallCdecl<void>(ca::kFree, obs);
        Put32(s.cm + kCmObstacles + 4, 0);
        Put32(s.cm + kCmObstacles + 8, 0);
    }
    std::printf("  removeCorpse %d, resurrect %d, checkRebirth %d, removeObstacle %d (removed %d), "
                "checkObstacleAttacks %d (hits %d), reborn %d, refused %d\n",
                corpse.runs, resurrect.runs, rebirth.runs, removeOb.runs, removed, attacks.runs, hits, reborn, refused);
    for (const Counter* c : {&corpse, &resurrect, &rebirth, &removeOb, &attacks, &rngs}) CHECK_EQ(c->bad, 0);
}

// Whole moves (h3/combat/movement): army::walkTo, army::simpleMove, army::flyTo / teleportTo and army::validFlight on
// random battles with sieges and gates, moats, fire walls, land mines and quicksand, flyers, devils, double-wide
// stacks and phoenixes. Compared: the result, the whole combat manager, the obstacles, the path and the RNG.
TEST(Diff_CombatAttack_Walk) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    PathConstants pk;
    if (!LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk)) {
        test::Fail(__FILE__, __LINE__, "path constants");
        return;
    }
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    const ref::Addr kWalkTo = {0x441cc0, 0x442540};       // thiscall army::(dest, bool) -> u8
    const ref::Addr kSimpleMove = {0x445670, 0x445ef0};   // thiscall army::(hex, bool) -> u8
    const ref::Addr kFlyTo = {0x4b4720, 0x4b47f0};        // thiscall army::(hex, bool) -> int
    const ref::Addr kTeleportTo = {0x4b4bf0, 0x4b4cc0};   // thiscall army::(hex, bool) -> int
    const ref::Addr kValidFlight = {0x4b4420, 0x4b44f0};  // thiscall army::(hex, bool) -> u8
    constexpr uint32_t kCmObstacles = 0x13d58;
    uint8_t* sa = ImageNew(0x100);
    uint8_t* cells = SearchCells();
    uint8_t* moat = SearchMoat();
    Put32(sa + 0x24, uint32_t(uintptr_t(cells)));
    Put32(sa + 0x68, uint32_t(uintptr_t(moat)));
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    *pfSlot = uint32_t(uintptr_t(sa));
    std::mt19937 r(909);
    h3::Random rng;
    Counter walk, simple, fly, valid, rngs;
    int refused = 0, moved = 0, stopped = 0, died = 0;
    std::vector<FakeObstacleDef> defs(8);
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        b.tacticsPhase = uint8_t(r() % 10 == 0);
        if (r() % 2) {
            b.field.siege = 1;
            b.field.hasTown = true;
            b.field.hasMoat = uint8_t(r() % 2);
            b.field.siegeKind = r() % 2 ? 3 : 1;
            b.field.townType = uint8_t(r() % 9);
            w.town[4] = b.field.townType;
        }
        b.obstacles.resize(1 + r() % 5);
        for (Battle::Obstacle& o : b.obstacles) {
            o.anchor = uint8_t(r() % kHexCount);
            o.ownerSide = int8_t(r() % 2);
            o.triggered = uint8_t(r() % 4 == 0);
            o.damage = int32_t(r() % 300);
        }
        for (int i = 0; i < kHexCount; ++i) {
            b.obstacleIndex[size_t(i)] = int32_t(r() % b.obstacles.size());
            uint8_t& bits = b.field.obstacleBits[size_t(i)];
            bits &= 0x03;  // keep the walls; traps below
            if (r() % 12 == 0) bits |= uint8_t(std::array<int, 3>{4, 8, 0x10}[r() % 3]);
        }
        for (int side = 0; side < 2; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                st.info.speed = int32_t(r() % 10);
                if (r() % 5 == 0) st.info.flags ^= 1u << 1;
                if (r() % 12 == 0) st.type = r() % 2 ? 0x36 : 0x37;
                if (r() % 12 == 0) {
                    st.type = 0x83;
                    st.info.spellCharges = int32_t(r() % 2);
                }
                if (r() % 6) st.spellDuration[kSpellBinding] = 0;
                if (r() % 4) st.spellDuration[kSpellSlow] = 0;
                st.slowEffect = 0.5f;
                st.targetSide = r() % 4 == 0 ? int32_t(r() % 2) : -1;
                st.targetIndex = st.targetSide < 0 ? -1 : int32_t(r() % 20);
            }
        const uint32_t op = r() % 4;
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        int32_t hex = int32_t(r() % kHexCount);
        if (r() % 3 == 0) {
            const int32_t p = b.At(self).position;
            hex = std::max(0, std::min(kHexCount - 1, p + int32_t(r() % 7) - 3 + (r() % 3 == 0 ? kHexColumns : 0)));
        }
        const bool turnBack = r() % 2;
        WriteWorld(s, w);
        uint8_t* obs = ImageNew(b.obstacles.size() * 0x18);
        std::vector<std::vector<uint8_t>> infos(b.obstacles.size());
        for (size_t k = 0; k < b.obstacles.size(); ++k) {
            const Battle::Obstacle& o = b.obstacles[k];
            infos[k].assign(16, 0);
            infos[k][6] = uint8_t(o.cells.size());
            defs[k].released = 0;
            uint8_t* e = obs + k * 0x18;
            Put32(e, uint32_t(uintptr_t(&defs[k])));
            Put32(e + 4, uint32_t(uintptr_t(infos[k].data())));
            e[8] = o.anchor;
            e[9] = uint8_t(o.ownerSide);
            e[0xa] = o.triggered;
            Put32(e + 0xc, uint32_t(o.damage));
        }
        Put32(s.cm + kCmObstacles + 4, uint32_t(uintptr_t(obs)));
        Put32(s.cm + kCmObstacles + 8, uint32_t(uintptr_t(obs + b.obstacles.size() * 0x18)));
        World ours = w;
        CombatSearch q;
        const CombatContext c = s.Context(ours.b.field, mapKind);
        const uint32_t seed = r();
        Seed(rng, seed);
        std::optional<bool> ro;
        switch (op) {
        case 0: ro = WalkTo(ours.b, q, self, hex, turnBack, c, pk, rng); break;
        case 1: ro = SimpleMove(ours.b, q, self, hex, turnBack, c, pk, rng); break;
        default: ro = FlyTo(ours.b, self, hex, turnBack, op == 3, c, pk, rng); break;
        }
        if (!ro) {
            ++refused;
            ref::CallCdecl<void>(ca::kFree, obs);
            Put32(s.cm + kCmObstacles + 4, 0);
            Put32(s.cm + kCmObstacles + 8, 0);
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t* e = s.Stack(self);
        uint8_t ri = 0;
        Counter* k = &walk;
        std::string what = "type " + Str(b.At(self).type) + " hex " + Str(hex) + " ";
        switch (op) {
        case 0: ri = ref::CallThis<uint8_t>(kWalkTo, Vp(e), hex, uint8_t(turnBack)); what += "walkTo"; break;
        case 1:
            ri = ref::CallThis<uint8_t>(kSimpleMove, Vp(e), hex, uint8_t(turnBack));
            k = &simple;
            what += "simpleMove";
            break;
        default:
            ref::CallThis<int32_t>(op == 2 ? kFlyTo : kTeleportTo, Vp(e), hex, uint8_t(turnBack));
            ri = 1;
            k = &fly;
            what += op == 2 ? "flyTo" : "teleportTo";
            break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        if (uint8_t(*ro) != ri) d += "result " + Str(ri) + "/" + Str(*ro) + " ";
        for (size_t qo = 0; qo < b.obstacles.size(); ++qo) {
            if (obs[qo * 0x18 + 0xa] != ours.b.obstacles[qo].triggered) d += "triggered ";
            if ((U32At(obs + qo * 0x18) != 0) != ours.b.obstacles[qo].present) d += "obstacle ";
        }
        if (op <= 1) {
            std::vector<int32_t> ipath;
            for (uint32_t p = U32At(sa + 0x4c), pe = U32At(sa + 0x50); p && p != pe; p += 4)
                ipath.push_back(int32_t((*At<uint32_t>(p) - uint32_t(uintptr_t(cells))) / 0x1e));
            if (!q.path.empty() && ipath != q.path) d += "path ";
        }
        k->Check(d.empty(), what + ": " + d);
        rngs.Check(SameRng(rng), what + " rng");
        const BattleStack& a0 = w.b.At(self);
        const BattleStack& o0 = ours.b.At(self);
        if (o0.position != a0.position) ++moved;
        if (op <= 1 && !*ro) ++stopped;
        if (o0.count < a0.count) ++died;
        ref::CallCdecl<void>(ca::kFree, obs);
        Put32(s.cm + kCmObstacles + 4, 0);
        Put32(s.cm + kCmObstacles + 8, 0);
    }
    // validFlight on its own (const): the image's answer for the same stack and hex, ignoring the target or without
    // one.
    for (int it = 0; it < test::Cases(3000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.tacticsPhase = uint8_t(r() % 6 == 0);
        const StackRef self = PickStack(r, b);
        if (self.Null()) continue;
        BattleStack& st = b.At(self);
        st.info.speed = int32_t(r() % 10);
        if (r() % 4) st.spellDuration[kSpellSlow] = 0;
        st.slowEffect = 0.5f;
        const bool ignoreTarget = r() % 2;
        if (r() % 3 == 0) {
            st.targetSide = int32_t(r() % 2);
            st.targetIndex = int32_t(r() % 20);
        }
        const int32_t hex = int32_t(r() % (kHexCount + 4)) - 2;
        WriteWorld(s, w);
        const std::optional<bool> ov = ValidFlight(b, self, hex, ignoreTarget);
        if (!ov) {
            ++refused;
            continue;
        }
        const uint8_t iv = ref::CallThis<uint8_t>(kValidFlight, Vp(s.Stack(self)), hex, uint8_t(ignoreTarget));
        valid.Check(iv == uint8_t(*ov), "validFlight " + Str(iv) + "/" + Str(*ov));
    }
    *pfSlot = savedPf;
    std::printf("  walkTo %d, simpleMove %d, flyTo/teleportTo %d (moved %d, cut short %d, hurt %d), validFlight %d, "
                "refused %d\n",
                walk.runs, simple.runs, fly.runs, moved, stopped, died, valid.runs, refused);
    for (const Counter* c : {&walk, &simple, &fly, &valid, &rngs}) CHECK_EQ(c->bad, 0);
}

// Bombarding the walls (h3/combat/siege): getTargetWallIndex on every hex, validWallTarget, damageWall and
// army::attackWall (catapults with random Ballistics, cyclops, cyclops kings) on random sieges: fortification levels,
// wall section strengths and frames, the archers' stacks, the drawbridge.
TEST(Diff_CombatAttack_Siege) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    s.networkBattles = true;  // isQuickCombat's network arm (combat_stand.cpp WriteWorld)
    const ref::Addr kTargetWall = {0x465550, 0x465b00};   // fastcall (hex) -> int
    const ref::Addr kDamageWall = {0x465570, 0x465b20};   // thiscall cm::(wall, damage)
    const ref::Addr kValidWall = {0x475d70, 0x4763d0};    // thiscall cm::(wall) -> u8
    const ref::Addr kAttackWall = {0x445a50, 0x4462d0};   // thiscall army::(hex)
    const ref::Addr kInitBallistics = {0x4d74b0, 0x4d71c0};
    const ref::Addr kBallistics = {0x698aa8, 0x697ac8};   // 4 x 8 bytes
    constexpr uint32_t kCmWallLevel = 0x13f60, kCmWallFrame = 0x13fa8;
    CHECK(ref::CallFast<uint8_t>(kInitBallistics) == 1);
    CHECK(s.db.ballistics.size() >= 4);
    if (s.db.ballistics.size() < 4) return;
    for (size_t k = 0; k < 4; ++k) {
        const uint8_t* e = At<uint8_t>(kBallistics) + 8 * k;
        const auto& l = s.db.ballistics[k];
        const uint8_t mine[8] = {l.keep, l.tower, l.gate, l.wall, l.shots, l.noDamage, l.oneDamage, l.twoDamage};
        CHECK(std::memcmp(e, mine, 8) == 0);
    }
    Counter target, valid, damage, attack, rngs;
    for (int h = -2; h < 260; ++h) target.Check(ref::CallFast<int32_t>(kTargetWall, h) == TargetWallIndex(h), "target " + Str(h));
    std::mt19937 r(1010);
    h3::Random rng;
    int refused = 0, fallen = 0;
    for (int it = 0; it < test::Cases(6000); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.siege = int32_t(r() % 4);
        b.field.siegeKind = int32_t(r() % 4);
        for (int k = 0; k < 18; ++k) {
            b.wallLevel[size_t(k)] = int32_t(r() % 4);
            b.wallFrame[size_t(k)] = int32_t(r() % 3);
        }
        for (TowerState& t : b.towers) t.armySlot = int32_t(r() % 20);
        const uint32_t op = r() % 3;
        const int32_t wall = int32_t(r() % 8);
        const int32_t dmg = int32_t(r() % 4) - (r() % 6 == 0 ? 1 : 0);
        StackRef self;
        int32_t hex = kWallTargets[size_t(r() % 8)].targetHex;
        if (op == 2) {
            self = PickStack(r, b, 0);
            if (self.Null()) continue;
            BattleStack& st = b.At(self);
            st.type = std::array<int32_t, 3>{0x91, 0x5e, 0x5f}[r() % 3];
            if (r() % 8 == 0) hex = int32_t(r() % kHexCount);
            if (w.hasHero[0]) w.heroes[0].secSkill[10] = int8_t(r() % 4);
            if (w.hasHero[1]) w.heroes[1].secSkill[10] = int8_t(r() % 4);
        }
        WriteWorld(s, w);
        World ours = w;
        const uint32_t seed = r();
        Seed(rng, seed);
        std::optional<bool> ro = true;
        uint8_t oursValue = 0;
        switch (op) {
        case 0: {
            const std::optional<bool> v = ValidWallTarget(ours.b, wall);
            ro = v.has_value();
            oursValue = v.value_or(false);
            break;
        }
        case 1: ro = DamageWall(ours.b, wall, dmg, s.constants.wallColumns); break;
        default: ro = AttackWall(ours.b, self, hex, s.db.ballistics, s.constants.wallColumns, rng); break;
        }
        if (!ro || !*ro) {
            ++refused;
            continue;
        }
        const std::vector<uint8_t> snapshot = Snapshot(s);
        ref::CallCdecl<void>(ca::kSrand, seed);
        uint8_t imageValue = 0;
        Counter* k = &valid;
        switch (op) {
        case 0: imageValue = ref::CallThis<uint8_t>(kValidWall, Vp(s.cm), wall); break;
        case 1: ref::CallThis<void>(kDamageWall, Vp(s.cm), wall, dmg); k = &damage; break;
        default: ref::CallThis<void>(kAttackWall, Vp(s.Stack(self)), hex); k = &attack; break;
        }
        std::string d = DiffWorld(s, ours, snapshot);
        if (imageValue != oursValue) d += "result " + Str(imageValue) + "/" + Str(oursValue) + " ";
        k->Check(d.empty(), "op " + Str(op) + " wall " + Str(wall) + " hex " + Str(hex) + ": " + d);
        rngs.Check(SameRng(rng), "op " + Str(op) + " rng");
        for (int q = 0; q < 18; ++q) fallen += w.b.wallLevel[size_t(q)] > 0 && ours.b.wallLevel[size_t(q)] == 0;
        (void)kCmWallLevel;
        (void)kCmWallFrame;
    }
    std::printf("  getTargetWallIndex %d, validWallTarget %d, damageWall %d, attackWall %d (sections fallen %d), refused %d\n",
                target.runs, valid.runs, damage.runs, attack.runs, fallen, refused);
    for (const Counter* c : {&target, &valid, &damage, &attack, &rngs}) CHECK_EQ(c->bad, 0);
}
